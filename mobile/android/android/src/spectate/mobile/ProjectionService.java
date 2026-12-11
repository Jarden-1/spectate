package ratcast.engine;

import android.Manifest;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.app.KeyguardManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.Process;
import android.util.Log;

import java.text.DateFormat;
import java.util.Date;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

import spectate.mobile.GameOverlay;

/** Owns a user-authorized screen projection and permits the room microphone while sharing. */
public final class ProjectionService extends Service {
    private static final String TAG = "SpectateProjection";
    private static final String CHANNEL = "screen-sharing";
    private static final String SESSION_ID = "projectionSession";
    private static final String STOP = "spectate.mobile.STOP_PROJECTION";
    static final String SCREEN_OFF = "息屏后已结束共享";
    private static final int NOTIFICATION = 2;
    private static final Object LOCK = new Object();
    private static int nextId;
    private static Session active;

    private Session owner;
    private PowerManager.WakeLock wakeLock;

    private final BroadcastReceiver screenEvents = new BroadcastReceiver() {
        @Override public void onReceive(Context context, Intent intent) {
            if (!Intent.ACTION_SCREEN_OFF.equals(intent.getAction())) return;
            GameOverlay.hideForScreenOff();
            synchronized (LOCK) {
                if (owner != null && active == owner) {
                    owner.endLocked(SCREEN_OFF);
                    stopSelf();
                }
            }
        }
    };

    @Override public void onCreate() {
        super.onCreate();
        IntentFilter filter = new IntentFilter(Intent.ACTION_SCREEN_OFF);
        if (Build.VERSION.SDK_INT >= 33) registerReceiver(screenEvents, filter, Context.RECEIVER_NOT_EXPORTED);
        else registerReceiver(screenEvents, filter);
    }

    static boolean screenReady(Context context) {
        PowerManager power = context.getSystemService(PowerManager.class);
        KeyguardManager lock = context.getSystemService(KeyguardManager.class);
        return (power == null || power.isInteractive()) && (lock == null || !lock.isKeyguardLocked());
    }

    public static boolean endedOnScreenOff(Context context) {
        return SCREEN_OFF.equals(history(context).getString("event", ""));
    }

    static final class Session {
        private final Context app;
        private final int id;
        private final CountDownLatch ready = new CountDownLatch(1);
        private volatile boolean foreground;
        private volatile boolean ended;

        Session(Context app, int id) {
            this.app = app;
            this.id = id;
        }

        boolean awaitForeground(long millis) {
            try {
                return ready.await(millis, TimeUnit.MILLISECONDS) && foreground && !ended;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                return false;
            }
        }

        boolean stopped() { return ended; }

        void startedProjection() {
            synchronized (LOCK) {
                if (active == this) record(app, "录屏已启动", true);
            }
        }

        void stop(String reason) {
            synchronized (LOCK) {
                if (active != this) return;
                endLocked(reason);
                // A queued initial start will promote and then stop itself. A
                // foreground service already running can be stopped immediately.
                if (foreground) app.stopService(new Intent(app, ProjectionService.class));
            }
        }

        private void endLocked(String reason) {
            active = null;
            ended = true;
            ready.countDown();
            record(app, reason, false);
        }
    }

    static Session begin(Activity activity) {
        Context app = activity.getApplicationContext();
        if (!screenReady(app)) return null;
        synchronized (LOCK) {
            if (active != null) return null;
            Session session = new Session(app, ++nextId);
            active = session;
            record(app, "已授权，等待录屏服务", true);
            try {
                activity.startForegroundService(new Intent(app, ProjectionService.class)
                        .putExtra(SESSION_ID, session.id));
                return session;
            } catch (RuntimeException e) {
                Log.w(TAG, "Could not start projection service", e);
                session.endLocked("系统拒绝启动录屏服务");
                return null;
            }
        }
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        synchronized (LOCK) {
            int id = intent == null ? 0 : intent.getIntExtra(SESSION_ID, 0);
            Session session = active;
            if (intent != null && STOP.equals(intent.getAction())) {
                if (session != null && session.id == id) {
                    session.endLocked("已从通知停止共享");
                    stopSelf();
                } else if (session == null) {
                    stopSelf(startId);
                }
                return START_NOT_STICKY;
            }
            if (session != null && session.id != id) return START_NOT_STICKY;

            try {
                // Even a start cancelled while queued must satisfy Android's
                // startForegroundService contract before stopping this instance.
                promote(id, session != null);
                if (session == null || !screenReady(this)) {
                    if (session != null) session.endLocked(SCREEN_OFF);
                    stopSelf(startId);
                    return START_NOT_STICKY;
                }
                owner = session;
                PowerManager power = getSystemService(PowerManager.class);
                if (power != null && wakeLock == null) {
                    try {
                        wakeLock = power.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "Spectate:Projection");
                        wakeLock.acquire();
                    } catch (RuntimeException e) {
                        Log.w(TAG, "CPU wake lock unavailable", e);
                    }
                }
                record(this, "录屏前台服务运行中", true);
                session.foreground = true;
                session.ready.countDown();
            } catch (RuntimeException e) {
                Log.w(TAG, "Could not promote projection service", e);
                if (session != null && active == session)
                    session.endLocked("录屏服务未能进入前台");
                stopSelf(startId);
            }
        }
        return START_NOT_STICKY;
    }

    private void promote(int id, boolean sharing) {
        Notification notice = notification(id);
        int projection = ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION;
        if (sharing && Build.VERSION.SDK_INT >= 30
                && checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                        == PackageManager.PERMISSION_GRANTED) {
            try {
                startForeground(NOTIFICATION, notice, projection
                        | ServiceInfo.FOREGROUND_SERVICE_TYPE_MICROPHONE);
                return;
            } catch (SecurityException error) {
                Log.w(TAG, "Could not enable the microphone service type; continuing projection", error);
            }
        }
        startForeground(NOTIFICATION, notice, projection);
    }

    private Notification notification(int sessionId) {
        NotificationManager manager = getSystemService(NotificationManager.class);
        manager.createNotificationChannel(new NotificationChannel(CHANNEL, "屏幕共享",
                NotificationManager.IMPORTANCE_LOW));
        Intent stop = new Intent(this, ProjectionService.class)
                .setAction(STOP).putExtra(SESSION_ID, sessionId);
        Notification.Builder builder = new Notification.Builder(this, CHANNEL)
                .setSmallIcon(getApplicationInfo().icon)
                .setContentTitle("Spectate 正在共享屏幕")
                .setContentText("切到游戏后，电脑仍可观战")
                .setOnlyAlertOnce(true)
                .setOngoing(true)
                .addAction(new Notification.Action.Builder(null, "停止共享",
                        PendingIntent.getService(this, sessionId, stop, PendingIntent.FLAG_IMMUTABLE)).build());
        Intent open = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (open != null) builder.setContentIntent(PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_IMMUTABLE));
        return builder.build();
    }

    @Override
    public void onDestroy() {
        unregisterReceiver(screenEvents);
        synchronized (LOCK) {
            if (owner != null && active == owner) owner.endLocked("录屏前台服务已退出");
            if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
            wakeLock = null;
        }
        super.onDestroy();
    }

    private static SharedPreferences history(Context context) {
        return context.getSharedPreferences("projection-diagnostics", Context.MODE_PRIVATE);
    }

    private static void record(Context context, String event, boolean running) {
        Log.i(TAG, event);
        history(context).edit().putString("event", event)
                .putBoolean("running", running).putInt("pid", Process.myPid())
                .putLong("time", System.currentTimeMillis()).apply();
    }

    public static String report(Context context) {
        SharedPreferences previous = history(context);
        long time = previous.getLong("time", 0);
        if (time == 0) return "";
        int pid = previous.getInt("pid", 0);
        String report = "上次共享状态 " + previous.getString("event", "")
                + "\n时间 " + DateFormat.getDateTimeInstance().format(new Date(time))
                + "\n手机 " + Build.MODEL + " · Android " + Build.VERSION.RELEASE;
        if (pid != 0 && pid != Process.myPid() && previous.getBoolean("running", false)) {
            report += "\n共享过程中应用进程已更换";
            if (Build.VERSION.SDK_INT >= 30) {
                ActivityManager manager = context.getSystemService(ActivityManager.class);
                if (manager != null) {
                    for (ApplicationExitInfo info : manager.getHistoricalProcessExitReasons(
                            context.getPackageName(), pid, 3)) {
                        if (info.getTimestamp() < time) continue;
                        report += "\n系统进程退出原因 " + info.getReason();
                        break;
                    }
                }
            }
        }
        return report;
    }
}
