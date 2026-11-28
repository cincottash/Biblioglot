// Sign in with Google on the phone, for Sync: Google Play services (GoogleDriveAuth.java) gives the access token for
// the app's own folder in the user's Drive; the phone keeps no password and no refresh token (Play services does).
// Whether the user is signed in is kept in the key store, so Sync goes on after the app restarts.
#pragma once

#include "core/services/GoogleAccount.h"

#include <QDateTime>
#include <QList>

class QNetworkAccessManager;

class AndroidSignIn : public core::google::AccessTokens {
    Q_OBJECT
public:
    explicit AndroidSignIn(QNetworkAccessManager* net, QObject* parent = nullptr);
    ~AndroidSignIn() override;

    bool signedIn() const override { return m_signedIn; }
    void accessToken(Done done) override;
    void forget() override { m_token.clear(); }

    // Google's consent screen when it's needed (the first time); signInFinished tells how it went.
    void signIn();
    bool isSigningIn() const { return m_interactive; }
    // Stops Sync here and takes the app's access back at Google.
    void signOut();

    // The name this phone has (Settings > About phone), else its model; empty off Android.
    static QString deviceName();

    // From the Java side (any thread): Google's answer.
    void answer(const QString& token, const QString& error, bool needsUser);

signals:
    void signInFinished(bool ok, const QString& error);

private:
    void ask(bool interactive);

    QNetworkAccessManager* m_net;
    bool m_signedIn = false;
    bool m_interactive = false;
    bool m_asking = false;
    QString m_token;
    QDateTime m_got;
    QList<Done> m_waiting;
};
