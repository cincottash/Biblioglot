// The microphone, for Speak (core/practice/Speaking.h): records one answer at a time and plays one back (Hear Me). The
// sound stays in memory, never in a file, and is replaced by the next one. Shared by the computer's and the
// phone's app; without Qt Multimedia it says that recording isn't available.
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>

#include <memory>

class QBuffer;
class QIODevice;
class QTimer;

class VoiceRecorder : public QObject {
    Q_OBJECT
public:
    explicit VoiceRecorder(QObject* parent = nullptr);
    ~VoiceRecorder() override;

    // Asks for the microphone the first time (the phone), then records until stop(), or until maxMs is over.
    void start(int maxMs = 30000);
    void stop();      // recorded() follows
    void cancel();    // what was recorded is dropped; the recording before it stays
    bool isRecording() const { return m_recording; }
    double level() const { return m_level; }   // 0 to 1: how loud it is now

    // The last recording: 16-bit mono at core::kSpeechRate. Empty: none yet.
    QByteArray recording() const { return m_last; }
    void clear();
    void play(const QByteArray& pcm);   // as recording() gives it
    void stopPlaying();
    bool isPlaying() const { return m_playing; }

    // Tests: what the microphone "hears", instead of the real one (and nothing is played aloud).
    void setInputForTests(const QByteArray& pcm) { m_fake = pcm; m_faked = true; }
    void setProblemForTests(const QString& why) { m_fakeProblem = why; m_faked = true; }

    // Sound of any rate, channels and sample type as 16-bit mono at another rate, and back.
    static QByteArray toMono16(const QByteArray& data, int rate, int channels, int bytesPerSample, bool floating, int toRate);

signals:
    void changed();                      // recording, level or playing
    void recorded();                     // stopped: recording() is the new one
    void failed(const QString& why);     // no microphone, or not allowed

private:
    void begin(int maxMs);
    void fail(const QString& why);
    void takeInput();
    void setLevel(const QByteArray& pcm);
    void closeInput();

    struct Sound;
    std::unique_ptr<Sound> m_sound;      // Qt Multimedia's parts
    QByteArray m_raw, m_last, m_fake;
    QString m_fakeProblem;
    bool m_faked = false;
    bool m_recording = false, m_playing = false, m_asking = false;
    double m_level = 0;
    QTimer* m_limit;
    QTimer* m_fakePlay;
};
