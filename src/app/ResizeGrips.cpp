#include "ResizeGrips.h"

#include <QAbstractScrollArea>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

// ---------------------------------------------------------------- PanelEdge

PanelEdge::PanelEdge(QWidget* panel, const char* testId, const QString& toolTip) : QWidget(panel), m_panel(panel)
{
    setCursor(Qt::SizeHorCursor);
    setToolTip(toolTip);
    setProperty("testId", testId);
    setFocusPolicy(Qt::NoFocus);
    panel->installEventFilter(this);
    place();
}

void PanelEdge::setOnLeft(bool panelOnLeft)
{
    m_onLeft = panelOnLeft;
    place();
}

void PanelEdge::place()
{
    // At the edge facing the page, above everything in the panel.
    setGeometry(m_onLeft ? m_panel->width() - 6 : 0, 0, 6, m_panel->height());
    raise();
}

bool PanelEdge::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_panel && (e->type() == QEvent::Resize || e->type() == QEvent::Show || e->type() == QEvent::ChildAdded)) place();
    return QWidget::eventFilter(o, e);
}

// Double-click: back to the usual width (the owner's request, 2026-11-28).
void PanelEdge::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    m_dragging = false;
    if (reset) reset();
}

void PanelEdge::contextMenuEvent(QContextMenuEvent* e)
{
    if (menu) menu(e->globalPos());
}

void PanelEdge::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) return;
    m_startX = e->globalPosition().x();
    m_startWidth = m_panel->width();
    m_dragging = true;
}

void PanelEdge::mouseMoveEvent(QMouseEvent* e)
{
    if (m_dragging && moving) moving(widthAt(e->globalPosition().x()));
}

void PanelEdge::mouseReleaseEvent(QMouseEvent* e)
{
    if (!m_dragging) return;
    m_dragging = false;
    if (done) done(widthAt(e->globalPosition().x()));
}

// ---------------------------------------------------------------- PopupGrips

namespace {
constexpr int kEdge = 5;     // how thick an edge's grip is
constexpr int kCorner = 12;  // a corner's
constexpr int kGrip = 16;    // the bottom right corner's, with its lines

int clampTo(int lo, int v, int hi) { return qMax(lo, qMin(hi, v)); }   // lo wins when hi < lo
}  // namespace

class PopupGrip : public QWidget {
public:
    PopupGrip(QWidget* popup, PopupGrips* owner, Qt::Edges edges, const char* testId) : QWidget(popup), m_popup(popup), m_owner(owner), m_edges(edges)
    {
        setFocusPolicy(Qt::NoFocus);   // the pop-ups never take the keyboard (the arrow keys keep turning pages)
        setProperty("testId", testId);
        const bool horizontal = edges == Qt::LeftEdge || edges == Qt::RightEdge;
        const bool vertical = edges == Qt::TopEdge || edges == Qt::BottomEdge;
        const bool falling = edges == (Qt::TopEdge | Qt::LeftEdge) || edges == (Qt::BottomEdge | Qt::RightEdge);
        setCursor(horizontal ? Qt::SizeHorCursor : vertical ? Qt::SizeVerCursor : falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        if (isCorner()) setToolTip(QObject::tr("Drag to resize; double-click for the automatic size"));
    }
    Qt::Edges edges() const { return m_edges; }
    bool isCorner() const { return m_edges == (Qt::BottomEdge | Qt::RightEdge); }
    bool dragging = false;
    QColor color;

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (!isCorner() || !color.isValid()) return;
        // Three short slanted lines in the corner, as a window's size grip.
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor c = color;
        c.setAlpha(150);
        p.setPen(QPen(c, 1.2, Qt::SolidLine, Qt::RoundCap));
        const qreal r = width() - 4.5, b = height() - 4.5;
        for (int k : {3, 7, 11}) p.drawLine(QPointF(r, b - k), QPointF(r - k, b));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        m_press = e->globalPosition().toPoint();
        m_start = m_popup->geometry();
        dragging = true;
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (!dragging) return;
        const QPoint d = e->globalPosition().toPoint() - m_press;
        const QRect bounds = m_popup->parentWidget() ? m_popup->parentWidget()->rect() : QRect(QPoint(), m_start.size() * 4);
        const QSize least = m_owner->minimum.boundedTo(bounds.size());
        QRect r = m_start;
        if (m_edges & Qt::LeftEdge) r.setLeft(clampTo(bounds.left(), m_start.left() + d.x(), m_start.right() + 1 - least.width()));
        if (m_edges & Qt::RightEdge) r.setRight(clampTo(m_start.left() + least.width() - 1, m_start.right() + d.x(), bounds.right()));
        if (m_edges & Qt::TopEdge) r.setTop(clampTo(bounds.top(), m_start.top() + d.y(), m_start.bottom() + 1 - least.height()));
        if (m_edges & Qt::BottomEdge) r.setBottom(clampTo(m_start.top() + least.height() - 1, m_start.bottom() + d.y(), bounds.bottom()));
        if (r == m_popup->geometry()) return;
        if (m_owner->apply) m_owner->apply(r);
        else m_popup->setGeometry(r);
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (!dragging || e->button() != Qt::LeftButton) return;
        dragging = false;
        if (m_popup->geometry() != m_start && m_owner->done) m_owner->done(m_popup->size());
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        dragging = false;
        if (m_owner->reset) m_owner->reset();
    }

private:
    QWidget* m_popup;
    PopupGrips* m_owner;
    Qt::Edges m_edges;
    QPoint m_press;
    QRect m_start;
};

PopupGrips::PopupGrips(QWidget* popup, const char* testIdPrefix) : QObject(popup), m_popup(popup)
{
    const QByteArray prefix(testIdPrefix);
    const std::pair<Qt::Edges, const char*> all[] = {
        {Qt::LeftEdge, "Left"},          {Qt::RightEdge, "Right"},
        {Qt::TopEdge, "Top"},            {Qt::BottomEdge, "Bottom"},
        {Qt::TopEdge | Qt::LeftEdge, "TopLeft"},       {Qt::TopEdge | Qt::RightEdge, "TopRight"},
        {Qt::BottomEdge | Qt::LeftEdge, "BottomLeft"}, {Qt::BottomEdge | Qt::RightEdge, "Corner"}};
    for (const auto& [edges, name] : all) {
        const QByteArray id = prefix + name;
        m_grips << new PopupGrip(popup, this, edges, id.constData());
    }
    popup->installEventFilter(this);
    place();
}

void PopupGrips::setColor(const QColor& c)
{
    for (PopupGrip* g : std::as_const(m_grips)) {
        g->color = c;
        g->update();
    }
}

QWidget* PopupGrips::grip(Qt::Edges edges) const
{
    for (PopupGrip* g : m_grips)
        if (g->edges() == edges) return g;
    return nullptr;
}

bool PopupGrips::dragging() const
{
    for (PopupGrip* g : m_grips)
        if (g->dragging) return true;
    return false;
}

void PopupGrips::place()
{
    const int w = m_popup->width(), h = m_popup->height();
    for (PopupGrip* g : std::as_const(m_grips)) {
        const Qt::Edges e = g->edges();
        QRect r;
        if (e == Qt::LeftEdge) r = QRect(0, kCorner, kEdge, h - 2 * kCorner);
        else if (e == Qt::RightEdge) r = QRect(w - kEdge, kCorner, kEdge, h - kCorner - kGrip);
        else if (e == Qt::TopEdge) r = QRect(kCorner, 0, w - 2 * kCorner, kEdge);
        else if (e == Qt::BottomEdge) r = QRect(kCorner, h - kEdge, w - kCorner - kGrip, kEdge);
        else if (e == (Qt::TopEdge | Qt::LeftEdge)) r = QRect(0, 0, kCorner, kCorner);
        else if (e == (Qt::TopEdge | Qt::RightEdge)) r = QRect(w - kCorner, 0, kCorner, kCorner);
        else if (e == (Qt::BottomEdge | Qt::LeftEdge)) r = QRect(0, h - kCorner, kCorner, kCorner);
        else r = QRect(w - kGrip, h - kGrip, kGrip, kGrip);
        g->setGeometry(r);
        g->raise();
    }
}

bool PopupGrips::eventFilter(QObject* o, QEvent* e)
{
    if (o == m_popup && (e->type() == QEvent::Resize || e->type() == QEvent::Show || e->type() == QEvent::ChildAdded)) place();
    return QObject::eventFilter(o, e);
}

// ---------------------------------------------------------------- a pop-up's wheel and scroll bar

void keepPopupWheel(QWheelEvent* e, QAbstractScrollArea* text)
{
    // Here when the wheel was over the pop-up's own parts, or its text was at an end and left it: its text scrolls
    // (nothing at an end), and the event stops at the pop-up.
    if (text && text->verticalScrollBar()->maximum() > 0 && !(e->modifiers() & Qt::ControlModifier))
        QCoreApplication::sendEvent(text->verticalScrollBar(), e);
    e->accept();
}

void colorPopupScrollBar(QAbstractScrollArea* text, const QColor& handle)
{
    if (!text) return;
    text->verticalScrollBar()->setStyleSheet(
        QStringLiteral("QScrollBar::handle:vertical { background: %1; } QScrollBar::handle:vertical:hover { background: %2; }")
            .arg(handle.name(QColor::HexArgb), handle.lighter(130).name(QColor::HexArgb)));
}
