#include "AndroidSystem.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#include <QScreen>

#include <cmath>
#endif

namespace android_system {

#ifdef Q_OS_ANDROID

namespace {

QJniObject decorView()
{
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) return {};
    const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
    if (!window.isValid()) return {};
    return window.callObjectMethod("getDecorView", "()Landroid/view/View;");
}

}  // namespace

// WindowInsets.Type and the insets controller are Android 11 (API 30) and later; before that apps aren't drawn
// under the system bars anyway, and the bars keep Android's own colors.
static bool hasInsetsApi() { return QNativeInterface::QAndroidApplication::sdkVersion() >= 30; }

void requestSystemBarInsets(QObject* context, std::function<void(QMargins)> done)
{
    if (!hasInsetsApi()) return;
    // Android's views are read on its own main thread, and the answer comes back to Qt's thread later. Never waited
    // for: Android's thread may itself be waiting for Qt's (accessibility asks Qt about the screen), and the two
    // waiting for each other froze the app ("isn't responding", found on the emulator, 2026-11-30).
    QPointer<QObject> ctx(context);
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([ctx, done] {
        QMargins m;
        const QJniObject decor = decorView();
        if (!decor.isValid()) return;
        const QJniObject insets = decor.callObjectMethod("getRootWindowInsets", "()Landroid/view/WindowInsets;");
        if (!insets.isValid()) return;
        const jint types = QJniObject::callStaticMethod<jint>("android/view/WindowInsets$Type", "systemBars", "()I") |
                           QJniObject::callStaticMethod<jint>("android/view/WindowInsets$Type", "displayCutout", "()I");
        const QJniObject in = insets.callObjectMethod("getInsets", "(I)Landroid/graphics/Insets;", types);
        if (!in.isValid()) return;
        m = QMargins(in.getField<jint>("left"), in.getField<jint>("top"), in.getField<jint>("right"), in.getField<jint>("bottom"));
        if (!ctx) return;
        QMetaObject::invokeMethod(ctx.data(), [ctx, done, m] {
            if (!ctx) return;
            // Android gives physical pixels; the interface works in device-independent ones.
            const qreal dpr = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->devicePixelRatio() : 1.0;
            auto dip = [dpr](int px) { return int(std::ceil(px / dpr)); };
            done(QMargins(dip(m.left()), dip(m.top()), dip(m.right()), dip(m.bottom())));
        }, Qt::QueuedConnection);
    });
}

void hideStartBackground() { QNativeInterface::QAndroidApplication::hideSplashScreen(120); }

void setLightSystemBars(bool light)
{
    if (!hasInsetsApi()) return;
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([light] {
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        const QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid()) return;
        const QJniObject controller = window.callObjectMethod("getInsetsController", "()Landroid/view/WindowInsetsController;");
        if (!controller.isValid()) return;
        // APPEARANCE_LIGHT_STATUS_BARS (8) | APPEARANCE_LIGHT_NAVIGATION_BARS (16): dark icons for a light background.
        const jint both = 8 | 16;
        controller.callMethod<void>("setSystemBarsAppearance", "(II)V", light ? both : 0, both);
    });
}

double fontScale()
{
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) return 1;
    const QJniObject resources = context.callObjectMethod("getResources", "()Landroid/content/res/Resources;");
    if (!resources.isValid()) return 1;
    const QJniObject configuration = resources.callObjectMethod("getConfiguration", "()Landroid/content/res/Configuration;");
    return configuration.isValid() ? double(configuration.getField<jfloat>("fontScale")) : 1;
}

bool shareText(const QString& chooserTitle, const QString& subject, const QString& text, const QString& mimeType)
{
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) return false;
    // Started on Android's thread and not waited for (the two threads waiting for each other freeze the app).
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([activity, chooserTitle, subject, text, mimeType] {
        // new Intent(ACTION_SEND) with the subject and text, offered through the chooser.
        QJniObject send("android/content/Intent", "(Ljava/lang/String;)V", QJniObject::fromString(QStringLiteral("android.intent.action.SEND")).object<jstring>());
        if (!send.isValid()) return;
        send.callObjectMethod("setType", "(Ljava/lang/String;)Landroid/content/Intent;", QJniObject::fromString(mimeType).object<jstring>());
        send.callObjectMethod("putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;",
                              QJniObject::fromString(QStringLiteral("android.intent.extra.SUBJECT")).object<jstring>(),
                              QJniObject::fromString(subject).object<jstring>());
        send.callObjectMethod("putExtra", "(Ljava/lang/String;Ljava/lang/String;)Landroid/content/Intent;",
                              QJniObject::fromString(QStringLiteral("android.intent.extra.TEXT")).object<jstring>(),
                              QJniObject::fromString(text).object<jstring>());
        const QJniObject chooser = QJniObject::callStaticObjectMethod(
            "android/content/Intent", "createChooser", "(Landroid/content/Intent;Ljava/lang/CharSequence;)Landroid/content/Intent;", send.object(),
            QJniObject::fromString(chooserTitle).object<jstring>());
        if (!chooser.isValid()) return;
        activity.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", chooser.object());
        QJniEnvironment env;
        env.checkAndClearExceptions();
    });
    return true;
}

#elif !defined(Q_OS_IOS)

void requestSystemBarInsets(QObject*, std::function<void(QMargins)>) {}
void setLightSystemBars(bool) {}
double fontScale() { return 1; }
bool shareText(const QString&, const QString&, const QString&, const QString&) { return false; }

#endif

}  // namespace android_system
