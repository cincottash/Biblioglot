#include "CatalogModel.h"

using core::CatalogItem;

CatalogModel::CatalogModel(core::LocalCatalog* catalog, QObject* parent) : QAbstractListModel(parent), m_catalog(catalog), m_pages(kPagesKept)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(1000);
    connect(&m_soon, &QTimer::timeout, this, &CatalogModel::refresh);
    if (!catalog) return;
    connect(catalog, &core::LocalCatalog::progress, this, [this] {
        if (!m_soon.isActive()) m_soon.start();
    });
    connect(catalog, &core::LocalCatalog::scanned, this, &CatalogModel::refresh);
    m_ids = catalog->find(m_query);
}

void CatalogModel::setQuery(const core::CatalogQuery& q)
{
    m_query = q;
    refresh();
}

void CatalogModel::refresh()
{
    m_soon.stop();
    take(m_catalog ? m_catalog->find(m_query) : QList<qint64>());
}

void CatalogModel::take(const QList<qint64>& ids)
{
    // The same books: a title can still be another one now (a new edition of Project Gutenberg's list).
    if (ids == m_ids) {
        m_pages.clear();
        if (!m_ids.isEmpty()) emit dataChanged(index(0), index(count() - 1));
        return;
    }
    const bool resized = ids.size() != m_ids.size();
    beginResetModel();
    m_ids = ids;
    m_pages.clear();
    endResetModel();
    if (resized) emit countChanged();
    emit replaced();
}

CatalogItem CatalogModel::at(int row) const
{
    if (row < 0 || row >= count() || !m_catalog) return {};
    const int page = row / kPage;
    QHash<qint64, CatalogItem>* items = m_pages.object(page);
    if (!items) {
        ++m_pagesRead;
        items = new QHash<qint64, CatalogItem>;
        for (const CatalogItem& i : m_catalog->items(m_ids.mid(qsizetype(page) * kPage, kPage))) items->insert(i.id, i);
        m_pages.insert(page, items);   // takes it
    }
    return items->value(m_ids.at(row));
}

QVariant CatalogModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) return {};
    const CatalogItem i = at(index.row());
    if (!i.id) return {};
    switch (role) {
    case Qt::DisplayRole:
    case TitleRole: return i.title;
    case IdRole: return i.id;
    case KindRole: return int(i.kind);
    case AuthorRole: return i.author;
    case LanguageRole: return i.language;
    case NumberRole: return i.number;
    case SizeRole: return i.size;
    case FilesRole: return i.files;
    case PathRole: return i.path;
    default: return {};
    }
}

QHash<int, QByteArray> CatalogModel::roleNames() const
{
    return {{IdRole, "itemId"},     {KindRole, "kind"},     {TitleRole, "title"}, {AuthorRole, "author"}, {LanguageRole, "language"},
            {NumberRole, "number"}, {SizeRole, "fileSize"}, {FilesRole, "files"}, {PathRole, "path"}};
}
