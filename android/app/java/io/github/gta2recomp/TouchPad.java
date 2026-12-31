package io.github.gta2recomp;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

import org.libsdl.app.SDLActivity;

/**
 * GTA2 on Android (docs/android.md): the touch controls, drawn over the game.
 * Their state goes by JNI to src/android/gta2_android_touch.c, which presents
 * it as an SDL virtual gamepad, "GTA2 touch": the game's gta_pad.c reads it as
 * it reads a physical pad (A the vehicle, B attack, X jump/brake, Y special,
 * the shoulders the weapons, Start Esc, the stick the arrows, the dpad in a
 * car). F10 is a key (SDL's virtual pad has no touchpad button), sent as
 * KEYCODE_F10.
 *
 * Where the controls sit and what a touch presses is TouchLayout's (plain Java,
 * tested on the Mac). On foot: the stick floats (it anchors where the thumb
 * lands in the lower-left) and the round buttons of the stage-1 layout. With
 * the 3D view on and the "3D controls" option on "GTA III" (the state the game
 * reports every STATE_POLL_MS, nativeGameState), GTA III Mobile's controls join
 * in: a drag on open screen turns the camera (nativeLook), a double tap centres
 * it, a Cam button steps its distance (a tap) or looks behind (held); and in a
 * car the driving layout replaces the on-foot one (steering, GAS and BRAKE
 * pedals a thumb slides across, DRIFT, EXIT, HORN, FIRE). With the option on
 * "GTA 2", or in 2D, the stage-1 layout stays in a car too: the option turns
 * them all off.
 *
 * A physical gamepad hides the overlay: the pad goes neutral, then is detached
 * 200 ms later, so gta_pad.c reads the neutral state before the pad goes and
 * finds the physical one; when the last gamepad goes, the overlay comes back
 * and the pad is attached again.
 *
 * The pattern is resistance-recomp's TouchPad.java (MIT, Copyright (c) 2026
 * Erik Martins), cut down to GTA2's controls.
 */
public class TouchPad extends View implements InputManager.InputDeviceListener {
    static native void nativeAttach();
    static native void nativeDetach();
    static native void nativeState(int buttons, int lx, int ly);
    static native void nativeLog(String line);
    static native void nativeLook(float dYaw, float dPitch);
    static native void nativeCamAction(int action);
    static native int nativeGameState();

    /** A button tapped shorter than this is held this long, so the game's pad pump (once a frame) sees it. */
    static final int MIN_HOLD_MS = 150;
    static final int DETACH_DELAY_MS = 200;
    static final int STATE_POLL_MS = 80;
    static final int CAM_HOLD_MS = 260;
    static final int DOUBLE_TAP_MS = 260;
    static final float BUTTON_SLOP = TouchLayout.BUTTON_SLOP;

    /* SDL virtual gamepad button mask bits (matching gta2_android_touch.c). */
    static final int BIT_A = 0x0001;
    static final int BIT_B = 0x0002;
    static final int BIT_X = 0x0004;
    static final int BIT_Y = 0x0008;
    static final int BIT_DPAD_UP = 0x0800;
    static final int BIT_DPAD_DOWN = 0x1000;
    static final int BIT_DPAD_LEFT = 0x2000;
    static final int BIT_DPAD_RIGHT = 0x4000;

    /* Control indices in TouchLayout.NAMES: stick, a, b, x, y, lb, rb, start, f10. */
    static final int IDX_A = 1, IDX_B = 2, IDX_X = 3, IDX_Y = 4, IDX_LB = 5, IDX_RB = 6, IDX_START = 7;

    /* The car's controls (TouchLayout's), shown by drivingHud. */
    static final int CAR_LEFT = TouchLayout.CAR_LEFT, CAR_RIGHT = TouchLayout.CAR_RIGHT, CAR_GAS = TouchLayout.CAR_GAS,
                     CAR_BRAKE = TouchLayout.CAR_BRAKE, CAR_DRIFT = TouchLayout.CAR_DRIFT, CAR_EXIT = TouchLayout.CAR_EXIT,
                     CAR_HORN = TouchLayout.CAR_HORN, CAR_FIRE = TouchLayout.CAR_FIRE, CAR_COUNT = TouchLayout.CAR_COUNT;
    private static final int[] CAR_BITS = TouchLayout.CAR_BITS;

    /* nativeGameState()'s bits and nativeCamAction's actions: gta2_controls3d_host.h's GTA2_TOUCH_* and GTA2_TOUCH_CAM_*. */
    static final int STATE_IN_3D = 1, STATE_IN_CAR = 2, STATE_MENU_OPEN = 4, STATE_CTRL3D = 8;
    static final int CAM_DIST = 1, CAM_CENTRE = 2, CAM_BEHIND_DOWN = 3, CAM_BEHIND_UP = 4;

    private final int n = TouchLayout.NAMES.length;
    private int[][] layout = new int[n][3];
    private final int[] camBtn = new int[3];             // Cam button (TouchLayout.cam) {cx, cy, r}
    private final int[] owner = new int[n];              // pointer id holding each on-foot/top TouchLayout control
    private final long[] downAt = new long[n];
    private final Runnable[] lingerEnd = new Runnable[n];
    private final int[] lingerBit = new int[n];
    private int linger;

    /* The car layout (TouchLayout.car) and its pointers. */
    private TouchLayout.Car car = TouchLayout.car(1, 1);
    private final RectF[] carRect = new RectF[4];           // car.rect as RectF, for drawing
    private final int[] carOwner = new int[CAR_COUNT];      // pointer id holding each car button, -1 if none
    private final long[] carDownAt = new long[CAR_COUNT];
    private final Runnable[] carLingerEnd = new Runnable[CAR_COUNT];
    private final int[] carLingerBit = new int[CAR_COUNT];
    private int steerSlidePid = -1;                         // pointer sliding across ◀ / ▶ steering zone
    private int steerSlideDir = 0;                          // -1 left, 0 neutral, +1 right
    private int pedalSlidePid = -1;                         // pointer sliding across BRAKE / GAS pedal zone
    private int pedalSlideMode = 0;                         // 0 none, 1 gas, -1 brake

    /* Floating left stick dynamic anchor while held (on foot). */
    private float stickCx, stickCy;
    private int lx, ly;                                     // left stick, -32768..32767, y down

    /* Direct 1:1 open-screen touch-drag camera look. */
    private int lookOwner = -1;
    private float lookLastX, lookLastY, lookDownX, lookDownY, lookSumYaw, lookSumPitch;
    private long lookDownAt, lastOpenTapAt;
    private boolean lookDragged;

    /* The Cam button, TouchLayout.cam (tap = cycle distance, hold = look behind). */
    private int camOwner = -1;
    private boolean camLookingBehind;

    /* Game state polled from native side. */
    private int viewW, viewH;
    private boolean in3d, inCar, menuOpen, ctrl3d;
    private boolean hidden, checked, polling;
    private int sentButtons = -1, sentLx, sentLy;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint ring = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint tread = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint subText = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint outline = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path arrowPath = new Path();
    private final Handler ui = new Handler(Looper.getMainLooper());

    private final Runnable detachLater = new Runnable() {
        @Override public void run() { nativeDetach(); }
    };
    private final Runnable camHoldBegin = new Runnable() {
        @Override public void run() {
            if (camOwner >= 0 && in3d && ctrl3d && !menuOpen) {
                camLookingBehind = true;
                nativeCamAction(CAM_BEHIND_DOWN);
                nativeLog("cam: look behind (held)");
                invalidate();
            }
        }
    };
    private final Runnable pollState = new Runnable() {
        @Override public void run() {
            if (!polling || hidden) return;
            refreshGameState();
            ui.postDelayed(this, STATE_POLL_MS);
        }
    };

    public TouchPad(Context c) {
        super(c);
        java.util.Arrays.fill(owner, -1);
        java.util.Arrays.fill(carOwner, -1);
        for (int i = 0; i < carRect.length; i++) carRect[i] = new RectF();

        ring.setStyle(Paint.Style.STROKE);
        tread.setStyle(Paint.Style.FILL);
        text.setTextAlign(Paint.Align.CENTER);
        text.setFakeBoldText(true);
        text.setColor(Color.argb(0xF2, 255, 255, 255));
        subText.setTextAlign(Paint.Align.CENTER);
        subText.setColor(Color.argb(0x98, 255, 255, 255));
        outline.setTextAlign(Paint.Align.CENTER);
        outline.setFakeBoldText(true);
        outline.setStyle(Paint.Style.STROKE);
        outline.setColor(Color.argb(0xB8, 0, 0, 0));

        for (int i = 0; i < n; i++) {
            final int k = i;
            lingerEnd[i] = new Runnable() {
                @Override public void run() {
                    linger &= ~lingerBit[k];
                    lingerBit[k] = 0;
                    send();
                    invalidate();
                }
            };
        }
        for (int i = 0; i < CAR_COUNT; i++) {
            final int k = i;
            carLingerEnd[i] = new Runnable() {
                @Override public void run() {
                    linger &= ~carLingerBit[k];
                    carLingerBit[k] = 0;
                    send();
                    invalidate();
                }
            };
        }
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        startPolling();
    }

    @Override
    protected void onDetachedFromWindow() {
        stopPolling();
        super.onDetachedFromWindow();
    }

    private void startPolling() {
        if (polling || hidden) return;
        polling = true;
        ui.removeCallbacks(pollState);
        ui.postDelayed(pollState, STATE_POLL_MS);
    }

    private void stopPolling() {
        polling = false;
        ui.removeCallbacks(pollState);
    }

    /** The car layout: in a car, the menu closed, the 3D view on with "GTA III" controls (else the on-foot one). */
    private boolean drivingHud() {
        return inCar && in3d && ctrl3d && !menuOpen;
    }

    private void clearModeInputs() {
        /* Clear movement/action holds cleanly when switching between on-foot and driving HUD. */
        for (int c = 0; c < n; c++) {
            if (c == TouchLayout.F10 || c == IDX_START) continue;
            owner[c] = -1;
            ui.removeCallbacks(lingerEnd[c]);
            linger &= ~lingerBit[c];
            lingerBit[c] = 0;
        }
        java.util.Arrays.fill(carOwner, -1);
        for (int c = 0; c < CAR_COUNT; c++) {
            ui.removeCallbacks(carLingerEnd[c]);
            linger &= ~carLingerBit[c];
            carLingerBit[c] = 0;
        }
        steerSlidePid = -1;
        steerSlideDir = 0;
        pedalSlidePid = -1;
        pedalSlideMode = 0;
        lx = ly = 0;
        stickCx = layout[TouchLayout.STICK][0];
        stickCy = layout[TouchLayout.STICK][1];
    }

    private void refreshGameState() {
        int st = nativeGameState();
        boolean n3d = (st & STATE_IN_3D) != 0;
        boolean nCar = (st & STATE_IN_CAR) != 0;
        boolean nMenu = (st & STATE_MENU_OPEN) != 0;
        boolean nCtrl = (st & STATE_CTRL3D) != 0;
        if (n3d != in3d || nCar != inCar || nMenu != menuOpen || nCtrl != ctrl3d) {
            boolean wasDriving = drivingHud();
            in3d = n3d;
            inCar = nCar;
            menuOpen = nMenu;
            ctrl3d = nCtrl;
            if (wasDriving != drivingHud()) {
                clearModeInputs();
                send();
                nativeLog(drivingHud() ? "car layout: on" : "car layout: off");
            }
            if (camLookingBehind && (!in3d || menuOpen)) {
                camLookingBehind = false;
                nativeCamAction(CAM_BEHIND_UP);
            }
            invalidate();
        }
    }

    // ---- gamepads -----------------------------------------------------------

    private static String connectedGamepad() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && TouchLayout.isGamepad(d.getSources())) return d.getName();
        }
        return null;
    }

    void checkDevices() {
        String pad = connectedGamepad();
        Log.i("GTA2touch", "input devices changed: " + (pad == null ? "no gamepad" : "gamepad " + pad)
                + (checked ? (hidden ? ", overlay hidden" : ", overlay shown") : ", first look"));
        boolean hide = pad != null;
        if (checked && hide == hidden) return;
        checked = true;
        hidden = hide;
        if (hide) {
            stopPolling();
            nativeLog("hidden: a gamepad is connected (" + pad + ")");
            releaseAll();
            ui.removeCallbacks(detachLater);
            ui.postDelayed(detachLater, DETACH_DELAY_MS);
        } else {
            nativeLog("shown: no gamepad connected");
            ui.removeCallbacks(detachLater);
            nativeAttach();
            sentButtons = -1;
            send();
            startPolling();
        }
        invalidate();
    }

    @Override public void onInputDeviceAdded(int id) { checkDevices(); }
    @Override public void onInputDeviceRemoved(int id) { checkDevices(); }
    @Override public void onInputDeviceChanged(int id) { checkDevices(); }

    void onPause() {
        releaseAll();
        stopPolling();                                    // nothing to poll while the game is in the background
    }

    void onResume() { startPolling(); }

    // ---- layout ---------------------------------------------------------------

    private void computeCarLayout(int w, int h) {
        car = TouchLayout.car(w, h);
        for (int i = 0; i < carRect.length; i++) carRect[i].set(car.rect[i][0], car.rect[i][1], car.rect[i][2], car.rect[i][3]);
    }

    @Override
    protected void onSizeChanged(int w, int h, int ow, int oh) {
        viewW = w;
        viewH = h;
        layout = TouchLayout.compute(w, h);
        computeCarLayout(w, h);
        stickCx = layout[TouchLayout.STICK][0];
        stickCy = layout[TouchLayout.STICK][1];
        int s = Math.min(w, h);
        System.arraycopy(TouchLayout.cam(w, h), 0, camBtn, 0, 3);
        releaseAll();
        ring.setStrokeWidth(Math.max(2.5f, 0.0044f * s));
        text.setTextSize(0.031f * s);
        subText.setTextSize(0.028f * s);
        outline.setTextSize(text.getTextSize());
        outline.setStrokeWidth(text.getTextSize() * 0.14f);
        final int fw = w, fh = h;
        post(new Runnable() {
            @Override public void run() {
                int[] at = new int[2];
                getLocationOnScreen(at);
                nativeLog(TouchLayout.describe(fw, fh, at[0], at[1]));
                nativeLog(TouchLayout.describeCar(fw, fh, at[0], at[1]));
            }
        });
    }

    // ---- drawing --------------------------------------------------------------

    private int footFillColor(int c, boolean down) {
        int alpha = down ? 0xB8 : 0x6A;
        switch (c) {
            case IDX_B: return Color.argb(alpha, 196, 62, 42);
            case IDX_A: return Color.argb(alpha, 42, 118, 186);
            case IDX_X: return Color.argb(alpha, 48, 146, 98);
            default:    return Color.argb(down ? 0xA8 : 0x5C, 18, 22, 30);
        }
    }

    private String footLabelFor(int c) {
        if (c == IDX_LB) return "◀ Wep";
        if (c == IDX_RB) return "Wep ▶";
        return TouchLayout.LABELS[c];
    }

    private void drawLeftStick(Canvas c, boolean down) {
        int r = layout[TouchLayout.STICK][2];
        float cx = down ? stickCx : layout[TouchLayout.STICK][0];
        float cy = down ? stickCy : layout[TouchLayout.STICK][1];

        fill.setColor(Color.argb(down ? 0x58 : 0x38, 14, 18, 26));
        c.drawCircle(cx, cy, r, fill);
        ring.setColor(Color.argb(down ? 0xD0 : 0x78, 255, 255, 255));
        c.drawCircle(cx, cy, r, ring);

        float inset = r * 0.72f;
        float baseOff = subText.getTextSize() * 0.35f;
        c.drawText("◀", cx - inset, cy + baseOff, subText);
        c.drawText("▶", cx + inset, cy + baseOff, subText);
        c.drawText("▲", cx, cy - inset + baseOff, subText);
        c.drawText("▼", cx, cy + inset + baseOff, subText);

        float knobX = cx + (lx / 32767f) * r * 0.74f;
        float knobY = cy + (ly / 32767f) * r * 0.74f;
        float knobR = r * 0.36f;
        fill.setColor(Color.argb(down ? 0xCC : 0x7A, 255, 255, 255));
        c.drawCircle(knobX, knobY, knobR, fill);
        ring.setColor(Color.argb(down ? 0xF0 : 0x90, 20, 24, 32));
        c.drawCircle(knobX, knobY, knobR, ring);
    }

    private void drawCircleButton(Canvas c, int x, int y, int r, int fillColor, boolean down, String label) {
        fill.setColor(fillColor);
        c.drawCircle(x, y, r, fill);
        ring.setColor(Color.argb(down ? 0xF0 : 0x98, 255, 255, 255));
        c.drawCircle(x, y, r, ring);
        float ty = y + text.getTextSize() * 0.35f;
        c.drawText(label, x, ty, outline);
        c.drawText(label, x, ty, text);
    }

    /** GTA III / VC / SA Mobile rounded steering button with crisp vector chevron arrow. */
    private void drawSteerButton(Canvas c, RectF rect, boolean leftArrow, boolean down) {
        fill.setColor(down ? Color.argb(0xB8, 235, 240, 248) : Color.argb(0x66, 16, 20, 28));
        c.drawRoundRect(rect, car.cornerR, car.cornerR, fill);
        ring.setColor(Color.argb(down ? 0xFF : 0xA8, 255, 255, 255));
        c.drawRoundRect(rect, car.cornerR, car.cornerR, ring);

        float cx = rect.centerX(), cy = rect.centerY();
        float aw = rect.width() * 0.26f;
        float ah = rect.height() * 0.28f;
        float dir = leftArrow ? -1f : 1f;
        arrowPath.reset();
        arrowPath.moveTo(cx + dir * aw, cy);
        arrowPath.lineTo(cx - dir * aw * 0.7f, cy - ah);
        arrowPath.lineTo(cx - dir * aw * 0.7f, cy + ah);
        arrowPath.close();

        tread.setColor(down ? Color.argb(0xEE, 18, 22, 30) : Color.argb(0xE8, 255, 255, 255));
        c.drawPath(arrowPath, tread);
    }

    /** GTA III / VC / SA Mobile vertical pedal with metallic/rubber tread bars. */
    private void drawPedal(Canvas c, RectF rect, boolean isGas, boolean down, String label) {
        int bg = isGas
                ? (down ? Color.argb(0xCC, 38, 178, 86) : Color.argb(0x74, 24, 96, 48))
                : (down ? Color.argb(0xCC, 210, 52, 52) : Color.argb(0x74, 120, 30, 30));
        fill.setColor(bg);
        c.drawRoundRect(rect, car.cornerR, car.cornerR, fill);
        ring.setColor(Color.argb(down ? 0xFF : 0xB0, 255, 255, 255));
        c.drawRoundRect(rect, car.cornerR, car.cornerR, ring);

        /* Subtle horizontal pedal tread grooves in the lower half, just like Rockstar Mobile pedals. */
        int bars = isGas ? 5 : 4;
        float padX = rect.width() * 0.20f;
        float barTop = rect.top + rect.height() * 0.34f;
        float barBot = rect.bottom - rect.height() * 0.12f;
        float step = (barBot - barTop) / bars;
        float barH = Math.max(3f, step * 0.42f);
        tread.setColor(Color.argb(down ? 0x78 : 0x48, 255, 255, 255));
        for (int i = 0; i < bars; i++) {
            float y0 = barTop + i * step;
            c.drawRoundRect(rect.left + padX, y0, rect.right - padX, y0 + barH, barH * 0.5f, barH * 0.5f, tread);
        }

        float ty = rect.top + rect.height() * 0.24f;
        c.drawText(label, rect.centerX(), ty, outline);
        c.drawText(label, rect.centerX(), ty, text);
    }

    private void drawCarHud(Canvas c) {
        boolean leftDown = carOwner[CAR_LEFT] >= 0 || steerSlideDir < 0 || carLingerBit[CAR_LEFT] != 0;
        boolean rightDown = carOwner[CAR_RIGHT] >= 0 || steerSlideDir > 0 || carLingerBit[CAR_RIGHT] != 0;
        boolean gasDown = carOwner[CAR_GAS] >= 0 || pedalSlideMode > 0 || carLingerBit[CAR_GAS] != 0;
        boolean brakeDown = carOwner[CAR_BRAKE] >= 0 || pedalSlideMode < 0 || carLingerBit[CAR_BRAKE] != 0;

        drawSteerButton(c, carRect[CAR_LEFT], true, leftDown);
        drawSteerButton(c, carRect[CAR_RIGHT], false, rightDown);
        drawPedal(c, carRect[CAR_GAS], true, gasDown, "GAS");
        drawPedal(c, carRect[CAR_BRAKE], false, brakeDown, "BRAKE");

        int[] ids = { CAR_DRIFT, CAR_EXIT, CAR_HORN, CAR_FIRE };
        String[] labels = { "DRIFT", "EXIT", "HORN", "FIRE" };
        for (int k = 0; k < ids.length; k++) {
            int id = ids[k];
            boolean down = carOwner[id] >= 0 || carLingerBit[id] != 0;
            int alpha = down ? 0xC0 : 0x6E;
            int col;
            if (id == CAR_DRIFT) col = Color.argb(alpha, 214, 142, 26);
            else if (id == CAR_EXIT) col = Color.argb(alpha, 42, 118, 192);
            else if (id == CAR_FIRE) col = Color.argb(alpha, 198, 60, 42);
            else col = Color.argb(down ? 0xA8 : 0x62, 18, 22, 30);
            drawCircleButton(c, car.circle[id][0], car.circle[id][1], car.circle[id][2], col, down, labels[k]);
        }

        /* F10 and Esc keep their TouchLayout coordinates in a car too. */
        int[] topIds = { IDX_START, TouchLayout.F10 };
        for (int id : topIds) {
            boolean down = owner[id] >= 0 || lingerBit[id] != 0;
            drawCircleButton(c, layout[id][0], layout[id][1], layout[id][2],
                             Color.argb(down ? 0xA8 : 0x5C, 18, 22, 30), down, TouchLayout.LABELS[id]);
        }
    }

    @Override
    protected void onDraw(Canvas c) {
        if (hidden) return;
        if (drivingHud()) {
            drawCarHud(c);
        } else {
            for (int i = 0; i < n; i++) {
                if (i == TouchLayout.STICK) {
                    drawLeftStick(c, owner[i] >= 0);
                    continue;
                }
                int x = layout[i][0], y = layout[i][1], r = layout[i][2];
                boolean down = owner[i] >= 0 || lingerBit[i] != 0;
                drawCircleButton(c, x, y, r, footFillColor(i, down), down, footLabelFor(i));
            }
        }
        if (in3d && ctrl3d && !menuOpen && camBtn[2] > 0) {
            boolean down = camOwner >= 0;
            int col = camLookingBehind
                    ? Color.argb(0xC0, 210, 140, 30)
                    : Color.argb(down ? 0xB0 : 0x62, 18, 22, 30);
            drawCircleButton(c, camBtn[0], camBtn[1], camBtn[2], col, down, camLookingBehind ? "Rear" : "Cam");
        }
    }

    // ---- touch ----------------------------------------------------------------

    private boolean hitCam(float x, float y) {
        return in3d && ctrl3d && !menuOpen && camBtn[2] > 0
                && Math.hypot(x - camBtn[0], y - camBtn[1]) <= camBtn[2] * BUTTON_SLOP;
    }

    private int hitTopBar(float x, float y) {
        int[] topIds = { IDX_START, TouchLayout.F10 };
        for (int i : topIds) {
            if (Math.hypot(x - layout[i][0], y - layout[i][1]) <= layout[i][2] * BUTTON_SLOP) return i;
        }
        return -1;
    }

    /** On-foot fixed buttons (0..n-1 excluding STICK, n for Cam, -1 for none). */
    private int hitFootButton(float x, float y) {
        int best = -1;
        double bestShare = Double.MAX_VALUE;
        for (int i = 0; i < n; i++) {
            if (i == TouchLayout.STICK) continue;
            double share = Math.hypot(x - layout[i][0], y - layout[i][1]) / (layout[i][2] * BUTTON_SLOP);
            if (share <= 1.0 && share < bestShare) { best = i; bestShare = share; }
        }
        if (hitCam(x, y)) {
            double share = Math.hypot(x - camBtn[0], y - camBtn[1]) / (camBtn[2] * BUTTON_SLOP);
            if (share <= 1.0 && share < bestShare) best = n;
        }
        return best;
    }

    private boolean inLeftStickZone(float x, float y) {
        return TouchLayout.inStickZone(viewW, viewH, layout[TouchLayout.STICK], x, y, menuOpen);
    }

    private void anchorLeftStick(float x, float y) {
        float[] at = TouchLayout.anchorStick(viewW, viewH, layout[TouchLayout.STICK][2], x, y);
        stickCx = at[0];
        stickCy = at[1];
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (hidden) return false;
        refreshGameState();
        int action = e.getActionMasked();
        int idx = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                float x = e.getX(idx), y = e.getY(idx);
                int pid = e.getPointerId(idx);
                if (drivingHud()) {
                    if (handleCarDown(pid, x, y)) break;
                } else {
                    int c = hitFootButton(x, y);
                    if (c >= 0) {
                        pressFoot(c, pid, x, y);
                        break;
                    }
                    if (owner[TouchLayout.STICK] < 0 && inLeftStickZone(x, y)) {
                        pressFoot(TouchLayout.STICK, pid, x, y);
                        break;
                    }
                }
                if (in3d && ctrl3d && !menuOpen && lookOwner < 0) {
                    lookOwner = pid;
                    lookLastX = lookDownX = x;
                    lookLastY = lookDownY = y;
                    lookDownAt = SystemClock.uptimeMillis();
                    lookDragged = false;
                    lookSumYaw = lookSumPitch = 0;
                    break;
                }
                if (action == MotionEvent.ACTION_DOWN) return false;
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    int pid = e.getPointerId(i);
                    float x = e.getX(i), y = e.getY(i);
                    if (pid == owner[TouchLayout.STICK]) {
                        updateLeftStick(x, y);
                    } else if (pid == steerSlidePid) {
                        steerSlideDir = TouchLayout.steerDir(car, x);
                    } else if (pid == pedalSlidePid) {
                        pedalSlideMode = TouchLayout.pedalMode(car, x);
                    } else if (pid == lookOwner) {
                        float dx = x - lookLastX, dy = y - lookLastY;
                        lookLastX = x;
                        lookLastY = y;
                        if (Math.hypot(x - lookDownX, y - lookDownY) > 18f) lookDragged = true;
                        float s = Math.max(1f, Math.min(viewW, viewH));
                        float dYaw = (dx / s) * 3.0f, dPitch = (dy / s) * 1.6f;   // radians: the short side 3 across, 1.6 down
                        lookSumYaw += dYaw;
                        lookSumPitch += dPitch;
                        nativeLook(dYaw, dPitch);
                    }
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                release(e.getPointerId(idx));
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                break;
            default:
                break;
        }
        send();
        invalidate();
        return true;
    }

    private boolean handleCarDown(int pid, float x, float y) {
        if (hitCam(x, y)) {
            pressCam(pid);
            return true;
        }
        int top = hitTopBar(x, y);
        if (top >= 0) {
            pressFoot(top, pid, x, y);
            return true;
        }
        int hit = TouchLayout.carHit(car, x, y);         // the zones first: a high press on GAS stays GAS
        if (hit == TouchLayout.CAR_HIT_STEER) {
            /* One thumb sliding across left and right, or a second finger on the other arrow. */
            if (steerSlidePid < 0) {
                steerSlidePid = pid;
                steerSlideDir = TouchLayout.steerDir(car, x);
            } else {
                int slot = TouchLayout.steerDir(car, x) < 0 ? CAR_LEFT : CAR_RIGHT;
                if (carOwner[slot] < 0) {
                    carOwner[slot] = pid;
                    carDownAt[slot] = SystemClock.uptimeMillis();
                }
            }
            return true;
        }
        if (hit == TouchLayout.CAR_HIT_PEDALS) {
            if (pedalSlidePid < 0) {
                pedalSlidePid = pid;
                pedalSlideMode = TouchLayout.pedalMode(car, x);
            } else {
                int slot = TouchLayout.pedalMode(car, x) > 0 ? CAR_GAS : CAR_BRAKE;
                if (carOwner[slot] < 0) {
                    carOwner[slot] = pid;
                    carDownAt[slot] = SystemClock.uptimeMillis();
                }
            }
            return true;
        }
        if (hit >= CAR_DRIFT) {
            if (carOwner[hit] < 0) {
                carOwner[hit] = pid;
                carDownAt[hit] = SystemClock.uptimeMillis();
                ui.removeCallbacks(carLingerEnd[hit]);
                linger &= ~carLingerBit[hit];
                carLingerBit[hit] = 0;
                if (hit == CAR_EXIT) nativeLog("car: EXIT");
            }
            return true;
        }
        return false;
    }

    private void pressCam(int pid) {
        if (camOwner >= 0) return;
        camOwner = pid;
        camLookingBehind = false;
        ui.removeCallbacks(camHoldBegin);
        ui.postDelayed(camHoldBegin, CAM_HOLD_MS);
    }

    private void pressFoot(int c, int pid, float x, float y) {
        if (c == n) {
            pressCam(pid);
            return;
        }
        if (owner[c] >= 0) return;
        owner[c] = pid;
        downAt[c] = SystemClock.uptimeMillis();
        if (c == TouchLayout.STICK) {
            anchorLeftStick(x, y);
            updateLeftStick(x, y);
        } else if (c == TouchLayout.F10) {
            SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_F10);
            nativeLog("F10");
        } else {
            ui.removeCallbacks(lingerEnd[c]);
            linger &= ~lingerBit[c];
            lingerBit[c] = 0;
        }
    }

    private void release(int pid) {
        if (lookOwner == pid) {
            lookOwner = -1;
            long now = SystemClock.uptimeMillis();
            if (!lookDragged && (now - lookDownAt) < 220) {
                if (now - lastOpenTapAt < DOUBLE_TAP_MS) {
                    nativeCamAction(CAM_CENTRE);
                    nativeLog("cam: centre (double tap)");
                    lastOpenTapAt = 0;
                } else {
                    lastOpenTapAt = now;
                }
            } else if (lookDragged) {
                nativeLog(String.format(java.util.Locale.ROOT, "cam: drag turned %.2f, pitched %.2f rad", lookSumYaw, lookSumPitch));
            }
        }
        if (camOwner == pid) {
            camOwner = -1;
            ui.removeCallbacks(camHoldBegin);
            if (camLookingBehind) {
                camLookingBehind = false;
                nativeCamAction(CAM_BEHIND_UP);
            } else if (in3d && ctrl3d && !menuOpen) {
                nativeCamAction(CAM_DIST);
                nativeLog("cam: distance step");
            }
        }
        if (steerSlidePid == pid) {
            steerSlidePid = -1;
            steerSlideDir = 0;
        }
        if (pedalSlidePid == pid) {
            pedalSlidePid = -1;
            pedalSlideMode = 0;
        }
        for (int c = 0; c < CAR_COUNT; c++) {
            if (carOwner[c] != pid) continue;
            carOwner[c] = -1;
            if (c >= CAR_DRIFT) {
                long held = SystemClock.uptimeMillis() - carDownAt[c];
                if (held < MIN_HOLD_MS) {
                    int bit = CAR_BITS[c];
                    carLingerBit[c] = bit;
                    linger |= bit;
                    ui.postDelayed(carLingerEnd[c], MIN_HOLD_MS - held);
                }
            }
        }
        for (int c = 0; c < n; c++) {
            if (owner[c] != pid) continue;
            owner[c] = -1;
            if (c == TouchLayout.STICK) {
                lx = ly = 0;
                stickCx = layout[TouchLayout.STICK][0];
                stickCy = layout[TouchLayout.STICK][1];
            } else if (c == TouchLayout.F10) {
                SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_F10);
            } else {
                int bit = TouchLayout.buttonBit(c);
                long held = SystemClock.uptimeMillis() - downAt[c];
                if (held < MIN_HOLD_MS && bit != 0) {
                    lingerBit[c] = bit;
                    linger |= bit;
                    ui.postDelayed(lingerEnd[c], MIN_HOLD_MS - held);
                }
            }
        }
    }

    private void updateLeftStick(float x, float y) {
        double sr = Math.max(1.0, layout[TouchLayout.STICK][2]);
        double nx = (x - stickCx) / sr;
        double ny = (y - stickCy) / sr;
        double m = Math.hypot(nx, ny);
        if (m < 0.08) {
            lx = ly = 0;
            return;
        }
        double scaled = Math.min(1.0, (m - 0.08) / 0.78);
        lx = (int) Math.round((nx / m) * scaled * 32767.0);
        ly = (int) Math.round((ny / m) * scaled * 32767.0);
    }

    private void releaseAll() {
        if (owner[TouchLayout.F10] >= 0) SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_F10);
        java.util.Arrays.fill(owner, -1);
        java.util.Arrays.fill(lingerBit, 0);
        java.util.Arrays.fill(carOwner, -1);
        java.util.Arrays.fill(carLingerBit, 0);
        steerSlidePid = -1;
        steerSlideDir = 0;
        pedalSlidePid = -1;
        pedalSlideMode = 0;
        lookOwner = -1;
        lookDragged = false;
        camOwner = -1;
        ui.removeCallbacks(camHoldBegin);
        if (camLookingBehind) {
            camLookingBehind = false;
            nativeCamAction(CAM_BEHIND_UP);
        }
        for (Runnable r : lingerEnd) ui.removeCallbacks(r);
        for (Runnable r : carLingerEnd) ui.removeCallbacks(r);
        linger = 0;
        lx = ly = 0;
        stickCx = layout[TouchLayout.STICK][0];
        stickCy = layout[TouchLayout.STICK][1];
        sentButtons = 0;
        sentLx = sentLy = 0;
        nativeState(0, 0, 0);
        invalidate();
    }

    private int buttons() {
        int b = linger;
        for (int c = 0; c < n; c++) if (owner[c] >= 0) b |= TouchLayout.buttonBit(c);
        for (int c = 0; c < CAR_COUNT; c++) if (carOwner[c] >= 0) b |= CAR_BITS[c];
        if (steerSlideDir < 0) b |= BIT_DPAD_LEFT;
        else if (steerSlideDir > 0) b |= BIT_DPAD_RIGHT;
        if (pedalSlideMode > 0) b |= BIT_DPAD_UP;
        else if (pedalSlideMode < 0) b |= BIT_DPAD_DOWN;
        return b;
    }

    private void send() {
        if (hidden) return;
        int b = buttons();
        if (b == sentButtons && lx == sentLx && ly == sentLy) return;
        sentButtons = b;
        sentLx = lx;
        sentLy = ly;
        nativeState(b, lx, ly);
    }
}
