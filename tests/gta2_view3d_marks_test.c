/* gta2_view3d_marks_test.c: the GTA III markers and radar for GTA2 in 3D, pure C. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_marks.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

static void test_class_known(void) {
    CHECK(v3d_tgt_class_of(0x4C7D0Au) == V3D_TGT_PERSON, "0x4C7D0A: %d", v3d_tgt_class_of(0x4C7D0Au));
    CHECK(v3d_tgt_class_of(0x4C7D60u) == V3D_TGT_SPRITE, "0x4C7D60: %d", v3d_tgt_class_of(0x4C7D60u));
    CHECK(v3d_tgt_class_of(0x4C7DA2u) == V3D_TGT_CAR, "0x4C7DA2: %d", v3d_tgt_class_of(0x4C7DA2u));
    CHECK(v3d_tgt_class_of(0x4C7DC1u) == V3D_TGT_OBJECT, "0x4C7DC1: %d", v3d_tgt_class_of(0x4C7DC1u));
    CHECK(v3d_tgt_class_of(0x4C7DF9u) == V3D_TGT_PLACE, "0x4C7DF9: %d", v3d_tgt_class_of(0x4C7DF9u));
    /* a table as the game could hold it: each type its own class */
    const uint32_t dest[V3D_TGT_KINDS] = { 0x4C7DF9u, 0x4C7D0Au, 0x4C7D60u, 0x4C7DA2u, 0x4C7DC1u, 0x4C7DF9u, 0x4C7E00u };
    int cls[V3D_TGT_KINDS];
    v3d_tgt_classes(dest, 1, cls);
    const int want[V3D_TGT_KINDS] = { V3D_TGT_PLACE, V3D_TGT_PERSON, V3D_TGT_SPRITE, V3D_TGT_CAR, V3D_TGT_OBJECT, V3D_TGT_PLACE,
                                      V3D_TGT_UNKNOWN };
    for (int k = 0; k < V3D_TGT_KINDS; k++) CHECK(cls[k] == want[k], "entry %d: %d, want %d", k, cls[k], want[k]);
    for (uint32_t k = 1; k <= 6; k++) CHECK(v3d_tgt_class(cls, k) == want[k], "type %u: %d, want %d", k, v3d_tgt_class(cls, k), want[k]);
}

static void test_class_unknown(void) {
    CHECK(v3d_tgt_class_of(0x4C7E00u) == V3D_TGT_UNKNOWN, "0x4C7E00: %d", v3d_tgt_class_of(0x4C7E00u));
    CHECK(v3d_tgt_class_of(0) == V3D_TGT_UNKNOWN, "0: %d", v3d_tgt_class_of(0));
    int cls[V3D_TGT_KINDS];
    for (int k = 0; k < V3D_TGT_KINDS; k++) cls[k] = V3D_TGT_PLACE;   /* even where the table says a place */
    CHECK(v3d_tgt_class(cls, 0) == V3D_TGT_UNKNOWN, "type 0 (empty): %d", v3d_tgt_class(cls, 0));
    CHECK(v3d_tgt_class(cls, 7) == V3D_TGT_UNKNOWN, "type 7 (past the table): %d", v3d_tgt_class(cls, 7));
    CHECK(v3d_tgt_class(cls, 0xFFFFFFFFu) == V3D_TGT_UNKNOWN, "type ~0: %d", v3d_tgt_class(cls, 0xFFFFFFFFu));
    CHECK(v3d_tgt_class(cls, 6) == V3D_TGT_PLACE, "type 6, the table's last: %d", v3d_tgt_class(cls, 6));
}

static void test_classes_unreadable(void) {
    const uint32_t dest[V3D_TGT_KINDS] = { 0x4C7DF9u, 0x4C7D0Au, 0x4C7D60u, 0x4C7DA2u, 0x4C7DC1u, 0x4C7DF9u, 0x4C7D0Au };
    int cls[V3D_TGT_KINDS];
    for (int k = 0; k < V3D_TGT_KINDS; k++) cls[k] = -1;
    v3d_tgt_classes(dest, 0, cls);
    for (int k = 0; k < V3D_TGT_KINDS; k++) CHECK(cls[k] == V3D_TGT_UNKNOWN, "entry %d unread: %d", k, cls[k]);
}

static void test_class_names(void) {
    const char *want[] = { "unknown", "person", "ped or sprite", "car", "object", "place" };
    for (int c = V3D_TGT_UNKNOWN; c <= V3D_TGT_PLACE; c++) {
        const char *n = v3d_tgt_class_name(c);
        CHECK(n && *n, "class %d has no name", c);
        CHECK(n && !strcmp(n, want[c]), "class %d: \"%s\", want \"%s\"", c, n ? n : "(null)", want[c]);
    }
    CHECK(!strcmp(v3d_tgt_class_name(99), "unknown"), "class 99: %s", v3d_tgt_class_name(99));
    CHECK(!strcmp(v3d_tgt_class_name(-1), "unknown"), "class -1: %s", v3d_tgt_class_name(-1));
}


/* ---- the draw plan ---- */

static void test_plan_in_view(void) {
    unsigned p = v3d_mark_plan(1, V3D_TGT_PLACE, 1, 1, 1);
    CHECK(p == (V3D_MARK_MODEL | V3D_MARK_CYLINDER | V3D_MARK_DOT), "place in view, all: 0x%X", p);
    p = v3d_mark_plan(1, V3D_TGT_CAR, 1, 1, 1);
    CHECK(p == (V3D_MARK_MODEL | V3D_MARK_DOT), "car in view, all: 0x%X", p);
    p = v3d_mark_plan(1, V3D_TGT_PLACE, 0, 1, 0);
    CHECK(p == (V3D_MARK_SIMPLE | V3D_MARK_CYLINDER), "place in view, no model, no radar: 0x%X", p);
}

static void test_plan_out_of_view(void) {
    unsigned p = v3d_mark_plan(0, V3D_TGT_PLACE, 1, 1, 1);
    CHECK(p == V3D_MARK_DOT, "place out of view, radar: 0x%X", p);
    p = v3d_mark_plan(0, V3D_TGT_PLACE, 1, 1, 0);
    CHECK(p == V3D_MARK_EDGE, "place out of view, no radar: 0x%X", p);
}

static void test_plan_never_both(void) {
    for (int in = 0; in <= 1; in++)
        for (int cls = V3D_TGT_UNKNOWN; cls <= V3D_TGT_PLACE; cls++)
            for (int k = 0; k < 8; k++) {
                int model = k & 1, cyl = k >> 1 & 1, radar = k >> 2 & 1;
                unsigned p = v3d_mark_plan(in, cls, model, cyl, radar);
                CHECK(!((p & V3D_MARK_DOT) && (p & V3D_MARK_EDGE)), "dot and edge: %d %d %d %d %d", in, cls, model, cyl, radar);
                CHECK(!((p & V3D_MARK_MODEL) && (p & V3D_MARK_SIMPLE)), "model and simple: %d %d %d %d %d", in, cls, model, cyl, radar);
                CHECK(!(p & V3D_MARK_CYLINDER) || (cls == V3D_TGT_PLACE && in), "cylinder: %d %d %d %d %d", in, cls, model, cyl, radar);
                CHECK(!in || (p & (V3D_MARK_MODEL | V3D_MARK_SIMPLE)), "in view, no arrow: %d %d %d %d %d", in, cls, model, cyl, radar);
                CHECK(in || !(p & (V3D_MARK_MODEL | V3D_MARK_SIMPLE)), "out of view, an arrow: %d %d %d %d %d", in, cls, model, cyl, radar);
            }
}

static void test_spin(void) {
    const float pi = 3.14159265f;
    CHECK(fabsf(v3d_mark_spin(0.0)) < 1e-5f, "t 0: %f", v3d_mark_spin(0.0));
    CHECK(fabsf(v3d_mark_spin(1.0) - pi) < 1e-5f, "t 1: %f", v3d_mark_spin(1.0));
    float s2 = v3d_mark_spin(2.0);
    CHECK(fabsf(s2) < 1e-5f || fabsf(s2 - 2 * pi) < 1e-5f, "t 2: %f", s2);
    CHECK(fabsf(v3d_mark_spin(0.5) - pi / 2) < 1e-5f, "t 0.5: %f", v3d_mark_spin(0.5));
}

/* ---- the arrow's geometry ---- */

/* A synthetic model of ntri triangles (pos and the face normals given), part 0 with the identity matrix. */
#define MAXT 4
typedef struct { g3c_model_t m; g3c_part_t part; g3c_vertex_t v[3 * MAXT]; uint16_t idx[3 * MAXT]; g3c_sub_t sub; } synth_t;
static void synth(synth_t *s, int ntri, const float pos[][3], const float nrm[][3]) {
    memset(s, 0, sizeof *s);
    for (int i = 0; i < 3 * ntri; i++) {
        memcpy(s->v[i].pos, pos[i], sizeof s->v[i].pos);
        memcpy(s->v[i].nrm, nrm[i / 3], sizeof s->v[i].nrm);
        s->idx[i] = (uint16_t)i;
    }
    s->sub.first = 0, s->sub.count = (uint32_t)(3 * ntri), s->sub.tex = G3C_NO_TEXTURE;
    s->sub.rgba[0] = s->sub.rgba[1] = s->sub.rgba[2] = s->sub.rgba[3] = 255;
    snprintf(s->part.name, sizeof s->part.name, "arrow");
    s->part.m[0] = s->part.m[5] = s->part.m[10] = 1;
    s->part.pair = -1;
    s->part.nverts = s->part.nidx = (uint32_t)(3 * ntri), s->part.nsub = 1;
    s->part.verts = s->v, s->part.idx = s->idx, s->part.subs = &s->sub;
    s->m.nparts = 1, s->m.parts = &s->part;
}
/* Two triangles from one point down a 2-unit length: the point at z = -1 (dir -1) or +1 (dir +1), the far ends at
 * x +-1 and y +-1. */
static void two_tris(synth_t *s, float dir) {
    const float pos[6][3] = { { 0, 0, dir }, { 1, 0, -dir }, { 0, 1, -dir }, { 0, 0, dir }, { -1, 0, -dir }, { 0, -1, -dir } };
    const float nrm[2][3] = { { 0.577f, 0.577f, 0.577f }, { -0.577f, -0.577f, 0.577f } };
    synth(s, 2, pos, nrm);
}
static const float WHITE[4] = { 1, 1, 1, 1 }, RED[4] = { 1, 0, 0, 1 }, BLUE[4] = { 0, 0, 1, 1 };

static void lowest_highest(const v3d_svert_t *o, int n, int *lo, int *hi) {
    *lo = *hi = 0;
    for (int i = 1; i < n; i++) {
        if (o[i].p[2] < o[*lo].p[2]) *lo = i;
        if (o[i].p[2] > o[*hi].p[2]) *hi = i;
    }
}

static void test_arrow_tip_and_length(void) {
    const float tip[3] = { 10, 10, 3 }, eye[3] = { 10, 0, 10 };
    v3d_svert_t o[6];
    for (int pass = 0; pass < 2; pass++) {
        synth_t s;
        two_tris(&s, pass ? 1.0f : -1.0f);           /* the tip at -Z (sign -1), then at +Z (sign +1) */
        int n = v3d_mark_arrow(o, 6, &s.m, pass ? 1 : -1, 0.4f, tip, 1.0f, 0.0f, eye, WHITE, WHITE);
        CHECK(n == 6, "pass %d: %d vertices", pass, n);
        if (n != 6) continue;
        int lo, hi;
        lowest_highest(o, n, &lo, &hi);
        CHECK(fabsf(o[lo].p[0] - 10) < 1e-4f && fabsf(o[lo].p[1] - 10) < 1e-4f && fabsf(o[lo].p[2] - 3) < 1e-4f,
              "pass %d: the lowest at %f %f %f", pass, o[lo].p[0], o[lo].p[1], o[lo].p[2]);
        CHECK(fabsf(o[hi].p[2] - (3 + V3D_MARK_LEN)) < 1e-4f, "pass %d: the highest at z %f", pass, o[hi].p[2]);
        for (int i = 0; i < n; i++) CHECK(o[i].info == V3D_SPR_FLAT, "pass %d vertex %d: info 0x%X", pass, i, o[i].info);
    }
    /* scale 2: twice the length, the tip still at tip */
    synth_t s;
    two_tris(&s, -1.0f);
    int n = v3d_mark_arrow(o, 6, &s.m, -1, 0.4f, tip, 2.0f, 0.0f, eye, WHITE, WHITE), lo, hi;
    CHECK(n == 6, "scale 2: %d", n);
    lowest_highest(o, n, &lo, &hi);
    CHECK(fabsf(o[lo].p[2] - 3) < 1e-4f && fabsf(o[hi].p[2] - (3 + 2 * V3D_MARK_LEN)) < 1e-4f, "scale 2: z %f..%f", o[lo].p[2], o[hi].p[2]);
}

static void test_arrow_head_colour(void) {
    /* one triangle at the tip (z -1 .. -0.9), one at the far end (0.9 .. 1) */
    const float pos[6][3] = { { 0, 0, -1 }, { 0.1f, 0, -0.9f }, { 0, 0.1f, -0.9f }, { 0, 0, 1 }, { 0.1f, 0, 0.9f }, { 0, 0.1f, 0.9f } };
    const float nrm[2][3] = { { 0, 0, -1 }, { 0, 0, 1 } };
    synth_t s;
    synth(&s, 2, pos, nrm);
    const float tip[3] = { 0, 0, 0 }, eye[3] = { 0, -10, 5 };
    v3d_svert_t o[6];
    int n = v3d_mark_arrow(o, 6, &s.m, -1, 0.5f, tip, 1.0f, 0.0f, eye, BLUE, RED);
    CHECK(n == 6, "%d vertices", n);
    for (int i = 0; i < n; i++) {
        int near = o[i].p[2] < 0.45f;                 /* the triangle at the tip */
        CHECK(near ? o[i].col[0] > 0 && o[i].col[2] == 0 : o[i].col[0] == 0 && o[i].col[2] > 0,
              "frac 0.5, vertex %d at z %f: %f %f %f", i, o[i].p[2], o[i].col[0], o[i].col[1], o[i].col[2]);
        CHECK(o[i].col[3] == 1, "vertex %d: alpha %f", i, o[i].col[3]);
    }
    n = v3d_mark_arrow(o, 6, &s.m, -1, 0.0f, tip, 1.0f, 0.0f, eye, BLUE, RED);
    CHECK(n == 6, "%d vertices", n);
    for (int i = 0; i < n; i++)
        CHECK(o[i].col[0] > 0 && o[i].col[2] == 0, "frac 0, vertex %d: %f %f %f (all the head's)", i, o[i].col[0], o[i].col[1], o[i].col[2]);
}

static void test_arrow_spin_turns(void) {
    synth_t s;
    two_tris(&s, -1.0f);                              /* a far vertex at +x of the axis: (1, 0, 1) */
    const float tip[3] = { 10, 10, 3 }, eye[3] = { 10, 0, 10 };
    v3d_svert_t o[6];
    int n = v3d_mark_arrow(o, 6, &s.m, -1, 0.4f, tip, 1.0f, 3.14159265f / 2, eye, WHITE, WHITE);
    CHECK(n == 6, "%d vertices", n);
    float h = V3D_MARK_LEN / 2;                       /* the model's unit at its 0.9 / 2 scale */
    /* vertex 1 is the model's (1, 0, 1), in the model's order: +x of the axis goes to +y; and (0, -1, 1), vertex 5, to +x */
    CHECK(n == 6 && fabsf(o[1].p[0] - 10) < 1e-4f && fabsf(o[1].p[1] - (10 + h)) < 1e-4f && fabsf(o[1].p[2] - (3 + V3D_MARK_LEN)) < 1e-4f,
          "+x of the axis at %f %f %f, want 10 %f %f (+y, the world's south)", o[1].p[0], o[1].p[1], o[1].p[2], 10 + h, 3 + V3D_MARK_LEN);
    CHECK(n == 6 && fabsf(o[5].p[0] - (10 + h)) < 1e-4f && fabsf(o[5].p[1] - 10) < 1e-4f, "-y of the axis at %f %f, want %f 10",
          o[5].p[0], o[5].p[1], 10 + h);
}

static void test_arrow_shade(void) {
    /* two upright triangles at x = +-0.1, one facing +x (to the eye), one -x (away) */
    const float pos[6][3] = { { 0.1f, 0, -1 }, { 0.1f, 1, 1 }, { 0.1f, -1, 1 }, { -0.1f, 0, -1 }, { -0.1f, -1, 1 }, { -0.1f, 1, 1 } };
    const float nrm[2][3] = { { 1, 0, 0 }, { -1, 0, 0 } };
    synth_t s;
    synth(&s, 2, pos, nrm);
    const float tip[3] = { 10, 10, 3 }, eye[3] = { 110, 10, 3 };
    v3d_svert_t o[6];
    int n = v3d_mark_arrow(o, 6, &s.m, -1, 0.0f, tip, 1.0f, 0.0f, eye, WHITE, WHITE);
    CHECK(n == 6, "%d vertices", n);
    for (int i = 0; i < n; i++) {
        float want = o[i].p[0] > 10 ? 0.9f : 0.6f;
        for (int k = 0; k < 3; k++) CHECK(fabsf(o[i].col[k] - want) < 1e-4f, "vertex %d channel %d: %f, want %f", i, k, o[i].col[k], want);
    }
    /* turned a quarter: the +x face now faces +y, away from an eye at +x: both 0.6 + 0.3 * 0 */
    n = v3d_mark_arrow(o, 6, &s.m, -1, 0.0f, tip, 1.0f, 3.14159265f / 2, eye, WHITE, WHITE);
    for (int i = 0; i < n; i++) CHECK(fabsf(o[i].col[0] - 0.6f) < 1e-4f, "turned, vertex %d: %f", i, o[i].col[0]);
}

static void test_arrow_cap(void) {
    synth_t s;
    two_tris(&s, -1.0f);
    const float tip[3] = { 0, 0, 0 }, eye[3] = { 0, -10, 5 };
    v3d_svert_t o[6];
    memset(o, 0x5A, sizeof o);
    int n = v3d_mark_arrow(o, 3, &s.m, -1, 0.4f, tip, 1.0f, 0.0f, eye, WHITE, WHITE);
    CHECK(n == -1, "cap 3, 2 triangles: %d", n);
    unsigned char *b = (unsigned char *)&o[3];
    int touched = 0;
    for (size_t k = 0; k < sizeof o[0] * 3; k++) touched |= b[k] != 0x5A;
    CHECK(!touched, "written past cap");
}

/* ---- the cylinder ---- */
/* Radius 0.5 around the origin, z 0 .. 1.67: two triangles, uvs set, bbox set as the loader gives it. */
static void cyl_synth(synth_t *s, uint8_t alpha) {
    const float pos[6][3] = { { 0.5f, 0, 0 }, { 0, 0.5f, 1.67f }, { -0.5f, 0, 0 }, { 0, -0.5f, 0 }, { 0.5f, 0, 1.67f }, { -0.5f, 0, 1.67f } };
    const float nrm[2][3] = { { 0, 1, 0 }, { 0, -1, 0 } };
    synth(s, 2, pos, nrm);
    for (int i = 0; i < 6; i++) s->v[i].uv[0] = 0.25f * (float)i, s->v[i].uv[1] = 1.0f - 0.1f * (float)i;
    s->m.bbox_min[0] = s->m.bbox_min[1] = -0.5f, s->m.bbox_max[0] = s->m.bbox_max[1] = 0.5f;
    s->m.bbox_min[2] = 0, s->m.bbox_max[2] = 1.67f;
    s->sub.rgba[3] = alpha;
}
static void test_cylinder_foot(void) {
    synth_t s;
    cyl_synth(&s, 255);
    const float foot[3] = { 5, 6, 2 };
    v3d_svert_t o[6];
    int n = v3d_mark_cylinder(o, 6, &s.m, foot, WHITE);
    CHECK(n == 6, "count %d", n);
    float zlo = 1e9f, zhi = -1e9f;
    for (int i = 0; i < n; i++) {
        zlo = fminf(zlo, o[i].p[2]), zhi = fmaxf(zhi, o[i].p[2]);
        CHECK(fabsf(o[i].p[0] - 5) <= 0.5f + 1e-4f && fabsf(o[i].p[1] - 6) <= 0.5f + 1e-4f, "vertex %d xy %f %f", i, o[i].p[0], o[i].p[1]);
        CHECK(o[i].info == 0, "info %u", o[i].info);
        CHECK(o[i].rect[0] == 0 && o[i].rect[1] == 0 && o[i].rect[2] == 1 && o[i].rect[3] == 1, "rect");
        CHECK(fabsf(o[i].uv[0] - 0.25f * (float)i) < 1e-6f && fabsf(o[i].uv[1] - (1.0f - 0.1f * (float)i)) < 1e-6f, "uv %d", i);
    }
    CHECK(fabsf(zlo - 2.0f) < 1e-4f, "lowest %f", zlo);
    CHECK(fabsf(zhi - (2.0f + 1.67f * V3D_MARK_CYL_SCALE)) < 1e-4f, "top %f", zhi);
    CHECK(fabsf(o[0].p[0] - 5.5f) < 1e-4f && fabsf(o[0].p[1] - 6.0f) < 1e-4f, "vertex 0 at the rim: %f %f", o[0].p[0], o[0].p[1]);
}
static void test_cylinder_uniform(void) {
    synth_t s;
    cyl_synth(&s, 255);
    /* a wider model: radius 1 in x, 0.5 in y; scale by the larger, the same on every axis */
    s.m.bbox_min[0] = -1, s.m.bbox_max[0] = 1;
    s.v[0].pos[0] = 1, s.v[2].pos[0] = -1;
    const float foot[3] = { 0, 0, 0 };
    v3d_svert_t o[6];
    CHECK(v3d_mark_cylinder(o, 6, &s.m, foot, WHITE) == 6, "count");
    float k = V3D_MARK_CYL_RADIUS * V3D_MARK_CYL_SCALE / 1.0f;
    CHECK(fabsf(o[0].p[0] - k) < 1e-5f, "x %f", o[0].p[0]);              /* 1 * k */
    CHECK(fabsf(o[1].p[1] - 0.5f * k) < 1e-5f, "y %f", o[1].p[1]);       /* 0.5 * k */
    CHECK(fabsf(o[1].p[2] - 1.67f * k) < 1e-5f, "z %f", o[1].p[2]);      /* 1.67 * k */
}
static void test_cylinder_alpha(void) {
    synth_t s;
    cyl_synth(&s, 76);
    const float foot[3] = { 0, 0, 0 }, rgba[4] = { 0.2f, 0.4f, 0.6f, 1.0f };
    v3d_svert_t o[6];
    CHECK(v3d_mark_cylinder(o, 6, &s.m, foot, rgba) == 6, "count");
    for (int i = 0; i < 6; i++) {
        CHECK(fabsf(o[i].col[3] - 76.0f / 255.0f) < 1e-6f, "alpha %f", o[i].col[3]);
        CHECK(o[i].col[0] == 0.2f && o[i].col[1] == 0.4f && o[i].col[2] == 0.6f, "colour");
    }
    const float half[4] = { 1, 1, 1, 0.5f };
    CHECK(v3d_mark_cylinder(o, 6, &s.m, foot, half) == 6 && fabsf(o[0].col[3] - 0.5f * 76.0f / 255.0f) < 1e-6f, "alpha x alpha");
}
static void test_cylinder_cap(void) {
    synth_t s;
    cyl_synth(&s, 255);
    const float foot[3] = { 0, 0, 0 };
    v3d_svert_t o[6];
    memset(o, 0x5A, sizeof o);
    CHECK(v3d_mark_cylinder(o, 5, &s.m, foot, WHITE) == -1, "cap 5");
    unsigned char *b = (unsigned char *)o;
    int touched = 0;
    for (size_t k = 0; k < sizeof o; k++) touched |= b[k] != 0x5A;
    CHECK(!touched, "written when short");
    CHECK(v3d_mark_cylinder(o, 6, NULL, foot, WHITE) == 0, "no model");
}

/* The two options apart (spec decision 12): the cache open while either wants it, the models only with "3D markers". */
static void test_use_options(void) {
    unsigned u = v3d_marks_use(0, 0);                /* off / off */
    CHECK(u == 0, "simple, radar off: %u, want nothing (the cache closed)", u);
    u = v3d_marks_use(0, 1);                         /* Simple / radar: the cache for its textures, no GTA III arrow */
    CHECK((u & V3D_MARKS_CACHE) && !(u & V3D_MARKS_MODELS) && (u & V3D_MARKS_RADAR), "simple, radar on: %u", u);
    u = v3d_marks_use(1, 0);                         /* GTA III / off */
    CHECK((u & V3D_MARKS_CACHE) && (u & V3D_MARKS_MODELS) && !(u & V3D_MARKS_RADAR), "GTA III models, radar off: %u", u);
    u = v3d_marks_use(1, 1);                         /* GTA III / radar */
    CHECK(u == (V3D_MARKS_CACHE | V3D_MARKS_MODELS | V3D_MARKS_RADAR), "GTA III models, radar on: %u", u);
}

int main(void) {
    test_class_known();
    test_class_unknown();
    test_classes_unreadable();
    test_class_names();
    test_plan_in_view();
    test_plan_out_of_view();
    test_plan_never_both();
    test_spin();
    test_arrow_tip_and_length();
    test_arrow_head_colour();
    test_arrow_spin_turns();
    test_arrow_shade();
    test_arrow_cap();
    test_cylinder_foot();
    test_cylinder_uniform();
    test_cylinder_alpha();
    test_cylinder_cap();
    test_use_options();
    if (fails) { fprintf(stderr, "gta2_view3d_marks: %d failed\n", fails); return 1; }
    printf("gta2_view3d_marks: ok\n");
    return 0;
}
