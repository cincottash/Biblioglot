#include "StatChartItem.h"

#include <QImage>
#include <QPainter>
#include <QtMath>

StatChartItem::StatChartItem(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &StatChartItem::changed, this, [this] {
        m_marksStale = true;
        measure();
        update();
    });
    connect(this, &QQuickItem::widthChanged, this, [this] {
        m_marksStale = true;
        measure();
    });
    connect(this, &QQuickItem::heightChanged, this, [this] { m_marksStale = true; });
}

void StatChartItem::measure()
{
    const double h = m_large && width() > 1 && !m_card.id.isEmpty() ? qCeil(core::stats::openHeight(m_card, m_style, width(), true, m_textScale, m_room)) : 0;
    if (h == m_needed) return;
    m_needed = h;
    emit neededChanged();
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
    takeCovers();
    emit changed();
}

void StatChartItem::setApp(MobileApp* app)
{
    if (app == m_app) return;
    m_app = app;
    takeCovers();
    emit changed();
}

// The books' covers aren't part of the map QML hands on (pictures don't belong in JavaScript): taken from the app.
void StatChartItem::takeCovers()
{
    if (!m_app) return;
    const QList<core::stats::Part> known = m_app->statsParts(m_card.id);
    for (int i = 0; i < m_card.parts.size() && i < known.size(); ++i)
        if (m_card.parts[i].label == known[i].label) m_card.parts[i].picture = known[i].picture;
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
    core::stats::TileOptions options;
    options.phone = true;
    options.large = m_large;
    options.hover = m_hover;
    options.textScale = m_textScale;
    m_marks = core::stats::paintTile(*p, QRectF(0, 0, width(), height()), m_card, m_style, {m_page, m_fg, m_muted, m_dark}, options);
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
        if (m_marks[i].contains(QPointF(x, y))) return i;
        const qreal dx = qMax<qreal>(0, qMax(r.left() - x, x - r.right())), dy = qMax<qreal>(0, qMax(r.top() - y, y - r.bottom()));
        if (dx + dy < bestDistance) {
            bestDistance = dx + dy;
            best = i;
        }
    }
    return best;
}

QString StatChartItem::markText(int index) const { return index >= 0 && index < m_marks.size() ? m_marks[index].text : QString(); }
