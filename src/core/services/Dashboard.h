// The statistics dashboard's cards (the owner's request, 2026-12-07: "stats on just about every single thing", in cards
// to choose, arrange and open): every figure the library database holds, as cards both apps draw (the desktop's
// StatisticsView, the phone's StatsPage). A card is a number, a series over the days, a breakdown into parts, a list,
// or a calendar of days; each says how it can be shown.
#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

namespace core {

class Library;

namespace stats {

enum class Kind { Number, Series, Breakdown, List, Calendar };

struct Card {
    QString id;               // stable ("reading.time"): the layout and the choices are kept by it
    QString group;            // Reading, Books, Words, Practice, Highlights and Notes, Translation, Devices
    QString title;            // "Time Read"
    QString about;            // what it counts, a sentence (its tooltip, and the top of its page when opened)
    Kind kind = Kind::Number;
    QString value;            // the big figure ("3 h 12 min"); empty: none
    QString detail;           // a line under it ("8 min a day")
    QStringList labels;       // a series' days (ISO dates, or names for a breakdown), a calendar's days
    QList<double> values;     // their values
    QString unit;             // "min", "pages", "words" (a value's)
    QStringList columns;      // a list's headings
    QList<QStringList> rows;  // a list's rows
    bool wide = false;        // drawn two columns wide by default (a series, a calendar, a long list)
    QString style;            // how it is shown by default; empty: the first of stylesFor(kind)
};

struct Range {
    int days = 30;            // the last N days; 0: all time
    int bookId = 0;           // one book; 0: every book
};

// Every card, in the default order. `today`: the local day the figures end on (tests give their own).
QList<Card> dashboard(Library* library, const Range& range, const QDate& today);
// The ids of every card, in the default order (the layout's start; cards added later go at the end).
QStringList cardIds();
// The ways a card of this kind can be shown: "number", "bars", "line", "area", "donut", "hbars", "table", "list",
// "calendar"; the first is the usual one.
QStringList stylesFor(Kind kind);
// "3 h 12 min", "45 min", "0 min".
QString duration(int seconds);

}  // namespace stats
}  // namespace core
