#include "GoogleAccount.h"

#include "Secrets.h"
#include "WebAccess.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>

namespace core::google {

namespace {

const QString kRefreshKey = QStringLiteral("google-refresh-token");
QString g_testId, g_testSecret;
bool g_testClient = false;

QUrl localBase()
{
    const QUrl u(qEnvironmentVariable("FREEREADER_GOOGLE_URL"));
    if (!u.isValid() || u.scheme() != QLatin1String("http")) return {};
    if (u.host() != QLatin1String("127.0.0.1") && u.host() != QLatin1String("localhost")) return {};
    return u;
}

// Random characters allowed in a PKCE verifier and a state (letters, digits, - . _ ~).
QString randomText(int length)
{
    static const char chars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";
    QString out;
    out.reserve(length);
    for (int i = 0; i < length; ++i) out += QLatin1Char(chars[QRandomGenerator::system()->bounded(int(sizeof chars) - 1)]);
    return out;
}

QString errorText(QNetworkReply* reply, const QByteArray& body)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    const QString description = o.value(QStringLiteral("error_description")).toString();
    if (!description.isEmpty()) return description;
    const QString error = o.value(QStringLiteral("error")).toString();
    if (!error.isEmpty()) return error;
    return reply->errorString();
}

QByteArray page(const QString& title, const QString& text)
{
    const QByteArray html = QStringLiteral("<!doctype html><html><head><meta charset=\"utf-8\"><title>Biblioglot</title>"
                                           "<style>body{font-family:system-ui,sans-serif;max-width:32em;margin:4em auto;padding:0 1em;"
                                           "line-height:1.5}</style></head><body><h1>%1</h1><p>%2</p></body></html>")
                                .arg(title.toHtmlEscaped(), text.toHtmlEscaped())
                                .toUtf8();
    return "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\nContent-Length: " +
           QByteArray::number(html.size()) + "\r\n\r\n" + html;
}

}  // namespace

Endpoints Endpoints::current()
{
    Endpoints e;
    const QUrl local = localBase();
    if (local.isValid()) {
        const QString b = local.toString(QUrl::StripTrailingSlash);
        e.auth = QUrl(b + QStringLiteral("/o/oauth2/v2/auth"));
        e.token = QUrl(b + QStringLiteral("/token"));
        e.revoke = QUrl(b + QStringLiteral("/revoke"));
        e.drive = QUrl(b + QStringLiteral("/drive/v3"));
        e.upload = QUrl(b + QStringLiteral("/upload/drive/v3"));
        return e;
    }
    e.auth = QUrl(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
    e.token = QUrl(QStringLiteral("https://oauth2.googleapis.com/token"));
    e.revoke = QUrl(QStringLiteral("https://oauth2.googleapis.com/revoke"));
    e.drive = QUrl(QStringLiteral("https://www.googleapis.com/drive/v3"));
    e.upload = QUrl(QStringLiteral("https://www.googleapis.com/upload/drive/v3"));
    return e;
}

QString clientId()
{
    if (g_testClient) return g_testId;
#ifdef BIBLIOGLOT_GOOGLE_CLIENT_ID
    return QStringLiteral(BIBLIOGLOT_GOOGLE_CLIENT_ID);
#else
    return {};
#endif
}

QString clientSecret()
{
    if (g_testClient) return g_testSecret;
#ifdef BIBLIOGLOT_GOOGLE_CLIENT_SECRET
    return QStringLiteral(BIBLIOGLOT_GOOGLE_CLIENT_SECRET);
#else
    return {};
#endif
}

bool isConfigured() { return !clientId().isEmpty(); }

void setClientForTests(const QString& id, const QString& secret)
{
    g_testClient = true;
    g_testId = id;
    g_testSecret = secret;
}

QNetworkRequest googleRequest(const QUrl& url)
{
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    return req;
}

DesktopSignIn::DesktopSignIn(WebAccess* web, QObject* parent) : AccessTokens(parent), m_web(web)
{
    m_refresh = secrets::read(kRefreshKey);
}

DesktopSignIn::~DesktopSignIn()
{
    // Whoever is waiting for a token hears that there won't be one.
    const QList<Done> waiting = std::exchange(m_waiting, {});
    for (const Done& d : waiting) d(QString(), tr("The app is closing."));
}

void DesktopSignIn::signIn(const std::function<void(const QUrl&)>& openBrowser)
{
    cancelSignIn();
    if (!isConfigured()) {
        emit signInFinished(false, tr("This copy of the app was built without Google sign-in."));
        return;
    }
    m_server = new QTcpServer(this);
    if (!m_server->listen(QHostAddress::LocalHost, 0)) {
        const QString e = m_server->errorString();
        finishSignIn(false, tr("The sign-in can't start on this computer: %1").arg(e));
        return;
    }
    m_redirect = QStringLiteral("http://127.0.0.1:%1").arg(m_server->serverPort());
    m_verifier = randomText(64);
    m_state = randomText(24);
    const QByteArray challenge = QCryptographicHash::hash(m_verifier.toLatin1(), QCryptographicHash::Sha256)
                                     .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    QUrl url = Endpoints::current().auth;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("client_id"), clientId());
    q.addQueryItem(QStringLiteral("redirect_uri"), m_redirect);
    q.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
    q.addQueryItem(QStringLiteral("scope"), kScope);
    q.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(challenge));
    q.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
    q.addQueryItem(QStringLiteral("state"), m_state);
    q.addQueryItem(QStringLiteral("access_type"), QStringLiteral("offline"));   // a refresh token: no daily sign-in
    q.addQueryItem(QStringLiteral("prompt"), QStringLiteral("consent"));
    url.setQuery(q);
    connect(m_server, &QTcpServer::newConnection, this, &DesktopSignIn::onConnection);
    QPointer<QTcpServer> server = m_server;
    QTimer::singleShot(5 * 60 * 1000, this, [this, server] {
        if (server && server == m_server) finishSignIn(false, tr("No answer from the browser within 5 minutes."));
    });
    openBrowser(url);
}

void DesktopSignIn::cancelSignIn()
{
    if (!m_server) return;
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
}

void DesktopSignIn::onConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket* socket = m_server->nextPendingConnection();
        auto buffer = std::make_shared<QByteArray>();
        connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
            *buffer += socket->readAll();
            if (buffer->contains("\r\n\r\n")) answerBrowser(socket, *buffer);
            else if (buffer->size() > 16384) socket->abort();
        });
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void DesktopSignIn::answerBrowser(QTcpSocket* socket, const QByteArray& request)
{
    // "GET /?state=...&code=... HTTP/1.1": anything else (a browser asking for its icon) gets a plain page.
    const QList<QByteArray> line = request.left(request.indexOf("\r\n")).split(' ');
    const QUrl url(QStringLiteral("http://127.0.0.1") + QString::fromLatin1(line.value(1)));
    const QUrlQuery q(url);
    const QString code = q.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded);
    const QString error = q.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
    const bool ours = q.queryItemValue(QStringLiteral("state")) == m_state;
    if (url.path() != QLatin1String("/") || (!ours && code.isEmpty() && error.isEmpty())) {
        socket->write("HTTP/1.1 404 Not Found\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
        socket->disconnectFromHost();
        return;
    }
    if (!ours) {
        socket->write(page(tr("Sign-in failed"), tr("This answer wasn't for this sign-in. Try again from Biblioglot.")));
        socket->disconnectFromHost();
        return;
    }
    if (!error.isEmpty() || code.isEmpty()) {
        socket->write(page(tr("Not signed in"), tr("Google sign-in was cancelled. You can close this tab.")));
        socket->disconnectFromHost();
        finishSignIn(false, error == QLatin1String("access_denied") ? tr("Sign-in was cancelled.") : tr("Google said: %1").arg(error));
        return;
    }
    socket->write(page(tr("Signed in"), tr("Biblioglot can sync now. You can close this tab and go back to the app.")));
    socket->disconnectFromHost();
    cancelSignIn();   // no more answers needed; the code is exchanged next
    exchange(code);
}

void DesktopSignIn::exchange(const QString& code)
{
    QNetworkRequest req = googleRequest(Endpoints::current().token);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("code"), code);
    form.addQueryItem(QStringLiteral("client_id"), clientId());
    form.addQueryItem(QStringLiteral("client_secret"), clientSecret());
    form.addQueryItem(QStringLiteral("redirect_uri"), m_redirect);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
    form.addQueryItem(QStringLiteral("code_verifier"), m_verifier);
    QNetworkReply* reply = m_web->net()->post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        const QByteArray body = reply->readAll();
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (reply->error() != QNetworkReply::NoError || o.value(QStringLiteral("refresh_token")).toString().isEmpty()) {
            finishSignIn(false, tr("Google didn't finish the sign-in: %1").arg(errorText(reply, body)));
            return;
        }
        setTokens(o);
        finishSignIn(true, QString());
    });
}

void DesktopSignIn::setTokens(const QJsonObject& o)
{
    const QString refresh = o.value(QStringLiteral("refresh_token")).toString();
    if (!refresh.isEmpty() && refresh != m_refresh) {
        const bool was = signedIn();
        m_refresh = refresh;
        secrets::write(kRefreshKey, refresh);
        if (!was) emit signedInChanged();
    }
    m_access = o.value(QStringLiteral("access_token")).toString();
    m_expires = QDateTime::currentDateTimeUtc().addSecs(qMax(60, o.value(QStringLiteral("expires_in")).toInt(3600)));
}

void DesktopSignIn::finishSignIn(bool ok, const QString& error)
{
    cancelSignIn();
    emit signInFinished(ok, error);
}

void DesktopSignIn::accessToken(Done done)
{
    if (!m_access.isEmpty() && m_expires > QDateTime::currentDateTimeUtc().addSecs(60)) {
        done(m_access, QString());
        return;
    }
    if (!signedIn()) {
        done(QString(), tr("Not signed in with Google."));
        return;
    }
    m_waiting << std::move(done);
    refresh();
}

void DesktopSignIn::refresh()
{
    if (m_refreshing) return;
    m_refreshing = true;
    QNetworkRequest req = googleRequest(Endpoints::current().token);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), clientId());
    form.addQueryItem(QStringLiteral("client_secret"), clientSecret());
    form.addQueryItem(QStringLiteral("refresh_token"), m_refresh);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
    // Never waiting for good: everything asking for a token waits for this one renewal.
    req.setTransferTimeout(s_renewTimeoutMs);
    QNetworkReply* reply = m_web->net()->post(req, form.toString(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_refreshing = false;
        const QByteArray body = reply->readAll();
        const QJsonObject o = QJsonDocument::fromJson(body).object();
        QString error;
        if (reply->error() == QNetworkReply::NoError && !o.value(QStringLiteral("access_token")).toString().isEmpty()) {
            setTokens(o);
        } else if (o.value(QStringLiteral("error")).toString() == QLatin1String("invalid_grant")) {
            // The access was taken away (in the Google account's settings) or ran out: signed out here too.
            m_refresh.clear();
            m_access.clear();
            secrets::remove(kRefreshKey);
            emit signedInChanged();
            error = tr("Google sign-in ended: sign in again in Settings.");
        } else if (reply->error() == QNetworkReply::OperationCanceledError || reply->error() == QNetworkReply::TimeoutError) {
            error = tr("Google didn't answer in time: syncing again later.");
        } else {
            error = tr("Google couldn't be reached: %1").arg(errorText(reply, body));
        }
        const QList<Done> waiting = std::exchange(m_waiting, {});
        for (const Done& d : waiting) d(error.isEmpty() ? m_access : QString(), error);
    });
}

void DesktopSignIn::signOut()
{
    cancelSignIn();
    if (!m_refresh.isEmpty()) {
        // Revoked at Google too (fire and forget: signed out here either way).
        QNetworkRequest req = googleRequest(Endpoints::current().revoke);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        QNetworkReply* reply = m_web->net()->post(req, QByteArray("token=") + QUrl::toPercentEncoding(m_refresh));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
    const bool was = signedIn();
    m_refresh.clear();
    m_access.clear();
    secrets::remove(kRefreshKey);
    if (was) emit signedInChanged();
}

}  // namespace core::google
