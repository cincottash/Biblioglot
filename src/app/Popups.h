// Small overlays of the reading view: the footnote pop-up and the image viewer.
#pragma once

#include "Theme.h"

#include <QFrame>
#include <QImage>
#include <QWidget>

#include <functional>

class QLabel;
class QPushButton;
class QScrollArea;

// A footnote shown next to its reference, without leaving the page.
class NotePopup : public QFrame {
    Q_OBJECT
public:
    explicit NotePopup(QWidget* parent);
    void setTheme(const Theme& t);   // its corner grip's color
    // `anchor` is the reference's rectangle in the parent's coordinates.
    void showNote(const QString& text, const QRect& anchor, std::function<void()> goToNote);
    QString text() const;
    // The size dragged at its edges or corner (the owner's request, 2026-12-10): the width it takes, and the height it
    // takes at most. Empty: fitted to the note, as before. Kept for every later note (the reader saves it).
    void setChosenSize(const QSize& s);
    QSize chosenSize() const { return m_chosen; }
    class PopupGrips* grips() const { return m_grips; }

signals:
    void sizeChosen(const QSize& size);   // dragged to this size; empty: the automatic size again (a double-click)

protected:
    void keyPressEvent(QKeyEvent*) override;
    void wheelEvent(QWheelEvent* e) override;   // scrolls the note; never turns the page behind (keepPopupWheel)

private:
    QLabel* m_text;
    QScrollArea* m_scroll;
    QPushButton* m_go;
    std::function<void()> m_goTo;
    QString m_shown;
    QRect m_anchor;
    QSize m_chosen;
    class PopupGrips* m_grips;
};

// An image from the book shown over the window, as large as fits. Click or Esc closes it.
class ImageViewer : public QWidget {
    Q_OBJECT
public:
    explicit ImageViewer(QWidget* parent);
    void setTheme(const Theme& t) { m_theme = t; }
    void showImage(const QImage& img);

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    QImage m_image;
    Theme m_theme = Theme::midnight();
};
