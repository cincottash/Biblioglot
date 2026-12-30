// What the touch app's screens work with: the library (adding books from the phone, opening them), the open book
// and its position, word lookups (Gemini, the Word List, the offline dictionaries) that join the word log as on
// the desktop, and the settings (text size, margins, theme, Gemini key, the dictionary download).
#pragma once

#include "PhoneAudiobooks.h"
#include "app/Settings.h"
#include "app/Theme.h"
#include "core/layout/PageRenderer.h"
#include "core/services/BookInsides.h"
#include "core/services/BookSearch.h"
#include "core/services/Dashboard.h"
#include "core/services/WordLog.h"
#include "core/practice/Session.h"
#include "core/position/Position.h"
#include "core/translate/ContextMeanings.h"
#include "core/translate/Translation.h"

#include <QAbstractListModel>
#include <QColor>
#include <QImage>
#include <QLocale>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QElapsedTimer>
#include <QTimer>
#include <QUrl>
#include <QMargins>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <vector>

class BookPage;
class QNetworkAccessManager;
class QTextToSpeech;

namespace core {
class BookEngine;
class BookFiles;
class ContextMeanings;
struct LibraryBook;
class DictionaryDownload;
class GeminiProvider;
class LmStudioProvider;
class MeaningChoices;
class MeaningFinder;
class Importer;
class Annotations;
class Library;
class LibrarySearch;
class ReadingLog;
struct KindlePlan;
class OfflineDictionary;
class OfflineTranslator;
class SavedWords;
class TranslationService;
class WordLog;
struct ImportedBook;
class SyncController;
namespace google {
class AccessTokens;
class DesktopSignIn;
class DriveAppFolder;
}
namespace sync {
struct MergeResult;
}
}

// The library's books as the library screen shows them (the desktop's rules): the filter (all, reading,
// finished, notstarted, lang:es, collection:3), a search of titles and authors (case and accents ignored), and the
// order (recent, title, author, language, progress, added, custom).
class BookListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { IdRole = Qt::UserRole + 1, TitleRole, AuthorRole, ProgressRole, HasCoverRole, LanguageRole, PageRole,
                FinishedRole, MissingRole, PageCountRole, OnDriveRole };
    explicit BookListModel(core::Library* library, QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void refresh();
    void setView(const QString& filter, const QString& search, const QString& sort);
    QString filter() const { return m_filter; }
    QString search() const { return m_search; }
    QString sort() const { return m_sort; }
    void setReversed(bool on) { if (on != m_reversed) { m_reversed = on; refresh(); } }   // Z to A, oldest first...
    // The Custom sort: each book's place (Settings::customRanks); books not placed first, the newest first.
    void setCustomRanks(const QHash<int, int>& ranks) { m_ranks = ranks; refresh(); }
    QList<int> allInOrder() const;   // every book's id (filter and search aside), in the order chosen
    // Sync's book files: books only on Google Drive are listed too while `show` says so, with `label` ("On Google
    // Drive · 12 MB", "Downloading… 40%") where the others show their progress.
    void setDriveBooks(std::function<bool()> show, std::function<QString(const core::LibraryBook&)> label)
    {
        m_showDrive = std::move(show);
        m_driveLabel = std::move(label);
    }
    void setDriveLabel(int bookId, const QString& label);   // one book's label, without listing them all again

private:
    core::Library* m_library;
    QString m_filter = QStringLiteral("all"), m_search, m_sort = QStringLiteral("recent");
    bool m_reversed = false;
    QHash<int, int> m_ranks;
    std::function<bool()> m_showDrive;
    std::function<QString(const core::LibraryBook&)> m_driveLabel;
    void sortBooks(QList<core::LibraryBook>& books) const;
    struct Row {
        int id = 0;
        QString title, author, language, page, pageCount;
        double progress = 0;
        bool hasCover = false, finished = false, missing = false;
        QString onDrive;
    };
    QList<Row> m_rows;
};

class MobileApp : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("The app object is given to QML by main().")
    Q_PROPERTY(QAbstractItemModel* books READ books CONSTANT)
    Q_PROPERTY(int bookCount READ bookCount NOTIFY booksChanged)
    // The library screen (as on the desktop): the filter ("all", "reading", "finished", "notstarted", "lang:es",
    // "collection:3"), the search, the order, covers or a list; the filters to choose from {key, name, count, group};
    // Continue Reading {id, title, page, percent} (empty when there is no book to go on with).
    Q_PROPERTY(QString libraryFilter READ libraryFilter WRITE setLibraryFilter NOTIFY libraryChanged)
    Q_PROPERTY(QString librarySearch READ librarySearch WRITE setLibrarySearch NOTIFY libraryChanged)
    Q_PROPERTY(QString librarySort READ librarySort WRITE setLibrarySort NOTIFY libraryChanged)
    // The sort the other way round (the button beside Sort, as on the desktop; the owner's request, 2026-12-07), and
    // what it says ("A to Z", "Newest First"...).
    Q_PROPERTY(bool librarySortReversed READ librarySortReversed WRITE setLibrarySortReversed NOTIFY libraryChanged)
    Q_PROPERTY(QString librarySortOrder READ librarySortOrder NOTIFY libraryChanged)
    Q_PROPERTY(bool libraryList READ libraryList WRITE setLibraryList NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList libraryFilters READ libraryFilters NOTIFY libraryChanged)
    Q_PROPERTY(QVariantMap continueReading READ continueReading NOTIFY libraryChanged)
    Q_PROPERTY(int shownBookCount READ shownBookCount NOTIFY libraryChanged)
    // Your language (as on the desktop, Settings > General): the app's text and the language of every answer,
    // English or Spanish. showWelcome: the first start's welcome (the language and the dictionaries) is due.
    Q_PROPERTY(QString readerLanguage READ readerLanguage WRITE setReaderLanguage NOTIFY languageChanged)
    Q_PROPERTY(bool showWelcome READ showWelcome NOTIFY languageChanged)
    // Import Highlights: {title, from, summary [lines], warning, options [{key, label, on, enabled, visible}],
    // mismatches [lines], result} (empty when closed).
    Q_PROPERTY(QVariantMap highlightImport READ highlightImport NOTIFY highlightImportChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)
    Q_PROPERTY(bool messageUndo READ messageUndo NOTIFY messageChanged)   // the message has an Undo button
    Q_PROPERTY(bool busy READ isBusy NOTIFY busyChanged)
    Q_PROPERTY(bool reading READ isReading NOTIFY readingChanged)
    Q_PROPERTY(QString bookTitle READ bookTitle NOTIFY readingChanged)
    Q_PROPERTY(QString chapterTitle READ chapterTitle NOTIFY locationChanged)
    Q_PROPERTY(QString pageText READ pageText NOTIFY locationChanged)
    // The time or the pages left in the chapter (tap to switch, as on the desktop).
    Q_PROPERTY(QString chapterLeft READ chapterLeft NOTIFY locationChanged)
    Q_PROPERTY(double progress READ progress NOTIFY locationChanged)
    Q_PROPERTY(QVariantMap lookup READ lookup NOTIFY lookupChanged)
    // Words > Translate (the desktop's Practice > Translate): text, from, to, loading, translation, alternatives,
    // partOfSpeech, lemma, source, provider, nothing (why there's no answer), askGemini, canAdd, added.
    Q_PROPERTY(QVariantMap translation READ translation NOTIFY typedTranslationChanged)
    // Sync (Settings > Sync): configured, signedIn, signingIn, account, running, last, problem, auto.
    Q_PROPERTY(QVariantMap sync READ syncInfo NOTIFY syncChanged)
    // A newer place in the open book from another device: text ("Go to Page 52 (Read on PC)"); empty: none.
    Q_PROPERTY(QVariantMap syncedPlace READ syncedPlace NOTIFY syncedPlaceChanged)
    Q_PROPERTY(int textSize READ textSize WRITE setTextSize NOTIFY lookChanged)
    Q_PROPERTY(int margins READ margins WRITE setMargins NOTIFY lookChanged)
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY lookChanged)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY lookChanged)
    Q_PROPERTY(QVariantMap look READ look NOTIFY lookChanged)
    Q_PROPERTY(bool hasGeminiKey READ hasGeminiKey NOTIFY translationChanged)
    Q_PROPERTY(bool keyStoreAvailable READ keyStoreAvailable CONSTANT)
    Q_PROPERTY(QString dictionaryStatus READ dictionaryStatus NOTIFY translationChanged)
    Q_PROPERTY(bool dictionaryInstalled READ dictionaryInstalled NOTIFY translationChanged)
    Q_PROPERTY(double downloadProgress READ downloadProgress NOTIFY downloadChanged)
    // Each offline dictionary: {key, title, status, installed, downloading, progress, sizeMb, about}.
    Q_PROPERTY(QVariantList dictionaries READ dictionaries NOTIFY downloadChanged)
    // The offline translator's models, one per direction, as the dictionaries; key "es-en" or "en-es". Empty when this
    // build has no offline translator.
    Q_PROPERTY(QVariantList translatorModels READ translatorModels NOTIFY downloadChanged)
    // Every theme: {key, name, group, bg, fg, accent}.
    Q_PROPERTY(QVariantList themes READ themes CONSTANT)
    // The Dictionary card: {found, title, html, source, url, offer}; empty when closed.
    Q_PROPERTY(QVariantMap card READ card NOTIFY cardChanged)
    // Highlights, notes and bookmarks of the open book, in reading order:
    // {id, kind ("highlight"/"bookmark"), color, swatch, text, note, page, chapter}.
    Q_PROPERTY(QVariantList notebook READ notebook NOTIFY annotationsChanged)
    Q_PROPERTY(bool pageBookmarked READ pageBookmarked NOTIFY bookmarkChanged)
    Q_PROPERTY(QVariantList highlightColors READ highlightColors NOTIFY highlightColorsChanged)   // {key, swatch}, most recently used first
    // The book's contents: {title, depth, current}.
    Q_PROPERTY(QVariantList contents READ contents NOTIFY contentsChanged)
    // Search This Book: {before, match, after, page}; `searching` while it runs.
    Q_PROPERTY(QVariantList searchResults READ searchResults NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ isSearching NOTIFY searchChanged)
    Q_PROPERTY(QString searchSummary READ searchSummary NOTIFY searchChanged)
    Q_PROPERTY(QVariantList allResults READ allResults NOTIFY allSearchChanged)
    Q_PROPERTY(bool searchingAll READ isSearchingAll NOTIFY allSearchChanged)
    Q_PROPERTY(QString allSummary READ allSummary NOTIFY allSearchChanged)
    // The Word List: {id, headword, text, translation, partOfSpeech, sentence, book, page, starred, needsMeaning}.
    Q_PROPERTY(QVariantList words READ words NOTIFY wordsChanged)
    Q_PROPERTY(int wordCount READ wordCount NOTIFY wordsChanged)
    // Change Meaning's choices for the word asked about (askMeanings): {source, label, asking, meanings [..], why}, the
    // word's own meanings first (source "saved"), then each engine's.
    Q_PROPERTY(QVariantList meaningChoices READ meaningChoices NOTIFY meaningChoicesChanged)
    // Find Missing Meanings: {missing (words with no meaning), running, done, total, result (the last run's)}.
    Q_PROPERTY(QVariantMap findMeanings READ findMeanings NOTIFY findMeaningsChanged)
    Q_PROPERTY(QVariantMap contextPass READ contextPass NOTIFY contextPassChanged)
    // Practice: {active, direction, front, frontDetail, frontSentence, frontIsLong, back, backDetail, backSentence,
    // source, needsMeaning, revealed, progress, intervals [again, hard, good, easy], done, summary, dueNow, newAvailable}.
    Q_PROPERTY(QVariantMap practice READ practice NOTIFY practiceChanged)
    // The order the cards come in: random, alphabetical, newest, oldest, book (every card is practised).
    Q_PROPERTY(QString practiceOrder READ practiceOrder WRITE setPracticeOrder NOTIFY practiceChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    // The file picker's filters: every format Biblioglot opens, then all files (a picked file without a name
    // ending is recognised from its bytes).
    Q_PROPERTY(QStringList bookFilters READ bookFilters CONSTANT)
    // The open book's pages turn right to left (manga): taps and swipes are mirrored.
    Q_PROPERTY(bool rightToLeft READ rightToLeft WRITE setRightToLeft NOTIFY directionChanged)
    // Goes up once the phone's voices are known (read once, after Settings opens: reading them while it opened froze
    // the screen for 5 seconds, the owner's report of 2026-11-29). The voice lists depend on it.
    Q_PROPERTY(int voicesRevision READ voicesRevision NOTIFY voicesChanged)
    // The room the phone's status and navigation bars take (Android 15 draws apps under them).
    Q_PROPERTY(int safeTop READ safeTop NOTIFY insetsChanged)
    Q_PROPERTY(int safeBottom READ safeBottom NOTIFY insetsChanged)
    Q_PROPERTY(int safeLeft READ safeLeft NOTIFY insetsChanged)
    Q_PROPERTY(int safeRight READ safeRight NOTIFY insetsChanged)
    // The font size chosen in Android's settings (1 is the usual one), for the app's own text (Theme.qml; the owner's
    // request, 2026-12-28). The book's text has its own Text Size.
    Q_PROPERTY(double fontScale READ fontScale NOTIFY fontScaleChanged)
    // The settings the screens show and change, by name (setOption): useGemini, geminiExplainOnly, geminiModel,
    // geminiWaitSec, useDictionary, bookOffline (the open book), practiceHighlights, practiceLookups, practiceTyped,
    // practiceSentenceFront, practicePassages, practiceDirections.
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    // Speak (Practice > Speak: src/app/SpeakSession.h, the desktop's): {mode ("repeat" or "talk"), state ("ready",
    // "recording" or "asking"; of the live conversation "connecting", "listening" or "speaking"), talking, button (what the microphone does now), problem, missing (a key; empty: usable), word,
    // own (one of the app's own sentences), sentence (rich text, the unclear words marked), translation, checked, title,
    // clear, notes, canHearMe, playing, turns [{mine, text, note, translation, meaning}]}. The level of the voice on its own: it
    // changes many times a second.
    // The audiobooks: their list and the one that plays (PhoneAudiobooks.h).
    Q_PROPERTY(PhoneAudiobooks* audio READ audio CONSTANT)
    Q_PROPERTY(QVariantMap speakPractice READ speakPractice NOTIFY speakPracticeChanged)
    Q_PROPERTY(double speakLevel READ speakLevel NOTIFY speakLevelChanged)
    // Hear Pronunciation or Read Aloud is speaking (the button then stops it).
    Q_PROPERTY(bool speaking READ isSpeaking NOTIFY speakingChanged)
    // The open book's id (0: none), so a reader screen closes only its own book.
    Q_PROPERTY(int bookId READ bookId NOTIFY readingChanged)
    // After a jump (contents, notebook, search, a link, Go to Page): "Back to Page 7"; empty when there is nowhere
    // to go back to.
    Q_PROPERTY(QString backText READ backText NOTIFY historyChanged)
    // Show English Alongside (as on the desktop): the reader's language of every paragraph on the screen, under the
    // page (beside it on a tablet). alongsideText: {title ("English"), status, paragraphs [{text, english}]}.
    Q_PROPERTY(bool alongside READ alongside WRITE setAlongside NOTIFY alongsideChanged)
    Q_PROPERTY(QVariantMap alongsideText READ alongsideText NOTIFY alongsideChanged)
    // The picture tapped on the page (image://book/<n>), empty when none is shown.
    Q_PROPERTY(QString shownImage READ shownImage NOTIFY imageChanged)
public:
    MobileApp(const QString& dataFolder, QObject* parent = nullptr);
    ~MobileApp() override;
    bool isOpen() const { return m_library != nullptr; }

    QAbstractItemModel* books() const;
    int bookCount() const;
    QString message() const { return m_message; }
    bool messageUndo() const { return !m_unhighlighted.word.isEmpty(); }
    bool isBusy() const { return m_busy; }
    bool isReading() const { return m_bookId > 0; }
    QString bookTitle() const { return m_title; }
    QString chapterTitle() const { return m_chapter; }
    QString pageText() const { return m_pageText; }
    QString chapterLeft() const { return m_chapterLeft; }
    Q_INVOKABLE void toggleChapterLeft();
    double progress() const { return m_progress; }
    QVariantMap lookup() const { return m_lookup; }
    QVariantMap translation() const { return m_translation; }
    // Translate: any text, Spanish and English either way; `askGemini`: Gemini alone, even when it is kept for
    // Explain This Sentence. Empty text clears the answer.
    Q_INVOKABLE void translateText(const QString& text, const QString& from, const QString& to, bool askGemini = false);
    // Translate's engines (the owner's request, 2026-11-29): Automatic first, then each engine set up now; each has
    // key (the engine's name, "" for Automatic) and name. The choice is options.translateEngine.
    Q_INVOKABLE QVariantList translateEngines() const;
    QString engineLabel(const QString& name) const;
    Q_INVOKABLE void addTranslationToWordList();   // a word or short phrase translated into the reader's language
    Q_INVOKABLE void hearIn(const QString& text, const QString& language);

    // Speak: the screen shown and left, the two ways ("repeat", "talk"), and its buttons.
    QVariantMap speakPractice() const;
    double speakLevel() const;
    Q_INVOKABLE void openSpeak();
    Q_INVOKABLE void leaveSpeak();
    Q_INVOKABLE void setSpeakMode(const QString& mode);
    Q_INVOKABLE void speakButton();        // records; again: done
    Q_INVOKABLE void nextSpeakSentence();
    Q_INVOKABLE void hearSpeakSentence();
    Q_INVOKABLE void hearMySpeaking();     // the recording played; again: stops
    Q_INVOKABLE void hearSpeakTurn(int index);
    Q_INVOKABLE void toggleSpeakMeaning(int index);
    Q_INVOKABLE void startSpeakOver();
    class SpeakSession* speakSession() const { return m_speak; }   // tests
    PhoneAudiobooks* audio() const { return m_audio; }
    Q_INVOKABLE void hearWord(int wordId);   // a word of the Word List (or a card's), as read, in its language

    // Sync with the user's own Google Drive (the same as the desktop's): sign in (Google Play services on the phone),
    // Sync Now, and on its own when the app comes to the front or goes to the back, when a book opens or closes,
    // and every 5 minutes.
    QVariantMap syncInfo() const;
    QVariantMap syncedPlace() const { return m_syncedPlace; }
    Q_INVOKABLE void signInGoogle();
    Q_INVOKABLE void signOutGoogle();
    Q_INVOKABLE void syncNow();
    // Pull to refresh (the library pulled down and let go): the books listed again, and a sync when signed in.
    Q_INVOKABLE void refreshNow();
    Q_INVOKABLE void goToSyncedPlace();
    Q_INVOKABLE void dismissSyncedPlace();
    // Sync's guards (core/services/Sync.h): deletions from another device held back (sync.held says which), Undo Last
    // Sync (sync.undo, sync.canUndo), and Recently Deleted.
    Q_INVOKABLE void deleteHeld();
    Q_INVOKABLE void keepHeld();
    Q_INVOKABLE QString undoLastSync();   // what came back
    // Each: uid, text ("“…”" or "Bookmark: …"), note, book ("Niebla · page 12"), deleted ("Deleted 11/29/26 10:42 on
    // Galaxy S26"), color, canRestore.
    Q_INVOKABLE QVariantList recentlyDeleted() const;
    Q_INVOKABLE bool restoreDeleted(const QString& uid);
    Q_INVOKABLE int restoreAllDeleted();
    // Pages turned forward since the last jump: a place counts as read (and goes to the other devices) after two, or
    // at once when a highlight, note or bookmark is made on it (readHere).
    static constexpr int kTurnsToRead = 2;
    // `at`: where on the screen shown it was made; the place read is then that point, not the screen's start (as on
    // the desktop, ReaderView::readHere). A look-up (lookedUpAt) moves that point too, on a page being read.
    void readHere(const core::Position& at = {-1, 0});
    core::Position readTo() const { return m_readTo; }
    // Leaving the book on a page nothing was done on and that has no bookmark: Leave a Bookmark on This Page? (the
    // reader screen asks; Settings turns it off).
    Q_INVOKABLE bool wouldAskToLeaveBookmark() const;
    Q_INVOKABLE QString leaveBookmarkText() const;
    Q_INVOKABLE void leaveBookmark();
    // Set My Place Here (the owner's request, 2026-12-17; as on the desktop, ReaderView::setPlaceHere): the screen
    // shown is the place in the book from now on, here and on the other devices, also when it is behind the furthest
    // place read. placeQuestion: what it would do: "back" true when the place moves back (the reader screen asks
    // first, the owner's choice), with the pages "from" and "to" and the question's "text".
    Q_INVOKABLE QVariantMap placeQuestion();
    Q_INVOKABLE bool setPlaceHere();
    // Away this long (the app in the background, the screen off), the open book counts as opened again for a later
    // place arriving from another device: gone to, not only offered.
    static constexpr qint64 kAwayMs = 60 * 1000;
    void setAwayMsForTests(qint64 ms) { m_awayMs = ms; }
    // The sync every 5 minutes: running while the app is in front, stopped while it is away.
    bool periodicSyncOn() const { return m_syncTimer && m_syncTimer->isActive(); }
    int turnsHere() const { return m_turnsHere; }
    core::SyncController* syncController() const { return m_sync; }
    core::BookFiles* bookFiles() const { return m_bookFiles; }
    // Tests: whether the phone is on mobile data (1), on Wi-Fi (0), or as the system says (-1).
    void setMobileDataForTests(int metered) { m_meteredForTests = metered; }
    // Off Android (tests): where Sign In With Google opens Google's page.
    void setBrowserForTests(std::function<void(const QUrl&)> open) { m_openBrowser = std::move(open); }

    // Adding a book: the file is copied into the app's own folder (a phone's file picker gives access only for a
    // while), then read like on the desktop.
    Q_INVOKABLE void importBook(const QUrl& url);
    Q_INVOKABLE void openBook(int id);
    Q_INVOKABLE void closeBook();
    Q_INVOKABLE void removeBook(int id);   // from the library, and the app's copy of the file

    // The library screen.
    QString libraryFilter() const;
    void setLibraryFilter(const QString& key);
    QString librarySearch() const;
    void setLibrarySearch(const QString& text);
    QString librarySort() const { return m_settings.librarySort; }
    void setLibrarySort(const QString& key);
    bool librarySortReversed() const { return m_settings.librarySortReversed; }
    void setLibrarySortReversed(bool on);
    QString librarySortOrder() const { return Settings::librarySortOrderName(m_settings.librarySort, m_settings.librarySortReversed); }
    bool libraryList() const { return m_settings.libraryList; }
    void setLibraryList(bool on);
    QVariantList libraryFilters() const;
    QVariantMap continueReading() const;
    int shownBookCount() const;
    Q_INVOKABLE QVariantList librarySorts() const;   // {key, name}
    // The Custom sort (as on the desktop; the owner's request, 2026-12-09): the book's menu > Move Book, then a tap on the
    // book to put it in front of (or To the End: after `anchor`, the last book shown). The sort becomes Custom with
    // every other book where it was. Reset Order: back to Recently Read, the order arranged forgotten.
    Q_INVOKABLE void moveBook(int id, int anchor, bool after);
    Q_INVOKABLE void resetLibraryOrder();
    Q_INVOKABLE int lastShownBook() const;   // the id of the last book shown (To the End), 0 when none
    Q_INVOKABLE QString createCollection(const QString& name, int bookId = 0);   // empty when made, else why not
    Q_INVOKABLE QString renameCollection(int id, const QString& name);
    Q_INVOKABLE void deleteCollection(int id);          // the books stay
    Q_INVOKABLE QVariantList collectionsFor(int bookId) const;   // {id, name, has}
    Q_INVOKABLE void setInCollection(int collectionId, int bookId, bool on);
    // Add Books From Library (as on the desktop; the owner's request, 2026-12-29): the books that aren't in the collection
    // yet, from A to Z {id, title, author, hasCover}, and those picked added in one go; the library shows it then.
    Q_INVOKABLE QVariantList booksToPick(int collectionId, const QString& search, const QString& language = {}, const QString& status = {}) const;
    // Its filters: "languages" ({key: "es", name, count}) and "statuses" ("notstarted", "reading", "finished"), of the books
    // that aren't in the collection; "none" is the language of a book that names none.
    Q_INVOKABLE QVariantMap pickFilters(int collectionId) const;
    Q_INVOKABLE void addBooksToCollection(int collectionId, const QVariantList& bookIds);
    Q_INVOKABLE void setFinished(int bookId, bool finished);
    // Details: what the library knows of a book (title, author, language, progress, added, hasCover, missing); readInsides
    // looks into its file, and insidesRead follows with what was found there (language: "Spanish (Spain)", reason, description).
    Q_INVOKABLE QVariantMap bookDetails(int bookId) const;
    Q_INVOKABLE void readInsides(int bookId);
    // Edit Details…: a new title and author (false for an empty title).
    Q_INVOKABLE bool setBookDetails(int bookId, const QString& title, const QString& author);
    Q_INVOKABLE bool isFinished(int bookId) const;
    Q_INVOKABLE bool isStarted(int bookId) const;   // opened, read in, or finished: it can be marked unread
    // Mark as Unread: not finished, never opened, its place forgotten (also on the other devices); false for the book open.
    Q_INVOKABLE bool markUnread(int bookId);
    Q_INVOKABLE bool isMissing(int bookId) const;      // the book's file isn't there any more
    Q_INVOKABLE void locateBook(int bookId, const QUrl& url);   // the file picked again: copied in, the place kept

    // Import Highlights (as on the desktop): a Kindle export (Bookcision's JSON, My Clippings.txt) or a Biblioglot
    // Notebook export, into the open book. readHighlights shows what would come in (highlightImport); importHighlights
    // applies the choices (keys: highlights, equivalents, words, missingWords, missingPassages, bookmarks,
    // moveToLastRead).
    QVariantMap highlightImport() const { return m_highlightImport; }
    Q_INVOKABLE void readHighlights(const QUrl& url);
    void readHighlightsData(const QByteArray& data);   // tests
    Q_INVOKABLE void importHighlights(const QVariantMap& choices);
    Q_INVOKABLE void closeHighlightImport();
    // Notebook export (Markdown, text, CSV, TSV, JSON): through the phone's share sheet, or saved to a file.
    Q_INVOKABLE QString notebookExport(const QString& format) const;
    Q_INVOKABLE QString notebookFileName(const QString& format) const;
    Q_INVOKABLE void shareNotebook(const QString& format);
    Q_INVOKABLE void saveNotebook(const QString& format, const QUrl& url);
    QString lastShared() const { return m_lastShared; }   // tests

    QString readerLanguage() const { return m_settings.readerLanguage; }
    void setReaderLanguage(const QString& code);
    bool showWelcome() const { return !m_settings.welcomeShown && !m_quiet; }
    Q_INVOKABLE QVariantList readerLanguages() const;   // {code, name}: each in its own language ("Español")
    Q_INVOKABLE QString suggestedLanguage() const;      // the phone's own language when the app can be in it
    // The dictionaries a reader of `reader` can download: {key, title, about, sizeMb, installed, suggested}.
    Q_INVOKABLE QVariantList dictionariesFor(const QString& reader) const;
    // The welcome's answer: the language, and the dictionaries to download now (keys).
    Q_INVOKABLE void finishWelcome(const QString& reader, const QStringList& downloads);
    // The screens' text is read again when the language changes.
    void setQmlEngine(QQmlEngine* engine) { m_qml = engine; }

    // Android's Back button (the owner's rule, 2026-11-29: back a screen at a time; on the library only a second press
    // closes the app). A sheet, menu or dialog that is open takes the press first (as Qt gives it the Back key); else
    // backRequested() goes back a screen, and on the library backAtStart() decides.
    Q_INVOKABLE void handleBack();
    // Back on the library: the first press says "Press Back again to close" and returns false; a second within 2 s
    // returns true (the caller closes the app).
    Q_INVOKABLE bool backAtStart();
    // Closes the app (Back twice on the library). Tests: counted instead (setExitForTests).
    Q_INVOKABLE void exitApp();
    void setExitForTests(std::function<void()> exit) { m_exitForTests = std::move(exit); }
    // A short vibration as feedback (the owner's request, 2026-11-29: "I know it's done highlighting"): "confirm" (a
    // highlight saved), "tick" (a word selected). Nothing off the phone, or when the phone's touch feedback is off.
    Q_INVOKABLE void haptic(const QString& kind);
    QStringList hapticsForTests() const { return m_haptics; }

    Q_INVOKABLE bool statsEmpty() const;   // nothing read, no words, no practice yet
    // The statistics dashboard (as on the desktop, the owner's request, 2026-12-07): the cards shown, in the order
    // chosen, over the days of Settings' statsRangeDays (options), for every book or one (bookId 0: all). Each is a
    // card of core::stats::toVariant plus "chosen" (how it is shown), "styles" [{key, name}], "wideNow" (`narrow`, a phone
    // held upright: the whole row, not half of it) and "halfFits" (what it shows has room in half a row; none has: `halves`).
    Q_INVOKABLE QVariantList dashboard(int bookId = 0, bool narrow = true, bool halves = true) const;
    // The sentence over the cards, for the figures dashboard() gave last; its figures are in <b>.
    Q_INVOKABLE QString statsHeadline() const { return m_statsHeadline; }
    QList<core::stats::Part> statsParts(const QString& id) const { return m_statsCards.value(id).parts; }   // with their covers (StatChart)
    void setStatsTodayForTests(std::function<QDate()> today) { m_statsToday = std::move(today); }
    // Where those cards lie in a page this wide, in the order given: {places: {id: {x, y, width, height}}, height}.
    Q_INVOKABLE bool statsHalves(double width, double textScale) const;   // a row this wide can hold two halves
    Q_INVOKABLE QVariantMap statsPlaces(const QStringList& ids, double width, double textScale) const;
    // The page's own colors in a theme: {ground, text, dim, chosen, ink} (the days to choose from).
    Q_INVOKABLE QVariantMap statsColors(const QColor& page, const QColor& text, const QColor& muted, bool dark) const;
    // Every card for Customize: {id, group, title, about, shown, chosen, styles, wideNow, halfFits}.
    Q_INVOKABLE QVariantList dashboardChoices(bool narrow = true, bool halves = true) const;
    Q_INVOKABLE void setStatsCardShown(const QString& id, bool shown);
    Q_INVOKABLE void setStatsCardStyle(const QString& id, const QString& style);
    Q_INVOKABLE void setStatsCardWide(const QString& id, bool wide);
    // The cards shown, in their new order (a drag): the hidden ones keep their places among them.
    Q_INVOKABLE void setStatsOrder(const QStringList& shown);
    Q_INVOKABLE void moveStatsCard(const QString& id, bool toStart);
    Q_INVOKABLE void showAllStatsCards(bool shown);
    Q_INVOKABLE void resetStatsLayout();
    Q_INVOKABLE QVariantList statsBooks() const;   // [{id, title}], by title: the books to choose from
    // A card opened (as on the desktop): {charts: [{key, name, icon (an SVG path's data)}], chosen, card (what the chosen
    // chart draws), facts: [cards, drawn under it]}. `narrow`: the figures one above another.
    Q_INVOKABLE QVariantMap statsOpened(const QString& id, bool narrow) const;
    Q_INVOKABLE void setStatsChart(const QString& id, const QString& key);
    // The app went to the background (or came back): reading time stops counting meanwhile.
    void setAppActive(bool active);
    void setReadingClockForTests(std::function<qint64()> clock) { m_readingClock = std::move(clock); }

    // Looks up the page's selection (a word, a phrase or a sentence); the answer arrives in `lookup`.
    Q_INVOKABLE void lookUp(QObject* page);   // a BookPage
    // Translate With (the owner's request, 2026-12-28, as on the desktop): the last lookup asked of this engine alone, or
    // its answer again when it has answered. The lookup and the Dictionary card have the engines to choose from as
    // `engines`: {key, provider, label, current}. A word's answer has its whole entry as `entry`: the sides of a card.
    Q_INVOKABLE void askEngine(const QString& provider);
    // A word of a lookup's entry: its Dictionary card, over the lookup. False, and a message, when no dictionary has it.
    Q_INVOKABLE bool lookUpInEntry(const QString& word, const QString& language);
    // Stop while asking (the owner's request, 2026-12-16): after Translate With, the answer before again with `notice`;
    // else the lookup empties (the sheet closes). A lookup that didn't come back has `failed`, `failTitle` and
    // `canGoBack`: Retry asks again, Go Back shows the answer before. cancelLookup: the sheet closed while asking.
    Q_INVOKABLE void stopLookup();
    Q_INVOKABLE void cancelLookup();
    Q_INVOKABLE void retryLookup();
    Q_INVOKABLE void backToFirstAnswer(const QString& notice = QString());
    void setLookupDeadlineForTests(int ms);   // how long a lookup waits at most (tests: a short time)
    Q_INVOKABLE void closeLookup();
    Q_INVOKABLE void explain(QObject* page);   // Explain This Sentence: the selection's sentence, with notes
    Q_INVOKABLE void pageMoved(QObject* page);   // a BookPage   // the reader turned a page: update and save the position

    // Moving around (as on the desktop): every jump can be undone with Back.
    QString backText() const;
    Q_INVOKABLE void goBack();
    Q_INVOKABLE QString goToPageOrPercent(const QString& text);   // empty when it went there, else what to type
    Q_INVOKABLE QString pageOrPercentHint() const;                 // "Page 1 to 1,180, or a percentage such as 45%"
    Q_INVOKABLE void nextChapter();
    Q_INVOKABLE void previousChapter();   // the start of this chapter, or of the one before at its start
    Q_INVOKABLE void goToBeginning();
    // A link on the page: a footnote shows its text (footnoteShown), another place in the book is jumped to, a web
    // address opens in the browser.
    void followLink(const QString& target, bool external, bool noteRef);
    Q_INVOKABLE void goToFootnote();   // the footnote's own place in the book
    bool alongside() const { return m_settings.showBilingual; }
    void setAlongside(bool on);
    // Show English Alongside is a work in progress for now (the owner's decision, 2026-12-20; as on the desktop,
    // ReaderView::alongsideReady): it never shows and asks nothing, and its button only says so. The tests switch it
    // on (before the app is made) to keep it working for the day it comes back.
    static void setAlongsideReadyForTests(bool on) { s_alongsideReady = on; }
    QVariantMap alongsideText() const;
    void showImage(const QString& path);
    Q_INVOKABLE void closeImage();
    QString shownImage() const { return m_imageShown; }
    QImage imageForProvider() const { return m_image; }
    // The provider of image://book/ (pictures from the open book); the QML engine takes it.
    class QQuickImageProvider* newImageProvider();

    // Settings
    int textSize() const { return appearance().textSizePct; }
    void setTextSize(int pct);
    int margins() const { return appearance().marginPx; }
    void setMargins(int px);
    // Text and Layout (as on the desktop): {font, line_spacing_pct, justify, hyphenate, page_width_em, columns,
    // text_size_pct, margin_px} as they are for the open book, plus scope ("all", "language", "book"),
    // languageName, languageOwn, bookOwn (the language or the book has settings of its own), pageTurn,
    // pageTurnMs, pageTurnMotion.
    QVariantMap look() const;
    Q_INVOKABLE void setLook(const QString& key, const QVariant& value);   // a JSON key above, in the chosen scope
    Q_INVOKABLE void setLookScope(const QString& scope);
    Q_INVOKABLE void resetLook(const QString& scope);   // "language" or "book": back to the wider settings
    Q_INVOKABLE void setPageTurn(const QString& style, int ms, const QString& motion);   // all books
    Q_INVOKABLE QVariantList fonts() const;          // {key, name}: Book's Fonts, the bundled ones, the system's
    Q_INVOKABLE QVariantList pageTurnStyles() const; // {key, name, about}
    Q_INVOKABLE QVariantList pageTurnMotions() const;// {key, name}
    QString pageTurnStyle() const { return m_settings.pageTurn; }
    int pageTurnMs() const { return m_settings.pageTurnMs; }
    QString pageTurnMotion() const { return m_settings.pageTurnMotion; }
    QString theme() const { return m_settings.theme; }
    void setTheme(const QString& key);
    QVariantMap colors() const;
    bool hasGeminiKey() const;
    bool keyStoreAvailable() const;
    Q_INVOKABLE QString saveGeminiKey(const QString& key);   // empty when saved, else what went wrong
    Q_INVOKABLE void removeGeminiKey();
    QString dictionaryStatus() const;
    bool dictionaryInstalled() const;
    double downloadProgress() const { return m_downloadProgress; }
    Q_INVOKABLE void downloadDictionary(const QString& key = QStringLiteral("es"));
    Q_INVOKABLE void cancelDownload(const QString& key = QString());   // empty: every running download
    Q_INVOKABLE void removeDictionary(const QString& key);
    QVariantList dictionaries() const;
    Q_INVOKABLE void downloadTranslatorModel(const QString& pair);   // one at a time
    Q_INVOKABLE void cancelTranslatorModel();
    Q_INVOKABLE void removeTranslatorModel(const QString& pair);
    QVariantList translatorModels() const;
    core::OfflineTranslator* offlineTranslator() const { return m_offlineTranslator; }   // tests
    QVariantList themes() const;

    // The Dictionary card for the page's selection; false when no dictionary knows the word (then look it up).
    Q_INVOKABLE bool showDictionary(QObject* page);
    // A word in the card's own text (a tap on it): its card, in the language of side `side`; the card before is kept for
    // Back (cardBack; the card's "back" is the word Back returns to). False, and a message, when no dictionary has it.
    Q_INVOKABLE bool lookUpInCard(const QString& word, int side);
    Q_INVOKABLE void cardBack();
    // The word (letters, an apostrophe or hyphen inside) at `position` of `text`; empty when it is no word.
    Q_INVOKABLE QString wordAround(const QString& text, int position) const;
    bool showDictionaryFor(const QString& text, const QString& language);
    // Settings › Audio › Read Words Aloud When Translated: a word looked up is read aloud. True when it was.
    bool readWordAloud(const QString& text);
    Q_INVOKABLE void closeCard();
    Q_INVOKABLE void flipCard();   // the card's other side (the book's language, or the reader's)
    QVariantMap card() const { return m_card; }

    // Highlights, notes and bookmarks (the same rules as the desktop: whole words, merged, the same color again
    // takes a highlight away). `page`: a BookPage with a selection.
    Q_INVOKABLE int highlight(QObject* page, const QString& color);
    Q_INVOKABLE QString highlightColorAt(QObject* page) const;   // the selection's highlight color, empty if none
    Q_INVOKABLE QString noteAt(QObject* page) const;
    Q_INVOKABLE int setNote(QObject* page, const QString& note);  // highlights in yellow when it isn't yet
    Q_INVOKABLE void removeHighlightAt(QObject* page);
    Q_INVOKABLE void toggleBookmark();
    // A bookmark on the selected word (not the page); off again when it has one.
    Q_INVOKABLE void toggleWordBookmark(QObject* page);
    Q_INVOKABLE bool wordBookmarkAt(QObject* page) const;
    std::vector<std::pair<int, int>> wordBookmarksIn(int spine) const;   // for painting
    // A highlight taken away takes its word's entry for that place from the Word List too; Undo in the message brings
    // both back.
    Q_INVOKABLE void removeAnnotation(int id);
    Q_INVOKABLE bool undoHighlightRemoval();
    Q_INVOKABLE void goToAnnotation(int id);
    Q_INVOKABLE void copyText(const QString& text);
    QVariantList notebook() const;
    bool pageBookmarked() const;
    QVariantList highlightColors() const;
    std::vector<layout::Overlay> highlightsIn(int spine) const;   // for painting
    core::Annotations* annotations() const { return m_notes.get(); }

    // Contents and search.
    QVariantList contents() const;
    Q_INVOKABLE void goToContents(int index);
    Q_INVOKABLE void search(const QString& query, bool wholeWord = false, bool matchCase = false, bool matchAccents = false);
    Q_INVOKABLE void goToSearchResult(int index);
    // Search All Books: rows of {kind "book", title, author, count} each followed by its {kind "hit", before, match,
    // after}; a tap on a hit opens its book there.
    Q_INVOKABLE void searchAll(const QString& query, bool wholeWord = false, bool matchCase = false, bool matchAccents = false);
    Q_INVOKABLE void cancelSearchAll();
    Q_INVOKABLE void openAllResult(int row);
    QVariantList allResults() const;
    bool isSearchingAll() const { return m_allSearchId > 0; }
    QString allSummary() const { return m_allSummary; }
    QVariantList searchResults() const;
    bool isSearching() const { return m_searchId > 0; }
    QString searchSummary() const { return m_searchSummary; }

    // Word List
    QVariantList words() const;
    int wordCount() const;
    Q_INVOKABLE void removeWord(int id);
    Q_INVOKABLE void setWordStarred(int id, bool on);
    // A meaning typed (Change Meaning): shown from now on, the one before kept among the others.
    Q_INVOKABLE void setWordMeaning(int id, const QString& meaning);
    // Change Meaning (the owner's request, 2026-12-08, as on the desktop): every engine set up is asked for the word's
    // meanings (meaningChoices); one chosen is saved with its engine's other meanings (`source`: its source there).
    Q_INVOKABLE void askMeanings(int id);
    QVariantList meaningChoices() const;
    // One of those lists folded or unfolded ({folded} in meaningChoices), kept in the settings.
    Q_INVOKABLE void toggleMeaningGroup(const QString& source);
    Q_INVOKABLE bool chooseMeaningFrom(int id, const QString& meaning, const QString& source);
    // Find Missing Meanings: each word with no meaning looked up as a lookup would be (findMeanings says how far).
    Q_INVOKABLE void findMissingMeanings();
    Q_INVOKABLE void stopFindingMeanings();
    QVariantMap findMeanings() const;
    // Add Missing Highlights (the owner's choice, 2026-12-18; as on the desktop, PracticeView::addMissingHighlights):
    // {count (highlighted words not in the Word List; counted again after 30 s), result (the last run's line), canUndo}.
    Q_PROPERTY(QVariantMap missingHighlights READ missingHighlights NOTIFY missingHighlightsChanged)
    // At an engine's daily limit, before a lookup that would ask it (the owner's request, 2026-12-20; as on the
    // desktop): {id, text, anyway, other} while a lookup waits for the answer (the two buttons' texts), else empty.
    // answerLimitQuestion(true): the engine is asked all the same; false: the lookup goes on without it.
    Q_PROPERTY(QVariantMap limitQuestion READ limitQuestion NOTIFY limitQuestionChanged)
    QVariantMap limitQuestion() const { return m_limitQuestion; }
    Q_INVOKABLE void answerLimitQuestion(bool anyway);
    QVariantMap missingHighlights();
    // The Word List asks for the count once it shows (never as the Words screen opens: it is slow on a phone).
    Q_INVOKABLE void countMissingHighlights();
    // The words to add ({index, text, date, book}), by book and the latest highlight first, kept for
    // addMissingHighlights().
    Q_INVOKABLE QVariantList missingHighlightList();
    // Adds the words of the list still ticked (their `index`): the library copied first, an undo list kept. Returns how
    // many were added.
    Q_INVOKABLE int addMissingHighlights(const QVariantList& indexes);
    Q_INVOKABLE int undoAddedHighlights();
    // Redefine in Context (core::ContextMeanings, as on the desktop: the owner's request, 2026-12-10): {running, status,
    // done, total (words), left, sentences (what countContextPass found)}. A run copies the library first and keeps an
    // undo list in the app's folder.
    // Also: automatic (the run is of new words, Define New Words in Context), canUndo (an undo list not undone yet).
    QVariantMap contextPass() const;
    Q_INVOKABLE void countContextPass();
    Q_INVOKABLE bool startContextPass();
    Q_INVOKABLE void stopContextPass();
    // Remove Unused Meanings: {words, meanings, examples (a few "word: meanings" lines)} of what would be taken away,
    // then taking it away (a copy of the library and an undo list first); Undo Last Run puts the words back.
    Q_INVOKABLE QVariantMap unusedMeanings();
    Q_INVOKABLE int removeUnusedMeanings();
    Q_INVOKABLE int undoContextRun();
    // A word saved: defined in context a moment later (Settings: Define New Words in Context, with a Gemini key).
    void defineInContext(int wordId);
    // Practice (flashcards, the same cards and schedule as the desktop)
    QVariantMap practice() const;
    Q_INVOKABLE void refreshPractice();   // the counts on the start screen
    Q_INVOKABLE bool startPractice(bool starredOnly = false);
    // Restart (the card's screen): from the first card again, every card or the starred ones only; how many starred.
    Q_INVOKABLE bool restartPractice(bool starredOnly);
    Q_INVOKABLE int starredCards() const;
    Q_INVOKABLE void revealCard();
    Q_INVOKABLE void checkTyped(const QString& typed);   // Type the Answer: checks it, then shows the card's back
    Q_INVOKABLE QVariantList wordBooks() const;           // {id, title} of the books the Word List has words from
    // Decks (the owner's request, 2026-12-10, as on the desktop): words chosen in the Word List practised on their own
    // now (practiceWords: Words From says "Words Chosen (N)"; saveChosenAsDeck keeps them), or kept in a named deck,
    // which wordBooks lists after the books (id kDeckBase - the deck's id; the chosen words: kChosenWords) for Words From
    // and the Word List's book.
    static constexpr int kChosenWords = -2;
    static constexpr int kDeckBase = -1000;
    Q_INVOKABLE QVariantList decks() const;               // {id, name, words}, by name
    Q_INVOKABLE int createDeck(const QString& name);      // 0: the name is empty or taken
    Q_INVOKABLE bool renameDeck(int deckId, const QString& name);
    Q_INVOKABLE void deleteDeck(int deckId);              // its words stay
    Q_INVOKABLE int addToDeck(int deckId, const QVariantList& wordIds);   // how many were new in it
    Q_INVOKABLE void removeFromDeck(int deckId, const QVariantList& wordIds);
    Q_INVOKABLE bool practiceWords(const QVariantList& wordIds);
    Q_INVOKABLE int saveChosenAsDeck(const QString& name);   // the deck's id; 0: the name is empty or taken
    Q_INVOKABLE void startOverWord(int id);               // Start Over: the word's cards become new again
    Q_INVOKABLE void removeEarlierBookmarks(bool all);    // the answer to bookmarkQuestion
    Q_INVOKABLE void goToLatestBookmark();                // the bookmark added last, in any book
    Q_INVOKABLE bool hasBookmarks() const;
    Q_INVOKABLE void showWordInBook(int id);              // Show in Book: the word's place, its book opened if needed
    // Every place the word was looked up or highlighted, the latest first: {where, sentence, here (its book is in the
    // library), times}; and going to one of them (by its index in that list).
    Q_INVOKABLE QVariantList wordPlaces(int id) const;
    // Word Details (the owner's request, 2026-12-11, as on the desktop): everything about one word on one page:
    // {id, text, lemma, about (part of speech · language), meaning, edited, others, definition, note, userNote, starred,
    // lookups, added, lastSeen, decks, booksCount, notAsked, places: [{index (showWordPlace), book, where, sentence (HTML,
    // the word in bold), hasSentence, meaning, pos, translation, asked, here (its book on this phone)}], ownSentence,
    // ownTranslation, ownMeaning (the sentence saved with it when it is no place's)}; empty when the word is gone.
    Q_INVOKABLE QVariantMap wordDetails(int id) const;
    Q_INVOKABLE void showWordPlace(int id, int index);
    // One of the word's other meanings ({alternatives} in words()) shown instead, kept over later lookups.
    Q_INVOKABLE bool chooseWordMeaning(int id, const QString& meaning);
    int bookId() const { return m_bookId; }
    Q_INVOKABLE void rateCard(int rating);   // 1 Again, 2 Hard, 3 Good, 4 Easy
    Q_INVOKABLE void turnCard();             // a tap on the flashcard: turned over, and back
    // A swipe, turned over or not: the next card (true) or the one before; nothing is rated. False at the first card.
    Q_INVOKABLE bool swipeCard(bool forward);
    Q_INVOKABLE void starCard();             // the star on the card (the word in the Word List)
    Q_INVOKABLE void endPractice();
    // Practice Menu (as on the desktop; the owner's request, 2026-12-09): the start screen, the session kept
    // (practice.atMenu); Continue Practice goes back to its card. Back on a card does the same. Leaving the Words
    // screen keeps the session too: it shows again at the card (or the menu) it was left at.
    Q_INVOKABLE void showPracticeMenu();
    Q_INVOKABLE void continuePractice();
    QString practiceOrder() const { return m_settings.practiceOrder; }
    void setPracticeOrder(const QString& order);
    Q_INVOKABLE void openLink(const QString& url);
    QVariantMap options() const;
    Q_INVOKABLE void setOption(const QString& key, const QVariant& value);
    Q_INVOKABLE void testGemini();   // looks up one word with the saved key; geminiTested says how it went
    // LM Studio on a computer in the same Wi-Fi: is its server there, and its models (lmStudioChecked).
    Q_INVOKABLE void checkLmStudio(const QString& address);
    bool lmStudioUsable() const;   // on, at another computer's address
    void setLmStudioLocalForTests(bool on) { m_lmStudioLocalForTests = on; applyTranslationSettings(); }
    bool bookOffline() const;
    // Hear Pronunciation (a word, in the book's language) and Read Aloud (the selection).
    Q_INVOKABLE void hear(const QString& text);
    Q_INVOKABLE void readAloud(QObject* page);
    Q_INVOKABLE void stopSpeaking();
    bool isSpeaking() const;
    QString lastSpoken() const { return m_lastSpoken; }   // tests
    QString lastOpened() const { return m_lastOpened; }   // tests: the last web address opened
    void setQuietForTests(bool on) { m_quiet = on; }       // never start the system's speech engine or browser
    // Audio (Settings): the speed and volume are options (speechRate -100..100, speechVolume 0..100); a voice per
    // language from the phone's voices.
    Q_INVOKABLE QVariantList voiceLanguages() const;            // {code, name}
    Q_INVOKABLE QString bookLanguage() const { return languageCode(); }   // the open book's ("es"), for its voice
    // {name, detail}; name "" is the phone's choice. Until the voices are known (voicesRevision), only that and the
    // one chosen; asking starts reading them, once, in the background of the event loop.
    Q_INVOKABLE QVariantList voicesFor(const QString& language);
    int voicesRevision() const { return m_voicesRevision; }
    Q_INVOKABLE QString voiceFor(const QString& language) const;
    Q_INVOKABLE void setVoice(const QString& language, const QString& name);
    Q_INVOKABLE void testVoice(const QString& language);
    // Report an AI's answer (Google Play's AI-generated content policy): opens a new GitHub issue, filled in.
    Q_INVOKABLE void reportAnswer();
    QUrl reportUrl() const;   // that issue's address (tests read it without opening a browser)
    QString version() const;
    QStringList bookFilters() const;
    bool rightToLeft() const;
    void setRightToLeft(bool on);
    // Tests: a phone with a status bar and a navigation bar this tall.
    void setInsetsForTests(const QMargins& m)
    {
        m_insets = m;
        emit insetsChanged();
    }
    int safeTop() const { return m_insets.top(); }
    int safeBottom() const { return m_insets.bottom(); }
    int safeLeft() const { return m_insets.left(); }
    int safeRight() const { return m_insets.right(); }
    Q_INVOKABLE void updateInsets();   // after the window is shown and when it turns
    void takeInsets(const QMargins& m, bool sideways);   // Android's answer: used, and kept for the next start
    void recallInsets(bool sideways);                    // the ones kept, until Android has answered
    static bool screenSideways();
    double fontScale() const { return m_fontScale; }
    void setFontScale(double scale);   // within what the screens have room for

    // For the reading surface.
    struct Colors {
        QColor bg, fg, muted, accent, line, surface, sel, pop;
        bool dark = false;
    };
    Colors pageColors() const;
    core::BookEngine* engine() const { return m_engine; }
    core::Library* library() const { return m_library.get(); }
    core::WordLog* wordLog() const { return m_words.get(); }
    Appearance appearance() const;   // for the open book: All Books, then its language's, then its own settings
    core::Position startPosition() const { return m_start; }
    QString languageCode() const;
    bool waitUntilOpen(int ms);   // tests and the screenshot mode

signals:
    void booksChanged();
    void insidesRead(int bookId, const QVariantMap& found);
    void voicesChanged();
    void backRequested();   // Back that nothing open took: the window goes back a screen (or asks backAtStart)
    void languageChanged();
    void libraryChanged();
    void highlightImportChanged();
    void directionChanged();
    void messageChanged();
    void busyChanged();
    void readingChanged();
    void locationChanged();
    void lookupChanged();
    void typedTranslationChanged();   // Words > Translate's answer
    void speakPracticeChanged();
    void speakLevelChanged();
    void syncChanged();
    void syncedPlaceChanged();
    void lookChanged();
    void translationChanged();
    void downloadChanged();
    void bookOpened();
    void insetsChanged();
    void fontScaleChanged();
    void cardChanged();
    void annotationsChanged();
    void highlightColorsChanged();
    void bookmarkChanged();   // the page moved, or its bookmark changed
    void contentsChanged();
    void searchChanged();
    void jumpRequested(int spine, int offset);
    void selectRequested(int spine, int start, int end);   // after a jump: the words to show (a highlight, a word bookmark)
    void wordsChanged();
    void meaningChoicesChanged();
    void findMeaningsChanged();
    void missingHighlightsChanged();
    void limitQuestionChanged();
    void contextPassChanged();
    void practiceChanged();   // the reader goes there (contents, notebook, search)
    void optionsChanged();
    void statsLayoutChanged();   // the dashboard's cards: shown, hidden, moved, restyled
    void geminiTested(const QString& result);
    void lmStudioChecked(const QString& result, const QVariantList& models);   // models: {id, label}
    void speakingChanged();
    // A bookmark was added where the book has others: remove the earlier one(s)? (count: how many there are)
    void bookmarkQuestion(const QString& question, int count);
    void historyChanged();
    void allSearchChanged();
    void alongsideChanged();
    void footnoteShown(const QString& text);
    void imageChanged();

private:
    void setMessage(const QString& text);
    QString copyIntoApp(const QUrl& url, QString* error);   // the picked file in the app's books folder
    void refreshLibrary();                                   // the list and what the library screen shows
    void applyTranslationSettings();
    void speak(const QString& text, const QString& language);
    void startSpeechEngine();   // Android's engine starts in the background: early, when a book opens
    void sayNow(const QString& text, const QString& language);
    void onOpened();
    void onTranslated(int id, const core::TranslationResult& r, const QString& why);
    void savePosition();
    void updateLocation();   // chapter, page and progress of m_position
    void saveSettings();      // half a second after the last change, or as the app is left: a slider moved writes once
    void saveSettingsNow();
    QString chapterTitleAt(const core::Position& p) const;
    QString dictionaryFile(const QString& key = QStringLiteral("es")) const;
    core::OfflineDictionary* dictionaryFor(const QString& key) const;
    core::OfflineDictionary* translatingDictionary() const;   // into the reader's language
    QStringList dictionaryKeys() const;                       // the ones this reader can use, in Settings' order
    QString dictionaryTitle(const QString& key) const;        // "Spanish → English", "English Definitions"
    int annotationAt(QObject* page) const;   // the highlight holding the page's selection, 0 if none
    QString chosenVoice(const QString& language) const;
    qint64 readingNow() const;
    void creditReading(bool forwardTurn, int chars);   // reading statistics: the time on the screen just left
    void flushReading();                               // into the reading log
    void jumpTo(const core::Position& p);    // remembers where the reader was (Back)
    void forgetHistory();
    struct Paragraph {
        int start = 0;
        QString text;
    };
    QList<Paragraph> visibleParagraphs() const;
    QString paragraphKey(const QString& text) const;   // the desktop's cache key: the same English on both
    void refreshAlongside();
    void onAlongsideTranslated(int id, const core::TranslationResult& r, const QString& why);

    QString m_folder;
    Settings m_settings;
    std::unique_ptr<core::Library> m_library;
    std::unique_ptr<core::WordLog> m_words;
    core::ContextMeanings* m_context = nullptr;         // Redefine in Context
    int m_contextLeft = -1, m_contextSentences = 0;     // what is left (-1: not counted)
    void ensureContextPass();
    QString lastContextUndo() const;                   // the newest undo list not undone yet (empty: none)
    QList<core::ContextMeanings::Unused> m_unused;     // what unusedMeanings() found
    QString m_contextNote;                             // what Remove Unused Meanings or Undo Last Run did
    BookListModel* m_model = nullptr;
    core::BookEngine* m_engine;
    core::Importer* m_importer;
    QNetworkAccessManager* m_net;
    core::GeminiProvider* m_gemini;
    core::LmStudioProvider* m_lmStudio;
    core::SavedWords* m_savedWords;
    core::OfflineDictionary* m_dictionary;     // Spanish -> English
    core::OfflineDictionary* m_dictionaryEnEs; // English -> Spanish (a Spanish reader's)
    core::OfflineDictionary* m_dictionaryEn;   // English definitions
    core::OfflineDictionary* m_definitionsEs;  // Spanish definitions (the Dictionary card only)
    core::OfflineTranslator* m_offlineTranslator;   // sentences without the internet (Bergamot)
    double m_modelProgress = 0;                     // of its model on the way
    class SpeakSession* m_speak = nullptr;          // Practice > Speak
    PhoneAudiobooks* m_audio = nullptr;
    QHash<QString, core::DictionaryDownload*> m_downloads;
    QHash<QString, double> m_progressByKey;
    std::unique_ptr<core::Annotations> m_notes;
    QVariantMap m_card;
    QVariantList m_cardTrail;   // the cards shown before, a word of each looked up in it (cardBack)
    int m_searchId = 0;
    QList<core::SearchHit> m_hits;
    QString m_searchSummary;
    std::unique_ptr<core::practice::Session> m_session;
    bool m_revealed = false;
    bool m_practiceAtMenu = false;
    QString m_practiceSummary;
    core::TranslationService* m_translator;
    core::MeaningChoices* m_meaningChoices = nullptr;   // Change Meaning's answers, for m_meaningsWord
    int m_meaningsWord = 0;
    core::MeaningFinder* m_finder = nullptr;            // Find Missing Meanings
    QString m_foundText;                                // its last run's result
    // Add Missing Highlights: the count (-1: not counted yet) and when it was counted, the list shown, the last run.
    struct MissingHighlights;
    std::shared_ptr<MissingHighlights> m_missing;
    // The voice set on the speech engine now (sayNow): found among the phone's voices once, not at every word.
    struct VoiceSet;
    std::shared_ptr<VoiceSet> m_voiceSet;
    int m_missingCount = -1;
    QElapsedTimer m_missingCounted;
    QString m_highlightsText;
    QString m_highlightsUndo;
    double m_downloadProgress = -1;

    QString m_message;
    core::WordLog::Unhighlighted m_unhighlighted;   // what the highlight removed last took from the Word List
    void unhighlighted(const core::Annotation& highlight, const QString& uid);
    QMargins m_insets;
    double m_fontScale = 1;
    bool m_busy = false;
    QString m_openingPath;
    int m_openingId = 0;
    int m_locating = 0;   // Locate File: the book whose file is being read again
    std::shared_ptr<core::KindlePlan> m_kindlePlan;   // Import Highlights: what would come in
    QVariantMap m_highlightImport;
    QString m_lastShared;
    int m_bookId = 0;
    QString m_title, m_chapter, m_pageText, m_chapterLeft;
    QElapsedTimer m_sinceTurn;
    double m_progress = 0;
    core::Position m_start, m_position;
    core::Position m_savedAt{-1, 0};     // the place saved last (or opened at): only a move from it is saved
    bool m_movedSinceOpen = false;       // a page turned or a jump since the book opened (a later place arriving moves
                                         // the book there until then; offered after), or since the app came back
    // The app in the background (or the screen off) since: the clock's time, not a QElapsedTimer, which stands still
    // on Android while the phone sleeps (an hour away could count as seconds).
    qint64 m_awaySince = 0;
    qint64 m_awayMs = kAwayMs;
    core::Position m_readTo{-1, 0};      // how far the reading got on the screen shown (readHere), until another screen
    bool readFurther(const core::Position& at);
    bool m_didSomethingHere = false;     // a word selected, looked up or marked on the screen shown
    core::Position m_screenEnd{-1, 0};   // the end of what the screen shows (two pages side by side: both)
    core::Position m_screenStart{-1, 0};
    QTimer m_alongsideTimer;             // a quick run of page turns asks once, for the page it stops on
    QHash<int, QStringList> m_alongsideAsked;   // translations under way: the paragraphs each one asked for
    QStringList m_alongsideEnglish;
    QString m_alongsideStatus;
    QHash<QString, QString> m_alongsideOffline;   // the offline translator's English, this session only
    QSet<QString> m_alongsideGaveUp;              // paragraphs that came back without English (this session)
    QTimer m_saveTimer, m_settingsTimer;
    // What a screen reads many times while it opens (Settings: 36 settings, each a read of all of them), made once: until
    // something of it changes (announce, saveSettings), or until the event loop goes on.
    template <typename T>
    struct Once {
        T value;
        bool made = false;
    };
    template <typename T, typename Make>
    T once(Once<T>& kept, Make make) const
    {
        if (kept.made) return kept.value;
        const T value = make();
        kept.value = value;
        kept.made = true;
        QMetaObject::invokeMethod(const_cast<MobileApp*>(this), [&kept] { kept.made = false; }, Qt::QueuedConnection);
        return value;
    }
    void forgetMade() const
    {
        m_optionsOnce.made = m_syncInfoOnce.made = m_practiceOnce.made = m_continueReadingOnce.made = m_translatorModelsOnce.made = false;
    }
    // These signals are sent through here: QML hears a signal before any connected function, so one that forgot the old
    // value came too late, and the screen showed it.
    void announce(void (MobileApp::*changed)())
    {
        forgetMade();
        emit (this->*changed)();
    }
    QVariantMap optionsNow() const;
    QVariantMap syncInfoNow() const;
    QVariantMap practiceNow() const;
    QVariantMap continueReadingNow() const;
    QVariantList translatorModelsNow() const;
    mutable Once<QVariantMap> m_optionsOnce;
    mutable Once<QVariantMap> m_syncInfoOnce;
    mutable Once<QVariantMap> m_practiceOnce;
    mutable Once<QVariantMap> m_continueReadingOnce;
    mutable Once<QVariantList> m_translatorModelsOnce;

    int m_lookupId = -1;
    int m_failedLookupId = 0;    // the lookup that didn't come back (Retry and Go Back stop what's left of it)
    QString m_retryEngine;       // and the engine it was asked of by name
    int m_translateId = -1;
    QVariantMap m_translation;
    core::TranslationResult m_translated;
    // Sync.
    void syncIfAutomatic();
    void onSynced(const core::sync::MergeResult& r);
    void notesCameBack();
    core::google::AccessTokens* m_account = nullptr;        // AndroidSignIn on the phone, DesktopSignIn elsewhere
    class AndroidSignIn* m_androidAccount = nullptr;
    core::google::DesktopSignIn* m_desktopAccount = nullptr;
    core::google::DriveAppFolder* m_drive = nullptr;
    core::SyncController* m_sync = nullptr;
    QTimer* m_syncTimer = nullptr;
    QVariantMap m_limitQuestion;
    static inline bool s_alongsideReady = false;
    core::BookFiles* m_bookFiles = nullptr;
    QElapsedTimer m_backArmed;              // the first Back on the library (a second within 2 s closes)
    std::function<void()> m_exitForTests;
    QStringList m_haptics;                  // tests: the feedback given
    int m_openAfterDownload = 0;   // the book opened once its download finishes
    int m_meteredForTests = -1;
    bool onMobileData() const;
    QString driveLabel(const core::LibraryBook& b) const;
    QString m_syncProblem;
    QVariantMap m_syncedPlace;
    QString m_syncedOffered;   // the place offered last in the open book (its page): not offered again
    core::Position m_syncedTarget{-1, 0};
    std::function<void(const QUrl&)> m_openBrowser;
    QVariantMap m_lookup;
    core::TranslationResult m_lastLookupResult;   // the last word's answer, for a highlight of it next (its meaning; Looked Up)
    QTextToSpeech* m_speech = nullptr;   // made on first use
    // The phone's voices, read once ({name, language code, territory}); see voicesRevision.
    struct VoiceInfo {
        QString name;
        QLocale::Language language;
        QLocale::Territory territory;
    };
    QList<VoiceInfo> m_voiceList;
    bool m_voicesAsked = false;
    int m_voicesRevision = 0;
    void readVoices();
    int m_practiceBook = 0;              // this session's "Words From" (0: every book; a deck, the chosen words: see decks())
    QList<int> m_chosenWords;            // practiceWords
    core::WordLog::Filter practiceFilterNow() const;
    bool m_practiceStarred = false;      // this session's "Starred Words Only"
    QString m_verdict;                   // Type the Answer: how the typed answer went
    int m_suggested = 0;                 // the rating it suggests
    QList<int> m_earlierBookmarks;       // the book's other bookmarks when one was added (newest first)
    void askAboutEarlierBookmarks(int newId);   // bookmarkQuestion, when the book has others
    QString m_wordSearch;                // the Word List's search (this session)
    int m_wordBook = 0;                  // the Word List's book (0: all)
    struct PendingWord {                 // Show in Book in a book not open yet: where to go once it is
        int bookId = 0, spine = -1, start = 0, end = 0;
        QString cfi;
    } m_pendingWord;
    core::LibrarySearch* m_librarySearch = nullptr;
    struct AllRow {
        int bookId = 0;
        bool isHit = false;
        QString title, author;   // a book's row
        int count = 0;
        bool truncated = false;
        core::SearchHit hit;     // a match's row
    };
    std::vector<AllRow> m_allRows;
    int m_allSearchId = 0, m_allUnreadable = 0;
    QString m_allSummary, m_allQuery;
    QPointer<QQmlEngine> m_qml;
    QString m_lookScope = QStringLiteral("all");   // where Text and Layout changes go (this session)
    std::unique_ptr<core::ReadingLog> m_readingLog;
    std::function<qint64()> m_readingClock;          // tests
    qint64 m_readingMark = 0, m_pendingReadMs = 0, m_pendingChars = 0;
    int m_pendingPages = 0;
    int m_turnsHere = 0;
    std::vector<core::Position> m_history;   // where each jump came from, the last one last
    core::Position m_footnoteTarget{-1, 0};
    QImage m_image;
    QString m_imageShown;
    int m_imageSerial = 0;
    QString m_lastSpoken, m_lastOpened;
    mutable QHash<QString, core::stats::Card> m_statsCards;   // the dashboard's cards, by id, as given last
    mutable QString m_statsHeadline;
    std::function<QDate()> m_statsToday;      // tests and pictures: another day
    core::BookInsidesReader* m_insides = nullptr;   // the Details page's; made when it first opens
    int m_insidesOf = 0;
    mutable QString m_practiceLanguageName;   // the words' commonest language, by name (practice().languageName)
    mutable int m_practiceLanguageFor = -1;   // the word count it was worked out for
    mutable int m_practiceCards = -1;         // how many cards the start screen says (not counted during a session)
    QString m_readAloudKey;   // the flashcard whose word was read aloud by itself (once a card)
    void readCardAloud();
    QPair<QString, QString> m_pendingSpeech;   // text and language waiting for the engine to be ready
    bool m_quiet = false;
    bool m_lmStudioLocalForTests = false;   // a fake LM Studio on this computer
    struct Asked {
        int spine = -1, start = 0, end = 0;
        QString sentence;
    } m_asked;
    core::TranslationRequest m_lastRequest;   // the last word or passage looked up (Translate With asks it again)
    QHash<QString, QVariantMap> m_answers;    // its answers, by engine
    QString m_shownEngine;                    // whose answer shows
    QString m_askingEngine;                   // the engine chosen in Translate With, while it is asked
    int m_loggedWord = 0;                     // the Word List's entry of this lookup: another engine's answer goes to the same one
    void forgetAnswers();
    core::TranslationRequest requestFor(const class BookPage* page);   // the page's selection as a lookup, and kept
    QVariantList enginesToChoose(const QString& answeredBy) const;
    QString shortEngineLabel(const QString& name) const;
    void showAnswer(QVariantMap& m, const core::TranslationResult& r);   // a word or passage's answer into the lookup
    QVariantList wordEntry(const core::TranslationResult& r) const;
    QVariantMap cardSide(const core::DictionaryCard& card, const QString& title, const QString& source, const QUrl& url,
                         bool offer, const QString& language) const;
    QVariantMap missingSide(const QString& book, const QString& word) const;
    QList<core::OfflineDictionary*> allDictionaries() const;
};
