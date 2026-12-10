#include "CardTurnItem.h"

#include "core/layout/PageTurn.h"

#include <QPainter>

CardTurnItem::CardTurnItem(QQuickItem* parent) : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &CardTurnItem::changed, this, [this] { update(); });
}

void CardTurnItem::setFrom(const QImage& img)
{
    m_from = img;
    emit changed();
}

void CardTurnItem::setTo(const QImage& img)
{
    m_to = img;
    emit changed();
}

QImage CardTurnItem::scaledToItem(const QImage& img) const
{
    // A grab is the item's size in the screen's pixels: drawn at the item's size.
    if (img.isNull() || width() < 1) return img;
    QImage out = img;
    out.setDevicePixelRatio(qMax<qreal>(0.1, img.width() / width()));
    return out;
}

void CardTurnItem::paint(QPainter* p)
{
    if (m_from.isNull() || m_to.isNull()) return;
    const qreal t = QEasingCurve(layout::easingForMotion(m_motion)).valueForProgress(qBound<qreal>(0, m_progress, 1));
    p->setRenderHint(QPainter::Antialiasing);
    p->fillRect(QRectF(0, 0, width(), height()), m_bg);   // the card under it, already changed, never shows through
    layout::paintPageTurn(*p, m_style, t, m_direction, false, scaledToItem(m_from), scaledToItem(m_to), width(), height(), m_bg, m_line, m_dark);
}
