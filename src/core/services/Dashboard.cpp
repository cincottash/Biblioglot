#include "Dashboard.h"

#include "Library.h"
#include "core/translate/LanguagePacks.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QLocale>
#include <QMap>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace core::stats {

namespace {

QString T(const char* s) { return QCoreApplication::translate("Dashboard", s); }

// Words, notes and reviews have UTC times; the dashboard counts them by the reader's local day.
QDate localDay(const QString& iso)
{
    QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
    if (!t.isValid()) t = QDateTime::fromString(iso, Qt::ISODate);
    return t.isValid() ? t.toLocalTime().date() : QDate();
}

QString number(double v) { return QLocale().toString(qint64(std::llround(v))); }

QString languageName(const QString& code)
{
    const QString c = code.section(QLatin1Char('-'), 0, 0).toLower();
    if (c.isEmpty()) return T("Not Known");
    const QString name = languages::displayName(c);
    return name.isEmpty() ? c : name;
}

struct ReadRow {
    int book = 0;
    QDate day;
    int seconds = 0, pages = 0;
    qint64 chars = 0;
    QString device;   // empty: this device
};

struct BookRow {
    QString title, author, language, path, added;
    bool finished = false;
    double progress = 0;
};

// A breakdown, largest first, the rest past `keep` as "Other".
void fillBreakdown(Card& c, QHash<QString, double> parts, int keep = 8)
{
    QList<QPair<QString, double>> list;
    for (auto it = parts.cbegin(); it != parts.cend(); ++it)
        if (it.value() > 0) list << qMakePair(it.key(), it.value());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    double other = 0;
    for (int i = 0; i < list.size(); ++i) {
        if (i < keep) {
            c.labels << list[i].first;
            c.values << list[i].second;
        } else {
            other += list[i].second;
        }
    }
    if (other > 0) {
        c.labels << T("Other");
        c.values << other;
    }
}

// A breakdown in a fixed order (weekdays, hours), zeros kept.
void fillOrdered(Card& c, const QStringList& labels, const QList<double>& values)
{
    c.labels = labels;
    c.values = values;
}

}  // namespace

QString duration(int seconds)
{
    const int minutes = qMax(0, seconds) / 60;
    if (minutes < 60) return T("%1 min").arg(minutes);
    return T("%1 h %2 min").arg(minutes / 60).arg(minutes % 60);
}

QStringList stylesFor(Kind kind)
{
    switch (kind) {
    case Kind::Number: return {QStringLiteral("number")};
    case Kind::Series: return {QStringLiteral("bars"), QStringLiteral("line"), QStringLiteral("area"), QStringLiteral("number"), QStringLiteral("table")};
    case Kind::Breakdown: return {QStringLiteral("hbars"), QStringLiteral("donut"), QStringLiteral("bars"), QStringLiteral("table")};
    case Kind::List: return {QStringLiteral("list")};
    case Kind::Calendar: return {QStringLiteral("calendar"), QStringLiteral("bars"), QStringLiteral("number")};
    }
    return {QStringLiteral("number")};
}

QStringList cardIds()
{
    QStringList ids;
    for (const Card& c : dashboard(nullptr, Range(), QDate::currentDate())) ids << c.id;
    return ids;
}

QList<Card> dashboard(Library* library, const Range& range, const QDate& today)
{
    // The figures, read once.
    QList<ReadRow> reads;
    QHash<int, BookRow> books;
    struct WordRow {
        int book = 0;
        QDate added;
        QString language, text, lemma, translation, pos, direction;
        int lookups = 0;
        bool starred = false;
    };
    QList<WordRow> words;
    QHash<int, int> cardStates;               // state -> cards
    QHash<QString, int> cardDirections;
    QList<QPair<QDate, int>> reviews;         // day, rating
    QHash<QDate, int> practised;
    QHash<int, int> hourSeconds;              // hour -> seconds (this device)
    QDate hoursFrom;
    struct NoteRow {
        int book = 0, kind = 0;
        QDate created;
        QString color;
        bool hasNote = false;
    };
    QList<NoteRow> notes;
    QList<QPair<QDate, QString>> answers;     // day, engine
    struct DeviceRow {
        QString id, name, platform, written;
    };
    QList<DeviceRow> devices;
    QString thisDevice = T("This Device");

    const QDate first = range.days > 0 ? today.addDays(-(range.days - 1)) : QDate();
    auto inRange = [&](const QDate& d) { return d.isValid() && d <= today && (!first.isValid() || d >= first); };
    auto bookOk = [&](int book) { return range.bookId <= 0 || book == range.bookId; };

    if (library && library->isOpen()) {
        const QSqlDatabase db = QSqlDatabase::database(library->connectionName());
        QSqlQuery q(db);
        if (q.exec(QStringLiteral("SELECT b.id, b.title, b.author, b.language, b.path, b.added, b.finished, COALESCE(p.progress, 0) "
                                  "FROM books b LEFT JOIN positions p ON p.book_id=b.id")))
            while (q.next())
                books.insert(q.value(0).toInt(), {q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), q.value(4).toString(),
                                                  q.value(5).toString(), q.value(6).toInt() != 0, q.value(7).toDouble()});
        if (q.exec(QStringLiteral("SELECT book_id, day, seconds, pages, chars, '' FROM reading_log "
                                  "UNION ALL SELECT book_id, day, seconds, pages, chars, device FROM reading_log_remote")))
            while (q.next())
                reads << ReadRow{q.value(0).toInt(), QDate::fromString(q.value(1).toString(), Qt::ISODate), q.value(2).toInt(), q.value(3).toInt(),
                                 q.value(4).toLongLong(), q.value(5).toString()};
        if (q.exec(QStringLiteral("SELECT COALESCE(book_id, 0), added, language, text, lemma, translation, part_of_speech, lookups, starred "
                                  "FROM words WHERE passage=0")))
            while (q.next())
                words << WordRow{q.value(0).toInt(), localDay(q.value(1).toString()), q.value(2).toString(), q.value(3).toString(),
                                 q.value(4).toString(), q.value(5).toString(), q.value(6).toString(), QString(), q.value(7).toInt(),
                                 q.value(8).toInt() != 0};
        if (q.exec(QStringLiteral("SELECT c.state, c.direction, COALESCE(w.book_id, 0) FROM cards c JOIN words w ON w.id=c.word_id")))
            while (q.next())
                if (bookOk(q.value(2).toInt())) {
                    ++cardStates[q.value(0).toInt()];
                    ++cardDirections[q.value(1).toString()];
                }
        if (q.exec(QStringLiteral("SELECT r.reviewed, r.rating, COALESCE(w.book_id, 0) FROM reviews r JOIN cards c ON c.id=r.card_id "
                                  "JOIN words w ON w.id=c.word_id")))
            while (q.next())
                if (bookOk(q.value(2).toInt())) reviews << qMakePair(localDay(q.value(0).toString()), q.value(1).toInt());
        if (q.exec(QStringLiteral("SELECT day, cards FROM practice_log")))
            while (q.next()) practised[QDate::fromString(q.value(0).toString(), Qt::ISODate)] += q.value(1).toInt();
        if (q.exec(QStringLiteral("SELECT day, hour, seconds FROM reading_hours")))
            while (q.next()) {
                const QDate d = QDate::fromString(q.value(0).toString(), Qt::ISODate);
                if (!hoursFrom.isValid() || d < hoursFrom) hoursFrom = d;
                if (inRange(d)) hourSeconds[q.value(1).toInt()] += q.value(2).toInt();
            }
        if (q.exec(QStringLiteral("SELECT book_id, kind, created, color, note FROM annotations")))
            while (q.next())
                notes << NoteRow{q.value(0).toInt(), q.value(1).toInt(), localDay(q.value(2).toString()), q.value(3).toString(),
                                 !q.value(4).toString().trimmed().isEmpty()};
        if (q.exec(QStringLiteral("SELECT created, provider FROM translation_cache")))
            while (q.next()) answers << qMakePair(localDay(q.value(0).toString()), q.value(1).toString());
        if (q.exec(QStringLiteral("SELECT device_id, name, platform, written FROM sync_devices")))
            while (q.next()) devices << DeviceRow{q.value(0).toString(), q.value(1).toString(), q.value(2).toString(), q.value(3).toString()};
        if (q.exec(QStringLiteral("SELECT device_name FROM sync_state WHERE id=1")) && q.next() && !q.value(0).toString().isEmpty())
            thisDevice = q.value(0).toString();
    }

    // The days the series cover: the range, or (all time) from the first day anything was done.
    QDate from = first;
    if (!from.isValid()) {
        from = today;
        for (const ReadRow& r : reads)
            if (r.day.isValid() && r.day < from) from = r.day;
        for (const WordRow& w : words)
            if (w.added.isValid() && w.added < from) from = w.added;
        for (const NoteRow& n : notes)
            if (n.created.isValid() && n.created < from) from = n.created;
    }
    QStringList days;
    for (QDate d = from; d <= today; d = d.addDays(1)) days << d.toString(Qt::ISODate);
    auto series = [&](const QHash<QDate, double>& byDay) {
        QList<double> v;
        for (QDate d = from; d <= today; d = d.addDays(1)) v << byDay.value(d);
        return v;
    };
    const QString rangeText = range.days > 0 ? T("in the last %1 days").arg(range.days) : T("in all");
    auto title = [&](int book) { const BookRow b = books.value(book); return b.title.isEmpty() ? T("A Removed Book") : b.title; };

    QList<Card> out;
    auto add = [&](Card c) { out << c; };

    // ---------------------------------------------------------------- Reading
    QHash<QDate, double> minutesByDay, pagesByDay, charsByDay, secondsByDayAll;
    QHash<QString, double> byBook, byLanguage, byDevice, byAuthor;
    QList<double> weekdays(7, 0.0);
    int rangeSeconds = 0, rangePages = 0, todaySeconds = 0, todayPages = 0;
    qint64 rangeChars = 0;
    QSet<QDate> activeAll;
    QHash<QDate, int> yearSeconds;
    for (const ReadRow& r : reads) {
        if (!bookOk(r.book) || !r.day.isValid()) continue;
        secondsByDayAll[r.day] += r.seconds;
        if (r.day > today.addDays(-366)) yearSeconds[r.day] += r.seconds;
        if (r.day == today) {
            todaySeconds += r.seconds;
            todayPages += r.pages;
        }
        if (!inRange(r.day)) continue;
        rangeSeconds += r.seconds;
        rangePages += r.pages;
        rangeChars += r.chars;
        minutesByDay[r.day] += r.seconds / 60.0;
        pagesByDay[r.day] += r.pages;
        charsByDay[r.day] += double(r.chars);
        byBook[title(r.book)] += r.seconds / 60.0;
        byLanguage[languageName(books.value(r.book).language)] += r.seconds / 60.0;
        const BookRow b = books.value(r.book);
        if (!b.author.isEmpty()) byAuthor[b.author] += r.seconds / 60.0;
        QString device = thisDevice;
        if (!r.device.isEmpty()) {
            device = r.device.left(8);
            for (const DeviceRow& d : devices)
                if (d.id == r.device && !d.name.isEmpty()) device = d.name;
        }
        byDevice[device] += r.seconds / 60.0;
        weekdays[r.day.dayOfWeek() - 1] += r.seconds / 60.0;
    }
    for (auto it = secondsByDayAll.cbegin(); it != secondsByDayAll.cend(); ++it)
        if (it.value() >= 60) activeAll.insert(it.key());
    for (const auto& [d, rating] : std::as_const(reviews)) {
        Q_UNUSED(rating);
        if (d.isValid()) activeAll.insert(d);
    }
    for (auto it = practised.cbegin(); it != practised.cend(); ++it)
        if (it.value() > 0) activeAll.insert(it.key());
    int readingDays = 0;
    for (auto it = minutesByDay.cbegin(); it != minutesByDay.cend(); ++it)
        if (it.value() >= 1) ++readingDays;

    {
        Card c{QStringLiteral("reading.time"), T("Reading"), T("Time Read"), T("Minutes read each day, on every device.")};
        c.kind = Kind::Series;
        c.value = duration(rangeSeconds);
        c.detail = T("%1 a reading day · %2").arg(duration(readingDays ? rangeSeconds / readingDays : 0), rangeText);
        c.labels = days;
        c.values = series(minutesByDay);
        c.unit = T("min");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("reading.today"), T("Reading"), T("Read Today"), T("Time read today, and the pages turned.")};
        c.value = duration(todaySeconds);
        c.detail = T("%1 pages").arg(number(todayPages));
        add(c);
    }
    {
        int streak = 0, best = 0;
        QDate d = activeAll.contains(today) ? today : today.addDays(-1);
        while (activeAll.contains(d)) {
            ++streak;
            d = d.addDays(-1);
        }
        QList<QDate> all(activeAll.cbegin(), activeAll.cend());
        std::sort(all.begin(), all.end());
        int run = 0;
        for (int i = 0; i < all.size(); ++i) {
            run = i > 0 && all[i - 1].addDays(1) == all[i] ? run + 1 : 1;
            best = qMax(best, run);
        }
        Card c{QStringLiteral("reading.streak"), T("Reading"), T("Days in a Row"),
               T("Days in a row with a minute of reading or some practice; today counts once there is some.")};
        c.value = number(streak);
        c.detail = T("Best: %1 days").arg(number(best));
        add(c);
    }
    {
        Card c{QStringLiteral("reading.pages"), T("Reading"), T("Pages Turned"), T("Pages turned forward each day.")};
        c.kind = Kind::Series;
        c.value = number(rangePages);
        c.detail = rangeText;
        c.labels = days;
        c.values = series(pagesByDay);
        c.unit = T("pages");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.average"), T("Reading"), T("Average Reading Day"), T("The time read on a day with any reading.")};
        c.value = duration(readingDays ? rangeSeconds / readingDays : 0);
        c.detail = T("%1 days with reading · %2").arg(number(readingDays), rangeText);
        add(c);
    }
    {
        Card c{QStringLiteral("reading.calendar"), T("Reading"), T("Reading Calendar"), T("Every day of the last year, darker for more time read.")};
        c.kind = Kind::Calendar;
        int total = 0, active = 0;
        for (QDate d = today.addDays(-364); d <= today; d = d.addDays(1)) {
            c.labels << d.toString(Qt::ISODate);
            c.values << yearSeconds.value(d) / 60.0;
            total += yearSeconds.value(d);
            if (yearSeconds.value(d) >= 60) ++active;
        }
        c.value = T("%1 days").arg(number(active));
        c.detail = T("%1 in the last year").arg(duration(total));
        c.unit = T("min");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("reading.weekdays"), T("Reading"), T("Days of the Week"), T("Minutes read on each day of the week.")};
        c.kind = Kind::Breakdown;
        QStringList names;
        for (int d = 1; d <= 7; ++d) names << QLocale().dayName(d, QLocale::ShortFormat);
        fillOrdered(c, names, weekdays);
        const int most = int(std::max_element(weekdays.begin(), weekdays.end()) - weekdays.begin());
        c.value = rangeSeconds > 0 ? QLocale().dayName(most + 1) : QString();
        c.detail = rangeSeconds > 0 ? T("the most reading · %1").arg(rangeText) : rangeText;
        c.unit = T("min");
        c.style = QStringLiteral("bars");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.hours"), T("Reading"), T("Time of Day"), T("Minutes read in each hour of the day, on this device.")};
        c.kind = Kind::Breakdown;
        QStringList names;
        QList<double> values;
        int most = -1;
        for (int h = 0; h < 24; ++h) {
            names << QStringLiteral("%1").arg(h, 2, 10, QLatin1Char('0'));
            values << hourSeconds.value(h) / 60.0;
            if (hourSeconds.value(h) > 0 && (most < 0 || hourSeconds.value(h) > hourSeconds.value(most))) most = h;
        }
        fillOrdered(c, names, values);
        c.value = most >= 0 ? QStringLiteral("%1:00").arg(most, 2, 10, QLatin1Char('0')) : QString();
        c.detail = hoursFrom.isValid() ? T("the most reading · this device, since %1").arg(QLocale().toString(hoursFrom, QLocale::ShortFormat))
                                       : T("This device keeps it from now on.");
        c.unit = T("min");
        c.wide = true;
        c.style = QStringLiteral("bars");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.speed"), T("Reading"), T("Reading Speed"), T("Characters read a minute, on days with 5 minutes of reading or more.")};
        c.kind = Kind::Series;
        QHash<QDate, double> speed;
        for (auto it = minutesByDay.cbegin(); it != minutesByDay.cend(); ++it)
            if (it.value() >= 5 && charsByDay.value(it.key()) > 0) speed[it.key()] = charsByDay.value(it.key()) / it.value();
        const double average = rangeSeconds >= 300 && rangeChars > 0 ? rangeChars / (rangeSeconds / 60.0) : 0;
        c.value = average > 0 ? T("%1 a minute").arg(number(average)) : QString();
        c.detail = average > 0 ? T("characters · about %1 words a minute").arg(number(average / 6.0)) : T("No reading yet");
        c.labels = days;
        c.values = series(speed);
        c.unit = T("characters");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.characters"), T("Reading"), T("Text Read"), T("Characters read (pages turned forward), and about how many words.")};
        c.value = number(double(rangeChars));
        c.detail = T("characters · about %1 words · %2").arg(number(rangeChars / 6.0), rangeText);
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byBook"), T("Reading"), T("Time by Book"), T("Minutes read in each book.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byBook);
        c.value = number(byBook.size());
        c.detail = T("books read · %1").arg(rangeText);
        c.unit = T("min");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byLanguage"), T("Reading"), T("Time by Language"), T("Minutes read in each language.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byLanguage);
        c.value = number(byLanguage.size());
        c.detail = T("languages · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byDevice"), T("Reading"), T("Time by Device"), T("Minutes read on each device (Sync brings the others' time).")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byDevice);
        c.value = number(byDevice.size());
        c.detail = T("devices · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byAuthor"), T("Reading"), T("Time by Author"), T("Minutes read of each author's books.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byAuthor);
        c.value = number(byAuthor.size());
        c.detail = T("authors · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }

    // ---------------------------------------------------------------- Books
    {
        int finished = 0, reading = 0;
        for (const BookRow& b : books) {
            if (b.finished) ++finished;
            else if (b.progress > 0) ++reading;
        }
        Card c{QStringLiteral("books.finished"), T("Books"), T("Books Finished"), T("Books marked finished, and books being read.")};
        c.value = number(finished);
        c.detail = T("%1 being read").arg(number(reading));
        add(c);
    }
    {
        Card c{QStringLiteral("books.inProgress"), T("Books"), T("Books Being Read"), T("Each book started and not finished: how far, and the time read in it.")};
        c.kind = Kind::List;
        c.columns = {T("Book"), T("Read"), T("Time")};
        QHash<int, int> seconds;
        for (const ReadRow& r : reads) seconds[r.book] += r.seconds;
        QList<int> ids;
        for (auto it = books.cbegin(); it != books.cend(); ++it)
            if (!it->finished && it->progress > 0 && bookOk(it.key())) ids << it.key();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) { return books[a].progress > books[b].progress; });
        for (int id : ids) c.rows << QStringList{books[id].title, QStringLiteral("%1%").arg(int(books[id].progress * 100 + 0.5)), duration(seconds.value(id))};
        c.value = number(ids.size());
        c.detail = T("books started");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("books.library"), T("Books"), T("Library by Language"), T("The books in the library, by language.")};
        c.kind = Kind::Breakdown;
        QHash<QString, double> parts;
        for (const BookRow& b : books)
            if (!b.path.startsWith(QLatin1String("sync:"))) parts[languageName(b.language)] += 1;
        fillBreakdown(c, parts);
        c.value = number(books.size());
        c.detail = T("books in the library");
        c.unit = T("books");
        add(c);
    }
    {
        Card c{QStringLiteral("books.formats"), T("Books"), T("Library by Format"), T("The books in the library, by kind of file.")};
        c.kind = Kind::Breakdown;
        QHash<QString, double> parts;
        for (const BookRow& b : books) {
            QString ext = QFileInfo(b.path.startsWith(QLatin1String("sync:")) ? b.path.mid(5) : b.path).suffix().toUpper();
            if (ext.isEmpty()) ext = T("Other");
            parts[ext] += 1;
        }
        fillBreakdown(c, parts);
        c.value = number(parts.size());
        c.detail = T("kinds of file");
        c.unit = T("books");
        add(c);
    }
    {
        Card c{QStringLiteral("books.added"), T("Books"), T("Books Added"), T("Books added to the library each day.")};
        c.kind = Kind::Series;
        QHash<QDate, double> byDay;
        int n = 0;
        for (const BookRow& b : books) {
            const QDate d = localDay(b.added);
            if (inRange(d)) {
                byDay[d] += 1;
                ++n;
            }
        }
        c.value = number(n);
        c.detail = rangeText;
        c.labels = days;
        c.values = series(byDay);
        c.unit = T("books");
        add(c);
    }

    // ---------------------------------------------------------------- Words
    QHash<QDate, double> newWordsByDay;
    QHash<QString, double> wordsByBook, wordsByLanguage, wordsByPos;
    int wordTotal = 0, newWords = 0, lookups = 0, starred = 0, noMeaning = 0;
    QList<const WordRow*> mine;
    for (const WordRow& w : words) {
        if (!bookOk(w.book)) continue;
        mine << &w;
        ++wordTotal;
        lookups += w.lookups;
        if (w.starred) ++starred;
        if (w.translation.trimmed().isEmpty()) ++noMeaning;
        if (inRange(w.added)) {
            ++newWords;
            newWordsByDay[w.added] += 1;
        }
        if (w.book > 0) wordsByBook[title(w.book)] += 1;
        wordsByLanguage[languageName(w.language)] += 1;
        const QString pos = w.pos.section(QLatin1Char(','), 0, 0).trimmed();
        wordsByPos[pos.isEmpty() ? T("Not Known") : pos.left(1).toUpper() + pos.mid(1)] += 1;
    }
    {
        Card c{QStringLiteral("words.total"), T("Words"), T("Words in the Word List"), T("Every word and phrase in the Word List, and the new ones.")};
        c.value = number(wordTotal);
        c.detail = T("%1 new · %2").arg(number(newWords), rangeText);
        add(c);
    }
    {
        Card c{QStringLiteral("words.new"), T("Words"), T("New Words"), T("Words added to the Word List each day (looked up or highlighted).")};
        c.kind = Kind::Series;
        c.value = number(newWords);
        c.detail = rangeText;
        c.labels = days;
        c.values = series(newWordsByDay);
        c.unit = T("words");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("words.lookups"), T("Words"), T("Lookups"), T("How many times the Word List's words were looked up.")};
        c.value = number(lookups);
        c.detail = T("%1 a word").arg(QLocale().toString(wordTotal ? double(lookups) / wordTotal : 0.0, 'f', 1));
        add(c);
    }
    {
        Card c{QStringLiteral("words.starred"), T("Words"), T("Starred Words"), T("Words starred in the Word List or on a flashcard, and words still without a meaning.")};
        c.value = number(starred);
        c.detail = T("%1 without a meaning").arg(number(noMeaning));
        add(c);
    }
    {
        Card c{QStringLiteral("words.mostLookedUp"), T("Words"), T("Most Looked Up"), T("The words looked up most often.")};
        c.kind = Kind::List;
        c.columns = {T("Word"), T("Meaning"), T("Looked Up")};
        QList<const WordRow*> top = mine;
        std::sort(top.begin(), top.end(), [](const WordRow* a, const WordRow* b) { return a->lookups > b->lookups; });
        for (int i = 0; i < top.size() && i < 15 && top[i]->lookups > 0; ++i)
            c.rows << QStringList{top[i]->lemma.isEmpty() ? top[i]->text : top[i]->lemma, top[i]->translation, number(top[i]->lookups)};
        c.value = c.rows.isEmpty() ? QString() : c.rows.first().value(0);
        c.detail = c.rows.isEmpty() ? T("No lookups yet") : T("looked up most");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("words.recent"), T("Words"), T("Newest Words"), T("The words added last.")};
        c.kind = Kind::List;
        c.columns = {T("Word"), T("Meaning"), T("Book")};
        QList<const WordRow*> recent = mine;
        std::sort(recent.begin(), recent.end(), [](const WordRow* a, const WordRow* b) { return a->added > b->added; });
        for (int i = 0; i < recent.size() && i < 15; ++i)
            c.rows << QStringList{recent[i]->lemma.isEmpty() ? recent[i]->text : recent[i]->lemma, recent[i]->translation,
                                  recent[i]->book > 0 ? title(recent[i]->book) : QString()};
        c.value = c.rows.isEmpty() ? QString() : c.rows.first().value(0);
        c.detail = T("added last");
        c.wide = true;
        add(c);
    }
    {
        Card c{QStringLiteral("words.byBook"), T("Words"), T("Words by Book"), T("The Word List's words, by the book they were met in.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, wordsByBook);
        c.value = number(wordsByBook.size());
        c.detail = T("books");
        c.unit = T("words");
        add(c);
    }
    {
        Card c{QStringLiteral("words.byLanguage"), T("Words"), T("Words by Language"), T("The Word List's words, by language.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, wordsByLanguage);
        c.value = number(wordsByLanguage.size());
        c.detail = T("languages");
        c.unit = T("words");
        add(c);
    }
    {
        Card c{QStringLiteral("words.partOfSpeech"), T("Words"), T("Kinds of Word"), T("The Word List's words by part of speech (noun, verb...).")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, wordsByPos);
        c.value = number(wordsByPos.size());
        c.detail = T("kinds");
        c.unit = T("words");
        add(c);
    }

    // ---------------------------------------------------------------- Practice
    {
        Card c{QStringLiteral("practice.practised"), T("Practice"), T("Flashcards Gone Through"), T("Flashcards gone through each day, on this device.")};
        c.kind = Kind::Series;
        QHash<QDate, double> byDay;
        int n = 0;
        for (auto it = practised.cbegin(); it != practised.cend(); ++it)
            if (inRange(it.key())) {
                byDay[it.key()] += it.value();
                n += it.value();
            }
        c.value = number(n);
        c.detail = rangeText;
        c.labels = days;
        c.values = series(byDay);
        c.unit = T("cards");
        add(c);
    }
    {
        Card c{QStringLiteral("practice.cards"), T("Practice"), T("Flashcards"), T("The flashcards made so far: new, being learned, learned.")};
        c.kind = Kind::Breakdown;
        int total = 0;
        for (auto it = cardStates.cbegin(); it != cardStates.cend(); ++it) total += it.value();
        fillOrdered(c, {T("New"), T("Learning"), T("Learned"), T("Relearning")},
                    {double(cardStates.value(0)), double(cardStates.value(1)), double(cardStates.value(2)), double(cardStates.value(3))});
        c.value = number(total);
        c.detail = T("cards");
        c.unit = T("cards");
        add(c);
    }
    {
        Card c{QStringLiteral("practice.directions"), T("Practice"), T("Flashcard Directions"), T("The flashcards by direction (Spanish to English, the other way, definitions, sentences).")};
        c.kind = Kind::Breakdown;
        QHash<QString, double> parts;
        const QHash<QString, QString> names{{QStringLiteral("recognize"), T("Recognize")}, {QStringLiteral("recall"), T("Recall")},
                                            {QStringLiteral("definition"), T("Definition")}, {QStringLiteral("cloze"), T("Sentence")}};
        for (auto it = cardDirections.cbegin(); it != cardDirections.cend(); ++it) parts[names.value(it.key(), it.key())] += it.value();
        fillBreakdown(c, parts);
        c.value = number(parts.size());
        c.detail = T("directions");
        c.unit = T("cards");
        add(c);
    }
    {
        Card c{QStringLiteral("practice.reviews"), T("Practice"), T("Rated Answers"), T("Flashcards rated Again, Hard, Good or Easy each day, before rating was taken out (practice since then counts in Flashcards Gone Through).")};
        c.kind = Kind::Series;
        QHash<QDate, double> byDay;
        int n = 0, remembered = 0;
        for (const auto& [d, rating] : std::as_const(reviews))
            if (inRange(d)) {
                byDay[d] += 1;
                ++n;
                if (rating > 1) ++remembered;
            }
        c.value = number(n);
        c.detail = n > 0 ? T("%1% remembered · %2").arg(int(100.0 * remembered / n + 0.5)).arg(rangeText) : rangeText;
        c.labels = days;
        c.values = series(byDay);
        c.unit = T("answers");
        add(c);
    }

    // ---------------------------------------------------------------- Highlights and notes
    QHash<QDate, double> highlightsByDay;
    QHash<QString, double> colors, notesByBook;
    int highlights = 0, withNotes = 0, bookmarks = 0, rangeHighlights = 0;
    for (const NoteRow& n : notes) {
        if (!bookOk(n.book)) continue;
        if (n.kind == 1) {
            ++bookmarks;
            continue;
        }
        ++highlights;
        if (n.hasNote) ++withNotes;
        colors[n.color.isEmpty() ? T("Other") : n.color.left(1).toUpper() + n.color.mid(1)] += 1;
        notesByBook[title(n.book)] += 1;
        if (inRange(n.created)) {
            ++rangeHighlights;
            highlightsByDay[n.created] += 1;
        }
    }
    {
        Card c{QStringLiteral("notes.highlights"), T("Highlights and Notes"), T("Highlights Made"), T("Highlights made each day.")};
        c.kind = Kind::Series;
        c.value = number(rangeHighlights);
        c.detail = T("%1 in all").arg(number(highlights));
        c.labels = days;
        c.values = series(highlightsByDay);
        c.unit = T("highlights");
        add(c);
    }
    {
        Card c{QStringLiteral("notes.counts"), T("Highlights and Notes"), T("Highlights, Notes and Bookmarks"), T("How many there are of each.")};
        c.kind = Kind::Breakdown;
        fillOrdered(c, {T("Highlights"), T("With a Note"), T("Bookmarks")}, {double(highlights - withNotes), double(withNotes), double(bookmarks)});
        c.value = number(highlights + bookmarks);
        c.detail = T("in all");
        add(c);
    }
    {
        Card c{QStringLiteral("notes.colors"), T("Highlights and Notes"), T("Highlight Colors"), T("The highlights by color.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, colors);
        c.value = number(colors.size());
        c.detail = T("colors used");
        c.unit = T("highlights");
        add(c);
    }
    {
        Card c{QStringLiteral("notes.byBook"), T("Highlights and Notes"), T("Highlights by Book"), T("The highlights in each book.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, notesByBook);
        c.value = number(notesByBook.size());
        c.detail = T("books");
        c.unit = T("highlights");
        add(c);
    }

    // ---------------------------------------------------------------- Translation
    {
        QHash<QString, double> engines;
        QHash<QDate, double> byDay;
        int n = 0;
        for (const auto& [d, engine] : std::as_const(answers)) {
            if (!inRange(d)) continue;
            engines[engine.isEmpty() ? T("Other") : engine] += 1;
            byDay[d] += 1;
            ++n;
        }
        Card c{QStringLiteral("translation.engines"), T("Translation"), T("Answers by Engine"), T("The answers kept from Gemini and LM Studio, by engine (the offline dictionaries' aren't kept).")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, engines);
        c.value = number(n);
        c.detail = T("answers kept · %1").arg(rangeText);
        c.unit = T("answers");
        add(c);
        Card s{QStringLiteral("translation.perDay"), T("Translation"), T("Answers Kept"), T("Answers from Gemini and LM Studio each day.")};
        s.kind = Kind::Series;
        s.value = number(n);
        s.detail = rangeText;
        s.labels = days;
        s.values = series(byDay);
        s.unit = T("answers");
        add(s);
    }

    // ---------------------------------------------------------------- Devices
    {
        Card c{QStringLiteral("devices.list"), T("Devices"), T("Devices"), T("This device and the others Sync has seen: when each last sent its changes, and the time read on it.")};
        c.kind = Kind::List;
        c.columns = {T("Device"), T("Last Sent"), T("Time Read")};
        QHash<QString, int> seconds;
        for (const ReadRow& r : reads) seconds[r.device] += r.seconds;
        c.rows << QStringList{thisDevice, T("This device"), duration(seconds.value(QString()))};
        for (const DeviceRow& d : devices) {
            const QDateTime written = QDateTime::fromString(d.written, Qt::ISODateWithMs);
            c.rows << QStringList{d.name.isEmpty() ? d.id.left(8) : d.name,
                                  written.isValid() ? QLocale().toString(written.toLocalTime(), QLocale::ShortFormat) : QString(),
                                  duration(seconds.value(d.id))};
        }
        c.value = number(c.rows.size());
        c.detail = T("devices");
        add(c);
    }
    return out;
}

}  // namespace core::stats
