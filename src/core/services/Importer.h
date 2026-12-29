// Adding books to the library: reads each file's details and cover on a background thread (folders are searched
// for books of the supported formats). The files are never copied or moved; the library keeps their paths.
#pragma once

#include "core/format/Book.h"

#include <QMutex>
#include <QObject>
#include <QQueue>
#include <QSet>
#include <QStringList>
#include <QThreadPool>
#include <QWaitCondition>

#include <atomic>
#include <functional>
#include <memory>

namespace core {

struct ImportedBook {
    QString path;
    BookMetadata meta;
    QByteArray coverPng;   // a thumbnail, empty when the book has no cover
    QByteArray contentHash;   // SHA-256 of the file (hex): the same book under another name or folder is a duplicate
};

QByteArray fileHash(const QString& path);   // SHA-256 of a file's bytes (hex), empty when it can't be read

class Importer : public QObject {
    Q_OBJECT
public:
    explicit Importer(QObject* parent = nullptr);
    ~Importer() override;

    void add(const QStringList& filesOrFolders);
    // `skip`: files (canonical paths) not to read again, the books already in the library (a folder check).
    void add(const QStringList& filesOrFolders, const QSet<QString>& skip);
    bool isBusy() const { return m_running > 0; }
    // No more books are read (the owner's request, 2026-12-29: "There needs to be a cancel option"): the one being read is
    // finished, those read so far stay added, and finished() says how many. A later add() isn't stopped by it.
    void cancel();
    bool wasCancelled() const { return m_cancelled; }   // what finished() is about
    // Folders whose books aren't read when one above them is added or checked: those kept on this computer only, inside a
    // folder that is synced (their books are listed by LocalCatalog). A file or folder named itself is always read.
    void setFoldersLeftOut(const QStringList& folders) { m_leftOut = folders; }

    static QByteArray thumbnail(const Book& book, int height = 360);

signals:
    void progress(int done, int total, const QString& name);
    void bookRead(const core::ImportedBook& book);
    void failed(const QString& path, const QString& message);
    void finished(int read, int failed);

private:
    // What the reading thread has to say, told on the owner's thread in its order. A few at a time and never far behind the
    // reading: books read faster than they are saved would otherwise keep the window from painting and from Cancel.
    void tell(std::function<void()> step);
    void deliver();

    QThreadPool m_pool;
    QMutex m_mutex;
    QWaitCondition m_room;
    QQueue<std::function<void()>> m_steps;   // under the mutex
    bool m_delivering = false;               // under the mutex: deliver() is on its way
    QStringList m_leftOut;
    std::atomic<bool> m_stop{false};
    QList<std::shared_ptr<std::atomic<bool>>> m_jobs;   // those running or waiting, the first first: true when cancelled
    bool m_cancelled = false;
    int m_running = 0;
};

}  // namespace core

Q_DECLARE_METATYPE(core::ImportedBook)
