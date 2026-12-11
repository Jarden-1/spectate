package ratcast.engine;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;

/**
 * An activity of nothing but the system's dialog that asks whether the
 * screen may be shared, its answer handed to the ScreenShare asking. The
 * manifest declares it translucent, so the app stays seen behind the
 * dialog, and keeps it through a turn of the screen.
 */
public final class ScreenConsent extends Activity {
    private static final int REQUEST = 1;
    private static final int NOTIFICATIONS = 2;

    private ScreenShare share;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        share = ScreenShare.consenting(this);
        if (share == null) {
            finish();
            return;
        }
        if (saved != null) return;  // made again: the dialog is there already
        SharedPreferences prompts = getSharedPreferences("projection-prompts", MODE_PRIVATE);
        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
                && !prompts.getBoolean("showed-notification-request", false)) {
            prompts.edit().putBoolean("showed-notification-request", true).apply();
            requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, NOTIFICATIONS);
            return;
        }
        requestProjection();
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == NOTIFICATIONS && share != null) requestProjection();
    }

    private void requestProjection() {
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        startActivityForResult(manager.createScreenCaptureIntent(), REQUEST);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != REQUEST) return;
        if (share != null) share.answered(this, result, data);
        share = null;
        finish();
    }

    /** Asking given up: the dialog closed, nothing answered. */
    void close() {
        share = null;
        finishActivity(REQUEST);
        finish();
    }

    @Override
    protected void onDestroy() {
        // Gone unanswered (the system closed it): as refused.
        if (share != null && !isChangingConfigurations()) share.answered(this, RESULT_CANCELED, null);
        super.onDestroy();
    }
}
