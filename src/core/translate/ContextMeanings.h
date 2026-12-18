// Redefine in Context (the owner's request, 2026-12-10: "for every word that I've captured in my word list so far, I want
// to redefine that word using the Gemini definition with the entire sentence in context of that translation ... I want
// distinct definitions ... you're going to have to check every single sentence from every single word"). Every sentence
// each word was read in (its own sentence, and each place's: a place kept without one gets it from its book's text) is
// asked of Gemini Flash, never Flash-Lite ("Use Flash, not the lite version, I want accuracy"), in questions of about
// kSentencesPerQuestion sentences. What the word means in each sentence is kept with that place (its meaning, part of
// speech and the sentence in the reader's language); a meaning the word doesn't have yet is added to its meanings (Gemini
// says which of the meanings it has is the same sense), so each word ends with its distinct meanings. The one shown is
// the meaning in its own sentence (the one its flashcard shows), unless it was chosen by hand.
// Asked sentences are marked (a place's "ctx", the word's context_checked), so a run can stop and go on later, and run
// again for new words. Each word is written at once, the way it was going to an undo file first.
// New words are defined in context by themselves (the owner's choice, 2026-12-10: "should newly highlighted words be
// defined in context automatically from now on?" "yes"): defineSoon() waits a moment for the words saved after it, then
// asks them together. Remove Unused Meanings (the owner's choice, the same day, for the meanings a word had before its
// sentences were asked: "old wrong meanings stay as other meanings ... a cleanup?" "yes") takes away the other meanings
// none of a word's asked sentences uses, once all of them were asked.
#pragma once

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QUrl>

class QNetworkAccessManager;
class QTimer;

namespace core {

class Library;
class WordLog;

class ContextMeanings : public QObject {
    Q_OBJECT
public:
    static constexpr const char* kModel = "gemini-3.5-flash";
    // About 0.5 s a sentence (measured 2026-12-10 with the owner's words: 37 sentences, 16.5 s, 4,300 tokens; 28
    // sentences, 14 s, 2026-12-12). 80 a question since 2026-12-12: Google's free plan allows only about 20 Flash questions a
    // day (the owner's run stopped after 2 questions that day), so fewer, bigger questions: about 60 for the owner's words
    // instead of 158. An answer cut short for length is split in two (MAX_TOKENS), never asked again whole.
    static constexpr int kSentencesPerQuestion = 80;
    static constexpr int kMaxOutputTokens = 32768;   // 80 sentences' answers, about 10,000 tokens, and room for thinking
    static constexpr double kSecondsPerSentence = 0.55;
    static constexpr int kAtOnce = 2;          // questions on their way at a time
    static constexpr int kTrialWords = 20;
    static constexpr int kTimeoutMs = 180000;  // an answer longer than Google's queue (about 35 s) and the writing

    ContextMeanings(WordLog* words, Library* library, QObject* parent = nullptr);

    void setKey(const QString& key) { m_key = key.trimmed(); }
    bool hasKey() const { return !m_key.isEmpty(); }
    // Where each word goes before it is changed (one JSON line each: WordLog::undoContext), and where the whole library
    // is copied once before a run changes anything (SQLite's VACUUM INTO). Empty: none.
    void setUndoFile(const QString& path) { m_undoFile = path; }
    void setBackupFile(const QString& path) { m_backupFile = path; }
    // A log of what each run asked and what Google answered (the time, the kind of run, counts, HTTP statuses, Google's
    // reasons; no key, no sentence), so a run that went wrong can be read about afterwards (the owner's report,
    // 2026-12-12: Try 20 Words finished no word, and nothing said why). Kept under kLogBytes (older lines in .old).
    static constexpr qint64 kLogBytes = 512 * 1024;
    void setLogFile(const QString& path) { m_logFile = path; }
    QString logFile() const { return m_logFile; }
    QString undoFile() const { return m_undoFile; }
    // Every word an undo list has put back as it was (WordLog::undoContext). Returns how many.
    int undo(const QString& undoFile);

    // One sentence of a word: its own sentence and/or the places read in it.
    struct Sentence {
        QString text;
        bool own = false;
        struct At {
            QString book;      // the place: its book's fingerprint, spine and start
            int spine = -1, start = 0;
            bool read = false; // its sentence read from the book now (the place had none)
        };
        QList<At> places;
    };
    struct Word {
        int id = 0;
        QString text, headword, language;
        QString shown;          // its meaning now
        QStringList others;     // its other meanings now
        bool edited = false;    // its meaning chosen by hand: kept as the one shown
        QList<Sentence> sentences;   // the ones not asked yet
    };
    // What is left to ask: each word with a sentence not asked yet, the Word List's order (the newest first). A place
    // whose book isn't here, or whose place isn't in its text, is left out (counted in unreadable()). `limit` words at
    // most (-1: all); `only`: these words only (none: every word).
    QList<Word> collect(int limit = -1, const QSet<int>& only = {});
    int unreadable() const { return m_unreadable; }

    // New words, defined in context by themselves: each word saved (a highlight, a lookup) waits kAutoDelayMs for the
    // ones saved after it, then they are asked together, as a run asks (after a run going on, or Google's daily
    // allowance renewed). Without a key nothing is asked. Their undo list is the day's context-auto-undo-<day>.jsonl in
    // `folder` (no copy of the library for a few words; Undo Last Run is for the runs started by hand).
    static constexpr int kAutoDelayMs = 20000;
    void setAutoFolder(const QString& folder) { m_autoFolder = folder; }
    void defineSoon(int wordId);
    bool isAuto() const { return m_auto; }
    int waitingWords() const { return int(m_pending.size()); }
    static void setAutoDelayForTests(int ms) { s_autoDelayMs = ms; }

    // Remove Unused Meanings: the other meanings of each word whose sentences were all asked that none of them uses
    // (the meaning shown always stays). A word whose meaning was chosen by hand and whose own sentence is no place's is
    // left as it is (the meaning in its own sentence isn't known then).
    struct Unused {
        int wordId = 0;
        QString word, shown;
        QStringList before, after, removed;   // its other meanings now, the ones it keeps, the ones taken away
    };
    QList<Unused> unusedMeanings();
    // Takes them away (not while a run goes on): the library copied first to `backupFile`, each word as it was to
    // `undoFile` (Undo Last Run puts them back). Returns how many words changed; -1: the copy failed (nothing changed).
    int removeUnused(const QList<Unused>& words, const QString& undoFile, const QString& backupFile);

    // A run over everything left, or a trial: kTrialWords words (the ten with the most sentences, then the newest),
    // asked but written nowhere (changes() says what would change). One at a time.
    bool start();
    bool startTrial(int words = kTrialWords);
    // Stop: nothing more is asked; the questions already on their way are waited for (isStopping), and an answer that
    // comes back whole is saved; then the run ends. With nothing on its way: at once.
    void stop();
    bool isStopping() const { return m_stopping; }
    int questionsOnTheWay() const { return m_onTheWay; }
    bool isRunning() const { return m_running; }
    bool isTrial() const { return m_trial; }
    int totalWords() const { return m_totalWords; }
    int doneWords() const { return m_doneWords; }
    int totalSentences() const { return m_totalSentences; }
    int doneSentences() const { return m_doneSentences; }
    int failedWords() const { return m_failedWords; }
    QString status() const { return m_status; }
    // Google's free allowance for today used up while new words were defined by themselves: when they are asked (while
    // the app is open); invalid: not waiting for it. A run started by hand never waits: it stops.
    QDateTime resumesAt() const { return m_resumesAt; }
    // The daily limit reached in the last run (the owner's choice, 2026-12-18: said plainly, and a run stops): what
    // happened, in a sentence or two without "Daily limit reached"; when the allowance renews; how many questions a
    // day Google allows (0: not said). Empty or invalid: the last run didn't reach it (cleared when a run starts).
    QString limitMessage() const { return m_limitMessage; }
    QDateTime limitRenewsAt() const { return m_limitAt; }
    int limitPerDay() const { return m_limitPerDay; }

    // What changed (a trial: what would change), word by word.
    struct Change {
        int wordId = 0;
        QString word;
        QString shownBefore, shownAfter;
        QStringList othersBefore, othersAfter;
        QStringList inSentences;   // "meaning · «sentence»", one per sentence asked
    };
    QList<Change> changes() const { return m_changes; }

    // The question about these words (in their language, answered in `to`), and the answer's shape.
    static QString question(const QList<Word>& words, const QString& to);
    static QString systemPrompt(const QString& to);
    static QJsonObject answerSchema();
    // A word's answer made into its change: the meanings it ends with, and each place's meaning.
    struct Applied {
        Change change;
        QString partOfSpeech, sentenceTranslation;
        bool ownAsked = false;
        struct PlaceMeaning {
            Sentence::At at;
            QString sentence, meaning, partOfSpeech, translation;
        };
        QList<PlaceMeaning> places;
    };
    static Applied applied(const Word& w, const QJsonObject& answer);

    void setBaseUrlForTests(const QUrl& url) { m_base = url; }
    static void setRetryDelayForTests(int ms) { s_retryMs = ms; }

signals:
    void progress();
    void finished(bool completed, const QString& why);

private:
    struct Question {
        QList<Word> words;
        int tries = 0;
        bool simple = false;   // without the answer's shape and the thinking level (a model that refuses them)
        int serial = 0;        // its number in the log (the same when asked again)
    };
    bool begin(QList<Word> words, bool trial, bool automatic = false);
    void runWaiting();
    void writeLog(const QString& line);
    bool backUp(const QString& file);
    QString undoFileNow() const;
    void askNext();
    void send(Question q);
    void answered(const Question& q, const QJsonObject& answer);
    static QJsonObject parseAnswer(const QJsonObject& reply, QString* finish, int* chars = nullptr);
    void finishStopping();
    bool m_stopping = false;
    int m_savedWhileStopping = 0;
    void putBack(const Question& q, int delayMs);
    void end(bool completed, const QString& why);
    QString stamp() const;

    WordLog* m_words;
    Library* m_library;
    QNetworkAccessManager* m_net;
    QTimer* m_resume;
    QTimer* m_soon;            // the new words saved, asked after a moment
    QSet<int> m_pending;       // the new words waiting
    bool m_auto = false;       // the run (or the one waiting for the daily allowance) is of new words
    QString m_key, m_undoFile, m_backupFile, m_autoFolder, m_logFile;
    QString m_lastProblem;                  // the last failure's reason (said with the words that got no answer)
    QHash<int, QList<int>> m_flyingWords;   // the questions on their way (by serial): their words
    int m_serial = 0;
    QUrl m_base;
    QList<Question> m_queue;
    int m_onTheWay = 0;
    bool m_running = false, m_trial = false;
    int m_totalWords = 0, m_doneWords = 0, m_totalSentences = 0, m_doneSentences = 0, m_failedWords = 0;
    int m_failuresInARow = 0;
    int m_unreadable = 0;
    qint64 m_runId = 0;   // a reply from a run stopped before is dropped
    QDateTime m_resumesAt;
    QDateTime m_limitAt;        // the daily allowance renews (the limit reached in the last run)
    int m_limitPerDay = 0;
    QString m_limitMessage;
    QString m_status;
    QList<Change> m_changes;
    static inline int s_retryMs = 5000;
    static inline int s_autoDelayMs = kAutoDelayMs;
};

}  // namespace core
