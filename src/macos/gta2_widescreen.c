/*
 * gta2_widescreen.c - GTA2's optional Hor+ widescreen (--widescreen).
 *
 * GTA2's cameras size their projection from the screen's width (cam+0x60 =
 * W * zoom) and their view from a 4:3 rectangle, so a wider mode shows the
 * 4:3 width of the world and less of it vertically (Vert-). With the option,
 * on a screen wider than 4:3, every camera projects as a 4:3 screen of the
 * same height would and widens its view rectangle by A = W / (H * 4/3), the
 * HUD scales with the height and is anchored to the real edges, and the
 * 640x480 bounds used at gameplay time follow the real width.
 *
 * The specification and the HUD's anchor table are from GTA 2 Recompiled's
 * docs/re/widescreen.md (MIT, almost-drowned-rat, commit f0dbee9), checked
 * against this lift's disassembly; the code is this host's. The patches go in
 * through tools/patch_gen_gta2.py (hooks and one-line replacements).
 *
 * It changes behaviour, by design and only when enabled: the view rectangle
 * is also the one the game's "visible to a player" tests and its ped/traffic
 * generation use, so with Hor+ they cover the wider view (no pop-in at the
 * sides), and generation happens further out horizontally. Off (the
 * default), and on any screen 4:3 or narrower, none of this runs.
 *
 * --view V (1.0..1.5, the original 1.0) takes the camera further back, the
 * same way the game's own zoom does: the projection scale and the view's
 * half-extents use the camera's zoom divided by V, and the block renderer's
 * half-ranges grow by V. The zoom the game keeps (cam+0xA4, raised and
 * lowered with speed) is never written, only read. Like Hor+, it widens what
 * the game counts as on screen, by design.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "win32hle.h"

int g_gta2_ws;                                       /* --widescreen */
static int32_t g_view = 1 << 14;                     /* --view, Q14: 1.0 the original camera */
/* --ui-scale U (0.5..1.5): the HUD's scale (+0xA8) times U, its parts kept at
 * the real edges: x by the anchor table (as Hor+ does), y by where they sit
 * (the lower third to the bottom, the middle third centred). Above 1, only as
 * far as the 640-wide layout fits the width. 1.0: as before. */
static double g_ui = 1.0;
void gta2_ui_scale_set(double u) { g_ui = u >= 0.5 && u <= 1.5 ? u : 1.0; }
double gta2_ui_scale_get(void) { return g_ui; }
void gta2_view_set(double v) { g_view = v >= 1.0 && v <= 1.5 ? (int32_t)(v * (1 << 14) + 0.5) : (1 << 14); }
double gta2_view_get(void) { return g_view / (double)(1 << 14); }
static uint32_t g_consts;                            /* guest Q14 values: the virtual screen's x bounds */

#define Q 14
#define ONE (1 << Q)
#define RENDER_CAM (MEM32(0x005E3CC4u))
static int32_t fxmul(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> Q); }   /* sub_00401B60 */
static int32_t fxdiv(int32_t a, int32_t b) { return b ? (int32_t)(((int64_t)a << Q) / b) : 0; }   /* sub_00401B90 */

/* A = W / (4/3 H), Q14, for a camera of this size; 0 when Hor+ does not apply. */
static int32_t aspect(uint32_t w, uint32_t h) {
    if (!g_gta2_ws || !w || !h || (uint64_t)w * 3 <= (uint64_t)h * 4) return 0;
    return (int32_t)(((int64_t)w * 3 << Q) / (4 * (int64_t)h));
}
static int32_t cam_aspect(uint32_t cam) { return cam ? aspect(MEM32(cam + 0x68), MEM32(cam + 0x6C)) : 0; }

int gta2_widescreen_start(void) {
    if (!g_gta2_ws) return 0;
    void *p = hle_alloc(16);
    if (!p) return -1;
    g_consts = hle_va(p);
    fprintf(stderr, "[widescreen] Hor+ on: wider than 4:3 shows more world at the sides\n");
    return 0;
}

/* sub_0041E7A0, a camera's projection scale and view rectangle each frame
 * (thiscall, no arguments). The original's arithmetic in the original order,
 * with the projection from a 4:3 width of this height and the half-width of
 * the view times A. 0: not widescreen, the original runs. */
static int32_t clamp_map(int32_t v) {
    int32_t lo = (int32_t)MEM32(0x005E3DC8u), hi = (int32_t)MEM32(0x005E3E30u);
    return v < lo ? lo : v > hi ? hi : v;
}
/* The fields sub_0041E7A0 writes: +0x60 +0x64, the view +0x78..+0x84 and
 * the margin rectangle +0x20..+0x2C, from a projection width (Q14) and A. */
enum { NOUT = 10 };
static const uint32_t k_out[NOUT] = { 0x60, 0x64, 0x78, 0x7C, 0x80, 0x84, 0x20, 0x24, 0x28, 0x2C };
static void camera_compute(uint32_t cam, int32_t weff, int32_t a, int32_t view, uint32_t out[NOUT]) {
    int32_t zoom = (int32_t)MEM32(cam + 0xA4);
    if (view != ONE) zoom = fxdiv(zoom, view);           /* --view: the zoom, as if further back */
    int32_t inv = fxdiv((int32_t)MEM32(0x005E3D64u), zoom);                    /* 1.0 / zoom */
    int32_t e = fxmul(fxmul((int32_t)MEM32(0x005E3D18u) + (int32_t)MEM32(cam + 0xA0), inv),
                      (int32_t)MEM32(0x005E3F54u));                             /* ((7 + z) / zoom) * 0.5 */
    int32_t ex = a == ONE ? e : fxmul(e, a), ey = fxmul(e, (int32_t)MEM32(0x005E3F34u));   /* x times A; y 0.75 */
    int32_t x = (int32_t)MEM32(cam + 0x98), y = (int32_t)MEM32(cam + 0x9C), m = (int32_t)MEM32(0x005E3D98u);
    int32_t x0 = clamp_map(x - ex), x1 = clamp_map(x + ex), y0 = clamp_map(y - ey), y1 = clamp_map(y + ey);
    out[0] = (uint32_t)fxmul(weff, zoom), out[1] = (uint32_t)fxmul(640 << Q, zoom);
    out[2] = (uint32_t)x0, out[3] = (uint32_t)x1, out[4] = (uint32_t)y0, out[5] = (uint32_t)y1;
    out[6] = (uint32_t)(x0 - m), out[7] = (uint32_t)(x1 + m), out[8] = (uint32_t)(y0 - m), out[9] = (uint32_t)(y1 + m);
}

/* GTA2_WS_SELFTEST=1 (without Hor+): each camera's call predicts, with A = 1
 * and the width as the original uses it, what the original is about to write;
 * the next call of that camera compares the fields with the prediction, so
 * the arithmetic above is checked against the game's own, frame after frame. */
static int g_selftest = -1;
static struct { uint32_t cam; uint32_t want[NOUT]; int armed; } g_pred[4];
static uint64_t g_st_checked, g_st_bad;
static void selftest(uint32_t cam) {
    int slot = -1;
    for (int i = 0; i < 4; i++) if (g_pred[i].cam == cam || (!g_pred[i].cam && slot < 0)) { slot = i; if (g_pred[i].cam == cam) break; }
    if (slot < 0) return;
    if (g_pred[slot].cam == cam && g_pred[slot].armed) {
        int bad = 0;
        for (int k = 0; k < NOUT; k++) if (MEM32(cam + k_out[k]) != g_pred[slot].want[k]) bad = 1;
        g_st_checked++, g_st_bad += (uint64_t)bad;
        if (bad && g_st_bad <= 3)
            fprintf(stderr, "[widescreen] selftest: camera %08X differs (+0x60 %08X want %08X, +0x78 %08X want %08X)\n",
                    cam, MEM32(cam + 0x60), g_pred[slot].want[0], MEM32(cam + 0x78), g_pred[slot].want[2]);
    }
    g_pred[slot].cam = cam, g_pred[slot].armed = 1;
    camera_compute(cam, (int32_t)(MEM32(cam + 0x68) << Q), ONE, ONE, g_pred[slot].want);
}
void gta2_ws_selftest_report(void) {
    if (g_selftest > 0) fprintf(stderr, "[widescreen] selftest: %llu camera frames compared, %llu differ\n",
                                (unsigned long long)g_st_checked, (unsigned long long)g_st_bad);
}

/* sub_0041E7A0, a camera's projection scale and view rectangle each frame
 * (thiscall, no arguments): with Hor+, the original's arithmetic with the
 * projection from a 4:3 width of this height and the view's half-width times
 * A. 0: the original runs. */
int gta2_ws_camera(void) {
    uint32_t cam = g_ecx, out[NOUT];
    int32_t a = cam_aspect(cam);
    if (!a && g_view == ONE) {
        if (g_selftest < 0) g_selftest = getenv("GTA2_WS_SELFTEST") != NULL;
        if (g_selftest && cam) selftest(cam);
        return 0;
    }
    if (!cam) return 0;
    /* Hor+: the projection from a 4:3 width of this height, the view times A;
     * else the width as the original takes it. */
    int32_t weff = a ? (int32_t)(((int64_t)MEM32(cam + 0x6C) << Q) * 640 / 480) : (int32_t)(MEM32(cam + 0x68) << Q);
    camera_compute(cam, weff, a ? a : ONE, g_view, out);
    for (int k = 0; k < NOUT; k++) MEM32(cam + k_out[k]) = out[k];
    return 1;
}

/* sub_0041EB70 (a camera's viewport): the HUD scale +0xA8 from the height,
 * H / 480, instead of W / 640. Called with the camera in esi and W. */
/* The --ui-scale the HUD takes on a w x h screen, Hor+ on (hor) or not:
 * larger only while the HUD's 640-wide layout still fits the width (its
 * right-hand parts would otherwise move over the middle ones): without Hor+
 * the original fills it already (1 at most); with Hor+, up to W / (4/3 H). */
static double ui_applied(int hor, uint32_t w, uint32_t h) {
    double u = g_ui, fit = hor ? (double)w * 480.0 / 640.0 / (double)h : 1.0;
    return u > fit ? fit : u;
}
uint32_t gta2_ws_hud_size(uint32_t cam, uint32_t w) {
    int hor = cam_aspect(cam) != 0;
    uint32_t size = hor ? MEM32(cam + 0x6C) : w;
    if (g_ui == 1.0) return size;
    return (uint32_t)(size * ui_applied(hor, w, size) + 0.5);
}
/* The same scale for a w x h picture (the 3D view's radar): what
 * gta2_ws_hud_size applies, not the requested gta2_ui_scale_get(). */
double gta2_ui_scale_applied(uint32_t w, uint32_t h) { return ui_applied(aspect(w, h) != 0, w, h); }
/* The HUD is placed by the host: Hor+ applies, or --ui-scale is not 1. */
static int hud_moved(uint32_t cam) { return cam_aspect(cam) || g_ui != 1.0; }
uint32_t gta2_ws_hud_base(uint32_t cam) { return cam_aspect(cam) ? 480u : 640u; }

/* sub_00472110, the block renderer: a layer's x half-range times A (and V),
 * its y half-range times V. */
uint32_t gta2_ws_tiles_x(uint32_t half) {
    int32_t a = cam_aspect(RENDER_CAM);
    if (a) half = (uint32_t)fxmul((int32_t)half, a);
    return g_view != ONE ? (uint32_t)fxmul((int32_t)half, g_view) : half;
}
uint32_t gta2_ws_tiles_y(uint32_t half) { return g_view != ONE ? (uint32_t)fxmul((int32_t)half, g_view) : half; }

/* sub_0041E710, "on the virtual 640x480 screen": x from 320 - 320A to
 * 320 + 320A. Guest addresses of the bounds, or the original's operands. */
uint32_t gta2_ws_left_va(void) {
    int32_t a = cam_aspect(RENDER_CAM);
    if (!a || !g_consts) return 0x005E3DC8u;
    MEM32(g_consts) = (uint32_t)((320 << Q) - fxmul(320 << Q, a));
    return g_consts;
}
uint32_t gta2_ws_right_va(uint32_t original) {
    int32_t a = cam_aspect(RENDER_CAM);
    if (!a || !g_consts) return original;
    MEM32(g_consts + 4) = (uint32_t)((320 << Q) + fxmul(320 << Q, a));
    return g_consts + 4;
}

/* sub_004B92B0's screen-space sprites, culled at 640 x 480: the real size. */
uint32_t gta2_ws_screen_w(uint32_t original) { uint32_t c = RENDER_CAM; return cam_aspect(c) ? MEM32(c + 0x68) : original; }
uint32_t gta2_ws_screen_h(uint32_t original) { uint32_t c = RENDER_CAM; return cam_aspect(c) ? MEM32(c + 0x6C) : original; }

/* The HUD's primitives (sub_004C71B0 sprite, x at esp+0xC; sub_004C7280 and
 * sub_004BA2C0 text, x at esp+8) place x in a virtual 640-wide space times
 * the HUD scale s. On a wider screen the 640 * s span is moved by its caller
 * to the left, the centre or the right of the real width. */
static const struct { uint32_t ret; uint8_t anchor; } k_anchor[] = {   /* 0 left, 1 centre, 2 right */
    { 0x4C758F, 0 }, { 0x4C75C4, 0 }, { 0x4C75F9, 0 }, { 0x4C7650, 0 }, { 0x4C76B1, 0 },
    { 0x4C7757, 0 }, { 0x4C7791, 0 }, { 0x4C77D2, 0 }, { 0x4C7813, 0 }, { 0x4C787C, 0 },   /* weapon, ammo */
    { 0x4C9492, 0 }, { 0x4C94E2, 0 },                                                         /* pager */
    { 0x4C7BFB, 2 }, { 0x4C7C51, 2 }, { 0x4C7CA9, 2 },                                         /* hearts, lives */
    { 0x4C89F9, 2 },                                                                           /* right-aligned text */
    { 0x4C9AAC, 2 }, { 0x4C9B3B, 2 },                                                         /* right status icon */
    /* sub_004C9C20's icons ($, x...) take their x from the rolling counter
     * they belong to, anchored already (gta2_ws_counter): no second shift */
    { 0x4C9D16, 0 }, { 0x4C9E3D, 0 }, { 0x4C9F42, 0 }, { 0x4C9F8C, 0 }, { 0x4C9DA9, 0 }, { 0x4C9EBD, 0 },
    { 0x4C9BAB, 2 }, { 0x4C9C16, 2 },                                                         /* right group */
    { 0x4C7AEF, 1 },                                                                           /* wanted level */
    { 0x4C87B0, 1 }, { 0x4C8810, 1 }, { 0x4C8872, 1 },                                         /* centred lines */
    { 0x4C8A8E, 1 }, { 0x4C8BDE, 1 },                                                         /* message boxes */
    { 0x4C9557, 1 }, { 0x4C9590, 1 }, { 0x4C95FD, 1 }, { 0x4C9638, 1 }, { 0x4C967C, 1 },
    { 0x4C96E2, 1 }, { 0x4C9742, 1 },
    { 0x4C9901, 1 }, { 0x4C9944, 1 }, { 0x4C998F, 1 }, { 0x4C99D5, 1 }, { 0x4C9A36, 1 },
    { 0x4CA012, 1 }, { 0x4CA04C, 1 }, { 0x4CA085, 1 }, { 0x4CA0E2, 1 }, { 0x4CA1C8, 1 }, { 0x4CA41B, 1 },
    { 0x4C79B3, 1 },                                                                           /* name above a ped */
};
static uint32_t g_site;                              /* the call site of the primitive running */
void gta2_ws_site(uint32_t site) { g_site = site; }
void gta2_ws_hud(uint32_t x_off) {
    uint32_t site = g_site;
    g_site = 0;
    uint32_t cam = RENDER_CAM;
    if (!cam || !hud_moved(cam)) return;
    uint32_t ret = site + 5, at = g_esp + x_off;          /* call rel32: the return address the table names */
    int32_t sc = (int32_t)MEM32(cam + 0xA8);
    if (sc > 0 && g_ui != 1.0) {                          /* --ui-scale: y to the real height (y is next to x) */
        int32_t y = (int32_t)MEM32(at + 4);
        int32_t offy = fxdiv((int32_t)(MEM32(cam + 0x6C) << Q) - fxmul(480 << Q, sc), sc);   /* in virtual units */
        if (y >= (320 << Q)) MEM32(at + 4) = (uint32_t)(y + offy);
        else if (y >= (160 << Q)) MEM32(at + 4) = (uint32_t)(y + offy / 2);
    }
    int32_t x = (int32_t)MEM32(at), s = (int32_t)MEM32(cam + 0xA8);
    int anchor = -1;
    for (size_t i = 0; i < sizeof k_anchor / sizeof *k_anchor; i++) if (k_anchor[i].ret == ret) { anchor = k_anchor[i].anchor; break; }
    if (anchor < 0) {                                    /* counters, and anything not in the table: by where it sits */
        anchor = x >= (427 << Q) ? 2 : x >= (213 << Q) ? 1 : 0;
        static uint32_t seen[96];
        static int nseen, trace = -1;
        if (trace < 0) trace = getenv("GTA2_WS_HUDTRACE") != NULL;
        int known = 0;
        for (int i = 0; i < nseen; i++) known |= seen[i] == site;
        if (trace && !known && nseen < 96) {
            seen[nseen++] = site;
            fprintf(stderr, "[widescreen] HUD call %08X x %.2f anchored %s by position\n", site, x / (double)ONE,
                    anchor == 2 ? "right" : anchor ? "centre" : "left");
        }
    }
    if (!anchor || s <= 0) return;
    int32_t off = (int32_t)(MEM32(cam + 0x68) << Q) - fxmul(640 << Q, s);   /* real width less the scaled 640 */
    int32_t shift = fxdiv(off, s);                                            /* in virtual units */
    MEM32(at) = (uint32_t)(x + (anchor == 2 ? shift : shift / 2));
}

/* sub_0044B500, the rolling counters' draw (thiscall, x and y as virtual
 * ints at esp+4, esp+8): its four callers (0x004C9C94, 0x004C9DBB,
 * 0x004C9F01, 0x004C9F4F) are the HUD's right-hand group - money,
 * multiplier, lives - anchored right. */
void gta2_ws_counter(void) {
    uint32_t cam = RENDER_CAM;
    if (!cam || !hud_moved(cam)) return;
    int32_t a = cam_aspect(cam), s = (int32_t)MEM32(cam + 0xA8);
    if (g_ui == 1.0) {                                   /* Hor+ alone: as it always was */
        MEM32(g_esp + 4) += (uint32_t)((fxmul(640 << Q, a) - (640 << Q)) >> Q);
        return;
    }
    if (s <= 0) return;
    /* the real width in virtual units, less 640: with Hor+ alone, 640 A - 640 */
    MEM32(g_esp + 4) += (uint32_t)((fxdiv((int32_t)(MEM32(cam + 0x68) << Q), s) - (640 << Q)) >> Q);
}

/* sub_0046BB90 adds a block to a layer's list (thiscall: list, 2 args): it
 * stores the entry at index count before looking for a duplicate, with no
 * bound, and the list holds 1500 - at 1500 the store lands on the count
 * itself. A full list takes no more (the block is not drawn) instead. */
static uint32_t g_tile_peak, g_tile_refused;
int gta2_tile_full(void) {
    uint32_t n = MEM32(g_ecx + 0x2EFC);
    if (n > g_tile_peak) g_tile_peak = n;
    if (n < 1500) return 0;
    if (!g_tile_refused++) fprintf(stderr, "[widescreen] a layer's block list is full (1500): further blocks refused\n");
    return 1;
}
uint32_t gta2_tile_peak(void) { return g_tile_peak; }   /* read by the 3D view's report (gta2_view3d.m) */
void gta2_tile_report(void) {
    static uint32_t last;
    if (g_tile_peak != last) {
        fprintf(stderr, "[widescreen] block list peak %u of 1500, %u refused\n", g_tile_peak, g_tile_refused);
        last = g_tile_peak;
    }
}
