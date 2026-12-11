package spectate.mobile;

import android.app.KeyguardManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.PowerManager;

public final class ScreenEvents {
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static BroadcastReceiver receiver;

    private ScreenEvents() {}

    private static native void readyChanged(boolean ready);

    public static boolean isReady(Context context) {
        PowerManager power = context.getSystemService(PowerManager.class);
        KeyguardManager keyguard = context.getSystemService(KeyguardManager.class);
        return (power == null || power.isInteractive())
                && (keyguard == null || !keyguard.isKeyguardLocked());
    }

    public static void refresh(Context context) {
        Context app = context.getApplicationContext();
        main.post(() -> readyChanged(isReady(app)));
    }

    public static void watch(Context context, boolean enabled) {
        Context app = context.getApplicationContext();
        main.post(() -> {
            if (!enabled) {
                if (receiver != null) {
                    app.unregisterReceiver(receiver);
                    receiver = null;
                }
                return;
            }
            if (receiver != null) return;
            IntentFilter filter = new IntentFilter(Intent.ACTION_SCREEN_OFF);
            filter.addAction(Intent.ACTION_SCREEN_ON);
            filter.addAction(Intent.ACTION_USER_PRESENT);
            BroadcastReceiver events = new BroadcastReceiver() {
                @Override public void onReceive(Context context, Intent intent) {
                    boolean sleeping = Intent.ACTION_SCREEN_OFF.equals(intent.getAction());
                    if (sleeping) GameOverlay.hideForScreenOff();
                    readyChanged(!sleeping && isReady(context));
                }
            };
            if (Build.VERSION.SDK_INT >= 33)
                app.registerReceiver(events, filter, Context.RECEIVER_NOT_EXPORTED);
            else
                app.registerReceiver(events, filter);
            receiver = events;
            readyChanged(isReady(app));
        });
    }
}
