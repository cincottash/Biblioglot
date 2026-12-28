// A segmented control: a row of sections in one rounded frame, each with an icon and a name, and a colored pill
// that slides to the one chosen (Practice's Flashcards, Word List and Translate: the owner's request, 2026-11-28,
// "the buttons to change sections are boring"). Each section is a checkable QPushButton (objectName Segment, the
// test id given), so it is clicked like any button.
#pragma once

#include "Theme.h"

#include <QFrame>
#include <QList>

class QButtonGroup;
class QHBoxLayout;
class QPushButton;
class QPropertyAnimation;

class SegmentedTabs : public QFrame {
    Q_OBJECT
public:
    explicit SegmentedTabs(QWidget* parent = nullptr);
    QPushButton* addTab(const char* icon, const QString& text, const char* testId);
    void setText(int index, const QString& text);
    void setCurrent(int index);   // as if clicked, without the signal
    int current() const;
    QPushButton* tab(int index) const { return m_tabs.value(index); }
    void setTheme(const Theme& t);
    // Fill the width given (beside the book) or take only what the names need (the whole window).
    void setStretched(bool on);
    // The width it takes when there is room (it can be narrower, down to its names).
    void setUsualWidth(int px);
    // Narrow, the names alone with little room around them; the icons come back when there is room (Practice beside the
    // book, with four sections in a panel that can be 360 px wide).
    void setFitting(bool on);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

signals:
    void currentChanged(int index);

protected:
    void resizeEvent(QResizeEvent* e) override;
    void showEvent(QShowEvent* e) override;

private:
    void placePill(bool animate);
    void paintIcons();
    void fit();
    int namesWidth(int around) const;   // of all the names, each with this much beside it

    QHBoxLayout* m_lay;
    QButtonGroup* m_group;
    QWidget* m_pill;
    QPropertyAnimation* m_slide;
    QList<QPushButton*> m_tabs;
    QList<QByteArray> m_icons;
    int m_usualWidth = 0;
    bool m_fitting = false, m_tight = false;
    Theme m_theme = Theme::midnight();
};
