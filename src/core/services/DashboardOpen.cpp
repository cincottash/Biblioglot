#include "DashboardOpen.h"

#include "DashboardChart.h"

#include <QCoreApplication>
#include <QHash>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace core::stats {

namespace {

QString T(const char* s) { return QCoreApplication::translate("Dashboard", s); }

QDate dayOf(const QString& iso) { return QDate::fromString(iso, Qt::ISODate); }
bool hasDays(const Card& c) { return dayOf(c.labels.value(0)).isValid(); }
QDate lastDay(const Card& c) { return dayOf(c.labels.value(c.labels.size() - 1)); }

QString joined(const QString& a, const QString& b) { return a.isEmpty() ? b : b.isEmpty() ? a : a + QStringLiteral(" · ") + b; }

constexpr int kDays = 92, kWeeks = 740;   // up to so many days, a bar a day; then a bar a week; then a bar a month
constexpr int kCalendar = 84;             // a calendar of fewer days says little

enum class Span { Day, Week, Month };

Span spanOf(int days) { return days <= kDays ? Span::Day : days <= kWeeks ? Span::Week : Span::Month; }

// The days put together (added up; a rate's: the average of the days that have one).
Card grouped(Card c, Span span)
{
    const int n = int(c.values.size());
    if (span == Span::Day || !hasDays(c) || n < 2) return c;
    const QDate today = lastDay(c);
    QList<int> starts{0};
    for (int i = 1; i < n; ++i)
        if (span == Span::Month ? dayOf(c.labels[i]).day() == 1 : (n - i) % 7 == 0 && i >= 4) starts << i;   // (weeks end today; a few days before them go with the first)
    const bool sum = !c.rate;
    const bool grown = c.rate && c.style == QLatin1String("area");   // a sum so far: where each week ends
    QStringList labels, tips;
    QList<double> values;
    for (int k = 0; k < starts.size(); ++k) {
        const int a = starts[k], b = k + 1 < starts.size() ? starts[k + 1] : n;
        double total = 0;
        int with = 0;
        for (int i = a; i < b; ++i) {
            total += c.values[i];
            if (c.values[i] > 0) ++with;
        }
        const double v = grown ? c.values[b - 1] : sum ? total : with ? std::round(total / with) : 0;
        const QDate first = dayOf(c.labels[a]), last = dayOf(c.labels[b - 1]);
        if (span == Span::Month && a == 0 && b < 5) continue;   // the last days of a month before the year: no bar of their own
        labels << (span == Span::Month ? QLocale().toString(first, QStringLiteral("MMM yyyy")) : c.labels[a]);
        values << v;
        tips << QStringLiteral("%1: %2").arg(span == Span::Month && a > 0 && b < n ? labels.last() : daySpan(first, last, today), figureText(c.unit == T("min") ? v : std::round(v * 10) / 10, c.unit));
    }
    c.labels = labels;
    c.values = values;
    c.tips = tips;
    c.level = 0;
    if (!grown) c.detail = joined(span == Span::Month ? T("by month") : T("by week"), c.detail);
    return c;
}

Card plain(Card c)
{
    c.own.clear();
    c.parts.clear();
    c.owners.clear();
    c.chips.clear();
    return c;
}

// An amount a day, added up for each day of the week.
Card byWeekday(Card c)
{
    QList<double> sums(7, 0.0);
    for (int i = 0; i < c.values.size(); ++i)
        if (const QDate d = dayOf(c.labels.value(i)); d.isValid()) sums[d.dayOfWeek() - 1] += c.values[i];
    c.kind = Kind::Breakdown;
    c.labels.clear();
    for (int d = 1; d <= 7; ++d) {
        const QString name = QLocale().dayName(d);
        c.labels << name.left(1).toUpper() + name.mid(1);
    }
    c.values = sums;
    c.tips.clear();
    c.level = 0;
    c.detail = joined(T("by day of the week"), c.detail);
    return c;
}

// The parts of a card's own picture (a month's books) as shares.
Card ofParts(const Card& c)
{
    Card x = plain(c);
    x.kind = Kind::Breakdown;
    x.labels.clear();
    x.values.clear();
    x.tips.clear();
    x.parts = c.parts;
    for (Part& t : x.parts) {
        x.labels << t.label;
        x.values << t.value;
    }
    return x;
}

// What a chart draws when the card has nothing special for it.
Card drawnAs(const Card& c, const QString& key)
{
    if (key == c.own) return c;
    const bool line = key == QLatin1String("bars") || key == QLatin1String("line") || key == QLatin1String("area");
    if (c.kind == Kind::Series) {
        if (key == QLatin1String("donut")) return byWeekday(plain(c));
        if (key == QLatin1String("calendar")) {
            Card x = plain(c);
            x.kind = Kind::Calendar;
            x.level = 0;
            return x;
        }
        return hasDays(c) ? grouped(plain(c), spanOf(int(c.values.size()))) : plain(c);
    }
    if (c.kind == Kind::Calendar && key != QLatin1String("calendar")) {
        if (key == QLatin1String("donut") && !c.parts.isEmpty()) return ofParts(c);
        Card x = plain(c);
        x.kind = Kind::Series;
        if (!c.owners.isEmpty()) {   // a month: up to today
            x.labels = c.labels.mid(0, c.owners.size());
            x.values = c.values.mid(0, c.owners.size());
        }
        if (c.owners.isEmpty()) {   // a year: the time in its days, not how many there were
            x.value = figureText(std::accumulate(x.values.cbegin(), x.values.cend(), 0.0), x.unit);
            x.detail = T("in the last year");
        }
        if (key == QLatin1String("donut")) return byWeekday(x);
        const int n = int(x.values.size());
        return grouped(x, n <= kDays ? Span::Day : key == QLatin1String("bars") ? Span::Month : Span::Week);
    }
    if (c.kind == Kind::Breakdown) {
        Card x = c;
        x.own.clear();
        x.owners.clear();
        if (line && key != QLatin1String("bars")) x.kind = Kind::Series;   // the hours as a line
        return x;
    }
    return c;
}

// The buttons of the cards that have others than their kind's.
QStringList keysOf(const Card& c, bool roomy)
{
    static const QHash<QString, const char*> own{
        {QStringLiteral("reading.today"), "rings bars line"},
        {QStringLiteral("reading.week"), "week line area"},
        {QStringLiteral("reading.streak"), "flame calendar hbars"},
        {QStringLiteral("reading.month"), "month bars line donut"},
        {QStringLiteral("reading.average"), "bars line donut"},
        {QStringLiteral("reading.hours"), "clock bars donut line"},
        {QStringLiteral("reading.weekdays"), "bars donut hbars"},
        {QStringLiteral("reading.characters"), "bars line area donut calendar"},
        {QStringLiteral("books.nowReading"), "covers hbars donut"},
        {QStringLiteral("books.inProgress"), "hbars donut"},
        {QStringLiteral("books.finished"), "donut hbars"},
        {QStringLiteral("words.total"), "area bars donut"},
        {QStringLiteral("words.lookups"), "hbars donut"},
        {QStringLiteral("words.starred"), "donut hbars"},
        {QStringLiteral("words.mostLookedUp"), "word hbars donut"},
        {QStringLiteral("words.recent"), "word bars line donut"},
        {QStringLiteral("devices.list"), "hbars donut"}};
    if (const auto it = own.constFind(c.id); it != own.cend()) return QString::fromLatin1(*it).split(QLatin1Char(' '));
    QStringList keys;
    if (!c.own.isEmpty()) keys << c.own;
    switch (c.kind) {
    case Kind::Series:
        if (c.rate) keys << QStringLiteral("bars") << QStringLiteral("calendar");
        else keys << QStringLiteral("bars") << QStringLiteral("line") << QStringLiteral("area") << QStringLiteral("donut") << QStringLiteral("calendar");
        break;
    case Kind::Breakdown:
        keys << QStringLiteral("hbars") << QStringLiteral("donut");
        if (roomy && c.values.size() <= 9) keys << QStringLiteral("bars");
        break;
    case Kind::Calendar: keys << QStringLiteral("calendar") << QStringLiteral("bars") << QStringLiteral("line") << QStringLiteral("donut"); break;
    case Kind::List: keys << QStringLiteral("list"); break;
    case Kind::Number: keys << QStringLiteral("number"); break;
    }
    return keys;
}

// What fills a chart: the card's extra figures for it, its extra figures for any, else the card's own.
const Card& sourceOf(const Card& c, const QString& key)
{
    if (key == c.own) return c;
    for (const Card& x : c.charts)
        if (x.style == key) return x;
    for (const Card& x : c.charts)
        if (x.style.isEmpty()) return x;
    return c;
}

// The figures of a chart of days.
QList<Fact> ofDays(const Card& c)
{
    QList<Fact> facts;
    const int n = int(c.values.size());
    int best = -1, least = -1, latest = -1, with = 0;
    double sum = 0;
    for (int i = 0; i < n; ++i) {
        const double v = c.values[i];
        if (v <= 0 || (c.unit == T("min") && v < 1)) continue;
        ++with;
        sum += v;
        latest = i;
        if (best < 0 || v >= c.values[best]) best = i;   // (the latest of several)
        if (least < 0 || v <= c.values[least]) least = i;
    }
    auto text = [&](double v) { return figureText(v >= 10 && c.unit != T("min") ? std::round(v) : v, c.unit); };
    auto at = [&](const QString& title, int i) {
        return i < 0 ? Fact{title, QString(), T("Nothing yet.")} : Fact{title, c.rate ? QLocale().toString(qRound(c.values[i])) : text(c.values[i]), joined(c.rate ? c.unit : QString(), shortDay(dayOf(c.labels[i])))};
    };
    if (c.rate) return {at(T("Fastest Day"), best), at(T("Slowest Day"), least), at(T("Last Day"), latest)};
    facts << at(T("Best Day"), best);
    const Fact active{T("Active Days"), T("%1 of %2").arg(QLocale().toString(with), QLocale().toString(n)), T("days with some")};
    if (n <= 7) return facts << active << Fact{T("Usual Day"), with ? text(sum / with) : QString(), with ? T("on the active days") : T("Nothing yet.")};
    if (c.id == QLatin1String("reading.average")) facts << active;
    else facts << Fact{T("Usual Day"), with ? text(sum / with) : QString(), !with ? T("Nothing yet.") : with == 1 ? T("on 1 active day") : T("on %1 active days").arg(QLocale().toString(with))};
    double week = 0, before = 0;
    for (int i = qMax(0, n - 7); i < n; ++i) week += c.values[i];
    for (int i = qMax(0, n - 14); i < n - 7; ++i) before += c.values[i];
    QString words = T("up to today");
    if (n >= 14 && before > 0) {
        const int percent = qRound(std::abs(week / before - 1) * 100);
        words = percent < 3 ? T("about as much as the 7 days before") : (week > before ? T("%1% more than the 7 days before") : T("%1% less than the 7 days before")).arg(percent);
    }
    return facts << Fact{T("Last 7 Days"), text(week), words};
}

// The figures of a year's calendar.
QList<Fact> ofYear(const Card& c)
{
    const QDate today = lastDay(c);
    int best = -1, run = 0, longest = 0, end = -1;
    QHash<QDate, double> months;
    for (int i = 0; i < c.values.size(); ++i) {
        const QDate d = dayOf(c.labels.value(i));
        const double v = c.values[i];
        if (v >= 1 && (best < 0 || v > c.values[best])) best = i;
        run = v >= 1 ? run + 1 : 0;
        if (run > longest) {
            longest = run;
            end = i;
        }
        months[QDate(d.year(), d.month(), 1)] += v;
    }
    const QString none = T("Nothing yet.");
    if (best < 0) return {Fact{T("Best Day"), QString(), none}, Fact{T("Best Month"), QString(), none}, Fact{T("Longest Run"), QString(), none}};
    QDate most;
    for (auto it = months.cbegin(); it != months.cend(); ++it)
        if (!most.isValid() || it.value() > months[most] || (it.value() == months[most] && it.key() > most)) most = it.key();
    const QDate last = dayOf(c.labels[end]);
    return {Fact{T("Best Day"), figureText(c.values[best], c.unit), shortDay(dayOf(c.labels[best]))},
            Fact{T("Best Month"), figureText(months[most], c.unit), QLocale().toString(most, QStringLiteral("MMMM yyyy"))},
            Fact{T("Longest Run"), figureText(longest, T("days")), daySpan(last.addDays(1 - longest), last, today)}};
}

// The figures of parts.
QList<Fact> ofShares(const Card& c)
{
    const double total = std::accumulate(c.values.cbegin(), c.values.cend(), 0.0);
    QList<int> order;
    for (int i = 0; i < c.values.size(); ++i)
        if (c.values[i] > 0) order << i;
    const QString none = T("Nothing yet.");
    if (order.isEmpty() || total <= 0) return {Fact{T("Largest Part"), QString(), none}, Fact{T("Smallest Part"), QString(), none}, Fact{T("In All"), QString(), none}};
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return c.values[a] > c.values[b]; });
    auto share = [&](double v) { return T("%1%").arg(qRound(100 * v / total)); };
    auto named = [&](int i) { return joined(c.labels.value(i), figureText(c.values[i], c.unit)); };
    QList<Fact> facts{Fact{T("Largest Part"), share(c.values[order.first()]), named(order.first())}};
    if (order.size() > 3) facts << Fact{T("Top Three"), share(c.values[order[0]] + c.values[order[1]] + c.values[order[2]]), T("of it all")};
    else if (order.size() > 1) facts << Fact{T("Smallest Part"), share(c.values[order.last()]), named(order.last())};
    else facts << Fact{T("Smallest Part"), QString(), T("there is only one")};
    const int n = int(order.size());
    return facts << Fact{T("In All"), figureText(total, c.unit), n == 1 ? T("in 1 part") : T("in %1 parts").arg(n)};
}

}  // namespace

QList<OpenChart> chartsOf(const Card& card, bool roomy)
{
    QList<OpenChart> out;
    const QStringList keys = keysOf(card, roomy);
    for (const QString& key : keys) {
        const Card& from = sourceOf(card, key);
        if (key == QLatin1String("calendar") && from.kind == Kind::Series && from.values.size() < kCalendar) continue;
        Card c = drawnAs(from, key);
        c.style = key;
        c.charts.clear();
        c.facts.clear();
        QString name = styleName(key);
        if (key == QLatin1String("hbars") && !keys.contains(QStringLiteral("bars"))) name = styleName(QStringLiteral("bars"));
        out << OpenChart{key, name, styleIcon(key), c};
    }
    return out;
}

QString chosenChart(const Card& card, const QList<OpenChart>& charts, const QStringList& chosen, const QString& shown)
{
    for (const QString& key : {pairValue(chosen, card.id), card.opens, shown})
        for (const OpenChart& c : charts)
            if (!key.isEmpty() && c.key == key) return key;
    return charts.isEmpty() ? QString() : charts.first().key;
}

QList<Card> factsOf(const Card& card, bool rows)
{
    QList<Fact> facts = card.facts;
    if (facts.isEmpty()) {
        // By what its first chart is made of (its own picture may be of something else).
        const Card* from = &card;
        if (card.kind == Kind::Number || card.kind == Kind::List)
            for (const Card& x : card.charts)
                if (x.kind == Kind::Series || x.kind == Kind::Breakdown) {
                    from = &x;
                    break;
                }
        if (from->kind == Kind::Series && hasDays(*from)) facts = ofDays(*from);
        else if (from->kind == Kind::Calendar && hasDays(*from)) facts = ofYear(*from);
        else if (from->kind == Kind::Breakdown) facts = ofShares(*from);
    }
    QList<Card> out;
    for (const Fact& f : std::as_const(facts)) {
        Card c;
        c.id = QStringLiteral("fact.%1").arg(out.size());
        c.title = f.title;
        c.value = f.value;
        c.detail = f.detail;
        c.own = rows ? QStringLiteral("factRow") : QStringLiteral("fact");
        out << c;
    }
    return out;
}

QString styleIcon(const QString& style)
{
    static const QHash<QString, QString> icons{{QStringLiteral("week"), QStringLiteral("bars")},      {QStringLiteral("trend"), QStringLiteral("line")},
                                               {QStringLiteral("practice"), QStringLiteral("rings")}, {QStringLiteral("month"), QStringLiteral("calendar")},
                                               {QStringLiteral("covers"), QStringLiteral("book")},    {QStringLiteral("number"), QStringLiteral("page")}};
    return icons.value(style, style);
}

}  // namespace core::stats
