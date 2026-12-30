#include "MainWindow.h"
#include "Icons.h"

#include "AppData.h"
#include "AudiobookPage.h"
#include "AudiobookPlayer.h"
#include "Popups.h"
#include "ReaderView.h"
#include "LibraryView.h"
#include "PracticeView.h"
#include "SpeakSession.h"
#include "SpeakTool.h"
#include "StartupTrace.h"
#include "TranslateTool.h"
#include "LibrarySearchView.h"
#include "StatisticsView.h"

#include <QDialog>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include "SettingsDialog.h"
#include "SlowMoments.h"
#include "ContextDialog.h"
#include "core/translate/ContextMeanings.h"
#include "KindleImportDialog.h"
#include "core/services/KindleImport.h"
#include "ThemePicker.h"

#include "core/format/FormatPlugin.h"
#include "core/services/BookEngine.h"
#include "core/services/Importer.h"
#include "core/services/Library.h"
#include "core/services/LocalCatalog.h"
#include "core/services/GoogleAccount.h"
#include "core/services/GoogleDrive.h"
#include "core/services/Secrets.h"
#include "core/services/SyncController.h"
#include "core/services/WebAccess.h"
#include "core/services/BookFiles.h"
#include "core/services/WordLog.h"
#include "SyncPanel.h"
#include "RecentlyDeletedDialog.h"
#include <QDesktopServices>
#include <QEventLoop>
#include "core/services/Annotations.h"
#include "core/translate/AiProviders.h"
#include "core/translate/TranslationService.h"
#include "core/translate/OfflineDictionary.h"
#include "core/translate/OfflineTranslator.h"
#include "core/translate/SavedWords.h"

#include <QAction>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QToolButton>
#include <QClipboard>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QActionGroup>
#include <QMenu>
#include <QMenuBar>
#include <QHBoxLayout>
#include <QLocale>
#include <QVBoxLayout>
#include <QGraphicsDropShadowEffect>
#include "HelpPanel.h"
#include "WelcomeDialog.h"
#include "InterfaceLanguage.h"
#include "core/translate/LanguagePacks.h"

#include <utility>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QGuiApplication>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QScreen>
#include <QStackedWidget>
#include <QStyleHints>
#include <QTimer>

MainWindow::MainWindow(Settings& settings, core::Library* library, bool interactive, QWidget* parent)
    : QMainWindow(parent), m_settings(settings), m_library(library), m_interactive(interactive)
{
    setWindowTitle(QStringLiteral(APP_DISPLAY_NAME));
    setAcceptDrops(true);
    core::languages::setReaderLanguage(m_settings.readerLanguage);   // the engines answer in it
    m_builtLanguage = interfaceLanguage();
    // The first start (and once for anyone who updated): the welcome, with the language and its packs. Never in
    // the tests or a screenshot run.
    if (interactive && !m_settings.welcomeShown) QTimer::singleShot(600, this, &MainWindow::showWelcome);
    m_engine = new core::BookEngine(this);
    // Translation: Gemini first, then LM Studio (the offline ones join the list when they are installed).
    m_net = new QNetworkAccessManager(this);
    m_gemini = new core::GeminiProvider(m_net, this);
    m_lmStudio = new core::LmStudioProvider(m_net, this);
    m_translator = new core::TranslationService(this);
    m_translator->setCache(m_library);
    // At Gemini's daily limit a lookup asks first (the owner's request, 2026-12-20).
    m_translator->setAsksAtLimit(true);
    connect(m_translator, &core::TranslationService::limitQuestion, this, &MainWindow::askAtLimit);
    connect(m_translator, &core::TranslationService::limitQuestionWithdrawn, this, [this](int id) {
        if (m_limitDialog && m_limitDialog->property("lookupId").toInt() == id) m_limitDialog->close();
    });
    // What went wrong with Gemini or LM Studio (no text, no key), to find out why one doesn't answer.
    if (interactive) m_translator->setLogFile(QDir(appdata::folder()).filePath(QStringLiteral("translation-problems.txt")));
    // The offline dictionaries, when installed: Spanish -> English, and English definitions for English books.
    m_dictionary = new core::OfflineDictionary(this);
    m_dictionary->open(dictionaryFile(QStringLiteral("es")));
    m_dictionaryEn = new core::OfflineDictionary(this);
    m_dictionaryEn->open(dictionaryFile(QStringLiteral("en")));
    // Spanish definitions (Spanish -> Spanish), for the Dictionary card only: never a translation.
    m_definitionsEs = new core::OfflineDictionary(this);
    m_definitionsEs->open(dictionaryFile(QStringLiteral("es-es")));
    // English -> Spanish, for readers whose language is Spanish.
    m_dictionaryEnEs = new core::OfflineDictionary(this);
    m_dictionaryEnEs->open(dictionaryFile(QStringLiteral("en-es")));
    // When Gemini and LM Studio can't answer: the offline dictionaries (words), the offline translator (sentences
    // and passages), and last of all the meaning saved in the Word List from an earlier lookup: it was right for
    // another sentence, often not for this one (the owner's rule, 2026-11-27: the Word List is the absolute last
    // choice). Each dictionary answers only in its own language pair, so the reader's language picks them (a Spanish
    // reader: English -> Spanish, and Spanish definitions for Spanish books).
    m_savedWords = new core::SavedWords(this);
    m_savedWords->setDictionaries({m_dictionary, m_dictionaryEn, m_dictionaryEnEs, m_definitionsEs});
    m_offline = new core::OfflineTranslator(this);
    m_offline->setFolder(translatorFolder());
    m_translator->setProviders({m_gemini, m_lmStudio, m_dictionary, m_dictionaryEn, m_dictionaryEnEs, m_definitionsEs, m_offline, m_savedWords});
    m_translator->setInstant({m_dictionary, m_dictionaryEn, m_dictionaryEnEs, m_definitionsEs});
    m_gemini->setKey(core::secrets::read(QStringLiteral("gemini-api-key")));
    m_stack = new QStackedWidget;
    m_start = new LibraryView(m_library, m_settings);
    m_reader = new ReaderView(m_engine, m_library, m_settings);
    m_reader->setInteractive(interactive);
    m_reader->setTranslator(m_translator);
    m_words = std::make_unique<core::WordLog>(m_library);
    // The same word however it was read ("los tobillos" is "tobillo"): its dictionary form from the offline
    // dictionaries; the words already saved twice merged once the dictionaries are open (the owner's request,
    // 2026-12-07), and again after each sync.
    {
        QPointer<core::TranslationService> translator(m_translator);
        core::WordLog::setLemmatizer([translator](const QString& word, const QString& language, const QString& hint) {
            return translator ? translator->offlineDictionaryForm(word, language, hint) : QString();
        });
        // Once, before anything below (or a sync) changes the words: a copy of the library to undo them by (again
        // when the way words are told apart changes: verb forms by their infinitive, 2026-12-07).
        if (m_words)
            m_words->copyLibraryOnce(QDir(appdata::folder()).filePath(
                QStringLiteral("library-before-word-list-changes-%1.sqlite").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss")))));
        QTimer::singleShot(1500, this, [this] {
            if (!m_words) return;
            m_words->forgetHighlightForms();   // forms read before the dictionaries were open
            m_words->mergeSameWords();
            m_practice->recountMissingHighlights();
            m_practiceSide->recountMissingHighlights();
            // Once: Looked Up at least as many times as each word is highlighted (the owner's request, 2026-12-07),
            // the counts before kept in the data folder.
            int changed = qMax(0, m_words->lookupsFromHighlights(
                                   QDir(appdata::folder()).filePath(QStringLiteral("word-list-lookups-before-%1.tsv")
                                                                        .arg(QDate::currentDate().toString(Qt::ISODate)))));
            // Once: the places of the words saved before every place was kept (their last place, their highlights).
            changed += qMax(0, m_words->fillPlacesOnce());
            auto show = [this](int n) {
                if (n <= 0) return;
                m_practice->refresh();
                m_practiceSide->refresh();
            };
            show(changed);
            // Words with no meaning yet that the dictionary knows now ("se enfurece": enfurecer; the owner's report,
            // 2026-12-07).
            QPointer<core::TranslationService> t(m_translator);
            m_words->fillMissingMeaningsSlowly(this, [t](const QString& text, const QString& language) {
                return t ? t->offlineMeaning(text, language) : core::TranslationResult();
            }, show);
        });
    }
    m_reader->setWordLog(m_words.get());
    m_reader->setOfflineTranslator(m_offline);
    m_reader->setDictionaries({m_definitionsEs, m_dictionaryEn, m_dictionary, m_dictionaryEnEs});
    m_savedWords->setWordLog(m_words.get());
    m_annotations = std::make_unique<core::Annotations>(m_library);
    m_reader->setAnnotations(m_annotations.get());
    m_practice = new PracticeView(m_words.get(), m_settings);
    m_practice->setInteractive(interactive);
    m_practice->setTranslator(m_translator);
    m_stack->addWidget(m_practice);
    // The practice workspace beside the page while reading: its own view of the same word log.
    m_practiceSide = new PracticeView(m_words.get(), m_settings);
    m_practiceSide->setInteractive(interactive);
    m_practiceSide->setTranslator(m_translator);
    m_reader->setPracticeView(m_practiceSide);
    // Speak: one for both, so a conversation goes on when the panel becomes the whole window. Its sentences are read aloud
    // with the reader's voices, which are quiet while the microphone listens.
    m_speak = new SpeakSession(this);
    m_speak->setMouse(true);
    m_speak->setWordLog(m_words.get());
    m_speak->setAround([this] {
        SpeakSession::Around a;
        a.offlineBooks = m_settings.offlineBooks;
        if (m_engine->isOpen() && !m_reader->bookIsOffline()) {
            const core::LibraryBook b = m_library->book(m_reader->bookId());
            a.title = b.title;
            a.author = b.author;
        }
        return a;
    });
    connect(m_speak, &SpeakSession::sayRequested, this, [this](const QString& text, const QString& language) {
        if (const QString problem = m_reader->speechProblem(language); !problem.isEmpty()) m_speak->setProblem(problem);
        else m_reader->speak(text, language);
    });
    connect(m_speak, &SpeakSession::hushRequested, m_reader, &ReaderView::stopReadingAloud);
    // An audiobook that plays: it waits while a word is read aloud, and stops for the microphone, which would hear it.
    connect(m_reader, &ReaderView::speakingChanged, this, [this](bool speaking) {
        if (m_audio) m_audio->giveWay(speaking);
    });
    connect(m_speak, &SpeakSession::changed, this, [this] {
        if (m_audio && (m_speak->state() == SpeakSession::Recording || m_speak->isPlaying() || m_speak->isTalking())) m_audio->pause();
    });
    // The Word List's Dictionary (right-click a word): the same dictionaries as the reader's, and its voice.
    for (PracticeView* v : {m_practice, m_practiceSide}) {
        v->translateTool()->setOfflineTranslator(m_offline);
        v->speakTool()->setSession(m_speak);
        v->setDictionaries({m_definitionsEs, m_dictionaryEn, m_dictionary, m_dictionaryEnEs});
        connect(v, &PracticeView::speakRequested, m_reader, &ReaderView::speak);
        // A card's word read aloud by itself, with the voices and settings of reading (the owner's request, 2026-12-16).
        connect(v, &PracticeView::readAloudRequested, m_reader, &ReaderView::speakIfPossible);
        v->setVoices([this] {
            QList<VoiceOptions::Voice> out;
            for (const ReaderView::SpeechVoice& voice : m_reader->speechVoices()) out << VoiceOptions::Voice{voice.name, voice.locale};
            return out;
        });
        connect(v, &PracticeView::translationSettingsRequested, this, [this] { showSettings(SettingsDialog::TranslationTab); });
        connect(v, &PracticeView::contextRequested, this, &MainWindow::showContextDialog);
        connect(v, &PracticeView::wordSaved, this, &MainWindow::defineInContext);
        // Each flashcard gone through counts in Statistics (Flashcards Gone Through).
        connect(v, &PracticeView::cardGoneThrough, this, [this] { core::ReadingLog(m_library).addPractised(QDate::currentDate()); });
    }
    m_start->setPracticeCount([this] { return m_words->count(); });
    m_stack->addWidget(m_start);
    m_stack->addWidget(m_reader);
    m_librarySearch = new LibrarySearchView(m_library);
    m_stack->addWidget(m_librarySearch);
    m_statistics = new StatisticsView(m_library, m_settings);
    m_stack->addWidget(m_statistics);
    connect(m_statistics, &StatisticsView::settingsChanged, this, &MainWindow::saveSettingsSoon);
    m_stack->setCurrentWidget(m_start);   // the library first, whatever order the screens were added in
    // Full Screen in the header of every screen, as in the reader's (the owner's request, 2026-12-28: turned on in a book,
    // it couldn't be turned off from the library). In full screen it says so in words.
    for (QWidget* screen : {static_cast<QWidget*>(m_start), static_cast<QWidget*>(m_practice), static_cast<QWidget*>(m_librarySearch),
                            static_cast<QWidget*>(m_statistics)}) {
        auto* bar = screen->findChild<QWidget*>(QStringLiteral("Bar"));
        if (!bar || !bar->layout()) continue;
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("Icon"));
        b->setMinimumSize(36, 36);
        b->setIconSize(QSize(20, 20));
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        b->setText(tr("Leave Full Screen"));
        b->setProperty("testId", "screenFullScreen");
        bar->layout()->addWidget(b);
        connect(b, &QToolButton::clicked, this, &MainWindow::toggleFullScreen);
        m_fullButtons << b;
    }
    // The screens, and the Getting Started guide beside them on the right when it is open.
    m_body = new QWidget;
    m_bodyLay = new QHBoxLayout(m_body);
    m_bodyLay->setContentsMargins(0, 0, 0, 0);
    m_bodyLay->setSpacing(0);
    m_bodyLay->addWidget(m_stack, 1);
    m_help = new HelpPanel;
    m_help->setMinimumWidth(0);
    m_help->setMaximumWidth(420);
    m_help->hide();
    m_bodyLay->addWidget(m_help);
    // Its size decides where the guide goes (placeHelp, from eventFilter: the app's filter). Below it, across the whole
    // window: the bar of the audiobook that plays.
    auto* central = new QWidget;
    m_centralLay = new QVBoxLayout(central);
    m_centralLay->setContentsMargins(0, 0, 0, 0);
    m_centralLay->setSpacing(0);
    m_centralLay->addWidget(m_body, 1);
    setCentralWidget(central);
    connect(m_help, &HelpPanel::closeRequested, this, [this] { setHelpVisible(false); });
    connect(m_stack, &QStackedWidget::currentChanged, this, [this] {
        if (helpVisible()) QTimer::singleShot(0, this, &MainWindow::placeHelp);   // below the new screen's top bar
    });
    connect(m_reader, &ReaderView::rightPanelOpened, this, [this] {
        if (helpVisible()) setHelpVisible(false);
    });
    connect(m_help, &HelpPanel::commandRequested, this, [this](const QString& id) { runCommand(id); });
    m_palette = new CommandPalette(m_stack);
    m_imageViewer = new ImageViewer(m_stack);
    // The theme list belongs to the window, not to its body: previews restyle the body only, never the list.
    m_themePicker = new ThemePicker(this);
    connect(m_themePicker, &ThemePicker::previewRequested, this, &MainWindow::previewTheme);
    connect(m_themePicker, &ThemePicker::chosen, this, &MainWindow::chooseTheme);
    connect(m_reader, &ReaderView::themeChosen, this, &MainWindow::chooseTheme);
    connect(m_reader, &ReaderView::appearanceChanged, this, &MainWindow::saveSettingsSoon);
    connect(m_reader, &ReaderView::moreThemesRequested, this, [this](const QPoint& p) { m_themePicker->showFor(m_settings.theme, p); });
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (m_settings.theme == QLatin1String("system")) showTheme(Theme::forChoice(QStringLiteral("system")), false);
    });

    m_settingsTimer = new QTimer(this);
    m_settingsTimer->setSingleShot(true);
    m_settingsTimer->setInterval(400);
    connect(m_settingsTimer, &QTimer::timeout, this, &MainWindow::saveSettingsNow);

    connect(m_engine, &core::BookEngine::opened, this, &MainWindow::onOpened);
    connect(m_engine, &core::BookEngine::openFailed, this, &MainWindow::onOpenFailed);
    connect(m_start, &LibraryView::openRequested, this, &MainWindow::openBook);
    connect(m_start, &LibraryView::settingsLinkClicked, this, &MainWindow::changeDataFolder);
    connect(m_start, &LibraryView::settingsChanged, this, &MainWindow::saveSettingsSoon);
    // A book's title edited (Edit Details…): the open book shows it at once; the other devices get it at the next sync.
    connect(m_start, &LibraryView::detailsChanged, this, [this](int id) {
        if (isReading() && m_reader->bookId() == id) {
            const QString title = bookTitle(id, QString());
            m_reader->setBookTitle(title);
            setWindowTitle(title + QStringLiteral(" – ") + QStringLiteral(APP_DISPLAY_NAME));
        }
        syncIfAutomatic();
    });
    connect(m_start, &LibraryView::markedUnread, this, &MainWindow::syncIfAutomatic);
    connect(m_start, &LibraryView::bookSynced, this, &MainWindow::syncIfAutomatic);
    connect(m_start, &LibraryView::audiobookRequested, this, &MainWindow::openAudiobook);
    connect(m_start, &LibraryView::audiobookLeft, this, &MainWindow::showPlayerBar);
    connect(m_stack, &QStackedWidget::currentChanged, this, &MainWindow::showPlayerBar);
    // Folders kept on this computer only: their list is opened when there is one.
    m_start->setCatalog([this] { return openCatalog(); });
    connect(m_start, &LibraryView::localFoldersChanged, this, [this] {
        if (m_settingsDialog) m_settingsDialog->fillLibraryFolders();
    });
    // The library's folders: books put there since the last start are added (quietly when there are none).
    if (interactive) QTimer::singleShot(400, m_start, &LibraryView::checkFolders);
    m_start->setPrompt([this](const QString& title, const QString& placeholder, std::function<QString(const QString&)> accept) {
        m_palette->showPrompt(title, placeholder, std::move(accept));
    });
    m_start->setConfirm([this](const QString& title, const QString& text) {
        // Tests and the screenshot mode never show a dialog.
        return !m_interactive || QMessageBox::question(this, title, text) == QMessageBox::Yes;
    });
    connect(m_reader, &ReaderView::settingsLinkClicked, this, &MainWindow::changeDataFolder);
    connect(m_reader, &ReaderView::libraryRequested, this, &MainWindow::showLibrary);
    connect(m_reader, &ReaderView::fullScreenRequested, this, &MainWindow::toggleFullScreen);
    connect(m_reader, &ReaderView::translationSettingsRequested, this, [this] { showSettings(SettingsDialog::TranslationTab); });
    connect(m_reader, &ReaderView::recentlyDeletedRequested, this, &MainWindow::showRecentlyDeleted);
    connect(m_start, &LibraryView::practiceRequested, this, [this] { showPractice(); });
    connect(m_start, &LibraryView::librarySearchRequested, this, [this](const QString& q) { showLibrarySearch(q); });
    connect(m_start, &LibraryView::latestBookmarkRequested, this, &MainWindow::goToLatestBookmark);
    connect(m_reader, &ReaderView::latestBookmarkRequested, this, &MainWindow::goToLatestBookmark);
    connect(m_librarySearch, &LibrarySearchView::backRequested, this, [this] {
        QWidget* to = m_beforeLibrarySearch == m_reader && m_engine->isOpen() ? static_cast<QWidget*>(m_reader) : static_cast<QWidget*>(m_start);
        m_stack->setCurrentWidget(to);
        if (to == m_start) m_start->refresh();
        else m_reader->pages()->setFocus();
    });
    connect(m_statistics, &StatisticsView::backRequested, this, [this] {
        QWidget* to = m_beforeStatistics == m_reader && m_engine->isOpen() ? static_cast<QWidget*>(m_reader) : static_cast<QWidget*>(m_start);
        m_stack->setCurrentWidget(to);
        if (to == m_start) m_start->refresh();
        else m_reader->pages()->setFocus();
    });
    connect(m_statistics, &StatisticsView::openBookRequested, this, [this](int bookId) {
        const core::LibraryBook b = m_library ? m_library->book(bookId) : core::LibraryBook();
        if (b.id && QFileInfo::exists(b.path)) openBook(b.path);
    });
    connect(m_librarySearch, &LibrarySearchView::openRequested, this, [this](int bookId, const QString& path, int spine, int start, int end) {
        m_pendingJump = {QString(), spine, start, end};
        if (m_engine->isOpen() && m_reader->bookId() == bookId) {
            m_stack->setCurrentWidget(m_reader);
            applyPendingJump();
        } else {
            openBook(path);
        }
    });
    connect(m_practice, &PracticeView::settingsChanged, this, &MainWindow::saveSettingsSoon);
    connect(m_practiceSide, &PracticeView::settingsChanged, this, &MainWindow::saveSettingsSoon);
    // Words added or taken away in one Practice (Add Missing Highlights): the other shows them too.
    connect(m_practice, &PracticeView::wordsChanged, m_practiceSide, &PracticeView::refresh);
    connect(m_practiceSide, &PracticeView::wordsChanged, m_practice, &PracticeView::refresh);
    // Show in Book from the workspace: the same book jumps there, beside the workspace.
    connect(m_practiceSide, &PracticeView::showInBookRequested, m_practice, &PracticeView::showInBookRequested);
    // Show Beside the Book (the full window's button): back to the book, Practice beside it on the same tab.
    connect(m_practice, &PracticeView::besideBookRequested, this, [this] {
        if (!m_engine->isOpen()) return;
        const bool list = m_practice->page() == PracticeView::ListPage;
        const bool cards = m_practice->page() == PracticeView::CardPage && m_practice->inSession();
        m_stack->setCurrentWidget(m_reader);
        m_reader->setPracticeVisible(true);
        if (list) m_practiceSide->showList();
        // The cards go on beside the book, at the same card and side.
        if (cards) m_practiceSide->takeSessionFrom(m_practice);
        m_reader->pages()->setFocus();
    });
    connect(m_practice, &PracticeView::backRequested, this, [this] {
        QWidget* to = m_beforePractice == m_reader && m_engine->isOpen() ? static_cast<QWidget*>(m_reader) : static_cast<QWidget*>(m_start);
        m_stack->setCurrentWidget(to);
        if (to == m_start) m_start->refresh();
        else m_reader->pages()->setFocus();
    });
    connect(m_practice, &PracticeView::showInBookRequested, this, [this](int bookId, const QString& cfi, int spine, int start, int end) {
        const core::LibraryBook b = m_library ? m_library->book(bookId) : core::LibraryBook();
        if (b.id == 0 || !QFileInfo::exists(b.path)) {
            m_start->setMessage(tr("That book's file wasn't found."));
            m_stack->setCurrentWidget(m_start);
            return;
        }
        m_pendingJump = {cfi, spine, start, end};
        m_reader->setPracticeMaximized(false);   // the page, to see the word on
        if (m_engine->isOpen() && m_reader->bookId() == bookId) {
            m_stack->setCurrentWidget(m_reader);
            applyPendingJump();
        } else {
            openBook(b.path);
        }
    });
    connect(m_reader, &ReaderView::imageRequested, this, [this](const QString& path) {
        QImage img;
        img.loadFromData(m_engine->resource(path));
        m_imageViewer->showImage(img);
    });

    m_start->setSettingsNotKept(appdata::isTemporary());
    m_reader->setSettingsNotKept(appdata::isTemporary());

    // Sync with the user's own Google Drive (Settings > Sync).
    auto* google = new core::WebAccess(this);   // of its own: giving a sync up touches nothing else
    m_googleAccount = new core::google::DesktopSignIn(google, this);
    m_drive = new core::google::DriveAppFolder(google, m_googleAccount, this);
    m_sync = new core::SyncController(m_library, m_drive, this);
    m_sync->setRetries(core::SyncController::usualRetries());
#ifdef Q_OS_WIN
    m_sync->engine().setDevice(SyncPanel::deviceName(m_settings), QStringLiteral("windows"));
#else
    m_sync->engine().setDevice(SyncPanel::deviceName(m_settings), QStringLiteral("linux"));
#endif
    m_openBrowser = [this](const QUrl& url) {
        if (m_interactive) QDesktopServices::openUrl(url);
    };
    connect(m_sync, &core::SyncController::finished, this, &MainWindow::onSynced);
    // The books themselves: uploaded once, downloaded when opened (or all, by a setting), after each sync.
    m_bookFiles = new core::BookFiles(m_library, m_drive, this);
    m_bookFiles->setFolder(QDir(appdata::folder()).filePath(QStringLiteral("Books from Google Drive")));
    m_bookFiles->setUploads(m_settings.syncUploadBooks);
    m_bookFiles->setDownloadAll(m_settings.syncDownloadAll);
    // While a book is open, books and covers don't move: the connection is the reading's and the translations' (the
    // owner's request, 2026-12-07: Gemini timed out while books were uploading). They move again in the library.
    connect(m_stack, &QStackedWidget::currentChanged, m_bookFiles, [this] { m_bookFiles->setPaused(m_engine->isOpen()); });
    m_start->setBookFiles(m_bookFiles, [this] { return m_googleAccount->signedIn(); });
    connect(m_sync, &core::SyncController::finished, this, [this](const core::sync::MergeResult& r) {
        if (!r.ok && m_sync->lastListing().isEmpty()) return;
        m_bookFiles->update(m_sync->lastListing());
        m_start->refreshSoon();   // the books only on Drive say so now, with their size
    });
    connect(m_bookFiles, &core::BookFiles::coverArrived, this, [this] { m_start->refreshSoon(); });
    connect(m_googleAccount, &core::google::AccessTokens::signedInChanged, this, [this] {
        if (!m_googleAccount->signedIn()) m_bookFiles->cancel();
        m_start->refresh();
    });
    m_syncTimer = new QTimer(this);
    m_syncTimer->setInterval(kSyncEveryMs);
    connect(m_syncTimer, &QTimer::timeout, this, &MainWindow::syncIfAutomatic);
    m_syncTimer->start();
    // The place read goes to the other devices soon after the reading stops, not at the next 5 minutes (the owner's
    // report, 2026-12-04: read on the computer, then the phone didn't open at the newest page), and at once when the
    // app is left (another program, the screen locked) with a place not sent yet.
    m_placeSyncTimer = new QTimer(this);
    m_placeSyncTimer->setSingleShot(true);
    m_placeSyncTimer->setInterval(kPlaceSyncMs);
    connect(m_placeSyncTimer, &QTimer::timeout, this, &MainWindow::syncIfAutomatic);
    connect(m_reader, &ReaderView::placeSaved, m_placeSyncTimer, qOverload<>(&QTimer::start));
    connect(m_reader, &ReaderView::wordSaved, this, &MainWindow::defineInContext);
    // Back after a while away (reading on the phone, say): a sync at once, and a later place read elsewhere meanwhile is
    // gone to, as when the book opens.
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            const bool wasAway = m_awaySince.isValid() && m_awaySince.elapsed() >= m_awayMs;
            m_awaySince.invalidate();
            if (!wasAway) return;
            if (isReading()) m_reader->cameBack();
            if (m_sync && m_settings.syncAuto) m_sync->cameBack();   // the laptop may have slept
            syncIfAutomatic();
            return;
        }
        if (!m_awaySince.isValid()) m_awaySince.start();
        if (!isReading()) return;
        m_reader->savePendingPlace();
        if (m_placeSyncTimer->isActive()) syncIfAutomatic();
    });
    connect(this, &MainWindow::bookShown, this, &MainWindow::syncIfAutomatic);
    if (m_interactive) QTimer::singleShot(3000, this, &MainWindow::syncIfAutomatic);

    applyTranslationSettings();
    buildCommands();
    buildMenus();
    syncChecks();
    showTheme(Theme::forChoice(m_settings.theme), false);

    if (!m_settings.geometry.isEmpty()) {
        restoreGeometry(m_settings.geometry);
    } else {
        const QRect avail = screen() ? screen()->availableGeometry() : QRect(0, 0, 1280, 800);
        resize(qMin(1280, avail.width() - 80), qMin(860, avail.height() - 80));
    }
}

MainWindow::~MainWindow() = default;

bool MainWindow::eventFilter(QObject* o, QEvent* e)
{
    // The window's body changed size: the guide beside the screen or over it (placeHelp).
    if (o == m_body && e->type() == QEvent::Resize && m_help && m_help->isVisible()) {
        QTimer::singleShot(0, this, &MainWindow::placeHelp);
        return false;
    }
    // Every menu shows its items' tooltips (Qt's menus hide them unless asked): above all why an item is greyed out
    // (the owner's request, 2026-11-26).
    if (e->type() == QEvent::Polish)
        if (auto* m = qobject_cast<QMenu*>(o)) m->setToolTipsVisible(true);
    // A right-click on a command in one of the menus: its shortcut changed there and then (the owner's request,
    // 2026-12-13); the command itself doesn't run.
    // While a command's shortcut menu is open, the menu under it doesn't hear the pointer leave: its row stays marked.
    if (e->type() == QEvent::Leave && m_shortcutMenuMade && o == m_shortcutMenuMade->parent()) return true;
    if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::ContextMenu) {
        auto* menu = qobject_cast<QMenu*>(o);
        if (menu && menu->property("commandMenu").toBool()) {
            if (e->type() == QEvent::ContextMenu) return true;   // the mouse's release does it (once)
            auto* me = static_cast<QMouseEvent*>(e);
            if (me->button() == Qt::RightButton) {
                Command* found = nullptr;
                if (QAction* a = menu->actionAt(me->position().toPoint()))
                    for (auto& c : m_commands)
                        if (c->action == a) found = c.get();
                if (!found) return false;
                if (e->type() == QEvent::MouseButtonRelease) {
                    QMenu* keys = shortcutMenu(found, menu);
                    // The command's row stays highlighted while its shortcut menu is open (the owner's report,
                    // 2026-12-13: "as soon as I right-click, the highlighted row goes away"): the pointer leaving
                    // for the small menu is kept from the menu under it (the Leave below), and the row is marked.
                    if (m_shortcutMenuMade) m_shortcutMenuMade->deleteLater();
                    m_shortcutMenuMade = keys;
                    menu->setActiveAction(found->action);
                    if (!m_interactive) return true;   // tests: made, never opened (they trigger its actions)
                    const QAction* chosen = keys->exec(me->globalPosition().toPoint());
                    m_shortcutMenuMade = nullptr;
                    keys->deleteLater();
                    // Something chosen: the menus close (Change Shortcut… opens its window next).
                    if (chosen)
                        while (QWidget* open = QApplication::activePopupWidget()) open->close();
                }
                return true;
            }
        }
    }
    // A mouse button set as a shortcut (Settings > Keyboard Shortcuts > Mouse), pressed anywhere in this window.
    if (e->type() != QEvent::MouseButtonPress && e->type() != QEvent::MouseButtonDblClick) return false;
    auto* w = qobject_cast<QWidget*>(o);
    if (!w || w->window() != this) return false;
    auto* me = static_cast<QMouseEvent*>(e);
    const QString binding = mouse_shortcut::fromEvent(me->button(), me->modifiers());
    if (binding.isEmpty()) return false;
    for (auto& c : m_commands)
        if (c->mouse == binding) {
            if (c->isEnabled()) c->run();
            return true;
        }
    return false;
}

void MainWindow::addCommand(const QString& id, const QString& label, const QKeySequence& key, std::function<void()> run,
                            std::function<bool()> enabled, const QString& hint)
{
    auto c = std::make_unique<Command>();
    c->id = id;
    c->label = label;
    c->hint = hint;
    c->shortcut = key;
    c->defaultShortcut = key;

    c->run = std::move(run);
    c->enabled = std::move(enabled);
    c->action = new QAction(label, this);
    if (!c->shortcut.isEmpty()) c->action->setShortcut(c->shortcut);
    c->action->setShortcutContext(Qt::WindowShortcut);
    Command* raw = c.get();
    connect(c->action, &QAction::triggered, this, [raw] {
        if (raw->isEnabled() && raw->run) raw->run();
    });
    addAction(c->action);
    m_commands.push_back(std::move(c));
}

void MainWindow::buildCommands()
{
    auto reading = [this] { return isReading(); };
    addCommand(QStringLiteral("commands"), tr("Show Commands"), QKeySequence(Qt::CTRL | Qt::Key_K), [this] {
        std::vector<Command*> list;
        for (auto& c : m_commands)
            if (c->id != QLatin1String("commands")) list.push_back(c.get());
        m_palette->setCommands(list);
        m_palette->showCommands();
    });
    addCommand(QStringLiteral("open"), tr("Open Book…"), QKeySequence::Open, [this] { chooseBook(); });
    addCommand(QStringLiteral("library"), tr("Go to Library"), QKeySequence(Qt::CTRL | Qt::Key_L), [this] { showLibrary(); }, reading);
    auto inLibrary = [this] { return m_stack->currentWidget() == m_start; };
    addCommand(QStringLiteral("add-books"), tr("Add Books…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O), [this] {
        showLibrary();
        if (m_interactive) m_start->chooseFilesToAdd();
    }, nullptr, tr("Add EPUB files to the library. They stay where they are."));
    addCommand(QStringLiteral("add-audiobooks"), tr("Add Audiobooks Folder…"), QKeySequence(), [this] {
        if (m_interactive) m_start->chooseAudiobooksToAdd();
    }, nullptr, tr("A folder of audiobooks: listed under Audiobooks in the library, on this computer only."));
    auto audiobook = [this] { return m_audio != nullptr && !m_audio->path().isEmpty(); };
    addCommand(QStringLiteral("audiobook"), tr("Show the Audiobook"), QKeySequence(), [this] {
        if (!m_audio) return;
        showLibrary();
        m_start->showAudiobook(true);
        showPlayerBar();
    }, audiobook, tr("The page of the audiobook that is open: its chapters, speed and sleep timer."));
    addCommand(QStringLiteral("audiobook-play"), tr("Play or Pause the Audiobook"), QKeySequence(Qt::Key_MediaTogglePlayPause), [this] {
        if (m_audio) m_audio->toggle();
    }, audiobook, tr("Works in every screen, while reading too."));
    addCommand(QStringLiteral("add-folder"), tr("Add Folder…"), QKeySequence(), [this] {
        showLibrary();
        if (m_interactive) m_start->chooseFolderToAdd();
    }, nullptr, tr("Add every EPUB file in a folder and its subfolders."));
    addCommand(QStringLiteral("new-collection"), tr("New Collection…"), QKeySequence(), [this] { m_start->newCollection(); }, inLibrary);
    addCommand(QStringLiteral("library-grid"), tr("Show Covers"), QKeySequence(), [this] { m_start->setListMode(false); saveSettingsSoon(); }, inLibrary);
    addCommand(QStringLiteral("library-list"), tr("Show List"), QKeySequence(), [this] { m_start->setListMode(true); saveSettingsSoon(); }, inLibrary);
    addCommand(QStringLiteral("contents"), tr("Show or Hide Contents"), QKeySequence(Qt::CTRL | Qt::Key_T),
               [this] { m_reader->setContentsVisible(!m_reader->contentsVisible()); saveSettingsSoon(); }, reading);
    addCommand(QStringLiteral("goto"), tr("Go to Page or Percent…"), QKeySequence(Qt::CTRL | Qt::Key_G), [this] {
        m_palette->showPrompt(tr("Go to Page or Percent"), tr("Page number, or a percentage such as 45%"),
                              [this](const QString& t) { return m_reader->goToPageOrPercent(t); });
    }, reading);
    // The place in the book set by hand (the owner's request, 2026-12-17): the place otherwise never goes back.
    addCommand(QStringLiteral("set-place"), tr("Set My Place Here"), QKeySequence(), [this] { m_reader->setPlaceHere(); }, reading,
               tr("This book opens at this page from now on, on your other devices too, also when you have read further."));
    addCommand(QStringLiteral("back"), tr("Back"), QKeySequence(Qt::ALT | Qt::Key_Left), [this] { m_reader->goBack(); },
               [this] { return isReading() && m_reader->canGoBack(); }, tr("Return to where you were before the last jump."));
    // No keys of their own (the arrow keys turn pages already): for a mouse button, or a key of one's choosing.
    addCommand(QStringLiteral("next-page"), tr("Next Page"), QKeySequence(), [this] { m_reader->pages()->nextScreen(); }, reading);
    addCommand(QStringLiteral("previous-page"), tr("Previous Page"), QKeySequence(), [this] { m_reader->pages()->previousScreen(); }, reading);
    addCommand(QStringLiteral("next-chapter"), tr("Next Chapter"), QKeySequence(Qt::CTRL | Qt::Key_PageDown), [this] { m_reader->nextChapter(); }, reading);
    addCommand(QStringLiteral("previous-chapter"), tr("Previous Chapter"), QKeySequence(Qt::CTRL | Qt::Key_PageUp),
               [this] { m_reader->previousChapter(); }, reading);
    addCommand(QStringLiteral("book-start"), tr("Go to Beginning of Book"), QKeySequence(Qt::CTRL | Qt::Key_Home),
               [this] { m_reader->jumpTo({0, 0}); }, reading);
    addCommand(QStringLiteral("copy"), tr("Copy"), QKeySequence::Copy, [this] {
        const QString t = m_reader->pages()->selectedText();
        if (!t.isEmpty()) QApplication::clipboard()->setText(t);
    }, [this] { return isReading() && m_reader->pages()->hasSelection(); });
    addCommand(QStringLiteral("larger"), tr("Larger Text"), QKeySequence(Qt::CTRL | Qt::Key_Equal), [this] { changeTextSize(10); }, nullptr,
               tr("While reading: larger text (also Ctrl+wheel over the page). In the library: larger covers."));
    addCommand(QStringLiteral("smaller"), tr("Smaller Text"), QKeySequence(Qt::CTRL | Qt::Key_Minus), [this] { changeTextSize(-10); }, nullptr,
               tr("While reading: smaller text. In the library: smaller covers."));
    addCommand(QStringLiteral("default-size"), tr("Default Text Size"), QKeySequence(Qt::CTRL | Qt::Key_0), [this] { changeTextSize(0); }, nullptr,
               tr("While reading: the default text size. In the library: the default cover size."));
    addCommand(QStringLiteral("wider-margins"), tr("Wider Margins"), QKeySequence(Qt::CTRL | Qt::Key_BracketRight), [this] { m_reader->stepMargins(16); },
               reading, tr("More space left and right of the text (also Ctrl+Shift+wheel over the page)."));
    addCommand(QStringLiteral("narrower-margins"), tr("Narrower Margins"), QKeySequence(Qt::CTRL | Qt::Key_BracketLeft), [this] { m_reader->stepMargins(-16); },
               reading, tr("Less space left and right of the text."));
    addCommand(QStringLiteral("default-margins"), tr("Default Margins"), QKeySequence(), [this] { m_reader->stepMargins(0); }, reading);
    addCommand(QStringLiteral("columns-one"), tr("One Column"), QKeySequence(), [this] { setColumns(QStringLiteral("one")); });
    addCommand(QStringLiteral("columns-two"), tr("Two Columns"), QKeySequence(), [this] { setColumns(QStringLiteral("two")); });
    addCommand(QStringLiteral("columns-auto"), tr("Automatic Columns"), QKeySequence(), [this] { setColumns(QStringLiteral("auto")); },
               nullptr, tr("Two columns when the window is wide enough."));
    addCommand(QStringLiteral("appearance"), tr("Text and Layout…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A), [this] { m_reader->showAppearancePanel(); },
               reading, tr("Font, text size, spacing, margins, page width, columns."));
    addCommand(QStringLiteral("themes"), tr("Choose Theme…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_T), [this] {
        m_themePicker->showFor(m_settings.theme, QPoint(width() - 8, 56));
    });
    addCommand(QStringLiteral("fullscreen"), tr("Full Screen"), QKeySequence(Qt::Key_F11), [this] { toggleFullScreen(); });
    addCommand(QStringLiteral("data-folder"), tr("Change App Data Folder…"), QKeySequence(), [this] { changeDataFolder(); });
    addCommand(QStringLiteral("about"), tr("About Biblioglot"), QKeySequence(), [this] { about(); });
    addCommand(QStringLiteral("quit"), tr("Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); });
    // The Settings menu opens the Settings window at each of its tabs (no "Settings…" inside Settings).
    addCommand(QStringLiteral("settings"), tr("General…"), QKeySequence(Qt::CTRL | Qt::Key_Comma),
               [this] { showSettings(SettingsDialog::GeneralTab); }, nullptr,
               tr("The app data folder, the library's folders, and resetting text and layout."));
    addCommand(QStringLiteral("audio-settings"), tr("Audio…"), QKeySequence(), [this] { showSettings(SettingsDialog::AudioTab); },
               nullptr, tr("The speed, volume and voice for Hear Pronunciation and Read Aloud."));
    // Every page of the Settings window has its entry in the Settings menu (2026-12-13).
    addCommand(QStringLiteral("reading-settings"), tr("Reading…"), QKeySequence(), [this] { showSettings(SettingsDialog::ReadingTab); },
               nullptr, tr("Page turns, text and layout, and what joins the Word List while reading."));
    addCommand(QStringLiteral("sync-settings"), tr("Sync…"), QKeySequence(), [this] { showSettings(SettingsDialog::SyncTab); },
               nullptr, tr("The reading place, notes and words kept the same on every device, through Google Drive."));
    addCommand(QStringLiteral("translate"), tr("Translate Selection"), QKeySequence(Qt::CTRL | Qt::Key_E), [this] { m_reader->translateSelection(); },
               [this] { return isReading() && m_reader->pages()->hasSelection(); }, tr("Shows the translation pop-up for the selected text."));
    addCommand(QStringLiteral("explain"), tr("Explain This Sentence"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E), [this] { m_reader->explainSelection(); },
               [this] { return isReading() && m_reader->pages()->hasSelection(); },
               tr("The selected sentence in %1, with notes on its grammar and idioms.").arg(core::languages::displayName(core::languages::readerLanguage())));
    addCommand(QStringLiteral("book-offline"), tr("Keep This Book Offline"), QKeySequence(), [this] {
        m_reader->setBookOffline(!m_reader->bookIsOffline());
        if (m_settingsDialog) m_settingsDialog->refreshOfflineBooks();
    }, [this] { return isReading() && m_settings.useGemini; },
       tr("Text from this book is never sent to Gemini; the engines on this computer still answer."));
    if (Command* c = command(QStringLiteral("book-offline"))) c->action->setCheckable(true);
    addCommand(QStringLiteral("pages-right-to-left"), tr("Pages Right to Left"), QKeySequence(), [this] {
        m_reader->setPagesRightToLeft(!m_reader->pagesRightToLeft());
        syncChecks();
        saveSettingsSoon();
    }, reading, tr("For manga: the left edge and the Left key turn to the next page."));
    if (Command* c = command(QStringLiteral("pages-right-to-left"))) c->action->setCheckable(true);
    addCommand(QStringLiteral("import-kindle"), tr("Import Highlights…"), QKeySequence(), [this] { importKindle(); }, reading,
               tr("Highlights, notes and bookmarks into this book: from a Kindle (Bookcision's JSON or My Clippings.txt), or "
                  "from a Notebook export (Markdown, plain text, CSV, TSV or JSON)."));
    addCommand(QStringLiteral("recently-deleted"), tr("Recently Deleted…"), QKeySequence(), [this] { showRecentlyDeleted(); }, {},
               tr("Highlights, notes and bookmarks deleted here or on your other devices, to restore."));
    addCommand(QStringLiteral("search-book"), tr("Search This Book…"), QKeySequence(Qt::CTRL | Qt::Key_F), [this] {
        m_reader->openSearch(m_reader->pages()->hasSelection() ? m_reader->pages()->selectedText() : QString());
    }, reading, tr("Every place a word or phrase appears, with its page."));
    addCommand(QStringLiteral("search-library"), tr("Search All Books…"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F), [this] {
        // From the library: what is typed in its title search (the Search Inside Books button did that until 2026-12-13).
        if (m_stack->currentWidget() == m_start) showLibrarySearch(m_start->searchText());
        else showLibrarySearch(isReading() && m_reader->pages()->hasSelection() ? m_reader->pages()->selectedText() : QString());
    }, nullptr, tr("A word or phrase in the text of every book in the library."));
    addCommand(QStringLiteral("read-aloud"), tr("Read Aloud"), QKeySequence(), [this] {
        if (m_reader->isReadingAloud()) m_reader->stopReadingAloud();
        else m_reader->readSelectionAloud();
    }, reading, tr("Reads the selected words aloud in the book's language; again stops it."));
    addCommand(QStringLiteral("bookmark"), tr("Bookmark This Page"), QKeySequence(Qt::CTRL | Qt::Key_D), [this] { m_reader->toggleBookmark(); },
               reading, tr("Adds a bookmark, or removes the one on this page."));
    // The bookmark added last, in any book, from anywhere (the owner's request, 2026-11-25).
    addCommand(QStringLiteral("latest-bookmark"), tr("Go to Latest Bookmark"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D),
               [this] { goToLatestBookmark(); }, nullptr, tr("Opens the book with the bookmark you added last, at its page."));
    addCommand(QStringLiteral("notebook"), tr("Show or Hide Notebook"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N),
               [this] { m_reader->setNotebookVisible(!m_reader->notebookVisible()); saveSettingsSoon(); }, reading,
               tr("The book's highlights, notes and bookmarks."));
    // While reading: the practice workspace beside the page, on or off; elsewhere: Practice in the whole window.
    addCommand(QStringLiteral("practice"), tr("Practice Words"), QKeySequence(Qt::CTRL | Qt::Key_P), [this] {
        if (isReading()) m_reader->setPracticeVisible(!m_reader->practiceVisible());
        else showPractice();
    }, nullptr,
               tr("Flashcards of the words you looked up. While reading, they open beside the page."));
    // The practice panel's width as it was at first (the owner's request, 2026-11-28); also its edge double-clicked.
    addCommand(QStringLiteral("practice-width"), tr("Default Practice Panel Width"), QKeySequence(), [this] {
        m_reader->resetPracticeWidth();
        saveSettingsSoon();
    }, nullptr, tr("The practice panel beside the page back to its usual width."));
    // Named for the reader's language ("Show English Alongside"; for a Spanish reader, Spanish).
    const QString mine = core::languages::displayName(core::languages::readerLanguage());
    addCommand(QStringLiteral("bilingual"), tr("Show %1 Alongside").arg(mine), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B), [this, mine] {
        // A work in progress for now (the owner's decision, 2026-12-20: it asks Gemini once for every page shown, too
        // much for the free plan; "leave it in the app but when you click the button ... put a pop-up message saying
        // this is a work in progress and doesn't work yet"): the command stays, and only says so.
        if (!ReaderView::alongsideReady()) {
            syncChecks();   // not ticked
            sayWorkInProgress(tr("Show %1 Alongside").arg(mine));
            return;
        }
        m_reader->setBilingualVisible(!m_reader->bilingualVisible());
        syncChecks();
        saveSettingsSoon();
    }, [this] { return isReading(); }, tr("The %1 of every paragraph on the page, in a panel beside it (Gemini or LM Studio).").arg(mine));
    command(QStringLiteral("bilingual"))->action->setCheckable(true);
    addCommand(QStringLiteral("statistics"), tr("Statistics"), QKeySequence(), [this] { showStatistics(); }, nullptr,
               tr("Time read, days in a row, books finished, words and reviews."));
    addCommand(QStringLiteral("word-list"), tr("Word List"), QKeySequence(), [this] { showPractice(true); }, nullptr,
               tr("Every word you looked up, with its meaning."));
    addCommand(QStringLiteral("translation-settings"), tr("Translation…"), QKeySequence(),
               [this] { showSettings(SettingsDialog::TranslationTab); }, nullptr, tr("Gemini key, LM Studio model, offline dictionary."));
    // The translation switches, also in Settings > Translation: each engine on its own, and offline only.
    auto toggle = [this](const char* id, const QString& label, bool Settings::*field, const QString& hint) {
        addCommand(QString::fromLatin1(id), label, QKeySequence(), [this, field] {
            m_settings.*field = !(m_settings.*field);
            translationOptionsChanged();
        }, nullptr, hint);
        command(QString::fromLatin1(id))->action->setCheckable(true);
    };
    toggle("translate-on-select", tr("Translate When Text Is Selected"), &Settings::translateOnSelect,
           tr("Off: selecting only selects. Right-click > Translate, or Ctrl+E."));
    toggle("use-gemini", tr("Use Gemini (Online)"), &Settings::useGemini,
           tr("Google's Gemini, asked first. The only engine that sends text over the internet: off, nothing is sent."));
    addCommand(QStringLiteral("gemini-explain-only"), tr("Use Gemini Only for Explain This Sentence"), QKeySequence(), [this] {
        m_settings.geminiExplainOnly = !m_settings.geminiExplainOnly;
        translationOptionsChanged();
    }, [this] { return m_settings.useGemini; },
       tr("Words, passages and the paragraphs alongside come from the engines after Gemini (the offline dictionaries "
          "and translator, or LM Studio when it's on)."));
    command(QStringLiteral("gemini-explain-only"))->action->setCheckable(true);
    toggle("use-lm-studio", tr("Use LM Studio (This Computer)"), &Settings::useLmStudio, tr("Asked when Gemini can't answer, or takes too long (Settings > Translation)."));
    toggle("use-dictionary", tr("Use the Offline Dictionary"), &Settings::useDictionary, tr("Single words, when nothing before it in the list answers."));
    toggle("use-offline-translator", tr("Use the Offline Translator"), &Settings::useOfflineTranslator,
           tr("Sentences and pages with no internet, when Gemini and LM Studio can't answer (a download in Settings)."));
    addCommand(QStringLiteral("getting-started"), tr("Getting Started"), QKeySequence(Qt::SHIFT | Qt::Key_F1),
               [this] { setHelpVisible(!helpVisible()); }, nullptr,
               tr("A guide beside the page: every feature and how to use it, common settings, questions and answers."));
    command(QStringLiteral("getting-started"))->action->setCheckable(true);
    addCommand(QStringLiteral("keyboard-shortcuts"), tr("Keyboard Shortcuts…"), QKeySequence(), [this] { showSettings(SettingsDialog::ShortcutsTab); },
               nullptr, tr("Every shortcut, and changing them."));
    applyShortcuts();
    qApp->installEventFilter(this);   // mouse-button shortcuts
}

QString MainWindow::whyUnavailable(const QString& id) const
{
    if (id == QLatin1String("new-collection") || id == QLatin1String("library-grid") || id == QLatin1String("library-list"))
        return tr("Only in the library.");
    if (id == QLatin1String("gemini-explain-only")) return tr("Gemini is off (Settings > Translation).");
    if (id == QLatin1String("audiobook") || id == QLatin1String("audiobook-play")) return tr("Open an audiobook in the library first.");
    if (!isReading()) return tr("Open a book first.");
    if (id == QLatin1String("back")) return tr("Nowhere to go back to yet: Back returns to where you were before a jump (a link, a search result, Go to Page).");
    if (id == QLatin1String("copy") || id == QLatin1String("translate") || id == QLatin1String("explain"))
        return tr("Select some text in the book first.");
    if (id == QLatin1String("book-offline")) return tr("Gemini is off (Settings > Translation): no book's text is sent online.");
    return {};
}

QList<MainWindow::MenuSpec> MainWindow::menuLayout() const
{
    // Groups of their own: reading's look, the translation switches, the Settings window's pages, Help.
    const QStringList look{QStringLiteral("larger"),
                           QStringLiteral("smaller"),
                           QStringLiteral("default-size"),
                           QLatin1Char('>') + tr("Margins") + QStringLiteral("|menuMargins"),
                           QStringLiteral("wider-margins"),
                           QStringLiteral("narrower-margins"),
                           QStringLiteral("default-margins"),
                           QStringLiteral("<"),
                           QLatin1Char('>') + tr("Columns") + QStringLiteral("|menuColumns"),
                           QStringLiteral("columns-one"),
                           QStringLiteral("columns-two"),
                           QStringLiteral("columns-auto"),
                           QStringLiteral("<"),
                           QStringLiteral("appearance"),
                           QStringLiteral("pages-right-to-left"),
                           QStringLiteral("-"),
                           QStringLiteral("@theme")};
    const QStringList translation{QLatin1Char('>') + tr("Translation") + QStringLiteral("|menuTranslation"),
                                  QStringLiteral("translate-on-select"),
                                  QStringLiteral("-"),
                                  QStringLiteral("use-gemini"),
                                  QStringLiteral("gemini-explain-only"),
                                  QStringLiteral("use-lm-studio"),
                                  QStringLiteral("use-dictionary"),
                                  QStringLiteral("use-offline-translator"),
                                  QStringLiteral("-"),
                                  QStringLiteral("book-offline"),
                                  QStringLiteral("<")};
    // One entry for each page of the Settings window, in its order.
    const MenuSpec settings{"menuSettings", tr("&Settings"),
                            {QStringLiteral("settings"), QStringLiteral("reading-settings"), QStringLiteral("translation-settings"),
                             QStringLiteral("audio-settings"), QStringLiteral("keyboard-shortcuts"), QStringLiteral("sync-settings")}};
    const MenuSpec help{"menuHelp", tr("&Help"),
                        {QStringLiteral("getting-started"), QStringLiteral("commands"), QStringLiteral("-"), QStringLiteral("about")}};
    const QString sep = QStringLiteral("-");
    // (A second arrangement, by activity: Library, Book, View, Words, was tried beside this one on 2026-12-13; the
    // owner kept this one.)
    // As most programs (and readers such as Okular and calibre's viewer): File, Edit, View, Go, Tools, Settings, Help.
    // File: getting books in and out; Edit: the selection and finding; View: what shows and how it looks (nothing in it
    // changes the book or the words); Go: moving in the book and to the library; Tools: translating and the words.
    return {
        {"menuFile", tr("&File"),
         {QStringLiteral("open"), QStringLiteral("add-books"), QStringLiteral("add-folder"), QStringLiteral("add-audiobooks"), QStringLiteral("new-collection"), sep,
          QStringLiteral("import-kindle"), QStringLiteral("recently-deleted"), sep, QStringLiteral("quit")}},
        {"menuEdit", tr("&Edit"), {QStringLiteral("copy"), sep, QStringLiteral("search-book"), QStringLiteral("search-library")}},
        {"menuView", tr("&View"),
         QStringList{QStringLiteral("contents"), QStringLiteral("notebook"), QStringLiteral("bilingual"), sep} + look +
             QStringList{sep, QStringLiteral("library-grid"), QStringLiteral("library-list"), sep, QStringLiteral("practice-width"),
                         QStringLiteral("fullscreen")}},
        {"menuGo", tr("&Go"),
         {QStringLiteral("library"), QStringLiteral("audiobook"), sep, QStringLiteral("back"), QStringLiteral("next-page"), QStringLiteral("previous-page"),
          QStringLiteral("next-chapter"), QStringLiteral("previous-chapter"), QStringLiteral("book-start"), QStringLiteral("goto"),
          QStringLiteral("set-place"), sep,
          QStringLiteral("bookmark"), QStringLiteral("latest-bookmark")}},
        {"menuTools", tr("&Tools"),
         QStringList{QStringLiteral("translate"), QStringLiteral("explain"), QStringLiteral("read-aloud"), QStringLiteral("audiobook-play"), sep, QStringLiteral("practice"),
                     QStringLiteral("word-list"), QStringLiteral("statistics"), sep} +
             translation},
        settings,
        help,
    };
}

void MainWindow::watchMenu(QMenu* m)
{
    // A command that can't run now is greyed out while its menu is open; its shortcut keeps working the rest of the
    // time (the command checks again when it runs).
    // Hovering a greyed-out command says why it can't run now (the owner's request, 2026-11-26).
    connect(m, &QMenu::aboutToShow, this, [this] {
        for (auto& c : m_commands) {
            const bool on = c->isEnabled();
            c->action->setEnabled(on);
            c->action->setToolTip(on ? QString() : whyUnavailable(c->id));
        }
        syncChecks();
    });
    connect(m, &QMenu::aboutToHide, this, [this] {
        for (auto& c : m_commands) {
            c->action->setEnabled(true);
            c->action->setToolTip(QString());
        }
    });
    m->setProperty("commandMenu", true);   // a right-click on one of its commands: its shortcut's menu (eventFilter)
}

void MainWindow::rebuildMenus()
{
    buildMenus();
    syncChecks();
    if (m_settingsDialog) m_settingsDialog->reloadShortcuts();   // its list is grouped as the menus are
}

void MainWindow::buildMenus()
{
    QMenuBar* bar = menuBar();
    bar->setNativeMenuBar(false);
    // Again after another layout was chosen: the menus made before go.
    bar->clear();
    for (QMenu* old : bar->findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly)) old->deleteLater();
    m_themeMenu = nullptr;
    for (auto& c : m_commands) {
        c->group.clear();
        c->order = 0;
    }
    int order = 0;
    for (const MenuSpec& spec : menuLayout()) {
        QMenu* top = bar->addMenu(spec.title);
        top->setProperty("testId", spec.testId);
        watchMenu(top);
        const QString topName = QString(spec.title).remove(QLatin1Char('&'));
        QMenu* into = top;
        QString group = topName;
        for (const QString& entry : spec.entries) {
            if (entry == QLatin1String("-")) {
                into->addSeparator();
            } else if (entry.startsWith(QLatin1Char('>'))) {
                // A submenu, one level only: its title and test id.
                const QString title = entry.mid(1).section(QLatin1Char('|'), 0, 0);
                into = top->addMenu(title);
                into->setProperty("testId", entry.section(QLatin1Char('|'), 1).toLatin1().constData());
                watchMenu(into);
                group = topName + QStringLiteral(" ▸ ") + title;
            } else if (entry == QLatin1String("<")) {
                into = top;
                group = topName;
            } else if (entry == QLatin1String("@theme")) {
                m_themeMenu = top->addMenu(tr("Theme"));
                m_themeMenu->setProperty("testId", "menuTheme");
                connect(m_themeMenu, &QMenu::aboutToShow, this, &MainWindow::fillThemeMenu);
                // Pointing at a theme previews it on the window; leaving the menu without choosing puts the saved one back.
                connect(m_themeMenu, &QMenu::aboutToHide, this, [this] { previewTheme(QString()); });
                m_themeMenu->setProperty("commandMenu", true);
                if (Command* c = command(QStringLiteral("themes"))) {
                    c->group = topName + QStringLiteral(" ▸ ") + tr("Theme");
                    c->order = ++order;
                }
            } else if (Command* c = command(entry)) {
                into->addAction(c->action);
                c->group = group;
                c->order = ++order;
            }
        }
    }
    // The commands in no menu (the command list and their keys still run them).
    for (auto& c : m_commands)
        if (c->group.isEmpty()) {
            c->group = tr("Other");
            c->order = ++order;
        }
}

QString MainWindow::changeShortcut(const QString& id, const QKeySequence& keys)
{
    // As Settings > Keyboard Shortcuts does it (the same check for keys taken, the same place they are kept).
    ensureSettingsDialog();
    const QString error = m_settingsDialog->setShortcut(id, keys);
    if (error.isEmpty()) {
        applyShortcuts();
        saveSettingsSoon();
        m_settingsDialog->reloadShortcuts();
    }
    return error;
}

QMenu* MainWindow::shortcutMenu(Command* c, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setProperty("testId", "shortcutMenu");
    const QString keys = c->action->shortcut().toString(QKeySequence::NativeText);
    QAction* change = menu->addAction(keys.isEmpty() ? tr("Set Shortcut…") : tr("Change Shortcut (%1)…").arg(keys));
    change->setProperty("testId", "shortcutChange");
    connect(change, &QAction::triggered, this, [this, c] {
        // After the menus are gone (they close on the click).
        QTimer::singleShot(0, this, [this, c] { askShortcut(c); });
    });
    QAction* remove = menu->addAction(tr("Remove Shortcut"));
    remove->setProperty("testId", "shortcutRemove");
    remove->setEnabled(!c->action->shortcut().isEmpty());
    connect(remove, &QAction::triggered, this, [this, c] { changeShortcut(c->id, QKeySequence()); });
    QAction* reset = menu->addAction(c->defaultShortcut.isEmpty()
                                         ? tr("Reset to Default (None)")
                                         : tr("Reset to Default (%1)").arg(c->defaultShortcut.toString(QKeySequence::NativeText)));
    reset->setProperty("testId", "shortcutReset");
    reset->setEnabled(c->action->shortcut() != c->defaultShortcut);
    connect(reset, &QAction::triggered, this, [this, c] { changeShortcut(c->id, c->defaultShortcut); });
    menu->addSeparator();
    QAction* all = menu->addAction(tr("All Keyboard Shortcuts…"));
    all->setProperty("testId", "shortcutAll");
    connect(all, &QAction::triggered, this, [this] {
        QTimer::singleShot(0, this, [this] { showSettings(SettingsDialog::ShortcutsTab); });
    });
    return menu;
}

void MainWindow::askShortcut(Command* c)
{
    if (!m_interactive) {
        // Tests: the keys set for them, never a window.
        m_lastError = changeShortcut(c->id, m_testShortcut);
        return;
    }
    QDialog d(this);
    d.setWindowTitle(tr("Change Shortcut"));
    auto* lay = new QVBoxLayout(&d);
    lay->setSpacing(10);
    auto* what = new QLabel(tr("Press the new keys for %1.").arg(QString(c->label).remove(QStringLiteral("…"))));
    what->setWordWrap(true);
    lay->addWidget(what);
    auto* edit = new QKeySequenceEdit(c->action->shortcut());
    edit->setMaximumSequenceLength(1);
    edit->setClearButtonEnabled(true);
    if (auto* box = edit->findChild<QLineEdit*>()) box->setPlaceholderText(tr("Press a Shortcut"));
    lay->addWidget(edit);
    auto* error = new QLabel;
    error->setWordWrap(true);
    error->setObjectName(QStringLiteral("Muted"));
    error->hide();
    lay->addWidget(error);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* ok = new QPushButton(tr("OK"));
    ok->setObjectName(QStringLiteral("Primary"));
    auto* cancel = new QPushButton(tr("Cancel"));
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    lay->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, &d, &QDialog::reject);
    connect(ok, &QPushButton::clicked, &d, [&] {
        // Taken by another command: it says which, and the window stays for other keys.
        const QString problem = changeShortcut(c->id, edit->keySequence());
        if (problem.isEmpty()) {
            d.accept();
            return;
        }
        error->setText(problem);
        error->show();
    });
    edit->setFocus();
    d.exec();
}

void MainWindow::fillThemeMenu()
{
    m_themeMenu->clear();
    auto* group = new QActionGroup(m_themeMenu);
    auto addTheme = [this, group](QMenu* m, const QString& key, const QString& name) {
        QAction* a = m->addAction(name);
        a->setCheckable(true);
        a->setChecked(key == m_settings.theme);
        a->setData(key);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, key] { chooseTheme(key); });
        connect(a, &QAction::hovered, this, [this, key] { previewTheme(key); });
    };
    // The theme groups (each a submenu), then the choices without a submenu, then the theme list.
    for (const QString& g : Theme::groups()) {
        QMenu* sub = m_themeMenu->addMenu(g);
        connect(sub, &QMenu::aboutToHide, this, [this] { previewTheme(QString()); });
        for (const ThemeDef& d : themeTable())
            if (d.group == g) addTheme(sub, d.key, d.name);
    }
    m_themeMenu->addSeparator();
    addTheme(m_themeMenu, QStringLiteral("system"), tr("Match Operating System"));
    m_themeMenu->addSeparator();
    if (Command* c = command(QStringLiteral("themes"))) {
        c->action->setText(tr("Theme List…"));
        m_themeMenu->addAction(c->action);
    }
}

void MainWindow::applyShortcuts()
{
    // Second keys people expect, used while the command keeps its default.
    static const QHash<QString, QList<QKeySequence>> extra = {
        {QStringLiteral("commands"), {QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P), QKeySequence(Qt::Key_F1)}},
        {QStringLiteral("larger"), {QKeySequence(Qt::CTRL | Qt::Key_Plus)}},
        {QStringLiteral("back"), {QKeySequence(Qt::Key_Backspace)}},
    };
    for (auto& c : m_commands) {
        QKeySequence keys = c->defaultShortcut;
        bool changed = false;
        // Changes from Settings: "id=Ctrl+X" ("id=" for none).
        for (const QString& o : m_settings.shortcuts)
            if (o.section(QLatin1Char('='), 0, 0) == c->id) {
                keys = QKeySequence(o.section(QLatin1Char('='), 1), QKeySequence::PortableText);
                changed = true;
            }
        c->shortcut = keys;
        c->mouse.clear();
        for (const QString& o : m_settings.mouseShortcuts)
            if (o.section(QLatin1Char('='), 0, 0) == c->id) c->mouse = o.section(QLatin1Char('='), 1);
        QList<QKeySequence> all;
        if (!keys.isEmpty()) all << keys;
        c->alsoKeys = changed ? QList<QKeySequence>() : extra.value(c->id);   // listed with it in Keyboard Shortcuts
        all << c->alsoKeys;
        c->action->setShortcuts(all);
    }
}

QString MainWindow::translatorFolder() { return QDir(appdata::folder()).filePath(QStringLiteral("translator")); }

KindleImportDialog* MainWindow::kindleDialog() const { return m_kindleDialog; }

void MainWindow::importKindle(const QString& fileArg)
{
    const core::Book* book = m_engine->book();
    if (!isReading() || !book) return;
    QString file = fileArg;
    if (file.isEmpty()) {
        if (!m_interactive) return;
        file = QFileDialog::getOpenFileName(this, tr("Import Highlights"), QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                            tr("Highlights (*.json *.txt *.md *.csv *.tsv);;Kindle (*.json *.txt);;"
                                               "Biblioglot Notebook (*.md *.txt *.csv *.tsv *.json);;All files (*)"));
        if (file.isEmpty()) return;
    }
    QFile f(file);
    QString error;
    core::KindleExport ex;
    if (!f.open(QIODevice::ReadOnly)) error = tr("The file can't be read: %1").arg(f.errorString());
    else ex = core::parseKindleExport(f.readAll(), book->metadata.title);
    if (error.isEmpty()) error = ex.error;
    if (!error.isEmpty()) {
        m_lastError = error;
        if (m_interactive) QMessageBox::information(this, tr("Import Highlights"), error);
        return;
    }
    QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    // Equivalents for the highlights this edition words differently (another form of the word, or the matching spot).
    const core::KindlePlan plan = core::planKindleImport(*book, ex, nullptr, true);
    QGuiApplication::restoreOverrideCursor();
    if (m_kindleDialog) m_kindleDialog->deleteLater();
    m_kindleDialog = new KindleImportDialog(ex, plan, book->metadata.title,
                                            [this, plan](const ReaderView::KindleOptions& o) { return m_reader->importKindle(plan, o); }, this);
    m_kindleDialog->setAttribute(Qt::WA_DeleteOnClose);
    if (m_interactive) m_kindleDialog->open();
}

QString MainWindow::dictionaryFile(const QString& key)
{
    // "es": Spanish -> English (es-en.sqlite), "en": English definitions (en-en.sqlite), "es-es": Spanish definitions.
    const QString name = key.contains(QLatin1Char('-')) ? key : key + QStringLiteral("-en");
    return QDir(appdata::folder()).filePath(QStringLiteral("dictionaries/%1.sqlite").arg(name));
}

void MainWindow::applyTranslationSettings()
{
    m_dictionary->setEnabled(m_settings.useDictionary);
    if (!m_dictionary->info().ok) m_dictionary->open(dictionaryFile(QStringLiteral("es")));
    m_dictionaryEn->setEnabled(m_settings.useDictionary);
    if (!m_dictionaryEn->info().ok) m_dictionaryEn->open(dictionaryFile(QStringLiteral("en")));
    m_definitionsEs->setEnabled(m_settings.useDictionary);
    if (!m_definitionsEs->info().ok) m_definitionsEs->open(dictionaryFile(QStringLiteral("es-es")));
    m_dictionaryEnEs->setEnabled(m_settings.useDictionary);
    if (!m_dictionaryEnEs->info().ok) m_dictionaryEnEs->open(dictionaryFile(QStringLiteral("en-es")));
    m_offline->setEnabled(m_settings.useOfflineTranslator);
    m_offline->setFolder(translatorFolder());
    m_gemini->setEnabled(m_settings.useGemini);
    m_gemini->setModel(m_settings.geminiModel);
    m_gemini->setExplainOnly(m_settings.geminiExplainOnly);
    m_speak->setGemini(m_gemini->key(), m_settings.geminiModel, m_settings.useGemini);
    m_lmStudio->setEnabled(m_settings.useLmStudio);
    m_lmStudio->setAddress(m_settings.lmStudioAddress);
    m_lmStudio->setModel(m_settings.lmStudioModel);
    // How long a word or passage waits for each before the next engine answers (the owner's requests, 2026-11-26).
    m_translator->setWait(m_gemini->name(), qMax(0, m_settings.geminiWaitMs));
    m_translator->setWait(m_lmStudio->name(), qMax(0, m_settings.lmStudioWaitMs));
    // The order chosen in Settings > Translation > Translation Order (as on the phone); the Word List last whatever the
    // order (its meaning was right for another sentence: the owner's rule, 2026-11-27).
    std::vector<core::TranslationProvider*> order;
    for (const QString& k : m_settings.translationOrderOrDefault()) {
        if (k == QLatin1String("gemini")) order.push_back(m_gemini);
        else if (k == QLatin1String("lmstudio")) order.push_back(m_lmStudio);
        else if (k == QLatin1String("dictionary"))
            for (core::OfflineDictionary* d : {m_dictionary, m_dictionaryEn, m_dictionaryEnEs, m_definitionsEs}) order.push_back(d);
        else if (k == QLatin1String("translator")) order.push_back(m_offline);
    }
    order.push_back(m_savedWords);
    m_translator->setProviders(order);
    m_translator->clearPauses();
    // Translate's engine drop-down lists the engines set up now.
    for (PracticeView* v : {m_practice, m_practiceSide})
        if (v && v->translateTool()) v->translateTool()->refreshEngines();
    syncChecks();
}

void MainWindow::translationOptionsChanged()
{
    applyTranslationSettings();
    saveSettingsSoon();
    if (m_settingsDialog) m_settingsDialog->refreshTranslation();
}

void MainWindow::syncChecks()
{
    auto set = [this](const char* id, bool on) {
        if (Command* c = command(QString::fromLatin1(id))) c->action->setChecked(on);
    };
    set("translate-on-select", m_settings.translateOnSelect);
    set("use-gemini", m_settings.useGemini);
    set("gemini-explain-only", m_settings.geminiExplainOnly);
    set("use-lm-studio", m_settings.useLmStudio);
    set("use-dictionary", m_settings.useDictionary);
    set("use-offline-translator", m_settings.useOfflineTranslator);
    set("book-offline", m_reader && m_reader->bookIsOffline());
    set("bilingual", m_reader && m_reader->bilingualVisible());
    set("pages-right-to-left", m_reader && isReading() && m_reader->pagesRightToLeft());
}

WelcomeDialog* MainWindow::welcome() const { return m_welcome; }

void MainWindow::showWelcome()
{
    ensureSettingsDialog();   // it knows which packs are installed, and downloads them
    if (m_welcome) m_welcome->deleteLater();
    m_welcomePacks.clear();
    m_welcome = new WelcomeDialog(
        m_settings, [this](const QString& language) { return m_settingsDialog->isPackInstalled(language); }, appdata::folder(), this);
    m_welcome->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_welcome, &WelcomeDialog::downloadRequested, this, [this](const QStringList& languages) { m_welcomePacks = languages; });
    connect(m_welcome, &QDialog::finished, this, [this] {
        saveSettingsNow();
        // After the welcome has closed (its download request comes right after): in another language the window is
        // rebuilt in it, and the new one downloads; otherwise this one does.
        QTimer::singleShot(0, this, [this] {
            const QStringList packs = std::exchange(m_welcomePacks, {});
            if (interfaceLanguage() != m_builtLanguage) emit interfaceLanguageChanged(currentBookPath(), packs);
            else if (!packs.isEmpty()) downloadPacks(packs);
        });
    });
    if (m_interactive) m_welcome->open();
}

void MainWindow::downloadPacks(const QStringList& languages)
{
    // The downloads run in Settings > General, where their progress shows (and Cancel Download).
    showSettings(SettingsDialog::GeneralTab);
    m_settingsDialog->downloadPacks(languages);
}

QString MainWindow::currentBookPath() const
{
    if (!isReading() || !m_library || !m_reader->bookId()) return {};
    return m_library->book(m_reader->bookId()).path;
}

core::LocalCatalog* MainWindow::openCatalog()
{
    if (m_catalog) return m_catalog;
    auto* c = new core::LocalCatalog(this);
    QString error;
    if (!c->open(QDir(appdata::folder()).filePath(QStringLiteral("local-books.sqlite")), &error)) {
        delete c;
        return nullptr;
    }
    m_catalog = c;
    return c;
}

void MainWindow::openAudiobook(const QString& path, const QString& title, const QString& author)
{
    if (!m_audio) {
        auto* engine = m_audioEngine ? dynamic_cast<AudiobookPlayer::Engine*>(m_audioEngine(nullptr)) : AudiobookPlayer::systemEngine(nullptr);
        if (!engine) {
            m_start->setMessage(tr("This build can't play sound."));
            return;
        }
        m_audio = new AudiobookPlayer(engine, this);
        m_audioPage = new AudiobookPage(m_audio);
        m_playerBar = new PlayerBar(m_audio);
        m_playerBar->hide();
        m_audioPage->setTheme(m_theme);
        m_playerBar->setTheme(m_theme);
        m_start->setAudiobookPage(m_audioPage);
        m_centralLay->addWidget(m_playerBar);
        connect(m_audioPage, &AudiobookPage::leaveRequested, this, [this] { m_start->showAudiobook(false); });
        connect(m_playerBar, &PlayerBar::pageRequested, this, [this] { runCommand(QStringLiteral("audiobook")); });
        connect(m_playerBar, &PlayerBar::closeRequested, this, &MainWindow::closeAudiobook);
    }
    if (m_audio->path() != path || !m_audio->isOpen()) {
        m_audio->close();   // the place in the one before is kept
        AudiobookPlayer::Saved saved;
        int list = 0;   // on the left: none, Listening, Finished
        if (m_library)
            if (const core::AudioPlace a = m_library->audioPlace(path); !a.path.isEmpty()) {
                saved = {a.file, a.ms, a.progress, a.speed, a.finished};
                list = a.finished ? 2 : 1;
            }
        // What is written outlives the window: the library, not this.
        m_audio->keep = [library = m_library, view = QPointer<LibraryView>(m_start), player = m_audio, title, author,
                         list](const QString& p, const AudiobookPlayer::Saved& s) mutable {
            if (!library) return;
            core::AudioPlace a;
            a.path = p;
            a.title = title;
            a.author = author;
            a.file = s.file;
            a.ms = s.ms;
            a.progress = s.progress;
            a.speed = s.speed;
            a.finished = s.finished;
            library->saveAudioPlace(a);
            const int now = s.finished ? 2 : 1;
            const bool changed = std::exchange(list, now) != now;
            if (view && (changed || !player->isPlaying())) view->audiobookHeard(changed);
        };
        m_audioPage->setBook(title, author);
        m_playerBar->setBook(title, author);
        m_audio->open(path, saved, false);
    }
    m_start->showAudiobook(true);
    m_audioPage->setFocus();
    showPlayerBar();
}

void MainWindow::closeAudiobook()
{
    if (!m_audio) return;
    m_audio->close();
    m_start->showAudiobook(false);
    showPlayerBar();
    m_start->refreshSoon();   // the place reached
}

void MainWindow::showPlayerBar()
{
    if (!m_playerBar) return;
    // Everywhere but on the audiobook's own page.
    const bool page = m_stack->currentWidget() == m_start && m_start->showsAudiobook();
    m_playerBar->setVisible(!page && !m_audio->path().isEmpty());
}

void MainWindow::prepareToClose()
{
    if (m_audio) m_audio->close();
    m_reader->closeBook();   // keeps the place in the book
    saveSettingsNow();
}

void MainWindow::showSettings(int tab)
{
    ensureSettingsDialog();
    if (!m_settingsDialog->isVisible()) m_settingsDialog->begin();
    m_settingsDialog->setDataFolder(appdata::folder(), appdata::isTemporary());
    m_settingsDialog->refreshTranslation();
    m_settingsDialog->fillLibraryFolders();
    m_settingsDialog->showTab(SettingsDialog::Tab(tab));
    m_settingsDialog->show();
    m_settingsDialog->raise();
}

void MainWindow::ensureSettingsDialog()
{
    if (!m_settingsDialog) {
        std::vector<Command*> list;
        for (auto& c : m_commands) list.push_back(c.get());
        m_settingsDialog = new SettingsDialog(m_settings, list, m_gemini, m_lmStudio, m_interactive, this);
        m_settingsDialog->setDictionary(m_dictionary, dictionaryFile(QStringLiteral("es")));
        m_settingsDialog->setEnglishDictionary(m_dictionaryEn, dictionaryFile(QStringLiteral("en")));
        m_settingsDialog->setDictionaryFor(QStringLiteral("es-es"), m_definitionsEs, dictionaryFile(QStringLiteral("es-es")));
        m_settingsDialog->setDictionaryFor(QStringLiteral("en-es"), m_dictionaryEnEs, dictionaryFile(QStringLiteral("en-es")));
        m_settingsDialog->setInterfaceLanguage(m_builtLanguage);
        auto* syncPanel = new SyncPanel(m_settings, m_googleAccount, m_sync, [this](const QUrl& url) { m_openBrowser(url); });
        syncPanel->setBookFiles(m_bookFiles);
        connect(syncPanel, &SyncPanel::settingsChanged, this, &MainWindow::saveSettingsSoon);
        connect(syncPanel, &SyncPanel::recentlyDeletedRequested, this, &MainWindow::showRecentlyDeleted);
        connect(syncPanel, &SyncPanel::libraryChanged, this, &MainWindow::notesCameBack);
        m_settingsDialog->setSyncPanel(syncPanel);
        // Settings > General > Language > Restart Now: the window again, in the language chosen.
        connect(m_settingsDialog, &SettingsDialog::restartRequested, this, [this] {
            saveSettingsNow();
            emit interfaceLanguageChanged(currentBookPath(), {});
        });
        m_settingsDialog->setOfflineTranslator(m_offline);
        // The book open now, for Keep This Book Offline in the window (0: none).
        m_settingsDialog->setOpenBook([this]() -> std::pair<int, QString> {
            if (!isReading() || !m_reader->bookId()) return {0, QString()};
            return {m_reader->bookId(), m_library->book(m_reader->bookId()).title};
        });
        m_settingsDialog->setVoiceSource(
            [this] {
                QList<SettingsDialog::Voice> out;
                for (const ReaderView::SpeechVoice& v : m_reader->speechVoices()) out << SettingsDialog::Voice{v.name, v.locale};
                return out;
            },
            [this](const QString& language) { return m_reader->playVoiceSample(language); });
        connect(m_settingsDialog, &SettingsDialog::audioChanged, this, [this] { saveSettingsSoon(); });
        connect(m_settingsDialog, &SettingsDialog::translationChanged, this, [this] {
            applyTranslationSettings();
            m_reader->updateLockButton();   // Lock the Page While Practicing changed there
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::libraryFoldersChanged, this, &MainWindow::saveSettingsSoon);
        connect(m_settingsDialog, &SettingsDialog::shortcutsChanged, this, [this] {
            applyShortcuts();
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::resetTextAndLayoutRequested, this, [this] {
            m_settings.look = Appearance();
            if (isReading()) m_reader->applyReadingOptions();
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::changeDataFolderRequested, this, [this] {
            changeDataFolder();
            m_settingsDialog->setDataFolder(appdata::folder(), appdata::isTemporary());
        });
        m_settingsDialog->setFolderSource([this] { return m_start->folderRows(); });
        connect(m_settingsDialog, &SettingsDialog::addAudiobooksFolderRequested, this, [this] {
            if (m_interactive) m_start->chooseAudiobooksToAdd();
        });
        connect(m_settingsDialog, &SettingsDialog::folderStayRequested, this, [this](const QString& folder, bool here) {
            m_start->setFolderStays(folder, here);
            m_settingsDialog->fillLibraryFolders();   // answered No: as it was
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::localFolderRemoved, m_start, &LibraryView::removeLocalFolder);
        connect(m_settingsDialog, &SettingsDialog::addLibraryFolderRequested, this, [this] {
            if (m_interactive) m_start->chooseFolderToAdd();
            m_settingsDialog->fillLibraryFolders();
            saveSettingsSoon();
        });
        // Cancel put the settings back: apply them all again.
        connect(m_settingsDialog, &SettingsDialog::cancelled, this, [this] {
            applyTranslationSettings();
            applyShortcuts();
            if (isReading()) m_reader->applyReadingOptions();
            m_reader->applyPageTurnSettings();
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::pageTurnChanged, this, [this] {
            m_reader->applyPageTurnSettings();   // the page and the Text and Layout panel
            saveSettingsSoon();
        });
        connect(m_settingsDialog, &SettingsDialog::languageChanged, this, &MainWindow::saveSettingsSoon);
        connect(m_settingsDialog, &SettingsDialog::packFinished, this, [this] {
            applyTranslationSettings();
            saveSettingsSoon();
        });
    }
}

Command* MainWindow::command(const QString& id) const
{
    for (const auto& c : m_commands)
        if (c->id == id) return c.get();
    return nullptr;
}

bool MainWindow::helpVisible() const { return m_help && !m_help->isHidden(); }

void MainWindow::setHelpVisible(bool on)
{
    if (!m_help) return;
    // One panel on the right at a time, as in the reader: the guide takes the place of the Notebook, English
    // alongside or the practice workspace (both at once left the page a narrow column and widened the window).
    if (on && m_reader) {
        if (m_reader->notebookVisible()) m_reader->setNotebookVisible(false);
        if (m_reader->bilingualVisible()) m_reader->setBilingualVisible(false);
        if (m_reader->practiceVisible()) m_reader->setPracticeVisible(false);
        syncChecks();
    }
    if (on) placeHelp();   // beside or over the screen, decided before it shows (shown beside it first, the window grew)
    m_help->setVisible(on);
    if (on) placeHelp();
    if (Command* c = command(QStringLiteral("getting-started"))) c->action->setChecked(on);
}

void MainWindow::placeHelp()
{
    if (!m_help || !m_body) return;
    // Beside the screen when there is room for both; otherwise over the screen's right side, like a drawer (the
    // reader and the library need about 800 px: in a 1024 px window the guide beside them made the window wider).
    const int want = 420;
    const bool room = m_body->width() - want >= m_stack->minimumSizeHint().width();
    const bool docked = m_bodyLay->indexOf(m_help) >= 0;
    if (room) {
        // Beside: 420 px while there is room, able to shrink so the window can still be made smaller (then it
        // goes over the screen at the next resize).
        m_help->setGraphicsEffect(nullptr);
        m_help->setMinimumWidth(0);
        m_help->setMaximumWidth(want);
        if (!docked) m_bodyLay->addWidget(m_help);
    } else {
        if (docked) m_bodyLay->removeWidget(m_help);
        const int w = qMin(want, qMax(280, m_body->width() - 80));
        // Below the screen's top bar, so its buttons (Practice, Search, Add Books…) stay in reach.
        int top = 0;
        if (QWidget* screen = m_stack->currentWidget())
            if (auto* bar = screen->findChild<QWidget*>(QStringLiteral("Bar"), Qt::FindDirectChildrenOnly); bar && bar->isVisible() && bar->y() < 80)
                top = bar->mapTo(m_body, QPoint(0, bar->height())).y();
        m_help->setFixedWidth(w);
        m_help->setGeometry(m_body->width() - w, top, w, m_body->height() - top);
        if (!m_help->graphicsEffect()) {
            auto* shadow = new QGraphicsDropShadowEffect(m_help);
            shadow->setBlurRadius(28);
            shadow->setOffset(-6, 0);
            shadow->setColor(QColor(0, 0, 0, 90));
            m_help->setGraphicsEffect(shadow);
        }
        if (m_help->isVisible()) m_help->raise();
    }
}

bool MainWindow::helpOverlays() const { return m_help && m_bodyLay && m_bodyLay->indexOf(m_help) < 0; }

void MainWindow::runCommand(const QString& id)
{
    if (Command* c = command(id))
        if (c->isEnabled() && c->run) c->run();
}

bool MainWindow::isReading() const { return m_stack->currentWidget() == m_reader && m_engine->isOpen(); }

bool MainWindow::isSettled() const
{
    if (!m_openingPath.isEmpty() || m_start->isImporting()) return false;
    return m_stack->currentWidget() == m_start || m_stack->currentWidget() == m_practice || m_stack->currentWidget() == m_librarySearch ||
           m_stack->currentWidget() == m_statistics ||
           m_reader->isSettled();
}

void MainWindow::chooseBook()
{
    if (!m_interactive) return;
    const QStringList suffixes = core::FormatRegistry::instance().fileSuffixes();
    QStringList patterns;
    for (const QString& s : suffixes) patterns << QStringLiteral("*.") + s;
    const QString dir = m_settings.lastFolder.isEmpty() ? QDir::homePath() : m_settings.lastFolder;
    const QString f = QFileDialog::getOpenFileName(this, tr("Open Book"), dir, tr("E-books (%1)").arg(patterns.join(QLatin1Char(' '))));
    if (f.isEmpty()) return;
    m_settings.lastFolder = QFileInfo(f).absolutePath();
    saveSettingsSoon();
    openBook(f);
}

void MainWindow::openBook(const QString& path)
{
    if (m_engine->isOpen()) m_reader->closeBook();
    m_openingPath = path;
    m_lastError.clear();
    m_start->setMessage(tr("Opening %1…").arg(QFileInfo(path).fileName()));
    m_engine->open(path);
}

void MainWindow::onOpened()
{
    const core::Book* book = m_engine->book();
    const QString path = m_openingPath;
    m_openingPath.clear();
    m_start->setMessage(QString());
    const core::BookMetadata meta = m_start->asListed(path, book->metadata);
    int id = m_library ? m_library->touchBook(path, meta) : 0;
    // A book opened directly (not added through the library) gets its cover thumbnail now.
    if (m_library && id && !m_library->book(id).hasCover) {
        const QByteArray cover = core::Importer::thumbnail(*book);
        if (!cover.isEmpty()) m_library->addBook(path, meta, cover);
    }
    core::Position start;
    // Where this computer was last, or a place read further on another device since (Sync.h); the other one as Back
    // to Page …
    const core::sync::PlaceChoice place = core::sync::placeToOpen(m_library, id);
    if (place.found) {
        // The CFI survives changes to the app and the book file; the stored offset is the fallback.
        if (place.open.cfi.isEmpty() || !m_engine->positionForCfi(place.open.cfi, &start)) start = place.open.position;
    }
    if (start.spine < 0 || start.spine >= int(book->spine.size())) start = {};
    setWindowTitle(bookTitle(id, book->metadata.title) + QStringLiteral(" – ") + QStringLiteral(APP_DISPLAY_NAME));
    m_stack->setCurrentWidget(m_reader);
    m_reader->showBook(id, start);
    if (place.found && !place.open.read) m_reader->openedAtJump();
    if (m_pendingJump.spine >= 0) applyPendingJump();
    else if (place.hasBack) m_reader->offerReturn(place.back);
    if (m_settingsDialog) m_settingsDialog->refreshOfflineBooks();   // its Keep This Book Offline names the book
    emit bookShown();
}

void MainWindow::onOpenFailed(const QString& message)
{
    const QString name = QFileInfo(m_openingPath).fileName();
    m_openingPath.clear();
    m_pendingJump = {};
    m_lastError = message;
    m_stack->setCurrentWidget(m_start);
    m_start->setMessage(tr("Couldn't open %1. %2").arg(name, message));
    emit bookFailed(message);
}

void MainWindow::showLibrary()
{
    if (m_stack->currentWidget() != m_start) {
        m_reader->closeBook();
        m_engine->close();
        setWindowTitle(QStringLiteral(APP_DISPLAY_NAME));
        m_stack->setCurrentWidget(m_start);
        if (m_settingsDialog) m_settingsDialog->refreshOfflineBooks();
        syncIfAutomatic();   // the book's last place and notes, to the other devices
    }
    m_start->refresh();
}

void MainWindow::changeTextSize(int delta)
{
    // In the library: the covers' size; while reading: the text size.
    if (m_stack->currentWidget() == m_start) {
        m_start->zoomTo(delta == 0 ? 100 : m_settings.libraryZoomPct + delta);
        return;
    }
    m_reader->stepTextSize(delta);
}

void MainWindow::setColumns(const QString& mode) { m_reader->changeAppearance(QStringLiteral("columns"), mode); }

void MainWindow::toggleFullScreen()
{
    if (isFullScreen()) {
        m_wasMaximized ? showMaximized() : showNormal();
    } else {
        m_wasMaximized = isMaximized();
        showFullScreen();
    }
    showFullScreenState(m_theme);
}

void MainWindow::showFullScreenState(const Theme& t)
{
    const bool full = isFullScreen();
    menuBar()->setVisible(!full);
    m_reader->setFullScreenIcon(full);
    for (QToolButton* b : std::as_const(m_fullButtons)) {
        b->setIcon(icons::icon(full ? "exitFullscreen" : "fullscreen", t.fg));
        b->setToolButtonStyle(full ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        b->setToolTip(full ? tr("Leave Full Screen (F11 or Esc)") : tr("Full Screen (F11)"));
    }
}

void MainWindow::changeEvent(QEvent* e)
{
    QMainWindow::changeEvent(e);
    // Left or entered some other way than by the app's own button and keys (the system's).
    if (e->type() == QEvent::WindowStateChange && m_reader) showFullScreenState(m_theme);
}

void MainWindow::keyPressEvent(QKeyEvent* e)
{
    // Esc leaves full screen (the owner's request, 2026-12-28) when nothing else took it: a pop-up, a selection or a
    // search open closes first.
    if (e->key() == Qt::Key_Escape && isReading() && m_reader->closePopups()) {
        e->accept();
        return;
    }
    if (e->key() == Qt::Key_Escape && e->modifiers() == Qt::NoModifier && isFullScreen()) {
        toggleFullScreen();
        e->accept();
        return;
    }
    QMainWindow::keyPressEvent(e);
}

void MainWindow::changeDataFolder()
{
    if (!m_interactive) return;
    QString message;
    if (appdata::change(this, &message)) {
        m_start->setSettingsNotKept(appdata::isTemporary());
        m_reader->setSettingsNotKept(appdata::isTemporary());
        QMessageBox::information(this, tr("App Data Folder"),
                                 message + QLatin1Char('\n') + tr("The library database moves with the next start of the app."));
    } else if (!message.isEmpty()) {
        QMessageBox::warning(this, tr("App Data Folder"), message);
    }
}

void MainWindow::about()
{
    if (!m_interactive) return;
    QMessageBox::about(this, tr("About Biblioglot"),
                       tr("<b>%1</b> %2<br>An e-book reader for DRM-free books.<br><br>Copyright (C) 2026 cincottash<br>"
                          "Licensed under the GNU General Public License v3.0.")
                           .arg(QStringLiteral(APP_DISPLAY_NAME), QStringLiteral(APP_VERSION)));
}

void MainWindow::saveSettingsSoon() { m_settingsTimer->start(); }

void MainWindow::saveSettingsNow()
{
    if (!isFullScreen()) m_settings.geometry = saveGeometry();
    m_settings.save(appdata::settingsFile());
}

void MainWindow::syncIfAutomatic()
{
    if (m_placeSyncTimer) m_placeSyncTimer->stop();   // the places saved so far go with this sync
    if (m_sync && m_googleAccount && m_googleAccount->signedIn() && m_settings.syncAuto) m_sync->syncNow();
}

RecentlyDeletedDialog* MainWindow::recentlyDeleted() const { return m_recentlyDeleted; }

QString MainWindow::bookTitle(int id, const QString& fallback) const
{
    // The library's title (Edit Details… may have changed it), else the file's own.
    const QString t = m_library && id ? m_library->book(id).title : QString();
    return t.isEmpty() ? fallback : t;
}

void MainWindow::sayWorkInProgress(const QString& what)
{
    auto* box = new QMessageBox(QMessageBox::Information, what, tr("%1 is a work in progress and doesn't work yet.").arg(what),
                                QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setProperty("testId", "workInProgress");
    if (m_interactive) box->open();
    else {
        // Tests: shown without a window on the screen, never modal.
        box->setAttribute(Qt::WA_DontShowOnScreen);
        box->show();
    }
}

void MainWindow::askAtLimit(int id, const QString& provider, const QDateTime& renews, const QString& instead)
{
    // The owner's request (2026-12-20): at Gemini's daily limit, "it should tell me I'm at my limit, or at least give
    // me a warning and ask me if I want to continue"; chosen: before each lookup. Ask Anyway sends the question to the
    // engine all the same; the other button (and Esc, and closing) goes on with the engine that answers instead, or
    // gives the lookup up when none can.
    if (m_limitDialog) m_limitDialog->close();   // one at a time: an older lookup's question goes on without the engine
    auto* d = new QDialog(this);
    m_limitDialog = d;
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setProperty("testId", "limitDialog");
    d->setProperty("lookupId", id);
    d->setWindowTitle(tr("Daily Limit Reached"));
    auto* lay = new QVBoxLayout(d);
    lay->setSpacing(14);
    const QString when = renews.isValid() ? QLocale().toString(renews.toLocalTime(), QLocale::ShortFormat) : QString();
    auto* text = new QLabel(when.isEmpty() ? tr("%1's free limit for today is used up.").arg(provider)
                                           : tr("%1's free limit for today is used up. The limit renews at %2.").arg(provider, when));
    text->setProperty("testId", "limitText");
    text->setWordWrap(true);
    text->setMinimumWidth(360);
    lay->addWidget(text);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto* anyway = new QPushButton(tr("Ask %1 Anyway").arg(provider));
    anyway->setProperty("testId", "limitAskAnyway");
    auto* other = new QPushButton(instead.isEmpty()                            ? tr("Cancel")
                                  : instead == QLatin1String("Offline dictionary") ? tr("Use the Offline Dictionary")
                                  : instead == QLatin1String("LM Studio")          ? tr("Use LM Studio")
                                                                                   : tr("Use Another Engine"));
    other->setProperty("testId", "limitUseOther");
    other->setObjectName(QStringLiteral("Primary"));
    other->setDefault(true);
    buttons->addWidget(anyway);
    buttons->addWidget(other);
    lay->addLayout(buttons);
    connect(anyway, &QPushButton::clicked, d, [d] { d->done(QDialog::Accepted); });
    connect(other, &QPushButton::clicked, d, &QDialog::reject);
    connect(d, &QDialog::finished, this, [this, id](int result) { m_translator->answerLimit(id, result == QDialog::Accepted); });
    if (m_interactive) d->open();
    else {
        // Tests: shown without a window on the screen, never modal.
        d->setAttribute(Qt::WA_DontShowOnScreen);
        d->show();
    }
}

void MainWindow::showRecentlyDeleted()
{
    if (!m_recentlyDeleted) {
        m_recentlyDeleted = new RecentlyDeletedDialog(m_library, this);
        connect(m_recentlyDeleted, &RecentlyDeletedDialog::restored, this, &MainWindow::notesCameBack);
    }
    m_recentlyDeleted->refresh();
    if (m_interactive) m_recentlyDeleted->open();
    else {
        // Tests: shown without a window on the screen, never modal.
        m_recentlyDeleted->setAttribute(Qt::WA_DontShowOnScreen);
        m_recentlyDeleted->show();
    }
}

void MainWindow::notesCameBack()
{
    // Highlights restored, kept or deleted: the book showing and the library show it, and the other devices get it.
    if (isReading()) m_reader->refreshAnnotations();
    m_start->refresh();
    syncIfAutomatic();
}

void MainWindow::askAboutHeldDeletions()
{
    // A sync held back a big deletion from another device: asked once per sync that finds it, never in tests.
    const QList<core::sync::HeldDeletions> held = m_sync ? m_sync->engine().heldDeletions() : QList<core::sync::HeldDeletions>{};
    // Closing (the window already gone): asked at the next start instead, as after Decide Later.
    if (held.isEmpty() || !m_interactive || m_heldBox || m_closing) return;
    m_heldBox = new QMessageBox(QMessageBox::Question, tr("Delete Them Here Too?"),
                                SyncPanel::heldText(held) + QStringLiteral("\n\n") +
                                    tr("Delete them on this computer too, or keep them? Kept, they come back on that device. "
                                       "Deleted, they stay in Recently Deleted."),
                                QMessageBox::NoButton, this);
    QPushButton* del = m_heldBox->addButton(tr("Delete Them Here Too"), QMessageBox::DestructiveRole);
    QPushButton* keep = m_heldBox->addButton(tr("Keep Them"), QMessageBox::AcceptRole);
    m_heldBox->addButton(tr("Decide Later"), QMessageBox::RejectRole);
    m_heldBox->setDefaultButton(keep);
    m_heldBox->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_heldBox, &QMessageBox::buttonClicked, this, [this, del, keep](QAbstractButton* b) {
        if (b == del) m_sync->engine().deleteHeld();
        else if (b == keep) m_sync->engine().keepHeld();
        else return;
        notesCameBack();
    });
    m_heldBox->open();
}

void MainWindow::onSynced(const core::sync::MergeResult& r)
{
    // The record of slow moments also says when syncing stopped working and when it worked again, once each.
    if (r.ok == m_syncFailing) {
        m_syncFailing = !r.ok;
        slow::note(r.ok ? QStringLiteral("syncing works again") : QStringLiteral("a sync didn't finish"));
    }
    askAboutHeldDeletions();
    if (!r.changed() && !r.settingsChanged) return;
    // Another device's words read another way than here ("los tobillos", "tobillo"): one word.
    if (m_words) m_words->mergeSameWords();
    // What came from the other devices: the library, the Word List and the open book show it now.
    m_start->refresh();
    m_practice->refresh();
    m_practiceSide->refresh();
    if (!isReading() || !m_reader->bookId()) return;
    const int id = m_reader->bookId();
    if (!r.booksChanged.contains(m_library->contentHash(id))) return;
    m_reader->refreshAnnotations();
    // A place further on, read on another device since this computer read: offered, not jumped to.
    const core::sync::PlaceChoice place = core::sync::placeToOpen(m_library, id);
    if (!place.found || place.openDevice.isEmpty() || !place.news) return;   // only what another device read since
    m_reader->offerSyncedPosition(place.open, place.openDevice);
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    // Closed again while the first close waits for the last sync: that one finishes the job and ends the app.
    if (m_closing) {
        e->ignore();
        return;
    }
    m_closing = true;
    if (m_interactive) startupTrace("closing: book");
    m_reader->closeBook();
    if (m_interactive) startupTrace("closing: settings");
    saveSettingsNow();
    // The window (and any window of its own left open) goes at once; the last sync below runs unseen. Shown while it ran
    // (seconds on a slow line), the first click on X seemed to do nothing (the owner's report, 2026-12-09: "I have to
    // click the X button twice to close the app"). Hidden here, Qt still waits for this handler, then quits.
    for (QWidget* w : findChildren<QWidget*>())
        if (w->isWindow() && w->isVisible()) w->hide();
    hide();
    // The last place and notes go to the other devices before the app closes (12 seconds at most). A sync already under
    // way may have read the library before the last bookmark or page: the one queued after it carries them, so the wait
    // lasts until no sync runs (the owner's report, 2026-12-05: a bookmark made just before closing never left).
    if (m_placeSyncTimer) m_placeSyncTimer->stop();
    if (m_sync && m_googleAccount->signedIn() && m_settings.syncAuto) {
        // A sync hanging on a dead line doesn't hold the last one back: given up now, it runs again on new connections
        // (the owner's report, 2026-12-20: 37 minutes of highlights stayed here when the app was closed).
        m_sync->hurry(20000);
        m_sync->syncNow();
        if (m_sync->isRunning()) {
            QEventLoop wait;
            const auto done = connect(m_sync, &core::SyncController::finished, &wait, [this, &wait] {
                // Checked once the run has ended: a sync queued behind it has started by then.
                QTimer::singleShot(0, &wait, [this, &wait] {
                    if (!m_sync->isRunning()) wait.quit();
                });
            });
            QTimer::singleShot(12000, &wait, &QEventLoop::quit);
            wait.exec();
            disconnect(done);
        }
    }
    if (m_interactive) startupTrace("closing: done");
    e->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e)
{
    if (!e->mimeData()->hasUrls()) return;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile() && core::FormatRegistry::instance().fileSuffixes().contains(QFileInfo(u.toLocalFile()).suffix().toLower())) {
            e->acceptProposedAction();
            return;
        }
}

void MainWindow::dropEvent(QDropEvent* e)
{
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile()) {
            openBook(u.toLocalFile());
            return;
        }
}

void MainWindow::resizeEvent(QResizeEvent* e)
{
    QMainWindow::resizeEvent(e);
    if (m_palette->isVisible()) m_palette->place();
    if (m_imageViewer->isVisible()) m_imageViewer->setGeometry(m_stack->rect());
    saveSettingsSoon();
}

void MainWindow::showTheme(const Theme& t, bool preview)
{
    if (preview) {
        // Only the screen in view is restyled for a preview: restyling the whole window (the hidden library,
        // practice, statistics, ...) was most of a preview's time and made the theme list lag (the owner's report,
        // 2026-11-23). The rest follows when a theme is chosen.
        QWidget* target = m_stack->currentWidget();
        if (m_previewTarget && m_previewTarget != target) clearThemeFrom(m_previewTarget);
        m_previewTarget = target;
        applyThemeTo(target, t);
        if (target == m_reader) m_reader->setTheme(t);
        else if (target == m_start) {
            m_start->setTheme(t);
            if (m_audioPage) m_audioPage->setTheme(t);
        }
        else if (target == m_practice) m_practice->setTheme(t);
        else if (target == m_librarySearch) m_librarySearch->setTheme(t);
        else if (target == m_statistics) m_statistics->setTheme(t);
        else if (target == m_imageViewer) m_imageViewer->setTheme(t);
        return;
    }
    endPreview();
    applyTheme(*qApp, t);
    m_theme = t;
    m_help->setTheme(t);
    m_reader->setTheme(t);
    m_start->setTheme(t);
    if (m_audioPage) {
        m_audioPage->setTheme(t);
        m_playerBar->setTheme(t);
    }
    m_practice->setTheme(t);
    m_librarySearch->setTheme(t);
    m_statistics->setTheme(t);
    m_imageViewer->setTheme(t);
    showFullScreenState(t);
}

void MainWindow::endPreview()
{
    if (!m_previewTarget) return;
    clearThemeFrom(m_previewTarget);
    m_previewTarget = nullptr;
}

void MainWindow::showPractice(bool wordList)
{
    if (m_stack->currentWidget() != m_practice) m_beforePractice = m_stack->currentWidget();
    m_practice->setCanShowBesideBook(m_beforePractice == m_reader && m_engine->isOpen());
    m_stack->setCurrentWidget(m_practice);
    // A session left before goes on at its card (the owner's request, 2026-12-09).
    wordList ? m_practice->showList() : m_practice->showPractice();
}

void MainWindow::showStatistics()
{
    if (m_stack->currentWidget() != m_statistics) m_beforeStatistics = m_stack->currentWidget();
    // The reading time so far counts too.
    if (isReading()) m_reader->flushReading();
    m_statistics->refresh();
    m_stack->setCurrentWidget(m_statistics);
    m_statistics->setFocus();
}

void MainWindow::showLibrarySearch(const QString& query)
{
    if (m_stack->currentWidget() != m_librarySearch) m_beforeLibrarySearch = m_stack->currentWidget();
    m_stack->setCurrentWidget(m_librarySearch);
    if (!query.simplified().isEmpty()) m_librarySearch->setQuery(query);
    m_librarySearch->setFocus();
    if (auto* box = m_librarySearch->findChild<QLineEdit*>()) box->setFocus();
}

void MainWindow::goToLatestBookmark()
{
    const core::Annotation b = m_annotations ? m_annotations->latestBookmark() : core::Annotation();
    if (b.id == 0) {
        const QString none = tr("No bookmarks yet. Ctrl+D bookmarks the page you're reading.");
        if (isReading()) m_reader->pages()->showNotice(none);
        else m_start->setMessage(none);
        return;
    }
    const core::LibraryBook book = m_library ? m_library->book(b.bookId) : core::LibraryBook();
    if (book.id == 0 || !QFileInfo::exists(book.path)) {
        m_start->setMessage(tr("The book with your latest bookmark wasn't found."));
        m_stack->setCurrentWidget(m_start);
        return;
    }
    // The bookmark's page (a word bookmark: its word's page, the word not selected, so no translation opens).
    m_pendingJump = {b.cfi, b.spine, b.start, b.start};
    m_reader->setPracticeMaximized(false);
    if (m_engine->isOpen() && m_reader->bookId() == b.bookId) {
        m_stack->setCurrentWidget(m_reader);
        applyPendingJump();
        m_reader->pages()->setFocus();
    } else {
        openBook(book.path);
    }
}

void MainWindow::applyPendingJump()
{
    const PendingJump j = m_pendingJump;
    m_pendingJump = {};
    core::Position p{j.spine, j.start};
    if (!j.cfi.isEmpty()) m_engine->positionForCfi(j.cfi, &p);
    m_reader->jumpTo(p);
    if (j.end > j.start) m_reader->pages()->selectRange({p.spine, p.offset}, {p.spine, p.offset + (j.end - j.start)});
}

void MainWindow::chooseTheme(const QString& key)
{
    m_previewKey.clear();
    // The theme being left stays one click away as a dot.
    if (!m_settings.recentThemes.contains(m_settings.theme)) m_settings.recentThemes.prepend(m_settings.theme);
    m_settings.theme = key;
    m_settings.recentThemes.removeAll(key);
    m_settings.recentThemes.prepend(key);
    while (m_settings.recentThemes.size() > 4) m_settings.recentThemes.removeLast();
    showTheme(Theme::forChoice(key), false);
    saveSettingsSoon();
}

void MainWindow::previewTheme(const QString& key)
{
    if (key == m_previewKey) return;
    m_previewKey = key;
    if (key.isEmpty() || key == m_settings.theme) {
        // Back to the saved theme (only if a preview was showing).
        if (m_previewTarget) {
            endPreview();
            m_reader->setTheme(m_theme);
            m_start->setTheme(m_theme);
            m_practice->setTheme(m_theme);
            m_librarySearch->setTheme(m_theme);
            m_statistics->setTheme(m_theme);
            m_imageViewer->setTheme(m_theme);
        }
        return;
    }
    showTheme(Theme::forChoice(key), true);
}

SettingsDialog* MainWindow::settingsDialog() const { return m_settingsDialog.data(); }

core::ContextMeanings* MainWindow::contextPassMade()
{
    // One run for the whole window (it goes on while its window is closed); the key as saved now.
    if (!m_context) {
        m_context = new core::ContextMeanings(m_words.get(), m_library, this);
        m_context->setAutoFolder(appdata::folder());
        m_context->setLogFile(QDir(appdata::folder()).filePath(QStringLiteral("context-log.txt")));
        // New words defined by themselves: the Word Lists and flashcards show their meanings (the window, when open,
        // says so too).
        connect(m_context, &core::ContextMeanings::finished, this, [this] {
            if (!m_context->isAuto()) return;
            m_practice->refresh();
            m_practiceSide->refresh();
        });
    }
    m_context->setKey(core::secrets::read(QStringLiteral("gemini-api-key")));
    return m_context;
}

void MainWindow::defineInContext(int wordId)
{
    slow::Mark mark("defineInContext");
    if (!m_settings.defineInContext || wordId <= 0 || !m_words) return;
    core::ContextMeanings* pass = contextPassMade();
    if (pass->hasKey()) pass->defineSoon(wordId);
}

void MainWindow::showContextDialog()
{
    contextPassMade();
    if (!m_contextDialog) {
        m_contextDialog = new ContextDialog(m_context, appdata::folder(), m_interactive, this);
        if (!m_interactive) m_contextDialog->setAttribute(Qt::WA_DontShowOnScreen);   // tests: never on the screen
        // The words it changed (or put back): the Word Lists and flashcards show them.
        connect(m_contextDialog, &ContextDialog::wordsChanged, this, [this] {
            m_practice->refresh();
            m_practiceSide->refresh();
        });
    } else {
        m_contextDialog->count();
    }
    m_contextDialog->show();
    m_contextDialog->raise();
}
