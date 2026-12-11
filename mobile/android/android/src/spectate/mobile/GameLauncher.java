package spectate.mobile;

import android.content.Context;
import android.content.Intent;
import android.util.Log;

public final class GameLauncher {
    private GameLauncher() {}

    public static boolean open(Context context) {
        try {
            Intent intent = context.getPackageManager().getLaunchIntentForPackage("com.tempogames.thebazaar");
            if (intent == null) return false;
            context.startActivity(intent);
            return true;
        } catch (RuntimeException error) {
            Log.w("Spectate", "Could not open The Bazaar", error);
            return false;
        }
    }
}
