#include "PhoneAudiobooks.h"

#include "PhoneSound.h"
#include "core/services/Library.h"
#include "core/services/LocalCatalog.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QtConcurrent>

using core::audio::Audiobook;

// ---------------------------------------------------------------- the list

QVariant AudiobookListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row& r = m_rows.at(index.row());
    switch (role) {
    case IdRole: return r.id;
    case TitleRole:
    case Qt::DisplayRole: return r.title;
    case AuthorRole: return r.author;
    case DetailRole: return r.detail;
    case CoverRole: return r.cover;
    case HeardRole: return r.heard;
    default: return {};
    }
}

QHash<int, QByteArray> AudiobookListModel::roleNames() const
{
    return {{IdRole, "audioId"}, {TitleRole, "title"}, {AuthorRole, "author"}, {DetailRole, "detail"}, {CoverRole, "cover"}, {HeardRole, "heard"}};
}

void AudiobookListModel::set(QList<Row> rows)
{
    const bool same = rows.size() == m_rows.size() && std::equal(rows.cbegin(), rows.cend(), m_rows.cbegin(), [](const Row& a, const Row& b) { return a.id == b.id; });
    if (!same) {
        beginResetModel();
        m_rows = std::move(rows);
        endResetModel();
        return;
    }
    for (qsizetype i = 0; i < rows.size(); ++i) {
        if (rows.at(i) == m_rows.at(i)) continue;
        m_rows[i] = rows.at(i);
        emit dataChanged(index(int(i)), index(int(i)));
    }
}

// ---------------------------------------------------------------- the folders and what is in them

PhoneAudiobooks::PhoneAudiobooks(core::Library* library, const QString& dataFolder, QObject* parent)
    : QObject(parent), m_library(library), m_folder(dataFolder), m_catalog(new core::LocalCatalog(this)), m_model(new AudiobookListModel(this)),
      m_stop(std::make_shared<std::atomic<bool>>(false))
{
    m_pool.setMaxThreadCount(1);
    m_tell.setSingleShot(true);
    m_tell.setInterval(60);
    connect(&m_tell, &QTimer::timeout, this, &PhoneAudiobooks::tellAndroid);
    m_showSoon.setSingleShot(true);
    m_showSoon.setInterval(200);
    connect(&m_showSoon, &QTimer::timeout, this, &PhoneAudiobooks::showList);
    m_catalog->setLister([](const QString& folder, const std::function<bool(const core::LocalCatalog::File&)>& found) {
        return phone_sound::filesIn(folder, QString(), [&](const phone_sound::File& f) { return found({f.name, f.size, f.modified}); });
    });
    connect(m_catalog, &core::LocalCatalog::scanned, this, &PhoneAudiobooks::onScanned);
    loadInfos();
    QString error;
    if (!m_catalog->open(QDir(m_folder).filePath(QStringLiteral("audiobooks.sqlite")), &error)) {
        qWarning("Audiobooks: the list can't be opened: %s", qPrintable(error));
        return;
    }
#ifdef Q_OS_IOS
    m_catalog->followHome(QDir::homePath());
#endif
    readList();
    // What came to the folders since the last time, or went.
    for (const core::CatalogFolder& f : m_catalog->folders()) m_catalog->scan(f.id);
}

PhoneAudiobooks::~PhoneAudiobooks()
{
    *m_stop = true;
    delete m_player;   // keeps its place
    m_player = nullptr;
    m_pool.waitForDone();
}

bool PhoneAudiobooks::pickFolder()
{
    const QPointer<PhoneAudiobooks> here(this);
    return phone_sound::pickFolder([here](const QUrl& folder) {
        if (here) here->addFolder(folder);
    });
}

void PhoneAudiobooks::addFolder(const QUrl& folder)
{
    // Android's address with its own signs as they are: the permission is for exactly this one.
    const QString path = folder.isLocalFile() ? folder.toLocalFile() : folder.toString(QUrl::FullyEncoded);
    if (path.isEmpty() || !m_catalog->isOpen()) return;
    phone_sound::keepFolder(path);
    int before = 0;
    const QString root = core::Library::canonicalPath(path);
    for (const Item& i : std::as_const(m_all)) before += i.path == root || i.path.startsWith(root + QLatin1Char('/'));
    // Taken off the list before: chosen again, they are back.
    m_removed.removeIf([&](const QString& p) { return p == root || p.startsWith(root + QLatin1Char('/')); });
    const qint64 id = m_catalog->addFolder(path, core::CatalogItem::Audiobook);
    if (id <= 0) {
        emit said(tr("That folder can't be read."));
        return;
    }
    if (!m_new.contains(id)) ++m_adding;
    m_new.insert(id, before);
    m_catalog->scan(id);
    emit listChanged();
}

void PhoneAudiobooks::onScanned(qint64 folder, const core::CatalogScan& scan)
{
    const bool added = m_new.contains(folder);
    const int before = m_new.take(folder);
    if (added) --m_adding;
    readList();
    if (added) {
        QString path;
        for (const core::CatalogFolder& f : m_catalog->folders())
            if (f.id == folder) path = f.path;
        int now = 0;
        for (const Item& i : std::as_const(m_all)) now += i.path == path || i.path.startsWith(path + QLatin1Char('/'));
        const bool read = scan.outcome == core::CatalogScan::Done;
        if (now == 0) {
            m_catalog->removeFolder(folder);
            phone_sound::giveUpFolder(path);
            emit said(read ? tr("No audiobooks were found in this folder.") : tr("That folder can't be read."));
        } else if (now > before) {
            const int n = now - before;
            emit said(tr("Added %1.").arg((n == 1 ? tr("%1 audiobook") : tr("%1 audiobooks")).arg(QLocale().toString(n))));
        } else {
            emit said(tr("The audiobooks in this folder are in the list already."));
        }
    }
    emit listChanged();
}

void PhoneAudiobooks::readList()
{
    m_all.clear();
    core::CatalogQuery q;
    q.kind = core::CatalogItem::Audiobook;
    for (const core::CatalogItem& i : m_catalog->items(m_catalog->find(q)))
        if (!m_removed.contains(i.path)) m_all << Item{i.id, i.size, i.files, i.path, i.title, i.author};
    showList();
    readInfos();
}

QString PhoneAudiobooks::titleOf(const Item& i) const
{
    // A folder named "Emma - Jane Austen (158)" says both; one that only has a name leaves the files the last word on the author.
    return i.title.isEmpty() ? m_infos.value(i.path).title : i.title;
}

QString PhoneAudiobooks::authorOf(const Item& i) const { return i.author.isEmpty() ? m_infos.value(i.path).author : i.author; }

QString PhoneAudiobooks::titleOf(double id) const
{
    for (const Item& i : m_all)
        if (i.id == qint64(id)) return titleOf(i);
    return {};
}

QUrl PhoneAudiobooks::coverOf(const QString& path) const
{
    const QString file = m_infos.value(path).cover;
    return file.isEmpty() ? QUrl() : QUrl::fromLocalFile(QDir(m_folder).filePath(QStringLiteral("audiobook-covers/") + file));
}

QString PhoneAudiobooks::timeText(qint64 ms, bool left)
{
    const qint64 min = (ms + 30000) / 60000;
    const QLocale loc;
    if (min < 1) return left ? tr("Less than a minute left") : tr("Less than a minute");
    if (min < 60) return (left ? tr("%1 min left") : tr("%1 min")).arg(loc.toString(min));
    if (min % 60 == 0) return (left ? tr("%1 h left") : tr("%1 h")).arg(loc.toString(min / 60));
    return (left ? tr("%1 h %2 min left") : tr("%1 h %2 min")).arg(loc.toString(min / 60), loc.toString(min % 60));
}

void PhoneAudiobooks::showList()
{
    // Case and accents don't matter, as in the books' search.
    auto plain = [](const QString& s) {
        QString out;
        for (const QChar c : s.normalized(QString::NormalizationForm_D))
            if (c.category() != QChar::Mark_NonSpacing) out += c.toLower();
        return out;
    };
    const QStringList words = plain(m_search).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QHash<QString, int> order;
    QHash<QString, core::AudioPlace> places;
    if (m_library)
        for (const core::AudioPlace& a : m_library->audioPlaces(100000)) {
            order.insert(a.path, int(order.size()));
            places.insert(a.path, a);
        }
    QList<AudiobookListModel::Row> rows;
    for (const Item& i : std::as_const(m_all)) {
        AudiobookListModel::Row r;
        r.title = titleOf(i);
        r.author = authorOf(i);
        const QString where = plain(r.title + QLatin1Char(' ') + r.author);
        if (!std::all_of(words.cbegin(), words.cend(), [&](const QString& w) { return where.contains(w); })) continue;
        r.id = i.id;
        r.path = i.path;
        r.cover = coverOf(i.path);
        const core::AudioPlace a = places.value(i.path);
        const qint64 ms = m_infos.value(i.path).ms;
        r.heard = a.finished ? 1 : a.progress;
        if (a.finished) r.detail = tr("Finished");
        else if (a.progress > 0 && ms > 0) r.detail = timeText(qRound64(double(ms) * (1 - a.progress)), true);
        else if (ms > 0) r.detail = timeText(ms, false);
        rows << r;
    }
    std::stable_sort(rows.begin(), rows.end(), [&](const auto& a, const auto& b) {
        return order.value(a.path, INT_MAX) < order.value(b.path, INT_MAX);   // the rest stays by title, as the catalog gave it
    });
    m_model->set(std::move(rows));
    emit listChanged();
}

void PhoneAudiobooks::setSearch(const QString& text)
{
    if (text == m_search) return;
    m_search = text;
    showList();
}

void PhoneAudiobooks::retranslate()
{
    showList();
    emit changed();
    emit chaptersChanged();
    emit moved();
    m_tell.start();
}

void PhoneAudiobooks::remove(double id)
{
    const auto it = std::find_if(m_all.cbegin(), m_all.cend(), [&](const Item& i) { return i.id == qint64(id); });
    if (it == m_all.cend()) return;
    const QString path = it->path;
    if (m_player && m_player->path() == path) close();
    QString folder;
    if (split(path, &folder, nullptr)) {
        const bool last = std::none_of(m_all.cbegin(), m_all.cend(), [&](const Item& i) {
            return i.path != path && (i.path == folder || i.path.startsWith(folder + QLatin1Char('/')));
        });
        if (last) {
            for (const core::CatalogFolder& f : m_catalog->folders())
                if (f.path == folder) m_catalog->removeFolder(f.id);
            m_removed.removeIf([&](const QString& p) { return p.startsWith(folder + QLatin1Char('/')); });
            phone_sound::giveUpFolder(folder);
        } else {
            m_removed << path;
        }
    }
    if (const Info gone = m_infos.take(path); !gone.cover.isEmpty()) QFile::remove(QDir(m_folder).filePath(QStringLiteral("audiobook-covers/") + gone.cover));
    saveInfos();
    readList();
}

bool PhoneAudiobooks::split(const QString& path, QString* folder, QString* below) const
{
    // The longest one: a folder inside another that was added too.
    QString best;
    for (const core::CatalogFolder& f : m_catalog->folders())
        if ((path == f.path || path.startsWith(f.path + QLatin1Char('/'))) && f.path.size() > best.size()) best = f.path;
    if (best.isEmpty()) return false;
    if (folder) *folder = best;
    if (below) *below = path.mid(best.size() + 1);
    return true;
}

// ---------------------------------------------------------------- how long each is, and its picture

void PhoneAudiobooks::readInfos()
{
    if (m_reading) return;   // the ones that came meanwhile follow when it is done
    struct Job {
        Item item;
        QString folder, below;
    };
    QList<Job> jobs;
    for (const Item& i : std::as_const(m_all)) {
        const auto known = m_infos.constFind(i.path);
        if (known != m_infos.constEnd() && known->size == i.size && known->files == i.files) continue;
        // One that can't be read is tried again at the next start, not over and over.
        const QString once = i.path + QLatin1Char('|') + QString::number(i.size) + QLatin1Char('|') + QString::number(i.files);
        if (m_tried.contains(once)) continue;
        m_tried.insert(once);
        Job j{i, {}, {}};
        if (split(i.path, &j.folder, &j.below)) jobs << j;
    }
    if (jobs.isEmpty()) return;
    m_reading = true;
    const QString pictures = QDir(m_folder).filePath(QStringLiteral("audiobook-covers"));
    QtConcurrent::run(&m_pool, [this, jobs, pictures, stop = m_stop] {
        for (const Job& j : jobs) {
            if (*stop) return;
            QList<core::audio::SoundFile> files;
            const bool there = phone_sound::filesIn(j.folder, j.below, [&](const phone_sound::File& f) {
                files << core::audio::SoundFile{f.name, f.address};
                return !*stop;
            });
            if (!there) continue;
            const Audiobook b = core::audio::openAudiobook(j.item.path, files, stop.get());
            if (*stop) return;
            Info info;
            info.ms = b.totalMs();
            info.size = j.item.size;
            info.files = j.item.files;
            info.title = b.title;
            info.author = b.author;
            if (QImage img; !b.cover.isEmpty() && img.loadFromData(b.cover) && !img.isNull()) {
                if (img.width() > 800 || img.height() > 800) img = img.scaled(800, 800, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                QDir().mkpath(pictures);
                const QString name = QString::fromLatin1(QCryptographicHash::hash(j.item.path.toUtf8(), QCryptographicHash::Sha1).toHex().left(16)) + QStringLiteral(".jpg");
                if (img.convertToFormat(QImage::Format_RGB32).save(pictures + QLatin1Char('/') + name, "JPG", 88)) info.cover = name;
            }
            QMetaObject::invokeMethod(this, [this, path = j.item.path, info] {
                m_infos.insert(path, info);
                if (!m_showSoon.isActive()) m_showSoon.start();   // a thousand read one after the other: not a new list for each
                if (m_player && m_player->path() == path) emit changed();   // its picture
            }, Qt::QueuedConnection);
        }
    }).then(this, [this] {
        m_reading = false;
        saveInfos();
        readInfos();   // what came meanwhile
    });
}

void PhoneAudiobooks::loadInfos()
{
    QFile f(QDir(m_folder).filePath(QStringLiteral("audiobooks.json")));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject all = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue& v : all.value(QLatin1String("removed")).toArray()) m_removed << v.toString();
    const QJsonObject books = all.value(QLatin1String("books")).toObject();
    for (auto it = books.constBegin(); it != books.constEnd(); ++it) {
        const QJsonObject o = it->toObject();
        Info i;
        i.ms = o.value(QLatin1String("ms")).toInteger();
        i.size = o.value(QLatin1String("size")).toInteger();
        i.files = o.value(QLatin1String("files")).toInt();
        i.title = o.value(QLatin1String("title")).toString();
        i.author = o.value(QLatin1String("author")).toString();
        i.cover = o.value(QLatin1String("cover")).toString();
        m_infos.insert(it.key(), i);
    }
}

void PhoneAudiobooks::saveInfos() const
{
    QJsonObject books;
    for (const Item& i : m_all) {
        const auto k = m_infos.constFind(i.path);
        if (k == m_infos.constEnd()) continue;
        books.insert(i.path, QJsonObject{{QStringLiteral("ms"), k->ms}, {QStringLiteral("size"), k->size}, {QStringLiteral("files"), k->files},
                                         {QStringLiteral("title"), k->title}, {QStringLiteral("author"), k->author}, {QStringLiteral("cover"), k->cover}});
    }
    QSaveFile f(QDir(m_folder).filePath(QStringLiteral("audiobooks.json")));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject{{QStringLiteral("removed"), QJsonArray::fromStringList(m_removed)}, {QStringLiteral("books"), books}}).toJson(QJsonDocument::Compact));
    f.commit();
}

// ---------------------------------------------------------------- the one that plays

void PhoneAudiobooks::makePlayer()
{
    if (m_player) return;
    AudiobookPlayer::Engine* engine = s_engine ? s_engine(this) : phone_sound::newEngine(this);
    if (!engine) return;
    m_player = new AudiobookPlayer(engine, this);
    m_player->keep = [this](const QString& path, const AudiobookPlayer::Saved& s) { keepPlace(path, s); };
    connect(m_player, &AudiobookPlayer::changed, this, [this] {
        const QString shown = m_player->path() + QLatin1Char('|') + QString::number(m_player->book().chapters.size()) + QLatin1Char('|') + QString::number(m_player->book().totalMs());
        emit changed();
        if (shown != m_shownBook) {
            m_shownBook = shown;
            emit chaptersChanged();
        }
        emit moved();
        m_tell.start();
    });
    connect(m_player, &AudiobookPlayer::moved, this, &PhoneAudiobooks::moved);
    phone_sound::onAsked([this](const QString& what, qint64 ms) {
        if (!m_player) return;
        if (what == QLatin1String("play")) m_player->play();
        else if (what == QLatin1String("pause")) m_player->pause();
        else if (what == QLatin1String("next")) m_player->nextChapter();
        else if (what == QLatin1String("previous")) m_player->previousChapter();
        else if (what == QLatin1String("back")) skip(-15);
        else if (what == QLatin1String("on")) skip(30);
        else if (what == QLatin1String("seek")) goTo(double(ms));
        m_tell.start();
    });
}

bool PhoneAudiobooks::open(double id)
{
    const auto it = std::find_if(m_all.cbegin(), m_all.cend(), [&](const Item& i) { return i.id == qint64(id); });
    if (it == m_all.cend()) return false;
    makePlayer();
    if (!m_player) {
        emit said(tr("This build can't play sound."));
        return false;
    }
    if (m_player->path() == it->path && m_player->problem().isEmpty()) return true;
    QString folder, below;
    if (!split(it->path, &folder, &below)) return false;
    m_player->close();   // the place in the one before is kept
    m_title = titleOf(*it);
    m_author = authorOf(*it);
    m_player->setOpener([folder, below](const QString& path, const std::atomic<bool>* stop) {
        QList<core::audio::SoundFile> files;
        const bool there = phone_sound::filesIn(folder, below, [&](const phone_sound::File& f) {
            files << core::audio::SoundFile{f.name, f.address};
            return !stop || !*stop;
        });
        if (!there) {
            Audiobook gone;
            gone.path = path;
            gone.missing = true;
            return gone;
        }
        return core::audio::openAudiobook(path, files, stop);
    });
    AudiobookPlayer::Saved saved;
    if (m_library)
        if (const core::AudioPlace a = m_library->audioPlace(it->path); !a.path.isEmpty()) saved = {a.file, a.ms, a.progress, a.speed, a.finished};
    m_player->open(it->path, saved, false);
    return true;
}

void PhoneAudiobooks::keepPlace(const QString& path, const AudiobookPlayer::Saved& s)
{
    if (!m_library) return;
    core::AudioPlace a;
    a.path = path;
    a.title = m_title;
    a.author = m_author;
    a.file = s.file;
    a.ms = s.ms;
    a.progress = s.progress;
    a.speed = s.speed;
    a.finished = s.finished;
    m_library->saveAudioPlace(a);
    QMetaObject::invokeMethod(this, &PhoneAudiobooks::showList, Qt::QueuedConnection);
}

void PhoneAudiobooks::close()
{
    if (!m_player) return;
    m_player->close();
    m_title.clear();
    m_author.clear();
    m_tell.stop();
    phone_sound::closeControls();
    emit changed();
}

void PhoneAudiobooks::toggle()
{
    if (m_player) m_player->toggle();
}
void PhoneAudiobooks::pause()
{
    if (m_player) m_player->pause();
}
void PhoneAudiobooks::skip(int seconds)
{
    if (m_player) m_player->skip(qint64(seconds) * 1000);
}
void PhoneAudiobooks::next()
{
    if (m_player) m_player->nextChapter();
}
void PhoneAudiobooks::previous()
{
    if (m_player) m_player->previousChapter();
}
void PhoneAudiobooks::goToChapter(int chapter)
{
    if (m_player) m_player->goToChapter(chapter);
}
void PhoneAudiobooks::goTo(double ms)
{
    // Inside the chapter: its very end belongs to the next one.
    if (m_player && m_player->isOpen()) m_player->goToTime(chapterStart() + qBound<qint64>(0, qint64(ms), qMax<qint64>(0, qint64(length()) - 500)));
}
void PhoneAudiobooks::sleepAfter(int minutes)
{
    if (!m_player) return;
    if (minutes > 0) m_player->sleepAfter(minutes);
    else m_player->stayAwake();
}
void PhoneAudiobooks::sleepAtEndOfChapter()
{
    if (m_player) m_player->sleepAtChapterEnd();
}
void PhoneAudiobooks::setSpeed(int percent)
{
    if (m_player) m_player->setSpeed(percent);
}

bool PhoneAudiobooks::isChosen() const { return m_player && !m_player->path().isEmpty(); }
bool PhoneAudiobooks::isReady() const { return m_player && m_player->isOpen(); }
bool PhoneAudiobooks::isPlaying() const { return m_player && m_player->isPlaying(); }
QUrl PhoneAudiobooks::cover() const { return isChosen() ? coverOf(m_player->path()) : QUrl(); }
QString PhoneAudiobooks::problem() const { return m_player ? m_player->problem() : QString(); }
int PhoneAudiobooks::chapter() const { return isReady() ? m_player->chapter() : -1; }
int PhoneAudiobooks::speed() const { return m_player ? m_player->speed() : 100; }
QString PhoneAudiobooks::speedText() const { return QLocale().toString(speed() / 100.0, 'f', speed() % 10 ? 2 : 1); }
bool PhoneAudiobooks::sleepsAtChapterEnd() const { return m_player && m_player->sleepsAtChapterEnd(); }
QString PhoneAudiobooks::clock(double ms) { return core::audio::clock(qint64(ms)); }

QString PhoneAudiobooks::chapterName(int chapter) const
{
    const QString t = m_player ? m_player->book().chapters.value(chapter).title : QString();
    return t.isEmpty() ? tr("Chapter %1").arg(QLocale().toString(chapter + 1)) : t;
}

QVariantList PhoneAudiobooks::chapters() const
{
    QVariantList out;
    if (!isReady()) return out;
    const Audiobook& b = m_player->book();
    for (int i = 0; i < b.chapters.size(); ++i) {
        const qint64 ms = b.chapterMs(i);
        out << QVariantMap{{QStringLiteral("name"), chapterName(i)}, {QStringLiteral("length"), ms > 0 ? core::audio::clock(ms) : QString()}};
    }
    return out;
}

qint64 PhoneAudiobooks::chapterStart() const
{
    const int c = chapter();
    return c >= 0 ? m_player->book().timeAt(m_player->book().chapters.at(c).from) : 0;
}

double PhoneAudiobooks::at() const { return isReady() ? double(m_player->time() - chapterStart()) : 0; }

double PhoneAudiobooks::length() const
{
    if (!isReady()) return 0;
    const int c = chapter();
    return double(c >= 0 ? m_player->book().chapterMs(c) : m_player->book().totalMs());
}

QString PhoneAudiobooks::place() const
{
    if (!isChosen()) return {};
    if (m_player->isOpening()) return tr("Opening…");
    if (!isReady()) return {};
    QStringList what;
    if (const int c = chapter(); c >= 0) what << tr("Chapter %1 of %2").arg(QLocale().toString(c + 1), QLocale().toString(m_player->book().chapters.size()));
    // At the speed it is heard at.
    what << (m_player->isFinished() ? tr("Finished") : timeText((m_player->book().totalMs() - m_player->time()) * 100 / qMax(1, m_player->speed()), true));
    return what.join(QStringLiteral(" · "));
}

QString PhoneAudiobooks::shortPlace() const
{
    if (!isChosen()) return {};
    if (!m_player->problem().isEmpty()) return m_player->problem();
    if (m_player->isOpening()) return tr("Opening…");
    if (!isReady()) return {};
    const int c = chapter();
    return (c >= 0 ? tr("Chapter %1").arg(QLocale().toString(c + 1)) + QStringLiteral(" · ") : QString()) + atText();
}

QString PhoneAudiobooks::sleepText() const
{
    if (!m_player || !m_player->isSleepSet()) return {};
    if (m_player->sleepsAtChapterEnd()) return tr("End of Chapter");
    return tr("%1 min").arg(QLocale().toString((m_player->sleepLeftMs() + 59999) / 60000));
}

void PhoneAudiobooks::tellAndroid()
{
    if (!isReady()) return;
    phone_sound::Shown s;
    s.title = m_title;
    s.author = m_author;
    s.chapter = chapter() >= 0 ? chapterName(chapter()) : QString();
    s.cover = cover().toLocalFile();
    s.ms = qint64(at());
    s.length = qint64(length());
    s.playing = isPlaying();
    phone_sound::showControls(s);
}
