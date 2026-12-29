#include "GoogleDrive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTimer>
#include <QUrlQuery>

#include <memory>
#include <utility>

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

void DriveAppFolder::sendFull(const QByteArray& verb, const QUrl& url, const QByteArray& body, const Headers& headers, FullReply done,
                              bool retried)
{
    if (!m_tokens) {
        done(0, {}, tr("Not signed in with Google."), {});
        return;
    }
    if (m_cancelled) {
        done(0, {}, tr("Stopped."), {});
        return;
    }
    QPointer<DriveAppFolder> self(this);
    m_tokens->accessToken([self, verb, url, body, headers, done, retried](const QString& token, const QString& error) {
        if (!self) return;
        if (!error.isEmpty() || self->m_cancelled) {
            done(0, {}, error.isEmpty() ? tr("Stopped.") : error, {});
            return;
        }
        QNetworkRequest req(url);
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        for (const auto& [name, value] : headers) req.setRawHeader(name, value);
        req.setTransferTimeout(120000);   // nothing moving for 2 minutes
        QNetworkReply* reply = self->m_net->sendCustomRequest(req, verb, body);
        self->watch(reply);
        self->m_transfer = reply;
        QObject::connect(reply, &QNetworkReply::finished, self, [self, reply, verb, url, body, headers, done, retried] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();   // aborted: nothing to read
            if (self && self->m_cancelled) {
                done(0, {}, tr("Stopped."), {});
                return;
            }
            if (status == 401 && !retried && self) {
                self->m_tokens->forget();
                self->sendFull(verb, url, body, headers, done, true);
                return;
            }
            Headers answer;
            for (const auto& pair : reply->rawHeaderPairs()) answer << pair;
            if ((status >= 200 && status < 300) || status == 308) done(status, data, QString(), answer);
            else done(status, data, driveError(status, data, reply->error() != QNetworkReply::NoError ? reply->errorString() : QString()), answer);
        });
    });
}

namespace {

QByteArray header(const QList<QPair<QByteArray, QByteArray>>& headers, const QByteArray& name)
{
    for (const auto& [n, v] : headers)
        if (n.compare(name, Qt::CaseInsensitive) == 0) return v;
    return {};
}

}  // namespace

void DriveAppFolder::uploadFile(const QString& name, const QString& path, Progress progress,
                                std::function<void(const DriveFile& file, const QString& error)> done)
{
    m_cancelled = false;
    const qint64 total = QFileInfo(path).size();
    if (!QFileInfo(path).isFile()) {
        done({}, tr("The file isn't there any more: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    // 1. A session for the file (its name and place); Drive answers with the address its contents go to.
    QUrl url(Endpoints::current().upload.toString() + QStringLiteral("/files"));
    url.setQuery(QStringLiteral("uploadType=resumable&fields=") + kFields);
    const QByteArray meta = QJsonDocument(QJsonObject{{"name", name}, {"parents", QJsonArray{"appDataFolder"}}}).toJson(QJsonDocument::Compact);
    const Headers headers{{"Content-Type", "application/json; charset=UTF-8"},
                          {"X-Upload-Content-Type", "application/octet-stream"},
                          {"X-Upload-Content-Length", QByteArray::number(total)}};
    QPointer<DriveAppFolder> self(this);
    sendFull("POST", url, meta, headers, [self, path, total, progress, done](int, const QByteArray&, const QString& error, const Headers& answer) {
        if (!self) return;
        if (!error.isEmpty()) {
            done({}, error);
            return;
        }
        const QUrl session(QString::fromLatin1(header(answer, "Location")));
        if (!session.isValid() || session.isEmpty()) {
            done({}, tr("Google Drive didn't start the upload."));
            return;
        }
        // 2. The contents, a chunk at a time.
        self->putChunk(session, path, 0, total, progress, done);
    });
}

void DriveAppFolder::putChunk(const QUrl& session, const QString& path, qint64 offset, qint64 total, Progress progress,
                              std::function<void(const DriveFile&, const QString&)> done)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || !f.seek(offset)) {
        done({}, tr("The file couldn't be read: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const QByteArray chunk = f.read(qMin<qint64>(chunkSize(), total - offset));
    f.close();
    if (chunk.size() != qMin<qint64>(chunkSize(), total - offset)) {
        done({}, tr("The file changed while it was sent: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    const QByteArray range = total == 0 ? QByteArray("bytes */0")
                                        : "bytes " + QByteArray::number(offset) + '-' + QByteArray::number(offset + chunk.size() - 1) + '/' +
                                              QByteArray::number(total);
    QPointer<DriveAppFolder> self(this);
    sendFull("PUT", session, chunk, {{"Content-Range", range}, {"Content-Type", "application/octet-stream"}},
             [self, session, path, offset, total, progress, done, sent = qint64(chunk.size())](int status, const QByteArray& body,
                                                                                                  const QString& error, const Headers& answer) {
                 if (!self) return;
                 if (!error.isEmpty()) {
                     done({}, error);
                     return;
                 }
                 if (status == 308) {
                     // More, please: from where Drive says it has the file up to ("bytes=0-4194303").
                     const QByteArray has = header(answer, "Range");
                     const qint64 next = has.isEmpty() ? 0 : has.mid(has.indexOf('-') + 1).toLongLong() + 1;
                     if (progress) progress(next, total);
                     if (next <= offset && sent > 0) {
                         done({}, tr("Google Drive didn't take the file."));
                         return;
                     }
                     self->putChunk(session, path, next, total, progress, done);
                     return;
                 }
                 if (progress) progress(total, total);
                 done(driveFileFrom(QJsonDocument::fromJson(body).object()), QString());
             });
}

void DriveAppFolder::downloadFile(const QString& id, const QString& toPath, Progress progress, std::function<void(const QString& error)> done)
{
    m_cancelled = false;
    if (!m_tokens) {
        done(tr("Not signed in with Google."));
        return;
    }
    QUrl url(Endpoints::current().drive.toString() + QStringLiteral("/files/") + QString::fromLatin1(QUrl::toPercentEncoding(id)));
    url.setQuery(QStringLiteral("alt=media"));
    const QString part = toPath + QStringLiteral(".part");
    QDir().mkpath(QFileInfo(toPath).absolutePath());
    QPointer<DriveAppFolder> self(this);
    auto attempt = std::make_shared<std::function<void(bool)>>();
    *attempt = [self, url, part, toPath, progress, done, attempt](bool retried) {
        if (!self) return;
        self->m_tokens->accessToken([self, url, part, toPath, progress, done, attempt, retried](const QString& token, const QString& error) {
            if (!self) return;
            if (!error.isEmpty() || self->m_cancelled) {
                done(error.isEmpty() ? tr("Stopped.") : error);
                return;
            }
            auto file = std::make_shared<QFile>(part);
            if (!file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                done(tr("The book couldn't be saved in %1.").arg(QDir::toNativeSeparators(QFileInfo(toPath).absolutePath())));
                return;
            }
            QNetworkRequest req(url);
            req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
            req.setTransferTimeout(120000);
            QNetworkReply* reply = self->m_net->get(req);
            self->watch(reply);
            self->m_transfer = reply;
            auto writeFailed = std::make_shared<bool>(false);
            QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, file, writeFailed] {
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (status != 200) return;   // an error's text is read at the end
                const QByteArray data = reply->readAll();
                if (file->write(data) != data.size()) *writeFailed = true;
            });
            if (progress)
                QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [progress](qint64 got, qint64 total) { progress(got, total); });
            QObject::connect(reply, &QNetworkReply::finished, self, [self, reply, file, part, toPath, done, attempt, retried, writeFailed] {
                reply->deleteLater();
                const bool failedWrite = *writeFailed;
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const bool cut = reply->error() != QNetworkReply::NoError;
                QByteArray rest;
                if (status == 200 && !cut) {
                    rest = reply->readAll();
                    file->write(rest);
                }
                const QByteArray errorBody = status != 200 && reply->isOpen() ? reply->readAll() : QByteArray();
                const bool flushed = file->flush();
                file->close();
                if (self && self->m_cancelled) {
                    QFile::remove(part);
                    done(tr("Stopped."));
                    return;
                }
                if (status == 401 && !retried && self) {
                    QFile::remove(part);
                    self->m_tokens->forget();
                    (*attempt)(true);
                    return;
                }
                if (status != 200 || cut) {
                    QFile::remove(part);
                    done(driveError(status, errorBody, cut ? reply->errorString() : QString()));
                    return;
                }
                if (failedWrite || !flushed) {
                    QFile::remove(part);
                    done(tr("The book couldn't be saved (is the disk full?)."));
                    return;
                }
                QFile::remove(toPath);
                if (!QFile::rename(part, toPath)) {
                    QFile::remove(part);
                    done(tr("The book couldn't be saved as %1.").arg(QDir::toNativeSeparators(toPath)));
                    return;
                }
                done(QString());
            });
        });
    };
    (*attempt)(false);
}

void DriveAppFolder::watch(QNetworkReply* reply)
{
    // A timer of its own, started again whenever something moves: nothing for s_stallMs, and the request is aborted
    // (its `finished` then says so, as for any other failure).
    auto* stall = new QTimer(reply);
    stall->setSingleShot(true);
    stall->setInterval(s_stallMs);
    const auto moved = [stall] { stall->start(); };
    connect(reply, &QNetworkReply::uploadProgress, stall, moved);
    connect(reply, &QNetworkReply::downloadProgress, stall, moved);
    connect(reply, &QNetworkReply::readyRead, stall, moved);
    connect(stall, &QTimer::timeout, reply, [reply] {
        if (!reply->isFinished()) reply->abort();
    });
    stall->start();
    m_replies.removeAll(QPointer<QNetworkReply>());
    m_replies << reply;
}

void DriveAppFolder::dropConnections()
{
    const QList<QPointer<QNetworkReply>> replies = std::exchange(m_replies, {});
    for (const QPointer<QNetworkReply>& r : replies)
        if (r && !r->isFinished()) r->abort();
    if (m_net) m_net->clearConnectionCache();
}

void DriveAppFolder::forgetIdleConnections()
{
    for (const QPointer<QNetworkReply>& r : m_replies)
        if (r && !r->isFinished()) return;   // a book on its way: left alone
    if (m_net) m_net->clearConnectionCache();
}

void DriveAppFolder::cancelTransfer()
{
    m_cancelled = true;
    if (m_transfer) m_transfer->abort();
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
        self->watch(reply);
        QObject::connect(reply, &QNetworkReply::finished, self, [self, reply, verb, url, body, contentType, done, retried] {
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();   // aborted: nothing to read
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
