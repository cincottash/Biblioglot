#include "DashboardLook.h"

#include "DashboardChart.h"

#include <QHash>
#include <QImage>
#include <QtMath>

#include <algorithm>
#include <array>
#include <cmath>

namespace core::stats {

// ---------------------------------------------------------------- colors

namespace {

double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }
double curved(double c) { return c <= 0.0031308 ? 12.92 * c : 1.055 * std::pow(c, 1 / 2.4) - 0.055; }

std::array<double, 3> linearOf(const Lch& c)
{
    const double a = c.c * std::cos(qDegreesToRadians(c.h)), b = c.c * std::sin(qDegreesToRadians(c.h));
    const double l = std::pow(c.l + 0.3963377774 * a + 0.2158037573 * b, 3), m = std::pow(c.l - 0.1055613458 * a - 0.0638541728 * b, 3),
                 s = std::pow(c.l - 0.0894841775 * a - 1.2914855480 * b, 3);
    return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}

double luminance(const QColor& c) { return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF()); }

// The topics' hues, with the lightness their ground has over the page's in the design (a dark page) and how colorful
// ground and heading are.
struct Topic {
    double hue, above, groundC, strongL, strongC;
};
const QHash<QString, Topic>& topics()
{
    static const QHash<QString, Topic> t{{QStringLiteral("time"), {80, 0.100, 0.041, 0.812, 0.142}},
                                         {QStringLiteral("speed"), {257, 0.104, 0.067, 0.742, 0.135}},
                                         {QStringLiteral("word"), {180, 0.135, 0.042, 0.782, 0.121}},
                                         {QStringLiteral("cards"), {289, 0.113, 0.079, 0.767, 0.129}},
                                         {QStringLiteral("mark"), {356, 0.122, 0.060, 0.804, 0.126}},
                                         {QStringLiteral("books"), {0, 0.083, 0, 0, 0}},
                                         {QStringLiteral("plain"), {0, 0.058, 0, 0, 0}}};
    return t;
}

}  // namespace

Lch lchOf(const QColor& color)
{
    const double r = linear(color.redF()), g = linear(color.greenF()), b = linear(color.blueF());
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b),
                 s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s, bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    double h = qRadiansToDegrees(std::atan2(bb, a));
    if (h < 0) h += 360;
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, std::hypot(a, bb), h};
}

QColor fromLch(const Lch& c)
{
    // Too colorful for a screen: less so, until it fits.
    Lch t{qBound(0.0, c.l, 1.0), qMax(0.0, c.c), c.h};
    std::array<double, 3> rgb = linearOf(t);
    for (int i = 0; i < 40 && t.c > 0.001; ++i) {
        if (*std::min_element(rgb.begin(), rgb.end()) >= -0.002 && *std::max_element(rgb.begin(), rgb.end()) <= 1.002) break;
        t.c *= 0.93;
        rgb = linearOf(t);
    }
    const auto part = [](double v) { return qBound(0, qRound(curved(qBound(0.0, v, 1.0)) * 255), 255); };
    return QColor(part(rgb[0]), part(rgb[1]), part(rgb[2]));
}

QColor mix(const QColor& a, const QColor& b, double t)
{
    return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t), qRound(a.blue() + (b.blue() - a.blue()) * t));
}

double contrast(const QColor& a, const QColor& b)
{
    const double x = luminance(a), y = luminance(b);
    return (qMax(x, y) + 0.05) / (qMin(x, y) + 0.05);
}

QColor readableOn(const QColor& c, const QColor& ground, double least)
{
    if (contrast(c, ground) >= least) return c;
    const bool up = contrast(Qt::white, ground) >= contrast(Qt::black, ground);
    Lch t = lchOf(c);
    QColor best = c;
    for (int i = 0; i < 100; ++i) {
        t.l += up ? 0.01 : -0.01;
        if (t.l <= 0 || t.l >= 1) break;
        best = fromLch(t);
        if (contrast(best, ground) >= least) return best;
    }
    return up ? QColor(Qt::white) : QColor(Qt::black);
}

QString topicOf(const Card& card)
{
    static const QHash<QString, QString> own{
        {QStringLiteral("reading.streak"), QStringLiteral("streak")},   {QStringLiteral("reading.week"), QStringLiteral("plain")},
        {QStringLiteral("reading.month"), QStringLiteral("plain")},     {QStringLiteral("reading.pages"), QStringLiteral("speed")},
        {QStringLiteral("reading.speed"), QStringLiteral("speed")},     {QStringLiteral("reading.characters"), QStringLiteral("speed")},
        {QStringLiteral("reading.byBook"), QStringLiteral("plain")},    {QStringLiteral("reading.byAuthor"), QStringLiteral("plain")},
        {QStringLiteral("reading.byLanguage"), QStringLiteral("plain")}, {QStringLiteral("reading.byDevice"), QStringLiteral("plain")}};
    if (const auto it = own.constFind(card.id); it != own.cend()) return *it;
    const QString part = card.id.section(QLatin1Char('.'), 0, 0);
    if (part == QLatin1String("reading")) return QStringLiteral("time");
    if (part == QLatin1String("books")) return QStringLiteral("books");
    if (part == QLatin1String("words")) return QStringLiteral("word");
    if (part == QLatin1String("practice")) return QStringLiteral("cards");
    if (part == QLatin1String("notes")) return QStringLiteral("mark");
    return QStringLiteral("plain");
}

TileColors tileColors(const QString& topic, const Look& look)
{
    TileColors t;
    if (topic == QLatin1String("streak")) {
        // The fire: the same in every theme, white words on it.
        t.ground = QColor(0xC4, 0x48, 0x1B);
        t.strong = t.text = t.soft = Qt::white;
        t.dim = QColor(0xFF, 0xEC, 0xE2);
        t.track = mix(t.ground, Qt::white, 0.24);
        t.empty = mix(t.ground, Qt::white, 0.16);
        return t;
    }
    const Topic k = topics().value(topic, topics().value(QStringLiteral("plain")));
    const bool own = k.groundC > 0;   // a color of its own; else the page's
    const Lch page = lchOf(look.page);
    t.dark = look.dark;
    if (look.dark) {
        // A black page: its cards are as dark as on a nearly black one.
        const double l = qBound(0.12, page.l, 0.36) + k.above;
        t.ground = own ? fromLch({l, k.groundC, k.hue}) : fromLch({l, qMin(page.c, 0.035), page.h});
        t.text = readableOn(look.text, t.ground, 7);
        t.strong = own ? readableOn(fromLch({qMax(k.strongL, l + 0.44), k.strongC, k.hue}), t.ground, 4.8) : t.text;
        t.soft = readableOn(own ? fromLch({0.86, 0.028, k.hue}) : fromLch({0.84, 0.008, page.h}), t.ground, 6.5);
        t.dim = readableOn(own ? fromLch({0.77, 0.035, k.hue}) : look.muted, t.ground, 4.8);
        t.track = mix(t.ground, own ? t.strong : t.text, own ? 0.20 : 0.13);
        t.empty = mix(t.ground, Qt::white, 0.055);
        return t;
    }
    // A light page: pale cards in the topics' hues, dark words, deeper strong colors; the others are lighter than the page
    // (white, where the page isn't).
    const bool white = page.l > 0.975;
    const double l = own ? qBound(0.84, page.l - 0.045, 0.925) : white ? page.l - 0.032 : qMin(0.992, page.l + (topic == QLatin1String("books") ? 0.04 : 0.032));
    t.ground = own ? fromLch({l, qMin(0.062, k.groundC * 0.55 + 0.028), k.hue}) : fromLch({l, qMin(page.c, 0.02), page.h});
    t.text = readableOn(look.text, t.ground, 7);
    t.strong = own ? readableOn(fromLch({0.53, k.strongC + 0.01, k.hue}), t.ground, 4.8) : t.text;
    t.soft = readableOn(own ? fromLch({0.36, 0.035, k.hue}) : fromLch({0.36, 0.01, page.h}), t.ground, 6.5);
    t.dim = readableOn(own ? fromLch({0.46, 0.04, k.hue}) : look.muted, t.ground, 4.8);
    t.track = mix(t.ground, own ? t.strong : t.text, own ? 0.20 : 0.12);
    t.empty = mix(t.ground, own ? t.strong : t.text, own ? 0.10 : 0.06);
    return t;
}

QColor strongOn(const QString& topic, const TileColors& ground)
{
    const Topic k = topics().value(topic);
    if (k.groundC <= 0) return ground.strong;
    const double l = lchOf(ground.ground).l;
    return readableOn(ground.dark ? fromLch({qMax(k.strongL, l + 0.44), k.strongC, k.hue}) : fromLch({topic == QLatin1String("time") ? 0.66 : 0.56, k.strongC + 0.02, k.hue}),
                      ground.ground, 3);
}

QColor coverColor(const QImage& cover, const QString& title)
{
    if (cover.isNull()) return QColor::fromHsl(int(qHash(title) % 360), 90, 85);   // as the library draws one without a picture
    const QImage small = cover.scaled(24, 36, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    struct Bin {
        double weight = 0, l = 0, x = 0, y = 0;
    };
    std::array<Bin, 13> bins;   // twelve hues, and gray
    for (int y = 0; y < small.height(); ++y)
        for (int x = 0; x < small.width(); ++x) {
            const Lch c = lchOf(small.pixelColor(x, y));
            const bool gray = c.c < 0.035;
            Bin& b = bins[gray ? 12 : size_t(int(c.h / 30) % 12)];
            const double w = gray ? 0.25 : 0.4 + 4 * c.c;
            b.weight += w;
            b.l += w * c.l;
            b.x += w * c.c * std::cos(qDegreesToRadians(c.h));
            b.y += w * c.c * std::sin(qDegreesToRadians(c.h));
        }
    const Bin& most = *std::max_element(bins.begin(), bins.end(), [](const Bin& a, const Bin& b) { return a.weight < b.weight; });
    const double c = std::hypot(most.x, most.y) / most.weight;
    double h = qRadiansToDegrees(std::atan2(most.y, most.x));
    return fromLch({most.l / most.weight, c, h < 0 ? h + 360 : h});
}

QColor chipOn(const QColor& c, const TileColors& card)
{
    // Neither as dark as the card (a black cover on a dark card) nor as light, and with words on it that can be read.
    Lch t = lchOf(c);
    const double ground = lchOf(card.ground).l;
    if (card.dark) t.l = qBound(ground + 0.13, t.l, 0.82);
    else t.l = qBound(0.34, t.l, ground - 0.14);
    QColor out = fromLch(t);
    // Middling grounds take neither white nor black words well: a step away from the middle.
    for (int i = 0; i < 30 && contrast(inkOn(out), out) < 4.6; ++i) {
        t.l += t.l > 0.6 ? 0.01 : -0.01;
        out = fromLch(t);
    }
    return out;
}

QColor inkOn(const QColor& ground)
{
    const QColor light(0xFF, 0xFB, 0xF2), dark(0x1C, 0x17, 0x0F);
    return contrast(light, ground) >= 4.6 || contrast(light, ground) >= contrast(dark, ground) ? light : dark;
}

// ---------------------------------------------------------------- icons

QPainterPath svgPath(const QString& data)
{
    QPainterPath path;
    qsizetype i = 0;
    const qsizetype n = data.size();
    auto skip = [&] {
        while (i < n && (data[i].isSpace() || data[i] == QLatin1Char(','))) ++i;
    };
    auto more = [&] {
        skip();
        return i < n && (data[i].isDigit() || data[i] == QLatin1Char('-') || data[i] == QLatin1Char('.') || data[i] == QLatin1Char('+'));
    };
    auto number = [&] {
        skip();
        const qsizetype from = i;
        if (i < n && (data[i] == QLatin1Char('-') || data[i] == QLatin1Char('+'))) ++i;
        bool point = false;
        while (i < n && (data[i].isDigit() || (!point && data[i] == QLatin1Char('.')))) point = data[i++] == QLatin1Char('.') || point;
        return data.mid(from, i - from).toDouble();
    };
    auto flag = [&] {   // an arc's two flags may be written without a space after them
        skip();
        return i < n && data[i++] == QLatin1Char('1');
    };
    QPointF at, start, control;
    QChar last;
    while (true) {
        skip();
        if (i >= n) break;
        QChar c = data[i];
        if (c.isLetter()) ++i;
        else c = last == QLatin1Char('M') ? QLatin1Char('L') : last == QLatin1Char('m') ? QLatin1Char('l') : last;
        if (!c.isLetter()) break;
        const bool relative = c.isLower();
        const QPointF from = relative ? at : QPointF();
        auto point = [&] {
            const double x = number(), y = number();
            return from + QPointF(x, y);
        };
        switch (c.toUpper().unicode()) {
        case 'M':
            at = start = point();
            path.moveTo(at);
            break;
        case 'L':
            at = point();
            path.lineTo(at);
            break;
        case 'H':
            at.setX(from.x() + number());
            path.lineTo(at);
            break;
        case 'V':
            at.setY(from.y() + number());
            path.lineTo(at);
            break;
        case 'C': {
            const QPointF a = point();
            control = point();
            at = point();
            path.cubicTo(a, control, at);
            break;
        }
        case 'S': {
            const QPointF a = QStringLiteral("CcSs").contains(last) ? at * 2 - control : at;
            control = point();
            at = point();
            path.cubicTo(a, control, at);
            break;
        }
        case 'Q':
            control = point();
            at = point();
            path.quadTo(control, at);
            break;
        case 'A': {
            // An arc of an ellipse without a tilt (none here has one), given by its ends: its middle first.
            double rx = std::abs(number()), ry = std::abs(number());
            number();
            const bool large = flag(), sweep = flag();
            const QPointF to = point();
            if (rx <= 0 || ry <= 0 || to == at) {
                path.lineTo(to);
                at = to;
                break;
            }
            const double x = (at.x() - to.x()) / 2, y = (at.y() - to.y()) / 2, big = x * x / (rx * rx) + y * y / (ry * ry);
            if (big > 1) {
                rx *= std::sqrt(big);
                ry *= std::sqrt(big);
            }
            const double below = rx * rx * y * y + ry * ry * x * x;
            const double f = (large == sweep ? -1 : 1) * std::sqrt(qMax(0.0, (rx * rx * ry * ry - below) / below));
            const QPointF middle(f * rx * y / ry + (at.x() + to.x()) / 2, -f * ry * x / rx + (at.y() + to.y()) / 2);
            auto angle = [&](const QPointF& p) { return qRadiansToDegrees(std::atan2(-(p.y() - middle.y()) / ry, (p.x() - middle.x()) / rx)); };
            const double a0 = angle(at);
            double sweepBy = angle(to) - a0;   // counterclockwise is positive to Qt, clockwise is SVG's sweep
            if (sweep && sweepBy > 0) sweepBy -= 360;
            if (!sweep && sweepBy < 0) sweepBy += 360;
            path.arcTo(QRectF(middle.x() - rx, middle.y() - ry, 2 * rx, 2 * ry), a0, sweepBy);
            at = to;
            break;
        }
        case 'Z':
            path.closeSubpath();
            at = start;
            break;
        default:
            return path;
        }
        last = c;
        if (c.toUpper() == QLatin1Char('Z') && more()) break;   // not a path
    }
    return path;
}

QString iconData(const QString& name)
{
    static const QHash<QString, const char*> shapes{
        // The ways to show a card.
        {QStringLiteral("bars"), "M5.5 19.5V12M12 19.5V4.5M18.5 19.5V9"},
        {QStringLiteral("hbars"), "M4.5 6h15M4.5 12h9M4.5 18h5.5"},
        {QStringLiteral("line"), "M4 17l5-6 4 3.500 7-8.500"},
        {QStringLiteral("area"), "M4 14.500l5-5.500 4 3.500 7-7.500V19.500H4z"},
        {QStringLiteral("donut"), "M4 12a8 8 0 1 0 16 0a8 8 0 1 0 -16 0M8.800 12a3.200 3.200 0 1 0 6.400 0a3.200 3.200 0 1 0 -6.400 0M12 4v4.800M18.900 16l-4.100-2.400"},
        {QStringLiteral("rings"), "M12 4a8 8 0 1 1 -7.600 5.500M12 8.700a3.300 3.300 0 1 1 -3.300 3.300"},
        {QStringLiteral("flame"), "M12.700 3.500c.7 3.700 5.800 6.200 5.800 11.300a6.500 6.500 0 0 1 -13 0c0-2.700 1.300-4.400 2.600-6 .3 1.400.9 2.200 1.800 2.700-.2-3 .9-6.200 2.800-8z"},
        {QStringLiteral("quote"), "M9.500 7C7 8 5 10 5 13.500V17h4.500v-4.500H7M18.500 7C16 8 14 10 14 13.500V17h4.500v-4.500H16"},
        {QStringLiteral("list"), "M9 6h11M9 12h11M9 18h11M4.500 6h.01M4.500 12h.01M4.500 18h.01"},
        {QStringLiteral("clock"), "M4 12a8 8 0 1 0 16 0a8 8 0 1 0 -16 0M12 7.5V12l3 2"},
        {QStringLiteral("page"), "M7 3.5h7l4 4V20.5h-11zM10 11h5M10 15h5"},
        {QStringLiteral("speed"), "M4.5 17a8.5 8.5 0 1 1 15 0M12 14l4-4.5"},
        {QStringLiteral("word"), "M4 18l4.5-12L13 18M5.6 14h5.8M14.4 15a2.9 2.9 0 1 0 5.8 0a2.9 2.9 0 1 0 -5.8 0M20.2 11.8V18"},
        {QStringLiteral("cards"), "M6 8h9a2 2 0 0 1 2 2v7a2 2 0 0 1 -2 2h-9a2 2 0 0 1 -2 -2v-7a2 2 0 0 1 2 -2zM8 5h10a2 2 0 0 1 2 2v8"},
        {QStringLiteral("mark"), "M9 14l7.5-8.5 3 2.7L12 17H9zM5 20h14"},
        {QStringLiteral("book"), "M12 6.5C10 5 7 4.7 4 5v13c3-.3 6 0 8 1.5 2-1.5 5-1.8 8-1.5V5c-3-.3-6 0-8 1.5zM12 6.5V19"},
        {QStringLiteral("calendar"), "M6.5 5.5h11a2.5 2.5 0 0 1 2.5 2.5v9a2.5 2.5 0 0 1 -2.5 2.5h-11a2.5 2.5 0 0 1 -2.5 -2.5v-9a2.5 2.5 0 0 1 2.5 -2.5zM4 10h16M8.5 3.5v4M15.5 3.5v4"},
        {QStringLiteral("check"), "M6 12.5l4 4 8-9"},
        {QStringLiteral("moon"), "M19 14.5A7.5 7.5 0 1 1 10.5 5a6 6 0 0 0 8.5 9.5z"},
        {QStringLiteral("sun"), "M8 12a4 4 0 1 0 8 0a4 4 0 1 0 -8 0M12 3.5v1.6M12 18.9v1.6M3.5 12h1.6M18.9 12h1.6M6 6l1.1 1.1M16.9 16.9l1.1 1.1M6 18l1.1-1.1M16.9 7.1l1.1-1.1"},
        {QStringLiteral("search"), "M5 10.5a5.5 5.5 0 1 0 11 0a5.5 5.5 0 1 0 -11 0M14.7 14.7L19.5 19.5"},
        {QStringLiteral("star"), "M12 4l2.4 5 5.4.7-4 3.8 1 5.4-4.8-2.6-4.8 2.6 1-5.4-4-3.8 5.4-.7z"},
        {QStringLiteral("world"), "M4 12a8 8 0 1 0 16 0a8 8 0 1 0 -16 0M4 12h16M12 4c2.4 2.2 3.4 5 3.4 8s-1 5.800-3.4 8c-2.4-2.200-3.400-5-3.400-8s1-5.800 3.400-8z"},
        {QStringLiteral("device"), "M5.500 5h13a1.500 1.500 0 0 1 1.500 1.500v8a1.500 1.500 0 0 1 -1.500 1.500h-13a1.500 1.500 0 0 1 -1.500 -1.500v-8a1.500 1.500 0 0 1 1.500 -1.500zM9 20h6M12 16v4"},
        {QStringLiteral("person"), "M8.500 8.500a3.500 3.500 0 1 0 7 0a3.500 3.500 0 1 0 -7 0M5 19.500c.6-3.600 3.400-5.500 7-5.500s6.400 1.900 7 5.500"},
        {QStringLiteral("done"), "M4 12a8 8 0 1 0 16 0a8 8 0 1 0 -16 0M8.500 12.500l2.500 2.500 4.500-5.500"},
        {QStringLiteral("answer"), "M5 5.500h14a1.500 1.500 0 0 1 1.500 1.500v8a1.500 1.500 0 0 1 -1.500 1.500h-7L8 20v-3.500H5a1.500 1.500 0 0 1 -1.500 -1.500V7a1.500 1.500 0 0 1 1.500 -1.500zM8 9.500h8M8 12.500h5"}};
    return QString::fromLatin1(shapes.value(name, ""));
}

QPainterPath iconPath(const QString& name)
{
    static QHash<QString, QPainterPath> made;
    const auto it = made.constFind(name);
    if (it != made.cend()) return *it;
    const QPainterPath p = svgPath(iconData(name));
    made.insert(name, p);
    return p;
}

QString iconOf(const Card& card)
{
    static const QHash<QString, QString> own{
        {QStringLiteral("reading.week"), QString()},
        {QStringLiteral("reading.pages"), QStringLiteral("page")},
        {QStringLiteral("reading.characters"), QStringLiteral("page")},
        {QStringLiteral("reading.speed"), QStringLiteral("speed")},
        {QStringLiteral("reading.month"), QStringLiteral("calendar")},
        {QStringLiteral("reading.calendar"), QStringLiteral("calendar")},
        {QStringLiteral("reading.weekdays"), QStringLiteral("calendar")},
        {QStringLiteral("reading.byBook"), QStringLiteral("book")},
        {QStringLiteral("reading.byLanguage"), QStringLiteral("world")},
        {QStringLiteral("reading.byDevice"), QStringLiteral("device")},
        {QStringLiteral("reading.byAuthor"), QStringLiteral("person")},
        {QStringLiteral("books.finished"), QStringLiteral("done")},
        {QStringLiteral("books.library"), QStringLiteral("world")},
        {QStringLiteral("words.lookups"), QStringLiteral("search")},
        {QStringLiteral("words.starred"), QStringLiteral("star")},
        {QStringLiteral("words.byBook"), QStringLiteral("book")},
        {QStringLiteral("words.byLanguage"), QStringLiteral("world")},
        {QStringLiteral("notes.byBook"), QStringLiteral("book")},
        {QStringLiteral("devices.list"), QStringLiteral("device")}};
    if (const auto it = own.constFind(card.id); it != own.cend()) return *it;
    const QString part = card.id.section(QLatin1Char('.'), 0, 0);
    if (part == QLatin1String("books")) return QStringLiteral("book");
    if (part == QLatin1String("words")) return QStringLiteral("word");
    if (part == QLatin1String("practice")) return QStringLiteral("cards");
    if (part == QLatin1String("notes")) return QStringLiteral("mark");
    if (part == QLatin1String("translation")) return QStringLiteral("answer");
    return QStringLiteral("clock");
}

// ---------------------------------------------------------------- the places

namespace {

struct Size {
    int usual;     // columns of twelve
    int wide;      // when it is made wide
    double least;  // the pixels it needs
};

Size sizeOf(const Placed& c)
{
    static const QHash<QString, Size> special{
        {QStringLiteral("rings"), {4, 5, 330}},  {QStringLiteral("week"), {4, 6, 290}},   {QStringLiteral("flame"), {3, 6, 236}},
        {QStringLiteral("covers"), {4, 5, 330}}, {QStringLiteral("trend"), {3, 6, 210}},  {QStringLiteral("word"), {4, 6, 280}},
        {QStringLiteral("month"), {4, 5, 340}},  {QStringLiteral("clock"), {4, 6, 270}},  {QStringLiteral("practice"), {3, 6, 230}},
        {QStringLiteral("calendar"), {6, 8, 430}}, {QStringLiteral("quote"), {4, 6, 270}}, {QStringLiteral("number"), {3, 6, 190}}};
    if (const auto it = special.constFind(c.style); it != special.cend()) return *it;
    if (c.style == QLatin1String("list")) return {4, 6, 300};
    if (c.style == QLatin1String("donut")) return {3, 6, 270};
    if (c.style == QLatin1String("hbars")) return {3, 6, 250};
    return {4, 8, 250};
}

}  // namespace

double gapBetween(bool phone) { return phone ? 12 : 16; }
bool isNarrow(double width, bool phone) { return phone && width < 600; }
bool fitsHalf(const QString& style)
{
    static const QStringList whole{QStringLiteral("rings"), QStringLiteral("covers"), QStringLiteral("month"), QStringLiteral("calendar"), QStringLiteral("practice"),
                                   QStringLiteral("list"), QStringLiteral("week"), QStringLiteral("hbars")};
    return !whole.contains(style);
}

bool roomForHalves(double width, double textScale) { return width / textScale >= 300; }

Places arrange(const QList<Placed>& cards, double width, bool phone, double textScale)
{
    Places out;
    const double gap = gapBetween(phone);
    const bool narrow = isNarrow(width, phone);
    const int cols = narrow ? 2 : qBound(1, int((width + gap) / (82 + gap)), 12);
    const double col = (width - (cols - 1) * gap) / cols;
    out.columns = cols;
    const int n = int(cards.size());
    QList<int> wants, needs;
    for (const Placed& c : cards) {
        if (narrow) {
            wants << (c.wide || !fitsHalf(c.style) || !roomForHalves(width, textScale) ? 2 : 1);
            needs << wants.last();
            continue;
        }
        const Size s = sizeOf(c);
        const int need = qBound(1, int(std::ceil((s.least * (1 + (textScale - 1) * 0.6) + gap) / (col + gap))), cols);
        needs << need;
        wants << qBound(need, qRound((c.wide ? s.wide : s.usual) * cols / 12.0), cols);
    }
    double y = 0;
    for (int i = 0; i < n;) {
        // A row: as many as fit, the last of them by moving together a little.
        int sum = wants[i], least = needs[i], j = i + 1;
        while (j < n) {
            const bool fits = sum + wants[j] <= cols;
            if (!fits && (narrow || least + needs[j] > cols || sum + wants[j] - cols > 2)) break;
            sum += wants[j];
            least += needs[j];
            ++j;
            if (!fits) break;
        }
        QList<int> spans = wants.mid(i, j - i);
        const bool last = j >= n;
        while (sum > cols) {   // together: the one with the most room to give first
            int most = -1;
            for (int k = 0; k < spans.size(); ++k)
                if (spans[k] > needs[i + k] && (most < 0 || spans[k] - needs[i + k] > spans[most] - needs[i + most])) most = k;
            if (most < 0) break;
            --spans[most];
            --sum;
        }
        if (sum < cols && (!last || cols - sum <= 2 || narrow)) {   // apart, to the edge: each in its measure
            while (sum < cols) {
                int most = 0;
                for (int k = 1; k < spans.size(); ++k)
                    if (double(spans[k]) / wants[i + k] < double(spans[most]) / wants[i + most] - 1e-9) most = k;
                if (narrow && spans.size() == 1 && (last || cards[i].half)) break;   // a half alone: the last one, or chosen so
                ++spans[most];
                ++sum;
            }
        }
        double x = 0, height = 0;
        const int first = int(out.rects.size());
        for (int k = 0; k < spans.size(); ++k) {   // (measured as wide as they are drawn: on whole pixels)
            const double wide = spans[k] * (col + gap) - gap, left = std::round(x), right = std::round(x + wide);
            out.rects << QRectF(left, y, right - left, 0);
            height = qMax(height, tileHeight(*cards[i + k].card, cards[i + k].style, right - left, phone, textScale));
            x += wide + gap;
        }
        for (int k = first; k < out.rects.size(); ++k) out.rects[k].setHeight(std::ceil(height));
        height = std::ceil(height);
        y += height + gap;
        i = j;
    }
    out.height = n ? y - gap : 0;
    return out;
}

}  // namespace core::stats
