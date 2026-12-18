// The Dictionary card (right-click > Dictionary): a word's whole dictionary entry in the colors and type of the page,
// laid out like a printed dictionary (as in Kindle's): the dictionary's name, the headword and its pronunciation,
// its forms and origin, then each part of speech (I., II., ...) with numbered senses, their labels and examples.
// Below: Full Definition (the entry on Wiktionary, in the browser) and Translate (the translation pop-up). It never
// takes the keyboard focus, so the arrow keys keep turning pages.
#pragma once

#include "HeadButtons.h"
#include "Theme.h"

#include "core/translate/OfflineDictionary.h"
#include "core/translate/Translation.h"

#include <QFrame>
#include <QList>
#include <QUrl>

#include <functional>

class QLabel;
class QMenu;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

class DictionaryPopup : public QFrame {
    Q_OBJECT
public:
    explicit DictionaryPopup(QWidget* parent);
    void setTheme(const Theme& t);

    // `title`: the dictionary's name. `fullDefinition`: the entry online. `offerDefinitions`: the card comes from a
    // translating dictionary and a dictionary of definitions can be downloaded (a link to Settings says so).
    void showCard(const core::DictionaryCard& card, const QString& title, const QString& source, const QUrl& fullDefinition,
                  const QRect& anchor, bool offerDefinitions);
    // Two sides (the owner's request, 2026-11-23): `front` from a dictionary of definitions in the book's language,
    // `back` from a translating one (Spanish -> English). Flip, at the bottom right, turns the card over.
    struct Side {
        core::DictionaryCard card;
        QString title, source;
        QUrl fullDefinition;
        QString language;   // what the side is written in: "es", "en"
        // An empty card: what the side says instead, and whether Get Definitions… is offered there (Flip is always
        // there for a book in another language: the owner's request, 2026-11-25).
        QString missing;
        bool offerDefinitions = false;
    };
    void showSides(const Side& front, const Side& back, const QRect& anchor);
    // A lookup's card (the translation of a word): no Translate link, since it is the translation. Set before showing.
    void setTranslateLink(bool on) { m_translateLink = on; }
    // Ask Gemini: a lookup's card answered by another engine while Gemini is kept for Explain This Sentence (the
    // owner's request, 2026-11-28). Set before showing.
    void setAskGemini(bool on) { setGeminiButton(on ? GeminiButton::Ask : GeminiButton::Hidden); }
    // Ask Gemini, or after Gemini answered Show Original / Show Gemini (`original`: who gave the first answer).
    void setGeminiButton(GeminiButton mode, const QString& original = QString())
    {
        m_geminiMode = mode;
        m_geminiOriginal = original;
    }
    // Hear Pronunciation: the word and its language (the book's), for the speaker button.
    void setSpeech(const QString& text, const QString& language);
    void showSpeechProblem(const QString& text, bool canOpenSettings);

    // The card for a translation that came without one (an answer kept before cards existed, the Word List, an
    // engine that left it out): made from its meaning, other meanings, part of speech and dictionary form;
    // `bookSide`: from its definition in the book's language (`bookLanguage`) instead.
    static core::DictionaryCard cardFromResult(const core::TranslationResult& r, bool bookSide, const QString& bookLanguage);
    bool hasTwoSides() const { return m_twoSides; }
    bool showingFront() const { return m_front; }
    void flipSide();
    const core::DictionaryCard& card() const { return m_card; }
    QString html() const { return m_html; }
    QUrl fullDefinitionUrl() const { return m_url; }

    // The card as rich text (tests read it; the label shows it).
    static QString toHtml(const core::DictionaryCard& card, const Theme& theme);
    // Highlight (beside Translate): the word in the color used last; Remove Highlight once it is.
    void setHighlight(bool available, bool highlighted, const QColor& color);
    // The size dragged at its edges or corner (the owner's request, 2026-12-10): the width it takes, and the height it
    // takes at most (a shorter entry: shorter; a longer one scrolls). Empty: fitted to the entry, as before. Kept for
    // every later card (the reader saves it).
    void setChosenSize(const QSize& s);
    QSize chosenSize() const { return m_chosen; }
    class PopupGrips* grips() const { return m_grips; }

    // A word of the entry looked up (a double-click on it, or right-click > Look Up; the owner's request, 2026-12-15): its
    // card, in the language of the side showing, shown by the owner's finder (its error, or empty when shown); the card
    // before is kept, and Back to … (goBack) shows it again. A word no dictionary has: the error under the title, the
    // card as it was.
    using WordFinder = std::function<QString(const QString& word, const QString& language, const QRect& anchor)>;
    void setWordFinder(WordFinder f) { m_finder = std::move(f); }
    bool lookUpWord(const QString& word, const QString& language);
    void goBack();
    void clearTrail();   // a new word from the page: no Back
    int trailSize() const { return int(m_trail.size()); }
    QString language() const;   // what the side showing is written in
    QRect anchorRect() const { return m_anchor; }
    QString headword() const;   // the entry's word (what Back to … names)
    struct Snapshot {
        bool twoSides = false, front = true;
        Side sides[2];
        Side single;
        QString speakText, speakLanguage, back, geminiOriginal;
        bool translateLink = true;
        GeminiButton gemini = GeminiButton::Hidden;
    };
    Snapshot snapshot() const;
    void restore(const Snapshot& s);
    void setBack(const QString& word);   // empty: no Back
    QString backWord() const { return m_backWord; }
    void showNotice(const QString& text);   // a line under the title (a word no dictionary has)
    QString notice() const;
    void lookUpBodySelection();             // the entry's selected words (tests: after selecting them)
    QLabel* body() const { return m_body; }
    QMenu* bodyMenu();                      // the entry's right-click menu (Look Up, Copy); it deletes itself
    // A right-click at `at` (the entry's coordinates), as on the page: inside the selection the menu is for it;
    // elsewhere the word there is selected first. Returns the menu (not shown yet).
    QMenu* menuAt(const QPoint& at);

signals:
    void wordLookedUp(const QString& word, const QString& language);   // its card shows now
    void cameBack(bool toFirst);                                       // Back; toFirst: the card the trail began with
    void sizeChosen(const QSize& size);   // dragged to this size; empty: the automatic size again (a double-click)
    void translateRequested();
    void askGeminiRequested();
    void highlightRequested();
    void fullDefinitionRequested(const QUrl& url);
    void settingsRequested();
    void speakRequested(const QString& text, const QString& language);
    void speechSettingsRequested();
    void voiceOptionsShown();   // the read-aloud settings opened (beside the speaker): show them for the book's language

public:
    // The read-aloud settings, opened by the button beside the speaker (the owner's request, 2026-12-06).
    void setVoiceOptions(QWidget* options);
    class QToolButton* voiceButton() const { return m_voiceButton; }

protected:
    void wheelEvent(QWheelEvent* e) override;   // scrolls the card; never turns the page behind (keepPopupWheel)

private:
    void place();
    void showSide(const Side& s);
    QSize m_chosen;   // see setChosenSize
    QRect m_held;     // dragged while showing: kept as it is until the next card
    class PopupGrips* m_grips;

    bool m_twoSides = false, m_front = true;
    Side m_sides[2];
    Side m_single;   // showCard's card, for snapshot()
    QPushButton* m_back = nullptr;
    QString m_backWord;
    WordFinder m_finder;
    QList<Snapshot> m_trail;
    QPushButton* m_flip;

    Theme m_theme = Theme::midnight();
    core::DictionaryCard m_card;
    QString m_html;
    QUrl m_url;
    QRect m_anchor;

    QVBoxLayout* m_lay;
    QLabel* m_title;
    QScrollArea* m_scroll;
    QLabel* m_body;
    QPushButton* m_full;
    QPushButton* m_translate;
    QPushButton* m_askGemini;
    QPushButton* m_highlight;
    class HeadButtons* m_headButtons;
    class QHBoxLayout* m_head;
    class QHBoxLayout* m_belowHead;
    QPushButton* m_getDefinitions;
    QLabel* m_source;
    class QToolButton* m_speak;
    class QToolButton* m_voiceButton;
    QWidget* m_voiceOptions = nullptr;
    QLabel* m_speechNote;
    QPushButton* m_speechSettings;
    QString m_speakText, m_speakLanguage;
    bool m_translateLink = true;
    GeminiButton m_geminiMode = GeminiButton::Hidden;
    QString m_geminiOriginal;
};
