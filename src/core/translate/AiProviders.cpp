#include "AiProviders.h"

#include "core/services/WebAccess.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>

namespace core {

namespace {

QString languageName(const QString& code)
{
    if (code.isEmpty()) return QStringLiteral("the book's language");
    const QLocale l(code);
    if (l.language() == QLocale::C) return code;
    return QLocale::languageToString(l.language());
}

// Calls `done` on the next turn of the event loop (providers never answer from inside translate()).
void later(QObject* ctx, std::function<void()> f) { QTimer::singleShot(0, ctx, std::move(f)); }

QJsonObject readJson(QNetworkReply* reply, QByteArray* raw = nullptr)
{
    const QByteArray body = reply->readAll();
    if (raw) *raw = body;
    return QJsonDocument::fromJson(body).object();
}

bool isConnectionError(QNetworkReply::NetworkError e)
{
    switch (e) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
    case QNetworkReply::SslHandshakeFailedError:
        return true;
    default:
        return false;
    }
}

TranslationResult resultFrom(const QJsonObject& answer, const TranslationRequest& r, const QString& provider)
{
    TranslationResult res = TranslationResult::fromJson(answer);
    res.text = r.text.trimmed();
    res.provider = provider;
    if (r.kind == TranslationRequest::Kind::Paragraphs) {
        // One translation per paragraph, or none: a list of the wrong length can't be matched to the paragraphs.
        if (res.paragraphs.size() != r.paragraphs.size()) res.paragraphs.clear();
        res.translation = res.paragraphs.isEmpty() ? QString() : res.paragraphs.first();
    }
    if (!r.isWord() || r.kind != TranslationRequest::Kind::Lookup) {
        // A passage has no dictionary entry.
        res.alternatives.clear();
        res.partOfSpeech.clear();
        res.lemma.clear();
    } else {
        // A word: its entries as the Dictionary card shows them, one side in each language (the same language on
        // both for a book in the reader's own language: then one side).
        const QJsonArray entries = answer.value(QLatin1String("entries")).toArray();
        res.card = cardFromAiEntries(entries, res.text, false);
        if (r.from != r.to) res.bookCard = cardFromAiEntries(entries, res.text, true);
    }
    if (res.lemma.compare(res.text, Qt::CaseInsensitive) == 0) res.lemma.clear();
    // The dictionary form (a verb's infinitive) is always on the card (the owner's request, 2026-11-25): when the
    // answer names one its entries left out, a line saying the word is a form of it.
    if (!res.lemma.isEmpty()) {
        auto addLemma = [&](DictionaryCard& card, const QString& note) {
            if (card.isEmpty()) return;
            for (const DictionaryHeadword& w : card.headwords)
                if (w.word.compare(res.lemma, Qt::CaseInsensitive) == 0) return;
            DictionaryHeadword w;
            w.word = res.lemma;
            w.formOf = res.text;
            w.formNote = note;
            card.headwords << w;
        };
        addLemma(res.card, QString());   // the card's own "a form of “tener”." in the reader's language
        addLemma(res.bookCard, r.from == QLatin1String("es")   ? QStringLiteral("forma de %1").arg(res.lemma)
                               : r.from == QLatin1String("en") ? QStringLiteral("a form of %1").arg(res.lemma)
                                                               : QString());
    }
    return res;
}

}  // namespace

namespace ai {

QString systemPrompt(const TranslationRequest& r)
{
    return QStringLiteral("You are a careful bilingual dictionary and translator. You help a reader whose language is %1 "
                          "read a book written in %2. Answer only with the requested JSON object.")
        .arg(languageName(r.to), languageName(r.from));
}

QString userPrompt(const TranslationRequest& r)
{
    const QString from = languageName(r.from), to = languageName(r.to);
    QString p;
    if (r.kind == TranslationRequest::Kind::Explain) {
        p += QStringLiteral("Sentence: «%1»\n\n").arg(r.text.trimmed());
        p += QStringLiteral("The reader is learning %1 and wants to understand how this sentence works. Fill in this JSON:\n").arg(from);
        p += QStringLiteral("- translation: the sentence in natural %1.\n").arg(to);
        p += QStringLiteral("- explanation: 2 to 6 short notes in %1, one per item, on what a learner needs to understand it: the verb "
                            "forms and why they are used (tense, mood, person), pronouns and what they refer to, word order, idioms "
                            "and set phrases, old or regional words. Quote the %2 words each note is about. No note that only "
                            "repeats the translation.\n").arg(to, from);
        return p;
    }
    if (r.kind == TranslationRequest::Kind::Paragraphs) {
        p += QStringLiteral("Translate each of these %1 paragraphs from a book into natural %2, keeping the author's tone. They are "
                            "consecutive: use each one's neighbours as context, but translate each paragraph on its own.\n\n")
                 .arg(r.paragraphs.size())
                 .arg(to);
        for (int i = 0; i < r.paragraphs.size(); ++i) p += QStringLiteral("Paragraph %1: «%2»\n\n").arg(i + 1).arg(r.paragraphs[i]);
        p += QStringLiteral("Fill in this JSON: translations, a list of exactly %1 strings, the translation of paragraph 1 first.\n").arg(r.paragraphs.size());
        return p;
    }
    p += QStringLiteral("Selected text: «%1»\n").arg(r.text.trimmed());
    p += QStringLiteral("Sentence it appears in: «%1»\n\n").arg(r.sentence.isEmpty() ? r.text.trimmed() : r.sentence);
    p += QStringLiteral("Fill in this JSON:\n");
    p += QStringLiteral("- translation: what the selected text means in this sentence, in %1. For one word give 1 to 4 %1 words; "
                        "for a phrase or a passage give a natural %1 translation of the selected text only.\n").arg(to);
    p += QStringLiteral("- alternatives: for a single word, up to 4 other common %1 meanings of it, not repeating translation; "
                        "otherwise an empty list.\n").arg(to);
    p += QStringLiteral("- part_of_speech: for a single word, its part of speech in %1, with gender for nouns and tense for verbs "
                        "(for example \"noun, masculine\" or \"verb, imperfect\"); otherwise \"\".\n").arg(to);
    p += QStringLiteral("- lemma: for a single word, its dictionary form in %1 when it differs from the selected text "
                        "(the infinitive of a verb, the singular of a noun); otherwise \"\".\n").arg(from);
    p += QStringLiteral("- definition: for a word or a short phrase, a short definition written in %1, as a %1 dictionary "
                        "gives it; otherwise \"\".\n").arg(from);
    p += QStringLiteral("- in_sentence: the whole sentence translated into natural %1.\n").arg(to);
    p += QStringLiteral("- note: one short %1 sentence only when it matters for understanding (an old or regional meaning, "
                        "an idiom, a pun); otherwise \"\".\n").arg(to);
    // A word: its entries as a printed bilingual dictionary gives them (the pop-up shows them as the Dictionary card).
    p += QStringLiteral("- entries: for a single word, its dictionary entries as a %1-%2 dictionary prints them; otherwise an "
                        "empty list. When the selected word is an inflected form (a conjugated verb, a plural, a feminine), "
                        "always include the entry of its dictionary form (the infinitive for a verb), with form_note saying "
                        "which form the selected word is. When the selected word is also a dictionary word in its own right, "
                        "its own entry comes first. Each entry:\n").arg(from, to);
    p += QStringLiteral("  - headword: the word as the dictionary lists it.\n");
    p += QStringLiteral("  - form_note: when the selected word is an inflected form of this headword, what form it is, in %1 "
                        "(for example \"plural of pierna\" or \"first-person singular preterite of decir\"); otherwise \"\".\n").arg(to);
    p += QStringLiteral("  - form_note_native: the same in %1; otherwise \"\".\n").arg(from);
    p += QStringLiteral("  - parts: one per part of speech, the one used in this sentence first, each with part_of_speech "
                        "(in %1, with gender for nouns: \"noun, feminine\"), part_of_speech_native (in %2, as a %2 "
                        "dictionary writes it) and senses: 1 to 5 senses, the one used in this sentence first. Each sense: "
                        "gloss (a short %1 translation, as a dictionary gives it, in %1 only), definition (a short "
                        "definition in %2 only, as a %2 dictionary gives it) and labels (usage labels in %1 such as "
                        "\"colloquial\", \"archaic\" or a country; usually an empty list).\n").arg(to, from);
    return p;
}

QJsonObject answerSchema(const TranslationRequest& r)
{
    auto str = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}; };
    auto list = [&] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), str()}}; };
    auto object = [](const QJsonObject& props, const QJsonArray& required) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                           {QStringLiteral("properties"), props},
                           {QStringLiteral("required"), required},
                           {QStringLiteral("additionalProperties"), false}};
    };
    if (r.kind == TranslationRequest::Kind::Explain)
        return object({{QStringLiteral("translation"), str()}, {QStringLiteral("explanation"), list()}},
                      {QStringLiteral("translation"), QStringLiteral("explanation")});
    if (r.kind == TranslationRequest::Kind::Paragraphs)
        return object({{QStringLiteral("translations"), list()}}, {QStringLiteral("translations")});
    QJsonObject props{
        {QStringLiteral("translation"), str()},
        {QStringLiteral("alternatives"), QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), str()}}},
        {QStringLiteral("part_of_speech"), str()},
        {QStringLiteral("lemma"), str()},
        {QStringLiteral("definition"), str()},
        {QStringLiteral("in_sentence"), str()},
        {QStringLiteral("note"), str()},
    };
    auto arrayOf = [](const QJsonObject& item) { return QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), item}}; };
    const QJsonObject sense = object({{QStringLiteral("gloss"), str()}, {QStringLiteral("definition"), str()}, {QStringLiteral("labels"), list()}},
                                     {QStringLiteral("gloss"), QStringLiteral("definition"), QStringLiteral("labels")});
    const QJsonObject part = object({{QStringLiteral("part_of_speech"), str()}, {QStringLiteral("part_of_speech_native"), str()},
                                     {QStringLiteral("senses"), arrayOf(sense)}},
                                    {QStringLiteral("part_of_speech"), QStringLiteral("part_of_speech_native"), QStringLiteral("senses")});
    const QJsonObject entry = object({{QStringLiteral("headword"), str()}, {QStringLiteral("form_note"), str()},
                                      {QStringLiteral("form_note_native"), str()}, {QStringLiteral("parts"), arrayOf(part)}},
                                     {QStringLiteral("headword"), QStringLiteral("form_note"), QStringLiteral("form_note_native"), QStringLiteral("parts")});
    props[QLatin1String("entries")] = arrayOf(entry);
    return QJsonObject{
        {QStringLiteral("type"), QStringLiteral("object")},
        {QStringLiteral("properties"), props},
        {QStringLiteral("required"), QJsonArray{QStringLiteral("translation"), QStringLiteral("alternatives"), QStringLiteral("part_of_speech"),
                                                QStringLiteral("lemma"), QStringLiteral("definition"), QStringLiteral("in_sentence"),
                                                QStringLiteral("note"), QStringLiteral("entries")}},
        {QStringLiteral("additionalProperties"), false},
    };
}

QJsonObject parseAnswer(const QString& text)
{
    const int a = text.indexOf(QLatin1Char('{')), b = text.lastIndexOf(QLatin1Char('}'));
    if (a < 0 || b <= a) return {};
    QJsonParseError err;
    const QJsonDocument d = QJsonDocument::fromJson(text.mid(a, b - a + 1).toUtf8(), &err);
    if (err.error != QJsonParseError::NoError || !d.isObject()) return {};
    const QJsonObject o = d.object();
    // An answer has a translation, or (paragraphs) a list of them.
    const bool has = !o.value(QLatin1String("translation")).toString().trimmed().isEmpty() ||
                     !o.value(QLatin1String("translations")).toArray().isEmpty();
    return has ? o : QJsonObject();
}

QUrl localOverride(const char* envVar)
{
    const QUrl u(qEnvironmentVariable(envVar));
    if (!u.isValid() || u.scheme() != QLatin1String("http")) return {};
    if (u.host() != QLatin1String("127.0.0.1") && u.host() != QLatin1String("localhost")) return {};
    return u;
}

}  // namespace ai

// ---------------------------------------------------------------- Gemini

// One question's tries (up to kMaxTries, at most two at a time) and what happened to each, for the problems file.
struct GeminiProvider::Tries {
    QElapsedTimer since;       // the first try
    int count = 0;             // tries started or about to start
    int pending = 0;           // about to start (after a moment's pause)
    QStringList running;       // the model of each try on its way
    QList<QPointer<QNetworkReply>> replies;
    bool over = false;         // answered or given up: what the other tries bring is dropped
    bool noFallback = false;   // the other model isn't there, or its allowance is used up
    bool simple = false;       // without the answer shape and the thinking level (a model that doesn't take them)
    bool busy = false;         // Google said it was busy, or held the question
    QStringList what;
};

GeminiProvider::GeminiProvider(QNetworkAccessManager* net, QObject* parent)
    : TranslationProvider(parent), m_web(new WebAccess(this))
{
    Q_UNUSED(net);   // the app's shared manager: Gemini keeps connections of its own (kIdleMs)
    m_base = ai::localOverride("FREEREADER_GEMINI_URL");
    if (!m_base.isValid()) m_base = QUrl(QStringLiteral("https://generativelanguage.googleapis.com"));
}

void GeminiProvider::translate(const TranslationRequest& request, Done done)
{
    if (!isSetUp()) {
        later(this, [done] { done({}, TranslationFailure::NotSetUp, {}); });
        return;
    }
    auto tries = std::make_shared<Tries>();
    tries->since.start();
    tries->count = 1;
    if (request.ticket > 0) {
        for (auto it = m_byTicket.begin(); it != m_byTicket.end();) it = it->expired() ? m_byTicket.erase(it) : std::next(it);
        m_byTicket.insert(request.ticket, tries);
    }
    send(request, std::move(done), tries, m_model);
}

void GeminiProvider::stop(int ticket)
{
    const std::shared_ptr<Tries> tries = m_byTicket.take(ticket).lock();
    if (!tries || tries->over) return;
    // Over: a try waiting a moment isn't sent, and the ones on their way end now (their replies see `over`).
    tries->over = true;
    for (const QPointer<QNetworkReply>& r : std::as_const(tries->replies))
        if (r && r->isRunning()) r->abort();
}

QString GeminiProvider::fallbackModel() const
{
    // A model with its own room at Google: Flash beside Flash-Lite, Flash-Lite beside the others. Not the older
    // Flash-Lite: on 2026-12-09 gemini-3.1-flash-lite held a question over 40 s while gemini-3.5-flash-lite (the newest,
    // as "gemini-flash-lite-latest") answered in 1 s; gemini-2.5-flash-lite is no longer offered to new keys.
    if (m_model == QLatin1String("gemini-3.5-flash-lite") || m_model == QLatin1String("gemini-flash-lite-latest"))
        return QStringLiteral("gemini-3.5-flash");
    return QStringLiteral("gemini-3.5-flash-lite");
}

QString GeminiProvider::nextModel(const Tries& tries, const QString& after) const
{
    if (tries.noFallback) return m_model;
    return after == m_model ? fallbackModel() : m_model;
}

void GeminiProvider::send(const TranslationRequest& request, Done done, std::shared_ptr<Tries> tries, const QString& model)
{
    if (tries->over) return;   // answered meanwhile (a try that waited a moment)
    // A while since the last request: its connection may have been closed by Google meanwhile; a new one costs a moment.
    if (m_busy == 0 && QDateTime::currentMSecsSinceEpoch() - m_lastUsed > kIdleMs) m_web->renew();
    m_lastUsed = QDateTime::currentMSecsSinceEpoch();
    const bool paragraphs = request.kind == TranslationRequest::Kind::Paragraphs;
    QUrl url = m_base;
    url.setPath(QStringLiteral("/v1beta/models/%1:generateContent").arg(model));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("x-goog-api-key", m_key.toUtf8());
    // Longer than Google's queue (about 35 s when a model is busy): a question that waits keeps its place.
    req.setTransferTimeout(kTransferTimeoutMs);

    QJsonObject gen{{QStringLiteral("responseMimeType"), QStringLiteral("application/json")}, {QStringLiteral("maxOutputTokens"), paragraphs ? 8192 : 2048}};
    if (!tries->simple) {
        // A strict answer shape, and as little "thinking" as the model allows (faster, and it doesn't use up tokens).
        gen[QLatin1String("responseJsonSchema")] = ai::answerSchema(request);
        gen[QLatin1String("thinkingConfig")] = QJsonObject{{QStringLiteral("thinkingLevel"), QStringLiteral("minimal")}};
    }
    const QJsonObject body{
        {QStringLiteral("systemInstruction"), QJsonObject{{QStringLiteral("parts"), QJsonArray{QJsonObject{{QStringLiteral("text"), ai::systemPrompt(request)}}}}}},
        {QStringLiteral("contents"), QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                                            {QStringLiteral("parts"), QJsonArray{QJsonObject{{QStringLiteral("text"), ai::userPrompt(request)}}}}}}},
        {QStringLiteral("generationConfig"), gen},
    };
    const QByteArray payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
    ++m_busy;
    // Every try after the first on a connection of its own: one that died under the first (sent on, nothing back)
    // holds only that try, and a try asked alongside isn't stuck behind it.
    const bool own = tries->count > 1;
    QNetworkAccessManager* net = own ? new QNetworkAccessManager(this) : m_web->net();
    QNetworkReply* reply = net->post(req, payload);
    if (own) connect(reply, &QObject::destroyed, net, [net] { WebAccess::leaveBehind(net); });
    tries->running << model;
    tries->replies << reply;
    // What happened on the way, for the problems file when it fails: how much of the question went out, whether an
    // answer began, how long it took. Never the text or the key.
    struct Trace {
        qint64 sent = 0, size = 0;
        bool answerBegun = false, stalled = false;
        QElapsedTimer took;
    };
    auto trace = std::make_shared<Trace>();
    trace->size = payload.size();
    trace->took.start();
    connect(reply, &QNetworkReply::uploadProgress, this, [trace](qint64 sent, qint64) { trace->sent = std::max(trace->sent, sent); });
    connect(reply, &QNetworkReply::metaDataChanged, this, [trace] { trace->answerBegun = true; });
    // Room for another try: tries and time left (an explanation waits longer: it's asked for, and nothing else answers it).
    const bool explain = request.kind == TranslationRequest::Kind::Explain;
    auto room = [tries, paragraphs, explain] {
        const qint64 within = paragraphs ? kRetryWithinParagraphsMs : explain ? kRetryWithinExplainMs : kRetryWithinMs;
        return tries->count < kMaxTries && tries->since.elapsed() < within;
    };
    if (!paragraphs) {
        // No answer yet after a few seconds: the other model asked alongside, the first answer taken (a page of
        // paragraphs takes longer: one try at a time).
        const int hedgeMs = request.kind == TranslationRequest::Kind::Explain ? s_hedgeExplainMs : s_hedgeMs;
        QTimer::singleShot(hedgeMs, reply, [this, reply, trace, request, done, tries, model, room, hedgeMs] {
            if (trace->answerBegun || !reply->isRunning() || tries->over || tries->running.size() + tries->pending > 1 || !room()) return;
            const QString other = nextModel(*tries, model);
            tries->what << QStringLiteral("%1: no answer within %2 s, %3 asked too").arg(model).arg(hedgeMs / 1000.0, 0, 'g', 3).arg(other);
            ++tries->count;
            send(request, done, tries, other);
        });
        // A try Google holds without beginning an answer, alone on its way: another alongside. The held one keeps its
        // place: given up on, a question waits in Google's queue again from the start (2026-12-09).
        QTimer::singleShot(s_stallMs, reply, [this, reply, trace, request, done, tries, model, room] {
            if (trace->answerBegun || !reply->isRunning() || tries->over) return;
            trace->stalled = true;
            if (tries->running.size() + tries->pending > 1 || !room()) return;
            const QString other = nextModel(*tries, model);
            tries->what << QStringLiteral("%1: no answer begun within %2 s, %3 asked too").arg(model).arg(s_stallMs / 1000.0, 0, 'g', 3).arg(other);
            ++tries->count;
            send(request, done, tries, other);
        });
    }
    connect(reply, &QNetworkReply::finished, this, [this, reply, request, done, tries, trace, model, room] {
        reply->deleteLater();
        --m_busy;
        m_lastUsed = QDateTime::currentMSecsSinceEpoch();
        tries->running.removeOne(model);
        if (tries->over) return;   // another try answered, or the question was given up: this one was stopped
        QByteArray raw;
        const QJsonObject o = readJson(reply, &raw);
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString message = o.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString();
        const QString secs = QString::number(trace->took.elapsed() / 1000.0, 'f', 1);
        // The question's outcome: any other try still on its way is stopped.
        auto end = [&](const TranslationResult& r, TranslationFailure f, const QString& detail) {
            tries->over = true;
            for (const QPointer<QNetworkReply>& other : std::as_const(tries->replies))
                if (other && other != reply && other->isRunning()) other->abort();
            done(r, f, detail);
        };
        // Asks again when there is room (the other model at once; this one again after a moment, when the other is on
        // its way or isn't there). True also when another try is still on its way: its outcome decides.
        auto again = [&](const QString& what, bool freshConnection) {
            tries->what << QStringLiteral("%1: %2").arg(model, what);
            if (room()) {
                QString next = nextModel(*tries, model);
                if (tries->running.contains(next)) next = model;
                // A new connection: the one used may have been closed (never while another question is on its way:
                // that would end it).
                if (freshConnection && m_busy == 0) m_web->renew();
                ++tries->count;
                ++tries->pending;
                QTimer::singleShot(next == model ? 500 : 0, this, [this, request, done, tries, next] {
                    --tries->pending;
                    send(request, done, tries, next);
                });
                return true;
            }
            return !tries->running.isEmpty() || tries->pending > 0;
        };
        auto summary = [&] { return QStringLiteral("%1 tries in %2 s: %3").arg(tries->count).arg(tries->since.elapsed() / 1000.0, 0, 'f', 1).arg(tries->what.join(QStringLiteral("; "))); };
        if (status == 0 && isConnectionError(reply->error())) {
            if (trace->stalled) tries->busy = true;   // held a long while, then dropped: Google was busy
            const QString what = QStringLiteral("%1 after %2 s; question sent: %3 of %4 bytes; %5")
                                     .arg(reply->errorString(), secs)
                                     .arg(trace->sent)
                                     .arg(trace->size)
                                     .arg(trace->answerBegun ? QStringLiteral("answer begun") : QStringLiteral("no answer begun"));
            // A host not found won't come back (no internet).
            if (reply->error() != QNetworkReply::HostNotFoundError) {
                if (again(what, true)) return;
            } else {
                tries->what << QStringLiteral("%1: %2").arg(model, what);
            }
            end({}, tries->busy ? TranslationFailure::Busy : TranslationFailure::Offline, summary());
            return;
        }
        if (model != m_model && (status == 404 || status == 429)) {
            // The other model isn't there any more, or its allowance is used up: the chosen one only from now on (its
            // own allowance isn't paused for this).
            tries->noFallback = true;
            if (again(QStringLiteral("HTTP %1 after %2 s").arg(status).arg(secs), false)) return;
            end({}, tries->busy ? TranslationFailure::Busy : TranslationFailure::Failed, summary());
            return;
        }
        if (status == 500 || status == 502 || status == 503 || status == 504) {
            // Busy at Google ("This model is currently experiencing high demand. Spikes in demand are usually
            // temporary.").
            tries->busy = true;
            if (again(QStringLiteral("busy (HTTP %1) after %2 s").arg(status).arg(secs), false)) return;
            end({}, TranslationFailure::Busy, summary());
            return;
        }
        if (status == 429) {
            // Per day ("...PerDay...") means the free allowance is gone until midnight Pacific time; otherwise it's
            // the per-minute limit.
            end({}, raw.contains("PerDay") ? TranslationFailure::DailyLimit : TranslationFailure::RateLimit, message);
            return;
        }
        if (status == 401 || status == 403 || raw.contains("API_KEY_INVALID") || raw.contains("API key not valid")) {
            end({}, TranslationFailure::BadKey, message);
            return;
        }
        if (status == 400 && !tries->simple) {
            // An option this model doesn't take (the answer shape or thinking level): ask again without them.
            tries->simple = true;
            ++tries->count;
            send(request, done, tries, model);
            return;
        }
        if (status != 200) {
            end({}, TranslationFailure::Failed, message.isEmpty() ? QStringLiteral("HTTP %1").arg(status) : message);
            return;
        }
        QString text;
        const QJsonArray parts = o.value(QLatin1String("candidates")).toArray().first().toObject()
                                     .value(QLatin1String("content")).toObject().value(QLatin1String("parts")).toArray();
        for (const QJsonValue& p : parts)
            if (!p.toObject().value(QLatin1String("thought")).toBool()) text += p.toObject().value(QLatin1String("text")).toString();
        const QJsonObject answer = ai::parseAnswer(text);
        if (answer.isEmpty()) {
            end({}, TranslationFailure::Failed, QStringLiteral("unreadable answer"));
            return;
        }
        // An answer that took more than one try says how it was got (for checks; the pop-up doesn't show it).
        tries->what << QStringLiteral("%1: answered after %2 s").arg(model, secs);
        end(resultFrom(answer, request, name()), TranslationFailure::None, tries->count > 1 ? summary() : QString());
    });
}

// ---------------------------------------------------------------- LM Studio

LmStudioProvider::LmStudioProvider(QNetworkAccessManager* net, QObject* parent) : TranslationProvider(parent), m_net(net)
{
    setAddress(QStringLiteral("http://localhost:1234"));
}

void LmStudioProvider::setAddress(const QString& address)
{
    QString a = address.trimmed();
    if (a.isEmpty()) a = QStringLiteral("http://localhost:1234");
    if (!a.contains(QLatin1String("://"))) a.prepend(QLatin1String("http://"));
    while (a.endsWith(QLatin1Char('/'))) a.chop(1);
    if (a.endsWith(QLatin1String("/v1"))) a.chop(3);
    m_base = QUrl(a);
}

void LmStudioProvider::listModels(std::function<void(const QList<Model>&, TranslationFailure)> done)
{
    // LM Studio's own list has every downloaded model and says which are loaded; the OpenAI-style list (older
    // versions) has only what can answer now, so there every model counts as loaded.
    QUrl url = m_base;
    url.setPath(QStringLiteral("/api/v0/models"));
    QNetworkRequest req(url);
    req.setTransferTimeout(2500);
    QNetworkReply* reply = m_net->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 0) {
            done({}, TranslationFailure::Offline);
            return;
        }
        const QJsonObject o = readJson(reply);
        if (status == 200 && o.value(QLatin1String("data")).isArray()) {
            QList<Model> out;
            for (const QJsonValue& v : o.value(QLatin1String("data")).toArray()) {
                const QJsonObject m = v.toObject();
                const QString type = m.value(QLatin1String("type")).toString();
                if (type != QLatin1String("llm") && type != QLatin1String("vlm")) continue;
                out << Model{m.value(QLatin1String("id")).toString(), m.value(QLatin1String("state")).toString() == QLatin1String("loaded")};
            }
            done(out, TranslationFailure::None);
            return;
        }
        QUrl url2 = m_base;
        url2.setPath(QStringLiteral("/v1/models"));
        QNetworkRequest req2(url2);
        req2.setTransferTimeout(2500);
        QNetworkReply* r2 = m_net->get(req2);
        connect(r2, &QNetworkReply::finished, this, [r2, done] {
            r2->deleteLater();
            if (r2->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200) {
                done({}, TranslationFailure::Offline);
                return;
            }
            QList<Model> out;
            for (const QJsonValue& v : readJson(r2).value(QLatin1String("data")).toArray()) {
                const QString id = v.toObject().value(QLatin1String("id")).toString();
                if (!id.isEmpty() && !id.contains(QLatin1String("embed"), Qt::CaseInsensitive)) out << Model{id, true};
            }
            done(out, TranslationFailure::None);
        });
    });
}

void LmStudioProvider::checkModel(std::function<void(const QString&, TranslationFailure)> done)
{
    const QString chosen = m_model;
    listModels([chosen, done](const QList<Model>& models, TranslationFailure f) {
        if (f != TranslationFailure::None) {
            done({}, f);
            return;
        }
        // The chosen model when LM Studio has it (it loads it if needed), otherwise the loaded one.
        if (!chosen.isEmpty())
            for (const Model& m : models)
                if (m.id == chosen) {
                    done(m.id, TranslationFailure::None);
                    return;
                }
        for (const Model& m : models)
            if (m.loaded) {
                done(m.id, TranslationFailure::None);
                return;
            }
        done({}, TranslationFailure::NoModel);
    });
}

void LmStudioProvider::translate(const TranslationRequest& request, Done done)
{
    if (!isSetUp()) {
        later(this, [done] { done({}, TranslationFailure::NotSetUp, {}); });
        return;
    }
    QPointer<LmStudioProvider> self(this);
    checkModel([self, request, done](const QString& model, TranslationFailure f) {
        if (!self) return;
        if (f != TranslationFailure::None) {
            done({}, f, {});
            return;
        }
        self->ask(request, model, done, false);
    });
}

void LmStudioProvider::ask(const TranslationRequest& request, const QString& model, Done done, bool simple)
{
    QUrl url = m_base;
    url.setPath(QStringLiteral("/v1/chat/completions"));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setTransferTimeout(120000);   // a large local model can take a while for a long passage
    QJsonObject body{
        {QStringLiteral("model"), model},
        {QStringLiteral("messages"), QJsonArray{
            QJsonObject{{QStringLiteral("role"), QStringLiteral("system")}, {QStringLiteral("content"), ai::systemPrompt(request)}},
            QJsonObject{{QStringLiteral("role"), QStringLiteral("user")}, {QStringLiteral("content"), ai::userPrompt(request)}}}},
        {QStringLiteral("temperature"), 0.2},
        {QStringLiteral("max_tokens"), request.kind == TranslationRequest::Kind::Paragraphs ? 8192 : 3000},
        {QStringLiteral("stream"), false},
    };
    if (!simple)
        body[QLatin1String("response_format")] = QJsonObject{
            {QStringLiteral("type"), QStringLiteral("json_schema")},
            {QStringLiteral("json_schema"), QJsonObject{{QStringLiteral("name"), QStringLiteral("translation")},
                                                        {QStringLiteral("strict"), true},
                                                        {QStringLiteral("schema"), ai::answerSchema(request)}}}};
    QNetworkReply* reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, request, model, done, simple] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = readJson(reply);
        if (status == 0) {
            done({}, TranslationFailure::Offline, reply->errorString());
            return;
        }
        if (status == 400 && !simple) {
            ask(request, model, done, true);
            return;
        }
        if (status != 200) {
            done({}, TranslationFailure::Failed, QStringLiteral("HTTP %1").arg(status));
            return;
        }
        const QString text = o.value(QLatin1String("choices")).toArray().first().toObject()
                                 .value(QLatin1String("message")).toObject().value(QLatin1String("content")).toString();
        const QJsonObject answer = ai::parseAnswer(text);
        if (answer.isEmpty()) {
            done({}, TranslationFailure::Failed, QStringLiteral("unreadable answer"));
            return;
        }
        done(resultFrom(answer, request, name()), TranslationFailure::None, {});
    });
}

}  // namespace core
