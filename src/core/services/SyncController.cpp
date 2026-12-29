#include "SyncController.h"

#include "Library.h"

#include <QPointer>
#include <QtConcurrent/QtConcurrentRun>

namespace core {

SyncController::SyncController(Library* library, google::DriveAppFolder* drive, QObject* parent)
    : QObject(parent), m_engine(library), m_drive(drive)
{
    m_step.setSingleShot(true);
    connect(&m_step, &QTimer::timeout, this, &SyncController::gaveUp);
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &SyncController::start);
}

void SyncController::reset()
{
    m_merged.clear();
    m_ownId.clear();
    m_uploaded.clear();
    m_uploadedMark.clear();
}

void SyncController::syncNow()
{
    m_failures = 0;   // asked for: every retry again
    start();
}

void SyncController::start()
{
    m_retry.stop();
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
    beginStep(qMin(kListMs, s_stepMs));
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
        if (self->m_queue.isEmpty()) {
            self->uploadOwn();
            return;
        }
        // Something to merge: what it removes or replaces is this sync's (Undo Last Sync), and today's safety copy of the
        // library is made first.
        self->beginStep();
        self->m_engine.safetyCopyInBackground().then(self.data(), [self, run](const QString&) {
            if (!self || run != self->m_run) return;
            self->m_engine.beginSync();
            self->mergeNext();
        });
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
        // Unpacked and read on a worker thread, the screen staying quick; then merged.
        QtConcurrent::run([data] { return sync::SyncEngine::read(data); }).then(self.data(), [self, f, run](const sync::SyncEngine::DeviceFile& file) {
            if (!self || run != self->m_run) return;
            sync::MergeResult r = self->m_engine.merge(file);
            if (r.ok) {
                self->m_merged.insert(f.id, f.md5);
            } else {
                // One device's file that can't be read (made by a newer version, or damaged) doesn't stop the others.
                r.error = QObject::tr("%1: %2").arg(f.name, r.error);
            }
            self->m_result.add(r);
            self->mergeNext();
        });
    });
}

void SyncController::uploadOwn()
{
    const QString mark = m_engine.changesMark();   // before the file is written: a change made meanwhile goes with the next
    if (!m_ownId.isEmpty() && !m_uploaded.isEmpty() && !mark.isEmpty() && mark == m_uploadedMark) {
        done(QString());
        return;
    }
    beginStep();
    const qint64 run = m_run;
    QPointer<SyncController> self(this);
    m_engine.exportInBackground().then(this, [self, mark, run](const sync::SyncEngine::StateFile& own) {
        if (!self || run != self->m_run) return;
        if (own.data.isEmpty()) {
            self->done(tr("The library couldn't be read."));
            return;
        }
        if (!self->m_ownId.isEmpty() && own.contentHash == self->m_uploaded) {
            self->m_uploadedMark = mark;
            self->done(QString());
            return;
        }
        self->beginStep();
        self->m_drive->upload(self->m_engine.fileName(), self->m_ownId, own.data,
                              [self, mark, run, content = own.contentHash](const google::DriveFile& file, const QString& error) {
                                  if (!self || run != self->m_run) return;   // given up meanwhile (the next sync uploads again)
                                  if (error.isEmpty()) {
                                      self->m_ownId = file.id;
                                      self->m_uploaded = content;
                                      self->m_uploadedMark = mark;
                                  }
                                  self->done(error);
                              });
    });
}

void SyncController::beginStep(int ms)
{
    m_step.start(ms > 0 ? ms : s_stepMs);
    m_stepSince = QDateTime::currentMSecsSinceEpoch();
}

void SyncController::hurry(int olderThanMs)
{
    if (m_running && m_step.isActive() && QDateTime::currentMSecsSinceEpoch() - m_stepSince > olderThanMs) gaveUp();
}

void SyncController::cameBack()
{
    if (m_running) hurry(3000);
    else if (m_drive) m_drive->forgetIdleConnections();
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
        start();
    } else if (error.isEmpty()) {
        m_failures = 0;
    } else if (m_failures < m_retries.size()) {
        m_retry.start(m_retries.at(m_failures++));
    }
}

}  // namespace core
