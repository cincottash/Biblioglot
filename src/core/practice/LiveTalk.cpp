#include "LiveTalk.h"

#include "Speaking.h"

#include "core/translate/AiProviders.h"
#include "core/translate/LanguagePacks.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QWebSocket>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace core {

namespace {
QJsonObject textParts(const QString& text)
{
    return {{QStringLiteral("parts"), QJsonArray{QJsonObject{{QStringLiteral("text"), text}}}}};
}
}  // namespace

LiveTalk::LiveTalk(QObject* parent) : QObject(parent)
{
    m_base = ai::localOverride("FREEREADER_GEMINI_LIVE_URL");   // tests: a server on this computer
    if (!m_base.isValid()) m_base = ai::localOverride("FREEREADER_GEMINI_URL");   // never the real one from a test
    if (m_base.isValid()) m_base.setScheme(QStringLiteral("ws"));
    else m_base = QUrl(QStringLiteral("wss://generativelanguage.googleapis.com"));
    m_base.setPath(QStringLiteral("/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent"));
    m_waiting.setSingleShot(true);
    connect(&m_waiting, &QTimer::timeout, this, [this] { lost(0, {}); });
}

LiveTalk::~LiveTalk() { close(); }

QJsonObject LiveTalk::setup(const Start& s, const QString& handle)
{
    const QString mine = languages::readerLanguage();
    // How a word is said better comes as a call, beside the talking: shown, not said, unless it fits.
    const QJsonObject word{{QStringLiteral("type"), QStringLiteral("STRING")}, {QStringLiteral("description"), QStringLiteral("The word, as it is spelled")}};
    const QJsonObject advice{{QStringLiteral("type"), QStringLiteral("STRING")},
                             {QStringLiteral("description"), QStringLiteral("One short sentence in %1 on how to say it").arg(languages::englishName(mine))}};
    const QJsonObject tip{{QStringLiteral("name"), QStringLiteral("show_tip")},
                          {QStringLiteral("description"), QStringLiteral("Shows the learner, in writing, how to say a word they just mispronounced so that it was hard to "
                                                                         "understand. Not for an accent. At most one for each thing they say.")},
                          {QStringLiteral("parameters"), QJsonObject{{QStringLiteral("type"), QStringLiteral("OBJECT")},
                                                                     {QStringLiteral("properties"), QJsonObject{{QStringLiteral("word"), word}, {QStringLiteral("advice"), advice}}},
                                                                     {QStringLiteral("required"), QJsonArray{QStringLiteral("word"), QStringLiteral("advice")}}}}};
    QJsonObject resume;
    if (!handle.isEmpty()) resume[QStringLiteral("handle")] = handle;
    const QJsonObject languagesHeard{{QStringLiteral("languageCodes"), QJsonArray{s.language, mine}}};
    return {{QStringLiteral("setup"),
             QJsonObject{{QStringLiteral("model"), QStringLiteral("models/") + QLatin1String(kModel)},
                         {QStringLiteral("generationConfig"), QJsonObject{{QStringLiteral("responseModalities"), QJsonArray{QStringLiteral("AUDIO")}}}},
                         {QStringLiteral("systemInstruction"), textParts(s.system)},
                         {QStringLiteral("tools"), QJsonArray{QJsonObject{{QStringLiteral("functionDeclarations"), QJsonArray{tip}}}}},
                         {QStringLiteral("inputAudioTranscription"), languagesHeard},
                         {QStringLiteral("outputAudioTranscription"), QJsonObject()},
                         // A learner looks for words: a pause of 0.8 s isn't the end of what they say.
                         {QStringLiteral("realtimeInputConfig"),
                          QJsonObject{{QStringLiteral("automaticActivityDetection"), QJsonObject{{QStringLiteral("silenceDurationMs"), 800}, {QStringLiteral("prefixPaddingMs"), 100}}}}},
                         // Google counts all it remembers of the conversation again with every answer: 3 to 5 minutes of it stay.
                         {QStringLiteral("contextWindowCompression"),
                          QJsonObject{{QStringLiteral("triggerTokens"), QStringLiteral("8000")},
                                      {QStringLiteral("slidingWindow"), QJsonObject{{QStringLiteral("targetTokens"), QStringLiteral("4000")}}}}},
                         {QStringLiteral("sessionResumption"), resume}}}};
}

void LiveTalk::start(const Start& s)
{
    stop();
    m_start = s;
    m_on = true;
    m_begun = false;
    m_tries = m_tokens = 0;
    m_handle.clear();
    m_sound.clear();
    open();
}

void LiveTalk::stop()
{
    m_on = false;
    m_sound.clear();
    close();
}

void LiveTalk::close()
{
    m_waiting.stop();
    m_ready = false;
    if (!m_socket) return;
    QWebSocket* s = m_socket;
    m_socket = nullptr;
    s->disconnect(this);
    s->close();
    s->deleteLater();
}

void LiveTalk::open()
{
    close();
    ++m_tries;
    m_socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    QWebSocket* s = m_socket;
    m_reached = false;
    connect(s, &QWebSocket::connected, this, [this] {
        m_reached = true;
        send(setup(m_start, m_handle));
    });
    connect(s, &QWebSocket::textMessageReceived, this, [this](const QString& m) { read(m.toUtf8()); });
    connect(s, &QWebSocket::binaryMessageReceived, this, &LiveTalk::read);
    // Without a server at the other end the code says "closed normally" all the same.
    connect(s, &QWebSocket::disconnected, this, [this, s] { lost(m_reached ? int(s->closeCode()) : 0, s->closeReason().isEmpty() ? s->errorString() : s->closeReason()); });
    connect(s, &QWebSocket::errorOccurred, this, [this, s] {
        if (s->state() != QAbstractSocket::ConnectedState) lost(0, s->errorString());
    });
    QNetworkRequest req(m_base);
    req.setRawHeader("x-goog-api-key", m_start.key.toUtf8());   // not in the address, which programs in between write down
    s->open(req);
    m_waiting.start(s_answerMs > 0 ? s_answerMs : kAnswerMs);
}

void LiveTalk::send(const QJsonObject& o)
{
    if (m_socket) m_socket->sendTextMessage(QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

void LiveTalk::hear(const QByteArray& pcm)
{
    if (!m_on) return;
    m_sound += pcm;
    if (m_ready) return sendSound(false);
    if (m_sound.size() > kKeptBefore) m_sound.remove(0, m_sound.size() - kKeptBefore);
}

void LiveTalk::sendSound(bool all)
{
    while (m_sound.size() >= kPiece || (all && !m_sound.isEmpty())) {
        const QByteArray piece = m_sound.left(kPiece);
        m_sound.remove(0, piece.size());
        send({{QStringLiteral("realtimeInput"),
               QJsonObject{{QStringLiteral("audio"), QJsonObject{{QStringLiteral("data"), QString::fromLatin1(piece.toBase64())},
                                                                 {QStringLiteral("mimeType"), QStringLiteral("audio/pcm;rate=%1").arg(kSpeechRate)}}}}}});
    }
}

void LiveTalk::read(const QByteArray& message)
{
    const QPointer<LiveTalk> here(this);   // whoever listens may end the conversation, and more
    const QJsonObject o = QJsonDocument::fromJson(message).object();
    if (o.contains(QLatin1String("setupComplete"))) {
        m_waiting.stop();
        m_ready = true;
        m_tries = 0;
        if (!m_begun) {
            m_begun = true;
            m_sound.clear();   // Gemini begins
            if (!m_start.begin.isEmpty()) send({{QStringLiteral("realtimeInput"), QJsonObject{{QStringLiteral("text"), m_start.begin}}}});
        }
        sendSound(false);
        emit ready();
        if (!here || !m_on) return;
    }
    if (const QJsonObject u = o.value(QLatin1String("usageMetadata")).toObject(); !u.isEmpty()) m_tokens += u.value(QLatin1String("totalTokenCount")).toInt();
    if (const QJsonObject r = o.value(QLatin1String("sessionResumptionUpdate")).toObject(); r.value(QLatin1String("resumable")).toBool())
        m_handle = r.value(QLatin1String("newHandle")).toString();
    const QJsonArray calls = o.value(QLatin1String("toolCall")).toObject().value(QLatin1String("functionCalls")).toArray();
    if (!calls.isEmpty()) {
        QJsonArray answers;
        for (const QJsonValue& c : calls)
            answers.append(QJsonObject{{QStringLiteral("id"), c[QLatin1String("id")]}, {QStringLiteral("name"), c[QLatin1String("name")]},
                                       {QStringLiteral("response"), QJsonObject{{QStringLiteral("result"), QStringLiteral("shown")}}}});
        send({{QStringLiteral("toolResponse"), QJsonObject{{QStringLiteral("functionResponses"), answers}}}});
        for (const QJsonValue& c : calls) {
            const QJsonObject a = c[QLatin1String("args")].toObject();
            const QString word = a.value(QLatin1String("word")).toString().trimmed(), advice = a.value(QLatin1String("advice")).toString().trimmed();
            if (!word.isEmpty() && !advice.isEmpty()) emit tip(word, advice);
            if (!here || !m_on) return;
        }
    }
    const QJsonObject c = o.value(QLatin1String("serverContent")).toObject();
    if (const QString t = c.value(QLatin1String("inputTranscription")).toObject().value(QLatin1String("text")).toString(); !t.isEmpty()) emit heardText(t);
    if (!here || !m_on) return;
    for (const QJsonValue& p : c.value(QLatin1String("modelTurn")).toObject().value(QLatin1String("parts")).toArray()) {
        const QByteArray pcm = QByteArray::fromBase64(p[QLatin1String("inlineData")][QLatin1String("data")].toString().toLatin1());
        if (!pcm.isEmpty()) emit voice(pcm);
        if (!here || !m_on) return;
    }
    if (const QString t = c.value(QLatin1String("outputTranscription")).toObject().value(QLatin1String("text")).toString(); !t.isEmpty()) emit saidText(t);
    if (!here || !m_on) return;
    if (c.value(QLatin1String("interrupted")).toBool()) emit interrupted();
    if (!here || !m_on) return;
    if (c.value(QLatin1String("turnComplete")).toBool()) emit turnOver();
    if (!here || !m_on) return;
    // This connection ends soon (Google keeps each one an hour at most): the same conversation on another one.
    if (o.contains(QLatin1String("goAway")) && !m_handle.isEmpty()) {
        m_tries = 0;
        open();
    }
}

void LiveTalk::lost(int code, const QString& reason)
{
    if (!m_on) return;
    const bool stood = m_ready;
    close();
    const QString why = reason.toLower();
    if (why.contains(QLatin1String("api key")) || why.contains(QLatin1String("api_key")) || why.contains(QLatin1String("401")) || why.contains(QLatin1String("403")))
        return end(tr("Google didn't accept the Gemini key (Settings > Translation)."));
    if (why.contains(QLatin1String("quota")) || why.contains(QLatin1String("429")))
        return end(tr("The Gemini allowance is used up for now. Try again later."));
    // A connection that broke off (a phone going from Wi-Fi to mobile data) goes on where it was; one that never stood is
    // tried once more.
    if (m_tries < kMostTries && (!stood || !m_handle.isEmpty() || !m_begun)) return open();
    end(code >= 1000 && !stood ? tr("Gemini ended the conversation. Try again in a moment.") : tr("Gemini can't be reached. Speak needs the internet."));
}

void LiveTalk::end(const QString& problem)
{
    stop();
    emit ended(problem);
}

// ---------------------------------------------------------------- the echo

double EchoGate::level(const char* pcm, qsizetype bytes)
{
    const qsizetype n = bytes / 2;
    if (n <= 0) return 0;
    double sum = 0;
    for (qsizetype i = 0; i < n; ++i) {
        const double v = qint16(quint16(quint8(pcm[2 * i])) | quint16(quint8(pcm[2 * i + 1])) << 8) / 32768.0;
        sum += v * v;
    }
    return std::sqrt(sum / double(n));
}

QByteArray EchoGate::through(const QByteArray& pcm, double voice)
{
    m_rest += pcm;
    QByteArray out;
    while (m_rest.size() >= kFrame) {
        const QByteArray frame = m_rest.left(kFrame);
        m_rest.remove(0, kFrame);
        if (voice < 0.002) {   // nothing plays: everything counts
            if (!m_open && m_loud > 0) out += m_held;   // somebody had just begun to talk as it ended
            m_open = true;
            m_loud = 0;
            m_held.clear();
            out += frame;
            continue;
        }
        const double mic = level(frame.constData(), frame.size()), ratio = mic / voice;
        if (m_open && m_loud < kSure) m_open = false;   // the voice has just begun
        if (m_open) {
            out += frame;
            continue;
        }
        if (m_learned < kLearning) {
            ++m_learned;
            m_echo = std::max(m_echo, ratio);
        } else if (mic > std::max(kQuiet, 2 * m_echo * voice)) {
            ++m_loud;
        } else {
            m_loud = std::max(0, m_loud - 1);
            m_echo = std::max(m_echo * 0.998, std::min(ratio, m_echo * 1.2));
        }
        m_held += frame;
        if (m_held.size() > kKept * kFrame) m_held.remove(0, m_held.size() - kKept * kFrame);
        if (m_loud >= kSure) {
            m_open = true;
            out += m_held;
            m_held.clear();
        } else {
            out += QByteArray(kFrame, 0);
        }
    }
    return out;
}

}  // namespace core
