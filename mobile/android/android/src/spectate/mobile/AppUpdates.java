package spectate.mobile;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.provider.Settings;
import android.widget.Toast;

import java.io.File;
import java.util.Locale;
import java.util.concurrent.Future;

/** UI state belongs to this Activity. Only a foreground lobby can present an update. */
final class AppUpdates {
    private static final UpdateTransfer transfer = UpdateDownloadService.transfer;
    private final Runnable observer = this::transferChanged;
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
        if (inLobby) transfer.observe(observer);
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
        transfer.detach(observer);
    }

    void lobby(boolean available, boolean requested) {
        inLobby = available;
        if (available) {
            if (foreground) transfer.observe(observer);
            check(requested);
        } else {
            close();
        }
    }

    void close() {
        inLobby = false;
        transfer.detach(observer);
        cancelCheck();
    }

    private void cancelCheck() {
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
        if (!foreground || !inLobby || deferred != null) return;
        if (transfer.finished()) {
            transferChanged();
            return;
        }
        if (dialog != null) return;
        if (transfer.running()) {
            if (requested) showProgress();
            return;
        }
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
        job = UpdateDownloadService.worker.submit(() -> {
            try {
                UpdateRelease latest = UpdateRelease.latest();
                boolean newer = latest.newerThan(packages.installed().getLongVersionCode());
                if (Thread.currentThread().isInterrupted()) return;
                packages.prune(newer ? latest : null);
                File cached = newer ? packages.verifiedCache(latest, ignored -> {}) : null;
                finish(ticket, () -> {
                    if (cached != null) ready(latest, cached);
                    else if (newer) offer(latest);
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
                .setMessage("下载大小 " + size + "。切回游戏后会继续下载，安装前会再次确认。")
                .setNegativeButton("稍后", (d, which) -> dismiss())
                .setOnCancelListener(d -> dismiss())
                .setPositiveButton("后台下载", (d, which) -> {
                    dismiss();
                    if (!foreground || !inLobby || transfer.running() || transfer.finished()) return;
                    UpdateDownloadService.start(activity, release);
                    if (transfer.running()) toast("已开始后台下载，可在「检查更新」查看进度");
                }).show();
    }

    private void showProgress() {
        dialog = new AlertDialog.Builder(activity)
                .setTitle("更新至 " + transfer.release().name)
                .setMessage(transfer.status())
                .setNegativeButton("取消下载", (d, which) -> {
                    dismiss();
                    UpdateDownloadService.cancel(activity);
                })
                .setPositiveButton("后台继续下载", (d, which) -> dismiss())
                .setOnCancelListener(d -> dismiss()).show();
    }

    private void transferChanged() {
        if (!foreground || !inLobby) return;
        if (transfer.running()) {
            if (dialog != null) dialog.setMessage(transfer.status());
            return;
        }
        if (!transfer.finished()) return;
        UpdateRelease release = transfer.release();
        File apk = transfer.result();
        transfer.clear();
        checked = true;
        dismiss();
        if (apk != null) ready(release, apk);
        else toast("下载或校验失败，请检查网络和剩余空间后重试");
    }

    private void ready(UpdateRelease release, File apk) {
        dialog = new AlertDialog.Builder(activity)
                .setTitle("更新已下载 " + release.name)
                .setMessage("安装会保留昵称和设置。请在系统安装界面确认。")
                .setNegativeButton("稍后", (d, which) -> dismiss())
                .setOnCancelListener(d -> dismiss())
                .setPositiveButton("立即安装", (d, which) -> {
                    dismiss();
                    if (foreground && inLobby) install(apk, true);
                }).show();
    }

    private void install(File apk, boolean explain) {
        try {
            if (activity.getPackageManager().canRequestPackageInstalls()) {
                activity.startActivity(UpdatePackage.installer(activity, apk));
            } else if (explain) {
                dialog = new AlertDialog.Builder(activity)
                        .setTitle("允许安装更新")
                        .setMessage("请在系统设置中允许 Spectate 安装应用，然后返回继续。")
                        .setNegativeButton("稍后", (d, which) -> dismiss())
                        .setOnCancelListener(d -> dismiss())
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
