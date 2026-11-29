#include "Sync.h"

#include "Importer.h"
#include "Library.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace core::sync {

namespace {

constexpr int kFormat = 1;
const QChar kSep(0x1f);   // between the parts of a key ("es" + kSep + "tener")
const QLatin1String kNow("strftime('%Y-%m-%dT%H:%M:%fZ','now')");
const QLatin1String kTracking("(SELECT applying FROM sync_state WHERE id=1)=0");

// The same format SQLite's kNow gives ("2026-11-28T05:45:34.123Z"): change times compare as text.
QString stamp(const QDateTime& t = QDateTime::currentDateTimeUtc())
{
    return t.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"));
}

// SQLite's lower(): ASCII letters only, so keys made in C++ and in SQL agree.
QString asciiLower(const QString& s)
{
    QString out = s;
    for (QChar& c : out)
        if (c.unicode() >= 'A' && c.unicode() <= 'Z') c = QChar(c.unicode() + 32);
    return out;
}

QString key(const QStringList& parts) { return parts.join(kSep); }

// The columns copied as they are, per kind of record (the key and the links to other records are handled apart).
const QStringList kBookCols{"identifier", "title", "author", "language", "added", "last_opened", "finished"};
const QStringList kPositionCols{"spine", "offset", "cfi", "progress", "updated", "page_label", "page_count"};
const QStringList kAnnotationCols{"kind", "spine", "sel_start", "sel_end", "cfi", "text", "color", "note", "page_label",
                                  "chapter", "created", "modified"};
const QStringList kWordCols{"text", "lemma", "passage", "translation", "alternatives", "part_of_speech", "definition",
                            "sentence", "sentence_translation", "note", "user_note", "edited", "starred", "book_title",
                            "spine", "sel_start", "sel_end", "cfi", "page_label", "chapter", "lookups", "added",
                            "last_seen", "meaning_language"};
const QStringList kCardCols{"state", "step", "due", "stability", "difficulty", "reps", "lapses", "last_review", "suspended"};
const QStringList kReviewCols{"rating", "state", "reviewed", "elapsed_days"};
const QStringList kTranslationCols{"provider", "json", "created"};

QString columns(const QStringList& cols, const QString& prefix = QString())
{
    QStringList out;
    for (const QString& c : cols) out << prefix + c;
    return out.join(QStringLiteral(", "));
}

QString assignments(const QStringList& cols)
{
    QStringList out;
    for (const QString& c : cols) out << c + QStringLiteral("=?");
    return out.join(QStringLiteral(", "));
}

QString marks(int n)
{
    QStringList out;
    for (int i = 0; i < n; ++i) out << QStringLiteral("?");
    return out.join(QStringLiteral(","));
}

void putColumns(QJsonObject& o, const QSqlQuery& q, const QStringList& cols, int first)
{
    for (int i = 0; i < int(cols.size()); ++i) {
        const QVariant v = q.value(first + i);
        o[cols[i]] = v.isNull() ? QJsonValue() : QJsonValue::fromVariant(v);
    }
}

void bindColumns(QSqlQuery& s, const QJsonObject& o, const QStringList& cols)
{
    for (const QString& c : cols) {
        const QJsonValue v = o.value(c);
        if (v.isNull() || v.isUndefined()) s.addBindValue(QVariant());
        else if (v.isDouble()) {
            const double d = v.toDouble();
            if (d == double(qint64(d))) s.addBindValue(qint64(d));
            else s.addBindValue(d);
        } else if (v.isBool()) s.addBindValue(v.toBool() ? 1 : 0);
        else s.addBindValue(v.toString());
    }
}

bool hasColumn(QSqlDatabase& db, const QString& table, const QString& column)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table))) return false;
    while (q.next())
        if (q.value(1).toString() == column) return true;
    return false;
}

}  // namespace

void MergeResult::add(const MergeResult& other)
{
    if (!other.ok) {
        ok = false;
        error = other.error;
    }
    from += other.from;
    added += other.added;
    updated += other.updated;
    removed += other.removed;
    booksChanged += other.booksChanged;
    settingsChanged = settingsChanged || other.settingsChanged;
}

bool installSchema(QSqlDatabase& db, QString* error)
{
    QSqlQuery q(db);
    auto run = [&](const QString& sql) {
        if (q.exec(sql)) return true;
        if (error) *error = q.lastError().text();
        return false;
    };
    const QStringList tracked{"books", "positions", "annotations", "words", "cards", "collections", "collection_books",
                              "appearance_layers", "translation_cache"};
    for (const QString& t : tracked)
        if (!hasColumn(db, t, QStringLiteral("sync_modified")) &&
            !run(QStringLiteral("ALTER TABLE %1 ADD COLUMN sync_modified TEXT NOT NULL DEFAULT ''").arg(t)))
            return false;
    // Who read a book last, when it was another device (its id); empty: this device.
    if (!hasColumn(db, QStringLiteral("positions"), QStringLiteral("sync_device")) &&
        !run(QStringLiteral("ALTER TABLE positions ADD COLUMN sync_device TEXT NOT NULL DEFAULT ''")))
        return false;
    // Highlights and reviews have no natural key: each gets a random id, once.
    for (const QString& t : {QStringLiteral("annotations"), QStringLiteral("reviews")}) {
        if (!hasColumn(db, t, QStringLiteral("uid")) && !run(QStringLiteral("ALTER TABLE %1 ADD COLUMN uid TEXT").arg(t))) return false;
        if (!run(QStringLiteral("UPDATE %1 SET uid=lower(hex(randomblob(16))) WHERE uid IS NULL").arg(t))) return false;
        if (!run(QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS %1_uid ON %1(uid)").arg(t))) return false;
    }
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_state (id INTEGER PRIMARY KEY CHECK (id=1), applying INTEGER NOT NULL DEFAULT 0,"
                            " device_id TEXT NOT NULL, device_name TEXT NOT NULL DEFAULT '', platform TEXT NOT NULL DEFAULT '')")))
        return false;
    if (!run(QStringLiteral("INSERT OR IGNORE INTO sync_state (id, device_id) VALUES (1, lower(hex(randomblob(16))))"))) return false;
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_tombstones (kind TEXT NOT NULL, key TEXT NOT NULL, deleted TEXT NOT NULL,"
                            " PRIMARY KEY (kind, key))")))
        return false;
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_settings (key TEXT PRIMARY KEY, value TEXT NOT NULL, sync_modified TEXT NOT NULL DEFAULT '')")))
        return false;
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_devices (device_id TEXT PRIMARY KEY, name TEXT NOT NULL DEFAULT '',"
                            " platform TEXT NOT NULL DEFAULT '', written TEXT NOT NULL DEFAULT '', merged TEXT NOT NULL DEFAULT '')")))
        return false;
    // The other devices' reading time (each device's own log, replaced at each merge; the statistics add both).
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS reading_log_remote (device TEXT NOT NULL,"
                            " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, day TEXT NOT NULL,"
                            " seconds INTEGER NOT NULL DEFAULT 0, pages INTEGER NOT NULL DEFAULT 0, chars INTEGER NOT NULL DEFAULT 0,"
                            " PRIMARY KEY (device, book_id, day))")))
        return false;

    // What the library held before sync: its own times, so an older copy elsewhere doesn't win over it.
    auto from = [](const QString& column) {
        return QStringLiteral("COALESCE(strftime('%Y-%m-%dT%H:%M:%fZ', NULLIF(%1, '')), '')").arg(column);
    };
    const QList<QPair<QString, QString>> firstTimes{
        {"books", from("COALESCE(NULLIF(last_opened, ''), added)")}, {"positions", from("updated")},
        {"annotations", from("modified")}, {"words", from("last_seen")}, {"cards", from("last_review")},
        {"collections", from("created")}, {"translation_cache", from("created")}};
    for (const auto& [table, value] : firstTimes)
        if (!run(QStringLiteral("UPDATE %1 SET sync_modified=%2 WHERE sync_modified=''").arg(table, value))) return false;

    // Change times: every insert and update, except while a merge applies another device's records.
    QStringList withSettings = tracked;
    withSettings << QStringLiteral("sync_settings");
    for (const QString& t : withSettings) {
        const QString extra = t == QLatin1String("positions") ? QStringLiteral(", sync_device=''") : QString();
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS sync_ins_%1 AFTER INSERT ON %1 WHEN %2 BEGIN "
                                "UPDATE %1 SET sync_modified=%3%4 WHERE rowid=NEW.rowid; END")
                     .arg(t, kTracking, kNow, extra)))
            return false;
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS sync_upd_%1 AFTER UPDATE ON %1 WHEN %2 AND NEW.sync_modified IS OLD.sync_modified BEGIN "
                                "UPDATE %1 SET sync_modified=%3%4 WHERE rowid=NEW.rowid; END")
                     .arg(t, kTracking, kNow, extra)))
            return false;
    }
    for (const QString& t : {QStringLiteral("annotations"), QStringLiteral("reviews")})
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS sync_uid_%1 AFTER INSERT ON %1 WHEN NEW.uid IS NULL BEGIN "
                                "UPDATE %1 SET uid=lower(hex(randomblob(16))) WHERE rowid=NEW.rowid; END").arg(t)))
            return false;

    // Tombstones: what was deleted here, so the other devices delete it too.
    const QString put = QStringLiteral("INSERT OR REPLACE INTO sync_tombstones (kind, key, deleted) ");
    const QList<QPair<QString, QString>> tombstones{
        {"sync_del_books", QStringLiteral("AFTER DELETE ON books WHEN %1 AND OLD.content_hash<>'' BEGIN %2 VALUES ('book', OLD.content_hash, %3); END")},
        {"sync_del_annotations", QStringLiteral("AFTER DELETE ON annotations WHEN %1 AND OLD.uid IS NOT NULL BEGIN %2 VALUES ('annotation', OLD.uid, %3); END")},
        {"sync_del_words", QStringLiteral("AFTER DELETE ON words WHEN %1 BEGIN %2 VALUES ('word', OLD.language || char(31) || OLD.word_key, %3); END")},
        // A word given another dictionary form: its old key goes away on the other devices.
        {"sync_rekey_words", QStringLiteral("AFTER UPDATE OF language, word_key ON words WHEN %1 AND (OLD.language<>NEW.language OR OLD.word_key<>NEW.word_key) "
                                            "BEGIN %2 VALUES ('word', OLD.language || char(31) || OLD.word_key, %3); END")},
        {"sync_del_cards", QStringLiteral("AFTER DELETE ON cards WHEN %1 BEGIN %2 SELECT 'card', w.language || char(31) || w.word_key || char(31) || OLD.direction, %3 "
                                          "FROM words w WHERE w.id=OLD.word_id; END")},
        {"sync_del_collections", QStringLiteral("AFTER DELETE ON collections WHEN %1 BEGIN %2 VALUES ('collection', lower(OLD.name), %3); END")},
        {"sync_rename_collections", QStringLiteral("AFTER UPDATE OF name ON collections WHEN %1 AND lower(OLD.name)<>lower(NEW.name) "
                                                   "BEGIN %2 VALUES ('collection', lower(OLD.name), %3); END")},
        {"sync_del_collection_books", QStringLiteral("AFTER DELETE ON collection_books WHEN %1 BEGIN %2 SELECT 'member', lower(c.name) || char(31) || b.content_hash, %3 "
                                                     "FROM collections c, books b WHERE c.id=OLD.collection_id AND b.id=OLD.book_id AND b.content_hash<>''; END")},
        {"sync_del_appearance_layers", QStringLiteral("AFTER DELETE ON appearance_layers WHEN %1 BEGIN %2 SELECT 'appearance', k, %3 FROM (SELECT CASE "
                                                      "WHEN OLD.scope LIKE 'book:%' THEN (SELECT 'book:' || content_hash FROM books "
                                                      "WHERE id=CAST(substr(OLD.scope, 6) AS INTEGER) AND content_hash<>'') ELSE OLD.scope END AS k) "
                                                      "WHERE k IS NOT NULL; END")},
        {"sync_del_sync_settings", QStringLiteral("AFTER DELETE ON sync_settings WHEN %1 BEGIN %2 VALUES ('setting', OLD.key, %3); END")}};
    for (const auto& [name, body] : tombstones)
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS %1 ").arg(name) + body.arg(kTracking, put, kNow))) return false;
    return true;
}

void resetApplying(QSqlDatabase& db)
{
    QSqlQuery q(db);
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0 WHERE applying<>0"));
}

SyncEngine::SyncEngine(Library* library) : m_connection(library ? library->connectionName() : QString()) {}

bool SyncEngine::isReady() const
{
    if (m_connection.isEmpty()) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection, false);
    return db.isOpen() && db.tables().contains(QStringLiteral("sync_state"));
}

QString SyncEngine::deviceId() const { return device().id; }

DeviceInfo SyncEngine::device() const
{
    DeviceInfo d;
    if (!isReady()) return d;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT device_id, device_name, platform FROM sync_state WHERE id=1")) && q.next()) {
        d.id = q.value(0).toString();
        d.name = q.value(1).toString();
        d.platform = q.value(2).toString();
    }
    return d;
}

void SyncEngine::setDevice(const QString& name, const QString& platform)
{
    if (!isReady()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE sync_state SET device_name=?, platform=? WHERE id=1"));
    q.addBindValue(name);
    q.addBindValue(platform);
    q.exec();
}

QString SyncEngine::fileName() const { return QStringLiteral("device-%1.bgsync").arg(deviceId()); }

bool SyncEngine::isDeviceFile(const QString& name)
{
    return name.startsWith(QLatin1String("device-")) && name.endsWith(QLatin1String(".bgsync")) && name.size() > 14;
}

QString SyncEngine::deviceIdOf(const QString& fileName)
{
    return isDeviceFile(fileName) ? fileName.mid(7, fileName.size() - 14) : QString();
}

QByteArray SyncEngine::exportState(QString* contentHash) const
{
    if (!isReady()) return {};
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    const DeviceInfo me = device();
    QJsonObject root;
    root[QStringLiteral("format")] = kFormat;
    root[QStringLiteral("app")] = QStringLiteral("Biblioglot");
    root[QStringLiteral("device")] = QJsonObject{{"id", me.id}, {"name", me.name}, {"platform", me.platform}};
    root[QStringLiteral("written")] = stamp();

    QHash<int, QString> hashOf;   // book id -> fingerprint (books without one don't sync, nor what belongs to them)
    QJsonArray books;
    if (q.exec(QStringLiteral("SELECT id, path, content_hash, sync_modified, %1 FROM books WHERE content_hash<>''").arg(columns(kBookCols)))) {
        while (q.next()) {
            hashOf.insert(q.value(0).toInt(), q.value(2).toString());
            QJsonObject o;
            o[QStringLiteral("hash")] = q.value(2).toString();
            o[QStringLiteral("ext")] = QFileInfo(q.value(1).toString()).suffix().toLower();
            o[QStringLiteral("m")] = q.value(3).toString();
            putColumns(o, q, kBookCols, 4);
            books.append(o);
        }
    }
    root[QStringLiteral("books")] = books;

    QJsonArray positions;
    if (q.exec(QStringLiteral("SELECT book_id, sync_modified, sync_device, %1 FROM positions").arg(columns(kPositionCols)))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(0).toInt());
            if (hash.isEmpty()) continue;
            QJsonObject o;
            o[QStringLiteral("book")] = hash;
            o[QStringLiteral("m")] = q.value(1).toString();
            const QString by = q.value(2).toString();
            o[QStringLiteral("by")] = by.isEmpty() ? me.id : by;
            putColumns(o, q, kPositionCols, 3);
            positions.append(o);
        }
    }
    root[QStringLiteral("positions")] = positions;

    QJsonArray annotations;
    if (q.exec(QStringLiteral("SELECT book_id, uid, sync_modified, %1 FROM annotations").arg(columns(kAnnotationCols)))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(0).toInt());
            if (hash.isEmpty() || q.value(1).toString().isEmpty()) continue;
            QJsonObject o;
            o[QStringLiteral("book")] = hash;
            o[QStringLiteral("uid")] = q.value(1).toString();
            o[QStringLiteral("m")] = q.value(2).toString();
            putColumns(o, q, kAnnotationCols, 3);
            annotations.append(o);
        }
    }
    root[QStringLiteral("annotations")] = annotations;

    QJsonArray words;
    if (q.exec(QStringLiteral("SELECT COALESCE(book_id, 0), language, word_key, sync_modified, %1 FROM words").arg(columns(kWordCols)))) {
        while (q.next()) {
            QJsonObject o;
            o[QStringLiteral("book")] = hashOf.value(q.value(0).toInt());
            o[QStringLiteral("language")] = q.value(1).toString();
            o[QStringLiteral("key")] = q.value(2).toString();
            o[QStringLiteral("m")] = q.value(3).toString();
            putColumns(o, q, kWordCols, 4);
            words.append(o);
        }
    }
    root[QStringLiteral("words")] = words;

    QJsonArray cards;
    if (q.exec(QStringLiteral("SELECT w.language, w.word_key, c.direction, c.sync_modified, %1 FROM cards c JOIN words w ON w.id=c.word_id")
                   .arg(columns(kCardCols, QStringLiteral("c."))))) {
        while (q.next()) {
            QJsonObject o;
            o[QStringLiteral("language")] = q.value(0).toString();
            o[QStringLiteral("key")] = q.value(1).toString();
            o[QStringLiteral("direction")] = q.value(2).toString();
            o[QStringLiteral("m")] = q.value(3).toString();
            putColumns(o, q, kCardCols, 4);
            cards.append(o);
        }
    }
    root[QStringLiteral("cards")] = cards;

    QJsonArray reviews;
    if (q.exec(QStringLiteral("SELECT r.uid, w.language, w.word_key, c.direction, %1 FROM reviews r JOIN cards c ON c.id=r.card_id "
                              "JOIN words w ON w.id=c.word_id")
                   .arg(columns(kReviewCols, QStringLiteral("r."))))) {
        while (q.next()) {
            if (q.value(0).toString().isEmpty()) continue;
            QJsonObject o;
            o[QStringLiteral("uid")] = q.value(0).toString();
            o[QStringLiteral("language")] = q.value(1).toString();
            o[QStringLiteral("key")] = q.value(2).toString();
            o[QStringLiteral("direction")] = q.value(3).toString();
            putColumns(o, q, kReviewCols, 4);
            reviews.append(o);
        }
    }
    root[QStringLiteral("reviews")] = reviews;

    QJsonArray collections;
    if (q.exec(QStringLiteral("SELECT name, created, sync_modified FROM collections"))) {
        while (q.next())
            collections.append(QJsonObject{{"name", q.value(0).toString()}, {"created", q.value(1).toString()}, {"m", q.value(2).toString()}});
    }
    root[QStringLiteral("collections")] = collections;

    QJsonArray members;
    if (q.exec(QStringLiteral("SELECT c.name, m.book_id, m.sync_modified FROM collection_books m JOIN collections c ON c.id=m.collection_id"))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(1).toInt());
            if (hash.isEmpty()) continue;
            members.append(QJsonObject{{"collection", q.value(0).toString()}, {"book", hash}, {"m", q.value(2).toString()}});
        }
    }
    root[QStringLiteral("members")] = members;

    QJsonArray appearance;
    if (q.exec(QStringLiteral("SELECT scope, json, sync_modified FROM appearance_layers"))) {
        while (q.next()) {
            QString scope = q.value(0).toString();
            if (scope.startsWith(QLatin1String("book:"))) {
                const QString hash = hashOf.value(scope.mid(5).toInt());
                if (hash.isEmpty()) continue;
                scope = QStringLiteral("book:") + hash;
            }
            appearance.append(QJsonObject{{"scope", scope}, {"json", q.value(1).toString()}, {"m", q.value(2).toString()}});
        }
    }
    root[QStringLiteral("appearance")] = appearance;

    QJsonArray translations;
    if (q.exec(QStringLiteral("SELECT key, sync_modified, %1 FROM translation_cache").arg(columns(kTranslationCols)))) {
        while (q.next()) {
            QJsonObject o{{"key", q.value(0).toString()}, {"m", q.value(1).toString()}};
            putColumns(o, q, kTranslationCols, 2);
            translations.append(o);
        }
    }
    root[QStringLiteral("translations")] = translations;

    QJsonArray settings;
    if (q.exec(QStringLiteral("SELECT key, value, sync_modified FROM sync_settings"))) {
        while (q.next())
            settings.append(QJsonObject{{"key", q.value(0).toString()}, {"value", q.value(1).toString()}, {"m", q.value(2).toString()}});
    }
    root[QStringLiteral("settings")] = settings;

    QJsonArray log;   // this device's own reading time only
    if (q.exec(QStringLiteral("SELECT book_id, day, seconds, pages, chars FROM reading_log"))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(0).toInt());
            if (hash.isEmpty()) continue;
            log.append(QJsonObject{{"book", hash}, {"day", q.value(1).toString()}, {"seconds", q.value(2).toInt()},
                                   {"pages", q.value(3).toInt()}, {"chars", q.value(4).toDouble()}});
        }
    }
    root[QStringLiteral("readingLog")] = log;

    QJsonArray tombstones;
    if (q.exec(QStringLiteral("SELECT kind, key, deleted FROM sync_tombstones"))) {
        while (q.next())
            tombstones.append(QJsonObject{{"kind", q.value(0).toString()}, {"key", q.value(1).toString()}, {"deleted", q.value(2).toString()}});
    }
    root[QStringLiteral("tombstones")] = tombstones;

    if (contentHash) {
        QJsonObject content = root;
        content.remove(QStringLiteral("written"));
        *contentHash = QString::fromLatin1(
            QCryptographicHash::hash(QJsonDocument(content).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256).toHex());
    }
    return qCompress(QJsonDocument(root).toJson(QJsonDocument::Compact), 9);
}

MergeResult SyncEngine::merge(const QByteArray& file)
{
    MergeResult r;
    auto fail = [&r](const QString& e) {
        r.ok = false;
        r.error = e;
        return r;
    };
    if (!isReady()) return fail(QStringLiteral("The library isn't open."));
    const QByteArray raw = file.size() > 4 ? qUncompress(file) : QByteArray();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (raw.isEmpty() || pe.error != QJsonParseError::NoError || !doc.isObject()) return fail(QStringLiteral("It isn't a sync file."));
    const QJsonObject root = doc.object();
    const int format = root.value(QStringLiteral("format")).toInt();
    if (format > kFormat) return fail(QStringLiteral("It was made by a newer version of the app: update this one."));
    if (format < 1) return fail(QStringLiteral("It isn't a sync file."));
    const QJsonObject dev = root.value(QStringLiteral("device")).toObject();
    DeviceInfo from;
    from.id = dev.value(QStringLiteral("id")).toString();
    from.name = dev.value(QStringLiteral("name")).toString();
    from.platform = dev.value(QStringLiteral("platform")).toString();
    from.written = QDateTime::fromString(root.value(QStringLiteral("written")).toString(), Qt::ISODateWithMs);
    const QString me = deviceId();
    if (from.id.isEmpty()) return fail(QStringLiteral("It isn't a sync file."));
    if (from.id == me) return fail(QStringLiteral("It is this device's own file."));

    QSqlDatabase db = QSqlDatabase::database(m_connection);
    if (!db.transaction()) return fail(db.lastError().text());
    QString sqlError;
    // One statement: prepare, bind, run. Returns false (and keeps the first error) when it fails.
    auto exec = [&](QSqlQuery& s, const QString& sql, const QVariantList& binds) {
        s.prepare(sql);
        for (const QVariant& v : binds) s.addBindValue(v);
        if (s.exec()) return true;
        if (sqlError.isEmpty()) sqlError = s.lastError().text();
        return false;
    };
    QSqlQuery q(db), s(db);
    q.exec(QStringLiteral("UPDATE sync_state SET applying=1 WHERE id=1"));

    QHash<QString, int> bookIds;   // fingerprint -> book id here
    if (q.exec(QStringLiteral("SELECT id, content_hash FROM books WHERE content_hash<>'' ORDER BY id DESC")))
        while (q.next()) bookIds.insert(q.value(1).toString(), q.value(0).toInt());   // the oldest row wins a tie
    QHash<QString, QString> tombs;   // kind + key -> deleted
    if (q.exec(QStringLiteral("SELECT kind, key, deleted FROM sync_tombstones")))
        while (q.next()) tombs.insert(key({q.value(0).toString(), q.value(1).toString()}), q.value(2).toString());
    auto keepTomb = [&](const QString& kind, const QString& k, const QString& deleted) {
        const QString tk = key({kind, k});
        if (tombs.value(tk) >= deleted) return;
        tombs.insert(tk, deleted);
        exec(s, QStringLiteral("INSERT INTO sync_tombstones (kind, key, deleted) VALUES (?,?,?) "
                               "ON CONFLICT(kind, key) DO UPDATE SET deleted=excluded.deleted"),
             {kind, k, deleted});
    };
    // The local row for a record: its id and change time. False when there is none.
    auto find = [&](const QString& sql, const QVariantList& binds, QVariant* id, QString* modified) {
        QSqlQuery f(db);
        f.prepare(sql);
        for (const QVariant& v : binds) f.addBindValue(v);
        if (!f.exec() || !f.next()) return false;
        if (id) *id = f.value(0);
        if (modified) *modified = f.value(1).toString();
        return true;
    };
    // What to do with a record from the other device: 0 nothing, 1 add it, 2 replace this one.
    auto decide = [&](bool exists, const QString& localModified, const QString& remoteModified, const QString& kind, const QString& k) {
        if (exists) return remoteModified > localModified ? 2 : 0;
        const QString t = tombs.value(key({kind, k}));
        return !t.isEmpty() && t >= remoteModified ? 0 : 1;
    };
    auto appearanceScope = [&](const QString& scope) {   // "book:<fingerprint>" -> "book:<id here>"; empty: book unknown
        if (!scope.startsWith(QLatin1String("book:"))) return scope;
        const int id = bookIds.value(scope.mid(5));
        return id ? QStringLiteral("book:%1").arg(id) : QString();
    };
    auto obj = [&](const char* name) { return root.value(QLatin1String(name)).toArray(); };

    // 1. Deletions made there: a record here goes when it is older than its deletion.
    for (const QJsonValue& v : obj("tombstones")) {
        const QJsonObject t = v.toObject();
        const QString kind = t.value(QStringLiteral("kind")).toString(), k = t.value(QStringLiteral("key")).toString();
        const QString deleted = t.value(QStringLiteral("deleted")).toString();
        if (kind.isEmpty() || k.isEmpty() || deleted.isEmpty()) continue;
        const QStringList part = k.split(kSep);
        QVariant id;
        QString modified;
        bool gone = false;
        if (kind == QLatin1String("book")) {
            const int bid = bookIds.value(k);
            if (bid && find(QStringLiteral("SELECT id, sync_modified FROM books WHERE id=?"), {bid}, &id, &modified) && modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM books WHERE id=?"), {bid});
                exec(s, QStringLiteral("DELETE FROM appearance_layers WHERE scope=?"), {QStringLiteral("book:%1").arg(bid)});
                bookIds.remove(k);
                r.booksChanged.insert(k);
                gone = true;
            }
        } else if (kind == QLatin1String("annotation")) {
            QSqlQuery f(db);
            f.prepare(QStringLiteral("SELECT a.id, a.sync_modified, b.content_hash FROM annotations a JOIN books b ON b.id=a.book_id WHERE a.uid=?"));
            f.addBindValue(k);
            if (f.exec() && f.next() && f.value(1).toString() < deleted) {
                exec(s, QStringLiteral("DELETE FROM annotations WHERE id=?"), {f.value(0)});
                r.booksChanged.insert(f.value(2).toString());
                gone = true;
            }
        } else if (kind == QLatin1String("word") && part.size() == 2) {
            if (find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {part[0], part[1]}, &id, &modified) &&
                modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM words WHERE id=?"), {id});
                gone = true;
            }
        } else if (kind == QLatin1String("card") && part.size() == 3) {
            if (find(QStringLiteral("SELECT c.id, c.sync_modified FROM cards c JOIN words w ON w.id=c.word_id "
                                    "WHERE w.language=? AND w.word_key=? AND c.direction=?"),
                     {part[0], part[1], part[2]}, &id, &modified) &&
                modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM cards WHERE id=?"), {id});
                gone = true;
            }
        } else if (kind == QLatin1String("collection")) {
            if (find(QStringLiteral("SELECT id, sync_modified FROM collections WHERE lower(name)=?"), {k}, &id, &modified) && modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM collections WHERE id=?"), {id});
                gone = true;
            }
        } else if (kind == QLatin1String("member") && part.size() == 2) {
            if (find(QStringLiteral("SELECT m.rowid, m.sync_modified FROM collection_books m JOIN collections c ON c.id=m.collection_id "
                                    "JOIN books b ON b.id=m.book_id WHERE lower(c.name)=? AND b.content_hash=?"),
                     {part[0], part[1]}, &id, &modified) &&
                modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM collection_books WHERE rowid=?"), {id});
                gone = true;
            }
        } else if (kind == QLatin1String("appearance")) {
            const QString scope = appearanceScope(k);
            if (!scope.isEmpty() && find(QStringLiteral("SELECT scope, sync_modified FROM appearance_layers WHERE scope=?"), {scope}, &id, &modified) &&
                modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM appearance_layers WHERE scope=?"), {scope});
                gone = true;
            }
        } else if (kind == QLatin1String("setting")) {
            if (find(QStringLiteral("SELECT key, sync_modified FROM sync_settings WHERE key=?"), {k}, &id, &modified) && modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM sync_settings WHERE key=?"), {k});
                r.settingsChanged = true;
                gone = true;
            }
        }
        if (gone) ++r.removed;
        keepTomb(kind, k, deleted);
    }

    auto count = [&r](int action) {
        if (action == 1) ++r.added;
        else if (action == 2) ++r.updated;
    };

    // 2. Books (a book only known there gets a row with no file yet: "sync:<fingerprint>.<ext>").
    for (const QJsonValue& v : obj("books")) {
        const QJsonObject o = v.toObject();
        const QString hash = o.value(QStringLiteral("hash")).toString(), m = o.value(QStringLiteral("m")).toString();
        if (hash.isEmpty()) continue;
        QVariant id;
        QString modified;
        const int bid = bookIds.value(hash);
        const bool exists = bid && find(QStringLiteral("SELECT id, sync_modified FROM books WHERE id=?"), {bid}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("book"), hash);
        if (action == 1) {
            const QString ext = o.value(QStringLiteral("ext")).toString();
            QSqlQuery ins(db);
            ins.prepare(QStringLiteral("INSERT INTO books (path, content_hash, sync_modified, %1) VALUES (?,?,?,%2)")
                            .arg(columns(kBookCols), marks(int(kBookCols.size()))));
            ins.addBindValue(QStringLiteral("sync:") + hash + (ext.isEmpty() ? QString() : QLatin1Char('.') + ext));
            ins.addBindValue(hash);
            ins.addBindValue(m);
            bindColumns(ins, o, kBookCols);
            if (ins.exec()) bookIds.insert(hash, ins.lastInsertId().toInt());
            else if (sqlError.isEmpty()) sqlError = ins.lastError().text();
        } else if (action == 2) {
            QSqlQuery up(db);
            up.prepare(QStringLiteral("UPDATE books SET %1, sync_modified=? WHERE id=?").arg(assignments(kBookCols)));
            bindColumns(up, o, kBookCols);
            up.addBindValue(m);
            up.addBindValue(bid);
            if (!up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
        }
        count(action);
    }

    // 3. Collections, then which books are in them.
    for (const QJsonValue& v : obj("collections")) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("name")).toString(), m = o.value(QStringLiteral("m")).toString();
        if (name.trimmed().isEmpty()) continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM collections WHERE lower(name)=?"), {asciiLower(name)}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("collection"), asciiLower(name));
        if (action == 1)
            exec(s, QStringLiteral("INSERT INTO collections (name, created, sync_modified) VALUES (?,?,?)"),
                 {name, o.value(QStringLiteral("created")).toString(), m});
        else if (action == 2)
            exec(s, QStringLiteral("UPDATE collections SET name=?, created=?, sync_modified=? WHERE id=?"),
                 {name, o.value(QStringLiteral("created")).toString(), m, id});
        count(action);
    }
    for (const QJsonValue& v : obj("members")) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("collection")).toString(), hash = o.value(QStringLiteral("book")).toString();
        const QString m = o.value(QStringLiteral("m")).toString();
        const int bid = bookIds.value(hash);
        QVariant cid;
        if (!bid || !find(QStringLiteral("SELECT id, sync_modified FROM collections WHERE lower(name)=?"), {asciiLower(name)}, &cid, nullptr)) continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT rowid, sync_modified FROM collection_books WHERE collection_id=? AND book_id=?"), {cid, bid}, &id,
                                 &modified);
        const int action = decide(exists, modified, m, QStringLiteral("member"), key({asciiLower(name), hash}));
        if (action == 1)
            exec(s, QStringLiteral("INSERT OR IGNORE INTO collection_books (collection_id, book_id, sync_modified) VALUES (?,?,?)"), {cid, bid, m});
        if (action == 1) ++r.added;   // an existing membership has nothing to replace
    }

    // 4. Where each book was read last.
    for (const QJsonValue& v : obj("positions")) {
        const QJsonObject o = v.toObject();
        const QString hash = o.value(QStringLiteral("book")).toString(), m = o.value(QStringLiteral("m")).toString();
        const int bid = bookIds.value(hash);
        if (!bid) continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT book_id, sync_modified FROM positions WHERE book_id=?"), {bid}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("position"), hash);
        if (action) {
            const QString by = o.value(QStringLiteral("by")).toString();
            QSqlQuery up(db);
            up.prepare(QStringLiteral("INSERT INTO positions (book_id, sync_modified, sync_device, %1) VALUES (?,?,?,%2) ON CONFLICT(book_id) DO UPDATE SET "
                                      "sync_modified=excluded.sync_modified, sync_device=excluded.sync_device, %3")
                           .arg(columns(kPositionCols), marks(int(kPositionCols.size())), [] {
                               QStringList set;
                               for (const QString& c : kPositionCols) set << c + QStringLiteral("=excluded.") + c;
                               return set.join(QStringLiteral(", "));
                           }()));
            up.addBindValue(bid);
            up.addBindValue(m);
            up.addBindValue(by == me ? QString() : by);
            bindColumns(up, o, kPositionCols);
            if (!up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
            r.booksChanged.insert(hash);
        }
        count(action);
    }

    // 5. Highlights, notes and bookmarks.
    for (const QJsonValue& v : obj("annotations")) {
        const QJsonObject o = v.toObject();
        const QString uid = o.value(QStringLiteral("uid")).toString(), hash = o.value(QStringLiteral("book")).toString();
        const QString m = o.value(QStringLiteral("m")).toString();
        const int bid = bookIds.value(hash);
        if (uid.isEmpty() || !bid) continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM annotations WHERE uid=?"), {uid}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("annotation"), uid);
        QSqlQuery up(db);
        if (action == 1) {
            up.prepare(QStringLiteral("INSERT INTO annotations (uid, book_id, sync_modified, %1) VALUES (?,?,?,%2)")
                           .arg(columns(kAnnotationCols), marks(int(kAnnotationCols.size()))));
            up.addBindValue(uid);
            up.addBindValue(bid);
            up.addBindValue(m);
            bindColumns(up, o, kAnnotationCols);
        } else if (action == 2) {
            up.prepare(QStringLiteral("UPDATE annotations SET book_id=?, sync_modified=?, %1 WHERE id=?").arg(assignments(kAnnotationCols)));
            up.addBindValue(bid);
            up.addBindValue(m);
            bindColumns(up, o, kAnnotationCols);
            up.addBindValue(id);
        }
        if (action) {
            if (!up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
            r.booksChanged.insert(hash);
        }
        count(action);
    }

    // 6. The Word List, then each word's practice cards and their history.
    for (const QJsonValue& v : obj("words")) {
        const QJsonObject o = v.toObject();
        const QString lang = o.value(QStringLiteral("language")).toString(), k = o.value(QStringLiteral("key")).toString();
        const QString m = o.value(QStringLiteral("m")).toString();
        if (lang.isEmpty() || k.isEmpty()) continue;
        const int bid = bookIds.value(o.value(QStringLiteral("book")).toString());
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {lang, k}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("word"), key({lang, k}));
        QSqlQuery up(db);
        if (action == 1) {
            up.prepare(QStringLiteral("INSERT INTO words (language, word_key, book_id, sync_modified, %1) VALUES (?,?,?,?,%2)")
                           .arg(columns(kWordCols), marks(int(kWordCols.size()))));
            up.addBindValue(lang);
            up.addBindValue(k);
            up.addBindValue(bid ? QVariant(bid) : QVariant());
            up.addBindValue(m);
            bindColumns(up, o, kWordCols);
        } else if (action == 2) {
            up.prepare(QStringLiteral("UPDATE words SET book_id=?, sync_modified=?, %1 WHERE id=?").arg(assignments(kWordCols)));
            up.addBindValue(bid ? QVariant(bid) : QVariant());
            up.addBindValue(m);
            bindColumns(up, o, kWordCols);
            up.addBindValue(id);
        }
        if (action && !up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
        count(action);
    }
    for (const QJsonValue& v : obj("cards")) {
        const QJsonObject o = v.toObject();
        const QString lang = o.value(QStringLiteral("language")).toString(), k = o.value(QStringLiteral("key")).toString();
        const QString dir = o.value(QStringLiteral("direction")).toString(), m = o.value(QStringLiteral("m")).toString();
        QVariant wordId;
        if (dir.isEmpty() || !find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {lang, k}, &wordId, nullptr))
            continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM cards WHERE word_id=? AND direction=?"), {wordId, dir}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("card"), key({lang, k, dir}));
        QSqlQuery up(db);
        if (action == 1) {
            up.prepare(QStringLiteral("INSERT INTO cards (word_id, direction, sync_modified, %1) VALUES (?,?,?,%2)")
                           .arg(columns(kCardCols), marks(int(kCardCols.size()))));
            up.addBindValue(wordId);
            up.addBindValue(dir);
            up.addBindValue(m);
            bindColumns(up, o, kCardCols);
        } else if (action == 2) {
            up.prepare(QStringLiteral("UPDATE cards SET sync_modified=?, %1 WHERE id=?").arg(assignments(kCardCols)));
            up.addBindValue(m);
            bindColumns(up, o, kCardCols);
            up.addBindValue(id);
        }
        if (action && !up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
        count(action);
    }
    for (const QJsonValue& v : obj("reviews")) {
        const QJsonObject o = v.toObject();
        const QString uid = o.value(QStringLiteral("uid")).toString();
        if (uid.isEmpty() || find(QStringLiteral("SELECT id, uid FROM reviews WHERE uid=?"), {uid}, nullptr, nullptr)) continue;   // never change
        QVariant cardId;
        if (!find(QStringLiteral("SELECT c.id, c.sync_modified FROM cards c JOIN words w ON w.id=c.word_id "
                                 "WHERE w.language=? AND w.word_key=? AND c.direction=?"),
                  {o.value(QStringLiteral("language")).toString(), o.value(QStringLiteral("key")).toString(),
                   o.value(QStringLiteral("direction")).toString()},
                  &cardId, nullptr))
            continue;
        QSqlQuery ins(db);
        ins.prepare(QStringLiteral("INSERT INTO reviews (uid, card_id, %1) VALUES (?,?,%2)").arg(columns(kReviewCols), marks(int(kReviewCols.size()))));
        ins.addBindValue(uid);
        ins.addBindValue(cardId);
        bindColumns(ins, o, kReviewCols);
        if (ins.exec()) ++r.added;
        else if (sqlError.isEmpty()) sqlError = ins.lastError().text();
    }

    // 7. Text and layout for a language or a book, saved translations, shared settings.
    for (const QJsonValue& v : obj("appearance")) {
        const QJsonObject o = v.toObject();
        const QString remoteScope = o.value(QStringLiteral("scope")).toString(), m = o.value(QStringLiteral("m")).toString();
        const QString scope = appearanceScope(remoteScope);
        if (scope.isEmpty()) continue;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT scope, sync_modified FROM appearance_layers WHERE scope=?"), {scope}, nullptr, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("appearance"), remoteScope);
        if (action)
            exec(s, QStringLiteral("INSERT INTO appearance_layers (scope, json, sync_modified) VALUES (?,?,?) "
                                   "ON CONFLICT(scope) DO UPDATE SET json=excluded.json, sync_modified=excluded.sync_modified"),
                 {scope, o.value(QStringLiteral("json")).toString(), m});
        count(action);
    }
    for (const QJsonValue& v : obj("translations")) {
        const QJsonObject o = v.toObject();
        const QString k = o.value(QStringLiteral("key")).toString(), m = o.value(QStringLiteral("m")).toString();
        if (k.isEmpty()) continue;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT key, sync_modified FROM translation_cache WHERE key=?"), {k}, nullptr, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("translation"), k);
        if (action) {
            QSqlQuery up(db);
            up.prepare(QStringLiteral("INSERT INTO translation_cache (key, sync_modified, %1) VALUES (?,?,%2) ON CONFLICT(key) DO UPDATE SET "
                                      "sync_modified=excluded.sync_modified, provider=excluded.provider, json=excluded.json, created=excluded.created")
                           .arg(columns(kTranslationCols), marks(int(kTranslationCols.size()))));
            up.addBindValue(k);
            up.addBindValue(m);
            bindColumns(up, o, kTranslationCols);
            if (!up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
        }
        count(action);
    }
    for (const QJsonValue& v : obj("settings")) {
        const QJsonObject o = v.toObject();
        const QString k = o.value(QStringLiteral("key")).toString(), m = o.value(QStringLiteral("m")).toString();
        if (k.isEmpty()) continue;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT key, sync_modified FROM sync_settings WHERE key=?"), {k}, nullptr, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("setting"), k);
        if (action) {
            exec(s, QStringLiteral("INSERT INTO sync_settings (key, value, sync_modified) VALUES (?,?,?) "
                                   "ON CONFLICT(key) DO UPDATE SET value=excluded.value, sync_modified=excluded.sync_modified"),
                 {k, o.value(QStringLiteral("value")).toString(), m});
            r.settingsChanged = true;
        }
        count(action);
    }

    // 8. That device's reading time, replacing what it sent before.
    exec(s, QStringLiteral("DELETE FROM reading_log_remote WHERE device=?"), {from.id});
    for (const QJsonValue& v : obj("readingLog")) {
        const QJsonObject o = v.toObject();
        const int bid = bookIds.value(o.value(QStringLiteral("book")).toString());
        const QString day = o.value(QStringLiteral("day")).toString();
        if (!bid || day.isEmpty()) continue;
        exec(s, QStringLiteral("INSERT OR REPLACE INTO reading_log_remote (device, book_id, day, seconds, pages, chars) VALUES (?,?,?,?,?,?)"),
             {from.id, bid, day, o.value(QStringLiteral("seconds")).toInt(), o.value(QStringLiteral("pages")).toInt(),
              qint64(o.value(QStringLiteral("chars")).toDouble())});
    }

    exec(s, QStringLiteral("INSERT INTO sync_devices (device_id, name, platform, written, merged) VALUES (?,?,?,?,?) ON CONFLICT(device_id) DO UPDATE SET "
                           "name=excluded.name, platform=excluded.platform, written=excluded.written, merged=excluded.merged"),
         {from.id, from.name, from.platform, root.value(QStringLiteral("written")).toString(), stamp()});
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0 WHERE id=1"));

    if (!sqlError.isEmpty()) {
        db.rollback();
        resetApplying(db);
        return fail(sqlError);
    }
    if (!db.commit()) {
        const QString e = db.lastError().text();
        db.rollback();
        resetApplying(db);
        return fail(e);
    }
    r.from << from;
    return r;
}

int SyncEngine::fillMissingHashes(int limit)
{
    if (!isReady()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    QList<QPair<int, QString>> todo;
    if (q.exec(QStringLiteral("SELECT id, path FROM books WHERE content_hash='' AND path NOT LIKE 'sync:%'")))
        while (q.next() && (limit < 0 || int(todo.size()) < limit)) todo.append({q.value(0).toInt(), q.value(1).toString()});
    int done = 0;
    for (const auto& [id, path] : todo) {
        const QByteArray hash = fileHash(path);
        if (hash.isEmpty()) continue;
        QSqlQuery u(db);
        u.prepare(QStringLiteral("UPDATE books SET content_hash=? WHERE id=?"));
        u.addBindValue(QString::fromLatin1(hash));
        u.addBindValue(id);
        if (u.exec()) ++done;
    }
    return done;
}

void SyncEngine::setSetting(const QString& key, const QJsonValue& value)
{
    if (!isReady() || key.isEmpty()) return;
    const QString text = QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact));
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO sync_settings (key, value) VALUES (?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value "
                             "WHERE sync_settings.value<>excluded.value"));
    q.addBindValue(key);
    q.addBindValue(text);
    q.exec();
}

QJsonValue SyncEngine::setting(const QString& key) const { return settings().value(key); }

QJsonObject SyncEngine::settings() const
{
    QJsonObject out;
    if (!isReady()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT key, value FROM sync_settings")))
        while (q.next()) {
            // Each value is kept as a one-item JSON array, so any JSON value (a bare string or number too) round-trips.
            const QJsonDocument d = QJsonDocument::fromJson(q.value(1).toString().toUtf8());
            if (d.isArray() && !d.array().isEmpty()) out[q.value(0).toString()] = d.array().first();
        }
    return out;
}

QList<DeviceInfo> SyncEngine::otherDevices() const
{
    QList<DeviceInfo> out;
    if (!isReady()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT device_id, name, platform, written FROM sync_devices ORDER BY written DESC")))
        while (q.next())
            out.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(),
                        QDateTime::fromString(q.value(3).toString(), Qt::ISODateWithMs)});
    return out;
}

QString SyncEngine::positionFrom(int bookId) const
{
    if (!isReady()) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT sync_device FROM positions WHERE book_id=?"));
    q.addBindValue(bookId);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

MergeResult syncWithFolder(SyncEngine& engine, const QString& folder)
{
    MergeResult total;
    QDir dir(folder);
    if (!dir.exists() && !QDir().mkpath(folder)) {
        total.ok = false;
        total.error = QStringLiteral("The folder can't be made: %1").arg(folder);
        return total;
    }
    const QString own = engine.fileName();
    for (const QString& name : dir.entryList({QStringLiteral("device-*.bgsync")}, QDir::Files, QDir::Name)) {
        if (name == own) continue;
        QFile f(dir.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        MergeResult m = engine.merge(f.readAll());
        if (!m.ok) m.error = name + QStringLiteral(": ") + m.error;
        total.add(m);
    }
    QSaveFile out(dir.filePath(own));
    if (!out.open(QIODevice::WriteOnly) || out.write(engine.exportState()) < 0 || !out.commit()) {
        total.ok = false;
        total.error = QStringLiteral("This device's file can't be written in %1.").arg(folder);
    }
    return total;
}

}  // namespace core::sync
