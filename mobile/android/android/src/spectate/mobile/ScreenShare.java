package ratcast.engine;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioPlaybackCaptureConfiguration;
import android.media.AudioRecord;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Display;
import android.view.Surface;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import spectate.mobile.CaptureSize;
import spectate.mobile.CaptureTransition;
import spectate.mobile.ScreenEvents;
import spectate.mobile.GameLauncher;

/**
 * The screen shared through MediaProjection, for the engine's captures of
 * the screen and of what the applications play (engine/src/android/
 * projection.cpp): the system's consent asked for through ScreenConsent, the
 * projection made once ProjectionService is in the foreground —
 * Android allows it no other way — the screen mirrored into the Surface the
 * engine gives, what other applications play read by an AudioRecord of the
 * projection's, this one's own left out. A projection that the user stops
 * (the status bar, the notification) or another takes says so through
 * stopped(). Any thread but the main one: ask's answer and project() wait
 * on it.
 */
public final class ScreenShare {
    private static final String TAG = "ratcast";
    /** How long project() waits for the dedicated foreground service. */
    private static final long FOREGROUND_MILLIS = 5000;
    private static volatile int nextLongestSide = CaptureSize.HD;

    /** The share ScreenConsent asks for; null when none is asking. */
    private static ScreenShare asking;

    private final Context context;  // the activity the engine was given, which shows the dialog
    private final Context application;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final CountDownLatch answered = new CountDownLatch(1);
    private int result = Activity.RESULT_CANCELED;
    private Intent data;
    private ScreenConsent consent;  // while it shows the dialog
    private MediaProjection projection;
    private MediaProjection.Callback callback;
    private final CaptureTransition transition = new CaptureTransition();
    private VirtualDisplay display;
    private volatile boolean stopped;
    private ProjectionService.Session projectionSession;
    private final int longestSide = nextLongestSide;
    private static volatile int[] overlayCaptureSize;

    public static int[] capturedSize() { return overlayCaptureSize; }

    public static void setQuality(int limit) {
        nextLongestSide = CaptureSize.limit(limit);
    }

    public ScreenShare(Context context) {
        this.context = context;
        application = context.getApplicationContext();
    }

    /** The system's dialog shown; false if it cannot be. */
    public boolean ask() {
        synchronized (ScreenShare.class) {
            asking = this;
        }
        Intent intent = new Intent(context, ScreenConsent.class);
        if (!(context instanceof Activity)) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        try {
            context.startActivity(intent);
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "the screen cannot be asked for: " + e);
            synchronized (ScreenShare.class) {
                asking = null;
            }
            return false;
        }
    }

    /** 1 allowed, 0 refused, -1 not answered within `millis`. */
    public int answer(long millis) {
        try {
            if (!answered.await(millis, TimeUnit.MILLISECONDS)) return -1;
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            return 0;
        }
        return result == Activity.RESULT_OK && data != null ? 1 : 0;
    }

    /** Asking given up: the dialog closed, as if refused. */
    public void cancel() {
        ScreenConsent shown;
        synchronized (ScreenShare.class) {
            if (asking == this) asking = null;
            shown = consent;
            consent = null;
            if (projectionSession != null) projectionSession.stop("共享授权已取消");
        }
        if (shown != null) main.post(shown::close);
        answered.countDown();
    }

    /** The share ScreenConsent `activity` asks for, which it is told of. */
    static ScreenShare consenting(ScreenConsent activity) {
        synchronized (ScreenShare.class) {
            if (asking != null) asking.consent = activity;
            return asking;
        }
    }

    /** The user's answer, from ScreenConsent. */
    void answered(Activity activity, int result, Intent data) {
        synchronized (ScreenShare.class) {
            if (asking != this) return;
            asking = null;
            consent = null;
            if (result == Activity.RESULT_OK && data != null)
                projectionSession = ProjectionService.begin(activity);
            this.result = result;
            this.data = data;
        }
        answered.countDown();
    }

    /** The projection made, once allowed; false if it cannot be. */
    public boolean project() {
        if (projectionSession == null || !projectionSession.awaitForeground(FOREGROUND_MILLIS)) {
            Log.w(TAG, "the screen is not shared: no foreground service of a projection's");
            if (projectionSession != null) projectionSession.stop("录屏前台服务未就绪");
            return false;
        }
        MediaProjectionManager manager = application.getSystemService(MediaProjectionManager.class);
        try {
            projection = manager.getMediaProjection(result, data);
        } catch (RuntimeException e) {
            Log.w(TAG, "the screen is not shared: " + e);
        }
        if (projection == null) {
            projectionSession.stop("系统未创建录屏会话");
            return false;
        }
        callback = new MediaProjection.Callback() {
            @Override
            public void onCapturedContentResize(int width, int height) {
                if (stopped || width <= 0 || height <= 0) return;
                transition.resize(width, height);
                Log.i(TAG, "projection content " + width + "x" + height
                        + ", longest side budget " + longestSide);
            }

            @Override
            public void onCapturedContentVisibilityChanged(boolean visible) {
                if (!stopped) transition.visibility(visible);
            }

            @Override
            public void onStop() {
                stopped = true;
                projectionSession.stop(!ScreenEvents.sleeping() && ScreenEvents.isReady(application)
                        ? "系统结束了录屏会话" : ProjectionService.SCREEN_OFF);
            }
        };
        overlayCaptureSize = null;
        try {
            projection.registerCallback(callback, main);
        } catch (RuntimeException error) {
            Log.w(TAG, "Projection callback unavailable", error);
            close();
            return false;
        }
        projectionSession.startedProjection();
        return true;
    }

    /** The screen as it is now: width, height (as it is turned) and density. */
    @SuppressWarnings("deprecation")  // getRealMetrics(), the same from Android 10 on
    public int[] screen() {
        Display shown = application.getSystemService(DisplayManager.class)
                .getDisplay(Display.DEFAULT_DISPLAY);
        if (shown == null || !shown.isValid()) return null;
        DisplayMetrics metrics = new DisplayMetrics();
        shown.getRealMetrics(metrics);
        return transition.sample(metrics.widthPixels, metrics.heightPixels, metrics.densityDpi,
                longestSide, ScreenEvents.sleeping(), ScreenEvents.displayEpoch());
    }

    /** The screen mirrored into `surface`, `width` x `height`; false if it cannot be. */
    public boolean show(Surface surface, int width, int height, int dpi) {
        if (stopped()) return false;
        try {
            if (display == null) {
                display = projection.createVirtualDisplay("ratcast", width, height, dpi,
                        DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, surface, null, null);
                if (display == null) return false;
            } else {
                display.setSurface(null);
                display.resize(width, height, dpi);
                display.setSurface(surface);
            }
            overlayCaptureSize = new int[] {width, height};
            return true;
        } catch (RuntimeException e) {
            Log.w(TAG, "the screen is not shown: " + e);
            return false;
        }
    }

    /** Mirrored no more, until shown again. */
    public void hide() {
        try {
            if (display != null && !stopped) display.setSurface(null);
        } catch (RuntimeException error) {
            Log.w(TAG, "Display already detached", error);
        }
    }

    /** Whether the projection was stopped: by the user, or by another. */
    public boolean stopped() {
        return stopped || (projectionSession != null && projectionSession.stopped());
    }

    /**
     * Only the installed game's eligible playback. Never fall back to the
     * entire device when the game or audio permission is unavailable.
     */
    public AudioRecord sound(int rate, int channels) {
        AudioRecord record = null;
        try {
            int gameUid = application.getPackageManager().getApplicationInfo(GameLauncher.GAME_PACKAGE, 0).uid;
            AudioPlaybackCaptureConfiguration heard =
                    new AudioPlaybackCaptureConfiguration.Builder(projection)
                            .addMatchingUsage(AudioAttributes.USAGE_MEDIA)
                            .addMatchingUsage(AudioAttributes.USAGE_GAME)
                            .addMatchingUsage(AudioAttributes.USAGE_UNKNOWN)
                            .addMatchingUid(gameUid)
                            .build();
            AudioFormat format = new AudioFormat.Builder()
                    .setEncoding(AudioFormat.ENCODING_PCM_FLOAT)
                    .setSampleRate(rate)
                    .setChannelMask(channels == 1 ? AudioFormat.CHANNEL_IN_MONO
                                                  : AudioFormat.CHANNEL_IN_STEREO)
                    .build();
            // A tenth of a second at least, for reads of 10 ms.
            int bytes = Math.max(AudioRecord.getMinBufferSize(rate,
                                         channels == 1 ? AudioFormat.CHANNEL_IN_MONO
                                                       : AudioFormat.CHANNEL_IN_STEREO,
                                         AudioFormat.ENCODING_PCM_FLOAT),
                    rate / 10 * channels * 4);
            record = new AudioRecord.Builder()
                    .setAudioFormat(format)
                    .setBufferSizeInBytes(bytes)
                    .setAudioPlaybackCaptureConfig(heard)
                    .build();
            record.startRecording();
            if (record.getRecordingState() != AudioRecord.RECORDSTATE_RECORDING)
                throw new IllegalStateException("Playback capture unavailable");
            return record;
        } catch (PackageManager.NameNotFoundException | RuntimeException e) {
            if (record != null) record.release();
            Log.w(TAG, "the applications' sound is not heard: " + e);
            return null;
        }
    }

    /** The screen shared no more: the display and projection let go. */
    public void close() {
        stopped = true;
        overlayCaptureSize = null;
        if (projectionSession != null) projectionSession.stop("共享已停止");
        if (display != null) {
            try {
                display.release();
            } catch (RuntimeException error) {
                Log.w(TAG, "Virtual display already released", error);
            }
            display = null;
        }
        if (projection != null) {
            try {
                if (callback != null) projection.unregisterCallback(callback);
            } catch (RuntimeException error) {
                Log.w(TAG, "Projection callback already detached", error);
            }
            try {
                projection.stop();
            } catch (RuntimeException error) {
                Log.w(TAG, "Projection already stopped", error);
            }
            projection = null;
        }
    }
}
