package spectate.mobile;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;

import java.text.DateFormat;
import java.util.Date;
import java.util.concurrent.atomic.AtomicBoolean;

/** Retain one sample per stall for the report after reopening the app. */
public final class StallDiagnostics {
    private static final long INTERVAL = 1000;
    private static final long STALL = 4000;
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static final AtomicBoolean mainPending = new AtomicBoolean();
    private static volatile long mainBeat;
    private static volatile long qtBeat;
    private static volatile boolean foreground;
    private static volatile boolean inRoom;
    private static volatile String phase = "应用启动";
    private static Handler probe;
    private static boolean captured;

    private StallDiagnostics() {}

    public static synchronized void start(Context context) {
        if (probe != null) return;
        Context app = context.getApplicationContext();
        mainBeat = SystemClock.uptimeMillis();
        qtBeat = mainBeat;
        HandlerThread thread = new HandlerThread("SpectateStallProbe");
        thread.start();
        probe = new Handler(thread.getLooper());
        probe.postDelayed(new Runnable() {
            @Override public void run() {
                sample(app);
                probe.postDelayed(this, INTERVAL);
            }
        }, INTERVAL);
    }

    public static void setForeground(boolean visible) {
        if (visible) {
            mainBeat = SystemClock.uptimeMillis();
            qtBeat = mainBeat;
        }
        foreground = visible;
    }

    public static void pulse(boolean room) {
        qtBeat = SystemClock.uptimeMillis();
        inRoom = room;
    }

    public static void mark(String step) { phase = step; }

    private static void sample(Context app) {
        if (mainPending.compareAndSet(false, true)) {
            main.post(() -> {
                mainBeat = SystemClock.uptimeMillis();
                mainPending.set(false);
            });
        }
        PowerManager power = app.getSystemService(PowerManager.class);
        if ((!foreground && !inRoom) || (power != null && !power.isInteractive())) {
            captured = false;
            return;
        }
        long now = SystemClock.uptimeMillis();
        long androidDelay = Math.max(0, now - mainBeat);
        long qtDelay = Math.max(0, now - qtBeat);
        if (Math.max(androidDelay, qtDelay) < STALL) {
            captured = false;
            return;
        }
        if (captured) return;
        captured = true;
        StringBuilder result = new StringBuilder("上次卡顿采样 ")
                .append(DateFormat.getDateTimeInstance().format(new Date()))
                .append("\n最近操作 ").append(phase)
                .append("\nAndroid 界面心跳间隔 ").append(androidDelay).append(" 毫秒")
                .append("\nQt 界面心跳间隔 ").append(qtDelay).append(" 毫秒");
        if (androidDelay >= STALL) {
            StackTraceElement[] stack = Looper.getMainLooper().getThread().getStackTrace();
            for (int i = 0; i < Math.min(8, stack.length); ++i)
                result.append('\n').append(stack[i]);
        }
        history(app).edit().putString("last", result.toString()).commit();
    }

    private static SharedPreferences history(Context context) {
        return context.getSharedPreferences("stall-diagnostics", Context.MODE_PRIVATE);
    }

    public static String report(Context context) { return history(context).getString("last", ""); }
}
