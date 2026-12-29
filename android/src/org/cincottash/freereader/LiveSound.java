// The sound of Speak's live conversation (src/app/TalkSound.cpp): the microphone and the voice at the same time, as in a
// call, so that Android takes the voice it plays out of what the microphone hears. The app asks for what came and hands
// over what is to be played every 20 ms; nothing here waits.
package org.cincottash.freereader;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioFocusRequest;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioRecord;
import android.media.AudioTrack;
import android.media.MediaRecorder;
import android.media.audiofx.AcousticEchoCanceler;
import android.os.Build;
import android.view.WindowManager;

public final class LiveSound {
    private static final int HEARD = 16000, SPOKEN = 24000;   // samples a second, 16-bit mono

    private static AudioRecord in;
    private static AudioTrack out;
    private static AcousticEchoCanceler echo;
    private static AudioFocusRequest focus;
    private static int modeBefore;
    private static long written;      // samples, since the last hush
    private static final byte[] buffer = new byte[HEARD / 5 * 2];

    private LiveSound() {}

    // Empty when it works, else why not (for the log).
    @SuppressLint("MissingPermission")   // asked for before (TalkSound::start)
    public static synchronized String start(Context c) {
        try {
            AudioManager am = (AudioManager) c.getSystemService(Context.AUDIO_SERVICE);
            modeBefore = am.getMode();
            AudioAttributes call = new AudioAttributes.Builder()
                    .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION).setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build();
            focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT).setAudioAttributes(call).build();
            am.requestAudioFocus(focus);
            am.setMode(AudioManager.MODE_IN_COMMUNICATION);
            route(am);

            int least = AudioRecord.getMinBufferSize(HEARD, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT);
            in = new AudioRecord(MediaRecorder.AudioSource.VOICE_COMMUNICATION, HEARD, AudioFormat.CHANNEL_IN_MONO,
                    AudioFormat.ENCODING_PCM_16BIT, Math.max(2 * least, HEARD));   // half a second: a busy moment loses nothing
            if (in.getState() != AudioRecord.STATE_INITIALIZED) return failed(c, "no microphone");
            if (AcousticEchoCanceler.isAvailable()) {
                echo = AcousticEchoCanceler.create(in.getAudioSessionId());
                if (echo != null) echo.setEnabled(true);
            }
            least = AudioTrack.getMinBufferSize(SPOKEN, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT);
            out = new AudioTrack.Builder().setAudioAttributes(call)
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(SPOKEN).setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                    .setBufferSizeInBytes(Math.max(least, SPOKEN * 2 / 4)).setTransferMode(AudioTrack.MODE_STREAM).build();
            if (out.getState() != AudioTrack.STATE_INITIALIZED) return failed(c, "no loudspeaker");
            written = 0;
            out.play();
            in.startRecording();
            if (in.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING) return failed(c, "the microphone is in use");
            keepScreen(c, true);
            return "";
        } catch (RuntimeException e) {
            return failed(c, e.toString());
        }
    }

    private static String failed(Context c, String why) {
        stop(c);
        return why;
    }

    // Aloud, not at the ear as in a call; into a headset when one is there.
    private static void route(AudioManager am) {
        if (Build.VERSION.SDK_INT < 31) {
            boolean worn = false;
            for (AudioDeviceInfo d : am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) worn |= rank(d.getType()) > 1;
            am.setSpeakerphoneOn(!worn);
            return;
        }
        AudioDeviceInfo best = null;
        for (AudioDeviceInfo d : am.getAvailableCommunicationDevices())
            if (rank(d.getType()) > 0 && (best == null || rank(d.getType()) > rank(best.getType()))) best = d;
        if (best != null) am.setCommunicationDevice(best);
    }

    private static int rank(int type) {
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return 1;
            case AudioDeviceInfo.TYPE_BLUETOOTH_SCO: return 2;
            case 26: return 3;   // TYPE_BLE_HEADSET (Android 12)
            case AudioDeviceInfo.TYPE_HEARING_AID: return 3;
            case AudioDeviceInfo.TYPE_USB_HEADSET: return 4;
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: return 5;
            case AudioDeviceInfo.TYPE_WIRED_HEADSET: return 6;
            default: return 0;
        }
    }

    // What the microphone heard since the last time.
    public static synchronized byte[] read() {
        if (in == null) return new byte[0];
        int n = in.read(buffer, 0, buffer.length, AudioRecord.READ_NON_BLOCKING);
        byte[] got = new byte[Math.max(0, n)];
        System.arraycopy(buffer, 0, got, 0, got.length);
        return got;
    }

    public static synchronized int write(byte[] pcm) {
        if (out == null) return 0;
        int n = out.write(pcm, 0, pcm.length, AudioTrack.WRITE_NON_BLOCKING);
        if (n > 0) written += n / 2;
        return n;
    }

    // Milliseconds handed over and not played yet.
    public static synchronized int waiting() {
        if (out == null) return 0;
        long played = out.getPlaybackHeadPosition() & 0xffffffffL;
        return (int) Math.max(0, (written - played) * 1000 / SPOKEN);
    }

    public static synchronized void hush() {
        if (out == null) return;
        out.pause();
        out.flush();   // the head position starts at 0 again
        written = 0;
        out.play();
    }

    public static synchronized void stop(Context c) {
        if (echo != null) echo.release();
        echo = null;
        if (in != null) {
            try { in.stop(); } catch (IllegalStateException e) { /* it never started */ }
            in.release();
        }
        in = null;
        if (out != null) {
            try { out.pause(); out.flush(); } catch (IllegalStateException e) { /* the same */ }
            out.release();
        }
        out = null;
        AudioManager am = (AudioManager) c.getSystemService(Context.AUDIO_SERVICE);
        if (Build.VERSION.SDK_INT < 31) am.setSpeakerphoneOn(false);
        else am.clearCommunicationDevice();
        am.setMode(modeBefore == AudioManager.MODE_IN_COMMUNICATION ? AudioManager.MODE_NORMAL : modeBefore);
        if (focus != null) am.abandonAudioFocusRequest(focus);
        focus = null;
        keepScreen(c, false);
    }

    // Nobody touches the phone while talking: its screen stays on, or the conversation would end with it.
    private static void keepScreen(Context c, boolean on) {
        if (!(c instanceof Activity)) return;
        Activity a = (Activity) c;
        a.runOnUiThread(() -> {
            if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        });
    }

    // For the check on the emulator.
    public static synchronized String state() {
        return in == null ? "off" : "on, echo " + (echo != null && echo.getEnabled() ? "taken out" : "left in") + ", waiting " + waiting() + " ms, API " + Build.VERSION.SDK_INT;
    }
}
