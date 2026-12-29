#include "Dashboard.h"

#include "Annotations.h"
#include "DashboardLook.h"
#include "Library.h"
#include "Statistics.h"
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
#include <numeric>

namespace core::stats {

namespace {

QString T(const char* s) { return QCoreApplication::translate("Dashboard", s); }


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

// An amount beside the one before it: "12% more than then".
QString beside(double now, double before)
{
    if (before <= 0) return now > 0 ? T("nothing then") : T("nothing then either");
    const int percent = qRound(std::abs(now / before - 1) * 100);
    if (percent < 3) return T("about as much as now");
    return (now > before ? T("%1% more since") : T("%1% less since")).arg(percent);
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

QString figureText(double v, const QString& unit)
{
    if (unit == T("min")) return duration(int(std::floor(qMax(0.0, v) + 1e-6)) * 60);   // a minute counts once it is over
    const QString n = std::abs(v - std::round(v)) < 0.05 ? QLocale().toString(qint64(std::llround(v))) : QLocale().toString(v, 'f', 1);
    if (unit.isEmpty()) return n;
    if (unit == QLatin1String("%")) return T("%1%").arg(n);
    if (std::llround(v) == 1) {   // "1 page"
        const QStringList many{T("pages"), T("words"), T("books"), T("cards"), T("highlights"), T("answers"), T("days"), T("lookups"), T("characters")},
            one{T("page"), T("word"), T("book"), T("card"), T("highlight"), T("answer"), T("day"), T("lookup"), T("character")};
        if (const int i = int(many.indexOf(unit)); i >= 0) return n + QLatin1Char(' ') + one[i];
    }
    return n + QLatin1Char(' ') + unit;
}

QString shortDay(const QDate& day) { return QLocale().toString(day, QStringLiteral("ddd d MMM")); }

QString daySpan(const QDate& from, const QDate& to, const QDate& today)
{
    const QString last = QLocale().toString(to, to.year() == today.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy"));
    if (from >= to) return last;
    const bool month = from.month() == to.month() && from.year() == to.year();
    return QLocale().toString(from, month ? QStringLiteral("d") : from.year() == to.year() ? QStringLiteral("d MMM") : QStringLiteral("d MMM yyyy")) + QStringLiteral(" – ") + last;
}

QStringList stylesFor(Kind kind)
{
    switch (kind) {
    case Kind::Number: return {QStringLiteral("number")};
    case Kind::Series: return {QStringLiteral("bars"), QStringLiteral("line"), QStringLiteral("area"), QStringLiteral("number")};
    case Kind::Breakdown: return {QStringLiteral("hbars"), QStringLiteral("donut"), QStringLiteral("bars")};
    case Kind::List: return {QStringLiteral("list")};
    case Kind::Calendar: return {QStringLiteral("calendar"), QStringLiteral("bars"), QStringLiteral("number")};
    }
    return {QStringLiteral("number")};
}

QStringList stylesOf(const Card& card)
{
    if (card.own.isEmpty()) return stylesFor(card.kind);
    QStringList styles{card.own};
    if (card.own == QLatin1String("month")) return styles << QStringLiteral("bars") << QStringLiteral("number");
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
    LocalDays localDay;   // words, notes and reviews have UTC times; they count for the reader's local day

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
    // More to draw when a card is opened: `of`'s colors and words with other figures (style: the chart they are for).
    auto chart = [](const Card& of, Kind kind, const QString& unit, const QString& value, const QString& detail, const char* style = "") {
        Card x;
        x.id = of.id, x.group = of.group, x.title = of.title, x.about = of.about;
        x.kind = kind, x.unit = unit, x.value = value, x.detail = detail;
        x.style = QString::fromLatin1(style);
        return x;
    };
    auto percent = [](double part, double whole) { return T("%1%").arg(whole > 0 ? qRound(100 * part / whole) : 0); };
    auto lastDays = [&](const QHash<QDate, double>& byDay, int n) {   // the last n days, today last
        double sum = 0;
        for (int i = 0; i < n; ++i) sum += byDay.value(today.addDays(-i));
        return sum;
    };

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
        c.detail = readingDays ? T("%1 a reading day · %2").arg(duration(rangeSeconds / readingDays), rangeText) : rangeText;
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
        // Opened: the last 14 days' time; yesterday, the month's best day, and what a usual day still has.
        Card d14 = chart(c, Kind::Series, T("min"), c.value, T("read today · the last 14 days"));
        for (int i = 13; i >= 0; --i) {
            d14.labels << today.addDays(-i).toString(Qt::ISODate);
            d14.values << secondsByDayAll.value(today.addDays(-i)) / 60;
        }
        const double usualMinutes = usual(seconds / 60.0), usualPagesADay = usual(pages);
        if (usualMinutes > 0) {
            d14.level = usualMinutes;
            d14.levelName = T("usual day");
        }
        c.charts << d14;
        const int before = usualPages.value(today.addDays(-1));
        c.facts << Fact{T("Yesterday"), duration(int(secondsByDayAll.value(today.addDays(-1)))), counted(before, "%1 page", "%1 pages").arg(number(before))};
        QDate best;
        for (QDate d(today.year(), today.month(), 1); d <= today; d = d.addDays(1))
            if (secondsByDayAll.value(d) >= 60 && (!best.isValid() || secondsByDayAll.value(d) > secondsByDayAll.value(best))) best = d;
        c.facts << Fact{T("Best Day This Month"), best.isValid() ? duration(int(secondsByDayAll.value(best))) : QString(), best.isValid() ? shortDay(best) : T("Nothing yet.")};
        const double more = usualMinutes - std::floor(todaySeconds / 60.0), morePages = usualPagesADay - todayPages;
        if (usualMinutes <= 0) c.facts << Fact{T("Usual Day"), QString(), T("Nothing yet.")};
        else if (more > 0) c.facts << Fact{T("Still to a Usual Day"), duration(int(more * 60)), morePages >= 1 ? counted(morePages, "%1 page", "%1 pages").arg(number(morePages)) : T("the pages are done")};
        else c.facts << Fact{T("Past a Usual Day"), duration(int(-more * 60)), T("more than %1").arg(duration(int(usualMinutes * 60)))};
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
        if (seconds >= 7 * 60) c.detail = T("%1 a day").arg(duration(int(seconds / 7)));
        c.unit = T("min");
        double before = 0;
        int best = -1, active = 0;
        for (int i = 0; i < 7; ++i) {
            before += secondsByDayAll.value(today.addDays(-7 - i));
            const double s = c.values[i];
            if (s >= 1) ++active;
            if (s >= 1 && (best < 0 || s > c.values[best])) best = i;
        }
        c.facts << Fact{T("Best Day"), best >= 0 ? duration(int(c.values[best] * 60)) : QString(), best >= 0 ? shortDay(today.addDays(best - 6)) : T("Nothing yet.")}
                << Fact{T("Active Days"), T("%1 of %2").arg(active).arg(7), T("days with reading")}
                << Fact{T("The 7 Days Before"), duration(int(before)), beside(seconds, before)};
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
        QList<QPair<QDate, int>> runs;   // first day, days
        for (int i = 0; i < all.size(); ++i) {
            run = i > 0 && all[i - 1].addDays(1) == all[i] ? run + 1 : 1;
            best = qMax(best, run);
            if (run == 1) runs << qMakePair(all[i], 1);
            else runs.last().second = run;
        }
        std::stable_sort(runs.begin(), runs.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first > b.first; });
        Card c{QStringLiteral("reading.streak"), T("Reading"), T("Days in a Row"),
               T("Days in a row with a minute of reading or some practice; today counts once there is some.")};
        c.value = number(streak);
        c.detail = counted(best, "Best: %1 day", "Best: %1 days").arg(number(best));
        c.own = QStringLiteral("flame");
        c.lead = counted(streak, "day in a row", "days in a row");
        c.labels = lastWeek;
        for (int i = 6; i >= 0; --i) c.values << (activeAll.contains(today.addDays(-i)) ? 1 : 0);
        // Opened: the last year's days, and the longest runs.
        int inYear = 0, inMonth = 0;
        for (int i = 0; i < 365; ++i) inYear += activeAll.contains(today.addDays(-i));
        for (int i = 0; i < today.day(); ++i) inMonth += activeAll.contains(today.addDays(-i));
        Card year = chart(c, Kind::Calendar, T("min"), number(inYear), counted(inYear, "day with reading or practice in the last year", "days with reading or practice in the last year"), "calendar");
        for (int i = 364; i >= 0; --i) {
            const QDate day = today.addDays(-i);
            const double minutes = std::floor(secondsByDayAll.value(day) / 60);
            const bool on = activeAll.contains(day);
            year.labels << day.toString(Qt::ISODate);
            year.values << (on ? qMax(1.0, minutes) : 0);
            year.tips << QStringLiteral("%1: %2").arg(QLocale().toString(day, QStringLiteral("ddd d MMM yyyy")), !on ? T("nothing") : minutes >= 1 ? duration(int(minutes * 60)) : T("practiced"));
        }
        Card longest = chart(c, Kind::Breakdown, T("days"), number(best), T("days in the longest run"), "hbars");
        for (int i = 0; i < runs.size() && i < 8; ++i) {
            longest.labels << daySpan(runs[i].first, runs[i].first.addDays(runs[i].second - 1), today);
            longest.values << runs[i].second;
        }
        c.charts << year << longest;
        c.facts << Fact{T("Longest Run"), counted(best, "%1 day", "%1 days").arg(number(best)), best ? longest.labels.value(0) : T("Nothing yet.")}
                << Fact{T("This Month"), T("%1 of %2").arg(inMonth).arg(today.day()), T("days with reading or practice")}
                << Fact{T("Last 12 Months"), counted(inYear, "%1 day", "%1 days").arg(number(inYear)), T("%1 of the year").arg(percent(inYear, 365))};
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
        const int most = int(std::max_element(c.values.cbegin(), c.values.cend()) - c.values.cbegin());
        const bool any = c.values.value(most) >= 1;
        c.facts << Fact{T("Best Day"), any ? duration(int(c.values[most] * 60)) : QString(), any ? shortDay(start.addDays(most)) : T("Nothing yet.")}
                << Fact{T("Active Days"), T("%1 of %2").arg(read).arg(today.day()), T("days with reading")}
                << Fact{T("Most Read Book"), ids.isEmpty() ? QString() : duration(monthSeconds.value(ids.first())), ids.isEmpty() ? T("Nothing yet.") : title(ids.first())};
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
        Card each = chart(c, Kind::Series, T("min"), c.value, c.detail);
        each.labels = days;
        each.values = series(minutesByDay);
        each.level = readingDays ? rangeSeconds / 60.0 / readingDays : 0;
        each.levelName = T("average");
        c.charts << each;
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
        const int least = int(std::min_element(weekdays.begin(), weekdays.end()) - weekdays.begin());
        const QString none = rangeSeconds > 0 ? QString() : T("Nothing yet.");
        c.facts << Fact{T("Best Day"), rangeSeconds > 0 ? capital(QLocale().dayName(most + 1)) : QString(), none.isEmpty() ? figureText(weekdays[most], c.unit) : none}
                << Fact{T("Weekend"), percent(weekdays[5] + weekdays[6], rangeSeconds / 60.0), T("of the time read")}
                << Fact{T("Quietest Day"), rangeSeconds > 0 ? capital(QLocale().dayName(least + 1)) : QString(), none.isEmpty() ? figureText(weekdays[least], c.unit) : none};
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
        // Opened: every hour as a bar; the parts of the day in a donut.
        auto hoursOf = [&](int a, int b) { return std::accumulate(values.cbegin() + a, values.cbegin() + b, 0.0); };
        const double all = hoursOf(0, 24);
        Card parts = chart(c, Kind::Breakdown, c.unit, duration(int(all * 60)), T("read by part of the day · this device"), "donut");
        fillOrdered(parts, {T("Night (0 to 6)"), T("Morning (6 to 12)"), T("Afternoon (12 to 18)"), T("Evening (18 to 24)")}, {hoursOf(0, 6), hoursOf(6, 12), hoursOf(12, 18), hoursOf(18, 24)});
        c.charts << parts;
        c.opens = QStringLiteral("bars");
        c.facts << Fact{T("Busiest Hour"), c.value, most >= 0 ? duration(int(values[most] * 60)) : T("Nothing yet.")}
                << Fact{T("Evening and Night"), percent(hoursOf(18, 24) + hoursOf(0, 6), all), T("of the time read")}
                << Fact{T("Before Noon"), duration(int(hoursOf(6, 12) * 60)), T("6:00 to 12:00")};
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
            if (it.value() >= 5 && charsByDay.value(it.key()) > 0) speed[it.key()] = std::round(charsByDay.value(it.key()) / it.value() / 6);
        const double average = rangeSeconds >= 300 && rangeChars > 0 ? rangeChars / (rangeSeconds / 60.0) : 0;
        c.value = average > 0 ? number(average / 6) : QString();
        c.lead = average > 0 ? T("words a minute") : T("No reading yet");
        c.detail = average > 0 ? T("words a minute · %1 characters").arg(number(average)) : T("No reading yet");
        c.labels = days;
        c.values = series(speed);
        c.unit = T("words a minute");
        c.rate = true;
        add(c);
    }
    {
        Card c{QStringLiteral("reading.characters"), T("Reading"), T("Text Read"), T("Characters read (pages turned forward), and about how many words.")};
        c.value = number(double(rangeChars));
        c.detail = T("characters · about %1 words · %2").arg(number(rangeChars / 6.0), rangeText);
        c.half = true;
        Card each = chart(c, Kind::Series, T("characters"), c.value, c.detail);
        each.labels = days;
        each.values = series(charsByDay);
        c.charts << each;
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
        QHash<QString, double> timeIn;
        for (auto it = books.cbegin(); it != books.cend(); ++it)
            if (!it->finished && it->progress > 0 && it->progress < 0.995 && it->last.isValid() && bookOk(it.key())) ids << it.key();
        std::sort(ids.begin(), ids.end(), [&](int a, int b) { return books[a].last != books[b].last ? books[a].last > books[b].last : a < b; });
        for (int id : std::as_const(ids)) {
            const BookRow& b = books[id];
            c.rows << QStringList{title(id), b.author, QStringLiteral("%1%").arg(int(b.progress * 100 + 0.5))};
            timeIn[title(id)] += bookSeconds.value(id) / 60.0;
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
            c.facts << Fact{T("Read So Far"), T("%1%").arg(qRound(read * 100)), title(ids.first())}
                    << Fact{T("Time So Far"), duration(int(seconds)), T("in this book")}
                    << (c.note.isEmpty() ? Fact{T("Books Started"), number(ids.size()), T("and not finished")} : Fact{T("Still to Read"), duration(int(left)), T("at the pace so far")});
        }
        // Opened: how far each is read, and the time spent in it.
        Card far = chart(c, Kind::Breakdown, QStringLiteral("%"), number(ids.size()), counted(ids.size(), "book started · how far it is read", "books started · how far each is read"), "hbars");
        for (int i = 0; i < ids.size() && i < 12; ++i) {
            far.labels << title(ids[i]);
            far.values << std::round(books[ids[i]].progress * 100);
        }
        double spent = 0;
        for (double v : std::as_const(timeIn)) spent += v;
        Card time = chart(c, Kind::Breakdown, T("min"), duration(int(spent * 60)), T("read in these books so far"), "donut");
        fillBreakdown(time, timeIn, 7);
        c.charts << far << time;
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
        const int untouched = int(books.size()) - finished - reading;
        Card all = chart(c, Kind::Breakdown, T("books"), number(books.size()), counted(books.size(), "book in the library", "books in the library"));
        fillOrdered(all, {T("Finished"), T("Being Read"), T("Not Started")}, {double(finished), double(reading), double(untouched)});
        c.charts << all;
        c.facts << Fact{T("Finished"), number(finished), T("%1 of the library").arg(percent(finished, books.size()))}
                << Fact{T("Being Read"), number(reading), T("started, not finished")} << Fact{T("Not Started"), number(untouched), counted(untouched, "book still to open", "books still to open")};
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
        Card far = chart(c, Kind::Breakdown, QStringLiteral("%"), c.value, counted(ids.size(), "book started · how far it is read", "books started · how far each is read"), "hbars");
        QHash<QString, double> timeIn;
        double spent = 0;
        for (int i = 0; i < ids.size(); ++i) {
            timeIn[title(ids[i])] += bookSeconds.value(ids[i]) / 60.0;
            spent += bookSeconds.value(ids[i]);
            if (i >= 20) continue;
            far.labels << title(ids[i]);
            far.values << std::round(books[ids[i]].progress * 100);
        }
        Card time = chart(c, Kind::Breakdown, T("min"), duration(int(spent)), T("read in these books so far"), "donut");
        fillBreakdown(time, timeIn, 7);
        c.charts << far << time;
        c.facts << Fact{T("Nearest the End"), far.values.isEmpty() ? QString() : figureText(far.values.first(), far.unit), far.values.isEmpty() ? T("Nothing yet.") : far.labels.first()}
                << Fact{T("Time in Them"), duration(int(spent)), T("on every device")} << Fact{T("Books Started"), c.value, T("and not finished")};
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
    QHash<QDate, double> newWordsByDay, allWordsByDay;
    QHash<QString, double> wordsByBook, wordsByLanguage, wordsByPos, lookupsByBook, starredByBook;
    int wordTotal = 0, newWords = 0, lookups = 0, starred = 0, noMeaning = 0, again = 0;
    const WordRow* topWord = nullptr;
    QList<const WordRow*> mine;
    for (const WordRow& w : words) {
        if (!bookOk(w.book)) continue;
        mine << &w;
        ++wordTotal;
        lookups += w.lookups;
        if (w.starred) ++starred;
        if (w.translation.trimmed().isEmpty()) ++noMeaning;
        if (w.lookups > 1) ++again;
        if (w.lookups > 0 && (!topWord || w.lookups > topWord->lookups)) topWord = &w;
        const QString met = w.book > 0 ? title(w.book) : T("No Book");
        if (w.lookups > 0) lookupsByBook[met] += w.lookups;
        if (w.starred) starredByBook[met] += 1;
        if (w.added.isValid()) allWordsByDay[w.added] += 1;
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
        // Opened: how the list grew, the new ones each day, its languages.
        Card grown = chart(c, Kind::Series, T("words"), c.value, c.detail, "area");
        double sum = wordTotal - newWords;
        grown.labels = days;
        for (QDate d = from; d <= today; d = d.addDays(1)) {
            sum += newWordsByDay.value(d);
            grown.values << sum;
        }
        grown.rate = true;   // (its days aren't added up)
        Card fresh = chart(c, Kind::Series, T("words"), number(newWords), T("new · %1").arg(rangeText), "bars");
        fresh.labels = days;
        fresh.values = series(newWordsByDay);
        Card languages = chart(c, Kind::Breakdown, T("words"), c.value, T("in the Word List, by language"), "donut");
        fillBreakdown(languages, wordsByLanguage, 7);
        c.charts << grown << fresh << languages;
        c.facts << Fact{T("New Words"), number(newWords), rangeText} << Fact{T("Last 7 Days"), number(lastDays(allWordsByDay, 7)), T("words added")}
                << Fact{T("Books"), number(wordsByBook.size()), T("the words were met in")};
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
    const QList<Fact> lookupFacts{Fact{T("Most Looked Up"), !topWord ? QString() : topWord->lookups == 1 ? T("once") : T("%1 times").arg(number(topWord->lookups)),
                                       topWord ? (topWord->lemma.isEmpty() ? topWord->text : topWord->lemma) : T("No lookups yet")},
                                  Fact{T("More Than Once"), number(again), counted(again, "word looked up again", "words looked up again")},
                                  Fact{T("Lookups in All"), number(lookups), T("%1 a word").arg(QLocale().toString(wordTotal ? double(lookups) / wordTotal : 0.0, 'f', 1))}};
    {
        Card c{QStringLiteral("words.lookups"), T("Words"), T("Lookups"), T("How many times the Word List's words were looked up.")};
        c.value = number(lookups);
        c.detail = T("%1 a word").arg(QLocale().toString(wordTotal ? double(lookups) / wordTotal : 0.0, 'f', 1));
        c.half = true;
        Card books = chart(c, Kind::Breakdown, T("lookups"), c.value, T("by the book the word was met in"));
        fillBreakdown(books, lookupsByBook);
        c.charts << books;
        c.facts = lookupFacts;
        add(c);
    }
    {
        Card c{QStringLiteral("words.starred"), T("Words"), T("Starred Words"), T("Words starred in the Word List or on a flashcard, and words still without a meaning.")};
        c.value = number(starred);
        c.detail = T("%1 without a meaning").arg(number(noMeaning));
        c.half = true;
        Card share = chart(c, Kind::Breakdown, T("words"), c.value, T("starred, of all the words in the Word List"), "donut");
        fillOrdered(share, {T("Starred"), T("Not Starred")}, {double(starred), double(wordTotal - starred)});
        share.parts << Part{T("Starred"), QString(), 0, 0, QString(), QColor(0xE8, 0xB5, 0x3A), QImage()} << Part{T("Not Starred"), QString(), 0, 0, QString(), QColor(0x6D, 0x71, 0x7B), QImage()};
        Card books = chart(c, Kind::Breakdown, T("words"), c.value, T("starred, by the book the word was met in"), "hbars");
        fillBreakdown(books, starredByBook);
        c.charts << share << books;
        c.facts << Fact{T("Starred"), percent(starred, wordTotal), T("of the Word List")} << Fact{T("Without a Meaning"), number(noMeaning), counted(noMeaning, "word", "words")}
                << Fact{T("Word List"), number(wordTotal), counted(wordTotal, "word in all", "words in all")};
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
            if (i > 0 && i < 9) c.chips << c.rows.last().value(0) + QLatin1Char('|') + c.rows.last().value(2) + QLatin1Char('|') + c.rows.last().value(1).simplified();
        }
        // Opened: the lookups of each, as bars or shares.
        Card each = chart(c, Kind::Breakdown, T("lookups"), number(lookups), counted(lookups, "lookup in all", "lookups in all"));
        for (int i = 0; i < top.size() && i < 15 && top[i]->lookups > 0; ++i) {
            const QString word = c.rows[i].value(0), meaning = c.rows[i].value(1).simplified();
            each.labels << word;
            each.values << top[i]->lookups;
            each.tips << QStringLiteral("%1: %2").arg(meaning.isEmpty() ? word : word + QStringLiteral(" (") + meaning + QLatin1Char(')'), figureText(top[i]->lookups, each.unit));
        }
        c.charts << each;
        c.facts = lookupFacts;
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
        // Opened: the newest one with its meaning and the ones before it; the new words each day; the books they are from.
        Card words = chart(c, Kind::List, QString(), c.value, c.rows.isEmpty() ? T("Nothing yet.") : c.detail, "word");
        words.own = QStringLiteral("word");
        for (int i = 0; i < recent.size() && i < 40; ++i) {
            const WordRow* w = recent[i];
            const QString word = w->lemma.isEmpty() ? w->text : w->lemma, meaning = w->translation.simplified();
            if (i == 0) {
                words.lead = word;
                words.note = meaning;
                const QString when = w->added.isValid() ? T("Added %1").arg(shortDay(w->added)) : QString();
                words.foot = w->book > 0 && !when.isEmpty() ? T("%1, in %2").arg(when, title(w->book)) : when;
            } else if (word.size() <= 28 && !word.contains(QLatin1Char('|'))) {
                words.chips << word + QStringLiteral("||") + meaning;
            }
        }
        Card fresh = chart(c, Kind::Series, T("words"), number(newWords), T("new · %1").arg(rangeText));
        fresh.labels = days;
        fresh.values = series(newWordsByDay);
        QHash<QString, double> from7;
        for (const WordRow* w : std::as_const(mine))
            if (inRange(w->added)) from7[w->book > 0 ? title(w->book) : T("No Book")] += 1;
        Card where = chart(c, Kind::Breakdown, T("words"), number(newWords), T("new, by book · %1").arg(rangeText), "donut");
        fillBreakdown(where, from7, 7);
        c.charts << words << fresh << where;
        c.facts << Fact{T("Today"), number(allWordsByDay.value(today)), T("words added")} << Fact{T("Last 7 Days"), number(lastDays(allWordsByDay, 7)), T("words added")}
                << Fact{T("Word List"), number(wordTotal), counted(wordTotal, "word in all", "words in all")};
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
    QHash<QString, QColor> toneOf;            // a color's name -> the color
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
        const QString tone = n.color.isEmpty() ? T("Other") : T(capital(n.color).toUtf8().constData());
        colors[tone] += 1;
        if (!n.color.isEmpty()) toneOf.insert(tone, Annotations::colorValue(n.color));
        notesByBook[title(n.book)] += 1;
        marks << &n;
        if (inRange(n.created)) {
            ++rangeHighlights;
            highlightsByDay[n.created] += 1;
            ++newColors[n.color];
        }
    }
    // A breakdown by highlight color, each part drawn in it.
    auto tonesOf = [&](const Card& of) {
        QList<Part> parts;
        for (const QString& name : of.labels) parts << Part{name, QString(), 0, 0, QString(), toneOf.value(name, QColor(0x8A, 0x8F, 0x9A)), QImage()};
        return parts;
    };
    {
        Card c{QStringLiteral("notes.highlights"), T("Highlights and Notes"), T("Highlights Made"), T("Highlights made each day.")};
        c.kind = Kind::Series;
        c.value = number(rangeHighlights);
        c.detail = !highlights ? T("A sentence highlighted in a book shows here.") : range.days > 0 ? rangeText + QStringLiteral(" · ") + T("%1 in all").arg(number(highlights)) : rangeText;
        Card tones = chart(c, Kind::Breakdown, T("highlights"), number(highlights), T("in all, by color"), "donut");
        fillBreakdown(tones, colors, 7);
        tones.parts = tonesOf(tones);
        c.charts << tones;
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
        c.parts = tonesOf(c);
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
        QHash<QString, double> timeOn{{thisDevice, seconds.value(QString()) / 60.0}};
        int others = 0;
        QDateTime sent;
        QString sender;
        for (const DeviceRow& d : devices) {
            const QDateTime written = QDateTime::fromString(d.written, Qt::ISODateWithMs);
            const QString name = d.name.isEmpty() ? d.id.left(8) : d.name;
            timeOn[name] += seconds.value(d.id) / 60.0;
            others += seconds.value(d.id);
            if (written.isValid() && (!sent.isValid() || written > sent)) {
                sent = written;
                sender = name;
            }
            c.rows << QStringList{d.name.isEmpty() ? d.id.left(8) : d.name,
                                  written.isValid() ? QLocale().toString(written.toLocalTime(), QLocale::ShortFormat) : QString(),
                                  duration(seconds.value(d.id))};
        }
        c.value = number(c.rows.size());
        c.detail = counted(c.rows.size(), "device", "devices");
        const int here = seconds.value(QString());
        Card time = chart(c, Kind::Breakdown, T("min"), duration(here + others), T("read in all, by device"));
        fillBreakdown(time, timeOn, 7);
        c.charts << time;
        c.facts << Fact{T("This Device"), duration(here), thisDevice} << Fact{T("Other Devices"), duration(others), devices.isEmpty() ? T("none yet") : counted(devices.size(), "%1 device", "%1 devices").arg(number(devices.size()))}
                << Fact{T("Last Sent"), sent.isValid() ? shortDay(sent.toLocalTime().date()) : QString(), sent.isValid() ? sender : T("Sync hasn't seen another device yet.")};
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
