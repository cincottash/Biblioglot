// The sound of a live conversation (TalkSound.h) on an iPad or iPhone: Apple's own set-up for calls, which takes the voice
// it plays out of what the microphone hears.
#include "TalkSound.h"

#include "core/practice/Speaking.h"

#include <algorithm>
#include <atomic>
#include <vector>

#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>

namespace {

// Samples from one thread to another; neither ever waits (the sound's own thread may not).
class Ring {
public:
    explicit Ring(size_t size) : m_data(size) {}
    size_t filled() const { return m_in.load(std::memory_order_acquire) - std::max(m_out.load(std::memory_order_acquire), m_dropped.load(std::memory_order_acquire)); }
    // The one that fills it: as much as there is room for.
    size_t put(const float* v, size_t n)
    {
        const size_t in = m_in.load(std::memory_order_relaxed);
        n = std::min(n, m_data.size() - (in - m_out.load(std::memory_order_acquire)));
        for (size_t i = 0; i < n; ++i) m_data[(in + i) % m_data.size()] = v[i];
        m_in.store(in + n, std::memory_order_release);
        return n;
    }
    void drop() { m_dropped.store(m_in.load(std::memory_order_relaxed), std::memory_order_release); }   // what is in it now
    // The one that empties it.
    size_t take(float* to, size_t n)
    {
        const size_t out = std::max(m_out.load(std::memory_order_relaxed), m_dropped.load(std::memory_order_acquire));
        n = std::min(n, m_in.load(std::memory_order_acquire) - out);
        for (size_t i = 0; i < n; ++i) to[i] = m_data[(out + i) % m_data.size()];
        m_out.store(out + n, std::memory_order_release);
        return n;
    }

private:
    std::vector<float> m_data;
    std::atomic<size_t> m_in{0}, m_out{0}, m_dropped{0};
};

class AppleDevice : public TalkSound::Device {
public:
    bool open(QString* why) override
    {
        NSError* e = nil;
        const QString busy = TalkSound::tr("The microphone can't be used at the moment. Another program may be using it.");
        AVAudioSession* session = AVAudioSession.sharedInstance;
        const auto options = AVAudioSessionCategoryOptionDefaultToSpeaker | AVAudioSessionCategoryOptionAllowBluetooth;
        if (![session setCategory:AVAudioSessionCategoryPlayAndRecord mode:AVAudioSessionModeVoiceChat options:options error:&e] ||
            ![session setActive:YES error:&e])
            return failed(e, busy, why);
        [session setPreferredIOBufferDuration:0.02 error:nil];
        m_engine = [[AVAudioEngine alloc] init];
        AVAudioInputNode* in = m_engine.inputNode;
        // Without it (a simulator) core::EchoGate alone keeps the voice from being taken for the learner's.
        if (![in setVoiceProcessingEnabled:YES error:&e]) qWarning("Live sound: no echo cancelling: %s", e.localizedDescription.UTF8String);
        AVAudioFormat* heard = [in outputFormatForBus:0];
        if (heard.sampleRate <= 0 || heard.channelCount == 0) return failed(nil, TalkSound::tr("No microphone was found."), why);
        m_down = RateChanger(int(heard.sampleRate), core::kSpeechRate);
        m_mic = std::make_shared<Ring>(size_t(heard.sampleRate));   // a second: a busy moment loses nothing
        m_voice = std::make_shared<Ring>(size_t(core::LiveTalk::kVoiceRate));

        const auto mic = m_mic, voice = m_voice;
        AVAudioSinkNode* ear = [[AVAudioSinkNode alloc] initWithReceiverBlock:^OSStatus(const AudioTimeStamp*, AVAudioFrameCount frames, const AudioBufferList* b) {
            if (b->mNumberBuffers > 0 && b->mBuffers[0].mData)
                mic->put(static_cast<const float*>(b->mBuffers[0].mData), std::min<size_t>(frames, b->mBuffers[0].mDataByteSize / sizeof(float)));
            return noErr;
        }];
        AVAudioFormat* spoken = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:core::LiveTalk::kVoiceRate channels:1];
        AVAudioSourceNode* mouth = [[AVAudioSourceNode alloc] initWithFormat:spoken renderBlock:^OSStatus(BOOL* silent, const AudioTimeStamp*, AVAudioFrameCount frames, AudioBufferList* b) {
            auto* to = static_cast<float*>(b->mBuffers[0].mData);
            const size_t n = voice->take(to, frames);
            std::fill(to + n, to + frames, 0.0f);
            *silent = n == 0;
            return noErr;
        }];
        [m_engine attachNode:ear];
        [m_engine attachNode:mouth];
        [m_engine connect:in to:ear format:heard];
        [m_engine connect:mouth to:m_engine.mainMixerNode format:spoken];
        [m_engine prepare];
        if (![m_engine startAndReturnError:&e]) return failed(e, busy, why);
        UIApplication.sharedApplication.idleTimerDisabled = YES;   // nobody touches the screen while they talk
        return true;
    }
    ~AppleDevice() override
    {
        [m_engine stop];
        m_engine = nil;
        UIApplication.sharedApplication.idleTimerDisabled = NO;
        AVAudioSession* session = AVAudioSession.sharedInstance;
        [session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
        [session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio options:0 error:nil];
    }
    QByteArray read() override
    {
        std::vector<float> v(m_mic->filled());
        v.resize(m_mic->take(v.data(), v.size()));
        QByteArray pcm(qsizetype(v.size() * 2), Qt::Uninitialized);
        auto* to = reinterpret_cast<qint16*>(pcm.data());
        for (size_t i = 0; i < v.size(); ++i) to[i] = qint16(std::clamp(v[i], -1.0f, 1.0f) * 32767);
        return m_down.through(pcm);
    }
    qsizetype write(const QByteArray& pcm) override
    {
        constexpr size_t kAhead = core::LiveTalk::kVoiceRate / 5;   // 0.2 s: what is handed over can't be changed any more
        const size_t waits = m_voice->filled();
        if (waits >= kAhead) return 0;
        const auto* from = reinterpret_cast<const qint16*>(pcm.constData());
        std::vector<float> v(std::min(size_t(pcm.size() / 2), kAhead - waits));
        for (size_t i = 0; i < v.size(); ++i) v[i] = from[i] / 32768.0f;
        return qsizetype(m_voice->put(v.data(), v.size()) * 2);
    }
    int waitingMs() override { return int(m_voice->filled() * 1000 / core::LiveTalk::kVoiceRate); }
    void hush() override { m_voice->drop(); }

private:
    static bool failed(NSError* e, const QString& said, QString* why)
    {
        if (e) qWarning("Live sound: %s", e.localizedDescription.UTF8String);
        *why = said;
        return false;
    }

    AVAudioEngine* m_engine = nil;
    RateChanger m_down{core::kSpeechRate, core::kSpeechRate};
    std::shared_ptr<Ring> m_mic, m_voice;
};

}  // namespace

std::unique_ptr<TalkSound::Device> newAppleTalkDevice() { return std::make_unique<AppleDevice>(); }
