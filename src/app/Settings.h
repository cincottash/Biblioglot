// Everything the app remembers between runs, saved as JSON in the app data folder. Books, positions and (later)
// annotations live in the library database instead.
#pragma once

#include "Appearance.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

struct Settings {
    // Window
    QByteArray geometry;
    bool showContents = false;
    bool showNotebook = false;
    bool showBilingual = false;       // the English of the page in a panel on the right
    bool showPractice = false;        // the practice workspace on the right while reading
    int practiceWidth = 480;          // its width, dragged at its inner edge (px)
    // Practice on the page's left instead of its right (the owner's request, 2026-12-07); on the phone, on a wide
    // screen on the left, upright above the book.
    bool practiceOnLeft = false;
    // The other panels beside the page, also dragged at their inner edge (the owner's request, 2026-12-10: "I want to
    // be able to resize the translation box and other UI elements like that").
    int contentsWidth = 320;
    int searchWidth = 320;
    int notebookWidth = 340;
    int bilingualWidth = 380;
    // The pop-ups' size, dragged at their edges or corner: the width they take, and the height they take at most (a
    // shorter answer: shorter); 0: as before, fitted to the answer.
    int translationPopupWidth = 0, translationPopupHeight = 0;
    int dictionaryCardWidth = 0, dictionaryCardHeight = 0;
    int notePopupWidth = 0, notePopupHeight = 0;
    // Change Meaning's lists folded, by their source ("saved", an engine's name), on both apps (the owner's request,
    // 2026-12-10: "I should be able to collapse these lists").
    QStringList meaningGroupsFolded;

    // Reading
    Appearance look;                  // All Books; languages and books can override it (library database)
    QString theme = QStringLiteral("midnight");     // a theme key or "system"
    QStringList recentThemes;                        // most recent first; shown as dots in the reader's header
    int readingSpeed = 1100;          // characters per minute, learned from page turns
    // The footer shows the pages left in the chapter (or the time left: click it). Pages by default since
    // 2026-11-23, under a new key so settings files saved before (with the time) start with the pages too.
    bool footerPagesLeft = true;
    QStringList highlightOrder;       // the highlight colors, most recently used first (the dots' order)
    // Page turn animation: none / slide / cover / fade / curl; how long it takes; how it moves (smooth: fast then
    // slowing down, even: the same speed throughout, gentle: slow start and end).
    QString pageTurn = QStringLiteral("none");
    int pageTurnMs = 300;
    QString pageTurnMotion = QStringLiteral("smooth");
    bool pageTurnArrows = true;   // faint arrows at the page's sides (Text and Layout > Arrows at the Sides)

    // The statistics dashboard (the owner's request, 2026-12-07), on both apps: the cards' order (ids; cards added
    // in later versions go at the end), the ones hidden, how each is shown ("reading.time=line"), the ones made wide or
    // narrow ("reading.time=1"), the days shown (0: all time) and whether the cards can be dragged.
    // Rated Answers and Flashcards (new, learning, learned) start hidden: rating was taken out on 2026-12-07 (so no
    // card is learned any more), and the phone showed no cards learned, reviews or "remembered" before (the owner's
    // request, 2026-11-29). Customize shows them.
    QStringList statsOrder, statsHidden = {QStringLiteral("practice.reviews"), QStringLiteral("practice.cards")}, statsStyles, statsWide;
    QStringList statsCharts;   // the chart chosen for each card when it is opened ("reading.hours=donut")
    int statsRangeDays = 30;
    bool statsLocked = false;
    int statsLook = 2;   // the look the layout was made for: 2 since 2026-12-29 (cards in colors, with pictures of their own)

    // Flashcard animations (Practice > Animations, on the phone too; the owner's request, 2026-12-09: "animations when
    // flipping practice cards over to the other side, as well as when flipping to the next card, with options to change
    // the animation style and speed, or turn them off, just like for the page turns"): a page-turn style for each
    // ("none": off), how long each takes (100..1000 ms), and one Motion for both.
    QString cardFlip = QStringLiteral("card");
    int cardFlipMs = 400;
    QString cardNext = QStringLiteral("slide");
    int cardNextMs = 300;
    QString cardMotion = QStringLiteral("smooth");
    // The flashcards' text and size (the owner's request, 2026-12-15: "options to modify the text on cards such as font,
    // text size, making the card itself larger by pulling at the sides/corners"): the font (empty: Literata), the text
    // size in % (60..200), and the card's size dragged at its edges on the desktop (0: the usual size).
    QString cardFont;
    int cardTextPct = 100;
    int cardWidth = 0, cardHeight = 0;

    // Library
    bool libraryList = false;         // list view instead of covers
    QString librarySort = QStringLiteral("recent");
    // The sort the other way round (the button beside Sort; the owner's request, 2026-12-07): Z to A, oldest first,
    // least read first. Back to the sort's own way when another sort is chosen.
    bool librarySortReversed = false;
    // What the button says for a sort and direction ("A to Z", "Newest First", "Most Read First"...).
    static QString librarySortOrderName(const QString& sort, bool reversed);
    // The Custom sort ("custom"; the owner's request, 2026-12-09: books dragged into place, and Reset Order): the
    // library's book ids in the order arranged, kept on each device. Books not in it (added since) come first, newest
    // first. Empty until a book is first moved or Custom chosen; Reset Order empties it again.
    QStringList libraryCustomOrder;
    QHash<int, int> customRanks() const;   // book id -> its place in libraryCustomOrder
    // `all` (every book's id, in the order shown) with `moving` taken out and put in front of `anchor`, or after it when
    // `after`; at the end when `anchor` isn't there. Unchanged when `anchor` is one of `moving`.
    static QList<int> moveBooks(QList<int> all, const QList<int>& moving, int anchor, bool after);
    void setCustomOrder(const QList<int>& ids);
    int libraryZoomPct = 100;         // cover size (Ctrl+wheel in the library), 50..250
    // With folders kept on this computer only: which books All Books holds ("all", "local", "synced"), or those folders in
    // a section of their own on the left (the owner's request, 2026-12-28: "both options available ... the default of them
    // being mixed").
    QString libraryShow = QStringLiteral("all");
    bool libraryOwnSection = false;

    // Translation (API keys are never here: they go to the system's credential store)
    // Off: selecting text only selects it (right-click > Translate, or Ctrl+E). A new key replaced "auto_translate"
    // (on by default) on 2026-11-22, so every existing settings file starts with it off, as the owner asked.
    bool translateOnSelect = false;
    // Leaving a book on a page nothing was done on, and without a bookmark: Leave a Bookmark on This Page? is asked
    // (the owner's request, 2026-12-13). Off: never asked.
    bool askBookmarkOnClose = true;
    // Practice open beside the book (the desktop's panel, the phone's practice under the page): the book's page doesn't
    // turn (the owner's request, 2026-12-16: "the book should have an option to lock the page while the practice menu
    // is open"). Jumps (Contents, a link, Show in Book) still move it. On by default on the computer too (the owner's
    // choice, 2026-12-16), as on the phone ("block the book while any practice tab is open").
    bool lockPageWhilePracticing = true;
    // Gemini is the only engine that sends text over the internet: Use Gemini off keeps every book offline. The old
    // "offline_only" switch did the same and was merged into it on 2026-11-23 (a saved one turns Gemini off).
    QStringList offlineBooks;         // book ids kept offline (Gemini isn't asked about them)
    QStringList pageDirections;       // "bookId=rtl" / "bookId=ltr": a book's page direction chosen by hand
    bool useGemini = true;
    QString geminiModel;              // empty: the default (latest Flash-Lite)
    // Gemini only for Explain This Sentence: words, passages and the paragraphs alongside come from the engines
    // after it (the owner's request, 2026-11-27: explanations from Gemini, the rest from the offline dictionaries
    // and translator).
    bool geminiExplainOnly = false;
    bool useLmStudio = true;
    QString lmStudioAddress = QStringLiteral("http://localhost:1234");
    QString lmStudioModel;            // empty: whichever model is loaded in LM Studio
    // Sync (Settings > Sync): on its own at the start, when a book opens or closes, every few minutes and on quitting,
    // once signed in with Google. The account's name and address are kept only to show which one is signed in.
    bool syncAuto = true;
    QString syncDeviceName;           // empty: this computer's name
    QString syncAccountName, syncAccountEmail;
    // The books themselves (Sync step 4): each book's file uploaded once to the same Drive folder (Upload Books), and
    // a book from another device downloaded when opened, or all of them at once (Download All Books).
    bool syncUploadBooks = true;
    bool syncDownloadAll = false;
    bool syncMobileData = false;      // the phone: books also move over mobile data (off: only on Wi-Fi)
    bool useDictionary = true;        // the offline dictionary, when one is installed
    bool useOfflineTranslator = true; // the offline sentence translator (Bergamot), when downloaded

    // Languages (Settings > General, and the welcome on the first start): the reader's own language (the app's text
    // and the engines' answers), and the languages the reader reads and practises (their packs downloaded).
    QString readerLanguage = QStringLiteral("en");
    QStringList practiceLanguages;
    bool welcomeShown = false;        // the welcome (languages and packs) was shown once

    // Audio: Hear Pronunciation and Read Aloud, with the voices installed on this computer.
    int speechRatePct = 0;            // -100 (slowest) .. 100 (fastest); 0: the voice's normal speed
    int speechVolumePct = 100;        // 0..100
    // A word (or a phrase of up to four) looked up is read aloud in the book's language as its answer is asked for (the
    // owner's request, 2026-12-15: "auto reads a word aloud when I translate it ... with on as default").
    bool readWordsAloud = true;
    QStringList speechVoices;         // "es=Microsoft Sabina Desktop": a language's voice; none: the system's choice

    // The phone: a tap on a word selects it (a long press and drag still selects several); off, a tap shows the menu as
    // before (the owner's request, 2026-11-29: tap rather than tap-and-hold, by default).
    bool tapSelectsWord = true;
    // The phone's heights, dragged (the owner's request, 2026-12-06), in percent of the screen: the translation sheet
    // (0: as tall as its answer, at most 60%) and Practice under the book.
    int lookupSheetPct = 0;
    int practiceDockPct = 50;
    // Practice under the book pulled (or flicked) all the way up: over the whole page (the owner's request, 2026-12-16);
    // dragged down again, it takes the height it is let go at.
    bool practiceDockFull = false;
    bool narrowMargins = false;   // the phone's narrower default margins were set (once)
    int lookSheetPct = 0;   // Text and Layout on the phone (0: half the screen)
    int cardSheetPct = 0;   // the Dictionary card (0: as tall as its entry, at most 70%; dragged since 2026-12-10)

    // Practice > Translate: the engine it asks ("Gemini", "LM Studio", an offline one's name); empty: Automatic, the
    // order of Settings > Translation. Only there (the owner's request, 2026-11-29).
    QString practiceTranslateEngine;

    // The phone's status and navigation bars as last seen ("left,top,right,bottom"), upright and turned sideways: known
    // before the first picture, or the library starts under the clock and jumps down (MobileApp::recallInsets).
    QString barsUpright;
    QString barsSideways;

    // Practice (flashcards)
    // The side a card shows first: "recognize" (the book's language; you say the meaning) or "recall" (the meaning; you
    // say the word). One choice, Show First (the owner's request, 2026-12-16: "a single box toggle like 'spanish or
    // english first?'"; three check boxes before, with Definition → Word, taken out the same day).
    QStringList practiceDirections = {QStringLiteral("recognize")};
    bool practiceTyped = false;       // type the answer instead of flipping the card
    bool practiceSentenceFront = false;   // the sentence it came from on the front too
    // No longer offered: saved passages are always practised (the owner, 2026-12-16: "we always want to include longer
    // passages"). Kept so old files still read.
    bool practicePassages = true;
    // A card's word in the book's language is read aloud as its side shows (the owner's request, 2026-12-16: "the
    // flashcards should read the spanish word aloud automatically with a toggle to turn it off just like while
    // reading"); its own switch, in the card's read-aloud settings.
    bool readCardsAloud = true;
    // Practice's start page: its sections (what, cards, advanced) in the order dragged, and the ones folded (Advanced
    // at first: the owner's request, 2026-12-16).
    QStringList practiceCardOrder;
    QStringList practiceCardsFolded = {QStringLiteral("advanced")};
    bool practiceHighlights = true;   // highlighted words (up to 4) join the word log, without a lookup
    // Switched back on once (the owner's choice, 2026-12-18: it had been off since 2026-12-10 unnoticed, and 703
    // highlighted words never joined the Word List): a settings file saved before has no practice_highlights_on_again.
    bool practiceHighlightsOnAgain = true;
    // Looked-up words join the word log too (off: only highlights do, the owner's choice of 2026-11-26).
    bool practiceLookups = false;
    // Each word saved to the word log is asked of Gemini Flash with its sentence a moment later (Redefine in Context for
    // the new words; the owner's choice, 2026-12-10). Nothing without a Gemini key.
    bool defineInContext = true;
    int practiceNewPerDay = 20;      // no longer offered (every card is practised); kept so old files still read
    QString practiceOrder = QStringLiteral("random");   // random, alphabetical, newest, oldest, book
    // How long a word or passage waits for Gemini, and for LM Studio, before the next engine answers (ms; 0: as
    // long as it takes). Settings > Translation.
    int geminiWaitMs = 2500;
    int lmStudioWaitMs = 2500;
    // The order the engines are asked in, first to last ("gemini", "lmstudio", "dictionary", "translator"): when one
    // has no answer (or doesn't answer in time), the next is asked; the Word List always comes last. Empty: the usual
    // order. Settings > Translation > Translation Order, and the phone's Settings › Translation Order (the owner's
    // request, 2026-12-06).
    QStringList translationOrder;
    static QStringList translationOrderKeys();             // the usual order
    QStringList translationOrderOrDefault() const;          // every key once, in the order chosen
    // The Word List's order: recent, newest, oldest, az, za, meaning, meaning-za, book, book-reverse, lookups,
    // lookups-least, starred, review, review-latest.
    QString wordListSort = QStringLiteral("recent");
    // The Word List's column widths, dragged ("200,300,200,60,90,110"; empty: the defaults), beside the book and with
    // room (the full window or the panel maximized).
    QString wordListColumns, wordListColumnsWide;

    // Files
    QString lastFolder;
    QStringList shortcuts;            // "command-id=Ctrl+X" overrides of the default shortcuts
    QStringList mouseShortcuts;       // "command-id=Back": mouse buttons that run commands
    QStringList libraryFolders;       // folders added with Add Folder: checked for new books at every start

    bool load(const QString& path);
    bool save(const QString& path) const;
};
