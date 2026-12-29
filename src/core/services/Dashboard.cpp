#include "Dashboard.h"

#include "Annotations.h"
#include "DashboardLook.h"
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

QString capital(const QString& s) { return s.left(1).toUpper() + s.mid(1); }

// The words for a count: `one` for 1, else `many`.
QString counted(double n, const char* one, const char* many) { return T(std::llround(n) == 1 ? one : many); }

QDateTime timeOf(const QString& iso)
{
    const QDateTime t = QDateTime::fromString(iso, Qt::ISODateWithMs);
    return t.isValid() ? t : QDateTime::fromString(iso, Qt::ISODate);
}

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
    QDateTime last;   // opened, or its place kept
};

// `s` between the quotation marks of its language.
QString quoted(const QString& s, const QString& language)
{
    const QString l = language.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
    static const QStringList angled{"es", "ca", "gl", "eu", "it", "pt", "el", "ru", "uk", "be", "nb", "nn", "no", "fa", "ar"},
        low{"de", "cs", "sk", "sl", "bg", "is", "lt", "et", "ka"}, lowHigh{"pl", "hu", "ro", "hr", "sr"}, high{"sv", "da", "fi"}, corners{"ja", "zh"};
    if (l == QLatin1String("fr")) return QStringLiteral("«\u00a0%1\u00a0»").arg(s);
    if (angled.contains(l)) return QStringLiteral("«%1»").arg(s);
    if (low.contains(l)) return QStringLiteral("„%1“").arg(s);
    if (lowHigh.contains(l)) return QStringLiteral("„%1”").arg(s);
    if (high.contains(l)) return QStringLiteral("”%1”").arg(s);
    if (corners.contains(l)) return QStringLiteral("「%1」").arg(s);
    return QStringLiteral("“%1”").arg(s);
}

// The two hours in a row with the most in them, and what part of the day that is.
int bestHours(const QList<double>& hours)
{
    int best = -1;
    double most = 0;
    for (int h = 0; h < 24; ++h) {
        const double v = hours[h] + hours[(h + 1) % 24];
        if (v > most + 1e-9) {
            most = v;
            best = h;
        }
    }
    return best;
}

QString partOfDay(int hour)
{
    if (hour >= 22 || hour < 4) return T("Mostly at night");
    if (hour < 8) return T("Mostly early in the morning");
    if (hour < 11) return T("Mostly in the morning");
    if (hour < 14) return T("Mostly around midday");
    if (hour < 18) return T("Mostly in the afternoon");
    if (hour < 20) return T("Mostly in the evening");
    return T("Mostly late in the evening");
}

// `c`, turned to another hue until it can't be taken for one of `others`.
QColor apartFrom(const QColor& c, const QList<QColor>& others)
{
    auto near = [&](const QColor& x) {
        const Lch a = lchOf(x);
        for (const QColor& o : others) {
            const Lch b = lchOf(o);
            const double ax = a.c * std::cos(qDegreesToRadians(a.h)), ay = a.c * std::sin(qDegreesToRadians(a.h));
            const double bx = b.c * std::cos(qDegreesToRadians(b.h)), by = b.c * std::sin(qDegreesToRadians(b.h));
            if (std::hypot(ax - bx, ay - by) + 0.4 * std::abs(a.l - b.l) < 0.075) return true;
        }
        return false;
    };
    if (!near(c)) return c;
    Lch t = lchOf(c);
    t.c = qMax(t.c, 0.11);
    for (int i = 0; i < 9; ++i) {
        t.h = std::fmod(t.h + (i ? 40 : 0), 360);
        if (const QColor x = fromLch(t); !near(x)) return x;
    }
    return c;
}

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
    return minutes % 60 ? T("%1 h %2 min").arg(minutes / 60).arg(minutes % 60) : T("%1 h").arg(minutes / 60);
}

QString durationInFull(int seconds)
{
    const int minutes = qMax(0, seconds) / 60, h = minutes / 60, m = minutes % 60;
    const QString hours = counted(h, "%1 hour", "%1 hours").arg(number(h)), rest = counted(m, "%1 minute", "%1 minutes").arg(m);
    return h == 0 ? rest : m == 0 ? hours : hours + QLatin1Char(' ') + rest;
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

QStringList stylesOf(const Card& card)
{
    if (card.own.isEmpty()) return stylesFor(card.kind);
    QStringList styles{card.own};
    if (card.own == QLatin1String("month")) return styles << QStringLiteral("bars") << QStringLiteral("number") << QStringLiteral("table");
    return styles << stylesFor(card.kind);
}

QStringList cardIds(bool phone)
{
    // The first ones as designed; the phone's two halves (speed, hours) meet in one row.
    static const QStringList computer{
        QStringLiteral("reading.today"), QStringLiteral("reading.week"), QStringLiteral("reading.streak"),
        QStringLiteral("books.nowReading"), QStringLiteral("reading.speed"), QStringLiteral("words.mostLookedUp"),
        QStringLiteral("reading.month"), QStringLiteral("reading.hours"), QStringLiteral("practice.practised"),
        QStringLiteral("reading.calendar"), QStringLiteral("notes.highlights")};
    static const QStringList hand{
        QStringLiteral("reading.today"), QStringLiteral("reading.streak"), QStringLiteral("reading.week"),
        QStringLiteral("books.nowReading"), QStringLiteral("words.mostLookedUp"), QStringLiteral("reading.speed"),
        QStringLiteral("reading.hours"), QStringLiteral("reading.month"), QStringLiteral("practice.practised"),
        QStringLiteral("notes.highlights"), QStringLiteral("reading.calendar")};
    static const QStringList rest{
        QStringLiteral("reading.time"), QStringLiteral("reading.byBook"),
        QStringLiteral("reading.average"), QStringLiteral("reading.characters"), QStringLiteral("books.finished"), QStringLiteral("words.total"),
        QStringLiteral("reading.pages"), QStringLiteral("reading.weekdays"), QStringLiteral("words.new"),
        QStringLiteral("books.inProgress"), QStringLiteral("words.recent"),
        QStringLiteral("words.lookups"), QStringLiteral("words.starred"), QStringLiteral("words.byBook"), QStringLiteral("reading.byLanguage"),
        QStringLiteral("reading.byDevice"), QStringLiteral("reading.byAuthor"), QStringLiteral("words.byLanguage"), QStringLiteral("words.partOfSpeech"),
        QStringLiteral("notes.colors"), QStringLiteral("notes.counts"), QStringLiteral("notes.byBook"), QStringLiteral("books.library"),
        QStringLiteral("books.formats"), QStringLiteral("practice.directions"), QStringLiteral("translation.engines"),
        QStringLiteral("books.added"), QStringLiteral("translation.perDay"), QStringLiteral("devices.list"),
        QStringLiteral("practice.cards"), QStringLiteral("practice.reviews")};
    QStringList ids = (phone ? hand : computer) + rest;
    for (const Card& c : dashboard(nullptr, Range(), QDate::currentDate()))
        if (!ids.contains(c.id)) ids << c.id;
    return ids;
}

QList<Card> dashboard(Library* library, const Range& range, const QDate& today, QString* headline)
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
        QString color, at, text;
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
        if (q.exec(QStringLiteral("SELECT b.id, b.title, b.author, b.language, b.path, b.added, b.finished, COALESCE(p.progress, 0), b.last_opened, p.updated "
                                  "FROM books b LEFT JOIN positions p ON p.book_id=b.id")))
            while (q.next()) {
                const QDateTime opened = timeOf(q.value(8).toString()), kept = timeOf(q.value(9).toString());
                books.insert(q.value(0).toInt(), {q.value(1).toString(), q.value(2).toString(), q.value(3).toString(), q.value(4).toString(),
                                                  q.value(5).toString(), q.value(6).toInt() != 0, q.value(7).toDouble(),
                                                  !opened.isValid() || (kept.isValid() && kept > opened) ? kept : opened});
            }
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
        if (q.exec(QStringLiteral("SELECT book_id, kind, created, color, note, text FROM annotations")))
            while (q.next())
                notes << NoteRow{q.value(0).toInt(), q.value(1).toInt(), localDay(q.value(2).toString()), q.value(3).toString(),
                                 q.value(2).toString(), q.value(5).toString(), !q.value(4).toString().trimmed().isEmpty()};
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
    const QString rangeText = range.days == 365 ? T("in the last year") : range.days > 0 ? T("in the last %1 days").arg(range.days) : T("in all");
    auto title = [&](int book) { const BookRow b = books.value(book); return b.title.isEmpty() ? T("A Removed Book") : b.title; };
    // A book as a part of a picture: its title, author, cover and the cover's color.
    auto bookPart = [&](int book) {
        const QImage cover = library && books.contains(book) ? QImage::fromData(library->cover(book)) : QImage();
        return Part{title(book), books.value(book).author, 0, 0, QString(), coverColor(cover, title(book)), cover};
    };
    // The last seven days, today last.
    QStringList lastWeek;
    for (int i = 6; i >= 0; --i) lastWeek << today.addDays(-i).toString(Qt::ISODate);

    QList<Card> out;
    auto add = [&](Card c) { out << c; };

    // ---------------------------------------------------------------- Reading
    QHash<QDate, double> minutesByDay, pagesByDay, charsByDay, secondsByDayAll;
    QHash<QString, double> byBook, byLanguage, byDevice, byAuthor;
    QList<double> weekdays(7, 0.0);
    int rangeSeconds = 0, rangePages = 0, todaySeconds = 0, todayPages = 0, beforeSeconds = 0;
    qint64 rangeChars = 0;
    QSet<QDate> activeAll;
    QHash<QDate, int> yearSeconds;
    QHash<int, int> monthSeconds;                    // book -> seconds this month
    QHash<QDate, QHash<int, int>> monthDays;         // this month's days -> book -> seconds
    QHash<QDate, int> usualPages;                    // the 30 days before today
    QDate firstRead;
    for (const ReadRow& r : reads) {
        if (!bookOk(r.book) || !r.day.isValid()) continue;
        secondsByDayAll[r.day] += r.seconds;
        if (r.seconds > 0 && (!firstRead.isValid() || r.day < firstRead)) firstRead = r.day;
        if (r.day > today.addDays(-366)) yearSeconds[r.day] += r.seconds;
        if (first.isValid() && r.day < first && r.day >= first.addDays(-range.days)) beforeSeconds += r.seconds;
        if (r.day < today && r.day >= today.addDays(-30)) usualPages[r.day] += r.pages;
        if (r.day.year() == today.year() && r.day.month() == today.month() && r.day <= today) {
            monthSeconds[r.book] += r.seconds;
            monthDays[r.day][r.book] += r.seconds;
        }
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
        c.style = QStringLiteral("area");
        c.wide = true;
        add(c);
    }
    {
        // Today beside a usual day: the average of the days read on, of the 30 before today.
        Card c{QStringLiteral("reading.today"), T("Reading"), T("Today"),
               T("Time read, pages turned and words added today, beside a usual reading day (the average of the last 30 days).")};
        c.value = duration(todaySeconds);
        c.detail = counted(todayPages, "%1 page", "%1 pages").arg(number(todayPages));
        c.own = QStringLiteral("rings");
        c.wide = true;
        int usualDays = 0, seconds = 0, pages = 0, added = 0, addedToday = 0;
        for (QDate d = today.addDays(-30); d < today; d = d.addDays(1)) {
            if (secondsByDayAll.value(d) < 60) continue;
            ++usualDays;
            seconds += int(secondsByDayAll.value(d));
            pages += usualPages.value(d);
        }
        for (const WordRow& w : words) {
            if (!bookOk(w.book)) continue;
            if (w.added == today) ++addedToday;
            else if (w.added.isValid() && w.added < today && w.added >= today.addDays(-30) && secondsByDayAll.value(w.added) >= 60) ++added;
        }
        auto usual = [&](double sum) { return usualDays && sum > 0 ? qMax(1.0, std::round(sum / usualDays)) : 0.0; };
        c.parts << Part{T("Time"), QString(), std::floor(todaySeconds / 60.0), usual(seconds / 60.0), T("min"), QColor(0xF3, 0xB5, 0x48), QImage()}
                << Part{T("Pages"), QString(), double(todayPages), usual(pages), counted(usual(pages) > 0 ? usual(pages) : todayPages, "page", "pages"),
                        QColor(0x6F, 0xAE, 0xFF), QImage()}
                << Part{T("New Words"), QString(), double(addedToday), usual(added), counted(usual(added) > 0 ? usual(added) : addedToday, "word", "words"),
                        QColor(0x4F, 0xD1, 0xB5), QImage()};
        if (usualDays) c.note = T("of the usual day");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.week"), T("Reading"), T("Last 7 Days"), T("Minutes read on each of the last seven days, on every device.")};
        c.kind = Kind::Series;
        c.own = QStringLiteral("week");
        double seconds = 0;
        for (int i = 6; i >= 0; --i) {
            const double s = secondsByDayAll.value(today.addDays(-i));
            seconds += s;
            c.values << s / 60;
        }
        c.labels = lastWeek;
        c.value = duration(int(seconds));
        c.detail = T("%1 a day").arg(duration(int(seconds / 7)));
        c.unit = T("min");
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
        c.detail = counted(best, "Best: %1 day", "Best: %1 days").arg(number(best));
        c.own = QStringLiteral("flame");
        c.lead = counted(streak, "day in a row", "days in a row");
        c.labels = lastWeek;
        for (int i = 6; i >= 0; --i) c.values << (activeAll.contains(today.addDays(-i)) ? 1 : 0);
        add(c);
    }
    {
        // This month, each day in the color of the book read most on it.
        const QDate start(today.year(), today.month(), 1);
        const QString month = QLocale().standaloneMonthName(today.month());
        Card c{QStringLiteral("reading.month"), T("Reading"), T("Month, Book by Book"),
               T("Each day of this month in the color of the book read most on it, with its minutes.")};
        c.kind = Kind::Calendar;
        c.own = QStringLiteral("month");
        c.heading = T("%1, Book by Book").arg(month.left(1).toUpper() + month.mid(1));
        c.wide = true;
        c.unit = T("min");
        QList<int> ids;
        for (auto it = monthSeconds.cbegin(); it != monthSeconds.cend(); ++it)
            if (it.value() >= 60) ids << it.key();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) { return monthSeconds[a] != monthSeconds[b] ? monthSeconds[a] > monthSeconds[b] : a < b; });
        const int own = ids.size() > 4 ? 3 : int(ids.size());
        QList<QColor> used;
        for (int i = 0; i < own; ++i) {
            Part part = bookPart(ids[i]);
            part.color = apartFrom(part.color, used);
            part.value = monthSeconds[ids[i]] / 60.0;
            part.unit = c.unit;
            used << part.color;
            c.parts << part;
        }
        if (ids.size() > own) {
            Part part{T("Other Books"), QString(), 0, 0, c.unit, QColor(0x6D, 0x71, 0x7B), QImage()};
            for (int i = own; i < ids.size(); ++i) part.value += monthSeconds[ids[i]] / 60.0;
            c.parts << part;
        }
        double total = 0;
        int read = 0;
        for (QDate d = start; d.month() == start.month(); d = d.addDays(1)) {
            const QHash<int, int> books = monthDays.value(d);
            int seconds = 0, most = 0, owner = -1;
            for (auto it = books.cbegin(); it != books.cend(); ++it) {
                seconds += it.value();
                if (it.value() > most || (it.value() == most && owner >= 0 && it.key() < owner)) {
                    most = it.value();
                    owner = it.key();
                }
            }
            c.labels << d.toString(Qt::ISODate);
            c.values << seconds / 60.0;
            total += seconds;
            if (seconds >= 60) ++read;
            if (d <= today) {
                const int at = int(ids.indexOf(owner));
                c.owners << (seconds < 60 || at < 0 ? -1 : qMin(at, own));
            }
        }
        c.value = duration(int(total));
        c.detail = counted(read, "%1 day with reading this month", "%1 days with reading this month").arg(number(read));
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
        c.brief = T("Average Day");
        c.value = duration(readingDays ? rangeSeconds / readingDays : 0);
        c.detail = counted(readingDays, "%1 day with reading · %2", "%1 days with reading · %2").arg(number(readingDays), rangeText);
        c.half = true;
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
        c.value = counted(active, "%1 day", "%1 days").arg(number(active));
        c.detail = T("%1 in the last year").arg(duration(total));
        c.heading = T("Last 12 Months");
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
        Card c{QStringLiteral("reading.hours"), T("Reading"), T("Hours of the Day"), T("Minutes read in each hour of the day, on this device.")};
        c.kind = Kind::Breakdown;
        c.own = QStringLiteral("clock");
        c.brief = T("Hours");
        c.half = true;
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
        const int from = bestHours(values);
        if (from >= 0) {
            c.lead = T("%1 to %2").arg(from).arg((from + 2) % 24);
            c.note = from >= 19 || from < 5 ? QStringLiteral("moon") : QStringLiteral("sun");
            c.foot = partOfDay(from);
        } else {
            c.foot = most < 0 && hoursFrom.isValid() ? T("Nothing read %1").arg(rangeText) : T("Nothing yet.");
        }
        add(c);
    }
    {
        Card c{QStringLiteral("reading.speed"), T("Reading"), T("Reading Speed"),
               T("Words read a minute (six characters a word), on days with 5 minutes of reading or more.")};
        c.kind = Kind::Series;
        c.own = QStringLiteral("trend");
        c.heading = T("Speed");
        c.half = true;
        QHash<QDate, double> speed;
        for (auto it = minutesByDay.cbegin(); it != minutesByDay.cend(); ++it)
            if (it.value() >= 5 && charsByDay.value(it.key()) > 0) speed[it.key()] = charsByDay.value(it.key()) / it.value() / 6;
        const double average = rangeSeconds >= 300 && rangeChars > 0 ? rangeChars / (rangeSeconds / 60.0) : 0;
        c.value = average > 0 ? number(average / 6) : QString();
        c.lead = average > 0 ? T("words a minute") : T("No reading yet");
        c.detail = average > 0 ? T("words a minute · %1 characters").arg(number(average)) : T("No reading yet");
        c.labels = days;
        c.values = series(speed);
        c.unit = T("words a minute");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.characters"), T("Reading"), T("Text Read"), T("Characters read (pages turned forward), and about how many words.")};
        c.value = number(double(rangeChars));
        c.detail = T("characters · about %1 words · %2").arg(number(rangeChars / 6.0), rangeText);
        c.half = true;
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byBook"), T("Reading"), T("Time by Book"), T("Minutes read in each book.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byBook);
        c.value = number(byBook.size());
        c.detail = counted(byBook.size(), "book read · %1", "books read · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byLanguage"), T("Reading"), T("Time by Language"), T("Minutes read in each language.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byLanguage);
        c.value = number(byLanguage.size());
        c.detail = counted(byLanguage.size(), "language · %1", "languages · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byDevice"), T("Reading"), T("Time by Device"), T("Minutes read on each device (Sync brings the others' time).")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byDevice);
        c.value = number(byDevice.size());
        c.detail = counted(byDevice.size(), "device · %1", "devices · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }
    {
        Card c{QStringLiteral("reading.byAuthor"), T("Reading"), T("Time by Author"), T("Minutes read of each author's books.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, byAuthor);
        c.value = number(byAuthor.size());
        c.detail = counted(byAuthor.size(), "author · %1", "authors · %1").arg(rangeText);
        c.unit = T("min");
        add(c);
    }

    // ---------------------------------------------------------------- Books
    QHash<int, int> bookSeconds;
    for (const ReadRow& r : reads) bookSeconds[r.book] += r.seconds;
    {
        // The books read last, the newest in front.
        Card c{QStringLiteral("books.nowReading"), T("Books"), T("Now Reading"),
               T("The books read last and not finished; the time left goes by the time their pages took so far.")};
        c.kind = Kind::List;
        c.own = QStringLiteral("covers");
        c.wide = true;
        c.columns = {T("Book"), T("Author"), T("Read")};
        QList<int> ids;
        for (auto it = books.cbegin(); it != books.cend(); ++it)
            if (!it->finished && it->progress > 0 && it->progress < 0.995 && it->last.isValid() && bookOk(it.key())) ids << it.key();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) { return books[a].last != books[b].last ? books[a].last > books[b].last : a < b; });
        for (int id : std::as_const(ids)) {
            const BookRow& b = books[id];
            c.rows << QStringList{title(id), b.author, QStringLiteral("%1%").arg(int(b.progress * 100 + 0.5))};
            if (c.parts.size() < 3) {
                Part part = bookPart(id);
                part.value = b.progress;
                c.parts << part;
            }
        }
        c.value = ids.isEmpty() ? QString() : title(ids.first());
        c.detail = ids.isEmpty() ? QString() : counted(ids.size(), "%1 book started", "%1 books started").arg(number(ids.size()));
        if (ids.isEmpty()) {
            c.lead = T("Open a book, and it shows here with how far it is read.");
        } else {
            const double read = books[ids.first()].progress, seconds = bookSeconds.value(ids.first());
            const double left = read > 0 ? seconds / read * (1 - read) : 0;
            if (read > 0.03 && seconds >= 600 && left >= 300 && left <= 60 * 3600) c.note = T("%1 left").arg(duration(int(left)));
        }
        add(c);
    }
    {
        int finished = 0, reading = 0;
        for (const BookRow& b : books) {
            if (b.finished) ++finished;
            else if (b.progress > 0) ++reading;
        }
        Card c{QStringLiteral("books.finished"), T("Books"), T("Books Finished"), T("Books marked finished, and books being read.")};
        c.value = number(finished);
        c.detail = T("%1 being read").arg(number(reading));
        c.half = true;
        add(c);
    }
    {
        Card c{QStringLiteral("books.inProgress"), T("Books"), T("Books Being Read"), T("Each book started and not finished: how far, and the time read in it.")};
        c.kind = Kind::List;
        c.columns = {T("Book"), T("Read"), T("Time")};
        QList<int> ids;
        for (auto it = books.cbegin(); it != books.cend(); ++it)
            if (!it->finished && it->progress > 0 && bookOk(it.key())) ids << it.key();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) { return books[a].progress > books[b].progress; });
        for (int id : ids) c.rows << QStringList{books[id].title, QStringLiteral("%1%").arg(int(books[id].progress * 100 + 0.5)), duration(bookSeconds.value(id))};
        c.value = number(ids.size());
        c.detail = counted(ids.size(), "book started", "books started");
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
        c.detail = counted(books.size(), "book in the library", "books in the library");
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
        c.detail = counted(parts.size(), "kind of file", "kinds of file");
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
        wordsByPos[pos.isEmpty() ? T("Not Known") : capital(T(pos.toUtf8().constData()))] += 1;
    }
    {
        Card c{QStringLiteral("words.total"), T("Words"), T("Words in the Word List"), T("Every word and phrase in the Word List, and the new ones.")};
        c.brief = T("Word List");
        c.value = number(wordTotal);
        c.detail = T("%1 new · %2").arg(number(newWords), rangeText);
        c.half = true;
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
        add(c);
    }
    {
        Card c{QStringLiteral("words.lookups"), T("Words"), T("Lookups"), T("How many times the Word List's words were looked up.")};
        c.value = number(lookups);
        c.detail = T("%1 a word").arg(QLocale().toString(wordTotal ? double(lookups) / wordTotal : 0.0, 'f', 1));
        c.half = true;
        add(c);
    }
    {
        Card c{QStringLiteral("words.starred"), T("Words"), T("Starred Words"), T("Words starred in the Word List or on a flashcard, and words still without a meaning.")};
        c.value = number(starred);
        c.detail = T("%1 without a meaning").arg(number(noMeaning));
        c.half = true;
        add(c);
    }
    {
        Card c{QStringLiteral("words.mostLookedUp"), T("Words"), T("Most Looked Up"), T("The words looked up most often.")};
        c.kind = Kind::List;
        c.columns = {T("Word"), T("Meaning"), T("Looked Up")};
        QList<const WordRow*> top = mine;
        std::stable_sort(top.begin(), top.end(), [](const WordRow* a, const WordRow* b) { return a->lookups > b->lookups; });
        for (int i = 0; i < top.size() && i < 15 && top[i]->lookups > 0; ++i) {
            c.rows << QStringList{top[i]->lemma.isEmpty() ? top[i]->text : top[i]->lemma, top[i]->translation, number(top[i]->lookups)};
            if (i > 0 && i < 9) c.chips << c.rows.last().value(0) + QLatin1Char('|') + c.rows.last().value(2);
        }
        c.own = QStringLiteral("word");
        c.value = c.rows.isEmpty() ? QString() : c.rows.first().value(0);
        c.detail = c.rows.isEmpty() ? T("No lookups yet") : T("looked up most");
        if (!c.rows.isEmpty()) {
            const WordRow* w = top.first();
            c.lead = c.value;
            c.note = w->translation.simplified();
            const QString times = w->lookups == 1 ? T("Looked up once") : T("Looked up %1 times").arg(number(w->lookups));
            c.foot = w->book > 0 && books.contains(w->book) ? T("%1, in %2").arg(times, title(w->book)) : times;
        }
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
        c.detail = counted(wordsByBook.size(), "book", "books");
        c.unit = T("words");
        add(c);
    }
    {
        Card c{QStringLiteral("words.byLanguage"), T("Words"), T("Words by Language"), T("The Word List's words, by language.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, wordsByLanguage);
        c.value = number(wordsByLanguage.size());
        c.detail = counted(wordsByLanguage.size(), "language", "languages");
        c.unit = T("words");
        add(c);
    }
    {
        Card c{QStringLiteral("words.partOfSpeech"), T("Words"), T("Kinds of Word"), T("The Word List's words by part of speech (noun, verb...).")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, wordsByPos);
        c.value = number(wordsByPos.size());
        c.detail = counted(wordsByPos.size(), "kind", "kinds");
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
        // How many of the last 7, 30 and 90 days had some.
        c.own = QStringLiteral("practice");
        c.heading = T("Flashcards");
        c.lead = T("gone through");
        for (const int span : {7, 30, 90}) {
            int with = 0;
            for (int i = 0; i < span; ++i)
                if (practised.value(today.addDays(-i)) > 0) ++with;
            c.parts << Part{T("of the last %1 days").arg(span),
                            counted(with, "Practiced on %1 of the last %2 days", "Practiced on %1 of the last %2 days").arg(with).arg(span),
                            double(with), double(span), T("days"), QColor(), QImage()};
        }
        add(c);
    }
    {
        Card c{QStringLiteral("practice.cards"), T("Practice"), T("Flashcards Made"), T("The flashcards made so far: new, being learned, learned.")};
        c.kind = Kind::Breakdown;
        int total = 0;
        for (auto it = cardStates.cbegin(); it != cardStates.cend(); ++it) total += it.value();
        fillOrdered(c, {T("New"), T("Learning"), T("Learned"), T("Relearning")},
                    {double(cardStates.value(0)), double(cardStates.value(1)), double(cardStates.value(2)), double(cardStates.value(3))});
        c.value = number(total);
        c.detail = counted(total, "card", "cards");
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
        c.detail = counted(parts.size(), "direction", "directions");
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
    QHash<QString, int> newColors;            // key -> made in the range
    QList<const NoteRow*> marks;
    int highlights = 0, withNotes = 0, bookmarks = 0, rangeHighlights = 0;
    for (const NoteRow& n : notes) {
        if (!bookOk(n.book)) continue;
        if (n.kind == 1) {
            ++bookmarks;
            continue;
        }
        ++highlights;
        if (n.hasNote) ++withNotes;
        colors[n.color.isEmpty() ? T("Other") : T(capital(n.color).toUtf8().constData())] += 1;
        notesByBook[title(n.book)] += 1;
        marks << &n;
        if (inRange(n.created)) {
            ++rangeHighlights;
            highlightsByDay[n.created] += 1;
            ++newColors[n.color];
        }
    }
    {
        Card c{QStringLiteral("notes.highlights"), T("Highlights and Notes"), T("Highlights Made"), T("Highlights made each day.")};
        c.kind = Kind::Series;
        c.value = number(rangeHighlights);
        c.detail = highlights ? T("%1 in all").arg(number(highlights)) : T("A sentence highlighted in a book shows here.");
        c.labels = days;
        c.values = series(highlightsByDay);
        c.unit = T("highlights");
        c.own = QStringLiteral("quote");
        c.heading = highlights == 0 ? T("Highlights")
                    : range.days <= 0 ? counted(highlights, "%1 Highlight", "%1 Highlights").arg(number(highlights))
                    : rangeHighlights == 0 ? T("No New Highlights")
                                           : counted(rangeHighlights, "%1 New Highlight", "%1 New Highlights").arg(number(rangeHighlights));
        // The newest one that says something; else the newest words.
        std::stable_sort(marks.begin(), marks.end(), [](const NoteRow* a, const NoteRow* b) { return a->at > b->at; });
        for (const NoteRow* n : std::as_const(marks)) {
            const QString text = n->text.simplified();
            if (text.size() < 20 || text.size() > 140 || text.count(QLatin1Char(' ')) < 3) continue;
            c.lead = quoted(text, books.value(n->book).language);
            break;
        }
        if (c.lead.isEmpty())
            for (const NoteRow* n : std::as_const(marks)) {
                const QString text = n->text.simplified();
                if (text.isEmpty() || text.size() > 28 || text.contains(QLatin1Char('|')) || c.chips.contains(text, Qt::CaseInsensitive)) continue;
                c.chips << text;
                if (c.chips.size() >= 14) break;
            }
        QStringList keys = newColors.keys();
        std::sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) { return newColors[a] != newColors[b] ? newColors[a] > newColors[b] : a < b; });
        for (const QString& key : std::as_const(keys))
            c.parts << Part{key.isEmpty() ? T("Other") : T(qPrintable(key.left(1).toUpper() + key.mid(1))), QString(), double(newColors[key]), 0, c.unit,
                            Annotations::colorValue(key), QImage()};
        add(c);
    }
    {
        Card c{QStringLiteral("notes.counts"), T("Highlights and Notes"), T("Highlights, Notes and Bookmarks"), T("How many there are of each.")};
        c.kind = Kind::Breakdown;
        c.heading = T("Highlights and Notes");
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
        c.detail = counted(colors.size(), "color used", "colors used");
        c.unit = T("highlights");
        add(c);
    }
    {
        Card c{QStringLiteral("notes.byBook"), T("Highlights and Notes"), T("Highlights by Book"), T("The highlights in each book.")};
        c.kind = Kind::Breakdown;
        fillBreakdown(c, notesByBook);
        c.value = number(notesByBook.size());
        c.detail = counted(notesByBook.size(), "book", "books");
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
        c.detail = counted(c.rows.size(), "device", "devices");
        add(c);
    }

    // ---------------------------------------------------------------- the sentence over them all
    if (headline) {
        const QString time = QStringLiteral("<b>%1</b>").arg(durationInFull(rangeSeconds));
        const bool one = range.bookId > 0;
        QString s;
        if (rangeSeconds < 60) {
            s = !firstRead.isValid() ? (one ? T("Nothing read in this book yet.") : T("Nothing read yet."))
                : one                ? T("Nothing read in this book %1.").arg(rangeText)
                                     : T("Nothing read %1.").arg(rangeText);
        } else {
            const QString over = range.days == 365 ? T("In the last year:")
                                 : range.days > 0  ? T("In the last %1 days:").arg(range.days)
                                                   : T("Since %1:").arg(QLocale().toString(firstRead, QLocale::LongFormat));
            s = over + QLatin1Char(' ') + (one ? T("%1 with this book").arg(time) : T("%1 with a book").arg(time));
            // Beside the time before, when there was reading all through it.
            const bool known = range.days > 0 && firstRead.isValid() && firstRead <= first.addDays(-range.days) && beforeSeconds >= 60;
            if (known) {
                const double ratio = double(rangeSeconds) / beforeSeconds;
                const QString before = range.days == 365 ? T("the year before") : T("the %1 days before").arg(range.days);
                const int percent = qRound(std::abs(ratio - 1) * 100);
                s += QStringLiteral(", ");
                if (ratio >= 2) s += T("<b>%1 times</b> as much as %2").arg(QLocale().toString(ratio, 'f', ratio < 10 && std::abs(ratio - std::round(ratio)) >= 0.05 ? 1 : 0), before);
                else if (percent < 3) s += T("<b>about as much</b> as %1").arg(before);
                else if (ratio > 1) s += T("<b>%1% more</b> than %2").arg(percent).arg(before);
                else s += T("<b>%1% less</b> than %2").arg(percent).arg(before);
            }
            s += QLatin1Char('.');
        }
        *headline = s;
    }
    return out;
}

}  // namespace core::stats
