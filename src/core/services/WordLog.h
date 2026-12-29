// The word log and practice cards, in the library database.
// - Every word or passage looked up is logged: one entry per word (by its dictionary form, so "tenía" and
//   "tengo" are one entry, "tener"), with its meaning, definition, the last sentence and place it was seen, and
//   how often it was looked up. A hand-edited meaning is never replaced by a later lookup.
// - Practice cards: one per word and direction (book language -> English, English -> book language, definition
//   -> word, sentence with a gap -> word), each with its spaced-repetition state, created when first practised.
#pragma once

#include "core/practice/Scheduler.h"

#include <QDateTime>
#include <QHash>
#include <QSet>

#include <functional>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

class QObject;
class QSqlDatabase;

namespace core {

class Library;
struct Annotation;
struct TranslationResult;

struct WordSeenAt;

struct WordEntry {
    int id = 0;
    QString language;          // "es"
    QString text;              // as it was selected ("tenía")
    QString lemma;             // dictionary form ("tener"); empty when it is the text itself
    bool passage = false;      // more than a few words
    QString translation, partOfSpeech, definition, sentence, sentenceTranslation, note, userNote;
    QString meaningLanguage = QStringLiteral("en");   // the language the meaning is in (the reader's, when saved)
    QStringList alternatives;
    bool edited = false;       // the meaning was changed by hand
    bool starred = false;
    int bookId = 0;
    QString bookTitle, cfi, pageLabel, chapter;
    int spine = -1, start = 0, end = 0;
    int lookups = 1;
    QDateTime added, lastSeen;
    // Every place it was looked up or highlighted (WordLog::places): how many, and how many besides the place and the
    // book above (bookTitle, pageLabel: not always the latest place, 2026-12-10). The Word List's Book and Page show
    // "+N ▾" for the others (the owner's request, 2026-12-10).
    int placeCount = 0, otherPlaces = 0, otherBooks = 0;
    // Its own sentence redefined in context (ContextMeanings): the model and the day ("gemini-3.5-flash 2026-12-10");
    // empty: not yet.
    QString contextChecked;
    // Whether one of its places (WordSeenAt) is the place above.
    bool isShownPlace(const WordSeenAt& p) const;

    QString headword() const { return lemma.isEmpty() ? text : lemma; }
};

// Where a lookup happened, for the log entry.
struct WordPlace {
    int bookId = 0;
    QString bookTitle, cfi, pageLabel, chapter, language;
    int spine = -1, start = 0, end = 0;
    QString sentence;
};

// A place a word was looked up or highlighted (the Word List's right-click > Places; the owner's request, 2026-12-08).
// Kept in the word's row as a JSON list; the book is named by its content hash, the same book on every device.
struct WordSeenAt {
    QString bookHash;
    int bookId = 0;            // this device's book with that hash; 0 when it isn't in this library
    QString bookTitle, cfi, pageLabel, chapter, sentence;
    int spine = -1, start = 0, end = 0;
    int times = 1;             // looked up or highlighted here this many times
    QDateTime seen;            // the last time
    // What the word means in this place's sentence, its part of speech there and the sentence in the reader's language
    // (Redefine in Context: ContextMeanings); `contextChecked` the model and day ("gemini-3.5-flash 2026-12-10"),
    // empty when it wasn't asked yet.
    QString meaning, partOfSpeech, sentenceTranslation, contextChecked;
};

// What Redefine in Context changes in one word (WordLog::applyContext).
struct ContextUpdate {
    QString translation;              // the meaning shown; empty: unchanged
    QStringList alternatives;         // its other meanings, in order
    QString partOfSpeech;             // empty: unchanged
    QString sentenceTranslation;      // its own sentence in the reader's language; empty: unchanged
    QString checked;                  // its own sentence asked: the model and day; empty: unchanged
    struct Place {
        QString book;                 // its book's fingerprint, spine and start: which of the word's places
        int spine = -1, start = 0;
        QString sentence;             // read from the book when the place had none; empty: unchanged
        QString meaning, partOfSpeech, sentenceTranslation, checked;
    };
    QList<Place> places;
};

// A deck of words (WordLog::decks).
struct Deck {
    int id = 0;
    QString name;
    int words = 0;   // how many are in it
};

struct PracticeCard {
    int id = 0;
    int wordId = 0;
    QString direction;         // see WordLog::directions()
    practice::CardMemory memory;
    bool suspended = false;
};

struct PracticeCounts {
    int words = 0;             // practisable words (passages only when included)
    int dueNow = 0;            // cards to review now (learning and review)
    int newAvailable = 0;      // words with no card yet in a chosen direction, or new cards
    int newToday = 0;          // new cards already started today
    int learned = 0;           // cards in review state
};

class WordLog {
public:
    explicit WordLog(Library* library);
    bool isOpen() const;

    static QStringList directions() { return {"recognize", "recall", "definition", "cloze"}; }

    // Logs a lookup (adds the word or updates it). Returns the entry's id, 0 when nothing was logged.
    int record(const TranslationResult& r, const WordPlace& place, const QDateTime& now = QDateTime::currentDateTimeUtc());
    // Logs a highlighted word without a lookup: `meaning` is the offline dictionary's answer, or has only `text`
    // (then the word waits for a meaning: practised Spanish -> English only, with a Look Up button on the card).
    // Not counted as a lookup; never replaces a meaning the word already has.
    // `lookedUp`: the word was highlighted from its lookup (the card, or right after it): a new entry counts that
    // lookup (the owner's report, 2026-12-07: words always looked up before highlighting showed 0 lookups).
    int mark(const TranslationResult& meaning, const WordPlace& place, const QDateTime& now = QDateTime::currentDateTimeUtc(),
             bool lookedUp = false);
    // A lookup of a word already in the Word List, when lookups aren't added to it (Practice > Add Looked-Up Words
    // off): counted on its entry, its place kept and made the latest (Go to Word). Returns the entry's id, 0 when the
    // word isn't there.
    int countLookup(const TranslationResult& r, const QString& language, const QDateTime& now = QDateTime::currentDateTimeUtc(),
                    const WordPlace& place = WordPlace());
    // Every place the word was looked up or highlighted, the latest first (the most recent kMaxPlaces). Places are kept
    // since 2026-12-08; for the words saved before, the last place and the word's highlights (fillPlacesOnce).
    QList<WordSeenAt> places(int wordId) const;
    static constexpr int kMaxPlaces = 200;
    // Two lists of places as one (sync, and two entries of one word merged): one place each, the later time and the
    // larger count of the two; the latest first. Either may be empty or not JSON. A place's sentence and what Redefine
    // in Context found there come from either copy that has them.
    static QString combinedPlaces(const QString& a, const QString& b);
    // Redefine in Context's result for one word, written at once (its meanings, its own sentence's translation, and
    // each place asked). `undoFile`: the word as it was goes there first (one JSON line), for undoContext. Marked as a
    // choice (edited): a later lookup doesn't replace it.
    bool applyContext(int wordId, const ContextUpdate& u, const QString& undoFile = QString());
    // Puts back every word an undo file has, as it was before (its meanings, part of speech, sentence translation,
    // places). Returns how many.
    int undoContext(const QString& undoFile);
    // Once on each device: the words saved before places were kept get their last place and the places of their
    // highlights. Returns how many words got places; -1 when done before.
    int fillPlacesOnce();
    // A lookup's answer for one entry (the Look Up button on a card): its meaning, unless edited by hand.
    bool fillMeaning(int wordId, const TranslationResult& r, bool countsAsLookup = true);
    // One of the word's other meanings (alternatives) made the one shown (the Word List's meanings drop-down; the
    // owner's request, 2026-12-08): the one shown before goes first among the others. Kept as a choice (edited), so a
    // later lookup doesn't replace it. False when it isn't one of the word's other meanings.
    bool chooseMeaning(int wordId, const QString& meaning);
    // A meaning typed or chosen from an engine's answers made the one shown (Change Meaning; the owner's request,
    // 2026-12-08): the one shown before goes first among the others, then the word's other meanings, then `more` (the
    // chosen engine's other meanings), each once, at most kMaxMeanings. Kept as a choice (edited). False when nothing
    // changes or the meaning is empty.
    bool setMeaning(int wordId, const QString& meaning, const QStringList& more = {});
    static constexpr int kMaxMeanings = 20;
    // The words a lookup could still give a meaning (none yet, not a passage, never changed by hand), newest first:
    // Find Missing Meanings.
    QList<int> wordsWithoutMeaning() const;
    // The words with no meaning yet (highlighted where no dictionary knew them: "se enfurece"), given the meaning
    // `meaningOf` finds now (the offline dictionary's), without counting a lookup. Returns how many got one.
    // `after` (a word's id, 0 to begin): only the words after it, for about maxMs, then left at the last one asked for;
    // -1 when none is left.
    int fillMissingMeanings(const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                            int* after = nullptr, int maxMs = 0);
    // The same a few words at a time, the screen staying quick meanwhile (after the app starts); done(how many).
    void fillMissingMeaningsSlowly(QObject* context, const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                                   const std::function<void(int)>& done, int after = 0, int filled = 0);
    // Add Missing Highlights (the owner's choice, 2026-12-18: Add Highlighted Words to the Word List had been off since
    // 2026-12-10 unnoticed, and 703 highlighted words never joined): the highlights of a word or short phrase (up to 4
    // words) that no Word List word has (by its key, its text or a form of it, as a highlight is matched when saved),
    // oldest first. A highlight whose word was removed from the Word List after it was made isn't offered (removed on
    // purpose). Each distinct word once, with all its highlights.
    struct MissingHighlight {
        QString text, language;            // the words as highlighted; the book's language
        QList<WordPlace> places;           // each highlight of it, oldest first
        QList<QDateTime> times;            // when each was made
    };
    QList<MissingHighlight> missingHighlights();
    // Adds them as highlights add a word (Library::copy first is the caller's), each dated by its first highlight and
    // seen at its last, so Newest First puts them where they were highlighted. `meaningOf`: the offline dictionary's
    // meaning, or none. A place without its sentence gets it from its book. The new words' ids go to `undoFile` first
    // (one a line), for undoAddedHighlights. Returns how many words were added.
    int addMissingHighlights(const QList<MissingHighlight>& list,
                             const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                             const QString& undoFile);
    // Takes away the words an Add Missing Highlights run added (their ids in `undoFile`), unless they were practised,
    // looked up or changed since. Returns how many went; the file is renamed .undone.
    int undoAddedHighlights(const QString& undoFile);
    // The dictionary forms missingHighlights() kept, asked again (the dictionaries opened or changed).
    void forgetHighlightForms() { m_highlightKeys.clear(); }
    // SQLite's own copy of the whole library into `path` (never over a file there).
    bool copyLibrary(const QString& path) const;
    QList<WordEntry> words(int bookId = 0) const;   // newest first; 0: all books
    WordEntry word(int id) const;
    // A saved word with a meaning, found by how it was read ("tenía") or by its dictionary form ("tener"), in any
    // capitals; id 0 when there is none. For answering offline from what was looked up before. Only a meaning in
    // `meaningLanguage` (empty: the reader's language now): a Spanish reader never gets an English one saved before.
    WordEntry find(const QString& language, const QString& text, const QString& lemma = QString(),
                   const QString& meaningLanguage = QString()) const;
    bool update(const WordEntry& e);                 // meaning, note, star; marks the meaning as edited
    void remove(int id);                             // with its cards and their history
    // A highlight taken away (the owner's request, 2026-12-28: "Removing highlight should remove it from word list";
    // chosen: "keep the other entries but delete the entry I removed the highlight of, not all instances of that word"):
    // the place it gave its word goes, on the other devices too; the word itself, with its cards, only when that was its
    // last place. `highlight` is the annotation as it was. Undone by restoreHighlighted with what this returns.
    struct Unhighlighted {
        QString word;              // empty: no word of the Word List was at the highlight
        bool wordRemoved = false;  // its last place: the word went too
        QStringList places;        // the places that went (book, spine and start)
        QString highlight;         // the highlight itself, for sync::restoreDeleted (kept here by the apps)
        QJsonObject before;        // the word's row (and, when it went, its cards, reviews and decks) from before
    };
    Unhighlighted removeHighlighted(const Annotation& highlight);
    // What happened to the word in between stays (looked up again, practised, its own note): only what went comes back.
    bool restoreHighlighted(const Unhighlighted& what);
    // Book and Page, and Go to Word, show the latest of the word's places (the one they showed went). False: it has none.
    static bool showLatestPlace(QSqlDatabase db, int wordId);
    // A word's places without those taken away since they were last seen; `removed`: when the place with this key
    // (placeKey: book, spine and start) was, else empty.
    static QString withoutRemovedPlaces(const QString& places, const std::function<QString(const QString& placeKey)>& removed);
    static bool hasPlace(const QString& places, const QString& placeKey);
    int count() const;
    QList<QPair<int, QString>> booksWithWords() const;   // (book id, title), by title

    // Decks (the owner's request, 2026-12-10: "highlight words from my word list ... and make a flashcard set out of it,
    // so I can study custom words ... a card deck which I can either save or just use temporarily"): words chosen in the
    // Word List, under a name; one chosen in Practice's Words From gives only its words (Filter::words). Synced (by
    // name, their words by key: sync::installDeckSync). Names are unique, whatever their capitals.
    QList<Deck> decks() const;                         // by name
    int createDeck(const QString& name);               // 0 when the name is empty or taken
    bool renameDeck(int id, const QString& name);      // false when the name is empty or taken
    void deleteDeck(int id);                           // the deck only: its words stay in the Word List
    int addToDeck(int deckId, const QList<int>& wordIds);   // how many were not in it yet
    void removeFromDeck(int deckId, const QList<int>& wordIds);
    QSet<int> deckWords(int deckId) const;
    Deck deck(int id) const;                           // id 0 when there is none

    // Practice. `bookId` 0: all books. Passages are left out unless `passages`, or unless the words are chosen (`words`).
    struct Filter {
        QStringList directions = {"recognize"};
        int bookId = 0;
        bool passages = false;
        bool starredOnly = false;
        bool onlyWords = false;   // only `words` (a deck, or the words chosen for one session)
        QSet<int> words;
    };
    PracticeCounts counts(const Filter& f, const QDateTime& now) const;
    // The next cards for a session: learning cards that are due, reviews that are due, then new cards up to
    // `newLimit` for today. Cards are created here for words that have none yet in a chosen direction.
    QList<PracticeCard> session(const Filter& f, int newLimit, const QDateTime& now, int maxCards = 200);
    // Every card the filter allows (cards made for words that have none yet in a chosen direction), in `order`:
    // "random", "alphabetical", "newest", "oldest" or "book" (each book's words in reading order). No daily limits:
    // a session goes through them all (the owner's choice, 2026-11-23).
    QList<PracticeCard> allCards(const Filter& f, const QString& order, const QDateTime& now);
    int practisableCount(const Filter& f) const;   // how many cards allCards() would give
    static QStringList orders() { return {"random", "alphabetical", "newest", "oldest", "book"}; }
    PracticeCard card(int id) const;
    QList<PracticeCard> cardsFor(int wordId) const;
    void saveReview(const PracticeCard& before, const PracticeCard& after, practice::Rating rating, const QDateTime& now);
    void setSuspended(int cardId, bool on);
    void resetCards(int wordId);                     // start over: the word's cards become new again
    int reviewCount() const;

    // Export: tab-separated, UTF-8, one row per word, for Anki's import or a spreadsheet.
    bool exportTsv(const QString& path, int bookId, QString* error) const;

    // The same word however it was read (the owner's requests, 2026-12-07: "los tobillos" and "tobillo" are one word;
    // verb forms are compared by their infinitive): its matching key is the word without its leading article, in its
    // dictionary form: the offline dictionary's (the lemmatizer: the app's, for every word log; "aflojaron",
    // "astillada": aflojar, astillar), else the answer's own (lemma), else the word. Lookups, highlights and finding a
    // saved meaning all match by it.
    // The lemmatizer: the word's dictionary form, the reading `hint` (an answer's lemma) names when the word can be read
    // so; "" when the dictionary has the word as it is, or doesn't know it (OfflineDictionary::dictionaryForm).
    using Lemmatizer = std::function<QString(const QString& word, const QString& language, const QString& hint)>;
    static void setLemmatizer(Lemmatizer lemmatizer);
    // The rule the keys are made by; keys made by an older one are made again once (2: verb forms by their infinitive,
    // 2026-12-07).
    static constexpr int kKeysVersion = 2;
    static QString matchKey(const QString& text, const QString& lemma, const QString& language);
    // The Word List's search: what was typed, in the word, its dictionary form, its meanings (accents ignored); or
    // the same word read another way ("los tobillos" finds "tobillo"). Both apps' Word List.
    class Search {
    public:
        explicit Search(const QString& typed);
        bool matches(const WordEntry& w) const;
    private:
        QString m_typed, m_needle;
        mutable QHash<QString, QString> m_keys;   // the typed words' matching key, by language
    };
    // Every word's matching key filled in, and the words that turn out to be the same merged into one: lookups added
    // up, the meaning and the star kept, each direction's card kept (the one practised more). After the app starts and
    // after a sync (another device's words). Keys made by an older rule (kKeysVersion) are made again first, once the
    // dictionary answers, and each word is shown by its dictionary form ("astillada": astillar). Returns how many
    // entries were merged into others.
    int mergeSameWords();
    // Once on each device (the owner's request, 2026-12-07): Looked Up was 0 for words looked up and highlighted
    // while lookups weren't added to the Word List. Each word's count becomes at least how many times it is
    // highlighted (in any book, matched as above: "los tobillos" counts for "tobillo"); a higher count stays. Before
    // and after of every word changed go to `undoFile` (tab-separated). Returns how many words changed; -1 when done
    // already. `force` runs it again (tests).
    int lookupsFromHighlights(const QString& undoFile, bool force = false);
    // Once on each device for each rule of the keys (kKeysVersion), before the Word List's one-time changes (words
    // merged, meanings filled, Looked Up raised): a copy of the whole library at `path` (SQLite's VACUUM INTO), to undo
    // them by. True when copied now; false when copied before, or the file is there already, or it failed.
    bool copyLibraryOnce(const QString& path);

private:
    void setMatchKey(int wordId, const QString& language, const QString& key);
    int save(const TranslationResult& r, const WordPlace& place, const QDateTime& now, bool lookup, bool lookedUp = false);
    // The place added to the word's places (the same place again: its count and time).
    void addPlace(int wordId, const WordPlace& place, const QDateTime& now);
    QString m_connection;
    // Every word, the one seen last first, kept between calls: reading them all took most of the time of opening the
    // Word List, Practice and even a book (0.1 s each time for 3,800 words on a fast PC, several times per screen; the
    // owner's report of a laggy phone, 2026-12-28). The database itself notes each word changed (a trigger, whoever
    // changes it: a sync too), and only those are read again.
    const QList<WordEntry>& allWords() const;
    mutable QList<WordEntry> m_all;
    mutable qint64 m_allSeen = -1;       // the last change noted that m_all has; -1: not read yet
    mutable qint64 m_allOutside = -1;    // changes by another connection (SQLite's data_version)
    // missingHighlights(): each highlighted text's matching key and key (language + '|' + text -> the two), asked of
    // the dictionary once (about 1 s for the owner's 4,000 highlights otherwise, at every count).
    QHash<QString, QPair<QString, QString>> m_highlightKeys;
};

// A sentence as HTML with the word in bold (Word Details, both apps): each whole-word use (any capitals) of the first of
// `forms` the sentence has (the word as read, then its dictionary form); the rest escaped.
QString sentenceWithWordHtml(const QString& sentence, const QStringList& forms);

}  // namespace core
