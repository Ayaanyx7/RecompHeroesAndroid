package org.libsdl.app;

import android.app.AlertDialog;
import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.util.SparseIntArray;
import android.view.HapticFeedbackConstants;
import android.view.MotionEvent;
import android.view.View;

/** On-screen GameCube pad. Sizes are in hundredths of the screen height. */
public class TouchControls extends View {
    private static native void nativeSet(int buttons, int x, int y, int cx, int cy);
    private static native int nativeGetResolution();
    private static native void nativeSetResolution(int lines);

    private static final int[] LINES = {0, 1024, 768, 720, 576, 480, 240, 180, 144, 120};
    private static final String[] LINE_NAMES = {"Native", "1024p", "768p", "720p", "576p", "480p", "240p", "180p", "144p", "120p"};
    private static final float[] SIZES = {0.85f, 1f, 1.15f};
    private static final String[] SIZE_NAMES = {"Small", "Normal", "Large"};
    private static final float[] OPACITIES = {0.4f, 0.7f, 1f};
    private static final String[] OPACITY_NAMES = {"Faint", "Normal", "Solid"};

    private final float[] menu = new float[3];
    private final SharedPreferences prefs;
    private int size, opacity;
    private boolean show, vibrate;

    private static final int BUTTON = 0, STICK = 1, CSTICK = 2;
    private static final String[] NAMES = {"A", "B", "X", "Y", "Z", "L", "R", "START", "▲", "▼", "◀", "▶"};
    private static final int[] BITS = {0x100, 0x200, 0x400, 0x800, 0x10, 0x40, 0x20, 0x1000, 0x8, 0x4, 0x1, 0x2};

    private final float[][] pos = new float[NAMES.length][3];    // x, y, radius (px)
    private final float[][] sticks = new float[2][3];
    private final float[][] knob = new float[2][2];              // -1..1, y up
    private final SparseIntArray roles = new SparseIntArray();   // pointer id -> role
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int held;
    private boolean hidden;

    public TouchControls(Context context) {
        super(context);
        paint.setTextAlign(Paint.Align.CENTER);
        prefs = context.getSharedPreferences("touch_prefs", Context.MODE_PRIVATE);
        size = prefs.getInt("size", 1);
        opacity = prefs.getInt("opacity", 1);
        show = prefs.getBoolean("show", true);
        vibrate = prefs.getBoolean("vibrate", false);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldW, int oldH) {
        layoutControls(w, h);
    }

    private void layoutControls(int w, int h) {
        float u = h / 100f * SIZES[size];
        float[][] p = {
            {w - 18*u, h - 22*u, 9}, {w - 33*u, h - 13*u, 6.5f}, {w - 7*u, h - 34*u, 6}, {w - 25*u, h - 39*u, 6},
            {w - 12*u, 29*u, 6}, {12*u, 12*u, 8}, {w - 12*u, 12*u, 8}, {w / 2f, 8*u, 6},
            {50*u, h - 22*u, 4.5f}, {50*u, h - 6*u, 4.5f}, {42*u, h - 14*u, 4.5f}, {58*u, h - 14*u, 4.5f}};
        for (int i = 0; i < p.length; i++) pos[i] = new float[]{p[i][0], p[i][1], p[i][2] * u};
        menu[0] = w / 2f + 20*u; menu[1] = 8*u; menu[2] = 6*u;
        sticks[0] = new float[]{22*u, h - 30*u, 15*u};
        sticks[1] = new float[]{w - 51*u, h - 15*u, 10*u};
    }

    /** Hide while a physical controller is in use; the next touch brings the controls back. */
    public void setControllerActive() {
        if (hidden) return;
        release();
        hidden = true;
        invalidate();
    }

    public void release() {
        roles.clear();
        held = 0;
        for (float[] k : knob) k[0] = k[1] = 0;
        send();
        invalidate();
    }

    private static boolean inside(float[] c, float x, float y, float slack) {
        return Math.hypot(x - c[0], y - c[1]) <= c[2] * slack;
    }

    private int buttonAt(float x, float y) {
        for (int i = 0; i < pos.length; i++)
            if (inside(pos[i], x, y, 1.25f)) return i;
        return -1;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), index = e.getActionIndex();
        if (action == MotionEvent.ACTION_CANCEL) {
            release();
            return true;
        }
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            float x = e.getX(index), y = e.getY(index);
            if (hidden) {
                hidden = false;
                invalidate();
                return true;
            }
            if (inside(menu, x, y, 1.25f)) {
                release();
                showOptions();
                return true;
            }
            if (!show) return action != MotionEvent.ACTION_DOWN;
            int role = inside(sticks[0], x, y, 1.6f) ? STICK : inside(sticks[1], x, y, 1.3f) ? CSTICK
                     : buttonAt(x, y) >= 0 ? BUTTON : -1;
            if (role >= 0) roles.put(e.getPointerId(index), role);
            else if (action == MotionEvent.ACTION_DOWN) return false;  // let the game view have it
        }
        boolean lifting = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP;
        if (lifting) roles.delete(e.getPointerId(index));

        int before = held;
        held = 0;
        for (float[] k : knob) k[0] = k[1] = 0;
        for (int i = 0; i < e.getPointerCount(); i++) {
            int role = roles.get(e.getPointerId(i), -1);
            if (role == BUTTON) {
                int b = buttonAt(e.getX(i), e.getY(i));
                if (b >= 0) held |= BITS[b];
            } else if (role > BUTTON) {
                float[] s = sticks[role - 1];
                float dx = (e.getX(i) - s[0]) / s[2], dy = (s[1] - e.getY(i)) / s[2];
                float len = Math.max(1f, (float) Math.hypot(dx, dy));
                knob[role - 1][0] = dx / len;
                knob[role - 1][1] = dy / len;
            }
        }
        if (vibrate && (held & ~before) != 0) performHapticFeedback(HapticFeedbackConstants.VIRTUAL_KEY);
        send();
        invalidate();
        return true;
    }

    private void send() {
        nativeSet(held, Math.round(knob[0][0] * 127), Math.round(knob[0][1] * 127),
                  Math.round(knob[1][0] * 127), Math.round(knob[1][1] * 127));
    }

    @Override
    protected void onDraw(Canvas c) {
        if (hidden) return;
        circle(c, menu, 0x55000000, "OPTIONS", 0.42f);
        if (!show) return;
        for (int i = 0; i < pos.length; i++)
            circle(c, pos[i], (held & BITS[i]) != 0 ? 0xAAFFFFFF : 0x55000000, NAMES[i], NAMES[i].length() > 1 ? 0.6f : 0.9f);
        for (int i = 0; i < 2; i++) {
            float[] s = sticks[i];
            paint.setColor(faded(0x44000000));
            c.drawCircle(s[0], s[1], s[2], paint);
            paint.setColor(faded(i == 0 ? 0x99FFFFFF : 0x99FFDD33));
            c.drawCircle(s[0] + knob[i][0] * s[2] * 0.6f, s[1] - knob[i][1] * s[2] * 0.6f, s[2] * 0.45f, paint);
        }
    }

    private int faded(int color) {
        return (color & 0xFFFFFF) | (int) ((color >>> 24) * OPACITIES[opacity]) << 24;
    }

    private void circle(Canvas c, float[] p, int fill, String label, float textScale) {
        paint.setColor(faded(fill));
        c.drawCircle(p[0], p[1], p[2], paint);
        paint.setColor(faded(0xCCFFFFFF));
        paint.setTextSize(p[2] * textScale);
        c.drawText(label, p[0], p[1] + paint.getTextSize() / 3, paint);
    }

    private void showOptions() {
        int res = 0;
        for (int i = 0; i < LINES.length; i++)
            if (LINES[i] == nativeGetResolution()) res = i;
        final int current = res;
        String[] items = {
            "Resolution: " + LINE_NAMES[current],
            "Button size: " + SIZE_NAMES[size],
            "Opacity: " + OPACITY_NAMES[opacity],
            "Touch buttons: " + (show ? "On" : "Off"),
            "Vibration: " + (vibrate ? "On" : "Off")};
        new AlertDialog.Builder(getContext()).setTitle("Options").setItems(items, (d, which) -> {
            if (which == 0) {
                new AlertDialog.Builder(getContext()).setTitle("Resolution")
                        .setSingleChoiceItems(LINE_NAMES, current, (sub, i) -> {
                            nativeSetResolution(LINES[i]);
                            sub.dismiss();
                        }).show();
                return;
            }
            if (which == 1) size = (size + 1) % SIZES.length;
            if (which == 2) opacity = (opacity + 1) % OPACITIES.length;
            if (which == 3) show = !show;
            if (which == 4) vibrate = !vibrate;
            prefs.edit().putInt("size", size).putInt("opacity", opacity)
                    .putBoolean("show", show).putBoolean("vibrate", vibrate).apply();
            layoutControls(getWidth(), getHeight());
            invalidate();
            showOptions();
        }).setPositiveButton("Done", null).show();
    }
}
