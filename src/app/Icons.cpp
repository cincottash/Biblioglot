#include "Icons.h"

#include <QGuiApplication>
#include <QHash>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSvgRenderer>

namespace icons {

namespace {

const QHash<QString, QString>& shapes()
{
    static const QHash<QString, QString> s = {
        {"back", "<path d='M15 5l-7 7 7 7'/>"},
        {"search", "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4.5 4.5'/>"},
        {"info", "<circle cx='12' cy='12' r='8.5'/><path d='M12 11.2v5M12 7.9h.01'/>"},
        {"toc", "<path d='M8 6h12M8 12h12M8 18h12M4 6h.01M4 12h.01M4 18h.01'/>"},
        {"bookmark", "<path d='M7 4h10v16l-5-4-5 4z'/>"},
        // Go to Latest Bookmark: a bookmark with an arrow on it.
        {"bookmarkGo", "<path d='M7 4h10v16l-5-4-5 4z'/><path d='M9.5 10h5M12.5 8l2 2-2 2'/>"},
        {"panel", "<rect x='3.5' y='4.5' width='17' height='15' rx='2.5'/><path d='M14.5 4.5v15'/>"},
        {"commands", "<rect x='3.5' y='5.5' width='17' height='13' rx='2.5'/><path d='M7 10l3 2-3 2M12 14h5'/>"},
        {"fullscreen", "<path d='M4 9V5.5A1.5 1.5 0 015.5 4H9M15 4h3.5A1.5 1.5 0 0120 5.5V9M20 15v3.5a1.5 1.5 0 01-1.5 1.5H15M9 20H5.5A1.5 1.5 0 014 18.5V15'/>"},
        {"exitFullscreen", "<path d='M9 4v3.5A1.5 1.5 0 017.5 9H4M20 9h-3.5A1.5 1.5 0 0115 7.5V4M15 20v-3.5a1.5 1.5 0 011.5-1.5H20M4 15h3.5A1.5 1.5 0 019 16.5V20'/>"},
        // A panel made bigger or smaller (two diagonal arrows, out or in): not the full screen's corners, so the two
        // buttons side by side aren't mistaken for each other (the owner's report, 2026-11-25).
        {"expand", "<path d='M14 4h6v6M20 4l-6.5 6.5M10 20H4v-6M4 20l6.5-6.5'/>"},
        {"collapse", "<path d='M20 4l-6.5 6.5M13.5 5v5.5H19M4 20l6.5-6.5M10.5 19v-5.5H5'/>"},
        // An order's direction (the Word List's Sort): up, ascending (A to Z); down, descending (Z to A).
        {"sortUp", "<path d='M12 19V5M6.5 10.5L12 5l5.5 5.5'/>"},
        {"sortDown", "<path d='M12 5v14M6.5 13.5L12 19l5.5-5.5'/>"},
        {"chevronLeft", "<path d='M14.5 6l-6 6 6 6'/>"},
        {"chevronRight", "<path d='M9.5 6l6 6-6 6'/>"},
        {"close", "<path d='M6 6l12 12M18 6L6 18'/>"},
        {"open", "<path d='M4 7.5A1.5 1.5 0 015.5 6H10l2 2h6.5A1.5 1.5 0 0120 9.5v8a1.5 1.5 0 01-1.5 1.5h-13A1.5 1.5 0 014 17.5z'/>"},
        {"more", "<circle cx='6' cy='12' r='1.2'/><circle cx='12' cy='12' r='1.2'/><circle cx='18' cy='12' r='1.2'/>"},
        {"theme", "<circle cx='12' cy='12' r='7.5'/><path d='M12 4.5a7.5 7.5 0 010 15z' fill='COLOR'/>"},
        {"grid", "<rect x='4' y='4' width='6.5' height='6.5' rx='1.2'/><rect x='13.5' y='4' width='6.5' height='6.5' rx='1.2'/><rect x='4' y='13.5' width='6.5' height='6.5' rx='1.2'/><rect x='13.5' y='13.5' width='6.5' height='6.5' rx='1.2'/>"},
        {"list", "<path d='M8 6h12M8 12h12M8 18h12'/><circle cx='4.5' cy='6' r='0.8'/><circle cx='4.5' cy='12' r='0.8'/><circle cx='4.5' cy='18' r='0.8'/>"},
        {"speaker", "<path d='M4 9.5v5h3.5L12 18V6L7.5 9.5z'/><path d='M15.5 9a4 4 0 010 6M18 6.5a7.5 7.5 0 010 11'/>"},
        // A window with a side panel and an arrow: move the panel to the left, or to the right.
        {"sideLeft", "<rect x='3.5' y='5' width='17' height='14' rx='1.5'/><path d='M9 5v14'/><path d='M15.5 9.5L13 12l2.5 2.5'/>"},
        {"sideRight", "<rect x='3.5' y='5' width='17' height='14' rx='1.5'/><path d='M15 5v14'/><path d='M8.5 9.5L11 12l-2.5 2.5'/>"},
        // Two sliders: the read-aloud settings beside the speaker (speed, volume, voice).
        {"tune", "<path d='M4 8h8M16 8h4M4 16h3M11 16h9'/><circle cx='14' cy='8' r='2'/><circle cx='9' cy='16' r='2'/>"},
        // A padlock, shut or open: the statistics cards locked in place, or free to drag.
        {"lock", "<rect x='5' y='11' width='14' height='9.5' rx='2'/><path d='M8 11V8a4 4 0 018 0v3'/>"},
        {"unlock", "<rect x='5' y='11' width='14' height='9.5' rx='2'/><path d='M8 11V8a4 4 0 017.6-1.7'/>"},
        {"book", "<path d='M5 4.5h9.5a2 2 0 012 2V20H7a2 2 0 01-2-2z'/><path d='M5 18a2 2 0 012-2h9.5M19 7v13'/>"},
        // Two pages side by side (an open book), and flashcards (two cards, one behind the other).
        {"spread", "<rect x='2.5' y='5' width='8.5' height='14' rx='1.2'/><rect x='13' y='5' width='8.5' height='14' rx='1.2'/><path d='M5 9h3.5M5 12h3.5M5 15h3.5M15.5 9H19M15.5 12H19M15.5 15H19'/>"},
        {"cards", "<rect x='3.5' y='7.5' width='13' height='12' rx='2'/><path d='M7.5 4.5h11a2 2 0 012 2v9'/><path d='M7.5 13.5h5'/>"},
        // Translate (a character and an A, as translation tools draw it), and swap (two arrows, each way).
        {"translate", "<path d='M3.5 5.5h9M8 3.5v2M5.5 5.5c.8 3 3 5.6 6 6.8M10.5 5.5c-.8 3-3 5.6-6.5 6.8'/><path d='M12.5 20.5l4-9.5 4 9.5M14 17h5'/>"},
        {"swap", "<path d='M4 8h14M14.5 4.5L18 8l-3.5 3.5M20 16H6M9.5 12.5L6 16l3.5 3.5'/>"},
        // Back to what was there before (Show Original, after Ask Gemini): a curved arrow, as Undo draws it.
        {"undo", "<path d='M9 14L4 9l5-5'/><path d='M4 9h10.5a5.5 5.5 0 010 11H11'/>"},
        // Speak: a microphone, and a tick for the words that were clear.
        {"mic", "<rect x='9' y='3.5' width='6' height='11' rx='3'/><path d='M5.5 11.5a6.5 6.5 0 0013 0M12 18v3'/>"},
        {"check", "<path d='M5 12.5l4.5 4.5L19 7.5'/>"},
        // Kept on this computer only, synced, audiobooks, and the audiobook player's buttons.
        {"computer", "<rect x='3.5' y='4.5' width='17' height='12' rx='1.8'/><path d='M12 16.5v3.5M8 20h8'/>"},
        {"cloud", "<path d='M7 18.5a4 4 0 01-.6-7.95A5.6 5.6 0 0117.2 9.1 4.7 4.7 0 0116.8 18.5z'/>"},
        {"headphones", "<path d='M4.5 17v-4a7.5 7.5 0 0115 0v4'/><rect x='3.5' y='14' width='4' height='6' rx='1.6'/><rect x='16.5' y='14' width='4' height='6' rx='1.6'/>"},
        {"play", "<path d='M8 5.5l10.5 6.5L8 18.5z'/>"},
        {"pause", "<path d='M9 5.5v13M15 5.5v13'/>"},
        {"previousChapter", "<path d='M6 5.5v13M18.5 6v12l-9-6z'/>"},
        {"nextChapter", "<path d='M18 5.5v13M5.5 6v12l9-6z'/>"},
        {"skipBack", "<path d='M4.5 4.5v5h5'/><path d='M5.2 9.5A7.6 7.6 0 1112 19.6 7.6 7.6 0 014.7 14.4'/>"},
        {"skipOn", "<path d='M19.5 4.5v5h-5'/><path d='M18.8 9.5A7.6 7.6 0 1012 19.6 7.6 7.6 0 0019.3 14.4'/>"},
        {"moon", "<path d='M19.5 14.2A8 8 0 019.8 4.5a8 8 0 109.7 9.7z'/>"},
    };
    return s;
}

}  // namespace

QIcon icon(const char* name, const QColor& color, int size)
{
    // Drawn once each: a list asks for its marks at every paint.
    static QHash<QString, QIcon> drawn;
    const QString key = QString::fromLatin1(name) + color.name() + QString::number(size);
    if (const auto it = drawn.constFind(key); it != drawn.constEnd()) return *it;
    const QString body = shapes().value(QString::fromLatin1(name));
    const QString svg = QStringLiteral("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='%1' "
                                       "stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
                            .arg(color.name(), QString(body).replace(QLatin1String("COLOR"), color.name()));
    QSvgRenderer r(svg.toUtf8());
    QIcon ic;
    for (qreal dpr : {1.0, 1.5, 2.0}) {
        QPixmap pm(QSize(qRound(size * dpr), qRound(size * dpr)));
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        r.render(&p);
        p.end();
        pm.setDevicePixelRatio(dpr);
        ic.addPixmap(pm);
    }
    if (drawn.size() > 500) drawn.clear();   // themes tried one after the other
    drawn.insert(key, ic);
    return ic;
}

QIcon dot(const QColor& color, const QColor& ring)
{
    QPixmap pm(32, 32);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(ring.isValid() ? QPen(ring, 1.6) : Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QRectF(2, 2, 12, 12));
    p.end();
    return QIcon(pm);
}

QIcon sparkle()
{
    QPixmap pm(32, 32);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    // Four points with curved sides, over the dot's square (2..14): the same weight beside Highlight's dot.
    QPainterPath star;
    star.moveTo(8, 1.5);
    star.quadTo(8.7, 7.3, 14.5, 8);
    star.quadTo(8.7, 8.7, 8, 14.5);
    star.quadTo(7.3, 8.7, 1.5, 8);
    star.quadTo(7.3, 7.3, 8, 1.5);
    QLinearGradient g(QPointF(2, 14), QPointF(14, 2));
    g.setColorAt(0, QColor(0x4f, 0x8c, 0xf7));
    g.setColorAt(1, QColor(0xa7, 0x7b, 0xe8));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(star);
    p.end();
    return QIcon(pm);
}

}  // namespace icons
