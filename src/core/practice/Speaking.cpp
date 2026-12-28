#include "Speaking.h"

#include "core/services/WordLog.h"
#include "core/translate/AiProviders.h"
#include "core/translate/LanguagePacks.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>

#include <algorithm>
#include <cstdlib>

namespace core {

namespace {

constexpr int kMinWords = 3, kMaxWords = 16;

// Quotation marks and dashes around a sentence aren't said.
QString trimmedSentence(const QString& s)
{
    static const QRegularExpression ends(QStringLiteral("^[\\s\"«»“”‘’'—–\\-(\\[]+|[\\s\"«»“”‘’'—–\\-(\\[]+$"));
    QString t = s.simplified();
    t.remove(ends);
    return t;
}

// The part of a long sentence around the word at `at`: whole clauses, joined to the ones beside them while they are too
// short to be worth saying.
QString partAround(const QString& sentence, int at)
{
    static const QRegularExpression cut(QStringLiteral("[,;:.!?…—–()«»“”]+\\s*"));
    QList<QPair<int, int>> parts;   // start, end (its mark left out)
    int from = 0;
    for (auto it = cut.globalMatch(sentence); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedStart() > from) parts.append({from, int(m.capturedStart())});
        from = int(m.capturedEnd());
    }
    if (from < sentence.size()) parts.append({from, int(sentence.size())});
    int k = -1;
    for (int i = 0; i < parts.size() && k < 0; ++i)
        if (at < parts[i].second) k = i;
    if (k < 0) return {};
    int first = k, last = k;
    auto count = [&](int a, int b) { return int(wordsOf(sentence.mid(parts[a].first, parts[b].second - parts[a].first)).size()); };
    while (count(first, last) < 5) {
        if (last + 1 < parts.size() && count(first, last + 1) <= kMaxWords) ++last;
        else if (first > 0 && count(first - 1, last) <= kMaxWords) --first;
        else break;
    }
    const int n = count(first, last);
    if (n < kMinWords || n > kMaxWords) return {};
    return trimmedSentence(sentence.mid(parts[first].first, parts[last].second - parts[first].first));
}

QString text(const QJsonObject& o, const char* key) { return o.value(QLatin1String(key)).toString().simplified(); }

QJsonObject object(const QJsonObject& props)
{
    return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                       {QStringLiteral("properties"), props},
                       {QStringLiteral("required"), QJsonArray::fromStringList(props.keys())},
                       {QStringLiteral("additionalProperties"), false}};
}
QJsonObject type(const char* name) { return QJsonObject{{QStringLiteral("type"), QLatin1String(name)}}; }

QJsonObject textPart(const QString& s) { return QJsonObject{{QStringLiteral("text"), s}}; }
QJsonObject soundPart(const QByteArray& pcm)
{
    return QJsonObject{{QStringLiteral("inlineData"), QJsonObject{{QStringLiteral("mimeType"), QStringLiteral("audio/wav")},
                                                                  {QStringLiteral("data"), QString::fromLatin1(wavFile(pcm).toBase64())}}}};
}
QJsonObject message(const char* role, const QJsonArray& parts)
{
    return QJsonObject{{QStringLiteral("role"), QLatin1String(role)}, {QStringLiteral("parts"), parts}};
}

}  // namespace

// ---------------------------------------------------------------- the sentences

QList<SpokenWord> wordsOf(const QString& sentence)
{
    // Letters with their accents, and the apostrophes and hyphens inside a word ("don't", "ex-marido").
    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}][\\p{L}\\p{M}\\p{N}]*(?:['’\\-][\\p{L}\\p{N}][\\p{L}\\p{M}\\p{N}]*)*"));
    QList<SpokenWord> out;
    for (auto it = word.globalMatch(sentence); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        SpokenWord w;
        w.start = int(m.capturedStart());
        w.length = int(m.capturedLength());
        out << w;
    }
    return out;
}

QList<SpeakSentence> speakSentences(const QList<WordEntry>& words, const QString& language, quint32 seed)
{
    QList<SpeakSentence> out;
    QSet<QString> seen;
    for (const WordEntry& w : words) {
        if (w.language != language) continue;
        // A passage kept is itself what is said.
        const QString whole = trimmedSentence(w.passage ? w.text : w.sentence);
        const int n = int(wordsOf(whole).size());
        if (n < kMinWords) continue;
        SpeakSentence s;
        s.wordId = w.id;
        s.word = w.passage ? QString() : w.headword();
        if (n <= kMaxWords) {
            s.text = whole;
            s.translation = w.passage ? w.translation : w.sentenceTranslation;
        } else {
            s.text = partAround(whole, qMax(0, int(whole.indexOf(w.text, 0, Qt::CaseInsensitive))));
        }
        const QString key = s.text.toLower();
        if (s.text.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        out << s;
    }
    if (seed) {
        QRandomGenerator random(seed);
        std::shuffle(out.begin(), out.end(), random);
    }
    return out;
}

QList<SpeakSentence> starterSentences(const QString& language, const QString& readerLanguage)
{
    struct Pair {
        const char *es, *en;
    };
    static const Pair pairs[] = {
        {"Buenos días, ¿cómo está usted?", "Good morning, how are you?"},
        {"Me gusta leer antes de dormir.", "I like to read before I sleep."},
        {"El perro corre por la calle.", "The dog runs down the street."},
        {"Quiero un vaso de agua fría.", "I want a glass of cold water."},
        {"Mañana vamos a la playa con los niños.", "Tomorrow we are going to the beach with the children."},
        {"¿Dónde está la estación de tren?", "Where is the train station?"},
        {"Hoy hace mucho calor en el jardín.", "It is very hot in the garden today."},
        {"Mi hermana trabaja en una librería.", "My sister works in a bookshop."},
    };
    QList<SpeakSentence> out;
    for (const Pair& p : pairs) {
        const QString es = QString::fromUtf8(p.es), en = QString::fromUtf8(p.en);
        SpeakSentence s;
        s.text = language == QLatin1String("en") ? en : es;
        if (readerLanguage != language) s.translation = language == QLatin1String("en") ? es : en;
        out << s;
    }
    return out;
}

QString conversationOpening(const QString& language)
{
    return language == QLatin1String("en") ? QStringLiteral("Hi! What are you reading now?") : QString::fromUtf8("¡Hola! ¿Qué estás leyendo ahora?");
}

int SpokenCheck::clearWords() const
{
    return int(std::count_if(words.begin(), words.end(), [](const SpokenWord& w) { return w.clear; }));
}

// ---------------------------------------------------------------- sound

QByteArray wavFile(const QByteArray& pcm, int rate)
{
    QByteArray out;
    out.reserve(pcm.size() + 44);
    auto u16 = [&](quint32 v) { out.append(char(v & 0xff)); out.append(char((v >> 8) & 0xff)); };
    auto u32 = [&](quint32 v) { u16(v & 0xffff); u16(v >> 16); };
    out += "RIFF";
    u32(quint32(36 + pcm.size()));
    out += "WAVEfmt ";
    u32(16);
    u16(1);               // PCM
    u16(1);               // one channel
    u32(quint32(rate));
    u32(quint32(rate) * 2);
    u16(2);
    u16(16);
    out += "data";
    u32(quint32(pcm.size()));
    out += pcm;
    return out;
}

double loudest(const QByteArray& pcm)
{
    int top = 0;
    for (qsizetype i = 0; i + 1 < pcm.size(); i += 2) {
        const auto v = qint16(quint16(quint8(pcm[i])) | quint16(quint8(pcm[i + 1])) << 8);
        top = std::max(top, std::abs(int(v)));
    }
    return top / 32768.0;
}

// ---------------------------------------------------------------- the questions

SpeakCoach::SpeakCoach(QObject* parent) : QObject(parent), m_net(new QNetworkAccessManager(this))
{
    m_base = ai::localOverride("FREEREADER_GEMINI_URL");
    if (!m_base.isValid()) m_base = QUrl(QStringLiteral("https://generativelanguage.googleapis.com"));
}

QString SpeakCoach::checkPrompt(const QString& sentence, const QString& language, const QString& to)
{
    const QString spoken = languages::englishName(language), mine = languages::englishName(to);
    QStringList numbered;
    const QList<SpokenWord> words = wordsOf(sentence);
    for (int i = 0; i < words.size(); ++i) numbered << QStringLiteral("%1 %2").arg(i + 1).arg(sentence.mid(words[i].start, words[i].length));
    QString p = QStringLiteral("In the recording a learner of %1, whose own language is %2, reads this %1 sentence aloud: «%3»\n"
                               "Its words, numbered: %4\n\n").arg(spoken, mine, sentence, numbered.join(QStringLiteral(", ")));
    p += QStringLiteral("Listen to what is really said, not to what the sentence says, and fill in this JSON:\n"
                        "- speech: false when nobody speaks in the recording (silence, noise), otherwise true.\n"
                        "- heard: what was said, in %1 spelling, the way it sounded.\n").arg(spoken);
    p += QStringLiteral("- unclear: the words a native speaker of %1 would find hard to understand: a wrong sound, the stress on the "
                        "wrong syllable, a sound or the whole word left out, or another word said instead. A foreign accent is fine: "
                        "a word that is easy to understand isn't listed. At most 4, the most important first; an empty list when every "
                        "word is clear. Each one:\n").arg(spoken);
    p += QStringLiteral("  - n: the word's number.\n"
                        "  - heard: how it sounded, in %1 spelling; \"\" when it wasn't said.\n"
                        "  - tip: one or two short sentences in %2: which sound or stress to change and how to make it, comparing with a "
                        "sound of %2 when that helps, and the word in syllables with the stressed one in capitals.\n").arg(spoken, mine);
    return p;
}

SpokenCheck SpeakCoach::checkFrom(const QJsonObject& answer, const QString& sentence)
{
    SpokenCheck c;
    c.words = wordsOf(sentence);
    c.heard = text(answer, "heard");
    c.speech = answer.value(QLatin1String("speech")).toBool(true) && !c.heard.isEmpty();
    for (const QJsonValue& v : answer.value(QLatin1String("unclear")).toArray()) {
        const QJsonObject o = v.toObject();
        const int n = o.value(QLatin1String("n")).toInt();
        if (n < 1 || n > c.words.size()) continue;
        SpokenWord& w = c.words[n - 1];
        w.clear = false;
        w.heard = text(o, "heard");
        w.tip = text(o, "tip");
    }
    return c;
}

QString SpeakCoach::talkSystemPrompt(const SpeakTopic& topic, const QString& to)
{
    const QString spoken = languages::englishName(topic.language), mine = languages::englishName(to);
    QString p = QStringLiteral("You are a warm, patient partner for practicing spoken %1. The learner's own language is %2. Speak natural, "
                               "simple %1: one or two short sentences at a time, always ending with one question or an invitation to say more. "
                               "Talk about what the learner reads and about their day; follow what they say.").arg(spoken, mine);
    if (!topic.bookTitle.isEmpty()) {
        p += QStringLiteral(" The learner is reading «%1»%2.").arg(topic.bookTitle, topic.bookAuthor.isEmpty() ? QString() : QStringLiteral(" by ") + topic.bookAuthor);
        p += QStringLiteral(" Never tell how its story goes on.");
    }
    if (!topic.words.isEmpty())
        p += QStringLiteral(" Words the learner saved lately, to use when one fits: %1.").arg(topic.words.join(QStringLiteral(", ")));
    p += QStringLiteral(" Your words are read aloud by a computer voice: no emoji, no lists, no formatting. Answer only with the requested JSON object.");
    return p;
}

void SpeakCoach::check(const QString& sentence, const QString& language, const QByteArray& pcm, Checked done)
{
    const QString to = languages::readerLanguage();
    const QJsonObject word = object({{QStringLiteral("n"), type("integer")}, {QStringLiteral("heard"), type("string")}, {QStringLiteral("tip"), type("string")}});
    const QJsonObject schema = object({{QStringLiteral("speech"), type("boolean")},
                                       {QStringLiteral("heard"), type("string")},
                                       {QStringLiteral("unclear"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), word}}}});
    const QJsonObject body{
        {QStringLiteral("systemInstruction"),
         QJsonObject{{QStringLiteral("parts"), QJsonArray{textPart(QStringLiteral("You are a careful pronunciation coach. You judge only what can be heard in "
                                                                                  "the recording. Answer only with the requested JSON object."))}}}},
        {QStringLiteral("contents"), QJsonArray{message("user", {soundPart(pcm), textPart(checkPrompt(sentence, language, to))})}}};
    ask(body, schema, [sentence, done](const QJsonObject& answer, const QString& problem) {
        done(problem.isEmpty() ? checkFrom(answer, sentence) : SpokenCheck(), problem);
    });
}

void SpeakCoach::answer(const SpeakTopic& topic, const QList<SpokenTurn>& before, const QByteArray& pcm, Answered done)
{
    const QString to = languages::readerLanguage();
    const QString spoken = languages::englishName(topic.language), mine = languages::englishName(to);
    QJsonArray contents;
    // The conversation so far, in words (only the last recording is sent). Gemini's side comes after a question, so the
    // opening is asked for first.
    contents.append(message("user", {textPart(QStringLiteral("Start the conversation."))}));
    for (const SpokenTurn& t : before.mid(qMax(0, int(before.size()) - kTurnsKept)))
        contents.append(message(t.mine ? "user" : "model", {textPart(t.text)}));
    QString p = QStringLiteral("The learner's answer is in this recording. Fill in this JSON:\n"
                               "- speech: false when nobody speaks in it (silence, noise), otherwise true.\n"
                               "- heard: exactly what the learner said, in %1, with its mistakes.\n").arg(spoken);
    p += QStringLiteral("- note: the one thing most worth fixing in how it was said (a sound, a stress; or a mistake of grammar when the "
                        "pronunciation was clear), as one short sentence in %1 that starts with the %2 word it is about and a colon; \"\" when "
                        "everything was clear and right. A foreign accent is fine.\n").arg(mine, spoken);
    p += QStringLiteral("- reply: what you say next, in %1.\n"
                        "- reply_translation: your reply in %2.\n").arg(spoken, mine);
    contents.append(message("user", {soundPart(pcm), textPart(p)}));
    const QJsonObject schema = object({{QStringLiteral("speech"), type("boolean")}, {QStringLiteral("heard"), type("string")},
                                       {QStringLiteral("note"), type("string")}, {QStringLiteral("reply"), type("string")},
                                       {QStringLiteral("reply_translation"), type("string")}});
    const QJsonObject body{{QStringLiteral("systemInstruction"), QJsonObject{{QStringLiteral("parts"), QJsonArray{textPart(talkSystemPrompt(topic, to))}}}},
                           {QStringLiteral("contents"), contents}};
    ask(body, schema, [done](const QJsonObject& answer, const QString& problem) {
        if (!problem.isEmpty()) return done({}, {}, problem);
        SpokenTurn mine{true, text(answer, "heard"), text(answer, "note"), {}};
        SpokenTurn reply{false, text(answer, "reply"), {}, text(answer, "reply_translation")};
        if (!answer.value(QLatin1String("speech")).toBool(true) || mine.text.isEmpty())
            return done({}, {}, tr("Nothing was heard. Try again a little closer to the microphone."));
        if (reply.text.isEmpty()) return done({}, {}, tr("Gemini gave no usable answer. Try again."));
        done(mine, reply, {});
    });
}

void SpeakCoach::cancel()
{
    ++m_question;   // its answer doesn't count any more
    m_asking = false;
    if (m_reply) m_reply->abort();
}

void SpeakCoach::ask(const QJsonObject& body, const QJsonObject& schema, Reply done)
{
    cancel();
    const int question = m_question;
    if (!hasKey()) {
        QTimer::singleShot(0, this, [this, question, done] {
            if (question == m_question) done({}, tr("Speak needs a Gemini key (Settings > Translation)."));
        });
        return;
    }
    m_asking = true;
    send(body, schema, m_model.isEmpty() ? QString::fromLatin1(GeminiProvider::kDefaultModel) : m_model, 1, false, question, std::move(done));
}

void SpeakCoach::send(const QJsonObject& body, const QJsonObject& schema, const QString& model, int tries, bool simple, int question, Reply done)
{
    QUrl url = m_base;
    url.setPath(QStringLiteral("/v1beta/models/%1:generateContent").arg(model));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("x-goog-api-key", m_key.toUtf8());
    req.setTransferTimeout(kTimeoutMs);
    QJsonObject gen{{QStringLiteral("responseMimeType"), QStringLiteral("application/json")}, {QStringLiteral("maxOutputTokens"), 1024}};
    if (!simple) {
        gen[QLatin1String("responseJsonSchema")] = schema;
        gen[QLatin1String("thinkingConfig")] = QJsonObject{{QStringLiteral("thinkingLevel"), QStringLiteral("minimal")}};
    }
    QJsonObject whole = body;
    whole[QLatin1String("generationConfig")] = gen;
    QNetworkReply* reply = m_net->post(req, QJsonDocument(whole).toJson(QJsonDocument::Compact));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, body, schema, model, tries, simple, question, done] {
        reply->deleteLater();
        if (question != m_question) return;   // canceled, or another question asked meanwhile
        const QByteArray raw = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        auto end = [&](const QJsonObject& answer, const QString& problem) {
            m_asking = false;
            done(answer, problem);
        };
        // Asked again: another model when this one is busy (its own room at Google), the same one otherwise.
        auto again = [&](const QString& next, bool plain) {
            send(body, schema, next, tries + 1, plain, question, done);
        };
        const QString other = model.contains(QLatin1String("lite")) ? QStringLiteral("gemini-3.5-flash") : QStringLiteral("gemini-3.5-flash-lite");
        if (status == 200) {
            QString said;
            for (const QJsonValue& part : o.value(QLatin1String("candidates")).toArray().at(0).toObject().value(QLatin1String("content")).toObject().value(QLatin1String("parts")).toArray())
                said += part.toObject().value(QLatin1String("text")).toString();
            const qsizetype a = said.indexOf(QLatin1Char('{')), b = said.lastIndexOf(QLatin1Char('}'));
            const QJsonObject answer = a >= 0 && b > a ? QJsonDocument::fromJson(said.mid(a, b - a + 1).toUtf8()).object() : QJsonObject();
            if (!answer.isEmpty()) return end(answer, {});
            if (tries < kMaxTries) return again(model, simple);
            return end({}, tr("Gemini gave no usable answer. Try again."));
        }
        if (status == 0) {
            if (reply->error() != QNetworkReply::HostNotFoundError && tries < 2) return again(model, simple);
            return end({}, tr("Gemini can't be reached. Speak needs the internet."));
        }
        if (status == 429)
            return end({}, raw.contains("PerDay") ? tr("Today's Gemini allowance is used up. It renews at midnight Pacific time.")
                                                  : tr("Too many questions to Gemini this minute. Try again in a moment."));
        if (status == 401 || status == 403 || raw.contains("API_KEY_INVALID")) return end({}, tr("Google didn't accept the Gemini key (Settings > Translation)."));
        if (status == 400 && !simple) return again(model, true);   // a model that doesn't take the answer's shape
        if ((status >= 500 || status == 404) && tries < kMaxTries) return again(other, simple);
        end({}, status >= 500 ? tr("Gemini is busy at the moment. Try again in a minute.") : tr("Gemini gave no usable answer. Try again."));
    });
}

}  // namespace core
