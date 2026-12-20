// One sync with Google Drive, run when asked (the apps ask at start, when a book opens or closes, every few minutes
// while reading, and on Sync Now): every other device's file that changed since it was last merged is downloaded
// and merged (Sync.h), then this device's file is uploaded when what it holds changed. One sync at a time; asked
// again meanwhile, it runs once more right after.
//
// A sync always ends: each step (the listing, each download, the upload) has 3.5 minutes; one that takes longer is
// given up (its late answers are dropped), the folder's connections are forgotten, and the sync runs once more on new
// ones. Before, a request caught when the line to Google went dead for some minutes never came back, the sync stayed
// "running", and every sync after it only queued behind it: nothing was uploaded for the rest of the session, the
// close included (the owner's report, 2026-12-20: 37 minutes of highlights not on the phone; the Drive files showed
// the computer's last upload at the minute the line dropped).
#pragma once

#include "GoogleDrive.h"
#include "Sync.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

namespace core {

class Library;

class SyncController : public QObject {
    Q_OBJECT
public:
    SyncController(Library* library, google::DriveAppFolder* drive, QObject* parent = nullptr);
    sync::SyncEngine& engine() { return m_engine; }
    google::DriveAppFolder* drive() const { return m_drive; }

    void syncNow();
    bool isRunning() const { return m_running; }
    QDateTime lastSynced() const { return m_lastSynced; }   // local time of the last sync that finished well
    QString lastError() const { return m_lastError; }       // the last sync's problem; empty when it went well
    // The app folder's files as the last sync listed them (the book files' plan starts from it).
    QList<google::DriveFile> lastListing() const { return m_listing; }
    // Forget what was merged and uploaded (after signing out, or another account): the next sync reads everything.
    void reset();
    // How long one step of a sync may take before the sync is given up (3.5 minutes: longer than the 2.5 minutes after
    // which a request on which nothing moves is aborted by itself, GoogleDrive.h).
    static constexpr int kStepMs = 210000;
    static void setStepMsForTests(int ms) { s_stepMs = ms; }
    // No time to wait for that (the app is closing, or the phone leaves it): a sync whose step has been under way for
    // longer than this is given up now, and runs once more on new connections.
    void hurry(int olderThanMs);

signals:
    void runningChanged(bool running);
    // A sync finished: what came from the other devices (r.ok false: r.error says what went wrong).
    void finished(const core::sync::MergeResult& r);

private:
    void mergeNext();
    void uploadOwn();
    void done(const QString& error);
    void gaveUp();

    sync::SyncEngine m_engine;
    google::DriveAppFolder* m_drive;
    bool m_running = false, m_again = false;
    qint64 m_run = 0;            // this sync's number: an answer to a sync given up is dropped
    bool m_retried = false;      // the sync running is the one more after a sync given up (no second one by itself)
    QTimer m_step;               // the step under way: given up when it runs out
    QElapsedTimer m_stepClock;   // since it began
    void beginStep();
    QDateTime m_lastSynced;
    QString m_lastError;
    QHash<QString, QString> m_merged;   // a device file's Drive id -> the checksum merged last
    QString m_ownId;                    // this device's file on Drive
    QString m_uploaded;                 // what this device's file held when uploaded last (content fingerprint)
    QList<google::DriveFile> m_queue, m_listing;
    sync::MergeResult m_result;
    static inline int s_stepMs = kStepMs;
};

}  // namespace core
