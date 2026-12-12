package spectate.mobile;

import android.annotation.TargetApi;
import android.os.Build;
import android.os.Bundle;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;

import org.qtproject.qt.android.bindings.QtActivity;

/** Keep an open host room running when the user navigates back to the game. */
public final class SpectateActivity extends QtActivity {
    private final AppUpdates updates = new AppUpdates(this);
    private boolean hosting;
    private Object hostBack;

    @Override public void onCreate(Bundle saved) {
        StallDiagnostics.start(this);
        super.onCreate(saved);
    }

    @Override public void onResume() {
        StallDiagnostics.setForeground(true);
        super.onResume();
        updates.resume();
    }

    @Override public void onPause() {
        StallDiagnostics.setForeground(false);
        updates.pause();
        super.onPause();
    }

    public void updateLobby(boolean available, boolean manual) {
        runOnUiThread(() -> {
            if (!isDestroyed() && !isFinishing()) updates.lobby(available, manual);
        });
    }

    public void setHosting(boolean active) {
        runOnUiThread(() -> {
            if (isDestroyed() || hosting == active) return;
            hosting = active;
            ScreenEvents.hosting(active);
            if (Build.VERSION.SDK_INT < 33) return;
            if (hosting) {
                hostBack = BackNavigation.register(this);
            } else {
                BackNavigation.unregister(this, hostBack);
                hostBack = null;
            }
        });
    }

    public void keepInBackground() {
        runOnUiThread(() -> moveTaskToBack(true));
    }

    @Override @SuppressWarnings("deprecation")
    public void onBackPressed() {
        if (hosting) keepInBackground();
        else super.onBackPressed();
    }

    @Override public void onDestroy() {
        if (Build.VERSION.SDK_INT >= 33 && hostBack != null)
            BackNavigation.unregister(this, hostBack);
        ScreenEvents.hosting(false);
        updates.close();
        super.onDestroy();
    }

    @TargetApi(33)
    private static final class BackNavigation {
        static Object register(SpectateActivity activity) {
            OnBackInvokedCallback callback = activity::keepInBackground;
            activity.getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, callback);
            return callback;
        }

        static void unregister(SpectateActivity activity, Object callback) {
            activity.getOnBackInvokedDispatcher().unregisterOnBackInvokedCallback(
                    (OnBackInvokedCallback) callback);
        }
    }
}
