// The reading screen: header (back to the library, title and chapter, contents, text and layout, one or two pages,
// themes, the Notebook, Practice, full screen), the contents panel, the pages, a panel on the right (the Notebook,
// English alongside or the practice workspace), the progress footer, Back after a jump, and footnote pop-ups.
#pragma once

#include "DictionaryPopup.h"
#include "HeadButtons.h"
#include "PageView.h"
#include "Theme.h"

#include "core/position/Position.h"
#include "core/services/KindleApply.h"
#include "core/services/WordLog.h"
#include "core/translate/Translation.h"

#include <QDateTime>
#include <QJsonValue>
#include <QHash>
#include <QList>
#include <QLocale>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <vector>

class AppearancePanel;
class FooterBar;
class NotePopup;
class QLabel;
class QPushButton;
class QToolButton;
class TocPanel;
class NotebookPanel;
class BilingualPanel;
class PracticePanel;
class PracticeView;
class SearchPanel;
class TranslationPopup;
class DictionaryPopup;
class QMenu;
class QTextToSpeech;
struct Settings;

namespace core {
struct KindlePlan;
class OfflineTranslator;
class OfflineDictionary;
class BookEngine;
class Library;
class TranslationService;
class WordLog;
class Annotations;
struct SearchHit;
struct TranslationResult;
struct WordPlace;
class ReadingLog;
struct SavedPosition;
}

class ReaderView : public QWidget {
    Q_OBJECT
public:
    ReaderView(core::BookEngine* engine, core::Library* library, Settings& settings, QWidget* parent = nullptr);
    ~ReaderView() override;

    void showBook(int bookId, const core::Position& start);
    void closeBook();            // saves the position
    void applyReadingOptions();  // the appearance in effect for this book (All Books, its language, the book)
    Appearance effectiveAppearance() const;
    // A change from the Aa panel or a command, written to the panel's current scope.
    void changeAppearance(const QString& key, const QJsonValue& value);
    AppearancePanel* appearancePanel() const { return m_panel; }
    void showAppearancePanel();
    // Text size and margins by a step (0: back to the default), with a short notice on the page.
    void stepTextSize(int delta);
    void stepMargins(int delta);
    QString languageCode() const;   // "es" for "es-ES"; empty when the book doesn't say
    QString languageName() const;   // "Spanish"
    void setSettingsNotKept(bool on);
    void setInteractive(bool on);   // off: never opens the browser or a menu (tests, screenshots)
    void setTheme(const Theme& t);
    void updateThemeDots();

    PageView* pages() const { return m_pages; }
    TocPanel* contents() const { return m_toc; }
    FooterBar* footer() const { return m_footer; }
    NotePopup* notePopup() const { return m_note; }
    bool contentsVisible() const;
    void setContentsVisible(bool on);
    bool isSettled() const;      // the book, its index and the current page are ready

    // Navigation
    void jumpTo(const core::Position& p);   // remembers where it came from (Back)
    bool canGoBack() const { return !m_history.empty(); }
    void goBack();
    void forgetHistory();   // no Back (the screenshot mode's own jumps aren't the reader's)
    void nextChapter();
    void previousChapter();
    QString goToPageOrPercent(const QString& text);   // empty on success, else a message for the user
    void setFullScreenIcon(bool fullScreen);
    bool closePopups();   // the translation, the Dictionary card or a note, when one is open (Esc with nothing selected)

    // Translation of the selection (the pop-up), and the right-click menu on the page.
    void setTranslator(core::TranslationService* service);
    void setWordLog(core::WordLog* log) { m_words = log; }
    void setOfflineTranslator(core::OfflineTranslator* t) { m_offlineTranslator = t; }
    // The offline dictionaries the Dictionary card reads (definitions first, then translating ones).
    void setDictionaries(const QList<core::OfflineDictionary*>& d) { m_dictionaries = d; }
    int bookId() const { return m_bookId; }
    // Sync brought a newer place in this book from another device: a chip at the top of the page offers it ("Go to
    // Page 52, Read on Galaxy"); nothing moves on its own. Hidden when the place is the one showing.
    void offerSyncedPosition(const core::SavedPosition& p, const QString& device);
    // A place moved to and not saved yet (it is saved shortly after each move) is saved now.
    void savePendingPlace();
    // The app is back after a while away: as if the book was opened again, a later place read on another device
    // meanwhile is gone to when the sync brings it (offerSyncedPosition), not only offered.
    void cameBack();
    QPushButton* syncChip() const { return m_syncChip; }
    // How long the chip stays before it fades away (the owner's request, 2026-11-30).
    static constexpr int kSyncChipMs = 12000;
    void setSyncChipMsForTests(int ms) { m_syncChipMs = ms; }
    // The other place Sync's placeToOpen names (the place read, or this computer's own): Back to Page … goes there.
    void offerReturn(const core::SavedPosition& p);
    void openedAtJump() { m_turnsHere = 0; }   // opened at a page jumped to: not read there yet
    void setBookTitle(const QString& title);   // Edit Details… changed the open book's title
    // Pages turned forward since the last jump: a place counts as read (and goes to the other devices) after two, or
    // at once when a highlight, note or bookmark is made on it (readHere).
    static constexpr int kTurnsToRead = 2;
    int turnsHere() const { return m_turnsHere; }
    // `at`: where on the screen shown it was made. The place read is then that point, not the screen's start: a
    // computer's screen holds several of a phone's, so the screen's start sent the phone back to where the screen
    // began, or nowhere (the owner's report, 2026-12-13: read a screen on the computer, bookmarked its end, and the
    // phone "doesn't go to the most recent page"). A look-up (lookedUpAt) moves that point too, on a page being read.
    // Anything done with the page's words counts (the owner's rule, 2026-12-13: "if I interact with a page at all ...
    // if I select a word, that's an indication that I'm actually reading that page"): a word or passage selected, looked
    // up, highlighted, a note or a bookmark. The place only ever moves on in the book (Library::savePosition).
    void readHere(const core::Position& at = {-1, 0});
    core::Position readTo() const { return m_readTo; }
    // Leaving the book (for the library, another book, or the app closing) on a page nothing was done on and that has
    // no bookmark: Leave a Bookmark on This Page? (the owner's request, 2026-12-13). Not on the page the book opened
    // at, nor when Settings > Reading has it off. Asked in a message box (tests answer with
    // setLeaveBookmarkAnswerForTests; without an answer nothing is asked there).
    enum class LeaveChoice { NoBookmark, Bookmark };
    bool wouldAskToLeaveBookmark() const;
    void askToLeaveBookmark();
    void setLeaveBookmarkAnswerForTests(std::function<LeaveChoice()> answer) { m_leaveAnswerForTests = std::move(answer); }
    int leaveBookmarkQuestions() const { return m_leaveQuestions; }
    class QMessageBox* leaveBookmarkQuestion();
    // Set My Place Here (the owner's request, 2026-12-17; "My" is the owner's exception to the no-pronouns label
    // rule): the page shown (or the selected word on it, from the
    // right-click menu) is the place in the book from now on, here and on the other devices, also when it is behind
    // the furthest place read (Library::setPlaceHere). Moving the place back is asked first (the owner's choice: "Ask
    // only when going back"); tests answer with setPlaceAnswerForTests, and without an answer nothing is asked there
    // and the place stays. True when the place was set.
    bool setPlaceHere(bool atSelection = false);
    void setPlaceAnswerForTests(std::function<bool()> answer) { m_placeAnswerForTests = std::move(answer); }
    int setPlaceQuestions() const { return m_placeQuestions; }
    // That question (the caller owns it): `from` the page of the place now, `to` the page it moves back to.
    class QMessageBox* setPlaceQuestion(const QString& from, const QString& to);

    // Highlights, notes, bookmarks (phase 4).
    void setAnnotations(core::Annotations* a) { m_notes = a; }
    // Kindle highlights (see core/services/KindleImport.h) into the open book: highlights with their notes, words
    // for the Word List (also those this edition words differently, at about their place), bookmarks, and the
    // Kindle reading place. Anything already there is skipped, so importing twice adds nothing. (The rules are
    // shared with the phone: core/services/KindleApply.h.)
    using KindleOptions = core::KindleOptions;
    using KindleResult = core::KindleResult;
    KindleResult importKindle(const core::KindlePlan& plan, const KindleOptions& options);
    // The highlight's id; an existing one changes color. `chosen`: picked by the reader (it moves to the front of the
    // dots), not the yellow a note gets.
    int highlightSelection(const QString& color, bool chosen = true);
    bool removeHighlightAtSelection();
    // Any highlight taken away: its word's entry for that place goes from the Word List with it (the word itself only
    // when that was its last place), said for a moment with Undo, which brings both back.
    void removeAnnotation(int id);
    bool undoHighlightRemoval();
    QPushButton* undoChip() const { return m_undoChip; }
    int highlightAtSelection() const;              // the highlight the selection is in, 0 when none
    int addNoteToSelection(const QString& note);   // highlights it (yellow) when it isn't yet
    void setNote(int annotationId, const QString& note);
    void editNote(int annotationId);               // asks for the text (interactive only)
    bool toggleBookmark();
    // A bookmark on the selected word (its first word), or off again when it has one. Returns its id (0 when removed).
    int toggleWordBookmark();
    // After a new bookmark, when the book has others: remove the one added last before it, all of them, or keep
    // them (asked in a message box; tests answer with setBookmarkAnswerForTests, given how many there are).
    enum class BookmarkChoice { Keep, RemovePrevious, RemoveAll };
    void setBookmarkAnswerForTests(std::function<BookmarkChoice(int earlier)> answer) { m_bookmarkAnswerForTests = std::move(answer); }
    // The page turn animation and the arrows at the sides, from the settings (both the page and the Text and
    // Layout panel).
    void applyPageTurnSettings();
    // That question (the caller owns it; pictures show it without running it).
    class QMessageBox* bookmarkQuestion(int earlier, const QString& where);
    int wordBookmarkAtSelection() const;                         // true when the page is bookmarked now
    bool pageIsBookmarked() const;
    void goToAnnotation(int annotationId);
    bool exportNotebook(const QString& path, QString* error);
    NotebookPanel* notebook() const { return m_notebook; }
    bool notebookVisible() const;
    void setNotebookVisible(bool on);
    void refreshAnnotations();

private:
    core::TranslationResult m_lastLookupResult;   // the last word or passage looked up (a highlight of it keeps its meaning)
    core::TranslationRequest m_lastRequest;       // the last lookup asked (Translate With asks another engine the same)
    QList<EngineChoice> m_cardEngines;            // Translate With of the word card about to show
    // The lookup's answers, by engine: Translate With goes back to one without asking again (the owner's requests,
    // 2026-11-28 and 2026-12-28).
    struct LookupAnswer {
        core::TranslationResult result;
        QString why;
    };
    QHash<QString, LookupAnswer> m_answers;
    QString m_shownEngine;            // whose answer shows
    QString m_askingEngine;           // the engine chosen in Translate With, while it is asked (empty: a usual lookup)
    int m_failedLookupId = 0;         // the lookup that didn't come back (Retry and Go Back stop what's left of it)
    QString m_retryEngine;            // and the engine it was asked of by name
    int m_loggedWord = 0;             // the Word List's entry of this lookup: another engine's answer goes to the same one
    void showFailedLookup(int id, const QString& why, bool timedOut, const QString& engine);
    void forgetAnswers();
    core::TranslationRequest requestForSelection();
    QList<EngineChoice> engineChoices(const QString& answeredBy) const;
    static QString engineLabel(const QString& provider);
    void askAgain(const core::TranslationRequest& r);   // the pop-up waiting, and the question on its way
    void showLookupAnswer(const core::TranslationResult& r, const QString& why);
    void offerToRemoveEarlierBookmarks(int newId);
    std::function<BookmarkChoice(int)> m_bookmarkAnswerForTests;

public:

    // The bilingual view: the English of the paragraphs on the screen, in a panel on the right.
    bool bilingualVisible() const;
    // Show English Alongside is a work in progress for now (the owner's decision, 2026-12-20: it asks Gemini once for
    // every page shown, too much for the free plan, "but I would like to do it in the future"): its panel never shows,
    // nothing is asked for it, and its command only says so. Its code stays, and the tests switch it on to keep it
    // working for the day it comes back.
    static bool alongsideReady() { return s_alongsideReady; }
    static void setAlongsideReadyForTests(bool on) { s_alongsideReady = on; }

private:
    static inline bool s_alongsideReady = false;

public:
    void setBilingualVisible(bool on);
    void refreshBilingual();
    BilingualPanel* bilingualPanel() const { return m_bilingual; }

    // The practice workspace on the right (Ctrl+P or the Practice button): flashcards and the words of this page,
    // this book or all books, beside the page. One panel on the right at a time.
    void setPracticeView(PracticeView* view);
    PracticePanel* practicePanel() const { return m_practicePanel; }
    // The practice panel over the whole page area (its Maximize button), or back beside the page.
    void setPracticeMaximized(bool on);
    bool practiceMaximized() const { return m_practiceMaximized; }
    bool practiceVisible() const;
    // Lock the Page While Practicing on and the practice panel open: page turns (wheel, keys, clicks, Next Page) do
    // nothing but show lockChip(); jumps still move the book.
    bool pageLocked() const;
    QPushButton* lockChip() const { return m_lockChip; }
    // The lock in the top bar, left of Search, while Practice is open (the owner's request, 2026-12-18): a closed lock
    // in the accent color while the page is locked, an open one while it turns; a click switches Lock the Page While
    // Practicing (the same option as in Settings > Reading).
    class QToolButton* lockButton() const { return m_lockButton; }
    void updateLockButton();
    void setPracticeVisible(bool on);
    // The practice panel back to its usual width (View > Default Practice Panel Width, or its edge double-clicked).
    void resetPracticeWidth();
    // Two pages side by side, or one (the header's button): the Columns setting, Two or One.
    void toggleTwoPages();

    // Search This Book.
    SearchPanel* searchPanel() const { return m_search; }
    void openSearch(const QString& query = QString());
    void closeSearch();
    void goToSearchHit(int index);
    TranslationPopup* translationPopup() const { return m_translate; }
    DictionaryPopup* dictionaryPopup() const { return m_dictCard; }
    // Dictionary (right-click): the selected word's whole entry, as a dictionary card.
    void showDictionary();
    // A word's translation, shown as the Dictionary card (the owner's request, 2026-11-25): the side in the reader's
    // language (nothing in the book's language but the headwords) and, for a book in another language, the side in
    // the book's language behind Flip. For the lookup started last (the picture program: for the selection).
    void showWordCard(const core::TranslationResult& r);
    void showWordCardForSelection(const core::TranslationResult& r, bool dictionaryFirst);
    // The pop-ups' Highlight button: the looked-up words highlighted in the color used last, or not any more.
    void toggleLookupHighlight();
    void updateLookupHighlight();
    void translateSelection(bool dictionaryFirst = false);
    // Explain This Sentence: the selection's sentence in English with notes on its grammar and idioms.
    void explainSelection();
    // Use Gemini Only for Explain This Sentence is on (and Gemini is): other lookups don't go to Gemini.
    bool geminiForExplainOnly() const;
    // Translate With (the pop-ups' buttons): the last word or passage looked up, asked of this engine alone, or its
    // answer again when it has answered. Gemini too, also while it is kept for explanations.
    void askEngine(const QString& provider);
    // Stop while a question is on its way (the owner's request, 2026-12-16): it ends; after Translate With, the answer
    // from before shows again, saying so. A question that didn't come back (a chosen engine's, or any lookup past its
    // time): Retry, or Go Back to the answer before it.
    void stopLookup();
    void retryLookup();
    void backToFirstAnswer(const QString& notice);
    QMenu* buildSelectionMenu();          // the menu for the current selection (the caller shows or deletes it)
    void searchWeb(bool wikipedia);
    QString lastOpenedUrl() const { return m_lastUrl; }   // tests: the browser is never opened when not interactive
    bool bookIsOffline() const;
    void setBookOffline(bool on);
    // Pages right to left (manga): as the book says, unless chosen by hand for this book (kept in the settings).
    bool pagesRightToLeft() const;
    void setPagesRightToLeft(bool on);

signals:
    void speakingChanged(bool speaking);   // the voice that reads words aloud
    void rightPanelOpened();   // the Notebook, English alongside or the practice workspace (one panel on the right)
    void libraryRequested();
    void latestBookmarkRequested();   // the header's Go to Latest Bookmark
    void fullScreenRequested();
    void imageRequested(const QString& path);
    void settingsLinkClicked();
    void themeChosen(const QString& key);
    void appearanceChanged();      // the All Books values changed (the settings file needs saving)
    void moreThemesRequested(const QPoint& windowPos);   // below-right corner of the button, window coordinates
    void translationSettingsRequested();
    void wordLogged();
    void wordSaved(int wordId);   // a word saved to the word log (or a new place of one): defined in context soon
    void recentlyDeletedRequested();   // the Notebook's Recently Deleted
    void placeSaved();   // a new place read or jumped to was saved (the other devices get it soon)

protected:
    void resizeEvent(QResizeEvent*) override;

private:
    void onPositionChanged(const core::Position& p, bool byTurn);
    void onIndexReady();
    void updateHeaderAndFooter();
    void onLink(const LinkClick& link, const QPoint& globalPos);
    void savePosition();
    void placeBackChip();
    QString chapterTitleAt(const core::Position& p) const;
    void onTranslated(int id, const core::TranslationResult& r, const QString& why);
    core::WordPlace wordPlace(int spine, int start, int end, const QString& sentence) const;
    // A new highlight of a word or short phrase joins the word log (no lookup); returns the word's id or 0.
    int markHighlightedWord(const QString& text, int spine, int start, int end, const QString& sentence);
    QList<QLocale> speechLocales();

public:
    void speak(const QString& text, const QString& language);
    // Settings > Audio > Read Words Aloud When Translated (on at first): a word looked up is read aloud. True when said.
    bool readWordAloud(const QString& text, const QString& language = QString());
    // Read aloud when this computer has a voice for the language, quietly nothing otherwise (a flashcard's word read
    // by itself: Read Words Aloud on the Cards).
    void speakIfPossible(const QString& text, const QString& language);
    // Read Aloud (the selection's right-click menu and a command): the selected words in the book's language. A
    // missing voice is said in a notice on the page instead.
    void readSelectionAloud();
    void stopReadingAloud();
    bool isReadingAloud() const;
    QString lastReadAloud() const { return m_lastReadAloud; }   // tests: what was handed to the speech engine
    // Why the word can't be read aloud in `language` (no voice for it, no speech engine), empty when it can.
    QString speechProblem(const QString& language, bool* canOpenSettings = nullptr);
    void setSpeechLocalesForTests(const QList<QLocale>& locales) { m_speechLocalesForTests = locales; }
    // The voices installed on this computer (Settings > Audio lists them by language).
    struct SpeechVoice {
        QString name;
        QLocale locale;
    };
    QList<SpeechVoice> speechVoices();
    void setSpeechVoicesForTests(const QList<SpeechVoice>& voices) { m_speechVoicesForTests = voices; }
    // The voice chosen in Settings > Audio for a language ("es", "en-US"); empty: the system's choice.
    QString chosenVoice(const QString& language) const;
    // Plays a short sentence in the language with the chosen voice, speed and volume. Why it can't, or empty.
    QString playVoiceSample(const QString& language);
    // Tests: what the last speech asked the engine for (also when the engine isn't started).
    struct SpokenWith {
        QString text, language, voice;
        double rate = 0, volume = 1;
    };
    SpokenWith lastSpoken() const { return m_lastSpoken; }
    // Reading statistics: the clock (milliseconds) reading time is measured with (tests use their own).
    void setReadingClockForTests(std::function<qint64()> clock) { m_readingClock = std::move(clock); }
    void flushReading();   // writes the reading time and pages counted so far

    // The paragraphs on screen, from the top of the screen (English alongside translates these).
    struct ParagraphRef {
        int spine = -1, start = 0;
        QString text;
    };
    QList<ParagraphRef> visibleParagraphs() const;

private:
    QString paragraphKey(const QString& text) const;
    void makeRoom(bool right, int width);   // closes the other side's panel when both won't fit beside the page
    // The panels beside the page, their widths dragged at their inner edge and kept (`kept`: its setting).
    static constexpr int kPanelLeast = 220;
    int otherPanelsWidth(const QWidget* except) const;
    int clampPanelWidth(QWidget* panel, int wanted) const;
    int practiceRoom(int wanted) const;   // the practice panel's width that fits beside the page now
    void addPanelEdge(QWidget* panel, int Settings::*kept, bool onLeft, const char* testId);
    void resetPanelWidth(QWidget* panel, int Settings::*kept);
    void onBilingualTranslated(int id, const core::TranslationResult& r, const QString& why);
    BilingualPanel* m_bilingual = nullptr;
    QTimer m_bilingualTimer;
    QHash<int, QStringList> m_bilingualAsked;   // requests on their way: id -> paragraphs asked

    qint64 readingNow() const;
    void creditReading(bool forwardTurn, int chars);
    std::function<qint64()> m_readingClock;
    std::unique_ptr<core::ReadingLog> m_readingLog;
    qint64 m_readingMark = 0, m_pendingReadMs = 0, m_pendingChars = 0;
    int m_pendingPages = 0;

private:
    std::optional<QList<QLocale>> m_speechLocalesForTests;
    std::optional<QList<SpeechVoice>> m_speechVoicesForTests;
    SpokenWith m_lastSpoken;

    core::BookEngine* m_engine;
    core::Library* m_library;
    Settings& m_settings;
    Theme m_theme = Theme::midnight();
    int m_bookId = 0;
    bool m_interactive = true;

    QToolButton* m_libraryButton;
    QLabel* m_title;
    QLabel* m_subtitle;
    QPushButton* m_notKept;
    QToolButton* m_tocButton;
    QToolButton* m_fullButton;
    QWidget* m_themeDots;
    QToolButton* m_aaButton;
    AppearancePanel* m_panel;
    QTimer m_lookTimer;
    TocPanel* m_toc;
    PageView* m_pages;
    FooterBar* m_footer;
    QPushButton* m_backChip;
    QPushButton* m_syncChip = nullptr;
    QPushButton* m_lockChip = nullptr;
    QToolButton* m_lockButton = nullptr;
    QTimer m_lockChipTimer;
    QPushButton* m_undoChip = nullptr;
    QTimer m_undoChipTimer;
    core::WordLog::Unhighlighted m_unhighlighted;   // what the highlight removed last took from the Word List
    void unhighlighted(const core::Annotation& highlight, const QString& uid);
    class QGraphicsOpacityEffect* m_syncChipOpacity = nullptr;
    class QPropertyAnimation* m_syncChipFade = nullptr;
    QString m_syncOffered;   // the place offered last (its page), not offered again
    int m_syncChipMs = kSyncChipMs;
    core::Position m_syncTarget{-1, 0};
    core::Position m_savedAt{-1, 0};   // the place saved last (or opened at)
    core::Position m_readTo{-1, 0};    // how far the reading got on the screen shown (readHere), until another screen
    bool readFurther(const core::Position& at);
    bool m_didSomethingHere = false;   // a word selected, looked up or marked on the screen shown
    std::function<LeaveChoice()> m_leaveAnswerForTests;
    std::function<bool()> m_placeAnswerForTests;
    int m_placeQuestions = 0;
    int m_leaveQuestions = 0;
    core::Position m_openedAt{-1, 0};  // the place the book opened at
    bool m_movedSinceOpen = false;     // a page turned or another place since: a later place arriving is offered, not gone to
    NotePopup* m_note;
    TranslationPopup* m_translate;
    DictionaryPopup* m_dictCard;
    bool showDictionaryCardFor(const QString& text, const QString& language, const QRect& anchor);
    void forgetCardTrail();
    QList<core::OfflineDictionary*> m_dictionaries;
    core::TranslationService* m_translator = nullptr;
    core::WordLog* m_words = nullptr;
    int m_lookupSpine = -1, m_lookupStart = 0, m_lookupEnd = 0;
    QRect m_lookupAnchor;   // where the looked-up words are on the page (the card opens beside them)
    QString m_lookupText;
    QString m_lookupSentence;
    bool m_lookupIsWord = false;
    core::OfflineTranslator* m_offlineTranslator = nullptr;
    int m_lookupId = 0;
    bool m_dictionaryFirst = false;
    bool m_keepPopup = false;   // clearing the selection for a highlight leaves the translation open
    void clearSelectionKeepingPopup();
    core::TranslationRequest::Kind m_lookupKind = core::TranslationRequest::Kind::Lookup;
    QString m_lastUrl;
    QTextToSpeech* m_speech = nullptr;
    void startSpeech();
    QString m_lastReadAloud;
    core::Annotations* m_notes = nullptr;
    NotebookPanel* m_notebook;
    SearchPanel* m_search;
    QToolButton* m_searchButton;
    QToolButton* m_bookmarkButton;
    QToolButton* m_latestBookmarkButton;
    QToolButton* m_notebookButton;
    QToolButton* m_spreadButton;
    QToolButton* m_practiceButton;
    PracticePanel* m_practicePanel = nullptr;
    class QHBoxLayout* m_body = nullptr;   // the panels and the page, side by side
    void placePractice();                  // on the page's left or right (Settings::practiceOnLeft)
    bool m_practiceMaximized = false;        // the panel over the whole page area (its Maximize button)
    void updatePracticePage();   // the pages showing, for the workspace's This Page
    void syncSpreadButton();
    int m_searchId = 0;

    std::vector<core::Position> m_history;
    QTimer m_saveTimer;
    QElapsedTimer m_sinceTurn;
    core::Position m_lastShown;
    int m_lastScreenChars = 0;
    int m_turnsHere = 0;
};
