#include "FilterPanel.h"

#include "core/services/BookFacets.h"

#include <QAbstractButton>
#include <QCollator>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>

using core::BookFacets;

// One entry: the tick (or the cross), its name and its number of books.
class FilterEntry : public QAbstractButton {
public:
    BookFacets* facets;
    const Theme* theme;
    int id;

    FilterEntry(BookFacets* f, const Theme* t, const FilterPanel::Entry& e, QWidget* parent) : QAbstractButton(parent), facets(f), theme(t), id(e.id)
    {
        setText(e.name);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        setProperty("elides", true);
        setProperty("testId", "filterEntry");
    }
    QSize sizeHint() const override { return {120, qMax(27, fontMetrics().height() + 8)}; }
    QString number() const { return QLocale().toString(facets->count(id)); }
    void refresh()
    {
        const BookFacets::Choice c = facets->choice(id);
        setProperty("choice", int(c));
        setAccessibleName(c == BookFacets::Only      ? FilterPanel::tr("%1, shown only, %2 books").arg(text(), number())
                          : c == BookFacets::Without ? FilterPanel::tr("%1, left out, %2 books").arg(text(), number())
                                                     : FilterPanel::tr("%1, %2 books").arg(text(), number()));
        const QString name = fontMetrics().horizontalAdvance(text()) > nameWidth() ? text() + QLatin1Char('\n') : QString();
        setToolTip(name + (c == BookFacets::Only      ? FilterPanel::tr("Only these are shown. Click again to leave them out instead.")
                           : c == BookFacets::Without ? FilterPanel::tr("These are left out. Click again to turn this filter off.")
                                                      : FilterPanel::tr("Click to show only these, twice to leave them out.")));
        update();
    }

protected:
    int nameWidth() const { return width() - 27 - 8 - fontMetrics().horizontalAdvance(number()) - 6; }
    void resizeEvent(QResizeEvent* e) override
    {
        QAbstractButton::resizeEvent(e);
        refresh();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const BookFacets::Choice c = facets->choice(id);
        const QColor no = theme->dark ? QColor(0xfc, 0xa5, 0xa5) : QColor(0xb4, 0x23, 0x18);
        if (underMouse() || hasFocus()) {
            QColor over = theme->fg;
            over.setAlphaF(0.07f);
            p.setPen(hasFocus() ? QPen(theme->accent, 1) : QPen(Qt::NoPen));
            p.setBrush(over);
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        const QRectF box(4, height() / 2.0 - 8.5, 17, 17);
        QColor tint = no;
        tint.setAlphaF(0.2f);
        p.setPen(QPen(c == BookFacets::Only ? theme->accent : c == BookFacets::Without ? no : theme->muted, 1.5));
        p.setBrush(c == BookFacets::Only ? QBrush(theme->accent) : c == BookFacets::Without ? QBrush(tint) : QBrush(theme->input));
        p.drawRoundedRect(box, 5, 5);
        p.setBrush(Qt::NoBrush);
        if (c == BookFacets::Only) {
            p.setPen(QPen(theme->accentFg, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF{QPointF(box.left() + 4.2, box.top() + 8.9), QPointF(box.left() + 7.4, box.top() + 12.1), QPointF(box.left() + 13, box.top() + 5.4)});
        } else if (c == BookFacets::Without) {
            p.setPen(QPen(no, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(box.left() + 5, box.top() + 5), QPointF(box.right() - 5, box.bottom() - 5));
            p.drawLine(QPointF(box.right() - 5, box.top() + 5), QPointF(box.left() + 5, box.bottom() - 5));
        }
        // Nothing left of it: pale, and still there to be turned off.
        const bool none = facets->count(id) == 0 && c == BookFacets::Off;
        p.setPen(c == BookFacets::Without ? no : none ? theme->muted : theme->fg);
        const QRect text(31, 0, nameWidth(), height());
        p.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(this->text(), Qt::ElideRight, text.width()));
        p.setPen(theme->muted);
        p.drawText(rect().adjusted(0, 0, -6, 0), Qt::AlignRight | Qt::AlignVCenter, number());
    }
};

FilterPanel::FilterPanel(BookFacets* facets, const Theme& theme, QWidget* parent) : QWidget(parent), m_facets(facets), m_theme(theme)
{
    setProperty("testId", "filterPanel");
    setFixedWidth(kWidth);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    m_scroll = new QScrollArea;
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    lay->addWidget(m_scroll);
}

void FilterPanel::setGroups(const QList<Group>& groups)
{
    m_groups = groups;
    build();
}

void FilterPanel::setBelow(QWidget* w)
{
    delete m_below;
    m_below = w;
    build();
}

void FilterPanel::build()
{
    const int at = m_scroll->verticalScrollBar()->value();
    if (m_below) m_below->setParent(this);
    m_entries.clear();
    if (QWidget* old = m_scroll->takeWidget()) {
        old->setParent(nullptr);
        old->deleteLater();   // the click that led here came from one of its buttons
    }
    m_body = new QWidget;
    m_body->setAutoFillBackground(false);
    auto* lay = new QVBoxLayout(m_body);
    lay->setContentsMargins(0, 0, 10, 6);
    lay->setSpacing(1);
    QCollator byName;
    byName.setCaseSensitivity(Qt::CaseInsensitive);
    byName.setNumericMode(true);
    bool first = true;
    for (const Group& g : std::as_const(m_groups)) {
        if (g.entries.isEmpty()) continue;
        if (!first) lay->addSpacing(10);
        first = false;
        auto* title = new QLabel(g.title);
        title->setObjectName(QStringLiteral("Muted"));
        title->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: 600; letter-spacing: 0.5px; padding: 0 0 2px 4px;"));
        title->setToolTip(g.hint);
        title->setProperty("testId", "filterGroup");
        lay->addWidget(title);
        // The most numerous ones, and each one chosen; all of them after More, by name or in their own order.
        const bool open = g.more.isEmpty() || m_open.contains(g.title);
        QList<Entry> byTotal = g.entries;
        std::stable_sort(byTotal.begin(), byTotal.end(), [](const Entry& a, const Entry& b) { return a.last != b.last ? b.last : a.total > b.total; });
        QList<Entry> likely = byTotal;
        std::stable_sort(likely.begin(), likely.end(), [](const Entry& a, const Entry& b) { return a.first && !b.first; });
        QSet<int> show;
        for (qsizetype k = 0; k < likely.size(); ++k)
            if (open || (k < g.few && !likely.at(k).last) || m_facets->choice(likely.at(k).id) != BookFacets::Off) show.insert(likely.at(k).id);
        QList<Entry> entries = g.ordered ? g.entries : byTotal;
        if (open && !g.ordered && !g.more.isEmpty())
            std::stable_sort(entries.begin(), entries.end(), [&](const Entry& a, const Entry& b) { return a.last != b.last ? b.last : byName.compare(a.name, b.name) < 0; });
        for (const Entry& e : std::as_const(entries)) {
            if (!show.contains(e.id)) continue;
            auto* w = new FilterEntry(m_facets, &m_theme, e, m_body);
            connect(w, &QAbstractButton::clicked, this, [this, id = e.id] {
                const BookFacets::Choice c = m_facets->choice(id);
                m_facets->choose(id, c == BookFacets::Off ? BookFacets::Only : c == BookFacets::Only ? BookFacets::Without : BookFacets::Off);
                emit changed();
            });
            lay->addWidget(w);
            m_entries << w;
        }
        if (!g.more.isEmpty() && g.entries.size() > g.few) {
            auto* more = new QPushButton(open ? tr("Show Fewer") : g.more);
            more->setObjectName(QStringLiteral("Link"));
            more->setCursor(Qt::PointingHandCursor);
            more->setAutoDefault(false);
            more->setStyleSheet(QStringLiteral("padding: 2px 0 2px 31px;"));
            more->setProperty("testId", "filterMore");
            connect(more, &QPushButton::clicked, this, [this, title = g.title, open] {
                if (open) m_open.remove(title);
                else m_open.insert(title);
                build();
            });
            lay->addWidget(more);
        }
    }
    if (m_below) {
        if (!first) lay->addSpacing(14);
        lay->addWidget(m_below);
        m_below->setVisible(m_below->property("wanted").toBool());
    }
    lay->addStretch(1);
    m_scroll->setWidget(m_body);
    m_body->show();
    refresh();
    m_scroll->verticalScrollBar()->setValue(at);
}

void FilterPanel::refresh()
{
    for (FilterEntry* e : std::as_const(m_entries)) e->refresh();
}
