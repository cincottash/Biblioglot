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
//
// Guards (the owner's requests, 2026-11-29: "I don't want a sync to accidentally overwrite my data", "make sure that
// all of the highlights are there … no highlights ever get deleted", "careful that if I accidentally open a book … to a
// random page … that is where it's going to sync me to"):
// - Recently Deleted: every highlight, note and bookmark deleted on a device, by hand or by a sync, stays in its
//   Recently Deleted (a database trigger: every way of deleting counts), and can be restored; restored, it comes back
//   on every device (its change time is then newer than the deletion).
// - A pause before big deletions: a device's file that would delete more than kDeletionLimit highlights, notes and
//   bookmarks, or any book, has those deletions held back until the owner says Delete or Keep. Keep brings them back on
//   the device that deleted them.
// - Undo Last Sync: what a sync removed or replaced of the highlights, notes and bookmarks is kept, and put back as a
//   new change (so it goes to the other devices too). A safety copy of the whole library is also made once a day,
//   before the first sync that merges anything (the last 7 kept).
// - Each device keeps its own place: another device's place never replaces this one's, and a page only jumped to (no
//   pages turned there yet) never leaves the device. A book opens where this device was last; at a page jumped to,
//   Back to Page … goes to the place read. Another device's place read opens instead when it was read since and is
//   further on; this device's own place is then offered as Back to Page …
#pragma once

#include "Library.h"

#include <QByteArray>
#include <QDateTime>
#include <QFuture>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

class QSqlDatabase;

namespace core {

namespace sync {

// The library database's sync columns, tables and triggers (Library::open, schema version 10).
bool installSchema(QSqlDatabase& db, QString* error);
// The guards' tables and triggers (schema version 11).
bool installGuards(QSqlDatabase& db, QString* error);
// Decks synced (schema version 20; the owner's request, 2026-12-10: "yes decks should sync"): change times and
// tombstones for decks (by name, any capitals) and the words in them (by deck name and word key).
bool installDeckSync(QSqlDatabase& db, QString* error);
// Every time the library opens: a merge cut short (the app closed half-way) never leaves changes untracked.
void resetApplying(QSqlDatabase& db);

struct DeviceInfo {
    QString id;          // random, given once per library
    QString name;        // "Windows PC", "Galaxy S26"
    QString platform;    // "windows", "linux", "android"
    QDateTime written;   // when it last wrote its file
};

// Deletions from another device held back until the owner says Delete or Keep.
struct HeldDeletions {
    QString deviceId, deviceName;
    int notes = 0;          // highlights, notes and bookmarks
    QStringList books;      // the books' titles
    bool any() const { return notes > 0 || !books.isEmpty(); }
};

struct MergeResult {
    bool ok = true;
    QString error;
    QList<DeviceInfo> from;        // the devices merged
    int added = 0, updated = 0, removed = 0;
    QSet<QString> booksChanged;    // fingerprints of books whose place, highlights or notes changed
    bool settingsChanged = false;
    QList<HeldDeletions> held;     // deletions held back by this merge
    bool changed() const { return added || updated || removed; }
    void add(const MergeResult& other);
};

// A highlight, note or bookmark in Recently Deleted.
struct DeletedNote {
    QString uid;
    int kind = 0;                  // Annotation::Kind
    QString text, note, color, pageLabel, chapter, bookTitle;
    QDateTime deleted;
    QString by;                    // the device it was deleted on, when a sync brought the deletion here; empty: here
    bool canRestore = false;       // its book is in the library
};

// What a sync removed or replaced, for Undo Last Sync.
struct LastSyncChanges {
    QDateTime when;                // local time
    int notes = 0;                 // highlights, notes and bookmarks that can be put back
};

// Where a book opens (placeToOpen).
struct PlaceChoice {
    bool found = false;
    SavedPosition open;
    QString openDevice;            // the device that read there (its name); empty: this device
    bool news = false;             // another device's place, read there or arrived here since this device was last in
                                   // the book: a sync that brings it moves the open book there, or offers it
    bool hasBack = false;          // the place read (opened at a jump), or this device's own (opened at another's)
    SavedPosition back;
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
    // The same on a worker thread, with a database connection of its own: with thousands of words and highlights it
    // takes half a second on a fast PC, and the screen stood still that long at every sync (the owner's report of a
    // laggy phone, 2026-12-28). It holds what the library held when it was called, or a little later.
    struct StateFile {
        QByteArray data;       // empty: it couldn't be read
        QString contentHash;
    };
    QFuture<StateFile> exportInBackground() const;
    // Different whenever anything in the library has changed since (this connection's changes and others').
    QString changesMark() const;
    // Another device's file into this library. Never this device's own file.
    MergeResult merge(const QByteArray& file) { return merge(read(file)); }
    // Its first half, for a worker thread: unpacked and read.
    struct DeviceFile {
        QJsonObject root;
        QString error;
    };
    static DeviceFile read(const QByteArray& file);
    MergeResult merge(const DeviceFile& file);
    // Books added by opening them have no fingerprint yet, so they can't sync: read their files (at most `limit`
    // books; -1: all). Returns how many got one.
    int fillMissingHashes(int limit = -1);

    // Settings shared between devices, chosen by each app: a JSON value per key; the newest wins.
    void setSetting(const QString& key, const QJsonValue& value);
    QJsonValue setting(const QString& key) const;
    QJsonObject settings() const;

    // The other devices this library has merged, newest first.
    QList<DeviceInfo> otherDevices() const;

    // A pause before big deletions: more than this many highlights, notes and bookmarks deleted by one device's file,
    // or any book, wait for the owner.
    static constexpr int kDeletionLimit = 10;
    void setDeletionLimit(int n) { m_deletionLimit = n; }
    QList<HeldDeletions> heldDeletions() const;
    void keepHeld();     // they stay here, and come back on the device that deleted them
    void deleteHeld();   // deleted here too (into Recently Deleted)

    // A sync begins: what it removes or replaces is what Undo Last Sync puts back.
    void beginSync();
    LastSyncChanges lastSyncChanges() const;
    int undoLastSync();   // how many were put back

    // Once a day, before the first sync that merges anything: a copy of the library database in "Safety Copies" next
    // to it (the last `keep` kept). Returns the copy's path; empty when none was due or it failed.
    QString safetyCopy(int keep = 7);
    QFuture<QString> safetyCopyInBackground(int keep = 7) const;

private:
    QString m_connection;
    int m_deletionLimit = kDeletionLimit;
};

// Recently Deleted: newest first (`limit` at most).
QList<DeletedNote> recentlyDeleted(const Library* library, int limit = 1000);
// Back in its book, and on every device. False when its book isn't in the library.
bool restoreDeleted(Library* library, const QString& uid);

// Where a book opens (see the guards above); open.read false: a page jumped to. found false: no place anywhere (the
// book's start).
PlaceChoice placeToOpen(const Library* library, int bookId);

// A folder the devices share (tests, or a folder another program keeps the same on each device): merges every other
// device's file found there, then writes this device's (with theirs now in it).
MergeResult syncWithFolder(SyncEngine& engine, const QString& folder);

}  // namespace sync
}  // namespace core
