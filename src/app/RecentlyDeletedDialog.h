// Recently Deleted: the highlights, notes and bookmarks deleted on this computer, by hand or by a sync with another
// device, newest first, each with its book and when (and where) it was deleted. Restore puts one back in its book, and
// on every device (the owner's request, 2026-11-29: "no highlights ever get deleted"). Nothing leaves this list on its
// own.
#pragma once

#include <QDialog>

class QLabel;
class QListWidget;
class QPushButton;

namespace core {
class Library;
}

class RecentlyDeletedDialog : public QDialog {
    Q_OBJECT
public:
    explicit RecentlyDeletedDialog(core::Library* library, QWidget* parent = nullptr);
    void refresh();
    QListWidget* list() const { return m_list; }

signals:
    void restored();   // highlights came back: the book showing, the Notebook and the next sync need to know

private:
    void restore(const QStringList& uids);

    core::Library* m_library;
    QListWidget* m_list;
    QLabel* m_empty;
    QLabel* m_message;
    QPushButton* m_restore;
    QPushButton* m_restoreAll;
};
