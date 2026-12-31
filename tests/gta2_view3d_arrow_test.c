/* gta2_view3d_arrow_test.c: the mission arrows of GTA2 in 3D, pure C. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_arrow.h"
#include "gta2_view3d_cam.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)
static int near_(float a, float b, float e) { return fabsf(a - b) < e; }

static void test_lift(void) {
    CHECK(near_(v3d_arrow_lift(0.0), 1.2f, 1e-5f), "t 0: %g", v3d_arrow_lift(0.0));
    CHECK(near_(v3d_arrow_lift(0.25), 1.3f, 1e-5f), "t 0.25 (the top): %g", v3d_arrow_lift(0.25));
    CHECK(near_(v3d_arrow_lift(0.75), 1.1f, 1e-5f), "t 0.75 (the bottom): %g", v3d_arrow_lift(0.75));
    CHECK(near_(v3d_arrow_lift(1.0), 1.2f, 1e-5f), "t 1 (a period at 1 Hz): %g", v3d_arrow_lift(1.0));
}

/* A camera 5 blocks south of (10, 10) and 3 up, looking north at it, 16:9. */
static void camera(float vp[16]) {
    v3d_cam_t c;
    memset(&c, 0, sizeof c);
    c.eye[0] = 10, c.eye[1] = 15, c.eye[2] = 5, c.look[0] = 10, c.look[1] = 10, c.look[2] = 2, c.have = 1;
    float v[16], p[16];
    v3d_cam_matrices(&c, 16.0f / 9.0f, 60.0f, v, p);
    for (int col = 0; col < 4; col++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += p[k * 4 + row] * v[col * 4 + k];
            vp[col * 4 + row] = s;
        }
}

static void test_in_view(void) {
    float vp[16], clip[4];
    camera(vp);
    float ahead[3] = { 10, 10, 2 }, behind[3] = { 10, 25, 2 }, east[3] = { 40, 10, 2 }, west[3] = { -20, 10, 2 };
    CHECK(v3d_arrow_in_view(vp, ahead, clip), "the point looked at is in view (clip %g %g %g)", clip[0], clip[1], clip[3]);
    CHECK(!v3d_arrow_in_view(vp, behind, clip), "behind the camera is out of view");
    CHECK(clip[3] < 0, "behind the camera: w %g", clip[3]);
    CHECK(!v3d_arrow_in_view(vp, east, clip), "30 blocks east, 5 north is out of view (clip x/w %g)", clip[0] / clip[3]);
    CHECK(clip[0] > 0, "east is to the right");
    CHECK(!v3d_arrow_in_view(vp, west, clip), "west is out of view");
    CHECK(clip[0] < 0, "west is to the left");
}

static void test_edge(void) {
    float vp[16], clip[4], dir[2], at[2];
    const float W = 1920, H = 1080, Y[4] = { 1, 0.8f, 0, 1 };
    v3d_svert_t o[V3D_EDGE_VERTS];
    camera(vp);
    float east[3] = { 40, 10, 2 }, behind[3] = { 10, 25, 2 }, behind_left[3] = { 0, 25, 2 };
    v3d_arrow_in_view(vp, east, clip);
    int n = v3d_arrow_edge(o, clip, W, H, Y, dir, at);
    CHECK(n == V3D_EDGE_VERTS, "edge vertices %d", n);
    CHECK(dir[0] > 0.9f, "east: the arrow points right (dir %g %g)", dir[0], dir[1]);
    float mx = 1 - 2 * V3D_EDGE_MARGIN * H / W, my = 1 - 2 * V3D_EDGE_MARGIN;
    CHECK(near_(at[0], mx, 1e-4f), "east: on the right edge's line (x %g, want %g)", at[0], mx);
    CHECK(fabsf(at[1]) <= my + 1e-4f, "east: inside the margin (y %g)", at[1]);
    /* its outline first, dark and bigger; then the fill, in the colour; the tip ahead of the middle */
    CHECK(o[0].col[0] == 0 && o[0].col[3] > 0 && o[3].col[0] == 1 && o[3].col[1] == 0.8f, "outline then fill");
    for (int i = 0; i < 6; i++) CHECK(o[i].p[2] == 0 && o[i].info == V3D_SPR_FLAT, "vertex %d in clip space at z 0, flat", i);
    CHECK(o[3].p[0] > at[0] && o[4].p[0] < at[0] && o[5].p[0] < at[0], "the tip right of the middle, the base left of it");
    float out = (o[0].p[0] - at[0]) / (o[3].p[0] - at[0]);
    CHECK(near_(out, 1.3f, 1e-3f), "the outline 1.3 times the fill (%g)", out);
    v3d_arrow_in_view(vp, behind, clip);
    v3d_arrow_edge(o, clip, W, H, Y, dir, at);
    CHECK(dir[1] < -0.9f, "straight behind: the arrow points down (dir %g %g)", dir[0], dir[1]);
    CHECK(near_(at[1], -my, 1e-4f), "straight behind: on the bottom edge's line (y %g)", at[1]);
    v3d_arrow_in_view(vp, behind_left, clip);
    v3d_arrow_edge(o, clip, W, H, Y, dir, at);
    CHECK(dir[0] < 0 && dir[1] < 0, "behind and to the left: down and left (dir %g %g)", dir[0], dir[1]);
    float zero[4] = { 0, 0, 0, 0 };
    v3d_arrow_edge(o, zero, W, H, Y, dir, at);
    CHECK(dir[0] == 0 && dir[1] == -1, "no direction at all: down");
}

static void test_3d(void) {
    v3d_svert_t o[V3D_ARROW_VERTS];
    const float tip[3] = { 10, 20, 3.2f }, right[2] = { 1, 0 }, Y[4] = { 1, 0.8f, 0, 1 }, B[4] = { 0.5f, 0.4f, 0, 1 };
    int n = v3d_arrow_3d(o, tip, 2.0f, right, Y, B);
    CHECK(n == V3D_ARROW_VERTS, "3D arrow vertices %d", n);
    float zmin = 1e9f, zmax = -1e9f, rmax = 0;
    int at_tip = 0;
    for (int i = 0; i < n; i++) {
        zmin = fminf(zmin, o[i].p[2]), zmax = fmaxf(zmax, o[i].p[2]);
        rmax = fmaxf(rmax, hypotf(o[i].p[0] - tip[0], o[i].p[1] - tip[1]));
        at_tip += o[i].p[0] == tip[0] && o[i].p[1] == tip[1] && o[i].p[2] == tip[2];
        CHECK(o[i].info == V3D_SPR_FLAT && o[i].col[3] == 1, "vertex %d flat, opaque", i);
        float want = i < 18 ? 1.0f : 0.5f;          /* the head's 18 vertices in its colour, the shaft's in the body's */
        CHECK(o[i].col[0] <= want && o[i].col[0] >= 0.5f * want && near_(o[i].col[1], o[i].col[0] * 0.8f, 1e-5f) && o[i].col[2] == 0,
              "vertex %d shaded from its part's colour (%g)", i, o[i].col[0]);
    }
    CHECK(near_(zmin, 3.2f, 1e-5f), "the tip is the lowest point (%g)", zmin);
    CHECK(at_tip == 4, "the head's four sides meet at the tip (%d vertices there)", at_tip);
    CHECK(near_(zmax, 3.2f + 0.9f * 2.0f, 1e-4f), "the shaft's top 0.9 x scale over the tip (%g)", zmax);
    CHECK(near_(rmax, 0.3f * 2.0f * sqrtf(2.0f), 1e-4f), "the head's half width 0.3 x scale (corner %g)", rmax);
    /* the side towards the camera (+q: the right turned a quarter, here +y, south) is lighter than the one away */
    CHECK(o[0].p[1] > tip[1] - 1e-5f && o[0].col[0] > o[6].col[0], "the near side lighter (%g against %g)", o[0].col[0], o[6].col[0]);
}

static void test_flash(void) {
    int want[7] = { 1, 1, 1, 0, 0, 0, 1 };
    for (uint32_t i = 0; i < 7; i++) CHECK(v3d_arrow_flash_on(i) == want[i], "counter %u", i);
    CHECK(v3d_arrow_flash_on(0xFFFFFFFFu) == (0xFFFFFFFFu % 6 < 3), "the counter's wrap");
}

static void test_dominant(void) {
    /* 4 x 4: 10 yellow-ish (two shades in one bucket), 3 red, 2 near black, 1 cut by the key; 2 rows of padding in the stride */
    uint32_t img[4 * 6];
    uint8_t key[4 * 6];
    memset(img, 0, sizeof img), memset(key, 0, sizeof key);
    for (int i = 0; i < 16; i++) {
        int x = i % 4, y = i / 4, at = y * 6 + x;
        img[at] = i < 5 ? 0xFFF8D000u : i < 10 ? 0xFFFAD208u : i < 13 ? 0xFFE02020u : i < 15 ? 0xFF101010u : 0xFF00FF00u;
        key[at] = i == 15;
    }
    float rgb[3] = { -1, -1, -1 };
    int n = v3d_arrow_dominant(img, key, 6, 0, 0, 4, 4, rgb);
    CHECK(n == 10, "the yellow bucket holds 10 (%d)", n);
    CHECK(near_(rgb[0], (0xF8 + 0xFA) / 2.0f / 255, 1e-4f) && near_(rgb[1], (0xD0 + 0xD2) / 2.0f / 255, 1e-4f) &&
          near_(rgb[2], 4.0f / 255, 1e-4f), "its mean %g %g %g", rgb[0], rgb[1], rgb[2]);
    n = v3d_arrow_dominant(img, key, 6, 0, 3, 2, 1, rgb);   /* the last row's 2 left texels: red, black */
    CHECK(n == 1 && near_(rgb[0], 0xE0 / 255.0f, 1e-4f), "a sub-rectangle: the red (%d, %g)", n, rgb[0]);
    float keep[3] = { 7, 7, 7 };
    n = v3d_arrow_dominant(img, key, 6, 2, 3, 2, 1, keep);  /* black and cut */
    CHECK(n == 0 && keep[0] == 7, "nothing shows: 0, the colour untouched");
    for (int i = 0; i < 24; i++) img[i] &= 0x7FFFFFFFu;  /* under half alpha */
    CHECK(v3d_arrow_dominant(img, NULL, 6, 0, 0, 4, 4, keep) == 0, "under half alpha shows nothing");
}

static void test_bright(void) {
    float o[3], navy[3] = { 0x11 / 255.0f, 0x11 / 255.0f, 0x55 / 255.0f }, black[3] = { 0, 0, 0 };
    v3d_arrow_bright(navy, o);
    CHECK(near_(o[0], 0.2f, 1e-5f) && near_(o[1], 0.2f, 1e-5f) && o[2] == 1, "navy 111155 to 3333FF (%g %g %g)", o[0], o[1], o[2]);
    v3d_arrow_bright(black, o);
    CHECK(o[0] == 0 && o[1] == 0 && o[2] == 0, "black stays black");
    CHECK(v3d_arrow_key(3, 4) == 0x40003u && v3d_arrow_key(3, 1) != v3d_arrow_key(3, 4) && v3d_arrow_key(0x10003u, 4) == 0x40003u,
          "key: the frame's word and the colour");
}

static void test_colour(void) {
    v3d_arrow_cols_t c;
    memset(&c, 0, sizeof c);
    float body[4] = { 9, 9, 9, 9 }, head[4] = { 9, 9, 9, 9 };
    uint32_t k4 = v3d_arrow_key(2, 4), k1 = v3d_arrow_key(2, 1), k5 = v3d_arrow_key(2, 5);
    CHECK(v3d_arrow_colour(&c, 4, k4, 0, 0, body, head) == V3D_ARROW_COL_NONE && body[0] == 9 && head[0] == 9, "unseen: none, untouched");
    c.base[0] = (v3d_arrow_seen_t){ { 0, 0.6f, 0 }, 1, k4 };
    CHECK(v3d_arrow_colour(&c, 4, k4, 0, 0, body, head) == V3D_ARROW_COL_GAME && body[1] == 1 && body[0] == 0 && head[1] == 1 &&
          body[3] == 1, "code 4: the base's, brightened, head and body");
    CHECK(v3d_arrow_colour(&c, 4, v3d_arrow_key(3, 4), 0, 0, body, head) == V3D_ARROW_COL_NONE, "another frame: not this arrow's sprite");
    CHECK(v3d_arrow_colour(&c, 1, k1, 0, 0, body, head) == V3D_ARROW_COL_NONE, "code 1 under the code 4 key: unseen");
    c.base[0].key = k1;
    CHECK(v3d_arrow_colour(&c, 1, k1, 0, 0, body, head) == V3D_ARROW_COL_NONE, "code 1: its overlay unseen");
    c.over = (v3d_arrow_seen_t){ { 0.5f, 0.4f, 0 }, 1, k1 };
    CHECK(v3d_arrow_colour(&c, 1, k1, 0, 0, body, head) == V3D_ARROW_COL_GAME && body[1] == 1 && head[0] == 1 &&
          near_(head[1], 0.8f, 1e-5f), "code 1: the body the base's, the head the overlay's");
    /* code 5: the remap 7 while the counter's flash is on */
    c.base[0] = (v3d_arrow_seen_t){ { 0.5f, 0.5f, 0.5f }, 1, k5 };
    CHECK(v3d_arrow_colour(&c, 5, k5, 1, 0, body, head) == V3D_ARROW_COL_NONE, "code 5, counter 1: remap 7 unseen");
    c.base[1] = (v3d_arrow_seen_t){ { 0.1f, 0.2f, 0.4f }, 1, k5 };
    CHECK(v3d_arrow_colour(&c, 5, k5, 1, 0, body, head) == V3D_ARROW_COL_GAME && body[2] == 1 && near_(body[0], 0.25f, 1e-5f),
          "code 5, counter 1: remap 7");
    CHECK(v3d_arrow_colour(&c, 5, k5, 4, 0, body, head) == V3D_ARROW_COL_GAME && body[0] == 1 && body[2] == 1, "code 5, counter 4: remap 2");
    /* drawn, but not read: the brief's */
    uint32_t k3 = v3d_arrow_key(0, 3), k2 = v3d_arrow_key(0, 2);
    c.base[0] = (v3d_arrow_seen_t){ { 0, 0, 0 }, -1, k3 };
    c.over = (v3d_arrow_seen_t){ { 0, 0, 0 }, -1, k3 };
    CHECK(v3d_arrow_colour(&c, 3, k3, 0, 0, body, head) == V3D_ARROW_COL_BRIEF && near_(head[0], 0x20 / 255.0f, 1e-5f) &&
          near_(head[1], 0xC0 / 255.0f, 1e-5f) && near_(head[2], 0x40 / 255.0f, 1e-5f) && head[3] == 1, "green 20C040");
    c.base[0].key = c.over.key = k2;
    CHECK(v3d_arrow_colour(&c, 2, k2, 0, 0, body, head) == V3D_ARROW_COL_BRIEF && near_(head[0], 0xE0 / 255.0f, 1e-5f) &&
          near_(head[1], 0x20 / 255.0f, 1e-5f), "red E02020");
    c.base[0].key = c.over.key = k1;
    CHECK(v3d_arrow_colour(&c, 1, k1, 0, 0, body, head) == V3D_ARROW_COL_BRIEF && head[0] == 1 && near_(head[1], 0xD0 / 255.0f, 1e-5f) &&
          head[2] == 0, "yellow FFD000");
    c.base[0] = (v3d_arrow_seen_t){ { 0.2f, 0.2f, 0.2f }, 1, k1 };
    CHECK(v3d_arrow_colour(&c, 1, k1, 0, 0, body, head) == V3D_ARROW_COL_BRIEF && body[0] == 1 && head[0] == 1 &&
          near_(head[1], 0xD0 / 255.0f, 1e-5f), "the base read, the overlay not: the brief's for the head only");
    c.base[0] = (v3d_arrow_seen_t){ { 0, 0, 0 }, -1, k4 };
    CHECK(v3d_arrow_colour(&c, 4, k4, 0, 0, body, head) == V3D_ARROW_COL_BRIEF && body[0] == 1 && near_(body[1], 0xD0 / 255.0f, 1e-5f),
          "mission FFD000");
    c.base[0] = (v3d_arrow_seen_t){ { 0, 0, 0 }, -1, k5 };
    c.base[1] = (v3d_arrow_seen_t){ { 0, 0, 0 }, -1, k5 };
    CHECK(v3d_arrow_colour(&c, 5, k5, 0, 0.1, body, head) == V3D_ARROW_COL_BRIEF && body[3] == 1, "flashing: on at 0.1 s");
    CHECK(v3d_arrow_colour(&c, 5, k5, 0, 0.3, body, head) == V3D_ARROW_COL_BRIEF && body[3] == 0, "flashing: off at 0.3 s (2 Hz)");
    CHECK(v3d_arrow_colour(&c, 5, k5, 0, 0.6, body, head) == V3D_ARROW_COL_BRIEF && body[3] == 1, "flashing: on again at 0.6 s");
}

int main(void) {
    test_lift();
    test_in_view();
    test_edge();
    test_3d();
    test_flash();
    test_dominant();
    test_bright();
    test_colour();
    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    printf("gta2_view3d_arrow: all passed\n");
    return 0;
}
