package spectate.mobile;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Typeface;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.TextPaint;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;

import java.util.ArrayDeque;

/** Android main thread, scoped to the current game's non-interactive drawing surface. */
final class OverlayChat {
    private static final class Line {
        final String text;
        final float length;
        final long start;
        Line(String text, float length, long start) {
            this.text = text;
            this.length = length;
            this.start = start;
        }
    }

    private final View layer;
    private final WindowManager windows;
    private final String room;
    private final TextPaint paint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private final Line[] lanes = new Line[3];
    private final ArrayDeque<String> waiting = new ArrayDeque<>();
    private LinearLayout editor;
    private Button submit;
    private EditText draft;
    private static volatile long activeRequest;

    static boolean pending(long request) {
        return request != 0 && activeRequest == request;
    }
    private static long sequence;
    private long pending;

    void result(long request, boolean accepted) {
        if (pending != request || submit == null) return;
        activeRequest = pending = 0;
        if (accepted) dismiss();
        else {
            draft.setEnabled(true);
            submit.setEnabled(true);
            submit.setText("重试");
            GameOverlay.toast(layer.getContext(), "弹幕未发出，请确认观众已连接后重试");
        }
    }

    OverlayChat(View layer, WindowManager windows, String room) {
        this.layer = layer;
        this.windows = windows;
        this.room = room;
        paint.setTypeface(Typeface.DEFAULT_BOLD);
        paint.setColor(0xffffffff);
        paint.setTextSize(dp(17));
        paint.setShadowLayer(dp(2), 0, dp(1), 0xff000000);
    }

    private int dp(int n) {
        return Math.round(n * layer.getResources().getDisplayMetrics().density);
    }

    void add(String text) {
        if (text == null || text.isEmpty()) return;
        if (waiting.size() == 6) waiting.removeFirst();
        waiting.addLast(text);
        layer.postInvalidateOnAnimation();
    }

    void draw(Canvas canvas) {
        int width = layer.getWidth();
        if (width <= 0) return;
        long now = SystemClock.uptimeMillis();
        boolean active = false;
        for (int i = 0; i < lanes.length; ++i) {
            Line line = lanes[i];
            if (line != null && now - line.start >= 6200) line = lanes[i] = null;
            if (line == null && !waiting.isEmpty()) {
                String text = TextUtils.ellipsize(waiting.removeFirst(), paint,
                        width * 1.4f, TextUtils.TruncateAt.END).toString();
                line = lanes[i] = new Line(text, paint.measureText(text), now);
            }
            if (line == null) continue;
            active = true;
            float x = width - (width + line.length) * (now - line.start) / 6200f;
            canvas.drawText(line.text, x, layer.getHeight() * .22f + i * dp(25), paint);
        }
        if (active) layer.postInvalidateOnAnimation();
    }

    void edit() {
        if (editor != null || !layer.isAttachedToWindow()) return;
        Context context = layer.getContext();
        LinearLayout bar = new LinearLayout(context);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setBackgroundColor(0xff182822);
        bar.setPadding(dp(8), dp(4), dp(8), dp(4));
        EditText input = new EditText(context) {
            @Override public boolean onKeyPreIme(int code, KeyEvent event) {
                if (code != KeyEvent.KEYCODE_BACK) return super.onKeyPreIme(code, event);
                if (event.getAction() == KeyEvent.ACTION_UP) dismiss();
                return true;
            }
        };
        input.setSingleLine(true);
        input.setHint("发一条弹幕");
        input.setHintTextColor(0xffafc7bf);
        input.setTextColor(0xffffffff);
        input.setTextSize(16);
        input.setFilters(new InputFilter[] {new InputFilter.LengthFilter(120)});
        input.setImeOptions(EditorInfo.IME_ACTION_SEND | EditorInfo.IME_FLAG_NO_EXTRACT_UI);
        bar.addView(input, new LinearLayout.LayoutParams(0, dp(48), 1f));
        Button send = action(context, "发送");
        send.setOnClickListener(v -> {
            String text = input.getText().toString().trim();
            if (text.isEmpty() || editor != bar || ScreenEvents.sleeping()) return;
            if (pending != 0) return;
            activeRequest = pending = ++sequence;
            draft = input;
            input.setEnabled(false);
            submit = send;
            send.setEnabled(false);
            send.setText("发送中");
            GameOverlay.sendChat(room, text, pending);
        });
        input.setOnEditorActionListener((v, action, event) -> {
            if (event != null && event.getKeyCode() == KeyEvent.KEYCODE_ENTER) {
                if (event.getAction() == KeyEvent.ACTION_UP) send.performClick();
                return true;
            }
            if (action != EditorInfo.IME_ACTION_SEND && action != EditorInfo.IME_ACTION_DONE) return false;
            return send.performClick();
        });
        bar.addView(send);
        Button cancel = action(context, "取消");
        cancel.setOnClickListener(v -> dismiss());
        bar.addView(cancel);
        // The keyboard and its candidate strip are separate windows. An
        // outside touch there must not cancel the draft before IME_ACTION_SEND.
        WindowManager.LayoutParams params = new WindowManager.LayoutParams(
                Math.min(dp(520), layer.getWidth()), -2, WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
                WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL,
                PixelFormat.TRANSLUCENT);
        params.gravity = Gravity.TOP | Gravity.CENTER_HORIZONTAL;
        params.softInputMode = WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE;
        try {
            windows.addView(bar, params);
            editor = bar;
            input.requestFocus();
            input.post(() -> {
                if (editor == bar && input.isAttachedToWindow())
                    context.getSystemService(InputMethodManager.class).showSoftInput(input, 0);
            });
        } catch (RuntimeException error) {
            dismiss();
            GameOverlay.toast(context, "无法打开弹幕输入框");
        }
    }

    private Button action(Context context, String title) {
        Button button = new Button(context, null, android.R.attr.borderlessButtonStyle);
        button.setTextColor(0xff9ce4cf);
        button.setText(title);
        button.setMinWidth(dp(60));
        button.setMinimumWidth(dp(60));
        return button;
    }

    private void dismiss() {
        LinearLayout bar = editor;
        editor = null;
        submit = null;
        draft = null;
        if (activeRequest == pending) activeRequest = 0;
        pending = 0;
        if (bar == null || bar.getParent() == null) return;
        try {
            windows.removeView(bar);
        } catch (IllegalArgumentException ignored) {
            // The display already removed the window.
        }
    }

    void close() {
        dismiss();
        waiting.clear();
        java.util.Arrays.fill(lanes, null);
    }
}
