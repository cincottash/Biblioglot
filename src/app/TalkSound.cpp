#include "TalkSound.h"

#include "VoiceRecorder.h"

#include "core/practice/Speaking.h"

#include <QCoreApplication>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAVE_MULTIMEDIA
#include <QAudioDevice>
#include <QAudioFormat>
#include <QAudioSink>
#include <QAudioSource>
#include <QMediaDevices>
#include <QPointer>
#if QT_CONFIG(permissions)
#include <QPermissions>
#endif
#endif
#ifdef Q_OS_ANDROID
#include <QJniEnvironment>
#include <QJniObject>
#endif

using core::kSpeechRate;
using core::LiveTalk;

QByteArray RateChanger::through(const QByteArray& pcm16)
{
    if (m_from == m_to) return pcm16;
    const auto* in = reinterpret_cast<const qint16*>(pcm16.constData());
    for (qsizetype i = 0; i < pcm16.size() / 2; ++i) m_in << in[i] / 32768.0f;
    QByteArray out;
    out.reserve(m_in.size() * m_to / m_from * 2 + 4);
    // Downwards: the mean of the samples each one stands for (what is too high for the new rate would be heard as noise).
    // Upwards: between the two beside it.
    while (m_at + std::max(m_from, m_to) < m_in.size() * m_to) {
        const auto k = qsizetype(m_at / m_to);
        double v = 0;
        if (m_from > m_to) {
            const auto b = std::max(k + 1, qsizetype((m_at + m_from) / m_to));
            for (qsizetype i = k; i < b; ++i) v += m_in[i];
            v /= double(b - k);
        } else {
            v = m_in[k] + (m_in[k + 1] - m_in[k]) * double(m_at % m_to) / m_to;
        }
        const auto s = qint16(std::clamp(v, -1.0, 1.0) * 32767.0);
        out.append(reinterpret_cast<const char*>(&s), 2);
        m_at += m_from;
    }
    const auto used = std::min(qsizetype(m_at / m_to), m_in.size());
    m_in.remove(0, used);
    m_at -= qint64(used) * m_to;
    return out;
}

namespace {

#ifdef Q_OS_ANDROID

// Android's own, made for calls: it takes the voice it plays out of what the microphone hears.
class AndroidDevice : public TalkSound::Device {
public:
    static constexpr const char* kClass = "org/cincottash/freereader/LiveSound";
    bool open(QString* why) override
    {
        const QJniObject c = QNativeInterface::QAndroidApplication::context();
        const QString said = QJniObject::callStaticObjectMethod(kClass, "start", "(Landroid/content/Context;)Ljava/lang/String;", c.object()).toString();
        if (said.isEmpty()) return true;
        qWarning("Live sound: %s", qPrintable(said));
        *why = TalkSound::tr("The microphone can't be used at the moment. Another program may be using it.");
        return false;
    }
    ~AndroidDevice() override
    {
        const QJniObject c = QNativeInterface::QAndroidApplication::context();
        QJniObject::callStaticMethod<void>(kClass, "stop", "(Landroid/content/Context;)V", c.object());
    }
    QByteArray read() override
    {
        QJniEnvironment env;
        const QJniObject bytes = QJniObject::callStaticObjectMethod(kClass, "read", "()[B");
        if (!bytes.isValid()) return {};
        const auto array = bytes.object<jbyteArray>();
        QByteArray out(env->GetArrayLength(array), 0);
        env->GetByteArrayRegion(array, 0, jsize(out.size()), reinterpret_cast<jbyte*>(out.data()));
        return out;
    }
    qsizetype write(const QByteArray& pcm) override
    {
        QJniEnvironment env;
        jbyteArray array = env->NewByteArray(jsize(pcm.size()));
        if (!array) return 0;
        env->SetByteArrayRegion(array, 0, jsize(pcm.size()), reinterpret_cast<const jbyte*>(pcm.constData()));
        const jint n = QJniObject::callStaticMethod<jint>(kClass, "write", "([B)I", array);
        env->DeleteLocalRef(array);
        return std::max(0, int(n));
    }
    int waitingMs() override { return QJniObject::callStaticMethod<jint>(kClass, "waiting", "()I"); }
    void hush() override { QJniObject::callStaticMethod<void>(kClass, "hush", "()V"); }
};
using SystemDevice = AndroidDevice;

#elif defined(HAVE_MULTIMEDIA) && !defined(Q_OS_IOS)

class QtDevice : public TalkSound::Device {
public:
    bool open(QString* why) override
    {
        const QAudioDevice in = QMediaDevices::defaultAudioInput(), out = QMediaDevices::defaultAudioOutput();
        if (in.isNull()) return *why = TalkSound::tr("No microphone was found."), false;
        if (out.isNull()) return *why = TalkSound::tr("No loudspeaker was found."), false;
        m_inFormat = format(in, kSpeechRate);
        m_outFormat = format(out, LiveTalk::kVoiceRate);
        m_down = RateChanger(m_inFormat.sampleRate(), kSpeechRate);
        m_up = RateChanger(LiveTalk::kVoiceRate, m_outFormat.sampleRate());
        m_source = std::make_unique<QAudioSource>(in, m_inFormat);
        m_mic = m_source->start();
        m_sink = std::make_unique<QAudioSink>(out, m_outFormat);
        m_sink->setBufferSize(qsizetype(m_outFormat.bytesForDuration(200000)));
        m_speaker = m_sink->start();
        if (m_mic && m_speaker && m_source->error() == QAudio::NoError) return true;
        *why = TalkSound::tr("The microphone can't be used at the moment. Another program may be using it.");
        return false;
    }
    ~QtDevice() override
    {
        if (m_source) m_source->stop();
        if (m_sink) m_sink->stop();
    }
    QByteArray read() override
    {
        if (!m_mic) return {};
        const QByteArray raw = m_mic->readAll();
        if (raw.isEmpty()) return {};
        return m_down.through(VoiceRecorder::toMono16(raw, m_inFormat.sampleRate(), m_inFormat.channelCount(), m_inFormat.bytesPerSample(),
                                                      m_inFormat.sampleFormat() == QAudioFormat::Float, m_inFormat.sampleRate()));
    }
    qsizetype write(const QByteArray& pcm) override
    {
        if (!m_speaker) return 0;
        // As much as there is room for, in whole samples of the voice.
        const double each = double(m_outFormat.bytesPerFrame()) * m_outFormat.sampleRate() / LiveTalk::kVoiceRate;
        const auto samples = std::min(pcm.size() / 2, qsizetype(double(m_sink->bytesFree()) / each) - 2);
        if (samples <= 0) return 0;
        const QByteArray mono = m_up.through(pcm.left(samples * 2));
        m_speaker->write(asWanted(mono));
        return samples * 2;
    }
    int waitingMs() override
    {
        return m_sink ? int(m_outFormat.durationForBytes(qint32(std::max<qsizetype>(0, m_sink->bufferSize() - m_sink->bytesFree()))) / 1000) : 0;
    }
    void hush() override
    {
        if (!m_sink) return;
        m_sink->reset();
        m_speaker = m_sink->start();
    }

private:
    static QAudioFormat format(const QAudioDevice& d, int rate)
    {
        QAudioFormat f;
        f.setSampleRate(rate);
        f.setChannelCount(1);
        f.setSampleFormat(QAudioFormat::Int16);
        return d.isFormatSupported(f) ? f : d.preferredFormat();
    }
    QByteArray asWanted(const QByteArray& mono) const
    {
        const QAudioFormat& f = m_outFormat;
        if (f.channelCount() == 1 && f.sampleFormat() == QAudioFormat::Int16) return mono;
        const auto* in = reinterpret_cast<const qint16*>(mono.constData());
        const qsizetype n = mono.size() / 2;
        QByteArray out(n * f.bytesPerFrame(), 0);
        char* p = out.data();
        for (qsizetype i = 0; i < n; ++i)
            for (int c = 0; c < f.channelCount(); ++c, p += f.bytesPerSample()) {
                const double v = in[i] / 32768.0;
                switch (f.sampleFormat()) {
                case QAudioFormat::Float: { const auto s = float(v); std::memcpy(p, &s, 4); break; }
                case QAudioFormat::Int32: { const auto s = qint32(v * 2147483647.0); std::memcpy(p, &s, 4); break; }
                case QAudioFormat::UInt8: *p = char(quint8(std::clamp(v * 127.0 + 128.0, 0.0, 255.0))); break;
                default: std::memcpy(p, &in[i], 2);
                }
            }
        return out;
    }

    QAudioFormat m_inFormat, m_outFormat;
    std::unique_ptr<QAudioSource> m_source;
    std::unique_ptr<QAudioSink> m_sink;
    QPointer<QIODevice> m_mic, m_speaker;
    RateChanger m_down{kSpeechRate, kSpeechRate}, m_up{LiveTalk::kVoiceRate, LiveTalk::kVoiceRate};
};
using SystemDevice = QtDevice;

#endif

}  // namespace

TalkSound::TalkSound(QObject* parent) : QObject(parent)
{
    m_timer.setInterval(kTickMs);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &TalkSound::tick);
}

TalkSound::~TalkSound() = default;

void TalkSound::start()
{
    if (isOn() || m_asking) return;
    if (s_make) return begin();
#if defined(HAVE_MULTIMEDIA) && QT_CONFIG(permissions)
    const QMicrophonePermission microphone;
    const QString no = tr("Biblioglot isn't allowed to use the microphone. Allow it in the system's settings to use Speak.");
    switch (qApp->checkPermission(microphone)) {
    case Qt::PermissionStatus::Undetermined:
        m_asking = true;
        qApp->requestPermission(microphone, this, [this, no](const QPermission& p) {
            if (!m_asking) return;   // stopped meanwhile
            m_asking = false;
            if (p.status() == Qt::PermissionStatus::Granted) begin();
            else emit failed(no);
        });
        return;
    case Qt::PermissionStatus::Denied: emit failed(no); return;
    case Qt::PermissionStatus::Granted: break;
    }
#endif
    begin();
}

void TalkSound::begin()
{
    std::unique_ptr<Device> d;
    if (s_make) d = s_make();
#if defined(Q_OS_IOS)
    else d = newAppleTalkDevice();
#elif defined(Q_OS_ANDROID) || defined(HAVE_MULTIMEDIA)
    else d = std::make_unique<SystemDevice>();
#endif
    QString why = tr("This version of Biblioglot can't record sound.");
    if (!d || !d->open(&why)) return emit failed(why);
    m_device = std::move(d);
    m_gate.reset();
    m_queue.clear();
    m_pieces.clear();
    m_micShown = m_voiceShown = 0;
    m_clock.start();
    m_timer.start();
    emit started();
}

void TalkSound::stop()
{
    m_asking = false;
    m_timer.stop();
    m_queue.clear();
    m_pieces.clear();
    m_device.reset();
    m_micShown = m_voiceShown = 0;
    if (!m_talking) return;
    m_talking = false;
    emit talkingChanged();
}

void TalkSound::play(const QByteArray& pcm)
{
    if (!isOn()) return;
    m_queue += pcm;
    if (m_talking) return;
    m_talking = true;
    emit talkingChanged();
}

void TalkSound::hush()
{
    if (!isOn()) return;
    m_queue.clear();
    m_pieces.clear();
    m_device->hush();
    if (!m_talking) return;
    m_talking = false;
    emit talkingChanged();
}

double TalkSound::voiceNow() const
{
    // The loudest of the moment before too: what a room gives back comes later than the voice.
    const qint64 now = m_clock.elapsed();
    double most = 0;
    for (const Piece& p : m_pieces)
        if (p.at <= now + 60) most = std::max(most, p.level);
    return most;
}

void TalkSound::tick()
{
    // The voice, handed over a little ahead of time: 20 ms after 20 ms.
    constexpr qsizetype kPiece = 2 * LiveTalk::kVoiceRate * kTickMs / 1000;
    while (!m_queue.isEmpty()) {
        const QByteArray piece = m_queue.left(kPiece);
        const int waiting = m_device->waitingMs();
        const qsizetype taken = m_device->write(piece);
        if (taken <= 0) break;
        m_queue.remove(0, taken);
        m_pieces << Piece{m_clock.elapsed() + waiting, core::EchoGate::level(piece.constData(), taken)};
        if (taken < piece.size()) break;
    }
    const qint64 now = m_clock.elapsed();
    m_pieces.removeIf([now](const Piece& p) { return p.at < now - 300; });

    const double voice = voiceNow();
    const QByteArray mic = m_device->read();
    if (!mic.isEmpty()) {
        m_micShown = std::max(std::sqrt(core::EchoGate::level(mic.constData(), mic.size())), m_micShown * 0.8);
        const QByteArray on = m_gate.through(mic, voice);
        if (!on.isEmpty()) emit heard(on);
        if (!isOn()) return;   // whoever listens ended it
    }
    m_voiceShown = std::max(std::sqrt(voice), m_voiceShown * 0.8);
    if (++m_ticks % 2) emit levelChanged();   // a button doesn't need it more often
    if (!isOn()) return;
    if (m_talking && m_queue.isEmpty() && m_device->waitingMs() < 30) {
        m_talking = false;
        emit talkingChanged();
    }
}
