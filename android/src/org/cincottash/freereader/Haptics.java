// Touch feedback on the phone (the owner's requests, 2026-11-29: a highlight is felt when it's done, since the finger
// covers the words; then "more haptic feedback for other events"). Android's own feedback patterns, through the
// window: no permission needed, and nothing when the phone's touch feedback is turned off.
package org.cincottash.freereader;

import android.app.Activity;
import android.os.Build;
import android.view.HapticFeedbackConstants;
import android.view.View;

public class Haptics {
    // kind: "confirm" (something done: a highlight, a bookmark, a note, a word kept), "reject" (gone or not known: a
    // card swiped left, something deleted), "tick" (a word selected by a long press), "light" (a small step: a card
    // turned over, a pull far enough to refresh, a copy), "press" (a key-like press).
    public static void feedback(final Activity activity, final String kind) {
        if (activity == null) return;
        activity.runOnUiThread(() -> {
            View view = activity.getWindow() == null ? null : activity.getWindow().getDecorView();
            if (view == null) return;
            final boolean api30 = Build.VERSION.SDK_INT >= 30;
            int pattern;
            switch (kind) {
                case "confirm": pattern = api30 ? HapticFeedbackConstants.CONFIRM : HapticFeedbackConstants.LONG_PRESS; break;
                case "reject": pattern = api30 ? HapticFeedbackConstants.REJECT : HapticFeedbackConstants.LONG_PRESS; break;
                case "light": pattern = HapticFeedbackConstants.CLOCK_TICK; break;
                case "press": pattern = HapticFeedbackConstants.VIRTUAL_KEY; break;
                default: pattern = HapticFeedbackConstants.LONG_PRESS; break;   // "tick": a long press took
            }
            view.performHapticFeedback(pattern);
        });
    }
}
