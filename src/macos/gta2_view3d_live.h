/*
 * gta2_view3d_live.h - GTA2 in 3D: what the live camera takes from the game,
 * and the render rectangle widened while a frame is drawn.
 *
 * Pure C, no Metal and no guest memory: gta2_view3d.m reads the game and
 * hands the numbers (and, for the rectangles, a host pointer to the render
 * camera's words) to these functions; the unit test hands them its own.
 * Units: blocks (x east, y south, z up) unless said Q14 (16384 a block, the
 * game's fixed point).
 *
 * The game's addresses cited here are from GTA 2 Recompiled (MIT,
 * almost-drowned-rat, commit f0dbee9, docs/re/: camera_distance.md,
 * framerate.md, minimap.md), each checked in this lift (src/recomp/gen_gta2):
 * see the live camera's section of gta2_view3d.m.
 */
#ifndef GTA2_VIEW3D_LIVE_H
#define GTA2_VIEW3D_LIVE_H

#include <stdint.h>
#include "gta2_view3d_cam.h"

/* ---- the render rectangles ----
 * The render camera (player+0x14C) keeps the view rectangle x0, x1, y0, y1 at
 * +0x78, +0x7C, +0x80, +0x84 and the same widened by a margin at +0x20, +0x24,
 * +0x28, +0x2C (x0 - m, x1 + m, y0 - m, y1 + m), Q14, both written by
 * sub_0041E7A0 (0x0041E851..0x0041E90A; gta2_widescreen.c's camera_compute
 * redoes the arithmetic and its self-test checks it frame by frame). */
#define V3D_RECT_WORDS 8
extern const uint32_t v3d_rect_off[V3D_RECT_WORDS];   /* +0x78 +0x7C +0x80 +0x84, then +0x20 +0x24 +0x28 +0x2C */

/* The view rectangle scaled about its centre by f and kept inside lo..hi (the
 * map's bounds, as the game clamps it), the margin rectangle kept at the
 * game's own margins around it. view/margin: x0, x1, y0, y1. */
void v3d_rect_widen(const int32_t view[4], const int32_t margin[4], float f, int32_t lo, int32_t hi,
                    int32_t out_view[4], int32_t out_margin[4]);

/* One draw's hold on the rectangles: the words as the game left them, and as
 * written. Zero-initialize. */
typedef struct { uint32_t *cam; uint32_t saved[V3D_RECT_WORDS], put[V3D_RECT_WORDS]; int held; } v3d_rect_hold_t;
/* Saves the rectangles of the camera at host pointer cam (its first word) and
 * writes them widened by f. Nothing is written for f <= 1 or a hold already
 * held. Returns 1 when written. */
int  v3d_rect_hold(v3d_rect_hold_t *h, uint32_t *cam, float f, int32_t lo, int32_t hi);
/* Puts every word back as saved. A word that no longer holds what was
 * written (someone else wrote it meanwhile) is left as found and counted:
 * the return value, 0 normally. Does nothing when not held. */
int  v3d_rect_release(v3d_rect_hold_t *h);
/* A draw's two ends, as gta2_view3d.m calls them. v3d_rect_frame_begin, at
 * the top of every draw (the 3D view on or off): a hold whose draw end was
 * not seen is put back first; then, only when this frame's 3D pass draws
 * (drawing, with the camera's words at cam), the rectangles are widened.
 * v3d_rect_frame_end, first thing at the world's end (0x0045A619, every
 * draw): put back. It takes no flag, so F9 between the two cannot leave them
 * widened. Both return the words found changed by others in what they put
 * back, -1 when nothing was held. */
int  v3d_rect_frame_begin(v3d_rect_hold_t *h, int drawing, uint32_t *cam, float f, int32_t lo, int32_t hi);
int  v3d_rect_frame_end(v3d_rect_hold_t *h);

/* ---- the sprites' fade ----
 * Alpha 1 to 0 over the last `band` blocks before the rectangle's edge
 * (x0, x1, y0, y1, blocks), along the camera's view direction (fx, fy) from
 * the point: how far the point is from leaving the rectangle going the way
 * the camera looks. 0 outside; 1 with no direction. */
float v3d_fade_alpha(const float rect[4], float x, float y, float fx, float fy, float band);
/* The game's live area: how far the point lies outside the rectangle (x0, x1, y0, y1, blocks), the larger of its
 * distances past the x and the y edges, so negative inside (minus the distance to the nearest edge). The game makes
 * its traffic and people just outside its own view rectangle and removes them a little further out (measured, see
 * gta2_view3d.m's fade_sprites), where the 3D view, which sees past that rectangle, would show them pop. */
float v3d_live_out(const float rect[4], float x, float y);
/* Alpha 1 to 0 as the point goes from `edge - band` to `edge` blocks outside the rectangle (v3d_live_out); 0 past
 * it, 1 within. band <= 0: a step at the edge. */
float v3d_live_alpha(const float rect[4], float x, float y, float edge, float band);
/* What came into the game's draw, and when: by the sprite's guest address, draw by draw. A sprite not drawn the draw
 * before (new, or its slot given to another: the game's sprites are a pool), or moved `jump` blocks or more since it
 * (a slot freed and taken again within one draw), has come anew; when it comes at the live area's edge (out, from
 * v3d_live_out, over `edge_in`: within that many blocks inside the view's edge, or outside it) it fades in over `fade_s`
 * seconds of the game's time t from then, else it is whole at once (a ped out of a car, the player put back: inside the
 * view, where the game shows them at once too). Zero-initialize; v3d_appear_frame before each draw's sprites. */
#define V3D_APPEAR_N 4096
typedef struct { uint32_t va, seen; float x, y; double t0; } v3d_appear_slot_t;
typedef struct { v3d_appear_slot_t s[V3D_APPEAR_N]; uint32_t frame; } v3d_appear_t;
void  v3d_appear_frame(v3d_appear_t *a);
float v3d_appear_alpha(v3d_appear_t *a, uint32_t va, float x, float y, float out, double t, float edge_in, float jump, float fade_s);
/* One car's or ped's live fade, as both 3D views draw it (gta2_view3d.m and src/android/gta2_view3d_vk.c): the smaller
 * of v3d_live_alpha with the kind's ring and v3d_appear_alpha, at x, y (blocks), for the sprite at guest address va,
 * against the game's own view rectangle (v3d_rect_game, not widened), at the game time t (s). The rings, from the
 * measurement in gta2_view3d.m (fade_sprites): a ped whole up to 0.5 block inside the view's edge and gone 1 block
 * past it; a car whole up to 5 blocks past it and gone at 8. Both fade in over V3D_LIVE_FADE_IN_S when they come
 * within V3D_LIVE_EDGE_IN of the edge (or outside it); a move of V3D_LIVE_JUMP blocks between two draws is another
 * sprite in the slot. Any other kind: 1. v3d_appear_frame before each draw's sprites, as for v3d_appear_alpha. */
enum { V3D_LIVE_OTHER, V3D_LIVE_CAR, V3D_LIVE_PED };
#define V3D_LIVE_FADE_IN_S 0.5f
#define V3D_LIVE_EDGE_IN 1.5f
#define V3D_LIVE_JUMP 3.0f
float v3d_live_fade(v3d_appear_t *a, int kind, uint32_t va, const float view[4], float x, float y, double t);
/* The game's own rectangles (blocks, x0, x1, y0, y1), as it left them before the widening: the hold's saved words while
 * it holds, else the words of the camera at host pointer cam (its first word, as v3d_rect_hold takes it). view or
 * margin may be NULL. Returns 0 (and writes nothing) with no hold and no cam. */
int   v3d_rect_game(const v3d_rect_hold_t *h, const uint32_t *cam, float view[4], float margin[4]);

/* ---- how far the view sees ----
 * The city's fog (start, end, blocks) for F10's "3D distance" step: 0 Near, 20 to 40 (the view's first fog); 1 Far,
 * 28 to 56; 2 Farther, 40 to 80. The end also bounds the chunks and props drawn. Any other step is Near. The map is
 * whole in memory, so the city can be drawn that far; the cars and people are not (see the live area above), and fade
 * where the game makes and removes them, whatever the step. */
void v3d_dist_fog(int step, float fog[2]);

/* ---- the target ---- */
typedef struct { int ok; float pos[3]; float heading; } v3d_place_t;   /* heading in radians, as v3d_target_t */
typedef struct {
    int mode;                /* the camera's control mode, player+0x68 (0..3) */
    v3d_place_t ped, car;    /* the player's ped, and its car's sprite when in one (car.ok) */
    v3d_place_t aux_ped, aux_car, aux_obj;   /* modes 2 and 3: the aux camera's ped (and its car), or its object */
    v3d_place_t centre;      /* the render camera's centre: when nothing else is there */
} v3d_live_in_t;
enum { V3D_SRC_NONE, V3D_SRC_PED, V3D_SRC_CAR, V3D_SRC_AUX_PED, V3D_SRC_AUX_CAR, V3D_SRC_AUX_OBJ, V3D_SRC_CENTRE };
extern const char *const v3d_src_name[7];
/* The camera's target: in modes 2 and 3 the aux camera's (its object, else
 * its ped's car, else its ped) unless it lies 3 blocks or more off the render
 * camera's centre (the view the game shows), else the player's car, else the
 * player's ped; the render camera's centre when none is there. speed (blocks a second) goes
 * in for a car. Returns the source (V3D_SRC_NONE: t untouched). */
int  v3d_pick_target(const v3d_live_in_t *in, float speed, v3d_target_t *t);

/* The target's speed, by the world tick: each new tick, the distance from the
 * last tick's place over the ticks between (33 ms each); a jump of 3 blocks
 * or more, another source or the tick going back starts again at 0. */
typedef struct { uint32_t tick; int src, have; float pos[3], speed; } v3d_speed_t;
float v3d_speed_note(v3d_speed_t *s, uint32_t tick, int src, const float pos[3]);

/* The time the camera moves by (s): the game's, as the picture shows it,
 * (ticks - 1 + alpha) ticks of 33 ms, the 16-bit world tick counter unwrapped
 * (going back or leaping, a new level, counts as one tick) and alpha the
 * --fps layer's blend (1 without it). It never runs back: while the game
 * stands (paused) the counter holds but the blend keeps cycling 0 to 1 every
 * 33 ms over sprites that do not move; the time finishes the last tick's
 * blend once and then stands with them. */
typedef struct { int have; uint32_t tick, n; double t; } v3d_gtime_t;
double v3d_game_time(v3d_gtime_t *g, uint32_t tick16, float alpha);

#endif
