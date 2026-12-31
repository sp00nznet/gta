/*
 * gta1_present.m - GTA1's frames drawn on the GPU, with GTA2's presenter.
 *
 * GTA1 draws in software: each frame is in memory, 16-bit RGB565 in the city
 * and 8-bit through a palette in the front end. screen.c uploads it to an SDL
 * texture and scales that to the window. With an effect on (a picture preset,
 * FXAA, a LUT or the scaler), this hook takes the frame instead. It uploads it
 * to a Metal texture of its own (565 as B5G6R5, read back exactly as SDL
 * widens it; 8-bit through the palette, as screen.c converts it), optionally
 * resamples it to the size it is shown at, and draws it with
 * gta2_metal_present.m's shader into SDL's target. screen.c then scales,
 * letterboxes and draws the menu as before. With every effect off the hook
 * declines and screen.c's own path runs, untouched.
 *
 * SMAA and bloom take the world alone. main.c copies the city out of its page
 * just before the HUD is drawn over it (gta1_present_world_taken). When that
 * page is the frame shown, the city goes up beside the frame and is
 * anti-aliased and its bright parts taken. The frame is then composed again:
 * where it differs from the city (the HUD: score, arrow, pager) the frame's
 * own pixel, elsewhere the processed city. A frame with no city of its own
 * (the front end) gets the other effects only.
 *
 * The HUD can be drawn larger (gta1_present_hud, F10's HUD size): the game
 * draws it one pixel per pixel, so at 4K it is a quarter of what it was at
 * 640x480. Where the frame differs from the city is the HUD; those pixels are
 * grouped into elements by 8x8 cells (cells two apart across, one apart down,
 * are one element: a line of text is one). Each element is enlarged, in whole
 * pixels, from the edge it lies at (within 32 pixels: the score at the top
 * right, the pager and its messages at the bottom left, the zone's name at
 * the top), else from its own centre (the arrow by the player), and kept on
 * the screen: one too wide or too tall for the scale (a message as long as
 * the screen is wide) is enlarged as far as it fits. Under where it was, the
 * city as it was drawn before it. Smooth (gta1_present_hud_smooth, F10's HUD
 * filter) enlarges by Scale2x at 2, Scale3x at 3 and Scale2x twice at 4
 * instead of whole pixels, what is not the HUD's being one more colour.
 *
 * Gamma (gta1_present_gamma, F10's Gamma): GTA1 has none of its own, so the
 * display table the presenter draws through (GTA2's gamma ramp) is made from
 * 255 * (v / 255) ^ (1 / gamma), each channel of what screen.c would show.
 *
 * A texture is written by the CPU while SDL's command buffers may still read
 * an older one, so the frames go round a ring longer than the drawables SDL
 * keeps in flight (nextDrawable blocks past them), as GTA2's ring does.
 *
 * GTA1_PRESENT_GPU=1 takes the GPU path with no effect at all,
 * GTA1_PRESENT_CHECK=1 compares what it draws with screen.c's conversion of
 * the same frame, and GTA1_PRESENT_SHOTS=DIR writes what it draws (effects
 * included, before any resampling) as PPMs, every two seconds (and a menu
 * enlarged with its letters in HD as feNNN.ppm): all three are for tests. Built without ARC.
 */
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "win32hle.h"
#include "gta2_hle_extensions.h"
#include "gta2_metal_present.h"
#include "gta2_cube.h"
#include "gta1_present.h"
#include "gta1_text.h"

#define RING_MAX 8
static int g_on;                                     /* the presenter is up on SDL's Metal device */
static id<MTLDevice> g_dev;
static id<MTLCommandQueue> g_q;
static id<MTLTexture> g_ring[RING_MAX];
static int g_ring_n = 5, g_cur = -1;                 /* the entry holding the frame being shown */
static unsigned g_cur_seq;
static int g_cur_w, g_cur_h, g_cur_bpp;
static uint32_t *g_conv;                             /* an 8-bit frame through its palette */
static size_t g_conv_n;
static id<MTLTexture> g_draw;                        /* what the next gpu_hook draws: the entry, or its resampling */
static int g_draw_w, g_draw_h;
static uint32_t g_draw_bits[3];
static int g_scaled_for_cur = -1, g_scaled_w, g_scaled_h;   /* the entry and size its resampling is of */
static id<MTLTexture> g_ent[RING_MAX];               /* what each entry shows: the frame, or it composed again */
static uint32_t g_ent_bits[RING_MAX][3];
/* The world before the HUD (main.c): the city's pixels and the page it was drawn in. */
static const uint16_t *g_world_px;
static const void *g_world_page;
static int g_world_w, g_world_h, g_world_new;
static id<MTLTexture> g_wsrc[RING_MAX], g_wt[RING_MAX], g_comp[RING_MAX];   /* city 565, city widened (processed), composed */
static id<MTLRenderPipelineState> g_pipe_widen, g_pipe_compose, g_pipe_hud, g_pipe_fe, g_pipe_femix, g_pipe_copy;
/* The front end with HD text: the frame without the game's letters (fesrc),
 * that with the picture's effects at its own size (fefx), enlarged with the
 * letters drawn anew (g_fe_raw), the same with the effects (g_fe_lit), and
 * what is shown (fe): fefx enlarged, g_fe_lit where a letter is. */
#define FE_MAX 6                                     /* at most 3840x2880 */
static id<MTLTexture> g_fesrc[RING_MAX], g_fefx, g_fe_raw, g_fe_lit, g_fe[RING_MAX];
static uint64_t g_fe_checked, g_fe_check_bad, g_fe_check_px;
static int g_fe_n[RING_MAX];                         /* the entry's letters to draw anew, 0 none */
static int g_fe_for = -1, g_fe_W, g_fe_H;            /* the entry and size its g_fe holds */
static uint16_t *g_fe_px;
static size_t g_fe_px_n;
static uint64_t g_fe_frames, g_fe_made;
static int g_fe_held;                                /* front-end textures made since the city last ran */
static uint32_t g_fe_shot_last;
/* The HUD enlarged: 1 (as drawn), 2..4, or 0 for the size it had at 640x480. */
#define HUD_CELL 8
#define HUD_MAX 64
#define HUD_NEAR 32
typedef struct { int32_t a2x, a2y, dx, dy, x0, y0, x1, y1, s, pad[3]; } hud_rect_t;   /* twice the anchor, shift, the element (inclusive), scale */
static int g_hud = 1, g_hud_smooth;                  /* g_hud_smooth: Scale2x / Scale3x instead of whole pixels */
static float g_gamma = 1;
static uint8_t g_dtab[3][256];                       /* the display table: identity, or the gamma's */
static int g_dtab_made;
static void dtab(void) {
    for (int v = 0; v < 256; v++) {
        long q = g_gamma == 1 ? v : lrintf(255.0f * powf((float)v / 255.0f, 1.0f / g_gamma));
        g_dtab[0][v] = g_dtab[1][v] = g_dtab[2][v] = (uint8_t)(q < 0 ? 0 : q > 255 ? 255 : q);
    }
    g_dtab_made = 1;
}
static uint16_t *g_hud_lab;                          /* per cell: its element + 1, 0xFFFF past HUD_MAX, 0 none */
static uint16_t *g_hud_box;                          /* per cell: the bounds of its pixels, x0 y0 x1 y1 */
static int32_t *g_hud_stack;
static size_t g_hud_cells;
static id<MTLTexture> g_hud_tex;
static uint64_t g_hud_frames, g_hud_elems, g_hud_over;
static float g_bloom_set = -1;
/* 60/120 FPS (gta1_fps.c): frames drawn into the drawing page, shown from there. */
static int g_need;
static const uint8_t *g_ov_px;
static int g_ov_pitch;
static unsigned g_ov_seq;
static uint64_t g_split, g_unsplit;

static int g_preset, g_aa, g_scaler, g_lut, g_force, g_check, g_force_split;
static const char *g_shots;
static uint64_t g_uploads, g_drawn, g_scaled, g_check_frames, g_check_bad;
static uint32_t g_check_last;

static const struct { const char *name; float fx[5], bloom[2]; } k_presets[] = {
    { "classic",    { 0, 0, 0, 0, 0 }, { 0, 0 } },                          /* the original picture, exactly */
    { "enhanced",   { 0.35f, 0.04f, 0, 0.15f, 0 }, { 0, 0 } },              /* GTA2's: a light sharpen, contrast, vibrance */
    { "remastered", { 0.5f, 0.08f, 0.05f, 0.25f, 0.2f }, { 0.5f, 0.75f } }, /* GTA2's, bloom on the world alone */
};
static const char *const k_scalers[] = { "off", "lanczos", "metalfx" };
int gta1_present_preset_of(const char *name) {
    for (int i = 0; name && i < 3; i++) if (!strcasecmp(name, k_presets[i].name)) return i;
    return -1;
}
int gta1_present_scaler_of(const char *name) {
    for (int i = 0; name && i < 3; i++) if (!strcasecmp(name, k_scalers[i])) return i;
    return -1;
}

static void apply(void);
static float bloom_now(void) { return g_bloom_set >= 0 ? g_bloom_set : k_presets[g_preset].bloom[0]; }
static int wanted(void) { return g_force || g_need || g_preset > 0 || g_aa || g_scaler || g_lut || bloom_now() > 0 || g_hud != 1 || g_gamma != 1 || gta1_text_on(); }
int gta1_present_on(void) { return g_on; }
void gta1_present_need(int on) { g_need = on != 0; }
void gta1_present_override(const uint8_t *px, int pitch) { g_ov_px = px, g_ov_pitch = pitch; }
/* The world alone wanted: SMAA, bloom or the HUD enlarged (or GTA1_PRESENT_SPLIT, for tests). */
static int world_effects(void) { return g_on && g_pipe_compose && (g_aa == 2 || bloom_now() > 0 || g_hud != 1 || gta1_text_on() || g_force_split); }
/* The HUD's scale in a frame h high: auto is the 640x480 frame's, in whole pixels. */
static int hud_scale(int h) {
    if (g_hud) return g_hud;
    int s = (h + 120) / 480;
    return s < 1 ? 1 : s > 8 ? 8 : s;
}
void gta1_present_gamma(float gamma) {
    g_gamma = gamma >= 0.5f && gamma <= 3.0f ? gamma : 1;
    dtab();
    apply();
}
void gta1_present_hud_smooth(int on) {
    g_hud_smooth = on != 0;
    apply();
}
void gta1_present_hud(int scale) {
    g_hud = scale >= 0 && scale <= 4 ? scale : 1;
    apply();
}
int gta1_present_world_wanted(void) { return world_effects(); }
void gta1_present_world_taken(const uint16_t *px, int w, int h, const void *page) {
    g_world_px = px, g_world_w = w, g_world_h = h, g_world_page = page, g_world_new = 1;
}

static void apply(void) {
    float fx[6] = { 0 };
    memcpy(fx, k_presets[g_preset].fx, sizeof k_presets[g_preset].fx);
    fx[5] = g_aa == 1 ? 1.0f : 0.0f;
    gta2_metal_present_picture(fx);
    if (g_on && gta2_metal_present_smaa(g_aa == 2) != (g_aa == 2)) {
        fprintf(stderr, "[present] SMAA could not be made: anti-aliasing off\n");
        g_aa = 0;
    }
    gta2_metal_present_bloom(bloom_now(), k_presets[2].bloom[1]);
    if (g_on) gta2_metal_present_scaler(g_scaler);
    g_scaled_for_cur = -1, g_fe_for = -1;
    hle_screen_filter_refresh();                         /* shown again with it */
}
void gta1_present_preset(int preset) {
    if (preset < 0 || preset > 2) return;
    g_preset = preset;
    apply();
}
void gta1_present_aa(int mode) {
    g_aa = mode >= 0 && mode <= 2 ? mode : 0;
    apply();
}
void gta1_present_bloom(float strength) {
    g_bloom_set = strength < 0 ? -1 : strength > 2 ? 2 : strength;
    apply();
}
int gta1_present_scaler(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    g_scaler = mode;
    if (!g_on) return mode;                              /* applied when the presenter starts */
    g_scaler = gta2_metal_present_scaler(mode);
    apply();
    return g_scaler;
}
int gta1_present_lut(const char *path, float strength) {
    float *rgb = NULL;
    int n = 0;
    const char *why = NULL;
    if (!path || !*path) { gta2_metal_present_lut(NULL, 0, 0); g_lut = 0; apply(); return 0; }
    if (gta2_cube_read(path, &rgb, &n, &why) != 0) { fprintf(stderr, "[present] LUT %s refused: %s\n", path, why); return -1; }
    if (gta2_metal_present_lut(rgb, n, strength < 0 ? 0 : strength > 1 ? 1 : strength) != 0) why = "the GPU texture";
    free(rgb);
    if (why) { fprintf(stderr, "[present] LUT %s refused: %s\n", path, why); return -1; }
    g_lut = 1;
    apply();
    fprintf(stderr, "[present] LUT %s: %d^3 at strength %.2f\n", path, n, strength);
    return 0;
}

static void fall_back(const char *why) {
    if (!g_on) return;
    g_on = 0;
    hle_screen_gpu_hook = NULL, hle_screen_gpu_size_hook = NULL;
    fprintf(stderr, "[present] effects off, frames through screen.c again: %s\n", why);
}

/* The frame into ring entry e: 0, or -1. */
static int upload(int e, const uint8_t *px, int w, int h, int pitch, int bpp, const uint32_t *pal) {
    MTLPixelFormat f = bpp == 16 ? MTLPixelFormatB5G6R5Unorm : MTLPixelFormatBGRA8Unorm;
    id<MTLTexture> t = g_ring[e];
    if (!t || (int)t.width != w || (int)t.height != h || t.pixelFormat != f) {
        [t release];
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:(NSUInteger)w
                                                                                    height:(NSUInteger)h mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
        t = g_ring[e] = [g_dev newTextureWithDescriptor:d];
        if (!t) return -1;
    }
    MTLRegion r = MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h);
    if (bpp == 16) {
        [t replaceRegion:r mipmapLevel:0 withBytes:px bytesPerRow:(NSUInteger)pitch];
    } else {                                             /* screen.c's conversion: PALETTEENTRY r, g, b */
        size_t n = (size_t)w * (size_t)h;
        if (g_conv_n < n) {
            uint32_t *c = realloc(g_conv, n * 4);
            if (!c) return -1;
            g_conv = c, g_conv_n = n;
        }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t v = pal ? pal[px[(size_t)y * pitch + x]] : 0;
                g_conv[(size_t)y * w + x] = 0xFF000000u | (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
            }
        [t replaceRegion:r mipmapLevel:0 withBytes:g_conv bytesPerRow:(NSUInteger)w * 4];
    }
    g_uploads++;
    return 0;
}

/* The world's two passes: the city's 565 widened to 8 bits as SDL widens it,
 * and the frame composed again (the HUD where it differs from the city). */
static const char *k_g1_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VO { float4 pos [[position]]; };\n"
"vertex VO g1_vs(uint vid [[vertex_id]]) {\n"
"    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));\n"
"    VO o; o.pos = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1); return o;\n"
"}\n"
"static uint3 q565(float3 c) { return uint3(clamp(c, 0.0f, 1.0f) * float3(31, 63, 31) + 0.5f); }\n"
"static float3 wide(uint3 q) {\n"
"    return float3(float(q.x << 3 | q.x >> 2), float(q.y << 2 | q.y >> 4), float(q.z << 3 | q.z >> 2)) / 255.0f;\n"
"}\n"
"fragment float4 g1_widen(VO in [[stage_in]], texture2d<float, access::read> w [[texture(0)]]) {\n"
"    return float4(wide(q565(w.read(uint2(in.pos.xy)).rgb)), 1);\n"
"}\n"
"fragment float4 g1_compose(VO in [[stage_in]], texture2d<float, access::read> f [[texture(0)]],\n"
"                           texture2d<float, access::read> w [[texture(1)]], texture2d<float, access::read> a [[texture(2)]]) {\n"
"    uint2 p = uint2(in.pos.xy);\n"
"    uint3 fq = q565(f.read(p).rgb), wq = q565(w.read(p).rgb);\n"
"    if (any(fq != wq)) return float4(wide(fq), 1);          /* the HUD: the frame's own pixel */\n"
"    return float4(a.read(p).rgb, 1);\n"
"}\n"
/* The same with the HUD enlarged: each element's pixel at p is the one
 * (p - shift - anchor) / scale + anchor of the frame, if that is the
 * element's and differs from the city; the HUD past HUD_MAX elements as drawn. */
"struct HudR { int4 g; int4 r; int4 s; };\n"   /* twice the anchor, shift; the element; scale */
"#define NONE 0x10000u\n"
"static uint hpx(texture2d<float, access::read> f, texture2d<float, access::read> w, int2 q) {\n"
"    if (any(q < 0) || q.x >= int(f.get_width()) || q.y >= int(f.get_height())) return NONE;\n"
"    uint3 fq = q565(f.read(uint2(q)).rgb);\n"
"    if (all(fq == q565(w.read(uint2(q)).rgb))) return NONE;\n"   /* not the HUD's */
"    return fq.x << 11 | fq.y << 5 | fq.z;\n"
"}\n"
/* Scale2x (EPX) and Scale3x (AdvanceMAME): the HUD's pixels, what is not the
 * HUD's being one more colour, so its letters' diagonals are filled in. */
"static uint scale2(texture2d<float, access::read> f, texture2d<float, access::read> w, int2 q, int2 k) {\n"
"    uint P = hpx(f, w, q), A = hpx(f, w, q + int2(0, -1)), B = hpx(f, w, q + int2(1, 0));\n"
"    uint C = hpx(f, w, q + int2(-1, 0)), D = hpx(f, w, q + int2(0, 1));\n"
"    if (k.x == 0 && k.y == 0) return C == A && C != D && A != B ? A : P;\n"
"    if (k.x == 1 && k.y == 0) return A == B && A != C && B != D ? B : P;\n"
"    if (k.x == 0) return D == C && D != B && C != A ? C : P;\n"
"    return B == D && B != A && D != C ? D : P;\n"
"}\n"
"static uint scale3(texture2d<float, access::read> f, texture2d<float, access::read> w, int2 q, int2 k) {\n"
"    uint A = hpx(f, w, q + int2(-1, -1)), B = hpx(f, w, q + int2(0, -1)), C = hpx(f, w, q + int2(1, -1));\n"
"    uint D = hpx(f, w, q + int2(-1, 0)), E = hpx(f, w, q), F = hpx(f, w, q + int2(1, 0));\n"
"    uint G = hpx(f, w, q + int2(-1, 1)), H = hpx(f, w, q + int2(0, 1)), I = hpx(f, w, q + int2(1, 1));\n"
"    if (B == H || D == F) return E;\n"
"    switch (k.y * 3 + k.x) {\n"
"    case 0: return D == B ? D : E;\n"
"    case 1: return (D == B && E != C) || (B == F && E != A) ? B : E;\n"
"    case 2: return B == F ? F : E;\n"
"    case 3: return (D == B && E != G) || (D == H && E != A) ? D : E;\n"
"    case 5: return (B == F && E != I) || (H == F && E != C) ? F : E;\n"
"    case 6: return D == H ? D : E;\n"
"    case 7: return (D == H && E != I) || (H == F && E != G) ? H : E;\n"
"    case 8: return H == F ? F : E;\n"
"    default: return E;\n"
"    }\n"
"}\n"
/* Scale4x: Scale2x of Scale2x; a pixel of the doubled HUD is s2(L). */
"static uint s2(texture2d<float, access::read> f, texture2d<float, access::read> w, int2 L) { return scale2(f, w, L >> 1, L & 1); }\n"
"static uint scale4(texture2d<float, access::read> f, texture2d<float, access::read> w, int2 q, int2 k) {\n"
"    int2 L = q * 2 + k / 2, m = k & 1;\n"
"    uint P = s2(f, w, L), A = s2(f, w, L + int2(0, -1)), B = s2(f, w, L + int2(1, 0));\n"
"    uint C = s2(f, w, L + int2(-1, 0)), D = s2(f, w, L + int2(0, 1));\n"
"    if (m.x == 0 && m.y == 0) return C == A && C != D && A != B ? A : P;\n"
"    if (m.x == 1 && m.y == 0) return A == B && A != C && B != D ? B : P;\n"
"    if (m.x == 0) return D == C && D != B && C != A ? C : P;\n"
"    return B == D && B != A && D != C ? D : P;\n"
"}\n"
"static float4 c565(uint v) { return float4(wide(uint3(v >> 11, (v >> 5) & 63u, v & 31u)), 1); }\n"
/* The front end enlarged as screen.c would show it: whole pixels (sharp, crt,
 * nearest, integer: an integer scale, as their prescale) or bilinear on the
 * widened pixels (smooth), sc being the frame's size over the target's. */
"struct FeP { float2 sc; uint lin; uint pad; };\n"
"static float3 fpx(texture2d<float, access::read> f, int2 q) {\n"
"    q = clamp(q, int2(0), int2(f.get_width(), f.get_height()) - 1);\n"
"    return wide(q565(f.read(uint2(q)).rgb));\n"
"}\n"
"fragment float4 g1_fe(VO in [[stage_in]], texture2d<float, access::read> f [[texture(0)]], constant FeP &p [[buffer(0)]]) {\n"
"    if (p.lin == 0) return float4(fpx(f, int2(floor(in.pos.xy * p.sc))), 1);\n"
"    float2 s = in.pos.xy * p.sc - 0.5f, i0 = floor(s), t = s - i0;\n"
"    int2 a = int2(i0);\n"
"    float3 c = mix(mix(fpx(f, a), fpx(f, a + int2(1, 0)), t.x), mix(fpx(f, a + int2(0, 1)), fpx(f, a + int2(1, 1)), t.x), t.y);\n"
"    return float4(c, 1);\n"
"}\n"
/* What is shown: the frame with its effects (x) enlarged the same way, but
 * where a letter was drawn (raw is not the frame f enlarged): lit's pixel. */
"static float3 xpx(texture2d<float, access::read> x, int2 q) {\n"
"    return x.read(uint2(clamp(q, int2(0), int2(x.get_width(), x.get_height()) - 1))).rgb;\n"
"}\n"
"fragment float4 g1_femix(VO in [[stage_in]], texture2d<float, access::read> f [[texture(0)]],\n"
"                         texture2d<float, access::read> x [[texture(1)]], texture2d<float, access::read> raw [[texture(2)]],\n"
"                         texture2d<float, access::read> lit [[texture(3)]], constant FeP &p [[buffer(0)]]) {\n"
"    uint2 q = uint2(in.pos.xy);\n"
"    float3 was, b;\n"
"    if (p.lin == 0) {\n"
"        int2 i = int2(floor(in.pos.xy * p.sc));\n"
"        was = fpx(f, i), b = xpx(x, i);\n"
"    } else {\n"
"        float2 s = in.pos.xy * p.sc - 0.5f, i0 = floor(s), t = s - i0;\n"
"        int2 a = int2(i0);\n"
"        was = mix(mix(fpx(f, a), fpx(f, a + int2(1, 0)), t.x), mix(fpx(f, a + int2(0, 1)), fpx(f, a + int2(1, 1)), t.x), t.y);\n"
"        b = mix(mix(xpx(x, a), xpx(x, a + int2(1, 0)), t.x), mix(xpx(x, a + int2(0, 1)), xpx(x, a + int2(1, 1)), t.x), t.y);\n"
"    }\n"
"    bool letter = any(abs(raw.read(q).rgb - was) > 1.0f / 255.0f);\n"
"    return float4(letter ? lit.read(q).rgb : b, 1);\n"
"}\n"
"fragment float4 g1_copy(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]]) {\n"
"    return float4(t.read(uint2(in.pos.xy)).rgb, 1);\n"
"}\n"
"fragment float4 g1_hud(VO in [[stage_in]], texture2d<float, access::read> f [[texture(0)]],\n"
"                       texture2d<float, access::read> w [[texture(1)]], texture2d<float, access::read> a [[texture(2)]],\n"
"                       texture2d<ushort, access::read> lab [[texture(3)]],\n"
"                       constant HudR *rs [[buffer(0)]], constant uint2 &ns [[buffer(1)]]) {\n"
"    uint2 p = uint2(in.pos.xy);\n"
"    for (uint i = 0; i < ns.x; i++) {\n"
"        int s = rs[i].s.x;\n"
/* the source pixel q and the part k of it: (2a(s-1) + 2(p - shift) + 1) / 2s, exactly */
"        int2 num = rs[i].g.xy * (s - 1) + 2 * (int2(p) - rs[i].g.zw) + 1;\n"
"        if (any(num < 0)) continue;\n"
"        int2 q = num / (2 * s), k = (num % (2 * s)) / 2;\n"
"        if (any(q < rs[i].r.xy) || any(q > rs[i].r.zw)) continue;\n"
"        uint own = uint(lab.read(uint2(q) / 8u).r);\n"
"        if (ns.y == 0 || s < 2 || s > 4) {\n"                      /* whole pixels */
"            if (own != i + 1) continue;\n"
"            uint v = hpx(f, w, q);\n"
"            if (v != NONE) return c565(v);\n"
"            continue;\n"
"        }\n"
"        if (own != i + 1 && hpx(f, w, q) != NONE) continue;\n"    /* another element's pixel */
"        uint v = s == 2 ? scale2(f, w, q, k) : s == 3 ? scale3(f, w, q, k) : scale4(f, w, q, k);\n"
"        if (v != NONE) return c565(v);\n"
"    }\n"
"    uint3 fq = q565(f.read(p).rgb);\n"
"    if (lab.read(p / 8u).r == 0xFFFF && any(fq != q565(w.read(p).rgb))) return float4(wide(fq), 1);\n"
"    return float4(a.read(p).rgb, 1);\n"
"}\n";
static int make_pipes(void) {
    NSError *err = nil;
    id<MTLLibrary> lib = [g_dev newLibraryWithSource:[NSString stringWithUTF8String:k_g1_src] options:nil error:&err];
    if (!lib) { fprintf(stderr, "[present] GTA1's world passes: %s\n", err ? err.localizedDescription.UTF8String : "?"); return -1; }
    id<MTLFunction> vs = [lib newFunctionWithName:@"g1_vs"];
    id<MTLRenderPipelineState> *out[6] = { &g_pipe_widen, &g_pipe_compose, &g_pipe_hud, &g_pipe_fe, &g_pipe_femix, &g_pipe_copy };
    NSString *names[6] = { @"g1_widen", @"g1_compose", @"g1_hud", @"g1_fe", @"g1_femix", @"g1_copy" };
    for (int i = 0; i < 6; i++) {
        id<MTLFunction> fs = [lib newFunctionWithName:names[i]];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = vs, d.fragmentFunction = fs, d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        *out[i] = fs ? [g_dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        [d release], [fs release];
    }
    [vs release], [lib release];
    if (!g_pipe_fe || !g_pipe_femix || !g_pipe_copy) fprintf(stderr, "[present] the front end's HD text: not available\n");
    return g_pipe_widen && g_pipe_compose && g_pipe_hud ? 0 : -1;
}
static id<MTLTexture> tex_of(id<MTLTexture> t, MTLPixelFormat f, int w, int h, MTLTextureUsage u, MTLStorageMode m) {
    if (t && (int)t.width == w && (int)t.height == h && t.pixelFormat == f) return t;
    [t release];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:(NSUInteger)w
                                                                                height:(NSUInteger)h mipmapped:NO];
    d.usage = u, d.storageMode = m;
    return [g_dev newTextureWithDescriptor:d];
}
static void pass(id<MTLCommandBuffer> c, id<MTLTexture> out, id<MTLRenderPipelineState> p,
                 id<MTLTexture> t0, id<MTLTexture> t1, id<MTLTexture> t2) {
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = out;
    pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    [e setRenderPipelineState:p];
    [e setFragmentTexture:t0 atIndex:0];
    if (t1) [e setFragmentTexture:t1 atIndex:1];
    if (t2) [e setFragmentTexture:t2 atIndex:2];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}
/* The HUD's elements: where the frame (px) differs from the city, by cells.
 * Fills g_hud_lab (cw x ch) and out; returns the number of elements, or -1. */
static int hud_layout(const uint8_t *px, int pitch, int w, int h, int s, hud_rect_t *out) {
    int cw = (w + HUD_CELL - 1) / HUD_CELL, ch = (h + HUD_CELL - 1) / HUD_CELL;
    size_t nc = (size_t)cw * ch;
    if (g_hud_cells < nc) {
        uint16_t *l = realloc(g_hud_lab, nc * 2), *b = l ? realloc(g_hud_box, nc * 8) : NULL;
        if (l) g_hud_lab = l;
        if (b) g_hud_box = b;
        int32_t *st = b ? realloc(g_hud_stack, nc * 4) : NULL;
        if (!st) return -1;
        g_hud_stack = st, g_hud_cells = nc;
    }
    memset(g_hud_lab, 0, nc * 2);
    for (int y = 0; y < h; y++) {
        const uint16_t *f = (const uint16_t *)(px + (size_t)y * pitch), *c = g_world_px + (size_t)y * w;
        if (!memcmp(f, c, (size_t)w * 2)) continue;
        for (int x = 0; x < w; x++) {
            if (f[x] == c[x]) continue;
            size_t k = (size_t)(y / HUD_CELL) * cw + x / HUD_CELL;
            uint16_t *b = g_hud_box + 4 * k;
            if (!g_hud_lab[k]) g_hud_lab[k] = 1, b[0] = b[2] = (uint16_t)x, b[1] = b[3] = (uint16_t)y;
            else {
                if (x < b[0]) b[0] = (uint16_t)x;
                if (x > b[2]) b[2] = (uint16_t)x;
                b[3] = (uint16_t)y;
            }
        }
    }
    /* marked cells are 1; elements are numbered from 2 while found, then made id + 1 */
    int n = 0;
    for (size_t k0 = 0; k0 < nc; k0++) {
        if (g_hud_lab[k0] != 1) continue;
        uint16_t id = n < HUD_MAX ? (uint16_t)(0x8000 | n) : 0xFFFF;
        int top = 0, x0 = w, y0 = h, x1 = -1, y1 = -1;
        g_hud_lab[k0] = id, g_hud_stack[top++] = (int32_t)k0;
        while (top) {
            int32_t k = g_hud_stack[--top];
            const uint16_t *b = g_hud_box + 4 * k;
            if (b[0] < x0) x0 = b[0];
            if (b[1] < y0) y0 = b[1];
            if (b[2] > x1) x1 = b[2];
            if (b[3] > y1) y1 = b[3];
            int cx = k % cw, cy = k / cw;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -2; dx <= 2; dx++) {
                    int nx = cx + dx, ny = cy + dy;
                    if (nx < 0 || ny < 0 || nx >= cw || ny >= ch) continue;
                    size_t m = (size_t)ny * cw + nx;
                    if (g_hud_lab[m] == 1) g_hud_lab[m] = id, g_hud_stack[top++] = (int32_t)m;
                }
        }
        if (n < HUD_MAX) {
            hud_rect_t *r = &out[n];
            int fit = s, fw = w / (x1 - x0 + 1), fh = h / (y1 - y0 + 1);
            if (fw < fit) fit = fw;
            if (fh < fit) fit = fh;
            float s = fit < 1 ? 1 : (float)fit;          /* this element's */
            float ax = x0 <= HUD_NEAR && x1 < w - 1 - HUD_NEAR ? 0 : x1 >= w - 1 - HUD_NEAR && x0 > HUD_NEAR ? (float)w : (x0 + x1 + 1) * 0.5f;
            float ay = y0 <= HUD_NEAR && y1 < h - 1 - HUD_NEAR ? 0 : y1 >= h - 1 - HUD_NEAR && y0 > HUD_NEAR ? (float)h : (y0 + y1 + 1) * 0.5f;
            float sx0 = ax + s * (x0 - ax), sx1 = ax + s * (x1 + 1 - ax), sy0 = ay + s * (y0 - ay), sy1 = ay + s * (y1 + 1 - ay);
            float dx = sx0 < 0 || sx1 - sx0 > w ? -sx0 : sx1 > w ? w - sx1 : 0;   /* kept on the screen */
            float dy = sy0 < 0 || sy1 - sy0 > h ? -sy0 : sy1 > h ? h - sy1 : 0;
            *r = (hud_rect_t){ (int32_t)lrintf(2 * ax), (int32_t)lrintf(2 * ay), (int32_t)floorf(dx), (int32_t)floorf(dy),
                               x0, y0, x1, y1, (int32_t)s, { 0, 0, 0 } };
        }
        n++;
    }
    for (size_t k = 0; k < nc; k++)
        if (g_hud_lab[k] & 0x8000 && g_hud_lab[k] != 0xFFFF) g_hud_lab[k] = (uint16_t)((g_hud_lab[k] & 0x7FFF) + 1);
    if (n > HUD_MAX) g_hud_over++;
    return n < HUD_MAX ? n : HUD_MAX;
}

/* Entry e's frame composed again from the city main.c kept: SMAA and bloom
 * on the city, the HUD as drawn (or enlarged). 0, or -1 (the frame is shown as it is). */
static int split(int e, int w, int h, const uint8_t *px, int pitch) {
    MTLTextureUsage rt = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    g_wsrc[e] = tex_of(g_wsrc[e], MTLPixelFormatB5G6R5Unorm, w, h, MTLTextureUsageShaderRead, MTLStorageModeShared);
    g_wt[e] = tex_of(g_wt[e], MTLPixelFormatBGRA8Unorm, w, h, rt, MTLStorageModePrivate);
    g_comp[e] = tex_of(g_comp[e], MTLPixelFormatBGRA8Unorm, w, h, rt, MTLStorageModePrivate);
    if (!g_wsrc[e] || !g_wt[e] || !g_comp[e]) return -1;
    [g_wsrc[e] replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0
                   withBytes:g_world_px bytesPerRow:(NSUInteger)w * 2];
    static int told_aa, told_bl;
    uint32_t b8[4] = { 8, 8, 8, 0 };
    id<MTLCommandBuffer> c = [g_q commandBuffer];
    pass(c, g_wt[e], g_pipe_widen, g_wsrc[e], nil, nil);
    if (gta2_metal_present_aa_world(c, g_wt[e]) != 0 && !told_aa)
        told_aa = 1, fprintf(stderr, "[present] SMAA: the world could not be anti-aliased; shown without it\n");
    if (gta2_metal_present_bloom_world(c, g_wt[e], b8) != 0 && !told_bl)
        told_bl = 1, fprintf(stderr, "[present] bloom: the world's bright parts could not be made; shown without it\n");
    int s = hud_scale(h), n = 0;
    hud_rect_t rects[HUD_MAX];
    if (s > 1 && (n = hud_layout(px, pitch, w, h, s, rects)) < 0) s = 1, n = 0;
    /* HD text: the HUD without its letters, which are drawn anew below */
    int nt = gta1_text_count(px, w, h);
    if (nt) gta1_text_unpaint(g_ring[e]);
    if (s > 1) {
        int cw = (w + HUD_CELL - 1) / HUD_CELL, ch = (h + HUD_CELL - 1) / HUD_CELL;
        g_hud_tex = tex_of(g_hud_tex, MTLPixelFormatR16Uint, cw, ch, MTLTextureUsageShaderRead, MTLStorageModeShared);
        if (!g_hud_tex) s = 1;
        else [g_hud_tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)cw, (NSUInteger)ch) mipmapLevel:0
                            withBytes:g_hud_lab bytesPerRow:(NSUInteger)cw * 2];
    }
    if (s > 1) {
        MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
        pd.colorAttachments[0].texture = g_comp[e];
        pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pd.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> en = [c renderCommandEncoderWithDescriptor:pd];
        uint32_t ns[2] = { (uint32_t)n, (uint32_t)g_hud_smooth };
        hud_rect_t one;                                  /* setFragmentBytes wants some bytes */
        [en setRenderPipelineState:g_pipe_hud];
        [en setFragmentTexture:g_ring[e] atIndex:0];
        [en setFragmentTexture:g_wsrc[e] atIndex:1];
        [en setFragmentTexture:g_wt[e] atIndex:2];
        [en setFragmentTexture:g_hud_tex atIndex:3];
        [en setFragmentBytes:n ? (const void *)rects : (const void *)&one length:sizeof(hud_rect_t) * (n ? (size_t)n : 1) atIndex:0];
        [en setFragmentBytes:ns length:sizeof ns atIndex:1];
        [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [en endEncoding];
        g_hud_frames++, g_hud_elems += (uint64_t)n;
    } else pass(c, g_comp[e], g_pipe_compose, g_ring[e], g_wsrc[e], g_wt[e]);
    if (nt) {                                            /* each letter where its element went */
        static float *out;
        static int out_n;
        if (out_n < nt) { float *o = realloc(out, (size_t)nt * 4 * sizeof *o); if (o) out = o, out_n = nt; }
        if (out_n >= nt) {
            int cw = (w + HUD_CELL - 1) / HUD_CELL;
            for (int i = 0; i < nt; i++) {
                int x, y, gw, gh, cl, cr, el = -1;
                gta1_text_cell(i, &x, &y, &gw, &gh, &cl, &cr);
                for (int yy = y; s > 1 && el < 0 && yy < y + gh; yy += HUD_CELL)   /* the element it is in */
                    for (int xx = x + cl; el < 0 && xx < x + gw - cr; xx += HUD_CELL) {
                        if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                        uint16_t l = g_hud_lab[(size_t)(yy / HUD_CELL) * cw + xx / HUD_CELL];
                        if (l >= 1 && l <= n) el = l - 1;
                    }
                float k = 1, ox = 0, oy = 0;
                if (el >= 0) {
                    const hud_rect_t *r = &rects[el];
                    k = (float)r->s, ox = r->dx - r->a2x * (k - 1) / 2, oy = r->dy - r->a2y * (k - 1) / 2;
                }
                out[4 * i] = ox + k * x, out[4 * i + 1] = oy + k * y;
                out[4 * i + 2] = ox + k * (x + gw), out[4 * i + 3] = oy + k * (y + gh);
            }
            static int told;
            if (gta1_text_draw(c, g_comp[e], out) != 0 && !told) told = 1, fprintf(stderr, "[present] HD text could not be drawn\n");
        }
    }
    if (gta2_metal_present_bloom_frame(c, g_comp[e], e, b8) != 0 && !told_bl)
        told_bl = 1, fprintf(stderr, "[present] bloom: a frame's levels could not be made; shown without it\n");
    [c commit];
    [c waitUntilCompleted];                              /* ready before SDL's queue reads it */
    return c.status == MTLCommandBufferStatusCompleted ? 0 : -1;
}

/* GTA1_PRESENT_CHECK: the frame as this path draws it, read back, against
 * screen.c's conversion of the same pixels (565 widened by bit replication,
 * 8-bit through the palette). Only meaningful with no effect on. */
static void check(id<MTLTexture> t, const uint32_t bits[3], const uint8_t *px, int w, int h, int pitch, int bpp,
                  const uint32_t *pal) {
    if (!g_dtab_made) dtab();
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> o = [[g_dev newTextureWithDescriptor:d] autorelease];
    uint32_t *got = malloc((size_t)w * h * 4);
    if (!o || !got) { free(got); return; }
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = o;
    pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> c = [g_q commandBuffer];
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    int ok = gta2_metal_present_encode(e, t, w, h, bits, (const uint8_t (*)[256])g_dtab) == 0;
    [e endEncoding];
    [c commit];
    [c waitUntilCompleted];
    if (!ok) { free(got); return; }
    [o getBytes:got bytesPerRow:(NSUInteger)w * 4 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0];
    uint64_t bad = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t want;
            if (bpp == 16) {
                uint16_t v = *(const uint16_t *)(px + (size_t)y * pitch + (size_t)x * 2);
                uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31;
                want = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2);
            } else {
                uint32_t v = pal ? pal[px[(size_t)y * pitch + x]] : 0;
                want = (v & 0xFF) << 16 | (v & 0xFF00) | (v >> 16 & 0xFF);
            }
            want = (uint32_t)g_dtab[0][want >> 16 & 0xFF] << 16 | (uint32_t)g_dtab[1][want >> 8 & 0xFF] << 8 | g_dtab[2][want & 0xFF];
            if ((got[(size_t)y * w + x] & 0xFFFFFFu) != want) bad++;
        }
    if (g_shots) {
        static int k;
        char path[1024];
        snprintf(path, sizeof path, "%s/present%03d.ppm", g_shots, k++);
        FILE *f = fopen(path, "wb");
        if (f) {
            fprintf(f, "P6\n%d %d\n255\n", w, h);
            for (size_t i = 0; i < (size_t)w * h; i++) {
                uint8_t rgb[3] = { (uint8_t)(got[i] >> 16), (uint8_t)(got[i] >> 8), (uint8_t)got[i] };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
    }
    free(got);
    if (!g_check) bad = 0;
    else {
        g_check_frames++, g_check_bad += bad != 0;
        fprintf(stderr, "[present] check: %dx%d %d-bit frame%s, %llu pixels differ from screen.c's\n",
                w, h, bpp, bits[0] == 8 && bpp == 16 ? " composed from its world" : "", (unsigned long long)bad);
    }
}

/* Entry e is a 16-bit front-end frame (px): its letters drawn since the frame
 * before, and the frame without them, if HD text is on. */
static void fe_take(int e, const uint8_t *px, int w, int h, int pitch) {
    g_fe_n[e] = 0;
    if (g_fe_for == e) g_fe_for = -1;
    if (!gta1_text_on() || !g_pipe_fe || !g_pipe_femix || !g_pipe_copy || !gta1_text_fe_count(px, w, h, pitch)) return;
    size_t n = (size_t)w * h;
    if (g_fe_px_n < n) {
        uint16_t *b = realloc(g_fe_px, n * 2);
        if (!b) return;
        g_fe_px = b, g_fe_px_n = n;
    }
    for (int y = 0; y < h; y++) memcpy(g_fe_px + (size_t)y * w, px + (size_t)y * pitch, (size_t)w * 2);
    int k = gta1_text_fe_unpaint(g_dev, g_fe_px, w);
    if (!k) return;
    g_fesrc[e] = tex_of(g_fesrc[e], MTLPixelFormatB5G6R5Unorm, w, h, MTLTextureUsageShaderRead, MTLStorageModeShared);
    if (!g_fesrc[e]) return;
    g_fe_held = 1;
    [g_fesrc[e] replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0
                    withBytes:g_fe_px bytesPerRow:(NSUInteger)w * 2];
    g_fe_n[e] = k, g_fe_frames++;
}
/* The city again: the front end's textures are let go (made anew in the menus). */
static void fe_release(void) {
    for (int e = 0; e < RING_MAX; e++) {
        [g_fesrc[e] release], [g_fe[e] release];
        g_fesrc[e] = g_fe[e] = nil, g_fe_n[e] = 0;
    }
    [g_fefx release], [g_fe_raw release], [g_fe_lit release];
    g_fefx = g_fe_raw = g_fe_lit = nil;
    g_fe_for = -1, g_fe_held = 0;
}
static id<MTLRenderCommandEncoder> fe_into(id<MTLCommandBuffer> c, id<MTLTexture> t) {
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = t;
    pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    return [c renderCommandEncoderWithDescriptor:pd];
}
/* GTA1_PRESENT_CHECK: what is shown against the frame as it would be shown
 * without HD text (its effects at its own size, then enlarged), outside the
 * letters' cells grown by what an effect reaches: 2 pixels, FXAA's 9. A
 * whole-pixel scale is exact; bilinear may round one apart. */
static void fe_check(int e, int w, int h, int W, int H, int lin) {
    MTLTextureUsage rt = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    id<MTLTexture> r = tex_of(nil, MTLPixelFormatBGRA8Unorm, w, h, rt, MTLStorageModeShared);
    uint32_t *want = malloc((size_t)w * h * 4), *got = malloc((size_t)W * H * 4);
    uint8_t *near_ = calloc((size_t)w, (size_t)h);
    if (r && want && got && near_) {
        id<MTLCommandBuffer> c = [g_q commandBuffer];
        id<MTLRenderCommandEncoder> en = fe_into(c, r);
        int ok = gta2_metal_present_encode(en, g_ring[e], w, h, g_ent_bits[e], (const uint8_t (*)[256])g_dtab) == 0;
        [en endEncoding];
        [c commit];
        [c waitUntilCompleted];
        [r getBytes:want bytesPerRow:(NSUInteger)w * 4 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0];
        [g_fe[e] getBytes:got bytesPerRow:(NSUInteger)W * 4 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)W, (NSUInteger)H) mipmapLevel:0];
        int n = gta1_text_fe_select(), grow = g_aa == 1 ? 9 : 2;
        for (int i = 0; i < n; i++) {
            int x, y, gw, gh, cl, cr;
            gta1_text_cell(i, &x, &y, &gw, &gh, &cl, &cr);
            for (int yy = y - grow < 0 ? 0 : y - grow; yy < y + gh + grow && yy < h; yy++)
                for (int xx = x - grow < 0 ? 0 : x - grow; xx < x + gw + grow && xx < w; xx++) near_[(size_t)yy * w + xx] = 1;
        }
        uint64_t bad = 0, px = 0;
        for (int Y = 0; ok && Y < H; Y++)
            for (int X = 0; X < W; X++) {
                float sx = (X + 0.5f) * w / W, sy = (Y + 0.5f) * h / H;
                int x0 = (int)sx, y0 = (int)sy, x1 = x0, y1 = y0;
                float tx = 0, ty = 0;
                if (lin) {
                    sx -= 0.5f, sy -= 0.5f;
                    x0 = (int)floorf(sx), y0 = (int)floorf(sy), tx = sx - x0, ty = sy - y0, x1 = x0 + 1, y1 = y0 + 1;
                    if (x0 < 0) x0 = 0;
                    if (y0 < 0) y0 = 0;
                    if (x1 >= w) x1 = w - 1;
                    if (y1 >= h) y1 = h - 1;
                }
                if (near_[(size_t)y0 * w + x0] || near_[(size_t)y0 * w + x1] || near_[(size_t)y1 * w + x0] || near_[(size_t)y1 * w + x1]) continue;
                px++;
                int off = 0;
                for (int k = 0; k < 24; k += 8) {
                    float v = (1 - ty) * ((1 - tx) * (want[(size_t)y0 * w + x0] >> k & 255) + tx * (want[(size_t)y0 * w + x1] >> k & 255))
                            + ty * ((1 - tx) * (want[(size_t)y1 * w + x0] >> k & 255) + tx * (want[(size_t)y1 * w + x1] >> k & 255));
                    off |= fabsf(v - (float)(got[(size_t)Y * W + X] >> k & 255)) > (lin ? 1.0f : 0.0f);
                }
                bad += off;
            }
        g_fe_checked++, g_fe_check_px += px, g_fe_check_bad += bad != 0;
        fprintf(stderr, "[present] check: menu %dx%d%s, %llu pixels outside its letters, %llu differ from the frame enlarged\n",
                W, H, lin ? " (bilinear)" : "", (unsigned long long)px, (unsigned long long)bad);
    }
    [r release];
    free(want), free(got), free(near_);
}
/* The current entry's front end enlarged with its letters, W x H; 0, or -1. */
static int fe_compose(int e, int w, int h, int W, int H, int lin) {
    MTLTextureUsage rt = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    g_fefx = tex_of(g_fefx, MTLPixelFormatBGRA8Unorm, w, h, rt, MTLStorageModePrivate);
    g_fe_raw = tex_of(g_fe_raw, MTLPixelFormatBGRA8Unorm, W, H, rt, MTLStorageModePrivate);
    g_fe_lit = tex_of(g_fe_lit, MTLPixelFormatBGRA8Unorm, W, H, rt, MTLStorageModePrivate);
    g_fe[e] = tex_of(g_fe[e], MTLPixelFormatBGRA8Unorm, W, H, rt, MTLStorageModeShared);
    if (!g_fe[e] || !g_fesrc[e] || !g_fefx || !g_fe_raw || !g_fe_lit) return -1;
    if (!g_dtab_made) dtab();
    static float *out;
    static int out_n;
    int ng = gta1_text_fe_select();                      /* its cells, in the frame's pixels */
    if (out_n < ng) {
        float *o = realloc(out, (size_t)ng * 4 * sizeof *o);
        if (!o) return -1;
        out = o, out_n = ng;
    }
    float sx = (float)W / w, sy = (float)H / h;
    for (int i = 0; i < ng; i++) {
        int x, y, gw, gh, cl, cr;
        gta1_text_cell(i, &x, &y, &gw, &gh, &cl, &cr);
        out[4 * i] = sx * x, out[4 * i + 1] = sy * y, out[4 * i + 2] = sx * (x + gw), out[4 * i + 3] = sy * (y + gh);
    }
    const uint32_t b8[3] = { 8, 8, 8 };
    const uint8_t (*lut)[256] = (const uint8_t (*)[256])g_dtab;
    struct { float sc[2]; uint32_t lin, pad; } p = { { (float)w / W, (float)h / H }, (uint32_t)lin, 0 };
    id<MTLCommandBuffer> c = [g_q commandBuffer];
    id<MTLRenderCommandEncoder> en = fe_into(c, g_fe_raw);
    [en setRenderPipelineState:g_pipe_fe];
    [en setFragmentTexture:g_fesrc[e] atIndex:0];
    [en setFragmentBytes:&p length:sizeof p atIndex:0];
    [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [en endEncoding];
    int bad = 0;
    if (ng && gta1_text_draw(c, g_fe_raw, out) != 0) {
        static int told;
        if (!told) told = 1, fprintf(stderr, "[present] the front end's HD text could not be drawn\n");
        bad = 1;                                         /* the game's letters then, not none */
    }
    en = fe_into(c, g_fefx);                             /* the effects at the frame's own size, as without HD text */
    bad |= gta2_metal_present_encode(en, g_fesrc[e], w, h, g_ent_bits[e], lut) != 0;
    [en endEncoding];
    en = fe_into(c, g_fe_lit);                           /* and on the letters */
    bad |= gta2_metal_present_encode(en, g_fe_raw, W, H, b8, lut) != 0;
    [en endEncoding];
    en = fe_into(c, g_fe[e]);
    [en setRenderPipelineState:g_pipe_femix];
    [en setFragmentTexture:g_fesrc[e] atIndex:0];
    [en setFragmentTexture:g_fefx atIndex:1];
    [en setFragmentTexture:g_fe_raw atIndex:2];
    [en setFragmentTexture:g_fe_lit atIndex:3];
    [en setFragmentBytes:&p length:sizeof p atIndex:0];
    [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [en endEncoding];
    [c commit];
    [c waitUntilCompleted];                              /* ready before SDL's queue reads it */
    if (bad || c.status != MTLCommandBufferStatusCompleted) return -1;
    static uint32_t checked;
    if (g_check && hle_ticks_ms() - checked >= 2000) checked = hle_ticks_ms(), fe_check(e, w, h, W, H, lin);
    g_fe_made++;
    uint32_t now = hle_ticks_ms();
    if (g_shots && now - g_fe_shot_last >= 2000) {       /* what is shown, letters and all */
        static int k;
        char path[1024];
        g_fe_shot_last = now;
        snprintf(path, sizeof path, "%s/fe%03d.ppm", g_shots, k++);
        uint32_t *px = malloc((size_t)W * H * 4);
        FILE *f = px ? fopen(path, "wb") : NULL;
        if (f) {
            [g_fe[e] getBytes:px bytesPerRow:(NSUInteger)W * 4 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)W, (NSUInteger)H) mipmapLevel:0];
            fprintf(f, "P6\n%d %d\n255\n", W, H);
            for (size_t i = 0; i < (size_t)W * H; i++) {
                uint8_t rgb[3] = { (uint8_t)(px[i] >> 16), (uint8_t)(px[i] >> 8), (uint8_t)px[i] };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
        free(px);
    }
    return 0;
}
/* size_hook's part for the front end: the frame at the size screen.c's
 * scaling would first make of it, so it shows as before, the letters in HD. */
static int fe_size(int w, int h, int dw, int dh, int *tw, int *th) {
    int e = g_cur;
    if (e < 0 || !g_fe_n[e] || g_draw != g_ent[e]) return 0;
    SDL_Window *win = hle_screen_sdl_window();
    SDL_Renderer *ren = win ? SDL_GetRenderer(win) : NULL;
    int ww = 0, wh = 0;
    if (!ren || SDL_GetRendererOutputSize(ren, &ww, &wh) != 0) return 0;
    const char *mode = hle_screen_settings(NULL, NULL);
    int lin = mode && !strcmp(mode, "smooth"), W, H;
    if (lin) {                                           /* bilinear to the size shown, at most FE_MAX times */
        W = dw, H = dh;
        if (W > FE_MAX * w || H > FE_MAX * h) W = FE_MAX * w, H = FE_MAX * h;
    } else {                                             /* the whole multiple sharp's prescale and integer take */
        int k = ww / w < wh / h ? ww / w : wh / h;
        if (k > FE_MAX) k = FE_MAX;
        W = w * k, H = h * k;
    }
    if (W <= w || H <= h) return 0;                      /* no larger: the game's letters */
    if (g_fe_for != e || g_fe_W != W || g_fe_H != H) {
        g_fe_for = -1;
        if (fe_compose(e, w, h, W, H, lin) != 0) return 0;
        g_fe_for = e, g_fe_W = W, g_fe_H = H;
    }
    g_draw = g_fe[e], g_draw_w = W, g_draw_h = H;
    g_draw_bits[0] = g_draw_bits[1] = g_draw_bits[2] = 8;
    *tw = W, *th = H;
    return 1;
}

/* (NULL, w, h): with an effect on, the frame becomes a texture here. */
static int gpu_hook(void *encoder, int w, int h) {
    if (!g_on) return 0;
    if (!encoder) {
        if (w <= 0 || h <= 0) { fall_back("the SDL renderer gave no Metal encoder"); return 0; }
        g_draw = nil;
        if (!wanted()) return 0;                         /* screen.c's own path */
        const uint8_t *px;
        const uint32_t *pal = NULL;
        int fw, fh, pitch, bpp;
        unsigned seq = 0;
        if (!hle_dd_frame(&px, &fw, &fh, &pitch, &bpp, &pal, &seq) || fw != w || fh != h) return 0;
        if (bpp != 16 && bpp != 8) return 0;
        if (g_ov_px && bpp == 16) px = g_ov_px, pitch = g_ov_pitch, seq = 0x80000000u | ++g_ov_seq;   /* a frame of gta1_fps.c */
        g_ov_px = NULL;
        @autoreleasepool {
            /* A new frame, or the 8-bit front end (a palette fade changes no pixel). */
            if (g_cur < 0 || seq != g_cur_seq || bpp == 8 || w != g_cur_w || h != g_cur_h || bpp != g_cur_bpp) {
                int e = (g_cur + 1) % g_ring_n;
                if (upload(e, px, w, h, pitch, bpp, pal) != 0) { fall_back("a frame could not be uploaded"); return 0; }
                g_cur = e, g_cur_seq = seq, g_cur_w = w, g_cur_h = h, g_cur_bpp = bpp;
                g_scaled_for_cur = -1;
                g_ent[e] = g_ring[e];
                g_ent_bits[e][0] = bpp == 16 ? 5 : 8, g_ent_bits[e][1] = bpp == 16 ? 6 : 8, g_ent_bits[e][2] = bpp == 16 ? 5 : 8;
                if (bpp == 16 && world_effects()) {      /* the city of this very frame: its page, its size */
                    if (g_world_new && g_world_page == px && g_world_w == w && g_world_h == h && split(e, w, h, px, pitch) == 0) {
                        g_ent[e] = g_comp[e];
                        g_ent_bits[e][0] = g_ent_bits[e][1] = g_ent_bits[e][2] = 8;
                        g_world_new = 0, g_split++;
                        if (g_fe_held) fe_release();
                    } else g_unsplit++;
                }
                if (bpp == 16 && g_ent[e] == g_ring[e]) fe_take(e, px, w, h, pitch);   /* the front end */
                else g_fe_n[e] = 0;
            }
            uint32_t now = hle_ticks_ms();
            if ((g_check || g_shots) && now - g_check_last >= 2000)
                g_check_last = now, check(g_ent[g_cur], g_ent_bits[g_cur], px, w, h, pitch, bpp, pal);
        }
        g_draw = g_ent[g_cur], g_draw_w = w, g_draw_h = h;
        memcpy(g_draw_bits, g_ent_bits[g_cur], sizeof g_draw_bits);
        /* screen.c leaves its recorder out for texture frames; GTA1's frame
         * counters (main.c's count_shown) still want each present. */
        if (hle_screen_frame_hook) hle_screen_frame_hook(px, w, h, pitch, bpp);
        return 1;
    }
    if (!g_draw || g_draw_w != w || g_draw_h != h) return 0;
    @autoreleasepool {
        if (!g_dtab_made) dtab();
        if (g_cur >= 0 && g_draw == g_fe[g_cur]) {       /* a menu with HD text: the effects are in it */
            id<MTLRenderCommandEncoder> en = (id<MTLRenderCommandEncoder>)encoder;
            [en setViewport:(MTLViewport){ 0, 0, (double)w, (double)h, 0, 1 }];
            [en setScissorRect:(MTLScissorRect){ 0, 0, (NSUInteger)w, (NSUInteger)h }];
            [en setCullMode:MTLCullModeNone];
            [en setTriangleFillMode:MTLTriangleFillModeFill];
            [en setRenderPipelineState:g_pipe_copy];
            [en setFragmentTexture:g_draw atIndex:0];
            [en drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        } else if (gta2_metal_present_encode(encoder, g_draw, w, h, g_draw_bits, (const uint8_t (*)[256])g_dtab) != 0) {
            fall_back("the frame could not be drawn");
            return 0;
        }
    }
    g_drawn++;
    g_draw = nil;
    return 1;
}

/* With the scaler on, the frame is resampled to the size it is shown at
 * (dw x dh), once per frame and size, and drawn at that size. */
static int size_hook(int w, int h, int dw, int dh, int *tw, int *th) {
    if (!g_on || !g_draw) { gta2_metal_present_scale_to(0, 0); return 0; }
    if (!gta2_metal_present_scaler_on()) {
        gta2_metal_present_scale_to(0, 0);
        @autoreleasepool { return fe_size(w, h, dw, dh, tw, th); }
    }
    gta2_metal_present_scale_to(dw, dh);
    if (dw == w && dh == h) return 0;
    id<MTLTexture> t = g_ent[g_cur];
    if (g_scaled_for_cur != g_cur || g_scaled_w != dw || g_scaled_h != dh || !gta2_metal_present_scaled(t, dw, dh)) {
        @autoreleasepool {
            uint32_t bits[4] = { g_draw_bits[0], g_draw_bits[1], g_draw_bits[2], 0 };
            id<MTLCommandBuffer> c = [g_q commandBuffer];
            int ok = gta2_metal_present_scale_frame(c, t, g_cur, bits) == 0;
            [c commit];
            [c waitUntilCompleted];                      /* ready before SDL's queue reads it */
            if (!ok || c.status != MTLCommandBufferStatusCompleted) return 0;
        }
        g_scaled_for_cur = g_cur, g_scaled_w = dw, g_scaled_h = dh;
        g_scaled++;
    }
    id<MTLTexture> s = (id<MTLTexture>)gta2_metal_present_scaled(t, dw, dh);
    if (!s) return 0;                                    /* past the scaler's ratio: as SDL scales it */
    g_draw = s, g_draw_w = dw, g_draw_h = dh;
    g_draw_bits[0] = g_draw_bits[1] = g_draw_bits[2] = 8; /* stored as 8-bit channels */
    *tw = dw, *th = dh;
    return 1;
}

int gta1_present_start(void) {
    g_force = getenv("GTA1_PRESENT_GPU") != NULL;
    g_check = getenv("GTA1_PRESENT_CHECK") != NULL;
    g_force_split = getenv("GTA1_PRESENT_SPLIT") != NULL;
    g_shots = getenv("GTA1_PRESENT_SHOTS");
    SDL_Window *win = hle_screen_sdl_window();
    SDL_Renderer *ren = win ? SDL_GetRenderer(win) : NULL;
    if (!ren) return 0;                                  /* headless */
    CAMetalLayer *layer = (CAMetalLayer *)SDL_RenderGetMetalLayer(ren);
    if (!layer || !layer.device) {
        if (wanted()) fprintf(stderr, "[present] the SDL renderer is not Metal: the picture stays as the original\n");
        return -1;
    }
    g_dev = [layer.device retain];
    if (gta2_metal_present_init(g_dev) != 0) { fprintf(stderr, "[present] the presenter's shaders could not be made\n"); return -1; }
    g_q = [g_dev newCommandQueue];
    if (!g_q) return -1;
    @autoreleasepool {
        if (make_pipes() != 0) fprintf(stderr, "[present] SMAA and bloom on GTA1's world: not available\n");
    }
    int lag = (int)layer.maximumDrawableCount;
    g_ring_n = lag + 2 <= RING_MAX ? lag + 2 : RING_MAX;   /* never the one shown, nor one a drawable in flight reads */
    hle_screen_gpu_hook = gpu_hook;
    hle_screen_gpu_size_hook = size_hook;
    g_on = 1;
    gta1_present_scaler(g_scaler);                       /* given before the device was there */
    apply();
    static const char *const aa[] = { "off", "FXAA", "SMAA 1x" };
    char hud[16];
    snprintf(hud, sizeof hud, g_hud ? "%dx" : "auto", g_hud);
    fprintf(stderr, "[present] GTA1 on the GPU when an effect is on: picture %s, AA %s, bloom %.2f, HUD %s, gamma %.2f, scaler %s%s%s%s (%d frames in the ring)\n",
            k_presets[g_preset].name, aa[g_aa], bloom_now(), hud, g_gamma, k_scalers[g_scaler], g_lut ? ", a LUT" : "",
            g_force ? ", forced (GTA1_PRESENT_GPU)" : "", g_force_split ? ", the world split (GTA1_PRESENT_SPLIT)" : "", g_ring_n);
    return 0;
}

void gta1_present_report(void) {
    if (!g_on && !g_uploads) return;
    fprintf(stderr, "[present] GTA1: %llu frames uploaded, %llu draws, %llu resampled",
            (unsigned long long)g_uploads, (unsigned long long)g_drawn, (unsigned long long)g_scaled);
    if (g_split || g_unsplit) fprintf(stderr, "; %llu composed from their world, %llu without one",
                                      (unsigned long long)g_split, (unsigned long long)g_unsplit);
    if (g_hud_frames) fprintf(stderr, "; %llu with the HUD enlarged (%.1f elements each%s)", (unsigned long long)g_hud_frames,
                              (double)g_hud_elems / (double)g_hud_frames, g_hud_over ? ", some past the limit, as drawn" : "");
    if (g_fe_frames) fprintf(stderr, "; %llu front-end frames with HD text, %llu enlarged", (unsigned long long)g_fe_frames,
                             (unsigned long long)g_fe_made);
    if (g_fe_checked) fprintf(stderr, "; checked %llu enlarged menus, %llu with differences outside their letters",
                              (unsigned long long)g_fe_checked, (unsigned long long)g_fe_check_bad);
    if (g_check_frames) fprintf(stderr, "; checked %llu frames, %llu with differences", (unsigned long long)g_check_frames,
                                (unsigned long long)g_check_bad);
    fputc('\n', stderr);
}
