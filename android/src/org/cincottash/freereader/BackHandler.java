// Android's Back button. Apps built for Android 16 get "predictive back": the system itself closes the app on Back
// unless the app registers its own handler, so Back closed Biblioglot instead of going back a screen (the owner's
// report, 2026-11-29, Galaxy S26). This handler gives each press to Qt as the Back key, the way older Android versions
// do, so the app goes back a screen, closes a sheet, and leaves from the library.
//
// The handler belongs to one activity. Android makes a new activity for the app when some settings change (the screen
// resolution, dark mode, the font size) while the app keeps running; a new activity has no handler, and Back closed the
// app again (the owner's report, 2026-11-29: "I'm still pressing the back button … and it's closing the app still").
// So every activity of the app gets the handler as it starts, not only the first one.
package org.cincottash.freereader;

import android.app.Activity;
import android.app.Application;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import java.util.WeakHashMap;

public class BackHandler {
    private static final String TAG = "BiblioglotBack";
    private static native void onBack();
    private static final WeakHashMap<Activity, Object> registered = new WeakHashMap<>();
    private static boolean watching = false;

    public static void install(final Activity activity) {
        Log.i(TAG, "install on API " + Build.VERSION.SDK_INT + ": " + (activity == null ? "no activity" : activity.getClass().getName()));
        if (Build.VERSION.SDK_INT < 33 || activity == null) return;   // older Android: Qt gets the Back key itself
        activity.runOnUiThread(() -> {
            register(activity);
            if (watching) return;
            watching = true;
            activity.getApplication().registerActivityLifecycleCallbacks(new Application.ActivityLifecycleCallbacks() {
                @Override public void onActivityCreated(Activity a, Bundle b) { register(a); }
                @Override public void onActivityStarted(Activity a) { register(a); }
                @Override public void onActivityResumed(Activity a) { register(a); }
                @Override public void onActivityPaused(Activity a) {}
                @Override public void onActivityStopped(Activity a) {}
                @Override public void onActivitySaveInstanceState(Activity a, Bundle b) {}
                @Override public void onActivityDestroyed(Activity a) { registered.remove(a); }
            });
        });
    }

    // The app's own activity only (not the Google sign-in's or the file picker's), once each.
    private static void register(Activity a) {
        if (Build.VERSION.SDK_INT < 33 || a == null || registered.containsKey(a)) return;
        if (!a.getPackageName().equals(a.getApplicationContext().getPackageName())) return;
        if (!a.getClass().getName().startsWith("org.qtproject.qt.android")) return;
        OnBackInvokedCallback cb = () -> {
            Log.i(TAG, "Back");
            onBack();
        };
        a.getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, cb);
        registered.put(a, cb);
        Log.i(TAG, "registered on " + a.getClass().getName());
    }
}
