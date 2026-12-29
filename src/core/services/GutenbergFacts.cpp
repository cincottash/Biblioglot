#include "GutenbergFacts.h"

#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <QTimeZone>
#include <QUuid>
#include <QVariant>
#include <QWaitCondition>
#include <QXmlStreamReader>

#ifdef HAVE_LIBARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

#include <algorithm>
#include <utility>

namespace core {

namespace {

constexpr int kBlock = 64;                                  // descriptions are packed together: a third of the size
constexpr qint64 kPipeRoom = 8 * 1024 * 1024;               // on its way and not read yet
constexpr qint64 kRoomNeeded = 150 * 1024 * 1024;           // on the disk, with a margin

// A database connection for the time a function runs.
class Connection {
public:
    explicit Connection(const QString& file) : m_name(QStringLiteral("gutenberg-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        db.setDatabaseName(file);
        db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=10000"));
        m_open = db.open();
        if (!m_open) return;
        QSqlQuery q(db);
        q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
        q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
        for (const char* sql : {"CREATE TABLE IF NOT EXISTS topics (id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE)",
                                "CREATE TABLE IF NOT EXISTS books (number INTEGER PRIMARY KEY, topics TEXT NOT NULL, period INTEGER NOT NULL, "
                                "ease INTEGER NOT NULL, downloads INTEGER NOT NULL)",
                                "CREATE TABLE IF NOT EXISTS about (block INTEGER PRIMARY KEY, texts BLOB NOT NULL)",
                                "CREATE TABLE IF NOT EXISTS state (name TEXT PRIMARY KEY, value TEXT NOT NULL)"})
            m_open = m_open && q.exec(QString::fromLatin1(sql));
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

private:
    QString m_name;
    bool m_open = false;
};

QString state(const QSqlDatabase& db, const QString& name)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("SELECT value FROM state WHERE name=?"));
    q.addBindValue(name);
    return q.exec() && q.next() ? q.value(0).toString() : QString();
}

void setState(const QSqlDatabase& db, const QString& name, const QString& value)
{
    QSqlQuery q(db);
    q.prepare(QStringLiteral("INSERT INTO state (name, value) VALUES (?,?) ON CONFLICT(name) DO UPDATE SET value=excluded.value"));
    q.addBindValue(name);
    q.addBindValue(value.isNull() ? QStringLiteral("") : value);
    q.exec();
}

using Block = QMap<qint32, QStringList>;   // number -> authors, translators, subjects, date, description, how it was made

QByteArray packed(const Block& block)
{
    QByteArray raw;
    QDataStream out(&raw, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_5);
    out << qint32(block.size());
    for (auto it = block.cbegin(); it != block.cend(); ++it) {
        out << it.key() << qint32(it->size());
        for (const QString& s : *it) out << s.toUtf8();   // half the size of QString's own
    }
    return qCompress(raw, 9);
}

Block unpacked(const QByteArray& data)
{
    Block block;
    const QByteArray raw = qUncompress(data);
    QDataStream in(raw);
    in.setVersion(QDataStream::Qt_6_5);
    qint32 books = 0;
    in >> books;
    for (qint32 i = 0; i < books && in.status() == QDataStream::Ok; ++i) {
        qint32 number = 0, texts = 0;
        in >> number >> texts;
        QStringList list;
        for (qint32 t = 0; t < texts && in.status() == QDataStream::Ok; ++t) {
            QByteArray s;
            in >> s;
            list << QString::fromUtf8(s);
        }
        block.insert(number, list);
    }
    return block;
}

int centuryPeriod(int year)
{
    const int century = year > 0 ? (year - 1) / 100 + 1 : 0;
    return century <= 5 ? GutenbergFacet::Antiquity : century <= 15 ? GutenbergFacet::MiddleAges : qMin(century, 21);
}

// The years of a life: "1547-1616", "621? BCE-565? BCE", "1957-", "-1616", "active 4th century", "active 1566".
struct Life {
    QString shown;
    int period = GutenbergFacet::NoPeriod;
};

Life lifeOf(const QString& written)
{
    Life life;
    QString s = written.simplified();
    static const QRegularExpression marks(QStringLiteral("[\\x{200E}\\x{200F}]"));
    s.remove(marks);
    s.replace(QLatin1String("B.C."), QLatin1String("BCE"));
    static const QRegularExpression years(QStringLiteral("^(?:(\\d{1,4})(\\??)( BCE)?)?-(?:(\\d{1,4})(\\??)( BCE)?)?$"));
    if (const auto m = years.match(s); m.hasMatch() && (!m.captured(1).isEmpty() || !m.captured(4).isEmpty())) {
        const bool born = !m.captured(1).isEmpty(), died = !m.captured(4).isEmpty();
        const int b = m.captured(1).toInt() * (m.captured(3).isEmpty() ? 1 : -1), d = m.captured(4).toInt() * (m.captured(6).isEmpty() ? 1 : -1);
        life.period = centuryPeriod(born ? b + 30 : d - 30);
        life.shown = m.captured(1) + m.captured(2) + m.captured(3) + QChar(0x2013) + m.captured(4) + m.captured(5) + m.captured(6);
        return life;
    }
    static const QRegularExpression century(QStringLiteral("^(?:active |approximately )*(\\d{1,2})(?:st|nd|rd|th)? century( BCE)?"));
    if (const auto m = century.match(s); m.hasMatch()) {
        life.period = m.captured(2).isEmpty() ? centuryPeriod(m.captured(1).toInt() * 100) : int(GutenbergFacet::Antiquity);
        life.shown = s;
        return life;
    }
    static const QRegularExpression active(QStringLiteral("^(?:active |approximately |jin shi |ju ren )+(\\d{1,4})\\??( BCE)?"));
    if (const auto m = active.match(s); m.hasMatch()) {
        life.period = m.captured(2).isEmpty() ? centuryPeriod(m.captured(1).toInt()) : int(GutenbergFacet::Antiquity);
        life.shown = s;
    }
    return life;
}

QString shownPerson(const GutenbergFacts::Listed& p) { return p.years.isEmpty() ? p.name : p.name + QLatin1Char('\t') + p.years; }

QList<GutenbergBook::Person> readPeople(const QString& s)
{
    QList<GutenbergBook::Person> out;
    for (const QString& line : s.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) out << GutenbergBook::Person{line.section(QLatin1Char('\t'), 0, 0), line.section(QLatin1Char('\t'), 1)};
    return out;
}

}  // namespace

struct GutenbergFacts::Facts {
    int number = 0;
    QString people;                // as pg_catalog.csv writes them
    QStringList topics, subjects;
    QString issued, description;
    int ease = GutenbergFacet::kNoEase, downloads = -1;
};

struct GutenbergFacts::Pipe {
    QMutex mutex;
    QWaitCondition more;
    QList<QByteArray> chunks;
    qint64 size = 0;               // of `chunks`
    bool ended = false, broken = false;
    QString file;                  // read from here instead of the network
};

namespace {

// Writes books in one go. `keep`: those there already stay as they are.
class Writer {
public:
    explicit Writer(const QSqlDatabase& db) : m_db(db)
    {
        QSqlQuery q(db);
        if (q.exec(QStringLiteral("SELECT id, name FROM topics")))
            while (q.next()) m_topics.insert(q.value(1).toString(), q.value(0).toInt());
    }
    void add(const GutenbergFacts::Facts& f)
    {
        QStringList ids;
        for (const QString& t : f.topics) {
            auto it = m_topics.find(t);
            if (it == m_topics.end()) {
                if (m_topics.size() >= 250) continue;
                int id = 1;
                for (const int used : std::as_const(m_topics)) id = qMax(id, used + 1);
                it = m_topics.insert(t, id);
                m_newTopics << t;
            }
            ids << QString::number(*it);
        }
        QStringList authors, translators, others;
        int period = GutenbergFacet::NoPeriod;
        for (const GutenbergFacts::Listed& p : GutenbergFacts::people(f.people)) {
            (p.role.isEmpty() ? authors : p.role == QLatin1String("translator") ? translators : others) << shownPerson(p);
            if (p.role.isEmpty() && period == GutenbergFacet::NoPeriod) period = p.period;
        }
        if (authors.isEmpty()) authors = others;   // a collection has an editor
        m_books << Row{f.number, ids.join(QLatin1Char(',')), period, f.ease, f.downloads};
        m_blocks[f.number / kBlock].insert(f.number, {authors.join(QLatin1Char('\n')), translators.join(QLatin1Char('\n')), f.subjects.join(QLatin1Char('\n')), f.issued, f.description});
        m_packed = false;
    }
    int count() const { return int(m_books.size()); }
    // The descriptions packed: the long part, before the database is locked.
    void pack(const std::atomic<bool>& stop)
    {
        for (auto it = m_blocks.begin(); it != m_blocks.end() && !stop; ++it) m_ready.insert(it.key(), packed(*it));
        m_packed = true;
    }
    bool write(bool replaceAll)
    {
        QSqlQuery q(m_db);
        if (replaceAll)
            for (const char* sql : {"DELETE FROM books", "DELETE FROM about"})
                if (!q.exec(QString::fromLatin1(sql))) return false;
        q.prepare(QStringLiteral("INSERT OR IGNORE INTO topics (id, name) VALUES (?,?)"));
        for (const QString& t : std::as_const(m_newTopics)) {
            q.bindValue(0, m_topics.value(t));
            q.bindValue(1, t);
            if (!q.exec()) return false;
        }
        q.prepare(QStringLiteral("INSERT OR REPLACE INTO books (number, topics, period, ease, downloads) VALUES (?,?,?,?,?)"));
        for (const Row& r : std::as_const(m_books)) {
            q.bindValue(0, r.number);
            q.bindValue(1, r.topics.isNull() ? QStringLiteral("") : r.topics);
            q.bindValue(2, r.period);
            q.bindValue(3, r.ease);
            q.bindValue(4, r.downloads);
            if (!q.exec()) return false;
        }
        for (auto it = m_blocks.begin(); it != m_blocks.end(); ++it) {
            QByteArray texts = m_ready.value(it.key());
            if (!replaceAll) {   // beside those known already
                q.prepare(QStringLiteral("SELECT texts FROM about WHERE block=?"));
                q.addBindValue(it.key());
                if (q.exec() && q.next()) {
                    Block all = unpacked(q.value(0).toByteArray());
                    all.insert(*it);
                    texts = packed(all);
                }
                q.finish();
            }
            if (texts.isEmpty()) texts = packed(*it);
            q.prepare(QStringLiteral("INSERT OR REPLACE INTO about (block, texts) VALUES (?,?)"));
            q.addBindValue(it.key());
            q.addBindValue(texts);
            if (!q.exec()) return false;
        }
        return true;
    }

private:
    struct Row {
        int number;
        QString topics;
        int period, ease, downloads;
    };
    QSqlDatabase m_db;
    QHash<QString, int> m_topics;
    QStringList m_newTopics;
    QList<Row> m_books;
    QMap<int, Block> m_blocks;
    QHash<int, QByteArray> m_ready;
    bool m_packed = false;
};

// One book of the full list (pg44512.rdf). Its files, two thirds of the text, aren't looked at.
GutenbergFacts::Facts readRdf(int number, const QByteArray& all)
{
    GutenbergFacts::Facts f;
    f.number = number;
    static const QByteArray from = "<dcterms:hasFormat>", to = "</dcterms:hasFormat>";
    QByteArray data = all;
    if (const qsizetype a = all.indexOf(from), b = all.lastIndexOf(to); a > 0 && b > a) data = all.first(a) + all.sliced(b + to.size());
    QXmlStreamReader x(data);
    struct Person {
        QString name, born, died, role;
        bool in = false;
    } person;
    QStringList people;
    QString in;   // "subject", "bookshelf", "language" while inside one
    static const QHash<QString, QString> roles{{QStringLiteral("trl"), QStringLiteral("Translator")}, {QStringLiteral("edt"), QStringLiteral("Editor")},
                                               {QStringLiteral("ill"), QStringLiteral("Illustrator")}, {QStringLiteral("com"), QStringLiteral("Compiler")}};
    auto flush = [&] {
        if (!person.name.isEmpty()) {
            QString p = person.name;
            if (!person.born.isEmpty() || !person.died.isEmpty()) {
                const auto year = [](const QString& y) { return y.startsWith(QLatin1Char('-')) ? y.mid(1) + QStringLiteral(" BCE") : y; };
                p += QStringLiteral(", ") + year(person.born) + QLatin1Char('-') + year(person.died);
            }
            people << (person.role.isEmpty() ? p : p + QStringLiteral(" [%1]").arg(person.role));
        }
        person = {};
    };
    while (!x.atEnd()) {
        switch (x.readNext()) {
        case QXmlStreamReader::StartElement: {
            const QStringView name = x.name();
            const bool relator = x.prefix() == QLatin1String("marcrel");
            if (name == QLatin1String("creator") || relator) {
                flush();
                person.in = !relator || roles.contains(name.toString());
                person.role = relator ? roles.value(name.toString()) : QString();
            } else if (person.in && name == QLatin1String("name")) {
                person.name = x.readElementText().simplified();
            } else if (person.in && name == QLatin1String("birthdate")) {
                person.born = x.readElementText().trimmed();
            } else if (person.in && name == QLatin1String("deathdate")) {
                person.died = x.readElementText().trimmed();
            } else if (name == QLatin1String("issued")) {
                f.issued = x.readElementText().trimmed();
            } else if (name == QLatin1String("downloads")) {
                f.downloads = x.readElementText().trimmed().toInt();
            } else if (name == QLatin1String("marc520")) {
                f.description = x.readElementText().simplified();
            } else if (name == QLatin1String("marc908")) {
                static const QRegularExpression score(QStringLiteral("score:\\s*(-?\\d+(?:\\.\\d+)?)"));
                if (const auto m = score.match(x.readElementText()); m.hasMatch()) f.ease = qRound(m.captured(1).toDouble() * 10);
            } else if (name == QLatin1String("subject") || name == QLatin1String("bookshelf")) {
                in = name.toString();
            } else if (!in.isEmpty() && name == QLatin1String("memberOf")) {
                // A library's shelf mark ("PQ") is no subject.
                for (const QXmlStreamAttribute& a : x.attributes())
                    if (a.name() == QLatin1String("resource") && a.value().endsWith(QLatin1String("/LCC"))) in.clear();
            } else if (!in.isEmpty() && name == QLatin1String("value")) {
                const QString value = x.readElementText().simplified();
                if (in == QLatin1String("subject")) {
                    f.subjects << value;
                } else if (const QString t = GutenbergFacts::topicOf(value); !t.isEmpty()) {
                    f.topics << t;
                }
                in.clear();
            }
            break;
        }
        case QXmlStreamReader::EndElement:
            if (x.name() == QLatin1String("creator") || x.prefix() == QLatin1String("marcrel")) flush();
            else if (x.name() == QLatin1String("subject") || x.name() == QLatin1String("bookshelf")) in.clear();
            break;
        default: break;
        }
    }
    f.people = people.join(QStringLiteral("; "));
    return f;
}

#ifdef HAVE_LIBARCHIVE
struct Source {
    GutenbergFacts::Pipe* pipe;
    QFile file;
    QByteArray now;
    qint64 passed = 0;
    std::function<void(qint64)> taken;   // so many bytes have been read
    const std::atomic<bool>* stop;
};

la_ssize_t nextPiece(archive*, void* data, const void** buffer)
{
    auto* s = static_cast<Source*>(data);
    if (s->file.isOpen()) {
        s->now = *s->stop ? QByteArray() : s->file.read(1 << 20);
    } else {
        QMutexLocker lock(&s->pipe->mutex);
        while (s->pipe->chunks.isEmpty() && !s->pipe->ended && !s->pipe->broken && !*s->stop) s->pipe->more.wait(&s->pipe->mutex, 200);
        if (s->pipe->broken || *s->stop) return -1;
        s->now = s->pipe->chunks.isEmpty() ? QByteArray() : s->pipe->chunks.takeFirst();
        s->pipe->size -= s->now.size();
    }
    s->passed += s->now.size();
    s->taken(s->passed);
    *buffer = s->now.constData();
    return s->now.size();
}
#endif

}  // namespace

GutenbergFacts::GutenbergFacts(const QString& databaseFile, QObject* parent)
    : QObject(parent), m_file(databaseFile), m_url(QStringLiteral("https://www.gutenberg.org/cache/epub/feeds/rdf-files.tar.bz2"))
{
    m_pool.setMaxThreadCount(1);   // one list at a time
}

GutenbergFacts::~GutenbergFacts()
{
    m_stop = true;
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
    m_pool.waitForDone();
}

QString GutenbergFacts::topicOf(const QString& bookshelf)
{
    static const QString category = QStringLiteral("Category:");
    return bookshelf.startsWith(category) ? bookshelf.mid(category.size()).trimmed() : QString();
}

int GutenbergFacts::levelOf(int ease)
{
    if (ease == GutenbergFacet::kNoEase) return -1;
    return ease >= 900 ? 0 : ease >= 800 ? 1 : ease >= 700 ? 2 : ease >= 600 ? 3 : ease >= 500 ? 4 : ease >= 300 ? 5 : 6;
}

QString GutenbergFacts::personName(const QString& listed)
{
    static const QRegularExpression spelledOut(QStringLiteral("\\s*\\([^)]*\\)"));
    static const QRegularExpression digit(QStringLiteral("\\d"));
    static const QRegularExpression generation(QStringLiteral("^(?:Jr\\.?|Sr\\.?|I{1,3}|IV|V)$"));
    QString s = listed;
    s.remove(spelledOut);
    QStringList parts;
    const QStringList all = s.split(QLatin1Char(','));
    for (qsizetype i = 0; i < all.size(); ++i) {
        const QString p = all.at(i).trimmed();
        if (!p.isEmpty() && (i == 0 || (p != QLatin1String("-") && !p.contains(digit)))) parts << p;   // without the years of a life
    }
    if (parts.size() < 2) return parts.value(0);
    // "Leonardo, da Vinci" and "Thomas, à Kempis" are in their order already.
    if (parts.at(1).at(0).isLower()) return parts.at(0) + QLatin1Char(' ') + parts.at(1);
    QString n = parts.at(1) + QLatin1Char(' ') + parts.at(0);
    for (qsizetype i = 2; i < parts.size(); ++i)
        if (generation.match(parts.at(i)).hasMatch()) n += QLatin1Char(' ') + parts.at(i);
    return n;
}

QList<GutenbergFacts::Listed> GutenbergFacts::people(const QString& authors)
{
    static const QRegularExpression role(QStringLiteral("\\s*\\[([^\\]]*)\\]\\s*$"));
    QList<Listed> out;
    for (const QString& one : authors.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const auto m = role.match(one);
        const QString who = m.hasMatch() ? one.left(m.capturedStart()) : one;
        Listed p;
        p.name = personName(who);
        if (p.name.isEmpty()) continue;
        p.role = m.hasMatch() ? m.captured(1).trimmed().toLower() : QString();
        if (p.role == QLatin1String("author")) p.role.clear();
        if (const qsizetype comma = who.lastIndexOf(QLatin1Char(',')); comma > 0) {
            const Life life = lifeOf(who.mid(comma + 1));
            p.years = life.shown;
            p.period = life.period;
        }
        out << p;
    }
    return out;
}

void GutenbergFacts::readCsv(const QString& s, const std::function<bool(const QStringList& fields)>& row)
{
    QStringList fields;
    QString field;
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
                fields << field;
                field.clear();
                if (!row(fields)) return;
                fields.clear();
            }
        }
    }
}

bool GutenbergFacts::isEmpty() const { return facets()->isEmpty(); }

QDate GutenbergFacts::fullListDate() const
{
    if (!QFileInfo::exists(m_file)) return {};
    const Connection c(m_file);
    return c.isOpen() ? QDate::fromString(state(c.db(), QStringLiteral("full")), Qt::ISODate) : QDate();
}

std::shared_ptr<const QHash<int, GutenbergFacet>> GutenbergFacts::facets() const
{
    if (m_facets) return m_facets;
    auto all = std::make_shared<QHash<int, GutenbergFacet>>();
    m_topics.clear();
    if (QFileInfo::exists(m_file)) {
        const Connection c(m_file);
        QSqlQuery q(c.db());
        q.setForwardOnly(true);
        QHash<int, quint8> places;
        if (c.isOpen() && q.exec(QStringLiteral("SELECT id, name FROM topics ORDER BY name")))
            while (q.next() && m_topics.size() < 255) {
                places.insert(q.value(0).toInt(), quint8(m_topics.size()));
                m_topics << q.value(1).toString();
            }
        all->reserve(80000);
        if (c.isOpen() && q.exec(QStringLiteral("SELECT number, topics, period, ease, downloads FROM books")))
            while (q.next()) {
                GutenbergFacet f;
                const QString topics = q.value(1).toString();
                for (const QStringView t : QStringView(topics).split(QLatin1Char(','), Qt::SkipEmptyParts))
                    if (const auto it = places.constFind(t.toInt()); it != places.constEnd()) f.topics << *it;
                f.period = q.value(2).toInt();
                f.ease = q.value(3).toInt();
                f.downloads = q.value(4).toInt();
                all->insert(q.value(0).toInt(), f);
            }
    }
    m_facets = all;
    return m_facets;
}

QStringList GutenbergFacts::topicNames() const
{
    facets();
    return m_topics;
}

GutenbergBook GutenbergFacts::book(int number) const
{
    GutenbergBook b;
    const auto all = facets();
    const auto facet = all->constFind(number);
    if (number <= 0 || facet == all->constEnd()) return b;
    b.number = number;
    for (const quint8 t : facet->topics) b.topics << m_topics.value(t);
    b.ease = facet->ease;
    b.downloads = facet->downloads;
    if (m_blockRead != number / kBlock) {
        m_blockRead = number / kBlock;
        m_block.clear();
        const Connection c(m_file);
        QSqlQuery q(c.db());
        q.prepare(QStringLiteral("SELECT texts FROM about WHERE block=?"));
        q.addBindValue(m_blockRead);
        if (c.isOpen() && q.exec() && q.next()) {
            const Block block = unpacked(q.value(0).toByteArray());
            for (auto it = block.cbegin(); it != block.cend(); ++it) m_block.insert(it.key(), *it);
        }
    }
    const QStringList texts = m_block.value(number);
    b.authors = readPeople(texts.value(0));
    b.translators = readPeople(texts.value(1));
    b.subjects = texts.value(2).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    b.issued = QDate::fromString(texts.value(3), Qt::ISODate);
    b.description = texts.value(4);
    static const QRegularExpression automatic(QStringLiteral("\\s*\\(This is an automatically generated summary\\.?\\)\\s*$"));
    if (const auto m = automatic.match(b.description); m.hasMatch()) {
        b.description.truncate(m.capturedStart());
        b.generated = true;
    }
    return b;
}

void GutenbergFacts::readCatalog(const QString& csvFile)
{
    if (csvFile.isEmpty()) return;
    m_pool.start([this, csvFile] {
        const QFileInfo fi(csvFile);
        const QString stamp = QStringLiteral("%1|%2").arg(fi.size()).arg(fi.lastModified(QTimeZone::UTC).toSecsSinceEpoch());
        const Connection c(m_file);
        if (!c.isOpen() || state(c.db(), QStringLiteral("catalog")) == stamp) return;
        QFile f(csvFile);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QString text = QString::fromUtf8(f.readAll());
        f.close();
        const bool full = !state(c.db(), QStringLiteral("full")).isEmpty();
        QSet<int> known;
        if (full) {
            QSqlQuery q(c.db());
            if (q.exec(QStringLiteral("SELECT number FROM books")))
                while (q.next()) known.insert(q.value(0).toInt());
        }
        Writer w(c.db());
        int number = -1, authors = -1, subjects = -1, shelves = -1, issued = -1;
        readCsv(text, [&](const QStringList& r) {
            if (number < 0) {
                number = int(r.indexOf(QStringLiteral("Text#")));
                authors = int(r.indexOf(QStringLiteral("Authors")));
                subjects = int(r.indexOf(QStringLiteral("Subjects")));
                shelves = int(r.indexOf(QStringLiteral("Bookshelves")));
                issued = int(r.indexOf(QStringLiteral("Issued")));
                return number >= 0;
            }
            Facts b;
            b.number = r.value(number).toInt();
            if (b.number <= 0 || known.contains(b.number)) return !m_stop;
            b.people = authors < 0 ? QString() : r.value(authors);
            b.issued = issued < 0 ? QString() : r.value(issued).trimmed();
            for (const QString& s : (subjects < 0 ? QString() : r.value(subjects)).split(QLatin1Char(';'), Qt::SkipEmptyParts)) b.subjects << s.simplified();
            for (const QString& s : (shelves < 0 ? QString() : r.value(shelves)).split(QLatin1Char(';'), Qt::SkipEmptyParts))
                if (const QString t = topicOf(s.trimmed()); !t.isEmpty()) b.topics << t;
            w.add(b);
            return !m_stop;
        });
        if (m_stop) return;
        w.pack(m_stop);
        QSqlDatabase db = c.db();
        db.transaction();
        const bool ok = !m_stop && w.write(!full);
        if (ok) setState(db, QStringLiteral("catalog"), stamp);
        if (!ok || !db.commit()) {
            db.rollback();
            return;
        }
        QSqlQuery(db).exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
        QMetaObject::invokeMethod(this, [this] {
            forget();
            m_blockRead = -1;
            emit changed();
        }, Qt::QueuedConnection);
    });
}

bool GutenbergFacts::canReadFullList()
{
#ifdef HAVE_LIBARCHIVE
    return true;
#else
    return false;
#endif
}

void GutenbergFacts::fetchFullList()
{
    if (m_fetch || !canReadFullList()) return;
    m_cancelled = false;
    m_received = 0;
    const QStorageInfo disk(QFileInfo(m_file).absolutePath());
    if (disk.isValid() && disk.bytesAvailable() >= 0 && disk.bytesAvailable() < kRoomNeeded) {
        emit fetched(tr("There isn't enough free space for the list: it needs about %1 MB.").arg(kRoomNeeded / 1000000));
        return;
    }
    if (!m_net) m_net = new QNetworkAccessManager(this);
    QNetworkRequest req(m_url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Biblioglot"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(60000);   // no data for a minute: give up
    auto pipe = std::make_shared<Pipe>();
    m_reply = m_net->get(req);
    m_reply->setReadBufferSize(kPipeRoom);
    connect(m_reply, &QNetworkReply::readyRead, this, &GutenbergFacts::pump);
    connect(m_reply, &QNetworkReply::finished, this, &GutenbergFacts::pump);
    beginFetch(pipe);
}

void GutenbergFacts::readFullList(const QString& file)
{
    if (m_fetch || !canReadFullList()) return;
    m_cancelled = false;
    m_received = 0;
    auto pipe = std::make_shared<Pipe>();
    pipe->file = file;
    beginFetch(pipe);
}

void GutenbergFacts::pump()
{
    if (!m_fetch || !m_reply) return;
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    QMutexLocker lock(&m_fetch->mutex);
    while (status == 200 && m_fetch->size < kPipeRoom && m_reply->bytesAvailable() > 0) {
        const QByteArray piece = m_reply->read(1 << 20);
        if (piece.isEmpty()) break;
        m_fetch->chunks << piece;
        m_fetch->size += piece.size();
        m_received += piece.size();
    }
    if (m_reply->isFinished() && (m_reply->bytesAvailable() == 0 || status != 200)) {
        const qint64 length = m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        const bool whole = m_reply->error() == QNetworkReply::NoError && status == 200 && (length <= 0 || m_received >= length);
        (whole ? m_fetch->ended : m_fetch->broken) = true;
    }
    m_fetch->more.wakeAll();
}

void GutenbergFacts::beginFetch(const std::shared_ptr<Pipe>& pipe)
{
    m_fetch = pipe;
#ifdef HAVE_LIBARCHIVE
    m_pool.start([this, pipe] {
        QString error;
        QElapsedTimer since;
        since.start();
        Source source;
        source.pipe = pipe.get();
        source.stop = &m_stop;
        std::atomic<bool>* stop = &m_stop;
        if (!pipe->file.isEmpty()) {
            source.file.setFileName(pipe->file);
            if (!source.file.open(QIODevice::ReadOnly)) error = tr("The list can't be read: %1").arg(source.file.errorString());
        }
        source.taken = [this, pipe, &since](qint64 passed) {
            if (since.elapsed() < 100 && passed < fullListSize()) return;
            since.restart();
            QMetaObject::invokeMethod(this, [this, pipe, passed] {
                if (m_fetch != pipe || m_cancelled) return;
                pump();   // room again for what has arrived
                const qint64 length = m_reply ? m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong() : 0;
                emit fetchProgress(passed, length > 0 ? length : qMax(passed, fullListSize()));
            }, Qt::QueuedConnection);
        };
        const Connection c(m_file);
        if (error.isEmpty() && !c.isOpen()) error = tr("The list can't be kept: %1").arg(c.db().lastError().text());
        Writer w(c.db());
        QDate made;
        if (error.isEmpty()) {
            archive* a = archive_read_new();
            archive_read_support_filter_bzip2(a);
            archive_read_support_filter_gzip(a);
            archive_read_support_format_tar(a);
            bool whole = archive_read_open(a, &source, nullptr, nextPiece, nullptr) == ARCHIVE_OK;
            static const QRegularExpression name(QStringLiteral("(?:^|/)pg(\\d+)\\.rdf$"));
            archive_entry* e = nullptr;
            int r = ARCHIVE_OK;
            while (whole && !*stop && !pipe->broken && ((r = archive_read_next_header(a, &e)) == ARCHIVE_OK || r == ARCHIVE_WARN)) {
                const auto m = name.match(QString::fromUtf8(archive_entry_pathname(e)));
                if (!m.hasMatch() || archive_entry_size(e) > 32 * 1024 * 1024) continue;
                made = qMax(made, QDateTime::fromSecsSinceEpoch(archive_entry_mtime(e)).date());
                QByteArray data(qsizetype(archive_entry_size(e)), Qt::Uninitialized);
                if (archive_read_data(a, data.data(), size_t(data.size())) != data.size()) {
                    whole = false;
                    break;
                }
                w.add(readRdf(m.captured(1).toInt(), data));
            }
            whole = whole && (r == ARCHIVE_EOF);
            archive_read_free(a);
            if (!*stop && (!whole || w.count() == 0)) error = tr("The list didn't arrive whole. Check the internet connection and try again.");
        }
        if (error.isEmpty() && !*stop) {
            w.pack(*stop);
            QSqlDatabase db = c.db();
            db.transaction();
            // Books only pg_catalog.csv knows (newer than the full list) are read from there again.
            const bool ok = !*stop && w.write(true);
            if (ok) {
                setState(db, QStringLiteral("full"), (made.isValid() ? made : QDate::currentDate()).toString(Qt::ISODate));
                setState(db, QStringLiteral("catalog"), QString());
            }
            if (!ok || !db.commit()) {
                error = tr("The list can't be kept: %1").arg(db.lastError().text());
                db.rollback();
            } else {
                QSqlQuery(db).exec(QStringLiteral("PRAGMA wal_checkpoint(TRUNCATE)"));
            }
        }
        QMetaObject::invokeMethod(this, [this, pipe, error] {
            if (m_fetch == pipe) endFetch(error);
        }, Qt::QueuedConnection);
    });
#endif
}

void GutenbergFacts::endFetch(const QString& error)
{
    const bool cancelled = m_cancelled;
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
        m_reply->deleteLater();
    }
    m_reply = nullptr;
    m_fetch.reset();
    m_stop = false;
    m_cancelled = false;
    if (error.isEmpty() && !cancelled) {
        forget();
        m_blockRead = -1;
        emit changed();
    }
    emit fetched(cancelled ? QStringLiteral("cancelled") : error);
}

void GutenbergFacts::cancelFetch()
{
    if (!m_fetch || m_cancelled) return;
    m_cancelled = true;
    m_stop = true;   // the reading thread ends, endFetch() follows
    QMutexLocker lock(&m_fetch->mutex);
    m_fetch->more.wakeAll();
}

void GutenbergFacts::clear()
{
    cancelFetch();
    m_pool.start([this] {
        if (!QFileInfo::exists(m_file)) return;
        const Connection c(m_file);
        if (!c.isOpen()) return;
        QSqlQuery q(c.db());
        for (const char* sql : {"DELETE FROM about", "DELETE FROM books", "DELETE FROM topics", "DELETE FROM state", "VACUUM", "PRAGMA wal_checkpoint(TRUNCATE)"}) {
            q.exec(QString::fromLatin1(sql));
            q.finish();
        }
        QMetaObject::invokeMethod(this, [this] {
            forget();
            m_blockRead = -1;
            emit changed();
        }, Qt::QueuedConnection);
    });
}

}  // namespace core
