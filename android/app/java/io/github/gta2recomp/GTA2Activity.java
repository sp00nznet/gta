package io.github.gta2recomp;

import android.hardware.input.InputManager;
import android.os.Bundle;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;

/**
 * GTA2 on Android (docs/android.md): SDL's activity around libmain.so, whose
 * SDL_main (src/android/gta2_android_main.c) runs the game and ends the
 * process when it returns, so every launch is a fresh process. Over SDL's
 * view sits the touch overlay (TouchPad), which steps aside while a physical
 * gamepad is connected.
 */
public class GTA2Activity extends SDLActivity {
    private TouchPad touchPad;

    @Override
    protected String[] getLibraries() {
        // The NDK's shared C++ runtime first: libSDL2.so needs it. Then ffmpeg (stage 1's Bink movies),
        // each library after the ones it needs, so libmain.so finds all four loaded.
        return new String[] { "c++_shared", "SDL2", "avutil", "swresample", "avcodec", "avformat", "main" };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        // The overlay's natives live in libmain.so: without the libraries (SDL's error dialog) there is no overlay.
        if (mBrokenLibraries || mLayout == null) return;
        touchPad = new TouchPad(this);
        mLayout.addView(touchPad, new RelativeLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
        InputManager im = getSystemService(InputManager.class);
        if (im != null) im.registerInputDeviceListener(touchPad, null);
        touchPad.checkDevices();
    }

    @Override
    protected void onPause() {
        if (touchPad != null) touchPad.onPause();
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (touchPad != null) touchPad.onResume();
    }

    @Override
    protected void onDestroy() {
        if (touchPad != null) {
            InputManager im = getSystemService(InputManager.class);
            if (im != null) im.unregisterInputDeviceListener(touchPad);
        }
        super.onDestroy();
    }
}
