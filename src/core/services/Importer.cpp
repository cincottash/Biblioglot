#include "Importer.h"
#include <algorithm>
#include <QFile>
#include <QCryptographicHash>

#include "core/format/Convert.h"
#include "core/format/FormatPlugin.h"

#include <QBuffer>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>

namespace core {

Importer::Importer(QObject* parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);   // one book at a time, in order; the reader's own layout has the other threads
}

Importer::~Importer()
{
    m_stop = true;
    m_pool.waitForDone();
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

void Importer::add(const QStringList& filesOrFolders, const QSet<QString>& skip)
{
    ++m_running;
    m_stop = false;
    m_pool.start([this, filesOrFolders, skip, leftOut = m_leftOut] {
        // Expand folders into the book files inside them.
        const QStringList suffixes = FormatRegistry::instance().fileSuffixes();
        QStringList patterns;
        for (const QString& s : suffixes) patterns << QStringLiteral("*.") + s;
        QStringList files;
        for (const QString& p : filesOrFolders) {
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
                    while (it.hasNext() && !m_stop) files << it.next();
                    continue;
                }
                // Folder by folder, never into one left out (tens of thousands of files on a slow disk).
                QStringList folders{p};
                while (!folders.isEmpty() && !m_stop) {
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
            if (m_stop) break;
            QMetaObject::invokeMethod(this, [this, done, n = int(files.size()), name = QFileInfo(f).fileName()] { emit progress(done, n, name); },
                                      Qt::QueuedConnection);
            QString error;
            std::shared_ptr<Book> book = FormatRegistry::instance().openDetails(f, &error);
            if (!book) {
                ++bad;
                QMetaObject::invokeMethod(this, [this, f, error] { emit failed(f, error); }, Qt::QueuedConnection);
            } else {
                ImportedBook ib{f, book->metadata, thumbnail(*book), fileHash(f)};
                QMetaObject::invokeMethod(this, [this, ib] { emit bookRead(ib); }, Qt::QueuedConnection);
            }
            ++done;
        }
        QMetaObject::invokeMethod(this, [this, done, bad, n = int(files.size())] {
            emit progress(n, n, QString());
            --m_running;
            emit finished(done - bad, bad);
        }, Qt::QueuedConnection);
    });
}

}  // namespace core
