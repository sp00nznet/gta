/*
 * gta1_text.m - GTA1's letters drawn anew in HD, in the style of the game's
 * own: the HUD's and the menus' (F10's HUD text, --hud-text hd).
 *
 * The HUD's text (the zone's name, the pager's messages, the score) is
 * drawn a glyph at a time by sub_00489683 (16-bit) or sub_004896D8 (the
 * same, clipped at the left and right): (glyph, w, h, dst, pitch[, left,
 * right]). Each texel but 0 is the colour at the current CLUT ([0x78C10C])
 * with the texel as the second byte. tools/patch_gen.py hooks both; the hook
 * records the glyph when it is one of the current font's ([0x513228]: +0 the
 * glyph count, +2 the first character, +4 the kind, then eight bytes a
 * glyph from +0xC, its width the first byte and its texels' address at
 * +0x10), with its place in the frame, the CLUT, its character and the
 * pixels under it before it is drawn. The game's blit then runs as always.
 *
 * gta1_present.m composes the frame again from the city kept before the HUD.
 * With HD text on, it first puts back the pixels under each glyph (the last
 * drawn first), so the frame is the HUD without its letters; then, after
 * the HUD is enlarged, each letter is drawn anew over its place.
 *
 * The front end (the menus, 640x480) draws its text with sub_004898AC and
 * its clipped twin sub_00489904 when in 16 bits ([0x511590] is VESA's 0x111
 * or 0x110): (glyph, w, h, dst[, left, right]), 640 pixels a row, each texel
 * but 0 the colour at [0x51156C] + 2 * texel, into the menus' own page
 * ([0x511904], an MGL memory DC's surface, copied whole to the frame). They
 * are recorded the same way in a list of their own, each glyph's place being
 * its offset in that page. gta1_present.m takes them with each 16-bit frame
 * it is not composing from a city and keeps those still in the frame as
 * drawn (a glyph something has drawn over is left as it is). It puts back
 * the pixels each one changed, enlarges the frame as it will be shown and
 * draws the letters anew over it. The 8-bit front end's two (sub_00489814,
 * sub_00489851) are left.
 *
 * A letter drawn anew:
 *
 *   - the character, from the glyph's index in its font (+2 the first;
 *     those past 0x7F through the game's table at 0x4B0980; the numbers'
 *     fonts start at 0: the digits, then 10 the multiplier's x);
 *   - in the face of k_faces that covers the game font's letters and
 *     digits best, measured once for each font: Arial Rounded Bold for the
 *     HUD's rounded ones, Krungthep for the menus' and the score's square
 *     ones (all three faces come with macOS);
 *   - fitted to the box the letter's texels fill, as tall as it and as wide
 *     within limits, centred;
 *   - coloured as the glyph is: its texels split into the letter and the
 *     dark ones (Otsu's threshold on luminance). Where a font's dark ones
 *     are an outline round its letters or a shadow down and right of them
 *     (measured with its face), each letter has that; the letter's colours,
 *     row by row, are a gradient down it.
 *
 * Each letter is made once (CoreText into a bitmap, K pixels a texel) for
 * its texels and colours, and kept. A glyph that cannot be made is left as
 * the game drew it. Built without ARC.
 */
#import <Metal/Metal.h>
#import <CoreText/CoreText.h>
#import <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "win32hle.h"
#include "gta1_text.h"

extern uint32_t g_rows_va;
#define FONT_CUR  0x00513228u                /* the font text is drawn in */
#define CLUT_CUR  0x0078C10Cu                /* the CLUT the HUD's blit colours by */
#define FE_PAL    0x0051156Cu                /* the front end's: 16-bit colours by texel */
#define FE_PITCH  1280u                      /* the front end's rows, in bytes */
#define FE_MEMDC  0x00511904u                /* the page the menus are drawn in, copied to the frame */
#define ACCENTS   0x004B0980u                /* characters past 0x7F -> glyph codes (sub_004308D0) */
#define MAXG      4096                       /* glyphs a frame */
#define K         8                          /* HD pixels a texel */
#define CACHE     1024                       /* letters made */

typedef struct {
    int x, y, w, h, cl, cr;                  /* the cell in the frame; columns not drawn */
    uint32_t page, src, lut, dst;            /* dst: its first column drawn */
    int fe;                                  /* coloured by the front end's palette, not a CLUT */
    int face, fx;                            /* its font's: the face (k_faces) and effect (k_fx) its letter is drawn with */
    uint16_t ch;
    uint64_t key;
    size_t bg;                               /* its pixels under it, in the list's bg: (w - cl - cr) x h */
    int ok;                                  /* made: unpainted and drawn anew */
} glyph_t;
typedef struct {
    glyph_t g[MAXG];
    int n, live, taken;
    uint16_t *bg;
    size_t bg_n, bg_cap;
} list_t;
static list_t g_hud_l, g_fe_l;               /* the HUD's (a city frame's), the front end's */
static list_t *g_l = &g_hud_l;               /* the one taken last: cell, unpaint, draw */
static int g_on;
static uint64_t g_fe_taken, g_fe_kept, g_fe_left;
static struct { uint64_t key; id<MTLTexture> tex; int none; } g_cache[CACHE];
static int g_cached;
static id<MTLRenderPipelineState> g_pipe;
static id<MTLSamplerState> g_smp;
static uint64_t g_recorded, g_made, g_failed, g_frames, g_glyphs_drawn, g_flushes, g_check_px, g_check_bad;
static int g_check = -1;                     /* GTA1_TEXT_CHECK: each frame's glyphs against the frame */

void gta1_text_set(int on) { g_on = on != 0; }
int gta1_text_on(void) { return g_on; }
void gta1_text_begin(void) {
    g_hud_l.n = 0, g_hud_l.bg_n = 0, g_hud_l.live = 1;
    g_fe_l.n = 0, g_fe_l.bg_n = 0, g_fe_l.taken = 0;   /* the front end's drawn into a city frame: not its */
}

static uint64_t fnv(uint64_t h, const void *p, size_t n) {
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001B3ull;
    return h;
}
static uint16_t clut(uint32_t lut, uint8_t t) { return MEM16(lut + ((uint32_t)t << 8)); }
static uint16_t col(const glyph_t *g, uint8_t t) { return g->fe ? MEM16(g->lut + 2u * t) : clut(g->lut, t); }

/* The character glyph idx of font f stands for, 0 if none. */
static uint16_t char_of(uint32_t f, int idx) {
    uint32_t first = MEM16(f + 2), code = (uint32_t)idx + first, ch = code;
    if (first == 0)                          /* the numbers' fonts (score, multiplier): 0..9, then the x */
        ch = code < 10 ? '0' + code : code == 10 ? 'x' : 0;
    else if (code < 0x20 || code > 0x7E) {   /* a character past 0x7F: the one the game's table gives this code */
        ch = 0;
        for (uint32_t c = 0x80; c < 0x100 && !ch; c++) if (MEM16(ACCENTS + 2 * c) == code) ch = c;
    }
    return (uint16_t)ch;
}
static void style_of(uint32_t font, glyph_t *g);

/* The glyph about to be drawn into L, if it is a letter of the current font:
 * its texels at src, w x h, its first column drawn at dst, rows pitch bytes
 * apart, cl and cr columns not drawn, coloured by lut. */
static glyph_t *record(list_t *L, int fe, uint32_t src, int w, int h, uint32_t dst, uint32_t pitch,
                       int cl, int cr, uint32_t lut) {
    if (L->taken) L->n = 0, L->bg_n = 0, L->taken = 0;   /* a frame after the one taken */
    if (L->n == MAXG) return NULL;
    if (w <= 0 || h <= 0 || w > 128 || h > 128 || cl < 0 || cr < 0 || cl + cr >= w) return NULL;
    uint32_t f = MEM32(FONT_CUR);
    if (!f || MEM32(f + 4) == 1) return NULL;   /* none, or the other kind */
    int n = MEM8(f), idx = -1;
    for (int i = 0; i < n; i++) if (MEM32(f + 0x10 + 8u * (uint32_t)i) == src) { idx = i; break; }
    if (idx < 0) return NULL;                /* not a letter */
    int vis = w - cl - cr;
    if (L->bg_n + (size_t)vis * h > L->bg_cap) {
        size_t c = L->bg_cap ? L->bg_cap * 2 : 65536;
        while (c < L->bg_n + (size_t)vis * h) c *= 2;
        uint16_t *b = realloc(L->bg, c * 2);
        if (!b) return NULL;
        L->bg = b, L->bg_cap = c;
    }
    glyph_t *g = &L->g[L->n];
    memset(g, 0, sizeof *g);
    g->x = -1, g->y = -1, g->w = w, g->h = h, g->cl = cl, g->cr = cr;
    g->src = src, g->lut = lut, g->dst = dst, g->fe = fe, g->bg = L->bg_n;
    g->ch = char_of(f, idx);
    style_of(f, g);
    uint64_t k = fnv(0xCBF29CE484222325ull, &g->w, sizeof g->w * 2);
    k = fnv(k, &g->ch, sizeof g->ch);
    k = fnv(k, &g->face, sizeof g->face), k = fnv(k, &g->fx, sizeof g->fx);
    for (int i = 0; i < w * h; i++) {        /* its texels and the colours they are drawn in */
        uint8_t t = MEM8(src + (uint32_t)i);
        uint16_t c = t ? col(g, t) : 0;
        k = fnv(k, &t, 1), k = fnv(k, &c, 2);
    }
    g->key = k;
    for (int yy = 0; yy < h; yy++)           /* what it is drawn over */
        for (int xx = 0; xx < vis; xx++) L->bg[L->bg_n++] = MEM16(dst + (uint32_t)yy * pitch + (uint32_t)xx * 2);
    L->n++, g_recorded++;
    return g;
}

/* The top of sub_00489683 / sub_004896D8 (tools/patch_gen.py): the HUD's. */
void gta1_text_glyph(int clipped) {
    if (!g_on || !g_hud_l.live) return;
    uint32_t src = MEM32(g_esp + 4), dst = MEM32(g_esp + 16);
    int w = (int)MEM32(g_esp + 8), h = (int)MEM32(g_esp + 12), pitch = (int)MEM32(g_esp + 20);
    int cl = clipped ? (int)MEM32(g_esp + 24) : 0, cr = clipped ? (int)MEM32(g_esp + 28) : 0;
    uint32_t page = MEM32(g_rows_va), row = MEM32(g_rows_va + 4) - page;
    if (pitch <= 0 || row != (uint32_t)pitch * 2 || dst < page) return;
    glyph_t *g = record(&g_hud_l, 0, src, w, h, dst, row, cl, cr, MEM32(CLUT_CUR));
    if (!g) return;
    uint32_t off = dst - page;
    g->x = (int)(off % row) / 2 - cl, g->y = (int)(off / row), g->page = page;
}

/* The top of sub_004898AC / sub_00489904: the front end's, in 16 bits. */
void gta1_text_fe_glyph(int clipped) {
    if (!g_on) return;
    uint32_t src = MEM32(g_esp + 4), dst = MEM32(g_esp + 16);
    int w = (int)MEM32(g_esp + 8), h = (int)MEM32(g_esp + 12);
    int cl = clipped ? (int)MEM32(g_esp + 20) : 0, cr = clipped ? (int)MEM32(g_esp + 24) : 0;
    record(&g_fe_l, 1, src, w, h, dst, FE_PITCH, cl, cr, MEM32(FE_PAL));
}

/* Glyph i of L's texels against the frame (row 0 at `page`, `row` bytes a
 * row): its pixels counted, those not as drawn returned. A pixel a later
 * glyph has drawn over is not its. */
static uint64_t against(const list_t *L, int i, const uint8_t *page, size_t row, uint64_t *px) {
    const glyph_t *g = &L->g[i];
    uint64_t bad = 0;
    for (int yy = 0; yy < g->h; yy++)
        for (int xx = g->cl; xx < g->w - g->cr; xx++) {
            uint8_t t = MEM8(g->src + (uint32_t)(yy * g->w + xx));
            if (!t) continue;
            int later = 0;
            for (int j = i + 1; j < L->n && !later; j++) {
                const glyph_t *o = &L->g[j];
                if (!o->key) continue;
                int ox = g->x + xx - o->x, oy = g->y + yy - o->y;
                later = ox >= o->cl && ox < o->w - o->cr && oy >= 0 && oy < o->h && MEM8(o->src + (uint32_t)(oy * o->w + ox));
            }
            if (later) continue;
            (*px)++;
            if (*(const uint16_t *)(page + (size_t)(g->y + yy) * row + (size_t)(g->x + xx) * 2) != col(g, t)) bad++;
        }
    return bad;
}

int gta1_text_count(const void *page, int w, int h) {
    list_t *L = &g_hud_l;
    if (!g_on || !L->live || !L->n) return 0;
    L->live = 0;                             /* this frame's, taken once */
    g_l = L;
    if ((const void *)&MEM8(L->g[0].page) != page) return 0;
    for (int i = 0; i < L->n; i++) {
        glyph_t *g = &L->g[i];
        if (g->x + g->cl < 0 || g->y < 0 || g->x + g->w - g->cr > w || g->y + g->h > h) g->key = 0;   /* off the frame: left */
    }
    if (g_check < 0) g_check = getenv("GTA1_TEXT_CHECK") != NULL;
    if (g_check) {                           /* each glyph's texels are in the frame as the blit drew them */
        uint32_t row = MEM32(g_rows_va + 4) - MEM32(g_rows_va);
        uint64_t bad = 0, px = 0;
        for (int i = 0; i < L->n; i++)
            if (L->g[i].key) bad += against(L, i, page, row, &px);
        g_check_px += px, g_check_bad += bad;
        if (bad || (g_frames % 200) == 0)
            fprintf(stderr, "[text] check: frame %llu, %d glyphs, %llu of their pixels, %llu not as drawn\n",
                    (unsigned long long)g_frames, L->n, (unsigned long long)px, (unsigned long long)bad);
    }
    g_frames++;
    return L->n;
}

int gta1_text_fe_count(const void *page, int w, int h, int pitch) {
    list_t *L = &g_fe_l;
    g_l = L;
    if (!g_on || !L->n || pitch != (int)FE_PITCH) return 0;
    L->taken = 1;                            /* the next glyph begins the next frame's; till then these stay */
    const uint8_t *p0 = page;
    int kept = 0;
    /* drawn into the frame, or into the menus' own page (an MGL memory DC's
     * surface) that is then copied to it whole: the place is the same */
    uint32_t va = hle_va(page), mem = MEM32(FE_MEMDC);
    for (int i = 0; i < L->n; i++) {
        glyph_t *g = &L->g[i];
        int64_t off = (int64_t)g->dst - va;
        if (off < 0 || off >= (int64_t)h * pitch) off = mem ? (int64_t)g->dst - mem : -1;
        g->ok = 0;
        if (!g->key || off < 0 || off >= (int64_t)h * pitch) { g->key = 0; continue; }
        g->x = (int)(off % pitch) / 2 - g->cl, g->y = (int)(off / pitch);
        if (g->x + g->cl < 0 || g->x + g->w - g->cr > w || g->y + g->h > h) g->key = 0;
    }
    /* the last first, so a glyph drawn over by one still there is known */
    uint64_t px_all = 0, bad_all = 0;
    for (int i = L->n - 1; i >= 0; i--) {
        if (!L->g[i].key) continue;
        uint64_t px = 0, bad = against(L, i, p0, (size_t)pitch, &px);
        px_all += px;
        if (bad) L->g[i].key = 0, bad_all++, g_fe_left++;   /* drawn over since: left as it is */
        else kept++, g_fe_kept++;
    }
    if (g_check < 0) g_check = getenv("GTA1_TEXT_CHECK") != NULL;
    if (g_check && (bad_all || (g_fe_taken % 100) == 0))
        fprintf(stderr, "[text] front end: frame %llu, %d glyphs, %d still as drawn (%llu pixels), %llu drawn over\n",
                (unsigned long long)g_fe_taken, L->n, kept, (unsigned long long)px_all, (unsigned long long)bad_all);
    g_fe_taken++;
    return kept ? L->n : 0;
}
void gta1_text_cell(int i, int *x, int *y, int *w, int *h, int *cl, int *cr) {
    const glyph_t *g = &g_l->g[i];
    *x = g->x, *y = g->y, *w = g->w, *h = g->h, *cl = g->cl, *cr = g->cr;
}

/* ---- a letter made ---------------------------------------------------- */

static float lum(const float *c) { return 0.3f * c[0] + 0.59f * c[1] + 0.11f * c[2]; }

/* A glyph's texels read: each 0 (none), 1 (the letter) or 2 (its dark
 * outline or shadow); and the letter's box. */
typedef struct {
    int w, h;
    uint8_t *m;
    float (*c)[3];
    int bx0, by0, bx1, by1;
    int fx, nd;                              /* the font's effect (k_fx); the dark texels */
    float dark[3];
} shape_t;

/* The effects a font's dark texels may be: 0 none, 1 an outline a texel wide
 * round the letter, then shadows so many texels right and down of it. */
static const int k_fx[][2] = { { 0, 0 }, { 0, 0 }, { 1, 1 }, { 1, 0 }, { 0, 1 }, { 2, 2 }, { 2, 1 }, { 1, 2 }, { 2, 0 }, { 0, 2 } };
#define NFX 10

static void shape_free(shape_t *s) { free(s->m), free(s->c), s->m = NULL, s->c = NULL; }

/* The letter's and the dark texels' split: Otsu's threshold on luminance,
 * taken when the dark side is under half as bright as the light. With no
 * effect (fx 0) every texel is the letter's. */
static int shape_read(shape_t *s, const glyph_t *g, uint32_t src, int w, int h, int fx) {
    int n = w * h;
    memset(s, 0, sizeof *s);
    s->w = w, s->h = h;
    s->m = calloc((size_t)n, 1), s->c = calloc((size_t)n, sizeof *s->c);
    if (!s->m || !s->c) { shape_free(s); return -1; }
    int hist[64] = { 0 }, cnt = 0;
    float *l = calloc((size_t)n, sizeof *l);
    if (!l) { shape_free(s); return -1; }
    for (int i = 0; i < n; i++) {
        uint8_t t = MEM8(src + (uint32_t)i);
        if (!t) continue;
        uint16_t v = col(g, t);
        s->c[i][0] = ((v >> 11) & 31) / 31.0f, s->c[i][1] = ((v >> 5) & 63) / 63.0f, s->c[i][2] = (v & 31) / 31.0f;
        l[i] = lum(s->c[i]);
        int b = (int)(l[i] * 63.999f);
        hist[b < 0 ? 0 : b > 63 ? 63 : b]++, cnt++;
        s->m[i] = 1;
    }
    if (!cnt) { free(l), shape_free(s); return -1; }
    float best = -1, cut = -1, sum = 0;
    for (int b = 0; b < 64; b++) sum += (float)b * hist[b];
    float sb = 0;
    int wb = 0;
    for (int b = 0; b < 63; b++) {               /* the cut between bins b and b + 1 */
        wb += hist[b], sb += (float)b * hist[b];
        int wf = cnt - wb;
        if (!wb || !wf) continue;
        float mb = sb / wb, mf = (sum - sb) / wf, v = (float)wb * wf * (mb - mf) * (mb - mf);
        if (v > best && mb < 0.5f * mf) best = v, cut = (b + 1) / 64.0f;
    }
    int nd = 0;
    for (int i = 0; i < n; i++)
        if (s->m[i] && l[i] < cut) {
            s->m[i] = 2, nd++;
            s->dark[0] += s->c[i][0], s->dark[1] += s->c[i][1], s->dark[2] += s->c[i][2];
        }
    free(l);
    if (nd) s->dark[0] /= nd, s->dark[1] /= nd, s->dark[2] /= nd;
    s->nd = nd;
    s->fx = fx;
    if (!fx)                                     /* no effect: the dark texels are the letter's too */
        for (int i = 0; i < n; i++) if (s->m[i] == 2) s->m[i] = 1;
    s->bx0 = w, s->by0 = h, s->bx1 = -1, s->by1 = -1;
    for (int i = 0; i < n; i++) {
        if (s->m[i] != 1) continue;
        int x = i % w, y = i / w;
        if (x < s->bx0) s->bx0 = x;
        if (x > s->bx1) s->bx1 = x;
        if (y < s->by0) s->by0 = y;
        if (y > s->by1) s->by1 = y;
    }
    if (s->bx1 < 0) { shape_free(s); return -1; }
    return 0;
}

/* For each effect: the texels it would make of the letter, and those of them
 * that are dark. */
static void fx_count(const shape_t *s, int *in, int *model) {
    int w = s->w, h = s->h;
    for (int k = 1; k < NFX; k++)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int i = y * w + x, at = 0;
                if (s->m[i] == 1) continue;
                if (k == 1) {
                    for (int dy = -1; dy <= 1 && !at; dy++)
                        for (int dx = -1; dx <= 1 && !at; dx++) {
                            int xx = x + dx, yy = y + dy;
                            at = xx >= 0 && yy >= 0 && xx < w && yy < h && s->m[yy * w + xx] == 1;
                        }
                } else {
                    int xx = x - k_fx[k][0], yy = y - k_fx[k][1];
                    at = xx >= 0 && yy >= 0 && s->m[yy * w + xx] == 1;
                }
                model[k] += at, in[k] += at && s->m[i] == 2;
            }
}

/* The faces a game font may be drawn in, the one whose letters cover its
 * glyphs best being chosen for it: rounded (the HUD's), square (the menus'). */
static const char *const k_faces[] = { "ArialRoundedMTBold", "Krungthep", "Verdana-Bold" };
#define NFACE 3
static CTFontRef g_face[NFACE];
static int g_face_none[NFACE];
static struct { uint32_t font, first; int n, h, face, fx; } g_fonts[32];   /* first: its first glyph's texels (an address may be reused) */
static int g_nfonts;

/* The character drawn for ch in face f: Krungthep's zero is slashed and the
 * game's are not, so its O stands for it. */
static uint16_t shown(int f, uint16_t ch) { return f == 1 && ch == '0' ? 'O' : ch; }

static CTFontRef face(int i) {
    if (g_face[i] || g_face_none[i]) return g_face[i];
    CFStringRef n = CFStringCreateWithCString(NULL, k_faces[i], kCFStringEncodingASCII);
    CTFontRef f = n ? CTFontCreateWithName(n, 100, NULL) : NULL;
    CFStringRef ps = f ? CTFontCopyPostScriptName(f) : NULL;
    if (!ps || CFStringCompare(ps, n, 0) != kCFCompareEqualTo) {   /* not on this Mac: a stand-in, not used */
        if (f) CFRelease(f);
        f = NULL, g_face_none[i] = 1;
    }
    if (ps) CFRelease(ps);
    if (n) CFRelease(n);
    return g_face[i] = f;
}

/* The character's path in face fc, fitted to the letter's box (texels,
 * k pixels each, y down): as tall as the box, as wide within 0.8 to 1.25
 * times that scale, centred. NULL if the face has no shape for it. */
static CGPathRef fitted(CTFontRef fc, uint16_t ch, const shape_t *s, float k) {
    UniChar u = ch;
    if (ch >= 0x80) {                        /* the game's characters past 0x7F are Windows-1252's */
        uint8_t b = (uint8_t)ch;
        CFStringRef str = CFStringCreateWithBytes(NULL, &b, 1, kCFStringEncodingWindowsLatin1, false);
        if (str && CFStringGetLength(str) == 1) u = CFStringGetCharacterAtIndex(str, 0);
        if (str) CFRelease(str);
    }
    CGGlyph gl = 0;
    if (!fc || !CTFontGetGlyphsForCharacters(fc, &u, &gl, 1) || !gl) return NULL;
    CGPathRef shape = CTFontCreatePathForGlyph(fc, gl, NULL);
    if (!shape) return NULL;
    CGRect pb = CGPathGetPathBoundingBox(shape);
    if (CGRectIsEmpty(pb)) { CGPathRelease(shape); return NULL; }
    CGFloat tx0 = s->bx0 * k, tx1 = (s->bx1 + 1) * k, ty0 = s->by0 * k, ty1 = (s->by1 + 1) * k;
    CGFloat sy = (ty1 - ty0) / pb.size.height, sx = (tx1 - tx0) / pb.size.width;
    if (sx < 0.8 * sy) sx = 0.8 * sy;
    if (sx > 1.25 * sy) sx = 1.25 * sy;      /* wider would thicken its strokes past its neighbours' */
    CGFloat cx = (tx0 + tx1) / 2, cy = (ty0 + ty1) / 2;
    CGAffineTransform t = CGAffineTransformMake(sx, 0, 0, -sy, cx - sx * CGRectGetMidX(pb), cy + sy * CGRectGetMidY(pb));
    CGPathRef p = CGPathCreateCopyByTransformingPath(shape, &t);
    CGPathRelease(shape);
    return p;
}

/* How well face fc's letter covers the glyph's: the texels both fill, and
 * those either fills, the face's drawn at 4 pixels a texel and counted
 * where it covers half a texel. */
static void cover(CTFontRef fc, uint16_t ch, const shape_t *s, int *both, int *either) {
    const int k = 4, W = s->w * k, H = s->h * k;
    CGPathRef p = fitted(fc, ch, s, k);
    uint8_t *px = calloc((size_t)W * H, 1);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceGray();
    CGContextRef ctx = px ? CGBitmapContextCreate(px, (size_t)W, (size_t)H, 8, (size_t)W, cs, (CGBitmapInfo)kCGImageAlphaNone) : NULL;
    if (ctx && p) {
        CGContextTranslateCTM(ctx, 0, H);
        CGContextScaleCTM(ctx, 1, -1);
        CGContextAddPath(ctx, p);
        CGContextSetGrayFillColor(ctx, 1, 1);
        CGContextFillPath(ctx);
    }
    for (int y = 0; y < s->h; y++)
        for (int x = 0; x < s->w; x++) {
            int sum = 0;
            for (int yy = 0; ctx && yy < k; yy++)
                for (int xx = 0; xx < k; xx++) sum += px[(size_t)(y * k + yy) * W + x * k + xx];
            int f = sum >= 255 * k * k / 2, g = s->m[y * s->w + x] == 1;
            *both += f && g, *either += f || g;
        }
    if (ctx) CGContextRelease(ctx);
    CGColorSpaceRelease(cs);
    free(px);
    if (p) CGPathRelease(p);
}

/* The style game font `font` is drawn in, into g: the effect its dark texels
 * make and the face, chosen the first time it is seen from its letters and
 * digits (their texels coloured as g's are). */
static void style_of(uint32_t font, glyph_t *g) {
    int n = MEM8(font), h = g->h;
    uint32_t first = MEM32(font + 0x10);
    for (int i = 0; i < g_nfonts; i++)
        if (g_fonts[i].font == font && g_fonts[i].first == first && g_fonts[i].n == n && g_fonts[i].h == h) {
            g->face = g_fonts[i].face, g->fx = g_fonts[i].fx;
            return;
        }
    int both[NFACE] = { 0 }, either[NFACE] = { 0 }, in[NFX] = { 0 }, model[NFX] = { 0 }, nd = 0, fx = 0;
    uint64_t t0 = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for (int pass = 0; pass < 2; pass++) {       /* the effect, then the face of what is left */
        for (int i = 0; i < n; i++) {
            uint16_t ch = char_of(font, i);
            if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'))) continue;
            int w = MEM8(font + 0xC + 8u * (uint32_t)i);
            uint32_t src = MEM32(font + 0x10 + 8u * (uint32_t)i);
            if (w <= 0 || w > 128 || !src) continue;
            shape_t s;
            if (shape_read(&s, g, src, w, h, pass ? fx : 1) != 0) continue;
            if (!pass) fx_count(&s, in, model), nd += s.nd;
            else for (int f = 0; f < NFACE; f++) if (face(f)) cover(face(f), shown(f, ch), &s, &both[f], &either[f]);
            shape_free(&s);
        }
        float fit = 0.6f;                        /* fitted worse than this: no effect */
        for (int k = 1; !pass && nd && k < NFX; k++) {
            float f1 = 2.0f * in[k] / (float)(model[k] + nd);
            if (f1 > fit) fit = f1, fx = k;
        }
    }
    int best = 0;
    float bs = -1;
    for (int f = 0; f < NFACE; f++) {
        float sc = either[f] ? (float)both[f] / either[f] : -1;
        if (face(f) && sc > bs) bs = sc, best = f;
    }
    g->face = best, g->fx = fx;
    int at = g_nfonts < (int)(sizeof g_fonts / sizeof *g_fonts) ? g_nfonts++ : (int)(font >> 4) % 32;
    g_fonts[at].font = font, g_fonts[at].first = first, g_fonts[at].n = n, g_fonts[at].h = h;
    g_fonts[at].face = best, g_fonts[at].fx = fx;
    fprintf(stderr, "[text] font %08x (%d glyphs %d high from code %d, first drawn '%c'): %s", font, n, h, MEM16(font + 2),
            g->ch >= 0x20 && g->ch < 0x7F ? g->ch : '?', k_faces[best]);
    for (int f = 0; f < NFACE; f++) if (either[f]) fprintf(stderr, "%s %s %.3f", f ? "," : " (texels covered:", k_faces[f], (double)both[f] / either[f]);
    fprintf(stderr, "%s, %s", either[0] ? ")" : "", fx == 0 ? "no effect" : fx == 1 ? "an outline" : "a shadow");
    if (fx > 1) fprintf(stderr, " %d,%d", k_fx[fx][0], k_fx[fx][1]);
    if (fx) fprintf(stderr, " (fit %.2f)", 2.0 * in[fx] / (double)(model[fx] + nd));
    fprintf(stderr, ", %.1f ms\n", (double)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - t0) / 1e6);
}

/* The glyph's letter in HD: w * K x h * K, premultiplied RGBA. nil if it has
 * no shape to draw (a space, a character the face lacks). */
static id<MTLTexture> make(id<MTLDevice> dev, const glyph_t *g) {
    if (!g->ch) return nil;
    shape_t s;
    if (shape_read(&s, g, g->src, g->w, g->h, g->fx) != 0) return nil;
    int w = g->w, h = g->h;
    id<MTLTexture> tex = nil;
    /* the letter's colour row by row; a row with none takes the nearest's */
    int rows = s.by1 - s.by0 + 1;
    CGFloat *stops = calloc((size_t)rows * 4, sizeof *stops);
    CGFloat *at = calloc((size_t)rows, sizeof *at);
    int *have = calloc((size_t)rows, sizeof *have);
    CGPathRef p = stops && at && have ? fitted(face(g->face), shown(g->face, g->ch), &s, K) : NULL;
    if (!p) goto out;
    for (int r = 0; r < rows; r++) {
        float c3[3] = { 0, 0, 0 };
        int k = 0;
        for (int x = 0; x < w; x++) {
            int i = (s.by0 + r) * w + x;
            if (s.m[i] == 1) c3[0] += s.c[i][0], c3[1] += s.c[i][1], c3[2] += s.c[i][2], k++;
        }
        if (k) stops[4 * r] = c3[0] / k, stops[4 * r + 1] = c3[1] / k, stops[4 * r + 2] = c3[2] / k, have[r] = 1;
        stops[4 * r + 3] = 1;
        at[r] = rows > 1 ? (CGFloat)r / (rows - 1) : 0;
    }
    for (int r = 0; r < rows; r++) {
        if (have[r]) continue;
        int best = -1;
        for (int d = 1; d < rows && best < 0; d++) {
            if (r - d >= 0 && have[r - d]) best = r - d;
            else if (r + d < rows && have[r + d]) best = r + d;
        }
        if (best >= 0) memcpy(&stops[4 * r], &stops[4 * best], 3 * sizeof *stops);
    }
    int W = w * K, H = h * K;
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx = CGBitmapContextCreate(NULL, (size_t)W, (size_t)H, 8, (size_t)W * 4, cs,
                                             kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    if (ctx) {
        CGContextTranslateCTM(ctx, 0, H);    /* y down, as the frame */
        CGContextScaleCTM(ctx, 1, -1);
        CGContextSetRGBFillColor(ctx, s.dark[0], s.dark[1], s.dark[2], 1);
        CGContextSetRGBStrokeColor(ctx, s.dark[0], s.dark[1], s.dark[2], 1);
        if (s.fx == 1 && s.nd) {                     /* the outline: a texel out from the letter's edge */
            CGContextAddPath(ctx, p);
            CGContextSetLineWidth(ctx, 2 * K);
            CGContextSetLineJoin(ctx, kCGLineJoinRound);
            CGContextStrokePath(ctx);
        } else if (s.fx > 1 && s.nd) {              /* the shadow: the letter again, down and right */
            CGContextSaveGState(ctx);
            CGContextTranslateCTM(ctx, k_fx[s.fx][0] * K, k_fx[s.fx][1] * K);
            CGContextAddPath(ctx, p);
            CGContextFillPath(ctx);
            CGContextRestoreGState(ctx);
        }
        CGGradientRef gr = CGGradientCreateWithColorComponents(cs, stops, at, (size_t)rows);
        CGContextSaveGState(ctx);
        CGContextAddPath(ctx, p);
        CGContextClip(ctx);
        if (gr) CGContextDrawLinearGradient(ctx, gr, CGPointMake(0, (s.by0 + 0.5) * K), CGPointMake(0, (s.by1 + 0.5) * K),
                                            kCGGradientDrawsBeforeStartLocation | kCGGradientDrawsAfterEndLocation);
        CGContextRestoreGState(ctx);
        if (gr) CGGradientRelease(gr);
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                     width:(NSUInteger)W height:(NSUInteger)H mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead;
        tex = [dev newTextureWithDescriptor:d];
        if (tex) [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)W, (NSUInteger)H) mipmapLevel:0
                          withBytes:CGBitmapContextGetData(ctx) bytesPerRow:(NSUInteger)W * 4];
        CGContextRelease(ctx);
    }
    CGColorSpaceRelease(cs);
out:
    if (p) CGPathRelease(p);
    free(stops), free(at), free(have);
    shape_free(&s);
    return tex;
}

/* The glyph's letter: made once for its texels and colours. nil: left as drawn. */
static id<MTLTexture> letter(id<MTLDevice> dev, const glyph_t *g) {
    if (!g->key) return nil;
    unsigned at = (unsigned)(g->key % CACHE);
    for (int probe = 0; probe < CACHE; probe++, at = (at + 1) % CACHE) {
        if (g_cache[at].key == g->key) return g_cache[at].tex;
        if (!g_cache[at].key) break;
    }
    if (g_cached >= CACHE * 3 / 4) {         /* full: begun again */
        for (int i = 0; i < CACHE; i++) [g_cache[i].tex release], g_cache[i].tex = nil, g_cache[i].key = 0;
        g_cached = 0, g_flushes++;
        at = (unsigned)(g->key % CACHE);
    }
    while (g_cache[at].key) at = (at + 1) % CACHE;
    id<MTLTexture> t = make(dev, g);
    g_cache[at].key = g->key, g_cache[at].tex = t, g_cached++;
    if (t) g_made++;
    else g_failed++;
    return t;
}

void gta1_text_unpaint(void *frame) {
    id<MTLTexture> f = (id<MTLTexture>)frame;
    list_t *L = g_l;
    if (!f) return;
    @autoreleasepool {
        for (int i = 0; i < L->n; i++) L->g[i].ok = letter(f.device, &L->g[i]) != nil;
        for (int i = L->n - 1; i >= 0; i--) {    /* the last drawn first: what was under the first comes back */
            const glyph_t *g = &L->g[i];
            if (!g->ok) continue;
            int vis = g->w - g->cl - g->cr;
            [f replaceRegion:MTLRegionMake2D((NSUInteger)(g->x + g->cl), (NSUInteger)g->y, (NSUInteger)vis, (NSUInteger)g->h)
                 mipmapLevel:0 withBytes:L->bg + g->bg bytesPerRow:(NSUInteger)vis * 2];
        }
    }
}

int gta1_text_fe_select(void) { g_l = &g_fe_l; return g_fe_l.n; }

int gta1_text_fe_unpaint(void *device, uint16_t *px, int pitch_px) {
    id<MTLDevice> dev = (id<MTLDevice>)device;
    list_t *L = &g_fe_l;
    int n = 0;
    if (!dev || !px) return 0;
    @autoreleasepool {
        for (int i = 0; i < L->n; i++) n += (L->g[i].ok = L->g[i].key && letter(dev, &L->g[i]) != nil);
    }
    for (int i = L->n - 1; i >= 0; i--) {    /* the last drawn first; only the pixels each one changed */
        const glyph_t *g = &L->g[i];
        if (!g->ok) continue;
        int vis = g->w - g->cl - g->cr;
        for (int yy = 0; yy < g->h; yy++)
            for (int xx = 0; xx < vis; xx++)
                if (MEM8(g->src + (uint32_t)(yy * g->w + g->cl + xx)))
                    px[(size_t)(g->y + yy) * pitch_px + g->x + g->cl + xx] = L->bg[g->bg + (size_t)yy * vis + xx];
    }
    return n;
}

static const char *k_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VO { float4 pos [[position]]; float2 uv; };\n"
"vertex VO tx_vs(uint vid [[vertex_id]], constant float4 *q [[buffer(0)]], constant float2 &size [[buffer(1)]]) {\n"
"    float2 c = float2(vid & 1, vid >> 1);\n"             /* q[0]: x0 y0 x1 y1; q[1]: u0 v0 u1 v1 */
"    float2 p = mix(q[0].xy, q[0].zw, c), t = mix(q[1].xy, q[1].zw, c);\n"
"    VO o; o.pos = float4(p.x / size.x * 2 - 1, 1 - p.y / size.y * 2, 0, 1); o.uv = t; return o;\n"
"}\n"
"fragment float4 tx_fs(VO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
"    return t.sample(s, in.uv);\n"                         /* premultiplied */
"}\n";

static int pipe_for(id<MTLDevice> dev) {
    if (g_pipe) return 0;
    NSError *err = nil;
    id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_src] options:nil error:&err];
    if (!lib) { fprintf(stderr, "[text] shaders: %s\n", err ? err.localizedDescription.UTF8String : "?"); return -1; }
    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
    id<MTLFunction> vs = [lib newFunctionWithName:@"tx_vs"], fs = [lib newFunctionWithName:@"tx_fs"];
    d.vertexFunction = vs, d.fragmentFunction = fs;
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    d.colorAttachments[0].blendingEnabled = YES;
    d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
    d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
    d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    g_pipe = [dev newRenderPipelineStateWithDescriptor:d error:&err];
    [d release], [vs release], [fs release], [lib release];
    MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
    sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    g_smp = [dev newSamplerStateWithDescriptor:sd];
    [sd release];
    return g_pipe && g_smp ? 0 : -1;
}

int gta1_text_draw(void *cmdbuf, void *target, const float *out) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)target;
    if (!c || !t || pipe_for(t.device) != 0) return -1;
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = t;
    pd.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    float size[2] = { (float)t.width, (float)t.height };
    [e setRenderPipelineState:g_pipe];
    [e setVertexBytes:size length:sizeof size atIndex:1];
    [e setFragmentSamplerState:g_smp atIndex:0];
    for (int i = 0; i < g_l->n; i++) {
        const glyph_t *g = &g_l->g[i];
        if (!g->ok) continue;
        id<MTLTexture> tex = letter(t.device, g);
        if (!tex) continue;
        const float *o = out + 4 * i;
        float u0 = (float)g->cl / g->w, u1 = (float)(g->w - g->cr) / g->w;   /* the columns drawn */
        float q[8] = { o[0] + (o[2] - o[0]) * u0, o[1], o[0] + (o[2] - o[0]) * u1, o[3], u0, 0, u1, 1 };
        [e setVertexBytes:q length:sizeof q atIndex:0];
        [e setFragmentTexture:tex atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4];
        g_glyphs_drawn++;
    }
    [e endEncoding];
    return 0;
}

void gta1_text_report(void) {
    if (!g_recorded) return;
    fprintf(stderr, "[text] %llu glyphs recorded, %llu frames drawn anew (%llu letters), %llu letters made, %llu without a shape%s\n",
            (unsigned long long)g_recorded, (unsigned long long)g_frames, (unsigned long long)g_glyphs_drawn,
            (unsigned long long)g_made, (unsigned long long)g_failed, g_flushes ? ", the cache begun again" : "");
    if (g_check_px) fprintf(stderr, "[text] check: %llu glyph pixels, %llu not as drawn\n",
                            (unsigned long long)g_check_px, (unsigned long long)g_check_bad);
    if (g_fe_taken) fprintf(stderr, "[text] front end: %llu frames taken, %llu glyphs drawn anew, %llu left as drawn (drawn over)\n",
                            (unsigned long long)g_fe_taken, (unsigned long long)g_fe_kept, (unsigned long long)g_fe_left);
}
