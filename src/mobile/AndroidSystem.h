// What the touch app needs from Android itself: the room the status and navigation bars take (from Android 15 on,
// apps draw under them), and dark or light icons in those bars to suit the theme. The same on an iPad or iPhone
// (AppleSystem.mm). Elsewhere: nothing.
#pragma once

#include <QMargins>
#include <QObject>
#include <QString>

#include <functional>

namespace android_system {

// The system bars' size in device-independent pixels, given to `done` later on `context`'s thread (never waited for:
// see the .cpp); nothing off Android, or before the window is shown.
void requestSystemBarInsets(QObject* context, std::function<void(QMargins)> done);
// The plain background shown until the app's first picture is there (the manifest's splash_screen_drawable) goes.
void hideStartBackground();
// Dark icons on a light theme (`light`), light icons on a dark one.
void setLightSystemBars(bool light);
// The font size chosen in Android's settings: 1 is the usual one, 1.3 is 30 percent larger. 1 off Android.
double fontScale();
// Android's share sheet with this text (email, Drive, Keep, messages…); false off Android (nothing is shown).
bool shareText(const QString& chooserTitle, const QString& subject, const QString& text, const QString& mimeType);

}  // namespace android_system
