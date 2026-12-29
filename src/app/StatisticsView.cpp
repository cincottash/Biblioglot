#include "StatisticsView.h"

#include "Icons.h"

#include "core/services/DashboardOpen.h"
#include "core/services/Library.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QStyleOptionComboBox>
#include <QHBoxLayout>

#include <QKeyEvent>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using core::stats::Card;
using core::stats::Kind;

namespace {

QToolButton* iconButton(const QString& tip, const char* testId)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("Icon"));
    b->setFixedSize(40, 40);
    b->setIconSize(QSize(20, 20));
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    b->setProperty("testId", testId);
    return b;
}

// The icon of a chart's button, in the colors of its words: as it is, and chosen.
QIcon chartIcon(const QString& name, const QColor& usual, const QColor& chosen, double ratio)
{
    QIcon icon;
    for (const bool on : {false, true}) {
        QPixmap pm(QSize(18, 18) * ratio);
        pm.setDevicePixelRatio(ratio);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(18 / 24.0, 18 / 24.0);
        p.setPen(QPen(on ? chosen : usual, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(core::stats::iconPath(name));
        p.end();
        icon.addPixmap(pm, QIcon::Normal, on ? QIcon::On : QIcon::Off);
    }
    return icon;
}

// The room of the page's scroll bar stays kept, with nothing drawn in it when there is nothing to scroll: a page that is
// shorter when it is narrower (its pictures keep their proportions) would have the bar come and go without end.
void keepBarRoom(QScrollArea* area)
{
    area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    QScrollBar* bar = area->verticalScrollBar();
    auto show = [bar](int least, int most) {
        const QString sheet = most > least ? QString() : QStringLiteral("QScrollBar::handle { background: transparent; }");
        if (bar->styleSheet() != sheet) bar->setStyleSheet(sheet);
    };
    QObject::connect(bar, &QScrollBar::rangeChanged, bar, show);
    show(bar->minimum(), bar->maximum());
}

// The book chosen, as wide as its name needs (not as the longest book's), its list wider.
class BookPicker : public QComboBox {
public:
    BookPicker() { connect(this, &QComboBox::currentIndexChanged, this, [this] { updateGeometry(); }); }
    QSize sizeHint() const override
    {
        ensurePolished();
        // What the style takes beside the words, asked of the style.
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.rect = QRect(0, 0, 300, 40);
        const int beside = 300 - style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this).width();
        return {qBound(110, fontMetrics().horizontalAdvance(currentText()) + beside + 12, 260), 40};
    }
    QSize minimumSizeHint() const override { return {90, 40}; }
    void showPopup() override
    {
        view()->setMinimumWidth(qMax(width(), qMin(420, view()->sizeHintForColumn(0) + 40)));
        QComboBox::showPopup();
    }
};

}  // namespace

// ---------------------------------------------------------------- StatTile

StatTile::StatTile(QWidget* parent) : QWidget(parent)
{
    setProperty("testId", "statTile");
    setCursor(Qt::PointingHandCursor);
    m_chart = new StatChart(this);
    m_menu = new QToolButton(this);
    m_menu->setFixedSize(36, 36);
    m_menu->setIconSize(QSize(20, 20));
    m_menu->setToolTip(tr("Card Options"));
    m_menu->setCursor(Qt::PointingHandCursor);
    m_menu->setFocusPolicy(Qt::NoFocus);
    m_menu->setProperty("testId", "statTileMenu");
    m_menu->hide();
    connect(m_menu, &QToolButton::clicked, this, [this] { emit menuRequested(m_menu->mapToGlobal(QPoint(0, m_menu->height()))); });
    setContextMenuPolicy(Qt::CustomContextMenu);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) { emit menuRequested(mapToGlobal(p)); });
}

void StatTile::setTheme(const Theme& t)
{
    m_theme = t;
    m_chart->setTheme(t);
    colorMenu();
}

void StatTile::setCard(const Card& card, const QString& style)
{
    m_chart->setCard(card, style);
    m_chart->setAccessibleName(card.title);
    m_chart->setAccessibleDescription(card.value + QLatin1Char(' ') + card.detail);
    colorMenu();
}

// The menu's button is of the card's color, a little stronger than it (it may lie on a word in the corner).
void StatTile::colorMenu()
{
    const core::stats::TileColors c = core::stats::tileColors(core::stats::topicOf(m_chart->card()), StatChart::lookOf(m_theme));
    m_menu->setIcon(icons::icon("more", c.text));
    m_menu->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 0; border-radius: 18px; } QToolButton:hover { background: %2; }")
                              .arg(core::stats::mix(c.ground, c.text, 0.12).name(), core::stats::mix(c.ground, c.text, 0.24).name()));
}

void StatTile::enterEvent(QEnterEvent* e)
{
    QWidget::enterEvent(e);
    m_chart->setHovered(true);
    m_menu->show();
    m_menu->raise();
}

void StatTile::leaveEvent(QEvent* e)
{
    QWidget::leaveEvent(e);
    m_chart->setHovered(false);
    m_menu->hide();
}

void StatTile::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    m_chart->setGeometry(rect());
    m_menu->move(width() - m_menu->width() - 14, 14);
}

// ---------------------------------------------------------------- CardGrid

CardGrid::CardGrid(QWidget* parent) : QWidget(parent)
{
    QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    setProperty("testId", "statsGrid");
    m_step.setInterval(16);   // the drag's moves, at most 60 a second
    connect(&m_step, &QTimer::timeout, this, &CardGrid::dragStep);
}

void CardGrid::setTheme(const Theme& t)
{
    m_theme = t;
    update();
}

void CardGrid::watch(QWidget* w)
{
    // The card and everything in it but its menu button: a press anywhere on it may start a drag or open it.
    if (w->property("cardGridWatched").toBool()) return;
    w->setProperty("cardGridWatched", true);
    w->installEventFilter(this);
    for (QWidget* c : w->findChildren<QWidget*>())
        if (!qobject_cast<QToolButton*>(c)) c->installEventFilter(this);
}

void CardGrid::setTiles(const QList<StatTile*>& tiles, const QList<bool>& wide, bool animate)
{
    for (StatTile* t : std::as_const(m_tiles))
        if (!tiles.contains(t)) t->hide();
    QList<StatTile*> appearing;
    for (StatTile* t : tiles) {
        if (t->parentWidget() != this) t->setParent(this);
        watch(t);
        if (!m_tiles.contains(t) || t->isHidden()) appearing << t;
    }
    m_tiles = tiles;
    m_wide = wide;
    // A card shown again appears in its place (it doesn't slide in from where it was).
    for (StatTile* t : appearing) t->hide();
    relayout(animate);
    for (StatTile* t : appearing)
        if (t != m_drag) t->show();
}

QStringList CardGrid::order() const
{
    QStringList ids;
    for (StatTile* t : m_tiles) ids << t->id();
    return ids;
}

QRect CardGrid::slotOf(StatTile* t) const { return m_rects.value(int(m_tiles.indexOf(t))); }

core::stats::Places CardGrid::places(int w) const
{
    QList<core::stats::Placed> cards;
    for (int i = 0; i < m_tiles.size(); ++i) cards << core::stats::Placed{&m_tiles[i]->chart()->card(), m_tiles[i]->chart()->style(), m_wide.value(i)};
    return core::stats::arrange(cards, qMax(1, w), false);
}

int CardGrid::heightForWidth(int w) const
{
    if (const auto it = m_heights.constFind(w); it != m_heights.cend()) return *it;
    if (m_heights.size() > 40) m_heights.clear();
    return m_heights[w] = int(std::ceil(places(w).height));
}

void CardGrid::relayout(bool animate)
{
    const core::stats::Places at = places(width());
    m_columns = at.columns;
    m_rects.clear();
    for (const QRectF& r : at.rects) m_rects << r.toRect();
    if (m_heights.value(width(), -1) != int(std::ceil(at.height))) {   // other cards, or shown another way
        m_heights.clear();
        m_heights.insert(width(), int(std::ceil(at.height)));
        updateGeometry();
    }
    for (int i = 0; i < m_tiles.size(); ++i) {
        StatTile* t = m_tiles[i];
        if (t == m_drag) continue;
        if (QPropertyAnimation* running = m_anims.value(t)) running->stop();
        const QRect r = m_rects[i];
        if (!animate || t->isHidden() || !isVisible() || t->geometry() == r) {
            t->setGeometry(r);
            continue;
        }
        auto* a = new QPropertyAnimation(t, "geometry", this);
        a->setDuration(kSlideMs);
        a->setEasingCurve(QEasingCurve::OutCubic);
        a->setEndValue(r);
        m_anims[t] = a;
        a->start(QAbstractAnimation::DeleteWhenStopped);
    }
    update();
}

void CardGrid::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    relayout(false);
}

void CardGrid::paintEvent(QPaintEvent*)
{
    // The spot the dragged card will land on: an outline, faintly filled.
    StatTile* t = m_drag ? m_drag : nullptr;
    if (!t && m_ghost == nullptr) {
        for (StatTile* x : std::as_const(m_tiles))
            if (x->isHidden() && x->property("cardGridLanding").toBool()) t = x;
    }
    if (!t) return;
    const QRect r = slotOf(t);
    if (r.isNull()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor fill = m_theme.accent;
    fill.setAlphaF(0.08);
    p.setBrush(fill);
    p.setPen(QPen(m_theme.accent, 2, Qt::DashLine));
    p.drawRoundedRect(QRectF(r).adjusted(1, 1, -1, -1), core::stats::tileRadius(false), core::stats::tileRadius(false));
}

QScrollArea* CardGrid::scrollArea() const
{
    for (QWidget* w = parentWidget(); w; w = w->parentWidget())
        if (auto* s = qobject_cast<QScrollArea*>(w)) return s;
    return nullptr;
}

bool CardGrid::eventFilter(QObject* o, QEvent* e)
{
    auto tileOf = [this](QObject* x) -> StatTile* {
        for (; x; x = x->parent())
            if (auto* t = qobject_cast<StatTile*>(x)) return m_tiles.contains(t) ? t : nullptr;
        return nullptr;
    };
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* me = static_cast<QMouseEvent*>(e);
        StatTile* t = tileOf(o);
        if (me->button() != Qt::LeftButton || !t || m_drag) break;
        m_press = t;
        m_pressGlobal = me->globalPosition().toPoint();
        m_pressOffset = t->mapFromGlobal(m_pressGlobal);
        return true;
    }
    case QEvent::MouseMove: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (m_drag) {
            // The grid has the pointer while dragging; a move sent to the card itself (tests send them so) counts too.
            m_pointer = me->globalPosition().toPoint();
            if (m_ghost) m_ghost->move(mapFromGlobal(m_pointer) - m_pressOffset);
            return true;
        }
        if (!m_press) break;   // a hover: the chart says what is under the pointer
        if (!(me->buttons() & Qt::LeftButton)) {
            m_press = nullptr;
            break;
        }
        m_pointer = me->globalPosition().toPoint();
        if (!m_locked && (m_pointer - m_pressGlobal).manhattanLength() >= QApplication::startDragDistance()) startDrag();
        return true;
    }
    case QEvent::MouseButtonRelease: {
        auto* me = static_cast<QMouseEvent*>(e);
        if (m_drag && me->button() == Qt::LeftButton) {
            m_pointer = me->globalPosition().toPoint();
            dragStep();
            finishDrag();
            return true;
        }
        if (!m_press || m_drag || me->button() != Qt::LeftButton) break;
        StatTile* t = m_press;
        m_press = nullptr;
        if (t->rect().contains(t->mapFromGlobal(me->globalPosition().toPoint()))) emit tileClicked(t);
        return true;
    }
    default:
        break;
    }
    return QWidget::eventFilter(o, e);
}

void CardGrid::startDrag()
{
    m_drag = m_press;
    m_orderBefore = order();
    // The see-through copy that follows the pointer.
    const QPixmap shot = m_drag->grab();
    QPixmap faded(shot.size());
    faded.setDevicePixelRatio(shot.devicePixelRatio());
    faded.fill(Qt::transparent);
    {
        QPainter p(&faded);
        p.setOpacity(0.85);
        p.drawPixmap(0, 0, shot);
    }
    m_ghost = new QLabel(this);
    m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_ghost->setPixmap(faded);
    m_ghost->resize(m_drag->size());
    m_ghost->move(mapFromGlobal(m_pointer) - m_pressOffset);
    m_ghost->show();
    m_ghost->raise();
    // The grid takes the pointer until the button is let go (the card under it is hidden).
    grabMouse(Qt::ClosedHandCursor);
    m_drag->hide();
    m_under = nullptr;
    m_lastMove = mapFromGlobal(m_pressGlobal);
    m_step.start();
    update();
}

void CardGrid::dragStep()
{
    if (!m_drag) {
        m_step.stop();
        return;
    }
    // Near the top or bottom of the page it scrolls, faster nearer the edge.
    if (QScrollArea* sa = scrollArea()) {
        const QPoint v = sa->viewport()->mapFromGlobal(m_pointer);
        const int edge = 48, h = sa->viewport()->height();
        int dy = 0;
        if (v.y() < edge) dy = -qMax(4, (edge - v.y()) / 2);
        else if (v.y() > h - edge) dy = qMax(4, (v.y() - (h - edge)) / 2);
        QScrollBar* bar = sa->verticalScrollBar();
        if (dy && bar->value() + dy >= bar->minimum() - 4 && bar->value() + dy <= bar->maximum() + 4) bar->setValue(bar->value() + dy);
    }
    const QPoint p = mapFromGlobal(m_pointer);
    if (m_ghost) m_ghost->move(p - m_pressOffset);
    // A move needs the pointer a little away from where the last one happened, and on another card than the one that move
    // brought under it: cards of different sizes would flip back and forth.
    if ((p - m_lastMove).manhattanLength() < 6) return;
    auto at = [&] {
        for (int i = 0; i < m_rects.size(); ++i)
            if (m_rects[i].contains(p)) return i;
        return -1;
    };
    const int to = at(), from = int(m_tiles.indexOf(m_drag));
    if (to >= 0 && m_tiles[to] != m_under) m_under = nullptr;
    if (to < 0 || to == from || from < 0 || m_under) return;
    m_tiles.move(from, to);
    m_wide.move(from, to);
    m_lastMove = p;
    relayout(true);
    const int now = at();
    m_under = now >= 0 && m_tiles[now] != m_drag ? m_tiles[now] : nullptr;
}

void CardGrid::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_drag) return QWidget::mouseMoveEvent(e);
    m_pointer = e->globalPosition().toPoint();
    if (m_ghost) m_ghost->move(mapFromGlobal(m_pointer) - m_pressOffset);
}

void CardGrid::mouseReleaseEvent(QMouseEvent* e)
{
    if (!m_drag || e->button() != Qt::LeftButton) return QWidget::mouseReleaseEvent(e);
    m_pointer = e->globalPosition().toPoint();
    dragStep();
    finishDrag();
}

void CardGrid::finishDrag()
{
    m_step.stop();
    releaseMouse();
    StatTile* t = m_drag;
    m_drag = nullptr;
    m_press = nullptr;
    QLabel* ghost = m_ghost;
    m_ghost = nullptr;
    // The copy glides onto the spot, then the card takes its place.
    t->setProperty("cardGridLanding", true);
    const QRect target = slotOf(t);
    QPointer<StatTile> card(t);
    auto land = [this, card, ghost] {
        if (card) {
            card->setProperty("cardGridLanding", false);
            card->setGeometry(slotOf(card));
            if (m_tiles.contains(card)) card->show();
        }
        ghost->deleteLater();
        update();
    };
    if (isVisible() && ghost->pos() != target.topLeft()) {
        auto* a = new QPropertyAnimation(ghost, "pos", this);
        a->setDuration(kSlideMs);
        a->setEasingCurve(QEasingCurve::OutCubic);
        a->setEndValue(target.topLeft());
        connect(a, &QPropertyAnimation::finished, this, land);
        a->start(QAbstractAnimation::DeleteWhenStopped);
    } else {
        land();
    }
    update();
    if (order() != m_orderBefore) emit orderChanged(order());
}

// ---------------------------------------------------------------- StatisticsView

StatisticsView::StatisticsView(core::Library* library, Settings& settings, QWidget* parent)
    : QWidget(parent), m_library(library), m_settings(settings)
{
    setObjectName(QStringLiteral("Page"));
    setAttribute(Qt::WA_StyledBackground);
    m_defaults = core::stats::dashboard(nullptr, core::stats::Range(), QDate::currentDate());
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // The bar: back, the title, the days and the book counted, Lock Cards, Customize.
    m_bar = new QWidget;
    m_bar->setObjectName(QStringLiteral("Bar"));   // (MainWindow puts Full Screen into it, and the guide below it)
    m_bar->setAttribute(Qt::WA_StyledBackground);
    m_bar->setMinimumWidth(320);   // it doesn't hold the window open: fitPage() makes it fit
    auto* h = new QHBoxLayout(m_bar);
    h->setContentsMargins(22, 16, 24, 6);
    h->setSpacing(8);
    m_back = iconButton(tr("Back"), "statisticsBack");
    h->addWidget(m_back);
    m_heading = new QLabel(tr("Statistics"));
    m_heading->setObjectName(QStringLiteral("Title"));
    QFont hf = m_heading->font();
    hf.setPixelSize(17);
    m_heading->setFont(hf);
    h->addWidget(m_heading, 1);
    m_ranges = new QWidget;
    m_ranges->setObjectName(QStringLiteral("StatsRanges"));
    m_ranges->setAttribute(Qt::WA_StyledBackground);
    m_ranges->setProperty("testId", "statsRange");
    m_range = new QButtonGroup(this);
    auto* rh = new QHBoxLayout(m_ranges);
    rh->setContentsMargins(4, 4, 4, 4);
    rh->setSpacing(0);
    struct Span {
        int days;
        QString name, tip;
    };
    for (const Span& s : {Span{7, tr("%1 Days").arg(7), tr("Last 7 Days")}, Span{30, tr("%1 Days").arg(30), tr("Last 30 Days")}, Span{90, tr("%1 Days").arg(90), tr("Last 90 Days")},
                          Span{365, tr("Year"), tr("Last Year")}, Span{0, tr("All"), tr("All Time")}}) {
        auto* b = new QPushButton(s.name);
        b->setCheckable(true);
        b->setToolTip(s.tip);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(32);
        b->setFocusPolicy(Qt::TabFocus);
        b->setProperty("testId", QStringLiteral("statsRange:%1").arg(s.days));
        m_range->addButton(b, s.days);
        rh->addWidget(b);
    }
    h->addWidget(m_ranges);
    m_book = new BookPicker;
    m_book->setObjectName(QStringLiteral("StatsBook"));
    m_book->setProperty("testId", "statsBook");
    m_book->setToolTip(tr("Every book, or one"));
    m_book->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_book->setFixedHeight(40);
    h->addWidget(m_book);
    m_lock = iconButton(tr("Lock the Cards"), "statsLock");
    m_lock->setCheckable(true);
    h->addWidget(m_lock);
    m_customize = iconButton(tr("Choose the Cards"), "statsCustomize");
    m_customize->setCheckable(true);
    h->addWidget(m_customize);
    lay->addWidget(m_bar);

    auto* middle = new QHBoxLayout;
    middle->setContentsMargins(0, 0, 0, 0);
    middle->setSpacing(0);
    m_pages = new QStackedWidget;
    middle->addWidget(m_pages, 1);

    // The cards.
    m_scroll = new QScrollArea;
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    auto* page = new QWidget;
    page->setObjectName(QStringLiteral("Page"));
    auto* body = new QVBoxLayout(page);
    m_body = body;
    body->setSpacing(0);
    // The sentence over the cards.
    m_headline = new QLabel;
    m_headline->setTextFormat(Qt::RichText);
    m_headline->setWordWrap(true);
    m_headline->setProperty("testId", "statsHeadline");
    m_headline->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    body->addWidget(m_headline);
    m_empty = new QLabel(tr("Nothing yet. Reading time is counted as you turn pages; words and reviews come from translating, "
                            "highlighting and practicing."));
    m_empty->setObjectName(QStringLiteral("Muted"));
    m_empty->setWordWrap(true);
    m_empty->setProperty("testId", "statisticsEmpty");
    m_empty->setContentsMargins(0, 0, 0, 20);
    body->addWidget(m_empty);
    m_grid = new CardGrid;
    body->addWidget(m_grid);
    body->addStretch(1);
    m_scroll->setWidget(page);
    keepBarRoom(m_scroll);
    m_scroll->viewport()->installEventFilter(this);
    m_pages->addWidget(m_scroll);

    // A card opened: a large chart, buttons for the others, and three figures under it.
    auto* detail = new QWidget;
    detail->setObjectName(QStringLiteral("Page"));
    auto* dv = new QVBoxLayout(detail);
    dv->setContentsMargins(0, 0, 0, 0);
    dv->setSpacing(0);
    auto* top = new QHBoxLayout;
    top->setContentsMargins(22, 8, 24, 4);
    top->setSpacing(6);
    m_detailBack = iconButton(tr("Back to the Cards"), "statsDetailBack");
    top->addWidget(m_detailBack);
    m_detailTitle = new QLabel;
    QFont tf(core::stats::figureFont(true));
    tf.setPixelSize(28);
    tf.setLetterSpacing(QFont::PercentageSpacing, 97);
    m_detailTitle->setFont(tf);
    m_detailTitle->setProperty("testId", "statsDetailTitle");
    top->addWidget(m_detailTitle, 1);
    m_detailPrevious = iconButton(tr("Previous Card"), "statsDetailPrevious");
    m_detailNext = iconButton(tr("Next Card"), "statsDetailNext");
    top->addWidget(m_detailPrevious);
    top->addWidget(m_detailNext);
    dv->addLayout(top);
    m_detailScroll = new QScrollArea;
    m_detailScroll->setWidgetResizable(true);
    m_detailScroll->setFrameShape(QFrame::NoFrame);
    auto* detailBody = new QWidget;
    detailBody->setObjectName(QStringLiteral("Page"));
    auto* db = new QVBoxLayout(detailBody);
    m_detailBody = db;
    db->setSpacing(14);
    m_detailAbout = new QLabel;
    m_detailAbout->setObjectName(QStringLiteral("Muted"));
    m_detailAbout->setWordWrap(true);
    db->addWidget(m_detailAbout);
    m_detailStyles = new QWidget;
    auto* chips = new QHBoxLayout(m_detailStyles);
    chips->setContentsMargins(0, 0, 0, 0);
    chips->setSpacing(6);
    chips->addStretch(1);
    db->addWidget(m_detailStyles);
    m_bigChart = new StatChart;
    m_bigChart->setLarge(true);
    m_bigChart->setProperty("testId", "statsDetailChart");
    db->addWidget(m_bigChart);
    m_facts = new StatFacts;
    m_facts->setProperty("testId", "statsDetailFacts");
    db->addWidget(m_facts);
    db->addStretch(1);
    m_detailScroll->setWidget(detailBody);
    keepBarRoom(m_detailScroll);
    dv->addWidget(m_detailScroll, 1);
    m_detailScroll->viewport()->installEventFilter(this);
    m_detailAbout->installEventFilter(this);
    m_facts->installEventFilter(this);
    m_pages->addWidget(detail);

    // Customize: every card, to show or hide, its style and its width.
    m_panel = new QWidget;
    m_panel->setObjectName(QStringLiteral("StatsPanel"));
    m_panel->setAttribute(Qt::WA_StyledBackground);
    m_panel->setProperty("testId", "statsCustomizePanel");
    m_panel->setFixedWidth(360);
    auto* pv = new QVBoxLayout(m_panel);
    pv->setContentsMargins(0, 0, 0, 0);
    pv->setSpacing(0);
    auto* panelScroll = new QScrollArea;
    panelScroll->setWidgetResizable(true);
    panelScroll->setFrameShape(QFrame::NoFrame);
    panelScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* panelBody = new QWidget;
    panelBody->setObjectName(QStringLiteral("StatsPanel"));
    m_panelList = new QVBoxLayout(panelBody);
    m_panelList->setContentsMargins(0, 0, 0, 16);
    m_panelList->setSpacing(2);
    panelScroll->setWidget(panelBody);
    pv->addWidget(panelScroll);
    m_panel->hide();
    middle->addWidget(m_panel);
    lay->addLayout(middle, 1);
    fillCustomize();

    connect(m_back, &QToolButton::clicked, this, &StatisticsView::backRequested);
    connect(m_range, &QButtonGroup::idClicked, this, &StatisticsView::setRangeDays);
    connect(m_book, &QComboBox::activated, this, [this](int i) { setBook(m_book->itemData(i).toInt()); });
    connect(m_lock, &QToolButton::toggled, this, [this](bool on) {
        if (!m_filling) setLocked(on);
    });
    connect(m_customize, &QToolButton::toggled, m_panel, &QWidget::setVisible);
    connect(m_grid, &CardGrid::tileClicked, this, [this](StatTile* t) { openCard(t->id()); });
    connect(m_grid, &CardGrid::orderChanged, this, [this](const QStringList& shown) {
        // The hidden cards keep their places among the others.
        QStringList all = orderedIds();
        int k = 0;
        for (QString& id : all)
            if (shownOf(id) && k < shown.size()) id = shown[k++];
        m_settings.statsOrder = all;
        emit settingsChanged();
    });
    connect(m_detailBack, &QToolButton::clicked, this, &StatisticsView::closeCard);
    auto step = [this](int by) {
        QStringList ids;
        for (const QString& id : orderedIds())
            if (shownOf(id)) ids << id;
        const int i = int(ids.indexOf(m_opened)) + by;
        if (i >= 0 && i < ids.size()) openCard(ids[i]);
    };
    connect(m_detailPrevious, &QToolButton::clicked, this, [step] { step(-1); });
    connect(m_detailNext, &QToolButton::clicked, this, [step] { step(1); });
    fitPage();
}

// The page is at most 1500 wide, in the middle of a wider window; a narrow window's margins are small, its sentence too.
void StatisticsView::fitPage()
{
    const int w = m_scroll->viewport()->width(), least = w < 760 ? 16 : 32, side = qMax(least, (w - 1500) / 2);
    m_body->setContentsMargins(side, 14, side, 36);
    m_detailBody->setContentsMargins(side, 4, side, 36);
    QFont f(core::stats::figureFont(true));
    f.setPixelSize(w < 760 ? 28 : w < 1000 ? 34 : 40);
    f.setLetterSpacing(QFont::PercentageSpacing, 97);
    if (m_headline->font() != f) m_headline->setFont(f);
    m_headline->setContentsMargins(0, 0, qMax(0, w - 2 * side - 1010), 26);
    // The bar in a narrow window: the days in short, then without the title.
    m_heading->setVisible(width() >= 800);
    const bool brief = width() < 920;
    for (QAbstractButton* b : m_range->buttons()) {
        const int days = m_range->id(b);
        if (days <= 0 || days > 90) continue;
        const QString name = (brief ? tr("%1 D") : tr("%1 Days")).arg(days);
        if (b->text() != name) b->setText(name);
    }
}

bool StatisticsView::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::Resize) {
        if (o == m_scroll->viewport()) fitPage();
        else fitChart();
    }
    return QWidget::eventFilter(o, e);
}

// The opened card's chart is as high as the page has room for, so that nothing is scrolled where it all fits.
void StatisticsView::fitChart()
{
    const QMargins m = m_detailBody->contentsMargins();
    const int w = m_detailScroll->viewport()->width() - m.left() - m.right();
    int others = m.top() + m.bottom() + m_detailAbout->heightForWidth(w) + m_facts->height() + 2 * m_detailBody->spacing();
    if (!m_detailStyles->isHidden()) others += m_detailStyles->sizeHint().height() + m_detailBody->spacing();
    m_bigChart->setRoom(m_detailScroll->viewport()->height() - others);
}

// Its words in the quiet color, its figures (in <b>) in the text's.
void StatisticsView::showHeadline()
{
    QString s = m_headlineText;
    s.replace(QLatin1String("<b>"), QStringLiteral("<span style=\"color:%1\">").arg(m_theme.fg.name())).replace(QLatin1String("</b>"), QLatin1String("</span>"));
    const QColor quiet = core::stats::readableOn(m_theme.muted, m_theme.bg, 4.5);
    m_headline->setText(QStringLiteral("<span style=\"color:%1\">%2</span>").arg(quiet.name(), s));
}

QString StatisticsView::styleName(const QString& style) { return core::stats::styleName(style); }

void StatisticsView::setPair(QStringList& list, const QString& id, const QString& value) { core::stats::setPair(list, id, value); }

QString StatisticsView::pairValue(const QStringList& list, const QString& id) { return core::stats::pairValue(list, id); }

const Card* StatisticsView::card(const QString& id) const
{
    for (const Card& c : m_cards)
        if (c.id == id) return &c;
    for (const Card& c : m_defaults)
        if (c.id == id) return &c;
    return nullptr;
}

QString StatisticsView::cardValue(const QString& id) const
{
    const Card* c = card(id);
    return c ? c->value : QString();
}

QString StatisticsView::styleOf(const QString& id) const
{
    const Card* c = card(id);
    return c ? core::stats::chosenStyle(*c, m_settings.statsStyles) : QString();
}

bool StatisticsView::wideOf(const QString& id) const
{
    const Card* c = card(id);
    return c && core::stats::chosenWide(*c, m_settings.statsWide);
}

bool StatisticsView::shownOf(const QString& id) const { return !m_settings.statsHidden.contains(id); }

QStringList StatisticsView::orderedIds() const
{
    static const QStringList all = core::stats::cardIds();
    return core::stats::orderedIds(m_settings.statsOrder, all);
}

void StatisticsView::placeTiles(bool animate)
{
    QList<StatTile*> tiles;
    QList<bool> wide;
    for (const QString& id : orderedIds()) {
        StatTile* t = m_tileById.value(id);
        if (!t || !shownOf(id)) continue;
        tiles << t;
        wide << wideOf(id);
    }
    m_grid->setTiles(tiles, wide, animate);
}

void StatisticsView::fillCustomize()
{
    auto* title = new QLabel(tr("CARDS"));
    title->setObjectName(QStringLiteral("PanelTitle"));
    m_panelList->addWidget(title);
    auto* about = new QLabel(tr("Drag a card to move it; click it to open it. Each card's menu has these choices too."));
    about->setObjectName(QStringLiteral("Muted"));
    about->setWordWrap(true);
    about->setContentsMargins(20, 0, 20, 4);
    m_panelList->addWidget(about);
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(20, 0, 20, 4);
    buttons->setSpacing(16);
    auto link = [&](const QString& text, const char* id) {
        auto* b = new QPushButton(text);
        b->setObjectName(QStringLiteral("Link"));
        b->setCursor(Qt::PointingHandCursor);
        b->setProperty("testId", id);
        buttons->addWidget(b);
        return b;
    };
    QPushButton* showAll = link(tr("Show All"), "statsShowAll");
    QPushButton* hideAll = link(tr("Hide All"), "statsHideAll");
    QPushButton* reset = link(tr("Reset Layout"), "statsReset");
    buttons->addStretch(1);
    m_panelList->addLayout(buttons);
    connect(showAll, &QPushButton::clicked, this, [this] {
        m_settings.statsHidden.clear();
        placeTiles(true);
        syncCustomize();
        emit settingsChanged();
    });
    connect(hideAll, &QPushButton::clicked, this, [this] {
        m_settings.statsHidden.clear();
        for (const Card& c : std::as_const(m_defaults)) m_settings.statsHidden << c.id;
        placeTiles(true);
        syncCustomize();
        emit settingsChanged();
    });
    connect(reset, &QPushButton::clicked, this, &StatisticsView::resetLayout);

    QString group;
    for (const Card& c : std::as_const(m_defaults)) {
        if (c.group != group) {
            group = c.group;
            auto* g = new QLabel(group.toUpper());
            g->setObjectName(QStringLiteral("PanelTitle"));
            m_panelList->addWidget(g);
        }
        // Two lines a card: shown or not, then how (indented under its name), so the panel stays narrow.
        auto* row = new QWidget;
        auto* rv = new QVBoxLayout(row);
        rv->setContentsMargins(20, 4, 16, 6);
        rv->setSpacing(4);
        auto* show = new QCheckBox(c.title);
        show->setToolTip(c.about);
        show->setProperty("testId", QStringLiteral("statsShow:%1").arg(c.id));
        rv->addWidget(show);
        auto* rh = new QHBoxLayout;
        rh->setContentsMargins(26, 0, 0, 0);
        rh->setSpacing(12);
        rv->addLayout(rh);
        m_showBoxes.insert(c.id, show);
        const QString id = c.id;
        connect(show, &QCheckBox::toggled, this, [this, id](bool on) {
            if (!m_filling) setCardShown(id, on);
        });
        const QStringList styles = core::stats::stylesOf(c);
        if (styles.size() > 1) {
            auto* box = new QComboBox;
            box->setProperty("testId", QStringLiteral("statsStyle:%1").arg(c.id));
            box->setToolTip(tr("How the card shows it"));
            for (const QString& s : styles) box->addItem(styleName(s), s);
            rh->addWidget(box);
            m_styleBoxes.insert(c.id, box);
            connect(box, &QComboBox::activated, this, [this, id, box](int i) { setCardStyle(id, box->itemData(i).toString()); });
        }
        auto* wide = new QCheckBox(tr("Wide"));
        wide->setToolTip(tr("Wider than usual"));
        wide->setProperty("testId", QStringLiteral("statsWide:%1").arg(c.id));
        rh->addWidget(wide);
        rh->addStretch(1);
        m_wideBoxes.insert(c.id, wide);
        connect(wide, &QCheckBox::toggled, this, [this, id](bool on) {
            if (!m_filling) setCardWide(id, on);
        });
        m_panelList->addWidget(row);
    }
    m_panelList->addStretch(1);
}

void StatisticsView::syncCustomize()
{
    m_filling = true;
    for (auto it = m_showBoxes.cbegin(); it != m_showBoxes.cend(); ++it) it.value()->setChecked(shownOf(it.key()));
    for (auto it = m_wideBoxes.cbegin(); it != m_wideBoxes.cend(); ++it) it.value()->setChecked(wideOf(it.key()));
    for (auto it = m_styleBoxes.cbegin(); it != m_styleBoxes.cend(); ++it) it.value()->setCurrentIndex(qMax(0, it.value()->findData(styleOf(it.key()))));
    m_lock->setChecked(m_settings.statsLocked);
    m_filling = false;
}

void StatisticsView::setTheme(const Theme& t)
{
    m_theme = t;
    m_back->setIcon(icons::icon("back", t.fg));
    m_detailBack->setIcon(icons::icon("back", t.fg));
    m_detailPrevious->setIcon(icons::icon("chevronLeft", t.fg));
    m_detailNext->setIcon(icons::icon("chevronRight", t.fg));
    m_customize->setIcon(icons::icon("tune", t.fg));
    m_lock->setIcon(icons::icon(m_settings.statsLocked ? "lock" : "unlock", t.fg));
    m_panel->setStyleSheet(QStringLiteral("#StatsPanel { background: %1; } QWidget#StatsPanel { border-left: 1px solid %2; }").arg(t.surface.name(), t.line.name()));
    // The days and the book: on the plain cards' ground, the one chosen in the text's color.
    const core::stats::TileColors plain = core::stats::tileColors(QStringLiteral("plain"), StatChart::lookOf(t));
    m_bar->setStyleSheet(QStringLiteral("#Bar { background: %1; border: 0; }").arg(t.bg.name()));   // one ground with the page
    m_ranges->setStyleSheet(QStringLiteral("#StatsRanges { background: %1; border-radius: 20px; } "
                                           "QPushButton { background: transparent; color: %2; border: 0; border-radius: 16px; padding: 0 15px; font-weight: 600; } "
                                           "QPushButton:hover { color: %3; } QPushButton:focus { color: %3; } "
                                           "QPushButton:checked { background: %3; color: %4; }")
                                .arg(plain.ground.name(), plain.dim.name(), plain.text.name(), core::stats::inkOn(plain.text).name()));
    m_book->setStyleSheet(QStringLiteral("QComboBox#StatsBook { background: %1; color: %2; border: 1px solid %1; border-radius: 20px; padding: 0 30px 0 16px; font-weight: 600; } "
                                         "QComboBox#StatsBook:hover, QComboBox#StatsBook:focus { border-color: %3; } QComboBox#StatsBook::drop-down { width: 34px; }")
                              .arg(plain.ground.name(), plain.text.name(), plain.dim.name()));
    m_detailStyles->setStyleSheet(QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %1; border-radius: 16px; padding: 0 14px; font-weight: 600; } "
                                                 "QPushButton:hover, QPushButton:focus { border-color: %5; } QPushButton:checked { background: %3; color: %4; border-color: %3; }")
                                      .arg(plain.ground.name(), plain.dim.name(), plain.text.name(), core::stats::inkOn(plain.text).name(), plain.dim.name()));
    m_grid->setTheme(t);
    for (StatTile* tile : std::as_const(m_tileById)) tile->setTheme(t);
    m_bigChart->setTheme(t);
    m_facts->setTheme(t);
    showHeadline();
    if (!m_opened.isEmpty()) fillDetail();   // (the buttons' icons are in the theme's colors)
}

void StatisticsView::refresh()
{
    const QDate today = m_today ? m_today() : QDate::currentDate();
    m_filling = true;
    // The days counted, and the books to choose from (by title; the one chosen stays chosen).
    if (QAbstractButton* b = m_range->button(m_settings.statsRangeDays)) b->setChecked(true);
    const int bookId = m_book->currentData().toInt();
    m_book->clear();
    m_book->addItem(tr("All Books"), 0);
    if (m_library) {
        QList<core::LibraryBook> books = m_library->books();
        std::sort(books.begin(), books.end(), [](const core::LibraryBook& a, const core::LibraryBook& b) { return a.title.localeAwareCompare(b.title) < 0; });
        const QFontMetrics fm(m_book->font());
        for (const core::LibraryBook& b : books) m_book->addItem(fm.elidedText(b.title, Qt::ElideRight, 240), b.id);
    }
    m_book->setCurrentIndex(qMax(0, m_book->findData(bookId)));
    m_filling = false;

    core::stats::Range range;
    range.days = m_settings.statsRangeDays;
    range.bookId = m_book->currentData().toInt();
    m_cards = core::stats::dashboard(m_library, range, today, &m_headlineText);
    showHeadline();
    for (const Card& c : std::as_const(m_cards)) {
        StatTile* t = m_tileById.value(c.id);
        if (!t) {
            t = new StatTile(m_grid);
            t->hide();
            t->setTheme(m_theme);
            connect(t, &StatTile::menuRequested, this, [this, t](const QPoint& global) { showTileMenu(t, global); });
            m_tileById.insert(c.id, t);
        }
        t->setCard(c, styleOf(c.id));
    }
    m_empty->setVisible(core::nothingToCount(m_library));
    m_grid->setLocked(m_settings.statsLocked);
    m_lock->setIcon(icons::icon(m_settings.statsLocked ? "lock" : "unlock", m_theme.fg));
    m_lock->setToolTip(m_settings.statsLocked ? tr("Unlock the Cards") : tr("Lock the Cards"));
    placeTiles(false);
    syncCustomize();
    if (!m_opened.isEmpty()) fillDetail();
}

void StatisticsView::setRangeDays(int days)
{
    m_settings.statsRangeDays = qMax(0, days);
    refresh();
    emit settingsChanged();
}

void StatisticsView::setBook(int bookId)
{
    m_book->setCurrentIndex(qMax(0, m_book->findData(bookId)));
    refresh();
}

void StatisticsView::setCardShown(const QString& id, bool shown)
{
    m_settings.statsHidden.removeAll(id);
    if (!shown) m_settings.statsHidden << id;
    placeTiles(true);
    syncCustomize();
    if (!shown && m_opened == id) closeCard();
    emit settingsChanged();
}

void StatisticsView::setCardStyle(const QString& id, const QString& style)
{
    setPair(m_settings.statsStyles, id, style);
    if (StatTile* t = m_tileById.value(id))
        if (const Card* c = card(id)) t->setCard(*c, styleOf(id));
    placeTiles(true);   // (it may need another height)
    if (m_opened == id) fillDetail();
    syncCustomize();
    emit settingsChanged();
}

void StatisticsView::setCardWide(const QString& id, bool wide)
{
    setPair(m_settings.statsWide, id, wide ? QStringLiteral("1") : QStringLiteral("0"));
    placeTiles(true);
    syncCustomize();
    emit settingsChanged();
}

void StatisticsView::setLocked(bool on)
{
    m_settings.statsLocked = on;
    m_grid->setLocked(on);
    m_lock->setIcon(icons::icon(on ? "lock" : "unlock", m_theme.fg));
    m_lock->setToolTip(on ? tr("Unlock the Cards") : tr("Lock the Cards"));
    syncCustomize();
    emit settingsChanged();
}

void StatisticsView::resetLayout()
{
    m_settings.statsOrder.clear();
    m_settings.statsHidden = Settings().statsHidden;   // the cards hidden at first
    m_settings.statsStyles.clear();
    m_settings.statsWide.clear();
    m_settings.statsCharts.clear();
    for (const Card& c : std::as_const(m_cards))
        if (StatTile* t = m_tileById.value(c.id)) t->setCard(c, styleOf(c.id));
    placeTiles(true);
    syncCustomize();
    if (!m_opened.isEmpty()) fillDetail();
    emit settingsChanged();
}

QMenu* StatisticsView::tileMenu(const QString& id, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    const Card* c = card(id);
    if (!c) return menu;
    menu->addAction(tr("Open"), this, [this, id] { openCard(id); });
    const QStringList styles = core::stats::stylesOf(*c);
    if (styles.size() > 1) {
        QMenu* as = menu->addMenu(tr("Show As"));
        for (const QString& s : styles) {
            QAction* a = as->addAction(styleName(s), this, [this, id, s] { setCardStyle(id, s); });
            a->setCheckable(true);
            a->setChecked(styleOf(id) == s);
        }
    }
    QAction* wide = menu->addAction(tr("Wide"), this, [this, id](bool on) { setCardWide(id, on); });
    wide->setCheckable(true);
    wide->setChecked(wideOf(id));
    menu->addSeparator();
    auto moveTo = [this, id](bool start) {
        QStringList ids = orderedIds();
        ids.removeAll(id);
        start ? ids.prepend(id) : ids.append(id);
        m_settings.statsOrder = ids;
        placeTiles(true);
        emit settingsChanged();
    };
    menu->addAction(tr("Move to the Start"), this, [moveTo] { moveTo(true); });
    menu->addAction(tr("Move to the End"), this, [moveTo] { moveTo(false); });
    menu->addAction(tr("Hide"), this, [this, id] { setCardShown(id, false); });
    return menu;
}

void StatisticsView::showTileMenu(StatTile* t, const QPoint& global)
{
    QMenu* menu = tileMenu(t->id(), this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(global);
}

void StatisticsView::openCard(const QString& id)
{
    if (!card(id)) return;
    m_opened = id;
    fillDetail();
    m_pages->setCurrentIndex(1);
    setFocus();
}

void StatisticsView::closeCard()
{
    const QString was = m_opened;
    m_opened.clear();
    m_pages->setCurrentIndex(0);
    if (StatTile* t = m_tileById.value(was))
        if (!t->isHidden()) m_scroll->ensureVisible(t->x() + t->width() / 2, t->y() + t->height() / 2 + m_grid->y(), 0, t->height() / 2 + 20);
    setFocus();
}

void StatisticsView::fillDetail()
{
    const Card* c = card(m_opened);
    if (!c) return;
    m_detailTitle->setText(c->title);
    m_detailAbout->setText(c->about);
    // A button for each of its charts; they stay while the same card is open (a click on one mustn't delete it).
    const QList<core::stats::OpenChart> charts = core::stats::chartsOf(*c);
    const QString chosen = core::stats::chosenChart(*c, charts, m_settings.statsCharts, styleOf(c->id));
    const core::stats::TileColors plain = core::stats::tileColors(QStringLiteral("plain"), StatChart::lookOf(m_theme));
    auto* chips = static_cast<QHBoxLayout*>(m_detailStyles->layout());
    QStringList keys;
    for (const core::stats::OpenChart& s : charts) keys << s.key;
    if (openedCharts() != keys) {
        qDeleteAll(m_styleChips);
        m_styleChips.clear();
        for (const QString& key : std::as_const(keys)) {
            auto* chip = new QPushButton;
            chip->setFixedHeight(34);
            chip->setCheckable(true);
            chip->setCursor(Qt::PointingHandCursor);
            chip->setIconSize(QSize(18, 18));
            chip->setProperty("testId", QStringLiteral("statsDetailStyle:%1").arg(key));
            chip->setProperty("chart", key);
            connect(chip, &QPushButton::clicked, this, [this, key] { setOpenedChart(key); });
            chips->insertWidget(chips->count() - 1, chip);
            m_styleChips << chip;
        }
    }
    for (int i = 0; i < charts.size(); ++i) {
        m_styleChips[i]->setText(charts[i].name);
        m_styleChips[i]->setIcon(chartIcon(charts[i].icon, plain.dim, core::stats::inkOn(plain.text), devicePixelRatioF()));
        m_styleChips[i]->setChecked(charts[i].key == chosen);
        if (charts[i].key == chosen) m_bigChart->setCard(charts[i].card, chosen);
    }
    m_detailStyles->setVisible(charts.size() > 1);
    m_facts->setFacts(core::stats::factsOf(*c));
    fitChart();
    // Previous and Next go through the cards shown, in their order.
    QStringList ids;
    for (const QString& id : orderedIds())
        if (shownOf(id)) ids << id;
    const int at = int(ids.indexOf(m_opened));
    m_detailPrevious->setEnabled(at > 0);
    m_detailNext->setEnabled(at >= 0 && at < ids.size() - 1);
}

QStringList StatisticsView::openedCharts() const
{
    QStringList keys;
    for (const QPushButton* chip : m_styleChips) keys << chip->property("chart").toString();
    return keys;
}

void StatisticsView::setOpenedChart(const QString& key)
{
    if (m_opened.isEmpty()) return;
    setPair(m_settings.statsCharts, m_opened, key);
    fillDetail();
    emit settingsChanged();
}

// ---------------------------------------------------------------- the figures under an opened card's chart

void StatFacts::setTheme(const Theme& t)
{
    m_theme = t;
    update();
}

void StatFacts::setFacts(const QList<Card>& facts)
{
    m_facts = facts;
    setVisible(!facts.isEmpty());
    // Read out with their words (they are drawn, not labels).
    QStringList words;
    for (const Card& c : facts) words << QStringLiteral("%1: %2 (%3)").arg(c.title, c.value.isEmpty() ? QStringLiteral("–") : c.value, c.detail);
    setAccessibleName(words.join(QStringLiteral("; ")));
    fitHeight();
    update();
}

double StatFacts::cardWidth() const { return (width() - kGap * (qMax<int>(1, m_facts.size()) - 1)) / double(qMax<int>(1, m_facts.size())); }

void StatFacts::fitHeight()
{
    double high = 0;
    for (const Card& c : std::as_const(m_facts)) high = qMax(high, core::stats::tileHeight(c, c.own, qMax(120.0, cardWidth()), false));
    if (high > 0) setFixedHeight(int(std::ceil(high)));
}

void StatFacts::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (e->size().width() != e->oldSize().width()) fitHeight();
}

void StatFacts::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const double w = cardWidth();
    for (int i = 0; i < m_facts.size(); ++i) core::stats::paintTile(p, QRectF(i * (w + kGap), 0, w, height()), m_facts[i], m_facts[i].own, StatChart::lookOf(m_theme));
}

void StatisticsView::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape) {
        if (!m_opened.isEmpty()) closeCard();
        else emit backRequested();
        return;
    }
    if (!m_opened.isEmpty() && (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)) {
        (e->key() == Qt::Key_Left ? m_detailPrevious : m_detailNext)->click();
        return;
    }
    QWidget::keyPressEvent(e);
}
