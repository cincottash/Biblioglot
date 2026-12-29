#include "AppleSystem.h"

#include "AndroidSystem.h"

#include <QDir>
#include <QFile>
#include <QMetaObject>

#include <cmath>
#include <utility>

#import <AVFoundation/AVFoundation.h>
#import <SafariServices/SafariServices.h>
#import <UIKit/UIKit.h>

// Everything here runs on the app's one thread: on an iPad Qt's is Apple's main thread.

namespace {

UIWindow* appWindow()
{
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (![scene isKindOfClass:UIWindowScene.class]) continue;
        UIWindow* first = nil;
        for (UIWindow* w in static_cast<UIWindowScene*>(scene).windows) {
            if (w.isKeyWindow) return w;
            if (!first) first = w;
        }
        if (first) return first;
    }
    return nil;
}

UIViewController* topController()
{
    UIViewController* c = appWindow().rootViewController;
    while (c.presentedViewController && !c.presentedViewController.isBeingDismissed) c = c.presentedViewController;
    return c;
}

std::function<void()> g_pageClosed;

}  // namespace

@interface BiblioglotPageDelegate : NSObject <SFSafariViewControllerDelegate>
@end
@implementation BiblioglotPageDelegate
- (void)safariViewControllerDidFinish:(SFSafariViewController*)controller
{
    if (const auto closed = std::exchange(g_pageClosed, {})) closed();
}
@end

namespace {
__weak SFSafariViewController* g_page = nil;
BiblioglotPageDelegate* g_pageDelegate = nil;
UIBackgroundTaskIdentifier g_lastWork = UIBackgroundTaskInvalid;

void endLastWork()
{
    if (g_lastWork == UIBackgroundTaskInvalid) return;
    [UIApplication.sharedApplication endBackgroundTask:std::exchange(g_lastWork, UIBackgroundTaskInvalid)];
}
}

namespace apple_system {

void prepareSound()
{
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio options:0 error:nil];
}

void finishAfterLeaving(bool left)
{
    if (!left) return endLastWork();
    if (g_lastWork != UIBackgroundTaskInvalid) return;   // leaving comes in steps
    g_lastWork = [UIApplication.sharedApplication beginBackgroundTaskWithName:@"Last sync" expirationHandler:^{ endLastWork(); }];
    const UIBackgroundTaskIdentifier mine = g_lastWork;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
      if (g_lastWork == mine) endLastWork();
    });
}

QString deviceName() { return QString::fromNSString(UIDevice.currentDevice.model); }

void openPage(const QUrl& url, std::function<void()> closed)
{
    UIViewController* top = topController();
    if (!top) return;
    if (!g_pageDelegate) g_pageDelegate = [[BiblioglotPageDelegate alloc] init];
    g_pageClosed = std::move(closed);
    SFSafariViewController* page = [[SFSafariViewController alloc] initWithURL:url.toNSURL()];
    page.delegate = g_pageDelegate;
    page.modalPresentationStyle = UIModalPresentationPageSheet;
    g_page = page;
    [top presentViewController:page animated:YES completion:nil];
}

void closePage()
{
    g_pageClosed = {};
    [g_page dismissViewControllerAnimated:YES completion:nil];
    g_page = nil;
}

void haptic(const QString& kind)
{
    if (kind == QLatin1String("confirm") || kind == QLatin1String("reject")) {
        UINotificationFeedbackGenerator* g = [[UINotificationFeedbackGenerator alloc] init];
        [g notificationOccurred:kind == QLatin1String("confirm") ? UINotificationFeedbackTypeSuccess : UINotificationFeedbackTypeError];
        return;
    }
    const UIImpactFeedbackStyle style = kind == QLatin1String("light")   ? UIImpactFeedbackStyleLight
                                        : kind == QLatin1String("press") ? UIImpactFeedbackStyleMedium
                                                                         : UIImpactFeedbackStyleRigid;
    [[[UIImpactFeedbackGenerator alloc] initWithStyle:style] impactOccurred];
}

}  // namespace apple_system

namespace android_system {

void requestSystemBarInsets(QObject* context, std::function<void(QMargins)> done)
{
    const UIEdgeInsets in = appWindow().safeAreaInsets;
    const QMargins m(int(std::ceil(in.left)), int(std::ceil(in.top)), int(std::ceil(in.right)), int(std::ceil(in.bottom)));
    // Later, as on Android: whoever asks may be in the middle of something.
    QMetaObject::invokeMethod(context, [done, m] { done(m); }, Qt::QueuedConnection);
}

void setLightSystemBars(bool light)
{
    // The status bar's words, the keyboard, the file picker: all as light or dark as the app's theme.
    appWindow().overrideUserInterfaceStyle = light ? UIUserInterfaceStyleLight : UIUserInterfaceStyleDark;
}

double fontScale() { return [UIFontMetrics.defaultMetrics scaledValueForValue:100] / 100.0; }

bool shareText(const QString&, const QString& subject, const QString& text, const QString&)
{
    // As a file with its name: saved into Files, sent by AirDrop or mail.
    const QString path = QDir::temp().filePath(subject);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(text.toUtf8()) < 0) return false;
    f.close();
    UIViewController* top = topController();
    if (!top) return false;
    UIActivityViewController* sheet = [[UIActivityViewController alloc] initWithActivityItems:@[ [NSURL fileURLWithPath:path.toNSString()] ]
                                                                         applicationActivities:nil];
    // An iPad shows it as a bubble that must point somewhere: at nothing, in the middle.
    sheet.popoverPresentationController.sourceView = top.view;
    sheet.popoverPresentationController.sourceRect = CGRectMake(CGRectGetMidX(top.view.bounds), CGRectGetMidY(top.view.bounds), 0, 0);
    sheet.popoverPresentationController.permittedArrowDirections = 0;
    [top presentViewController:sheet animated:YES completion:nil];
    return true;
}

}  // namespace android_system
