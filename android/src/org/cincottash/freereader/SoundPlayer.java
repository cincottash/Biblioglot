// Plays the files of an audiobook with Android's own player, one at a time, also with the screen off and other apps in front.
// What is played next, the chapters and the place are the app's (AudiobookPlayer, C++): this says how far the file is and when
// it is over, and passes on what was tapped in Android's own controls (the notification, the lock screen, headphones, a car).
//
// Everything here runs on Android's main thread; the app's thread only leaves messages and never waits.
package org.cincottash.freereader;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.MediaPlayer;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;

public class SoundPlayer {
    // To the app. `file`: the number given to load(), so that a late word about the file before is told apart.
    private static native void onReady(int file, long lengthMs);
    private static native void onPlace(int file, long ms);
    private static native void onOver(int file);
    private static native void onProblem(int file, String what);
    // "play", "pause", "toggle", "next", "previous", "back", "on", "seek" (to `ms` of the chapter), "stop"
    private static native void onAsked(String what, long ms);

    private static final Handler main = new Handler(Looper.getMainLooper());
    private static final int PLACE_EVERY_MS = 250;

    private static Context app;
    private static MediaPlayer player;
    private static int file;
    private static boolean ready, wanted;          // the file can play; it is to play
    private static long from;                      // where to begin once it is ready
    private static float speed = 1, volume = 1;
    private static boolean pausedByOthers;         // a call, another app: goes on when they are done
    private static AudioFocusRequest focus;
    private static boolean hasFocus, listensForHeadphones;
    private static PowerManager.WakeLock awake;

    // For Android's own controls.
    static MediaSession session;
    static String title = "", author = "", chapter = "";
    static Bitmap cover;
    private static String coverFile = "";
    private static long shownMs, shownLength;
    static boolean shownPlaying;

    private static final AudioAttributes SPEECH = new AudioAttributes.Builder()
            .setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build();

    public static void load(final Context context, final int number, final String address, final long fromMs) {
        main.post(() -> {
            app = context.getApplicationContext();
            drop();
            wanted = false;   // play() follows when it goes on
            file = number;
            from = fromMs;
            player = new MediaPlayer();
            player.setAudioAttributes(SPEECH);
            player.setWakeMode(app, PowerManager.PARTIAL_WAKE_LOCK);   // plays on with the screen off
            player.setOnPreparedListener(p -> {
                if (p != player) return;
                ready = true;
                onReady(file, Math.max(0, p.getDuration()));
                p.setVolume(volume, volume);
                if (from > 0) p.seekTo(from, MediaPlayer.SEEK_CLOSEST);
                if (wanted) start();
            });
            player.setOnCompletionListener(p -> {
                if (p != player || !ready) return;
                main.removeCallbacks(tick);
                wanted = false;
                leaveFocus();   // unless the next file begins
                stayAwake();
                onOver(file);
            });
            player.setOnErrorListener((p, what, extra) -> {
                if (p == player) problem(extra == MediaPlayer.MEDIA_ERROR_UNSUPPORTED || extra == MediaPlayer.MEDIA_ERROR_MALFORMED ? "format" : "");
                return true;
            });
            try {
                player.setDataSource(app, Uri.parse(address));
                player.prepareAsync();
            } catch (Exception e) {
                problem("missing");
            }
        });
    }

    public static void play() {
        main.post(() -> {
            wanted = true;
            pausedByOthers = false;
            if (ready) start();
        });
    }

    public static void pause() {
        main.post(() -> {
            wanted = false;
            pausedByOthers = false;
            hold();
            leaveFocus();
        });
    }

    public static void seek(final long ms) {
        main.post(() -> {
            if (!ready) {
                from = ms;
                return;
            }
            player.seekTo(ms, MediaPlayer.SEEK_CLOSEST);
        });
    }

    public static void setSpeed(final float times) {
        main.post(() -> {
            speed = times;
            if (ready && player.isPlaying()) applySpeed();   // set on a pausing player it would begin to play
        });
    }

    public static void setVolume(final float v) {
        main.post(() -> {
            volume = v;
            if (ready) player.setVolume(v, v);
        });
    }

    // The audiobook closed: no sound, no notification.
    public static void close() {
        main.post(() -> {
            wanted = false;
            pausedByOthers = false;
            drop();
            leaveFocus();
            if (session != null) {
                session.setActive(false);
                session.release();
                session = null;
            }
            if (app != null) SoundService.end(app);
        });
    }

    // What Android's controls show: the chapter's time, as the app's own page.
    public static void show(final Context context, final String bookTitle, final String bookAuthor, final String chapterName, final String coverPath,
                            final long ms, final long length, final boolean playing) {
        main.post(() -> {
            app = context.getApplicationContext();
            title = bookTitle;
            author = bookAuthor;
            chapter = chapterName;
            shownMs = ms;
            shownLength = length;
            shownPlaying = playing;
            if (!coverPath.equals(coverFile)) {
                coverFile = coverPath;
                cover = coverPath.isEmpty() ? null : BitmapFactory.decodeFile(coverPath);
            }
            makeSession();
            tellSession();
            if (playing) SoundService.begin(app);
            else SoundService.rest(app);
        });
    }

    private static void start() {
        if (!askFocus()) {
            onAsked("pause", 0);   // a phone call goes on: Android gives the sound to nobody else
            return;
        }
        listen(true);
        try {
            player.start();
            applySpeed();
        } catch (IllegalStateException e) {
            problem("");
            return;
        }
        main.removeCallbacks(tick);
        main.post(tick);
    }

    // With the screen off the phone would sleep between two files, before the app has begun the next one: awake for that long.
    private static void stayAwake() {
        if (awake == null) {
            awake = ((PowerManager) app.getSystemService(Context.POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Biblioglot:next");
            awake.setReferenceCounted(false);
        }
        awake.acquire(10000);
    }

    private static void applySpeed() {
        try {
            if (player.getPlaybackParams().getSpeed() != speed) player.setPlaybackParams(player.getPlaybackParams().setSpeed(speed).setPitch(1));
        } catch (Exception e) {
            // a file this phone plays at normal speed only
        }
    }

    private static void hold() {
        main.removeCallbacks(tick);
        listen(false);
        if (ready && player.isPlaying()) {
            player.pause();
            onPlace(file, player.getCurrentPosition());
        }
    }

    private static void drop() {
        main.removeCallbacks(tick);
        listen(false);
        ready = false;
        if (player == null) return;
        MediaPlayer old = player;
        player = null;
        old.release();
    }

    private static void problem(String what) {
        int number = file;
        wanted = false;
        drop();
        leaveFocus();
        onProblem(number, what);
    }

    private static final Runnable tick = new Runnable() {
        @Override
        public void run() {
            if (!ready || !player.isPlaying()) return;
            onPlace(file, player.getCurrentPosition());
            main.postDelayed(this, PLACE_EVERY_MS);
        }
    };

    // ---- the sound shared with other apps

    private static AudioManager audio() { return (AudioManager) app.getSystemService(Context.AUDIO_SERVICE); }

    private static boolean askFocus() {
        if (hasFocus) return true;
        if (focus == null)
            focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                    .setAudioAttributes(SPEECH)
                    .setWillPauseWhenDucked(true)   // words under a navigation voice are lost: wait instead
                    .setOnAudioFocusChangeListener(change -> {
                        if (change == AudioManager.AUDIOFOCUS_GAIN) {
                            hasFocus = true;
                            if (pausedByOthers) {
                                pausedByOthers = false;
                                onAsked("play", 0);
                            }
                        } else {
                            hasFocus = false;   // Play during a call asks again, and is told no
                            if (!wanted) return;
                            hold();   // at once; the app follows
                            onAsked("pause", 0);
                            if (change == AudioManager.AUDIOFOCUS_LOSS) return;
                            // After the pause the app sends (which forgets it). A short sound may be over by then.
                            main.postDelayed(() -> {
                                if (wanted || player == null) return;
                                if (hasFocus) onAsked("play", 0);
                                else pausedByOthers = true;
                            }, 300);
                        }
                    }, main)
                    .build();
        hasFocus = audio().requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
        return hasFocus;
    }

    private static void leaveFocus() {
        // A pause made by others keeps its place in the queue, to go on afterwards.
        if (focus == null || app == null) return;
        main.removeCallbacks(giveUpFocus);
        main.postDelayed(giveUpFocus, 1000);
    }

    private static final Runnable giveUpFocus = () -> {
        if (wanted || pausedByOthers || focus == null) return;
        audio().abandonAudioFocusRequest(focus);
        hasFocus = false;
    };

    // Headphones pulled out: a pause, not the loudspeaker.
    private static final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            hold();
            onAsked("pause", 0);
        }
    };

    private static void listen(boolean on) {
        if (on == listensForHeadphones || app == null) return;
        listensForHeadphones = on;
        if (on) app.registerReceiver(unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        else app.unregisterReceiver(unplugged);
    }

    // ---- Android's own controls

    static void asked(String what) {
        main.post(() -> onAsked(what, 0));
    }

    private static void makeSession() {
        if (session != null) return;
        session = new MediaSession(app, "Biblioglot");
        session.setCallback(new MediaSession.Callback() {
            @Override public void onPlay() { onAsked("play", 0); }
            @Override public void onPause() { onAsked("pause", 0); }
            @Override public void onStop() { onAsked("pause", 0); }
            @Override public void onSkipToNext() { onAsked("next", 0); }
            @Override public void onSkipToPrevious() { onAsked("previous", 0); }
            @Override public void onRewind() { onAsked("back", 0); }
            @Override public void onFastForward() { onAsked("on", 0); }
            @Override public void onSeekTo(long ms) { onAsked("seek", ms); }
            @Override public void onCustomAction(String action, Bundle extras) { onAsked(action, 0); }
        }, main);
        session.setActive(true);
    }

    private static void tellSession() {
        MediaMetadata.Builder m = new MediaMetadata.Builder()
                .putString(MediaMetadata.METADATA_KEY_TITLE, chapter.isEmpty() ? title : chapter)
                .putString(MediaMetadata.METADATA_KEY_ARTIST, title)
                .putString(MediaMetadata.METADATA_KEY_ALBUM, title)
                .putString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST, author)
                .putLong(MediaMetadata.METADATA_KEY_DURATION, shownLength);
        if (cover != null) m.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, cover);
        session.setMetadata(m.build());
        session.setPlaybackState(new PlaybackState.Builder()
                .setActions(PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP
                        | PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS | PlaybackState.ACTION_REWIND
                        | PlaybackState.ACTION_FAST_FORWARD | PlaybackState.ACTION_SEEK_TO)
                .addCustomAction("back", "15", R.drawable.sound_back)
                .addCustomAction("on", "30", R.drawable.sound_on)
                .setState(shownPlaying ? PlaybackState.STATE_PLAYING : PlaybackState.STATE_PAUSED, shownMs, shownPlaying ? speed : 0)
                .build());
    }

    // For the check on the emulator: what plays now, in one line.
    public static String state() {
        return "file " + file + (ready ? " ready" : " not ready") + (wanted ? " wanted" : " held") + " speed " + speed + " API " + Build.VERSION.SDK_INT;
    }
}
