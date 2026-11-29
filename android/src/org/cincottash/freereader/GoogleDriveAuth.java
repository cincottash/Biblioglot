// Sign in with Google on the phone, for Sync: Google Play services' AuthorizationClient asks for the one scope
// drive.appdata (the app's own hidden folder in the user's Drive) and gives an access token. The first time, and
// whenever Google needs the user to say yes again, its consent screen shows (interactive); otherwise the token comes
// at once. The answer goes to the app's C++ side (AndroidSignIn) through onToken.
package org.cincottash.freereader;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Intent;

import com.google.android.gms.auth.api.identity.AuthorizationRequest;
import com.google.android.gms.auth.api.identity.AuthorizationResult;
import com.google.android.gms.auth.api.identity.Identity;
import com.google.android.gms.common.api.Scope;

import java.util.Collections;

public class GoogleDriveAuth {
    public static final int REQUEST = 7311;
    private static final String SCOPE = "https://www.googleapis.com/auth/drive.appdata";

    // token: empty when there is none; error: why (empty when there is a token, or when Google needs the user);
    // needsUser: Google wants to show its consent screen, and this request wasn't allowed to.
    private static native void onToken(String token, String error, boolean needsUser);

    public static void authorize(final Activity activity, final boolean interactive) {
        try {
            AuthorizationRequest request = AuthorizationRequest.builder()
                    .setRequestedScopes(Collections.singletonList(new Scope(SCOPE)))
                    .build();
            Identity.getAuthorizationClient(activity).authorize(request)
                    .addOnSuccessListener(result -> {
                        if (result.hasResolution()) {
                            if (!interactive) {
                                onToken("", "", true);
                                return;
                            }
                            try {
                                PendingIntent pending = result.getPendingIntent();
                                activity.startIntentSenderForResult(pending.getIntentSender(), REQUEST, null, 0, 0, 0, null);
                            } catch (Exception e) {
                                onToken("", String.valueOf(e.getMessage()), false);
                            }
                        } else {
                            String token = result.getAccessToken();
                            onToken(token == null ? "" : token, token == null ? "Google gave no access." : "", false);
                        }
                    })
                    .addOnFailureListener(e -> onToken("", String.valueOf(e.getMessage()), false));
        } catch (Exception e) {
            onToken("", String.valueOf(e.getMessage()), false);
        }
    }

    // Google's consent screen closed: its answer.
    public static void handleResult(Activity activity, int resultCode, Intent data) {
        if (resultCode != Activity.RESULT_OK || data == null) {
            onToken("", "cancelled", false);
            return;
        }
        try {
            AuthorizationResult result = Identity.getAuthorizationClient(activity).getAuthorizationResultFromIntent(data);
            String token = result.getAccessToken();
            onToken(token == null ? "" : token, token == null ? "Google gave no access." : "", false);
        } catch (Exception e) {
            onToken("", String.valueOf(e.getMessage()), false);
        }
    }

    // The name the user gave this phone (Settings > About phone), else its model.
    public static String deviceName(Activity activity) {
        try {
            String name = android.provider.Settings.Global.getString(activity.getContentResolver(), "device_name");
            if (name != null && !name.trim().isEmpty()) return name.trim();
        } catch (Exception e) {
            // the model, below
        }
        return android.os.Build.MODEL;
    }
}
