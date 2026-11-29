// The pop-ups' buttons at the top right, beside Hear Pronunciation: Ask Gemini and Highlight, in one look (the owner's
// request, 2026-11-28: Ask Gemini "like the highlight button", with an icon, next to it).
#pragma once

#include <QWidget>

class QHBoxLayout;
class QPushButton;

// The Ask Gemini button's states. After Gemini answered, the same button turns the answer back to the first one
// (Show Original) and to Gemini's again (Show Gemini), without asking again (the owner's request, 2026-11-28).
enum class GeminiButton { Hidden, Ask, ShowOriginal, ShowGemini };

class HeadButtons : public QWidget
{
public:
    HeadButtons();

    // A button in the look of Highlight (small, an icon at the left).
    static QPushButton* button(const QString& text, const char* testId);
    // The Ask Gemini button in `mode`; `original`: who gave the first answer (for the tooltip); `fg`: the icons' color.
    static void setGemini(QPushButton* b, GeminiButton mode, const QString& original, const QColor& fg);
    void add(QPushButton* b);

    // In the top row (`head`, at `at`) when the title's need plus these buttons fit in `available`; else on a line of
    // their own below it (`below`, at its right). Shown only while one of the buttons is.
    void fit(QHBoxLayout* head, int at, QHBoxLayout* below, int titleNeed, int available);
    bool isBelow() const { return m_below; }

private:
    QHBoxLayout* m_row;
    bool m_below = false;
};
