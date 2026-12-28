// Practice: flashcards made from the word log, with spaced repetition (FSRS).
// - Start page: what to practise (all books or one, which directions, passages, starred only) and how (flip the
//   card or type the answer, the sentence on the front, new words per day), with today's counts.
// - A session: one card at a time. Show Answer (Space) or type and Check (Enter), then Again / Hard / Good / Easy
//   (1-4), each with when the card comes back. Cards answered Again come back in the same session.
// - A highlighted word with no meaning yet is practised from the book's language only; its card has a Look Up
//   Meaning button (the only lookup Practice ever makes, and only when pressed).
// - Word List: every word looked up or highlighted, searchable; change the meaning (typed, or one an engine gives),
//   find the missing meanings, star, start over, delete, show it in the book, export for Anki.
// - Compact (the practice workspace beside the page while reading): no Back button or heading, narrower layouts,
//   the open book chosen in Words From and the Word List, and This Page in the Word List (the words looked up or
//   highlighted on the pages showing).
#pragma once

#include "MeaningDialog.h"
#include "Theme.h"
#include "VoiceOptions.h"

#include "core/practice/Scheduler.h"
#include "core/practice/Session.h"
#include "core/services/WordLog.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QPointer>
#include <QSet>
#include <QWidget>

#include <functional>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;
struct Settings;

namespace core {
class MeaningFinder;
class OfflineDictionary;
class TranslationService;
struct TranslationResult;
}

class PracticeView : public QWidget {
    Q_OBJECT
public:
    enum Page { StartPage = 0, CardPage = 1, DonePage = 2, ListPage = 3, TranslatePage = 4, SpeakPage = 5 };

    PracticeView(core::WordLog* log, Settings& settings, QWidget* parent = nullptr);
    void setTheme(const Theme& t);
    void setInteractive(bool on) { m_interactive = on; }
    void setClock(std::function<QDateTime()> now) { m_now = std::move(now); }   // tests
    // For the Look Up Meaning button on a card whose word has no meaning yet (a highlighted word).
    void setTranslator(core::TranslationService* service);
    void lookUpMeaning();

    // Add Missing Highlights (the owner's choice, 2026-12-18): the highlighted words that never joined the Word List
    // (Add Highlighted Words to the Word List was off), listed first and asked; the library is copied before anything
    // changes, and Undo takes them away again. Shown under the Word List's count while there are any.
    // The owner's choice, 2026-12-18: the list grouped by book, a check box on each book and each word, all ticked.
    int missingHighlightCount();
    void recountMissingHighlights();                    // counted again now (the dictionaries opened)
    int addMissingHighlights();                         // how many words were added (0: none, or not asked yes)
    int undoAddedHighlights();
    class QDialog* missingHighlightsDialog(const QList<core::WordLog::MissingHighlight>& list);
    static QList<int> chosenMissingHighlights(class QDialog* d);   // the list's indexes still ticked
    // Tests: answers the dialog (it may untick words first); true is Add.
    void setMissingHighlightsAnswerForTests(std::function<bool(class QDialog*)> answer) { m_missingAnswerForTests = std::move(answer); }
    QString highlightsUndoFile() const { return m_highlightsUndo; }

    void showStart();           // refreshes counts
    // Practice shown again (Ctrl+P, the library's Practice Words, the Practice tab; the owner's request, 2026-12-09:
    // closing the flashcards or going to the Word List and back keeps the place): the card left, as it was, unless the
    // practice menu was showing then; else the start page.
    void showPractice();
    void showList();
    void showTranslate();       // Translate: type or paste, the translation beside it (TranslateTool.h)
    class TranslateTool* translateTool() const { return m_translateTool; }
    void showSpeak();           // Speak: practice saying the book's language aloud (SpeakTool.h)
    class SpeakTool* speakTool() const { return m_speakTool; }
    class SegmentedTabs* sections() const { return m_tabs; }
    Page page() const;

    // The practice workspace while reading.
    void setCompact(bool on);
    int narrowest() const;   // the least width the start page fits in (it scrolls up and down only)
    bool isCompact() const { return m_compact; }
    // Compact but with room (the panel maximized over the page): the Word List's other columns and Export too.
    void setWide(bool on);
    // The book being read (0: none): chosen in Words From and the Word List the next time either is shown.
    void setOpenBook(int bookId, const QString& title);
    // The pages showing now (one spine item, offsets start..end), for This Page in the Word List.
    void setPageRange(int spine, int start, int end);
    // After words were added or the page turned: the start page's counts or the Word List again (never during a
    // session).
    void refresh();
    // The Word List's choice: kThisPage, 0 (All Books) or a book id.
    static constexpr int kThisPage = -1;
    void setListBook(int choice);
    int listBook() const;
    QStringList listWords() const;   // the words the Word List shows (tests)
    // The Word List is one list that scrolls on (the owner's request, 2026-12-13: "I would rather it be infinite
    // scroll"; numbered pages before): its rows are made kListChunk at a time, the next ones as the scrolling nears the
    // end. How many words it has, how many rows are made, and scrolling to the end of those (tests).
    static constexpr int kListChunk = 200;
    int listWordCount() const { return int(m_listEntries.size()); }
    int listRowsMade() const;
    void scrollListToEnd();
    // The Word List's order (a Settings::wordListSort key: "meaning", "meaning-za" and so on); kept in the settings.
    void setListSort(const QString& key);
    QString listSort() const;
    // The Word List's column widths back to their defaults, for the room it has now (its headings' right-click).
    void resetListColumns();
    // A word's right-click menu in the Word List (Go to Word, Change Meaning); the caller owns it (tests).
    class QMenu* wordMenuForRow(int row);
    // A word's meanings to choose from (its Meaning cell's "+N ▾" button, and right-click > Meanings): the one shown
    // ticked; another chosen becomes the one shown. The caller owns it (tests). The button's place in a row's cell
    // (empty when the word has no other meanings), and the row whose button was last clicked (-1: none).
    class QMenu* meaningsMenuForRow(int row);
    QRect meaningsButtonRect(int row) const { return chipRect(row, 1); }
    int meaningsShownRow() const { return m_meaningsShownRow; }
    // The same button in the Page cell (the owner's request, 2026-12-10): every place the word was looked up in, in
    // every book, one chosen opens its book there (the Book cell had one too, for a while that day: "book dropdown
    // doesnt need to be there"). The caller owns the menu (tests). A button's place in a row's cell (column 1 Meaning,
    // 3 Page; empty when that cell has none), and the column of the one last clicked (its row: meaningsShownRow).
    class QMenu* placesMenuForRow(int row);
    QRect chipRect(int row, int column) const;
    int chipShownColumn() const { return m_chipShownColumn; }
    // Decks (the owner's request, 2026-12-10: "highlight words from my word list ... and make a flashcard set out of it,
    // so I can study custom words ... a card deck which I can either save or just use temporarily"): the words selected
    // in the Word List practised on their own now (Words From: "Words Chosen (N)", Save as Deck… keeps them), or added
    // to a deck (core::WordLog::decks), which Words From and the Word List's book box then list ("Deck: Verbs (12)").
    // The Word List's Decks button and right-click menu; a deck shown in the Word List can be renamed, deleted, or have
    // words taken out. Names are asked in a dialog (tests: setDeckNameForTests).
    static constexpr int kChosenWords = -2;    // a box's choice: the words chosen for practice
    static constexpr int kDeckBase = -1000;    // a box's choice: a deck, as kDeckBase - its id
    QList<int> selectedWordIds() const;        // the Word List's selected words, in its order
    void practiceWords(const QList<int>& ids);
    void practiceDeck(int deckId);
    class QMenu* decksMenu();                  // the Decks button's menu; the caller owns it (tests)
    void addSelectedToDeck(int deckId);        // 0: a new deck, named first
    void removeSelectedFromDeck();
    void renameShownDeck();
    void deleteShownDeck();
    void saveChosenAsDeck();
    int shownDeck() const;                     // the deck the Word List shows (0: none)
    void showDeckInList(int deckId);
    QList<int> chosenWords() const { return m_chosenWords; }
    // A click on the flashcard page (the owner's request, 2026-12-10): left of the card the card before, right of it the
    // next one, on the card (the middle) turned over. Where a point of the card page falls.
    enum class CardZone { Previous, Turn, Next };
    CardZone cardZoneAt(const QPoint& inPage) const;
    QWidget* cardPage() const { return m_cardPage; }   // tests: where a click lands
    void setDeckNameForTests(const QString& name) { m_testDeckName = name; }
    // Change Meaning (right-click, the meanings' list, a double-click on the meaning, or Find a Meaning in an empty
    // Meaning cell; the owner's request, 2026-12-08): type a meaning or take one an engine gives (MeaningDialog.h).
    // Returns the dialog, open (tests answer it); null when the row has no word.
    class MeaningDialog* changeMeaning(int row);
    class MeaningDialog* meaningDialog() const { return m_meaningDialog; }
    // Word Details (right-click > Word Details…; the owner's request, 2026-12-11): everything about one word on one page
    // (WordDetailsDialog.h). One window, showing the word asked for last.
    class WordDetailsDialog* showWordDetails(int wordId);
    class WordDetailsDialog* wordDetails() const;
    // Find Missing Meanings: each word with no meaning looked up as a lookup would be, one at a time (the line under
    // the Word List's count says how far it got; Stop ends it).
    void findMissingMeanings();
    void stopFindingMeanings();
    core::MeaningFinder* meaningFinder() const { return m_finder; }
    QString findMeaningsText() const;   // that line (tests)
    // Dictionary (a word's right-click in the Word List, the owner's request, 2026-11-28): the word's card, as the
    // reader's Dictionary shows it: the book's language and the reader's (Flip), from the offline dictionaries, or
    // made from the meaning saved with it.
    void setDictionaries(const QList<core::OfflineDictionary*>& d) { m_dictionaries = d; }
    void showDictionaryForRow(int row);
    class DictionaryPopup* dictionaryPopup() const { return m_dictCard; }
    // The full window's button back to the book, with Practice beside it: shown when there is a book to go back to.
    void setCanShowBesideBook(bool on);

    // Session (also driven by tests)
    bool startSession(bool starredOnly = false);   // false when there is nothing to practise
    // Restart (the card's page; the owner's request, 2026-12-15): from the first card again, every card of the words
    // chosen or the starred ones only. The menu it opens (it greys out Starred Cards Only when none is).
    bool restartSession(bool starredOnly);
    class QMenu* restartMenu(QWidget* parent);
    QPushButton* restartButton() const { return m_restart; }
    // On the card: Hear Pronunciation and the star (the owner's request, 2026-12-15).
    void hearCard();
    // The computer's voices, for the card's read-aloud settings (the reader's own list).
    void setVoices(std::function<QList<VoiceOptions::Voice>()> voices) { m_voices = std::move(voices); }
    class QToolButton* cardVoiceButton() const { return m_cardVoice; }
    void starCard();
    // The card's text (Card Text: a font and a size, in %) and its size dragged at its edges (kept; 0: the usual size).
    void applyCardText();
    void applyCardSize();
    void setCardSize(const QSize& size, bool keep);
    QSize cardSize() const;
    // A card too tall for the page shown smaller (the owner's report, 2026-12-16, on the phone: a long side had to be
    // scrolled): every text on it scaled down together until the card page needs no scrolling, to half the size
    // chosen at most. cardTextFit: the factor now (1: as chosen); cardPageScrolls: the page still taller than its room.
    void fitCardText();
    double cardTextFit() const { return m_cardFit; }
    bool cardPageScrolls() const;
    class PopupGrips* cardGrips() const { return m_cardGrips; }
    class QFrame* cardFrame() const { return m_cardFrame; }
    void revealAnswer();
    void checkTyped();          // type mode: compares and suggests a rating
    void rate(core::practice::Rating r);   // records a rating (the scheduler's tests); the screen has no rating any more
    void nextCard();                       // the next card, nothing rated
    void previousCard();                   // the card before
    void turnBack();                       // the front again (a second click on the card)
    void endSession();
    // A session under way (a card showing, or left for the Word List, the book or the practice menu).
    bool inSession() const { return m_card.id != 0; }
    // Practice Menu (the card's page; the owner's request, 2026-12-09): the start page, the session kept; its Continue
    // Practice goes back to the same card, Start Practice begins again.
    void showPracticeMenu();
    void continueSession();
    // Show Beside the Book: the session goes on in the workspace beside the page, at the same card and side.
    void takeSessionFrom(PracticeView* other);
    // The card turning over and the next card coming (the owner's request, 2026-12-09): animated as Practice's
    // Animations say (styles, durations and a motion as the page turns have; None: at once). Never in tests unless
    // asked for; the layer drawing it (tests).
    void setAnimationsForTests(bool on) { m_animateInTests = on; }
    QWidget* cardTurnLayer() const;
    int remaining() const { return int(m_queue.size()); }
    const core::PracticeCard& current() const { return m_card; }
    QString frontText() const;
    QString backText() const;
    QString lastCheck() const;   // the typed-answer verdict shown
    core::practice::Rating suggestedRating() const { return m_suggested; }

    bool exportTo(const QString& path, QString* error);

    // Labels of the directions for the most common language in the log ("Spanish → English").
    QString directionLabel(const QString& direction) const;

signals:
    void contextRequested();      // Redefine in Context… (the main window's ContextDialog)
    void wordsChanged();          // words added or taken away here (Add Missing Highlights, its Undo): the other Practice too
    void wordSaved(int wordId);   // a word added from the Translate tool: defined in context soon
    void backRequested();
    void besideBookRequested();   // the full window's Show Beside the Book
    void showInBookRequested(int bookId, const QString& cfi, int spine, int start, int end);
    void settingsChanged();
    void speakRequested(const QString& text, const QString& language);   // the dictionary card's Hear Pronunciation
    // A card's word read aloud by itself (Read Words Aloud on the Cards): quietly nothing without a voice for it.
    void readAloudRequested(const QString& text, const QString& language);
    void translationSettingsRequested();                                 // its Get Definitions…
    void cardGoneThrough();        // Next Card: one more flashcard practised today (the statistics count them)

protected:
    void keyPressEvent(QKeyEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QWidget* buildStart();
    QWidget* buildCard();
    QWidget* buildDone();
    QWidget* buildList();
    core::WordLog::Filter filter() const;
    static bool tooFewWords(const core::WordLog::Filter& f);   // a deck or the words chosen, of fewer than two words
    void refreshCounts();
    void fillList();
    void showCard();
    void displayCard();     // m_card's front (showCard takes the next card first)
    void showBack();        // the answer, at once (revealAnswer animates it)
    void showFront();       // the front again, at once (turnBack animates it)
    void dropSession();     // the session gone without the Done page (taken beside the book)
    void resumeCard();      // the card page again, as left
    // `change` done with the card's place animated from before it to after it (a style from PageTurn.h, `direction`
    // 1 forward, -1 back), or at once when the style is None, the card page isn't showing or in tests.
    void animateCard(const QString& style, int ms, int direction, const std::function<void()>& change);
    void settleCardLayout();
    void loadAnimationOptions();
    void saveAnimationOptions();
    class CardTurnLayer* m_cardTurn = nullptr;
    bool m_animateInTests = false;
    bool m_atMenu = false;   // Practice Menu chosen during a session: shown again instead of the card
    QPushButton* m_continue = nullptr;
    QComboBox* m_flipStyle = nullptr;
    QComboBox* m_nextStyle = nullptr;
    QComboBox* m_cardMotion = nullptr;
    class QSlider* m_flipMs = nullptr;
    class QSlider* m_nextMs = nullptr;
    QLabel* m_flipMsValue = nullptr;
    QLabel* m_nextMsValue = nullptr;
    void updateRateButtons();
    QDateTime now() const { return m_now ? m_now() : QDateTime::currentDateTimeUtc(); }
    QStringList acceptedAnswers() const;
    QString languageName() const;
    QTreeWidgetItem* currentListItem() const;
    void goToWord(QTreeWidgetItem* it);
    void starSelected();
    void startOverSelected();
    void deleteSelected();
    void buildListRows(int first, int count);   // rows for these words: from 0 the list anew, further on added
    void showListRows();                          // the list made (again) when it changed
    void loadMoreListRows();                      // the next kListChunk rows
    bool m_listFromTop = true;                    // made again from the top (another search, book or order)
    void sortListEntries();                       // m_listEntries in the order chosen
    bool listIsWide() const;                      // the full window, or the panel maximized
    void fitListColumns();                        // the kept widths, or the meaning filling the rest
    bool listColumnsKept() const;                 // widths dragged for this room
    QList<int> wideColumnWidths(int room) const;  // with room: each column for its entries, the rest shared
    QList<int> naturalColumnWidths() const;       // each column for the entries listed (word, meaning, book capped)
    mutable QList<int> m_naturalWidths;           // naturalColumnWidths(), until the list or its font changes
    mutable QString m_naturalFont;
    bool m_fittingColumns = false;
    QComboBox* m_listSort = nullptr;                    // the order (each once)
    class QToolButton* m_listSortDirection = nullptr;   // its direction: up (ascending) or down
    void showListSort();                                // both on the order in the settings
    QList<core::WordEntry> m_listEntries;   // every word the Word List has (search and book applied), in order
    bool m_listDirty = true;                 // the rows showing need making again
    QSet<int> m_keepSelected;                // word ids selected again when the rows are made again
    int m_keepCurrent = 0;
    class QMenu* wordMenu(QTreeWidgetItem* it);
    class QMenu* meaningsMenu(QTreeWidgetItem* it, QWidget* parent);
    class QMenu* placesMenu(QTreeWidgetItem* it, QWidget* parent, bool tickShown);
    QTreeWidgetItem* chipAt(const QPoint& at, int* column) const;   // a Meaning, Book or Page cell's "+N ▾" button
    QTreeWidgetItem* findMeaningAt(const QPoint& at) const;   // an empty Meaning cell (its Find a Meaning…)
    int m_meaningsShownRow = -1, m_chipShownColumn = -1;
    class QMenu* addToDeckMenu(QWidget* parent);
    QList<class QPushButton*> m_listButtons;           // under the Word List, in their order
    class QHBoxLayout* m_buttonRows[2] = {};
    void placeListButtons();                           // one line, or (beside the book) two
    void cardClicked(const QPoint& global);            // see cardZoneAt
    QString askDeckName(const QString& title, const QString& current);
    int newDeck(const QString& title);         // asked for a name; 0: cancelled
    void refreshDeckChoices();
    QList<int> m_chosenWords;                  // Practice Selected Words
    QString m_testDeckName;
    QString m_deckNote;                        // said once after the count (Added to Verbs (12).)
    class QPushButton* m_saveChosen = nullptr;
    class MeaningDialog* openMeaningDialog(QTreeWidgetItem* it);
    class MeaningDialog* openMeaningDialogFor(int wordId, QWidget* over = nullptr);   // over: the window it opens over
    QPointer<class MeaningDialog> m_meaningDialog;
    QPointer<class WordDetailsDialog> m_details;
    core::MeaningFinder* m_finder = nullptr;
    QLabel* m_findMeanings = nullptr;   // under the count: how many have no meaning, Find Meanings, the progress
    QString m_foundText;                // the last run's result, shown until the next run
    // Add Missing Highlights: how many highlighted words aren't in the Word List (-1: not counted yet; counted again
    // after kMissingRecountMs), the last run's line (with Undo) and its undo file.
    int m_missingHighlights = -1;
    QElapsedTimer m_missingCounted;
    QString m_highlightsText;
    QString m_highlightsUndo;
    std::function<bool(class QDialog*)> m_missingAnswerForTests;
    void updateFindMeanings();
    void showDictionary(QTreeWidgetItem* it);
    QList<core::OfflineDictionary*> m_dictionaries;
    class DictionaryPopup* m_dictCard = nullptr;
    class QToolButton* m_beside = nullptr;
    bool m_canShowBeside = false;

    void showMeaningOnCard();
    void fillBookChoices(QComboBox* box, bool thisPage);

    bool m_compact = false;
    bool m_wide = false;
    void applyListColumns();
    int m_openBook = 0;
    QString m_openTitle;
    int m_pageSpine = -1, m_pageStart = 0, m_pageEnd = 0;
    QWidget* m_startCol = nullptr;
    class QHBoxLayout* m_startOuter = nullptr;
    QLabel* m_startTitle = nullptr;
    QFrame* m_cardFrame = nullptr;
    QPushButton* m_exportButton = nullptr;

    core::WordLog* m_log;
    core::TranslationService* m_translator = nullptr;
    int m_lookupId = 0;
    Settings& m_settings;
    Theme m_theme = Theme::midnight();
    bool m_interactive = true;
    std::function<QDateTime()> m_now;
    core::practice::Scheduler m_scheduler;

    QToolButton* m_back;
    QLabel* m_heading;
    class SegmentedTabs* m_tabs;
    QPushButton* m_tabPractice;
    QPushButton* m_tabList;
    QPushButton* m_tabTranslate;
    QPushButton* m_tabSpeak;
    class TranslateTool* m_translateTool;
    class SpeakTool* m_speakTool;
    QStackedWidget* m_pages;

    // Start
    QLabel* m_counts;
    QLabel* m_empty;
    QComboBox* m_book;
    // The page's sections (What to Practice, Cards, Advanced): framed, folding, dragged into any order (FoldCards.h; the
    // redesign the owner signed off on 2026-12-16).
    class CardColumn* m_startCards = nullptr;
    class QBoxLayout* m_startHead = nullptr;   // the title beside Start Practice; above it beside the book
    QList<class QGridLayout*> m_startGrids;    // the sections' grids (their names' column is narrower beside the book)
    // Show First: the book's language (the card "recognize") or the reader's ("recall"); under it, what that asks.
    class SegmentedTabs* m_showFirst = nullptr;
    QLabel* m_showFirstHint = nullptr;
    void showFirstHint();
    QCheckBox* m_starred;
    // How (the owner's request, 2026-12-10: "this menu is really confusing and I think it has too many options"): two
    // short choices beside Order instead of two long check boxes. What joins the Word List is in Settings now.
    class SegmentedTabs* m_answerBy;   // turn the card over (0), or type the answer (1)
    QComboBox* m_cardFront;     // "word" alone, or the word in its "sentence"
    QCheckBox* m_readCards = nullptr;   // Read Words Aloud on the Cards
    QLabel* m_readCardsHint = nullptr;
    QComboBox* m_order;
    QPushButton* m_start;
    QLabel* m_startHint;

    // Card
    QLabel* m_progress;
    QLabel* m_direction;
    QLabel* m_front;
    QLabel* m_frontDetail;
    QLabel* m_frontSentence;
    QLineEdit* m_answer;
    QPushButton* m_check;
    QPushButton* m_show;
    QLabel* m_verdict;
    QWidget* m_backBox;
    QLabel* m_backMain;
    QLabel* m_backDetail;
    QLabel* m_backSentence;
    QLabel* m_backSource;
    QPushButton* m_lookUp;
    QWidget* m_rateRow;                       // Previous Card, Show Answer (the front), Next Card
    QPushButton* m_previousCard = nullptr;
    QPushButton* m_nextCard = nullptr;
    QWidget* m_cardPage = nullptr;            // the card's page: a click on its empty space turns the card too
    class QToolButton* m_cardHear = nullptr;
    // The card's read-aloud settings, opened by the button beside the speaker (as the translation pop-up's).
    class QToolButton* m_cardVoice = nullptr;
    class VoiceOptions* m_cardVoiceOptions = nullptr;
    std::function<QList<VoiceOptions::Voice>()> m_voices;
    int m_readAloudCard = 0;   // the card whose word was read aloud by itself (once a card)
    void readCardAloud();
    class QToolButton* m_cardStar = nullptr;
    QPushButton* m_restart = nullptr;
    class QComboBox* m_cardFont = nullptr;
    class QSlider* m_cardTextSize = nullptr;
    QLabel* m_cardTextSizeValue = nullptr;
    class PopupGrips* m_cardGrips = nullptr;
    bool m_cardResizing = false;
    QSize m_cardResizeFrom;
    bool m_frontIsLong = false;
    double m_cardFit = 1.0;
    bool m_fitting = false;
    bool m_fitQueued = false;
    class QScrollArea* m_cardScroll = nullptr;
    int cardPageNeeds() const;
    void updateCardStar();
    core::practice::SentenceMark sentenceMark() const;
    QList<QLabel*> m_cardLabels;              // the card's texts: a click on one (not a drag to select) turns it
    QPoint m_cardPress;
    void turnCard();                          // the answer shown, or the front again
    void sizeCardButtons();                   // Previous Card, Show Answer and Next Card one width
    void placeCardButtons(bool compact);      // one row, or (beside the book) Show Answer above the other two
    QList<core::PracticeCard> m_seen;          // the cards gone past this session (Previous Card)

    // Done
    QLabel* m_doneText;

    // List
    QLineEdit* m_search;
    QComboBox* m_listBook = nullptr;
    QTreeWidget* m_list = nullptr;
    QLabel* m_listCount;

    // Session state
    QList<core::PracticeCard> m_queue;
    core::PracticeCard m_card;
    core::WordEntry m_word;
    bool m_revealed = false;
    QString m_verdictText;
    core::practice::Rating m_suggested = core::practice::Rating::Good;
    int m_done = 0;
    int m_ratings[5] = {0, 0, 0, 0, 0};
};
