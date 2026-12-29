#include "StatChart.h"

#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

#include <cmath>

StatChart::StatChart(QWidget* parent) : QWidget(parent)
{
    setMouseTracking(true);
    setProperty("testId", "statChart");
}

void StatChart::setTheme(const Theme& t)
{
    m_theme = t;
    update();
}

void StatChart::setCard(const core::stats::Card& card, const QString& style)
{
    m_card = card;
    m_style = core::stats::resolveStyle(card, style);
    m_hover = -1;
    fitHeight();
    update();
}

void StatChart::setLarge(bool on)
{
    m_large = on;
    fitHeight();
    update();
}

void StatChart::setRoom(int height)
{
    if (m_room == height) return;
    m_room = height;
    fitHeight();
}

void StatChart::setHovered(bool on)
{
    if (m_hovered == on) return;
    m_hovered = on;
    update();
}

void StatChart::fitHeight()
{
    if (m_large && !m_card.id.isEmpty()) setFixedHeight(int(std::ceil(core::stats::openHeight(m_card, m_style, qMax(200, width()), false, 1, m_room))));
}

void StatChart::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if (e->size().width() != e->oldSize().width()) fitHeight();
}

QString StatChart::textAt(const QPoint& p) const
{
    for (const core::stats::ChartMark& m : m_marks)
        if (m.contains(p)) return m.text;
    return {};
}

void StatChart::mouseMoveEvent(QMouseEvent* e)
{
    int found = -1;
    for (int i = 0; i < m_marks.size(); ++i)
        if (m_marks[i].contains(e->position())) found = i;
    if (found != m_hover) {
        m_hover = found;
        update();
    }
    if (found >= 0) QToolTip::showText(e->globalPosition().toPoint(), m_marks[found].text, this);
    else QToolTip::hideText();
}

void StatChart::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint())) emit clicked();
}

void StatChart::leaveEvent(QEvent*)
{
    m_hover = -1;
    update();
}

void StatChart::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    core::stats::TileOptions options;
    options.large = m_large;
    options.hovered = m_hovered;
    options.hover = m_hover;
    m_marks = core::stats::paintTile(p, QRectF(rect()), m_card, m_style, lookOf(m_theme), options);
}
