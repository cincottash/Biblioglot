// Where a card opens for the word it explains, so that the word stays in view.
#pragma once

#include <QPoint>
#include <QRect>
#include <QSize>

// Under the word, else over it. In a short window with room for neither: nearer to the page's edge, then beside the
// word, centered on its line. Only when nothing fits (a tall card in a small window, or a selection over many lines) it
// stands at the page's lower edge, over the word. `word` is in the page's coordinates.
inline QPoint cardPlace(const QRect& word, const QSize& card, const QSize& page)
{
    constexpr int gap = 10, edge = 16, tight = 4;
    const int x = qBound(edge, word.center().x() - card.width() / 2, qMax(edge, page.width() - card.width() - edge));
    const int under = word.bottom() + gap, over = word.top() - card.height() - gap;
    for (const int margin : {edge, tight}) {
        if (under + card.height() <= page.height() - margin) return {x, under};
        if (over >= margin) return {x, over};
    }
    const int lowest = qMax(edge, page.height() - card.height() - edge);
    const int beside = qBound(edge, word.center().y() - card.height() / 2, lowest);
    if (word.right() + gap + card.width() <= page.width() - edge) return {word.right() + gap, beside};
    if (word.left() - gap - card.width() >= edge) return {word.left() - gap - card.width(), beside};
    return {x, lowest};
}
