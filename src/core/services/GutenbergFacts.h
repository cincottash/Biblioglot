// What Project Gutenberg says about its books: topics, the authors' years, and, once its full list has been fetched, a
// description, how hard a book is to read and how often it is downloaded (the owner's requests, 2026-12-29: "i wish my
// gutenberg books had covers and metadata", and more to choose by in Add Books From Library).
//
// Two sources: pg_catalog.csv beside the books (read when a folder of them is looked through) knows topics and years; the
// full list (rdf-files.tar.bz2, 127 MB, only when the reader asks for it) knows all of it. The full list is unpacked and
// read while it arrives and is never saved itself; what is kept of it, about 35 MB, is a database of its own beside the
// folders' list, which can be deleted and fetched again at any time.
#pragma once

#include <QDate>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>

#include <atomic>
#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace core {

// What a list of thousands of books is chosen by.
struct GutenbergFacet {
    enum Period { NoPeriod = 0, Antiquity = 1, MiddleAges = 2 };   // else a century, 16 to 21
    static constexpr int kNoEase = -10000;
    QList<quint8> topics;          // places in GutenbergFacts::topicNames()
    int period = NoPeriod;         // when its author was 30
    int ease = kNoEase;            // reading ease in tenths: 1000 very easy, 0 very hard
    int downloads = -1;            // in the last 30 days, -1: not known
};

struct GutenbergBook {
    struct Person {
        QString name;              // "Miguel de Unamuno"
        QString years;             // "1864–1936", "1957–", "–1468", "active 4th century"; empty when nobody knows
    };
    int number = 0;                // 0: not in the list
    QList<Person> authors, translators;
    QStringList topics;            // its categories: "Novels"
    QStringList subjects;          // "Male friendship -- Fiction"
    QDate issued;                  // published online
    QString description;
    bool generated = false;        // the description, by Project Gutenberg's computers
    int ease = GutenbergFacet::kNoEase, downloads = -1;
};

class GutenbergFacts : public QObject {
    Q_OBJECT
public:
    explicit GutenbergFacts(const QString& databaseFile, QObject* parent = nullptr);
    ~GutenbergFacts() override;

    bool isEmpty() const;                              // nothing known about any book
    QDate fullListDate() const;                        // when the full list was made, invalid: not here
    GutenbergBook book(int number) const;
    // Every book's, by its number; read once and kept until something new comes.
    std::shared_ptr<const QHash<int, GutenbergFacet>> facets() const;
    QStringList topicNames() const;

    // pg_catalog.csv, in the background, when it is another one than the last time. Beside the full list only books that
    // one doesn't know are taken from it.
    void readCatalog(const QString& csvFile);
    static bool canReadFullList();                     // this build can unpack it
    static qint64 fullListSize() { return 127000000; }
    void fetchFullList();                              // from gutenberg.org: fetchProgress(), then fetched()
    void readFullList(const QString& file);            // the same from a file
    void cancelFetch();
    bool isFetching() const { return m_fetch != nullptr; }
    qint64 fetchedSoFar() const { return m_received; }
    void clear();                                      // no folder of Gutenberg's books any more: the room it took is given back
    void waitForTests() { m_pool.waitForDone(); }
    void setUrlForTests(const QUrl& url) { m_url = url; }

    // "Unamuno, Miguel de" as it is said: "Miguel de Unamuno".
    static QString personName(const QString& listed);
    // The people of pg_catalog.csv: "Cervantes Saavedra, Miguel de, 1547-1616; Ormsby, John, 1829-1895 [Translator]".
    struct Listed {
        QString name;
        QString years;
        QString role;                                  // "translator", empty: the author
        int period = GutenbergFacet::NoPeriod;
    };
    static QList<Listed> people(const QString& authors);
    static QString topicOf(const QString& bookshelf);  // "Category: Novels": "Novels"; empty for other shelves
    // A level's place, 0 (very easy) to 6 (very hard), by the bands of the Flesch reading ease; -1 when not known.
    static int levelOf(int ease);
    // Comma-separated values, row after row until `row` returns false: a field in quotes can hold commas, line breaks and
    // doubled quotes.
    static void readCsv(const QString& text, const std::function<bool(const QStringList& fields)>& row);

signals:
    void changed();                                    // something new about the books is known
    void fetchProgress(qint64 received, qint64 total);
    void fetched(const QString& error);                // empty on success, "cancelled" given up by the reader

public:
    struct Pipe;                                       // the archive on its way from the network to the thread that reads it
    struct Facts;                                      // one book's, as a list gives them

private:
    void beginFetch(const std::shared_ptr<Pipe>& pipe);
    void pump();                                       // what has arrived, on to the reading thread while it has room
    void endFetch(const QString& error);
    void forget() { m_facets.reset(); m_topics.clear(); }

    QString m_file, m_connection;
    QUrl m_url;
    QThreadPool m_pool;
    std::atomic<bool> m_stop = false;
    mutable std::shared_ptr<const QHash<int, GutenbergFacet>> m_facets;
    mutable QStringList m_topics;
    mutable int m_blockRead = -1;                      // the last block of descriptions unpacked
    mutable QHash<int, QStringList> m_block;

    QNetworkAccessManager* m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    std::shared_ptr<Pipe> m_fetch;
    qint64 m_received = 0;
    bool m_cancelled = false;
};

}  // namespace core
