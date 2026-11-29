// The app's hidden folder in the user's Google Drive (the "app data folder": only this app sees it, the user can
// delete it from Drive's settings): list, download and upload its files, through Drive's REST API (v3).
#pragma once

#include "GoogleAccount.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>

#include <functional>

class QNetworkAccessManager;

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
    DriveAppFolder(QNetworkAccessManager* net, AccessTokens* tokens, QObject* parent = nullptr);
    AccessTokens* tokens() const { return m_tokens; }

    void list(std::function<void(const QList<DriveFile>& files, const QString& error)> done);
    void download(const QString& id, std::function<void(const QByteArray& data, const QString& error)> done);
    // A new file (`id` empty) or a new version of the file `id`.
    void upload(const QString& name, const QString& id, const QByteArray& data,
                std::function<void(const DriveFile& file, const QString& error)> done);
    void remove(const QString& id, std::function<void(const QString& error)> done);
    // The signed-in account's name and email address (shown in Settings).
    void account(std::function<void(const QString& name, const QString& email, const QString& error)> done);

private:
    using Reply = std::function<void(int status, const QByteArray& body, const QString& error)>;
    void send(const QByteArray& verb, const QUrl& url, const QByteArray& body, const QByteArray& contentType, Reply done,
              bool retried = false);
    void listPage(const QString& pageToken, QList<DriveFile> soFar,
                  std::function<void(const QList<DriveFile>&, const QString&)> done);

    QNetworkAccessManager* m_net;
    QPointer<AccessTokens> m_tokens;
};

DriveFile driveFileFrom(const QJsonObject& o);

}  // namespace core::google
