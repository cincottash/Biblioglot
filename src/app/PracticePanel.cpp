#include "PracticePanel.h"

#include "Icons.h"
#include "PracticeView.h"

#include <QHBoxLayout>
#include <QContextMenuEvent>
#include <QLabel>
#include <QMenu>
#include <QMouseEvent>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>

// The panel's left edge: dragged left, the panel grows; right, it shrinks (the owner's request, 2026-11-25). While
// it is dragged (`moving`) the panel follows the mouse and the book's text is laid out again as it goes, one layout
// at a time; on release (`done`) the width is kept.
class PanelGrip : public QWidget {
public:
    PanelGrip(QWidget* panel, std::function<void(int)> moving, std::function<void(int)> done, std::function<void()> reset)
        : QWidget(panel), m_panel(panel), m_moving(std::move(moving)), m_done(std::move(done)), m_reset(std::move(reset))
    {
        setCursor(Qt::SizeHorCursor);
        setToolTip(PracticePanel::tr("Drag to make the panel wider or narrower; double-click for its usual width"));
        setProperty("testId", "practicePanelGrip");
    }

protected:
    // Double-click: back to the usual width (the owner's request, 2026-11-28).
    void mouseDoubleClickEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        m_dragging = false;
        m_reset();
    }
    void contextMenuEvent(QContextMenuEvent* e) override { static_cast<PracticePanel*>(m_panel)->showWidthMenu(e->globalPos()); }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        m_startX = e->globalPosition().x();
        m_startWidth = m_panel->width();
        m_dragging = true;
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (m_dragging) m_moving(widthAt(e->globalPosition().x()));
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (!m_dragging) return;
        m_dragging = false;
        m_done(widthAt(e->globalPosition().x()));
    }

public:
    bool onLeft = false;   // the panel on the page's left: its right edge is dragged (right: wider)

private:
    int widthAt(qreal x) const { return m_startWidth + int(onLeft ? x - m_startX : m_startX - x); }
    QWidget* m_panel;
    std::function<void(int)> m_moving, m_done;
    std::function<void()> m_reset;
    qreal m_startX = 0;
    int m_startWidth = 0;
    bool m_dragging = false;
};

namespace {

QToolButton* headerButton(const QString& tip, const char* id)
{
    auto* b = new QToolButton;
    b->setObjectName(QStringLiteral("Icon"));
    b->setFixedSize(32, 32);
    b->setIconSize(QSize(18, 18));
    b->setToolTip(tip);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    b->setProperty("testId", id);
    return b;
}

}  // namespace

PracticePanel::PracticePanel(QWidget* parent) : QFrame(parent)
{
    setObjectName(QStringLiteral("Panel"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(QStringLiteral("#Panel { border-right: 0; }"));
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 8, 0);
    top->setSpacing(2);
    auto* title = new QLabel(tr("PRACTICE"));
    title->setObjectName(QStringLiteral("PanelTitle"));
    title->setContextMenuPolicy(Qt::CustomContextMenu);   // right-click the title: Reset Panel Width
    title->setProperty("testId", "practicePanelTitle");
    connect(title, &QWidget::customContextMenuRequested, this, [this, title](const QPoint& at) { showWidthMenu(title->mapToGlobal(at)); });
    top->addWidget(title, 1);
    // To the page's other side (the owner's request, 2026-12-07).
    m_side = headerButton(tr("Move to the Left"), "practicePanelSide");
    top->addWidget(m_side);
    connect(m_side, &QToolButton::clicked, this, &PracticePanel::sideRequested);
    m_full = headerButton(tr("Maximize"), "practicePanelFull");
    m_close = headerButton(tr("Close (Ctrl+P)"), "practicePanelClose");
    top->addWidget(m_full);
    top->addWidget(m_close);
    lay->addLayout(top);
    connect(m_full, &QToolButton::clicked, this, &PracticePanel::fullWindowRequested);
    connect(m_close, &QToolButton::clicked, this, &PracticePanel::closeRequested);
    m_grip = new PanelGrip(this, [this](int width) { emit widthDragging(width); }, [this](int width) { emit widthDragged(width); },
                           [this] { emit resetWidthRequested(); });
}

QMenu* PracticePanel::widthMenu()
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction* reset = menu->addAction(tr("Reset Panel Width"), this, &PracticePanel::resetWidthRequested);
    reset->setProperty("testId", "practiceResetWidth");
    reset->setEnabled(!m_maximized);
    QAction* side = menu->addAction(m_onLeft ? tr("Move to the Right") : tr("Move to the Left"), this, &PracticePanel::sideRequested);
    side->setProperty("testId", "practiceMoveSide");
    return menu;
}

void PracticePanel::setOnLeft(bool on)
{
    m_onLeft = on;
    static_cast<PanelGrip*>(m_grip)->onLeft = on;
    m_side->setToolTip(on ? tr("Move to the Right") : tr("Move to the Left"));
    setTheme(m_theme);   // the line on the page's side, and the button's icon
    placeGrip();
}

void PracticePanel::placeGrip()
{
    // At the edge facing the page.
    m_grip->setGeometry(m_onLeft ? width() - 6 : 0, 0, 6, height());
    m_grip->raise();
}

void PracticePanel::showWidthMenu(const QPoint& globalPos)
{
    QMenu* menu = widthMenu();
    if (m_interactive) menu->popup(globalPos);
    else menu->deleteLater();
}

void PracticePanel::resizeEvent(QResizeEvent* e)
{
    QFrame::resizeEvent(e);
    placeGrip();
}

void PracticePanel::setView(PracticeView* view)
{
    m_view = view;
    view->setParent(this);
    view->setCompact(true);
    layout()->addWidget(view);
    m_grip->raise();   // above the view, at the left edge
}

void PracticePanel::setTheme(const Theme& t)
{
    // A line between the page and the workspace, on the page's side.
    m_theme = t;
    setStyleSheet(QStringLiteral("#Panel { border: 0; border-%1: 1px solid %2; }").arg(m_onLeft ? QStringLiteral("right") : QStringLiteral("left"), t.line.name()));
    m_fg = t.fg;
    m_side->setIcon(icons::icon(m_onLeft ? "sideRight" : "sideLeft", t.fg));
    m_full->setIcon(icons::icon(m_maximized ? "collapse" : "expand", t.fg));
    m_close->setIcon(icons::icon("close", t.fg));
    if (m_view) m_view->setTheme(t);
}

int PracticePanel::narrowest() const
{
    // 360 px, or more when its contents need more (the Word List's buttons, longer in Spanish): at 360 px "Show in
    // Book" was cut off (2026-11-25).
    return qMax(360, layout()->minimumSize().width());
}

void PracticePanel::setMaximized(bool on)
{
    // The same button, in the same place, makes it small again (the owner's request, 2026-11-25).
    m_maximized = on;
    m_full->setIcon(icons::icon(on ? "collapse" : "expand", m_fg));
    m_full->setToolTip(on ? tr("Restore") : tr("Maximize"));
    m_grip->setVisible(!on);   // nothing to drag over the whole width
}
