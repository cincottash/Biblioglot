// Translation by AI models: Google's Gemini API (free tier, online) and LM Studio's local server (a model on this
// computer). Both get the same question and answer with the same JSON, so one answer fills the whole pop-up:
// the meaning in this sentence, other meanings, the dictionary form, a definition in the book's language and the
// whole sentence in English.
#pragma once

#include "Translation.h"

#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QUrl>

#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace core {

class WebAccess;

namespace ai {
QString systemPrompt(const TranslationRequest& r);
QString userPrompt(const TranslationRequest& r);
QJsonObject answerSchema(const TranslationRequest& r);
// The JSON object in a model's answer (tolerates code fences and text around it). Empty when there is none.
QJsonObject parseAnswer(const QString& text);
// Only addresses on this computer may replace the real Gemini address (tests use a local fake server).
QUrl localOverride(const char* envVar);
}  // namespace ai

class GeminiProvider : public TranslationProvider {
    Q_OBJECT
public:
    static constexpr const char* kDefaultModel = "gemini-flash-lite-latest";
    GeminiProvider(QNetworkAccessManager* net, QObject* parent = nullptr);
    QString name() const override { return QStringLiteral("Gemini"); }
    bool isSetUp() const override { return m_enabled && !m_key.isEmpty(); }
    bool sendsTextOnline() const override { return true; }
    // Explain This Sentence only: words, passages and the bilingual view's paragraphs go to the engines after it
    // (the offline dictionaries and translator), so Gemini's allowance is kept for explanations (the owner's
    // request, 2026-11-27).
    bool handles(const TranslationRequest& r) const override { return !m_explainOnly || r.kind == TranslationRequest::Kind::Explain; }
    void translate(const TranslationRequest& request, Done done) override;

    void setExplainOnly(bool on) { m_explainOnly = on; }
    bool explainOnly() const { return m_explainOnly; }
    void setKey(const QString& key) { m_key = key.trimmed(); }
    bool hasKey() const { return !m_key.isEmpty(); }
    QString key() const { return m_key; }   // for Speak, which asks Gemini too (core/practice/Speaking.h)
    void setModel(const QString& model) { m_model = model.trimmed().isEmpty() ? QString::fromLatin1(kDefaultModel) : model.trimmed(); }
    QString model() const { return m_model; }
    void setEnabled(bool on) { m_enabled = on; }
    QUrl baseUrl() const { return m_base; }

    // Fresh connections after this long without a request: Google closes idle ones, and a request sent on a closed one
    // waited the whole timeout ("not reachable after 25.0 s" with the internet working: the owner's report, 2026-12-07).
    static constexpr qint64 kIdleMs = 60 * 1000;

    // Google busy. On 2026-12-08 every model answered "This model is currently experiencing high demand" about one
    // time in three, and held some questions until the connection dropped after about 24 s: Explain showed "Asking
    // Gemini…" that long, and then failed (the owner's report; then "it waits too long before trying another model").
    // On 2026-12-09 (the owner's report: "it's always busy when I try to explain this sentence"), measured with the
    // owner's key: a question to a busy model waits in Google's queue about 35 s before its answer starts, and then
    // comes in a second or two; the model in demand least answers in about 1 s. A try given up on after 15 s (and the
    // connection's 25 s limit) went to the back of the queue each time, so a busy model never answered.
    // - A try is never given up on while it waits: it keeps its place until its answer, an error or the lookup's end
    //   (kTransferTimeoutMs, longer than any queue seen).
    // - A busy answer (HTTP 500/502/503/504) or a dropped connection: asked again at once, of another model (its own
    //   room at Google; the same model only after a moment).
    // - No answer yet after kHedgeExplainMs (an explanation) or kHedgeMs (a word or passage): the other model asked
    //   alongside, and the first answer taken (the other try stopped). Answers take about 1 s for an explanation and
    //   1 to 9 s for a word, so a slow answer on its way isn't thrown away.
    // - No answer begun after kStallMs with one try on its way (a page of paragraphs, or the other model's allowance
    //   used up): another try alongside; the first keeps its place.
    // - Every try after the first goes on a connection of its own: one that died under the first holds only that one.
    // Up to kMaxTries in all, at most two at a time; a new one only within kRetryWithinMs (kRetryWithinExplainMs) of
    // the first, so the last ends before the lookup's deadline (45 s; an explanation 90 s).
    static constexpr int kMaxTries = 4;
    static constexpr int kHedgeExplainMs = 3000;
    static constexpr int kHedgeMs = 5000;
    static constexpr int kStallMs = 15000;
    static constexpr int kTransferTimeoutMs = 100000;
    static constexpr qint64 kRetryWithinMs = 26000;
    static constexpr qint64 kRetryWithinExplainMs = 60000;
    static constexpr qint64 kRetryWithinParagraphsMs = 60000;   // a page of paragraphs: its deadline is 120 s
    // The model asked with the chosen one when that one is busy or slow.
    QString fallbackModel() const;
    static void setStallForTests(int ms) { s_stallMs = ms > 0 ? ms : kStallMs; }
    static void setHedgeForTests(int ms)
    {
        s_hedgeExplainMs = ms > 0 ? ms : kHedgeExplainMs;
        s_hedgeMs = ms > 0 ? ms : kHedgeMs;
    }

    // Stop: every try of that lookup's question ends now (none is sent after), and its answer is dropped.
    void stop(int ticket) override;

private:
    static inline int s_stallMs = kStallMs;
    static inline int s_hedgeExplainMs = kHedgeExplainMs;
    static inline int s_hedgeMs = kHedgeMs;
    struct Tries;
    QHash<int, std::weak_ptr<Tries>> m_byTicket;   // the questions on their way, by TranslationRequest::ticket
    void send(const TranslationRequest& request, Done done, std::shared_ptr<Tries> tries, const QString& model);
    // The model for another try after one on `after` (the other one; the chosen one when the other isn't there).
    QString nextModel(const Tries& tries, const QString& after) const;

    // Gemini's own connections, not shared with Sync's uploads and downloads (a book going up doesn't hold them, and
    // starting them fresh doesn't touch a transfer). Started fresh only when none of its questions is on its way:
    // that ends theirs.
    WebAccess* m_web;
    int m_busy = 0;   // questions on their way
    qint64 m_lastUsed = 0;   // by the clock on the wall: a QElapsedTimer stands still while a phone sleeps
    QString m_key;
    QString m_model = QString::fromLatin1(kDefaultModel);
    QUrl m_base;
    bool m_enabled = true;
    bool m_explainOnly = false;
};

class LmStudioProvider : public TranslationProvider {
    Q_OBJECT
public:
    LmStudioProvider(QNetworkAccessManager* net, QObject* parent = nullptr);
    QString name() const override { return QStringLiteral("LM Studio"); }
    bool isSetUp() const override { return m_enabled && m_base.isValid(); }
    void translate(const TranslationRequest& request, Done done) override;

    void setAddress(const QString& address);   // "http://localhost:1234"
    QString address() const { return m_base.toString(); }
    void setEnabled(bool on) { m_enabled = on; }
    // The model to use (an LM Studio model id). Empty: whichever model is loaded. A chosen model that isn't loaded
    // is loaded by LM Studio when asked (its "just in time" loading, on by default), which takes a while once.
    void setModel(const QString& model) { m_model = model.trimmed(); }
    QString model() const { return m_model; }

    struct Model {
        QString id;
        bool loaded = false;
    };
    // The language models LM Studio has (downloaded, loaded or not): `done(models, failure)`. Embedding models are
    // left out. Older LM Studio versions only list models without saying which are loaded (all marked loaded).
    void listModels(std::function<void(const QList<Model>& models, TranslationFailure failure)> done);
    // The model a lookup would use: `done(model, failure)`; model empty when none (nothing loaded and none chosen).
    void checkModel(std::function<void(const QString& model, TranslationFailure failure)> done);

private:
    void ask(const TranslationRequest& request, const QString& model, Done done, bool simple);

    QNetworkAccessManager* m_net;
    QUrl m_base;
    QString m_model;
    bool m_enabled = true;
};

}  // namespace core
