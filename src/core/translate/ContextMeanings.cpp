#include "ContextMeanings.h"

#include "AiProviders.h"
#include "LanguagePacks.h"
#include "TranslationService.h"

#include "core/format/Book.h"
#include "core/format/FormatPlugin.h"
#include "core/layout/Flow.h"
#include "core/layout/Sentence.h"
#include "core/services/Library.h"
#include "core/services/WordLog.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTimer>

#include <algorithm>
#include <map>
#include <memory>
#include <utility>

namespace core {

namespace {

QString tr(const char* text) { return QCoreApplication::translate("ContextMeanings", text); }

QString englishName(const QString& code)
{
    const QString name = QLocale::languageToString(QLocale(code).language());
    return name.isEmpty() || name == QLatin1String("C") ? code : name;
}

// The same meaning, whatever its capitals and spaces.
QString fold(const QString& s) { return s.simplified().toCaseFolded(); }

}  // namespace

ContextMeanings::ContextMeanings(WordLog* words, Library* library, QObject* parent)
    : QObject(parent), m_words(words), m_library(library), m_net(new QNetworkAccessManager(this)), m_resume(new QTimer(this)),
      m_soon(new QTimer(this))
{
    m_base = ai::localOverride("FREEREADER_GEMINI_URL");
    if (!m_base.isValid()) m_base = QUrl(QStringLiteral("https://generativelanguage.googleapis.com"));
    m_resume->setSingleShot(true);
    connect(m_resume, &QTimer::timeout, this, [this] {
        // The daily allowance renewed: the new words waiting are asked (a run started by hand stopped instead).
        m_resumesAt = {};
        runWaiting();
    });
    m_soon->setSingleShot(true);
    connect(m_soon, &QTimer::timeout, this, &ContextMeanings::runWaiting);
}

void ContextMeanings::defineSoon(int wordId)
{
    if (wordId <= 0) return;
    m_pending.insert(wordId);
    // Saved again before the moment is over: the moment starts again (the words of a page asked together).
    if (!m_running && !m_resume->isActive()) m_soon->start(s_autoDelayMs);
}

void ContextMeanings::runWaiting()
{
    if (m_running || m_resume->isActive() || m_pending.isEmpty()) return;   // after the run, or the allowance renewed
    if (m_key.isEmpty()) {
        m_pending.clear();
        return;
    }
    if (m_limitAt.isValid() && QDateTime::currentDateTimeUtc() < m_limitAt) {
        // Today's allowance used up: the new words wait for it (asked when it renews, while the app is open).
        m_resumesAt = m_limitAt;
        m_resume->start(int(qMin<qint64>(QDateTime::currentDateTimeUtc().msecsTo(m_limitAt), 24LL * 3600 * 1000)));
        return;
    }
    const QSet<int> ids = std::exchange(m_pending, {});
    const QList<Word> words = collect(-1, ids);
    if (!words.isEmpty()) begin(words, false, true);
}

void ContextMeanings::writeLog(const QString& line)
{
    // One line each: the time, which kind of run, what happened (no key, no sentence: only counts and Google's answers).
    if (m_logFile.isEmpty()) return;
    if (QFileInfo(m_logFile).size() > kLogBytes) {
        // Kept small: the older lines go to <name>.old (one file of them).
        QFile::remove(m_logFile + QStringLiteral(".old"));
        QFile::rename(m_logFile, m_logFile + QStringLiteral(".old"));
    }
    QFile f(m_logFile);
    if (!f.open(QIODevice::Append | QIODevice::Text)) return;
    const char* kind = m_trial ? "trial" : m_auto ? "new words" : "run";
    f.write(QStringLiteral("%1 %2: %3\n")
                .arg(QDateTime::currentDateTime().toString(Qt::ISODate), QLatin1String(kind), line)
                .toUtf8());
}

QString ContextMeanings::undoFileNow() const
{
    if (!m_auto) return m_undoFile;
    if (m_autoFolder.isEmpty()) return {};
    return m_autoFolder + QStringLiteral("/context-auto-undo-%1.jsonl").arg(QDate::currentDate().toString(QStringLiteral("yyyyMMdd")));
}

bool ContextMeanings::backUp(const QString& file)
{
    // SQLite's own copy of the whole library (never over a file there).
    if (file.isEmpty() || QFileInfo::exists(file)) return true;
    QSqlQuery v(QSqlDatabase::database(m_library ? m_library->connectionName() : QString()));
    v.prepare(QStringLiteral("VACUUM INTO ?"));
    v.addBindValue(file);
    return v.exec();
}

QList<ContextMeanings::Unused> ContextMeanings::unusedMeanings()
{
    QList<Unused> out;
    if (!m_words || !m_words->isOpen()) return out;
    // Only words with nothing left to ask: a sentence not asked yet may use a meaning.
    QSet<int> left;
    for (const Word& w : collect()) left.insert(w.id);
    for (const WordEntry& e : m_words->words()) {
        if (e.passage || e.alternatives.isEmpty() || left.contains(e.id)) continue;
        const QList<WordSeenAt> places = m_words->places(e.id);
        bool asked = !e.contextChecked.isEmpty(), ownIsPlace = false;
        QSet<QString> used;
        for (const WordSeenAt& p : places) {
            if (p.contextChecked.isEmpty()) continue;
            asked = true;
            if (!p.meaning.trimmed().isEmpty()) used.insert(fold(p.meaning));
            if (p.sentence.simplified() == e.sentence.simplified()) ownIsPlace = true;
        }
        if (!asked) continue;                            // never asked: its meanings are all it has
        if (e.edited && !ownIsPlace && !e.sentence.trimmed().isEmpty()) continue;   // its own sentence's meaning unknown
        Unused u;
        u.wordId = e.id;
        u.word = e.text;
        u.shown = e.translation;
        u.before = e.alternatives;
        for (const QString& m : e.alternatives) {
            if (used.contains(fold(m)) || fold(m) == fold(e.translation)) u.after << m;
            else u.removed << m;
        }
        if (!u.removed.isEmpty()) out << u;
    }
    return out;
}

int ContextMeanings::removeUnused(const QList<Unused>& words, const QString& undoFile, const QString& backupFile)
{
    if (m_running || !m_words || words.isEmpty()) return 0;
    if (!backUp(backupFile)) return -1;
    int changed = 0;
    for (const Unused& u : words) {
        ContextUpdate c;
        c.alternatives = u.after;   // the meaning shown, its part of speech and its places stay as they are
        if (m_words->applyContext(u.wordId, c, undoFile)) ++changed;
    }
    return changed;
}

int ContextMeanings::undo(const QString& undoFile)
{
    if (m_running || !m_words) return 0;
    return m_words->undoContext(undoFile);
}

QString ContextMeanings::stamp() const
{
    return QStringLiteral("%1 %2").arg(QLatin1String(kModel), QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-dd")));
}

// ---------------------------------------------------------------- what is left

QList<ContextMeanings::Word> ContextMeanings::collect(int limit, const QSet<int>& only)
{
    QList<Word> out;
    m_unreadable = 0;
    if (!m_words || !m_words->isOpen()) return out;
    // The books here by fingerprint (their files), opened when a place needs its sentence; their chapters' text once.
    QHash<QString, QString> paths;
    if (m_library) {
        QSqlQuery q(QSqlDatabase::database(m_library->connectionName()));
        if (q.exec(QStringLiteral("SELECT CASE WHEN local_only<>0 THEN local_hash ELSE content_hash END AS hash, path FROM books "
                                  "WHERE hash<>'' AND path NOT LIKE 'sync:%' ORDER BY id")))
            while (q.next())
                if (!paths.contains(q.value(0).toString())) paths.insert(q.value(0).toString(), q.value(1).toString());
    }
    std::map<QString, std::shared_ptr<Book>> books;
    std::map<std::pair<QString, int>, std::shared_ptr<layout::ChapterFlow>> flows;
    auto sentenceIn = [&](const QString& hash, int spine, int start, int end) -> QString {
        if (hash.isEmpty() || spine < 0 || !paths.contains(hash)) return {};
        auto b = books.find(hash);
        if (b == books.end()) {
            QString error;
            b = books.emplace(hash, FormatRegistry::instance().open(paths.value(hash), &error)).first;
        }
        if (!b->second || spine >= int(b->second->spine.size())) return {};
        auto f = flows.find({hash, spine});
        if (f == flows.end()) f = flows.emplace(std::make_pair(hash, spine), layout::buildFlow(*b->second, spine, layout::FlowOptions())).first;
        return f->second ? layout::sentenceAt(*f->second, start, qMax(start + 1, end)) : QString();
    };
    QList<WordEntry> entries;
    if (only.isEmpty()) {
        entries = m_words->words();
    } else {
        for (int id : only)
            if (const WordEntry e = m_words->word(id); e.id > 0) entries << e;
    }
    for (const WordEntry& e : std::as_const(entries)) {
        if (e.passage) continue;
        Word w;
        w.id = e.id;
        w.text = e.text;
        w.headword = e.headword();
        w.language = e.language.isEmpty() ? QStringLiteral("es") : e.language;
        w.shown = e.translation;
        w.others = e.alternatives;
        w.edited = e.edited;   // chosen by hand (a run leaves it as it was)
        auto add = [&w](const QString& text, bool own, const Sentence::At* at) {
            const QString t = text.simplified();
            if (t.isEmpty()) return;
            for (Sentence& s : w.sentences)
                if (s.text == t) {
                    s.own = s.own || own;
                    if (at) s.places << *at;
                    return;
                }
            Sentence s;
            s.text = t;
            s.own = own;
            if (at) s.places << *at;
            w.sentences << s;
        };
        const QList<WordSeenAt> places = m_words->places(e.id);
        // Its own sentence, unless asked before: as one of its places, or on the word when it is no place's (a word
        // looked up again has the new place's sentence as its own: asked with that place, so its meaning shown follows).
        bool ownAsked = false, ownIsPlace = false;
        for (const WordSeenAt& p : places)
            if (p.sentence.simplified() == e.sentence.simplified()) {
                ownIsPlace = true;
                ownAsked = ownAsked || !p.contextChecked.isEmpty();
            }
        if (!ownIsPlace && !e.contextChecked.isEmpty()) ownAsked = true;
        if (!ownAsked) add(e.sentence, true, nullptr);
        for (const WordSeenAt& p : places) {
            if (!p.contextChecked.isEmpty()) continue;
            Sentence::At at;
            at.book = p.bookHash;
            at.spine = p.spine;
            at.start = p.start;
            QString text = p.sentence;
            if (text.trimmed().isEmpty()) {
                text = sentenceIn(p.bookHash, p.spine, p.start, p.end);
                at.read = true;
            }
            if (text.trimmed().isEmpty()) {
                ++m_unreadable;
                continue;
            }
            add(text, false, &at);
        }
        if (w.sentences.isEmpty()) continue;
        out << w;
        if (limit > 0 && int(out.size()) >= limit) break;
    }
    return out;
}

// ---------------------------------------------------------------- the question and its answer

QString ContextMeanings::systemPrompt(const QString& to)
{
    return QStringLiteral("You are a careful bilingual dictionary and translator. You help a reader whose language is %1 read books. "
                          "Answer only with the requested JSON object.")
        .arg(englishName(to));
}

QString ContextMeanings::question(const QList<Word>& words, const QString& to)
{
    const QString from = englishName(words.isEmpty() ? QStringLiteral("es") : words.first().language), lang = englishName(to);
    QJsonArray items;
    for (const Word& w : words) {
        QStringList saved;
        if (!w.shown.trimmed().isEmpty()) saved << w.shown;
        for (const QString& o : w.others)
            if (!o.trimmed().isEmpty() && !saved.contains(o)) saved << o;
        QJsonArray sentences;
        for (int i = 0; i < int(w.sentences.size()); ++i)
            sentences.append(QJsonObject{{QStringLiteral("n"), i + 1}, {QStringLiteral("text"), w.sentences[i].text}});
        items.append(QJsonObject{{QStringLiteral("id"), w.id},
                                 {QStringLiteral("word"), w.text},
                                 {QStringLiteral("dictionary_form"), w.headword},
                                 {QStringLiteral("meanings_saved"), QJsonArray::fromStringList(saved)},
                                 {QStringLiteral("sentences"), sentences}});
    }
    QString p;
    p += QStringLiteral("Below are %1 words from the reader's word list, each with the sentences from books it was read in, numbered. "
                        "In a sentence the word may be in another form of the same word (another tense or person of a verb, a plural, "
                        "a feminine). meanings_saved are the meanings the reader's list already has for it; some may be wrong.\n\n")
             .arg(from);
    p += QStringLiteral("Words:\n") + QString::fromUtf8(QJsonDocument(items).toJson(QJsonDocument::Indented)) + QStringLiteral("\n");
    p += QStringLiteral("Fill in this JSON: words, one object per word above, in the same order, each with:\n");
    p += QStringLiteral("- id: the word's id above.\n");
    p += QStringLiteral("- dictionary_form: its dictionary form in %1 (the infinitive of a verb; the masculine singular of a noun or "
                        "adjective).\n").arg(from);
    p += QStringLiteral("- sentences: one per sentence above, each with n (its number); meaning: what the word means in that sentence, "
                        "in %1, 1 to 4 words as a dictionary gloss gives that sense (a verb as \"to ...\"); part_of_speech: its part "
                        "of speech there in %1, with gender for nouns and tense for verbs; translation: the whole sentence in natural "
                        "%1.\n").arg(lang);
    p += QStringLiteral("- senses: the word's distinct meanings in these sentences, each once, with meaning (worded as in sentences: two "
                        "sentences that use the word in the same sense give one sense, worded the same), sentences (their numbers), "
                        "and same_as: the one of meanings_saved that has this same sense, copied exactly, or \"\" when none has it.\n");
    return p;
}

QJsonObject ContextMeanings::answerSchema()
{
    const QJsonObject str{{QStringLiteral("type"), QStringLiteral("string")}};
    const QJsonObject integer{{QStringLiteral("type"), QStringLiteral("integer")}};
    auto object = [](const QJsonObject& props) {
        QJsonArray required;
        for (auto it = props.begin(); it != props.end(); ++it) required.append(it.key());
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                           {QStringLiteral("properties"), props},
                           {QStringLiteral("required"), required},
                           {QStringLiteral("additionalProperties"), false}};
    };
    auto array = [](const QJsonObject& item) { return QJsonObject{{QStringLiteral("type"), QStringLiteral("array")}, {QStringLiteral("items"), item}}; };
    const QJsonObject sentence = object({{QStringLiteral("n"), integer}, {QStringLiteral("meaning"), str},
                                         {QStringLiteral("part_of_speech"), str}, {QStringLiteral("translation"), str}});
    const QJsonObject sense = object({{QStringLiteral("meaning"), str}, {QStringLiteral("sentences"), array(integer)}, {QStringLiteral("same_as"), str}});
    const QJsonObject word = object({{QStringLiteral("id"), integer}, {QStringLiteral("dictionary_form"), str},
                                     {QStringLiteral("sentences"), array(sentence)}, {QStringLiteral("senses"), array(sense)}});
    return object({{QStringLiteral("words"), array(word)}});
}

ContextMeanings::Applied ContextMeanings::applied(const Word& w, const QJsonObject& answer)
{
    Applied a;
    a.change.wordId = w.id;
    a.change.word = w.text;
    a.change.shownBefore = w.shown;
    a.change.othersBefore = w.others;
    // The meanings it has, as written (Gemini says which is the same sense: same_as).
    QStringList saved;
    if (!w.shown.trimmed().isEmpty()) saved << w.shown;
    for (const QString& o : w.others)
        if (!o.trimmed().isEmpty()) saved << o;
    auto savedAs = [&saved](const QString& m) {
        for (const QString& s : saved)
            if (fold(s) == fold(m)) return s;
        return QString();
    };
    // Each sentence's answer, by its number.
    QHash<int, QJsonObject> byN;
    for (const QJsonValue& v : answer.value(QLatin1String("sentences")).toArray()) {
        const QJsonObject s = v.toObject();
        const int n = s.value(QLatin1String("n")).toInt();
        if (n >= 1 && n <= int(w.sentences.size())) byN.insert(n, s);
    }
    // Its distinct senses: one it has already keeps its wording; a new one comes as Gemini words it.
    struct Sense {
        QString text;
        QSet<int> sentences;
    };
    QList<Sense> senses;
    auto senseFor = [&senses](const QString& text) -> Sense& {
        for (Sense& s : senses)
            if (fold(s.text) == fold(text)) return s;
        senses.append(Sense{text, {}});
        return senses.last();
    };
    for (const QJsonValue& v : answer.value(QLatin1String("senses")).toArray()) {
        const QJsonObject s = v.toObject();
        const QString same = savedAs(s.value(QLatin1String("same_as")).toString());
        const QString text = !same.isEmpty() ? same : s.value(QLatin1String("meaning")).toString().simplified();
        if (text.isEmpty()) continue;
        Sense& sense = senseFor(text);
        for (const QJsonValue& n : s.value(QLatin1String("sentences")).toArray()) sense.sentences.insert(n.toInt());
    }
    // A sentence no sense lists: its own meaning (one the word has, as written).
    for (auto it = byN.cbegin(); it != byN.cend(); ++it) {
        bool listed = false;
        for (const Sense& s : std::as_const(senses)) listed = listed || s.sentences.contains(it.key());
        if (listed) continue;
        const QString m = it.value().value(QLatin1String("meaning")).toString().simplified();
        if (m.isEmpty()) continue;
        const QString same = savedAs(m);
        senseFor(same.isEmpty() ? m : same).sentences.insert(it.key());
    }
    auto senseOf = [&senses](int n) {
        for (const Sense& s : senses)
            if (s.sentences.contains(n)) return s.text;
        return QString();
    };
    // The meaning shown: the one in its own sentence (its flashcard's), unless chosen by hand.
    int own = 0;
    for (int i = 0; i < int(w.sentences.size()); ++i)
        if (w.sentences[i].own && byN.contains(i + 1)) own = i + 1;
    a.ownAsked = own > 0;
    QString shown = w.shown;
    if (own && !w.edited && !senseOf(own).isEmpty()) shown = senseOf(own);
    if (own) {
        a.partOfSpeech = byN.value(own).value(QLatin1String("part_of_speech")).toString().simplified();
        a.sentenceTranslation = byN.value(own).value(QLatin1String("translation")).toString().simplified();
    }
    // The others: every sense found (the most sentences first), then the meanings it had; each once.
    std::stable_sort(senses.begin(), senses.end(), [](const Sense& x, const Sense& y) { return x.sentences.size() > y.sentences.size(); });
    QStringList others;
    auto addOther = [&](const QString& m) {
        if (m.trimmed().isEmpty() || fold(m) == fold(shown)) return;
        for (const QString& o : std::as_const(others))
            if (fold(o) == fold(m)) return;
        others << m.trimmed();
    };
    for (const Sense& s : std::as_const(senses)) addOther(s.text);
    for (const QString& s : std::as_const(saved)) addOther(s);
    a.change.shownAfter = shown;
    a.change.othersAfter = others;
    // Each place: what the word means in its sentence.
    for (int i = 0; i < int(w.sentences.size()); ++i) {
        const Sentence& s = w.sentences[i];
        if (!byN.contains(i + 1)) continue;
        const QJsonObject o = byN.value(i + 1);
        const QString meaning = senseOf(i + 1);
        a.change.inSentences << QStringLiteral("%1 · «%2»").arg(meaning, s.text);
        for (const Sentence::At& at : s.places) {
            Applied::PlaceMeaning p;
            p.at = at;
            p.sentence = s.text;
            p.meaning = meaning;
            p.partOfSpeech = o.value(QLatin1String("part_of_speech")).toString().simplified();
            p.translation = o.value(QLatin1String("translation")).toString().simplified();
            a.places << p;
        }
    }
    return a;
}

// ---------------------------------------------------------------- running

bool ContextMeanings::start()
{
    if (m_running) return false;
    // Everything left: the new words waiting too.
    QList<Word> words = collect();
    m_pending.clear();
    m_soon->stop();
    return begin(words, false);
}

bool ContextMeanings::startTrial(int count)
{
    // The ten with the most sentences (where meanings differ most), then the newest.
    QList<Word> all = collect();
    QList<Word> most = all;
    std::stable_sort(most.begin(), most.end(), [](const Word& a, const Word& b) { return a.sentences.size() > b.sentences.size(); });
    QList<Word> chosen;
    QSet<int> ids;
    for (const Word& w : std::as_const(most)) {
        if (int(chosen.size()) >= qMin(10, count / 2)) break;
        chosen << w;
        ids.insert(w.id);
    }
    for (const Word& w : std::as_const(all)) {
        if (int(chosen.size()) >= count) break;
        if (!ids.contains(w.id)) chosen << w;
    }
    return begin(chosen, true);
}

bool ContextMeanings::begin(QList<Word> words, bool trial, bool automatic)
{
    if (m_running) return false;
    m_resume->stop();
    if (!automatic) m_changes.clear();   // new words: added to what the last run changed
    m_trial = trial;
    m_auto = automatic;
    m_totalWords = int(words.size());
    m_doneWords = m_doneSentences = m_failedWords = m_failuresInARow = 0;
    m_totalSentences = 0;
    for (const Word& w : std::as_const(words)) m_totalSentences += int(w.sentences.size());
    m_resumesAt = {};
    m_limitAt = {};
    m_limitPerDay = 0;
    m_limitMessage.clear();
    if (m_key.isEmpty()) {
        m_status = tr("No Gemini key is saved (Settings > Translation).");
        emit finished(false, m_status);
        return false;
    }
    if (words.isEmpty()) {
        m_status = tr("Every word is defined in context already.");
        emit finished(true, m_status);
        return false;
    }
    // A copy of the whole library before anything changes (once a run started by hand; never over a file there).
    if (!trial && !automatic && m_words && !backUp(m_backupFile)) {
        m_status = tr("Couldn't copy the library first, so nothing was changed.");
        emit finished(false, m_status);
        return false;
    }
    // Questions of about kSentencesPerQuestion sentences, each word whole, one language each.
    std::stable_sort(words.begin(), words.end(), [](const Word& a, const Word& b) { return a.language < b.language; });
    m_queue.clear();
    Question q;
    int sentences = 0;
    for (const Word& w : std::as_const(words)) {
        const bool otherLanguage = !q.words.isEmpty() && q.words.first().language != w.language;
        if (!q.words.isEmpty() && (otherLanguage || sentences + int(w.sentences.size()) > kSentencesPerQuestion)) {
            m_queue << q;
            q = Question();
            sentences = 0;
        }
        q.words << w;
        sentences += int(w.sentences.size());
    }
    if (!q.words.isEmpty()) m_queue << q;
    m_running = true;
    m_stopping = false;
    ++m_runId;        // answers of a run before are dropped from now on
    m_onTheWay = 0;   // so they no longer count as on their way
    m_lastProblem.clear();
    m_flyingWords.clear();
    writeLog(QStringLiteral("started: %1 words, %2 sentences, %3 questions").arg(m_totalWords).arg(m_totalSentences).arg(m_queue.size()));
    m_status = automatic ? tr("Defining new words in context…") : tr("Asking Gemini Flash…");
    emit progress();
    askNext();
    return true;
}

void ContextMeanings::stop()
{
    // Stop (the owner's rule, 2026-12-15: "stop, finish should save the questions already on their way, but only if
    // they're complete ... make sure that we don't drop any data"): nothing more is asked; the questions already sent
    // are waited for, and an answer that comes back whole is saved. One that doesn't (an error, an answer cut short
    // or unreadable) leaves its words unasked, for the next run: a word is marked asked only when its answer is saved.
    if (!m_running && !m_resume->isActive()) return;
    m_resume->stop();
    m_resumesAt = {};
    m_queue.clear();
    m_pending.clear();   // the new words waiting too (Start asks them with the others)
    m_soon->stop();
    if (m_running && m_onTheWay > 0) {
        if (m_stopping) return;
        m_stopping = true;
        m_savedWhileStopping = 0;
        writeLog(QStringLiteral("stopping: waiting for the %1 questions on their way").arg(m_onTheWay));
        m_status = m_onTheWay == 1 ? tr("Stopping: waiting for the question already sent (its answer is saved if it comes back whole)…")
                                   : tr("Stopping: waiting for the %1 questions already sent (their answers are saved if they come back whole)…")
                                         .arg(m_onTheWay);
        emit progress();
        return;
    }
    ++m_runId;   // nothing is on its way
    m_onTheWay = 0;
    end(false, tr("Stopped. Start again to go on with the words left."));
}

void ContextMeanings::finishStopping()
{
    m_stopping = false;
    m_queue.clear();
    ++m_runId;
    auto counted = [](int n, const char* one, const char* many) { return n == 1 ? tr(one) : tr(many).arg(QLocale().toString(n)); };
    end(false, m_savedWhileStopping > 0
                   ? tr("Stopped. The answers that came back after Stop were saved (%1). Start again to go on with the words left.")
                         .arg(counted(m_savedWhileStopping, "1 word", "%1 words"))
                   : tr("Stopped. Start again to go on with the words left."));
}

void ContextMeanings::end(bool completed, const QString& why)
{
    m_running = false;
    m_status = why;
    writeLog(QStringLiteral("ended: ") + why);
    emit progress();
    emit finished(completed, why);
    // New words saved meanwhile: asked after a moment.
    if (!m_pending.isEmpty() && !m_running && !m_resume->isActive()) m_soon->start(s_autoDelayMs);
}

void ContextMeanings::askNext()
{
    while (m_running && m_onTheWay < kAtOnce && !m_queue.isEmpty()) {
        const Question q = m_queue.takeFirst();
        send(q);
    }
    if (m_running && m_onTheWay == 0 && m_queue.isEmpty()) {
        auto counted = [](int n, const char* one, const char* many) { return n == 1 ? tr(one) : tr(many).arg(QLocale().toString(n)); };
        const QString done = m_trial ? tr("Trial done: %1 asked. Nothing was changed.").arg(counted(m_doneWords, "1 word", "%1 words"))
                             : m_auto ? tr("New words defined in context: %1.").arg(counted(m_doneWords, "1 word", "%1 words"))
                                      : tr("Done: %1 defined in context, %2.")
                                            .arg(counted(m_doneWords, "1 word", "%1 words"), counted(m_doneSentences, "1 sentence", "%1 sentences"));
        // Words without an answer: how many, and the last reason (Google's own words when it gave one).
        end(true, m_failedWords > 0 ? done + QLatin1Char(' ') +
                                          (m_lastProblem.isEmpty() ? tr("%1 words got no answer: start again for them.").arg(m_failedWords)
                                                                   : tr("%1 words got no answer (%2): start again for them.")
                                                                         .arg(m_failedWords)
                                                                         .arg(m_lastProblem))
                                    : done);
    }
}

void ContextMeanings::putBack(const Question& q, int delayMs)
{
    // Asked again after a moment, first in line.
    m_queue.prepend(q);
    const qint64 run = m_runId;
    QTimer::singleShot(delayMs, this, [this, run] {
        if (run == m_runId) askNext();
    });
}

void ContextMeanings::send(Question q)
{
    ++m_onTheWay;
    ++q.tries;
    if (q.serial == 0) q.serial = ++m_serial;
    int sentences = 0;
    QList<int> ids;
    for (const Word& w : std::as_const(q.words)) {
        sentences += int(w.sentences.size());
        ids << w.id;
    }
    m_flyingWords.insert(q.serial, ids);
    writeLog(QStringLiteral("question %1 sent: %2 words, %3 sentences, try %4%5")
                 .arg(q.serial)
                 .arg(q.words.size())
                 .arg(sentences)
                 .arg(q.tries)
                 .arg(q.simple ? QStringLiteral(" (without the answer's shape)") : QString()));
    const QString to = languages::readerLanguage();
    QUrl url = m_base;
    url.setPath(QStringLiteral("/v1beta/models/%1:generateContent").arg(QLatin1String(kModel)));
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("x-goog-api-key", m_key.toUtf8());
    req.setTransferTimeout(kTimeoutMs);
    QJsonObject gen{{QStringLiteral("responseMimeType"), QStringLiteral("application/json")}, {QStringLiteral("maxOutputTokens"), kMaxOutputTokens}};
    if (!q.simple) {
        gen[QStringLiteral("responseJsonSchema")] = answerSchema();
        // A little thinking: the senses are told apart better (the owner wants accuracy; measured 2026-12-10).
        gen[QStringLiteral("thinkingConfig")] = QJsonObject{{QStringLiteral("thinkingLevel"), QStringLiteral("low")}};
    }
    const QJsonObject body{
        {QStringLiteral("systemInstruction"), QJsonObject{{QStringLiteral("parts"), QJsonArray{QJsonObject{{QStringLiteral("text"), systemPrompt(to)}}}}}},
        {QStringLiteral("contents"), QJsonArray{QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                                            {QStringLiteral("parts"), QJsonArray{QJsonObject{{QStringLiteral("text"), question(q.words, to)}}}}}}},
        {QStringLiteral("generationConfig"), gen},
    };
    QNetworkReply* reply = m_net->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    const qint64 run = m_runId;
    connect(reply, &QNetworkReply::finished, this, [this, reply, q, run] {
        reply->deleteLater();
        if (run != m_runId) return;   // stopped meanwhile
        --m_onTheWay;
        const QByteArray raw = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QJsonObject o = QJsonDocument::fromJson(raw).object();
        const QString message = o.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString();
        m_flyingWords.remove(q.serial);
        // Google's own reason (shortened), for the status line and the log.
        const QString reason = message.simplified().left(160);
        writeLog(QStringLiteral("answer to question %1: HTTP %2%3%4")
                     .arg(q.serial)
                     .arg(status)
                     .arg(status == 0 ? QStringLiteral(" (") + reply->errorString() + QLatin1Char(')') : QString())
                     .arg(reason.isEmpty() ? QString() : QStringLiteral(": ") + reason));
        if (m_stopping) {
            // Stopping: a whole answer is saved; anything else is asked by the next run (its words stay unasked).
            QString finish;
            const QJsonObject answer = status == 200 ? parseAnswer(o, &finish) : QJsonObject();
            const bool whole = !answer.value(QLatin1String("words")).toArray().isEmpty() && (finish.isEmpty() || finish == QLatin1String("STOP"));
            if (whole) {
                const int before = m_doneWords - m_failedWords;
                answered(q, answer);
                m_savedWhileStopping += (m_doneWords - m_failedWords) - before;
                writeLog(QStringLiteral("  kept while stopping: question %1").arg(q.serial));
            } else {
                writeLog(QStringLiteral("  not kept while stopping: question %1 (%2), its %3 words are asked next time")
                             .arg(q.serial)
                             .arg(status == 200 ? (finish.isEmpty() ? QStringLiteral("unreadable") : finish) : QStringLiteral("HTTP %1").arg(status))
                             .arg(q.words.size()));
            }
            if (m_onTheWay == 0) finishStopping();
            else emit progress();
            return;
        }
        auto failedAgain = [&](QString what) {
            // Asked again after a growing pause; after many failures in a row, the run stops (what's done stays).
            // The run ended meanwhile (the daily limit): its words stay unasked, for the next run.
            if (!m_running) return;
            if (!reason.isEmpty() && !what.contains(reason)) what += QStringLiteral(": ") + reason;
            m_lastProblem = what;
            ++m_failuresInARow;
            if (m_failuresInARow > 8) {
                m_queue.clear();
                if (m_onTheWay == 0) end(false, tr("Google isn't answering (%1). What was done is kept: start again later.").arg(what));
                else m_status = what;
                return;
            }
            m_status = tr("Google is busy (%1): asking again in a moment…").arg(what);
            emit progress();
            putBack(q, qMin(60000, s_retryMs * m_failuresInARow));
        };
        if (status == 0) {
            failedAgain(reply->errorString());
            return;
        }
        if (status == 429) {
            if (raw.contains("PerDay")) {
                const QDateTime at = nextPacificMidnight(QDateTime::currentDateTimeUtc()).addSecs(120);
                const QString when = QLocale().toString(at.toLocalTime(), QLocale::ShortFormat);
                // How many questions a day Google allows (its QuotaFailure's quotaValue; about 20 on the free plan,
                // 2026-12-12).
                int perDay = 0;
                for (const QJsonValue& d : o.value(QLatin1String("error")).toObject().value(QLatin1String("details")).toArray())
                    for (const QJsonValue& v : d.toObject().value(QLatin1String("violations")).toArray())
                        if (v.toObject().value(QLatin1String("quotaId")).toString().contains(QLatin1String("PerDay")))
                            perDay = qMax(perDay, v.toObject().value(QLatin1String("quotaValue")).toString().toInt());
                writeLog(QStringLiteral("  daily limit reached%1").arg(perDay ? QStringLiteral(": %1 questions a day").arg(perDay) : QString()));
                m_lastProblem = QStringLiteral("HTTP 429: ") + reason;
                const QString usedUp = perDay ? tr("Google's free plan allows %1 Gemini Flash questions a day, and today's are used up.").arg(perDay)
                                              : tr("Google's free allowance for Gemini Flash is used up for today.");
                m_limitAt = at;
                m_limitPerDay = perDay;
                if (!m_running) {
                    // Already ended or waiting (a question still on its way when the limit came is refused too): new
                    // words wait with the others.
                    if (m_auto)
                        for (const Word& w : q.words) m_pending.insert(w.id);
                    return;
                }
                if (m_trial) {
                    // A trial just stops: it never goes on as a run by itself (a run copies the library first and keeps
                    // an undo list; a trial set up neither: the bug found on 2026-12-12). A question still on its way
                    // still shows its answer.
                    m_queue.clear();
                    m_limitMessage = tr("%1 The trial stopped after %2 of %3 words. Try again after %4.")
                                         .arg(usedUp)
                                         .arg(m_doneWords)
                                         .arg(m_totalWords)
                                         .arg(when);
                    end(false, tr("Daily limit reached: %1").arg(m_limitMessage));
                    return;
                }
                if (m_auto) {
                    // New words defined by themselves: they wait for midnight Pacific time with the ones saved meanwhile.
                    for (const Question& waiting : std::as_const(m_queue))
                        for (const Word& w : waiting.words) m_pending.insert(w.id);
                    for (const Word& w : q.words) m_pending.insert(w.id);
                    m_queue.clear();
                    m_resumesAt = at;
                    m_running = false;
                    m_limitMessage = tr("%1 New words are defined in context after %2, while Biblioglot is open.").arg(usedUp, when);
                    m_status = tr("Daily limit reached: %1").arg(m_limitMessage);
                    writeLog(QStringLiteral("new words wait for the daily allowance until ") + at.toString(Qt::ISODate));
                    m_resume->start(int(qMin<qint64>(QDateTime::currentDateTimeUtc().msecsTo(at), 24LL * 3600 * 1000)));
                    emit progress();
                    emit finished(false, m_status);
                    return;
                }
                // A run started by hand stops (the owner's choice, 2026-12-18: "If I have gone over the limit, you
                // should make it explicit and say that, and automatically stop it for me"; it no longer goes on by
                // itself at midnight Pacific time). A question still on its way keeps its answer (each one counts).
                m_queue.clear();
                m_limitMessage = tr("%1 The run stopped; what was done is kept. Start again after %2.").arg(usedUp, when);
                end(false, tr("Daily limit reached: %1").arg(m_limitMessage));
                return;
            }
            // The per-minute limit: a pause, then on.
            m_status = tr("Asking too fast for Google's free allowance: waiting a minute…");
            emit progress();
            putBack(q, qMax(s_retryMs, 60000 / qMax(1, 12000 / qMax(1, s_retryMs))));
            return;
        }
        if (status == 500 || status == 502 || status == 503 || status == 504) {
            failedAgain(QStringLiteral("HTTP %1").arg(status));   // Google's reason added ("The model is overloaded")
            return;
        }
        if (status == 401 || status == 403 || raw.contains("API_KEY_INVALID")) {
            m_queue.clear();
            ++m_runId;
            m_onTheWay = 0;
            end(false, tr("Google didn't accept the Gemini key: %1").arg(message));
            return;
        }
        if (status == 400 && !q.simple) {
            Question again = q;
            again.simple = true;   // without the answer's shape and the thinking level
            putBack(again, 0);
            return;
        }
        QJsonObject answer;
        QString finish;   // why Google stopped writing ("STOP"; "MAX_TOKENS": cut short)
        if (status == 200) {
            int chars = 0;
            answer = parseAnswer(o, &finish, &chars);
            writeLog(QStringLiteral("  %1 of %2 words answered (finish reason %3, %4 characters)")
                         .arg(answer.value(QLatin1String("words")).toArray().size())
                         .arg(q.words.size())
                         .arg(finish.isEmpty() ? QStringLiteral("none") : finish)
                         .arg(chars));
        }
        if (answer.value(QLatin1String("words")).toArray().isEmpty() && finish == QLatin1String("MAX_TOKENS") && q.words.size() > 1) {
            // Cut short for its length: asked again as two smaller questions (the same one again would be cut short
            // again, and each question counts against Google's daily allowance).
            Question first, second;
            first.simple = second.simple = q.simple;
            int total = 0, half = 0;
            for (const Word& w : q.words) total += int(w.sentences.size());
            for (const Word& w : q.words) {
                if (first.words.isEmpty() || half + int(w.sentences.size()) <= total / 2) {
                    first.words << w;
                    half += int(w.sentences.size());
                } else {
                    second.words << w;
                }
            }
            if (second.words.isEmpty()) second.words << first.words.takeLast();
            writeLog(QStringLiteral("question %1 cut short for its length: asked again as two (%2 and %3 words)")
                         .arg(q.serial)
                         .arg(first.words.size())
                         .arg(second.words.size()));
            if (m_running) {
                m_queue.prepend(second);
                m_queue.prepend(first);
                askNext();
            }
            return;
        }
        if (answer.value(QLatin1String("words")).toArray().isEmpty()) {
            // An unreadable answer (or an error that won't pass): once more, then its words are left for another run.
            const QString what = status == 200 ? (finish.isEmpty() || finish == QLatin1String("STOP")
                                                      ? QStringLiteral("unreadable answer")
                                                      : QStringLiteral("unreadable answer, %1").arg(finish))
                                               : QStringLiteral("HTTP %1").arg(status);
            if (q.tries < 3) {
                failedAgain(what);
                return;
            }
            m_lastProblem = reason.isEmpty() ? what : what + QStringLiteral(": ") + reason;
            writeLog(QStringLiteral("gave up on question %1 (%2 words): %3").arg(q.serial).arg(q.words.size()).arg(m_lastProblem));
            m_failedWords += int(q.words.size());
            m_doneWords += int(q.words.size());
            emit progress();
            askNext();
            return;
        }
        m_failuresInARow = 0;
        answered(q, answer);
        askNext();
    });
}

QJsonObject ContextMeanings::parseAnswer(const QJsonObject& o, QString* finish, int* chars)
{
    // The answer's JSON (its text without the model's thoughts, from the first "{" to the last "}"), and why Google
    // stopped writing.
    QString text;
    const QJsonObject candidate = o.value(QLatin1String("candidates")).toArray().first().toObject();
    if (finish) *finish = candidate.value(QLatin1String("finishReason")).toString();
    for (const QJsonValue& p : candidate.value(QLatin1String("content")).toObject().value(QLatin1String("parts")).toArray())
        if (!p.toObject().value(QLatin1String("thought")).toBool()) text += p.toObject().value(QLatin1String("text")).toString();
    if (chars) *chars = int(text.size());
    const int a = text.indexOf(QLatin1Char('{')), b = text.lastIndexOf(QLatin1Char('}'));
    return a >= 0 && b > a ? QJsonDocument::fromJson(text.mid(a, b - a + 1).toUtf8()).object() : QJsonObject();
}

void ContextMeanings::answered(const Question& q, const QJsonObject& answer)
{
    QHash<int, QJsonObject> byId;
    for (const QJsonValue& v : answer.value(QLatin1String("words")).toArray()) byId.insert(v.toObject().value(QLatin1String("id")).toInt(), v.toObject());
    const QString checked = stamp();
    for (const Word& w : q.words) {
        ++m_doneWords;
        if (!byId.contains(w.id)) {
            ++m_failedWords;   // left out of the answer: another run asks it
            continue;
        }
        const Applied a = applied(w, byId.value(w.id));
        if (a.places.isEmpty() && !a.ownAsked) {
            ++m_failedWords;
            continue;
        }
        m_doneSentences += int(a.change.inSentences.size());
        m_changes << a.change;
        if (m_trial) continue;
        ContextUpdate u;
        u.translation = a.change.shownAfter;
        u.alternatives = a.change.othersAfter;
        if (a.ownAsked) {
            u.partOfSpeech = a.partOfSpeech;
            u.sentenceTranslation = a.sentenceTranslation;
            u.checked = checked;
        }
        for (const Applied::PlaceMeaning& p : a.places) {
            ContextUpdate::Place place;
            place.book = p.at.book;
            place.spine = p.at.spine;
            place.start = p.at.start;
            place.sentence = p.at.read ? p.sentence : QString();
            place.meaning = p.meaning;
            place.partOfSpeech = p.partOfSpeech;
            place.sentenceTranslation = p.translation;
            place.checked = checked;
            u.places << place;
        }
        if (!m_words->applyContext(w.id, u, undoFileNow())) ++m_failedWords;
    }
    // An answer that came after the run stopped for the day keeps its words, and the message about the day stays.
    if (m_running)
        m_status = m_trial ? tr("Trying: %1 of %2 words…").arg(m_doneWords).arg(m_totalWords)
                 : m_auto  ? tr("Defining new words in context: %1 of %2…").arg(m_doneWords).arg(m_totalWords)
                           : tr("Defining in context: %1 of %2 words…").arg(m_doneWords).arg(m_totalWords);
    emit progress();
}

}  // namespace core
