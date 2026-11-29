// Android's Back button. Apps built for Android 16 get "predictive back": the system itself closes the app on Back
// unless the app registers its own handler, so Back closed Biblioglot instead of going back a screen (the owner's
// report, 2026-11-29, Galaxy S26). This handler gives each press to Qt as the Back key, the way older Android versions
// do, so the app goes back a screen, closes a sheet, and leaves from the library.
package org.cincottash.freereader;

import android.app.Activity;
import android.os.Build;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

public class BackHandler {
    private static native void onBack();
    private static Object callback;   // the OnBackInvokedCallback (Android 13 and later)

    public static void install(final Activity activity) {
        if (Build.VERSION.SDK_INT < 33) return;   // older Android: Qt gets the Back key itself
        activity.runOnUiThread(() -> {
            if (callback != null) return;
            OnBackInvokedCallback cb = BackHandler::onBack;
            activity.getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb);
            callback = cb;
        });
    }
}
