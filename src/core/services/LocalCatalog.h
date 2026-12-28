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

namespace core {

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
    enum Sort { Title, Author, Newest };
    QString text;              // every word of it somewhere in the title, the author or the number
    QString language;          // a language code, empty for all
    int kind = -1;             // CatalogItem::Kind, -1 for both
    Sort sort = Title;
    bool reversed = false;
};

struct CatalogFolder {
    qint64 id = 0;
    QString path;
    int books = 0, audiobooks = 0;
    QDateTime scanned;         // invalid: not looked through to the end yet
};

struct CatalogScan {
    enum Outcome { Done, Stopped, Missing, Failed };   // Missing: the folder isn't there (a drive not plugged in)
    Outcome outcome = Done;
    int items = 0;             // in the folder now
    int added = 0, changed = 0, removed = 0;
    bool gutenbergList = false;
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

    QList<CatalogFolder> folders() const;
    qint64 addFolder(const QString& path);      // its id (the same one when it is there already), 0 on failure
    void removeFolder(qint64 id);               // from the list only; no file is touched

    // Looks through a folder in the background: what is new, changed or gone since the last time. What it has found so far
    // can be listed while it runs. A folder that isn't there keeps its list.
    void scan(qint64 folderId);
    void stop();
    bool isScanning() const { return m_running > 0; }

    // The items of a query, in its order: their ids only, so a list of 78,000 scrolls freely; the rows on the screen are
    // read with items().
    QList<qint64> find(const CatalogQuery& query) const;
    QList<CatalogItem> items(const QList<qint64>& ids) const;   // in the order asked
    CatalogItem item(qint64 id) const;
    QList<QPair<QString, int>> languages(int kind = -1) const;  // the most books first
    int count(int kind = -1) const;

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

    void setListerForTests(Lister lister) { m_lister = std::move(lister); }

signals:
    void progress(qint64 folderId, int found);
    void scanned(qint64 folderId, const core::CatalogScan& result);

private:
    static CatalogScan look(const QString& databaseFile, qint64 folderId, const Lister& lister, const std::atomic<bool>& stop,
                            const std::function<void(int)>& progress);

    QString m_file, m_connection;
    bool m_open = false;
    Lister m_lister;
    QThreadPool m_pool;
    std::atomic<bool> m_stop{false};
    int m_running = 0;
};

}  // namespace core

Q_DECLARE_METATYPE(core::CatalogScan)
