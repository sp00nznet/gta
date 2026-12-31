/*
 * gta1_raster.c - GTA1's city fills, modelled outside the game.
 *
 * GTA1 draws its city with three fills at 16 bits a pixel. sub_0049B328
 * fills a block face: a trapezoid with horizontal parallel edges, its 64x64
 * tile mapped affinely, each texel looked up in the shade table. Its inputs
 * are globals set by sub_00497035:
 *
 *   0x4B8C70, 0x4B8C74  the first and last rows (either way round)
 *   0x4B8C60, 0x4B8C64  the span's left and right x on the first row
 *   0x4B8C68, 0x4B8C6C  the same on the last row
 *   0x4B8C58            the tile's page (64 KB aligned: texel at (v << 8) | u)
 *   0x4B8C84, 0x4B8C88  the tile's u and v in the page, 16.16
 *   0x4B8C80            flags: 0x80 skips texel 0, 0x400000 mirrors u
 *   [0x78C10C]          the tile's CLUT: colour at its address with the texel as
 *                       the second byte (its low byte picks the CLUT in its
 *                       block; called the shade below)
 *   0x78E548..0x78E554  the clip rectangle: left, right, top, bottom
 *   0x788100            reciprocals, 32 bits each, by length
 *
 * sub_0049B778 fills a wall, the same turned a quarter (columns, then pixels
 * down each). sub_00496CF0 fills a polygon (the sprites; model_poly says
 * how), some blended over what is under them.
 *
 * Each model computes, instruction for instruction (ror/adc and the
 * original's quirks included), the rows or columns its fill writes, as spans
 * (gta1_raster.h) whose pixels follow from a closed form: what the GPU
 * renderer (gta1_gpu.m) draws. GTA1_RASTER_CHECK=1 checks the models against
 * the game: at the top of each fill (tools/patch_gen.py) the model runs, its
 * spans are expanded by that closed form, the original runs, and every pixel
 * of the shape's box is compared, written or not. With GTA1_GPU_CHECK the
 * spans go to the GPU too. Off, the hooks return at once.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "win32hle.h"
#include "gta1_raster.h"

extern uint32_t g_rows_va;

#define G(a) MEM32(a)
#define CLIP_L G(0x0078E548u)
#define CLIP_R G(0x0078E54Cu)
#define CLIP_T G(0x0078E550u)
#define CLIP_B G(0x0078E554u)
#define RECIP(n) G(0x00788100u + 4u * (uint32_t)(n))

typedef struct { int32_t x, y; uint16_t c; } write_t;
static write_t *g_w;
static size_t g_nw, g_capw;
static int g_check = -1, g_in;
static uint64_t g_faces, g_bad_faces, g_pixels, g_bad_pixels, g_report, g_refused, g_walls, g_sprites, g_other, g_blended;

static void put(int32_t x, int32_t y, uint16_t c) {
    if (g_nw == g_capw) {
        size_t n = g_capw ? g_capw * 2 : 65536;
        write_t *w = realloc(g_w, n * sizeof *w);
        if (!w) return;
        g_w = w, g_capw = n;
    }
    g_w[g_nw++] = (write_t){ x, y, c };
}

static span_t *g_s;
static size_t g_ns, g_caps;
static void emit(const span_t *sp) {
    if (g_ns == g_caps) {
        size_t n = g_caps ? g_caps * 2 : 4096;
        span_t *grown = realloc(g_s, n * sizeof *grown);
        if (!grown) return;
        g_s = grown, g_caps = n;
    }
    g_s[g_ns++] = *sp;
}
static inline uint32_t hi32(uint32_t base, uint32_t k, uint32_t add) { return (uint32_t)(((uint64_t)base + (uint64_t)k * add) >> 32); }
static uint16_t px_at(int32_t x, int32_t y) { return MEM16(MEM32(g_rows_va + 4u * (uint32_t)y) + 2u * (uint32_t)x); }
/* sub_00499B39's blend of colour c over the pixel d: each channel through the
 * 64 KB table at [0x78C108], indexed (c's channel << 8) | d's; blue and red
 * by their 5 bits, green by its 6. */
static uint16_t blend565(uint32_t tab, uint16_t c, uint16_t d) {
    uint32_t t = tab & 0xFFFF0000u;
    uint8_t b = MEM8(t | (uint32_t)(c & 0x1Fu) << 8 | (d & 0x1Fu));
    uint8_t r = (uint8_t)(MEM8(t | (uint32_t)(c >> 11) << 8 | (uint32_t)(d >> 11)) << 3);
    uint8_t g = MEM8(t | (uint32_t)((c >> 5) & 0x3Fu) << 8 | ((d >> 5) & 0x3Fu));
    return (uint16_t)(((uint32_t)r << 8 | b) + ((uint32_t)g << 5));
}
/* A span's pixels, as the GPU finds them, into g_w. */
static void expand(const span_t *sp) {
    for (uint32_t k = 0; k < sp->n; k++) {
        uint8_t u = (uint8_t)(sp->bl + k * sp->al + hi32(sp->a0, k, sp->a));
        uint8_t v = (uint8_t)(sp->bh + k * sp->ah + hi32(sp->b0, k, sp->b));
        uint8_t texel = MEM8((sp->page & 0xFFFF0000u) | ((uint32_t)v << 8) | u);
        if (!sp->opaque && !texel) continue;
        uint16_t c = MEM16((sp->lut & 0xFFFF00FFu) | ((uint32_t)texel << 8));
        int32_t x = sp->x + (sp->vertical ? 0 : (int32_t)k), y = sp->y + (sp->vertical ? (int32_t)k : 0);
        if (sp->blend) c = blend565(sp->tab, c, px_at(x, y));
        put(x, y, c);
    }
}

/* sub_0049B328, modelled: the rows it fills, into g_s. */
static void model_face(void) {
    int32_t y0 = (int32_t)G(0x004B8C70u), y1 = (int32_t)G(0x004B8C74u);
    int32_t xl0 = (int32_t)G(0x004B8C60u), xr0 = (int32_t)G(0x004B8C64u);
    int32_t xl1 = (int32_t)G(0x004B8C68u), xr1 = (int32_t)G(0x004B8C6Cu);
    int32_t ct = (int32_t)CLIP_T, cb = (int32_t)CLIP_B, cl = (int32_t)CLIP_L, cr = (int32_t)CLIP_R;
    uint32_t flags = G(0x004B8C80u), tex = G(0x004B8C58u), lut = G(0x0078C10Cu);
    g_ns = 0;
    /* the early outs: wholly above, below, right or left of the clip */
    if (y0 < ct && y1 < ct) return;
    if (y0 > cb && y1 > cb) return;
    if (xl0 > cr && xl1 > cr) return;
    if (xr0 < cl && xr1 < cl) return;
    int32_t row = y0, n = y1 - y0, dir;
    if (n > 0) dir = 1;
    else if (n == 0) dir = 0, n = 1;
    else dir = -1, n = -n;
    uint32_t vstep = RECIP(n);
    int32_t end = y1 + dir;
    int32_t dl = (int32_t)(((int64_t)(int32_t)((uint32_t)(xl0 - xl1) << 16)) / n);   /* cdq; idiv */
    int32_t dr = (int32_t)(((int64_t)(int32_t)((uint32_t)(xr1 - xr0) << 16)) / n);
    uint32_t L = ((uint32_t)xl0 << 16) + 0x8000u, R = ((uint32_t)xr0 << 16) + 0x8000u, V = 0x8000u;
    if (y1 < ct) end = ct + dir;
    if (y1 > cb) end = cb + dir;
    if (y0 < ct) {
        uint32_t k = (uint32_t)-(y0 - ct);
        L -= (uint32_t)dl * k, R += (uint32_t)dr * k, V += vstep * k, row = ct;
    }
    if (y0 > cb) {
        uint32_t k = (uint32_t)(y0 - cb);
        L -= (uint32_t)dl * k, R += (uint32_t)dr * k, V += vstep * k, row = cb;
    }
    V += G(0x004B8C88u);
    int transparent = (flags & 0x80u) != 0;
    do {
        uint32_t u24 = 0x8000u + G(0x004B8C84u);
        uint8_t bh = (uint8_t)(V >> 16);
        int32_t left = (int32_t)L >> 16, right = (int32_t)R >> 16;
        uint32_t du = RECIP(right - left);
        if (flags & 0x400000u) du = (uint32_t)-(int32_t)du, u24 += 0x3F0000u;
        if (!(left > cr) && !(right < cl)) {
            if (left < cl) u24 += du * (uint32_t)(cl - left), left = cl;
            if (right > cr) right = cr;
            int32_t count = right - left;
            uint32_t eax = (du >> 16) | (du << 16);         /* ror eax, 16 */
            /* per pixel: add ecx, eax; adc bl, al; while (count-- > 0) (dec ebp; jge) */
            emit(&(span_t){ .x = left, .y = row, .n = count > 0 ? (uint32_t)count + 1 : 1, .opaque = !transparent,
                            .bl = (uint8_t)(u24 >> 16), .bh = bh, .al = (uint8_t)eax, .a0 = u24 << 16, .a = eax,
                            .b0 = (V & 0xFFFFu) << 16,           /* v's fraction; b = 0: bh stays */
                            .umin = (uint8_t)((u24 >> 16) & 0xC0u), .umax = (uint8_t)(((u24 >> 16) & 0xC0u) | 0x3Fu),
                            .vmin = (uint8_t)(bh & 0xC0u), .vmax = (uint8_t)(bh | 0x3Fu),
                            .page = tex, .lut = lut });
        }
        V += vstep, L -= (uint32_t)dl, R += (uint32_t)dr, row += dir;
    } while (row != end);
}

/* sub_0049B778, modelled: a wall, the same fill turned a quarter. Columns
 * from 0x4B8C60 to 0x4B8C64; each one's top from 0x4B8C70 to 0x4B8C74 and
 * bottom from 0x4B8C78 to 0x4B8C7C; v steps per column, u per pixel down. */
static void model_wall(void) {
    int32_t x0 = (int32_t)G(0x004B8C60u), x1 = (int32_t)G(0x004B8C64u);
    int32_t t0 = (int32_t)G(0x004B8C70u), t1 = (int32_t)G(0x004B8C74u);
    int32_t b0 = (int32_t)G(0x004B8C78u), b1 = (int32_t)G(0x004B8C7Cu);
    int32_t ct = (int32_t)CLIP_T, cb = (int32_t)CLIP_B, cl = (int32_t)CLIP_L, cr = (int32_t)CLIP_R;
    uint32_t flags = G(0x004B8C80u), tex = G(0x004B8C58u), lut = G(0x0078C10Cu);
    g_ns = 0;
    if (x0 < cl && x1 < cl) return;
    if (x0 > cr && x1 > cr) return;
    if (t0 > cb && t1 > cb) return;
    if (b0 < ct && b1 < ct) return;
    int32_t col = x0, n = x1 - x0, dir;
    if (n > 0) dir = 1;
    else if (n == 0) dir = 0, n = 1;
    else dir = -1, n = -n;
    uint32_t vstep = RECIP(n);
    int32_t end = x1 + dir;
    int32_t dt = (int32_t)(((int64_t)(int32_t)((uint32_t)(t1 - t0) << 16)) / n);
    int32_t db = (int32_t)(((int64_t)(int32_t)((uint32_t)(b0 - b1) << 16)) / n);
    uint32_t T = ((uint32_t)t0 << 16) + 0x8000u, B = ((uint32_t)b0 << 16) + 0x8000u, V = 0x8000u;
    if (x1 < cl) end = cl + dir;
    if (x1 > cr) end = cr + dir;
    if (x0 < cl) {
        uint32_t k = (uint32_t)-(x0 - cl);
        T += (uint32_t)dt * k, B -= (uint32_t)db * k, V += vstep * k, col = cl;
    }
    if (x0 > cr) {
        uint32_t k = (uint32_t)(x0 - cr);
        T += (uint32_t)dt * k, B -= (uint32_t)db * k, V += vstep * k, col = cr;
    }
    V += G(0x004B8C88u);
    int transparent = (flags & 0x80u) != 0;
    do {
        uint32_t u24 = 0x8000u + G(0x004B8C84u);
        uint8_t bh = (uint8_t)(V >> 16);
        int32_t top = (int32_t)T >> 16, bot = (int32_t)B >> 16;
        uint32_t du = RECIP(bot - top);
        if (flags & 0x400000u) du = (uint32_t)-(int32_t)du, u24 += 0x3F0000u;
        if (!(top > cb) && !(bot < ct)) {
            if (top < ct) u24 += du * (uint32_t)(ct - top), top = ct;
            if (bot > cb) bot = cb;
            int32_t count = bot - top;
            uint32_t eax = (du >> 16) | (du << 16);
            emit(&(span_t){ .x = col, .y = top, .n = count > 0 ? (uint32_t)count + 1 : 1, .vertical = 1, .opaque = !transparent,
                            .bl = (uint8_t)(u24 >> 16), .bh = bh, .al = (uint8_t)eax, .a0 = u24 << 16, .a = eax,
                            .b0 = (V & 0xFFFFu) << 16,           /* v's fraction; b = 0: bh stays */
                            .umin = (uint8_t)((u24 >> 16) & 0xC0u), .umax = (uint8_t)(((u24 >> 16) & 0xC0u) | 0x3Fu),
                            .vmin = (uint8_t)(bh & 0xC0u), .vmax = (uint8_t)(bh | 0x3Fu),
                            .page = tex, .lut = lut });
        }
        V += vstep, T += (uint32_t)dt, B -= (uint32_t)db, col += dir;
    } while (col != end);
}

/* Polygons: sub_00496CF0 fills the polygon at [0x78E8C0] (sub_0049787C's
 * sprites build one on its stack): its vertex count at +6, the vertices as
 * words (x, y) from +0x10, their u, v as bytes from +0x20, the texture page
 * at +8 (64 KB aligned), its kind at +2 (2: textured, the sprites). Clipped
 * by its own rectangle, words at 0x4B8850 (left), 54 (right), 58 (top) and
 * 5C (bottom). Two edge chains walk down from the top vertex, one each way
 * round ([0x7880E4], -1 for the sprites, says which); each holds x and u, v
 * in 16.16, stepped per row (sub_00498800 starts them, sub_00498540 and
 * sub_004986A9 start each next edge). A row's span divides its ends' u, v
 * by its width (idiv) and steps them with carries (sub_004994B9 at 16 bits),
 * texel 0 left out. The quirks are the original's and kept: the right edge
 * starts at x + 0.5, the left at x, a later right edge at x + 0x7FFF/65536,
 * and u, v carry on from the edge before rather than restart. */
#define PX(rec, i) ((int32_t)(int16_t)MEM16((rec) + 0x10u + 4u * (uint32_t)(i)))
#define PY(rec, i) ((int32_t)(int16_t)MEM16((rec) + 0x12u + 4u * (uint32_t)(i)))
#define PU(rec, i) ((uint32_t)MEM8((rec) + 0x20u + 2u * (uint32_t)(i)))
#define PV(rec, i) ((uint32_t)MEM8((rec) + 0x21u + 2u * (uint32_t)(i)))
#define PCLIP(va) ((int32_t)(int16_t)MEM16(va))

typedef struct { uint32_t x, dx, u, du, v, dv; int32_t next_y; uint16_t at; } edge_t;

/* (a - b) << 16 / dy, as `sub ax, dx; shl eax, 16; cdq; idiv` */
static uint32_t edge_div(uint32_t a, uint32_t b, int32_t dy) {
    int32_t num = (int32_t)((uint32_t)(uint16_t)(a - b) << 16);
    if (dy == -1 && num == INT32_MIN) return (uint32_t)num;   /* would fault on x86; never seen */
    return (uint32_t)(num / dy);
}

/* The vertex after `at` going `step` round (word arithmetic, wrapped). */
static uint16_t poly_next(uint16_t at, int16_t step, int16_t n) {
    int16_t si = (int16_t)(uint16_t)(at + (uint16_t)step);
    if (si >= n) si = 0;
    else if (si < 0) si = (int16_t)(n - 1);
    return (uint16_t)si;
}

/* An edge from vertex `at` (sub_00498800's first edges with `start` 0x8000
 * on the right and 0 on the left, sub_00498540 / sub_004986A9's later ones
 * with 0x7FFF and 0): x restarts, u and v only when `first`. */
static void edge_start(edge_t *e, uint32_t rec, uint16_t at, int16_t step, int16_t n, uint32_t start, int first) {
    uint16_t si = poly_next(at, step, n);
    int32_t dy = (int32_t)(int16_t)(uint16_t)(MEM16(rec + 0x12u + 4u * si) - MEM16(rec + 0x12u + 4u * at));
    e->x = ((uint32_t)MEM16(rec + 0x10u + 4u * at) << 16) + start;
    if (first) e->u = (PU(rec, at) << 16) + 0x8000u, e->v = (PV(rec, at) << 16) + 0x8000u;
    e->dx = e->du = e->dv = 0;
    if (dy) {
        e->dx = edge_div(MEM16(rec + 0x10u + 4u * si), MEM16(rec + 0x10u + 4u * at), dy);
        e->du = edge_div(PU(rec, si), PU(rec, at), dy);
        e->dv = edge_div(PV(rec, si), PV(rec, at), dy);
    }
    e->at = si;
    e->next_y = PY(rec, si);
}
static void edge_step(edge_t *e) { e->x += e->dx, e->u += e->du, e->v += e->dv; }

/* sub_00496CF0 at 16 bits, modelled: its rows, into g_s. Kind 2 goes to
 * sub_004994B9; the others (6: free quads flagged 0x80; 0x42) to
 * sub_00499B39, the same rows blended over what is there. */
static void model_poly(void) {
    int blend = MEM16(G(0x0078E8C0u) + 2) != 2;
    uint32_t rec = G(0x0078E8C0u), page = G(rec + 8), lut = G(0x0078C10Cu);
    int16_t n = (int16_t)MEM16(rec + 6), step = (int16_t)MEM16(0x007880E4u);
    int32_t cl = PCLIP(0x004B8850u), cr = PCLIP(0x004B8854u), ct = PCLIP(0x004B8858u), cb = PCLIP(0x004B885Cu);
    g_ns = 0;
    /* sub_00499FD2: the top, bottom, left and right vertices (the first of equals) */
    int16_t top = 0, bot = 0, lft = 0, rgt = 0;
    int16_t ytop = (int16_t)PY(rec, 0), ybot = ytop, xl = (int16_t)PX(rec, 0), xr = xl;
    for (int16_t i = 0; i < n; i++) {
        int16_t y = (int16_t)PY(rec, i), x = (int16_t)PX(rec, i);
        if (y > ybot) bot = i, ybot = y;
        if (y < ytop) top = i, ytop = y;
        if (x > xr) rgt = i, xr = x;
        if (x < xl) lft = i, xl = x;
    }
    if (ybot == ytop) return;   /* the walk below would not end (sub_0049787C never asks) */
    /* sub_00496CF0: each chain starts at the last vertex level with the top */
    int32_t a = top + 1;
    if (!(n > a)) a -= n;
    while (PY(rec, a) == PY(rec, top)) { a = (int16_t)(a + 1); if (!(n > a)) a -= n; }
    a = (int16_t)(a - 1);
    if (a < 0) a += n;
    int32_t b = top - 1;
    if (b < 0) b += n;
    while (PY(rec, b) == PY(rec, top)) { b = (int16_t)(b - 1); if (b < 0) b += n; }
    b = (int16_t)(b + 1);
    if (!(n > b)) b -= n;
    uint16_t at_l = (uint16_t)a, at_r = (uint16_t)b;   /* 0x78E8E2, 0x78E8D4 */
    if (step == 1) { uint16_t t = at_l; at_l = at_r, at_r = t; }
    if (PX(rec, rgt) < cl || PX(rec, lft) > cr || PY(rec, bot) < ct || PY(rec, top) > cb) return;
    if (PX(rec, rgt) <= PX(rec, lft) || PY(rec, bot) <= PY(rec, top)) return;
    /* the sprite's rectangle in its page, for filtering */
    uint8_t urect[2] = { 255, 0 }, vrect[2] = { 255, 0 };
    for (int16_t i = 0; i < n; i++) {
        uint8_t u = (uint8_t)PU(rec, i), v = (uint8_t)PV(rec, i);
        if (u < urect[0]) urect[0] = u;
        if (u > urect[1]) urect[1] = u;
        if (v < vrect[0]) vrect[0] = v;
        if (v > vrect[1]) vrect[1] = v;
    }
    /* sub_00498800: the first edges, then down to the clip's top */
    edge_t R, L;
    edge_start(&R, rec, at_r, step, n, 0x8000u, 1);
    edge_start(&L, rec, at_l, (int16_t)-step, n, 0, 1);
    int32_t y = PY(rec, top);
    if (y < (int32_t)(uint16_t)ct) {
        int32_t end = (int32_t)(uint16_t)ct;
        do {
            edge_step(&R), edge_step(&L), y++;
            if (y == R.next_y) edge_start(&R, rec, R.at, step, n, 0x7FFFu, 0);
            if (y == L.next_y) edge_start(&L, rec, L.at, (int16_t)-step, n, 0, 0);
        } while (y < end);
    }
    int32_t end = (int32_t)(uint16_t)PY(rec, bot);
    if ((int16_t)PY(rec, bot) > (int16_t)cb) end = (int32_t)(uint16_t)cb + 1;
    /* sub_004994B9: the rows */
    if (y >= end) return;
    for (;;) {
        int32_t right = (int32_t)R.x >> 16, left = (int32_t)L.x >> 16, w = right - left;
        if (w > 0) {
            uint32_t u = L.u, v = L.v;
            uint32_t dv = (uint32_t)((int32_t)(R.v - L.v) / w), du = (uint32_t)((int32_t)(R.u - L.u) / w);
            int skip = 0;
            if ((int16_t)right > (int16_t)cr) {
                if ((int16_t)left > (int16_t)cr) skip = 1;
                else right = (int32_t)(((uint32_t)right & 0xFFFF0000u) | (uint16_t)cr) + 1;
            }
            if (!skip && (int16_t)left < (int16_t)cl) {
                if ((int16_t)right < (int16_t)cl) skip = 1;
                else {
                    uint32_t k = (uint32_t)(uint16_t)cl - (uint32_t)left;
                    v += dv * k, u += du * k, left = (int32_t)(uint16_t)cl;
                }
            }
            int32_t count = right - left;
            if (!skip && count > 0 && blend) {
                /* sub_00499B39: the same steps, its accumulators read unaligned (esi from 0x4B889A, the
                 * left edge's u before the clip with the word below it; ebp from 0x4B8892; the steps from
                 * 0x4B894A and 0x4B8952), its count a dword */
                emit(&(span_t){ .x = left, .y = y, .n = (uint32_t)count, .blend = 1,
                                .bl = (uint8_t)(u >> 16), .al = (uint8_t)(du >> 16),
                                .a0 = (L.u & 0xFFFFu) << 16 | MEM16(0x004B889Au), .a = (du & 0xFFFFu) << 16 | MEM16(0x004B894Au),
                                .bh = (uint8_t)(v >> 16), .ah = (uint8_t)(dv >> 16),
                                .b0 = (L.v & 0xFFFFu) << 16 | MEM16(0x004B8892u), .b = (dv & 0xFFFFu) << 16 | MEM16(0x004B8952u),
                                .page = page, .lut = lut, .tab = G(0x0078C108u),
                                .umin = urect[0], .umax = urect[1], .vmin = vrect[0], .vmax = vrect[1], .clamp = 1 });
            } else if (!skip && count > 0) {
                /* per pixel: add eax, esi; adc bl, cl; add ebp, ecx; adc bh, ch; dec ax (count in ax,
                 * below the u fraction: esi's low half is 0, so no carry crosses) */
                uint32_t ecx = (dv << 16) | ((dv >> 16) & 0xFFu) << 8 | ((du >> 16) & 0xFFu);
                uint32_t nn = (uint16_t)count;
                emit(&(span_t){ .x = left, .y = y, .n = nn ? nn : 0x10000u,
                                .bl = (uint8_t)(u >> 16), .al = (uint8_t)ecx, .a0 = u << 16, .a = du << 16,
                                .bh = (uint8_t)(v >> 16), .ah = (uint8_t)(ecx >> 8), .b0 = v << 16, .b = ecx,
                                .page = page, .lut = lut,
                                .umin = urect[0], .umax = urect[1], .vmin = vrect[0], .vmax = vrect[1], .clamp = 1 });
            }
        }
        edge_step(&R), edge_step(&L), y++;
        if (y >= end) return;
        if (y == R.next_y) edge_start(&R, rec, R.at, step, n, 0x7FFFu, 0);
        if (y == L.next_y) edge_start(&L, rec, L.at, (int16_t)-step, n, 0, 0);
    }
}

static uint16_t *g_before;
static size_t g_before_n;

/* A fill checked: its model, then the original (va), then every pixel in
 * the clip compared. 1 when it was drawn so, 0 for the original alone. */
static int check_fill(uint32_t va, void (*model)(void), int32_t bx0, int32_t bx1, int32_t by0, int32_t by1,
                      int32_t cl, int32_t cr, int32_t ct, int32_t cb) {
    if (g_check < 0) g_check = getenv("GTA1_RASTER_CHECK") != NULL;
    if (g_in) return 0;
    int gpu = gta1_gpu_wanted();
    if (!g_check) {                                      /* the GPU's spans: drawing, the original is skipped */
        if (gpu) { model(); return gta1_gpu_take(g_s, g_ns, model == model_poly); }
        return 0;
    }
    const int32_t kl = cl, kr = cr, kt = ct, kb = cb;        /* the fill's clip */
    const uint8_t *fpx;
    const uint32_t *pal;
    int fw = 0, fh = 0, fpitch, fbpp;
    if (!hle_dd_frame(&fpx, &fw, &fh, &fpitch, &fbpp, &pal, NULL)) fw = fh = 0;
    if (cl < 0 || ct < 0 || cr < cl || cb < ct || cr >= fw || cb >= fh) {   /* a clip not on this frame (a mode being set) */
        if (g_refused++ < 3) fprintf(stderr, "[raster] check: a clip of %d..%d x %d..%d, not checked\n", cl, cr, ct, cb);
        if (gpu) { model(); return gta1_gpu_take(g_s, g_ns, model == model_poly); }
        return 0;
    }
    /* The pixels compared: the shape's box, two pixels round, within the clip. */
    bx0 -= 2, bx1 += 2, by0 -= 2, by1 += 2;
    if (bx0 < cl) bx0 = cl;
    if (bx1 > cr) bx1 = cr;
    if (by0 < ct) by0 = ct;
    if (by1 > cb) by1 = cb;
    if (bx1 < bx0 || by1 < by0) bx0 = bx1 = cl, by0 = by1 = ct;   /* off the clip: one pixel, nothing written */
    cl = bx0, cr = bx1, ct = by0, cb = by1;
    size_t w = (size_t)(cr - cl + 1), h = (size_t)(cb - ct + 1);
    if (g_before_n < w * h) {
        free(g_before);
        if (!(g_before = malloc(w * h * 2))) { g_before_n = 0; return 0; }
        g_before_n = w * h;
    }
    for (size_t y = 0; y < h; y++)
        for (size_t x = 0; x < w; x++) g_before[y * w + x] = px_at(cl + (int32_t)x, ct + (int32_t)y);
    model();
    if (gpu) {                                           /* the original draws here: the GPU's spans only to compare */
        if (gta1_gpu_checking()) gta1_gpu_take(g_s, g_ns, model == model_poly);
        else gta1_gpu_missed();
    }
    g_nw = 0;
    for (size_t i = 0; i < g_ns; i++) expand(&g_s[i]);
    g_in = 1;
    hle_call_guest(va, 0, NULL);
    g_in = 0;
    /* What the model wrote must be there; what it did not, must be as before
     * (a written pixel may keep its colour by chance: the model says it is). */
    static uint8_t *mark;
    static size_t mark_n;
    if (mark_n < w * h) { free(mark); mark = malloc(w * h); mark_n = mark ? w * h : 0; }
    if (mark) memset(mark, 0, w * h);
    uint64_t bad = 0;
    for (size_t i = 0; i < g_nw; i++) {
        int32_t x = g_w[i].x, y = g_w[i].y;
        if (x < kl || x > kr || y < kt || y > kb) { bad++; continue; }   /* outside the clip */
        if (x < cl || x > cr || y < ct || y > cb) { bad++; continue; }   /* outside the shape's box */
        if (mark) mark[(size_t)(y - ct) * w + (size_t)(x - cl)] = 1;
        if (px_at(x, y) != g_w[i].c) bad++;
    }
    for (size_t y = 0; mark && y < h; y++)
        for (size_t x = 0; x < w; x++)
            if (!mark[y * w + x] && px_at(cl + (int32_t)x, ct + (int32_t)y) != g_before[y * w + x]) bad++;
    g_faces++, g_pixels += g_nw, g_bad_faces += bad != 0, g_bad_pixels += bad;
    if (g_faces - g_report >= 5000) {
        g_report = g_faces;
        fprintf(stderr, "[raster] check: %llu fills (%llu walls, %llu polygons, %llu of them blended), %llu pixels modelled; %llu fills and %llu pixels differ\n",
                (unsigned long long)g_faces, (unsigned long long)g_walls, (unsigned long long)g_sprites, (unsigned long long)g_blended,
                (unsigned long long)g_pixels,
                (unsigned long long)g_bad_faces, (unsigned long long)g_bad_pixels);
    }
    return 1;
}

/* The box of the values at these globals (32 bits each). */
static void box_of(const uint32_t *va, int n, int32_t *lo, int32_t *hi) {
    *lo = INT32_MAX, *hi = INT32_MIN;
    for (int i = 0; i < n; i++) { int32_t v = (int32_t)G(va[i]); if (v < *lo) *lo = v; if (v > *hi) *hi = v; }
}

/* The tops of sub_0049B328 (faces), sub_0049B778 (walls) and sub_00496CF0
 * (polygons: the sprites), from tools/patch_gen.py. */
static const uint32_t k_face_x[] = { 0x004B8C60u, 0x004B8C64u, 0x004B8C68u, 0x004B8C6Cu }, k_face_y[] = { 0x004B8C70u, 0x004B8C74u };
static const uint32_t k_wall_x[] = { 0x004B8C60u, 0x004B8C64u }, k_wall_y[] = { 0x004B8C70u, 0x004B8C74u, 0x004B8C78u, 0x004B8C7Cu };
static int check_trapezoid(uint32_t va, void (*model)(void), const uint32_t *xs, int nx, const uint32_t *ys, int ny) {
    int32_t x0, x1, y0, y1;
    box_of(xs, nx, &x0, &x1), box_of(ys, ny, &y0, &y1);
    return check_fill(va, model, x0, x1, y0, y1, (int32_t)CLIP_L, (int32_t)CLIP_R, (int32_t)CLIP_T, (int32_t)CLIP_B);
}
int gta1_raster_face(void) { return check_trapezoid(0x0049B328u, model_face, k_face_x, 4, k_face_y, 2); }
int gta1_raster_wall(void) { int r = check_trapezoid(0x0049B778u, model_wall, k_wall_x, 2, k_wall_y, 4); g_walls += r; return r; }
int gta1_raster_poly(void) {
    if (g_check < 0) g_check = getenv("GTA1_RASTER_CHECK") != NULL;
    if (g_in || (!g_check && !gta1_gpu_wanted())) return 0;
    uint32_t rec = G(0x0078E8C0u);
    int n = (int16_t)MEM16(rec + 6);
    /* At 16 bits a pixel only (sub_004994B9, sub_00499B39); the rest, the original alone. */
    uint32_t bits = G(0x00504CB8u);
    if (n < 1 || bits == 0x20 || (MEM16(rec + 2) != 2 && bits != 0x10)) {
        gta1_gpu_missed();
        if (g_check && g_other++ % 1000 == 0)
            fprintf(stderr, "[raster] check: a polygon of kind %#x at %u bits not modelled (%llu so far)\n",
                    MEM16(rec + 2), G(0x00504CB8u), (unsigned long long)g_other);
        return 0;
    }
    int32_t x0 = INT32_MAX, x1 = INT32_MIN, y0 = INT32_MAX, y1 = INT32_MIN;
    for (int i = 0; i < n; i++) {
        int32_t x = PX(rec, i), y = PY(rec, i);
        if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y;
    }
    int r = check_fill(0x00496CF0u, model_poly, x0, x1, y0, y1, PCLIP(0x004B8850u), PCLIP(0x004B8854u), PCLIP(0x004B8858u), PCLIP(0x004B885Cu));
    g_sprites += r, g_blended += r && MEM16(rec + 2) != 2;
    return r;
}
