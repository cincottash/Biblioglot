#include "WordLog.h"
#include "core/practice/Answer.h"
#include <random>
#include <QRandomGenerator>

#include "Annotations.h"
#include "Highlighting.h"
#include "Importer.h"
#include "Library.h"
#include "core/format/Book.h"
#include "core/format/FormatPlugin.h"
#include "core/layout/Flow.h"
#include "core/layout/Sentence.h"
#include "core/translate/Translation.h"

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTextStream>
#include <QTimer>
#include <QVariant>

#include <algorithm>
#include <map>
#include <memory>

namespace core {

namespace {

QString iso(const QDateTime& t) { return t.isValid() ? t.toUTC().toString(Qt::ISODateWithMs) : QString(); }
QDateTime fromIso(const QString& s)
{
    if (s.isEmpty()) return {};
    QDateTime t = QDateTime::fromString(s, Qt::ISODateWithMs);
    if (!t.isValid()) t = QDateTime::fromString(s, Qt::ISODate);
    return t.toUTC();
}

// SQLite gets an empty string, never NULL, for an empty QString (the text columns are NOT NULL).
QVariant bindable(const QString& s) { return s.isNull() ? QVariant(QStringLiteral("")) : QVariant(s); }
QVariant bindable(const QVariant& v) { return v; }
QVariant bindable(int v) { return v; }
QVariant bindable(double v) { return v; }

int wordCount(const QString& s) { return int(s.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts).size()); }

bool isPassage(const QString& text) { return wordCount(text) > 6 || text.simplified().size() > 60; }

WordLog::Lemmatizer& lemmatizer()
{
    static WordLog::Lemmatizer f;
    return f;
}

QString keyFor(const QString& text, const QString& lemma, bool passage)
{
    if (passage) return QStringLiteral("p:") + text.simplified().toLower().left(400);
    return (lemma.isEmpty() ? text : lemma).simplified().toLower();
}

const char* kWordColumns =
    "SELECT w.id, w.language, w.text, w.lemma, w.passage, w.translation, w.alternatives, w.part_of_speech, w.definition, "
    "w.sentence, w.sentence_translation, w.note, w.user_note, w.edited, w.starred, COALESCE(w.book_id, 0), w.book_title, "
    "w.spine, w.sel_start, w.sel_end, w.cfi, w.page_label, w.chapter, w.lookups, w.added, w.last_seen, w.meaning_language, "
    "w.places, COALESCE(w.context_checked, '') FROM words w ";

WordEntry readWord(const QSqlQuery& q)
{
    WordEntry e;
    e.id = q.value(0).toInt();
    e.language = q.value(1).toString();
    e.text = q.value(2).toString();
    e.lemma = q.value(3).toString();
    e.passage = q.value(4).toInt() != 0;
    e.translation = q.value(5).toString();
    for (const QJsonValue& v : QJsonDocument::fromJson(q.value(6).toString().toUtf8()).array()) e.alternatives << v.toString();
    e.partOfSpeech = q.value(7).toString();
    e.definition = q.value(8).toString();
    e.sentence = q.value(9).toString();
    e.sentenceTranslation = q.value(10).toString();
    e.note = q.value(11).toString();
    e.userNote = q.value(12).toString();
    e.edited = q.value(13).toInt() != 0;
    e.starred = q.value(14).toInt() != 0;
    e.bookId = q.value(15).toInt();
    e.bookTitle = q.value(16).toString();
    e.spine = q.value(17).toInt();
    e.start = q.value(18).toInt();
    e.end = q.value(19).toInt();
    e.cfi = q.value(20).toString();
    e.pageLabel = q.value(21).toString();
    e.chapter = q.value(22).toString();
    e.lookups = q.value(23).toInt();
    e.added = fromIso(q.value(24).toString());
    e.lastSeen = fromIso(q.value(25).toString());
    e.meaningLanguage = q.value(26).toString();
    // Its places: counted only (the list itself is read when it is asked for, WordLog::places), without the place and
    // the book the row shows.
    const QString places = q.value(27).toString();
    if (places.size() > 2) {
        QSet<QString> otherBooks;
        bool shownFound = false;
        const QJsonArray list = QJsonDocument::fromJson(places.toUtf8()).array();
        for (const QJsonValue& v : list) {
            const QJsonObject p = v.toObject();
            const QString title = p.value(QLatin1String("title")).toString();
            if (title != e.bookTitle) otherBooks.insert(p.value(QLatin1String("book")).toString());
            else if (p.value(QLatin1String("spine")).toInt(-1) == e.spine && p.value(QLatin1String("start")).toInt() == e.start) shownFound = true;
        }
        e.placeCount = int(list.size());
        e.otherPlaces = e.placeCount - (shownFound ? 1 : 0);
        e.otherBooks = int(otherBooks.size());
    }
    e.contextChecked = q.value(28).toString();
    return e;
}

// A place's fields from Redefine in Context (and its sentence), kept when the place is written again.
const char* const kPlaceContextFields[] = {"sentence", "meaning", "pos", "en", "ctx"};

const char* kCardColumns =
    "SELECT id, word_id, direction, state, step, due, stability, difficulty, reps, lapses, last_review, suspended FROM cards ";

PracticeCard readCard(const QSqlQuery& q)
{
    PracticeCard c;
    c.id = q.value(0).toInt();
    c.wordId = q.value(1).toInt();
    c.direction = q.value(2).toString();
    c.memory.state = practice::CardState(q.value(3).toInt());
    c.memory.step = q.value(4).toInt();
    c.memory.due = fromIso(q.value(5).toString());
    c.memory.stability = q.value(6).toDouble();
    c.memory.difficulty = q.value(7).toDouble();
    c.memory.reps = q.value(8).toInt();
    c.memory.lapses = q.value(9).toInt();
    c.memory.lastReview = fromIso(q.value(10).toString());
    c.suspended = q.value(11).toInt() != 0;
    return c;
}

// Whether a word can be practised in a direction (a definition card needs a definition, and so on).
bool fits(const WordEntry& w, const QString& direction)
{
    // A highlighted word with no meaning yet: shown in the book's language, the meaning found on the card.
    if (w.translation.isEmpty()) return !w.passage && direction == QLatin1String("recognize");
    if (w.passage) return direction == QLatin1String("recognize");
    if (direction == QLatin1String("definition")) return !w.definition.isEmpty();
    if (direction == QLatin1String("cloze")) return !w.sentence.isEmpty() && w.sentence.contains(w.text, Qt::CaseInsensitive) && w.sentence.simplified().size() > w.text.size() + 3;
    return true;
}

QDateTime startOfLocalDay(const QDateTime& nowUtc) { return QDateTime(nowUtc.toLocalTime().date(), QTime(0, 0)).toUTC(); }

}  // namespace

WordLog::WordLog(Library* library) : m_connection(library ? library->connectionName() : QString()) {}

bool WordLog::isOpen() const { return !m_connection.isEmpty() && QSqlDatabase::database(m_connection, false).isOpen(); }

int WordLog::record(const TranslationResult& r, const WordPlace& place, const QDateTime& now)
{
    if (r.translation.trimmed().isEmpty()) return 0;
    return save(r, place, now, true);
}

int WordLog::mark(const TranslationResult& meaning, const WordPlace& place, const QDateTime& now, bool lookedUp)
{
    return save(meaning, place, now, false, lookedUp);
}

int WordLog::countLookup(const TranslationResult& r, const QString& language, const QDateTime& now, const WordPlace& place)
{
    if (!isOpen() || r.text.trimmed().isEmpty() || isPassage(r.text)) return 0;
    const QString lang = language.isEmpty() ? QStringLiteral("und") : language;
    const QString text = r.text.simplified();
    const QString match = matchKey(text, r.lemma, lang);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT w.id FROM words w WHERE w.language=? AND w.passage=0 AND (w.word_key=? OR w.text=? COLLATE NOCASE "
                             "OR w.id IN (SELECT word_id FROM word_norms WHERE language=? AND norm=?)) ORDER BY w.id LIMIT 1"));
    q.addBindValue(bindable(lang));
    q.addBindValue(bindable(keyFor(text, QString(), false)));
    q.addBindValue(bindable(text));
    q.addBindValue(bindable(lang));
    q.addBindValue(bindable(match.isEmpty() ? QStringLiteral("\x01") : match));
    if (!q.exec() || !q.next()) return 0;
    const int id = q.value(0).toInt();
    QSqlQuery u(QSqlDatabase::database(m_connection));
    u.prepare(QStringLiteral("UPDATE words SET lookups=lookups+1, last_seen=? WHERE id=?"));
    u.addBindValue(bindable(iso(now)));
    u.addBindValue(bindable(id));
    if (!u.exec()) return 0;
    if (place.bookId > 0 && place.spine >= 0) {
        // Its latest place too, so Go to Word goes where it was looked up last, as the first of its Places (the
        // sentence's English stays when the sentence is the same and the answer has none).
        u.prepare(QStringLiteral("UPDATE words SET sentence_translation=CASE WHEN ?='' AND sentence=? THEN sentence_translation ELSE ? END, "
                                 "sentence=?, book_id=?, book_title=?, spine=?, sel_start=?, sel_end=?, cfi=?, page_label=?, chapter=? WHERE id=?"));
        u.addBindValue(bindable(r.inSentence));
        u.addBindValue(bindable(place.sentence.simplified()));
        u.addBindValue(bindable(r.inSentence));
        u.addBindValue(bindable(place.sentence.simplified()));
        u.addBindValue(bindable(place.bookId));
        u.addBindValue(bindable(place.bookTitle));
        u.addBindValue(bindable(place.spine));
        u.addBindValue(bindable(place.start));
        u.addBindValue(bindable(place.end));
        u.addBindValue(bindable(place.cfi));
        u.addBindValue(bindable(place.pageLabel));
        u.addBindValue(bindable(place.chapter));
        u.addBindValue(bindable(id));
        u.exec();
    }
    addPlace(id, place, now);
    return id;
}

namespace {

// A word's dictionary form, without its leading article and the punctuation around it ("los tobillos" -> "tobillo"):
// the offline dictionary's form of the word as read (a verb form's infinitive: "aflojaron", "astillada" -> aflojar,
// astillar; the reading the answer gave when the word can be read so), else the answer's own form (in the
// dictionary's form, when the dictionary has that as a form of another word), else the word itself.
// `useDictionary` false: without asking the dictionary (what the dictionary changed is told by the difference).
QString dictionaryForm(const QString& text, const QString& lemma, const QString& language, bool useDictionary = true)
{
    // Stops, commas, quotes, dashes, ¿ and ¡ at either end; brackets stay ("(se) ir", an answer's "L(artes)").
    static const QRegularExpression around(QStringLiteral("^[\\p{Po}\\p{Pd}\\p{Pi}\\p{Pf}\\s]+|[\\p{Po}\\p{Pd}\\p{Pi}\\p{Pf}\\s]+$"));
    auto clean = [&](const QString& s) {
        QString b = practice::withoutArticle(s.simplified(), language);
        b.remove(around);
        return b;
    };
    const QString read = clean(text), given = clean(lemma);
    if (!lemmatizer() || !useDictionary) return given.isEmpty() ? read : given;
    QString l = clean(lemmatizer()(read, language, given));
    if (!l.isEmpty()) return l;
    if (given.isEmpty()) return read;
    l = clean(lemmatizer()(given, language, QString()));
    return l.isEmpty() ? given : l;
}

int keysVersion(const QSqlDatabase& db)
{
    QSqlQuery q(db);
    return q.exec(QStringLiteral("SELECT value FROM local_state WHERE key='word_keys_version'")) && q.next() ? q.value(0).toInt() : 1;
}

}  // namespace

void WordLog::setLemmatizer(Lemmatizer l) { lemmatizer() = std::move(l); }

QString WordLog::matchKey(const QString& text, const QString& lemma, const QString& language)
{
    if (text.simplified().isEmpty() || isPassage(text)) return {};
    return dictionaryForm(text, lemma, language).toLower();
}

WordLog::Search::Search(const QString& typed)
    : m_typed(typed.simplified()), m_needle(practice::foldAccents(typed.trimmed().toLower()))
{
}

bool WordLog::Search::matches(const WordEntry& w) const
{
    if (m_needle.isEmpty()) return true;
    const QString hay = practice::foldAccents((w.text + QLatin1Char(' ') + w.lemma + QLatin1Char(' ') + w.translation + QLatin1Char(' ') +
                                               w.alternatives.join(QLatin1Char(' '))).toLower());
    if (hay.contains(m_needle)) return true;
    if (w.passage) return false;
    // Read another way: "los tobillos" for "tobillo", "Tobillos" for "los tobillos".
    auto it = m_keys.find(w.language);
    if (it == m_keys.end()) it = m_keys.insert(w.language, practice::foldAccents(matchKey(m_typed, QString(), w.language)));
    if (it->isEmpty()) return false;
    // The word's own form without asking the dictionary (a word read another way has its dictionary form as its lemma).
    return *it == practice::foldAccents(practice::withoutArticle(w.lemma.isEmpty() ? w.text : w.lemma, w.language).toLower());
}

void WordLog::setMatchKey(int wordId, const QString& language, const QString& key)
{
    if (wordId <= 0 || key.isEmpty()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO word_norms (word_id, language, norm) VALUES (?,?,?)"));
    q.addBindValue(wordId);
    q.addBindValue(language);
    q.addBindValue(key);
    q.exec();
}

int WordLog::mergeSameWords()
{
    if (!isOpen()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    // The keys not made yet: words saved before this version, or that came from another device. All of them when they
    // were made by an older rule (before verb forms were keyed by their infinitive).
    const bool redo = lemmatizer() && keysVersion(db) < kKeysVersion;
    struct Missing {
        int id;
        QString language, text, lemma;
    };
    QList<Missing> missing;
    if (q.exec(redo ? QStringLiteral("SELECT w.id, w.language, w.text, w.lemma FROM words w WHERE w.passage=0")
                    : QStringLiteral("SELECT w.id, w.language, w.text, w.lemma FROM words w LEFT JOIN word_norms n ON n.word_id=w.id "
                                     "WHERE n.word_id IS NULL AND w.passage=0")))
        while (q.next()) missing.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()});
    // In one transaction: one write each, thousands of them, took over three minutes (a real library of 2,794 words,
    // 2026-12-07); together, a moment.
    db.transaction();
    bool dictionaryAnswered = false;
    for (const Missing& m : missing) {
        setMatchKey(m.id, m.language, matchKey(m.text, m.lemma, m.language));
        // Its dictionary form, when it was read otherwise ("los tobillos": "tobillo"; "astillada", filed under the
        // participle "astillado" before: "astillar"): shown as the word, and a typed "tobillo" is right in practice.
        const QString form = dictionaryForm(m.text, m.lemma, m.language);
        if (form.compare(dictionaryForm(m.text, m.lemma, m.language, false), Qt::CaseInsensitive) != 0) dictionaryAnswered = true;
        if (!form.isEmpty() && form.compare(m.text.simplified(), Qt::CaseInsensitive) != 0 &&
            form.compare(m.lemma.simplified(), Qt::CaseInsensitive) != 0) {
            QSqlQuery l(db);
            l.prepare(QStringLiteral("UPDATE words SET lemma=? WHERE id=?"));
            l.addBindValue(form);
            l.addBindValue(m.id);
            l.exec();
        }
    }
    // Made again by this rule: not again. Unless no dictionary answered for any word (none installed yet): then at the
    // next start or sync, when one may be.
    if (redo && dictionaryAnswered) {
        QSqlQuery v(db);
        v.prepare(QStringLiteral("INSERT OR REPLACE INTO local_state (key, value) VALUES ('word_keys_version', ?)"));
        v.addBindValue(QString::number(kKeysVersion));
        v.exec();
    }

    // Several words with one key: one word.
    QList<QPair<QString, QString>> groups;
    if (q.exec(QStringLiteral("SELECT language, norm FROM word_norms WHERE norm<>'' GROUP BY language, norm HAVING COUNT(*)>1")))
        while (q.next()) groups.append({q.value(0).toString(), q.value(1).toString()});
    int merged = 0;
    for (const auto& [language, norm] : groups) {
        QList<int> ids;
        // The one kept is the same on every device, whatever each one has looked up most: each device merges on its own
        // and sends the others' deletions, so two devices keeping different ones would delete both. The one filed
        // under the dictionary form itself, else the first key in order.
        q.prepare(QStringLiteral("SELECT w.id FROM word_norms n JOIN words w ON w.id=n.word_id WHERE n.language=? AND n.norm=? AND w.passage=0 "
                                 "ORDER BY (lower(w.word_key)=n.norm) DESC, w.word_key ASC"));
        q.addBindValue(language);
        q.addBindValue(norm);
        if (q.exec())
            while (q.next()) ids << q.value(0).toInt();
        if (ids.size() < 2) continue;
        const int keep = ids.takeFirst();
        for (const int dup : std::as_const(ids)) {
            // What the other had: its lookups, its star, its meaning and note when the kept one has none, its dates.
            QSqlQuery u(db);
            u.prepare(QStringLiteral("UPDATE words SET lookups=lookups+(SELECT lookups FROM words WHERE id=?),"
                                     " starred=MAX(starred, (SELECT starred FROM words WHERE id=?)),"
                                     " translation=CASE WHEN translation='' THEN (SELECT translation FROM words WHERE id=?) ELSE translation END,"
                                     " alternatives=CASE WHEN translation='' THEN (SELECT alternatives FROM words WHERE id=?) ELSE alternatives END,"
                                     " user_note=CASE WHEN user_note='' THEN (SELECT user_note FROM words WHERE id=?) ELSE user_note END,"
                                     " added=MIN(added, (SELECT added FROM words WHERE id=?)),"
                                     " last_seen=MAX(last_seen, (SELECT last_seen FROM words WHERE id=?)) WHERE id=?"));
            for (int i = 0; i < 7; ++i) u.addBindValue(dup);
            u.addBindValue(keep);
            u.exec();
            // Its places too.
            u.prepare(QStringLiteral("SELECT (SELECT places FROM words WHERE id=?), (SELECT places FROM words WHERE id=?)"));
            u.addBindValue(keep);
            u.addBindValue(dup);
            if (u.exec() && u.next()) {
                const QString both = combinedPlaces(u.value(0).toString(), u.value(1).toString());
                u.prepare(QStringLiteral("UPDATE words SET places=? WHERE id=?"));
                u.addBindValue(both);
                u.addBindValue(keep);
                u.exec();
            }
            // Its cards: each direction's, the one practised more (with its history).
            QList<QPair<int, QPair<QString, int>>> cards;   // id, (direction, reps)
            u.prepare(QStringLiteral("SELECT id, direction, reps FROM cards WHERE word_id=?"));
            u.addBindValue(dup);
            if (u.exec())
                while (u.next()) cards.append({u.value(0).toInt(), {u.value(1).toString(), u.value(2).toInt()}});
            for (const auto& [cardId, dirReps] : cards) {
                QSqlQuery c(db);
                c.prepare(QStringLiteral("SELECT id, reps FROM cards WHERE word_id=? AND direction=?"));
                c.addBindValue(keep);
                c.addBindValue(dirReps.first);
                const bool has = c.exec() && c.next();
                const int keepCard = has ? c.value(0).toInt() : 0, keepReps = has ? c.value(1).toInt() : 0;
                if (has && keepReps >= dirReps.second) continue;   // the kept word's card stays; this one goes with its word
                if (has) {
                    c.prepare(QStringLiteral("DELETE FROM cards WHERE id=?"));
                    c.addBindValue(keepCard);
                    c.exec();
                }
                c.prepare(QStringLiteral("UPDATE cards SET word_id=? WHERE id=?"));
                c.addBindValue(keep);
                c.addBindValue(cardId);
                c.exec();
            }
            // Its decks: the kept word is in them now.
            u.prepare(QStringLiteral("UPDATE OR IGNORE deck_words SET word_id=? WHERE word_id=?"));
            u.addBindValue(keep);
            u.addBindValue(dup);
            u.exec();
            u.prepare(QStringLiteral("DELETE FROM words WHERE id=?"));
            u.addBindValue(dup);
            if (u.exec()) ++merged;
        }
    }
    db.commit();   // the keys and the merges together (one transaction, begun with the keys)
    return merged;
}

bool WordLog::copyLibraryOnce(const QString& path)
{
    if (!isOpen() || path.isEmpty()) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    // Once for each rule of the keys: a library copied before verb forms were merged (the first rule) is copied again.
    const QString flag = QStringLiteral("word_list_copy_before_changes_%1").arg(kKeysVersion);
    if (q.exec(QStringLiteral("SELECT 1 FROM local_state WHERE key='%1'").arg(flag)) && q.next()) return false;
    if (QFile::exists(path)) return false;   // never written over
    QSqlQuery v(db);
    v.prepare(QStringLiteral("VACUUM INTO ?"));
    v.addBindValue(path);
    if (!v.exec()) return false;
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO local_state (key, value) VALUES (?, ?)"));
    q.addBindValue(flag);
    q.addBindValue(path);
    q.exec();
    return true;
}

int WordLog::lookupsFromHighlights(const QString& undoFile, bool force)
{
    if (!isOpen()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    const QString flag = QStringLiteral("lookups_from_highlights");
    if (!force && q.exec(QStringLiteral("SELECT 1 FROM local_state WHERE key='%1'").arg(flag)) && q.next()) return -1;
    // The words' keys first (words saved before the keys existed get them here too).
    mergeSameWords();
    // How many times each word is highlighted: every highlight of a word or short phrase, in its book's language.
    QHash<QString, int> times;   // language + '|' + matching key
    if (q.exec(QStringLiteral("SELECT a.text, b.language FROM annotations a JOIN books b ON b.id=a.book_id WHERE a.kind=%1")
                   .arg(int(Annotation::Highlight))))
        while (q.next()) {
            const QString text = vocabularyText(q.value(0).toString());
            if (text.isEmpty()) continue;
            const QString language = q.value(1).toString().section(QLatin1Char('-'), 0, 0).toLower();
            const QString key = matchKey(text, QString(), language);
            if (!key.isEmpty()) ++times[language + QLatin1Char('|') + key];
        }
    struct Change {
        int id;
        QString key, text;
        int before, after;
    };
    QList<Change> changes;
    if (q.exec(QStringLiteral("SELECT w.id, w.word_key, w.text, w.lookups, w.language, n.norm FROM words w JOIN word_norms n ON n.word_id=w.id "
                              "WHERE w.passage=0")))
        while (q.next()) {
            const int count = times.value(q.value(4).toString() + QLatin1Char('|') + q.value(5).toString());
            if (count > q.value(3).toInt())
                changes.append({q.value(0).toInt(), q.value(1).toString(), q.value(2).toString(), q.value(3).toInt(), count});
        }
    // The undo file, written before anything changes.
    if (!changes.isEmpty() && !undoFile.isEmpty()) {
        QSaveFile out(undoFile);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) return 0;
        out.write("word_id\tword_key\ttext\tlookups_before\tlookups_after\n");
        for (const Change& c : changes)
            out.write(QStringLiteral("%1\t%2\t%3\t%4\t%5\n").arg(c.id).arg(c.key, c.text).arg(c.before).arg(c.after).toUtf8());
        if (!out.commit()) return 0;
    }
    db.transaction();
    for (const Change& c : changes) {
        QSqlQuery u(db);
        u.prepare(QStringLiteral("UPDATE words SET lookups=? WHERE id=?"));
        u.addBindValue(c.after);
        u.addBindValue(c.id);
        u.exec();
    }
    QSqlQuery f(db);
    f.prepare(QStringLiteral("INSERT OR REPLACE INTO local_state (key, value) VALUES (?, ?)"));
    f.addBindValue(flag);
    f.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    f.exec();
    db.commit();
    return int(changes.size());
}

int WordLog::save(const TranslationResult& r, const WordPlace& place, const QDateTime& now, bool lookup, bool lookedUp)
{
    if (!isOpen() || r.text.trimmed().isEmpty()) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const QString text = r.text.simplified();
    const bool passage = isPassage(text);
    const QString language = place.language.isEmpty() ? QStringLiteral("und") : place.language;
    // Its dictionary form: the answer's, else (a single word, or one with an article) the offline dictionary's, so
    // "los tobillos" is filed under "tobillo" (the owner's request, 2026-12-07).
    QString lemma = passage ? QString() : r.lemma.simplified();
    if (!passage) {
        const QString form = dictionaryForm(text, lemma, language);
        if (!form.isEmpty() && (!lemma.isEmpty() || form.compare(text, Qt::CaseInsensitive) != 0)) lemma = form;
    }
    const QString key = keyFor(text, lemma, passage);
    const QString match = passage ? QString() : matchKey(text, lemma, language);
    const QString alts = QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(r.alternatives)).toJson(QJsonDocument::Compact));

    // A highlighted word that was never looked up is filed under the word as read (or the offline dictionary's
    // dictionary form): the first lookup that brings another dictionary form takes that entry over instead of
    // starting a second one.
    if (lookup && !passage && !lemma.isEmpty() && key != keyFor(text, QString(), false)) {
        QSqlQuery p(QSqlDatabase::database(m_connection));
        p.prepare(QStringLiteral("UPDATE words SET word_key=?, lemma=? WHERE language=? AND word_key=? AND lookups=0 AND NOT EXISTS "
                                 "(SELECT 1 FROM words w2 WHERE w2.language=? AND w2.word_key=?)"));
        p.addBindValue(bindable(key));
        p.addBindValue(bindable(lemma));
        p.addBindValue(bindable(language));
        p.addBindValue(bindable(keyFor(text, QString(), false)));
        p.addBindValue(bindable(language));
        p.addBindValue(bindable(key));
        p.exec();
    }

    int found = 0;
    bool wasEdited = false, hasMeaning = false;
    // A meaning chosen by hand, or found in context (Redefine in Context: the word's own sentence or a place asked),
    // isn't replaced by a lookup's answer. `edited` itself stays for the meanings chosen by hand.
    const QString kept = QStringLiteral("(w.edited<>0 OR COALESCE(w.context_checked, '')<>'' OR COALESCE(w.places, '') LIKE '%\"ctx\":\"_%')");
    q.prepare(QStringLiteral("SELECT id, %1, translation FROM words w WHERE language=? AND word_key=?").arg(kept));
    q.addBindValue(bindable(language));
    q.addBindValue(bindable(key));
    bool hit = q.exec() && q.next();
    if (!hit && !lookup && !passage) {
        // Highlighted again: the entry of the same word as read, whatever dictionary form a lookup gave it.
        q.prepare(QStringLiteral("SELECT id, %1, translation FROM words w WHERE language=? AND text=? AND passage=0 ORDER BY last_seen DESC LIMIT 1")
                      .arg(kept));
        q.addBindValue(bindable(language));
        q.addBindValue(bindable(text));
        hit = q.exec() && q.next();
    }
    if (!hit && !match.isEmpty()) {
        // The same word read another way ("los tobillos", "tobillo", "Tobillos"): its entry.
        q.prepare(QStringLiteral("SELECT w.id, %1, w.translation FROM word_norms n JOIN words w ON w.id=n.word_id ").arg(kept) + QStringLiteral(
                                 "WHERE n.language=? AND n.norm=? AND w.passage=0 ORDER BY w.lookups DESC, w.id ASC LIMIT 1"));
        q.addBindValue(bindable(language));
        q.addBindValue(bindable(match));
        hit = q.exec() && q.next();
    }
    if (hit) {
        found = q.value(0).toInt();
        wasEdited = q.value(1).toInt() != 0;
        hasMeaning = !q.value(2).toString().isEmpty();
    }
    if (found) {
        const int id = found;
        // A hand-edited meaning stays; a highlight only fills a meaning that is missing.
        const bool edited = wasEdited || r.translation.trimmed().isEmpty() || (!lookup && hasMeaning);
        QSqlQuery u(QSqlDatabase::database(m_connection));
        // The sentence's English stays when the sentence is the same and this answer has none (a highlight).
        u.prepare(QStringLiteral("UPDATE words SET text=?, lookups=lookups+?, last_seen=?, sentence_translation=CASE WHEN ?='' AND sentence=? "
                                 "THEN sentence_translation ELSE ? END, sentence=?, book_id=?, book_title=?,"
                                 " spine=?, sel_start=?, sel_end=?, cfi=?, page_label=?, chapter=? WHERE id=?"));
        u.addBindValue(bindable(text));
        u.addBindValue(bindable(lookup ? 1 : 0));
        u.addBindValue(bindable(iso(now)));
        u.addBindValue(bindable(r.inSentence));
        u.addBindValue(bindable(place.sentence.simplified()));
        u.addBindValue(bindable(r.inSentence));
        u.addBindValue(bindable(place.sentence.simplified()));
        u.addBindValue(bindable(place.bookId > 0 ? QVariant(place.bookId) : QVariant(QMetaType(QMetaType::Int))));
        u.addBindValue(bindable(place.bookTitle));
        u.addBindValue(bindable(place.spine));
        u.addBindValue(bindable(place.start));
        u.addBindValue(bindable(place.end));
        u.addBindValue(bindable(place.cfi));
        u.addBindValue(bindable(place.pageLabel));
        u.addBindValue(bindable(place.chapter));
        u.addBindValue(bindable(id));
        u.exec();
        addPlace(id, place, now);
        if (!edited) {
            // The latest machine answer; a meaning changed by hand stays.
            QSqlQuery m(QSqlDatabase::database(m_connection));
            m.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, part_of_speech=?, definition=?, note=?, meaning_language=? WHERE id=?"));
            m.addBindValue(bindable(r.translation.trimmed()));
            m.addBindValue(bindable(alts));
            m.addBindValue(bindable(r.partOfSpeech));
            m.addBindValue(bindable(r.definition));
            m.addBindValue(bindable(r.note));
            m.addBindValue(bindable(languages::readerLanguage()));
            m.addBindValue(bindable(id));
            m.exec();
        }
        if (!match.isEmpty()) {
            // Shown under its dictionary form when it had none ("tobillo", read as "los tobillos").
            QSqlQuery l(QSqlDatabase::database(m_connection));
            l.prepare(QStringLiteral("UPDATE words SET lemma=? WHERE id=? AND lemma='' AND lower(text)<>lower(?)"));
            l.addBindValue(bindable(lemma));
            l.addBindValue(bindable(id));
            l.addBindValue(bindable(lemma));
            if (!lemma.isEmpty()) l.exec();
            setMatchKey(id, language, match);
        }
        return id;
    }
    q.prepare(QStringLiteral("INSERT INTO words (language, word_key, text, lemma, passage, translation, alternatives, part_of_speech, definition,"
                             " sentence, sentence_translation, note, book_id, book_title, spine, sel_start, sel_end, cfi, page_label, chapter,"
                             " lookups, added, last_seen, meaning_language) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(bindable(language));
    q.addBindValue(bindable(key));
    q.addBindValue(bindable(text));
    q.addBindValue(bindable(lemma));
    q.addBindValue(bindable(passage ? 1 : 0));
    q.addBindValue(bindable(r.translation.trimmed()));
    q.addBindValue(bindable(alts));
    q.addBindValue(bindable(r.partOfSpeech));
    q.addBindValue(bindable(r.definition));
    q.addBindValue(bindable(place.sentence.simplified()));
    q.addBindValue(bindable(r.inSentence));
    q.addBindValue(bindable(r.note));
    q.addBindValue(bindable(place.bookId > 0 ? QVariant(place.bookId) : QVariant(QMetaType(QMetaType::Int))));
    q.addBindValue(bindable(place.bookTitle));
    q.addBindValue(bindable(place.spine));
    q.addBindValue(bindable(place.start));
    q.addBindValue(bindable(place.end));
    q.addBindValue(bindable(place.cfi));
    q.addBindValue(bindable(place.pageLabel));
    q.addBindValue(bindable(place.chapter));
    q.addBindValue(bindable(lookup || lookedUp ? 1 : 0));   // highlighted from its lookup: that lookup counts
    q.addBindValue(bindable(iso(now)));
    q.addBindValue(bindable(iso(now)));
    q.addBindValue(bindable(languages::readerLanguage()));
    if (!q.exec()) {
        qWarning("word log: %s", qPrintable(q.lastError().text()));
        return 0;
    }
    const int id = q.lastInsertId().toInt();
    setMatchKey(id, language, match);
    addPlace(id, place, now);
    return id;
}

QList<WordLog::MissingHighlight> WordLog::missingHighlights()
{
    QList<MissingHighlight> out;
    if (!isOpen()) return out;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    mergeSameWords();   // every word's matching key first: a highlight is matched by them
    QSet<QString> known;   // language + '|' + a word's key, its text, or a form of it
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("SELECT language, word_key, lower(text) FROM words")))
        while (q.next()) {
            const QString l = q.value(0).toString() + QLatin1Char('|');
            known.insert(l + q.value(1).toString());
            known.insert(l + q.value(2).toString());
        }
    if (q.exec(QStringLiteral("SELECT language, norm FROM word_norms")))
        while (q.next()) known.insert(q.value(0).toString() + QLatin1Char('|') + q.value(1).toString());
    QHash<QString, QDateTime> removed;   // language + '|' + key -> when its word was removed from the Word List
    if (q.exec(QStringLiteral("SELECT key, deleted FROM sync_tombstones WHERE kind='word'")))
        while (q.next()) {
            const QString k = q.value(0).toString();
            removed.insert(k.section(QChar(31), 0, 0) + QLatin1Char('|') + k.section(QChar(31), 1), fromIso(q.value(1).toString()));
        }
    // Words an Undo of this command took away: not removed on purpose, so offered again.
    QSet<QString> undone;
    if (q.exec(QStringLiteral("SELECT value FROM local_state WHERE key='highlights_undone'")) && q.next())
        for (const QJsonValue& v : QJsonDocument::fromJson(q.value(0).toString().toUtf8()).array()) undone.insert(v.toString());
    for (const QString& k : undone) removed.remove(k);
    QHash<QString, int> index;   // language + '|' + matching key -> its entry in `out`
    if (!q.exec(QStringLiteral("SELECT a.text, b.language, a.book_id, b.title, a.spine, a.sel_start, a.sel_end, a.cfi, a.page_label, a.chapter, "
                               "a.created FROM annotations a JOIN books b ON b.id=a.book_id WHERE a.kind=%1 ORDER BY a.created, a.id")
                    .arg(int(Annotation::Highlight))))
        return out;
    while (q.next()) {
        const QString text = vocabularyText(q.value(0).toString());
        if (text.isEmpty()) continue;
        // The book's language as the reader gives it (ReaderView::languageCode), "und" when it has none (as save()).
        QString language = q.value(1).toString().section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
        if (language.isEmpty()) language = QStringLiteral("und");
        const QString l = language + QLatin1Char('|');
        // The same text as a word's: in the Word List, without asking the dictionary.
        if (known.contains(l + text.toLower())) continue;
        auto cached = m_highlightKeys.constFind(l + text);
        if (cached == m_highlightKeys.constEnd()) {
            const QString m = matchKey(text, QString(), language);
            // Its key as save() would file it: under the dictionary form, when the dictionary has another one.
            const QString form = dictionaryForm(text, QString(), language);
            cached = m_highlightKeys.insert(l + text, {m, keyFor(text, !form.isEmpty() && form.compare(text, Qt::CaseInsensitive) != 0 ? form : QString(), false)});
        }
        const QString match = cached->first, key = cached->second;
        if (known.contains(l + key) || (!match.isEmpty() && known.contains(l + match))) continue;
        const QDateTime made = fromIso(q.value(10).toString());
        // Removed from the Word List after this highlight: on purpose, not offered again.
        auto removedAfter = [&](const QString& k) {
            const auto gone = removed.constFind(l + k);
            return !k.isEmpty() && gone != removed.constEnd() && gone->isValid() && made.isValid() && *gone > made;
        };
        if (removedAfter(key) || removedAfter(match)) continue;
        {
            const QString group = l + (match.isEmpty() ? key : match);
            int at = index.value(group, -1);
            if (at < 0) {
                at = int(out.size());
                index.insert(group, at);
                out.append(MissingHighlight{text, language, {}, {}});
            }
            WordPlace p;
            p.bookId = q.value(2).toInt();
            p.bookTitle = q.value(3).toString();
            p.language = language;
            p.spine = q.value(4).toInt();
            p.start = q.value(5).toInt();
            p.end = q.value(6).toInt();
            p.cfi = q.value(7).toString();
            p.pageLabel = q.value(8).toString();
            p.chapter = q.value(9).toString();
            out[at].places << p;
            out[at].times << made;
        }
    }
    return out;
}

int WordLog::addMissingHighlights(const QList<MissingHighlight>& list,
                                  const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                                  const QString& undoFile)
{
    if (!isOpen() || list.isEmpty()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    // Only words made by this run go to the undo file (a highlight that turns out to be a word already there only adds
    // its place to it).
    const int lastBefore = q.exec(QStringLiteral("SELECT COALESCE(MAX(id), 0) FROM words")) && q.next() ? q.value(0).toInt() : 0;
    // Each place's sentence from its book (as a highlight saved in the reader has it), the books opened once each.
    QHash<int, QString> paths;
    if (q.exec(QStringLiteral("SELECT id, path FROM books WHERE path NOT LIKE 'sync:%'")))
        while (q.next()) paths.insert(q.value(0).toInt(), q.value(1).toString());
    std::map<int, std::shared_ptr<Book>> books;
    std::map<std::pair<int, int>, std::shared_ptr<layout::ChapterFlow>> flows;
    auto sentenceIn = [&](const WordPlace& p) -> QString {
        if (p.spine < 0 || !paths.contains(p.bookId)) return {};
        auto b = books.find(p.bookId);
        if (b == books.end()) {
            QString error;
            b = books.emplace(p.bookId, FormatRegistry::instance().open(paths.value(p.bookId), &error)).first;
        }
        if (!b->second || p.spine >= int(b->second->spine.size())) return {};
        auto f = flows.find({p.bookId, p.spine});
        if (f == flows.end())
            f = flows.emplace(std::make_pair(p.bookId, p.spine), layout::buildFlow(*b->second, p.spine, layout::FlowOptions())).first;
        return f->second ? layout::sentenceAt(*f->second, p.start, qMax(p.start + 1, p.end)) : QString();
    };
    QList<int> added;
    db.transaction();
    for (const MissingHighlight& m : list) {
        TranslationResult meaning = meaningOf ? meaningOf(m.text, m.language) : TranslationResult();
        meaning.text = m.text;
        // Oldest first: the word is dated by its first highlight and seen at its last (Newest First, Date Looked Up).
        for (int i = 0; i < m.places.size(); ++i) {
            WordPlace p = m.places[i];
            p.sentence = contextAround(sentenceIn(p), m.text);
            const QDateTime when = m.times.value(i).isValid() ? m.times.value(i) : QDateTime::currentDateTimeUtc();
            const int id = mark(meaning, p, when);
            if (id > lastBefore && !added.contains(id)) added << id;
        }
    }
    // The undo file before the change is kept: without it, nothing is added.
    if (!undoFile.isEmpty()) {
        QSaveFile out(undoFile);
        bool ok = out.open(QIODevice::WriteOnly | QIODevice::Text);
        for (int id : added)
            if (ok) ok = out.write(QByteArray::number(id) + '\n') > 0;
        if (!ok || !out.commit()) {
            db.rollback();
            return 0;
        }
    }
    db.commit();
    return int(added.size());
}

int WordLog::undoAddedHighlights(const QString& undoFile)
{
    if (!isOpen()) return 0;
    QFile in(undoFile);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Text)) return 0;
    QList<int> ids;
    while (!in.atEnd()) {
        bool ok = false;
        const int id = in.readLine().trimmed().toInt(&ok);
        if (ok && id > 0) ids << id;
    }
    in.close();
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // The keys taken away, so missingHighlights() offers them again (an Undo isn't a removal on purpose).
    QJsonArray undone;
    if (q.exec(QStringLiteral("SELECT value FROM local_state WHERE key='highlights_undone'")) && q.next())
        undone = QJsonDocument::fromJson(q.value(0).toString().toUtf8()).array();
    int gone = 0;
    for (int id : ids) {
        // Kept when it was practised, looked up, starred or changed since: no longer only what the run added.
        q.prepare(QStringLiteral("SELECT w.language, w.word_key FROM words w WHERE w.id=? AND w.lookups=0 AND w.edited=0 AND w.starred=0 "
                                 "AND w.user_note='' AND NOT EXISTS (SELECT 1 FROM reviews r JOIN cards c ON c.id=r.card_id WHERE c.word_id=w.id)"));
        q.addBindValue(id);
        if (!q.exec() || !q.next()) continue;
        const QString key = q.value(0).toString() + QLatin1Char('|') + q.value(1).toString();
        if (!undone.contains(key)) undone.append(key);
        remove(id);
        ++gone;
    }
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO local_state (key, value) VALUES ('highlights_undone', ?)"));
    q.addBindValue(QString::fromUtf8(QJsonDocument(undone).toJson(QJsonDocument::Compact)));
    q.exec();
    QFile::remove(undoFile + QStringLiteral(".undone"));
    QFile::rename(undoFile, undoFile + QStringLiteral(".undone"));
    return gone;
}

bool WordLog::copyLibrary(const QString& path) const
{
    if (!isOpen() || path.isEmpty() || QFile::exists(path)) return false;
    QSqlQuery v(QSqlDatabase::database(m_connection));
    v.prepare(QStringLiteral("VACUUM INTO ?"));
    v.addBindValue(path);
    return v.exec();
}

int WordLog::fillMissingMeanings(const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                                 int* after, int maxMs)
{
    if (!isOpen() || !meaningOf) return 0;
    QElapsedTimer clock;
    clock.start();
    QList<QPair<int, QPair<QString, QString>>> empty;   // id, (text, language)
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT id, text, language FROM words WHERE passage=0 AND translation='' AND edited=0 AND id>%1 ORDER BY id").arg(after ? *after : 0)))
        while (q.next()) empty.append({q.value(0).toInt(), {q.value(1).toString(), q.value(2).toString()}});
    int filled = 0;
    for (const auto& [id, word] : empty) {
        const TranslationResult r = meaningOf(word.first, word.second);
        if (!r.translation.trimmed().isEmpty() && fillMeaning(id, r, false)) ++filled;
        if (after) {
            *after = id;
            if (clock.elapsed() >= maxMs) return filled;
        }
    }
    if (after) *after = -1;   // all of them
    return filled;
}

void WordLog::fillMissingMeaningsSlowly(QObject* context, const std::function<TranslationResult(const QString& text, const QString& language)>& meaningOf,
                                        const std::function<void(int)>& done, int after, int filled)
{
    filled += fillMissingMeanings(meaningOf, &after, 4);
    if (after < 0) done(filled);
    else QTimer::singleShot(30, context, [=, this] { fillMissingMeaningsSlowly(context, meaningOf, done, after, filled); });
}

bool WordLog::fillMeaning(int wordId, const TranslationResult& r, bool countsAsLookup)
{
    if (!isOpen() || wordId <= 0 || r.translation.trimmed().isEmpty()) return false;
    const WordEntry w = word(wordId);
    if (w.id == 0 || w.edited || !w.contextChecked.isEmpty()) return false;   // chosen by hand, or found in context
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, part_of_speech=?, definition=?, note=?, lookups=lookups+%1, "
                             "sentence_translation=CASE WHEN ?='' THEN sentence_translation ELSE ? END, meaning_language=? WHERE id=?")
                  .arg(countsAsLookup ? 1 : 0));
    q.addBindValue(bindable(r.translation.trimmed()));
    q.addBindValue(bindable(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(r.alternatives)).toJson(QJsonDocument::Compact))));
    q.addBindValue(bindable(r.partOfSpeech));
    q.addBindValue(bindable(r.definition));
    q.addBindValue(bindable(r.note));
    q.addBindValue(bindable(r.inSentence));
    q.addBindValue(bindable(r.inSentence));
    q.addBindValue(bindable(languages::readerLanguage()));
    q.addBindValue(bindable(wordId));
    if (!q.exec()) return false;
    // The dictionary form, when the entry had none and no other entry is filed under it.
    const QString lemma = r.lemma.simplified();
    if (!w.passage && w.lemma.isEmpty() && !lemma.isEmpty() && lemma.compare(w.text, Qt::CaseInsensitive) != 0) {
        QSqlQuery l(QSqlDatabase::database(m_connection));
        l.prepare(QStringLiteral("UPDATE words SET lemma=?, word_key=? WHERE id=? AND NOT EXISTS (SELECT 1 FROM words w2 WHERE w2.language=? AND w2.word_key=?)"));
        l.addBindValue(bindable(lemma));
        l.addBindValue(bindable(keyFor(w.text, lemma, false)));
        l.addBindValue(bindable(wordId));
        l.addBindValue(bindable(w.language));
        l.addBindValue(bindable(keyFor(w.text, lemma, false)));
        l.exec();
        setMatchKey(wordId, w.language, matchKey(w.text, lemma, w.language));
    }
    return true;
}

bool WordLog::chooseMeaning(int wordId, const QString& meaning)
{
    if (!isOpen() || wordId <= 0) return false;
    const WordEntry w = word(wordId);
    const QString chosen = meaning.trimmed();
    if (w.id == 0 || chosen.isEmpty() || chosen == w.translation || !w.alternatives.contains(chosen)) return false;
    QStringList others;
    if (!w.translation.trimmed().isEmpty()) others << w.translation;
    for (const QString& a : w.alternatives)
        if (a != chosen && !others.contains(a)) others << a;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, edited=1 WHERE id=?"));
    q.addBindValue(bindable(chosen));
    q.addBindValue(bindable(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(others)).toJson(QJsonDocument::Compact))));
    q.addBindValue(bindable(wordId));
    return q.exec() && q.numRowsAffected() > 0;
}

bool WordLog::setMeaning(int wordId, const QString& meaning, const QStringList& more)
{
    if (!isOpen() || wordId <= 0) return false;
    const WordEntry w = word(wordId);
    const QString chosen = meaning.simplified();
    if (w.id == 0 || chosen.isEmpty()) return false;
    QStringList others;
    auto keep = [&](const QString& m) {
        const QString s = m.simplified();
        if (!s.isEmpty() && s != chosen && !others.contains(s) && others.size() < kMaxMeanings) others << s;
    };
    keep(w.translation);
    for (const QString& a : w.alternatives) keep(a);
    for (const QString& a : more) keep(a);
    if (chosen == w.translation && others == w.alternatives && w.edited) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, edited=1, meaning_language=? WHERE id=?"));
    q.addBindValue(bindable(chosen));
    q.addBindValue(bindable(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(others)).toJson(QJsonDocument::Compact))));
    q.addBindValue(bindable(languages::readerLanguage()));
    q.addBindValue(bindable(wordId));
    return q.exec() && q.numRowsAffected() > 0;
}

QList<int> WordLog::wordsWithoutMeaning() const
{
    QList<int> out;
    if (!isOpen()) return out;
    QList<const WordEntry*> found;
    for (const WordEntry& w : allWords())
        if (!w.passage && !w.edited && w.translation.trimmed().isEmpty()) found << &w;
    std::sort(found.begin(), found.end(), [](const WordEntry* a, const WordEntry* b) { return a->added != b->added ? a->added > b->added : a->id > b->id; });
    for (const WordEntry* w : std::as_const(found)) out << w->id;
    return out;
}

const QList<WordEntry>& WordLog::allWords() const
{
    QSqlQuery q(QSqlDatabase::database(m_connection));
    auto number = [&q](const QString& sql) { return q.exec(sql) && q.next() ? q.value(0).toLongLong() : qint64(-1); };
    if (m_allSeen < 0) {
        q.exec(QStringLiteral("CREATE TEMP TABLE IF NOT EXISTS words_changed (n INTEGER PRIMARY KEY, id INTEGER NOT NULL)"));
        for (const char* what : {"INSERT", "UPDATE", "DELETE"})
            q.exec(QStringLiteral("CREATE TEMP TRIGGER IF NOT EXISTS words_changed_%1 AFTER %1 ON main.words BEGIN "
                                  "INSERT INTO words_changed (id) VALUES (%2.id); END")
                       .arg(QLatin1String(what), what[0] == 'D' ? QStringLiteral("OLD") : QStringLiteral("NEW")));
    }
    const qint64 seen = qMax<qint64>(0, number(QStringLiteral("SELECT MAX(n) FROM temp.words_changed")));
    const qint64 outside = number(QStringLiteral("PRAGMA data_version"));
    if (m_allSeen == seen && m_allOutside == outside) return m_all;
    auto before = [](const WordEntry& a, const WordEntry& b) { return a.lastSeen != b.lastSeen ? a.lastSeen > b.lastSeen : a.id > b.id; };
    QSet<int> changed;
    if (m_allSeen >= 0 && m_allOutside == outside &&
        q.exec(QStringLiteral("SELECT DISTINCT id FROM temp.words_changed WHERE n>%1").arg(m_allSeen)))
        while (q.next()) changed.insert(q.value(0).toInt());
    if (changed.isEmpty() || changed.size() > 200) {   // the first time, or a sync's worth
        m_all.clear();
        if (q.exec(QString::fromLatin1(kWordColumns) + QStringLiteral("ORDER BY w.last_seen DESC, w.id DESC")))
            while (q.next()) m_all << readWord(q);
    } else {
        m_all.removeIf([&](const WordEntry& w) { return changed.contains(w.id); });
        for (const int id : std::as_const(changed))
            if (const WordEntry w = word(id); w.id) m_all.insert(std::lower_bound(m_all.begin(), m_all.end(), w, before), w);
    }
    m_allSeen = seen;
    m_allOutside = outside;
    return m_all;
}

QList<WordEntry> WordLog::words(int bookId) const
{
    if (!isOpen()) return {};
    const QList<WordEntry>& all = allWords();
    if (bookId <= 0) return all;
    QList<WordEntry> out;
    for (const WordEntry& w : all)
        if (w.bookId == bookId) out << w;
    return out;
}

WordEntry WordLog::word(int id) const
{
    if (!isOpen()) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kWordColumns) + QStringLiteral("WHERE w.id=?"));
    q.addBindValue(bindable(id));
    return q.exec() && q.next() ? readWord(q) : WordEntry();
}

WordEntry WordLog::find(const QString& language, const QString& text, const QString& lemma, const QString& meaningLanguage) const
{
    if (!isOpen() || text.trimmed().isEmpty()) return {};
    const QString lang = language.isEmpty() ? QStringLiteral("und") : language;
    const QString meaningLang = meaningLanguage.isEmpty() ? languages::readerLanguage() : meaningLanguage;
    // Its key with or without the dictionary form, or the same word saved under another dictionary form (one
    // answer said "tener", another none). Several saved meanings: the one seen last.
    const QString key = keyFor(text.simplified(), QString(), false);
    const QString lemmaKey = lemma.trimmed().isEmpty() ? key : keyFor(text.simplified(), lemma.simplified(), false);
    // Or read another way: without the article, in its dictionary form ("los tobillos" finds "tobillo").
    const QString match = matchKey(text, lemma, lang);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kWordColumns) +
              QStringLiteral("WHERE w.language=? AND w.translation<>'' AND w.meaning_language=? "
                             "AND (w.word_key=? OR w.word_key=? OR (w.passage=0 AND w.text=? COLLATE NOCASE) "
                             "OR (w.passage=0 AND w.id IN (SELECT word_id FROM word_norms WHERE language=? AND norm=?))) "
                             "ORDER BY w.last_seen DESC, w.id DESC LIMIT 1"));
    q.addBindValue(bindable(lang));
    q.addBindValue(bindable(meaningLang));
    q.addBindValue(bindable(key));
    q.addBindValue(bindable(lemmaKey));
    q.addBindValue(bindable(text.simplified()));
    q.addBindValue(bindable(lang));
    q.addBindValue(bindable(match.isEmpty() ? QStringLiteral("\x01") : match));
    return q.exec() && q.next() ? readWord(q) : WordEntry();
}

bool WordLog::update(const WordEntry& e)
{
    if (!isOpen() || e.id <= 0) return false;
    const WordEntry old = word(e.id);
    if (old.id == 0) return false;
    const bool meaningChanged = old.translation != e.translation.trimmed() || old.definition != e.definition.trimmed() ||
                                old.alternatives != e.alternatives;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // A meaning typed by hand is in the reader's language now; a star or a note leaves the meaning's language.
    q.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, definition=?, user_note=?, starred=?, edited=?, meaning_language=? WHERE id=?"));
    q.addBindValue(bindable(e.translation.trimmed()));
    q.addBindValue(bindable(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(e.alternatives)).toJson(QJsonDocument::Compact))));
    q.addBindValue(bindable(e.definition.trimmed()));
    q.addBindValue(bindable(e.userNote));
    q.addBindValue(bindable(e.starred ? 1 : 0));
    q.addBindValue(bindable(old.edited || meaningChanged ? 1 : 0));
    q.addBindValue(bindable(meaningChanged ? languages::readerLanguage() : old.meaningLanguage));
    q.addBindValue(bindable(e.id));
    return q.exec();
}

void WordLog::remove(int id)
{
    if (!isOpen()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM words WHERE id=?"));
    q.addBindValue(bindable(id));
    q.exec();
}

int WordLog::count() const
{
    if (!isOpen()) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM words")) && q.next() ? q.value(0).toInt() : 0;
}

QList<QPair<int, QString>> WordLog::booksWithWords() const
{
    QList<QPair<int, QString>> out;
    if (!isOpen()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT book_id, MAX(book_title) FROM words WHERE book_id IS NOT NULL GROUP BY book_id ORDER BY MAX(book_title) COLLATE NOCASE")))
        while (q.next()) out << qMakePair(q.value(0).toInt(), q.value(1).toString());
    return out;
}

namespace {

// One place in a word's list: {book, title, spine, start, end, cfi, page, chapter, sentence, times, seen}. The same place:
// the same book, chapter and start.
QString placeKey(const QJsonObject& p)
{
    return p.value(QLatin1String("book")).toString() + QLatin1Char('|') + QString::number(p.value(QLatin1String("spine")).toInt()) +
           QLatin1Char('|') + QString::number(p.value(QLatin1String("start")).toInt());
}

QJsonArray placesFrom(const QString& json)
{
    const QJsonDocument d = QJsonDocument::fromJson(json.toUtf8());
    return d.isArray() ? d.array() : QJsonArray();
}

// The latest first, at most kMaxPlaces.
QString placesJson(QList<QJsonObject> list)
{
    std::stable_sort(list.begin(), list.end(), [](const QJsonObject& a, const QJsonObject& b) {
        return a.value(QLatin1String("seen")).toString() > b.value(QLatin1String("seen")).toString();
    });
    QJsonArray out;
    for (const QJsonObject& p : std::as_const(list)) {
        if (out.size() >= WordLog::kMaxPlaces) break;
        out.append(p);
    }
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

}  // namespace

QString WordLog::combinedPlaces(const QString& a, const QString& b)
{
    QHash<QString, QJsonObject> byKey;
    QStringList order;
    for (const QString& json : {a, b})
        for (const QJsonValue& v : placesFrom(json)) {
            const QJsonObject p = v.toObject();
            if (p.value(QLatin1String("book")).toString().isEmpty()) continue;
            const QString k = placeKey(p);
            if (!byKey.contains(k)) {
                byKey.insert(k, p);
                order << k;
                continue;
            }
            // The same place on both: the later one's details, the larger count (never added up: the same lists meet
            // again at every sync). Its sentence and what Redefine in Context found there from either copy that has
            // them: they don't change its time, so the later copy may not have them.
            QJsonObject& kept = byKey[k];
            const QJsonObject before = kept;
            const int times = qMax(kept.value(QLatin1String("times")).toInt(1), p.value(QLatin1String("times")).toInt(1));
            const bool later = p.value(QLatin1String("seen")).toString() > kept.value(QLatin1String("seen")).toString();
            if (later) kept = p;
            const QJsonObject& other = later ? before : p;
            const bool keptAsked = !kept.value(QLatin1String("ctx")).toString().isEmpty();
            for (const char* f : kPlaceContextFields) {
                const QLatin1String field(f);
                // What one copy found in context goes with that copy's other findings (never mixed with the other's).
                if (field != QLatin1String("sentence") && keptAsked) continue;
                if (kept.value(field).toString().isEmpty() && !other.value(field).toString().isEmpty()) kept[field] = other.value(field);
            }
            kept[QLatin1String("times")] = times;
        }
    QList<QJsonObject> list;
    for (const QString& k : std::as_const(order)) list << byKey.value(k);
    return placesJson(list);
}

QString WordLog::withoutRemovedPlaces(const QString& places, const std::function<QString(const QString& placeKey)>& removed)
{
    QList<QJsonObject> left;
    bool any = false;
    for (const QJsonValue& v : placesFrom(places)) {
        const QJsonObject p = v.toObject();
        const QString when = removed(placeKey(p));
        if (!when.isEmpty() && p.value(QLatin1String("seen")).toString() <= when) any = true;
        else left << p;
    }
    return any ? placesJson(left) : places;
}

bool WordLog::hasPlace(const QString& places, const QString& key)
{
    const QJsonArray list = placesFrom(places);
    return std::any_of(list.begin(), list.end(), [&](const QJsonValue& v) { return placeKey(v.toObject()) == key; });
}

namespace {

// A table's rows as JSON objects, every column by its name (for WordLog::restoreHighlighted).
QJsonArray rowsOf(const QSqlDatabase& db, const QString& sql, int id)
{
    QJsonArray out;
    QSqlQuery q(db);
    q.prepare(sql);
    q.addBindValue(id);
    if (!q.exec()) return out;
    while (q.next()) {
        const QSqlRecord r = q.record();
        QJsonObject o;
        for (int i = 0; i < r.count(); ++i) o[r.fieldName(i)] = r.isNull(i) ? QJsonValue() : QJsonValue::fromVariant(r.value(i));
        out.append(o);
    }
    return out;
}

QVariant sqlValue(const QJsonValue& v) { return v.isNull() ? QVariant(QMetaType(QMetaType::QString)) : v.toVariant(); }

bool ran(QSqlQuery& q)
{
    if (q.exec()) return true;
    qWarning("word log: %s", qPrintable(q.lastError().text()));
    return false;
}

// A row from before written back, as a change made now (without its change time), so it wins over its deletion on the
// other devices. It gets its own id again, or a new one when another row has that id by now. The id; 0: it failed.
int insertRow(const QSqlDatabase& db, const QString& table, QJsonObject row)
{
    QSqlQuery q(db);
    if (row.contains(QLatin1String("id"))) {
        q.prepare(QStringLiteral("SELECT 1 FROM %1 WHERE id=?").arg(table));
        q.addBindValue(row.value(QLatin1String("id")).toInt());
        if (q.exec() && q.next()) row.remove(QLatin1String("id"));
        q.finish();
    }
    row.remove(QLatin1String("sync_modified"));
    const QStringList names = row.keys();
    q.prepare(QStringLiteral("INSERT INTO %1 (%2) VALUES (%3)")
                  .arg(table, names.join(QLatin1Char(',')), QStringList(names.size(), QStringLiteral("?")).join(QLatin1Char(','))));
    for (const QString& name : names) q.addBindValue(sqlValue(row.value(name)));
    return ran(q) ? q.lastInsertId().toInt() : 0;
}

bool updateRow(const QSqlDatabase& db, const QString& table, int id, const QJsonObject& values)
{
    QSqlQuery q(db);
    const QStringList names = values.keys();
    q.prepare(QStringLiteral("UPDATE %1 SET %2=? WHERE id=?").arg(table, names.join(QStringLiteral("=?,"))));
    for (const QString& name : names) q.addBindValue(sqlValue(values.value(name)));
    q.addBindValue(id);
    return ran(q);
}

bool hasTable(const QSqlDatabase& db, const char* name) { return db.tables().contains(QLatin1String(name)); }

// The deletions noted for a word, its places, its cards and its decks (Sync's tombstones): kind and key -> when.
QHash<QStringList, QString> deletionsOf(const QSqlDatabase& db, const QString& language, const QString& wordKey)
{
    QHash<QStringList, QString> out;
    if (!hasTable(db, "sync_tombstones")) return out;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT kind, key, deleted FROM sync_tombstones WHERE kind IN ('word', 'place', 'card', 'deckword') AND instr(key, ?)>0"));
    q.addBindValue(language + QChar(31) + wordKey);
    if (q.exec())
        while (q.next()) out.insert({q.value(0).toString(), q.value(1).toString()}, q.value(2).toString());
    return out;
}

// What Book and Page, and Go to Word, show: one of the word's places.
const char* const kShownPlace[] = {"book_id", "book_title", "spine",   "sel_start", "sel_end",
                                   "cfi",     "page_label", "chapter", "sentence",  "sentence_translation"};

// A removed place's key for the other devices (Sync): the word's own key, then the place's.
QString removedPlaceKey(const QString& language, const QString& wordKey, const QString& place)
{
    return language + QChar(31) + wordKey + QChar(31) + place;
}

}  // namespace

WordLog::Unhighlighted WordLog::removeHighlighted(const Annotation& a)
{
    Unhighlighted out;
    const QString text = a.kind == Annotation::Highlight ? vocabularyText(a.text) : QString();
    if (!isOpen() || text.isEmpty() || a.bookId <= 0) return out;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT content_hash FROM books WHERE id=?"));
    q.addBindValue(a.bookId);
    if (!q.exec() || !q.next()) return out;
    const QString hash = q.value(0).toString();
    // The words with a place in this highlight: the highlight's own word, never another one only looked up inside a
    // highlighted phrase.
    struct Hit {
        int id;
        QString language, key, name;
        QList<QJsonObject> left;
        QStringList gone;
        bool shownGone;
    };
    QList<Hit> hits;
    q.prepare(QStringLiteral("SELECT w.id, w.language, w.word_key, w.text, w.lemma, w.places, COALESCE(w.book_id, 0), w.spine, w.sel_start, w.sel_end, "
                             "COALESCE(n.norm, '') FROM words w LEFT JOIN word_norms n ON n.word_id=w.id "
                             "WHERE w.passage=0 AND (w.book_id=? OR (?<>'' AND w.places LIKE '%' || ? || '%'))"));
    q.addBindValue(a.bookId);
    q.addBindValue(bindable(hash));
    q.addBindValue(bindable(hash));
    if (!q.exec()) return out;
    QHash<QString, QString> matchFor;   // language -> the highlight's matching key
    while (q.next()) {
        const QString language = q.value(1).toString(), wordText = q.value(3).toString();
        if (!matchFor.contains(language)) matchFor.insert(language, matchKey(text, QString(), language));
        const QString match = matchFor.value(language);
        const bool sameWord = wordText.compare(text, Qt::CaseInsensitive) == 0 || q.value(2).toString() == keyFor(text, QString(), false) ||
                              (!match.isEmpty() && match == q.value(10).toString());
        auto here = [&](int spine, int start, int end) {
            return spine == a.spine && start >= a.start && start < a.end && (sameWord || (start == a.start && end == a.end));
        };
        Hit h{q.value(0).toInt(), language, q.value(2).toString(), q.value(4).toString().isEmpty() ? wordText : q.value(4).toString(), {}, {}, false};
        const bool shownHere = q.value(6).toInt() == a.bookId && here(q.value(7).toInt(), q.value(8).toInt(), q.value(9).toInt());
        const QJsonArray places = placesFrom(q.value(5).toString());
        for (const QJsonValue& v : places) {
            const QJsonObject p = v.toObject();
            if (p.value(QLatin1String("book")).toString() == hash &&
                here(p.value(QLatin1String("spine")).toInt(-1), p.value(QLatin1String("start")).toInt(), p.value(QLatin1String("end")).toInt()))
                h.gone << placeKey(p);
            else
                h.left << p;
        }
        h.shownGone = shownHere;
        if (!h.gone.isEmpty() || (places.isEmpty() && shownHere)) hits << h;
    }
    if (hits.isEmpty()) return out;
    const Hit h = hits.first();   // one word a highlight
    out.word = h.name;
    out.before[QStringLiteral("word")] = rowsOf(db, QStringLiteral("SELECT * FROM words WHERE id=?"), h.id).first();
    out.places = h.gone;
    // The place it shows can be missing from its list (a word from before the list was kept): then it still has that one.
    const QJsonObject row = out.before.value(QLatin1String("word")).toObject();
    out.wordRemoved = h.left.isEmpty() && (h.shownGone || row.value(QLatin1String("book_id")).toInt() <= 0);
    const QHash<QStringList, QString> deletedBefore = deletionsOf(db, h.language, h.key);
    db.transaction();
    if (out.wordRemoved) {
        out.before[QStringLiteral("norms")] = rowsOf(db, QStringLiteral("SELECT * FROM word_norms WHERE word_id=?"), h.id);
        out.before[QStringLiteral("cards")] = rowsOf(db, QStringLiteral("SELECT * FROM cards WHERE word_id=?"), h.id);
        out.before[QStringLiteral("reviews")] = rowsOf(db, QStringLiteral("SELECT r.* FROM reviews r JOIN cards c ON c.id=r.card_id WHERE c.word_id=?"), h.id);
        out.before[QStringLiteral("deck_words")] = rowsOf(db, QStringLiteral("SELECT * FROM deck_words WHERE word_id=?"), h.id);
        remove(h.id);
    } else {
        q.prepare(QStringLiteral("UPDATE words SET places=? WHERE id=?"));
        q.addBindValue(placesJson(h.left));
        q.addBindValue(h.id);
        q.exec();
        if (h.shownGone) showLatestPlace(db, h.id);
        out.before[QStringLiteral("after")] = rowsOf(db, QStringLiteral("SELECT * FROM words WHERE id=?"), h.id).first();
    }
    // The other devices' copies of the word still have the place, and places are added together: it goes there too. Noted
    // after the word's own deletion, never with an earlier time: that tells Sync the word went with its place, so a
    // device that has it at another place too keeps it there.
    if (hasTable(db, "sync_tombstones")) {
        const QString wordGone = deletionsOf(db, h.language, h.key).value({QStringLiteral("word"), h.language + QChar(31) + h.key});
        const QString when = qMax(iso(QDateTime::currentDateTimeUtc()), out.wordRemoved ? wordGone : QString());
        for (const QString& place : h.gone) {
            q.prepare(QStringLiteral("INSERT OR REPLACE INTO sync_tombstones (kind, key, deleted) VALUES ('place', ?, ?)"));
            q.addBindValue(removedPlaceKey(h.language, h.key, place));
            q.addBindValue(when);
            q.exec();
        }
    }
    // What this removal noted as deleted: Undo takes back that, and nothing deleted before.
    const QHash<QStringList, QString> deletedNow = deletionsOf(db, h.language, h.key);
    QJsonArray noted;
    for (auto it = deletedNow.begin(); it != deletedNow.end(); ++it)
        if (deletedBefore.value(it.key()) != it.value()) noted.append(QJsonArray{it.key().at(0), it.key().at(1), it.value()});
    out.before[QStringLiteral("deletions")] = noted;
    db.commit();
    return out;
}

bool WordLog::showLatestPlace(QSqlDatabase db, int wordId)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT places FROM words WHERE id=?"));
    q.addBindValue(wordId);
    const QJsonArray places = q.exec() && q.next() ? placesFrom(q.value(0).toString()) : QJsonArray();
    if (places.isEmpty()) return false;
    const QJsonObject p = places.first().toObject();   // the latest first (placesJson)
    auto field = [&p](const char* name) { return bindable(p.value(QLatin1String(name)).toString()); };
    q.prepare(QStringLiteral("UPDATE words SET book_id=(SELECT id FROM books WHERE content_hash=? LIMIT 1), book_title=?, spine=?, sel_start=?, "
                             "sel_end=?, cfi=?, page_label=?, chapter=?, sentence=?, sentence_translation=? WHERE id=?"));
    q.addBindValue(field("book"));
    q.addBindValue(field("title"));
    q.addBindValue(p.value(QLatin1String("spine")).toInt(-1));
    q.addBindValue(p.value(QLatin1String("start")).toInt());
    q.addBindValue(p.value(QLatin1String("end")).toInt());
    q.addBindValue(field("cfi"));
    q.addBindValue(field("page"));
    q.addBindValue(field("chapter"));
    q.addBindValue(field("sentence"));
    q.addBindValue(field("en"));
    q.addBindValue(wordId);
    return ran(q);
}

bool WordLog::restoreHighlighted(const Unhighlighted& what)
{
    QJsonObject word = what.before.value(QLatin1String("word")).toObject();
    if (!isOpen() || word.isEmpty()) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const QString words = QStringLiteral("words");
    QSqlQuery q(db);
    // The first column of the first row; 0 when there is none.
    auto number = [&q](const QString& sql, const QVariantList& binds) {
        q.prepare(sql);
        for (const QVariant& v : binds) q.addBindValue(v);
        const int n = q.exec() && q.next() ? q.value(0).toInt() : 0;
        q.finish();
        return n;
    };
    int id = number(QStringLiteral("SELECT id FROM words WHERE language=? AND word_key=?"),
                    {word.value(QLatin1String("language")).toString(), word.value(QLatin1String("word_key")).toString()});
    if (!id && !what.wordRemoved) return false;   // the word went meanwhile some other way
    if (!number(QStringLiteral("SELECT id FROM books WHERE id=?"), {word.value(QLatin1String("book_id")).toInt()}))
        word[QLatin1String("book_id")] = QJsonValue();   // its book went meanwhile
    // The places that went, counted as seen now: the removal another device may have heard of doesn't take them again.
    QList<QJsonObject> back;
    for (const QJsonValue& v : placesFrom(word.value(QLatin1String("places")).toString())) {
        QJsonObject p = v.toObject();
        if (!what.places.contains(placeKey(p))) continue;
        p[QLatin1String("seen")] = iso(QDateTime::currentDateTimeUtc());
        back << p;
    }
    db.transaction();
    // Its deletion is taken back: the other devices keep what they have.
    for (const QJsonValue& v : what.before.value(QLatin1String("deletions")).toArray()) {
        q.prepare(QStringLiteral("DELETE FROM sync_tombstones WHERE kind=? AND key=? AND deleted=?"));
        for (int i = 0; i < 3; ++i) q.addBindValue(v.toArray().at(i).toString());
        q.exec();
    }
    bool ok = true;
    if (!id) {
        if (!back.isEmpty()) word[QLatin1String("places")] = placesJson(back);
        id = insertRow(db, words, word);
        ok = id > 0;
        for (const QJsonValue& v : what.before.value(QLatin1String("norms")).toArray()) {
            QJsonObject norm = v.toObject();
            norm[QLatin1String("word_id")] = id;
            ok = ok && insertRow(db, QStringLiteral("word_norms"), norm);
        }
    } else {
        // The word is here: what it got since stays, and gets its places back.
        const QJsonObject now = rowsOf(db, QStringLiteral("SELECT * FROM words WHERE id=?"), id).first().toObject();
        QJsonObject set{{QStringLiteral("places"), combinedPlaces(now.value(QLatin1String("places")).toString(), placesJson(back))}};
        if (!what.wordRemoved) {
            // Book and Page show the place again, unless the word was seen somewhere else since.
            const QJsonObject after = what.before.value(QLatin1String("after")).toObject();
            if (std::all_of(std::begin(kShownPlace), std::end(kShownPlace),
                            [&](const char* f) { return now.value(QLatin1String(f)) == after.value(QLatin1String(f)); }))
                for (const char* f : kShownPlace) set[QLatin1String(f)] = word.value(QLatin1String(f));
        } else {
            // Highlighted or looked up again since, as a new word: its star, note, count and own meaning from before too.
            set[QStringLiteral("lookups")] = now.value(QLatin1String("lookups")).toInt() + word.value(QLatin1String("lookups")).toInt();
            set[QStringLiteral("added")] = word.value(QLatin1String("added"));
            if (word.value(QLatin1String("starred")).toInt()) set[QStringLiteral("starred")] = 1;
            if (now.value(QLatin1String("user_note")).toString().isEmpty()) set[QStringLiteral("user_note")] = word.value(QLatin1String("user_note"));
            if (word.value(QLatin1String("edited")).toInt() && !now.value(QLatin1String("edited")).toInt())
                for (const char* f : {"translation", "alternatives", "definition", "meaning_language", "edited"})
                    set[QLatin1String(f)] = word.value(QLatin1String(f));
        }
        ok = updateRow(db, words, id, set);
    }
    // Its cards with their history, and its decks (empty when the word itself had stayed).
    QHash<int, int> cardNow;   // a card's id before -> now
    for (const QJsonValue& v : what.before.value(QLatin1String("cards")).toArray()) {
        QJsonObject card = v.toObject();
        const int was = card.value(QLatin1String("id")).toInt();
        int there = number(QStringLiteral("SELECT id FROM cards WHERE word_id=? AND direction=?"), {id, card.value(QLatin1String("direction")).toString()});
        if (!there) {
            card[QLatin1String("word_id")] = id;
            there = insertRow(db, QStringLiteral("cards"), card);
        } else if (!number(QStringLiteral("SELECT reps FROM cards WHERE id=?"), {there})) {
            for (const char* f : {"id", "word_id", "direction", "sync_modified"}) card.remove(QLatin1String(f));
            ok = updateRow(db, QStringLiteral("cards"), there, card) && ok;   // not practised since: as it was
        }
        ok = ok && there;
        cardNow.insert(was, there);
    }
    for (const QJsonValue& v : what.before.value(QLatin1String("reviews")).toArray()) {
        QJsonObject review = v.toObject();
        if (number(QStringLiteral("SELECT id FROM reviews WHERE uid=?"), {review.value(QLatin1String("uid")).toString()})) continue;
        review[QLatin1String("card_id")] = cardNow.value(review.value(QLatin1String("card_id")).toInt());
        ok = ok && insertRow(db, QStringLiteral("reviews"), review);
    }
    for (const QJsonValue& v : what.before.value(QLatin1String("deck_words")).toArray()) {
        // Only into a deck that is still there.
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO deck_words (deck_id, word_id, added) SELECT id, ?, ? FROM decks WHERE id=?"));
        q.addBindValue(id);
        q.addBindValue(v.toObject().value(QLatin1String("added")).toString());
        q.addBindValue(v.toObject().value(QLatin1String("deck_id")).toInt());
        ok = ran(q) && ok;
    }
    if (ok) db.commit();
    else db.rollback();
    return ok;
}

void WordLog::addPlace(int wordId, const WordPlace& place, const QDateTime& now)
{
    if (wordId <= 0 || place.bookId <= 0 || place.spine < 0) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    // A book kept on this computer only has its fingerprint beside it (Library::addLocalFolder).
    q.prepare(QStringLiteral("SELECT CASE WHEN local_only<>0 THEN local_hash ELSE content_hash END, title, path, local_only FROM books WHERE id=?"));
    q.addBindValue(place.bookId);
    if (!q.exec() || !q.next()) return;
    QString hash = q.value(0).toString();
    const bool localOnly = q.value(3).toInt() != 0;
    const QString title = place.bookTitle.isEmpty() ? q.value(1).toString() : place.bookTitle;
    if (hash.isEmpty()) {
        // A book opened from its file, or added before books had fingerprints: its fingerprint now (as sync gets it,
        // SyncEngine::fillMissingHashes), so the place names the same book on every device.
        const QString path = q.value(2).toString();
        if (path.startsWith(QLatin1String("sync:"))) return;
        hash = QString::fromLatin1(fileHash(path));
        if (hash.isEmpty()) return;
        q.prepare(localOnly ? QStringLiteral("UPDATE books SET local_hash=? WHERE id=? AND local_only<>0")
                            : QStringLiteral("UPDATE books SET content_hash=? WHERE id=? AND content_hash=''"));
        q.addBindValue(hash);
        q.addBindValue(place.bookId);
        q.exec();
    }
    q.prepare(QStringLiteral("SELECT places FROM words WHERE id=?"));
    q.addBindValue(wordId);
    if (!q.exec() || !q.next()) return;
    QList<QJsonObject> list;
    for (const QJsonValue& v : placesFrom(q.value(0).toString())) list << v.toObject();
    QJsonObject here{{QStringLiteral("book"), hash},
                     {QStringLiteral("title"), title},
                     {QStringLiteral("spine"), place.spine},
                     {QStringLiteral("start"), place.start},
                     {QStringLiteral("end"), place.end},
                     {QStringLiteral("cfi"), place.cfi},
                     {QStringLiteral("page"), place.pageLabel},
                     {QStringLiteral("chapter"), place.chapter},
                     {QStringLiteral("sentence"), place.sentence.simplified()},
                     {QStringLiteral("times"), 1},
                     {QStringLiteral("seen"), iso(now)}};
    const QString k = placeKey(here);
    for (int i = 0; i < list.size(); ++i)
        if (placeKey(list[i]) == k) {
            here[QLatin1String("times")] = list[i].value(QLatin1String("times")).toInt(1) + 1;
            if (here.value(QLatin1String("sentence")).toString().isEmpty()) here[QLatin1String("sentence")] = list[i].value(QLatin1String("sentence"));
            // What Redefine in Context found here stays (the same place: the same sentence).
            if (here.value(QLatin1String("sentence")).toString() == list[i].value(QLatin1String("sentence")).toString())
                for (const char* f : kPlaceContextFields)
                    if (here.value(QLatin1String(f)).toString().isEmpty() && !list[i].value(QLatin1String(f)).toString().isEmpty())
                        here[QLatin1String(f)] = list[i].value(QLatin1String(f));
            list.removeAt(i);
            break;
        }
    list.prepend(here);
    q.prepare(QStringLiteral("UPDATE words SET places=? WHERE id=?"));
    q.addBindValue(placesJson(list));
    q.addBindValue(wordId);
    q.exec();
}

bool WordEntry::isShownPlace(const WordSeenAt& p) const
{
    // As readWord counts it: the same book (by title, as the row has no hash) and the same place in it.
    return p.bookTitle == bookTitle && p.spine == spine && p.start == start;
}

QList<WordSeenAt> WordLog::places(int wordId) const
{
    QList<WordSeenAt> out;
    if (!isOpen() || wordId <= 0) return out;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT places FROM words WHERE id=?"));
    q.addBindValue(wordId);
    if (!q.exec() || !q.next()) return out;
    const QJsonArray list = placesFrom(q.value(0).toString());
    QHash<QString, int> ids;   // this library's book for each hash
    QSqlQuery b(db);
    // The copy that syncs before one kept on this computer only.
    b.prepare(QStringLiteral("SELECT id FROM books WHERE CASE WHEN local_only<>0 THEN local_hash ELSE content_hash END=? ORDER BY local_only LIMIT 1"));
    for (const QJsonValue& v : list) {
        const QJsonObject p = v.toObject();
        WordSeenAt s;
        s.bookHash = p.value(QLatin1String("book")).toString();
        if (!ids.contains(s.bookHash)) {
            b.addBindValue(s.bookHash);
            ids.insert(s.bookHash, b.exec() && b.next() ? b.value(0).toInt() : 0);
        }
        s.bookId = ids.value(s.bookHash);
        s.bookTitle = p.value(QLatin1String("title")).toString();
        s.spine = p.value(QLatin1String("spine")).toInt(-1);
        s.start = p.value(QLatin1String("start")).toInt();
        s.end = p.value(QLatin1String("end")).toInt();
        s.cfi = p.value(QLatin1String("cfi")).toString();
        s.pageLabel = p.value(QLatin1String("page")).toString();
        s.chapter = p.value(QLatin1String("chapter")).toString();
        s.sentence = p.value(QLatin1String("sentence")).toString();
        s.times = qMax(1, p.value(QLatin1String("times")).toInt(1));
        s.seen = fromIso(p.value(QLatin1String("seen")).toString());
        s.meaning = p.value(QLatin1String("meaning")).toString();
        s.partOfSpeech = p.value(QLatin1String("pos")).toString();
        s.sentenceTranslation = p.value(QLatin1String("en")).toString();
        s.contextChecked = p.value(QLatin1String("ctx")).toString();
        out << s;
    }
    return out;
}

// ---------------------------------------------------------------- Redefine in Context

bool WordLog::applyContext(int wordId, const ContextUpdate& u, const QString& undoFile)
{
    if (!isOpen() || wordId <= 0) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT translation, alternatives, part_of_speech, sentence_translation, edited, COALESCE(context_checked, ''), places "
                             "FROM words WHERE id=?"));
    q.addBindValue(wordId);
    if (!q.exec() || !q.next()) return false;
    const QString oldPlaces = q.value(6).toString();
    // The word as it was, first (one line of JSON): undoContext puts it back.
    if (!undoFile.isEmpty()) {
        QFile f(undoFile);
        if (!f.open(QIODevice::Append | QIODevice::Text)) return false;
        const QJsonObject before{{QStringLiteral("id"), wordId},
                                 {QStringLiteral("translation"), q.value(0).toString()},
                                 {QStringLiteral("alternatives"), q.value(1).toString()},
                                 {QStringLiteral("part_of_speech"), q.value(2).toString()},
                                 {QStringLiteral("sentence_translation"), q.value(3).toString()},
                                 {QStringLiteral("edited"), q.value(4).toInt()},
                                 {QStringLiteral("context_checked"), q.value(5).toString()},
                                 {QStringLiteral("places"), oldPlaces}};
        f.write(QJsonDocument(before).toJson(QJsonDocument::Compact) + '\n');
    }
    // Each place asked: what the word means there (and its sentence, read from the book when it had none).
    QList<QJsonObject> list;
    for (const QJsonValue& v : placesFrom(oldPlaces)) list << v.toObject();
    for (const ContextUpdate::Place& p : u.places) {
        for (QJsonObject& o : list) {
            if (o.value(QLatin1String("book")).toString() != p.book || o.value(QLatin1String("spine")).toInt(-1) != p.spine ||
                o.value(QLatin1String("start")).toInt() != p.start)
                continue;
            if (!p.sentence.isEmpty() && o.value(QLatin1String("sentence")).toString().isEmpty()) o[QStringLiteral("sentence")] = p.sentence;
            o[QStringLiteral("meaning")] = p.meaning;
            o[QStringLiteral("pos")] = p.partOfSpeech;
            o[QStringLiteral("en")] = p.sentenceTranslation;
            o[QStringLiteral("ctx")] = p.checked;
        }
    }
    QStringList alternatives;
    for (const QString& a : u.alternatives)
        if (!a.trimmed().isEmpty() && a != u.translation && !alternatives.contains(a)) alternatives << a.trimmed();
    alternatives = alternatives.mid(0, kMaxMeanings);
    QSqlQuery w(db);
    w.prepare(QStringLiteral("UPDATE words SET translation=CASE WHEN ?='' THEN translation ELSE ? END, alternatives=?, "
                             "part_of_speech=CASE WHEN ?='' THEN part_of_speech ELSE ? END, "
                             "sentence_translation=CASE WHEN ?='' THEN sentence_translation ELSE ? END, "
                             "context_checked=CASE WHEN ?='' THEN context_checked ELSE ? END, places=? WHERE id=?"));
    // An empty value means unchanged: bound as '' (a null QString would be SQL's NULL, and the NOT NULL columns would
    // fail the whole update, as a word with only new places did before 2026-12-10).
    w.addBindValue(bindable(u.translation));
    w.addBindValue(bindable(u.translation));
    w.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray::fromStringList(alternatives)).toJson(QJsonDocument::Compact)));
    w.addBindValue(bindable(u.partOfSpeech));
    w.addBindValue(bindable(u.partOfSpeech));
    w.addBindValue(bindable(u.sentenceTranslation));
    w.addBindValue(bindable(u.sentenceTranslation));
    w.addBindValue(bindable(u.checked));
    w.addBindValue(bindable(u.checked));
    w.addBindValue(placesJson(list));
    w.addBindValue(wordId);
    return w.exec() && w.numRowsAffected() == 1;
}

int WordLog::undoContext(const QString& undoFile)
{
    if (!isOpen()) return 0;
    QFile f(undoFile);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return 0;
    // A word written twice (two runs) goes back to the first state the file has for it: the last line first, then
    // the earlier ones over it.
    QList<QJsonObject> lines;
    while (!f.atEnd()) {
        const QJsonDocument d = QJsonDocument::fromJson(f.readLine());
        if (d.isObject()) lines << d.object();
    }
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery w(db);
    w.prepare(QStringLiteral("UPDATE words SET translation=?, alternatives=?, part_of_speech=?, sentence_translation=?, edited=?, "
                             "context_checked=NULLIF(?, ''), places=? WHERE id=?"));
    QSet<int> done;
    for (int i = int(lines.size()) - 1; i >= 0; --i) {
        const QJsonObject& o = lines[i];
        w.addBindValue(o.value(QLatin1String("translation")).toString());
        w.addBindValue(o.value(QLatin1String("alternatives")).toString());
        w.addBindValue(o.value(QLatin1String("part_of_speech")).toString());
        w.addBindValue(o.value(QLatin1String("sentence_translation")).toString());
        w.addBindValue(o.value(QLatin1String("edited")).toInt());
        w.addBindValue(o.value(QLatin1String("context_checked")).toString());
        w.addBindValue(o.value(QLatin1String("places")).toString());
        w.addBindValue(o.value(QLatin1String("id")).toInt());
        if (w.exec() && w.numRowsAffected() == 1) done.insert(o.value(QLatin1String("id")).toInt());
    }
    db.commit();
    return int(done.size());
}

// ---------------------------------------------------------------- decks

QList<Deck> WordLog::decks() const
{
    QList<Deck> out;
    if (!isOpen()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT d.id, d.name, (SELECT COUNT(*) FROM deck_words dw JOIN words w ON w.id=dw.word_id WHERE dw.deck_id=d.id)"
                              " FROM decks d ORDER BY d.name COLLATE NOCASE")))
        while (q.next()) out << Deck{q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt()};
    return out;
}

Deck WordLog::deck(int id) const
{
    for (const Deck& d : decks())
        if (d.id == id) return d;
    return {};
}

int WordLog::createDeck(const QString& name)
{
    const QString n = name.simplified();
    if (!isOpen() || n.isEmpty()) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO decks (name, created) VALUES (?, ?)"));
    q.addBindValue(n);
    q.addBindValue(iso(QDateTime::currentDateTimeUtc()));
    if (!q.exec() || q.numRowsAffected() != 1) return 0;   // the name is taken
    return q.lastInsertId().toInt();
}

bool WordLog::renameDeck(int id, const QString& name)
{
    const QString n = name.simplified();
    if (!isOpen() || n.isEmpty()) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE OR IGNORE decks SET name=? WHERE id=?"));
    q.addBindValue(n);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

void WordLog::deleteDeck(int id)
{
    if (!isOpen()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM deck_words WHERE deck_id=?"));
    q.addBindValue(id);
    q.exec();
    q.prepare(QStringLiteral("DELETE FROM decks WHERE id=?"));
    q.addBindValue(id);
    q.exec();
}

int WordLog::addToDeck(int deckId, const QList<int>& wordIds)
{
    if (!isOpen() || deckId <= 0) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO deck_words (deck_id, word_id, added) SELECT ?, id, ? FROM words WHERE id=?"));
    const QString now = iso(QDateTime::currentDateTimeUtc());
    int added = 0;
    for (int id : wordIds) {
        q.addBindValue(deckId);
        q.addBindValue(now);
        q.addBindValue(id);
        if (q.exec()) added += q.numRowsAffected() > 0 ? 1 : 0;
    }
    db.commit();
    return added;
}

void WordLog::removeFromDeck(int deckId, const QList<int>& wordIds)
{
    if (!isOpen()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("DELETE FROM deck_words WHERE deck_id=? AND word_id=?"));
    for (int id : wordIds) {
        q.addBindValue(deckId);
        q.addBindValue(id);
        q.exec();
    }
    db.commit();
}

QSet<int> WordLog::deckWords(int deckId) const
{
    QSet<int> out;
    if (!isOpen()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT word_id FROM deck_words WHERE deck_id=?"));
    q.addBindValue(deckId);
    if (q.exec())
        while (q.next()) out.insert(q.value(0).toInt());
    return out;
}

int WordLog::fillPlacesOnce()
{
    if (!isOpen()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    const QString flag = QStringLiteral("word_places_filled");
    if (q.exec(QStringLiteral("SELECT 1 FROM local_state WHERE key='%1'").arg(flag)) && q.next()) return -1;
    // The words' matching keys first: the highlights are matched to the words by them.
    mergeSameWords();
    // The books of these words and highlights that have no fingerprint yet (opened from their file): theirs now, as
    // sync gets them (SyncEngine::fillMissingHashes), so their places can be kept.
    {
        QList<QPair<int, QString>> todo;
        if (q.exec(QStringLiteral("SELECT id, path FROM books WHERE content_hash='' AND local_only=0 AND path NOT LIKE 'sync:%' AND (id IN (SELECT book_id FROM words) "
                                  "OR id IN (SELECT book_id FROM annotations))")))
            while (q.next()) todo.append({q.value(0).toInt(), q.value(1).toString()});
        for (const auto& [bookId, path] : todo) {
            const QByteArray hash = fileHash(path);
            if (hash.isEmpty()) continue;
            q.prepare(QStringLiteral("UPDATE books SET content_hash=? WHERE id=?"));
            q.addBindValue(QString::fromLatin1(hash));
            q.addBindValue(bookId);
            q.exec();
        }
    }
    db.transaction();
    // Not a change to send: as while a sync applies another device's records, the words' change times stay (else this
    // device's older copies would win over newer edits made elsewhere). Undone with the transaction.
    q.exec(QStringLiteral("UPDATE sync_state SET applying=1 WHERE id=1"));
    QHash<int, QList<QJsonObject>> found;   // word id -> its places
    // Each word's last place (the only one kept before).
    if (q.exec(QStringLiteral("SELECT w.id, b.content_hash, COALESCE(NULLIF(w.book_title, ''), b.title), w.spine, w.sel_start, w.sel_end, w.cfi, "
                              "w.page_label, w.chapter, w.sentence, w.last_seen FROM words w JOIN books b ON b.id=w.book_id "
                              "WHERE (w.places='' OR w.places='[]') AND b.content_hash<>'' AND w.spine>=0")))
        while (q.next())
            found[q.value(0).toInt()] << QJsonObject{{QStringLiteral("book"), q.value(1).toString()},  {QStringLiteral("title"), q.value(2).toString()},
                                                     {QStringLiteral("spine"), q.value(3).toInt()},     {QStringLiteral("start"), q.value(4).toInt()},
                                                     {QStringLiteral("end"), q.value(5).toInt()},       {QStringLiteral("cfi"), q.value(6).toString()},
                                                     {QStringLiteral("page"), q.value(7).toString()},   {QStringLiteral("chapter"), q.value(8).toString()},
                                                     {QStringLiteral("sentence"), q.value(9).toString()}, {QStringLiteral("times"), 1},
                                                     {QStringLiteral("seen"), q.value(10).toString()}};
    // The places of its highlights (matched as lookupsFromHighlights matches them: "los tobillos" for "tobillo").
    QHash<QString, int> wordOf;   // language + '|' + matching key -> word id
    if (q.exec(QStringLiteral("SELECT w.id, w.language, n.norm FROM words w JOIN word_norms n ON n.word_id=w.id "
                              "WHERE w.passage=0 AND (w.places='' OR w.places='[]')")))
        while (q.next()) wordOf.insert(q.value(1).toString() + QLatin1Char('|') + q.value(2).toString(), q.value(0).toInt());
    if (!wordOf.isEmpty() &&
        q.exec(QStringLiteral("SELECT a.text, b.language, b.content_hash, b.title, a.spine, a.sel_start, a.sel_end, a.cfi, a.page_label, a.chapter, "
                              "a.created FROM annotations a JOIN books b ON b.id=a.book_id WHERE a.kind=%1 AND b.content_hash<>''")
                   .arg(int(Annotation::Highlight))))
        while (q.next()) {
            const QString text = vocabularyText(q.value(0).toString());
            if (text.isEmpty()) continue;
            const QString language = q.value(1).toString().section(QLatin1Char('-'), 0, 0).toLower();
            const QString key = matchKey(text, QString(), language);
            const int id = key.isEmpty() ? 0 : wordOf.value(language + QLatin1Char('|') + key);
            if (!id) continue;
            found[id] << QJsonObject{{QStringLiteral("book"), q.value(2).toString()}, {QStringLiteral("title"), q.value(3).toString()},
                                     {QStringLiteral("spine"), q.value(4).toInt()},   {QStringLiteral("start"), q.value(5).toInt()},
                                     {QStringLiteral("end"), q.value(6).toInt()},     {QStringLiteral("cfi"), q.value(7).toString()},
                                     {QStringLiteral("page"), q.value(8).toString()}, {QStringLiteral("chapter"), q.value(9).toString()},
                                     {QStringLiteral("sentence"), QString()},         {QStringLiteral("times"), 1},
                                     {QStringLiteral("seen"), q.value(10).toString()}};
        }
    int filled = 0;
    for (auto it = found.cbegin(); it != found.cend(); ++it) {
        QJsonArray list;
        for (const QJsonObject& p : it.value()) list.append(p);
        const QString json = combinedPlaces(QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)), QString());
        QSqlQuery u(db);
        u.prepare(QStringLiteral("UPDATE words SET places=? WHERE id=?"));
        u.addBindValue(json);
        u.addBindValue(it.key());
        if (u.exec()) ++filled;
    }
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0 WHERE id=1"));
    QSqlQuery f(db);
    f.prepare(QStringLiteral("INSERT OR REPLACE INTO local_state (key, value) VALUES (?, ?)"));
    f.addBindValue(flag);
    f.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    f.exec();
    db.commit();
    return filled;
}

QList<PracticeCard> WordLog::cardsFor(int wordId) const
{
    QList<PracticeCard> out;
    if (!isOpen()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kCardColumns) + QStringLiteral("WHERE word_id=? ORDER BY id"));
    q.addBindValue(bindable(wordId));
    if (q.exec())
        while (q.next()) out << readCard(q);
    return out;
}

PracticeCard WordLog::card(int id) const
{
    if (!isOpen()) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kCardColumns) + QStringLiteral("WHERE id=?"));
    q.addBindValue(bindable(id));
    return q.exec() && q.next() ? readCard(q) : PracticeCard();
}

namespace {

// The cards of words practised for the first time, all in one go: one write each, thousands of them, kept the screen
// frozen for 20 seconds at the first practice of 3,800 words (measured on 2026-12-28).
class NewCards {
public:
    NewCards(const QString& connection, const QDateTime& now) : m_db(QSqlDatabase::database(connection)), m_now(iso(now)), m_add(m_db), m_read(m_db) {}
    ~NewCards()
    {
        m_add.finish();
        m_read.finish();
        if (m_began) m_db.commit();
    }
    PracticeCard make(int wordId, const QString& direction)
    {
        if (!m_ready) {
            m_ready = true;
            m_began = m_db.transaction();   // false inside another one: that one's
            m_add.prepare(QStringLiteral("INSERT OR IGNORE INTO cards (word_id, direction, due) VALUES (?,?,?)"));
            m_read.prepare(QString::fromLatin1(kCardColumns) + QStringLiteral("WHERE word_id=? AND direction=?"));
        }
        m_add.bindValue(0, wordId);
        m_add.bindValue(1, direction);
        m_add.bindValue(2, m_now);
        m_add.exec();
        m_read.bindValue(0, wordId);
        m_read.bindValue(1, direction);
        return m_read.exec() && m_read.next() ? readCard(m_read) : PracticeCard();
    }

private:
    QSqlDatabase m_db;
    QString m_now;
    QSqlQuery m_add, m_read;
    bool m_ready = false, m_began = false;
};

bool chosen(const WordEntry& w, const WordLog::Filter& f)
{
    if (f.onlyWords && !f.words.contains(w.id)) return false;
    if (f.bookId > 0 && w.bookId != f.bookId) return false;
    if (w.passage && !f.passages && !f.onlyWords) return false;   // chosen: practised, passages too
    return !f.starredOnly || w.starred;
}

struct Pool {
    QList<WordEntry> words;
    QHash<QPair<int, QString>, PracticeCard> cards;   // (word id, direction)
};

}  // namespace

static Pool loadPool(const QString& connection, const QList<WordEntry>& all, const WordLog::Filter& f)
{
    Pool p;
    for (const WordEntry& w : all)
        if (chosen(w, f)) p.words << w;
    std::sort(p.words.begin(), p.words.end(), [](const WordEntry& a, const WordEntry& b) { return a.added != b.added ? a.added < b.added : a.id < b.id; });
    QSqlQuery c(QSqlDatabase::database(connection));
    if (c.exec(QString::fromLatin1(kCardColumns)))
        while (c.next()) {
            const PracticeCard card = readCard(c);
            p.cards.insert(qMakePair(card.wordId, card.direction), card);
        }
    return p;
}

PracticeCounts WordLog::counts(const Filter& f, const QDateTime& now) const
{
    PracticeCounts out;
    if (!isOpen()) return out;
    const Pool p = loadPool(m_connection, allWords(), f);
    const QDateTime dayStart = startOfLocalDay(now);
    QSet<int> startedToday;
    {
        QSqlQuery q(QSqlDatabase::database(m_connection));
        q.prepare(QStringLiteral("SELECT DISTINCT card_id FROM reviews WHERE state=0 AND reviewed>=?"));
        q.addBindValue(bindable(iso(dayStart)));
        if (q.exec())
            while (q.next()) startedToday.insert(q.value(0).toInt());
    }
    for (const WordEntry& w : p.words) {
        bool any = false;
        for (const QString& d : f.directions) {
            if (!fits(w, d)) continue;
            any = true;
            const auto it = p.cards.constFind(qMakePair(w.id, d));
            if (it == p.cards.constEnd() || it->memory.state == practice::CardState::New) {
                if (it == p.cards.constEnd() || !it->suspended) ++out.newAvailable;
                continue;
            }
            if (it->suspended) continue;
            if (startedToday.contains(it->id)) ++out.newToday;
            if (it->memory.due <= now) ++out.dueNow;
            if (it->memory.state == practice::CardState::Review) ++out.learned;
        }
        if (any) ++out.words;
    }
    return out;
}

QList<PracticeCard> WordLog::session(const Filter& f, int newLimit, const QDateTime& now, int maxCards)
{
    QList<PracticeCard> out;
    if (!isOpen()) return out;
    const PracticeCounts c = counts(f, now);
    const Pool p = loadPool(m_connection, allWords(), f);
    QList<PracticeCard> learning, reviews;
    QList<QPair<int, QString>> fresh;   // new (word, direction), oldest word first
    for (const WordEntry& w : p.words)
        for (const QString& d : f.directions) {
            if (!fits(w, d)) continue;
            const auto it = p.cards.constFind(qMakePair(w.id, d));
            if (it != p.cards.constEnd() && it->suspended) continue;
            if (it == p.cards.constEnd() || it->memory.state == practice::CardState::New) {
                fresh << qMakePair(w.id, d);
                continue;
            }
            if (it->memory.due > now) continue;
            (it->memory.state == practice::CardState::Review ? reviews : learning) << *it;
        }
    auto byDue = [](const PracticeCard& a, const PracticeCard& b) { return a.memory.due < b.memory.due; };
    std::sort(learning.begin(), learning.end(), byDue);
    std::sort(reviews.begin(), reviews.end(), byDue);
    out << learning;
    const int allowedNew = std::max(0, newLimit - c.newToday);
    QList<PracticeCard> news;
    NewCards newCards(m_connection, now);
    for (int i = 0; i < fresh.size() && news.size() < allowedNew; ++i) {
        const PracticeCard card = newCards.make(fresh[i].first, fresh[i].second);
        if (card.id) news << card;
    }
    // Reviews and new cards mixed: a new card after every three reviews.
    int ri = 0, ni = 0;
    while (ri < reviews.size() || ni < news.size()) {
        for (int k = 0; k < 3 && ri < reviews.size(); ++k) out << reviews[ri++];
        if (ni < news.size()) out << news[ni++];
    }
    while (out.size() > maxCards) out.removeLast();
    return out;
}

QList<PracticeCard> WordLog::allCards(const Filter& f, const QString& order, const QDateTime& now)
{
    QList<PracticeCard> out;
    if (!isOpen()) return out;
    const Pool p = loadPool(m_connection, allWords(), f);
    QList<WordEntry> words = p.words;   // oldest added first
    // Newest First: the word highlighted or looked up last comes first, also when it joined the Word List long ago
    // (the owner's choice, 2026-12-18: a word highlighted again today came after every word added since it first
    // joined). Oldest First: the other way round. The time added breaks a tie, then the order they were saved in.
    auto later = [](const WordEntry& a, const WordEntry& b) {
        if (a.lastSeen != b.lastSeen) return a.lastSeen > b.lastSeen;
        if (a.added != b.added) return a.added > b.added;
        return a.id > b.id;
    };
    if (order == QLatin1String("newest")) {
        std::sort(words.begin(), words.end(), later);
    } else if (order == QLatin1String("oldest")) {
        std::sort(words.begin(), words.end(), [&](const WordEntry& a, const WordEntry& b) { return later(b, a); });
    } else if (order == QLatin1String("alphabetical")) {
        std::stable_sort(words.begin(), words.end(), [](const WordEntry& a, const WordEntry& b) {
            return QString::localeAwareCompare(practice::foldAccents(a.headword().toLower()), practice::foldAccents(b.headword().toLower())) < 0;
        });
    } else if (order == QLatin1String("book")) {
        std::stable_sort(words.begin(), words.end(), [](const WordEntry& a, const WordEntry& b) {
            if (a.bookTitle != b.bookTitle) return QString::localeAwareCompare(a.bookTitle, b.bookTitle) < 0;
            if (a.spine != b.spine) return a.spine < b.spine;
            return a.start < b.start;
        });
    } else if (order != QLatin1String("oldest")) {
        std::shuffle(words.begin(), words.end(), *QRandomGenerator::global());
    }
    NewCards newCards(m_connection, now);
    for (const WordEntry& w : words)
        for (const QString& d : f.directions) {
            if (!fits(w, d)) continue;
            const auto it = p.cards.constFind(qMakePair(w.id, d));
            if (it != p.cards.constEnd() && it->suspended) continue;
            const PracticeCard card = it != p.cards.constEnd() ? *it : newCards.make(w.id, d);
            if (card.id) out << card;
        }
    return out;
}

int WordLog::practisableCount(const Filter& f) const
{
    if (!isOpen()) return 0;
    QSet<QPair<int, QString>> suspended;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT word_id, direction FROM cards WHERE suspended<>0")))
        while (q.next()) suspended.insert(qMakePair(q.value(0).toInt(), q.value(1).toString()));
    int n = 0;
    for (const WordEntry& w : allWords()) {
        if (!chosen(w, f)) continue;
        for (const QString& d : f.directions)
            if (fits(w, d) && (suspended.isEmpty() || !suspended.contains(qMakePair(w.id, d)))) ++n;
    }
    return n;
}

void WordLog::saveReview(const PracticeCard& before, const PracticeCard& after, practice::Rating rating, const QDateTime& now)
{
    if (!isOpen() || after.id <= 0) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE cards SET state=?, step=?, due=?, stability=?, difficulty=?, reps=?, lapses=?, last_review=? WHERE id=?"));
    q.addBindValue(bindable(int(after.memory.state)));
    q.addBindValue(bindable(after.memory.step));
    q.addBindValue(bindable(iso(after.memory.due)));
    q.addBindValue(bindable(after.memory.stability));
    q.addBindValue(bindable(after.memory.difficulty));
    q.addBindValue(bindable(after.memory.reps));
    q.addBindValue(bindable(after.memory.lapses));
    q.addBindValue(bindable(iso(after.memory.lastReview)));
    q.addBindValue(bindable(after.id));
    q.exec();
    QSqlQuery r(QSqlDatabase::database(m_connection));
    r.prepare(QStringLiteral("INSERT INTO reviews (card_id, rating, state, reviewed, elapsed_days) VALUES (?,?,?,?,?)"));
    r.addBindValue(bindable(after.id));
    r.addBindValue(bindable(int(rating)));
    r.addBindValue(bindable(int(before.memory.state)));
    r.addBindValue(bindable(iso(now)));
    r.addBindValue(bindable(before.memory.lastReview.isValid() ? double(before.memory.lastReview.secsTo(now)) / 86400.0 : 0.0));
    r.exec();
}

void WordLog::setSuspended(int cardId, bool on)
{
    if (!isOpen()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE cards SET suspended=? WHERE id=?"));
    q.addBindValue(bindable(on ? 1 : 0));
    q.addBindValue(bindable(cardId));
    q.exec();
}

void WordLog::resetCards(int wordId)
{
    if (!isOpen()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM cards WHERE word_id=?"));
    q.addBindValue(bindable(wordId));
    q.exec();
}

int WordLog::reviewCount() const
{
    if (!isOpen()) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM reviews")) && q.next() ? q.value(0).toInt() : 0;
}

bool WordLog::exportTsv(const QString& path, int bookId, QString* error) const
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    QTextStream ts(&f);
    ts.setEncoding(QStringConverter::Utf8);
    auto clean = [](QString s) {
        s.replace(QLatin1Char('\t'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' ')).replace(QLatin1Char('\r'), QLatin1Char(' '));
        return s.trimmed();
    };
    // Anki reads these header lines: tab-separated, plain text, the column names.
    ts << "#separator:tab\n#html:false\n";
    ts << "#columns:Word\tAs Read\tMeaning\tOther Meanings\tPart of Speech\tDefinition\tSentence\tSentence Meaning\tBook\tPage\tAdded\n";
    for (const WordEntry& w : words(bookId)) {
        ts << clean(w.headword()) << '\t' << clean(w.text) << '\t' << clean(w.translation) << '\t' << clean(w.alternatives.join(QStringLiteral(", ")))
           << '\t' << clean(w.partOfSpeech) << '\t' << clean(w.definition) << '\t' << clean(w.sentence) << '\t' << clean(w.sentenceTranslation)
           << '\t' << clean(w.bookTitle) << '\t' << clean(w.pageLabel) << '\t' << w.added.toLocalTime().date().toString(Qt::ISODate) << '\n';
    }
    ts.flush();
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    return true;
}

QString sentenceWithWordHtml(const QString& sentence, const QStringList& forms)
{
    const QString s = sentence.simplified();
    QList<QPair<int, int>> hits;
    for (const QString& form : forms) {
        const QString f = form.simplified();
        if (f.isEmpty()) continue;
        // The whole word only ("casa", not inside "casada"), any capitals.
        const QRegularExpression re(QStringLiteral("(?<!\\w)%1(?!\\w)").arg(QRegularExpression::escape(f)),
                                    QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        QRegularExpressionMatchIterator it = re.globalMatch(s);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            hits << qMakePair(int(m.capturedStart()), int(m.capturedEnd()));
        }
        if (!hits.isEmpty()) break;   // the word as read first; its dictionary form only when that isn't there
    }
    std::sort(hits.begin(), hits.end());
    QString out;
    int at = 0;
    for (const auto& [a, b] : std::as_const(hits)) {
        if (a < at) continue;
        out += s.mid(at, a - at).toHtmlEscaped() + QStringLiteral("<b>") + s.mid(a, b - a).toHtmlEscaped() + QStringLiteral("</b>");
        at = b;
    }
    return out + s.mid(at).toHtmlEscaped();
}

}  // namespace core
