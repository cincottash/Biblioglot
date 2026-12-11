// Resizing by dragging (the owner's request, 2026-12-10: "I want to be able to resize the translation box and other UI
// elements like that"): a panel's edge beside the page (PanelEdge), and a pop-up's edges and corners (PopupGrips).
#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QRect>
#include <QWidget>

#include <functional>

// One edge of a panel beside the page, dragged to make the panel wider or narrower (the Practice panel's since
// 2026-11-25). While it is dragged, `moving` gets the width asked for (the panel and the book's text follow, one layout
// at a time); on release, `done`. A double-click asks for the usual width (`reset`); a right-click shows `menu` at the
// mouse. It keeps itself on the panel's edge facing the page, above the panel's contents.
class PanelEdge : public QWidget {
public:
    PanelEdge(QWidget* panel, const char* testId, const QString& toolTip);
    // The panel on the page's left: its right edge is the one dragged (dragged right: wider).
    void setOnLeft(bool panelOnLeft);
    bool onLeft() const { return m_onLeft; }
    void place();

    std::function<void(int)> moving, done;
    std::function<void()> reset;
    std::function<void(const QPoint&)> menu;

protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;

private:
    int widthAt(qreal x) const { return m_startWidth + int(m_onLeft ? x - m_startX : m_startX - x); }
    QWidget* m_panel;
    bool m_onLeft = false;
    qreal m_startX = 0;
    int m_startWidth = 0;
    bool m_dragging = false;
};

// A pop-up's four edges and four corners, dragged to make it bigger or smaller, with a grip drawn in its bottom right
// corner so it shows it can be. While one is dragged, `apply` gets the geometry asked for (in the parent's coordinates,
// inside the parent and at least `minimum`); on release, `done` gets the size it ended at. A double-click on any of
// them asks for the automatic size again (`reset`).
class PopupGrips : public QObject {
public:
    PopupGrips(QWidget* popup, const char* testIdPrefix);
    void setColor(const QColor& c);   // the corner grip's lines (the theme's muted text)
    QSize minimum{240, 96};
    std::function<void(const QRect&)> apply;
    std::function<void(const QSize&)> done;
    std::function<void()> reset;
    QWidget* grip(Qt::Edges edges) const;   // tests: the one for these edges (Qt::RightEdge | Qt::BottomEdge: the corner)
    bool dragging() const;
    void place();

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QWidget* m_popup;
    QList<class PopupGrip*> m_grips;
};

// The wheel over a pop-up on the page (its wheelEvent): it scrolls the pop-up's text from anywhere on it, and never goes
// on to the page behind (the owner's report, 2026-12-11: "make sure the scroll doesn't accidently turn the page"); past
// the text's ends it stops there too (the page turned and closed the pop-up before).
void keepPopupWheel(class QWheelEvent* e, class QAbstractScrollArea* text);
// The pop-up's scroll bar in a color that shows on its background (the usual one hardly shows in a dark theme, so a
// long explanation looked cut off rather than scrollable: the same report).
void colorPopupScrollBar(class QAbstractScrollArea* text, const QColor& handle);
