// The library's own books and the folders kept on this computer only (core/services/LocalCatalog) in one list for the
// library's covers and list (the owner's request, 2026-12-28: all of Project Gutenberg "mixed into all books"): 78,000 rows
// of which only those on the screen are read. The library's rows come from its own model, filtered and in its order; the
// folders' are looked up here, with the same roles. A folder's book is known by its number in the catalog, negated.
#pragma once

#include "core/services/LocalCatalog.h"

#include <QAbstractTableModel>
#include <QCache>
#include <QHash>
#include <QIcon>
#include <QPointer>
#include <QSet>

#include <functional>

class QPainter;
struct Theme;

enum LibraryRole {
    RoleId = Qt::UserRole + 1,
    RoleAuthor,
    RoleProgress,
    RoleFinished,
    RoleStarted,
    RoleMissing,
    RoleLang,
    RoleSearch,
    RoleRecent,
    RoleAdded,
    RoleHasCover,
    RoleCollections,
    RoleOnDrive,   // a book only on Google Drive (Sync): what its tile says instead of its progress
    RoleLocal,     // kept on this computer only
    RoleAudio,     // an audiobook
    RoleFile,      // the book's file, for the cover inside it; empty when it isn't on this computer
};

namespace librarytext {
QString folded(const QString& s);              // lowercase without accents, for the search
QString languageName(const QString& code);     // in the app's language
QString primaryLanguage(const QString& code);
}

// A cover drawn from a book's title, in a color that stays the same for each book: for those without a picture.
void drawnCover(QPainter* p, const QRectF& at, const QString& title, const QString& author, const Theme& theme, double scale);

class LibraryRows : public QAbstractTableModel {
    Q_OBJECT
public:
    // `books`: the library's own (a row's RoleId is its book's id).
    explicit LibraryRows(QAbstractItemModel* books, QObject* parent = nullptr);

    void setCatalog(core::LocalCatalog* catalog);
    core::LocalCatalog* catalog() const { return m_catalog; }

    struct Heard {             // an audiobook listened to
        double progress = 0;
        bool finished = false;
        QString when;          // as the list shows it
    };
    struct Shown {
        QList<QModelIndex> books;            // rows of the library's model, in their order
        core::CatalogQuery query;            // what is asked of the folders
        bool merged = false;                 // the library's books among the folders', by the query's order (`books` in
                                             // that order too: sorted here); false: before them
        QSet<qint64> without;                // items left out: books the library has a row for
        std::function<bool(int id)> accept;  // asked for each of the others, with its negated number: false leaves it out
        QList<qint64> first;                 // items in front of the others, in this order (audiobooks listened to)
        bool only = false;                   // nothing but `first`
        bool behind = false;                 // `books` (not merged) and `first` behind the others instead
        bool audio = false;
        QHash<qint64, Heard> heard;
    };
    void show(Shown shown);
    void clear();
    bool isAudio() const { return m_audio; }

    int idAt(int row) const { return m_rows.value(row); }   // a book's id, or an item's negated
    int rowOf(int id) const { return int(m_rows.indexOf(id)); }
    core::CatalogItem item(int id) const;                    // of a folder's row
    void setMark(const QIcon& icon) { m_mark = icon; }

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    int columnCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : 6; }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override { return m_books->mimeTypes(); }
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

    static constexpr int kPage = 100, kPagesKept = 40;
    int pagesRead() const { return m_pagesRead; }            // tests

private:
    core::CatalogItem itemAt(int row) const;

    QAbstractItemModel* m_books;
    QPointer<core::LocalCatalog> m_catalog;
    QList<int> m_rows;
    QHash<int, QPersistentModelIndex> m_bookRows;
    QHash<qint64, Heard> m_heard;
    bool m_audio = false;
    QIcon m_mark;
    mutable QCache<int, QHash<qint64, core::CatalogItem>> m_pages;
    mutable int m_pagesRead = 0;
};
