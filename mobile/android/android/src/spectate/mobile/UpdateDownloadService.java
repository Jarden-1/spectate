package spectate.mobile;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

import java.io.File;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/** A user-initiated transfer may outlive the lobby. Never launch the installer here. */
public final class UpdateDownloadService extends Service {
    static final UpdateTransfer transfer = new UpdateTransfer();
    // Serialize manifest/cache cleanup and APK writes, including a retry after cancellation.
    static final ExecutorService worker = Executors.newSingleThreadExecutor();
    private static final String CHANNEL = "spectate_updates";
    private static final int ID = 24103;
    private final Handler main = new Handler(Looper.getMainLooper());
    private Future<?> job;
    private int ticket;

    static void start(Context context, UpdateRelease release) {
        int id = transfer.begin(release);
        try {
            context.startForegroundService(new Intent(context, UpdateDownloadService.class)
                    .putExtra("ticket", id));
        } catch (RuntimeException unavailable) {
            transfer.finish(id, null);
        }
    }

    static void cancel(Context context) {
        if (!transfer.running()) return;
        transfer.clear();
        context.stopService(new Intent(context, UpdateDownloadService.class));
    }

    @Override public IBinder onBind(Intent intent) { return null; }

    @Override public int onStartCommand(Intent intent, int flags, int startId) {
        int id = intent == null ? 0 : intent.getIntExtra("ticket", 0);
        if (!transfer.active(id)) {
            if (job == null) stopSelf(startId);
            return START_NOT_STICKY;
        }
        if (job != null) job.cancel(true);
        ticket = id;
        UpdateRelease release = transfer.release();
        try {
            NotificationManager notifications = getSystemService(NotificationManager.class);
            notifications.createNotificationChannel(new NotificationChannel(
                    CHANNEL, "版本更新", NotificationManager.IMPORTANCE_LOW));
            Notification.Builder notice = new Notification.Builder(this, CHANNEL)
                    .setSmallIcon(android.R.drawable.stat_sys_download)
                    .setContentTitle("Spectate 更新 " + release.name)
                    .setContentText("正在准备下载…")
                    .setOnlyAlertOnce(true).setOngoing(true).setProgress(100, 0, true);
            startForeground(ID, notice.build(), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            job = worker.submit(() -> {
                try {
                    File file = new UpdatePackage(getApplicationContext()).prepare(release,
                            percent -> main.post(() -> report(id, percent, notifications, notice)));
                    main.post(() -> complete(id, file));
                } catch (Exception error) {
                    main.post(() -> complete(id, null));
                }
            });
        } catch (RuntimeException unavailable) {
            complete(id, null);
        }
        return START_NOT_STICKY;
    }

    private void report(int id, int percent, NotificationManager notifications, Notification.Builder notice) {
        if (!transfer.active(id)) return;
        transfer.progress(id, percent);
        if (percent % 5 != 0) return;
        try {
            notifications.notify(ID, notice.setProgress(100, percent, false)
                    .setContentText(transfer.status()).build());
        } catch (RuntimeException ignored) {
            // A disabled notification must not stop an authorized download.
        }
    }

    private void complete(int id, File file) {
        if (!transfer.active(id)) return;
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
        transfer.finish(id, file);
    }

    @Override public void onTimeout(int startId, int fgsType) {
        complete(ticket, null);
    }

    @Override public void onDestroy() {
        if (job != null) job.cancel(true);
        transfer.finish(ticket, null);
        super.onDestroy();
    }
}
