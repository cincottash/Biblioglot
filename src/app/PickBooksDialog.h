// Add Books From Library: the books to put into a collection, ticked in one list (the owner's request, 2026-12-29: "after I
// create a collection, within the collection menu, there should be a add books from library to collection option"). The
// library's own books and those of the folders kept on this computer, from A to Z, as LibraryRows lists them: tens of
// thousands scroll and are ticked at once. What is in the collection already isn't offered. Ticks stay through searches.
#pragma once

#include "Theme.h"

#include <QDialog>
#include <QSet>

#include <functional>

namespace core {
class LocalCatalog;
}
class LibraryRows;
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
    // the folders' books the library has a row for.
    void leaveOut(const QSet<int>& books, int collection, const QSet<qint64>& opened);
    void reload();

    QList<int> picked() const { return {m_picked.cbegin(), m_picked.cend()}; }   // a folder's book by its negated number
    int shown() const;
    void setSearch(const QString& text);
    void setPicked(int row, bool on);
    void pickAllShown(bool on);
    QListView* list() const { return m_list; }

private:
    void toggle(int row, bool range);
    void update();

    QAbstractItemModel* m_books;
    LibraryRows* m_rows;
    Theme m_theme;
    QSet<int> m_picked;
    QSet<int> m_without;
    QSet<qint64> m_opened;
    int m_collection = 0;
    int m_lastRow = -1;         // for a range with Shift
    bool m_lastOn = true;

    QLineEdit* m_search;
    QCheckBox* m_all;
    QListView* m_list;
    QLabel *m_empty, *m_count;
    QPushButton* m_add;
    class PickDelegate* m_delegate;
};
