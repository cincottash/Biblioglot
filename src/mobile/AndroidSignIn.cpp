#include "AndroidSignIn.h"

#include "core/services/Secrets.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QUrl>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/private/qandroidextras_p.h>
#endif

namespace {

const QString kSignedInKey = QStringLiteral("google-android-signed-in");
QPointer<AndroidSignIn> g_instance;

#ifdef Q_OS_ANDROID
const char* const kClass = "org/cincottash/freereader/GoogleDriveAuth";
constexpr int kRequest = 7311;   // GoogleDriveAuth.REQUEST

void jniOnToken(JNIEnv* env, jclass, jstring token, jstring error, jboolean needsUser)
{
    auto text = [env](jstring s) {
        if (!s) return QString();
        const char* chars = env->GetStringUTFChars(s, nullptr);
        const QString out = QString::fromUtf8(chars);
        env->ReleaseStringUTFChars(s, chars);
        return out;
    };
    const QString t = text(token), e = text(error);
    const bool needs = needsUser;
    // Play services answers on Android's main thread: the answer goes to the app's own thread.
    if (g_instance) QMetaObject::invokeMethod(g_instance, [t, e, needs] {
        if (g_instance) g_instance->answer(t, e, needs);
    }, Qt::QueuedConnection);
}

// Google's consent screen closed: its result goes back to the Java side, which reads the token from it.
class ConsentResult : public QtAndroidPrivate::ActivityResultListener {
public:
    bool handleActivityResult(jint requestCode, jint resultCode, jobject data) override
    {
        if (requestCode != kRequest) return false;
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        QJniObject::callStaticMethod<void>(kClass, "handleResult", "(Landroid/app/Activity;ILandroid/content/Intent;)V", activity.object(),
                                           resultCode, data);
        return true;
    }
};
ConsentResult* g_listener = nullptr;
#endif

}  // namespace

AndroidSignIn::AndroidSignIn(QNetworkAccessManager* net, QObject* parent) : core::google::AccessTokens(parent), m_net(net)
{
    g_instance = this;
    m_signedIn = core::secrets::read(kSignedInKey) == QLatin1String("1");
    m_quietTimer.setSingleShot(true);
    connect(&m_quietTimer, &QTimer::timeout, this, [this] {
        if (m_asking && !m_interactive) answer(QString(), QStringLiteral("no-answer"), false);
    });
#ifdef Q_OS_ANDROID
    static bool registered = false;
    if (!registered) {
        QJniEnvironment env;
        const JNINativeMethod methods[] = {{"onToken", "(Ljava/lang/String;Ljava/lang/String;Z)V", reinterpret_cast<void*>(jniOnToken)}};
        registered = env.registerNativeMethods(kClass, methods, 1);
        g_listener = new ConsentResult;
        QtAndroidPrivate::registerActivityResultListener(g_listener);
    }
#endif
}

AndroidSignIn::~AndroidSignIn()
{
    const QList<Done> waiting = std::exchange(m_waiting, {});
    for (const Done& d : waiting) d(QString(), tr("The app is closing."));
}

QString AndroidSignIn::deviceName()
{
#ifdef Q_OS_ANDROID
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    const QJniObject name = QJniObject::callStaticObjectMethod(kClass, "deviceName", "(Landroid/app/Activity;)Ljava/lang/String;", activity.object());
    return name.isValid() ? name.toString() : QString();
#else
    return {};
#endif
}

void AndroidSignIn::ask(bool interactive)
{
    if (m_asking && !interactive) return;   // one quiet request at a time; the answer goes to all waiting
    m_asking = true;
    m_interactive = m_interactive || interactive;
    if (m_interactive) m_quietTimer.stop();   // the user's own time
    else m_quietTimer.start(s_quietTimeoutMs);
    if (s_noAnswer) return;
#ifdef Q_OS_ANDROID
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([interactive] {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        QJniObject::callStaticMethod<void>(kClass, "authorize", "(Landroid/app/Activity;Z)V", activity.object(), jboolean(interactive));
    });
#else
    QMetaObject::invokeMethod(this, [this] { answer(QString(), tr("Google sign-in needs the phone's Google Play services."), false); },
                              Qt::QueuedConnection);
#endif
}

void AndroidSignIn::answer(const QString& token, const QString& error, bool needsUser)
{
    const bool wasInteractive = m_interactive;
    m_asking = false;
    m_interactive = false;
    m_quietTimer.stop();
    QString why;
    if (!token.isEmpty()) {
        m_token = token;
        m_got = QDateTime::currentDateTimeUtc();
        if (!m_signedIn) {
            m_signedIn = true;
            core::secrets::write(kSignedInKey, QStringLiteral("1"));
            emit signedInChanged();
        }
    } else if (needsUser) {
        why = tr("Google wants you to sign in again: Settings > Sync.");
    } else if (error == QLatin1String("no-answer")) {
        why = tr("Google Play services didn't answer in time: syncing again later.");
    } else if (error == QLatin1String("cancelled")) {
        why = tr("Sign-in was cancelled.");
    } else if (error == QLatin1String("developer-error")) {
        // Google's DEVELOPER_ERROR (10): this copy of the app isn't one Google knows (its package or signing key isn't
        // registered for Biblioglot's sign-in). It showed as "cancelled" before (the owner's report, 2026-11-29).
        why = tr("Google doesn't recognize this copy of the app (error 10: its signing key isn't registered for Biblioglot's "
                 "sign-in). Please report this; nothing is wrong with your account.");
    } else {
        why = tr("Google sign-in didn't finish: %1").arg(error);
    }
    if (wasInteractive) emit signInFinished(!token.isEmpty(), why);
    const QList<Done> waiting = std::exchange(m_waiting, {});
    for (const Done& d : waiting) d(token, why);
}

void AndroidSignIn::accessToken(Done done)
{
    // Google's access tokens last an hour: one is used for 45 minutes, then a new one is asked for (at once, from
    // Play services, with no screen unless Google needs the user).
    if (!m_token.isEmpty() && m_got.secsTo(QDateTime::currentDateTimeUtc()) < 45 * 60) {
        done(m_token, QString());
        return;
    }
    if (!m_signedIn) {
        done(QString(), tr("Not signed in with Google."));
        return;
    }
    m_waiting << std::move(done);
    ask(false);
}

void AndroidSignIn::signIn() { ask(true); }

void AndroidSignIn::signOut()
{
    if (!m_token.isEmpty() && m_net) {
        // The access taken back at Google too (an access token's revocation ends the whole grant).
        QNetworkRequest req(core::google::Endpoints::current().revoke);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        QNetworkReply* reply = m_net->post(req, QByteArray("token=") + QUrl::toPercentEncoding(m_token));
        connect(reply, &QNetworkReply::finished, reply, &QObject::deleteLater);
    }
    m_token.clear();
    const bool was = m_signedIn;
    m_signedIn = false;
    core::secrets::remove(kSignedInKey);
    if (was) emit signedInChanged();
}
