/* gta2_view3d_spr_test.c: the geometry of what moves in GTA2 in 3D, pure C. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_spr.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)
static int near_(float a, float b, float e) { return fabsf(a - b) < e; }

/* A car 1 x 2 blocks at (10, 20, 2), turned a quarter (its corners as the game would give them). */
static const float C[4][3] = { { 11, 19.5f, 2 }, { 11, 20.5f, 2 }, { 9, 20.5f, 2 }, { 9, 19.5f, 2 } };
static const float UV[4][2] = { { 0.1f, 0.2f }, { 0.3f, 0.2f }, { 0.3f, 0.6f }, { 0.1f, 0.6f } };
static const float RECT[4] = { 0.1f, 0.2f, 0.3f, 0.6f };
static const float RGBA[4] = { 0.8f, 0.6f, 0.4f, 1.0f };

/* Which corner of the box (0..3 on top, by x,y) a vertex sits on, -1 none. */
static int corner_of(const v3d_svert_t *v) {
    for (int k = 0; k < 4; k++) if (near_(v->p[0], C[k][0], 1e-5f) && near_(v->p[1], C[k][1], 1e-5f)) return k;
    return -1;
}

static void test_box_top(void) {
    v3d_svert_t o[V3D_BOX_VERTS];
    int n = v3d_spr_box(o, C, V3D_CAR_HEIGHT, UV, RECT, RGBA, 0.01f, 7);
    CHECK(n == V3D_BOX_VERTS, "box vertices %d", n);
    for (int i = 0; i < 6; i++) {
        int k = corner_of(&o[i]);
        CHECK(k >= 0, "top vertex %d off the corners", i);
        if (k < 0) continue;
        CHECK(near_(o[i].p[2], 2.3f, 1e-5f), "top z %g", o[i].p[2]);
        CHECK(o[i].uv[0] == UV[k][0] && o[i].uv[1] == UV[k][1], "top vertex %d on corner %d has uv %g %g", i, k, o[i].uv[0], o[i].uv[1]);
        CHECK(!memcmp(o[i].col, RGBA, sizeof RGBA), "top colour");
        CHECK(o[i].info == 7, "info %u (the top is no side)", o[i].info);
    }
    /* the two triangles cover the quad: corners 0, 1, 2 and 0, 2, 3 */
    int want[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) CHECK(corner_of(&o[i]) == want[i], "top triangle order at %d: %d", i, corner_of(&o[i]));
}

static void test_box_sides(void) {
    v3d_svert_t o[V3D_BOX_VERTS];
    float b = 0.01f;
    v3d_spr_box(o, C, V3D_CAR_HEIGHT, UV, RECT, RGBA, b, 0);
    for (int s = 0; s < 4; s++) {
        float zmin = 1e9f, zmax = -1e9f;
        for (int i = 0; i < 6; i++) {
            const v3d_svert_t *v = &o[6 + s * 6 + i];
            int k = corner_of(v);
            CHECK(k == s || k == ((s + 1) & 3), "side %d vertex %d on corner %d", s, i, k);
            zmin = fminf(zmin, v->p[2]), zmax = fmaxf(zmax, v->p[2]);
            CHECK(near_(v->col[0], 0.8f * V3D_SIDE_SHADE, 1e-5f) && near_(v->col[1], 0.6f * V3D_SIDE_SHADE, 1e-5f) &&
                  near_(v->col[2], 0.4f * V3D_SIDE_SHADE, 1e-5f) && v->col[3] == 1.0f, "side %d colour %g %g %g %g", s,
                  v->col[0], v->col[1], v->col[2], v->col[3]);
            if (k < 0) continue;
            /* the border texel of the corner: its UV moved `b` toward the image's middle on both axes */
            float cu = 0.2f, cv = 0.4f;
            float wu = UV[k][0] + (UV[k][0] < cu ? b : -b), wv = UV[k][1] + (UV[k][1] < cv ? b : -b);
            CHECK(near_(v->uv[0], wu, 1e-6f) && near_(v->uv[1], wv, 1e-6f), "side %d corner %d uv %g %g, want %g %g", s, k,
                  v->uv[0], v->uv[1], wu, wv);
            CHECK(v->uv[0] >= RECT[0] && v->uv[0] <= RECT[2] && v->uv[1] >= RECT[1] && v->uv[1] <= RECT[3], "side uv outside the image");
        }
        CHECK(near_(zmin, 2.0f, 1e-5f) && near_(zmax, 2.3f, 1e-5f), "side %d from %g to %g", s, zmin, zmax);
        /* the side looks into the image across its edge: side 0 runs along u at v 0.2 (in: +v), side 1 along v at
         * u 0.3 (in: -u), side 2 along u at v 0.6 (-v), side 3 along v at u 0.1 (+u) */
        static const uint32_t dir[4] = { 2, 1, 3, 0 };
        uint32_t info = o[6 + s * 6].info;
        CHECK((info & V3D_SPR_SIDE) && (info >> V3D_SPR_IN_SHIFT & 3) == dir[s] && !(info & V3D_SPR_FLAT), "side %d info %x", s, info);
    }
}

static void test_box_flat(void) {
    v3d_svert_t o[V3D_BOX_VERTS];
    int n = v3d_spr_box(o, C, 0, UV, RECT, RGBA, 0.01f, 64);
    CHECK(n == 6, "a box of height 0 is its top alone: %d", n);
    for (int i = 0; i < n; i++) CHECK(near_(o[i].p[2], 2.0f, 1e-6f), "flat top z %g", o[i].p[2]);
}

static void test_billboard(void) {
    v3d_svert_t o[6];
    float pos[3] = { 5, 6, 2 }, right[2] = { 0.6f, 0.8f };
    float w = 24 / V3D_PX_PER_BLOCK, h = 40 / V3D_PX_PER_BLOCK;
    int n = v3d_spr_billboard(o, pos, w, h, right, 0, UV, RECT, RGBA, 3);
    CHECK(n == 6, "billboard vertices %d", n);
    float zmin = 1e9f, zmax = -1e9f;
    for (int i = 0; i < 6; i++) {
        zmin = fminf(zmin, o[i].p[2]), zmax = fmaxf(zmax, o[i].p[2]);
        /* every corner is on the line through pos along right: the quad faces the camera */
        float dx = o[i].p[0] - pos[0], dy = o[i].p[1] - pos[1];
        CHECK(near_(dx * right[1] - dy * right[0], 0, 1e-5f), "corner off the camera's right line");
        float along = dx * right[0] + dy * right[1];
        CHECK(near_(fabsf(along), w / 2, 1e-5f), "half width %g", along);
        /* the image upright: its top row (v0) at the top, its left (u0) to the camera's left */
        int top = o[i].p[2] > pos[2] + h / 2, left = along < 0;
        CHECK(near_(o[i].uv[1], top ? UV[0][1] : UV[2][1], 1e-6f), "v at %s", top ? "top" : "bottom");
        CHECK(near_(o[i].uv[0], left ? UV[0][0] : UV[1][0], 1e-6f), "u at %s", left ? "left" : "right");
    }
    CHECK(near_(zmin, 2, 1e-6f) && near_(zmax, 2 + h, 1e-6f), "billboard from %g to %g, want 2 to %g", zmin, zmax, 2 + h);
    v3d_spr_billboard(o, pos, w, h, right, 1, UV, RECT, RGBA, 3);
    for (int i = 0; i < 6; i++) {
        float along = (o[i].p[0] - pos[0]) * right[0] + (o[i].p[1] - pos[1]) * right[1];
        CHECK(near_(o[i].uv[0], along < 0 ? UV[1][0] : UV[0][0], 1e-6f), "mirrored: u0 on the right");
    }
}

static void test_ground(void) {
    v3d_svert_t o[6];
    float sh[4] = { 0, 0, 0, 0.35f };
    int n = v3d_spr_ground(o, C, 2.01f, 0, sh, 0);
    CHECK(n == 6, "ground vertices %d", n);
    for (int i = 0; i < 6; i++) CHECK(corner_of(&o[i]) >= 0 && near_(o[i].p[2], 2.01f, 1e-6f), "shadow corner");
    /* grown by 0.1: the car's 2 x 1 footprint (x 9..11, y 19.5..20.5) becomes 2.2 x 1.2, the same middle */
    v3d_spr_ground(o, C, 2.01f, 0.1f, sh, 0);
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < 6; i++) x0 = fminf(x0, o[i].p[0]), x1 = fmaxf(x1, o[i].p[0]), y0 = fminf(y0, o[i].p[1]), y1 = fmaxf(y1, o[i].p[1]);
    CHECK(near_(x0, 8.9f, 1e-5f) && near_(x1, 11.1f, 1e-5f) && near_(y0, 19.4f, 1e-5f) && near_(y1, 20.6f, 1e-5f),
          "grown shadow x %g..%g y %g..%g", x0, x1, y0, y1);
    for (int i = 0; i < 6; i++) {
        CHECK(o[i].info & V3D_SPR_FLAT, "shadow untextured");
        CHECK(o[i].col[3] == 0.35f, "shadow alpha %g", o[i].col[3]);
    }
}

static void test_part(void) {
    float oc[4][3], ouv[4][2], all[4] = { 0, 0, 1, 1 }, f[4] = { 0.25f, 0.1f, 0.75f, 0.9f };
    v3d_spr_part(C, UV, all, oc, ouv);
    for (int k = 0; k < 4; k++)
        CHECK(!memcmp(oc[k], C[k], sizeof oc[k]) && near_(ouv[k][0], UV[k][0], 1e-6f) && near_(ouv[k][1], UV[k][1], 1e-6f), "whole part, corner %d", k);
    v3d_spr_part(C, UV, f, oc, ouv);
    /* corner 0 (11, 19.5) to 1 (11, 20.5) is s, 0 to 3 (9, 19.5) is t: s 0.25 -> y 19.75, t 0.1 -> x 10.8 */
    CHECK(near_(oc[0][0], 10.8f, 1e-5f) && near_(oc[0][1], 19.75f, 1e-5f) && near_(oc[0][2], 2, 1e-6f), "part corner 0 %g %g", oc[0][0], oc[0][1]);
    CHECK(near_(oc[2][0], 9.2f, 1e-5f) && near_(oc[2][1], 20.25f, 1e-5f), "part corner 2 %g %g", oc[2][0], oc[2][1]);
    /* the UVs follow: u 0.1..0.3 -> 0.15..0.25, v 0.2..0.6 -> 0.24..0.56 */
    CHECK(near_(ouv[0][0], 0.15f, 1e-6f) && near_(ouv[0][1], 0.24f, 1e-6f) && near_(ouv[2][0], 0.25f, 1e-6f) && near_(ouv[2][1], 0.56f, 1e-6f),
          "part uv %g %g .. %g %g", ouv[0][0], ouv[0][1], ouv[2][0], ouv[2][1]);
}

/* v3d_spr_follow: the tick's corners carried to the place and angle drawn. */
static void test_follow(void) {
    /* a car facing north (heading 0) at (10, 20), 1 wide and 2 long: front corners at y 19 */
    const float base[4][3] = { { 9.5f, 19, 2 }, { 10.5f, 19, 2 }, { 10.5f, 21, 2 }, { 9.5f, 21, 2 } };
    float c[4][3], tick[2] = { 10, 20 };
    memcpy(c, base, sizeof c);
    float moved[2] = { 10, 19.7f };                  /* blended 0.3 back towards the tick before (driving north) */
    v3d_spr_follow(c, tick, 0, moved, 0);
    for (int k = 0; k < 4; k++)
        CHECK(near_(c[k][0], base[k][0], 1e-5f) && near_(c[k][1], base[k][1] - 0.3f, 1e-5f) && c[k][2] == 2, "carried, corner %d: %g %g %g",
              k, c[k][0], c[k][1], c[k][2]);
    /* a quarter turn clockwise (heading 0 -> pi/2: facing east): the front's middle (10, 19) goes to (11, 20) */
    memcpy(c, base, sizeof c);
    v3d_spr_follow(c, tick, 0, tick, (float)M_PI / 2);
    float fx = 0.5f * (c[0][0] + c[1][0]), fy = 0.5f * (c[0][1] + c[1][1]);
    CHECK(near_(fx, 11, 1e-5f) && near_(fy, 20, 1e-5f), "turned: the front at %g %g, not 11 20", fx, fy);
    CHECK(near_(c[0][0], 11, 1e-5f) && near_(c[0][1], 19.5f, 1e-5f), "turned: front-left at %g %g, not 11 19.5", c[0][0], c[0][1]);
    /* the drive's police car at tick 983 (work: mac-flicker hr-drive4, the tick's own draw, blend 0): the corners'
     * middle at the tick's place 169.2177, 152.9930, the sprite drawn at 168.9329, 152.9247; afterwards the corners'
     * middle is the place drawn, their size kept */
    float pc[4][3] = { { 169.0f, 152.5f, 2 }, { 169.4354f, 152.5f, 2 }, { 169.4354f, 153.486f, 2 }, { 169.0f, 153.486f, 2 } };
    float ptick[2] = { 169.2177f, 152.993f }, pdrawn[2] = { 168.9329f, 152.9247f };
    float w0 = hypotf(pc[1][0] - pc[0][0], pc[1][1] - pc[0][1]);
    v3d_spr_follow(pc, ptick, 1.0f, pdrawn, 0.98f);
    float mx = 0.25f * (pc[0][0] + pc[1][0] + pc[2][0] + pc[3][0]), my = 0.25f * (pc[0][1] + pc[1][1] + pc[2][1] + pc[3][1]);
    CHECK(near_(mx, 168.9329f, 2e-4f) && near_(my, 152.9247f, 2e-4f), "the police car's middle at %g %g", mx, my);
    CHECK(near_(hypotf(pc[1][0] - pc[0][0], pc[1][1] - pc[0][1]), w0, 1e-4f), "the police car's width changed");
}

int main(void) {
    test_follow();
    test_part();
    test_box_top();
    test_box_sides();
    test_box_flat();
    test_billboard();
    test_ground();
    if (fails) { fprintf(stderr, "%d failed\n", fails); return 1; }
    printf("gta2_view3d_spr: all passed\n");
    return 0;
}
