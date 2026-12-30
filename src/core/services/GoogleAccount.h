// Signing in with Google, for Sync: access to the app's own hidden folder in the user's Google Drive (the scope
// drive.appdata: nothing else in their Drive), never their password.
// - AccessTokens: what the Drive calls need, a short-lived access token; each platform gets it its own way.
// - DesktopSignIn (Windows, Linux): Google's sign-in page in the browser, back to the app on a port of this computer
//   (127.0.0.1) with PKCE, the flow Google sets out for installed apps. The refresh token is kept in the system's
//   key store, like the Gemini key; access tokens only in memory.
// The phone gets its tokens from Google Play services instead (src/mobile).
#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <functional>

class QNetworkRequest;
class QTcpServer;
class QTcpSocket;

namespace core {
class WebAccess;
}

namespace core::google {

inline const QString kScope = QStringLiteral("https://www.googleapis.com/auth/drive.appdata");

// Google's addresses. Tests point all of them at a fake server on this computer (FREEREADER_GOOGLE_URL; only a
// 127.0.0.1 or localhost address is taken).
struct Endpoints {
    QUrl auth, token, revoke, drive, upload;
    static Endpoints current();
};

// A request to Google's sign-in or Drive: over HTTP/1.1, one connection per request at a time (a sync asks one thing
// after the other, so HTTP/2 gains nothing here). Qt's network thread hung again and again on HTTP/2 connections to
// Google that had been left alone between two syncs (Qt 6.12, the owner's computer, 2026-12-29).
QNetworkRequest googleRequest(const QUrl& url);

// The app's sign-in client (Google Cloud: Biblioglot's Desktop client), built in from the release workflow's secrets;
// empty in a build made without them (Sync then says so). Tests set their own.
QString clientId();
QString clientSecret();
bool isConfigured();
void setClientForTests(const QString& id, const QString& secret);

class AccessTokens : public QObject {
    Q_OBJECT
public:
    using Done = std::function<void(const QString& token, const QString& error)>;
    using QObject::QObject;
    virtual bool signedIn() const = 0;
    // A token that is good for at least another minute (refreshed when needed). `error` when there is none.
    virtual void accessToken(Done done) = 0;
    // The token was refused (Drive answered 401): the next accessToken() gets a new one.
    virtual void forget() = 0;

signals:
    void signedInChanged();
};

class DesktopSignIn : public AccessTokens {
    Q_OBJECT
public:
    // `web`: the same as Drive's, so a renewal that hangs is given up together with the sync that waits for it.
    DesktopSignIn(WebAccess* web, QObject* parent = nullptr);
    ~DesktopSignIn() override;

    bool signedIn() const override { return !m_refresh.isEmpty(); }
    void accessToken(Done done) override;
    void forget() override { m_access.clear(); }

    // Opens Google's sign-in page (through `openBrowser`) and waits for the answer, for 5 minutes at most:
    // signInFinished reports how it went.
    void signIn(const std::function<void(const QUrl&)>& openBrowser);
    void cancelSignIn();
    bool isSigningIn() const { return m_server != nullptr; }
    // Signs out: the access is revoked at Google and the refresh token is forgotten here.
    void signOut();
    // How long a token renewal may wait for Google (30 s): a renewal that never got an answer (a line that stalled
    // after the PC slept) held every sync and book upload after it, "Syncing…" for good (the owner's report,
    // 2026-12-19).
    static void setRenewTimeoutForTests(int ms) { s_renewTimeoutMs = ms; }

signals:
    void signInFinished(bool ok, const QString& error);

private:
    void onConnection();
    void answerBrowser(QTcpSocket* socket, const QByteArray& request);
    void finishSignIn(bool ok, const QString& error);
    void exchange(const QString& code);
    void refresh();
    void setTokens(const QJsonObject& reply);

    WebAccess* m_web;
    QString m_refresh, m_access;
    QDateTime m_expires;
    QTcpServer* m_server = nullptr;
    QString m_verifier, m_state, m_redirect;
    QList<Done> m_waiting;
    bool m_refreshing = false;
    static inline int s_renewTimeoutMs = 30000;
};

}  // namespace core::google
