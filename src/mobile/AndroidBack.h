// Android's Back button on Android 13 and later (BackHandler.java): each press reaches the app as the Back key, as
// on older versions, so the screens go back one at a time instead of the app closing. Nothing on other systems.
#pragma once

void installAndroidBackHandler();
