/* GTA III's blob shadows in GTA2's 3D view: a shadow's triangles on the map's ground
 * (gta2_view3d_shadow.c), on hand-built maps. Silent unless something fails. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_shadow.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-4f)
#define PI_F 3.14159265358979f
#define CAP 512

/* A map of 256x256 columns, all air but the ones set. */
static uint32_t base[256 * 256], colwords[256];
static uint8_t blocks[12 * 8];
static uint32_t ncw;
static v3d_dmap_t map;
static v3d_shadow_vtx_t v[CAP];
static void map_init(void) {
    memset(base, 0, sizeof base), memset(colwords, 0, sizeof colwords), memset(blocks, 0, sizeof blocks);
    colwords[0] = 0;                                   /* column 0: height 0, all air */
    ncw = 1;
    map.base = base, map.colwords = colwords, map.blocks = blocks, map.nblocks = 8, map.ncol = 256, map.owned = NULL;
}
static void block(int n, int code, int ground) { blocks[12 * n + 11] = (uint8_t)(code << 2 | ground); }
static void column(int x, int y, int height, const int *b) {
    base[y * 256 + x] = ncw;
    colwords[ncw++] = (uint32_t)height;
    for (int z = 0; z < height; z++) colwords[ncw++] = (uint32_t)b[z];
}
/* The same column across x 10..12 at row y. */
static void row(int y, int height, const int *b) { for (int x = 10; x <= 12; x++) column(x, y, height, b); }

/* The test map's ground in block (bx, by) at x, y, by hand; NAN where there is none. */
typedef float (*ground_fn)(int bx, int by, float x, float y);

/* Every triangle lies in one block (its vertices within that block's square), and its corners, the
 * middles of its sides and its centre are at that block's ground plus the lift: the shadow neither
 * sinks into the ground nor floats over it anywhere. Returns the triangles' area seen from above. */
static float check_on_ground(int line, int n, ground_fn g) {
    float area = 0;
    for (int t = 0; t + 2 < n; t += 3) {
        const v3d_shadow_vtx_t *a = &v[t];
        float mx = (a[0].p[0] + a[1].p[0] + a[2].p[0]) / 3, my = (a[0].p[1] + a[1].p[1] + a[2].p[1]) / 3;
        int bx = (int)floorf(mx), by = (int)floorf(my);
        float pts[7][3];
        for (int i = 0; i < 3; i++) {
            memcpy(pts[i], a[i].p, sizeof pts[i]);
            for (int k = 0; k < 3; k++) pts[3 + i][k] = 0.5f * (a[i].p[k] + a[(i + 1) % 3].p[k]);
        }
        for (int k = 0; k < 3; k++) pts[6][k] = (a[0].p[k] + a[1].p[k] + a[2].p[k]) / 3;
        for (int i = 0; i < 7; i++) {
            float want = g(bx, by, pts[i][0], pts[i][1]) + V3D_SHADOW_LIFT;
            int in = pts[i][0] >= bx - 1e-4f && pts[i][0] <= bx + 1 + 1e-4f && pts[i][1] >= by - 1e-4f && pts[i][1] <= by + 1 + 1e-4f;
            if (!(in && fabsf(pts[i][2] - want) < 1e-3f)) {
                fprintf(stderr, "FAIL line %d: triangle %d point %d (%.4f, %.4f, %.4f) in block %d,%d: ground + lift %.4f\n",
                        line, t / 3, i, pts[i][0], pts[i][1], pts[i][2], bx, by, want);
                failures++;
            }
        }
        CHECK(a[0].a == 1 && a[1].a == 1 && a[2].a == 1);
        area += 0.5f * fabsf((a[1].p[0] - a[0].p[0]) * (a[2].p[1] - a[0].p[1]) - (a[2].p[0] - a[0].p[0]) * (a[1].p[1] - a[0].p[1]));
    }
    return area;
}
/* A vertex at y (a block line), and its height there. */
static int has_vertex_at_y(int n, float y, float z) {
    for (int i = 0; i < n; i++) if (NEAR(v[i].p[1], y) && fabsf(v[i].p[2] - z) < 1e-3f) return 1;
    return 0;
}

static float ground_flat(int bx, int by, float x, float y) { (void)x, (void)y; return bx == 10 && by == 10 ? 1.0f : NAN; }

static void test_shadow_flat(void) {
    map_init();
    block(1, 0, 1);                                    /* a flat road block */
    int flat[1] = { 1 };
    column(10, 10, 1, flat);
    /* facing north, wholly in one block: one piece, the rectangle itself, two triangles
     * (front-left, rear-left, rear-right) and (front-left, rear-right, front-right) */
    int n = v3d_shadow_mesh(&map, 10.5f, 10.5f, 1.0f, 0.0f, 0.4f, 0.2f, v, CAP);
    CHECK(n == 6);
    static const int order[6] = { 0, 1, 2, 0, 2, 3 };
    static const float nc[4][2] = { { 10.3f, 10.1f }, { 10.3f, 10.9f }, { 10.7f, 10.9f }, { 10.7f, 10.1f } };
    static const float uv[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 1 }, { 1, 0 } };   /* the texture's top at the front */
    for (int i = 0; i < 6 && n == 6; i++) {
        const float *c = nc[order[i]], *t = uv[order[i]];
        CHECK(NEAR(v[i].p[0], c[0]) && NEAR(v[i].p[1], c[1]) && NEAR(v[i].p[2], 1.01f));
        CHECK(NEAR(v[i].uv[0], t[0]) && NEAR(v[i].uv[1], t[1]));
    }
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_flat), 4 * 0.4f * 0.2f));
    /* facing east (pi/2): the front is +x, its left is -y */
    n = v3d_shadow_mesh(&map, 10.5f, 10.5f, 1.0f, PI_F / 2, 0.4f, 0.2f, v, CAP);
    CHECK(n == 6);
    static const float ec[4][2] = { { 10.9f, 10.3f }, { 10.1f, 10.3f }, { 10.1f, 10.7f }, { 10.9f, 10.7f } };
    for (int i = 0; i < 6 && n == 6; i++) {
        const float *c = ec[order[i]], *t = uv[order[i]];
        CHECK(NEAR(v[i].p[0], c[0]) && NEAR(v[i].p[1], c[1]) && NEAR(v[i].p[2], 1.01f));
        CHECK(NEAR(v[i].uv[0], t[0]) && NEAR(v[i].uv[1], t[1]));
    }
    /* counter-clockwise on the screen (x right, y down): the signed area is negative in y-down maths */
    float a = 0;
    for (int i = 0; i < 4; i++) { int j = (i + 1) % 4; a += ec[i][0] * ec[j][1] - ec[j][0] * ec[i][1]; }
    CHECK(a < 0);
}

/* Rows (x 10..12): y 9 flat at level 1 (ground 2); y 10 a 45 degree ramp at level 1 (code 41, up: the
 * high edge north, -y), ground 2 at y 10 falling to 1 at y 11; y 11 flat at level 0 (ground 1). The
 * crest is the line y = 10, the foot y = 11. */
static float ground_45(int bx, int by, float x, float y) {
    (void)x;
    if (bx < 10 || bx > 12) return NAN;
    return by == 9 ? 2.0f : by == 10 ? 2.0f - (y - 10.0f) : by == 11 ? 1.0f : NAN;
}
static void map_45(void) {
    map_init();
    block(1, 0, 1);
    block(2, 41, 1);
    int top[2] = { 1, 1 }, ramp[2] = { 1, 2 }, foot[1] = { 1 };
    row(9, 2, top), row(10, 2, ramp), row(11, 1, foot);
}

static void test_shadow_slope(void) {
    map_45();
    /* wholly on the ramp, facing up it: one plane, the front at y 10.1 (1.9 up), the rear at 10.9 (1.1) */
    int n = v3d_shadow_mesh(&map, 11.5f, 10.5f, 1.5f, 0.0f, 0.4f, 0.2f, v, CAP);
    CHECK(n == 6);
    CHECK(has_vertex_at_y(n, 10.1f, 1.91f) && has_vertex_at_y(n, 10.9f, 1.11f));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_45), 4 * 0.4f * 0.2f));
}

static void test_shadow_crest_45(void) {
    map_45();
    /* a car's shadow (1.1 x 0.5) across the crest, facing up: one plane would put its middle 0.275
     * block under the crest; here it is cut on y = 10 and bends there */
    int n = v3d_shadow_mesh(&map, 11.5f, 10.0f, 2.0f, 0.0f, 0.55f, 0.25f, v, CAP);
    CHECK(n == 12);
    CHECK(has_vertex_at_y(n, 10.0f, 2.0f + V3D_SHADOW_LIFT));
    CHECK(has_vertex_at_y(n, 9.45f, 2.0f + V3D_SHADOW_LIFT) && has_vertex_at_y(n, 10.55f, 1.45f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_45), 4 * 0.55f * 0.25f));
    /* turned 30 degrees and off the block's middle: over four blocks */
    n = v3d_shadow_mesh(&map, 11.1f, 10.05f, 2.0f, PI_F / 6, 0.55f, 0.25f, v, CAP);
    CHECK(n > 12);
    CHECK(fabsf(check_on_ground(__LINE__, n, ground_45) - 4 * 0.55f * 0.25f) < 1e-3f);
}

static void test_shadow_foot_45(void) {
    map_45();
    /* across the foot (y = 11): one plane would float 0.275 block over it */
    int n = v3d_shadow_mesh(&map, 11.5f, 11.0f, 1.5f, 0.0f, 0.55f, 0.25f, v, CAP);
    CHECK(n == 12);
    CHECK(has_vertex_at_y(n, 11.0f, 1.0f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_45), 4 * 0.55f * 0.25f));
    n = v3d_shadow_mesh(&map, 10.9f, 10.95f, 1.5f, -PI_F / 5, 0.55f, 0.25f, v, CAP);
    CHECK(n > 12);
    CHECK(fabsf(check_on_ground(__LINE__, n, ground_45) - 4 * 0.55f * 0.25f) < 1e-3f);
}

/* A 2-block slope (codes 2 then 1: the high half at y 10, 1.5 to 2; the low half at y 11, 1 to 1.5)
 * between flat ground 2 at y 9 and flat ground 1 at y 12. */
static float ground_2(int bx, int by, float x, float y) {
    (void)x;
    if (bx < 10 || bx > 12) return NAN;
    float fy = y - (float)by;
    return by == 9 ? 2.0f : by == 10 ? 1.5f + 0.5f * (1 - fy) : by == 11 ? 1.0f + 0.5f * (1 - fy) : by == 12 ? 1.0f : NAN;
}
static void test_shadow_crest_2block(void) {
    map_init();
    block(1, 0, 1);
    block(2, 2, 1);
    block(3, 1, 1);
    int top[2] = { 1, 1 }, hi[2] = { 1, 2 }, lo[2] = { 1, 3 }, foot[1] = { 1 };
    row(9, 2, top), row(10, 2, hi), row(11, 2, lo), row(12, 1, foot);
    int n = v3d_shadow_mesh(&map, 11.5f, 10.0f, 2.0f, 0.0f, 0.55f, 0.25f, v, CAP);    /* the crest */
    CHECK(n == 12 && has_vertex_at_y(n, 10.0f, 2.0f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_2), 4 * 0.55f * 0.25f));
    n = v3d_shadow_mesh(&map, 11.5f, 11.0f, 1.5f, 0.0f, 0.55f, 0.25f, v, CAP);    /* the two halves meet: one plane */
    CHECK(n == 12 && has_vertex_at_y(n, 11.0f, 1.5f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_2), 4 * 0.55f * 0.25f));
    n = v3d_shadow_mesh(&map, 11.5f, 12.0f, 1.2f, 0.0f, 0.55f, 0.25f, v, CAP);    /* the foot */
    CHECK(n == 12 && has_vertex_at_y(n, 12.0f, 1.0f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_2), 4 * 0.55f * 0.25f));
    n = v3d_shadow_mesh(&map, 11.2f, 10.1f, 2.0f, 2.5f, 0.55f, 0.25f, v, CAP);    /* turned, at the crest */
    CHECK(n > 12);
    CHECK(fabsf(check_on_ground(__LINE__, n, ground_2) - 4 * 0.55f * 0.25f) < 1e-3f);
}

/* A step: ground 2 at y 9 (level 1), ground 1 at y 10 (level 0). The shadow steps with it. */
static float ground_step(int bx, int by, float x, float y) {
    (void)x, (void)y;
    return bx < 10 || bx > 12 ? NAN : by == 9 ? 2.0f : by == 10 ? 1.0f : NAN;
}
static void test_shadow_step(void) {
    map_init();
    block(1, 0, 1);
    int top[2] = { 1, 1 }, low[1] = { 1 };
    row(9, 2, top), row(10, 1, low);
    int n = v3d_shadow_mesh(&map, 11.5f, 10.0f, 1.9f, 0.0f, 0.55f, 0.25f, v, CAP);
    CHECK(n == 12);
    CHECK(has_vertex_at_y(n, 10.0f, 2.0f + V3D_SHADOW_LIFT) && has_vertex_at_y(n, 10.0f, 1.0f + V3D_SHADOW_LIFT));
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_step), 4 * 0.55f * 0.25f));
}

static void test_shadow_no_ground(void) {
    map_init();
    block(1, 0, 1);
    int flat[1] = { 1 };
    column(10, 10, 1, flat);
    CHECK(v3d_shadow_mesh(&map, 10.5f, 10.5f, 5.0f, 0.0f, 0.4f, 0.2f, v, CAP) == 0);   /* 4 levels up: past the two below z */
    CHECK(v3d_shadow_mesh(&map, 40.5f, 40.5f, 1.0f, 0.0f, 0.4f, 0.2f, v, CAP) == 0);   /* empty columns */
    CHECK(v3d_shadow_mesh(&map, 250.5f, 300.5f, 1.0f, 0.0f, 0.4f, 0.2f, v, CAP) == 0); /* off the map */
    CHECK(v3d_shadow_mesh(&map, 10.5f, 10.5f, 2.9f, 0.0f, 0.4f, 0.2f, v, CAP) == 6);   /* two levels (and a bit) above: still found */
    /* partly past the road's block (x 10.5..11.3): only the part over the road (x up to 11) is left,
     * the rest of the shadow does not go with it */
    int n = v3d_shadow_mesh(&map, 10.9f, 10.5f, 1.0f, PI_F / 2, 0.4f, 0.2f, v, CAP);
    CHECK(n == 6);
    for (int i = 0; i < n; i++) CHECK(v[i].p[0] <= 11.0f + 1e-5f);
    CHECK(NEAR(check_on_ground(__LINE__, n, ground_flat), 0.5f * 0.4f));
    CHECK(v3d_shadow_mesh(&map, 10.5f, 10.5f, 1.0f, 0.0f, 0.4f, 0.2f, v, 5) == -1);    /* no room for its 6 */
    CHECK(v3d_shadow_mesh(&map, 10.5f, 10.5f, 1.0f, 0.0f, 0.0f, 0.2f, v, CAP) == 0);   /* nothing to shade */
    CHECK(v3d_shadow_mesh(&map, 10.5f, 10.5f, 1.0f, NAN, 0.4f, 0.2f, v, CAP) == 0);
}

static void test_skid_helpers(void) {
    /* All 16 GTA2 skidmark object IDs (sub_0049E100) map to their 4 surface kinds; non-skids return NONE. */
    static const int rubber[4] = { 117, 120, 250, 147 };
    static const int oil[4] = { 118, 121, 253, 144 };
    static const int blood[4] = { 116, 119, 249, 146 };
    static const int mud[4] = { 126, 125, 124, 145 };
    for (int i = 0; i < 4; i++) {
        CHECK(v3d_skid_kind(rubber[i]) == V3D_SKID_RUBBER);
        CHECK(v3d_skid_kind(oil[i]) == V3D_SKID_OIL);
        CHECK(v3d_skid_kind(blood[i]) == V3D_SKID_BLOOD);
        CHECK(v3d_skid_kind(mud[i]) == V3D_SKID_MUD);
    }
    CHECK(v3d_skid_kind(0) == V3D_SKID_NONE && v3d_skid_kind(254) == V3D_SKID_NONE && v3d_skid_kind(265) == V3D_SKID_NONE);
    float rgb[3], a = 0;
    v3d_skid_style(V3D_SKID_RUBBER, rgb, &a);
    CHECK(rgb[0] < 0.1f && a > 0.5f);
    v3d_skid_style(V3D_SKID_BLOOD, rgb, &a);
    CHECK(rgb[0] > rgb[1] * 3.0f && a > 0.5f);
    uint8_t px[64 * 64 * 4];
    v3d_skid_tex_fill(px, 64, 64);
    /* Centre is opaque tread; outer horizontal edge (x=0) and end-cap edge (y=0) are softly feathered. */
    CHECK(px[(32 * 64 + 32) * 4 + 3] > 160);
    CHECK(px[(32 * 64 + 0) * 4 + 3] < 40);
    CHECK(px[(0 * 64 + 32) * 4 + 3] < 40);
}

int main(void) {
    test_shadow_flat();
    test_shadow_slope();
    test_shadow_crest_45();
    test_shadow_foot_45();
    test_shadow_crest_2block();
    test_shadow_step();
    test_shadow_no_ground();
    test_skid_helpers();
    if (failures) { fprintf(stderr, "%d failure(s)\n", failures); return 1; }
    return 0;
}
