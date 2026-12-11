package spectate.mobile;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;
import java.util.ArrayList;

import ratcast.engine.ScreenShare;

/** Windows scoped to an active screen share. All window changes run on Android's UI thread. */
public final class GameOverlay {
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static GameOverlay current;
    private static native void command(int action);
    private static native void stroke(String points, boolean point, long id);

    private final Context windowContext;
    private final WindowManager windows;
    private final Ink ink;
    private final LinearLayout menu;
    private final Button laser;
    private final Button micButton;
    private final Button cameraButton;
    private static final int[] INKS = {0xffff4055, 0xff71d8fd, 0xff98e7a2, 0xffdbacff};
    private boolean expanded;
    private boolean drawing;

    public static boolean allowed(Context context) { return Settings.canDrawOverlays(context); }

    public static void request(Context context) {
        try {
            context.startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION));
        } catch (RuntimeException error) {
            Toast.makeText(context, "请在系统设置中允许显示悬浮窗", Toast.LENGTH_LONG).show();
        }
    }

    public static void toast(Context context, String text) {
        main.post(() -> Toast.makeText(context, text, Toast.LENGTH_SHORT).show());
    }

    public static void update(Activity activity, boolean shown, boolean muted, boolean camera,
                              boolean micAvailable, boolean starting) {
        main.post(() -> {
            if (!shown || !allowed(activity)) {
                if (current != null) current.close();
                current = null;
                return;
            }
            try {
                if (current == null) {
                    current = new GameOverlay(activity);
                    current.attach();
                }
                current.micButton.setEnabled(micAvailable);
                current.micButton.setVisibility(micAvailable && current.expanded ? View.VISIBLE : View.GONE);
                current.micButton.setText(starting ? "正在开麦 · 取消" : muted ? "打开麦克风" : "关闭麦克风");
                current.cameraButton.setText(camera ? "关闭摄像头" : "打开摄像头");
            } catch (RuntimeException error) {
                Log.w("SpectateOverlay", "Overlay unavailable", error);
                if (current != null) current.close();
                current = null;
            }
        });
    }

    public static void marks(String json) {
        main.post(() -> {
            if (current == null) return;
            try {
                current.ink.marks = new JSONArray(json);
                current.ink.invalidate();
            } catch (org.json.JSONException ignored) {}
        });
    }

    private GameOverlay(Activity activity) {
        windowContext = Build.VERSION.SDK_INT >= 30
                ? activity.createWindowContext(WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, null)
                : activity;
        windows = windowContext.getSystemService(WindowManager.class);
        ink = new Ink(windowContext);

        menu = new LinearLayout(windowContext);
        menu.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable panel = new GradientDrawable();
        panel.setColor(Color.rgb(24, 41, 37));
        panel.setCornerRadius(dp(17));
        menu.setBackground(panel);
        Button open = button("☰", "房间菜单");
        micButton = button("打开麦克风", "麦克风");
        cameraButton = button("打开摄像头", "摄像头");
        Button stop = button("停止共享", "停止共享");
        menu.addView(open);
        menu.addView(micButton);
        menu.addView(cameraButton);
        menu.addView(stop);
        micButton.setVisibility(View.GONE);
        cameraButton.setVisibility(View.GONE);
        stop.setVisibility(View.GONE);
        open.setOnClickListener(v -> {
            expanded = !expanded;
            micButton.setVisibility(expanded && micButton.isEnabled() ? View.VISIBLE : View.GONE);
            cameraButton.setVisibility(expanded ? View.VISIBLE : View.GONE);
            stop.setVisibility(expanded ? View.VISIBLE : View.GONE);
            open.setText(expanded ? "收起菜单" : "☰");
        });
        micButton.setOnClickListener(v -> command(1));
        cameraButton.setOnClickListener(v -> command(2));
        stop.setOnClickListener(v -> command(3));

        laser = button("✧", "启用激光笔");
        laser.setOnClickListener(v -> {
            drawing = !drawing;
            laser.setText(drawing ? "✕" : "✧");
            laser.setContentDescription(drawing ? "关闭激光笔" : "启用激光笔");
            ink.reset();
            try {
                windows.updateViewLayout(ink, inkLayout());
            } catch (RuntimeException error) {
                Log.w("SpectateOverlay", "Could not change laser mode", error);
                close();
                current = null;
            }
        });
    }

    private void attach() {
        windows.addView(ink, inkLayout());
        WindowManager.LayoutParams menuPosition = layout(-2, -2, false);
        menuPosition.gravity = Gravity.TOP | Gravity.LEFT;
        menuPosition.x = dp(8);
        menuPosition.y = dp(40);
        windows.addView(menu, menuPosition);
        WindowManager.LayoutParams laserPosition = layout(dp(48), dp(48), false);
        laserPosition.gravity = Gravity.CENTER_VERTICAL | Gravity.RIGHT;
        laserPosition.x = dp(8);
        windows.addView(laser, laserPosition);
    }

    private void close() {
        for (View view : new View[] {laser, menu, ink}) {
            if (view.isAttachedToWindow()) windows.removeViewImmediate(view);
        }
    }

    private WindowManager.LayoutParams layout(int width, int height, boolean passTouches) {
        int flags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL;
        if (passTouches) flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        return new WindowManager.LayoutParams(width, height,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, flags, PixelFormat.TRANSLUCENT);
    }

    private WindowManager.LayoutParams inkLayout() {
        WindowManager.LayoutParams params = layout(-1, -1, !drawing);
        params.flags |= WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN;
        if (Build.VERSION.SDK_INT >= 30) {
            params.setFitInsetsTypes(0);
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        }
        // One pass-through translucent window, below Android's 0.8 opacity limit.
        params.alpha = .75f;
        return params;
    }

    private Button button(String text, String description) {
        Button button = new Button(windowContext);
        button.setText(text);
        button.setContentDescription(description);
        button.setAllCaps(false);
        button.setTextColor(Color.rgb(222, 249, 237));
        button.setMinHeight(dp(48));
        button.setMinimumHeight(dp(48));
        button.setMinWidth(dp(48));
        button.setMinimumWidth(dp(48));
        button.setPadding(dp(11), 0, dp(11), 0);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(Color.rgb(34, 58, 51));
        bg.setCornerRadius(dp(15));
        button.setBackground(bg);
        return button;
    }

    private int dp(int value) {
        return Math.round(value * windowContext.getResources().getDisplayMetrics().density);
    }

    private final class Ink extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private JSONArray marks = new JSONArray();
        private final ArrayList<JSONArray> pending = new ArrayList<>();
        private final ArrayList<JSONArray> local = new ArrayList<>();
        private float startX;
        private float startY;
        private boolean dragged;
        private long id;
        private long sent;
        private final Runnable sendTail = () -> send(false);

        Ink(Context context) {
            super(context);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(dp(3));
        }

        private RectF picture() {
            int[] size = ScreenShare.capturedSize();
            if (size == null || (size[0] >= size[1]) != (getWidth() >= getHeight()))
                return new RectF(0, 0, getWidth(), getHeight());
            float scale = Math.min((float) getWidth() / size[0], (float) getHeight() / size[1]);
            float width = size[0] * scale;
            float height = size[1] * scale;
            return new RectF((getWidth() - width) / 2, (getHeight() - height) / 2,
                    (getWidth() + width) / 2, (getHeight() + height) / 2);
        }

        private JSONArray point(float x, float y) {
            RectF picture = picture();
            JSONArray point = new JSONArray();
            try {
                point.put((double) Math.max(0f, Math.min(1f, (x - picture.left) / picture.width())));
                point.put((double) Math.max(0f, Math.min(1f, (y - picture.top) / picture.height())));
            } catch (org.json.JSONException ignored) {}
            return point;
        }

        void reset() {
            removeCallbacks(sendTail);
            pending.clear();
            local.clear();
            invalidate();
        }

        private void add(float x, float y) {
            JSONArray next = point(x, y);
            if (pending.size() >= 12) pending.remove(1);
            pending.add(next);
            if (local.size() >= 96) local.remove(0);
            local.add(next);
            invalidate();
        }

        private void send(boolean tap) {
            if ((!tap && pending.size() < 2) || pending.isEmpty()) return;
            stroke(new JSONArray(pending).toString(), tap, id);
            JSONArray end = pending.get(pending.size() - 1);
            pending.clear();
            if (!tap) pending.add(end);
            sent = SystemClock.uptimeMillis();
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (!drawing || getWidth() == 0 || getHeight() == 0) return false;
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    reset();
                    startX = event.getX();
                    startY = event.getY();
                    dragged = false;
                    id = System.currentTimeMillis();
                    sent = 0;
                    add(startX, startY);
                    return true;
                case MotionEvent.ACTION_MOVE:
                    if (!dragged && Math.hypot(event.getX() - startX, event.getY() - startY) < dp(8))
                        return true;
                    dragged = true;
                    add(event.getX(), event.getY());
                    if (SystemClock.uptimeMillis() - sent >= 80) send(false);
                    return true;
                case MotionEvent.ACTION_UP:
                    if (!dragged && Math.hypot(event.getX() - startX, event.getY() - startY) >= dp(8))
                        dragged = true;
                    if (dragged) {
                        add(event.getX(), event.getY());
                        postDelayed(sendTail, Math.max(0, 80 - (SystemClock.uptimeMillis() - sent)));
                    } else {
                        send(true);
                    }
                    postDelayed(this::invalidate, 900);
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    reset();
                    return true;
                default:
                    return true;
            }
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            for (int i = 0; i < marks.length(); ++i) {
                JSONObject mark = marks.optJSONObject(i);
                if (mark == null || mark.optBoolean("local")) continue;
                JSONArray points = mark.optJSONArray("points");
                if (points == null) continue;
                int color = mark.optInt("color");
                paint.setColor(INKS[Math.max(0, Math.min(color, INKS.length - 1))]);
                drawPoints(canvas, points, "point".equals(mark.optString("kind")));
            }
            if (!local.isEmpty() && (sent == 0 || SystemClock.uptimeMillis() - sent < 850)) {
                paint.setColor(Color.rgb(255, 64, 85));
                drawPoints(canvas, new JSONArray(local), !dragged);
            }
        }

        private void drawPoints(Canvas canvas, JSONArray points, boolean dot) {
            RectF picture = picture();
            JSONArray previous = null;
            for (int i = 0; i < points.length(); ++i) {
                JSONArray point = points.optJSONArray(i);
                if (point == null) continue;
                float x = picture.left + (float) point.optDouble(0) * picture.width();
                float y = picture.top + (float) point.optDouble(1) * picture.height();
                if (dot) {
                    paint.setStyle(Paint.Style.STROKE);
                    canvas.drawCircle(x, y, dp(10), paint);
                    paint.setStyle(Paint.Style.FILL);
                    return;
                }
                if (previous != null)
                    canvas.drawLine(picture.left + (float) previous.optDouble(0) * picture.width(),
                            picture.top + (float) previous.optDouble(1) * picture.height(), x, y, paint);
                previous = point;
            }
        }
    }
}
