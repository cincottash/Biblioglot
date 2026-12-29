// Plays an audiobook (core/audio/Audiobook) as one book: its files one after the other, chapters, skips, speed, a sleep
// timer, and the place it was left at. Shared by the desktop's window and the phone's app; what makes the sound is behind
// Engine, so the tests need no speakers.
#pragma once

#include "core/audio/Audiobook.h"

#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>

class AudiobookPlayer : public QObject {
    Q_OBJECT
public:
    // One file at a time.
    class Engine : public QObject {
    public:
        using QObject::QObject;
        virtual void load(const QString& file, qint64 fromMs) = 0;   // ready to play from there
        virtual void play() = 0;
        virtual void pause() = 0;
        virtual void seek(qint64 ms) = 0;
        virtual void setSpeed(double speed) = 0;                      // the voice keeps its pitch
        virtual void setVolume(double volume) = 0;                    // 0..1
        virtual qint64 position() const = 0;
        std::function<void(qint64)> onLength;       // the file's exact length, once it is known
        std::function<void()> onMoved;              // position() changed
        std::function<void()> onEnd;                // the file is over
        std::function<void(const QString&)> onError;
    };
    static Engine* systemEngine(QObject* parent);   // null in a build without Qt Multimedia

    struct Saved {                                   // what is kept of a book between two openings
        QString file;                                // the part, from the book's folder ("CD 1/02.mp3"): holds when it is moved
        qint64 ms = 0;
        double progress = 0;                         // 0..1
        int speed = 100;                             // percent
        bool finished = false;
    };

    explicit AudiobookPlayer(Engine* engine, QObject* parent = nullptr);   // takes the engine
    ~AudiobookPlayer() override;

    // How a book's files are found: by default a folder or file of this computer. Called on a thread of its own.
    using Opener = std::function<core::audio::Audiobook(const QString& path, const std::atomic<bool>* stop)>;
    void setOpener(Opener o) { m_opener = std::move(o); }

    // Reads the book's files in the background, then stands at the place it was left at (`saved`), paused, or plays.
    void open(const QString& folderOrFile, const Saved& saved, bool playAtOnce);
    void close();
    // Asked to keep the place: every ten seconds of listening, at each pause and jump, at the end, when it is closed and
    // when the player is destroyed (what it writes to has to outlive the player).
    std::function<void(const QString& path, const Saved&)> keep;

    bool isOpening() const { return m_opening; }
    bool isOpen() const { return !m_book.isEmpty(); }
    const core::audio::Audiobook& book() const { return m_book; }
    QString path() const { return m_path; }
    bool isPlaying() const { return m_playing; }
    bool isFinished() const { return m_finished; }
    QString problem() const { return m_problem; }

    core::audio::Place place() const { return m_at; }
    qint64 time() const { return m_book.timeAt(m_at); }          // since the beginning
    int chapter() const { return m_book.chapterAt(m_at); }

    void play();
    void pause();
    void toggle() { m_playing ? pause() : play(); }
    // The app itself says something (a word read aloud): the audiobook waits, and goes on a moment after it.
    void giveWay(bool speaking);
    void goTo(core::audio::Place p);
    void goToTime(qint64 ms) { goTo(m_book.placeAt(ms)); }
    void skip(qint64 ms) { goToTime(time() + ms); }              // across the files
    void goToChapter(int i);
    void nextChapter();
    void previousChapter();                                       // this chapter's beginning, or the one before

    int speed() const { return m_speed; }                         // percent
    void setSpeed(int percent);
    static constexpr int kSlowest = 50, kFastest = 300;
    void setVolume(double v);

    // The sleep timer: pauses after so many minutes of listening, or at the chapter's end. Fades out over its last seconds.
    void sleepAfter(int minutes);
    void sleepAtChapterEnd();
    void stayAwake();
    bool isSleepSet() const { return m_sleepAtChapterEnd || m_sleepLeft > 0; }
    bool sleepsAtChapterEnd() const { return m_sleepAtChapterEnd; }
    qint64 sleepLeftMs() const;                                   // 0 when it isn't set
    static void setMinuteForTests(int ms) { s_minuteMs = ms; }

signals:
    void changed();        // the book, playing or not, the chapter, the speed, the timer
    void moved();          // only the time

private:
    void load(bool playing);
    void onMoved();
    void onEnd();
    void onTick();
    void keepPlace();
    void setPlaying(bool on);
    void fail(const QString& what);

    static inline int s_minuteMs = 60000;
    Engine* m_engine;
    Opener m_opener;
    QString m_path;
    core::audio::Audiobook m_book;
    core::audio::Place m_at;
    int m_loaded = -1;           // the part the engine has
    bool m_playing = false, m_opening = false, m_finished = false;
    QString m_problem;
    int m_speed = 100;
    double m_volume = 1.0;
    qint64 m_sleepLeft = 0;      // ms of listening
    bool m_sleepAtChapterEnd = false;
    int m_sleepChapter = -1;
    QTimer m_tick;
    bool m_waits = false;        // for the app's own voice
    QTimer m_goOn;
    QElapsedTimer m_sinceTick, m_sinceKept;
    std::shared_ptr<std::atomic<bool>> m_stopOpening;
};
