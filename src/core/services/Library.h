// The library database (SQLite, one file in the app data folder): the books (their files stay where they are),
// reading positions, cover thumbnails, collections, and appearance layers. Phase 4 adds annotations and the
// word log.
#pragma once

#include "core/position/Position.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

class QSqlDatabase;

namespace core {

struct BookMetadata;

struct LibraryBook {
    int id = 0;
    QString path;
    QString title;
    QString author;
    QString language;
    double progress = 0;       // 0..1
    QDateTime added;
    QDateTime lastOpened;      // invalid: never opened
    bool markedFinished = false;
    QString pageLabel, pageCount;   // "412", "1,180" when last read
    bool hasCover = false;
    bool localOnly = false;    // kept on this computer: never synced or uploaded

    bool finished() const { return markedFinished || progress >= 0.995; }
    bool started() const { return progress > 0.0005 || lastOpened.isValid(); }
};

struct Collection {
    int id = 0;
    QString name;
    int count = 0;
    QString made;   // when: with its number, which collection it is (LocalCatalog's own lists of books in it)
};

struct SavedPosition {
    Position position;
    QString cfi;
    double progress = 0;
    QString pageLabel, pageCount;
    // Reached by reading (pages turned there), not only jumped to. Only a place read goes to the other devices: a book
    // opened at a random page by accident moves nobody (the owner's request, 2026-11-29).
    bool read = true;
    // Where this device's screen began when the place was saved (the place itself can be further down it: a word
    // looked up or marked there, ReaderView::readHere). This device opens its own place there, on the screen that was
    // being read, not on one laid out from that word (the owner's report, 2026-12-16: the computer "keeps opening a
    // few pages ahead of where I actually was"). Kept on this device only.
    Position screen{-1, 0};
    QString screenCfi;
};

// Where an audiobook was left (app/AudiobookPlayer), by its folder or file. Audiobooks aren't rows of the books: the folders'
// list (LocalCatalog) has them, and this is what is remembered of the ones listened to. Kept on this device.
struct AudioPlace {
    QString path;
    QString title, author;
    QString file;              // the part, from the audiobook's folder
    qint64 ms = 0;             // in it
    double progress = 0;       // 0..1, of the whole book
    int speed = 100;           // percent
    bool finished = false;
    QDateTime heard;           // invalid: never (saving: now)
};

class Library {
public:
    ~Library();
    bool open(const QString& databaseFile, QString* error);
    bool isOpen() const { return m_open; }

    // Opening a book: adds it or updates its details, and records that it was opened. Returns its id (0 on failure).
    int touchBook(const QString& path, const BookMetadata& meta);
    // Adding a book to the library (import): adds it or updates its details, keeps the cover thumbnail (PNG).
    int addBook(const QString& path, const BookMetadata& meta, const QByteArray& coverPng, const QByteArray& contentHash = {});
    // A book already in the library that the file at `path` is a copy of: the same bytes (fingerprint), or the same
    // book in another file or format (the same title and authors, ignoring case, accents and punctuation, unless
    // the two are in different languages; or the same identifier and title). 0 when it's new (or when it's that
    // same path: adding it again updates it).
    int duplicateOf(const QString& path, const BookMetadata& meta, const QByteArray& contentHash);
    QSet<QString> bookPaths() const;   // every book's file, and the copies already found (canonical paths)
    void rememberDuplicate(const QString& path, int bookId);   // a folder check reads it no more
    int followHome(const QString& home);   // an iPad's app folder under its new name (MovedHome.h)

    // Folders and books kept on this computer only (the owner's request, 2026-12-28, for 78,000 books of Project Gutenberg):
    // a book from such a folder, however it is opened or added, is never sent to the other devices or uploaded. Its place,
    // highlights and notes stay here with it; the words looked up in it are in the word log as any others.
    QStringList localFolders() const;
    bool addLocalFolder(const QString& path);      // its books already in the library stay here from now on too
    void removeLocalFolder(const QString& path);   // its books keep their mark (setLocalOnly ends it, one book at a time)
    bool isInLocalFolder(const QString& path) const;
    bool isLocalOnly(int bookId) const;
    bool setLocalOnly(int bookId, bool on);        // false: no such book, or nothing to change

    // Audiobooks listened to.
    AudioPlace audioPlace(const QString& path) const;      // never heard: an empty path
    bool saveAudioPlace(const AudioPlace& a);
    QList<AudioPlace> audioPlaces(int limit = 20) const;   // the last heard first
    void removeAudioPlace(const QString& path);

    // The books in the library. A book another device has and this one doesn't (Sync: its file isn't here yet,
    // its path "sync:<fingerprint>.<ext>") only with `withElsewhere`.
    QList<LibraryBook> books(bool withElsewhere = false) const;
    QString contentHash(int bookId) const;   // the file's SHA-256 (hex), empty when not known yet
    QList<LibraryBook> recentBooks(int limit) const;   // opened books, most recent first
    LibraryBook book(int id) const;
    int bookIdForPath(const QString& path) const;
    QByteArray cover(int bookId) const;
    void setCover(int bookId, const QByteArray& png);   // a book only on Google Drive: its cover from there (Sync)
    bool removeBook(int bookId);                        // from the library only; the file is never touched
    bool setPath(int bookId, const QString& path);      // after the file was moved (Locate…)
    void setFinished(int bookId, bool finished);
    // Mark as Unread (the owner's request, 2026-12-04): not finished, never opened, every place in it forgotten (on the
    // other devices too, at the next sync). Highlights, notes, bookmarks, words and the reading time stay.
    bool markUnread(int bookId);
    // The places read before their book was marked unread, or before its place was set by hand (setPlaceHere), from
    // any device: deleted (after a sync brings the mark).
    static void forgetPlacesBeforeUnread(QSqlDatabase& db);
    // Set My Place Here (the owner's request, 2026-12-17): `pos` is the place in the book from now on, also when it
    // is behind the furthest place read or marked (which savePosition never goes back from). Every place read before,
    // on any device, is forgotten, here and (the time travels with the book, as Mark as Unread's does) on the other
    // devices at the next sync; they open at this place then. Reading on from here counts as before.
    bool setPlaceHere(int bookId, const SavedPosition& pos);
    // Edit Details… (the owner's request, 2026-11-30): the title and author shown everywhere, kept over the file's
    // own when it is opened again, and sent to the other devices. False for an empty title.
    bool setDetails(int bookId, const QString& title, const QString& author);

    // This device's place in a book. A place read (pos.read) is the one Sync sends; a place only jumped to is kept here
    // until pages are turned there. loadPosition: where this device was last, either kind.
    void savePosition(int bookId, const SavedPosition& pos);
    bool loadPosition(int bookId, SavedPosition* pos) const;

    QList<Collection> collections() const;              // by name
    int createCollection(const QString& name);          // 0 if the name is taken or empty
    bool renameCollection(int id, const QString& name);
    void deleteCollection(int id);                      // the books stay in the library
    void addToCollection(int collectionId, int bookId) { addToCollection(collectionId, QList<int>{bookId}); }
    void addToCollection(int collectionId, const QList<int>& bookIds);        // all in one go
    void removeFromCollection(int collectionId, int bookId) { removeFromCollection(collectionId, QList<int>{bookId}); }
    void removeFromCollection(int collectionId, const QList<int>& bookIds);
    QHash<int, QSet<int>> collectionMembers() const;    // collection id -> book ids

    // Appearance layers: "lang:<code>" or "book:<id>"; an empty layer removes the row.
    QJsonObject appearanceLayer(const QString& scope) const;
    void setAppearanceLayer(const QString& scope, const QJsonObject& layer);

    // Translation cache: a lookup's answer (TranslationResult JSON) by its key (TranslationRequest::cacheKey).
    // `provider`: which engine gave it (TranslationProvider::name()).
    QJsonObject cachedTranslation(const QString& key, QString* provider = nullptr) const;
    void cacheTranslation(const QString& key, const QString& provider, const QJsonObject& result);
    int cachedTranslationCount() const;

    static QString canonicalPath(const QString& path);
    QString connectionName() const { return m_connection; }   // for the word log, which shares the database

    // Tests only: libraries opened from now on don't wait for each write to reach the disk (SQLite's synchronous=OFF).
    // The test folders are on a hard disk, where each wait costs 10 to 30 ms; a throwaway library needs no protection
    // against a power cut. The app never calls this: its writes are waited for.
    static void setUnsafeFastWritesForTests(bool on) { s_fastWrites = on; }

private:
    static inline bool s_fastWrites = false;
    QString m_connection;
    bool m_open = false;
};

}  // namespace core
