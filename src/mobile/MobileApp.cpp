#include "MobileApp.h"

#include "AndroidSignIn.h"
#include "AndroidSystem.h"
#include "BookPage.h"

#include "app/InterfaceLanguage.h"
#include "app/SpeakSession.h"

#include "core/format/Convert.h"
#include "core/format/FormatPlugin.h"
#include "core/layout/PageTurn.h"
#include "core/services/Annotations.h"
#include "core/services/BookEngine.h"
#include "core/services/BookIndex.h"
#include "core/services/Highlighting.h"
#include "core/services/Importer.h"
#include "core/services/KindleApply.h"
#include "core/services/KindleImport.h"
#include "core/services/Library.h"
#include "core/services/LibrarySearch.h"
#include "core/services/Secrets.h"
#include "core/services/Statistics.h"
#include "core/services/GoogleAccount.h"
#include "core/services/GoogleDrive.h"
#include "core/services/SyncController.h"
#include "core/services/WebAccess.h"
#include "core/services/BookFiles.h"
#include "core/services/WordLog.h"
#include "core/practice/Answer.h"
#include "core/translate/AiProviders.h"
#include "core/translate/DictionaryCardHtml.h"
#include "core/translate/DictionaryDownload.h"
#include "core/translate/OfflineDictionary.h"
#include "core/translate/OfflineTranslator.h"
#include "core/translate/SavedWords.h"
#include "core/translate/LanguagePacks.h"
#include "core/translate/MeaningLookups.h"
#include "core/translate/ContextMeanings.h"
#include "core/translate/TranslationService.h"
#include "core/layout/PageTurn.h"
#include "core/services/Dashboard.h"
#include "core/services/DashboardChart.h"
#include "core/services/DashboardOpen.h"

#include <QClipboard>
#include <QCollator>
#include <QCryptographicHash>
#include <QFontDatabase>
#include <QJsonObject>
#include <array>
#include <QDesktopServices>
#include <QUrlQuery>
#include <QGuiApplication>
#include <QScreen>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QPointer>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <qpa/qwindowsysteminterface.h>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif
#ifdef Q_OS_IOS
#include "AppleSystem.h"
#endif
#include <cmath>
#ifdef HAVE_TEXT_TO_SPEECH
#include <QTextToSpeech>
#endif
#include <QRegularExpression>
#include <algorithm>

namespace {

const QString kGeminiKey = QStringLiteral("gemini-api-key");

// "1 book", "3 books" (the desktop's way: English has no plural forms file).
QString countText(int n, const QString& one, const QString& many) { return QStringLiteral("%1 %2").arg(QLocale().toString(n), n == 1 ? one : many); }

// The page's colors: the same themes as the desktop app.
MobileApp::Colors themeColors(const QString& key)
{
    const Theme t = Theme::forChoice(key);
    MobileApp::Colors c;
    c.bg = t.bg;
    c.fg = t.fg;
    c.muted = t.muted;
    c.accent = t.accent;
    c.line = t.line;
    c.surface = t.surface;
    c.sel = t.sel;
    c.pop = t.pop;
    c.dark = t.dark;
    return c;
}

bool isThemeKey(const QString& key)
{
    if (key == QLatin1String("system")) return true;
    for (const ThemeDef& d : themeTable())
        if (d.key == key) return true;
    return false;
}

// The offline dictionaries (as on the desktop): Spanish -> English and English -> Spanish (for a reader of each),
// English definitions, Spanish definitions.
struct DictionaryKind {
    const char* key;
    const char* file;
    const char* from;   // the books' language
    const char* to;     // the language of its answers
};
const DictionaryKind kDictionaries[] = {{"es", "es-en.sqlite", "es", "en"}, {"en-es", "en-es.sqlite", "en", "es"},
                                        {"en", "en-en.sqlite", "en", "en"}, {"es-es", "es-es.sqlite", "es", "es"}};

core::DictionaryDownload::Source sourceFor(const QString& key)
{
    if (key == QLatin1String("en")) return core::DictionaryDownload::englishDefinitions();
    if (key == QLatin1String("es-es")) return core::DictionaryDownload::spanishDefinitions();
    if (key == QLatin1String("en-es")) return core::DictionaryDownload::englishSpanish();
    return core::DictionaryDownload::spanishEnglish();
}

QString keyOf(const core::DictionaryInfo& info)
{
    for (const DictionaryKind& k : kDictionaries)
        if (info.language == QLatin1String(k.from) && info.target == QLatin1String(k.to)) return QLatin1String(k.key);
    return {};
}

QString safeFileName(QString name)
{
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
    return name.trimmed();
}

// Whether a file name ends in a suffix some format opens ("x.epub", "x.fb2.zip").
bool knownSuffix(const QString& name)
{
    const QString lower = name.toLower();
    for (const QString& s : core::FormatRegistry::instance().fileSuffixes())
        if (lower.endsWith(QLatin1Char('.') + s)) return true;
    return false;
}

}  // namespace

// ---------------------------------------------------------------- the book list

BookListModel::BookListModel(core::Library* library, QObject* parent) : QAbstractListModel(parent), m_library(library) { refresh(); }

int BookListModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : int(m_rows.size()); }

QVariant BookListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row& r = m_rows[index.row()];
    switch (role) {
    case IdRole: return r.id;
    case Qt::DisplayRole:
    case TitleRole: return r.title;
    case AuthorRole: return r.author;
    case ProgressRole: return r.progress;
    case HasCoverRole: return r.hasCover;
    case LanguageRole: return r.language;
    case PageRole: return r.page;
    case PageCountRole: return r.pageCount;
    case FinishedRole: return r.finished;
    case MissingRole: return r.missing;
    case OnDriveRole: return r.onDrive;
    default: return {};
    }
}

void BookListModel::setDriveLabel(int bookId, const QString& label)
{
    for (int i = 0; i < m_rows.size(); ++i)
        if (m_rows[i].id == bookId && m_rows[i].onDrive != label) {
            m_rows[i].onDrive = label;
            emit dataChanged(index(i), index(i), {OnDriveRole});
        }
}

QHash<int, QByteArray> BookListModel::roleNames() const
{
    return {{IdRole, "bookId"}, {TitleRole, "title"}, {AuthorRole, "author"}, {ProgressRole, "progress"},
            {HasCoverRole, "hasCover"}, {LanguageRole, "language"}, {PageRole, "page"}, {PageCountRole, "pageCount"},
            {FinishedRole, "finished"}, {MissingRole, "missing"}, {OnDriveRole, "onDrive"}};
}

void BookListModel::setView(const QString& filter, const QString& search, const QString& sort)
{
    m_filter = filter.isEmpty() ? QStringLiteral("all") : filter;
    m_search = search;
    m_sort = sort.isEmpty() ? QStringLiteral("recent") : sort;
    refresh();
}

void BookListModel::refresh()
{
    beginResetModel();
    m_rows.clear();
    if (m_library) {
        QList<core::LibraryBook> books = m_library->books(m_showDrive && m_showDrive());
        const QString search = core::foldForSearch(m_search.simplified(), false, false);
        const QHash<int, QSet<int>> members = m_filter.startsWith(QLatin1String("collection:")) ? m_library->collectionMembers() : QHash<int, QSet<int>>();
        auto shown = [&](const core::LibraryBook& b) {
            if (!search.isEmpty() && !core::foldForSearch(b.title + QLatin1Char(' ') + b.author, false, false).contains(search)) return false;
            const QString lang = b.language.section(QLatin1Char('-'), 0, 0).toLower();
            if (m_filter == QLatin1String("reading")) return b.started() && !b.finished();
            if (m_filter == QLatin1String("finished")) return b.finished();
            if (m_filter == QLatin1String("notstarted")) return !b.started() && !b.finished();
            if (m_filter.startsWith(QLatin1String("lang:"))) return lang == m_filter.mid(5);
            if (m_filter.startsWith(QLatin1String("collection:"))) return members.value(m_filter.mid(11).toInt()).contains(b.id);
            return true;
        };
        sortBooks(books);
        for (const core::LibraryBook& b : books)
            if (shown(b)) {
                const bool onDrive = b.path.startsWith(QLatin1String("sync:"));
                m_rows.append({b.id, b.title, b.author, b.language, b.pageLabel, b.pageCount, b.progress, b.hasCover, b.finished(),
                               !onDrive && !QFileInfo::exists(b.path), onDrive && m_driveLabel ? m_driveLabel(b) : QString()});
            }
    }
    endResetModel();
}

void BookListModel::sortBooks(QList<core::LibraryBook>& books) const
{
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    auto recent = [](const core::LibraryBook& b) { return b.lastOpened.isValid() ? b.lastOpened : b.added; };
    const bool custom = m_sort == QLatin1String("custom");
    std::stable_sort(books.begin(), books.end(), [&](const core::LibraryBook& a, const core::LibraryBook& b) {
        int c = 0;
        if (m_sort == QLatin1String("title")) c = collator.compare(a.title, b.title);
        else if (m_sort == QLatin1String("author")) c = collator.compare(a.author, b.author);
        else if (m_sort == QLatin1String("language")) c = collator.compare(a.language, b.language);
        else if (m_sort == QLatin1String("progress")) c = a.progress > b.progress ? -1 : a.progress < b.progress ? 1 : 0;
        else if (m_sort == QLatin1String("added")) c = a.added > b.added ? -1 : a.added < b.added ? 1 : 0;
        else if (custom) {
            // Each book's place; books added since (not placed yet) first, the newest first.
            const int ra = m_ranks.value(a.id, -1), rb = m_ranks.value(b.id, -1);
            c = ra != rb ? (ra < rb ? -1 : 1) : a.added > b.added ? -1 : a.added < b.added ? 1 : 0;
        } else c = recent(a) > recent(b) ? -1 : recent(a) < recent(b) ? 1 : 0;
        if (m_reversed && !custom) c = -c;   // Custom has no other way round
        return c != 0 ? c < 0 : collator.compare(a.title, b.title) < 0;
    });
}

QList<int> BookListModel::allInOrder() const
{
    QList<int> out;
    if (!m_library) return out;
    QList<core::LibraryBook> books = m_library->books(m_showDrive && m_showDrive());
    sortBooks(books);
    for (const core::LibraryBook& b : books) out << b.id;
    return out;
}

// ---------------------------------------------------------------- the app

MobileApp::MobileApp(const QString& dataFolder, QObject* parent) : QObject(parent), m_folder(dataFolder)
{
    // The Word List changed: Add Missing Highlights' line read again (counted again only now and then).
    connect(this, &MobileApp::wordsChanged, this, &MobileApp::missingHighlightsChanged);
    QDir().mkpath(m_folder);
    // A flashcard's word read aloud by itself as its side shows (readCardAloud).
    connect(this, &MobileApp::practiceChanged, this, &MobileApp::readCardAloud);
    m_settingsTimer.setSingleShot(true);
    m_settingsTimer.setInterval(500);
    connect(&m_settingsTimer, &QTimer::timeout, this, &MobileApp::saveSettingsNow);
    // Phone-sized defaults; a saved settings file replaces them.
    m_settings.look.textSizePct = 90;
    m_settings.look.marginPx = 10;
    m_settings.look.lineSpacingPct = 150;
    m_settings.theme = QStringLiteral("paper");
    m_settings.load(QDir(m_folder).filePath(QStringLiteral("settings.json")));
    // The margins were 20 at first, too wide on a phone (the owner's report, 2026-12-28): a saved 20 is that default.
    if (!m_settings.narrowMargins && m_settings.look.marginPx == 20) m_settings.look.marginPx = 10;
    m_settings.narrowMargins = true;
    if (!s_alongsideReady) m_settings.showBilingual = false;   // a work in progress for now: never left on from before
    // The first touch app had three themes of its own; "night" is Midnight now.
    if (m_settings.theme == QLatin1String("night")) m_settings.theme = QStringLiteral("midnight");
    if (!isThemeKey(m_settings.theme)) m_settings.theme = QStringLiteral("paper");
    // Your language: the app's text in it (the desktop's language files) and every answer in it.
    if (!core::languages::readerLanguages().contains(m_settings.readerLanguage)) m_settings.readerLanguage = QStringLiteral("en");
    core::languages::setReaderLanguage(m_settings.readerLanguage);
    installInterfaceLanguage(m_settings.readerLanguage, m_folder);

    m_library = std::make_unique<core::Library>();
    QString err;
    if (!m_library->open(QDir(m_folder).filePath(QStringLiteral("library.sqlite")), &err)) {
        m_library.reset();
        setMessage(tr("The library can't be opened: %1").arg(err));
    }
#ifdef Q_OS_IOS
    if (m_library) m_library->followHome(QDir::homePath());   // before anything reads where a book is
#endif
    m_model = new BookListModel(m_library.get(), this);
    m_model->setCustomRanks(m_settings.customRanks());
    m_model->setReversed(m_settings.librarySortReversed);
    m_model->setView(QStringLiteral("all"), QString(), m_settings.librarySort);
    if (m_library) m_words = std::make_unique<core::WordLog>(m_library.get());
    if (m_library) m_notes = std::make_unique<core::Annotations>(m_library.get());

    m_engine = new core::BookEngine(this);
    connect(m_engine, &core::BookEngine::opened, this, &MobileApp::onOpened);
    connect(m_engine, &core::BookEngine::openFailed, this, [this](const QString& why) {
        m_openingPath.clear();
        m_openingId = 0;
        setMessage(why);
    });
    connect(m_engine, &core::BookEngine::indexReady, this, [this] {
        updateLocation();
        emit contentsChanged();
    });
    connect(m_engine, &core::BookEngine::searchFinished, this, [this](int id, const QList<core::SearchHit>& hits, bool truncated) {
        if (id != m_searchId) return;
        m_searchId = 0;
        m_hits = hits;
        m_searchSummary = hits.isEmpty() ? tr("Not found.")
                          : truncated   ? tr("The first %1 matches.").arg(hits.size())
                                        : countText(int(hits.size()), tr("match"), tr("matches")) + QLatin1Char('.');
        emit searchChanged();
    });

    // Search All Books: each book's matches as soon as it is searched.
    m_librarySearch = new core::LibrarySearch(this);
    connect(m_librarySearch, &core::LibrarySearch::bookSearched, this,
            [this](int id, const core::LibraryBookHits& r, int done, int total) {
                if (id != m_allSearchId) return;
                if (!r.error.isEmpty()) ++m_allUnreadable;
                m_allSummary = tr("Searching… %1 of %2 books.").arg(QLocale().toString(done), QLocale().toString(total));
                if (!r.hits.isEmpty()) {
                    AllRow head;
                    head.bookId = r.bookId;
                    head.title = r.title.isEmpty() ? QFileInfo(r.path).completeBaseName() : r.title;
                    head.author = r.author;
                    head.count = int(r.hits.size());
                    head.truncated = r.truncated;
                    m_allRows.push_back(head);
                    for (const core::SearchHit& h : r.hits) {
                        AllRow row;
                        row.bookId = r.bookId;
                        row.hit = h;
                        row.isHit = true;
                        m_allRows.push_back(row);
                    }
                }
                emit allSearchChanged();
            });
    connect(m_librarySearch, &core::LibrarySearch::finished, this, [this](int id, int hits, int books, bool canceled) {
        if (id != m_allSearchId) return;
        m_allSearchId = 0;
        const QString results = countText(hits, tr("result"), tr("results")), inBooks = countText(books, tr("book"), tr("books"));
        if (canceled) m_allSummary = tr("Stopped. %1 in %2 so far.").arg(results, inBooks);
        else if (hits == 0) m_allSummary = tr("No results for “%1” in any book.").arg(m_allQuery);
        else m_allSummary = tr("%1 in %2.").arg(results, inBooks);
        if (m_allUnreadable > 0) m_allSummary += QLatin1Char(' ') + tr("%1 couldn't be read.").arg(countText(m_allUnreadable, tr("book"), tr("books")));
        emit allSearchChanged();
    });

    m_importer = new core::Importer(this);
    connect(m_importer, &core::Importer::bookRead, this, [this](const core::ImportedBook& b) {
        const QString title = b.meta.title.isEmpty() ? QFileInfo(b.path).completeBaseName() : b.meta.title;
        // Locate File: the new copy takes the missing one's place, with its reading place, notes and words.
        if (m_locating > 0 && m_library) {
            const int id = m_locating;
            m_locating = 0;
            m_library->setPath(id, b.path);
            refreshLibrary();
            setMessage(tr("Found %1 again.").arg(title));
            return;
        }
        // A book already in the library isn't added twice: the app's new copy of it goes again.
        if (m_library && m_library->duplicateOf(b.path, b.meta, b.contentHash)) {
            QFile::remove(b.path);
            setMessage(tr("%1 is already in your library.").arg(title));
            return;
        }
        if (m_library) m_library->addBook(b.path, b.meta, b.coverPng, b.contentHash);
        refreshLibrary();
        emit booksChanged();
        setMessage(tr("Added %1.").arg(title));
    });
    connect(m_importer, &core::Importer::failed, this, [this](const QString& path, const QString& why) {
        QFile::remove(path);   // the app's own copy of a file it can't read
        m_locating = 0;
        setMessage(why);
    });
    connect(m_importer, &core::Importer::finished, this, [this] {
        m_busy = false;
        emit busyChanged();
    });

    // Translation: Gemini, then the offline dictionary, then (last) what the Word List already says.
    m_net = new QNetworkAccessManager(this);
    m_gemini = new core::GeminiProvider(m_net, this);
    m_gemini->setKey(core::secrets::read(kGeminiKey));
    m_dictionary = new core::OfflineDictionary(this);
    m_dictionary->open(dictionaryFile(QStringLiteral("es")));
    m_dictionaryEnEs = new core::OfflineDictionary(this);
    m_dictionaryEnEs->open(dictionaryFile(QStringLiteral("en-es")));
    m_dictionaryEn = new core::OfflineDictionary(this);
    m_dictionaryEn->open(dictionaryFile(QStringLiteral("en")));
    m_definitionsEs = new core::OfflineDictionary(this);   // the Dictionary card only, never a translation
    m_definitionsEs->open(dictionaryFile(QStringLiteral("es-es")));
    m_savedWords = new core::SavedWords(this);
    m_savedWords->setDictionaries({m_dictionary, m_dictionaryEnEs, m_dictionaryEn});
    m_savedWords->setWordLog(m_words.get());
    m_translator = new core::TranslationService(this);
    // At Gemini's daily limit a lookup asks first (the owner's request, 2026-12-20; as on the desktop): Main.qml shows
    // the question, answerLimitQuestion takes the answer.
    m_translator->setAsksAtLimit(true);
    connect(m_translator, &core::TranslationService::limitQuestion, this,
            [this](int id, const QString& provider, const QDateTime& renews, const QString& instead) {
                // One at a time: an older lookup's question goes on without the engine.
                if (!m_limitQuestion.isEmpty()) m_translator->answerLimit(m_limitQuestion.value(QStringLiteral("id")).toInt(), false);
                const QString when = renews.isValid() ? QLocale().toString(renews.toLocalTime(), QLocale::ShortFormat) : QString();
                m_limitQuestion = {
                    {QStringLiteral("id"), id},
                    {QStringLiteral("text"), when.isEmpty() ? tr("%1's free limit for today is used up.").arg(provider)
                                                            : tr("%1's free limit for today is used up. The limit renews at %2.").arg(provider, when)},
                    {QStringLiteral("anyway"), tr("Ask %1 Anyway").arg(provider)},
                    {QStringLiteral("other"), instead.isEmpty()                              ? tr("Cancel")
                                              : instead == QLatin1String("Offline dictionary") ? tr("Use the Offline Dictionary")
                                              : instead == QLatin1String("LM Studio")          ? tr("Use LM Studio")
                                                                                               : tr("Use Another Engine")}};
                emit limitQuestionChanged();
            });
    connect(m_translator, &core::TranslationService::limitQuestionWithdrawn, this, [this](int id) {
        if (m_limitQuestion.value(QStringLiteral("id")).toInt() != id) return;
        m_limitQuestion.clear();
        emit limitQuestionChanged();
    });
    // The same word however it was read ("los tobillos" is "tobillo"), as on the desktop: its dictionary form from the
    // offline dictionaries; the words already saved twice merged soon after the start, and after each sync.
    {
        QPointer<core::TranslationService> translator(m_translator);
        core::WordLog::setLemmatizer([translator](const QString& word, const QString& language, const QString& hint) {
            return translator ? translator->offlineDictionaryForm(word, language, hint) : QString();
        });
        // Once, before anything below (or a sync) changes the words: a copy of the library to undo them by (again
        // when the way words are told apart changes: verb forms by their infinitive, 2026-12-07).
        if (m_words)
            m_words->copyLibraryOnce(QDir(m_folder).filePath(
                QStringLiteral("library-before-word-list-changes-%1.sqlite").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd-HHmmss")))));
        QTimer::singleShot(1500, this, [this] {
            if (!m_words) return;
            m_words->forgetHighlightForms();   // forms read before the dictionaries were open
            m_missingCount = -1;
            int changed = m_words->mergeSameWords();
            // Once: Looked Up at least as many times as each word is highlighted, as on the desktop (the counts
            // before kept in the data folder).
            changed += qMax(0, m_words->lookupsFromHighlights(QDir(m_folder).filePath(
                                   QStringLiteral("word-list-lookups-before-%1.tsv").arg(QDate::currentDate().toString(Qt::ISODate)))));
            // Once: the places of the words saved before every place was kept, as on the desktop.
            changed += qMax(0, m_words->fillPlacesOnce());
            if (changed > 0) announce(&MobileApp::wordsChanged);
            // Words with no meaning yet that the dictionary knows now ("se enfurece": enfurecer), as on the desktop.
            QPointer<core::TranslationService> t(m_translator);
            m_words->fillMissingMeaningsSlowly(this, [t](const QString& text, const QString& language) {
                return t ? t->offlineMeaning(text, language) : core::TranslationResult();
            }, [this](int filled) { if (filled > 0) announce(&MobileApp::wordsChanged); });
        });
    }
    m_translator->setCache(m_library.get());
    m_translator->setLogFile(QDir(m_folder).filePath(QStringLiteral("translation-problems.txt")));   // no text, no key
    // LM Studio on a computer in the same Wi-Fi (as on the desktop, after Gemini).
    m_lmStudio = new core::LmStudioProvider(m_net, this);
    // Sentences with no internet (the owner's request, 2026-12-28): the desktop's offline translator, here a library in
    // the app (src/translator); its models are downloaded from Settings or Translate.
    m_offlineTranslator = new core::OfflineTranslator(this);
    m_offlineTranslator->setFolder(QDir(m_folder).filePath(QStringLiteral("translator")));
    m_offlineTranslator->setModelSource(QStringLiteral("es-en"), core::DictionaryDownload::spanishEnglishModel());
#ifdef HAVE_TRANSLATOR_LIBRARY
    m_offlineTranslator->setLibrary(QStringLiteral("biblioglot_translator"));
#elif defined(Q_OS_IOS)
    if (const QString lib = QCoreApplication::applicationDirPath() + QStringLiteral("/Frameworks/biblioglot_translator.framework/biblioglot_translator");
        QFile::exists(lib))
        m_offlineTranslator->setLibrary(lib);
#endif
    connect(m_offlineTranslator, &core::OfflineTranslator::modelProgress, this, [this](const QString&, qint64 got, qint64 total) {
        m_modelProgress = total > 0 ? double(got) / double(total) : 0;
        announce(&MobileApp::downloadChanged);
    });
    connect(m_offlineTranslator, &core::OfflineTranslator::modelFinished, this, [this](const QString&, const QString& error) {
        setMessage(error.isEmpty() ? tr("The offline translator is ready.") : error);
        announce(&MobileApp::downloadChanged);
        announce(&MobileApp::optionsChanged);   // Translate's engines are listed again
    });
    // Speak (the owner's request, 2026-12-28): the phone's own voice reads the sentences, quiet while the microphone
    // listens.
    m_audio = new PhoneAudiobooks(m_library.get(), m_folder, this);
    connect(m_audio, &PhoneAudiobooks::said, this, &MobileApp::setMessage);
    m_speak = new SpeakSession(this);
    m_speak->setWordLog(m_words.get());
    m_speak->setAround([this] {
        SpeakSession::Around a;
        a.offlineBooks = m_settings.offlineBooks;
        if (m_library && m_bookId && !bookOffline()) {
            a.title = m_title;
            a.author = m_library->book(m_bookId).author;
        }
        return a;
    });
    connect(m_speak, &SpeakSession::changed, this, &MobileApp::speakPracticeChanged);
    connect(m_speak, &SpeakSession::changed, this, &MobileApp::speakLevelChanged);
    connect(m_speak, &SpeakSession::levelChanged, this, &MobileApp::speakLevelChanged);
    connect(m_speak, &SpeakSession::sayRequested, this, &MobileApp::speak);
    connect(m_speak, &SpeakSession::hushRequested, this, &MobileApp::stopSpeaking);
    // The Word List last: its meaning was right for another sentence (the owner's rule, 2026-11-27). Each dictionary
    // answers only in its own language, so a reader gets their own (Spanish -> English or English -> Spanish).
    // applyTranslationSettings puts the engines in their order.
    m_translator->setInstant({m_dictionary, m_dictionaryEnEs, m_dictionaryEn});
    // The engines switched on or off, Gemini's model and its wait: a word or passage Gemini hasn't answered by then
    // (2.5 s, as on the desktop) is answered by the next engine; Gemini's late answer is kept for next time (the
    // owner's rule, 2026-11-26).
    applyTranslationSettings();
    // One answer per lookup, from the first engine that can give it (as on the desktop).
    connect(m_translator, &core::TranslationService::finished, this, &MobileApp::onTranslated);
    // Find Missing Meanings counts the words with no meaning: again whenever the Word List changes.
    connect(this, &MobileApp::wordsChanged, this, &MobileApp::findMeaningsChanged);

    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(1500);
    connect(&m_saveTimer, &QTimer::timeout, this, &MobileApp::savePosition);
    connect(this, &MobileApp::annotationsChanged, this, &MobileApp::bookmarkChanged);
    m_alongsideTimer.setSingleShot(true);
    m_alongsideTimer.setInterval(250);
    connect(&m_alongsideTimer, &QTimer::timeout, this, &MobileApp::refreshAlongside);

    // Sync with the user's own Google Drive (Settings > Sync): Google Play services signs in on the phone; a desktop
    // build of this app (the tests) signs in through the browser, as the desktop app does.
    auto* google = new core::WebAccess(this);   // of its own: giving a sync up touches nothing else
#ifdef Q_OS_ANDROID
    m_androidAccount = new AndroidSignIn(m_net, this);
    m_account = m_androidAccount;
    connect(m_androidAccount, &AndroidSignIn::signInFinished, this, [this](bool ok, const QString& error) {
        m_syncProblem = ok ? QString() : error;
        announce(&MobileApp::syncChanged);
        if (ok) syncNow();
    });
    const QString platform = QStringLiteral("android");
    QString name = AndroidSignIn::deviceName();
#else
    m_desktopAccount = new core::google::DesktopSignIn(google, this);
    m_account = m_desktopAccount;
    connect(m_desktopAccount, &core::google::DesktopSignIn::signInFinished, this, [this](bool ok, const QString& error) {
#ifdef Q_OS_IOS
        apple_system::closePage();
#endif
        m_syncProblem = ok ? QString() : error;
        announce(&MobileApp::syncChanged);
        if (ok) syncNow();
    });
#ifdef Q_OS_IOS
    const QString platform = QStringLiteral("ios");
    QString name = apple_system::deviceName();
#else
    const QString platform = QStringLiteral("phone-test");
    QString name;
#endif
#endif
    if (!m_settings.syncDeviceName.trimmed().isEmpty()) name = m_settings.syncDeviceName.trimmed();
    if (name.isEmpty()) name = tr("Phone");
    m_openBrowser = [this](const QUrl& url) {
        if (m_quiet) return;
#ifdef Q_OS_IOS
        apple_system::openPage(url, [this] {   // closed by hand: no sign-in
            m_desktopAccount->cancelSignIn();
            announce(&MobileApp::syncChanged);
        });
#else
        QDesktopServices::openUrl(url);
#endif
    };
    m_drive = new core::google::DriveAppFolder(google, m_account, this);
    m_sync = new core::SyncController(m_library.get(), m_drive, this);
    m_sync->engine().setDevice(name, platform);
    connect(m_account, &core::google::AccessTokens::signedInChanged, this, [this] { announce(&MobileApp::syncChanged); });
    connect(m_sync, &core::SyncController::runningChanged, this, [this] { announce(&MobileApp::syncChanged); });
    connect(m_sync, &core::SyncController::finished, this, &MobileApp::onSynced);
    m_sync->setRetries(core::SyncController::usualRetries());
    m_syncTimer = new QTimer(this);
    m_syncTimer->setInterval(5 * 60 * 1000);
    connect(m_syncTimer, &QTimer::timeout, this, &MobileApp::syncIfAutomatic);
    m_syncTimer->start();

    // The books themselves (as on the desktop): uploaded once, downloaded when opened, or all by a setting; on the
    // phone only over Wi-Fi unless mobile data is allowed (a book being opened always comes).
    m_bookFiles = new core::BookFiles(m_library.get(), m_drive, this);
    m_bookFiles->setFolder(QDir(m_folder).filePath(QStringLiteral("Books from Google Drive")));
    m_bookFiles->setUploads(m_settings.syncUploadBooks);
    m_bookFiles->setDownloadAll(m_settings.syncDownloadAll);
    m_bookFiles->setAllowed([this] { return m_settings.syncMobileData || !onMobileData(); });
    if (QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Metered))
        connect(QNetworkInformation::instance(), &QNetworkInformation::isMeteredChanged, this, [this](bool metered) {
            if (!metered && m_sync) m_bookFiles->update(m_sync->lastListing());   // on Wi-Fi again: what waited
        });
    m_model->setDriveBooks([this] { return m_account && m_account->signedIn(); },
                           [this](const core::LibraryBook& b) { return driveLabel(b); });
    connect(m_sync, &core::SyncController::finished, this, [this](const core::sync::MergeResult& r) {
        if (!r.ok && m_sync->lastListing().isEmpty()) return;
        m_bookFiles->update(m_sync->lastListing());
        refreshLibrary();   // the books only on Drive say so now, with their size
    });
    connect(m_bookFiles, &core::BookFiles::downloaded, this, [this](int id, const QString&) {
        refreshLibrary();
        if (id != m_openAfterDownload) return;
        m_openAfterDownload = 0;
        openBook(id);
    });
    connect(m_bookFiles, &core::BookFiles::downloadFailed, this, [this](int id, const QString& error) {
        m_model->setDriveLabel(id, driveLabel(m_library->book(id)));
        if (id != m_openAfterDownload) return;
        m_openAfterDownload = 0;
        setMessage(tr("The book couldn't be downloaded: %1").arg(error));
    });
    connect(m_bookFiles, &core::BookFiles::progress, this, [this](const QString&, double fraction) {
        if (const int id = m_bookFiles->downloadingBook())
            m_model->setDriveLabel(id, fraction >= 0 ? tr("Downloading… %1").arg(QString::number(int(fraction * 100)) + QStringLiteral(" %"))
                                                     : tr("Downloading…"));
        announce(&MobileApp::syncChanged);
    });
    auto* covers = new QTimer(this);
    covers->setSingleShot(true);
    covers->setInterval(400);
    connect(covers, &QTimer::timeout, this, &MobileApp::refreshLibrary);
    connect(m_bookFiles, &core::BookFiles::coverArrived, covers, qOverload<>(&QTimer::start));
    connect(m_account, &core::google::AccessTokens::signedInChanged, this, [this] {
        if (!m_account->signedIn()) m_bookFiles->cancel();
        refreshLibrary();
    });
}

bool MobileApp::onMobileData() const
{
    if (m_meteredForTests >= 0) return m_meteredForTests == 1;
    const QNetworkInformation* ni = QNetworkInformation::instance();
    return ni && ni->supports(QNetworkInformation::Feature::Metered) && ni->isMetered();
}

QString MobileApp::driveLabel(const core::LibraryBook& b) const
{
    if (!b.path.startsWith(QLatin1String("sync:"))) return {};
    if (m_bookFiles && m_bookFiles->downloadingBook() == b.id) return tr("Downloading…");
    const QString hash = m_library->contentHash(b.id);
    if (m_bookFiles && m_bookFiles->isOnDrive(hash)) {
        const qint64 size = m_bookFiles->sizeOnDrive(hash);
        return size > 0 ? tr("On Google Drive · %1").arg(QLocale().formattedDataSize(size, 1)) : tr("On Google Drive");
    }
    return tr("On Another Device");
}

QVariantMap MobileApp::syncInfo() const { return once(m_syncInfoOnce, [this] { return syncInfoNow(); }); }

QVariantMap MobileApp::syncInfoNow() const
{
    QVariantMap m;
#ifdef Q_OS_ANDROID
    const bool configured = true;   // Google Play services knows the app by its package and signature
    const bool signingIn = m_androidAccount && m_androidAccount->isSigningIn();
#else
    const bool configured = core::google::isConfigured();
    const bool signingIn = m_desktopAccount && m_desktopAccount->isSigningIn();
#endif
    const bool in = m_account && m_account->signedIn();
    m[QStringLiteral("configured")] = configured;
    m[QStringLiteral("signedIn")] = in;
    m[QStringLiteral("signingIn")] = signingIn;
    m[QStringLiteral("account")] = m_settings.syncAccountEmail;
    m[QStringLiteral("running")] = m_sync && m_sync->isRunning();
    m[QStringLiteral("auto")] = m_settings.syncAuto;
    m[QStringLiteral("problem")] = m_syncProblem;
    QString last;
    if (in && m_sync) {
        if (m_sync->isRunning()) last = tr("Syncing…");
        else if (!m_sync->lastError().isEmpty()) last = tr("The last sync didn't finish: %1").arg(m_sync->lastError());
        else if (m_sync->lastSynced().isValid())
            last = tr("Last synced at %1.").arg(QLocale().toString(m_sync->lastSynced().time(), QLocale::ShortFormat));
        else last = tr("Not synced yet.");
    }
    m[QStringLiteral("last")] = last;
    // The guards: deletions held back, and what Undo Last Sync would put back.
    QStringList held;
    QString undo;
    int undoCount = 0;
    if (m_sync) {
        for (const core::sync::HeldDeletions& h : m_sync->engine().heldDeletions()) {
            const QString device = h.deviceName.isEmpty() ? tr("Another device") : h.deviceName;
            QStringList what;
            if (h.notes == 1) what << tr("1 highlight, note or bookmark");
            else if (h.notes > 1) what << tr("%1 highlights, notes and bookmarks").arg(h.notes);
            if (h.books.size() == 1) what << tr("the book “%1”").arg(h.books.first());
            else if (h.books.size() > 1) what << tr("%1 books (%2)").arg(h.books.size()).arg(h.books.join(QStringLiteral(", ")));
            held << tr("%1 deleted %2. They are still here.").arg(device, what.join(tr(" and ")));
        }
        const core::sync::LastSyncChanges c = m_sync->engine().lastSyncChanges();
        undoCount = c.notes;
        const QString when = QLocale().toString(c.when, QLocale::ShortFormat);
        if (c.notes == 1) undo = tr("The sync of %1 removed or changed 1 highlight, note or bookmark.").arg(when);
        else if (c.notes > 1) undo = tr("The sync of %1 removed or changed %2 highlights, notes and bookmarks.").arg(when, QLocale().toString(c.notes));
        else undo = tr("No sync has removed or changed a highlight, note or bookmark here.");
    }
    m[QStringLiteral("held")] = held.join(QLatin1Char('\n'));
    m[QStringLiteral("undo")] = undo;
    m[QStringLiteral("canUndo")] = undoCount > 0;
    m[QStringLiteral("deletionLimit")] = core::sync::SyncEngine::kDeletionLimit;
    // The books moving now ("Uploading Niebla (2 of 9)…"), or the last problem.
    QString books;
    if (in && m_bookFiles) {
        books = m_bookFiles->status();
        if (books.isEmpty() && !m_bookFiles->lastError().isEmpty()) books = tr("A book couldn't be moved: %1").arg(m_bookFiles->lastError());
    }
    m[QStringLiteral("books")] = books;
    return m;
}

void MobileApp::signInGoogle()
{
    m_syncProblem.clear();
#ifdef Q_OS_ANDROID
    m_androidAccount->signIn();
#else
    m_desktopAccount->signIn(m_openBrowser);
#endif
    announce(&MobileApp::syncChanged);
}

void MobileApp::signOutGoogle()
{
    if (m_bookFiles) m_bookFiles->cancel();
#ifdef Q_OS_ANDROID
    m_androidAccount->signOut();
#else
    m_desktopAccount->signOut();
#endif
    m_sync->reset();
    m_settings.syncAccountName.clear();
    m_settings.syncAccountEmail.clear();
    saveSettings();
    dismissSyncedPlace();
    announce(&MobileApp::syncChanged);
}

void MobileApp::syncNow()
{
    if (!m_sync || !m_account || !m_account->signedIn()) return;
    if (m_settings.syncAccountEmail.isEmpty()) {
        // Which account it is, for Settings (asked once).
        QPointer<MobileApp> self(this);
        m_drive->account([self](const QString& name, const QString& email, const QString& error) {
            if (!self || !error.isEmpty()) return;
            self->m_settings.syncAccountName = name;
            self->m_settings.syncAccountEmail = email;
            self->saveSettings();
            self->announce(&MobileApp::syncChanged);
        });
    }
    savePosition();   // this phone's place goes with it
    m_sync->syncNow();
}

void MobileApp::handleBack()
{
    // First to what is open: a sheet, menu or dialog takes Back the way Qt delivers it from the phone (the key press;
    // an open popup closes on it). Only the press is sent: a release nobody took would make Qt close the window.
    QWindow* window = nullptr;
    for (QWindow* w : QGuiApplication::topLevelWindows())
        if (qobject_cast<QQuickWindow*>(w) && w->isVisible()) {
            window = w;
            break;
        }
    // Qt's popups close on Back only in its Android build; elsewhere (the desktop build the tests use) on Escape.
#ifdef Q_OS_ANDROID
    const int key = Qt::Key_Back;
#else
    const int key = Qt::Key_Escape;
#endif
    const bool taken = window && QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(
                                     window, QEvent::KeyPress, key, Qt::NoModifier);
    if (!taken) emit backRequested();
}

bool MobileApp::backAtStart()
{
    if (m_backArmed.isValid() && m_backArmed.elapsed() < 2000) {
        m_backArmed.invalidate();
        return true;
    }
    m_backArmed.start();
    haptic(QStringLiteral("light"));
    const QString said = tr("Press Back again to close");
    setMessage(said);
    // Gone when a second press no longer closes: Settings, opened later, showed it among its own messages (found on the
    // emulator, 2026-12-28).
    QTimer::singleShot(2000, this, [this, said] {
        if (m_message == said && (!m_backArmed.isValid() || m_backArmed.elapsed() >= 1900)) setMessage({});
    });
    return false;
}

void MobileApp::exitApp()
{
    if (m_exitForTests) {
        m_exitForTests();
        return;
    }
#ifdef Q_OS_ANDROID
    // As Android does for an app's first screen on Back (12 and later): the app goes to the background, kept as it is.
    // Quitting Qt's loop left the screen up (found on the emulator, 2026-11-30). On Android's thread, not waited for.
    const QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (activity.isValid()) {
        QNativeInterface::QAndroidApplication::runOnAndroidMainThread([activity] {
            activity.callMethod<jboolean>("moveTaskToBack", "(Z)Z", jboolean(true));
        });
        return;
    }
#endif
#ifndef Q_OS_IOS   // an iPad's apps don't end themselves
    QCoreApplication::quit();
#endif
}

void MobileApp::haptic(const QString& kind)
{
    m_haptics << kind;
#ifdef Q_OS_ANDROID
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (activity.isValid())
        QJniObject::callStaticMethod<void>("org/cincottash/freereader/Haptics", "feedback", "(Landroid/app/Activity;Ljava/lang/String;)V",
                                           activity.object(), QJniObject::fromString(kind).object<jstring>());
#endif
#ifdef Q_OS_IOS
    apple_system::haptic(kind);
#endif
}

void MobileApp::refreshNow()
{
    haptic(QStringLiteral("press"));   // the pull took
    refreshLibrary();
    if (m_account && m_account->signedIn()) syncNow();
}

void MobileApp::answerLimitQuestion(bool anyway)
{
    if (m_limitQuestion.isEmpty()) return;
    const int id = m_limitQuestion.value(QStringLiteral("id")).toInt();
    m_limitQuestion.clear();
    emit limitQuestionChanged();
    m_translator->answerLimit(id, anyway);
}

void MobileApp::syncIfAutomatic()
{
    if (m_settings.syncAuto) syncNow();
}

void MobileApp::deleteHeld()
{
    if (!m_sync) return;
    m_sync->engine().deleteHeld();
    notesCameBack();
}

void MobileApp::keepHeld()
{
    if (!m_sync) return;
    m_sync->engine().keepHeld();
    notesCameBack();
}

QString MobileApp::undoLastSync()
{
    if (!m_sync) return {};
    const int n = m_sync->engine().undoLastSync();
    notesCameBack();
    return n == 1 ? tr("1 highlight, note or bookmark is back.") : tr("%1 highlights, notes and bookmarks are back.").arg(n);
}

QVariantList MobileApp::recentlyDeleted() const
{
    QVariantList out;
    for (const core::sync::DeletedNote& n : core::sync::recentlyDeleted(m_library.get())) {
        QString book = n.bookTitle.isEmpty() ? tr("Unknown book") : n.bookTitle;
        if (!n.pageLabel.isEmpty()) book += QStringLiteral(" · ") + tr("page %1").arg(n.pageLabel);
        const QString when = QLocale().toString(n.deleted, QLocale::ShortFormat);
        out << QVariantMap{{QStringLiteral("uid"), n.uid},
                           {QStringLiteral("text"), n.kind == core::Annotation::Bookmark ? tr("Bookmark: %1").arg(n.text)
                                                                                          : QStringLiteral("“%1”").arg(n.text)},
                           {QStringLiteral("note"), n.note},
                           {QStringLiteral("book"), book},
                           {QStringLiteral("deleted"), n.by.isEmpty() ? tr("Deleted %1").arg(when) : tr("Deleted %1 on %2").arg(when, n.by)},
                           {QStringLiteral("color"), n.color},
                           {QStringLiteral("canRestore"), n.canRestore}};
    }
    return out;
}

bool MobileApp::restoreDeleted(const QString& uid)
{
    const bool ok = core::sync::restoreDeleted(m_library.get(), uid);
    if (ok) notesCameBack();
    return ok;
}

int MobileApp::restoreAllDeleted()
{
    int n = 0;
    for (const core::sync::DeletedNote& d : core::sync::recentlyDeleted(m_library.get()))
        if (d.canRestore && core::sync::restoreDeleted(m_library.get(), d.uid)) ++n;
    if (n) notesCameBack();
    return n;
}

void MobileApp::notesCameBack()
{
    // Highlights restored, kept or deleted: the open book and the library show it, and the other devices get it.
    refreshLibrary();
    if (m_bookId) emit annotationsChanged();
    announce(&MobileApp::syncChanged);
    syncIfAutomatic();
}

void MobileApp::onSynced(const core::sync::MergeResult& r)
{
    announce(&MobileApp::syncChanged);
    if (!r.changed() && !r.settingsChanged) return;
    if (m_words) m_words->mergeSameWords();   // another device's words read another way than here: one word
    refreshLibrary();
    announce(&MobileApp::wordsChanged);
    if (!m_bookId || !r.booksChanged.contains(m_library->contentHash(m_bookId))) return;
    emit annotationsChanged();
    // A place further on, read on another device since this phone read: offered, not jumped to.
    const core::sync::PlaceChoice place = core::sync::placeToOpen(m_library.get(), m_bookId);
    if (!place.found || place.openDevice.isEmpty() || !place.news) return;   // only what another device read since
    core::Position at = place.open.position;
    if (!place.open.cfi.isEmpty()) m_engine->positionForCfi(place.open.cfi, &at);
    const core::Book* book = m_engine->book();
    if (!book || at.spine < 0 || at.spine >= int(book->spine.size())) return;
    // Already there (the place is on the screen showing) or behind it: nothing to do. The screen decides, not the page
    // number or a distance: a computer's screen holds several of the phone's (the owner's report, 2026-12-13).
    const core::Position a = m_screenStart.spine >= 0 ? m_screenStart : m_position;
    const core::Position e = m_screenStart.spine >= 0 ? m_screenEnd : m_position;
    if (at < a) return;
    if (at.spine == a.spine && (at.offset - a.offset < 200 || (e.spine == a.spine && at.offset < e.offset))) return;
    const auto ix = m_engine->index();
    const QString page = ix ? ix->pageLabel(at) : QString();
    const QString device = place.openDevice;
    // Offered once while the book is open (the owner's report, 2026-11-30: it "asks me continuously").
    const QString offered = QStringLiteral("%1:%2").arg(at.spine).arg(at.offset);
    if (offered == m_syncedOffered) return;
    m_syncedOffered = offered;
    if (!m_movedSinceOpen) {
        // Nothing turned or jumped to since the book opened: it goes there, as it would have opened there had the sync
        // come first (the owner's report, 2026-12-04); the page it opened at is Back to Page …
        jumpTo(at);
        m_turnsHere = kTurnsToRead;   // a place read (on that device), as when a book opens there
        m_savedAt = at;               // not news to send back until the reader moves on from it
        dismissSyncedPlace();
        setMessage(page.isEmpty() ? tr("Moved to the place read on %1.").arg(device) : tr("Moved to page %1, read on %2.").arg(page, device));
        return;
    }
    m_syncedTarget = at;
    m_syncedPlace = QVariantMap{{QStringLiteral("text"), page.isEmpty() ? tr("Go to the Place Read on %1").arg(device)
                                                                         : tr("Go to Page %1 (Read on %2)").arg(page, device)}};
    emit syncedPlaceChanged();
}

void MobileApp::goToSyncedPlace()
{
    if (m_syncedTarget.spine >= 0 && m_bookId) jumpTo(m_syncedTarget);
    dismissSyncedPlace();
}

void MobileApp::dismissSyncedPlace()
{
    m_syncedTarget = {-1, 0};
    if (m_syncedPlace.isEmpty()) return;
    m_syncedPlace.clear();
    emit syncedPlaceChanged();
}

MobileApp::~MobileApp()
{
    savePosition();
    saveSettingsNow();
    delete m_audio;   // keeps its place in the library, which goes before the children do
    m_audio = nullptr;
}

QAbstractItemModel* MobileApp::books() const { return m_model; }
int MobileApp::bookCount() const { return m_model->rowCount(); }

void MobileApp::setMessage(const QString& text)
{
    m_message = text;
    m_unhighlighted = {};   // Undo belongs to its own message
    emit messageChanged();
}

QString MobileApp::version() const { return QStringLiteral(APP_VERSION); }

void MobileApp::updateInsets()
{
    android_system::setLightSystemBars(!pageColors().dark);
    android_system::requestSystemBarInsets(this, [this](QMargins m) { takeInsets(m, screenSideways()); });
}

bool MobileApp::screenSideways()
{
    const QScreen* s = QGuiApplication::primaryScreen();
    return s && s->size().width() > s->size().height();
}

void MobileApp::takeInsets(const QMargins& m, bool sideways)
{
    QString& kept = sideways ? m_settings.barsSideways : m_settings.barsUpright;
    const QString now = QStringLiteral("%1,%2,%3,%4").arg(m.left()).arg(m.top()).arg(m.right()).arg(m.bottom());
    if (kept != now) {
        kept = now;
        m_settingsTimer.start();
    }
    if (m == m_insets) return;
    m_insets = m;
    emit insetsChanged();
}

void MobileApp::recallInsets(bool sideways)
{
    const QStringList kept = (sideways ? m_settings.barsSideways : m_settings.barsUpright).split(QLatin1Char(','));
    if (kept.size() != 4) return;
    // Within reason, whatever the file says: a bar is never a quarter of a screen.
    auto side = [&kept](int i) { return qBound(0, kept[i].toInt(), 120); };
    const QMargins m(side(0), side(1), side(2), side(3));
    if (m == m_insets) return;
    m_insets = m;
    emit insetsChanged();
}

void MobileApp::setFontScale(double scale)
{
    // Android goes up to 2: at that size the screens' rows of buttons have no room left on a small phone.
    scale = scale > 0 ? qBound(0.85, scale, 1.6) : 1;
    if (qFuzzyCompare(scale, m_fontScale)) return;
    m_fontScale = scale;
    emit fontScaleChanged();
}

QString MobileApp::dictionaryFile(const QString& key) const
{
    for (const DictionaryKind& k : kDictionaries)
        if (key == QLatin1String(k.key)) return QDir(m_folder).filePath(QStringLiteral("dictionaries/") + QLatin1String(k.file));
    return {};
}

core::OfflineDictionary* MobileApp::dictionaryFor(const QString& key) const
{
    if (key == QLatin1String("es")) return m_dictionary;
    if (key == QLatin1String("en-es")) return m_dictionaryEnEs;
    if (key == QLatin1String("en")) return m_dictionaryEn;
    if (key == QLatin1String("es-es")) return m_definitionsEs;
    return nullptr;
}

core::OfflineDictionary* MobileApp::translatingDictionary() const
{
    // The one into the reader's language: Spanish -> English for an English reader, English -> Spanish for a Spanish one.
    return core::languages::readerLanguage() == QLatin1String("es") ? m_dictionaryEnEs : m_dictionary;
}

QStringList MobileApp::dictionaryKeys() const
{
    // The dictionaries a reader can use: the one into their language, then the definitions (both languages).
    return core::languages::readerLanguage() == QLatin1String("es") ? QStringList{QStringLiteral("en-es"), QStringLiteral("es-es"), QStringLiteral("en")}
                                                                    : QStringList{QStringLiteral("es"), QStringLiteral("es-es"), QStringLiteral("en")};
}

// ---------------------------------------------------------------- library

QString MobileApp::copyIntoApp(const QUrl& url, QString* error)
{
    // A content:// address (Android's file picker) is read through Qt's Android file support; a file:// one directly.
    const QString source = url.isLocalFile() ? url.toLocalFile() : url.toString();
    QString name = safeFileName(QFileInfo(source).fileName());
    QDir dir(QDir(m_folder).filePath(QStringLiteral("books")));
    dir.mkpath(QStringLiteral("."));
    // Copied in first under a temporary name: a picked file often has no name ending (content://…), so the
    // format is read from its first bytes before it gets its name.
    const QString incoming = dir.filePath(QStringLiteral(".incoming"));
    QFile::remove(incoming);
    if (!QFile::copy(source, incoming)) {
        *error = tr("The book couldn't be copied into the app.");
        return {};
    }
    if (!knownSuffix(name)) {
        QFile f(incoming);
        const QByteArray head = f.open(QIODevice::ReadOnly) ? f.read(4096) : QByteArray();
        f.close();
        const QString suffix = core::convert::bookSuffixFromBytes(head);
        if (suffix.isEmpty() || !core::FormatRegistry::instance().fileSuffixes().contains(suffix)) {
            QFile::remove(incoming);
            *error = tr("This file isn't a book Biblioglot can open.");
            return {};
        }
        if (name.isEmpty() || name.startsWith(QLatin1Char('.'))) name = QStringLiteral("book");
        name += QLatin1Char('.') + suffix;
    }
    // "Book.fb2.zip" keeps both parts of its ending when a number is added.
    QString base = name, ending;
    for (const QString& s : core::FormatRegistry::instance().fileSuffixes())
        if (name.toLower().endsWith(QLatin1Char('.') + s) && s.size() + 1 > ending.size()) {
            ending = name.right(s.size() + 1);
            base = name.left(name.size() - ending.size());
        }
    QString target = dir.filePath(name);
    for (int i = 2; QFileInfo::exists(target); ++i) target = dir.filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ending));
    if (!QFile::rename(incoming, target)) {
        QFile::remove(incoming);
        *error = tr("The book couldn't be copied into the app.");
        return {};
    }
    return target;
}

void MobileApp::importBook(const QUrl& url)
{
    if (!m_library || !url.isValid()) return;
    QString error;
    const QString target = copyIntoApp(url, &error);
    if (target.isEmpty()) {
        setMessage(error);
        return;
    }
    m_busy = true;
    emit busyChanged();
    setMessage(tr("Adding %1…").arg(QFileInfo(target).completeBaseName()));
    m_importer->add({target});
}

void MobileApp::locateBook(int bookId, const QUrl& url)
{
    if (!m_library || !url.isValid() || m_library->book(bookId).id == 0) return;
    QString error;
    const QString target = copyIntoApp(url, &error);
    if (target.isEmpty()) {
        setMessage(error);
        return;
    }
    m_locating = bookId;
    m_busy = true;
    emit busyChanged();
    setMessage(tr("Reading %1…").arg(QFileInfo(target).completeBaseName()));
    m_importer->add({target});
}

// ---------------------------------------------------------------- the library screen

void MobileApp::refreshLibrary()
{
    m_model->refresh();
    announce(&MobileApp::libraryChanged);
}

QString MobileApp::libraryFilter() const { return m_model->filter(); }
QString MobileApp::librarySearch() const { return m_model->search(); }

void MobileApp::setLibraryFilter(const QString& key)
{
    if (key == m_model->filter()) return;
    m_model->setView(key, m_model->search(), m_settings.librarySort);
    announce(&MobileApp::libraryChanged);
}

void MobileApp::setLibrarySearch(const QString& text)
{
    if (text == m_model->search()) return;
    m_model->setView(m_model->filter(), text, m_settings.librarySort);
    announce(&MobileApp::libraryChanged);
}

void MobileApp::setLibrarySort(const QString& key)
{
    static const QStringList keys{"recent", "title", "author", "language", "progress", "added", "custom"};
    if (!keys.contains(key) || key == m_settings.librarySort) return;
    // Custom chosen before any book was moved: it starts as the books show now, so nothing jumps.
    if (key == QLatin1String("custom") && m_settings.libraryCustomOrder.isEmpty()) {
        m_settings.setCustomOrder(m_model->allInOrder());
        m_model->setCustomRanks(m_settings.customRanks());
    }
    m_settings.librarySort = key;
    m_settings.librarySortReversed = false;   // another sort starts its own way round (A to Z, newest first)
    saveSettings();
    m_model->setReversed(false);
    m_model->setView(m_model->filter(), m_model->search(), key);
    announce(&MobileApp::libraryChanged);
}

void MobileApp::moveBook(int id, int anchor, bool after)
{
    if (id <= 0 || anchor <= 0 || id == anchor) return;
    m_settings.setCustomOrder(Settings::moveBooks(m_model->allInOrder(), {id}, anchor, after));
    m_model->setCustomRanks(m_settings.customRanks());
    if (m_settings.librarySort != QLatin1String("custom")) setLibrarySort(QStringLiteral("custom"));   // saves
    else saveSettings();
    announce(&MobileApp::libraryChanged);
}

void MobileApp::resetLibraryOrder()
{
    m_settings.libraryCustomOrder.clear();
    m_model->setCustomRanks({});
    if (m_settings.librarySort == QLatin1String("custom")) setLibrarySort(QStringLiteral("recent"));   // saves
    else saveSettings();
    announce(&MobileApp::libraryChanged);
}

int MobileApp::lastShownBook() const
{
    const int n = m_model->rowCount();
    return n > 0 ? m_model->data(m_model->index(n - 1), BookListModel::IdRole).toInt() : 0;
}

void MobileApp::setLibrarySortReversed(bool on)
{
    if (on == m_settings.librarySortReversed) return;
    m_settings.librarySortReversed = on;
    saveSettings();
    m_model->setReversed(on);
    announce(&MobileApp::libraryChanged);
}

void MobileApp::setLibraryList(bool on)
{
    if (on == m_settings.libraryList) return;
    m_settings.libraryList = on;
    saveSettings();
    announce(&MobileApp::libraryChanged);
}

QVariantList MobileApp::librarySorts() const
{
    const QList<std::pair<QString, QString>> sorts{{QStringLiteral("recent"), tr("Recently Read")}, {QStringLiteral("title"), tr("Title")},
                                                   {QStringLiteral("author"), tr("Author")},        {QStringLiteral("language"), tr("Language")},
                                                   {QStringLiteral("progress"), tr("Progress")},    {QStringLiteral("added"), tr("Date Added")},
                                                   {QStringLiteral("custom"), tr("Custom")}};
    QVariantList out;
    for (const auto& [k, n] : sorts) out << QVariantMap{{QStringLiteral("key"), k}, {QStringLiteral("name"), n}};
    return out;
}

int MobileApp::shownBookCount() const { return m_model->rowCount(); }

QVariantList MobileApp::libraryFilters() const
{
    // As the desktop's side panel: Library (all, reading, finished, not started), the languages, the collections.
    QVariantList out;
    if (!m_library) return out;
    const QList<core::LibraryBook> books = m_library->books();
    int reading = 0, finished = 0, notStarted = 0;
    QMap<QString, int> langs;
    for (const core::LibraryBook& b : books) {
        if (b.finished()) ++finished;
        else if (b.started()) ++reading;
        else ++notStarted;
        const QString code = b.language.section(QLatin1Char('-'), 0, 0).toLower();
        if (!code.isEmpty()) ++langs[code];
    }
    auto add = [&](const QString& key, const QString& name, int count, const QString& group) {
        out << QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("name"), name}, {QStringLiteral("count"), count}, {QStringLiteral("group"), group}};
    };
    const QString library = tr("Library"), languages = tr("Languages"), collections = tr("Collections");
    add(QStringLiteral("all"), tr("All Books"), int(books.size()), library);
    add(QStringLiteral("reading"), tr("Reading"), reading, library);
    add(QStringLiteral("finished"), tr("Finished"), finished, library);
    add(QStringLiteral("notstarted"), tr("Not Started"), notStarted, library);
    if (langs.size() > 1) {
        QList<std::pair<QString, QString>> named;
        for (auto it = langs.cbegin(); it != langs.cend(); ++it) named.push_back({core::languages::displayName(it.key()), it.key()});
        std::sort(named.begin(), named.end());
        for (const auto& [name, code] : named) add(QStringLiteral("lang:") + code, name, langs.value(code), languages);
    }
    for (const core::Collection& c : m_library->collections()) add(QStringLiteral("collection:%1").arg(c.id), c.name, c.count, collections);
    return out;
}

QVariantMap MobileApp::continueReading() const { return once(m_continueReadingOnce, [this] { return continueReadingNow(); }); }

QVariantMap MobileApp::continueReadingNow() const
{
    // The book read last that isn't finished and is still there (as the desktop's Continue Reading).
    if (!m_library) return {};
    const core::LibraryBook* best = nullptr;
    const QList<core::LibraryBook> books = m_library->books();
    for (const core::LibraryBook& b : books)
        if (b.lastOpened.isValid() && !b.finished() && QFileInfo::exists(b.path) && (!best || b.lastOpened > best->lastOpened)) best = &b;
    if (!best) return {};
    // Its place is the one the book opens at, whichever device it was read on (Library::books; the card said page 42
    // while the book opened on page 45: the owner's screenshot, 2026-12-16).
    QVariantMap m{{QStringLiteral("id"), best->id}, {QStringLiteral("title"), best->title}, {QStringLiteral("hasCover"), best->hasCover},
                  {QStringLiteral("progress"), best->progress},
                  {QStringLiteral("percent"), QLocale().toString(int(std::floor(best->progress * 100 + 1e-6))) + QStringLiteral(" %")}};
    if (!best->pageLabel.isEmpty() && !best->pageCount.isEmpty())
        m.insert(QStringLiteral("page"), tr("Page %1 of %2").arg(best->pageLabel, best->pageCount));
    return m;
}

QString MobileApp::createCollection(const QString& name, int bookId)
{
    if (!m_library) return tr("The library isn't open.");
    if (name.trimmed().isEmpty()) return tr("Type a name for the collection.");
    const int id = m_library->createCollection(name.trimmed());
    if (!id) return tr("There is already a collection called “%1”.").arg(name.trimmed());
    if (bookId > 0) m_library->addToCollection(id, bookId);
    refreshLibrary();
    return {};
}

QString MobileApp::renameCollection(int id, const QString& name)
{
    if (!m_library) return tr("The library isn't open.");
    if (name.trimmed().isEmpty()) return tr("Type a name.");
    if (!m_library->renameCollection(id, name.trimmed())) return tr("That name is taken.");
    refreshLibrary();
    return {};
}

void MobileApp::deleteCollection(int id)
{
    if (!m_library) return;
    m_library->deleteCollection(id);
    if (m_model->filter() == QStringLiteral("collection:%1").arg(id)) m_model->setView(QStringLiteral("all"), m_model->search(), m_settings.librarySort);
    refreshLibrary();
}

QVariantList MobileApp::collectionsFor(int bookId) const
{
    QVariantList out;
    if (!m_library) return out;
    const QHash<int, QSet<int>> members = m_library->collectionMembers();
    for (const core::Collection& c : m_library->collections())
        out << QVariantMap{{QStringLiteral("id"), c.id}, {QStringLiteral("name"), c.name}, {QStringLiteral("has"), members.value(c.id).contains(bookId)}};
    return out;
}

void MobileApp::setInCollection(int collectionId, int bookId, bool on)
{
    if (!m_library) return;
    if (on) m_library->addToCollection(collectionId, bookId);
    else m_library->removeFromCollection(collectionId, bookId);
    refreshLibrary();
}

static QString pickLanguage(const core::LibraryBook& b)
{
    const QString code = b.language.section(QLatin1Char('-'), 0, 0).toLower();
    return code.isEmpty() ? QStringLiteral("none") : code;
}

static QString pickStatus(const core::LibraryBook& b)
{
    return b.finished() ? QStringLiteral("finished") : b.started() ? QStringLiteral("reading") : QStringLiteral("notstarted");
}

QVariantMap MobileApp::pickFilters(int collectionId) const
{
    if (!m_library) return {};
    const QSet<int> in = m_library->collectionMembers().value(collectionId);
    QMap<QString, int> languages, statuses;
    const QList<core::LibraryBook> books = m_library->books(m_account && m_account->signedIn());
    for (const core::LibraryBook& b : books) {
        if (in.contains(b.id)) continue;
        ++languages[pickLanguage(b)];
        ++statuses[pickStatus(b)];
    }
    QVariantList named, states;
    auto entry = [](const QString& key, const QString& name, int count) {
        return QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("name"), name}, {QStringLiteral("count"), count}};
    };
    for (auto it = languages.cbegin(); it != languages.cend(); ++it)
        named << entry(it.key(), it.key() == QLatin1String("none") ? tr("Unknown Language") : core::languages::displayTitle(it.key()), it.value());
    std::sort(named.begin(), named.end(), [](const QVariant& a, const QVariant& b) {   // by name, those that name none last
        const QVariantMap x = a.toMap(), y = b.toMap();
        const bool nx = x.value(QStringLiteral("key")) == QLatin1String("none"), ny = y.value(QStringLiteral("key")) == QLatin1String("none");
        return nx != ny ? ny : x.value(QStringLiteral("name")).toString().localeAwareCompare(y.value(QStringLiteral("name")).toString()) < 0;
    });
    const std::pair<QString, QString> all[] = {{QStringLiteral("notstarted"), tr("Not Started")}, {QStringLiteral("reading"), tr("Reading")}, {QStringLiteral("finished"), tr("Finished")}};
    for (const auto& [key, name] : all)
        if (const int n = statuses.value(key)) states << entry(key, name, n);
    return {{QStringLiteral("languages"), named}, {QStringLiteral("statuses"), states}};
}

QVariantList MobileApp::booksToPick(int collectionId, const QString& search, const QString& language, const QString& status) const
{
    QVariantList out;
    if (!m_library) return out;
    const QSet<int> in = m_library->collectionMembers().value(collectionId);
    const QStringList words = core::foldForSearch(search.simplified(), false, false).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QList<core::LibraryBook> books = m_library->books(m_account && m_account->signedIn());   // those on Google Drive only too, as the library shows them
    QCollator collator;
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    collator.setNumericMode(true);
    std::stable_sort(books.begin(), books.end(), [&](const core::LibraryBook& a, const core::LibraryBook& b) { return collator.compare(a.title, b.title) < 0; });
    for (const core::LibraryBook& b : std::as_const(books)) {
        if (in.contains(b.id) || (!language.isEmpty() && pickLanguage(b) != language) || (!status.isEmpty() && pickStatus(b) != status)) continue;
        const QString text = words.isEmpty() ? QString() : core::foldForSearch(b.title + QLatin1Char(' ') + b.author, false, false);
        if (!std::all_of(words.cbegin(), words.cend(), [&](const QString& w) { return text.contains(w); })) continue;
        out << QVariantMap{{QStringLiteral("id"), b.id}, {QStringLiteral("title"), b.title}, {QStringLiteral("author"), b.author}, {QStringLiteral("hasCover"), b.hasCover}};
    }
    return out;
}

void MobileApp::addBooksToCollection(int collectionId, const QVariantList& bookIds)
{
    if (!m_library || bookIds.isEmpty()) return;
    QList<int> ids;
    for (const QVariant& id : bookIds) ids << id.toInt();
    m_library->addToCollection(collectionId, ids);
    refreshLibrary();
    setLibraryFilter(QStringLiteral("collection:%1").arg(collectionId));
}

void MobileApp::setFinished(int bookId, bool finished)
{
    if (!m_library) return;
    m_library->setFinished(bookId, finished);
    refreshLibrary();
}

bool MobileApp::isFinished(int bookId) const { return m_library && m_library->book(bookId).finished(); }

bool MobileApp::isStarted(int bookId) const
{
    if (!m_library) return false;
    const core::LibraryBook b = m_library->book(bookId);
    return b.started() || b.finished();
}

bool MobileApp::markUnread(int bookId)
{
    // Mark as Unread (the owner's request, 2026-12-04): the place in it forgotten here and, at the next sync, on the
    // other devices. Highlights, notes, bookmarks, words and the reading time stay. Never the book being read.
    if (!m_library || (isReading() && bookId == m_bookId) || !m_library->markUnread(bookId)) return false;
    haptic(QStringLiteral("confirm"));
    refreshLibrary();
    syncIfAutomatic();
    return true;
}

QVariantMap MobileApp::bookDetails(int bookId) const
{
    if (!m_library) return {};
    const core::LibraryBook b = m_library->book(bookId);
    if (!b.id) return {};
    return {{QStringLiteral("title"), b.title},
            {QStringLiteral("author"), b.author},
            {QStringLiteral("language"), b.language.isEmpty() ? QString() : core::languages::displayTitle(b.language.section(QLatin1Char('-'), 0, 0).toLower())},
            {QStringLiteral("progress"), b.finished() ? tr("Finished")
                                         : b.progress > 0.0005 ? QLocale().toString(int(std::floor(b.progress * 100 + 1e-6))) + QStringLiteral(" %")
                                                               : tr("Not Started")},
            {QStringLiteral("added"), b.added.isValid() ? core::detailsDate(b.added.toLocalTime().date()) : QString()},
            {QStringLiteral("hasCover"), b.hasCover},
            {QStringLiteral("missing"), !b.path.startsWith(QLatin1String("sync:")) && !QFileInfo::exists(b.path)}};
}

void MobileApp::readInsides(int bookId)
{
    if (!m_library) return;
    const core::LibraryBook b = m_library->book(bookId);
    if (!m_insides) {
        m_insides = new core::BookInsidesReader(this);
        connect(m_insides, &core::BookInsidesReader::ready, this, [this](const core::BookInsides& found) {
            QVariantMap more{{QStringLiteral("description"), found.description}, {QStringLiteral("reason"), found.dialect.reason()}};
            if (found.dialect.region != core::Dialect::Unknown)
                more.insert(QStringLiteral("language"), found.dialect.named(bookDetails(m_insidesOf).value(QStringLiteral("language")).toString()));
            emit insidesRead(m_insidesOf, more);
        });
    }
    m_insidesOf = bookId;
    m_insides->read(b.path, b.language);   // (not there, or on Google Drive only: nothing follows)
}

bool MobileApp::setBookDetails(int bookId, const QString& title, const QString& author)
{
    // Edit Details… (the owner's request, 2026-11-30): shown everywhere, and sent to the other devices.
    if (!m_library || !m_library->setDetails(bookId, title, author)) return false;
    haptic(QStringLiteral("confirm"));
    if (bookId == m_bookId) {
        m_title = title.trimmed();
        emit readingChanged();
    }
    refreshLibrary();
    syncIfAutomatic();
    return true;
}

// ---------------------------------------------------------------- your language and the welcome

QVariantList MobileApp::readerLanguages() const
{
    QVariantList out;
    for (const QString& c : core::languages::readerLanguages()) {
        QString name = core::languages::nativeName(c);
        if (!name.isEmpty()) name[0] = name[0].toUpper();
        out << QVariantMap{{QStringLiteral("code"), c}, {QStringLiteral("name"), name}};
    }
    return out;
}

QString MobileApp::suggestedLanguage() const { return core::languages::suggestedReaderLanguage(); }

void MobileApp::setReaderLanguage(const QString& code)
{
    if (!core::languages::readerLanguages().contains(code) || code == m_settings.readerLanguage) return;
    m_settings.readerLanguage = code;
    saveSettings();
    core::languages::setReaderLanguage(code);
    installInterfaceLanguage(code, m_folder);
    // Every screen's text again, and what depends on the language: the dictionaries offered, the cached answers
    // (in the other language: asked again), the names of languages and filters.
    if (m_qml) m_qml->retranslate();
    m_alongsideEnglish.clear();
    m_alongsideOffline.clear();
    m_alongsideGaveUp.clear();
    closeLookup();
    closeCard();
    updateLocation();
    m_audio->retranslate();
    emit languageChanged();
    emit translationChanged();
    announce(&MobileApp::downloadChanged);
    announce(&MobileApp::optionsChanged);
    announce(&MobileApp::libraryChanged);
    emit lookChanged();
    emit alongsideChanged();
    announce(&MobileApp::wordsChanged);
    announce(&MobileApp::practiceChanged);
    if (m_settings.showBilingual) refreshAlongside();
}

QVariantList MobileApp::dictionariesFor(const QString& reader) const
{
    // The welcome's list, for the language chosen there (before it is set): that reader's dictionaries.
    const QStringList keys = reader == QLatin1String("es") ? QStringList{QStringLiteral("en-es"), QStringLiteral("en"), QStringLiteral("es-es")}
                                                           : QStringList{QStringLiteral("es"), QStringLiteral("es-es"), QStringLiteral("en")};
    QVariantList out;
    for (const QString& key : keys) {
        const core::OfflineDictionary* d = dictionaryFor(key);
        out << QVariantMap{{QStringLiteral("key"), key},
                           {QStringLiteral("title"), dictionaryTitle(key)},
                           {QStringLiteral("sizeMb"), int((sourceFor(key).size + 500000) / 1000000)},
                           {QStringLiteral("installed"), d && d->info().ok},
                           {QStringLiteral("suggested"), key == keys.first()}};
    }
    return out;
}

void MobileApp::finishWelcome(const QString& reader, const QStringList& downloads)
{
    m_settings.welcomeShown = true;
    saveSettings();
    setReaderLanguage(reader);
    for (const QString& key : downloads)
        if (dictionaryFor(key) && !dictionaryFor(key)->info().ok) downloadDictionary(key);
    emit languageChanged();
}

// ---------------------------------------------------------------- Statistics

bool MobileApp::statsEmpty() const { return core::nothingToCount(m_library.get()); }

namespace {

QVariantList styleChoices(const core::stats::Card& c)
{
    QVariantList out;
    for (const QString& s : core::stats::stylesOf(c)) out << QVariantMap{{QStringLiteral("key"), s}, {QStringLiteral("name"), core::stats::styleName(s)}};
    return out;
}

}  // namespace

QVariantList MobileApp::dashboard(int bookId, bool narrow, bool halves) const
{
    // The open book's time so far counts too.
    if (m_library) {
        const_cast<MobileApp*>(this)->creditReading(false, 0);
        const_cast<MobileApp*>(this)->flushReading();
    }
    core::stats::Range range;
    range.days = m_settings.statsRangeDays;
    range.bookId = bookId;
    m_statsCards.clear();
    for (const core::stats::Card& c : core::stats::dashboard(m_library.get(), range, m_statsToday ? m_statsToday() : QDate::currentDate(), &m_statsHeadline))
        m_statsCards.insert(c.id, c);
    QVariantList out;
    for (const QString& id : core::stats::orderedIds(m_settings.statsOrder, core::stats::cardIds(true))) {
        if (m_settings.statsHidden.contains(id) || !m_statsCards.contains(id)) continue;
        const core::stats::Card& c = m_statsCards[id];
        QVariantMap m = core::stats::toVariant(c);
        const QString chosen = core::stats::chosenStyle(c, m_settings.statsStyles);
        m.insert(QStringLiteral("chosen"), chosen);
        m.insert(QStringLiteral("styles"), styleChoices(c));
        m.insert(QStringLiteral("wideNow"), core::stats::chosenWide(c, m_settings.statsWide, narrow));
        m.insert(QStringLiteral("halfFits"), !narrow || (halves && core::stats::fitsHalf(chosen)));
        out << m;
    }
    return out;
}

bool MobileApp::statsHalves(double width, double textScale) const { return core::stats::roomForHalves(width, textScale); }

QVariantMap MobileApp::statsPlaces(const QStringList& ids, double width, double textScale) const
{
    QList<core::stats::Placed> cards;
    QStringList known;
    const bool narrow = core::stats::isNarrow(width, true);
    for (const QString& id : ids) {
        const auto it = m_statsCards.constFind(id);
        if (it == m_statsCards.cend()) continue;
        known << id;
        cards << core::stats::Placed{&*it, core::stats::chosenStyle(*it, m_settings.statsStyles), core::stats::chosenWide(*it, m_settings.statsWide, narrow),
                                     core::stats::pairValue(m_settings.statsWide, id) == QLatin1String("0")};
    }
    const core::stats::Places at = core::stats::arrange(cards, qMax(1.0, width), true, textScale);
    QVariantMap places;
    for (int i = 0; i < known.size(); ++i)
        places.insert(known[i], QVariantMap{{QStringLiteral("x"), at.rects[i].x()}, {QStringLiteral("y"), at.rects[i].y()},
                                            {QStringLiteral("width"), at.rects[i].width()}, {QStringLiteral("height"), at.rects[i].height()}});
    return {{QStringLiteral("places"), places}, {QStringLiteral("height"), at.height}};
}

QVariantMap MobileApp::statsColors(const QColor& page, const QColor& text, const QColor& muted, bool dark) const
{
    const core::stats::TileColors plain = core::stats::tileColors(QStringLiteral("plain"), {page, text, muted, dark});
    return {{QStringLiteral("ground"), plain.ground}, {QStringLiteral("text"), plain.text}, {QStringLiteral("dim"), plain.dim},
            {QStringLiteral("chosen"), plain.text},   {QStringLiteral("ink"), core::stats::inkOn(plain.text)},
            {QStringLiteral("quiet"), core::stats::readableOn(muted, page, 4.5)}};
}

QVariantList MobileApp::dashboardChoices(bool narrow, bool halves) const
{
    QVariantList out;
    // By group (as the desktop's Customize lists them).
    for (const core::stats::Card& c : core::stats::dashboard(nullptr, core::stats::Range(), QDate::currentDate()))
        out << QVariantMap{{QStringLiteral("id"), c.id},
                           {QStringLiteral("group"), c.group},
                           {QStringLiteral("title"), c.title},
                           {QStringLiteral("about"), c.about},
                           {QStringLiteral("shown"), !m_settings.statsHidden.contains(c.id)},
                           {QStringLiteral("chosen"), core::stats::chosenStyle(c, m_settings.statsStyles)},
                           {QStringLiteral("styles"), styleChoices(c)},
                           {QStringLiteral("wideNow"), core::stats::chosenWide(c, m_settings.statsWide, narrow)},
                           {QStringLiteral("halfFits"), !narrow || (halves && core::stats::fitsHalf(core::stats::chosenStyle(c, m_settings.statsStyles)))}};
    return out;
}

void MobileApp::setStatsCardShown(const QString& id, bool shown)
{
    m_settings.statsHidden.removeAll(id);
    if (!shown) m_settings.statsHidden << id;
    saveSettings();
    emit statsLayoutChanged();
}

void MobileApp::setStatsCardStyle(const QString& id, const QString& style)
{
    core::stats::setPair(m_settings.statsStyles, id, style);
    saveSettings();
    emit statsLayoutChanged();
}

void MobileApp::setStatsCardWide(const QString& id, bool wide)
{
    core::stats::setPair(m_settings.statsWide, id, wide ? QStringLiteral("1") : QStringLiteral("0"));
    saveSettings();
    emit statsLayoutChanged();
}

void MobileApp::setStatsOrder(const QStringList& shown)
{
    // The hidden cards keep their places among the others.
    QStringList order = core::stats::orderedIds(m_settings.statsOrder, core::stats::cardIds(true));
    int k = 0;
    for (QString& id : order)
        if (!m_settings.statsHidden.contains(id) && k < shown.size()) id = shown[k++];
    m_settings.statsOrder = order;
    saveSettings();
}

void MobileApp::moveStatsCard(const QString& id, bool toStart)
{
    QStringList order = core::stats::orderedIds(m_settings.statsOrder, core::stats::cardIds(true));
    if (!order.contains(id)) return;
    order.removeAll(id);
    toStart ? order.prepend(id) : order.append(id);
    m_settings.statsOrder = order;
    saveSettings();
    emit statsLayoutChanged();
}

void MobileApp::showAllStatsCards(bool shown)
{
    m_settings.statsHidden.clear();
    if (!shown) m_settings.statsHidden = core::stats::cardIds(true);
    saveSettings();
    emit statsLayoutChanged();
}

void MobileApp::resetStatsLayout()
{
    const Settings defaults;
    m_settings.statsOrder.clear();
    m_settings.statsHidden = defaults.statsHidden;
    m_settings.statsStyles.clear();
    m_settings.statsWide.clear();
    m_settings.statsCharts.clear();
    saveSettings();
    emit statsLayoutChanged();
}

QVariantList MobileApp::statsBooks() const
{
    QVariantList out;
    if (!m_library) return out;
    QList<core::LibraryBook> books = m_library->books();
    std::sort(books.begin(), books.end(), [](const core::LibraryBook& a, const core::LibraryBook& b) { return a.title.localeAwareCompare(b.title) < 0; });
    for (const core::LibraryBook& b : books) out << QVariantMap{{QStringLiteral("id"), b.id}, {QStringLiteral("title"), b.title}};
    return out;
}

QVariantMap MobileApp::statsOpened(const QString& id, bool narrow) const
{
    const auto it = m_statsCards.constFind(id);
    if (it == m_statsCards.cend()) return {};
    const QList<core::stats::OpenChart> charts = core::stats::chartsOf(*it, !narrow);
    const QString chosen = core::stats::chosenChart(*it, charts, m_settings.statsCharts, core::stats::chosenStyle(*it, m_settings.statsStyles));
    QVariantList buttons, facts;
    QVariantMap card;
    for (const core::stats::OpenChart& c : charts) {
        buttons << QVariantMap{{QStringLiteral("key"), c.key}, {QStringLiteral("name"), c.name}, {QStringLiteral("icon"), core::stats::iconData(c.icon)}};
        if (c.key == chosen) card = core::stats::toVariant(c.card);
    }
    for (const core::stats::Card& f : core::stats::factsOf(*it, narrow)) facts << core::stats::toVariant(f);
    return {{QStringLiteral("charts"), buttons}, {QStringLiteral("chosen"), chosen}, {QStringLiteral("card"), card}, {QStringLiteral("facts"), facts}};
}

void MobileApp::setStatsChart(const QString& id, const QString& key)
{
    core::stats::setPair(m_settings.statsCharts, id, key);
    saveSettings();
}

// ---------------------------------------------------------------- Import Highlights and Notebook export

void MobileApp::readHighlights(const QUrl& url)
{
    if (!m_bookId || !url.isValid()) return;
    QFile f(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (!f.open(QIODevice::ReadOnly)) {
        setMessage(tr("The file can't be read: %1").arg(f.errorString()));
        return;
    }
    readHighlightsData(f.readAll());
}

void MobileApp::readHighlightsData(const QByteArray& data)
{
    const core::Book* book = m_engine->book();
    if (!m_bookId || !book) return;
    const core::KindleExport ex = core::parseKindleExport(data, book->metadata.title);
    if (!ex.error.isEmpty()) {
        setMessage(ex.error);
        return;
    }
    // Equivalents for the highlights this edition words differently, as on the desktop.
    m_kindlePlan = std::make_shared<core::KindlePlan>(core::planKindleImport(*book, ex, nullptr, true));
    const core::KindlePlan& plan = *m_kindlePlan;
    const bool nb = plan.notebook;
    const QLocale loc;
    int words = 0, missingWords = 0, missingPassages = 0, notesAffected = 0;
    QStringList mismatches;
    for (const core::KindlePlaced& p : plan.items) {
        if (p.item.bookmark) continue;
        const int n = int(p.item.text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts).size());
        if (!p.placed() && (n > 4 || !p.item.note.isEmpty())) ++missingPassages;
        if (!p.found && !p.item.note.isEmpty()) ++notesAffected;
        if (!p.found) {
            const QString how = p.match == core::KindlePlaced::ByForm ? tr("another form") : p.match == core::KindlePlaced::ByPosition ? tr("matching spot") : QString();
            mismatches << (how.isEmpty() ? tr("%1 (no equivalent)").arg(p.item.text.simplified()) : tr("%1 → %2 (%3)").arg(p.item.text.simplified(), p.equivalent, how));
        }
        if (n > 4) continue;
        (p.found ? words : missingWords) += 1;
    }
    QStringList summary{tr("%1 highlights found in this book").arg(loc.toString(plan.found)) +
                        (plan.notes ? tr(" (%1 with notes)").arg(loc.toString(plan.notes)) : QString())};
    if (plan.notFound)
        summary << (nb ? tr("%1 not in this book's text: the file's edition words them differently")
                       : tr("%1 not in this book's text: your Kindle edition words them differently")).arg(loc.toString(plan.notFound));
    if (plan.bookmarks) summary << tr("%1 bookmarks").arg(loc.toString(plan.bookmarks));
    if (plan.lastLocation)
        summary << tr("Your Kindle place: location %1, about %2 % through the book").arg(loc.toString(plan.lastLocation), loc.toString(qRound(plan.lastFraction * 100)));
    const int equivalents = plan.byForm + plan.byPosition;
    QString warning;
    if (plan.notFound) {
        warning = plan.notFound == 1 ? tr("⚠ 1 highlight didn't match this book's text exactly")
                                     : tr("⚠ %1 highlights didn't match this book's text exactly").arg(loc.toString(plan.notFound));
        // The phone's fonts lack ⚠ (a box, 2026-11-29): the same words without it (the desktop keeps it).
        warning.remove(QChar(0x26A0));
        warning = warning.trimmed();
        if (notesAffected) warning += notesAffected == 1 ? tr(" (1 with a note)") : tr(" (%1 with notes)").arg(loc.toString(notesAffected));
        warning += QStringLiteral(". ");
        warning += equivalents ? (nb ? tr("They'll go on the closest equivalent in orange, with the file's words as a note: %1 the same word in another form, %2 at the matching spot. Check the list below before importing.")
                                     : tr("They'll go on the closest equivalent in orange, with the Kindle words as a note: %1 the same word in another form, %2 at the matching spot. Check the list below before importing."))
                                     .arg(loc.toString(plan.byForm), loc.toString(plan.byPosition))
                               : tr("Check the list below before importing.");
    }
    auto option = [](const QString& key, const QString& label, bool enabled, bool visible = true) {
        return QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("label"), label}, {QStringLiteral("on"), enabled},
                           {QStringLiteral("enabled"), enabled}, {QStringLiteral("visible"), visible}};
    };
    const QVariantList options{
        option(QStringLiteral("highlights"), tr("Highlight Them in the Book (With Their Notes)"), plan.found > 0),
        option(QStringLiteral("equivalents"),
               (nb ? tr("Highlight the Equivalent Words for the Others, in Orange, With the File's Words as a Note (%1)")
                   : tr("Highlight the Equivalent Words for the Others, in Orange, With the Kindle Words as a Note (%1)")).arg(loc.toString(equivalents)),
               equivalents > 0),
        option(QStringLiteral("words"), tr("Add the Words and Short Phrases to the Word List (%1)").arg(loc.toString(words)), words > 0),
        option(QStringLiteral("missingWords"),
               (nb ? tr("Also Add the Words This Edition Says Differently (%1)")
                   : tr("Also Add the Kindle Words This Edition Says Differently (%1), Marked as From Kindle")).arg(loc.toString(missingWords)),
               missingWords > 0),
        option(QStringLiteral("missingPassages"),
               tr("Keep the Passages and Notes This Edition Doesn't Have (%1) as Bookmarks at About Their Place").arg(loc.toString(missingPassages)),
               missingPassages > 0, missingPassages > 0),
        option(QStringLiteral("bookmarks"), tr("Add the Bookmarks (%1)").arg(loc.toString(plan.bookmarks)), plan.bookmarks > 0),
        option(QStringLiteral("moveToLastRead"), tr("Continue Reading From My Kindle Place (About %1 %)").arg(loc.toString(qRound(plan.lastFraction * 100))),
               plan.lastLocation > 0, !nb)};
    m_highlightImport = {{QStringLiteral("title"), nb ? tr("Import Highlights") : tr("Import Kindle Highlights")},
                         {QStringLiteral("from"), tr("From “%1” into “%2”:").arg(ex.title, m_title)},
                         {QStringLiteral("summary"), summary},
                         {QStringLiteral("warning"), warning},
                         {QStringLiteral("options"), options},
                         {QStringLiteral("mismatches"), mismatches},
                         {QStringLiteral("result"), QString()}};
    emit highlightImportChanged();
}

void MobileApp::importHighlights(const QVariantMap& choices)
{
    const core::Book* book = m_engine->book();
    if (!m_kindlePlan || !book || !m_bookId || !m_notes) return;
    auto on = [&](const char* key) { return choices.value(QLatin1String(key), false).toBool(); };
    core::KindleOptions o;
    o.highlights = on("highlights");
    o.equivalents = on("equivalents");
    o.words = on("words");
    o.missingWords = on("missingWords");
    o.missingPassages = on("missingPassages");
    o.bookmarks = on("bookmarks");
    o.moveToLastRead = on("moveToLastRead") && !m_kindlePlan->notebook;
    core::KindleTarget t;
    t.book = book;
    t.bookId = m_bookId;
    t.bookTitle = m_title;
    t.language = languageCode();
    t.index = m_engine->index();
    t.notes = m_notes.get();
    t.words = m_words.get();
    t.library = m_library.get();
    t.offlineMeaning = [this, lang = t.language](const QString& w) { return m_translator->offlineMeaning(w, lang); };
    t.chapterTitle = [this](const core::Position& p) { return chapterTitleAt(p); };
    core::KindleResult r = core::applyKindlePlan(*m_kindlePlan, o, t);
    if (o.moveToLastRead && m_kindlePlan->lastRead.spine >= 0) {
        jumpTo(m_kindlePlan->lastRead);
        m_turnsHere = kTurnsToRead;   // where the Kindle was read: a place read
        r.moved = true;
    }
    const QLocale loc;
    QStringList lines{tr("Imported: %1 highlights, %2 equivalent highlights (orange), %3 words to the Word List, %4 words this edition says differently, %5 bookmarks.")
                          .arg(loc.toString(r.highlights), loc.toString(r.equivalents), loc.toString(r.words), loc.toString(r.missingWords),
                               loc.toString(r.bookmarks))};
    if (r.passages) lines << tr("%1 passages and notes this edition doesn't have are bookmarks at about their place.").arg(loc.toString(r.passages));
    if (r.skipped) lines << tr("%1 were already there and were left as they are.").arg(loc.toString(r.skipped));
    if (r.moved) lines << tr("The book is open at your Kindle place.");
    m_highlightImport.insert(QStringLiteral("result"), lines.join(QLatin1Char('\n')));
    m_kindlePlan.reset();
    emit highlightImportChanged();
    emit annotationsChanged();
    if (r.words || r.missingWords) {
        announce(&MobileApp::wordsChanged);
        refreshPractice();
    }
}

void MobileApp::closeHighlightImport()
{
    m_kindlePlan.reset();
    if (m_highlightImport.isEmpty()) return;
    m_highlightImport.clear();
    emit highlightImportChanged();
}

QString MobileApp::notebookExport(const QString& format) const
{
    if (!m_notes || !m_bookId) return {};
    const core::Book* book = m_engine->book();
    const QString author = book ? book->metadata.authors.join(QStringLiteral(", ")) : QString();
    const QString path = m_library ? m_library->book(m_bookId).path : QString();
    if (format == QLatin1String("json")) return QString::fromUtf8(m_notes->json(m_bookId, m_title, author, path));
    if (format == QLatin1String("text")) return m_notes->plainText(m_bookId, m_title, author);
    if (format == QLatin1String("csv")) return m_notes->csv(m_bookId, m_title);
    if (format == QLatin1String("tsv")) return m_notes->tsv(m_bookId, m_title);
    return m_notes->markdown(m_bookId, m_title, author);
}

QString MobileApp::notebookFileName(const QString& format) const
{
    static const QHash<QString, QString> endings{{QStringLiteral("json"), QStringLiteral("json")}, {QStringLiteral("text"), QStringLiteral("txt")},
                                                 {QStringLiteral("csv"), QStringLiteral("csv")},   {QStringLiteral("tsv"), QStringLiteral("tsv")}};
    return safeFileName(tr("%1 - Notebook").arg(m_title.isEmpty() ? QStringLiteral("Biblioglot") : m_title)) + QLatin1Char('.') +
           endings.value(format, QStringLiteral("md"));
}

void MobileApp::shareNotebook(const QString& format)
{
    const QString text = notebookExport(format);
    if (text.isEmpty()) return;
    m_lastShared = text;
    static const QHash<QString, QString> types{{QStringLiteral("json"), QStringLiteral("application/json")}, {QStringLiteral("csv"), QStringLiteral("text/csv")},
                                               {QStringLiteral("tsv"), QStringLiteral("text/tab-separated-values")}, {QStringLiteral("text"), QStringLiteral("text/plain")}};
    if (!m_quiet && android_system::shareText(tr("Share the Notebook"), notebookFileName(format), text, types.value(format, QStringLiteral("text/markdown"))))
        return;
    // No share sheet here (not a phone): on the clipboard instead.
    copyText(text);
    setMessage(tr("The Notebook is on the clipboard."));
}

void MobileApp::saveNotebook(const QString& format, const QUrl& url)
{
    const QString text = notebookExport(format);
    if (text.isEmpty() || !url.isValid()) return;
    QFile f(url.isLocalFile() ? url.toLocalFile() : url.toString());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(text.toUtf8()) < 0) {
        setMessage(tr("The Notebook couldn't be saved: %1").arg(f.errorString()));
        return;
    }
    f.close();
    setMessage(tr("The Notebook is saved."));
}

bool MobileApp::isMissing(int bookId) const
{
    if (!m_library) return false;
    const core::LibraryBook b = m_library->book(bookId);
    return b.id != 0 && !QFileInfo::exists(b.path);
}

QStringList MobileApp::bookFilters() const
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // Android's picker (and an iPad's) turns name filters into file types and greys out the ones it doesn't know (.cbz, .cbr,
    // .azw3…): every file can be picked, and the format is read from its bytes.
    return {tr("All Files (*)")};
#endif
    QStringList patterns;
    for (const QString& s : core::FormatRegistry::instance().fileSuffixes()) patterns << QStringLiteral("*.") + s;
    return {tr("Books (%1)").arg(patterns.join(QLatin1Char(' '))), tr("All Files (*)")};
}

bool MobileApp::rightToLeft() const
{
    const QString key = QString::number(m_bookId) + QLatin1Char('=');
    for (const QString& d : m_settings.pageDirections)
        if (d.startsWith(key)) return d.mid(key.size()) == QLatin1String("rtl");
    const core::Book* book = m_engine ? m_engine->book() : nullptr;
    return book && book->metadata.rightToLeft;
}

void MobileApp::setRightToLeft(bool on)
{
    if (!m_bookId || on == rightToLeft()) return;
    const QString key = QString::number(m_bookId) + QLatin1Char('=');
    for (int i = int(m_settings.pageDirections.size()) - 1; i >= 0; --i)
        if (m_settings.pageDirections[i].startsWith(key)) m_settings.pageDirections.removeAt(i);
    const core::Book* book = m_engine->book();
    if (!book || book->metadata.rightToLeft != on) m_settings.pageDirections << key + (on ? QStringLiteral("rtl") : QStringLiteral("ltr"));
    saveSettings();
    emit directionChanged();
}

void MobileApp::openBook(int id)
{
    if (!m_library) return;
    const core::LibraryBook b = m_library->book(id);
    if (b.id == 0) return;
    if (b.path.startsWith(QLatin1String("sync:"))) {
        // From another device: downloaded first (even on mobile data: it was asked for), then opened.
        if (m_bookFiles && m_bookFiles->download(id)) {
            m_openAfterDownload = id;
            m_model->setDriveLabel(id, tr("Downloading…"));
            setMessage(tr("Downloading \"%1\" from Google Drive…").arg(b.title));
        } else {
            setMessage(tr("\"%1\" isn't on Google Drive yet. The device that has it uploads it at its next sync.").arg(b.title));
        }
        return;
    }
    if (!QFileInfo::exists(b.path)) {
        setMessage(tr("The book's file is missing."));
        return;
    }
    if (m_bookId) closeBook();
    m_openingPath = b.path;
    m_openingId = id;
    setMessage(QString());
    m_engine->open(b.path);
}

void MobileApp::onOpened()
{
    const core::Book* book = m_engine->book();
    if (!book) return;
    m_bookId = m_library ? m_library->touchBook(m_openingPath, book->metadata) : 0;
    if (!m_bookId) m_bookId = m_openingId;
    m_openingPath.clear();
    // While a book is open, books and covers don't move: the connection is the reading's and the translations' (as on
    // the desktop; the owner's request, 2026-12-07). They move again in the library.
    if (m_bookFiles) m_bookFiles->setPaused(true);
    m_title = book->metadata.title;
    // The library's title (Edit Details… may have changed it), else the file's own.
    if (m_library && m_bookId)
        if (const QString edited = m_library->book(m_bookId).title; !edited.isEmpty()) m_title = edited;
    emit directionChanged();
    m_start = {};
    // Where this phone was last, or a place read further on another device since (Sync.h); the other one as Back to
    // Page …
    const core::sync::PlaceChoice place = core::sync::placeToOpen(m_library.get(), m_bookId);
    if (place.found) {
        if (place.open.cfi.isEmpty() || !m_engine->positionForCfi(place.open.cfi, &m_start)) m_start = place.open.position;
    }
    if (m_start.spine < 0 || m_start.spine >= int(book->spine.size())) m_start = {};
    m_turnsHere = place.found && !place.open.read ? 0 : kTurnsToRead;   // at a page jumped to: not read there yet
    core::Position back{-1, 0};
    if (place.hasBack) {
        back = place.back.position;
        if (!place.back.cfi.isEmpty()) m_engine->positionForCfi(place.back.cfi, &back);
        if (back.spine >= int(book->spine.size()) || back == m_start) back = {-1, 0};
    }
    // Opened for Show in Book (the Word List): at the word, then the word selected once the page is there.
    m_movedSinceOpen = false;
    if (m_pendingWord.bookId == m_bookId && m_pendingWord.spine >= 0 && m_pendingWord.spine < int(book->spine.size())) {
        m_movedSinceOpen = true;   // opened at the word on purpose: a place arriving from another device is offered
        m_turnsHere = 0;
        back = {-1, 0};
        core::Position p{m_pendingWord.spine, m_pendingWord.start};
        if (!m_pendingWord.cfi.isEmpty()) m_engine->positionForCfi(m_pendingWord.cfi, &p);
        m_start = p;
        const int length = m_pendingWord.end - m_pendingWord.start;
        QTimer::singleShot(600, this, [this, p, length] { emit selectRequested(p.spine, p.offset, p.offset + length); });
    }
    m_pendingWord = {};
    m_position = m_start;
    m_savedAt = m_start;   // the place it opened at: not saved again until the reader moves (Sync)
    m_readTo = {-1, 0};
    m_didSomethingHere = false;
    m_screenStart = m_screenEnd = {-1, 0};
    m_readingMark = readingNow();
    m_pendingReadMs = 0;
    m_pendingPages = 0;
    m_pendingChars = 0;
    forgetHistory();
    if (back.spine >= 0) {
        m_history.push_back(back);
        emit historyChanged();
    }
    m_footnoteTarget = {-1, 0};
    refreshLibrary();
    emit readingChanged();
    emit locationChanged();
    emit annotationsChanged();
    emit contentsChanged();
    announce(&MobileApp::optionsChanged);   // Keep This Book Offline is the open book's
    emit lookChanged();      // the book's and its language's own text settings
    emit bookOpened();
    m_syncedOffered.clear();   // a newly opened book: its places may be offered again
    startSpeechEngine();     // ready by the time Listen or Hear Pronunciation is tapped
    dismissSyncedPlace();
    syncIfAutomatic();       // a later place read on another device is offered once it arrives
}

void MobileApp::closeBook()
{
    if (!m_bookId) return;
    creditReading(false, 0);
    savePosition();
    dismissSyncedPlace();
    QTimer::singleShot(0, this, &MobileApp::syncIfAutomatic);   // the book's last place, to the other devices
    m_readingMark = 0;
    m_engine->close();
    m_bookId = 0;
    if (m_bookFiles) m_bookFiles->setPaused(false);   // books move again
    m_title.clear();
    m_chapter.clear();
    m_pageText.clear();
    forgetHistory();
    closeImage();
    closeHighlightImport();
    closeLookup();
    closeCard();
    m_engine->cancelSearch();
    m_searchId = 0;
    m_hits.clear();
    m_searchSummary.clear();
    emit searchChanged();
    emit annotationsChanged();
    emit contentsChanged();
    announce(&MobileApp::optionsChanged);
    emit lookChanged();
    refreshLibrary();
    emit readingChanged();
    emit locationChanged();
}

void MobileApp::removeBook(int id)
{
    if (!m_library) return;
    const core::LibraryBook b = m_library->book(id);
    if (b.id == 0) return;
    if (id == m_bookId) closeBook();
    m_library->removeBook(id);
    // Only the app's own copy (in its books folder) is deleted.
    const QString own = QDir(QDir(m_folder).filePath(QStringLiteral("books"))).canonicalPath();
    const QString file = QFileInfo(b.path).canonicalFilePath();
    if (!own.isEmpty() && file.startsWith(own + QLatin1Char('/'))) QFile::remove(file);
    refreshLibrary();
    emit booksChanged();
}

QString MobileApp::languageCode() const
{
    const core::Book* book = m_engine->book();
    if (!book || book->metadata.language.isEmpty()) return {};
    return book->metadata.language.section(QLatin1Char('-'), 0, 0).section(QLatin1Char('_'), 0, 0).toLower();
}

QString MobileApp::chapterTitleAt(const core::Position& p) const
{
    const auto ix = m_engine->index();
    const core::Book* book = m_engine->book();
    if (!ix || !book) return {};
    const int e = ix->tocEntryAt(p);
    return e >= 0 ? book->toc[size_t(e)].title : QString();
}

void MobileApp::pageMoved(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_bookId) return;
    // Learn the reading speed from forward page turns at a plausible pace (as the desktop does).
    const core::Position before = m_position;
    if (const auto ix = m_engine->index(); ix && before < page->position() && m_sinceTurn.isValid()) {
        const qint64 chars = ix->global(page->position()) - ix->global(before);
        const double seconds = m_sinceTurn.elapsed() / 1000.0;
        if (chars > 200 && chars < 6000 && seconds > 3 && seconds < 600) {
            const double cpm = chars / (seconds / 60.0);
            m_settings.readingSpeed = qBound(200, int(0.85 * m_settings.readingSpeed + 0.15 * cpm), 6000);
        }
    }
    m_sinceTurn.restart();
    // Reading statistics (as the desktop): the time on the screen just left, and a page read on a forward turn.
    creditReading(page->lastMoveWasTurn() && before < page->position(),
                  m_screenEnd.spine == m_screenStart.spine ? qMax(0, m_screenEnd.offset - m_screenStart.offset) : 0);
    if (page->lastMoveWasTurn() && before < page->position()) ++m_turnsHere;   // reading here
    if (page->lastMoveWasTurn() && before != page->position()) m_movedSinceOpen = true;
    if (before != page->position()) {
        m_readTo = {-1, 0};   // how far the reading got was the last screen's
        m_didSomethingHere = false;
    }
    m_position = page->position();
    m_screenStart = page->screenStart();
    m_screenEnd = page->screenEnd();
    if (m_settings.showBilingual) m_alongsideTimer.start();
    updateLocation();
    m_saveTimer.start();
    emit bookmarkChanged();
}

void MobileApp::updateLocation()
{
    if (!m_bookId) return;
    m_chapter = chapterTitleAt(m_position);
    if (const auto ix = m_engine->index()) {
        m_progress = ix->fraction(m_position);
        m_pageText = tr("Page %1 of %2").arg(ix->pageLabel(m_position), ix->lastPageLabel());
        m_chapterLeft = core::chapterLeftText(*ix, m_position, m_settings.readingSpeed, m_settings.footerPagesLeft);
    }
    emit locationChanged();
}

void MobileApp::toggleChapterLeft()
{
    m_settings.footerPagesLeft = !m_settings.footerPagesLeft;
    saveSettings();
    updateLocation();
}

qint64 MobileApp::readingNow() const { return m_readingClock ? m_readingClock() : QDateTime::currentMSecsSinceEpoch(); }

void MobileApp::creditReading(bool forwardTurn, int chars)
{
    if (!m_bookId) return;
    const qint64 now = readingNow();
    // The time since the last turn while the app was in front; a long pause (the reader away) counts 5 minutes.
    if (m_readingMark > 0 && now > m_readingMark) m_pendingReadMs += qMin<qint64>(now - m_readingMark, 5 * 60 * 1000);
    m_readingMark = now;
    if (forwardTurn) {
        ++m_pendingPages;
        m_pendingChars += qMax(0, chars);
    }
}

void MobileApp::flushReading()
{
    if (!m_bookId || !m_library || (m_pendingReadMs < 1000 && m_pendingPages == 0)) return;
    if (!m_readingLog) m_readingLog = std::make_unique<core::ReadingLog>(m_library.get());
    const int seconds = int(m_pendingReadMs / 1000);
    m_readingLog->add(m_bookId, QDate::currentDate(), seconds, m_pendingPages, m_pendingChars);
    m_pendingReadMs -= qint64(seconds) * 1000;
    m_pendingPages = 0;
    m_pendingChars = 0;
}

void MobileApp::setAppActive(bool active)
{
    if (active) setFontScale(android_system::fontScale());   // changed in Android's settings meanwhile
    const qint64 awayFor = active && m_awaySince ? QDateTime::currentMSecsSinceEpoch() - m_awaySince : 0;
    m_speak->setAway(!active);   // the microphone doesn't go on listening behind another app
    // The phone shows another app, or its screen goes off: the time so far counts, then nothing until it is back.
    if (!active) {
        if (m_settingsTimer.isActive()) saveSettingsNow();
        creditReading(false, 0);
        flushReading();
        m_readingMark = 0;
        savePosition();
        // Since it first left: Android reports leaving in steps (inactive, then suspended), each of which comes here.
        if (!m_awaySince) m_awaySince = QDateTime::currentMSecsSinceEpoch();
    } else if (m_bookId) {
        m_readingMark = readingNow();
        // Back after a while (the book left open): as if opened again, a later place read elsewhere meanwhile moves the
        // book there when the sync brings it (the owner's report, 2026-12-04).
        if (m_awaySince && QDateTime::currentMSecsSinceEpoch() - m_awaySince >= m_awayMs) {
            m_movedSinceOpen = false;
            m_syncedOffered.clear();
        }
    }
    if (active) m_awaySince = 0;
    // Away, the app keeps running a little (the manifest's background_running, so the sync below can finish): no syncs
    // every 5 minutes then, only the one as it leaves.
    if (m_syncTimer) {
        if (active && !m_syncTimer->isActive()) m_syncTimer->start();
        else if (!active) m_syncTimer->stop();
    }
#ifdef Q_OS_IOS
    apple_system::finishAfterLeaving(!active);
#endif
    // Sync: what was read elsewhere arrives when the app comes back; what was read here leaves when it goes. A sync
    // hanging on a dead line doesn't hold that one back: given up now, it runs again on new connections.
    if (m_sync && m_settings.syncAuto) {
        if (awayFor >= 20000) m_sync->cameBack();
        else m_sync->hurry(20000);
    }
    syncIfAutomatic();
}

bool MobileApp::readFurther(const core::Position& at)
{
    // On the screen shown, and further down it than the reading got so far.
    const core::Position a = m_screenStart, e = m_screenEnd;
    if (at.spine < 0 || a.spine < 0 || at.spine != a.spine || !(a < at) || (e.spine == a.spine && at.offset >= e.offset)) return false;
    if (m_readTo.spine == at.spine && !(m_readTo < at)) return false;
    m_readTo = at;
    return true;
}

void MobileApp::readHere(const core::Position& at)
{
    // A highlight, note or bookmark made on the page shown: it is being read, also before a page is turned (as on the
    // desktop; the owner's report, 2026-12-05). Saved again now as the place read, though still on the screen.
    // Anything done with the page's words counts (the owner's rule, 2026-12-13: a word selected is "an indication
    // that I'm actually reading that page"): selected, looked up, highlighted, a note or a bookmark.
    if (!m_bookId) return;
    m_didSomethingHere = true;
    const bool further = readFurther(at);
    if (m_turnsHere >= kTurnsToRead && !further) return;
    m_turnsHere = kTurnsToRead;
    m_savedAt = {-1, 0};
    m_saveTimer.start();
}

QVariantMap MobileApp::placeQuestion()
{
    QVariantMap out{{QStringLiteral("back"), false}};
    if (!m_bookId || !m_library || !m_engine->isOpen()) return out;
    const core::Position a = m_screenStart.spine >= 0 ? m_screenStart : m_position;
    const core::Position e = m_screenStart.spine >= 0 ? m_screenEnd : m_position;
    const auto ix = m_engine->index();
    const QString to = ix ? ix->pageLabel(a) : QString();
    // The place now (what is saved, with the screen showing saved first).
    savePosition();
    const core::sync::PlaceChoice now = core::sync::placeToOpen(m_library.get(), m_bookId);
    core::SavedPosition read = now.open;
    bool hasRead = now.found && now.open.read;
    if (now.found && !now.open.read && now.hasBack) {   // a page jumped to opens: the place read is its Back to Page …
        read = now.back;
        hasRead = true;
    }
    if (!hasRead) return out;
    core::Position at = read.position;
    if (!read.cfi.isEmpty()) m_engine->positionForCfi(read.cfi, &at);
    const bool onScreen = at.spine == a.spine && at.offset >= a.offset && (e.spine != a.spine || at.offset < e.offset || e == a);
    if (onScreen || !(a < at)) return out;
    const QString from = ix ? ix->pageLabel(at) : read.pageLabel;
    out[QStringLiteral("back")] = true;
    out[QStringLiteral("from")] = from;
    out[QStringLiteral("to")] = to;
    out[QStringLiteral("text")] = from.isEmpty() || to.isEmpty()
                                      ? tr("The place in this book is further on now. It moves back to this page, on your other devices too.")
                                      : tr("The place in this book is page %1 now. It moves back to page %2, on your other devices too.").arg(from, to);
    return out;
}

bool MobileApp::setPlaceHere()
{
    if (!m_bookId || !m_library || !m_engine->isOpen()) return false;
    const core::Position a = m_screenStart.spine >= 0 ? m_screenStart : m_position;
    core::SavedPosition s;
    s.position = a;
    s.cfi = m_engine->cfiFor(s.position);
    const auto ix = m_engine->index();
    if (ix) {
        s.progress = ix->fraction(s.position);
        s.pageLabel = ix->pageLabel(s.position);
        s.pageCount = ix->lastPageLabel();
    }
    if (!m_library->setPlaceHere(m_bookId, s)) return false;
    // Reading goes on from here: the next pages turned count as read, and this place isn't saved again as news.
    m_savedAt = s.position;
    m_readTo = {-1, 0};
    m_turnsHere = kTurnsToRead;
    m_didSomethingHere = true;
    m_syncedOffered.clear();
    dismissSyncedPlace();
    if (!m_history.empty()) {   // Back to Page … led to the place before: this is the place now
        m_history.clear();
        emit historyChanged();
    }
    setMessage(s.pageLabel.isEmpty() ? tr("Place set here.") : tr("Place set: page %1.").arg(s.pageLabel));
    refreshLibrary();
    QTimer::singleShot(0, this, &MobileApp::syncIfAutomatic);   // to the other devices
    return true;
}

bool MobileApp::wouldAskToLeaveBookmark() const
{
    // Leaving the book on a page nothing was done on and that has no bookmark (the owner's request, 2026-12-13; as on
    // the desktop, ReaderView::wouldAskToLeaveBookmark). Not on the page the book opened at.
    if (!m_settings.askBookmarkOnClose || !m_notes || !m_bookId || !m_engine->isOpen() || m_didSomethingHere) return false;
    const core::Position a = m_screenStart.spine >= 0 ? m_screenStart : m_position;
    const int last = m_screenEnd.spine == a.spine && m_screenEnd.offset > a.offset ? m_screenEnd.offset - 1 : a.offset;
    if (m_start.spine == a.spine && m_start.offset >= a.offset && m_start.offset <= last) return false;
    for (const core::Annotation& n : m_notes->inChapter(m_bookId, a.spine))
        if (n.kind == core::Annotation::Bookmark && n.start >= a.offset && n.start <= last) return false;
    return true;
}

QString MobileApp::leaveBookmarkText() const
{
    const auto ix = m_engine->index();
    const QString page = ix && m_bookId ? ix->pageLabel(m_position) : QString();
    return page.isEmpty() ? tr("Leave a bookmark on this page?") : tr("Leave a bookmark on this page (page %1)?").arg(page);
}

void MobileApp::leaveBookmark()
{
    if (wouldAskToLeaveBookmark()) toggleBookmark();   // the page's own (and the place read: readHere)
}

void MobileApp::savePosition()
{
    flushReading();
    if (!m_bookId || !m_library || !m_engine->isOpen()) return;
    // Only a place moved to is saved (as on the desktop): the place the book opened at, or saved last, still on the
    // screen isn't news that would beat a later place read on another device.
    const bool stillShowing = m_savedAt.spine >= 0 && m_savedAt.spine == m_screenStart.spine && m_savedAt.offset >= m_screenStart.offset &&
                              (m_screenEnd.spine != m_screenStart.spine || m_savedAt.offset < m_screenEnd.offset);
    if (stillShowing) return;
    // The page not drawn yet (the book just opened, a sync starting at once) and nothing moved: the place it opened
    // at isn't saved again. Saved, it counted as read now, without its page number (found in the owner's library,
    // 2026-12-13: the phone's place of the day before, stamped again when the book was opened).
    if (m_screenStart.spine < 0 && m_savedAt.spine >= 0 && m_savedAt == m_position) return;
    core::SavedPosition s;
    s.position = m_position;
    // Read further down this screen (a highlight, look-up or bookmark made there): that point is the place.
    if (m_readTo.spine >= 0 && m_readTo.spine == m_screenStart.spine && m_screenStart < m_readTo &&
        (m_screenEnd.spine != m_screenStart.spine || m_readTo.offset < m_screenEnd.offset))
        s.position = m_readTo;
    m_savedAt = s.position;
    s.read = m_turnsHere >= kTurnsToRead;   // a place only jumped to stays on this phone
    s.cfi = m_engine->cfiFor(s.position);
    // The screen it is on: this phone opens its own place there again (SavedPosition::screen).
    if (m_screenStart.spine == s.position.spine && m_screenStart < s.position) {
        s.screen = m_screenStart;
        s.screenCfi = m_engine->cfiFor(m_screenStart);
    }
    if (const auto ix = m_engine->index()) {
        s.progress = ix->fraction(s.position);
        s.pageLabel = ix->pageLabel(s.position);
        s.pageCount = ix->lastPageLabel();
    }
    m_library->savePosition(m_bookId, s);
}

bool MobileApp::waitUntilOpen(int ms)
{
    QElapsedTimer t;
    t.start();
    while (!m_bookId && t.elapsed() < ms && (!m_openingPath.isEmpty())) {
        QEventLoop loop;
        QTimer::singleShot(20, &loop, &QEventLoop::quit);
        loop.exec();
    }
    return m_bookId > 0;
}

// ---------------------------------------------------------------- lookups

void MobileApp::lookUp(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !page->hasSelection()) return;
    const core::TranslationRequest r = requestFor(page);
    readHere({page->selectionSpine(), page->selectionStart()});   // read up to this word
    readWordAloud(r.text);
    m_lookup = QVariantMap{{QStringLiteral("text"), r.text}, {QStringLiteral("loading"), true}, {QStringLiteral("isWord"), r.isWord()}};
    emit lookupChanged();
    m_translator->setOfflineOnly(bookOffline());   // Keep This Book Offline: Gemini isn't asked about it
    m_lookupId = m_translator->translate(r);
}

core::TranslationRequest MobileApp::requestFor(const BookPage* page)
{
    core::TranslationRequest r;
    r.text = page->selectedText().left(2000);
    r.sentence = page->selectionSentence();
    if (r.sentence.size() > 600 || r.sentence == r.text) r.sentence.clear();
    r.from = languageCode();
    m_asked = {page->selectionSpine(), page->selectionStart(), page->selectionEnd(), r.sentence.isEmpty() ? r.text : r.sentence};
    m_lastRequest = r;
    forgetAnswers();
    return r;
}

QString MobileApp::shortEngineLabel(const QString& name) const
{
    if (name == core::OfflineDictionary::providerName()) return tr("Dictionary");
    if (name == core::OfflineTranslator::tr("Offline translator")) return tr("Offline");
    return name;
}

QVariantList MobileApp::enginesToChoose(const QString& answeredBy) const
{
    if (!m_translator || m_lastRequest.text.isEmpty()) return {};
    m_translator->setOfflineOnly(bookOffline());
    QVariantList out;
    for (const QString& p : m_translator->enginesFor(m_lastRequest)) {
        const QString key = p == core::OfflineDictionary::providerName() ? QStringLiteral("dictionary")
                            : p == m_gemini->name()                      ? QStringLiteral("gemini")
                            : p == QLatin1String("LM Studio")            ? QStringLiteral("lmstudio")
                                                                         : QStringLiteral("offline");
        out << QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("provider"), p},
                           {QStringLiteral("label"), shortEngineLabel(p)}, {QStringLiteral("current"), p == answeredBy}};
    }
    return out;
}

void MobileApp::askEngine(const QString& provider)
{
    if (!m_translator || m_lastRequest.text.isEmpty()) return;
    if (m_answers.contains(provider)) {
        // Answered before: its answer from memory (not asked again).
        m_shownEngine = provider;
        m_lookup = m_answers.value(provider);
        emit lookupChanged();
        return;
    }
    m_askingEngine = provider;
    core::TranslationRequest r = m_lastRequest;
    r.onlyProvider = provider;
    m_lookup = QVariantMap{{QStringLiteral("text"), r.text}, {QStringLiteral("loading"), true}, {QStringLiteral("isWord"), r.isWord()},
                           {QStringLiteral("asking"), shortEngineLabel(provider)}, {QStringLiteral("gemini"), provider == m_gemini->name()}};
    emit lookupChanged();
    m_translator->setOfflineOnly(bookOffline());
    m_lookupId = m_translator->translate(r);
}

void MobileApp::stopLookup()
{
    // Stop while asking (as on the desktop; the owner's request, 2026-12-16): the question ends; after Translate With
    // the answer before shows again, saying so; else the sheet closes.
    if (!m_translator || m_lookupId <= 0) return;
    m_translator->stop(m_lookupId);
    m_lookupId = -1;
    if (!m_askingEngine.isEmpty() && m_answers.contains(m_shownEngine)) {
        backToFirstAnswer(tr("%1 was stopped. The earlier answer:").arg(shortEngineLabel(m_askingEngine)));
        return;
    }
    m_askingEngine.clear();
    m_lookup.clear();
    emit lookupChanged();
}

void MobileApp::setLookupDeadlineForTests(int ms)
{
    if (m_translator) m_translator->setDeadlineForTests(ms);
}

void MobileApp::cancelLookup()
{
    // The sheet closed while asking: the question stops instead of going on unseen.
    if (m_translator && m_lookupId > 0 && m_lookup.value(QStringLiteral("loading")).toBool()) {
        m_translator->stop(m_lookupId);
        m_lookupId = -1;
        m_askingEngine.clear();
    }
}

void MobileApp::retryLookup()
{
    if (m_translator && m_failedLookupId > 0) m_translator->stop(m_failedLookupId);
    m_failedLookupId = 0;
    if (!m_translator || m_lastRequest.text.isEmpty()) return;
    if (!m_retryEngine.isEmpty()) {
        askEngine(m_retryEngine);
        return;
    }
    m_lookup = QVariantMap{{QStringLiteral("text"), m_lastRequest.text}, {QStringLiteral("loading"), true},
                           {QStringLiteral("isWord"), m_lastRequest.isWord()}};
    emit lookupChanged();
    m_translator->setOfflineOnly(bookOffline());
    m_lookupId = m_translator->translate(m_lastRequest);
}

void MobileApp::backToFirstAnswer(const QString& notice)
{
    if (m_translator && m_failedLookupId > 0) m_translator->stop(m_failedLookupId);
    m_failedLookupId = 0;
    const QString asked = m_askingEngine.isEmpty() ? m_retryEngine : m_askingEngine;
    m_askingEngine.clear();
    m_lookup = m_answers.value(m_shownEngine);
    if (!m_lookup.isEmpty())
        m_lookup[QStringLiteral("notice")] = notice.isEmpty() ? tr("%1 didn't answer. The earlier answer:").arg(shortEngineLabel(asked)) : notice;
    emit lookupChanged();
}

void MobileApp::explain(QObject* object)
{
    // Explain This Sentence (as on the desktop): the selection's sentence translated, with notes on its grammar and
    // idioms; a selection longer than a sentence is explained as it is. Only an AI can answer it.
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !page->hasSelection()) return;
    QString text = page->selectionSentence().simplified();
    const QString selected = page->selectedText().simplified();
    if (selected.size() > text.size()) text = selected;
    if (text.isEmpty()) return;
    if (text.size() > 1500) text = text.left(1500);
    core::TranslationRequest r;
    r.kind = core::TranslationRequest::Kind::Explain;
    r.text = text;
    r.sentence = text;
    r.from = languageCode();
    m_asked = {page->selectionSpine(), page->selectionStart(), page->selectionEnd(), text};
    m_lookup = QVariantMap{{QStringLiteral("text"), text}, {QStringLiteral("loading"), true}, {QStringLiteral("isWord"), false},
                           {QStringLiteral("explain"), true}};
    emit lookupChanged();
    forgetAnswers();
    m_translator->setOfflineOnly(bookOffline());
    m_lookupId = m_translator->translate(r);
}

void MobileApp::closeLookup()
{
    m_lookupId = -1;
    m_lookup.clear();
    forgetAnswers();
    emit lookupChanged();
}

void MobileApp::forgetAnswers()
{
    m_answers.clear();
    m_shownEngine.clear();
    m_askingEngine.clear();
    m_loggedWord = 0;
}

QString MobileApp::engineLabel(const QString& name) const
{
    if (name == core::OfflineDictionary::providerName()) return tr("Offline Dictionary");
    if (name == core::OfflineTranslator::tr("Offline translator")) return tr("Offline Translator");
    return name;
}

QVariantList MobileApp::translateEngines() const
{
    // Automatic, then each engine set up now (the Word List is not one to choose), as on the desktop's Translate.
    QVariantList out{QVariantMap{{QStringLiteral("key"), QString()}, {QStringLiteral("name"), tr("Automatic")}}};
    if (!m_translator) return out;
    const QString wordList = core::SavedWords::tr("Your Word List");
    for (const QString& name : m_translator->engines())
        if (name != wordList) out << QVariantMap{{QStringLiteral("key"), name}, {QStringLiteral("name"), engineLabel(name)}};
    return out;
}

void MobileApp::translateText(const QString& text, const QString& from, const QString& to, bool askGemini)
{
    QString t = text.trimmed();
    if (t.isEmpty() || !m_translator) {
        m_translateId = -1;
        m_translation.clear();
        emit typedTranslationChanged();
        return;
    }
    if (t.size() > 4000) t = t.left(4000);
    core::TranslationRequest r;
    r.text = t;
    r.from = from;
    r.to = to;
    if (askGemini) r.onlyProvider = m_gemini->name();
    // The engine chosen for Translate (Automatic: the order of Settings), while it is set up.
    else if (!m_settings.practiceTranslateEngine.isEmpty() && m_translator->canAsk(m_settings.practiceTranslateEngine))
        r.onlyProvider = m_settings.practiceTranslateEngine;
    m_translation = QVariantMap{{QStringLiteral("text"), t}, {QStringLiteral("from"), from}, {QStringLiteral("to"), to},
                                {QStringLiteral("loading"), true}, {QStringLiteral("engine"), r.onlyProvider}};
    emit typedTranslationChanged();
    m_translator->setOfflineOnly(false);   // typed, not read in a book: no book's Keep This Book Offline
    m_translateId = m_translator->translate(r);
}

void MobileApp::addTranslationToWordList()
{
    if (!m_words || m_translated.isEmpty() || m_translation.value(QStringLiteral("added")).toBool()) return;
    core::WordPlace place;
    place.language = m_translation.value(QStringLiteral("from")).toString();
    place.sentence = m_translation.value(QStringLiteral("text")).toString();
    if (const int id = m_words->record(m_translated, place); id > 0) {
        haptic(QStringLiteral("confirm"));
        m_translation[QStringLiteral("added")] = true;
        emit typedTranslationChanged();
        announce(&MobileApp::wordsChanged);
        defineInContext(id);
    }
}

void MobileApp::hearIn(const QString& text, const QString& language) { speak(text, language); }

// ---------------------------------------------------------------- Speak

QVariantMap MobileApp::speakPractice() const
{
    const SpeakSession& s = *m_speak;
    const core::SpeakSentence& sentence = s.sentence();
    static const char* const states[] = {"ready", "recording", "asking", "connecting", "listening", "speaking"};
    QVariantList turns;
    for (const core::SpokenTurn& t : s.turns())
        turns << QVariantMap{{QStringLiteral("mine"), t.mine},
                             {QStringLiteral("text"), t.text},
                             {QStringLiteral("note"), t.mine ? SpeakSession::noteHtml(t.note) : QString()},
                             {QStringLiteral("translation"), t.translation},
                             {QStringLiteral("meaning"), t.meaning}};
    return {{QStringLiteral("mode"), s.mode() == SpeakSession::Repeat ? QStringLiteral("repeat") : QStringLiteral("talk")},
            {QStringLiteral("state"), QString::fromLatin1(states[s.state()])},
            {QStringLiteral("talking"), s.isTalking()},
            {QStringLiteral("button"), s.buttonText()},
            {QStringLiteral("problem"), s.problem()},
            {QStringLiteral("missing"), s.missing()},
            {QStringLiteral("word"), sentence.word},
            {QStringLiteral("own"), sentence.wordId == 0},
            {QStringLiteral("sentence"), s.sentenceHtml(pageColors().accent)},
            {QStringLiteral("translation"), sentence.translation},
            {QStringLiteral("checked"), s.check().has_value()},
            {QStringLiteral("title"), s.checkTitle()},
            {QStringLiteral("clear"), s.check() ? s.check()->clearWords() : 0},
            {QStringLiteral("notes"), s.checkNotes()},
            {QStringLiteral("tipsComing"), s.check() && s.check()->tipsComing},
            {QStringLiteral("canHearMe"), s.canHearMe()},
            {QStringLiteral("playing"), s.isPlaying()},
            {QStringLiteral("turns"), turns}};
}

double MobileApp::speakLevel() const { return m_speak->level(); }
void MobileApp::openSpeak()
{
    setMessage({});   // the screen shows what the voice says is wrong (no Spanish voice), not an older message
    m_audio->pause();   // the microphone would hear the audiobook
    m_speak->open();
}
void MobileApp::leaveSpeak() { m_speak->leave(); }
void MobileApp::setSpeakMode(const QString& mode) { m_speak->setMode(mode == QLatin1String("talk") ? SpeakSession::Conversation : SpeakSession::Repeat); }
void MobileApp::speakButton() { m_speak->toggle(); }
void MobileApp::nextSpeakSentence() { m_speak->nextSentence(); }
void MobileApp::hearSpeakSentence() { m_speak->hearSentence(); }
void MobileApp::hearMySpeaking() { m_speak->hearMe(); }
void MobileApp::hearSpeakTurn(int index) { m_speak->hearTurn(index); }
void MobileApp::toggleSpeakMeaning(int index) { m_speak->toggleMeaning(index); }
void MobileApp::startSpeakOver() { m_speak->startOver(); }

void MobileApp::hearWord(int id)
{
    // A word of the Word List or a flashcard, read aloud as it was read, in its own language (the owner's request,
    // 2026-12-15).
    if (!m_words) return;
    const core::WordEntry w = m_words->word(id);
    if (w.id) speak(w.text, w.language.isEmpty() ? QStringLiteral("es") : w.language);
}

void MobileApp::onTranslated(int id, const core::TranslationResult& r, const QString& why)
{
    if (m_alongsideAsked.contains(id)) {
        onAlongsideTranslated(id, r, why);
        return;
    }
    if (id == m_translateId && id >= 0) {
        // Words > Translate's answer.
        m_translateId = -1;
        m_translated = r;
        QVariantMap m = m_translation;
        m[QStringLiteral("loading")] = false;
        const bool geminiKept = m_settings.useGemini && m_settings.geminiExplainOnly && m_translator->canAsk(m_gemini->name());
        if (r.isEmpty()) {
            // "No translation." is the answer's own line: here only why (no second "No translation.").
            QStringList lines;
            if (!why.isEmpty()) lines << why;
            const QString engine = m.value(QStringLiteral("engine")).toString();
            if (!engine.isEmpty() && engine != m_gemini->name())
                lines << tr("Only %1 was asked: choose Automatic to ask the other engines too.").arg(engineLabel(engine));
            else if (engine.isEmpty() && m_settings.useGemini && m_settings.geminiExplainOnly)
                lines << tr("Gemini is used only for Explain This Sentence (Settings).");
            m[QStringLiteral("nothing")] = lines.isEmpty() ? tr("No engine could translate it.") : lines.join(QLatin1Char('\n'));
            m[QStringLiteral("askGemini")] = geminiKept;
        } else {
            m[QStringLiteral("translation")] = r.translation;
            m[QStringLiteral("alternatives")] = r.alternatives.join(QStringLiteral(", "));
            m[QStringLiteral("partOfSpeech")] = r.partOfSpeech;
            m[QStringLiteral("lemma")] = r.lemma;
            m[QStringLiteral("source")] = r.provider.isEmpty() ? QString() : tr("Source: %1").arg(r.provider);
            m[QStringLiteral("provider")] = r.provider;
            m[QStringLiteral("askGemini")] = geminiKept && r.provider != m_gemini->name();
            m[QStringLiteral("canAdd")] = m_words && !core::vocabularyText(m.value(QStringLiteral("text")).toString()).isEmpty() &&
                                          m.value(QStringLiteral("to")).toString() == core::languages::readerLanguage();
        }
        m_translation = m;
        emit typedTranslationChanged();
        return;
    }
    if (id != m_lookupId) return;
    QVariantMap m;
    m[QStringLiteral("text")] = m_lookup.value(QStringLiteral("text"));
    m[QStringLiteral("isWord")] = m_lookup.value(QStringLiteral("isWord"));
    m[QStringLiteral("loading")] = false;
    const bool explaining = m_lookup.value(QStringLiteral("explain")).toBool();
    m[QStringLiteral("explain")] = explaining;
    // An engine chosen in Translate With didn't come back, or a lookup ran out of time: Retry, or Go Back to the answer
    // before (the owner's request, 2026-12-16).
    const bool timedOut = why == m_translator->deadlineWhy(core::TranslationRequest::Kind::Lookup);
    const QString engine = std::exchange(m_askingEngine, QString());
    if (r.isEmpty() && !explaining && (!engine.isEmpty() || timedOut)) {
        m_failedLookupId = id;
        m_retryEngine = engine;
        const bool canGoBack = !engine.isEmpty() && m_answers.contains(m_shownEngine);
        m[QStringLiteral("failed")] = true;
        m[QStringLiteral("failTitle")] = engine.isEmpty() ? tr("No answer in time.")
                                         : timedOut       ? tr("%1 didn't answer in time.").arg(shortEngineLabel(engine))
                                                          : tr("%1 couldn't answer.").arg(shortEngineLabel(engine));
        m[QStringLiteral("nothing")] = (timedOut && (engine.isEmpty() || engine == m_gemini->name()) ? tr("Google may be busy right now.") : why) + QLatin1Char('\n') +
                                       (canGoBack ? tr("Try again, or go back to the answer that was there before.") : tr("Try again in a moment."));
        m[QStringLiteral("canGoBack")] = canGoBack;
        m_lookup = m;
        emit lookupChanged();
        return;
    }
    if (r.isEmpty()) {
        QString text = why.isEmpty() ? tr("No translation engine is set up yet.") : why;
        if (explaining)
            text = lmStudioUsable() ? tr("Explanations come from Gemini or LM Studio, and neither could answer.") + (why.isEmpty() ? QString() : QLatin1Char('\n') + why)
                 : bookOffline() ? tr("Explanations come from Gemini, and this book is kept offline (Settings).")
                 : !m_gemini->hasKey() || !m_settings.useGemini ? tr("Explanations come from Gemini: add a key, or turn Gemini on, in Settings.")
                 : tr("Explanations come from Gemini, and it couldn't answer.") + (why.isEmpty() ? QString() : QLatin1Char('\n') + why);
        else if (bookOffline() && m_settings.useGemini)
            text += QLatin1Char('\n') + tr("This book is kept offline, so Gemini isn't asked.");
        else if (!translatingDictionary()->info().ok) text += QLatin1Char('\n') + tr("Tip: add a Gemini key, or download the offline dictionary, in Settings.");
        // A sentence nobody could translate, and the offline translator's model for it is a download away.
        if (!explaining && !m_lastRequest.isWord() && m_settings.useOfflineTranslator && m_offlineTranslator->hasProgram() &&
            !m_offlineTranslator->hasPair(m_lastRequest.from, core::languages::readerLanguage()) &&
            m_offlineTranslator->modelSource(m_lastRequest.from + QLatin1Char('-') + core::languages::readerLanguage()).size > 0)
            text += QLatin1Char('\n') + tr("Tip: the offline translator translates sentences with no internet. Download it in Settings › Translation.");
        if (!explaining && m_settings.useGemini && m_settings.geminiExplainOnly)
            text += QLatin1Char('\n') + tr("Gemini is used only for Explain This Sentence (Settings).");
        m[QStringLiteral("nothing")] = text;
        if (!explaining) m[QStringLiteral("engines")] = enginesToChoose(QString());
    } else if (explaining) {
        // An explanation isn't vocabulary: shown, not logged.
        m[QStringLiteral("translation")] = r.translation;
        m[QStringLiteral("explanation")] = r.explanation;
        m[QStringLiteral("source")] = r.provider.isEmpty() ? QString() : tr("Source: %1").arg(r.provider);
        m[QStringLiteral("provider")] = r.provider;
        m[QStringLiteral("ai")] = r.provider == m_gemini->name();
    } else {
        showAnswer(m, r);
        // A lookup joins the word log, with the place it was seen, only when chosen (the desktop's Practice > Add
        // Looked-Up Words): by default the Word List is what was highlighted (the owner's rule, 2026-11-26; the phone
        // app still logged every lookup until 2026-11-27).
        // Where it was looked up (the Word List keeps every place: the owner's request, 2026-12-08).
        auto lookedUpAt = [&] {
            core::WordPlace place;
            place.bookId = m_bookId;
            place.bookTitle = m_title;
            place.language = languageCode();
            place.spine = m_asked.spine;
            place.start = m_asked.start;
            place.end = m_asked.end;
            place.sentence = m_asked.sentence;
            const core::Position at{m_asked.spine, m_asked.start};
            place.cfi = m_engine->cfiFor(at);
            if (const auto ix = m_engine->index()) place.pageLabel = ix->pageLabel(at);
            place.chapter = chapterTitleAt(at);
            return place;
        };
        if (m_loggedWord > 0) {
            // Another engine's answer to the same lookup: the same entry gets it (an engine may name another dictionary
            // form, which made a second entry), and the lookup isn't counted again.
            if (m_settings.practiceLookups && m_words && m_words->fillMeaning(m_loggedWord, r, false)) announce(&MobileApp::wordsChanged);
        } else if (m_words && m_bookId && m_settings.practiceLookups) {
            const int id = m_loggedWord = m_words->record(r, lookedUpAt());
            announce(&MobileApp::wordsChanged);
            defineInContext(id);
        } else if (m_words && m_bookId && !explaining && !r.translation.isEmpty()) {
            // Not added to the Word List, but counted when the word is there (Looked Up), as on the desktop (the
            // owner's report, 2026-12-07), with its place.
            if (const int id = m_words->countLookup(r, languageCode(), QDateTime::currentDateTimeUtc(), lookedUpAt())) {
                m_loggedWord = id;
                announce(&MobileApp::wordsChanged);
                defineInContext(id);
            }
        }
        if (!explaining && !r.translation.isEmpty()) m_lastLookupResult = r;   // its meaning, if it's highlighted next
    }
    if (!explaining && !r.isEmpty()) {
        // Kept, so Translate With can go back to it without asking again (the owner's request, 2026-11-28).
        m_shownEngine = engine.isEmpty() ? r.provider : engine;
        m_answers.insert(m_shownEngine, m);
    }
    m_lookup = m;
    emit lookupChanged();
}

void MobileApp::showAnswer(QVariantMap& m, const core::TranslationResult& r)
{
    m[QStringLiteral("translation")] = r.translation;
    m[QStringLiteral("alternatives")] = r.alternatives.join(QStringLiteral(", "));
    m[QStringLiteral("partOfSpeech")] = r.partOfSpeech;
    m[QStringLiteral("lemma")] = r.lemma;
    m[QStringLiteral("definition")] = r.definition;
    m[QStringLiteral("inSentence")] = r.inSentence;
    m[QStringLiteral("note")] = r.note;
    m[QStringLiteral("source")] = r.provider.isEmpty() ? QString() : tr("Source: %1").arg(r.provider);
    m[QStringLiteral("provider")] = r.provider;
    m[QStringLiteral("ai")] = r.provider == m_gemini->name();   // an AI's answer: it can be reported
    m[QStringLiteral("engines")] = enginesToChoose(r.provider);
    // A word: its whole entry at once, as the desktop's card (the owner's request, 2026-12-28: "it should auto open the
    // card definition so that the full definition is visible").
    if (m.value(QStringLiteral("isWord")).toBool()) m[QStringLiteral("entry")] = wordEntry(r);
}

// ---------------------------------------------------------------- Word List and practice

QVariantList MobileApp::words() const
{
    // The Word List as the desktop's: searched (word, dictionary form, meaning, other meanings; accents ignored), one
    // book or all, in the order chosen (kept in the settings, the same choices as the desktop's Sort).
    QVariantList out;
    if (!m_words) return out;
    const QString needle = core::practice::foldAccents(m_wordSearch.trimmed().toLower());
    QList<core::WordEntry> list;
    // Or the same word read another way ("los tobillos" finds "tobillo"), as on the desktop.
    const core::WordLog::Search search(m_wordSearch);
    // A deck, or the words chosen for practice: theirs only.
    const bool limited = m_wordBook == kChosenWords || m_wordBook <= kDeckBase;
    const QSet<int> only = m_wordBook == kChosenWords ? QSet<int>(m_chosenWords.begin(), m_chosenWords.end())
                           : m_wordBook <= kDeckBase  ? m_words->deckWords(kDeckBase - m_wordBook)
                                                      : QSet<int>();
    for (const core::WordEntry& w : m_words->words(qMax(0, m_wordBook))) {
        if (limited && !only.contains(w.id)) continue;
        if (!needle.isEmpty() && !search.matches(w)) continue;
        list << w;
    }
    const QString key = m_settings.wordListSort;
    using W = core::WordEntry;
    auto folded = [](const QString& s) { return core::practice::foldAccents(s.toLower()); };
    auto alpha = [&](const QString& a, const QString& b) { return QString::localeAwareCompare(folded(a), folded(b)); };
    std::function<bool(const W&, const W&)> before;
    const QString base = key.section(QLatin1Char('-'), 0, 0);
    if (key == QLatin1String("newest")) before = [](const W& a, const W& b) { return a.added > b.added; };
    else if (key == QLatin1String("oldest")) before = [](const W& a, const W& b) { return a.added < b.added; };
    else if (key == QLatin1String("az") || key == QLatin1String("za")) before = [&](const W& a, const W& b) { return alpha(a.headword(), b.headword()) < 0; };
    else if (base == QLatin1String("meaning")) before = [&](const W& a, const W& b) { return alpha(a.translation, b.translation) < 0; };
    else if (base == QLatin1String("book"))
        before = [&](const W& a, const W& b) {
            if (a.bookTitle != b.bookTitle) return alpha(a.bookTitle, b.bookTitle) < 0;
            if (a.spine != b.spine) return a.spine < b.spine;
            return a.start < b.start;
        };
    else if (base == QLatin1String("lookups")) before = [](const W& a, const W& b) { return a.lookups > b.lookups; };
    // "recent-oldest": the ones not looked up for longest first ("recent" is the word log's own order).
    else if (key == QLatin1String("recent-oldest")) before = [](const W& a, const W& b) { return a.lastSeen > b.lastSeen; };
    else if (key == QLatin1String("starred")) before = [](const W& a, const W& b) { return a.starred && !b.starred; };
    // (No Next Review order since practice stopped rating cards, as on the desktop: a saved one lists by Recently
    // Looked Up.)
    if (before) {
        const bool reversed = key == QLatin1String("za") || key.contains(QLatin1Char('-'));
        if (reversed) std::stable_sort(list.begin(), list.end(), [&](const W& a, const W& b) { return before(b, a); });
        else std::stable_sort(list.begin(), list.end(), before);
    }
    for (const core::WordEntry& w : std::as_const(list)) {
        out << QVariantMap{{QStringLiteral("id"), w.id},
                           {QStringLiteral("headword"), w.headword()},
                           {QStringLiteral("text"), w.text},
                           {QStringLiteral("translation"), w.translation},
                           {QStringLiteral("partOfSpeech"), w.partOfSpeech},
                           {QStringLiteral("sentence"), w.sentence},
                           {QStringLiteral("book"), w.bookTitle},
                           {QStringLiteral("page"), w.pageLabel},
                           {QStringLiteral("starred"), w.starred},
                           {QStringLiteral("lookups"), w.lookups},
                           // The day it was last looked up (the owner's request, 2026-12-16), in the phone's short form.
                           {QStringLiteral("lookedUp"), w.lastSeen.isValid() ? QLocale().toString(w.lastSeen.toLocalTime().date(), QLocale::ShortFormat) : QString()},
                           {QStringLiteral("alternatives"), w.alternatives},
                           {QStringLiteral("needsMeaning"), w.translation.isEmpty()},
                           // The other places (and books) it was looked up in: "+N ▾" after its book and page.
                           {QStringLiteral("otherPlaces"), w.otherPlaces},
                           {QStringLiteral("otherBooks"), w.otherBooks}};
    }
    return out;
}

void MobileApp::startOverWord(int id)
{
    // Start Over (as on the desktop): the word's cards become new again.
    if (!m_words || id <= 0) return;
    m_words->resetCards(id);
    announce(&MobileApp::wordsChanged);
    refreshPractice();
}

void MobileApp::showWordInBook(int id)
{
    // Show in Book: the place the word was seen, selected; its book opened first when another one is open.
    if (!m_words) return;
    const core::WordEntry w = m_words->word(id);
    if (w.id == 0 || !w.bookId || w.spine < 0) return;
    core::Position p{w.spine, w.start};
    if (w.bookId == m_bookId) {
        if (!w.cfi.isEmpty()) m_engine->positionForCfi(w.cfi, &p);
        jumpTo(p);
        emit selectRequested(p.spine, p.offset, p.offset + (w.end - w.start));
        return;
    }
    m_pendingWord = {w.bookId, w.spine, w.start, w.end, w.cfi};
    openBook(w.bookId);
}

bool MobileApp::chooseWordMeaning(int id, const QString& meaning)
{
    // One of the word's other meanings shown instead (the Word List's "+N ▾", as on the desktop).
    if (!m_words || !m_words->chooseMeaning(id, meaning)) return false;
    haptic(QStringLiteral("confirm"));
    announce(&MobileApp::wordsChanged);
    refreshPractice();
    return true;
}

QVariantList MobileApp::wordPlaces(int id) const
{
    // Every place the word was looked up or highlighted, the latest first (the owner's request, 2026-12-08, as on the
    // desktop's right-click > Places).
    QVariantList out;
    if (!m_words) return out;
    const core::WordEntry w = m_words->word(id);
    int index = 0;
    for (const core::WordSeenAt& p : m_words->places(id)) {
        QStringList where;
        if (!p.pageLabel.isEmpty()) where << tr("Page %1").arg(p.pageLabel);
        else if (!p.chapter.isEmpty()) where << p.chapter;
        where << p.bookTitle;
        if (p.times > 1) where << tr("%1 Times").arg(p.times);
        out << QVariantMap{{QStringLiteral("where"), where.join(QStringLiteral(" · "))},
                           {QStringLiteral("sentence"), p.sentence.simplified()},
                           {QStringLiteral("here"), p.bookId != 0},
                           {QStringLiteral("times"), p.times},
                           {QStringLiteral("index"), index++},             // for showWordPlace
                           {QStringLiteral("shown"), w.isShownPlace(p)}};  // the place the list shows for the word
    }
    return out;
}

QVariantMap MobileApp::wordDetails(int id) const
{
    // Everything about the word on one page (the owner's request, 2026-12-11: "all the information on a one page"), as
    // the desktop's Word Details: its meanings, every place with the whole sentence, what it means there and the
    // sentence's translation, how often it was looked up, its decks.
    if (!m_words) return {};
    const core::WordEntry w = m_words->word(id);
    if (!w.id) return {};
    const QStringList forms{w.text, w.lemma};
    QVariantList places;
    QStringList books;
    int notAsked = 0, index = 0, counted = 0;
    bool ownIsPlace = false;
    for (const core::WordSeenAt& p : m_words->places(id)) {
        counted += p.times;
        if (!books.contains(p.bookTitle)) books << p.bookTitle;
        if (!w.sentence.trimmed().isEmpty() && p.sentence.simplified() == w.sentence.simplified()) ownIsPlace = true;
        const bool asked = !p.contextChecked.isEmpty();
        if (!asked && p.meaning.isEmpty()) ++notAsked;
        QStringList where;
        if (!p.pageLabel.isEmpty()) where << tr("Page %1").arg(p.pageLabel);
        if (!p.chapter.isEmpty()) where << p.chapter;
        if (p.times > 1) where << tr("Looked Up %1 Times").arg(p.times);
        places << QVariantMap{{QStringLiteral("index"), index++},
                              {QStringLiteral("bookKey"), p.bookTitle},
                              {QStringLiteral("book"), p.bookTitle.isEmpty() ? tr("A book no longer in the library") : p.bookTitle},
                              {QStringLiteral("where"), where.join(QStringLiteral(" · "))},
                              {QStringLiteral("sentence"), core::sentenceWithWordHtml(p.sentence, forms)},
                              {QStringLiteral("hasSentence"), !p.sentence.trimmed().isEmpty()},
                              {QStringLiteral("meaning"), p.meaning},
                              {QStringLiteral("pos"), p.partOfSpeech},
                              {QStringLiteral("translation"), p.sentenceTranslation},
                              {QStringLiteral("asked"), asked},
                              {QStringLiteral("here"), p.bookId != 0}};
    }
    // Book by book (the books in the order of their latest place, each book's places the latest first); the first of
    // each book carries its title above it.
    QVariantList grouped;
    for (const QString& book : std::as_const(books)) {
        bool first = true;
        for (const QVariant& v : std::as_const(places)) {
            QVariantMap m = v.toMap();
            if (m.value(QStringLiteral("bookKey")).toString() != book) continue;
            m.insert(QStringLiteral("firstOfBook"), first);
            first = false;
            grouped << m;
        }
    }
    places = grouped;
    QStringList about;
    if (!w.partOfSpeech.isEmpty()) about << w.partOfSpeech;
    about << core::languages::displayName(w.language.isEmpty() ? QStringLiteral("es") : w.language);
    QStringList decks;
    for (const core::Deck& d : m_words->decks())
        if (m_words->deckWords(d.id).contains(w.id)) decks << d.name;
    auto day = [](const QDateTime& t) { return t.isValid() ? QLocale().toString(t.toLocalTime().date(), QLocale::LongFormat) : QString(); };
    QVariantMap out{{QStringLiteral("id"), w.id},
                    {QStringLiteral("text"), w.text},
                    {QStringLiteral("lemma"), !w.lemma.isEmpty() && w.lemma.compare(w.text, Qt::CaseInsensitive) != 0 ? w.lemma : QString()},
                    {QStringLiteral("about"), about.join(QStringLiteral(" · "))},
                    {QStringLiteral("meaning"), w.translation},
                    {QStringLiteral("edited"), w.edited},
                    {QStringLiteral("others"), w.alternatives},
                    {QStringLiteral("definition"), w.definition},
                    {QStringLiteral("note"), w.note},
                    {QStringLiteral("userNote"), w.userNote},
                    {QStringLiteral("starred"), w.starred},
                    {QStringLiteral("lookups"), w.lookups},
                    {QStringLiteral("added"), day(w.added)},
                    {QStringLiteral("lastSeen"), day(w.lastSeen)},
                    {QStringLiteral("decks"), decks},
                    {QStringLiteral("booksCount"), int(books.size())},
                    {QStringLiteral("notAsked"), notAsked},
                    // Looked up before every place was kept (2026-12-08): those lookups' places are unknown.
                    {QStringLiteral("earlier"), !places.isEmpty() && counted < w.lookups},
                    {QStringLiteral("places"), places}};
    // The sentence saved with the word when it is no place's (a typed translation, or saved before places were kept).
    if (!w.sentence.trimmed().isEmpty() && !ownIsPlace) {
        out.insert(QStringLiteral("ownSentence"), core::sentenceWithWordHtml(w.sentence, forms));
        out.insert(QStringLiteral("ownTranslation"), w.sentenceTranslation);
        out.insert(QStringLiteral("ownMeaning"), w.contextChecked.isEmpty() ? QString() : w.translation);
    }
    return out;
}

void MobileApp::showWordPlace(int id, int index)
{
    // One of the word's places (wordPlaces), as Show in Book goes to its latest.
    if (!m_words) return;
    const QList<core::WordSeenAt> places = m_words->places(id);
    if (index < 0 || index >= int(places.size())) return;
    const core::WordSeenAt& p = places[index];
    if (!p.bookId || p.spine < 0) return;
    if (p.bookId == m_bookId) {
        core::Position at{p.spine, p.start};
        if (!p.cfi.isEmpty()) m_engine->positionForCfi(p.cfi, &at);
        jumpTo(at);
        emit selectRequested(at.spine, at.offset, at.offset + (p.end - p.start));
        return;
    }
    m_pendingWord = {p.bookId, p.spine, p.start, p.end, p.cfi};
    openBook(p.bookId);
}

int MobileApp::wordCount() const { return m_words ? m_words->count() : 0; }

void MobileApp::removeWord(int id)
{
    if (!m_words) return;
    m_words->remove(id);
    haptic(QStringLiteral("reject"));
    announce(&MobileApp::wordsChanged);
    refreshPractice();
}

void MobileApp::setWordStarred(int id, bool on)
{
    if (!m_words) return;
    core::WordEntry w = m_words->word(id);
    if (w.id == 0) return;
    w.starred = on;
    m_words->update(w);
    haptic(QString::fromLatin1(on ? "confirm" : "light"));
    announce(&MobileApp::wordsChanged);
}

void MobileApp::setWordMeaning(int id, const QString& meaning)
{
    // Typed: shown from now on, the one before kept among the others (WordLog::setMeaning).
    if (!m_words || !m_words->setMeaning(id, meaning)) return;
    announce(&MobileApp::wordsChanged);
    refreshPractice();
}

void MobileApp::askMeanings(int id)
{
    if (!m_words) return;
    const core::WordEntry w = m_words->word(id);
    if (!m_meaningChoices) {
        m_meaningChoices = new core::MeaningChoices(m_translator, this);
        connect(m_meaningChoices, &core::MeaningChoices::changed, this, &MobileApp::meaningChoicesChanged);
    }
    m_meaningsWord = w.id;
    // Keep This Book Offline: the word's book's choice (Gemini isn't asked about it).
    m_meaningChoices->ask(w, w.bookId && m_settings.offlineBooks.contains(QString::number(w.bookId)));
}

QVariantList MobileApp::meaningChoices() const
{
    QVariantList out;
    if (!m_words || !m_meaningsWord) return out;
    const core::WordEntry w = m_words->word(m_meaningsWord);
    // The word's own meanings first: the one shown, then its others.
    QStringList own;
    if (!w.translation.trimmed().isEmpty()) own << w.translation.simplified();
    for (const QString& a : w.alternatives)
        if (!a.trimmed().isEmpty() && !own.contains(a.simplified())) own << a.simplified();
    out << QVariantMap{{QStringLiteral("source"), QStringLiteral("saved")},
                       {QStringLiteral("label"), tr("Your Word List")},
                       {QStringLiteral("asking"), false},
                       {QStringLiteral("meanings"), own},
                       {QStringLiteral("shown"), w.translation.simplified()},
                       {QStringLiteral("why"), own.isEmpty() ? tr("No meaning saved yet.") : QString()}};
    const QList<core::MeaningSource> sources = m_meaningChoices ? m_meaningChoices->sources() : QList<core::MeaningSource>();
    for (const core::MeaningSource& s : sources)
        out << QVariantMap{{QStringLiteral("source"), s.engine},
                           {QStringLiteral("label"), engineLabel(s.engine)},
                           {QStringLiteral("asking"), s.asking},
                           {QStringLiteral("meanings"), s.meanings},
                           {QStringLiteral("why"), s.why}};
    if (sources.isEmpty())
        out << QVariantMap{{QStringLiteral("source"), QString()},
                           {QStringLiteral("label"), tr("Translation Engines")},
                           {QStringLiteral("asking"), false},
                           {QStringLiteral("meanings"), QStringList()},
                           {QStringLiteral("why"), tr("No translation engine is on (Settings).")}};
    // Each list folded or not as it was left (toggleMeaningGroup).
    for (QVariant& v : out) {
        QVariantMap m = v.toMap();
        m.insert(QStringLiteral("folded"), m_settings.meaningGroupsFolded.contains(m.value(QStringLiteral("source")).toString()));
        v = m;
    }
    return out;
}

void MobileApp::toggleMeaningGroup(const QString& source)
{
    // Change Meaning's lists fold and unfold (the owner's request, 2026-12-10: "I should be able to collapse these
    // lists"), kept as on the desktop.
    QStringList& folded = m_settings.meaningGroupsFolded;
    if (folded.contains(source)) folded.removeAll(source);
    else folded << source;
    saveSettings();
    emit meaningChoicesChanged();
}

bool MobileApp::chooseMeaningFrom(int id, const QString& meaning, const QString& source)
{
    // An engine's meaning: its other meanings are kept with it, among the word's others.
    QStringList more;
    if (m_meaningChoices && id == m_meaningsWord && source != QLatin1String("saved"))
        for (const core::MeaningSource& s : m_meaningChoices->sources())
            if (s.engine == source) {
                more = s.meanings;
                more.removeAll(meaning.simplified());
            }
    if (!m_words || !m_words->setMeaning(id, meaning, more)) return false;
    haptic(QStringLiteral("confirm"));
    announce(&MobileApp::wordsChanged);
    refreshPractice();
    return true;
}

// ---------------------------------------------------------------- Redefine in Context (as on the desktop)

void MobileApp::ensureContextPass()
{
    if (m_context || !m_words) return;
    m_context = new core::ContextMeanings(m_words.get(), m_library.get(), this);
    m_context->setAutoFolder(m_folder);
    m_context->setLogFile(QDir(m_folder).filePath(QStringLiteral("context-log.txt")));
    connect(m_context, &core::ContextMeanings::progress, this, [this] {
        m_contextNote.clear();
        emit contextPassChanged();
        if (!m_context->isTrial()) announce(&MobileApp::wordsChanged);
    });
    connect(m_context, &core::ContextMeanings::finished, this, [this] {
        m_contextLeft = -1;   // counted again when asked
        emit contextPassChanged();
        announce(&MobileApp::wordsChanged);
        refreshPractice();
    });
}

QVariantMap MobileApp::contextPass() const
{
    QVariantMap m{{QStringLiteral("running"), m_context && m_context->isRunning()},
                  {QStringLiteral("left"), m_contextLeft},
                  {QStringLiteral("sentences"), m_contextSentences}};
    if (m_context) {
        // What Remove Unused Meanings or Undo Last Run did, until a run says more.
        m.insert(QStringLiteral("status"), !m_contextNote.isEmpty() && !m_context->isRunning() ? m_contextNote : m_context->status());
        m.insert(QStringLiteral("done"), m_context->doneWords());
        m.insert(QStringLiteral("total"), m_context->totalWords());
        m.insert(QStringLiteral("automatic"), m_context->isAuto());
        m.insert(QStringLiteral("stopping"), m_context->isStopping());   // waiting for the answers already sent
        // The daily limit reached in the last run (the owner's choice, 2026-12-18): said plainly, in a warning box,
        // until a run starts (or Remove Unused Meanings or Undo Last Run says what it did).
        m.insert(QStringLiteral("limit"), m_contextNote.isEmpty() && !m_context->isRunning() ? m_context->limitMessage() : QString());
    }
    m.insert(QStringLiteral("canUndo"), !lastContextUndo().isEmpty());
    return m;
}

void MobileApp::defineInContext(int wordId)
{
    // A word saved (a highlight, a lookup, a typed translation): defined in context a moment later (Settings: Define
    // New Words in Context; the owner's choice, 2026-12-10), when a Gemini key is saved.
    if (!m_settings.defineInContext || wordId <= 0 || !m_words) return;
    ensureContextPass();
    if (!m_context) return;
    m_context->setKey(core::secrets::read(kGeminiKey));
    if (m_context->hasKey()) m_context->defineSoon(wordId);
}

QString MobileApp::lastContextUndo() const
{
    const QStringList files = QDir(m_folder).entryList({QStringLiteral("context-undo-*.jsonl")}, QDir::Files, QDir::Name);
    return files.isEmpty() ? QString() : QDir(m_folder).filePath(files.last());
}

QVariantMap MobileApp::unusedMeanings()
{
    // What Remove Unused Meanings would take away (nothing changed yet): kept for removeUnusedMeanings().
    ensureContextPass();
    m_unused.clear();
    if (!m_context || m_context->isRunning()) return {};
    m_unused = m_context->unusedMeanings();
    int meanings = 0;
    QStringList examples;
    for (const auto& u : std::as_const(m_unused)) {
        meanings += int(u.removed.size());
        if (examples.size() < 5) examples << QStringLiteral("%1: %2").arg(u.word, u.removed.join(QStringLiteral(" · ")));
    }
    return {{QStringLiteral("words"), int(m_unused.size())}, {QStringLiteral("meanings"), meanings},
            {QStringLiteral("examples"), examples.join(QLatin1Char('\n'))}};
}

int MobileApp::removeUnusedMeanings()
{
    if (!m_context || m_context->isRunning() || m_unused.isEmpty()) return 0;
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const int n = m_context->removeUnused(m_unused, QDir(m_folder).filePath(QStringLiteral("context-undo-%1.jsonl").arg(stamp)),
                                          QDir(m_folder).filePath(QStringLiteral("library-before-cleanup-%1.sqlite").arg(stamp)));
    m_unused.clear();
    if (n > 0) {
        announce(&MobileApp::wordsChanged);
        refreshPractice();
    }
    m_contextNote = n < 0   ? tr("Couldn't copy the library first, so nothing was changed.")
                    : n == 1 ? tr("Unused meanings taken away from 1 word. Undo Last Run puts it back.")
                             : tr("Unused meanings taken away from %1 words. Undo Last Run puts them back.").arg(n);
    emit contextPassChanged();
    return n;
}

int MobileApp::undoContextRun()
{
    // Undo Last Run: every word the last run (or Remove Unused Meanings) changed, as it was; its list kept, renamed.
    const QString file = lastContextUndo();
    ensureContextPass();
    if (file.isEmpty() || !m_context || m_context->isRunning()) return 0;
    const int n = m_context->undo(file);
    QFile::rename(file, file + QStringLiteral(".undone"));
    m_contextLeft = -1;
    announce(&MobileApp::wordsChanged);
    refreshPractice();
    m_contextNote = n == 1 ? tr("1 word put back as it was.") : tr("%1 words put back as they were.").arg(n);
    emit contextPassChanged();
    return n;
}

void MobileApp::countContextPass()
{
    ensureContextPass();
    if (!m_context || m_context->isRunning()) return;
    const QList<core::ContextMeanings::Word> left = m_context->collect();
    m_contextLeft = int(left.size());
    m_contextSentences = 0;
    for (const auto& w : left) m_contextSentences += int(w.sentences.size());
    emit contextPassChanged();
}

bool MobileApp::startContextPass()
{
    ensureContextPass();
    if (!m_context || m_context->isRunning()) return false;
    m_context->setKey(core::secrets::read(kGeminiKey));
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    m_context->setUndoFile(QDir(m_folder).filePath(QStringLiteral("context-undo-%1.jsonl").arg(stamp)));
    m_context->setBackupFile(QDir(m_folder).filePath(QStringLiteral("library-before-context-%1.sqlite").arg(stamp)));
    const bool ok = m_context->start();
    emit contextPassChanged();
    return ok;
}

void MobileApp::stopContextPass()
{
    if (m_context) m_context->stop();
    emit contextPassChanged();
}

void MobileApp::findMissingMeanings()
{
    if (!m_words || !m_translator) return;
    if (!m_finder) {
        m_finder = new core::MeaningFinder(m_translator, m_words.get(), this);
        m_finder->bookOffline = [this](int bookId) { return m_settings.offlineBooks.contains(QString::number(bookId)); };
        connect(m_finder, &core::MeaningFinder::progress, this, &MobileApp::findMeaningsChanged);
        connect(m_finder, &core::MeaningFinder::finished, this, [this] {
            const int left = int(m_words->wordsWithoutMeaning().size());
            m_foundText = left == 0 ? tr("Found a meaning for every word (%1).").arg(QLocale().toString(m_finder->filled()))
                                    : tr("Found %1 of %2 meanings. For the others: tap the word, then Change Meaning….")
                                          .arg(QLocale().toString(m_finder->filled()), QLocale().toString(m_finder->done()));
            announce(&MobileApp::wordsChanged);
            refreshPractice();
        });
    }
    m_foundText.clear();
    if (m_finder->start() == 0) emit findMeaningsChanged();
}

void MobileApp::stopFindingMeanings()
{
    if (m_finder) m_finder->stop();
}

QVariantMap MobileApp::findMeanings() const
{
    const bool running = m_finder && m_finder->running();
    return {{QStringLiteral("missing"), m_words ? int(m_words->wordsWithoutMeaning().size()) : 0},
            {QStringLiteral("running"), running},
            {QStringLiteral("done"), m_finder ? m_finder->done() : 0},
            {QStringLiteral("total"), m_finder ? m_finder->total() : 0},
            {QStringLiteral("result"), m_foundText}};
}

// ---------------------------------------------------------------- Add Missing Highlights (as on the desktop)
struct MobileApp::MissingHighlights {
    QList<core::WordLog::MissingHighlight> list;
};

QVariantMap MobileApp::missingHighlights()
{
    // Never counted here (it reads every highlight and asks the dictionary for each word's form: seconds on a phone,
    // and this is read as the Words screen opens; the owner's report of lag in Practice, 2026-12-20): the Word List
    // asks for the count once it shows (countMissingHighlights), and this says the last one.
    return {{QStringLiteral("count"), qMax(0, m_missingCount)},
            {QStringLiteral("result"), m_highlightsText},
            {QStringLiteral("canUndo"), !m_highlightsUndo.isEmpty()}};
}

void MobileApp::countMissingHighlights()
{
    // The Word List is showing: counted now, at most every 30 seconds (not at every change of the list).
    if (!m_words || (m_missingCount >= 0 && m_missingCounted.isValid() && m_missingCounted.elapsed() <= 30000)) return;
    const int before = m_missingCount;
    m_missingCount = int(m_words->missingHighlights().size());
    m_missingCounted.start();
    if (m_missingCount != before) emit missingHighlightsChanged();
}

QVariantList MobileApp::missingHighlightList()
{
    QVariantList out;
    if (!m_words) return out;
    if (!m_missing) m_missing = std::make_shared<MissingHighlights>();
    m_missing->list = m_words->missingHighlights();
    m_missingCount = int(m_missing->list.size());
    m_missingCounted.start();
    // By book (the book of the latest highlight; the book with the latest highlight first), in each the latest highlight
    // first, as Newest First will show them (the owner's choice, 2026-12-18: a check box on each book and each word).
    QList<int> order;
    for (int i = 0; i < m_missing->list.size(); ++i) order << i;
    auto lastOf = [this](int i) { const auto& t = m_missing->list[i].times; return t.isEmpty() ? QDateTime() : t.last(); };
    auto bookOf = [this](int i) { const auto& p = m_missing->list[i].places; return p.isEmpty() ? tr("No Book") : p.last().bookTitle; };
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return lastOf(a) > lastOf(b); });
    QStringList books;
    for (int i : order)
        if (!books.contains(bookOf(i))) books << bookOf(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return books.indexOf(bookOf(a)) < books.indexOf(bookOf(b)); });
    for (int i : order) {
        const auto& m = m_missing->list[i];
        out << QVariantMap{{QStringLiteral("index"), i},
                           {QStringLiteral("text"), m.text},
                           {QStringLiteral("date"), QLocale().toString(lastOf(i).toLocalTime().date(), QLocale::ShortFormat)},
                           {QStringLiteral("book"), bookOf(i)}};
    }
    return out;
}

int MobileApp::addMissingHighlights(const QVariantList& indexes)
{
    if (!m_words || !m_missing || m_missing->list.isEmpty()) return 0;
    {
        // Only the words still ticked.
        QList<core::WordLog::MissingHighlight> chosen;
        for (const QVariant& v : indexes) {
            const int i = v.toInt();
            if (i >= 0 && i < m_missing->list.size()) chosen << m_missing->list[i];
        }
        if (chosen.isEmpty()) return 0;
        m_missing->list = chosen;
    }
    // With milliseconds: an Undo and a second Add in the same second get their own copy.
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
    const QDir dir(m_folder);
    if (!m_words->copyLibrary(dir.filePath(QStringLiteral("library-before-highlights-%1.sqlite").arg(stamp)))) {
        m_highlightsText = tr("The library couldn't be copied first, so nothing was added.");
        emit missingHighlightsChanged();
        return 0;
    }
    m_highlightsUndo = dir.filePath(QStringLiteral("highlights-added-%1.txt").arg(stamp));
    const int n = m_words->addMissingHighlights(
        m_missing->list, [this](const QString& text, const QString& language) {
            return m_translator ? m_translator->offlineMeaning(text, language) : core::TranslationResult();
        },
        m_highlightsUndo);
    m_missing->list.clear();
    if (n == 0) m_highlightsUndo.clear();
    m_highlightsText = n == 1 ? tr("Added 1 word from highlights.") : tr("Added %1 words from highlights.").arg(QLocale().toString(n));
    m_missingCount = -1;
    emit missingHighlightsChanged();
    announce(&MobileApp::wordsChanged);
    refreshPractice();
    return n;
}

int MobileApp::undoAddedHighlights()
{
    if (!m_words || m_highlightsUndo.isEmpty()) return 0;
    const int n = m_words->undoAddedHighlights(m_highlightsUndo);
    m_highlightsUndo.clear();
    m_highlightsText = n == 1 ? tr("Took away 1 word added from highlights.")
                              : tr("Took away %1 words added from highlights.").arg(QLocale().toString(n));
    m_missingCount = -1;
    emit missingHighlightsChanged();
    announce(&MobileApp::wordsChanged);
    refreshPractice();
    return n;
}

namespace {

// The cards to practice: the directions and passages of the settings, and this session's book and starred choice
// (as the desktop's "Words From" and "Starred Words Only").
core::WordLog::Filter practiceFilter(const Settings& s, int bookId = 0, bool starredOnly = false)
{
    core::WordLog::Filter f;
    f.directions = s.practiceDirections.isEmpty() ? QStringList{QStringLiteral("recognize")} : s.practiceDirections;
    f.passages = true;   // saved passages are always practised (the owner's choice, 2026-12-16)
    f.bookId = bookId;
    f.starredOnly = starredOnly;
    return f;
}

QString directionName(const QString& d, const QString& language)
{
    // In the interface's language, the reader's own language named (as on the desktop).
    const QString lang = language.isEmpty() || language == QLatin1String("und") ? QObject::tr("Book Language")
                                                                                 : core::languages::displayTitle(language);
    const QString mine = core::languages::displayTitle(core::languages::readerLanguage());
    if (d == QLatin1String("recall")) return QObject::tr("%1 → %2").arg(mine, lang);
    if (d == QLatin1String("definition")) return QObject::tr("Definition → Word");
    if (d == QLatin1String("cloze")) return QObject::tr("Fill the Gap");
    return QObject::tr("%1 → %2").arg(lang, mine);
}

}  // namespace

core::WordLog::Filter MobileApp::practiceFilterNow() const
{
    // Words From: a book (or all), a deck, or the words chosen in the Word List (as on the desktop).
    core::WordLog::Filter f = practiceFilter(m_settings, qMax(0, m_practiceBook), m_practiceStarred);
    if (m_practiceBook == kChosenWords) {
        f.onlyWords = true;
        f.words = QSet<int>(m_chosenWords.begin(), m_chosenWords.end());
    } else if (m_practiceBook <= kDeckBase && m_words) {
        f.onlyWords = true;
        f.words = m_words->deckWords(kDeckBase - m_practiceBook);
    }
    return f;
}

QVariantMap MobileApp::practice() const { return once(m_practiceOnce, [this] { return practiceNow(); }); }

QVariantMap MobileApp::practiceNow() const
{
    QVariantMap m;
    if (!m_words) return m;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    // Every card is practiced, in the order chosen (no "due" or "new today", as on the desktop). How many: counted for
    // the start screen only (it reads every word and card: a fifth of a second on a phone, at every card of a session
    // before; the owner's report of lag in Practice, 2026-12-20). During a session the last count stands.
    if (!(m_session && m_session->isActive() && !m_practiceAtMenu) || m_practiceCards < 0)
        m_practiceCards = m_words->practisableCount(practiceFilterNow());
    m[QStringLiteral("cards")] = m_practiceCards;
    {
        const core::WordLog::Filter f = practiceFilterNow();
        m[QStringLiteral("tooFew")] = f.onlyWords && f.words.size() < 2;   // a deck of one word: not practised
    }
    m[QStringLiteral("book")] = m_practiceBook;
    m[QStringLiteral("starredOnly")] = m_practiceStarred;
    m[QStringLiteral("typed")] = m_settings.practiceTyped;
    m[QStringLiteral("words")] = m_words->count();
    // The language most of the words are in, by name ("Spanish"), for Show First (as the desktop's): worked out again
    // only when the number of words changes.
    if (m_practiceLanguageFor != m_words->count()) {
        m_practiceLanguageFor = m_words->count();
        QHash<QString, int> n;
        for (const core::WordEntry& w : m_words->words()) ++n[w.language];
        QString best;
        int most = 0;
        for (const bool skipOwn : {true, false}) {
            for (auto it = n.cbegin(); it != n.cend(); ++it)
                if (it.value() > most && !it.key().isEmpty() && it.key() != QLatin1String("und") &&
                    !(skipOwn && it.key() == core::languages::readerLanguage())) {
                    most = it.value();
                    best = it.key();
                }
            if (!best.isEmpty()) break;
        }
        m_practiceLanguageName = best.isEmpty() ? QString() : core::languages::displayTitle(best);
    }
    m[QStringLiteral("languageName")] = m_practiceLanguageName;
    m[QStringLiteral("summary")] = m_practiceSummary;
    const bool active = m_session && m_session->isActive();
    m[QStringLiteral("active")] = active;
    m[QStringLiteral("atMenu")] = active && m_practiceAtMenu;   // Practice Menu: the start screen, the session kept
    if (!active) return m;
    const core::WordEntry& w = m_session->word();
    const QString d = m_session->card().direction;
    // The word marked in its sentence: bold, in the accent color, on a tint of it over the card's color.
    const Colors c = pageColors();
    const QColor tint = QColor::fromRgbF(c.accent.redF() * 0.22 + c.surface.redF() * 0.78, c.accent.greenF() * 0.22 + c.surface.greenF() * 0.78,
                                         c.accent.blueF() * 0.22 + c.surface.blueF() * 0.78);
    const core::practice::CardFace f = core::practice::cardFace(w, d, m_settings.practiceSentenceFront, false, c.muted, {c.accent, tint});
    m[QStringLiteral("wordId")] = w.id;
    m[QStringLiteral("language")] = w.language.isEmpty() ? QStringLiteral("es") : w.language;   // its voice (the card's settings)
    m[QStringLiteral("direction")] = directionName(d, w.language);
    m[QStringLiteral("front")] = f.front;
    m[QStringLiteral("frontDetail")] = f.frontDetail;
    m[QStringLiteral("frontSentence")] = f.frontSentenceHtml;
    m[QStringLiteral("frontIsLong")] = f.frontIsLong;
    m[QStringLiteral("back")] = f.back;
    m[QStringLiteral("backDetail")] = f.backDetail.join(QLatin1Char('\n'));
    m[QStringLiteral("backSentence")] = f.backSentenceHtml;
    m[QStringLiteral("source")] = f.source;
    m[QStringLiteral("needsMeaning")] = f.needsMeaning;
    m[QStringLiteral("revealed")] = m_revealed;
    m[QStringLiteral("verdict")] = m_verdict;       // Type the Answer: how the typed answer went
    m[QStringLiteral("suggested")] = m_suggested;   // the rating that verdict suggests (1 Again .. 4 Easy; 0 none)
    const int before = m_session->done() + m_session->seen();
    m[QStringLiteral("progress")] = tr("%1 of %2").arg(before + 1).arg(before + m_session->remaining() + 1);
    m[QStringLiteral("first")] = m_session->seen() == 0;
    m[QStringLiteral("starred")] = w.starred;
    Q_UNUSED(now);
    return m;
}

void MobileApp::refreshPractice() { announce(&MobileApp::practiceChanged); }

void MobileApp::readCardAloud()
{
    // Read Words Aloud on the Cards (the owner's request, 2026-12-16: "the flashcards should read the spanish word
    // aloud automatically with a toggle to turn it off just like while reading"): the card's word in the book's
    // language, once a card, as its side shows (the front when the book's language shows first, else the back).
    if (!m_session || !m_session->isActive() || m_practiceAtMenu) {
        if (!m_session || !m_session->isActive()) m_readAloudKey.clear();
        return;
    }
    const core::WordEntry& w = m_session->word();
    const QString d = m_session->card().direction;
    const QString key = QString::number(w.id) + QLatin1Char('|') + d;
    if (key == m_readAloudKey) return;
    if (d != QLatin1String("recognize") && !m_revealed) return;   // its word is on the back: when the card is turned
    m_readAloudKey = key;
    if (m_settings.readCardsAloud) speak(w.text, w.language.isEmpty() ? QStringLiteral("es") : w.language);
}

void MobileApp::setPracticeOrder(const QString& order)
{
    if (order == m_settings.practiceOrder || !core::WordLog::orders().contains(order)) return;
    m_settings.practiceOrder = order;
    saveSettings();
    announce(&MobileApp::practiceChanged);
}

bool MobileApp::restartPractice(bool starredOnly)
{
    // Restart (the owner's request, 2026-12-15, as on the desktop): from the first card again, every card of the words
    // chosen, or the starred ones only. Nothing is rated or forgotten.
    return startPractice(starredOnly);
}

int MobileApp::starredCards() const
{
    if (!m_words) return 0;
    core::WordLog::Filter f = practiceFilterNow();
    f.starredOnly = true;
    return m_words->practisableCount(f);
}

bool MobileApp::startPractice(bool starredOnly)
{
    if (!m_words) return false;
    if (!m_session) m_session = std::make_unique<core::practice::Session>(m_words.get());
    m_practiceSummary.clear();
    m_practiceAtMenu = false;
    m_revealed = false;
    m_verdict.clear();
    m_suggested = 0;
    core::WordLog::Filter f = practiceFilterNow();
    // A deck (or the words chosen) of one word isn't practised (the owner's rule, 2026-12-15, as on the desktop).
    if (f.onlyWords && f.words.size() < 2) {
        m_practiceSummary = tr("A deck needs two or more words to practice.");
        announce(&MobileApp::practiceChanged);
        return false;
    }
    if (starredOnly) f.starredOnly = true;
    const bool ok = m_session->start(f, m_settings.practiceOrder, QDateTime::currentDateTimeUtc());
    if (!ok) m_practiceSummary = tr("Nothing to practice now. Highlight words while reading, then come back.");
    announce(&MobileApp::practiceChanged);
    return ok;
}

void MobileApp::revealCard()
{
    if (!m_session || !m_session->isActive()) return;
    m_revealed = true;
    announce(&MobileApp::practiceChanged);
}

void MobileApp::checkTyped(const QString& typed)
{
    // Type the Answer (as on the desktop): forgiving about case, articles and punctuation; a missing accent or a
    // small typo is told apart from a wrong answer, and suggests a rating.
    if (!m_session || !m_session->isActive() || m_revealed) return;
    using core::practice::AnswerMatch;
    const core::WordEntry& w = m_session->word();
    const QString d = m_session->card().direction;
    const core::practice::AnswerCheck c = core::practice::checkAnswer(typed, core::practice::acceptedAnswers(w, d), core::practice::answerLanguage(w, d));
    switch (c.match) {
    case AnswerMatch::Correct: m_verdict = tr("Correct."); m_suggested = 3; break;
    case AnswerMatch::Accents: m_verdict = tr("Right, but mind the accents: %1").arg(c.expected); m_suggested = 2; break;
    case AnswerMatch::Typo: m_verdict = tr("Almost: %1").arg(c.expected); m_suggested = 2; break;
    case AnswerMatch::Wrong:
        m_verdict = typed.trimmed().isEmpty() ? tr("The answer: %1").arg(c.expected) : tr("Not quite. The answer: %1").arg(c.expected);
        m_suggested = 1;
        break;
    }
    m_revealed = true;
    announce(&MobileApp::practiceChanged);
}

QVariantList MobileApp::wordBooks() const
{
    // The books the Word List has words from: the practice's "Words From" choice.
    QVariantList out;
    if (!m_words) return out;
    QHash<int, QString> seen;
    for (const core::WordEntry& w : m_words->words())
        if (w.bookId && !seen.contains(w.bookId)) seen.insert(w.bookId, w.bookTitle);
    for (auto it = seen.cbegin(); it != seen.cend(); ++it) out << QVariantMap{{QStringLiteral("id"), it.key()}, {QStringLiteral("title"), it.value()}};
    std::sort(out.begin(), out.end(), [](const QVariant& a, const QVariant& b) {
        return QString::localeAwareCompare(a.toMap().value(QStringLiteral("title")).toString(), b.toMap().value(QStringLiteral("title")).toString()) < 0;
    });
    // Then the words chosen for practice and the decks (the owner's request, 2026-12-10, as on the desktop).
    if (!m_chosenWords.isEmpty())
        out << QVariantMap{{QStringLiteral("id"), kChosenWords}, {QStringLiteral("title"), tr("Words Highlighted (%1)").arg(m_chosenWords.size())}};
    for (const core::Deck& d : m_words->decks())
        out << QVariantMap{{QStringLiteral("id"), kDeckBase - d.id}, {QStringLiteral("title"), tr("Deck: %1 (%2)").arg(d.name).arg(d.words)}};
    return out;
}

// ---------------------------------------------------------------- decks (as on the desktop)

QVariantList MobileApp::decks() const
{
    QVariantList out;
    if (!m_words) return out;
    for (const core::Deck& d : m_words->decks())
        out << QVariantMap{{QStringLiteral("id"), d.id}, {QStringLiteral("name"), d.name}, {QStringLiteral("words"), d.words}};
    return out;
}

static QList<int> idsFrom(const QVariantList& ids)
{
    QList<int> out;
    for (const QVariant& v : ids)
        if (const int id = v.toInt(); id > 0 && !out.contains(id)) out << id;
    return out;
}

int MobileApp::createDeck(const QString& name)
{
    const int id = m_words ? m_words->createDeck(name) : 0;
    if (id) announce(&MobileApp::wordsChanged);   // the book choices list it
    return id;
}

bool MobileApp::renameDeck(int deckId, const QString& name)
{
    if (!m_words || !m_words->renameDeck(deckId, name)) return false;
    announce(&MobileApp::wordsChanged);
    return true;
}

void MobileApp::deleteDeck(int deckId)
{
    if (!m_words) return;
    m_words->deleteDeck(deckId);
    // Shown or chosen: All Books again.
    if (m_wordBook == kDeckBase - deckId) m_wordBook = 0;
    if (m_practiceBook == kDeckBase - deckId) m_practiceBook = 0;
    announce(&MobileApp::optionsChanged);
    announce(&MobileApp::wordsChanged);
    announce(&MobileApp::practiceChanged);
}

int MobileApp::addToDeck(int deckId, const QVariantList& wordIds)
{
    if (!m_words) return 0;
    const int added = m_words->addToDeck(deckId, idsFrom(wordIds));
    haptic(QStringLiteral("confirm"));
    announce(&MobileApp::wordsChanged);
    announce(&MobileApp::practiceChanged);
    return added;
}

void MobileApp::removeFromDeck(int deckId, const QVariantList& wordIds)
{
    if (!m_words) return;
    m_words->removeFromDeck(deckId, idsFrom(wordIds));
    announce(&MobileApp::wordsChanged);
    announce(&MobileApp::practiceChanged);
}

bool MobileApp::practiceWords(const QVariantList& wordIds)
{
    // Only these words, now (Words From: "Words Chosen (N)" until another choice; Save as Deck keeps them). Two or more:
    // one word alone isn't practised (the owner's rule, 2026-12-10, as on the desktop).
    const QList<int> ids = idsFrom(wordIds);
    if (ids.size() < 2) return false;
    m_chosenWords = ids;
    m_practiceBook = kChosenWords;
    announce(&MobileApp::optionsChanged);
    announce(&MobileApp::wordsChanged);
    return startPractice();
}

int MobileApp::saveChosenAsDeck(const QString& name)
{
    if (!m_words || m_chosenWords.isEmpty()) return 0;
    const int id = m_words->createDeck(name);
    if (!id) return 0;
    m_words->addToDeck(id, m_chosenWords);
    m_practiceBook = kDeckBase - id;
    announce(&MobileApp::optionsChanged);
    announce(&MobileApp::wordsChanged);
    announce(&MobileApp::practiceChanged);
    return id;
}

void MobileApp::turnCard()
{
    // A tap on the flashcard turns it over, and back (the owner's request, 2026-11-29).
    if (!m_session || !m_session->isActive()) return;
    m_revealed = !m_revealed;
    haptic(QStringLiteral("light"));
    announce(&MobileApp::practiceChanged);
}

bool MobileApp::swipeCard(bool forward)
{
    // Swiped, turned over or not: the next card or the one before, and nothing else (the owner's request,
    // 2026-11-30: no rating, the cards are only browsed; a card is marked with the star, never by itself).
    if (!m_session || !m_session->isActive()) return false;
    // A card gone through counts in Statistics (Flashcards Gone Through), as Next Card does on the desktop.
    if (forward && m_library) core::ReadingLog(m_library.get()).addPractised(QDate::currentDate());
    if (!forward) {
        if (!m_session->back()) {   // the first card: nothing before it
            haptic(QStringLiteral("reject"));
            return false;
        }
    } else if (!m_session->forward()) {
        // Past the last card: the start screen, saying so.
        m_session->clear();
        m_revealed = false;
        m_verdict.clear();
        m_suggested = 0;
        m_practiceSummary = tr("That was the last card. Start again to go through them once more.");
        haptic(QStringLiteral("confirm"));
        announce(&MobileApp::practiceChanged);
        return true;
    }
    m_revealed = false;
    m_verdict.clear();
    m_suggested = 0;
    haptic(QStringLiteral("light"));
    announce(&MobileApp::practiceChanged);
    return true;
}

void MobileApp::starCard()
{
    // The star on the card: the word starred in the Word List too (Starred Words Only), or no longer.
    if (!m_session || !m_session->isActive()) return;
    const core::WordEntry& w = m_session->word();
    setWordStarred(w.id, !w.starred);
    m_session->reloadWord();
    announce(&MobileApp::practiceChanged);
}

void MobileApp::rateCard(int rating)
{
    if (!m_session || !m_session->isActive() || !m_revealed || rating < 1 || rating > 4) return;
    m_session->rate(core::practice::Rating(rating), QDateTime::currentDateTimeUtc());
    m_revealed = false;
    m_verdict.clear();
    m_suggested = 0;
    if (!m_session->isActive()) endPractice();
    else announce(&MobileApp::practiceChanged);
}

void MobileApp::endPractice()
{
    if (!m_session) return;
    using core::practice::Rating;
    const int done = m_session->done();
    // Browsed cards aren't answered: then the start screen just shows the cards again.
    m_practiceSummary = done == 0 ? QString()
                                  : tr("Done for now: %1.").arg(countText(done, tr("card"), tr("cards"))) + QLatin1Char('\n') +
                                        tr("Again %1 · Hard %2 · Good %3 · Easy %4")
                                            .arg(m_session->ratings(Rating::Again))
                                            .arg(m_session->ratings(Rating::Hard))
                                            .arg(m_session->ratings(Rating::Good))
                                            .arg(m_session->ratings(Rating::Easy));
    m_session->clear();
    m_revealed = false;
    m_practiceAtMenu = false;
    announce(&MobileApp::practiceChanged);
}

void MobileApp::showPracticeMenu()
{
    if (!m_session || !m_session->isActive() || m_practiceAtMenu) return;
    m_practiceAtMenu = true;
    announce(&MobileApp::practiceChanged);
}

void MobileApp::continuePractice()
{
    if (!m_practiceAtMenu) return;
    m_practiceAtMenu = false;
    announce(&MobileApp::practiceChanged);
}

// ---------------------------------------------------------------- settings

void MobileApp::saveSettings()
{
    forgetMade();
    m_settingsTimer.start();
}

void MobileApp::saveSettingsNow()
{
    m_settingsTimer.stop();
    m_settings.save(QDir(m_folder).filePath(QStringLiteral("settings.json")));
}

// ---------------------------------------------------------------- speech

void MobileApp::speak(const QString& text, const QString& language)
{
    // Hear Pronunciation and Read Aloud: the phone's own voices, at the speed and volume of the settings (as on the
    // desktop). Tests and the screenshot mode never start the system's speech engine.
    const QString said = text.simplified();
    if (said.isEmpty()) return;
    m_lastSpoken = said;
    if (m_quiet) return;
#ifdef HAVE_TEXT_TO_SPEECH
    startSpeechEngine();
    if (m_speech->state() != QTextToSpeech::Ready && m_speech->state() != QTextToSpeech::Speaking) {
        // Android starts its speech engine in the background: the words are said once it is ready (a few seconds
        // at most), else it says what is wrong (the emulator, 2026-11-27: the first tap came before "TTS initialized").
        m_pendingSpeech = {said, language};
        QTimer::singleShot(5000, this, [this] {
            if (m_pendingSpeech.first.isEmpty()) return;
            m_pendingSpeech = {};
            setMessage(tr("This phone's speech engine isn't working. Check Settings › General management › Text-to-speech."));
        });
        return;
    }
    sayNow(said, language);
#else
    Q_UNUSED(language);
    setMessage(tr("Reading aloud isn't available in this build."));
#endif
}

void MobileApp::startSpeechEngine()
{
#ifdef HAVE_TEXT_TO_SPEECH
    if (m_speech || m_quiet) return;
    m_speech = new QTextToSpeech(this);
    connect(m_speech, &QTextToSpeech::stateChanged, this, [this](QTextToSpeech::State s) {
        emit speakingChanged();
        if (m_audio) m_audio->giveWay(s == QTextToSpeech::Speaking);
        if (s == QTextToSpeech::Ready && !m_pendingSpeech.first.isEmpty()) {
            const auto p = m_pendingSpeech;
            m_pendingSpeech = {};
            sayNow(p.first, p.second);
        }
    });
#endif
}

struct MobileApp::VoiceSet {
    QString language, name;   // the chosen voice the engine is set to; empty: the phone's own choice, or none yet
#ifdef HAVE_TEXT_TO_SPEECH
    QVoice voice;
#endif
};

void MobileApp::sayNow(const QString& said, const QString& language)
{
#ifdef HAVE_TEXT_TO_SPEECH
    const QLocale want(language.isEmpty() ? QStringLiteral("en") : language);
    if (!m_voiceSet) m_voiceSet = std::make_shared<VoiceSet>();
    VoiceSet& set = *m_voiceSet;
    // Settings > Audio: the voice chosen for this language, when the phone still has it. Found and set once, then kept:
    // asking the phone for all its voices (hundreds) and setting the language and the voice again at every word took
    // one to three seconds before each was said (the owner's report, 2026-12-20: "whenever I click a voice option
    // other than phone's choice, it lags a lot anytime it reads the word out loud"; the phone's own choice asks for
    // none of that, and didn't lag).
    const QString code = want.name().section(QLatin1Char('_'), 0, 0);
    if (const QString chosen = chosenVoice(code); !chosen.isEmpty()) {
        if (set.language != code || set.name != chosen) {
            set.language.clear();
            set.name.clear();
            for (const QVoice& v : m_speech->findVoices())
                if (v.name() == chosen && v.locale().language() == want.language()) {
                    m_speech->setLocale(v.locale());
                    m_speech->setVoice(v);
                    set.language = code;
                    set.name = chosen;
                    set.voice = v;
                    break;
                }
        }
        if (set.language == code && set.name == chosen) {
            m_speech->setRate(m_settings.speechRatePct / 100.0);
            m_speech->setVolume(m_settings.speechVolumePct / 100.0);
            m_speech->say(said);
            return;
        }
    }
    // The phone's own choice for the language (the engine's voice changes with it).
    set.language.clear();
    set.name.clear();
    QLocale best;
    for (const QLocale& l : m_speech->availableLocales())
        if (l.language() == want.language() && (best.language() != want.language() || l.territory() == want.territory())) best = l;
    if (best.language() != want.language()) {
        // Another language's voice would read the word wrongly: nothing is said, and the fix is a free voice.
        setMessage(tr("No %1 voice is installed. Add one (free) in the phone's Settings › General management › "
                      "Text-to-speech.").arg(core::languages::displayName(want.name().section(QLatin1Char('_'), 0, 0))));
        return;
    }
    m_speech->setLocale(best);
    m_speech->setRate(m_settings.speechRatePct / 100.0);
    m_speech->setVolume(m_settings.speechVolumePct / 100.0);
    m_speech->say(said);
#else
    Q_UNUSED(language);
    setMessage(tr("Reading aloud isn't available in this build."));
#endif
}

void MobileApp::hear(const QString& text) { speak(text, languageCode()); }

void MobileApp::readAloud(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !page->hasSelection()) return;
    speak(page->selectedText(), languageCode());
}

void MobileApp::stopSpeaking()
{
#ifdef HAVE_TEXT_TO_SPEECH
    if (m_speech) m_speech->stop();
#endif
}

bool MobileApp::isSpeaking() const
{
#ifdef HAVE_TEXT_TO_SPEECH
    return m_speech && m_speech->state() == QTextToSpeech::Speaking;
#else
    return false;
#endif
}

bool MobileApp::bookOffline() const { return m_bookId && m_settings.offlineBooks.contains(QString::number(m_bookId)); }

QVariantMap MobileApp::options() const { return once(m_optionsOnce, [this] { return optionsNow(); }); }

QVariantMap MobileApp::optionsNow() const
{
    // The settings the screens show and change (the same ones, with the same meaning, as the desktop's).
    const Settings& s = m_settings;
    return {{QStringLiteral("useGemini"), s.useGemini},
            {QStringLiteral("geminiExplainOnly"), s.geminiExplainOnly},
            {QStringLiteral("syncAuto"), s.syncAuto},
            {QStringLiteral("syncDeviceName"), s.syncDeviceName},
            {QStringLiteral("syncUploadBooks"), s.syncUploadBooks},
            {QStringLiteral("syncDownloadAll"), s.syncDownloadAll},
            {QStringLiteral("syncMobileData"), s.syncMobileData},
            {QStringLiteral("geminiModel"), s.geminiModel.isEmpty() ? QString::fromLatin1(core::GeminiProvider::kDefaultModel) : s.geminiModel},
            {QStringLiteral("geminiWaitSec"), s.geminiWaitMs / 1000.0},
            {QStringLiteral("useDictionary"), s.useDictionary},
            {QStringLiteral("useOfflineTranslator"), s.useOfflineTranslator},
            {QStringLiteral("bookOffline"), bookOffline()},
            {QStringLiteral("practiceHighlights"), s.practiceHighlights},
            {QStringLiteral("practiceLookups"), s.practiceLookups},
            {QStringLiteral("defineInContext"), s.defineInContext},
            {QStringLiteral("practiceTyped"), s.practiceTyped},
            {QStringLiteral("tapSelectsWord"), s.tapSelectsWord},
            {QStringLiteral("askBookmarkOnClose"), s.askBookmarkOnClose},
            {QStringLiteral("lockPageWhilePracticing"), s.lockPageWhilePracticing},
            {QStringLiteral("lookupSheetPct"), s.lookupSheetPct},
            {QStringLiteral("cardSheetPct"), s.cardSheetPct},
            {QStringLiteral("lookSheetPct"), s.lookSheetPct},
            {QStringLiteral("practiceDockPct"), s.practiceDockPct},
            {QStringLiteral("practiceDockFull"), s.practiceDockFull},
            {QStringLiteral("practiceOnLeft"), s.practiceOnLeft},
            {QStringLiteral("statsRangeDays"), s.statsRangeDays},
            {QStringLiteral("statsLocked"), s.statsLocked},
            {QStringLiteral("translateEngine"), s.practiceTranslateEngine},
            {QStringLiteral("practiceSentenceFront"), s.practiceSentenceFront},
            {QStringLiteral("practicePassages"), s.practicePassages},
            {QStringLiteral("practiceDirections"), s.practiceDirections},
            {QStringLiteral("cardFlip"), s.cardFlip},
            {QStringLiteral("cardFlipMs"), s.cardFlipMs},
            {QStringLiteral("cardNext"), s.cardNext},
            {QStringLiteral("cardNextMs"), s.cardNextMs},
            {QStringLiteral("cardMotion"), s.cardMotion},
            {QStringLiteral("cardFont"), s.cardFont},
            {QStringLiteral("cardTextPct"), s.cardTextPct},
            {QStringLiteral("practiceBook"), m_practiceBook},
            {QStringLiteral("practiceStarredOnly"), m_practiceStarred},
            {QStringLiteral("wordSearch"), m_wordSearch},
            {QStringLiteral("wordBook"), m_wordBook},
            {QStringLiteral("wordListSort"), s.wordListSort},
            {QStringLiteral("speechRate"), s.speechRatePct},
            {QStringLiteral("speechVolume"), s.speechVolumePct},
            {QStringLiteral("readWordsAloud"), s.readWordsAloud},
            {QStringLiteral("readCardsAloud"), s.readCardsAloud},
            {QStringLiteral("practiceCardOrder"), s.practiceCardOrder},
            {QStringLiteral("practiceCardsFolded"), s.practiceCardsFolded},
            {QStringLiteral("useLmStudio"), s.useLmStudio},
            {QStringLiteral("translationOrder"), [&s, this] {
                 QStringList o = s.translationOrderOrDefault();
                 if (!m_offlineTranslator->hasProgram()) o.removeAll(QStringLiteral("translator"));   // a build without it
                 return o;
             }()},
            // The desktop's default (this computer) means nothing on a phone: shown empty.
            {QStringLiteral("lmStudioAddress"), lmStudioUsable() || !QUrl::fromUserInput(s.lmStudioAddress).host().contains(QLatin1String("localhost"))
                                                     ? s.lmStudioAddress : QString()},
            {QStringLiteral("lmStudioModel"), s.lmStudioModel},
            {QStringLiteral("lmStudioWaitSec"), s.lmStudioWaitMs / 1000.0}};
}

// ---------------------------------------------------------------- Audio (as on the desktop: Settings > Audio)

QString MobileApp::chosenVoice(const QString& language) const
{
    for (const QString& v : m_settings.speechVoices)
        if (v.section(QLatin1Char('='), 0, 0) == language) return v.section(QLatin1Char('='), 1);
    return {};
}

QVariantList MobileApp::voiceLanguages() const
{
    // Spanish and English (the app's two), and the open book's language.
    QStringList codes{QStringLiteral("es"), QStringLiteral("en")};
    const QString book = languageCode();
    if (!book.isEmpty() && !codes.contains(book)) codes.prepend(book);
    QVariantList out;
    for (const QString& c : codes) out << QVariantMap{{QStringLiteral("code"), c}, {QStringLiteral("name"), core::languages::displayName(c)}};
    return out;
}

QVariantList MobileApp::voicesFor(const QString& language)
{
    // {name, detail}: the voices this phone has for the language; first "the phone's choice".
    QVariantList out{QVariantMap{{QStringLiteral("name"), QString()}, {QStringLiteral("detail"), tr("The Phone's Choice")}}};
    // Read once, after the screen is up (the speech engine starts slowly, and a phone can have hundreds of voices).
    if (!m_voicesAsked) {
        m_voicesAsked = true;
        QTimer::singleShot(400, this, &MobileApp::readVoices);
    }
    const QLocale want(language);
    for (const VoiceInfo& v : std::as_const(m_voiceList))
        if (v.language == want.language()) {
            // A voice spoken by Google's servers ("…-network") says so: each word waits for the internet (the owner's
            // report of voices that lag, 2026-12-20); one on the phone ("…-local") doesn't.
            const bool online = v.name.contains(QLatin1String("network"), Qt::CaseInsensitive);
            out << QVariantMap{{QStringLiteral("name"), v.name},
                               {QStringLiteral("detail"), (online ? tr("%1 (%2, Online)") : QStringLiteral("%1 (%2)"))
                                                              .arg(v.name, QLocale::territoryToString(v.territory))}};
        }
    const QString chosen = chosenVoice(language);
    bool listed = chosen.isEmpty();
    for (const QVariant& v : out) listed = listed || v.toMap().value(QStringLiteral("name")).toString() == chosen;
    if (!listed) out << QVariantMap{{QStringLiteral("name"), chosen}, {QStringLiteral("detail"), chosen}};   // one that is gone
    return out;
}

void MobileApp::readVoices()
{
#ifdef HAVE_TEXT_TO_SPEECH
    startSpeechEngine();
    if (!m_speech) return;
    if (m_speech->state() != QTextToSpeech::Ready) {
        // The engine is still starting: once it's ready (or it failed: nothing to list).
        auto* once = new QObject(this);
        connect(m_speech, &QTextToSpeech::stateChanged, once, [this, once](QTextToSpeech::State s) {
            if (s == QTextToSpeech::Ready) {
                once->deleteLater();
                readVoices();
            } else if (s == QTextToSpeech::Error) {
                once->deleteLater();
            }
        });
        return;
    }
    m_voiceList.clear();
    for (const QVoice& v : m_speech->findVoices()) m_voiceList.append({v.name(), v.locale().language(), v.locale().territory()});
    ++m_voicesRevision;
    emit voicesChanged();
#endif
}

QString MobileApp::voiceFor(const QString& language) const { return chosenVoice(language); }

void MobileApp::setVoice(const QString& language, const QString& name)
{
    QStringList& list = m_settings.speechVoices;
    for (int i = int(list.size()) - 1; i >= 0; --i)
        if (list[i].section(QLatin1Char('='), 0, 0) == language) list.removeAt(i);
    if (!name.isEmpty()) list << language + QLatin1Char('=') + name;
    saveSettings();
    announce(&MobileApp::optionsChanged);
}

void MobileApp::testVoice(const QString& language)
{
    static const QHash<QString, QString> samples{{QStringLiteral("es"), QStringLiteral("Hola. Así suena esta voz.")},
                                                 {QStringLiteral("en"), QStringLiteral("Hello. This is how this voice sounds.")},
                                                 {QStringLiteral("fr"), QStringLiteral("Bonjour. Voici cette voix.")},
                                                 {QStringLiteral("de"), QStringLiteral("Hallo. So klingt diese Stimme.")},
                                                 {QStringLiteral("it"), QStringLiteral("Ciao. Così suona questa voce.")},
                                                 {QStringLiteral("pt"), QStringLiteral("Olá. Assim soa esta voz.")}};
    speak(samples.value(language, QStringLiteral("1, 2, 3")), language);
}

void MobileApp::setOption(const QString& key, const QVariant& value)
{
    Settings& s = m_settings;
    if (key == QLatin1String("useGemini")) s.useGemini = value.toBool();
    else if (key == QLatin1String("geminiExplainOnly")) s.geminiExplainOnly = value.toBool();
    else if (key == QLatin1String("syncAuto")) {
        s.syncAuto = value.toBool();
        announce(&MobileApp::syncChanged);
    } else if (key == QLatin1String("syncUploadBooks") || key == QLatin1String("syncDownloadAll") || key == QLatin1String("syncMobileData")) {
        const bool on = value.toBool();
        if (key == QLatin1String("syncUploadBooks")) s.syncUploadBooks = on;
        else if (key == QLatin1String("syncDownloadAll")) s.syncDownloadAll = on;
        else s.syncMobileData = on;
        if (m_bookFiles) {
            m_bookFiles->setUploads(s.syncUploadBooks);
            m_bookFiles->setDownloadAll(s.syncDownloadAll);
            if (key == QLatin1String("syncUploadBooks") && !on) m_bookFiles->cancel();
            if (m_sync && m_account && m_account->signedIn()) m_bookFiles->update(m_sync->lastListing());
        }
        announce(&MobileApp::syncChanged);
    } else if (key == QLatin1String("syncDeviceName")) {
        s.syncDeviceName = value.toString().trimmed();
        if (m_sync && !s.syncDeviceName.isEmpty()) m_sync->engine().setDevice(s.syncDeviceName, m_sync->engine().device().platform);
    }
    else if (key == QLatin1String("geminiModel")) {
        const QString v = value.toString().trimmed();
        s.geminiModel = v == QLatin1String(core::GeminiProvider::kDefaultModel) ? QString() : v;
    } else if (key == QLatin1String("geminiWaitSec")) s.geminiWaitMs = qBound(0, int(value.toDouble() * 1000 + 0.5), 30000);
    // Practice > Animations (as on the desktop): a page-turn style each, durations in steps of 0.05 s, one Motion.
    else if (key == QLatin1String("cardFlip") || key == QLatin1String("cardNext")) {
        const QString v = value.toString();
        if (!layout::turnStyles().contains(v)) return;
        (key == QLatin1String("cardFlip") ? s.cardFlip : s.cardNext) = v;
    } else if (key == QLatin1String("cardFlipMs") || key == QLatin1String("cardNextMs")) {
        const int ms = qBound(100, qRound(value.toDouble() / 50.0) * 50, 1000);
        (key == QLatin1String("cardFlipMs") ? s.cardFlipMs : s.cardNextMs) = ms;
    } else if (key == QLatin1String("cardMotion")) {
        if (!layout::turnMotions().contains(value.toString())) return;
        s.cardMotion = value.toString();
    } else if (key == QLatin1String("cardFont")) {
        s.cardFont = value.toString();
    } else if (key == QLatin1String("cardTextPct")) {
        s.cardTextPct = qBound(60, qRound(value.toDouble() / 10.0) * 10, 200);
    }
    else if (key == QLatin1String("useDictionary")) s.useDictionary = value.toBool();
    else if (key == QLatin1String("useOfflineTranslator")) s.useOfflineTranslator = value.toBool();
    else if (key == QLatin1String("bookOffline")) {
        if (!m_bookId) return;
        const QString id = QString::number(m_bookId);
        s.offlineBooks.removeAll(id);
        if (value.toBool()) s.offlineBooks << id;
    } else if (key == QLatin1String("wordSearch") || key == QLatin1String("wordBook")) {
        // The Word List's search and book: this session's only.
        if (key == QLatin1String("wordSearch")) m_wordSearch = value.toString();
        else m_wordBook = value.toInt();
        announce(&MobileApp::optionsChanged);
        announce(&MobileApp::wordsChanged);
        return;
    } else if (key == QLatin1String("wordListSort")) {
        static const QStringList keys{"recent", "newest", "oldest", "az", "za", "meaning", "meaning-za", "book", "book-reverse",
                                      "lookups", "lookups-least", "starred", "review", "review-latest", "recent-oldest"};
        if (!keys.contains(value.toString())) return;
        s.wordListSort = value.toString();
        saveSettings();
        announce(&MobileApp::optionsChanged);
        announce(&MobileApp::wordsChanged);
        return;
    } else if (key == QLatin1String("practiceBook") || key == QLatin1String("practiceStarredOnly")) {
        // This session's choice only, as on the desktop (not kept in the settings file).
        if (key == QLatin1String("practiceBook")) m_practiceBook = value.toInt();
        else m_practiceStarred = value.toBool();
        announce(&MobileApp::optionsChanged);
        announce(&MobileApp::practiceChanged);
        return;
    } else if (key == QLatin1String("practiceHighlights")) s.practiceHighlights = value.toBool();
    else if (key == QLatin1String("practiceLookups")) s.practiceLookups = value.toBool();
    else if (key == QLatin1String("defineInContext")) s.defineInContext = value.toBool();
    else if (key == QLatin1String("useLmStudio")) s.useLmStudio = value.toBool();
    else if (key == QLatin1String("translationOrder")) {
        s.translationOrder = value.toStringList();
        s.translationOrder = s.translationOrderOrDefault();
    }
    else if (key == QLatin1String("lmStudioAddress")) {
        QString a = value.toString().trimmed();
        if (!a.isEmpty() && !a.contains(QLatin1String("://"))) a.prepend(QStringLiteral("http://"));   // "192.168.1.20:1234"
        s.lmStudioAddress = a;
    } else if (key == QLatin1String("lmStudioModel")) s.lmStudioModel = value.toString().trimmed();
    else if (key == QLatin1String("lmStudioWaitSec")) s.lmStudioWaitMs = qBound(0, int(value.toDouble() * 1000 + 0.5), 30000);
    else if (key == QLatin1String("speechRate")) s.speechRatePct = qBound(-100, value.toInt(), 100);
    else if (key == QLatin1String("speechVolume")) s.speechVolumePct = qBound(0, value.toInt(), 100);
    else if (key == QLatin1String("readWordsAloud")) s.readWordsAloud = value.toBool();
    else if (key == QLatin1String("practiceTyped")) s.practiceTyped = value.toBool();
    else if (key == QLatin1String("tapSelectsWord")) s.tapSelectsWord = value.toBool();
    else if (key == QLatin1String("askBookmarkOnClose")) s.askBookmarkOnClose = value.toBool();
    else if (key == QLatin1String("lockPageWhilePracticing")) s.lockPageWhilePracticing = value.toBool();
    else if (key == QLatin1String("lookupSheetPct")) s.lookupSheetPct = value.toInt() <= 0 ? 0 : qBound(20, value.toInt(), 92);
    else if (key == QLatin1String("lookSheetPct")) s.lookSheetPct = value.toInt() <= 0 ? 0 : qBound(20, value.toInt(), 92);
    else if (key == QLatin1String("cardSheetPct")) s.cardSheetPct = value.toInt() <= 0 ? 0 : qBound(20, value.toInt(), 92);
    else if (key == QLatin1String("practiceDockPct")) s.practiceDockPct = qBound(20, value.toInt(), 85);
    else if (key == QLatin1String("practiceDockFull")) s.practiceDockFull = value.toBool();
    else if (key == QLatin1String("practiceOnLeft")) s.practiceOnLeft = value.toBool();
    else if (key == QLatin1String("statsRangeDays")) s.statsRangeDays = qMax(0, value.toInt());
    else if (key == QLatin1String("statsLocked")) s.statsLocked = value.toBool();
    else if (key == QLatin1String("translateEngine")) s.practiceTranslateEngine = value.toString();
    else if (key == QLatin1String("practiceSentenceFront")) s.practiceSentenceFront = value.toBool();
    else if (key == QLatin1String("practicePassages")) s.practicePassages = value.toBool();
    else if (key == QLatin1String("practiceDirections")) {
        QStringList d = value.toStringList();
        d.removeAll(QString());
        s.practiceDirections = d.isEmpty() ? QStringList{QStringLiteral("recognize")} : d;
    } else if (key == QLatin1String("readCardsAloud")) s.readCardsAloud = value.toBool();
    else if (key == QLatin1String("practiceCardOrder") || key == QLatin1String("practiceCardsFolded")) {
        // Practice's sections: their order as dragged, and the ones folded.
        QStringList ids;
        for (const QString& id : value.toStringList())
            if (QStringList{"what", "cards", "advanced"}.contains(id) && !ids.contains(id)) ids << id;
        (key == QLatin1String("practiceCardOrder") ? s.practiceCardOrder : s.practiceCardsFolded) = ids;
    } else return;
    saveSettings();
    applyTranslationSettings();
    announce(&MobileApp::optionsChanged);
    announce(&MobileApp::practiceChanged);
}

void MobileApp::applyTranslationSettings()
{
    m_gemini->setEnabled(m_settings.useGemini);
    m_gemini->setExplainOnly(m_settings.geminiExplainOnly);
    m_gemini->setModel(m_settings.geminiModel);
    m_speak->setGemini(m_gemini->key(), m_settings.geminiModel, m_settings.useGemini);
    m_translator->setWait(m_gemini->name(), qMax(0, m_settings.geminiWaitMs));
    for (core::OfflineDictionary* d : {m_dictionary, m_dictionaryEnEs, m_dictionaryEn, m_definitionsEs}) d->setEnabled(m_settings.useDictionary);
    m_offlineTranslator->setEnabled(m_settings.useOfflineTranslator);
    // LM Studio: only at another computer's address (this phone isn't running it; the desktop's default is
    // localhost, which a settings file may carry).
    m_lmStudio->setEnabled(lmStudioUsable());
    m_lmStudio->setAddress(m_settings.lmStudioAddress);
    m_lmStudio->setModel(m_settings.lmStudioModel);
    m_translator->setWait(m_lmStudio->name(), qMax(0, m_settings.lmStudioWaitMs));
    // The order chosen in Settings › Translation Order; the Word List last whatever the order (its meaning was right
    // for another sentence: the owner's rule, 2026-11-27).
    std::vector<core::TranslationProvider*> order;
    for (const QString& k : m_settings.translationOrderOrDefault()) {
        if (k == QLatin1String("gemini")) order.push_back(m_gemini);
        else if (k == QLatin1String("lmstudio")) order.push_back(m_lmStudio);
        else if (k == QLatin1String("translator")) order.push_back(m_offlineTranslator);
        else if (k == QLatin1String("dictionary"))
            for (core::OfflineDictionary* d : {m_dictionary, m_dictionaryEnEs, m_dictionaryEn}) order.push_back(d);
    }
    order.push_back(m_savedWords);
    m_translator->setProviders(order);
    m_translator->clearPauses();
}

bool MobileApp::lmStudioUsable() const
{
    if (!m_settings.useLmStudio) return false;
    const QUrl url = QUrl::fromUserInput(m_settings.lmStudioAddress.trimmed());
    const QString host = url.host().toLower();
    if (m_lmStudioLocalForTests) return url.isValid() && !host.isEmpty();
    return url.isValid() && !host.isEmpty() && host != QLatin1String("localhost") && !host.startsWith(QLatin1String("127."));
}

void MobileApp::checkLmStudio(const QString& address)
{
    // As the desktop's Check: is LM Studio's server there, and which models has it (none is loaded by this).
    const QString a = address.trimmed();
    if (!a.isEmpty()) setOption(QStringLiteral("lmStudioAddress"), a);
    if (!lmStudioUsable() && m_settings.useLmStudio) {
        emit lmStudioChecked(tr("Type the address of the computer running LM Studio, such as http://192.168.1.20:1234."), {});
        return;
    }
    m_lmStudio->setAddress(m_settings.lmStudioAddress);
    QPointer<MobileApp> self(this);
    m_lmStudio->listModels([self](const QList<core::LmStudioProvider::Model>& models, core::TranslationFailure f) {
        if (!self) return;
        if (f != core::TranslationFailure::None) {
            emit self->lmStudioChecked(tr("Not running at %1. On the computer, start LM Studio's server with Serve on Local Network on.")
                                           .arg(self->m_lmStudio->address()), {});
            return;
        }
        QVariantList list{QVariantMap{{QStringLiteral("id"), QString()}, {QStringLiteral("label"), tr("The Model Loaded in LM Studio")}}};
        QStringList loaded;
        for (const auto& m : models) {
            list << QVariantMap{{QStringLiteral("id"), m.id}, {QStringLiteral("label"), m.loaded ? tr("%1 (loaded)").arg(m.id) : m.id}};
            if (m.loaded) loaded << m.id;
        }
        QString text = loaded.isEmpty() ? tr("Running, %1 available, none loaded.").arg(models.size())
                                        : tr("Running, %1 available; loaded: %2.").arg(models.size()).arg(loaded.join(QStringLiteral(", ")));
        if (models.isEmpty()) text = tr("Running, but LM Studio has no language models. Download one in LM Studio.");
        else if (self->m_settings.lmStudioModel.isEmpty() && loaded.isEmpty()) text += QLatin1Char(' ') + tr("Choose a model above, or load one in LM Studio.");
        emit self->lmStudioChecked(text, list);
    });
}

void MobileApp::testGemini()
{
    // One word looked up with the key saved (uses one of today's free lookups), as the desktop's Test.
    if (!m_gemini->hasKey()) {
        emit geminiTested(tr("Save a key first."));
        return;
    }
    core::TranslationRequest r;
    r.text = QStringLiteral("casa");
    r.from = QStringLiteral("es");
    QElapsedTimer* t = new QElapsedTimer;
    t->start();
    QPointer<MobileApp> self(this);
    const bool wasEnabled = m_settings.useGemini;
    m_gemini->setEnabled(true);
    m_gemini->translate(r, [self, t, wasEnabled](const core::TranslationResult& res, core::TranslationFailure f, const QString&) {
        const qint64 ms = t->elapsed();
        delete t;
        if (!self) return;
        self->m_gemini->setEnabled(wasEnabled && self->m_settings.useGemini);
        if (f == core::TranslationFailure::None && !res.translation.isEmpty())
            emit self->geminiTested(tr("Working: “casa” is “%1” (%2 s).").arg(res.translation, QLocale().toString(ms / 1000.0, 'f', 1)));
        else
            emit self->geminiTested(core::failureText(f == core::TranslationFailure::None ? core::TranslationFailure::Failed : f));
    });
}

void MobileApp::setTextSize(int pct)
{
    pct = qBound(60, pct, 250);
    if (pct == textSize()) return;
    setLook(QStringLiteral("text_size_pct"), pct);
}

void MobileApp::setMargins(int px)
{
    px = qBound(0, px, 80);
    if (px == margins()) return;
    setLook(QStringLiteral("margin_px"), px);
}

// ---------------------------------------------------------------- text and layout

namespace {
QString langScopeOf(const QString& code) { return code.isEmpty() ? QString() : QStringLiteral("lang:") + code; }
QString bookScopeOf(int id) { return id > 0 ? QStringLiteral("book:%1").arg(id) : QString(); }
}  // namespace

Appearance MobileApp::appearance() const
{
    Appearance a = m_settings.look;
    const core::Book* book = m_engine->book();
    if (!m_library || !m_bookId || !book) return a;
    if (book->metadata.pictures) {
        // Comics and scanned pages: the picture as large as the screen allows, one page at a time (as on the
        // desktop).
        a.marginPx = 8;
        a.pageWidthEm = 80;
        a.columns = QStringLiteral("one");
    } else if (const QString lang = langScopeOf(languageCode()); !lang.isEmpty()) {
        a.merge(m_library->appearanceLayer(lang));
    }
    a.merge(m_library->appearanceLayer(bookScopeOf(m_bookId)));
    return a;
}

QVariantMap MobileApp::look() const
{
    const Appearance a = appearance();
    QVariantMap m = a.toJson().toVariantMap();
    const QString lang = m_bookId ? langScopeOf(languageCode()) : QString();
    QString scope = m_lookScope;
    if ((scope == QLatin1String("language") && lang.isEmpty()) || (scope == QLatin1String("book") && !m_bookId)) scope = QStringLiteral("all");
    m.insert(QStringLiteral("scope"), scope);
    const QString code = m_bookId ? languageCode() : QString();
    m.insert(QStringLiteral("languageName"), code.isEmpty() || QLocale(code).language() == QLocale::C ? QString() : core::languages::displayName(code));
    m.insert(QStringLiteral("languageOwn"), m_library && !lang.isEmpty() && !m_library->appearanceLayer(lang).isEmpty());
    m.insert(QStringLiteral("bookOwn"), m_library && m_bookId && !m_library->appearanceLayer(bookScopeOf(m_bookId)).isEmpty());
    m.insert(QStringLiteral("pageTurn"), m_settings.pageTurn);
    m.insert(QStringLiteral("pageTurnMs"), m_settings.pageTurnMs);
    m.insert(QStringLiteral("pageTurnMotion"), m_settings.pageTurnMotion);
    return m;
}

void MobileApp::setLookScope(const QString& scope)
{
    if (scope != QLatin1String("all") && scope != QLatin1String("language") && scope != QLatin1String("book")) return;
    if (m_lookScope == scope) return;
    m_lookScope = scope;
    emit lookChanged();
}

void MobileApp::setLook(const QString& key, const QVariant& value)
{
    if (!Appearance::keys().contains(key)) return;
    const QJsonValue v = QJsonValue::fromVariant(value);
    const QString lang = m_bookId ? langScopeOf(languageCode()) : QString();
    const QString book = bookScopeOf(m_bookId);
    auto setIn = [&](const QString& scope, bool set) {
        if (scope.isEmpty() || !m_library) return;
        QJsonObject layer = m_library->appearanceLayer(scope);
        if (set) layer[key] = v;
        else layer.remove(key);
        m_library->setAppearanceLayer(scope, layer);
    };
    const QString scope = look().value(QStringLiteral("scope")).toString();
    if (scope == QLatin1String("book")) {
        setIn(book, true);
    } else if (scope == QLatin1String("language")) {
        setIn(lang, true);
        setIn(book, false);
    } else {
        // All Books, and taken out of this book's and this language's own settings so it shows (as on the desktop).
        QJsonObject o = m_settings.look.toJson();
        o[key] = v;
        m_settings.look.merge(o);
        setIn(lang, false);
        setIn(book, false);
        saveSettings();
    }
    emit lookChanged();
}

void MobileApp::resetLook(const QString& scope)
{
    if (!m_library || !m_bookId) return;
    if (scope == QLatin1String("book")) m_library->setAppearanceLayer(bookScopeOf(m_bookId), {});
    else if (scope == QLatin1String("language") && !languageCode().isEmpty()) m_library->setAppearanceLayer(langScopeOf(languageCode()), {});
    else return;
    emit lookChanged();
}

void MobileApp::setPageTurn(const QString& style, int ms, const QString& motion)
{
    if (!layout::turnStyles().contains(style) || !layout::turnMotions().contains(motion)) return;
    m_settings.pageTurn = style;
    m_settings.pageTurnMs = qBound(100, ms, 1000);
    m_settings.pageTurnMotion = motion;
    saveSettings();
    emit lookChanged();
}

QVariantList MobileApp::fonts() const
{
    QVariantList out{QVariantMap{{QStringLiteral("key"), QString()}, {QStringLiteral("name"), tr("Book's Fonts")}}};
    QStringList names = Appearance::bundledFonts();
    // The phone's own fonts, but not the dozens of one-script Noto fonts (Noto Sans Bengali …) nor symbol fonts.
    static const QRegularExpression oneScript(QStringLiteral("^Noto (Sans|Serif|Naskh|Kufi|Nastaliq|Rashi)( \\w+)+$|Emoji|Symbol|Icons|Dings|Marlett|MT Extra"));
    QStringList system;
    for (const QString& f : QFontDatabase::families())
        if (!f.startsWith(QLatin1Char('@')) && !QFontDatabase::isPrivateFamily(f) && !names.contains(f) && !oneScript.match(f).hasMatch()) system << f;
    system.sort(Qt::CaseInsensitive);
    for (const QString& f : names + system) out << QVariantMap{{QStringLiteral("key"), f}, {QStringLiteral("name"), f}};
    // A font chosen before that this phone doesn't have any more: still listed, so the choice shows.
    const QString chosen = appearance().font;
    if (!chosen.isEmpty() && !names.contains(chosen) && !system.contains(chosen))
        out << QVariantMap{{QStringLiteral("key"), chosen}, {QStringLiteral("name"), chosen}};
    return out;
}

QVariantList MobileApp::pageTurnStyles() const
{
    // The desktop's styles and their descriptions.
    const QList<std::array<QString, 3>> styles{
        {QStringLiteral("none"), tr("None"), tr("The new page at once.")},
        {QStringLiteral("slide"), tr("Slide"), tr("The new page pushes the old one aside.")},
        {QStringLiteral("cover"), tr("Cover"), tr("The new page slides in over the old one.")},
        {QStringLiteral("fade"), tr("Fade"), tr("The old page fades into the new one.")},
        {QStringLiteral("curl"), tr("Page Curl"), tr("The page folds back like paper.")},
        {QStringLiteral("uncover"), tr("Uncover"), tr("The old page slides away, showing the new one under it.")},
        {QStringLiteral("flip"), tr("Hardcover Flip"), tr("The page swings over on its spine, like a stiff page in a hardcover book.")},
        {QStringLiteral("card"), tr("Card Flip"), tr("The page turns over like a card, the new page on its back.")}};
    QVariantList out;
    for (const auto& s : styles)
        out << QVariantMap{{QStringLiteral("key"), s[0]}, {QStringLiteral("name"), s[1]}, {QStringLiteral("about"), s[2]}};
    return out;
}

QVariantList MobileApp::pageTurnMotions() const
{
    const QList<std::pair<QString, QString>> motions{
        {QStringLiteral("smooth"), tr("Smooth (Fast, Then Slowing)")},
        {QStringLiteral("even"), tr("Even")},
        {QStringLiteral("gentle"), tr("Gentle (Slow Start and End)")},
        {QStringLiteral("soft"), tr("Soft (Slowing a Little)")},
        {QStringLiteral("quick"), tr("Quick (Very Fast, Long Slow Finish)")},
        {QStringLiteral("snappy"), tr("Snappy (Fast, Sudden Stop)")},
        {QStringLiteral("rounded"), tr("Rounded (Fast, Round Finish)")},
        {QStringLiteral("speeding"), tr("Speeding Up")},
        {QStringLiteral("ease"), tr("Ease In and Out")},
        {QStringLiteral("strong"), tr("Strong (Slow, Fast, Slow)")},
        {QStringLiteral("overshoot"), tr("Overshoot (Goes Past, Settles Back)")},
        {QStringLiteral("windup"), tr("Wind-Up (Pulls Back First)")},
        {QStringLiteral("springy"), tr("Springy (Wobbles Into Place)")},
        {QStringLiteral("bounce"), tr("Bounce (Bounces Into Place)")}};
    QVariantList out;
    for (const auto& [key, name] : motions) out << QVariantMap{{QStringLiteral("key"), key}, {QStringLiteral("name"), name}};
    return out;
}

void MobileApp::setTheme(const QString& key)
{
    if (key == m_settings.theme || !isThemeKey(key)) return;
    m_settings.theme = key;
    saveSettings();
    android_system::setLightSystemBars(!pageColors().dark);
    emit lookChanged();
}

MobileApp::Colors MobileApp::pageColors() const { return themeColors(m_settings.theme); }

QVariantMap MobileApp::colors() const
{
    const Colors c = pageColors();
    return {{QStringLiteral("bg"), c.bg}, {QStringLiteral("fg"), c.fg}, {QStringLiteral("muted"), c.muted},
            {QStringLiteral("accent"), c.accent}, {QStringLiteral("line"), c.line}, {QStringLiteral("surface"), c.surface},
            {QStringLiteral("pop"), c.pop}, {QStringLiteral("dark"), c.dark}};
}

bool MobileApp::hasGeminiKey() const { return m_gemini->hasKey(); }
bool MobileApp::keyStoreAvailable() const { return core::secrets::available(); }

QString MobileApp::saveGeminiKey(const QString& key)
{
    const QString k = key.trimmed();
    if (k.isEmpty()) return tr("Paste the key first.");
    if (k.size() < 20 || k.contains(QLatin1Char(' '))) return tr("That doesn't look like a Gemini API key.");
    QString err;
    const bool ok = core::secrets::write(kGeminiKey, k, &err);
    m_gemini->setKey(k);   // in use now even when the store refused it (then until the app closes)
    m_speak->setGemini(k, m_settings.geminiModel, m_settings.useGemini);
    emit translationChanged();
    return ok ? QString() : tr("The key works until the app closes; it couldn't be kept: %1").arg(err);
}

void MobileApp::removeGeminiKey()
{
    core::secrets::remove(kGeminiKey);
    m_gemini->setKey(QString());
    m_speak->setGemini(QString(), m_settings.geminiModel, m_settings.useGemini);
    emit translationChanged();
}

bool MobileApp::dictionaryInstalled() const { return translatingDictionary()->info().ok; }

QString MobileApp::dictionaryTitle(const QString& key) const
{
    for (const DictionaryKind& k : kDictionaries) {
        if (key != QLatin1String(k.key)) continue;
        const QString from = QLatin1String(k.from), to = QLatin1String(k.to);
        if (from == to) return tr("%1 Definitions").arg(core::languages::displayName(from));
        return tr("%1 → %2").arg(core::languages::displayTitle(from), core::languages::displayTitle(to));
    }
    return {};
}

QString MobileApp::dictionaryStatus() const
{
    const QString key = dictionaryKeys().first();
    const core::OfflineDictionary* d = translatingDictionary();
    if (d->info().ok) return tr("%1: %2 words.").arg(dictionaryTitle(key), QLocale().toString(d->info().entries));
    return tr("%1: not installed (%2 MB download).").arg(dictionaryTitle(key)).arg((sourceFor(key).size + 500000) / 1000000);
}

void MobileApp::downloadDictionary(const QString& key)
{
    core::OfflineDictionary* dict = dictionaryFor(key);
    if (!dict) return;
    core::DictionaryDownload*& d = m_downloads[key];
    if (d && d->isRunning()) return;
    if (!d) {
        d = new core::DictionaryDownload(this);
        connect(d, &core::DictionaryDownload::progress, this, [this, key](qint64 got, qint64 total) {
            m_progressByKey[key] = total > 0 ? double(got) / double(total) : 0;
            if (key == QLatin1String("es")) m_downloadProgress = m_progressByKey[key];
            announce(&MobileApp::downloadChanged);
        });
        connect(d, &core::DictionaryDownload::finished, this, [this, key](const QString& file, const QString& error) {
            m_progressByKey.remove(key);
            if (key == QLatin1String("es")) m_downloadProgress = -1;
            announce(&MobileApp::downloadChanged);
            if (!error.isEmpty()) {
                QFile::remove(file);
                setMessage(error);
                return;
            }
            const core::DictionaryInfo info = core::OfflineDictionary::inspect(file);
            if (!info.ok || keyOf(info) != key) {
                QFile::remove(file);
                setMessage(tr("The downloaded dictionary can't be used."));
                return;
            }
            core::OfflineDictionary* target = dictionaryFor(key);
            target->close();
            QFile::remove(dictionaryFile(key));
            QFile::rename(file, dictionaryFile(key));
            target->open(dictionaryFile(key));
            setMessage(tr("The dictionary is installed."));
            emit translationChanged();
            announce(&MobileApp::downloadChanged);
        });
    }
    QDir().mkpath(QFileInfo(dictionaryFile(key)).absolutePath());
    m_progressByKey[key] = 0;
    if (key == QLatin1String("es")) m_downloadProgress = 0;
    announce(&MobileApp::downloadChanged);
    d->start(sourceFor(key), dictionaryFile(key) + QStringLiteral(".download"));
}

void MobileApp::cancelDownload(const QString& key)
{
    for (auto it = m_downloads.begin(); it != m_downloads.end(); ++it)
        if ((key.isEmpty() || it.key() == key) && it.value()) it.value()->cancel();
}

void MobileApp::removeDictionary(const QString& key)
{
    core::OfflineDictionary* d = dictionaryFor(key);
    if (!d) return;
    d->close();
    QFile::remove(dictionaryFile(key));   // the app's own copy
    emit translationChanged();
    announce(&MobileApp::downloadChanged);
}

QVariantList MobileApp::dictionaries() const
{
    QVariantList out;
    for (const QString& key : dictionaryKeys()) {
        const core::OfflineDictionary* d = dictionaryFor(key);
        const QString title = dictionaryTitle(key);
        const QString about = key == QLatin1String("es") || key == QLatin1String("en-es") ? tr("Single words at once, with no internet (Wiktionary).")
                            : key == QLatin1String("en") ? tr("For English books (Open English WordNet).")
                                                         : tr("For the Dictionary card in Spanish books (Spanish Wiktionary).");
        const bool installed = d && d->info().ok;
        const core::DictionaryDownload* dl = m_downloads.value(key);
        const qint64 size = sourceFor(key).size;
        QVariantMap m;
        m[QStringLiteral("key")] = key;
        m[QStringLiteral("title")] = title;
        m[QStringLiteral("about")] = about;
        m[QStringLiteral("installed")] = installed;
        m[QStringLiteral("downloading")] = dl && dl->isRunning();
        m[QStringLiteral("progress")] = m_progressByKey.value(key, -1);
        m[QStringLiteral("sizeMb")] = int((size + 500000) / 1000000);
        m[QStringLiteral("status")] = installed ? tr("%1 words.").arg(QLocale().toString(d->info().entries)) : tr("Not installed.");
        out << m;
    }
    return out;
}

void MobileApp::downloadTranslatorModel(const QString& pair)
{
    m_modelProgress = 0;
    setMessage({});
    m_offlineTranslator->downloadModel(pair);
    announce(&MobileApp::downloadChanged);
}

void MobileApp::cancelTranslatorModel() { m_offlineTranslator->cancelModelDownload(); }

void MobileApp::removeTranslatorModel(const QString& pair)
{
    m_offlineTranslator->removeModel(pair);
    announce(&MobileApp::downloadChanged);
    announce(&MobileApp::optionsChanged);
}

QVariantList MobileApp::translatorModels() const { return once(m_translatorModelsOnce, [this] { return translatorModelsNow(); }); }

QVariantList MobileApp::translatorModelsNow() const
{
    QVariantList out;
    if (!m_offlineTranslator->hasProgram()) return out;
    // Into the reader's language first.
    QStringList pairs{QStringLiteral("es-en"), QStringLiteral("en-es")};
    if (core::languages::readerLanguage() == QLatin1String("es")) pairs.move(0, 1);
    const QString busy = m_offlineTranslator->downloadingModel();
    for (const QString& p : std::as_const(pairs)) {
        const QStringList two = p.split(QLatin1Char('-'));
        const bool installed = m_offlineTranslator->hasPair(two[0], two[1]);
        out << QVariantMap{{QStringLiteral("key"), p},
                           {QStringLiteral("title"), tr("%1 → %2").arg(core::languages::displayTitle(two[0]), core::languages::displayTitle(two[1]))},
                           {QStringLiteral("installed"), installed},
                           {QStringLiteral("status"), installed ? tr("Installed.") : tr("Not installed.")},
                           {QStringLiteral("downloading"), busy == p},
                           {QStringLiteral("waits"), !busy.isEmpty() && busy != p},   // one at a time
                           {QStringLiteral("progress"), busy == p ? m_modelProgress : -1.0},
                           {QStringLiteral("sizeMb"), int((m_offlineTranslator->modelSource(p).size + 500000) / 1000000)}};
    }
    return out;
}

QVariantList MobileApp::themes() const
{
    QVariantList out;
    for (const ThemeDef& d : themeTable()) {
        const Theme t = Theme::fromDef(d);
        out << QVariantMap{{QStringLiteral("key"), t.key}, {QStringLiteral("name"), t.name}, {QStringLiteral("group"), t.group},
                           {QStringLiteral("bg"), t.bg}, {QStringLiteral("fg"), t.fg}, {QStringLiteral("accent"), t.accent}};
    }
    return out;
}

// ---------------------------------------------------------------- the Dictionary card

bool MobileApp::showDictionary(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !page->hasSelection()) return false;
    m_cardTrail.clear();   // a word from the page: a new trail of words looked up in the cards
    if (!showDictionaryFor(page->selectedText(), languageCode())) return false;
    // Translate With from the card: the dictionary's meaning is the answer it has now.
    const core::TranslationRequest r = requestFor(page);
    const QString dictionary = core::OfflineDictionary::providerName();
    if (const core::TranslationResult meaning = m_translator->offlineMeaning(r.text, r.from); !meaning.isEmpty()) {
        QVariantMap m{{QStringLiteral("text"), r.text}, {QStringLiteral("isWord"), r.isWord()}, {QStringLiteral("loading"), false}};
        showAnswer(m, meaning);
        m_shownEngine = dictionary;
        m_answers.insert(dictionary, m);
    }
    m_card[QStringLiteral("fromPage")] = true;
    m_card[QStringLiteral("engines")] = enginesToChoose(dictionary);
    emit cardChanged();
    readWordAloud(page->selectedText());
    return true;
}

bool MobileApp::readWordAloud(const QString& text)
{
    // Settings › Audio › Read Words Aloud When Translated (on at first, as on the desktop): a word, or up to four, read
    // aloud in the book's language as it is looked up. A passage isn't.
    if (!m_settings.readWordsAloud || !m_bookId) return false;
    const QString t = text.simplified();
    const int words = int(t.split(QLatin1Char(' '), Qt::SkipEmptyParts).size());
    bool letters = false;
    for (const QChar c : t) letters = letters || c.isLetter();
    if (words < 1 || words > 4 || !letters) return false;
    speak(t, languageCode());
    return true;
}

bool MobileApp::lookUpInCard(const QString& word, int sideIndex)
{
    // A word of the card's own text, tapped (the owner's request, 2026-12-15: looking up a word of a Spanish definition
    // "because I used the spanish dictionary to lookup a word but didn't know a word in the definition"): its card, in
    // the language of the side it was on. The card shown before is kept for Back.
    const QString w = word.trimmed();
    const QVariantList sides = m_card.value(QStringLiteral("sides")).toList();
    if (w.isEmpty() || sideIndex < 0 || sideIndex >= int(sides.size())) return false;
    const QString language = sides[sideIndex].toMap().value(QStringLiteral("language")).toString();
    const QVariantMap before = m_card;
    if (!showDictionaryFor(w, language.isEmpty() ? languageCode() : language)) {
        setMessage(tr("No dictionary here has “%1”.").arg(w));
        return false;
    }
    m_cardTrail << before;
    m_card[QStringLiteral("back")] = before.value(QStringLiteral("word")).toString();
    emit cardChanged();
    return true;
}

bool MobileApp::lookUpInEntry(const QString& word, const QString& language)
{
    const QString w = word.trimmed();
    if (w.isEmpty()) return false;
    m_cardTrail.clear();
    if (showDictionaryFor(w, language.isEmpty() ? languageCode() : language)) return true;
    setMessage(tr("No dictionary here has “%1”.").arg(w));
    return false;
}

QString MobileApp::wordAround(const QString& text, int position) const
{
    const int n = int(text.size());
    if (position < 0 || position > n) return {};
    auto inWord = [&](int i) { return i >= 0 && i < n && (text[i].isLetterOrNumber() || text[i].isMark()); };
    int at = position;
    if (!inWord(at) && inWord(at - 1)) --at;   // a tap just after the word's last letter
    if (!inWord(at)) return {};
    int s = at, e = at + 1;
    auto joiner = [&](int i) { return i > 0 && i + 1 < n && (text[i] == QLatin1Char('\'') || text[i] == QChar(0x2019) || text[i] == QLatin1Char('-')) &&
                                      inWord(i - 1) && inWord(i + 1); };
    while (s > 0 && (inWord(s - 1) || joiner(s - 1))) --s;
    while (e < n && (inWord(e) || joiner(e))) ++e;
    QString w = text.mid(s, e - s);
    bool letter = false;
    for (const QChar c : w) letter = letter || c.isLetter();
    return letter ? w : QString();
}

void MobileApp::cardBack()
{
    if (m_cardTrail.isEmpty()) return;
    m_card = m_cardTrail.takeLast().toMap();
    if (!m_cardTrail.isEmpty()) m_card[QStringLiteral("back")] = m_cardTrail.last().toMap().value(QStringLiteral("word")).toString();
    else m_card.remove(QStringLiteral("back"));
    emit cardChanged();
}

QList<core::OfflineDictionary*> MobileApp::allDictionaries() const
{
    return {m_definitionsEs, m_dictionaryEn, m_dictionary, m_dictionaryEnEs};
}

QVariantMap MobileApp::cardSide(const core::DictionaryCard& card, const QString& title, const QString& source, const QUrl& url,
                                bool offer, const QString& language) const
{
    const Colors c = pageColors();
    return {{QStringLiteral("title"), title.toUpper()},
            {QStringLiteral("html"), core::dictionaryCardHtml(card, c.fg, c.muted, c.line)},
            {QStringLiteral("source"), source},
            {QStringLiteral("url"), url.toString(QUrl::FullyEncoded)},
            {QStringLiteral("offer"), offer},
            {QStringLiteral("language"), language},
            {QStringLiteral("word"), card.headwords.first().word}};
}

QVariantMap MobileApp::missingSide(const QString& book, const QString& word) const
{
    // The book's language's definitions, when none has the word: Spanish ones for a Spanish book, English ones for an
    // English book.
    const QString key = book == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("es-es");
    const bool known = book == QLatin1String("es") || book == QLatin1String("en");
    const bool installed = known && dictionaryFor(key)->info().ok;
    return {{QStringLiteral("title"), dictionaryTitle(key).toUpper()},
            {QStringLiteral("html"), QStringLiteral("<p>%1</p>").arg((installed ? tr("These definitions don't have this word.")
                                                                               : tr("These definitions aren't installed.")).toHtmlEscaped())},
            {QStringLiteral("missing"), true},
            {QStringLiteral("offer"), !installed && known},
            {QStringLiteral("offerKey"), key},
            {QStringLiteral("language"), book},
            {QStringLiteral("word"), word}};
}

QVariantList MobileApp::wordEntry(const core::TranslationResult& r) const
{
    // A word's answer as the desktop's card (ReaderView::showWordCard): the side in the reader's language first (the
    // dictionary's own entry when it answered, else the engine's card, else one made from its meanings), then the
    // book's (Flip).
    const QString book = languageCode(), mine = core::languages::readerLanguage();
    const QString source = r.provider.isEmpty() ? QString() : tr("Source: %1").arg(r.provider);
    QVariantList sides;
    QString word;
    if (r.provider == core::OfflineDictionary::providerName()) {
        const core::FoundCard t = core::findDictionaryCard(allDictionaries(), r.text, book,
                                                           book == mine ? core::DictionaryKind::Definitions : core::DictionaryKind::Translating);
        if (t.found()) {
            sides << cardSide(t.card, t.title, t.source, t.fullDefinition, false, mine);
            word = t.card.headwords.first().word;
        }
    }
    if (sides.isEmpty()) {
        const core::DictionaryCard c = r.card.isEmpty() ? core::cardFromResult(r, false, book) : r.card;
        if (c.isEmpty()) return {};
        const QString title = book == mine ? tr("%1 Dictionary").arg(core::languages::displayName(book))
                                           : tr("%1–%2 Dictionary").arg(core::languages::displayName(book), core::languages::displayName(mine));
        sides << cardSide(c, title, source, core::wiktionaryEntry(c, mine, book), false, mine);
        word = c.headwords.first().word;
    }
    if (book == mine) return sides;
    const core::DictionaryCard made = r.bookCard.isEmpty() ? core::cardFromResult(r, true, book) : r.bookCard;
    if (const core::FoundCard d = r.bookCard.isEmpty() ? core::findDictionaryCard(allDictionaries(), r.text, book, core::DictionaryKind::Definitions)
                                                       : core::FoundCard();
        d.found())
        sides << cardSide(d.card, d.title, d.source, d.fullDefinition, false, book);
    else if (!made.isEmpty())
        sides << cardSide(made, core::bookDictionaryTitle(book), source, core::wiktionaryEntry(made, book, book), false, book);
    else
        sides << missingSide(book, word);
    return sides;
}

bool MobileApp::showDictionaryFor(const QString& text, const QString& book)
{
    const QList<core::OfflineDictionary*> all = allDictionaries();
    const core::FoundCard f = core::findDictionaryCard(all, text, book);
    if (!f.found()) return false;
    auto side = [&](const core::FoundCard& card) {
        // What the side is written in: a translating dictionary's other language, else the word's own.
        const QString language = card.dictionary && !card.dictionary->info().target.isEmpty() && card.dictionary->info().target != book
                                     ? card.dictionary->info().target
                                     : book;
        return cardSide(card.card, card.title, card.source, card.fullDefinition, card.offerDefinitions, language);
    };
    // A book in another language: two sides, as on the desktop: the book's language first (its dictionary of
    // definitions, or why there is none), then the reader's (Flip turns the card over).
    QVariantList sides;
    const core::FoundCard defs = core::findDictionaryCard(all, text, book, core::DictionaryKind::Definitions);
    const core::FoundCard trans = core::findDictionaryCard(all, text, book, core::DictionaryKind::Translating);
    if (trans.found() && trans.dictionary->info().target != book) {
        sides << (defs.found() ? side(defs) : missingSide(book, trans.card.headwords.first().word));
        sides << side(trans);
    } else {
        sides << side(f);
    }
    m_card = sides.first().toMap();
    m_card[QStringLiteral("found")] = true;
    m_card[QStringLiteral("sides")] = sides;
    m_card[QStringLiteral("side")] = 0;
    emit cardChanged();
    return true;
}

void MobileApp::flipCard()
{
    const QVariantList sides = m_card.value(QStringLiteral("sides")).toList();
    if (sides.size() < 2) return;
    const int next = 1 - m_card.value(QStringLiteral("side")).toInt();
    QVariantMap m = sides[next].toMap();
    m[QStringLiteral("found")] = true;
    m[QStringLiteral("sides")] = sides;
    m[QStringLiteral("side")] = next;
    for (const QString& kept : {QStringLiteral("back"), QStringLiteral("engines"), QStringLiteral("fromPage")})
        if (m_card.contains(kept)) m[kept] = m_card.value(kept);
    m_card = m;
    emit cardChanged();
}

void MobileApp::closeCard()
{
    m_cardTrail.clear();
    if (m_card.isEmpty()) return;
    m_card.clear();
    emit cardChanged();
}

// ---------------------------------------------------------------- highlights, notes, bookmarks

int MobileApp::annotationAt(QObject* object) const
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_notes || !m_bookId || !page->hasSelection()) return 0;
    for (const core::Annotation& a : m_notes->highlightsAt(m_bookId, page->selectionSpine(), page->selectionStart(), page->selectionEnd()))
        if (a.start <= page->selectionStart() && a.end >= page->selectionEnd()) return a.id;
    return 0;
}

int MobileApp::highlight(QObject* object, const QString& color)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_notes || !m_bookId || !page->hasSelection()) return 0;
    const int spine = page->selectionSpine();
    const QString sentence = page->selectionSentence();
    const core::Annotation before = m_notes->get(annotationAt(page));
    const core::HighlightChange c = core::highlightRange(*m_notes, *m_engine, m_bookId, spine, page->selectionStart(),
                                                         page->selectionEnd(), color, chapterTitleAt({spine, page->selectionStart()}),
                                                         page->selectedText());
    // A highlighted word or short phrase joins the Word List (no lookup: the offline dictionary's meaning, if any).
    if (c.id && !c.recolored && m_words && m_settings.practiceHighlights) {
        const QString text = core::vocabularyText(c.text);
        if (!text.isEmpty()) {
            // The meaning of the lookup just shown when it was of these words (highlighted from the sheet, or right
            // after), and that lookup counts; else the offline dictionary's.
            const bool fromLookup = !m_lastLookupResult.isEmpty() && m_lastLookupResult.text.simplified().compare(text, Qt::CaseInsensitive) == 0;
            core::TranslationResult meaning = fromLookup ? m_lastLookupResult : m_translator->offlineMeaning(text, languageCode());
            meaning.text = text;
            core::WordPlace place;
            place.bookId = m_bookId;
            place.bookTitle = m_title;
            place.language = languageCode();
            place.spine = spine;
            place.start = c.from;
            place.end = c.to;
            place.sentence = core::contextAround(sentence, text);
            const core::Position at{spine, c.from};
            place.cfi = m_engine->cfiFor(at);
            if (const auto ix = m_engine->index()) place.pageLabel = ix->pageLabel(at);
            place.chapter = chapterTitleAt(at);
            if (const int id = m_words->mark(meaning, place, QDateTime::currentDateTimeUtc(), fromLookup)) {
                announce(&MobileApp::wordsChanged);
                defineInContext(id);
            }
        }
    }
    // A color used (not one tapped again to take a highlight away) moves to the front of the dots.
    if (c.id) {
        m_settings.highlightOrder = core::Annotations::usedColor(m_settings.highlightOrder, color);
        saveSettings();
        emit highlightColorsChanged();
    }
    if (c.id) readHere({spine, page->selectionStart()});
    page->clearSelection();
    emit annotationsChanged();
    // Felt when it's done (the finger covers the words): a highlight made or recolored; none when one was taken away.
    if (c.id) haptic(QStringLiteral("confirm"));
    if (c.removed) unhighlighted(before, c.uid);
    return c.id;
}

void MobileApp::unhighlighted(const core::Annotation& highlight, const QString& uid)
{
    // Highlights that don't put words in the Word List don't take them out either (Settings).
    if (!m_words || !m_settings.practiceHighlights) return;
    core::WordLog::Unhighlighted was = m_words->removeHighlighted(highlight);
    if (was.word.isEmpty()) return;
    was.highlight = uid;
    announce(&MobileApp::wordsChanged);
    m_message = (was.wordRemoved ? tr("“%1” removed from the Word List.") : tr("This place of “%1” removed from the Word List.")).arg(was.word);
    m_unhighlighted = was;
    emit messageChanged();
}

bool MobileApp::undoHighlightRemoval()
{
    const core::WordLog::Unhighlighted was = m_unhighlighted;
    setMessage(QString());
    if (was.word.isEmpty() || !m_words) return false;
    core::sync::restoreDeleted(m_library.get(), was.highlight);
    const bool ok = m_words->restoreHighlighted(was);
    emit annotationsChanged();
    announce(&MobileApp::wordsChanged);
    haptic(QStringLiteral("confirm"));
    return ok;
}

QString MobileApp::highlightColorAt(QObject* page) const
{
    const int id = annotationAt(page);
    return id ? m_notes->get(id).color : QString();
}

QString MobileApp::noteAt(QObject* page) const
{
    const int id = annotationAt(page);
    return id ? m_notes->get(id).note : QString();
}

int MobileApp::setNote(QObject* object, const QString& note)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_notes || !page->hasSelection()) return 0;
    int id = annotationAt(page);
    if (!id) {
        // A note goes on a highlight: yellow when the words aren't highlighted yet.
        const int spine = page->selectionSpine();
        id = core::highlightRange(*m_notes, *m_engine, m_bookId, spine, page->selectionStart(), page->selectionEnd(),
                                  QStringLiteral("yellow"), chapterTitleAt({spine, page->selectionStart()}), page->selectedText()).id;
    }
    if (!id) return 0;
    core::Annotation a = m_notes->get(id);
    a.note = note.trimmed();
    m_notes->update(a);
    readHere({a.spine, a.start});
    page->clearSelection();
    emit annotationsChanged();
    return id;
}

void MobileApp::removeHighlightAt(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    const int id = annotationAt(object);
    if (!id) return;
    const core::Annotation was = m_notes->get(id);
    const QString uid = m_notes->uid(id);
    m_notes->remove(id);
    if (page) page->clearSelection();
    emit annotationsChanged();
    unhighlighted(was, uid);
}

namespace {

// The end of the screen that starts at `p` (its chapter must be laid out), else `p` itself: two pages when two are
// side by side (the reading surface reports it).
int pageEnd(core::BookEngine* engine, const core::Position& p, const core::Position& screenEnd = {-1, 0})
{
    if (screenEnd.spine == p.spine && screenEnd.offset > p.offset) return screenEnd.offset;
    const auto cl = engine->layout(p.spine);
    if (!cl) return p.offset;
    const int page = cl->pageForOffset(p.offset);
    return page >= 0 && page < int(cl->pages.size()) ? cl->pages[size_t(page)].end : p.offset;
}

}  // namespace

void MobileApp::toggleBookmark()
{
    if (!m_notes || !m_bookId) return;
    const int end = pageEnd(m_engine, m_position, m_screenEnd);
    if (const int existing = m_notes->bookmarkAt(m_bookId, m_position.spine, m_position.offset, qMax(m_position.offset, end - 1))) {
        m_notes->remove(existing);
        haptic(QStringLiteral("light"));
    } else {
        haptic(QStringLiteral("confirm"));
        const auto cl = m_engine->layout(m_position.spine);
        core::Annotation a;
        a.bookId = m_bookId;
        a.kind = core::Annotation::Bookmark;
        a.spine = m_position.spine;
        a.start = a.end = m_position.offset;
        a.text = cl ? cl->flow->textRange(m_position.offset, qMin(end, m_position.offset + 120)).simplified() : QString();
        a.cfi = m_engine->cfiFor(m_position);
        if (const auto ix = m_engine->index()) a.pageLabel = ix->pageLabel(m_position);
        a.chapter = chapterTitleAt(m_position);
        const int newId = m_notes->add(a);
        if (newId) readHere();
        emit annotationsChanged();
        askAboutEarlierBookmarks(newId);
        return;
    }
    emit annotationsChanged();
}

void MobileApp::askAboutEarlierBookmarks(int newId)
{
    // Remove the bookmark before it? (as on the desktop, the owner's request of 2026-11-26: a bookmark usually marks
    // where reading got to, and the old one is then in the way). For a page's bookmark and a word's alike (the owner's
    // report, 2026-12-06: the phone didn't ask). The question is the screen's to show.
    if (!m_notes || !m_bookId || !newId) return;
    QList<core::Annotation> earlier;
    for (const core::Annotation& b : m_notes->forBook(m_bookId))
        if (b.kind == core::Annotation::Bookmark && b.id != newId) earlier << b;
    if (earlier.isEmpty()) return;
    std::sort(earlier.begin(), earlier.end(), [](const core::Annotation& x, const core::Annotation& y) {
        return x.created != y.created ? x.created > y.created : x.id > y.id;
    });
    m_earlierBookmarks.clear();
    for (const core::Annotation& b : earlier) m_earlierBookmarks << b.id;
    const core::Annotation& last = earlier.first();
    const QString where = !last.pageLabel.isEmpty() ? tr("page %1").arg(last.pageLabel) : QStringLiteral("“%1…”").arg(last.text.left(40).trimmed());
    const int n = int(earlier.size());
    emit bookmarkQuestion(n == 1 ? tr("This book also has a bookmark on %1. Remove it?").arg(where)
                                 : tr("This book also has %1 other bookmarks; the last one added is on %2. Remove it?").arg(QLocale().toString(n), where),
                          n);
}

void MobileApp::removeEarlierBookmarks(bool all)
{
    // The answer to bookmarkQuestion: the bookmark added last before the new one, or all of them.
    if (!m_notes || m_earlierBookmarks.isEmpty()) return;
    if (all) for (int id : std::as_const(m_earlierBookmarks)) m_notes->remove(id);
    else m_notes->remove(m_earlierBookmarks.first());
    m_earlierBookmarks.clear();
    emit annotationsChanged();
}

void MobileApp::goToLatestBookmark()
{
    // The bookmark added last, in any book: its book opened when another one (or none) is open.
    if (!m_notes) return;
    const core::Annotation a = m_notes->latestBookmark();
    if (a.id == 0) {
        setMessage(tr("No bookmarks yet."));
        return;
    }
    if (a.bookId == m_bookId) {
        goToAnnotation(a.id);
        return;
    }
    m_pendingWord = {a.bookId, a.spine, a.start, core::Annotations::isWordBookmark(a) ? a.end : a.start, a.cfi};
    openBook(a.bookId);
}

bool MobileApp::hasBookmarks() const { return m_notes && m_notes->latestBookmark().id != 0; }

bool MobileApp::pageBookmarked() const
{
    if (!m_notes || !m_bookId) return false;
    const int end = pageEnd(m_engine, m_position, m_screenEnd);
    return m_notes->bookmarkAt(m_bookId, m_position.spine, m_position.offset, qMax(m_position.offset, end - 1)) != 0;
}

bool MobileApp::wordBookmarkAt(QObject* object) const
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_notes || !m_bookId || !page->hasSelection()) return false;
    return m_notes->wordBookmarkAt(m_bookId, page->selectionSpine(), page->selectionStart(), page->selectionEnd()) != 0;
}

void MobileApp::toggleWordBookmark(QObject* object)
{
    auto* page = qobject_cast<BookPage*>(object);
    if (!page || !m_notes || !m_bookId || !page->hasSelection()) return;
    const int spine = page->selectionSpine();
    int newId = 0;
    if (const int existing = m_notes->wordBookmarkAt(m_bookId, spine, page->selectionStart(), page->selectionEnd())) {
        m_notes->remove(existing);
    } else {
        int from = 0, to = 0;
        core::firstWord(*m_engine, spine, page->selectionStart(), page->selectionEnd(), &from, &to);
        if (to <= from) return;
        core::Annotation b;
        b.bookId = m_bookId;
        b.kind = core::Annotation::Bookmark;
        b.spine = spine;
        b.start = from;
        b.end = to;
        if (const auto cl = m_engine->layout(spine)) b.text = cl->flow->textRange(from, qMin(cl->flow->length, from + 120)).simplified();
        b.cfi = m_engine->cfiFor({spine, from});
        if (const auto ix = m_engine->index()) b.pageLabel = ix->pageLabel({spine, from});
        b.chapter = chapterTitleAt({spine, from});
        newId = m_notes->add(b);
        if (newId) readHere({spine, from});
    }
    page->clearSelection();
    emit annotationsChanged();
    askAboutEarlierBookmarks(newId);
}

std::vector<std::pair<int, int>> MobileApp::wordBookmarksIn(int spine) const
{
    std::vector<std::pair<int, int>> out;
    if (!m_notes || !m_bookId) return out;
    for (const core::Annotation& a : m_notes->inChapter(m_bookId, spine))
        if (core::Annotations::isWordBookmark(a)) out.push_back({a.start, a.end});
    return out;
}

void MobileApp::removeAnnotation(int id)
{
    if (!m_notes) return;
    const core::Annotation was = m_notes->get(id);
    const QString uid = m_notes->uid(id);
    m_notes->remove(id);
    haptic(QStringLiteral("reject"));
    emit annotationsChanged();
    unhighlighted(was, uid);
}

void MobileApp::goToAnnotation(int id)
{
    if (!m_notes) return;
    const core::Annotation a = m_notes->get(id);
    if (a.id == 0 || a.bookId != m_bookId) return;
    core::Position p{a.spine, a.start};
    if (!a.cfi.isEmpty()) {
        core::Position fromCfi;
        if (m_engine->positionForCfi(a.cfi, &fromCfi)) p = fromCfi;
    }
    jumpTo(p);
    if (a.kind == core::Annotation::Highlight || core::Annotations::isWordBookmark(a))
        emit selectRequested(p.spine, p.offset, p.offset + (a.end - a.start));
}

void MobileApp::copyText(const QString& text)
{
    if (QClipboard* c = QGuiApplication::clipboard()) c->setText(text);
    haptic(QStringLiteral("light"));
}

QVariantList MobileApp::notebook() const
{
    QVariantList out;
    if (!m_notes || !m_bookId) return out;
    for (const core::Annotation& a : m_notes->forBook(m_bookId)) {
        const bool hl = a.kind == core::Annotation::Highlight;
        out << QVariantMap{{QStringLiteral("id"), a.id},
                           {QStringLiteral("kind"), hl ? QStringLiteral("highlight") : QStringLiteral("bookmark")},
                           {QStringLiteral("word"), core::Annotations::isWordBookmark(a)},
                           {QStringLiteral("color"), a.color},
                           {QStringLiteral("swatch"), hl ? core::Annotations::colorValue(a.color) : pageColors().accent},
                           {QStringLiteral("text"), a.text},
                           {QStringLiteral("note"), a.note},
                           {QStringLiteral("page"), a.pageLabel},
                           {QStringLiteral("chapter"), a.chapter}};
    }
    return out;
}

QVariantList MobileApp::highlightColors() const
{
    QVariantList out;
    for (const QString& c : core::Annotations::colorsInOrder(m_settings.highlightOrder))
        out << QVariantMap{{QStringLiteral("key"), c}, {QStringLiteral("swatch"), core::Annotations::colorValue(c)}};
    return out;
}

std::vector<layout::Overlay> MobileApp::highlightsIn(int spine) const
{
    std::vector<layout::Overlay> out;
    if (!m_notes || !m_bookId) return out;
    const bool dark = pageColors().dark;
    for (const core::Annotation& a : m_notes->inChapter(m_bookId, spine)) {
        if (a.kind != core::Annotation::Highlight) continue;
        QColor c = core::Annotations::colorValue(a.color);
        c.setAlphaF(dark ? 0.34f : 0.42f);
        out.push_back({a.start, a.end, c});
    }
    return out;
}

// ---------------------------------------------------------------- contents and search

QVariantList MobileApp::contents() const
{
    QVariantList out;
    const core::Book* book = m_engine->book();
    if (!book) return out;
    const auto ix = m_engine->index();
    const int current = ix ? ix->tocEntryAt(m_position) : -1;
    for (size_t i = 0; i < book->toc.size(); ++i)
        out << QVariantMap{{QStringLiteral("title"), book->toc[i].title.simplified()},
                           {QStringLiteral("depth"), book->toc[i].depth},
                           {QStringLiteral("current"), int(i) == current}};
    return out;
}

void MobileApp::goToContents(int index)
{
    const auto ix = m_engine->index();
    if (!ix || index < 0 || index >= int(ix->toc.size()) || ix->toc[size_t(index)].spine < 0) return;
    jumpTo({ix->toc[size_t(index)].spine, ix->toc[size_t(index)].offset});
}

// ---------------------------------------------------------------- moving around

void MobileApp::jumpTo(const core::Position& p)
{
    if (!m_bookId) return;
    m_movedSinceOpen = true;
    if (p != m_position) {
        m_history.push_back(m_position);
        if (m_history.size() > 50) m_history.erase(m_history.begin());
        emit historyChanged();
        m_turnsHere = 0;   // jumped: not read here until pages are turned
    }
    emit jumpRequested(p.spine, p.offset);
}

void MobileApp::forgetHistory()
{
    if (m_history.empty()) return;
    m_history.clear();
    emit historyChanged();
}

QString MobileApp::backText() const
{
    if (m_history.empty() || !m_bookId) return {};
    const auto ix = m_engine->index();
    return ix ? tr("Back to Page %1").arg(ix->pageLabel(m_history.back())) : tr("Back");
}

void MobileApp::goBack()
{
    if (m_history.empty()) return;
    const core::Position p = m_history.back();
    m_history.pop_back();
    emit historyChanged();
    m_movedSinceOpen = true;
    m_turnsHere = 0;   // a place to read on from once pages are turned (it may have been a jump too)
    emit jumpRequested(p.spine, p.offset);
}

QString MobileApp::pageOrPercentHint() const
{
    const auto ix = m_engine->index();
    if (!ix) return tr("The book is still being prepared. Try again in a moment.");
    return tr("Page 1 to %1, or a percentage such as 45%").arg(ix->lastPageLabel());
}

QString MobileApp::goToPageOrPercent(const QString& raw)
{
    // The desktop's rules: "45%" (or "45,5 %"), a printed page label ("xii") when the book has them, or a page.
    const auto ix = m_engine->index();
    const QString text = raw.trimmed();
    if (!ix || !m_bookId) return tr("The book is still being prepared. Try again in a moment.");
    const QString usage = tr("Type a page number from 1 to %1, or a percentage such as 45%.").arg(ix->lastPageLabel());
    if (text.isEmpty()) return usage;
    static const QRegularExpression pct(QStringLiteral("^(\\d+(?:[.,]\\d+)?)\\s*%$"));
    const auto m = pct.match(text);
    if (m.hasMatch()) {
        const double v = QString(m.captured(1)).replace(QLatin1Char(','), QLatin1Char('.')).toDouble();
        if (v < 0 || v > 100) return usage;
        jumpTo(ix->fromGlobal(qint64(std::ceil(v / 100.0 * double(ix->total)))));
        return {};
    }
    for (const auto& printed : ix->printedPages)
        if (printed.label.compare(text, Qt::CaseInsensitive) == 0) {
            jumpTo(ix->fromGlobal(printed.global));
            return {};
        }
    bool ok = false;
    int page = QLocale().toInt(text, &ok);
    if (!ok) page = text.toInt(&ok);
    if (!ok || page < 1 || page > ix->pageCount()) return usage;
    jumpTo(ix->positionOfPage(page));
    return {};
}

void MobileApp::nextChapter()
{
    const auto ix = m_engine->index();
    if (!ix || !m_bookId) return;
    const qint64 g = ix->global(m_position);
    qint64 best = -1;
    core::Position target;
    for (const auto& t : ix->toc)
        if (t.spine >= 0 && t.global > g && (best < 0 || t.global < best)) {
            best = t.global;
            target = {t.spine, t.offset};
        }
    if (best >= 0) jumpTo(target);
    else setMessage(tr("This is the last chapter."));
}

void MobileApp::previousChapter()
{
    const auto ix = m_engine->index();
    if (!ix || !m_bookId) return;
    const qint64 g = ix->global(m_position);
    qint64 best = -1;
    core::Position target;
    for (const auto& t : ix->toc)
        if (t.spine >= 0 && t.global < g - 1 && t.global > best) {
            best = t.global;
            target = {t.spine, t.offset};
        }
    jumpTo(best >= 0 ? target : core::Position{0, 0});
}

void MobileApp::goToBeginning() { jumpTo({0, 0}); }

void MobileApp::followLink(const QString& target, bool external, bool noteRef)
{
    if (external) {
        openLink(target);
        return;
    }
    const auto ix = m_engine->index();
    const core::Book* book = m_engine->book();
    core::Position p;
    if (!ix || !book || !ix->positionFor(*book, target, &p)) return;
    const core::NoteText note = noteRef || target.contains(QLatin1Char('#')) ? m_engine->noteText(target) : core::NoteText{};
    if ((noteRef || note.isNote) && !note.text.isEmpty()) {
        m_footnoteTarget = p;
        emit footnoteShown(note.text);
        return;
    }
    jumpTo(p);
}

void MobileApp::goToFootnote()
{
    if (m_footnoteTarget.spine < 0) return;
    jumpTo(m_footnoteTarget);
}

// ---------------------------------------------------------------- Show English Alongside

void MobileApp::setAlongside(bool on)
{
    // A work in progress for now (the owner's decision, 2026-12-20, as on the desktop: it asks Gemini once for every
    // page shown, too much for the free plan; "leave it in the app but when you click the button ... put a pop-up
    // message saying this is a work in progress and doesn't work yet"): the button stays, and only says so.
    if (on && !s_alongsideReady) {
        setMessage(tr("Show %1 Alongside is a work in progress and doesn't work yet.")
                       .arg(core::languages::displayName(core::languages::readerLanguage())));
        return;
    }
    if (m_settings.showBilingual == on) return;
    m_settings.showBilingual = on;
    saveSettings();
    m_alongsideEnglish.clear();
    m_alongsideStatus.clear();
    emit alongsideChanged();
    if (on) refreshAlongside();
}

QList<MobileApp::Paragraph> MobileApp::visibleParagraphs() const
{
    // As the desktop: the text blocks the screen shows (one begun on the page before included); page numbers,
    // ornaments and "* * *" left out.
    QList<Paragraph> out;
    if (!m_bookId || !m_engine->isOpen()) return out;
    const core::Position a = m_screenStart.spine >= 0 ? m_screenStart : m_position;
    const core::Position e = m_screenEnd;
    const auto cl = m_engine->layout(a.spine);
    if (!cl) return out;
    for (const layout::Block& b : cl->flow->blocks) {
        if (b.kind != layout::Block::Text) continue;
        if (b.start + b.length <= a.offset) continue;
        if (e.spine == a.spine && b.start >= e.offset) break;
        QString t = b.text;
        t.replace(QChar(0x2028), QLatin1Char(' '));
        t = t.simplified();
        int letters = 0;
        for (const QChar c : t)
            if (c.isLetter()) ++letters;
        if (letters < 2) continue;
        out << Paragraph{b.start, t};
    }
    return out;
}

QString MobileApp::paragraphKey(const QString& text) const
{
    const QByteArray raw = (QStringLiteral("paragraph|") + languageCode() + QLatin1Char('|') + core::languages::readerLanguage() +
                            QLatin1Char('|') + text).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
}

QVariantMap MobileApp::alongsideText() const
{
    QVariantList rows;
    const QList<Paragraph> paras = m_settings.showBilingual ? visibleParagraphs() : QList<Paragraph>();
    for (int i = 0; i < paras.size(); ++i)
        rows << QVariantMap{{QStringLiteral("text"), paras[i].text}, {QStringLiteral("english"), i < m_alongsideEnglish.size() ? m_alongsideEnglish[i] : QString()}};
    return {{QStringLiteral("title"), core::languages::displayName(core::languages::readerLanguage())},
            {QStringLiteral("status"), m_alongsideStatus},
            {QStringLiteral("waiting"), !m_alongsideAsked.isEmpty()},   // "…" for the paragraphs still coming
            {QStringLiteral("paragraphs"), rows}};
}

void MobileApp::refreshAlongside()
{
    m_alongsideTimer.stop();
    if (!m_settings.showBilingual || !m_bookId) return;
    const QList<Paragraph> paras = visibleParagraphs();
    m_alongsideEnglish.clear();
    if (paras.isEmpty()) {
        m_alongsideStatus = tr("No text on this page.");
        emit alongsideChanged();
        return;
    }
    QStringList missing;
    for (const Paragraph& p : paras) {
        QString t = m_library ? m_library->cachedTranslation(paragraphKey(p.text)).value(QLatin1String("translation")).toString() : QString();
        if (t.isEmpty()) t = m_alongsideOffline.value(p.text);
        m_alongsideEnglish << t;
        if (t.isEmpty() && !missing.contains(p.text) && !m_alongsideGaveUp.contains(p.text)) missing << p.text;
    }
    m_alongsideStatus.clear();
    for (const QStringList& asked : std::as_const(m_alongsideAsked))
        for (const QString& t : asked) missing.removeAll(t);
    if (!missing.isEmpty()) {
        // The screen's paragraphs in one request (a very long page in a few).
        core::TranslationRequest r;
        r.kind = core::TranslationRequest::Kind::Paragraphs;
        r.from = languageCode();
        for (const QString& t : std::as_const(missing)) {
            r.paragraphs << (t.size() > 4000 ? t.left(4000) : t);
            if (r.paragraphs.size() == 25) break;
        }
        r.text = r.paragraphs.first().left(200);
        applyTranslationSettings();
        m_translator->setOfflineOnly(bookOffline());
        const int id = m_translator->translate(r);
        m_alongsideAsked.insert(id, r.paragraphs);
    }
    if (!m_alongsideAsked.isEmpty() && m_alongsideEnglish.contains(QString())) m_alongsideStatus = tr("Translating this page…");
    emit alongsideChanged();
}

void MobileApp::onAlongsideTranslated(int id, const core::TranslationResult& r, const QString& why)
{
    const QStringList asked = m_alongsideAsked.take(id);
    if (r.paragraphs.size() == asked.size() && !asked.isEmpty()) {
        for (int i = 0; i < asked.size(); ++i) {
            const QString english = r.paragraphs[i].trimmed();
            if (english.isEmpty()) {
                m_alongsideGaveUp.insert(asked[i]);   // not asked again and again
                continue;
            }
            // Gemini's English is kept (in the library, as on the desktop); an offline engine's only for now.
            if (r.keep && m_library)
                m_library->cacheTranslation(paragraphKey(asked[i]), r.provider,
                                            QJsonObject{{QStringLiteral("translation"), english}, {QStringLiteral("provider"), r.provider}});
            else m_alongsideOffline.insert(asked[i], english);
        }
        refreshAlongside();
        return;
    }
    if (!m_settings.showBilingual) return;
    // Nothing could translate the page: what is there stays, and why.
    const QString mine = core::languages::displayName(core::languages::readerLanguage());
    QString text = !m_settings.useGemini || !m_gemini->hasKey()
                       ? tr("Add a Gemini key and turn Gemini on (Settings) to see the %1 of whole paragraphs.").arg(mine)
                       : tr("The %1 for this page couldn't be fetched.").arg(mine) + (why.isEmpty() ? QString() : QLatin1Char('\n') + why);
    if (bookOffline() && m_settings.useGemini) text += QLatin1Char('\n') + tr("This book is kept offline, so Gemini isn't asked.");
    else if (m_settings.useGemini && m_settings.geminiExplainOnly) text += QLatin1Char('\n') + tr("Gemini is used only for Explain This Sentence (Settings).");
    m_alongsideStatus = text;
    emit alongsideChanged();
}

void MobileApp::showImage(const QString& path)
{
    QImage img;
    if (!img.loadFromData(m_engine->resource(path)) || img.isNull()) return;
    m_image = img;
    m_imageShown = QStringLiteral("image://book/%1").arg(++m_imageSerial);
    emit imageChanged();
}

void MobileApp::closeImage()
{
    if (m_imageShown.isEmpty()) return;
    m_imageShown.clear();
    m_image = QImage();
    emit imageChanged();
}

namespace {
class BookImageProvider : public QQuickImageProvider {
public:
    explicit BookImageProvider(MobileApp* app) : QQuickImageProvider(QQuickImageProvider::Image), m_app(app) {}
    QImage requestImage(const QString&, QSize* size, const QSize&) override
    {
        const QImage img = m_app ? m_app->imageForProvider() : QImage();
        if (size) *size = img.size();
        return img;
    }

private:
    QPointer<MobileApp> m_app;
};
}  // namespace

QQuickImageProvider* MobileApp::newImageProvider() { return new BookImageProvider(this); }

void MobileApp::search(const QString& query, bool wholeWord, bool matchCase, bool matchAccents)
{
    m_hits.clear();
    m_searchSummary.clear();
    if (!m_bookId || query.trimmed().size() < 2) {
        m_engine->cancelSearch();
        m_searchId = 0;
        emit searchChanged();
        return;
    }
    core::SearchOptions o;
    o.wholeWord = wholeWord;
    o.matchCase = matchCase;
    o.matchAccents = matchAccents;
    m_searchId = m_engine->search(query.trimmed(), o);
    m_searchSummary = tr("Searching…");
    emit searchChanged();
}

void MobileApp::goToSearchResult(int index)
{
    if (index < 0 || index >= m_hits.size()) return;
    jumpTo({m_hits[index].spine, m_hits[index].start});
    emit selectRequested(m_hits[index].spine, m_hits[index].start, m_hits[index].end);
}

void MobileApp::searchAll(const QString& query, bool wholeWord, bool matchCase, bool matchAccents)
{
    m_allRows.clear();
    m_allUnreadable = 0;
    const QString q = query.simplified();
    if (q.size() < 2) {
        cancelSearchAll();
        m_allSummary = q.isEmpty() ? QString() : tr("Type at least 2 letters.");
        emit allSearchChanged();
        return;
    }
    QList<core::LibrarySearch::BookRef> books;
    if (m_library)
        for (const core::LibraryBook& b : m_library->books()) books << core::LibrarySearch::BookRef{b.id, b.path, b.title, b.author};
    if (books.isEmpty()) {
        m_allSummary = tr("The library has no books yet.");
        emit allSearchChanged();
        return;
    }
    core::SearchOptions o;
    o.wholeWord = wholeWord;
    o.matchCase = matchCase;
    o.matchAccents = matchAccents;
    m_allQuery = q;
    m_allSummary = tr("Searching %1…").arg(countText(int(books.size()), tr("book"), tr("books")));
    m_allSearchId = m_librarySearch->start(books, q, o);
    emit allSearchChanged();
}

void MobileApp::cancelSearchAll()
{
    if (m_librarySearch->isRunning()) m_librarySearch->cancel();
}

QVariantList MobileApp::allResults() const
{
    QVariantList out;
    for (const AllRow& r : m_allRows) {
        if (r.isHit)
            out << QVariantMap{{QStringLiteral("kind"), QStringLiteral("hit")}, {QStringLiteral("before"), r.hit.before},
                               {QStringLiteral("match"), r.hit.match}, {QStringLiteral("after"), r.hit.after}};
        else
            out << QVariantMap{{QStringLiteral("kind"), QStringLiteral("book")}, {QStringLiteral("title"), r.title},
                               {QStringLiteral("author"), r.author},
                               {QStringLiteral("count"), r.truncated ? tr("first %1").arg(QLocale().toString(r.count)) : QLocale().toString(r.count)}};
    }
    return out;
}

void MobileApp::openAllResult(int row)
{
    if (row < 0 || row >= int(m_allRows.size()) || !m_allRows[size_t(row)].isHit) return;
    const AllRow& r = m_allRows[size_t(row)];
    if (r.bookId == m_bookId) {
        jumpTo({r.hit.spine, r.hit.start});
        emit selectRequested(r.hit.spine, r.hit.start, r.hit.end);
        return;
    }
    m_pendingWord = {r.bookId, r.hit.spine, r.hit.start, r.hit.end, QString()};
    openBook(r.bookId);
}

QVariantList MobileApp::searchResults() const
{
    QVariantList out;
    const auto ix = m_engine->index();
    for (const core::SearchHit& h : m_hits)
        out << QVariantMap{{QStringLiteral("before"), h.before}, {QStringLiteral("match"), h.match}, {QStringLiteral("after"), h.after},
                           {QStringLiteral("page"), ix ? ix->pageLabel({h.spine, h.start}) : QString()}};
    return out;
}

void MobileApp::openLink(const QString& url)
{
    m_lastOpened = url;
    if (!m_quiet) QDesktopServices::openUrl(QUrl(url));
}

QUrl MobileApp::reportUrl() const
{
    // A new issue on Biblioglot's GitHub page, filled in with the answer being reported; the reader reads it, can
    // change it, and sends it there (or not).
    const QString text = m_lookup.value(QStringLiteral("text")).toString();
    const QString answer = m_lookup.value(QStringLiteral("translation")).toString();
    const QString body = tr("What is wrong with this answer?\n\n\n---\nSelected text: %1\nAnswer: %2\nFrom: %3\nBiblioglot %4 (phone)")
                             .arg(text.left(500), answer.left(1000), m_lookup.value(QStringLiteral("provider")).toString(), version());
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("title"), tr("Report: the answer for “%1”").arg(text.left(60)));
    q.addQueryItem(QStringLiteral("body"), body);
    QUrl url(QStringLiteral("https://github.com/cincottash/Biblioglot/issues/new"));
    url.setQuery(q);
    return url;
}

void MobileApp::reportAnswer()
{
    if (m_lookup.value(QStringLiteral("ai")).toBool()) openLink(reportUrl().toString());
}
