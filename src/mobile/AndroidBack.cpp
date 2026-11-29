#include "AndroidBack.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>

namespace {

const char* const kClass = "org/cincottash/freereader/BackHandler";
std::function<void()> g_onBack;

// A Back press, on Android's main thread: handled on the app's thread.
void jniOnBack(JNIEnv*, jclass)
{
    QMetaObject::invokeMethod(qApp, [] {
        if (g_onBack) g_onBack();
    }, Qt::QueuedConnection);
}

}  // namespace

void installAndroidBackHandler(std::function<void()> onBack)
{
    g_onBack = std::move(onBack);
    static bool done = false;
    if (done) return;
    done = true;
    QJniEnvironment env;
    const JNINativeMethod methods[] = {{"onBack", "()V", reinterpret_cast<void*>(jniOnBack)}};
    if (!env.registerNativeMethods(kClass, methods, 1)) {
        qWarning("Back button: BackHandler's native method couldn't be registered");
        return;
    }
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(kClass, "install", "(Landroid/app/Activity;)V", activity.object());
}

#else

void installAndroidBackHandler(std::function<void()>) {}

#endif
