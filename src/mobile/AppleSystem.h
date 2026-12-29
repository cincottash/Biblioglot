// What the touch app needs from an iPad or iPhone itself, beside what AndroidSystem.h names (AppleSystem.mm has that too).
#pragma once

#include <QString>
#include <QUrl>

#include <functional>

namespace apple_system {

// The voices and audiobooks are heard also when the iPad is set to silent, as in any player.
void prepareSound();
// Left for another app, an iPad's app is stopped within seconds. This asks for the time a last sync needs (about 25 s);
// `false`, back in the app, gives it back.
void finishAfterLeaving(bool left);
// "iPad": the name others see it under in Settings > Sync, and what the app's texts call it.
QString deviceName();
// A page on the web over the app (Google's sign-in). Not in Safari: the app would be put to sleep behind it, and couldn't
// take the answer. `closed`: the reader closed it themselves.
void openPage(const QUrl& url, std::function<void()> closed);
void closePage();
// A touch to feel, on an iPhone (iPads have none): the kinds of Haptics.java.
void haptic(const QString& kind);

}  // namespace apple_system
