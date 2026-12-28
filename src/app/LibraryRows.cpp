#include "LibraryRows.h"

#include "core/translate/LanguagePacks.h"

#include <QDir>
#include <QLocale>
#include <QMimeData>

#include <algorithm>
#include <cmath>

using core::CatalogItem;
using core::CatalogKey;
using core::CatalogQuery;

namespace librarytext {

// Lowercase without accents, so "quijote" finds "Quijote" and "cancion" finds "canción".
QString folded(const QString& s)
{
    const QString d = s.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(d.size());
    for (QChar c : d)
        if (c.category() != QChar::Mark_NonSpacing) out += c.toLower();
    return out;
}

QString primaryLanguage(const QString& code) { return code.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower(); }

QString languageName(const QString& code)
{
    const QString c = primaryLanguage(code);
    if (c.isEmpty()) return QObject::tr("Unknown Language");
    const QLocale loc(c);
    return loc.language() == QLocale::C ? c : core::languages::displayTitle(c);   // in the app's language
}

}  // namespace librarytext

LibraryRows::LibraryRows(QAbstractItemModel* books, QObject* parent) : QAbstractTableModel(parent), m_books(books), m_pages(kPagesKept)
{
    // What a book's tile says changed (a download's progress): the same here.
    connect(books, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex& from, const QModelIndex& to) {
        for (int r = from.row(); r <= to.row(); ++r) {
            const int id = m_books->index(r, 0).data(RoleId).toInt();
            if (!m_bookRows.contains(id)) continue;
            if (const int row = rowOf(id); row >= 0) emit dataChanged(index(row, 0), index(row, columnCount() - 1));
        }
    });
}

void LibraryRows::setCatalog(core::LocalCatalog* catalog)
{
    clear();
    m_catalog = catalog;
}

void LibraryRows::clear()
{
    if (m_rows.isEmpty()) return;
    beginResetModel();
    m_rows.clear();
    m_bookRows.clear();
    m_pages.clear();
    m_heard.clear();
    endResetModel();
}

void LibraryRows::show(Shown shown)
{
    QList<int> rows;
    QHash<int, QPersistentModelIndex> bookRows;
    QList<int> places;
    QList<qint64> items;
    if (shown.merged) {
        // The library's books in the order the folders' are in.
        QList<QPair<CatalogKey, QModelIndex>> keyed;
        keyed.reserve(shown.books.size());
        for (const QModelIndex& i : std::as_const(shown.books))
            keyed << qMakePair(CatalogKey::of(shown.query.sort, i.data(Qt::DisplayRole).toString(), i.data(RoleAuthor).toString(), i.data(RoleLang).toString()), i);
        const bool reversed = shown.query.reversed;
        std::stable_sort(keyed.begin(), keyed.end(), [reversed](const auto& a, const auto& b) { return reversed ? b.first < a.first : a.first < b.first; });
        QList<CatalogKey> keys;
        for (qsizetype k = 0; k < keyed.size(); ++k) {
            keys << keyed.at(k).first;
            shown.books[k] = keyed.at(k).second;
        }
        if (m_catalog) items = m_catalog->find(shown.query, keys, &places);
    } else if (m_catalog && !shown.only) {
        items = m_catalog->find(shown.query);
    }
    places.resize(shown.books.size(), 0);
    rows.reserve(shown.books.size() + shown.first.size() + items.size());
    qsizetype next = 0;
    auto addBook = [&] {
        const QModelIndex& i = shown.books.at(next++);
        const int id = i.data(RoleId).toInt();
        bookRows.insert(id, QPersistentModelIndex(i.siblingAtColumn(0)));
        rows << id;
    };
    auto addFirst = [&] {
        if (!shown.merged)
            while (next < shown.books.size()) addBook();
        for (const qint64 id : std::as_const(shown.first)) rows << -int(id);
    };
    if (!shown.behind) addFirst();
    const QSet<qint64> ahead(shown.first.cbegin(), shown.first.cend());
    for (qsizetype k = 0; k < items.size(); ++k) {
        while (shown.merged && next < shown.books.size() && places.at(next) <= k) addBook();
        const qint64 id = items.at(k);
        if (!shown.without.contains(id) && !ahead.contains(id)) rows << -int(id);
    }
    if (shown.behind) addFirst();
    while (next < shown.books.size()) addBook();

    beginResetModel();
    m_rows = rows;
    m_bookRows = bookRows;
    m_heard = shown.heard;
    m_audio = shown.audio;
    m_pages.clear();
    endResetModel();
}

CatalogItem LibraryRows::item(int id) const { return id < 0 && m_catalog ? m_catalog->item(-qint64(id)) : CatalogItem(); }

CatalogItem LibraryRows::itemAt(int row) const
{
    const int page = row / kPage;
    QHash<qint64, CatalogItem>* items = m_pages.object(page);
    if (!items) {
        ++m_pagesRead;
        items = new QHash<qint64, CatalogItem>;
        QList<qint64> ids;
        for (int r = page * kPage; r < qMin(int(m_rows.size()), (page + 1) * kPage); ++r)
            if (m_rows.at(r) < 0) ids << -qint64(m_rows.at(r));
        if (m_catalog)
            for (const CatalogItem& i : m_catalog->items(ids)) items->insert(i.id, i);
        m_pages.insert(page, items);   // takes it
    }
    return items->value(-qint64(m_rows.at(row)));
}

QVariant LibraryRows::data(const QModelIndex& index, int role) const
{
    const int row = index.row();
    if (!index.isValid() || row >= m_rows.size()) return {};
    const int id = m_rows.at(row);
    if (id >= 0) {
        const QPersistentModelIndex book = m_bookRows.value(id);
        return book.isValid() ? book.sibling(book.row(), index.column()).data(role) : QVariant();
    }
    // What needs no look into the catalog.
    switch (role) {
    case RoleId: return id;
    case RoleLocal: return !m_audio;   // audiobooks are all here only: their page says so, not each of them
    case RoleAudio: return m_audio;
    case RoleHasCover:
    case RoleMissing: return false;
    case RoleOnDrive: return QString();
    case Qt::DecorationRole: return index.column() == 0 && !m_audio ? QVariant(m_mark) : QVariant();
    case RoleProgress: return m_heard.value(-qint64(id)).progress;
    case RoleFinished: return m_heard.value(-qint64(id)).finished;
    case RoleStarted: return m_heard.contains(-qint64(id));
    default: break;
    }
    if (role != Qt::DisplayRole && role != Qt::ToolTipRole && role != RoleAuthor && role != RoleLang) return {};
    if (role == Qt::DisplayRole && index.column() >= 3) {
        const auto h = m_heard.constFind(-qint64(id));
        if (h == m_heard.constEnd()) return {};
        if (index.column() == 3) return h->finished ? tr("Finished") : QLocale().toString(int(std::floor(h->progress * 100 + 1e-6))) + QStringLiteral("%");
        return index.column() == 4 ? QVariant(h->when) : QVariant();
    }
    const CatalogItem i = itemAt(row);
    if (!i.id) return {};
    switch (role) {
    case RoleAuthor: return i.author;
    case RoleLang: return i.language;
    case Qt::ToolTipRole:
        if (index.column() != 0) return {};
        return i.title + (i.author.isEmpty() ? QString() : QStringLiteral("\n") + i.author) + QStringLiteral("\n") + QDir::toNativeSeparators(i.path) +
               QStringLiteral("\n") + tr("On this computer only: never synced or uploaded");
    default: break;
    }
    switch (index.column()) {
    case 0: return i.title;
    case 1: return i.author;
    case 2: return i.language.isEmpty() ? QString() : librarytext::languageName(i.language);
    default: return {};
    }
}

QVariant LibraryRows::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (m_audio && section == 4 && orientation == Qt::Horizontal && role == Qt::DisplayRole) return tr("Last Heard");
    return m_books->headerData(section, orientation, role);
}

Qt::ItemFlags LibraryRows::flags(const QModelIndex& index) const
{
    if (!index.isValid()) return Qt::NoItemFlags;
    // No rows below a row: the list doesn't ask 78,000 of them.
    const Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemNeverHasChildren;
    return m_audio ? f : f | Qt::ItemIsDragEnabled;
}

QMimeData* LibraryRows::mimeData(const QModelIndexList& indexes) const
{
    QStringList ids;
    for (const QModelIndex& i : indexes)
        if (i.column() == 0) ids << QString::number(m_rows.value(i.row()));
    auto* md = new QMimeData;
    md->setData(mimeTypes().value(0), ids.join(QLatin1Char(',')).toLatin1());
    return md;
}
