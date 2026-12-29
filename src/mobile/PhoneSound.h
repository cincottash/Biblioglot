// What the phone's audiobooks need from Android: its own player, which goes on with the screen off (SoundPlayer.java and
// SoundService.java), its controls in the notification and on the lock screen, and folders chosen in its folder picker
// (SoundFolder.java). The same on an iPad or iPhone (AppleSound.mm). Elsewhere, for tests on a computer: Qt's player and
// plain folders, and no controls.
#pragma once

#include "app/AudiobookPlayer.h"

#include <QString>
#include <QUrl>

#include <functional>

namespace phone_sound {

AudiobookPlayer::Engine* newEngine(QObject* parent);

struct File {
    QString name;              // inside the folder looked in: "Emma (158)/01.mp3"
    QString address;           // what opens it
    qint64 size = 0;
    qint64 modified = 0;       // seconds since 1970
};
// The sound files of a folder, or of the part `below` it ("Emma (158)", or one file). False: it isn't there, or the app may
// no longer read it. Takes a while with many files: called on a thread of its own.
bool filesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found);
// The same for a folder that needs no asking.
bool plainFilesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found);
// The system's own folder picker, where Qt's doesn't keep the right to read the folder (an iPad's). False: Qt's will do.
bool pickFolder(std::function<void(const QUrl&)> picked);
// The app may read a chosen folder also after the next start, until it is given up.
void keepFolder(const QString& folder);
void giveUpFolder(const QString& folder);

// Android's own controls: what they show, and what is asked there: "play", "pause", "next", "previous", "back" (15 seconds),
// "on" (30 seconds), "seek" (to `ms` of the chapter).
struct Shown {
    QString title, author, chapter, cover;   // cover: a picture file
    qint64 ms = 0, length = 0;               // in the chapter
    bool playing = false;
};
void showControls(const Shown& s);
void closeControls();
void onAsked(std::function<void(const QString& what, qint64 ms)> asked);

}  // namespace phone_sound
