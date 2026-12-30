// Biblioglot for phones and tablets.
//
// Test mode (desktop builds; on an iPad's simulator the screen stays, for a picture taken from outside): --data-folder <folder> keeps everything in a folder of its own; --screenshot <png>
// renders the window off-screen and exits, never showing anything (with --book <epub> to add and open a book,
// --page N to turn N pages, --lookup to long-press a word, --select, --highlight pink,blue, --bookmark, --size WxH,
// --theme <any theme key>, --screen library|reader|settings|menu, --part contents|notebook|search|look|selection|
// dictionary). Problems are reported on the command line, never in a dialog.
#include "AndroidBack.h"
#include "AndroidSystem.h"
#include "AppleSystem.h"
#include "BookPage.h"
#include "MobileApp.h"

#include "app/InterfaceLanguage.h"

#include "app/Appearance.h"
#include "core/format/FormatPlugin.h"
#include "core/services/Checksums.h"
#include "core/services/Library.h"
#include "core/services/Secrets.h"

#include <QCache>
#include <QCommandLineParser>
#include <QMutex>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QThread>
#include <QDir>
#include <QElapsedTimer>
#include <QFont>
#include <QFileInfo>
#include <functional>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickImageProvider>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QtQml/qqmlextensionplugin.h>
#include <QStandardPaths>
#include <QTimer>

#include <cstdio>

namespace {

// Book covers for the library: image://covers/<book id>.
class CoverProvider : public QQuickImageProvider {
public:
    explicit CoverProvider(core::Library* library)
        : QQuickImageProvider(QQuickImageProvider::Image),
          m_file(library && library->isOpen() ? QSqlDatabase::database(library->connectionName()).databaseName() : QString())
    {
    }
    // Called on Qt's image-loading threads (the library's covers are asynchronous): off the screen's thread, so the
    // grid keeps moving while covers are read and scaled (the owner's report, 2026-11-29: the library "looks like 20
    // FPS"). Each cover is read once per size and kept; a changed cover has a new id ("<book>?<n>").
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override
    {
        const QString key = id + QLatin1Char('@') + QString::number(requested.width()) + QLatin1Char('x') + QString::number(requested.height());
        {
            QMutexLocker lock(&m_mutex);
            if (const QImage* kept = m_cache.object(key)) {
                if (size) *size = kept->size();
                return *kept;
            }
        }
        QImage img;
        img.loadFromData(coverBytes(id.section(QLatin1Char('?'), 0, 0).toInt()));
        // The library asks for a height only (0 x 400): scaling to that size would give an empty picture.
        if (!img.isNull()) {
            if (requested.width() > 0 && requested.height() > 0) img = img.scaled(requested, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            else if (requested.height() > 0) img = img.scaledToHeight(requested.height(), Qt::SmoothTransformation);
            else if (requested.width() > 0) img = img.scaledToWidth(requested.width(), Qt::SmoothTransformation);
        }
        if (size) *size = img.size();
        if (!img.isNull()) {
            QMutexLocker lock(&m_mutex);
            m_cache.insert(key, new QImage(img), int(img.sizeInBytes() / 1024) + 1);
        }
        return img;
    }

private:
    // A cover's PNG through this thread's own read-only connection to the library (a connection belongs to one thread).
    QByteArray coverBytes(int bookId) const
    {
        if (m_file.isEmpty() || bookId <= 0) return {};
        const QString name = QStringLiteral("covers-%1").arg(quintptr(QThread::currentThreadId()));
        QSqlDatabase db = QSqlDatabase::contains(name) ? QSqlDatabase::database(name) : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        if (!db.isOpen()) {
            db.setDatabaseName(m_file);
            db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=2000"));
            if (!db.open()) return {};
        }
        QSqlQuery q(db);
        q.prepare(QStringLiteral("SELECT png FROM covers WHERE book_id=?"));
        q.addBindValue(bookId);
        return q.exec() && q.next() ? q.value(0).toByteArray() : QByteArray();
    }

    const QString m_file;
    QMutex m_mutex;
    QCache<QString, QImage> m_cache{64 * 1024};   // in kB: 64 MB of covers at most
};

void wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

bool waitFor(const std::function<bool()>& done, int ms)
{
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) wait(20);
    return done();
}

int fail(const QString& message)
{
    std::fprintf(stderr, "%s\n", qPrintable(message));
    return 3;
}

}  // namespace

Q_IMPORT_QML_PLUGIN(BiblioglotStylePlugin)

int main(int argc, char** argv)
{
    core::keepChecksumsQuick();
    // The screenshot mode is drawn in software, off-screen.
    bool screenshot = false;
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]) == "--screenshot") screenshot = true;
    if (screenshot) {
#ifndef Q_OS_IOS
        qputenv("QT_QPA_PLATFORM", "offscreen");
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
#endif
        // Never the computer's real key store: a key saved for the real app isn't read, shown or changed.
        core::secrets::useMemoryStore(true);
    }
    // Animations by the clock. Qt counts screen refreshes instead, at the rate the screen had when the app started, and a
    // phone changes it all the time (24 to 120 a second): a slide took up to twice as long, or jumped.
    if (!qEnvironmentVariableIsSet("QSG_USE_SIMPLE_ANIMATION_DRIVER")) qputenv("QSG_USE_SIMPLE_ANIMATION_DRIVER", "1");
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationName(QStringLiteral(APP_NAME));
    QGuiApplication::setOrganizationName(QStringLiteral(APP_ORG));
    QGuiApplication::setApplicationVersion(QStringLiteral(APP_VERSION));

    QCommandLineParser cli;
    cli.addHelpOption();
    cli.addOption({QStringLiteral("data-folder"), QStringLiteral("Keep the app's data in this folder."), QStringLiteral("folder")});
    cli.addOption({QStringLiteral("screenshot"), QStringLiteral("Render the window to a PNG file and exit."), QStringLiteral("file")});
    cli.addOption({QStringLiteral("book"), QStringLiteral("With --screenshot: add and open this book."), QStringLiteral("epub")});
    cli.addOption({QStringLiteral("page"), QStringLiteral("With --screenshot: turn this many pages."), QStringLiteral("count")});
    cli.addOption({QStringLiteral("lookup"), QStringLiteral("With --screenshot: long-press a word on the page.")});
    cli.addOption({QStringLiteral("size"), QStringLiteral("With --screenshot: window size, e.g. 412x915."), QStringLiteral("WxH")});
    cli.addOption({QStringLiteral("theme"), QStringLiteral("With --screenshot: paper, sepia or night."), QStringLiteral("key")});
    cli.addOption({QStringLiteral("screen"), QStringLiteral("With --screenshot: library, reader, settings or menu."), QStringLiteral("name")});
    cli.addOption({QStringLiteral("highlight"), QStringLiteral("With --screenshot: highlight a few words in these colors (comma-separated)."), QStringLiteral("colors")});
    cli.addOption({QStringLiteral("bookmark"), QStringLiteral("With --screenshot: bookmark the page.")});
    cli.addOption({QStringLiteral("bookmark-word"), QStringLiteral("With --screenshot: bookmark a word on the page.")});
    cli.addOption({QStringLiteral("select"), QStringLiteral("With --screenshot: select a word on the page (no lookup).")});
    cli.addOption({QStringLiteral("text-size"), QStringLiteral("With --screenshot: the text size in percent."), QStringLiteral("percent")});
    cli.addOption({QStringLiteral("alongside"), QStringLiteral("With --screenshot: Show English Alongside.")});
    cli.addOption({QStringLiteral("language"), QStringLiteral("With --screenshot: the app in this language (en, es)."), QStringLiteral("code")});
    cli.addOption({QStringLiteral("part"),QStringLiteral("With --screenshot: open contents, notebook, search, look, selection or dictionary."), QStringLiteral("name")});
    cli.process(app);

    QString folder = cli.value(QStringLiteral("data-folder"));
    if (folder.isEmpty()) folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (screenshot && cli.value(QStringLiteral("data-folder")).isEmpty()) return fail(QStringLiteral("--screenshot needs --data-folder"));

    core::registerBuiltInFormats();
    registerBundledFonts();
    // The app's own controls style: Qt's Basic, with rounded shapes (src/mobile/style).
    QQuickStyle::setStyle(QStringLiteral("BiblioglotStyle"));
    // The interface font: the system's own (Roboto on Android, Segoe UI on Windows), else the bundled one.
    QFont ui = QGuiApplication::font();
#ifdef Q_OS_IOS
    apple_system::prepareSound();   // (its font is Apple's own already)
    setDeviceWord(apple_system::deviceName());
    // Files › On My iPad › Biblioglot, and iTunes: shown there from the first start, as a place to copy audiobooks to.
    QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).mkpath(QStringLiteral("Audiobooks"));
#else
    ui.setFamilies({QStringLiteral("Roboto"), QStringLiteral("Segoe UI"), QStringLiteral("Noto Sans"), QStringLiteral("Atkinson Hyperlegible")});
#endif
    // One size to start from, grown in one place (Theme.fontScale). Qt's own on Android has the phone's font size in it
    // already, as it was at the app's first start, and never follows it after that (found on the emulator, 2026-12-28).
    ui.setPixelSize(14);
    QGuiApplication::setFont(ui);

    MobileApp mobile(folder);
    if (!mobile.isOpen()) return fail(mobile.message());
    if (cli.isSet(QStringLiteral("theme"))) mobile.setTheme(cli.value(QStringLiteral("theme")));
    if (screenshot) mobile.setQuietForTests(true);   // never the system's speech engine
    mobile.setFontScale(android_system::fontScale());
#ifdef Q_OS_ANDROID
    if (!screenshot) mobile.recallInsets(MobileApp::screenSideways());   // the first picture is at its place already
#endif
    if (cli.isSet(QStringLiteral("text-size"))) mobile.setTextSize(cli.value(QStringLiteral("text-size")).toInt());
    if (screenshot) mobile.setAlongside(cli.isSet(QStringLiteral("alongside")));
    if (cli.isSet(QStringLiteral("language"))) mobile.setReaderLanguage(cli.value(QStringLiteral("language")));

    QQmlApplicationEngine engine;
    mobile.setQmlEngine(&engine);   // Your Language: the screens' text is read again in it
    engine.addImageProvider(QStringLiteral("covers"), new CoverProvider(mobile.library()));
    engine.addImageProvider(QStringLiteral("book"), mobile.newImageProvider());
    engine.setInitialProperties({{QStringLiteral("app"), QVariant::fromValue(&mobile)}});
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(4); }, Qt::QueuedConnection);
    engine.loadFromModule("FreeReaderMobile", "Main");
    if (engine.rootObjects().isEmpty()) return fail(QStringLiteral("The interface couldn't be loaded."));
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    if (!window) return fail(QStringLiteral("No window."));

    if (!screenshot) {
        // Reading time counts only while the app is in front (and the place is saved when it goes to the back).
        QObject::connect(&app, &QGuiApplication::applicationStateChanged, &mobile,
                         [&mobile](Qt::ApplicationState s) { mobile.setAppActive(s == Qt::ApplicationActive); });
        // The system bars' size is known once the window is on screen; again when the phone turns.
        for (int ms : {0, 200, 800, 2000}) QTimer::singleShot(ms, &mobile, &MobileApp::updateInsets);
        // (More than once: a slow phone tells its new sizes later than it turns.)
        QObject::connect(window, &QWindow::widthChanged, &mobile, [&mobile] {
#ifdef Q_OS_ANDROID
            mobile.recallInsets(MobileApp::screenSideways());
#endif
            for (int ms : {300, 1000, 2500}) QTimer::singleShot(ms, &mobile, &MobileApp::updateInsets);
        });
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        QObject::connect(window, &QWindow::safeAreaMarginsChanged, &mobile, [&mobile](const QMargins&) { mobile.updateInsets(); });
#endif
#ifdef Q_OS_ANDROID
        // The first picture is on screen: the plain background over it goes (after 3 seconds in any case).
        QObject::connect(window, &QQuickWindow::frameSwapped, &mobile, [] { android_system::hideStartBackground(); },
                         Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        QTimer::singleShot(3000, &mobile, [] { android_system::hideStartBackground(); });
#endif
        // Android's Back button (13 and later): a sheet closes, else a screen back; the library closes on a second press.
        installAndroidBackHandler([&mobile] { mobile.handleBack(); });
        return app.exec();
    }

    // ---- the screenshot mode
    const QStringList size = cli.value(QStringLiteral("size")).split(QLatin1Char('x'));
#ifndef Q_OS_IOS
    window->resize(size.size() == 2 ? size[0].toInt() : 412, size.size() == 2 ? size[1].toInt() : 915);
#endif
    window->show();
    wait(100);
    if (cli.isSet(QStringLiteral("book"))) {
        const QString path = QDir::fromNativeSeparators(cli.value(QStringLiteral("book")));
        if (!QFileInfo::exists(path)) return fail(QStringLiteral("No such book: ") + path);
        const int before = mobile.bookCount();
        mobile.importBook(QUrl::fromLocalFile(path));
        if (!waitFor([&] { return !mobile.isBusy(); }, 30000) || mobile.bookCount() <= before)
            return fail(QStringLiteral("The book couldn't be added: ") + mobile.message());
        if (cli.value(QStringLiteral("screen")) != QLatin1String("library")) {
            const int id = mobile.books()->data(mobile.books()->index(0, 0), BookListModel::IdRole).toInt();
            mobile.openBook(id);
            if (!waitFor([&] { return mobile.isReading(); }, 30000)) return fail(QStringLiteral("The book couldn't be opened: ") + mobile.message());
            BookPage* page = nullptr;
            if (!waitFor([&] {
                    page = window->findChild<BookPage*>();
                    return page && page->isReady();
                }, 30000))
                return fail(QStringLiteral("The page wasn't laid out."));
            for (int i = 0; i < cli.value(QStringLiteral("page")).toInt(); ++i) {
                page->nextPage();
                waitFor([&] { return page->isReady(); }, 10000);
            }
            wait(100);
            // A word at a height on the page; false when there is none near it.
            auto selectNear = [&](qreal fromY) {
                page->clearSelection();
                for (qreal y = fromY; y < page->height() - 40 && !page->hasSelection(); y += 24) page->selectWordAt(page->width() / 2, y);
                return page->hasSelection();
            };
            if (cli.isSet(QStringLiteral("highlight"))) {
                qreal y = 60;
                for (const QString& color : cli.value(QStringLiteral("highlight")).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                    if (!selectNear(y)) return fail(QStringLiteral("No word to highlight."));
                    page->extendSelectionTo(page->width() * 0.85, y + 30);
                    mobile.highlight(page, color.trimmed());
                    y += 110;
                }
            }
            if (cli.isSet(QStringLiteral("bookmark"))) mobile.toggleBookmark();
            if (cli.isSet(QStringLiteral("bookmark-word"))) {
                if (!selectNear(300)) return fail(QStringLiteral("No word to bookmark."));
                mobile.toggleWordBookmark(page);
            }
            if (cli.isSet(QStringLiteral("select")) && !selectNear(80)) return fail(QStringLiteral("No word to select."));
            if (cli.isSet(QStringLiteral("lookup"))) {
                // The first word a little below the top of the page.
                for (qreal y = 80; y < page->height() - 40 && !page->hasSelection(); y += 24)
                    page->selectWordAt(page->width() / 2, y);
                if (!page->hasSelection()) return fail(QStringLiteral("No word to select."));
                mobile.lookUp(page);
                waitFor([&] { return !mobile.lookup().value(QStringLiteral("loading")).toBool(); }, 15000);
            }
        }
    }
    const QString screen = cli.value(QStringLiteral("screen"));
    if (!screen.isEmpty() && screen != QLatin1String("library") && screen != QLatin1String("reader"))
        QMetaObject::invokeMethod(window, "showScreen", Q_ARG(QVariant, screen));
    if (cli.isSet(QStringLiteral("part")))
        QMetaObject::invokeMethod(window, "showScreen", Q_ARG(QVariant, QStringLiteral("part:") + cli.value(QStringLiteral("part"))));
    wait(400);
#ifdef Q_OS_IOS
    mobile.updateInsets();
    return app.exec();
#endif
    const QImage img = window->grabWindow();
    if (img.isNull() || !img.save(cli.value(QStringLiteral("screenshot")))) return fail(QStringLiteral("The picture couldn't be saved."));
    return 0;
}
