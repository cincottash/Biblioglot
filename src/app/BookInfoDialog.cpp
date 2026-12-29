#include "BookInfoDialog.h"

#include "LibraryRows.h"
#include "ListFetchRow.h"

#include "core/format/FormatPlugin.h"
#include "core/services/FileCovers.h"

#include <QFileInfo>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent>

using core::GutenbergFacts;

namespace {

constexpr int kCoverWidth = 176, kCoverHeight = 264, kTextWidth = 440;

// Project Gutenberg's categories (72 on 2026-12-29); another one shows as it is.
constexpr const char* kTopics[] = {
    QT_TRANSLATE_NOOP("BookInfoDialog", "Adventure"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "American Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Archaeology & Anthropology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Architecture"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Art"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Biographies"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "British Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Business/Management"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Children & Young Adult Reading"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Classics of Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Cooking & Drinking"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Crime, Thrillers and Mystery"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Drugs/Alcohol/Pharmacology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Economics"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Encyclopedias/Dictionaries/Reference"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Engineering & Technology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Environmental Issues"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Essays, Letters & Speeches"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Fashion"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "French Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Gender & Sexuality Studies"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "German Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Health & Medicine"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Historical Novels"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - American"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Ancient"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - British"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Early Modern (c. 1450-1750)"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - European"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Medieval/Middle Ages"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Modern (1750+)"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Other"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Religious"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Royalty"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Schools & Universities"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "History - Warfare"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "How To ..."),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Humour"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Journalism/Media/Writing"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Journals"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Language & Communication"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Law & Criminology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Literature - Other"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Mathematics"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Music"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Mythology, Legends & Folklore"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Nature/Gardening/Animals"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Novels"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Nutrition"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Old Age & the Elderly"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Parenthood & Family Relations"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Philosophy & Ethics"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Plays/Films/Dramas"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Poetry"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Politics"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Psychiatry/Psychology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Religion/Spirituality"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Reports & Conference Proceedings"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Research Methods/Statistics/Information Sys"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Romance"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Russian Literature"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Science - Biology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Science - Chemistry/Biochemistry"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Science - Earth/Agricultural/Farming"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Science - Physics"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Science-Fiction & Fantasy"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Sexuality & Erotica"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Short Stories"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Sociology"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Sports/Hobbies"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Teaching & Education"),
    QT_TRANSLATE_NOOP("BookInfoDialog", "Travel Writing"),
};

QString date(const QDate& d)   // "December 25, 2013": without the day of the week
{
    static const QRegularExpression weekday(QStringLiteral("dddd[,.]?\\s*|[,.]?\\s*dddd"));
    QString format = QLocale().dateFormat(QLocale::LongFormat);
    return QLocale().toString(d, format.remove(weekday).trimmed());
}

}  // namespace

QString BookInfoDialog::topicTitle(const QString& topic)
{
    for (const char* t : kTopics)
        if (topic == QLatin1String(t)) return tr(t);
    return topic;
}

QString BookInfoDialog::levelName(int level)
{
    switch (level) {
    case 0: return tr("Very Easy");
    case 1: return tr("Easy");
    case 2: return tr("Fairly Easy");
    case 3: return tr("Medium");
    case 4: return tr("Fairly Difficult");
    case 5: return tr("Difficult");
    case 6: return tr("Very Difficult");
    default: return {};
    }
}

QString BookInfoDialog::readingLevel(int ease) { return levelName(GutenbergFacts::levelOf(ease)); }

QString BookInfoDialog::yearsShown(const QString& years)
{
    const QChar dash(0x2013);
    if (years.startsWith(dash)) return tr("died %1").arg(years.mid(1));
    if (years.endsWith(dash)) return tr("born %1").arg(years.chopped(1));
    return years;
}

QStringList BookInfoDialog::topicsShown(const core::GutenbergBook& b)
{
    QStringList out;
    auto add = [&out](const QString& t) {
        if (!t.isEmpty() && !out.contains(t, Qt::CaseInsensitive)) out << t;
    };
    for (const QString& t : b.topics) add(topicTitle(t));
    // "Envy -- Fiction" is about envy; "United States -- History -- Civil War" keeps its parts.
    static const QRegularExpression kindOnly(QStringLiteral("^(?:(?:Juvenile )?(?:fiction|poetry|drama|literature)|Early works to \\d+|Texts)$"), QRegularExpression::CaseInsensitiveOption);
    for (const QString& s : b.subjects) {
        QStringList parts = s.split(QStringLiteral(" -- "), Qt::SkipEmptyParts);
        while (parts.size() > 1 && kindOnly.match(parts.last().trimmed()).hasMatch()) parts.removeLast();
        QString t = parts.value(0).trimmed();
        if (parts.size() > 1) t += QStringLiteral(": ") + parts.mid(1).join(QStringLiteral(", "));
        add(t);
    }
    return out.mid(0, 10);
}

BookInfoDialog::BookInfoDialog(const BookInfo& info, GutenbergFacts* facts, const Theme& theme, QWidget* parent)
    : QDialog(parent), m_info(info), m_theme(theme), m_facts(facts), m_covers(new core::FileCovers(this, 1))
{
    setWindowTitle(tr("Details"));
    setProperty("testId", "bookInfoDialog");
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(22, 22, 14, 18);
    lay->setSpacing(14);
    auto* top = new QHBoxLayout;
    top->setSpacing(22);
    m_cover = new QLabel;
    m_cover->setFixedSize(kCoverWidth, kCoverHeight);
    m_cover->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_cover->setProperty("testId", "infoCover");
    top->addWidget(m_cover, 0, Qt::AlignTop);
    m_scroll = new QScrollArea;
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    top->addWidget(m_scroll, 1);
    lay->addLayout(top, 1);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    buttons->setContentsMargins(0, 0, 8, 0);
    m_said = new QLabel;
    m_said->setObjectName(QStringLiteral("Muted"));
    m_said->setTextFormat(Qt::PlainText);
    m_said->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // a long name is cut, never the window made wider
    m_said->setProperty("testId", "infoSaid");
    buttons->addWidget(m_said, 1);
    m_add = new QPushButton(tr("Add to Collection"));
    m_add->setObjectName(QStringLiteral("DropDown"));
    m_add->setAutoDefault(false);
    m_add->setProperty("testId", "infoAdd");
    m_add->hide();
    buttons->addWidget(m_add);
    auto* close = new QPushButton(tr("Close"));
    close->setAutoDefault(false);
    close->setProperty("testId", "infoClose");
    buttons->addWidget(close);
    m_open = new QPushButton(tr("Open"));
    m_open->setObjectName(QStringLiteral("Primary"));
    m_open->setDefault(true);
    m_open->setProperty("testId", "infoOpen");
    buttons->addWidget(m_open);
    lay->addLayout(buttons);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_open, &QPushButton::clicked, this, [this] {
        const int id = m_info.id;
        accept();
        emit openRequested(id);
    });
    connect(m_covers, &core::FileCovers::ready, this, [this](const QString& path) {
        if (path == m_info.path) showCover(m_covers->cover(path, qRound(kCoverHeight * devicePixelRatioF())));
    });
    fill();
    m_open->setFocus();
    fit();
    readDescription();
}

BookInfoDialog::~BookInfoDialog() = default;

void BookInfoDialog::setCollections(std::function<void(QMenu*)> fill)
{
    auto* menu = new QMenu(m_add);
    menu->setProperty("testId", "infoCollections");
    connect(menu, &QMenu::aboutToShow, menu, [menu, fill = std::move(fill)] {
        menu->clear();
        fill(menu);
    });
    m_add->setMenu(menu);
    m_add->show();
}

void BookInfoDialog::say(const QString& text)
{
    m_said->setText(m_said->fontMetrics().elidedText(text, Qt::ElideMiddle, m_said->width()));
    m_said->setToolTip(text);
}

void BookInfoDialog::setInfo(const BookInfo& info)
{
    const bool other = info.id != m_info.id;
    m_info = info;
    if (other) m_description.clear();
    fill();
    fit();
    if (other) readDescription();
}

void BookInfoDialog::showCover(const QImage& image)
{
    const qreal dpr = devicePixelRatioF();
    QPixmap pm((QSizeF(kCoverWidth, kCoverHeight) * dpr).toSize());
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    QRectF at(0, 0, kCoverWidth, kCoverHeight);
    QPainterPath shape;
    if (!image.isNull()) {
        QSizeF s = image.size();
        s.scale(at.size(), Qt::KeepAspectRatio);
        at = QRectF((kCoverWidth - s.width()) / 2, 0, s.width(), s.height());
        shape.addRoundedRect(at, 5, 5);
        p.setClipPath(shape);
        p.drawImage(at, image);
        p.setClipping(false);
        p.setPen(QPen(m_theme.line, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(at.adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
    } else {
        drawnCover(&p, at, m_info.title, m_info.author, m_theme, kCoverWidth / 144.0);
    }
    p.end();
    m_cover->setPixmap(pm);
}

void BookInfoDialog::fill()
{
    const core::GutenbergBook& g = m_info.gutenberg;
    QImage image = m_info.cover;
    if (image.isNull() && !m_info.path.isEmpty()) image = m_covers->cover(m_info.path, qRound(kCoverHeight * devicePixelRatioF()));
    showCover(image);
    m_open->setEnabled(m_info.id != 0);

    if (QWidget* old = m_scroll->takeWidget()) {
        old->setParent(nullptr);
        old->deleteLater();
    }
    m_fetch = nullptr;
    m_body = new QWidget;
    m_body->setAutoFillBackground(false);
    auto* lay = new QVBoxLayout(m_body);
    lay->setContentsMargins(0, 0, 8, 0);
    lay->setSpacing(4);
    auto text = [&](const QString& s, const char* id, bool muted = false) {
        auto* l = new QLabel(s);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        if (muted) l->setObjectName(QStringLiteral("Muted"));
        l->setProperty("testId", id);
        return l;
    };
    auto* title = text(m_info.title, "infoTitle");
    title->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600;"));
    lay->addWidget(title);
    auto people = [](const QList<core::GutenbergBook::Person>& all) {
        QStringList out;
        for (const auto& p : all) out << (p.years.isEmpty() ? p.name : p.name + QStringLiteral(", ") + yearsShown(p.years));
        return out.join(QStringLiteral("; "));
    };
    const QString author = g.authors.isEmpty() ? m_info.author : people(g.authors);
    if (!author.isEmpty()) lay->addWidget(text(author, "infoAuthor", true));
    lay->addSpacing(8);

    auto* facts = new QGridLayout;
    facts->setHorizontalSpacing(18);
    facts->setVerticalSpacing(5);
    facts->setColumnStretch(1, 1);
    auto row = [&](const QString& name, const QString& value, const char* id, const QString& tip = {}) {
        if (value.isEmpty()) return;
        auto* n = new QLabel(name);
        n->setObjectName(QStringLiteral("Muted"));
        n->setToolTip(tip);
        auto* v = text(value, id);
        v->setToolTip(tip);
        const int r = facts->rowCount();
        facts->addWidget(n, r, 0, Qt::AlignTop);
        facts->addWidget(v, r, 1);
    };
    const QLocale loc;
    row(tr("Translator"), people(g.translators), "infoTranslator");
    row(tr("Language"), m_info.language.isEmpty() ? QString() : librarytext::languageName(m_info.language), "infoLanguage");
    if (const QString level = readingLevel(g.ease); !level.isEmpty())
        row(tr("Reading Level"), tr("%1 (%2 of 100)").arg(level, loc.toString(qBound(0, qRound(g.ease / 10.0), 100))), "infoLevel",
            tr("How easy the text is to read, by the length of its words and sentences: 100 is the easiest. Worked out by Project Gutenberg."));
    if (g.downloads >= 0) row(tr("Popularity"), g.downloads == 1 ? tr("1 download in 30 days") : tr("%1 downloads in 30 days").arg(loc.toString(g.downloads)), "infoPopularity");
    row(tr("Topics"), topicsShown(g).join(QChar(0xA0) + QStringLiteral("· ")), "infoTopics");   // no line begins with a dot
    if (g.issued.isValid()) row(tr("Published Online"), date(g.issued), "infoIssued");
    row(tr("Progress"), m_info.progress, "infoProgress");
    row(tr("Added"), m_info.added, "infoAdded");
    lay->addLayout(facts);

    const QString description = !g.description.isEmpty() ? g.description : m_description;
    if (!description.isEmpty()) {
        lay->addSpacing(8);
        lay->addWidget(text(description, "infoDescription"));
        if (g.generated && !g.description.isEmpty()) {
            auto* source = text(tr("Description generated by Project Gutenberg"), "infoSource", true);
            source->setStyleSheet(QStringLiteral("font-size: 12px;"));
            lay->addWidget(source);
        }
    }
    if (g.number > 0 && ListFetchRow::wanted(m_facts)) {
        lay->addSpacing(10);
        m_fetch = new ListFetchRow(m_facts, tr("Its description, reading level and popularity are in Project Gutenberg's full list. It is downloaded once, for all of its books."));
        lay->addWidget(m_fetch);
    }
    lay->addStretch(1);
    m_scroll->setWidget(m_body);
    m_body->show();
}

void BookInfoDialog::fit()
{
    // As high as its text, from a little more than the cover to most of the window.
    const int width = kTextWidth;
    const int wanted = m_body->layout()->hasHeightForWidth() ? m_body->layout()->totalHeightForWidth(width) : m_body->sizeHint().height();
    const int most = qMax(kCoverHeight + 20, (parentWidget() ? parentWidget()->window()->height() - 60 : 700) - 110);
    const int height = qBound(kCoverHeight + 6, wanted + 4, most);
    const int extra = wanted + 4 > most ? style()->pixelMetric(QStyle::PM_ScrollBarExtent) : 0;
    m_scroll->setMinimumSize(300, qMin(height, kCoverHeight));
    resize(22 + kCoverWidth + 22 + width + extra + 14, 22 + height + 14 + m_open->sizeHint().height() + 18);
}

void BookInfoDialog::readDescription()
{
    // Another kind of book may have one inside its file.
    if (m_info.gutenberg.number > 0 || m_info.path.isEmpty()) return;
    static const QStringList kinds{QStringLiteral("epub"), QStringLiteral("fb2"), QStringLiteral("mobi"), QStringLiteral("azw3"), QStringLiteral("azw"), QStringLiteral("htmlz")};
    const QFileInfo fi(m_info.path);
    if (!kinds.contains(fi.suffix().toLower()) || !fi.exists() || fi.size() > 200 * 1024 * 1024) return;
    auto* watch = new QFutureWatcher<QString>(this);
    connect(watch, &QFutureWatcher<QString>::finished, this, [this, watch, id = m_info.id] {
        const QString found = watch->result();
        watch->deleteLater();
        if (found.isEmpty() || id != m_info.id) return;
        m_description = found;
        fill();
        fit();
    });
    watch->setFuture(QtConcurrent::run([path = m_info.path]() -> QString {
        const auto book = core::FormatRegistry::instance().openDetails(path, nullptr);
        if (!book) return {};
        QString d = book->metadata.description.trimmed();
        if (d.contains(QLatin1Char('<'))) {   // written as HTML in many EPUB files
            static const QRegularExpression breaks(QStringLiteral("</p>|<br\\s*/?>"), QRegularExpression::CaseInsensitiveOption);
            static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
            d.replace(breaks, QStringLiteral("\n")).remove(tags);
        }
        d.replace(QLatin1String("&amp;"), QLatin1String("&")).replace(QLatin1String("&nbsp;"), QLatin1String(" ")).replace(QLatin1String("&quot;"), QLatin1String("\"")).replace(QLatin1String("&#39;"), QLatin1String("'"));
        d = d.trimmed();
        return d.size() > 4000 ? d.left(4000).trimmed() + QChar(0x2026) : d;
    }));
}
