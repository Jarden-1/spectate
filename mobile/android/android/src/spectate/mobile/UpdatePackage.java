package spectate.mobile;

import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;

import androidx.core.content.FileProvider;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.Arrays;
import java.util.function.IntConsumer;

/** All file/network and package inspection work is confined to the update worker. */
final class UpdatePackage {
    private final Context context;
    private final File directory;

    UpdatePackage(Context context) {
        this.context = context;
        directory = new File(context.getCacheDir(), "updates");
    }

    @SuppressWarnings("deprecation") // API 29 through 32 require int flags.
    PackageInfo installed() throws PackageManager.NameNotFoundException {
        return context.getPackageManager().getPackageInfo(context.getPackageName(),
                PackageManager.GET_SIGNING_CERTIFICATES);
    }

    private static Signature[] signers(PackageInfo info) {
        return info.signingInfo == null ? null : info.signingInfo.getApkContentsSigners();
    }

    @SuppressWarnings("deprecation")
    private void validate(File file, UpdateRelease release) throws Exception {
        PackageInfo app = installed();
        PackageInfo apk = context.getPackageManager().getPackageArchiveInfo(
                file.getAbsolutePath(), PackageManager.GET_SIGNING_CERTIFICATES);
        Signature[] current = signers(app);
        if (apk == null || !app.packageName.equals(apk.packageName)
                || !release.name.equals(apk.versionName) || apk.getLongVersionCode() != release.code
                || !release.newerThan(app.getLongVersionCode()) || current == null || current.length != 1
                || !Arrays.equals(current, signers(apk))) {
            throw new IOException("APK identity mismatch");
        }
    }

    void prune(UpdateRelease available) {
        File[] files = directory.listFiles();
        if (files == null) return;
        for (File file : files) {
            if (available == null || !file.getName().equals(available.digest + ".apk"))
                file.delete();
        }
    }

    File verifiedCache(UpdateRelease release, IntConsumer progress) throws Exception {
        File ready = new File(directory, release.digest + ".apk");
        if (ready.isFile()) {
            try (FileInputStream in = new FileInputStream(ready)) {
                release.copyVerified(in, null, progress);
                validate(ready, release);
                return ready;
            } catch (IOException invalid) {
                if (Thread.currentThread().isInterrupted() || !ready.delete()) throw invalid;
            }
        }

        return null;
    }

    File prepare(UpdateRelease release, IntConsumer progress) throws Exception {
        if (!directory.mkdirs() && !directory.isDirectory()) throw new IOException("No cache");
        File ready = verifiedCache(release, progress);
        if (ready != null) return ready;
        ready = new File(directory, release.digest + ".apk");
        File partial = File.createTempFile("download-", ".apk", directory);
        try {
            try (FileOutputStream out = new FileOutputStream(partial)) {
                release.download(out, progress);
            }
            validate(partial, release);
            if (Thread.currentThread().isInterrupted() || !partial.renameTo(ready))
                throw new IOException("Cache unavailable");
            return ready;
        } finally {
            partial.delete();
        }
    }

    static Intent installer(Context context, File apk) {
        Uri uri = FileProvider.getUriForFile(context, context.getPackageName() + ".updates", apk);
        return new Intent(Intent.ACTION_VIEW)
                .setDataAndType(uri, "application/vnd.android.package-archive")
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    }
}
