#include "AndroidBack.h"

// Q_OS_ANDROID comes from Qt's headers: one must come before the #ifdef below. Without it (until 2026-11-30) the
// Android build compiled the empty version at the bottom, the handler was never installed, and Back closed the app
// on Android 13 and later (found on the emulator: the owner's "it's closing the app still").
#include <QtGlobal>

#if defined(__ANDROID__) && !defined(Q_OS_ANDROID)
#error "Q_OS_ANDROID isn't defined on Android: a Qt header is missing above"
#endif

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QKeyEvent>

namespace {

const char* const kClass = "org/cincottash/freereader/BackHandler";
std::function<void()> g_onBack;
bool g_passing = false;   // handling a press: the key it gives an open sheet or menu is ours

// Android 16 gives a Back key (a hardware keyboard's) to the handler and to Qt as well: one press went back twice, and
// closed the app from the library (found on the emulator, 2026-12-28; the gesture and the button on the screen come
// only once). Where the handler is, Qt's own copy goes nowhere.
class OwnBackKey : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject*, QEvent* e) override
    {
        if (g_passing || (e->type() != QEvent::KeyPress && e->type() != QEvent::KeyRelease)) return false;
        if (static_cast<QKeyEvent*>(e)->key() != Qt::Key_Back) return false;
        e->accept();   // else Qt closes the window on the release
        return true;
    }
};

// A Back press, on Android's main thread: handled on the app's thread.
void jniOnBack(JNIEnv*, jclass)
{
    QMetaObject::invokeMethod(qApp, [] {
        g_passing = true;
        if (g_onBack) g_onBack();
        g_passing = false;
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
    if (env.checkAndClearExceptions()) qWarning("Back button: BackHandler.install failed");
    else qInfo("Back button: BackHandler installed");
    if (QNativeInterface::QAndroidApplication::sdkVersion() >= 33) qApp->installEventFilter(new OwnBackKey(qApp));   // before: Qt's key is the only one
}

#else

void installAndroidBackHandler(std::function<void()>) {}

#endif
