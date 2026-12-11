package spectate.mobile;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Insets;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.provider.Settings;
import android.text.TextPaint;
import android.text.TextUtils;
import android.util.Log;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.WindowMetrics;
import android.widget.Button;
import android.widget.ImageButton;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;
import java.util.ArrayList;

import ratcast.engine.ScreenShare;

/** Windows scoped to an active screen share. All window changes run on Android's UI thread. */
public final class GameOverlay {
    private static final int DOCK_IDLE_MS = 3000;
    private static final int DOCK_SIZE = 46;
    private static final int DOCK_TAB = 27;
    private static final Handler main = new Handler(Looper.getMainLooper());
    private static GameOverlay current;
    private static native void command(int action);
    private static native void stroke(String points, boolean point, long id);
    private static native void detail(int kind, String targetAndPanel);

    private final Context windowContext;
    private final WindowManager windows;
    private final Ink ink;
    private final LinearLayout menu;
    private final ScrollView menuBody;
    private final LinearLayout mediaOptions;
    private final LinearLayout detailOptions;
    private final Button stopButton;
    private final Button closeButton;
    private final Button skillButton;
    private OverlayMenuLayout expandedLayout;
    private final ImageButton laser;
    private final Dock menuDock;
    private final Dock laserDock;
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

    public static void hideForScreenOff() {
        main.post(() -> {
            if (current != null) current.close();
            current = null;
        });
    }

    public static void update(Activity activity, boolean shown, boolean muted, boolean camera,
                              boolean micAvailable, boolean starting) {
        main.post(() -> {
            if (!shown || !allowed(activity) || !ScreenEvents.isReady(activity)) {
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
                current.micButton.setVisibility(micAvailable ? View.VISIBLE : View.GONE);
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
        ImageButton open = floater(false, false, "展开房间菜单");
        micButton = button("打开麦克风", "麦克风");
        cameraButton = button("打开摄像头", "摄像头");
        stopButton = button("停止共享", "停止共享");
        closeButton = button("关闭房间", "关闭房间");
        closeButton.setTextColor(0xffffcbc6);
        closeButton.setBackground(background(0xff442b2c, dp(8)));
        skillButton = button("识别技能", "识别技能说明");
        Button item = button("识别物品", "识别物品说明");
        Button monster = button("识别怪物", "识别怪物说明");
        menu.addView(open, new LinearLayout.LayoutParams(dp(DOCK_SIZE), dp(DOCK_SIZE)));
        menuBody = new ScrollView(windowContext);
        menuBody.setFillViewport(false);
        menuBody.setVerticalScrollBarEnabled(true);
        LinearLayout rows = new LinearLayout(windowContext);
        rows.setOrientation(LinearLayout.VERTICAL);
        rows.setPadding(dp(5), dp(4), dp(5), dp(4));
        mediaOptions = new LinearLayout(windowContext);
        mediaOptions.addView(micButton);
        mediaOptions.addView(cameraButton);
        detailOptions = new LinearLayout(windowContext);
        detailOptions.addView(item);
        detailOptions.addView(monster);
        rows.addView(mediaOptions, new LinearLayout.LayoutParams(-1, -2));
        rows.addView(detailOptions, new LinearLayout.LayoutParams(-1, -2));
        rows.addView(skillButton);
        rows.addView(stopButton);
        rows.addView(closeButton);
        menuBody.addView(rows, new ScrollView.LayoutParams(-1, -2));
        menu.addView(menuBody, new LinearLayout.LayoutParams(-1, -2));
        menuBody.setVisibility(View.GONE);
        open.setOnClickListener(v -> {
            expanded = !expanded;
            menuBody.setVisibility(expanded ? View.VISIBLE : View.GONE);
            if (expanded) menuBody.scrollTo(0, 0);
            open.setContentDescription(expanded ? "收起房间菜单" : "展开房间菜单");
            menu.setBackground(expanded ? background(PANEL_COLOR, dp(14)) : null);
            wakeMenu();
        });
        micButton.setOnClickListener(v -> command(1));
        cameraButton.setOnClickListener(v -> command(2));
        stopButton.setOnClickListener(v -> command(3));
        closeButton.setOnClickListener(v -> command(4));
        skillButton.setOnClickListener(v -> { open.performClick(); beginDetail(3); });
        item.setOnClickListener(v -> { open.performClick(); beginDetail(1); });
        monster.setOnClickListener(v -> { open.performClick(); beginDetail(2); });

        laser = floater(true, false, "启用激光笔");
        laser.setOnClickListener(v -> {
            if (ink.detailKind != 0) {
                ink.finishDetail();
                return;
            }
            drawing = !drawing;
            wakeLaser();
            laser.setContentDescription(drawing ? "关闭激光笔" : "启用激光笔");
            ink.reset();
            refreshInkWindow();
        });
        SharedPreferences positions = activity.getSharedPreferences("game-overlay-docks", Context.MODE_PRIVATE);
        menuDock = new Dock(menu, open, positions, "menu", false, .12f);
        laserDock = new Dock(laser, laser, positions, "laser", true, .50f);
        ink.addOnLayoutChangeListener((view, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop) {
                if (ink.detailKind != 0) ink.post(ink::finishDetail);
                menu.post(this::placeMenu);
                laser.post(laserDock::place);
            }
        });
    }

    private void beginDetail(int kind) {
        ink.reset();
        drawing = false;
        laser.setContentDescription("取消识别");
        ink.detailKind = kind;
        wakeLaser();
        ink.postDelayed(ink.detailTimeout, 18000);
        refreshInkWindow();
        Toast.makeText(windowContext, "先点标记的位置，再框选标题和说明", Toast.LENGTH_LONG).show();
    }

    private void refreshInkWindow() {
        if (!ink.isAttachedToWindow()) return;
        try {
            windows.updateViewLayout(ink, inkLayout());
        } catch (RuntimeException error) {
            Log.w("SpectateOverlay", "Could not change overlay touch mode", error);
            close();
            current = null;
        }
    }

    private void layoutMenu(int[] room) {
        float density = windowContext.getResources().getDisplayMetrics().density;
        OverlayMenuLayout next = new OverlayMenuLayout((int) (room[0] / density),
                (int) (room[1] / density), windowContext.getResources().getConfiguration().fontScale);
        if (expandedLayout != null && expandedLayout.width == next.width
                && expandedLayout.bodyHeight == next.bodyHeight && expandedLayout.rowHeight == next.rowHeight
                && expandedLayout.twoColumns == next.twoColumns) return;
        expandedLayout = next;
        layoutMenuRow(mediaOptions, next);
        layoutMenuRow(detailOptions, next);
        skillButton.setMinimumHeight(dp(next.rowHeight));
        stopButton.setMinimumHeight(dp(next.rowHeight));
        closeButton.setMinimumHeight(dp(next.rowHeight));
        LinearLayout.LayoutParams scroll = (LinearLayout.LayoutParams) menuBody.getLayoutParams();
        scroll.height = dp(next.bodyHeight);
        menuBody.setLayoutParams(scroll);
    }

    private void layoutMenuRow(LinearLayout row, OverlayMenuLayout layout) {
        row.setOrientation(layout.twoColumns ? LinearLayout.HORIZONTAL : LinearLayout.VERTICAL);
        for (int index = 0; index < row.getChildCount(); ++index) {
            View action = row.getChildAt(index);
            LinearLayout.LayoutParams slot = new LinearLayout.LayoutParams(
                    layout.twoColumns ? 0 : -1, -2, layout.twoColumns ? 1 : 0);
            slot.setMargins(dp(3), dp(2), dp(3), dp(2));
            action.setMinimumHeight(dp(layout.rowHeight));
            action.setLayoutParams(slot);
        }
    }

    private void placeMenu() { menuDock.place(); }
    private void wakeMenu() { menuDock.wake(); }
    private void wakeLaser() { laserDock.wake(); }

    private void attach() {
        windows.addView(ink, inkLayout());
        menuDock.attach();
        laserDock.attach();
    }

    private void close() {
        menuDock.stopIdle();
        laserDock.stopIdle();
        ink.reset();
        for (View view : new View[] {laser, menu, ink}) {
            if (view.isAttachedToWindow()) windows.removeViewImmediate(view);
        }
    }

    private final class Dock implements View.OnTouchListener {
        private final View root;
        private final ImageButton handle;
        private final SharedPreferences prefs;
        private final String key;
        private final OverlayDockPosition position;
        private final WindowManager.LayoutParams params = layout(-2, -2, false);
        private final int touchSlop = ViewConfiguration.get(windowContext).getScaledTouchSlop();
        private float startX;
        private float startY;
        private int originX;
        private int originY;
        private boolean moving;
        private boolean folded;
        private final Runnable retract = this::retractIfIdle;

        Dock(View root, ImageButton handle, SharedPreferences prefs, String key, boolean right, float level) {
            this.root = root;
            this.handle = handle;
            this.prefs = prefs;
            this.key = key;
            position = new OverlayDockPosition(prefs.getBoolean(key + "-right", right),
                    prefs.getFloat(key + "-level", level));
            params.gravity = Gravity.TOP | Gravity.LEFT;
            if (Build.VERSION.SDK_INT >= 30) {
                params.setFitInsetsTypes(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                params.setFitInsetsIgnoringVisibility(true);
            }
            handle.setOnTouchListener(this);
            root.addOnLayoutChangeListener((view, l, t, r, b, oldL, oldT, oldR, oldB) -> {
                if (r - l != oldR - oldL || b - t != oldB - oldT) root.post(this::place);
            });
        }

        void attach() {
            place();
            windows.addView(root, params);
            restartIdle();
        }

        private boolean selected() {
            return root == menu ? expanded : drawing || ink.detailKind != 0;
        }

        void wake() {
            folded = false;
            updateAppearance();
            restartIdle();
        }

        void stopIdle() { main.removeCallbacks(retract); }

        private void restartIdle() {
            stopIdle();
            if (idle()) main.postDelayed(retract, DOCK_IDLE_MS);
        }

        private boolean idle() {
            return root.isAttachedToWindow() && !selected() && !moving && !handle.isPressed();
        }

        private void retractIfIdle() {
            if (!idle()) return;
            folded = true;
            updateAppearance();
        }

        private void updateAppearance() {
            styleFloater(handle, root != menu, selected(), folded, position.right);
            place();
        }

        private int handleWidth() { return dp(folded ? DOCK_TAB : DOCK_SIZE); }

        private int dockWidth() {
            return root == menu && expanded && expandedLayout != null ? dp(expandedLayout.width) : handleWidth();
        }

        void place() {
            if (moving) return;
            if (handle != root) {
                LinearLayout.LayoutParams handleLayout = (LinearLayout.LayoutParams) handle.getLayoutParams();
                int gravity = position.right ? Gravity.RIGHT : Gravity.LEFT;
                int width = handleWidth();
                if (handleLayout.gravity != gravity || handleLayout.width != width) {
                    handleLayout.gravity = gravity;
                    handleLayout.width = width;
                    handle.setLayoutParams(handleLayout);
                }
            }
            int inset = dp(5);
            int[] size = usableSize();
            boolean menuOpen = root == menu && expanded;
            if (menuOpen) layoutMenu(size);
            int height = menuOpen ? dp(DOCK_SIZE + expandedLayout.bodyHeight) : dp(DOCK_SIZE);
            int width = dockWidth();
            int xTravel = travel(size[0], width);
            int y = position.y(inset, travel(size[1], dp(DOCK_SIZE)), travel(size[1], height));
            setWindow(position.x(inset, xTravel), y, width);
        }

        private int travel(int screen, int size) {
            return Math.max(0, screen - size - 2 * dp(5));
        }

        private void setWindow(int x, int y, int width) {
            if (params.x == x && params.y == y && params.width == width) return;
            params.x = x;
            params.y = y;
            params.width = width;
            if (root.isAttachedToWindow()) windows.updateViewLayout(root, params);
        }

        @Override public boolean onTouch(View view, MotionEvent event) {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    startX = event.getRawX();
                    startY = event.getRawY();
                    moving = false;
                    handle.setPressed(true);
                    wake();
                    originX = params.x;
                    originY = params.y;
                    return true;
                case MotionEvent.ACTION_MOVE:
                    float dx = event.getRawX() - startX;
                    float dy = event.getRawY() - startY;
                    if (!moving && Math.hypot(dx, dy) <= touchSlop) return true;
                    moving = true;
                    int[] size = usableSize();
                    int inset = dp(5);
                    setWindow(Math.round(OverlayDockPosition.clamp(originX + dx, inset,
                                    inset + travel(size[0], dockWidth()))),
                              Math.round(OverlayDockPosition.clamp(originY + dy, inset,
                                    inset + travel(size[1], root.getHeight()))), params.width);
                    return true;
                case MotionEvent.ACTION_UP:
                    handle.setPressed(false);
                    if (!moving) {
                        handle.performClick();
                        restartIdle();
                        return true;
                    }
                    int[] available = usableSize();
                    position.snap(params.x - dp(5), travel(available[0], dockWidth()),
                            params.y - dp(5), travel(available[1], dp(DOCK_SIZE)));
                    prefs.edit().putBoolean(key + "-right", position.right)
                            .putFloat(key + "-level", position.level).apply();
                    moving = false;
                    wake();
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    handle.setPressed(false);
                    moving = false;
                    wake();
                    return true;
                default:
                    return true;
            }
        }
    }

    @SuppressWarnings("deprecation") // The fallback is for Android 10.
    private int[] usableSize() {
        if (Build.VERSION.SDK_INT >= 30) {
            WindowMetrics metrics = windows.getCurrentWindowMetrics();
            Rect bounds = metrics.getBounds();
            Insets insets = metrics.getWindowInsets().getInsetsIgnoringVisibility(
                    WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            return new int[] {bounds.width() - insets.left - insets.right,
                    bounds.height() - insets.top - insets.bottom};
        }
        DisplayMetrics metrics = new DisplayMetrics();
        windows.getDefaultDisplay().getMetrics(metrics);
        return new int[] {metrics.widthPixels, metrics.heightPixels};
    }

    private WindowManager.LayoutParams layout(int width, int height, boolean passTouches) {
        int flags = WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE
                | WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL;
        if (passTouches) flags |= WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE;
        return new WindowManager.LayoutParams(width, height,
                WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY, flags, PixelFormat.TRANSLUCENT);
    }

    private WindowManager.LayoutParams inkLayout() {
        WindowManager.LayoutParams params = layout(-1, -1, !drawing && ink.detailKind == 0);
        params.flags |= WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN;
        if (Build.VERSION.SDK_INT >= 30) {
            params.setFitInsetsTypes(0);
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
        }
        // One pass-through translucent window, below Android's 0.8 opacity limit.
        params.alpha = .75f;
        return params;
    }

    private static final int PANEL_COLOR = 0xf51b2a27;

    private GradientDrawable background(int color, int radius) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(radius);
        drawable.setStroke(dp(1), 0x797b9189);
        return drawable;
    }

    private ImageButton floater(boolean pen, boolean selected, String description) {
        ImageButton button = new ImageButton(windowContext);
        button.setContentDescription(description);
        button.setMinimumHeight(dp(DOCK_SIZE));
        button.setScaleType(ImageButton.ScaleType.CENTER_INSIDE);
        styleFloater(button, pen, selected, false, false);
        return button;
    }

    private void styleFloater(ImageButton button, boolean pen, boolean selected,
                              boolean folded, boolean right) {
        int color = selected ? 0xff9ce4cf : 0xdb172623;
        GradientDrawable plate = background(color, dp(23));
        if (folded) {
            int left = dp(right ? 14 : 5);
            int insideRight = dp(right ? 5 : 14);
            plate.setCornerRadii(new float[] {left, left, insideRight, insideRight,
                                             insideRight, insideRight, left, left});
        }
        button.setBackground(plate);
        int horizontal = dp(folded ? 3 : 11);
        button.setPadding(horizontal, dp(10), horizontal, dp(10));
        button.setImageDrawable(new Drawable() {
            private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            private final Path body = new Path();

            @Override public int getIntrinsicWidth() { return dp(folded ? 20 : 24); }
            @Override public int getIntrinsicHeight() { return dp(folded ? 20 : 24); }

            @Override public void draw(Canvas canvas) {
                canvas.save();
                Rect bounds = getBounds();
                canvas.translate(bounds.left, bounds.top);
                canvas.scale(bounds.width() / 24f, bounds.height() / 24f);
                paint.setColor(selected ? 0xff102b24 : 0xffedf6f1);
                if (pen) {
                    paint.setStyle(Paint.Style.STROKE);
                    paint.setStrokeWidth(1.7f);
                    paint.setStrokeCap(Paint.Cap.ROUND);
                    paint.setStrokeJoin(Paint.Join.ROUND);
                    body.reset();
                    body.moveTo(4, 19); body.lineTo(15, 8); body.lineTo(18, 11);
                    body.lineTo(7, 22); body.close();
                    canvas.drawPath(body, paint);
                    canvas.drawLine(16, 2, 16, 5, paint);
                    canvas.drawLine(19, 6, 22, 3, paint);
                    canvas.drawLine(20, 9, 23, 9, paint);
                } else {
                    paint.setStyle(Paint.Style.FILL);
                    for (int x = 5; x <= 19; x += 7) canvas.drawCircle(x, 12, 1.4f, paint);
                }
                canvas.restore();
            }

            @Override public void setAlpha(int alpha) {}
            @Override public void setColorFilter(ColorFilter filter) {}
            @Override public int getOpacity() { return PixelFormat.TRANSLUCENT; }
        });
    }

    private Button button(String text, String description) {
        Button button = new Button(windowContext);
        button.setText(text);
        button.setContentDescription(description);
        button.setAllCaps(false);
        button.setTextColor(Color.rgb(222, 249, 237));
        button.setTextSize(16);
        button.setMaxLines(2);
        button.setMinHeight(dp(50));
        button.setMinimumHeight(dp(50));
        button.setMinWidth(dp(48));
        button.setMinimumWidth(dp(48));
        button.setPadding(dp(13), dp(7), dp(13), dp(7));
        button.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        button.setBackground(background(0xff233631, dp(8)));
        LinearLayout.LayoutParams row = new LinearLayout.LayoutParams(-1, -2);
        row.setMargins(dp(5), dp(2), dp(5), dp(2));
        button.setLayoutParams(row);
        return button;
    }

    private int dp(int value) {
        return Math.round(value * windowContext.getResources().getDisplayMetrics().density);
    }

    private final class Ink extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final TextPaint namePaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
        private JSONArray marks = new JSONArray();
        private final ArrayList<JSONArray> pending = new ArrayList<>();
        private final ArrayList<JSONArray> local = new ArrayList<>();
        private float startX;
        private float startY;
        private boolean dragged;
        private long id;
        private long sent;
        private final Runnable sendTail = () -> send(false);
        private final Runnable detailTimeout = this::finishDetail;
        private int detailKind;
        private RectF detailTarget;
        private RectF detailDrag;

        Ink(Context context) {
            super(context);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
            paint.setStrokeCap(Paint.Cap.ROUND);
            paint.setStrokeWidth(dp(3));
            namePaint.setTextSize(dp(14));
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
            removeCallbacks(detailTimeout);
            detailKind = 0;
            detailTarget = null;
            detailDrag = null;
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

        void finishDetail() {
            reset();
            wakeLaser();
            laser.setContentDescription("启用激光笔");
            refreshInkWindow();
        }

        private RectF selection(float x, float y) {
            return new RectF(Math.min(startX, x), Math.min(startY, y),
                    Math.max(startX, x), Math.max(startY, y));
        }

        private JSONArray normalizedBox(RectF rect, RectF screen) throws org.json.JSONException {
            return new JSONArray().put((double) (rect.left - screen.left) / screen.width())
                    .put((double) (rect.top - screen.top) / screen.height())
                    .put((double) rect.width() / screen.width())
                    .put((double) rect.height() / screen.height());
        }

        private boolean selectDetail(MotionEvent event) {
            float x = event.getX(), y = event.getY();
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    startX = x;
                    startY = y;
                    detailDrag = null;
                    return true;
                case MotionEvent.ACTION_MOVE:
                    detailDrag = selection(x, y);
                    invalidate();
                    return true;
                case MotionEvent.ACTION_UP:
                    RectF bounds = picture();
                    if (detailTarget == null) {
                        RectF target = selection(x, y);
                        if (target.width() < dp(12) || target.height() < dp(12))
                            target.set(x - dp(23), y - dp(23), x + dp(23), y + dp(23));
                        if (target.intersect(bounds)) {
                            detailTarget = target;
                            Toast.makeText(windowContext, "拖动框住说明里的标题和文字", Toast.LENGTH_SHORT).show();
                        }
                    } else {
                        RectF panel = selection(x, y);
                        if (panel.intersect(bounds) && panel.width() >= dp(32) && panel.height() >= dp(24)) {
                            try {
                                JSONArray boxes = new JSONArray().put(normalizedBox(detailTarget, bounds))
                                        .put(normalizedBox(panel, bounds));
                                int kind = detailKind;
                                finishDetail();
                                detail(kind, boxes.toString());
                                return true;
                            } catch (org.json.JSONException invalid) {
                                finishDetail();
                                return true;
                            }
                        }
                        Toast.makeText(windowContext, "请拖出一个包含标题和说明的区域", Toast.LENGTH_SHORT).show();
                    }
                    detailDrag = null;
                    invalidate();
                    return true;
                case MotionEvent.ACTION_CANCEL:
                    detailDrag = null;
                    invalidate();
                    return true;
                default:
                    return true;
            }
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (getWidth() == 0 || getHeight() == 0) return false;
            if (detailKind != 0) return selectDetail(event);
            if (!drawing) return false;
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
            if (detailKind != 0) {
                paint.setStyle(Paint.Style.STROKE);
                paint.setColor(0xff9ce4cf);
                if (detailTarget != null) canvas.drawRect(detailTarget, paint);
                if (detailDrag != null) canvas.drawRect(detailDrag, paint);
                paint.setStyle(Paint.Style.FILL);
            }
            for (int i = 0; i < marks.length(); ++i) {
                JSONObject mark = marks.optJSONObject(i);
                if (mark == null || mark.optBoolean("local")) continue;
                JSONArray points = mark.optJSONArray("points");
                if (points == null) continue;
                int color = mark.optInt("color");
                paint.setColor(INKS[Math.max(0, Math.min(color, INKS.length - 1))]);
                drawPoints(canvas, points, "point".equals(mark.optString("kind")));
                drawName(canvas, points.optJSONArray(0), mark.optString("label"));
            }
            if (!local.isEmpty() && (sent == 0 || SystemClock.uptimeMillis() - sent < 850)) {
                paint.setColor(Color.rgb(255, 64, 85));
                drawPoints(canvas, new JSONArray(local), !dragged);
            }
        }

        private void drawName(Canvas canvas, JSONArray start, String label) {
            if (start == null || label.isEmpty()) return;
            RectF bounds = picture();
            float gap = dp(5);
            float padding = dp(7);
            float available = bounds.width() - (gap + padding) * 2;
            if (available <= dp(16)) return;
            String text = TextUtils.ellipsize(label, namePaint, available,
                    TextUtils.TruncateAt.END).toString();
            float width = namePaint.measureText(text) + padding * 2;
            float height = namePaint.descent() - namePaint.ascent() + dp(6);
            float markX = bounds.left + (float) start.optDouble(0) * bounds.width();
            float markY = bounds.top + (float) start.optDouble(1) * bounds.height();
            float x = OverlayDockPosition.clamp(markX + dp(12), bounds.left + gap, bounds.right - gap - width);
            float y = OverlayDockPosition.clamp(markY + dp(8), bounds.top + gap, bounds.bottom - gap - height);
            namePaint.setColor(0xe6192724);
            canvas.drawRoundRect(x, y, x + width, y + height, dp(6), dp(6), namePaint);
            namePaint.setColor(0xffeefaf3);
            canvas.drawText(text, x + padding, y + dp(3) - namePaint.ascent(), namePaint);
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
