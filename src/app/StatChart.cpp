#include "StatChart.h"

#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>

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
    update();
}

void StatChart::setLarge(bool on)
{
    m_large = on;
    update();
}

QString StatChart::textAt(const QPoint& p) const
{
    for (const core::stats::ChartMark& m : m_marks)
        if (m.rect.contains(p)) return m.text;
    return {};
}

void StatChart::mouseMoveEvent(QMouseEvent* e)
{
    int found = -1;
    for (int i = 0; i < m_marks.size(); ++i)
        if (m_marks[i].rect.contains(e->position())) found = i;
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
    // A tile is drawn on the pop-up color, an opened card on the page's.
    const core::stats::ChartColors colors{m_theme.fg, m_theme.muted, m_theme.line, m_theme.accent, m_large ? m_theme.bg : m_theme.pop, m_theme.dark};
    m_marks = core::stats::paintCard(p, QRectF(rect()).adjusted(0, 0, -1, -1), m_card, m_style, colors, font(), m_large, m_hover);
}
