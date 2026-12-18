// The translation pop-up next to the selection: "Translating…" while a lookup runs, then a passage's translation (a
// single word's answer is shown as the Dictionary card instead), an explanation, or why nothing answered. Copy,
// Highlight and Hear Pronunciation, and where the answer came from. It never takes the keyboard focus, so the arrow
// keys keep turning pages.
#pragma once

#include "HeadButtons.h"
#include "Theme.h"

#include "core/translate/LanguagePacks.h"
#include "core/translate/Translation.h"

#include <QElapsedTimer>
#include <QFrame>

#include <functional>

class QLabel;
class QPushButton;
class QToolButton;
class QVBoxLayout;

class TranslationPopup : public QFrame {
    Q_OBJECT
public:
    explicit TranslationPopup(QWidget* parent);
    void setTheme(const Theme& t);

    // `anchor`: the selection's rectangle in the parent's coordinates. `language`: the book's language code.
    void showLoading(const QString& text, const QString& language, const QRect& anchor);
    // "Asking Gemini…", then the seconds it has waited, and after a while that Google is slow (the owner's report,
    // 2026-12-09: a busy model keeps a question about 35 s before answering; the pop-up has to show it's still on).
    void showAsking(const QString& provider);
    QString askingText() const;   // what the line says now (tests)
    void setAskingClockForTests(std::function<qint64()> elapsedMs) { m_askingClock = std::move(elapsedMs); }
    // With a definition in the book's language, for a book in another language: two sides, one all in the reader's
    // language (the meaning, other meanings, the note), one all in the book's (the definition). `dictionaryFirst`
    // (right-click > Dictionary) starts on the book's side, else the reader's. Flip turns it over; Copy, Flip and
    // Highlight are in the reader's language on both sides.
    void showResult(const core::TranslationResult& r, bool dictionaryFirst = false);
    bool hasTwoSides() const { return m_twoSides; }
    bool showingBookSide() const { return m_twoSides && m_bookSide; }
    void flipSide();
    // The reader's own language (English for now: the translations are English).
    static QString readerLanguage() { return core::languages::readerLanguage(); }   // Settings > General > Your Language
    void showNothing(const QString& why);
    // A question that didn't come back (too slow, or Google couldn't answer): `title` ("Gemini didn't answer in
    // time."), why, Retry, and Go Back when there was an answer before.
    void showFailed(const QString& title, const QString& why, bool canGoBack);
    // A line under the word (above the answer): "Gemini was stopped. The earlier answer:".
    void showNotice(const QString& text);
    // Explain This Sentence: the sentence in English, then the notes on how it works.
    void showExplanation(const core::TranslationResult& r);
    // Hear Pronunciation can't read this language: why, and (Windows) a button to the system's speech settings.
    void showSpeechProblem(const QString& text, bool canOpenSettings);
    const core::TranslationResult& result() const { return m_result; }
    bool isLoading() const { return m_loading; }
    // The Highlight button beside Copy (the owner's request, 2026-11-23): highlights the looked-up words in the
    // color used last, without the right-click menu; Remove Highlight once they are. Hidden when `available` is off
    // (no book's words: an explanation).
    void setHighlight(bool available, bool highlighted, const QColor& color);
    // Ask Gemini, beside Highlight: the answer came from another engine while Gemini is kept for Explain This Sentence
    // (the owner's request, 2026-11-28). Set after showing an answer (or why there is none); hidden by the next lookup.
    void setAskGemini(bool on) { setGeminiButton(on ? GeminiButton::Ask : GeminiButton::Hidden); }
    // The same button after Gemini answered: Show Original / Show Gemini (`original`: who gave the first answer).
    void setGeminiButton(GeminiButton mode, const QString& original = QString());
    // The size dragged at its edges or corner (the owner's request, 2026-12-10: "I want to be able to resize the
    // translation box"): the width it takes, and the height it takes at most (a shorter answer: shorter; a longer one
    // scrolls). Empty: fitted to the answer, as before. Kept for every later lookup (the reader saves it).
    void setChosenSize(const QSize& s);
    QSize chosenSize() const { return m_chosen; }
    class PopupGrips* grips() const { return m_grips; }

signals:
    void sizeChosen(const QSize& size);   // dragged to this size; empty: the automatic size again (a double-click)
    void settingsRequested();
    void askGeminiRequested();
    void stopRequested();            // Stop while a question is on its way
    void retryRequested();           // Retry after a question that didn't come back
    void goBackRequested();          // Go Back to the answer before it
    void closedWhileAsking();        // closed (Esc, a click elsewhere) while a question was on its way
    void highlightRequested();
    void speakRequested(const QString& text, const QString& language);
    void speechSettingsRequested();
    void voiceOptionsShown();   // the read-aloud settings opened (beside the speaker): show them for the book's language

public:
    // The read-aloud settings, opened by the button beside the speaker (the owner's request, 2026-12-06).
    void setVoiceOptions(QWidget* options);
    QToolButton* voiceButton() const { return m_voiceButton; }

protected:
    void wheelEvent(QWheelEvent* e) override;   // scrolls the answer; never turns the page behind (keepPopupWheel)
    void hideEvent(QHideEvent* e) override;     // closed while asking: closedWhileAsking()

private:
    void applySide();
    QString copyText() const;
    void setHead(const QString& word, const QString& detail);
    void place();
    int naturalHeight(int w);   // at this width, with all of the answer showing
    QLabel* label(const char* testId, const char* object = nullptr);
    QSize m_chosen;                // see setChosenSize
    QRect m_held;                  // dragged while showing: kept as it is until the next lookup
    class PopupGrips* m_grips;
    class QScrollArea* m_scroll;   // the answer's part (it scrolls when the pop-up is shorter than it)
    QWidget* m_body;
    QVBoxLayout* m_bodyLay;

    Theme m_theme = Theme::midnight();
    QString m_text, m_language;
    QRect m_anchor;
    core::TranslationResult m_result;
    bool m_loading = false;
    QString m_askingProvider;
    QElapsedTimer m_askingSince;
    class QTimer* m_askingTick = nullptr;
    std::function<qint64()> m_askingClock;
    void updateAsking();
    bool m_twoSides = false, m_bookSide = true;
    QPushButton* m_flip;

    QLabel* m_word;
    QLabel* m_detail;
    QToolButton* m_speak;
    QToolButton* m_voiceButton;
    QWidget* m_voiceOptions = nullptr;
    QLabel* m_speechNote;
    QPushButton* m_speechSettings;
    QLabel* m_translation;
    QLabel* m_alternatives;
    QLabel* m_note;
    QFrame* m_rule;
    QLabel* m_definitionTitle;
    QLabel* m_definition;
    QPushButton* m_copy;
    QPushButton* m_highlight;
    bool m_canHighlight = false;
    QPushButton* m_settings;
    QPushButton* m_askGemini;
    QPushButton* m_stop = nullptr;     // beside "Asking …" while a question is on its way
    QPushButton* m_retry = nullptr;    // after a question that didn't come back
    QPushButton* m_goBack = nullptr;
    class HeadButtons* m_headButtons;
    class QHBoxLayout* m_head;
    class QHBoxLayout* m_belowHead;
    QLabel* m_source;
    QVBoxLayout* m_lay;
};
