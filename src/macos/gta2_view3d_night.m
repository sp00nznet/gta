/*
 * gta2_view3d_night.m - the night under GTA III's sky in GTA2's 3D view (see gta2_view3d_night.h): the 2dfx lamps'
 * coronas and pools of light, and the headlight beams.
 *
 * Nothing is allocated: the pools are one static list, the textures a small memo a frame (the names the lights give,
 * looked up in the sky's cache once a frame each, and their corona slots). The textures are the sky's
 * (gta2_view3d_sky_texture: made and kept there until its cache closes), held only for the frame. No ARC.
 */
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "win32hle.h"
#include "gta2_hle_extensions.h"                     /* hle_metal_device */
#include "gta2_view3d.h"                             /* gta2_view3d_check_word */
#include "gta2_view3d_cars.h"                        /* gta2_view3d_cars_headlights */
#include "gta2_view3d_corona.h"
#include "gta2_view3d_night.h"
#include "gta2_props3d.h"                           /* g3o_signal_lamp_of_frame */
#include "gta2_view3d_peds.h"                        /* V3D_PED_BLOCKS_PER_UNIT: GTA III units to blocks */
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_sky.h"

#define MEMO 16                                      /* texture names a frame (the disc's lights name two: coronastar, shad_exp) */

typedef struct { char name[G3S_NAME]; id<MTLTexture> t; int slot; } memo_t;   /* slot -2: not asked yet */
typedef struct { float at[3], half, rgb[3], alpha; id<MTLTexture> t; } pool_t;

static int g_on;                                     /* between night_frame (the sky on) and night_ground */
static int g_exit;                                   /* gta2_view3d_night_exit */
static id<MTLDevice> g_dev;
static const g3s_cache_t *g_cache;
static g3s_row_t g_row;
static float g_hour, g_wet, g_foggy, g_eye[3];
static uint32_t g_ms;
static memo_t g_memo[MEMO];
static int g_nmemo;
static pool_t g_pool[V3D_NIGHT_POOLS];
static int g_npool;
/* GTA2_3D_CHECK=sky: the 5 s line's counts, since its last line */
static int g_check = -1;
static uint32_t g_ck_t0;
static uint64_t g_ck_frames, g_n_on, g_n_corona, g_n_pool, g_n_beam, g_n_unknown, g_n_lost, g_n_notex;

/* The frame's texture by name (any case, as the sky's cache matches it), or NULL past the memo's room or for "". */
static memo_t *memo(const char *name) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < g_nmemo; i++)
        if (!strcmp(g_memo[i].name, name)) return &g_memo[i];
    if (g_nmemo >= MEMO) return NULL;
    memo_t *m = &g_memo[g_nmemo++];
    snprintf(m->name, sizeof m->name, "%s", name);
    m->t = gta2_view3d_sky_texture(g_dev, name);
    m->slot = -2;
    if (!m->t) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] night: the sky's cache has no texture %s; the lights that name it are counted, not "
                                     "drawn (said once)\n", name);
    }
    return m;
}

static void check_report(void) {
    if (g_check < 0) g_check = gta2_view3d_check_word("sky");
    if (!g_check) return;
    if (!g_ck_t0) g_ck_t0 = g_ms;
    if (g_ms - g_ck_t0 < 5000) return;
    double f = g_ck_frames ? (double)g_ck_frames : 1.0;
    fprintf(stderr, "[3d] night: check: a frame over %llu frames: lamps lit %.1f, coronas %.1f, pools %.1f, beams %.1f; unknown "
            "flash %.1f, lost %.1f, no texture %.1f\n", (unsigned long long)g_ck_frames, g_n_on / f, g_n_corona / f, g_n_pool / f,
            g_n_beam / f, g_n_unknown / f, g_n_lost / f, g_n_notex / f);
    g_ck_t0 = g_ms, g_ck_frames = g_n_on = g_n_corona = g_n_pool = g_n_beam = g_n_unknown = g_n_lost = g_n_notex = 0;
}

void gta2_view3d_night_frame(const float eye[3]) {
    g_on = 0, g_npool = 0, g_nmemo = 0;
    g_ms = hle_ticks_ms();
    const g3s_row_t *r = gta2_view3d_sky_row();
    g_cache = gta2_view3d_sky_cache();
    g_dev = (id<MTLDevice>)hle_metal_device();
    if (!g_exit && r && g_cache && g_dev && eye) {
        g_row = *r;
        g_hour = gta2_view3d_sky_hour();
        g_wet = gta2_view3d_sky_weight(G3S_RAINY);   /* our stand-in for GTA III's wet roads */
        g_foggy = gta2_view3d_sky_weight(G3S_FOGGY);
        memcpy(g_eye, eye, sizeof g_eye);
        g_on = 1;
        g_ck_frames++;
    }
    check_report();
}

void gta2_view3d_night_lamp(const float at[3], const g3s_light_t *l, uint32_t index, uint8_t seed) {
    if (!g_on || !l || !at) return;
    if (l->flash > G3S_FLASH_KNOWN) g_n_unknown++;
    if (!g3s_lamp_on(l->flash, g_hour, g_wet, g_ms, index, seed)) return;
    g_n_on++;
    float dx = at[0] - g_eye[0], dy = at[1] - g_eye[1], dz = at[2] - g_eye[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
    float rgb[3] = { l->rgba[0] / 255.0f, l->rgba[1] / 255.0f, l->rgba[2] / 255.0f };
    /* the corona: its own texture, size and colour (re3 registers a 2dfx corona so), faded by distance, grown by fog */
    float in = g3s_corona_fade(d, l->corona_far * V3D_PED_BLOCKS_PER_UNIT);
    if (in > 0 && l->corona_size > 0) {
        memo_t *m = memo(l->corona);
        if (!m || !m->t) g_n_notex++;
        else {
            if (m->slot == -2) m->slot = gta2_view3d_corona_slot(m->t);
            if (m->slot < 0) g_n_lost++;             /* the frame's corona slots are full */
            else {
                float size = l->corona_size * V3D_PED_BLOCKS_PER_UNIT * g3s_corona_fog_scale(g_foggy, d);
                gta2_view3d_corona_add(m->slot, at, size, rgb, in);
                g_n_corona++;
            }
        }
    }
    /* the pool: kept for the ground (gta2_view3d_night_ground), under the light; re3 gives the shadow size as the half
     * axes of the shadow's quad (ruling R8) */
    float pa = g3s_pool_alpha(l->shadow_intensity, &g_row);
    if (l->shadow_size > 0 && pa > 0) {
        memo_t *m = memo(l->shadow);
        if (!m || !m->t) g_n_notex++;
        else if (g_npool >= V3D_NIGHT_POOLS) g_n_lost++;
        else {
            pool_t *p = &g_pool[g_npool++];
            memcpy(p->at, at, sizeof p->at), memcpy(p->rgb, rgb, sizeof p->rgb);
            p->half = l->shadow_size * V3D_PED_BLOCKS_PER_UNIT, p->alpha = pa, p->t = m->t;
        }
    }
}

void gta2_view3d_night_prop(const char *model, const float m[12]) {
    if (!g_on || !model || !m) return;
    const g3s_light_t *l = NULL;
    uint32_t n = g3s_lights(g_cache, model, &l);
    if (!n) return;
    uint8_t seed = g3s_seed(m[3], m[7]);             /* the instance's place */
    for (uint32_t i = 0; i < n; i++) {
        const float *p = l[i].pos;
        float at[3];
        for (int r = 0; r < 3; r++) at[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
        gta2_view3d_night_lamp(at, &l[i], i, seed);
    }
}

void gta2_view3d_night_signal(const float lens[3], int frame, float fade) {
    int lamp = g3o_signal_lamp_of_frame(frame);
    float rgb[3], size, fa = fade < 1.0f ? (fade > 0.0f ? fade : 0.0f) : 1.0f;
    if (!g_on || !lens || lamp < 0 || !(fa > 0)) return;
    if (g3s_signal_corona(lamp, &g_row, rgb, &size) < 0) return;
    float dx = lens[0] - g_eye[0], dy = lens[1] - g_eye[1], dz = lens[2] - g_eye[2], d = sqrtf(dx * dx + dy * dy + dz * dz);
    /* the corona: re3's traffic light corona, at any hour (the lamp is lit by the signal, not by the night); its colour has
     * SprBght in it already, so no tone and no gta2_view3d_corona_bright(). Its texture is coronastar: re3's
     * CTrafficLights::DisplayActualLight (TrafficLights.cpp) registers these coronas as CCoronas::TYPE_STAR (Ruling K16) */
    float in = g3s_corona_fade(d, G3S_SIGNAL_FAR) * fa;
    if (in > 0) {
        memo_t *m = memo("coronastar");
        if (!m || !m->t) g_n_notex++;
        else {
            if (m->slot == -2) m->slot = gta2_view3d_corona_slot(m->t);
            if (m->slot < 0) g_n_lost++;
            else gta2_view3d_corona_add(m->slot, lens, size, rgb, in), g_n_corona++;
        }
    }
    /* the light on the ground under the lens: the lamp's colour before SprBght (a row with SprBght 1 / 0.7 gives it), at
     * LightOnGround / 8; kept for gta2_view3d_night_ground, the same list and bound as the lamps' pools */
    float pa = g3s_signal_pool(&g_row) * fa;
    if (pa > 0) {
        g3s_row_t unit = g_row;
        float prgb[3], psize;
        unit.c[G3S_SPR_BGHT] = 1.0f / 0.7f;
        if (g3s_signal_corona(lamp, &unit, prgb, &psize) < 0) return;
        memo_t *m = memo("shad_exp");
        if (!m || !m->t) g_n_notex++;
        else if (g_npool >= V3D_NIGHT_POOLS) g_n_lost++;
        else {
            pool_t *p = &g_pool[g_npool++];
            memcpy(p->at, lens, sizeof p->at), memcpy(p->rgb, prgb, sizeof p->rgb);
            p->half = G3S_SIGNAL_POOL_HALF, p->alpha = pa, p->t = m->t;
        }
    }
}

/* A beam on the ground from the lamps' point at (their middle for a pair), along the car's forward fwd. */
static void beam(const float at[3], const float fwd[2], float wid, float alpha) {
    static const float rgb[3] = V3D_BEAM_RGB;
    float h = atan2f(fwd[0], -fwd[1]);               /* v3d_shadow_mesh's heading: forward (sin h, -cos h) */
    gta2_view3d_shadow_glow(at[0] + fwd[0] * V3D_BEAM_LEN * 0.5f, at[1] + fwd[1] * V3D_BEAM_LEN * 0.5f, at[2], h,
                            V3D_BEAM_LEN * 0.5f, wid * 0.5f, rgb, alpha, V3D_GLOW_BEAM);
    g_n_beam++;
}

void gta2_view3d_night_ground(void) {
    if (!g_on) return;
    g_on = 0;                                        /* the night's frame ends here: a prop drawn later adds nothing */
    /* one pool texture a frame (the glows' queue keeps one a kind): the first pool's; every 2dfx light of GTA III's disc
     * names shad_exp, so another is counted as lost */
    id<MTLTexture> pool_tex = g_npool ? g_pool[0].t : nil;
    float ls = g_row.c[G3S_LIGHT_SHD] / 100.0f;      /* the data's measure of night: 0 by day, 100 at night */
    ls = ls > 0 ? (ls < 1 ? ls : 1) : 0;
    const v3d_headlight_t *h = NULL;
    int nh = ls > 0 ? gta2_view3d_cars_headlights(&h) : 0;
    memo_t *bm = nh ? memo("headlight") : NULL;
    id<MTLTexture> beam_tex = bm ? bm->t : nil;
    gta2_view3d_shadow_glow_textures(pool_tex, beam_tex);
    for (int i = 0; i < g_npool; i++) {
        const pool_t *p = &g_pool[i];
        if (p->t != pool_tex) { g_n_lost++; continue; }
        gta2_view3d_shadow_glow(p->at[0], p->at[1], p->at[2], 0.0f, p->half, p->half, p->rgb, p->alpha, V3D_GLOW_POOL);
        g_n_pool++;
    }
    if (nh && !beam_tex) { g_n_notex += (uint64_t)nh; return; }
    for (int i = 0; i < nh; i++) {
        float a = ls * h[i].alpha * V3D_BEAM_GAIN;
        if (!(a > 0)) continue;
        if (i + 1 < nh && h[i + 1].fwd[0] == h[i].fwd[0] && h[i + 1].fwd[1] == h[i].fwd[1] &&
            hypotf(h[i + 1].pos[0] - h[i].pos[0], h[i + 1].pos[1] - h[i].pos[1]) < V3D_BEAM_PAIR) {
            float mid[3] = { 0.5f * (h[i].pos[0] + h[i + 1].pos[0]), 0.5f * (h[i].pos[1] + h[i + 1].pos[1]),
                             0.5f * (h[i].pos[2] + h[i + 1].pos[2]) };
            beam(mid, h[i].fwd, V3D_BEAM_WID, a);    /* one car's two heads: the texture's two lobes on them */
            i++;
        } else {
            beam(h[i].pos, h[i].fwd, V3D_BEAM_WID * 0.5f, a);   /* a lone head */
        }
    }
}

void gta2_view3d_night_exit(void) {
    g_exit = 1;                                      /* any thread: no frame starts again; the statics are left as they are */
    g_on = 0;
}
