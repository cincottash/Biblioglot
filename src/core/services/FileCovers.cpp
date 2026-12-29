#include "FileCovers.h"

#include "core/format/Convert.h"
#include "core/format/FormatPlugin.h"
#include "core/zip/ZipArchive.h"

#include <QFileInfo>
#include <QMutexLocker>

namespace core {

namespace {

constexpr qint64 kLargest = 80 * 1024 * 1024;        // a book of another kind is read whole for its cover: not a huge one

}  // namespace

FileCovers::FileCovers(QObject* parent, int readers) : QObject(parent), m_covers(64 * 1024), m_readers(qMax(1, readers))
{
    m_pool.setMaxThreadCount(m_readers);
}

FileCovers::~FileCovers()
{
    m_stop = true;
    m_pool.waitForDone();
}

QImage FileCovers::read(const QString& path, int height)
{
    if (path.isEmpty()) return {};
    if (QFileInfo(path).suffix().compare(QLatin1String("zip"), Qt::CaseInsensitive) == 0) {
        ZipArchive zip;
        if (!zip.openInPlace(path)) return {};
        QString name = convert::coverAmong(zip.names());
        // Without a picture called that: the page may say which one it is ("images/titlepage.jpg", one of 40 of Project
        // Gutenberg's). A page or a text without a cover ends here; a zip of pictures (a comic) is asked below for its first one.
        for (const QString& n : name.isEmpty() ? zip.names() : QStringList()) {
            const bool page = n.endsWith(QLatin1String(".html"), Qt::CaseInsensitive) || n.endsWith(QLatin1String(".htm"), Qt::CaseInsensitive);
            if (!page && !n.endsWith(QLatin1String(".txt"), Qt::CaseInsensitive)) continue;
            if (page) name = convert::coverOfPage(zip.read(n, convert::kPageHead), n);
            if (name.isEmpty() || !zip.contains(name)) return {};
            break;
        }
        if (!name.isEmpty()) return convert::decodeImage(zip.read(name), nullptr, height);
    }
    if (QFileInfo(path).size() > kLargest) return {};
    static QMutex oneAtATime;   // the libraries behind the other formats (PDF, DjVu, CHM) are used by one of these threads only
    QMutexLocker lock(&oneAtATime);
    const std::shared_ptr<Book> book = FormatRegistry::instance().openDetails(path, nullptr);
    if (!book || book->metadata.coverPath.isEmpty()) return {};
    bool ok = false;
    const QByteArray data = book->resource(book->metadata.coverPath, &ok);
    return ok ? convert::decodeImage(data, nullptr, height) : QImage();
}

QImage FileCovers::cover(const QString& path, int height)
{
    if (path.isEmpty() || m_none.contains(path)) return {};
    const Read* have = m_covers.object(path);
    if (have && have->height >= height) return have->image;
    const QImage smaller = have ? have->image : QImage();
    if (m_asked.value(path) < height) {
        m_asked.insert(path, height);
        {
            QMutexLocker lock(&m_mutex);
            m_wanted.removeIf([&path](const Wanted& w) { return w.path == path; });
            m_wanted << Wanted{path, height};
        }
        start();
        emit asked();
    }
    return smaller;
}

void FileCovers::expect(const QStringList& paths, int height)
{
    QList<Wanted> next;
    for (const QString& path : paths) {
        if (path.isEmpty() || m_none.contains(path)) continue;
        const Read* have = m_covers.object(path);
        if (!have || have->height < height) next << Wanted{path, height};
    }
    {
        QMutexLocker lock(&m_mutex);
        // Those not begun yet are forgotten; one being read now isn't read a second time.
        for (const Wanted& w : std::as_const(m_wanted)) m_asked.remove(w.path);
        m_wanted.clear();
        for (const Wanted& w : std::as_const(next)) {
            if (m_asked.value(w.path) >= w.height) continue;
            m_asked.insert(w.path, w.height);
            m_wanted << w;
        }
    }
    start();
}

int FileCovers::waiting() const
{
    QMutexLocker lock(&m_mutex);
    return int(m_wanted.size());
}

void FileCovers::start()
{
    QMutexLocker lock(&m_mutex);
    while (m_working < m_readers && m_working < m_wanted.size()) {
        ++m_working;
        m_pool.start([this] { work(); });
    }
}

void FileCovers::work()
{
    for (;;) {
        Wanted w;
        {
            QMutexLocker lock(&m_mutex);
            if (m_stop || m_wanted.isEmpty()) {
                --m_working;
                return;
            }
            w = m_wanted.takeFirst();
        }
        const QImage image = read(w.path, w.height);
        QMetaObject::invokeMethod(
            this,
            [this, w, image] {
                if (m_asked.value(w.path) == w.height) m_asked.remove(w.path);
                if (image.isNull()) m_none.insert(w.path);
                else m_covers.insert(w.path, new Read{image, w.height}, qMax<qsizetype>(1, image.sizeInBytes() / 1024));
                emit ready(w.path);
            },
            Qt::QueuedConnection);
    }
}

}  // namespace core
