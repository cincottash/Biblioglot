// Keeps the app running while an audiobook plays, and shows Android's controls for it (the notification with play, pause and the
// skips, also on the lock screen). Android ends an app in the background without it.
package org.cincottash.freereader;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

public class SoundService extends Service {
    private static final String CHANNEL = "audiobook";
    private static final int ID = 1;
    // Paused this long, Android may end the app again; the place is kept.
    private static final long REST_MS = 10 * 60 * 1000;

    private static SoundService running;
    private static boolean starting;
    private static final Handler main = new Handler(Looper.getMainLooper());

    static void begin(Context app) {
        main.removeCallbacks(giveUp);
        if (running != null) {
            running.show(true);
            return;
        }
        if (starting) return;
        try {
            app.startForegroundService(new Intent(app, SoundService.class));
            starting = true;
        } catch (Exception e) {
            // Not allowed from the background just now: it plays for as long as Android lets the app run.
        }
    }

    // Paused: the controls stay, to go on from there.
    static void rest(Context app) {
        if (running == null) return;
        running.show(false);
        main.removeCallbacks(giveUp);
        main.postDelayed(giveUp, REST_MS);
    }

    static void end(Context app) {
        main.removeCallbacks(giveUp);
        if (running != null) {
            running.stopForeground(STOP_FOREGROUND_REMOVE);
            running.stopSelf();
        }
    }

    private static final Runnable giveUp = () -> {
        if (running != null) running.stopForeground(STOP_FOREGROUND_DETACH);
    };

    @Override
    public void onCreate() {
        super.onCreate();
        running = this;
        NotificationChannel c = new NotificationChannel(CHANNEL, getString(R.string.audiobook_channel), NotificationManager.IMPORTANCE_LOW);
        c.setShowBadge(false);
        getSystemService(NotificationManager.class).createNotificationChannel(c);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        starting = false;
        String what = intent == null ? null : intent.getAction();
        // Android wants the notification within seconds of every start.
        show(SoundPlayer.shownPlaying || what == null);
        if (SoundPlayer.session == null) {
            // Closed meanwhile, or a notification left over from an app that has ended.
            stopForeground(STOP_FOREGROUND_REMOVE);
            getSystemService(NotificationManager.class).cancel(ID);
            stopSelf();
        } else if (what != null) {
            SoundPlayer.asked(what);
        } else if (!SoundPlayer.shownPlaying) {
            rest(this);
        }
        return START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        running = null;
        starting = false;
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }

    private void show(boolean foreground) {
        Notification n = notification();
        if (!foreground) {
            getSystemService(NotificationManager.class).notify(ID, n);
            return;
        }
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
            else startForeground(ID, n);
        } catch (Exception e) {
            getSystemService(NotificationManager.class).notify(ID, n);
        }
    }

    private PendingIntent ask(String what, int code) {
        return PendingIntent.getService(this, code, new Intent(this, SoundService.class).setAction(what), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private Notification.Action action(int icon, int text, String what, int code) {
        return new Notification.Action.Builder(Icon.createWithResource(this, icon), getString(text), ask(what, code)).build();
    }

    private Notification notification() {
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        Notification.MediaStyle style = new Notification.MediaStyle().setShowActionsInCompactView(0, 1, 2);
        if (SoundPlayer.session != null) style.setMediaSession(SoundPlayer.session.getSessionToken());
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
                .setSmallIcon(R.drawable.sound_small)
                .setContentTitle(SoundPlayer.chapter.isEmpty() ? SoundPlayer.title : SoundPlayer.chapter)
                .setContentText(SoundPlayer.title)
                .setVisibility(Notification.VISIBILITY_PUBLIC)
                .setShowWhen(false)
                .setOngoing(SoundPlayer.shownPlaying)
                .setCategory(Notification.CATEGORY_TRANSPORT)
                .addAction(action(R.drawable.sound_back, R.string.audiobook_back, "back", 1))
                .addAction(SoundPlayer.shownPlaying ? action(R.drawable.sound_pause, R.string.audiobook_pause, "pause", 2)
                                                    : action(R.drawable.sound_play, R.string.audiobook_play, "play", 3))
                .addAction(action(R.drawable.sound_on, R.string.audiobook_on, "on", 4))
                .setStyle(style);
        if (SoundPlayer.cover != null) b.setLargeIcon(SoundPlayer.cover);
        if (open != null) b.setContentIntent(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE));
        return b.build();
    }
}
