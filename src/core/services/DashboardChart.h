// A statistics card drawn in the style chosen, for both apps (the desktop's StatChart widget and the phone's StatChart
// item): a number; bars, a line or an area over the days; horizontal bars or a donut of the parts; a table or a list; a
// calendar of days. Thin marks with rounded data ends, one measure per chart (no second scale), a faint grid, the eight
// categorical colors in their fixed order (past eight, "Other"). Painting returns where each mark went and what it is
// ("Tue 3 Dec 2026: 12 min"), for the hover (desktop) and a tap (phone).
#pragma once

#include "Dashboard.h"

#include <QColor>
#include <QFont>
#include <QList>
#include <QRectF>
#include <QString>
#include <QVariantMap>

class QPainter;

namespace core::stats {

struct ChartColors {
    QColor fg;       // text
    QColor muted;    // secondary text, axes' words
    QColor line;     // the grid, an empty day
    QColor accent;   // a single series
    QColor behind;   // what the chart is drawn on (the gaps between a donut's parts)
    bool dark = true;   // which steps of the categorical colors
};

struct ChartMark {
    QRectF rect;
    QString text;
};

// Draws `card` as `style` into `r` (large: an opened card, with its scale's values, bigger type, every row it fits).
// `hover`: the mark under the pointer (-1: none), drawn stronger. `textScale`: the phone's font size (1: the usual one).
QList<ChartMark> paintCard(QPainter& p, const QRectF& r, const Card& card, const QString& style, const ChartColors& colors,
                           const QFont& font, bool large, int hover, double textScale = 1);

// The style a card is drawn in: the one chosen when it fits the card, else the card's own, else its kind's first.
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
bool chosenWide(const Card& card, const QStringList& wide);

// Every figure of a card, as an opened card's table: a list's own columns; a number and its line; a breakdown's parts
// with their values and shares; a series' or calendar's days, newest first.
struct Table {
    QStringList columns;
    QList<QStringList> rows;
    bool numbers = true;   // the columns after the first are figures (aligned right)
};
Table tableOf(const Card& card);

// A card for QML, and back: {id, group, title, about, kind ("number", "series", "breakdown", "list", "calendar"),
// value, detail, labels, values, unit, columns, rows, wide, style}.
QVariantMap toVariant(const Card& card);
Card fromVariant(const QVariantMap& map);

}  // namespace core::stats
