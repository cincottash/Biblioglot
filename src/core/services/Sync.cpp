#include "Sync.h"

#include "Importer.h"
#include "Library.h"
#include "WordLog.h"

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
#include <QUuid>
#include <QVariant>
#include <QtConcurrent/QtConcurrentRun>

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
const QStringList kBookCols{"identifier", "title", "author", "language", "added", "last_opened", "finished", "details_edited", "unread_at", "place_set_at"};
const QStringList kPositionCols{"spine", "offset", "cfi", "progress", "updated", "page_label", "page_count"};
const QStringList kAnnotationCols{"kind", "spine", "sel_start", "sel_end", "cfi", "text", "color", "note", "page_label",
                                  "chapter", "created", "modified"};
const QStringList kWordCols{"text", "lemma", "passage", "translation", "alternatives", "part_of_speech", "definition",
                            "sentence", "sentence_translation", "note", "user_note", "edited", "starred", "book_title",
                            "spine", "sel_start", "sel_end", "cfi", "page_label", "chapter", "lookups", "added",
                            "last_seen", "meaning_language", "context_checked"};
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
    held += other.held;
}

bool installGuards(QSqlDatabase& db, QString* error)
{
    QSqlQuery q(db);
    auto run = [&](const QString& sql) {
        if (q.exec(sql)) return true;
        if (error) *error = q.lastError().text();
        return false;
    };
    // The sync being applied (Undo Last Sync's group) and the device whose file it is (Recently Deleted's "by").
    for (const QString& c : {QStringLiteral("run"), QStringLiteral("merging")})
        if (!hasColumn(db, QStringLiteral("sync_state"), c) &&
            !run(QStringLiteral("ALTER TABLE sync_state ADD COLUMN %1 TEXT NOT NULL DEFAULT ''").arg(c)))
            return false;
    const QString noteCols = columns(kAnnotationCols);
    // Recently Deleted: a copy of every highlight, note and bookmark deleted, with its book's fingerprint and title.
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS annotations_trash (uid TEXT PRIMARY KEY, book_id INTEGER NOT NULL DEFAULT 0,"
                            " book_hash TEXT NOT NULL DEFAULT '', book_title TEXT NOT NULL DEFAULT '', kind INTEGER, spine INTEGER,"
                            " sel_start INTEGER, sel_end INTEGER, cfi TEXT, text TEXT, color TEXT, note TEXT, page_label TEXT, chapter TEXT,"
                            " created TEXT, modified TEXT, deleted TEXT NOT NULL, by_device TEXT NOT NULL DEFAULT '', run TEXT NOT NULL DEFAULT '')")))
        return false;
    // Undo Last Sync: each highlight's version before a sync replaced it (the first one, per sync).
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_undo (run TEXT NOT NULL, uid TEXT NOT NULL, book_id INTEGER NOT NULL DEFAULT 0,"
                            " book_hash TEXT NOT NULL DEFAULT '', kind INTEGER, spine INTEGER, sel_start INTEGER, sel_end INTEGER, cfi TEXT,"
                            " text TEXT, color TEXT, note TEXT, page_label TEXT, chapter TEXT, created TEXT, modified TEXT, PRIMARY KEY (run, uid))")))
        return false;
    // Deletions held back until the owner says Delete or Keep.
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS sync_held (kind TEXT NOT NULL, key TEXT NOT NULL, deleted TEXT NOT NULL,"
                            " device TEXT NOT NULL DEFAULT '', PRIMARY KEY (kind, key))")))
        return false;
    // The other devices' own places, one per device and book.
    if (!run(QStringLiteral("CREATE TABLE IF NOT EXISTS positions_remote (device TEXT NOT NULL,"
                            " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, spine INTEGER NOT NULL, offset INTEGER NOT NULL,"
                            " cfi TEXT, progress REAL, updated TEXT, page_label TEXT, page_count TEXT, sync_modified TEXT NOT NULL,"
                            " PRIMARY KEY (device, book_id))")))
        return false;
    // A place another device read, kept before this version as this device's: that device's place too.
    if (!run(QStringLiteral("INSERT OR IGNORE INTO positions_remote (device, book_id, %1, sync_modified) "
                            "SELECT sync_device, book_id, %1, sync_modified FROM positions WHERE sync_device<>''")
                 .arg(columns(kPositionCols))))
        return false;
    // When each one arrived here (this device's clock): a place read elsewhere that arrives after this device read on
    // without it is still news (placeToOpen). Empty for those that came before: their read time counts.
    if (!hasColumn(db, QStringLiteral("positions_remote"), QStringLiteral("received")) &&
        !run(QStringLiteral("ALTER TABLE positions_remote ADD COLUMN received TEXT NOT NULL DEFAULT ''")))
        return false;

    // Who deleted it (a sync: that device) and in which sync.
    const QString by = QStringLiteral("(SELECT CASE WHEN applying<>0 THEN merging ELSE '' END FROM sync_state WHERE id=1)");
    const QString inRun = QStringLiteral("(SELECT CASE WHEN applying<>0 THEN run ELSE '' END FROM sync_state WHERE id=1)");
    const QString put = QStringLiteral("INSERT OR REPLACE INTO annotations_trash (uid, book_id, book_hash, book_title, %1, deleted, by_device, run) ").arg(noteCols);
    // A book removed: its highlights first, while the book still says what it is.
    if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS trash_book_notes BEFORE DELETE ON books BEGIN %1"
                            "SELECT uid, book_id, OLD.content_hash, COALESCE(OLD.title, ''), %2, %3, %4, %5 FROM annotations "
                            "WHERE book_id=OLD.id AND uid IS NOT NULL; END")
                 .arg(put, noteCols, kNow, by, inRun)))
        return false;
    // Any highlight deleted (by hand, by a sync, or with its book).
    if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS trash_notes AFTER DELETE ON annotations WHEN OLD.uid IS NOT NULL BEGIN %1"
                            "VALUES (OLD.uid, OLD.book_id, COALESCE((SELECT NULLIF(content_hash, '') FROM books WHERE id=OLD.book_id),"
                            " (SELECT book_hash FROM annotations_trash WHERE uid=OLD.uid), ''),"
                            " COALESCE((SELECT title FROM books WHERE id=OLD.book_id), (SELECT book_title FROM annotations_trash WHERE uid=OLD.uid), ''),"
                            " %2, %3, %4, %5); END")
                 .arg(put, columns(kAnnotationCols, QStringLiteral("OLD.")), kNow, by, inRun)))
        return false;
    // A highlight a sync replaces: its version before, once per sync.
    if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS undo_notes BEFORE UPDATE ON annotations "
                            "WHEN (SELECT applying FROM sync_state WHERE id=1)<>0 AND OLD.uid IS NOT NULL BEGIN "
                            "INSERT OR IGNORE INTO sync_undo (run, uid, book_id, book_hash, %1) SELECT s.run, OLD.uid, OLD.book_id, "
                            "COALESCE((SELECT content_hash FROM books WHERE id=OLD.book_id), ''), %2 FROM sync_state s WHERE s.id=1 AND s.run<>''; END")
                 .arg(noteCols, columns(kAnnotationCols, QStringLiteral("OLD.")))))
        return false;
    return true;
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

bool installDeckSync(QSqlDatabase& db, QString* error)
{
    QSqlQuery q(db);
    auto run = [&](const QString& sql) {
        if (q.exec(sql)) return true;
        if (error) *error = q.lastError().text();
        return false;
    };
    for (const QString& t : {QStringLiteral("decks"), QStringLiteral("deck_words")})
        if (!hasColumn(db, t, QStringLiteral("sync_modified")) &&
            !run(QStringLiteral("ALTER TABLE %1 ADD COLUMN sync_modified TEXT NOT NULL DEFAULT ''").arg(t)))
            return false;
    // The decks made before they synced: their own times.
    if (!run(QStringLiteral("UPDATE decks SET sync_modified=COALESCE(strftime('%Y-%m-%dT%H:%M:%fZ', NULLIF(created, '')), '') WHERE sync_modified=''")))
        return false;
    if (!run(QStringLiteral("UPDATE deck_words SET sync_modified=COALESCE(strftime('%Y-%m-%dT%H:%M:%fZ', NULLIF(added, '')), '') WHERE sync_modified=''")))
        return false;
    for (const QString& t : {QStringLiteral("decks"), QStringLiteral("deck_words")}) {
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS sync_ins_%1 AFTER INSERT ON %1 WHEN %2 BEGIN "
                                "UPDATE %1 SET sync_modified=%3 WHERE rowid=NEW.rowid; END")
                     .arg(t, kTracking, kNow)))
            return false;
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS sync_upd_%1 AFTER UPDATE ON %1 WHEN %2 AND NEW.sync_modified IS OLD.sync_modified BEGIN "
                                "UPDATE %1 SET sync_modified=%3 WHERE rowid=NEW.rowid; END")
                     .arg(t, kTracking, kNow)))
            return false;
    }
    // Deleted or renamed here: gone on the other devices too (a word's membership by its deck's name and its key).
    const QString put = QStringLiteral("INSERT OR REPLACE INTO sync_tombstones (kind, key, deleted) ");
    const QList<QPair<QString, QString>> tombstones{
        {"sync_del_decks", QStringLiteral("AFTER DELETE ON decks WHEN %1 BEGIN %2 VALUES ('deck', lower(OLD.name), %3); END")},
        {"sync_rename_decks", QStringLiteral("AFTER UPDATE OF name ON decks WHEN %1 AND lower(OLD.name)<>lower(NEW.name) "
                                             "BEGIN %2 VALUES ('deck', lower(OLD.name), %3); END")},
        {"sync_del_deck_words", QStringLiteral("AFTER DELETE ON deck_words WHEN %1 BEGIN %2 SELECT 'deckword', lower(d.name) || char(31) || w.language || "
                                               "char(31) || w.word_key, %3 FROM decks d, words w WHERE d.id=OLD.deck_id AND w.id=OLD.word_id; END")}};
    for (const auto& [name, body] : tombstones)
        if (!run(QStringLiteral("CREATE TRIGGER IF NOT EXISTS %1 ").arg(name) + body.arg(kTracking, put, kNow))) return false;
    return true;
}

void resetApplying(QSqlDatabase& db)
{
    QSqlQuery q(db);
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0 WHERE applying<>0"));
}

namespace {

// A highlight from Recently Deleted (or a version Undo Last Sync keeps) back into its book, as a change made now: it
// then wins over its deletion on every device. False when its book isn't here. `table`: annotations_trash or sync_undo.
bool putBack(QSqlDatabase& db, const QString& table, const QString& uid, const QString& run = QString())
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT book_id, book_hash, %1 FROM %2 WHERE uid=?%3")
                  .arg(columns(kAnnotationCols), table, run.isEmpty() ? QString() : QStringLiteral(" AND run=?")));
    q.addBindValue(uid);
    if (!run.isEmpty()) q.addBindValue(run);
    if (!q.exec() || !q.next()) return false;
    // Its book: by fingerprint (the same book, whatever its row here), else the row it was in.
    const QString hash = q.value(1).toString();
    QSqlQuery b(db);
    if (!hash.isEmpty()) {
        b.prepare(QStringLiteral("SELECT id FROM books WHERE content_hash=? ORDER BY id LIMIT 1"));
        b.addBindValue(hash);
    } else {
        b.prepare(QStringLiteral("SELECT id FROM books WHERE id=? AND content_hash=''"));
        b.addBindValue(q.value(0));
    }
    if (!b.exec() || !b.next()) return false;
    const int bookId = b.value(0).toInt();
    QJsonObject o;
    putColumns(o, q, kAnnotationCols, 2);
    QSqlQuery s(db);
    s.prepare(QStringLiteral("SELECT id FROM annotations WHERE uid=?"));
    s.addBindValue(uid);
    QSqlQuery w(db);
    if (s.exec() && s.next()) {
        w.prepare(QStringLiteral("UPDATE annotations SET book_id=?, %1 WHERE id=?").arg(assignments(kAnnotationCols)));
        w.addBindValue(bookId);
        bindColumns(w, o, kAnnotationCols);
        w.addBindValue(s.value(0));
        // The same content again changes nothing (and no change time): made a change, so it wins everywhere.
        if (!w.exec()) return false;
        QSqlQuery t(db);
        t.prepare(QStringLiteral("UPDATE annotations SET sync_modified=%1 WHERE id=?").arg(kNow));
        t.addBindValue(s.value(0));
        t.exec();
    } else {
        w.prepare(QStringLiteral("INSERT INTO annotations (uid, book_id, %1) VALUES (?,?,%2)").arg(columns(kAnnotationCols), marks(int(kAnnotationCols.size()))));
        w.addBindValue(uid);
        w.addBindValue(bookId);
        bindColumns(w, o, kAnnotationCols);
        if (!w.exec()) return false;
    }
    QSqlQuery d(db);
    d.prepare(QStringLiteral("DELETE FROM sync_tombstones WHERE kind='annotation' AND key=?"));
    d.addBindValue(uid);
    d.exec();
    d.prepare(QStringLiteral("DELETE FROM annotations_trash WHERE uid=?"));
    d.addBindValue(uid);
    d.exec();
    return true;
}

}  // namespace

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
    // Only when it changed: both apps say it at every start, which waited for the disk each time.
    q.prepare(QStringLiteral("UPDATE sync_state SET device_name=?, platform=? WHERE id=1 AND (device_name<>? OR platform<>?)"));
    for (const QString& v : {name, platform, name, platform}) q.addBindValue(v);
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

namespace {

QByteArray exportFrom(QSqlDatabase db, const DeviceInfo& me, QString* contentHash);

// `work` with a connection of the calling thread's own to the library's file (a worker thread can't use the app's).
template <typename Work>
bool withOwnConnection(const QString& file, const QString& options, Work work)
{
    const QString name = QStringLiteral("sync-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(file);
        db.setConnectOptions(options);
        ok = db.open();
        if (ok) work(db);
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
    return ok;
}

}  // namespace

QByteArray SyncEngine::exportState(QString* contentHash) const
{
    return isReady() ? exportFrom(QSqlDatabase::database(m_connection), device(), contentHash) : QByteArray();
}

QFuture<SyncEngine::StateFile> SyncEngine::exportInBackground() const
{
    const QString file = isReady() ? QSqlDatabase::database(m_connection).databaseName() : QString();
    return QtConcurrent::run([file, me = device()] {
        StateFile f;
        if (file.isEmpty()) return f;
        withOwnConnection(file, QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=5000"), [&](QSqlDatabase& db) {
            db.transaction();   // one moment of the library, whatever the app writes meanwhile
            f.data = exportFrom(db, me, &f.contentHash);
            db.commit();
        });
        return f;
    });
}

QString SyncEngine::changesMark() const
{
    if (!isReady()) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    const QString mine = q.exec(QStringLiteral("SELECT total_changes()")) && q.next() ? q.value(0).toString() : QString();
    const QString others = q.exec(QStringLiteral("PRAGMA data_version")) && q.next() ? q.value(0).toString() : QString();
    return mine.isEmpty() || others.isEmpty() ? QString() : mine + QLatin1Char('/') + others;
}

namespace {

QByteArray exportFrom(QSqlDatabase db, const DeviceInfo& me, QString* contentHash)
{
    QSqlQuery q(db);
    QJsonObject root;
    root[QStringLiteral("format")] = kFormat;
    root[QStringLiteral("app")] = QStringLiteral("Biblioglot");
    root[QStringLiteral("device")] = QJsonObject{{"id", me.id}, {"name", me.name}, {"platform", me.platform}};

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
    // This device's own place in each book (the place read; one only jumped to stays here).
    if (q.exec(QStringLiteral("SELECT book_id, sync_modified, sync_device, %1 FROM positions").arg(columns(kPositionCols)))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(0).toInt());
            if (hash.isEmpty() || !q.value(2).toString().isEmpty()) continue;   // another device's, from before version 11
            QJsonObject o;
            o[QStringLiteral("book")] = hash;
            o[QStringLiteral("m")] = q.value(1).toString();
            o[QStringLiteral("by")] = me.id;
            putColumns(o, q, kPositionCols, 3);
            positions.append(o);
        }
    }
    // The other devices' places known here, so they travel through this file too (and an older version, which keeps
    // the newest place per book, still finds the newest).
    if (q.exec(QStringLiteral("SELECT book_id, sync_modified, device, %1 FROM positions_remote").arg(columns(kPositionCols)))) {
        while (q.next()) {
            const QString hash = hashOf.value(q.value(0).toInt());
            if (hash.isEmpty() || q.value(2).toString() == me.id) continue;
            QJsonObject o;
            o[QStringLiteral("book")] = hash;
            o[QStringLiteral("m")] = q.value(1).toString();
            o[QStringLiteral("by")] = q.value(2).toString();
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
    if (q.exec(QStringLiteral("SELECT COALESCE(book_id, 0), language, word_key, sync_modified, %1, places FROM words").arg(columns(kWordCols)))) {
        while (q.next()) {
            QJsonObject o;
            o[QStringLiteral("book")] = hashOf.value(q.value(0).toInt());
            o[QStringLiteral("language")] = q.value(1).toString();
            o[QStringLiteral("key")] = q.value(2).toString();
            o[QStringLiteral("m")] = q.value(3).toString();
            putColumns(o, q, kWordCols, 4);
            // Every place it was looked up (WordLog::places): combined with the other devices' places whichever copy of
            // the word is newer, so not one of kWordCols (an older app ignores it).
            const QString places = q.value(4 + int(kWordCols.size())).toString();
            if (!places.isEmpty() && places != QLatin1String("[]")) o[QStringLiteral("places")] = places;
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

    // Decks, then the words in them by key (an older app ignores both).
    QJsonArray decks;
    if (q.exec(QStringLiteral("SELECT name, created, sync_modified FROM decks")))
        while (q.next())
            decks.append(QJsonObject{{"name", q.value(0).toString()}, {"created", q.value(1).toString()}, {"m", q.value(2).toString()}});
    root[QStringLiteral("decks")] = decks;
    QJsonArray deckWords;
    if (q.exec(QStringLiteral("SELECT d.name, w.language, w.word_key, dw.added, dw.sync_modified FROM deck_words dw "
                              "JOIN decks d ON d.id=dw.deck_id JOIN words w ON w.id=dw.word_id")))
        while (q.next())
            deckWords.append(QJsonObject{{"deck", q.value(0).toString()}, {"language", q.value(1).toString()}, {"key", q.value(2).toString()},
                                         {"added", q.value(3).toString()}, {"m", q.value(4).toString()}});
    root[QStringLiteral("deckWords")] = deckWords;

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

    QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    if (contentHash) *contentHash = QString::fromLatin1(QCryptographicHash::hash(json, QCryptographicHash::Sha256).toHex());
    json.chop(1);   // then when it was written, which isn't part of what it holds
    json += QByteArrayLiteral(",\"written\":\"") + stamp().toLatin1() + QByteArrayLiteral("\"}");
    return qCompress(json, 6);
}

}  // namespace

SyncEngine::DeviceFile SyncEngine::read(const QByteArray& file)
{
    const QByteArray raw = file.size() > 4 ? qUncompress(file) : QByteArray();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (raw.isEmpty() || pe.error != QJsonParseError::NoError || !doc.isObject()) return {{}, QStringLiteral("It isn't a sync file.")};
    return {doc.object(), {}};
}

MergeResult SyncEngine::merge(const DeviceFile& file)
{
    MergeResult r;
    auto fail = [&r](const QString& e) {
        r.ok = false;
        r.error = e;
        return r;
    };
    if (!isReady()) return fail(QStringLiteral("The library isn't open."));
    if (!file.error.isEmpty()) return fail(file.error);
    const QJsonObject& root = file.root;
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
    // Whose file this is (Recently Deleted says so), and the sync it belongs to (Undo Last Sync).
    exec(s, QStringLiteral("UPDATE sync_state SET merging=?, run=CASE WHEN run='' THEN %1 ELSE run END WHERE id=1").arg(kNow), {from.id});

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

    // Places a word lost with their highlights (WordLog::removeHighlighted), there and here. A word that lost its last
    // place that way is noted as deleted too, not after that place: another device can know it at other places, and there
    // it stays, with those (the owner's choice: not every instance of the word goes).
    for (const QJsonValue& v : obj("tombstones")) {
        const QJsonObject t = v.toObject();
        if (t.value(QStringLiteral("kind")).toString() == QLatin1String("place"))
            keepTomb(QStringLiteral("place"), t.value(QStringLiteral("key")).toString(), t.value(QStringLiteral("deleted")).toString());
    }
    QHash<QString, QString> lastPlaceGone;   // a word's key -> when the last of them went
    for (auto it = tombs.cbegin(); it != tombs.cend(); ++it) {
        const QStringList part = it.key().split(kSep);
        if (part.size() != 4 || part[0] != QLatin1String("place")) continue;
        QString& last = lastPlaceGone[key({part[1], part[2]})];
        last = qMax(last, it.value());
    }
    auto placesLeft = [&](const QString& wordKey, const QString& places) {
        return WordLog::withoutRemovedPlaces(places, [&](const QString& place) { return tombs.value(key({QStringLiteral("place"), wordKey, place})); });
    };
    // Whether a word deleted then is kept by its other places.
    auto keptByPlaces = [&](const QString& wordKey, const QString& deleted, const QString& places) {
        return !deleted.isEmpty() && lastPlaceGone.value(wordKey) >= deleted &&
               !QJsonDocument::fromJson(placesLeft(wordKey, places).toUtf8()).array().isEmpty();
    };
    // The places of a word here, and in Book and Page the latest of them when the one there was taken away.
    auto writePlaces = [&](int wordId, const QString& wordKey, const QString& places) {
        exec(s, QStringLiteral("UPDATE words SET places=? WHERE id=?"), {places, wordId});
        QSqlQuery f(db);
        f.prepare(QStringLiteral("SELECT COALESCE(b.content_hash, '') || '|' || w.spine || '|' || w.sel_start FROM words w LEFT JOIN books b ON b.id=w.book_id "
                                 "WHERE w.id=?"));
        f.addBindValue(wordId);
        if (!f.exec() || !f.next()) return;
        const QString shown = f.value(0).toString();
        f.finish();
        if (tombs.contains(key({QStringLiteral("place"), wordKey, shown})) && !WordLog::hasPlace(places, shown)) WordLog::showLatestPlace(db, wordId);
    };

    // 0. A pause before big deletions: more than the limit of highlights, notes and bookmarks, or any book, wait for
    //    the owner (held, and not kept as deletions here until then). What this device held from that file before is
    //    worked out again from the file as it is now.
    exec(s, QStringLiteral("DELETE FROM sync_held WHERE device=?"), {from.id});
    QSet<QString> held;   // kind + key
    {
        QSet<QString> notes, heldBooks;
        QStringList titles;
        QList<QStringList> candidates;   // kind, key, deleted
        for (const QJsonValue& v : obj("tombstones")) {
            const QJsonObject t = v.toObject();
            const QString kind = t.value(QStringLiteral("kind")).toString(), k = t.value(QStringLiteral("key")).toString();
            const QString deleted = t.value(QStringLiteral("deleted")).toString();
            if (k.isEmpty() || deleted.isEmpty()) continue;
            QSqlQuery f(db);
            if (kind == QLatin1String("annotation")) {
                f.prepare(QStringLiteral("SELECT sync_modified FROM annotations WHERE uid=?"));
                f.addBindValue(k);
                if (f.exec() && f.next() && f.value(0).toString() < deleted) {
                    notes.insert(k);
                    candidates.append({kind, k, deleted});
                }
            } else if (kind == QLatin1String("book")) {
                const int bid = bookIds.value(k);
                f.prepare(QStringLiteral("SELECT sync_modified, COALESCE(NULLIF(title, ''), path) FROM books WHERE id=?"));
                f.addBindValue(bid);
                if (bid && f.exec() && f.next() && f.value(0).toString() < deleted) {
                    titles << f.value(1).toString();
                    heldBooks.insert(k);
                    candidates.append({kind, k, deleted});
                    QSqlQuery a(db);
                    a.prepare(QStringLiteral("SELECT uid FROM annotations WHERE book_id=? AND uid IS NOT NULL"));
                    a.addBindValue(bid);
                    if (a.exec())
                        while (a.next()) notes.insert(a.value(0).toString());
                }
            }
        }
        if (int(notes.size()) > m_deletionLimit || !titles.isEmpty()) {
            // The held books' places in collections stay too (their deletions came with the book's).
            for (const QJsonValue& v : obj("tombstones")) {
                const QJsonObject t = v.toObject();
                const QStringList part = t.value(QStringLiteral("key")).toString().split(kSep);
                if (t.value(QStringLiteral("kind")).toString() == QLatin1String("member") && part.size() == 2 && heldBooks.contains(part[1]))
                    candidates.append({QStringLiteral("member"), t.value(QStringLiteral("key")).toString(), t.value(QStringLiteral("deleted")).toString()});
            }
            for (const QStringList& c : candidates) {
                held.insert(key({c[0], c[1]}));
                exec(s, QStringLiteral("INSERT OR REPLACE INTO sync_held (kind, key, deleted, device) VALUES (?,?,?,?)"), {c[0], c[1], c[2], from.id});
            }
            HeldDeletions h;
            h.deviceId = from.id;
            h.deviceName = from.name;
            h.notes = int(notes.size());
            h.books = titles;
            r.held << h;
        }
    }

    // 1. Deletions made there: a record here goes when it is older than its deletion.
    for (const QJsonValue& v : obj("tombstones")) {
        const QJsonObject t = v.toObject();
        const QString kind = t.value(QStringLiteral("kind")).toString(), k = t.value(QStringLiteral("key")).toString();
        const QString deleted = t.value(QStringLiteral("deleted")).toString();
        if (kind.isEmpty() || k.isEmpty() || deleted.isEmpty()) continue;
        if (held.contains(key({kind, k}))) continue;   // waits for the owner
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
            QVariant places;
            if (find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {part[0], part[1]}, &id, &modified) &&
                modified < deleted && find(QStringLiteral("SELECT places FROM words WHERE id=?"), {id}, &places, nullptr)) {
                if (keptByPlaces(k, deleted, places.toString())) {
                    // As a change made now: the device it was deleted on gets it back, with the places it has here.
                    writePlaces(id.toInt(), k, placesLeft(k, places.toString()));
                    exec(s, QStringLiteral("UPDATE words SET sync_modified=? WHERE id=?"), {stamp(), id});
                } else {
                    exec(s, QStringLiteral("DELETE FROM words WHERE id=?"), {id});
                    gone = true;
                }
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
        } else if (kind == QLatin1String("deck")) {
            if (find(QStringLiteral("SELECT id, sync_modified FROM decks WHERE lower(name)=?"), {k}, &id, &modified) && modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM deck_words WHERE deck_id=?"), {id});
                exec(s, QStringLiteral("DELETE FROM decks WHERE id=?"), {id});
                gone = true;
            }
        } else if (kind == QLatin1String("deckword") && part.size() == 3) {
            if (find(QStringLiteral("SELECT dw.rowid, dw.sync_modified FROM deck_words dw JOIN decks d ON d.id=dw.deck_id JOIN words w ON w.id=dw.word_id "
                                    "WHERE lower(d.name)=? AND w.language=? AND w.word_key=?"),
                     {part[0], part[1], part[2]}, &id, &modified) &&
                modified < deleted) {
                exec(s, QStringLiteral("DELETE FROM deck_words WHERE rowid=?"), {id});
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
            // The later of the two "marked unread" times stays: a newer edit elsewhere (opened there, renamed) that
            // never heard of the mark doesn't undo it.
            // The same for the time the place was set by hand (Set My Place Here).
            QString ownUnread, ownPlaceSet;
            {
                QSqlQuery u(db);
                u.prepare(QStringLiteral("SELECT COALESCE(unread_at, ''), COALESCE(place_set_at, '') FROM books WHERE id=?"));
                u.addBindValue(bid);
                if (u.exec() && u.next()) {
                    ownUnread = u.value(0).toString();
                    ownPlaceSet = u.value(1).toString();
                }
            }
            QSqlQuery up(db);
            up.prepare(QStringLiteral("UPDATE books SET %1, sync_modified=? WHERE id=?").arg(assignments(kBookCols)));
            bindColumns(up, o, kBookCols);
            up.addBindValue(m);
            up.addBindValue(bid);
            if (!up.exec() && sqlError.isEmpty()) sqlError = up.lastError().text();
            // Kept as a change of this device's (a newer change time), so the mark goes back to that device too.
            if (!ownUnread.isEmpty())
                exec(s, QStringLiteral("UPDATE books SET unread_at=?, sync_modified=%1 WHERE id=? AND COALESCE(unread_at, '') < ?").arg(kNow),
                     {ownUnread, bid, ownUnread});
            if (!ownPlaceSet.isEmpty())
                exec(s, QStringLiteral("UPDATE books SET place_set_at=?, sync_modified=%1 WHERE id=? AND COALESCE(place_set_at, '') < ?").arg(kNow),
                     {ownPlaceSet, bid, ownPlaceSet});
        } else if (exists) {
            // This device's record of the book is the newer one (opened here since): a place set by hand there, later
            // than any set here, counts all the same.
            const QString theirs = o.value(QStringLiteral("place_set_at")).toString();
            if (!theirs.isEmpty())
                exec(s, QStringLiteral("UPDATE books SET place_set_at=? WHERE id=? AND COALESCE(place_set_at, '') < ?"), {theirs, bid, theirs});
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

    // 4. Where each device read each book: kept per device, never over this device's own place (placeToOpen chooses).
    //    A file carries the places it knows of the other devices too ("by"), so they travel through it. A place read
    //    before the book was marked unread (on any device) isn't taken.
    //    Nor one read before the book's place was set by hand (Set My Place Here).
    QHash<int, QString> unreadAt, placeSetAt;
    if (q.exec(QStringLiteral("SELECT id, unread_at FROM books WHERE COALESCE(unread_at, '')<>''")))
        while (q.next()) unreadAt.insert(q.value(0).toInt(), q.value(1).toString());
    if (q.exec(QStringLiteral("SELECT id, place_set_at FROM books WHERE COALESCE(place_set_at, '')<>''")))
        while (q.next()) placeSetAt.insert(q.value(0).toInt(), q.value(1).toString());
    for (const QJsonValue& v : obj("positions")) {
        const QJsonObject o = v.toObject();
        const QString hash = o.value(QStringLiteral("book")).toString(), m = o.value(QStringLiteral("m")).toString();
        const int bid = bookIds.value(hash);
        QString by = o.value(QStringLiteral("by")).toString();
        if (by.isEmpty()) by = from.id;
        if (!bid || by == me) continue;   // this device's own place is this device's to say
        if (unreadAt.contains(bid) && m <= unreadAt.value(bid)) continue;
        if (placeSetAt.contains(bid) && m < placeSetAt.value(bid)) continue;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT book_id, sync_modified FROM positions_remote WHERE device=? AND book_id=?"), {by, bid}, nullptr,
                                 &modified);
        const int action = exists ? (m > modified ? 2 : 0) : 1;
        if (action) {
            QSqlQuery up(db);
            // A statement that can't be prepared says why (a missing column), not "Parameter count mismatch" from the
            // values bound to it afterwards (2026-12-06).
            if (!up.prepare(QStringLiteral("INSERT OR REPLACE INTO positions_remote (device, book_id, sync_modified, %1, received) VALUES (?,?,?,%2,%3)")
                                .arg(columns(kPositionCols), marks(int(kPositionCols.size())), kNow))) {
                if (sqlError.isEmpty()) sqlError = up.lastError().text();
                continue;
            }
            up.addBindValue(by);
            up.addBindValue(bid);
            up.addBindValue(m);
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
        QString m = o.value(QStringLiteral("m")).toString();
        if (lang.isEmpty() || k.isEmpty()) continue;
        const int bid = bookIds.value(o.value(QStringLiteral("book")).toString());
        const QString wordKey = key({lang, k}), places = o.value(QStringLiteral("places")).toString();
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {lang, k}, &id, &modified);
        int action = decide(exists, modified, m, QStringLiteral("word"), wordKey);
        if (!exists && !action && keptByPlaces(wordKey, tombs.value(key({QStringLiteral("word"), wordKey})), places)) {
            action = 1;   // it went here with its highlight, and is at another place there: as a change made now
            m = stamp();
        }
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
        // Its places, combined with this device's (whichever copy of the word won), when the word is here.
        if (!places.isEmpty()) {
            QSqlQuery p(db);
            p.prepare(QStringLiteral("SELECT id, places FROM words WHERE language=? AND word_key=?"));
            p.addBindValue(lang);
            p.addBindValue(k);
            if (p.exec() && p.next()) {
                const int wordId = p.value(0).toInt();
                const QString mine = p.value(1).toString();
                p.finish();
                // Without those whose highlight was removed since, on either device.
                const QString both = placesLeft(wordKey, WordLog::combinedPlaces(mine, places));
                if (both != mine || action) writePlaces(wordId, wordKey, both);
            }
        }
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
    // Decks (by name, any capitals), then the words in them (the words are here by now).
    for (const QJsonValue& v : obj("decks")) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("name")).toString(), m = o.value(QStringLiteral("m")).toString();
        if (name.trimmed().isEmpty()) continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT id, sync_modified FROM decks WHERE lower(name)=?"), {asciiLower(name)}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("deck"), asciiLower(name));
        if (action == 1)
            exec(s, QStringLiteral("INSERT OR IGNORE INTO decks (name, created, sync_modified) VALUES (?,?,?)"),
                 {name, o.value(QStringLiteral("created")).toString(), m});
        else if (action == 2)
            exec(s, QStringLiteral("UPDATE decks SET name=?, created=?, sync_modified=? WHERE id=?"),
                 {name, o.value(QStringLiteral("created")).toString(), m, id});
        count(action);
    }
    for (const QJsonValue& v : obj("deckWords")) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QStringLiteral("deck")).toString(), lang = o.value(QStringLiteral("language")).toString();
        const QString k = o.value(QStringLiteral("key")).toString(), m = o.value(QStringLiteral("m")).toString();
        QVariant deckId, wordId;
        if (!find(QStringLiteral("SELECT id, sync_modified FROM decks WHERE lower(name)=?"), {asciiLower(name)}, &deckId, nullptr) ||
            !find(QStringLiteral("SELECT id, sync_modified FROM words WHERE language=? AND word_key=?"), {lang, k}, &wordId, nullptr))
            continue;
        QVariant id;
        QString modified;
        const bool exists = find(QStringLiteral("SELECT rowid, sync_modified FROM deck_words WHERE deck_id=? AND word_id=?"), {deckId, wordId}, &id, &modified);
        const int action = decide(exists, modified, m, QStringLiteral("deckword"), key({asciiLower(name), lang, k}));
        if (action == 1) {
            exec(s, QStringLiteral("INSERT OR IGNORE INTO deck_words (deck_id, word_id, added, sync_modified) VALUES (?,?,?,?)"),
                 {deckId, wordId, o.value(QStringLiteral("added")).toString(), m});
            ++r.added;   // an existing membership has nothing to replace
        }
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
    // A book marked unread there: this device's places in it from before are forgotten too.
    Library::forgetPlacesBeforeUnread(db);
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0, merging='' WHERE id=1"));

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
    // A book kept on this computer only never gets one (Library::addLocalFolder).
    if (q.exec(QStringLiteral("SELECT id, path FROM books WHERE content_hash='' AND local_only=0 AND path NOT LIKE 'sync:%'")))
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

QList<HeldDeletions> SyncEngine::heldDeletions() const
{
    QList<HeldDeletions> out;
    if (!isReady()) return out;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QSqlQuery q(db);
    QStringList devices;
    if (q.exec(QStringLiteral("SELECT DISTINCT device FROM sync_held ORDER BY device")))
        while (q.next()) devices << q.value(0).toString();
    for (const QString& device : devices) {
        HeldDeletions h;
        h.deviceId = device;
        QSqlQuery n(db);
        n.prepare(QStringLiteral("SELECT name FROM sync_devices WHERE device_id=?"));
        n.addBindValue(device);
        if (n.exec() && n.next()) h.deviceName = n.value(0).toString();
        // Still here: the highlights named, and those in the books named.
        n.prepare(QStringLiteral("SELECT COUNT(*) FROM annotations a WHERE a.uid IN (SELECT key FROM sync_held WHERE device=? AND kind='annotation') "
                                 "OR a.book_id IN (SELECT b.id FROM books b JOIN sync_held s ON s.key=b.content_hash AND s.kind='book' AND s.device=?)"));
        n.addBindValue(device);
        n.addBindValue(device);
        if (n.exec() && n.next()) h.notes = n.value(0).toInt();
        n.prepare(QStringLiteral("SELECT COALESCE(NULLIF(b.title, ''), b.path) FROM books b JOIN sync_held s ON s.key=b.content_hash "
                                 "AND s.kind='book' AND s.device=? ORDER BY b.title"));
        n.addBindValue(device);
        if (n.exec())
            while (n.next()) h.books << n.value(0).toString();
        if (h.any()) out << h;
    }
    return out;
}

void SyncEngine::keepHeld()
{
    if (!isReady()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    // Changed now, so newer than their deletion: they come back on the device that deleted them.
    const QString books = QStringLiteral("(SELECT id FROM books WHERE content_hash IN (SELECT key FROM sync_held WHERE kind='book'))");
    q.exec(QStringLiteral("UPDATE annotations SET sync_modified=%1 WHERE uid IN (SELECT key FROM sync_held WHERE kind='annotation') OR book_id IN %2")
               .arg(kNow, books));
    q.exec(QStringLiteral("UPDATE books SET sync_modified=%1 WHERE id IN %2").arg(kNow, books));
    q.exec(QStringLiteral("UPDATE positions SET sync_modified=%1 WHERE book_id IN %2").arg(kNow, books));
    q.exec(QStringLiteral("UPDATE collection_books SET sync_modified=%1 WHERE book_id IN %2").arg(kNow, books));
    q.exec(QStringLiteral("DELETE FROM sync_held"));
    db.commit();
}

void SyncEngine::deleteHeld()
{
    if (!isReady()) return;
    beginSync();   // Undo Last Sync can still put them back
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    QList<QStringList> rows;
    QSqlQuery q(db);
    if (q.exec(QStringLiteral("SELECT kind, key, deleted, device FROM sync_held")))
        while (q.next()) rows.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()});
    db.transaction();
    q.exec(QStringLiteral("UPDATE sync_state SET applying=1 WHERE id=1"));
    for (const QStringList& row : rows) {
        const QString &kind = row[0], &k = row[1], &deleted = row[2];
        QSqlQuery s(db);
        s.prepare(QStringLiteral("UPDATE sync_state SET merging=? WHERE id=1"));
        s.addBindValue(row[3]);
        s.exec();
        if (kind == QLatin1String("annotation")) {
            s.prepare(QStringLiteral("DELETE FROM annotations WHERE uid=? AND sync_modified<?"));
            s.addBindValue(k);
            s.addBindValue(deleted);
            s.exec();
        } else if (kind == QLatin1String("book")) {
            s.prepare(QStringLiteral("SELECT id FROM books WHERE content_hash=? AND sync_modified<?"));
            s.addBindValue(k);
            s.addBindValue(deleted);
            QList<int> ids;
            if (s.exec())
                while (s.next()) ids << s.value(0).toInt();
            for (int id : ids) {
                QSqlQuery d(db);
                d.prepare(QStringLiteral("DELETE FROM books WHERE id=?"));
                d.addBindValue(id);
                d.exec();
                d.prepare(QStringLiteral("DELETE FROM appearance_layers WHERE scope=?"));
                d.addBindValue(QStringLiteral("book:%1").arg(id));
                d.exec();
            }
        } else if (kind == QLatin1String("member")) {
            const QStringList part = k.split(kSep);
            if (part.size() == 2) {
                s.prepare(QStringLiteral("DELETE FROM collection_books WHERE sync_modified<? AND collection_id IN (SELECT id FROM collections WHERE lower(name)=?) "
                                         "AND book_id IN (SELECT id FROM books WHERE content_hash=?)"));
                s.addBindValue(deleted);
                s.addBindValue(part[0]);
                s.addBindValue(part[1]);
                s.exec();
            }
        }
        s.prepare(QStringLiteral("INSERT INTO sync_tombstones (kind, key, deleted) VALUES (?,?,?) "
                                 "ON CONFLICT(kind, key) DO UPDATE SET deleted=max(deleted, excluded.deleted)"));
        s.addBindValue(kind);
        s.addBindValue(k);
        s.addBindValue(deleted);
        s.exec();
    }
    q.exec(QStringLiteral("DELETE FROM sync_held"));
    q.exec(QStringLiteral("UPDATE sync_state SET applying=0, merging='' WHERE id=1"));
    db.commit();
}

void SyncEngine::beginSync()
{
    if (!isReady()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.exec(QStringLiteral("UPDATE sync_state SET run=%1 WHERE id=1").arg(kNow));
    // What the last 20 syncs replaced is kept; older versions go (what they deleted stays in Recently Deleted).
    q.exec(QStringLiteral("DELETE FROM sync_undo WHERE run NOT IN (SELECT DISTINCT run FROM sync_undo ORDER BY run DESC LIMIT 20)"));
}

namespace {

// The latest sync that removed or replaced a highlight still there to put back; empty when none.
QString lastChangingRun(QSqlDatabase& db)
{
    QSqlQuery q(db);
    q.exec(QStringLiteral("SELECT MAX(run) FROM (SELECT run FROM sync_undo UNION ALL SELECT run FROM annotations_trash t WHERE run<>'' "
                          "AND NOT EXISTS (SELECT 1 FROM annotations a WHERE a.uid=t.uid))"));
    return q.next() ? q.value(0).toString() : QString();
}

}  // namespace

LastSyncChanges SyncEngine::lastSyncChanges() const
{
    LastSyncChanges c;
    if (!isReady()) return c;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const QString run = lastChangingRun(db);
    if (run.isEmpty()) return c;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT (SELECT COUNT(*) FROM sync_undo WHERE run=?) + (SELECT COUNT(*) FROM annotations_trash t WHERE run=? "
                             "AND NOT EXISTS (SELECT 1 FROM annotations a WHERE a.uid=t.uid))"));
    q.addBindValue(run);
    q.addBindValue(run);
    if (q.exec() && q.next()) c.notes = q.value(0).toInt();
    c.when = QDateTime::fromString(run, Qt::ISODateWithMs).toLocalTime();
    return c;
}

int SyncEngine::undoLastSync()
{
    if (!isReady()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const QString run = lastChangingRun(db);
    if (run.isEmpty()) return 0;
    QStringList replaced, removed;
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT uid FROM sync_undo WHERE run=?"));
    q.addBindValue(run);
    if (q.exec())
        while (q.next()) replaced << q.value(0).toString();
    q.prepare(QStringLiteral("SELECT uid FROM annotations_trash WHERE run=? AND uid NOT IN (SELECT uid FROM annotations WHERE uid IS NOT NULL)"));
    q.addBindValue(run);
    if (q.exec())
        while (q.next()) removed << q.value(0).toString();
    db.transaction();
    int done = 0;
    // Put back as changes made now (tracked like any edit here), so the other devices get them back too.
    for (const QString& uid : replaced)
        if (putBack(db, QStringLiteral("sync_undo"), uid, run)) ++done;
    for (const QString& uid : removed)
        if (putBack(db, QStringLiteral("annotations_trash"), uid)) ++done;
    q.prepare(QStringLiteral("DELETE FROM sync_undo WHERE run=?"));
    q.addBindValue(run);
    q.exec();
    q.prepare(QStringLiteral("UPDATE annotations_trash SET run='' WHERE run=?"));   // what couldn't come back stays in Recently Deleted
    q.addBindValue(run);
    q.exec();
    db.commit();
    return done;
}

namespace {

QString safetyCopyOf(QSqlDatabase db, int keep)
{
    const QFileInfo file(db.databaseName());
    if (!file.exists()) return {};
    QDir dir(file.absoluteDir().filePath(QStringLiteral("Safety Copies")));
    if (!dir.exists() && !QDir().mkpath(dir.path())) return {};
    const QString name = QStringLiteral("library-%1.sqlite").arg(QDate::currentDate().toString(QStringLiteral("yyyy-MM-dd")));
    if (dir.exists(name)) return {};   // today's is made
    QSqlQuery q(db);
    q.prepare(QStringLiteral("VACUUM INTO ?"));
    q.addBindValue(dir.filePath(name));
    if (!q.exec()) return {};
    // The newest `keep` stay.
    const QStringList all = dir.entryList({QStringLiteral("library-*.sqlite")}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = keep; i < int(all.size()); ++i) dir.remove(all[i]);
    return dir.filePath(name);
}

}  // namespace

QString SyncEngine::safetyCopy(int keep) { return isReady() ? safetyCopyOf(QSqlDatabase::database(m_connection), keep) : QString(); }

QFuture<QString> SyncEngine::safetyCopyInBackground(int keep) const
{
    const QString file = isReady() ? QSqlDatabase::database(m_connection).databaseName() : QString();
    return QtConcurrent::run([file, keep] {
        QString copy;
        if (!file.isEmpty()) withOwnConnection(file, QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"), [&](QSqlDatabase& db) { copy = safetyCopyOf(db, keep); });
        return copy;
    });
}

QList<DeletedNote> recentlyDeleted(const Library* library, int limit)
{
    QList<DeletedNote> out;
    if (!library || !library->isOpen()) return out;
    QSqlQuery q(QSqlDatabase::database(library->connectionName()));
    q.prepare(QStringLiteral(
        "SELECT t.uid, t.kind, t.text, t.note, t.color, t.page_label, t.chapter, t.book_title, t.deleted, "
        "CASE WHEN t.by_device='' THEN '' ELSE COALESCE(NULLIF(d.name, ''), t.by_device) END, "
        "CASE WHEN t.book_hash<>'' THEN EXISTS(SELECT 1 FROM books b WHERE b.content_hash=t.book_hash) "
        "ELSE EXISTS(SELECT 1 FROM books b WHERE b.id=t.book_id AND b.content_hash='') END "
        "FROM annotations_trash t LEFT JOIN sync_devices d ON d.device_id=t.by_device "
        "WHERE t.uid NOT IN (SELECT uid FROM annotations WHERE uid IS NOT NULL) ORDER BY t.deleted DESC LIMIT ?"));
    q.addBindValue(limit);
    if (!q.exec()) return out;
    while (q.next()) {
        DeletedNote n;
        n.uid = q.value(0).toString();
        n.kind = q.value(1).toInt();
        n.text = q.value(2).toString();
        n.note = q.value(3).toString();
        n.color = q.value(4).toString();
        n.pageLabel = q.value(5).toString();
        n.chapter = q.value(6).toString();
        n.bookTitle = q.value(7).toString();
        n.deleted = QDateTime::fromString(q.value(8).toString(), Qt::ISODateWithMs).toLocalTime();
        n.by = q.value(9).toString();
        n.canRestore = q.value(10).toBool();
        out << n;
    }
    return out;
}

bool restoreDeleted(Library* library, const QString& uid)
{
    if (!library || !library->isOpen() || uid.isEmpty()) return false;
    QSqlDatabase db = QSqlDatabase::database(library->connectionName());
    db.transaction();
    const bool ok = putBack(db, QStringLiteral("annotations_trash"), uid);
    if (ok) db.commit();
    else db.rollback();
    return ok;
}

// "1,180" -> 1180 (any language's separators); 0 when it isn't a number ("xiv").
static int pageNumberOf(const QString& label)
{
    QString digits;
    for (const QChar c : label) {
        if (c.isDigit()) digits += QChar(u'0' + c.digitValue());
        else if (c.isLetter()) return 0;
    }
    return digits.toInt();
}

PlaceChoice placeToOpen(const Library* library, int bookId)
{
    PlaceChoice c;
    if (!library || !library->isOpen() || bookId <= 0) return c;
    QSqlDatabase db = QSqlDatabase::database(library->connectionName());
    auto read = [](const QSqlQuery& q, int first) {
        SavedPosition p;
        p.position = {q.value(first).toInt(), q.value(first + 1).toInt()};
        p.cfi = q.value(first + 2).toString();
        p.progress = q.value(first + 3).toDouble();
        p.pageLabel = q.value(first + 4).toString();
        p.pageCount = q.value(first + 5).toString();
        return p;
    };
    const QString cols = QStringLiteral("spine, offset, cfi, progress, COALESCE(page_label, ''), COALESCE(page_count, '')");
    auto differs = [](const SavedPosition& a, const SavedPosition& b) {
        return a.position.spine != b.position.spine || qAbs(a.position.offset - b.position.offset) >= 200;
    };
    QSqlQuery q(db);
    // This device's place read, and when; and a page jumped to since (not read yet), and when.
    SavedPosition ownRead, jump;
    bool hasRead = false, hasJump = false;
    QString readTime, jumpTime;
    q.prepare(QStringLiteral("SELECT %1, sync_modified FROM positions WHERE book_id=?").arg(cols));
    q.addBindValue(bookId);
    if (q.exec() && q.next()) {
        ownRead = read(q, 0);
        readTime = q.value(6).toString();
        hasRead = true;
    }
    q.prepare(QStringLiteral("SELECT %1, updated FROM positions_jump WHERE book_id=?").arg(cols));
    q.addBindValue(bookId);
    if (q.exec() && q.next()) {
        jump = read(q, 0);
        jump.read = false;
        jumpTime = q.value(6).toString();
        hasJump = true;
    }
    // The screen this device read its place on, when the place is further down it (a word looked up or marked there):
    // this device opens its own place on that screen (SavedPosition::screen). Within a screen's reach of it only.
    Position ownScreen{-1, 0};
    QString ownScreenCfi;
    if (hasRead) {
        q.prepare(QStringLiteral("SELECT spine, offset, COALESCE(cfi, '') FROM positions_screen WHERE book_id=?"));
        q.addBindValue(bookId);
        if (q.exec() && q.next()) {
            const Position s{q.value(0).toInt(), q.value(1).toInt()};
            if (s.spine == ownRead.position.spine && s < ownRead.position && ownRead.position.offset - s.offset <= 20000) {
                ownScreen = s;
                ownScreenCfi = q.value(2).toString();
            }
        }
    }
    auto onOwnScreen = [&](SavedPosition p) {
        if (ownScreen.spine < 0) return p;
        p.position = ownScreen;
        p.cfi = ownScreenCfi;
        return p;
    };
    // The place is the furthest one read anywhere, whenever it was read: it never goes backwards (the owner's rule,
    // 2026-12-13: read to page 10, then page 5 marked up again, "it should still say that page 10 is my most recent
    // page"; before, a place another device read earlier than this device's last reading didn't count).
    // The other devices' places read: the furthest of them. It is news here when it was read there, or arrived here,
    // after this device was last in the book (a place that arrives late is news all the same; the owner's report,
    // 2026-12-04): a sync that brings news moves the open book there, or offers it.
    SavedPosition furthest;
    QString furthestDevice, furthestWhen;
    bool hasFurthest = false;
    q.prepare(QStringLiteral("SELECT %1, MAX(r.sync_modified, COALESCE(r.received, '')), COALESCE(NULLIF(d.name, ''), r.device) FROM positions_remote r "
                             "LEFT JOIN sync_devices d ON d.device_id=r.device WHERE r.book_id=? AND r.device<>(SELECT device_id FROM sync_state WHERE id=1)")
                  .arg(QStringLiteral("r.spine, r.offset, r.cfi, r.progress, COALESCE(r.page_label, ''), COALESCE(r.page_count, '')")));
    q.addBindValue(bookId);
    const QString lastTime = qMax(readTime, jumpTime);
    if (q.exec())
        while (q.next()) {
            const SavedPosition p = read(q, 0);
            if (hasRead && !(ownRead.position < p.position)) continue;   // not further than this device read
            if (!hasFurthest || furthest.position < p.position) {
                furthest = p;
                furthestDevice = q.value(7).toString();
                furthestWhen = q.value(6).toString();
                hasFurthest = true;
            }
        }
    // The furthest highlight, note or bookmark, made on any device (they sync): read up to there at least ("I actually
    // have highlights going up to page 10, so that should be my most recent location"). Not those from before the book
    // was marked unread, nor from before the place was set by hand (Set My Place Here: the place may be behind them).
    SavedPosition marked;
    bool hasMarked = false;
    q.prepare(QStringLiteral("SELECT a.spine, a.sel_start, COALESCE(a.page_label, '') FROM annotations a WHERE a.book_id=? AND a.created > "
                             "COALESCE((SELECT MAX(COALESCE(b.unread_at, ''), COALESCE(b.place_set_at, '')) FROM books b WHERE b.id=a.book_id), '') "
                             "ORDER BY a.spine DESC, a.sel_start DESC LIMIT 1"));
    q.addBindValue(bookId);
    if (q.exec() && q.next()) {
        marked.position = {q.value(0).toInt(), q.value(1).toInt()};
        marked.pageLabel = q.value(2).toString();
        hasMarked = true;
    }
    // The place: this device's, another's further on, or the last mark further on still.
    bool readHere = hasRead || hasFurthest;
    SavedPosition bestRead = hasFurthest ? furthest : ownRead;
    bool bestIsNews = hasFurthest && furthestWhen > lastTime;
    bool bestIsOwn = hasRead && !hasFurthest;
    if (hasMarked && (!readHere || bestRead.position < marked.position)) {
        bestIsOwn = false;
        // (When it is on the same screen as the place, the book opens on that screen either way.)
        // Its percentage isn't kept with it: worked out from its page, for the home screen (inside the page's own share of
        // the book, never less than the place read before it, and never enough to call the book finished).
        marked.pageCount = !bestRead.pageCount.isEmpty() ? bestRead.pageCount : jump.pageCount;
        const int page = pageNumberOf(marked.pageLabel), pages = pageNumberOf(marked.pageCount);
        marked.progress = page > 0 && page <= pages ? qBound(bestRead.progress, (page - 0.5) / pages, qMax(bestRead.progress, 0.994)) : bestRead.progress;
        bestRead = marked;
        furthestDevice.clear();
        hasFurthest = false;
        bestIsNews = false;
        readHere = true;
    }

    if (hasJump) {
        // Gone back to a page of the screen this device's place was read on (the place a word further down it): that
        // screen, where the reading was (the owner's report, 2026-12-16: Back to the page read, and the next start went
        // ahead again).
        if (bestIsOwn && ownScreen.spine >= 0 && !(jump.position < ownScreen) && !(bestRead.position < jump.position)) {
            c.found = true;
            c.open = onOwnScreen(bestRead);
            return c;
        }
        // This device was last at a page it only went to (jumped to, or read again behind the place read).
        // Behind the place read, or another device has read on since: the place read opens (never backwards), with
        // Back to that page.
        if (readHere && (jump.position < bestRead.position || bestIsNews)) {
            c.found = true;
            c.open = bestIsOwn ? onOwnScreen(bestRead) : bestRead;
            c.openDevice = hasFurthest ? furthestDevice : QString();
            c.news = bestIsNews;
            if (differs(bestRead, jump)) {
                c.hasBack = true;
                c.back = jump;
            }
            return c;
        }
        // Further on than anything read (a page looked at ahead): there, with Back to the place read.
        c.found = true;
        c.open = jump;
        if (readHere && differs(bestRead, jump)) {
            c.hasBack = true;
            c.back = bestIsOwn ? onOwnScreen(bestRead) : bestRead;
        }
        return c;
    }
    if (!readHere) return c;   // no place anywhere: the book's start
    c.found = true;
    c.open = bestIsOwn ? onOwnScreen(bestRead) : bestRead;
    c.openDevice = hasFurthest ? furthestDevice : QString();
    c.news = bestIsNews;
    // Another device's place (or the last mark) opens: this device's own is offered as Back to Page …
    if (hasRead && differs(ownRead, bestRead)) {
        c.hasBack = true;
        c.back = onOwnScreen(ownRead);
    }
    return c;
}

MergeResult syncWithFolder(SyncEngine& engine, const QString& folder)
{
    MergeResult total;
    engine.beginSync();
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
