// The sound of a live conversation (core/practice/LiveTalk.h): the microphone and the other side's voice at the same time,
// a few hundredths of a second at a time. Its own voice, coming back through the microphone, isn't taken for the learner's:
// a phone takes the echo out itself (LiveSound.java; an iPad: TalkSoundApple.mm), and core::EchoGate holds back what is left of it, everywhere.
// Nothing is kept or written to a file. Shared by the computer's and the phone's app.
#pragma once

#include "core/practice/LiveTalk.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>

class TalkSound : public QObject {
    Q_OBJECT
public:
    // What records and plays. The microphone's sound: 16-bit mono at core::kSpeechRate; the voice's at LiveTalk::kVoiceRate.
    class Device {
    public:
        virtual ~Device() = default;
        virtual bool open(QString* why) = 0;
        virtual QByteArray read() = 0;                      // what came since the last time
        virtual qsizetype write(const QByteArray& pcm) = 0;    // how much of it was taken
        virtual int waitingMs() = 0;                        // taken, and not heard yet
        virtual void hush() = 0;                            // what waits is dropped
    };

    explicit TalkSound(QObject* parent = nullptr);
    ~TalkSound() override;

    void start();   // asks for the microphone the first time (the phone); started() or failed() follows
    void stop();
    bool isOn() const { return m_device != nullptr; }
    void play(const QByteArray& pcm);
    void hush();
    bool isTalking() const { return m_talking; }        // some of the voice is still to be heard
    double level() const { return m_talking ? m_voiceShown : m_micShown; }   // 0 to 1: whose turn it is

    static void setDeviceForTests(std::function<std::unique_ptr<Device>()> make) { s_make = std::move(make); }
    static constexpr int kTickMs = 20;

signals:
    void started();
    void heard(const QByteArray& pcm);
    void levelChanged();
    void talkingChanged();
    void failed(const QString& why);

private:
    void begin();
    void tick();
    double voiceNow() const;   // how loud the voice is in the room now

    struct Piece {
        qint64 at;      // when it is heard, by m_clock
        double level;
    };
    std::unique_ptr<Device> m_device;
    core::EchoGate m_gate;
    QTimer m_timer;
    QElapsedTimer m_clock;
    QByteArray m_queue;         // the voice still to be handed over
    QList<Piece> m_pieces;
    bool m_talking = false, m_asking = false;
    double m_micShown = 0, m_voiceShown = 0;
    int m_ticks = 0;
    static inline std::function<std::unique_ptr<Device>()> s_make;
};

#ifdef Q_OS_IOS
std::unique_ptr<TalkSound::Device> newAppleTalkDevice();   // TalkSoundApple.mm
#endif

// Sound that comes in pieces, from one rate to another without a seam between two of them.
class RateChanger {
public:
    RateChanger(int from, int to) : m_from(from), m_to(to) {}
    QByteArray through(const QByteArray& pcm16);

private:
    int m_from, m_to;
    qint64 m_at = 0;      // where the next one is, in m_to-ths of a sample of what comes in
    QList<float> m_in;    // not used up yet
};
