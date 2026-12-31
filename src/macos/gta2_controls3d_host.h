/*
 * gta2_controls3d_host.h - GTA III controls for GTA2's 3D view: the host's
 * side, on the game's thread.
 *
 * With F10's "3D controls" at "GTA III" (gta_menu.c) and the 3D view drawn
 * ("mode C active"), GTA III's camera is turned by the mouse (relative, the
 * cursor hidden) and the pad's right stick; Q and E look left and right in a
 * car, Caps Lock (while locked: SDL on macOS reports the lock's state), the
 * middle button and R3 look behind, R and L3 centre, C, Home and Back step
 * the distance (near, middle, far; middle at start, kept for the session).
 * A key is taken only when none of GTA2's 12 controls is bound to it. On
 * foot, the arrows, the free W A S D, the left stick, the dpad and the tick
 * script's mc-* ask for a direction on the screen, which the translator
 * (gta2_controls3d.h) walks with GTA2's own up, left and right keys. With
 * "GTA 2" every hook tests the flag and returns. Without the 3D view drawn,
 * F10's "2D walking" at "Screen direction" (the default) has the translator
 * walk the 2D view's screen directions the same way, by its fixed yaw
 * (c3_walk_view); the camera's keys, mouse and stick stay the 3D view's.
 *
 * Stage 0 (a recon): with GTA2_3D_CTRL_LOG set, the game's own 12 key
 * bindings are logged once per game. Guest memory is only read.
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "gta2_view3d_cam.h"

/* After gta_pad_start (in audit mode too): the key hook chained after F10's,
 * the pad's camera and move hooks set, the relative mouse wrapped (C7). */
void gta2_controls3d_start(void);
/* Each pump (frame_pump, after gta_pad_pump): the option's changes logged, the
 * translator's keys taken over or handed back, its pause guard, the relative
 * mouse asked for, the mouse's turn, the middle button. */
void gta2_controls3d_frame(void);
/* Every world tick, from the lift's top of sub_00445A20, after the tick
 * script's keys (gta2_replay.c); `tick` is the world tick counter. On foot in
 * mode C, the translator's up, left and right for the screen's direction. */
void gta2_controls3d_tick(uint32_t tick);
/* The 3D view's GTA III camera (gta2_view3d.m's live_camera): the turn and the
 * presses since the last call, drained; the looks and the distance held now. */
void gta2_controls3d_cam_input(int in_car, v3d_cam_in_t *out);
/* A script's item, on the game's thread (gta2_main.c's queue): "camyaw=DEG"
 * puts the on-foot camera at DEG (degrees: 0 north, clockwise) at the next
 * cam_input. */
void gta2_controls3d_host(const char *cmd);
/* 1 and the degrees when cmd is "camyaw=" and a finite number (any thread:
 * it reads no state). */
int gta2_controls3d_camyaw_of(const char *cmd, double *deg);
/* The 3D view's camera stands this frame (the game time stands): the mouse's
 * and the stick's turn so far waits for the next cam_input, and is dropped
 * once the game time has stood for more than 0.1 s of host time (C18,
 * c3_cam_still); host-camyaw and a centre press wait for the next cam_input. */
void gta2_controls3d_cam_still(void);
/* The tick script's mc-* (gta2_replay.c), on the game's thread: the screen
 * directions `dirs` (C3_* bits) held or let go, as a key would be. */
void gta2_controls3d_script(unsigned dirs, int down);
/* 1: the option is "GTA III". */
int gta2_controls3d_wanted(void);

#ifdef __ANDROID__
/* The Android touch overlay's bridge (TouchPad.java through gta2_android_touch.c), from the UI thread, under a lock:
 * - touch_look: radians to add to the camera's turn and pitch (a drag on the open screen), taken at the next update;
 * - touch_cam: a GTA2_TOUCH_CAM_* action of the Cam button;
 * - state_bits: GTA2_TOUCH_* of the last frame, for the overlay to pick its layout.
 * The camera's input is dropped while the camera is not live (the option off, no 3D view, the menu, a pause). The
 * numbers are the Java side's too (TouchPad.java's CAM_* and STATE_*). */
enum { GTA2_TOUCH_CAM_DIST = 1, GTA2_TOUCH_CAM_CENTRE = 2, GTA2_TOUCH_CAM_BEHIND_DOWN = 3, GTA2_TOUCH_CAM_BEHIND_UP = 4 };
enum { GTA2_TOUCH_3D = 1, GTA2_TOUCH_IN_CAR = 2, GTA2_TOUCH_MENU = 4, GTA2_TOUCH_GTA3 = 8 };
void gta2_controls3d_touch_look(float d_yaw, float d_pitch);
void gta2_controls3d_touch_cam(int action);
int  gta2_controls3d_state_bits(void);
#endif

/* gta2_replay.c's checked read of guest memory: 1 when all n bytes at
 * base + off were read into dst. */
int gta2_replay_read_at(uint32_t base, unsigned off, void *dst, size_t n);
