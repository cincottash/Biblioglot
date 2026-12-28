#include "VoiceRecorder.h"

#include "core/practice/Speaking.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QMediaDevices>
#if QT_CONFIG(permissions)
#include <QPermissions>
#endif
#endif

#ifdef HAVE_MULTIMEDIA
struct VoiceRecorder::Sound {
    std::unique_ptr<QAudioSource> source;
    QPointer<QIODevice> in;
    QAudioFormat format;
    std::unique_ptr<QAudioSink> sink;
    QBuffer out;
};

namespace {
bool isFloat(const QAudioFormat& f) { return f.sampleFormat() == QAudioFormat::Float; }

// 16-bit mono at core::kSpeechRate as the speakers want it.
QByteArray fromMono16(const QByteArray& pcm, const QAudioFormat& to)
{
    const auto* in = reinterpret_cast<const qint16*>(pcm.constData());
    const qsizetype n = pcm.size() / 2;
    const auto frames = qsizetype(double(n) * to.sampleRate() / core::kSpeechRate);
    QByteArray out(frames * to.bytesPerFrame(), 0);
    char* p = out.data();
    for (qsizetype i = 0; i < frames; ++i) {
        const double at = double(i) * core::kSpeechRate / to.sampleRate();
        const auto k = qsizetype(at);
        const double a = k < n ? in[k] : 0, b = k + 1 < n ? in[k + 1] : a;
        const double v = (a + (b - a) * (at - double(k))) / 32768.0;
        for (int c = 0; c < to.channelCount(); ++c) {
            switch (to.sampleFormat()) {
            case QAudioFormat::Float: { const auto s = float(v); std::memcpy(p, &s, 4); break; }
            case QAudioFormat::Int32: { const auto s = qint32(v * 2147483647.0); std::memcpy(p, &s, 4); break; }
            case QAudioFormat::UInt8: *p = char(quint8(std::clamp(v * 127.0 + 128.0, 0.0, 255.0))); break;
            default: { const auto s = qint16(v * 32767.0); std::memcpy(p, &s, 2); break; }
            }
            p += to.bytesPerSample();
        }
    }
    return out;
}
}  // namespace
#else
struct VoiceRecorder::Sound {};
#endif

VoiceRecorder::VoiceRecorder(QObject* parent) : QObject(parent), m_limit(new QTimer(this)), m_fakePlay(new QTimer(this))
{
    m_limit->setSingleShot(true);
    connect(m_limit, &QTimer::timeout, this, &VoiceRecorder::stop);
    m_fakePlay->setSingleShot(true);
    connect(m_fakePlay, &QTimer::timeout, this, &VoiceRecorder::stopPlaying);
}

VoiceRecorder::~VoiceRecorder() = default;

QByteArray VoiceRecorder::toMono16(const QByteArray& data, int rate, int channels, int bytesPerSample, bool floating, int toRate)
{
    if (rate <= 0 || channels <= 0 || bytesPerSample <= 0) return {};
    const qsizetype frame = qsizetype(channels) * bytesPerSample, n = data.size() / frame;
    // Every sample as the mean of its channels, -1 to 1.
    QList<float> mono(n);
    const char* p = data.constData();
    for (qsizetype i = 0; i < n; ++i) {
        double sum = 0;
        for (int c = 0; c < channels; ++c, p += bytesPerSample) {
            if (floating && bytesPerSample == 4) {
                float v;
                std::memcpy(&v, p, 4);
                sum += v;
            } else if (bytesPerSample == 4) {
                qint32 v;
                std::memcpy(&v, p, 4);
                sum += v / 2147483648.0;
            } else if (bytesPerSample == 2) {
                qint16 v;
                std::memcpy(&v, p, 2);
                sum += v / 32768.0;
            } else {
                sum += (quint8(*p) - 128) / 128.0;
            }
        }
        mono[i] = float(sum / channels);
    }
    const auto count = qsizetype(double(n) * toRate / rate);
    QByteArray out(count * 2, 0);
    auto* o = reinterpret_cast<qint16*>(out.data());
    const double step = double(rate) / toRate;
    for (qsizetype i = 0; i < count; ++i) {
        // Downwards: the mean of the samples this one stands for (what is too high for the new rate would otherwise be
        // heard as noise). Upwards: between the two beside it.
        const double from = double(i) * step;
        double v = 0;
        if (step > 1.0) {
            const auto a = qsizetype(from), b = std::max(a + 1, std::min(n, qsizetype(from + step)));
            for (qsizetype k = a; k < b; ++k) v += mono[std::min(k, n - 1)];
            v /= double(b - a);
        } else {
            const auto k = qsizetype(from);
            const double x = mono[std::min(k, n - 1)], y = mono[std::min(k + 1, n - 1)];
            v = x + (y - x) * (from - double(k));
        }
        o[i] = qint16(std::clamp(v, -1.0, 1.0) * 32767.0);
    }
    return out;
}

void VoiceRecorder::fail(const QString& why)
{
    m_asking = false;
    closeInput();
    if (m_recording) {
        m_recording = false;
        m_level = 0;
        emit changed();
    }
    emit failed(why);
}

void VoiceRecorder::start(int maxMs)
{
    if (m_recording || m_asking) return;
    stopPlaying();
    if (m_faked) {
        if (!m_fakeProblem.isEmpty()) return fail(m_fakeProblem);
        return begin(maxMs);
    }
#ifdef HAVE_MULTIMEDIA
#if QT_CONFIG(permissions)
    const QMicrophonePermission microphone;
    const Qt::PermissionStatus status = qApp->checkPermission(microphone);
    if (status == Qt::PermissionStatus::Undetermined) {
        m_asking = true;
        qApp->requestPermission(microphone, this, [this, maxMs](const QPermission& p) {
            if (!m_asking) return;   // canceled meanwhile
            m_asking = false;
            if (p.status() == Qt::PermissionStatus::Granted) begin(maxMs);
            else fail(tr("Biblioglot isn't allowed to use the microphone. Allow it in the system's settings to use Speak."));
        });
        return;
    }
    if (status == Qt::PermissionStatus::Denied)
        return fail(tr("Biblioglot isn't allowed to use the microphone. Allow it in the system's settings to use Speak."));
#endif
    begin(maxMs);
#else
    fail(tr("This version of Biblioglot can't record sound."));
#endif
}

void VoiceRecorder::begin(int maxMs)
{
    m_raw.clear();
#ifdef HAVE_MULTIMEDIA
    if (!m_faked) {
        const QAudioDevice device = QMediaDevices::defaultAudioInput();
        if (device.isNull()) return fail(tr("No microphone was found."));
        QAudioFormat f;
        f.setSampleRate(core::kSpeechRate);
        f.setChannelCount(1);
        f.setSampleFormat(QAudioFormat::Int16);
        if (!device.isFormatSupported(f)) f = device.preferredFormat();   // made into the same sound afterwards
        if (!m_sound) m_sound = std::make_unique<Sound>();
        m_sound->format = f;
        m_sound->source = std::make_unique<QAudioSource>(device, f);
        m_sound->in = m_sound->source->start();
        if (!m_sound->in || m_sound->source->error() != QAudio::NoError)
            return fail(tr("The microphone can't be used at the moment. Another program may be using it."));
        connect(m_sound->in, &QIODevice::readyRead, this, &VoiceRecorder::takeInput);
    }
#endif
    m_recording = true;
    m_level = 0;
    m_limit->start(maxMs);
    if (m_faked) setLevel(m_fake);
    emit changed();
}

void VoiceRecorder::takeInput()
{
#ifdef HAVE_MULTIMEDIA
    if (!m_sound || !m_sound->in) return;
    const QByteArray more = m_sound->in->readAll();
    if (more.isEmpty()) return;
    m_raw += more;
    const QAudioFormat& f = m_sound->format;
    setLevel(toMono16(more, f.sampleRate(), f.channelCount(), f.bytesPerSample(), isFloat(f), core::kSpeechRate));
    emit changed();
#endif
}

void VoiceRecorder::setLevel(const QByteArray& pcm)
{
    // Quiet speech is seen too: the root of the loudest moment, falling slowly.
    m_level = std::max(std::sqrt(core::loudest(pcm)), m_level * 0.8);
}

void VoiceRecorder::closeInput()
{
    m_limit->stop();
#ifdef HAVE_MULTIMEDIA
    if (m_sound && m_sound->source) {
        if (m_sound->in) m_sound->in->disconnect(this);
        m_sound->source->stop();
        m_sound->source.reset();
        m_sound->in = nullptr;
    }
#endif
}

void VoiceRecorder::stop()
{
    if (!m_recording) return;
    if (m_faked) {
        m_last = m_fake;
    } else {
#ifdef HAVE_MULTIMEDIA
        takeInput();
        const QAudioFormat& f = m_sound->format;
        m_last = toMono16(m_raw, f.sampleRate(), f.channelCount(), f.bytesPerSample(), isFloat(f), core::kSpeechRate);
#endif
    }
    m_raw.clear();
    closeInput();
    m_recording = false;
    m_level = 0;
    emit changed();
    emit recorded();
}

void VoiceRecorder::cancel()
{
    m_asking = false;
    if (!m_recording) return;
    m_raw.clear();
    closeInput();
    m_recording = false;
    m_level = 0;
    emit changed();
}

void VoiceRecorder::clear()
{
    cancel();
    stopPlaying();
    if (m_last.isEmpty()) return;
    m_last.clear();
    emit changed();
}

void VoiceRecorder::play(const QByteArray& pcm)
{
    if (pcm.isEmpty() || m_recording) return;
    stopPlaying();
    if (m_faked) {
        m_playing = true;
        m_fakePlay->start(50);
        emit changed();
        return;
    }
#ifdef HAVE_MULTIMEDIA
    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) return;
    QAudioFormat f;
    f.setSampleRate(core::kSpeechRate);
    f.setChannelCount(1);
    f.setSampleFormat(QAudioFormat::Int16);
    if (!device.isFormatSupported(f)) f = device.preferredFormat();
    if (!m_sound) m_sound = std::make_unique<Sound>();
    m_sound->out.close();
    m_sound->out.setData(fromMono16(pcm, f));
    m_sound->out.open(QIODevice::ReadOnly);
    m_sound->sink = std::make_unique<QAudioSink>(device, f);
    connect(m_sound->sink.get(), &QAudioSink::stateChanged, this, [this](QAudio::State s) {
        if (s == QAudio::IdleState) QTimer::singleShot(0, this, &VoiceRecorder::stopPlaying);   // played to its end
    });
    m_sound->sink->start(&m_sound->out);
    m_playing = true;
    emit changed();
#endif
}

void VoiceRecorder::stopPlaying()
{
    m_fakePlay->stop();
    if (!m_playing) return;
    m_playing = false;
#ifdef HAVE_MULTIMEDIA
    if (m_sound && m_sound->sink) {
        m_sound->sink->disconnect(this);
        m_sound->sink->stop();
        m_sound->sink.reset();
        m_sound->out.close();
    }
#endif
    emit changed();
}
