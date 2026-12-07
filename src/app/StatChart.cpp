#include "StatChart.h"

#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>
#include <cmath>

using core::stats::Card;
using core::stats::Kind;

namespace {

// The categorical colors, in their fixed order (never cycled: past eight, the dashboard folds into "Other"), each
// stepped for a light and a dark surface.
const char* kLight[] = {"#2a78d6", "#eb6834", "#1baf7a", "#eda100", "#e87ba4", "#008300", "#6250d6", "#e34948"};
const char* kDark[] = {"#3987e5", "#d95926", "#199e70", "#c98500", "#d55181", "#0ca30c", "#9085e9", "#e66767"};

double niceMax(double v)
{
    if (v <= 0) return 1;
    const double p = std::pow(10.0, std::floor(std::log10(v)));
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (m * p >= v) return m * p;
    return 10 * p;
}

QPainterPath roundedTop(const QRectF& r, qreal radius)
{
    // A bar with rounded data end and a square foot on the baseline.
    QPainterPath path;
    const qreal rr = qMin(radius, qMin(r.width() / 2, r.height()));
    path.moveTo(r.bottomLeft());
    path.lineTo(r.left(), r.top() + rr);
    path.quadTo(r.left(), r.top(), r.left() + rr, r.top());
    path.lineTo(r.right() - rr, r.top());
    path.quadTo(r.right(), r.top(), r.right(), r.top() + rr);
    path.lineTo(r.bottomRight());
    path.closeSubpath();
    return path;
}

QPainterPath roundedEnd(const QRectF& r, qreal radius)
{
    // A horizontal bar with a rounded right (data) end.
    QPainterPath path;
    const qreal rr = qMin(radius, qMin(r.height() / 2, r.width()));
    path.moveTo(r.topLeft());
    path.lineTo(r.right() - rr, r.top());
    path.quadTo(r.right(), r.top(), r.right(), r.top() + rr);
    path.lineTo(r.right(), r.bottom() - rr);
    path.quadTo(r.right(), r.bottom(), r.right() - rr, r.bottom());
    path.lineTo(r.bottomLeft());
    path.closeSubpath();
    return path;
}

}  // namespace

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

void StatChart::setCard(const Card& card, const QString& style)
{
    m_card = card;
    const QStringList styles = core::stats::stylesFor(card.kind);
    m_style = styles.contains(style) ? style : styles.contains(card.style) ? card.style : styles.value(0);
    m_hover = -1;
    update();
}

void StatChart::setLarge(bool on)
{
    m_large = on;
    update();
}

QColor StatChart::series(int i) const
{
    const char* const* palette = m_theme.dark ? kDark : kLight;
    return QColor(QString::fromLatin1(palette[qBound(0, i, 7)]));
}

QString StatChart::valueText(double v) const
{
    const QString n = std::abs(v - std::round(v)) < 0.05 ? QLocale().toString(qint64(std::llround(v))) : QLocale().toString(v, 'f', 1);
    return m_card.unit.isEmpty() ? n : n + QLatin1Char(' ') + m_card.unit;
}

QString StatChart::dayText(const QString& iso) const
{
    const QDate d = QDate::fromString(iso, Qt::ISODate);
    return d.isValid() ? QLocale().toString(d, QStringLiteral("ddd d MMM yyyy")) : iso;
}

QString StatChart::textAt(const QPoint& p) const
{
    for (const Mark& m : m_marks)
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
    p.setRenderHint(QPainter::Antialiasing);
    m_marks.clear();
    QRectF r = QRectF(rect()).adjusted(0, 0, -1, -1);
    // The figure and its line on top (a list and a table have theirs in the tile's title already when small).
    const bool figure = !m_card.value.isEmpty() || !m_card.detail.isEmpty();
    if (m_style == QLatin1String("number")) {
        drawNumber(p, r);
        return;
    }
    if (figure) {
        QFont f = font();
        f.setPixelSize(m_large ? 26 : 20);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(m_theme.fg);
        const int h1 = QFontMetrics(f).height();
        p.drawText(QRectF(r.left(), r.top(), r.width(), h1), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(f).elidedText(m_card.value, Qt::ElideRight, int(r.width())));
        QFont d = font();
        d.setPixelSize(m_large ? 13 : 11);
        p.setFont(d);
        p.setPen(m_theme.muted);
        const int h2 = QFontMetrics(d).height();
        p.drawText(QRectF(r.left(), r.top() + h1, r.width(), h2), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(d).elidedText(m_card.detail, Qt::ElideRight, int(r.width())));
        r.setTop(r.top() + h1 + h2 + (m_large ? 14 : 8));
    }
    if (r.height() < 20) return;
    if (m_style == QLatin1String("bars") || m_style == QLatin1String("line") || m_style == QLatin1String("area")) drawSeries(p, r);
    else if (m_style == QLatin1String("hbars")) drawHBars(p, r);
    else if (m_style == QLatin1String("donut")) drawDonut(p, r);
    else if (m_style == QLatin1String("calendar")) drawCalendar(p, r);
    else drawTable(p, r);   // table, list
}

void StatChart::drawNumber(QPainter& p, const QRectF& r)
{
    QFont f = font();
    f.setPixelSize(m_large ? 44 : 30);
    f.setWeight(QFont::DemiBold);
    QFont d = font();
    d.setPixelSize(m_large ? 15 : 12);
    const int h1 = QFontMetrics(f).height(), h2 = QFontMetrics(d).height();
    const qreal top = r.top() + qMax(0.0, (r.height() - h1 - h2 - 4) / 2);
    p.setFont(f);
    p.setPen(m_theme.fg);
    p.drawText(QRectF(r.left(), top, r.width(), h1), Qt::AlignLeft | Qt::AlignVCenter,
               QFontMetrics(f).elidedText(m_card.value.isEmpty() ? QStringLiteral("–") : m_card.value, Qt::ElideRight, int(r.width())));
    p.setFont(d);
    p.setPen(m_theme.muted);
    p.drawText(QRectF(r.left(), top + h1 + 4, r.width(), h2 * 2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_card.detail);
}

void StatChart::drawSeries(QPainter& p, const QRectF& area)
{
    const QList<double>& v = m_card.values;
    if (v.isEmpty()) return;
    double most = 0;
    for (double x : v) most = qMax(most, x);
    // The scale: on a tile, a round top and its middle; opened, round steps (10, 20, 30... not 12.5, 25, 37.5).
    double top = niceMax(most);
    int lines = 2;
    if (m_large) {
        const double raw = qMax(most, 1.0) / 5;   // three to five steps
        const double p10 = std::pow(10.0, std::floor(std::log10(raw)));
        double step = 10 * p10;
        for (double m : {1.0, 2.0, 5.0})
            if (m * p10 >= raw) {
                step = m * p10;
                break;
            }
        lines = qMax(1, int(std::ceil(qMax(most, 1.0) / step - 1e-9)));
        top = step * lines;
    }
    QFont small = font();
    small.setPixelSize(m_large ? 12 : 10);
    p.setFont(small);
    const QFontMetrics fm(small);
    // Room for the axis: the scale's labels on the left (large only: the widest of them), the first and last day below.
    qreal left = 0;
    if (m_large)
        for (int i = 0; i <= lines; ++i) left = qMax<qreal>(left, fm.horizontalAdvance(valueText(top * i / lines)) + 10);
    const QRectF plot(area.left() + left, area.top() + 4, area.width() - left, area.height() - fm.height() - 8);
    // The grid: faint lines (and their values when large).
    QColor grid = m_theme.line;
    p.setPen(QPen(grid, 1));
    for (int i = 0; i <= lines; ++i) {
        const qreal y = plot.bottom() - plot.height() * i / lines;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        if (m_large) {
            p.setPen(m_theme.muted);
            p.drawText(QRectF(area.left(), y - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, valueText(top * i / lines));
            p.setPen(QPen(grid, 1));
        }
    }
    // The first and last day (and the middle one when large) under the plot.
    p.setPen(m_theme.muted);
    auto dayAt = [&](int i) {
        const QDate d = QDate::fromString(m_card.labels.value(i), Qt::ISODate);
        return d.isValid() ? QLocale().toString(d, QStringLiteral("d MMM")) : m_card.labels.value(i);
    };
    const QRectF below(plot.left(), plot.bottom() + 4, plot.width(), fm.height());
    p.drawText(below, Qt::AlignLeft | Qt::AlignVCenter, dayAt(0));
    p.drawText(below, Qt::AlignRight | Qt::AlignVCenter, dayAt(int(v.size()) - 1));
    if (m_large && v.size() > 2) p.drawText(below, Qt::AlignHCenter | Qt::AlignVCenter, dayAt(int(v.size()) / 2));

    const int n = int(v.size());
    const qreal step = plot.width() / n;
    auto yOf = [&](double x) { return plot.bottom() - plot.height() * (x / top); };
    // The hover marks: a column per day, wider than its bar.
    for (int i = 0; i < n; ++i)
        m_marks << Mark{QRectF(plot.left() + step * i, plot.top(), qMax(step, 1.0), plot.height()),
                        QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(v[i]))};
    const QColor ink = m_theme.accent;
    if (m_style == QLatin1String("bars")) {
        // Thin bars: a gap between them, and never wider than 18 px on a tile, 32 opened (a week's seven days).
        const qreal gap = step > 4 ? qMin(step * 0.3, 6.0) : 0;
        const qreal width = qMin(qMax(step - gap, 1.0), m_large ? 32.0 : 18.0);
        for (int i = 0; i < n; ++i) {
            if (v[i] <= 0) continue;
            QRectF bar(plot.left() + step * i + (step - width) / 2, yOf(v[i]), width, plot.bottom() - yOf(v[i]));
            if (bar.height() < 1) bar.setTop(plot.bottom() - 1);
            QColor c = ink;
            if (m_hover >= 0 && m_hover != i) c.setAlphaF(0.55);
            p.fillPath(roundedTop(bar, qMin(4.0, bar.width() / 2)), c);
        }
        return;
    }
    QPolygonF line;
    for (int i = 0; i < n; ++i) line << QPointF(plot.left() + step * (i + 0.5), yOf(v[i]));
    if (m_style == QLatin1String("area")) {
        QPolygonF fill = line;
        fill << QPointF(line.last().x(), plot.bottom()) << QPointF(line.first().x(), plot.bottom());
        QColor c = ink;
        c.setAlphaF(0.25);
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPolygon(fill);
    }
    p.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPolyline(line);
    if (m_hover >= 0 && m_hover < n) {
        // The crosshair and the point under it.
        p.setPen(QPen(m_theme.muted, 1, Qt::DashLine));
        p.drawLine(QPointF(line[m_hover].x(), plot.top()), QPointF(line[m_hover].x(), plot.bottom()));
        p.setPen(QPen(m_large ? m_theme.bg : m_theme.pop, 2));   // a ring of what is behind it
        p.setBrush(ink);
        p.drawEllipse(line[m_hover], 4.5, 4.5);
    }
}

void StatChart::drawHBars(QPainter& p, const QRectF& area)
{
    const int n = int(m_card.values.size());
    if (n == 0) {
        p.setPen(m_theme.muted);
        p.drawText(area, Qt::AlignLeft | Qt::AlignTop, tr("Nothing yet."));
        return;
    }
    QFont small = font();
    small.setPixelSize(m_large ? 13 : 11);
    p.setFont(small);
    const QFontMetrics fm(small);
    const qreal row = qMax<qreal>(fm.height() + (m_large ? 10 : 4), 14);
    const int shown = qMin(n, qMax(1, int(area.height() / row)));
    double top = 0;
    for (double x : m_card.values) top = qMax(top, x);
    const qreal labelW = qMin(area.width() * 0.4, qreal(m_large ? 260 : 120));
    qreal valueW = 0;
    for (int i = 0; i < shown; ++i) valueW = qMax<qreal>(valueW, fm.horizontalAdvance(valueText(m_card.values[i])));
    const qreal barLeft = area.left() + labelW + 8, barRight = area.right() - valueW - 8;
    for (int i = 0; i < shown; ++i) {
        const qreal y = area.top() + row * i;
        p.setPen(m_theme.fg);
        p.drawText(QRectF(area.left(), y, labelW, row), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(m_card.labels.value(i), Qt::ElideRight, int(labelW)));
        const qreal w = top > 0 ? (barRight - barLeft) * m_card.values[i] / top : 0;
        const QRectF bar(barLeft, y + row * 0.22, qMax(w, m_card.values[i] > 0 ? 2.0 : 0.0), row * 0.56);
        QColor c = m_theme.accent;
        if (m_hover >= 0 && m_hover != i) c.setAlphaF(0.55);
        if (bar.width() > 0) p.fillPath(roundedEnd(bar, 4), c);
        p.setPen(m_theme.muted);
        p.drawText(QRectF(bar.right() + 6, y, valueW + 4, row), Qt::AlignLeft | Qt::AlignVCenter, valueText(m_card.values[i]));
        m_marks << Mark{QRectF(area.left(), y, area.width(), row), QStringLiteral("%1: %2").arg(m_card.labels.value(i), valueText(m_card.values[i]))};
    }
    if (shown < n) {
        p.setPen(m_theme.muted);
        p.drawText(QRectF(area.left(), area.top() + row * shown, area.width(), row), Qt::AlignLeft | Qt::AlignVCenter,
                   tr("and %1 more (open the card)").arg(n - shown));
    }
}

void StatChart::drawDonut(QPainter& p, const QRectF& area)
{
    // Eight parts at most (the eight colors): past that, the seven largest keep their place and the rest are "Other".
    QStringList labels = m_card.labels;
    QList<double> values = m_card.values;
    if (values.size() > 8) {
        QList<int> order;
        for (int i = 0; i < values.size(); ++i) order << i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return values[a] > values[b]; });
        const QList<int> keep = order.mid(0, 7);
        QStringList l;
        QList<double> v;
        double other = 0;
        for (int i = 0; i < values.size(); ++i) {
            if (keep.contains(i)) {
                l << labels.value(i);
                v << values[i];
            } else {
                other += values[i];
            }
        }
        l << tr("Other");
        v << other;
        labels = l;
        values = v;
    }
    double total = 0;
    for (double x : values) total += x;
    if (total <= 0) {
        p.setPen(m_theme.muted);
        p.drawText(area, Qt::AlignLeft | Qt::AlignTop, tr("Nothing yet."));
        return;
    }
    const qreal d = qMin(area.height(), area.width() * 0.45);
    const QRectF ring(area.left() + 4, area.top() + (area.height() - d) / 2, d - 8, d - 8);
    const qreal thick = qMax(8.0, ring.width() * 0.22);
    qreal start = 90 * 16;
    for (int i = 0; i < values.size(); ++i) {
        const qreal span = -360.0 * 16 * values[i] / total;
        QPainterPath path;
        const QRectF inner = ring.adjusted(thick, thick, -thick, -thick);
        path.arcMoveTo(ring, start / 16);
        path.arcTo(ring, start / 16, span / 16);
        path.arcTo(inner, (start + span) / 16, -span / 16);
        path.closeSubpath();
        QColor c = series(i);
        if (m_hover >= 0 && m_hover != i) c.setAlphaF(0.5);
        if (values.size() > 1) p.setPen(QPen(m_large ? m_theme.bg : m_theme.pop, 2));   // a gap between the parts
        else p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawPath(path);
        start += span;
    }
    // The legend: a dot, the name, the share and the value.
    QFont small = font();
    small.setPixelSize(m_large ? 13 : 11);
    p.setFont(small);
    const QFontMetrics fm(small);
    const qreal row = fm.height() + (m_large ? 8 : 3);
    const qreal lx = ring.right() + 16;
    const int shown = qMin(int(values.size()), qMax(1, int(area.height() / row)));
    for (int i = 0; i < shown; ++i) {
        const qreal y = area.top() + row * i;
        const int share = int(100.0 * values[i] / total + 0.5);
        p.setPen(Qt::NoPen);
        p.setBrush(series(i));
        p.drawEllipse(QRectF(lx, y + row / 2 - 4, 8, 8));
        p.setPen(m_theme.fg);
        const QString text = QStringLiteral("%1  %2%").arg(labels.value(i)).arg(share);
        p.drawText(QRectF(lx + 14, y, area.right() - lx - 14, row), Qt::AlignLeft | Qt::AlignVCenter,
                   fm.elidedText(text, Qt::ElideMiddle, int(area.right() - lx - 14)));
        m_marks << Mark{QRectF(lx, y, area.right() - lx, row), QStringLiteral("%1: %2 (%3%)").arg(labels.value(i), valueText(values[i])).arg(share)};
    }
}

void StatChart::drawTable(QPainter& p, const QRectF& area)
{
    QFont small = font();
    small.setPixelSize(m_large ? 13 : 11);
    p.setFont(small);
    const QFontMetrics fm(small);
    const qreal row = fm.height() + (m_large ? 8 : 4);
    QStringList head = m_card.columns;
    QList<QStringList> rows = m_card.rows;
    if (m_card.kind != Kind::List) {
        // A series or breakdown as a table: newest day first for a series.
        head = {m_card.kind == Kind::Series || m_card.kind == Kind::Calendar ? tr("Day") : tr("Part"), tr("Value")};
        rows.clear();
        for (int i = 0; i < m_card.values.size(); ++i)
            rows << QStringList{m_card.kind == Kind::Breakdown ? m_card.labels.value(i) : dayText(m_card.labels.value(i)), valueText(m_card.values[i])};
        if (m_card.kind != Kind::Breakdown) std::reverse(rows.begin(), rows.end());
    }
    if (rows.isEmpty()) {
        p.setPen(m_theme.muted);
        p.drawText(area, Qt::AlignLeft | Qt::AlignTop, tr("Nothing yet."));
        return;
    }
    const int cols = qMax(1, int(head.size()));
    // The first column takes what the others leave.
    QList<qreal> widths(cols, 0);
    for (int c = 1; c < cols; ++c) {
        qreal w = fm.horizontalAdvance(head.value(c));
        for (const QStringList& r : rows) w = qMax<qreal>(w, fm.horizontalAdvance(r.value(c)));
        widths[c] = qMin<qreal>(w + 12, area.width() * (cols > 2 ? 0.3 : 0.4));
    }
    qreal rest = area.width();
    for (int c = 1; c < cols; ++c) rest -= widths[c];
    widths[0] = qMax<qreal>(rest, 40);
    auto drawRow = [&](const QStringList& cells, qreal y, const QColor& ink) {
        qreal x = area.left();
        for (int c = 0; c < cols; ++c) {
            p.setPen(c == 0 ? ink : (ink == m_theme.fg ? m_theme.muted : ink));
            p.drawText(QRectF(x, y, widths[c] - 8, row), (c == 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter,
                       fm.elidedText(cells.value(c), Qt::ElideRight, int(widths[c] - 8)));
            x += widths[c];
        }
    };
    drawRow(head, area.top(), m_theme.muted);
    p.setPen(QPen(m_theme.line, 1));
    p.drawLine(QPointF(area.left(), area.top() + row), QPointF(area.right(), area.top() + row));
    const int shown = qMin(int(rows.size()), qMax(0, int((area.height() - row - 4) / row)));
    for (int i = 0; i < shown; ++i) {
        const qreal y = area.top() + row * (i + 1) + 2;
        drawRow(rows[i], y, m_theme.fg);
        m_marks << Mark{QRectF(area.left(), y, area.width(), row), rows[i].join(QStringLiteral(" · "))};
    }
    if (shown < rows.size()) {
        p.setPen(m_theme.muted);
        p.drawText(QRectF(area.left(), area.top() + row * (shown + 1) + 2, area.width(), row), Qt::AlignLeft | Qt::AlignVCenter,
                   tr("and %1 more (open the card)").arg(rows.size() - shown));
    }
}

void StatChart::drawCalendar(QPainter& p, const QRectF& area)
{
    // Weeks across, Monday to Sunday down; darker for more time (one hue, by quarters of the busiest day).
    const int n = int(m_card.values.size());
    if (n == 0) return;
    const QDate first = QDate::fromString(m_card.labels.value(0), Qt::ISODate);
    const int lead = first.isValid() ? first.dayOfWeek() - 1 : 0;
    const int weeks = (lead + n + 6) / 7;
    const qreal cell = qMax<qreal>(3, qMin((area.width() - 2) / weeks, (area.height() - 2) / 7));
    const qreal gap = cell > 8 ? 2 : 1;
    double top = 0;
    for (double x : m_card.values) top = qMax(top, x);
    for (int i = 0; i < n; ++i) {
        const int slot = lead + i;
        const QRectF r(area.left() + (slot / 7) * cell, area.top() + (slot % 7) * cell, cell - gap, cell - gap);
        QColor c = m_theme.accent;
        const double v = m_card.values[i];
        if (v <= 0) {
            c = m_theme.line;
        } else {
            const double share = top > 0 ? v / top : 0;
            c.setAlphaF(share > 0.75 ? 1.0 : share > 0.5 ? 0.75 : share > 0.25 ? 0.5 : 0.3);
        }
        if (m_hover == i) c = m_theme.fg;
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawRoundedRect(r, qMin(2.0, cell / 4), qMin(2.0, cell / 4));
        m_marks << Mark{r.adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2), QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(v))};
    }
}
