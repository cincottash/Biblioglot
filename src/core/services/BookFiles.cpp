#include "BookFiles.h"

#include "Importer.h"
#include "Library.h"

#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>

#include <algorithm>

namespace core {

namespace {

const QString kSyncPrefix = QStringLiteral("sync:");

// A file name from a book's title (and author): what the system allows, not too long.
QString safeName(QString s)
{
    static const QRegularExpression bad(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
    s.replace(bad, QStringLiteral(" "));
    s = s.simplified();
    while (s.endsWith(QLatin1Char('.')) || s.endsWith(QLatin1Char(' '))) s.chop(1);
    if (s.size() > 90) s = s.left(90).trimmed();
    return s;
}

}  // namespace

BookFiles::BookFiles(Library* library, google::DriveAppFolder* drive, QObject* parent)
    : QObject(parent), m_library(library), m_drive(drive)
{
}

QString BookFiles::bookFileName(const QString& hash, const QString& ext)
{
    return QStringLiteral("book-") + hash + (ext.isEmpty() ? QString() : QLatin1Char('.') + ext.toLower());
}

QString BookFiles::coverFileName(const QString& hash) { return QStringLiteral("cover-") + hash + QStringLiteral(".png"); }

bool BookFiles::isBookFile(const QString& name) { return name.startsWith(QLatin1String("book-")) && hashOf(name).size() == 64; }

bool BookFiles::isCoverFile(const QString& name) { return name.startsWith(QLatin1String("cover-")) && hashOf(name).size() == 64; }

QString BookFiles::hashOf(const QString& driveName)
{
    const int dash = driveName.indexOf(QLatin1Char('-'));
    if (dash < 0) return {};
    const QString rest = driveName.mid(dash + 1);
    const int dot = rest.indexOf(QLatin1Char('.'));
    return dot < 0 ? rest : rest.left(dot);
}

int BookFiles::downloadingBook() const
{
    return m_running && m_job.kind == Kind::Download && m_job.asked ? m_job.bookId : 0;
}

void BookFiles::say(const QString& status, double fraction)
{
    m_status = status;
    m_fraction = fraction;
    emit progress(status, fraction);
}

void BookFiles::update(const QList<google::DriveFile>& listing)
{
    m_listing = listing;
    m_books.clear();
    m_covers.clear();
    for (const google::DriveFile& f : listing) {
        if (isBookFile(f.name)) m_books.insert(hashOf(f.name), f);
        else if (isCoverFile(f.name)) m_covers.insert(hashOf(f.name), f);
    }
    // What this device sent itself, until a listing shows it: a listing taken while an upload ran doesn't have it yet,
    // and the book would go up twice (two syncs close together, 2026-11-29).
    for (auto* pair : {&m_sentBooks, &m_sentCovers}) {
        QHash<QString, google::DriveFile>& sent = *pair;
        QHash<QString, google::DriveFile>& known = pair == &m_sentBooks ? m_books : m_covers;
        for (auto it = sent.begin(); it != sent.end();) {
            if (known.contains(it.key())) {
                it = sent.erase(it);
            } else {
                known.insert(it.key(), it.value());
                ++it;
            }
        }
    }
    plan();
    next();
}

void BookFiles::plan()
{
    if (!m_library || !m_library->isOpen()) return;
    // What the user asked for stays first; the rest is planned again from what is here and on Drive now.
    QList<Job> asked;
    for (const Job& j : std::as_const(m_queue))
        if (j.asked) asked << j;
    auto running = [this](Kind kind, const QString& hash) { return m_running && m_job.kind == kind && m_job.hash == hash; };
    QList<Job> removals, covers, downloads, uploads;
    QSqlDatabase db = QSqlDatabase::database(m_library->connectionName());
    QSqlQuery q(db);

    // Books deleted from the library (here, or on another device: their tombstone came with the sync): their copies go.
    QSet<QString> inLibrary;
    if (q.exec(QStringLiteral("SELECT content_hash FROM books WHERE content_hash<>''")))
        while (q.next()) inLibrary.insert(q.value(0).toString());
    if (q.exec(QStringLiteral("SELECT key FROM sync_tombstones WHERE kind='book'"))) {
        while (q.next()) {
            const QString hash = q.value(0).toString();
            if (inLibrary.contains(hash)) continue;
            for (const google::DriveFile& f : std::as_const(m_listing))
                if ((isBookFile(f.name) || isCoverFile(f.name)) && hashOf(f.name) == hash && !running(Kind::Remove, hash)) {
                    Job j{Kind::Remove};
                    j.hash = hash;
                    j.driveId = f.id;
                    removals << j;
                }
        }
    }

    // Books only on Drive: their covers, for the library; with Download All Books, the books.
    if (q.exec(QStringLiteral("SELECT b.id, b.content_hash, b.path, b.title, c.book_id IS NOT NULL FROM books b "
                              "LEFT JOIN covers c ON c.book_id=b.id WHERE b.path LIKE 'sync:%' AND b.content_hash<>''"))) {
        while (q.next()) {
            Job j;
            j.bookId = q.value(0).toInt();
            j.hash = q.value(1).toString();
            j.ext = QFileInfo(q.value(2).toString().mid(kSyncPrefix.size())).suffix().toLower();
            j.title = q.value(3).toString();
            if (!q.value(4).toBool() && m_covers.contains(j.hash) && !running(Kind::FetchCover, j.hash)) {
                j.kind = Kind::FetchCover;
                j.driveId = m_covers.value(j.hash).id;
                covers << j;
            }
            const bool alreadyAsked = std::any_of(asked.cbegin(), asked.cend(), [&j](const Job& a) { return a.bookId == j.bookId; });
            if (m_downloadAll && m_books.contains(j.hash) && !alreadyAsked && !running(Kind::Download, j.hash)) {
                j.kind = Kind::Download;
                j.size = m_books.value(j.hash).size;
                downloads << j;
            }
        }
    }

    // Books here and not on Drive yet (and their covers).
    m_uploadCount = 0;
    if (m_uploads &&
        q.exec(QStringLiteral("SELECT b.id, b.path, b.content_hash, b.title, c.book_id IS NOT NULL FROM books b "
                              "LEFT JOIN covers c ON c.book_id=b.id WHERE b.content_hash<>'' AND b.path NOT LIKE 'sync:%' ORDER BY b.id"))) {
        while (q.next()) {
            Job j;
            j.bookId = q.value(0).toInt();
            j.path = q.value(1).toString();
            j.hash = q.value(2).toString();
            j.title = q.value(3).toString();
            j.ext = QFileInfo(j.path).suffix().toLower();
            if (q.value(4).toBool() && !m_covers.contains(j.hash) && !running(Kind::UploadCover, j.hash)) {
                j.kind = Kind::UploadCover;
                uploads << j;
            }
            const QFileInfo file(j.path);
            if (!m_books.contains(j.hash) && file.isFile() && !running(Kind::UploadBook, j.hash)) {
                j.kind = Kind::UploadBook;
                j.size = file.size();
                uploads << j;
                ++m_uploadCount;
            }
        }
    }
    if (m_running && m_job.kind == Kind::UploadBook) ++m_uploadCount;
    m_uploadNumber = m_running && m_job.kind == Kind::UploadBook ? 1 : 0;
    m_queue = asked + removals + covers + downloads + uploads;
}

bool BookFiles::download(int bookId)
{
    if (!m_library) return false;
    const LibraryBook b = m_library->book(bookId);
    if (!b.path.startsWith(kSyncPrefix)) return false;
    const QString hash = m_library->contentHash(bookId);
    if (!m_books.contains(hash)) return false;
    if (m_running && m_job.kind == Kind::Download && m_job.bookId == bookId) {
        m_job.asked = true;
        return true;
    }
    m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(), [bookId](const Job& j) { return j.kind == Kind::Download && j.bookId == bookId; }),
                  m_queue.end());
    Job j{Kind::Download, bookId, hash, QFileInfo(b.path.mid(kSyncPrefix.size())).suffix().toLower(), b.title};
    j.size = m_books.value(hash).size;
    j.asked = true;
    m_queue.prepend(j);
    // A book upload or a download nobody is waiting for: stopped now (planned again), the book being opened first.
    if (m_running && (m_job.kind == Kind::UploadBook || (m_job.kind == Kind::Download && !m_job.asked))) {
        m_requeue = true;
        m_drive->cancelTransfer();
        return true;
    }
    next();
    return true;
}

QString BookFiles::savePath(const Job& j) const
{
    const LibraryBook b = m_library->book(j.bookId);
    QString base = safeName(b.title);
    const QString author = safeName(b.author);
    if (!base.isEmpty() && !author.isEmpty() && base.size() + author.size() < 110) base += QStringLiteral(" - ") + author;
    if (base.isEmpty()) base = j.hash.left(16);
    const QString ext = j.ext.isEmpty() ? QString() : QLatin1Char('.') + j.ext;
    const QDir dir(m_folder);
    QString path = dir.filePath(base + ext);
    for (int n = 2; QFileInfo::exists(path); ++n) path = dir.filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(n).arg(ext));
    return path;
}

void BookFiles::next()
{
    if (m_running || !m_drive || !m_library) return;
    if (m_queue.isEmpty()) {
        say(QString(), 0);
        emit idle();
        return;
    }
    if (!m_queue.first().asked && m_allowed && !m_allowed()) {
        say(tr("Books move when this device is on Wi-Fi."), -1);
        return;
    }
    if (!m_queue.first().asked && m_paused) {
        say(tr("Books move to and from Google Drive when no book is open."), -1);
        return;
    }
    m_job = m_queue.takeFirst();
    m_running = true;
    QPointer<BookFiles> self(this);
    const Job j = m_job;
    switch (j.kind) {
    case Kind::Download: {
        const google::DriveFile f = m_books.value(j.hash);
        if (f.id.isEmpty()) {
            emit downloadFailed(j.bookId, tr("This book isn't on Google Drive."));
            finish(QString());
            return;
        }
        if (m_folder.isEmpty() || !QDir().mkpath(m_folder)) {
            const QString e = tr("There's no folder to save books from Google Drive in.");
            emit downloadFailed(j.bookId, e);
            finish(e);
            return;
        }
        const QString to = savePath(j);
        say(tr("Downloading %1…").arg(j.title), 0);
        m_drive->downloadFile(
            f.id, to,
            [self, j](qint64 got, qint64 total) {
                if (self) self->say(tr("Downloading %1…").arg(j.title), total > 0 ? double(got) / double(total) : -1);
            },
            [self, j, to](const QString& error) {
                if (!self) return;
                if (!error.isEmpty()) {
                    if (!self->m_requeue) emit self->downloadFailed(j.bookId, error);
                    self->finish(error);
                    return;
                }
                // The same bytes as the book the other device has, or nothing.
                if (QString::fromLatin1(fileHash(to)) != j.hash) {
                    QFile::remove(to);
                    const QString e = tr("The copy of %1 on Google Drive isn't the same book (its bytes differ).").arg(j.title);
                    emit self->downloadFailed(j.bookId, e);
                    self->finish(e);
                    return;
                }
                self->m_library->setPath(j.bookId, to);
                emit self->downloaded(j.bookId, to);
                self->finish(QString());
            });
        return;
    }
    case Kind::FetchCover:
        m_drive->download(j.driveId, [self, j](const QByteArray& png, const QString& error) {
            if (!self) return;
            if (error.isEmpty() && !png.isEmpty()) {
                self->m_library->setCover(j.bookId, png);
                emit self->coverArrived(j.bookId);
            }
            self->finish(error);
        });
        return;
    case Kind::Remove:
        // Already gone (another device removed it first): fine.
        m_drive->remove(j.driveId, [self](const QString&) {
            if (self) self->finish(QString());
        });
        return;
    case Kind::UploadCover: {
        const QByteArray png = m_library->cover(j.bookId);
        if (png.isEmpty()) {
            finish(QString());
            return;
        }
        m_drive->upload(coverFileName(j.hash), QString(), png, [self, j](const google::DriveFile& file, const QString& error) {
            if (!self) return;
            if (error.isEmpty()) {
                self->m_covers.insert(j.hash, file);
                self->m_sentCovers.insert(j.hash, file);
            }
            self->finish(error);
        });
        return;
    }
    case Kind::UploadBook: {
        ++m_uploadNumber;
        const QString what = tr("Uploading %1 to Google Drive (%2 of %3)…").arg(j.title).arg(m_uploadNumber).arg(qMax(m_uploadNumber, m_uploadCount));
        say(what, 0);
        m_drive->uploadFile(
            bookFileName(j.hash, j.ext), j.path,
            [self, what](qint64 sent, qint64 total) {
                if (self) self->say(what, total > 0 ? double(sent) / double(total) : -1);
            },
            [self, j](const google::DriveFile& file, const QString& error) {
                if (!self) return;
                if (error.isEmpty()) {
                    self->m_books.insert(j.hash, file);
                    self->m_sentBooks.insert(j.hash, file);
                }
                self->finish(error);
            });
        return;
    }
    }
}

void BookFiles::finish(const QString& error)
{
    m_running = false;
    if (m_requeue && error.isEmpty()) {
        // Asked to stop for a book being opened, but it finished first: nothing to do again.
        m_requeue = false;
    } else if (m_requeue) {
        // Stopped for a book being opened: again after it.
        m_requeue = false;
        Job again = m_job;
        int at = 0;
        while (at < m_queue.size() && m_queue.at(at).asked) ++at;
        m_queue.insert(at, again);
        if (again.kind == Kind::UploadBook) --m_uploadNumber;
    } else if (!error.isEmpty()) {
        m_lastError = error;
        // A full Drive takes no more books: the uploads wait for the next sync.
        if (error == QObject::tr("Your Google Drive is full."))
            m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(),
                                         [](const Job& j) { return j.kind == Kind::UploadBook || j.kind == Kind::UploadCover; }),
                          m_queue.end());
    } else if (m_job.kind == Kind::UploadBook || m_job.kind == Kind::Download) {
        m_lastError.clear();
    }
    QTimer::singleShot(0, this, &BookFiles::next);
}

void BookFiles::setPaused(bool on)
{
    if (on == m_paused) return;
    m_paused = on;
    if (on) {
        // A book going up, or one coming down that nobody is waiting for: stopped now, planned again for later.
        if (m_running && !m_job.asked && (m_job.kind == Kind::UploadBook || m_job.kind == Kind::Download)) {
            m_requeue = true;
            m_drive->cancelTransfer();
        }
        return;
    }
    next();
}

void BookFiles::cancel()
{
    m_queue.clear();
    if (m_running) m_drive->cancelTransfer();
}

}  // namespace core
