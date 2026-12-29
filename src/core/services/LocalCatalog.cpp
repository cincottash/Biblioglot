#include "LocalCatalog.h"

#include "Library.h"
#include "MovedHome.h"

#include "core/format/FormatPlugin.h"
#include "core/practice/Answer.h"

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTimeZone>
#include <QUuid>
#include <QVariant>

#include <utility>

namespace core {

namespace {

constexpr int kSchemaVersion = 1;
constexpr int kBatch = 2000;   // items written at a time: the window's own reads and writes wait a few hundredths of a second at most

constexpr const char* kMembers[] = {
    "CREATE TABLE IF NOT EXISTS collections (id INTEGER PRIMARY KEY, made TEXT NOT NULL)",
    "CREATE TABLE IF NOT EXISTS members (collection_id INTEGER NOT NULL REFERENCES collections(id) ON DELETE CASCADE, "
    "item_id INTEGER NOT NULL REFERENCES items(id) ON DELETE CASCADE, PRIMARY KEY (collection_id, item_id)) WITHOUT ROWID",
    "CREATE INDEX IF NOT EXISTS members_item ON members(item_id)"};

// A database connection of its own for each thread that uses the file.
class Connection {
public:
    explicit Connection(const QString& file) : m_name(QStringLiteral("catalog-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        db.setDatabaseName(file);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=10000"));
        m_open = db.open();
        if (!m_open) return;
        QSqlQuery q(db);
        q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        q.exec(QStringLiteral("PRAGMA foreign_keys=ON"));
        // The list can be made again from the folders: a power cut may cost the last few items, never the file.
        q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    }
    ~Connection()
    {
        if (m_name.isEmpty()) return;
        {
            QSqlDatabase db = QSqlDatabase::database(m_name, false);
            if (db.isOpen()) db.close();
        }
        QSqlDatabase::removeDatabase(m_name);
    }
    Connection(const Connection&) = delete;
    Connection& operator=(const Connection&) = delete;
    bool isOpen() const { return m_open; }
    QSqlDatabase db() const { return QSqlDatabase::database(m_name); }
    QString release()   // the caller closes it
    {
        return std::exchange(m_name, QString());
    }

private:
    QString m_name;
    bool m_open = false;
};

// Letters without accents or case, one kind of apostrophe: what a search is compared with.
QString folded(const QString& s)
{
    QString f = practice::foldAccents(s).toCaseFolded();
    f.replace(QChar(0x2019), QLatin1Char('\'')).replace(QChar(0x2018), QLatin1Char('\''));
    return f.simplified();
}

// The order of titles and authors as text SQLite compares byte by byte: letters and digits only, numbers by their size
// ("Volume 2" before "Volume 10"). A title without either comes last.
QString orderKey(const QString& s);
// Authors by their last name, those without one last.
QString authorKey(const QString& author)
{
    return author.isEmpty() ? QString(QChar(0xFFFD))
                            : orderKey(author.section(QStringLiteral(", "), 0, 0).section(QLatin1Char(' '), -1) + QLatin1Char(' ') + author);
}

QString orderKey(const QString& s)
{
    const QString f = folded(s);
    QString out;
    for (qsizetype i = 0; i < f.size(); ++i) {
        const QChar c = f.at(i);
        if (c.isDigit()) {
            qsizetype e = i;
            while (e < f.size() && f.at(e).isDigit()) ++e;
            while (i < e - 1 && f.at(i) == QLatin1Char('0')) ++i;
            out += f.mid(i, e - i).rightJustified(8, QLatin1Char('0'));
            i = e - 1;
        } else if (c.isLetter() || c.isSurrogate()) {
            out += c;
        } else if (!out.isEmpty() && !out.endsWith(QLatin1Char(' '))) {
            out += QLatin1Char(' ');
        }
    }
    return out.isEmpty() ? QString(QChar(0xFFFD)) : out.trimmed();
}

QString suffixOf(const QString& path)
{
    const qsizetype dot = path.lastIndexOf(QLatin1Char('.')), slash = path.lastIndexOf(QLatin1Char('/'));
    return dot > slash + 1 ? path.mid(dot + 1).toLower() : QString();
}

QString baseName(const QString& path)   // the name without its folders and its extension
{
    const QString name = path.mid(path.lastIndexOf(QLatin1Char('/')) + 1);
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? name.left(dot) : name;
}

QString parentOf(const QString& path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

// The folder that is the audiobook a file belongs to: a numbered one ("Emma (158)/mp3/01.mp3"), else the file's own, past
// folders that only name a format or a part of it ("Emma/CD 2/01.mp3").
QString audiobookFolder(const QString& file)
{
    static const QRegularExpression numbered(QStringLiteral("\\(\\d+\\)$"));
    static const QRegularExpression partOnly(QStringLiteral("^(?:mp3|m4b|m4a|aac|ogg|oga|opus|spx|speex|flac|wav|audio|\\d+ ?kb(?:ps)?(?: ?mp3)?|"
                                                            "(?:cd|dis[ck]|part|parte|teil|vol|volume)[ ._-]*\\d+)$"),
                                             QRegularExpression::CaseInsensitiveOption);
    const QString own = parentOf(file);
    for (QString f = own; !f.isEmpty(); f = parentOf(f))
        if (numbered.match(f).hasMatch()) return f;
    QString f = own;
    while (!f.isEmpty() && partOnly.match(f.mid(f.lastIndexOf(QLatin1Char('/')) + 1)).hasMatch() && !parentOf(f).isEmpty()) f = parentOf(f);
    return f;
}

// A folder's own name: "C:/Audiobooks/Emma" or Android's ".../tree/primary%3AAudiobooks%2FEmma" are both "Emma".
QString folderName(const QString& path)
{
    if (!path.contains(QLatin1String("://"))) return QFileInfo(path).fileName();
    const QString last = QUrl::fromPercentEncoding(path.mid(path.lastIndexOf(QLatin1Char('/')) + 1).toUtf8());
    return last.mid(qMax(last.lastIndexOf(QLatin1Char('/')), last.lastIndexOf(QLatin1Char(':'))) + 1);
}

bool listFiles(const QString& folder, const std::function<bool(const LocalCatalog::File&)>& found)
{
    const QDir root(folder);
    if (!QFileInfo(folder).isDir()) return false;
    QDirIterator it(folder, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo fi = it.nextFileInfo();   // its size and time came with the folder's list: no file is opened
        if (!found({root.relativeFilePath(fi.filePath()), fi.size(), fi.lastModified(QTimeZone::UTC).toSecsSinceEpoch()})) return true;
    }
    return QFileInfo(folder).isDir();   // not unplugged half-way
}

QString gutenbergList(const QString& folder)
{
    if (folder.contains(QLatin1String("://"))) return {};
    QDir d(folder);
    for (int up = 0; up < 3; ++up) {
        const QString f = d.filePath(QStringLiteral("pg_catalog.csv"));
        if (QFileInfo::exists(f)) return f;
        if (!d.cdUp()) break;
    }
    return {};
}

constexpr const char* kItemColumns = "SELECT i.id, i.kind, f.path, i.path, i.title, i.author, i.language, i.number, i.size, i.files "
                                     "FROM items i JOIN folders f ON f.id=i.folder_id ";

CatalogItem readItem(const QSqlQuery& q)
{
    CatalogItem i;
    i.id = q.value(0).toLongLong();
    i.kind = CatalogItem::Kind(q.value(1).toInt());
    const QString root = q.value(2).toString(), path = q.value(3).toString();
    i.path = path.isEmpty() ? root : root.endsWith(QLatin1Char('/')) ? root + path : root + QLatin1Char('/') + path;
    i.title = q.value(4).toString();
    i.author = q.value(5).toString();
    i.language = q.value(6).toString();
    i.number = q.value(7).toInt();
    i.size = q.value(8).toLongLong();
    i.files = q.value(9).toInt();
    return i;
}

}  // namespace

CatalogKey CatalogKey::of(CatalogQuery::Sort sort, const QString& title, const QString& author, const QString& language)
{
    switch (sort) {
    case CatalogQuery::Author: return {authorKey(author), orderKey(title)};
    case CatalogQuery::Language: return {language, orderKey(title)};
    default: return {orderKey(title), QString()};
    }
}

LocalCatalog::LocalCatalog(QObject* parent) : QObject(parent), m_lister(listFiles)
{
    m_pool.setMaxThreadCount(1);   // one folder at a time: a hard disk reads two at once more slowly than one after the other
}

LocalCatalog::~LocalCatalog()
{
    stop();
    m_pool.waitForDone();
    if (m_connection.isEmpty()) return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isOpen()) db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

bool LocalCatalog::open(const QString& databaseFile, QString* error)
{
    if (m_open) return databaseFile == m_file;
    Connection c(databaseFile);
    QSqlDatabase db = c.db();
    auto fail = [&](const QString& e) {
        if (error) *error = e;
        return false;
    };
    if (!c.isOpen()) return fail(db.lastError().text());
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA user_version"));
    const int version = q.next() ? q.value(0).toInt() : 0;
    q.finish();
    if (version != kSchemaVersion) {
        // Another version's list: the folders stay, their items are looked for again.
        db.transaction();
        for (const char* sql : {"CREATE TABLE IF NOT EXISTS folders (id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, scanned TEXT NOT NULL DEFAULT '', "
                                "list_stamp TEXT NOT NULL DEFAULT '', only_kind INTEGER NOT NULL DEFAULT -1, watched INTEGER NOT NULL DEFAULT 1)",
                                "DROP TABLE IF EXISTS items",
                                "UPDATE folders SET scanned='', list_stamp=''",
                                "CREATE TABLE items (id INTEGER PRIMARY KEY, folder_id INTEGER NOT NULL REFERENCES folders(id) ON DELETE CASCADE, "
                                "kind INTEGER NOT NULL, path TEXT NOT NULL, title TEXT NOT NULL, author TEXT NOT NULL, language TEXT NOT NULL, "
                                "number INTEGER NOT NULL, size INTEGER NOT NULL, modified INTEGER NOT NULL, files INTEGER NOT NULL, "
                                "search TEXT NOT NULL, title_key TEXT NOT NULL, author_key TEXT NOT NULL, UNIQUE(folder_id, path))",
                                // Each order holds what find() asks about too, so a search reads only the index: with
                                // 78,000 books that is quick enough for every letter typed.
                                "CREATE INDEX items_title ON items(title_key, kind, language, folder_id, search)",
                                "CREATE INDEX items_author ON items(author_key, title_key, kind, language, folder_id, search)",
                                "CREATE INDEX items_newest ON items(number, modified, kind, language, folder_id, search)",
                                "CREATE INDEX items_folder ON items(folder_id, kind)",
                                "CREATE INDEX items_language ON items(kind, language)"})
            if (!q.exec(QString::fromLatin1(sql))) {
                const QString e = q.lastError().text();
                q.finish();
                db.rollback();
                return fail(e);
            }
        q.exec(QStringLiteral("PRAGMA user_version=%1").arg(kSchemaVersion));
        q.finish();
        if (!db.commit()) return fail(db.lastError().text());
    }
    // Beside the items, whatever version made them: an older Biblioglot opening the list again leaves these alone. (They
    // are the reader's own choices, not found in the folders: a version that makes the items again has to carry them over,
    // by folder and path.)
    for (const char* sql : kMembers)
        if (!q.exec(QString::fromLatin1(sql))) return fail(q.lastError().text());
    q.finish();
    m_file = databaseFile;
    m_connection = c.release();
    m_open = true;
    return true;
}

int LocalCatalog::followHome(const QString& home)
{
    if (!m_open) return 0;
    return core::followHome(QSqlDatabase::database(m_connection), Library::canonicalPath(home), {{QStringLiteral("folders"), QStringLiteral("path")}});
}

QList<CatalogFolder> LocalCatalog::folders() const
{
    QList<CatalogFolder> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (!q.exec(QStringLiteral("SELECT id, path, scanned, (SELECT COUNT(*) FROM items i WHERE i.folder_id=f.id AND i.kind=0), "
                               "(SELECT COUNT(*) FROM items i WHERE i.folder_id=f.id AND i.kind=1), only_kind, watched, list_stamp<>'' FROM folders f ORDER BY path")))
        return out;
    while (q.next())
        out << CatalogFolder{q.value(0).toLongLong(), q.value(1).toString(), q.value(3).toInt(), q.value(4).toInt(),
                             QDateTime::fromString(q.value(2).toString(), Qt::ISODate), q.value(5).toInt(), q.value(6).toBool(), q.value(7).toBool()};
    return out;
}

QString CatalogFolder::name() const
{
    if (gutenberg) return QStringLiteral("Project Gutenberg");
    const QString n = folderName(path);
    return n.isEmpty() ? path : n;   // a whole drive
}

qint64 LocalCatalog::addFolder(const QString& path, int only, bool watched)
{
    if (!m_open || path.trimmed().isEmpty()) return 0;
    const QString p = Library::canonicalPath(path);
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("INSERT INTO folders (path, only_kind, watched) VALUES (?,?,?) ON CONFLICT(path) DO UPDATE SET only_kind=excluded.only_kind, "
                             "watched=excluded.watched"));
    q.addBindValue(p);
    q.addBindValue(only);
    q.addBindValue(watched ? 1 : 0);
    if (!q.exec()) return 0;
    q.prepare(QStringLiteral("SELECT id FROM folders WHERE path=?"));
    q.addBindValue(p);
    return q.exec() && q.next() ? q.value(0).toLongLong() : 0;
}

void LocalCatalog::removeFolder(qint64 id)
{
    if (!m_open) return;
    // A look through this folder that is still running ends first: it writes batch after batch, and taking the folder off
    // the list would wait its turn between them, seconds with a large folder.
    for (const auto& look : m_looks.values(id)) *look = true;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    // Its items leave every index: with room for those in memory 78,000 of them take half a second, not five and a half.
    // The file itself is brought up to date in the background: a busy hard disk takes its time over that.
    q.exec(QStringLiteral("PRAGMA cache_size=-65536"));
    q.finish();
    q.exec(QStringLiteral("PRAGMA wal_autocheckpoint=0"));
    q.finish();
    q.prepare(QStringLiteral("DELETE FROM folders WHERE id=?"));
    q.addBindValue(id);
    q.exec();
    q.finish();
    q.exec(QStringLiteral("PRAGMA cache_size=-2000"));
    q.finish();
    q.exec(QStringLiteral("PRAGMA shrink_memory"));
    q.finish();
    q.exec(QStringLiteral("PRAGMA wal_autocheckpoint=1000"));
    m_pool.start([file = m_file] {
        Connection c(file);
        if (!c.isOpen()) return;
        QSqlQuery w(c.db());
        w.exec(QStringLiteral("PRAGMA wal_checkpoint"));
    });
}

void LocalCatalog::scan(qint64 folderId)
{
    if (!m_open || folderId <= 0) return;
    ++m_running;
    const auto stopped = std::make_shared<std::atomic<bool>>(false);
    m_looks.insert(folderId, stopped);
    m_pool.start([this, folderId, stopped] {
        const CatalogScan r = look(m_file, folderId, m_lister, *stopped, [this, folderId](int found) { emit progress(folderId, found); });
        QMetaObject::invokeMethod(
            this,
            [this, folderId, r, stopped] {
                --m_running;
                m_looks.remove(folderId, stopped);
                emit scanned(folderId, r);
            },
            Qt::QueuedConnection);
    });
}

void LocalCatalog::stop()
{
    for (const auto& look : std::as_const(m_looks)) *look = true;
}

CatalogScan LocalCatalog::look(const QString& databaseFile, qint64 folderId, const Lister& lister, const std::atomic<bool>& stop,
                               const std::function<void(int)>& progress)
{
    CatalogScan r;
    Connection c(databaseFile);
    QSqlDatabase db = c.db();
    auto fail = [&](const QString& e) {
        r.outcome = CatalogScan::Failed;
        r.error = e;
        return r;
    };
    if (!c.isOpen()) return fail(db.lastError().text());
    QSqlQuery q(db);
    // Tens of thousands of new items land all over the indexes: with room for them in memory (64 MB) and the file itself
    // brought up to date rarely, a page is written once or twice instead of with nearly every batch.
    q.exec(QStringLiteral("PRAGMA cache_size=-65536"));
    q.exec(QStringLiteral("PRAGMA wal_autocheckpoint=32768"));
    q.finish();
    q.prepare(QStringLiteral("SELECT path, list_stamp, only_kind FROM folders WHERE id=?"));
    q.addBindValue(folderId);
    if (!q.exec() || !q.next()) {
        r.outcome = CatalogScan::Stopped;   // taken off the list meanwhile
        return r;
    }
    const QString root = q.value(0).toString(), oldStamp = q.value(1).toString();
    const int only = q.value(2).toInt();
    q.finish();

    // Project Gutenberg's list, when it is there. Another edition of it: every title is looked up again.
    const QString listFile = gutenbergList(root);
    QString stamp;
    QHash<int, Row> list;
    if (!listFile.isEmpty()) {
        const QFileInfo fi(listFile);
        list = readGutenbergList(listFile);
        if (!list.isEmpty()) stamp = QStringLiteral("%1|%2").arg(fi.size()).arg(fi.lastModified(QTimeZone::UTC).toSecsSinceEpoch());
    }
    r.gutenbergList = !list.isEmpty();

    struct Known {
        qint64 id = 0, size = 0, modified = 0;
        int kind = 0, files = 0;
        bool seen = false;
    };
    QHash<QString, Known> known;
    q.prepare(QStringLiteral("SELECT id, path, size, modified, kind, files FROM items WHERE folder_id=?"));
    q.addBindValue(folderId);
    if (!q.exec()) return fail(q.lastError().text());
    while (q.next())
        known.insert(q.value(1).toString(), {q.value(0).toLongLong(), q.value(2).toLongLong(), q.value(3).toLongLong(), q.value(4).toInt(), q.value(5).toInt()});
    q.finish();

    struct Found {
        CatalogItem::Kind kind = CatalogItem::Book;
        File file;
        int files = 1;
        QString name;   // what the title is read from
    };
    QList<Found> batch;
    QSet<int> numbers;   // a book found once at its number (Gutenberg's own list), its other editions left out
    int found = 0;
    QElapsedTimer sinceProgress;
    sinceProgress.start();
    bool folderGone = false;
    QString writeError;
    auto write = [&]() -> bool {
        if (batch.isEmpty()) return true;
        db.transaction();
        {
            QSqlQuery w(db);
            w.prepare(QStringLiteral("INSERT INTO items (folder_id, kind, path, title, author, language, number, size, modified, files, search, title_key, author_key) "
                                     "VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(folder_id, path) DO UPDATE SET kind=excluded.kind, title=excluded.title, "
                                     "author=excluded.author, language=excluded.language, number=excluded.number, size=excluded.size, "
                                     "modified=excluded.modified, files=excluded.files, search=excluded.search, title_key=excluded.title_key, "
                                     "author_key=excluded.author_key"));
            for (const Found& f : std::as_const(batch)) {
                Name n = fromFileName(f.name);
                QString language;
                int number = 0;
                if (const auto row = list.constFind(n.number); n.number > 0 && row != list.constEnd()) {
                    number = n.number;
                    if (!row->title.isEmpty()) n.title = row->title;
                    n.author = row->author;
                    language = row->language;
                }
                w.bindValue(0, folderId);
                w.bindValue(1, int(f.kind));
                w.bindValue(2, f.file.path.isNull() ? QStringLiteral("") : f.file.path);
                w.bindValue(3, n.title.isNull() ? QStringLiteral("") : n.title);
                w.bindValue(4, n.author.isNull() ? QStringLiteral("") : n.author);
                w.bindValue(5, language.isNull() ? QStringLiteral("") : language);
                w.bindValue(6, number);
                w.bindValue(7, f.file.size);
                w.bindValue(8, f.file.modified);
                w.bindValue(9, f.files);
                w.bindValue(10, folded(n.title + QLatin1Char(' ') + n.author + (number ? QStringLiteral(" %1").arg(number) : QString())));
                w.bindValue(11, orderKey(n.title));
                w.bindValue(12, authorKey(n.author));
                if (!w.exec()) {
                    writeError = w.lastError().text();
                    break;
                }
            }
        }
        if (!writeError.isEmpty()) {
            db.rollback();
            QSqlQuery there(db);
            there.prepare(QStringLiteral("SELECT 1 FROM folders WHERE id=?"));
            there.addBindValue(folderId);
            folderGone = there.exec() && !there.next();
            return false;
        }
        db.commit();
        batch.clear();
        return true;
    };
    // One item there: new, changed, or as it was.
    auto take = [&](const Found& f) -> bool {
        if (only >= 0 && int(f.kind) != only) return true;   // the folder is there for the other kind
        ++found;
        const auto k = known.find(f.file.path);
        if (k != known.end()) {
            k->seen = true;
            const bool same = k->size == f.file.size && k->modified == f.file.modified && k->files == f.files && k->kind == int(f.kind);
            if (same && stamp == oldStamp) return true;
            if (!same) ++r.changed;
        } else {
            ++r.added;
        }
        batch << f;
        return batch.size() < kBatch || write();
    };

    const QStringList bookSuffixes = FormatRegistry::instance().fileSuffixes(), soundSuffixes = audioSuffixes();
    const QSet<QString> books(bookSuffixes.begin(), bookSuffixes.end()), sounds(soundSuffixes.begin(), soundSuffixes.end());
    // Files that are as often a note beside a book or an audiobook as a book: decided when all are known.
    const QSet<QString> maybeNotes{QStringLiteral("txt"), QStringLiteral("text"), QStringLiteral("md"),   QStringLiteral("markdown"),
                                   QStringLiteral("htm"), QStringLiteral("html"), QStringLiteral("xhtml")};
    QMap<QString, Found> audiobooks;   // by folder (or by file: a whole audiobook in one .m4b)
    QList<Found> notes;
    bool writing = true;
    const bool complete = lister(root, [&](const File& f) -> bool {
        if (stop) return false;
        const QString suffix = suffixOf(f.path);
        if (sounds.contains(suffix)) {
            const QString folder = audiobookFolder(f.path);
            static const QRegularExpression numbered(QStringLiteral("\\(\\d+\\)$"));
            const bool whole = suffix == QLatin1String("m4b") && !numbered.match(folder).hasMatch();
            Found& a = audiobooks[whole ? f.path : folder];
            a.kind = CatalogItem::Audiobook;
            a.files = a.name.isEmpty() ? 1 : a.files + 1;
            a.file.path = whole ? f.path : folder;
            a.file.size += f.size;
            a.file.modified = qMax(a.file.modified, f.modified);
            a.name = whole ? baseName(f.path) : folder.isEmpty() ? folderName(root) : folder.mid(folder.lastIndexOf(QLatin1Char('/')) + 1);
            if (a.name.isEmpty()) a.name = root;
        } else if (books.contains(suffix)) {
            Found b;
            b.file = f;
            b.name = baseName(f.path);
            if (maybeNotes.contains(suffix)) {
                notes << b;
            } else {
                // The same book again beside the main folders ("original-pictures", "pdf-and-text-only"): once.
                if (!list.isEmpty())
                    if (const int number = fromFileName(b.name).number; number > 0 && list.contains(number)) {
                        if (numbers.contains(number)) return true;
                        numbers.insert(number);
                    }
                writing = take(b);
            }
        }
        if (sinceProgress.elapsed() > 200) {
            sinceProgress.restart();
            progress(found + (only == CatalogItem::Book ? 0 : int(audiobooks.size())));
        }
        return writing;
    });
    if (writing && !stop) {
        for (auto it = audiobooks.cbegin(); writing && !stop && it != audiobooks.cend(); ++it) writing = take(it.value());
        for (const Found& n : std::as_const(notes)) {
            if (!writing || stop) break;
            bool beside = audiobooks.contains(QString());
            for (QString f = parentOf(n.file.path); !beside && !f.isEmpty(); f = parentOf(f)) beside = audiobooks.contains(f);
            if (!beside) writing = take(n);
        }
    }
    if (writing) writing = write();
    if (!writing) {
        if (folderGone) {
            r.outcome = CatalogScan::Stopped;
            return r;
        }
        return fail(writeError);
    }
    progress(found);
    r.items = found;
    if (stop) {
        r.outcome = CatalogScan::Stopped;
        return r;
    }
    if (!complete) {   // not there, or no longer there: what it had stays listed
        r.outcome = CatalogScan::Missing;
        return r;
    }

    db.transaction();
    {
        QSqlQuery d(db);
        d.prepare(QStringLiteral("DELETE FROM items WHERE id=?"));
        for (const Known& k : std::as_const(known)) {
            if (k.seen) continue;
            d.bindValue(0, k.id);
            if (d.exec()) ++r.removed;
        }
        d.prepare(QStringLiteral("UPDATE folders SET scanned=?, list_stamp=? WHERE id=?"));
        d.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
        d.addBindValue(stamp.isNull() ? QStringLiteral("") : stamp);
        d.addBindValue(folderId);
        d.exec();
        d.exec(QStringLiteral("PRAGMA optimize"));
    }
    if (!db.commit()) return fail(db.lastError().text());
    if (r.added + r.changed + r.removed > 0) {
        q.exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));   // the file up to date, and its journal small again
        q.finish();
    }
    return r;
}

QList<qint64> LocalCatalog::find(const CatalogQuery& query, const QList<CatalogKey>& among, QList<int>* places) const
{
    QList<qint64> out;
    if (places) *places = QList<int>(among.size(), 0);
    if (!m_open) return out;
    QStringList where;
    QVariantList values;
    if (query.kind >= 0) {
        where << QStringLiteral("kind=?");
        values << query.kind;
    }
    if (!query.language.isEmpty()) {
        where << QStringLiteral("language=?");
        values << query.language;
    }
    if (query.folder > 0) {
        where << QStringLiteral("folder_id=?");
        values << query.folder;
    }
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.setForwardOnly(true);
    // A small collection's few books are looked up and sorted; a big one is a look along the index as any other.
    bool few = false;
    if (query.collection > 0) {
        q.prepare(QStringLiteral("SELECT COUNT(*) FROM (SELECT 1 FROM members WHERE collection_id=? LIMIT 3000)"));
        q.addBindValue(query.collection);
        few = q.exec() && q.next() && q.value(0).toInt() < 3000;
        q.finish();
        where << (few ? QStringLiteral("id IN (SELECT item_id FROM members WHERE collection_id=?)")
                      : QStringLiteral("EXISTS (SELECT 1 FROM members WHERE collection_id=? AND item_id=items.id)"));
        values << query.collection;
    }
    if (query.notIn > 0) {
        where << QStringLiteral("NOT EXISTS (SELECT 1 FROM members WHERE collection_id=? AND item_id=items.id)");
        values << query.notIn;
    }
    for (const QString& word : folded(query.text).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        where << QStringLiteral("instr(search, ?)>0");
        values << word;
    }
    const QString down = query.reversed ? QStringLiteral(" DESC") : QString(), up = query.reversed ? QString() : QStringLiteral(" DESC");
    const QString order = query.sort == CatalogQuery::Author   ? QStringLiteral("author_key%1, title_key%1").arg(down)
                          : query.sort == CatalogQuery::Newest ? QStringLiteral("number%1, modified%1").arg(up)
                                                               : QStringLiteral("title_key%1").arg(down);
    // Always along the index in the order asked for: nothing is sorted, and no item's own row is read.
    const QString index = few                                  ? QStringLiteral("NOT INDEXED")
                          : query.sort == CatalogQuery::Author ? QStringLiteral("INDEXED BY items_author")
                          : query.sort == CatalogQuery::Newest ? QStringLiteral("INDEXED BY items_newest")
                                                               : QStringLiteral("INDEXED BY items_title");
    const bool byLanguage = query.sort == CatalogQuery::Language, merging = places && !among.isEmpty() && query.sort != CatalogQuery::Newest;
    const QString keys = byLanguage                            ? QStringLiteral(", language, title_key")
                         : !merging                            ? QString()
                         : query.sort == CatalogQuery::Author ? QStringLiteral(", author_key, title_key")
                                                              : QStringLiteral(", title_key");
    q.prepare(QStringLiteral("SELECT id%1 FROM items %2 ").arg(keys, index) +
              (where.isEmpty() ? QString() : QStringLiteral("WHERE ") + where.join(QStringLiteral(" AND "))) + QStringLiteral(" ORDER BY ") + order);
    for (const QVariant& v : std::as_const(values)) q.addBindValue(v);
    if (!q.exec()) return out;
    // The next of the others goes in front of the first item that comes after it.
    qsizetype next = 0;
    auto before = [&](const CatalogKey& item) { return query.reversed ? item < among.at(next) : among.at(next) < item; };
    if (!byLanguage) {
        while (q.next()) {
            if (merging && next < among.size()) {
                const CatalogKey item{q.value(1).toString(), query.sort == CatalogQuery::Author ? q.value(2).toString() : QString()};
                while (next < among.size() && before(item)) (*places)[next++] = int(out.size());
            }
            out << q.value(0).toLongLong();
        }
    } else {
        // One look along the titles, sorted into the languages on the way.
        struct Item {
            qint64 id;
            QString title;
        };
        QMap<QString, QList<Item>> all;
        while (q.next()) all[q.value(1).toString()] << Item{q.value(0).toLongLong(), merging ? q.value(2).toString() : QString()};
        QStringList languages = all.keys();
        if (query.reversed) std::reverse(languages.begin(), languages.end());
        for (const QString& language : std::as_const(languages))
            for (const Item& i : std::as_const(all[language])) {
                while (merging && next < among.size() && before({language, i.title})) (*places)[next++] = int(out.size());
                out << i.id;
            }
    }
    while (places && next < among.size()) (*places)[next++] = int(out.size());
    return out;
}

QList<qint64> LocalCatalog::idsOf(const QStringList& paths) const
{
    QList<qint64> out;
    if (!m_open || paths.isEmpty()) return out;
    const QList<CatalogFolder> in = [this] {
        QList<CatalogFolder> all;
        QSqlQuery q(QSqlDatabase::database(m_connection));
        if (q.exec(QStringLiteral("SELECT id, path FROM folders")))
            while (q.next()) all << CatalogFolder{q.value(0).toLongLong(), q.value(1).toString()};
        return all;
    }();
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.prepare(QStringLiteral("SELECT id FROM items WHERE folder_id=? AND path=?"));
    for (const QString& path : paths) {
        const QString p = QDir::fromNativeSeparators(path);
        out << 0;
        for (const CatalogFolder& f : in) {
            const QString root = f.path.endsWith(QLatin1Char('/')) ? f.path : f.path + QLatin1Char('/');
            if (p.compare(f.path, Qt::CaseInsensitive) != 0 && !p.startsWith(root, Qt::CaseInsensitive)) continue;
            q.bindValue(0, f.id);
            q.bindValue(1, p.size() > root.size() ? p.mid(root.size()) : QStringLiteral(""));
            if (q.exec() && q.next()) out.last() = q.value(0).toLongLong();
            q.finish();
            if (out.constLast()) break;
        }
    }
    return out;
}

QList<CatalogItem> LocalCatalog::items(const QList<qint64>& ids) const
{
    QList<CatalogItem> out;
    if (!m_open || ids.isEmpty()) return out;
    QHash<qint64, CatalogItem> read;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    q.setForwardOnly(true);
    for (qsizetype from = 0; from < ids.size(); from += 500) {
        QStringList part;
        for (const qint64 id : ids.mid(from, 500)) part << QString::number(id);
        if (!q.exec(QString::fromLatin1(kItemColumns) + QStringLiteral("WHERE i.id IN (%1)").arg(part.join(QLatin1Char(','))))) return out;
        while (q.next()) {
            const CatalogItem i = readItem(q);
            read.insert(i.id, i);
        }
    }
    out.reserve(ids.size());
    for (const qint64 id : ids)
        if (const auto it = read.constFind(id); it != read.constEnd()) out << *it;   // one gone since is left out
    return out;
}

CatalogItem LocalCatalog::item(qint64 id) const { return items({id}).value(0); }

QList<QPair<QString, int>> LocalCatalog::languages(int kind, qint64 folder) const
{
    QList<QPair<QString, int>> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    QStringList where;
    if (kind >= 0) where << QStringLiteral("kind=%1").arg(kind);
    if (folder > 0) where << QStringLiteral("folder_id=%1").arg(folder);
    if (q.exec(QStringLiteral("SELECT language, COUNT(*) FROM items %1 GROUP BY language ORDER BY COUNT(*) DESC, language")
                   .arg(where.isEmpty() ? QString() : QStringLiteral("WHERE ") + where.join(QStringLiteral(" AND ")))))
        while (q.next()) out << qMakePair(q.value(0).toString(), q.value(1).toInt());
    return out;
}

int LocalCatalog::count(int kind) const
{
    if (!m_open) return 0;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM items %1").arg(kind < 0 ? QString() : QStringLiteral("WHERE kind=%1").arg(kind))) && q.next()
               ? q.value(0).toInt()
               : 0;
}

namespace {

// The collection's own line: made when its first book of a folder comes, what an older collection of that number held gone.
bool holdCollection(QSqlQuery& q, int collection, const QString& made)
{
    q.prepare(QStringLiteral("DELETE FROM collections WHERE id=? AND made<>?"));
    q.addBindValue(collection);
    q.addBindValue(made);
    if (!q.exec()) return false;
    q.prepare(QStringLiteral("INSERT OR IGNORE INTO collections (id, made) VALUES (?,?)"));
    q.addBindValue(collection);
    q.addBindValue(made.isNull() ? QStringLiteral("") : made);
    return q.exec();
}

}  // namespace

int LocalCatalog::addToCollection(int collection, const QString& made, const QList<qint64>& items)
{
    if (!m_open || collection <= 0 || items.isEmpty()) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    int added = 0;
    bool ok;
    {
        QSqlQuery q(db);
        ok = holdCollection(q, collection, made);
        // Only what is still listed: a book gone since the list was drawn is left out, not an error.
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO members (collection_id, item_id) SELECT ?, id FROM items WHERE id=?"));
        for (const qint64 id : items) {
            if (!ok) break;
            q.bindValue(0, collection);
            q.bindValue(1, id);
            ok = q.exec();
            if (ok) added += qMax(0, q.numRowsAffected());
        }
    }
    if (!ok || !db.commit()) {
        db.rollback();
        return 0;
    }
    return added;
}

int LocalCatalog::addFolderToCollection(int collection, const QString& made, qint64 folder)
{
    if (!m_open || collection <= 0 || folder <= 0) return 0;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    int added = 0;
    bool ok;
    {
        QSqlQuery q(db);
        ok = holdCollection(q, collection, made);
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO members (collection_id, item_id) SELECT ?, id FROM items WHERE folder_id=? AND kind=0"));
        q.addBindValue(collection);
        q.addBindValue(folder);
        ok = ok && q.exec();
        if (ok) added = qMax(0, q.numRowsAffected());
    }
    if (!ok || !db.commit()) {
        db.rollback();
        return 0;
    }
    return added;
}

void LocalCatalog::removeFromCollection(int collection, const QList<qint64>& items)
{
    if (!m_open || items.isEmpty()) return;
    QSqlDatabase db = QSqlDatabase::database(m_connection);
    db.transaction();
    {
        QSqlQuery q(db);
        q.prepare(QStringLiteral("DELETE FROM members WHERE collection_id=? AND item_id=?"));
        for (const qint64 id : items) {
            q.bindValue(0, collection);
            q.bindValue(1, id);
            q.exec();
        }
    }
    db.commit();
}

QHash<int, int> LocalCatalog::collectionCounts() const
{
    QHash<int, int> out;
    if (!m_open) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    if (q.exec(QStringLiteral("SELECT collection_id, COUNT(*) FROM members GROUP BY collection_id")))
        while (q.next()) out.insert(q.value(0).toInt(), q.value(1).toInt());
    return out;
}

void LocalCatalog::keepCollections(const QHash<int, QString>& made)
{
    if (!m_open) return;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    QStringList gone;
    if (q.exec(QStringLiteral("SELECT id, made FROM collections")))
        while (q.next())
            if (const auto it = made.constFind(q.value(0).toInt()); it == made.constEnd() || *it != q.value(1).toString()) gone << q.value(0).toString();
    q.finish();
    if (!gone.isEmpty()) q.exec(QStringLiteral("DELETE FROM collections WHERE id IN (%1)").arg(gone.join(QLatin1Char(','))));
}

QList<QPair<int, qint64>> LocalCatalog::takeFromCollections(const QList<qint64>& items)
{
    QList<QPair<int, qint64>> out;
    if (!m_open || items.isEmpty()) return out;
    QSqlQuery q(QSqlDatabase::database(m_connection));
    for (qsizetype from = 0; from < items.size(); from += 500) {
        QStringList part;
        for (const qint64 id : items.mid(from, 500)) part << QString::number(id);
        const QString in = part.join(QLatin1Char(','));
        const qsizetype before = out.size();
        if (q.exec(QStringLiteral("SELECT collection_id, item_id FROM members WHERE item_id IN (%1)").arg(in)))
            while (q.next()) out << qMakePair(q.value(0).toInt(), q.value(1).toLongLong());
        q.finish();
        if (out.size() > before) q.exec(QStringLiteral("DELETE FROM members WHERE item_id IN (%1)").arg(in));
    }
    return out;
}

LocalCatalog::Contents LocalCatalog::contents(const QString& folder, const std::atomic<bool>& stop, const std::function<void(const Contents&)>& soFar)
{
    Contents c;
    const QString root = QDir::cleanPath(folder);
    c.gutenberg = !gutenbergList(root).isEmpty();
    const QStringList bookSuffixes = FormatRegistry::instance().fileSuffixes(), soundSuffixes = audioSuffixes();
    const QSet<QString> books(bookSuffixes.begin(), bookSuffixes.end()), sounds(soundSuffixes.begin(), soundSuffixes.end());
    QSet<QString> audiobooks;
    QElapsedTimer since;
    since.start();
    listFiles(root, [&](const File& f) {
        const QString suffix = suffixOf(f.path);
        if (sounds.contains(suffix)) {
            audiobooks.insert(suffix == QLatin1String("m4b") ? f.path : audiobookFolder(f.path));
            c.audiobooks = int(audiobooks.size());
            c.audioBytes += f.size;
        } else if (books.contains(suffix)) {
            ++c.books;
            c.bookBytes += f.size;
        }
        if (soFar && since.elapsed() > 150) {
            since.restart();
            soFar(c);
        }
        return !stop;
    });
    return c;
}

QStringList LocalCatalog::audioSuffixes()
{
    return {QStringLiteral("mp3"), QStringLiteral("m4b"), QStringLiteral("m4a"),  QStringLiteral("aac"),  QStringLiteral("ogg"),
            QStringLiteral("oga"), QStringLiteral("opus"), QStringLiteral("flac"), QStringLiteral("wav"), QStringLiteral("spx")};
}

LocalCatalog::Name LocalCatalog::fromFileName(const QString& name)
{
    Name n;
    QString rest = name.simplified();
    static const QRegularExpression number(QStringLiteral("\\s*\\((\\d{1,9})\\)$"));
    if (const auto m = number.match(rest); m.hasMatch() && m.capturedStart() > 0) {
        n.number = m.captured(1).toInt();
        rest.truncate(m.capturedStart());
    }
    // The author after the last dash: a title can have one of its own ("'Undo' - A Novel - Joe Hutsko").
    const QString dash = QStringLiteral(" - ");
    const qsizetype at = rest.lastIndexOf(dash);
    if (at > 0 && at + dash.size() < rest.size()) {
        n.title = rest.left(at).trimmed();
        n.author = rest.mid(at + dash.size()).trimmed();
    } else {
        n.title = rest;
    }
    // Names made from files on the web: "the_time_machine".
    if (!n.title.contains(QLatin1Char(' ')) && n.title.contains(QLatin1Char('_'))) n.title = n.title.replace(QLatin1Char('_'), QLatin1Char(' ')).simplified();
    return n;
}

QString LocalCatalog::authorFromList(const QString& authors)
{
    static const QRegularExpression role(QStringLiteral("\\s*\\[([^\\]]*)\\]\\s*$"));
    static const QRegularExpression spelledOut(QStringLiteral("\\s*\\([^)]*\\)"));
    static const QRegularExpression digit(QStringLiteral("\\d"));
    static const QRegularExpression generation(QStringLiteral("^(?:Jr\\.?|Sr\\.?|I{1,3}|IV|V)$"));
    auto person = [&](QString s) {
        s.remove(spelledOut);
        QStringList parts;
        const QStringList all = s.split(QLatin1Char(','));
        for (qsizetype i = 0; i < all.size(); ++i) {
            const QString p = all.at(i).trimmed();
            if (!p.isEmpty() && (i == 0 || !p.contains(digit))) parts << p;   // without the years of a life
        }
        if (parts.size() < 2) return parts.value(0);
        // "Leonardo, da Vinci" and "Thomas, à Kempis" are in their order already.
        if (parts.at(1).at(0).isLower()) return parts.at(0) + QLatin1Char(' ') + parts.at(1);
        QString n = parts.at(1) + QLatin1Char(' ') + parts.at(0);
        for (qsizetype i = 2; i < parts.size(); ++i)
            if (generation.match(parts.at(i)).hasMatch()) n += QLatin1Char(' ') + parts.at(i);
        return n;
    };
    QStringList writers, others;
    for (const QString& one : authors.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const auto m = role.match(one);
        const QString n = person(m.hasMatch() ? one.left(m.capturedStart()) : one);
        if (n.isEmpty()) continue;
        const bool writer = !m.hasMatch() || m.captured(1).compare(QLatin1String("author"), Qt::CaseInsensitive) == 0;
        (writer ? writers : others) << n;
    }
    return (writers.isEmpty() ? others : writers).join(QStringLiteral(", "));
}

QHash<int, LocalCatalog::Row> LocalCatalog::readGutenbergList(const QString& file)
{
    QHash<int, Row> out;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QString s = QString::fromUtf8(f.readAll());
    f.close();
    // Comma-separated values: a field in quotes can hold commas, line breaks and doubled quotes.
    QStringList fields;
    QString field;
    int columnNumber = -1, columnTitle = -1, columnLanguage = -1, columnAuthors = -1;
    bool header = true;
    auto row = [&] {
        fields << field;
        field.clear();
        if (header) {
            header = false;
            columnNumber = int(fields.indexOf(QStringLiteral("Text#")));
            columnTitle = int(fields.indexOf(QStringLiteral("Title")));
            columnLanguage = int(fields.indexOf(QStringLiteral("Language")));
            columnAuthors = int(fields.indexOf(QStringLiteral("Authors")));
        } else if (const int number = fields.value(columnNumber).toInt(); number > 0) {
            // A title's first line; the rest is its subtitle.
            out.insert(number, {fields.value(columnTitle).section(QLatin1Char('\n'), 0, 0).simplified(), authorFromList(fields.value(columnAuthors)),
                                fields.value(columnLanguage).section(QLatin1Char(';'), 0, 0).trimmed().toLower()});
        }
        fields.clear();
    };
    qsizetype i = s.startsWith(QChar(0xFEFF)) ? 1 : 0;
    bool quoted = false;
    for (qsizetype plain = i; i <= s.size(); ++i) {
        const QChar c = i < s.size() ? s.at(i) : QChar(QLatin1Char('\n'));
        if (quoted) {
            if (i == s.size()) break;   // cut off inside a quote
            if (c != QLatin1Char('"')) continue;
            field += QStringView(s).mid(plain, i - plain);
            if (i + 1 < s.size() && s.at(i + 1) == QLatin1Char('"')) {
                field += QLatin1Char('"');
                ++i;
            } else {
                quoted = false;
            }
            plain = i + 1;
        } else if (c == QLatin1Char('"')) {
            field += QStringView(s).mid(plain, i - plain);
            quoted = true;
            plain = i + 1;
        } else if (c == QLatin1Char(',') || c == QLatin1Char('\n') || c == QLatin1Char('\r')) {
            field += QStringView(s).mid(plain, i - plain);
            plain = i + 1;
            if (c == QLatin1Char(',')) {
                fields << field;
                field.clear();
            } else if (c == QLatin1Char('\n') && (!fields.isEmpty() || !field.isEmpty())) {
                row();
                if (columnNumber < 0) return {};   // another kind of file with that name
            }
        }
    }
    return out;
}

}  // namespace core
