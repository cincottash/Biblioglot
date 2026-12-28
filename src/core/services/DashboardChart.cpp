#include "DashboardChart.h"

#include <QCoreApplication>
#include <QDate>
#include <QFontMetrics>
#include <QHash>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace core::stats {

namespace {

QString T(const char* s) { return QCoreApplication::translate("Dashboard", s); }

// The categorical colors, in their fixed order (never cycled: past eight, the parts fold into "Other"), each stepped
// for a light and a dark surface.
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
    // A bar with a rounded data end and a square foot on the baseline.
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

QString kindName(Kind k)
{
    switch (k) {
    case Kind::Number: return QStringLiteral("number");
    case Kind::Series: return QStringLiteral("series");
    case Kind::Breakdown: return QStringLiteral("breakdown");
    case Kind::List: return QStringLiteral("list");
    case Kind::Calendar: return QStringLiteral("calendar");
    }
    return QStringLiteral("number");
}

class Painter {
public:
    Painter(QPainter& p, const Card& card, const QString& style, const ChartColors& c, const QFont& font, bool large, int hover, double textScale)
        : p(p), m_card(card), m_style(style), m_c(c), m_font(font), m_large(large), m_hover(hover), m_textScale(textScale)
    {
    }

    QList<ChartMark> paint(QRectF r)
    {
        p.save();
        p.setRenderHint(QPainter::Antialiasing);
        if (m_style == QLatin1String("number")) {
            drawNumber(r);
            p.restore();
            return m_marks;
        }
        // The figure and its line on top.
        if (!m_card.value.isEmpty() || !m_card.detail.isEmpty()) {
            QFont f = m_font;
            f.setPixelSize(px(m_large ? 26 : 20));
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(m_c.fg);
            const int h1 = QFontMetrics(f).height();
            p.drawText(QRectF(r.left(), r.top(), r.width(), h1), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetrics(f).elidedText(m_card.value, Qt::ElideRight, int(r.width())));
            QFont d = m_font;
            d.setPixelSize(px(m_large ? 13 : 11));
            p.setFont(d);
            p.setPen(m_c.muted);
            const int h2 = QFontMetrics(d).height();
            p.drawText(QRectF(r.left(), r.top() + h1, r.width(), h2), Qt::AlignLeft | Qt::AlignVCenter,
                       QFontMetrics(d).elidedText(m_card.detail, Qt::ElideRight, int(r.width())));
            r.setTop(r.top() + h1 + h2 + (m_large ? 14 : 8));
        }
        if (r.height() >= 20) {
            if (m_style == QLatin1String("bars") || m_style == QLatin1String("line") || m_style == QLatin1String("area")) drawSeries(r);
            else if (m_style == QLatin1String("hbars")) drawHBars(r);
            else if (m_style == QLatin1String("donut")) drawDonut(r);
            else if (m_style == QLatin1String("calendar")) drawCalendar(r);
            else drawTable(r);   // table, list
        }
        p.restore();
        return m_marks;
    }

private:
    QColor series(int i) const
    {
        const char* const* palette = m_c.dark ? kDark : kLight;
        return QColor(QString::fromLatin1(palette[qBound(0, i, 7)]));
    }

    QString valueText(double v) const
    {
        const QString n = std::abs(v - std::round(v)) < 0.05 ? QLocale().toString(qint64(std::llround(v))) : QLocale().toString(v, 'f', 1);
        return m_card.unit.isEmpty() ? n : n + QLatin1Char(' ') + m_card.unit;
    }

    QString dayText(const QString& iso) const
    {
        const QDate d = QDate::fromString(iso, Qt::ISODate);
        return d.isValid() ? QLocale().toString(d, QStringLiteral("ddd d MMM yyyy")) : iso;
    }

    void nothing(const QRectF& area)
    {
        p.setPen(m_c.muted);
        p.drawText(area, Qt::AlignLeft | Qt::AlignTop, T("Nothing yet."));
    }

    void drawNumber(const QRectF& r)
    {
        QFont f = m_font;
        f.setPixelSize(px(m_large ? 44 : 30));
        f.setWeight(QFont::DemiBold);
        QFont d = m_font;
        d.setPixelSize(px(m_large ? 15 : 12));
        const int h1 = QFontMetrics(f).height(), h2 = QFontMetrics(d).height();
        const qreal top = r.top() + qMax(0.0, (r.height() - h1 - h2 - 4) / 2);
        p.setFont(f);
        p.setPen(m_c.fg);
        p.drawText(QRectF(r.left(), top, r.width(), h1), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(f).elidedText(m_card.value.isEmpty() ? QStringLiteral("–") : m_card.value, Qt::ElideRight, int(r.width())));
        p.setFont(d);
        p.setPen(m_c.muted);
        p.drawText(QRectF(r.left(), top + h1 + 4, r.width(), h2 * 2), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_card.detail);
    }

    void drawSeries(const QRectF& area)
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
        QFont small = m_font;
        small.setPixelSize(px(m_large ? 12 : 10));
        p.setFont(small);
        const QFontMetrics fm(small);
        // Room for the axis: the scale's values on the left (large only: the widest of them), the first and last day
        // below.
        qreal left = 0;
        if (m_large)
            for (int i = 0; i <= lines; ++i) left = qMax<qreal>(left, fm.horizontalAdvance(valueText(top * i / lines)) + 10);
        const QRectF plot(area.left() + left, area.top() + 4, area.width() - left, area.height() - fm.height() - 8);
        // The grid: faint lines (and their values when large).
        p.setPen(QPen(m_c.line, 1));
        for (int i = 0; i <= lines; ++i) {
            const qreal y = plot.bottom() - plot.height() * i / lines;
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            if (m_large) {
                p.setPen(m_c.muted);
                p.drawText(QRectF(area.left(), y - fm.height() / 2.0, left - 6, fm.height()), Qt::AlignRight | Qt::AlignVCenter, valueText(top * i / lines));
                p.setPen(QPen(m_c.line, 1));
            }
        }
        // The first and last day (and the middle one when large) under the plot.
        p.setPen(m_c.muted);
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
            m_marks << ChartMark{QRectF(plot.left() + step * i, plot.top(), qMax(step, 1.0), plot.height()),
                                 QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(v[i]))};
        const QColor ink = m_c.accent;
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
            // The crosshair and the point under it, ringed in what is behind it.
            p.setPen(QPen(m_c.muted, 1, Qt::DashLine));
            p.drawLine(QPointF(line[m_hover].x(), plot.top()), QPointF(line[m_hover].x(), plot.bottom()));
            p.setPen(QPen(m_c.behind, 2));
            p.setBrush(ink);
            p.drawEllipse(line[m_hover], 4.5, 4.5);
        }
    }

    void drawHBars(const QRectF& area)
    {
        const int n = int(m_card.values.size());
        if (n == 0) return nothing(area);
        QFont small = m_font;
        small.setPixelSize(px(m_large ? 13 : 11));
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
            p.setPen(m_c.fg);
            p.drawText(QRectF(area.left(), y, labelW, row), Qt::AlignLeft | Qt::AlignVCenter, fm.elidedText(m_card.labels.value(i), Qt::ElideRight, int(labelW)));
            const qreal w = top > 0 ? (barRight - barLeft) * m_card.values[i] / top : 0;
            const QRectF bar(barLeft, y + row * 0.22, qMax(w, m_card.values[i] > 0 ? 2.0 : 0.0), row * 0.56);
            QColor c = m_c.accent;
            if (m_hover >= 0 && m_hover != i) c.setAlphaF(0.55);
            if (bar.width() > 0) p.fillPath(roundedEnd(bar, 4), c);
            p.setPen(m_c.muted);
            p.drawText(QRectF(bar.right() + 6, y, valueW + 4, row), Qt::AlignLeft | Qt::AlignVCenter, valueText(m_card.values[i]));
            m_marks << ChartMark{QRectF(area.left(), y, area.width(), row), QStringLiteral("%1: %2").arg(m_card.labels.value(i), valueText(m_card.values[i]))};
        }
        if (shown < n) {
            p.setPen(m_c.muted);
            p.drawText(QRectF(area.left(), area.top() + row * shown, area.width(), row), Qt::AlignLeft | Qt::AlignVCenter,
                       T("and %1 more (open the card)").arg(n - shown));
        }
    }

    void drawDonut(const QRectF& area)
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
            l << T("Other");
            v << other;
            labels = l;
            values = v;
        }
        double total = 0;
        for (double x : values) total += x;
        if (total <= 0) return nothing(area);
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
            if (values.size() > 1) p.setPen(QPen(m_c.behind, 2));   // a gap between the parts
            else p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawPath(path);
            start += span;
        }
        // The legend: a dot, the name and the share.
        QFont small = m_font;
        small.setPixelSize(px(m_large ? 13 : 11));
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
            p.setPen(m_c.fg);
            const QString text = QStringLiteral("%1  %2%").arg(labels.value(i)).arg(share);
            p.drawText(QRectF(lx + 14, y, area.right() - lx - 14, row), Qt::AlignLeft | Qt::AlignVCenter,
                       fm.elidedText(text, Qt::ElideMiddle, int(area.right() - lx - 14)));
            m_marks << ChartMark{QRectF(lx, y, area.right() - lx, row), QStringLiteral("%1: %2 (%3%)").arg(labels.value(i), valueText(values[i])).arg(share)};
        }
    }

    void drawTable(const QRectF& area)
    {
        QFont small = m_font;
        small.setPixelSize(px(m_large ? 13 : 11));
        p.setFont(small);
        const QFontMetrics fm(small);
        const qreal row = fm.height() + (m_large ? 8 : 4);
        QStringList head = m_card.columns;
        QList<QStringList> rows = m_card.rows;
        if (m_card.kind != Kind::List) {
            // A series or breakdown as a table: newest day first for a series.
            head = {m_card.kind == Kind::Series || m_card.kind == Kind::Calendar ? T("Day") : T("Part"), T("Value")};
            rows.clear();
            for (int i = 0; i < m_card.values.size(); ++i)
                rows << QStringList{m_card.kind == Kind::Breakdown ? m_card.labels.value(i) : dayText(m_card.labels.value(i)), valueText(m_card.values[i])};
            if (m_card.kind != Kind::Breakdown) std::reverse(rows.begin(), rows.end());
        }
        if (rows.isEmpty()) return nothing(area);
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
        auto drawRow = [&](const QStringList& cells, qreal y, bool heading) {
            qreal x = area.left();
            for (int c = 0; c < cols; ++c) {
                p.setPen(heading || c > 0 ? m_c.muted : m_c.fg);
                p.drawText(QRectF(x, y, widths[c] - 8, row), (c == 0 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter,
                           fm.elidedText(cells.value(c), Qt::ElideRight, int(widths[c] - 8)));
                x += widths[c];
            }
        };
        drawRow(head, area.top(), true);
        p.setPen(QPen(m_c.line, 1));
        p.drawLine(QPointF(area.left(), area.top() + row), QPointF(area.right(), area.top() + row));
        const int shown = qMin(int(rows.size()), qMax(0, int((area.height() - row - 4) / row)));
        for (int i = 0; i < shown; ++i) {
            const qreal y = area.top() + row * (i + 1) + 2;
            drawRow(rows[i], y, false);
            m_marks << ChartMark{QRectF(area.left(), y, area.width(), row), rows[i].join(QStringLiteral(" · "))};
        }
        if (shown < rows.size()) {
            p.setPen(m_c.muted);
            p.drawText(QRectF(area.left(), area.top() + row * (shown + 1) + 2, area.width(), row), Qt::AlignLeft | Qt::AlignVCenter,
                       T("and %1 more (open the card)").arg(rows.size() - shown));
        }
    }

    void drawCalendar(const QRectF& area)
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
            QColor c = m_c.accent;
            const double v = m_card.values[i];
            if (v <= 0) {
                c = m_c.line;
            } else {
                const double share = top > 0 ? v / top : 0;
                c.setAlphaF(share > 0.75 ? 1.0 : share > 0.5 ? 0.75 : share > 0.25 ? 0.5 : 0.3);
            }
            if (m_hover == i) c = m_c.fg;
            p.setPen(Qt::NoPen);
            p.setBrush(c);
            p.drawRoundedRect(r, qMin(2.0, cell / 4), qMin(2.0, cell / 4));
            m_marks << ChartMark{r.adjusted(-gap / 2, -gap / 2, gap / 2, gap / 2), QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(v))};
        }
    }

    // A text size, as large as the phone wants it; a large figure grows less (as Theme.qml's px).
    int px(int size) const { return qRound(size * (1 + (m_textScale - 1) * qMin(1.0, 18.0 / size))); }

    QPainter& p;
    const Card& m_card;
    QString m_style;
    ChartColors m_c;
    QFont m_font;
    bool m_large;
    int m_hover;
    double m_textScale;
    QList<ChartMark> m_marks;
};

}  // namespace

QList<ChartMark> paintCard(QPainter& p, const QRectF& r, const Card& card, const QString& style, const ChartColors& colors, const QFont& font,
                           bool large, int hover, double textScale)
{
    return Painter(p, card, resolveStyle(card, style), colors, font, large, hover, textScale).paint(r);
}

QString resolveStyle(const Card& card, const QString& chosen)
{
    const QStringList styles = stylesFor(card.kind);
    if (styles.contains(chosen)) return chosen;
    return styles.contains(card.style) ? card.style : styles.value(0);
}

QString styleName(const QString& style)
{
    static const QHash<QString, const char*> names{{QStringLiteral("number"), QT_TRANSLATE_NOOP("Dashboard", "Number")},
                                                    {QStringLiteral("bars"), QT_TRANSLATE_NOOP("Dashboard", "Bars")},
                                                    {QStringLiteral("line"), QT_TRANSLATE_NOOP("Dashboard", "Line")},
                                                    {QStringLiteral("area"), QT_TRANSLATE_NOOP("Dashboard", "Area")},
                                                    {QStringLiteral("table"), QT_TRANSLATE_NOOP("Dashboard", "Table")},
                                                    {QStringLiteral("hbars"), QT_TRANSLATE_NOOP("Dashboard", "Horizontal Bars")},
                                                    {QStringLiteral("donut"), QT_TRANSLATE_NOOP("Dashboard", "Donut")},
                                                    {QStringLiteral("list"), QT_TRANSLATE_NOOP("Dashboard", "List")},
                                                    {QStringLiteral("calendar"), QT_TRANSLATE_NOOP("Dashboard", "Calendar")}};
    return names.contains(style) ? T(names.value(style)) : style;
}

QStringList orderedIds(const QStringList& saved, const QStringList& all)
{
    QStringList ids;
    for (const QString& id : saved)
        if (all.contains(id) && !ids.contains(id)) ids << id;
    for (const QString& id : all)
        if (!ids.contains(id)) ids << id;   // cards added in a later version go at the end
    return ids;
}

QString pairValue(const QStringList& list, const QString& id)
{
    const QString key = id + QLatin1Char('=');
    for (const QString& s : list)
        if (s.startsWith(key)) return s.mid(key.size());
    return {};
}

void setPair(QStringList& list, const QString& id, const QString& value)
{
    const QString key = id + QLatin1Char('=');
    for (int i = int(list.size()) - 1; i >= 0; --i)
        if (list[i].startsWith(key)) list.removeAt(i);
    if (!value.isEmpty()) list << key + value;
}

QString chosenStyle(const Card& card, const QStringList& styles) { return resolveStyle(card, pairValue(styles, card.id)); }

bool chosenWide(const Card& card, const QStringList& wide)
{
    const QString v = pairValue(wide, card.id);
    return v.isEmpty() ? card.wide : v == QLatin1String("1");
}

Table tableOf(const Card& c)
{
    Table t;
    auto figure = [](double v) {
        return std::abs(v - std::round(v)) < 0.05 ? QLocale().toString(qint64(std::llround(v))) : QLocale().toString(v, 'f', 1);
    };
    const QString unit = c.unit.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(c.unit);
    switch (c.kind) {
    case Kind::List:
        t.columns = c.columns;
        t.rows = c.rows;
        t.numbers = false;
        break;
    case Kind::Number:
        t.columns = {T("Figure"), T("Value")};
        t.rows << QStringList{c.title, c.value};
        if (!c.detail.isEmpty()) t.rows << QStringList{QString(), c.detail};
        t.numbers = false;
        break;
    case Kind::Breakdown: {
        t.columns = {T("Part"), T("Value") + unit, QStringLiteral("%")};
        double total = 0;
        for (double v : c.values) total += v;
        for (int i = 0; i < c.values.size(); ++i)
            t.rows << QStringList{c.labels.value(i), figure(c.values[i]), total > 0 ? QStringLiteral("%1%").arg(qRound(100.0 * c.values[i] / total)) : QString()};
        break;
    }
    case Kind::Series:
    case Kind::Calendar:
        t.columns = {T("Day"), T("Value") + unit};
        for (int i = int(c.values.size()) - 1; i >= 0; --i) {
            const QDate d = QDate::fromString(c.labels.value(i), Qt::ISODate);
            t.rows << QStringList{d.isValid() ? QLocale().toString(d, QStringLiteral("ddd d MMM yyyy")) : c.labels.value(i), figure(c.values[i])};
        }
        break;
    }
    return t;
}

QVariantMap toVariant(const Card& c)
{
    QVariantList values, rows;
    for (double v : c.values) values << v;
    for (const QStringList& r : c.rows) rows << QVariant(r);
    return {{QStringLiteral("id"), c.id},         {QStringLiteral("group"), c.group},   {QStringLiteral("title"), c.title},
            {QStringLiteral("about"), c.about},   {QStringLiteral("kind"), kindName(c.kind)},
            {QStringLiteral("value"), c.value},   {QStringLiteral("detail"), c.detail}, {QStringLiteral("labels"), c.labels},
            {QStringLiteral("values"), values},   {QStringLiteral("unit"), c.unit},     {QStringLiteral("columns"), c.columns},
            {QStringLiteral("rows"), rows},       {QStringLiteral("wide"), c.wide},     {QStringLiteral("style"), c.style}};
}

Card fromVariant(const QVariantMap& m)
{
    Card c;
    c.id = m.value(QStringLiteral("id")).toString();
    c.group = m.value(QStringLiteral("group")).toString();
    c.title = m.value(QStringLiteral("title")).toString();
    c.about = m.value(QStringLiteral("about")).toString();
    const QString kind = m.value(QStringLiteral("kind")).toString();
    c.kind = kind == QLatin1String("series") ? Kind::Series
             : kind == QLatin1String("breakdown") ? Kind::Breakdown
             : kind == QLatin1String("list") ? Kind::List
             : kind == QLatin1String("calendar") ? Kind::Calendar
                                                 : Kind::Number;
    c.value = m.value(QStringLiteral("value")).toString();
    c.detail = m.value(QStringLiteral("detail")).toString();
    c.labels = m.value(QStringLiteral("labels")).toStringList();
    for (const QVariant& v : m.value(QStringLiteral("values")).toList()) c.values << v.toDouble();
    c.unit = m.value(QStringLiteral("unit")).toString();
    c.columns = m.value(QStringLiteral("columns")).toStringList();
    for (const QVariant& r : m.value(QStringLiteral("rows")).toList()) c.rows << r.toStringList();
    c.wide = m.value(QStringLiteral("wide")).toBool();
    c.style = m.value(QStringLiteral("style")).toString();
    return c;
}

}  // namespace core::stats
