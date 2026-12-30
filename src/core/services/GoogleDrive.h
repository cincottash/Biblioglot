// The app's hidden folder in the user's Google Drive (the "app data folder": only this app sees it, the user can
// delete it from Drive's settings): list, download and upload its files, through Drive's REST API (v3).
#pragma once

#include "GoogleAccount.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>

#include <functional>

class QNetworkReply;

namespace core::google {

struct DriveFile {
    QString id, name;
    QDateTime modified;
    qint64 size = 0;
    QString md5;   // Drive's checksum of the contents (hex)
};

class DriveAppFolder : public QObject {
    Q_OBJECT
public:
    DriveAppFolder(WebAccess* web, AccessTokens* tokens, QObject* parent = nullptr);
    AccessTokens* tokens() const { return m_tokens; }

    void list(std::function<void(const QList<DriveFile>& files, const QString& error)> done);
    void download(const QString& id, std::function<void(const QByteArray& data, const QString& error)> done);
    // A new file (`id` empty) or a new version of the file `id`.
    void upload(const QString& name, const QString& id, const QByteArray& data,
                std::function<void(const DriveFile& file, const QString& error)> done);
    void remove(const QString& id, std::function<void(const QString& error)> done);

    // Book files (Sync): a whole file, however big, without holding it in memory. Upload: Drive's resumable upload,
    // in chunks read from the file one at a time; download: written to `toPath` as it arrives (a ".part" file,
    // renamed when complete; nothing is left behind when it fails). `progress`: bytes so far and in all.
    using Progress = std::function<void(qint64 done, qint64 total)>;
    void uploadFile(const QString& name, const QString& path, Progress progress,
                    std::function<void(const DriveFile& file, const QString& error)> done);
    void downloadFile(const QString& id, const QString& toPath, Progress progress,
                      std::function<void(const QString& error)> done);
    // Stops the file transfer running now; its `done` is told "Stopped.".
    void cancelTransfer();
    static int chunkSize() { return s_chunkSize; }   // 4 MiB: a multiple of 256 KiB, as Drive asks
    // Tests: smaller chunks (256 KiB, the smallest Drive takes), so a book of a few chunks is small and quick.
    static void setChunkSizeForTests(int bytes) { s_chunkSize = bytes; }
    // The signed-in account's name and email address (shown in Settings).
    void account(std::function<void(const QString& name, const QString& email, const QString& error)> done);

    // Every request here ends: one on which nothing moves for 2.5 minutes is aborted by a timer of its own, besides
    // Qt's transfer timeout (2 minutes), which didn't end a request caught when the line to Google went dead for some
    // minutes (the owner's report, 2026-12-20: a sync never finished, and nothing was uploaded for the rest of the
    // session, the close included). dropConnections: every request still on its way is aborted, a renewal of the sign-in
    // included, and the connections kept open are forgotten, so the next request starts on a new one (SyncController's
    // watchdog). Neither of the two waits for the network (WebAccess).
    void dropConnections();
    // The connections kept open are forgotten (they may have died while the phone slept), unless one is in use.
    void forgetIdleConnections();
    static void setStallMsForTests(int ms) { s_stallMs = ms; }

private:
    using Reply = std::function<void(int status, const QByteArray& body, const QString& error)>;
    void send(const QByteArray& verb, const QUrl& url, const QByteArray& body, const QByteArray& contentType, Reply done,
              bool retried = false);
    // The same with more request headers, and the answer's headers (a resumable upload's Location and Range). A 308
    // (Drive: "the rest of the file, please") isn't an error here.
    using Headers = QList<QPair<QByteArray, QByteArray>>;
    using FullReply = std::function<void(int status, const QByteArray& body, const QString& error, const Headers& headers)>;
    void sendFull(const QByteArray& verb, const QUrl& url, const QByteArray& body, const Headers& headers, FullReply done,
                  bool retried = false);
    void putChunk(const QUrl& session, const QString& path, qint64 offset, qint64 total, Progress progress,
                  std::function<void(const DriveFile&, const QString&)> done);
    void listPage(const QString& pageToken, QList<DriveFile> soFar,
                  std::function<void(const QList<DriveFile>&, const QString&)> done);

    QPointer<WebAccess> m_web;
    QPointer<AccessTokens> m_tokens;
    QPointer<QNetworkReply> m_transfer;   // the file transfer's request running now
    void watch(QNetworkReply* reply);     // its stall timer; remembered for dropConnections
    QList<QPointer<QNetworkReply>> m_replies;
    static inline int s_stallMs = 150000;
    static inline int s_chunkSize = 4 * 1024 * 1024;
    bool m_cancelled = false;
};

DriveFile driveFileFrom(const QJsonObject& o);

}  // namespace core::google
