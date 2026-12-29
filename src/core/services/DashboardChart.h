// A statistics card drawn whole, for both apps (the desktop's StatChart widget and the phone's StatChart item): its ground
// in its topic's color, its heading, and what it shows. The cards of the overview have a picture of their own (today's
// rings, the week, the flame, the covers, the month book by book, the hours on a clock...); every card can also be shown
// as a number, bars, a line, an area, horizontal bars, a donut, a table, a list or a calendar. Painting returns where each
// mark went and what it is ("Tue 3 Dec 2026: 12 min"), for the hover (desktop) and a tap (phone).
#pragma once

#include "Dashboard.h"
#include "DashboardLook.h"

#include <QList>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QVariantMap>

class QPainter;

namespace core::stats {

struct ChartMark {
    QRectF rect;
    QString text;
    QPainterPath shape;   // when the mark isn't a rectangle
    bool contains(const QPointF& p) const { return shape.isEmpty() ? rect.contains(p) : shape.contains(p); }
};

struct TileOptions {
    bool phone = false;     // a little smaller all round
    bool large = false;     // an opened card: no heading, axes with their values, every row it fits
    bool hovered = false;   // the pointer is on the card
    int hover = -1;         // the mark under the pointer, drawn stronger
    double textScale = 1;   // the phone's font size (1: the usual one)
};

QList<ChartMark> paintTile(QPainter& p, const QRectF& r, const Card& card, const QString& style, const Look& look, const TileOptions& options = {});
// The height the card needs at a width.
double tileHeight(const Card& card, const QString& style, double width, bool phone, double textScale = 1);
// The height an opened card's picture needs at a width (its own picture larger, where there is room).
double openHeight(const Card& card, const QString& style, double width, bool phone, double textScale = 1);
double tileRadius(bool phone);
// The font of figures and headings ("Inter Stats", drawn into the app; `heavy`: the large figures').
QString figureFont(bool heavy = false);

// The style a card is drawn in: the one chosen when it fits the card, else the card's own.
QString resolveStyle(const Card& card, const QString& chosen);
// A style's name ("Bars", "Horizontal Bars"...).
QString styleName(const QString& style);

// The layout both apps keep in the settings (stats_order, stats_hidden, stats_styles, stats_wide): the cards' order
// (the order saved, then the cards it doesn't name in the default order), "id=value" pairs, and a card's style and
// width as chosen (else its own).
QStringList orderedIds(const QStringList& saved, const QStringList& all);
QString pairValue(const QStringList& list, const QString& id);
void setPair(QStringList& list, const QString& id, const QString& value);   // empty value: removed
QString chosenStyle(const Card& card, const QStringList& styles);
bool chosenWide(const Card& card, const QStringList& wide, bool phone = false);
// The layout of an earlier look: what was hidden stays hidden, and a card's style stays when the card has no picture of
// its own now; the order and the widths start over. True: something changed.
bool freshLayout(QStringList& order, QStringList& styles, QStringList& wide);

// Every figure of a card, as an opened card's table: a list's own columns; a number and its line; a breakdown's parts
// with their values and shares; a series' or calendar's days, newest first.
struct Table {
    QStringList columns;
    QList<QStringList> rows;
    bool numbers = true;   // the columns after the first are figures (aligned right)
};
Table tableOf(const Card& card);

// A card for QML, and back: {id, group, title, about, kind ("number", "series", "breakdown", "list", "calendar"),
// value, detail, labels, values, unit, columns, rows, wide, style, and what its own picture shows}.
QVariantMap toVariant(const Card& card);
Card fromVariant(const QVariantMap& map);

}  // namespace core::stats
