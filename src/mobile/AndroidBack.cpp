#include "AndroidBack.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QGuiApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QWindow>
#include <qpa/qwindowsysteminterface.h>

namespace {

const char* const kClass = "org/cincottash/freereader/BackHandler";

// A Back press, on Android's main thread: on the app's thread, the Back key pressed and released in the window, as
// Qt delivers it from older Android versions. A sheet or menu takes it first; else the window's onClosing goes back a
// screen (or, on the library, lets the app close).
void jniOnBack(JNIEnv*, jclass)
{
    QMetaObject::invokeMethod(qApp, [] {
        QWindow* w = QGuiApplication::focusWindow();
        if (!w && !QGuiApplication::topLevelWindows().isEmpty()) w = QGuiApplication::topLevelWindows().first();
        if (!w) return;
        QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(w, QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier);
        QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(w, QEvent::KeyRelease, Qt::Key_Back, Qt::NoModifier);
    }, Qt::QueuedConnection);
}

}  // namespace

void installAndroidBackHandler()
{
    static bool done = false;
    if (done) return;
    done = true;
    QJniEnvironment env;
    const JNINativeMethod methods[] = {{"onBack", "()V", reinterpret_cast<void*>(jniOnBack)}};
    if (!env.registerNativeMethods(kClass, methods, 1)) return;
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    QJniObject::callStaticMethod<void>(kClass, "install", "(Landroid/app/Activity;)V", activity.object());
}

#else

void installAndroidBackHandler() {}

#endif
