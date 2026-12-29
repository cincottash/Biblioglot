// The filters at the left of a long list of books, every one in view with its number of books (the approved drawing of
// 2026-12-29, "B: A Panel at the Left"): a click on an entry shows only those, a second one leaves them out, a third one
// turns it off again. What is chosen and counted is core/services/BookFacets' part.
#pragma once

#include "Theme.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QWidget>

class QVBoxLayout;

namespace core {
class BookFacets;
}

class FilterPanel : public QWidget {
    Q_OBJECT
public:
    struct Entry {
        int id = 0;                // in the facets
        QString name;
        int total = 0;             // of the whole list: those with the most show first
        bool last = false;         // "Not Known": behind the others, only among all of them
        bool first = false;        // shows before More is clicked, however few it has: the languages of the reader's own books
    };
    struct Group {
        QString title, hint;
        QString more;              // "More Languages"; empty: all entries show
        int few = 4;               // so many before More is clicked
        bool ordered = false;      // the entries' own order counts (centuries, levels)
        QList<Entry> entries;
    };
    FilterPanel(core::BookFacets* facets, const Theme& theme, QWidget* parent = nullptr);

    void setGroups(const QList<Group>& groups);
    void setBelow(QWidget* w);                 // under the last group
    void refresh();                            // the counts and what is chosen
    void build();                              // the entries again: each one chosen shows
    static constexpr int kWidth = 244;

signals:
    void changed();                            // something was chosen or turned off

private:
    core::BookFacets* m_facets;
    Theme m_theme;
    QList<Group> m_groups;
    QSet<QString> m_open;                      // titles of the groups showing all their entries
    class QScrollArea* m_scroll;
    QWidget* m_body = nullptr;
    QWidget* m_below = nullptr;
    QList<class FilterEntry*> m_entries;
};
