#include "Importer.h"
#include <algorithm>
#include <QFile>
#include <QCryptographicHash>

#include "core/format/Convert.h"
#include "core/format/FormatPlugin.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QTimer>

namespace core {

Importer::Importer(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);   // one book at a time, in order; the reader's own layout has the other threads
}

Importer::~Importer()
{
    m_stop = true;
    m_room.wakeAll();
    m_pool.waitForDone();
}

void Importer::tell(std::function<void()> step)
{
    QMutexLocker lock(&m_mutex);
    while (m_steps.size() >= 12 && !m_stop) m_room.wait(&m_mutex, 100);
    m_steps.enqueue(std::move(step));
    if (std::exchange(m_delivering, true)) return;
    QMetaObject::invokeMethod(this, &Importer::deliver, Qt::QueuedConnection);
}

void Importer::deliver()
{
    QElapsedTimer t;
    t.start();
    while (true) {
        std::function<void()> step;
        {
            QMutexLocker lock(&m_mutex);
            if (m_steps.isEmpty()) {
                m_delivering = false;
                return;
            }
            step = m_steps.dequeue();
            m_room.wakeAll();
        }
        step();
        if (t.elapsed() >= 20) break;
    }
    QTimer::singleShot(1, this, &Importer::deliver);   // the window's own events come first
}

QByteArray Importer::thumbnail(const Book& book, int height)
{
    if (book.metadata.coverPath.isEmpty()) return {};
    bool ok = false;
    const QByteArray data = book.resource(book.metadata.coverPath, &ok);
    if (!ok) return {};
    const QImage img = convert::decodeImage(data, nullptr, height);
    if (img.isNull()) return {};
    QByteArray png;
    QBuffer out(&png);
    out.open(QIODevice::WriteOnly);
    img.save(&out, "PNG");
    return png;
}

QByteArray fileHash(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return {};
    return h.result().toHex();
}

void Importer::add(const QStringList& filesOrFolders) { add(filesOrFolders, {}); }

void Importer::cancel()
{
    for (const auto& job : std::as_const(m_jobs)) *job = true;
}

void Importer::add(const QStringList& filesOrFolders, const QSet<QString>& skip)
{
    ++m_running;
    const auto cancelled = std::make_shared<std::atomic<bool>>(false);
    m_jobs << cancelled;
    m_pool.start([this, filesOrFolders, skip, leftOut = m_leftOut, cancelled] {
        const auto stopped = [this, &cancelled] { return m_stop || *cancelled; };
        // Expand folders into the book files inside them.
        const QStringList suffixes = FormatRegistry::instance().fileSuffixes();
        QStringList patterns;
        for (const QString& s : suffixes) patterns << QStringLiteral("*.") + s;
        // Named as a book: a file, without asking the disk about it. (Asked about each of 78,000 files, a busy hard disk
        // was silent for minutes before the first book was read: 2026-12-29.)
        const QSet<QString> known(suffixes.cbegin(), suffixes.cend());
        const auto namedAsBook = [&known](const QString& p) {
            const qsizetype dot = p.lastIndexOf(QLatin1Char('.'));
            return dot > 0 && known.contains(p.mid(dot + 1).toLower());
        };
        QStringList files;
        for (const QString& p : filesOrFolders) {
            if (stopped()) break;
            if (namedAsBook(p)) {
                files << p;
                continue;
            }
            const QFileInfo fi(p);
            if (fi.isDir()) {
                const QString root = fi.canonicalFilePath() + QLatin1Char('/');
                QStringList without;
                for (const QString& f : leftOut) {
                    const QString c = QFileInfo(f).canonicalFilePath();
                    if (c.startsWith(root, Qt::CaseInsensitive)) without << QDir(p).filePath(c.mid(root.size())) + QLatin1Char('/');
                }
                if (without.isEmpty()) {
                    QDirIterator it(p, patterns, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
                    while (it.hasNext() && !stopped()) files << it.next();
                    continue;
                }
                // Folder by folder, never into one left out (tens of thousands of files on a slow disk).
                QStringList folders{p};
                while (!folders.isEmpty() && !stopped()) {
                    const QDir dir(folders.takeLast());
                    for (const QFileInfo& f : dir.entryInfoList(patterns, QDir::Files | QDir::NoSymLinks)) files << f.filePath();
                    for (const QFileInfo& f : dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                        const QString inside = f.filePath() + QLatin1Char('/');
                        if (std::none_of(without.cbegin(), without.cend(), [&](const QString& w) { return inside.compare(w, Qt::CaseInsensitive) == 0; })) folders << f.filePath();
                    }
                }
            } else {
                files << p;
            }
        }
        if (!skip.isEmpty())
            files.erase(std::remove_if(files.begin(), files.end(), [&](const QString& f) { return skip.contains(QFileInfo(f).canonicalFilePath()); }),
                        files.end());
        files.sort(Qt::CaseInsensitive);
        int done = 0, bad = 0;
        for (const QString& f : files) {
            if (stopped()) break;
            tell([this, done, n = int(files.size()), name = QFileInfo(f).fileName()] { emit progress(done, n, name); });
            QString error;
            std::shared_ptr<Book> book = FormatRegistry::instance().openDetails(f, &error);
            if (!book) {
                ++bad;
                tell([this, f, error] { emit failed(f, error); });
            } else {
                ImportedBook ib{f, book->metadata, thumbnail(*book), fileHash(f)};
                tell([this, ib] { emit bookRead(ib); });
            }
            ++done;
        }
        tell([this, done, bad, n = int(files.size()), cancelled] {
            emit progress(n, n, QString());
            --m_running;
            m_jobs.removeOne(cancelled);
            m_cancelled = *cancelled;
            emit finished(done - bad, bad);
        });
    });
}

}  // namespace core
