/* gta2_view3d_live_test.c: GTA2 in 3D's live target and widened render rectangle, pure C. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_live.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)
static int near_(float a, float b, float e) { return fabsf(a - b) < e; }
#define Q(b) ((int32_t)((b) * 16384))

static void test_widen(void) {
    /* a view 10 blocks wide around x 100, 7.5 high around y 50, margins of 1 block */
    int32_t view[4] = { Q(95), Q(105), Q(46.25), Q(53.75) }, margin[4] = { Q(94), Q(106), Q(45.25), Q(54.75) }, v[4], m[4];
    v3d_rect_widen(view, margin, 2.0f, 0, Q(255), v, m);
    CHECK(v[0] == Q(90) && v[1] == Q(110), "x %d %d", v[0], v[1]);
    CHECK(v[2] == Q(42.5) && v[3] == Q(57.5), "y %d %d", v[2], v[3]);
    CHECK(m[0] == Q(89) && m[1] == Q(111) && m[2] == Q(41.5) && m[3] == Q(58.5), "margin %d %d %d %d", m[0], m[1], m[2], m[3]);
    /* at the map's edge: clamped as the game clamps (the margin still a block out) */
    int32_t e[4] = { Q(2), Q(12), Q(10), Q(20) }, em[4] = { Q(1), Q(13), Q(9), Q(21) };
    v3d_rect_widen(e, em, 3.0f, 0, Q(255), v, m);
    CHECK(v[0] == 0 && v[1] == Q(22) && m[0] == Q(-1) && m[1] == Q(23), "edge: %d %d margin %d %d", v[0], v[1], m[0], m[1]);
    /* f = 1: unchanged */
    v3d_rect_widen(view, margin, 1.0f, 0, Q(255), v, m);
    CHECK(!memcmp(v, view, sizeof v) && !memcmp(m, margin, sizeof m), "f 1 changed the rectangles");
}

/* The render camera as guest words: 0x30 of them, the rectangles at +0x20 and +0x78. */
static uint32_t cam[0x30];
static void cam_fill(void) {
    for (int i = 0; i < 0x30; i++) cam[i] = 0xA5000000u + (uint32_t)i;
    int32_t r[8] = { Q(95), Q(105), Q(46.25), Q(53.75), Q(94), Q(106), Q(45.25), Q(54.75) };
    for (int i = 0; i < 8; i++) cam[v3d_rect_off[i] / 4] = (uint32_t)r[i];
}

static void test_hold_release(void) {
    uint32_t before[0x30];
    v3d_rect_hold_t h; memset(&h, 0, sizeof h);
    cam_fill(); memcpy(before, cam, sizeof cam);
    CHECK(v3d_rect_hold(&h, cam, 2.0f, 0, Q(255)) == 1, "not held");
    CHECK((int32_t)cam[0x78 / 4] == Q(90) && (int32_t)cam[0x2C / 4] == Q(58.5), "not widened: %d %d", (int32_t)cam[0x78 / 4], (int32_t)cam[0x2C / 4]);
    for (int i = 0; i < 0x30; i++) {                    /* nothing else written */
        int rect = 0;
        for (int k = 0; k < 8; k++) rect |= v3d_rect_off[k] / 4 == (uint32_t)i;
        if (!rect) CHECK(cam[i] == before[i], "word %d written", i);
    }
    CHECK(v3d_rect_hold(&h, cam, 3.0f, 0, Q(255)) == 0, "held twice");
    CHECK(v3d_rect_release(&h) == 0, "release found changes");
    CHECK(!memcmp(cam, before, sizeof cam), "not restored");
    CHECK(v3d_rect_release(&h) == 0 && !memcmp(cam, before, sizeof cam), "a second release wrote");
    /* f <= 1: no write at all */
    CHECK(v3d_rect_hold(&h, cam, 1.0f, 0, Q(255)) == 0 && !h.held && !memcmp(cam, before, sizeof cam), "f 1 wrote");
    /* a word the game wrote meanwhile is left as the game wrote it, and counted */
    v3d_rect_hold(&h, cam, 2.0f, 0, Q(255));
    cam[0x80 / 4] = 12345;
    CHECK(v3d_rect_release(&h) == 1, "change not counted");
    CHECK(cam[0x80 / 4] == 12345, "the game's write undone");
    CHECK(cam[0x78 / 4] == before[0x78 / 4] && cam[0x24 / 4] == before[0x24 / 4], "the rest not restored");
}

/* F9 in the middle of a frame, through the calls gta2_view3d.m makes: the
 * top of every draw v3d_rect_frame_begin(0), and when the 3D pass will draw
 * v3d_rect_frame_begin(1, ...); the world's end v3d_rect_frame_end. The 3D
 * option is read only at the draw's start (gta2_view3d_on), as there. */
static int g_on;
static void draw_begin(v3d_rect_hold_t *h) {
    v3d_rect_frame_begin(h, 0, NULL, 0, 0, 0);
    if (g_on) v3d_rect_frame_begin(h, 1, cam, 2.0f, 0, Q(255));
}
static void test_toggle_mid_frame(void) {
    uint32_t before[0x30];
    v3d_rect_hold_t h; memset(&h, 0, sizeof h);
    cam_fill(); memcpy(before, cam, sizeof cam);
    /* on at the draw's start, off before its end */
    g_on = 1, draw_begin(&h);
    CHECK((int32_t)cam[0x78 / 4] == Q(90), "not widened while drawn");
    g_on = 0;                                            /* F9 */
    CHECK(v3d_rect_frame_end(&h) == 0, "end found changes");
    CHECK(!memcmp(cam, before, sizeof cam), "left widened after F9 mid-frame");
    CHECK(v3d_rect_frame_end(&h) == -1 && !memcmp(cam, before, sizeof cam), "a second end wrote");
    /* off at the start, on before the end: nothing written at all */
    g_on = 0, draw_begin(&h);
    g_on = 1;
    CHECK(v3d_rect_frame_end(&h) == -1 && !memcmp(cam, before, sizeof cam), "F9 on mid-frame wrote");
    /* an end not seen: the next draw's start puts back, with the 3D view off by then */
    g_on = 1, draw_begin(&h);
    g_on = 0, draw_begin(&h);
    CHECK(!h.held && !memcmp(cam, before, sizeof cam), "a hold outlived its draw");
    /* ...and with it still on: put back, then widened once, not twice */
    g_on = 1, draw_begin(&h), draw_begin(&h);
    CHECK((int32_t)cam[0x78 / 4] == Q(90), "widened twice: %d", (int32_t)cam[0x78 / 4]);
    v3d_rect_frame_end(&h);
    CHECK(!memcmp(cam, before, sizeof cam), "not restored after a missed end");
}

static void test_fade(void) {
    float r[4] = { 90, 110, 40, 60 };
    /* looking north (0, -1): the far edge is y 40 */
    CHECK(near_(v3d_fade_alpha(r, 100, 50, 0, -1, 1.5f), 1, 1e-6f), "middle");
    CHECK(near_(v3d_fade_alpha(r, 100, 41.5f, 0, -1, 1.5f), 1, 1e-5f), "band's start");
    CHECK(near_(v3d_fade_alpha(r, 100, 40.75f, 0, -1, 1.5f), 0.5f, 1e-5f), "band's middle %g", v3d_fade_alpha(r, 100, 40.75f, 0, -1, 1.5f));
    CHECK(near_(v3d_fade_alpha(r, 100, 40, 0, -1, 1.5f), 0, 1e-6f), "edge");
    CHECK(v3d_fade_alpha(r, 100, 39, 0, -1, 1.5f) == 0, "outside");
    /* near the back edge but looking away from it: shown */
    CHECK(near_(v3d_fade_alpha(r, 100, 59.5f, 0, -1, 1.5f), 1, 1e-6f), "back edge");
    /* looking east: the side edge x 110 is the far one */
    CHECK(near_(v3d_fade_alpha(r, 109.25f, 50, 1, 0, 1.5f), 0.5f, 1e-5f), "east");
    /* diagonal (north-east): 0.75 blocks to x 110 along x is 0.75 * sqrt 2 along the ray */
    CHECK(near_(v3d_fade_alpha(r, 109.25f, 50, 1, -1, 1.5f), 0.75f * sqrtf(2) / 1.5f, 1e-4f), "diagonal %g", v3d_fade_alpha(r, 109.25f, 50, 1, -1, 1.5f));
    /* no direction: shown */
    CHECK(v3d_fade_alpha(r, 100, 40.2f, 0, 0, 1.5f) == 1, "no direction");
}

static void test_live(void) {
    float r[4] = { 90, 110, 40, 60 };
    CHECK(near_(v3d_live_out(r, 100, 50), -10, 1e-6f), "centre: %g", v3d_live_out(r, 100, 50));
    CHECK(near_(v3d_live_out(r, 108, 45), -2, 1e-6f), "inside, nearest edge x 110: %g", v3d_live_out(r, 108, 45));
    CHECK(near_(v3d_live_out(r, 113, 50), 3, 1e-6f), "east of it: %g", v3d_live_out(r, 113, 50));
    CHECK(near_(v3d_live_out(r, 100, 36), 4, 1e-6f), "north of it: %g", v3d_live_out(r, 100, 36));
    CHECK(near_(v3d_live_out(r, 112, 35), 5, 1e-6f), "past a corner, the larger: %g", v3d_live_out(r, 112, 35));
    /* the people's (edge 0, band 2): gone at the view's edge, whole 2 blocks in */
    CHECK(v3d_live_alpha(r, 100, 50, 0, 2) == 1, "centre");
    CHECK(near_(v3d_live_alpha(r, 109, 50, 0, 2), 0.5f, 1e-6f), "1 block in: %g", v3d_live_alpha(r, 109, 50, 0, 2));
    CHECK(v3d_live_alpha(r, 110, 50, 0, 2) == 0 && v3d_live_alpha(r, 111, 50, 0, 2) == 0, "at and past the edge");
    CHECK(v3d_live_alpha(r, 108, 50, 0, 2) == 1, "the band's inner end");
    /* the cars' (an edge outside the view): whole up to edge - band, gone from the edge */
    CHECK(v3d_live_alpha(r, 112, 50, 4, 2) == 1 && near_(v3d_live_alpha(r, 113, 50, 4, 2), 0.5f, 1e-6f) && v3d_live_alpha(r, 114, 50, 4, 2) == 0,
          "cars' band: %g %g %g", v3d_live_alpha(r, 112, 50, 4, 2), v3d_live_alpha(r, 113, 50, 4, 2), v3d_live_alpha(r, 114, 50, 4, 2));
    CHECK(v3d_live_alpha(r, 113.9f, 50, 4, 0) == 1 && v3d_live_alpha(r, 114, 50, 4, 0) == 0, "no band: a step");
}

static void test_appear(void) {
    static v3d_appear_t a;                            /* zeroed */
    float r[4] = { 90, 110, 40, 60 };
    /* a ped made just past the view's edge (out 0.5) at t 10 fades in over 0.5 s; one there from the start (inside) is whole */
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x1000, 100, 50, v3d_live_out(r, 100, 50), 10.0, 1.5f, 3, 0.5f) == 1, "inside: whole at once");
    CHECK(v3d_appear_alpha(&a, 0x2000, 110.5f, 50, v3d_live_out(r, 110.5f, 50), 10.0, 1.5f, 3, 0.5f) == 0, "at the edge: from 0");
    CHECK(v3d_appear_alpha(&a, 0x2000, 110.5f, 50, 0.5f, 10.0, 1.5f, 3, 0.5f) == 0, "the same draw again: unchanged");
    v3d_appear_frame(&a);
    CHECK(near_(v3d_appear_alpha(&a, 0x2000, 110.4f, 50, 0.4f, 10.25, 1.5f, 3, 0.5f), 0.5f, 1e-6f), "a quarter second on: half");
    CHECK(v3d_appear_alpha(&a, 0x1000, 100, 50, -10, 10.25, 1.5f, 3, 0.5f) == 1, "still whole");
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x2000, 110.3f, 50, 0.3f, 10.6, 1.5f, 3, 0.5f) == 1, "whole after 0.5 s");
    /* not drawn for a draw (its slot freed), then back at the edge: anew */
    v3d_appear_frame(&a);
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x2000, 89.5f, 45, 0.5f, 11.0, 1.5f, 3, 0.5f) == 0, "back after a gap: from 0");
    /* drawn in consecutive draws but 3 blocks or more away (freed and taken again within a draw): anew */
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x1000, 100, 59.0f, -1.0f, 11.1, 1.5f, 3, 0.5f) == 0, "moved 9 blocks, to 1 block inside the edge: fades in");
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x3000, 100, 41, -1.0f, 11.2, 1.5f, 3, 0.5f) == 0, "new, 1 block inside the edge: fades in");
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x3000, 100, 49, -9.0f, 11.3, 1.5f, 3, 0.5f) == 1, "jumped 8 blocks, deep inside: whole at once");
    v3d_appear_frame(&a);
    CHECK(v3d_appear_alpha(&a, 0x3000, 100, 49.1f, -8.9f, 11.35, 1.5f, 3, 0.5f) == 1, "and stays whole");
    CHECK(v3d_appear_alpha(&a, 0, 100, 49, 5, 11.35, 1.5f, 3, 0.5f) == 1, "no address: whole");
}

/* The one live fade both views draw (gta2_view3d.m, src/android/gta2_view3d_vk.c): the kinds' rings, the fade-in, objects whole */
static void test_live_fade(void) {
    static v3d_appear_t a;                            /* zeroed */
    float r[4] = { 90, 110, 40, 60 };
    v3d_appear_frame(&a);
    CHECK(v3d_live_fade(&a, V3D_LIVE_OTHER, 0x10, r, 120, 50, 1.0) == 1, "an object: whole, even far out");
    CHECK(v3d_live_fade(&a, V3D_LIVE_PED, 0x20, r, 100, 50, 1.0) == 1, "a ped deep inside: whole at once");
    CHECK(v3d_live_fade(&a, V3D_LIVE_PED, 0x30, r, 110.5f, 50, 1.0) == 0, "a ped made 0.5 past the edge: from 0");
    CHECK(v3d_live_fade(&a, V3D_LIVE_CAR, 0x40, r, 100, 50, 1.0) == 1, "a car deep inside: whole");
    CHECK(v3d_live_fade(&a, V3D_LIVE_CAR, 0x50, r, 114.5f, 50, 1.0) == 0, "a car made 4.5 past the edge: fades in, from 0");
    v3d_appear_frame(&a);
    CHECK(near_(v3d_live_fade(&a, V3D_LIVE_PED, 0x30, r, 110.0f, 50, 1.25), 0.5f, 1e-6f), "the ped at the edge a quarter second on: half (fade-in)");
    CHECK(near_(v3d_live_fade(&a, V3D_LIVE_CAR, 0x50, r, 114.5f, 50, 1.25), 0.5f, 1e-6f), "the car a quarter second on: half");
    v3d_appear_frame(&a);
    CHECK(v3d_live_fade(&a, V3D_LIVE_CAR, 0x50, r, 115.0f, 50, 2.0) == 1, "a car 5 past the edge, faded in: whole");
    CHECK(near_(v3d_live_fade(&a, V3D_LIVE_CAR, 0x50, r, 116.5f, 50, 2.0), 0.5f, 1e-6f), "6.5 past: half (ring 8, band 3)");
    CHECK(v3d_live_fade(&a, V3D_LIVE_CAR, 0x50, r, 118.0f, 50, 2.0) == 0, "8 past: gone");
    CHECK(near_(v3d_live_fade(&a, V3D_LIVE_PED, 0x30, r, 110.25f, 50, 2.0), 0.5f, 1e-6f), "the ped, faded in, 0.25 past: half (ring 1, band 1.5)");
    CHECK(v3d_live_fade(&a, V3D_LIVE_PED, 0x30, r, 111.0f, 50, 2.0) == 0, "a ped 1 past: gone");
}

/* The game's own rectangles: the hold's saved words while it holds (the camera's are widened then), else the camera's */
static void test_rect_game(void) {
    uint32_t c[0x30];
    memset(c, 0, sizeof c);
    int32_t w[8] = { Q(95), Q(105), Q(46.25), Q(53.75), Q(94), Q(106), Q(45.25), Q(54.75) };
    for (int i = 0; i < 8; i++) c[v3d_rect_off[i] / 4] = (uint32_t)w[i];
    v3d_rect_hold_t h;
    memset(&h, 0, sizeof h);
    float v[4], m[4];
    CHECK(v3d_rect_game(&h, NULL, v, m) == 0, "no hold, no camera: nothing");
    CHECK(v3d_rect_game(&h, c, v, m) == 1 && v[0] == 95 && v[1] == 105 && v[2] == 46.25f && v[3] == 53.75f && m[0] == 94 && m[3] == 54.75f,
          "not held: the camera's, %g %g %g %g", v[0], v[1], v[2], v[3]);
    CHECK(v3d_rect_hold(&h, c, 2.0f, 0, Q(255)) == 1, "held");
    CHECK((int32_t)c[0x78 / 4] == Q(90), "the camera's words widened");
    CHECK(v3d_rect_game(&h, c, v, NULL) == 1 && v[0] == 95 && v[1] == 105, "held: the game's own, not the widened %g %g", v[0], v[1]);
    CHECK(v3d_rect_game(&h, NULL, NULL, m) == 1 && m[0] == 94 && m[1] == 106, "held, no camera needed: margin %g %g", m[0], m[1]);
    v3d_rect_release(&h);
}

static void test_dist(void) {
    float f[2];
    v3d_dist_fog(0, f);
    CHECK(f[0] == 20 && f[1] == 40, "Near: the first fog, %g..%g", f[0], f[1]);
    v3d_dist_fog(1, f);
    CHECK(f[0] == 28 && f[1] == 56, "Far: %g..%g", f[0], f[1]);
    v3d_dist_fog(2, f);
    CHECK(f[0] == 40 && f[1] == 80, "Farther: %g..%g", f[0], f[1]);
    v3d_dist_fog(3, f);
    CHECK(f[0] == 20 && f[1] == 40, "out of range: Near");
    v3d_dist_fog(-1, f);
    CHECK(f[0] == 20 && f[1] == 40, "negative: Near");
}

static v3d_place_t pl(float x, float y, float z, float h) { v3d_place_t p = { 1, { x, y, z }, h }; return p; }

static void test_pick(void) {
    v3d_live_in_t in; v3d_target_t t;
    memset(&in, 0, sizeof in);
    CHECK(v3d_pick_target(&in, 0, &t) == V3D_SRC_NONE, "nothing: a source");
    in.ped = pl(10, 20, 2, 1.0f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_PED && t.x == 10 && t.y == 20 && t.heading == 1.0f && !t.in_car && t.speed == 0,
          "on foot: %g %g in_car %d speed %g", t.x, t.y, t.in_car, t.speed);
    in.car = pl(11, 21, 2, 2.0f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_CAR && t.x == 11 && t.heading == 2.0f && t.in_car && t.speed == 5, "in a car");
    /* modes 2 and 3: the aux camera's target over the player's */
    in.aux_ped = pl(30, 40, 2, 0.5f);
    in.mode = 1;
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_CAR, "mode 1 took the aux camera");
    for (int m = 2; m <= 3; m++) {
        in.mode = m;
        CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_AUX_PED && t.x == 30 && !t.in_car, "mode %d: aux ped", m);
    }
    in.aux_car = pl(31, 41, 2, 0.6f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_AUX_CAR && t.x == 31 && t.in_car, "aux ped's car");
    in.aux_obj = pl(50, 60, 3, 0.7f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_AUX_OBJ && t.x == 50 && !t.in_car, "aux object");
    /* mode 2 with no aux target: the render camera's centre, not the player */
    memset(&in.aux_ped, 0, sizeof in.aux_ped), memset(&in.aux_car, 0, sizeof in.aux_car), memset(&in.aux_obj, 0, sizeof in.aux_obj);
    in.centre = pl(70, 80, 2, 0.1f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_CENTRE && t.x == 70, "no aux target: centre");
    /* BUSTED (work/t7/r7b): the aux camera's ped moved to the police station
     * while the game's view stays on the arrest: the view's centre, not the ped */
    in.mode = 2;
    in.aux_ped = pl(233.5f, 187.5f, 3, 0);
    in.centre = pl(171.5f, 156.0f, 2, 0.1f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_CENTRE && t.x == 171.5f, "aux ped off the view: followed");
    in.aux_ped = pl(172.0f, 157.0f, 2, 0.4f);           /* the next tick: the arresting cop, in the view */
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_AUX_PED && t.x == 172.0f, "aux ped in the view: not followed");
    in.aux_ped = pl(171.5f + 2.9f, 156.0f, 2, 0.4f);
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_AUX_PED, "2.9 blocks off: still the aux ped");
    memset(&in.aux_ped, 0, sizeof in.aux_ped);
    in.centre = pl(70, 80, 2, 0.1f);
    /* no ped at all (between lives): the centre */
    in.mode = 0; in.ped.ok = in.car.ok = 0;
    CHECK(v3d_pick_target(&in, 5, &t) == V3D_SRC_CENTRE && t.x == 70, "no ped: centre");
}

static void test_speed(void) {
    v3d_speed_t s; memset(&s, 0, sizeof s);
    float p[3] = { 10, 10, 2 };
    CHECK(v3d_speed_note(&s, 100, V3D_SRC_CAR, p) == 0, "first");
    p[1] -= 0.2f;                                        /* 0.2 blocks in a tick */
    CHECK(near_(v3d_speed_note(&s, 101, V3D_SRC_CAR, p), 0.2f / 0.033f, 1e-3f), "one tick: %g", s.speed);
    CHECK(near_(v3d_speed_note(&s, 101, V3D_SRC_CAR, p), 0.2f / 0.033f, 1e-3f), "the same tick again: kept");
    p[1] -= 0.4f;
    CHECK(near_(v3d_speed_note(&s, 103, V3D_SRC_CAR, p), 0.2f / 0.033f, 1e-3f), "two ticks: %g", s.speed);
    p[1] -= 5;                                           /* a jump */
    CHECK(v3d_speed_note(&s, 104, V3D_SRC_CAR, p) == 0, "jump: %g", s.speed);
    p[1] -= 0.1f;
    CHECK(v3d_speed_note(&s, 105, V3D_SRC_PED, p) == 0, "another source: %g", s.speed);
    CHECK(v3d_speed_note(&s, 3, V3D_SRC_PED, p) == 0, "tick back (a new game)");
}

/* The camera's time: ticks and blend in step; while the counter holds and the
 * blend cycles (paused), it finishes the tick once and then stands; it goes on
 * from there when the ticks come back; a wrap of the 16-bit counter is one tick. */
static void test_game_time(void) {
    v3d_gtime_t g; memset(&g, 0, sizeof g);
    double t0 = v3d_game_time(&g, 100, 0.5f), t = t0, prev = t0;
    t = v3d_game_time(&g, 100, 0.9f);
    CHECK(fabs(t - t0 - 0.4 * 0.033) < 1e-6, "blend: %g", t - t0);
    t = v3d_game_time(&g, 101, 0.1f);
    CHECK(fabs(t - t0 - 0.6 * 0.033) < 1e-6, "next tick: %g", t - t0);
    prev = t;
    double top = t0 + 1.5 * 0.033;                    /* tick 101 fully blended (t0 was at tick 100, alpha 0.5) */
    for (int cycle = 0; cycle < 5; cycle++)           /* paused: tick 101 holds, the blend cycles */
        for (int k = 0; k <= 10; k++) {
            t = v3d_game_time(&g, 101, (float)k / 10.0f);
            CHECK(t >= prev - 1e-12, "paused, cycle %d step %d: back from %g to %g", cycle, k, prev, t);
            CHECK(t <= top + 1e-9, "paused: past the tick, %g > %g", t, top);
            prev = t;
        }
    CHECK(fabs(t - top) < 1e-9, "paused: stands at the tick's end, %g (want %g)", t, top);
    t = v3d_game_time(&g, 102, 0.25f);                /* the ticks come back */
    CHECK(fabs(t - (top + 0.25 * 0.033)) < 1e-9, "resumed: %g, want %g", t, top + 0.25 * 0.033);
    memset(&g, 0, sizeof g);
    t0 = v3d_game_time(&g, 65535, 1.0f);
    t = v3d_game_time(&g, 0, 1.0f);
    CHECK(fabs(t - t0 - 0.033) < 1e-9, "wrap: %g", t - t0);
    t = v3d_game_time(&g, 500, 1.0f);                 /* a leap (a new level): one tick */
    CHECK(fabs(t - t0 - 2 * 0.033) < 1e-9, "leap: %g", t - t0);
}

int main(void) {
    test_widen(); test_hold_release(); test_toggle_mid_frame(); test_fade(); test_live(); test_appear(); test_live_fade(); test_rect_game(); test_dist(); test_pick(); test_speed(); test_game_time();
    if (fails) { fprintf(stderr, "%d failure(s)\n", fails); return 1; }
    puts("gta2_view3d_live: all passed");
    return 0;
}
