#include "BookInsides.h"

#include "core/format/FormatPlugin.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QLocale>
#include <QRegularExpression>
#include <QtConcurrent>

namespace core {

namespace {

// Of these the text is there at once. (A PDF's or a scanned book's is worked out page by page, which takes long.)
bool hasText(const QFileInfo& file)
{
    static const QStringList kinds{QStringLiteral("epub"), QStringLiteral("kepub"), QStringLiteral("fb2"), QStringLiteral("fbz"), QStringLiteral("mobi"),
                                   QStringLiteral("azw3"), QStringLiteral("azw"), QStringLiteral("prc"), QStringLiteral("htmlz"), QStringLiteral("html"),
                                   QStringLiteral("htm"), QStringLiteral("xhtml"), QStringLiteral("txt"), QStringLiteral("docx"), QStringLiteral("odt"),
                                   QStringLiteral("rtf")};
    return kinds.contains(file.suffix().toLower()) || file.fileName().endsWith(QLatin1String(".fb2.zip"), Qt::CaseInsensitive);
}

QString descriptionOf(const Book& book)
{
    QString d = book.metadata.description.trimmed();
    if (d.contains(QLatin1Char('<'))) {   // written as HTML in many EPUB files
        static const QRegularExpression breaks(QStringLiteral("</p>|<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
        d.replace(breaks, QStringLiteral("\n")).remove(tags);
    }
    d.replace(QLatin1String("&amp;"), QLatin1String("&")).replace(QLatin1String("&nbsp;"), QLatin1String(" ")).replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&#39;"), QLatin1String("'"));
    d = d.trimmed();
    return d.size() > 4000 ? d.left(4000).trimmed() + QChar(0x2026) : d;
}

}  // namespace

QString detailsDate(const QDate& day)
{
    static const QRegularExpression weekday(QStringLiteral("dddd[,.]?\\s*|[,.]?\\s*dddd"));
    QString format = QLocale().dateFormat(QLocale::LongFormat);
    return QLocale().toString(day, format.remove(weekday).trimmed());
}

BookInsides readInsides(const QString& path, const QString& language, const std::atomic<bool>* stop)
{
    BookInsides out;
    const std::shared_ptr<Book> book = FormatRegistry::instance().openDetails(path, nullptr);
    if (!book) return out;
    out.description = descriptionOf(*book);
    out.dialect = dialectOf(*book, language, stop);
    return out;
}

void BookInsidesReader::stop()
{
    if (m_stop) *m_stop = true;
    m_stop.reset();
}

void BookInsidesReader::read(const QString& path, const QString& language)
{
    stop();
    const QFileInfo file(path);
    if (path.isEmpty() || !hasText(file) || !file.exists() || file.size() > 200 * 1024 * 1024) return;
    m_stop = std::make_shared<std::atomic<bool>>(false);
    auto* watch = new QFutureWatcher<BookInsides>(this);
    connect(watch, &QFutureWatcher<BookInsides>::finished, this, [this, watch, stop = m_stop] {
        watch->deleteLater();
        if (!*stop) emit ready(watch->result());
    });
    watch->setFuture(QtConcurrent::run([path, language, stop = m_stop] { return readInsides(path, language, stop.get()); }));
}

}  // namespace core
