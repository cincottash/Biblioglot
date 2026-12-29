// The phone's audiobooks (the owner's request, 2026-12-28: audiobooks on both apps, "separated from the non-audiobooks"; the
// player's page with a small bar at the bottom of the others): the folders added, their audiobooks in a list, and the one that
// plays (AudiobookPlayer, the desktop's). The files stay where they are on the phone; nothing is copied, synced or uploaded.
#pragma once

#include "app/AudiobookPlayer.h"

#include <QAbstractListModel>
#include <QHash>
#include <QQmlEngine>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantList>

#include <atomic>
#include <functional>
#include <memory>

namespace core {
class Library;
class LocalCatalog;
struct CatalogScan;
}

class AudiobookListModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { IdRole = Qt::UserRole + 1, TitleRole, AuthorRole, DetailRole, CoverRole, HeardRole };
    struct Row {
        qint64 id = 0;
        QString path, title, author, detail;   // detail: "1 h 42 min left", "2 h 46 min", "Finished"
        QUrl cover;
        double heard = 0;                      // 0..1
        friend bool operator==(const Row&, const Row&) = default;
    };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void set(QList<Row> rows);                 // the same ones in the same order: changed where they stand
    const QList<Row>& rows() const { return m_rows; }

private:
    QList<Row> m_rows;
};

class PhoneAudiobooks : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    // The list: the ones listened to first (the last one on top), then by title.
    Q_PROPERTY(QAbstractItemModel* list READ list CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY listChanged)              // all of them, whatever is searched
    Q_PROPERTY(int shown READ shown NOTIFY listChanged)
    Q_PROPERTY(bool looking READ isLooking NOTIFY listChanged)       // through a folder just added
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY listChanged)
    // The one in the player. `chosen`: there is one (its bar shows); `ready`: its files are read, it can play.
    Q_PROPERTY(bool chosen READ isChosen NOTIFY changed)
    Q_PROPERTY(bool ready READ isReady NOTIFY changed)
    Q_PROPERTY(bool playing READ isPlaying NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString author READ author NOTIFY changed)
    Q_PROPERTY(QUrl cover READ cover NOTIFY changed)
    Q_PROPERTY(QString problem READ problem NOTIFY changed)
    Q_PROPERTY(int chapter READ chapter NOTIFY changed)              // -1: none
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY chaptersChanged)   // {name, length}
    Q_PROPERTY(QString speedText READ speedText NOTIFY changed)      // "1.0"
    Q_PROPERTY(int speed READ speed WRITE setSpeed NOTIFY changed)   // percent
    Q_PROPERTY(bool sleepAtChapterEnd READ sleepsAtChapterEnd NOTIFY changed)
    // Each moment that it plays: the chapter's time, "Chapter 3 of 9 · 1 h 42 min left", the bar's "Chapter 3 · 6:12".
    Q_PROPERTY(double at READ at NOTIFY moved)
    Q_PROPERTY(double length READ length NOTIFY moved)
    Q_PROPERTY(QString atText READ atText NOTIFY moved)
    Q_PROPERTY(QString lengthText READ lengthText NOTIFY moved)
    Q_PROPERTY(QString place READ place NOTIFY moved)
    Q_PROPERTY(QString shortPlace READ shortPlace NOTIFY moved)
    Q_PROPERTY(QString sleepText READ sleepText NOTIFY moved)        // "24 min", empty while no timer is set

public:
    // The list's database and the pictures are kept in `dataFolder`, the places in the library.
    PhoneAudiobooks(core::Library* library, const QString& dataFolder, QObject* parent = nullptr);
    ~PhoneAudiobooks() override;

    QAbstractItemModel* list() const { return m_model; }
    int count() const { return int(m_all.size()); }
    int shown() const { return m_model->rowCount(); }
    bool isLooking() const { return m_adding > 0; }
    QString search() const { return m_search; }
    void setSearch(const QString& text);

    // A folder from the phone's folder picker: an audiobook, or a folder of them.
    Q_INVOKABLE void addFolder(const QUrl& folder);
    Q_INVOKABLE bool pickFolder();                                   // with the system's own picker; false: with Qt's
    Q_INVOKABLE void remove(double id);                              // from the list; its files and its place stay
    Q_INVOKABLE QString titleOf(double id) const;

    // Into the player, at the place it was left at. True: there is such a one.
    Q_INVOKABLE bool open(double id);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void skip(int seconds);
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void goToChapter(int chapter);
    Q_INVOKABLE void goTo(double ms);                                // of the chapter
    Q_INVOKABLE void sleepAfter(int minutes);                        // 0: off
    Q_INVOKABLE void sleepAtEndOfChapter();
    Q_INVOKABLE void close();
    Q_INVOKABLE static QString clock(double ms);

    bool isChosen() const;
    bool isReady() const;
    bool isPlaying() const;
    QString title() const { return m_title; }
    QString author() const { return m_author; }
    QUrl cover() const;
    QString problem() const;
    int chapter() const;
    QVariantList chapters() const;
    QString speedText() const;
    int speed() const;
    void setSpeed(int percent);
    bool sleepsAtChapterEnd() const;
    double at() const;
    double length() const;
    QString atText() const { return clock(at()); }
    QString lengthText() const { return clock(length()); }
    QString place() const;
    QString shortPlace() const;
    QString sleepText() const;

    // What the list says, in the app's language chosen now.
    void retranslate();
    void giveWay(bool speaking) { if (m_player) m_player->giveWay(speaking); }   // to a word read aloud
    AudiobookPlayer* player() const { return m_player; }
    static void setEngineForTests(std::function<AudiobookPlayer::Engine*(QObject*)> make) { s_engine = std::move(make); }

signals:
    void listChanged();
    void changed();
    void chaptersChanged();
    void moved();
    void said(const QString& message);          // "Added 3 audiobooks."

private:
    struct Info {                                // read from the files once: how long it is, its picture, what they say
        qint64 ms = 0, size = 0;
        int files = 0;
        QString title, author, cover;            // cover: a file name in the pictures' folder
    };
    struct Item {
        qint64 id = 0, size = 0;
        int files = 0;
        QString path, title, author;
    };
    void onScanned(qint64 folder, const core::CatalogScan& scan);
    void readList();
    void showList();
    void readInfos();                            // of the audiobooks not read yet, in the background
    void loadInfos();
    void saveInfos() const;
    QUrl coverOf(const QString& path) const;
    QString titleOf(const Item& i) const;
    QString authorOf(const Item& i) const;
    void makePlayer();
    void keepPlace(const QString& path, const AudiobookPlayer::Saved& s);
    void tellAndroid();
    qint64 chapterStart() const;
    QString chapterName(int chapter) const;
    // A path in the list is its folder's and what is below it: "content://…/tree/…" + "/" + "Emma (158)".
    bool split(const QString& path, QString* folder, QString* below) const;
    static QString timeText(qint64 ms, bool left);

    static inline std::function<AudiobookPlayer::Engine*(QObject*)> s_engine;

    core::Library* m_library;
    QString m_folder;
    core::LocalCatalog* m_catalog;
    AudiobookListModel* m_model;
    AudiobookPlayer* m_player = nullptr;
    QList<Item> m_all;
    QString m_search;
    QHash<QString, Info> m_infos;                // by path
    QSet<QString> m_tried;
    QStringList m_removed;                       // of a folder that has others
    QHash<qint64, int> m_new;                    // folders being added, with how many audiobooks there were before
    int m_adding = 0;
    QString m_title, m_author, m_shownBook;
    QTimer m_tell;                               // Android's controls, once for all that changed together
    QTimer m_showSoon;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic<bool>> m_stop;
    bool m_reading = false;
};
