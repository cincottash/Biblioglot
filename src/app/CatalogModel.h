// The books and audiobooks of the folders kept on this computer only (core/services/LocalCatalog) as a list for a view:
// the desktop's window and the phone's. It holds the ids of what is asked for, tens of thousands of them, and reads the
// titles of the rows a view really shows, a page at a time.
#pragma once

#include "core/services/LocalCatalog.h"

#include <QAbstractListModel>
#include <QCache>
#include <QPointer>
#include <QTimer>

class CatalogModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles { IdRole = Qt::UserRole + 1, KindRole, TitleRole, AuthorRole, LanguageRole, NumberRole, SizeRole, FilesRole, PathRole };

    explicit CatalogModel(core::LocalCatalog* catalog, QObject* parent = nullptr);

    const core::CatalogQuery& query() const { return m_query; }
    void setQuery(const core::CatalogQuery& q);
    // Looks again: also by itself while a folder is being looked through (once a second at most) and at its end.
    void refresh();

    int count() const { return int(m_ids.size()); }
    core::CatalogItem at(int row) const;           // an empty one (id 0) outside the list, or gone since
    int rowOf(qint64 id) const { return int(m_ids.indexOf(id)); }   // -1: not in it

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    static constexpr int kPage = 100, kPagesKept = 40;
    int pagesRead() const { return m_pagesRead; }   // tests

signals:
    void countChanged();
    // The list was looked up again and is another one now: a view goes back to the item it showed (rowOf).
    void replaced();

private:
    void take(const QList<qint64>& ids);

    QPointer<core::LocalCatalog> m_catalog;
    core::CatalogQuery m_query;
    QList<qint64> m_ids;
    mutable QCache<int, QHash<qint64, core::CatalogItem>> m_pages;
    mutable int m_pagesRead = 0;
    QTimer m_soon;
};
