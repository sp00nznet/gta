/* gta2_view3d_cam_test.c: the chase camera of GTA2 in 3D, pure C. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_cam.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)
static int near_(float a, float b, float e) { return fabsf(a - b) < e; }
static const float PI = 3.14159265358979f;

static void project(const float v[16], const float p[16], const float w[3], float o[3]);

static void settle(v3d_cam_t *c, const v3d_target_t *t, v3d_solid_fn s, void *ctx) {
    memset(c, 0, sizeof *c);
    v3d_cam_update(c, t, 10.0, s, ctx);
    v3d_cam_update(c, t, 10.0, s, ctx);
}

static void test_behind_on_foot(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&c, &t, NULL, NULL);
    CHECK(near_(c.eye[0], 10, 0.01f) && near_(c.eye[1], 14, 0.01f) && near_(c.eye[2], 3.5f, 0.01f),
          "eye %g %g %g", c.eye[0], c.eye[1], c.eye[2]);
    CHECK(near_(c.look[0], 10, 0.01f) && near_(c.look[1], 9, 0.01f) && near_(c.look[2], 2, 0.01f),
          "look %g %g %g", c.look[0], c.look[1], c.look[2]);
}

static void test_car_speed_distance(void) {
    float want[2] = { 5, 7 }, sp[2] = { 0, 10 };
    for (int i = 0; i < 2; i++) {
        v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, sp[i], 1 };
        settle(&c, &t, NULL, NULL);
        float d = hypotf(c.eye[0] - t.x, c.eye[1] - t.y);
        CHECK(near_(d, want[i], 0.01f), "speed %g: distance %g", sp[i], d);
        CHECK(near_(c.eye[2], 4, 0.01f), "car height %g", c.eye[2]);
    }
}

static void test_jump_snaps(void) {
    v3d_cam_t c, s; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&c, &t, NULL, NULL);
    t.x = 15;
    v3d_cam_update(&c, &t, 1.0 / 120, NULL, NULL);
    settle(&s, &t, NULL, NULL);
    CHECK(near_(c.eye[0], s.eye[0], 1e-4f) && near_(c.eye[1], s.eye[1], 1e-4f) && near_(c.eye[2], s.eye[2], 1e-4f),
          "eye %g %g %g", c.eye[0], c.eye[1], c.eye[2]);
    /* a jump snaps with dt 0 as well (a respawn while the game time stands) */
    t.x = 40; CHECK(v3d_cam_update(&c, &t, 0.0, NULL, NULL) == 1, "dt 0: a jump not snapped");
    settle(&s, &t, NULL, NULL);
    CHECK(near_(c.eye[0], s.eye[0], 1e-4f) && near_(c.eye[1], s.eye[1], 1e-4f), "dt 0 jump: eye %g %g", c.eye[0], c.eye[1]);
}

/* The game stands (paused, the quit prompt: the game time does not move, dt 0):
 * the camera holds where it is, even halfway through easing, and reports no
 * snap; a small move of the target while it stands does not move it either. */
static void test_dt0_holds(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&c, &t, NULL, NULL);
    t.x = 11; t.heading = 0.5f;
    v3d_cam_update(&c, &t, 1.0 / 120, NULL, NULL);     /* easing: neither at rest nor at the old place */
    v3d_cam_t was = c;
    for (int i = 0; i < 3; i++) CHECK(v3d_cam_update(&c, &t, 0.0, NULL, NULL) == 0, "dt 0, frame %d: snapped", i);
    CHECK(!memcmp(c.eye, was.eye, sizeof c.eye) && !memcmp(c.look, was.look, sizeof c.look) && c.yaw == was.yaw,
          "dt 0 moved: eye %g %g %g (was %g %g %g), yaw %g (was %g)", c.eye[0], c.eye[1], c.eye[2], was.eye[0], was.eye[1],
          was.eye[2], c.yaw, was.yaw);
    t.x = 11.5f;
    CHECK(v3d_cam_update(&c, &t, -0.01, NULL, NULL) == 0, "dt < 0, a small move: snapped");
    CHECK(!memcmp(c.eye, was.eye, sizeof c.eye) && !memcmp(c.look, was.look, sizeof c.look), "dt < 0, a small move: moved");
    /* the time moves again: it eases on from where it held */
    v3d_cam_update(&c, &t, 1.0 / 120, NULL, NULL);
    CHECK(!near_(c.eye[0], was.eye[0], 1e-6f) && fabsf(c.eye[0] - was.eye[0]) < 0.2f, "after the hold: eye x %g (held %g)", c.eye[0], was.eye[0]);
    /* the first update snaps whatever dt is */
    memset(&c, 0, sizeof c);
    CHECK(v3d_cam_update(&c, &t, 0.0, NULL, NULL) == 1 && c.have, "first update with dt 0 not a snap");
}


static void test_smooth_small_move(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&c, &t, NULL, NULL);
    float x0 = c.eye[0], l0 = c.look[0];
    t.x = 10.1f;
    double dt = 1.0 / 120;
    v3d_cam_update(&c, &t, dt, NULL, NULL);
    float want = 0.1f * (float)(1 - exp(-dt / 0.15));
    CHECK(near_(c.eye[0] - x0, want, 1e-5f), "eye moved %g, want %g", c.eye[0] - x0, want);
    CHECK(near_(c.look[0] - l0, want, 1e-5f), "look moved %g, want %g", c.look[0] - l0, want);
}

static void test_yaw_wrap(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 6.2f, 0, 0 };
    settle(&c, &t, NULL, NULL);
    t.heading = 0.1f;
    double dt = 1.0 / 120;
    v3d_cam_update(&c, &t, dt, NULL, NULL);
    float step = (0.1f + 2 * PI - 6.2f) * (float)(1 - exp(-dt / 0.2));
    CHECK(c.yaw > 6.2f && near_(c.yaw - 6.2f, step, 1e-5f), "yaw %g, step %g, want %g", c.yaw, c.yaw - 6.2f, step);
}

static void test_framerate_independent(void) {
    v3d_cam_t a, b; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&a, &t, NULL, NULL); b = a;
    t.x = 10.5f;   /* a constant target, heading included: yaw feeds the settled place */
    v3d_cam_update(&a, &t, 1.0 / 30, NULL, NULL);
    v3d_cam_update(&b, &t, 1.0 / 60, NULL, NULL);
    v3d_cam_update(&b, &t, 1.0 / 60, NULL, NULL);
    for (int i = 0; i < 3; i++)
        CHECK(near_(a.eye[i], b.eye[i], 1e-4f) && near_(a.look[i], b.look[i], 1e-4f), "axis %d: %g vs %g", i, a.eye[i], b.eye[i]);
    CHECK(near_(a.yaw, b.yaw, 1e-4f), "yaw %g vs %g", a.yaw, b.yaw);
}

static int slab(void *ctx, float x, float y, float z) { (void)ctx; (void)x; (void)z; return y >= 12 && y <= 13; }

static void test_collision(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    settle(&c, &t, slab, NULL);
    CHECK(c.eye[1] < 12 && c.eye[1] > 11.5f, "eye y %g", c.eye[1]);
    settle(&c, &t, NULL, NULL);
    CHECK(near_(c.eye[1], 14, 0.01f), "no solid: eye y %g", c.eye[1]);
}

static int wall;
static int wall_fn(void *ctx, float x, float y, float z) { (void)ctx; (void)x; (void)z; return wall && y >= 12 && y <= 13; }

static void test_wall_appears(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    wall = 0; settle(&c, &t, wall_fn, NULL);
    CHECK(near_(c.eye[1], 14, 0.01f), "eye y %g", c.eye[1]);
    wall = 1;
    v3d_cam_update(&c, &t, 1.0 / 120, wall_fn, NULL);
    CHECK(c.eye[1] < 12, "eye y %g went past the wall", c.eye[1]);
}

/* Held with a wall come between (dt 0): the collision still runs. */
static void test_dt0_collides(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    wall = 0; settle(&c, &t, wall_fn, NULL);
    wall = 1;
    v3d_cam_update(&c, &t, 0.0, wall_fn, NULL);
    CHECK(c.eye[1] < 12, "dt 0: eye y %g past the wall", c.eye[1]);
    wall = 0;
}

/* A wall right behind the player (the fence of wil's start, Task 5's half
 * picture): everything south of y 10.05 solid, the player at y 10 facing
 * north. The eye must stay over the target (at head height at least), look
 * down, and have the target in the picture, not sit at the feet looking level. */
static int behind(void *ctx, float x, float y, float z) { (void)ctx; (void)x; (void)z; return y >= 10.05f; }

static void test_wall_right_behind(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    float V[16], P[16], o[3], tp[3] = { 10, 10, 2 };
    settle(&c, &t, behind, NULL);
    CHECK(c.eye[2] >= t.z + 1.0f - 1e-4f, "eye z %g, under the pivot (target z %g)", c.eye[2], t.z);
    CHECK(c.eye[1] < 10.05f, "eye y %g inside the wall", c.eye[1]);
    CHECK(c.look[2] < c.eye[2] - 0.5f, "not looking down: eye z %g, look z %g", c.eye[2], c.look[2]);
    v3d_cam_matrices(&c, 16.0f / 9, 60, V, P);
    project(V, P, tp, o);
    CHECK(fabsf(o[0]) <= 1 && fabsf(o[1]) <= 1 && o[2] > 0 && o[2] < 1, "target off the picture: %g %g %g", o[0], o[1], o[2]);
    /* smoothed frame by frame into the wall: the same */
    wall = 0; settle(&c, &t, wall_fn, NULL);
    for (int i = 0; i < 240; i++) v3d_cam_update(&c, &t, 1.0 / 120, behind, NULL);
    CHECK(c.eye[2] >= t.z + 1.0f - 1e-4f && c.eye[1] < 10.05f, "smoothed: eye %g %g %g", c.eye[0], c.eye[1], c.eye[2]);
    /* in a car: the same pivot */
    t.in_car = 1;
    settle(&c, &t, behind, NULL);
    CHECK(c.eye[2] >= t.z + 1.0f - 1e-4f && c.look[2] < c.eye[2] - 0.5f, "car: eye z %g look z %g", c.eye[2], c.look[2]);
}

/* The snap is reported: the first update, a jump, and not a small step. */
static void test_snap_reported(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    memset(&c, 0, sizeof c);
    CHECK(v3d_cam_update(&c, &t, 0.016, NULL, NULL) == 1, "first update not a snap");
    t.x = 10.2f;
    CHECK(v3d_cam_update(&c, &t, 0.016, NULL, NULL) == 0, "small step snapped");
    t.x = 40;   /* a respawn at the hospital */
    CHECK(v3d_cam_update(&c, &t, 0.016, NULL, NULL) == 1, "respawn not snapped");
    v3d_cam_t s; settle(&s, &t, NULL, NULL);
    CHECK(near_(c.eye[0], s.eye[0], 1e-4f) && near_(c.eye[1], s.eye[1], 1e-4f), "no swoop: eye %g %g, settled %g %g",
          c.eye[0], c.eye[1], s.eye[0], s.eye[1]);
}

/* The game's way for an Ang16 a: (sin a, +cos a), y south. Its polar step
 * sub_0041E210 makes (r sin a, r cos a) from the tables of sin and cos of
 * i * 2pi/1440 (0x5D3938, 0x5D6718); the tick logs agree (work/camfix): a walk
 * at 720 goes north, at 372 east, and the car at 0 drives south. */
static void game_way(int a, float f[2]) {
    float r = (float)a * 2 * PI / 1440;
    f[0] = sinf(r); f[1] = cosf(r);
}

static void test_ang16(void) {
    CHECK(near_(v3d_heading_of_ang16(0), PI, 1e-5f), "0, south: %g", v3d_heading_of_ang16(0));
    CHECK(near_(v3d_heading_of_ang16(360), PI / 2, 1e-5f), "360, east: %g", v3d_heading_of_ang16(360));
    CHECK(v3d_heading_of_ang16(720) == 0, "720, north: %g", v3d_heading_of_ang16(720));
    CHECK(near_(v3d_heading_of_ang16(1080), 3 * PI / 2, 1e-5f), "1080, west: %g", v3d_heading_of_ang16(1080));
    CHECK(near_(v3d_heading_of_ang16(1440), PI, 1e-5f), "1440, a turn: %g", v3d_heading_of_ang16(1440));
    for (int a = 0; a < 2 * 1440; a += 5) {             /* every 5, past a turn */
        float h = v3d_heading_of_ang16((uint16_t)a), f[2];
        game_way(a, f);
        CHECK(h >= 0 && h < 2 * PI, "Ang16 %d: heading %g out of [0, 2pi)", a, h);
        CHECK(near_(sinf(h), f[0], 1e-4f) && near_(-cosf(h), f[1], 1e-4f), "Ang16 %d: heading %g faces %g %g, the game %g %g",
              a, h, sinf(h), -cosf(h), f[0], f[1]);
    }
    /* a turn to the right (the walk's right*8: Ang16 720 down to 372) turns the heading clockwise, up */
    CHECK(remainderf(v3d_heading_of_ang16(700) - v3d_heading_of_ang16(720), 2 * PI) > 0, "right turn not clockwise");
}

/* The eye trails the target on every heading the game gives: for Ang16 a, on
 * foot and in a car, the settled eye is behind the target along the game's way
 * (sin a, cos a), not beside it, and the look point ahead; and walking that
 * way frame by frame, eased, it stays behind. */
static void test_behind_every_ang16(void) {
    for (int car = 0; car < 2; car++) {
        for (int a = 0; a < 1440; a += 45) {
            v3d_cam_t c; v3d_target_t t = { 10, 10, 2, v3d_heading_of_ang16((uint16_t)a), car ? 5.0f : 0, car };
            float f[2];
            game_way(a, f);
            settle(&c, &t, NULL, NULL);
            float ex = c.eye[0] - t.x, ey = c.eye[1] - t.y;
            float along = ex * f[0] + ey * f[1], side = -ex * f[1] + ey * f[0];
            float ahead = (c.look[0] - t.x) * f[0] + (c.look[1] - t.y) * f[1];
            CHECK(along < -3.9f && fabsf(side) < 1e-3f && ahead > 0.9f, "%s, Ang16 %d: eye %g along the way, %g aside; look %g ahead",
                  car ? "car" : "on foot", a, along, side, ahead);
        }
    }
    for (int a = 0; a < 1440; a += 360) {               /* south, east, north, west */
        v3d_cam_t c; v3d_target_t t = { 10, 10, 2, v3d_heading_of_ang16((uint16_t)a), 0, 0 };
        float f[2];
        game_way(a, f);
        settle(&c, &t, NULL, NULL);
        for (int i = 0; i < 120; i++) {                 /* 4 s at a tick's step, 1/16 block, as the walk logs */
            t.x += f[0] / 16, t.y += f[1] / 16;
            v3d_cam_update(&c, &t, 1.0 / 30, NULL, NULL);
            float along = (c.eye[0] - t.x) * f[0] + (c.eye[1] - t.y) * f[1];
            if (!(along < -3.5f)) { CHECK(0, "walking at Ang16 %d, frame %d: eye %g along the way", a, i, along); break; }
        }
    }
}

/* clip-space (x/w, y/w, z/w) of a world point */
static void project(const float v[16], const float p[16], const float w[3], float o[3]) {
    float a[4] = { w[0], w[1], w[2], 1 }, e[4], q[4];
    for (int r = 0; r < 4; r++) e[r] = v[r] * a[0] + v[4 + r] * a[1] + v[8 + r] * a[2] + v[12 + r] * a[3];
    for (int r = 0; r < 4; r++) q[r] = p[r] * e[0] + p[4 + r] * e[1] + p[8 + r] * e[2] + p[12 + r] * e[3];
    o[0] = q[0] / q[3]; o[1] = q[1] / q[3]; o[2] = q[2] / q[3];
}

static void test_matrices(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0.7f, 0, 0 };
    float V[16], P[16], o[3];
    settle(&c, &t, NULL, NULL);
    v3d_cam_matrices(&c, 16.0f / 9, 60, V, P);
    project(V, P, c.look, o);
    CHECK(near_(o[0], 0, 1e-4f) && near_(o[1], 0, 1e-4f) && o[2] > 0 && o[2] < 1, "look -> %g %g %g", o[0], o[1], o[2]);
}

/* Nothing mirrored: on each of the game's four ways (Ang16 0 south, 360 east,
 * 720 north, 1080 west) the ground to the right of the travel (the way turned
 * clockwise seen from above, y south: (-fy, fx)) is right in the picture, the
 * left left, and up up. The way is the game's, not the camera's own heading:
 * with Ang16 0 taken as north this fails on north-south travel. */
static void test_no_mirror(void) {
    static const char *name[4] = { "south", "east", "north", "west" };
    float V[16], P[16], o[3], p[3];
    for (int k = 0; k < 4; k++) {
        v3d_cam_t c; v3d_target_t t = { 10, 10, 2, v3d_heading_of_ang16((uint16_t)(k * 360)), 0, 0 };
        float f[2];
        game_way(k * 360, f);
        settle(&c, &t, NULL, NULL);
        v3d_cam_matrices(&c, 1.5f, 60, V, P);
        for (int s = -1; s <= 1; s += 2) {
            p[0] = c.look[0] - s * f[1]; p[1] = c.look[1] + s * f[0]; p[2] = c.look[2];
            project(V, P, p, o);
            CHECK(s * o[0] > 0, "travelling %s: the %s-hand point at x %g", name[k], s > 0 ? "right" : "left", o[0]);
        }
        p[0] = c.look[0] + f[0]; p[1] = c.look[1] + f[1]; p[2] = c.look[2];   /* ahead: further off, up the picture */
        project(V, P, p, o);
        CHECK(o[1] > 0 && o[2] > 0 && o[2] < 1, "travelling %s: the point ahead at y %g z %g", name[k], o[1], o[2]);
        p[0] = c.look[0]; p[1] = c.look[1]; p[2] = c.look[2] + 1;
        project(V, P, p, o);
        CHECK(o[1] > 0, "travelling %s: point above y %g", name[k], o[1]);
    }
}

/* ---- GTA III's camera ---- */
static const float UNIT = 2 * 3.14159265358979f / 1440;   /* one Ang16 step */
static const float PITCH15 = 15.0f * 3.14159265358979f / 180;

static void gsettle(v3d_cam_t *c, const v3d_target_t *t, const v3d_cam_in_t *in, v3d_solid_fn s, void *ctx) {
    memset(c, 0, sizeof *c);
    v3d_cam_in_t hold = *in;   /* the second update keeps the distance and the look, and no one-shot input */
    hold.d_yaw = hold.d_pitch = 0; hold.centre = hold.set_yaw = 0;
    v3d_cam_update_gta3(c, t, in, 10.0, s, ctx);
    v3d_cam_update_gta3(c, t, &hold, 10.0, s, ctx);
}

static void test_ang16_inverse(void) {
    for (int a = 0; a < 1440; a++) {
        float h = v3d_heading_of_ang16((uint16_t)a);
        CHECK(v3d_ang16_of_heading(h) == a, "Ang16 %d: back %d", a, v3d_ang16_of_heading(h));
        CHECK(v3d_ang16_of_heading(h + 2 * PI) == a && v3d_ang16_of_heading(h - 2 * PI) == a && v3d_ang16_of_heading(h + 6 * PI) == a,
              "Ang16 %d: not periodic", a);
        CHECK(v3d_ang16_of_heading(h + 0.25f * UNIT) == a && v3d_ang16_of_heading(h - 0.25f * UNIT) == a, "Ang16 %d: a quarter off", a);
        CHECK(v3d_ang16_of_heading(h + 0.75f * UNIT) == (a + 1439) % 1440 && v3d_ang16_of_heading(h - 0.75f * UNIT) == (a + 1) % 1440,
              "Ang16 %d: three quarters off", a);
    }
}

static void test_gta3_tether_distance(void) {
    static const float want[3] = { 1.2f, 2, 4 };
    for (int d = 0; d < 3; d++) {
        v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
        v3d_cam_in_t in = { 0 }; in.dist = d;
        gsettle(&c, &t, &in, NULL, NULL);
        CHECK(near_(c.eye[0], 10, 1e-3f) && near_(c.eye[1], 10 + want[d], 1e-3f), "dist %d: eye %g %g", d, c.eye[0], c.eye[1]);
        t.y = 7.5f;   /* 2.5 blocks away from the eye's side: the rope pulls it along the line */
        v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
        CHECK(near_(c.eye[0], 10, 1e-3f) && near_(c.eye[1], 7.5f + want[d], 1e-3f), "dist %d, away: eye %g %g", d, c.eye[0], c.eye[1]);
        t.y = 8.5f;   /* 1 block toward the eye: it backs off to D */
        v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
        CHECK(near_(hypotf(c.eye[0] - t.x, c.eye[1] - t.y), want[d], 1e-3f) && near_(c.eye[1], 8.5f + want[d], 1e-3f),
              "dist %d, toward: eye %g %g", d, c.eye[0], c.eye[1]);
    }
}

static void test_gta3_tether_no_chase(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    float y0 = c.yaw;
    t.heading = PI;   /* turns round in place */
    for (int i = 0; i < 120; i++) v3d_cam_update_gta3(&c, &t, &in, 1.0 / 60, NULL, NULL);
    CHECK(near_(c.yaw, y0, 1e-4f), "yaw %g, was %g", c.yaw, y0);
}

static void test_gta3_orbit_and_pitch(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }, none = { 0 }; in.dist = none.dist = 1;
    gsettle(&c, &t, &none, NULL, NULL);
    in.d_yaw = PI / 2;
    v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
    CHECK(near_(c.yaw, PI / 2, 1e-4f), "yaw %g after a quarter turn right", c.yaw);
    CHECK(c.eye[0] < t.x - 1.9f && near_(c.eye[1], t.y, 1e-3f), "eye %g %g: not west of the target, looking east", c.eye[0], c.eye[1]);
    float pivz = t.z + 0.4f;
    in = none; in.d_pitch = 0.1f;
    for (int i = 0; i < 3; i++) v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
    CHECK(near_(c.pitch, PITCH15 + 0.3f, 1e-5f), "pitch %g", c.pitch);
    in.d_pitch = 5;
    v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
    CHECK(near_(c.pitch, PI / 3, 1e-5f) && near_(c.eye[2], pivz + 2 * tanf(PI / 3), 1e-3f), "pitch %g, eye z %g", c.pitch, c.eye[2]);
    in.d_pitch = -5;
    v3d_cam_update_gta3(&c, &t, &in, 10.0, NULL, NULL);
    CHECK(c.pitch == 0 && near_(c.eye[2], pivz, 1e-4f) && c.eye[2] >= pivz - 1e-5f, "pitch %g, eye z %g (pivot %g)", c.pitch, c.eye[2], pivz);
}

static void test_gta3_car_spring_back(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 1 };
    v3d_cam_in_t in = { 0 }, none = { 0 }; in.dist = none.dist = 1;
    gsettle(&c, &t, &none, NULL, NULL);
    in.d_yaw = 0.5f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, 0.5f, 1e-6f) && c.idle == 0, "orbit %g idle %g", c.orbit, c.idle);
    for (int i = 0; i < 180; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, 0.5f, 2e-3f), "idle 1.5 s: orbit %g", c.orbit);
    for (int i = 0; i < 30; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, 0.25f, 2e-3f), "idle 1.75 s: orbit %g", c.orbit);
    for (int i = 0; i < 30; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, 0, 2e-3f), "idle 2.0 s: orbit %g", c.orbit);
    /* a turn at 1.6 s: holding again */
    gsettle(&c, &t, &none, NULL, NULL);
    in.d_yaw = 0.5f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    for (int i = 0; i < 192; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
    float o = c.orbit;
    CHECK(o < 0.5f && o > 0.3f, "falling at 1.6 s: orbit %g", o);
    in.d_yaw = 0.1f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, o + 0.1f, 1e-5f) && c.idle == 0, "orbit %g, want %g", c.orbit, o + 0.1f);
    for (int i = 0; i < 100; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, o + 0.1f, 1e-5f), "not holding: orbit %g, want %g", c.orbit, o + 0.1f);
}

static void test_gta3_car_look(void) {
    static const float want[4][2] = { { 0, -1 }, { -1, 0 }, { 1, 0 }, { 0, 1 } };   /* none, left, right, behind */
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 1 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    for (int pass = 0; pass < 2; pass++)
        for (int k = pass ? 3 : 1; pass ? k >= 0 : k < 4; k += pass ? -1 : 1) {
            in.look = k;
            v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
            CHECK(near_(c.look[0] - t.x, want[k][0], 1e-4f) && near_(c.look[1] - t.y, want[k][1], 1e-4f),
                  "look %d: forward %g %g", k, c.look[0] - t.x, c.look[1] - t.y);
        }
    CHECK(near_(c.look[1] - t.y, -1, 1e-4f), "released: not north again");
}

static void test_gta3_distance_steps(void) {
    static const float sp[4] = { 0, 10, 0, 10 }, want[4] = { 3, 3, 9, 9 };
    for (int d = 0; d < 3; d += 2)
        for (int i = 0; i < 2; i++) {
            v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, sp[i], 1 };
            v3d_cam_in_t in = { 0 }; in.dist = d;
            gsettle(&c, &t, &in, NULL, NULL);
            float h = hypotf(c.eye[0] - t.x, c.eye[1] - t.y);
            CHECK(near_(h, want[d == 0 ? 0 : 2], 1e-3f), "dist %d speed %g: %g", d, sp[i], h);
        }
    static const float mid[2] = { 5, 7 };
    for (int i = 0; i < 2; i++) {
        v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, i ? 10.0f : 0.0f, 1 };
        v3d_cam_in_t in = { 0 }; in.dist = 1;
        gsettle(&c, &t, &in, NULL, NULL);
        CHECK(near_(hypotf(c.eye[0] - t.x, c.eye[1] - t.y), mid[i], 1e-3f), "middle, speed %d: %g", i, hypotf(c.eye[0] - t.x, c.eye[1] - t.y));
    }
}

static void test_gta3_centre_and_set_yaw(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    t.heading = PI / 2;   /* east */
    in.centre = 1;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.eye[0], 8, 1e-3f) && near_(c.eye[1], 10, 1e-3f), "centre: eye %g %g", c.eye[0], c.eye[1]);
    in.centre = 0; in.set_yaw = 1; in.yaw = 1.0f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.yaw, 1.0f, 1e-4f), "set_yaw: yaw %g", c.yaw);
    CHECK(near_(c.eye[0], 10 - 2 * sinf(1.0f), 1e-3f) && near_(c.eye[1], 10 + 2 * cosf(1.0f), 1e-3f), "set_yaw: eye %g %g", c.eye[0], c.eye[1]);
}

static void test_gta3_snap_resets(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 1 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    in.d_yaw = 1.0f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    CHECK(near_(c.orbit, 1.0f, 1e-6f), "orbit %g", c.orbit);
    in.d_yaw = 0; t.x = 15;
    CHECK(v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL) == 1, "a 5-block jump not a snap");
    CHECK(c.orbit == 0, "orbit %g after the snap", c.orbit);
    CHECK(near_(c.eye[0], 15, 1e-3f) && near_(c.eye[1], 15, 1e-3f), "eye %g %g, not behind the heading", c.eye[0], c.eye[1]);
}

static void test_gta3_dt0_holds(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    in.d_yaw = 1; in.d_pitch = 0.3f; in.centre = 1; in.set_yaw = 1; in.yaw = 2;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);   /* easing, not at rest */
    v3d_cam_t was = c;
    CHECK(v3d_cam_update_gta3(&c, &t, &in, 0.0, NULL, NULL) == 0, "dt 0 snapped");
    CHECK(!memcmp(&c, &was, sizeof c), "dt 0 changed the camera");
    CHECK(v3d_cam_update_gta3(&c, &t, &in, -0.01, NULL, NULL) == 0 && !memcmp(&c, &was, sizeof c), "dt < 0 changed the camera");
}

static void test_gta3_switch_back(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0.8f, 0, 1 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, NULL, NULL);
    in.d_yaw = 1.0f;
    v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
    in.d_yaw = 0;
    CHECK(c.orbit > 0.9f, "orbit %g", c.orbit);
    c.gta3 = 0;   /* the caller uses today's update */
    CHECK(v3d_cam_update(&c, &t, 1.0 / 120, NULL, NULL) == 0, "today's update snapped");
    float y0 = c.yaw;
    CHECK(v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL) == 0, "back to GTA III snapped");
    CHECK(c.orbit == 0 && c.gta3 == 1, "orbit %g gta3 %d", c.orbit, c.gta3);
    CHECK(fabsf(c.base - y0) <= fabsf(t.heading - y0) * 0.05f + 1e-5f, "base %g, today's yaw %g", c.base, y0);
}

static int alley(void *ctx, float x, float y, float z) { (void)ctx; (void)z; return x <= 9.5f || x >= 10.5f || y >= 11.2f; }

static void test_gta3_alley(void) {
    static const float pit[3] = { 0, 15.0f * 3.14159265358979f / 180, 60.0f * 3.14159265358979f / 180 };
    for (int car = 0; car < 2; car++)
        for (int d = 0; d < 3; d++)
            for (int p = 0; p < 3; p++) {
                v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, car };
                v3d_cam_in_t in = { 0 }; in.dist = d; in.d_pitch = pit[p] - PITCH15;
                gsettle(&c, &t, &in, alley, NULL);
                float pz = t.z + (car ? 1.0f : 0.4f);
                CHECK(c.eye[0] > 9.5f && c.eye[0] < 10.5f && c.eye[1] < 11.2f && c.eye[2] >= pz - 1e-4f,
                      "car %d dist %d pitch %d: eye %g %g %g", car, d, p, c.eye[0], c.eye[1], c.eye[2]);
            }
}

static int ceiling(void *ctx, float x, float y, float z) { (void)ctx; (void)x; (void)y; return z > 2.3f; }

static void test_gta3_low_ceiling(void) {
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, ceiling, NULL);
    CHECK(c.eye[2] <= 2.3f && c.eye[2] >= 2.0f - 1e-4f, "on foot: eye z %g inside the ceiling", c.eye[2]);
    in.d_pitch = -5;
    gsettle(&c, &t, &in, ceiling, NULL);
    CHECK(near_(c.eye[2], 2.0f, 1e-3f), "pitch 0: eye z %g, the pivot should have dropped to the target (2.0)", c.eye[2]);
    t.in_car = 1;
    gsettle(&c, &t, &in, ceiling, NULL);
    CHECK(c.eye[2] <= 2.3f && c.eye[2] >= 2.0f - 1e-4f, "car: eye z %g", c.eye[2]);
}

static void test_gta3_no_mirror_orbit(void) {
    for (int car = 0; car < 2; car++)
        for (int k = 0; k < 8; k++) {
            v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, car };
            v3d_cam_in_t in = { 0 }, none = { 0 }; in.dist = none.dist = 1;
            memset(&c, 0, sizeof c);
            v3d_cam_update_gta3(&c, &t, &none, 10.0, NULL, NULL);   /* the snap */
            in.d_yaw = k * PI / 4;
            v3d_cam_update_gta3(&c, &t, &in, 1.0 / 120, NULL, NULL);
            for (int i = 0; i < 120; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
            float V[16], P[16], o[3], p[3];
            v3d_cam_matrices(&c, 1.5f, 60, V, P);
            float fx = sinf(c.yaw), fy = -cosf(c.yaw);
            p[0] = c.look[0] - fy; p[1] = c.look[1] + fx; p[2] = c.look[2];   /* to the view's right */
            project(V, P, p, o);
            CHECK(o[0] > 0, "car %d orbit %d x 45: the right-hand point at x %g", car, k, o[0]);
            p[0] = c.look[0] + fx; p[1] = c.look[1] + fy; p[2] = c.look[2];   /* ahead */
            project(V, P, p, o);
            CHECK(o[1] > 0 && o[2] > 0 && o[2] < 1, "car %d orbit %d x 45: the point ahead at y %g", car, k, o[1]);
            if (car) {
                for (int i = 0; i < 360; i++) v3d_cam_update_gta3(&c, &t, &none, 1.0 / 120, NULL, NULL);
                float along = c.eye[1] - t.y;   /* the car heads north: behind is +y */
                CHECK(along > 2.9f && near_(c.eye[0], t.x, 1e-3f), "orbit %d x 45: after the spring-back the eye is %g behind, x %g", k, along, c.eye[0]);
            }
        }
}

static void test_gta3_framerate_independent(void) {
    for (int car = 0; car < 2; car++) {
        v3d_cam_t a, b; v3d_target_t t = { 10, 10, 2, 0, 0, car };
        v3d_cam_in_t in = { 0 }; in.dist = 1;
        gsettle(&a, &t, &in, NULL, NULL); b = a;
        t.x = 10.5f; if (!car) t.heading = 0.4f;   /* a car's heading feeds the settled place through its own easing */
        v3d_cam_update_gta3(&a, &t, &in, 1.0 / 30, NULL, NULL);
        v3d_cam_update_gta3(&b, &t, &in, 1.0 / 60, NULL, NULL);
        v3d_cam_update_gta3(&b, &t, &in, 1.0 / 60, NULL, NULL);
        for (int i = 0; i < 3; i++)
            CHECK(near_(a.eye[i], b.eye[i], 1e-4f) && near_(a.look[i], b.look[i], 1e-4f), "car %d axis %d: %g vs %g", car, i, a.eye[i], b.eye[i]);
        CHECK(near_(a.yaw, b.yaw, 1e-4f), "car %d yaw %g vs %g", car, a.yaw, b.yaw);
    }
}

static void test_gta3_wall_and_sideways_no_spin(void) {
    /* Walking away from a wall right behind the ped: collide clamps eye to piv
     * while smoothed look lags behind piv, so c->look - c->eye points south;
     * c->yaw must stay 0 (north), never flipping 180 deg. */
    v3d_cam_t c; v3d_target_t t = { 10, 10, 2, 0, 0, 0 };
    v3d_cam_in_t in = { 0 }; in.dist = 1;
    gsettle(&c, &t, &in, behind, NULL);
    for (int i = 0; i < 60; i++) {
        t.y -= 1.0f / 16.0f;
        v3d_cam_update_gta3(&c, &t, &in, 1.0 / 30, behind, NULL);
        CHECK(near_(c.yaw, 0, 1e-4f) && near_(c.base, 0, 1e-4f), "wall behind step %d: yaw %g base %g", i, c.yaw, c.base);
    }
    /* Walking sideways on foot: the tether turns the camera by the rope, a little a step, and the yaw the
     * controls walk by is the rope's own, never the lagging look - eye's (no 180-degree flip). */
    t = (v3d_target_t){ 10, 10, 2, 3 * PI / 2, 0, 0 };
    in.set_yaw = 1; in.yaw = 0;
    gsettle(&c, &t, &in, NULL, NULL);
    in.set_yaw = 0;
    float last = c.yaw;
    for (int i = 0; i < 120; i++) {
        t.x -= 1.0f / 16.0f;
        v3d_cam_update_gta3(&c, &t, &in, 1.0 / 30, NULL, NULL);
        float step = fabsf(remainderf(c.yaw - last, 2 * PI));
        CHECK(near_(c.yaw, c.base, 1e-4f) && step < 0.1f, "sideways step %d: yaw %g base %g, turned %g", i, c.yaw, c.base, step);
        last = c.yaw;
    }
    CHECK(remainderf(c.yaw, 2 * PI) < -0.5f, "the rope turned the camera toward the walk (west): yaw %g", c.yaw);
}

int main(void) {
    test_behind_on_foot(); test_car_speed_distance(); test_jump_snaps(); test_smooth_small_move(); test_yaw_wrap(); test_framerate_independent(); test_wall_appears();
    test_collision(); test_ang16(); test_behind_every_ang16(); test_matrices(); test_no_mirror(); test_wall_right_behind(); test_snap_reported();
    test_dt0_holds(); test_dt0_collides();
    test_ang16_inverse(); test_gta3_tether_distance(); test_gta3_tether_no_chase(); test_gta3_orbit_and_pitch(); test_gta3_car_spring_back();
    test_gta3_car_look(); test_gta3_distance_steps(); test_gta3_centre_and_set_yaw(); test_gta3_snap_resets(); test_gta3_dt0_holds();
    test_gta3_switch_back(); test_gta3_alley(); test_gta3_low_ceiling(); test_gta3_no_mirror_orbit(); test_gta3_framerate_independent();
    test_gta3_wall_and_sideways_no_spin();
    if (fails) { fprintf(stderr, "%d failure(s)\n", fails); return 1; }
    puts("gta2_view3d_cam: all passed");
    return 0;
}
