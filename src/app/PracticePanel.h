// The practice workspace beside the page while reading (as Kindle's Annotations pane sits beside the book): a
// compact PracticeView with Flashcards and the Word List (This Page, this book or all books), plus Open Full Window
// and Close in its header. Its left edge is dragged to make it wider or narrower.
#pragma once

#include "Theme.h"

#include <QFrame>

class PracticeView;
class QMenu;
class QToolButton;

class PracticePanel : public QFrame {
    Q_OBJECT
public:
    explicit PracticePanel(QWidget* parent = nullptr);
    void setView(PracticeView* view);   // made by the main window (it shares the word log and the translator)
    PracticeView* view() const { return m_view; }
    void setTheme(const Theme& t);

    QWidget* grip() const { return m_grip; }   // its left edge, dragged to change its width
    // Maximize: the panel over the whole page area; its button then says Restore (set by the reader).
    void setMaximized(bool on);
    bool isMaximized() const { return m_maximized; }
    int narrowest() const;   // the least width its contents fit in (360 px at least)
    // Right-click its title or its left edge: Reset Panel Width. The menu is made here (tests trigger its action);
    // it opens only when interactive.
    QMenu* widthMenu();
    void showWidthMenu(const QPoint& globalPos);
    void setInteractive(bool on) { m_interactive = on; }
    // On the page's left (its right edge is the one dragged; the line between it and the page on its right).
    void setOnLeft(bool on);
    bool onLeft() const { return m_onLeft; }

signals:
    void sideRequested();         // Move to the Left / Right (its header button, or right-click its title)
    void resetWidthRequested();   // its usual width again (double-click its edge, or Reset Panel Width)
    void closeRequested();
    void fullWindowRequested();   // its Maximize / Restore button
    void widthDragging(int width);  // during the drag: the width asked for (the panel and the book's text follow)
    void widthDragged(int width);   // on release: the width asked for (the reader keeps it within bounds)

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    void placeGrip();
    bool m_onLeft = false;
    Theme m_theme = Theme::midnight();
    QToolButton* m_side = nullptr;
    QWidget* m_grip = nullptr;
    PracticeView* m_view = nullptr;
    bool m_maximized = false;
    bool m_interactive = true;
    QColor m_fg;
    QToolButton* m_full;
    QToolButton* m_close;
};
