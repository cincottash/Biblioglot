// Touch feedback on the phone (the owner's request, 2026-11-29: a highlight is felt when it's done, since the finger
// covers the words). Android's own feedback patterns, through the window: no permission needed, and nothing when the
// phone's touch feedback is turned off.
package org.cincottash.freereader;

import android.app.Activity;
import android.os.Build;
import android.view.HapticFeedbackConstants;
import android.view.View;

public class Haptics {
    // kind: "confirm" (an action done, e.g. a highlight saved), "tick" (a word selected).
    public static void feedback(final Activity activity, final String kind) {
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            View view = activity.getWindow() == null ? null : activity.getWindow().getDecorView();
            if (view == null) return;
            int pattern;
            if ("confirm".equals(kind)) {
                pattern = Build.VERSION.SDK_INT >= 30 ? HapticFeedbackConstants.CONFIRM : HapticFeedbackConstants.LONG_PRESS;
            } else {
                pattern = HapticFeedbackConstants.LONG_PRESS;
            }
            view.performHapticFeedback(pattern);
        });
    }
}
