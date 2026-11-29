// Android's Back button on Android 13 and later (BackHandler.java): each press calls `onBack` on the app's thread
// (MobileApp::handleBack: a sheet or menu closes, else the screens go back one, and on the library a second press
// closes the app). Nothing on other systems.
#pragma once

#include <functional>

void installAndroidBackHandler(std::function<void()> onBack);
