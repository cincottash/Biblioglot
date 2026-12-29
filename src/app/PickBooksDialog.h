// Add Books From Library: the books to put into a collection, ticked in one list (the owner's request, 2026-12-29: "after I
// create a collection, within the collection menu, there should be a add books from library to collection option"). The
// library's own books and those of the folders kept on this computer, from A to Z, as LibraryRows lists them: tens of
// thousands scroll and are ticked at once. What is in the collection already isn't offered. Ticks stay through searches.
// At the left the filters (the approved drawing of 2026-12-29; the owner: "i dont want to add ALL the books to the
// collection"): where a book is from, its language, topic, period, reading level, popularity and status.
#pragma once

#include "Theme.h"

#include "core/services/BookFacets.h"

#include <QDialog>
#include <QHash>
#include <QSet>

#include <functional>

namespace core {
class LocalCatalog;
}
class CoverFeed;
class FilterPanel;
class LibraryRows;
class ListFetchRow;
class QAbstractItemModel;
class QCheckBox;
class QLabel;
class QLineEdit;
class QListView;
class QPushButton;

class PickBooksDialog : public QDialog {
    Q_OBJECT
public:
    // `books`: the library's own model (LibraryRole); it may be filled again while this is open, then reload().
    PickBooksDialog(const QString& collection, QAbstractItemModel* books, core::LocalCatalog* catalog, const Theme& theme, QWidget* parent = nullptr);

    void setCovers(std::function<QByteArray(int id)> cover);
    // Those in the collection already: the library's books, and the folders' by the collection's number there; `opened`:
    // the folders' books the library has a row for, and that row's book. Needed before it is shown.
    void leaveOut(const QSet<int>& books, int collection, const QHash<qint64, int>& opened);
    void reload();
    // The filters, for tests: an entry by its key ("lang:es", "topic:Novels", "from:0", "period:19", "level:2", "read:0").
    int filterEntry(const QString& key) const { return m_entryOf.value(key, -1); }
    void setFilter(const QString& key, core::BookFacets::Choice c);
    const core::BookFacets& facets() const { return m_facets; }
    FilterPanel* panel() const { return m_panel; }

    QList<int> picked() const { return {m_picked.cbegin(), m_picked.cend()}; }   // a folder's book by its negated number
    int shown() const;
    void setSearch(const QString& text);
    void setPicked(int row, bool on);
    void pickAllShown(bool on);
    QListView* list() const { return m_list; }

private:
    void toggle(int row, bool range);
    void update();
    void readFilters();         // which entries there are, and what is known about each book
    void filtersChanged();

    QAbstractItemModel* m_books;
    LibraryRows* m_rows;
    Theme m_theme;
    QSet<int> m_picked;
    QSet<int> m_without;
    QHash<qint64, int> m_opened;
    int m_collection = 0;
    bool m_filled = false;
    int m_lastRow = -1;         // for a range with Shift
    bool m_lastOn = true;

    QLineEdit* m_search;
    QCheckBox* m_all;
    QListView* m_list;
    QLabel *m_empty, *m_count;
    QPushButton *m_add, *m_clear;
    class PickDelegate* m_delegate;

    core::LocalCatalog* m_catalog;
    core::BookFacets m_facets;
    QHash<QString, int> m_entryOf;                 // key -> entry
    QHash<QString, core::BookFacets::Choice> m_chosen;   // by key: kept when the entries are made again
    FilterPanel* m_panel;
    ListFetchRow* m_fetch = nullptr;
    CoverFeed* m_feed;
};
