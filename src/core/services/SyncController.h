// One sync with Google Drive, run when asked (the apps ask at start, when a book opens or closes, every few minutes
// while reading, and on Sync Now): every other device's file that changed since it was last merged is downloaded
// and merged (Sync.h), then this device's file is uploaded when what it holds changed. One sync at a time; asked
// again meanwhile, it runs once more right after.
#pragma once

#include "GoogleDrive.h"
#include "Sync.h"

#include <QDateTime>
#include <QHash>
#include <QObject>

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

signals:
    void runningChanged(bool running);
    // A sync finished: what came from the other devices (r.ok false: r.error says what went wrong).
    void finished(const core::sync::MergeResult& r);

private:
    void mergeNext();
    void uploadOwn();
    void done(const QString& error);

    sync::SyncEngine m_engine;
    google::DriveAppFolder* m_drive;
    bool m_running = false, m_again = false;
    QDateTime m_lastSynced;
    QString m_lastError;
    QHash<QString, QString> m_merged;   // a device file's Drive id -> the checksum merged last
    QString m_ownId;                    // this device's file on Drive
    QString m_uploaded;                 // what this device's file held when uploaded last (content fingerprint)
    QList<google::DriveFile> m_queue, m_listing;
    sync::MergeResult m_result;
};

}  // namespace core
