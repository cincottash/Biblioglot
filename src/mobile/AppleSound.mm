// PhoneSound.h on an iPad or iPhone: Qt's player (Apple's own underneath) goes on with the screen off, with the controls of
// the lock screen and the Control Center, and folders are chosen in the Files app's picker.
#include "PhoneSound.h"

#include <QDir>
#include <QHash>
#include <QMutex>

#import <AVFoundation/AVFoundation.h>
#import <MediaPlayer/MediaPlayer.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

namespace {

// ---- the folders chosen: the right to read one is kept as a "bookmark", which finds it again also under another name

NSString* const kFolders = @"audiobookFolders";   // {the address it was chosen under: its bookmark}

QMutex g_lock;   // the folders are looked through on a thread of their own
QHash<QString, QString>& placesNow()
{
    static QHash<QString, QString> h;
    return h;
}

// "/private/var/…" and "/var/…" are the same.
QString plain(const QString& path)
{
    const QString p = QDir::cleanPath(path);
    return p.startsWith(QLatin1String("/private/var/")) ? p.mid(8) : p;
}

void openKeptFolders()
{
    static bool done = false;
    if (done) return;
    done = true;
    NSDictionary<NSString*, NSData*>* kept = [NSUserDefaults.standardUserDefaults dictionaryForKey:kFolders];
    for (NSString* was in kept) {
        BOOL old = NO;
        NSURL* url = [NSURL URLByResolvingBookmarkData:kept[was] options:0 relativeToURL:nil bookmarkDataIsStale:&old error:nil];
        if (!url || ![url startAccessingSecurityScopedResource]) continue;   // for as long as the app runs
        placesNow().insert(plain(QString::fromNSString(was)), QString::fromNSString(url.path));
    }
}

void keepFolderUrl(NSURL* url)
{
    [url startAccessingSecurityScopedResource];
    NSData* bookmark = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
    if (!bookmark) return;
    NSMutableDictionary* kept = [[NSUserDefaults.standardUserDefaults dictionaryForKey:kFolders] mutableCopy] ?: [NSMutableDictionary dictionary];
    kept[plain(QString::fromNSString(url.path)).toNSString()] = bookmark;
    [NSUserDefaults.standardUserDefaults setObject:kept forKey:kFolders];
}

// Where a folder kept, or something in one, is now.
QString placeNow(const QString& folder)
{
    QMutexLocker lock(&g_lock);
    openKeptFolders();
    const QString p = plain(folder);
    for (auto it = placesNow().cbegin(); it != placesNow().cend(); ++it)
        if (p == it.key() || p.startsWith(it.key() + QLatin1Char('/'))) return it.value() + p.mid(it.key().size());
    return folder;
}

// ---- the controls outside the app

std::function<void(const QString&, qint64)> g_asked;

void ask(const char* what, qint64 ms = 0)
{
    const QString w = QString::fromLatin1(what);
    dispatch_async(dispatch_get_main_queue(), ^{ if (g_asked) g_asked(w, ms); });
}

void setControls(bool on)
{
    MPRemoteCommandCenter* c = MPRemoteCommandCenter.sharedCommandCenter;
    static bool made = false;
    if (!made && on) {
        made = true;
        auto add = [](MPRemoteCommand* command, const char* what) {
            [command addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent*) {
                ask(what);
                return MPRemoteCommandHandlerStatusSuccess;
            }];
        };
        add(c.playCommand, "play");
        add(c.pauseCommand, "pause");
        add(c.nextTrackCommand, "next");
        add(c.previousTrackCommand, "previous");
        c.skipBackwardCommand.preferredIntervals = @[ @15 ];
        add(c.skipBackwardCommand, "back");
        c.skipForwardCommand.preferredIntervals = @[ @30 ];
        add(c.skipForwardCommand, "on");
        [c.changePlaybackPositionCommand addTargetWithHandler:^MPRemoteCommandHandlerStatus(MPRemoteCommandEvent* e) {
            ask("seek", qint64(static_cast<MPChangePlaybackPositionCommandEvent*>(e).positionTime * 1000));
            return MPRemoteCommandHandlerStatusSuccess;
        }];
        // A call, or the headphones pulled out: quiet.
        NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
        [center addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* n) {
            if ([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeBegan) ask("pause");
        }];
        [center addObserverForName:AVAudioSessionRouteChangeNotification object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification* n) {
            if ([n.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue] == AVAudioSessionRouteChangeReasonOldDeviceUnavailable) ask("pause");
        }];
    }
    for (MPRemoteCommand* command in @[ c.playCommand, c.pauseCommand, c.nextTrackCommand, c.previousTrackCommand, c.skipBackwardCommand,
                                        c.skipForwardCommand, c.changePlaybackPositionCommand ])
        command.enabled = on;
}

}  // namespace

@interface BiblioglotFolderPicker : NSObject <UIDocumentPickerDelegate>
@property(nonatomic, copy) void (^picked)(NSURL*);
@end
@implementation BiblioglotFolderPicker
- (void)documentPicker:(UIDocumentPickerViewController*)controller didPickDocumentsAtURLs:(NSArray<NSURL*>*)urls
{
    if (urls.count > 0 && self.picked) self.picked(urls.firstObject);
}
@end

namespace phone_sound {

AudiobookPlayer::Engine* newEngine(QObject* parent) { return AudiobookPlayer::systemEngine(parent); }

bool filesIn(const QString& folder, const QString& below, const std::function<bool(const File&)>& found)
{
    return plainFilesIn(placeNow(folder), below, found);
}

bool pickFolder(std::function<void(const QUrl&)> picked)
{
    static BiblioglotFolderPicker* delegate = nil;   // the picker itself doesn't hold on to it
    delegate = [[BiblioglotFolderPicker alloc] init];
    delegate.picked = ^(NSURL* url) {
        {
            QMutexLocker lock(&g_lock);
            keepFolderUrl(url);
        }
        picked(QUrl::fromLocalFile(QString::fromNSString(url.path)));
    };
    UIDocumentPickerViewController* picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ]];
    picker.delegate = delegate;
    UIViewController* top = nil;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes)
        if ([scene isKindOfClass:UIWindowScene.class])
            for (UIWindow* w in static_cast<UIWindowScene*>(scene).windows)
                if (!top || w.isKeyWindow) top = w.rootViewController;
    [top presentViewController:picker animated:YES completion:nil];
    return true;
}

void keepFolder(const QString&) {}   // when it is chosen: only then may the right be kept

void giveUpFolder(const QString& folder)
{
    QMutexLocker lock(&g_lock);
    const QString p = plain(folder);
    placesNow().remove(p);
    NSMutableDictionary* kept = [[NSUserDefaults.standardUserDefaults dictionaryForKey:kFolders] mutableCopy];
    [kept removeObjectForKey:p.toNSString()];
    if (kept) [NSUserDefaults.standardUserDefaults setObject:kept forKey:kFolders];
}

void showControls(const Shown& s)
{
    // The live conversation leaves the sound set up for a call.
    AVAudioSession* session = AVAudioSession.sharedInstance;
    if (s.playing && ![session.category isEqualToString:AVAudioSessionCategoryPlayback])
        [session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio options:0 error:nil];
    setControls(true);
    NSMutableDictionary* info = [NSMutableDictionary dictionary];
    info[MPMediaItemPropertyTitle] = (s.chapter.isEmpty() ? s.title : s.chapter).toNSString();
    info[MPMediaItemPropertyAlbumTitle] = s.title.toNSString();
    info[MPMediaItemPropertyArtist] = s.author.toNSString();
    info[MPMediaItemPropertyPlaybackDuration] = @(double(s.length) / 1000);
    info[MPNowPlayingInfoPropertyElapsedPlaybackTime] = @(double(s.ms) / 1000);
    info[MPNowPlayingInfoPropertyPlaybackRate] = @(s.playing ? 1.0 : 0.0);
    static QString coverOf;
    static MPMediaItemArtwork* cover = nil;
    if (coverOf != s.cover) {
        coverOf = s.cover;
        UIImage* picture = s.cover.isEmpty() ? nil : [UIImage imageWithContentsOfFile:s.cover.toNSString()];
        cover = picture ? [[MPMediaItemArtwork alloc] initWithBoundsSize:picture.size requestHandler:^UIImage*(CGSize) { return picture; }] : nil;
    }
    if (cover) info[MPMediaItemPropertyArtwork] = cover;
    MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo = info;
}

void closeControls()
{
    MPNowPlayingInfoCenter.defaultCenter.nowPlayingInfo = nil;
    setControls(false);
}

void onAsked(std::function<void(const QString&, qint64)> asked) { g_asked = std::move(asked); }

}  // namespace phone_sound
