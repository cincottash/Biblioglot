// The library (the approved cover-grid mock-up): search, Add Books, filters (Library, Languages, Collections),
// sorting, a cover grid or a list, and Continue Reading. Book files stay where they are; a book whose file has
// moved shows "File Not Found" with Locate….
#pragma once

#include "Theme.h"

#include "core/services/Library.h"

#include <QPointer>
#include <QWidget>

#include <functional>
#include <memory>

class QAbstractItemModel;
class QComboBox;
class QLabel;
class QLineEdit;
class QListView;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QStandardItemModel;
class QToolButton;
class QTreeView;
struct Settings;

namespace core {
class BookFiles;
class Importer;
class LocalCatalog;
struct CatalogFolder;
struct CatalogScan;
}

class BookFilter;
class LibraryRows;

class LibraryView : public QWidget {
    Q_OBJECT
public:
    using Prompt = std::function<void(const QString& title, const QString& placeholder, std::function<QString(const QString&)> accept)>;
    using Confirm = std::function<bool(const QString& title, const QString& text)>;

    LibraryView(core::Library* library, Settings& settings, QWidget* parent = nullptr);
    ~LibraryView() override;

    void refresh();                                  // re-reads the library
    void setTheme(const Theme& t);
    void setPrompt(Prompt p) { m_prompt = std::move(p); }
    void setConfirm(Confirm c) { m_confirm = std::move(c); }
    // The big Practice button under Library on the left: how many words the word log has.
    void setPracticeCount(std::function<int()> count) { m_practiceCount = std::move(count); }
    QPushButton* practiceButton() const { return m_practice; }
    void setSettingsNotKept(bool on);
    void setMessage(const QString& text);            // a status or error line ("Couldn't open …")
    QString message() const;

    void addBooks(const QStringList& filesOrFolders);   // background import
    void chooseFilesToAdd();
    void chooseFolderToAdd();
    void chooseAudiobooksToAdd();
    // Where the books of a folder stay, asked before any is added (the dialog, for tests; it deletes itself). A folder of
    // audiobooks is added at once: those are never uploaded.
    class AddFolderDialog* askAboutFolder(const QString& dir, bool audiobooks);
    void syncBooks(const QList<int>& ids);           // kept on this computer until now: asks first
    // Adds a folder of books and keeps it in the library's folders, checked for new books at every start.
    void addFolder(const QString& dir);
    // The library's folders: the books there that aren't in the library yet are added (quietly when there are none).
    void checkFolders();
    // Folders kept on this computer only (core/services/LocalCatalog): thousands of books and audiobooks listed without
    // opening one. `open` gives the catalog, made at the first folder; null when it can't be.
    void setCatalog(std::function<core::LocalCatalog*()> open);
    core::LocalCatalog* catalog() const { return m_catalog; }
    bool addLocalFolder(const QString& dir, int only = -1, bool watched = true);   // only: CatalogItem::Kind, -1: both
    void removeLocalFolder(const QString& dir);
    // A book of such a folder as its list names it (Project Gutenberg's own list is better than most files' titles).
    core::BookMetadata asListed(const QString& path, core::BookMetadata meta) const;
    // Both kinds of folder, as Settings lists them, and one changed from one kind to the other (asks first).
    struct FolderRow {
        QString path;
        bool local = false;
        QString what;          // "78,440 books · never uploaded"
        bool audio = false;    // only audiobooks: those can't be synced
    };
    QList<FolderRow> folderRows() const;
    bool setFolderStays(const QString& dir, bool onThisComputer);
    // All Books: "all", "local" (only on this computer), "synced"; or those folders in a section of their own.
    void setShow(const QString& which);
    void setOwnSection(bool on);
    QPushButton* showButton() const { return m_show; }
    LibraryRows* rows() const { return m_rows; }
    bool showsFolders() const;                       // the list on the screen has the folders' books in it
    // The page of the audiobook open (AudiobookPage), in the place of the books; a filter on the left leaves it.
    void setAudiobookPage(QWidget* page);
    void showAudiobook(bool on);
    bool showsAudiobook() const;
    // Its place was kept: the audiobooks on the screen show it, and the counts on the left when it `changedList`
    // (begun: Listening; heard to the end: Finished).
    void audiobookHeard(bool changedList);
    void newCollection();
    bool isImporting() const;

    // Filters: "all", "reading", "finished", "notstarted", "lang:es", "collection:3", "folder:2" (Own Section),
    // "audio:all", "audio:listening", "audio:finished".
    void setFilter(const QString& key);
    QString filter() const { return m_filter; }
    void setSearch(const QString& text);
    QString searchText() const;                      // what is typed in the title search (Search All Books starts with it)
    void setSort(const QString& key);                // recent, title, author, language, progress, added, custom
    void setSortReversed(bool reversed);             // the other way round (Z to A, oldest first...)
    // The Custom sort (the owner's request, 2026-12-09): books dragged in the covers or the list go in front of the book
    // dropped on (after it, on its right or lower half), and the sort becomes Custom with every other book where it was.
    // Reset Order (beside Sort while Custom shows) asks, forgets the order and goes back to Recently Read.
    void moveBooks(const QList<int>& ids, int anchor, bool after);
    void dragStarted(const QList<int>& ids);   // these books left for the pointer: an outline where they would land
    void dragEnded();                          // a drag of books is over: an order only previewed goes back
    bool isPreviewingOrder() const { return m_previewing; }
    // The books that change places slide there (LibrarySlides, as Red Dawn's cards): how many are on their way, their
    // pictures, and whether a book is drawn as the outline of the place it would land in (tests).
    int slidesRunning() const;
    QList<QWidget*> slidePictures() const;
    void setSlideMsForTests(int ms);
    bool showsDropSpot(int bookId) const;
    bool resetOrder();                               // false when not done (answered No)
    QPushButton* resetOrderButton() const { return m_resetOrder; }
    QWidget* dropLine() const { return m_dropLine; }   // where a dragged book would go (tests)
    void setListMode(bool list);
    QList<int> visibleBookIds() const;               // in display order; a folder's book by its number there, negated
    void openBookById(int id);
    void locateBook(int id, const QString& newPath); // after "File Not Found"
    // Sync's book files: books only on Google Drive show too (marked On Google Drive, while `available`: signed in);
    // opening one downloads it first, then opens it.
    void setBookFiles(core::BookFiles* files, std::function<bool()> available = {});
    void refreshSoon();                              // a cover arrived: refreshed once the arrivals pause
    QString driveLabelShown(int bookId) const;       // what a book's tile says instead of its progress (tests)
    void removeBook(int id);
    void addToCollection(int collectionId, const QList<int>& bookIds);        // a folder's books too, by their negated numbers
    void removeFromCollection(int collectionId, const QList<int>& bookIds);
    // Add Books From Library… (a collection's menu, Add Books while it shows, an empty collection's page; the owner's
    // request, 2026-12-29): the books to tick, for tests; it deletes itself. Null when the collection is gone.
    class PickBooksDialog* pickBooksFor(int collectionId);
    void cancelAdding();                             // the books being added, or a folder's first look
    QPushButton* cancelAddingButton() const { return m_cancelAdding; }
    void setFinished(int id, bool finished);
    // Mark as Unread (the book's menu, for a book started or finished): asks first; false when not done.
    bool markUnread(const QList<int>& ids);
    // Edit Details… (the book's menu): a dialog for its title and author (returned for tests; it deletes itself).
    class QDialog* editDetails(int id);
    // Details (the book's menu, or the button on a cover under the mouse; the owner's request, 2026-12-29): its cover, topics,
    // description and more, a folder's books too. Null for a book that is gone, and for audiobooks. It deletes itself.
    class BookInfoDialog* showDetails(int id);
    class QToolButton* detailsButton() const { return m_details; }   // the one on the cover
    // Cover size, in % (50..250): Ctrl+wheel over the covers, or Ctrl+= and Ctrl+-. The covers re-flow to fit.
    void zoomTo(int pct);
    int zoom() const;

    QListView* grid() const { return m_grid; }
    QTreeView* list() const { return m_list; }
    QListWidget* filters() const { return m_filters; }

signals:
    void practiceRequested();
    void librarySearchRequested(const QString& query);
    void latestBookmarkRequested();
    void openRequested(const QString& path);
    void audiobookRequested(const QString& path, const QString& title, const QString& author);
    void localFoldersChanged();        // one was added, removed or looked through
    void bookSynced();                 // a book of such a folder is synced from now on
    void audiobookLeft();              // its page was left for the books
    void settingsLinkClicked();
    void settingsChanged();   // a library setting changed (the settings file needs saving)
    void detailsChanged(int bookId);   // its title or author edited: the window title and the next sync
    void markedUnread();               // books marked unread: the next sync tells the other devices

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    bool eventFilter(QObject* watched, QEvent* e) override;
    void resizeEvent(QResizeEvent*) override;

private:
    void rebuildFilters();
    void takeCatalog(core::LocalCatalog* catalog);
    void setUpColumns();                             // the list's, again after another model
    void addDroppedFolder(const QString& dir);
    void readFolders();                              // what the folders hold, and which of their books the library has
    void updateRows();                               // the list on the screen, after any change
    QAbstractItemModel* shownModel() const;
    void updateShow();
    void openFolderItem(int id);
    void showFolderItemMenu(const QPoint& globalPos, const QList<int>& ids, int id);
    void importFolderItems(const QList<int>& ids);   // to sync them: read into the library first
    int shownCollection() const;                     // the collection on the screen, 0 for none
    QString collectionMark(int id) const;            // Collection::made, null when it is gone
    void updateAdding();                             // the Cancel buttons
    void onFolderScanned(qint64 folder, const core::CatalogScan& r);
    QString scanMessage() const;
    void updateHeading();
    void updateContinue();
    void showBookMenu(const QPoint& globalPos, const QModelIndex& index);
    void showCollectionMenu(const QPoint& globalPos, QListWidgetItem* item);
    void fillCollections(class QMenu* menu, const QList<int>& ids, class BookInfoDialog* details = nullptr);   // Add to Collection
    struct BookInfo infoOf(int id) const;
    void placeDetailsButton(const QModelIndex& index);   // on that cover; invalid: away
    int bookIdAt(const QModelIndex& index) const;
    const core::LibraryBook* bookById(int id) const;
    void activate(const QModelIndex& index);
    QList<int> allInOrder() const;   // every book's id (filter and search aside), in the sort chosen
    void updateSortButtons();
    // Dragging books over the covers or the list: where they would go (the book and which side), the line showing it.
    bool dropPlace(class QAbstractItemView* view, const QPoint& at, int* anchor, bool* after, QRect* line) const;
    bool handleDrag(class QAbstractItemView* view, QEvent* e);
    void scrollWhileDragging();
    QPushButton* m_resetOrder = nullptr;
    QWidget* m_dropLine = nullptr;
    class QTimer* m_dragScroll = nullptr;
    class QAbstractItemView* m_dragView = nullptr;
    QPoint m_dragAt;
    // Books dragged to another place move there at once, the others making room, before the button is let go (the
    // owner's request, 2026-12-13: "they move in real time even though I haven't let go"). The order as it was is kept
    // until the drop, and put back when the drag leaves or is given up.
    void previewMove(const QList<int>& ids, int anchor, bool after);
    void endOrderPreview(bool keep);
    bool m_previewing = false;
    bool m_dragging = false;   // a drag begun in this library is under way
    class LibrarySlides* m_slides = nullptr;
    class QAbstractItemView* shownView() const;
    QStringList m_orderBefore;
    QString m_sortBefore;
    bool m_reversedBefore = false;
    int m_previewAnchor = 0;
    bool m_previewAfter = false;

    std::function<core::LocalCatalog*()> m_openCatalog;
    core::LocalCatalog* m_catalog = nullptr;
    LibraryRows* m_rows = nullptr;
    struct Folders;                                  // what readFolders() read
    std::unique_ptr<Folders> m_folders;
    QPushButton* m_show = nullptr;
    class QMenu* m_showMenu = nullptr;
    QLabel* m_sortLabel = nullptr;
    QWidget* m_markNote = nullptr;
    QLabel* m_markIcon = nullptr;
    QStackedWidget* m_pages = nullptr;               // the books, or the audiobook's page
    QWidget* m_audioPage = nullptr;
    class QTimer* m_scanTimer = nullptr;
    QHash<qint64, int> m_scanning;                   // folder -> items found so far
    bool m_allLanguages = false;                     // More Languages
    QString m_folderLanguage;                        // the language chosen in a folder's own section
    int m_importInto = 0;                            // the collection the books being added go to
    QHash<qint64, int> m_folderInto;                 // a folder looked through for the first time -> the collection for its books
    QPointer<class PickBooksDialog> m_picking;       // open now, over the books of this collection
    int m_pickingFor = 0;
    bool m_importSync = false;                       // they are synced from now on

    core::Library* m_library;
    Settings& m_settings;
    Theme m_theme = Theme::midnight();
    core::Importer* m_importer;
    Prompt m_prompt;
    Confirm m_confirm;
    QList<core::LibraryBook> m_books;
    QHash<int, QSet<int>> m_members;
    QString m_filter = QStringLiteral("all");

    QLineEdit* m_search;
    QPushButton* m_add;
    QPushButton* m_practice = nullptr;   // at the top right, beside the search (the bottom left until 2026-12-13)
    void updatePracticeCount();
    std::function<int()> m_practiceCount;
    class QToolButton* m_latestBookmark;
    QPushButton* m_notKept;
    QListWidget* m_filters;
    QLabel* m_heading;
    QComboBox* m_sort;
    class QPushButton* m_sortOrder;
    QToolButton* m_gridButton;
    QToolButton* m_listButton;
    QStackedWidget* m_views;
    QListView* m_grid;
    QTreeView* m_list;
    QLabel* m_empty;
    QPushButton* m_emptyAdd = nullptr;               // Add Books From Library, in a collection with none
    QAction* m_addFromLibrary = nullptr;             // the same in Add Books, while a collection shows
    QLabel* m_message;
    QPushButton* m_cancelAdding = nullptr;           // beside the message while books are read
    QLabel* m_scanLine = nullptr;                    // "Looking through ...", while a folder is
    QPushButton* m_cancelScan = nullptr;
    QWidget* m_continueBar;
    QLabel* m_continueText;
    QPushButton* m_continue;
    int m_continueId = 0;
    QStandardItemModel* m_model;
    BookFilter* m_proxy;
    class QStyledItemDelegate* m_coverDelegate = nullptr;
    class QToolButton* m_details = nullptr;
    int m_detailsFor = 0;
    int m_zoomWheel = 0;
    bool m_quietImport = false;   // the folder check at start
    QString driveLabel(const core::LibraryBook& b) const;
    void updateDriveLabel(int id);
    core::BookFiles* m_files = nullptr;
    std::function<bool()> m_driveAvailable;
    int m_openAfterDownload = 0;   // the book opened when its download finishes
    class QTimer* m_refreshTimer = nullptr;
};
