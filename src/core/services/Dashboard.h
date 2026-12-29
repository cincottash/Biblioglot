// The statistics dashboard's cards (the owner's request, 2026-12-07: "stats on just about every single thing", in cards
// to choose, arrange and open): every figure the library database holds, as cards both apps draw (the desktop's
// StatisticsView, the phone's StatsPage). A card is a number, a series over the days, a breakdown into parts, a list,
// or a calendar of days; each says how it can be shown. The ones on top have a picture of their own (the look the owner
// chose on 2026-12-29), and a sentence over them all sums the days up.
#pragma once

#include <QColor>
#include <QDate>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>

namespace core {

class Library;

namespace stats {

enum class Kind { Number, Series, Breakdown, List, Calendar };

// One of the parts of a card's own picture: a ring, a book, a color.
struct Part {
    QString label;
    QString note;             // a book's author, a ring's words
    double value = 0;
    double goal = 0;          // what a full ring stands for; 0: not known
    QString unit;
    QColor color;             // empty: the card's
    QImage picture;           // a book's cover; null: none
};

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
    bool wide = false;        // wider than a card of its kind usually is
    bool half = false;        // on a phone held upright, half the page's width
    QString style;            // how it is shown by default; empty: the first of stylesOf(card)
    // Its own picture:
    QString own;              // "rings", "week", "flame", "covers", "trend", "word", "month", "clock", "practice", "quote"; empty: none
    QString heading, brief;   // on the card itself when the title isn't (a shorter one where there is little room)
    QString lead, note, foot; // the largest words, the smaller ones, the line at the bottom
    QList<Part> parts;
    QList<int> owners;        // which part each of the values belongs to (-1: none)
    QStringList chips;        // "rincón|5"
};

struct Range {
    int days = 30;            // the last N days; 0: all time
    int bookId = 0;           // one book; 0: every book
};

// Every card, by group. `today`: the local day the figures end on (tests give their own). `headline`: the sentence over
// the cards, its figures in <b> ("In the last 30 days: <b>14 hours 32 minutes</b> with a book, ...").
QList<Card> dashboard(Library* library, const Range& range, const QDate& today, QString* headline = nullptr);
// The ids of every card, in the order they are first shown in (the layout's start; cards added later go at the end).
QStringList cardIds(bool phone = false);
// The ways a card can be shown, its own picture first, then its kind's.
QStringList stylesOf(const Card& card);
// The ways a card of this kind can be shown: "number", "bars", "line", "area", "donut", "hbars", "table", "list",
// "calendar"; the first is the usual one.
QStringList stylesFor(Kind kind);
// "3 h 12 min", "45 min", "0 min"; in full: "3 hours 12 minutes".
QString duration(int seconds);
QString durationInFull(int seconds);

}  // namespace stats
}  // namespace core
