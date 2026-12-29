// How a statistics card looks in both apps: each topic (time, words, flashcards...) has a color of its own, carried over
// to every theme, light or dark; each card has a line icon; and the cards lie in rows that fill the width there is, each
// as wide as what it shows needs.
#pragma once

#include "Dashboard.h"

#include <QColor>
#include <QList>
#include <QPainterPath>
#include <QRectF>
#include <QString>

namespace core::stats {

// The theme a card is drawn in.
struct Look {
    QColor page;         // what the cards lie on
    QColor text;
    QColor muted;
    bool dark = true;
};

struct TileColors {
    QColor ground;       // the card itself
    QColor strong;       // its heading, and what its chart is drawn in
    QColor text;         // figures and names
    QColor soft;         // sentences
    QColor dim;          // small words beside a figure
    QColor track;        // the empty part of a ring or a bar
    QColor empty;        // a day with nothing
    bool dark = true;    // light words on a dark card
};

// The card's topic: "time", "streak", "speed", "word", "cards", "books", "mark" or "plain".
QString topicOf(const Card& card);
TileColors tileColors(const QString& topic, const Look& look);
// A topic's strong color as it is drawn on another topic's card (a ring of pages on the card of today's time).
QColor strongOn(const QString& topic, const TileColors& ground);

// Color arithmetic by eye (OKLCH: lightness 0 to 1, colorfulness, hue in degrees), and how readable one is on another
// (WCAG: 1 to 21).
struct Lch {
    double l = 0, c = 0, h = 0;
};
Lch lchOf(const QColor& c);
QColor fromLch(const Lch& c);   // the nearest one a screen shows, of that lightness and hue
QColor mix(const QColor& a, const QColor& b, double t);
double contrast(const QColor& a, const QColor& b);
// `c`, made lighter or darker until it reads on `ground`.
QColor readableOn(const QColor& c, const QColor& ground, double least);

// A cover's own color, for the days its book was read: the one it has the most of, a gray one counting less.
QColor coverColor(const QImage& cover, const QString& title);
// Such a color as the ground of small words on `card`, apart from it; and the ink on it.
QColor chipOn(const QColor& c, const TileColors& card);
QColor inkOn(const QColor& ground);

// A line icon on a 24 by 24 grid ("clock", "book"...), to be stroked 2 wide.
QPainterPath iconPath(const QString& name);
QString iconData(const QString& name);   // as an SVG path's data
QString iconOf(const Card& card);
// An SVG path's data ("M4 8h8M18 8h2"), absolute and relative, with curves and arcs.
QPainterPath svgPath(const QString& data);

// ---------------------------------------------------------------- the places

struct Placed {
    const Card* card = nullptr;
    QString style;       // as it is drawn
    bool wide = false;   // as chosen, or by itself
    bool half = false;   // chosen not to be wide: on a phone it stays a half, with room left beside it when it is alone
};
struct Places {
    QList<QRectF> rects;
    double height = 0;
    int columns = 0;
};
// The cards' places in a page `width` wide, row after row, each row filled from edge to edge (but the last one when
// little is in it). `phone`: smaller cards, two halves or one whole in a row.
Places arrange(const QList<Placed>& cards, double width, bool phone, double textScale = 1);
bool isNarrow(double width, bool phone);        // a phone held upright: halves and wholes
bool fitsHalf(const QString& style);            // what is shown so has room in half such a row
bool roomForHalves(double width, double textScale);   // such a row can be halved at all (a small phone, large text: no)
double gapBetween(bool phone);

}  // namespace core::stats
