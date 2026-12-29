#include "CoverFeed.h"

#include "LibraryRows.h"

#include <QAbstractItemView>
#include <QScrollBar>
#include <QTimer>

CoverFeed::CoverFeed(QAbstractItemView* view) : QObject(view), m_view(view), m_timer(new QTimer(this))
{
    // A look at what the screen shows, a moment after it asked for something or was scrolled: while thousands of books rush
    // by, only those of that moment are ever waited for.
    m_timer->setSingleShot(true);
    m_timer->setInterval(40);
    connect(m_timer, &QTimer::timeout, this, &CoverFeed::look);
    auto soon = [this] {
        if (m_height > 0 && !m_timer->isActive()) m_timer->start();
    };
    connect(&m_covers, &core::FileCovers::asked, this, soon);
    connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, soon);
    connect(&m_covers, &core::FileCovers::ready, this, [this](const QString& path) {
        const auto [first, last] = rowsOnScreen();
        for (int r = first; r <= last; ++r) {
            const QModelIndex i = m_view->model()->index(r, 0);
            if (i.data(RoleFile).toString() == path) m_view->viewport()->update(m_view->visualRect(i));
        }
    });
}

QImage CoverFeed::cover(const QModelIndex& row, int height)
{
    m_height = height;
    return m_covers.cover(row.data(RoleFile).toString(), height);
}

QPair<int, int> CoverFeed::rowsOnScreen() const
{
    const QAbstractItemModel* m = m_view->model();
    const int n = m ? m->rowCount() : 0, height = m_view->viewport()->height();
    // Rows go down the screen in their order: found by halves among tens of thousands.
    auto firstWhere = [&](auto test) {
        int low = 0, high = n;
        while (low < high) {
            const int middle = (low + high) / 2;
            if (test(m_view->visualRect(m->index(middle, 0)))) high = middle;
            else low = middle + 1;
        }
        return low;
    };
    const int first = firstWhere([](const QRect& r) { return r.bottom() >= 0; });
    const int after = firstWhere([height](const QRect& r) { return r.top() >= height; });
    return {first, after - 1};
}

void CoverFeed::look()
{
    if (!m_view->isVisible() || m_height <= 0) return;
    const auto [first, last] = rowsOnScreen();
    const int n = m_view->model() ? m_view->model()->rowCount() : 0, more = last - first + 1;
    QStringList paths;
    auto add = [&](int from, int to) {
        for (int r = qMax(0, from); r <= qMin(n - 1, to); ++r) {
            const QModelIndex i = m_view->model()->index(r, 0);
            if (!i.data(RoleHasCover).toBool() && !i.data(RoleMissing).toBool()) paths << i.data(RoleFile).toString();
        }
    };
    add(first, last);
    add(last + 1, last + more);
    add(first - more / 2, first - 1);
    m_covers.expect(paths, m_height);
}
