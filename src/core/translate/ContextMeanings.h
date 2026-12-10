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
#pragma once

#include <QDateTime>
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
    // About 17 s an answer (measured 2026-12-10 with the owner's words: 37 sentences, 16.5 s, 4,300 tokens).
    static constexpr int kSentencesPerQuestion = 30;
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
    // most (-1: all).
    QList<Word> collect(int limit = -1);
    int unreadable() const { return m_unreadable; }

    // A run over everything left, or a trial: kTrialWords words (the ten with the most sentences, then the newest),
    // asked but written nowhere (changes() says what would change). One at a time.
    bool start();
    bool startTrial(int words = kTrialWords);
    void stop();
    bool isRunning() const { return m_running; }
    bool isTrial() const { return m_trial; }
    int totalWords() const { return m_totalWords; }
    int doneWords() const { return m_doneWords; }
    int totalSentences() const { return m_totalSentences; }
    int doneSentences() const { return m_doneSentences; }
    int failedWords() const { return m_failedWords; }
    QString status() const { return m_status; }
    // Google's free allowance for today used up: when the run goes on by itself (while the app is open); invalid: not
    // waiting for it.
    QDateTime resumesAt() const { return m_resumesAt; }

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
    };
    bool begin(QList<Word> words, bool trial);
    void askNext();
    void send(Question q);
    void answered(const Question& q, const QJsonObject& answer);
    void putBack(const Question& q, int delayMs);
    void end(bool completed, const QString& why);
    QString stamp() const;

    WordLog* m_words;
    Library* m_library;
    QNetworkAccessManager* m_net;
    QTimer* m_resume;
    QString m_key, m_undoFile, m_backupFile;
    QUrl m_base;
    QList<Question> m_queue;
    int m_onTheWay = 0;
    bool m_running = false, m_trial = false;
    int m_totalWords = 0, m_doneWords = 0, m_totalSentences = 0, m_doneSentences = 0, m_failedWords = 0;
    int m_failuresInARow = 0;
    int m_unreadable = 0;
    qint64 m_runId = 0;   // a reply from a run stopped before is dropped
    QDateTime m_resumesAt;
    QString m_status;
    QList<Change> m_changes;
    static inline int s_retryMs = 5000;
};

}  // namespace core
