// Sync between devices: the same library, positions, highlights, notes, bookmarks, Word List, practice, statistics
// and chosen settings on a phone and a computer.
//
// How it works
// - The library database keeps a change time (sync_modified) on every record that syncs, and a tombstone for every
//   record deleted, through SQLite triggers: every code path in both apps counts, with nothing to remember.
// - Each device writes only its own file (all it knows, newest version of each record) and reads the others'. Two
//   devices never write the same file, so nothing is lost to two writes at once. Merging keeps the newer of two
//   versions of a record; a deletion wins over an older record and loses to a newer one.
// - Records are matched across devices by what they are, not by row numbers: books by their file's SHA-256, words by
//   language and dictionary form, cards by word and direction, highlights and reviews by a random id given once.
// - Reading time is kept per device (each device's own log, summed by the statistics), so nothing counts twice.
// Where the files are kept is up to the caller: a folder (tests, or a folder synced by another program), Google
// Drive's app folder (the apps).
#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QSet>
#include <QString>

class QSqlDatabase;

namespace core {

class Library;

namespace sync {

// The library database's sync columns, tables and triggers (Library::open, schema version 10).
bool installSchema(QSqlDatabase& db, QString* error);
// Every time the library opens: a merge cut short (the app closed half-way) never leaves changes untracked.
void resetApplying(QSqlDatabase& db);

struct DeviceInfo {
    QString id;          // random, given once per library
    QString name;        // "Windows PC", "Galaxy S26"
    QString platform;    // "windows", "linux", "android"
    QDateTime written;   // when it last wrote its file
};

struct MergeResult {
    bool ok = true;
    QString error;
    QList<DeviceInfo> from;        // the devices merged
    int added = 0, updated = 0, removed = 0;
    QSet<QString> booksChanged;    // fingerprints of books whose place, highlights or notes changed
    bool settingsChanged = false;
    bool changed() const { return added || updated || removed; }
    void add(const MergeResult& other);
};

class SyncEngine {
public:
    explicit SyncEngine(Library* library);
    bool isReady() const;

    QString deviceId() const;
    DeviceInfo device() const;
    void setDevice(const QString& name, const QString& platform);
    // This device's file: "device-<id>.bgsync".
    QString fileName() const;
    static bool isDeviceFile(const QString& name);
    static QString deviceIdOf(const QString& fileName);

    // Everything this device syncs, compressed (qCompress'd JSON). `contentHash`: a fingerprint of what is in it
    // (not when it was written), so an unchanged library needn't be uploaded again.
    QByteArray exportState(QString* contentHash = nullptr) const;
    // Another device's file into this library. Never this device's own file.
    MergeResult merge(const QByteArray& file);
    // Books added by opening them have no fingerprint yet, so they can't sync: read their files (at most `limit`
    // books; -1: all). Returns how many got one.
    int fillMissingHashes(int limit = -1);

    // Settings shared between devices, chosen by each app: a JSON value per key; the newest wins.
    void setSetting(const QString& key, const QJsonValue& value);
    QJsonValue setting(const QString& key) const;
    QJsonObject settings() const;

    // The other devices this library has merged, newest first.
    QList<DeviceInfo> otherDevices() const;
    // The device that read a book last, when it was another one (its id); empty when it was this one.
    QString positionFrom(int bookId) const;

private:
    QString m_connection;
};

// A folder the devices share (tests, or a folder another program keeps the same on each device): merges every other
// device's file found there, then writes this device's (with theirs now in it).
MergeResult syncWithFolder(SyncEngine& engine, const QString& folder);

}  // namespace sync
}  // namespace core
