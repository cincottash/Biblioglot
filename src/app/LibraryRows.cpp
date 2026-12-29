#include "LibraryRows.h"

#include "Theme.h"

#include "core/translate/LanguagePacks.h"

#include <QDir>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QTextOption>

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
    const QString name = core::languages::displayTitle(c);   // in the app's language
    return name.compare(c, Qt::CaseInsensitive) == 0 ? c : name;
}

}  // namespace librarytext

namespace {

// A drawn cover's words, whole: in smaller letters when they need more room, and with the end left out ("…") when even
// the smallest don't fit ("The Life and Strange Surprising Adventures of Robinson Crusoe, of York, Mariner…").
void drawFitted(QPainter* p, const QRectF& box, Qt::Alignment vertical, QFont font, int largest, int smallest, const QString& text)
{
    QTextOption top(Qt::AlignLeft | Qt::AlignTop);
    top.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);   // a word wider than the cover goes on in the next line
    const auto fits = [&](const QString& s) {
        p->setFont(font);
        return p->boundingRect(QRectF(0, 0, box.width(), 10000), s, top).height() <= box.height() + 0.5;
    };
    // No word broken in two while smaller letters can hold it whole ("Frankenstein;").
    const auto wordsFit = [&] {
        const QFontMetricsF fm(font);
        for (const QString& word : text.split(QLatin1Char(' '), Qt::SkipEmptyParts))
            if (fm.horizontalAdvance(word) > box.width()) return false;
        return true;
    };
    font.setPixelSize(largest);
    while (font.pixelSize() > smallest && !(wordsFit() && fits(text))) font.setPixelSize(font.pixelSize() - 1);
    QString shown = text;
    if (!fits(shown)) {
        // The longest beginning that fits, cut at a word.
        int low = 0, high = int(shown.size());
        while (low + 1 < high) {
            const int middle = (low + high) / 2;
            (fits(text.left(middle).trimmed() + QChar(0x2026)) ? low : high) = middle;
        }
        shown = text.left(low);
        if (const int space = int(shown.lastIndexOf(QLatin1Char(' '))); space > shown.size() / 2) shown.truncate(space);
        shown = shown.trimmed() + QChar(0x2026);
    }
    p->setFont(font);
    QTextOption there = top;
    there.setAlignment(Qt::AlignLeft | vertical);
    p->drawText(box, shown, there);
}

}  // namespace

void drawnCover(QPainter* p, const QRectF& at, const QString& title, const QString& author, const Theme& theme, double scale)
{
    const int hue = int(qHash(title) % 360);
    const QColor c = QColor::fromHsl(hue, 70, theme.dark ? 70 : 170);
    QPainterPath path;
    path.addRoundedRect(at, 4, 4);
    p->fillPath(path, c);
    p->fillRect(QRectF(at.left() + 10, at.top(), 2, at.height()), c.lighter(130));
    p->setPen(theme.dark ? QColor(0xF2, 0xEE, 0xE6) : QColor(0x1E, 0x1B, 0x16));
    QFont f(QStringLiteral("Literata"));
    f.setWeight(QFont::DemiBold);
    drawFitted(p, at.adjusted(20, 22, -12, -50), Qt::AlignTop, f, qMax(9, qRound(17 * scale)), qMax(8, qRound(11 * scale)), title);
    f.setWeight(QFont::Normal);
    drawFitted(p, QRectF(at.left() + 20, at.bottom() - 46, at.width() - 32, 32), Qt::AlignBottom, f, qMax(8, qRound(12 * scale)), qMax(7, qRound(9 * scale)), author);
}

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
        if (!shown.without.contains(id) && !ahead.contains(id) && (!shown.accept || shown.accept(-int(id)))) rows << -int(id);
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
    if (role == RoleFile) return m_audio ? QString() : itemAt(row).path;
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
