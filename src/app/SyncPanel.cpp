#include "SyncPanel.h"

#include "Settings.h"

#include "core/services/BookFiles.h"
#include "core/services/GoogleAccount.h"
#include "core/services/SyncController.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPointer>
#include <QPushButton>
#include <QSysInfo>
#include <QVBoxLayout>

namespace {

QLabel* muted(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("Muted"));
    l->setWordWrap(true);
    return l;
}

QLabel* heading(const QString& text)
{
    auto* l = new QLabel(text);
    l->setObjectName(QStringLiteral("PanelTitle"));
    l->setStyleSheet(QStringLiteral("padding: 10px 0 2px 0;"));
    return l;
}

}  // namespace

QString SyncPanel::deviceName(const Settings& s)
{
    if (!s.syncDeviceName.trimmed().isEmpty()) return s.syncDeviceName.trimmed();
    const QString host = QSysInfo::machineHostName();
#ifdef Q_OS_WIN
    return host.isEmpty() ? QStringLiteral("Windows PC") : host;
#else
    return host.isEmpty() ? QStringLiteral("Linux PC") : host;
#endif
}

SyncPanel::SyncPanel(Settings& settings, core::google::DesktopSignIn* account, core::SyncController* sync,
                     std::function<void(const QUrl&)> openBrowser, QWidget* parent)
    : QWidget(parent), m_settings(settings), m_account(account), m_sync(sync), m_openBrowser(std::move(openBrowser))
{
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(12, 12, 12, 12);
    lay->setSpacing(8);
    lay->addWidget(muted(tr("Keep your books' places, highlights, notes, bookmarks, Word List, flashcards and reading "
                            "statistics the same on all your devices, such as this computer and your phone. They are "
                            "kept in a hidden folder of your own Google Drive that only Biblioglot can see. Your API keys "
                            "stay on each device.")));

    lay->addWidget(heading(tr("GOOGLE ACCOUNT")));
    m_status = new QLabel;
    m_status->setWordWrap(true);
    m_status->setProperty("testId", "syncStatus");
    lay->addWidget(m_status);
    auto* accountRow = new QHBoxLayout;
    m_signIn = new QPushButton(tr("Sign In With Google"));
    m_signIn->setObjectName(QStringLiteral("Primary"));
    m_signIn->setProperty("testId", "syncSignIn");
    m_signIn->setToolTip(tr("Opens Google's sign-in page in your browser"));
    m_cancel = new QPushButton(tr("Cancel"));
    m_cancel->setProperty("testId", "syncCancel");
    m_signOut = new QPushButton(tr("Sign Out"));
    m_signOut->setProperty("testId", "syncSignOut");
    m_signOut->setToolTip(tr("Stops syncing on this device. What is in your Drive stays there."));
    for (QPushButton* b : {m_signIn, m_cancel, m_signOut}) {
        b->setCursor(Qt::PointingHandCursor);
        accountRow->addWidget(b);
    }
    accountRow->addStretch(1);
    lay->addLayout(accountRow);

    lay->addWidget(heading(tr("SYNC")));
    auto* syncRow = new QHBoxLayout;
    m_syncNow = new QPushButton(tr("Sync Now"));
    m_syncNow->setProperty("testId", "syncNow");
    m_syncNow->setCursor(Qt::PointingHandCursor);
    m_last = muted(QString());
    m_last->setProperty("testId", "syncLast");
    syncRow->addWidget(m_syncNow);
    syncRow->addWidget(m_last, 1);
    lay->addLayout(syncRow);
    m_problem = new QLabel;
    m_problem->setWordWrap(true);
    m_problem->setProperty("testId", "syncProblem");
    m_problem->hide();
    lay->addWidget(m_problem);
    m_auto = new QCheckBox(tr("Sync Automatically"));
    m_auto->setProperty("testId", "syncAuto");
    m_auto->setToolTip(tr("When the app starts, when a book opens or closes, every few minutes while reading, and when "
                          "the app closes"));
    lay->addWidget(m_auto);
    auto* nameRow = new QHBoxLayout;
    auto* nameLabel = new QLabel(tr("This Device's Name"));
    m_name = new QLineEdit;
    m_name->setProperty("testId", "syncDeviceName");
    m_name->setPlaceholderText(deviceName(Settings()));
    m_name->setToolTip(tr("How your other devices name this one (Go to Page 12, Read on …)"));
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(m_name, 1);
    lay->addLayout(nameRow);
    // The books themselves (the owner's request, 2026-11-27: "everything should be saved even the books themselves").
    lay->addSpacing(8);
    lay->addWidget(heading(tr("BOOKS")));
    m_uploadBooks = new QCheckBox(tr("Upload Books"));
    m_uploadBooks->setProperty("testId", "syncUploadBooks");
    m_uploadBooks->setToolTip(tr("Each book in this library goes to the same hidden Drive folder once, so your other "
                                 "devices can open it. Large PDFs and comics use Drive space."));
    lay->addWidget(m_uploadBooks);
    m_downloadAll = new QCheckBox(tr("Download All Books"));
    m_downloadAll->setProperty("testId", "syncDownloadAll");
    m_downloadAll->setToolTip(tr("Every book from your other devices comes to this one at once. Off: a book comes when "
                                 "you open it."));
    lay->addWidget(m_downloadAll);
    m_books = muted(QString());
    m_books->setProperty("testId", "syncBooksStatus");
    lay->addWidget(m_books);
    lay->addWidget(muted(tr("Books from your other devices show in the library marked On Google Drive; opening one "
                            "downloads it.")));
    // The guards (the owner's request, 2026-11-29: "no highlights ever get deleted").
    lay->addSpacing(8);
    lay->addWidget(heading(tr("SAFETY")));
    lay->addWidget(muted(tr("Highlights, notes and bookmarks deleted on any device stay in Recently Deleted. A sync that would "
                            "delete more than %1 of them at once, or a book, waits until you say so.")
                             .arg(core::sync::SyncEngine::kDeletionLimit)));
    // Deletions held back: what they are, and Delete or Keep (hidden as one when there are none).
    m_heldArea = new QWidget;
    auto* heldLay = new QVBoxLayout(m_heldArea);
    heldLay->setContentsMargins(0, 0, 0, 0);
    heldLay->setSpacing(8);
    m_held = new QLabel;
    m_held->setWordWrap(true);
    m_held->setProperty("testId", "syncHeld");
    heldLay->addWidget(m_held);
    auto* heldRow = new QHBoxLayout;
    m_deleteHeld = new QPushButton(tr("Delete Them Here Too"));
    m_deleteHeld->setProperty("testId", "syncDeleteHeld");
    m_keepHeld = new QPushButton(tr("Keep Them"));
    m_keepHeld->setProperty("testId", "syncKeepHeld");
    m_keepHeld->setToolTip(tr("They stay here, and come back on the device they were deleted on."));
    heldRow->addWidget(m_deleteHeld);
    heldRow->addWidget(m_keepHeld);
    heldRow->addStretch(1);
    heldLay->addLayout(heldRow);
    lay->addWidget(m_heldArea);
    auto* safetyRow = new QHBoxLayout;
    m_recentlyDeleted = new QPushButton(tr("Recently Deleted…"));
    m_recentlyDeleted->setProperty("testId", "syncRecentlyDeleted");
    m_undo = new QPushButton(tr("Undo Last Sync"));
    m_undo->setProperty("testId", "syncUndo");
    m_undo->setToolTip(tr("Puts back the highlights, notes and bookmarks the last sync removed or changed, on every device."));
    safetyRow->addWidget(m_recentlyDeleted);
    safetyRow->addWidget(m_undo);
    safetyRow->addStretch(1);
    lay->addLayout(safetyRow);
    m_undoText = muted(QString());
    m_undoText->setProperty("testId", "syncUndoText");
    lay->addWidget(m_undoText);
    for (QPushButton* b : {m_deleteHeld, m_keepHeld, m_recentlyDeleted, m_undo}) b->setCursor(Qt::PointingHandCursor);
    connect(m_recentlyDeleted, &QPushButton::clicked, this, &SyncPanel::recentlyDeletedRequested);
    connect(m_deleteHeld, &QPushButton::clicked, this, [this] {
        m_sync->engine().deleteHeld();
        emit libraryChanged();
        m_sync->syncNow();
        refresh();
    });
    connect(m_keepHeld, &QPushButton::clicked, this, [this] {
        m_sync->engine().keepHeld();
        emit libraryChanged();
        m_sync->syncNow();
        refresh();
    });
    connect(m_undo, &QPushButton::clicked, this, [this] {
        const int n = m_sync->engine().undoLastSync();
        m_undoText->setText(n == 1 ? tr("1 highlight, note or bookmark is back.") : tr("%1 highlights, notes and bookmarks are back.").arg(n));
        emit libraryChanged();
        m_sync->syncNow();
        showSafety(false);
    });
    connect(m_sync, &core::SyncController::finished, this, [this] { showSafety(); });
    lay->addStretch(1);
    connect(m_uploadBooks, &QCheckBox::toggled, this, [this](bool on) {
        if (m_settings.syncUploadBooks == on) return;
        m_settings.syncUploadBooks = on;
        if (m_files) {
            m_files->setUploads(on);
            if (on) m_files->update(m_sync->lastListing());
            else m_files->cancel();
        }
        emit settingsChanged();
    });
    connect(m_downloadAll, &QCheckBox::toggled, this, [this](bool on) {
        if (m_settings.syncDownloadAll == on) return;
        m_settings.syncDownloadAll = on;
        if (m_files) {
            m_files->setDownloadAll(on);
            m_files->update(m_sync->lastListing());
        }
        emit settingsChanged();
    });

    connect(m_signIn, &QPushButton::clicked, this, &SyncPanel::signIn);
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        m_account->cancelSignIn();
        refresh();
    });
    connect(m_signOut, &QPushButton::clicked, this, &SyncPanel::signOut);
    connect(m_syncNow, &QPushButton::clicked, this, [this] { m_sync->syncNow(); });
    connect(m_auto, &QCheckBox::toggled, this, [this](bool on) {
        if (m_settings.syncAuto == on) return;
        m_settings.syncAuto = on;
        emit settingsChanged();
    });
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        const QString name = m_name->text().trimmed();
        if (name == m_settings.syncDeviceName) return;
        m_settings.syncDeviceName = name;
        m_sync->engine().setDevice(deviceName(m_settings), m_sync->engine().device().platform);
        emit settingsChanged();
    });
    connect(m_account, &core::google::DesktopSignIn::signedInChanged, this, &SyncPanel::refresh);
    connect(m_account, &core::google::DesktopSignIn::signInFinished, this, [this](bool ok, const QString& error) {
        m_problem->setVisible(!ok && !error.isEmpty());
        m_problem->setText(error);
        refresh();
        if (!ok) return;
        // Which account it is, for the line above; then the first sync.
        QPointer<SyncPanel> self(this);
        Settings* s = &m_settings;
        m_sync->drive()->account([self, s](const QString& name, const QString& email, const QString& error) {
            if (!error.isEmpty()) return;
            s->syncAccountName = name;
            s->syncAccountEmail = email;
            if (!self) return;
            emit self->settingsChanged();
            self->refresh();
        });
        m_sync->syncNow();
    });
    connect(m_sync, &core::SyncController::runningChanged, this, &SyncPanel::refresh);
    refresh();
}

void SyncPanel::signIn()
{
    m_problem->hide();
    m_account->signIn(m_openBrowser);
    refresh();
}

void SyncPanel::setBookFiles(core::BookFiles* files)
{
    m_files = files;
    if (m_files) connect(m_files, &core::BookFiles::progress, this, [this](const QString&, double) { showBooks(); });
    showBooks();
}

void SyncPanel::showBooks()
{
    if (!m_books) return;
    QString text;
    if (m_files && m_account->signedIn()) {
        if (!m_files->status().isEmpty()) text = m_files->status();
        else if (!m_files->lastError().isEmpty()) text = tr("A book couldn't be moved: %1").arg(m_files->lastError());
    }
    m_books->setText(text);
    m_books->setVisible(!text.isEmpty());
}

void SyncPanel::signOut()
{
    if (m_files) m_files->cancel();
    m_account->signOut();
    m_sync->reset();
    m_settings.syncAccountName.clear();
    m_settings.syncAccountEmail.clear();
    emit settingsChanged();
    refresh();
}

void SyncPanel::refresh()
{
    const bool in = m_account->signedIn();
    const bool signingIn = m_account->isSigningIn();
    if (!core::google::isConfigured()) {
        m_status->setText(tr("This copy of Biblioglot was built without Google sign-in, so it can't sync."));
    } else if (signingIn) {
        m_status->setText(tr("Waiting for Google's sign-in page in your browser…"));
    } else if (in) {
        const QString who = m_settings.syncAccountEmail.isEmpty() ? tr("your Google account")
                            : m_settings.syncAccountName.isEmpty() ? m_settings.syncAccountEmail
                                                                   : QStringLiteral("%1 (%2)").arg(m_settings.syncAccountName, m_settings.syncAccountEmail);
        m_status->setText(tr("Signed in as %1.").arg(who));
    } else {
        m_status->setText(tr("Not signed in. Sign in with the same Google account on each device."));
    }
    m_signIn->setVisible(!in && !signingIn);
    m_signIn->setEnabled(core::google::isConfigured());
    m_cancel->setVisible(signingIn);
    m_signOut->setVisible(in);
    m_syncNow->setEnabled(in && !m_sync->isRunning());
    m_auto->setEnabled(in);
    {
        const QSignalBlocker quiet(m_auto);
        m_auto->setChecked(m_settings.syncAuto);
    }
    if (!m_name->hasFocus()) m_name->setText(m_settings.syncDeviceName);
    m_uploadBooks->setEnabled(in);
    m_downloadAll->setEnabled(in);
    {
        const QSignalBlocker a(m_uploadBooks), b(m_downloadAll);
        m_uploadBooks->setChecked(m_settings.syncUploadBooks);
        m_downloadAll->setChecked(m_settings.syncDownloadAll);
    }
    showBooks();
    if (!in) m_last->setText(QString());
    else if (m_sync->isRunning()) m_last->setText(tr("Syncing…"));
    else if (!m_sync->lastError().isEmpty()) m_last->setText(tr("The last sync didn't finish: %1").arg(m_sync->lastError()));
    else if (m_sync->lastSynced().isValid())
        m_last->setText(tr("Last synced at %1.").arg(QLocale().toString(m_sync->lastSynced().time(), QLocale::ShortFormat)));
    else m_last->setText(tr("Not synced yet."));
    showSafety();
}

QString SyncPanel::heldText(const QList<core::sync::HeldDeletions>& held)
{
    QStringList lines;
    for (const core::sync::HeldDeletions& h : held) {
        const QString device = h.deviceName.isEmpty() ? tr("Another device") : h.deviceName;
        QStringList what;
        if (h.notes == 1) what << tr("1 highlight, note or bookmark");
        else if (h.notes > 1) what << tr("%1 highlights, notes and bookmarks").arg(h.notes);
        if (h.books.size() == 1) what << tr("the book “%1”").arg(h.books.first());
        else if (h.books.size() > 1) what << tr("%1 books (%2)").arg(h.books.size()).arg(h.books.join(QStringLiteral(", ")));
        lines << tr("%1 deleted %2. They are still here.").arg(device, what.join(tr(" and ")));
    }
    return lines.join(QLatin1Char('\n'));
}

void SyncPanel::showSafety(bool undoText)
{
    const QList<core::sync::HeldDeletions> held = m_sync->engine().heldDeletions();
    m_held->setText(heldText(held));
    m_heldArea->setVisible(!held.isEmpty());
    const core::sync::LastSyncChanges last = m_sync->engine().lastSyncChanges();
    m_undo->setEnabled(last.notes > 0);
    if (!undoText) return;
    if (last.notes <= 0) m_undoText->setText(tr("No sync has removed or changed a highlight, note or bookmark here."));
    else {
        const QString when = QLocale().toString(last.when, QLocale::ShortFormat);
        m_undoText->setText(last.notes == 1 ? tr("The sync of %1 removed or changed 1 highlight, note or bookmark.").arg(when)
                                            : tr("The sync of %1 removed or changed %2 highlights, notes and bookmarks.")
                                                  .arg(when, QLocale().toString(last.notes)));
    }
}
