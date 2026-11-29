// Settings > Sync: sign in with Google (for the app's hidden folder in the user's own Drive), Sync Now, when it last
// synced (or what went wrong), this device's name as the other devices show it, and Sync Automatically.
#pragma once

#include "core/services/Sync.h"

#include <QUrl>
#include <QWidget>

#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
struct Settings;

namespace core {
class BookFiles;
class SyncController;
namespace google {
class DesktopSignIn;
}
}

class SyncPanel : public QWidget {
    Q_OBJECT
public:
    SyncPanel(Settings& settings, core::google::DesktopSignIn* account, core::SyncController* sync,
              std::function<void(const QUrl&)> openBrowser, QWidget* parent = nullptr);
    void refresh();
    // The book files (Upload Books, Download All Books, and what is moving now).
    void setBookFiles(core::BookFiles* files);

    // The name this device has on the others: the one chosen, else this computer's.
    static QString deviceName(const Settings& s);
    // "Galaxy S26 deleted 14 highlights, notes and bookmarks and the book “Niebla”. They are still here."
    static QString heldText(const QList<core::sync::HeldDeletions>& held);

signals:
    void settingsChanged();
    void recentlyDeletedRequested();
    void libraryChanged();   // highlights came back or went (Keep, Delete, Undo Last Sync)

private:
    void signIn();
    void signOut();
    void showSafety(bool undoText = true);
    QWidget* m_heldArea = nullptr;
    QLabel* m_held = nullptr;
    QPushButton* m_deleteHeld = nullptr;
    QPushButton* m_keepHeld = nullptr;
    QPushButton* m_recentlyDeleted = nullptr;
    QPushButton* m_undo = nullptr;
    QLabel* m_undoText = nullptr;

    Settings& m_settings;
    core::google::DesktopSignIn* m_account;
    core::SyncController* m_sync;
    std::function<void(const QUrl&)> m_openBrowser;
    QLabel* m_status;
    QPushButton* m_signIn;
    QPushButton* m_signOut;
    QPushButton* m_cancel;
    QPushButton* m_syncNow;
    QLabel* m_last;
    QLineEdit* m_name;
    QCheckBox* m_auto;
    QLabel* m_problem;
    void showBooks();
    core::BookFiles* m_files = nullptr;
    QCheckBox* m_uploadBooks = nullptr;
    QCheckBox* m_downloadAll = nullptr;
    QLabel* m_books = nullptr;
};
