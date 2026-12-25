package org.libsdl.app;

import android.os.Bundle;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewGroup;

public class HeroesActivity extends SDLActivity {
    private TouchControls touch;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mBrokenLibraries) return;
        touch = new TouchControls(this);
        addContentView(touch, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (touch != null && KeyEvent.isGamepadButton(event.getKeyCode())) touch.setControllerActive();
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (touch != null && event.isFromSource(InputDevice.SOURCE_JOYSTICK)
                && (Math.abs(event.getAxisValue(MotionEvent.AXIS_X)) > 0.3f
                 || Math.abs(event.getAxisValue(MotionEvent.AXIS_Y)) > 0.3f)) touch.setControllerActive();
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus && touch != null) touch.release();
    }

    @Override
    protected String getMainFunction() {
        return "aurora_main";
    }

    @Override
    protected String[] getArguments() {
        String dir = getSharedPreferences("heroes_prefs", MODE_PRIVATE).getString("data_dir", "");
        return dir.isEmpty() ? new String[0] : new String[]{ dir };
    }
}
