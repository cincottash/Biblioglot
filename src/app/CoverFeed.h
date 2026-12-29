// Covers out of the books' own files for a list of books on the screen (core/services/FileCovers): those showing are read
// first, from the top, then the next ones below; each is drawn as it arrives. What was scrolled past is left out.
#pragma once

#include "core/services/FileCovers.h"

#include <QPair>

class QAbstractItemView;
class QModelIndex;
class QTimer;

class CoverFeed : public QObject {
    Q_OBJECT
public:
    explicit CoverFeed(QAbstractItemView* view);

    // For the view's delegate: the cover of a row's file (RoleFile), about `height` pixels high; null while there is none.
    QImage cover(const QModelIndex& row, int height);
    core::FileCovers* covers() { return &m_covers; }
    QPair<int, int> rowsOnScreen() const;            // the first and the last, {0, -1} when there are none

private:
    void look();

    QAbstractItemView* m_view;
    core::FileCovers m_covers;
    QTimer* m_timer;
    int m_height = 0;
};
