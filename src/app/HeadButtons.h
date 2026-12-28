// The pop-ups' button at the top right, beside Hear Pronunciation: Highlight (small, an icon at the left); and the row
// of engines under a translation (Translate With: Dictionary, Gemini, …).
#pragma once

#include <QList>
#include <QWidget>

#include <functional>

class QHBoxLayout;
class QPushButton;

class HeadButtons : public QWidget
{
public:
    HeadButtons();

    // A button in the look of Highlight (small, an icon at the left).
    static QPushButton* button(const QString& text, const char* testId);
    void add(QPushButton* b);

    // In the top row (`head`, at `at`) when the title's need plus these buttons fit in `available`; else on a line of
    // their own below it (`below`, at its right). Shown only while one of the buttons is.
    void fit(QHBoxLayout* head, int at, QHBoxLayout* below, int titleNeed, int available);
    bool isBelow() const { return m_below; }

private:
    QHBoxLayout* m_row;
    bool m_below = false;
};

// An engine that can translate what a pop-up shows: its name in the translation service, its label, and whether the
// answer showing is its.
struct EngineChoice {
    QString key;        // "dictionary", "gemini", "lmstudio", "offline"
    QString provider;
    QString label;
    bool current = false;
};

// Translate With: a button for each engine, the one whose answer shows filled (the owner's request, 2026-12-28: "If I
// translate a word with a dictionary and I have it open, then I want a button to use the LLM or Gemini instead"; the
// layout they chose from the previews). On as many lines as the pop-up's width needs.
class EngineRow : public QWidget
{
public:
    explicit EngineRow(const QByteArray& testPrefix);   // "tp" -> tpEngine-gemini, …
    // Shown only when there is another engine than the one showing.
    void setEngines(const QList<EngineChoice>& engines);
    QList<EngineChoice> engines() const { return m_engines; }
    std::function<void(const QString& provider)> chosen;

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return arrange(w, false); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    int arrange(int w, bool move) const;
    QByteArray m_prefix;
    QList<EngineChoice> m_engines;
    class QLabel* m_title;
    QList<QPushButton*> m_buttons;
};
