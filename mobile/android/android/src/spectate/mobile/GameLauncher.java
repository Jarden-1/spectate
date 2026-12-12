package spectate.mobile;

import android.content.Context;
import android.content.Intent;
import android.app.Activity;
import android.os.Build;
import android.util.Log;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;

public final class GameLauncher {
    public static final String GAME_PACKAGE = "com.tempogames.thebazaar";

    private GameLauncher() {}

    @SuppressWarnings("deprecation")
    public static void setWatching(Context context, boolean watching) {
        if (!(context instanceof Activity)) return;
        Activity activity = (Activity) context;
        activity.runOnUiThread(() -> {
            View view = activity.getWindow().getDecorView();
            if (Build.VERSION.SDK_INT >= 30) {
                WindowInsetsController controller = view.getWindowInsetsController();
                if (controller == null) return;
                if (watching) {
                    controller.setSystemBarsBehavior(
                            WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
                    controller.hide(WindowInsets.Type.systemBars());
                } else {
                    controller.show(WindowInsets.Type.systemBars());
                }
            } else {
                int mask = View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY;
                int flags = view.getSystemUiVisibility();
                view.setSystemUiVisibility(watching ? flags | mask : flags & ~mask);
            }
        });
    }

    public static boolean open(Context context) {
        try {
            Intent intent = context.getPackageManager().getLaunchIntentForPackage(GAME_PACKAGE);
            if (intent == null) return false;
            intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            context.startActivity(intent);
            return true;
        } catch (RuntimeException error) {
            Log.w("Spectate", "Could not open The Bazaar", error);
            return false;
        }
    }
}
