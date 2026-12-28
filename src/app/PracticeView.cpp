#include "PracticeView.h"

#include "core/practice/Session.h"

#include "DictionaryPopup.h"
#include "ElidingComboBox.h"
#include "FoldCards.h"
#include "Icons.h"
#include "MeaningDialog.h"
#include "ResizeGrips.h"
#include "WordDetailsDialog.h"
#include "SegmentedTabs.h"
#include "Settings.h"
#include "SlowMoments.h"
#include "SpeakTool.h"
#include "TranslateTool.h"

#include "AppearancePanel.h"
#include "AppData.h"
#include <QDialogButtonBox>
#include <QDir>
#include <QGuiApplication>
#include <memory>

#include "core/layout/PageTurn.h"
#include "core/practice/Answer.h"
#include "core/translate/DictionaryCardHtml.h"
#include "core/translate/LanguagePacks.h"
#include "core/translate/MeaningLookups.h"
#include "core/translate/OfflineDictionary.h"
#include "core/translate/TranslationService.h"

#include <QApplication>
#include <QDesktopServices>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QFontMetrics>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QInputDialog>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QSlider>
#include <QTimer>
#include <QSpinBox>
#include <QVariantAnimation>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QPainter>
#include <QStyle>
#include <QStyledItemDelegate>

#include <cmath>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>

using core::practice::Rating;

namespace {

// The Word List's orders: the Sort box's entry and its two directions, ascending and descending (the owner's request,
// 2026-12-10: "just make the asc/desc a toggle so we can cut the drop down options in half"). An order with one
// direction has the same key three times. The keys are the settings' (wordListSort), as before.
struct SortOrder {
    const char* box;
    const char* up;
    const char* down;
};
// Recently Looked Up goes both ways since 2026-12-16 (the owner: "looked up date, with an option to make it asc/desc
// so we kill 2 options in 1"): the latest first, or the ones not looked up for longest.
constexpr SortOrder kSortOrders[] = {{"recent", "recent-oldest", "recent"}, {"newest", "oldest", "newest"},
                                     {"az", "az", "za"},                  {"meaning", "meaning", "meaning-za"},
                                     {"book", "book", "book-reverse"},    {"lookups", "lookups-least", "lookups"},
                                     {"starred", "starred", "starred"}};
const SortOrder* sortOrderOf(const QString& key)
{
    for (const SortOrder& o : kSortOrders)
        if (key == QLatin1String(o.up) || key == QLatin1String(o.down)) return &o;
    return nullptr;
}

// The Word List's other meanings (the owner's request, 2026-12-08: "the ability to show multiple meanings in the
// wordlist page, some sort of dropdown to see alternate meanings"): a small "+2 ▾" button at the right of the Meaning
// cell, opening the word's meanings to choose from. The same button in the Page cell opens every place the word was
// looked up in, in every book (the owner's request, 2026-12-10: "I can have highlighted the word in multiple books and in
// multiple locations, currently I can only go to the most recent lookup location").
constexpr int kChipRole = Qt::UserRole + 1;   // how many more the cell has: other meanings, other places
// The word has no meaning yet: its cell offers to find one (Change Meaning), in the link color (the owner's report,
// 2026-12-08: "some of the meanings in my word list are still empty").
constexpr int kNoMeaningRole = Qt::UserRole + 2;
QString findMeaningText() { return QCoreApplication::translate("PracticeView", "Find a Meaning…"); }
QString meaningsChipText(int count) { return QStringLiteral("+%1 ▾").arg(count); }
int meaningsChipWidth(const QFontMetrics& fm, int count) { return fm.horizontalAdvance(meaningsChipText(count)) + 16; }
// Where the button is in a cell.
QRect meaningsChipRect(const QRect& cell, const QFontMetrics& fm, int count)
{
    const int w = meaningsChipWidth(fm, count) - 6;
    const int h = qMin(cell.height() - 4, fm.height() + 4);
    return QRect(cell.right() - w - 3, cell.center().y() - h / 2 + 1, w, h);
}

// The Meaning and Page cells: the text, ended before the button when the word has other meanings or places.
class ChipDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.data(kNoMeaningRole).toBool()) {
            QStyleOptionViewItem opt = option;
            initStyleOption(&opt, index);
            opt.text.clear();
            const QWidget* w = opt.widget;
            (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);
            const bool selected = opt.state & QStyle::State_Selected;
            QFont f = opt.font;
            f.setUnderline(!selected);
            const QFontMetrics fm(f);
            p->save();
            p->setFont(f);
            p->setPen(opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Link));
            const QRect text = opt.rect.adjusted(6, 0, -4, 0);
            p->drawText(text, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(findMeaningText(), Qt::ElideRight, text.width()));
            p->restore();
            return;
        }
        const int count = index.data(kChipRole).toInt();
        if (count <= 0) {
            QStyledItemDelegate::paint(p, option, index);
            return;
        }
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QFontMetrics fm(opt.font);
        const QRect chip = meaningsChipRect(opt.rect, fm, count);
        opt.text = fm.elidedText(opt.text, Qt::ElideRight, qMax(0, chip.left() - opt.rect.left() - 14));
        const QWidget* w = opt.widget;
        (w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &opt, p, w);
        const bool selected = opt.state & QStyle::State_Selected;
        const QColor ink = opt.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        QColor line = ink, text = ink;
        line.setAlpha(100);
        text.setAlpha(selected ? 235 : 180);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(line, 1));
        p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(QRectF(chip).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        p->setPen(text);
        p->setFont(opt.font);
        p->drawText(chip, Qt::AlignCenter, meaningsChipText(count));
        p->restore();
    }
};

// Pages whose size is the page shown, not the largest page: the card (tall in the narrow workspace beside the book)
// made the whole workspace, and so the window, taller than a 700 px screen while the start page showed.
class CurrentPageStack : public QStackedWidget {
public:
    CurrentPageStack()
    {
        connect(this, &QStackedWidget::currentChanged, this, [this] { updateGeometry(); });
    }
    QSize minimumSizeHint() const override { return currentWidget() ? currentWidget()->minimumSizeHint() : QSize(); }
    QSize sizeHint() const override { return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint(); }
};

QLabel* wrapLabel(const char* testId, const char* object = nullptr)
{
    auto* l = new QLabel;
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    l->setProperty("testId", testId);
    if (object) l->setObjectName(QString::fromLatin1(object));
    return l;
}

QString count(int n, const QString& one, const QString& many) { return QStringLiteral("%1 %2").arg(QLocale().toString(n), n == 1 ? one : many); }

// A part of a widget's picture (QWidget::grab), in its own pixels.
QPixmap pictureOf(const QPixmap& whole, const QRect& r)
{
    const qreal d = whole.devicePixelRatio();
    QPixmap out = whole.copy(QRectF(r.x() * d, r.y() * d, r.width() * d, r.height() * d).toRect());
    out.setDevicePixelRatio(d);
    return out;
}

}  // namespace

// A card turning over, or giving way to the next or the one before (the owner's request, 2026-12-09: animations "just
// like for the page turns"): the card's place before and after, drawn as a page turn is (PageTurn.h), over the card
// until the animation ends. Clicks go through to the card under it, which already shows the new side.
class CardTurnLayer : public QWidget {
public:
    explicit CardTurnLayer(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setProperty("testId", "cardTurn");
        hide();
        m_anim.setStartValue(0.0);
        m_anim.setEndValue(1.0);
        QObject::connect(&m_anim, &QVariantAnimation::valueChanged, this, [this] { update(); });
        QObject::connect(&m_anim, &QVariantAnimation::finished, this, [this] { hide(); });
    }
    void start(const QPixmap& from, const QPixmap& to, const QRect& r, const QString& style, int ms, const QString& motion, int direction,
               const Theme& t)
    {
        m_from = from;
        m_to = to;
        m_style = style;
        m_direction = direction;
        setProperty("turnStyle", style);   // tests
        setProperty("turnDirection", direction);
        m_bg = t.bg;
        m_line = t.line;
        m_dark = t.dark;
        setGeometry(r);
        raise();
        show();
        m_anim.stop();
        m_anim.setDuration(qBound(50, ms, 2000));
        m_anim.setEasingCurve(layout::easingForMotion(motion));
        m_anim.start();
    }
    void finish()
    {
        m_anim.stop();
        hide();
    }
    bool running() const { return m_anim.state() == QAbstractAnimation::Running; }
    QString style() const { return m_style; }
    int direction() const { return m_direction; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), m_bg);
        layout::paintPageTurn(p, m_style, m_anim.currentValue().toDouble(), m_direction, false, m_from, m_to, width(), height(), m_bg, m_line, m_dark);
    }

private:
    QVariantAnimation m_anim;
    QPixmap m_from, m_to;
    QString m_style;
    int m_direction = 1;
    QColor m_bg, m_line;
    bool m_dark = true;
};

PracticeView::PracticeView(core::WordLog* log, Settings& settings, QWidget* parent) : QWidget(parent), m_log(log), m_settings(settings)
{
    setObjectName(QStringLiteral("Page"));
    setAttribute(Qt::WA_StyledBackground);
    setFocusPolicy(Qt::StrongFocus);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto* bar = new QWidget;
    bar->setObjectName(QStringLiteral("Bar"));
    bar->setAttribute(Qt::WA_StyledBackground);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(8, 4, 12, 4);
    h->setSpacing(8);
    m_back = new QToolButton;
    m_back->setObjectName(QStringLiteral("Icon"));
    m_back->setFixedSize(40, 40);
    m_back->setIconSize(QSize(20, 20));
    m_back->setToolTip(tr("Back"));
    m_back->setCursor(Qt::PointingHandCursor);
    m_back->setFocusPolicy(Qt::NoFocus);
    m_back->setProperty("testId", "practiceBack");
    h->addWidget(m_back);
    m_heading = new QLabel(tr("Practice"));
    m_heading->setObjectName(QStringLiteral("Title"));
    h->addWidget(m_heading, 1);
    // The sections: one segmented control with icons, its colored pill sliding to the one chosen (the owner's
    // request, 2026-11-28: the plain buttons were "boring").
    m_tabs = new SegmentedTabs;
    m_tabPractice = m_tabs->addTab("cards", tr("Practice"), "tabPractice");
    m_tabList = m_tabs->addTab("list", tr("Word List"), "tabWordList");
    m_tabTranslate = m_tabs->addTab("translate", tr("Translate"), "tabTranslate");
    m_tabTranslate->setToolTip(tr("Type or paste any text and see its translation"));
    m_tabSpeak = m_tabs->addTab("mic", tr("Speak"), "tabSpeak");
    m_tabSpeak->setToolTip(tr("Practice your pronunciation, or have a conversation"));
    h->addWidget(m_tabs);
    // The full window's way back to the panel beside the book (the owner's request, 2026-11-25: the panel's button
    // makes it bigger, and nothing made it smaller again).
    m_beside = new QToolButton;
    m_beside->setObjectName(QStringLiteral("Icon"));
    m_beside->setFixedSize(40, 40);
    m_beside->setIconSize(QSize(20, 20));
    m_beside->setToolTip(tr("Show Beside the Book"));
    m_beside->setCursor(Qt::PointingHandCursor);
    m_beside->setFocusPolicy(Qt::NoFocus);
    m_beside->setProperty("testId", "practiceBeside");
    m_beside->hide();
    h->addWidget(m_beside);
    // A session goes on beside the book (MainWindow hands it over: takeSessionFrom).
    connect(m_beside, &QToolButton::clicked, this, &PracticeView::besideBookRequested);
    lay->addWidget(bar);

    m_pages = new CurrentPageStack;
    m_pages->addWidget(buildStart());
    // The card scrolls when the window is short (beside the book, 700 px tall, it didn't fit). The scroll area never
    // takes the focus, so Space and the arrows still reach the card.
    {
        auto* cardScroll = new QScrollArea;
        cardScroll->setWidgetResizable(true);
        cardScroll->setFrameShape(QFrame::NoFrame);
        cardScroll->setFocusPolicy(Qt::NoFocus);
        cardScroll->viewport()->setAutoFillBackground(false);
        cardScroll->setWidget(buildCard());
        cardScroll->widget()->setAutoFillBackground(false);
        m_pages->addWidget(cardScroll);
        m_cardScroll = cardScroll;
        cardScroll->viewport()->installEventFilter(this);   // a new room for the card: its text fitted again
    }
    m_pages->addWidget(buildDone());
    m_pages->addWidget(buildList());
    m_translateTool = new TranslateTool(m_settings);
    m_translateTool->setWordLog(m_log);
    connect(m_translateTool, &TranslateTool::speakRequested, this, &PracticeView::speakRequested);
    connect(m_translateTool, &TranslateTool::wordAdded, this, [this](int id) {
        m_listDirty = true;
        emit wordSaved(id);
    });
    m_pages->addWidget(m_translateTool);
    m_speakTool = new SpeakTool;
    connect(m_speakTool, &SpeakTool::translationSettingsRequested, this, &PracticeView::translationSettingsRequested);
    m_pages->addWidget(m_speakTool);
    lay->addWidget(m_pages, 1);

    // Leaving keeps a session: Practice again shows the card left (the owner's request, 2026-12-09: "starting flash
    // cards then closing it and reopening it or switching to word list and back should preserve where I left off").
    connect(m_back, &QToolButton::clicked, this, &PracticeView::backRequested);
    connect(m_tabPractice, &QPushButton::clicked, this, [this] {
        if (page() != CardPage) showPractice();
        m_tabPractice->setChecked(true);
    });
    connect(m_tabList, &QPushButton::clicked, this, &PracticeView::showList);
    connect(m_tabTranslate, &QPushButton::clicked, this, &PracticeView::showTranslate);
    connect(m_tabSpeak, &QPushButton::clicked, this, &PracticeView::showSpeak);
}

void PracticeView::showPractice()
{
    if (inSession() && !m_atMenu) resumeCard();
    else showStart();
}

void PracticeView::resumeCard()
{
    if (m_cardTurn) m_cardTurn->finish();
    m_atMenu = false;
    m_pages->setCurrentIndex(CardPage);
    fitCardText();   // Card Text may have changed at the menu
    m_tabPractice->setChecked(true);
    m_tabList->setChecked(false);
    if (m_answer->isVisible() && !m_revealed) m_answer->setFocus();
    else setFocus();
}

void PracticeView::showPracticeMenu()
{
    if (!inSession()) return;
    if (m_cardTurn) m_cardTurn->finish();
    m_atMenu = true;
    showStart();
}

void PracticeView::continueSession()
{
    if (inSession()) resumeCard();
}

void PracticeView::dropSession()
{
    if (m_cardTurn) m_cardTurn->finish();
    const bool showing = page() == CardPage;
    m_queue.clear();
    m_seen.clear();
    m_card = {};
    m_atMenu = false;
    m_revealed = false;
    m_answer->setReadOnly(false);
    if (showing || page() == StartPage) showStart();
}

void PracticeView::takeSessionFrom(PracticeView* other)
{
    if (!other || other == this || !other->inSession()) return;
    if (m_cardTurn) m_cardTurn->finish();
    m_queue = other->m_queue;
    m_seen = other->m_seen;
    m_card = other->m_card;
    m_word = other->m_word;
    m_done = other->m_done;
    m_verdictText = other->m_verdictText;
    m_suggested = other->m_suggested;
    const bool revealed = other->m_revealed;
    other->dropSession();
    m_revealed = false;
    m_pages->setCurrentIndex(CardPage);
    displayCard();
    if (!m_verdictText.isEmpty()) {
        m_verdict->setText(m_verdictText);
        m_verdict->show();
    }
    if (revealed) showBack();
    resumeCard();
}

QWidget* PracticeView::cardTurnLayer() const { return m_cardTurn; }

void PracticeView::settleCardLayout()
{
    // The card's new contents laid out now (not at the next event), so its picture after is the one that will show.
    for (QWidget* w : {static_cast<QWidget*>(m_backBox), m_rateRow, static_cast<QWidget*>(m_cardFrame), m_cardPage})
        if (w && w->layout()) w->layout()->activate();
    if (m_cardFrame && m_cardFrame->layout()) m_cardFrame->layout()->activate();
}

void PracticeView::animateCard(const QString& style, int ms, int direction, const std::function<void()>& change)
{
    if (m_cardTurn) m_cardTurn->finish();   // one still running: done at once
    const bool animate = style != QLatin1String("none") && page() == CardPage && m_cardPage && m_cardPage->isVisible() &&
                         (m_interactive || m_animateInTests) && m_cardTurn;
    if (!animate) {
        change();
        return;
    }
    settleCardLayout();
    const QRect before = m_cardFrame->geometry();
    const QPixmap from = m_cardPage->grab();
    change();
    if (page() != CardPage || !m_cardPage->isVisible()) return;   // the last card gone: the Done page
    settleCardLayout();
    const QRect after = m_cardFrame->geometry();
    const QPixmap to = m_cardPage->grab();
    // The page's whole width at the card's height: a card slides in from the page's edge, not from a cut in the middle
    // (a card turning over turns about the page's middle, which is the card's).
    const QRect u = before.united(after);
    const QRect r = QRect(0, u.top() - 2, m_cardPage->width(), u.height() + 4) & m_cardPage->rect();
    m_cardTurn->start(pictureOf(from, r), pictureOf(to, r), r, style, ms, m_settings.cardMotion, direction, m_theme);
}

void PracticeView::showTranslate()
{
    m_pages->setCurrentIndex(TranslatePage);
    m_tabTranslate->setChecked(true);
}

void PracticeView::showSpeak()
{
    m_pages->setCurrentIndex(SpeakPage);
    m_tabSpeak->setChecked(true);
}

void PracticeView::setTheme(const Theme& t)
{
    m_theme = t;
    m_back->setIcon(icons::icon("back", t.fg));
    m_tabs->setTheme(t);
    m_translateTool->setTheme(t);
    m_speakTool->setTheme(t);
    m_beside->setIcon(icons::icon("collapse", t.fg));   // as the panel's Restore
    showListSort();   // the direction's arrow in the theme's color
    sizeCardButtons();   // another theme, another font: the card's buttons one width again
}

void PracticeView::setCanShowBesideBook(bool on)
{
    m_canShowBeside = on;
    m_beside->setVisible(on && !m_compact);
}

PracticeView::Page PracticeView::page() const { return Page(m_pages->currentIndex()); }

QString PracticeView::languageName() const
{
    QHash<QString, int> n;
    for (const core::WordEntry& w : m_log->words()) ++n[w.language];
    // The commonest language read, other than the reader's own (its words have definitions, not translations).
    QString best;
    int most = 0;
    for (const bool skipOwn : {true, false}) {
        for (auto it = n.cbegin(); it != n.cend(); ++it)
            if (it.value() > most && it.key() != QLatin1String("und") && !(skipOwn && it.key() == core::languages::readerLanguage())) {
                most = it.value();
                best = it.key();
            }
        if (!best.isEmpty()) break;
    }
    if (best.isEmpty()) return tr("Book Language");
    return core::languages::displayTitle(best);
}

QString PracticeView::directionLabel(const QString& d) const
{
    // "Spanish → English"; in Spanish "Español → inglés" (a capital only to start the label).
    const QString lang = languageName();
    const QString mine = core::languages::readerLanguage();
    if (d == QLatin1String("recognize")) return tr("%1 → %2").arg(lang, core::languages::displayName(mine));
    if (d == QLatin1String("recall")) {
        QString bookLang = lang;
        if (!bookLang.isEmpty() && core::languages::displayName(mine) != core::languages::displayTitle(mine)) bookLang[0] = bookLang[0].toLower();
        return tr("%1 → %2").arg(core::languages::displayTitle(mine), bookLang);
    }
    if (d == QLatin1String("definition")) return tr("Definition → Word");
    return tr("Sentence With a Gap → Word");
}

// ---------------------------------------------------------------- Start page

QWidget* PracticeView::buildStart()
{
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    scroll->setWidget(page);
    auto* outer = new QHBoxLayout(page);
    outer->addStretch(1);
    auto* col = new QWidget;
    col->setMaximumWidth(700);
    col->setMinimumWidth(320);
    m_startCol = col;
    m_startOuter = outer;
    outer->addWidget(col, 4);
    outer->addStretch(1);
    auto* lay = new QVBoxLayout(col);
    lay->setContentsMargins(16, 24, 16, 24);
    lay->setSpacing(6);

    // The page as the rest of the app (the owner, 2026-12-16: "the UI in this flashcard section is bad, I want you to
    // redesign it to follow the format and style of the rest of the app and my other preferences"; signed off on
    // mock-ups): its name, how many cards and Start Practice at the top, in reach without scrolling past the choices;
    // then the choices in framed sections that fold and are dragged into any order (FoldCards.h).
    m_startHead = new QBoxLayout(QBoxLayout::LeftToRight);
    m_startHead->setSpacing(12);
    auto* headText = new QVBoxLayout;
    headText->setSpacing(2);
    auto* title = new QLabel(tr("Practice Your Words"));
    QFont tf = title->font();
    tf.setPixelSize(24);
    tf.setWeight(QFont::DemiBold);
    title->setFont(tf);
    m_startTitle = title;
    headText->addWidget(title);
    m_counts = wrapLabel("practiceCounts", "Muted");
    headText->addWidget(m_counts);
    m_startHead->addLayout(headText, 1);
    // Continue Practice: the session left with Practice Menu (the card's page), at the same card.
    auto* startRow = new QHBoxLayout;
    startRow->setSpacing(10);
    m_continue = new QPushButton(tr("Continue Practice"));
    m_continue->setObjectName(QStringLiteral("Primary"));
    m_continue->setCursor(Qt::PointingHandCursor);
    m_continue->setProperty("testId", "continuePractice");
    m_continue->hide();
    connect(m_continue, &QPushButton::clicked, this, &PracticeView::continueSession);
    startRow->addWidget(m_continue);
    m_start = new QPushButton(tr("Start Practice"));
    m_start->setObjectName(QStringLiteral("Primary"));
    m_start->setCursor(Qt::PointingHandCursor);
    m_start->setProperty("testId", "startPractice");
    startRow->addWidget(m_start);
    startRow->addStretch(1);
    m_startHead->addLayout(startRow);
    lay->addLayout(m_startHead);
    m_startHint = wrapLabel("startHint", "Muted");
    lay->addWidget(m_startHint);
    m_empty = wrapLabel("practiceEmpty");
    // The empty list's text in title case (the owner's rule), then how to fill it: highlights only, unless Add
    // Looked-Up Words is on (2026-11-26).
    m_empty->setText(tr("No Words Yet") + QLatin1Char('\n') +
                     tr("While reading, highlight a word (right-click > Highlight): it is saved here, ready to practice."));
    lay->addWidget(m_empty);
    lay->addSpacing(8);

    m_startCards = new CardColumn;
    m_startCards->setProperty("testId", "practiceSections");
    lay->addWidget(m_startCards);
    auto* whatCard = new FoldCard(QStringLiteral("what"), tr("WHAT TO PRACTICE"));
    auto* cardsCard = new FoldCard(QStringLiteral("cards"), tr("CARDS"));
    auto* advancedCard = new FoldCard(QStringLiteral("advanced"), tr("ADVANCED"));
    advancedCard->setSummary(tr("Animations, the card's font and size"));
    for (FoldCard* c : {whatCard, cardsCard, advancedCard}) m_startCards->addCard(c);
    // One grid per card: the names in a column, the choices beside them.
    auto grid = [this](FoldCard* card) {
        auto* g = new QGridLayout;
        g->setHorizontalSpacing(12);
        g->setVerticalSpacing(8);
        g->setColumnStretch(1, 1);
        g->setColumnMinimumWidth(0, 124);   // the names' column: the same in every section, so the choices line up
        m_startGrids << g;                   // (not beside the book: setCompact, where the panel is narrow)
        card->body()->addLayout(g);
        return g;
    };
    // What a choice does, under it (the owner's report, 2026-12-13: "make it more obvious or include an explanation").
    auto hintIn = [this](QGridLayout* g, int row, const char* testId) {
        QLabel* l = wrapLabel(testId, "Muted");
        l->setStyleSheet(QStringLiteral("font-size: 12px; padding: 0 0 2px 0;"));
        g->addWidget(l, row, 1, 1, 2);
        return l;
    };

    QGridLayout* what = grid(whatCard);
    what->addWidget(new QLabel(tr("Words From")), 0, 0);
    m_book = new ElidingComboBox;
    m_book->setProperty("testId", "practiceBook");
    what->addWidget(m_book, 0, 1, 1, 2);
    // The words chosen in the Word List (Practice Selected Words): kept as a deck (the owner's request, 2026-12-10: "a
    // card deck which I can either save or just use temporarily").
    m_saveChosen = new QPushButton(tr("Save as Deck…"));
    m_saveChosen->setObjectName(QStringLiteral("Link"));
    m_saveChosen->setCursor(Qt::PointingHandCursor);
    m_saveChosen->setProperty("testId", "practiceSaveChosen");
    m_saveChosen->setToolTip(tr("Keep these words as a deck, to practice them again later"));
    m_saveChosen->hide();
    what->addWidget(m_saveChosen, 1, 1, 1, 2, Qt::AlignRight);
    connect(m_saveChosen, &QPushButton::clicked, this, &PracticeView::saveChosenAsDeck);
    // (Include Passages isn't offered any more: saved passages are always practised, the owner's choice, 2026-12-16.)
    m_starred = new QCheckBox(tr("Starred Words Only"));
    m_starred->setProperty("testId", "practiceStarred");
    what->addWidget(m_starred, 2, 1, 1, 2);
    hintIn(what, 3, "practiceStarredHint")->setText(tr("Only the words you marked with a star in the Word List."));

    // The cards. Which side shows first is one choice (the owner's request, 2026-12-16: "make it a single box toggle
    // like 'spanish or english first?'"; three check boxes before: the book's language first, the reader's first,
    // Definition → Word, taken out the same day; Sentence With a Gap went on 2026-12-10).
    QGridLayout* how = grid(cardsCard);
    auto segmented = [](std::initializer_list<std::pair<QString, const char*>> tabs) {
        auto* s = new SegmentedTabs;
        for (const auto& [text, id] : tabs) s->addTab("", text, id);
        s->setStretched(true);
        s->setUsualWidth(240);   // narrower in a narrow panel beside the book, down to its names
        s->setMaximumWidth(340);
        return s;
    };
    m_showFirst = segmented({{QString(), "dir-recognize"}, {QString(), "dir-recall"}});
    m_showFirst->setProperty("testId", "practiceShowFirst");
    how->addWidget(new QLabel(tr("Show First")), 0, 0);
    how->addWidget(m_showFirst, 0, 1, 1, 2, Qt::AlignLeft);
    m_showFirstHint = hintIn(how, 1, "practiceShowFirstHint");
    // Answer by turning the card or typing; the card's front; the order (the owner's request, 2026-12-10: two long check
    // boxes were confusing).
    m_answerBy = segmented({{tr("Turn the Card"), "answer-turn"}, {tr("Type It"), "answer-type"}});
    m_answerBy->setProperty("testId", "practiceAnswer");
    m_answerBy->setToolTip(tr("Turn the card over to see the answer, or type the answer and check it"));
    how->addWidget(new QLabel(tr("Answer")), 2, 0);
    how->addWidget(m_answerBy, 2, 1, 1, 2, Qt::AlignLeft);
    // What the card shows before it is turned, said plainly (the owner's report, 2026-12-16: "Card Front: The Word
    // Alone" was confusing).
    m_cardFront = new QComboBox;
    m_cardFront->setProperty("testId", "practiceFront");
    m_cardFront->addItem(tr("Just the Word"), QStringLiteral("word"));
    m_cardFront->addItem(tr("The Word in Its Sentence"), QStringLiteral("sentence"));
    m_cardFront->setToolTip(tr("What the card shows before it is turned: the word, or the word with the sentence it was read in"));
    m_cardFront->setMaximumWidth(340);
    how->addWidget(new QLabel(tr("Front of the Card")), 3, 0);
    how->addWidget(m_cardFront, 3, 1, 1, 2);
    hintIn(how, 4, "practiceFrontHint")->setText(tr("What the card shows before you turn it over."));
    // The order the cards come in; every card is practised (no daily limits).
    how->addWidget(new QLabel(tr("Order")), 5, 0);
    m_order = new QComboBox;
    m_order->setProperty("testId", "practiceOrder");
    m_order->addItem(tr("Random"), QStringLiteral("random"));
    m_order->addItem(tr("Alphabetical"), QStringLiteral("alphabetical"));
    m_order->addItem(tr("Newest First"), QStringLiteral("newest"));
    m_order->addItem(tr("Oldest First"), QStringLiteral("oldest"));
    m_order->addItem(tr("Book Order"), QStringLiteral("book"));
    m_order->setToolTip(tr("Book Order: each book's words in the order they come in the book."));
    m_order->setMaximumWidth(340);
    how->addWidget(m_order, 5, 1, 1, 2);
    // Read aloud on the cards (the owner's request, 2026-12-16); the same switch is in the card's read-aloud settings.
    m_readCards = new QCheckBox(tr("Read Words Aloud on the Cards"));
    m_readCards->setProperty("testId", "practiceReadCards");
    how->addWidget(m_readCards, 6, 1, 1, 2);
    m_readCardsHint = hintIn(how, 7, "practiceReadCardsHint");
    connect(m_readCards, &QCheckBox::toggled, this, [this](bool on) {
        if (on == m_settings.readCardsAloud) return;
        m_settings.readCardsAloud = on;
        emit settingsChanged();
    });

    // Advanced, folded at first (the owner's request, 2026-12-16: "this can be moved to an advanced menu which is
    // collapsed by default"). The card turning over and the next card coming, as the page turns are set (the owner's
    // request, 2026-12-09: "with options to change the animation style and speed, or turn them off").
    auto subTitle = [](const QString& text) {
        auto* l = new QLabel(text);
        l->setStyleSheet(QStringLiteral("font-weight: 600; padding: 4px 0 0 0;"));
        return l;
    };
    advancedCard->body()->addWidget(subTitle(tr("Animations")));
    QGridLayout* anim = grid(advancedCard);
    auto slider = [](const char* id) {
        auto* s = new QSlider(Qt::Horizontal);
        s->setRange(100, 1000);
        s->setSingleStep(50);
        s->setPageStep(100);
        s->setProperty("testId", id);
        return s;
    };
    auto valueLabel = [](const char* id) {
        auto* l = new QLabel;
        l->setObjectName(QStringLiteral("Muted"));
        l->setProperty("testId", id);
        l->setMinimumWidth(QFontMetrics(l->font()).horizontalAdvance(QStringLiteral("0.00 s")) + 4);
        return l;
    };
    m_flipStyle = new QComboBox;
    m_flipStyle->setProperty("testId", "cardFlipStyle");
    AppearancePanel::addPageTurnStyles(m_flipStyle);
    m_flipStyle->setToolTip(tr("How the card turns over to the answer, and back"));
    m_flipMs = slider("cardFlipMs");
    m_flipMs->setToolTip(tr("How long turning the card over takes"));
    m_flipMsValue = valueLabel("cardFlipMsValue");
    m_nextStyle = new QComboBox;
    m_nextStyle->setProperty("testId", "cardNextStyle");
    AppearancePanel::addPageTurnStyles(m_nextStyle);
    m_nextStyle->setToolTip(tr("How the next card (or the one before) comes"));
    m_nextMs = slider("cardNextMs");
    m_nextMs->setToolTip(tr("How long the next card takes to come"));
    m_nextMsValue = valueLabel("cardNextMsValue");
    m_cardMotion = new QComboBox;
    m_cardMotion->setProperty("testId", "cardMotion");
    AppearancePanel::addPageTurnMotions(m_cardMotion);
    for (QComboBox* b : {m_flipStyle, m_nextStyle, m_cardMotion}) {
        b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b->setMinimumContentsLength(10);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    anim->addWidget(new QLabel(tr("Turning a Card")), 0, 0);
    anim->addWidget(m_flipStyle, 0, 1, 1, 2);
    anim->addWidget(new QLabel(tr("Duration")), 1, 0);
    anim->addWidget(m_flipMs, 1, 1);
    anim->addWidget(m_flipMsValue, 1, 2);
    anim->addWidget(new QLabel(tr("Next Card")), 2, 0);
    anim->addWidget(m_nextStyle, 2, 1, 1, 2);
    anim->addWidget(new QLabel(tr("Duration")), 3, 0);
    anim->addWidget(m_nextMs, 3, 1);
    anim->addWidget(m_nextMsValue, 3, 2);
    anim->addWidget(new QLabel(tr("Motion")), 4, 0);
    anim->addWidget(m_cardMotion, 4, 1, 1, 2);
    // The cards' text (the owner's request, 2026-12-15): a font and a size. The card's own size: dragged at its edges.
    advancedCard->body()->addWidget(subTitle(tr("Card Text")));
    QGridLayout* text = grid(advancedCard);
    m_cardFont = new QComboBox;
    m_cardFont->setProperty("testId", "cardFont");
    m_cardFont->addItem(tr("Literata (Usual)"), QString());
    for (const QString& f : Appearance::bundledFonts())
        if (f != QLatin1String("Literata")) m_cardFont->addItem(f, f);
    m_cardFont->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_cardFont->setMinimumContentsLength(10);
    m_cardFont->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_cardTextSize = new QSlider(Qt::Horizontal);
    m_cardTextSize->setRange(60, 200);
    m_cardTextSize->setSingleStep(10);
    m_cardTextSize->setPageStep(10);
    m_cardTextSize->setProperty("testId", "cardTextSize");
    m_cardTextSize->setToolTip(tr("The size of the card's text"));
    m_cardTextSizeValue = valueLabel("cardTextSizeValue");
    text->addWidget(new QLabel(tr("Font")), 0, 0);
    text->addWidget(m_cardFont, 0, 1, 1, 2);
    text->addWidget(new QLabel(tr("Text Size")), 1, 0);
    text->addWidget(m_cardTextSize, 1, 1);
    text->addWidget(m_cardTextSizeValue, 1, 2);
    QLabel* sizeHint = wrapLabel("cardSizeHint", "Muted");
    sizeHint->setStyleSheet(QStringLiteral("font-size: 12px;"));
    sizeHint->setText(tr("Drag a card's edges or corners to make it bigger; a double-click on them, the usual size again."));
    advancedCard->body()->addWidget(sizeHint);
    connect(m_cardFont, &QComboBox::activated, this, [this] {
        m_settings.cardFont = m_cardFont->currentData().toString();
        fitCardText();
        emit settingsChanged();
    });
    connect(m_cardTextSize, &QSlider::valueChanged, this, [this](int v) {
        const int snapped = qRound(v / 10.0) * 10;
        if (snapped != v) {
            const QSignalBlocker b(m_cardTextSize);
            m_cardTextSize->setValue(snapped);
        }
        m_settings.cardTextPct = snapped;
        m_cardTextSizeValue->setText(QStringLiteral("%1%").arg(snapped));
        fitCardText();
        emit settingsChanged();
    });
    for (QComboBox* b : {m_flipStyle, m_nextStyle, m_cardMotion}) connect(b, &QComboBox::activated, this, &PracticeView::saveAnimationOptions);
    for (QSlider* s : {m_flipMs, m_nextMs})
        connect(s, &QSlider::valueChanged, this, [this, s](int v) {
            const int snapped = qRound(v / 50.0) * 50;
            if (snapped != v) {
                const QSignalBlocker b(s);
                s->setValue(snapped);
            }
            saveAnimationOptions();
        });

    lay->addStretch(1);

    // The sections as they were left: their order, and which are folded (Advanced at first).
    m_startCards->setOrder(m_settings.practiceCardOrder);
    for (FoldCard* c : m_startCards->cards()) {
        c->setFolded(m_settings.practiceCardsFolded.contains(c->id()));
        connect(c, &FoldCard::foldedChanged, this, [this, c](bool folded) {
            m_settings.practiceCardsFolded.removeAll(c->id());
            if (folded) m_settings.practiceCardsFolded << c->id();
            emit settingsChanged();
        });
    }
    connect(m_startCards, &CardColumn::orderChanged, this, [this](const QStringList& ids) {
        m_settings.practiceCardOrder = ids;
        emit settingsChanged();
    });

    auto saveOptions = [this] {
        m_settings.practiceDirections = {m_showFirst->current() == 1 ? QStringLiteral("recall") : QStringLiteral("recognize")};
        m_settings.practiceTyped = m_answerBy->current() == 1;
        m_settings.practiceSentenceFront = m_cardFront->currentData().toString() == QLatin1String("sentence");
        m_settings.practiceOrder = m_order->currentData().toString();
        showFirstHint();
        emit settingsChanged();
        refreshCounts();
    };
    connect(m_showFirst, &SegmentedTabs::currentChanged, this, saveOptions);
    connect(m_answerBy, &SegmentedTabs::currentChanged, this, saveOptions);
    connect(m_starred, &QCheckBox::toggled, this, saveOptions);
    for (QComboBox* b : {m_order, m_cardFront}) connect(b, &QComboBox::currentIndexChanged, this, saveOptions);
    connect(m_book, &QComboBox::currentIndexChanged, this, [this] { refreshCounts(); });
    connect(m_start, &QPushButton::clicked, this, [this] { startSession(); });
    return scroll;
}

core::WordLog::Filter PracticeView::filter() const
{
    core::WordLog::Filter f;
    f.directions = m_settings.practiceDirections;
    const int choice = m_book->currentData().toInt();
    if (choice == kChosenWords) {
        f.onlyWords = true;
        f.words = QSet<int>(m_chosenWords.begin(), m_chosenWords.end());
    } else if (choice <= kDeckBase) {
        f.onlyWords = true;
        f.words = m_log->deckWords(kDeckBase - choice);
    } else {
        f.bookId = choice;
    }
    f.passages = true;   // saved passages are always practised (the owner's choice, 2026-12-16)
    f.starredOnly = m_starred->isChecked();
    return f;
}

void PracticeView::showFirstHint()
{
    // What each side asks, in the languages' names.
    const QString book = languageName(), mine = core::languages::displayName(core::languages::readerLanguage());
    m_showFirstHint->setText(m_showFirst->current() == 1 ? tr("You see the meaning in %1 and say the %2 word.").arg(mine, book)
                                                          : tr("You see the %1 word and say what it means in %2.").arg(book, mine));
    m_readCardsHint->setText(tr("The %1 word, as a card shows it; the card's own settings button has the voice.").arg(book));
}

void PracticeView::showStart()
{
    // Options from the settings (without saving them back while filling in).
    {
        // Show First: the book's language, or the reader's ("Spanish | English").
        const QSignalBlocker b1(m_showFirst), b2(m_answerBy), b3(m_cardFront), b4(m_order), b5(m_book), b6(m_readCards);
        m_showFirst->setText(0, languageName());
        m_showFirst->setText(1, core::languages::displayTitle(core::languages::readerLanguage()));
        // (Tests set several at once: the first one shows.)
        m_showFirst->setCurrent(m_settings.practiceDirections.value(0) == QLatin1String("recall") ? 1 : 0);
        m_answerBy->setCurrent(m_settings.practiceTyped ? 1 : 0);
        m_cardFront->setCurrentIndex(m_settings.practiceSentenceFront ? 1 : 0);
        m_order->setCurrentIndex(qMax(0, m_order->findData(m_settings.practiceOrder)));
        m_readCards->setChecked(m_settings.readCardsAloud);
        fillBookChoices(m_book, false);
    }
    showFirstHint();
    loadAnimationOptions();
    // A session left with Practice Menu: Continue Practice goes back to its card; Start Practice begins again.
    m_continue->setVisible(inSession());
    if (inSession()) {
        const int total = m_done + int(m_queue.size()) + 1;
        m_continue->setToolTip(tr("Back to card %1 of %2").arg(QLocale().toString(m_done + 1), QLocale().toString(total)));
        m_start->setToolTip(tr("Begins again with the choices above"));
    } else {
        m_start->setToolTip(QString());
    }
    m_pages->setCurrentIndex(StartPage);
    m_tabPractice->setChecked(true);
    m_tabList->setChecked(false);
    refreshCounts();
    if (!m_compact) (inSession() ? m_continue : m_start)->setFocus();   // beside the book, the page keeps the keyboard
}

void PracticeView::loadAnimationOptions()
{
    {
        const QSignalBlocker b1(m_flipStyle), b2(m_nextStyle), b3(m_cardMotion), b4(m_flipMs), b5(m_nextMs);
        m_flipStyle->setCurrentIndex(qMax(0, m_flipStyle->findData(m_settings.cardFlip)));
        m_nextStyle->setCurrentIndex(qMax(0, m_nextStyle->findData(m_settings.cardNext)));
        m_cardMotion->setCurrentIndex(qMax(0, m_cardMotion->findData(m_settings.cardMotion)));
        m_flipMs->setValue(m_settings.cardFlipMs);
        m_nextMs->setValue(m_settings.cardNextMs);
    }
    {
        const QSignalBlocker b1(m_cardFont), b2(m_cardTextSize);
        int at = m_cardFont->findData(m_settings.cardFont);
        if (at < 0 && !m_settings.cardFont.isEmpty()) {   // a font chosen elsewhere (the phone) this computer lacks
            m_cardFont->addItem(m_settings.cardFont, m_settings.cardFont);
            at = m_cardFont->count() - 1;
        }
        m_cardFont->setCurrentIndex(qMax(0, at));
        m_cardTextSize->setValue(m_settings.cardTextPct);
        m_cardTextSizeValue->setText(QStringLiteral("%1%").arg(m_settings.cardTextPct));
    }
    // None: no duration or motion to choose.
    const bool flip = m_settings.cardFlip != QLatin1String("none"), next = m_settings.cardNext != QLatin1String("none");
    m_flipMs->setEnabled(flip);
    m_nextMs->setEnabled(next);
    m_cardMotion->setEnabled(flip || next);
    m_flipMsValue->setText(QStringLiteral("%1 s").arg(QLocale().toString(m_settings.cardFlipMs / 1000.0, 'f', 2)));
    m_nextMsValue->setText(QStringLiteral("%1 s").arg(QLocale().toString(m_settings.cardNextMs / 1000.0, 'f', 2)));
}

void PracticeView::saveAnimationOptions()
{
    m_settings.cardFlip = m_flipStyle->currentData().toString();
    m_settings.cardNext = m_nextStyle->currentData().toString();
    m_settings.cardMotion = m_cardMotion->currentData().toString();
    m_settings.cardFlipMs = m_flipMs->value();
    m_settings.cardNextMs = m_nextMs->value();
    loadAnimationOptions();
    emit settingsChanged();
}

void PracticeView::refreshCounts()
{
    // Every card is practised, in the order chosen: no "due" or "new today".
    const int cards = m_log->practisableCount(filter());
    const int words = m_log->count();
    m_saveChosen->setVisible(m_book->currentData().toInt() == kChosenWords);
    m_empty->setVisible(words == 0);
    m_counts->setText(tr("%1 to practice · %2 in the word log").arg(count(cards, tr("card"), tr("cards")), count(words, tr("word"), tr("words"))));
    // A deck (or the words chosen) of one word isn't practised (the owner's rule, 2026-12-15: "a deck with only one
    // word needs 2 to be practiced ... Why would you want to practice just one word?").
    const bool tooFew = tooFewWords(filter());
    m_start->setEnabled(cards > 0 && !tooFew);
    if (tooFew) m_startHint->setText(tr("A deck needs two or more words to practice."));
    else if (cards > 0) m_startHint->clear();
    else if (words == 0) m_startHint->setText(tr("Translate or highlight some words while reading first."));
    else m_startHint->setText(tr("No words match these choices."));
    m_startHint->setVisible(!m_startHint->text().isEmpty());   // no empty line under the title
}

bool PracticeView::tooFewWords(const core::WordLog::Filter& f)
{
    return f.onlyWords && f.words.size() < 2;
}

// ---------------------------------------------------------------- Card page

QWidget* PracticeView::buildCard()
{
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    auto* outer = new QVBoxLayout(page);
    outer->setContentsMargins(16, 16, 16, 16);
    auto* top = new QHBoxLayout;
    m_progress = wrapLabel("cardProgress", "Muted");
    m_direction = wrapLabel("cardDirection", "Muted");
    m_direction->setAlignment(Qt::AlignRight);
    top->addWidget(m_progress);
    top->addWidget(m_direction);
    outer->addLayout(top);
    outer->addStretch(1);

    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* card = new QFrame;
    card->setObjectName(QStringLiteral("Pop"));
    card->setAttribute(Qt::WA_StyledBackground);
    card->setMinimumWidth(360);
    card->setMaximumWidth(620);
    m_cardFrame = card;
    // A click anywhere on it (not only Show Answer) turns it over, and again back (the owner's request, 2026-12-07;
    // as a tap on the phone); on its texts too, and on the page around it (the owner's report, 2026-12-08: a second
    // click didn't turn it back: the back is mostly text, and a click on text went to selecting it).
    card->installEventFilter(this);
    card->setCursor(Qt::PointingHandCursor);
    m_cardPage = page;
    page->installEventFilter(this);
    m_cardTurn = new CardTurnLayer(page);
    row->addWidget(card, 6);
    row->addStretch(1);
    outer->addLayout(row);
    auto* lay = new QVBoxLayout(card);
    lay->setContentsMargins(28, 12, 12, 20);
    lay->setSpacing(8);
    // Hear the word, and its star, at the card's top right (the owner's request, 2026-12-15: "add text to speech",
    // "add option to star cards"); a star marks the word for Starred Words Only and Restart > Starred Cards Only.
    auto* cardTop = new QHBoxLayout;
    cardTop->setSpacing(2);
    cardTop->addStretch(1);
    m_cardHear = new QToolButton;
    m_cardHear->setObjectName(QStringLiteral("Icon"));
    m_cardHear->setFixedSize(32, 32);
    m_cardHear->setIconSize(QSize(18, 18));
    m_cardHear->setToolTip(tr("Hear Pronunciation"));
    m_cardHear->setCursor(Qt::PointingHandCursor);
    m_cardHear->setFocusPolicy(Qt::NoFocus);
    m_cardHear->setProperty("testId", "cardHear");
    cardTop->addWidget(m_cardHear);
    // Beside it, the read-aloud settings, as in the translation pop-up (the owner's request, 2026-12-16: "make it the
    // same UI settings as while reading for the voice stuff"): the speed, the volume, the voice, and Read Words Aloud on
    // the Cards.
    m_cardVoice = new QToolButton;
    m_cardVoice->setObjectName(QStringLiteral("Icon"));
    m_cardVoice->setFixedSize(32, 32);
    m_cardVoice->setIconSize(QSize(18, 18));
    m_cardVoice->setCheckable(true);
    m_cardVoice->setToolTip(tr("Read Aloud Settings"));
    m_cardVoice->setCursor(Qt::PointingHandCursor);
    m_cardVoice->setFocusPolicy(Qt::NoFocus);
    m_cardVoice->setProperty("testId", "cardVoiceOptions");
    cardTop->addWidget(m_cardVoice);
    m_cardStar = new QToolButton;
    m_cardStar->setObjectName(QStringLiteral("Icon"));
    m_cardStar->setFixedSize(32, 32);
    m_cardStar->setCursor(Qt::PointingHandCursor);
    m_cardStar->setFocusPolicy(Qt::NoFocus);
    m_cardStar->setProperty("testId", "cardStar");
    cardTop->addWidget(m_cardStar);
    lay->addLayout(cardTop);
    m_cardVoiceOptions = new VoiceOptions(m_settings, [this] { return m_voices ? m_voices() : QList<VoiceOptions::Voice>(); }, nullptr,
                                          VoiceOptions::Reads::Cards);
    m_cardVoiceOptions->setProperty("testId", "cardVoiceSettings");
    m_cardVoiceOptions->hide();
    lay->addWidget(m_cardVoiceOptions);
    connect(m_cardVoiceOptions, &VoiceOptions::changed, this, [this] {
        // The start page's own switch shows the same.
        const QSignalBlocker b(m_readCards);
        m_readCards->setChecked(m_settings.readCardsAloud);
        emit settingsChanged();
    });
    connect(m_cardVoice, &QToolButton::toggled, this, [this](bool on) {
        if (on) m_cardVoiceOptions->setLanguage(m_word.language.isEmpty() ? QStringLiteral("es") : m_word.language);
        m_cardVoiceOptions->setVisible(on);
        updateCardStar();   // the button's color: on or off
        fitCardText();
    });
    connect(m_cardHear, &QToolButton::clicked, this, &PracticeView::hearCard);
    connect(m_cardStar, &QToolButton::clicked, this, &PracticeView::starCard);
    auto* inner = new QVBoxLayout;
    inner->setContentsMargins(0, 0, 16, 0);
    inner->setSpacing(8);
    lay->addLayout(inner);
    lay = inner;

    m_front = wrapLabel("cardFront");
    m_front->setAlignment(Qt::AlignCenter);
    QFont ff(QStringLiteral("Literata"));
    ff.setPixelSize(28);
    m_front->setFont(ff);
    lay->addWidget(m_front);
    m_frontDetail = wrapLabel("cardFrontDetail", "Muted");
    m_frontDetail->setAlignment(Qt::AlignCenter);
    lay->addWidget(m_frontDetail);
    m_frontSentence = wrapLabel("cardFrontSentence");
    m_frontSentence->setAlignment(Qt::AlignCenter);
    m_frontSentence->setTextFormat(Qt::RichText);
    lay->addWidget(m_frontSentence);

    auto* typeRow = new QHBoxLayout;
    m_answer = new QLineEdit;
    m_answer->setPlaceholderText(tr("Type the Answer"));
    m_answer->setProperty("testId", "cardAnswer");
    m_check = new QPushButton(tr("Check"));
    m_check->setProperty("testId", "cardCheck");
    typeRow->addWidget(m_answer, 1);
    typeRow->addWidget(m_check);
    lay->addLayout(typeRow);
    m_verdict = wrapLabel("cardVerdict");
    m_verdict->setAlignment(Qt::AlignCenter);
    lay->addWidget(m_verdict);
    m_show = new QPushButton(tr("Show Answer"));
    m_show->setObjectName(QStringLiteral("Primary"));
    m_show->setCursor(Qt::PointingHandCursor);
    m_show->setToolTip(tr("Space"));
    m_show->setProperty("testId", "cardShow");

    m_backBox = new QWidget;
    auto* back = new QVBoxLayout(m_backBox);
    back->setContentsMargins(0, 8, 0, 0);
    back->setSpacing(6);
    auto* rule = new QFrame;
    rule->setObjectName(QStringLiteral("Rule"));
    rule->setFixedHeight(1);
    back->addWidget(rule);
    m_backMain = wrapLabel("cardBack");
    m_backMain->setAlignment(Qt::AlignCenter);
    QFont bf(QStringLiteral("Literata"));
    bf.setPixelSize(22);
    m_backMain->setFont(bf);
    back->addWidget(m_backMain);
    m_backDetail = wrapLabel("cardBackDetail");
    m_backDetail->setAlignment(Qt::AlignCenter);
    back->addWidget(m_backDetail);
    m_lookUp = new QPushButton(tr("Look Up Meaning"));
    m_lookUp->setProperty("testId", "cardLookUp");
    m_lookUp->setCursor(Qt::PointingHandCursor);
    m_lookUp->setToolTip(tr("Translates the word with the translation engines that are on, and saves the meaning."));
    back->addWidget(m_lookUp, 0, Qt::AlignCenter);
    connect(m_lookUp, &QPushButton::clicked, this, &PracticeView::lookUpMeaning);
    m_backSentence = wrapLabel("cardBackSentence");
    m_backSentence->setTextFormat(Qt::RichText);
    back->addWidget(m_backSentence);
    m_backSource = wrapLabel("cardSource", "Muted");
    m_backSource->setStyleSheet(QStringLiteral("font-size: 12px;"));
    back->addWidget(m_backSource);
    lay->addWidget(m_backBox);

    // The card before or the next one, nothing rated (the owner's request, 2026-12-07: no Again / Hard / Good / Easy),
    // on both sides of the card, beside Show Answer; all three one size (the owner's requests, 2026-12-08: "next to
    // the show answer button ... a next and previous card button", and Next Card was "so stretched and the previous
    // card is so small"). The two are outlined, so the filled Show Answer is the main button (the owner's request,
    // 2026-12-20: "give them an outlined look"). In the full window one row; beside the book Show Answer above the
    // other two (setCompact), so the narrow panel isn't made wider.
    m_rateRow = new QWidget;
    auto* nav = new QGridLayout(m_rateRow);
    nav->setContentsMargins(0, 8, 0, 0);
    nav->setHorizontalSpacing(10);
    nav->setVerticalSpacing(8);
    m_previousCard = new QPushButton(tr("Previous Card"));
    m_previousCard->setToolTip(tr("Left arrow"));
    m_previousCard->setProperty("testId", "previousCard");
    m_nextCard = new QPushButton(tr("Next Card"));
    m_nextCard->setToolTip(tr("Right arrow (after the answer: also Enter or Space)"));
    m_nextCard->setProperty("testId", "nextCard");
    for (QPushButton* b : {m_previousCard, m_nextCard}) {
        b->setObjectName(QStringLiteral("Outlined"));
        b->setCursor(Qt::PointingHandCursor);
    }
    connect(m_previousCard, &QPushButton::clicked, this, &PracticeView::previousCard);
    connect(m_nextCard, &QPushButton::clicked, this, &PracticeView::nextCard);
    lay->addWidget(m_rateRow);
    placeCardButtons(false);
    sizeCardButtons();

    outer->addStretch(2);
    auto* bottom = new QHBoxLayout;
    // The practice's start page, this card kept for Continue Practice (the owner's request, 2026-12-09: "an option to
    // return to main menu of the cards").
    // Buttons as the card's own (the owner's request, 2026-12-10: "the same style as the other buttons ... show answer,
    // previous card and next card"); they were links.
    auto* menu = new QPushButton(tr("Practice Menu"));
    menu->setObjectName(QStringLiteral("Primary"));
    menu->setCursor(Qt::PointingHandCursor);
    menu->setProperty("testId", "practiceMenu");
    menu->setToolTip(tr("The practice options; Continue Practice comes back to this card"));
    connect(menu, &QPushButton::clicked, this, &PracticeView::showPracticeMenu);
    bottom->addWidget(menu);
    auto* end = new QPushButton(tr("End Session"));
    end->setObjectName(QStringLiteral("Primary"));
    end->setCursor(Qt::PointingHandCursor);
    end->setProperty("testId", "endSession");
    end->setToolTip(tr("Esc"));
    bottom->addWidget(end);
    // Restart: the session again from its first card, with every card or the starred ones only (the owner's request,
    // 2026-12-15: "restart cards or restart only starred cards option").
    m_restart = new QPushButton(tr("Restart"));
    m_restart->setObjectName(QStringLiteral("Primary"));
    m_restart->setCursor(Qt::PointingHandCursor);
    m_restart->setProperty("testId", "restartSession");
    m_restart->setMenu(restartMenu(m_restart));
    bottom->addWidget(m_restart);
    bottom->addStretch(1);
    // No line of keys under the card since 2026-12-16 (the owner's request, on the phone: "I don't think we need to
    // have that explanation. Maybe in a help menu"): the buttons' tooltips name their keys, and Help > Getting Started
    // has them all.
    outer->addLayout(bottom);

    m_cardLabels = {m_front, m_frontDetail, m_frontSentence, m_verdict, m_backMain, m_backDetail, m_backSentence, m_backSource};
    for (QLabel* l : std::as_const(m_cardLabels)) {
        l->installEventFilter(this);
        l->setCursor(Qt::PointingHandCursor);
    }
    // The card's edges and corners, dragged: a bigger (or smaller) card, kept (the owner's request, 2026-12-15). The card
    // stays in the middle of the page, so it grows on both sides: twice what the edge moved.
    m_cardGrips = new PopupGrips(card, "cardGrip");
    m_cardGrips->minimum = QSize(320, 160);
    m_cardGrips->apply = [this](const QRect& r) {
        if (!m_cardResizing) {
            m_cardResizing = true;
            m_cardResizeFrom = m_cardFrame->size();
        }
        const QSize to(m_cardResizeFrom.width() + 2 * (r.width() - m_cardResizeFrom.width()),
                       m_cardResizeFrom.height() + 2 * (r.height() - m_cardResizeFrom.height()));
        setCardSize(to, false);
    };
    m_cardGrips->done = [this](const QSize&) {
        m_cardResizing = false;
        m_settings.cardWidth = m_cardFrame->width();
        m_settings.cardHeight = m_cardFrame->height();
        emit settingsChanged();
    };
    m_cardGrips->reset = [this] {
        m_cardResizing = false;
        m_settings.cardWidth = m_settings.cardHeight = 0;
        applyCardSize();
        emit settingsChanged();
    };
    applyCardText();
    applyCardSize();
    connect(m_show, &QPushButton::clicked, this, &PracticeView::revealAnswer);
    connect(m_check, &QPushButton::clicked, this, &PracticeView::checkTyped);
    // Enter in the answer box: the first checks, the next takes the suggested rating. The box keeps the key, so
    // one press never does both.
    m_answer->installEventFilter(this);
    connect(end, &QPushButton::clicked, this, &PracticeView::endSession);
    return page;
}

core::practice::SentenceMark PracticeView::sentenceMark() const
{
    // The word in its sentence: bold, in the accent color, on a tint of it over the card's own color.
    const QColor a = m_theme.accent, bg = m_theme.pop;
    return {a, QColor::fromRgbF(a.redF() * 0.22 + bg.redF() * 0.78, a.greenF() * 0.22 + bg.greenF() * 0.78, a.blueF() * 0.22 + bg.blueF() * 0.78)};
}

void PracticeView::applyCardText()
{
    // The card's font (Settings: the Practice page's Card Text) and every text on it scaled together; smaller while
    // the card wouldn't fit (fitCardText).
    if (!m_front) return;
    const double s = m_settings.cardTextPct / 100.0 * m_cardFit;
    const QString family = m_settings.cardFont.isEmpty() ? QStringLiteral("Literata") : m_settings.cardFont;
    auto set = [&](QLabel* l, const QString& fam, int px) {
        QFont f = fam.isEmpty() ? font() : QFont(fam);
        if (!fam.isEmpty()) f.setFamilies({fam, QStringLiteral("Literata")});
        f.setPixelSize(qMax(8, qRound(px * s)));
        l->setFont(f);
    };
    set(m_front, family, m_frontIsLong ? 18 : 28);
    set(m_backMain, family, 22);
    set(m_frontSentence, family, 16);
    set(m_backSentence, family, 16);
    set(m_frontDetail, QString(), 13);
    set(m_backDetail, QString(), 14);
    set(m_verdict, QString(), 14);
    set(m_backSource, QString(), 12);
    m_backSource->setStyleSheet(QString());   // its size is the font's now
    m_cardStar->setStyleSheet(QStringLiteral("font-size: 18px;"));
    if (m_cardFrame && m_cardFrame->layout()) m_cardFrame->layout()->activate();
}

int PracticeView::cardPageNeeds() const
{
    // The card page's height as the scroll area works it out (QScrollArea: the larger of its height for the width and
    // its smallest size; word-wrapped text in a narrow panel makes the second one the taller): more than its room, and
    // it scrolls.
    if (!m_cardPage || !m_cardScroll) return 0;
    const int w = m_cardScroll->viewport()->width();
    const int hfw = m_cardPage->hasHeightForWidth() ? m_cardPage->heightForWidth(w) : 0;
    return qMax(hfw, qMax(m_cardPage->minimumSizeHint().height(), m_cardPage->minimumHeight()));
}

bool PracticeView::cardPageScrolls() const
{
    return m_cardScroll && cardPageNeeds() > m_cardScroll->viewport()->height() + 1;
}

void PracticeView::fitCardText()
{
    if (!m_cardScroll || !m_cardPage || m_fitting) return;
    m_fitting = true;
    const double was = m_cardFit;
    m_cardFit = 1.0;
    applyCardText();
    const int room = m_cardScroll->viewport()->height();
    // A page not laid out yet (hidden, or a window still opening) has no room to measure: the size chosen.
    if (room >= 120 && page() == CardPage) {
        for (int i = 0; i < 12; ++i) {
            settleCardLayout();
            const int need = cardPageNeeds();
            if (need <= room || m_cardFit <= 0.5) break;
            m_cardFit = qMax(0.5, m_cardFit * qBound(0.8, std::sqrt(double(room) / need), 0.97));
            applyCardText();
        }
    }
    if (!qFuzzyCompare(was, m_cardFit) && m_cardGrips) QTimer::singleShot(0, this, [this] { m_cardGrips->place(); });
    m_fitting = false;
}

void PracticeView::setCardSize(const QSize& asked, bool keep)
{
    // Inside the page, at least the card's smallest; the card's own layout may still ask for more height.
    if (!m_cardFrame) return;
    const QSize room = m_cardPage ? m_cardPage->size() - QSize(40, 120) : QSize(4000, 4000);
    const int w = qBound(320, asked.width(), qMax(320, room.width()));
    const int h = qBound(160, asked.height(), qMax(160, room.height()));
    m_cardFrame->setMinimumWidth(w);
    m_cardFrame->setMaximumWidth(w);
    m_cardFrame->setMinimumHeight(h);
    if (keep) {
        m_settings.cardWidth = w;
        m_settings.cardHeight = h;
    }
    if (m_cardGrips) QTimer::singleShot(0, this, [this] { m_cardGrips->place(); });
}

void PracticeView::applyCardSize()
{
    if (!m_cardFrame) return;
    if (m_settings.cardWidth <= 0 || m_settings.cardHeight <= 0) {
        // The usual size: as wide as the page lets it be, between 360 and 620; as tall as its text.
        m_cardFrame->setMinimumWidth(360);
        m_cardFrame->setMaximumWidth(620);
        m_cardFrame->setMinimumHeight(0);
        if (m_cardGrips) QTimer::singleShot(0, this, [this] { m_cardGrips->place(); });
        return;
    }
    setCardSize(QSize(m_settings.cardWidth, m_settings.cardHeight), false);
}

QSize PracticeView::cardSize() const { return m_cardFrame ? m_cardFrame->size() : QSize(); }

void PracticeView::updateCardStar()
{
    const bool on = m_word.starred;
    m_cardStar->setText(on ? QStringLiteral("★") : QStringLiteral("☆"));
    m_cardStar->setToolTip(on ? tr("Unstar") : tr("Star"));
    QPalette p = m_cardStar->palette();
    p.setColor(QPalette::ButtonText, on ? m_theme.accent : m_theme.muted);
    m_cardStar->setPalette(p);
    m_cardStar->setStyleSheet(QStringLiteral("font-size: 18px; color: %1;").arg((on ? m_theme.accent : m_theme.muted).name()));
    m_cardHear->setIcon(icons::icon("speaker", m_theme.fg));
    m_cardVoice->setIcon(icons::icon("tune", m_cardVoice->isChecked() ? m_theme.accent : m_theme.fg));
}

void PracticeView::hearCard()
{
    // The card's word as it was read, in its language, whichever side shows.
    if (m_word.id == 0) return;
    emit speakRequested(m_word.text, m_word.language.isEmpty() ? QStringLiteral("es") : m_word.language);
}

void PracticeView::readCardAloud()
{
    // By itself, once for a card, as the side with the book's word shows (the owner's request, 2026-12-16): quietly
    // nothing when the computer has no voice for the language (the speaker says why when pressed).
    if (!m_settings.readCardsAloud || m_word.id == 0 || m_readAloudCard == m_card.id) return;
    m_readAloudCard = m_card.id;
    emit readAloudRequested(m_word.text, m_word.language.isEmpty() ? QStringLiteral("es") : m_word.language);
}

void PracticeView::starCard()
{
    // The card's word starred in the Word List too (Starred Words Only), or no longer.
    if (m_word.id == 0) return;
    core::WordEntry w = m_log->word(m_word.id);
    if (w.id == 0) return;
    w.starred = !w.starred;
    m_log->update(w);
    m_word.starred = w.starred;
    updateCardStar();
    m_listDirty = true;   // the Word List shows the star when it shows next
}

QMenu* PracticeView::restartMenu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setProperty("testId", "restartMenu");
    QAction* all = menu->addAction(tr("All Cards"));
    all->setProperty("testId", "restartAll");
    all->setToolTip(tr("The session again from its first card"));
    QAction* starred = menu->addAction(tr("Starred Cards Only"));
    starred->setProperty("testId", "restartStarred");
    menu->setToolTipsVisible(true);
    // Starred Cards Only greyed out when no card of the session's words is starred.
    connect(menu, &QMenu::aboutToShow, this, [this, starred] {
        core::WordLog::Filter f = filter();
        f.starredOnly = true;
        const bool any = m_log->practisableCount(f) > 0;
        starred->setEnabled(any);
        starred->setToolTip(any ? tr("The session again with the starred cards only") : tr("No card is starred yet: the star on a card marks it."));
    });
    connect(all, &QAction::triggered, this, [this] { restartSession(false); });
    connect(starred, &QAction::triggered, this, [this] { restartSession(true); });
    return menu;
}

bool PracticeView::restartSession(bool starredOnly)
{
    // From the first card again: every card of the words chosen, or those starred. Nothing is rated or forgotten.
    return startSession(starredOnly);
}

bool PracticeView::startSession(bool starredOnly)
{
    core::WordLog::Filter f = filter();
    if (tooFewWords(f)) {   // one word alone isn't practised
        refreshCounts();
        return false;
    }
    if (starredOnly) f.starredOnly = true;
    m_queue = m_log->allCards(f, m_settings.practiceOrder, now());
    if (m_queue.isEmpty()) {
        refreshCounts();
        return false;
    }
    if (m_cardTurn) m_cardTurn->finish();
    m_done = 0;
    m_seen.clear();
    m_atMenu = false;
    std::fill(std::begin(m_ratings), std::end(m_ratings), 0);
    m_tabPractice->setChecked(true);
    m_tabList->setChecked(false);
    m_pages->setCurrentIndex(CardPage);
    showCard();
    return true;
}

void PracticeView::showCard()
{
    if (m_queue.isEmpty()) {
        endSession();
        return;
    }
    m_card = m_queue.takeFirst();
    m_word = m_log->word(m_card.wordId);
    if (m_word.id == 0) {   // deleted meanwhile
        showCard();
        return;
    }
    m_revealed = false;
    m_verdictText.clear();
    m_suggested = Rating::Good;
    displayCard();
}

void PracticeView::displayCard()
{
    m_lookupId = 0;   // an answer for the previous card is ignored
    m_lookUp->setText(tr("Look Up Meaning"));
    m_lookUp->setEnabled(true);
    m_lookUp->hide();
    const QString d = m_card.direction;
    const core::practice::CardFace face =
        core::practice::cardFace(m_word, d, m_settings.practiceSentenceFront, m_settings.practiceTyped, m_theme.muted, sentenceMark());
    m_frontSentence->setText(face.frontSentenceHtml);
    m_front->setText(face.front);
    const QString detail = face.frontDetail;
    m_frontIsLong = face.frontIsLong;
    applyCardText();
    updateCardStar();
    m_frontDetail->setText(detail);
    m_frontDetail->setVisible(!detail.isEmpty());
    m_frontSentence->setVisible(!m_frontSentence->text().isEmpty());

    const bool typed = face.typed;
    m_answer->clear();
    m_answer->setVisible(typed);
    m_check->setVisible(typed);
    m_show->setVisible(!typed);
    m_verdict->clear();
    m_verdict->hide();
    m_backBox->hide();
    // Previous Card and Next Card beside Show Answer on the front too.
    updateRateButtons();
    m_rateRow->show();
    const int total = m_done + int(m_queue.size()) + 1;
    m_progress->setText(tr("%1 of %2").arg(QLocale().toString(m_done + 1), QLocale().toString(total)));
    m_direction->setText(directionLabel(d));
    fitCardText();
    if (typed) m_answer->setFocus();
    else setFocus();
    // The book's word on the front: read aloud now; on the back: when the card is turned (showBack).
    m_readAloudCard = 0;
    if (d == QLatin1String("recognize")) readCardAloud();
}

QStringList PracticeView::acceptedAnswers() const { return core::practice::acceptedAnswers(m_word, m_card.direction); }

void PracticeView::checkTyped()
{
    if (m_revealed || page() != CardPage) return;
    using core::practice::AnswerMatch;
    const QString lang = core::practice::answerLanguage(m_word, m_card.direction);
    const core::practice::AnswerCheck c = core::practice::checkAnswer(m_answer->text(), acceptedAnswers(), lang);
    switch (c.match) {
    case AnswerMatch::Correct:
        m_verdictText = tr("Correct.");
        m_suggested = Rating::Good;
        break;
    case AnswerMatch::Accents:
        m_verdictText = tr("Right, but mind the accents: %1").arg(c.expected);
        m_suggested = Rating::Hard;
        break;
    case AnswerMatch::Typo:
        m_verdictText = tr("Almost: %1").arg(c.expected);
        m_suggested = Rating::Hard;
        break;
    case AnswerMatch::Wrong:
        m_verdictText = m_answer->text().trimmed().isEmpty() ? tr("The answer: %1").arg(c.expected) : tr("Not quite. The answer: %1").arg(c.expected);
        m_suggested = Rating::Again;
        break;
    }
    m_verdict->setText(m_verdictText);
    m_verdict->show();
    revealAnswer();
}

void PracticeView::setTranslator(core::TranslationService* service)
{
    m_translator = service;
    m_translateTool->setTranslator(service);
    if (!service) return;
    connect(service, &core::TranslationService::finished, this, [this](int id, const core::TranslationResult& r, const QString& why) {
        if (id != m_lookupId || m_lookupId == 0) return;
        m_lookupId = 0;
        m_lookUp->setText(tr("Look Up Meaning"));
        m_lookUp->setEnabled(true);
        if (page() != CardPage || m_word.id == 0) return;
        core::TranslationResult got = r;
        got.text = m_word.text;
        if (r.translation.trimmed().isEmpty() || !m_log->fillMeaning(m_word.id, got)) {
            const bool allOff = !m_settings.useGemini && !m_settings.useLmStudio && !m_settings.useDictionary && !m_settings.useOfflineTranslator;
            m_backDetail->setText(allOff ? tr("Every translation engine is turned off (Settings > Translation).")
                                         : why.isEmpty() ? tr("No answer.") : why);
            m_backDetail->show();
            return;
        }
        m_word = m_log->word(m_word.id);
        showMeaningOnCard();
    });
}

void PracticeView::lookUpMeaning()
{
    if (!m_translator || page() != CardPage || !m_revealed || m_word.id == 0 || m_lookupId) return;
    core::TranslationRequest r;
    r.text = m_word.text;
    r.sentence = m_word.sentence.size() > 600 || m_word.sentence == m_word.text ? QString() : m_word.sentence;
    r.from = m_word.language == QLatin1String("und") ? QString() : m_word.language;
    // The book's own offline choice applies here too.
    m_translator->setOfflineOnly(m_word.bookId && m_settings.offlineBooks.contains(QString::number(m_word.bookId)));
    m_lookUp->setText(tr("Looking Up…"));
    m_lookUp->setEnabled(false);
    m_lookupId = m_translator->translate(r);
}

void PracticeView::showMeaningOnCard()
{
    m_revealed = false;
    showBack();   // the meaning found: on the side showing, not turned over again
}

void PracticeView::revealAnswer()
{
    if (m_revealed || page() != CardPage) return;
    animateCard(m_settings.cardFlip, m_settings.cardFlipMs, 1, [this] { showBack(); });
}

void PracticeView::showBack()
{
    if (m_revealed || page() != CardPage) return;
    m_revealed = true;
    const core::practice::CardFace face = core::practice::cardFace(m_word, m_card.direction, m_settings.practiceSentenceFront,
                                                                   m_settings.practiceTyped, m_theme.muted, sentenceMark());
    m_lookUp->setVisible(m_word.translation.isEmpty() && m_translator);
    m_backMain->setText(face.back);
    m_backDetail->setText(face.backDetail.join(QLatin1Char('\n')));
    m_backDetail->setVisible(!face.backDetail.isEmpty());
    m_backSentence->setText(face.backSentenceHtml);
    m_backSentence->setVisible(!face.backSentenceHtml.isEmpty());
    m_backSource->setText(face.source);
    m_backSource->setVisible(!face.source.isEmpty());
    m_backBox->show();
    m_show->hide();
    m_check->hide();
    m_answer->setReadOnly(true);
    updateRateButtons();
    m_rateRow->show();
    fitCardText();
    if (!m_answer->isVisible()) setFocus();
    if (m_card.direction != QLatin1String("recognize")) readCardAloud();   // the book's word is on this side
}

void PracticeView::updateRateButtons()
{
    m_previousCard->setEnabled(!m_seen.isEmpty());
}

void PracticeView::turnBack()
{
    // The front again (a second click on the card), as before the answer was shown; turned the other way.
    if (!m_revealed || m_answer->isVisible()) return;
    animateCard(m_settings.cardFlip, m_settings.cardFlipMs, -1, [this] { showFront(); });
}

void PracticeView::showFront()
{
    m_revealed = false;
    m_backBox->hide();
    m_show->show();
    fitCardText();
    setFocus();
}

void PracticeView::turnCard()
{
    if (page() != CardPage || m_card.id == 0 || m_answer->isVisible()) return;
    if (!m_revealed) revealAnswer();
    else turnBack();
}

void PracticeView::nextCard()
{
    // The next card, nothing rated; this one can be gone back to.
    if (page() != CardPage || m_card.id == 0) return;
    animateCard(m_settings.cardNext, m_settings.cardNextMs, 1, [this] {
        m_seen << m_card;
        ++m_done;
        emit cardGoneThrough();
        m_answer->setReadOnly(false);
        m_card = {};
        showCard();
    });
}

void PracticeView::previousCard()
{
    if (page() != CardPage || m_seen.isEmpty()) return;
    animateCard(m_settings.cardNext, m_settings.cardNextMs, -1, [this] {
        if (m_card.id) m_queue.prepend(m_card);
        m_queue.prepend(m_seen.takeLast());
        if (m_done > 0) --m_done;
        m_answer->setReadOnly(false);
        m_card = {};
        showCard();
    });
}

void PracticeView::rate(Rating r)
{
    if (!m_revealed || page() != CardPage || m_card.id == 0) return;
    const QDateTime t = now();
    core::practice::answerCard(*m_log, m_scheduler, m_queue, m_card, r, t);
    ++m_done;
    ++m_ratings[int(r)];
    m_answer->setReadOnly(false);
    m_card = {};
    showCard();
}

void PracticeView::endSession()
{
    // A session left (the Word List, the practice menu, the book): just gone, nothing to say.
    if (page() != CardPage) {
        if (inSession()) dropSession();
        return;
    }
    if (m_cardTurn) m_cardTurn->finish();
    m_queue.clear();
    m_card = {};
    m_atMenu = false;
    const QString text = m_done == 0 ? tr("No cards answered.") : tr("Done for now: %1.").arg(count(m_done, tr("card"), tr("cards")));
    m_doneText->setText(text);
    m_pages->setCurrentIndex(DonePage);
    m_answer->setReadOnly(false);
}

QString PracticeView::frontText() const
{
    QStringList parts{m_front->text()};
    if (!m_frontDetail->isHidden()) parts << m_frontDetail->text();
    if (!m_frontSentence->isHidden()) parts << m_frontSentence->text();
    return parts.join(QLatin1Char('\n'));
}

QString PracticeView::backText() const
{
    if (m_backBox->isHidden()) return {};
    return m_backMain->text() + QLatin1Char('\n') + m_backDetail->text();
}

QString PracticeView::lastCheck() const { return m_verdictText; }

// ---------------------------------------------------------------- Done page

QWidget* PracticeView::buildDone()
{
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(32, 48, 32, 32);
    lay->addStretch(1);
    m_doneText = wrapLabel("doneText");
    m_doneText->setAlignment(Qt::AlignCenter);
    QFont f = m_doneText->font();
    f.setPixelSize(18);
    m_doneText->setFont(f);
    lay->addWidget(m_doneText);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    auto* again = new QPushButton(tr("Back to Practice"));
    again->setObjectName(QStringLiteral("Primary"));
    again->setProperty("testId", "doneBack");
    row->addWidget(again);
    // The same session again from its first card, all of it or its starred cards (as Restart on the card's page).
    auto* restart = new QPushButton(tr("Restart"));
    restart->setObjectName(QStringLiteral("Primary"));
    restart->setProperty("testId", "doneRestart");
    restart->setMenu(restartMenu(restart));
    row->addWidget(restart);
    row->addStretch(1);
    lay->addLayout(row);
    lay->addStretch(2);
    connect(again, &QPushButton::clicked, this, &PracticeView::showStart);
    return page;
}

// ---------------------------------------------------------------- Word list

QWidget* PracticeView::buildList()
{
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    auto* lay = new QVBoxLayout(page);
    lay->setContentsMargins(16, 12, 16, 12);
    lay->setSpacing(8);
    auto* top = new QHBoxLayout;
    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Search Words and Meanings"));
    m_search->setClearButtonEnabled(true);
    m_search->setProperty("testId", "wordSearch");
    m_listBook = new ElidingComboBox;
    m_listBook->setProperty("testId", "wordListBook");
    // A long title ends in "…" rather than being cut (the box is as wide as half the search box).
    m_listBook->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_listBook->setMinimumContentsLength(8);
    top->addWidget(m_search, 2);
    top->addWidget(m_listBook, 1);
    lay->addLayout(top);
    m_list = new QTreeWidget;
    m_list->setProperty("testId", "wordList");
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    // No Next Review column since practice stopped rating cards (the owner's request, 2026-12-08: remove it).
    // Looked Up is the date, Times the count (the count alone was "Looked Up" until 2026-12-16).
    m_list->setHeaderLabels({tr("Word"), tr("Meaning"), tr("Book"), tr("Page"), tr("Looked Up"), tr("Times")});
    m_list->headerItem()->setToolTip(4, tr("The day the word was last looked up; click to sort, again for the other way round"));
    m_list->headerItem()->setToolTip(5, tr("How many times the word was looked up"));
    // Every column border is dragged to change its width (the owner's request, 2026-11-26: the meaning stretched to
    // fill the list, and a stretching column can't be dragged); the widths are kept, one set beside the book and one
    // with room (fitListColumns). The last column takes what is left.
    QHeaderView* heading = m_list->header();
    heading->setSectionResizeMode(QHeaderView::Interactive);
    heading->setStretchLastSection(true);
    heading->setMinimumSectionSize(36);
    heading->setTextElideMode(Qt::ElideRight);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    connect(heading, &QHeaderView::sectionResized, this, [this](int column, int, int) {
        // A border dragged (the last column only follows the others, and the fitting below isn't a choice).
        if (m_fittingColumns || column == m_list->columnCount() - 1) return;
        QStringList widths;
        for (int c = 0; c < m_list->columnCount(); ++c) widths << QString::number(m_list->columnWidth(c));
        QString& kept = listIsWide() ? m_settings.wordListColumnsWide : m_settings.wordListColumns;
        if (kept == widths.join(QLatin1Char(','))) return;
        kept = widths.join(QLatin1Char(','));
        emit settingsChanged();
    });
    heading->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(heading, &QWidget::customContextMenuRequested, this, [this, heading](const QPoint& at) {
        auto* menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        QAction* reset = menu->addAction(tr("Reset Column Widths"), this, &PracticeView::resetListColumns);
        reset->setProperty("testId", "wordListResetColumns");
        if (m_interactive) menu->popup(heading->mapToGlobal(at));
        else menu->deleteLater();
    });
    // Only the meaning can be changed, by double-clicking it (or right-click > Change Meaning). Double-clicking the word or the page goes
    // to the word in the book: before, any cell opened an editor, which looked broken there (2026-11-25).
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    // The other meanings', books' and places' buttons (eventFilter).
    for (int c : {1, 3}) m_list->setItemDelegateForColumn(c, new ChipDelegate(m_list));
    lay->addWidget(m_list, 1);
    // It scrolls (pages with numbers from 2026-11-25 to 2026-12-13).
    m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->viewport()->installEventFilter(this);
    m_listCount = wrapLabel("wordListCount", "Muted");
    // The order of the words (the owner's request, 2026-11-26: "various ways for me to sort the words"), also by
    // clicking a column's heading. Kept in the settings.
    m_listSort = new QComboBox;
    m_listSort->setProperty("testId", "wordListSort");
    m_listSort->setToolTip(tr("The order of the words (also: click a column's heading)"));
    // Each order once; its direction is the arrow beside it (kSortOrders).
    for (const auto& [key, label] : std::initializer_list<std::pair<const char*, QString>>{
             {"recent", tr("Date Looked Up")}, {"newest", tr("Date Added")}, {"az", tr("Word")}, {"meaning", tr("Meaning")},
             {"book", tr("Book Order")}, {"lookups", tr("Times Looked Up")}, {"starred", tr("Starred First")}})
        m_listSort->addItem(label, QString::fromLatin1(key));
    m_listSortDirection = new QToolButton;
    m_listSortDirection->setObjectName(QStringLiteral("Icon"));
    m_listSortDirection->setProperty("testId", "wordListSortDirection");
    m_listSortDirection->setFixedSize(30, 30);
    m_listSortDirection->setIconSize(QSize(16, 16));
    m_listSortDirection->setCursor(Qt::PointingHandCursor);
    m_listSortDirection->setFocusPolicy(Qt::NoFocus);
    auto* countLine = new QHBoxLayout;
    countLine->setSpacing(8);
    countLine->addWidget(m_listCount, 1);
    auto* sortLabel = new QLabel(tr("Sort"));
    sortLabel->setObjectName(QStringLiteral("Muted"));
    countLine->addWidget(sortLabel);
    countLine->addWidget(m_listSort);
    countLine->addWidget(m_listSortDirection);
    lay->addLayout(countLine);
    showListSort();
    // The words with no meaning yet, and a way to find theirs (the owner's report, 2026-12-08: "some of the meanings in
    // my word list are still empty"); while it runs, how far it got and Stop.
    m_findMeanings = wrapLabel("wordListFindMeanings", "Muted");
    m_findMeanings->setTextFormat(Qt::RichText);
    m_findMeanings->setTextInteractionFlags(Qt::LinksAccessibleByMouse | Qt::LinksAccessibleByKeyboard);
    m_findMeanings->setOpenExternalLinks(false);
    m_findMeanings->hide();
    lay->addWidget(m_findMeanings);
    connect(m_findMeanings, &QLabel::linkActivated, this, [this](const QString& link) {
        if (link == QLatin1String("find")) findMissingMeanings();
        else if (link == QLatin1String("stop")) stopFindingMeanings();
        else if (link == QLatin1String("addHighlights")) addMissingHighlights();
        else if (link == QLatin1String("undoHighlights")) undoAddedHighlights();
    });
    // Another order: in its usual direction (the box's key); the arrow: the other direction of the same order.
    connect(m_listSort, &QComboBox::currentIndexChanged, this, [this] { setListSort(m_listSort->currentData().toString()); });
    connect(m_listSortDirection, &QToolButton::clicked, this, [this] {
        const SortOrder* o = sortOrderOf(m_settings.wordListSort);
        if (!o || qstrcmp(o->up, o->down) == 0) return;
        setListSort(QString::fromLatin1(m_settings.wordListSort == QLatin1String(o->up) ? o->down : o->up));
    });
    // A heading: its order; the same heading again, the other way round.
    m_list->header()->setSectionsClickable(true);
    m_list->header()->setSortIndicatorShown(true);
    connect(m_list->header(), &QHeaderView::sectionClicked, this, [this](int column) {
        // Every heading, and again the other way round (the owner's request, 2026-11-26: only Word did). Book and
        // Page both go by the place in the book.
        static const char* const pairs[][2] = {{"az", "za"},       {"meaning", "meaning-za"}, {"book", "book-reverse"},
                                               {"book", "book-reverse"}, {"recent", "recent-oldest"}, {"lookups", "lookups-least"}};
        if (column < 0 || column >= int(std::size(pairs))) return;
        const QString first = QString::fromLatin1(pairs[column][0]), second = QString::fromLatin1(pairs[column][1]);
        setListSort(m_settings.wordListSort == first ? second : first);
    });
    // One list that scrolls on and on (the owner's request, 2026-12-13: "we have a page selector at the bottom. I would
    // rather it be infinite scroll"; numbered pages since 2026-11-25 before): rows are made kListChunk at a time, the
    // next ones as the scrolling nears the end (all of the owner's 2,600 words at once took over a second).
    connect(m_list->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int value) {
        if (value >= m_list->verticalScrollBar()->maximum() - 4 * qMax(20, m_list->sizeHintForRow(0))) loadMoreListRows();
    });
    m_buttonRows[0] = new QHBoxLayout;
    m_buttonRows[1] = new QHBoxLayout;
    auto button = [&](const QString& text, const char* id, const QString& tip) {
        auto* b = new QPushButton(text);
        b->setProperty("testId", id);
        b->setToolTip(tip);
        m_listButtons << b;
        return b;
    };
    QPushButton* star = button(tr("Star"), "wordStar", tr("Starred words can be practiced on their own."));
    QPushButton* show = button(tr("Show in Book"), "wordShow", tr("Opens the book where the word was last looked up."));
    QPushButton* reset = button(tr("Start Over"), "wordReset", tr("The word's cards become new again."));
    QPushButton* del = button(tr("Delete"), "wordDelete", tr("Removes the word and its cards from the word log."));
    // The words selected: practised on their own now, or kept in a deck (the owner's request, 2026-12-10).
    QPushButton* decks = button(tr("Decks ▾"), "wordDecks", tr("Practice the selected words on their own, or keep them in a deck"));
    connect(decks, &QPushButton::clicked, this, [this, decks] {
        std::unique_ptr<QMenu> menu(decksMenu());
        if (m_interactive) menu->exec(decks->mapToGlobal(QPoint(0, decks->height())));
    });
    // Every word's meaning in each sentence it was read in, from Gemini Flash (the owner's request, 2026-12-10).
    QPushButton* redefine = button(tr("Redefine in Context…"), "wordRedefine",
                                   tr("Each word's meaning in every sentence it was read in, from Gemini Flash; new meanings are added"));
    connect(redefine, &QPushButton::clicked, this, &PracticeView::contextRequested);
    QPushButton* exp = button(tr("Export…"), "wordExport", tr("A tab-separated file Anki can import (File > Import), also opens in a spreadsheet."));
    m_exportButton = exp;
    lay->addLayout(m_buttonRows[0]);
    lay->addLayout(m_buttonRows[1]);
    placeListButtons();

    // Another search or book: from the top.
    connect(m_search, &QLineEdit::textChanged, this, [this] {
        m_listFromTop = true;
        fillList();
    });
    connect(m_listBook, &QComboBox::currentIndexChanged, this, [this] {
        m_listFromTop = true;
        fillList();
    });
    // A double-click on the meaning: Change Meaning, where it can be typed or chosen from what the engines give.
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int column) {
        if (column == 1) openMeaningDialog(it);
    });
    connect(m_list, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* it, int column) {
        if (column != 1) goToWord(it);   // the meaning: Change Meaning (above)
    });
    // Right-click a word: go to it in the book, or change its meaning (the owner's request, 2026-11-25).
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QTreeWidgetItem* it = m_list->itemAt(at);
        if (!it) return;
        if (!it->isSelected()) m_list->setCurrentItem(it);
        std::unique_ptr<QMenu> menu(wordMenu(it));
        if (m_interactive) menu->exec(m_list->viewport()->mapToGlobal(at));
    });
    connect(star, &QPushButton::clicked, this, &PracticeView::starSelected);
    connect(show, &QPushButton::clicked, this, [this] { goToWord(currentListItem()); });
    connect(reset, &QPushButton::clicked, this, &PracticeView::startOverSelected);
    connect(del, &QPushButton::clicked, this, &PracticeView::deleteSelected);
    connect(exp, &QPushButton::clicked, this, [this] {
        if (!m_interactive) return;
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString path = QFileDialog::getSaveFileName(this, tr("Export Word Log"), dir + QStringLiteral("/Biblioglot words.txt"),
                                                          tr("Tab-separated text (*.txt *.tsv)"));
        if (path.isEmpty()) return;
        QString err;
        if (!exportTo(path, &err)) QMessageBox::warning(this, tr("Export Word Log"), tr("Couldn't save the file. %1").arg(err));
    });
    return page;
}

void PracticeView::goToWord(QTreeWidgetItem* it)
{
    if (!it) return;
    const core::WordEntry w = m_log->word(it->data(0, Qt::UserRole).toInt());
    if (w.bookId) emit showInBookRequested(w.bookId, w.cfi, w.spine, w.start, w.end);
}

void PracticeView::starSelected()
{
    // All starred: unstar them; else star them all.
    const QList<QTreeWidgetItem*> sel = m_list->selectedItems();
    bool all = !sel.isEmpty();
    for (QTreeWidgetItem* it : sel) all = all && m_log->word(it->data(0, Qt::UserRole).toInt()).starred;
    for (QTreeWidgetItem* it : sel) {
        core::WordEntry w = m_log->word(it->data(0, Qt::UserRole).toInt());
        w.starred = !all;
        m_log->update(w);
    }
    fillList();
}

void PracticeView::startOverSelected()
{
    for (QTreeWidgetItem* it : m_list->selectedItems()) m_log->resetCards(it->data(0, Qt::UserRole).toInt());
    fillList();
}

void PracticeView::deleteSelected()
{
    const QList<QTreeWidgetItem*> sel = m_list->selectedItems();
    if (sel.isEmpty()) return;
    if (m_interactive && QMessageBox::question(this, tr("Delete Words"),
                                               tr("Delete %1 from the word log? Their practice history goes too.")
                                                   .arg(count(int(sel.size()), tr("word"), tr("words")))) != QMessageBox::Yes)
        return;
    for (QTreeWidgetItem* it : sel) m_log->remove(it->data(0, Qt::UserRole).toInt());
    fillList();
}

QMenu* PracticeView::wordMenu(QTreeWidgetItem* it)
{
    // Everything that can be done to a word, here too (the owner's request, 2026-11-25: "all of the common
    // options, even though they are already listed elsewhere"). Star, Start Over and Delete act on every word
    // selected, as their buttons do.
    auto* menu = new QMenu(this);
    if (!it->isSelected()) {
        m_list->clearSelection();
        it->setSelected(true);
    }
    m_list->setCurrentItem(it, 0, QItemSelectionModel::NoUpdate);
    const core::WordEntry w = m_log->word(it->data(0, Qt::UserRole).toInt());
    const QList<QTreeWidgetItem*> sel = m_list->selectedItems();
    const int n = int(sel.size());
    bool allStarred = n > 0;
    for (QTreeWidgetItem* s : sel) allStarred = allStarred && m_log->word(s->data(0, Qt::UserRole).toInt()).starred;
    auto add = [menu](const QString& text, const char* id) {
        QAction* a = menu->addAction(text);
        a->setProperty("testId", id);
        return a;
    };
    // Everything about the word on one page (the owner's request, 2026-12-11: "there's just so many options ... it's
    // hard to be able to have them in one drop-down menu ... a more options button, and it will open up a new window all
    // about that one particular word"): its meanings, every place with its whole sentence and meaning there, Copy and
    // Start Over. The menu keeps the actions used most; Places and Meanings are also the Page and Meaning cells' buttons.
    QAction* details = add(tr("Word Details…"), "wordDetails");
    details->setToolTip(tr("Everything about the word on one page: its meanings, and each sentence it was read in"));
    QFont bold = details->font();
    bold.setBold(true);
    details->setFont(bold);
    menu->addSeparator();
    QAction* go = add(w.pageLabel.isEmpty() ? tr("Go to Word") : tr("Go to Word (Page %1)").arg(w.pageLabel), "wordGoTo");
    go->setEnabled(w.bookId != 0);
    if (!go->isEnabled()) go->setToolTip(tr("This word wasn't looked up in a book of the library (or its book was removed)."));
    QAction* change = add(tr("Change Meaning…"), "wordChangeMeaning");
    change->setToolTip(tr("Type a meaning, or choose one from your Word List, the dictionaries or the translation engines."));
    QAction* dictionary = add(tr("Dictionary"), "wordDictionary");
    // The word read aloud in its language (the owner's request, 2026-12-15: "add text to speech in the word list menu").
    QAction* hear = add(tr("Hear Pronunciation"), "wordHear");
    menu->addSeparator();
    // The words selected, practised on their own or kept in a deck (the owner's request, 2026-12-10). Practised only
    // when two or more are selected (the owner's rule, 2026-12-10: "The 'practice this word' option should not exist,
    // only 'practice these words'").
    if (n > 1) {
        QAction* practiceThese = add(tr("Practice These %1 Words").arg(n), "wordPracticeThese");
        connect(practiceThese, &QAction::triggered, this, [this] { practiceWords(selectedWordIds()); });
    }
    QMenu* toDeck = addToDeckMenu(menu);
    toDeck->setTitle(n > 1 ? tr("Add %1 Words to Deck").arg(n) : tr("Add to Deck"));
    toDeck->menuAction()->setProperty("testId", "wordAddToDeck");
    menu->addMenu(toDeck);
    if (shownDeck()) {
        QAction* out = add(tr("Remove From This Deck"), "wordRemoveFromDeck");
        connect(out, &QAction::triggered, this, &PracticeView::removeSelectedFromDeck);
    }
    menu->addSeparator();
    QAction* star = add(allStarred ? tr("Unstar") : tr("Star"), "wordMenuStar");
    QAction* del = add(n > 1 ? tr("Delete %1…").arg(count(n, tr("word"), tr("words"))) : tr("Delete…"), "wordMenuDelete");
    const QPersistentModelIndex row = m_list->indexFromItem(it);
    auto item = [this, row] { return row.isValid() ? m_list->itemFromIndex(row) : nullptr; };
    connect(details, &QAction::triggered, this, [this, item] {
        if (QTreeWidgetItem* i = item()) showWordDetails(i->data(0, Qt::UserRole).toInt());
    });
    connect(go, &QAction::triggered, this, [this, item] { goToWord(item()); });
    connect(dictionary, &QAction::triggered, this, [this, item] { showDictionary(item()); });
    connect(hear, &QAction::triggered, this, [this, item] {
        if (QTreeWidgetItem* i = item()) {
            // As Word Details' Hear: the word as it was read.
            const core::WordEntry e = m_log->word(i->data(0, Qt::UserRole).toInt());
            if (e.id) emit speakRequested(e.text, e.language.isEmpty() ? QStringLiteral("es") : e.language);
        }
    });
    connect(change, &QAction::triggered, this, [this, item] {
        if (QTreeWidgetItem* i = item()) openMeaningDialog(i);
    });
    connect(star, &QAction::triggered, this, &PracticeView::starSelected);
    connect(del, &QAction::triggered, this, &PracticeView::deleteSelected);
    return menu;
}

QMenu* PracticeView::wordMenuForRow(int row)
{
    QTreeWidgetItem* it = m_list->topLevelItem(row);
    return it ? wordMenu(it) : nullptr;
}

QMenu* PracticeView::meaningsMenuForRow(int row)
{
    QTreeWidgetItem* it = m_list->topLevelItem(row);
    return it ? meaningsMenu(it, this) : nullptr;
}

QMenu* PracticeView::placesMenuForRow(int row)
{
    QTreeWidgetItem* it = m_list->topLevelItem(row);
    return it ? placesMenu(it, this, true) : nullptr;
}

QRect PracticeView::chipRect(int row, int column) const
{
    QTreeWidgetItem* it = m_list->topLevelItem(row);
    const int count = it && column >= 1 && column <= 3 ? it->data(column, kChipRole).toInt() : 0;
    if (count <= 0) return {};
    return meaningsChipRect(m_list->visualItemRect(it).intersected(m_list->visualRect(m_list->indexFromItem(it, column))), QFontMetrics(m_list->font()), count);
}

QTreeWidgetItem* PracticeView::chipAt(const QPoint& at, int* column) const
{
    const QModelIndex index = m_list->indexAt(at);
    if (!index.isValid() || index.column() < 1 || index.column() > 3 || index.data(kChipRole).toInt() <= 0) return nullptr;
    QTreeWidgetItem* it = m_list->itemFromIndex(index);
    if (!chipRect(m_list->indexOfTopLevelItem(it), index.column()).contains(at)) return nullptr;
    if (column) *column = index.column();
    return it;
}

QMenu* PracticeView::placesMenu(QTreeWidgetItem* it, QWidget* parent, bool tickShown)
{
    // Every place the word was looked up or highlighted, the latest first (the owner's request, 2026-12-08: "reveal
    // all the locations, right now it only goes to the most recent location"); one chosen opens its book there. From
    // the Page cell's button (`tickShown`: the place the row shows ticked) and right-click > Places. How many: the
    // menu's "places" property.
    auto* menu = new QMenu(parent);
    menu->setToolTipsVisible(true);
    const core::WordEntry w = m_log->word(it->data(0, Qt::UserRole).toInt());
    const QList<core::WordSeenAt> places = m_log->places(w.id);
    menu->setProperty("places", int(places.size()));
    int counted = 0;
    for (const core::WordSeenAt& p : places) {
        counted += p.times;
        QStringList parts;
        if (!p.pageLabel.isEmpty()) parts << tr("Page %1").arg(p.pageLabel);
        else if (!p.chapter.isEmpty()) parts << p.chapter;
        parts << p.bookTitle;
        if (p.times > 1) parts << tr("%1 Times").arg(p.times);
        const QString sentence = p.sentence.simplified();
        if (!sentence.isEmpty()) parts << QStringLiteral("«%1»").arg(sentence.size() > 48 ? sentence.left(46).trimmed() + QStringLiteral("…") : sentence);
        QAction* a = menu->addAction(parts.join(QStringLiteral(" · ")));
        a->setProperty("testId", "wordPlace");
        a->setEnabled(p.bookId != 0);
        a->setToolTip(p.bookId ? sentence : tr("This book isn't in the library on this device."));
        if (tickShown) {
            a->setCheckable(true);
            a->setChecked(w.isShownPlace(p));   // the one the row shows (not always the latest)
        }
        connect(a, &QAction::triggered, this, [this, p] { emit showInBookRequested(p.bookId, p.cfi, p.spine, p.start, p.end); });
    }
    if (!places.isEmpty() && counted < w.lookups) {
        // Looked up before every place was kept: those lookups' places are unknown.
        menu->addSeparator();
        QAction* note = menu->addAction(tr("Earlier Lookups: No Place Kept"));
        note->setProperty("testId", "wordPlacesEarlier");
        note->setEnabled(false);
    }
    return menu;
}

PracticeView::CardZone PracticeView::cardZoneAt(const QPoint& inPage) const
{
    // The page in three (the owner's request, 2026-12-10, with a sketch: the left side, the middle, the right side):
    // the middle is the card's own width, and at least the middle fifth to the fifth from each edge stays outside it
    // (a card filling a narrow panel still leaves room on both sides for the card before and the next).
    const QRect card(m_cardFrame->mapTo(m_cardPage, QPoint(0, 0)), m_cardFrame->size());
    const int w = m_cardPage->width();
    const int left = qMax(card.left(), w / 5), right = qMin(card.right(), w - w / 5);
    if (inPage.x() < left) return CardZone::Previous;
    if (inPage.x() > right) return CardZone::Next;
    return CardZone::Turn;
}

void PracticeView::cardClicked(const QPoint& global)
{
    switch (cardZoneAt(m_cardPage->mapFromGlobal(global))) {
    case CardZone::Previous: previousCard(); break;
    case CardZone::Next: nextCard(); break;
    case CardZone::Turn: turnCard(); break;
    }
}

void PracticeView::placeListButtons()
{
    // Star, Show in Book, Start Over, Delete, Decks, then Export at the right; beside the book (a narrow panel), Decks
    // and Export on a line of their own: all six on one line pushed the panel's narrowest width past 360 px.
    if (!m_buttonRows[0]) return;   // the Word List isn't made yet
    for (QHBoxLayout* row : m_buttonRows)
        while (QLayoutItem* item = row->takeAt(0)) delete item;   // the widgets stay (their layout items go)
    for (int i = 0; i < int(m_listButtons.size()); ++i) {
        QHBoxLayout* row = i < 4 || !m_compact ? m_buttonRows[0] : m_buttonRows[1];
        if (m_listButtons[i] == m_exportButton) row->addStretch(1);
        row->addWidget(m_listButtons[i]);
    }
    if (m_compact) m_buttonRows[0]->addStretch(1);
}

// ---------------------------------------------------------------- decks

QList<int> PracticeView::selectedWordIds() const
{
    // In the list's order.
    QList<int> ids;
    for (int i = 0; i < m_list->topLevelItemCount(); ++i)
        if (QTreeWidgetItem* it = m_list->topLevelItem(i); it->isSelected()) ids << it->data(0, Qt::UserRole).toInt();
    return ids;
}

int PracticeView::shownDeck() const
{
    const int choice = m_listBook ? m_listBook->currentData().toInt() : 0;
    return choice <= kDeckBase ? kDeckBase - choice : 0;
}

void PracticeView::showDeckInList(int deckId)
{
    showList();
    const int at = m_listBook->findData(kDeckBase - deckId);
    if (at >= 0) m_listBook->setCurrentIndex(at);   // fills the list
}

QMenu* PracticeView::addToDeckMenu(QWidget* parent)
{
    // Every deck, with how many words it has; then New Deck… (named, then the words go in).
    auto* menu = new QMenu(parent);
    for (const core::Deck& d : m_log->decks()) {
        QAction* a = menu->addAction(tr("%1 (%2)").arg(d.name).arg(d.words));
        a->setProperty("testId", "deckChoice");
        a->setProperty("deckId", d.id);
        connect(a, &QAction::triggered, this, [this, id = d.id] { addSelectedToDeck(id); });
    }
    if (!menu->isEmpty()) menu->addSeparator();
    QAction* fresh = menu->addAction(tr("New Deck…"));
    fresh->setProperty("testId", "deckNew");
    connect(fresh, &QAction::triggered, this, [this] { addSelectedToDeck(0); });
    menu->setEnabled(!selectedWordIds().isEmpty());
    return menu;
}

QMenu* PracticeView::decksMenu()
{
    // The Word List's Decks button: the words selected practised on their own now (a set of the moment) or added to a
    // deck; the deck the list shows renamed, deleted, or its selected words taken out of it.
    auto* menu = new QMenu(this);
    menu->setToolTipsVisible(true);
    const int n = int(selectedWordIds().size());
    if (n == 0) {
        QAction* note = menu->addAction(tr("Select Words First (Ctrl+Click or Shift+Click for Several)"));
        note->setProperty("testId", "decksSelectFirst");
        note->setEnabled(false);
        menu->addSeparator();
    }
    // Two or more words (one word alone isn't practised: the owner's rule, 2026-12-10).
    QAction* practice = menu->addAction(n > 1 ? tr("Practice Selected Words (%1)").arg(n) : tr("Practice Selected Words (2 or More)"));
    practice->setProperty("testId", "decksPractice");
    practice->setToolTip(n > 1 ? tr("Flashcards of only these words, now; Save as Deck… on the Practice page keeps them")
                               : tr("Select two or more words (Ctrl+Click or Shift+Click) to practice them"));
    practice->setEnabled(n > 1);
    connect(practice, &QAction::triggered, this, [this] { practiceWords(selectedWordIds()); });
    QMenu* add = addToDeckMenu(menu);
    add->setTitle(n ? tr("Add Selected Words to Deck (%1)").arg(n) : tr("Add Selected Words to Deck"));
    add->menuAction()->setProperty("testId", "decksAdd");
    menu->addMenu(add);
    // Every deck practised from here too, a deck just made included (the owner's request, 2026-12-10: "after I make a
    // deck from this menu, I want to be able to start practicing it from this same menu").
    if (const QList<core::Deck> decks = m_log->decks(); !decks.isEmpty()) {
        auto* practiceDeckMenu = new QMenu(tr("Practice a Deck"), menu);
        practiceDeckMenu->menuAction()->setProperty("testId", "decksPracticeAny");
        for (const core::Deck& d : decks) {
            QAction* a = practiceDeckMenu->addAction(tr("%1 (%2)").arg(d.name).arg(d.words));
            a->setProperty("testId", "deckPracticeChoice");
            a->setProperty("deckId", d.id);
            a->setEnabled(d.words >= 2);
            if (d.words < 2) a->setToolTip(tr("A deck needs two or more words to practice."));
            connect(a, &QAction::triggered, this, [this, id = d.id] { practiceDeck(id); });
        }
        practiceDeckMenu->setToolTipsVisible(true);
        menu->addMenu(practiceDeckMenu);
    }
    if (const int deck = shownDeck()) {
        const core::Deck d = m_log->deck(deck);
        menu->addSeparator();
        QAction* out = menu->addAction(n ? tr("Remove Selected From This Deck (%1)").arg(n) : tr("Remove Selected From This Deck"));
        out->setProperty("testId", "decksRemove");
        out->setEnabled(n > 0);
        connect(out, &QAction::triggered, this, &PracticeView::removeSelectedFromDeck);
        QAction* whole = menu->addAction(tr("Practice This Deck"));
        whole->setProperty("testId", "decksPracticeDeck");
        whole->setEnabled(d.words >= 2);
        if (d.words < 2) whole->setToolTip(tr("A deck needs two or more words to practice."));
        connect(whole, &QAction::triggered, this, [this, deck] { practiceDeck(deck); });
        QAction* rename = menu->addAction(tr("Rename This Deck…"));
        rename->setProperty("testId", "decksRename");
        connect(rename, &QAction::triggered, this, &PracticeView::renameShownDeck);
        QAction* del = menu->addAction(tr("Delete This Deck…"));
        del->setProperty("testId", "decksDelete");
        del->setToolTip(tr("The deck goes; its words stay in the Word List"));
        connect(del, &QAction::triggered, this, &PracticeView::deleteShownDeck);
    }
    return menu;
}

QString PracticeView::askDeckName(const QString& title, const QString& current)
{
    if (!m_interactive) return m_testDeckName;   // tests: never a dialog
    bool ok = false;
    const QString name = QInputDialog::getText(this, title, tr("Name"), QLineEdit::Normal, current, &ok);
    return ok ? name.simplified() : QString();
}

int PracticeView::newDeck(const QString& title)
{
    // A name not taken (any capitals): asked again until one is free, or Cancel.
    QString suggested = tr("Deck %1").arg(m_log->decks().size() + 1);
    for (;;) {
        const QString name = askDeckName(title, suggested);
        if (name.isEmpty()) return 0;
        if (const int id = m_log->createDeck(name)) return id;
        if (!m_interactive) return 0;
        QMessageBox::information(this, title, tr("There is already a deck named %1.").arg(name));
        suggested = name;
    }
}

void PracticeView::refreshDeckChoices()
{
    // Both boxes list the decks as they are now; the choice made stays.
    const QSignalBlocker b1(m_book), b2(m_listBook);
    fillBookChoices(m_book, false);
    fillBookChoices(m_listBook, m_compact);
}

void PracticeView::addSelectedToDeck(int deckId)
{
    const QList<int> ids = selectedWordIds();
    if (ids.isEmpty()) return;
    if (!deckId) deckId = newDeck(tr("New Deck"));
    if (!deckId) return;
    const int added = m_log->addToDeck(deckId, ids);
    const core::Deck d = m_log->deck(deckId);
    m_deckNote = added == int(ids.size()) ? tr("Added to %1 (%2).").arg(d.name).arg(d.words)
                 : added == 0             ? tr("Already in %1.").arg(d.name)
                                          : tr("Added %1 to %2 (%3); the others were in it.").arg(added).arg(d.name).arg(d.words);
    refreshDeckChoices();
    fillList();
}

void PracticeView::removeSelectedFromDeck()
{
    const int deck = shownDeck();
    const QList<int> ids = selectedWordIds();
    if (!deck || ids.isEmpty()) return;
    m_log->removeFromDeck(deck, ids);
    refreshDeckChoices();
    fillList();
}

void PracticeView::renameShownDeck()
{
    const int deck = shownDeck();
    if (!deck) return;
    const QString name = askDeckName(tr("Rename Deck"), m_log->deck(deck).name);
    if (name.isEmpty()) return;
    if (!m_log->renameDeck(deck, name) && m_interactive)
        QMessageBox::information(this, tr("Rename Deck"), tr("There is already a deck named %1.").arg(name));
    refreshDeckChoices();
}

void PracticeView::deleteShownDeck()
{
    const int deck = shownDeck();
    if (!deck) return;
    if (m_interactive &&
        QMessageBox::question(this, tr("Delete Deck"), tr("Delete the deck %1? Its words stay in the Word List.").arg(m_log->deck(deck).name)) != QMessageBox::Yes)
        return;
    m_log->deleteDeck(deck);
    {
        const QSignalBlocker b(m_listBook);
        m_listBook->setCurrentIndex(qMax(0, m_listBook->findData(0)));   // All Books
    }
    refreshDeckChoices();
    m_listFromTop = true;
    fillList();
}

void PracticeView::practiceWords(const QList<int>& ids)
{
    // Practice Selected Words: only these, now. Words From says "Words Chosen (N)" until another choice; Save as Deck…
    // keeps them. Two or more: one word alone isn't practised.
    if (ids.size() < 2) return;
    m_chosenWords = ids;
    showStart();
    {
        const QSignalBlocker b(m_book);
        m_book->setCurrentIndex(qMax(0, m_book->findData(kChosenWords)));
    }
    refreshCounts();
    if (m_start->isEnabled()) startSession();
}

void PracticeView::practiceDeck(int deckId)
{
    showStart();
    {
        const QSignalBlocker b(m_book);
        const int at = m_book->findData(kDeckBase - deckId);
        if (at < 0) return;
        m_book->setCurrentIndex(at);
    }
    refreshCounts();
    if (m_start->isEnabled()) startSession();
}

void PracticeView::saveChosenAsDeck()
{
    if (m_chosenWords.isEmpty()) return;
    const int deck = newDeck(tr("Save as Deck"));
    if (!deck) return;
    m_log->addToDeck(deck, m_chosenWords);
    refreshDeckChoices();
    {
        const QSignalBlocker b(m_book);
        m_book->setCurrentIndex(qMax(0, m_book->findData(kDeckBase - deck)));
    }
    refreshCounts();
}

QMenu* PracticeView::meaningsMenu(QTreeWidgetItem* it, QWidget* parent)
{
    // Every meaning the word was given, the one shown first and ticked; another chosen is shown from now on (and kept
    // over later lookups); Change Meaning… types one.
    auto* menu = new QMenu(parent);
    const int id = it->data(0, Qt::UserRole).toInt();
    const core::WordEntry w = m_log->word(id);
    QStringList all;
    if (!w.translation.trimmed().isEmpty()) all << w.translation;
    for (const QString& a : w.alternatives)
        if (!a.trimmed().isEmpty() && !all.contains(a)) all << a;
    for (const QString& meaning : std::as_const(all)) {
        QAction* a = menu->addAction(meaning);
        a->setCheckable(true);
        a->setChecked(meaning == w.translation);
        a->setProperty("testId", "wordMeaning");
        connect(a, &QAction::triggered, this, [this, id, meaning] {
            if (m_log->chooseMeaning(id, meaning)) fillList();
        });
    }
    menu->addSeparator();
    QAction* change = menu->addAction(tr("Change Meaning…"));
    change->setProperty("testId", "wordMeaningsChange");
    const QPersistentModelIndex row = m_list->indexFromItem(it);
    connect(change, &QAction::triggered, this, [this, row] {
        if (row.isValid())
            if (QTreeWidgetItem* i = m_list->itemFromIndex(row)) openMeaningDialog(i);
    });
    return menu;
}

QTreeWidgetItem* PracticeView::findMeaningAt(const QPoint& at) const
{
    const QModelIndex index = m_list->indexAt(at);
    if (!index.isValid() || index.column() != 1 || !index.data(kNoMeaningRole).toBool()) return nullptr;
    return m_list->itemFromIndex(index);
}

MeaningDialog* PracticeView::changeMeaning(int row)
{
    QTreeWidgetItem* it = m_list->topLevelItem(row);
    return it ? openMeaningDialog(it) : nullptr;
}

MeaningDialog* PracticeView::openMeaningDialog(QTreeWidgetItem* it)
{
    return it ? openMeaningDialogFor(it->data(0, Qt::UserRole).toInt()) : nullptr;
}

MeaningDialog* PracticeView::openMeaningDialogFor(int wordId, QWidget* over)
{
    const core::WordEntry w = wordId ? m_log->word(wordId) : core::WordEntry();
    if (w.id == 0) return nullptr;
    if (m_meaningDialog) m_meaningDialog->close();
    const bool offline = w.bookId && m_settings.offlineBooks.contains(QString::number(w.bookId));
    // Over Word Details when opened from it (else it would open behind that window).
    auto* d = new MeaningDialog(w, m_translator, offline, over ? over : this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    if (!m_interactive) d->setAttribute(Qt::WA_DontShowOnScreen);   // tests: never on the screen
    m_meaningDialog = d;
    // Its lists folded as they were left last time.
    d->setFoldedGroups(m_settings.meaningGroupsFolded);
    connect(d, &MeaningDialog::foldedGroupsChanged, this, [this](const QStringList& keys) {
        if (m_settings.meaningGroupsFolded == keys) return;
        m_settings.meaningGroupsFolded = keys;
        emit settingsChanged();
    });
    connect(d, &MeaningDialog::meaningChosen, this, [this](int id, const QString& meaning, const QStringList& more) {
        m_keepCurrent = id;
        if (m_log->setMeaning(id, meaning, more)) fillList();
    });
    d->open();
    return d;
}

WordDetailsDialog* PracticeView::wordDetails() const { return m_details; }

WordDetailsDialog* PracticeView::showWordDetails(int wordId)
{
    if (!m_details) {
        m_details = new WordDetailsDialog(m_log, m_interactive, this);
        if (!m_interactive) m_details->setAttribute(Qt::WA_DontShowOnScreen);   // tests: never on the screen
        connect(m_details, &WordDetailsDialog::placeRequested, this, &PracticeView::showInBookRequested);
        connect(m_details, &WordDetailsDialog::speakRequested, this, &PracticeView::speakRequested);
        connect(m_details, &WordDetailsDialog::changeMeaningRequested, this, [this](int id) { openMeaningDialogFor(id, m_details); });
        connect(m_details, &WordDetailsDialog::wordsChanged, this, [this] { fillList(); });
    }
    m_details->showWord(wordId);
    return m_details;
}

void PracticeView::findMissingMeanings()
{
    if (!m_translator) return;
    if (!m_finder) {
        m_finder = new core::MeaningFinder(m_translator, m_log, this);
        m_finder->bookOffline = [this](int bookId) { return m_settings.offlineBooks.contains(QString::number(bookId)); };
        connect(m_finder, &core::MeaningFinder::progress, this, &PracticeView::updateFindMeanings);
        connect(m_finder, &core::MeaningFinder::finished, this, [this] {
            const int left = int(m_log->wordsWithoutMeaning().size());
            m_foundText = left == 0 ? tr("Found a meaning for every word (%1).").arg(QLocale().toString(m_finder->filled()))
                                    : tr("Found %1 of %2 meanings. For the others: right-click > Change Meaning….")
                                          .arg(QLocale().toString(m_finder->filled()), QLocale().toString(m_finder->done()));
            fillList();
        });
    }
    m_foundText.clear();
    if (m_finder->start() == 0) fillList();
}

void PracticeView::stopFindingMeanings()
{
    if (m_finder) m_finder->stop();
}

QString PracticeView::findMeaningsText() const { return m_findMeanings && m_findMeanings->isVisible() ? m_findMeanings->text() : QString(); }

void PracticeView::updateFindMeanings()
{
    if (!m_findMeanings) return;
    if (m_finder && m_finder->running()) {
        m_findMeanings->setText(tr("Finding meanings: %1 of %2 · <a href=\"stop\">Stop</a>")
                                    .arg(QLocale().toString(m_finder->done()), QLocale().toString(m_finder->total())));
        m_findMeanings->show();
        return;
    }
    const int missing = m_translator ? int(m_log->wordsWithoutMeaning().size()) : 0;
    QStringList parts;
    if (!m_foundText.isEmpty()) parts << m_foundText.toHtmlEscaped();
    if (missing > 0)
        parts << tr("%1 without a meaning · <a href=\"find\">Find Missing Meanings</a>").arg(count(missing, tr("word"), tr("words")));
    if (!m_highlightsText.isEmpty()) parts << m_highlightsText;
    if (const int hl = missingHighlightCount(); hl > 0)
        parts << tr("%1 highlighted but not in the Word List · <a href=\"addHighlights\">Add Them…</a>").arg(count(hl, tr("word"), tr("words")));
    m_findMeanings->setText(parts.join(QStringLiteral("<br>")));
    m_findMeanings->setVisible(!parts.isEmpty());
}

int PracticeView::missingHighlightCount()
{
    // Counted again now and then, not at every change of the list (it reads every highlight).
    constexpr qint64 kMissingRecountMs = 30000;
    if (m_missingHighlights < 0 || !m_missingCounted.isValid() || m_missingCounted.elapsed() > kMissingRecountMs) {
        m_missingHighlights = int(m_log->missingHighlights().size());
        m_missingCounted.start();
    }
    return m_missingHighlights;
}

QDialog* PracticeView::missingHighlightsDialog(const QList<core::WordLog::MissingHighlight>& list)
{
    auto* d = new QDialog(this);
    d->setWindowTitle(tr("Add Missing Highlights"));
    d->setProperty("testId", "missingHighlightsDialog");
    auto* lay = new QVBoxLayout(d);
    auto* intro = new QLabel(tr("These words were highlighted while Add Highlighted Words to the Word List was off. They join the "
                                "Word List dated by their highlight, with the offline dictionary's meaning. A copy of the library is "
                                "made first, and Undo takes them away again."));
    intro->setWordWrap(true);
    lay->addWidget(intro);
    // Grouped by book (the book of the latest highlight), a check box on each book and each word, all ticked (the
    // owner's choice, 2026-12-18); the book with the latest highlight first, and in each the latest highlight first,
    // as Newest First will show them.
    auto* tree = new QTreeWidget;
    tree->setProperty("testId", "missingHighlightsList");
    tree->setHeaderLabels({tr("Word"), tr("Highlighted")});
    auto lastOf = [&](int i) { return list[i].times.isEmpty() ? QDateTime() : list[i].times.last(); };
    QList<int> order;
    for (int i = 0; i < list.size(); ++i) order << i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return lastOf(a) > lastOf(b); });
    QHash<QString, QTreeWidgetItem*> books;
    for (int i : order) {
        const auto& m = list[i];
        const QString title = m.places.isEmpty() ? tr("No Book") : m.places.last().bookTitle;
        QTreeWidgetItem*& book = books[title];
        if (!book) {
            book = new QTreeWidgetItem(tree, {title});
            book->setFlags(book->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate);
            book->setCheckState(0, Qt::Checked);
            book->setExpanded(true);
            QFont f = book->font(0);
            f.setBold(true);
            book->setFont(0, f);
        }
        auto* it = new QTreeWidgetItem(book, {m.text, QLocale().toString(lastOf(i).toLocalTime().date(), QLocale::ShortFormat)});
        it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
        it->setCheckState(0, Qt::Checked);
        it->setData(0, Qt::UserRole, i);
    }
    for (QTreeWidgetItem* b : std::as_const(books)) b->setText(0, tr("%1 (%2)").arg(b->text(0)).arg(b->childCount()));
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setStretchLastSection(false);
    lay->addWidget(tree, 1);
    auto* buttons = new QDialogButtonBox;
    QPushButton* add = buttons->addButton(QString(), QDialogButtonBox::AcceptRole);
    add->setProperty("testId", "missingHighlightsAdd");
    add->setDefault(true);
    // The button says how many are ticked; none ticked: nothing to add.
    auto showCount = [this, d, add] {
        const int n = int(chosenMissingHighlights(d).size());
        add->setText(n == 1 ? tr("Add 1 Word") : tr("Add %1 Words").arg(QLocale().toString(n)));
        add->setEnabled(n > 0);
    };
    connect(tree, &QTreeWidget::itemChanged, d, showCount);
    QPushButton* cancel = buttons->addButton(QDialogButtonBox::Cancel);
    cancel->setProperty("testId", "missingHighlightsCancel");
    connect(buttons, &QDialogButtonBox::accepted, d, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, d, &QDialog::reject);
    lay->addWidget(buttons);
    showCount();
    d->resize(560, 480);
    return d;
}

QList<int> PracticeView::chosenMissingHighlights(QDialog* d)
{
    QList<int> out;
    QTreeWidget* tree = nullptr;
    if (d)
        for (QTreeWidget* t : d->findChildren<QTreeWidget*>())
            if (t->property("testId").toString() == QLatin1String("missingHighlightsList")) tree = t;
    if (!tree) return out;
    for (int b = 0; b < tree->topLevelItemCount(); ++b)
        for (int w = 0; w < tree->topLevelItem(b)->childCount(); ++w) {
            const QTreeWidgetItem* it = tree->topLevelItem(b)->child(w);
            if (it->checkState(0) == Qt::Checked) out << it->data(0, Qt::UserRole).toInt();
        }
    std::sort(out.begin(), out.end());
    return out;
}

void PracticeView::recountMissingHighlights()
{
    m_missingHighlights = -1;
    if (m_findMeanings && page() == ListPage) updateFindMeanings();
}

int PracticeView::addMissingHighlights()
{
    const QList<core::WordLog::MissingHighlight> list = m_log->missingHighlights();
    m_missingHighlights = int(list.size());
    m_missingCounted.start();
    if (list.isEmpty()) {
        updateFindMeanings();
        return 0;
    }
    bool yes = false;
    QList<core::WordLog::MissingHighlight> chosen;
    {
        std::unique_ptr<QDialog> d(missingHighlightsDialog(list));
        if (m_missingAnswerForTests) yes = m_missingAnswerForTests(d.get());
        else if (m_interactive) yes = d->exec() == QDialog::Accepted;
        if (yes)
            for (int i : chosenMissingHighlights(d.get())) chosen << list[i];
    }
    if (!yes || chosen.isEmpty()) return 0;
    QString folder = appdata::folder();
    if (folder.isEmpty()) folder = QDir::tempPath();
    // With milliseconds: an Undo and a second Add in the same second get their own copy.
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QDir dir(folder);
    if (!m_log->copyLibrary(dir.filePath(QStringLiteral("library-before-highlights-%1.sqlite").arg(stamp)))) {
        m_highlightsText = tr("The library couldn't be copied first, so nothing was added.").toHtmlEscaped();
        updateFindMeanings();
        return 0;
    }
    m_highlightsUndo = dir.filePath(QStringLiteral("highlights-added-%1.txt").arg(stamp));
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    const int n = m_log->addMissingHighlights(
        chosen, [this](const QString& text, const QString& language) {
            return m_translator ? m_translator->offlineMeaning(text, language) : core::TranslationResult();
        },
        m_highlightsUndo);
    QGuiApplication::restoreOverrideCursor();
    m_highlightsText = n > 0 ? tr("Added %1 from highlights · <a href=\"undoHighlights\">Undo</a>").arg(count(n, tr("word"), tr("words")))
                             : tr("Nothing was added.").toHtmlEscaped();
    m_missingHighlights = -1;
    refresh();
    emit wordsChanged();
    return n;
}

int PracticeView::undoAddedHighlights()
{
    if (m_highlightsUndo.isEmpty()) return 0;
    const int n = m_log->undoAddedHighlights(m_highlightsUndo);
    m_highlightsUndo.clear();
    m_highlightsText = tr("Took away %1 added from highlights.").arg(count(n, tr("word"), tr("words"))).toHtmlEscaped();
    m_missingHighlights = -1;
    refresh();
    emit wordsChanged();
    return n;
}

void PracticeView::showDictionaryForRow(int row) { showDictionary(m_list->topLevelItem(row)); }

void PracticeView::showDictionary(QTreeWidgetItem* it)
{
    if (!it) return;
    const core::WordEntry w = m_log->word(it->data(0, Qt::UserRole).toInt());
    if (!w.id) return;
    if (!m_dictCard) {
        // Clicks anywhere in the window, and Esc, close it (eventFilter).
        qApp->installEventFilter(this);
        m_dictCard = new DictionaryPopup(this);
        connect(m_dictCard, &DictionaryPopup::speakRequested, this, &PracticeView::speakRequested);
        connect(m_dictCard, &DictionaryPopup::settingsRequested, this, &PracticeView::translationSettingsRequested);
        // A word of the entry double-clicked: its card from the dictionaries (as the reader's card does).
        m_dictCard->setWordFinder([this](const QString& word, const QString& language, const QRect& anchor) -> QString {
            if (!m_settings.useDictionary) return tr("The offline dictionaries are turned off (Settings > Translation).");
            const core::FoundCard f = core::findDictionaryCard(m_dictionaries, word, language);
            if (!f.found()) return tr("No dictionary here has “%1”.").arg(word);
            const core::FoundCard defs = core::findDictionaryCard(m_dictionaries, word, language, core::DictionaryKind::Definitions);
            const core::FoundCard trans = core::findDictionaryCard(m_dictionaries, word, language, core::DictionaryKind::Translating);
            if (defs.found() && trans.found() && trans.dictionary->info().target != language)
                m_dictCard->showSides({defs.card, defs.title, defs.source, defs.fullDefinition, language},
                                      {trans.card, trans.title, trans.source, trans.fullDefinition, trans.dictionary->info().target}, anchor);
            else
                m_dictCard->showCard(f.card, f.title, f.source, f.fullDefinition, anchor, false);
            return QString();
        });
        connect(m_dictCard, &DictionaryPopup::fullDefinitionRequested, this, [this](const QUrl& url) {
            if (m_interactive) QDesktopServices::openUrl(url);
        });
        // Its size dragged at its edges or corner: the same as the reader's card, kept (the owner's request, 2026-12-10).
        connect(m_dictCard, &DictionaryPopup::sizeChosen, this, [this](const QSize& s) {
            const int width = s.isEmpty() ? 0 : s.width(), height = s.isEmpty() ? 0 : s.height();
            if (m_settings.dictionaryCardWidth == width && m_settings.dictionaryCardHeight == height) return;
            m_settings.dictionaryCardWidth = width;
            m_settings.dictionaryCardHeight = height;
            emit settingsChanged();
        });
    }
    m_dictCard->setChosenSize(QSize(m_settings.dictionaryCardWidth, m_settings.dictionaryCardHeight));
    const QString text = w.headword();
    const QString book = w.language.isEmpty() ? QStringLiteral("es") : w.language;
    const QString mine = core::languages::readerLanguage();
    const bool on = m_settings.useDictionary;
    // The meaning saved with the word, as an answer: a card is made from it where no dictionary has the word.
    core::TranslationResult saved;
    saved.text = w.text;
    saved.lemma = w.lemma;
    saved.translation = w.translation;
    saved.alternatives = w.alternatives;
    saved.partOfSpeech = w.partOfSpeech;
    saved.definition = w.definition;
    const QString savedSource = tr("Source: the meaning saved in your Word List");
    auto wiktionary = [](const core::DictionaryCard& card, const QString& edition, const QString& language) {
        if (card.isEmpty()) return QUrl();
        QUrl u(QStringLiteral("https://%1.wiktionary.org/wiki/").arg(edition) +
               QString(card.headwords.first().word).replace(QLatin1Char(' '), QLatin1Char('_')));
        if (edition != language) u.setFragment(QLocale::languageToString(QLocale(language).language()));
        return u;
    };
    // The side in the reader's language: a translating dictionary's entry, else one made from the saved meaning.
    DictionaryPopup::Side reader;
    reader.language = mine;
    const core::FoundCard trans = on ? core::findDictionaryCard(m_dictionaries, text, book, core::DictionaryKind::Translating) : core::FoundCard();
    if (trans.found() && trans.dictionary->info().target != book) {
        reader = {trans.card, trans.title, trans.source, trans.fullDefinition, mine};
    } else if (const core::DictionaryCard made = DictionaryPopup::cardFromResult(saved, false, book); !made.isEmpty()) {
        reader = {made, tr("Your Word List"), savedSource, wiktionary(made, mine, book), mine};
    }
    // The side in the book's language: a dictionary of definitions, else the saved definition, else why there is none.
    DictionaryPopup::Side own;
    own.language = book;
    const core::FoundCard defs = on ? core::findDictionaryCard(m_dictionaries, text, book, core::DictionaryKind::Definitions) : core::FoundCard();
    if (defs.found()) {
        own = {defs.card, defs.title, defs.source, defs.fullDefinition, book};
    } else if (const core::DictionaryCard made = DictionaryPopup::cardFromResult(saved, true, book); !made.isEmpty()) {
        own = {made, tr("Your Word List"), savedSource, wiktionary(made, book, book), book};
    } else {
        own.title = core::languages::displayName(book);
        own.missing = on ? tr("No dictionary of definitions here has this word.") : tr("The offline dictionaries are turned off (Settings > Translation).");
    }
    const QRect row = m_list->visualItemRect(it);
    const QRect anchor(m_list->viewport()->mapTo(this, row.topLeft()), row.size());
    m_dictCard->setTheme(m_theme);
    m_dictCard->setTranslateLink(false);
    m_dictCard->clearTrail();
    m_dictCard->setSpeech(text, book);
    m_dictCard->setHighlight(false, false, QColor());
    if (book == mine || reader.card.isEmpty()) {
        const DictionaryPopup::Side& s = book == mine && !own.card.isEmpty() ? own : !reader.card.isEmpty() ? reader : own;
        if (s.card.isEmpty()) {
            m_dictCard->showSides(own, reader, anchor);   // says why on the empty side
            return;
        }
        m_dictCard->showCard(s.card, s.title, s.source, s.fullDefinition, anchor, false);
        return;
    }
    // The book's language first, as the reader's Dictionary, when it has the word; else the reader's first, with
    // the other side saying why it's empty (Flip turns the card over).
    if (own.card.isEmpty()) m_dictCard->showSides(reader, own, anchor);
    else m_dictCard->showSides(own, reader, anchor);
}

QTreeWidgetItem* PracticeView::currentListItem() const
{
    if (QTreeWidgetItem* it = m_list->currentItem()) return it;
    const auto sel = m_list->selectedItems();
    return sel.isEmpty() ? nullptr : sel.first();
}

void PracticeView::showList()
{
    {
        const QSignalBlocker b(m_listBook);
        fillBookChoices(m_listBook, m_compact);
    }
    m_pages->setCurrentIndex(ListPage);
    m_tabList->setChecked(true);
    m_tabPractice->setChecked(false);
    fillList();
}

namespace {

// The Word column's text: a star for a starred word, a passage's start.
QString wordLabel(const core::WordEntry& w)
{
    return (w.starred ? QStringLiteral("★ ") : QString()) + (w.passage ? w.text.left(60) + QStringLiteral("…") : w.headword());
}

}  // namespace

void PracticeView::fillList()
{
    // The words matching are kept; rows are made only for the page showing. A row for every word (hidden when on
    // another page), each with a query for its next review, took over a second with the owner's 2,600 words, at
    // every opening of Practice and every step of dragging the panel's edge (2026-11-26).
    // The same words stay selected (after Star or Start Over).
    m_keepSelected.clear();
    for (QTreeWidgetItem* it : m_list->selectedItems()) m_keepSelected.insert(it->data(0, Qt::UserRole).toInt());
    m_keepCurrent = m_list->currentItem() ? m_list->currentItem()->data(0, Qt::UserRole).toInt() : 0;
    const QString needle = core::practice::foldAccents(m_search->text().trimmed().toLower());
    m_listEntries.clear();
    m_naturalWidths.clear();
    const int choice = m_listBook->currentData().toInt();
    QList<core::WordEntry> all = m_log->words(choice == kThisPage ? m_openBook : qMax(0, choice));
    if (choice <= kDeckBase) {
        // A deck: its words.
        const QSet<int> in = m_log->deckWords(kDeckBase - choice);
        QList<core::WordEntry> kept;
        for (const core::WordEntry& w : std::as_const(all))
            if (in.contains(w.id)) kept << w;
        all = kept;
    }
    if (choice == kThisPage) {
        // Where each word was last looked up or highlighted: on the pages showing now.
        QList<core::WordEntry> here;
        for (const core::WordEntry& w : all)
            if (m_openBook && w.spine == m_pageSpine && w.start >= m_pageStart && w.start < m_pageEnd) here << w;
        std::sort(here.begin(), here.end(), [](const core::WordEntry& a, const core::WordEntry& b) { return a.start < b.start; });
        all = here;
    }
    // In the word, its dictionary form or its meanings; or the same word read another way ("los tobillos" finds
    // "tobillo"; the owner's request, 2026-12-07).
    const core::WordLog::Search search(m_search->text());
    for (const core::WordEntry& w : all) {
        if (!needle.isEmpty() && !search.matches(w)) continue;
        m_listEntries << w;
    }
    sortListEntries();
    if (!listColumnsKept()) fitListColumns();   // the widths follow the words listed
    const int shown = int(m_listEntries.size());
    m_listCount->setText(shown == int(all.size()) ? count(shown, tr("word"), tr("words"))
                                                   : tr("%1 of %2").arg(QLocale().toString(shown), count(int(all.size()), tr("word"), tr("words"))));
    if (choice == kThisPage && all.isEmpty())
        m_listCount->setText(tr("No words on this page yet. Translate or highlight one and it shows here."));
    if (choice <= kDeckBase && all.isEmpty())
        m_listCount->setText(tr("No words in this deck yet. Select words in All Books, then Decks > Add Selected Words to Deck."));
    if (!m_deckNote.isEmpty()) m_listCount->setText(m_listCount->text() + QStringLiteral(" · ") + m_deckNote);
    m_deckNote.clear();
    updateFindMeanings();
    m_listDirty = true;
    showListRows();
    if (m_details) m_details->refresh();   // Word Details open: the word as it is now (a meaning changed, a run, a sync)
}

void PracticeView::setListSort(const QString& key)
{
    if (!sortOrderOf(key)) return;
    if (m_settings.wordListSort != key) {
        m_settings.wordListSort = key;
        emit settingsChanged();
    }
    showListSort();
    m_listFromTop = true;   // another order: from the top
    fillList();
}

void PracticeView::showListSort()
{
    // The Sort box on the order, the arrow on its direction (with what a click turns it to).
    if (!m_listSort || !m_listSortDirection) return;   // not made yet
    const QString key = m_settings.wordListSort;
    const SortOrder* o = sortOrderOf(key);
    {
        const QSignalBlocker b(m_listSort);
        m_listSort->setCurrentIndex(qMax(0, o ? m_listSort->findData(QString::fromLatin1(o->box)) : 0));
    }
    const bool both = o && qstrcmp(o->up, o->down) != 0;
    const bool up = !both || key == QLatin1String(o->up);
    auto label = [this](const QString& k) {
        static const QHash<QString, const char*> labels{
            {"recent", QT_TR_NOOP("Recently Looked Up")}, {"recent-oldest", QT_TR_NOOP("Looked Up Longest Ago")},
            {"newest", QT_TR_NOOP("Newest First")}, {"oldest", QT_TR_NOOP("Oldest First")},
            {"az", QT_TR_NOOP("A to Z")}, {"za", QT_TR_NOOP("Z to A")}, {"meaning", QT_TR_NOOP("Meaning A to Z")},
            {"meaning-za", QT_TR_NOOP("Meaning Z to A")}, {"book", QT_TR_NOOP("Book Order")},
            {"book-reverse", QT_TR_NOOP("Book Order, Last First")}, {"lookups", QT_TR_NOOP("Most Looked Up")},
            {"lookups-least", QT_TR_NOOP("Least Looked Up")}, {"starred", QT_TR_NOOP("Starred First")}};
        return tr(labels.value(k, ""));
    };
    m_listSortDirection->setIcon(icons::icon(up ? "sortUp" : "sortDown", m_theme.fg));
    m_listSortDirection->setEnabled(both && m_listSort->isEnabled());
    m_listSortDirection->setToolTip(both ? tr("%1: click for %2").arg(label(key), label(QString::fromLatin1(up ? o->down : o->up)))
                                         : tr("This order goes one way only"));
}

QString PracticeView::listSort() const { return m_settings.wordListSort; }

void PracticeView::sortListEntries()
{
    // This Page: always the order on the page (the words are few, and read in that order).
    const bool thisPage = m_listBook->currentData().toInt() == kThisPage;
    const QString key = thisPage ? QStringLiteral("book") : m_settings.wordListSort;
    m_listSort->setEnabled(!thisPage);
    showListSort();   // the other Practice (the full window's or the panel's) may have changed it
    m_listSort->setToolTip(thisPage ? tr("This Page lists its words in the order they are on the page.")
                                    : tr("The order of the words (also: click a column's heading)"));
    // The heading's arrow on the column the order goes by (none for the orders no column shows).
    static const QHash<QString, QPair<int, Qt::SortOrder>> columns{
        {QStringLiteral("az"), {0, Qt::AscendingOrder}},          {QStringLiteral("za"), {0, Qt::DescendingOrder}},
        {QStringLiteral("meaning"), {1, Qt::AscendingOrder}},     {QStringLiteral("meaning-za"), {1, Qt::DescendingOrder}},
        {QStringLiteral("book"), {3, Qt::AscendingOrder}},        {QStringLiteral("book-reverse"), {3, Qt::DescendingOrder}},
        {QStringLiteral("recent"), {4, Qt::DescendingOrder}},     {QStringLiteral("recent-oldest"), {4, Qt::AscendingOrder}},
        {QStringLiteral("lookups"), {5, Qt::DescendingOrder}},    {QStringLiteral("lookups-least"), {5, Qt::AscendingOrder}}};
    const auto col = columns.value(key, {-1, Qt::AscendingOrder});
    m_list->header()->setSortIndicator(col.first, col.second);
    if (key == QLatin1String("recent")) return;   // as the word log gives them
    auto folded = [](const QString& s) { return core::practice::foldAccents(s.toLower()); };
    auto alpha = [&](const QString& a, const QString& b) { return QString::localeAwareCompare(folded(a), folded(b)); };
    auto& v = m_listEntries;
    using W = core::WordEntry;
    // Each order's "comes first" rule; the second of a pair (a heading clicked again) is the same rule the other way.
    std::function<bool(const W&, const W&)> before;
    const QString base = key.section(QLatin1Char('-'), 0, 0);
    if (key == QLatin1String("newest")) before = [](const W& a, const W& b) { return a.added > b.added; };
    else if (key == QLatin1String("oldest")) before = [](const W& a, const W& b) { return a.added < b.added; };
    else if (key == QLatin1String("az") || key == QLatin1String("za")) before = [&](const W& a, const W& b) { return alpha(a.headword(), b.headword()) < 0; };
    else if (base == QLatin1String("meaning")) before = [&](const W& a, const W& b) { return alpha(a.translation, b.translation) < 0; };
    else if (base == QLatin1String("book"))
        before = [&](const W& a, const W& b) {
            if (a.bookTitle != b.bookTitle) return alpha(a.bookTitle, b.bookTitle) < 0;
            if (a.spine != b.spine) return a.spine < b.spine;
            return a.start < b.start;
        };
    else if (base == QLatin1String("lookups")) before = [](const W& a, const W& b) { return a.lookups > b.lookups; };
    else if (base == QLatin1String("recent")) before = [](const W& a, const W& b) { return a.lastSeen > b.lastSeen; };
    else if (key == QLatin1String("starred")) before = [](const W& a, const W& b) { return a.starred && !b.starred; };
    if (!before) return;
    const bool reversed = key == QLatin1String("za") || key.contains(QLatin1Char('-'));
    if (reversed) std::stable_sort(v.begin(), v.end(), [&](const W& a, const W& b) { return before(b, a); });
    else std::stable_sort(v.begin(), v.end(), before);
}

void PracticeView::buildListRows(int first, int count)
{
    // From the first word: the list made anew; further on: rows added after the ones there.
    const QSignalBlocker b(m_list);
    m_list->setUpdatesEnabled(false);
    if (first == 0) m_list->clear();
    const int end = qMin(int(m_listEntries.size()), first + count);
    for (int i = first; i < end; ++i) {
        const core::WordEntry& w = m_listEntries[i];
        // Looked Up: the day it was last looked up (the owner's request, 2026-12-16: "keep track of the date I looked up
        // words so I can add it as another sorting method"); the time too when the mouse rests on it. Times: how often.
        const QDateTime seen = w.lastSeen.toLocalTime();
        auto* it = new QTreeWidgetItem(m_list, {wordLabel(w), w.translation, w.bookTitle, w.pageLabel,
                                                seen.isValid() ? QLocale().toString(seen.date(), QLocale::ShortFormat) : QString(),
                                                QLocale().toString(w.lookups)});
        if (seen.isValid()) it->setToolTip(4, tr("Last looked up on %1").arg(QLocale().toString(seen, QLocale::LongFormat)));
        it->setData(0, Qt::UserRole, w.id);
        it->setToolTip(0, w.text == w.headword() ? w.sentence : tr("As read: %1\n%2").arg(w.text, w.sentence));
        // Its other meanings: the button in the cell (ChipDelegate), and all of them when the mouse rests on it. No
        // meaning yet: the cell offers to find one.
        const bool none = w.translation.trimmed().isEmpty();
        it->setData(1, kNoMeaningRole, none);
        it->setData(1, kChipRole, none ? 0 : int(w.alternatives.size()));
        // The other places it was looked up in (in any book): the same button in the Page cell.
        // (Not in the Book cell: its places list every book too; the owner's request, 2026-12-10: "book dropdown doesnt
        // need to be there".)
        it->setData(3, kChipRole, w.otherPlaces);
        if (w.otherPlaces > 0)
            it->setToolTip(3, tr("Looked up in %1. Click +%2 to go to another.")
                                  .arg(::count(w.placeCount, tr("place"), tr("places")))
                                  .arg(w.otherPlaces));
        it->setToolTip(1, none                     ? tr("No meaning yet: click to type one or choose one from the dictionaries and engines.")
                          : w.alternatives.isEmpty() ? tr("Double-click to change the meaning.")
                                                     : tr("Also: %1\nClick +%2 to choose another meaning; double-click to change it.")
                                                           .arg(w.alternatives.join(QStringLiteral(" · ")))
                                                           .arg(w.alternatives.size()));
        if (m_keepSelected.contains(w.id)) it->setSelected(true);
        if (w.id == m_keepCurrent) m_list->setCurrentItem(it, 0, QItemSelectionModel::NoUpdate);
    }
    m_list->setUpdatesEnabled(true);
    m_keepSelected.clear();
    m_keepCurrent = 0;
}

void PracticeView::showListRows()
{
    // The list shown (again): from the top after another search, book or order; else as far as it was made and
    // scrolled (a word starred or changed stays where one was looking).
    if (!m_listDirty) return;
    if (m_dictCard) m_dictCard->hide();   // its row may be elsewhere now
    const int rows = m_listFromTop ? 0 : m_list->topLevelItemCount();
    const int scrolled = m_listFromTop ? 0 : m_list->verticalScrollBar()->value();
    buildListRows(0, qMax(int(kListChunk), rows));
    m_list->verticalScrollBar()->setValue(scrolled);
    m_listDirty = false;
    m_listFromTop = false;
}

int PracticeView::listRowsMade() const { return m_list->topLevelItemCount(); }

void PracticeView::loadMoreListRows()
{
    const int made = m_list->topLevelItemCount();
    if (m_listDirty || made >= int(m_listEntries.size())) return;
    buildListRows(made, kListChunk);
}

void PracticeView::scrollListToEnd()
{
    QScrollBar* bar = m_list->verticalScrollBar();
    const int made = m_list->topLevelItemCount();
    bar->setValue(bar->maximum());
    if (m_list->topLevelItemCount() == made) loadMoreListRows();   // also when the rows made so far all fit (nothing to scroll)
}

bool PracticeView::exportTo(const QString& path, QString* error)
{
    const int choice = m_listBook->currentData().toInt();
    return m_log->exportTsv(path, choice == kThisPage ? m_openBook : choice, error);
}

void PracticeView::fillBookChoices(QComboBox* box, bool thisPage)
{
    const int keep = box->currentData().isValid() ? box->currentData().toInt() : 0;
    box->clear();
    if (thisPage && m_openBook) box->addItem(tr("This Page"), kThisPage);
    box->addItem(tr("All Books"), 0);
    bool listed = false;
    // A long title is shortened in the list (the whole title is its tooltip), so the box beside the book shows it.
    auto addBook = [box](const QString& title, int id) {
        const QString shown = title.size() > 40 ? title.left(38).trimmed() + QStringLiteral("…") : title;
        box->addItem(shown, id);
        box->setItemData(box->count() - 1, title, Qt::ToolTipRole);
    };
    for (const auto& [id, title] : m_log->booksWithWords()) {
        addBook(title, id);
        if (id == m_openBook) listed = true;
    }
    // The book being read, even before it has words.
    if (m_openBook && !listed) addBook(m_openTitle.isEmpty() ? tr("This Book") : m_openTitle, m_openBook);
    // The decks, and (Words From) the words chosen for practice (the owner's request, 2026-12-10).
    const QList<core::Deck> decks = m_log->decks();
    const bool chosen = box != m_listBook && !m_chosenWords.isEmpty();
    if (!decks.isEmpty() || chosen) box->insertSeparator(box->count());
    if (chosen) {
        // "Words Highlighted": the owner's word for the rows selected in the Word List (2026-12-10: "it should say 'words
        // highlighted' instead of 'words chosen'").
        box->addItem(tr("Words Highlighted (%1)").arg(m_chosenWords.size()), kChosenWords);
        box->setItemData(box->count() - 1, tr("The words highlighted in the Word List (Practice Selected Words)"), Qt::ToolTipRole);
    }
    for (const core::Deck& d : decks) addBook(tr("Deck: %1 (%2)").arg(d.name).arg(d.words), kDeckBase - d.id);
    int want = keep;
    if (box->property("chooseOpen").toBool()) {
        want = m_openBook;
        box->setProperty("chooseOpen", false);
    }
    const int at = box->findData(want);
    box->setCurrentIndex(at < 0 ? qMax(0, box->findData(0)) : at);
}

void PracticeView::setCompact(bool on)
{
    m_compact = on;
    placeListButtons();
    m_back->setVisible(!on);
    m_heading->setVisible(!on);
    m_beside->setVisible(!on && m_canShowBeside);
    m_tabs->setText(0, on ? tr("Flashcards") : tr("Practice"));
    m_tabs->setStretched(on);   // beside the book: across the panel; the whole window: beside the heading
    m_tabs->setFitting(on);
    m_translateTool->setCompact(on);
    m_speakTool->setCompact(on);
    // Beside the book the column fills the panel; in the whole window it is centred.
    m_startCol->setMinimumWidth(on ? 0 : 320);
    m_startOuter->setStretch(0, on ? 0 : 1);
    m_startOuter->setStretch(2, on ? 0 : 1);
    m_startOuter->setContentsMargins(on ? 4 : 11, on ? 0 : 11, on ? 4 : 11, 11);
    QFont tf = m_startTitle->font();
    tf.setPixelSize(on ? 18 : 24);
    m_startTitle->setFont(tf);
    m_startTitle->setText(on ? tr("Practice While You Read") : tr("Practice Your Words"));
    // Beside the book the panel is narrow: Start Practice under the title, not beside it.
    m_startHead->setDirection(on ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    for (QGridLayout* g : std::as_const(m_startGrids)) g->setColumnMinimumWidth(0, on ? 0 : 124);
    if (QLayout* l = m_startCol->layout()) l->setContentsMargins(on ? 12 : 16, 24, on ? 12 : 16, 24);
    m_cardFrame->setMinimumWidth(on ? 0 : 360);
    placeCardButtons(on);
    applyListColumns();
}

int PracticeView::narrowest() const
{
    const auto* start = static_cast<const QScrollArea*>(m_pages->widget(StartPage));
    return start->widget()->minimumSizeHint().width() + start->verticalScrollBar()->sizeHint().width();
}

void PracticeView::placeCardButtons(bool compact)
{
    auto* nav = static_cast<QGridLayout*>(m_rateRow->layout());
    for (QWidget* w : {static_cast<QWidget*>(m_previousCard), static_cast<QWidget*>(m_show), static_cast<QWidget*>(m_nextCard)})
        nav->removeWidget(w);
    for (int c = 0; c < nav->columnCount(); ++c) nav->setColumnStretch(c, 0);
    if (compact) {
        nav->addWidget(m_show, 0, 1, 1, 2, Qt::AlignHCenter);
        nav->addWidget(m_previousCard, 1, 1);
        nav->addWidget(m_nextCard, 1, 2);
        nav->setColumnStretch(0, 1);
        nav->setColumnStretch(3, 1);
    } else {
        nav->addWidget(m_previousCard, 0, 1);
        nav->addWidget(m_show, 0, 2);
        nav->addWidget(m_nextCard, 0, 3);
        nav->setColumnStretch(0, 1);
        nav->setColumnStretch(4, 1);
    }
}

void PracticeView::sizeCardButtons()
{
    // One width, the widest one's (the theme's font decides it).
    int widest = 0;
    for (QPushButton* b : {m_previousCard, m_show, m_nextCard}) {
        b->setMinimumWidth(0);
        b->ensurePolished();
        widest = qMax(widest, b->sizeHint().width());
    }
    for (QPushButton* b : {m_previousCard, m_show, m_nextCard}) b->setMinimumWidth(widest);
}

void PracticeView::setWide(bool on)
{
    m_wide = on;
    applyListColumns();
}

bool PracticeView::listIsWide() const { return !m_compact || m_wide; }

void PracticeView::applyListColumns()
{
    // Every column, beside the book too (the owner's request, 2026-11-26: the book, lookups and next review showed
    // only with the panel maximized); Export when there is room: the full window, or the panel maximized.
    m_exportButton->setVisible(listIsWide());
    fitListColumns();
}

void PracticeView::fitListColumns()
{
    // The widths dragged before for this room (beside the book, or with room); else fitted to the room.
    m_fittingColumns = true;
    const bool wide = listIsWide();
    const QStringList kept = (wide ? m_settings.wordListColumnsWide : m_settings.wordListColumns).split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (kept.size() == m_list->columnCount()) {
        for (int c = 0; c + 1 < m_list->columnCount(); ++c) m_list->setColumnWidth(c, qMax(36, kept[c].toInt()));
    } else {
        // Decided by the room, not by where the panel is: each column as wide as its longest entry (word, meaning and
        // book within a limit), and the room left shared by those three in proportion. The meaning taking it all
        // left a wide gap between the meanings and the book on a big screen, maximized (the owner's report,
        // 2026-11-26) and beside the book made wide by dragging its edge (2026-11-27).
        const int room = m_list->viewport()->width() > 50 ? m_list->viewport()->width() : (wide ? 900 : 440);
        const QList<int> w = wideColumnWidths(room);
        int total = 0;
        for (int v : w) total += v;
        if (wide || total <= room) {
            for (int c = 0; c + 1 < m_list->columnCount(); ++c) m_list->setColumnWidth(c, w[c]);
        } else {
            // Too narrow for that beside the book: word, (meaning), book, page and looked up at small fixed widths, so
            // all five fit a narrow panel (narrower still, the list scrolls sideways).
            QList<int> n{96, 0, 88, 40, 72, 48};
            // Room for the other places' button, when a word has one (a page number beside it).
            const QFontMetrics fm(m_list->font());
            int places = 0;
            for (const core::WordEntry& e : std::as_const(m_listEntries)) places = qMax(places, e.otherPlaces);
            if (places > 0) n[3] += meaningsChipWidth(fm, places);
            int others = 0;
            for (int c = 0; c < m_list->columnCount(); ++c)
                if (c != 1) {
                    m_list->setColumnWidth(c, n[c]);
                    others += n[c];
                }
            m_list->setColumnWidth(1, qMax(80, room - others));
        }
    }
    m_fittingColumns = false;
}

QList<int> PracticeView::wideColumnWidths(int room) const
{
    // The widths the words listed need, worked out once per list and font (the panel's edge dragged refits at every
    // step; measured before the list had its font, the columns came out too narrow).
    const QString font = m_list->font().key() + QLatin1Char('|') + m_list->header()->font().key();
    if (m_naturalWidths.size() != m_list->columnCount() || m_naturalFont != font) {
        m_naturalWidths = naturalColumnWidths();
        m_naturalFont = font;
    }
    QList<int> want = m_naturalWidths;
    // The last column stretches, but never below the header's default size: counted at that, or the columns end
    // past the right edge.
    want.last() = qMax(want.last(), m_list->header()->defaultSectionSize());
    int total = 0;
    for (int v : want) total += v;
    if (total < room) {
        const int spare = room - total, text = want[0] + want[1] + want[2];
        for (int c = 0; c < 3; ++c) want[c] += spare * want[c] / qMax(1, text);
    } else {
        // Too little room: the meaning gives way first, then the word, then the book (then the list scrolls).
        int over = total - room;
        for (int c : {1, 0, 2}) {
            const int give = qMin(over, qMax(0, want[c] - 100));
            want[c] -= give;
            over -= give;
        }
    }
    return want;
}

QList<int> PracticeView::naturalColumnWidths() const
{
    const QFontMetrics fm(m_list->font());
    const QFontMetrics hm(m_list->header()->font());
    const int pad = 28;   // the cell's margins and a little air
    QList<int> want;
    for (int c = 0; c < m_list->columnCount(); ++c) want << hm.horizontalAdvance(m_list->headerItem()->text(c)) + pad;
    auto widen = [&](int c, const QString& text) { want[c] = qMax(want[c], fm.horizontalAdvance(text) + pad); };
    for (const core::WordEntry& e : m_listEntries) {
        widen(0, wordLabel(e));
        widen(1, e.translation.trimmed().isEmpty() ? findMeaningText() : e.translation);
        // The other meanings' button after it.
        if (!e.alternatives.isEmpty() && !e.translation.trimmed().isEmpty()) want[1] = qMax(want[1], fm.horizontalAdvance(e.translation) + pad + meaningsChipWidth(fm, int(e.alternatives.size())));
        widen(2, e.bookTitle);
        widen(3, e.pageLabel);
        // The other places' button after the page.
        if (e.otherPlaces > 0) want[3] = qMax(want[3], fm.horizontalAdvance(e.pageLabel) + pad + meaningsChipWidth(fm, e.otherPlaces));
    }
    widen(4, QLocale().toString(QDate(2026, 12, 28), QLocale::ShortFormat));
    widen(5, QStringLiteral("9999"));
    const QList<int> most{260, 420, 260};   // word, meaning, book: longer ones end in "…"
    for (int c = 0; c < 3; ++c) want[c] = qMin(want[c], most[c]);
    return want;
}

bool PracticeView::listColumnsKept() const
{
    return !(listIsWide() ? m_settings.wordListColumnsWide : m_settings.wordListColumns).isEmpty();
}

void PracticeView::resetListColumns()
{
    QString& kept = listIsWide() ? m_settings.wordListColumnsWide : m_settings.wordListColumns;
    if (kept.isEmpty()) return;
    kept.clear();
    fitListColumns();
    emit settingsChanged();
}

void PracticeView::setOpenBook(int bookId, const QString& title)
{
    if (bookId == m_openBook && title == m_openTitle) return;
    m_openBook = bookId;
    m_openTitle = title;
    m_book->setProperty("chooseOpen", true);
    m_listBook->setProperty("chooseOpen", true);
}

void PracticeView::setPageRange(int spine, int start, int end)
{
    m_pageSpine = spine;
    m_pageStart = start;
    m_pageEnd = end;
}

void PracticeView::refresh()
{
    slow::Mark mark("PracticeView::refresh");
    if (m_dictCard) m_dictCard->hide();
    if (page() == StartPage) showStart();
    else if (page() == ListPage) {
        if (m_listBook->property("chooseOpen").toBool()) showList();
        else fillList();
    }
}

void PracticeView::setListBook(int choice)
{
    const int at = m_listBook->findData(choice);
    if (at >= 0) m_listBook->setCurrentIndex(at);
}

int PracticeView::listBook() const { return m_listBook->currentData().toInt(); }

QStringList PracticeView::listWords() const
{
    QStringList out;
    for (const core::WordEntry& w : m_listEntries) out << wordLabel(w);
    return out;
}

bool PracticeView::eventFilter(QObject* o, QEvent* e)
{
    // The card's room changed (the window, the panel beside the book, a scroll bar come or gone): its text fitted again,
    // once the resizing is done.
    if (m_cardScroll && o == m_cardScroll->viewport() && e->type() == QEvent::Resize && !m_fitting && !m_fitQueued) {
        m_fitQueued = true;
        QTimer::singleShot(0, this, [this] {
            m_fitQueued = false;
            fitCardText();
        });
    }
    // The Dictionary card over the Word List closes on a click anywhere else, or Esc, as the reader's does (the owner's
    // report, 2026-12-07: it wouldn't go away).
    if (m_dictCard && m_dictCard->isVisible()) {
        if (e->type() == QEvent::MouseButtonPress) {
            // Where the click is, not which widget has it: a click on the card it doesn't take goes on to its parent.
            auto* w = qobject_cast<QWidget*>(o);
            const QPoint at = m_dictCard->mapFromGlobal(static_cast<QMouseEvent*>(e)->globalPosition().toPoint());
            if (w && w->window() == window() && !m_dictCard->rect().contains(at)) m_dictCard->hide();
        } else if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
            auto* w = qobject_cast<QWidget*>(o);
            if (w && w->window() == window()) {
                m_dictCard->hide();
                return true;
            }
        }
    }
    // A click on the card's own space, or on the page around it: turned over, or back; left of the card the card before,
    // right of it the next one (cardClicked).
    if ((o == m_cardFrame || o == m_cardPage) && e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton &&
        page() == CardPage && m_card.id && !m_answer->isVisible()) {
        cardClicked(static_cast<QMouseEvent*>(e)->globalPosition().toPoint());
        return true;
    }
    // A click on one of the card's texts does the same; a drag over it still selects some of it (a selectable text
    // keeps the click, so the card never saw it: the owner's report, 2026-12-08, "after the card is flipped, I should
    // be able to click on the background again and it flips the card back").
    if (auto* label = qobject_cast<QLabel*>(o); label && m_cardLabels.contains(label)) {
        auto* m = static_cast<QMouseEvent*>(e);
        if (e->type() == QEvent::MouseButtonPress && m->button() == Qt::LeftButton) {
            m_cardPress = m->globalPosition().toPoint();
        } else if (e->type() == QEvent::MouseButtonDblClick) {
            m_cardPress = QPoint(-100000, -100000);   // a double-click selects a word: its release turns nothing
        } else if (e->type() == QEvent::MouseButtonRelease && m->button() == Qt::LeftButton) {
            const bool click = (m->globalPosition().toPoint() - m_cardPress).manhattanLength() < QApplication::startDragDistance();
            if (click && !label->hasSelectedText()) cardClicked(m->globalPosition().toPoint());
        }
        return QWidget::eventFilter(o, e);
    }
    if (m_list && o == m_list->viewport()) {
        // The "+N ▾" button in a Meaning, Book or Page cell: the other meanings, books or places drop down under it (not a
        // selection, not an edit).
        if ((e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonDblClick) &&
            static_cast<QMouseEvent*>(e)->button() == Qt::LeftButton) {
            const QPoint at = static_cast<QMouseEvent*>(e)->position().toPoint();
            int column = -1;
            if (QTreeWidgetItem* it = chipAt(at, &column)) {
                if (e->type() == QEvent::MouseButtonPress) {
                    const int row = m_list->indexOfTopLevelItem(it);
                    m_meaningsShownRow = row;
                    m_chipShownColumn = column;
                    std::unique_ptr<QMenu> menu(column == 1 ? meaningsMenu(it, this) : placesMenu(it, this, true));
                    const QRect button = chipRect(row, column);
                    if (m_interactive) menu->exec(m_list->viewport()->mapToGlobal(QPoint(button.left(), button.bottom() + 2)));
                }
                return true;
            }
            // An empty Meaning cell's Find a Meaning…: Change Meaning (the row selected, as a click would).
            if (QTreeWidgetItem* it = findMeaningAt(at)) {
                if (e->type() == QEvent::MouseButtonPress) {
                    m_list->clearSelection();
                    m_list->setCurrentItem(it);
                    openMeaningDialog(it);
                }
                return true;
            }
        }
        if (e->type() == QEvent::Resize) {
            // Another width: the meaning fills it again, unless widths were dragged. (The wheel scrolls the list.)
            if (!listColumnsKept()) fitListColumns();
        }
    }
    if (o == m_answer && e->type() == QEvent::KeyPress) {
        const int k = static_cast<QKeyEvent*>(e)->key();
        if (k == Qt::Key_Return || k == Qt::Key_Enter) {
            if (!m_revealed) checkTyped();
            else nextCard();
            return true;
        }
        if (k == Qt::Key_Escape) {
            endSession();
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

void PracticeView::keyPressEvent(QKeyEvent* e)
{
    if (page() == CardPage) {
        const int k = e->key();
        if (k == Qt::Key_Escape) {
            endSession();
            return;
        }
        if (!m_revealed && (k == Qt::Key_Space || k == Qt::Key_Return || k == Qt::Key_Enter) && !m_answer->isVisible()) {
            revealAnswer();
            return;
        }
        // The next card before the answer too, as its button beside Show Answer.
        if (!m_revealed && k == Qt::Key_Right && !m_answer->hasFocus()) {
            nextCard();
            return;
        }
        if (m_revealed && (k == Qt::Key_Space || k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Right)) {
            nextCard();
            return;
        }
        if (k == Qt::Key_Left && !m_answer->hasFocus()) {
            previousCard();
            return;
        }
    }
    QWidget::keyPressEvent(e);
}
