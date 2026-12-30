// The main window: the menu bar, the library and the reader, opening books and the shortcuts. Every action is a
// command (label, shortcut that can be changed in Settings); the menus and the keyboard-only palette (Ctrl+K) list them.
#pragma once

#include "Commands.h"
#include "Settings.h"
#include "Theme.h"

#include "core/position/Position.h"

#include <QDateTime>
#include <QDialog>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QMenu>
#include <QPointer>

#include <functional>
#include <memory>
#include <vector>

class CommandPalette;
class SettingsDialog;
class ThemePicker;
class ImageViewer;
class QMenu;
class QNetworkAccessManager;
class QStackedWidget;
class QToolButton;
class ReaderView;
class LibraryView;
class PracticeView;
class HelpPanel;
class LibrarySearchView;
class StatisticsView;

namespace core {
class BookEngine;
class BookFiles;
class ContextMeanings;
class Library;
class LocalCatalog;
class GeminiProvider;
class LmStudioProvider;
class TranslationService;
class WordLog;
class OfflineDictionary;
class OfflineTranslator;
class SavedWords;
class Annotations;
class SyncController;
namespace google {
class DesktopSignIn;
class DriveAppFolder;
}
namespace sync {
struct MergeResult;
}
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // `interactive` = false for the screenshot mode and tests: never a dialog, never the user's browser.
    MainWindow(Settings& settings, core::Library* library, bool interactive = true, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openBook(const QString& path);
    // The bookmark added last, in any book: that book opens at its page (Go > Go to Latest Bookmark, Ctrl+Shift+D).
    void goToLatestBookmark();
    bool isSettled() const;              // a book is shown and ready, or the start screen is shown
    bool isReading() const;
    QString lastError() const { return m_lastError; }

    ReaderView* reader() const { return m_reader; }
    LibraryView* library() const { return m_start; }
    PracticeView* practice() const { return m_practice; }
    PracticeView* practiceSide() const { return m_practiceSide; }
    // Help > Getting Started: the guide in a panel on the window's right, in the library and while reading.
    HelpPanel* helpPanel() const { return m_help; }
    // An audiobook (of a folder kept on this computer only): its page in the library, at the place it was left. It goes on
    // when the page is left, with a bar at the window's bottom.
    void openAudiobook(const QString& path, const QString& title, const QString& author);
    void closeAudiobook();
    class AudiobookPlayer* audiobookPlayer() const { return m_audio; }
    class AudiobookPage* audiobookPage() const { return m_audioPage; }
    class PlayerBar* playerBar() const { return m_playerBar; }
    // Tests: what plays instead of the speakers (an AudiobookPlayer::Engine).
    void setAudioEngineForTests(std::function<QObject*(QObject* parent)> make) { m_audioEngine = std::move(make); }
    // The welcome on the first start: the reader's language and the language packs to download.
    void showWelcome();
    class WelcomeDialog* welcome() const;
    // Downloads these languages' packs in Settings > General, where their progress shows.
    void downloadPacks(const QStringList& languages);
    // The file of the book open now (empty in the library), for reopening it in a rebuilt window.
    QString currentBookPath() const;
    // Before the window is replaced by one in another language: the book's place and the settings saved.
    void prepareToClose();
    // The language this window's text was built in (its menus and labels don't change after).
    QString builtLanguage() const { return m_builtLanguage; }
    bool helpVisible() const;
    void setHelpVisible(bool on);
    bool helpOverlays() const;   // over the screen's right side (no room beside it), not beside it
    LibrarySearchView* librarySearch() const { return m_librarySearch; }
    StatisticsView* statistics() const { return m_statistics; }
    void showStatistics();
    void showLibrarySearch(const QString& query = QString());
    core::WordLog* wordLog() const { return m_words.get(); }
    core::Annotations* annotations() const { return m_annotations.get(); }
    void showPractice(bool wordList = false);
    CommandPalette* palette() const { return m_palette; }
    core::BookEngine* engine() const { return m_engine; }
    Command* command(const QString& id) const;
    // Why a command is greyed out in the menus now (its tooltip there); empty when it isn't.
    QString whyUnavailable(const QString& id) const;
    const std::vector<std::unique_ptr<Command>>& commands() const { return m_commands; }
    void runCommand(const QString& id);
    // The menu bar's grouping (the owner's request, 2026-12-13: "we need to group these so much better"): a menu is
    // its title and entries, an entry a command's id, "-" (a separator), ">Title|testId" (a submenu, up to "<") or
    // "@theme" (the themes). Every command is in one place.
    struct MenuSpec {
        const char* testId;
        QString title;
        QStringList entries;
    };
    QList<MenuSpec> menuLayout() const;
    void rebuildMenus();   // the menu bar made again
    // Right-click on a menu's command (the owner's request, 2026-12-13: "I should be able to right-click on it and
    // there should be a change hotkey button"): Change Shortcut…, Remove Shortcut, Reset to Default. The menu for a
    // command (tests trigger its actions); changing: the keys asked for in a small window (tests: setShortcutForTests).
    QMenu* shortcutMenu(Command* c, QWidget* parent);
    QString changeShortcut(const QString& id, const QKeySequence& keys);   // an error to show, or empty when done
    void askShortcut(Command* c);
    void setShortcutForTests(const QKeySequence& keys) { m_testShortcut = keys; }
    QMenu* shortcutMenuMade() const { return m_shortcutMenuMade; }   // by the last right-click on a command (tests)
    void saveSettingsSoon();
    void saveSettingsNow();
    void chooseTheme(const QString& key);       // saves it, restyles the whole app
    void previewTheme(const QString& key);      // empty: the saved theme again
    ThemePicker* themePicker() const { return m_themePicker; }
    const Theme& theme() const { return m_theme; }

signals:
    void bookShown();
    void bookFailed(const QString& message);
    // The reader chose another language for the app's text (the welcome, or Settings > General > Restart Now): the
    // window is rebuilt in it (main.cpp), the book reopened and the packs asked for downloaded.
    void interfaceLanguageChanged(const QString& bookPath, const QStringList& packs);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;   // mouse-button shortcuts
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent*) override;   // Esc leaves full screen

private:
    void buildCommands();
    void buildMenus();
    void fillThemeMenu();
    void watchMenu(QMenu* m);   // its commands greyed out with the reason while open; right-click: the shortcut's menu
    QKeySequence m_testShortcut;
    QPointer<QMenu> m_shortcutMenuMade;
    void addCommand(const QString& id, const QString& label, const QKeySequence& key, std::function<void()> run,
                    std::function<bool()> enabled = nullptr, const QString& hint = QString());
    void showLibrary();
    void chooseBook();
    void onOpened();
    void onOpenFailed(const QString& message);
    void changeTextSize(int delta);
    void setColumns(const QString& mode);
    void toggleFullScreen();
    void showFullScreenState(const Theme& t);   // the menu bar, and every screen's Full Screen button
    void changeDataFolder();
    void about();
    void showTheme(const Theme& t, bool preview);
    void endPreview();   // the screen a preview restyled goes back to the app's theme
    void applyShortcuts();
    void applyPendingJump();

public:
    void showSettings(int tab = 0);
    void applyTranslationSettings();
    void translationOptionsChanged();   // a switch in the menu changed: apply, save, update the open dialog
    void syncChecks();                  // check marks of the menu switches from the settings
    core::TranslationService* translator() const { return m_translator; }
    core::GeminiProvider* gemini() const { return m_gemini; }
    core::LmStudioProvider* lmStudio() const { return m_lmStudio; }
    core::OfflineDictionary* dictionary() const { return m_dictionary; }
    core::OfflineDictionary* englishDictionary() const { return m_dictionaryEn; }
    core::OfflineDictionary* spanishDefinitions() const { return m_definitionsEs; }
    core::OfflineDictionary* englishSpanishDictionary() const { return m_dictionaryEnEs; }
    // <data folder>/dictionaries/: "es" es-en.sqlite, "en" en-en.sqlite, "es-es" es-es.sqlite, "en-es" en-es.sqlite
    static QString dictionaryFile(const QString& key);
    static QString translatorFolder();   // <data folder>/translator: the program and one folder per language
    core::OfflineTranslator* offlineTranslator() const { return m_offline; }
    core::SavedWords* savedWords() const { return m_savedWords; }
    SettingsDialog* settingsDialog() const;
    // Redefine in Context (the Word List's button): its window, and the run (kept while the window is closed).
    void showContextDialog();
    class ContextDialog* contextDialog() const { return m_contextDialog; }
    core::ContextMeanings* contextPass() const { return m_context; }
    // A word saved (a highlight, a lookup, the Translate tool): defined in context a moment later when Define New Words
    // in Context is on (Settings > Translation) and a Gemini key is saved.
    void defineInContext(int wordId);
    // File > Import Kindle Highlights…: ile empty asks for one. The dialog stays open with the result.
    void importKindle(const QString& file = QString());
    class KindleImportDialog* kindleDialog() const;

    // Sync (Settings > Sync): the Google account, the app folder in its Drive, and the sync itself. A sync starts on
    // its own (Sync Automatically) at the start, when a book opens or closes, every 5 minutes, soon after the
    // place read changes (kPlaceSyncMs; at once when the app is left) and on closing.
    core::google::DesktopSignIn* googleAccount() const { return m_googleAccount; }
    core::SyncController* sync() const { return m_sync; }
    core::BookFiles* bookFiles() const { return m_bookFiles; }
    void syncIfAutomatic();
    // Where Sign In With Google opens Google's page (the browser; tests answer it themselves).
    void setBrowserForTests(std::function<void(const QUrl&)> open) { m_openBrowser = std::move(open); }
    static constexpr int kSyncEveryMs = 5 * 60 * 1000;
    // A new place saved goes to the other devices this long after the last one (sooner when the app is left).
    static constexpr int kPlaceSyncMs = 15 * 1000;
    QTimer* placeSyncTimer() const { return m_placeSyncTimer; }
    // Away this long (another program in front, the screen locked), coming back syncs and counts as opening the book.
    static constexpr qint64 kAwayMs = 60 * 1000;
    void setAwayMsForTests(qint64 ms) { m_awayMs = ms; }
    // Recently Deleted (File > Recently Deleted…, the Notebook, Settings > Sync).
    void showRecentlyDeleted();
    class RecentlyDeletedDialog* recentlyDeleted() const;

private:
    core::ContextMeanings* contextPassMade();   // made the first time (one for the window), with the key saved now
    void onSynced(const core::sync::MergeResult& r);
    void notesCameBack();
    QString bookTitle(int id, const QString& fallback) const;
    void askAboutHeldDeletions();
    // At an engine's daily limit, before a lookup that would ask it (core::TranslationService::limitQuestion).
    void askAtLimit(int id, const QString& provider, const QDateTime& renews, const QString& instead);
    QPointer<QDialog> m_limitDialog;
    // A command kept in the menus that doesn't work yet (Show English Alongside, 2026-12-20): says so, does nothing.
    void sayWorkInProgress(const QString& what);
    QPointer<class RecentlyDeletedDialog> m_recentlyDeleted;
    QPointer<class QMessageBox> m_heldBox;
    core::google::DesktopSignIn* m_googleAccount = nullptr;
    core::google::DriveAppFolder* m_drive = nullptr;
    core::SyncController* m_sync = nullptr;
    core::BookFiles* m_bookFiles = nullptr;
    QTimer* m_syncTimer = nullptr;
    bool m_syncFailing = false;   // said in the record of slow moments
    QTimer* m_placeSyncTimer = nullptr;   // pending while a place saved hasn't gone to the other devices
    QElapsedTimer m_awaySince;            // the app not in front since
    qint64 m_awayMs = kAwayMs;
    bool m_closing = false;   // the window closed and hidden, the last sync still running
    std::function<void(const QUrl&)> m_openBrowser;

    Settings& m_settings;
    core::Library* m_library;
    bool m_interactive;
    core::ContextMeanings* m_context = nullptr;
    class ContextDialog* m_contextDialog = nullptr;
    Theme m_theme = Theme::midnight();
    core::BookEngine* m_engine;
    QStackedWidget* m_stack;
    LibraryView* m_start;   // the library
    ReaderView* m_reader;
    PracticeView* m_practice = nullptr;
    PracticeView* m_practiceSide = nullptr;   // the practice workspace beside the page (in the reader)
    class SpeakSession* m_speak = nullptr;    // Speak, shown by both
    HelpPanel* m_help = nullptr;
    QWidget* m_body = nullptr;            // the screens and the guide; below them the audiobook's bar
    class QHBoxLayout* m_bodyLay = nullptr;
    void placeHelp();
    QPointer<class WelcomeDialog> m_welcome;
    void ensureSettingsDialog();
    std::unique_ptr<core::WordLog> m_words;
    std::unique_ptr<core::Annotations> m_annotations;
    QWidget* m_beforePractice = nullptr;
    LibrarySearchView* m_librarySearch = nullptr;
    QWidget* m_beforeLibrarySearch = nullptr;
    StatisticsView* m_statistics = nullptr;
    QWidget* m_beforeStatistics = nullptr;
    // Show in Book from the word list: where to go once the book is open.
    struct PendingJump { QString cfi; int spine = -1, start = 0, end = 0; } m_pendingJump;
    CommandPalette* m_palette;
    ImageViewer* m_imageViewer;
    ThemePicker* m_themePicker;
    QString m_previewKey;
    QPointer<SettingsDialog> m_settingsDialog;
    QPointer<QWidget> m_previewTarget;   // the screen a theme preview is shown on
    QPointer<class KindleImportDialog> m_kindleDialog;
    QMenu* m_themeMenu = nullptr;
    QNetworkAccessManager* m_net;
    core::GeminiProvider* m_gemini;
    core::LmStudioProvider* m_lmStudio;
    core::TranslationService* m_translator;
    core::OfflineDictionary* m_dictionary;
    core::OfflineDictionary* m_dictionaryEn;
    core::OfflineDictionary* m_definitionsEs;
    core::OfflineDictionary* m_dictionaryEnEs;   // English -> Spanish, for Spanish readers
    QString m_builtLanguage;
    QStringList m_welcomePacks;                  // the packs the welcome asked for, until it has closed
    core::SavedWords* m_savedWords = nullptr;
    core::OfflineTranslator* m_offline = nullptr;
    std::vector<std::unique_ptr<Command>> m_commands;
    core::LocalCatalog* openCatalog();           // the list of the folders kept on this computer only, made at the first
    core::LocalCatalog* m_catalog = nullptr;
    class QVBoxLayout* m_centralLay = nullptr;
    class AudiobookPlayer* m_audio = nullptr;    // made with the first audiobook opened
    class AudiobookPage* m_audioPage = nullptr;
    class PlayerBar* m_playerBar = nullptr;
    std::function<QObject*(QObject*)> m_audioEngine;
    void showPlayerBar();
    QString m_openingPath;
    QString m_lastError;
    QTimer* m_settingsTimer;
    bool m_wasMaximized = false;
    QList<QToolButton*> m_fullButtons;   // one in the header of the library, Practice, Search All Books and Statistics
};
