#include "SyncController.h"

#include "Library.h"

#include <QPointer>

namespace core {

SyncController::SyncController(Library* library, google::DriveAppFolder* drive, QObject* parent)
    : QObject(parent), m_engine(library), m_drive(drive)
{
    m_step.setSingleShot(true);
    connect(&m_step, &QTimer::timeout, this, &SyncController::gaveUp);
}

void SyncController::reset()
{
    m_merged.clear();
    m_ownId.clear();
    m_uploaded.clear();
}

void SyncController::syncNow()
{
    if (m_running) {
        m_again = true;
        return;
    }
    if (!m_engine.isReady() || !m_drive || !m_drive->tokens() || !m_drive->tokens()->signedIn()) return;
    m_running = true;
    m_result = {};
    const qint64 run = ++m_run;
    emit runningChanged(true);
    // Books added by opening them get their fingerprint now, a few at a time (each read means reading its file).
    m_engine.fillMissingHashes(25);
    beginStep();
    QPointer<SyncController> self(this);
    m_drive->list([self, run](const QList<google::DriveFile>& files, const QString& error) {
        if (!self || run != self->m_run) return;   // given up meanwhile
        if (!error.isEmpty()) {
            self->done(error);
            return;
        }
        const QString own = self->m_engine.fileName();
        self->m_listing = files;
        self->m_queue.clear();
        self->m_ownId.clear();
        for (const google::DriveFile& f : files) {
            if (f.name == own) {
                // Two copies of this device's file (two uploads at once on a slow line): the newest is used.
                self->m_ownId = f.id;
                continue;
            }
            if (!sync::SyncEngine::isDeviceFile(f.name)) continue;
            if (self->m_merged.value(f.id) == f.md5 && !f.md5.isEmpty()) continue;   // unchanged since merged
            self->m_queue << f;
        }
        if (!self->m_queue.isEmpty()) {
            // Something to merge: what it removes or replaces is this sync's (Undo Last Sync), and today's safety copy
            // of the library is made first.
            self->m_engine.safetyCopy();
            self->m_engine.beginSync();
        }
        self->mergeNext();
    });
}

void SyncController::mergeNext()
{
    if (m_queue.isEmpty()) {
        uploadOwn();
        return;
    }
    const google::DriveFile f = m_queue.takeFirst();
    beginStep();
    const qint64 run = m_run;
    QPointer<SyncController> self(this);
    m_drive->download(f.id, [self, f, run](const QByteArray& data, const QString& error) {
        if (!self || run != self->m_run) return;   // given up meanwhile
        if (!error.isEmpty()) {
            self->done(error);
            return;
        }
        sync::MergeResult r = self->m_engine.merge(data);
        if (r.ok) {
            self->m_merged.insert(f.id, f.md5);
        } else {
            // One device's file that can't be read (made by a newer version, or damaged) doesn't stop the others.
            r.error = QObject::tr("%1: %2").arg(f.name, r.error);
        }
        self->m_result.add(r);
        self->mergeNext();
    });
}

void SyncController::uploadOwn()
{
    QString content;
    const QByteArray data = m_engine.exportState(&content);
    if (!m_ownId.isEmpty() && content == m_uploaded) {
        done(QString());
        return;
    }
    beginStep();
    const qint64 run = m_run;
    QPointer<SyncController> self(this);
    m_drive->upload(m_engine.fileName(), m_ownId, data, [self, content, run](const google::DriveFile& file, const QString& error) {
        if (!self || run != self->m_run) return;   // given up meanwhile (the next sync uploads again)
        if (error.isEmpty()) {
            self->m_ownId = file.id;
            self->m_uploaded = content;
        }
        self->done(error);
    });
}

void SyncController::beginStep()
{
    m_step.start(s_stepMs);
    m_stepClock.start();
}

void SyncController::hurry(int olderThanMs)
{
    if (m_running && m_step.isActive() && m_stepClock.isValid() && m_stepClock.elapsed() > olderThanMs) gaveUp();
}

void SyncController::gaveUp()
{
    if (!m_running) return;
    // This step never came back: its answers no longer count (first, so the aborts below don't end this sync twice),
    // the connections it hung on are forgotten, and the sync runs once more on new ones; a second one in a row waits
    // for the apps' next time to sync.
    ++m_run;
    if (m_drive) m_drive->dropConnections();
    if (!m_retried) m_again = true;
    const bool retried = m_retried;
    done(tr("Google Drive didn't answer. Syncing again."));
    m_retried = !retried && m_running;   // the one more has started
}

void SyncController::done(const QString& error)
{
    m_step.stop();
    m_running = false;
    m_retried = false;
    if (!error.isEmpty()) {
        m_result.ok = false;
        m_result.error = error;
    }
    m_lastError = m_result.ok ? QString() : m_result.error;
    if (m_result.ok) m_lastSynced = QDateTime::currentDateTime();
    const sync::MergeResult r = m_result;
    emit runningChanged(false);
    emit finished(r);
    if (m_again) {
        m_again = false;
        syncNow();
    }
}

}  // namespace core
