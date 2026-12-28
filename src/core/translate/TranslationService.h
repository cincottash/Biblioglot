// Every translation goes through here: the cache first, then the providers in order (Gemini, LM Studio, the
// offline ones), moving on when one can't answer. A provider whose free allowance is used up is skipped until
// the allowance renews; one that is rate-limited, for a minute. A lookup that an online provider takes too long
// for goes on to the next provider (see setWait).
#pragma once

#include "Translation.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>

#include <memory>
#include <vector>

namespace core {

class Library;
class OfflineDictionary;

class TranslationService : public QObject {
    Q_OBJECT
public:
    explicit TranslationService(QObject* parent = nullptr);

    void setCache(Library* library) { m_cache = library; }
    void setProviders(const std::vector<TranslationProvider*>& inOrder) { m_providers = inOrder; }
    // Answers single words at once (shown while the online answer is on its way).
    void setInstant(const std::vector<OfflineDictionary*>& dictionaries) { m_instant = dictionaries; }
    // Offline only: no provider that sends text over the internet is asked (cached answers still show).
    void setOfflineOnly(bool on) { m_offlineOnly = on; }
    bool offlineOnly() const { return m_offlineOnly; }
    // How long a lookup (a word or passage in the pop-up) waits for a provider (by name: "Gemini", "LM Studio")
    // before the next one answers instead; 0 (and any provider not set): no limit. The late answer is kept for next
    // time but never replaces the one showing (the owner's requests, 2026-11-26: Gemini sometimes takes 3 to 5
    // seconds; the same for LM Studio; both times set in Settings > Translation). Explain and the bilingual view's
    // paragraphs always wait: nothing after them answers those as well.
    void setWait(const QString& provider, int ms) { m_waitMs.insert(provider, ms); }
    int wait(const QString& provider) const { return m_waitMs.value(provider, 0); }
    static constexpr int kDefaultWaitMs = 2500;
    // The longest any lookup waits for an answer before it ends, saying so (a page of paragraphs: longer; an
    // explanation too: Google keeps a question to a busy model about 35 s before answering it, 2026-12-09).
    static constexpr int kDeadlineMs = 45000;
    static constexpr int kExplainDeadlineMs = 90000;
    static constexpr int kParagraphsDeadlineMs = 120000;
    void setDeadlineForTests(int ms) { m_deadlineMs = m_explainDeadlineMs = m_paragraphsDeadlineMs = ms; }
    // How long a lookup of this kind waits at most.
    int deadline(TranslationRequest::Kind kind) const
    {
        return kind == TranslationRequest::Kind::Paragraphs ? m_paragraphsDeadlineMs
               : kind == TranslationRequest::Kind::Explain  ? m_explainDeadlineMs
                                                             : m_deadlineMs;
    }
    // What `finished` says when a lookup of this kind ran out of time (Retry and Go Back are offered for it).
    QString deadlineWhy(TranslationRequest::Kind kind) const { return tr("No answer within %1 seconds.").arg(deadline(kind) / 1000); }
    // A file for what went wrong with the online engines (the engine, its error and how long it took; never the text
    // looked up or a key); empty: none kept.
    void setLogFile(const QString& path) { m_logFile = path; }
    void logProblem(const QString& provider, const QString& what) const;

    // Starts a lookup; `finished` reports it with the returned id. A newer lookup doesn't cancel older ones.
    int translate(const TranslationRequest& request);
    // Stop (the owner's request, 2026-12-16: "add the option to stop a translation that's in progress"): the lookup
    // ends without `finished`, and the engines stop asking for it (also after its deadline, before Retry).
    void stop(int id);
    // An engine (by name) that a lookup naming it (TranslationRequest::onlyProvider) would ask now: set up, and not
    // held back by Keep This Book Offline.
    bool canAsk(const QString& provider) const;
    // The engines that could translate this now, by name, for the buttons under an answer: the dictionary only when it
    // has the word, the offline translator only for languages it has; never the Word List (its own words).
    QStringList enginesFor(const TranslationRequest& request) const;
    // The engines set up now, by name, in their order (each name once).
    QStringList engines() const;
    // The offline dictionary's answer for a word or short phrase, at once and without any lookup online; empty
    // when no dictionary is installed and on, or it doesn't know the word.
    TranslationResult offlineMeaning(const QString& text, const QString& from) const;
    // A word's dictionary form from any installed dictionary of its language (OfflineDictionary::dictionaryForm),
    // whatever language its meanings are in: the Word List tells words apart by it. Empty when none knows it as a form.
    QString offlineDictionaryForm(const QString& text, const QString& from, const QString& hint = QString()) const;
    bool hasOfflineDictionary(const QString& language = QString()) const;   // installed (on or off), for that language

    // What happened to each provider on the last lookup that reached it ("Gemini: today's free limit is used up").
    QString lastStatus(const QString& provider) const { return m_status.value(provider); }
    // When a provider is skipped because of its limit; invalid when it isn't.
    QDateTime pausedUntil(const QString& provider) const;
    void clearPauses()
    {
        m_pausedUntil.clear();
        m_dailyLimited.clear();
    }

    // At an engine's daily limit, a lookup that would ask that engine first asks the owner first (the owner's request,
    // 2026-12-20: "it should tell me I'm at my limit, or at least give me a warning and ask me if I want to continue";
    // chosen: before each lookup). Only with setAsksAtLimit(true) (the apps; off, the engine is skipped silently, as
    // before), only for a word, a passage or an explanation (the bilingual view's paragraphs never ask), and never when
    // a kept answer shows instead. limitQuestion says which engine, when its limit renews, and the engine that would
    // answer instead (empty: none can). The lookup waits, its deadline too, until answerLimit: `anyway` asks the engine
    // all the same (its limit is lifted when it answers); otherwise the lookup goes on without it.
    void setAsksAtLimit(bool on) { m_asksAtLimit = on; }
    void answerLimit(int id, bool anyway);
    // When a provider's daily limit renews; invalid when it isn't at it (held back for a minute only, or not at all).
    QDateTime dailyLimitUntil(const QString& provider) const;

signals:
    void asking(int id, const QString& provider);
    void limitQuestion(int id, const QString& provider, const QDateTime& renews, const QString& instead);
    void limitQuestionWithdrawn(int id);   // the lookup was stopped meanwhile
    // `result.isEmpty()` when nobody could answer; `why` then says what each provider reported.
    void finished(int id, const core::TranslationResult& result, const QString& why);

private:
    // One lookup on its way: whether it was answered, and the online providers it stopped waiting for (still
    // working). When every provider after them failed too, the first late answer is shown after all.
    struct Lookup {
        bool done = false;
        int late = 0;
        bool exhausted = false;   // nothing after the late ones answered
        QString exhaustedWhy;
    };
    void next(int id, const TranslationRequest& request, size_t from, QStringList why, std::shared_ptr<Lookup> state);
    void begin(int id, const TranslationRequest& request, std::shared_ptr<Lookup> state);
    // The engine this lookup would ask first, when that one is at its daily limit (empty: none is, or another answers
    // first); `instead`: the engine that would answer without it (empty: none).
    QString limitedFirst(const TranslationRequest& request, QString* instead) const;
    bool considered(TranslationProvider* p, const TranslationRequest& request) const;
    struct Waiting {
        TranslationRequest request;
        std::shared_ptr<Lookup> state;
    };
    QHash<int, Waiting> m_waiting;   // lookups waiting for the owner's answer at a daily limit, by id
    QSet<QString> m_dailyLimited;    // the providers held back for their daily limit (not a minute's)
    bool m_asksAtLimit = false;
    void finish(const TranslationRequest& request, const TranslationResult& r, const QString& why);
    void recordFailure(const QString& name, TranslationFailure f);
    QHash<QString, int> m_waitMs;

    Library* m_cache = nullptr;
    std::vector<OfflineDictionary*> m_instant;
    bool cacheFits(const QString& provider, const TranslationRequest& request) const;   // see translate()
    std::vector<TranslationProvider*> m_providers;
    // The engines in the order this lookup asks them: as chosen (Translation Order), but for a single word the offline
    // dictionary first when it has it, whatever the order (the owner's request, 2026-12-28: "for single words it should
    // default to the dic").
    std::vector<TranslationProvider*> orderFor(const TranslationRequest& request) const;
    bool m_offlineOnly = false;
    int m_nextId = 1;
    QHash<QString, QString> m_status;
    QHash<QString, QDateTime> m_pausedUntil;
    // Lookups on their way, by cache key: the same lookup asked again meanwhile (a double double-click) waits
    // for the first answer instead of using the allowance twice.
    QHash<QString, QList<int>> m_inFlight;
    // Each question on its way, by the same key: the lookup that asked it (the engines' ticket) and its state.
    struct Flight {
        int ticket = 0;
        std::shared_ptr<Lookup> state;
    };
    QHash<QString, Flight> m_flights;
    QString m_logFile;
    int m_deadlineMs = kDeadlineMs, m_explainDeadlineMs = kExplainDeadlineMs, m_paragraphsDeadlineMs = kParagraphsDeadlineMs;
};

// The next midnight in Pacific time (when Gemini's daily allowance renews), in UTC.
QDateTime nextPacificMidnight(const QDateTime& nowUtc);

}  // namespace core
