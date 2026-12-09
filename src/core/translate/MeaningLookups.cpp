#include "MeaningLookups.h"

#include "SavedWords.h"
#include "TranslationService.h"

#include "core/services/WordLog.h"

#include <QTimer>

namespace core {

namespace {

QString languageOf(const WordEntry& w) { return w.language == QLatin1String("und") ? QString() : w.language; }

// An answer's meanings: its own first, then its other meanings, each once.
QStringList meaningsOf(const TranslationResult& r)
{
    QStringList out;
    auto add = [&out](const QString& m) {
        const QString s = m.simplified();
        if (!s.isEmpty() && !out.contains(s)) out << s;
    };
    add(r.translation);
    for (const QString& a : r.alternatives) add(a);
    return out;
}

}  // namespace

MeaningChoices::MeaningChoices(TranslationService* service, QObject* parent) : QObject(parent), m_service(service)
{
    if (!service) return;
    connect(service, &TranslationService::finished, this, [this](int id, const TranslationResult& r, const QString& why) {
        if (!m_ids.contains(id)) return;
        const int at = m_ids.take(id);
        if (at < 0 || at >= int(m_sources.size())) return;
        MeaningSource& s = m_sources[at];
        s.asking = false;
        s.meanings = meaningsOf(r);
        if (s.meanings.isEmpty()) {
            // The engine is named above its answers: its reason without its name again.
            QString reason = why.trimmed();
            const QString prefix = s.engine + QStringLiteral(": ");
            if (reason.startsWith(prefix) && !reason.contains(QLatin1Char('\n'))) reason = reason.mid(prefix.size());
            s.why = reason.isEmpty() ? tr("No meaning found.") : reason;
        }
        emit changed();
    });
}

TranslationRequest MeaningChoices::requestFor(const WordEntry& word)
{
    TranslationRequest r;
    r.text = word.headword();
    r.from = languageOf(word);
    // The sentence tells which meaning fits there, when the form asked is in it.
    if (word.sentence.size() <= 600 && word.sentence != r.text && word.sentence.contains(r.text, Qt::CaseInsensitive)) r.sentence = word.sentence;
    return r;
}

void MeaningChoices::ask(const WordEntry& word, bool offlineOnly)
{
    m_ids.clear();
    m_sources.clear();
    if (!m_service || word.id == 0) {
        emit changed();
        return;
    }
    const QString wordList = SavedWords::tr("Your Word List");   // what it gives is the word's own meanings
    m_service->setOfflineOnly(offlineOnly);
    for (const QString& name : m_service->engines()) {
        if (name == wordList) continue;
        MeaningSource s;
        s.engine = name;
        if (!m_service->canAsk(name)) {
            s.asking = false;
            s.why = tr("Not asked: this book is kept offline (Keep This Book Offline).");
            m_sources << s;
            continue;
        }
        m_sources << s;
        TranslationRequest r = requestFor(word);
        r.onlyProvider = name;
        m_ids.insert(m_service->translate(r), int(m_sources.size()) - 1);
    }
    emit changed();
}

bool MeaningChoices::asking() const
{
    for (const MeaningSource& s : m_sources)
        if (s.asking) return true;
    return false;
}

MeaningFinder::MeaningFinder(TranslationService* service, WordLog* log, QObject* parent)
    : QObject(parent), m_service(service), m_log(log)
{
    if (!service) return;
    connect(service, &TranslationService::finished, this, [this](int id, const TranslationResult& r, const QString&) {
        if (!m_running || id != m_lookup || id == 0) return;
        m_lookup = 0;
        if (m_at < int(m_ids.size()) && !r.translation.trimmed().isEmpty()) {
            const WordEntry w = m_log->word(m_ids[m_at]);
            TranslationResult got = r;
            got.text = w.text;
            if (w.id && w.translation.trimmed().isEmpty() && m_log->fillMeaning(w.id, got, false)) ++m_filled;
        }
        ++m_at;
        emit progress();
        QTimer::singleShot(0, this, &MeaningFinder::next);
    });
}

int MeaningFinder::start()
{
    if (m_running || !m_service || !m_log) return 0;
    m_ids = m_log->wordsWithoutMeaning();
    m_at = 0;
    m_filled = 0;
    m_lookup = 0;
    if (m_ids.isEmpty()) return 0;
    m_running = true;
    emit progress();
    QTimer::singleShot(0, this, &MeaningFinder::next);
    return int(m_ids.size());
}

void MeaningFinder::stop()
{
    if (!m_running) return;
    m_running = false;
    m_lookup = 0;
    emit finished();
}

void MeaningFinder::next()
{
    if (!m_running) return;
    while (m_at < int(m_ids.size())) {
        const WordEntry w = m_log->word(m_ids[m_at]);
        // Removed, or given a meaning meanwhile (on another device, by hand): nothing to look up.
        if (w.id == 0 || !w.translation.trimmed().isEmpty() || w.edited) {
            ++m_at;
            continue;
        }
        TranslationRequest r;
        r.text = w.text;
        r.sentence = w.sentence.size() > 600 || w.sentence == w.text ? QString() : w.sentence;
        r.from = languageOf(w);
        m_service->setOfflineOnly(w.bookId && bookOffline && bookOffline(w.bookId));
        m_lookup = m_service->translate(r);
        return;
    }
    m_running = false;
    emit progress();
    emit finished();
}

}  // namespace core
