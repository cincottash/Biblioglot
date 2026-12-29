// A statistics card opened (the owner's choice, 2026-12-29: "one large chart, with buttons"): the charts to choose from,
// one of them shown large, and three figures under it. Many days are put together by week or month, so every bar can be
// read and pointed at; amounts are also shown by day of the week, a year on a calendar. Both apps draw it with paintTile.
#pragma once

#include "Dashboard.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace core::stats {

struct OpenChart {
    QString key;     // the style it is drawn in ("bars"): what the button chooses, and what the settings keep
    QString name;    // its button's words, and the button's icon (iconPath)
    QString icon;
    Card card;       // what it draws
};
// The charts of a card, in the order of their buttons. `roomy`: there is room for names under upright bars.
QList<OpenChart> chartsOf(const Card& card, bool roomy = true);
// The one it opens with: the one chosen last (the settings' stats_charts, "id=key"), else the card's own choice, else as
// the card is shown on the page (`shown`), else the first.
QString chosenChart(const Card& card, const QList<OpenChart>& charts, const QStringList& chosen, const QString& shown);
// The figures under it, each as a card in the style "fact" (one above another: "factRow").
QList<Card> factsOf(const Card& card, bool rows = false);
// The icon of a way to show a card.
QString styleIcon(const QString& style);

}  // namespace core::stats
