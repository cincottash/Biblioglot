#include "Library.h"
#include "Importer.h"
#include "MovedHome.h"
#include "Sync.h"

#include "core/format/Book.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace core {

namespace {

constexpr int kSchemaVersion = 24;

QString nowIso() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODate); }

// The words of a title or an author list, for telling the same book apart from another: accents, case and
// punctuation dropped ("Don Quijote de La Mancha" = "don quijote de la mancha", "T.S. Eliot" = "t s eliot").
QStringList matchWords(const QString& s)
{
    const QString d = s.normalized(QString::NormalizationForm_KD);
    QStringList words;
    QString w;
    for (const QChar c : d) {
        if (c.isMark()) continue;
        if (c.isLetterOrNumber()) {
            w += c.toCaseFolded();
        } else if (!w.isEmpty()) {
            words << w;
            w.clear();
        }
    }
    if (!w.isEmpty()) words << w;
    return words;
}

// The authors' words in any order: "Eliot, T. S." and "T. S. Eliot" are the same author.
QStringList authorWords(const QString& s)
{
    QStringList w = matchWords(s);
    w.sort();
    return w;
}

QString primaryLanguage(const QString& tag) { return tag.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower(); }

// Whether a book's file (%1.path) is in the folder f of local_folders; Windows' names have no case.
const char* kInFolder =
#ifdef Q_OS_WIN
    "substr(%1.path, 1, length(f.path))=f.path COLLATE NOCASE";
#else
    "substr(%1.path, 1, length(f.path))=f.path";
#endif

const char* kBookColumns =
    "SELECT b.id, b.path, b.title, b.author, b.language, b.added, b.last_opened, b.finished, "
    // Where this device was last (a page jumped to included, as loadPosition says).
    "COALESCE(j.progress, p.progress, 0), COALESCE(j.page_label, p.page_label, ''), COALESCE(j.page_count, p.page_count, ''), (c.book_id IS NOT NULL), "
    "b.local_only "
    "FROM books b LEFT JOIN positions p ON p.book_id = b.id LEFT JOIN positions_jump j ON j.book_id = b.id "
    "LEFT JOIN covers c ON c.book_id = b.id ";

LibraryBook readBook(const QSqlQuery& q)
{
    LibraryBook b;
    b.id = q.value(0).toInt();
    b.path = q.value(1).toString();
    b.title = q.value(2).toString();
    b.author = q.value(3).toString();
    b.language = q.value(4).toString();
    b.added = QDateTime::fromString(q.value(5).toString(), Qt::ISODate);
    if (!q.value(6).isNull() && !q.value(6).toString().isEmpty()) b.lastOpened = QDateTime::fromString(q.value(6).toString(), Qt::ISODate);
    b.markedFinished = q.value(7).toInt() != 0;
    b.progress = q.value(8).toDouble();
    b.pageLabel = q.value(9).toString();
    b.pageCount = q.value(10).toString();
    b.hasCover = q.value(11).toBool();
    b.localOnly = q.value(12).toInt() != 0;
    return b;
}

// The place each opens at, as far as it was read on any device, not only this one (the owner's report, 2026-12-28: the
// home screen said 89 % and the book, read on the phone, opened at 91 %).
void showPlaces(const Library* library, QList<LibraryBook>& books)
{
    // Only books with a place from elsewhere or a mark can differ from what the row says.
    QSet<int> ids;
    QSqlQuery q(QSqlDatabase::database(library->connectionName()));
    for (const char* table : {"positions_remote", "annotations"})
        if (q.exec(QStringLiteral("SELECT DISTINCT book_id FROM %1").arg(QLatin1String(table))))
            while (q.next()) ids.insert(q.value(0).toInt());
    for (LibraryBook& b : books) {
        if (!ids.contains(b.id)) continue;
        const sync::PlaceChoice place = sync::placeToOpen(library, b.id);
        if (!place.found || !place.open.read) continue;
        if (place.open.progress > 0) b.progress = place.open.progress;   // 0: not known for this place
        if (!place.open.pageLabel.isEmpty()) b.pageLabel = place.open.pageLabel;
        if (!place.open.pageCount.isEmpty()) b.pageCount = place.open.pageCount;
    }
}

}  // namespace

QString Library::canonicalPath(const QString& path)
{
    if (path.contains(QLatin1String("://"))) return path;   // an address (Android's content://…), not a path
    const QFileInfo fi(path);
    const QString c = fi.canonicalFilePath();
    return QDir::cleanPath(c.isEmpty() ? fi.absoluteFilePath() : c);
}

Library::~Library()
{
    if (!m_connection.isEmpty()) {
        {
            QSqlDatabase db = QSqlDatabase::database(m_connection, false);
            if (db.isOpen()) db.close();
        }
        QSqlDatabase::removeDatabase(m_connection);
    }
}

bool Library::open(const QString& databaseFile, QString* error)
{
    m_connection = QStringLiteral("library-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    db.setDatabaseName(databaseFile);
    if (!db.open()) {
        if (error) *error = db.lastError().text();
        return false;
    }
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
    // With the write-ahead log each change is safe from a crash of the app without waiting for the disk, which took up to
    // 0.1 s at every place, highlight and minute read (the owner's report of a laggy phone, 2026-12-28); the disk is
    // waited for when the log is written into the file.
    q.exec(s_fastWrites ? QStringLiteral("PRAGMA synchronous=OFF") : QStringLiteral("PRAGMA synchronous=NORMAL"));
    q.exec(QStringLiteral("PRAGMA temp_store=MEMORY"));   // WordLog's list of changed words
    q.exec(QStringLiteral("PRAGMA user_version"));
    const int version = q.next() ? q.value(0).toInt() : 0;
    q.finish();
    auto run = [&](const char* sql) {
        if (q.exec(QString::fromLatin1(sql))) return true;
        if (error) *error = q.lastError().text();
        return false;
    };
    // A new or older library: all its new tables, columns and triggers in one transaction. One write to disk instead
    // of one for each of dozens of steps (a new library took 5 s on a hard disk, in every test), and an upgrade cut
    // short leaves the library as it was. Undone when a step fails.
    struct Upgrade {
        QSqlDatabase& db;
        bool on = false, done = false;
        ~Upgrade()
        {
            if (on && !done) db.rollback();
        }
    } upgrade{db};
    if (version < kSchemaVersion) upgrade.on = db.transaction();
    if (version < 1) {
        if (!run("CREATE TABLE IF NOT EXISTS books ("
                 " id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, identifier TEXT, title TEXT, author TEXT, language TEXT,"
                 " added TEXT NOT NULL, last_opened TEXT)"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS positions ("
                 " book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE, spine INTEGER NOT NULL, offset INTEGER NOT NULL,"
                 " cfi TEXT, progress REAL, updated TEXT NOT NULL)"))
            return false;
    }
    if (version < 2) {
        // Appearance for one language ("lang:es") or one book ("book:12"): only the values that differ.
        if (!run("CREATE TABLE IF NOT EXISTS appearance_layers (scope TEXT PRIMARY KEY, json TEXT NOT NULL)")) return false;
    }
    if (version < 3) {
        if (!run("ALTER TABLE books ADD COLUMN finished INTEGER NOT NULL DEFAULT 0")) return false;
        if (!run("ALTER TABLE positions ADD COLUMN page_label TEXT")) return false;
        if (!run("ALTER TABLE positions ADD COLUMN page_count TEXT")) return false;
        if (!run("CREATE TABLE IF NOT EXISTS covers (book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE, png BLOB NOT NULL)"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS collections (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE COLLATE NOCASE, created TEXT NOT NULL)"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS collection_books ("
                 " collection_id INTEGER NOT NULL REFERENCES collections(id) ON DELETE CASCADE,"
                 " book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, PRIMARY KEY (collection_id, book_id))"))
            return false;
    }
    if (version < 4) {
        // Translations already looked up (any provider), so the same lookup never uses an allowance twice.
        if (!run("CREATE TABLE IF NOT EXISTS translation_cache (key TEXT PRIMARY KEY, provider TEXT NOT NULL, json TEXT NOT NULL,"
                 " created TEXT NOT NULL)"))
            return false;
    }
    if (version < 5) {
        // The word log: every word or passage looked up, one row per word (by its dictionary form), with the last
        // place it was seen. Practice cards: one per word and direction, with their spaced-repetition state.
        if (!run("CREATE TABLE IF NOT EXISTS words ("
                 " id INTEGER PRIMARY KEY, language TEXT NOT NULL, word_key TEXT NOT NULL, text TEXT NOT NULL, lemma TEXT NOT NULL DEFAULT '',"
                 " passage INTEGER NOT NULL DEFAULT 0, translation TEXT NOT NULL DEFAULT '', alternatives TEXT NOT NULL DEFAULT '[]',"
                 " part_of_speech TEXT NOT NULL DEFAULT '', definition TEXT NOT NULL DEFAULT '', sentence TEXT NOT NULL DEFAULT '',"
                 " sentence_translation TEXT NOT NULL DEFAULT '', note TEXT NOT NULL DEFAULT '', user_note TEXT NOT NULL DEFAULT '',"
                 " edited INTEGER NOT NULL DEFAULT 0, starred INTEGER NOT NULL DEFAULT 0,"
                 " book_id INTEGER REFERENCES books(id) ON DELETE SET NULL, book_title TEXT NOT NULL DEFAULT '',"
                 " spine INTEGER NOT NULL DEFAULT -1, sel_start INTEGER NOT NULL DEFAULT 0, sel_end INTEGER NOT NULL DEFAULT 0,"
                 " cfi TEXT NOT NULL DEFAULT '', page_label TEXT NOT NULL DEFAULT '', chapter TEXT NOT NULL DEFAULT '',"
                 " lookups INTEGER NOT NULL DEFAULT 1, added TEXT NOT NULL, last_seen TEXT NOT NULL, UNIQUE(language, word_key))"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS cards ("
                 " id INTEGER PRIMARY KEY, word_id INTEGER NOT NULL REFERENCES words(id) ON DELETE CASCADE, direction TEXT NOT NULL,"
                 " state INTEGER NOT NULL DEFAULT 0, step INTEGER NOT NULL DEFAULT 0, due TEXT NOT NULL, stability REAL NOT NULL DEFAULT 0,"
                 " difficulty REAL NOT NULL DEFAULT 0, reps INTEGER NOT NULL DEFAULT 0, lapses INTEGER NOT NULL DEFAULT 0,"
                 " last_review TEXT NOT NULL DEFAULT '', suspended INTEGER NOT NULL DEFAULT 0, UNIQUE(word_id, direction))"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS reviews ("
                 " id INTEGER PRIMARY KEY, card_id INTEGER NOT NULL REFERENCES cards(id) ON DELETE CASCADE, rating INTEGER NOT NULL,"
                 " state INTEGER NOT NULL, reviewed TEXT NOT NULL, elapsed_days REAL NOT NULL DEFAULT 0)"))
            return false;
    }
    if (version < 6) {
        // Highlights (with a color and an optional note) and bookmarks.
        if (!run("CREATE TABLE IF NOT EXISTS annotations ("
                 " id INTEGER PRIMARY KEY, book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, kind INTEGER NOT NULL,"
                 " spine INTEGER NOT NULL, sel_start INTEGER NOT NULL, sel_end INTEGER NOT NULL, cfi TEXT NOT NULL DEFAULT '',"
                 " text TEXT NOT NULL DEFAULT '', color TEXT NOT NULL DEFAULT '', note TEXT NOT NULL DEFAULT '',"
                 " page_label TEXT NOT NULL DEFAULT '', chapter TEXT NOT NULL DEFAULT '', created TEXT NOT NULL, modified TEXT NOT NULL)"))
            return false;
        if (!run("CREATE INDEX IF NOT EXISTS annotations_book ON annotations(book_id, spine, sel_start)")) return false;
    }
    if (version < 7) {
        // Reading time for the statistics: per book and local day, seconds read (gaps capped), pages turned forward
        // and characters read.
        if (!run("CREATE TABLE IF NOT EXISTS reading_log (book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,"
                 " day TEXT NOT NULL, seconds INTEGER NOT NULL DEFAULT 0, pages INTEGER NOT NULL DEFAULT 0, chars INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (book_id, day))"))
            return false;
    }
    if (version < 8) {
        // Each book file's fingerprint (SHA-256), to tell when a file being added is a book already in the library.
        if (!run("ALTER TABLE books ADD COLUMN content_hash TEXT NOT NULL DEFAULT ''")) return false;
        // Files found to be copies of a book in the library, so a folder check doesn't read them again.
        if (!run("CREATE TABLE IF NOT EXISTS duplicate_files (path TEXT PRIMARY KEY, book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE)"))
            return false;
    }
    if (version < 9) {
        // The language a word's saved meaning is in (the reader's language when it was saved). Every meaning saved
        // before 2026-11-24 is English: English was the only reader language until then.
        if (!run("ALTER TABLE words ADD COLUMN meaning_language TEXT NOT NULL DEFAULT 'en'")) return false;
    }
    if (version < 10) {
        // Sync between devices (Sync.h): change times, tombstones, the device's id, other devices' reading time.
        if (!sync::installSchema(db, error)) return false;
    }
    if (version < 11) {
        // A place jumped to and not read yet (Contents, Go to Page, a search, a link): kept on this device only, so it
        // never becomes the place the other devices open at (the owner's request, 2026-11-29).
        if (!run("CREATE TABLE IF NOT EXISTS positions_jump (book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,"
                 " spine INTEGER NOT NULL, offset INTEGER NOT NULL, cfi TEXT, progress REAL, page_label TEXT, page_count TEXT, updated TEXT NOT NULL)"))
            return false;
        // Sync's guards: Recently Deleted, deletions held back, Undo Last Sync, each device's own place (Sync.h).
        if (!sync::installGuards(db, error)) return false;
    }
    if (version < 12) {
        // A title and author the owner changed (Edit Details…): kept over the file's own when the book is opened or
        // added again (the owner's request, 2026-11-30). May be NULL (from a device that doesn't know it): not edited.
        // Only when missing: a library can say an older version and have it already (copied back, or a test's).
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(books)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("details_edited");
        if (!has && !run("ALTER TABLE books ADD COLUMN details_edited INTEGER DEFAULT 0")) return false;
    }
    if (version < 13) {
        // Mark as Unread (the owner's request, 2026-12-04): when the book was marked unread (a change time, Sync's
        // format). Every place read before it is forgotten, here and on the other devices. Empty or NULL: never.
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(books)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("unread_at");
        if (!has && !run("ALTER TABLE books ADD COLUMN unread_at TEXT DEFAULT ''")) return false;
    }
    if (version < 14) {
        // When a place from another device arrived (positions_remote.received, 2026-12-05). It was added inside Sync's
        // guards, which run only for a library older than version 11, so a library made before it never got the
        // column, and every merge of another device's places failed ("Parameter count mismatch": the owner's report,
        // 2026-12-06, v0.7.31 to v0.7.34). Only when missing: a library made since has it already.
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(positions_remote)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("received");
        if (!has && !run("ALTER TABLE positions_remote ADD COLUMN received TEXT NOT NULL DEFAULT ''")) return false;
    }
    if (version < 15) {
        // Each word's matching key (WordLog::matchKey): without its article, in its dictionary form ("los tobillos" ->
        // "tobillo"), so a lookup finds the word however it was read (the owner's request, 2026-12-07). This device's
        // own, never synced (a change to the words table itself would count as an edit to send).
        if (!run("CREATE TABLE IF NOT EXISTS word_norms (word_id INTEGER PRIMARY KEY REFERENCES words(id) ON DELETE CASCADE,"
                 " language TEXT NOT NULL, norm TEXT NOT NULL)"))
            return false;
        if (!run("CREATE INDEX IF NOT EXISTS word_norms_norm ON word_norms(language, norm)")) return false;
    }
    if (version < 16) {
        // What this device has done once (a one-time correction, as WordLog::lookupsFromHighlights), by name. Its own,
        // never synced.
        if (!run("CREATE TABLE IF NOT EXISTS local_state (key TEXT PRIMARY KEY, value TEXT NOT NULL DEFAULT '')")) return false;
    }
    if (version < 17) {
        // The statistics dashboard (the owner's request, 2026-12-07), from now on, on this device: the reading time by
        // hour of the day, and the flashcards gone through each day (practice no longer rates them).
        if (!run("CREATE TABLE IF NOT EXISTS reading_hours (day TEXT NOT NULL, hour INTEGER NOT NULL, seconds INTEGER NOT NULL DEFAULT 0,"
                 " PRIMARY KEY (day, hour))"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS practice_log (day TEXT PRIMARY KEY, cards INTEGER NOT NULL DEFAULT 0)")) return false;
    }
    if (version < 18) {
        // Every place a word was looked up or highlighted (the owner's request, 2026-12-08: "reveal all the locations,
        // right now it only goes to the most recent location"): a JSON list (WordLog::places), carried by sync with the
        // word and combined with the other devices' places.
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(words)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("places");
        if (!has && !run("ALTER TABLE words ADD COLUMN places TEXT NOT NULL DEFAULT '[]'")) return false;
    }
    if (version < 19) {
        // Decks: words chosen in the Word List, practised on their own (the owner's request, 2026-12-10: "highlight words
        // from my word list ... and make a flashcard set out of it ... a card deck which I can either save or just use
        // temporarily"). Synced since schema 20.
        if (!run("CREATE TABLE IF NOT EXISTS decks (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE COLLATE NOCASE, created TEXT NOT NULL)"))
            return false;
        if (!run("CREATE TABLE IF NOT EXISTS deck_words (deck_id INTEGER NOT NULL REFERENCES decks(id) ON DELETE CASCADE,"
                 " word_id INTEGER NOT NULL REFERENCES words(id) ON DELETE CASCADE, added TEXT NOT NULL, PRIMARY KEY (deck_id, word_id))"))
            return false;
    }
    if (version < 20) {
        // Decks synced (the owner's request, 2026-12-10: "yes decks should sync"): by name, and their words by key.
        if (!sync::installDeckSync(db, error)) return false;
    }
    if (version < 21) {
        // Redefine in Context (ContextMeanings): a word whose own sentence was asked, with the model and day. May be
        // NULL (from a device that doesn't know it): not asked.
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(words)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("context_checked");
        if (!has && !run("ALTER TABLE words ADD COLUMN context_checked TEXT")) return false;
    }
    if (version < 22) {
        // Where this device's screen began when its place was read (SavedPosition::screen): this device only, never
        // synced.
        if (!run("CREATE TABLE IF NOT EXISTS positions_screen (book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,"
                 " spine INTEGER NOT NULL, offset INTEGER NOT NULL, cfi TEXT)"))
            return false;
    }
    if (version < 23) {
        // Set My Place Here (the owner's request, 2026-12-17): when the place in the book was set by hand (a change
        // time, Sync's format). Every place read before it is forgotten, here and on the other devices, and marks made
        // before it don't move the place on. Empty or NULL: never.
        bool has = false;
        if (q.exec(QStringLiteral("PRAGMA table_info(books)")))
            while (q.next()) has = has || q.value(1).toString() == QLatin1String("place_set_at");
        if (!has && !run("ALTER TABLE books ADD COLUMN place_set_at TEXT DEFAULT ''")) return false;
    }
    if (version < 24) {
        // Books kept on this computer only (the owner's request, 2026-12-28: "make sure that I don't sync them and try to
        // upload them to my Google Drive by accident"). Sync sends and uploads a book by its fingerprint, and one without
        // never leaves this device: such a book's fingerprint is kept beside it (local_hash, for the words' places), and
        // the triggers put it there whatever sets it, also for a file opened from a folder kept here (local_folders, each
        // path with a slash at its end).
        QSet<QString> has;
        if (q.exec(QStringLiteral("PRAGMA table_info(books)")))
            while (q.next()) has.insert(q.value(1).toString());
        if (!has.contains(QStringLiteral("local_only")) && !run("ALTER TABLE books ADD COLUMN local_only INTEGER NOT NULL DEFAULT 0")) return false;
        if (!has.contains(QStringLiteral("local_hash")) && !run("ALTER TABLE books ADD COLUMN local_hash TEXT NOT NULL DEFAULT ''")) return false;
        if (!run("CREATE TABLE IF NOT EXISTS local_folders (path TEXT PRIMARY KEY)")) return false;
        const QString inside = QStringLiteral("EXISTS(SELECT 1 FROM local_folders f WHERE %1)").arg(QString::fromLatin1(kInFolder).arg(QStringLiteral("NEW")));
        const QString keepHere = QStringLiteral("BEGIN UPDATE books SET local_only=1, local_hash=CASE WHEN content_hash<>'' THEN content_hash ELSE local_hash END, "
                                                "content_hash='' WHERE id=NEW.id; END");
        for (const QString& sql :
             {QStringLiteral("CREATE TRIGGER IF NOT EXISTS local_only_added AFTER INSERT ON books WHEN NEW.local_only<>0 OR %1 %2").arg(inside, keepHere),
              QStringLiteral("CREATE TRIGGER IF NOT EXISTS local_only_moved AFTER UPDATE OF path ON books WHEN NEW.local_only=0 AND %1 %2").arg(inside, keepHere),
              QStringLiteral("CREATE TRIGGER IF NOT EXISTS local_only_hashed AFTER UPDATE OF content_hash ON books "
                             "WHEN NEW.local_only<>0 AND NEW.content_hash<>'' %1").arg(keepHere)})
            if (!q.exec(sql)) {
                if (error) *error = q.lastError().text();
                return false;
            }
        // Audiobooks (the owner's request, 2026-12-28): where each was left, by its folder or file. This device only.
        if (!run("CREATE TABLE IF NOT EXISTS audio_places (path TEXT PRIMARY KEY, title TEXT NOT NULL DEFAULT '', author TEXT NOT NULL DEFAULT '',"
                 " file TEXT NOT NULL DEFAULT '', ms INTEGER NOT NULL DEFAULT 0, progress REAL NOT NULL DEFAULT 0, speed INTEGER NOT NULL DEFAULT 100,"
                 " finished INTEGER NOT NULL DEFAULT 0, heard TEXT NOT NULL DEFAULT '')"))
            return false;
    }
    if (version < kSchemaVersion) {
        q.exec(QStringLiteral("PRAGMA user_version=%1").arg(kSchemaVersion));
        q.finish();
        if (upgrade.on) {
            if (!db.commit()) {
                if (error) *error = db.lastError().text();
                return false;
            }
            upgrade.done = true;
        }
    }
    sync::resetApplying(db);
    m_open = true;
    return true;
}

bool Library::setDetails(int bookId, const QString& title, const QString& author)
{
    if (!m_open || title.trimmed().isEmpty()) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE books SET title=?, author=?, details_edited=1 WHERE id=?"));
    q.addBindValue(title.trimmed());
    q.addBindValue(author.trimmed());
    q.addBindValue(bookId);
    return q.exec() && q.numRowsAffected() == 1;
}

int Library::touchBook(const QString& path, const BookMetadata& meta)
{
    const int id = addBook(path, meta, QByteArray());
    if (!id) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE books SET last_opened=? WHERE id=?"));
    q.addBindValue(nowIso());
    q.addBindValue(id);
    q.exec();
    return id;
}

int Library::addBook(const QString& path, const BookMetadata& meta, const QByteArray& coverPng, const QByteArray& contentHash)
{
    if (!m_open) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const QString p = canonicalPath(path);
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO books (path, identifier, title, author, language, added, content_hash) VALUES (?,?,?,?,?,?,?) "
                             // A title and author changed by hand stay (Edit Details…).
                             "ON CONFLICT(path) DO UPDATE SET identifier=excluded.identifier, "
                             "title=CASE WHEN COALESCE(books.details_edited, 0)<>0 THEN books.title ELSE excluded.title END, "
                             "author=CASE WHEN COALESCE(books.details_edited, 0)<>0 THEN books.author ELSE excluded.author END, "
                             "language=excluded.language, "
                             "content_hash=CASE WHEN excluded.content_hash<>'' THEN excluded.content_hash ELSE books.content_hash END"));
    q.addBindValue(p);
    q.addBindValue(meta.identifier);
    q.addBindValue(meta.title);
    q.addBindValue(meta.authors.join(QStringLiteral(", ")));
    q.addBindValue(meta.language);
    q.addBindValue(nowIso());
    q.addBindValue(contentHash.isEmpty() ? QStringLiteral("") : QString::fromLatin1(contentHash));   // never NULL (opening a book has none)
    if (!q.exec()) return 0;
    const int id = bookIdForPath(p);
    if (id && !coverPng.isEmpty()) {
        QSqlQuery c(db);
        c.prepare(QStringLiteral("INSERT INTO covers (book_id, png) VALUES (?,?) ON CONFLICT(book_id) DO UPDATE SET png=excluded.png"));
        c.addBindValue(id);
        c.addBindValue(coverPng);
        c.exec();
    }
    return id;
}

int Library::duplicateOf(const QString& path, const BookMetadata& meta, const QByteArray& contentHash)
{
    if (!m_open) return 0;
    const QString p = canonicalPath(path);
    const qint64 size = QFileInfo(path).size();
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // A copy kept on this computer only doesn't stand in the way of one that syncs: that one would never be on the other
    // devices. (Between two kept here only, the copy is found as any other.)
    q.prepare(QStringLiteral("SELECT id, path, identifier, title, author, CASE WHEN local_only<>0 THEN local_hash ELSE content_hash END, language "
                             "FROM books WHERE path<>? AND (local_only=0 OR ?)"));
    q.addBindValue(p);
    q.addBindValue(isInLocalFolder(p));
    if (!q.exec()) return 0;
    const QStringList title = matchWords(meta.title), authors = authorWords(meta.authors.join(QStringLiteral(", ")));
    const QString language = primaryLanguage(meta.language);
    QList<QPair<int, QString>> unhashed;
    int sameBook = 0;
    while (q.next()) {
        const int id = q.value(0).toInt();
        const QString otherPath = q.value(1).toString(), identifier = q.value(2).toString();
        const QString hash = q.value(5).toString();
        // The same bytes: the same file, copied or renamed.
        if (!contentHash.isEmpty() && hash == QString::fromLatin1(contentHash)) return id;
        // The same book in another file: another download of it, or the same book in another format (an EPUB and
        // a MOBI of it, an FB2 and a DOCX): the same title and the same authors. An edition in another language
        // (an English translation with the same title) is a book of its own.
        if (!sameBook && !title.isEmpty() && !authors.isEmpty() && matchWords(q.value(3).toString()) == title &&
            authorWords(q.value(4).toString()) == authors) {
            const QString otherLanguage = primaryLanguage(q.value(6).toString());
            if (language.isEmpty() || otherLanguage.isEmpty() || language == otherLanguage) sameBook = id;
        }
        // An identifier alone isn't enough (some tools give every book the same one), but with the same title
        // it is, even when one copy names no author.
        if (!sameBook && !meta.identifier.isEmpty() && identifier == meta.identifier && !title.isEmpty() &&
            matchWords(q.value(3).toString()) == title)
            sameBook = id;
        if (hash.isEmpty()) unhashed << qMakePair(id, otherPath);
    }
    if (sameBook) return sameBook;
    // Books added before fingerprints were kept: the ones with the same size get theirs now.
    if (!contentHash.isEmpty())
        for (const auto& [id, otherPath] : unhashed) {
            if (QFileInfo(otherPath).size() != size) continue;
            const QByteArray h = fileHash(otherPath);
            if (h.isEmpty()) continue;
            QSqlQuery u(QSqlDatabase::database(m_connection));
            u.prepare(QStringLiteral("UPDATE books SET content_hash=? WHERE id=?"));
            u.addBindValue(QString::fromLatin1(h));
            u.addBindValue(id);
            u.exec();
            if (h == contentHash) return id;
        }
    return 0;
}

QStringList Library::localFolders() const
{
    QStringList out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT path FROM local_folders ORDER BY path")))
        while (q.next()) out << QDir::cleanPath(q.value(0).toString());
    return out;
}

bool Library::addLocalFolder(const QString& path)
{
    if (!m_open || path.trimmed().isEmpty()) return false;
    QString p = canonicalPath(path);
    if (!p.endsWith(QLatin1Char('/'))) p += QLatin1Char('/');
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO local_folders (path) VALUES (?) ON CONFLICT(path) DO NOTHING"));
    q.addBindValue(p);
    bool ok = q.exec();
    // The books from it that are in the library already stay on this computer from now on too.
    ok = ok && q.exec(QStringLiteral("UPDATE books SET local_only=1, local_hash=content_hash, content_hash='' WHERE local_only=0 AND path NOT LIKE 'sync:%' "
                                     "AND EXISTS(SELECT 1 FROM local_folders f WHERE %1)")
                          .arg(QString::fromLatin1(kInFolder).arg(QStringLiteral("books"))));
    q.finish();
    if (!ok) {
        db.rollback();
        return false;
    }
    return db.commit();
}

void Library::removeLocalFolder(const QString& path)
{
    if (!m_open) return;
    QString p = canonicalPath(path);
    if (!p.endsWith(QLatin1Char('/'))) p += QLatin1Char('/');
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM local_folders WHERE path=?"));
    q.addBindValue(p);
    q.exec();
}

bool Library::isInLocalFolder(const QString& path) const
{
    if (!m_open) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT EXISTS(SELECT 1 FROM local_folders f, (SELECT ? AS path) b WHERE %1)").arg(QString::fromLatin1(kInFolder).arg(QStringLiteral("b"))));
    q.addBindValue(canonicalPath(path));
    return q.exec() && q.next() && q.value(0).toBool();
}

bool Library::isLocalOnly(int bookId) const
{
    if (!m_open) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT local_only FROM books WHERE id=?"));
    q.addBindValue(bookId);
    return q.exec() && q.next() && q.value(0).toInt() != 0;
}

bool Library::setLocalOnly(int bookId, bool on)
{
    if (!m_open) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // Synced from now on: its fingerprint is the one already known, or found at the next sync (fillMissingHashes).
    q.prepare(on ? QStringLiteral("UPDATE books SET local_only=1, local_hash=CASE WHEN content_hash<>'' THEN content_hash ELSE local_hash END, content_hash='' "
                                  "WHERE id=? AND local_only=0 AND path NOT LIKE 'sync:%'")
                 : QStringLiteral("UPDATE books SET local_only=0, content_hash=local_hash, local_hash='' WHERE id=? AND local_only<>0"));
    q.addBindValue(bookId);
    return q.exec() && q.numRowsAffected() == 1;
}

namespace {
AudioPlace readAudioPlace(const QSqlQuery& q)
{
    AudioPlace a;
    a.path = q.value(0).toString();
    a.title = q.value(1).toString();
    a.author = q.value(2).toString();
    a.file = q.value(3).toString();
    a.ms = q.value(4).toLongLong();
    a.progress = q.value(5).toDouble();
    a.speed = q.value(6).toInt();
    a.finished = q.value(7).toInt() != 0;
    a.heard = QDateTime::fromString(q.value(8).toString(), Qt::ISODateWithMs);
    return a;
}
constexpr const char* kAudioColumns = "SELECT path, title, author, file, ms, progress, speed, finished, heard FROM audio_places ";
}  // namespace

AudioPlace Library::audioPlace(const QString& path) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kAudioColumns) + QStringLiteral("WHERE path=?"));
    q.addBindValue(canonicalPath(path));
    return q.exec() && q.next() ? readAudioPlace(q) : AudioPlace();
}

bool Library::saveAudioPlace(const AudioPlace& a)
{
    if (!m_open || a.path.isEmpty()) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // Without a title or an author: the ones known stay.
    q.prepare(QStringLiteral("INSERT INTO audio_places (path, title, author, file, ms, progress, speed, finished, heard) VALUES (?,?,?,?,?,?,?,?,?) "
                             "ON CONFLICT(path) DO UPDATE SET title=CASE WHEN excluded.title<>'' THEN excluded.title ELSE title END, "
                             "author=CASE WHEN excluded.author<>'' THEN excluded.author ELSE author END, file=excluded.file, ms=excluded.ms, "
                             "progress=excluded.progress, speed=excluded.speed, finished=excluded.finished, heard=excluded.heard"));
    auto text = [](const QString& s) { return s.isNull() ? QStringLiteral("") : s; };   // null would be NULL
    q.addBindValue(canonicalPath(a.path));
    q.addBindValue(text(a.title));
    q.addBindValue(text(a.author));
    q.addBindValue(text(a.file));
    q.addBindValue(a.ms);
    q.addBindValue(a.progress);
    q.addBindValue(a.speed);
    q.addBindValue(a.finished ? 1 : 0);
    q.addBindValue((a.heard.isValid() ? a.heard : QDateTime::currentDateTimeUtc()).toUTC().toString(Qt::ISODateWithMs));
    return q.exec();
}

QList<AudioPlace> Library::audioPlaces(int limit) const
{
    QList<AudioPlace> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kAudioColumns) + QStringLiteral("ORDER BY heard DESC, path LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec())
        while (q.next()) out << readAudioPlace(q);
    return out;
}

void Library::removeAudioPlace(const QString& path)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM audio_places WHERE path=?"));
    q.addBindValue(canonicalPath(path));
    q.exec();
}

QSet<QString> Library::bookPaths() const
{
    QSet<QString> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT path FROM books")))
        while (q.next()) out.insert(q.value(0).toString());
    // Copies already found, while their book's own file is there (when it's gone, a copy can take its place).
    if (q.exec(QStringLiteral("SELECT d.path, b.path FROM duplicate_files d JOIN books b ON b.id = d.book_id")))
        while (q.next())
            if (QFileInfo::exists(q.value(1).toString())) out.insert(q.value(0).toString());
    return out;
}

void Library::rememberDuplicate(const QString& path, int bookId)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO duplicate_files (path, book_id) VALUES (?,?) ON CONFLICT(path) DO UPDATE SET book_id=excluded.book_id"));
    q.addBindValue(canonicalPath(path));
    q.addBindValue(bookId);
    q.exec();
}

int Library::followHome(const QString& home)
{
    if (!m_open) return 0;
    const QString path = QStringLiteral("path");
    return core::followHome(QSqlDatabase::database(m_connection), canonicalPath(home),
                            {{QStringLiteral("local_folders"), path}, {QStringLiteral("books"), path}, {QStringLiteral("duplicate_files"), path},
                             {QStringLiteral("audio_places"), path}});
}

int Library::bookIdForPath(const QString& path) const
{
    if (!m_open) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT id FROM books WHERE path=?"));
    q.addBindValue(canonicalPath(path));
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

QList<LibraryBook> Library::books(bool withElsewhere) const
{
    QList<LibraryBook> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QString::fromLatin1(kBookColumns) + (withElsewhere ? QString() : QStringLiteral("WHERE b.path NOT LIKE 'sync:%'")))) return out;
    while (q.next()) out << readBook(q);
    showPlaces(this, out);
    return out;
}

QString Library::contentHash(int bookId) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT content_hash FROM books WHERE id=?"));
    q.addBindValue(bookId);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

QList<LibraryBook> Library::recentBooks(int limit) const
{
    QList<LibraryBook> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kBookColumns) +
              QStringLiteral("WHERE b.last_opened IS NOT NULL AND b.path NOT LIKE 'sync:%' ORDER BY b.last_opened DESC LIMIT ?"));
    q.addBindValue(limit);
    if (!q.exec()) return out;
    while (q.next()) out << readBook(q);
    showPlaces(this, out);
    return out;
}

LibraryBook Library::book(int id) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QString::fromLatin1(kBookColumns) + QStringLiteral("WHERE b.id=?"));
    q.addBindValue(id);
    if (!q.exec() || !q.next()) return {};
    QList<LibraryBook> one{readBook(q)};
    showPlaces(this, one);
    return one.first();
}

QByteArray Library::cover(int bookId) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT png FROM covers WHERE book_id=?"));
    q.addBindValue(bookId);
    return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
}

void Library::setCover(int bookId, const QByteArray& png)
{
    if (!m_open || png.isEmpty()) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO covers (book_id, png) VALUES (?,?) ON CONFLICT(book_id) DO UPDATE SET png=excluded.png"));
    q.addBindValue(bookId);
    q.addBindValue(png);
    q.exec();
}

bool Library::removeBook(int bookId)
{
    if (!m_open) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM books WHERE id=?"));
    q.addBindValue(bookId);
    const bool ok = q.exec();
    setAppearanceLayer(QStringLiteral("book:%1").arg(bookId), {});
    return ok;
}

bool Library::setPath(int bookId, const QString& path)
{
    if (!m_open) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE books SET path=? WHERE id=?"));
    q.addBindValue(canonicalPath(path));
    q.addBindValue(bookId);
    return q.exec() && q.numRowsAffected() == 1;
}

void Library::setFinished(int bookId, bool finished)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE books SET finished=? WHERE id=?"));
    q.addBindValue(finished ? 1 : 0);
    q.addBindValue(bookId);
    q.exec();
}

bool Library::markUnread(int bookId)
{
    // Mark as Unread: not finished, never opened, and no place in it any more (this device's, and the places of the
    // other devices it knows of). The time travels with the book (Sync), so the other devices forget theirs too.
    // Highlights, notes, bookmarks, words and the reading time stay.
    if (!m_open || bookId <= 0) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE books SET finished=0, last_opened=NULL, unread_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id=?"));
    q.addBindValue(bookId);
    if (!q.exec() || q.numRowsAffected() != 1) {
        db.rollback();
        return false;
    }
    forgetPlacesBeforeUnread(db);
    db.commit();
    return true;
}

void Library::forgetPlacesBeforeUnread(QSqlDatabase& db)
{
    // The places read (or jumped to) before a book was marked unread, on any device: gone. A place read since stays.
    QSqlQuery q(db);
    const QString unreadAt = QStringLiteral("(SELECT COALESCE(b.unread_at, '') FROM books b WHERE b.id=%1.book_id)");
    for (const auto& [table, time] : {std::pair{QStringLiteral("positions"), QStringLiteral("sync_modified")},
                                      std::pair{QStringLiteral("positions_jump"), QStringLiteral("updated")},
                                      std::pair{QStringLiteral("positions_remote"), QStringLiteral("sync_modified")}})
        q.exec(QStringLiteral("DELETE FROM %1 WHERE %2<>'' AND %3 <= %2").arg(table, unreadAt.arg(table), time));
    // The same for a place set by hand (setPlaceHere). The place set is written just after its time, so it stays
    // (strictly before only).
    const QString setAt = QStringLiteral("(SELECT COALESCE(b.place_set_at, '') FROM books b WHERE b.id=%1.book_id)");
    for (const auto& [table, time] : {std::pair{QStringLiteral("positions"), QStringLiteral("sync_modified")},
                                      std::pair{QStringLiteral("positions_jump"), QStringLiteral("updated")},
                                      std::pair{QStringLiteral("positions_remote"), QStringLiteral("sync_modified")}})
        q.exec(QStringLiteral("DELETE FROM %1 WHERE %2<>'' AND %3 < %2").arg(table, setAt.arg(table), time));
}

bool Library::setPlaceHere(int bookId, const SavedPosition& pos)
{
    if (!m_open || bookId <= 0 || pos.position.spine < 0) return false;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    QSqlQuery q(db);
    // The time first: the place written after it is the one that stays (forgetPlacesBeforeUnread).
    q.prepare(QStringLiteral("UPDATE books SET place_set_at=strftime('%Y-%m-%dT%H:%M:%fZ','now') WHERE id=?"));
    q.addBindValue(bookId);
    if (!q.exec() || q.numRowsAffected() != 1) {
        db.rollback();
        return false;
    }
    // Every place known here from before: this device's page jumped to and its screen, and the other devices' places.
    for (const char* table : {"positions_jump", "positions_remote", "positions_screen"}) {
        q.prepare(QStringLiteral("DELETE FROM %1 WHERE book_id=?").arg(QLatin1String(table)));
        q.addBindValue(bookId);
        q.exec();
    }
    // The place itself, whatever was there (no "never backwards" here), with a new change time also when this device's
    // own place was the same one (another device's place or a mark was further on).
    q.prepare(QStringLiteral("INSERT INTO positions (book_id, spine, offset, cfi, progress, updated, page_label, page_count) VALUES (?,?,?,?,?,?,?,?) "
                             "ON CONFLICT(book_id) DO UPDATE SET spine=excluded.spine, offset=excluded.offset, cfi=excluded.cfi, "
                             "progress=excluded.progress, updated=excluded.updated, page_label=excluded.page_label, page_count=excluded.page_count"));
    q.addBindValue(bookId);
    q.addBindValue(pos.position.spine);
    q.addBindValue(pos.position.offset);
    q.addBindValue(pos.cfi);
    q.addBindValue(pos.progress);
    q.addBindValue(nowIso());
    q.addBindValue(pos.pageLabel);
    q.addBindValue(pos.pageCount);
    if (!q.exec()) {
        db.rollback();
        return false;
    }
    if (pos.screen.spine == pos.position.spine && pos.screen < pos.position) {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO positions_screen (book_id, spine, offset, cfi) VALUES (?,?,?,?)"));
        q.addBindValue(bookId);
        q.addBindValue(pos.screen.spine);
        q.addBindValue(pos.screen.offset);
        q.addBindValue(pos.screenCfi);
        q.exec();
    }
    return db.commit();
}

void Library::savePosition(int bookId, const SavedPosition& pos)
{
    if (!m_open || bookId <= 0) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // The place read never goes backwards (the owner's rule, 2026-12-13: "if I have read the first 10 pages ... it
    // should never put me at page 5", also after going back to page 5 and marking it up): a place read behind the one
    // kept is this device's place to come back to, as a page jumped to is, and the place read stays. Mark as Unread
    // starts the book over (markUnread).
    bool read = pos.read;
    if (read) {
        q.prepare(QStringLiteral("SELECT spine, offset FROM positions WHERE book_id=?"));
        q.addBindValue(bookId);
        if (q.exec() && q.next() && pos.position < Position{q.value(0).toInt(), q.value(1).toInt()}) read = false;
    }
    if (!read) {
        // Jumped to, not read yet: this device's own place to come back to, never sent to the others.
        // Its time in the change times' own format (milliseconds), so it compares with the places read (Sync).
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO positions_jump (book_id, spine, offset, cfi, progress, page_label, page_count, updated) "
                                 "VALUES (?,?,?,?,?,?,?,strftime('%Y-%m-%dT%H:%M:%fZ','now'))"));
        q.addBindValue(bookId);
        q.addBindValue(pos.position.spine);
        q.addBindValue(pos.position.offset);
        q.addBindValue(pos.cfi);
        q.addBindValue(pos.progress);
        q.addBindValue(pos.pageLabel);
        q.addBindValue(pos.pageCount);
        q.exec();
        return;
    }
    q.prepare(QStringLiteral("DELETE FROM positions_jump WHERE book_id=?"));
    q.addBindValue(bookId);
    q.exec();
    q.prepare(QStringLiteral("INSERT INTO positions (book_id, spine, offset, cfi, progress, updated, page_label, page_count) VALUES (?,?,?,?,?,?,?,?) "
                             "ON CONFLICT(book_id) DO UPDATE SET spine=excluded.spine, offset=excluded.offset, cfi=excluded.cfi, "
                             "progress=excluded.progress, updated=excluded.updated, page_label=excluded.page_label, page_count=excluded.page_count "
                             // The same place again changes nothing (for Sync, it isn't a newer place).
                             "WHERE positions.spine<>excluded.spine OR positions.offset<>excluded.offset OR positions.cfi IS NOT excluded.cfi "
                             "OR positions.progress IS NOT excluded.progress OR positions.page_label IS NOT excluded.page_label "
                             "OR positions.page_count IS NOT excluded.page_count"));
    q.addBindValue(bookId);
    q.addBindValue(pos.position.spine);
    q.addBindValue(pos.position.offset);
    q.addBindValue(pos.cfi);
    q.addBindValue(pos.progress);
    q.addBindValue(nowIso());
    q.addBindValue(pos.pageLabel);
    q.addBindValue(pos.pageCount);
    q.exec();
    // The screen it was read on, when the place is further down it.
    if (pos.screen.spine == pos.position.spine && pos.screen < pos.position) {
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO positions_screen (book_id, spine, offset, cfi) VALUES (?,?,?,?)"));
        q.addBindValue(bookId);
        q.addBindValue(pos.screen.spine);
        q.addBindValue(pos.screen.offset);
        q.addBindValue(pos.screenCfi);
    } else {
        q.prepare(QStringLiteral("DELETE FROM positions_screen WHERE book_id=?"));
        q.addBindValue(bookId);
    }
    q.exec();
}

bool Library::loadPosition(int bookId, SavedPosition* pos) const
{
    if (!m_open || bookId <= 0) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // A place jumped to (and not read yet) is newer than the place read: this device was there last.
    q.prepare(QStringLiteral("SELECT spine, offset, cfi, progress, COALESCE(page_label, ''), COALESCE(page_count, ''), 0 FROM positions_jump WHERE book_id=? "
                             "UNION ALL SELECT spine, offset, cfi, progress, COALESCE(page_label, ''), COALESCE(page_count, ''), 1 FROM positions WHERE book_id=?"));
    q.addBindValue(bookId);
    q.addBindValue(bookId);
    if (!q.exec() || !q.next()) return false;
    pos->read = q.value(6).toInt() != 0;
    pos->position = {q.value(0).toInt(), q.value(1).toInt()};
    pos->cfi = q.value(2).toString();
    pos->progress = q.value(3).toDouble();
    pos->pageLabel = q.value(4).toString();
    pos->pageCount = q.value(5).toString();
    return true;
}

QList<Collection> Library::collections() const
{
    QList<Collection> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QStringLiteral("SELECT c.id, c.name, COUNT(cb.book_id), c.created FROM collections c LEFT JOIN collection_books cb ON cb.collection_id = c.id "
                               "GROUP BY c.id ORDER BY c.name COLLATE NOCASE")))
        return out;
    while (q.next()) out << Collection{q.value(0).toInt(), q.value(1).toString(), q.value(2).toInt(), q.value(3).toString()};
    return out;
}

int Library::createCollection(const QString& name)
{
    const QString n = name.simplified();
    if (!m_open || n.isEmpty()) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO collections (name, created) VALUES (?,?)"));
    q.addBindValue(n);
    q.addBindValue(nowIso());
    if (!q.exec()) return 0;
    return q.lastInsertId().toInt();
}

bool Library::renameCollection(int id, const QString& name)
{
    const QString n = name.simplified();
    if (!m_open || n.isEmpty()) return false;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("UPDATE collections SET name=? WHERE id=?"));
    q.addBindValue(n);
    q.addBindValue(id);
    return q.exec() && q.numRowsAffected() == 1;
}

void Library::deleteCollection(int id)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("DELETE FROM collections WHERE id=?"));
    q.addBindValue(id);
    q.exec();
}

void Library::addToCollection(int collectionId, const QList<int>& bookIds)
{
    if (!m_open || bookIds.isEmpty()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const bool own = bookIds.size() > 1 && db.transaction();   // inside another one: part of that
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO collection_books (collection_id, book_id) VALUES (?,?)"));
        for (int id : bookIds) {
            q.bindValue(0, collectionId);
            q.bindValue(1, id);
            q.exec();   // a book removed meanwhile is left out
        }
    }
    if (own) db.commit();
}

void Library::removeFromCollection(int collectionId, const QList<int>& bookIds)
{
    if (!m_open || bookIds.isEmpty()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    const bool own = bookIds.size() > 1 && db.transaction();
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM collection_books WHERE collection_id=? AND book_id=?"));
        for (int id : bookIds) {
            q.bindValue(0, collectionId);
            q.bindValue(1, id);
            q.exec();
        }
    }
    if (own) db.commit();
}

QHash<int, QSet<int>> Library::collectionMembers() const
{
    QHash<int, QSet<int>> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QStringLiteral("SELECT collection_id, book_id FROM collection_books"))) return out;
    while (q.next()) out[q.value(0).toInt()].insert(q.value(1).toInt());
    return out;
}

QJsonObject Library::appearanceLayer(const QString& scope) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT json FROM appearance_layers WHERE scope=?"));
    q.addBindValue(scope);
    if (!q.exec() || !q.next()) return {};
    return QJsonDocument::fromJson(q.value(0).toString().toUtf8()).object();
}

QJsonObject Library::cachedTranslation(const QString& key, QString* provider) const
{
    if (!m_open) return {};
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT json, provider FROM translation_cache WHERE key=?"));
    q.addBindValue(key);
    if (!q.exec() || !q.next()) return {};
    if (provider) *provider = q.value(1).toString();
    return QJsonDocument::fromJson(q.value(0).toString().toUtf8()).object();
}

void Library::cacheTranslation(const QString& key, const QString& provider, const QJsonObject& result)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO translation_cache (key, provider, json, created) VALUES (?,?,?,?)"
                             " ON CONFLICT(key) DO UPDATE SET provider=excluded.provider, json=excluded.json, created=excluded.created"));
    q.addBindValue(key);
    q.addBindValue(provider);
    q.addBindValue(QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)));
    q.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    q.exec();
}

int Library::cachedTranslationCount() const
{
    if (!m_open) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM translation_cache")) && q.next() ? q.value(0).toInt() : 0;
}

void Library::setAppearanceLayer(const QString& scope, const QJsonObject& layer)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (layer.isEmpty()) {
        q.prepare(QStringLiteral("DELETE FROM appearance_layers WHERE scope=?"));
        q.addBindValue(scope);
    } else {
        q.prepare(QStringLiteral("INSERT INTO appearance_layers (scope, json) VALUES (?,?) ON CONFLICT(scope) DO UPDATE SET json=excluded.json"));
        q.addBindValue(scope);
        q.addBindValue(QString::fromUtf8(QJsonDocument(layer).toJson(QJsonDocument::Compact)));
    }
    q.exec();
}

}  // namespace core
