// The live conversation of Speak (the owner's request, 2026-12-28: "I would imagine that it was live to begin with. It's
// kind of weird just sending it back and forth"): the microphone's sound goes to Gemini as it is spoken, and its voice
// comes back as sound, over one connection (a WebSocket) that stays open while the two talk. What each of them says comes
// as text too. Nothing here records or plays: that is TalkSound's (src/app/TalkSound.h).
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

class QWebSocket;

namespace core {

class LiveTalk : public QObject {
    Q_OBJECT
public:
    explicit LiveTalk(QObject* parent = nullptr);
    ~LiveTalk() override;

    struct Start {
        QString key;
        QString system;     // who it is and how it talks (SpeakCoach::talkSystemPrompt)
        QString language;   // the one spoken ("es")
        QString begin;      // what has it say the first words
    };
    void start(const Start& s);
    void stop();                       // nothing more comes, not even ended()
    bool isOn() const { return m_on; }
    bool isReady() const { return m_ready; }
    // The microphone's sound: 16-bit mono at core::kSpeechRate, as it comes. What comes before the connection stands is
    // kept and sent then.
    void hear(const QByteArray& pcm);

    static constexpr const char* kModel = "gemini-live-1";
    static constexpr int kVoiceRate = 24000;       // 16-bit mono, as Gemini's voice comes
    static constexpr int kPiece = 1280;            // 40 ms of the microphone's sound, sent at once
    static constexpr int kKeptBefore = 2 * 16000 * 5;
    static constexpr int kAnswerMs = 8000;         // the connection stands within this time, or another one is made
    static constexpr int kMostTries = 2;

    static QJsonObject setup(const Start& s, const QString& handle);
    static void setAnswerMsForTests(int ms) { s_answerMs = ms; }
    int tokens() const { return m_tokens; }        // used so far, as Gemini counts them

signals:
    void ready();
    void heardText(const QString& piece);          // what the learner said, piece by piece
    void saidText(const QString& piece);           // what Gemini says
    void voice(const QByteArray& pcm);
    void tip(const QString& word, const QString& advice);   // how a word is said better
    void interrupted();                            // the learner spoke: Gemini stopped, and what is left of its voice goes
    void turnOver();
    void ended(const QString& problem);            // by itself: the connection is gone

private:
    void open();
    void close();
    void read(const QByteArray& message);
    void lost(int code, const QString& reason);
    void end(const QString& problem);
    void send(const QJsonObject& o);
    void sendSound(bool all);

    Start m_start;
    QPointer<QWebSocket> m_socket;
    QUrl m_base;
    QTimer m_waiting;
    QByteArray m_sound;        // not sent yet
    QString m_handle;          // goes on with the same conversation on another connection
    bool m_on = false, m_reached = false, m_ready = false, m_begun = false;
    int m_tries = 0, m_tokens = 0;
    static inline int s_answerMs = 0;
};

// The app's own voice comes back through the microphone when it is played aloud, and would interrupt itself. While the
// voice plays, only something clearly louder than its echo is let through: the learner talking over it. How loud the echo
// is differs from device to device (none with headphones, little on a phone that takes it out itself), so it is learned.
class EchoGate {
public:
    // The microphone's sound as it goes on to Gemini, `voice` being how loud the app's voice plays now (0: silent): itself,
    // or silence of the same length. When the gate opens, the moment before is let through too (the first syllable).
    QByteArray through(const QByteArray& pcm, double voice);
    void reset() { *this = EchoGate(); }
    bool isOpen() const { return m_open; }
    static double level(const char* pcm, qsizetype bytes);   // 0 to 1: the mean of a short piece, not its loudest moment

    static constexpr int kFrame = 640;          // 20 ms
    static constexpr int kLearning = 30;        // frames of the app's voice, at first
    static constexpr int kSure = 6;             // frames as loud as that are somebody talking
    static constexpr int kKept = 25;            // frames let through when it opens
    static constexpr double kQuiet = 0.015;     // nobody talks as quietly as this

private:
    QByteArray m_rest, m_held;
    double m_echo = 0;    // the microphone's level for the voice's
    int m_learned = 0, m_loud = 0;
    bool m_open = true;
};

}  // namespace core
