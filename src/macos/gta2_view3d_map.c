/*
 * gta2_view3d_map.c - GTA2 in 3D: the city's faces from the map's blocks.
 * See gta2_view3d_map.h. Format: https://gtamp.com/gta2/gta2-gmp-map-file-format/
 * (GBH Map Format v8.2). Comments marked INFERRED are guesses the spec does
 * not settle; the later tasks check them against the game's own picture.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_view3d_map.h"

/* ---- reading the map ---- */

static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }  /* little-endian host */
static uint16_t rd16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

int v3d_gbmp_chunk(const uint8_t *gmp, size_t n, const char tag[4], const uint8_t **p, size_t *len) {
    if (!gmp || !tag || !p || !len || n < 6 || memcmp(gmp, "GBMP", 4) != 0) return -1;
    size_t at = 6;                                    /* "GBMP" and a u16 version, then chunks: type[4], u32 size, data */
    while (at + 8 <= n) {
        uint32_t sz = rd32(gmp + at + 4);
        if (sz > n - (at + 8)) return -1;
        if (memcmp(gmp + at, tag, 4) == 0) { *p = gmp + at + 8; *len = sz; return 0; }
        at += 8 + (size_t)sz;
    }
    return 1;
}

int v3d_dmap_from_file(const uint8_t *gmp, size_t n, v3d_dmap_t *out) {
    const uint8_t *d; size_t sz;
    if (!out || v3d_gbmp_chunk(gmp, n, "DMAP", &d, &sz) != 0) return -1;
    if (sz < 0x40000 + 4) return -1;
    void *copy = NULL;
    if ((uintptr_t)d & 3) {                           /* the arrays are read as u32: a chunk at an odd offset (bil.gmp) is copied */
        copy = malloc(sz);
        if (!copy) return -1;
        memcpy(copy, d, sz);
        d = copy;
    }
    uint32_t ncol = rd32(d + 0x40000);
    if (ncol > (sz - 0x40008) / 4) { free(copy); return -1; }
    size_t at = 0x40004 + 4 * (size_t)ncol;
    if (at + 4 > sz) { free(copy); return -1; }
    uint32_t nb = rd32(d + at);
    if (nb > (sz - at - 4) / 12) { free(copy); return -1; }
    out->base = (const uint32_t *)(const void *)d;
    out->ncol = ncol;
    out->colwords = (const uint32_t *)(const void *)(d + 0x40004);
    out->nblocks = nb;
    out->blocks = d + at + 4;
    out->owned = copy;
    return 0;
}

void v3d_dmap_free(v3d_dmap_t *m) {
    if (m) { free(m->owned); memset(m, 0, sizeof *m); }
}

const uint8_t *v3d_block(const v3d_dmap_t *m, int x, int y, int z) {
    if (!m || !m->base || (unsigned)x > 255 || (unsigned)y > 255 || (unsigned)z > 7) return NULL;
    uint32_t i = m->base[y * 256 + x];
    if (i >= m->ncol) return NULL;
    uint32_t w = m->colwords[i];
    int height = w & 0xFF, off = (w >> 8) & 0xFF;       /* the lift: z >= height or z < offset is air */
    if (z >= height || z < off) return NULL;
    if (i + 1 + (uint32_t)(z - off) >= m->ncol) return NULL;
    uint32_t b = m->colwords[i + 1 + (z - off)];
    if (b == 0 || b >= m->nblocks) return NULL;         /* block 0 is air */
    return m->blocks + 12 * (size_t)b;
}

/* ---- slopes ---- */

/* INFERRED heights (the spec gives no numbers): 26 degrees in two steps, low
 * 0->0.5 and high 0.5->1; 7 degrees in eight steps, step k k/8->(k+1)/8; 45
 * degrees 0->1. "Up" has its high edge toward -y (north), "down" +y, "left"
 * -x, "right" +x. The low edge gets lo, the high edge hi. */
int v3d_slope(int code, float *lo, float *hi) {
    int dir;
    if (code < 1 || code > 44) return -1;
    if (code <= 8)       { dir = (code - 1) / 2; *lo = 0.5f * ((code - 1) & 1); *hi = *lo + 0.5f; }
    else if (code <= 40) { dir = (code - 9) / 8; int k = (code - 9) % 8; *lo = k / 8.0f; *hi = (k + 1) / 8.0f; }
    else                 { dir = code - 41; *lo = 0; *hi = 1; }
    return dir;
}

/* A slope's lid height above its block's floor at fx, fy (0..1 in the block). */
static float slope_at(int code, float fx, float fy) {
    float lo, hi;
    int dir = v3d_slope(code, &lo, &hi);
    float t = dir == 0 ? 1 - fy : dir == 1 ? fy : dir == 2 ? 1 - fx : fx;   /* up, down, left, right: 1 at the high edge */
    return lo + (hi - lo) * t;
}

/* The ground under x, y near z: the first block of ground type road,
 * pavement or field (the type v3d_solid counts) from the level z + 0.5 is in
 * down to two levels under z whose top is not above z + 0.5; that top: a
 * slope's height there (1-44), else the block's top. */
int v3d_ground_z(const v3d_dmap_t *m, float x, float y, float z, float *out) {
    if (!m || !(x >= 0 && y >= 0 && x < 256 && y < 256)) return -1;
    int top = (int)floorf(z + 0.5f), bottom = (int)floorf(z) - 2;
    if (top > 7) top = 7;
    if (bottom < 0) bottom = 0;
    float fx = x - floorf(x), fy = y - floorf(y);
    for (int lv = top; lv >= bottom; lv--) {
        const uint8_t *b = v3d_block(m, (int)x, (int)y, lv);
        if (!b || !(b[11] & 3)) continue;
        int code = b[11] >> 2;
        float h = (float)lv + (code >= 1 && code <= 44 ? slope_at(code, fx, fy) : 1.0f);
        if (h > z + 0.5f) continue;                      /* a roof over the place, not its ground */
        *out = h;
        return 0;
    }
    return -1;
}

/* ---- faces ---- */

enum { L, R, T, B };                                    /* a block's side words, in the file's order; kind = 1 + this */

typedef struct {
    v3d_face_t *out; size_t cap, n;
    int (*skip)(void *ctx, int x, int y, int z, int kind); void *sctx;   /* a face the callback refuses is not emitted */
    int bx, by, bz;                                     /* the block being made */
    const v3d_dmap_t *m; v3d_ao_t *ao;                  /* ao: marks on (non-NULL and ->on) */
    int cov;                                            /* the face emit gets next is covered by the rule: 0 no, 1 a lid, 2 a plain block's own side */
    const float *lh;                                    /* that lid's heights, for cov 1 */
    int plain;                                          /* block_faces is in a plain block's box_sides */
} fctx;

static int has_tile(unsigned w) { unsigned t = w & 0x3FF; return t != 0 && t != 1023; }  /* 0 none, 1023 the dummy */

static unsigned ao_lid(const v3d_dmap_t *m, int x, int y, int z, const float h[4]);
static unsigned ao_wall_marks(const v3d_dmap_t *m, int x, int y, int z, int e);

static void emit(fctx *c, const float p[4][3], const float uv[4][2], unsigned word, int kind) {
    if (c->skip && c->skip(c->sctx, c->bx, c->by, c->bz, kind)) return;
    if (c->n < c->cap) {
        v3d_face_t *f = &c->out[c->n];
        memcpy(f->p, p, sizeof f->p);
        memcpy(f->uv, uv, sizeof f->uv);
        f->tile = (uint16_t)(word & 0x3FF);
        f->light = kind == V3D_LID ? (uint8_t)((word >> 10) & 3) : 0;   /* a side's bits 10-11 are wall and bullet: not drawn */
        f->flat = (uint8_t)((word >> 12) & 1);
        f->two_sided = f->flat;                         /* flat faces are drawn from both sides (spec) */
        f->kind = (uint8_t)kind;
        f->ao = 0;
        if (c->ao) {
            if (c->cov == 1) f->ao = (uint8_t)ao_lid(c->m, c->bx, c->by, c->bz, c->lh);
            else if (c->cov == 2) f->ao = (uint8_t)ao_wall_marks(c->m, c->bx, c->by, c->bz, kind - 1);
            if (f->ao) c->ao->marked++;
            if (!c->cov) c->ao->out++;
        }
    }
    c->n++;
}

/* The word's flip (bit 13) and rotation (bits 14-15, x90 degrees), on each
 * corner's texel coordinate (u, v): mirrored first (u -> 1 - u), then turned
 * r times by (u, v) -> (v, 1 - u). For a lid, with the corners NW, NE, SE,
 * SW at (0,0), (1,0), (1,1), (0,1), rotation 1 gives each corner the texel
 * coordinate of the corner before it (NW takes SW's). Checked against the
 * game's own picture (Task 5's top-down check): in wil, the road lids around
 * (168..170, 134..137) - tiles 275-278 with rotations 1 and 3, two of them
 * flipped - match the game's picture in this orientation and in none of the
 * other seven (the order the first version inferred, corner i taking corner
 * i + r's after the flip, turned them the other way). */
static void xform(float uv[4][2], unsigned word) {
    int r = (word >> 14) & 3;
    for (int i = 0; i < 4; i++) {
        float u = uv[i][0], v = uv[i][1];
        if (word & 0x2000) u = 1.0f - u;
        for (int k = 0; k < r; k++) { float t = u; u = v; v = 1.0f - t; }
        uv[i][0] = u, uv[i][1] = v;
    }
}

/* A lid or a wall of 3 or 4 points; a triangle repeats its last point. */
static void tri_fix(float p[4][3], float uv[4][2], int n) {
    if (n == 3) { memcpy(p[3], p[2], sizeof p[3]); memcpy(uv[3], uv[2], sizeof uv[3]); }
}

/* A wall on the segment a->b (xy), from z to z+ha at a and z+hb at b, its
 * corners bottom-a, bottom-b, top-b, top-a. The tile's column is ua at a and
 * ub at b; its top is cut at the wall's height. */
static void wall(fctx *c, int kind, unsigned word, float ax, float ay, float bx, float by,
                 float z, float ha, float hb, float ua, float ub, int xf) {
    if (!has_tile(word) || (ha <= 0 && hb <= 0)) return;
    float p[4][3] = { { ax, ay, z }, { bx, by, z }, { bx, by, z + hb }, { ax, ay, z + ha } };
    float uv[4][2] = { { ua, 1 }, { ub, 1 }, { ub, 1 - hb }, { ua, 1 - ha } };
    if (xf) xform(uv, word);
    emit(c, p, uv, word, kind);
}

/* The corners, 0 NW, 1 NE, 2 SE, 3 SW (in the lid's order), and the corners
 * each side runs between, a to b. */
static const int CX[4] = { 0, 1, 1, 0 }, CY[4] = { 0, 0, 1, 1 };
static const int EA[4] = { 3, 1, 0, 2 }, EB[4] = { 0, 2, 1, 3 };   /* L: SW->NW, R: NE->SE, T: NW->NE, B: SE->SW */

/* The tile's column at the point (ox, oy) of the block (0..1) on side e's face: the game's rule, CHECKED in the
 * lift. Every side face goes through sub_0046BEA0 (0x0046BEA0): the flag word's bits 0x60 pick the tile's four
 * corners P0..P3 (0x00 and 0x40: (0,0) (1,0) (1,1) (0,1), 0x40 with bits 8 and 0x10 toggled; 0x20: (0,1) (0,0)
 * (1,0) (1,1); 0x60: (1,0) (1,1) (0,1) (0,0)), bit 8 swaps P0/P1 and P2/P3, bit 0x10 P0/P3 and P1/P2, and vertex
 * slot i (0x6632A0 + 0x20 i) gets Pi. The flag word is the side's table at word >> 13: left 0x5930D4 (0x23 0x33
 * 0x43 ...), right 0x5930F4 (0x64 0x74 0x04 ...), top 0x593114 (0x41 0x49 0x61 ...), bottom 0x593134 (0x02 0x0A
 * 0x22 ...); the lid's is 0x593154 (0 8 0x20 ...). The slots' corners (the left drawer sub_0046C2C0 and the left
 * helper sub_00470060: A0 bottom-NW, C0 top-NW, E0 top-SW, 300 bottom-SW; the right ones sub_0046C7F0 and
 * sub_00470250: A0 top-NE, C0 bottom-NE, E0 bottom-SE, 300 top-SE; the top sub_0046CE30 and sub_00470440: A0
 * bottom-NW, C0 bottom-NE, E0 top-NE, 300 top-NW; the bottom sub_0046D9A0 and sub_00470620: A0 top-SW, C0 top-SE,
 * E0 bottom-SE, 300 bottom-SW) run clockwise as seen from outside, as the lid's NW, NE, SE, SW do from above.
 * Worked through for all 8 flip/rotation values of the four sides and the lid (40 cases), every one gives the
 * same picture: the tile upright as seen from outside, its column 0 on the viewer's left (the left side's north
 * end, the right side's south end, the top side's east end, the bottom side's west end), flipped and turned as
 * xform does on a lid - which Task 5 checked on wil's road lids. The helpers draw a face narrower than the
 * block (partial blocks, below) with the corners' texel coordinates P0 + s (P3 - P0) + t (P1 - P0)
 * (sub_0046C0C0), s and t the corners' offsets in the block: the window of the tile that the block's full face
 * would show there. Task 5 had measured the right and bottom sides this way round (bil, ste) and had kept the
 * left and top the other way; the rule here turns those two. */
static float side_u(int e, float ox, float oy) {
    switch (e) { case L: return oy; case R: return 1 - oy; case T: return 1 - ox; default: return ox; }
}

unsigned v3d_side_mirror = V3D_SIDE_MIRROR_DEFAULT;

/* A face of side e's kind, facing as side e does, on the line `at` (x for the left and right sides, y for the top
 * and bottom) from r0 to r1 along it (0..1 in the block), h0 and h1 high at r0 and r1. One-sided: the game's side
 * drawers and helpers draw a side only when its top edge projects beyond its bottom one (sub_0046C2C0 at
 * 0x0046C31A, sub_00470620 at 0x0047069C), flat or not; a flat side's back is the other word's reverse
 * (box_sides). */
static void side_face(fctx *c, int e, unsigned word, float x, float y, float z, float at, float r0, float r1,
                      float h0, float h1, int xf) {
    int lr = e == L || e == R, rev = e == L || e == B;          /* a->b runs toward r0 on the left and bottom sides */
    float ra = rev ? r1 : r0, rb = rev ? r0 : r1, ha = rev ? h1 : h0, hb = rev ? h0 : h1;
    float ax = lr ? at : ra, ay = lr ? ra : at, bx = lr ? at : rb, by = lr ? rb : at;
    float ua = side_u(e, ax, ay), ub = side_u(e, bx, by);
    if (v3d_side_mirror >> e & 1) ua = 1 - ua, ub = 1 - ub;
    size_t n0 = c->n;
    wall(c, 1 + e, word, x + ax, y + ay, x + bx, y + by, z, ha, hb, ua, ub, xf);
    for (size_t i = n0; i < c->n && i < c->cap; i++) c->out[i].two_sided = 0;
}

/* Side e at the block's own edge, the lid's heights h at its ends. */
static void edge_wall(fctx *c, int e, unsigned word, float x, float y, float z, const float h[4], int xf) {
    static const int R0[4] = { 0, 1, 0, 3 }, R1[4] = { 3, 2, 1, 2 };   /* the corners at r 0 and r 1 */
    side_face(c, e, word, x, y, z, e == R || e == B ? 1.0f : 0.0f, 0, 1, h[R0[e]], h[R1[e]], xf);
}

/* A box's four sides, [x0,x1] x [y0,y1] in the block, full height: the game's plain block sub_00471D60 (the box
 * 0..1) and the partial blocks' nine drawers (sub_00471C30's table at 0x00471C8C: 53 0x004709E0, 54 0x00470BE0,
 * 55 0x00470DE0, 56 0x00470FE0, 57-60 0x004711E0..0x00471810, 61 0x00471A20), CHECKED in the lift. Each side is
 * drawn by its own drawer or helper (sub_00470060 left, sub_00470250 right, sub_00470440 top, sub_00470620
 * bottom: (word, a1, a2, a3), the left and right at x a1 from y a2 to a3, the top and bottom at y a3 from x a1 to
 * a2), the bounds read from [0x6634B4] 0, [0x663450] 1, [0x6634FC] 0x1800 and [0x6635B8] 0x2800 (14-bit fixed
 * point: 0.375 and 0.625, set at 0x0052C050 and 0x0052C070); e.g. 55 draws its bottom with sub_00470620(bottom,
 * 0, 1, 0.375) at 0x00470FAC, wil's "JESUS SAVES" sign at (159..160,138,3). Before the four sides, a pair whose
 * two words are both set and one of them flat draws the other word again, flat bit or'd, at the flat side's line,
 * by the other word's own helper (so facing as that side does, and mapped as it is): 0x00471D85..0x00471E4E in
 * sub_00471D60, the first four calls in each partial drawer. A side's own face is then drawn unless the opposite
 * word is set and flat and its own is not (0x00470ED7..0x00470FAC). bil's rose windows, blocks (42,101..102,3..4)
 * left 0x1D84 flat and right 0x8184 / 0x2184 / 0xA184 / 0x0184: the flat left face at x 42 facing west, and the
 * right words at x 42 facing east - the window from inside the church, each quarter turned by its word. */
/* A reverse stands this far into its own block, in front of the neighbour's side on the same line facing the
 * same way (bil's rose windows at x 42: block 41's right side 0x0CA5 / 0x0CA2 there too). The game draws the
 * nearer block first: the loop at 0x004724C1..0x0047250A adds each level's blocks ring by ring from the screen's
 * edge inward (sub_0046BB90), and sub_004720E0 draws the list from its end (0x004720ED, 8 bytes back a block at
 * 0x00472105), so the block on the face's own side - the nearer one whenever the face is seen - wins the tie.
 * 1/256 block, a quarter of a texel. */
#define REV_IN (1.0f / 256)

static void box_sides(fctx *c, const unsigned s[4], float x, float y, float z, float x0, float x1, float y0, float y1) {
    const float at[4] = { x0, x1, y0, y1 }, r0[4] = { y0, y0, x0, x0 }, r1[4] = { y1, y1, x1, x1 };
    for (int e = 0; e < 4; e++) {
        int o = e ^ 1, oflat = s[o] && (s[o] & 0x1000);
        if (s[e] && oflat) side_face(c, e, s[e] | 0x1000, x, y, z, at[o] + (e == L || e == T ? -REV_IN : REV_IN), r0[e], r1[e], 1, 1, 1);
        if (s[e] && !(oflat && !(s[e] & 0x1000))) {
            c->cov = c->plain && !(s[e] & 0x1000) ? 2 : 0;   /* the own face of a plain block, not flat */
            side_face(c, e, s[e], x, y, z, at[e], r0[e], r1[e], 1, 1, 1);
            c->cov = 0;
        }
    }
}

/* A free-standing triangle or quad with the normal pointed toward (tx,ty)
 * seen from above: swaps p0 and p1 when it is not. */
static void orient(float p[4][3], float uv[4][2], float tx, float ty) {
    float a[3], b[3];
    for (int i = 0; i < 3; i++) { a[i] = p[1][i] - p[0][i]; b[i] = p[2][i] - p[0][i]; }
    float nx = a[1] * b[2] - a[2] * b[1], ny = a[2] * b[0] - a[0] * b[2];
    float cx = (p[0][0] + p[1][0] + p[2][0]) / 3, cy = (p[0][1] + p[1][1] + p[2][1]) / 3;
    if (nx * (tx - cx) + ny * (ty - cy) < 0) {
        for (int i = 0; i < 3; i++) { float t = p[0][i]; p[0][i] = p[1][i]; p[1][i] = t; }
        for (int i = 0; i < 2; i++) { float t = uv[0][i]; uv[0][i] = uv[1][i]; uv[1][i] = t; }
        memcpy(p[3], p[2], sizeof p[3]); memcpy(uv[3], uv[2], sizeof uv[3]);
    }
}

/* A slope's lid heights at NW, NE, SE, SW: dir (v3d_slope's) picks the high edge. */
static void slope_heights(int dir, float lo, float hi, float h[4]) {
    static const int HI[4][4] = { { 1, 1, 0, 0 }, { 0, 0, 1, 1 }, { 1, 0, 0, 1 }, { 0, 1, 1, 0 } };  /* up, down, left, right */
    for (int i = 0; i < 4; i++) h[i] = HI[dir][i] ? hi : lo;
}

/* The block's own faces. */
static void block_faces(fctx *c, int x, int y, int z, const uint8_t *blk) {
    c->bx = x, c->by = y, c->bz = z, c->cov = 0, c->plain = 0;
    unsigned s[4] = { rd16(blk), rd16(blk + 2), rd16(blk + 4), rd16(blk + 6) };
    unsigned lid = rd16(blk + 8);
    int code = blk[11] >> 2;                            /* slope_type bits 2-7 */
    float fx = (float)x, fy = (float)y, fz = (float)z;
    float h[4] = { 1, 1, 1, 1 };                        /* the lid's height above z at NW, NE, SE, SW */
    int mode = 0;                                       /* 0 plain/sloped lid, 1 diagonal wall, 2 diagonal slope, 3 partial box */

    /* 62 and 63 are drawn as a plain block, CHECKED in the lift: sub_00471F20 dispatches on the slope byte & 0xFC
     * (0x00472063..0x004720CC): 0xB4..0xC0 (45-48) to sub_0046EDD0, 0xC4..0xD0 (49-52) to sub_0046EE40, 0xD4..0xF4
     * (53-61) to sub_00471C30, 0x04..0xB0 (1-44) to sub_00471CE0, and the rest - 0, 62 (0xF8) and 63 (0xFC) - to
     * sub_00471D60, the plain block's drawer: its side pairs, then the lid (sub_0046DFE0, at z + 1 whatever the
     * slope byte, which it does not read) when the lid word is not 0. ste's rails at (116-117,128,1) are such a
     * lid under a flat slope (Task 5's first window). */
    if (code >= 62) code = 0;

    if (code >= 1 && code <= 44) {
        float lo, hi;                                   /* INFERRED heights: see v3d_slope */
        int dir = v3d_slope(code, &lo, &hi);
        slope_heights(dir, lo, hi, h);
    } else if (code >= 45 && code <= 48) mode = 1;
    else if (code >= 49 && code <= 52) mode = 2;
    else if (code >= 53) mode = 3;
    int sloped = code >= 1 && code <= 52;               /* flip and rotation are not supported on a slope's sides */

    if (mode == 0) {
        if (has_tile(lid)) {
            float p[4][3], uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
            for (int i = 0; i < 4; i++) { p[i][0] = fx + CX[i]; p[i][1] = fy + CY[i]; p[i][2] = fz + h[i]; }
            xform(uv, lid);
            c->cov = z >= 1 && !(lid & 0x1000) ? 1 : 0, c->lh = h;   /* water (z 0) and flat lids: out */
            emit(c, p, uv, lid, V3D_LID);
            c->cov = 0;
        }
        /* A block draws its own side words at its own edges (box_sides). On a slope (1-44: sub_00471CE0, which
         * jumps by the slope's direction to sub_0046EF10, 0x0046F370, 0x0046F7C0 or 0x0046FC10; not ported) each wall reaches the lid's height at both ends, with
         * no flat pairs and the word's flip and rotation not followed. */
        if (!sloped) { c->plain = 1; box_sides(c, s, fx, fy, fz, 0, 1, 0, 1); c->plain = 0; }
        else for (int e = 0; e < 4; e++) edge_wall(c, e, s[e], fx, fy, fz, h, 0);
        return;
    }

    if (mode == 1) {
        /* INFERRED: 45-48 are up-left, up-right, down-left, down-right; the name is the way the diagonal
         * wall faces, so the solid triangle is on the opposite side (up-left keeps SE, up-right SW,
         * down-left NE, down-right NW), with its two right-angle edges as ordinary walls. The diagonal
         * wall takes the left word for the two "left" blocks and the right word for the others (the
         * spec: data from left/right side). */
        static const int M[4] = { 0, 1, 3, 2 };         /* the corner left out: NW, NE, SW, SE */
        int miss = M[code - 45];
        float p[4][3], uv[4][2];
        int k = 0;
        for (int q = 0; q < 4; q++) if (q != miss) {
            p[k][0] = fx + CX[q]; p[k][1] = fy + CY[q]; p[k][2] = fz + 1;
            uv[k][0] = (float)CX[q]; uv[k][1] = (float)CY[q]; k++;
        }
        tri_fix(p, uv, 3);
        xform(uv, lid);
        if (has_tile(lid)) emit(c, p, uv, lid, V3D_LID);
        int right = (miss + 2) & 3, d0 = (miss + 1) & 3, d1 = (miss + 3) & 3;
        float nx = CX[miss] - 0.5f, ny = CY[miss] - 0.5f;
        float ax = fx + CX[d0], ay = fy + CY[d0], bx = fx + CX[d1], by = fy + CY[d1];
        if ((bx - ax) * -ny + (by - ay) * nx < 0) { float t; t = ax; ax = bx; bx = t; t = ay; ay = by; by = t; }
        int left = (miss == 0 || miss == 3);            /* up-left (NW) and down-left (SW) */
        wall(c, left ? V3D_LEFT : V3D_RIGHT, left ? s[L] : s[R], ax, ay, bx, by, fz, 1, 1, 0, 1, 0);
        for (int e = 0; e < 4; e++)                     /* the two edges that meet at the right-angle corner */
            if (EA[e] == right || EB[e] == right) edge_wall(c, e, s[e], fx, fy, fz, h, 0);
        return;
    }

    if (mode == 2) {
        /* INFERRED: 49-52 are up-left, up-right, down-left, down-right: the corner F the slope falls to
         * (NW, NE, SW, SE). A 4-sided one is a plane, 0 at F, 1 at the opposite corner O, 0.5 at the
         * others. Its walls: the spec says only that "the small triangles under a 4-sided slope are not
         * drawn". INFERRED: those are the two edges that touch F (heights 0 to 0.5); the two edges that touch
         * O (0.5 to 1) are not small triangles and are drawn, each as a trapezoid up to the lid. Task 5's
         * top-down check settles whether the spec meant fewer. A 3-sided
         * one (lid tile 1023, a spire) has no lid: it is the triangle A,B,O (the two corners next to O at
         * 0, O at 1) with the walls on the two edges that touch O; the sloped face takes the left word
         * on the west blocks and the right word on the east ones. */
        static const int F[4] = { 0, 1, 3, 2 };
        int f = F[code - 49], o = (f + 2) & 3;
        if ((lid & 0x3FF) != 1023) {
            for (int i = 0; i < 4; i++) h[i] = i == f ? 0.0f : i == o ? 1.0f : 0.5f;
            if (has_tile(lid)) {
                float p[4][3], uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
                for (int i = 0; i < 4; i++) { p[i][0] = fx + CX[i]; p[i][1] = fy + CY[i]; p[i][2] = fz + h[i]; }
                xform(uv, lid);
                emit(c, p, uv, lid, V3D_LID);
            }
            for (int e = 0; e < 4; e++)
                if (EA[e] == o || EB[e] == o) edge_wall(c, e, s[e], fx, fy, fz, h, 0);
            return;
        }
        for (int i = 0; i < 4; i++) h[i] = i == o ? 1.0f : 0.0f;
        int a = (o + 1) & 3, b = (o + 3) & 3;
        float p[4][3] = { { fx + CX[a], fy + CY[a], fz }, { fx + CX[b], fy + CY[b], fz }, { fx + CX[o], fy + CY[o], fz + 1 }, { 0 } };
        float uv[4][2] = { { 0, 1 }, { 1, 1 }, { 0.5f, 0 }, { 0 } };
        tri_fix(p, uv, 3);
        orient(p, uv, fx + CX[f], fy + CY[f]);
        int west = (f == 0 || f == 3);
        unsigned w = west ? s[L] : s[R];
        if (has_tile(w)) emit(c, p, uv, w, west ? V3D_LEFT : V3D_RIGHT);
        for (int e = 0; e < 4; e++)
            if (EA[e] == o || EB[e] == o) edge_wall(c, e, s[e], fx, fy, fz, h, 0);
        return;
    }

    /* mode 3: partial blocks, CHECKED in the lift (box_sides): 0.375 wide, the centre 0.375..0.625; full
     * height. 53-56 left, right, top, bottom; 57-60 corners TL, TR, BR, BL; 61 centre. The lid (sub_00470800,
     * x a1..a2, y a3..a4) is the box's window of the tile: its corners' texel coordinates are their offsets in
     * the block, through the lid's table 0x593154. */
    float x0 = 0, x1 = 1, y0 = 0, y1 = 1;
    const float N = 0.375f, FAR = 0.625f;
    switch (code) {
    case 53: x1 = N; break;
    case 54: x0 = FAR; break;
    case 55: y1 = N; break;
    case 56: y0 = FAR; break;
    case 57: x1 = N; y1 = N; break;
    case 58: x0 = FAR; y1 = N; break;
    case 59: x0 = FAR; y0 = FAR; break;
    case 60: x1 = N; y0 = FAR; break;
    default: x0 = N; x1 = FAR; y0 = N; y1 = FAR; break;   /* 61 */
    }
    if (has_tile(lid)) {
        float p[4][3] = { { fx + x0, fy + y0, fz + 1 }, { fx + x1, fy + y0, fz + 1 }, { fx + x1, fy + y1, fz + 1 }, { fx + x0, fy + y1, fz + 1 } };
        float uv[4][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y1 } };
        xform(uv, lid);
        emit(c, p, uv, lid, V3D_LID);
    }
    box_sides(c, s, fx, fy, fz, x0, x1, y0, y1);
}

size_t v3d_chunk_faces_ao(const v3d_dmap_t *m, int cx, int cy, int (*skip)(void *ctx, int x, int y, int z, int kind),
                          void *sctx, v3d_ao_t *ao, v3d_face_t *out, size_t cap) {
    fctx c = { .out = out, .cap = out ? cap : 0, .skip = skip, .sctx = sctx, .m = m, .ao = ao && ao->on ? ao : NULL };
    if (!m || (unsigned)cx > 15 || (unsigned)cy > 15) return 0;
    for (int y = cy * V3D_CHUNK; y < (cy + 1) * V3D_CHUNK; y++)
        for (int x = cx * V3D_CHUNK; x < (cx + 1) * V3D_CHUNK; x++)
            for (int z = 0; z < 8; z++) {
                const uint8_t *b = v3d_block(m, x, y, z);
                if (b) block_faces(&c, x, y, z, b);
            }
    return c.n;
}

size_t v3d_chunk_faces_skip(const v3d_dmap_t *m, int cx, int cy, int (*skip)(void *ctx, int x, int y, int z, int kind),
                            void *sctx, v3d_face_t *out, size_t cap) {
    return v3d_chunk_faces_ao(m, cx, cy, skip, sctx, NULL, out, cap);
}

size_t v3d_chunk_faces(const v3d_dmap_t *m, int cx, int cy, v3d_face_t *out, size_t cap) {
    return v3d_chunk_faces_ao(m, cx, cy, NULL, NULL, NULL, out, cap);
}

/* ---- ambient occlusion: the concave corners ---- */

int v3d_ao_wall(const v3d_dmap_t *m, int x, int y, int z, int side) {
    const uint8_t *b = v3d_block(m, x, y, z);
    if (!b || side < V3D_LEFT || side > V3D_BOTTOM) return 0;
    int gt = b[11] & 3, code = b[11] >> 2;
    if (gt >= 1 && (code == 0 || code >= 62)) return 1;
    unsigned w = rd16(b + 2 * (side - 1));
    return has_tile(w) && !(w & 0x1000);
}

/* A lid's marks (block x, y, z; h its corners' heights): the block one level up, toward each edge or corner, is a
 * wall facing back. On a slope an edge needs both its corners at 1, a corner itself at 1. */
static unsigned ao_lid(const v3d_dmap_t *m, int x, int y, int z, const float h[4]) {
    static const int EDX[4] = { 0, 1, 0, -1 }, EDY[4] = { -1, 0, 1, 0 }, ESIDE[4] = { V3D_BOTTOM, V3D_LEFT, V3D_TOP, V3D_RIGHT };
    static const int KDX[4] = { -1, 1, 1, -1 }, KDY[4] = { -1, -1, 1, 1 };
    static const int KS0[4] = { V3D_RIGHT, V3D_LEFT, V3D_LEFT, V3D_RIGHT }, KS1[4] = { V3D_BOTTOM, V3D_BOTTOM, V3D_TOP, V3D_TOP };
    unsigned bits = 0;
    for (int i = 0; i < 4; i++) {
        int hi_i = h[i] >= 0.9999f;
        if (hi_i && h[(i + 1) & 3] >= 0.9999f && v3d_ao_wall(m, x + EDX[i], y + EDY[i], z + 1, ESIDE[i])) bits |= 1u << i;
        if (hi_i && (v3d_ao_wall(m, x + KDX[i], y + KDY[i], z + 1, KS0[i]) || v3d_ao_wall(m, x + KDX[i], y + KDY[i], z + 1, KS1[i])))
            bits |= 1u << (4 + i);
    }
    return bits;
}

/* A plain block's own side e (L, R, T, B): the foot, and the vertical edges at its two ends. F is the cell in front
 * of the wall; the foot is marked when F one level down has a tiled lid at height 1 along the shared edge. */
static unsigned ao_wall_marks(const v3d_dmap_t *m, int x, int y, int z, int e) {
    static const int FX[4] = { -1, 1, 0, 0 }, FY[4] = { 0, 0, -1, 1 };
    static const int AX[4] = { 0, 0, -1, 1 }, AY[4] = { 1, -1, 0, 0 };   /* a's end: L south, R north, T west, B east; b's is the opposite */
    int fx = x + FX[e], fy = y + FY[e];
    unsigned bits = 0;
    if (z >= 1) {
        const uint8_t *b = v3d_block(m, fx, fy, z - 1);
        if (b && has_tile(rd16(b + 8))) {
            int code = b[11] >> 2, o = e ^ 1;
            if (code == 0 || code >= 62) bits |= 1;
            else if (code <= 44) {
                float lo, hi, h[4];
                slope_heights(v3d_slope(code, &lo, &hi), lo, hi, h);
                if (h[EA[o]] >= 0.9999f && h[EB[o]] >= 0.9999f) bits |= 1;
            }
        }
    }
    for (int end = 0; end < 2; end++) {                  /* 0: a (edge 3), 1: b (edge 1) */
        int dx = end ? -AX[e] : AX[e], dy = end ? -AY[e] : AY[e];
        int back = dy < 0 ? V3D_BOTTOM : dy > 0 ? V3D_TOP : dx < 0 ? V3D_RIGHT : V3D_LEFT;   /* D's side that faces F */
        if (v3d_ao_wall(m, fx + dx, fy + dy, z, back)) bits |= end ? 2u : 8u;
    }
    return bits;
}

void v3d_chunks_grow(uint8_t need[V3D_NCHUNK]) {
    uint8_t src[V3D_NCHUNK];
    memcpy(src, need, sizeof src);
    for (int i = 0; i < V3D_NCHUNK; i++) if (src[i])
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
            int cx = (i & 15) + dx, cy = (i >> 4) + dy;
            if ((unsigned)cx < 16 && (unsigned)cy < 16) need[cy * 16 + cx] = 1;
        }
}

float v3d_ao_factor(unsigned ao, float s, float t, float strength, float radius) {
    if (!(ao & 0xFF) || strength == 0 || !(radius > 0)) return 1.0f;
    const float d[4] = { t, 1 - s, 1 - t, s };
    static const float KX[4] = { 0, 1, 1, 0 }, KY[4] = { 0, 0, 1, 1 };
    float occ = 0;
    for (int i = 0; i < 8; i++) if (ao >> i & 1) {
        float dist = i < 4 ? d[i] : hypotf(s - KX[i - 4], t - KY[i - 4]);
        float q = dist / radius; if (q > 1) q = 1;
        float w = (1 - q) * (1 - q);
        if (w > occ) occ = w;
    }
    return 1 - strength * occ;
}

float v3d_ao_shade(int lid, float base, float f) {
    return lid ? (base < f ? base : f) : base * f;
}

/* ---- the chunk's hash, and the camera's collision ---- */

/* 8 bytes at a time: xor in, multiply by an odd constant, fold the high half
 * down. Each step is one-to-one in h, so a single changed word always gives
 * another hash; the fold carries the high bits into the low ones, which the
 * multiply alone never does. Byte-wise FNV-1a, which this replaced, took
 * 2.7-3.1 ms for the 256 chunks of wil, ste or bil as the game built this file
 * (no optimisation); this takes 0.46-0.53 ms at -O2, as CMakeLists.txt builds
 * it now (the map test prints it for the real maps). */
static inline uint64_t mix(uint64_t h, uint64_t w) {
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

uint64_t v3d_chunk_hash(const v3d_dmap_t *m, int cx, int cy) {
    uint64_t h = 0xCBF29CE484222325ull;
    if (!m || (unsigned)cx > 15 || (unsigned)cy > 15) return h;
    for (int y = cy * V3D_CHUNK; y < (cy + 1) * V3D_CHUNK; y++)
        for (int x = cx * V3D_CHUNK; x < (cx + 1) * V3D_CHUNK; x++) {
            uint32_t i = m->base[y * 256 + x];
            if (i >= m->ncol) { h = mix(h, (uint64_t)i << 32 | 0xFFFFFFFFu); continue; }
            const uint32_t *cw = m->colwords + i;
            int n = (int)(cw[0] & 0xFF) - (int)((cw[0] >> 8) & 0xFF);
            if (n < 0 || i + 1 + (uint32_t)n > m->ncol) n = 0;
            int k = 0;
            for (; k + 1 < n + 1; k += 2) h = mix(h, (uint64_t)cw[k] | (uint64_t)cw[k + 1] << 32);   /* the column words, two at a time */
            if (k < n + 1) h = mix(h, cw[k]);
            for (k = 0; k < n; k++) {
                uint32_t b = cw[1 + k];
                if (b >= m->nblocks) continue;
                const uint8_t *p = m->blocks + 12 * (size_t)b;
                uint64_t lo; uint32_t hi;
                memcpy(&lo, p, 8), memcpy(&hi, p + 8, 4);
                h = mix(mix(h, lo), hi);
            }
        }
    return h;
}

int v3d_sweep_next(v3d_sweep_t *s, uint32_t tick, int range[2][2]) {
    int n = 0;
    if (!s->have || tick != s->tick) {               /* a new tick: the last round finished, a new one begun */
        if (s->have && s->next < V3D_NCHUNK) range[n][0] = s->next, range[n][1] = V3D_NCHUNK, n++;
        if (s->have) s->last_draws = s->draws;
        s->have = 1, s->tick = tick, s->next = 0, s->draws = 0;
    }
    s->draws++;
    int per = s->last_draws > 0 ? (V3D_NCHUNK + s->last_draws - 1) / s->last_draws : V3D_NCHUNK;
    if (s->next < V3D_NCHUNK) {
        int end = s->next + per > V3D_NCHUNK ? V3D_NCHUNK : s->next + per;
        range[n][0] = s->next, range[n][1] = end, n++;
        s->next = end;
    }
    return n;
}

void v3d_sweep_done(v3d_sweep_t *s, uint32_t tick) {
    if (s->have && tick != s->tick) s->last_draws = s->draws, s->draws = 0;
    else if (!s->have) s->draws = 0;
    s->have = 1, s->tick = tick, s->next = V3D_NCHUNK;
    s->draws++;
}

/* What stops the camera. A block of ground type road, pavement or field is
 * solid: a slope (1-44) up to its lid's height there, the rest whole (a
 * diagonal or partial block too: INFERRED, cheap). A block of ground type 0 is
 * air the peds walk through, as the game has it: the cell a fence or a sign
 * stands in is such a block (wil's start, x 159 y 139 z 2: a flat side with
 * the wall bit, the reverse graphic on the opposite side). Counting every
 * block made the camera collapse onto the player wherever the player stood in
 * one. In an air block only a side that is a wall (bit 10) and not flat, with
 * a non-flat opposite, stops the camera, within WALL_BAND of its edge, so that
 * a ray across it (steps of 0.1) has a sample in the band. A diagonal wall
 * (45-48) whose diagonal face is drawn (a tile in its word, as block_faces
 * takes it, and not flat) stops it in its closed half, and on that side within
 * WALL_BAND of the face, past the block's own edges too: that face is drawn
 * one-sided toward the open corner and nothing is drawn behind it, so an eye
 * there saw the void past the city's faces, the sky's colour (wil's start
 * yard: x 156 y 139 z 2, the eye in the closed half; x 157 y 138 z 2, a ray
 * across the face 0.007 from its end, where the closed half is too thin for a
 * sample, into the building behind it: a white wedge over the GTA III camera's
 * view). */
#define WALL_BAND 0.12f
/* A drawn diagonal wall's closed side at (fx, fy), in the block's own units
 * (outside 0..1 for a point in a neighbouring cell): its closed half, or the
 * closed side within WALL_BAND of the face. */
static int diag_closed(const uint8_t *b, float fx, float fy) {
    int code = b[11] >> 2;
    if ((b[11] & 3) || code < 45 || code > 48) return 0;   /* block_faces' mode 1: the open corner NW, NE, SW, SE; left word for 45, 47 */
    unsigned d = rd16(b + 2 * (code == 45 || code == 47 ? L : R));
    if (!has_tile(d) || (d & 0x1000)) return 0;
    float ox = (code == 46 || code == 48), oy = (code >= 47);
    float g = (ox ? 1 - fx : fx) + (oy ? 1 - fy : fy) - 1;  /* along the face's normal, toward the closed corner; 0 on the face */
    if (g < 0) return 0;
    if (fx >= 0 && fx < 1 && fy >= 0 && fy < 1) return 1;
    float ax = 1 - ox, ay = oy, ux = ox - ax, uy = (1 - oy) - ay;   /* the face: from (ax, ay) along (ux, uy), |u|^2 = 2 */
    float t = ((fx - ax) * ux + (fy - ay) * uy) * 0.5f;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float qx = fx - ax - t * ux, qy = fy - ay - t * uy;
    return qx * qx + qy * qy < WALL_BAND * WALL_BAND;
}
int v3d_solid(const v3d_dmap_t *m, float x, float y, float z) {
    if (z < 0) return 1;                                /* below the map: the ground */
    if (x < 0 || y < 0 || x >= 256 || y >= 256 || z >= 8) return 0;
    int ix = (int)x, iy = (int)y, iz = (int)z;
    float fx = x - ix, fy = y - iy, fz = z - iz;
    const uint8_t *b = v3d_block(m, ix, iy, iz);
    if (b && (b[11] & 3)) {
        int code = b[11] >> 2;
        if (code < 1 || code > 44) return 1;
        return fz < slope_at(code, fx, fy);         /* the heights as block_faces infers them */
    }
    for (int dy = -1; dy <= 1; dy++)                /* this cell's diagonal wall, and a neighbour's within WALL_BAND */
        for (int dx = -1; dx <= 1; dx++) {
            if ((dx < 0 && fx >= WALL_BAND) || (dx > 0 && fx <= 1 - WALL_BAND) || (dy < 0 && fy >= WALL_BAND) ||
                (dy > 0 && fy <= 1 - WALL_BAND)) continue;
            const uint8_t *n = dx || dy ? v3d_block(m, ix + dx, iy + dy, iz) : b;
            if (n && diag_closed(n, fx - dx, fy - dy)) return 1;
        }
    if (!b) return 0;
    for (int e = 0; e < 4; e++) {
        unsigned w = rd16(b + 2 * e), o = rd16(b + 2 * (e ^ 1));
        if (!has_tile(w) || !(w & 0x400) || (w & 0x1000) || (o & 0x1000)) continue;
        float d = e == L ? fx : e == R ? 1 - fx : e == T ? fy : 1 - fy;
        if (d < WALL_BAND) return 1;
    }
    return 0;
}
