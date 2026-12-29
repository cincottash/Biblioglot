#include "PhoneSound.h"

// Q_OS_ANDROID comes from Qt's headers (AndroidBack.cpp tells the story).
#include <QtGlobal>

#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QTimeZone>

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QPointer>
#endif

namespace phone_sound {

#ifdef Q_OS_ANDROID

namespace {

constexpr const char* kPlayer = "org/cincottash/freereader/SoundPlayer";
constexpr const char* kFolder = "org/cincottash/freereader/SoundFolder";

std::function<void(const QString&, qint64)> g_asked;

QJniObject context() { return QNativeInterface::QAndroidApplication::context(); }

// Android's player. What it says comes from Android's own thread and is taken in on the app's.
class AndroidEngine : public AudiobookPlayer::Engine {
public:
    explicit AndroidEngine(QObject* parent) : Engine(parent) { s_now = this; }

    void load(const QString& file, qint64 fromMs) override
    {
        ++m_number;
        m_file = file;
        m_at = fromMs;
        m_sinceSeek.start();
        const QJniObject c = context();
        QJniObject::callStaticMethod<void>(kPlayer, "load", "(Landroid/content/Context;ILjava/lang/String;J)V", c.object(), jint(m_number),
                                           QJniObject::fromString(file).object<jstring>(), jlong(fromMs));
    }
    void play() override { QJniObject::callStaticMethod<void>(kPlayer, "play", "()V"); }
    void pause() override { QJniObject::callStaticMethod<void>(kPlayer, "pause", "()V"); }
    void seek(qint64 ms) override
    {
        m_at = ms;
        m_sinceSeek.start();
        QJniObject::callStaticMethod<void>(kPlayer, "seek", "(J)V", jlong(ms));
    }
    void setSpeed(double speed) override { QJniObject::callStaticMethod<void>(kPlayer, "setSpeed", "(F)V", jfloat(speed)); }
    void setVolume(double volume) override { QJniObject::callStaticMethod<void>(kPlayer, "setVolume", "(F)V", jfloat(volume)); }
    qint64 position() const override { return m_at; }

    void ready(int number, qint64 length)
    {
        if (number == m_number && length > 0 && onLength) onLength(length);
    }
    void place(int number, qint64 ms)
    {
        if (number != m_number) return;
        // Said just before a jump: the place before it.
        if (m_sinceSeek.elapsed() < 600 && qAbs(ms - m_at) > 1500) return;
        m_at = ms;
        if (onMoved) onMoved();
    }
    void over(int number)
    {
        if (number == m_number && onEnd) onEnd();
    }
    void problem(int number, const QString& what)
    {
        if (number != m_number || !onError) return;
        const QString kind = QFileInfo(m_file).suffix().toUpper();
        if (what == QLatin1String("missing")) onError(AudiobookPlayer::tr("The audiobook's folder isn't there."));
        else onError(kind.isEmpty() || kind.size() > 5 ? AudiobookPlayer::tr("This file can't be played.")
                                                       : AudiobookPlayer::tr("This phone can't play this %1 file.").arg(kind));
    }

    static inline QPointer<AndroidEngine> s_now;

private:
    int m_number = 0;
    QString m_file;
    qint64 m_at = 0;
    QElapsedTimer m_sinceSeek;
};

void onApp(std::function<void(AndroidEngine*)> what)
{
    QMetaObject::invokeMethod(qApp, [what] {
        if (AndroidEngine::s_now) what(AndroidEngine::s_now);
    }, Qt::QueuedConnection);
}

void jniReady(JNIEnv*, jclass, jint number, jlong length) { onApp([number, length](AndroidEngine* e) { e->ready(number, length); }); }
void jniPlace(JNIEnv*, jclass, jint number, jlong ms) { onApp([number, ms](AndroidEngine* e) { e->place(number, ms); }); }
void jniOver(JNIEnv*, jclass, jint number) { onApp([number](AndroidEngine* e) { e->over(number); }); }
void jniProblem(JNIEnv*, jclass, jint number, jstring what)
{
    const QString w = QJniObject(what).toString();
    onApp([number, w](AndroidEngine* e) { e->problem(number, w); });
}
void jniAsked(JNIEnv*, jclass, jstring what, jlong ms)
{
    const QString w = QJniObject(what).toString();
    QMetaObject::invokeMethod(qApp, [w, ms] {
        if (g_asked) g_asked(w, ms);
    }, Qt::QueuedConnection);
}

void registerNatives()
{
    static bool done = false;
    if (done) return;
    done = true;
    QJniEnvironment env;
    const JNINativeMethod methods[] = {{"onReady", "(IJ)V", reinterpret_cast<void*>(jniReady)},
                                       {"onPlace", "(IJ)V", reinterpret_cast<void*>(jniPlace)},
                                       {"onOver", "(I)V", reinterpret_cast<void*>(jniOver)},
                                       {"onProblem", "(ILjava/lang/String;)V", reinterpret_cast<void*>(jniProblem)},
                                       {"onAsked", "(Ljava/lang/String;J)V", reinterpret_cast<void*>(jniAsked)}};
    if (!env.registerNativeMethods(kPlayer, methods, 5)) qWarning("Audiobooks: SoundPlayer's native methods couldn't be registered");
}

}  // namespace

AudiobookPlayer::Engine* newEngine(QObject* parent)
{
    registerNatives();
    return new AndroidEngine(parent);
}

bool filesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found)
{
    const QJniObject c = context();
    const QJniObject list = QJniObject::callStaticObjectMethod(kFolder, "list", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;",
                                                               c.object(), QJniObject::fromString(folder).object<jstring>(),
                                                               QJniObject::fromString(below).object<jstring>());
    if (!list.isValid()) return false;
    const QStringList lines = list.toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString& line : lines) {
        const QStringList f = line.split(QChar(1));
        if (f.size() == 4 && !found({f.at(0), f.at(3), f.at(1).toLongLong(), f.at(2).toLongLong()})) return true;
    }
    return true;
}

bool pickFolder(std::function<void(const QUrl&)>) { return false; }

void keepFolder(const QString& folder)
{
    const QJniObject c = context();
    QJniObject::callStaticMethod<void>(kFolder, "keep", "(Landroid/content/Context;Ljava/lang/String;)V", c.object(), QJniObject::fromString(folder).object<jstring>());
}

void giveUpFolder(const QString& folder)
{
    const QJniObject c = context();
    QJniObject::callStaticMethod<void>(kFolder, "release", "(Landroid/content/Context;Ljava/lang/String;)V", c.object(), QJniObject::fromString(folder).object<jstring>());
}

void showControls(const Shown& s)
{
    const QJniObject c = context();
    QJniObject::callStaticMethod<void>(
        kPlayer, "show", "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;JJZ)V", c.object(),
        QJniObject::fromString(s.title).object<jstring>(), QJniObject::fromString(s.author).object<jstring>(), QJniObject::fromString(s.chapter).object<jstring>(),
        QJniObject::fromString(s.cover).object<jstring>(), jlong(s.ms), jlong(s.length), jboolean(s.playing));
}

void closeControls() { QJniObject::callStaticMethod<void>(kPlayer, "close", "()V"); }

void onAsked(std::function<void(const QString&, qint64)> asked) { g_asked = std::move(asked); }

#elif !defined(Q_OS_IOS)

AudiobookPlayer::Engine* newEngine(QObject* parent) { return AudiobookPlayer::systemEngine(parent); }

bool filesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found) { return plainFilesIn(folder, below, found); }

bool pickFolder(std::function<void(const QUrl&)>) { return false; }
void keepFolder(const QString&) {}
void giveUpFolder(const QString&) {}
void showControls(const Shown&) {}
void closeControls() {}
void onAsked(std::function<void(const QString&, qint64)>) {}

#endif

bool plainFilesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found)
{
    const QString at = below.isEmpty() ? folder : folder + QLatin1Char('/') + below;
    const QFileInfo self(at);
    if (self.isFile()) {
        found({self.fileName(), at, self.size(), self.lastModified(QTimeZone::UTC).toSecsSinceEpoch()});
        return true;
    }
    if (!self.isDir()) return false;
    const QDir root(at);
    QDirIterator it(at, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo f = it.nextFileInfo();
        if (!found({root.relativeFilePath(f.filePath()), f.filePath(), f.size(), f.lastModified(QTimeZone::UTC).toSecsSinceEpoch()})) return true;
    }
    return true;
}

}  // namespace phone_sound
