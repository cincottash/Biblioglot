#include "TranslationService.h"

#include "core/services/Library.h"
#include "OfflineDictionary.h"
#include "SavedWords.h"

#include <algorithm>

#include <QElapsedTimer>
#include <QFile>
#include <QLocale>
#include <QTimeZone>
#include <QTimer>

namespace core {

QDateTime nextPacificMidnight(const QDateTime& nowUtc)
{
    const QTimeZone pacific("America/Los_Angeles");
    if (!pacific.isValid()) return nowUtc.addSecs(24 * 3600);
    const QDateTime local = nowUtc.toTimeZone(pacific);
    return QDateTime(local.date().addDays(1), QTime(0, 0), pacific).toUTC();
}

TranslationService::TranslationService(QObject* parent) : QObject(parent) {}

QDateTime TranslationService::pausedUntil(const QString& provider) const
{
    const QDateTime t = m_pausedUntil.value(provider);
    return t.isValid() && t > QDateTime::currentDateTimeUtc() ? t : QDateTime();
}

namespace {

// Lookups on their way are shared by key; one asked of a named engine is a different lookup from the usual one.
QString flightKey(const TranslationRequest& request)
{
    return request.onlyProvider.isEmpty() ? request.cacheKey() : request.cacheKey() + QLatin1Char('|') + request.onlyProvider;
}

}  // namespace

bool TranslationService::canAsk(const QString& provider) const
{
    // Any of the engines with that name (the offline dictionaries share one).
    for (TranslationProvider* p : m_providers)
        if (p && p->name() == provider && p->isSetUp() && !(m_offlineOnly && p->sendsTextOnline())) return true;
    return false;
}

QStringList TranslationService::engines() const
{
    QStringList out;
    for (TranslationProvider* p : m_providers)
        if (p && p->isSetUp() && !out.contains(p->name())) out << p->name();
    return out;
}

std::vector<TranslationProvider*> TranslationService::orderFor(const TranslationRequest& request) const
{
    if (request.kind != TranslationRequest::Kind::Lookup || !request.onlyProvider.isEmpty() || !request.isWord()) return m_providers;
    std::vector<TranslationProvider*> first, rest;
    for (TranslationProvider* p : m_providers) {
        auto* d = dynamic_cast<OfflineDictionary*>(p);
        const bool has = d && d->isSetUp() && d->handles(request) && !d->lookUp(request.text, request.from).translation.isEmpty();
        (has ? first : rest).push_back(p);
    }
    first.insert(first.end(), rest.begin(), rest.end());
    return first;
}

QStringList TranslationService::enginesFor(const TranslationRequest& request) const
{
    QStringList dictionary, others;
    for (TranslationProvider* p : m_providers) {
        if (!p || !p->isSetUp() || dynamic_cast<SavedWords*>(p) || (m_offlineOnly && p->sendsTextOnline())) continue;
        if (auto* d = dynamic_cast<OfflineDictionary*>(p)) {
            if (dictionary.isEmpty() && d->handles(request) && !d->lookUp(request.text, request.from).translation.isEmpty()) dictionary << p->name();
        } else if ((p->sendsTextOnline() || p->handles(request)) && !others.contains(p->name())) {
            others << p->name();   // an AI answers when asked by name, also when kept for Explain This Sentence
        }
    }
    return dictionary + others;
}

int TranslationService::translate(const TranslationRequest& request)
{
    const int id = m_nextId++;
    if (m_cache) {
        QString from;
        const QJsonObject cached = m_cache->cachedTranslation(request.cacheKey(), &from);
        // Asked of one engine: only that engine's kept answer.
        const bool fits = request.onlyProvider.isEmpty() ? cacheFits(from, request) : from == request.onlyProvider;
        if (!cached.isEmpty() && fits) {
            TranslationResult r = TranslationResult::fromJson(cached);
            r.fromCache = true;
            QTimer::singleShot(0, this, [this, id, r] { emit finished(id, r, {}); });
            return id;
        }
    }
    const QString key = flightKey(request);
    if (m_inFlight.contains(key)) {
        m_inFlight[key] << id;
        return id;
    }
    m_inFlight.insert(key, {id});
    // One answer only: the first provider that can answer gives it; the next is asked only when one fails or an
    // online one takes too long (no quick offline answer that Gemini's then replaces: the owner's requests,
    // 2026-11-23 and 2026-11-26).
    auto state = std::make_shared<Lookup>();
    m_flights.insert(key, Flight{id, state});
    TranslationRequest ticketed = request;
    ticketed.ticket = id;   // stop() reaches the engine's question by it
    // The engine it would ask first is at its daily limit: the owner is asked first, and the lookup waits for the answer.
    if (m_asksAtLimit && request.kind != TranslationRequest::Kind::Paragraphs && !request.overLimit) {
        QString instead;
        const QString limited = limitedFirst(request, &instead);
        if (!limited.isEmpty()) {
            m_waiting.insert(id, Waiting{ticketed, state});
            const QDateTime renews = dailyLimitUntil(limited);
            QTimer::singleShot(0, this, [this, id, limited, renews, instead] {
                if (m_waiting.contains(id)) emit limitQuestion(id, limited, renews, instead);
            });
            return id;
        }
    }
    begin(id, ticketed, state);
    return id;
}

void TranslationService::begin(int id, const TranslationRequest& request, std::shared_ptr<Lookup> state)
{
    QTimer::singleShot(0, this, [this, id, request, state] { next(id, request, 0, {}, state); });
    // Never a lookup that waits forever (the owner's report, 2026-11-30: Gemini "just spins forever" on the desktop):
    // past its deadline it ends, saying so; an answer that comes later is still kept for next time.
    const int deadline = this->deadline(request.kind);
    QTimer::singleShot(deadline, this, [this, request, state] {
        if (state->done) return;
        state->done = true;
        const QString why = deadlineWhy(request.kind);
        logProblem(QStringLiteral("(all)"), why);
        finish(request, {}, why);
    });
}

void TranslationService::answerLimit(int id, bool anyway)
{
    if (!m_waiting.contains(id)) return;   // stopped meanwhile, or answered already
    Waiting w = m_waiting.take(id);
    if (w.state->done) return;
    w.request.overLimit = anyway;
    begin(id, w.request, w.state);
}

QDateTime TranslationService::dailyLimitUntil(const QString& provider) const
{
    return m_dailyLimited.contains(provider) ? pausedUntil(provider) : QDateTime();
}

bool TranslationService::considered(TranslationProvider* p, const TranslationRequest& request) const
{
    // As next() chooses whom to ask.
    if (!p) return false;
    const bool chosen = !request.onlyProvider.isEmpty();
    if (chosen && p->name() != request.onlyProvider) return false;
    const bool namesake = chosen && std::count_if(m_providers.begin(), m_providers.end(), [&](TranslationProvider* o) {
                                        return o && o->name() == request.onlyProvider;
                                    }) > 1;
    if (!p->isSetUp() || ((!chosen || namesake) && !p->handles(request))) return false;
    return !(m_offlineOnly && p->sendsTextOnline());
}

QString TranslationService::limitedFirst(const TranslationRequest& request, QString* instead) const
{
    QString first;
    for (TranslationProvider* p : orderFor(request)) {
        if (!considered(p, request)) continue;
        if (pausedUntil(p->name()).isValid()) {
            // Held back for a minute only: skipped, as next() does. For its daily limit: the one in question.
            if (first.isEmpty() && dailyLimitUntil(p->name()).isValid()) first = p->name();
            continue;
        }
        if (first.isEmpty()) return {};   // an engine before it answers: nothing to ask
        if (instead) *instead = p->name();
        break;
    }
    return first;
}

void TranslationService::logProblem(const QString& provider, const QString& what) const
{
    // A short record of what went wrong, to find out why an engine doesn't answer: which engine, what it said, when.
    // Never the text looked up, never a key. The last 200 lines are kept.
    if (m_logFile.isEmpty()) return;
    QStringList lines;
    QFile f(m_logFile);
    if (f.open(QIODevice::ReadOnly | QIODevice::Text)) lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    f.close();
    lines << QStringLiteral("%1  %2: %3").arg(QDateTime::currentDateTime().toString(Qt::ISODate), provider, QString(what).replace(QLatin1Char('\n'), QLatin1Char(' ')));
    while (lines.size() > 200) lines.removeFirst();
    if (f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) f.write((lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
}

bool TranslationService::cacheFits(const QString& provider, const TranslationRequest& request) const
{
    // The order decides, never what was kept: a kept answer is used only when no engine before its own in the list
    // would be asked now, and its own engine is still on (Gemini, then LM Studio, then the offline ones: the
    // owner's rule, 2026-11-23). One that is only held back (offline only, or paused for its limit) still counts:
    // its kept answers work with no internet.
    for (TranslationProvider* p : orderFor(request)) {
        if (!p) continue;
        if (p->name() == provider) return p->isSetUp() && p->handles(request);
        const bool asked = p->isSetUp() && p->handles(request) && !(m_offlineOnly && p->sendsTextOnline()) &&
                           !pausedUntil(p->name()).isValid();
        if (asked) return false;
    }
    return false;   // an engine that isn't in the list any more
}

TranslationResult TranslationService::offlineMeaning(const QString& text, const QString& from) const
{
    TranslationRequest r;
    r.text = text;
    r.from = from;
    for (OfflineDictionary* d : m_instant)
        if (d && d->isSetUp() && d->handles(r)) {
            const TranslationResult res = d->lookUp(text, from);
            if (!res.translation.isEmpty()) return res;
        }
    return {};
}

QString TranslationService::offlineDictionaryForm(const QString& text, const QString& from, const QString& hint) const
{
    // The first one only: another one's different reading of a word the first has as it is ("cansado") would key it
    // differently from one start to the next.
    for (OfflineDictionary* d : m_instant)
        if (d && d->isSetUp() && d->info().language == from) return d->dictionaryForm(text, from, hint);
    return {};
}

bool TranslationService::hasOfflineDictionary(const QString& language) const
{
    for (OfflineDictionary* d : m_instant)
        if (d && d->info().ok && (language.isEmpty() || d->info().language == language) &&
            (d->info().target.isEmpty() || d->info().target == languages::readerLanguage()))
            return true;
    return false;
}

void TranslationService::recordFailure(const QString& name, TranslationFailure f)
{
    m_status.insert(name, failureText(f));
    if (f == TranslationFailure::DailyLimit) {
        m_pausedUntil.insert(name, nextPacificMidnight(QDateTime::currentDateTimeUtc()));
        m_dailyLimited.insert(name);
    } else if (f == TranslationFailure::RateLimit && !dailyLimitUntil(name).isValid()) {
        m_pausedUntil.insert(name, QDateTime::currentDateTimeUtc().addSecs(60));
        m_dailyLimited.remove(name);
    }
}

void TranslationService::next(int id, const TranslationRequest& request, size_t from, QStringList why, std::shared_ptr<Lookup> state)
{
    // Stopped (or ended) before this engine's turn came, also before the first one was asked: nobody more is asked.
    if (state->done) return;
    const std::vector<TranslationProvider*> providers = orderFor(request);
    for (size_t i = from; i < providers.size(); ++i) {
        TranslationProvider* p = providers[i];
        if (!p) continue;
        const bool chosen = !request.onlyProvider.isEmpty();
        if (chosen && p->name() != request.onlyProvider) continue;
        // Asked by name, an engine answers even what it would otherwise leave to others (Gemini kept for Explain);
        // but of several with that name (the offline dictionaries), only the one for these languages.
        const bool namesake = chosen && std::count_if(m_providers.begin(), m_providers.end(), [&](TranslationProvider* o) {
                                            return o && o->name() == request.onlyProvider;
                                        }) > 1;
        if (!p->isSetUp() || ((!chosen || namesake) && !p->handles(request))) continue;
        if (m_offlineOnly && p->sendsTextOnline()) continue;
        // Held back for its limit: skipped, unless the owner said to ask it at its daily limit all the same.
        if (const QDateTime until = pausedUntil(p->name());
            until.isValid() && !(request.overLimit && m_dailyLimited.contains(p->name()))) {
            why << QStringLiteral("%1: %2").arg(p->name(), m_status.value(p->name()));
            continue;
        }
        emit asking(id, p->name());
        QPointer<TranslationService> self(this);
        const QString name = p->name();
        const bool keep = p->cacheable();
        const bool reportsMisses = p->reportsMisses();
        // Answered (or failed) in time; or given up on, and the next provider asked meanwhile.
        auto answered = std::make_shared<bool>(false);
        auto gaveUp = std::make_shared<bool>(false);
        if (const int waitMs = wait(name); waitMs > 0 && request.kind == TranslationRequest::Kind::Lookup) {
            QTimer::singleShot(waitMs, this, [this, id, request, i, why, name, state, answered, gaveUp, waitMs]() mutable {
                if (*answered || state->done) return;
                *gaveUp = true;
                ++state->late;
                why << QStringLiteral("%1: %2").arg(name, tr("no answer within %1 seconds").arg(QLocale().toString(waitMs / 1000.0, 'g', 3)));
                next(id, request, i + 1, why, state);
            });
        }
        QElapsedTimer took;
        took.start();
        const bool online = p->sendsTextOnline();
        p->translate(request, [self, id, request, i, why, name, keep, reportsMisses, state, answered, gaveUp, took, online](const TranslationResult& r, TranslationFailure f, const QString& detail) mutable {
            if (!self) return;
            *answered = true;
            const bool ok = f == TranslationFailure::None && !r.isEmpty();
            if (ok) {
                self->m_status.remove(name);
                // It answered at its limit (asked all the same): the limit is over, or was another model's.
                if (request.overLimit && self->m_dailyLimited.remove(name)) self->m_pausedUntil.remove(name);
                if (self->m_cache && keep) self->m_cache->cacheTranslation(request.cacheKey(), name, r.toJson());
            } else if (!(f == TranslationFailure::NotFound && !reportsMisses)) {
                self->recordFailure(name, f == TranslationFailure::None ? TranslationFailure::Failed : f);
                if (online)
                    self->logProblem(name, QStringLiteral("%1 after %2 s%3").arg(failureText(f == TranslationFailure::None ? TranslationFailure::Failed : f))
                                               .arg(took.elapsed() / 1000.0, 0, 'f', 1)
                                               .arg(detail.isEmpty() ? QString() : QStringLiteral(" (") + detail.left(700) + QLatin1Char(')')));
            }
            if (state->done && !*gaveUp) return;   // its deadline passed: ended already (kept above for next time)
            if (*gaveUp) {
                // Too late: another provider is answering or answered. Kept for next time (above), never shown over
                // that answer; shown only when nothing after it could answer.
                --state->late;
                if (state->done || !state->exhausted) return;
                if (ok) {
                    TranslationResult out = r;
                    out.keep = keep;
                    state->done = true;
                    self->finish(request, out, {});
                } else if (state->late == 0) {
                    state->done = true;
                    self->finish(request, {}, state->exhaustedWhy);
                }
                return;
            }
            if (ok) {
                TranslationResult out = r;
                out.keep = keep;
                state->done = true;
                self->finish(request, out, {});
                return;
            }
            if (!(f == TranslationFailure::NotFound && !reportsMisses))
                why << QStringLiteral("%1: %2").arg(name, failureText(f == TranslationFailure::None ? TranslationFailure::Failed : f));
            self->next(id, request, i + 1, why, state);
        });
        return;
    }
    Q_UNUSED(id);
    if (state->late > 0) {
        // Nothing after the online provider given up on could answer: its answer, when it comes, after all.
        state->exhausted = true;
        state->exhaustedWhy = why.join(QLatin1Char('\n'));
        return;
    }
    state->done = true;
    finish(request, {}, why.join(QLatin1Char('\n')));
}

void TranslationService::finish(const TranslationRequest& request, const TranslationResult& r, const QString& why)
{
    const QString key = flightKey(request);
    m_flights.remove(key);
    const QList<int> ids = m_inFlight.take(key);
    for (int id : ids) emit finished(id, r, why);
}

void TranslationService::stop(int id)
{
    // The lookup waiting with it (the same words asked twice) keeps waiting; the last one stopped ends the question.
    int ticket = id;
    for (auto it = m_inFlight.begin(); it != m_inFlight.end(); ++it) {
        if (!it->contains(id)) continue;
        it->removeAll(id);
        const QString key = it.key();
        if (!it->isEmpty()) return;
        m_inFlight.erase(it);
        const Flight f = m_flights.take(key);
        if (f.state) f.state->done = true;
        if (f.ticket > 0) ticket = f.ticket;
        // Waiting for the owner's answer at a daily limit: the question goes too.
        if (m_waiting.remove(ticket)) emit limitQuestionWithdrawn(ticket);
        break;
    }
    // Ended already (its deadline passed) or just now: what the engines are still asking for it stops too.
    for (TranslationProvider* p : m_providers)
        if (p) p->stop(ticket);
}

}  // namespace core
