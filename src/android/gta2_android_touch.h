/* GTA2 on Android (docs/android.md): the touch overlay's gamepad.
 *
 * android/app/java/io/github/gta2recomp/TouchPad.java draws the controls over
 * the game and sends their state here by JNI (its static natives, defined in
 * gta2_android_touch.c). This file presents it as an SDL virtual joystick,
 * "GTA2 touch", the same shape as the test pad "GTA2 pad file"
 * (gta2_android_pad.h): SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6 axes, the 15
 * standard buttons. The game's gta_pad.c opens it through SDL_GameController
 * as it opens a physical pad; nothing is written into the game's memory.
 * (The pattern is resistance-recomp's TouchPad.java and res_touch.cpp, MIT,
 * Copyright (c) 2026 Erik Martins; the code here is GTA2's own.)
 *
 * The JNI calls, class io.github.gta2recomp.TouchPad, all static native:
 *   nativeAttach()   the overlay is shown: attach the pad (at once once
 *                    gta2_android_touch_start has run, else at that start);
 *   nativeDetach()   the overlay hid (a physical pad came): detach it;
 *   nativeState(buttons, lx, ly)  buttons is the stage-0 pad.txt mask (A 0x1,
 *                    B 0x2, X 0x4, Y 0x8, START 0x40, LB 0x200, RB 0x400), lx
 *                    and ly the left stick, -32768..32767, y down;
 *   nativeLog(line)  "[touch] <line>" in the game's log. Lines that come
 *                    before the log is up (gta2_android_touch_start) wait for
 *                    it, in order.
 * They run on Android's UI thread; the attach, the detach and the state are
 * done under one mutex, through SDL's own (locked) joystick calls.
 *
 * F10 is not a pad button: SDL 2.32's virtual mapping has no touchpad button
 * (SDL_virtualjoystick.c), so the overlay sends KEYCODE_F10 as a key. */
#ifndef GTA2_ANDROID_TOUCH_H
#define GTA2_ANDROID_TOUCH_H

/* Called by the app's entry once the log is up and SDL's joystick and game
 * controller subsystems are, after the test pad (so the test pad keeps
 * device index 0, the one gta_pad.c opens). Writes the lines nativeLog kept,
 * then attaches the pad if the overlay asked for it before.
 * Returns 0 when the pad is attached, 1 when it waits (the overlay is hidden,
 * or not made yet) and -1 on failure (logged). */
int gta2_android_touch_start(void);

#endif
