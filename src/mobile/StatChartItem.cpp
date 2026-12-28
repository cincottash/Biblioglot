#include "StatChartItem.h"

#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QtMath>

StatChartItem::StatChartItem(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &StatChartItem::changed, this, [this] {
        m_marksStale = true;
        update();
    });
    connect(this, &QQuickItem::widthChanged, this, [this] { m_marksStale = true; });
    connect(this, &QQuickItem::heightChanged, this, [this] { m_marksStale = true; });
}

void StatChartItem::refreshMarks() const
{
    // Not painted since the last change (a tap right after the card opened): drawn once off the screen to know.
    if (!m_marksStale || width() < 1 || height() < 1) return;
    QImage image(QSize(qCeil(width()), qCeil(height())), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    const_cast<StatChartItem*>(this)->paint(&p);
}

void StatChartItem::setCard(const QVariantMap& card)
{
    m_cardMap = card;
    m_card = core::stats::fromVariant(card);
    m_hover = -1;
    emit changed();
}

void StatChartItem::setStyle(const QString& style)
{
    if (style == m_style) return;
    m_style = style;
    emit changed();
}

void StatChartItem::setLarge(bool on)
{
    if (on == m_large) return;
    m_large = on;
    emit changed();
}

void StatChartItem::setHover(int i)
{
    if (i == m_hover) return;
    m_hover = i;
    emit changed();
}

void StatChartItem::paint(QPainter* p)
{
    const core::stats::ChartColors colors{m_fg, m_muted, m_line, m_accent, m_behind, m_dark};
    m_marks = core::stats::paintCard(*p, QRectF(0, 0, width(), height()).adjusted(0, 0, -1, -1), m_card, m_style, colors, QGuiApplication::font(),
                                     m_large, m_hover, m_textScale);
    m_marksStale = false;
}

int StatChartItem::markAt(qreal x, qreal y) const
{
    refreshMarks();
    // The nearest mark within a finger's width, when none is right under it (thin bars).
    int best = -1;
    qreal bestDistance = 24;
    for (int i = 0; i < m_marks.size(); ++i) {
        const QRectF& r = m_marks[i].rect;
        if (r.contains(x, y)) return i;
        const qreal dx = qMax<qreal>(0, qMax(r.left() - x, x - r.right())), dy = qMax<qreal>(0, qMax(r.top() - y, y - r.bottom()));
        if (dx + dy < bestDistance) {
            bestDistance = dx + dy;
            best = i;
        }
    }
    return best;
}

QString StatChartItem::markText(int index) const { return index >= 0 && index < m_marks.size() ? m_marks[index].text : QString(); }
