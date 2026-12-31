/* gta2_view3d_radar_test.c: GTA III's radar for GTA2 in 3D, pure C: the map texture (a chunk's top-down matrix, its
 * square in the map, which squares are drawn when) and the radar on screen (its corner, range, points, fan, disc,
 * north and dots). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_radar.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

/* p through the column-major matrix m (m[col * 4 + row]), divided by w. */
static void project(const float m[16], float x, float y, float z, float out[3]) {
    float c[4];
    for (int r = 0; r < 4; r++) c[r] = m[r] * x + m[4 + r] * y + m[8 + r] * z + m[12 + r];
    for (int r = 0; r < 3; r++) out[r] = c[r] / c[3];
}

static void test_chunk_matrix_corners(void) {
    float m[16], a[3], b[3];
    v3d_radar_chunk_matrix(17, m);                   /* cx 1, cy 1: blocks 16..32 by 16..32 */
    for (float z = 0; z <= 8; z += 2) {
        project(m, 16, 16, z, a);
        CHECK(fabsf(a[0] + 1) < 1e-5f && fabsf(a[1] - 1) < 1e-5f, "(16,16,%g) -> %g,%g, want -1,+1 (north at the top)", z, a[0], a[1]);
        project(m, 32, 32, z, b);
        CHECK(fabsf(b[0] - 1) < 1e-5f && fabsf(b[1] + 1) < 1e-5f, "(32,32,%g) -> %g,%g, want +1,-1", z, b[0], b[1]);
        CHECK(a[2] >= 0 && a[2] <= 1, "depth at z %g: %g, out of 0..1", z, a[2]);
    }
    project(m, 24, 20, 8, a);
    CHECK(fabsf(a[2]) < 1e-5f, "depth at z 8: %g, want 0", a[2]);
    project(m, 24, 20, 0, a);
    CHECK(fabsf(a[2] - 1) < 1e-5f, "depth at z 0: %g, want 1", a[2]);
    project(m, 24, 20, 7, a), project(m, 24, 20, 1, b);
    CHECK(a[2] < b[2], "z 7 depth %g not less than z 1's %g: the higher lid must win with Less", a[2], b[2]);
    project(m, 24, 24, 3, a);                        /* the chunk's middle */
    CHECK(fabsf(a[0]) < 1e-5f && fabsf(a[1]) < 1e-5f, "(24,24) -> %g,%g, want 0,0", a[0], a[1]);
    v3d_radar_chunk_matrix(0, m);                    /* the first chunk: blocks 0..16 */
    project(m, 0, 0, 4, a), project(m, 16, 16, 4, b);
    CHECK(fabsf(a[0] + 1) < 1e-5f && fabsf(a[1] - 1) < 1e-5f && fabsf(b[0] - 1) < 1e-5f && fabsf(b[1] + 1) < 1e-5f,
          "chunk 0: (0,0) -> %g,%g and (16,16) -> %g,%g", a[0], a[1], b[0], b[1]);
}

static void test_square(void) {
    int px[4];
    v3d_radar_square(255, px);
    CHECK(px[0] == 1920 && px[1] == 1920 && px[2] == 128 && px[3] == 128, "chunk 255: %d,%d %dx%d", px[0], px[1], px[2], px[3]);
    v3d_radar_square(0, px);
    CHECK(px[0] == 0 && px[1] == 0 && px[2] == 128 && px[3] == 128, "chunk 0: %d,%d %dx%d", px[0], px[1], px[2], px[3]);
    v3d_radar_square(17, px);                        /* cx 1, cy 1 */
    CHECK(px[0] == 128 && px[1] == 128, "chunk 17: %d,%d", px[0], px[1]);
    v3d_radar_square(18, px);                        /* cx 2, cy 1: x first */
    CHECK(px[0] == 256 && px[1] == 128, "chunk 18: %d,%d", px[0], px[1]);
    CHECK(V3D_RADAR_SQUARE * 16 == V3D_RADAR_TEX && V3D_RADAR_PX_PER_BLOCK * 16 == V3D_RADAR_SQUARE,
          "16 squares of 16 blocks fill the map: %d, %d, %d", V3D_RADAR_TEX, V3D_RADAR_SQUARE, V3D_RADAR_PX_PER_BLOCK);
}

static void test_dirty_level_change(void) {
    v3d_radar_dirty_t d;
    memset(&d, 0x5A, sizeof d);                      /* whatever was there: all must not depend on it */
    v3d_radar_dirty_all(&d);
    CHECK(d.ready == 0 && d.ndirty == V3D_NCHUNK, "after all: ready %d, %d dirty", d.ready, d.ndirty);
    int out[V3D_NCHUNK], n;
    for (int i = 0; i < V3D_NCHUNK - 1; i++) {
        n = v3d_radar_dirty_take(&d, 1, out);
        CHECK(n == 1 && out[0] == i, "take %d: %d taken, chunk %d", i, n, n ? out[0] : -1);
        if (d.ready) { CHECK(0, "ready after %d of %d squares: the old map would show", i + 1, V3D_NCHUNK); break; }
    }
    n = v3d_radar_dirty_take(&d, 1, out);
    CHECK(n == 1 && out[0] == V3D_NCHUNK - 1 && d.ready == 1, "the 256th: %d taken, ready %d", n, d.ready);
    CHECK(v3d_radar_dirty_take(&d, V3D_NCHUNK, out) == 0 && d.ready == 1, "nothing left: ready stays");
    v3d_radar_dirty_mark(&d, 40);                    /* a garage door: one square, the map still whole */
    CHECK(d.ready == 1 && d.ndirty == 1, "mark after ready: ready %d, %d dirty", d.ready, d.ndirty);
    n = v3d_radar_dirty_take(&d, 8, out);
    CHECK(n == 1 && out[0] == 40 && d.ready == 1 && d.ndirty == 0, "the marked one: %d taken, ready %d", n, d.ready);
    v3d_radar_dirty_all(&d);                         /* another level: hidden again until whole */
    CHECK(d.ready == 0, "all again: ready %d", d.ready);
    n = v3d_radar_dirty_take(&d, V3D_NCHUNK, out);
    CHECK(n == V3D_NCHUNK && d.ready == 1, "all in one take: %d, ready %d", n, d.ready);
    for (int i = 0; i < n; i++) if (out[i] != i) { CHECK(0, "out[%d] = %d", i, out[i]); break; }
}

static void test_dirty_take_order(void) {
    v3d_radar_dirty_t d;
    v3d_radar_dirty_all(&d);
    int out[V3D_NCHUNK];
    CHECK(v3d_radar_dirty_take(&d, V3D_NCHUNK, out) == V3D_NCHUNK, "the whole map first");
    v3d_radar_dirty_mark(&d, 9), v3d_radar_dirty_mark(&d, 3), v3d_radar_dirty_mark(&d, 3);
    CHECK(d.ndirty == 2, "9, 3, 3: %d dirty, want 2", d.ndirty);
    int n = v3d_radar_dirty_take(&d, 1, out);
    CHECK(n == 1 && out[0] == 3, "max 1: %d taken, first %d", n, n ? out[0] : -1);
    n = v3d_radar_dirty_take(&d, 4, out);
    CHECK(n == 1 && out[0] == 9 && d.ndirty == 0, "the rest: %d taken, %d", n, n ? out[0] : -1);
    v3d_radar_dirty_mark(&d, 9), v3d_radar_dirty_mark(&d, 3), v3d_radar_dirty_mark(&d, 3);
    n = v3d_radar_dirty_take(&d, 4, out);
    CHECK(n == 2 && out[0] == 3 && out[1] == 9, "9, 3, 3: %d taken, [%d, %d], want [3, 9]", n, out[0], out[1]);
    v3d_radar_dirty_mark(&d, -1), v3d_radar_dirty_mark(&d, V3D_NCHUNK);   /* not a chunk: ignored */
    CHECK(d.ndirty == 0, "out of range marks: %d dirty", d.ndirty);
    CHECK(v3d_radar_dirty_take(&d, 0, out) == 0, "max 0 takes nothing");
}

/* ---- the radar on screen ---- */
#define NEAR(a, b, eps) (fabsf((a) - (b)) <= (eps))
static const float PI = 3.14159265358979f;

/* A clip-space vertex back to pixels from the top-left. */
static void to_px(const v3d_radar_t *r, const v3d_svert_t *v, float px[2]) {
    px[0] = (v->p[0] + 1) * 0.5f * r->W, px[1] = (1 - v->p[1]) * 0.5f * r->H;
}
static void radar_at(v3d_radar_t *r, float yaw, float x, float y, float z, float range) {
    v3d_radar_layout(r, 1920, 1080, 1);
    r->yaw = yaw, r->range = range, r->at[0] = x, r->at[1] = y, r->at[2] = z;
}

static void test_layout(void) {
    v3d_radar_t r;
    memset(&r, 0x5A, sizeof r);
    v3d_radar_layout(&r, 1920, 1080, 1);
    CHECK(NEAR(r.r, 108, 1e-3f) && NEAR(r.cx, 151.2f, 1e-3f) && NEAR(r.cy, 928.8f, 1e-3f), "1080p: r %g centre %g,%g, want 108 at 151.2,928.8",
          r.r, r.cx, r.cy);
    CHECK(NEAR(r.cx - r.r, 43.2f, 1e-3f) && NEAR(1080 - r.cy - r.r, 43.2f, 1e-3f), "1080p: margins %g, %g, want 43.2", r.cx - r.r,
          1080 - r.cy - r.r);
    CHECK(r.W == 1920 && r.H == 1080, "the screen kept: %gx%g", r.W, r.H);
}

static void test_layout_scales(void) {
    v3d_radar_t r, k;
    v3d_radar_layout(&r, 1920, 1080, 1.5f);
    CHECK(NEAR(r.r, 162, 1e-3f) && NEAR(r.cx, 226.8f, 1e-3f) && NEAR(r.cy, 853.2f, 1e-3f), "ui 1.5: r %g centre %g,%g, want 162 at 226.8,853.2",
          r.r, r.cx, r.cy);
    CHECK(NEAR(r.cx - r.r, 64.8f, 1e-3f), "ui 1.5: margin %g, want 64.8", r.cx - r.r);
    v3d_radar_layout(&r, 1920, 1080, 1), v3d_radar_layout(&k, 3840, 2160, 1);
    CHECK(NEAR(k.r, 2 * r.r, 1e-3f) && NEAR(k.cx, 2 * r.cx, 1e-3f) && NEAR(k.cy, 2 * r.cy, 1e-3f) && NEAR(k.cx - k.r, 2 * (r.cx - r.r), 1e-3f),
          "4K: r %g centre %g,%g, want twice 1080p's %g at %g,%g", k.r, k.cx, k.cy, r.r, r.cx, r.cy);
    v3d_radar_layout(&k, 2560, 1080, 1);             /* wider: the same corner from the real left edge */
    CHECK(NEAR(k.r, r.r, 1e-3f) && NEAR(k.cx, r.cx, 1e-3f) && NEAR(k.cy, r.cy, 1e-3f), "21:9: r %g centre %g,%g, want 1080p's", k.r, k.cx, k.cy);
}

static void test_range(void) {
    const float rect[4] = { 100, 120, 50, 70 };      /* x0 x1 y0 y1 */
    CHECK(NEAR(v3d_radar_range(rect), 15, 1e-4f), "range %g, want 15", v3d_radar_range(rect));
}

static void test_point_up_is_view(void) {
    v3d_radar_t r;
    float out[2], p[3];
    int shape;
    radar_at(&r, 0, 50, 60, 2, 10);                  /* looking north */
    p[0] = 50, p[1] = 55, p[2] = 2;                  /* 5 blocks north */
    CHECK(v3d_radar_point(&r, p, out, &shape) == 0, "5 north in range 10: pinned");
    CHECK(NEAR(out[0], r.cx, 1e-3f) && NEAR(out[1], r.cy - 0.5f * r.r, 1e-3f), "yaw 0, 5 north: %g,%g, want %g,%g", out[0], out[1], r.cx,
          r.cy - 0.5f * r.r);
    radar_at(&r, PI / 2, 50, 60, 2, 10);             /* looking east */
    p[0] = 55, p[1] = 60;                            /* 5 blocks east */
    v3d_radar_point(&r, p, out, &shape);
    CHECK(NEAR(out[0], r.cx, 1e-3f) && NEAR(out[1], r.cy - 0.5f * r.r, 1e-3f), "yaw pi/2, 5 east: %g,%g, want %g,%g", out[0], out[1], r.cx,
          r.cy - 0.5f * r.r);
    p[0] = 50, p[1] = 65;                            /* 5 south, looking east: to the right */
    v3d_radar_point(&r, p, out, &shape);
    CHECK(NEAR(out[0], r.cx + 0.5f * r.r, 1e-3f) && NEAR(out[1], r.cy, 1e-3f), "yaw pi/2, 5 south: %g,%g, want right of the centre", out[0], out[1]);
}

static void test_point_at_player(void) {
    v3d_radar_t r;
    float out[2] = { -1, -1 };
    int shape = -1;
    radar_at(&r, 1.234f, 50, 60, 2, 10);
    CHECK(v3d_radar_point(&r, r.at, out, &shape) == 0, "the player's own point pinned");
    CHECK(out[0] == r.cx && out[1] == r.cy, "the player's own point: %g,%g, want the centre %g,%g exactly", out[0], out[1], r.cx, r.cy);
    CHECK(shape == V3D_RADAR_SQ, "the player's own point: shape %d, want a square", shape);
    r.range = 0;                                     /* a degenerate range: still the centre, no division by zero */
    out[0] = out[1] = -1;
    v3d_radar_point(&r, r.at, out, &shape);
    CHECK(out[0] == r.cx && out[1] == r.cy, "range 0, the player's own point: %g,%g", out[0], out[1]);
}

static void test_point_pinned(void) {
    v3d_radar_t r;
    float out[2], p[3];
    int shape;
    radar_at(&r, 0.7f, 50, 60, 2, 10);
    const float dirs[3][2] = { { 1, 0 }, { -0.6f, 0.8f }, { 0, -1 } };
    for (int k = 0; k < 3; k++) {
        p[0] = 50 + 30 * dirs[k][0], p[1] = 60 + 30 * dirs[k][1], p[2] = 2;   /* 3 x the range away */
        CHECK(v3d_radar_point(&r, p, out, &shape) == 1, "dir %d, 3 x the range: not pinned", k);
        float d = hypotf(out[0] - r.cx, out[1] - r.cy);
        CHECK(NEAR(d, r.r, 1e-3f), "dir %d, 3 x the range: %g px from the centre, want r %g", k, d, r.r);
        float in[2];
        p[0] = 50 + 5 * dirs[k][0], p[1] = 60 + 5 * dirs[k][1];   /* the same direction, in range */
        v3d_radar_point(&r, p, in, &shape);
        CHECK(NEAR((in[0] - r.cx) * 2, out[0] - r.cx, 1e-2f) && NEAR((in[1] - r.cy) * 2, out[1] - r.cy, 1e-2f),
              "dir %d: pinned at %g,%g, not along the in-range point %g,%g", k, out[0], out[1], in[0], in[1]);
    }
    p[0] = 60, p[1] = 60;                            /* exactly at the range: on the rim, not pinned */
    radar_at(&r, 0, 50, 60, 2, 10);
    CHECK(v3d_radar_point(&r, p, out, &shape) == 0 && NEAR(out[0], r.cx + r.r, 1e-3f), "at the range: %g, pinned or off the rim", out[0]);
}

static void test_point_height(void) {
    v3d_radar_t r;
    float out[2], p[3] = { 52, 61, 0 };
    int shape;
    radar_at(&r, 0, 50, 60, 2, 10);
    p[2] = 3.5f, v3d_radar_point(&r, p, out, &shape);
    CHECK(shape == V3D_RADAR_UP, "dz +1.5: shape %d, want UP", shape);
    p[2] = 0.5f, v3d_radar_point(&r, p, out, &shape);
    CHECK(shape == V3D_RADAR_DOWN, "dz -1.5: shape %d, want DOWN", shape);
    p[2] = 2.9f, v3d_radar_point(&r, p, out, &shape);
    CHECK(shape == V3D_RADAR_SQ, "dz 0.9: shape %d, want a square", shape);
    p[2] = 1.1f, v3d_radar_point(&r, p, out, &shape);
    CHECK(shape == V3D_RADAR_SQ, "dz -0.9: shape %d, want a square", shape);
}

static void test_fan_uv(void) {
    v3d_radar_t r;
    v3d_svert_t o[3 * V3D_RADAR_FAN];
    for (int pass = 0; pass < 2; pass++) {
        float yaw = pass ? 2.2f : 0;
        radar_at(&r, yaw, 100, 140, 2, 12);
        CHECK(v3d_radar_fan(o, &r) == 3 * V3D_RADAR_FAN, "yaw %g: not 3 x %d vertices", yaw, V3D_RADAR_FAN);
        CHECK(NEAR(o[0].uv[0], 100 / 256.0f, 1e-6f) && NEAR(o[0].uv[1], 140 / 256.0f, 1e-6f), "yaw %g: the centre's uv %g,%g, want at / 256", yaw,
              o[0].uv[0], o[0].uv[1]);
        float px[2];
        to_px(&r, &o[0], px);
        CHECK(NEAR(px[0], r.cx, 1e-2f) && NEAR(px[1], r.cy, 1e-2f) && o[0].p[2] == 0, "yaw %g: the centre vertex at %g,%g z %g", yaw, px[0], px[1],
              o[0].p[2]);
        int top = -1;                                /* the rim vertex at the top of the disc */
        for (int k = 0; k < 3 * V3D_RADAR_FAN; k++) {
            to_px(&r, &o[k], px);
            if (NEAR(px[0], r.cx, 1e-2f) && NEAR(px[1], r.cy - r.r, 1e-2f)) top = k;
        }
        CHECK(top >= 0, "yaw %g: no rim vertex at the top of the disc", yaw);
        if (top < 0) continue;
        float fx = sinf(yaw), fy = -cosf(yaw);      /* forward: at + range f */
        CHECK(NEAR(o[top].uv[0], (100 + 12 * fx) / 256.0f, 1e-5f) && NEAR(o[top].uv[1], (140 + 12 * fy) / 256.0f, 1e-5f),
              "yaw %g: the top's uv %g,%g, want %g,%g", yaw, o[top].uv[0], o[top].uv[1], (100 + 12 * fx) / 256.0f, (140 + 12 * fy) / 256.0f);
        /* the map's convention (Task 6): block (x, y) at texel (8x, 8y), row 0 north, so uv = (x, y) / 256 */
        CHECK(V3D_RADAR_MAP_BLOCKS * V3D_RADAR_PX_PER_BLOCK == V3D_RADAR_TEX, "256 blocks of 8 px: %g", V3D_RADAR_MAP_BLOCKS);
        for (int k = 0; k < 3 * V3D_RADAR_FAN; k++) {   /* every vertex: on the disc, its uv its world point / 256 */
            to_px(&r, &o[k], px);
            float d = hypotf(px[0] - r.cx, px[1] - r.cy);
            if (k % 3 && !NEAR(d, r.r, 1e-2f)) { CHECK(0, "yaw %g: rim vertex %d at %g px, want r %g", yaw, k, d, r.r); break; }
            float sx = (px[0] - r.cx) * r.range / r.r, sy = (px[1] - r.cy) * r.range / r.r;   /* right, down: in blocks */
            float wx = 100 + sx * cosf(yaw) - sy * fx, wy = 140 + sx * sinf(yaw) - sy * fy;
            if (!NEAR(o[k].uv[0], wx / 256.0f, 1e-4f) || !NEAR(o[k].uv[1], wy / 256.0f, 1e-4f)) {
                CHECK(0, "yaw %g: vertex %d's uv %g,%g, want %g,%g", yaw, k, o[k].uv[0], o[k].uv[1], wx / 256.0f, wy / 256.0f);
                break;
            }
            if (o[k].info != 0 || o[k].rect[0] > -1e8f || o[k].rect[3] < 1e8f || o[k].col[3] != 1) {
                CHECK(0, "yaw %g: vertex %d: info %u rect %g..%g alpha %g", yaw, k, o[k].info, o[k].rect[0], o[k].rect[3], o[k].col[3]);
                break;
            }
        }
    }
}

static void test_disc_quarter(void) {
    v3d_radar_t r;
    v3d_svert_t o[24];
    radar_at(&r, 0.3f, 50, 60, 2, 10);
    CHECK(v3d_radar_disc(o, &r, 0) == 6, "whole: not 6 vertices");
    for (int k = 0; k < 6; k++) {                    /* one quad over the square, uv 0..1 left to right, top to bottom */
        float px[2];
        to_px(&r, &o[k], px);
        float fu = (px[0] - (r.cx - r.r)) / (2 * r.r), fv = (px[1] - (r.cy - r.r)) / (2 * r.r);
        CHECK(NEAR(o[k].uv[0], fu, 1e-4f) && NEAR(o[k].uv[1], fv, 1e-4f) && (NEAR(fu, 0, 1e-4f) || NEAR(fu, 1, 1e-4f)),
              "whole: vertex %d at %g,%g of the square has uv %g,%g", k, fu, fv, o[k].uv[0], o[k].uv[1]);
    }
    CHECK(v3d_radar_disc(o, &r, 1) == 24, "quartered: not 24 vertices");
    int corners = 0, centres = 0;
    for (int k = 0; k < 24; k++) {
        float px[2];
        to_px(&r, &o[k], px);
        float fu = (px[0] - (r.cx - r.r)) / (2 * r.r), fv = (px[1] - (r.cy - r.r)) / (2 * r.r);   /* 0..1 of the square */
        /* left half: u runs 0..1 to the middle; right half mirrored, 1 - u: so u = 1 - |2 fu - 1|, v alike */
        float wu = 1 - fabsf(2 * fu - 1), wv = 1 - fabsf(2 * fv - 1);
        CHECK(NEAR(o[k].uv[0], wu, 1e-4f) && NEAR(o[k].uv[1], wv, 1e-4f), "quartered: vertex %d at %g,%g has uv %g,%g, want %g,%g", k, fu, fv,
              o[k].uv[0], o[k].uv[1], wu, wv);
        corners += NEAR(o[k].uv[0], 0, 1e-4f) && NEAR(o[k].uv[1], 0, 1e-4f), centres += NEAR(fu, 0.5f, 1e-4f) && NEAR(fv, 0.5f, 1e-4f);
    }
    CHECK(corners >= 4 && centres >= 4, "quartered: %d outer corners at uv 0,0, %d vertices at the centre", corners, centres);
    for (int q = 0; q < 4; q++) {                    /* each quadrant spans the whole texture */
        float lo[2] = { 1, 1 }, hi[2] = { 0, 0 };
        for (int k = 6 * q; k < 6 * q + 6; k++)
            for (int a = 0; a < 2; a++) lo[a] = fminf(lo[a], o[k].uv[a]), hi[a] = fmaxf(hi[a], o[k].uv[a]);
        CHECK(lo[0] == 0 && lo[1] == 0 && hi[0] == 1 && hi[1] == 1, "quadrant %d: uv %g..%g, %g..%g", q, lo[0], hi[0], lo[1], hi[1]);
    }
}

static void test_north(void) {
    v3d_radar_t r;
    float out[2];
    radar_at(&r, 0, 50, 60, 2, 10);
    v3d_radar_north(&r, out);
    CHECK(NEAR(out[0], r.cx, 1e-3f) && NEAR(out[1], r.cy - r.r, 1e-3f), "yaw 0: north at %g,%g, want straight up %g,%g", out[0], out[1], r.cx,
          r.cy - r.r);
    r.yaw = PI;
    v3d_radar_north(&r, out);
    CHECK(NEAR(out[0], r.cx, 1e-3f) && NEAR(out[1], r.cy + r.r, 1e-3f), "yaw pi: north at %g,%g, want straight down", out[0], out[1]);
    r.yaw = PI / 2;                                  /* looking east: north on the left */
    v3d_radar_north(&r, out);
    CHECK(NEAR(out[0], r.cx - r.r, 1e-3f) && NEAR(out[1], r.cy, 1e-3f), "yaw pi/2: north at %g,%g, want left", out[0], out[1]);
}

static void test_icon_and_dot(void) {
    v3d_radar_t r;
    v3d_svert_t o[V3D_RADAR_DOT_VERTS];
    const float at[2] = { 140, 900 }, rgba[4] = { 1, 0.5f, 0, 1 };
    radar_at(&r, 0, 50, 60, 2, 10);
    CHECK(v3d_radar_icon(o, &r, at, 20, 0, rgba) == 6, "icon: not 6");
    int top_uv = 0;
    for (int k = 0; k < 6; k++) {
        float px[2];
        to_px(&r, &o[k], px);
        CHECK(NEAR(fabsf(px[0] - at[0]), 10, 1e-2f) && NEAR(fabsf(px[1] - at[1]), 10, 1e-2f), "icon at 0: vertex %d at %g,%g", k, px[0], px[1]);
        if (px[1] < at[1]) top_uv += o[k].uv[1] == 0;  /* the texture's top row at the top */
    }
    CHECK(top_uv > 0, "icon at 0: the texture's top not at the top");
    v3d_radar_icon(o, &r, at, 20, PI / 2, rgba);     /* a quarter turn clockwise: the texture's top on the right */
    for (int k = 0; k < 6; k++) {
        float px[2];
        to_px(&r, &o[k], px);
        if (o[k].uv[1] == 0) CHECK(px[0] > at[0] + 9, "icon at pi/2: a top-row vertex at %g,%g, not on the right", px[0], px[1]);
    }
    CHECK(v3d_radar_dot(o, &r, at, V3D_RADAR_SQ, rgba) == 12, "square dot: not 12");
    CHECK(o[0].col[0] == 0 && o[0].col[3] == 1 && o[6].col[0] == 1 && (o[0].info & V3D_SPR_FLAT) && (o[11].info & V3D_SPR_FLAT),
          "square dot: dark border first, then the colour, flat");
    float big = 0, small = 0;
    for (int k = 0; k < 12; k++) {
        float px[2];
        to_px(&r, &o[k], px);
        float e = fabsf(px[0] - at[0]);
        if (k < 6) big = fmaxf(big, e); else small = fmaxf(small, e);
    }
    CHECK(NEAR(small, 0.5f * V3D_RADAR_DOT * r.r, 1e-2f) && NEAR(big, 1.5f * small, 1e-2f), "square dot: half sides %g and %g", big, small);
    CHECK(v3d_radar_dot(o, &r, at, V3D_RADAR_UP, rgba) == 6, "up dot: not 6");
    float apex[2] = { 0, 1e9f };                     /* the colour's highest vertex: its apex, above the centre */
    for (int k = 3; k < 6; k++) { float px[2]; to_px(&r, &o[k], px); if (px[1] < apex[1]) apex[0] = px[0], apex[1] = px[1]; }
    CHECK(NEAR(apex[0], at[0], 1e-2f) && apex[1] < at[1], "up dot: apex at %g,%g", apex[0], apex[1]);
    v3d_radar_dot(o, &r, at, V3D_RADAR_DOWN, rgba);
    apex[1] = -1e9f;
    for (int k = 3; k < 6; k++) { float px[2]; to_px(&r, &o[k], px); if (px[1] > apex[1]) apex[0] = px[0], apex[1] = px[1]; }
    CHECK(NEAR(apex[0], at[0], 1e-2f) && apex[1] > at[1], "down dot: apex at %g,%g", apex[0], apex[1]);
}

int main(void) {
    test_chunk_matrix_corners();
    test_square();
    test_dirty_level_change();
    test_dirty_take_order();
    test_layout();
    test_layout_scales();
    test_range();
    test_point_up_is_view();
    test_point_at_player();
    test_point_pinned();
    test_point_height();
    test_fan_uv();
    test_disc_quarter();
    test_north();
    test_icon_and_dot();
    if (fails) { fprintf(stderr, "gta2_view3d_radar: %d failures\n", fails); return 1; }
    printf("gta2_view3d_radar: the chunk matrix, the squares, the dirty squares and the radar on screen check out\n");
    return 0;
}
