package spectate.mobile;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.provider.Settings;
import android.widget.Toast;

import java.io.File;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/** UI state belongs to this Activity. Only a foreground lobby can present an update. */
final class AppUpdates {
    private static final ExecutorService WORKER = Executors.newSingleThreadExecutor();
    private final Activity activity;
    private boolean foreground;
    private boolean inLobby;
    private boolean checked;
    private boolean manual;
    private int generation;
    private Future<?> job;
    private AlertDialog dialog;
    private Runnable deferred;

    AppUpdates(Activity activity) {
        this.activity = activity;
    }

    void resume() {
        foreground = true;
        if (deferred != null && inLobby) {
            Runnable action = deferred;
            deferred = null;
            action.run();
        } else {
            check(false);
        }
    }

    void pause() {
        foreground = false;
    }

    void lobby(boolean available, boolean requested) {
        inLobby = available;
        if (available) check(requested);
        else cancel();
    }

    void close() {
        inLobby = false;
        cancel();
    }

    private void cancel() {
        generation++;
        if (job != null) job.cancel(true);
        job = null;
        deferred = null;
        dismiss();
    }

    private void dismiss() {
        if (dialog != null) dialog.dismiss();
        dialog = null;
    }

    private void finish(int ticket, Runnable action) {
        activity.runOnUiThread(() -> {
            if (ticket != generation || !inLobby) return;
            job = null;
            dismiss();
            if (foreground) action.run();
            else deferred = action;
        });
    }

    private void toast(String message) {
        Toast.makeText(activity, message, Toast.LENGTH_SHORT).show();
    }

    private void check(boolean requested) {
        if (!foreground || !inLobby || dialog != null || deferred != null) return;
        if (UpdateChannel.KEY.isEmpty()) {
            if (requested) toast("本机构建未启用在线更新");
            return;
        }
        if (requested) {
            manual = true;
            toast("正在检查更新…");
        }
        if (job != null || (checked && !requested)) return;
        checked = true;
        manual = requested;
        int ticket = ++generation;
        UpdatePackage packages = new UpdatePackage(activity.getApplicationContext());
        job = WORKER.submit(() -> {
            try {
                UpdateRelease latest = UpdateRelease.latest();
                boolean newer = latest.newerThan(packages.installed().getLongVersionCode());
                if (Thread.currentThread().isInterrupted()) return;
                packages.prune(newer ? latest : null);
                finish(ticket, () -> {
                    if (newer) offer(latest);
                    else if (manual) toast("当前已是最新版本");
                });
            } catch (Exception error) {
                finish(ticket, () -> {
                    if (manual) toast("暂时无法检查更新，请稍后重试");
                });
            }
        });
    }

    private void offer(UpdateRelease release) {
        String size = String.format(Locale.ROOT, "%.1f MB", release.size / 1_000_000.0);
        dialog = new AlertDialog.Builder(activity)
                .setTitle("发现新版本 " + release.name)
                .setMessage("下载大小 " + size + "。更新会保留昵称和设置，安装时需在系统中确认。")
                .setNegativeButton("稍后", (d, which) -> cancel())
                .setOnCancelListener(d -> cancel())
                .setPositiveButton("下载更新", (d, which) -> {
                    dismiss();
                    download(release);
                }).show();
    }

    private void download(UpdateRelease release) {
        int ticket = ++generation;
        dialog = new AlertDialog.Builder(activity)
                .setTitle("更新至 " + release.name)
                .setMessage("准备下载…")
                .setNegativeButton("取消", (d, which) -> cancel())
                .setOnCancelListener(d -> cancel()).show();
        UpdatePackage packages = new UpdatePackage(activity.getApplicationContext());
        job = WORKER.submit(() -> {
            try {
                File file = packages.prepare(release, percent -> activity.runOnUiThread(() -> {
                    if (ticket == generation && dialog != null)
                        dialog.setMessage(percent == 100 ? "正在校验安装包…" : "正在下载  " + percent + "%");
                }));
                finish(ticket, () -> install(file, true));
            } catch (Exception error) {
                finish(ticket, () -> toast("下载或校验失败，请检查网络和剩余空间后重试"));
            }
        });
    }

    private void install(File apk, boolean explain) {
        try {
            if (activity.getPackageManager().canRequestPackageInstalls()) {
                activity.startActivity(UpdatePackage.installer(activity, apk));
            } else if (explain) {
                dialog = new AlertDialog.Builder(activity)
                        .setTitle("允许安装更新")
                        .setMessage("请在系统设置中允许 Spectate 安装应用，然后返回继续。")
                        .setNegativeButton("稍后", (d, which) -> cancel())
                        .setOnCancelListener(d -> cancel())
                        .setPositiveButton("去设置", (d, which) -> {
                            dismiss();
                            requestAccess(apk);
                        }).show();
            } else {
                toast("未开启安装权限，稍后可点「检查更新」继续");
            }
        } catch (RuntimeException error) {
            toast("无法启动系统安装程序，请检查安装权限");
        }
    }

    private void requestAccess(File apk) {
        try {
            deferred = () -> install(apk, false);
            activity.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + activity.getPackageName())));
        } catch (RuntimeException error) {
            deferred = null;
            toast("请在系统设置中允许 Spectate 安装应用");
        }
    }
}
