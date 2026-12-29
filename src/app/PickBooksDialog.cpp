#include "PickBooksDialog.h"

#include "BookInfoDialog.h"
#include "CoverFeed.h"
#include "FilterPanel.h"
#include "Icons.h"
#include "LibraryRows.h"
#include "ListFetchRow.h"

#include "core/services/GutenbergFacts.h"

#include <QCache>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

using librarytext::folded;

namespace {

using core::BookFacets;

constexpr int kRowHeight = 58;
constexpr int kDownloads[] = {10000, 3000, 1000};   // Popularity: so many or more in 30 days
enum FilterGroup { FromGroup, LanguageGroup, TopicGroup, PeriodGroup, LevelGroup, PopularityGroup, StatusGroup };

QString number(int n) { return QLocale().toString(n); }

// The list: a click anywhere on a row ticks it, with Shift every row from the last one; Space, Shift+Up and Shift+Down too.
class PickList : public QListView {
public:
    std::function<void(int row, bool range)> toggled;
    std::function<void()> all;

protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        const QModelIndex i = indexAt(e->position().toPoint());
        if (e->button() == Qt::LeftButton && i.isValid()) {
            setCurrentIndex(i);
            toggled(i.row(), e->modifiers() & Qt::ShiftModifier);
        }
        e->accept();
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override { mousePressEvent(e); }   // two quick clicks: ticked and unticked again
    void mouseReleaseEvent(QMouseEvent* e) override { e->accept(); }
    void keyPressEvent(QKeyEvent* e) override
    {
        if (e->key() == Qt::Key_Space && currentIndex().isValid()) {
            toggled(currentIndex().row(), e->modifiers() & Qt::ShiftModifier);
        } else if (e->matches(QKeySequence::SelectAll)) {
            all();
        } else {
            QListView::keyPressEvent(e);
        }
    }
};

}  // namespace

// A row: the tick, a small cover, the title over the author, and the mark of a book kept on this computer only.
class PickDelegate : public QStyledItemDelegate {
public:
    const Theme* theme;
    const QSet<int>* picked;
    std::function<QByteArray(int)> cover;
    CoverFeed* feed = nullptr;   // covers out of the folders' files
    mutable QCache<int, QPixmap> covers{400};

    PickDelegate(const Theme* t, const QSet<int>* p, QObject* parent) : QStyledItemDelegate(parent), theme(t), picked(p) {}
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {200, kRowHeight}; }

    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i) const override
    {
        const int id = i.data(RoleId).toInt();
        const bool on = picked->contains(id);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setRenderHint(QPainter::SmoothPixmapTransform);
        const QRectF r = QRectF(opt.rect).adjusted(2, 1, -2, -1);
        if (on || (opt.state & QStyle::State_MouseOver) || ((opt.state & QStyle::State_HasFocus) && opt.widget && opt.widget->hasFocus())) {
            QColor bg = on ? theme->hl : theme->fg;
            if (!on) bg.setAlphaF(0.06f);
            QPainterPath path;
            path.addRoundedRect(r, 8, 8);
            p->fillPath(path, bg);
        }
        // The tick
        const QRectF box(r.left() + 12, r.center().y() - 9, 18, 18);
        p->setPen(QPen(on ? theme->accent : theme->muted, 1.5));
        p->setBrush(on ? QBrush(theme->accent) : QBrush(theme->input));
        p->drawRoundedRect(box, 5, 5);
        if (on) {
            p->setPen(QPen(theme->accentFg, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPolyline(QPolygonF{QPointF(box.left() + 4.4, box.top() + 9.4), QPointF(box.left() + 7.8, box.top() + 12.8), QPointF(box.left() + 13.8, box.top() + 5.6)});
        }
        // The cover, or one in the book's own color
        const QString title = i.data(Qt::DisplayRole).toString(), author = i.data(RoleAuthor).toString();
        const QRectF at(box.right() + 14, r.center().y() - 22, 30, 44);
        const QPixmap* pm = nullptr;
        QPixmap fromFile;
        if (!i.data(RoleHasCover).toBool() && feed && !i.data(RoleMissing).toBool()) {
            const qreal dpr = p->device()->devicePixelRatioF();
            const QImage img = feed->cover(i, qRound(at.height() * dpr));
            if (!img.isNull()) {
                fromFile = QPixmap::fromImage(img.scaled((at.size() * dpr).toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
                fromFile.setDevicePixelRatio(dpr);
                pm = &fromFile;
            }
        } else if (i.data(RoleHasCover).toBool() && cover) {
            pm = covers.object(id);
            if (!pm) {
                QImage img;
                img.loadFromData(cover(id));
                const qreal dpr = p->device()->devicePixelRatioF();
                auto* made = new QPixmap(img.isNull() ? QPixmap() : QPixmap::fromImage(img.scaled((at.size() * dpr).toSize(), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                made->setDevicePixelRatio(dpr);
                covers.insert(id, made);
                pm = covers.object(id);
            }
        }
        if (pm && !pm->isNull()) {
            const QSizeF s = pm->deviceIndependentSize();
            p->drawPixmap(QPointF(at.center().x() - s.width() / 2, at.center().y() - s.height() / 2), *pm);
        } else {
            QPainterPath path;
            path.addRoundedRect(at, 3, 3);
            const QColor c = QColor::fromHsl(int(qHash(title) % 360), 70, theme->dark ? 70 : 170);
            p->fillPath(path, c);
            p->fillRect(QRectF(at.left() + 4, at.top(), 1.5, at.height()), c.lighter(130));
        }
        // Title and author
        QFont tf = opt.font;
        tf.setWeight(QFont::DemiBold);
        const QFontMetricsF tm(tf);
        QFont af = opt.font;
        af.setPixelSize(12);
        const QFontMetricsF am(af);
        const double left = at.right() + 12, width = r.right() - 14 - left;
        const double top = r.center().y() - (tm.height() + (author.isEmpty() ? 0 : am.height() + 1)) / 2;
        p->setPen(theme->fg);
        p->setFont(tf);
        p->drawText(QRectF(left, top, width, tm.height()), Qt::AlignLeft | Qt::AlignVCenter, tm.elidedText(title, Qt::ElideRight, width));
        double x = left;
        const double y = top + tm.height() + 1;
        if (i.data(RoleLocal).toBool()) {
            icons::icon("computer", theme->muted, 14).paint(p, QRect(qRound(x), qRound(y + am.height() / 2 - 7), 14, 14));
            x += 19;
        }
        p->setPen(theme->muted);
        p->setFont(af);
        p->drawText(QRectF(x, y, r.right() - 14 - x, am.height()), Qt::AlignLeft | Qt::AlignVCenter, am.elidedText(author, Qt::ElideRight, r.right() - 14 - x));
        p->restore();
    }
};

PickBooksDialog::PickBooksDialog(const QString& collection, QAbstractItemModel* books, core::LocalCatalog* catalog, const Theme& theme, QWidget* parent)
    : QDialog(parent), m_books(books), m_rows(new LibraryRows(books, this)), m_theme(theme), m_catalog(catalog)
{
    setWindowTitle(tr("Add Books From Library"));
    setProperty("testId", "pickBooksDialog");
    if (catalog) m_rows->setCatalog(catalog);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(22, 18, 22, 18);
    lay->setSpacing(10);

    auto* heading = new QLabel;
    heading->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
    heading->setTextFormat(Qt::PlainText);
    heading->setProperty("testId", "pickBooksHeading");
    // A long name is cut, never the window made wider.
    heading->setText(tr("Add Books to \"%1\"").arg(collection.size() > 44 ? collection.left(42).trimmed() + QChar(0x2026) : collection));
    heading->setToolTip(collection);
    lay->addWidget(heading);

    m_search = new QLineEdit;
    m_search->setPlaceholderText(tr("Search Title or Author"));
    m_search->setClearButtonEnabled(true);
    m_search->setProperty("testId", "pickBooksSearch");
    lay->addWidget(m_search);
    m_all = new QCheckBox;
    m_all->setTristate(true);
    m_all->setCursor(Qt::PointingHandCursor);
    m_all->setProperty("testId", "pickBooksAll");
    auto* middle = new QHBoxLayout;
    middle->setSpacing(16);
    m_panel = new FilterPanel(&m_facets, m_theme);
    middle->addWidget(m_panel);
    auto* right = new QVBoxLayout;
    right->setSpacing(10);
    middle->addLayout(right, 1);
    lay->addLayout(middle, 1);
    auto* allRow = new QHBoxLayout;
    allRow->setContentsMargins(17, 2, 0, 0);   // over the rows' own ticks
    allRow->addWidget(m_all);
    allRow->addStretch(1);
    right->addLayout(allRow);

    auto* list = new PickList;
    m_list = list;
    m_list->setObjectName(QStringLiteral("FramedList"));
    m_list->setModel(m_rows);
    m_list->setUniformItemSizes(true);
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setMouseTracking(true);
    m_list->viewport()->setCursor(Qt::PointingHandCursor);
    m_list->setProperty("testId", "pickBooksList");
    m_delegate = new PickDelegate(&m_theme, &m_picked, m_list);
    m_list->setItemDelegate(m_delegate);
    list->toggled = [this](int row, bool range) { toggle(row, range); };
    list->all = [this] { pickAllShown(true); };
    m_feed = new CoverFeed(m_list);
    m_feed->covers()->setMemory(8);
    m_delegate->feed = m_feed;
    right->addWidget(m_list, 1);
    m_empty = new QLabel;
    m_empty->setObjectName(QStringLiteral("Muted"));
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    m_empty->setProperty("testId", "pickBooksEmpty");
    m_empty->hide();
    right->addWidget(m_empty, 1);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(10);
    m_count = new QLabel;
    m_count->setObjectName(QStringLiteral("Muted"));
    m_count->setProperty("testId", "pickBooksCount");
    buttons->addWidget(m_count, 1);
    m_clear = new QPushButton(tr("Clear Filters"));
    m_clear->setAutoDefault(false);
    m_clear->setProperty("testId", "pickBooksClear");
    buttons->addWidget(m_clear);
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setAutoDefault(false);
    cancel->setProperty("testId", "pickBooksCancel");
    m_add = new QPushButton;
    m_add->setObjectName(QStringLiteral("Primary"));
    m_add->setDefault(true);
    m_add->setProperty("testId", "pickBooksAdd");
    buttons->addWidget(cancel);
    buttons->addWidget(m_add);
    lay->addSpacing(4);
    lay->addLayout(buttons);

    connect(m_search, &QLineEdit::textChanged, this, &PickBooksDialog::reload);
    // A click on it ticks or unticks all: the half-way state only shows that some are.
    connect(m_all, &QCheckBox::clicked, this, [this] { pickAllShown(!(shown() > 0 && m_all->property("allOn").toBool())); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_add, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_panel, &FilterPanel::changed, this, &PickBooksDialog::filtersChanged);
    connect(m_clear, &QPushButton::clicked, this, [this] {
        m_facets.clearChoices();
        filtersChanged();
    });

    if (catalog && !catalog->folders().isEmpty()) {
        // The full list brings the reading level and the popularity: offered under the other filters, and shown as soon as
        // it has come.
        core::GutenbergFacts* facts = catalog->gutenberg();
        m_fetch = new ListFetchRow(facts, tr("Reading level and popularity come with Project Gutenberg's full list."));
        m_fetch->setProperty("wanted", ListFetchRow::wanted(facts));
        m_panel->setBelow(m_fetch);
        connect(facts, &core::GutenbergFacts::changed, this, [this, facts] {
            m_fetch->setProperty("wanted", ListFetchRow::wanted(facts));
            readFilters();
            reload();
        });
    }
    m_search->setFocus();
}

void PickBooksDialog::setFilter(const QString& key, core::BookFacets::Choice c)
{
    if (filterEntry(key) < 0) return;
    m_facets.choose(filterEntry(key), c);
    m_panel->build();
    filtersChanged();
}

void PickBooksDialog::filtersChanged()
{
    m_chosen.clear();
    for (auto it = m_entryOf.cbegin(); it != m_entryOf.cend(); ++it)
        if (m_facets.choice(*it) != BookFacets::Off) m_chosen.insert(it.key(), m_facets.choice(*it));
    reload();
}

void PickBooksDialog::readFilters()
{
    m_facets = {};
    m_entryOf.clear();
    QList<FilterPanel::Group> groups;
    struct Made {
        QString key, name;
        int total = 0;
        bool last = false, first = false;
    };
    QList<QList<int>> ofGroup(StatusGroup + 1);   // each group's entries
    QList<Made> made;
    auto entry = [&](int group, const QString& key, const QString& name, bool last = false) {
        const int e = m_facets.addEntry(group);
        made << Made{key, name, 0, last, false};
        ofGroup[group] << e;
        m_entryOf.insert(key, e);
        return e;
    };

    const QList<core::CatalogFolder> folders = m_catalog ? m_catalog->folders() : QList<core::CatalogFolder>();
    const auto facts = folders.isEmpty() ? nullptr : m_catalog->gutenberg()->facets();
    const bool gutenberg = facts && !facts->isEmpty();
    const bool full = gutenberg && m_catalog->gutenberg()->fullListDate().isValid();
    QHash<qint64, int> from;
    QHash<QString, int> languages;
    QHash<int, int> periods, levels;
    QList<int> topics, popularity;
    int library = -1, noTopic = -1, noPeriod = -1, noLevel = -1, few = -1;
    if (!folders.isEmpty()) {
        library = entry(FromGroup, QStringLiteral("from:0"), tr("Library"));
        for (const core::CatalogFolder& f : folders)
            if (f.books > 0) from.insert(f.id, entry(FromGroup, QStringLiteral("from:%1").arg(f.id), f.name()));
    }
    if (gutenberg) {
        const QStringList names = m_catalog->gutenberg()->topicNames();
        for (const QString& n : names) topics << entry(TopicGroup, QStringLiteral("topic:") + n, BookInfoDialog::topicTitle(n));
        noTopic = entry(TopicGroup, QStringLiteral("topic:"), tr("Not Known"), true);
        const struct { int period; QString name; } all[] = {
            {core::GutenbergFacet::Antiquity, tr("Antiquity")}, {core::GutenbergFacet::MiddleAges, tr("Middle Ages")}, {16, tr("16th Century")}, {17, tr("17th Century")},
            {18, tr("18th Century")}, {19, tr("19th Century")}, {20, tr("20th Century")}, {21, tr("21st Century")}};
        for (const auto& p : all) periods.insert(p.period, entry(PeriodGroup, QStringLiteral("period:%1").arg(p.period), p.name));
        noPeriod = entry(PeriodGroup, QStringLiteral("period:0"), tr("Not Known"), true);
    }
    if (full) {
        for (int l = 0; l < 7; ++l) levels.insert(l, entry(LevelGroup, QStringLiteral("level:%1").arg(l), BookInfoDialog::levelName(l)));
        noLevel = entry(LevelGroup, QStringLiteral("level:"), tr("Not Known"), true);
        for (const int n : kDownloads) popularity << entry(PopularityGroup, QStringLiteral("down:%1").arg(n), tr("%1 or More").arg(number(n)));
        few = entry(PopularityGroup, QStringLiteral("down:0"), tr("Under %1").arg(number(kDownloads[std::size(kDownloads) - 1])));
    }
    const QString statusNames[] = {tr("Not Started"), tr("Reading"), tr("Finished")};
    int status[3];
    for (int s = 0; s < 3; ++s) status[s] = entry(StatusGroup, QStringLiteral("read:%1").arg(s), statusNames[s]);

    auto language = [&](const QString& code) {
        const QString c = librarytext::primaryLanguage(code);
        const auto it = languages.constFind(c);
        return it != languages.constEnd() ? *it : *languages.insert(c, entry(LanguageGroup, QStringLiteral("lang:") + c, librarytext::languageName(c), c.isEmpty()));
    };
    auto add = [&](int id, QList<int> entries, int gutenbergNumber) {
        if (gutenberg) {
            const auto f = gutenbergNumber > 0 ? facts->constFind(gutenbergNumber) : facts->constEnd();
            const bool known = f != facts->constEnd();
            if (known)
                for (const quint8 t : f->topics) entries << topics.at(t);
            if (!known || f->topics.isEmpty()) entries << noTopic;
            entries << (known ? periods.value(f->period, noPeriod) : noPeriod);
            if (full) {
                entries << (known ? levels.value(core::GutenbergFacts::levelOf(f->ease), noLevel) : noLevel);
                if (known && f->downloads >= 0) {
                    for (std::size_t k = 0; k < std::size(kDownloads); ++k)
                        if (f->downloads >= kDownloads[k]) entries << popularity.at(qsizetype(k));
                    if (f->downloads < kDownloads[std::size(kDownloads) - 1]) entries << few;
                }
            }
        }
        for (const int e : std::as_const(entries)) ++made[e].total;
        m_facets.addBook(id, entries);
    };
    QHash<int, core::LocalCatalog::Brief> opened;   // the library's own books that are a folder's
    if (m_catalog && !from.isEmpty()) {
        QString code;
        int codeEntry = -1;
        for (const core::LocalCatalog::Brief& b : m_catalog->briefs(core::CatalogItem::Book)) {
            if (const auto row = m_opened.constFind(b.id); row != m_opened.constEnd()) {
                opened.insert(*row, b);
                continue;
            }
            if (codeEntry < 0 || b.language != code) {   // most have the one before's
                code = b.language;
                codeEntry = language(code);
            }
            add(-int(b.id), {from.value(b.folder, library), codeEntry, status[0]}, b.number);
        }
    }
    for (int r = 0; r < m_books->rowCount(); ++r) {
        const QModelIndex i = m_books->index(r, 0);
        const int id = i.data(RoleId).toInt();
        QList<int> entries{language(i.data(RoleLang).toString()), status[i.data(RoleFinished).toBool() ? 2 : i.data(RoleStarted).toBool() ? 1 : 0]};
        made[entries.first()].first = !made.at(entries.first()).last;   // a language the reader has books in already
        const core::LocalCatalog::Brief of = opened.value(id);
        if (library >= 0) entries << (of.id ? from.value(of.folder, library) : library);
        add(id, entries, of.number);
    }

    // The panel: a group only when there is something to choose between.
    auto group = [&](int g, const QString& title, const QString& more, int fewShown, bool ordered, const QString& hint = {}) {
        FilterPanel::Group out;
        out.title = title;
        out.hint = hint;
        out.more = more;
        out.few = fewShown;
        out.ordered = ordered;
        for (const int e : std::as_const(ofGroup[g]))
            if (made.at(e).total > 0) out.entries << FilterPanel::Entry{e, made.at(e).name, made.at(e).total, made.at(e).last, made.at(e).first};
        if (out.entries.size() < 2) {
            for (const FilterPanel::Entry& e : std::as_const(out.entries)) m_entryOf.remove(made.at(e.id).key);
            return;
        }
        groups << out;
    };
    group(FromGroup, tr("FROM"), {}, 0, true);
    group(LanguageGroup, tr("LANGUAGE"), tr("More Languages"), 4, false);
    group(TopicGroup, tr("TOPIC"), tr("More Topics"), 6, false);
    group(PeriodGroup, tr("PERIOD"), tr("More Periods"), 3, true, tr("The century its author was 30 years old in."));
    group(LevelGroup, tr("READING LEVEL"), tr("More Levels"), 4, true, tr("How easy the text is to read, by the length of its words and sentences."));
    group(PopularityGroup, tr("POPULARITY"), {}, 0, true, tr("Downloads from Project Gutenberg in 30 days."));
    group(StatusGroup, tr("STATUS"), {}, 0, true);
    for (auto it = m_chosen.cbegin(); it != m_chosen.cend(); ++it)
        if (const int e = filterEntry(it.key()); e >= 0) m_facets.choose(e, *it);
    m_panel->setGroups(groups);
    m_panel->setVisible(!groups.isEmpty());
    m_clear->setVisible(!groups.isEmpty());
}

void PickBooksDialog::setCovers(std::function<QByteArray(int)> cover) { m_delegate->cover = std::move(cover); }

void PickBooksDialog::leaveOut(const QSet<int>& books, int collection, const QHash<qint64, int>& opened)
{
    m_without = books;
    m_collection = collection;
    m_opened = opened;
    readFilters();
    if (!m_filled) {
        // Only one kind of anything: nothing to choose by, and the window is as small as it was without filters.
        const bool filters = m_panel->isVisibleTo(this);
        const QWidget* over = parentWidget();
        const int room = over ? over->height() - 60 : 640, wide = over ? over->width() - 80 : 1000;
        setMinimumSize(filters ? 660 : 420, 360);
        resize(filters ? qBound(700, wide, 1020) : 620, qBound(400, room, filters ? 760 : 680));
        m_filled = true;
    }
    reload();
}

void PickBooksDialog::reload()
{
    LibraryRows::Shown s;
    s.query.text = m_search->text();
    s.query.kind = core::CatalogItem::Book;
    s.query.sort = core::CatalogQuery::Title;
    s.query.notIn = m_collection;
    s.merged = true;
    s.without = QSet<qint64>(m_opened.keyBegin(), m_opened.keyEnd());
    s.accept = [this](int id) { return m_facets.take(id); };
    m_facets.begin();
    const QStringList words = folded(m_search->text()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (int r = 0; r < m_books->rowCount(); ++r) {
        const QModelIndex i = m_books->index(r, 0);
        if (m_without.contains(i.data(RoleId).toInt())) continue;
        const QString text = i.data(RoleSearch).toString();
        bool match = true;
        for (const QString& w : words) match = match && text.contains(w);
        if (match && m_facets.take(i.data(RoleId).toInt())) s.books << i;
    }
    m_rows->show(std::move(s));
    m_panel->refresh();
    m_lastRow = -1;
    m_list->scrollToTop();
    update();
}

int PickBooksDialog::shown() const { return m_rows->rowCount(); }

void PickBooksDialog::setSearch(const QString& text) { m_search->setText(text); }

void PickBooksDialog::setPicked(int row, bool on)
{
    const int id = m_rows->idAt(row);
    if (!id) return;
    if (on) m_picked.insert(id);
    else m_picked.remove(id);
    update();
}

void PickBooksDialog::pickAllShown(bool on)
{
    for (int r = 0; r < shown(); ++r) {
        if (on) m_picked.insert(m_rows->idAt(r));
        else m_picked.remove(m_rows->idAt(r));
    }
    m_lastRow = -1;
    update();
}

void PickBooksDialog::toggle(int row, bool range)
{
    if (range && m_lastRow >= 0) {
        // From the last one ticked or unticked, all as that one.
        for (int r = qMin(m_lastRow, row); r <= qMax(m_lastRow, row); ++r) {
            if (m_lastOn) m_picked.insert(m_rows->idAt(r));
            else m_picked.remove(m_rows->idAt(r));
        }
    } else {
        m_lastOn = !m_picked.contains(m_rows->idAt(row));
        if (m_lastOn) m_picked.insert(m_rows->idAt(row));
        else m_picked.remove(m_rows->idAt(row));
    }
    m_lastRow = row;
    update();
}

void PickBooksDialog::update()
{
    const int n = shown(), all = int(m_picked.size());
    int here = 0;
    if (all > 0)
        for (int r = 0; r < n; ++r) here += m_picked.contains(m_rows->idAt(r)) ? 1 : 0;
    const bool filtered = m_facets.anyChosen(), searching = filtered || !m_search->text().trimmed().isEmpty();
    m_clear->setEnabled(filtered);
    {
        const QSignalBlocker quiet(m_all);
        m_all->setCheckState(here == 0 ? Qt::Unchecked : here == n ? Qt::Checked : Qt::PartiallyChecked);
        m_all->setProperty("allOn", n > 0 && here == n);
        m_all->setText(searching ? (n == 1 ? tr("Select the 1 Match") : tr("Select All %1 Matches").arg(number(n)))
                                 : (n == 1 ? tr("Select the 1 Book") : tr("Select All %1 Books").arg(number(n))));
        m_all->setVisible(n > 0);
    }
    m_list->setVisible(n > 0);
    m_empty->setVisible(n == 0);
    m_empty->setText(searching ? tr("No books match.") : tr("Every book in the library is in this collection already."));
    // Ticked, but not among those a search shows: said, so none is added by surprise.
    m_count->setText(all == 0 ? tr("No books selected")
                              : (all == 1 ? tr("1 book selected") : tr("%1 books selected").arg(number(all))) +
                                    (all > here ? QStringLiteral(" · ") + tr("%1 not shown").arg(number(all - here)) : QString()));
    m_add->setText(all == 0 ? tr("Add Books") : all == 1 ? tr("Add 1 Book") : tr("Add %1 Books").arg(number(all)));
    m_add->setEnabled(all > 0);
    m_add->setMinimumWidth(qMax(m_add->minimumWidth(), m_add->sizeHint().width()));   // Cancel stays where it is as the number shrinks
    m_list->viewport()->update();
}
