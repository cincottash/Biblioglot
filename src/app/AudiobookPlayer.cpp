#include "AudiobookPlayer.h"

#include <QFileInfo>
#include <QtConcurrent>

#ifdef HAVE_MULTIMEDIA
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QUrl>
#endif

using core::audio::Audiobook;
using core::audio::Place;

namespace {
constexpr int kTickMs = 500;
constexpr qint64 kKeepEveryMs = 10000;
constexpr qint64 kFadeMs = 8000;          // the sleep timer's end
constexpr qint64 kChapterStartMs = 3000;  // Previous this soon after a chapter's beginning: the one before

#ifdef HAVE_MULTIMEDIA
class SystemEngine : public AudiobookPlayer::Engine {
public:
    explicit SystemEngine(QObject* parent) : Engine(parent)
    {
        m_player.setAudioOutput(&m_out);
        connect(&m_player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus s) {
            if (s == QMediaPlayer::LoadedMedia || s == QMediaPlayer::BufferedMedia) {
                if (m_player.duration() > 0 && onLength) onLength(m_player.duration());
                // A place given before the file was ready.
                if (m_from >= 0) {
                    const qint64 from = std::exchange(m_from, -1);
                    if (from > 0) m_player.setPosition(from);
                }
            } else if (s == QMediaPlayer::EndOfMedia && onEnd) {
                onEnd();
            }
        });
        connect(&m_player, &QMediaPlayer::positionChanged, this, [this] {
            if (m_from < 0 && onMoved) onMoved();
        });
        connect(&m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error e, const QString& what) {
            if (e == QMediaPlayer::NoError || !onError) return;
            // Windows has no player for Ogg files, for example.
            const QString kind = QFileInfo(m_player.source().toLocalFile()).suffix().toUpper();
            onError(e == QMediaPlayer::FormatError && !kind.isEmpty() ? AudiobookPlayer::tr("This computer can't play %1 files.").arg(kind) : what);
        });
    }
    void load(const QString& file, qint64 fromMs) override
    {
        m_from = fromMs;
        m_player.setSource(QUrl::fromLocalFile(file));
    }
    void play() override { m_player.play(); }
    void pause() override { m_player.pause(); }
    void seek(qint64 ms) override
    {
        if (m_from >= 0) m_from = ms;   // not ready yet
        else m_player.setPosition(ms);
    }
    void setSpeed(double speed) override { m_player.setPlaybackRate(speed); }
    void setVolume(double v) override { m_out.setVolume(float(v)); }
    qint64 position() const override { return m_from >= 0 ? m_from : m_player.position(); }

private:
    QMediaPlayer m_player;
    QAudioOutput m_out;
    qint64 m_from = -1;
};
#endif

}  // namespace

AudiobookPlayer::Engine* AudiobookPlayer::systemEngine(QObject* parent)
{
#ifdef HAVE_MULTIMEDIA
    return new SystemEngine(parent);
#else
    Q_UNUSED(parent)
    return nullptr;
#endif
}

AudiobookPlayer::AudiobookPlayer(Engine* engine, QObject* parent) : QObject(parent), m_engine(engine)
{
    m_engine->setParent(this);
    m_engine->onMoved = [this] { onMoved(); };
    m_engine->onEnd = [this] { onEnd(); };
    m_engine->onError = [this](const QString& e) { fail(e); };
    m_engine->onLength = [this](qint64 ms) {
        // The header's figure was a guess (an MP3 of varying bit rate that doesn't say): the real one from now on.
        if (m_loaded < 0 || m_loaded >= m_book.parts.size() || ms <= 0 || m_book.parts[m_loaded].ms == ms) return;
        m_book.parts[m_loaded].ms = ms;
        emit changed();
    };
    m_tick.setInterval(kTickMs);
    connect(&m_tick, &QTimer::timeout, this, &AudiobookPlayer::onTick);
    m_goOn.setSingleShot(true);
    m_goOn.setInterval(500);   // several words one after the other: not a syllable of the audiobook between them
    connect(&m_goOn, &QTimer::timeout, this, &AudiobookPlayer::play);
}

AudiobookPlayer::~AudiobookPlayer()
{
    if (m_stopOpening) *m_stopOpening = true;
    m_engine->onMoved = nullptr;
    m_engine->onEnd = nullptr;
    m_engine->onError = nullptr;
    m_engine->onLength = nullptr;
    if (isOpen()) keepPlace();
}

void AudiobookPlayer::open(const QString& folderOrFile, const Saved& saved, bool playAtOnce)
{
    close();
    m_path = folderOrFile;
    m_opening = true;
    m_speed = qBound(kSlowest, saved.speed, kFastest);
    m_stopOpening = std::make_shared<std::atomic<bool>>(false);
    emit changed();
    QtConcurrent::run([folderOrFile, opener = m_opener, stop = m_stopOpening] {
        return opener ? opener(folderOrFile, stop.get()) : core::audio::openAudiobook(folderOrFile, stop.get());
    })
        .then(this, [this, saved, playAtOnce, stop = m_stopOpening](const Audiobook& b) {
            if (*stop) return;   // closed, or another book opened meanwhile
            m_opening = false;
            if (b.isEmpty()) return fail(b.missing ? tr("The audiobook's folder isn't there.") : tr("There is nothing to play here."));
            m_book = b;
            // The place by the file's name; one heard to its end starts again.
            m_at = {};
            if (!saved.finished)
                for (int i = 0; i < m_book.parts.size(); ++i)
                    if (m_book.parts[i].name == saved.file) m_at = {i, qMax<qint64>(0, saved.ms)};
            m_engine->setSpeed(m_speed / 100.0);
            m_engine->setVolume(m_volume);
            load(playAtOnce);
            emit changed();
            emit moved();
        });
}

void AudiobookPlayer::close()
{
    if (m_stopOpening) *m_stopOpening = true;
    if (isOpen()) {
        if (m_playing) m_engine->pause();
        keepPlace();
    }
    m_tick.stop();
    m_goOn.stop();
    m_waits = false;
    m_book = {};
    m_path.clear();
    m_at = {};
    m_loaded = -1;
    m_playing = m_opening = m_finished = false;
    m_problem.clear();
    stayAwake();
    emit changed();
}

void AudiobookPlayer::load(bool playing)
{
    if (m_at.part < 0 || m_at.part >= m_book.parts.size()) return;
    if (m_loaded != m_at.part) {
        m_loaded = m_at.part;
        m_engine->load(m_book.parts[m_loaded].file, m_at.ms);
    } else {
        m_engine->seek(m_at.ms);
    }
    if (playing) m_engine->play();
    setPlaying(playing);
}

void AudiobookPlayer::setPlaying(bool on)
{
    if (on == m_playing) return;
    m_playing = on;
    if (on) {
        m_sinceTick.start();
        m_sinceKept.start();
        m_tick.start();
    } else {
        m_tick.stop();
    }
    emit changed();
}

void AudiobookPlayer::play()
{
    m_waits = false;
    m_goOn.stop();
    if (!isOpen() || m_playing) return;
    m_problem.clear();
    if (m_finished) {   // heard to the end: from the beginning
        m_finished = false;
        m_at = {};
    }
    m_engine->setVolume(m_volume);
    load(true);
}

void AudiobookPlayer::giveWay(bool speaking)
{
    if (speaking) {
        const bool goingOn = m_goOn.isActive();
        m_goOn.stop();
        if (m_playing) pause();
        else if (!goingOn) return;   // paused already, not by this
        m_waits = true;
    } else if (m_waits) {
        m_waits = false;
        m_goOn.start();
    }
}

void AudiobookPlayer::pause()
{
    m_waits = false;   // paused by the listener: it stays so
    m_goOn.stop();
    if (!m_playing) return;
    m_engine->pause();
    setPlaying(false);
    keepPlace();
}

void AudiobookPlayer::goTo(Place p)
{
    if (!isOpen()) return;
    p.part = qBound(0, p.part, int(m_book.parts.size()) - 1);
    p.ms = qMax<qint64>(0, p.ms);
    if (const qint64 length = m_book.parts[p.part].ms; length > 0) p.ms = qMin(p.ms, length);
    m_finished = false;
    m_at = p;
    if (m_sleepAtChapterEnd) m_sleepChapter = chapter();   // the end of the chapter gone to
    load(m_playing);
    keepPlace();
    emit changed();
    emit moved();
}

void AudiobookPlayer::goToChapter(int i)
{
    if (i >= 0 && i < m_book.chapters.size()) goTo(m_book.chapters[i].from);
}

void AudiobookPlayer::nextChapter() { goToChapter(chapter() + 1); }

void AudiobookPlayer::previousChapter()
{
    const int now = chapter();
    if (now < 0) return;
    const bool atStart = time() - m_book.timeAt(m_book.chapters[now].from) < kChapterStartMs;
    goToChapter(atStart ? qMax(0, now - 1) : now);
}

void AudiobookPlayer::setSpeed(int percent)
{
    percent = qBound(kSlowest, percent, kFastest);
    if (percent == m_speed) return;
    m_speed = percent;
    m_engine->setSpeed(percent / 100.0);
    if (isOpen()) keepPlace();
    emit changed();
}

void AudiobookPlayer::setVolume(double v)
{
    m_volume = qBound(0.0, v, 1.0);
    m_engine->setVolume(m_volume);
}

void AudiobookPlayer::onMoved()
{
    if (m_loaded != m_at.part || !isOpen()) return;
    const int before = chapter();
    m_at.ms = qMax<qint64>(0, m_engine->position());
    const int now = chapter();
    if (m_playing && m_sleepAtChapterEnd && now != m_sleepChapter) {
        stayAwake();
        pause();
        return;
    }
    if (now != before) emit changed();
    emit moved();
}

void AudiobookPlayer::onEnd()
{
    if (!isOpen() || m_loaded != m_at.part) return;
    m_at.ms = m_book.parts[m_at.part].ms;
    if (m_at.part + 1 < m_book.parts.size()) {
        const int before = m_sleepAtChapterEnd ? m_sleepChapter : -1;
        m_at = {m_at.part + 1, 0};
        const bool sleep = before >= 0 && chapter() != before;
        if (sleep) stayAwake();
        const bool playing = m_playing && !sleep;
        if (sleep) setPlaying(false);
        load(playing);
        keepPlace();
        emit changed();
        emit moved();
        return;
    }
    m_finished = true;
    stayAwake();
    setPlaying(false);
    keepPlace();
    emit changed();
    emit moved();
}

void AudiobookPlayer::onTick()
{
    const qint64 passed = m_sinceTick.restart();
    if (m_sleepLeft > 0) {
        m_sleepLeft -= passed;
        if (m_sleepLeft <= 0) {
            m_sleepLeft = 0;
            pause();   // first: the full volume must not be heard
            m_engine->setVolume(m_volume);
            return;
        }
        if (m_sleepLeft < kFadeMs) m_engine->setVolume(m_volume * double(m_sleepLeft) / kFadeMs);
        emit moved();
    }
    if (m_sinceKept.elapsed() >= kKeepEveryMs) keepPlace();
}

void AudiobookPlayer::keepPlace()
{
    m_sinceKept.start();
    if (!keep || !isOpen() || m_at.part >= m_book.parts.size()) return;
    keep(m_path, {m_book.parts[m_at.part].name, m_at.ms, m_finished ? 1.0 : m_book.progressAt(m_at), m_speed, m_finished});
}

void AudiobookPlayer::sleepAfter(int minutes)
{
    stayAwake();
    m_sleepLeft = qint64(qMax(0, minutes)) * s_minuteMs;
    emit changed();
}

void AudiobookPlayer::sleepAtChapterEnd()
{
    stayAwake();
    if (chapter() < 0) return;
    m_sleepAtChapterEnd = true;
    m_sleepChapter = chapter();
    emit changed();
}

void AudiobookPlayer::stayAwake()
{
    if (!isSleepSet()) return;
    m_sleepLeft = 0;
    m_sleepAtChapterEnd = false;
    m_sleepChapter = -1;
    m_engine->setVolume(m_volume);
    emit changed();
}

qint64 AudiobookPlayer::sleepLeftMs() const
{
    if (m_sleepLeft > 0) return m_sleepLeft;
    if (!m_sleepAtChapterEnd || m_sleepChapter < 0) return 0;
    const qint64 left = m_book.timeAt(m_book.chapters[m_sleepChapter].from) + m_book.chapterMs(m_sleepChapter) - time();
    return qMax<qint64>(0, left * 100 / m_speed);
}

void AudiobookPlayer::fail(const QString& what)
{
    m_problem = what.isEmpty() ? tr("This file can't be played.") : what;
    m_opening = false;
    if (m_playing) {
        m_engine->pause();
        setPlaying(false);
    }
    if (isOpen()) keepPlace();
    emit changed();
}
