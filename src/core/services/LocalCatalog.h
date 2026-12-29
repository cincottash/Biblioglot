// The folders kept on this computer only: thousands of books and audiobooks listed without opening one of them (the
// owner's request, 2026-12-28, for all of Project Gutenberg: "it's going to be about 70,000 books … make sure that it can
// handle that massive amount of books and doesn't have any lag"). They are listed in a database of their own, which can be
// made again from the folders at any time; a book enters the library (Library) only when it is opened, marked there as
// kept on this computer (Library::isLocalOnly), so none of them is ever synced or uploaded.
//
// Titles, authors and languages come from Project Gutenberg's list (pg_catalog.csv, in the folder or up to two folders
// above it) by the number in a file's name, otherwise from the name itself ("Title - Author (12345).zip").
#pragma once

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>

namespace core {

class GutenbergFacts;

struct CatalogItem {
    enum Kind { Book = 0, Audiobook = 1 };
    qint64 id = 0;
    Kind kind = Book;
    QString path;              // the book's file; an audiobook's folder, or its one file
    QString title, author, language;
    int number = 0;            // its number at Project Gutenberg, 0 for others
    qint64 size = 0;           // bytes, all its files
    int files = 1;
};

struct CatalogQuery {
    enum Sort { Title, Author, Newest, Language };   // Language: by its code, the titles inside it from A to Z
    QString text;              // every word of it somewhere in the title, the author or the number
    QString language;          // a language code, empty for all
    int kind = -1;             // CatalogItem::Kind, -1 for both
    qint64 folder = 0;         // one folder's, 0 for all
    int collection = 0;        // only those in this collection of the library, 0 for all
    int notIn = 0;             // only those not in this one, 0 for all
    Sort sort = Title;
    bool reversed = false;
};

struct CatalogFolder {
    qint64 id = 0;
    QString path;
    int books = 0, audiobooks = 0;
    QDateTime scanned;         // invalid: not looked through to the end yet
    int only = -1;             // CatalogItem::Kind: only these are listed (-1: both)
    bool watched = true;       // looked through again at every start
    bool gutenberg = false;    // Project Gutenberg's own list names its books
    QString name() const;
};

// Where something that isn't in the catalog belongs in one of its orders (LocalCatalog::find): the same letters its own
// items are ordered by.
struct CatalogKey {
    QString first, second;     // Title: the title. Author: the author, the title. Language: the language, the title.
    static CatalogKey of(CatalogQuery::Sort sort, const QString& title, const QString& author, const QString& language);
    friend bool operator<(const CatalogKey& a, const CatalogKey& b)
    {
        const int c = QString::compare(a.first, b.first);
        return c != 0 ? c < 0 : a.second < b.second;
    }
};

struct CatalogScan {
    enum Outcome { Done, Stopped, Missing, Failed };   // Missing: the folder isn't there (a drive not plugged in)
    Outcome outcome = Done;
    int items = 0;             // in the folder now
    int added = 0, changed = 0, removed = 0;
    QString gutenbergList;     // Project Gutenberg's own (pg_catalog.csv), when it is there
    QString error;
};

class LocalCatalog : public QObject {
    Q_OBJECT
public:
    struct File {
        QString path;          // below the folder, with forward slashes
        qint64 size = 0;
        qint64 modified = 0;   // seconds since 1970
    };
    // Gives every file below `folder` to `found` until it returns false. False: the folder can't be read.
    using Lister = std::function<bool(const QString& folder, const std::function<bool(const File&)>& found)>;

    explicit LocalCatalog(QObject* parent = nullptr);
    ~LocalCatalog() override;

    bool open(const QString& databaseFile, QString* error);
    bool isOpen() const { return m_open; }

    int followHome(const QString& home);        // an iPad's app folder under its new name (MovedHome.h)
    QList<CatalogFolder> folders() const;
    qint64 addFolder(const QString& path, int only = -1, bool watched = true);   // its id (the same one when it is there already), 0 on failure
    void removeFolder(qint64 id);               // from the list only; no file is touched

    // Looks through a folder in the background: what is new, changed or gone since the last time. What it has found so far
    // can be listed while it runs. A folder that isn't there keeps its list.
    void scan(qint64 folderId);
    void stop();
    bool isScanning() const { return m_running > 0; }

    // The items of a query, in its order: their ids only, so a list of 78,000 scrolls freely; the rows on the screen are
    // read with items().
    QList<qint64> find(const CatalogQuery& query) const { return find(query, {}, nullptr); }
    // With others among them (the library's own books), `among` in the query's order: `places` says before which of the ids
    // each belongs. Not for the Newest order.
    QList<qint64> find(const CatalogQuery& query, const QList<CatalogKey>& among, QList<int>* places) const;
    QList<qint64> idsOf(const QStringList& paths) const;        // one for each, 0 for a path that isn't in the list
    QList<CatalogItem> items(const QList<qint64>& ids) const;   // in the order asked
    CatalogItem item(qint64 id) const;
    struct Brief {
        qint64 id = 0, folder = 0;
        int number = 0;
        QString language;
    };
    QList<Brief> briefs(int kind) const;                        // of every item, in no order: what filters go by
    QList<QPair<QString, int>> languages(int kind = -1, qint64 folder = 0) const;  // the most books first
    int count(int kind = -1) const;
    // What Project Gutenberg says about its books, in a file of its own beside this one; read from its list by scan().
    GutenbergFacts* gutenberg() const;

    // The library's collections with books of the folders in them (the owner's question, 2026-12-29, for all of Project
    // Gutenberg: "Why isn't that instantaneous?"; until then each file was opened and read into the library first). A book
    // is in a collection by its number here, tens of thousands in one go. `made` is the collection's own mark
    // (Collection::made): another collection under the number of one deleted doesn't get its books.
    int addToCollection(int collection, const QString& made, const QList<qint64>& items);   // how many weren't in it yet
    int addFolderToCollection(int collection, const QString& made, qint64 folder);          // all its books, not its audiobooks
    void removeFromCollection(int collection, const QList<qint64>& items);
    QHash<int, int> collectionCounts() const;                                               // collection -> its books here
    // The collections the library has now (their marks); what the others held is forgotten.
    void keepCollections(const QHash<int, QString>& made);
    // Books that have a row in the library by now: which collections they are in, which they leave here for that row's own.
    QList<QPair<int, qint64>> takeFromCollections(const QList<qint64>& items);

    // What a folder holds, before it is added: counted without opening a file. `soFar` is told as it goes; ends early when
    // `stop` is set.
    struct Contents {
        int books = 0, audiobooks = 0;
        qint64 bookBytes = 0, audioBytes = 0;
        bool gutenberg = false;                      // Project Gutenberg's list is beside it
    };
    static Contents contents(const QString& folder, const std::atomic<bool>& stop, const std::function<void(const Contents&)>& soFar = {});

    struct Name {
        QString title, author;
        int number = 0;
    };
    static Name fromFileName(const QString& name);   // without its extension: "Emma - Jane Austen (158)"
    struct Row {
        QString title, author, language;
    };
    static QHash<int, Row> readGutenbergList(const QString& file);
    static QString authorFromList(const QString& authors);   // "Cervantes Saavedra, Miguel de, 1547-1616; Ormsby, John [Translator]"
    static QStringList audioSuffixes();

    // How a folder is looked through: by default as a folder of this computer's. Android's folders are addresses, listed by
    // Android itself; called on a thread of its own.
    void setLister(Lister lister) { m_lister = std::move(lister); }
    void setListerForTests(Lister lister) { setLister(std::move(lister)); }

signals:
    void progress(qint64 folderId, int found);
    void scanned(qint64 folderId, const core::CatalogScan& result);

private:
    static CatalogScan look(const QString& databaseFile, qint64 folderId, const Lister& lister, const std::atomic<bool>& stop,
                            const std::function<void(int)>& progress);

    QString m_file, m_connection;
    mutable GutenbergFacts* m_gutenberg = nullptr;
    bool m_open = false;
    Lister m_lister;
    QThreadPool m_pool;
    QMultiHash<qint64, std::shared_ptr<std::atomic<bool>>> m_looks;   // the looks running or waiting, by folder: true, it ends
    int m_running = 0;
};

}  // namespace core

Q_DECLARE_METATYPE(core::CatalogScan)
