/* gta2_view3d_map.h: the city's faces from a DMAP. The synthetic cases always run; the real maps
 * (wil, ste, bil in $GTA2_DATA) are the user's own files and are skipped (77) when none is found. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gta2_view3d_map.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)
static int near_(float a, float b) { return fabsf(a - b) < 1e-4f; }
static int nearr_(float a, float b) { return fabsf(a - b) < 0.01f; }   /* a reverse stands 1/256 block into its own block */

/* ---- a synthetic map: columns and blocks built in memory ---- */
#define NBLK 16
static struct { uint32_t base[65536], col[8192]; uint8_t blk[NBLK * 12]; v3d_dmap_t m; uint32_t ncol; } S;

static void blk(int n, unsigned l, unsigned r, unsigned t, unsigned b, unsigned lid, unsigned slope_code) {
    uint8_t *p = S.blk + 12 * n;
    uint16_t w[5] = { (uint16_t)l, (uint16_t)r, (uint16_t)t, (uint16_t)b, (uint16_t)lid };
    memcpy(p, w, 10); p[10] = 0; p[11] = (uint8_t)(slope_code << 2 | 2);
}
static void reset(void) {
    memset(&S, 0, sizeof S);
    S.col[0] = 0; S.ncol = 1;                           /* column 0: air everywhere */
    S.m = (v3d_dmap_t){ S.base, S.col, 0, S.blk, NBLK, NULL };
}
static void put(int x, int y, int z, int b) {           /* one block in an otherwise empty column */
    S.base[y * 256 + x] = S.ncol;
    S.col[S.ncol++] = (uint32_t)(z + 1) | (uint32_t)z << 8;
    S.col[S.ncol++] = (uint32_t)b;
    S.m.ncol = S.ncol;
}
static size_t faces(int cx, int cy, v3d_face_t *f, size_t cap) { return v3d_chunk_faces(&S.m, cx, cy, f, cap); }
static v3d_face_t F[64];

static const unsigned T = 40;                           /* a tile */

static void test_cube(void) {
    reset(); blk(1, T, T + 1, T + 2, T + 3, T + 4, 0); put(5, 6, 2, 1);
    size_t n = faces(0, 0, F, 64);
    CHECK(n == 5, "cube has %zu faces", n);
    int lid = -1;
    for (size_t i = 0; i < n; i++) if (F[i].kind == V3D_LID) lid = (int)i;
    CHECK(lid >= 0 && F[lid].tile == T + 4, "lid");
    if (lid >= 0) {
        const float want[4][3] = { { 5, 6, 3 }, { 6, 6, 3 }, { 6, 7, 3 }, { 5, 7, 3 } };
        for (int i = 0; i < 4; i++) for (int k = 0; k < 3; k++) CHECK(near_(F[lid].p[i][k], want[i][k]), "lid corner %d", i);
        CHECK(near_(F[lid].uv[0][0], 0) && near_(F[lid].uv[2][0], 1) && near_(F[lid].uv[2][1], 1), "lid uv");
    }
    for (size_t i = 0; i < n; i++) CHECK(!F[i].two_sided, "face %zu two-sided", i);
    CHECK(faces(0, 0, F, 0) == 5 && faces(0, 0, F, 2) == 5, "a short buffer still counts all");
    for (size_t i = 0; i < n; i++) if (F[i].kind == V3D_RIGHT) {   /* x+1: the wall runs from its north end (y 6) to its south end (y 7) */
        CHECK(near_(F[i].p[0][0], 6) && near_(F[i].p[0][1], 6) && near_(F[i].p[0][2], 2), "right wall start");
        CHECK(near_(F[i].p[2][1], 7) && near_(F[i].p[2][2], 3), "right wall end");
        /* seen from the east its column 0 is at the south end (the game's rule, side_u) */
        CHECK(near_(F[i].uv[0][0], 1) && near_(F[i].uv[1][0], 0) && near_(F[i].uv[2][0], 0) && near_(F[i].uv[3][0], 1),
              "right wall: u %g %g %g %g", F[i].uv[0][0], F[i].uv[1][0], F[i].uv[2][0], F[i].uv[3][0]);
    }
    /* every side: column 0 on the viewer's left as seen from outside - the left side's north end, the top's east
     * end, the bottom's west end - which is each side's b end (sub_0046BEA0 through the four side tables) */
    static const float want_ub[4][2] = { { 5, 6 }, { 6, 7 }, { 6, 6 }, { 5, 7 } };   /* L, R, T, B: the b end (x, y) */
    for (size_t i = 0; i < n; i++) {
        if (F[i].kind == V3D_LID) continue;
        int e = F[i].kind - 1;
        CHECK(near_(F[i].uv[0][0], 1) && near_(F[i].uv[1][0], 0) && near_(F[i].p[1][0], want_ub[e][0]) && near_(F[i].p[1][1], want_ub[e][1]),
              "side kind %d: u %g %g, b (%g,%g)", F[i].kind, F[i].uv[0][0], F[i].uv[1][0], F[i].p[1][0], F[i].p[1][1]);
    }
}

static void test_air_and_zero_faces(void) {
    reset(); blk(1, 0, 0, 0, 0, 0, 0); blk(2, 1023, 0, 0, 0, 1023, 0); put(3, 3, 1, 1); put(4, 3, 1, 2);
    CHECK(faces(0, 0, F, 64) == 0, "zero and dummy faces give none");
    reset(); CHECK(faces(0, 0, F, 64) == 0 && faces(3, 3, F, 64) == 0, "air gives none");
    reset(); blk(1, 0, 0, 0, 0, T | 0xC00, 0); put(1, 1, 0, 1);
    CHECK(faces(0, 0, F, 64) == 1 && F[0].light == 3 && F[0].tile == T, "lid light %d tile %d", F[0].light, F[0].tile);
}

static void test_flat_pair(void) {
    reset(); blk(1, T | 0x1000, (T + 1) | 0x1000, 0, 0, 0, 0); put(10, 10, 0, 1);
    size_t n = faces(0, 0, F, 64);
    CHECK(n == 4, "flat pair: %zu faces", n);
    int seen[2][2] = { { 0 } };
    for (size_t i = 0; i < n; i++) {
        /* both flat (sub_00471D60): each word at its own line and, by its own helper, at the other's: one-sided,
         * the left word facing west at x and x+1, the right word facing east */
        CHECK(!F[i].two_sided && F[i].flat, "face %zu two-sided", i);
        CHECK(F[i].tile == T ? F[i].kind == V3D_LEFT && near_(F[i].p[0][1], 11) : F[i].kind == V3D_RIGHT && near_(F[i].p[0][1], 10),
              "face %zu faces as its word's side", i);
        int xi = nearr_(F[i].p[0][0], 10) ? 0 : nearr_(F[i].p[0][0], 11) ? 1 : -1;
        CHECK(xi >= 0, "x %f", F[i].p[0][0]);
        if (xi >= 0) seen[xi][F[i].tile == T ? 0 : 1]++;
    }
    CHECK(seen[0][0] == 1 && seen[0][1] == 1 && seen[1][0] == 1 && seen[1][1] == 1, "each tile at x and x+1");
    /* one flat side of two (sub_00471D60, 0x00471D85): the flat face at its own edge, one-sided; the other word only at the
     * flat side's edge, flat, facing the other way (its reverse), not at its own edge (bil's church windows) */
    reset(); blk(1, T | 0x1000, T + 1, 0, 0, 0, 0); put(10, 10, 0, 1);
    n = faces(0, 0, F, 64);
    CHECK(n == 2, "one flat side of two: %zu faces", n);
    int own = 0, back = 0, other = 0;
    for (size_t i = 0; i < n; i++) {
        int at10 = nearr_(F[i].p[0][0], 10) && nearr_(F[i].p[2][0], 10), at11 = nearr_(F[i].p[0][0], 11) && nearr_(F[i].p[2][0], 11);
        if (F[i].tile == T && at10 && F[i].kind == V3D_LEFT && F[i].flat && !F[i].two_sided) own++;
        /* the reverse faces east, as the right side does: its corners run north to south (y 10 then 11) */
        if (F[i].tile == T + 1 && at10 && F[i].kind == V3D_RIGHT && F[i].flat && !F[i].two_sided &&
            near_(F[i].p[0][1], 10) && near_(F[i].p[1][1], 11) && F[i].p[0][0] > 10.001f) back++;   /* east of x 10, in its block */
        if (F[i].tile == T + 1 && at11 && F[i].kind == V3D_RIGHT && !F[i].flat) other++;
    }
    CHECK(own == 1 && back == 1 && other == 0, "one flat: own %d, reverse %d, other %d", own, back, other);
    /* ste's lamp post, block (110,124,2): top 0x1000 (flat, no tile), bottom 0x037F: the post at y 124 only */
    reset(); blk(1, 0, 0, 0x1000, 0x037F, 0, 0); put(10, 10, 0, 1);
    n = faces(0, 0, F, 64);
    int post = 0;
    for (size_t i = 0; i < n; i++)
        post += F[i].tile == 0x37F && F[i].kind == V3D_BOTTOM && F[i].flat && nearr_(F[i].p[0][1], 10) && nearr_(F[i].p[2][1], 10);
    CHECK(n == 1 && post == 1, "a flat side with no tile: the other's reverse there only (%zu faces, %d)", n, post);
}

static float lidz(const v3d_face_t *f, float x, float y) {   /* the lid's height at the corner (x,y), or -1 */
    for (int i = 0; i < 4; i++) if (near_(f->p[i][0], x) && near_(f->p[i][1], y)) return f->p[i][2];
    return -1;
}
static const v3d_face_t *the_lid(size_t n) { for (size_t i = 0; i < n; i++) if (F[i].kind == V3D_LID) return &F[i]; return NULL; }

static void test_slope_26(void) {
    for (int c = 1; c <= 2; c++) {
        reset(); blk(1, 0, 0, 0, 0, T, (unsigned)c); put(7, 7, 3, 1);
        size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
        CHECK(n == 1 && l, "slope %d: %zu faces", c, n);
        if (!l) continue;
        float lo = 3 + 0.5f * (c - 1);
        CHECK(near_(lidz(l, 7, 8), lo) && near_(lidz(l, 8, 8), lo), "slope %d south edge %f", c, lidz(l, 7, 8));
        CHECK(near_(lidz(l, 7, 7), lo + 0.5f) && near_(lidz(l, 8, 7), lo + 0.5f), "slope %d north edge", c);
    }
    reset(); blk(1, 0, 0, 0, 0, T, 3); put(7, 7, 3, 1);          /* 3-4 down: the high edge is south */
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(l && near_(lidz(l, 7, 8), 3.5f) && near_(lidz(l, 7, 7), 3), "down high");
    reset(); blk(1, 0, 0, 0, 0, T, 5); put(7, 7, 3, 1);          /* 5 left, low: the high edge is west */
    n = faces(0, 0, F, 64); l = the_lid(n);
    CHECK(l && near_(lidz(l, 7, 7), 3.5f) && near_(lidz(l, 8, 7), 3), "left low");
    reset(); blk(1, 0, 0, 0, 0, T, 8); put(7, 7, 3, 1);          /* 7-8 right: east */
    n = faces(0, 0, F, 64); l = the_lid(n);
    CHECK(l && near_(lidz(l, 8, 7), 4) && near_(lidz(l, 7, 7), 3.5f), "right high");
}

static void test_slope_7(void) {
    int ks[2] = { 0, 7 };
    for (int j = 0; j < 2; j++) {
        int k = ks[j];
        reset(); blk(1, 0, 0, 0, 0, T, (unsigned)(9 + k)); put(2, 2, 1, 1);
        size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
        CHECK(l && near_(lidz(l, 2, 3), 1 + k / 8.0f) && near_(lidz(l, 2, 2), 1 + (k + 1) / 8.0f), "7 degrees step %d", k);
    }
    reset(); blk(1, 0, 0, 0, 0, T, 17 + 7); put(2, 2, 0, 1);    /* down, last step */
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(l && near_(lidz(l, 2, 3), 1.0f) && near_(lidz(l, 2, 2), 7 / 8.0f), "7 down");
}

static void test_slope_45(void) {
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 41); put(9, 9, 2, 1);
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(l && near_(lidz(l, 9, 10), 2) && near_(lidz(l, 10, 10), 2) && near_(lidz(l, 9, 9), 3) && near_(lidz(l, 10, 9), 3), "45 up");
    CHECK(n == 4, "45 up: lid, the two triangular-ish sides and the high wall = %zu", n);   /* top wall full; left/right trapezoids; bottom none */
    for (size_t i = 0; i < n; i++) if (F[i].kind == V3D_LEFT) CHECK(near_(F[i].p[2][2], 3) && near_(F[i].p[3][2], 2), "left side height");
}

static void test_diagonal_wall_45(void) {
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 45); put(4, 4, 0, 1);   /* up-left: INFERRED the SE half is solid */
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(l, "lid");
    if (!l) return;
    CHECK(near_(lidz(l, 5, 4), 1) && near_(lidz(l, 5, 5), 1) && near_(lidz(l, 4, 5), 1) && lidz(l, 4, 4) < 0, "triangle NE,SE,SW");
    CHECK(near_(F[0].p[3][0], F[0].p[2][0]), "a triangle repeats its last corner");
    int diag = 0, sides = 0;
    for (size_t i = 0; i < n; i++) if (F[i].kind == V3D_LEFT) {
        diag++;
        CHECK(F[i].tile == T + 1, "the diagonal wall takes the left word");
        CHECK((near_(F[i].p[0][0], 5) && near_(F[i].p[0][1], 4) && near_(F[i].p[1][0], 4) && near_(F[i].p[1][1], 5)) ||
              (near_(F[i].p[0][0], 4) && near_(F[i].p[0][1], 5) && near_(F[i].p[1][0], 5) && near_(F[i].p[1][1], 4)), "diagonal NE-SW");
        /* seen from outside (NW), left to right: from SW to NE */
        CHECK(near_(F[i].p[0][0], 4) && near_(F[i].p[0][1], 5), "diagonal runs SW->NE");
    } else if (F[i].kind != V3D_LID) sides++;
    CHECK(diag == 1 && sides == 2 && n == 4, "diagonal %d, sides %d, total %zu", diag, sides, n);
}

/* faces by kind; word tiles: left T+1, right T+2, top T+3, bottom T+4 */
static int nkind(size_t n, int kind) { int k = 0; for (size_t i = 0; i < n; i++) k += F[i].kind == kind; return k; }
static const v3d_face_t *kind_face(size_t n, int kind) { for (size_t i = 0; i < n; i++) if (F[i].kind == kind) return &F[i]; return NULL; }

static void diag_wall(int code, int cmx, int cmy, int left, float sx, float sy, float ex, float ey, int sk1, int sk2) {
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, (unsigned)code); put(4, 4, 0, 1);
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(n == 4 && l, "code %d: %zu faces", code, n);
    if (!l) return;
    CHECK(lidz(l, 4 + cmx, 4 + cmy) < 0, "code %d: the open corner is missing", code);
    int corners = 0;
    for (int i = 0; i < 4; i++) if (lidz(l, 4 + (i == 1 || i == 2), 4 + (i >= 2)) >= 0) corners++;
    CHECK(corners == 3, "code %d: triangle", code);
    const v3d_face_t *d = kind_face(n, left ? V3D_LEFT : V3D_RIGHT);
    CHECK(d && d->tile == (unsigned)(left ? T + 1 : T + 2), "code %d: wall word", code);
    if (d) CHECK(near_(d->p[0][0], 4 + sx) && near_(d->p[0][1], 4 + sy) && near_(d->p[1][0], 4 + ex) && near_(d->p[1][1], 4 + ey),
                 "code %d: diagonal %g,%g -> %g,%g", code, d->p[0][0] - 4, d->p[0][1] - 4, d->p[1][0] - 4, d->p[1][1] - 4);
    CHECK(nkind(n, sk1) == 1 && nkind(n, sk2) == 1, "code %d: the two right-angle edges", code);
}
static void test_diagonal_walls_46_48(void) {
    diag_wall(45, 0, 0, 1, 0, 1, 1, 0, V3D_RIGHT, V3D_BOTTOM);    /* solid SE */
    diag_wall(46, 1, 0, 0, 0, 0, 1, 1, V3D_LEFT, V3D_BOTTOM);     /* solid SW; diagonal NW->SE */
    diag_wall(47, 0, 1, 1, 1, 1, 0, 0, V3D_RIGHT, V3D_TOP);       /* solid NE; diagonal SE->NW */
    diag_wall(48, 1, 1, 0, 1, 0, 0, 1, V3D_LEFT, V3D_TOP);        /* solid NW; diagonal NE->SW */
}

static void test_diagonal_slopes_49_52(void) {
    /* 4-sided: a plane, 0 at the falling corner F, 1 at O, 0.5 between; a lid and the two walls that touch O */
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 49); put(4, 4, 1, 1);        /* F = NW, O = SE */
    size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
    CHECK(n == 3 && l, "49: %zu faces", n);
    CHECK(l && near_(lidz(l, 4, 4), 1) && near_(lidz(l, 5, 4), 1.5f) && near_(lidz(l, 5, 5), 2) && near_(lidz(l, 4, 5), 1.5f), "49 plane");
    CHECK(nkind(n, V3D_RIGHT) == 1 && nkind(n, V3D_BOTTOM) == 1, "49: the walls at O");
    const v3d_face_t *w = kind_face(n, V3D_RIGHT);
    CHECK(w && near_(w->p[0][1], 4) && near_(w->p[2][1], 5) && near_(w->p[2][2], 2) && near_(w->p[3][2], 1.5f), "49 right wall 0.5 -> 1");
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 52); put(4, 4, 1, 1);        /* F = SE, O = NW */
    n = faces(0, 0, F, 64); l = the_lid(n);
    CHECK(n == 3 && l, "52: %zu faces", n);
    CHECK(l && near_(lidz(l, 5, 5), 1) && near_(lidz(l, 4, 4), 2) && near_(lidz(l, 5, 4), 1.5f) && near_(lidz(l, 4, 5), 1.5f), "52 plane");
    CHECK(nkind(n, V3D_LEFT) == 1 && nkind(n, V3D_TOP) == 1, "52: the walls at O");
    /* 3-sided (lid tile 1023): no lid; the sloped triangle, 0 at the two corners next to O and 1 at O, and the walls at O */
    for (int k = 0; k < 2; k++) {
        int code = k ? 52 : 49;
        reset(); blk(1, T + 1, T + 2, T + 3, T + 4, 1023, (unsigned)code); put(4, 4, 1, 1);
        n = faces(0, 0, F, 64);
        CHECK(n == 3 && !the_lid(n), "%d 3-sided: %zu faces", code, n);
        const v3d_face_t *s = kind_face(n, k ? V3D_RIGHT : V3D_LEFT);              /* the sloped face: the F side's word */
        CHECK(s && s->tile == (unsigned)(k ? T + 2 : T + 1), "%d slanted face word", code);
        if (!s) continue;
        float ox = k ? 4 : 5, oy = k ? 4 : 5, fxx = k ? 5 : 4, fyy = k ? 5 : 4;   /* O and F corners */
        int apex = 0;
        for (int i = 0; i < 3; i++) {
            if (near_(s->p[i][0], ox) && near_(s->p[i][1], oy)) { apex++; CHECK(near_(s->p[i][2], 2), "apex height"); }
            else CHECK(near_(s->p[i][2], 1), "base height");
        }
        CHECK(apex == 1, "%d one apex", code);
        float a[3], b[3];
        for (int i = 0; i < 3; i++) { a[i] = s->p[1][i] - s->p[0][i]; b[i] = s->p[2][i] - s->p[0][i]; }
        float nx = a[1] * b[2] - a[2] * b[1], ny = a[2] * b[0] - a[0] * b[2], nz = a[0] * b[1] - a[1] * b[0];
        CHECK(nx * (fxx - 4.5f) + ny * (fyy - 4.5f) > 0 && nz > 0, "%d slanted face looks toward F and up", code);
        CHECK(nkind(n, k ? V3D_LEFT : V3D_RIGHT) == 1 && nkind(n, k ? V3D_TOP : V3D_BOTTOM) == 1, "%d walls at O", code);
    }
}

static void test_partial_53_61(void) {
    float box[9][4] = { { 0, .375f, 0, 1 }, { .625f, 1, 0, 1 }, { 0, 1, 0, .375f }, { 0, 1, .625f, 1 }, { 0, .375f, 0, .375f },
                        { .625f, 1, 0, .375f }, { .625f, 1, .625f, 1 }, { 0, .375f, .625f, 1 }, { .375f, .625f, .375f, .625f } };
    for (int c = 53; c <= 61; c++) {
        reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, (unsigned)c); put(20, 30, 1, 1);
        size_t n = faces(1, 1, F, 64); const v3d_face_t *l = the_lid(n);
        CHECK(n == 5 && l, "partial %d: %zu faces", c, n);
        if (!l) continue;
        float *b = box[c - 53];
        float x0 = 20 + b[0], x1 = 20 + b[1], y0 = 30 + b[2], y1 = 30 + b[3];
        CHECK(near_(l->p[0][0], x0) && near_(l->p[0][1], y0) && near_(l->p[2][0], x1) && near_(l->p[2][1], y1) && near_(l->p[0][2], 2),
              "partial %d lid box", c);
    }
    /* 55 (sub_00470DE0), wil's sign at (159,138,3): left 0x12EF flat, right 0x02EF, top 0x02EF, bottom 0x1EE6 flat.
     * The bottom at y 0.375 (sub_00470620(bottom, 0, 1, 0.375)) facing south, column 0 at its west end; the top
     * word's reverse there too, facing north (the bottom is flat), and not at y 0 (its own face skipped); the left
     * at x 0 and the right word's reverse there (the left is flat), the right's own face skipped. */
    reset(); blk(1, 0x12EF, 0x02EF, 0x02EF, 0x1EE6, 0x90C2, 55); put(159, 138, 3, 1);
    size_t n = faces(9, 8, F, 64);
    int bottom = 0, topback = 0, top0 = 0, left = 0, rightback = 0, right1 = 0;
    for (size_t i = 0; i < n; i++) {
        const v3d_face_t *f = &F[i];
        CHECK(f->kind == V3D_LID || !f->two_sided, "partial 55: face %zu two-sided", i);
        if (f->kind == V3D_BOTTOM && f->tile == 0x2E6 && near_(f->p[0][1], 138.375f) && near_(f->p[0][0], 160) && near_(f->p[1][0], 159) &&
            near_(f->uv[0][0], 1) && near_(f->uv[1][0], 0) && near_(f->uv[0][1], 1) && near_(f->uv[3][1], 0)) bottom++;
        if (f->kind == V3D_TOP && nearr_(f->p[0][1], 138.375f) && f->p[0][1] < 138.375f && near_(f->p[0][0], 159) && f->flat) topback++;
        if (f->kind == V3D_TOP && near_(f->p[0][1], 138)) top0++;
        if (f->kind == V3D_LEFT && near_(f->p[0][0], 159) && near_(f->p[0][1], 138.375f) && near_(f->p[1][1], 138) &&
            near_(f->uv[0][0], 0.375f) && near_(f->uv[1][0], 0)) left++;
        if (f->kind == V3D_RIGHT && nearr_(f->p[0][0], 159) && f->p[0][0] > 159 && f->flat) rightback++;
        if (f->kind == V3D_RIGHT && near_(f->p[0][0], 160)) right1++;
    }
    CHECK(n == 5 && bottom == 1 && topback == 1 && top0 == 0 && left == 1 && rightback == 1 && right1 == 0,
          "partial 55: %zu faces, bottom %d, top's reverse %d, top at 0 %d, left %d, right's reverse %d, right %d",
          n, bottom, topback, top0, left, rightback, right1);
    /* 57, the north-west corner box: its right side at x 0.375 from y 0 to 0.375 shows the right side's window of
     * the tile there, columns 1 to 0.625 (sub_004711E0: sub_00470250(right, 0.375, 0, 0.375)) */
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 57); put(20, 30, 1, 1);
    n = faces(1, 1, F, 64);
    int win = 0;
    for (size_t i = 0; i < n; i++)
        win += F[i].kind == V3D_RIGHT && near_(F[i].p[0][0], 20.375f) && near_(F[i].p[0][1], 30) && near_(F[i].p[1][1], 30.375f) &&
               near_(F[i].uv[0][0], 1) && near_(F[i].uv[1][0], 0.625f);
    CHECK(win == 1, "partial 57: the right side's window");
    /* 62 and 63 go to the plain block's drawer (sub_00471F20 -> sub_00471D60): four sides and a lid at z + 1 */
    for (int c = 62; c <= 63; c++) {
        reset(); blk(1, T, T + 1, T + 2, T + 3, T + 4, (unsigned)c); put(2, 1, 1, 1);
        size_t n = faces(0, 0, F, 64); const v3d_face_t *l = the_lid(n);
        CHECK(n == 5 && l && l->tile == T + 4, "code %d: %zu faces, a lid %d", c, n, l != NULL);
        if (l) for (int i = 0; i < 4; i++) CHECK(near_(l->p[i][2], 2), "code %d: the lid at z + 1 (%g)", c, l->p[i][2]);
    }
    /* ste's rails, (116,128): a code-63 block with only a lid, under a slope with a flat lid */
    reset(); blk(1, 0, 0, 0, 0, 0x0285, 63); put(3, 3, 1, 1);
    CHECK(faces(0, 0, F, 64) == 1 && F[0].kind == V3D_LID && F[0].tile == 0x285 && near_(F[0].p[0][2], 2), "code 63, a lid alone");
}

static void test_rotation_flip_uv(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); put(1, 1, 0, 1);
    faces(0, 0, F, 64);
    float base[4][2]; memcpy(base, F[0].uv, sizeof base);
    CHECK(near_(base[0][0], 0) && near_(base[0][1], 0) && near_(base[1][0], 1) && near_(base[1][1], 0), "plain uv");
    blk(1, 0, 0, 0, 0, T | (1u << 14), 0);
    faces(0, 0, F, 64);
    /* rotation 1: each corner takes the uv of the corner before it (NW takes SW's), as the game draws it */
    for (int i = 0; i < 4; i++) CHECK(near_(F[0].uv[i][0], base[(i + 3) & 3][0]) && near_(F[0].uv[i][1], base[(i + 3) & 3][1]), "rotation 1 corner %d", i);
    blk(1, 0, 0, 0, 0, T | (3u << 14), 0);
    faces(0, 0, F, 64);
    for (int i = 0; i < 4; i++) CHECK(near_(F[0].uv[i][0], base[(i + 1) & 3][0]) && near_(F[0].uv[i][1], base[(i + 1) & 3][1]), "rotation 3 corner %d", i);
    blk(1, 0, 0, 0, 0, T | 0x2000, 0);
    faces(0, 0, F, 64);
    for (int i = 0; i < 4; i++) CHECK(near_(F[0].uv[i][0], 1 - base[i][0]) && near_(F[0].uv[i][1], base[i][1]), "flip corner %d", i);
    /* flip, then rotation 1: (u, v) -> (1 - u, v) -> (v, u) */
    blk(1, 0, 0, 0, 0, T | 0x2000 | (1u << 14), 0);
    faces(0, 0, F, 64);
    for (int i = 0; i < 4; i++) CHECK(near_(F[0].uv[i][0], base[i][1]) && near_(F[0].uv[i][1], base[i][0]), "flip and rotation 1 corner %d", i);
    blk(1, T | (3u << 14), 0, 0, 0, 0, 0);                       /* a side takes the bits too */
    faces(0, 0, F, 64);
    CHECK(F[0].kind == V3D_LEFT && near_(F[0].uv[0][0], 0) && near_(F[0].uv[0][1], 1), "side rotation 3: corner 0's uv (1,1) turned three times is (0,1)");
    blk(1, T | (1u << 14), 0, 0, 0, 0, 9);                       /* not on a slope's side */
    faces(0, 0, F, 64);
    CHECK(near_(F[0].uv[0][0], 1) && near_(F[0].uv[0][1], 1), "slope side ignores rotation");
}

static void test_chunk_hash_changes(void) {
    reset(); blk(1, T, T, T, T, T, 0); blk(2, T + 1, T, T, T, T + 1, 0); put(1, 1, 0, 1); put(17, 1, 0, 2);
    uint64_t h[16 * 16];
    for (int i = 0; i < 256; i++) h[i] = v3d_chunk_hash(&S.m, i & 15, i >> 4);
    CHECK(h[0] != h[1], "two different chunks differ");
    CHECK(h[0] == v3d_chunk_hash(&S.m, 0, 0), "stable");
    blk(1, T, T, T, T, T + 7, 0);
    for (int i = 0; i < 256; i++) {
        uint64_t n = v3d_chunk_hash(&S.m, i & 15, i >> 4);
        CHECK((n != h[i]) == (i == 0), "chunk %d %s", i, n != h[i] ? "changed" : "did not change");
    }
}

/* The spread check: every chunk hashed between a tick's first draw and the
 * next tick's first draw, both included, whatever the draws a tick (1, 2, 3,
 * 4, uneven, or a tick with none). */
static void test_sweep_covers(void) {
    static const int pattern[] = { 1, 4, 4, 4, 3, 4, 5, 2, 2, 1, 8, 4, 4, 0, 4, 3, 3, 1, 1, 4, 6, 4 };
    const int nt = (int)(sizeof pattern / sizeof pattern[0]);
    v3d_sweep_t sw; memset(&sw, 0, sizeof sw);
    static int seen[64][V3D_NCHUNK];                 /* [tick][chunk]: hashed at the tick's draws, or at the next tick's first */
    memset(seen, 0, sizeof seen);
    int max_per_draw = 0, ticks_drawn[64], nd = 0;
    for (int t = 0; t < nt; t++) {
        for (int d = 0; d < pattern[t]; d++) {
            int r[2][2], n = v3d_sweep_next(&sw, (uint32_t)(1000 + t), r), here = 0;
            CHECK(n >= 0 && n <= 2, "tick %d draw %d: %d ranges", t, d, n);
            for (int k = 0; k < n; k++) {
                CHECK(r[k][0] >= 0 && r[k][0] < r[k][1] && r[k][1] <= V3D_NCHUNK, "range %d..%d", r[k][0], r[k][1]);
                for (int i = r[k][0]; i < r[k][1]; i++) {
                    seen[t][i] = 1, here++;
                    if (d == 0) for (int u = t - 1; u >= 0; u--) if (pattern[u]) { seen[u][i] = 1; break; }   /* the last drawn tick's round, finished */
                }
            }
            if (here > max_per_draw && t > 1 && pattern[t] == pattern[t - 1] && pattern[t] == pattern[t - 2] && pattern[t] == 4)
                max_per_draw = here;   /* steady at 4 a tick (--fps 120): a quarter each */
        }
        if (pattern[t]) ticks_drawn[nd++] = t;
    }
    for (int j = 0; j + 1 < nd; j++) {                /* the last drawn tick's round may still be open */
        int t = ticks_drawn[j], missing = 0;
        for (int i = 0; i < V3D_NCHUNK; i++) missing += !seen[t][i];
        CHECK(missing == 0, "tick %d (%d draws): %d chunks not checked by the next tick's first draw", t, pattern[t], missing);
    }
    CHECK(max_per_draw > 0 && max_per_draw <= 64, "4 steady draws a tick: %d chunks in a draw, want 64 at most", max_per_draw);
    /* a whole rebuild counts as the round of its tick: nothing more that tick */
    memset(&sw, 0, sizeof sw);
    int r[2][2];
    v3d_sweep_done(&sw, 7);
    CHECK(v3d_sweep_next(&sw, 7, r) == 0, "after done, the same tick: chunks to check");
    CHECK(v3d_sweep_next(&sw, 8, r) == 1 && r[0][0] == 0, "the next tick: a new round from chunk 0");
}

/* A chunk changed in a tick is made again within it: 4 draws a tick (--fps
 * 120), the map changed in the last chunk the round reaches, before the
 * tick's first draw. The hash of each chunk checked is compared with the one
 * kept, as map_update does. */
static void test_sweep_finds_change(void) {
    reset(); blk(1, T, T, T, T, T, 0); blk(2, T + 1, T, T, T, T + 1, 0);
    put(255, 255, 0, 1);                             /* chunk 255, the round's last */
    uint64_t kept[V3D_NCHUNK];
    for (int i = 0; i < V3D_NCHUNK; i++) kept[i] = v3d_chunk_hash(&S.m, i & 15, i >> 4);
    for (int draws = 1; draws <= 4; draws++) {
        v3d_sweep_t sw; memset(&sw, 0, sizeof sw);
        v3d_sweep_done(&sw, 1);
        for (int d = 1; d < draws; d++) { int r[2][2]; (void)v3d_sweep_next(&sw, 1, r); }
        for (uint32_t t = 2; t < 4; t++) for (int d = 0; d < draws; d++) { int r[2][2]; (void)v3d_sweep_next(&sw, t, r); }   /* steady */
        S.col[S.base[255 * 256 + 255] + 1] = 2;      /* tick 4 changes it: block 1 -> block 2 */
        int found_at = -1;
        for (uint32_t t = 4; t < 6 && found_at < 0; t++)
            for (int d = 0; d < draws && found_at < 0; d++) {
                int r[2][2], n = v3d_sweep_next(&sw, t, r);
                for (int k = 0; k < n; k++)
                    for (int i = r[k][0]; i < r[k][1]; i++) {
                        uint64_t h = v3d_chunk_hash(&S.m, i & 15, i >> 4);
                        if (h != kept[i]) { CHECK(i == 255, "%d draws: chunk %d changed", draws, i); found_at = (int)(t - 4) * 8 + d; }
                    }
            }
        CHECK(found_at >= 0 && found_at < 8, "%d draws a tick: the changed chunk found at %d (tick %d, draw %d), want within tick 4",
              draws, found_at, found_at < 0 ? -1 : 4 + found_at / 8, found_at < 0 ? -1 : found_at % 8);
        S.col[S.base[255 * 256 + 255] + 1] = 1;
    }
}

static void test_solid(void) {
    reset(); blk(1, T, T, T, T, T, 0); put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.5f, 5.5f, 2.5f) && !v3d_solid(&S.m, 5.5f, 5.5f, 3.5f) && !v3d_solid(&S.m, 6.5f, 5.5f, 2.5f), "solid");
    CHECK(v3d_solid(&S.m, 1, 1, -0.5f) && !v3d_solid(&S.m, -1, 1, 1), "ground and outside");
    /* ground type 0 is air the peds walk through: wil's fence cell (x 159 y 139 z 2: top 0x005B, bottom 0x345B,
     * a flat side with the wall bit) does not stop the camera; the camera collapsed onto the player in it */
    reset(); blk(1, 0, 0, 0x005B, 0x345B, 0, 0); S.blk[12 + 11] = 0; put(5, 5, 2, 1);
    CHECK(!v3d_solid(&S.m, 5.5f, 5.4f, 2.04f) && !v3d_solid(&S.m, 5.5f, 5.95f, 2.5f), "a fence's cell is air");
    /* an air block's wall (bit 10, not flat) stops it within the band at its own edge only */
    reset(); blk(1, T | 0x400, 0, 0, 0, 0, 0); S.blk[12 + 11] = 0; put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.05f, 5.5f, 2.5f) && !v3d_solid(&S.m, 5.5f, 5.5f, 2.5f) && !v3d_solid(&S.m, 5.95f, 5.5f, 2.5f), "an air block's wall");
    /* a slope up to its lid only: 45 degrees up (41), high to the north */
    reset(); blk(1, T, T, T, T, T, 41); put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.5f, 5.1f, 2.8f) && !v3d_solid(&S.m, 5.5f, 5.9f, 2.5f) && v3d_solid(&S.m, 5.5f, 5.9f, 2.05f), "slope");
}

/* A diagonal wall (45-48) in an air block: its face is drawn one-sided, toward the open corner, and nothing is drawn
 * behind it, so the camera's ray stops in its closed half (wil's start yard, x 156 y 139 z 2: 48 with a tiled right word
 * without the wall bit; the GTA III camera went through it and showed the void behind, the sky's colour, as a white
 * wedge). The open half stays air; a flat diagonal (drawn both sides, a see-through fence) and an untiled one stop
 * nothing. */
static void test_solid_diagonal(void) {
    /* 48, down-right: open SE, the diagonal from NE to SW in the right word */
    reset(); blk(1, 0x0C00, 0x20AD, 0x0C00, 0, 0, 48); S.blk[12 + 11] = 48 << 2; put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.2f, 5.2f, 2.5f) && v3d_solid(&S.m, 5.787f, 5.134f, 2.7f), "48: the closed NW half");
    CHECK(!v3d_solid(&S.m, 5.9f, 5.9f, 2.5f) && !v3d_solid(&S.m, 5.887f, 5.134f, 2.7f), "48: the open SE half");
    CHECK(!v3d_solid(&S.m, 5.2f, 5.2f, 3.5f), "48: not above the block");
    /* past its end, on the closed side within the band: a ray across the face 0.007 from its NE end is in the closed
     * half for 0.007 only, so the cells beyond (nothing in them here, as in wil's x 157 y 137 z 2) stop it there */
    CHECK(v3d_solid(&S.m, 5.993f, 4.95f, 2.5f) && v3d_solid(&S.m, 6.03f, 4.9f, 2.5f), "48: the closed side past the NE end");
    CHECK(v3d_solid(&S.m, 4.95f, 6.05f, 2.5f), "48: the closed side past the SW end");
    CHECK(!v3d_solid(&S.m, 5.993f, 4.8f, 2.5f) && !v3d_solid(&S.m, 6.05f, 5.05f, 2.5f) && !v3d_solid(&S.m, 5.05f, 6.05f, 2.5f),
          "48: beyond the band, or the open side, past the ends");
    {   /* every ray across the face, at any place along it and any angle into the closed side, meets a sample 0.1
         * apart (collide's march) that stops it */
        int missed = 0;
        for (int a = 0; a <= 100; a++)
            for (int k = -8; k <= 8; k++) {
                float cx = 6.0f - a / 100.0f, cy = 5.0f + a / 100.0f;           /* on the face */
                float th = 0.785398f + k * 0.18f, dx = -cosf(th), dy = -sinf(th); /* into the closed NW side */
                float o = (k * 37 + a * 13) % 10 / 100.0f;                        /* where the samples fall */
                int hit = 0;
                for (int i = 0; i < 12 && !hit; i++) {
                    float s = o + i * 0.1f;
                    hit = v3d_solid(&S.m, cx + dx * s, cy + dy * s, 2.5f);
                }
                missed += !hit;
            }
        CHECK(missed == 0, "48: %d rays across the face missed", missed);
    }
    /* 45, up-left: open NW, the left word */
    reset(); blk(1, T, 0, 0, 0, 0, 45); S.blk[12 + 11] = 45 << 2; put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.9f, 5.9f, 2.5f) && !v3d_solid(&S.m, 5.1f, 5.1f, 2.5f), "45: closed SE, open NW");
    /* 46, up-right: open NE, the right word; 47, down-left: open SW, the left word */
    reset(); blk(1, 0, T, 0, 0, 0, 46); S.blk[12 + 11] = 46 << 2; put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.1f, 5.9f, 2.5f) && !v3d_solid(&S.m, 5.9f, 5.1f, 2.5f), "46: closed SW, open NE");
    reset(); blk(1, T, 0, 0, 0, 0, 47); S.blk[12 + 11] = 47 << 2; put(5, 5, 2, 1);
    CHECK(v3d_solid(&S.m, 5.9f, 5.1f, 2.5f) && !v3d_solid(&S.m, 5.1f, 5.9f, 2.5f), "47: closed NE, open SW");
    /* the word that is not the diagonal's does not make it one; a flat or untiled diagonal is passed */
    reset(); blk(1, T, 0, 0, 0, 0, 48); S.blk[12 + 11] = 48 << 2; put(5, 5, 2, 1);
    CHECK(!v3d_solid(&S.m, 5.2f, 5.2f, 2.5f), "48 with only a left word: nothing drawn on the diagonal");
    reset(); blk(1, 0, T | 0x1000, 0, 0, 0, 48); S.blk[12 + 11] = 48 << 2; put(5, 5, 2, 1);
    CHECK(!v3d_solid(&S.m, 5.2f, 5.2f, 2.5f), "48 flat: drawn both sides, passed");
}

/* ---- ambient occlusion marks ---- */
static void put_col(int x, int y, int z0, const int *blocks, int n) {   /* n blocks stacked from level z0 */
    S.base[y * 256 + x] = S.ncol;
    S.col[S.ncol++] = (uint32_t)(z0 + n) | (uint32_t)z0 << 8;
    for (int i = 0; i < n; i++) S.col[S.ncol++] = (uint32_t)blocks[i];
    S.m.ncol = S.ncol;
}
static void blk_gt(int n, unsigned l, unsigned r, unsigned t, unsigned b, unsigned lid, unsigned slope_code, unsigned gt) {
    blk(n, l, r, t, b, lid, slope_code);
    S.blk[12 * n + 11] = (uint8_t)(slope_code << 2 | gt);
}
static v3d_face_t AF[1024];
static v3d_ao_t AO;
static size_t aofaces(int cx, int cy) {                 /* the chunk with marks on, counts in AO; also checks marks off give the same faces */
    memset(AF, 0, sizeof AF); AO = (v3d_ao_t){ .on = 1 };
    size_t n = v3d_chunk_faces_ao(&S.m, cx, cy, NULL, NULL, &AO, AF, 1024);
    static v3d_face_t A[1024], B[1024], C[1024];
    memset(A, 0, sizeof A); memset(B, 0, sizeof B); memset(C, 0, sizeof C);
    size_t na = v3d_chunk_faces(&S.m, cx, cy, A, 1024);
    size_t nb = v3d_chunk_faces_ao(&S.m, cx, cy, NULL, NULL, NULL, B, 1024);
    v3d_ao_t off = { .on = 0 };
    size_t nc = v3d_chunk_faces_ao(&S.m, cx, cy, NULL, NULL, &off, C, 1024);
    CHECK(na == n && nb == n && nc == n, "marks on or off: %zu %zu %zu %zu faces", n, na, nb, nc);
    CHECK(!memcmp(A, B, n * sizeof A[0]) && !memcmp(A, C, n * sizeof A[0]), "marks off: faces not identical to v3d_chunk_faces");
    CHECK(off.marked == 0 && off.out == 0, "marks off: counts moved");
    for (size_t i = 0; i < n; i++) CHECK(A[i].ao == 0, "marks off: face %zu ao %u", i, A[i].ao);
    for (size_t i = 0; i < n; i++) {                    /* the marks change nothing but ao */
        v3d_face_t g = AF[i]; g.ao = 0;
        CHECK(!memcmp(&g, &A[i], sizeof g), "marks on change face %zu beyond ao", i);
    }
    return n;
}
static const v3d_face_t *ao_lid_at(size_t n, int x, int y, int z) {
    for (size_t i = 0; i < n; i++) if (AF[i].kind == V3D_LID && near_(AF[i].p[0][0], (float)x) && near_(AF[i].p[0][1], (float)y) && near_(AF[i].p[0][2], (float)z + 1)) return &AF[i];
    return NULL;
}
static const v3d_face_t *ao_wall_at(size_t n, int kind, int x, int y, int z) {   /* the face of block (x,y,z)'s own side: on the block's edge, its midpoint in the edge */
    for (size_t i = 0; i < n; i++) {
        const v3d_face_t *f = &AF[i];
        if (f->kind != kind || !near_(f->p[0][2], (float)z)) continue;
        float mx = (f->p[0][0] + f->p[1][0]) / 2, my = (f->p[0][1] + f->p[1][1]) / 2;
        int lr = kind == V3D_LEFT || kind == V3D_RIGHT;
        float at = lr ? mx : my, along = lr ? my : mx, want = (float)(lr ? x : y) + (kind == V3D_RIGHT || kind == V3D_BOTTOM ? 1 : 0);
        float a0 = (float)(lr ? y : x);
        if (near_(at, want) && along > a0 && along < a0 + 1) return f;
    }
    return NULL;
}
#define AOLID(n, x, y, z) ({ const v3d_face_t *f_ = ao_lid_at(n, x, y, z); CHECK(f_, "no lid at %d,%d,%d", x, y, z); f_ ? f_->ao : 0xFFu; })
#define AOWALL(n, k, x, y, z) ({ const v3d_face_t *f_ = ao_wall_at(n, k, x, y, z); CHECK(f_, "no wall %d at %d,%d,%d", k, x, y, z); f_ ? f_->ao : 0xFFu; })
/* a full block with every side tiled and a lid */
static void full(int n) { blk_gt(n, T + 1, T + 2, T + 3, T + 4, T + 5, 0, 2); }

static void test_ao_wall_on_floor(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); full(2); put(5, 5, 1, 1); put(6, 5, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 2, "lid: edge 1 and nothing else");
    CHECK(AOWALL(n, V3D_LEFT, 6, 5, 2) == 1, "the wall's foot");
    CHECK(AO.marked == 2, "marked %u", AO.marked);
    CHECK(v3d_ao_wall(&S.m, 6, 5, 2, V3D_LEFT) && v3d_ao_wall(&S.m, 6, 5, 2, V3D_BOTTOM) && v3d_ao_wall(&S.m, 5, 5, 1, V3D_LEFT) && !v3d_ao_wall(&S.m, 5, 5, 3, V3D_LEFT) &&
          !v3d_ao_wall(&S.m, 9, 9, 2, V3D_LEFT) && !v3d_ao_wall(&S.m, -1, 5, 2, V3D_LEFT) && !v3d_ao_wall(&S.m, 6, 5, 9, V3D_LEFT), "v3d_ao_wall");
}

static void test_ao_inner_corner(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); full(2); put(5, 5, 1, 1); put(6, 5, 2, 2); put(5, 4, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 3, "lid edges 0 and 1, no corner (%u)", AOLID(n, 5, 5, 1));
    CHECK(AOWALL(n, V3D_LEFT, 6, 5, 2) == 3, "LEFT wall: foot and its b end (%u)", AOWALL(n, V3D_LEFT, 6, 5, 2));
    CHECK(AOWALL(n, V3D_BOTTOM, 5, 4, 2) == 9, "BOTTOM wall: foot and its a end (%u)", AOWALL(n, V3D_BOTTOM, 5, 4, 2));
    CHECK(AOWALL(n, V3D_TOP, 6, 5, 2) == 8 && AOWALL(n, V3D_RIGHT, 5, 4, 2) == 2, "the other two walls of the corner");
    CHECK(AO.marked == 5, "marked %u", AO.marked);
}

static void test_ao_diagonal_corner(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); full(2); put(5, 5, 1, 1); put(6, 4, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 1u << 5, "corner 1 alone (%u)", AOLID(n, 5, 5, 1));
}

static void test_ao_flat_fence(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); blk_gt(2, (T + 1) | 0x1000, 0, 0, 0, 0, 0, 0); put(5, 5, 1, 1); put(6, 5, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(n == 2 && AOLID(n, 5, 5, 1) == 0 && !v3d_ao_wall(&S.m, 6, 5, 2, V3D_LEFT), "a flat side marks nothing");
    CHECK(AO.marked == 0 && AO.out == 1, "marked %u, out %u (the fence face)", AO.marked, AO.out);
}

static void test_ao_air_building(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); blk_gt(2, T + 1, 0, 0, 0, 0, 0, 0); put(5, 5, 1, 1); put(6, 5, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 2, "an air building's tiled wall marks edge 1");
    CHECK(v3d_ao_wall(&S.m, 6, 5, 2, V3D_LEFT) && !v3d_ao_wall(&S.m, 6, 5, 2, V3D_RIGHT), "air block: wall only where a side is tiled");
}

static void test_ao_across_chunks(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); full(2); put(15, 5, 1, 1); put(16, 5, 2, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 15, 5, 1) == 2, "chunk 0's lid takes the wall from chunk 1");
    n = aofaces(1, 0);
    CHECK(AOWALL(n, V3D_LEFT, 16, 5, 2) == 1, "chunk 1's wall takes the lid from chunk 0");
}

static void test_ao_slope_lid(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(5, 4, 2, 2);      /* up: the high edge is north */
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 1, "a wall over the high edge marks it (%u)", AOLID(n, 5, 5, 1));
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(5, 6, 2, 2); put(4, 6, 2, 2); put(6, 6, 2, 2);
    n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 0, "a wall over the low edge and its corners marks nothing (%u)", AOLID(n, 5, 5, 1));
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(6, 4, 2, 2);
    n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 1u << 5, "a wall at a high corner marks it (%u)", AOLID(n, 5, 5, 1));
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(6, 5, 2, 2);        /* the east edge: corner 1 high, corner 2 low */
    n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 1) == 0, "an edge with one low corner marks nothing (%u)", AOLID(n, 5, 5, 1));
    /* the foot of a wall on a slope's high edge: both corners at 1 */
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(5, 4, 2, 2);
    n = aofaces(0, 0);
    CHECK(AOWALL(n, V3D_BOTTOM, 5, 4, 2) == 1, "the foot over a slope's high edge");
    reset(); blk(1, 0, 0, 0, 0, T, 41); full(2); put(5, 5, 1, 1); put(5, 6, 2, 2);
    n = aofaces(0, 0);
    CHECK(AOWALL(n, V3D_TOP, 5, 6, 2) == 0, "no foot over a slope's low edge");
}

static void test_ao_out_faces(void) {
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 45); put(4, 4, 1, 1);
    size_t n = aofaces(0, 0);
    CHECK(n == 4 && AO.out == 4 && AO.marked == 0, "diagonal 45: %zu faces, out %u, marked %u", n, AO.out, AO.marked);
    for (size_t i = 0; i < n; i++) CHECK(AF[i].ao == 0, "diagonal face %zu", i);
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 53); put(4, 4, 1, 1);
    n = aofaces(0, 0);
    CHECK(n == 5 && AO.out == 5 && AO.marked == 0, "half block 53: %zu faces, out %u", n, AO.out);
    reset(); blk(1, T + 1, T + 2, T + 3, T + 4, T, 41); put(4, 4, 1, 1);
    n = aofaces(0, 0);
    CHECK(n == 4 && AO.out == 3, "slope: %zu faces, the sides (3) out, the lid not: out %u", n, AO.out);
    reset(); full(1); put(4, 4, 1, 1);                    /* a plain block: all five covered */
    n = aofaces(0, 0);
    CHECK(n == 5 && AO.out == 0, "plain block: out %u", AO.out);
    reset(); blk_gt(1, (T + 1) | 0x1000, (T + 2) | 0x1000, 0, 0, T, 0, 2); put(4, 4, 1, 1);   /* a flat pair: its faces (own and reverse) are out */
    n = aofaces(0, 0);
    CHECK(AO.out == n - 1, "flat pair: %zu faces, out %u (all but the lid)", n, AO.out);
}

static void test_ao_water_none(void) {
    reset(); blk(1, 0, 0, 0, 0, T, 0); full(2); put(5, 5, 0, 1); put(6, 5, 1, 2);
    size_t n = aofaces(0, 0);
    CHECK(AOLID(n, 5, 5, 0) == 0, "a lid at z 0 gets nothing");
}

static void test_chunks_grow(void) {
    uint8_t need[V3D_NCHUNK];
    static const int want0[] = { 0, 1, 16, 17 }, want17[] = { 0, 1, 2, 16, 17, 18, 32, 33, 34 }, want255[] = { 238, 239, 254, 255 };
    struct { int c, n; const int *w; } cases[] = { { 0, 4, want0 }, { 17, 9, want17 }, { 255, 4, want255 } };
    for (int k = 0; k < 3; k++) {
        memset(need, 0, sizeof need); need[cases[k].c] = 1;
        v3d_chunks_grow(need);
        int cnt = 0; for (int i = 0; i < V3D_NCHUNK; i++) cnt += need[i];
        CHECK(cnt == cases[k].n, "chunk %d: %d chunks", cases[k].c, cnt);
        for (int j = 0; j < cases[k].n; j++) CHECK(need[cases[k].w[j]], "chunk %d: %d missing", cases[k].c, cases[k].w[j]);
    }
    memset(need, 0, sizeof need); need[0] = need[2] = 1;      /* the union, no cascade */
    v3d_chunks_grow(need);
    int cnt = 0; for (int i = 0; i < V3D_NCHUNK; i++) cnt += need[i];
    CHECK(cnt == 8 && need[1] && need[3] && !need[4] && !need[32], "two chunks: %d", cnt);
    memset(need, 0, sizeof need); need[15] = 1;               /* an edge column: nothing wraps to the next row */
    v3d_chunks_grow(need);
    CHECK(need[14] && need[30] && !need[16] && !need[0], "the right edge does not wrap");
}

static void test_ao_factor(void) {
    const float st = 0.7f, r = 0.35f;
    CHECK(near_(v3d_ao_factor(1, 0.5f, 0, st, r), 1 - st), "edge 0 at t 0");
    CHECK(near_(v3d_ao_factor(1, 0.5f, 0.175f, st, r), 1 - st * 0.25f), "edge 0 at t 0.175");
    CHECK(near_(v3d_ao_factor(1, 0.5f, 0.35f, st, r), 1.0f) && near_(v3d_ao_factor(1, 0.5f, 0.9f, st, r), 1.0f), "edge 0 at t >= 0.35");
    CHECK(near_(v3d_ao_factor(1u << 6, 1, 1, st, r), 1 - st), "corner 2 at (1,1)");
    CHECK(near_(v3d_ao_factor(1u << 6, 0.5f, 0.5f, st, r), 1.0f), "corner 2 far away");
    CHECK(near_(v3d_ao_factor(1u | 8u, 0, 0.175f, st, r), 1 - st), "two marks: the largest, not the sum");
    CHECK(v3d_ao_factor(0, 0, 0, st, r) == 1.0f && v3d_ao_factor(0xFF, 0, 0, 0, r) == 1.0f, "ao 0 or strength 0: exactly 1");
    CHECK(near_(v3d_ao_factor(2, 1, 0.5f, st, r), 1 - st) && near_(v3d_ao_factor(4, 0.5f, 1, st, r), 1 - st) && near_(v3d_ao_factor(8, 0, 0.5f, st, r), 1 - st), "edges 1, 2, 3");
    CHECK(near_(v3d_ao_factor(1u << 4, 0, 0, st, r), 1 - st) && near_(v3d_ao_factor(1u << 5, 1, 0, st, r), 1 - st) && near_(v3d_ao_factor(1u << 7, 0, 1, st, r), 1 - st), "corners 0, 1, 3");
}

static void test_ao_shade_min_on_lid(void) {
    CHECK(near_(v3d_ao_shade(1, 0.60f, 0.8f), 0.60f) && near_(v3d_ao_shade(1, 1.0f, 0.8f), 0.8f) && near_(v3d_ao_shade(0, 0.7f, 0.8f), 0.56f), "shade");
}

/* ---- the real maps ---- */
static int real_maps(void) {
    const char *dir = getenv("GTA2_DATA");
    if (!dir || !*dir) dir = "gta2-game/extracted/data";
    static const char *names[] = { "wil.gmp", "ste.gmp", "bil.gmp" };
    int found = 0;
    for (int k = 0; k < 3; k++) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, names[k]);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
        uint8_t *buf = malloc((size_t)n);
        if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { fprintf(stderr, "FAIL reading %s\n", path); fails++; fclose(f); free(buf); continue; }
        fclose(f); found++;
        v3d_dmap_t m;
        if (v3d_dmap_from_file(buf, (size_t)n, &m)) { fprintf(stderr, "FAIL %s: no DMAP\n", names[k]); fails++; free(buf); continue; }
        size_t total = 0, counts[5] = { 0 }, bad = 0, blocks = 0;
        v3d_face_t *fb = NULL; size_t fcap = 0;
        for (int cy = 0; cy < 16; cy++) for (int cx = 0; cx < 16; cx++) {
            size_t need = v3d_chunk_faces(&m, cx, cy, NULL, 0);
            if (need > fcap) { fcap = need; fb = realloc(fb, fcap * sizeof *fb); }
            size_t got = need ? v3d_chunk_faces(&m, cx, cy, fb, fcap) : 0;
            if (got != need) { fprintf(stderr, "FAIL %s chunk %d,%d: %zu then %zu\n", names[k], cx, cy, need, got); fails++; }
            for (size_t i = 0; i < got; i++) {
                counts[fb[i].kind]++;
                for (int c = 0; c < 4; c++) {
                    const float *p = fb[i].p[c];
                    if (!(p[0] >= 0 && p[0] <= 256 && p[1] >= 0 && p[1] <= 256 && p[2] >= 0 && p[2] <= 8)) bad++;
                    if (!(fb[i].uv[c][0] >= 0 && fb[i].uv[c][0] <= 1 && fb[i].uv[c][1] >= 0 && fb[i].uv[c][1] <= 1)) bad++;
                }
                if (fb[i].tile == 0 || fb[i].tile > 1022) bad++;
            }
            total += got;
            (void)v3d_chunk_hash(&m, cx, cy);
        }
        double best = 1e9;                           /* the change check's cost: all 256 chunks hashed, best of 5 */
        for (int rep = 0; rep < 5; rep++) {
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            uint64_t sum = 0;
            for (int i = 0; i < 256; i++) sum += v3d_chunk_hash(&m, i & 15, i >> 4);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            double ms = (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-6;
            if (ms < best) best = ms;
            CHECK(sum != 0, "%s: no hash", names[k]);
        }
        {   /* the marks: counts, the whole map's time with and without, and the worst chunk with its 8 neighbours */
            v3d_ao_t ao = { .on = 1 };
            size_t total_ao = 0;
            double t_on = 1e9, t_off = 1e9, worst = 0; int worst_c = 0;
            for (int rep = 0; rep < 3; rep++) for (int mode = 0; mode < 2; mode++) {
                struct timespec t0, t1;
                ao = (v3d_ao_t){ .on = mode == 0 };
                total_ao = 0;
                clock_gettime(CLOCK_MONOTONIC, &t0);
                for (int c = 0; c < 256; c++) total_ao += v3d_chunk_faces_ao(&m, c & 15, c >> 4, NULL, NULL, &ao, fb, fcap);
                clock_gettime(CLOCK_MONOTONIC, &t1);
                double ms = (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-6;
                if (mode == 0 && ms < t_on) t_on = ms;
                if (mode == 1 && ms < t_off) t_off = ms;
            }
            ao = (v3d_ao_t){ .on = 1 };
            total_ao = 0;
            for (int c = 0; c < 256; c++) total_ao += v3d_chunk_faces_ao(&m, c & 15, c >> 4, NULL, NULL, &ao, fb, fcap);
            CHECK(total_ao == total, "%s: marks on gave %zu faces, off %zu", names[k], total_ao, total);
            for (int c = 0; c < 256; c++) {
                struct timespec t0, t1;
                v3d_ao_t tmp = { .on = 1 };
                clock_gettime(CLOCK_MONOTONIC, &t0);
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                    int cx = (c & 15) + dx, cy = (c >> 4) + dy;
                    if ((unsigned)cx < 16 && (unsigned)cy < 16) (void)v3d_chunk_faces_ao(&m, cx, cy, NULL, NULL, &tmp, fb, fcap);
                }
                clock_gettime(CLOCK_MONOTONIC, &t1);
                double ms = (double)(t1.tv_sec - t0.tv_sec) * 1e3 + (double)(t1.tv_nsec - t0.tv_nsec) * 1e-6;
                if (ms > worst) worst = ms, worst_c = c;
            }
            printf("%s ao: %zu faces, %u marked, %u out; the map in %.1f ms with marks, %.1f ms without; worst chunk + 8 neighbours %.2f ms (chunk %d)\n",
                   names[k], total_ao, ao.marked, ao.out, t_on, t_off, worst, worst_c);
        }
        for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) for (int z = 0; z < 8; z++) if (v3d_block(&m, x, y, z)) blocks++;
        CHECK(bad == 0, "%s: %zu corners/uv/tiles out of range", names[k], bad);
        CHECK(total > 0, "%s: no faces", names[k]);
        if (k == 0) {
            /* wil's start yard: the GTA III camera's ray (pivot 0.4 over the player at 157.89,139.13,2; the boom 2
             * blocks west at 90 degrees) crosses the diagonal wall at (156,139,2); a sample in its closed half
             * stops it before x 156, past which the map has no faces (the white wedge) */
            int stop = 0;
            for (int i = 1; i <= 20 && !stop; i++) {
                float s = i / 20.0f;
                stop = v3d_solid(&m, 157.887f - 2.0f * s, 139.134f, 2.4f + 0.536f * s) ? i : 0;
            }
            CHECK(stop > 0 && 157.887f - 2.0f * stop / 20.0f > 156.0f, "wil: the start yard's diagonal wall does not stop the camera's ray (%d)", stop);
            /* the same yard, the player at 157.99,138.22 and the boom 2 blocks north at 180 degrees: the ray crosses
             * the diagonal wall at (157,138,2) 0.01 from its NE end, into the building (x 157 y 137 z 2: no faces
             * inside, its roof at z 4 and 5); it stops before y 138 */
            stop = 0;
            for (int i = 1; i <= 20 && !stop; i++) {
                float s = i / 20.0f;
                stop = v3d_solid(&m, 157.9897f, 138.2232f - 2.0f * s, 2.4f + 0.536f * s) ? i : 0;
            }
            CHECK(stop > 0 && 138.2232f - 2.0f * stop / 20.0f > 137.88f, "wil: the ray north past the diagonal wall's end is not stopped (%d)", stop);
        }
        printf("%s: %zu faces (lid %zu, left %zu, right %zu, top %zu, bottom %zu) from %zu blocks in the grid, %u block types; "
               "the 256 chunks hashed in %.2f ms\n", names[k], total, counts[0], counts[1], counts[2], counts[3], counts[4], blocks,
               m.nblocks, best);
        free(fb); v3d_dmap_free(&m); free(buf);
    }
    return found;
}

int main(void) {
    test_cube(); test_air_and_zero_faces(); test_flat_pair(); test_slope_26(); test_slope_7(); test_slope_45();
    test_diagonal_wall_45(); test_diagonal_walls_46_48(); test_diagonal_slopes_49_52(); test_partial_53_61(); test_rotation_flip_uv(); test_chunk_hash_changes(); test_solid(); test_solid_diagonal();
    test_sweep_covers(); test_sweep_finds_change();
    test_ao_wall_on_floor(); test_ao_inner_corner(); test_ao_diagonal_corner(); test_ao_flat_fence(); test_ao_air_building();
    test_ao_across_chunks(); test_ao_slope_lid(); test_ao_out_faces(); test_ao_water_none(); test_chunks_grow(); test_ao_factor();
    test_ao_shade_min_on_lid();
    int found = real_maps();
    if (fails) { printf("FAILED (%d)\n", fails); return 1; }
    if (!found) { printf("synthetic cases passed; no map under GTA2_DATA: real-map part skipped\n"); return 77; }
    printf("all passed\n");
    return 0;
}
