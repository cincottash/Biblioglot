#include "GoogleDrive.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QUrlQuery>

namespace core::google {

namespace {

const QString kFields = QStringLiteral("id,name,modifiedTime,size,md5Checksum");

QString driveError(int status, const QByteArray& body, const QString& network)
{
    const QJsonObject e = QJsonDocument::fromJson(body).object().value(QStringLiteral("error")).toObject();
    const QString message = e.value(QStringLiteral("message")).toString();
    if (status == 403 && message.contains(QLatin1String("storage"), Qt::CaseInsensitive))
        return QObject::tr("Your Google Drive is full.");
    if (!message.isEmpty()) return QObject::tr("Google Drive said: %1").arg(message);
    if (!network.isEmpty()) return QObject::tr("Google Drive couldn't be reached: %1").arg(network);
    return QObject::tr("Google Drive answered %1.").arg(status);
}

}  // namespace

DriveFile driveFileFrom(const QJsonObject& o)
{
    DriveFile f;
    f.id = o.value(QStringLiteral("id")).toString();
    f.name = o.value(QStringLiteral("name")).toString();
    f.modified = QDateTime::fromString(o.value(QStringLiteral("modifiedTime")).toString(), Qt::ISODateWithMs);
    f.size = o.value(QStringLiteral("size")).toString().toLongLong();
    f.md5 = o.value(QStringLiteral("md5Checksum")).toString();
    return f;
}

DriveAppFolder::DriveAppFolder(QNetworkAccessManager* net, AccessTokens* tokens, QObject* parent)
    : QObject(parent), m_net(net), m_tokens(tokens)
{
}

void DriveAppFolder::send(const QByteArray& verb, const QUrl& url, const QByteArray& body, const QByteArray& contentType, Reply done,
                          bool retried)
{
    if (!m_tokens) {
        done(0, {}, tr("Not signed in with Google."));
        return;
    }
    QPointer<DriveAppFolder> self(this);
    m_tokens->accessToken([self, verb, url, body, contentType, done, retried](const QString& token, const QString& error) {
        if (!self) return;
        if (!error.isEmpty()) {
            done(0, {}, error);
            return;
        }
        QNetworkRequest req(url);
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        if (!contentType.isEmpty()) req.setRawHeader("Content-Type", contentType);
        req.setTransferTimeout(120000);
        QNetworkReply* reply = self->m_net->sendCustomRequest(req, verb, body);
        QObject::connect(reply, &QNetworkReply::finished, self, [self, reply, verb, url, body, contentType, done, retried] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = reply->readAll();
            if (status == 401 && !retried && self) {
                // The access token ran out early (or was revoked): once more with a new one.
                self->m_tokens->forget();
                self->send(verb, url, body, contentType, done, true);
                return;
            }
            if (status >= 200 && status < 300) done(status, data, QString());
            else done(status, data, driveError(status, data, reply->error() != QNetworkReply::NoError ? reply->errorString() : QString()));
        });
    });
}

void DriveAppFolder::list(std::function<void(const QList<DriveFile>& files, const QString& error)> done)
{
    listPage(QString(), {}, std::move(done));
}

void DriveAppFolder::listPage(const QString& pageToken, QList<DriveFile> soFar, std::function<void(const QList<DriveFile>&, const QString&)> done)
{
    QUrl url(Endpoints::current().drive.toString() + QStringLiteral("/files"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("spaces"), QStringLiteral("appDataFolder"));
    q.addQueryItem(QStringLiteral("fields"), QStringLiteral("nextPageToken,files(%1)").arg(kFields));
    q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("1000"));
    if (!pageToken.isEmpty()) q.addQueryItem(QStringLiteral("pageToken"), pageToken);
    url.setQuery(q);
    QPointer<DriveAppFolder> self(this);
    send("GET", url, {}, {}, [self, soFar, done](int, const QByteArray& body, const QString& error) mutable {
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        for (const QJsonValue& v : o.value(QStringLiteral("files")).toArray()) soFar << driveFileFrom(v.toObject());
        const QString next = o.value(QStringLiteral("nextPageToken")).toString();
        if (next.isEmpty() || !self) done(soFar, QString());
        else self->listPage(next, soFar, done);
    });
}

void DriveAppFolder::download(const QString& id, std::function<void(const QByteArray& data, const QString& error)> done)
{
    QUrl url(Endpoints::current().drive.toString() + QStringLiteral("/files/") + QString::fromLatin1(QUrl::toPercentEncoding(id)));
    url.setQuery(QStringLiteral("alt=media"));
    send("GET", url, {}, {}, [done](int, const QByteArray& body, const QString& error) { done(error.isEmpty() ? body : QByteArray(), error); });
}

void DriveAppFolder::upload(const QString& name, const QString& id, const QByteArray& data,
                            std::function<void(const DriveFile& file, const QString& error)> done)
{
    auto finished = [done](int, const QByteArray& body, const QString& error) {
        done(error.isEmpty() ? driveFileFrom(QJsonDocument::fromJson(body).object()) : DriveFile(), error);
    };
    const QString base = Endpoints::current().upload.toString() + QStringLiteral("/files");
    if (!id.isEmpty()) {
        // A new version of the same file: only its contents.
        QUrl url(base + QLatin1Char('/') + QString::fromLatin1(QUrl::toPercentEncoding(id)));
        url.setQuery(QStringLiteral("uploadType=media&fields=") + kFields);
        send("PATCH", url, data, "application/octet-stream", finished);
        return;
    }
    // A new file in the app's folder: its name and place, then its contents (one multipart request).
    const QByteArray boundary = "biblioglot-" + QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    const QByteArray meta = QJsonDocument(QJsonObject{{"name", name}, {"parents", QJsonArray{"appDataFolder"}}}).toJson(QJsonDocument::Compact);
    QByteArray body;
    body += "--" + boundary + "\r\nContent-Type: application/json; charset=UTF-8\r\n\r\n" + meta + "\r\n";
    body += "--" + boundary + "\r\nContent-Type: application/octet-stream\r\n\r\n" + data + "\r\n";
    body += "--" + boundary + "--\r\n";
    QUrl url(base);
    url.setQuery(QStringLiteral("uploadType=multipart&fields=") + kFields);
    send("POST", url, body, "multipart/related; boundary=" + boundary, finished);
}

void DriveAppFolder::remove(const QString& id, std::function<void(const QString& error)> done)
{
    const QUrl url(Endpoints::current().drive.toString() + QStringLiteral("/files/") + QString::fromLatin1(QUrl::toPercentEncoding(id)));
    send("DELETE", url, {}, {}, [done](int, const QByteArray&, const QString& error) { done(error); });
}

void DriveAppFolder::account(std::function<void(const QString& name, const QString& email, const QString& error)> done)
{
    QUrl url(Endpoints::current().drive.toString() + QStringLiteral("/about"));
    url.setQuery(QStringLiteral("fields=user(displayName,emailAddress)"));
    send("GET", url, {}, {}, [done](int, const QByteArray& body, const QString& error) {
        const QJsonObject user = QJsonDocument::fromJson(body).object().value(QStringLiteral("user")).toObject();
        done(user.value(QStringLiteral("displayName")).toString(), user.value(QStringLiteral("emailAddress")).toString(), error);
    });
}

}  // namespace core::google
