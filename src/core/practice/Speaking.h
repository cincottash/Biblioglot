// Speak: practice saying the book's language aloud (the owner's request, 2026-12-28: "Add an Ai i can talk to in order to
// practice my pronunciation"), two ways: Repeat After Me (a sentence from the Word List said aloud, and what to change)
// and Conversation (talking about what is being read, one turn at a time).
//
// Gemini listens to each recording and answers in text, which the device's own voice says: no live connection, and a turn
// costs a small part of a cent. A recording is sent when its button is tapped, never by itself, and isn't kept.
//
// Repeat After Me never shows Gemini the sentence with the recording: asked with it (until v0.7.61), it wrote the sentence
// down as heard whatever was said ("El pelo corre por la cama" for "El perro corre por la calle": every word clear). It
// writes down what it hears, the app compares, and only then are tips asked for, without the recording.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace core {

struct WordEntry;

// ---- what is said ----

struct SpeakSentence {
    int wordId = 0;          // 0: one of the app's own (an empty Word List)
    QString word;            // "crujir"
    QString text;            // "Las tablas crujían bajo sus botas."
    QString translation;     // in the reader's language; empty when it isn't known
};
// The sentences to say, from the Word List's words in this language: each word's own sentence, once. A long one is cut to
// the part around its word (then without its translation). `seed`: their order (0: the list's own).
QList<SpeakSentence> speakSentences(const QList<WordEntry>& words, const QString& language, quint32 seed = 0);
// A few simple ones, for a Word List without any.
QList<SpeakSentence> starterSentences(const QString& language, const QString& readerLanguage);
// What the conversation opens with (no question to Gemini until something is said).
QString conversationOpening(const QString& language);

// ---- what came back ----

struct SpokenWord {
    int start = 0, length = 0;   // in the sentence
    bool clear = true;
    QString heard, tip;          // for one that wasn't
};
QList<SpokenWord> wordsOf(const QString& sentence);

struct SpokenCheck {             // Repeat After Me
    bool speech = false;         // something was said
    QString heard;               // as it sounded
    QList<SpokenWord> words;
    bool tipsComing = false;     // how to say the words that weren't clear is being asked for
    int clearWords() const;
};
// What was heard, against the sentence: a word heard as another one, or not at all, isn't clear. Words that sound the same
// are the same one (in Spanish: tuvo and tubo, "a ver" and "haber"); words said besides the sentence's don't count.
SpokenCheck compareHeard(const QString& sentence, const QString& heard, const QString& language);

struct SpokenTurn {              // Conversation
    bool mine = false;
    QString text;                // what was said (mine: as it was heard)
    QString note;                // mine: what to change; empty: clear
    QString translation;         // the other side's, in the reader's language
};

// What the conversation knows: what is being read, and words learned lately.
struct SpeakTopic {
    QString language;            // the language spoken
    QString bookTitle, bookAuthor;
    QStringList words;
};

// ---- sound ----

// 16-bit mono sound: the size Gemini listens at (16,000 samples a second).
constexpr int kSpeechRate = 16000;
QByteArray wavFile(const QByteArray& pcm, int rate = kSpeechRate);
// The loudest moment, 0 to 1 (a recording of nothing isn't sent).
double loudest(const QByteArray& pcm);
constexpr double kSilence = 0.02;
// A quiet recording made louder (a phone's microphone keeps speech far below what it can hold).
QByteArray louder(const QByteArray& pcm);

// ---- asking ----

class SpeakCoach : public QObject {
    Q_OBJECT
public:
    explicit SpeakCoach(QObject* parent = nullptr);

    void setKey(const QString& key) { m_key = key.trimmed(); }
    bool hasKey() const { return !m_key.isEmpty(); }
    void setModel(const QString& model) { m_model = model.trimmed(); }

    using Checked = std::function<void(const SpokenCheck& check, const QString& problem)>;
    using Answered = std::function<void(const SpokenTurn& mine, const SpokenTurn& reply, const QString& problem)>;
    // One question at a time: another one takes the place of the one on its way (whose answer is dropped).
    // check() answers twice when a word wasn't clear: at once with the words marked (tipsComing), and again with the tips.
    // Between the two isAsking() is false: the next try needn't wait for them.
    void check(const QString& sentence, const QString& language, const QByteArray& pcm, Checked done);
    void answer(const SpeakTopic& topic, const QList<SpokenTurn>& before, const QByteArray& pcm, Answered done);
    void cancel();
    bool isAsking() const { return m_asking; }

    // The questions and their answers' shapes (tests).
    static QString listenPrompt(const QString& language, const QString& to);
    static QString tipsPrompt(const SpokenCheck& check, const QString& sentence, const QString& language, const QString& to);
    static QString talkSystemPrompt(const SpeakTopic& topic, const QString& to);
    static void addTips(SpokenCheck& check, const QJsonObject& answer);

    static void setHedgeMsForTests(int ms) { s_hedgeMs = ms; }

    // The conversation has models of its own, whatever translates words: the smallest one (fast, and all a word needs)
    // misheard clear speech and answered like a phrase book (the owner's report, 2026-12-28).
    static constexpr const char* kTalkModel = "gemini-flash-latest";
    static constexpr const char* kTalkOther = "gemini-3.5-flash";
    static constexpr int kTimeoutMs = 45000;
    // No answer after this long: asked once more alongside, on a connection of its own, and the first answer counts. A
    // phone's connection dies without a word while it sleeps or changes from Wi-Fi to mobile data, and the question sat
    // on it for 45 s (the owner's report, 2026-12-28: "it took forever to check").
    static constexpr int kHedgeMs = 2500, kHedgeTalkMs = 5000;
    static constexpr qint64 kIdleMs = 30000;   // connections unused for longer aren't used again
    static constexpr int kMaxTries = 3;
    static constexpr int kTurnsKept = 16;   // of the conversation, sent with each question
    static constexpr int kTips = 4;         // words a tip is asked for: the first ones

private:
    using Reply = std::function<void(const QJsonObject& answer, const QString& problem)>;
    // One question, whatever number of times it is sent.
    struct Question {
        QJsonObject body, schema;
        QString model, other;    // the one asked, and the one asked when it is busy or silent
        QString thinking = QStringLiteral("minimal");
        int hedgeMs = kHedgeMs;
        int maxTokens = 1024;
        bool quiet = false;      // isAsking() stays false
        Reply done;
        int number = 0, tries = 0, running = 0;
        bool simple = false;     // without the answer's shape
    };
    void ask(Question q);
    void send(const std::shared_ptr<Question>& q, const QString& model);
    QString checkModel() const;

    QNetworkAccessManager* m_net;
    QList<QPointer<QNetworkReply>> m_replies;
    qint64 m_lastUsed = 0;   // by the clock on the wall: others stand still while a phone sleeps
    static inline int s_hedgeMs = 0;
    QString m_key, m_model;
    QUrl m_base;
    bool m_asking = false;
    int m_question = 0;   // the one whose answer counts
};

}  // namespace core
