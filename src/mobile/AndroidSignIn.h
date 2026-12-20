// Sign in with Google on the phone, for Sync: Google Play services (GoogleDriveAuth.java) gives the access token for
// the app's own folder in the user's Drive; the phone keeps no password and no refresh token (Play services does).
// Whether the user is signed in is kept in the key store, so Sync goes on after the app restarts.
#pragma once

#include "core/services/GoogleAccount.h"

#include <QDateTime>
#include <QList>
#include <QTimer>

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

    // A quiet request for a token (no screen) that Play services never answers ends after 30 s with an error, so the
    // syncs waiting for it end too and the next one asks again (one that never ended held every sync after it: the
    // owner's report, 2026-12-19). A sign-in with Google's screen waits for the user as long as it takes.
    static void setQuietTimeoutForTests(int ms) { s_quietTimeoutMs = ms; }
    // Tests (off Android): Play services gets the question and never answers.
    static void setNoAnswerForTests(bool on) { s_noAnswer = on; }

signals:
    void signInFinished(bool ok, const QString& error);

private:
    void ask(bool interactive);

    QTimer m_quietTimer;
    static inline int s_quietTimeoutMs = 30000;
    static inline bool s_noAnswer = false;
    QNetworkAccessManager* m_net;
    bool m_signedIn = false;
    bool m_interactive = false;
    bool m_asking = false;
    QString m_token;
    QDateTime m_got;
    QList<Done> m_waiting;
};
