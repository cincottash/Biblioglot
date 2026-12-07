// Sync's book files: each book's file, and its cover, kept once in the app's Google Drive folder, so a book added on
// one device can be opened on the others (the owner's request, 2026-11-27: "everything should be saved even the books
// themselves").
//
// - Drive holds "book-<fingerprint>.<ext>" (the file's bytes; the fingerprint is its SHA-256, as the library knows it)
//   and "cover-<fingerprint>.png" (the library's thumbnail).
// - After each sync, with its listing of the folder: books here and not on Drive are uploaded (Upload Books), the
//   covers of books only on Drive are fetched (so the library can show them), the Drive copy of a book deleted from
//   the library is removed, and with Download All Books every book only on Drive comes here.
// - Opening a book only on Drive downloads it first (download()): into the folder given, named after its title, its
//   bytes checked against the fingerprint, then the library points at it.
// - One transfer at a time; a book being opened goes before the rest (an upload running stops and starts again later).
#pragma once

#include "GoogleDrive.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

namespace core {

class Library;

class BookFiles : public QObject {
    Q_OBJECT
public:
    BookFiles(Library* library, google::DriveAppFolder* drive, QObject* parent = nullptr);

    void setFolder(const QString& folder) { m_folder = folder; }   // where downloaded books are saved
    QString folder() const { return m_folder; }
    void setUploads(bool on) { m_uploads = on; }                    // Upload Books (on by default)
    bool uploads() const { return m_uploads; }
    void setDownloadAll(bool on) { m_downloadAll = on; }            // Download All Books (off: each when opened)
    bool downloadAll() const { return m_downloadAll; }
    // The phone: whether books may move now (on Wi-Fi, or mobile data allowed). A book being opened always may.
    void setAllowed(std::function<bool()> allowed) { m_allowed = std::move(allowed); }
    // While a book is open: no book or cover moves (one going up or down stops and waits), so the connection is the
    // reading's and the translations' (the owner's request, 2026-12-07). A book being opened still downloads.
    void setPaused(bool on);
    bool paused() const { return m_paused; }

    static QString bookFileName(const QString& hash, const QString& ext);   // "book-<hash>.<ext>"
    static QString coverFileName(const QString& hash);                      // "cover-<hash>.png"
    static bool isBookFile(const QString& name);
    static bool isCoverFile(const QString& name);
    static QString hashOf(const QString& driveName);                        // the fingerprint in either name

    // After a sync: the folder's files as listed then. Plans and starts what is to be done.
    void update(const QList<google::DriveFile>& listing);
    // A book only on Drive (its path "sync:..."): downloaded now, ahead of the rest. False when Drive has no copy (yet).
    bool download(int bookId);
    bool isOnDrive(const QString& hash) const { return m_books.contains(hash); }
    qint64 sizeOnDrive(const QString& hash) const { return m_books.value(hash).size; }
    bool isBusy() const { return m_running; }
    int downloadingBook() const;   // the book being downloaded at the user's request (0: none)
    QString status() const { return m_status; }
    double fraction() const { return m_fraction; }   // how far the transfer running is (0..1; -1: unknown)
    QString lastError() const { return m_lastError; }
    int pending() const { return int(m_queue.size()) + (m_running ? 1 : 0); }
    void cancel();                 // stops the transfer running and forgets the rest (they're planned again next sync)

signals:
    // What is being done ("Uploading Niebla (2 of 9)…"; empty when idle) and how far (0..1; -1: unknown).
    void progress(const QString& status, double fraction);
    void downloaded(int bookId, const QString& path);
    void downloadFailed(int bookId, const QString& error);
    void coverArrived(int bookId);
    void idle();

private:
    enum class Kind { Download, FetchCover, Remove, UploadBook, UploadCover };
    struct Job {
        Kind kind;
        int bookId = 0;
        QString hash, ext, title, driveId, path;
        qint64 size = 0;
        bool asked = false;   // a download the user asked for (opening the book)
    };
    void next();
    void finish(const QString& error);
    void plan();
    QString savePath(const Job& j) const;
    void say(const QString& status, double fraction);

    Library* m_library;
    google::DriveAppFolder* m_drive;
    QString m_folder;
    bool m_uploads = true, m_downloadAll = false;
    bool m_paused = false;
    std::function<bool()> m_allowed;

    QHash<QString, google::DriveFile> m_books, m_covers;   // on Drive, by fingerprint
    QHash<QString, google::DriveFile> m_sentBooks, m_sentCovers;   // sent from here, not in a listing yet
    QList<google::DriveFile> m_listing;
    QList<Job> m_queue;
    Job m_job;
    bool m_running = false, m_requeue = false;
    int m_uploadNumber = 0, m_uploadCount = 0;
    QString m_status, m_lastError;
    double m_fraction = 0;
};

}  // namespace core
