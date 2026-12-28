#include "IconShape.h"

#include <QPainter>
#include <QSvgRenderer>

#include <algorithm>

IconShape::IconShape(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
}

void IconShape::setPath(const QString& path)
{
    if (path == m_path) return;
    m_path = path;
    emit pathChanged();
    update();
}

void IconShape::setColor(const QColor& color)
{
    if (color == m_color) return;
    m_color = color;
    emit colorChanged();
    update();
}

void IconShape::setFilled(bool filled)
{
    if (filled == m_filled) return;
    m_filled = filled;
    emit filledChanged();
    update();
}

void IconShape::paint(QPainter* painter)
{
    if (m_path.isEmpty()) return;
    const QString svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='%1' stroke='%2' "
                                       "stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'><path d='%3'/></svg>")
                            .arg(m_filled ? m_color.name() : QStringLiteral("none"), m_color.name(), m_path);
    QSvgRenderer renderer(svg.toUtf8());
    const qreal side = std::min(width(), height());
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setOpacity(painter->opacity() * m_color.alphaF());
    renderer.render(painter, QRectF((width() - side) / 2, (height() - side) / 2, side, side));
}
