/* The car lights' rules (gta2_view3d_carlight.c): which delta bits are lit lamps, and where a lamp sits on the GTA III
 * model. Silent unless something fails. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_cars3d.h"
#include "gta2_view3d_carlight.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-6f)
#define BIT(n) (1u << (n))
#define CL(n) (1u << (n))

/* each bit gives its light, and nothing else */
static void test_lit_bits(void) {
    static const struct { int bit; int light; } t[] = {
        { 6, V3D_CL_HEAD_L }, { 23, V3D_CL_HEAD_R }, { 5, V3D_CL_BRAKE_L }, { 22, V3D_CL_BRAKE_R },
        { 15, V3D_CL_ROOF_A }, { 16, V3D_CL_ROOF_B }, { 17, V3D_CL_REAR_R }, { 18, V3D_CL_REAR_L },
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        CHECK(v3d_carlight_lit(BIT(t[i].bit), 12, 0) == CL(t[i].light));
        CHECK(v3d_carlight_lit(BIT(t[i].bit), -1, 0) == CL(t[i].light));   /* a key past 255: no model, every light */
    }
    uint32_t all = BIT(5) | BIT(6) | BIT(15) | BIT(16) | BIT(17) | BIT(18) | BIT(22) | BIT(23);
    CHECK(v3d_carlight_lit(all, 12, 0) == (1u << V3D_CL_N) - 1);
    /* the dents, the windscreen and the doors' frames are no light */
    uint32_t other = 0x1Fu | BIT(7) | BIT(8) | BIT(9) | BIT(10) | BIT(11) | BIT(12) | BIT(13) | BIT(14) | BIT(19) | BIT(20) |
                     BIT(21) | BIT(24) | BIT(25) | BIT(26) | BIT(27) | BIT(28) | BIT(29) | BIT(30) | BIT(31);
    CHECK(v3d_carlight_lit(other, 12, 0) == 0);
    CHECK(v3d_carlight_lit(0, 12, 0) == 0);
}

/* The pop-up model (CARI +0x0D & 2; model 46 in wil), by the trace (cardetail Task 1, ruling CD1): its lit lamp is
 * 6/23 like every model's; 11..14/28..31 are the lamp rising (and the doors 2/3 frames on any other model), never a
 * light. No pop-up flag is needed for it (CD5). */
static void test_lit_popup(void) {
    uint32_t heads = CL(V3D_CL_HEAD_L) | CL(V3D_CL_HEAD_R);
    CHECK(v3d_carlight_lit(BIT(11) | BIT(28), 46, 0) == 0);
    for (int b = 11; b <= 14; b++) CHECK(v3d_carlight_lit(BIT(b) | BIT(b + 17), 46, 0) == 0);
    CHECK(v3d_carlight_lit(BIT(6) | BIT(23), 46, 0) == heads);
    CHECK(v3d_carlight_lit(BIT(6), 46, 0) == CL(V3D_CL_HEAD_L));
}

/* the mask is the truth: a front-left dent the game drew without bit 6 is a broken lamp */
static void test_lit_broken(void) {
    uint32_t m = G3C_DENT_FL | BIT(23) | BIT(5) | BIT(22);
    uint32_t lit = v3d_carlight_lit(m, 18, 0);
    CHECK(!(lit & CL(V3D_CL_HEAD_L)));
    CHECK(lit == (CL(V3D_CL_HEAD_R) | CL(V3D_CL_BRAKE_L) | CL(V3D_CL_BRAKE_R)));
}

/* Not a light (the trace, cardetail Task 1): model 19's 11..20 are a display, so all its ROOF and REAR; a roof-decal
 * model's 15 (CARI +0x0C & 0x40, model not 19: the TV van's dish, model 67 in wil) is the decal, by the flag and not by
 * a model list, so any style's decal model; its 16 (the siren's phase B, CD4) stays a light. */
static void test_lit_not_light(void) {
    uint32_t r = BIT(15) | BIT(16) | BIT(17) | BIT(18);
    uint32_t roof_rear = CL(V3D_CL_ROOF_A) | CL(V3D_CL_ROOF_B) | CL(V3D_CL_REAR_R) | CL(V3D_CL_REAR_L);
    CHECK(v3d_carlight_lit(r, 19, 0) == 0);
    CHECK(v3d_carlight_lit(r, 19, 0x40) == 0);
    CHECK(v3d_carlight_lit(r | BIT(6) | BIT(5), 19, 0) == (CL(V3D_CL_HEAD_L) | CL(V3D_CL_BRAKE_L)));
    CHECK(v3d_carlight_lit(r, 67, 0x40) == (CL(V3D_CL_ROOF_B) | CL(V3D_CL_REAR_R) | CL(V3D_CL_REAR_L)));
    CHECK(v3d_carlight_lit(r, 12, 0x40) == (CL(V3D_CL_ROOF_B) | CL(V3D_CL_REAR_R) | CL(V3D_CL_REAR_L)));   /* any decal model */
    CHECK(v3d_carlight_lit(r, 67, 0) == roof_rear);    /* no flag (another style's 67): its 15 is a light */
    CHECK(v3d_carlight_lit(r, 68, 0) == roof_rear);    /* the van: the same sprite as 67, no flag */
    CHECK(v3d_carlight_lit(r, 56, 0x20) == roof_rear); /* the for-hire light, 0x20, is a light */
    CHECK(v3d_carlight_lit(r, 63, 0x04) == roof_rear); /* the roof lights with the headlights, 0x04, too */
    CHECK(v3d_carlight_lit(r, 34, 0x80) == roof_rear); /* the rear emergency lights, 0x80, too */
    CHECK(v3d_carlight_lit(r, 67, 0xBF) == roof_rear); /* every flag but the decal's */
    CHECK(v3d_carlight_lit(r, -1, 0x40) == (CL(V3D_CL_ROOF_B) | CL(V3D_CL_REAR_R) | CL(V3D_CL_REAR_L)));
    CHECK(v3d_carlight_not_light(19, 0) == roof_rear && v3d_carlight_not_light(19, 0x40) == roof_rear);
    CHECK(v3d_carlight_not_light(67, 0x40) == CL(V3D_CL_ROOF_A) && v3d_carlight_not_light(67, 0xFF) == CL(V3D_CL_ROOF_A));
    CHECK(v3d_carlight_not_light(67, 0) == 0 && v3d_carlight_not_light(12, 0) == 0 && v3d_carlight_not_light(-1, 0) == 0 &&
          v3d_carlight_not_light(256, 0) == 0 && v3d_carlight_not_light(12, 0xBF) == 0);
}

/* each light's delta bit; the roof and rear ones are their delta's number in the style (bits under 22 are unmirrored) */
static void test_bit(void) {
    CHECK(v3d_carlight_bit(V3D_CL_HEAD_L) == 6 && v3d_carlight_bit(V3D_CL_HEAD_R) == 23);
    CHECK(v3d_carlight_bit(V3D_CL_BRAKE_L) == 5 && v3d_carlight_bit(V3D_CL_BRAKE_R) == 22);
    CHECK(v3d_carlight_bit(V3D_CL_ROOF_A) == 15 && v3d_carlight_bit(V3D_CL_ROOF_B) == 16);
    CHECK(v3d_carlight_bit(V3D_CL_REAR_R) == 17 && v3d_carlight_bit(V3D_CL_REAR_L) == 18);
    CHECK(v3d_carlight_bit(-1) == -1 && v3d_carlight_bit(V3D_CL_N) == -1);
}

static void model(g3c_model_t *m, int head, int tail) {
    memset(m, 0, sizeof *m);
    m->has_headlights = head, m->has_taillights = tail;
    m->headlights[0] = 0.74f, m->headlights[1] = 2.10f, m->headlights[2] = 0.11f;
    m->taillights[0] = -0.70f, m->taillights[1] = -2.30f, m->taillights[2] = 0.25f;   /* a side as given: either sign */
}

static int at(const float p[3], float x, float y, float z) { return NEAR(p[0], x) && NEAR(p[1], y) && NEAR(p[2], z); }

static void test_point_side(void) {
    g3c_model_t m;
    float p[3];
    model(&m, 1, 1);
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_L, 0, p) == 1 && at(p, -0.74f, 2.10f, 0.11f));
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_R, 0, p) == 1 && at(p, 0.74f, 2.10f, 0.11f));
    CHECK(v3d_carlight_point(&m, V3D_CL_BRAKE_L, 0, p) == 1 && at(p, -0.70f, -2.30f, 0.25f));
    CHECK(v3d_carlight_point(&m, V3D_CL_BRAKE_R, 0, p) == 1 && at(p, 0.70f, -2.30f, 0.25f));
    m.headlights[0] = -0.74f;                        /* the given side's sign does not matter */
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_L, 0, p) == 1 && at(p, -0.74f, 2.10f, 0.11f));
    /* the roof and rear lights have no dummy (Task 6 takes them from GTA2's picture), nor a light out of range */
    CHECK(v3d_carlight_point(&m, V3D_CL_ROOF_A, 0, p) == 0 && v3d_carlight_point(&m, V3D_CL_REAR_L, 0, p) == 0);
    CHECK(v3d_carlight_point(&m, -1, 0, p) == 0 && v3d_carlight_point(&m, V3D_CL_N, 0, p) == 0);
    CHECK(v3d_carlight_point(NULL, V3D_CL_HEAD_L, 0, p) == 0);
}

/* a flipped entry turns the model half a turn: the car's front lights are the model's taillights, its left the +x */
static void test_point_flip(void) {
    g3c_model_t m;
    float p[3];
    model(&m, 1, 1);
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_L, 1, p) == 1 && at(p, 0.70f, -2.30f, 0.25f));
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_R, 1, p) == 1 && at(p, -0.70f, -2.30f, 0.25f));
    CHECK(v3d_carlight_point(&m, V3D_CL_BRAKE_L, 1, p) == 1 && at(p, 0.74f, 2.10f, 0.11f));
    CHECK(v3d_carlight_point(&m, V3D_CL_BRAKE_R, 1, p) == 1 && at(p, -0.74f, 2.10f, 0.11f));
}

static void test_point_missing(void) {
    g3c_model_t m;
    float p[3] = { 9, 9, 9 };
    model(&m, 1, 0);
    CHECK(v3d_carlight_point(&m, V3D_CL_BRAKE_L, 0, p) == 0 && v3d_carlight_point(&m, V3D_CL_BRAKE_R, 0, p) == 0);
    CHECK(at(p, 9, 9, 9));                           /* out untouched */
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_L, 0, p) == 1);
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_L, 1, p) == 0);   /* flipped, the front lights are the missing taillights */
    model(&m, 0, 1);
    CHECK(v3d_carlight_point(&m, V3D_CL_HEAD_R, 0, p) == 0 && v3d_carlight_point(&m, V3D_CL_BRAKE_R, 1, p) == 0);
}

/* a lamp's corona intensity: the frame's brightness times the car's fade, the brake's times its gain; 0 (nothing
 * queued, nothing counted) for a faded-out car, a dark frame, a bad number or no light */
static void test_intensity(void) {
    CHECK(NEAR(v3d_carlight_intensity(V3D_CL_HEAD_L, 0.5f, 0.8f), 0.4f));
    CHECK(NEAR(v3d_carlight_intensity(V3D_CL_HEAD_R, 1.0f, 1.0f), 1.0f));
    CHECK(NEAR(v3d_carlight_intensity(V3D_CL_BRAKE_L, 0.5f, 0.8f), 0.4f * V3D_CL_BRAKE_GAIN));
    CHECK(NEAR(v3d_carlight_intensity(V3D_CL_BRAKE_R, 0.3f, 1.0f), 0.3f * V3D_CL_BRAKE_GAIN));
    CHECK(v3d_carlight_intensity(V3D_CL_HEAD_L, 0.3f, 0.0f) == 0);   /* outside the draw rectangle: alpha 0 */
    CHECK(v3d_carlight_intensity(V3D_CL_BRAKE_L, 0.3f, 0.0f) == 0);
    CHECK(v3d_carlight_intensity(V3D_CL_HEAD_L, 0.0f, 1.0f) == 0);
    CHECK(v3d_carlight_intensity(V3D_CL_HEAD_L, 0.3f, -0.5f) == 0);
    CHECK(v3d_carlight_intensity(V3D_CL_HEAD_L, NAN, 1.0f) == 0 && v3d_carlight_intensity(V3D_CL_HEAD_L, 1.0f, NAN) == 0);
    CHECK(v3d_carlight_intensity(-1, 1, 1) == 0 && v3d_carlight_intensity(V3D_CL_N, 1, 1) == 0);
    /* the roof and rear lights: the car's fade alone, at any hour (GTA III's sirens show at noon: not dimmed by day) */
    for (int l = V3D_CL_ROOF_A; l <= V3D_CL_REAR_L; l++) {
        CHECK(NEAR(v3d_carlight_intensity(l, 0.3f, 0.8f), 0.8f));
        CHECK(NEAR(v3d_carlight_intensity(l, 1.0f, 1.0f), 1.0f));
        CHECK(NEAR(v3d_carlight_intensity(l, 0.0f, 1.0f), 1.0f));   /* whatever the frame's brightness */
        CHECK(v3d_carlight_intensity(l, 1.0f, 0.0f) == 0 && v3d_carlight_intensity(l, 1.0f, NAN) == 0);
    }
}

/* ---- the roof and rear lights' place and colour, from GTA2's own picture of the car (Task 6) ---- */

/* A run picture: runs of a u16 offset (from the end of the run before, pitch 256), a u8 length and that many pixels. */
static uint32_t run(uint8_t *p, uint32_t at, uint16_t off, uint8_t len, uint8_t first) {
    p[at] = (uint8_t)(off & 0xFF), p[at + 1] = (uint8_t)(off >> 8), p[at + 2] = len;
    for (uint8_t i = 0; i < len; i++) p[at + 3 + i] = (uint8_t)(first + i);
    return at + 3u + len;
}

/* Two runs, 6 pixels: (2,1) (3,1) (4,1) then (1,2) (2,2) (3,2); the centroid at pixel centres is (3, 2). Mirrored (the
 * bits from 22, applied across the sprite's width as sub_004C02D0 does) the same runs land at w-1-x: the centroid's x is
 * w - 3. */
static void test_delta_centroid(void) {
    uint8_t p[32];
    uint32_t n = run(p, 0, 0x0102, 3, 1);
    n = run(p, n, 0x0201 - 0x0105, 3, 4);           /* the cursor is at (5,1) after the first run */
    float c[2] = { -1, -1 };
    CHECK(v3d_delta_centroid(p, n, 10, 4, 0, c) == 6 && NEAR(c[0], 3.0f) && NEAR(c[1], 2.0f));
    CHECK(v3d_delta_centroid(p, n, 10, 4, 1, c) == 6 && NEAR(c[0], 10.0f - 3.0f) && NEAR(c[1], 2.0f));
    CHECK(v3d_delta_centroid(p, n, 8, 3, 1, c) == 6 && NEAR(c[0], 8.0f - 3.0f) && NEAR(c[1], 2.0f));
    /* a run that crosses rows by its offset alone: one pixel at (0,3) */
    uint8_t q[8];
    uint32_t m = run(q, 0, 0x0300, 1, 9);
    CHECK(v3d_delta_centroid(q, m, 10, 4, 0, c) == 1 && NEAR(c[0], 0.5f) && NEAR(c[1], 3.5f));
    CHECK(v3d_delta_centroid(q, m, 10, 4, 1, c) == 1 && NEAR(c[0], 9.5f) && NEAR(c[1], 3.5f));
    /* no runs: no pixel, out untouched */
    c[0] = c[1] = 7;
    CHECK(v3d_delta_centroid(p, 0, 10, 4, 0, c) == 0 && NEAR(c[0], 7) && NEAR(c[1], 7));
}

/* malformed runs, or a pixel outside w x h, are not read: -1 */
static void test_delta_malformed(void) {
    uint8_t p[32];
    float c[2];
    uint32_t n = run(p, 0, 0x0102, 3, 1);
    CHECK(v3d_delta_centroid(p, n - 1, 10, 4, 0, c) == -1);   /* the run's last pixel cut off */
    CHECK(v3d_delta_centroid(p, 2, 10, 4, 0, c) == -1);       /* a header cut off */
    CHECK(v3d_delta_colour(p, n - 1, (const uint32_t[256]){ 0 }, (uint8_t[3]){ 0 }) == -1);
    CHECK(v3d_delta_colour(p, 2, (const uint32_t[256]){ 0 }, (uint8_t[3]){ 0 }) == -1);
    CHECK(v3d_delta_centroid(p, n, 4, 4, 0, c) == -1);        /* x 4 is past w 4 */
    CHECK(v3d_delta_centroid(p, n, 5, 4, 0, c) == 3);         /* w 5: inside */
    CHECK(v3d_delta_centroid(p, n, 5, 1, 0, c) == -1);        /* y 1 is past h 1 */
    CHECK(v3d_delta_centroid(p, n, 4, 4, 1, c) == -1);        /* mirrored too */
    uint8_t q[8];
    uint32_t m = run(q, 0, 0x0400, 1, 9);                      /* row 4 of a 4-row sprite */
    CHECK(v3d_delta_centroid(q, m, 10, 4, 0, c) == -1);
    CHECK(v3d_delta_centroid(p, n, 0, 4, 0, c) == -1 && v3d_delta_centroid(p, n, 10, 0, 0, c) == -1);
}

/* of 8 pixels, the brightest quarter (2) set the mean colour; the palette as 0x00RRGGBB (PPAL's B, G, R bytes) */
static void test_delta_colour(void) {
    uint32_t pal[256];
    for (int i = 0; i < 256; i++) pal[i] = 0x00101010u;
    pal[1] = 0x00200000u, pal[2] = 0x00002000u, pal[3] = 0x00000020u, pal[4] = 0x00303030u;
    pal[5] = 0x00FF2010u;                            /* red: the brightest two */
    pal[6] = 0x00E06030u;
    pal[7] = 0x00404040u, pal[8] = 0x00505050u;
    uint8_t p[16];
    uint32_t n = run(p, 0, 0x0000, 8, 1);            /* pixels 1..8 */
    uint8_t rgb[3] = { 0 };
    CHECK(v3d_delta_colour(p, n, pal, rgb) == 8);
    CHECK(rgb[0] == (0xFF + 0xE0 + 1) / 2 && rgb[1] == (0x20 + 0x60) / 2 && rgb[2] == (0x10 + 0x30) / 2);
    /* 3 pixels: at least one, the brightest */
    uint32_t m = run(p, 0, 0x0000, 3, 6);            /* pixels 6, 7, 8 */
    CHECK(v3d_delta_colour(p, m, pal, rgb) == 3 && rgb[0] == 0xE0 && rgb[1] == 0x60 && rgb[2] == 0x30);
    /* the same index twice counts twice: 4 pixels, the quarter is one */
    uint8_t q[8] = { 0, 0, 4, 5, 5, 1, 2 };
    CHECK(v3d_delta_colour(q, 7, pal, rgb) == 4 && rgb[0] == 0xFF && rgb[1] == 0x20 && rgb[2] == 0x10);
    rgb[0] = 9;
    CHECK(v3d_delta_colour(p, 0, pal, rgb) == 0 && rgb[0] == 9);   /* no pixel: out untouched */
}

static void box_model(g3c_model_t *m) {
    memset(m, 0, sizeof *m);
    m->bbox_min[0] = -1.0f, m->bbox_min[1] = -2.0f, m->bbox_min[2] = 0.0f;
    m->bbox_max[0] = 1.0f, m->bbox_max[1] = 2.0f, m->bbox_max[2] = 1.5f;
}

/* image pixels to the model's x, y over its box: the image's bottom is the front (+y), its +x the car's left (-x) */
static void test_delta_to_model(void) {
    g3c_model_t m;
    box_model(&m);
    const float whole[4] = { 0, 0, 1, 1 };
    float o[2];
    v3d_delta_to_model((const float[2]){ 9.5f, 19.5f }, 10, 20, whole, &m, o);   /* the bottom-right pixel */
    CHECK(o[1] > 0 && o[0] < 0);
    CHECK(NEAR(o[1], -2.0f + 0.975f * 4.0f) && NEAR(o[0], -0.45f * 2.0f));
    v3d_delta_to_model((const float[2]){ 5.0f, 10.0f }, 10, 20, whole, &m, o);   /* the centre */
    CHECK(NEAR(o[0], 0.0f) && NEAR(o[1], 0.0f));
    v3d_delta_to_model((const float[2]){ 0.0f, 0.0f }, 10, 20, whole, &m, o);    /* the top-left corner: rear, +x */
    CHECK(NEAR(o[0], 1.0f) && NEAR(o[1], -2.0f));
    /* the part that shows: its edges are the box's */
    const float part[4] = { 0.1f, 0.25f, 0.9f, 0.75f };
    v3d_delta_to_model((const float[2]){ 9.0f, 15.0f }, 10, 20, part, &m, o);   /* s 0.9, t 0.75: the part's bottom right */
    CHECK(NEAR(o[0], -1.0f) && NEAR(o[1], 2.0f));
    v3d_delta_to_model((const float[2]){ 5.0f, 10.0f }, 10, 20, part, &m, o);
    CHECK(NEAR(o[0], 0.0f) && NEAR(o[1], 0.0f));
    /* a box off centre: the centre maps to the box's centre */
    m.bbox_min[0] = 0.0f, m.bbox_max[0] = 3.0f, m.bbox_min[1] = 1.0f, m.bbox_max[1] = 5.0f;
    v3d_delta_to_model((const float[2]){ 5.0f, 10.0f }, 10, 20, whole, &m, o);
    CHECK(NEAR(o[0], 1.5f) && NEAR(o[1], 3.0f));
}

/* A horizontal quad (two triangles) at z over [x0,x1] x [y0,y1], appended to the part's vertices and indices. */
static void quad(g3c_part_t *pt, g3c_vertex_t *v, uint16_t *ix, float x0, float y0, float x1, float y1, float z0, float z1) {
    uint16_t b = (uint16_t)pt->nverts;
    const float q[4][3] = { { x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z1 }, { x0, y1, z1 } };
    for (int k = 0; k < 4; k++) {
        memset(&v[b + k], 0, sizeof v[b + k]);
        memcpy(v[b + k].pos, q[k], sizeof q[k]);
    }
    const uint16_t t[6] = { 0, 1, 2, 0, 2, 3 };
    for (int k = 0; k < 6; k++) ix[pt->nidx + k] = (uint16_t)(b + t[k]);
    pt->nverts += 4, pt->nidx += 6;
}

static void part_init(g3c_part_t *pt, const char *name, g3c_vertex_t *v, uint16_t *ix, g3c_sub_t *subs, float dz) {
    memset(pt, 0, sizeof *pt);
    snprintf(pt->name, sizeof pt->name, "%s", name);
    pt->m[0] = pt->m[5] = pt->m[10] = 1.0f, pt->m[11] = dz;   /* part-to-model: up dz */
    pt->pair = -1, pt->verts = v, pt->idx = ix, pt->subs = subs;
}

static void sub_add(g3c_part_t *pt, uint32_t first, uint32_t count, uint32_t tex, uint8_t alpha) {
    g3c_sub_t *s = &pt->subs[pt->nsub++];
    memset(s, 0, sizeof *s);
    s->first = first, s->count = count, s->tex = tex, s->rgba[0] = s->rgba[1] = s->rgba[2] = 200, s->rgba[3] = alpha;
}

/* The top of the solid intact mesh: a two-level box (a bonnet level at 0.5 over the whole, the roof at 1.2 over the
 * middle, a wall standing between them), the part moved up 0.1; above the roof a see-through sub-mesh (material alpha),
 * one whose texture has alpha (left out only with the cache at hand), an extra, and a dented side unpaired, all left
 * out. */
static void test_top_z(void) {
    g3c_vertex_t v0[16], v1[16], v2[8], v3[8];
    uint16_t i0[24], i1[24], i2[12], i3[12];
    g3c_sub_t s0[4], s1[4], s2[2], s3[2];
    g3c_part_t parts[4];
    part_init(&parts[0], "chassis_hi", v0, i0, s0, 0.1f);
    quad(&parts[0], v0, i0, -1, -2, 1, 2, 0.5f, 0.5f);         /* the bonnet level */
    quad(&parts[0], v0, i0, -0.5f, -0.5f, 0.5f, 0.5f, 1.2f, 1.2f);   /* the roof */
    sub_add(&parts[0], 0, 12, G3C_NO_TEXTURE, 255);
    /* a wall: a quad standing up (no area seen from above), at x 0.5 */
    {
        uint16_t b = (uint16_t)parts[0].nverts;
        const float q[4][3] = { { 0.5f, -0.5f, 0.5f }, { 0.5f, 0.5f, 0.5f }, { 0.5f, 0.5f, 1.2f }, { 0.5f, -0.5f, 1.2f } };
        for (int k = 0; k < 4; k++) memset(&v0[b + k], 0, sizeof v0[b + k]), memcpy(v0[b + k].pos, q[k], sizeof q[k]);
        const uint16_t t[6] = { 0, 1, 2, 0, 2, 3 };
        for (int k = 0; k < 6; k++) i0[parts[0].nidx + k] = (uint16_t)(b + t[k]);
        parts[0].nverts += 4, parts[0].nidx += 6;
        sub_add(&parts[0], 12, 6, G3C_NO_TEXTURE, 255);
    }
    /* see-through above the roof: a material alpha under 255, and a texture with alpha */
    part_init(&parts[1], "windscreen_hi", v1, i1, s1, 0.0f);
    quad(&parts[1], v1, i1, -0.4f, -0.4f, 0.4f, 0.4f, 2.0f, 2.0f);
    quad(&parts[1], v1, i1, -0.3f, -0.3f, 0.3f, 0.3f, 3.0f, 3.0f);
    sub_add(&parts[1], 0, 6, G3C_NO_TEXTURE, 128);
    sub_add(&parts[1], 6, 6, 0, 255);                          /* texture 0: has alpha */
    part_init(&parts[2], "extra1", v2, i2, s2, 0.0f);
    quad(&parts[2], v2, i2, -0.4f, -0.4f, 0.4f, 0.4f, 5.0f, 5.0f);
    sub_add(&parts[2], 0, 6, G3C_NO_TEXTURE, 255);
    part_init(&parts[3], "bonnet_hi_dam", v3, i3, s3, 0.0f);
    parts[3].dam = 1;                                          /* unpaired dented side: never drawn intact */
    quad(&parts[3], v3, i3, -0.4f, -0.4f, 0.4f, 0.4f, 4.0f, 4.0f);
    sub_add(&parts[3], 0, 6, G3C_NO_TEXTURE, 255);
    g3c_model_t m;
    box_model(&m);
    m.nparts = 4, m.parts = parts;
    g3c_texture_t tex[1];
    memset(tex, 0, sizeof tex);
    tex[0].flags = 1;                                          /* has alpha */
    g3c_cache_t c;
    memset(&c, 0, sizeof c);
    c.ntextures = 1, c.textures = tex;
    float z = -1;
    CHECK(v3d_model_top_z(&c, &m, 0.0f, 0.0f, &z) == 1 && NEAR(z, 1.3f));      /* the roof, moved up 0.1 */
    CHECK(v3d_model_top_z(&c, &m, 0.1f, -0.2f, &z) == 1 && NEAR(z, 1.3f));
    CHECK(v3d_model_top_z(&c, &m, 0.8f, 1.5f, &z) == 1 && NEAR(z, 0.6f));      /* the bonnet level */
    CHECK(v3d_model_top_z(&c, &m, 0.5f, 0.0f, &z) == 1 && NEAR(z, 1.3f));      /* on the wall's line: the roof's edge */
    z = -1;
    CHECK(v3d_model_top_z(&c, &m, 5.0f, 5.0f, &z) == 0 && NEAR(z, -1));        /* outside: none, z untouched */
    CHECK(v3d_model_top_z(&c, &m, 0.0f, 2.5f, &z) == 0);
    /* without the cache the texture's alpha flag is unknown: only the material alpha leaves a sub-mesh out */
    CHECK(v3d_model_top_z(NULL, &m, 0.0f, 0.0f, &z) == 1 && NEAR(z, 3.0f));
    CHECK(v3d_model_top_z(NULL, &m, 0.35f, 0.35f, &z) == 1 && NEAR(z, 1.3f));
    /* a sloped face: z interpolated across the triangle */
    g3c_vertex_t v4[4];
    uint16_t i4[6];
    g3c_sub_t s4[1];
    g3c_part_t slope;
    part_init(&slope, "chassis_hi", v4, i4, s4, 0.0f);
    quad(&slope, v4, i4, -1, -1, 1, 1, 0.0f, 2.0f);           /* z 0 at y -1 up to 2 at y 1 */
    sub_add(&slope, 0, 6, G3C_NO_TEXTURE, 255);
    m.nparts = 1, m.parts = &slope;
    CHECK(v3d_model_top_z(&c, &m, 0.3f, 0.5f, &z) == 1 && NEAR(z, 1.5f));
    CHECK(v3d_model_top_z(&c, &m, 0.3f, 0.5f, NULL) == 0 && v3d_model_top_z(&c, NULL, 0, 0, &z) == 0);
    /* an index past the part's vertices, or a sub-mesh past its indices, is not read */
    i4[5] = 9;
    CHECK(v3d_model_top_z(&c, &m, -0.5f, 0.5f, &z) == 0);
    i4[5] = 3, s4[0].count = 12;
    CHECK(v3d_model_top_z(&c, &m, 0.3f, 0.5f, &z) == 0);
}

/* A key's roof and rear lights are measured against the image's part that shows, so only when that part came from the
 * texels (not opaque_part's whole-image fallback) and no door is open (a door's frames, 7..10/24..27 and 11..14/28..31,
 * or a pop-up lamp rising on those last, widen the picture): else the measurement waits for a later draw. */
static void test_measure_ready(void) {
    CHECK(v3d_carlight_measure_ready(1, 0) == 1);
    CHECK(v3d_carlight_measure_ready(0, 0) == 0);    /* the part not known */
    /* the lights, the dents and the windscreen do not hold it back */
    uint32_t calm = 0x1Fu | BIT(5) | BIT(6) | BIT(15) | BIT(16) | BIT(17) | BIT(18) | BIT(19) | BIT(20) | BIT(21) | BIT(22) | BIT(23);
    CHECK(v3d_carlight_measure_ready(1, calm) == 1);
    for (int b = 7; b <= 14; b++) CHECK(v3d_carlight_measure_ready(1, BIT(b)) == 0);   /* doors 0..3 (or a pop-up lamp) */
    for (int b = 24; b <= 31; b++) CHECK(v3d_carlight_measure_ready(1, BIT(b)) == 0);
    CHECK(v3d_carlight_measure_ready(0, BIT(8)) == 0);
    CHECK(V3D_CL_DOOR_BITS == 0xFF007F80u);
}

int main(void) {
    test_lit_bits();
    test_lit_popup();
    test_lit_broken();
    test_lit_not_light();
    test_bit();
    test_point_side();
    test_point_flip();
    test_point_missing();
    test_intensity();
    test_delta_centroid();
    test_delta_malformed();
    test_delta_colour();
    test_delta_to_model();
    test_top_z();
    test_measure_ready();
    if (failures) fprintf(stderr, "gta2_view3d_carlight: %d failures\n", failures);
    return failures ? 1 : 0;
}
