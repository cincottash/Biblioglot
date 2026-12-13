// The library (the approved cover-grid mock-up): search, Add Books, filters (Library, Languages, Collections),
// sorting, a cover grid or a list, and Continue Reading. Book files stay where they are; a book whose file has
// moved shows "File Not Found" with Locate….
#pragma once

#include "Theme.h"

#include "core/services/Library.h"

#include <QWidget>

#include <functional>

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
}

class BookFilter;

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
    // Adds a folder of books and keeps it in the library's folders, checked for new books at every start.
    void addFolder(const QString& dir);
    // The library's folders: the books there that aren't in the library yet are added (quietly when there are none).
    void checkFolders();
    void newCollection();
    bool isImporting() const;

    // Filters: "all", "reading", "finished", "notstarted", "lang:es", "collection:3".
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
    QList<int> visibleBookIds() const;               // in display order
    void openBookById(int id);
    void locateBook(int id, const QString& newPath); // after "File Not Found"
    // Sync's book files: books only on Google Drive show too (marked On Google Drive, while `available`: signed in);
    // opening one downloads it first, then opens it.
    void setBookFiles(core::BookFiles* files, std::function<bool()> available = {});
    void refreshSoon();                              // a cover arrived: refreshed once the arrivals pause
    QString driveLabelShown(int bookId) const;       // what a book's tile says instead of its progress (tests)
    void removeBook(int id);
    void addToCollection(int collectionId, const QList<int>& bookIds);
    void setFinished(int id, bool finished);
    // Mark as Unread (the book's menu, for a book started or finished): asks first; false when not done.
    bool markUnread(const QList<int>& ids);
    // Edit Details… (the book's menu): a dialog for its title and author (returned for tests; it deletes itself).
    class QDialog* editDetails(int id);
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
    void settingsLinkClicked();
    void settingsChanged();   // a library setting changed (the settings file needs saving)
    void detailsChanged(int bookId);   // its title or author edited: the window title and the next sync
    void markedUnread();               // books marked unread: the next sync tells the other devices

protected:
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void rebuildFilters();
    void updateHeading();
    void updateContinue();
    void showBookMenu(const QPoint& globalPos, const QModelIndex& index);
    void showCollectionMenu(const QPoint& globalPos, QListWidgetItem* item);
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
    QLabel* m_message;
    QWidget* m_continueBar;
    QLabel* m_continueText;
    QPushButton* m_continue;
    int m_continueId = 0;
    QStandardItemModel* m_model;
    BookFilter* m_proxy;
    class QStyledItemDelegate* m_coverDelegate = nullptr;
    int m_zoomWheel = 0;
    bool m_quietImport = false;   // the folder check at start
    QString driveLabel(const core::LibraryBook& b) const;
    void updateDriveLabel(int id);
    core::BookFiles* m_files = nullptr;
    std::function<bool()> m_driveAvailable;
    int m_openAfterDownload = 0;   // the book opened when its download finishes
    class QTimer* m_refreshTimer = nullptr;
};
