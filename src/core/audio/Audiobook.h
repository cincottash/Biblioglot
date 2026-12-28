// An audiobook (the owner's request, 2026-12-28: "make sure that you have support for audiobooks, because I'm also
// downloading all the audiobooks from Project Gutenberg"): a folder of sound files, or one file, played as one book. Here:
// its files in their order, how long each is, its chapters and its cover, read from the files' own headers (no decoding).
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

namespace core::audio {

struct Mark {                  // a chapter inside a file
    QString title;
    qint64 ms = 0;
};

struct Details {               // what a file says of itself
    qint64 ms = 0;             // how long it is, 0 when it doesn't say
    QString title, album, author;
    QByteArray cover;          // a JPEG or PNG
    QList<Mark> chapters;      // an .m4b's own, in order
};
Details readDetails(const QString& file);

// The sound files of an audiobook in the order they are played: the numbers in their names by their size ("Part 2" before
// "Part 10"). A book kept in more than one format ("mp3" and "ogg" folders) once, in the one that plays everywhere.
QStringList audioFiles(const QString& folderOrFile);
struct SoundFile {
    QString name;              // inside the folder: "mp3/01.mp3"
    QString file;              // what opens it: a path, or an address (Android's content://…)
};
QList<SoundFile> audioFiles(const QList<SoundFile>& inFolder);   // the same, from all the sound files there are

struct Part {
    QString file;
    QString name;              // inside the book's folder ("CD 1/01.mp3"): its place is kept by it
    QString title;             // empty when neither the file nor its name says ("9551-01.mp3")
    qint64 ms = 0;             // its length; corrected by the player once it is known exactly
};

struct Place {
    int part = 0;
    qint64 ms = 0;             // in that part
    friend bool operator==(const Place&, const Place&) = default;
};

struct Chapter {
    QString title;             // empty: only its number is known
    Place from;
};

struct Audiobook {
    QString path;              // the folder or the file
    QString title, author;     // as the files say, else empty
    QByteArray cover;
    QList<Part> parts;
    QList<Chapter> chapters;   // each file, or the marks inside it
    bool missing = false;      // the folder isn't there

    bool isEmpty() const { return parts.isEmpty(); }
    qint64 totalMs() const;
    qint64 timeAt(const Place& p) const;     // since the book's beginning
    Place placeAt(qint64 ms) const;          // the other way round, inside the book
    int chapterAt(const Place& p) const;     // -1 for a book with none
    qint64 chapterMs(int chapter) const;     // how long it is
    double progressAt(const Place& p) const; // 0..1
};
// Reads every file's header: a moment for a whole book on a fast disk, seconds on a slow one, so on a thread of its own.
// Ends early when `stop` is set.
Audiobook openAudiobook(const QString& folderOrFile, const std::atomic<bool>* stop = nullptr);
Audiobook openAudiobook(const QString& path, const QList<SoundFile>& inFolder, const std::atomic<bool>* stop = nullptr);

// "1:02:03", "4:05": a time as the player shows it.
QString clock(qint64 ms);

}  // namespace core::audio
