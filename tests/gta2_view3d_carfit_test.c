/* GTA III cars in GTA2's 3D view: the per-car maths (gta2_view3d_carfit.c)
 * and the map's slope and ground helpers (gta2_view3d_map.c), on numbers
 * and a hand-built map. Silent unless something fails. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_view3d_carfit.h"
#include "gta2_view3d_map.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-4f)
#define PI_F 3.14159265358979f

/* A map of 256x256 columns, all air but the ones set. */
static uint32_t base[256 * 256], colwords[64];
static uint8_t blocks[12 * 8];
static uint32_t ncw;
static v3d_dmap_t map;
static void map_init(void) {
    memset(base, 0, sizeof base), memset(colwords, 0, sizeof colwords), memset(blocks, 0, sizeof blocks);
    colwords[0] = 0;                                   /* column 0: height 0, all air */
    ncw = 1;
    map.base = base, map.colwords = colwords, map.blocks = blocks, map.nblocks = 8, map.ncol = 64, map.owned = NULL;
}
/* Block n: slope code and ground type. */
static void block(int n, int code, int ground) { blocks[12 * n + 11] = (uint8_t)(code << 2 | ground); }
/* Column at x, y: levels 0..height-1 with the blocks given (0 air). */
static void column(int x, int y, int height, const int *b) {
    base[y * 256 + x] = ncw;
    colwords[ncw++] = (uint32_t)height;              /* offset 0 */
    for (int z = 0; z < height; z++) colwords[ncw++] = (uint32_t)b[z];
}

static void test_slope(void) {
    float lo, hi;
    CHECK(v3d_slope(1, &lo, &hi) == 0 && NEAR(lo, 0) && NEAR(hi, 0.5f));
    CHECK(v3d_slope(2, &lo, &hi) == 0 && NEAR(lo, 0.5f) && NEAR(hi, 1));
    CHECK(v3d_slope(8, &lo, &hi) == 3 && NEAR(lo, 0.5f) && NEAR(hi, 1));
    CHECK(v3d_slope(9, &lo, &hi) == 0 && NEAR(lo, 0) && NEAR(hi, 0.125f));
    CHECK(v3d_slope(40, &lo, &hi) == 3 && NEAR(lo, 0.875f) && NEAR(hi, 1));
    CHECK(v3d_slope(41, &lo, &hi) == 0 && NEAR(lo, 0) && NEAR(hi, 1));
    CHECK(v3d_slope(44, &lo, &hi) == 3);
    CHECK(v3d_slope(0, &lo, &hi) == -1 && v3d_slope(45, &lo, &hi) == -1);
}

static void test_ground(void) {
    map_init();
    block(1, 0, 1);                                    /* a flat road block */
    block(2, 41, 1);                                   /* a 45 degree slope, up: high edge north (-y) */
    block(3, 0, 0);                                    /* an air block (a fence's cell) */
    int flat[1] = { 1 }, ramp[2] = { 1, 2 }, fence[2] = { 1, 3 }, tunnel[3] = { 1, 1, 0 };
    column(10, 10, 1, flat);
    column(11, 10, 2, ramp);
    column(12, 10, 2, fence);
    column(13, 10, 3, tunnel);
    float g = -1;
    CHECK(v3d_ground_z(&map, 10.5f, 10.5f, 1.0f, &g) == 0 && NEAR(g, 1));
    CHECK(v3d_ground_z(&map, 11.5f, 10.25f, 1.7f, &g) == 0 && NEAR(g, 1.75f));   /* t = 1 - 0.25 */
    CHECK(v3d_ground_z(&map, 11.5f, 10.9f, 1.1f, &g) == 0 && NEAR(g, 1.1f));
    CHECK(v3d_ground_z(&map, 12.5f, 10.5f, 1.0f, &g) == 0 && NEAR(g, 1));        /* the air block passed over */
    CHECK(v3d_ground_z(&map, 13.5f, 10.5f, 1.0f, &g) == 0 && NEAR(g, 1));        /* a block whose top is past z + 0.5 is not the ground */
    CHECK(v3d_ground_z(&map, 50.5f, 50.5f, 1.0f, &g) == -1);                     /* air */
    CHECK(v3d_ground_z(&map, -1.0f, 5.0f, 1.0f, &g) == -1 && v3d_ground_z(NULL, 1, 1, 1, &g) == -1);
    CHECK(v3d_solid(&map, 11.5f, 10.25f, 1.7f) == 1 && v3d_solid(&map, 11.5f, 10.25f, 1.8f) == 0);  /* the same heights */

    /* A car on the ramp facing north (up the slope): nose up by 45 degrees. Corners are the image's top-left,
     * top-right, bottom-right, bottom-left, and a car's front is its image's bottom edge (see the .h). */
    float c[4][3] = { { 11.6f, 10.7f, 1.5f }, { 11.4f, 10.7f, 1.5f }, { 11.4f, 10.3f, 1.5f }, { 11.6f, 10.3f, 1.5f } };
    v3d_car_place_t p;
    v3d_car_place(c, &p);
    CHECK(NEAR(v3d_car_pitch(&map, &p), PI_F / 4));
    float s[4][3] = { { 11.4f, 10.3f, 1.5f }, { 11.6f, 10.3f, 1.5f }, { 11.6f, 10.7f, 1.5f }, { 11.4f, 10.7f, 1.5f } };
    v3d_car_place(s, &p);                              /* facing south: nose down */
    CHECK(NEAR(v3d_car_pitch(&map, &p), -PI_F / 4));
    float f[4][3] = { { 10.3f, 10.3f, 1 }, { 10.7f, 10.3f, 1 }, { 10.7f, 10.7f, 1 }, { 10.3f, 10.7f, 1 } };
    v3d_car_place(f, &p);
    CHECK(NEAR(v3d_car_pitch(&map, &p), 0));
    CHECK(NEAR(v3d_car_pitch(NULL, &p), 0));
}

static void test_place_matrix(void) {
    float c[4][3] = { { 1, 2, 1 }, { 0, 2, 1 }, { 0, 0, 1 }, { 1, 0, 1 } };   /* facing north (bottom edge at y 0), 1 wide, 2 long */
    v3d_car_place_t p;
    v3d_car_place(c, &p);
    CHECK(NEAR(p.centre[0], 0.5f) && NEAR(p.centre[1], 1) && NEAR(p.centre[2], 1));
    CHECK(NEAR(p.fwd[0], 0) && NEAR(p.fwd[1], -1) && NEAR(p.len, 2) && NEAR(p.width, 1));
    float e[4][3] = { { 0, 1, 0 }, { 0, 0, 0 }, { 2, 0, 0 }, { 2, 1, 0 } };   /* facing east (bottom edge at x 2) */
    v3d_car_place(e, &p);
    CHECK(NEAR(p.fwd[0], 1) && NEAR(p.fwd[1], 0) && NEAR(p.len, 2));

    const float fit[12] = { 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0.5f };   /* scale 2, z + 0.5 */
    float m[16], fwd[2] = { 0, -1 }, pos[3] = { 5, 6, 1 };
    v3d_car_matrix(fit, 0.25f, 0, fwd, pos, m);
    /* model forward (0,1,0) -> north (-y); right (1,0,0) -> east (+x); up -> up; origin at pos + z 0.75 */
    CHECK(NEAR(m[4], 0) && NEAR(m[5], -2) && NEAR(m[6], 0));
    CHECK(NEAR(m[0], 2) && NEAR(m[1], 0) && NEAR(m[2], 0));
    CHECK(NEAR(m[8], 0) && NEAR(m[9], 0) && NEAR(m[10], 2));
    CHECK(NEAR(m[12], 5) && NEAR(m[13], 6) && NEAR(m[14], 1.75f) && NEAR(m[15], 1));
    CHECK(NEAR(m[3], 0) && NEAR(m[7], 0) && NEAR(m[11], 0));
    float east[2] = { 1, 0 };                          /* facing east: right is south (+y) */
    v3d_car_matrix(fit, 0, 0, east, pos, m);
    CHECK(NEAR(m[4], 2) && NEAR(m[5], 0) && NEAR(m[0], 0) && NEAR(m[1], 2));
    v3d_car_matrix(fit, 0, PI_F / 2, fwd, pos, m);   /* pitched straight up: forward is up, up is backwards (south) */
    CHECK(NEAR(m[4], 0) && NEAR(m[5], 0) && NEAR(m[6], 2));
    CHECK(NEAR(m[8], 0) && NEAR(m[9], 2) && NEAR(m[10], 0));
    CHECK(NEAR(m[13], 6.5f) && NEAR(m[14], 1));        /* the 0.5 lift turned backwards with it */
}

/* The whole chain for a car as the game places it: corners -> place -> yaw and matrix. GTA III's model
 * space is +X right, +Y forward (headlights at +Y), +Z up; its driver sits on the left (-X). */
static void map_point(const float m[16], const float p[3], float o[3]) {
    for (int r = 0; r < 3; r++) o[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
}
static void test_heading(void) {
    const float fit[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    const float nose[3] = { 0, 2, 0 }, tail[3] = { 0, -2, 0 }, driver[3] = { -1, 0, 0 }, roof[3] = { 0, 0, 1 };
    float pos[3] = { 0, 0, 0 }, m[16], o[3];
    v3d_car_place_t p;
    /* north: the image's bottom edge (corners 2, 3) on the north side, y 9; top edge at y 11 */
    float n[4][3] = { { 11, 11, 0 }, { 10, 11, 0 }, { 10, 9, 0 }, { 11, 9, 0 } };
    v3d_car_place(n, &p);
    CHECK(NEAR(v3d_car_yaw(p.fwd), 0));
    v3d_car_matrix(fit, 0, 0, p.fwd, p.centre, m);
    map_point(m, nose, o);   CHECK(NEAR(o[0], 10.5f) && NEAR(o[1], 8));    /* the nose north (-y) */
    map_point(m, tail, o);   CHECK(NEAR(o[0], 10.5f) && NEAR(o[1], 12));   /* the taillights south */
    map_point(m, driver, o); CHECK(NEAR(o[0], 9.5f) && NEAR(o[1], 10));    /* the driver west: on the left, not swapped */
    map_point(m, roof, o);   CHECK(NEAR(o[2], 1));                         /* the roof up */
    /* east: the bottom edge on the east side */
    float e[4][3] = { { 9, 11, 0 }, { 9, 10, 0 }, { 11, 10, 0 }, { 11, 11, 0 } };
    v3d_car_place(e, &p);
    CHECK(NEAR(v3d_car_yaw(p.fwd), PI_F / 2));
    v3d_car_matrix(fit, 0, 0, p.fwd, pos, m);
    map_point(m, nose, o);   CHECK(NEAR(o[0], 2) && NEAR(o[1], 0));        /* the nose east */
    map_point(m, driver, o); CHECK(NEAR(o[0], 0) && NEAR(o[1], -1));       /* the driver north: the left of east */
    /* south and west for the yaw's other half */
    float s[4][3] = { { 10, 9, 0 }, { 11, 9, 0 }, { 11, 11, 0 }, { 10, 11, 0 } };
    v3d_car_place(s, &p);
    CHECK(NEAR(fabsf(v3d_car_yaw(p.fwd)), PI_F));
    float w[4][3] = { { 11, 10, 0 }, { 11, 11, 0 }, { 9, 11, 0 }, { 9, 10, 0 } };
    v3d_car_place(w, &p);
    CHECK(NEAR(v3d_car_yaw(p.fwd), -PI_F / 2));
    /* a car moving toward its front (its image's bottom edge), as every moving car did in the game: speed and
     * spin forward; its image turning clockwise from above (a right turn): yaw rate and steer right */
    static v3d_motions_t mt;
    memset(&mt, 0, sizeof mt);
    v3d_motion_t *mo = NULL;
    for (int i = 0; i <= 10; i++) {
        float a = 0.02f * (float)i, ca = cosf(a), sa = sinf(a), cx = 10 + 0.3f * (float)i * sa, cy = 10 - 0.3f * (float)i * ca;
        float q[4][3];
        const float lc[4][2] = { { 0.5f, 1 }, { -0.5f, 1 }, { -0.5f, -1 }, { 0.5f, -1 } };   /* right, back in the car's frame */
        for (int k = 0; k < 4; k++) {   /* car frame (x right, y back) to the world: right (cos, sin), back (-sin, cos) */
            q[k][0] = cx + lc[k][0] * ca - lc[k][1] * sa, q[k][1] = cy + lc[k][0] * sa + lc[k][1] * ca, q[k][2] = 0;
        }
        v3d_car_place(q, &p);
        v3d_motion_frame(&mt);
        mo = v3d_motion_note(&mt, 0x3000, p.centre, v3d_car_yaw(p.fwd), 0.1 * i, 0.3f);
    }
    CHECK(mo && mo->speed > 2.9f && mo->speed < 3.01f);    /* 0.3 blocks a 0.1 s, forward */
    CHECK(mo && mo->spin > 0 && mo->yaw_rate > 0.19f && mo->steer > 0);
}

static void test_motion(void) {
    static v3d_motions_t mt;
    memset(&mt, 0, sizeof mt);
    float pos[2] = { 10, 10 };
    v3d_motion_frame(&mt);
    CHECK(v3d_motion_note(&mt, 0, pos, 0, 0, 0.1f) == NULL);
    v3d_motion_t *e = v3d_motion_note(&mt, 0x1000, pos, 0, 0.0, 0.1f);
    CHECK(e && e->car == 0x1000 && e->speed == 0 && e->spin == 0);
    for (int i = 1; i <= 20; i++) {                    /* north at 5 blocks/s, turning right at 0.1 rad/s */
        v3d_motion_frame(&mt);
        pos[1] = 10 - 0.5f * (float)i;
        e = v3d_motion_note(&mt, 0x1000, pos, 0.01f * (float)i, 0.1 * i, 0.1f);
    }
    /* the heading turns a little while it moves: the speed along it is a hair under 5 */
    CHECK(e->speed > 4.9f && e->speed < 5.001f);
    CHECK(fabsf(e->yaw_rate - 0.1f) < 1e-3f);
    CHECK(e->spin > 0 && e->spin < 2 * PI_F);
    CHECK(e->steer > 0 && NEAR(e->steer, e->yaw_rate * 0.35f));
    v3d_motion_t *same = v3d_motion_note(&mt, 0x1000, pos, 0.2f, e->t, 0.1f);   /* the same game time: unchanged */
    CHECK(same == e && e->speed > 4.9f);
    /* a second car, then the first jumping 3 blocks: a new car in its slot, at rest */
    v3d_motion_t *o = v3d_motion_note(&mt, 0x2000, pos, 0, 2.0, 0.1f);
    CHECK(o && o != e && o->car == 0x2000);
    pos[0] += 3;
    e = v3d_motion_note(&mt, 0x1000, pos, 0.2f, 2.1, 0.1f);
    CHECK(e->car == 0x1000 && e->speed == 0 && e->spin == 0);
    /* backing up while the heading turns right: the wheels steer left */
    for (int i = 1; i <= 20; i++) {
        v3d_motion_frame(&mt);
        float q[2] = { pos[0], pos[1] + 0.2f * (float)i };
        e = v3d_motion_note(&mt, 0x1000, q, 0.2f + 0.01f * (float)i, 2.1 + 0.1 * i, 0.1f);
    }
    CHECK(e->speed < -1.5f && e->steer < 0);
    /* unseen for long: at rest again */
    for (int i = 0; i < V3D_MOTION_AGE + 2; i++) v3d_motion_frame(&mt);
    e = v3d_motion_note(&mt, 0x1000, pos, 0, 50.0, 0.1f);
    CHECK(e->speed == 0);
    /* more cars than slots: the stalest goes */
    for (uint32_t k = 1; k <= V3D_MOTION_N + 4; k++) {
        v3d_motion_frame(&mt);
        CHECK(v3d_motion_note(&mt, 0x10000 + k * 16, pos, 0, 60.0, 0.1f) != NULL);
    }
}

static void test_roof(void) {
    enum { W = 6, H = 5 };
    uint32_t img[W * H];
    uint8_t key[W * H];
    for (int i = 0; i < W * H; i++) img[i] = 0xFF000000u, key[i] = 0;   /* the outline: black */
    for (int y = 1; y < 4; y++)
        for (int x = 1; x < 5; x++) img[y * W + x] = (x + y) & 1 ? 0xFFC81010u : 0xFFCC1414u;   /* red, one bin */
    img[1 * W + 1] = 0xFF2020F0u;                       /* a blue texel */
    img[2 * W + 2] = 0x40FFFFFFu;                       /* see-through */
    img[3 * W + 3] = 0xFF00FF00u, key[3 * W + 3] = 1;   /* keyed */
    uint16_t *hist = calloc(V3D_ROOF_BINS, sizeof *hist);
    uint8_t rgb[3] = { 1, 2, 3 };
    int n = v3d_roof_rgb(img, key, W, 0, 0, W, H, hist, rgb);
    CHECK(n == 9);                                     /* 12 inner, less the blue, the see-through and the keyed */
    CHECK(rgb[0] >= 0xC8 && rgb[0] <= 0xCC && rgb[1] >= 0x10 && rgb[1] <= 0x14 && rgb[2] >= 0x10 && rgb[2] <= 0x14);
    int clean = 1;
    for (int i = 0; i < V3D_ROOF_BINS; i++) clean &= hist[i] == 0;
    CHECK(clean);
    /* a sub-rect; then only black: black it is */
    n = v3d_roof_rgb(img, NULL, W, 0, 0, W, 1, hist, rgb);
    CHECK(n == W && rgb[0] == 0 && rgb[1] == 0 && rgb[2] == 0);
    for (int i = 0; i < W * H; i++) img[i] = 0;        /* nothing shows */
    rgb[0] = 7;
    CHECK(v3d_roof_rgb(img, NULL, W, 0, 0, W, H, hist, rgb) == 0 && rgb[0] == 7);
    CHECK(v3d_roof_rgb(NULL, NULL, W, 0, 0, W, H, hist, rgb) == 0);
    free(hist);
}

static void test_extra(void) {
    CHECK(v3d_car_extra(0x100, 3) == 1);               /* 16 % 3 */
    CHECK(v3d_car_extra(0x252E2AB0u, 2) == (int)((0x252E2AB0u >> 4) % 2));
    CHECK(v3d_car_extra(0x1234, 1) == 0 && v3d_car_extra(0x1234, 0) == -1);
}

/* The doors' shown openings start unset (-1) for a new car, are kept between notes, survive a jump of exactly 2 blocks
 * (the restart is strictly over 2) and are unset again by a 2.5-block jump; a car noted without wheels (radius 0)
 * never spins. v3d_motion_find gives the entry without noting it. */
static void test_motion_door_reset(void) {
    static v3d_motions_t mt;
    memset(&mt, 0, sizeof mt);
    float pos[2] = { 10, 10 };
    v3d_motion_frame(&mt);
    CHECK(v3d_motion_find(&mt, 0x1000) == NULL && v3d_motion_find(&mt, 0) == NULL);
    v3d_motion_t *e = v3d_motion_note(&mt, 0x1000, pos, 0, 0.0, 0);
    CHECK(e && v3d_motion_find(&mt, 0x1000) == e);
    for (int g = 0; g < 4; g++) CHECK(e && e->door[g] == -1);   /* a new car */
    for (int g = 0; g < 4; g++) e->door[g] = 0.5f;
    v3d_motion_frame(&mt);
    pos[1] -= 0.5f;                                    /* north, 0.5 blocks in 0.1 s */
    e = v3d_motion_note(&mt, 0x1000, pos, 0, 0.1, 0);
    for (int g = 0; g < 4; g++) CHECK(e->door[g] == 0.5f);   /* kept between notes */
    CHECK(e->speed > 0 && e->spin == 0);               /* moving, no wheels: no spin */
    v3d_motion_frame(&mt);
    pos[1] -= 2.0f;                                    /* exactly 2 blocks: not a restart */
    e = v3d_motion_note(&mt, 0x1000, pos, 0, 0.2, 0);
    for (int g = 0; g < 4; g++) CHECK(e->door[g] == 0.5f);
    v3d_motion_frame(&mt);
    pos[1] -= 2.5f;                                    /* 2.5 blocks: another car in the slot */
    e = v3d_motion_note(&mt, 0x1000, pos, 0, 0.3, 0);
    for (int g = 0; g < 4; g++) CHECK(e->door[g] == -1);
    /* a second car in a free slot: unset too */
    v3d_motion_t *o = v3d_motion_note(&mt, 0x2000, pos, 0, 0.3, 0);
    for (int g = 0; g < 4; g++) CHECK(o && o != e && o->door[g] == -1);
}

/* The two layouts: a 3x4 row-major (r[row * 4 + col]) as a column-major 4x4 (o[col * 4 + row], the bottom row 0 0 0 1)
 * and back. */
static void test_mat_layouts(void) {
    const float r[12] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };
    float o[16], back[12];
    v3d_mat44_of_rows34(r, o);
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 4; col++) CHECK(o[col * 4 + row] == r[row * 4 + col]);
    CHECK(o[3] == 0 && o[7] == 0 && o[11] == 0 && o[15] == 1);
    CHECK(o[12] == 4 && o[13] == 8 && o[14] == 12);  /* the translation, column 3 */
    v3d_rows34_of_mat44(o, back);
    for (int i = 0; i < 12; i++) CHECK(back[i] == r[i]);
    /* a car matrix (column-major) to rows and back: the same 4x4, and the same point moved */
    float fit[12] = { 0.2f, 0, 0, 0.01f, 0, 0.2f, 0, -0.02f, 0, 0, 0.2f, 0.03f }, fwd[2] = { 0.6f, 0.8f }, pos[3] = { 10, 20, 2 };
    float m[16], m34[12], m2[16], p[3] = { 0.4f, -0.9f, 0.3f }, a[3], b[3];
    v3d_car_matrix(fit, 0.05f, 0.1f, fwd, pos, m);
    v3d_rows34_of_mat44(m, m34);
    v3d_mat44_of_rows34(m34, m2);
    for (int i = 0; i < 16; i++) CHECK(m2[i] == m[i]);
    for (int k = 0; k < 3; k++) {
        a[k] = m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k];
        b[k] = m34[k * 4] * p[0] + m34[k * 4 + 1] * p[1] + m34[k * 4 + 2] * p[2] + m34[k * 4 + 3];
        CHECK(NEAR(a[k], b[k]));
    }
}

int main(void) {
    test_slope();
    test_ground();
    test_place_matrix();
    test_heading();
    test_motion();
    test_motion_door_reset();
    test_mat_layouts();
    test_roof();
    test_extra();
    if (failures) { fprintf(stderr, "gta2_view3d_carfit: %d failure(s)\n", failures); return 1; }
    return 0;
}
