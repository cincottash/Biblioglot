#include "LibraryView.h"

#include "AddFolderDialog.h"
#include "BookInfoDialog.h"
#include "CoverFeed.h"
#include "ElidedLabel.h"
#include "Icons.h"
#include "LibraryRows.h"
#include "PickBooksDialog.h"
#include "Settings.h"

#include "core/format/FormatPlugin.h"
#include "core/services/BookFiles.h"
#include "core/services/GutenbergFacts.h"
#include "core/services/Importer.h"
#include "core/services/LocalCatalog.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCollator>
#include <QComboBox>
#include <QCursor>
#include <QMouseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDrag>
#include <QScrollBar>
#include <QFormLayout>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QWheelEvent>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTextOption>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>

using librarytext::folded;
using librarytext::languageName;
using librarytext::primaryLanguage;

namespace {

const char* kBookMime = "application/x-freereader-book-ids";

bool onlyOnDrive(const QString& path) { return path.startsWith(QLatin1String("sync:")); }

// "1 book", "1,180 books": the system's number format, a real singular.
QString count(int n, const QString& one, const QString& many) { return (n == 1 ? one : many).arg(QLocale().toString(n)); }

constexpr int kLanguagesShown = 8;     // on the left, before More Languages
constexpr int kAskAbove = 200;         // so many books at once are read only after a question

}  // namespace

// Books sliding to their new places while one is dragged among them, as the cards of Red Dawn's Download page do (the
// owner's request, 2026-12-13: "it's very snappy. And it's not fluid ... match that of the Red Dawn project"): a
// picture of each book that has to move slides from where it was to where it goes (150 ms, fast then slowing; one
// already sliding turns to its new place), and the book itself is drawn again when its picture arrives. The place the
// dragged book would land in is an empty dashed outline; let go, the book slides into it from under the pointer.
// Pictures slide, not the books: the views draw their books themselves and can't draw one half-way.
class LibrarySlides : public QObject {
public:
    static constexpr int kSlideMs = 150;
    QSet<int> hidden;    // sliding: their pictures show, not they
    QSet<int> dragged;   // being dragged: an outline where they would land
    int ms = kSlideMs;
    explicit LibrarySlides(QObject* parent) : QObject(parent) {}

    static QRect tileRect(QAbstractItemView* view, const QModelIndex& index)
    {
        QRect r = view->visualRect(index);
        if (qobject_cast<QTreeView*>(view)) r = QRect(0, r.top(), view->viewport()->width(), r.height());   // the whole row
        return r;
    }
    int running() const { return int(m_slides.size()); }
    QList<QWidget*> pictures() const
    {
        QList<QWidget*> out;
        for (const Slide& s : m_slides)
            if (s.standIn) out << s.standIn;
        return out;
    }

    // Before the books change places: where each one showing is drawn now (its picture's place while it slides), and
    // one picture of them all.
    void before(QAbstractItemView* view)
    {
        if (m_view != view) finishAll();
        m_view = view;
        m_was.clear();
        if (ms <= 0 || !view->isVisible()) return;
        const QRect port = view->viewport()->rect();
        for (int r = 0; r < view->model()->rowCount(); ++r) {
            const QModelIndex i = view->model()->index(r, 0);
            const int id = i.data(RoleId).toInt();
            const QRect rect = tileRect(view, i);
            const auto sliding = m_slides.constFind(id);
            if (sliding != m_slides.constEnd() && sliding->standIn) m_was.insert(id, QRect(sliding->standIn->pos() - sliding->offset, rect.size()));
            else if (rect.intersects(port)) m_was.insert(id, rect);
        }
        takePicture(view);
    }
    // After: every book that is now drawn elsewhere slides there. (The dragged ones don't: their outline is the place.)
    void after(QAbstractItemView* view)
    {
        if (view != m_view || m_was.isEmpty()) return;
        for (int r = 0; r < view->model()->rowCount(); ++r) {
            const QModelIndex i = view->model()->index(r, 0);
            const int id = i.data(RoleId).toInt();
            const auto was = m_was.constFind(id);
            if (was == m_was.constEnd() || dragged.contains(id)) continue;
            const QRect now = tileRect(view, i);
            if (now.topLeft() != was->topLeft()) slide(view, id, *was, was->topLeft(), now.topLeft());
        }
        m_was.clear();
        view->viewport()->update();
    }
    // Let go: these books slide into their places from under the pointer.
    void land(QAbstractItemView* view, const QList<int>& ids, const QPoint& pointer)
    {
        if (m_view != view) finishAll();
        m_view = view;
        if (ms <= 0 || !view->isVisible()) return;
        takePicture(view);
        for (int r = 0; r < view->model()->rowCount(); ++r) {
            const QModelIndex i = view->model()->index(r, 0);
            const int id = i.data(RoleId).toInt();
            if (!ids.contains(id) || m_slides.contains(id)) continue;
            const QRect now = tileRect(view, i);
            const QPoint from = pointer - QPoint(now.width() / 2, qMin(now.height() / 2, 40));   // as the picture dragged
            if (now.topLeft() != from) slide(view, id, now, from, now.topLeft());
        }
        view->viewport()->update();
    }
    void finishAll()
    {
        const QList<int> ids = m_slides.keys();
        for (int id : ids) end(id);
    }

private:
    struct Slide {
        QPointer<QLabel> standIn;
        QPropertyAnimation* anim = nullptr;
        QPoint offset;   // the picture's corner from the book's (a book cut off by the view's edge)
    };
    void takePicture(QAbstractItemView* view)
    {
        // Without the pictures already sliding: each book's own picture only.
        for (const Slide& s : std::as_const(m_slides))
            if (s.standIn) s.standIn->hide();
        m_picture = view->viewport()->grab();
        for (const Slide& s : std::as_const(m_slides))
            if (s.standIn) s.standIn->show();
    }
    // The book's picture (the part of `shown` inside the view, cut from the picture taken) slides from `from` to `to`.
    void slide(QAbstractItemView* view, int id, const QRect& shown, const QPoint& from, const QPoint& to)
    {
        const auto sliding = m_slides.find(id);
        if (sliding != m_slides.end() && sliding->standIn) {   // already sliding: its picture turns to the new place
            sliding->anim->stop();
            sliding->anim->setStartValue(sliding->standIn->pos());
            sliding->anim->setEndValue(to + sliding->offset);
            sliding->anim->start();
            return;
        }
        const QRect part = shown.intersected(view->viewport()->rect());
        if (part.isEmpty()) return;
        const qreal dpr = m_picture.devicePixelRatio();
        QPixmap pm = m_picture.copy(QRectF(part.x() * dpr, part.y() * dpr, part.width() * dpr, part.height() * dpr).toRect());
        pm.setDevicePixelRatio(dpr);
        Slide s;
        s.offset = part.topLeft() - shown.topLeft();
        s.standIn = new QLabel(view->viewport());
        s.standIn->setPixmap(pm);
        s.standIn->setFixedSize(part.size());
        s.standIn->setAttribute(Qt::WA_TransparentForMouseEvents);
        s.standIn->move(from + s.offset);
        s.standIn->show();
        s.standIn->raise();
        hidden.insert(id);
        s.anim = new QPropertyAnimation(s.standIn, "pos", s.standIn);
        s.anim->setDuration(ms);
        s.anim->setEasingCurve(QEasingCurve::OutCubic);
        s.anim->setStartValue(from + s.offset);
        s.anim->setEndValue(to + s.offset);
        connect(s.anim, &QPropertyAnimation::finished, this, [this, id] { end(id); });
        m_slides.insert(id, s);
        s.anim->start();
    }
    void end(int id)
    {
        const auto it = m_slides.find(id);
        if (it == m_slides.end()) return;
        const Slide s = *it;
        m_slides.erase(it);
        hidden.remove(id);
        if (s.anim) s.anim->stop();
        if (s.standIn) {
            s.standIn->hide();
            s.standIn->deleteLater();
        }
        if (m_view) m_view->viewport()->update();
    }
    QPointer<QAbstractItemView> m_view;
    QHash<int, QRect> m_was;
    QPixmap m_picture;
    QHash<int, Slide> m_slides;
};

namespace {

// Books dragged from the grid or list carry their ids.
class BookItemModel : public QStandardItemModel {
public:
    using QStandardItemModel::QStandardItemModel;
    QStringList mimeTypes() const override { return {QString::fromLatin1(kBookMime)}; }
    QMimeData* mimeData(const QModelIndexList& indexes) const override
    {
        QStringList ids;
        for (const QModelIndex& i : indexes)
            if (i.column() == 0) ids << QString::number(i.data(RoleId).toInt());
        auto* md = new QMimeData;
        md->setData(QString::fromLatin1(kBookMime), ids.join(QLatin1Char(',')).toLatin1());
        return md;
    }
    Qt::ItemFlags flags(const QModelIndex& i) const override { return QStandardItemModel::flags(i) | Qt::ItemIsDragEnabled; }
};

// The selected books dragged out of the covers or the list: their ids, a picture of the one under the pointer, and a
// move (the arrow, not a copy's "+"). Unlike QAbstractItemView::startDrag, nothing is ever removed after the drop.
void startBookDrag(QAbstractItemView* view)
{
    QModelIndexList picked;
    for (const QModelIndex& i : view->selectionModel()->selectedIndexes())
        if (i.column() == 0) picked << i;
    if (picked.isEmpty()) return;
    QMimeData* data = view->model()->mimeData(picked);
    if (!data) return;
    auto* drag = new QDrag(view);
    drag->setMimeData(data);
    const QModelIndex shown = view->currentIndex().isValid() && picked.contains(view->currentIndex().siblingAtColumn(0)) ? view->currentIndex() : picked.first();
    QRect r = view->visualRect(shown.siblingAtColumn(0));
    if (qobject_cast<QTreeView*>(view)) r = QRect(0, r.top(), qMin(view->viewport()->width(), 420), r.height());   // a list row
    if (r.isValid()) {
        // A see-through copy follows the pointer (as Red Dawn's dragged card: drawn see-through once, into a picture).
        QPixmap shot = view->viewport()->grab(r);
        if (shot.width() > 220 * shot.devicePixelRatio()) shot = shot.scaledToWidth(qRound(220 * shot.devicePixelRatio()), Qt::SmoothTransformation);
        QPixmap pm(shot.size());
        pm.setDevicePixelRatio(shot.devicePixelRatio());
        pm.fill(Qt::transparent);
        {
            QPainter painter(&pm);
            painter.setOpacity(0.8);
            painter.drawPixmap(0, 0, shot);
        }
        drag->setPixmap(pm);
        const QSize size = pm.size() / pm.devicePixelRatio();
        drag->setHotSpot(QPoint(size.width() / 2, qMin(size.height() / 2, 40)));
    }
    LibraryView* library = nullptr;
    for (QWidget* p = view; p && !library; p = p->parentWidget()) library = qobject_cast<LibraryView*>(p);
    // From now on the books dragged are an empty outline among the others (where they would land).
    if (library) {
        QList<int> ids;
        for (const QModelIndex& i : std::as_const(picked)) ids << i.data(RoleId).toInt();
        library->dragStarted(ids);
    }
    drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
    // Over, dropped or given up (Esc, a drop outside): an order only previewed goes back (a drop has kept its own by
    // the time this runs).
    if (library) QTimer::singleShot(0, library, [library] { library->dragEnded(); });
}

class BookGridView : public QListView {
protected:
    void startDrag(Qt::DropActions) override { startBookDrag(this); }
};

// The outline of the place a dragged book would land in (as Red Dawn's: dashed, in the accent color).
void drawDropSpot(QPainter* p, const QRectF& r, const QColor& accent)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(accent, 2, Qt::DashLine));
    p->drawRoundedRect(r, 8, 8);
    p->restore();
}

class BookListView : public QTreeView {
public:
    LibrarySlides* slides = nullptr;
    Theme* theme = nullptr;

protected:
    void startDrag(Qt::DropActions) override { startBookDrag(this); }
    void drawRow(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        if (slides) {
            const int id = i.siblingAtColumn(0).data(RoleId).toInt();
            if (slides->hidden.contains(id)) return;   // its picture is sliding to this place
            if (slides->dragged.contains(id)) {
                drawDropSpot(p, QRectF(0, opt.rect.top(), viewport()->width(), opt.rect.height()).adjusted(3, 2, -3, -2),
                             theme ? theme->accent : palette().color(QPalette::Highlight));
                return;
            }
        }
        QTreeView::drawRow(p, opt, i);
    }
};

// The side panel; collections accept books dropped on them.
class FilterList : public QListWidget {
public:
    std::function<void(int collectionId, const QList<int>& books)> onDrop;
    explicit FilterList(QWidget* parent = nullptr) : QListWidget(parent)
    {
        setAcceptDrops(true);
        setDropIndicatorShown(true);
        viewport()->setAcceptDrops(true);
        setDragDropMode(QAbstractItemView::DropOnly);
    }

protected:
    int collectionAt(const QPoint& p) const
    {
        QListWidgetItem* it = itemAt(p);
        const QString key = it ? it->data(Qt::UserRole).toString() : QString();
        return key.startsWith(QLatin1String("collection:")) ? key.mid(11).toInt() : 0;
    }
    void dragEnterEvent(QDragEnterEvent* e) override
    {
        if (e->mimeData()->hasFormat(QString::fromLatin1(kBookMime))) e->acceptProposedAction();
        else e->ignore();
    }
    void dragMoveEvent(QDragMoveEvent* e) override
    {
        if (e->mimeData()->hasFormat(QString::fromLatin1(kBookMime)) && collectionAt(e->position().toPoint())) {
            setCurrentItem(itemAt(e->position().toPoint()));
            e->acceptProposedAction();
        } else {
            e->ignore();
        }
    }
    void dropEvent(QDropEvent* e) override
    {
        const int c = collectionAt(e->position().toPoint());
        if (!c || !onDrop) return;
        QList<int> ids;
        for (const QByteArray& b : e->mimeData()->data(QString::fromLatin1(kBookMime)).split(','))
            if (b.toInt()) ids << b.toInt();
        onDrop(c, ids);
        e->acceptProposedAction();
    }
};

// Counts at the right of the side panel's entries; group names as small titles.
class FilterDelegate : public QStyledItemDelegate {
public:
    Theme* theme;
    FilterDelegate(Theme* t, QObject* p) : QStyledItemDelegate(p), theme(t) {}
    QSize sizeHint(const QStyleOptionViewItem& o, const QModelIndex& i) const override
    {
        QSize s = QStyledItemDelegate::sizeHint(o, i);
        // A heading or a filter.
        s.setHeight(i.data(Qt::UserRole + 2).toBool() ? 34 : 32);
        return s;
    }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        const bool header = i.data(Qt::UserRole + 2).toBool();
        QStyleOptionViewItem o(opt);
        initStyleOption(&o, i);
        const QString text = o.text, count = i.data(Qt::UserRole + 1).toString();
        o.text.clear();
        if (!header) QApplication::style()->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
        p->save();
        QFont f = opt.font;
        if (header) {
            f.setPixelSize(11);
            f.setWeight(QFont::DemiBold);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 1);
            p->setPen(theme->muted);
        } else {
            const QString key = i.data(Qt::UserRole).toString();
            const bool link = key == QLatin1String("new-collection") || key == QLatin1String("more-languages");
            p->setPen(link ? theme->accent : theme->fg);
            if (i.data(Qt::UserRole + 3).toBool()) f.setWeight(QFont::DemiBold);   // the current filter
        }
        p->setFont(f);
        QRect r = opt.rect.adjusted(header ? 12 : 14, header ? 8 : 0, -12, 0);
        // Headphones, or a computer: what kind of list it is.
        if (const QByteArray sign = i.data(Qt::UserRole + 4).toByteArray(); !sign.isEmpty()) {
            const QRect at(r.left(), r.center().y() - 8, 17, 17);
            icons::icon(sign.constData(), i.data(Qt::UserRole + 3).toBool() ? theme->accent : theme->muted, 17).paint(p, at);
            r.setLeft(at.right() + 9);
        }
        // A long name (a collection's) is shortened with "…" before it reaches the count.
        const QFontMetrics nameFm(f), countFm(opt.font);
        const int room = r.width() - (count.isEmpty() ? 0 : countFm.horizontalAdvance(count) + 10);
        p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, nameFm.elidedText(text, Qt::ElideRight, qMax(20, room)));
        if (!count.isEmpty()) {
            p->setPen(theme->muted);
            p->drawText(r, Qt::AlignVCenter | Qt::AlignRight, count);
        }
        if (i.data(Qt::UserRole + 3).toBool()) p->fillRect(QRect(opt.rect.left() + 2, opt.rect.top() + 7, 3, opt.rect.height() - 14), theme->accent);
        p->restore();
    }
};

}  // namespace

// Filtering and sorting of the books.
class BookFilter : public QSortFilterProxyModel {
public:
    QString filter = QStringLiteral("all");
    QString search;   // folded
    QString sortKey = QStringLiteral("recent");
    bool reversed = false;   // the sort the other way round (Z to A, oldest first...)
    QHash<int, int> customRanks;   // the Custom sort: book id -> its place (Settings::customRanks)
    QString show = QStringLiteral("all");   // "local": only those kept on this computer, "synced": the others
    QHash<qint64, QSet<int>> inFolder;      // the books of each folder that has its own section
    QString folderLanguage;
    const QHash<int, QSet<int>>* members = nullptr;
    QCollator collator;

    BookFilter(QObject* parent) : QSortFilterProxyModel(parent)
    {
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        collator.setNumericMode(true);
    }
    void refilter() { invalidateFilter(); }
    bool before(const QModelIndex& a, const QModelIndex& b) const { return lessThan(a, b); }

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override
    {
        const QModelIndex i = sourceModel()->index(row, 0, parent);
        // Every word typed, wherever it is.
        for (const QString& word : search.split(QLatin1Char(' '), Qt::SkipEmptyParts))
            if (!i.data(RoleSearch).toString().contains(word)) return false;
        if (filter.startsWith(QLatin1String("audio:"))) return false;   // audiobooks are the folders'
        if (filter.startsWith(QLatin1String("folder:")))
            return inFolder.value(filter.mid(7).toLongLong()).contains(i.data(RoleId).toInt()) &&
                   (folderLanguage.isEmpty() || i.data(RoleLang).toString() == folderLanguage);
        if (show != QLatin1String("all") && !filter.startsWith(QLatin1String("collection:")) && i.data(RoleLocal).toBool() != (show == QLatin1String("local")))
            return false;
        const bool finished = i.data(RoleFinished).toBool(), started = i.data(RoleStarted).toBool();
        if (filter == QLatin1String("reading")) return started && !finished;
        if (filter == QLatin1String("finished")) return finished;
        if (filter == QLatin1String("notstarted")) return !started && !finished;
        if (filter.startsWith(QLatin1String("lang:"))) return i.data(RoleLang).toString() == filter.mid(5);
        if (filter.startsWith(QLatin1String("collection:")))
            return members && members->value(filter.mid(11).toInt()).contains(i.data(RoleId).toInt());
        return true;
    }
    bool lessThan(const QModelIndex& a0, const QModelIndex& b0) const override
    {
        const QModelIndex a = a0.siblingAtColumn(0), b = b0.siblingAtColumn(0);
        auto text = [&](int role) { return collator.compare(a.data(role).toString(), b.data(role).toString()); };
        const int byTitle = collator.compare(a.data(Qt::DisplayRole).toString(), b.data(Qt::DisplayRole).toString());
        int c = 0;
        if (sortKey == QLatin1String("title")) c = byTitle;
        else if (sortKey == QLatin1String("author")) c = text(RoleAuthor);
        else if (sortKey == QLatin1String("language")) c = text(RoleLang);
        else if (sortKey == QLatin1String("progress")) c = a.data(RoleProgress).toDouble() > b.data(RoleProgress).toDouble() ? -1 : a.data(RoleProgress).toDouble() < b.data(RoleProgress).toDouble() ? 1 : 0;
        else if (sortKey == QLatin1String("added")) c = a.data(RoleAdded).toLongLong() > b.data(RoleAdded).toLongLong() ? -1 : a.data(RoleAdded).toLongLong() < b.data(RoleAdded).toLongLong() ? 1 : 0;
        else if (sortKey == QLatin1String("custom")) {
            // Each book's place; books added since (not placed yet) first, the newest first.
            const int ra = customRanks.value(a.data(RoleId).toInt(), -1), rb = customRanks.value(b.data(RoleId).toInt(), -1);
            const qint64 aa = a.data(RoleAdded).toLongLong(), ba = b.data(RoleAdded).toLongLong();
            c = ra != rb ? (ra < rb ? -1 : 1) : aa > ba ? -1 : aa < ba ? 1 : 0;
        } else c = a.data(RoleRecent).toLongLong() > b.data(RoleRecent).toLongLong() ? -1 : a.data(RoleRecent).toLongLong() < b.data(RoleRecent).toLongLong() ? 1 : 0;
        if (reversed && sortKey != QLatin1String("custom")) c = -c;   // Custom has no other way round
        return c != 0 ? c < 0 : byTitle < 0;
    }
};

namespace {

// A cover tile: the cover (or one drawn from the title), the title, the author, and progress.
class CoverDelegate : public QStyledItemDelegate {
public:
    Theme* theme;
    core::Library* library;
    mutable QHash<int, QImage> covers;   // loaded on first paint
    CoverDelegate(Theme* t, core::Library* l, QObject* p) : QStyledItemDelegate(p), theme(t), library(l) {}

    double scale = 1.0;   // the library zoom (Ctrl+wheel)
    int coverW() const { return qRound(144 * scale); }
    int coverH() const { return qRound(216 * scale); }
    int tileW() const { return coverW() + 32; }
    int tileH() const { return coverH() + 92; }
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {tileW(), tileH()}; }

    QImage cover(int id) const
    {
        auto it = covers.find(id);
        if (it != covers.end()) return *it;
        QImage img;
        img.loadFromData(library->cover(id));
        covers.insert(id, img);
        return img;
    }

    LibrarySlides* slides = nullptr;
    CoverFeed* feed = nullptr;   // for a book the library has no cover of: the one inside its file

    // The cover's place in a tile (an audiobook's is square, as a record's).
    QRectF coverRect(const QRect& tile, bool audio) const
    {
        QRectF r(tile.left() + (tileW() - coverW()) / 2.0, tile.top() + 10, coverW(), coverH());
        if (audio) r.setTop(r.bottom() - coverW());
        return r;
    }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        if (slides) {
            const int id = i.data(RoleId).toInt();
            if (slides->hidden.contains(id)) return;   // its picture is sliding to this place
            if (slides->dragged.contains(id)) {
                drawDropSpot(p, QRectF(opt.rect).adjusted(6, 4, -6, -4), theme->accent);
                return;
            }
        }
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        const QRect r = opt.rect;
        if (opt.state & (QStyle::State_MouseOver | QStyle::State_Selected)) {
            QColor bg = (opt.state & QStyle::State_Selected) ? theme->hl : theme->fg;
            if (!(opt.state & QStyle::State_Selected)) bg.setAlphaF(0.06f);
            QPainterPath path;
            path.addRoundedRect(QRectF(r).adjusted(4, 2, -4, -2), 10, 10);
            p->fillPath(path, bg);
        }
        const bool missing = i.data(RoleMissing).toBool(), audio = i.data(RoleAudio).toBool(), local = i.data(RoleLocal).toBool();
        const QString onDrive = i.data(RoleOnDrive).toString();
        const QString title = i.data(Qt::DisplayRole).toString(), author = i.data(RoleAuthor).toString();
        const int kW = tileW();
        const QRectF coverRect = this->coverRect(r, audio);
        QImage img = i.data(RoleHasCover).toBool() ? cover(i.data(RoleId).toInt()) : QImage();
        if (img.isNull() && feed && !audio && !missing && onDrive.isEmpty()) img = feed->cover(i, qRound(coverH() * p->device()->devicePixelRatioF()));
        if (missing) p->setOpacity(0.35);
        else if (!onDrive.isEmpty()) p->setOpacity(0.6);   // not here yet: a little faded
        if (!img.isNull()) {
            QSizeF s = img.size();
            s.scale(coverRect.size(), Qt::KeepAspectRatio);
            const QRectF ir(coverRect.left() + (coverRect.width() - s.width()) / 2, coverRect.bottom() - s.height(), s.width(), s.height());
            QPainterPath clip;
            clip.addRoundedRect(ir, 4, 4);
            p->setClipPath(clip);
            p->drawImage(ir, img);
            p->setClipping(false);
            p->setPen(QPen(theme->line, 1));
            p->setBrush(Qt::NoBrush);
            p->drawRoundedRect(ir.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        } else {
            drawnCover(p, coverRect, title, author, *theme, scale);
        }
        p->setOpacity(1);

        // Title (up to two lines; the full title is in the tooltip), author, progress.
        QFont tf = opt.font;
        tf.setWeight(QFont::DemiBold);
        p->setFont(tf);
        p->setPen(theme->fg);
        const QFontMetrics tm(tf);
        const QRect textR(r.left() + 12, int(coverRect.bottom()) + 8, kW - 24, tm.height() * 2);
        QString shown = title;
        if (tm.boundingRect(textR, Qt::TextWordWrap, title).height() > textR.height()) {
            int cut = title.size();
            while (cut > 0 && tm.boundingRect(textR, Qt::TextWordWrap, title.left(cut) + QStringLiteral("…")).height() > textR.height()) --cut;
            shown = title.left(cut).trimmed() + QStringLiteral("…");
        }
        p->drawText(textR, Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, shown);
        const int used = tm.boundingRect(textR, Qt::TextWordWrap, shown).height();
        QFont af = opt.font;
        af.setPixelSize(12);
        p->setFont(af);
        p->setPen(theme->muted);
        const QFontMetrics am(af);
        int y = textR.top() + used + 2;
        QRect authorR(textR.left(), y, textR.width(), am.height());
        if (local) {   // on this computer only
            icons::icon("computer", theme->muted, 14).paint(p, QRect(authorR.left(), authorR.center().y() - 7, 14, 14));
            authorR.setLeft(authorR.left() + 19);
        }
        p->drawText(authorR, Qt::AlignLeft, am.elidedText(author, Qt::ElideRight, authorR.width()));
        y += am.height() + 6;
        const double prog = i.data(RoleProgress).toDouble();
        if (!onDrive.isEmpty()) {
            p->setPen(theme->accent);
            p->drawText(QRect(textR.left(), y - 3, textR.width(), am.height()), Qt::AlignLeft, am.elidedText(onDrive, Qt::ElideRight, textR.width()));
        } else if (missing) {
            p->setPen(theme->accent);
            p->drawText(QRect(textR.left(), y - 3, textR.width(), am.height()), Qt::AlignLeft, QObject::tr("File Not Found"));
        } else if (i.data(RoleFinished).toBool()) {
            p->setPen(theme->accent);
            p->drawText(QRect(textR.left(), y - 3, textR.width(), am.height()), Qt::AlignLeft, QObject::tr("✓ Finished"));
        } else if (!i.data(RoleStarted).toBool()) {
            // Not on each of a folder's thousands of books.
            p->setPen(theme->accent);
            if (i.data(RoleId).toInt() > 0) p->drawText(QRect(textR.left(), y - 3, textR.width(), am.height()), Qt::AlignLeft, QObject::tr("New"));
        } else {
            const int barW = textR.width() - 44;
            p->fillRect(QRect(textR.left(), y + 3, barW, 3), theme->line);
            p->fillRect(QRectF(textR.left(), y + 3, barW * prog, 3), theme->accent);
            p->setPen(theme->muted);
            p->drawText(QRect(textR.left() + barW, y - 3, 44, am.height()), Qt::AlignRight,
                        QLocale().toString(int(std::floor(prog * 100 + 1e-6))) + QStringLiteral("%"));
        }
        p->restore();
    }
};

}  // namespace

// What the folders kept on this computer only hold, read by readFolders().
struct LibraryView::Folders {
    QList<core::CatalogFolder> list;
    int books = 0, audiobooks = 0;                     // `books` without those the library has a row for
    QMap<QString, int> languages;                      // of `books`
    QSet<qint64> opened;                               // the items the library has a row for
    QHash<qint64, int> rowOf;                          // that row's book
    QHash<int, int> inCollections;                     // collection -> its books the library has no row for
    QList<qint64> listening, finishedAudio, lastHeard;  // audiobooks, the last heard first
    QHash<qint64, LibraryRows::Heard> heard;
};

LibraryView::LibraryView(core::Library* library, Settings& settings, QWidget* parent)
    : QWidget(parent), m_library(library), m_settings(settings)
{
    setObjectName(QStringLiteral("Page"));
    setAttribute(Qt::WA_StyledBackground);
    setAcceptDrops(true);
    m_importer = new core::Importer(this);

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    // Header
    auto* bar = new QWidget;
    bar->setObjectName(QStringLiteral("Bar"));
    bar->setAttribute(Qt::WA_StyledBackground);
    auto* h = new QHBoxLayout(bar);
    h->setContentsMargins(16, 8, 10, 8);
    h->setSpacing(10);
    auto* name = new QLabel(QStringLiteral(APP_DISPLAY_NAME));
    name->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600;"));
    h->addWidget(name);
    m_notKept = new QPushButton(tr("Settings Not Kept"));
    m_notKept->setObjectName(QStringLiteral("Link"));
    m_notKept->setCursor(Qt::PointingHandCursor);
    m_notKept->setToolTip(tr("App data is kept in a temporary folder and deleted when the app closes. Click to choose a folder."));
    m_notKept->hide();
    h->addWidget(m_notKept);
    h->addStretch(1);
    // Practice is the big button under Library on the left (rebuildFilters).
    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Search Title or Author"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedWidth(300);
    m_search->setProperty("testId", "search");
    h->addWidget(m_search);
    // Practice Words, where Search Inside Books was (the owner's request, 2026-12-13: "I don't want the search inside
    // books option at the main menu ... move the practice button from the bottom left to sit in the same location").
    // Searching inside every book stays in the menus (Search All Books…, Ctrl+Shift+F).
    m_practice = new QPushButton(tr("Practice Words"));
    m_practice->setObjectName(QStringLiteral("Chip"));
    m_practice->setCursor(Qt::PointingHandCursor);
    m_practice->setProperty("testId", "libraryPractice");
    m_practice->setIconSize(QSize(18, 18));
    h->addWidget(m_practice);
    connect(m_practice, &QPushButton::clicked, this, &LibraryView::practiceRequested);
    // The bookmark added last, in any book (the owner's request, 2026-11-25): the reader's icon, no words (with
    // words, the Spanish header no longer fit a 900 px window).
    m_latestBookmark = new QToolButton;
    m_latestBookmark->setObjectName(QStringLiteral("Icon"));
    m_latestBookmark->setFixedSize(36, 36);
    m_latestBookmark->setIconSize(QSize(20, 20));
    m_latestBookmark->setCursor(Qt::PointingHandCursor);
    m_latestBookmark->setToolTip(tr("Go to Latest Bookmark (Ctrl+Shift+D)"));
    m_latestBookmark->setProperty("testId", "libraryLatestBookmark");
    h->addWidget(m_latestBookmark);
    connect(m_latestBookmark, &QToolButton::clicked, this, &LibraryView::latestBookmarkRequested);
    m_add = new QPushButton(tr("Add Books"));
    m_add->setObjectName(QStringLiteral("Primary"));
    m_add->setCursor(Qt::PointingHandCursor);
    m_add->setProperty("testId", "addBooks");
    auto* addMenu = new QMenu(m_add);
    addMenu->addAction(tr("Add Books…"), this, &LibraryView::chooseFilesToAdd);
    addMenu->addAction(tr("Add Folder…"), this, &LibraryView::chooseFolderToAdd);
    addMenu->addAction(tr("Add Audiobooks Folder…"), this, &LibraryView::chooseAudiobooksToAdd);
    m_addFromLibrary = new QAction(tr("Add Books From Library…"), addMenu);   // while a collection shows
    m_addFromLibrary->setVisible(false);
    connect(m_addFromLibrary, &QAction::triggered, this, [this] { pickBooksFor(shownCollection()); });
    addMenu->insertAction(addMenu->actions().first(), m_addFromLibrary);
    m_add->setMenu(addMenu);
    h->addWidget(m_add);
    lay->addWidget(bar);

    // Body: filters + books
    auto* body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    // The left column: the filters, and Practice at its bottom, below Collections (the owner's request, 2026-11-24).
    auto* side = new QWidget;
    side->setObjectName(QStringLiteral("Panel"));
    side->setAttribute(Qt::WA_StyledBackground);
    side->setFixedWidth(240);
    auto* sideLay = new QVBoxLayout(side);
    sideLay->setContentsMargins(0, 0, 0, 0);
    sideLay->setSpacing(0);
    auto* filters = new FilterList;
    m_filters = filters;
    m_filters->setObjectName(QStringLiteral("Filters"));
    m_filters->setItemDelegate(new FilterDelegate(&m_theme, m_filters));
    m_filters->setContextMenuPolicy(Qt::CustomContextMenu);
    m_filters->setProperty("testId", "filters");
    m_filters->setFrameShape(QFrame::NoFrame);
    m_filters->setStyleSheet(QStringLiteral("QListWidget#Filters { background: transparent; border: 0; padding-top: 8px; } "
                                            "QListWidget::item { padding: 0; }"));
    filters->onDrop = [this](int c, const QList<int>& ids) { addToCollection(c, ids); };
    sideLay->addWidget(m_filters, 1);
    body->addWidget(side);

    auto* main = new QVBoxLayout;
    main->setContentsMargins(24, 16, 24, 0);
    main->setSpacing(10);
    auto* top = new QHBoxLayout;
    m_heading = new ElidedLabel;   // a folder's long name never widens the window
    m_heading->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: 600;"));
    m_heading->setProperty("testId", "heading");
    top->addWidget(m_heading, 1);
    // Which books All Books holds, once there is a folder kept on this computer only.
    m_show = new QPushButton;
    m_show->setObjectName(QStringLiteral("DropDown"));
    m_show->setProperty("testId", "libraryShow");
    m_show->setCursor(Qt::PointingHandCursor);
    m_showMenu = new QMenu(m_show);
    m_show->setMenu(m_showMenu);
    m_show->hide();
    top->addWidget(m_show);
    m_sortLabel = new QLabel(tr("Sort"));
    m_sortLabel->setObjectName(QStringLiteral("Muted"));
    top->addWidget(m_sortLabel);
    m_sort = new QComboBox;
    m_sort->setProperty("testId", "sort");
    const struct { const char* key; QString text; } sorts[] = {{"recent", tr("Recently Read")}, {"title", tr("Title")}, {"author", tr("Author")},
                                                               {"language", tr("Language")}, {"progress", tr("Progress")}, {"added", tr("Date Added")},
                                                               {"custom", tr("Custom")}};
    for (const auto& s : sorts) m_sort->addItem(s.text, QString::fromLatin1(s.key));
    m_sort->setItemData(m_sort->count() - 1, tr("The order arranged by dragging books into place"), Qt::ToolTipRole);
    top->addWidget(m_sort);
    // The sort the other way round, saying which way it is ("A to Z", "Newest First"; the owner's request, 2026-12-07).
    m_sortOrder = new QPushButton;
    m_sortOrder->setProperty("testId", "sortOrder");
    m_sortOrder->setToolTip(tr("Sort the Other Way Round"));
    top->addWidget(m_sortOrder);
    // In its place while Custom shows: back to the default order (Recently Read), the arranged order forgotten.
    m_resetOrder = new QPushButton(tr("Reset Order"));
    m_resetOrder->setProperty("testId", "resetOrder");
    m_resetOrder->setToolTip(tr("Back to the Default Order (Recently Read)"));
    m_resetOrder->hide();
    top->addWidget(m_resetOrder);
    m_gridButton = new QToolButton;
    m_listButton = new QToolButton;
    for (QToolButton* b : {m_gridButton, m_listButton}) {
        b->setObjectName(QStringLiteral("Icon"));
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setFixedSize(36, 36);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        top->addWidget(b);
    }
    m_gridButton->setToolTip(tr("Covers"));
    m_listButton->setToolTip(tr("List"));
    m_gridButton->setProperty("testId", "gridView");
    m_listButton->setProperty("testId", "listView");
    main->addLayout(top);

    m_message = new QLabel;
    m_message->setWordWrap(true);
    m_message->setProperty("testId", "message");
    m_message->setTextFormat(Qt::PlainText);
    m_message->hide();
    // Cancel beside what is being added (the owner's request, 2026-12-29: "it's just stuck adding all the books. There
    // needs to be a cancel option").
    const auto withCancel = [this, main](QLabel* text, const char* id) {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(text, 1);
        auto* cancel = new QPushButton(tr("Cancel"));
        cancel->setCursor(Qt::PointingHandCursor);
        cancel->setProperty("testId", id);
        cancel->hide();
        row->addWidget(cancel, 0, Qt::AlignTop);
        main->addLayout(row);
        connect(cancel, &QPushButton::clicked, this, &LibraryView::cancelAdding);
        return cancel;
    };
    m_cancelAdding = withCancel(m_message, "cancelAdding");
    m_scanLine = new ElidedLabel(nullptr, Qt::ElideMiddle);   // a folder's long path never widens the window; the count at its end stays
    m_scanLine->setObjectName(QStringLiteral("Muted"));
    m_scanLine->setProperty("testId", "scanLine");
    m_scanLine->setTextFormat(Qt::PlainText);
    m_scanLine->hide();
    m_cancelScan = withCancel(m_scanLine, "cancelScan");

    m_model = new BookItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("Title"), tr("Author"), tr("Language"), tr("Progress"), tr("Last Read"), tr("Added")});
    m_proxy = new BookFilter(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->members = &m_members;
    m_rows = new LibraryRows(m_model, this);
    m_folders = std::make_unique<Folders>();

    m_views = new QStackedWidget;
    m_grid = new BookGridView;
    m_grid->setViewMode(QListView::IconMode);
    m_grid->setResizeMode(QListView::Adjust);
    m_grid->setMovement(QListView::Static);
    m_grid->setUniformItemSizes(true);
    m_grid->setSpacing(6);
    m_grid->setMouseTracking(true);
    m_grid->setModel(m_proxy);
    m_coverDelegate = new CoverDelegate(&m_theme, m_library, m_grid);
    m_grid->setItemDelegate(m_coverDelegate);
    m_grid->viewport()->installEventFilter(this);
    static_cast<CoverDelegate*>(m_coverDelegate)->scale = m_settings.libraryZoomPct / 100.0;
    // The covers of the folders' books, out of their files (the owner's request, 2026-12-29: "i wish my gutenberg books had
    // covers"): only those on the screen, never written to the disk.
    static_cast<CoverDelegate*>(m_coverDelegate)->feed = new CoverFeed(m_grid);
    // Details, on the cover under the mouse.
    m_details = new QToolButton(m_grid->viewport());
    m_details->setFixedSize(30, 30);
    m_details->setIconSize({20, 20});
    m_details->setCursor(Qt::PointingHandCursor);
    m_details->setFocusPolicy(Qt::NoFocus);
    m_details->setToolTip(tr("Details"));
    m_details->setAccessibleName(tr("Details"));
    m_details->setProperty("testId", "coverDetails");
    m_details->hide();
    connect(m_details, &QToolButton::clicked, this, [this] { showDetails(m_detailsFor); });
    connect(m_grid->verticalScrollBar(), &QScrollBar::valueChanged, m_details, &QWidget::hide);
    // Books dragged from here go to a collection on the left, or to another place among the books (the Custom sort:
    // the drops are handled in eventFilter, never by the view or the model).
    m_grid->setDragEnabled(true);
    m_grid->setDragDropMode(QAbstractItemView::DragDrop);
    m_grid->setDropIndicatorShown(false);
    m_grid->viewport()->setAcceptDrops(true);
    m_grid->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_grid->setContextMenuPolicy(Qt::CustomContextMenu);
    // The pointing hand over a book only; the arrow over the space between and after them (the owner's report,
    // 2026-11-30: "stuck on the index finger pointer" over white space). Set as the mouse moves (eventFilter).
    m_grid->setMouseTracking(true);
    m_grid->viewport()->setMouseTracking(true);
    m_grid->setProperty("testId", "grid");
    m_list = new BookListView;
    m_list->setModel(m_proxy);
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setAlternatingRowColors(false);
    m_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_list->setDragEnabled(true);
    m_list->setDragDropMode(QAbstractItemView::DragDrop);
    m_list->setDropIndicatorShown(false);
    m_list->viewport()->setAcceptDrops(true);
    m_list->viewport()->installEventFilter(this);
    m_list->setContextMenuPolicy(Qt::CustomContextMenu);
    m_list->setSortingEnabled(false);
    m_list->header()->setStretchLastSection(false);
    setUpColumns();
    m_list->header()->setMinimumSectionSize(60);
    m_list->setStyleSheet(QStringLiteral("QHeaderView::section { padding: 6px 6px 6px 10px; border: 0; } QTreeView::item { padding: 6px 4px; }"));
    m_list->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_list->setProperty("testId", "list");
    m_views->addWidget(m_grid);
    m_views->addWidget(m_list);
    main->addWidget(m_views, 1);
    m_markNote = new QWidget;
    auto* note = new QHBoxLayout(m_markNote);
    note->setContentsMargins(0, 0, 0, 10);
    note->setSpacing(8);
    m_markIcon = new QLabel;
    note->addWidget(m_markIcon);
    auto* noteText = new QLabel(tr("This mark means the book is on this computer only."));
    noteText->setObjectName(QStringLiteral("Muted"));
    note->addWidget(noteText, 1);
    m_markNote->setProperty("testId", "markNote");
    m_markNote->hide();
    main->addWidget(m_markNote);
    // Where dragged books would go: a bar between two covers, or between two rows of the list.
    m_dropLine = new QWidget(m_grid->viewport());
    m_dropLine->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_dropLine->setAttribute(Qt::WA_StyledBackground);
    m_dropLine->setProperty("testId", "dropLine");
    m_dropLine->hide();
    // The books slide to their new places while one is dragged among them (LibrarySlides).
    m_slides = new LibrarySlides(this);
    static_cast<CoverDelegate*>(m_coverDelegate)->slides = m_slides;
    static_cast<BookListView*>(m_list)->slides = m_slides;
    static_cast<BookListView*>(m_list)->theme = &m_theme;
    // Scrolled: the pictures on their way arrive at once (their places moved under them).
    for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(m_grid), static_cast<QAbstractItemView*>(m_list)})
        connect(v->verticalScrollBar(), &QScrollBar::valueChanged, m_slides, [this] { m_slides->finishAll(); });
    // Near the top or bottom while dragging: the books scroll, so a book can go to any place.
    m_dragScroll = new QTimer(this);
    m_dragScroll->setInterval(40);
    connect(m_dragScroll, &QTimer::timeout, this, &LibraryView::scrollWhileDragging);
    m_empty = new QLabel;
    m_empty->setObjectName(QStringLiteral("Muted"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setProperty("testId", "empty");
    main->addWidget(m_empty, 1);
    m_emptyAdd = new QPushButton(tr("Add Books From Library…"));
    m_emptyAdd->setObjectName(QStringLiteral("Primary"));
    m_emptyAdd->setCursor(Qt::PointingHandCursor);
    m_emptyAdd->setProperty("testId", "emptyAddFromLibrary");
    m_emptyAdd->hide();
    connect(m_emptyAdd, &QPushButton::clicked, this, [this] { pickBooksFor(shownCollection()); });
    main->addWidget(m_emptyAdd, 0, Qt::AlignHCenter);
    main->addStretch(0);
    m_pages = new QStackedWidget;
    auto* booksPage = new QWidget;
    main->setParent(nullptr);
    booksPage->setLayout(main);
    m_pages->addWidget(booksPage);
    body->addWidget(m_pages, 1);
    lay->addLayout(body, 1);

    // Continue Reading
    m_continueBar = new QWidget;
    m_continueBar->setObjectName(QStringLiteral("Footer"));
    m_continueBar->setAttribute(Qt::WA_StyledBackground);
    auto* cb = new QHBoxLayout(m_continueBar);
    cb->setContentsMargins(20, 8, 16, 8);
    m_continueText = new QLabel;
    m_continueText->setTextFormat(Qt::RichText);
    m_continueText->setProperty("testId", "continueText");
    m_continueText->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // a long title never widens the window
    cb->addWidget(m_continueText, 1);
    m_continue = new QPushButton(tr("Continue"));
    m_continue->setObjectName(QStringLiteral("Primary"));
    m_continue->setCursor(Qt::PointingHandCursor);
    m_continue->setProperty("testId", "continue");
    cb->addWidget(m_continue);
    lay->addWidget(m_continueBar);

    connect(m_notKept, &QPushButton::clicked, this, &LibraryView::settingsLinkClicked);
    connect(m_search, &QLineEdit::textChanged, this, &LibraryView::setSearch);
    connect(m_sort, &QComboBox::activated, this, [this](int i) { setSort(m_sort->itemData(i).toString()); });
    connect(m_sortOrder, &QPushButton::clicked, this, [this] { setSortReversed(!m_settings.librarySortReversed); });
    connect(m_resetOrder, &QPushButton::clicked, this, [this] { resetOrder(); });
    connect(m_gridButton, &QToolButton::clicked, this, [this] { setListMode(false); });
    connect(m_listButton, &QToolButton::clicked, this, [this] { setListMode(true); });
    connect(m_grid, &QListView::clicked, this, &LibraryView::activate);
    connect(m_list, &QTreeView::activated, this, &LibraryView::activate);
    connect(m_list, &QTreeView::doubleClicked, this, &LibraryView::activate);
    connect(m_grid, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) { showBookMenu(m_grid->viewport()->mapToGlobal(p), m_grid->indexAt(p)); });
    connect(m_list, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) { showBookMenu(m_list->viewport()->mapToGlobal(p), m_list->indexAt(p)); });
    connect(m_filters, &QListWidget::itemClicked, this, [this](QListWidgetItem* it) {
        const QString key = it->data(Qt::UserRole).toString();
        if (key == QLatin1String("new-collection")) newCollection();
        else if (key == QLatin1String("more-languages")) {
            // Once this click is over: the list is made again.
            m_allLanguages = !m_allLanguages;
            QTimer::singleShot(0, this, [this] {
                const int at = m_filters->verticalScrollBar()->value();
                rebuildFilters();
                m_filters->verticalScrollBar()->setValue(at);
            });
        } else if (!key.isEmpty()) {
            showAudiobook(false);
            setFilter(key);
        }
    });
    connect(m_filters, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& p) { showCollectionMenu(m_filters->viewport()->mapToGlobal(p), m_filters->itemAt(p)); });
    connect(m_continue, &QPushButton::clicked, this, [this] {
        if (m_continueId) openBookById(m_continueId);
    });
    connect(m_importer, &core::Importer::progress, this, [this](int done, int total, const QString& name) {
        if (name.isEmpty() || (m_cancelAdding->isVisibleTo(this) && !m_cancelAdding->isEnabled())) return;   // stopping: said already
        setMessage(tr("Adding books… %1 of %2: %3").arg(QLocale().toString(done + 1), QLocale().toString(total), name));
        updateAdding();
    });
    auto failures = std::make_shared<QStringList>();
    auto duplicates = std::make_shared<QStringList>();
    auto books = std::make_shared<QList<int>>();   // each book this import names, new or already in the library
    connect(m_importer, &core::Importer::bookRead, this, [this, duplicates, books](const core::ImportedBook& b) {
        if (!m_library) return;
        // A book already in the library (the same file elsewhere, or the same book in another file) isn't added
        // again; when its old file is gone, the library uses this one instead.
        if (const int dup = m_library->duplicateOf(b.path, b.meta, b.contentHash)) {
            const core::LibraryBook old = m_library->book(dup);
            if (!QFileInfo::exists(old.path)) {
                m_library->setPath(dup, b.path);
                m_library->addBook(b.path, asListed(b.path, b.meta), b.coverPng, b.contentHash);
            } else {
                *duplicates << (old.title.isEmpty() ? QFileInfo(b.path).fileName() : old.title);
                m_library->rememberDuplicate(b.path, dup);
            }
            *books << dup;
            return;
        }
        if (const int id = m_library->addBook(b.path, asListed(b.path, b.meta), b.coverPng, b.contentHash)) *books << id;
    });
    connect(m_importer, &core::Importer::failed, this, [failures](const QString& path, const QString& message) {
        *failures << QStringLiteral("• %1: %2").arg(QFileInfo(path).fileName(), message);
    });
    connect(m_importer, &core::Importer::finished, this, [this, failures, duplicates, books](int read, int bad) {
        const int dups = int(duplicates->size());
        const int added = read - dups;
        const bool quiet = m_quietImport;
        m_quietImport = false;
        const QList<int> named = *books;
        books->clear();
        m_cancelAdding->setEnabled(true);
        updateAdding();
        // The folder check at start says nothing when nothing changed.
        if (quiet && read == 0 && bad == 0) {
            refresh();
            return;
        }
        // Added while a collection is showing: into that collection too, those already in the library included (the
        // owner's report, 2026-11-30: books "successfully added" to a collection that then showed none).
        QString intoCollection;
        const int into = std::exchange(m_importInto, 0);
        if (std::exchange(m_importSync, false) && m_library) {
            // Sync This Book, of a folder kept on this computer only.
            for (int id : named) m_library->setLocalOnly(id, false);
            emit bookSynced();
        }
        if (!quiet && m_library && into && !named.isEmpty()) {
            for (const core::Collection& col : m_library->collections())
                if (col.id == into) intoCollection = col.name;
            if (!intoCollection.isEmpty()) m_library->addToCollection(into, named);
        }
        QString msg = read == 0 && bad == 0 ? tr("No EPUB books were found there.")
                      : quiet               ? count(added, tr("Added %1 new book from your folders."), tr("Added %1 new books from your folders."))
                                            : count(added, tr("Added %1 book."), tr("Added %1 books."));
        if (m_importer->wasCancelled())
            msg = added == 0 ? tr("Cancelled. No books were added.")
                             : tr("Cancelled.") + QLatin1Char(' ') + count(added, tr("%1 book was added before that."), tr("%1 books were added before that."));
        if (dups)
            msg += QLatin1Char('\n') + count(dups, tr("%1 was already in the library, so it wasn't added again:"),
                                             tr("%1 were already in the library, so they weren't added again:")) +
                   QLatin1Char(' ') + duplicates->join(QStringLiteral(", "));
        if (bad) msg += QLatin1Char('\n') + count(bad, tr("%1 file couldn't be added:"), tr("%1 files couldn't be added:")) + QLatin1Char('\n') + failures->join(QLatin1Char('\n'));
        if (!intoCollection.isEmpty())
            msg += QLatin1Char('\n') + count(int(named.size()), tr("%1 book is in \"%2\" now."), tr("%1 books are in \"%2\" now.")).arg(intoCollection);
        failures->clear();
        duplicates->clear();
        setMessage(msg);
        refresh();
    });

    m_sort->setCurrentIndex(qMax(0, m_sort->findData(m_settings.librarySort)));
    m_proxy->sortKey = m_sort->currentData().toString();
    m_proxy->reversed = m_settings.librarySortReversed;
    m_proxy->customRanks = m_settings.customRanks();
    updateSortButtons();
    setListMode(m_settings.libraryList);
    setTheme(m_theme);
    refresh();
}

LibraryView::~LibraryView() = default;

void LibraryView::setTheme(const Theme& t)
{
    m_theme = t;
    m_gridButton->setIcon(icons::icon("grid", t.fg));
    m_latestBookmark->setIcon(icons::icon("bookmarkGo", t.fg));
    m_listButton->setIcon(icons::icon("list", t.fg));
    m_dropLine->setStyleSheet(QStringLiteral("background: %1; border-radius: 2px;").arg(t.accent.name()));
    m_details->setIcon(icons::icon("info", t.fg, 20));
    m_details->setStyleSheet(QStringLiteral("QToolButton { background: %1; border: 1px solid %2; border-radius: 15px; padding: 0; } QToolButton:hover { border-color: %3; background: %4; }")
                                 .arg(t.surface.name(), t.line.name(), t.accent.name(), t.pop.name()));
    if (auto* d = dynamic_cast<CoverDelegate*>(m_grid->itemDelegate())) d->covers.clear();
    m_grid->viewport()->update();
    m_filters->viewport()->update();
    m_practice->setIcon(icons::icon("cards", t.fg, 18));
    const QIcon mark = icons::icon("computer", t.muted, 16);
    m_rows->setMark(mark);
    m_markIcon->setPixmap(mark.pixmap(QSize(16, 16), devicePixelRatioF()));
    for (int r = 0; r < m_model->rowCount(); ++r)
        if (QStandardItem* it = m_model->item(r); it && it->data(RoleLocal).toBool()) it->setIcon(mark);
}

void LibraryView::updatePracticeCount()
{
    // How many words there are to practice: said when the button is pointed at (a line under it while it was at the
    // bottom left).
    const int words = m_practiceCount ? m_practiceCount() : 0;
    const QString count = words == 0   ? tr("No Words Yet")
                          : words == 1 ? tr("1 Word in the Word List")
                                       : tr("%1 Words in the Word List").arg(QLocale().toString(words));
    m_practice->setToolTip(tr("Flashcards of the words you looked up or highlighted (Ctrl+P). %1.").arg(count));
}

void LibraryView::setSettingsNotKept(bool on) { m_notKept->setVisible(on); }

void LibraryView::setMessage(const QString& text)
{
    m_message->setText(text);
    m_message->setVisible(!text.isEmpty());
}

QString LibraryView::message() const { return m_message->isVisible() ? m_message->text() : QString(); }

bool LibraryView::isImporting() const { return m_importer->isBusy(); }

void LibraryView::updateAdding()
{
    m_cancelAdding->setVisible(isImporting() && m_message->isVisibleTo(this));
    m_cancelScan->setVisible(m_scanLine->isVisibleTo(this));
}

void LibraryView::cancelAdding()
{
    if (isImporting()) {
        // The book being read is finished; the message says so until then.
        m_importer->cancel();
        m_cancelAdding->setEnabled(false);
        setMessage(tr("Stopping after this book…"));
        return;
    }
    // A folder looked through for the first time: off the list again, as if it had not been added.
    for (const core::CatalogFolder& f : std::as_const(m_folders->list)) {
        if (!m_scanning.contains(f.id) || f.scanned.isValid()) continue;
        const QString path = f.path;
        m_folderInto.remove(f.id);
        removeLocalFolder(path);
        setMessage(tr("Cancelled. %1 wasn't added.").arg(QDir::toNativeSeparators(path)));
        break;
    }
    m_scanLine->setText(scanMessage());
    m_scanLine->setVisible(!m_scanLine->text().isEmpty());
    updateAdding();
}

int LibraryView::shownCollection() const { return m_filter.startsWith(QLatin1String("collection:")) ? m_filter.mid(11).toInt() : 0; }

QString LibraryView::collectionMark(int id) const
{
    for (const core::Collection& c : m_library ? m_library->collections() : QList<core::Collection>())
        if (c.id == id) return c.made.isNull() ? QStringLiteral("") : c.made;
    return {};
}

void LibraryView::refresh()
{
    // Books only on Google Drive too, while signed in (Sync's book files).
    m_books = m_library ? m_library->books(m_files && (!m_driveAvailable || m_driveAvailable())) : QList<core::LibraryBook>();
    m_members = m_library ? m_library->collectionMembers() : QHash<int, QSet<int>>();
    if (auto* d = dynamic_cast<CoverDelegate*>(m_grid->itemDelegate())) d->covers.clear();
    m_details->hide();
    // The place in a long list is kept: the first book on the screen stays there.
    QAbstractItemView* view = shownView();
    const int scrolled = view->verticalScrollBar()->value();
    int first = 0;
    if (view->model() == m_rows && scrolled > 0) first = bookIdAt(view->indexAt(QPoint(view == m_list ? 20 : m_grid->spacing() + 30, 20)));
    m_model->removeRows(0, m_model->rowCount());
    const QLocale loc;
    const QIcon mark = icons::icon("computer", m_theme.muted, 16);
    for (const core::LibraryBook& b : m_books) {
        const QString title = b.title.isEmpty() ? QFileInfo(b.path).completeBaseName() : b.title;
        auto* it = new QStandardItem(title);
        it->setEditable(false);
        it->setData(b.id, RoleId);
        it->setData(b.author, RoleAuthor);
        it->setData(b.progress, RoleProgress);
        it->setData(b.finished(), RoleFinished);
        it->setData(b.progress > 0.0005, RoleStarted);
        const bool missing = !onlyOnDrive(b.path) && !QFileInfo::exists(b.path);
        it->setData(missing, RoleMissing);
        if (!missing && !onlyOnDrive(b.path)) it->setData(b.path, RoleFile);
        it->setData(driveLabel(b), RoleOnDrive);
        it->setData(primaryLanguage(b.language), RoleLang);
        it->setData(folded(title + QLatin1Char(' ') + b.author), RoleSearch);
        it->setData(b.lastOpened.isValid() ? b.lastOpened.toMSecsSinceEpoch() : -1 - (QDateTime::currentMSecsSinceEpoch() - b.added.toMSecsSinceEpoch()), RoleRecent);
        it->setData(b.added.toMSecsSinceEpoch(), RoleAdded);
        it->setData(b.hasCover, RoleHasCover);
        it->setData(b.localOnly, RoleLocal);
        if (b.localOnly) it->setIcon(mark);
        it->setToolTip(title + (b.author.isEmpty() ? QString() : QStringLiteral("\n") + b.author) + QStringLiteral("\n") +
                       (onlyOnDrive(b.path) ? tr("On Google Drive: opening it downloads it") : QDir::toNativeSeparators(b.path)));
        QList<QStandardItem*> row{it};
        row << new QStandardItem(b.author) << new QStandardItem(languageName(b.language))
            << new QStandardItem(b.finished() ? tr("Finished") : b.progress > 0.0005 ? loc.toString(int(std::floor(b.progress * 100 + 1e-6))) + QStringLiteral("%") : tr("New"))
            << new QStandardItem(b.lastOpened.isValid() ? loc.toString(b.lastOpened.toLocalTime().date(), QLocale::ShortFormat) : QString())
            << new QStandardItem(loc.toString(b.added.toLocalTime().date(), QLocale::ShortFormat));
        for (QStandardItem* s : row) s->setEditable(false);
        m_model->appendRow(row);
    }
    readFolders();
    m_proxy->refilter();
    m_proxy->sort(0);
    rebuildFilters();
    updateShow();
    updateRows();
    updateContinue();
    if (m_picking) m_picking->leaveOut(m_members.value(m_pickingFor), m_pickingFor, m_folders->rowOf);   // its rows were made again too
    if (first && view->model() == m_rows)
        if (const int row = m_rows->rowOf(first); row >= 0) {
            view->scrollTo(m_rows->index(row, 0), QAbstractItemView::PositionAtTop);
            // The same row where it was: to the pixel.
            if (bookIdAt(view->indexAt(QPoint(view == m_list ? 20 : m_grid->spacing() + 30, 20))) == first && qAbs(view->verticalScrollBar()->value() - scrolled) < 400)
                view->verticalScrollBar()->setValue(scrolled);
        }
}

void LibraryView::rebuildFilters()
{
    m_filters->clear();
    auto header = [&](const QString& text) {
        auto* it = new QListWidgetItem(text, m_filters);
        it->setFlags(Qt::ItemIsEnabled);
        it->setData(Qt::UserRole + 2, true);
    };
    auto entry = [&](const QString& text, const QString& key, int count) {
        auto* it = new QListWidgetItem(text, m_filters);
        it->setData(Qt::UserRole, key);
        it->setData(Qt::UserRole + 1, count >= 0 ? QLocale().toString(count) : QString());
        it->setData(Qt::UserRole + 5, count);
        it->setData(Qt::UserRole + 3, key == m_filter);
        return it;
    };
    int all = 0, reading = 0, finished = 0, notStarted = 0;
    QMap<QString, int> langs;
    // The folders in a section of their own: the rest of the left side is about the other books.
    const bool own = m_settings.libraryOwnSection && !m_folders->list.isEmpty();
    for (const core::LibraryBook& b : m_books) {
        if (own && b.localOnly) continue;
        ++all;
        if (b.finished()) ++finished;
        else if (b.progress > 0.0005) ++reading;
        else ++notStarted;
        langs[primaryLanguage(b.language)]++;
    }
    const QStringList ofTheLibrary = langs.keys();
    if (!own) {
        all += m_folders->books;
        notStarted += m_folders->books;
        for (auto it = m_folders->languages.cbegin(); it != m_folders->languages.cend(); ++it) langs[it.key()] += it.value();
    }
    header(tr("LIBRARY"));
    entry(tr("All Books"), QStringLiteral("all"), all);
    entry(tr("Reading"), QStringLiteral("reading"), reading);
    entry(tr("Finished"), QStringLiteral("finished"), finished);
    entry(tr("Not Started"), QStringLiteral("notstarted"), notStarted);
    updatePracticeCount();
    if (own) {
        bool any = false;
        for (const core::CatalogFolder& f : std::as_const(m_folders->list)) {
            if (f.only == core::CatalogItem::Audiobook || (f.books == 0 && f.audiobooks > 0)) continue;
            if (!any) header(tr("THIS COMPUTER ONLY"));
            any = true;
            QListWidgetItem* it = entry(f.name(), QStringLiteral("folder:%1").arg(f.id), f.books);
            it->setData(Qt::UserRole + 4, QByteArray("computer"));
            it->setToolTip(QDir::toNativeSeparators(f.path));
        }
    }
    if (m_folders->audiobooks > 0) {
        header(tr("AUDIOBOOKS"));
        entry(tr("All Audiobooks"), QStringLiteral("audio:all"), m_folders->audiobooks)->setData(Qt::UserRole + 4, QByteArray("headphones"));
        entry(tr("Listening"), QStringLiteral("audio:listening"), int(m_folders->listening.size()));
        entry(tr("Finished"), QStringLiteral("audio:finished"), int(m_folders->finishedAudio.size()));
    }
    if (!langs.isEmpty()) {
        header(tr("LANGUAGES"));
        // Dozens of languages (Project Gutenberg has 70): those of the library's own books and the biggest, the others
        // one click away.
        QSet<QString> shown;
        if (langs.size() > kLanguagesShown + 2 && !m_allLanguages) {
            QList<QPair<int, QString>> bySize;
            for (auto it = langs.cbegin(); it != langs.cend(); ++it)
                if (!it.key().isEmpty()) bySize << qMakePair(-it.value(), it.key());
            std::sort(bySize.begin(), bySize.end());
            for (const auto& l : bySize.mid(0, kLanguagesShown)) shown.insert(l.second);
            for (const QString& l : ofTheLibrary) shown.insert(l);
            if (m_filter.startsWith(QLatin1String("lang:"))) shown.insert(m_filter.mid(5));
        }
        QList<QPair<QString, QString>> sorted;
        for (auto it = langs.cbegin(); it != langs.cend(); ++it)
            if (shown.isEmpty() || shown.contains(it.key())) sorted << qMakePair(languageName(it.key()), it.key());
        std::sort(sorted.begin(), sorted.end());
        for (const auto& l : sorted) entry(l.first, QStringLiteral("lang:") + l.second, langs.value(l.second));
        if (langs.size() > sorted.size()) entry(tr("More Languages"), QStringLiteral("more-languages"), int(langs.size() - sorted.size()));
        else if (langs.size() > kLanguagesShown + 2) entry(tr("Fewer Languages"), QStringLiteral("more-languages"), -1);
    }
    header(tr("COLLECTIONS"));
    if (m_library)
        for (const core::Collection& c : m_library->collections()) {
            QListWidgetItem* it = entry(c.name, QStringLiteral("collection:%1").arg(c.id), c.count + m_folders->inCollections.value(c.id));
            it->setToolTip(c.name + QLatin1Char('\n') + tr("Drag books here to add them. Right-click to add books, rename or delete."));
        }
    QListWidgetItem* add = entry(tr("+ New Collection"), QStringLiteral("new-collection"), -1);
    add->setToolTip(tr("Make a collection, then drag books onto it."));
    // A filter that no longer exists (a deleted collection) falls back to All Books.
    bool found = false;
    for (int i = 0; i < m_filters->count(); ++i)
        if (m_filters->item(i)->data(Qt::UserRole).toString() == m_filter) found = true;
    if (!found) setFilter(QStringLiteral("all"));
}

void LibraryView::updateHeading()
{
    QString name = tr("All Books");
    for (int i = 0; i < m_filters->count(); ++i)
        if (m_filters->item(i)->data(Qt::UserRole).toString() == m_filter) name = m_filters->item(i)->text();
    const int n = shownModel()->rowCount();
    // Part of what the entry on the left counts: "78,440 of 78,454".
    int of = -1;
    if (m_proxy->show != QLatin1String("all") && !m_settings.libraryOwnSection && m_search->text().trimmed().isEmpty() && !m_filter.startsWith(QLatin1String("collection:")))
        for (int i = 0; i < m_filters->count(); ++i)
            if (m_filters->item(i)->data(Qt::UserRole).toString() == m_filter) of = m_filters->item(i)->data(Qt::UserRole + 5).toInt();
    const bool audio = m_filter.startsWith(QLatin1String("audio:"));
    if (audio) name = m_filter == QLatin1String("audio:listening") ? tr("Listening") : m_filter == QLatin1String("audio:finished") ? tr("Finished") : tr("All Audiobooks");
    m_heading->setText(name + QStringLiteral(" · ") +
                       (of >= 0 ? tr("%1 of %2").arg(QLocale().toString(n), QLocale().toString(of))
                        : audio ? count(n, tr("%1 audiobook"), tr("%1 audiobooks"))
                                : count(n, tr("%1 book"), tr("%1 books"))));
    const bool emptyLibrary = m_books.isEmpty() && m_folders->books == 0;
    const bool emptyCollection = !emptyLibrary && shownCollection() > 0 && m_search->text().trimmed().isEmpty();
    m_empty->setText(emptyLibrary      ? tr("No books yet.\nClick Add Books, or drop EPUB files or a folder anywhere in this window.\nThe files stay where they are.")
                     : emptyCollection ? tr("No books in this collection yet.")
                     : audio && m_search->text().isEmpty() ? tr("None yet.") : audio ? tr("No audiobooks match.") : tr("No books match."));
    m_empty->setVisible(n == 0);
    m_empty->setAlignment(emptyCollection ? Qt::AlignHCenter | Qt::AlignBottom : Qt::AlignCenter);
    m_emptyAdd->setVisible(n == 0 && emptyCollection);
    if (auto* page = qobject_cast<QVBoxLayout*>(m_empty->parentWidget()->layout()))
        page->setStretch(page->count() - 1, n == 0 && emptyCollection ? 1 : 0);   // the words and the button in the middle together
    m_addFromLibrary->setVisible(shownCollection() > 0 && !emptyLibrary);
    m_views->setVisible(n > 0);
    m_markNote->setVisible(n > 0 && !audio && !m_folders->list.isEmpty() && !m_filter.startsWith(QLatin1String("folder:")) &&
                           m_proxy->show != QLatin1String("synced"));
}

void LibraryView::updateContinue()
{
    m_continueId = 0;
    const core::LibraryBook* best = nullptr;
    for (const core::LibraryBook& b : m_books)
        if (b.lastOpened.isValid() && !b.finished() && (QFileInfo::exists(b.path) || onlyOnDrive(b.path)) && (!best || b.lastOpened > best->lastOpened))
            best = &b;
    m_continueBar->setVisible(best != nullptr);
    if (!best) return;
    m_continueId = best->id;
    const QString title = best->title.size() > 60 ? best->title.left(58).trimmed() + QStringLiteral("…") : best->title;
    QStringList parts{tr("Continue Reading: <b>%1</b>").arg(title.toHtmlEscaped())};
    m_continueText->setToolTip(best->title);
    if (!best->pageLabel.isEmpty() && !best->pageCount.isEmpty()) parts << tr("Page %1 of %2").arg(best->pageLabel, best->pageCount);
    parts << QLocale().toString(int(std::floor(best->progress * 100 + 1e-6))) + QStringLiteral("%");
    m_continueText->setText(parts.join(QStringLiteral(" · ")));
}

void LibraryView::setFilter(const QString& key)
{
    if (key != m_filter) m_folderLanguage.clear();
    m_filter = key;
    m_proxy->filter = key;
    m_proxy->folderLanguage = m_folderLanguage;
    for (int i = 0; i < m_filters->count(); ++i)
        m_filters->item(i)->setData(Qt::UserRole + 3, m_filters->item(i)->data(Qt::UserRole).toString() == key);
    updateShow();
    m_proxy->refilter();
    updateRows();
}

QString LibraryView::searchText() const { return m_search->text().trimmed(); }

void LibraryView::setSearch(const QString& text)
{
    if (m_search->text() != text) m_search->setText(text);
    m_proxy->search = folded(text.simplified());
    m_proxy->refilter();
    updateRows();
}

void LibraryView::setSort(const QString& key)
{
    const int i = m_sort->findData(key);
    if (i < 0) return;
    m_sort->setCurrentIndex(i);
    // Custom chosen before any book was moved: it starts as the books show now, so nothing jumps.
    if (key == QLatin1String("custom") && m_settings.libraryCustomOrder.isEmpty() && m_proxy->sortKey != key) {
        m_settings.setCustomOrder(allInOrder());
        emit settingsChanged();
    }
    // Another sort starts its own way round (A to Z, newest first).
    if (key != m_settings.librarySort) m_settings.librarySortReversed = false;
    m_proxy->sortKey = key;
    m_proxy->reversed = m_settings.librarySortReversed;
    m_proxy->customRanks = m_settings.customRanks();
    m_proxy->invalidate();
    m_proxy->sort(0);
    m_settings.librarySort = key;
    updateSortButtons();
    if (shownModel() == m_rows) updateRows();
}

void LibraryView::setSortReversed(bool reversed)
{
    m_settings.librarySortReversed = reversed;
    m_proxy->reversed = reversed;
    m_proxy->invalidate();
    m_proxy->sort(0);
    updateSortButtons();
    if (shownModel() == m_rows) updateRows();
}

void LibraryView::updateSortButtons()
{
    const bool custom = m_proxy->sortKey == QLatin1String("custom");
    m_sortOrder->setText(Settings::librarySortOrderName(m_proxy->sortKey, m_proxy->reversed));
    m_sortOrder->setVisible(!custom);
    m_resetOrder->setVisible(custom);
}

QList<int> LibraryView::allInOrder() const
{
    QList<QModelIndex> rows;
    for (int r = 0; r < m_model->rowCount(); ++r) rows << m_model->index(r, 0);
    std::stable_sort(rows.begin(), rows.end(), [this](const QModelIndex& a, const QModelIndex& b) { return m_proxy->before(a, b); });
    QList<int> out;
    for (const QModelIndex& i : rows) out << i.data(RoleId).toInt();
    return out;
}

void LibraryView::moveBooks(const QList<int>& ids, int anchor, bool after)
{
    if (ids.isEmpty() || ids.contains(anchor)) return;   // dropped on itself: stays
    // Every book in the order shown now (the sort chosen, or Custom), the moved ones in their new place.
    m_settings.setCustomOrder(Settings::moveBooks(allInOrder(), ids, anchor, after));
    m_proxy->customRanks = m_settings.customRanks();
    if (m_proxy->sortKey != QLatin1String("custom")) setSort(QStringLiteral("custom"));
    else {
        m_proxy->invalidate();
        m_proxy->sort(0);
    }
    emit settingsChanged();
}

void LibraryView::previewMove(const QList<int>& ids, int anchor, bool after)
{
    if (ids.isEmpty() || ids.contains(anchor)) return;   // over itself: stays
    if (m_previewing && anchor == m_previewAnchor && after == m_previewAfter) return;
    if (!m_previewing) {
        m_previewing = true;
        m_orderBefore = m_settings.libraryCustomOrder;
        m_sortBefore = m_settings.librarySort;
        m_reversedBefore = m_settings.librarySortReversed;
    }
    m_previewAnchor = anchor;
    m_previewAfter = after;
    // As moveBooks, without saving: that waits for the drop. The books that change places slide there.
    QAbstractItemView* view = shownView();
    m_slides->before(view);
    m_settings.setCustomOrder(Settings::moveBooks(allInOrder(), ids, anchor, after));
    m_proxy->customRanks = m_settings.customRanks();
    if (m_proxy->sortKey != QLatin1String("custom")) setSort(QStringLiteral("custom"));
    else {
        m_proxy->invalidate();
        m_proxy->sort(0);
    }
    m_slides->after(view);
}

QAbstractItemView* LibraryView::shownView() const
{
    return m_views->currentWidget() == m_list ? static_cast<QAbstractItemView*>(m_list) : static_cast<QAbstractItemView*>(m_grid);
}

void LibraryView::dragStarted(const QList<int>& ids)
{
    m_dragging = true;
    m_slides->dragged = QSet<int>(ids.begin(), ids.end());
    shownView()->viewport()->update();
}

void LibraryView::dragEnded()
{
    // A drag of books is over: an order only previewed goes back, and the outline is a book again.
    m_dragging = false;
    endOrderPreview(false);
    if (!m_slides->dragged.isEmpty()) {
        m_slides->dragged.clear();
        shownView()->viewport()->update();
    }
}

int LibraryView::slidesRunning() const { return m_slides->running(); }
QList<QWidget*> LibraryView::slidePictures() const { return m_slides->pictures(); }
void LibraryView::setSlideMsForTests(int ms) { m_slides->ms = ms; }
bool LibraryView::showsDropSpot(int bookId) const { return m_slides->dragged.contains(bookId); }

void LibraryView::endOrderPreview(bool keep)
{
    if (!m_previewing) return;
    m_previewing = false;
    m_previewAnchor = 0;
    if (keep) {
        emit settingsChanged();   // the order shown is the order kept
        return;
    }
    // Given up (the drag left the books, or Esc): everything as it was, sliding back.
    QAbstractItemView* view = shownView();
    m_slides->before(view);
    m_settings.libraryCustomOrder = m_orderBefore;
    m_proxy->customRanks = m_settings.customRanks();
    m_settings.librarySort = m_sortBefore;
    setSort(m_sortBefore);
    m_settings.librarySortReversed = m_reversedBefore;
    setSortReversed(m_reversedBefore);
    m_slides->after(view);
}

bool LibraryView::resetOrder()
{
    if (m_confirm && !m_confirm(tr("Reset Order"), tr("Put the books back in the default order (Recently Read)? The order arranged is forgotten.")))
        return false;
    m_settings.libraryCustomOrder.clear();
    m_proxy->customRanks.clear();
    setSort(QStringLiteral("recent"));
    emit settingsChanged();
    return true;
}

void LibraryView::setListMode(bool list)
{
    m_views->setCurrentWidget(list ? static_cast<QWidget*>(m_list) : m_grid);
    m_listButton->setChecked(list);
    m_gridButton->setChecked(!list);
    m_settings.libraryList = list;
}

QList<int> LibraryView::visibleBookIds() const
{
    QList<int> out;
    if (shownModel() == m_rows) {
        for (int r = 0; r < m_rows->rowCount(); ++r) out << m_rows->idAt(r);
        return out;
    }
    for (int r = 0; r < m_proxy->rowCount(); ++r) out << m_proxy->index(r, 0).data(RoleId).toInt();
    return out;
}

const core::LibraryBook* LibraryView::bookById(int id) const
{
    for (const core::LibraryBook& b : m_books)
        if (b.id == id) return &b;
    return nullptr;
}

int LibraryView::bookIdAt(const QModelIndex& index) const { return index.isValid() ? index.siblingAtColumn(0).data(RoleId).toInt() : 0; }

void LibraryView::activate(const QModelIndex& index)
{
    if (QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) return;   // selecting, not opening
    if (const int id = bookIdAt(index)) openBookById(id);
}

void LibraryView::openBookById(int id)
{
    if (id < 0) {
        openFolderItem(id);
        return;
    }
    const core::LibraryBook* b = bookById(id);
    if (!b) return;
    if (onlyOnDrive(b->path)) {
        // From another device: downloaded first, then opened.
        if (m_files && m_files->download(id)) {
            m_openAfterDownload = id;
            setMessage(tr("Downloading \"%1\" from Google Drive…").arg(b->title));
        } else {
            setMessage(tr("\"%1\" isn't on Google Drive yet. The device that has it uploads it at its next sync (Settings > Sync > "
                          "Upload Books).").arg(b->title));
        }
        return;
    }
    if (!QFileInfo::exists(b->path)) {
        setMessage(tr("The file of \"%1\" isn't at %2 any more. Right-click the book to locate it or remove it from the library.")
                       .arg(b->title, QDir::toNativeSeparators(b->path)));
        return;
    }
    emit openRequested(b->path);
}

void LibraryView::setBookFiles(core::BookFiles* files, std::function<bool()> available)
{
    m_files = files;
    m_driveAvailable = std::move(available);
    if (!m_files) return;
    connect(m_files, &core::BookFiles::downloaded, this, [this](int id, const QString& path) {
        refresh();
        if (id != m_openAfterDownload) return;
        m_openAfterDownload = 0;
        setMessage(QString());
        emit openRequested(path);
    });
    connect(m_files, &core::BookFiles::downloadFailed, this, [this](int id, const QString& error) {
        updateDriveLabel(id);
        if (id != m_openAfterDownload) return;
        m_openAfterDownload = 0;
        const core::LibraryBook* b = bookById(id);
        setMessage(tr("\"%1\" couldn't be downloaded: %2").arg(b ? b->title : QString(), error));
    });
    connect(m_files, &core::BookFiles::progress, this, [this](const QString&, double) {
        if (const int id = m_files->downloadingBook()) updateDriveLabel(id);
    });
}

QString LibraryView::driveLabel(const core::LibraryBook& b) const
{
    if (!onlyOnDrive(b.path)) return {};
    if (m_files && m_files->downloadingBook() == b.id) return tr("Downloading…");
    const QString hash = m_library ? m_library->contentHash(b.id) : QString();
    if (m_files && m_files->isOnDrive(hash)) {
        const qint64 size = m_files->sizeOnDrive(hash);
        return size > 0 ? tr("On Google Drive · %1").arg(QLocale().formattedDataSize(size, 1)) : tr("On Google Drive");
    }
    return tr("On Another Device");
}

void LibraryView::updateDriveLabel(int id)
{
    const core::LibraryBook* b = bookById(id);
    if (!b) return;
    QString label = driveLabel(*b);
    if (m_files && m_files->downloadingBook() == id && m_files->fraction() >= 0)
        label = tr("Downloading… %1").arg(QLocale().toString(int(m_files->fraction() * 100)) + QStringLiteral("%"));
    for (int r = 0; r < m_model->rowCount(); ++r)
        if (QStandardItem* it = m_model->item(r); it && it->data(RoleId).toInt() == id) it->setData(label, RoleOnDrive);
}

QString LibraryView::driveLabelShown(int bookId) const
{
    for (int r = 0; r < m_model->rowCount(); ++r)
        if (QStandardItem* it = m_model->item(r); it && it->data(RoleId).toInt() == bookId) return it->data(RoleOnDrive).toString();
    return {};
}

void LibraryView::refreshSoon()
{
    if (!m_refreshTimer) {
        m_refreshTimer = new QTimer(this);
        m_refreshTimer->setSingleShot(true);
        m_refreshTimer->setInterval(400);
        connect(m_refreshTimer, &QTimer::timeout, this, &LibraryView::refresh);
    }
    m_refreshTimer->start();
}

void LibraryView::locateBook(int id, const QString& newPath)
{
    if (!m_library || newPath.isEmpty()) return;
    const int other = m_library->bookIdForPath(newPath);
    if (other && other != id) {
        setMessage(tr("That file is already in the library."));
        return;
    }
    m_library->setPath(id, newPath);
    setMessage(QString());
    refresh();
}

void LibraryView::removeBook(int id)
{
    if (!m_library) return;
    m_library->removeBook(id);
    refresh();
}

void LibraryView::addToCollection(int collectionId, const QList<int>& bookIds)
{
    const QString mark = collectionMark(collectionId);
    if (mark.isNull() || bookIds.isEmpty()) return;
    QList<int> own;
    QList<qint64> fromFolders;
    for (int id : bookIds) {
        if (id > 0) own << id;
        else if (id < 0) fromFolders << -qint64(id);
    }
    m_library->addToCollection(collectionId, own);
    if (m_catalog) m_catalog->addToCollection(collectionId, mark, fromFolders);   // no file is opened: all of them at once
    refresh();
    for (const core::Collection& c : m_library->collections())
        if (c.id == collectionId)
            setMessage(count(int(bookIds.size()), tr("%1 book is in \"%2\" now."), tr("%1 books are in \"%2\" now.")).arg(c.name));
}

void LibraryView::removeFromCollection(int collectionId, const QList<int>& bookIds)
{
    if (!m_library) return;
    QList<int> own;
    QList<qint64> fromFolders;
    for (int id : bookIds) {
        if (id > 0) own << id;
        else if (id < 0) fromFolders << -qint64(id);
    }
    m_library->removeFromCollection(collectionId, own);
    if (m_catalog) m_catalog->removeFromCollection(collectionId, fromFolders);
    refresh();
}

PickBooksDialog* LibraryView::pickBooksFor(int collectionId)
{
    QString name;
    for (const core::Collection& c : m_library ? m_library->collections() : QList<core::Collection>())
        if (c.id == collectionId) name = c.name;
    if (name.isEmpty()) return nullptr;
    auto* dialog = new PickBooksDialog(name, m_model, m_catalog, m_theme, window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setCovers([this](int id) { return m_library ? m_library->cover(id) : QByteArray(); });
    // What is in it already isn't offered again.
    dialog->leaveOut(m_members.value(collectionId), collectionId, m_folders->rowOf);
    connect(dialog, &QDialog::accepted, this, [this, dialog, collectionId] {
        m_picking = nullptr;
        addToCollection(collectionId, dialog->picked());
    });
    m_picking = dialog;
    m_pickingFor = collectionId;
    dialog->open();
    return dialog;
}

void LibraryView::setFinished(int id, bool finished)
{
    if (!m_library) return;
    m_library->setFinished(id, finished);
    refresh();
}

bool LibraryView::markUnread(const QList<int>& ids)
{
    // Mark as Unread (the owner's request, 2026-12-04): asked first, as the place in the book is forgotten everywhere.
    if (!m_library || ids.isEmpty()) return false;
    const QString what = ids.size() == 1 ? tr("\"%1\"").arg(bookById(ids.first()) ? bookById(ids.first())->title : QString())
                                         : count(int(ids.size()), tr("%1 book"), tr("%1 books"));
    if (m_confirm && !m_confirm(tr("Mark as Unread"),
                                tr("Mark %1 as unread? The place reached is forgotten, on your other devices too. Highlights, notes, "
                                   "bookmarks, words and reading time stay.").arg(what)))
        return false;
    for (int i : ids) m_library->markUnread(i);
    refresh();
    emit markedUnread();
    return true;
}

void LibraryView::addBooks(const QStringList& filesOrFolders)
{
    if (filesOrFolders.isEmpty()) return;
    // Files of a folder kept on this computer are listed already: nothing to read, however many they are.
    QStringList files = filesOrFolders;
    if (m_catalog && !m_importSync) {
        for (QString& f : files) f = QDir::cleanPath(QDir::fromNativeSeparators(f));
        const QList<qint64> items = m_catalog->idsOf(files);
        QStringList others;
        QList<int> listed;
        for (qsizetype i = 0; i < files.size(); ++i) {
            if (!items.value(i)) others << filesOrFolders.at(i);
            else listed << m_folders->rowOf.value(items.at(i), -int(items.at(i)));
        }
        if (!listed.isEmpty()) {
            if (shownCollection()) addToCollection(shownCollection(), listed);
            else setMessage(count(int(listed.size()), tr("%1 of these books is in the library already."), tr("%1 of these books are in the library already.")));
        }
        files = others;
        if (files.isEmpty()) return;
    }
    if (!isImporting()) m_importInto = shownCollection();   // where they go, whatever is looked at meanwhile
    setMessage(tr("Adding books…"));
    if (m_library) m_importer->setFoldersLeftOut(m_library->localFolders());   // their books are listed already
    m_importer->add(files);
    updateAdding();
}

void LibraryView::chooseFilesToAdd()
{
    QStringList patterns;
    for (const QString& s : core::FormatRegistry::instance().fileSuffixes()) patterns << QStringLiteral("*.") + s;
    const QString dir = m_settings.lastFolder.isEmpty() ? QDir::homePath() : m_settings.lastFolder;
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add Books"), dir, tr("E-books (%1)").arg(patterns.join(QLatin1Char(' '))));
    if (files.isEmpty()) return;
    m_settings.lastFolder = QFileInfo(files.first()).absolutePath();
    addBooks(files);
}

void LibraryView::chooseFolderToAdd()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Add a Folder of Books"), m_settings.lastFolder.isEmpty() ? QDir::homePath() : m_settings.lastFolder);
    if (dir.isEmpty()) return;
    m_settings.lastFolder = dir;
    askAboutFolder(dir, false);
}

void LibraryView::chooseAudiobooksToAdd()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Add a Folder of Audiobooks"), m_settings.lastFolder.isEmpty() ? QDir::homePath() : m_settings.lastFolder);
    if (dir.isEmpty()) return;
    m_settings.lastFolder = dir;
    askAboutFolder(dir, true);
}

AddFolderDialog* LibraryView::askAboutFolder(const QString& dir, bool audiobooks)
{
    // Where its books stay, asked before anything is added (the owner's request, 2026-12-28: "make sure that when I go to
    // add this folder, there's like an option to exclude that folder and only add that folder as a local copy").
    const QString d = QDir::cleanPath(QDir::fromNativeSeparators(dir));
    if (audiobooks) {   // never uploaded: nothing to choose
        addLocalFolder(d, core::CatalogItem::Audiobook);
        return nullptr;
    }
    auto* dialog = new AddFolderDialog(d, m_theme, window());
    dialog->setSyncOn(m_files && m_driveAvailable && m_driveAvailable());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setConfirm(m_confirm);
    connect(dialog, &QDialog::accepted, this, [this, dialog, d] {
        if (dialog->thisComputerOnly()) {
            addLocalFolder(d, dialog->skipsAudio() ? int(core::CatalogItem::Book) : -1, dialog->looksForNew());
        } else if (dialog->looksForNew()) {
            addFolder(d);
        } else {
            addBooks({d});
        }
    });
    dialog->open();
    return dialog;
}

void LibraryView::addFolder(const QString& dir)
{
    const QString d = QDir::cleanPath(QDir::fromNativeSeparators(dir));
    if (!m_settings.libraryFolders.contains(d, Qt::CaseInsensitive)) {
        m_settings.libraryFolders << d;
        emit settingsChanged();
    }
    addBooks({d});
}

void LibraryView::checkFolders()
{
    if (m_catalog)
        for (const core::CatalogFolder& f : m_catalog->folders())
            if (f.watched || !f.scanned.isValid()) m_catalog->scan(f.id);
    if (!m_library || m_settings.libraryFolders.isEmpty() || isImporting()) return;
    QStringList existing;
    for (const QString& f : m_settings.libraryFolders)
        if (QFileInfo(f).isDir() && !m_library->isInLocalFolder(f + QStringLiteral("/x"))) existing << f;   // a folder that is gone (an unplugged drive) is skipped this time
    if (existing.isEmpty()) return;
    m_quietImport = true;
    m_importer->setFoldersLeftOut(m_library->localFolders());
    m_importer->add(existing, m_library->bookPaths());
}

void LibraryView::newCollection()
{
    if (!m_prompt) return;
    m_prompt(tr("New Collection"), tr("Collection name"), [this](const QString& name) -> QString {
        if (name.trimmed().isEmpty()) return tr("Type a name for the collection.");
        const int id = m_library ? m_library->createCollection(name) : 0;
        if (!id) return tr("There is already a collection called \"%1\".").arg(name.trimmed());
        refresh();
        setFilter(QStringLiteral("collection:%1").arg(id));
        setMessage(tr("Add books to \"%1\": right-click it in the side panel and choose Add Books From Library, or drag books onto it.").arg(name.trimmed()));
        return {};
    });
}

void LibraryView::showBookMenu(const QPoint& globalPos, const QModelIndex& index)
{
    const int id = bookIdAt(index);
    const core::LibraryBook* b = bookById(id);
    if (!b && id >= 0) return;
    QAbstractItemView* view = m_views->currentWidget() == m_list ? static_cast<QAbstractItemView*>(m_list) : m_grid;
    if (!view->selectionModel()->isSelected(index)) view->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QList<int> ids;
    for (const QModelIndex& i : view->selectionModel()->selectedIndexes())
        if (i.column() == 0) ids << i.data(RoleId).toInt();
    if (ids.isEmpty()) ids << id;
    if (std::any_of(ids.cbegin(), ids.cend(), [](int i) { return i < 0; })) {
        showFolderItemMenu(globalPos, ids, id);
        return;
    }

    QMenu menu(this);
    const bool onDrive = onlyOnDrive(b->path);
    const bool missing = !onDrive && !QFileInfo::exists(b->path);
    if (!missing) menu.addAction(onDrive ? tr("Download and Open") : tr("Open"), this, [this, id] { openBookById(id); });
    if (ids.size() == 1) menu.addAction(tr("Details"), this, [this, id] { showDetails(id); });
    if (missing)
        menu.addAction(tr("Locate File…"), this, [this, id] {
            const QString f = QFileDialog::getOpenFileName(this, tr("Locate Book File"), m_settings.lastFolder, tr("E-books (*.epub)"));
            locateBook(id, f);
        });
    else if (!onDrive)
        menu.addAction(tr("Show File in Folder"), this, [b] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(b->path).absolutePath())); });
    fillCollections(menu.addMenu(tr("Add to Collection")), ids);
    if (m_filter.startsWith(QLatin1String("collection:"))) {
        const int c = m_filter.mid(11).toInt();
        menu.addAction(tr("Remove from This Collection"), this, [this, c, ids] { removeFromCollection(c, ids); });
    }
    menu.addSeparator();
    if (ids.size() == 1) menu.addAction(tr("Edit Details…"), this, [this, id] { editDetails(id); });
    if (b->finished()) menu.addAction(tr("Mark as Not Finished"), this, [this, ids] { for (int i : ids) setFinished(i, false); });
    else menu.addAction(tr("Mark as Finished"), this, [this, ids] { for (int i : ids) setFinished(i, true); });
    if (b->finished() || b->started()) menu.addAction(tr("Mark as Unread"), this, [this, ids] { markUnread(ids); });
    if (b->localOnly) menu.addAction(tr("Sync This Book"), this, [this, ids] { syncBooks(ids); });
    menu.addSeparator();   // what takes the book away, apart from the rest
    menu.addAction(tr("Remove from Library"), this, [this, ids] {
        const QString what = ids.size() == 1 ? tr("\"%1\"").arg(bookById(ids.first()) ? bookById(ids.first())->title : QString())
                                             : count(int(ids.size()), tr("%1 book"), tr("%1 books"));
        if (m_confirm && !m_confirm(tr("Remove from Library"), tr("Remove %1 from the library? The files stay where they are.").arg(what))) return;
        for (int i : ids) m_library->removeBook(i);
        refresh();
    });
    menu.exec(globalPos);
}

void LibraryView::fillCollections(QMenu* menu, const QList<int>& ids, BookInfoDialog* details)
{
    if (m_library)
        for (const core::Collection& c : m_library->collections())
            menu->addAction(c.name, this, [this, c, ids, details] {
                addToCollection(c.id, ids);
                if (details) details->say(tr("Added to \"%1\".").arg(c.name));
            });
    if (!menu->isEmpty()) menu->addSeparator();
    menu->addAction(tr("New Collection…"), this, [this, ids, details] {
        if (!m_prompt) return;
        if (details) details->reject();   // its name is asked for in the library
        m_prompt(tr("New Collection"), tr("Collection name"), [this, ids](const QString& name) -> QString {
            const int c = m_library ? m_library->createCollection(name) : 0;
            if (!c) return name.trimmed().isEmpty() ? tr("Type a name for the collection.") : tr("There is already a collection called \"%1\".").arg(name.trimmed());
            addToCollection(c, ids);
            return {};
        });
    });
}

BookInfo LibraryView::infoOf(int id) const
{
    BookInfo out;
    qint64 item = id < 0 ? -qint64(id) : 0;   // a folder's
    if (const core::LibraryBook* b = bookById(id); b && id > 0) {
        out.id = id;
        out.title = b->title.isEmpty() ? QFileInfo(b->path).completeBaseName() : b->title;
        out.author = b->author;
        out.language = primaryLanguage(b->language);
        out.progress = b->finished() ? tr("Finished")
                       : b->progress > 0.0005 ? QLocale().toString(int(std::floor(b->progress * 100 + 1e-6))) + QStringLiteral("%")
                                              : tr("Not Started");
        out.added = QLocale().toString(b->added.toLocalTime().date(), QLocale::ShortFormat);
        if (!onlyOnDrive(b->path) && QFileInfo::exists(b->path)) out.path = b->path;
        if (b->hasCover) out.cover.loadFromData(m_library->cover(id));
        item = m_folders->rowOf.key(id, 0);
    }
    if (!item || !m_catalog) return out;
    const core::CatalogItem i = m_catalog->item(item);
    if (!i.id || i.kind == core::CatalogItem::Audiobook) return out;
    if (!out.id) {
        out.id = id;
        out.title = i.title;
        out.author = i.author;
        out.language = primaryLanguage(i.language);
        if (QFileInfo::exists(i.path)) out.path = i.path;
    }
    if (i.number > 0) {
        out.gutenberg = m_catalog->gutenberg()->book(i.number);
        out.gutenberg.number = i.number;   // also when their list doesn't know it
    }
    return out;
}

BookInfoDialog* LibraryView::showDetails(int id)
{
    const BookInfo info = infoOf(id);
    if (!info.id) return nullptr;
    m_details->hide();
    core::GutenbergFacts* facts = m_catalog && !m_folders->list.isEmpty() ? m_catalog->gutenberg() : nullptr;
    auto* dialog = new BookInfoDialog(info, facts, m_theme, window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setCollections([this, dialog, id](QMenu* menu) { fillCollections(menu, {id}, dialog); });
    connect(dialog, &BookInfoDialog::openRequested, this, &LibraryView::openBookById);
    if (facts)
        connect(facts, &core::GutenbergFacts::changed, dialog, [this, dialog, id] {
            if (const BookInfo now = infoOf(id); now.id) dialog->setInfo(now);
        });
    dialog->open();
    return dialog;
}

void LibraryView::placeDetailsButton(const QModelIndex& index)
{
    if (!index.isValid() || index.data(RoleAudio).toBool() || m_dragging) {
        m_details->hide();
        return;
    }
    // In the cover's lower corner, on the right.
    const QRectF cover = static_cast<CoverDelegate*>(m_coverDelegate)->coverRect(m_grid->visualRect(index), false);
    m_detailsFor = index.data(RoleId).toInt();
    m_details->move(int(cover.right()) - m_details->width() - 6, int(cover.bottom()) - m_details->height() - 6);
    m_details->show();
    m_details->raise();
}

QDialog* LibraryView::editDetails(int id)
{
    // Edit Details… (the owner's request, 2026-11-30: "change a book's name internally"): the title and author shown in
    // the library, the reader and on the other devices; the file is never changed.
    const core::LibraryBook* b = bookById(id);
    if (!b || !m_library) return nullptr;
    auto* d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("Edit Details"));
    d->setProperty("testId", "bookDetailsDialog");
    d->setMinimumWidth(420);
    auto* form = new QFormLayout(d);
    auto* title = new QLineEdit(b->title);
    title->setProperty("testId", "bookTitleEdit");
    auto* author = new QLineEdit(b->author);
    author->setProperty("testId", "bookAuthorEdit");
    form->addRow(tr("Title"), title);
    form->addRow(tr("Author"), author);
    auto* note = new QLabel(tr("Shown in the library, the reader and on your other devices. The book's file isn't changed."));
    note->setObjectName(QStringLiteral("Muted"));
    note->setWordWrap(true);
    form->addRow(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Save"));
    buttons->button(QDialogButtonBox::Save)->setProperty("testId", "bookDetailsSave");
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    form->addRow(buttons);
    auto save = buttons->button(QDialogButtonBox::Save);
    connect(title, &QLineEdit::textChanged, save, [save](const QString& t) { save->setEnabled(!t.trimmed().isEmpty()); });
    connect(buttons, &QDialogButtonBox::rejected, d, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, d, [this, d, id, title, author] {
        if (!m_library->setDetails(id, title->text(), author->text())) return;
        refresh();
        emit detailsChanged(id);
        d->accept();
    });
    d->open();
    title->setFocus();
    title->selectAll();
    return d;
}

void LibraryView::showCollectionMenu(const QPoint& globalPos, QListWidgetItem* item)
{
    const QString key = item ? item->data(Qt::UserRole).toString() : QString();
    if (!key.startsWith(QLatin1String("collection:")) || !m_library) return;
    const int id = key.mid(11).toInt();
    const QString name = item->text();
    QMenu menu(this);
    menu.setProperty("testId", "collectionMenu");
    menu.addAction(tr("Add Books From Library…"), this, [this, id] { pickBooksFor(id); });
    menu.addSeparator();
    menu.addAction(tr("Rename…"), this, [this, id] {
        if (!m_prompt) return;
        m_prompt(tr("Rename Collection"), tr("New name"), [this, id](const QString& n) -> QString {
            if (!m_library->renameCollection(id, n)) return n.trimmed().isEmpty() ? tr("Type a name.") : tr("That name is taken.");
            refresh();
            return {};
        });
    });
    menu.addAction(tr("Delete Collection"), this, [this, id, name] {
        if (m_confirm && !m_confirm(tr("Delete Collection"), tr("Delete the collection \"%1\"? Its books stay in the library.").arg(name))) return;
        m_library->deleteCollection(id);
        refresh();
    });
    menu.exec(globalPos);
}

void LibraryView::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->mimeData()->hasUrls()) e->acceptProposedAction();
}

void LibraryView::dropEvent(QDropEvent* e)
{
    QStringList paths;
    QStringList folders;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile()) (QFileInfo(u.toLocalFile()).isDir() ? folders : paths) << u.toLocalFile();
    e->acceptProposedAction();
    if (!paths.isEmpty()) addBooks(paths);
    for (const QString& f : std::as_const(folders)) addDroppedFolder(f);
}

void LibraryView::addDroppedFolder(const QString& dir)
{
    // A folder of a few books is added at once, as ever; one of thousands (all of Project Gutenberg) never without asking
    // where they stay.
    setMessage(tr("Looking at %1…").arg(QDir::toNativeSeparators(dir)));
    auto* watch = new QFutureWatcher<int>(this);
    connect(watch, &QFutureWatcher<int>::finished, this, [this, watch, dir] {
        watch->deleteLater();
        setMessage(QString());
        if (watch->result() > AddFolderDialog::kManyBooks) askAboutFolder(dir, false);
        else addBooks({dir});
    });
    watch->setFuture(QtConcurrent::run([dir] {
        std::atomic<bool> stop{false};
        return core::LocalCatalog::contents(dir, stop, [&stop](const core::LocalCatalog::Contents& so) {
                   if (so.books > AddFolderDialog::kManyBooks) stop = true;
               }).books;
    }));
}

int LibraryView::zoom() const { return m_settings.libraryZoomPct; }

void LibraryView::zoomTo(int pct)
{
    pct = qBound(50, pct, 250);
    if (pct == m_settings.libraryZoomPct) return;
    m_settings.libraryZoomPct = pct;
    static_cast<CoverDelegate*>(m_coverDelegate)->scale = pct / 100.0;
    // The tiles have a new size: lay the grid out again so as many as fit go on each row.
    emit m_coverDelegate->sizeHintChanged(shownModel()->index(0, 0));
    m_grid->setUniformItemSizes(false);
    m_grid->setUniformItemSizes(true);
    m_grid->doItemsLayout();
    m_grid->viewport()->update();
    emit settingsChanged();
}

bool LibraryView::dropPlace(QAbstractItemView* view, const QPoint& at, int* anchor, bool* after, QRect* line) const
{
    const int n = m_proxy->rowCount();
    if (n == 0) return false;
    int row = n - 1;
    bool behind = true;   // after the book (its right or lower half), else in front of it
    QRect r;
    if (view == m_list) {
        const QModelIndex i = m_list->indexAt(at);
        if (i.isValid()) {
            row = i.row();
            r = m_list->visualRect(i.siblingAtColumn(0));
            behind = at.y() >= r.center().y();
        } else {
            r = m_list->visualRect(m_proxy->index(row, 0));   // below the last row: after it
        }
        const int y = behind ? r.bottom() + 1 : r.top();
        if (line) *line = QRect(8, y - 1, m_list->viewport()->width() - 16, 3);
    } else {
        // The line of covers at the pointer's height, then the first cover whose middle is right of the pointer.
        const int gap = m_grid->spacing();
        QList<int> onLine;
        for (int k = 0; k < n; ++k) {
            const QRect q = m_grid->visualRect(m_proxy->index(k, 0));
            if (at.y() >= q.top() - gap && at.y() <= q.bottom() + gap) onLine << k;
        }
        if (onLine.isEmpty()) {
            if (at.y() < m_grid->visualRect(m_proxy->index(0, 0)).top()) {
                row = 0;
                behind = false;
            }   // else below them all: after the last
        } else {
            row = onLine.last();
            for (int k : std::as_const(onLine))
                if (at.x() < m_grid->visualRect(m_proxy->index(k, 0)).center().x()) {
                    row = k;
                    behind = false;
                    break;
                }
        }
        r = m_grid->visualRect(m_proxy->index(row, 0));
        const int x = behind ? r.right() + 1 + gap / 2 : r.left() - gap / 2;
        if (line) *line = QRect(x - 2, r.top() + 10, 4, qMax(20, r.height() - 20));
    }
    *anchor = m_proxy->index(row, 0).data(RoleId).toInt();
    *after = behind;
    return *anchor > 0;
}

bool LibraryView::handleDrag(QAbstractItemView* view, QEvent* e)
{
    // Among a folder's thousands of books there is no order to arrange: they can only be dragged onto a collection.
    if (shownModel() == m_rows && e->type() != QEvent::DragLeave) {
        auto* d = static_cast<QDropEvent*>(e);
        if (d->mimeData()->hasFormat(QString::fromLatin1(kBookMime))) {
            d->ignore();
            return true;
        }
    }
    auto stop = [this] {
        m_dropLine->hide();
        m_dragScroll->stop();
        m_dragView = nullptr;
    };
    if (e->type() == QEvent::DragLeave) {
        stop();
        endOrderPreview(false);   // left without a drop: the books as they were (the outline back where the book was)
        if (!m_dragging && !m_slides->dragged.isEmpty()) {   // not a drag begun here (tests): nothing more will come
            m_slides->dragged.clear();
            view->viewport()->update();
        }
        return true;
    }
    auto* d = static_cast<QDropEvent*>(e);   // QDragEnterEvent and QDragMoveEvent are drop events too
    // Books dragged in this library (ids another library knows aren't here, so they move nothing).
    const bool books = d->mimeData()->hasFormat(QString::fromLatin1(kBookMime));
    if (!books) {
        stop();
        // Book files from another program: added to the library, as when dropped anywhere else on this page.
        if (!d->mimeData()->hasUrls()) d->ignore();
        else if (e->type() == QEvent::Drop) dropEvent(d);
        else d->acceptProposedAction();
        return true;
    }
    int anchor = 0;
    bool after = false;
    QRect line;
    const bool found = dropPlace(view, d->position().toPoint(), &anchor, &after, &line);
    QList<int> ids;
    for (const QByteArray& b : d->mimeData()->data(QString::fromLatin1(kBookMime)).split(','))
        if (b.toInt()) ids << b.toInt();
    if (e->type() == QEvent::Drop) {
        stop();
        if (!found) {
            endOrderPreview(false);
            d->ignore();
            return true;
        }
        d->setDropAction(Qt::MoveAction);
        d->accept();
        // Once the drag has ended (the view that started it is still inside it): the place under the pointer, then
        // the order shown is kept.
        const QPoint letGoAt = d->position().toPoint();
        QPointer<QAbstractItemView> where(view);
        QTimer::singleShot(0, this, [this, ids, anchor, after, letGoAt, where] {
            if (m_previewing) {
                previewMove(ids, anchor, after);
                endOrderPreview(true);
            } else {
                moveBooks(ids, anchor, after);
            }
            // The outline is the book again, which slides into it from under the pointer.
            m_slides->dragged.clear();
            if (where) m_slides->land(where, ids, letGoAt);
        });
        return true;
    }
    // Entering or moving: the books move to where they would go, the others sliding aside (no line to show the place:
    // the dragged book's outline is in it).
    m_dragView = view;
    m_dragAt = d->position().toPoint();
    m_dropLine->hide();
    if (m_slides->dragged.isEmpty() && !ids.isEmpty()) {
        m_slides->dragged = QSet<int>(ids.begin(), ids.end());
        view->viewport()->update();
    }
    if (found) previewMove(ids, anchor, after);
    d->setDropAction(Qt::MoveAction);
    d->accept();
    const int edge = 48;
    if (m_dragAt.y() < edge || m_dragAt.y() > view->viewport()->height() - edge) {
        if (!m_dragScroll->isActive()) m_dragScroll->start();
    } else {
        m_dragScroll->stop();
    }
    return true;
}

void LibraryView::scrollWhileDragging()
{
    if (!m_dragView) {
        m_dragScroll->stop();
        return;
    }
    const int edge = 48, h = m_dragView->viewport()->height();
    const int dir = m_dragAt.y() < edge ? -1 : m_dragAt.y() > h - edge ? 1 : 0;
    QScrollBar* bar = m_dragView->verticalScrollBar();
    if (!dir || (dir < 0 && bar->value() == bar->minimum()) || (dir > 0 && bar->value() == bar->maximum())) {
        m_dragScroll->stop();
        return;
    }
    bar->setValue(bar->value() + dir * qMax(1, m_dragView == m_list ? 1 : bar->singleStep()));
    int anchor = 0;
    bool after = false;
    QRect line;
    if (dropPlace(m_dragView, m_dragAt, &anchor, &after, &line)) m_dropLine->setGeometry(line);
}

bool LibraryView::eventFilter(QObject* watched, QEvent* e)
{
    // Books dragged over the covers or the list: to another place among them (the Custom sort).
    if ((watched == m_grid->viewport() || watched == m_list->viewport()) &&
        (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::DragLeave || e->type() == QEvent::Drop))
        return handleDrag(watched == m_grid->viewport() ? static_cast<QAbstractItemView*>(m_grid) : m_list, e);
    // The hand over a cover, the arrow elsewhere.
    if (watched == m_grid->viewport() && (e->type() == QEvent::MouseMove || e->type() == QEvent::Enter || e->type() == QEvent::HoverMove)) {
        // Where the event says the mouse is (not the system's pointer, which a hover event can lag behind).
        const QPoint at = e->type() == QEvent::MouseMove ? static_cast<QMouseEvent*>(e)->position().toPoint()
                          : e->type() == QEvent::Enter   ? static_cast<QEnterEvent*>(e)->position().toPoint()
                                                         : static_cast<QHoverEvent*>(e)->position().toPoint();
        const bool onBook = m_grid->indexAt(at).isValid() && m_grid->visualRect(m_grid->indexAt(at)).contains(at);
        const Qt::CursorShape want = onBook ? Qt::PointingHandCursor : Qt::ArrowCursor;
        if (m_grid->viewport()->cursor().shape() != want) m_grid->viewport()->setCursor(want);
        placeDetailsButton(onBook && !(QApplication::mouseButtons() & Qt::LeftButton) ? m_grid->indexAt(at) : QModelIndex());
    }
    if (watched == m_grid->viewport() && (e->type() == QEvent::Leave || e->type() == QEvent::Resize)) m_details->hide();
    // Ctrl+wheel over the covers: bigger or smaller covers (10 % a step).
    if (watched == m_grid->viewport() && e->type() == QEvent::Wheel) {
        auto* w = static_cast<QWheelEvent*>(e);
        if (w->modifiers() & Qt::ControlModifier) {
            m_zoomWheel += w->angleDelta().y() ? w->angleDelta().y() : w->angleDelta().x();
            while (qAbs(m_zoomWheel) >= 120) {
                const int step = m_zoomWheel > 0 ? 1 : -1;
                m_zoomWheel -= step * 120;
                zoomTo(m_settings.libraryZoomPct + step * 10);
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, e);
}

// ---------------------------------------------------------------- Folders kept on this computer only, and audiobooks

QAbstractItemModel* LibraryView::shownModel() const { return m_grid->model(); }

bool LibraryView::showsFolders() const
{
    if (!m_catalog || m_folders->list.isEmpty()) return false;
    if (m_filter.startsWith(QLatin1String("audio:")) || m_filter.startsWith(QLatin1String("folder:"))) return true;
    if (shownCollection()) return m_folders->inCollections.value(shownCollection()) > 0;
    if (m_proxy->show == QLatin1String("synced") || m_folders->books == 0) return false;
    // Those being read and those finished are books of the library.
    return m_filter == QLatin1String("all") || m_filter == QLatin1String("notstarted") || m_filter.startsWith(QLatin1String("lang:"));
}

void LibraryView::setCatalog(std::function<core::LocalCatalog*()> open)
{
    m_openCatalog = std::move(open);
    if (m_library && !m_library->localFolders().isEmpty()) takeCatalog(m_openCatalog ? m_openCatalog() : nullptr);
    refresh();
}

void LibraryView::takeCatalog(core::LocalCatalog* catalog)
{
    if (!catalog || catalog == m_catalog) return;
    m_catalog = catalog;
    m_rows->setCatalog(catalog);
    // The library says which folders stay here (a book of theirs is never synced); the catalog can be made again from them.
    if (m_library) {
        QSet<QString> known;
        for (const core::CatalogFolder& f : catalog->folders()) known.insert(f.path);
        for (const QString& f : m_library->localFolders())
            if (!known.contains(core::Library::canonicalPath(f))) catalog->addFolder(f);
    }
    m_scanTimer = new QTimer(this);
    m_scanTimer->setInterval(3000);
    connect(m_scanTimer, &QTimer::timeout, this, &LibraryView::refresh);   // what a folder's first look has found so far
    connect(catalog, &core::LocalCatalog::progress, this, [this](qint64 folder, int found) {
        m_scanning[folder] = found;
        m_scanLine->setText(scanMessage());
        m_scanLine->setVisible(!m_scanLine->text().isEmpty());
        updateAdding();
        if (!m_scanTimer->isActive() && !m_scanLine->text().isEmpty()) m_scanTimer->start();
    });
    connect(catalog, &core::LocalCatalog::scanned, this, &LibraryView::onFolderScanned);
}

QString LibraryView::scanMessage() const
{
    // Only a folder's first look is said: the ones at each start are quiet.
    for (const core::CatalogFolder& f : std::as_const(m_folders->list))
        if (m_scanning.contains(f.id) && !f.scanned.isValid())
            return tr("Looking through %1… %2 found so far").arg(QDir::toNativeSeparators(f.path), QLocale().toString(m_scanning.value(f.id)));
    return {};
}

void LibraryView::onFolderScanned(qint64 folder, const core::CatalogScan& r)
{
    bool first = false;
    QString path;
    for (const core::CatalogFolder& f : std::as_const(m_folders->list))
        if (f.id == folder) {
            first = !f.scanned.isValid();
            path = QDir::toNativeSeparators(f.path);
        }
    m_scanning.remove(folder);
    if (m_scanning.isEmpty()) m_scanTimer->stop();
    // Added while a collection was showing: its books into that collection.
    int into = 0;
    if (const int c = m_folderInto.take(folder); c && r.outcome == core::CatalogScan::Done)
        if (const QString mark = collectionMark(c); !mark.isNull()) into = m_catalog->addFolderToCollection(c, mark, folder);
    if (first || into || r.added + r.changed + r.removed > 0) refresh();
    m_scanLine->setText(scanMessage());
    m_scanLine->setVisible(!m_scanLine->text().isEmpty());
    updateAdding();
    if (r.outcome == core::CatalogScan::Failed) setMessage(tr("%1 couldn't be looked through: %2").arg(path, r.error));
    else if (first && r.outcome == core::CatalogScan::Missing) setMessage(tr("%1 can't be read now. It is looked for again at the next start.").arg(path));
    else if (first && r.outcome == core::CatalogScan::Done) {
        for (const core::CatalogFolder& f : std::as_const(m_folders->list)) {
            if (f.id != folder) continue;
            QStringList what;
            if (f.books || !f.audiobooks) what << count(f.books, tr("%1 book"), tr("%1 books"));
            if (f.audiobooks) what << count(f.audiobooks, tr("%1 audiobook"), tr("%1 audiobooks"));
            setMessage(tr("%1: %2, on this computer only.").arg(path, what.join(QStringLiteral(" · "))));
        }
    }
    emit localFoldersChanged();
}

void LibraryView::readFolders()
{
    Folders f;
    if (m_catalog) f.list = m_catalog->folders();
    m_proxy->inFolder.clear();
    if (!f.list.isEmpty()) {
        // The library's own row stands for a folder's book once it has been opened.
        QStringList paths;
        for (const core::LibraryBook& b : std::as_const(m_books)) paths << b.path;
        const QList<qint64> items = m_catalog->idsOf(paths);
        for (qsizetype k = 0; k < items.size(); ++k)
            if (items.at(k)) {
                f.opened.insert(items.at(k));
                f.rowOf.insert(items.at(k), m_books.at(k).id);
            }
        // Which collections their books are in: the library keeps that for its own rows, the list for the others.
        QHash<int, QString> made;
        for (const core::Collection& c : m_library ? m_library->collections() : QList<core::Collection>()) made.insert(c.id, c.made);
        m_catalog->keepCollections(made);
        QHash<int, QList<int>> moved;
        for (const auto& [collection, item] : m_catalog->takeFromCollections(QList<qint64>(f.opened.cbegin(), f.opened.cend())))
            moved[collection] << f.rowOf.value(item);
        for (auto it = moved.cbegin(); it != moved.cend(); ++it) {
            m_library->addToCollection(it.key(), it.value());
            for (int id : it.value()) m_members[it.key()].insert(id);
        }
        f.inCollections = m_catalog->collectionCounts();
        for (const core::CatalogFolder& c : std::as_const(f.list)) {
            f.books += c.books;
            f.audiobooks += c.audiobooks;
            const QString root = c.path + QLatin1Char('/');
            for (const core::LibraryBook& b : std::as_const(m_books))
                if (b.path.startsWith(root, Qt::CaseInsensitive)) m_proxy->inFolder[c.id].insert(b.id);
        }
        f.books -= int(f.opened.size());
        for (const auto& l : m_catalog->languages(core::CatalogItem::Book)) f.languages[l.first] = l.second;
        for (const core::CatalogItem& i : m_catalog->items(QList<qint64>(f.opened.cbegin(), f.opened.cend())))
            if (--f.languages[i.language] <= 0) f.languages.remove(i.language);
        // Where each audiobook was left, the last heard first.
        if (m_library && f.audiobooks > 0) {
            const QList<core::AudioPlace> heard = m_library->audioPlaces(100000);
            paths.clear();
            for (const core::AudioPlace& a : heard) paths << a.path;
            const QList<qint64> ids = m_catalog->idsOf(paths);
            for (qsizetype k = 0; k < heard.size(); ++k) {
                if (!ids.value(k)) continue;
                const core::AudioPlace& a = heard.at(k);
                f.heard.insert(ids.at(k), {a.progress, a.finished, QLocale().toString(a.heard.toLocalTime().date(), QLocale::ShortFormat)});
                (a.finished ? f.finishedAudio : f.listening) << ids.at(k);
                f.lastHeard << ids.at(k);
            }
        }
    }
    *m_folders = std::move(f);
}

void LibraryView::updateRows()
{
    using Query = core::CatalogQuery;
    const bool folders = showsFolders();
    if (folders) {
        LibraryRows::Shown s;
        const QString sort = m_proxy->sortKey;
        const bool audio = m_filter.startsWith(QLatin1String("audio:")), reversed = m_proxy->reversed;
        s.query.text = m_search->text();
        s.query.kind = audio ? core::CatalogItem::Audiobook : core::CatalogItem::Book;
        s.query.sort = sort == QLatin1String("author") ? Query::Author : sort == QLatin1String("language") ? Query::Language : sort == QLatin1String("added") ? Query::Newest : Query::Title;
        s.merged = sort == QLatin1String("title") || sort == QLatin1String("author") || sort == QLatin1String("language");
        // Recently read, progress, a custom order: about the library's own books. The others follow them from A to Z.
        s.query.reversed = reversed && (s.merged || s.query.sort == Query::Newest);
        s.behind = reversed && !s.merged && sort != QLatin1String("custom");
        s.query.collection = shownCollection();
        if (m_filter.startsWith(QLatin1String("lang:"))) s.query.language = m_filter.mid(5);
        if (m_filter.startsWith(QLatin1String("folder:"))) {
            s.query.folder = m_filter.mid(7).toLongLong();
            s.query.language = m_folderLanguage;
        }
        if (!audio) {
            s.without = m_folders->opened;
            for (int r = 0; r < m_proxy->rowCount(); ++r) s.books << m_proxy->mapToSource(m_proxy->index(r, 0));
        } else {
            s.audio = true;
            s.heard = m_folders->heard;
            const bool listening = m_filter == QLatin1String("audio:listening"), finished = m_filter == QLatin1String("audio:finished");
            s.only = listening || finished;
            QList<qint64> own = listening ? m_folders->listening : finished ? m_folders->finishedAudio : m_folders->lastHeard;
            if (sort == QLatin1String("progress")) {
                const auto& heard = m_folders->heard;
                auto far = [&heard](qint64 id) { return heard.value(id).finished ? 2.0 : heard.value(id).progress; };
                std::stable_sort(own.begin(), own.end(), [&far](qint64 a, qint64 b) { return far(a) > far(b); });
            }
            // Those that match what is typed, and in the catalog's order when that is the one chosen.
            const bool byList = s.merged || sort == QLatin1String("added");
            if (byList ? s.only : !s.query.text.trimmed().isEmpty()) {
                const QList<qint64> match = m_catalog->find(s.query);
                const QSet<qint64> which = byList ? QSet<qint64>(own.cbegin(), own.cend()) : QSet<qint64>(match.cbegin(), match.cend());
                const QList<qint64> from = byList ? match : own;
                own.clear();
                for (const qint64 id : from)
                    if (which.contains(id)) own << id;
            } else if (reversed && !byList) {
                std::reverse(own.begin(), own.end());
            }
            if (!byList || s.only) s.first = own;
            s.merged = false;
        }
        m_rows->show(std::move(s));
    }
    QAbstractItemModel* want = folders ? static_cast<QAbstractItemModel*>(m_rows) : m_proxy;
    if (m_grid->model() != want) {
        for (QAbstractItemView* v : {static_cast<QAbstractItemView*>(m_grid), static_cast<QAbstractItemView*>(m_list)}) {
            QItemSelectionModel* old = v->selectionModel();
            v->setModel(want);
            delete old;
        }
        setUpColumns();
    }
    if (!folders) m_rows->clear();
    updateHeading();
}

void LibraryView::setUpColumns()
{
    // The title takes the room; the author a fixed share; language, progress and the dates as wide as they need,
    // so a small window still shows titles (before 2026-11-24 the fixed columns left a title "Una …" at 1024 px).
    QHeaderView* h = m_list->header();
    h->setResizeContentsPrecision(shownModel() == m_rows ? 0 : 1000);   // of thousands of rows only those on the screen are measured
    h->setSectionResizeMode(0, QHeaderView::Stretch);
    h->setSectionResizeMode(1, QHeaderView::Interactive);
    h->resizeSection(1, 170);
    for (int c = 2; c < 6; ++c) h->setSectionResizeMode(c, QHeaderView::ResizeToContents);
}

void LibraryView::updateShow()
{
    bool any = false;   // folders with books in them
    for (const core::CatalogFolder& f : std::as_const(m_folders->list)) any = any || (f.only != core::CatalogItem::Audiobook && (f.books > 0 || f.audiobooks == 0));
    const bool own = any && m_settings.libraryOwnSection;
    m_proxy->show = !any ? QStringLiteral("all") : own ? QStringLiteral("synced") : m_settings.libraryShow;
    const bool folder = m_filter.startsWith(QLatin1String("folder:"));
    const bool here = any && !m_filter.startsWith(QLatin1String("audio:")) && !m_filter.startsWith(QLatin1String("collection:"));
    m_show->setVisible(here);
    m_sortLabel->setVisible(!here);
    if (!here) return;
    m_showMenu->clear();
    const bool narrow = width() < 1060;
    if (folder) {
        // Inside its own section: the folder's languages.
        auto pick = [this](const QString& code) {
            QTimer::singleShot(0, this, [this, code] {
                m_folderLanguage = code;
                m_proxy->folderLanguage = code;
                updateShow();
                m_proxy->refilter();
                updateRows();
            });
        };
        QAction* all = m_showMenu->addAction(tr("All Languages"), this, [pick] { pick({}); });
        all->setCheckable(true);
        all->setChecked(m_folderLanguage.isEmpty());
        QList<QPair<QString, QString>> sorted;
        for (const auto& l : m_catalog->languages(core::CatalogItem::Book, m_filter.mid(7).toLongLong())) sorted << qMakePair(languageName(l.first), l.first);
        std::sort(sorted.begin(), sorted.end());
        for (const auto& l : std::as_const(sorted)) {
            if (l.second.isEmpty()) continue;
            QAction* a = m_showMenu->addAction(l.first, this, [pick, code = l.second] { pick(code); });
            a->setCheckable(true);
            a->setChecked(m_folderLanguage == l.second);
        }
        m_show->setText(m_folderLanguage.isEmpty() ? tr("All Languages") : languageName(m_folderLanguage));
        m_show->setToolTip(tr("Which language's books are shown"));
        return;
    }
    const struct { const char* key; QString text; } choices[] = {{"all", tr("All Books")}, {"local", tr("Only on This Computer")}, {"synced", tr("Synced With Other Devices")}};
    QString shown;
    for (const auto& c : choices) {
        QAction* a = m_showMenu->addAction(c.text, this, [this, key = QString::fromLatin1(c.key)] { QTimer::singleShot(0, this, [this, key] { setShow(key); }); });
        a->setCheckable(true);
        a->setChecked(!own && m_settings.libraryShow == QLatin1String(c.key));
        a->setEnabled(!own);
        if (m_proxy->show == QLatin1String(c.key)) shown = c.text;
    }
    m_showMenu->addSeparator();
    QAction* section = m_showMenu->addAction(tr("Own Section for Local Folders"), this, [this](bool on) { QTimer::singleShot(0, this, [this, on] { setOwnSection(on); }); });
    section->setCheckable(true);
    section->setChecked(own);
    m_show->setText(narrow ? shown : tr("Show: %1").arg(shown));
    m_show->setToolTip(tr("Which books are shown: all, those on this computer only, or those synced"));
}

void LibraryView::setShow(const QString& which)
{
    if (which != QLatin1String("all") && which != QLatin1String("local") && which != QLatin1String("synced")) return;
    m_settings.libraryShow = which;
    emit settingsChanged();
    updateShow();
    m_proxy->refilter();
    updateRows();
}

void LibraryView::setOwnSection(bool on)
{
    m_settings.libraryOwnSection = on;
    emit settingsChanged();
    updateShow();
    m_proxy->refilter();
    rebuildFilters();   // a folder's own entry that is gone: back to All Books
    updateRows();
}

void LibraryView::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    if ((e->oldSize().width() < 1060) != (e->size().width() < 1060)) updateShow();
}

bool LibraryView::addLocalFolder(const QString& dir, int only, bool watched)
{
    if (!m_library) return false;
    if (!m_catalog && m_openCatalog) takeCatalog(m_openCatalog());
    const QString path = core::Library::canonicalPath(dir);
    if (!m_catalog || !m_library->addLocalFolder(path)) {
        setMessage(tr("%1 couldn't be added: the list of its books can't be kept.").arg(QDir::toNativeSeparators(dir)));
        return false;
    }
    // One of the folders checked for books to sync until now: no longer.
    const auto inside = [&path](const QString& f) {
        const QString c = core::Library::canonicalPath(f);
        return c.compare(path, Qt::CaseInsensitive) == 0 || c.startsWith(path + QLatin1Char('/'), Qt::CaseInsensitive);
    };
    if (m_settings.libraryFolders.removeIf(inside) > 0) emit settingsChanged();
    const qint64 id = m_catalog->addFolder(path, only, watched);
    if (!id) return false;
    m_scanning.insert(id, 0);
    if (shownCollection() && only != core::CatalogItem::Audiobook) m_folderInto.insert(id, shownCollection());
    refresh();
    m_scanLine->setText(scanMessage());
    m_scanLine->setVisible(!m_scanLine->text().isEmpty());
    updateAdding();
    m_scanTimer->start();
    m_catalog->scan(id);
    emit localFoldersChanged();
    return true;
}

core::BookMetadata LibraryView::asListed(const QString& path, core::BookMetadata meta) const
{
    const qint64 id = m_catalog ? m_catalog->idsOf({core::Library::canonicalPath(path)}).value(0) : 0;
    if (!id) return meta;
    const core::CatalogItem item = m_catalog->item(id);
    if (!item.title.isEmpty() && (item.number > 0 || meta.title.isEmpty())) {
        meta.title = item.title;
        if (!item.author.isEmpty()) meta.authors = {item.author};
    }
    if (meta.language.isEmpty()) meta.language = item.language;
    return meta;
}

void LibraryView::removeLocalFolder(const QString& dir)
{
    if (!m_library) return;
    const QString path = core::Library::canonicalPath(dir);
    m_library->removeLocalFolder(path);
    if (m_catalog)
        for (const core::CatalogFolder& f : m_catalog->folders())
            if (f.path.compare(path, Qt::CaseInsensitive) == 0) {
                m_scanning.remove(f.id);
                m_catalog->removeFolder(f.id);
            }
    if (m_catalog && m_catalog->folders().isEmpty()) m_catalog->gutenberg()->clear();   // what was known about their books
    refresh();
    emit localFoldersChanged();
}

QList<LibraryView::FolderRow> LibraryView::folderRows() const
{
    QList<FolderRow> out;
    for (const core::CatalogFolder& f : m_catalog ? m_catalog->folders() : QList<core::CatalogFolder>()) {
        QStringList what;
        if (f.books || !f.audiobooks) what << count(f.books, tr("%1 book"), tr("%1 books"));
        if (f.audiobooks) what << count(f.audiobooks, tr("%1 audiobook"), tr("%1 audiobooks"));
        what << (!QFileInfo(f.path).isDir() ? tr("not found now") : !f.scanned.isValid() ? tr("still being looked through") : tr("never uploaded"));
        out << FolderRow{f.path, true, what.join(QStringLiteral(" · ")), f.only == core::CatalogItem::Audiobook || (f.books == 0 && f.audiobooks > 0)};
    }
    const bool signedIn = m_files && m_driveAvailable && m_driveAvailable();
    for (const QString& f : std::as_const(m_settings.libraryFolders)) {
        const QString root = core::Library::canonicalPath(f) + QLatin1Char('/');
        const int n = int(std::count_if(m_books.cbegin(), m_books.cend(), [&](const core::LibraryBook& b) { return !b.localOnly && b.path.startsWith(root, Qt::CaseInsensitive); }));
        out << FolderRow{f, false,
                         count(n, tr("%1 book"), tr("%1 books")) + QStringLiteral(" · ") +
                             (!QFileInfo(f).isDir() ? tr("not found now") : signedIn ? tr("uploaded to Google Drive") : tr("synced once Sync is on")),
                         false};
    }
    return out;
}

bool LibraryView::setFolderStays(const QString& dir, bool onThisComputer)
{
    const QString shown = QDir::toNativeSeparators(dir);
    if (onThisComputer) {
        if (m_confirm && !m_confirm(tr("This Computer Only"), tr("Keep the books in %1 on this computer only from now on? Those already on Google Drive stay there, and on the "
                                                                "other devices.").arg(shown)))
            return false;
        return addLocalFolder(dir);
    }
    QString what = shown;
    for (const core::CatalogFolder& f : std::as_const(m_folders->list))
        if (f.path.compare(core::Library::canonicalPath(dir), Qt::CaseInsensitive) == 0) {
            qint64 bytes = 0;
            core::CatalogQuery q;
            q.folder = f.id;
            q.kind = core::CatalogItem::Book;
            for (const core::CatalogItem& i : m_catalog->items(m_catalog->find(q))) bytes += i.size;
            what = tr("%1 (%2) in %3").arg(count(f.books, tr("%1 book"), tr("%1 books")), QLocale().formattedDataSize(bytes, bytes < 10000000 ? 1 : 0, QLocale::DataSizeSIFormat), shown);
        }
    if (m_confirm && !m_confirm(tr("Sync With Other Devices"), tr("Sync %1? They are read one by one, uploaded to Google Drive and listed on the other devices.").arg(what))) return false;
    // The books opened from it until now are synced too.
    const QString root = core::Library::canonicalPath(dir) + QLatin1Char('/');
    QList<int> opened;
    for (const core::LibraryBook& b : std::as_const(m_books))
        if (b.localOnly && b.path.startsWith(root, Qt::CaseInsensitive)) opened << b.id;
    removeLocalFolder(dir);
    for (int id : std::as_const(opened)) m_library->setLocalOnly(id, false);
    addFolder(dir);
    return true;
}

void LibraryView::openFolderItem(int id)
{
    const core::CatalogItem i = m_rows->item(id);
    if (!i.id) return;
    if (!QFileInfo::exists(i.path)) {
        setMessage(tr("\"%1\" isn't at %2 now. If that is on another drive, connect it and try again.").arg(i.title, QDir::toNativeSeparators(i.path)));
        return;
    }
    if (i.kind == core::CatalogItem::Audiobook) emit audiobookRequested(i.path, i.title, i.author);
    else emit openRequested(i.path);
}

void LibraryView::showFolderItemMenu(const QPoint& globalPos, const QList<int>& ids, int id)
{
    const core::CatalogItem i = m_rows->item(id);
    const bool audio = m_rows->isAudio();
    QMenu menu(this);
    menu.setProperty("testId", "folderBookMenu");
    menu.addAction(tr("Open"), this, [this, id] { openBookById(id); });
    if (i.id && !audio && ids.size() == 1) menu.addAction(tr("Details"), this, [this, id] { showDetails(id); });
    if (i.id)
        menu.addAction(audio ? tr("Show Files in Folder") : tr("Show File in Folder"), this, [i] {
            const QFileInfo fi(i.path);
            QDesktopServices::openUrl(QUrl::fromLocalFile(fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath()));
        });
    if (audio) {
        const core::AudioPlace a = m_library ? m_library->audioPlace(i.path) : core::AudioPlace();
        menu.addSeparator();
        if (!a.finished && ids.size() == 1)
            menu.addAction(tr("Mark as Finished"), this, [this, a, i] {
                core::AudioPlace p = a;
                p.path = i.path;
                p.title = i.title;
                p.author = i.author;
                p.finished = true;
                m_library->saveAudioPlace(p);
                refresh();
            });
        if (!a.path.isEmpty() && ids.size() == 1)
            menu.addAction(tr("Mark as Not Started"), this, [this, i] {
                if (m_confirm && !m_confirm(tr("Mark as Not Started"), tr("Forget the place reached in \"%1\"?").arg(i.title))) return;
                m_library->removeAudioPlace(i.path);
                refresh();
            });
    } else {
        fillCollections(menu.addMenu(tr("Add to Collection")), ids);
        if (const int c = shownCollection()) menu.addAction(tr("Remove from This Collection"), this, [this, c, ids] { removeFromCollection(c, ids); });
        menu.addSeparator();
        menu.addAction(ids.size() == 1 ? tr("Sync This Book") : tr("Sync These Books"), this, [this, ids] { syncBooks(ids); });
    }
    menu.exec(globalPos);
}

void LibraryView::syncBooks(const QList<int>& ids)
{
    if (!m_library || ids.isEmpty()) return;
    const core::LibraryBook* b = ids.size() == 1 ? bookById(ids.first()) : nullptr;
    const QString what = ids.size() > 1 ? count(int(ids.size()), tr("%1 book"), tr("%1 books"))
                                        : tr("\"%1\"").arg(b ? b->title : m_rows->item(ids.first()).title);
    if (m_confirm && !m_confirm(tr("Sync With Other Devices"),
                                tr("Sync %1? It is uploaded to Google Drive and listed on the other devices, with its place and highlights. The other "
                                   "books of its folder stay on this computer only.").arg(what)))
        return;
    QList<int> fromFolders;
    bool any = false;
    for (int id : ids) {
        if (id < 0) fromFolders << id;
        else any = m_library->setLocalOnly(id, false) || any;
    }
    if (any) {
        refresh();
        emit bookSynced();
    }
    if (!fromFolders.isEmpty()) importFolderItems(fromFolders);
}

void LibraryView::importFolderItems(const QList<int>& ids)
{
    if (!m_catalog || ids.isEmpty()) return;
    if (isImporting()) {
        setMessage(tr("Other books are being added now. Try again when that is done."));
        return;
    }
    if (ids.size() > kAskAbove && m_confirm &&
        !m_confirm(tr("Add to the Library"), tr("%1 are read one by one to add them. That can take long. Go on?").arg(count(int(ids.size()), tr("%1 book"), tr("%1 books")))))
        return;
    QList<qint64> items;
    for (int id : ids) items << -qint64(id);
    QStringList paths;
    for (const core::CatalogItem& i : m_catalog->items(items))
        if (i.kind == core::CatalogItem::Book) paths << i.path;
    if (paths.isEmpty()) return;
    m_importSync = true;
    addBooks(paths);
    m_importInto = 0;   // the collections they are in come with them (readFolders)
}

void LibraryView::setAudiobookPage(QWidget* page)
{
    if (m_audioPage || !page) return;
    m_audioPage = page;
    m_pages->addWidget(page);
}

bool LibraryView::showsAudiobook() const { return m_audioPage && m_pages->currentWidget() == m_audioPage; }

void LibraryView::showAudiobook(bool on)
{
    if (!m_audioPage || on == showsAudiobook()) return;
    m_pages->setCurrentIndex(on ? m_pages->indexOf(m_audioPage) : 0);
    if (!on) {
        refreshSoon();   // the place reached
        emit audiobookLeft();
    }
}

void LibraryView::audiobookHeard(bool changedList)
{
    if (changedList || (!showsAudiobook() && m_filter.startsWith(QLatin1String("audio:")))) refreshSoon();
}
