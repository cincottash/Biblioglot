#include "DashboardChart.h"

#include <QCoreApplication>
#include <QDate>
#include <QFont>
#include <QFontMetricsF>
#include <QHash>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>

namespace core::stats {

namespace {

QString T(const char* s) { return QCoreApplication::translate("Dashboard", s); }

// A minute counts once it is over, in every figure (duration() too).
int wholeMinutes(double v) { return int(std::floor(qMax(0.0, v) + 1e-6)); }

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

// A bar with a rounded data end and a square foot on the baseline.
QPainterPath roundedTop(const QRectF& r, qreal radius)
{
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

// A line through the points without a corner, never above or below them.
QPainterPath smooth(const QList<QPointF>& points)
{
    QPainterPath path;
    if (points.isEmpty()) return path;
    path.moveTo(points.first());
    for (int i = 1; i < points.size(); ++i) {
        const QPointF a = points[i - 1], b = points[i];
        const double c = (b.x() - a.x()) / 2;
        path.cubicTo(QPointF(a.x() + c, a.y()), QPointF(b.x() - c, b.y()), b);
    }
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

enum class Face { Regular, Bold, Heavy, Serif, SerifBold };

class Tile {
public:
    // Without a painter it only measures.
    Tile(QPainter* p, const Card& card, const QString& style, const Look& look, const TileOptions& o)
        : p(p), m_card(card), m_style(style), m_o(o), m_c(tileColors(topicOf(card), look)), ph(o.phone)
    {
        m_fact = style == QLatin1String("fact") || style == QLatin1String("factRow");
        m_pad = m_fact ? (ph ? 16 : 20) : ph ? 20 : 26;
        // On a card without a color of its own the time read is still drawn in the color of time.
        const QString topic = topicOf(card);
        m_plain = topic == QLatin1String("plain") || topic == QLatin1String("books");
        m_mark = m_plain ? strongOn(QStringLiteral("time"), m_c) : m_c.strong;
    }

    QList<ChartMark> marks;

    // Draws into `r`, or measures at its width; the height needed.
    double run(const QRectF& r)
    {
        if (p) {
            p->setRenderHint(QPainter::Antialiasing);
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            QPainterPath ground;
            const double radius = m_fact ? 20 : tileRadius(ph);
            ground.addRoundedRect(r, radius, radius);
            p->fillPath(ground, m_o.hovered && !m_o.large ? mix(m_c.ground, m_c.text, 0.045) : m_c.ground);
        }
        const QRectF in = r.adjusted(m_pad, m_pad, -m_pad, -m_pad);
        return content(in) + 2 * m_pad;
    }

private:
    double content(const QRectF& in)
    {
        static const QHash<QString, double (Tile::*)(const QRectF&)> own{
            {QStringLiteral("rings"), &Tile::rings},   {QStringLiteral("week"), &Tile::week},         {QStringLiteral("flame"), &Tile::flame},
            {QStringLiteral("covers"), &Tile::covers}, {QStringLiteral("trend"), &Tile::trend},       {QStringLiteral("word"), &Tile::word},
            {QStringLiteral("month"), &Tile::month},   {QStringLiteral("clock"), &Tile::clock},       {QStringLiteral("practice"), &Tile::practice},
            {QStringLiteral("quote"), &Tile::quote},   {QStringLiteral("calendar"), &Tile::calendar}, {QStringLiteral("number"), &Tile::number},
            {QStringLiteral("fact"), &Tile::fact},     {QStringLiteral("factRow"), &Tile::fact}};
        if (const auto it = own.constFind(m_style); it != own.cend()) return (this->**it)(in);
        return chart(in);
    }

    // ---------------------------------------------------------------- text

    double px(double size) const { return size * (1 + (m_o.textScale - 1) * qMin(1.0, 18.0 / size)); }

    QFont font(Face face, double size, double spacing = 0) const
    {
        QFont f(face == Face::Serif || face == Face::SerifBold ? QStringLiteral("Literata") : figureFont(face == Face::Heavy));
        f.setPixelSize(qMax(6, qRound(size)));
        f.setWeight(face == Face::Bold || face == Face::SerifBold ? QFont::Bold : QFont::Normal);
        f.setHintingPreference(QFont::PreferNoHinting);
        if (spacing != 0) f.setLetterSpacing(QFont::AbsoluteSpacing, size * spacing);
        return f;
    }
    static double advance(const QFont& f, const QString& s) { return QFontMetricsF(f).horizontalAdvance(s); }
    static double height(const QFont& f) { return std::ceil(QFontMetricsF(f).height()); }

    // One line from `y` down, cut short when it is too long; its height.
    double line(const QString& s, const QFont& f, const QColor& c, double x, double y, double w, Qt::Alignment a = Qt::AlignLeft)
    {
        const double h = height(f);
        if (p && w > 4) {
            p->setFont(f);
            p->setPen(c);
            p->drawText(QRectF(x, y, w, h), int(a | Qt::AlignVCenter) | Qt::TextSingleLine, QFontMetricsF(f).elidedText(s, Qt::ElideRight, w + 0.5));
        }
        return h;
    }

    // Up to `most` lines, the last one cut short when there is more; their height.
    double lines(const QString& s, const QFont& f, const QColor& c, double x, double y, double w, int most, double leading = 1.0, Qt::Alignment a = Qt::AlignLeft)
    {
        if (s.isEmpty() || w < 10) return 0;
        QTextLayout layout(s, f);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        QStringList out;
        while (true) {
            QTextLine l = layout.createLine();
            if (!l.isValid()) break;
            l.setLineWidth(w);
            if (out.size() == most - 1) {
                out << QFontMetricsF(f).elidedText(s.mid(l.textStart()), Qt::ElideRight, w);
                break;
            }
            out << s.mid(l.textStart(), l.textLength()).trimmed();
        }
        layout.endLayout();
        const double step = height(f) * leading;
        for (int i = 0; i < out.size(); ++i) line(out[i], f, c, x, y + i * step + (step - height(f)) / 2, w, a);
        return step * double(out.size());
    }

    // How many lines the words take.
    static int lineCount(const QString& s, const QFont& f, double w)
    {
        QTextLayout layout(s, f);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine l = layout.createLine(); l.isValid(); l = layout.createLine()) l.setLineWidth(w);
        layout.endLayout();
        return layout.lineCount();
    }

    // What a card says under its figure ("27 days with reading · in the last 30 days"), in the lines there are: its parts
    // under each other when they don't fit in one, and without the last ones when they still don't.
    static QString fitted(const QString& s, const QFont& f, double w, int most)
    {
        if (advance(f, s) <= w) return s;
        const QString dot = QStringLiteral(" · ");
        QStringList parts = s.split(dot);
        while (parts.size() > 1) {
            const QString one = parts.join(most > 1 ? QString(QChar(QChar::LineSeparator)) : dot);
            if (most > 1 ? lineCount(one, f, w) <= most : advance(f, one) <= w) return one;
            parts.removeLast();
        }
        return parts.first();
    }

    // The heading: a line icon and the card's name in its color; a note at the right. Where it ends.
    double heading(const QRectF& in, const QString& note = {}, const QColor& noteColor = {}, bool strongNote = false)
    {
        if (m_o.large) return in.top();
        const QString icon = iconOf(m_card);
        QFont f = font(Face::Bold, px(15));
        const QFont nf = font(strongNote ? Face::Bold : Face::Regular, px(strongNote ? 15 : 14));
        const double h = qMax(height(f), 20.0);
        double x = in.left();
        if (!icon.isEmpty()) x += 28;
        QString name = m_card.heading.isEmpty() ? m_card.title : m_card.heading;
        double room = in.right() - x;
        const double noteW = note.isEmpty() ? 0 : advance(nf, note);
        if (!m_card.brief.isEmpty() && advance(f, name) > room) name = m_card.brief;
        // A name too long for a narrow card: a little smaller, or on two lines, or in the icon's place; not cut.
        if (const QFont smaller = font(Face::Bold, px(15) * 0.9); advance(f, name) > room && advance(smaller, name) <= room) f = smaller;
        const QStringList words = name.split(QLatin1Char(' '));
        const bool crowded = advance(f, name) > room && (lineCount(name, f, room) > 2 || std::any_of(words.cbegin(), words.cend(), [&](const QString& w) { return advance(f, w) > room; }));
        if (crowded) {
            x = in.left();
            room = in.width();
        } else if (p && !icon.isEmpty()) {
            stroke(iconPath(icon), QRectF(in.left(), in.top() + (h - 20) / 2, 20, 20), m_c.strong, 2);
        }
        const bool beside = noteW > 0 && advance(f, name) + 16 + noteW <= room;
        double end = in.top() + h;
        if (advance(f, name) > room) end = qMax(end, in.top() + (h - height(f)) / 2 + lines(name, f, m_c.strong, x, in.top() + (h - height(f)) / 2, room, 2));
        else line(name, f, m_c.strong, x, in.top() + (h - height(f)) / 2, beside ? room - noteW - 12 : room);
        if (beside) line(note, nf, noteColor, in.right() - noteW - 1, in.top() + (h - height(nf)) / 2, noteW + 2, Qt::AlignRight);
        if (noteW > 0 && !beside) return end + 6 + lines(note, nf, noteColor, in.left(), end + 6, in.width(), 2);
        return end;
    }

    void stroke(const QPainterPath& shape, const QRectF& r, const QColor& c, double width)
    {
        p->save();
        p->translate(r.topLeft());
        p->scale(r.width() / 24, r.height() / 24);
        p->setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(shape);
        p->restore();
    }

    // A large figure, its units small beside it ("3 h 45 min"); made smaller until it fits. Its height; `end`: where it
    // ends (for words beside it).
    double figure(const QString& value, double size, double x, double y, double w, const QColor& c, double unit = 0.38, double* end = nullptr, QColor units = {})
    {
        if (!units.isValid()) units = c;
        struct Piece {
            QString text;
            bool big;
        };
        QList<Piece> pieces;
        const QString v = value.isEmpty() ? QStringLiteral("–") : value;
        const bool counted = v.at(0).isDigit() || v.at(0) == QChar(0x2013);
        if (!counted) {
            pieces << Piece{v, true};
            size *= 0.72;   // a name ("Monday") in a figure's place
        } else {
            for (const QChar ch : v) {
                const bool big = ch.isDigit() || ch == QChar(0x2013) || ch == QLatin1Char('%') || ch == QLatin1Char(':') ||
                                 (!pieces.isEmpty() && pieces.last().big && (ch == QLatin1Char('.') || ch == QLatin1Char(',') || ch == QChar(0xA0) || ch == QChar(0x202F)));
                if (pieces.isEmpty() || pieces.last().big != big) pieces << Piece{QString(), big};
                pieces.last().text += ch;
            }
            for (Piece& t : pieces) t.text = t.text.trimmed();
        }
        // The room before a piece: a word ("7 highlights") stands farther from its number than "min" or "h".
        auto before = [&](int i, double s) { return i == 0 ? 0.0 : s * (pieces[i].big || pieces[i].text.size() > 3 ? 0.18 : 0.07); };
        auto width = [&](double s) {
            double sum = 0;
            for (int i = 0; i < pieces.size(); ++i) {
                if (pieces[i].text.isEmpty()) continue;
                sum += advance(font(pieces[i].big ? Face::Heavy : Face::Bold, pieces[i].big ? s : qMax(11.0, s * unit), pieces[i].big ? -0.035 : 0), pieces[i].text);
                sum += before(i, s);
            }
            return sum;
        };
        while (size > 13 && width(size) > w) size *= 0.95;
        if (p) {
            const double base = y + size * 0.90;
            for (int i = 0; i < pieces.size(); ++i) {
                if (pieces[i].text.isEmpty()) continue;
                const QFont f = font(pieces[i].big ? Face::Heavy : Face::Bold, pieces[i].big ? size : qMax(11.0, size * unit), pieces[i].big ? -0.035 : 0);
                x += before(i, size);
                p->setFont(f);
                p->setPen(pieces[i].big ? c : units);
                p->drawText(QPointF(x, base), pieces[i].text);
                x += advance(f, pieces[i].text);
            }
        } else {
            x += width(size);
        }
        if (end) *end = x;
        return std::ceil(size * 1.12);
    }

    // ---------------------------------------------------------------- marks

    void mark(const QRectF& r, const QString& text, const QPainterPath& shape = {}) { marks << ChartMark{r, text, shape}; }
    bool faded(int i) const { return m_o.hover >= 0 && m_o.hover != i; }

    int whole(double v) const { return m_card.unit == T("min") ? wholeMinutes(v) : qRound(v); }

    QString valueText(double v) const { return figureText(v, m_card.unit); }
    // The figure at a bar's end: the card says what it counts.
    QString barText(double v) const { return figureText(v, m_card.unit == T("min") || m_card.unit == QLatin1String("%") ? m_card.unit : QString()); }
    // What the mark of the i-th value says.
    QString tip(int i) const
    {
        if (m_card.tips.size() == m_card.values.size()) return m_card.tips[i];
        return QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(m_card.values.value(i)));
    }
    static QString dayText(const QString& iso)
    {
        const QDate d = QDate::fromString(iso, Qt::ISODate);
        return d.isValid() ? QLocale().toString(d, QStringLiteral("ddd d MMM yyyy")) : iso;
    }
    static QDate dayOf(const QString& iso) { return QDate::fromString(iso, Qt::ISODate); }
    static QColor alpha(QColor c, double a)
    {
        c.setAlphaF(float(c.alphaF() * a));
        return c;
    }

    // One ring: the track, and how far it is filled.
    void ring(const QRectF& r, double width, double share, const QColor& c, const QColor& track)
    {
        if (!p) return;
        const QRectF at = r.adjusted(width / 2, width / 2, -width / 2, -width / 2);
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(track, width));
        p->drawEllipse(at);
        if (share <= 0) return;
        p->setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap));
        if (share >= 1) p->drawEllipse(at);
        else p->drawArc(at, 90 * 16, -qMax(1, qRound(share * 360 * 16)));
    }

    double nothing(double x, double y, double w) { return lines(T("Nothing yet."), font(Face::Regular, px(14)), m_c.dim, x, y, w, 2); }

    // ---------------------------------------------------------------- the pictures

    // Today beside a usual day: three rings, and their figures.
    double rings(const QRectF& in)
    {
        double y = heading(in, m_card.note, m_c.dim) + (m_o.large ? 0 : ph ? 16 : 22);
        const QFont name = font(Face::Regular, px(14)), of = font(Face::Regular, px(14));
        const double size = px(ph ? 24 : 28), row = height(name) + std::ceil(size * 1.12), gap = ph ? 12 : 16;
        const int n = int(m_card.parts.size());
        auto beside = [&](const Part& t) {
            const QString goal = t.goal > 0 ? QStringLiteral(" / %1").arg(QLocale().toString(qRound(t.goal))) : QString();
            return ph && t.goal > 0 ? goal : goal + QLatin1Char(' ') + t.unit;
        };
        double legend = 0;
        for (const Part& t : m_card.parts)
            legend = qMax(legend, qMax(19 + advance(name, t.label), advance(font(Face::Heavy, size, -0.035), QLocale().toString(qRound(t.value))) + advance(of, beside(t)) + 4));
        const double between = ph ? 20 : 34;
        const double side = qMax(96.0, qMin(ph ? 168.0 : 214.0, in.width() - legend - between));
        const double need = qMax(side, n * row + (n - 1) * gap);
        if (!p) return y - in.top() + need;
        y += qMax(0.0, (in.bottom() - y - need) / 2);
        const double width = side * 0.1075, step = width + side * 0.0187;
        const QRectF at(in.left(), y + (need - side) / 2, side, side);
        double ly = y + (need - (n * row + (n - 1) * gap)) / 2;
        const double lx = in.left() + side + between;
        for (int i = 0; i < n; ++i) {
            const Part& t = m_card.parts[i];
            const QColor c = readableOn(t.color.isValid() ? t.color : m_c.strong, m_c.ground, 3);
            const double share = t.goal > 0 ? t.value / t.goal : t.value > 0 ? 1 : 0;
            ring(at.adjusted(i * step, i * step, -i * step, -i * step), width, qMin(1.0, share), alpha(c, faded(i) ? 0.45 : 1), mix(m_c.ground, c, 0.2));
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawEllipse(QRectF(lx, ly + (height(name) - 11) / 2, 11, 11));
            line(t.label, name, m_c.soft, lx + 19, ly, in.right() - lx - 19);
            double end = 0;
            const double fy = ly + height(name);
            figure(QLocale().toString(qRound(t.value)), size, lx, fy, in.right() - lx, m_c.text, 0.38, &end);
            p->setFont(of);
            p->setPen(m_c.dim);
            p->drawText(QPointF(end + 2, fy + size * 0.90), beside(t));
            mark(QRectF(lx, ly, in.right() - lx, row), t.goal > 0 ? T("%1: %2 of %3 %4").arg(t.label, QLocale().toString(qRound(t.value)), QLocale().toString(qRound(t.goal)), t.unit)
                                                                  : QStringLiteral("%1: %2 %3").arg(t.label, QLocale().toString(qRound(t.value)), t.unit));
            ly += row + gap;
        }
        return 0;
    }

    double week(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 8);
        y += figure(m_card.value, px(36), in.left(), y, in.width(), m_c.text, 0.5, nullptr, m_c.dim) + 14;
        if (!p) return y - in.top() + (ph ? 150 : 168);
        const QFont day = font(Face::Regular, px(13)), bold = font(Face::Bold, px(13));
        const double foot = height(day) + 8, top = height(bold) + 6;
        const QRectF plot(in.left(), y + top, in.width(), in.bottom() - y - top - foot);
        const int n = int(m_card.values.size());
        if (n == 0 || plot.height() < 10) return 0;
        const double most = qMax(1.0, *std::max_element(m_card.values.cbegin(), m_card.values.cend())), step = plot.width() / n, w = qMin(m_o.large ? 56.0 : ph ? 30.0 : 32.0, step * 0.72);
        for (int i = 0; i < n; ++i) {
            const double v = m_card.values[i], x = plot.left() + step * i + (step - w) / 2;
            const double h = v > 0 ? qMax(4.0, plot.height() * v / most) : 4;
            const bool now = i == n - 1;
            const QRectF bar(x, plot.bottom() - h, w, h);
            p->fillPath(roundedTop(bar, qMin(10.0, h / 2 + 2)), v > 0 ? alpha(m_mark, m_o.hover == i || now ? 1 : 0.55) : m_c.track);
            if (whole(v) > 0) line(QLocale().toString(whole(v)), bold, m_c.text, x - step / 2, bar.top() - top + 1, w + step, Qt::AlignHCenter);
            const QDate d = dayOf(m_card.labels.value(i));
            line(QLocale().dayName(d.isValid() ? d.dayOfWeek() : i + 1, QLocale::ShortFormat), now ? bold : day, now ? m_c.text : m_c.dim, plot.left() + step * i, plot.bottom() + 8, step,
                 Qt::AlignHCenter);
            mark(QRectF(plot.left() + step * i, plot.top() - top, step, plot.height() + top + foot), QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(v)));
        }
        return 0;
    }

    double flame(const QRectF& in)
    {
        const bool side = ph || in.width() < 170;   // the flame first, the figure beside it
        const double fire = m_o.large ? 118 : side ? 84 : qMin(118.0, in.width() * 0.5), size = px(side ? 60 : 76);
        const QFont words = font(Face::Bold, px(side ? 16 : 17)), day = font(Face::Bold, px(13));
        const bool lit = m_card.value != QLatin1String("0");
        const double x = side ? in.left() + fire + 14 : in.left(), room = side ? in.right() - x : in.width() - fire - 8;
        const double top = side ? in.top() + qMax(0.0, (fire - size * 1.12 - height(words) - 2) / 2) : in.top() - 2;
        double y = top + figure(m_card.value, size, x, top, room, m_c.text) + 2;
        y += lines(m_card.lead, words, m_c.text, x, y, room, 2);
        const double head = qMax(y, in.top() + fire) - in.top();
        const int n = int(m_card.values.size());
        const double dot = ph ? 30 : 26, foot = n ? dot + 6 + height(day) : 0;
        if (!p) return head + (n ? 20 + foot : 0);
        const QRectF at(side ? in.left() : in.right() - fire + fire * 0.12, in.top() - fire * 0.03, fire, fire);
        p->save();
        p->translate(at.topLeft());
        p->scale(at.width() / 48, at.height() / 48);
        p->setOpacity(p->opacity() * (lit ? 1 : 0.4));
        static const QPainterPath outer = svgPath(QStringLiteral("M25.5 3c1.5 7.5 13 12.5 13 25A14.5 15.5 0 0 1 24 44.5 14.5 15.5 0 0 1 9.5 28.5c0-6 3-9.8 5.7-13.5.5 3.2 1.8 5 3.8 6C18.6 14.5 21 7.5 25.5 3z")),
                                  inner = svgPath(QStringLiteral("M24.8 21.5c.6 4.3 6.4 6.3 6.4 12.6A7.2 7.6 0 0 1 24 41.8a7.2 7.6 0 0 1-7.2-7.7c0-4 2.5-5.7 4-8.3.6 1.5 1.3 2.3 2.4 2.8-.2-2.7.3-5.1 1.6-7.1z"));
        p->fillPath(outer, QColor(0xFF, 0xB1, 0x4A));
        p->fillPath(inner, QColor(0xFF, 0xE9, 0xB0));
        p->restore();
        const double step = (in.width() - dot) / qMax(1, n - 1), dy = in.bottom() - foot;
        for (int i = 0; i < n; ++i) {
            const QRectF c(in.left() + step * i, dy, dot, dot);
            const bool on = m_card.values[i] > 0;
            p->setPen(on ? QPen(Qt::NoPen) : QPen(alpha(Qt::white, 0.55), 2));
            p->setBrush(on ? QBrush(Qt::white) : QBrush(Qt::NoBrush));
            p->drawEllipse(on ? c : c.adjusted(1, 1, -1, -1));
            if (on) stroke(iconPath(QStringLiteral("check")), c.adjusted(dot * 0.19, dot * 0.19, -dot * 0.19, -dot * 0.19), m_c.ground, 3);
            const QDate d = dayOf(m_card.labels.value(i));
            line(d.isValid() ? QLocale().dayName(d.dayOfWeek(), QLocale::NarrowFormat).left(1).toUpper() : QString(), day, m_c.text, c.left() - 10, dy + dot + 6, dot + 20, Qt::AlignHCenter);
            mark(c.adjusted(-4, -4, 4, foot - dot + 4), QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), on ? T("read or practiced") : T("nothing")));
        }
        return 0;
    }

    void cover(const Part& book, const QRectF& at, double turned)
    {
        p->save();
        p->translate(at.center());
        p->rotate(turned);
        const QRectF r(-at.width() / 2, -at.height() / 2, at.width(), at.height());
        const double radius = qMax(3.0, at.width() * 0.06);
        for (int i = 5; i > 0; --i) {   // a soft shadow
            QPainterPath s;
            s.addRoundedRect(r.adjusted(-i, -i + 4, i, i + 5), radius + i, radius + i);
            p->fillPath(s, QColor(0, 0, 0, m_c.dark ? 22 : 11));
        }
        QPainterPath shape;
        shape.addRoundedRect(r, radius, radius);
        if (!book.picture.isNull()) {
            // The cover fills its place; what doesn't fit is cut off at the edges.
            const QSizeF whole = book.picture.size();
            QSizeF part = r.size();
            part.scale(whole, Qt::KeepAspectRatio);
            p->save();
            p->setClipPath(shape, Qt::IntersectClip);
            p->drawImage(r, book.picture, QRectF((whole.width() - part.width()) / 2, (whole.height() - part.height()) / 2, part.width(), part.height()));
            p->restore();
        } else {
            const QColor c = book.color.isValid() ? book.color : coverColor(QImage(), book.label);
            p->fillPath(shape, c);
            QPainterPath spine;
            spine.addRect(QRectF(r.left(), r.top(), r.width() * 0.045, r.height()));
            p->fillPath(spine.intersected(shape), QColor(0, 0, 0, 56));
            double size = r.width() * 0.19;
            const double room = r.width() * 0.80;
            for (const QString& word : book.label.split(QLatin1Char(' ')))
                while (size > r.width() * 0.09 && advance(font(Face::SerifBold, size), word) > room) size *= 0.94;
            lines(book.label, font(Face::SerifBold, size), inkOn(c), r.left() + r.width() * 0.12, r.top() + r.width() * 0.10, room, 4);
        }
        p->restore();
    }

    // The book being read, the two before it behind it.
    double covers(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 18);
        if (m_card.parts.isEmpty()) return y - in.top() + lines(m_card.lead, font(Face::Regular, px(15)), m_c.soft, in.left(), y, in.width(), 3);
        const int n = qMin(3, int(m_card.parts.size()));
        double a = ph ? 92 : 138, b = ph ? 78 : 112;
        const double shrink = qBound(0.6, in.width() / (ph ? 303.0 : 440.0), 1.0);
        a *= shrink;
        b *= shrink;
        const double fan = n == 1 ? a : n == 2 ? a + b * 0.48 : a + b * 0.9, between = (ph ? 18 : 28) * shrink;
        const double x = in.left() + fan + between, room = in.right() - x;
        const Part& now = m_card.parts.first();
        double size = px(ph ? 26 : 34);
        const QStringList words = now.label.split(QLatin1Char(' '));
        auto longest = [&](double s) {
            double w = 0;
            for (const QString& word : words) w = qMax(w, advance(font(Face::SerifBold, s, -0.01), word));
            return w;
        };
        while (size > 17 && (longest(size) > room || (advance(font(Face::SerifBold, size, -0.01), now.label) > room * 1.85))) size *= 0.94;
        const QFont title = font(Face::SerifBold, size, -0.01), small = font(Face::Regular, px(14)), bold = font(Face::Bold, px(15));
        // Measured first, to stand in the middle beside the covers.
        QPainter* const painter = std::exchange(p, nullptr);
        const double titleH = lines(now.label, title, m_c.text, x, 0, room, 2, 0.95), whoH = lines(now.note, small, m_c.dim, x, 0, room, 2);
        p = painter;
        const double info = titleH + whoH + (ph ? 14 : 22) + 10 + 8 + height(bold) + (m_card.note.isEmpty() ? 0 : qMin(2, lineCount(m_card.note, small, room)) * height(small) + 1);
        const double need = qMax(a * 1.5 + 4, info);
        if (!p) return y - in.top() + need;
        y += qMax(0.0, (in.bottom() - y - need) / 2);
        const double bottom = y + need / 2 + a * 0.75;
        if (n > 2) cover(m_card.parts[2], QRectF(in.left() + fan - b, bottom - b * 1.5 - 4, b, b * 1.5), 9);
        if (n > 1) cover(m_card.parts[1], QRectF(in.left() + fan - b - (n > 2 ? b * 0.42 : 0), bottom - b * 1.5 - 2, b, b * 1.5), 4);
        cover(now, QRectF(in.left(), bottom - a * 1.5, a, a * 1.5), 0);
        for (int i = n - 1; i >= 0; --i)
            mark(i == 0 ? QRectF(in.left(), bottom - a * 1.5, a, a * 1.5) : QRectF(in.left() + a + (i - 1) * b * 0.45, bottom - b * 1.5, b * 0.45, b * 1.5),
                 QStringLiteral("%1: %2%").arg(m_card.parts[i].label).arg(qRound(m_card.parts[i].value * 100)));
        double iy = y + (need - info) / 2;
        iy += lines(now.label, title, m_c.text, x, iy, room, 2, 0.95);
        iy += lines(now.note, small, m_c.dim, x, iy, room, 2);
        iy += ph ? 14 : 22;
        const double wide = qMin(room, m_o.large ? 420.0 : 1000.0);
        p->setPen(Qt::NoPen);
        p->setBrush(m_c.track);
        p->drawRoundedRect(QRectF(x, iy, wide, 10), 5, 5);
        p->setBrush(m_mark);
        p->drawRoundedRect(QRectF(x, iy, qMax(10.0, wide * qMin(1.0, now.value)), 10), 5, 5);
        iy += 18;
        iy += line(QStringLiteral("%1%").arg(qRound(now.value * 100)), bold, m_c.text, x, iy, room) + 1;
        lines(m_card.note, small, m_c.dim, x, iy, room, 2);
        return 0;
    }

    double trend(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 12);
        y += figure(m_card.value, px(ph ? 44 : 52), in.left(), y, in.width(), m_c.text);
        y += lines(m_card.lead, font(Face::Regular, px(14)), m_c.soft, in.left(), y, in.width(), 2) + 14;
        if (!p) return y - in.top() + (ph ? 62 : 84);
        // Only the days with a figure; many of them together, a calm line.
        QList<QPair<QString, double>> days;
        for (int i = 0; i < m_card.values.size(); ++i)
            if (m_card.values[i] > 0) days << qMakePair(dayText(m_card.labels.value(i)), m_card.values[i]);
        const int most = m_o.large ? 60 : 14;
        while (days.size() > most) {
            QList<QPair<QString, double>> pairs;
            for (int i = 0; i < days.size(); i += 2)
                pairs << (i + 1 < days.size() ? qMakePair(days[i].first + QStringLiteral(" – ") + days[i + 1].first.section(QStringLiteral(" – "), -1), (days[i].second + days[i + 1].second) / 2) : days[i]);
            for (auto& d : pairs) d.first = d.first.section(QStringLiteral(" – "), 0, 0) + QStringLiteral(" – ") + d.first.section(QStringLiteral(" – "), -1);
            days = pairs;
        }
        const QRectF plot(in.left() + 5, y + 6, in.width() - 10, in.bottom() - y - 8);
        if (days.size() < 2 || plot.height() < 12) {
            if (plot.height() >= 12) {
                p->setPen(QPen(m_c.track, 3.5, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));
            }
            return 0;
        }
        double lo = days.first().second, hi = lo;
        for (const auto& d : std::as_const(days)) {
            lo = qMin(lo, d.second);
            hi = qMax(hi, d.second);
        }
        const double slack = qMax(hi * 0.06, hi - lo);   // a steady speed is a flat line, not a mountain
        lo = qMax(0.0, (hi + lo - slack) / 2);
        QList<QPointF> points;
        for (int i = 0; i < days.size(); ++i)
            points << QPointF(plot.left() + plot.width() * i / double(days.size() - 1), plot.bottom() - 8 - (plot.height() - 12) * (days[i].second - lo) / slack);
        const QPainterPath path = smooth(points);
        QPainterPath area = path;
        area.lineTo(points.last().x(), plot.bottom());
        area.lineTo(points.first().x(), plot.bottom());
        area.closeSubpath();
        p->fillPath(area, alpha(m_mark, 0.17));
        p->setPen(QPen(m_mark, 3.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->drawPath(path);
        const int dot = m_o.hover >= 0 && m_o.hover < points.size() ? m_o.hover : int(points.size()) - 1;
        p->setPen(QPen(m_c.ground, 3));
        p->setBrush(m_mark);
        p->drawEllipse(points[dot], 6, 6);
        const double step = plot.width() / double(days.size() - 1);
        for (int i = 0; i < days.size(); ++i)
            mark(QRectF(points[i].x() - step / 2, plot.top() - 6, step, plot.height() + 8), QStringLiteral("%1: %2").arg(days[i].first, valueText(std::round(days[i].second))));
        return 0;
    }

    double word(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : ph ? 16 : 24);
        if (m_card.lead.isEmpty()) return y - in.top() + lines(m_card.detail, font(Face::Regular, px(15)), m_c.soft, in.left(), y, in.width(), 3);
        double size = px(ph ? 38 : 44);
        while (size > 20 && advance(font(Face::SerifBold, size, -0.02), m_card.lead) > in.width()) size *= 0.95;
        const QFont big = font(Face::SerifBold, size, -0.02), meaning = font(Face::Regular, px(16)), small = font(Face::Regular, px(14));
        y += line(m_card.lead, big, m_c.text, in.left(), y - size * 0.12, in.width()) - size * 0.18;
        y += lines(m_card.note, meaning, m_c.soft, in.left(), y, in.width(), 2) + 4;
        y += lines(m_card.foot, small, m_c.dim, in.left(), y, in.width(), 2);
        if (!m_card.chips.isEmpty()) y = chips(m_card.chips, in, y + (ph ? 16 : 24));
        return y - in.top();
    }

    // Words in rounded frames, each with its number, one line after the other; where they end.
    double chips(const QStringList& list, const QRectF& in, double y)
    {
        const QFont f = font(Face::Serif, px(15)), n = font(Face::Bold, px(13));
        const double h = height(f) + 11;
        double x = in.left();
        for (int i = 0; i < list.size(); ++i) {
            const QString w = list[i].section(QLatin1Char('|'), 0, 0), number = list[i].section(QLatin1Char('|'), 1, 1), says = list[i].section(QLatin1Char('|'), 2);
            const double width = qMin(in.width(), 24 + advance(f, w) + (number.isEmpty() ? 0 : 6 + advance(n, number)));
            if (x > in.left() && x + width > in.right() + 0.5) {
                x = in.left();
                y += h + 8;
            }
            if (p && y + h > in.bottom() + 1) return y;   // no room for more
            if (p) {
                p->setPen(Qt::NoPen);
                p->setBrush(m_c.track);
                p->drawRoundedRect(QRectF(x, y, width, h), h / 2, h / 2);
                const double nw = number.isEmpty() ? 0 : advance(n, number) + 6;
                line(w, f, m_c.text, x + 12, y + (h - height(f)) / 2, width - 24 - nw + 1);
                if (nw > 0) line(number, n, m_c.strong, x + width - 12 - nw + 6, y + (h - height(n)) / 2, nw);
                if (!says.isEmpty()) mark(QRectF(x, y, width, h), QStringLiteral("%1: %2").arg(w, says));
            }
            x += width + 8;
        }
        return y + h;
    }

    // The parts' own colors, readable on the card and told apart from each other.
    QList<QColor> partColors() const
    {
        QList<QColor> colors;
        for (const Part& t : m_card.parts) colors << chipOn(t.color, m_c);
        if (m_card.id.startsWith(QLatin1String("notes."))) return colors;   // the highlights' own colors
        // Two covers of nearly one color: the later one is told apart by its lightness.
        for (int i = 1; i < colors.size(); ++i)
            for (int k = 0; k < i; ++k) {
                const Lch a = lchOf(colors[k]);
                Lch b = lchOf(colors[i]);
                const double turn = qDegreesToRadians(a.h - b.h), far = std::hypot(a.l - b.l, std::sqrt(qMax(0.0, a.c * a.c + b.c * b.c - 2 * a.c * b.c * std::cos(turn))));
                if (far >= 0.09) continue;
                b.l += (m_c.dark ? b.l < 0.62 : b.l < 0.5) ? 0.17 : -0.17;
                b.h += 40;
                b.c = qMax(b.c, 0.05);
                colors[i] = chipOn(fromLch(b), m_c);
            }
        return colors;
    }

    // The month, each day in the color of the book read.
    double month(const QRectF& in)
    {
        double y = heading(in);
        const QFont key = font(Face::Regular, px(13)), day = font(Face::Bold, px(12)), number = font(Face::Bold, px(ph ? 12 : 13)), minutes = font(Face::Bold, px(ph ? 12 : 14)),
                    quiet = font(Face::Regular, px(ph ? 12 : 13));
        const QList<QColor> colors = partColors();
        if (!m_card.parts.isEmpty()) {
            double x = in.left(), ly = y + (m_o.large ? 0 : 10);
            for (int i = 0; i < m_card.parts.size(); ++i) {
                const double w = qMin(in.width(), 19 + advance(key, m_card.parts[i].label));
                if (x > in.left() && x + w > in.right() + 0.5) {
                    x = in.left();
                    ly += height(key) + 5;
                }
                if (p) {
                    p->setPen(Qt::NoPen);
                    p->setBrush(colors[i]);
                    p->drawRoundedRect(QRectF(x, ly + (height(key) - 12) / 2, 12, 12), 4, 4);
                    line(m_card.parts[i].label, key, m_c.soft, x + 19, ly, w - 18);
                }
                x += w + 14;
            }
            y = ly + height(key);
        }
        y += 14;
        const double gap = ph ? 6 : 7, w = (in.width() - 6 * gap) / 7;
        const int lead = dayOf(m_card.labels.value(0)).isValid() ? dayOf(m_card.labels.value(0)).dayOfWeek() - 1 : 0, n = int(m_card.labels.size()), rows = (lead + n + 6) / 7;
        for (int d = 0; d < 7; ++d)
            line(QLocale().dayName(d + 1, ph || w < 34 ? QLocale::NarrowFormat : QLocale::ShortFormat), day, m_c.dim, in.left() + d * (w + gap), y, w, Qt::AlignHCenter);
        y += height(day) + 7;
        const double least = height(number) + height(minutes) + 13;
        if (!p) return y - in.top() + rows * qMax(least, qMin(w * 1.08, 64.0)) + (rows - 1) * gap;
        const double h = qBound(24.0, (in.bottom() - y - (rows - 1) * gap) / rows, qMax(least, m_o.large ? 78.0 : qMin(w * 1.25, 74.0))), radius = qMin(ph ? 9.0 : 12.0, h / 4);
        for (int i = 0; i < n; ++i) {
            const int slot = lead + i;
            const QRectF r(in.left() + (slot % 7) * (w + gap), y + (slot / 7) * (h + gap), w, h);
            const double v = m_card.values.value(i);
            const int owner = m_card.owners.value(i, -1);
            const bool read = v > 0 && owner >= 0, today = i == m_card.owners.size() - 1;   // (owners go up to today)
            const QColor c = read ? colors.value(owner) : m_c.empty, ink = read ? inkOn(c) : m_c.dim;
            p->setPen(Qt::NoPen);
            p->setBrush(m_o.hover == i ? mix(c, m_c.text, 0.18) : c);
            p->drawRoundedRect(r, radius, radius);
            const double sx = ph ? 6 : qMin(9.0, w * 0.14), sy = qMin(ph ? 4.0 : 6.0, h * 0.1);
            line(QString::number(i + 1), read ? number : quiet, ink, r.left() + sx, r.top() + sy, w - 2 * sx);
            if (read && h >= least - 4) line(QLocale().toString(qMax(1, wholeMinutes(v))), minutes, ink, r.left() + sx - 4, r.bottom() - sy - height(minutes), w - 2 * sx + 4, Qt::AlignRight);
            if (today) {
                p->setPen(QPen(m_mark, 2.5));
                p->setBrush(Qt::NoBrush);
                p->drawRoundedRect(r.adjusted(-3.2, -3.2, 3.2, 3.2), radius + 3, radius + 3);
            }
            mark(r, read ? QStringLiteral("%1: %2, %3").arg(dayText(m_card.labels.value(i)), valueText(qMax(1.0, v)), m_card.parts.value(owner).label)
                         : QStringLiteral("%1: %2").arg(dayText(m_card.labels.value(i)), valueText(0)));
        }
        return 0;
    }

    // The day's hours on a clock of 24.
    double clock(const QRectF& in)
    {
        const double top = heading(in) + (m_o.large ? 0 : 12);
        const QFont foot = font(Face::Bold, px(16));
        QPainter* const painter = std::exchange(p, nullptr);
        const double footH = lines(m_card.foot, foot, m_c.text, in.left(), 0, in.width(), 2);
        p = painter;
        const double most = m_o.large ? 520 : ph ? 230 : 340, wanted = qMin(in.width(), most);
        if (!p) return top - in.top() + qMin(wanted, 300.0) + 12 + footH;
        const double side = qMax(60.0, qMin(wanted, in.bottom() - top - footH - 10));
        const bool small = side < 190;   // no numbers around it; the picture fills the place they had
        const double unit = side / (small ? 214.0 : 250.0);
        const QPointF c(in.center().x(), top + (in.bottom() - footH - 10 - top) / 2);
        const double r0 = 50 * unit, r1 = 104 * unit;
        const double high = m_card.values.isEmpty() ? 0 : *std::max_element(m_card.values.cbegin(), m_card.values.cend());
        p->setBrush(Qt::NoBrush);
        p->setPen(QPen(alpha(m_mark, 0.25), 1));
        p->drawEllipse(c, r0 - 4 * unit, r0 - 4 * unit);
        auto wedge = [&](int h, double r) {
            const double from = h * 15 - 90 + 1.6, over = 11.8;
            const QRectF outer(c.x() - r, c.y() - r, 2 * r, 2 * r), inner(c.x() - r0, c.y() - r0, 2 * r0, 2 * r0);
            QPainterPath path;
            path.arcMoveTo(outer, -from);
            path.arcTo(outer, -from, -over);
            path.arcTo(inner, -from - over, over);
            path.closeSubpath();
            return path;
        };
        for (int h = 0; h < 24 && h < m_card.values.size(); ++h) {
            const double v = m_card.values[h];
            const double r = v > 0 && high > 0 ? r0 + qMax(6 * unit, (r1 - r0) * std::pow(v / high, 0.75)) : r0 + 4 * unit;
            const QColor k = alpha(m_mark, m_o.hover == h ? 1 : v > high * 0.55 ? 1 : v > 0 ? 0.5 : 0.17);
            const QPainterPath shape = wedge(h, r);
            p->fillPath(shape, k);
            if (k.alphaF() > 0.99) p->strokePath(shape, QPen(k, 2 * unit, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));   // rounder corners
            const QPainterPath whole = wedge(h, r1);
            mark(whole.boundingRect(), QStringLiteral("%1:00 – %2:00: %3").arg(h, 2, 10, QLatin1Char('0')).arg((h + 1) % 24, 2, 10, QLatin1Char('0')).arg(valueText(v)), whole);
        }
        if (!small) {
            const QFont hour = font(Face::Bold, qMin(px(14), 12.5 * unit + 1));
            const double far = 112 * unit, hh = height(hour);
            line(QStringLiteral("0"), hour, m_c.dim, c.x() - 20, c.y() - far - hh / 2, 40, Qt::AlignHCenter);
            line(QStringLiteral("12"), hour, m_c.dim, c.x() - 20, c.y() + far - hh / 2, 40, Qt::AlignHCenter);
            line(QStringLiteral("6"), hour, m_c.dim, c.x() + far - 12, c.y() - hh / 2, 24, Qt::AlignHCenter);
            line(QStringLiteral("18"), hour, m_c.dim, c.x() - far - 12, c.y() - hh / 2, 24, Qt::AlignHCenter);
        }
        if (!m_card.lead.isEmpty()) {
            stroke(iconPath(m_card.note), QRectF(c.x() - 13 * unit, c.y() - 28 * unit, 26 * unit, 26 * unit), m_mark, 2);
            double size = (small ? 19 : 17) * unit;
            while (size > 8 && advance(font(Face::Heavy, size, -0.01), m_card.lead) > 2 * r0 - 14 * unit) size *= 0.95;
            const QFont f = font(Face::Heavy, size, -0.01);
            line(m_card.lead, f, m_c.text, c.x() - r0, c.y() + 5 * unit, 2 * r0, Qt::AlignHCenter);
        }
        lines(m_card.foot, foot, m_c.text, in.left(), in.bottom() - footH, in.width(), 2, 1, Qt::AlignHCenter);
        return 0;
    }

    double practice(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 12), end = 0;
        const double size = px(ph ? 44 : 48);
        const QFont small = font(Face::Regular, px(15)), number = font(Face::Bold, px(17)), label = font(Face::Bold, px(ph ? 13 : 15));
        const double h = figure(m_card.value, size, in.left(), y, in.width(), m_c.text, 0.38, &end);
        if (end + 8 + advance(small, m_card.lead) <= in.right()) {
            if (p) {
                p->setFont(small);
                p->setPen(m_c.soft);
                p->drawText(QPointF(end + 8, y + size * 0.90), m_card.lead);
            }
            y += h;
        } else {
            y += h;
            y += lines(m_card.lead, small, m_c.soft, in.left(), y, in.width(), 2);
        }
        y += ph ? 16 : 18;
        const int n = int(m_card.parts.size());
        if (n == 0) return y - in.top();
        const double side = ph ? 76 : 78, gap = 16;
        // One under another, their words beside them; next to each other where the card is wide or low.
        const bool across = ph || in.width() >= 330;
        const double cell = in.width() / n, words = across ? cell - 8 : in.width() - side - 16;
        double under = 0;
        if (across) {
            QPainter* const painter = std::exchange(p, nullptr);
            for (const Part& t : m_card.parts) under = qMax(under, lines(t.label, label, m_c.soft, 0, 0, words, 2));
            p = painter;
        }
        const double need = across ? side + 8 + under : n * side + (n - 1) * gap;
        if (!p) return y - in.top() + need;
        y += qMax(0.0, (in.bottom() - y - need) / (across ? 2 : 4));
        for (int i = 0; i < n; ++i) {
            const Part& t = m_card.parts[i];
            const QRectF r(across ? in.left() + cell * i + (cell - side) / 2 : in.left(), across ? y : y + i * (side + gap), side, side);
            ring(r, 10, t.goal > 0 ? qMin(1.0, t.value / t.goal) : 0, alpha(m_c.strong, faded(i) ? 0.5 : 1), m_c.track);
            line(QLocale().toString(qRound(t.value)), number, m_c.text, r.left(), r.center().y() - height(number) / 2, side, Qt::AlignHCenter);
            if (across) lines(t.label, label, m_c.soft, in.left() + cell * i + 4, r.bottom() + 8, words, 2, 1, Qt::AlignHCenter);
            else {
                QPainter* const painter = std::exchange(p, nullptr);
                const double lh = lines(t.label, label, m_c.soft, 0, 0, words, 3);
                p = painter;
                lines(t.label, label, m_c.soft, r.right() + 16, r.center().y() - lh / 2, words, 3);
            }
            mark(across ? QRectF(in.left() + cell * i, r.top(), cell, need) : QRectF(in.left(), r.top(), in.width(), side), t.note);
        }
        return 0;
    }

    double quote(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 16);
        const QFont f = font(Face::Serif, px(ph ? 20 : 21)), number = font(Face::Bold, px(15));
        const double foot = m_card.parts.isEmpty() ? 0 : qMax(height(number), 16.0);
        if (m_card.lead.isEmpty() && !m_card.chips.isEmpty()) y = chips(m_card.chips, QRectF(in.left(), in.top(), in.width(), p ? in.height() - foot - 16 : 0), y);
        else if (m_card.lead.isEmpty()) y += lines(m_card.detail, font(Face::Regular, px(15)), m_c.soft, in.left(), y, in.width(), 3);
        else {
            const double leading = 1.12;
            const int most = p ? qMax(1, int((in.bottom() - foot - (foot > 0 ? 16 : 0) - y + 2) / (height(f) * leading))) : 4;
            y += lines(m_card.lead, f, m_c.text, in.left(), y, in.width(), most, leading);
        }
        if (foot <= 0) return y - in.top();
        y += 18;
        if (!p) return y - in.top() + foot;
        y = in.bottom() - foot;
        double x = in.left();
        for (int i = 0; i < m_card.parts.size(); ++i) {
            const Part& t = m_card.parts[i];
            const QString n = QLocale().toString(qRound(t.value));
            p->setPen(Qt::NoPen);
            p->setBrush(t.color);
            p->drawEllipse(QRectF(x, y + (foot - 16) / 2, 16, 16));
            const double w = 23 + advance(number, n);
            line(n, number, m_c.text, x + 23, y + (foot - height(number)) / 2, w);
            mark(QRectF(x - 4, y - 6, w + 8, foot + 12), QStringLiteral("%1: %2").arg(t.label, valueText(t.value)));
            x += w + 18;
        }
        return 0;
    }

    // The year's days in weeks, a stronger color for more.
    double calendar(const QRectF& in)
    {
        const int n = int(m_card.values.size());
        const QDate first = dayOf(m_card.labels.value(0));
        const int lead = first.isValid() ? first.dayOfWeek() - 1 : 0, all = (lead + n + 6) / 7;
        const double least = m_o.large ? 12 : 11.5;
        const int weeks = qBound(1, int(in.width() / least), qMax(1, all));   // on a phone, the last ones
        const double step = qMin((in.width() + 3) / weeks, m_o.large ? 44.0 : 24.0), cell = step * 0.82;
        const int skip = (all - weeks) * 7 - lead;   // the first day shown
        double total = 0;
        int days = 0;
        for (int i = qMax(0, skip); i < n; ++i) {
            total += m_card.values[i];
            if (m_card.values[i] >= 1) ++days;
        }
        Card named = m_card;
        if (weeks < all) named.heading = T("Last %1 Weeks").arg(weeks);
        const QString note = T(days == 1 ? "1 day with a book, %1 in all" : "%2 days with a book, %1 in all").arg(duration(int(std::round(total * 60)))).replace(QStringLiteral("%2"), QLocale().toString(days));
        std::swap(m_card, named);
        double y = heading(in, note, m_c.text, true) + (m_o.large ? 0 : 16);
        std::swap(m_card, named);
        if (m_o.large) y = summary(in, y);
        const QFont small = font(Face::Regular, px(12));
        const double names = height(small) + 4, need = names + 7 * step - (step - cell);
        if (!p) return y - in.top() + need;
        y += qMax(0.0, (in.bottom() - y - need) / 2) + names;
        double most = 0;
        for (double v : m_card.values) most = qMax(most, v);
        double lastX = -100;
        for (int i = qMax(0, skip); i < n; ++i) {
            const int slot = i - skip;
            const QRectF r(in.left() + (slot / 7) * step, y + (slot % 7) * step, cell, cell);
            const double v = m_card.values[i];
            static const double steps[] = {0.26, 0.44, 0.62, 0.82, 1};
            QColor c = v > 0 && most > 0 ? mix(m_c.ground, m_mark, steps[qBound(0, int(4.999 * std::pow(v / most, 0.8)), 4)]) : m_c.empty;
            if (m_o.hover >= 0 && m_o.hover == i - qMax(0, skip)) c = m_c.text;
            p->setPen(Qt::NoPen);
            p->setBrush(c);
            p->drawRoundedRect(r, cell * 0.24, cell * 0.24);
            const QDate d = dayOf(m_card.labels.value(i));
            if (d.day() == 1 && r.left() - lastX > 30 && r.left() + 24 < in.right()) {
                line(QLocale().monthName(d.month(), QLocale::ShortFormat), small, m_c.dim, r.left(), y - names, 60);
                lastX = r.left();
            }
            mark(r.adjusted(-(step - cell) / 2, -(step - cell) / 2, (step - cell) / 2, (step - cell) / 2), tip(i));
        }
        return 0;
    }

    double number(const QRectF& in)
    {
        const double top = heading(in) + (m_o.large ? 0 : ph ? 14 : 22), size = px(m_o.large ? 72 : ph ? 38 : 48);
        const QFont small = font(Face::Regular, px(m_o.large ? 16 : 14));
        const QString detail = fitted(m_card.detail, small, in.width(), 3);
        QPainter* const painter = std::exchange(p, nullptr);
        const double fh = figure(m_card.value, size, in.left(), top, in.width(), m_c.text), dh = lines(detail, small, m_c.soft, in.left(), top, in.width(), 3);
        p = painter;
        const double need = fh + 4 + dh;
        if (!p) return top - in.top() + need;
        double y = m_o.large ? top : qMax(top, in.bottom() - need);   // at the foot of a tall card
        y += figure(m_card.value, size, in.left(), y, in.width(), m_c.text) + 4;
        lines(detail, small, m_c.soft, in.left(), y, in.width(), 3);
        return 0;
    }

    // A figure under an opened card's chart: its name, the figure and a few words; in a row, the figure at the right.
    double fact(const QRectF& in)
    {
        const QFont name = font(Face::Bold, px(14)), small = font(Face::Regular, px(13));
        const bool row = m_style == QLatin1String("factRow");
        const double size = px(row ? 24 : 30);
        QPainter* const painter = std::exchange(p, nullptr);
        double wide = 0;
        const double high = figure(m_card.value, size, 0, 0, row ? in.width() * 0.55 : in.width(), m_c.text, 0.5, &wide);
        const double room = row ? in.width() - wide - 14 : in.width();
        const double nameH = lines(m_card.title, name, m_c.strong, 0, 0, room, 2), wordsH = lines(m_card.detail, small, m_c.dim, 0, 0, room, 3);
        p = painter;
        if (row) {
            const double words = nameH + 1 + wordsH, need = qMax(words, high);
            if (!p) return need;
            const double y = in.top() + (in.height() - words) / 2;
            lines(m_card.title, name, m_c.strong, in.left(), y, room, 2);
            lines(m_card.detail, small, m_c.dim, in.left(), y + nameH + 1, room, 3);
            figure(m_card.value, size, in.right() - wide, in.top() + (in.height() - high) / 2, wide + 1, m_c.text, 0.5, nullptr, m_c.dim);
            return 0;
        }
        const double need = nameH + 4 + high + 2 + wordsH;
        if (!p) return need;
        double y = in.top();
        y += lines(m_card.title, name, m_c.strong, in.left(), y, room, 2) + 4;
        y += figure(m_card.value, size, in.left(), y, room, m_c.text, 0.5, nullptr, m_c.dim) + 2;
        lines(m_card.detail, small, m_c.dim, in.left(), y, room, 3);
        return 0;
    }

    // ---------------------------------------------------------------- the ways every card can be shown

    // The figure over a chart and its words; where they end.
    double summary(const QRectF& in, double y)
    {
        const double top = y;
        if (!m_card.value.isEmpty()) y += figure(m_card.value, px(m_o.large ? 44 : ph ? 30 : 34), in.left(), y, in.width(), m_c.text);
        const QFont small = font(Face::Regular, px(m_o.large ? 15 : 13));
        const int most = m_o.large && ph ? 2 : 1;
        if (!m_card.detail.isEmpty()) y += lines(fitted(m_card.detail, small, in.width(), most), small, m_c.dim, in.left(), y + 1, in.width(), most) + 1;
        // What the dashed line across the chart is: at the right, on a phone on a line of its own.
        if (m_o.large && m_card.level > 0 && m_style != QLatin1String("donut")) {
            const QFont bold = font(Face::Bold, px(14));
            const QString words = QStringLiteral("%1: %2").arg(m_card.levelName, valueText(m_card.level));
            const double w = advance(bold, words) + 2, h = height(bold), x = ph ? in.left() + 30 : in.right() - w, at = ph ? y + 4 : top + 6;
            if (p) {
                p->setPen(QPen(m_c.soft, 2, Qt::DashLine));
                p->drawLine(QPointF(x - 30, at + h / 2), QPointF(x - 8, at + h / 2));
            }
            line(words, bold, m_c.soft, x, at, qMin(w, in.right() - x));
            if (ph) y += 4 + h;
        }
        return y + (m_o.large ? 20 : 14);
    }

    double chart(const QRectF& in)
    {
        double y = heading(in) + (m_o.large ? 0 : 10);
        const bool rows = m_card.kind == Kind::List;
        if (!rows || m_o.large) y = summary(in, y);
        else y += 4;
        if (!p) {
            if (m_style == QLatin1String("hbars")) return y - in.top() + qBound(2, int(m_card.values.size()), m_o.large ? 24 : 5) * barRow();
            if (m_style == QLatin1String("donut")) return y - in.top() + (ph ? 128 : 138);
            if (rows) return y - in.top() + qBound(2, int(m_card.rows.size()), 6) * tableRow();
            return y - in.top() + (ph ? 116 : 138);
        }
        const QRectF rest(in.left(), y, in.width(), in.bottom() - y);
        if (rest.height() < 16) return 0;
        if (m_style == QLatin1String("bars") || m_style == QLatin1String("line") || m_style == QLatin1String("area")) series(rest);
        else if (m_style == QLatin1String("hbars")) hbars(rest);
        else if (m_style == QLatin1String("donut")) donut(rest);
        else table(rest);
        return 0;
    }

    QColor category(int i) const
    {
        const char* const* palette = m_c.dark ? kDark : kLight;
        return QColor(QString::fromLatin1(palette[qBound(0, i, 7)]));
    }

    void series(const QRectF& area)
    {
        const QList<double>& v = m_card.values;
        const int n = int(v.size());
        if (n == 0) return;
        double most = 0;
        for (double x : v) most = qMax(most, x);
        if (m_o.large && most <= 0) {
            nothing(area.left(), area.top(), area.width());
            return;
        }
        const double level = m_o.large ? m_card.level : 0;   // (a usual day, across them)
        most = qMax(most, level);
        // The scale: on a card its top is the busiest day; opened, round steps (10, 20, 30... not 12.5, 25, 37.5).
        double top = qMax(most, 1.0);
        int steps = 0;
        if (m_o.large) {
            const double raw = qMax(most, 1.0) / 5, p10 = std::pow(10.0, std::floor(std::log10(raw)));   // three to five steps
            double step = 10 * p10;
            for (double m : {1.0, 2.0, 5.0})
                if (m * p10 >= raw) {
                    step = m * p10;
                    break;
                }
            if (m_card.unit == T("min") && raw <= 600) {   // as on a clock: 15 min, half an hour, 2 h...
                for (double m : {1.0, 2.0, 5.0, 10.0, 15.0, 20.0, 30.0, 60.0, 120.0, 180.0, 240.0, 300.0, 600.0})
                    if (m >= raw) {
                        step = m;
                        break;
                    }
            } else if (m_card.unit == T("min")) {
                step = std::ceil(raw / 600) * 600;
            }
            step = qMax(1.0, step);   // (half a book isn't added)
            steps = qMax(1, int(std::ceil(qMax(most, 1.0) / step - 1e-9)));
            top = step * steps;
        }
        const QFont small = font(Face::Regular, px(m_o.large ? 13 : 12));
        const double fh = height(small);
        double left = 0;
        auto scaleText = [&](int i) { return barText(top * i / steps); };   // (the card says what it counts)
        for (int i = 0; i <= steps && m_o.large; ++i) left = qMax(left, advance(small, scaleText(i)) + 12);
        // The names under it: each of a few (the days of the week), else the first, the last and some between.
        auto name = [&](int i) {
            const QDate d = dayOf(m_card.labels.value(i));
            return d.isValid() ? QLocale().toString(d, QStringLiteral("d MMM")) : m_card.labels.value(i);
        };
        double widest = 0;
        for (int i = 0; i < n; ++i) widest = qMax(widest, advance(small, name(i)));
        const bool names = m_o.large && m_card.kind == Kind::Breakdown && n <= 12 && widest + 4 > (area.width() - left) / n;   // too long for one line
        const double foot = names ? 2 * fh : fh;
        const QRectF plot(area.left() + left, area.top() + (m_o.large ? fh / 2 : 0), area.width() - left, area.height() - foot - 7 - (m_o.large ? fh / 2 : 0));
        if (plot.height() < 4) return;
        for (int i = 0; i <= steps && m_o.large; ++i) {
            const double y = plot.bottom() - plot.height() * i / steps;
            p->setPen(QPen(m_c.track, 1));
            p->drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
            line(scaleText(i), small, m_c.dim, area.left(), y - fh / 2, left - 12, Qt::AlignRight);
        }
        const double step = plot.width() / n;
        if (names) {
            for (int i = 0; i < n; ++i) lines(name(i), small, m_c.dim, plot.left() + step * i + 3, plot.bottom() + 6, step - 6, 2, 1, Qt::AlignHCenter);
        } else if (m_o.large && (n > 12 || widest + 4 > step)) {
            // As many as there is room for, evenly; the last one always (today).
            int every = 1;
            const bool hours = n == 24;
            const double past = 8;   // how far the last one may reach past the chart (the card's edge is farther)
            for (const int k : hours ? QList<int>{1, 2, 3, 4, 6, 12} : QList<int>{1, 2, 3, 5, 7, 10, 14, 21, 28, 60, 120}) {
                every = k;
                if (widest + (ph ? 8 : 20) + qMax(0.0, (widest - step) / 2 - past) <= step * k) break;
            }
            for (int i = hours ? 0 : (n - 1) % every; i < n; i += every) {
                const double x = qBound(plot.left() - past, plot.left() + step * (i + 0.5) - widest / 2, plot.right() + past - widest);
                line(name(i), small, m_c.dim, x, plot.bottom() + 6, widest + 1, x + widest >= plot.right() + past - 0.5 ? Qt::AlignRight : Qt::AlignHCenter);
            }
        } else if (n <= 12 && widest + 4 <= step) {
            for (int i = 0; i < n; ++i) line(name(i), small, m_c.dim, plot.left() + step * i, plot.bottom() + 6, step, Qt::AlignHCenter);
        } else if (n == 24 && !dayOf(m_card.labels.value(0)).isValid()) {
            for (int i = 0; i < n; i += 6) line(name(i), small, m_c.dim, plot.left() + step * i, plot.bottom() + 6, 60);
        } else {
            line(name(0), small, m_c.dim, plot.left(), plot.bottom() + 6, plot.width() / 2);
            if (n > 1) line(name(n - 1), small, m_c.dim, plot.center().x(), plot.bottom() + 6, plot.width() / 2, Qt::AlignRight);
            if (plot.width() > 4 * widest + 40 && n > 2) line(name(n / 2), small, m_c.dim, plot.left() + step * (n / 2 + 0.5) - widest, plot.bottom() + 6, 2 * widest, Qt::AlignHCenter);
        }
        auto yOf = [&](double x) { return plot.bottom() - plot.height() * qMin(1.0, x / top); };
        for (int i = 0; i < n; ++i) mark(QRectF(plot.left() + step * i, plot.top(), qMax(step, 1.0), plot.height()), tip(i));
        auto across = [&] {   // the usual day, over the bars or the line
            if (level <= 0) return;
            p->setPen(QPen(m_c.soft, 1.5, Qt::DashLine));
            p->drawLine(QPointF(plot.left(), yOf(level)), QPointF(plot.right(), yOf(level)));
        };
        if (m_style == QLatin1String("bars")) {
            const double gap = step > 4 ? qMin(step * 0.3, 7.0) : 0, w = qMin(qMax(step - gap, 1.0), m_o.large ? 48.0 : 32.0);
            int peak = 0;
            for (int i = 0; i < n; ++i)
                if (v[i] > v[peak]) peak = i;
            struct Label {
                QString words;
                QRectF at;
            };
            QList<Label> labels;
            const QFont bold = font(Face::Bold, px(13));
            for (int i = 0; i < n; ++i) {
                const double x = plot.left() + step * i + (step - w) / 2;
                if (v[i] <= 0) {
                    if (step > 5) p->fillRect(QRectF(x, plot.bottom() - 2, w, 2), m_c.track);
                    continue;
                }
                QRectF bar(x, yOf(v[i]), w, plot.bottom() - yOf(v[i]));
                if (bar.height() < 2) bar.setTop(plot.bottom() - 2);
                // The most is the strongest; under the pointer, that one.
                const bool strong = m_o.hover >= 0 ? m_o.hover == i : n > 12 || i == peak;
                p->fillPath(roundedTop(bar, qMin(w * 0.32, 10.0)), alpha(m_mark, strong ? 1 : 0.55));
                // Opened: the value over each of a few bars, else over the highest one (and the one under the pointer).
                if (m_o.large && (n <= 14 || i == peak || i == m_o.hover)) {
                    const QString words = barText(v[i]);
                    const double tw = advance(bold, words) + 2;
                    if (n > 14 || tw <= step) labels << Label{words, QRectF(qBound(plot.left(), x + w / 2 - tw / 2, plot.right() - tw), bar.top() - height(bold) - 2, tw, height(bold))};
                }
            }
            across();
            for (const Label& l : std::as_const(labels)) {   // over the dashed line, on the card's ground
                if (level > 0 && l.at.adjusted(0, -2, 0, 2).contains(QPointF(l.at.center().x(), yOf(level)))) p->fillRect(l.at.adjusted(-2, 0, 2, 0), m_c.ground);
                line(l.words, bold, m_c.text, l.at.left(), l.at.top(), l.at.width(), Qt::AlignHCenter);
            }
            return;
        }
        QList<QPointF> points;
        for (int i = 0; i < n; ++i) points << QPointF(plot.left() + step * (i + 0.5), yOf(v[i]));
        const QPainterPath path = smooth(points);
        if (m_style == QLatin1String("area")) {
            QPainterPath under = path;
            under.lineTo(points.last().x(), plot.bottom());
            under.lineTo(points.first().x(), plot.bottom());
            under.closeSubpath();
            p->fillPath(under, alpha(m_mark, 0.2));
        }
        p->setPen(QPen(m_mark, m_o.large || n < 60 ? 3 : 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->setBrush(Qt::NoBrush);
        p->save();
        p->setClipRect(plot.adjusted(-4, -4, 4, 2), Qt::IntersectClip);
        p->drawPath(path);
        p->restore();
        across();
        const int dot = m_o.hover >= 0 && m_o.hover < n ? m_o.hover : m_o.large ? -1 : n - 1;
        if (dot < 0) return;
        if (m_o.hover >= 0) {
            p->setPen(QPen(m_c.dim, 1, Qt::DashLine));
            p->drawLine(QPointF(points[dot].x(), plot.top()), QPointF(points[dot].x(), plot.bottom()));
        }
        p->setPen(QPen(m_c.ground, 3));
        p->setBrush(m_mark);
        p->drawEllipse(points[dot], 6, 6);
    }

    double barRow() const { return px(m_o.large ? 34 : 28) + (m_o.large ? 6 : 4); }

    // Each part's name on its own bar, the value at the right.
    void hbars(const QRectF& area)
    {
        const int n = int(m_card.values.size());
        double top = 0;
        for (double x : m_card.values) top = qMax(top, x);
        if (n == 0 || top <= 0) {
            nothing(area.left(), area.top(), area.width());
            return;
        }
        if (m_card.unit == QLatin1String("%")) top = 100;   // (of the whole book)
        const QFont name = font(Face::Regular, px(m_o.large ? 15 : 13)), number = font(Face::Bold, px(m_o.large ? 15 : 13));
        const double row = barRow(), h = row - (m_o.large ? 6 : 4);
        int shown = qMin(n, qMax(1, int((area.height() + 4) / row)));
        if (shown < n && shown > 1) --shown;   // a line for how many more
        double wide = 0;
        for (int i = 0; i < shown; ++i) wide = qMax(wide, advance(number, barText(m_card.values[i])));
        const double room = area.width() - wide - 12;
        const int first = int(std::max_element(m_card.values.cbegin(), m_card.values.cend()) - m_card.values.cbegin());
        for (int i = 0; i < shown; ++i) {
            const double y = area.top() + row * i, w = qMax(8.0, room * m_card.values[i] / top);
            p->setPen(Qt::NoPen);
            p->setBrush(alpha(m_mark, m_o.hover == i ? 0.45 : i == first ? 0.36 : 0.22));
            p->drawRoundedRect(QRectF(area.left(), y, w, h), 8, 8);
            line(m_card.labels.value(i), name, m_c.text, area.left() + 10, y + (h - height(name)) / 2, room - 14);
            line(barText(m_card.values[i]), number, m_c.text, area.right() - wide - 1, y + (h - height(number)) / 2, wide + 2, Qt::AlignRight);
            mark(QRectF(area.left(), y, area.width(), row), tip(i));
        }
        if (shown < n && area.top() + row * shown + height(name) <= area.bottom() + 4)
            line(T("and %1 more").arg(n - shown), name, m_c.dim, area.left() + 10, area.top() + row * shown + (h - height(name)) / 2, area.width() - 10);
    }

    void donut(const QRectF& area)
    {
        // Eight parts at most (the eight colors): past that, the seven largest keep their place and the rest are "Other".
        QStringList labels = m_card.labels;
        QList<double> values = m_card.values;
        // Parts with a color of their own (highlight colors, books) are drawn in it.
        QList<QColor> colors;
        if (m_card.parts.size() == values.size() && values.size() <= 8) colors = partColors();
        auto colorOf = [&](int i) { return i < colors.size() ? colors[i] : category(i); };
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
        if (total <= 0) {
            nothing(area.left(), area.top(), area.width());
            return;
        }
        const double side = qMin(area.height(), area.width() * 0.46);
        const QRectF at(area.left(), area.top() + (area.height() - side) / 2, side, side);
        const double thick = qMax(9.0, side * 0.19);
        const int parts = int(std::count_if(values.cbegin(), values.cend(), [](double x) { return x > 0; }));
        const double space = parts > 1 ? qRadiansToDegrees(3.0 / (side / 2 - thick / 2)) : 0;   // three pixels between the parts
        const QFont name = font(Face::Regular, px(m_o.large ? 15 : 13)), number = font(Face::Bold, px(m_o.large ? 15 : 13));
        const double lx = at.right() + (m_o.large ? 32 : 18);
        // Opened, with room beside the ring: each part's name, a bar, its amount and its share.
        const bool bars = m_o.large && area.right() - lx >= 420;
        const double row = height(name) + (bars ? qBound(10.0, area.height() / double(values.size()) - height(name), 22.0) : m_o.large ? 10 : 6);
        const int shown = qMin(int(values.size()), qMax(1, int((area.height() + 4) / row)));
        // The marks: the names' rows first, then the ring's pieces.
        QList<int> pieces;
        for (int i = 0; i < values.size(); ++i)
            if (values[i] > 0) pieces << i;
        const int over = m_o.hover < shown ? m_o.hover : pieces.value(m_o.hover - shown, -1);
        QList<ChartMark> ring;
        auto says = [&](int i) { return QStringLiteral("%1: %2 (%3%)").arg(labels.value(i), valueText(values[i])).arg(int(100.0 * values[i] / total + 0.5)); };
        double from = 90;
        for (int i = 0; i < values.size(); ++i) {
            const double span = 360 * values[i] / total;
            if (values[i] <= 0) continue;
            const double drawn = qMax(0.6, span - space);
            QPainterPath path;
            const QRectF inner = at.adjusted(thick, thick, -thick, -thick);
            path.arcMoveTo(at, from - space / 2);
            path.arcTo(at, from - space / 2, -drawn);
            path.arcTo(inner, from - space / 2 - drawn, drawn);
            path.closeSubpath();
            p->fillPath(path, alpha(colorOf(i), over >= 0 && over != i ? 0.45 : 1));
            ring << ChartMark{path.boundingRect(), says(i), path};
            from -= span;
        }
        double y = area.top() + qMax(0.0, (area.height() - shown * row) / 2);
        double names = 0, amounts = 0, high = 0;
        for (int i = 0; i < shown && bars; ++i) {
            names = qMax(names, advance(name, labels.value(i)) + 2);
            amounts = qMax(amounts, advance(name, valueText(values[i])) + 2);
            high = qMax(high, values[i]);
        }
        names = qMin(names, (area.right() - lx) * 0.36);
        for (int i = 0; i < shown; ++i, y += row) {
            if (bars) {
                const QString percent = QStringLiteral("%1%").arg(int(100.0 * values[i] / total + 0.5));
                const double pw = advance(number, QStringLiteral("100%")) + 2, bx = lx + 17 + names + 18, bw = area.right() - pw - 14 - amounts - 18 - bx, mid = y + height(name) / 2;
                p->setPen(Qt::NoPen);
                p->setBrush(colorOf(i));
                p->drawEllipse(QRectF(lx, mid - 5, 10, 10));
                line(labels.value(i), name, m_c.soft, lx + 17, y, names);
                p->setPen(Qt::NoPen);
                p->setBrush(m_c.track);
                p->drawRoundedRect(QRectF(bx, mid - 4, bw, 8), 4, 4);
                if (values[i] > 0 && high > 0) {
                    p->setBrush(alpha(colorOf(i), over >= 0 && over != i ? 0.45 : 1));
                    p->drawRoundedRect(QRectF(bx, mid - 4, qMax(8.0, bw * values[i] / high), 8), 4, 4);
                }
                line(valueText(values[i]), name, m_c.soft, area.right() - pw - 14 - amounts, y, amounts, Qt::AlignRight);
                line(percent, number, m_c.text, area.right() - pw, y, pw, Qt::AlignRight);
                mark(QRectF(lx, y - (row - height(name)) / 2, area.right() - lx, row), says(i));
                continue;
            }
            const int share = int(100.0 * values[i] / total + 0.5);
            const QString percent = QStringLiteral("%1%").arg(share);
            const double pw = advance(number, percent) + 2, right = qMin(area.right(), lx + 360);
            p->setPen(Qt::NoPen);
            p->setBrush(colorOf(i));
            p->drawEllipse(QRectF(lx, y + (height(name) - 10) / 2, 10, 10));
            line(labels.value(i), name, m_c.soft, lx + 17, y, right - lx - 17 - pw - 6);
            line(percent, number, m_c.text, right - pw, y, pw, Qt::AlignRight);
            mark(QRectF(lx, y - 2, right - lx, row), says(i));
        }
        marks << ring;
    }

    // A card's list: its rows, the first column in bold.
    double tableRow() const { return px(m_o.large ? 32 : 30); }

    void table(const QRectF& area)
    {
        const QStringList& head = m_card.columns;
        const QList<QStringList>& rows = m_card.rows;
        if (rows.isEmpty()) {
            nothing(area.left(), area.top(), area.width());
            return;
        }
        const bool words = m_card.id.startsWith(QLatin1String("words."));   // a word in the book's own kind of type
        const QFont first = font(words ? Face::SerifBold : Face::Bold, px(words ? 15 : 14)), rest = font(Face::Regular, px(13)), small = font(Face::Regular, px(12));
        const int cols = qMax(1, int(head.size()));
        QList<double> widths(cols, 0);   // the first column takes what the others leave
        for (int c = 1; c < cols; ++c) {
            double w = m_o.large ? advance(small, head.value(c)) : 0;
            for (const QStringList& r : rows) w = qMax(w, advance(rest, r.value(c)));
            widths[c] = qMin(w + 14, area.width() * (cols > 2 ? (words && c == 1 ? 0.42 : 0.3) : 0.45));
        }
        widths[0] = area.width();
        for (int c = 1; c < cols; ++c) widths[0] -= widths[c];
        const double row = tableRow();
        double y = area.top();
        if (m_o.large) {
            double x = area.left();
            for (int c = 0; c < cols; ++c) {
                line(head.value(c), small, m_c.dim, x, y, widths[c] - (c + 1 < cols ? 10 : 0), c == 0 ? Qt::AlignLeft : Qt::AlignRight);
                x += widths[c];
            }
            y += height(small) + 6;
        }
        int shown = qMin(int(rows.size()), qMax(1, int((area.bottom() - y + 6) / row)));
        if (shown < rows.size() && shown > 1) --shown;
        for (int i = 0; i < shown; ++i, y += row) {
            if (i > 0) p->fillRect(QRectF(area.left(), y, area.width(), 1), m_c.track);
            if (m_o.hover == i) {
                p->setPen(Qt::NoPen);
                p->setBrush(m_c.empty);
                p->drawRoundedRect(QRectF(area.left() - 8, y + 1, area.width() + 16, row - 1), 8, 8);
            }
            double x = area.left();
            for (int c = 0; c < cols; ++c) {
                const QFont& f = c == 0 ? first : rest;
                line(rows[i].value(c), f, c == 0 ? m_c.text : m_c.soft, x, y + (row - height(f)) / 2, widths[c] - (c + 1 < cols ? 10 : 0), c == 0 ? Qt::AlignLeft : Qt::AlignRight);
                x += widths[c];
            }
            mark(QRectF(area.left(), y, area.width(), row), rows[i].join(QStringLiteral(" · ")));
        }
        if (shown < rows.size() && y + height(rest) <= area.bottom() + 6) line(T("and %1 more").arg(rows.size() - shown), rest, m_c.dim, area.left(), y + (row - height(rest)) / 2, area.width());
    }

    QPainter* p;
    Card m_card;
    QString m_style;
    TileOptions m_o;
    TileColors m_c;
    QColor m_mark;        // what is drawn: the topic's color, or time's on a card without one
    bool m_plain = false, m_fact = false;
    bool ph;
    double m_pad = 26;
};

}  // namespace

// A picture of its own, opened: the same, larger where there is room.
static double enlarged(const Card& card, const QString& style, double width)
{
    return !stylesFor(card.kind).contains(style) && !style.startsWith(QLatin1String("fact")) && width >= 620 ? 1.25 : 1;
}

QList<ChartMark> paintTile(QPainter& p, const QRectF& r, const Card& card, const QString& style, const Look& look, const TileOptions& options)
{
    const QString s = resolveStyle(card, style);
    p.save();
    QList<ChartMark> marks;
    const double larger = options.large ? enlarged(card, s, r.width()) : 1;
    if (larger != 1) {
        p.translate(r.topLeft());
        p.scale(larger, larger);
        Tile t(&p, card, s, look, options);
        t.run(QRectF(0, 0, r.width() / larger, r.height() / larger));
        marks = t.marks;
        const QTransform back = QTransform().translate(r.left(), r.top()).scale(larger, larger);
        for (ChartMark& m : marks) {
            m.rect = back.mapRect(m.rect);
            m.shape = back.map(m.shape);
        }
    } else {
        Tile t(&p, card, s, look, options);
        t.run(r);
        marks = t.marks;
    }
    p.restore();
    return marks;
}

double tileHeight(const Card& card, const QString& style, double width, bool phone, double textScale)
{
    TileOptions o;
    o.phone = phone;
    o.textScale = textScale;
    Tile t(nullptr, card, resolveStyle(card, style), Look{QColor(0x12, 0x11, 0x0E), Qt::white, Qt::gray, true}, o);
    return t.run(QRectF(0, 0, width, 0));
}

double openHeight(const Card& card, const QString& style, double width, bool phone, double textScale, double room)
{
    const QString s = resolveStyle(card, style);
    TileOptions o;
    o.phone = phone;
    o.large = true;
    o.textScale = textScale;
    const double larger = enlarged(card, s, width);
    Tile t(nullptr, card, s, Look{QColor(0x12, 0x11, 0x0E), Qt::white, Qt::gray, true}, o);
    const double need = t.run(QRectF(0, 0, width / larger, 0)) * larger;
    if (s == QLatin1String("number")) return qMax(need, 170.0);
    if (!stylesFor(card.kind).contains(s) || s == QLatin1String("calendar")) return need;
    const bool nothing = std::all_of(card.values.cbegin(), card.values.cend(), [](double v) { return v <= 0; });
    if (s == QLatin1String("list") || s == QLatin1String("hbars") || nothing) return qMax(need, phone ? 200.0 : 240.0);
    const double least = qMax(need, phone ? 300.0 : 380.0), most = s == QLatin1String("donut") ? (width < 600 ? 0 : width * 0.42) : width * (width < 600 ? 1.0 : 0.5);
    return qMax(least, qMin(room, most));
}

double tileRadius(bool phone) { return phone ? 26 : 28; }

QString figureFont(bool heavy) { return heavy ? QStringLiteral("Inter Stats Heavy") : QStringLiteral("Inter Stats"); }

QString resolveStyle(const Card& card, const QString& chosen)
{
    const QStringList styles = stylesOf(card);
    if (styles.contains(chosen)) return chosen;
    return styles.contains(card.style) ? card.style : styles.value(0);
}

QString styleName(const QString& style)
{
    static const QHash<QString, const char*> names{{QStringLiteral("number"), QT_TRANSLATE_NOOP("Dashboard", "Number")},
                                                    {QStringLiteral("bars"), QT_TRANSLATE_NOOP("Dashboard", "Bars")},
                                                    {QStringLiteral("line"), QT_TRANSLATE_NOOP("Dashboard", "Line")},
                                                    {QStringLiteral("area"), QT_TRANSLATE_NOOP("Dashboard", "Area")},

                                                    {QStringLiteral("hbars"), QT_TRANSLATE_NOOP("Dashboard", "Horizontal Bars")},
                                                    {QStringLiteral("donut"), QT_TRANSLATE_NOOP("Dashboard", "Donut")},
                                                    {QStringLiteral("list"), QT_TRANSLATE_NOOP("Dashboard", "List")},
                                                    {QStringLiteral("calendar"), QT_TRANSLATE_NOOP("Dashboard", "Calendar")},
                                                    {QStringLiteral("rings"), QT_TRANSLATE_NOOP("Dashboard", "Rings")},
                                                    {QStringLiteral("week"), QT_TRANSLATE_NOOP("Dashboard", "Week")},
                                                    {QStringLiteral("flame"), QT_TRANSLATE_NOOP("Dashboard", "Flame")},
                                                    {QStringLiteral("covers"), QT_TRANSLATE_NOOP("Dashboard", "Covers")},
                                                    {QStringLiteral("trend"), QT_TRANSLATE_NOOP("Dashboard", "Trend")},
                                                    {QStringLiteral("word"), QT_TRANSLATE_NOOP("Dashboard", "Word")},
                                                    {QStringLiteral("month"), QT_TRANSLATE_NOOP("Dashboard", "Month")},
                                                    {QStringLiteral("clock"), QT_TRANSLATE_NOOP("Dashboard", "Clock")},
                                                    {QStringLiteral("practice"), QT_TRANSLATE_NOOP("Dashboard", "Rings")},
                                                    {QStringLiteral("quote"), QT_TRANSLATE_NOOP("Dashboard", "Quote")}};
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

bool chosenWide(const Card& card, const QStringList& wide, bool phone)
{
    const QString v = pairValue(wide, card.id);
    return v.isEmpty() ? (phone ? !card.half : card.wide) : v == QLatin1String("1");
}

bool freshLayout(QStringList& order, QStringList& styles, QStringList& wide)
{
    const bool some = !order.isEmpty() || !styles.isEmpty() || !wide.isEmpty();
    order.clear();
    wide.clear();
    for (const Card& c : dashboard(nullptr, Range(), QDate::currentDate()))
        if (!c.own.isEmpty()) setPair(styles, c.id, QString());
    return some;
}

QVariantMap toVariant(const Card& c)
{
    QVariantList values, rows, parts, owners;
    for (double v : c.values) values << v;
    for (const QStringList& r : c.rows) rows << QVariant(r);
    for (int o : c.owners) owners << o;
    for (const Part& t : c.parts)
        parts << QVariantMap{{QStringLiteral("label"), t.label}, {QStringLiteral("note"), t.note},   {QStringLiteral("value"), t.value},
                             {QStringLiteral("goal"), t.goal},   {QStringLiteral("unit"), t.unit},   {QStringLiteral("color"), t.color}};
    return {{QStringLiteral("id"), c.id},         {QStringLiteral("group"), c.group},     {QStringLiteral("title"), c.title},
            {QStringLiteral("about"), c.about},   {QStringLiteral("kind"), kindName(c.kind)},
            {QStringLiteral("value"), c.value},   {QStringLiteral("detail"), c.detail},   {QStringLiteral("labels"), c.labels},
            {QStringLiteral("values"), values},   {QStringLiteral("unit"), c.unit},       {QStringLiteral("columns"), c.columns},
            {QStringLiteral("rows"), rows},       {QStringLiteral("wide"), c.wide},       {QStringLiteral("half"), c.half},
            {QStringLiteral("style"), c.style},   {QStringLiteral("own"), c.own},         {QStringLiteral("heading"), c.heading},
            {QStringLiteral("brief"), c.brief},   {QStringLiteral("lead"), c.lead},       {QStringLiteral("note"), c.note},
            {QStringLiteral("foot"), c.foot},     {QStringLiteral("parts"), parts},       {QStringLiteral("owners"), owners},
            {QStringLiteral("chips"), c.chips},   {QStringLiteral("level"), c.level},     {QStringLiteral("levelName"), c.levelName},
            {QStringLiteral("tips"), c.tips}};
}

Card fromVariant(const QVariantMap& m)
{
    const auto text = [&](const char* key) { return m.value(QLatin1String(key)).toString(); };
    Card c;
    c.id = text("id");
    c.group = text("group");
    c.title = text("title");
    c.about = text("about");
    const QString kind = text("kind");
    c.kind = kind == QLatin1String("series") ? Kind::Series
             : kind == QLatin1String("breakdown") ? Kind::Breakdown
             : kind == QLatin1String("list") ? Kind::List
             : kind == QLatin1String("calendar") ? Kind::Calendar
                                                 : Kind::Number;
    c.value = text("value");
    c.detail = text("detail");
    c.labels = m.value(QStringLiteral("labels")).toStringList();
    for (const QVariant& v : m.value(QStringLiteral("values")).toList()) c.values << v.toDouble();
    c.unit = text("unit");
    c.columns = m.value(QStringLiteral("columns")).toStringList();
    for (const QVariant& r : m.value(QStringLiteral("rows")).toList()) c.rows << r.toStringList();
    c.wide = m.value(QStringLiteral("wide")).toBool();
    c.half = m.value(QStringLiteral("half")).toBool();
    c.style = text("style");
    c.own = text("own");
    c.heading = text("heading");
    c.brief = text("brief");
    c.lead = text("lead");
    c.note = text("note");
    c.foot = text("foot");
    for (const QVariant& v : m.value(QStringLiteral("parts")).toList()) {
        const QVariantMap t = v.toMap();
        c.parts << Part{t.value(QStringLiteral("label")).toString(), t.value(QStringLiteral("note")).toString(), t.value(QStringLiteral("value")).toDouble(),
                        t.value(QStringLiteral("goal")).toDouble(),  t.value(QStringLiteral("unit")).toString(), t.value(QStringLiteral("color")).value<QColor>(), QImage()};
    }
    for (const QVariant& v : m.value(QStringLiteral("owners")).toList()) c.owners << v.toInt();
    c.chips = m.value(QStringLiteral("chips")).toStringList();
    c.level = m.value(QStringLiteral("level")).toDouble();
    c.levelName = text("levelName");
    c.tips = m.value(QStringLiteral("tips")).toStringList();
    return c;
}

}  // namespace core::stats
