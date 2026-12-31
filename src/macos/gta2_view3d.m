/*
 * gta2_view3d.m - GTA2 in 3D (--3d): the option, its hooks, and what moves.
 * See gta2_view3d.h.
 *
 * The world phase of a frame runs from gta2_view3d_draw_begin (the top of
 * sub_00461960) to gta2_view3d_draw_end (0x0045A619, before the HUD). With
 * the 3D view on, d3d_metal.m hands every triangle of that phase to
 * tri_hook (hle_metal_tri_hook), and none of them is drawn: the flat world
 * is left undrawn, for the 3D pass to replace. A triangle drawn inside
 * sub_004BE060 (from gta2_view3d_sprite at its top to gta2_view3d_sprite_end
 * on its way out) is the sprite's: its shadow (the soft shadows'
 * recognition) is dropped, its first quad is the sprite's image, whose
 * texels are copied, in the command stream's order, into a per-frame atlas,
 * a car's second quad (its second image) likewise, and any other quad is
 * counted and dropped; the 3D pass draws what was captured (draw_sprites).
 * Nothing is dropped unless the 3D pass will draw: without the city, its
 * pipelines or the atlas no hook is set and the frame stays 2D, sprites
 * and all. Every other triangle of the
 * phase is a tile. (The window is the call itself, not "until the next
 * sprite": the game draws its layers in turn, so a layer's tiles follow the
 * sprites of the layer below; and sprites are drawn with the perspective
 * of their layer, rhw as the tiles', so rhw tells nothing. Seen with
 * GTA2_3D_CHECK=trace.) The sprite's place and heading are read at the
 * call, after gta2_fps_sprite has interpolated them for --fps.
 *
 * Sprite fields, from GTA 2 Recompiled (MIT, commit f0dbee9, docs/re/
 * framerate.md and minimap.md), checked in the lift: x, y, z at +0x14,
 * +0x18, +0x1C in Q14 (16384 a block) and the Ang16 heading at +0x00 (1440 a
 * turn), all read by sub_004BE060 (0x004BE159..0x004BE168, the word at +0
 * with them) and written back by gta2_fps.c.
 *
 * The kind: +0x30 is the sprite's type, the group of the style's sprites it
 * is drawn from. Checked here in the lift:
 *  - sub_004BA230 (0x004BA234) passes [sprite+0x30] and the word at +0x22 to
 *    sub_004BF2A0, which takes type - 2 (0x004BF2A4) through the jump table
 *    at 0x004BF314 (read from gta2.exe: 0x4BF2B3, 0x4BF2C1, 0x4BF2D0,
 *    0x4BF2DF, 0x4BF2EE, 0x4BF2FD, 0x4BF2D0) to word 0, 1, 2, 3, 4, 5, 2 of
 *    [style+0x14], plus the frame: types 2..8 to groups 0..5, 2.
 *  - [style+0x14] is the style's SPRB chunk (sub_004C05DD: tag "SPRB" at
 *    0x005754D0; sub_004BFE70 copies its 6 words, 0x004BFEF2..0x004BFEFF, and
 *    sub_004BF7B0 turns the counts into first indices). SPRB's groups are
 *    car, ped, code object, map object, user, font (tools/gta2_assets.py
 *    GROUPS, which checks the font group against FONB).
 *  - sub_0040FEB0: type 2 -> the owner at [sprite+8] (0x0040FEB0..0x0040FEB9),
 *    which sub_004BE060 uses as the car (0x004BE1F9, then car+8 at
 *    0x004BE224); minimap.md has the car's sprite at car+0x50.
 *  - sub_0040FEA0: type 3 -> the owner at [sprite+8] (0x004BE2ED), whose
 *    [+0x7C] (sub_00433A20, 0x004BE2F8) sub_004BE060 uses as the ped (its
 *    +0x15C, and its +0x21C flag 0x2000000 at 0x004BE30B).
 * So 2 is a car, 3 a ped, 4, 5 and 8 objects (code and map objects); 6
 * (user) and 7 (font) are counted as objects and logged once if met. No
 * field was found that tells a decal from another object: decals are kind
 * 0, logged once.
 *
 * The quads, from sub_004BE060: the shadow (0x004BE43B, flags 0x2180,
 * colour 0xA0000000), the sprite (0x004BE458), and for a car with
 * [0x595011] set one more quad of another sprite (0x004BE50B, flags 0x80),
 * kept as the car's second image (see v3d_sprite_t). The sprite's flags come
 * from sub_004BAC60 by [sprite+0x2C] & 3: 0x80 (0x004BACEA), 0x2180
 * (0x004BACDC, with the vertex alpha it sets from [sprite+0x2C] >> 3 << 27)
 * or 0x2280 (0x004BACA6), with the light bit of sub_004B9BA0 - the brief's
 * 0x80/0x100 alpha and 0x200 additive. The 3D view does not decode them: it
 * draws each sprite with the blend state the hook saw on its draw (D3DBLEND
 * source and destination), as d3d_metal.m maps it, and multiplies the image
 * by the colour d3ddll gave its vertices. Seen (work/t6/r5): cars, peds and
 * objects alike come blended 5/6 (SRCALPHA, INVSRCALPHA) at a vertex alpha
 * of 1, which spr_solid draws as solid.
 *
 * What the 3D pass makes of them (gta2_view3d_spr.h): a car is a box on the
 * game's own corners, a ped or any other object an upright quad facing the
 * camera. No decal: no sprite type or field was found that the game draws
 * lying on the ground apart from the rest (every sprite is drawn flat, seen
 * from above, by this one function), so objects stand up, as logged.
 */
#import <Metal/Metal.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <math.h>
#include <stdarg.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "d3d_raster.h"
#include "gta2_hle_extensions.h"
#include "gta2_metal_present.h"                  /* gta2_present_ao3d: the corners' strength and radius */
#include "gta2_view3d.h"
#include "gta2_view3d_arrow.h"
#include "gta2_view3d_cam.h"
#include "gta2_controls3d_host.h"                /* GTA III's controls: the camera's input (gta2_controls3d_cam_input) */
#include "gta2_view3d_carfit.h"
#include "gta2_view3d_corona.h"
#include "gta2_view3d_cars.h"
#include "gta2_fx3d.h"
#include "gta2_shots3d.h"
#include "gta2_view3d_fx.h"
#include "gta2_view3d_live.h"
#include "gta2_view3d_map.h"
#include "gta2_view3d_marks.h"
#include "gta2_peds3d_car.h"
#include "gta2_view3d_peds.h"
#include "gta2_view3d_night.h"
#include "gta2_view3d_rain.h"
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_props.h"
#include "gta2_view3d_radar.h"
#include "gta2_view3d_shaders.metal.h"
#include "gta2_view3d_sky.h"
#include "gta2_view3d_spr.h"
#include "gta2_view3d_tiles.h"
#include "gta2_view3d_water.h"

#define GAME_VA 0x005EB4FCu                  /* nonzero in a game */

void gta_menu_gta2_toggle_3d(void);   /* gta_menu.c owns g_gta2_3d_want and the toggle */
int gta_menu_gta2_fx3d(void);         /* gta_menu.c: "3D effects" 1 GTA III, 0 the game's sprites */

int gta2_view3d_on(void) {
    if (!g_gta2_3d_want) return 0;
    if (getenv("GTA2_SOFTWARE_D3D") || !hle_metal_device()) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] the software renderer has no 3D view; shown in 2D\n");
        return 0;
    }
    return MEM32(GAME_VA) != 0;
}

void gta2_view3d_toggle(void) { gta_menu_gta2_toggle_3d(); }

/* This frame's decision, taken once at its start (gta2_view3d_draw_begin) and
 * read by everything after it in the frame (the world's end, the HUD's
 * arrows): F9, the menu or a key script turning the view on or off mid-frame
 * takes effect from the next frame, never half a frame without a world. */
static int g_frame_on;

/* ---- what moves: the sprites of a frame ---- */
typedef struct { float pos[3]; float heading; int kind; /* 0 object 1 car 2 ped */
                 uint16_t atlas_rect[4]; float uv[4][2]; uint32_t flags; float shade[4]; int blend;
                 float corner[4][3]; float part[4]; uint16_t over_rect[4]; float over_uv[4][2]; float over_shade[4];
                 uint32_t car; int key; uint8_t roof[3], roof_ok;
                 int fx_rel; uint8_t flame; uint16_t car_damage; uint8_t car_stage, car_a9; uint32_t car_deltas;
                 uint32_t va;                                             /* the sprite's guest address (g_pend_va) */
                 uint32_t ped, owner; int anim_state, ped_set; int remap; float ped_pos[3];   /* a ped's: see ped_read */
                 uint32_t ped_flags; uint8_t ped_in_car, ped_head_ok; float ped_heading;
                 uint32_t obj; int obj_model, obj_frame;   /* a loose object's: see obj_read */
                 uint32_t ped_car154, ped_p15C, ped_w170, ped_w174; int ped_door, ped_hp, ped_w238, ped_w240, ped_pst, ped_psub;
                 int ped_frame, ped_ticks, ped_per, ped_event, ped_sub;   /* a ped's, for people stage 2: see ped_read */
                 uint8_t car_door_frame[4]; uint32_t car_driver, car_door_user[4];   /* a car's doors, driver and door users: see car_doors_read */
                 uint8_t cari[2];                          /* a car's model's CARI flags +0x0C, +0x0D: see car_cari */
                 uint32_t car_sprite;                      /* a car's absolute sprite index: see car_sprite */
                 uint8_t part_ok;                          /* part came from the texels, not the whole-image fallback (opaque_part) */

                 uint8_t decal;                            /* the props table lays its card flat (draw_sprites, decal_geom) */
                 uint16_t bullet;                          /* a bullet in flight's object kind, else 0: see obj_read */
               } v3d_sprite_t;
enum { K_OBJECT, K_CAR, K_PED, K_KINDS };
/* flags: the image is mirrored on screen (the game's corners map it with the
 * other handedness); the draw uses the colour key; a car has a second image
 * (V3D_OVERLAID: sub_004BE060 draws a second quad on the same corners,
 * 0x004BE466..0x004BE50B, when [0x595011] is set: a sprite from
 * sub_0044B0C0(car+8), remapped by the car's colours, turned into a texture
 * by sub_004C2BA0, the car's deltas - damage, doors, lights). It has its own
 * rect (over_rect, over_uv) and its own shade, drawn over the body's top:
 * the game draws it with flags 0x80 alone (0x004BE506), without the light
 * bit the body takes from sub_004B9BA0 ([0x67358C] unless [sprite+0x2C] & 4),
 * and the top-down check read it at 1.000 where the bodies were 0.50..0.67
 * (work/t6/r2): composited under the body's shade it would be that much too
 * dark. atlas_rect: x, y, w, h in the atlas. The atlas outside a
 * frame's atlas_rects holds stale texels of earlier frames (it is never
 * cleared, nor the texel gaps between rects): sample inside atlas_rect only,
 * nearest or half a texel in. uv: the atlas's
 * coordinates (0..1) of the game's texture corners top-left, top-right,
 * bottom-right, bottom-left of the image. blend: 0 opaque, else the draw's
 * D3DBLEND source | destination << 8. shade: the corners' mean colour (r, g,
 * b, a), 0..1, as d3ddll lit them; over_shade: the second image's.
 * corner: the world corners (blocks) the game puts the image's corners
 * top-left, top-right, bottom-right, bottom-left on, read at the draw:
 * [[sprite+4]+0x0C + 8k], x and y in Q14 (sub_004BBD40 writes them,
 * 0x004BBE55..0x004BBEBE; sub_004BE060 projects them at 0x004BE17C..
 * 0x004BE1E5 through sub_004BA4D0, onto the vertices 0x66FE18 + 0x20k, whose
 * UVs sub_004B9BC0 sets top-left, top-right, bottom-right, bottom-left), at
 * the sprite's z rounded as sub_004B9C70 does it: (z + 0x80) & ~0xFF.
 * part: the image's part that shows (s0, t0, s1, t1, fractions along the
 * corners 0 to 1 and 0 to 3): the box of a car and the upright quad of the
 * rest stand on it, not on the image's see-through margins (opaque_part).
 * A car's: car, the car ([sprite+8], sub_0040FEB0), key, its table key
 * (car_key), and roof, its image's commonest colour (kept by opaque_part),
 * roof_ok 0 when its texels were not at hand (gta2_view3d_cars.m).
 * The fire (read only, at the call; see fx_read): fx_rel, a type 8 sprite's
 * (a particle: smoke, fire, explosion) frame less the particles' first frame
 * BASE, -1 for any other sprite or a frame under BASE; flame, a type 4
 * sprite drawn from code object 0xC5's frames (the flames on a burning ped
 * or car): 1 + its frame within them, 0 for any other; a car's car_damage,
 * the word at car+0x74 (0..32000, 0x7D01 blown up), car_stage, the byte at
 * car+0x8C (3 smoking, 4 on fire), and car_a9, the byte at car+0xA9 (the
 * countdown to the wreck's sprite: 50 at the explosion, 0 once GTA2 lights
 * the wreck's fire), and car_deltas, the word at car+8 (the style's delta mask, whose low five bits are the dents:
 * sub_00422F00 and sub_004213D0 set them, sub_0044B0C0 compares it at 0x0044B0C3), all 0 when the car could not be read.
 * A loose object's (obj_read, sprite types 4 and 5 only): obj, the object
 * ([sprite+8]), obj_model its kind ([obj+0x18]), -1 for any other sprite or
 * one not read; obj_frame, a traffic light's lamp bar's (kind 0xFF) frame
 * ([sprite+0x22]: 549 red, 550 green, 551 amber), -1 for any other or not
 * read. The lamp bar's roof and roof_ok are its image's commonest colour, as
 * a car's (opaque_part): the colour its lit lamp is drawn in. bullet: a type
 * 4 sprite's obj_model when it is a bullet in flight (g3sh_bullet_kind: 254,
 * 265), else 0; the effects draw it as a tracer (gta2_view3d_fx.h). */
#define V3D_MIRRORED 1u
#define V3D_KEYED 2u
#define V3D_OVERLAID 4u
#define ATLAS 2048                                   /* BGRA8, row-packed, a frame's sprites */
#define MAX_SPRITES 2048
#define SPR_TYPE 0x30u                               /* see the file comment */

static id<MTLTexture> g_atlas;
static v3d_sprite_t g_spr[MAX_SPRITES];
static int g_nspr;
static int g_phase;                                  /* in the world phase, hook installed */
static int g_state;                                  /* 0 outside a sprite's draw, 1 its quad awaited, 2 its first
                                                        half seen, 3 its quad complete */
static int g_tile_bilinear;                          /* the game's tiles' filter, from their draws */
/* The game's colour of its tiles (d3ddll's vertex colour: the level's light
 * and the dynamic lights, which the textures are multiplied by), averaged
 * over the frame's tile triangles. The commonest evenly coloured triangle
 * was tried first and was wrong: lit lids are rarely even, so it picked a
 * light's pool (wil 1.000 0.298 0.298) or a dark corner (bil 0.098 grey).
 * See-through overlays (shadows, light pools: blended, vertex alpha under
 * 1) are left out. Taken from the tiles' own draws, which the hook sees
 * before it leaves them out. */
static double g_tint_sum[3];
static uint64_t g_tint_n, g_tint_frames;
static float g_tint[3] = { 1, 1, 1 };
static int g_tint_have;
static int tile_overlay(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    return st->blend && (a->a < 0.99f || b->a < 0.99f || c->a < 0.99f);
}
static void tint_note(const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    const rvert_t *v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) g_tint_sum[0] += v[i]->r, g_tint_sum[1] += v[i]->g, g_tint_sum[2] += v[i]->b;
    g_tint_n += 3;
}
/* At a frame's start: last frame's mean, eased in (a light passing by does not flash the city). */
static void tint_take(void) {
    if (g_tint_n >= 300) {
        float t[3];
        for (int i = 0; i < 3; i++) t[i] = (float)(g_tint_sum[i] / (double)g_tint_n);
        float k = g_tint_have ? 0.05f : 1.0f;
        for (int i = 0; i < 3; i++) g_tint[i] += (t[i] - g_tint[i]) * k;
        g_tint_have = 1;
        if (++g_tint_frames == 300)
            fprintf(stderr, "[3d] tint: the game lights its tiles, on average, with %.3f %.3f %.3f\n", g_tint[0], g_tint[1], g_tint[2]);
    }
    g_tint_sum[0] = g_tint_sum[1] = g_tint_sum[2] = 0, g_tint_n = 0;
}
static v3d_sprite_t g_pend;                          /* the sprite called last */
static uint32_t g_pend_va;                           /* ...its guest address */
static int g_body = -1;                                 /* its entry in g_spr, -1 none */
static float g_body_xy[2];                           /* its quad's first corner on the screen */
static surf_t *g_over_tex;                           /* a car's second quad, being drawn */
static surf_t *g_pend_tex;
static int g_ax, g_ay, g_arow, g_full;               /* the atlas's packing this frame */
static uint64_t g_used_px;

/* GTA2_3D_CHECK=capture: a line every 5 s. */
static int g_check = -1;
static uint32_t g_ck_t0;
static uint64_t g_ck_frames, g_ck_spr, g_ck_kind[K_KINDS], g_ck_tiles, g_ck_shadows, g_ck_other, g_ck_noimg, g_ck_skipped,
    g_ck_copyfail, g_ck_calls, g_ck_types[10], g_ck_over, g_ck_over_lost;
static int g_tr_edges;                               /* GTA2_3D_CHECK=trace: quads at the screen's edge logged */
static double g_ck_used_max;

static int check_on(void) {
    if (g_check < 0) { const char *e = getenv("GTA2_3D_CHECK"); g_check = e && strstr(e, "capture") != NULL; }
    return g_check;
}

static int kind_of_type(uint32_t t) {
    static int said_user, said_unknown, said_decal;
    if (!said_decal) said_decal = 1, fprintf(stderr, "[3d] kind: no field tells a decal from an object; no decal kind, every object stands upright\n");
    switch (t) {
    case 2: return K_CAR;
    case 3: return K_PED;
    case 4: case 5: case 8: return K_OBJECT;
    case 6: case 7:
        if (!said_user) said_user = 1, fprintf(stderr, "[3d] kind: a %s sprite (type %u) in the world, kept as an object\n",
                                               t == 6 ? "user" : "font", t);
        return K_OBJECT;
    default:
        if (!said_unknown) said_unknown = 1, fprintf(stderr, "[3d] kind: a sprite of unknown type %u, kept as an object\n", t);
        return K_OBJECT;
    }
}

static float minf3(float a, float b, float c) { return fminf(a, fminf(b, c)); }
static void mean_rgba(const rvert_t *a, const rvert_t *b, const rvert_t *c, float o[4]) {
    o[0] = (a->r + b->r + c->r) / 3, o[1] = (a->g + b->g + c->g) / 3, o[2] = (a->b + b->b + c->b) / 3, o[3] = (a->a + b->a + c->a) / 3;
}
static int g_spr_bilinear;                           /* the sprites' filter, from their draws */
/* Each kind's blend states, as the hook saw them on the draws, said once each (the game's flags: see the file comment). */
static void blend_note(const v3d_sprite_t *s) {
    static int seen[K_KINDS][8], said_more;
    static const char *names[K_KINDS] = { "an object", "a car", "a ped" };
    for (int i = 0; i < 8; i++) {
        if (seen[s->kind][i] == s->blend + 1) return;
        if (seen[s->kind][i]) continue;
        seen[s->kind][i] = s->blend + 1;
        if (s->blend) fprintf(stderr, "[3d] sprites: %s drawn blended %d/%d (D3DBLEND source/destination), vertex alpha %.2f\n",
                              names[s->kind], s->blend & 0xFF, s->blend >> 8, s->shade[3]);
        else fprintf(stderr, "[3d] sprites: %s drawn without blending\n", names[s->kind]);
        return;
    }
    if (!said_more) said_more = 1, fprintf(stderr, "[3d] sprites: more than 8 blend states for %s\n", names[s->kind]);
}
static void corner_check(const v3d_sprite_t *s, const rvert_t *a, const rvert_t *b, const rvert_t *c);
static void fire_note_image(int w, int h);
static void electro_note_image(int rel, const surf_t *t, int x0, int y0, int w, int h);
static void shots_note_image(int w, int h);
static void over_note(const v3d_sprite_t *s);
static int topdown_on(void);
static float maxf3(float a, float b, float c) { return fmaxf(a, fmaxf(b, c)); }

/* The sprite's quad, its first triangle: three corners of an axis-aligned
 * texture rectangle, which already span both of its u and both of its v. */
/* The texels a quad's first triangle maps, in its texture: (x0, y0, w, h), and the UVs' extent. */
typedef struct { int x0, y0, w, h; float u0, u1, v0, v1; } texrect_t;
static texrect_t tex_rect(const surf_t *t, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    texrect_t r;
    r.u0 = minf3(a->u, b->u, c->u), r.u1 = maxf3(a->u, b->u, c->u);
    r.v0 = minf3(a->v, b->v, c->v), r.v1 = maxf3(a->v, b->v, c->v);
    int x0 = (int)floorf(r.u0 * (float)t->w + 1e-3f), x1 = (int)ceilf(r.u1 * (float)t->w - 1e-3f);
    int y0 = (int)floorf(r.v0 * (float)t->h + 1e-3f), y1 = (int)ceilf(r.v1 * (float)t->h - 1e-3f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > t->w) x1 = t->w;
    if (y1 > t->h) y1 = t->h;
    r.x0 = x0, r.y0 = y0, r.w = x1 - x0, r.h = y1 - y0;
    return r;
}

/* GTA2_3D_CHECK=trace: a sprite's quad with a corner on or past the
 * target's edge, to see whether quads come clipped (partial UVs). */
static void trace_edge(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "trace");
    if (!on || g_tr_edges >= 12 || !st->target) return;
    float W = (float)st->target->w, H = (float)st->target->h;
    const rvert_t *v[3] = { a, b, c };
    int edge = 0;
    for (int i = 0; i < 3; i++) edge |= v[i]->x <= 0 || v[i]->y <= 0 || v[i]->x >= W || v[i]->y >= H;
    if (!edge) return;
    g_tr_edges++;
    fprintf(stderr, "[3d] trace edge: target %.0fx%.0f corners %.1f,%.1f %.1f,%.1f %.1f,%.1f uv %.3f,%.3f %.3f,%.3f %.3f,%.3f\n",
            W, H, a->x, a->y, b->x, b->y, c->x, c->y, a->u, a->v, b->u, b->v, c->u, c->v);
}

/* The part of an image that shows (see v3d_sprite_t), from the texture's
 * texels as d3d_raster_prepare cached them for this draw (argb, and keyed:
 * the colour key's), shown as the atlas copy shows them: not keyed, alpha
 * at least half. The whole image when the cache is not this draw's (said
 * once) or nothing shows. Its answers are kept per texture, generation and
 * rect (a surface's gen moves whenever its pixels or colour key change): a
 * sprite drawn frame after frame from the same texels is scanned once. A
 * surface going away takes its entries with it (gta2_view3d_forget), so a new
 * one at the same address finds none. A car's roof colour (v3d_roof_rgb) is
 * kept with them: taken from the same texels at its first car draw (roof
 * given), not scanned again while the texture's generation holds. */
#define PART_SLOTS 1024                              /* a power of two */
typedef struct { const surf_t *t; uint32_t gen; int x0, y0, w, h, tw, th; float u0, u1, v0, v1, f[4];
                 uint8_t roof[3], roof_state; /* 0 not taken, 1 taken, 2 none */
                 uint8_t f_ok; /* f from the texels (opaque_scan found what shows) */ } part_slot_t;
static part_slot_t g_part[PART_SLOTS];
static int g_part_used;
static uint64_t g_ck_part_hits, g_ck_part_scans;
static int opaque_scan(const surf_t *t, const texrect_t *r, float f[4]);
static void roof_take(const surf_t *t, const texrect_t *r, part_slot_t *e) {
    static uint16_t hist[V3D_ROOF_BINS];
    e->roof_state = v3d_roof_rgb(t->argb, t->keyed, t->w, r->x0, r->y0, r->w, r->h, hist, e->roof) > 0 ? 1 : 2;
}
/* roof: NULL, or a car's v3d_sprite_t's roof colour and roof_ok to fill. part_ok: NULL, or 1 when f came from the
 * texels, 0 when it is the whole image for want of them (or nothing showed): the cars' roof and rear lights are
 * measured against a known part only (gta2_view3d_cars.m roof_measure). */
static void opaque_part(const surf_t *t, const texrect_t *r, float f[4], uint8_t roof[3], uint8_t *roof_ok, uint8_t *part_ok) {
    f[0] = f[1] = 0, f[2] = f[3] = 1;
    if (roof_ok) *roof_ok = 0;
    if (part_ok) *part_ok = 0;
    if (!t->argb || t->argb_gen != t->gen || t->argb_w != t->w || t->argb_h != t->h) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] sprites: a texture's texels are not at hand; its sprite stands on the whole image\n");
        return;
    }
    uintptr_t k = (uintptr_t)t >> 4;
    k ^= (uintptr_t)r->x0 * 0x9E37u ^ (uintptr_t)r->y0 * 0x85EBu ^ (uintptr_t)r->w * 0xC2B3u ^ (uintptr_t)r->h * 0x27D5u;
    part_slot_t *e = &g_part[(k ^ k >> 10) & (PART_SLOTS - 1)];
    if (e->t == t && e->gen == t->gen && e->x0 == r->x0 && e->y0 == r->y0 && e->w == r->w && e->h == r->h && e->tw == t->w &&
        e->th == t->h && e->u0 == r->u0 && e->u1 == r->u1 && e->v0 == r->v0 && e->v1 == r->v1) {
        memcpy(f, e->f, sizeof e->f);
        g_ck_part_hits++;
    } else {
        int ok = opaque_scan(t, r, f);
        g_ck_part_scans++;
        *e = (part_slot_t){ t, t->gen, r->x0, r->y0, r->w, r->h, t->w, t->h, r->u0, r->u1, r->v0, r->v1, { f[0], f[1], f[2], f[3] }, { 0 }, 0,
                            (uint8_t)ok };
        g_part_used = 1;
    }
    if (part_ok) *part_ok = e->f_ok;
    if (!roof) return;
    if (!e->roof_state) roof_take(t, r, e);
    if (e->roof_state == 1) memcpy(roof, e->roof, 3), *roof_ok = 1;
}

/* A surface is going away (hle_metal_free_hook, gta2_main.c): its kept parts go. */
void gta2_view3d_forget(surf_t *s) {
    if (!g_part_used || !s) return;
    for (int i = 0; i < PART_SLOTS; i++) if (g_part[i].t == s) g_part[i].t = NULL;
}

/* The scan itself: the texels that show, their bounding box as fractions. 1 found; 0 (f untouched) nothing shows or
 * the UVs span no texel. */
static int opaque_scan(const surf_t *t, const texrect_t *r, float f[4]) {
    int x0 = r->w, y0 = r->h, x1 = -1, y1 = -1;
    for (int y = 0; y < r->h; y++)
        for (int x = 0; x < r->w; x++) {
            size_t i = (size_t)(r->y0 + y) * (size_t)t->w + (size_t)(r->x0 + x);
            if ((t->keyed && t->keyed[i]) || t->argb[i] >> 24 < 0x80) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    if (x1 < 0) return 0;
    /* texel edges to fractions of the UVs' span (the game's corners carry u0..u1, v0..v1) */
    float U0 = r->u0 * (float)t->w - (float)r->x0, U1 = r->u1 * (float)t->w - (float)r->x0;
    float V0 = r->v0 * (float)t->h - (float)r->y0, V1 = r->v1 * (float)t->h - (float)r->y0;
    if (U1 - U0 < 1e-3f || V1 - V0 < 1e-3f) return 0;
    f[0] = fmaxf(0, ((float)x0 - U0) / (U1 - U0)), f[2] = fminf(1, ((float)x1 + 1 - U0) / (U1 - U0));
    f[1] = fmaxf(0, ((float)y0 - V0) / (V1 - V0)), f[3] = fminf(1, ((float)y1 + 1 - V0) / (V1 - V0));
    return 1;
}

/* A quad's texels, from its first triangle, into the atlas at the next free
 * place: its rect there and the atlas UVs of the image's corners top-left,
 * top-right, bottom-right, bottom-left. 0 ok; -1 no image, -2 the atlas is
 * full, -3 the copy failed (each counted). */
static int atlas_put(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c, uint16_t rect[4], float uv[4][2]) {
    surf_t *t = st->tex;
    texrect_t r = tex_rect(t, a, b, c);
    int w = r.w, h = r.h;
    if (w <= 0 || h <= 0) { g_ck_noimg++; return -1; }
    if (g_full) { g_ck_skipped++; return -2; }
    if (g_ax + w > ATLAS) g_ax = 0, g_ay += g_arow + 1, g_arow = 0;   /* a texel apart: no bleeding between them */
    if (w > ATLAS || g_ay + h > ATLAS) { g_full = 1, g_ck_skipped++; return -2; }
    if (hle_metal_copy_texels(t, r.x0, r.y0, w, h, g_atlas, g_ax, g_ay)) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] capture: a sprite's texels could not be copied (%dx%d at %d,%d of %dx%d); left out\n",
                                     w, h, r.x0, r.y0, t->w, t->h);
        g_ck_copyfail++;
        return -3;
    }
    rect[0] = (uint16_t)g_ax, rect[1] = (uint16_t)g_ay, rect[2] = (uint16_t)w, rect[3] = (uint16_t)h;
    float au0 = ((float)g_ax + r.u0 * (float)t->w - (float)r.x0) / ATLAS, au1 = ((float)g_ax + r.u1 * (float)t->w - (float)r.x0) / ATLAS;
    float av0 = ((float)g_ay + r.v0 * (float)t->h - (float)r.y0) / ATLAS, av1 = ((float)g_ay + r.v1 * (float)t->h - (float)r.y0) / ATLAS;
    uv[0][0] = au0, uv[0][1] = av0, uv[1][0] = au1, uv[1][1] = av0;
    uv[2][0] = au1, uv[2][1] = av1, uv[3][0] = au0, uv[3][1] = av1;
    g_ax += w + 1;
    if (h > g_arow) g_arow = h;
    g_used_px += (uint64_t)w * (uint64_t)h;
    return 0;
}

int gta2_fps_sprite_tick(uint32_t spr, int32_t pos[3], uint16_t *angle);   /* gta2_fps.c */
static void capture(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    trace_edge(st, a, b, c);
    if (g_nspr == MAX_SPRITES) { g_full = 1, g_ck_skipped++; return; }
    v3d_sprite_t *s = &g_spr[g_nspr];
    *s = g_pend;
    s->va = g_pend_va;
    if (atlas_put(st, a, b, c, s->atlas_rect, s->uv) != 0) return;
    g_body = g_nspr++, g_body_xy[0] = a->x, g_body_xy[1] = a->y;
    texrect_t r = tex_rect(st->tex, a, b, c);
    if (s->kind == K_CAR || (s->kind == K_OBJECT && s->obj_model == V3D_SIGNAL_LAMP_KIND))
        opaque_part(st->tex, &r, s->part, s->roof, &s->roof_ok, &s->part_ok);   /* and its roof colour (a lamp bar's: its lamp's), kept with it */
    else opaque_part(st->tex, &r, s->part, NULL, NULL, NULL);
    fire_note_image(r.w, r.h);
    electro_note_image(s->fx_rel, st->tex, r.x0, r.y0, r.w, r.h);   /* the electro gun's colour, once a level */
    shots_note_image(r.w, r.h);
    float ds = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    float dt = (b->u - a->u) * (c->v - a->v) - (b->v - a->v) * (c->u - a->u);
    s->flags = (ds * dt < 0 ? V3D_MIRRORED : 0) | (st->colorkey ? V3D_KEYED : 0);
    mean_rgba(a, b, c, s->shade);
    s->blend = st->blend ? (st->srcblend | st->dstblend << 8) : 0;
    blend_note(s);
    uint32_t shape = MEM32(g_pend_va + 4);           /* the corners: see v3d_sprite_t */
    float z = (float)(((int32_t)MEM32(g_pend_va + 0x1C) + 0x80) & ~0xFF) / 16384.0f;
    for (int k = 0; k < 4; k++) {
        s->corner[k][0] = (float)(int32_t)MEM32(shape + 0x0C + 8u * (uint32_t)k) / 16384.0f;
        s->corner[k][1] = (float)(int32_t)MEM32(shape + 0x10 + 8u * (uint32_t)k) / 16384.0f;
        s->corner[k][2] = z;
    }
    /* With --fps the place and angle are blended for this draw, the corners not: they go with the sprite (v3d_spr_follow) */
    int32_t tick_q[3];
    uint16_t tick_ang;
    if (gta2_fps_sprite_tick(g_pend_va, tick_q, &tick_ang)) {
        const float tick_pos[2] = { (float)tick_q[0] / 16384.0f, (float)tick_q[1] / 16384.0f };
        v3d_spr_follow(s->corner, tick_pos, v3d_heading_of_ang16(tick_ang), s->pos, s->heading);
    }
    g_spr_bilinear = st->bilinear;
    corner_check(s, a, b, c);
    g_ck_kind[s->kind]++;
}

/* A car's second quad, on the body's corners: its own rect in the atlas and its own shade (see v3d_sprite_t). */
static void capture_over(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    v3d_sprite_t *s = &g_spr[g_body];
    if (atlas_put(st, a, b, c, s->over_rect, s->over_uv) != 0) { g_ck_over_lost++; return; }
    s->flags |= V3D_OVERLAID;
    mean_rgba(a, b, c, s->over_shade);
    over_note(s);
    g_ck_over++;
}

/* A triangle drawn inside a sprite's call: what it is, the capture done
 * (the image's texels into the atlas, a car's second image over them). */
enum { R_SHADOW, R_IMAGE, R_IMAGE2, R_OVER, R_OVER2, R_OTHER };
static int sprite_tri(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    if (hle_metal_is_sprite_shadow(st, a, b, c)) { g_ck_shadows++; return R_SHADOW; }
    if (g_state == 1 && st->tex) {
        g_pend_tex = st->tex, g_state = 2;
        capture(st, a, b, c);
        return R_IMAGE;
    }
    if (g_state == 2 && st->tex == g_pend_tex) { g_state = 3; return R_IMAGE2; }   /* the quad's other half */
    /* A car's second quad (0x004BE50B): another texture on the body's corners
     * (the same vertices, 0x66FE18), once the body is in the atlas. */
    if (g_state == 3 && g_body >= 0 && g_spr[g_body].kind == K_CAR && st->tex && st->tex != g_pend_tex &&
        a->x == g_body_xy[0] && a->y == g_body_xy[1]) {
        g_over_tex = st->tex, g_state = 4;
        capture_over(st, a, b, c);
        return R_OVER;
    }
    if (g_state == 4 && st->tex == g_over_tex) { g_state = 5; return R_OVER2; }  /* its other half */
    g_ck_other++;
    return R_OTHER;
}

/* Every triangle of the world phase: none is drawn (1). */
/* GTA2_3D_ATLAS_DUMP: the frame dumped (its tiles drawn, so that a pass is
 * drawing at the world's end for hle_metal_at_target) and its rows. */
static int g_dump_frame, g_dump_rows;
/* GTA2_3D_CHECK=trace: one frame's triangles, the world phase's and the
 * ones after it up to the next frame, and its sprite calls (a diagnostic). */
static int g_tr, g_tr_lines;
static uint64_t g_tr_frames;
static int tri_hook(const void *vst, const void *va, const void *vb, const void *vc) {
    const rstate_t *st = vst;
    const rvert_t *a = va, *b = vb, *c = vc;
    if (g_tr == 1 && g_tr_lines++ < 1500)
        fprintf(stderr, "[3d] trace tri %s state %d rhw %g %g %g z %g xy %.0f,%.0f tex %p %dx%d blend %d %d/%d key %d "
                "rgba %.2f %.2f %.2f %.2f uv %.3f,%.3f %.3f,%.3f %.3f,%.3f shadow %d\n", g_phase ? "world" : "after",
                g_state, a->rhw, b->rhw, c->rhw, a->z, a->x, a->y, (void *)st->tex, st->tex ? st->tex->w : 0,
                st->tex ? st->tex->h : 0, st->blend, st->srcblend, st->dstblend, st->colorkey, a->r, a->g, a->b, a->a, a->u,
                a->v, b->u, b->v, c->u, c->v, hle_metal_is_sprite_shadow(st, a, b, c));
    if (!g_phase) return 0;                          /* the trace frame, after the world phase: drawn */
    if (g_state == 0) {
        g_ck_tiles++, g_tile_bilinear = st->bilinear;
        if (!tile_overlay(st, a, b, c)) tint_note(a, b, c);
        return !g_dump_frame;
    }
    sprite_tri(st, a, b, c);                         /* the 3D pass draws what was captured */
    return 1;
}

/* d3ddll's quad is off the screen (sub_00E02CC0's tests, 0x00E02DDF..0x00E02E29;
 * tools/patch_gen_gta2.py): with this frame's 3D pass drawing, a quad inside a
 * sprite's draw goes on to tri_hook all the same, which captures it and keeps
 * it out of the 2D picture like every sprite in 3D. Render only: what d3ddll
 * does on the way (its texture cache, its vertex rounding in the game's quad
 * buffer, the same as for a quad on the screen) the game does not read back.
 * 0 otherwise (3D off, the top-down check, a tile, the HUD): d3ddll's own way. */
static uint64_t g_ck_offscreen;
int gta2_view3d_offscreen_kept(void) {
    if (!(g_phase && g_state > 0 && hle_metal_tri_hook == tri_hook)) return 0;
    g_ck_offscreen++;
    return 1;
}

static void sprite_done(void) {
    if (g_state == 1) g_ck_noimg++;                  /* called, but drew no quad (off the screen, say) */
    g_state = 0;
}

static void check_tick(void) {
    if (!check_on()) return;
    uint32_t t = hle_ticks_ms();
    if (!g_ck_t0) g_ck_t0 = t;
    if (t - g_ck_t0 < 5000 || !g_ck_frames) return;
    double f = (double)g_ck_frames;
    fprintf(stderr, "[3d] capture: %.0f sprites (cars %.0f, peds %.0f, objects %.0f), %.0f tiles dropped, atlas used %.1f%%\n",
            g_ck_spr / f, g_ck_kind[K_CAR] / f, g_ck_kind[K_PED] / f, g_ck_kind[K_OBJECT] / f,
            g_ck_tiles / f, g_ck_used_max);
    fprintf(stderr, "[3d] capture detail: per frame over %llu frames: %.1f sprite calls, %.1f copies, %.1f shadows dropped, "
            "%.1f car images composited (%.1f left out), %.1f other sprite triangles dropped, %.1f calls without a quad, %.1f skipped (atlas full), %.1f copies failed; "
            "types 2..8: %.1f %.1f %.1f %.1f %.1f %.1f %.1f, other %.1f; opaque parts %.1f kept, %.1f scanned\n",
            (unsigned long long)g_ck_frames, g_ck_calls / f, g_ck_spr / f, g_ck_shadows / f, g_ck_over / f, g_ck_over_lost / f, g_ck_other / f, g_ck_noimg / f,
            g_ck_skipped / f, g_ck_copyfail / f, g_ck_types[2] / f, g_ck_types[3] / f, g_ck_types[4] / f, g_ck_types[5] / f,
            g_ck_types[6] / f, g_ck_types[7] / f, g_ck_types[8] / f, (g_ck_types[0] + g_ck_types[1] + g_ck_types[9]) / f,
            g_ck_part_hits / f, g_ck_part_scans / f);
    g_ck_t0 = t, g_ck_frames = g_ck_spr = g_ck_tiles = g_ck_shadows = g_ck_other = g_ck_noimg = g_ck_skipped = 0;
    g_ck_copyfail = g_ck_calls = g_ck_over = g_ck_over_lost = g_ck_part_hits = g_ck_part_scans = 0, g_ck_used_max = 0;
    memset(g_ck_kind, 0, sizeof g_ck_kind), memset(g_ck_types, 0, sizeof g_ck_types);
}

/* GTA2_3D_ATLAS_DUMP=FILE.ppm: once, a frame's atlas (its used rows) over
 * magenta where it is transparent, from the GPU after the frame's copies (a
 * diagnostic: hle_metal_at_target, when a pass is drawing). */
static void dump_atlas(void *cmdbuf, void *color, const uint32_t bits[4]) {
    (void)color, (void)bits;
    const char *path = getenv("GTA2_3D_ATLAS_DUMP");
    int h = g_dump_rows;
    g_dump_rows = 0;                                 /* called */
    if (!path || h <= 0 || !g_atlas) return;
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLBuffer> buf = [[g_atlas device] newBufferWithLength:(NSUInteger)ATLAS * 4 * (NSUInteger)h options:MTLResourceStorageModeShared];
    id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
    [b copyFromTexture:g_atlas sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(ATLAS, (NSUInteger)h, 1)
              toBuffer:buf destinationOffset:0 destinationBytesPerRow:ATLAS * 4 destinationBytesPerImage:(NSUInteger)ATLAS * 4 * (NSUInteger)h];
    [b endEncoding];
    char *file = strdup(path);
    int n = g_nspr;
    [c addCompletedHandler:^(id<MTLCommandBuffer> done) {
        (void)done;
        FILE *f = fopen(file, "wb");
        if (f) {
            const uint8_t *px = buf.contents;
            fprintf(f, "P6\n%d %d\n255\n", ATLAS, h);
            for (size_t i = 0; i < (size_t)ATLAS * (size_t)h; i++) {
                const uint8_t *q = px + 4 * i;                   /* B G R A */
                unsigned a = q[3];
                uint8_t rgb[3] = { (uint8_t)((q[2] * a + 255 * (255 - a)) / 255), (uint8_t)(q[1] * a / 255),
                                   (uint8_t)((q[0] * a + 255 * (255 - a)) / 255) };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
            fprintf(stderr, "[3d] atlas dump: %d sprites (%d rows) written to %s\n", n, h, file);
        }
        [buf release];
        free(file);
    }];
}

static void atlas_free(void) {
    [g_atlas release];
    g_atlas = nil;
}

/* ---- the city: the map's faces and the style's tiles, drawn on the GPU ----
 *
 * The map is [[0x662C08]] (v3d_dmap_from_guest). In every world tick (the
 * tick counter at 0x5E5BF8, as gta2_replay.c reads it) each 16x16 chunk's
 * hash is taken (v3d_chunk_hash), spread over the tick's draws
 * (v3d_sweep_next: a quarter a draw at --fps 120, every chunk by the next
 * tick's first draw at the latest), and a chunk whose hash changed has its
 * vertices made again; a new map pointer or another level (the byte at
 * 0x5EC070+0x403, which sub_0045E550 returns as the level's number) makes
 * them all again, the old buffers released. Leaving the game releases them too.
 *
 * The tiles: sub_004C3040 registers tiles 0..1023 with d3ddll (0x004C3083,
 * call [0x5952E4]: 64, 64, pixels, palette). Their pixels come from
 * sub_004C2EB0: [style+0x3C] + ((tile & ~3) * 64 + (tile & 3)) * 64, rows
 * 256 bytes apart (four tiles side by side in 64 KB pages); [style+0x3C] is
 * the TILE chunk's 64 KB-aligned copy (sub_004BFAD0 after the tag "TILE",
 * 0x00575498, at 0x004C06FB). The palette is sub_004BF530: the word
 * [[style+0x28] + 2 * tile], PALX (sub_004BFB80 after "PALX", 0x005754B0),
 * the physical palette: a tile's virtual palette is its own number (PALB's
 * tile range comes first). The physical palettes are PPAL, [style+0x2C]
 * (sub_004BFB50 after "PPAL", 0x005754A8), in the file's layout: pages of 64
 * palettes, colour c of palette p at (p / 64) * 65536 + c * 256 + (p % 64) *
 * 4, as B, G, R. The tile count is PALB's first word, [[style+0x10]]
 * (sub_004BFF20 keeps PALB's raw counts there, 0x004BFF4F). Index 0 is
 * transparent (alpha 0): only the flat faces are drawn with it cut (alpha
 * test), the others take its colour, as the game draws them. CHECKED: the
 * side drawer adds draw flag 0x80 only for the flat bit (sub_0046C2C0,
 * 0x0046C79D; the base flags at 0x5930D4 hold none), d3ddll blends only
 * for 0x180/0x200 (sub_00E02960), its alpha test is off (0x00E01B12) and
 * no tile triangle has the colour key on (the top-down check counts them),
 * and its upload gives index 0 the palette colour (0x00E062E1). In ste's
 * station (r9) the game shows a non-flat lid's index-0 texels as dark
 * stripes; cutting them there left 4.2% of the picture with no 3D face. The style
 * pointer is [0x670684], as gta2_hd.c reads it.
 *
 * The camera of the top-down check is the game's own projection, from the
 * block renderer's vertex projection sub_0046BC70 (checked in the lift): a
 * vertex x, y, z (blocks) of the render camera [0x5E3CC4] at +0x98, +0x9C,
 * +0xA0 (Q14) goes to the screen at sx = [cam+0x70] + (x - camx) * S / d,
 * sy = [cam+0x74] + (y - camy) * S / d, rhw 1 / d, with d = 8 - z + camz
 * (0x0046BC9E: [0x573C98] = 8.0 less z, plus +0xA0; 0x0046BCBD: [0x56E3D4]
 * = 1.0 over it) and S = [cam+0x60] (Q14, sub_0041E7A0's W * zoom) for x and
 * y both (0x0046BCD0, 0x0046BD06). sub_0046BBF0 takes x - camx and y - camy
 * (+0x98, +0x9C) for the lights. */
typedef struct { float p[3]; float uv[2]; uint32_t info; } v3d_vert_t;   /* the shaders' V */
typedef struct { float vp[16]; float eye[4], fog[4], sky[4], lid[4], side[4], misc[4], tint[4], ao[4], tone[4], fog3[4]; } v3d_uni_t;   /* ...and U */
_Static_assert(sizeof(v3d_uni_t) == 16 * 4 + 10 * 16, "v3d_uni_t is V3D_MSL_U: a float4x4 and ten float4, byte for byte");
_Static_assert(sizeof(v3d_uni_t) <= 256, "the cars, effects, people, shadows and coronas keep a copy of U in 256 bytes");
#define DMAP_PTR_VA 0x00662C08u
#define STYLE_VA 0x00670684u
#define FRONT_VA 0x005EC070u                         /* +0x403: the level's number (sub_0045E550) */
#define TICK_VA 0x005E5BF8u
#define RENDER_CAM_VA 0x005E3CC4u
#define NCHUNK V3D_NCHUNK
static float g_fog[2] = { 20.0f, 40.0f };           /* blocks: the city's fog, start and end, F10's "3D distance" (v3d_dist_fog) */
int gta_menu_gta2_dist3d(void);                      /* gta_menu.c: 0 near, 1 far, 2 farther */
#define FOVY 60.0f
/* The light levels, calibrated by the top-down check (GTA2_3D_CHECK=topdown
 * prints each face class's game shade as a fraction of a level-0 lid's).
 * Lids: level 3 measured 0.60 in wil (1.8% of the picture, steady); levels
 * 1 and 2 never showed in the three cities' views, so they stay on the line
 * from 1.0 to the measured 0.60 (0.87, 0.73); ste's one reading of level 3
 * (1.01, 0.3% of the picture, the camera still moving) is not taken.
 * Sides: the game has no fixed shade per side. Its vertex light falls on a
 * wall by where the wall stands, not by which way it faces: steady readings
 * ran left 0.95..1.32, right 0.58..0.80, top 0.56..0.63, bottom 0.60..0.90
 * of the lid. A 3D view needs walls that read as walls, so these are the
 * readings' middles, held fixed: left 1.0, right 0.7, top 0.6, bottom 0.75. */
static float g_lid_light[4] = { 1.0f, 0.87f, 0.73f, 0.60f };
static float g_side_shade[4] = { 1.0f, 0.7f, 0.6f, 0.75f };   /* left, right, top, bottom */
static const float k_sky[3] = { 0.48f, 0.55f, 0.62f };      /* the fog's colour by day: the level's ambient scales it */
/* The scene light is gta2_lighting.c's gta2_light_ambient (d3ddll's [0xE10838] over 255). Read twice a frame:
 * - classic_sky_update, at the frame's start (gta2_view3d_draw_begin), for the classic sky and fog: k_sky times it,
 *   the read and formula of before the GTA III sky, so "3D sky" at classic is exactly that picture (the sky plan's
 *   ruling K13). There the value is always the HUD's 1.0: the HUD's sub_004C6DA0 (called at 0x004CA450) puts it back
 *   every frame while the lighting is on, and the world's draw sets the level's ambient only later, through
 *   sub_0045A5A0 -> sub_00472110 (0x0045A5FA). So the classic colour is k_sky.
 * - scene_update, at the world's end (gta2_view3d_draw_end, 0x0045A619), for the GTA III sky only: g_scene, the
 *   level's own light there, 0.30 in wil, ste and bil with the lighting on and 1.00 with it off (the sky plan's Task
 *   1). gta2_world_drawn, and so city_pass, runs straight after at the same address (tools/patch_gen_gta2.py). The game's
 *   light of it (g3s_game_light) drives h1, the tone, GTA III's fog and the coronas' brightness, never the classic sky. */
extern float gta2_light_ambient(void);
/* gta2_hd.c: the HD pack on; a tile's scale in it (0 none); its image, if the
 * pack's indices are the tile's (1; 0 none, -1 refused). */
extern int gta2_hd_on(void);
extern int gta2_hd_tile_scale(uint32_t tile);
extern int gta2_hd_tile_image(uint32_t tile, const uint8_t idx[64 * 64], int *side, const uint8_t **rgba);
static float g_sky[3] = { 0.48f, 0.55f, 0.62f };
static void classic_sky_update(void) {
    float a = gta2_light_ambient();
    for (int i = 0; i < 3; i++) g_sky[i] = k_sky[i] * a;
    static float said = -1;
    if (fabsf(a - said) > 0.02f) {
        said = a;
        fprintf(stderr, "[3d] sky: the scene's ambient %.2f (d3ddll's [0xE10838] %.0f of 255): sky and fog %.3f %.3f %.3f\n",
                a, a * 255.0f, g_sky[0], g_sky[1], g_sky[2]);
    }
}
static float g_scene = 1.0f;                         /* the scene light at the world's end, for the GTA III sky only */
static void scene_update(void) {
    g_scene = gta2_light_ambient();
    static float said = -1;
    if (fabsf(g_scene - said) > 0.02f) {
        said = g_scene;
        fprintf(stderr, "[3d] sky: the scene light at the world's end %.2f (d3ddll's [0xE10838] %.0f of 255): the game's light %.2f "
                        "for the GTA III sky\n", g_scene, g_scene * 255.0f, g3s_game_light(g_scene));
    }
}

typedef struct { uint64_t hash; int have; id<MTLBuffer> vb; uint32_t nopaque, none, nalpha, nwater; } chunk_t;   /* opaque, flat one-sided, flat both sides, water: the vertices in that order */
static chunk_t g_ch[NCHUNK];
static v3d_dmap_t g_map;
static uint32_t g_dmap_va;
static uint32_t g_dmap_key[4];                       /* the map's column words and blocks: pointers and counts, as read */
static int g_level = -1, g_map_live;
static v3d_sweep_t g_sweep;                          /* the change check's round (v3d_sweep_next) */
static uint64_t g_map_faces;
static id<MTLTexture> g_tiles;                       /* 64x64 x 1024, BGRA8, mipmapped */
static uint32_t g_tiles_key[5];                      /* style, TILE, PALX, PPAL, level it was made from */
static int g_tiles_mips;                             /* its upload and mip levels to be made, in the next pass */
static id<MTLTexture> g_tiles_stage;                 /* ...from here (shared) */
/* An HD pack's tiles (gta2_hd.c), when one is on and has tiles of the style
 * in memory: a second array of g_hd_n slices, g_hd_side square, mipmapped;
 * g_hd_slice[tile] is the tile's slice + 1 (0: the original's). The vertex
 * shader takes that table at buffer 3. */
static id<MTLTexture> g_tiles_hd, g_tiles_hd_stage;
static int g_hd_n, g_hd_side;
static uint16_t g_hd_slice[V3D_TILES];
/* The game's tile animation (gta2_view3d_tiles.h): the tile each map tile is
 * drawn as this frame, read from [[0x670684]+0x40] at the frame's start; the
 * vertex shader takes it at buffer 2. */
static uint16_t g_anim[V3D_TILES];
static MTLCullMode g_cull = MTLCullModeBack;         /* GTA2_3D_CULL=front|none: a diagnostic of the winding */
static id<MTLRenderPipelineState> g_pp[2][2];        /* [check: with the class target][alpha test] */
static id<MTLRenderPipelineState> g_water_pp;        /* the water with GTA III's water_old (gta2_view3d_water.h); nil: its tiles */
static id<MTLRenderPipelineState> g_mask_pp, g_shade_pp;
static id<MTLComputePipelineState> g_cmp_pp;
static id<MTLDepthStencilState> g_ds_on, g_ds_off, g_ds_test;   /* test and write; neither; test only */
static id<MTLDepthStencilState> g_ds_behind;         /* only where something nearer was drawn, not written: the arrows through walls */
static id<MTLRenderPipelineState> g_spr_pp[2];       /* what moves, solid: [check: with the class target] */
static id<MTLFunction> g_spr_vs, g_spr_bfs, g_spr_afs;   /* ...blended: a pipeline per blend state the game uses, made as met
                                                         (g_spr_afs where the destination is ONE: light added, no tone) */
#define SPR_BLENDS 8
static struct { int used, key; id<MTLRenderPipelineState> p; } g_spr_bp[SPR_BLENDS];   /* p nil: could not be made */
static id<MTLSamplerState> g_smp[2][2];              /* [bilinear][mipmapped] */
static id<MTLTexture> g_depth, g_ck_color, g_ck_id, g_ck_depth, g_ck_shade, g_ck_shade_b;
static int g_city = 0;                               /* 1 made, -1 could not be */
static int g_city_live;                              /* the level's map, tiles or targets may be held: city_free has work */
/* The city can be drawn or checked this frame: made, with the level's map and
 * tiles. Without them the 2D world is drawn and kept (gta2_view3d_draw_begin
 * sets no hook), and the 3D pass does nothing. */
static int city_ready(void) { return g_city > 0 && g_map_live && g_tiles; }
static v3d_cam_t g_cam;
static int g_cam3_ok;                                /* the last frame's camera was GTA III's, on the ped on foot */
static float g_cam3_yaw;                             /* ...and the heading it showed (g_cam.yaw), for the translator */
static double g_cam_t = -1;                          /* the game time the camera was last moved at (s), -1 none */
/* The view rectangle the game drew this frame by (blocks: x0, x1, y0, y1),
 * widened or not, for the sprites' fade (see "the live camera" below). */
static float g_draw_rect[4];
static int g_draw_rect_ok;
/* ...and the game's own two, as it left them before the widening (blocks): its view (+0x78..+0x84) and that view with
 * its margin (+0x20..+0x2C), the live area's measure (fade_sprites). */
static float g_game_view[4], g_game_margin[4];
static double g_game_t;                              /* the game time this draw shows (s): see game_time() below */
#define FADE_BAND 1.5f                               /* blocks: the sprites fade out over the rectangle's last 1.5 */

static int topdown_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "topdown");
    return on;
}

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }

/* The level's name for the log: a "....gmp" in the frontend's object if one
 * is there, else its number. */
static const char *level_name(char *buf, size_t n) {
    const uint8_t *p = (const uint8_t *)hle_ptr(FRONT_VA);
    for (int i = 4; i < 0x800; i++) {
        if ((p[i] | 0x20) == 'g' && (p[i + 1] | 0x20) == 'm' && (p[i + 2] | 0x20) == 'p' && p[i - 1] == '.') {
            int s = i - 1;
            while (s > 0 && p[s - 1] >= 0x21 && p[s - 1] < 0x7F && i - s < 40) s--;
            int k = 0;
            for (int j = s; j < i + 3 && k + 1 < (int)n; j++) buf[k++] = (char)p[j];
            buf[k] = 0;
            return buf;
        }
    }
    snprintf(buf, n, "level %u", MEM8(FRONT_VA + 0x403));
    return buf;
}

/* GTA III's radar: its map, GTA2's city from above (spec stage 4, gta2_view3d_radar.h). The squares to draw again are
 * marked here, by map_free (all) and map_update (each chunk made again); radar_map_update draws them. */
static v3d_radar_dirty_t g_radar_dirty;

/* ---- the map's chunks ---- */
static void chunk_free(chunk_t *c) { [c->vb release]; memset(c, 0, sizeof *c); }
static void map_free(void) {
    for (int i = 0; i < NCHUNK; i++) chunk_free(&g_ch[i]);
    v3d_radar_dirty_all(&g_radar_dirty);             /* another map: the radar's hidden until every square is drawn anew */
    memset(&g_map, 0, sizeof g_map);
    g_dmap_va = 0, g_level = -1, g_map_live = 0, g_map_faces = 0;
    memset(&g_sweep, 0, sizeof g_sweep);
}

static void props_level(void);
static v3d_face_t *g_faces;
static size_t g_faces_cap;
static v3d_vert_t *g_verts;
static size_t g_verts_cap;
/* A vertex's info (the shaders' V, gta2_view3d_shaders.metal.h): bits 0-15 the face's, 16-23 its ambient occlusion
 * marks and, on a marked face only, 24-25 the face's corner the vertex is (0..3); an unmarked face's is as before. */
static uint32_t face_info(const v3d_face_t *f) {
    return (uint32_t)f->tile | (uint32_t)(f->light & 3) << 10 | (uint32_t)(f->kind & 7) << 12 | (uint32_t)(f->flat & 1) << 15 |
           (uint32_t)f->ao << 16;
}
static v3d_vert_t *put_face(v3d_vert_t *o, const v3d_face_t *f) {
    static const int T[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
    int tri = !memcmp(f->p[3], f->p[2], sizeof f->p[2]);   /* a triangle repeats its last corner */
    uint32_t info = face_info(f);
    for (int t = 0; t < (tri ? 1 : 2); t++)
        for (int k = 0; k < 3; k++, o++) {
            int i = T[t][k];
            memcpy(o->p, f->p[i], sizeof o->p), memcpy(o->uv, f->uv[i], sizeof o->uv);
            o->info = f->ao ? info | (uint32_t)i << 24 : info;
        }
    return o;
}

/* ---- the water: the map's ANIM records, as the game keeps them (gta2_view3d_water.h) ---- */
/* CHECKED in the lift (src/recomp/gen_gta2):
 * - The map object is [0x662C08]: the level load sub_0045B470 calls the map loader sub_00464990 with ecx =
 *   [0x662C08] (0x0045B4BF..0x0045B4C6), whose chunk loop hands each chunk to sub_00464890 with the same ecx
 *   (0x004649E5); its DMAP reader sub_004646A0 puts the DMAP at [map+0] (0x004646C4), the [[0x662C08]] map_update reads.
 * - ANIM: sub_00464890 sends it to sub_00464670 (0x00464922), which allocates the chunk's bytes by sub_004059B0
 *   (malloc), keeps the pointer at [map+0x340] (0x00464681), fills it by sub_00402FB0 and parses it by sub_00464550
 *   (0x00464695). It lives with the map: the map's teardown sub_00464B30 frees it with the DMAP and zeroes the pointer
 *   (0x00464C0F..0x00464C28); the map's constructor sub_00464A40 zeroes it (0x00464A86).
 * - Its byte length is not kept: sub_00464670 hands the chunk's size, a stack argument, to sub_00464550 (ebx,
 *   0x00464551) and nothing stores it ([map+0x344] and [map+0x348] are other chunks' counts).
 * - So the end is told by the game's animation objects. The level's setup sub_0045C4D0 makes the pool [0x671C0C]
 *   (sub_004C35A0, 0x0045CA8E) with the map object, and its teardown sub_0045D3D0 deletes it (sub_0045AB10 ->
 *   sub_004C3650, 0x0045D603): one pool a level. It holds 50 objects of 0x18 bytes from +8 (sub_004C34B0; 0x4BC bytes
 *   with the count at +0x4B8), each made with +0xC = 0 (sub_004C33A0). sub_00464550 calls sub_004C3470 for each
 *   record (0x0046456D), which takes an object (sub_004C3380: from the free list [pool+0] to the in-use list [pool+4],
 *   linked through +0x14) and fills it from the record (sub_004C32A0: +0xC the record's address at 0x004C32A4, +0x10
 *   its base tile). A finished animation (its repeat counted down to 0, sub_004C3300; 0 repeats for ever, as every
 *   record of wil, ste and bil does) is only moved back to [pool+0] by the tick sub_004C3500: its +0xC stays. The
 *   class's other writers of +0xC store 0: a script's animation (sub_004C3430 -> sub_004C33F0, 0x004C341C), the
 *   constructor (0x004C33BB) and destructor (0x004C33D2).
 * So every slot of the pool with +0xC set is one of this level's records, running or finished: N of them, the buffer's
 * length the end of the last, and the buffer parsed whole (v3d_anim_bases) must give exactly those N records, each
 * object's base among them. One gap stays: a finished record at the end whose object a script took again (+0xC 0)
 * leaves the end short. So the closing check: the bytes after the end must not read as one more record (a base and
 * frames in 1..991, at least one frame, inside the 64K bound); if they do, the end is not known and there is no
 * table (the water is drawn as tiles, said), never a table short of a record. Read only, every read through
 * guest_read. */
#define ANIM_POOL_VA 0x00671C0Cu
#define ANIM_POOL_BYTES 0x4BCu
#define ANIM_OBJS 50
#define ANIM_OBJ_BYTES 0x18u
#define ANIM_MAX_BYTES 0x10000u                     /* a sanity bound on the buffer: bil's is 1276 bytes */
#define WATER_LOG_TILE 608                           /* the cities' water tile: every water face of wil, ste and bil */
static int guest_read(uint32_t va, void *out, size_t n);
static uint8_t g_water[V3D_TILES];                   /* 1: the base of one of the map's ANIM records */
static uint64_t g_water_faces, g_water_log_tile;    /* faces chunk_build found water (all; of WATER_LOG_TILE) */
static int g_water_n = -1;                           /* water_tiles_read's result at the map's build, and its source */
static char g_water_src[160];
static uint32_t rd32(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
/* -1 with out all 0 and the reason in src. */
__attribute__((format(printf, 4, 5)))
static int water_none(uint8_t out[V3D_TILES], char *src, size_t n, const char *why, ...) {
    va_list ap;
    va_start(ap, why), vsnprintf(src, n, why, ap), va_end(ap);
    memset(out, 0, V3D_TILES);
    return -1;
}
/* 1 if the guest bytes at va, within room bytes, read as an ANIM record: a base and its frames in 1..991 (the map's
 * tiles; every record of the game's maps is), at least one frame. Bytes not mapped are no record. */
static int anim_record_at(uint32_t va, uint32_t room) {
    uint8_t h[6];
    uint8_t fr[2 * 255];
    if (room < sizeof h || guest_read(va, h, sizeof h) != 0) return 0;
    unsigned b = h[0] | (unsigned)h[1] << 8, len = h[4];
    if (b < 1 || b >= 992 || len < 1 || sizeof h + 2 * len > room || guest_read(va + 6, fr, 2 * len) != 0) return 0;
    for (unsigned i = 0; i < len; i++) {
        unsigned t = fr[2 * i] | (unsigned)fr[2 * i + 1] << 8;
        if (t < 1 || t >= 992) return 0;
    }
    return 1;
}
/* g_water's table from the map's ANIM records (above): the records, or -1 with out all 0. src gets the source read,
 * or the reason there is none. */
static int water_tiles_read(uint8_t out[V3D_TILES], char *src, size_t n) {
    memset(out, 0, V3D_TILES);
    uint32_t map = 0, buf = 0, pool = 0;
    if (guest_read(DMAP_PTR_VA, &map, 4) != 0 || !map) return water_none(out, src, n, "no map at [0x662C08]");
    if (guest_read(map + 0x340, &buf, 4) != 0 || !buf) return water_none(out, src, n, "no buffer at [map %08X + 0x340]", map);
    if (guest_read(ANIM_POOL_VA, &pool, 4) != 0 || !pool) return water_none(out, src, n, "no animation pool at [0x671C0C]");
    uint8_t p[ANIM_POOL_BYTES];
    if (guest_read(pool, p, sizeof p) != 0) return water_none(out, src, n, "the pool %08X is not readable", pool);
    uint32_t end = 0;
    int recs = 0;
    uint16_t base[ANIM_OBJS];
    for (int k = 0; k < ANIM_OBJS; k++) {            /* every slot, in use or free */
        const uint8_t *o = p + 8 + k * ANIM_OBJ_BYTES;
        uint32_t rec = rd32(o + 0xC);
        if (!rec) continue;                          /* never a record's, or a script's animation */
        uint8_t hdr[6];
        if (rec < buf || rec - buf >= ANIM_MAX_BYTES || guest_read(rec, hdr, sizeof hdr) != 0)
            return water_none(out, src, n, "an animation's record %08X is not in [map+0x340] %08X", rec, buf);
        uint32_t e = rec - buf + 6 + 2 * (uint32_t)hdr[4];
        end = e > end ? e : end;
        base[recs++] = (uint16_t)(o[0x10] | o[0x11] << 8);
    }
    if (!recs) return water_none(out, src, n, "no animation object points into [map+0x340] %08X", buf);
    if (end > ANIM_MAX_BYTES) return water_none(out, src, n, "the records end past %u bytes", ANIM_MAX_BYTES);
    if (anim_record_at(buf + end, ANIM_MAX_BYTES - end))
        return water_none(out, src, n, "a record may follow the %d the pool knows, at [map+0x340] %08X + %u: the length is not "
                          "kept", recs, buf, end);
    uint8_t *a = malloc(end);
    if (!a) return water_none(out, src, n, "no memory for %u bytes", end);
    int ok = guest_read(buf, a, end) == 0, got = ok ? v3d_anim_bases(a, end, out) : -1;
    free(a);
    if (!ok) return water_none(out, src, n, "[map+0x340] %08X is not readable for %u bytes", buf, end);
    if (got != recs)
        return water_none(out, src, n, "%u bytes at [map+0x340] parse to %d records, %d animation objects point there", end, got, recs);
    for (int i = 0; i < recs; i++)
        if (base[i] >= V3D_TILES || !out[base[i]])
            return water_none(out, src, n, "an animation object's base tile %u is no record's", base[i]);
    snprintf(src, n, "[[0x662C08]+0x340] %08X (sub_00464670), %u bytes ended by [0x671C0C]'s %d objects, no record after",
             buf, end, recs);
    return recs;
}

/* The ambient occlusion of the map's corners (v3d_face_t.ao), drawn under --ao and Remastered: map_update follows
 * gta2_present_ao3d each draw, and makes every chunk again when it turns on or off. */
static int g_ao_marks;                               /* the chunks were made with their marks */
static float g_ao_strength, g_ao_radius;             /* gta2_present_ao3d's, read by map_update */
static uint64_t g_ao_marked, g_ao_out;               /* the faces chunk_build made with a mark, and those the rule leaves out */

static int chunk_build(int ci) {
    chunk_t *c = &g_ch[ci];
    int cx = ci % 16, cy = ci / 16;
    void *sctx;                                      /* the faces the street props replace (gta2_view3d_props.h), else none */
    v3d_face_skip_fn skip = gta2_view3d_props_skip(&sctx);
    size_t n = v3d_chunk_faces_skip(&g_map, cx, cy, skip, sctx, NULL, 0);
    if (n > g_faces_cap) {
        free(g_faces);
        g_faces_cap = n + n / 2;
        g_faces = malloc(sizeof *g_faces * g_faces_cap);
        if (!g_faces) { g_faces_cap = 0; return -1; }
    }
    v3d_ao_t ao = { .on = g_ao_marks };              /* the marks only with a real buffer: they count the faces written */
    n = v3d_chunk_faces_ao(&g_map, cx, cy, skip, sctx, &ao, g_faces, n);
    g_ao_marked += ao.marked, g_ao_out += ao.out;
    if (6 * n > g_verts_cap) {
        free(g_verts);
        g_verts_cap = 6 * n + 3 * n;
        g_verts = malloc(sizeof *g_verts * g_verts_cap);
        if (!g_verts) { g_verts_cap = 0; return -1; }
    }
    v3d_vert_t *o = g_verts;
    for (int pass = 0; pass < 4; pass++) {            /* opaque, flat one-sided (cut), flat both sides (cut), then the water */
        v3d_vert_t *start = o;
        for (size_t i = 0; i < n; i++) {
            const v3d_face_t *f = &g_faces[i];
            if (f->tile >= 992 || f->tile == 0) continue;   /* 992-1022 the engine's own; 0 none */
            int water = v3d_face_water(f, g_water);  /* never flat: out of the other three passes, opaque in its own */
            int cls = water ? 3 : !f->flat ? 0 : f->two_sided ? 2 : 1;
            if (cls != pass) continue;
            if (water) g_water_faces++, g_water_log_tile += f->tile == WATER_LOG_TILE;
            o = put_face(o, f);
        }
        uint32_t k = (uint32_t)(o - start);
        if (pass == 0) c->nopaque = k; else if (pass == 1) c->none = k; else if (pass == 2) c->nalpha = k; else c->nwater = k;
    }
    [c->vb release], c->vb = nil;
    size_t bytes = (size_t)(o - g_verts) * sizeof *g_verts;
    if (bytes) {
        id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
        c->vb = [dev newBufferWithBytes:g_verts length:bytes options:MTLResourceStorageModeShared];
        if (!c->vb) { c->nopaque = c->none = c->nalpha = c->nwater = 0; return -1; }
    }
    g_map_faces += n;
    return 0;
}

/* Each draw: the chunks of this draw's share of the tick's round (v3d_sweep_next) whose hash changed made again;
 * the whole map on a new map or level, or when the corners' ambient occlusion turns on or off. With it on, a changed
 * chunk's 8 neighbours are made again too (their marks read its blocks); the worst chunk with its neighbours takes
 * under 0.5 ms in wil, ste and bil (the map test), so they are made in the same draw. */
static void map_update(void) {
    gta2_present_ao3d(&g_ao_strength, &g_ao_radius);
    int ao_want = g_ao_strength > 0;
    uint32_t gmap = MEM32(DMAP_PTR_VA), dmap = gmap ? MEM32(gmap) : 0;   /* [[0x662C08]]: sub_004653C0 takes esi = [ecx], ecx = [0x662C08] */
    int level = MEM8(FRONT_VA + 0x403);
    if (!dmap) { if (g_map_live) map_free(); return; }
    /* A level change can keep [[0x662C08]] and the level byte (wil to bil
     * through the menu, work/t5/r17): the column words and blocks it points
     * to, and their counts, say whether g_map still describes this map. */
    uint32_t key[4] = { MEM32(dmap + 0x40008), MEM32(dmap + 0x4000C), MEM32(dmap + 0x40000), MEM32(dmap + 0x40004) };
    int all = dmap != g_dmap_va || level != g_level || !g_map_live || memcmp(key, g_dmap_key, sizeof key);
    uint32_t tick = MEM16(TICK_VA);
    int range[2][2], nrange = all ? 0 : v3d_sweep_next(&g_sweep, tick, range);
    double t0 = now_s();
    if (all) {
        map_free();
        if (v3d_dmap_from_guest(dmap, &g_map) != 0) {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] map: [[0x662C08]] = %08X has no column words or blocks; no city, the world is drawn in 2D\n", dmap);
            memset(g_water, 0, sizeof g_water), g_water_n = -1;   /* no map: no water table left from the last one */
            snprintf(g_water_src, sizeof g_water_src, "no map to read it with");
            return;
        }
        g_dmap_va = dmap, g_level = level, g_map_live = 1;
        gta2_view3d_sky_new_level();                 /* the sky's once-a-level lines */
        memcpy(g_dmap_key, key, sizeof key);
        g_water_n = water_tiles_read(g_water, g_water_src, sizeof g_water_src);   /* before any chunk_build */
        g_water_faces = g_water_log_tile = 0;
        g_ao_marked = g_ao_out = 0;
        v3d_sweep_done(&g_sweep, tick);
        nrange = 1, range[0][0] = 0, range[0][1] = NCHUNK;
    }
    static uint8_t need[NCHUNK];
    int changed = 0, rebuilt = 0, failed = 0;
    memset(need, 0, sizeof need);
    for (int k = 0; k < nrange; k++)
        for (int i = range[k][0]; i < range[k][1]; i++) {
            uint64_t h = v3d_chunk_hash(&g_map, i % 16, i / 16);
            if (g_ch[i].have && g_ch[i].hash == h) continue;
            g_ch[i].hash = h, g_ch[i].have = 1, need[i] = 1, changed++;
        }
    if (ao_want != g_ao_marks) {                     /* every chunk made again, with its marks or without */
        g_ao_marks = ao_want, g_ao_marked = g_ao_out = 0;
        memset(need, 1, sizeof need);
        if (g_ao_marks)
            fprintf(stderr, "[3d] ambient occlusion: corners on at %.2f over %.2f blocks\n", g_ao_strength, g_ao_radius);
        else
            fprintf(stderr, "[3d] ambient occlusion: corners off\n");
    }
    if (g_ao_marks && changed && !all) v3d_chunks_grow(need);   /* before the props: theirs come on top */
    /* the street props (gta2_view3d_props.h): placed anew on a new map or a changed chunk, the option followed; the
     * chunks whose hidden faces that changed are made again too (a lamp's pole can stand in a chunk not changed) */
    int props = gta2_view3d_props_map(&g_map, all ? 2 : changed ? 1 : 0, need);
    for (int i = 0; i < NCHUNK; i++)
        if (need[i]) {
            if (chunk_build(i) != 0) failed++;
            rebuilt++;
            v3d_radar_dirty_mark(&g_radar_dirty, i);   /* its square of the radar's map drawn again */
        }
    if (failed) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] map: %d chunks could not be made (no memory); left out\n", failed);
    }
    char name[64];
    if (all) {
        uint64_t v = 0, w = 0;
        for (int i = 0; i < NCHUNK; i++) v += g_ch[i].nopaque + g_ch[i].none + g_ch[i].nalpha + g_ch[i].nwater, w += g_ch[i].nwater;
        fprintf(stderr, "[3d] map: rebuilt for %s: %llu faces, %llu triangles in %d chunks (%llu of them water), %.1f ms, "
                "corners: %llu marked, %llu left out\n", level_name(name, sizeof name), (unsigned long long)g_map_faces,
                (unsigned long long)(v / 3), NCHUNK, (unsigned long long)(w / 3), (now_s() - t0) * 1000.0,
                (unsigned long long)g_ao_marked, (unsigned long long)g_ao_out);
        props_level();                               /* GTA2_3D_CHECK=props */
        /* g_anim as a builder sees it: map_update runs before the frame's anim_update (the spec's builder check) */
        static int said_none;
        if (g_water_n >= 0)
            fprintf(stderr, "[3d] water: the map's ANIM from %s: %d records; %llu water faces (%d: %llu); g_anim[%d] = %u at the "
                    "build\n", g_water_src, g_water_n, (unsigned long long)g_water_faces, WATER_LOG_TILE,
                    (unsigned long long)g_water_log_tile, WATER_LOG_TILE, g_anim[WATER_LOG_TILE]);
        else if (!said_none)
            said_none = 1, fprintf(stderr, "[3d] water: no ANIM (%s); the water is drawn as tiles\n", g_water_src);
    } else if (rebuilt) {
        fprintf(stderr, "[3d] map: %d chunk%s changed at tick %u, made again in %.2f ms%s\n", rebuilt, rebuilt == 1 ? "" : "s",
                tick, (now_s() - t0) * 1000.0, props ? " (with the street props' chunks)" : "");
    }
}

/* ---- the tiles ---- */
static void tiles_free(void) {
    [g_tiles release], g_tiles = nil, memset(g_tiles_key, 0, sizeof g_tiles_key);
    [g_tiles_hd release], g_tiles_hd = nil, [g_tiles_hd_stage release], g_tiles_hd_stage = nil;
    g_hd_n = g_hd_side = 0, memset(g_hd_slice, 0, sizeof g_hd_slice);
}
/* n bytes of guest memory at va, checked (a page not mapped is not read): 0 ok. */
static int guest_read(uint32_t va, void *out, size_t n) {
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)hle_ptr(va), n,
                                  (mach_vm_address_t)(uintptr_t)out, &got) == KERN_SUCCESS && got == n ? 0 : -1;
}
static void tiles_update(void) {
    uint32_t style = MEM32(STYLE_VA);
    uint32_t tile = style ? MEM32(style + 0x3C) : 0, palx = style ? MEM32(style + 0x28) : 0, ppal = style ? MEM32(style + 0x2C) : 0;
    uint32_t key[5] = { style, tile, palx, ppal, (uint32_t)g_level };
    if (g_tiles && !memcmp(key, g_tiles_key, sizeof key)) return;
    tiles_free();
    static int no_tiles = -1;                        /* GTA2_3D_NO_TILES: a diagnostic, the fall back to 2D shown */
    if (no_tiles < 0) no_tiles = getenv("GTA2_3D_NO_TILES") != NULL;
    if (no_tiles) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] tiles: none (GTA2_3D_NO_TILES); no city, the world is drawn in 2D\n");
        return;
    }
    if (!style || !tile || !palx || !ppal) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] tiles: no style in memory ([0x670684] %08X); no city, the world is drawn in 2D\n", style);
        return;
    }
    uint32_t palb = MEM32(style + 0x10), ntiles = palb ? MEM16(palb) : 0, npal = MEM16(style + 0x8);
    if (ntiles > 1024) ntiles = 1024;
    id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:YES];
    d.textureType = MTLTextureType2DArray, d.arrayLength = 1024;
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
    g_tiles = [dev newTextureWithDescriptor:d];
    if (!g_tiles) {                                  /* tried again each frame: said once */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] tiles: no texture array; no city, the world is drawn in 2D\n");
        return;
    }
    /* Up through a shared staging texture, then a blit in the next pass (with the mip levels). */
    MTLTextureDescriptor *sd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:64 height:64 mipmapped:NO];
    sd.textureType = MTLTextureType2DArray, sd.arrayLength = 1024, sd.usage = MTLTextureUsageShaderRead, sd.storageMode = MTLStorageModeShared;
    id<MTLTexture> st = [dev newTextureWithDescriptor:sd];
    /* The HD pack's tiles of this style, if one is on: their count and largest scale first, for the array's size. */
    double hd_t0 = now_s();
    int hd_max = 0, hd_want = 0, hd_got = 0, hd_refused = 0;
    id<MTLTexture> hst = nil;
    uint8_t *hd_px = NULL, *idx = NULL;
    if (gta2_hd_on()) {
        for (uint32_t t = 0; t < ntiles; t++) {
            int k = gta2_hd_tile_scale(t);
            if (k) hd_want++, hd_max = k > hd_max ? k : hd_max;
        }
        g_hd_side = v3d_hd_side(hd_max);
        if (hd_want && g_hd_side) {
            MTLTextureDescriptor *hd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:g_hd_side height:g_hd_side mipmapped:NO];
            hd.textureType = MTLTextureType2DArray, hd.arrayLength = (NSUInteger)hd_want;
            hd.usage = MTLTextureUsageShaderRead, hd.storageMode = MTLStorageModeShared;
            hst = [dev newTextureWithDescriptor:hd];
            hd_px = malloc((size_t)g_hd_side * g_hd_side * 4), idx = malloc(64 * 64);
            if (!hst || !hd_px || !idx) {
                fprintf(stderr, "[3d] HD tiles: no room for %d tiles of %dx%d; the 3D view draws the style's own tiles\n",
                        hd_want, g_hd_side, g_hd_side);
                [hst release], hst = nil;
            }
        }
    }
    uint8_t *page = malloc(65536), *ppage = malloc(65536), *rgba = malloc(64 * 64 * 4), pal[256][4];
    int bad_pages = 0, bad_pal = 0;
    int page_ok = 0, ppage_ok = 0;
    uint32_t page_at = 0xFFFFFFFFu, ppage_at = 0xFFFFFFFFu;
    for (uint32_t t = 0; st && page && ppage && rgba && t < 1024; t++) {
        memset(rgba, 0, 64 * 64 * 4);
        if (t < ntiles) {
            uint32_t px = tile + ((t & ~3u) * 64 + (t & 3u)) * 64;   /* sub_004C2EB0 */
            if ((px & ~0xFFFFu) != page_at) page_at = px & ~0xFFFFu, page_ok = guest_read(page_at, page, 65536) == 0, bad_pages += !page_ok;
            uint32_t p = MEM16(palx + 2 * t);                    /* sub_004BF530: PALX[tile], the physical palette */
            int pal_ok = p < npal;
            if (pal_ok && ppal + (p >> 6) * 65536 != ppage_at)
                ppage_at = ppal + (p >> 6) * 65536, ppage_ok = guest_read(ppage_at, ppage, 65536) == 0;
            pal_ok = pal_ok && ppage_ok;
            bad_pal += !pal_ok;
            if (page_ok && pal_ok) {
                for (int c = 0; c < 256; c++) {
                    const uint8_t *q = ppage + c * 256 + (p & 63) * 4;   /* B, G, R */
                    pal[c][0] = q[0], pal[c][1] = q[1], pal[c][2] = q[2], pal[c][3] = c ? 255 : 0;
                }
                const uint8_t *src = page + (px & 0xFFFFu);
                for (int y = 0; y < 64; y++)
                    for (int x = 0; x < 64; x++) memcpy(rgba + 4 * (y * 64 + x), pal[src[y * 256 + x]], 4);
                if (hst) {                                    /* the pack's image, if its indices are this tile's */
                    for (int y = 0; y < 64; y++) memcpy(idx + y * 64, src + y * 256, 64);
                    int side = 0; const uint8_t *img = NULL;
                    int r = gta2_hd_tile_image(t, idx, &side, &img);
                    if (r > 0 && hd_got < hd_want) {
                        v3d_hd_texels(img, side, idx, g_hd_side, hd_px);
                        [hst replaceRegion:MTLRegionMake2D(0, 0, g_hd_side, g_hd_side) mipmapLevel:0 slice:(NSUInteger)hd_got
                                 withBytes:hd_px bytesPerRow:(NSUInteger)g_hd_side * 4 bytesPerImage:(NSUInteger)g_hd_side * g_hd_side * 4];
                        g_hd_slice[t] = (uint16_t)(++hd_got);
                    } else if (r < 0) hd_refused++;
                }
            }
        }
        [st replaceRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0 slice:t withBytes:rgba bytesPerRow:256 bytesPerImage:64 * 64 * 4];
    }
    free(ppage);
    free(page), free(rgba), free(hd_px), free(idx);
    if (!st) {                                       /* tried again each frame: said once */
        static int said;
        [hst release], tiles_free();
        if (!said) said = 1, fprintf(stderr, "[3d] tiles: no staging texture; no city, the world is drawn in 2D\n");
        return;
    }
    [g_tiles_stage release];
    g_tiles_stage = st, g_tiles_mips = 1;
    memcpy(g_tiles_key, key, sizeof key);
    char name[64];
    fprintf(stderr, "[3d] tiles: %u of the style's tiles for %s (%u physical palettes; %d pages and %d palettes unreadable)\n", ntiles,
            level_name(name, sizeof name), npal, bad_pages, bad_pal);
    if (hst && hd_got) {                              /* the HD array: private, mipmapped, filled from hst in the next pass */
        MTLTextureDescriptor *hd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                      width:g_hd_side height:g_hd_side mipmapped:YES];
        hd.textureType = MTLTextureType2DArray, hd.arrayLength = (NSUInteger)hd_got;
        hd.usage = MTLTextureUsageShaderRead, hd.storageMode = MTLStorageModePrivate;
        g_tiles_hd = [dev newTextureWithDescriptor:hd];
    }
    if (g_tiles_hd) {
        g_tiles_hd_stage = hst, hst = nil, g_hd_n = hd_got;
        fprintf(stderr, "[3d] HD tiles: %d of the pack's %d tiles of this style in a %dx%d array (%.0f MB with its mip levels); "
                "%d refused (the pack's indices are not the tile's), %.0f ms\n", hd_got, hd_want, g_hd_side, g_hd_side,
                (double)hd_got * g_hd_side * g_hd_side * 4 * 4 / 3 / 1048576.0, hd_refused, (now_s() - hd_t0) * 1000.0);
    } else {
        memset(g_hd_slice, 0, sizeof g_hd_slice), g_hd_n = g_hd_side = 0;
        if (hst || hd_want)
            fprintf(stderr, "[3d] HD tiles: none of the pack's %d tiles of this style taken (%d refused: the pack's indices are not "
                    "the tile's); the 3D view draws the style's own tiles\n", hd_want, hd_refused);
        else {
            static int said_hd;
            if (!said_hd) said_hd = 1, fprintf(stderr, "[3d] HD tiles: %s; the 3D view draws the style's own tiles\n",
                                               gta2_hd_on() ? "the HD pack has no tiles of this style" : "no HD pack on");
        }
    }
    [hst release];
}

/* The tile animation's state at the frame's start (gta2_view3d_tiles.h): the
 * style's table [[0x670684]+0x40], 1024 words, read whole. */
static void anim_update(void) {
    uint32_t style = MEM32(STYLE_VA), tab = style ? MEM32(style + 0x40) : 0;
    uint16_t game[V3D_TILES];
    int bad = 0, n = -1;
    if (tab && guest_read(tab, game, sizeof game) == 0) n = v3d_tile_remap(game, g_anim, &bad);
    if (n < 0) {
        for (int t = 0; t < V3D_TILES; t++) g_anim[t] = (uint16_t)t;
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] animated tiles shown still (no table at [[0x670684]+0x40]: style %08X, table %08X)\n",
                                     style, tab);
        return;
    }
    static int said_on, said_bad;
    if (n && !said_on)
        said_on = 1, fprintf(stderr, "[3d] animated tiles: %d of the map's tiles drawn as another now, from the game's table "
                             "[[0x670684]+0x40] (sub_004BF770)\n", n);
    /* Every 5 s: how often the table changed (a frame stepped) and how many tiles it remapped at most. */
    static uint64_t last_hash;
    static uint32_t changes, frames, most, at, have;
    uint64_t hsh = 1469598103934665603ull;
    for (int t = 0; t < V3D_TILES; t++) hsh = (hsh ^ g_anim[t]) * 1099511628211ull;
    changes += have && hsh != last_hash, have = 1, last_hash = hsh, frames++, most = (uint32_t)n > most ? (uint32_t)n : most;
    uint32_t now = hle_ticks_ms();
    if (!at) at = now;
    if (now - at >= 5000) {
        fprintf(stderr, "[3d] animated tiles: the table changed %u times over %u frames, up to %u tiles drawn as another\n",
                changes, frames, most);
        at = now, changes = frames = most = 0;
    }
    if (bad && !said_bad) said_bad = 1, fprintf(stderr, "[3d] animated tiles: %d entries past tile 1023 in the game's table, drawn as themselves\n", bad);
}

/* ---- pipelines ---- */
/* D3DBLEND to Metal, as d3d_metal.m maps the game's own draws. */
static MTLBlendFactor blend_factor(int f) {
    switch (f) {
    case 1: return MTLBlendFactorZero;
    case 3: return MTLBlendFactorSourceColor;
    case 4: return MTLBlendFactorOneMinusSourceColor;
    case 5: return MTLBlendFactorSourceAlpha;
    case 6: return MTLBlendFactorOneMinusSourceAlpha;
    case 7: return MTLBlendFactorDestinationAlpha;
    case 8: return MTLBlendFactorOneMinusDestinationAlpha;
    case 9: return MTLBlendFactorDestinationColor;
    case 10: return MTLBlendFactorOneMinusDestinationColor;
    case 11: return MTLBlendFactorSourceAlphaSaturated;
    default: return MTLBlendFactorOne;
    }
}
/* A pipeline for what moves: solid (blend 0) or with the game's blend state (D3DBLEND src | dst << 8). */
static id<MTLRenderPipelineState> make_spp(id<MTLDevice> dev, id<MTLFunction> v, id<MTLFunction> f, int check, int blend) {
    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction = v, d.fragmentFunction = f;
    d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
    if (check) d.colorAttachments[1].pixelFormat = MTLPixelFormatR8Uint;
    d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    if (blend) {
        int src = blend & 0xFF, dst = blend >> 8 & 0xFF;
        MTLBlendFactor s = blend_factor(src), t = blend_factor(dst);
        if (src == 12) s = MTLBlendFactorSourceAlpha, t = MTLBlendFactorOneMinusSourceAlpha;   /* BOTHSRCALPHA */
        if (src == 13) s = MTLBlendFactorOneMinusSourceAlpha, t = MTLBlendFactorSourceAlpha;   /* BOTHINVSRCALPHA */
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = s;
        d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor = t;
    }
    NSError *err = nil;
    id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p) fprintf(stderr, "[3d] pipeline %s (blend %d/%d): %s\n", f.name.UTF8String, blend & 0xFF, blend >> 8,
                    err ? err.localizedDescription.UTF8String : "?");
    [d release];
    return p;
}
/* The blended pipeline for the game's blend state, nil if it cannot be made (said once). A destination of ONE adds
 * light, which the city's tone does not darken (v3d_spr_fs_add); any other takes it (v3d_spr_fs_blend). */
static id<MTLRenderPipelineState> spr_blend_pp(int blend) {
    for (int i = 0; i < SPR_BLENDS; i++) if (g_spr_bp[i].used && g_spr_bp[i].key == blend) return g_spr_bp[i].p;
    for (int i = 0; i < SPR_BLENDS; i++) {
        if (g_spr_bp[i].used) continue;
        g_spr_bp[i].used = 1, g_spr_bp[i].key = blend;   /* tried once: a failure is not tried again each frame */
        int src = blend & 0xFF, add = src != 12 && src != 13 && blend_factor(blend >> 8 & 0xFF) == MTLBlendFactorOne;
        g_spr_bp[i].p = make_spp(g_spr_vs.device, g_spr_vs, add ? g_spr_afs : g_spr_bfs, 0, blend);
        if (g_spr_bp[i].p) return g_spr_bp[i].p;
        break;
    }
    static int said;
    if (!said) said = 1, fprintf(stderr, "[3d] sprites: no pipeline for blend %d/%d; those sprites are left out\n", blend & 0xFF, blend >> 8);
    return nil;
}
static id<MTLRenderPipelineState> make_pp(id<MTLDevice> dev, id<MTLLibrary> lib, NSString *vs, NSString *fs, int check, int mask) {
    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
    id<MTLFunction> v = [lib newFunctionWithName:vs], f = [lib newFunctionWithName:fs];
    d.vertexFunction = v, d.fragmentFunction = f;
    if (mask == 2) d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;   /* the game's shade, alone */
    else {
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        if (mask) d.colorAttachments[0].writeMask = MTLColorWriteMaskNone;
        if (check) d.colorAttachments[1].pixelFormat = MTLPixelFormatR8Uint;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    }
    NSError *err = nil;
    id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d error:&err];
    if (!p) fprintf(stderr, "[3d] pipeline %s: %s\n", fs.UTF8String, err ? err.localizedDescription.UTF8String : "?");
    [v release], [f release], [d release];
    return p;
}
static int city_init(void) {
    if (g_city) return g_city > 0 ? 0 : -1;
    g_city = -1;
    id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
    if (!dev) return -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] the city's shaders did not compile: %s; the world is drawn in 2D\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        g_pp[0][0] = make_pp(dev, lib, @"v3d_vs", @"v3d_fs", 0, 0);
        g_pp[0][1] = make_pp(dev, lib, @"v3d_vs", @"v3d_fs_alpha", 0, 0);
        g_pp[1][0] = make_pp(dev, lib, @"v3d_vs", @"v3d_fs_id", 1, 0);
        g_pp[1][1] = make_pp(dev, lib, @"v3d_vs", @"v3d_fs_id_alpha", 1, 0);
        g_mask_pp = make_pp(dev, lib, @"v3d_mask_vs", @"v3d_mask_fs", 1, 1);
        g_shade_pp = make_pp(dev, lib, @"v3d_shade_vs", @"v3d_shade_fs", 0, 2);
        g_water_pp = make_pp(dev, lib, @"v3d_water_vs", @"v3d_water_fs", 0, 0);
        if (!g_water_pp) fprintf(stderr, "[3d] water: no pipeline for GTA III's water; the water is drawn as its tiles\n");
        g_spr_vs = [lib newFunctionWithName:@"v3d_spr_vs"], g_spr_bfs = [lib newFunctionWithName:@"v3d_spr_fs_blend"];
        g_spr_afs = [lib newFunctionWithName:@"v3d_spr_fs_add"];
        for (int c = 0; c < 2; c++) {
            id<MTLFunction> f = [lib newFunctionWithName:c ? @"v3d_spr_fs_id" : @"v3d_spr_fs"];
            g_spr_pp[c] = g_spr_vs && f ? make_spp(dev, g_spr_vs, f, c, 0) : nil;
            [f release];
        }
        id<MTLFunction> k = [lib newFunctionWithName:@"v3d_cmp"];
        g_cmp_pp = k ? [dev newComputePipelineStateWithFunction:k error:&err] : nil;
        [k release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = YES;
        g_ds_on = [dev newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionAlways, dd.depthWriteEnabled = NO;
        g_ds_off = [dev newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionLess;
        g_ds_test = [dev newDepthStencilStateWithDescriptor:dd];
        dd.depthCompareFunction = MTLCompareFunctionGreater;
        g_ds_behind = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
        for (int b = 0; b < 2; b++)
            for (int m = 0; m < 2; m++) {
                MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
                sd.minFilter = sd.magFilter = b ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
                sd.mipFilter = m ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
                sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
                g_smp[b][m] = [dev newSamplerStateWithDescriptor:sd];
                [sd release];
            }
    }
    for (int i = 0; i < 2; i++) for (int j = 0; j < 2; j++) if (!g_pp[i][j]) return -1;
    if (!g_mask_pp || !g_shade_pp || !g_cmp_pp || !g_ds_on || !g_ds_off || !g_ds_test) return -1;
    if (!g_spr_pp[0] || !g_spr_pp[1] || !g_spr_bfs || !g_spr_afs) return -1;   /* what moves cannot be drawn: the world stays 2D */
    g_city = 1;
    return 0;
}

static id<MTLTexture> sized(id<MTLTexture> t, id<MTLTexture> like, MTLPixelFormat f, MTLTextureUsage use) {
    if (t && t.width == like.width && t.height == like.height) return t;
    [t release];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:like.width height:like.height mipmapped:NO];
    d.usage = use, d.storageMode = MTLStorageModePrivate;
    return [like.device newTextureWithDescriptor:d];
}

/* ---- matrices (column-major, m[col * 4 + row]) ---- */
static void mat_mul(const float a[16], const float b[16], float o[16]) {
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
}
/* The game's own top-down projection (see above), into Metal's clip space:
 * w = d = 8 + camz - z, x and y the screen place times d, z (d - n) f / (f - n). */
static int topdown_matrix(float W, float H, float m[16], float cam_out[3]) {
    uint32_t cam = MEM32(RENDER_CAM_VA);
    if (!cam) return -1;
    float cx = (float)(int32_t)MEM32(cam + 0x98) / 16384.0f, cy = (float)(int32_t)MEM32(cam + 0x9C) / 16384.0f;
    float cz = (float)(int32_t)MEM32(cam + 0xA0) / 16384.0f, S = (float)(int32_t)MEM32(cam + 0x60) / 16384.0f;
    float ox = (float)MEM32(cam + 0x70), oy = (float)MEM32(cam + 0x74), D = 8.0f + cz;
    const float n = 0.05f, f = 64.0f, k = f / (f - n);
    float ax = 2 * ox / W - 1, ay = 2 * oy / H - 1;
    memset(m, 0, 16 * sizeof(float));
    m[0] = 2 * S / W, m[8] = -ax, m[12] = -2 * S / W * cx + ax * D;   /* x */
    m[5] = -2 * S / H, m[9] = ay, m[13] = 2 * S / H * cy - ay * D;    /* y */
    m[10] = -k, m[14] = k * (D - n);                                   /* z */
    m[11] = -1, m[15] = D;                                             /* w */
    cam_out[0] = cx, cam_out[1] = cy, cam_out[2] = cz;
    return S > 0 ? 0 : -1;
}

/* The chunks the frustum (and the fog, when on) leave in: planes from the matrix. */
static int chunk_visible(const float m[16], int ci, const float eye[3], float far) {
    float lo[3] = { (float)(ci % 16) * 16, (float)(ci / 16) * 16, 0 }, hi[3] = { lo[0] + 16, lo[1] + 16, 8 };
    for (int p = 0; p < 5; p++) {
        float pl[4];
        for (int c = 0; c < 4; c++) {
            float r3 = m[c * 4 + 3];
            pl[c] = p == 0 ? r3 + m[c * 4] : p == 1 ? r3 - m[c * 4] : p == 2 ? r3 + m[c * 4 + 1] : p == 3 ? r3 - m[c * 4 + 1] : m[c * 4 + 2];
        }
        float x = pl[0] >= 0 ? hi[0] : lo[0], y = pl[1] >= 0 ? hi[1] : lo[1], z = pl[2] >= 0 ? hi[2] : lo[2];
        if (pl[0] * x + pl[1] * y + pl[2] * z + pl[3] < 0) return 0;
    }
    if (far > 0) {
        float d2 = 0;
        for (int i = 0; i < 3; i++) {
            float v = eye[i] < lo[i] ? lo[i] - eye[i] : eye[i] > hi[i] ? eye[i] - hi[i] : 0;
            d2 += v * v;
        }
        if (d2 > far * far) return 0;
    }
    return 1;
}

static void uniforms(v3d_uni_t *u, const float vp[16], const float eye[3], int fog, int lit) {
    memset(u, 0, sizeof *u);
    memcpy(u->vp, vp, sizeof u->vp);
    u->eye[0] = eye[0], u->eye[1] = eye[1], u->eye[2] = eye[2];
    u->fog[0] = g_fog[0], u->fog[1] = g_fog[1], u->fog[2] = fog ? 1.0f : 0.0f;
    /* The sky and the fog: GTA III's (SkyBot, FogSt to FarClp) when "3D sky" is on this frame, else the classic g_sky
     * with tone 1 and GTA III's fog off, today's picture (v3d_fog's max(today, 0), the tone's x 1). */
    if (!gta2_view3d_sky_uniforms(u->sky, u->tone, u->fog3))
        u->sky[0] = g_sky[0], u->sky[1] = g_sky[1], u->sky[2] = g_sky[2], u->sky[3] = 1;
    if (!lit || !fog) {                              /* the top-down check and the radar: the game's own picture (K3) */
        u->tone[0] = u->tone[1] = u->tone[2] = u->tone[3] = 1;
        u->fog3[2] = 0;
    }
    for (int i = 0; i < 4; i++) u->lid[i] = lit ? g_lid_light[i] : 1, u->side[i] = lit ? g_side_shade[i] : 1;
    for (int i = 0; i < 3; i++) u->tint[i] = lit ? g_tint[i] : 1;
    u->tint[3] = 1;
    /* d3ddll maps a tile's 64 texels with 63 of them (its UVs span 63/64; see the AO's note in
     * d3d_metal-present.patch): the same here, from the first texel's centre to the last's. */
    u->misc[0] = 63.0f / 64.0f, u->misc[1] = 0.5f / 64.0f;
    u->misc[2] = v3d_water_phase(now_s()), u->misc[3] = V3D_WATER_TONE;   /* the water's scroll and tone (gta2_view3d_water.h) */
    if (lit && g_ao_marks && !topdown_on())          /* the corners' ambient occlusion; 0 (none) when unlit or checked */
        u->ao[0] = g_ao_strength, u->ao[1] = g_ao_radius;
}

/* The city's draws, into an encoder: the opaque faces, then the flat ones with alpha test, one-sided, then both sides,
 * then the water: with GTA III's water_old when "3D water" says so and the cars' cache has it (gta2_view3d_water_bind),
 * else as today's tile (g_pp[check][0]); the option is read each frame, so a toggle makes no mesh again. The top-down
 * check always draws the tile, the game's. */
static uint32_t g_drawn_chunks;
static void draw_city(id<MTLRenderCommandEncoder> e, int check, const float vp[16], const float eye[3], float far, const v3d_uni_t *u) {
    [e setDepthStencilState:g_ds_on];
    [e setFrontFacingWinding:MTLWindingClockwise];
    [e setVertexBytes:u length:sizeof *u atIndex:1];
    [e setFragmentBytes:u length:sizeof *u atIndex:0];
    [e setVertexBytes:g_anim length:sizeof g_anim atIndex:2];
    [e setVertexBytes:g_hd_slice length:sizeof g_hd_slice atIndex:3];
    [e setFragmentTexture:g_tiles atIndex:0];
    [e setFragmentTexture:g_tiles_hd ? g_tiles_hd : g_tiles atIndex:1];   /* no HD: the shader never samples it */
    [e setFragmentSamplerState:g_smp[g_tile_bilinear != 0][!check] atIndex:0];
    uint8_t vis[NCHUNK];
    g_drawn_chunks = 0;
    for (int i = 0; i < NCHUNK; i++) vis[i] = g_ch[i].vb && chunk_visible(vp, i, eye, far), g_drawn_chunks += vis[i];
    for (int a = 0; a < 3; a++) {                    /* opaque; flat one-sided; flat both sides (both cut) */
        [e setRenderPipelineState:g_pp[check][a != 0]];
        [e setCullMode:a == 2 ? MTLCullModeNone : g_cull];
        for (int i = 0; i < NCHUNK; i++) {
            if (!vis[i]) continue;
            uint32_t n = a == 0 ? g_ch[i].nopaque : a == 1 ? g_ch[i].none : g_ch[i].nalpha;
            if (!n) continue;
            NSUInteger first = a == 0 ? 0 : a == 1 ? g_ch[i].nopaque : g_ch[i].nopaque + g_ch[i].none;
            [e setVertexBuffer:g_ch[i].vb offset:first * sizeof(v3d_vert_t) atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:n];
        }
    }
    uint32_t nwater = 0;
    for (int i = 0; i < NCHUNK; i++) nwater += vis[i] ? g_ch[i].nwater : 0;
    if (!nwater) return;
    int gta3 = !check && g_water_pp && gta2_view3d_water_bind(e);
    [e setRenderPipelineState:gta3 ? g_water_pp : g_pp[check][0]];
    [e setCullMode:g_cull];                          /* opaque, the depth written (g_ds_on), as the tile it was */
    for (int i = 0; i < NCHUNK; i++) {
        if (!vis[i] || !g_ch[i].nwater) continue;
        NSUInteger first = g_ch[i].nopaque + g_ch[i].none + g_ch[i].nalpha;
        [e setVertexBuffer:g_ch[i].vb offset:first * sizeof(v3d_vert_t) atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:g_ch[i].nwater];
    }
}

/* ---- what moves: the frame's captured sprites, drawn after the city ----
 * A car is a box on the game's corners, a ped or another object an upright
 * quad facing the camera (gta2_view3d_spr.h). The solid ones are drawn with
 * the depth written, the cars' shadows and the blended ones (the game's
 * blend state, far to near) over them, tested but not written. */
static v3d_svert_t *g_sv;                            /* the frame's sprite vertices, grown as needed */
static size_t g_sv_cap;
static v3d_svert_t *sv_room(size_t n) {
    if (n <= g_sv_cap) return g_sv;
    free(g_sv);
    g_sv_cap = n + n / 2 + 64;
    g_sv = malloc(sizeof *g_sv * g_sv_cap);
    if (!g_sv) g_sv_cap = 0;
    return g_sv;
}
/* Where a sprite's image may be sampled: its texels, half a texel in. */
static void rect_of(const uint16_t a[4], float r[4]) {
    r[0] = ((float)a[0] + 0.5f) / ATLAS, r[1] = ((float)a[1] + 0.5f) / ATLAS;
    r[2] = ((float)(a[0] + a[2]) - 0.5f) / ATLAS, r[3] = ((float)(a[1] + a[3]) - 0.5f) / ATLAS;
}
static void spr_rect(const v3d_sprite_t *s, float r[4]) { rect_of(s->atlas_rect, r); }
/* The box's sides take the image's outermost texels: the game's UVs are 0.3 of a texel in (sub_004B9BC0's 0.3), half a texel more. */
#define SIDE_BORDER (0.5f / ATLAS)
#define SHADOW_GROW 0.08f                            /* blocks */
/* A car's second image: its own quad on the same corners, lift blocks over the plane at height h (the game draws it after the body, on the same vertices). */
static int over_geom(v3d_svert_t *o, const v3d_sprite_t *s, float h, float lift, uint32_t info) {
    if (!(s->flags & V3D_OVERLAID)) return 0;
    float c[4][3], rect[4];
    for (int k = 0; k < 4; k++) c[k][0] = s->corner[k][0], c[k][1] = s->corner[k][1], c[k][2] = s->corner[k][2] + h + lift;
    rect_of(s->over_rect, rect);
    return v3d_spr_box(o, c, 0, s->over_uv, rect, s->over_shade, 0, info);
}
#define SPR_VERTS (V3D_BOX_VERTS + 6)                 /* the most a sprite takes: a car's box and its second image */
/* A decal (the props table's `decal` pose: oil, flat remains, gta2_view3d_props.h): the card laid flat where the game
 * draws it, on its own corners, each on the ground under it (v3d_ground_z near the sprite's z; a ramp's height
 * there) plus DECAL_LIFT, over the ground's faces and the blob shadows (V3D_SHADOW_LIFT); a corner with no ground
 * keeps the game's height. */
#define DECAL_LIFT 0.015f
static int decal_geom(v3d_svert_t *o, const v3d_sprite_t *s) {
    float rect[4], c[4][3], g;
    spr_rect(s, rect);
    for (int k = 0; k < 4; k++) {
        c[k][0] = s->corner[k][0], c[k][1] = s->corner[k][1];
        c[k][2] = (g_map_live && v3d_ground_z(&g_map, c[k][0], c[k][1], s->pos[2], &g) == 0 ? g : s->corner[k][2]) + DECAL_LIFT;
    }
    return v3d_spr_box(o, c, 0, s->uv, rect, s->shade, 0, 0);
}
static int spr_geom(v3d_svert_t *o, const v3d_sprite_t *s, const float right[2]) {
    float rect[4], c[4][3], uv[4][2];
    if (s->decal) return decal_geom(o, s);
    spr_rect(s, rect);
    v3d_spr_part(s->corner, s->uv, s->part, c, uv);
    if (s->kind == K_CAR) {
        int n = v3d_spr_box(o, c, V3D_CAR_HEIGHT, uv, rect, s->shade, SIDE_BORDER, 0);
        return n + over_geom(o + n, s, V3D_CAR_HEIGHT, 0.005f, 0);
    }
    float w = (s->part[2] - s->part[0]) * (float)s->atlas_rect[2] / V3D_PX_PER_BLOCK;
    float h = (s->part[3] - s->part[1]) * (float)s->atlas_rect[3] / V3D_PX_PER_BLOCK;
    return v3d_spr_billboard(o, s->pos, w, h, right, (s->flags & V3D_MIRRORED) != 0, uv, rect, s->shade, 0);
}
/* Drawn solid (the depth written, the box's faces hiding each other): no
 * blend, or the game's alpha blend (SRCALPHA, INVSRCALPHA) at a vertex alpha
 * of 1, which on the atlas's texels (opaque, or cut to alpha 0) gives the
 * same picture. */
static int spr_solid(const v3d_sprite_t *s) { return !s->blend || (s->blend == (5 | 6 << 8) && s->shade[3] >= 0.999f); }
typedef struct { float d; int i; } spr_far_t;
static int far_first(const void *a, const void *b) {
    float x = ((const spr_far_t *)a)->d, y = ((const spr_far_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}
static uint64_t g_fade_n;                            /* sprites drawn faded, for the 5 s report */
/* The sprites' fade (spec: "Carros, pessoas e objetos aparecem e somem com
 * fade"): alpha 1 to 0 over the last FADE_BAND blocks of the view rectangle
 * the game drew this frame by, along the way the camera looks, so that what
 * enters the rectangle far ahead comes in gradually instead of at once. The
 * view rectangle (+0x78..+0x84, the inner of the render camera's two) is the
 * game's visible area, the one sub_0041E7A0 sizes from the camera's height
 * and zoom, here as widened by RECT_F for the draw; the sprites the game
 * calls are those in it (see RECT_F below), so they fade out by its edge,
 * never popping in or out at it. A faded sprite is drawn blended (SRCALPHA,
 * INVSRCALPHA, far first) with its vertex alpha times the fade; an additive
 * one has its colour times the fade. Gone at 0. */
static float g_fade[MAX_SPRITES];
static float g_shade0[MAX_SPRITES][3];               /* each sprite's light before the fade (the effects' smoke takes it; the people renderer
                                                      * reads it too for its peds' light: a change here changes both) */
/* GTA2_3D_POPLOG=FILE (a diagnostic): each sprite that comes or goes, by its guest address, from draw to draw. */
static float pop_out(const float p[3]) {               /* blocks outside the game's own (unwidened) view rectangle, < 0 inside */
    const float *r = g_game_view;
    return fmaxf(fmaxf(r[0] - p[0], p[0] - r[1]), fmaxf(r[2] - p[1], p[1] - r[3]));
}
static void pop_log(const float eye[3], float fx, float fy) {
    static int on = -1;
    static FILE *f;
    if (on < 0) {
        const char *p = getenv("GTA2_3D_POPLOG");
        on = p && *p && (f = fopen(p, "w")) != NULL;
    }
    if (!on) return;
    enum { H = 8192 };
    static uint32_t key[H], seen[H], gone[H];
    static float last[H][3], last_a[H];
    static uint8_t kind[H];
    static uint32_t frame;
    frame++;
    const char *kn[3] = { "obj", "car", "ped" };
    float l = hypotf(fx, fy);
    fx /= l > 0 ? l : 1, fy /= l > 0 ? l : 1;
    for (int i = 0; i < g_nspr; i++) {
        const v3d_sprite_t *s = &g_spr[i];
        uint32_t h = (s->va * 2654435761u) >> 19 & (H - 1);
        while (key[h] && key[h] != s->va) h = (h + 1) & (H - 1);
        float dx = s->pos[0] - eye[0], dy = s->pos[1] - eye[1];
        if (!key[h] || seen[h] + 1 < frame) {
            fprintf(f, "%u t%u %s %s %08X gap %u d %.1f ahead %.1f out %.1f a %.2f at %.1f %.1f view %.1f..%.1f %.1f..%.1f margin %.2f tgt_y %.1f\n",
                    frame, (unsigned)MEM16(TICK_VA), kn[s->kind < 3 ? s->kind : 0], key[h] ? "back" : "new", s->va,
                    key[h] ? frame - seen[h] - 1 : 0, hypotf(dx, dy), dx * fx + dy * fy, pop_out(s->pos), g_fade[i], s->pos[0], s->pos[1],
                    g_game_view[0], g_game_view[1], g_game_view[2], g_game_view[3], g_game_view[0] - g_game_margin[0], g_cam.tgt[1]);
            if (!key[h]) key[h] = s->va;
        }
        seen[h] = frame, kind[h] = (uint8_t)s->kind, gone[h] = 0, last_a[h] = g_fade[i];
        memcpy(last[h], s->pos, sizeof last[h]);
    }
    for (int h = 0; h < H; h++)
        if (key[h] && seen[h] + 1 == frame && !gone[h]) {
            float dx = last[h][0] - eye[0], dy = last[h][1] - eye[1];
            gone[h] = 1;
            fprintf(f, "%u t%u %s gone %08X d %.1f ahead %.1f out %.1f a %.2f at %.1f %.1f\n", frame, (unsigned)MEM16(TICK_VA),
                    kn[kind[h] < 3 ? kind[h] : 0], key[h], hypotf(dx, dy), dx * fx + dy * fy, pop_out(last[h]), last_a[h], last[h][0], last[h][1]);
        }
}
/* The game's live area. GTA2 makes its traffic and its people just outside its own view rectangle (the one it drew
 * by before the widening, g_game_view) and removes them a little further out; the 3D view sees well past that
 * rectangle, so it would show them pop in and out in the open, the more the faster the player drives (the game hands
 * the people behind a moving car to new ones ahead). Measured with GTA2_3D_POPLOG on classic-driving's route in wil,
 * the owner's settings (camera 150, widescreen), on foot and in a van at speed, in blocks past the view's edge
 * (v3d_live_out): people made at -0.5..+0.8, removed at 0..4 on foot and 2..11 behind a moving car; cars made at
 * 4..5.5, removed at 8..23. So a car or a ped (their sprites: the GTA III models take the same alpha) fades in over
 * V3D_LIVE_FADE_IN_S of the game's time when it comes at that edge (v3d_appear_alpha), and fades out toward where the game
 * removes it: a ped whole up to 0.5 block inside the view's edge and gone 1 block past it, a car whole up to 5 blocks
 * past it and gone at 8. What is made inside the view (a ped out of a car, the player put back) shows at once, as the
 * game shows it. GTA2_3D_LIVE_FADE=0 leaves it out (a measurement lever). */
static v3d_appear_t g_appear;
static int live_fade_on(void) {
    static int on = -1;
    if (on < 0) on = !(getenv("GTA2_3D_LIVE_FADE") && !strcmp(getenv("GTA2_3D_LIVE_FADE"), "0"));
    return on;
}
static float live_alpha(const v3d_sprite_t *s) {   /* v3d_live_fade, the one copy the Vulkan view shares */
    if ((s->kind != K_CAR && s->kind != K_PED) || !g_draw_rect_ok || !live_fade_on()) return 1.0f;
    return v3d_live_fade(&g_appear, s->kind == K_CAR ? V3D_LIVE_CAR : V3D_LIVE_PED, s->va, g_game_view, s->pos[0], s->pos[1], g_game_t);
}
static void fade_sprites(const float eye[3]) {
    float fx = g_cam.look[0] - eye[0], fy = g_cam.look[1] - eye[1];
    if (hypotf(fx, fy) < 1e-3f) fx = sinf(g_cam.yaw), fy = -cosf(g_cam.yaw);   /* looking straight down */
    int n = 0;
    v3d_appear_frame(&g_appear);
    for (int i = 0; i < g_nspr; i++) {
        v3d_sprite_t *s = &g_spr[i];
        float a = g_draw_rect_ok ? v3d_fade_alpha(g_draw_rect, s->pos[0], s->pos[1], fx, fy, FADE_BAND) : 1.0f;
        a = fminf(a, live_alpha(s));
        g_fade[i] = a;
        memcpy(g_shade0[i], s->shade, sizeof g_shade0[i]);
        if (a >= 1.0f) continue;
        n++;
        int alpha_blend = !s->blend || s->blend == (5 | 6 << 8);
        if (alpha_blend) s->blend = 5 | 6 << 8, s->shade[3] *= a, s->over_shade[3] *= a;
        else for (int k = 0; k < 4; k++) s->shade[k] *= a, s->over_shade[k] *= a;
    }
    g_fade_n += (uint64_t)n;
    pop_log(eye, fx, fy);
}
static int cari_doors(int model, int8_t rx[4], int8_t ry[4]);
/* A car for gta2_view3d_cars_draw: the corners of its image's part that shows (as its box's), its light and fade;
 * its doors and driver as the car read took them (car_doors_read) and its model's CARI door list (cari_doors, by the
 * key when it is the model). */
static int car_model(id<MTLRenderCommandEncoder> e, const v3d_sprite_t *s) {
    v3d_car_t c;
    float uv[4][2];
    memset(&c, 0, sizeof c);
    v3d_spr_part(s->corner, s->uv, s->part, c.corner, uv);
    c.car = s->car, c.key = s->key;
    for (int k = 0; k < 3; k++) c.shade[k] = s->shade[k];
    c.alpha = s->blend == (5 | 6 << 8) ? s->shade[3] : 1.0f;
    memcpy(c.roof, s->roof, sizeof c.roof), c.roof_ok = s->roof_ok;
    c.damage = s->car_damage, c.stage = s->car_stage, c.wreck_countdown = s->car_a9, c.deltas = s->car_deltas;
    memcpy(c.door_frame, s->car_door_frame, sizeof c.door_frame), c.driver = s->car_driver;
    memcpy(c.cari, s->cari, sizeof c.cari);
    c.sprite = s->car_sprite;
    memcpy(c.part, s->part, sizeof c.part), c.part_ok = s->part_ok;
    int nd = s->key >= 0 && s->key < 256 ? cari_doors(s->key, c.door_rx, c.door_ry) : -1;
    c.ndoors = nd > 0 ? nd : 0;
    return gta2_view3d_cars_draw(e, &c);
}
static void ped_stage2(const v3d_sprite_t *s, v3d_ped_t *p);
/* A ped for gta2_view3d_peds_draw: what ped_read took, the sprite's place (blended by --fps, as its quad), its
 * light before the fade and the fade. The heading is the sprite's own angle, blended by --fps like its place (the
 * same value as [ped+0x168]+0x40 at a tick, and one clock with the position). Then stage 2's fields (ped_stage2). */
static int ped_model(id<MTLRenderCommandEncoder> e, const v3d_sprite_t *s, int i, uint32_t me) {
    v3d_ped_t p;
    p.ped = s->ped, p.remap = s->remap, p.set = s->ped_set, p.is_player = s->ped && s->ped == me;
    p.state = s->anim_state, p.flags = s->ped_flags, p.in_car = s->ped_in_car;
    memcpy(p.pos, s->pos, sizeof p.pos), memcpy(p.tick_pos, s->ped_pos, sizeof p.tick_pos);
    p.heading = s->heading;
    memcpy(p.shade, g_shade0[i], sizeof p.shade);
    p.alpha = g_fade[i];
    ped_stage2(s, &p);
    return gta2_view3d_peds_draw(e, &p);
}
static uint32_t player_of(void);
static uint32_t g_game_n;                            /* the game's world ticks, unwrapped (game_time, below) */
/* The sprite pass's encoder state (again after the cars' see-through parts, which set their own). */
static void spr_bind(id<MTLRenderCommandEncoder> e, id<MTLBuffer> vb, const v3d_uni_t *u) {
    [e setCullMode:MTLCullModeNone];
    [e setVertexBuffer:vb offset:0 atIndex:0];
    [e setVertexBytes:u length:sizeof *u atIndex:1];
    [e setFragmentBytes:u length:sizeof *u atIndex:0];
    [e setFragmentTexture:g_atlas atIndex:0];
    [e setFragmentSamplerState:g_smp[g_spr_bilinear != 0][0] atIndex:0];
}
/* The effects' time (gta2_view3d_fx.h): the game's, from the level's start (or the view's), so that a float
 * keeps its resolution however long the game has run; g_fx_reset when the level or the view starts anew. */
static double g_fx_t0;
/* The people renderer (gta2_view3d_peds_frame) takes this flag as its own level-or-view-restart signal too: a later
 * change of what sets or clears it for the effects changes the people as well. */
static int g_fx_reset = 1;
/* A sprite the effects may take: a particle frame (type 8), a burning ped's flame or a bullet in flight, with its size as
 * the game draws it. */
static int fx_take(const v3d_sprite_t *s, int i, const float eye[3]) {
    v3d_fx_sprite_t f;
    f.rel = s->fx_rel, f.flame = s->flame, f.bullet = s->bullet;
    memcpy(f.pos, s->pos, sizeof f.pos);
    f.w = hypotf(s->corner[1][0] - s->corner[0][0], s->corner[1][1] - s->corner[0][1]);   /* the image's top edge, */
    f.h = hypotf(s->corner[3][0] - s->corner[0][0], s->corner[3][1] - s->corner[0][1]);   /* its left: as the game draws it */
    f.px_w = (float)s->atlas_rect[2], f.px_h = (float)s->atlas_rect[3];
    memcpy(f.shade, g_shade0[i], sizeof f.shade);
    f.fade = g_fade[i];
    f.d = hypotf(hypotf(s->pos[0] - eye[0], s->pos[1] - eye[1]), s->pos[2] - eye[2]);
    f.addr = s->va;
    g3sh_axis(s->corner, f.axis, &f.len, &f.wid);    /* V3D_FX_AXIS: corner 0 -> 3, forward (-1: len 0, drawn as a square) */
    f.tick = g_game_n;
    return gta2_view3d_fx_sprite(&f);
}
static void seated_draw(id<MTLRenderCommandEncoder> e, const v3d_sprite_t *s, int i, uint32_t me);
static void draw_sprites(id<MTLRenderCommandEncoder> e, const float view[16], const float eye[3], const v3d_uni_t *u, double game_t) {
    if (!g_nspr || !g_atlas) {
        /* no sprites: still the light on the ground (the lamps' pools; no car drawn, so no beam), or the pools would blink
         * off on an empty street (ruling K4) */
        gta2_view3d_shadow_frame(e, u, sizeof *u, g_map_live ? &g_map : NULL);
        gta2_view3d_night_ground();
        gta2_view3d_shadow_flush(e);
        return;
    }
    static int said_h;
    if (!said_h) said_h = 1, fprintf(stderr, "[3d] sprites: a car is a box %.1f block high, an approximation (the game keeps no height for it); "
                                     "people and objects stand upright facing the camera\n", V3D_CAR_HEIGHT);
    float right[2] = { view[0], view[4] }, rl = hypotf(right[0], right[1]);   /* the view's x row: the camera's right */
    if (rl < 1e-4f) right[0] = 1, right[1] = 0;
    else right[0] /= rl, right[1] /= rl;
    fade_sprites(eye);
    /* The cars GTA III's models take (gta2_view3d_cars.h), drawn now; the others stay boxes. */
    static uint8_t model[MAX_SPRITES];
    memset(model, 0, sizeof model);
    int cars = gta2_view3d_cars_frame(e, u, sizeof *u, view, game_t, g_map_live ? &g_map : NULL);
    /* GTA III's blob shadows (gta2_view3d_shadow.h), queued by the cars and people below, drawn once they are; 0: a cache without them, or "3D effects" on sprites */
    int shadows = gta2_view3d_shadow_frame(e, u, sizeof *u, g_map_live ? &g_map : NULL);
    /* GTA III's smoke, fire and explosions (gta2_view3d_fx.h): its time and pool before the cars give off theirs */
    int reset = g_fx_reset;
    if (reset) g_fx_t0 = game_t, g_fx_reset = 0;
    int fx = gta2_view3d_fx_frame(e, u, sizeof *u, view, (float)(game_t - g_fx_t0), reset);
    /* GTA III's people (gta2_view3d_peds.h): those that walk, run or stand, drawn now; the rest keep their sprites */
    int peds = gta2_view3d_peds_frame(e, u, sizeof *u, game_t, (uint64_t)g_game_n, reset);
    if (cars) for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_CAR) model[i] = (uint8_t)car_model(e, &g_spr[i]);
    if (peds) {
        uint32_t player = player_of(), me = 0;
        if (player && guest_read(player + 0x2C4, &me, 4)) me = 0;   /* the player's ped (0x004A7FA2) */
        for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_PED) model[i] = (uint8_t)ped_model(e, &g_spr[i], i, me);
        /* ...and the seated (no sprite: their Char is freed), in the GTA III cars just drawn, before any glass: each car's
         * driver and up to 3 passengers (seated_draw); a car that is no model has its people counted, not drawn */
        for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_CAR) seated_draw(e, &g_spr[i], i, me);
    }
    /* ...the people just drawn as models, for the effects' muzzle flash (its shooter: gta2_view3d_fx_peds); those past
     * V3D_FX_PEDS are counted there */
    if (fx) {
        static g3sh_ped_t shooters[V3D_FX_PEDS];
        int nshoot = 0;
        for (int i = 0; peds && i < g_nspr; i++) {
            if (g_spr[i].kind != K_PED || !model[i] || !g_spr[i].ped) continue;
            if (nshoot < V3D_FX_PEDS) shooters[nshoot].ped = g_spr[i].ped, memcpy(shooters[nshoot].pos, g_spr[i].pos, sizeof shooters[0].pos);
            nshoot++;
        }
        gta2_view3d_fx_peds(shooters, nshoot);
    }
    /* GTA III's street props for the loose objects (gta2_view3d_props.h): types 4 and 5 only (obj_read), each by its
     * model's table line (a model drawn queues its blob shadow before the flush below; a decal's card is laid flat);
     * a traffic light's lamp bar then lights its housing model's lamp (its card left out), or, with no lamp to light,
     * its card moves to the model's heads */
    for (int i = 0; i < g_nspr; i++) g_spr[i].decal = 0;   /* a capture drawn again: this draw decides (the option may be off now) */
    if (gta2_view3d_props_objects_begin(u, sizeof *u, g_map_live ? &g_map : NULL)) {
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            if (model[i] || s->kind != K_OBJECT || !s->obj || s->obj_model < 0 || s->obj_model == V3D_SIGNAL_LAMP_KIND || s->flame ||
                s->bullet)
                continue;                            /* a burning thing's flame (code object 0xC5) and a bullet are the effects' */
            v3d_obj_t o = { s->obj, s->obj_model, { s->pos[0], s->pos[1], s->pos[2] }, s->heading, g_fade[i],
                            { (s->part[2] - s->part[0]) * (float)s->atlas_rect[2] / V3D_PX_PER_BLOCK,   /* the card as */
                              (s->part[3] - s->part[1]) * (float)s->atlas_rect[3] / V3D_PX_PER_BLOCK },   /* spr_geom draws it */
                            { g_shade0[i][0], g_shade0[i][1], g_shade0[i][2] } };   /* ...and its light */
            int r = gta2_view3d_props_object(e, &o);
            s->decal = r == 2;                       /* the card stays, laid flat (spr_geom) */
            if (r != 2) model[i] = (uint8_t)r;
        }
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            float at[3];
            if (model[i] || s->kind != K_OBJECT || !s->obj || s->obj_model != V3D_SIGNAL_LAMP_KIND) continue;
            v3d_lamp_t l = { { s->pos[0], s->pos[1], s->pos[2] }, s->heading, s->obj_frame, { s->roof[0], s->roof[1], s->roof[2] },
                             s->roof_ok, g_fade[i] };
            int r = gta2_view3d_props_signal_lamp(e, &l, at);
            if (r == 2) model[i] = 1, gta2_view3d_night_signal(at, l.frame, l.alpha);
            else if (r == 1) memcpy(s->pos, at, sizeof at);
        }
    }
    /* GTA2's tyre marks (v3d_skid_kind), laid on the ground as strips with "3D effects" (gta2_view3d_shadow_skid; the
     * card stays when its strip cannot be drawn, and with "3D effects" on sprites). The strip is the card's rectangle
     * (g3sh_axis), a little over half its size each way so that marks laid one after another join. No age is read
     * for a mark: it fades as its card does (g_fade), and goes when the game removes it. */
    if (gta_menu_gta2_fx3d()) {
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            int sk = !model[i] && s->kind == K_OBJECT && s->obj && s->obj_model >= 0 ? v3d_skid_kind(s->obj_model) : V3D_SKID_NONE;
            if (!sk) continue;
            float axis[3], len = 0, wid = 0, rgb[3], alpha = 0;
            int ok = g3sh_axis(s->corner, axis, &len, &wid) == 0;
            float heading = ok ? atan2f(axis[0], -axis[1]) : s->heading;
            float cx = 0.25f * (s->corner[0][0] + s->corner[1][0] + s->corner[2][0] + s->corner[3][0]);
            float cy = 0.25f * (s->corner[0][1] + s->corner[1][1] + s->corner[2][1] + s->corner[3][1]);
            v3d_skid_style(sk, rgb, &alpha);
            if (gta2_view3d_shadow_skid(cx, cy, s->pos[2], heading, fmaxf(len * 0.56f, 0.055f), fmaxf(wid * 0.68f, 0.042f), rgb,
                                        alpha * g_fade[i]))
                model[i] = 1;
        }
    }
    /* the night's light on the ground (gta2_view3d_night.h): the lamps' pools, then the beams of the headlights the cars
     * above listed, queued as glows just before the flush (ruling K9); the flush draws them whatever "3D effects" says */
    gta2_view3d_night_ground();
    gta2_view3d_shadow_flush(e);
    if (fx)
        for (int i = 0; i < g_nspr; i++)
            if (!model[i] && (g_spr[i].fx_rel >= 0 || g_spr[i].flame || g_spr[i].bullet))
                model[i] = (uint8_t)fx_take(&g_spr[i], i, eye);
    id<MTLBuffer> vb = nil;
    int ncar = 0;
    for (int i = 0; i < g_nspr; i++) ncar += g_spr[i].kind == K_CAR;
    v3d_svert_t *o = sv_room((size_t)g_nspr * SPR_VERTS + (size_t)ncar * 6), *p = o;
    if (!o) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] sprites: no memory for their vertices; left out\n");
        goto cars_end;
    }
    static spr_far_t far[MAX_SPRITES];
    static int start[MAX_SPRITES + 1];
    int nb = 0;
    for (int i = 0; i < g_nspr; i++)
        if (model[i]) continue;
        else if (spr_solid(&g_spr[i])) p += spr_geom(p, &g_spr[i], right);
        else far[nb].d = hypotf(hypotf(g_spr[i].pos[0] - eye[0], g_spr[i].pos[1] - eye[1]), g_spr[i].pos[2] - eye[2]), far[nb++].i = i;
    int nsolid = (int)(p - o);
    for (int i = 0; i < g_nspr; i++)
        if (g_spr[i].kind == K_CAR && !(shadows && model[i])) {   /* a GTA III model with its blob shadow has no rectangle too */
            float c[4][3], uv[4][2];
            float shadow[4] = { 0, 0, 0, 0.35f * g_fade[i] };   /* the cars' (Task 6: alpha 0.35), a little past the box so that it shows */
            v3d_spr_part(g_spr[i].corner, g_spr[i].uv, g_spr[i].part, c, uv);
            p += v3d_spr_ground(p, c, c[0][2] + 0.01f, SHADOW_GROW, shadow, 0);
        }
    int nshadow = (int)(p - o) - nsolid;
    qsort(far, (size_t)nb, sizeof far[0], far_first);
    for (int k = 0; k < nb; k++) start[k] = (int)(p - o), p += spr_geom(p, &g_spr[far[k].i], right);
    start[nb] = (int)(p - o);
    if (p == o) goto cars_end;
    vb = [g_atlas.device newBufferWithBytes:o length:sizeof *o * (size_t)(p - o) options:MTLResourceStorageModeShared];
    if (!vb) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] sprites: no vertex buffer for %d vertices; that frame's sprites left out\n", (int)(p - o));
        goto cars_end;
    }
    spr_bind(e, vb, u);
    if (nsolid) {
        [e setRenderPipelineState:g_spr_pp[0]];
        [e setDepthStencilState:g_ds_on];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)nsolid];
    }
    [e setDepthStencilState:g_ds_test];
    id<MTLRenderPipelineState> sp = nshadow ? spr_blend_pp(5 | 6 << 8) : nil;   /* SRCALPHA, INVSRCALPHA */
    if (sp) {
        [e setRenderPipelineState:sp];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)nsolid vertexCount:(NSUInteger)nshadow];
    }
    /* the props' leaves (they write no depth): after the blob shadows, so that a shadow behind a crown does not darken
     * it, and after the cards' solid pass, so that a card behind a crown does not show through it (the final review's
     * Minor 2); the blended cards, far first, after them. Nothing when there are none ("3D objects" on tiles). */
    gta2_view3d_props_draw_trans(e, u, sizeof *u);
    spr_bind(e, vb, u), [e setDepthStencilState:g_ds_test];
    for (int k = 0; k < nb; k++) {
        id<MTLRenderPipelineState> bp = spr_blend_pp(g_spr[far[k].i].blend);
        if (!bp) continue;
        if (cars && gta2_view3d_cars_glass(e, far[k].d)) spr_bind(e, vb, u), [e setDepthStencilState:g_ds_test];   /* farther glass first */
        if (fx && gta2_view3d_fx_draw(e, far[k].d)) spr_bind(e, vb, u), [e setDepthStencilState:g_ds_test];      /* ...and effects */
        [e setRenderPipelineState:bp];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)start[k] vertexCount:(NSUInteger)(start[k + 1] - start[k])];
    }
cars_end:
    gta2_view3d_props_draw_trans(e, u, sizeof *u);   /* no sprite vertices: the leaves now (a second call does nothing) */
    if (peds) gta2_view3d_peds_end();
    if (fx) gta2_view3d_fx_end(e);                    /* the nearest effects, after every blended sprite */
    if (cars) gta2_view3d_cars_end(e);                /* the nearest see-through car parts, likewise */
    [vb release];
}

/* The tiles' upload and mip levels, before the first pass that samples them. */
static void tiles_blit(id<MTLCommandBuffer> c) {
    if (!g_tiles_mips || !g_tiles || !g_tiles_stage) return;
    id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
    [b copyFromTexture:g_tiles_stage sourceSlice:0 sourceLevel:0 toTexture:g_tiles destinationSlice:0 destinationLevel:0 sliceCount:1024 levelCount:1];
    [b generateMipmapsForTexture:g_tiles];
    [b endEncoding];
    [g_tiles_stage release], g_tiles_stage = nil, g_tiles_mips = 0;
    if (g_tiles_hd && g_tiles_hd_stage) {
        b = [c blitCommandEncoder];
        [b copyFromTexture:g_tiles_hd_stage sourceSlice:0 sourceLevel:0 toTexture:g_tiles_hd destinationSlice:0 destinationLevel:0
                sliceCount:(NSUInteger)g_hd_n levelCount:1];
        [b generateMipmapsForTexture:g_tiles_hd];
        [b endEncoding];
    }
    [g_tiles_hd_stage release], g_tiles_hd_stage = nil;
}

/* ---- GTA2_3D_CHECK=topdown: the 3D city through the game's projection, against its own picture ----
 * The world is drawn in 2D as always. At its end the city is drawn offscreen
 * with the same projection, its faces' classes into a second target, the
 * sprites' screen triangles (the frame's, from the capture's window: image,
 * shadow and a car's second quad) over it as class 255; then v3d_cmp counts,
 * by class, the pixels that differ by more than 24/255 in a channel. Every
 * TD_EVERY frames; a line every 5 s. The 3D picture is drawn unlit and
 * multiplied, pixel by pixel, by the game's own lighting of its tiles: their
 * triangles drawn with their vertex colours (d3ddll's light), so that what
 * is compared is the geometry and the texels; the light levels are measured
 * from that shade (the line's "of lid 0"). GTA2_3D_TOPDOWN_DUMP=DIR: the
 * game's, the 3D (lit so) and the difference (red differs, magenta no 3D
 * face, yellow no tile of the game's, blue masked, else the game's picture
 * dimmed) as PPMs, twice a run: 15 s and 40 s after the check's first
 * frame, or at GTA2_3D_TOPDOWN_DUMP_AT=a,b seconds. */
#define TD_EVERY 10
#define TD_CLASSES 22                                 /* 0 none, 1..20 the faces, 21 a car's top */
#define MAX_MASK 16384
static float g_mask[MAX_MASK][3][2];
static int g_nmask, g_mask_lost;
/* The cars compared, in the game's order among the masked triangles: car
 * spr is drawn after the first mask_at of them, so that what the game drew
 * last at a pixel is what the check keeps there. */
#define MAX_TD_CARS 512
static struct { int spr, mask_at; } g_td_cars[MAX_TD_CARS];
static int g_ntd_cars;
#define TD_WORDS (2 + TD_CLASSES * 5)
#define TD_CAR 21
static uint64_t g_td_ncars;
static uint64_t g_td_acc[TD_WORDS], g_td_checks;   /* added from completion handlers (atomic) */
static uint32_t g_td_t0, g_td_frames;
static int g_td_dumps;
static double g_td_start;

#define MAX_SHADE 65536
static float g_shade[MAX_SHADE][3][5];                 /* the game's tile triangles: x, y, r, g, b a corner */
static float g_shade_b[MAX_SHADE / 4][3][5];         /* ...and the blended ones, shaded under the opaque */
static int g_nshade, g_nshade_b, g_shade_lost;
static uint64_t g_td_cut[2][2][2];                    /* [wall][blend][colour key] tile triangles */
static uint64_t g_td_over, g_td_opaque, g_td_keyed;   /* tile-phase triangles: see-through overlays, opaque, blended but solid */
/* GTA2_3D_CHECK=topdown, what moves: the corners read against the quad the
 * game drew (their projection by sub_004BA4D0: sx = [cam+0x70] + (x - camx)
 * * S / d, sy likewise from +0x74 and y, d = 8 - z + camz, as
 * topdown_matrix; the first triangle's vertices are the quad's 0, 1, 2), a
 * car's second image's shade against its body's, and the cars' place. */
static double g_cc_err, g_cc_sum;
static uint64_t g_cc_n;
static double g_os_sum[2][4], g_os_dmax;
static uint64_t g_os_n;
static double g_cz[3], g_cfoot[2];                   /* cars: z min, max, sum; footprint over image / 64, sum of w and h ratios */
static uint64_t g_cz_n;
static void corner_check(const v3d_sprite_t *s, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    uint32_t cam = MEM32(RENDER_CAM_VA);
    if (!topdown_on() || !cam) return;
    float cx = (float)(int32_t)MEM32(cam + 0x98) / 16384.0f, cy = (float)(int32_t)MEM32(cam + 0x9C) / 16384.0f;
    float cz = (float)(int32_t)MEM32(cam + 0xA0) / 16384.0f, S = (float)(int32_t)MEM32(cam + 0x60) / 16384.0f;
    float ox = (float)MEM32(cam + 0x70), oy = (float)MEM32(cam + 0x74);
    const rvert_t *v[3] = { a, b, c };
    for (int k = 0; k < 3; k++) {
        float d = 8.0f - s->corner[k][2] + cz;
        float sx = ox + (s->corner[k][0] - cx) * S / d, sy = oy + (s->corner[k][1] - cy) * S / d;
        double e = fmax(fabs(sx - v[k]->x), fabs(sy - v[k]->y));
        g_cc_sum += e;
        if (e > g_cc_err) g_cc_err = e;
    }
    g_cc_n++;
    if (s->kind != K_CAR) return;
    float z = s->pos[2];
    if (!g_cz_n || z < g_cz[0]) g_cz[0] = z;
    if (!g_cz_n || z > g_cz[1]) g_cz[1] = z;
    g_cz[2] += z;
    float w = hypotf(s->corner[1][0] - s->corner[0][0], s->corner[1][1] - s->corner[0][1]);
    float h = hypotf(s->corner[3][0] - s->corner[0][0], s->corner[3][1] - s->corner[0][1]);
    g_cfoot[0] += w * V3D_PX_PER_BLOCK / (float)s->atlas_rect[2], g_cfoot[1] += h * V3D_PX_PER_BLOCK / (float)s->atlas_rect[3];
    g_cz_n++;
}
static void over_note(const v3d_sprite_t *s) {
    if (!topdown_on()) return;
    for (int i = 0; i < 4; i++) {
        g_os_sum[0][i] += s->shade[i], g_os_sum[1][i] += s->over_shade[i];
        if (i < 3 && fabs(s->shade[i] - s->over_shade[i]) > g_os_dmax) g_os_dmax = fabs(s->shade[i] - s->over_shade[i]);
    }
    g_os_n++;
}
static void sprite_report(void) {
    if (g_cc_n)
        fprintf(stderr, "[3d] topdown sprites: the game's corners, projected, land on its quads' vertices within %.3f px (mean %.3f, %llu quads)\n",
                g_cc_err, g_cc_sum / (3.0 * (double)g_cc_n), (unsigned long long)g_cc_n);
    if (g_cz_n)
        fprintf(stderr, "[3d] topdown sprites: cars' z %.3f..%.3f (mean %.3f); footprint over image / 64: %.3f x %.3f (%llu cars)\n", g_cz[0],
                g_cz[1], g_cz[2] / (double)g_cz_n, g_cfoot[0] / (double)g_cz_n, g_cfoot[1] / (double)g_cz_n, (unsigned long long)g_cz_n);
    if (g_os_n) {
        double n = (double)g_os_n;
        fprintf(stderr, "[3d] topdown sprites: cars' second images: their shade %.3f %.3f %.3f a %.3f, their bodies' %.3f %.3f %.3f a %.3f "
                "(mean of %llu; largest channel difference %.3f)\n", g_os_sum[1][0] / n, g_os_sum[1][1] / n, g_os_sum[1][2] / n,
                g_os_sum[1][3] / n, g_os_sum[0][0] / n, g_os_sum[0][1] / n, g_os_sum[0][2] / n, g_os_sum[0][3] / n,
                (unsigned long long)g_os_n, g_os_dmax);
    }
    g_cc_err = g_cc_sum = 0, g_cc_n = 0, g_cz_n = 0, g_os_n = 0, g_os_dmax = 0;
    memset(g_cz, 0, sizeof g_cz), memset(g_cfoot, 0, sizeof g_cfoot), memset(g_os_sum, 0, sizeof g_os_sum);
}

static int tri_hook_topdown(const void *vst, const void *va, const void *vb, const void *vc) {
    const rstate_t *st = vst;
    const rvert_t *v[3] = { va, vb, vc };
    if (!g_phase) return 0;
    if (g_state == 0 && tile_overlay(st, v[0], v[1], v[2])) {
        /* Drawn among the tiles but see-through by its vertices' alpha: a shadow or a light pool laid over the
         * ground, which the map does not hold. Its colour is not the tile's light: masked with the sprites. */
        g_td_over++;
        if (g_nmask == MAX_MASK) { g_mask_lost++; return 0; }
        for (int i = 0; i < 3; i++) g_mask[g_nmask][i][0] = v[i]->x, g_mask[g_nmask][i][1] = v[i]->y;
        g_nmask++;
        return 0;
    }
    if (g_state == 0) {
        g_tile_bilinear = st->bilinear, g_ck_tiles++, g_td_opaque += !st->blend, g_td_keyed += st->blend != 0;
        /* walls (their corners at different depths) and lids, by blend and colour key: which tiles the game cuts */
        int wall = fabsf(v[0]->rhw - v[1]->rhw) > 1e-5f || fabsf(v[0]->rhw - v[2]->rhw) > 1e-5f;
        g_td_cut[wall][st->blend != 0][st->colorkey != 0]++;
        tint_note(va, vb, vc);
        /* A see-through tile over the ground (ste's overhead wires, a lid a level up) has its own light:
         * as the last drawn it took the whole block's shade (ste 2.4% differing); left out, the
         * see-through tiles that do show (bil's) lost theirs (bil 5.6%). So the blended and the opaque
         * are shaded apart, and the compare takes the one of the 3D face that shows. */
        int b = st->blend != 0;
        if (b ? g_nshade_b == MAX_SHADE / 4 : g_nshade == MAX_SHADE) { g_shade_lost++; return 0; }
        for (int i = 0; i < 3; i++) {
            float *o = b ? g_shade_b[g_nshade_b][i] : g_shade[g_nshade][i];
            o[0] = v[i]->x, o[1] = v[i]->y, o[2] = v[i]->r, o[3] = v[i]->g, o[4] = v[i]->b;
        }
        if (b) g_nshade_b++; else g_nshade++;
        return 0;
    }
    /* A sprite's: captured as for the 3D view, and drawn in 2D. A car's image
     * and its second one are compared (its top, drawn by the 3D's own code);
     * the rest is masked: the shadow (the 3D has its own), a ped or an
     * object (upright in the 3D, nothing a picture from above can match). */
    int r = sprite_tri(st, v[0], v[1], v[2]);
    int car = g_body >= 0 && g_spr[g_body].kind == K_CAR;
    if (car && r == R_IMAGE) {
        if (g_ntd_cars < MAX_TD_CARS) g_td_cars[g_ntd_cars].spr = g_body, g_td_cars[g_ntd_cars++].mask_at = g_nmask;
        else g_mask_lost++;
        return 0;
    }
    if (car && (r == R_IMAGE2 || r == R_OVER || r == R_OVER2)) return 0;
    if (g_nmask == MAX_MASK) { g_mask_lost++; return 0; }
    for (int i = 0; i < 3; i++) g_mask[g_nmask][i][0] = v[i]->x, g_mask[g_nmask][i][1] = v[i]->y;
    g_nmask++;
    return 0;
}

static void td_dump(id<MTLCommandBuffer> c, id<MTLTexture> color, int n) {
    const char *dir = getenv("GTA2_3D_TOPDOWN_DUMP");
    if (!dir) return;
    id<MTLDevice> dev = color.device;
    NSUInteger W = color.width, H = color.height;
    id<MTLBuffer> b2 = [dev newBufferWithLength:W * H * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> b3 = [dev newBufferWithLength:W * H * 4 options:MTLResourceStorageModeShared];
    id<MTLBuffer> bi = [dev newBufferWithLength:W * H options:MTLResourceStorageModeShared];
    id<MTLBuffer> bs = [dev newBufferWithLength:W * H * 8 options:MTLResourceStorageModeShared];
    if (!b2 || !b3 || !bi || !bs) { [b2 release], [b3 release], [bi release], [bs release]; return; }
    id<MTLBlitCommandEncoder> e = [c blitCommandEncoder];
    MTLOrigin o = MTLOriginMake(0, 0, 0);
    MTLSize sz = MTLSizeMake(W, H, 1);
    [e copyFromTexture:color sourceSlice:0 sourceLevel:0 sourceOrigin:o sourceSize:sz toBuffer:b2 destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
    [e copyFromTexture:g_ck_color sourceSlice:0 sourceLevel:0 sourceOrigin:o sourceSize:sz toBuffer:b3 destinationOffset:0 destinationBytesPerRow:W * 4 destinationBytesPerImage:W * H * 4];
    [e copyFromTexture:g_ck_id sourceSlice:0 sourceLevel:0 sourceOrigin:o sourceSize:sz toBuffer:bi destinationOffset:0 destinationBytesPerRow:W destinationBytesPerImage:W * H];
    [e copyFromTexture:g_ck_shade sourceSlice:0 sourceLevel:0 sourceOrigin:o sourceSize:sz toBuffer:bs destinationOffset:0 destinationBytesPerRow:W * 8 destinationBytesPerImage:W * H * 8];
    [e endEncoding];
    char *base = strdup(dir);
    [c addCompletedHandler:^(id<MTLCommandBuffer> done) {
        (void)done;
        const uint8_t *p2 = b2.contents, *p3 = b3.contents, *pi = bi.contents;
        const __fp16 *ps = bs.contents;
        const char *names[3] = { "2d", "3d", "diff" };
        for (int k = 0; k < 3; k++) {
            char path[1200];
            snprintf(path, sizeof path, "%s/topdown-%d-%s.ppm", base, n, names[k]);
            FILE *f = fopen(path, "wb");
            if (!f) continue;
            fprintf(f, "P6\n%lu %lu\n255\n", (unsigned long)W, (unsigned long)H);
            for (NSUInteger i = 0; i < W * H; i++) {
                const uint8_t *a = p2 + 4 * i, *b3 = p3 + 4 * i;
                const __fp16 *sh = ps + 4 * i;               /* R G B A */
                uint8_t b[3], rgb[3];                        /* the 3D picture lit by the game's shade, B G R */
                for (int j = 0; j < 3; j++) {
                    float v = (float)b3[j] * (pi[i] == 64 ? 1.0f : (float)sh[2 - j]);   /* a car's top: lit by its own shade */
                    b[j] = (uint8_t)(v > 255 ? 255 : v < 0 ? 0 : v + 0.5f);
                }
                if (k == 0) rgb[0] = a[2], rgb[1] = a[1], rgb[2] = a[0];
                else if (k == 1) rgb[0] = b[2], rgb[1] = b[1], rgb[2] = b[0];
                else {
                    int d = 0;
                    for (int j = 0; j < 3; j++) d |= abs((int)a[j] - (int)b[j]) > 24;
                    if (pi[i] == 255) rgb[0] = 0, rgb[1] = 0, rgb[2] = 160;
                    else if (pi[i] != 64 && (float)sh[3] < 0.5f) rgb[0] = 255, rgb[1] = 230, rgb[2] = 0;
                    else if (pi[i] == 0) rgb[0] = 255, rgb[1] = 0, rgb[2] = 255;
                    else if (d) rgb[0] = 255, rgb[1] = 0, rgb[2] = 0;
                    else rgb[0] = a[2] / 3, rgb[1] = a[1] / 3, rgb[2] = a[0] / 3;
                }
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
        }
        fprintf(stderr, "[3d] topdown: dump %d written to %s\n", n, base);
        [b2 release], [b3 release], [bi release], [bs release];
        free(base);
    }];
}

static void td_report(void) {
    uint32_t t = hle_ticks_ms();
    if (!g_td_t0) g_td_t0 = t;
    if (t - g_td_t0 < 5000) return;
    g_td_t0 = t;
    uint64_t a[TD_WORDS], checks = __atomic_exchange_n(&g_td_checks, 0, __ATOMIC_RELAXED);
    for (int i = 0; i < TD_WORDS; i++) a[i] = __atomic_exchange_n(&g_td_acc[i], 0, __ATOMIC_RELAXED);
    if (!checks) return;
    uint64_t px = 0, diff = 0;
    for (int k = 0; k < TD_CLASSES; k++) px += a[2 + k * 5], diff += a[3 + k * 5];
    uint64_t all = a[0] + a[1] + px;
    uint32_t cam = MEM32(RENDER_CAM_VA);
    fprintf(stderr, "[3d] topdown: %.2f%% pixels differ by > 24/255 (%llu frames compared; of the picture %.1f%% masked as sprites and overlays, "
            "%.1f%% without a tile of the game's; camera %.2f %.2f %.2f)\n", px ? 100.0 * (double)diff / (double)px : 0.0,
            (unsigned long long)checks, 100.0 * (double)a[0] / (double)(all + !all), 100.0 * (double)a[1] / (double)(all + !all),
            cam ? (int32_t)MEM32(cam + 0x98) / 16384.0 : 0, cam ? (int32_t)MEM32(cam + 0x9C) / 16384.0 : 0,
            cam ? (int32_t)MEM32(cam + 0xA0) / 16384.0 : 0);
    static const char *kinds[5] = { "lid", "left", "right", "top", "bottom" };
    char line[2400];
    const uint64_t *z = a + 2;                               /* class 0: no 3D face */
    int n = snprintf(line, sizeof line, "[3d] topdown by face: no 3D face %.2f%% of pixels (%.1f%% differ)",
                     px ? 100.0 * (double)z[0] / (double)px : 0.0, z[0] ? 100.0 * (double)z[1] / (double)z[0] : 0.0);
    const uint64_t *l0 = a + 2 + 1 * 5;                      /* lid, light 0 */
    double s0 = l0[0] ? (double)l0[2] / (double)l0[0] : 0;
    for (int k = 1; k < TD_CAR && n < (int)sizeof line - 160; k++) {
        const uint64_t *q = a + 2 + k * 5;
        if (!q[0] || q[0] * 1000 < px) continue;             /* under 0.1% of the picture: left out of the line */
        double sh = (double)q[2] / (double)q[0];
        n += snprintf(line + n, sizeof line - (size_t)n, "; %s light %d %.1f%% (%.1f%% differ, game shade %.1f = %.3f of lid 0, "
                      "luma game %.1f 3D %.1f)", kinds[(k - 1) / 4], (k - 1) % 4, 100.0 * (double)q[0] / (double)px,
                      100.0 * (double)q[1] / (double)q[0], sh, s0 > 0 ? sh / s0 : 0.0, (double)q[3] / (double)q[0],
                      (double)q[4] / (double)q[0]);
    }
    fprintf(stderr, "%s\n", line);
    const uint64_t *q = a + 2 + TD_CAR * 5;
    fprintf(stderr, "[3d] topdown cars: their tops %.2f%% of the picture, %.2f%% of those pixels differ by > 24/255 (luma game %.1f 3D %.1f; "
            "%llu car tops drawn in the compared frames)\n", px ? 100.0 * (double)q[0] / (double)px : 0.0,
            q[0] ? 100.0 * (double)q[1] / (double)q[0] : 0.0, q[0] ? (double)q[3] / (double)q[0] : 0.0, q[0] ? (double)q[4] / (double)q[0] : 0.0,
            (unsigned long long)g_td_ncars);
    g_td_ncars = 0;
    sprite_report();
    fprintf(stderr, "[3d] topdown: the game's tile triangles: %llu opaque, %llu blended with solid vertices (their light not taken as the shade), %llu see-through "
            "overlays (shadows, light pools) masked\n", (unsigned long long)g_td_opaque, (unsigned long long)g_td_keyed,
            (unsigned long long)g_td_over);
    fprintf(stderr, "[3d] topdown: tile triangles by blend and colour key (none/key/blend/both): lids %llu %llu %llu %llu, walls %llu %llu %llu %llu\n",
            (unsigned long long)g_td_cut[0][0][0], (unsigned long long)g_td_cut[0][0][1], (unsigned long long)g_td_cut[0][1][0],
            (unsigned long long)g_td_cut[0][1][1], (unsigned long long)g_td_cut[1][0][0], (unsigned long long)g_td_cut[1][0][1],
            (unsigned long long)g_td_cut[1][1][0], (unsigned long long)g_td_cut[1][1][1]);
    memset(g_td_cut, 0, sizeof g_td_cut);
    g_td_opaque = g_td_keyed = g_td_over = 0;
    if (g_mask_lost) fprintf(stderr, "[3d] topdown: %d sprite triangles not masked (the list is full)\n", g_mask_lost), g_mask_lost = 0;
    if (g_shade_lost) fprintf(stderr, "[3d] topdown: %d tile triangles not shaded (the list is full)\n", g_shade_lost), g_shade_lost = 0;
}

static void topdown_check(id<MTLCommandBuffer> c, id<MTLTexture> color) {
    if (++g_td_frames % TD_EVERY) return;
    float vp[16], cam[3];
    if (topdown_matrix((float)color.width, (float)color.height, vp, cam) != 0) return;
    g_ck_color = sized(g_ck_color, color, MTLPixelFormatBGRA8Unorm, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    g_ck_id = sized(g_ck_id, color, MTLPixelFormatR8Uint, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    g_ck_depth = sized(g_ck_depth, color, MTLPixelFormatDepth32Float, MTLTextureUsageRenderTarget);
    if (!g_ck_color || !g_ck_id || !g_ck_depth || !g_tiles) return;
    static int said;
    if (!said) {
        uint32_t rc = MEM32(RENDER_CAM_VA);
        said = 1, fprintf(stderr, "[3d] topdown: the game's projection: camera %.3f %.3f %.3f, scale %.2f px a block at depth 1, "
                          "centre %u %u, target %lux%lu\n", cam[0], cam[1], cam[2], (int32_t)MEM32(rc + 0x60) / 16384.0,
                          MEM32(rc + 0x70), MEM32(rc + 0x74), (unsigned long)color.width, (unsigned long)color.height);
    }
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = g_ck_color;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear, pd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    pd.colorAttachments[1].texture = g_ck_id;
    pd.colorAttachments[1].loadAction = MTLLoadActionClear, pd.colorAttachments[1].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pd.colorAttachments[1].storeAction = MTLStoreActionStore;
    pd.depthAttachment.texture = g_ck_depth;
    pd.depthAttachment.loadAction = MTLLoadActionClear, pd.depthAttachment.clearDepth = 1.0;
    pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    v3d_uni_t u;
    float eye[3] = { cam[0], cam[1], 8.0f + cam[2] };
    uniforms(&u, vp, eye, 0, 0);                             /* unlit: the game's own lighting is applied in v3d_cmp */
    draw_city(e, 1, vp, eye, 0, &u);
    /* The masked triangles (not compared) and the cars' tops, in the game's
     * order. A car's top is the 3D view's own geometry (v3d_spr_box, the
     * game's corners and UVs) at the plane the game draws it at, its z (the
     * 3D box stands V3D_CAR_HEIGHT above it), a thousandth of a block up so
     * that the road under it does not hide it; lit by its own shade. */
    id<MTLBuffer> mb = g_nmask ? [color.device newBufferWithBytes:g_mask length:sizeof(float) * 6 * (size_t)g_nmask
                                                          options:MTLResourceStorageModeShared] : nil;
    v3d_svert_t *cv = g_ntd_cars && g_atlas ? sv_room((size_t)g_ntd_cars * 12) : NULL;
    static int cstart[MAX_TD_CARS + 1];
    int nv = 0;
    for (int i = 0; cv && i < g_ntd_cars; i++) {           /* a car's top, then its second image over it */
        const v3d_sprite_t *sp = &g_spr[g_td_cars[i].spr];
        float c[4][3], uv[4][2], rect[4];
        v3d_spr_part(sp->corner, sp->uv, sp->part, c, uv);
        for (int k = 0; k < 4; k++) c[k][2] += 0.001f;
        spr_rect(sp, rect);
        cstart[i] = nv;
        nv += v3d_spr_box(cv + nv, c, 0, uv, rect, sp->shade, 0, 64);
        nv += over_geom(cv + nv, sp, 0, 0.002f, 64);
    }
    cstart[g_ntd_cars] = nv;
    id<MTLBuffer> cb = cv ? [color.device newBufferWithBytes:cv length:sizeof *cv * (size_t)nv options:MTLResourceStorageModeShared] : nil;
    float size[2] = { (float)color.width, (float)color.height };
    [e setCullMode:MTLCullModeNone];
    for (int i = 0, m = 0; i <= g_ntd_cars; i++) {
        int upto = i < g_ntd_cars ? g_td_cars[i].mask_at : g_nmask;
        if (upto > m && mb) {
            [e setRenderPipelineState:g_mask_pp];
            [e setDepthStencilState:g_ds_off];
            [e setVertexBuffer:mb offset:0 atIndex:0];
            [e setVertexBytes:size length:sizeof size atIndex:1];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)m * 3 vertexCount:(NSUInteger)(upto - m) * 3];
        }
        m = upto;
        if (i == g_ntd_cars || !cb) continue;
        [e setRenderPipelineState:g_spr_pp[1]];
        [e setDepthStencilState:g_ds_test];
        [e setVertexBuffer:cb offset:0 atIndex:0];
        [e setVertexBytes:&u length:sizeof u atIndex:1];
        [e setFragmentBytes:&u length:sizeof u atIndex:0];
        [e setFragmentTexture:g_atlas atIndex:0];
        [e setFragmentSamplerState:g_smp[g_spr_bilinear != 0][0] atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)cstart[i] vertexCount:(NSUInteger)(cstart[i + 1] - cstart[i])];
    }
    [mb release], [cb release];
    g_td_ncars += (uint64_t)g_ntd_cars;
    [e endEncoding];
    /* The game's lighting: its tile triangles, with their vertex colours, in its order. */
    /* Two of them: the opaque tiles' and the blended tiles'. The compare takes the blended one where the
     * 3D face seen is flat (the see-through tile is what shows) and it has one, else the opaque one. */
    g_ck_shade = sized(g_ck_shade, color, MTLPixelFormatRGBA16Float, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    g_ck_shade_b = sized(g_ck_shade_b, color, MTLPixelFormatRGBA16Float, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    if (!g_ck_shade || !g_ck_shade_b) return;
    for (int k = 0; k < 2; k++) {
        MTLRenderPassDescriptor *sp = [MTLRenderPassDescriptor renderPassDescriptor];
        sp.colorAttachments[0].texture = k ? g_ck_shade : g_ck_shade_b;
        sp.colorAttachments[0].loadAction = MTLLoadActionClear, sp.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        sp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> se = [c renderCommandEncoderWithDescriptor:sp];
        int n = k ? g_nshade : g_nshade_b;
        id<MTLBuffer> sb = [color.device newBufferWithBytes:k ? (void *)g_shade : (void *)g_shade_b length:sizeof(float) * 15 * (size_t)n
                                                    options:MTLResourceStorageModeShared];
        if (sb) {
            float size[2] = { (float)color.width, (float)color.height };
            [se setRenderPipelineState:g_shade_pp];
            [se setCullMode:MTLCullModeNone];
            [se setVertexBuffer:sb offset:0 atIndex:0];
            [se setVertexBytes:size length:sizeof size atIndex:1];
            [se drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)n * 3];
            [sb release];
        }
        [se endEncoding];
    }
    id<MTLBuffer> cnt = [color.device newBufferWithLength:sizeof(uint32_t) * TD_WORDS options:MTLResourceStorageModeShared];
    if (!cnt) return;
    memset(cnt.contents, 0, cnt.length);
    id<MTLComputeCommandEncoder> k = [c computeCommandEncoder];
    [k setComputePipelineState:g_cmp_pp];
    [k setTexture:color atIndex:0];
    [k setTexture:g_ck_color atIndex:1];
    [k setTexture:g_ck_id atIndex:2];
    [k setTexture:g_ck_shade atIndex:3];
    [k setTexture:g_ck_shade_b atIndex:4];
    [k setBuffer:cnt offset:0 atIndex:0];
    [k dispatchThreads:MTLSizeMake(color.width, color.height, 1) threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
    [k endEncoding];
    [c addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if (done.status == MTLCommandBufferStatusCompleted) {
            const uint32_t *v = cnt.contents;
            for (int i = 0; i < TD_WORDS; i++) __atomic_fetch_add(&g_td_acc[i], v[i], __ATOMIC_RELAXED);
            __atomic_fetch_add(&g_td_checks, 1, __ATOMIC_RELAXED);
        }
        [cnt release];
    }];
    double t = now_s();
    if (!g_td_start) g_td_start = t;
    static double at[2] = { -1, -1 };               /* GTA2_3D_TOPDOWN_DUMP_AT=a,b: seconds after the check's first frame */
    if (at[0] < 0) {
        const char *e = getenv("GTA2_3D_TOPDOWN_DUMP_AT");
        at[0] = 15, at[1] = 40;
        if (e && sscanf(e, "%lf,%lf", &at[0], &at[1]) < 1) at[0] = 15;
    }
    if (g_td_dumps < 2 && t - g_td_start > at[g_td_dumps]) td_dump(c, color, ++g_td_dumps);
}

/* ---- the live camera: behind the player, and the render rectangle widened while drawn ----
 *
 * Addresses from GTA 2 Recompiled (MIT, almost-drowned-rat, commit f0dbee9,
 * docs/re/: camera_distance.md, framerate.md, minimap.md), each checked in
 * this lift (src/recomp/gen_gta2) where said.
 *
 * The player. The draw (sub_00461960, whose top is gta2_view3d_draw_begin)
 * calls sub_0045A5A0 with the game [0x5EB4FC] in ecx, which sets the render
 * camera [0x5E3CC4] = [game+0x1C] + 0x14C (0x0045A5A0..0x0045A5AE), as
 * gta2_fps.c's render_cam() takes it. The reference's player is game+0x38
 * (gta2_replay.c logs it); the two are compared at run time and the first
 * difference logged. [game+0x1C] is used throughout: it is the player whose
 * camera is drawn, and so the one whose rectangles are widened.
 *
 * The target. The ped is player+0x2C4 (0x004A7FA2), its place +0x1AC (Q14),
 * its heading [ped+0x168]+0x40 (Ang16); its car [ped+0x16C] (sub_00416B60),
 * the car's sprite [car+0x50] (sub_0041E430/E440/E450 read its +0x14, +0x18,
 * +0x1C), the sprite's heading +0x00. The player's camera tick (0x004A7F4D)
 * switches on the control mode player+0x68 through the table at 0x4A81CC
 * (read from gta2.exe: 0x4A7F8F, 0x4A7F62, 0x4A8013, 0x4A806C): mode 0 the
 * logic camera +0x90 follows the ped, mode 1 it is moved by the keys, and in
 * modes 2 and 3 the aux camera player+0x208 follows [player+0x2C8] (a ped,
 * sub_0041F410) or [player+0x2CC] (an object, sub_0041EE30) and is the one
 * copied to the render camera (0x004A80B5, the rep movsd at 0x004A80D2). The
 * aux camera keeps its target: sub_0041F410 stores the ped at cam+0x34 and
 * clears cam+0x38 (0x0041F41D..0x0041F424), sub_0041EE30 the object at
 * cam+0x38 and clears +0x34 (0x0041EE3D..0x0041EE44); an object's place is
 * its sprite's, [obj+0x50] (sub_0041E430). The 3D camera follows that
 * target in modes 2 and 3, from behind and above as always.
 *
 * Drawn where it is drawn. With --fps, gta2_fps_sprite moves a sprite to its
 * blended place for the draw; the camera takes the target's sprite as the
 * hook saw it (gta2_view3d_sprite: the car's or object's sprite by address,
 * a ped's by [[sprite+8]+0x7C], see the file comment), so that it moves
 * with the picture, and the game's own fields when it was not drawn.
 *
 * The speed: no car speed field was taken; the target's speed is measured
 * across world ticks (v3d_speed_note), for the car's camera distance.
 *
 * The render rectangle. The game picks what it draws by the render camera's
 * rectangles (+0x78..+0x84 the view, +0x20..+0x2C with the margin; written
 * by sub_0041E7A0, which only the camera tick calls: 0x0041F3E0 in
 * sub_0041F2F0, from 0x004A7FC0..0x004A80BD). With the 3D view drawing, they
 * are widened by RECT_F about their centre in gta2_view3d_draw_begin and put
 * back in gta2_view3d_draw_end (0x0045A619): sub_0045A5A0 runs straight from
 * the one to the other (0x0045A5A0..0x0045A614, calls only, no way out), so
 * no tick runs in between. The put-back is keyed on the hold, not on the
 * option: F9 between the two still restores. The logic camera (+0x90) is
 * never written. The block renderer does not use these rectangles (its
 * ranges come from +0x98, +0xA0 and +0xA4, 0x00472162..0x004721C2), so they
 * cannot fill its 1500-block lists (the guard gta2_tile_full at 0x0046BB9A
 * logs when one is full; its peak is in the report below).
 *
 * RECT_F, measured (Task 7, classic-driving, 3D on). The rectangles choose
 * the sprites the game calls (sub_00447390, called three times by the draw
 * at 0x0045A5D4..0x0045A5EA, turns +0x78..+0x84 into map cells,
 * 0x004473AB..0x0044743E, for sub_00446D60's lists): x3 raised the calls of
 * sub_004BE060 from 11.8 to 20.2 a frame (work/t7/r2). The game projects each
 * to the screen, and d3ddll's gbh_DrawQuad (0x00E043D0, into sub_00E02CC0)
 * drops a quad whose bounds lie off it ([0xE43E08..0xE43E14],
 * 0x00E02DDF..0x00E02E29, to 0x00E031C5); with that drop in place no sprite
 * more reached the view (work/t7/r1). While this pass draws, the drop is
 * passed over inside a sprite's draw (gta2_view3d_offscreen_kept, patched in
 * by tools/patch_gen_gta2.py), and the sprites drawn a frame over the run's
 * eight 5 s windows were (work/t7/r1c): x1 13.0, x2 16.9, x3 20.4, x4 22.9;
 * each step brings fewer (3.9, 3.5, 2.5) but none brings none, and the block
 * lists stay at their peak of 142 of 1500 (they do not use these rectangles).
 * So F is 4, the sweep's top; the replays at x4, F9 pressed six times,
 * differ in no tick (work/t7/r3c, r3d). GTA2_3D_RECT_F sets another factor for a measurement. */
#define RECT_F 4.0f
#define PLAYER_OF_GAME 0x1Cu
#define TICK16() ((uint32_t)MEM16(TICK_VA))
static v3d_rect_hold_t g_rect;
static float g_rect_f = -1;
static v3d_speed_t g_speed;
static int g_src = -1;                               /* the source followed last */
static uint32_t g_tgt_ped, g_tgt_spr;                /* this frame's target, to be seen drawn */
static int g_tgt_seen;
static double g_draw_t;                              /* when this frame's draw began (s, the clock) */
static float g_game_a;                               /* ...its blend */
static uint32_t g_game_n;                            /* ...its ticks */
/* The target as drawn (target_note): its place and heading; after live_camera, g_tgt_head is the heading the camera
 * followed (the ped's own [ped+0x168]+0x40 on foot, the car's sprite in a car), which the radar's centre shows. Both
 * headings are gta2_view3d_cam.h's (v3d_heading_of_ang16: 0 north, clockwise), as g_cam.yaw is. */
static float g_tgt_pos[3], g_tgt_head;
static uint32_t g_rect_t0;
static uint64_t g_rect_frames, g_rect_spr, g_rect_changed;
uint32_t gta2_tile_peak(void);                      /* gta2_widescreen.c: the block lists' peak */

static float rect_f(void) {
    if (g_rect_f < 0) {
        const char *e = getenv("GTA2_3D_RECT_F");
        g_rect_f = e ? (float)atof(e) : RECT_F;
        if (!(g_rect_f >= 1.0f && g_rect_f <= 8.0f)) g_rect_f = RECT_F;
        if (e) fprintf(stderr, "[3d] render rect: x%.2f (GTA2_3D_RECT_F)\n", g_rect_f);
    }
    return g_rect_f;
}
static uint32_t player_of(void) {
    uint32_t game = MEM32(GAME_VA);
    if (!game) return 0;
    uint32_t p = MEM32(game + PLAYER_OF_GAME), ref = MEM32(game + 0x38);
    static int said, said_differ;
    if (!said && p) said = 1, fprintf(stderr, "[3d] camera: the player [game+0x1C] %08X, the reference's [game+0x38] %08X: %s\n",
                                      p, ref, p == ref ? "the same" : "different");
    else if (said && p != ref && !said_differ)
        said_differ = 1, fprintf(stderr, "[3d] camera: the player [game+0x1C] %08X differs from [game+0x38] %08X; [game+0x1C] followed\n", p, ref);
    return p;
}
static void place_q14(uint32_t at, v3d_place_t *p) {
    p->ok = 1;
    for (int i = 0; i < 3; i++) p->pos[i] = (float)(int32_t)MEM32(at + 4 * (uint32_t)i) / 16384.0f;
}
static void place_of_sprite(uint32_t spr, v3d_place_t *p) {
    if (!spr) return;
    place_q14(spr + 0x14, p);
    p->heading = v3d_heading_of_ang16(MEM16(spr));
}
static void place_of_ped(uint32_t ped, v3d_place_t *on_foot, v3d_place_t *car) {
    if (!ped) return;
    uint32_t phys = MEM32(ped + 0x168), veh = MEM32(ped + 0x16C);
    place_q14(ped + 0x1AC, on_foot);
    on_foot->heading = phys ? v3d_heading_of_ang16(MEM16(phys + 0x40)) : g_cam.yaw;
    if (veh) place_of_sprite(MEM32(veh + 0x50), car);
}
/* The game's state for the target, and what to look for among the frame's sprites. */
static uint32_t live_read(v3d_live_in_t *in, uint32_t *ped_out, uint32_t *spr_out) {
    memset(in, 0, sizeof *in);
    *ped_out = *spr_out = 0;
    uint32_t player = player_of();
    if (!player) return 0;
    in->mode = (int)MEM32(player + 0x68);
    uint32_t ped = MEM32(player + 0x2C4), aux = player + 0x208, aux_ped = 0, aux_obj = 0;
    if (in->mode == 2 || in->mode == 3)              /* the aux camera's targets mean something only while it is drawn */
        aux_ped = MEM32(aux + 0x34), aux_obj = MEM32(aux + 0x38);
    place_of_ped(ped, &in->ped, &in->car);
    place_of_ped(aux_ped, &in->aux_ped, &in->aux_car);
    if (aux_obj) place_of_sprite(MEM32(aux_obj + 0x50), &in->aux_obj);
    uint32_t rc = player + 0x14C;                    /* the render camera's centre, at the last target's height */
    in->centre.ok = 1;
    in->centre.pos[0] = (float)(int32_t)MEM32(rc + 0x98) / 16384.0f, in->centre.pos[1] = (float)(int32_t)MEM32(rc + 0x9C) / 16384.0f;
    in->centre.pos[2] = g_cam.have ? g_cam.tgt[2] : 2.0f;
    in->centre.heading = g_cam.yaw;
    v3d_target_t t;
    switch (v3d_pick_target(in, 0, &t)) {
    case V3D_SRC_PED: *ped_out = ped; break;
    case V3D_SRC_AUX_PED: *ped_out = aux_ped; break;
    case V3D_SRC_CAR: *spr_out = MEM32(MEM32(ped + 0x16C) + 0x50); break;
    case V3D_SRC_AUX_CAR: *spr_out = MEM32(MEM32(aux_ped + 0x16C) + 0x50); break;
    case V3D_SRC_AUX_OBJ: *spr_out = MEM32(aux_obj + 0x50); break;
    default: break;
    }
    return player;
}
/* gta2_view3d_sprite: is this the target, as drawn? */
static void target_note(uint32_t spr, uint32_t type, const float pos[3], float heading) {
    uint32_t own = g_tgt_ped && type == 3 ? MEM32(spr + 8) : 0;   /* the ped is [owner+0x7C], as sub_004BE060 takes it */
    if (!(g_tgt_spr && spr == g_tgt_spr) && !(own && MEM32(own + 0x7C) == g_tgt_ped)) return;
    memcpy(g_tgt_pos, pos, sizeof g_tgt_pos), g_tgt_head = heading, g_tgt_seen = 1;
}

/* The time the camera moves by: the game's, as the picture shows it. With
 * --fps the sprites are drawn at lerp(the tick before, the last tick,
 * gta2_fps_alpha()) (gta2_fps.c); without, at the last tick (alpha 1). So a
 * draw shows the world at (ticks - 1 + alpha) ticks of 33 ms, the world tick
 * counter (0x5E5BF8) unwrapped (v3d_game_time). The camera eased by this time
 * eases with the sprites it follows, not with the moment the draw happens to
 * run (the draws come unevenly: 13 and 20 ms apart at 60). While the game is
 * paused the counter holds but the blend keeps cycling over sprites that do
 * not move: the time never runs back, so it stands, and the camera with it. */
float gta2_fps_alpha(void);
static v3d_gtime_t g_gtime;
static void game_time(void) {
    g_game_a = gta2_fps_alpha();
    g_game_t = v3d_game_time(&g_gtime, TICK16(), g_game_a);
    g_game_n = g_gtime.n;
}

/* At the top of a draw the 3D pass will draw: the target to look for, and the rectangles widened. */
static void live_begin(void) {
    v3d_live_in_t in;
    g_tgt_seen = 0;
    uint32_t player = live_read(&in, &g_tgt_ped, &g_tgt_spr);
    g_draw_rect_ok = 0;
    g_draw_t = now_s();
    game_time();
    if (!player) return;
    uint32_t cam = player + 0x14C;
    /* kept inside the map's bounds as sub_0041E7A0 keeps it ([0x5E3DC8] and [0x5E3E30], 0x0041E854..0x0041E889) */
    v3d_rect_frame_begin(&g_rect, 1, (uint32_t *)(void *)&MEM32(cam), rect_f(), (int32_t)MEM32(0x005E3DC8u), (int32_t)MEM32(0x005E3E30u));
    for (int i = 0; i < 4; i++) g_draw_rect[i] = (float)(int32_t)MEM32(cam + v3d_rect_off[i]) / 16384.0f;
    v3d_rect_game(&g_rect, (uint32_t *)(void *)&MEM32(cam), g_game_view, g_game_margin);   /* the game's own (not widened) */
    g_draw_rect_ok = 1;
}
/* At the world's end (0x0045A619), whatever the option says now. */
static void live_end(void) {
    int changed = v3d_rect_frame_end(&g_rect);
    if (changed > 0) {
        static int said;
        g_rect_changed += (uint64_t)changed;
        if (!said) said = 1, fprintf(stderr, "[3d] render rect: %d of its words were written during the draw; left as written\n", changed);
    }
}
/* Every 5 s: the factor and what it brings. */
static void live_report(int nspr) {
    uint32_t t = hle_ticks_ms();
    if (!g_rect_t0) g_rect_t0 = t;
    g_rect_frames++, g_rect_spr += (uint64_t)nspr;
    if (t - g_rect_t0 < 5000) return;
    fprintf(stderr, "[3d] render rect ×%.2f: %.1f sprites drawn a frame over %llu frames, %.1f of them faded, %.1f off-screen tests passed over; "
            "the block lists' peak %u of 1500\n",
            rect_f(), (double)g_rect_spr / (double)g_rect_frames, (unsigned long long)g_rect_frames,
            (double)g_fade_n / (double)g_rect_frames, (double)g_ck_offscreen / (double)g_rect_frames, gta2_tile_peak());
    g_rect_t0 = t, g_rect_frames = g_rect_spr = g_fade_n = g_ck_offscreen = 0;
}

/* The pass: the target, its speed, the camera, and the snaps logged. */
static int solid_cb(void *ctx, float x, float y, float z) { return v3d_solid(ctx, x, y, z); }
static void live_camera(void) {
    v3d_live_in_t in;
    uint32_t ped, spr;
    v3d_target_t t;
    memset(&t, 0, sizeof t);
    live_read(&in, &ped, &spr);
    int src = v3d_pick_target(&in, 0, &t);
    if (src == V3D_SRC_NONE) {                       /* not in a game: where the camera was */
        t.x = g_cam.tgt[0], t.y = g_cam.tgt[1], t.z = g_cam.tgt[2], t.heading = g_cam.yaw;
    }
    float tick_pos[3] = { t.x, t.y, t.z };
    t.speed = v3d_speed_note(&g_speed, TICK16(), src, tick_pos);
    if (g_tgt_seen && ((ped && ped == g_tgt_ped) || (spr && spr == g_tgt_spr))) {   /* as drawn */
        t.x = g_tgt_pos[0], t.y = g_tgt_pos[1], t.z = g_tgt_pos[2];
        if (spr) t.heading = g_tgt_head;             /* a ped's heading stays its own ([ped+0x168]+0x40) */
    }
    if (src != g_src) {
        static int n;
        if (n++ < 100) fprintf(stderr, "[3d] camera: following %s (mode %d, tick %u)\n", v3d_src_name[src], in.mode, TICK16());
        g_src = src;
    }
    float was[3] = { g_cam.tgt[0], g_cam.tgt[1], g_cam.tgt[2] };
    int had = g_cam.have;
    double now = g_game_t, dt = g_cam_t >= 0 ? now - g_cam_t : 0;   /* the game's time (game_time) */
    if (dt < 0) dt = 0;
    if (dt > 0.25) dt = 0.25;                        /* a long stall eases on, not in one step */
    /* GTA III's camera with F10's "3D controls" at GTA III, on the player in control (mode 0) on foot or in a car;
     * otherwise today's, which a later GTA III update starts from as it is. */
    int c3 = gta2_controls3d_wanted() && in.mode == 0 && (src == V3D_SRC_PED || src == V3D_SRC_CAR), snapped;
    static v3d_cam_in_t ci_held = { .dist = 1 };     /* the looks and the distance of the last drain */
    if (c3) {
        v3d_cam_in_t ci;
        if (dt > 0 || !g_cam.have) gta2_controls3d_cam_input(src == V3D_SRC_CAR, &ci), ci_held = ci;
        else {                                       /* the game time stands: the presses wait, the turn too until 0.1 s (C18) */
            gta2_controls3d_cam_still();
            ci = ci_held;
            ci.d_yaw = ci.d_pitch = 0, ci.centre = ci.set_yaw = 0;
        }
        snapped = v3d_cam_update_gta3(&g_cam, &t, &ci, dt, g_map_live ? solid_cb : NULL, &g_map);
    } else {
        if (gta2_controls3d_wanted()) {              /* a death, a bust, a cut scene: the player's turn meanwhile is dropped */
            v3d_cam_in_t drop;
            gta2_controls3d_cam_input(src == V3D_SRC_CAR, &drop);
        }
        g_cam.gta3 = 0;
        snapped = v3d_cam_update(&g_cam, &t, dt, g_map_live ? solid_cb : NULL, &g_map);
    }
    g_cam3_ok = c3 && src == V3D_SRC_PED;
    g_cam3_yaw = g_cam.yaw;
    g_tgt_head = t.heading;                          /* the last target's heading, for the radar's centre (read above only when seen) */
    if (snapped) {
        static int n;
        if (n++ < 200)
            fprintf(stderr, "[3d] camera snapped: %s at %.1f %.1f %.1f, %s (tick %u)\n", v3d_src_name[src], t.x, t.y, t.z,
                    had ? "moved" : "the first frame", TICK16());
        if (had && n <= 200) fprintf(stderr, "[3d] camera snapped: from %.1f %.1f %.1f, %.1f blocks\n", was[0], was[1], was[2],
                                     hypotf(hypotf(t.x - was[0], t.y - was[1]), t.z - was[2]));
    }
    g_cam_t = now;
    /* GTA2_3D_CAM_LOG=1, a line a frame for the evenness: [cam3d] the eye and the target (work/t7/even3d.py),
     * the target's Ang16 as the game holds it (-1: none) and the heading and yaw it became (radians, the
     * camera's frame), for the heading's check (work/camfix);
     * and [cam] in GTA1's form (work/cam/even.py: the eye in Q14, the blend a, the draw's clock t in us, the ticks n). */
    static int log = -1;
    if (log < 0) log = getenv("GTA2_3D_CAM_LOG") != NULL;
    if (log) {
        uint32_t phys = ped ? MEM32(ped + 0x168) : 0;
        int ang = spr ? (int)MEM16(spr) : phys ? (int)MEM16(phys + 0x40) : -1;
        fprintf(stderr, "[cam3d] t %llu tick %u eye %.4f %.4f %.4f tgt %.4f %.4f %.4f seen %d src %d ang %d head %.4f yaw %.4f"
                " c3 %d orbit %.4f pitch %.4f dist %d\n",
                (unsigned long long)(g_draw_t * 1e9), TICK16(),
                g_cam.eye[0], g_cam.eye[1], g_cam.eye[2], t.x, t.y, t.z, g_tgt_seen, src, ang, t.heading, g_cam.yaw,
                c3, g_cam.orbit, g_cam.pitch, ci_held.dist);
        fprintf(stderr, "[cam] x %d %d %d a %.4f t %llu n %u\n", (int)(g_cam.eye[0] * 16384.0f), (int)(g_cam.eye[1] * 16384.0f),
                (int)(g_cam.eye[2] * 16384.0f), (double)g_game_a, (unsigned long long)(g_draw_t * 1e6), g_game_n - 1);
    }
}

/* ---- the mission arrows (gta2_view3d_arrow.h) ----
 * The game's arrows, from GTA 2 Recompiled (MIT, commit f0dbee9, docs/re/)
 * as the brief gives them, each checked here in the lift:
 *  - the manager is the HUD's [0x672F40] + 0x1F18: sub_0045A5A0 calls the HUD
 *    (sub_004CA440) with ecx = [0x672F40] (0x0045A619..0x0045A61F), which
 *    draws the arrows with ecx = esi + 0x1F18 (0x004CA4D2..0x004CA4D8).
 *    sub_004C7080 makes 0x11 arrows of 0x7C bytes there (0x004C7081..
 *    0x004C708D). The HUD draws nothing while [0x5EAD64] is set (0x004CA440..
 *    0x004CA44A): no arrow then.
 *  - an arrow has two targets, at +0x30 and +0x54 (sub_004C6F40, 0x004C6F4D
 *    and 0x004C6F62), and +0x78 points at the active one (0x004C6F6A;
 *    sub_004C7060 swaps it). A target is empty when its kind +0x10 is 0
 *    (sub_004C6F20); the arrow is drawn only when one of its two is not
 *    (sub_004C6F80, at 0x004C82C6).
 *  - the target's place: +0x14, +0x18, +0x1C of the target (not of the
 *    arrow), Q14, written each tick by sub_004C7CF0 from its car, ped or
 *    object (0x004C7D32, 0x004C7D47, 0x004C7D58 and the like).
 *  - the colour, +0x20 (a dword): set by sub_004C5E60 (0x004C5E64), 4 for
 *    the script's mission arrows (sub_004CA610, sub_004CAA80); the draw
 *    compares it with 5 (0x004C82E2) and takes 1..5 through the table at
 *    0x004C83B8 (read from gta2.exe: 0x4C835B, 0x4C8366, 0x4C835F, 0x4C83B2,
 *    0x4C83B2).
 *  - visible, the byte +0x2D: set each tick by sub_004CA860 (0x004CA875),
 *    read by the draw through sub_004C7050 (0x004C82D5): 0, no arrow.
 *  - with [0x673E2C] set (sub_00434B10), the draw leaves out an arrow whose
 *    first target's player ([+0x3C], sub_004C6F30) has a ped ([+0x2C4],
 *    sub_0041D020) flagged [+0x21C] & 0x2000000 (0x004C84D7..0x004C850F).
 * How sub_004C82C0 draws one: the user sprite (type 6) of frame [+0x24] under
 * the remap 2, or 7 while [[0x5E8108]] % 6 < 3 for colour 5 (0x004C82E2..
 * 0x004C8309), then for colours 1, 2 and 3 the user sprite 8, 10 or 9 over it
 * (0x004C835B..0x004C83AD; 4 and 5 have none). Both through sub_004CBA50.
 *
 * The game's own draw is not skipped. sub_004C84C0 writes outside the
 * arrows: sub_004CBA50 fills the game's quad buffer 0x6733F0..0x67346F
 * (0x004CBB83..0x004CBD73, and sub_004CB050's colours at 0x673400..),
 * fetches the sprite's texture through sub_004C2AC0 (sub_004C2950: the
 * sprite cache) and draws through d3ddll ([0x5952C4], 0x004CBD9A). So it runs
 * as with the 3D view off, and its triangles are dropped from the 2D picture
 * instead (arrow_tri), for the arrows the 3D pass drew this frame only. The
 * same triangles give the arrows' colours: the most common colour of the
 * sprite's texels as d3ddll holds them (the game's palette and remap
 * applied), each arrow its own, by the frame and colour it was drawn for
 * (v3d_arrow_cols_t): the level's first three arrows (colour 4, places of
 * kind 5) are the gangs', grey, green and blue (work/t8/r1). An arrow
 * whose sprite was not seen drawn under its frame and colour yet is left to
 * the game for that frame. */
#define HUD_VA 0x00672F40u
#define ARROWS_OF_HUD 0x1F18u
#define ARROW_BYTES 0x7Cu
#define ARROW_GHOST 0.4f                             /* the alpha of an arrow where a wall hides it */
#define ARROW_COUNTER_VA 0x005E8108u                 /* [[0x5E8108]]: the flash's counter (sub_0041CFE0, 0x004C82E8) */
static v3d_arrow_cols_t g_acol[V3D_ARROW_N];          /* each arrow's sprites as last seen drawn */
static uint8_t g_arrow_drawn[V3D_ARROW_N];           /* the 3D pass drew arrow i this frame: its 2D triangles go */
static int g_arrow_win, g_arrow_cur = -1, g_arrow_role, g_arrow_code, g_arrow_phase;
static uint32_t g_arrow_key;                         /* the arrow drawn: its frame and colour (v3d_arrow_key) */
static const void *g_arrow_tex;
static int (*g_arrow_prev)(const void *, const void *, const void *, const void *);
static uint32_t g_ar_t0;
static uint64_t g_ar_frames, g_ar_shown, g_ar_view, g_ar_edge, g_ar_unseen, g_ar_dropped, g_ar_model, g_ar_simple, g_ar_cyl, g_ar_noground;
/* GTA III's radar on screen (the radar's section, after its map): shown this frame, or why not. */
enum { RADAR_SHOWN, RADAR_OFF, RADAR_NOT_READY, RADAR_NO_TEXTURES, RADAR_HUD_HIDDEN, RADAR_NO_VIEW, RADAR_WHYS };
static const char *const k_radar_why[RADAR_WHYS] = { "shown", "radar off", "map not ready", "textures missing", "HUD hidden",
                                                     "no view rectangle" };
static uint64_t g_ar_dot, g_ar_pinned, g_ar_dot_lost, g_ar_edge_why[RADAR_WHYS];
typedef struct { float p[3], rgba[4]; } radar_dot_t;
int gta_menu_gta2_marks3d(void);                     /* gta_menu.c: "3D markers" 1 GTA III models, 0 simple */
int gta_menu_gta2_radar(void);                       /* ...and "Radar" 1 GTA III, 0 off */
static int radar_setup(v3d_radar_t *rad, float W, float H, int hud);   /* RADAR_SHOWN with rad set, else why not */
/* The radar into e, last: its vertices from vb's vertex first on (V3D_RADAR_VERTS + V3D_RADAR_DOT_VERTS a dot). 1 drawn,
 * 0 not (said once): its dots then are not drawn. */
static int radar_draw(id<MTLRenderCommandEncoder> e, id<MTLBuffer> vb, size_t first, const v3d_radar_t *rad, const radar_dot_t *dots,
                      int nd, const v3d_uni_t *u);

static uint32_t arrows_va(void) { uint32_t h = MEM32(HUD_VA); return h ? h + ARROWS_OF_HUD : 0; }
static uint32_t arrow_counter(void) { uint32_t p = MEM32(ARROW_COUNTER_VA); return p ? MEM32(p) : 0; }
/* As sub_004C84C0 and sub_004C82C0 decide it: is arrow a drawn? */
static int arrow_shown(uint32_t a) {
    if (!MEM32(a + 0x30 + 0x10) && !MEM32(a + 0x54 + 0x10)) return 0;   /* both targets empty */
    if (!MEM8(a + 0x2D)) return 0;
    if (MEM8(0x00673E2Cu)) {
        uint32_t pl = MEM32(a + 0x30 + 0x0C), ped = pl ? MEM32(pl + 0x2C4) : 0;
        if (ped && (MEM32(ped + 0x21C) & 0x02000000u)) return 0;
    }
    return 1;
}
static const char *const k_arrow_role[3] = { "the base sprite at remap 2", "the base sprite at remap 7", "the overlay sprite" };
/* A sprite of an arrow drawn: its colour, from its texels. role 0 base, 1 overlay. */
static void arrow_seen(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c, int role) {
    v3d_arrow_seen_t *s;
    if (role == 0) s = &g_acol[g_arrow_cur].base[g_arrow_phase];
    else if (g_arrow_code >= 1 && g_arrow_code <= 3) s = &g_acol[g_arrow_cur].over;
    else {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] arrows: a second sprite drawn for colour %d (the game draws one for 1..3 only); ignored\n", g_arrow_code);
        return;
    }
    const surf_t *t = st->tex;
    float rgb[3];
    int n = 0;
    texrect_t r = tex_rect(t, a, b, c);
    if (t->argb && t->argb_gen == t->gen && t->argb_w == t->w && t->argb_h == t->h && r.w > 0 && r.h > 0)
        n = v3d_arrow_dominant(t->argb, t->keyed, t->w, r.x0, r.y0, r.w, r.h, rgb);
    int was = s->key == g_arrow_key ? s->state : 0;
    s->key = g_arrow_key;
    static int dumps;
    if (getenv("GTA2_3D_ARROW_LOG") && n > 0 && dumps < 40) {   /* each sprite seen: a diagnostic */
        dumps++;
        fprintf(stderr, "[3d] arrow sprite: colour %d %s, texture %dx%d, rect %d,%d %dx%d, uv %.3f..%.3f %.3f..%.3f, dominant %02X%02X%02X x%d\n",
                g_arrow_code, k_arrow_role[role ? 2 : g_arrow_phase], t->w, t->h, r.x0, r.y0, r.w, r.h, r.u0, r.u1, r.v0, r.v1,
                (int)lroundf(rgb[0] * 255), (int)lroundf(rgb[1] * 255), (int)lroundf(rgb[2] * 255), n);
    }
    if (n > 0) {
        int changed = was != 1 || fabsf(rgb[0] - s->rgb[0]) + fabsf(rgb[1] - s->rgb[1]) + fabsf(rgb[2] - s->rgb[2]) > 0.02f;
        s->rgb[0] = rgb[0], s->rgb[1] = rgb[1], s->rgb[2] = rgb[2], s->state = 1;
        static int said;
        if (changed && said++ < 60) {
            float b[3];
            v3d_arrow_bright(rgb, b);
            fprintf(stderr, "[3d] arrows: arrow %d (colour %d, frame %u): %s from the game's sprite: #%02X%02X%02X (%d of its %dx%d "
                    "texels), shown #%02X%02X%02X\n", g_arrow_cur, g_arrow_code, g_arrow_key & 0xFFFFu, k_arrow_role[role ? 2 : g_arrow_phase],
                    (int)lroundf(rgb[0] * 255), (int)lroundf(rgb[1] * 255), (int)lroundf(rgb[2] * 255), n, r.w, r.h,
                    (int)lroundf(b[0] * 255), (int)lroundf(b[1] * 255), (int)lroundf(b[2] * 255));
        }
    } else if (was == 0) {
        s->state = -1;
        static int said;
        if (said++ < 20)
            fprintf(stderr, "[3d] arrows: arrow %d (colour %d): %s: its texels %s; a fixed colour for its code used\n", g_arrow_cur, g_arrow_code,
                    k_arrow_role[role ? 2 : g_arrow_phase], r.w > 0 && r.h > 0 && t->argb ? "show nothing" : "are not at hand");
    }
}
/* A triangle drawn inside sub_004C84C0's call: the arrow's colour noted; dropped if the 3D pass drew it. */
static int arrow_tri(const void *vst, const void *va, const void *vb, const void *vc) {
    const rstate_t *st = vst;
    int i = g_arrow_cur;
    if (i >= 0 && st->tex && st->tex != g_arrow_tex) {
        int role = g_arrow_tex ? 1 : 0;
        if (g_arrow_role < 2) arrow_seen(st, va, vb, vc, role);
        g_arrow_tex = st->tex, g_arrow_role = role + 1;
    }
    if (i >= 0 && g_arrow_drawn[i]) { g_ar_dropped++; return 1; }
    return g_arrow_prev ? g_arrow_prev(vst, va, vb, vc) : 0;
}
void gta2_view3d_arrows_begin(void) {
    if (!g_frame_on || g_arrow_win) return;
    g_arrow_win = 1, g_arrow_cur = -1, g_arrow_tex = NULL;
    g_arrow_prev = hle_metal_tri_hook;
    hle_metal_tri_hook = arrow_tri;
}
void gta2_view3d_arrow_one(uint32_t a) {
    if (!g_arrow_win) return;
    uint32_t base = arrows_va(), off = a - base;
    g_arrow_cur = base && off % ARROW_BYTES == 0 && off / ARROW_BYTES < V3D_ARROW_N ? (int)(off / ARROW_BYTES) : -1;
    g_arrow_tex = NULL, g_arrow_role = 0;
    g_arrow_code = (int)MEM32(a + 0x20);
    g_arrow_key = v3d_arrow_key(MEM16(a + 0x24), g_arrow_code);
    g_arrow_phase = g_arrow_code == 5 && v3d_arrow_flash_on(arrow_counter()) ? 1 : 0;
}
void gta2_view3d_arrows_end(void) {
    if (!g_arrow_win) return;
    g_arrow_win = 0, g_arrow_cur = -1;
    if (hle_metal_tri_hook == arrow_tri) hle_metal_tri_hook = g_arrow_prev;
    g_arrow_prev = NULL;
}

/* In the pass, after what moves: each arrow the game shows, over its target in view or on the screen's edge. */
static void arrows_report(void) {
    uint32_t t = hle_ticks_ms();
    if (!g_ar_t0) g_ar_t0 = t;
    if (t - g_ar_t0 < 5000) return;
    if (g_ar_shown || g_ar_unseen) {
        char why[160];                               /* the edge triangles left: why the radar did not take them */
        int k = 0;
        why[0] = 0;
        for (int w = 1; w < RADAR_WHYS && k < (int)sizeof why; w++)   /* k past the end (a cut append) ends it: no wrapped size */
            if (g_ar_edge_why[w]) k += snprintf(why + k, sizeof why - (size_t)k, "%s%s %llu", k ? ", " : ": ", k_radar_why[w],
                                                (unsigned long long)g_ar_edge_why[w]);
        fprintf(stderr, "[3d] arrows: %llu shown in 3D over %llu frames (%llu over their targets: %llu as GTA III's arrow, %llu simple; "
                "%llu on the edge%s; %llu cylinders, %llu places with no ground; %llu radar dots, %llu pinned to its rim, %llu lost with "
                "the radar's draw), %llu left to the 2D (the sprite's colour not seen yet), %llu 2D triangles dropped\n",
                (unsigned long long)g_ar_shown, (unsigned long long)g_ar_frames, (unsigned long long)g_ar_view,
                (unsigned long long)g_ar_model, (unsigned long long)g_ar_simple,
                (unsigned long long)g_ar_edge, why, (unsigned long long)g_ar_cyl, (unsigned long long)g_ar_noground,
                (unsigned long long)g_ar_dot, (unsigned long long)g_ar_pinned, (unsigned long long)g_ar_dot_lost,
                (unsigned long long)g_ar_unseen, (unsigned long long)g_ar_dropped);
    }
    g_ar_t0 = t, g_ar_frames = g_ar_shown = g_ar_view = g_ar_edge = g_ar_unseen = g_ar_dropped = g_ar_model = g_ar_simple = g_ar_cyl = g_ar_noground = 0;
    g_ar_dot = g_ar_pinned = g_ar_dot_lost = 0;
    memset(g_ar_edge_why, 0, sizeof g_ar_edge_why);
}
static void marks_check(int i, uint32_t a, uint32_t tg, const float vp[16]);   /* GTA2_3D_CHECK=marks, beside fx_level_update */
static int marks_class(uint32_t tg);                 /* the class of a target, from its type [tg+0x10] (beside marks_check) */
static void draw_arrows_out(id<MTLRenderCommandEncoder> e, id<MTLBuffer> vb, v3d_svert_t *o, int n3, int ne, int nc, size_t cbase,
                            const v3d_svert_t *edge, const uint8_t *mark, id<MTLTexture> ztex, const v3d_uni_t *u);
/* Each arrow in view is GTA III's arrow model (gta2_view3d_marks.m's cache, "3D markers" gta3) or, with the option
 * simple or no arrow model, the simple arrow (v3d_arrow_3d), as v3d_mark_plan says; the vertices go into this frame's
 * buffer of the marks' ring. With GTA III's radar shown (radar_setup), every arrow is a dot on it and none gets the
 * edge triangle; the radar is drawn last, after the arrows, the cylinders and any edge triangles. */
static void draw_arrows(id<MTLRenderCommandEncoder> e, const float vp[16], const float view[16], float W, float H, const v3d_uni_t *u) {
    gta2_view3d_marks_frame();                       /* once a 3D pass: the ring's next buffer */
    g_ar_frames++;
    arrows_report();
    int hud = !MEM8(0x005EAD64u);                    /* the HUD draws nothing while [0x5EAD64] is set (0x004CA440..0x004CA44A) */
    const g3k_cache_t *mk = gta2_view3d_marks_cache();   /* opened here (either option), before the radar asks for its textures */
    int models = (v3d_marks_use(gta_menu_gta2_marks3d(), gta_menu_gta2_radar()) & V3D_MARKS_MODELS) != 0;   /* not because the radar opened it */
    v3d_radar_t rad;
    int rwhy = radar_setup(&rad, W, H, hud), radar_ok = rwhy == RADAR_SHOWN;
    if (!hud) return;                                /* no HUD this frame: no arrow, no radar */
    uint32_t base = g_atlas ? arrows_va() : 0;       /* no manager or no atlas: no arrow, the radar alone */
    if (!base && !radar_ok) return;
    static int log = -1;
    if (log < 0) log = getenv("GTA2_3D_ARROW_LOG") != NULL;
    const g3c_model_t *am = models && mk && mk->have_arrow && mk->arrow.nparts ? &mk->arrow : NULL;
    int per = V3D_ARROW_VERTS;                       /* the vertices of one arrow over its target, at most */
    if (am && (int)(am->parts[0].nidx / 3 * 3) > per) per = (int)(am->parts[0].nidx / 3 * 3);
    const g3c_model_t *cm = models && mk && mk->have_cyl && mk->cyl.nparts ? &mk->cyl : NULL;
    id<MTLTexture> ztex = cm ? gta2_view3d_marks_texture(G3K_TEX_ZONE) : nil;
    int cyl_ok = cm && ztex;                         /* GTA III's cylinder under a place: the model and its texture at hand */
    int cper = cyl_ok ? (int)(cm->parts[0].nidx / 3 * 3) : 0;
    size_t cbase = (size_t)V3D_ARROW_N * (size_t)(2 * per + V3D_EDGE_VERTS);   /* each arrow, its ghost, its edge ... */
    size_t rbase = cbase + (size_t)V3D_ARROW_N * (size_t)cper;                    /* ... then each cylinder ... */
    size_t room = rbase + V3D_RADAR_VERTS + (size_t)V3D_ARROW_N * V3D_RADAR_DOT_VERTS;   /* ... then the radar and its dots */
    id<MTLBuffer> vb = gta2_view3d_marks_ring(sizeof(v3d_svert_t) * room);
    if (!vb) return;                                 /* said once: g_arrow_drawn stays clear, the 2D draws them */
    v3d_svert_t *o = (v3d_svert_t *)vb.contents;
    int n3 = 0, ne = 0, nc = 0, nd = 0;
    v3d_svert_t edge[V3D_ARROW_N * V3D_EDGE_VERTS];
    radar_dot_t dots[V3D_ARROW_N];
    uint8_t mark[V3D_ARROW_N] = { 0 };                /* drawn: 1 over its target, 2 on the edge, 3 a dot alone (its 2D goes once drawn) */
    float right[2] = { view[0], view[4] }, rl = hypotf(right[0], right[1]);
    if (rl < 1e-4f) right[0] = 1, right[1] = 0;
    else right[0] /= rl, right[1] /= rl;
    uint32_t counter = base ? arrow_counter() : 0;
    if (base && log && g_ar_frames % 150 == 0)        /* GTA2_3D_ARROW_LOG: the manager's arrows with a target */
        for (int i = 0; i < V3D_ARROW_N; i++) {
            uint32_t a = base + ARROW_BYTES * (uint32_t)i, k0 = MEM32(a + 0x40), k1 = MEM32(a + 0x64);
            if (k0 || k1)
                fprintf(stderr, "[3d] arrow %d: targets of kind %u at %.1f %.1f %.1f and %u at %.1f %.1f %.1f, the active +0x%X, colour %u, "
                        "frame %u, visible %u, counter %u, tick %u\n", i,
                        k0, (int32_t)MEM32(a + 0x44) / 16384.0, (int32_t)MEM32(a + 0x48) / 16384.0, (int32_t)MEM32(a + 0x4C) / 16384.0,
                        k1, (int32_t)MEM32(a + 0x68) / 16384.0, (int32_t)MEM32(a + 0x6C) / 16384.0, (int32_t)MEM32(a + 0x70) / 16384.0,
                        MEM32(a + 0x78) - a, MEM32(a + 0x20), MEM16(a + 0x24), MEM8(a + 0x2D), counter, TICK16());
        }
    for (int i = 0; base && i < V3D_ARROW_N; i++) {
        uint32_t a = base + ARROW_BYTES * (uint32_t)i, tg = MEM32(a + 0x78);
        if (!arrow_shown(a)) continue;
        if (!tg || !MEM32(tg + 0x10)) {                /* the active target empty: its place means nothing */
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] arrows: arrow %d shown with its active target empty; left to the 2D\n", i);
            continue;
        }
        marks_check(i, a, tg, vp);
        float p[3], rgba[4], head[4], clip[4];
        for (int k = 0; k < 3; k++) p[k] = (float)(int32_t)MEM32(tg + 0x14 + 4u * (uint32_t)k) / 16384.0f;
        int code = (int)MEM32(a + 0x20);
        int src = v3d_arrow_colour(&g_acol[i], code, v3d_arrow_key(MEM16(a + 0x24), code), counter, g_game_t, rgba, head);
        if (src == V3D_ARROW_COL_NONE) { g_ar_unseen++; continue; }
        if (code < 1 || code > 5) {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] arrows: colour %d (not 1..5); the base sprite's colour used\n", code);
        }
        if (src == V3D_ARROW_COL_BRIEF) {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] arrows: fixed colours (not read from the game's sprites) used for colour %d\n", code);
        }
        g_ar_shown++;
        int in = v3d_arrow_in_view(vp, p, clip);
        if (log && g_ar_frames % 30 == 0)
            fprintf(stderr, "[3d] arrow %d colour %d target kind %u at %.2f %.2f %.2f %s rgba %.2f %.2f %.2f %.2f tick %u\n", i, code,
                    MEM32(tg + 0x10), p[0], p[1], p[2], in ? "in view" : "out of view", rgba[0], rgba[1], rgba[2], rgba[3], TICK16());
        if (rgba[3] <= 0) { g_arrow_drawn[i] = 1; continue; }   /* the brief's flash, off: the 2D's goes too */
        unsigned plan = v3d_mark_plan(in, marks_class(tg), am != NULL, cyl_ok, radar_ok);
        if (plan & (V3D_MARK_MODEL | V3D_MARK_SIMPLE)) {
            float d = hypotf(hypotf(p[0] - g_cam.eye[0], p[1] - g_cam.eye[1]), p[2] - g_cam.eye[2]);
            float tip[3] = { p[0], p[1], p[2] + v3d_arrow_lift(g_game_t) }, sc = fmaxf(1.0f, d / 20.0f);   /* at least its size, and ~20 px far off */
            int k = plan & V3D_MARK_MODEL ? v3d_mark_arrow(o + n3, per, am, V3D_MARK_ARROW_TIP, V3D_MARK_HEAD_FRAC, tip, sc,
                                                           v3d_mark_spin(g_game_t), g_cam.eye, rgba, head) : 0;
            if (k > 0) n3 += k, g_ar_model++;
            else {
                if (plan & V3D_MARK_MODEL) {
                    static int said;
                    if (!said) said = 1, fprintf(stderr, "[3d] marks: GTA III's arrow gave %d vertices (%d room); the simple arrow drawn\n", k, per);
                }
                n3 += v3d_arrow_3d(o + n3, tip, sc, right, head, rgba);
                g_ar_simple++;
            }
            g_ar_view++, mark[i] = 1;
            if (plan & V3D_MARK_CYLINDER) {          /* on the ground under the place; no ground, no cylinder (the arrow stays) */
                float gz, foot[3] = { p[0], p[1], 0 };
                if (!g_map_live || v3d_ground_z(&g_map, p[0], p[1], p[2], &gz) != 0) g_ar_noground++;
                else {
                    foot[2] = gz;
                    int kc = v3d_mark_cylinder(o + cbase + (size_t)nc, cper, cm, foot, rgba);
                    if (kc > 0) nc += kc, g_ar_cyl++;
                }
            }
        } else if (plan & V3D_MARK_EDGE) {           /* out of view with no radar this frame */
            ne += v3d_arrow_edge(edge + ne, clip, W, H, head, NULL, NULL);
            g_ar_edge++, g_ar_edge_why[rwhy]++, mark[i] = 2;
        }
        if (plan & V3D_MARK_DOT) {                   /* on the radar, in the colour the edge triangle had */
            memcpy(dots[nd].p, p, sizeof dots[nd].p), memcpy(dots[nd].rgba, head, sizeof dots[nd].rgba);
            nd++;
            if (!mark[i]) mark[i] = 3;
        }
    }
    if (n3 || ne || nc) draw_arrows_out(e, vb, o, n3, ne, nc, cbase, edge, mark, ztex, u);
    if (radar_ok) {                                  /* last: over the arrows, the cylinders and any edge triangle */
        if (radar_draw(e, vb, rbase, &rad, dots, nd, u)) {
            g_ar_dot += (uint64_t)nd;
            for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 3) g_arrow_drawn[i] = 1;
        } else {
            g_ar_dot_lost += (uint64_t)nd;           /* not drawn: their 2D stays */
        }
    }
}

/* The uniforms of a screen overlay (the edge triangles, the radar) from the frame's: clip space as given (identity vp,
 * no distance), so no fog, today's or GTA III's; not darkened at night (tint and tone 1, spec decision 11, K1); no
 * ambient occlusion. */
static void clip_uniforms(v3d_uni_t *o, const v3d_uni_t *u) {
    *o = *u;
    memset(o->vp, 0, sizeof o->vp), o->vp[0] = o->vp[5] = o->vp[10] = o->vp[15] = 1;
    o->fog[2] = 0, o->fog3[2] = 0;
    for (int i = 0; i < 4; i++) o->tint[i] = 1, o->tone[i] = 1;
    memset(o->ao, 0, sizeof o->ao);
}

/* The arrows' draws: over their targets (and faint behind walls), the cylinders, the edge triangles. */
static void draw_arrows_out(id<MTLRenderCommandEncoder> e, id<MTLBuffer> vb, v3d_svert_t *o, int n3, int ne, int nc, size_t cbase,
                            const v3d_svert_t *edge, const uint8_t *mark, id<MTLTexture> ztex, const v3d_uni_t *u) {
    memcpy(o + n3, o, sizeof o[0] * (size_t)n3);     /* the same arrows again, faint: where a wall hides them */
    for (int k = n3; k < 2 * n3; k++) o[k].col[3] = ARROW_GHOST;
    memcpy(o + 2 * n3, edge, sizeof edge[0] * (size_t)ne);
    v3d_uni_t w = *u, s;
    w.fog[2] = 0, w.fog3[2] = 0;                     /* a pointer: not lost in the fog, today's or GTA III's */
    w.tone[0] = w.tone[1] = w.tone[2] = 1;           /* ...nor darkened by the hour (the arrows share the sprites' fragments) */
    memset(w.ao, 0, sizeof w.ao);                    /* no ambient occlusion on the arrows */
    clip_uniforms(&s, u);                            /* the edge's: clip space as given */
    [e setCullMode:MTLCullModeNone];
    [e setVertexBuffer:vb offset:0 atIndex:0];
    [e setFragmentTexture:g_atlas atIndex:0];
    [e setFragmentSamplerState:g_smp[0][0] atIndex:0];
    id<MTLRenderPipelineState> bp = spr_blend_pp(5 | 6 << 8);   /* SRCALPHA, INVSRCALPHA: the faint ones', the outline's (nil said once) */
    if (n3) {
        [e setVertexBytes:&w length:sizeof w atIndex:1];
        [e setFragmentBytes:&w length:sizeof w atIndex:0];
        if (bp && g_ds_behind) {                     /* first, behind what the city drew (not over the arrow's own faces) */
            [e setRenderPipelineState:bp];
            [e setDepthStencilState:g_ds_behind];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)n3 vertexCount:(NSUInteger)n3];
        }
        [e setRenderPipelineState:g_spr_pp[0]];
        [e setDepthStencilState:g_ds_on];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)n3];
        for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 1) g_arrow_drawn[i] = 1;
    }
    if (nc && bp && g_ds_test) {                     /* GTA III's cylinder: tested against the city, not written */
        [e setVertexBytes:&w length:sizeof w atIndex:1];
        [e setFragmentBytes:&w length:sizeof w atIndex:0];
        [e setRenderPipelineState:bp];
        [e setDepthStencilState:g_ds_test];
        [e setFragmentTexture:ztex atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:cbase vertexCount:(NSUInteger)nc];
        [e setFragmentTexture:g_atlas atIndex:0];
    }
    if (ne && bp) {
        [e setRenderPipelineState:bp];
        [e setDepthStencilState:g_ds_off];
        [e setVertexBytes:&s length:sizeof s atIndex:1];
        [e setFragmentBytes:&s length:sizeof s atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)(2 * n3) vertexCount:(NSUInteger)ne];
        for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 2) g_arrow_drawn[i] = 1;
    }                                                /* else no pipeline (said once): those left to the 2D */
}

static void city_pass(id<MTLCommandBuffer> c, id<MTLTexture> color) {
    live_camera();
    float view[16], proj[16], vp[16];
    v3d_cam_matrices(&g_cam, (float)color.width / (float)color.height, FOVY, view, proj);
    mat_mul(proj, view, vp);
    g_depth = sized(g_depth, color, MTLPixelFormatDepth32Float, MTLTextureUsageRenderTarget);
    gta2_view3d_sky_update(g_game_t, g_scene);       /* GTA III's sky this frame, from the light read at the world's end */
    /* the dark shadows: the hour's Shdw / 255 with the GTA III sky, today's 150/255 when classic */
    gta2_view3d_shadow_set_strength(g3s_shadow_strength(gta2_view3d_sky_row(), V3D_SHADOW_STRENGTH));
    v3d_uni_t u;
    v3d_dist_fog(gta_menu_gta2_dist3d(), g_fog);     /* F10's "3D distance", at once */
    uniforms(&u, vp, g_cam.eye, 1, 1);
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = color;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].clearColor = MTLClearColorMake(u.sky[0], u.sky[1], u.sky[2], 1);   /* the sky's bottom colour */
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    pd.depthAttachment.texture = g_depth;
    pd.depthAttachment.loadAction = MTLLoadActionClear, pd.depthAttachment.clearDepth = 1.0;
    pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    if (!g_depth) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] no %lux%lu depth texture; the frame shows the sky without the city\n",
                                     (unsigned long)color.width, (unsigned long)color.height);
    } else {
        gta2_view3d_sky_draw(e, vp, view, g_cam.eye);   /* first: the gradient behind everything (nothing when classic) */
        /* the props and the cars below queue coronas. The car coronas' brightness: GTA III's SprBght of the hour,
         * clamped to 0..1, with the GTA III sky; else from the game's light a (ruling R3), not the raw scene light */
        const g3s_row_t *sky_row = gta2_view3d_sky_row();
        float corona_bright = sky_row ? fminf(fmaxf(sky_row->c[G3S_SPR_BGHT], 0.0f), 1.0f)
                                      : v3d_corona_bright_ambient(gta2_view3d_sky_light());
        gta2_view3d_corona_frame(e, &u, sizeof u, view, corona_bright);
        gta2_view3d_night_frame(g_cam.eye);           /* the 2dfx lamps the props hand over (nothing when classic) */
        draw_city(e, 0, vp, g_cam.eye, g_fog[1] + 1.0f, &u);
        gta2_view3d_props_draw(e, g_cam.eye, &u, sizeof u, g_fog[1]);   /* the GTA III street props, after the city's faces */
        draw_sprites(e, view, g_cam.eye, &u, g_game_t);
        gta2_view3d_props_draw_trans(e, &u, sizeof u);   /* with no sprites drawn (none, or no atlas): the leaves now */
        gta2_view3d_corona_flush(e);                  /* additive, after the sprites */
        /* GTA III's rain, as much as the rainy weather weighs (nothing when classic or dry), after the coronas */
        gta2_view3d_rain_draw(e, &u, sizeof u, view, g_cam.eye, g_cam.tgt, g_map_live ? &g_map : NULL, g_game_t);
        draw_arrows(e, vp, view, (float)color.width, (float)color.height, &u);
    }
    [e endEncoding];
}

/* ---- GTA III's radar: its map, GTA2's city from above (spec stage 4, gta2_view3d_radar.h) ----
 * While "Radar" is GTA III, every chunk's mesh is drawn straight down into its 128x128 square of g_radar_map, as the
 * city is drawn: today's pipelines and tiles, the animated tiles at the frame of the draw, the water as its tile, the
 * lids' light levels kept, but no fog, no scene tint and no corner shading (the map does not darken at night). A
 * square is one small pass into g_radar_scratch (cleared opaque black, the memoryless depth cleared, Less: the highest
 * lid of a column wins) and a copy into the map; then the map's mip levels. A new map (map_free) hides the radar
 * (radar_map_ready 0) until every square is drawn anew; the old texture is drawn over, never released meanwhile, and
 * never shown half done. "Radar" off releases the textures; one that cannot be made keeps the radar off (said once).
 * GTA2_3D_RADAR_DUMP=FILE.ppm: the first finished map, its level 0, written once (a diagnostic). */
static id<MTLTexture> g_radar_map;                   /* 2048x2048, the colour pipelines' format, mipmapped, private */
static id<MTLTexture> g_radar_scratch;               /* one square's colour target */
static id<MTLTexture> g_radar_depth;                 /* ...and its depth, memoryless */
static id<MTLSamplerState> g_radar_smp;              /* the map's (Task 7): linear, mip linear, opaque black outside it */
static uint32_t g_radar_tiles_key[5];                /* the tiles (g_tiles_key) the map was drawn with */
static int g_radar_failed;                           /* a texture could not be made: no radar this run (said) */
static int g_radar_squares;                          /* the squares drawn toward the map not yet whole */
static double g_radar_t0;                            /* ...since then (s) */
static uint32_t g_radar_rep_t0;                      /* the 5 s line: its start (ms) */
static int g_radar_changed[24], g_radar_nchanged;    /* ...and the squares drawn again in it, the map whole */

static int radar_map_ready(void) { return g_radar_map && g_radar_dirty.ready; }

static void radar_map_free(void) {
    [g_radar_map release], g_radar_map = nil;
    [g_radar_scratch release], g_radar_scratch = nil;
    [g_radar_depth release], g_radar_depth = nil;
    [g_radar_smp release], g_radar_smp = nil;
    v3d_radar_dirty_all(&g_radar_dirty);             /* made again later: every square anew */
    g_radar_squares = 0, g_radar_nchanged = 0;
}

static int radar_map_make(id<MTLDevice> dev) {
    const char *why = NULL;
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:V3D_RADAR_TEX height:V3D_RADAR_TEX mipmapped:YES];
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
    g_radar_map = [dev newTextureWithDescriptor:d];
    if (!g_radar_map) why = "2048x2048 BGRA8 with mipmaps";
    d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                           width:V3D_RADAR_SQUARE height:V3D_RADAR_SQUARE mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModePrivate;
    if (!why && !(g_radar_scratch = [dev newTextureWithDescriptor:d])) why = "its 128x128 square";
    d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                           width:V3D_RADAR_SQUARE height:V3D_RADAR_SQUARE mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeMemoryless;
    if (!why && !(g_radar_depth = [dev newTextureWithDescriptor:d])) why = "its 128x128 memoryless depth";
    if (!why) {
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToBorderColor;
        sd.borderColor = MTLSamplerBorderColorOpaqueBlack;
        g_radar_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
        if (!g_radar_smp) why = "its border sampler";
    }
    if (why) {
        fprintf(stderr, "[3d] radar: no map texture (%s); the edge arrows stay\n", why);
        radar_map_free();
        g_radar_failed = 1;
        return -1;
    }
    v3d_radar_dirty_all(&g_radar_dirty);
    memcpy(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key);
    return 0;
}

/* Chunk ci's faces into a square's pass, as draw_city draws them (cull none: the map is seen from above only). */
static void radar_draw_chunk(id<MTLRenderCommandEncoder> e, int ci, const v3d_uni_t *u) {
    const chunk_t *ch = &g_ch[ci];
    if (!ch->vb) return;                             /* nothing in it (or not made): the square stays black */
    [e setDepthStencilState:g_ds_on];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:u length:sizeof *u atIndex:1];
    [e setFragmentBytes:u length:sizeof *u atIndex:0];
    [e setVertexBytes:g_anim length:sizeof g_anim atIndex:2];
    [e setVertexBytes:g_hd_slice length:sizeof g_hd_slice atIndex:3];
    [e setFragmentTexture:g_tiles atIndex:0];
    [e setFragmentTexture:g_tiles_hd ? g_tiles_hd : g_tiles atIndex:1];
    [e setFragmentSamplerState:g_smp[g_tile_bilinear != 0][1] atIndex:0];
    const uint32_t n[4] = { ch->nopaque, ch->none, ch->nalpha, ch->nwater };   /* the buffer's order */
    NSUInteger first = 0;
    for (int a = 0; a < 4; a++) {                    /* opaque; flat one-sided, both sides (cut); the water as its tile */
        if (n[a]) {
            [e setRenderPipelineState:g_pp[0][a == 1 || a == 2]];
            [e setVertexBuffer:ch->vb offset:first * sizeof(v3d_vert_t) atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:n[a]];
        }
        first += n[a];
    }
}

/* GTA2_3D_RADAR_DUMP=FILE.ppm: the finished map's level 0, read back after this command buffer, written once. */
static void radar_dump(id<MTLCommandBuffer> c) {
    static int done;
    const char *path = getenv("GTA2_3D_RADAR_DUMP");
    if (done || !path || !radar_map_ready()) return;
    done = 1;
    const NSUInteger side = V3D_RADAR_TEX, row = side * 4;
    id<MTLBuffer> buf = [c.device newBufferWithLength:row * side options:MTLResourceStorageModeShared];
    if (!buf) { fprintf(stderr, "[3d] radar dump: no %lu-byte buffer; not written\n", (unsigned long)(row * side)); return; }
    id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
    [b copyFromTexture:g_radar_map sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0) sourceSize:MTLSizeMake(side, side, 1)
              toBuffer:buf destinationOffset:0 destinationBytesPerRow:row destinationBytesPerImage:row * side];
    [b endEncoding];
    char name[64];
    char *file = strdup(path), *level = strdup(level_name(name, sizeof name));
    [c addCompletedHandler:^(id<MTLCommandBuffer> done_cb) {
        (void)done_cb;
        FILE *f = file ? fopen(file, "wb") : NULL;
        if (f) {
            const uint8_t *px = buf.contents;
            fprintf(f, "P6\n%lu %lu\n255\n", (unsigned long)side, (unsigned long)side);
            for (size_t i = 0; i < (size_t)side * side; i++) {
                const uint8_t *q = px + 4 * i;                   /* B G R A, opaque */
                uint8_t rgb[3] = { q[2], q[1], q[0] };
                fwrite(rgb, 1, 3, f);
            }
            fclose(f);
            fprintf(stderr, "[3d] radar dump: the map of %s written to %s\n", level ? level : "?", file);
        } else {
            fprintf(stderr, "[3d] radar dump: %s could not be opened; not written\n", file ? file : "?");
        }
        [buf release];
        free(file), free(level);
    }];
}

/* The 5 s line: the squares drawn again (chunks made again, a garage door, say) with the map whole. */
static void radar_report(void) {
    uint32_t t = hle_ticks_ms();
    if (!g_radar_rep_t0) g_radar_rep_t0 = t;
    if (t - g_radar_rep_t0 < 5000) return;
    if (g_radar_nchanged) {
        int listed = g_radar_nchanged < (int)(sizeof g_radar_changed / sizeof g_radar_changed[0])
                   ? g_radar_nchanged : (int)(sizeof g_radar_changed / sizeof g_radar_changed[0]);
        char list[24 * 5 + 1];
        int k = 0;
        list[0] = 0;
        for (int i = 0; i < listed && k < (int)sizeof list - 5; i++) k += snprintf(list + k, sizeof list - (size_t)k, " %d", g_radar_changed[i]);
        fprintf(stderr, "[3d] radar: %d square%s of the map drawn again in 5 s (chunks%s%s)\n", g_radar_nchanged,
                g_radar_nchanged == 1 ? "" : "s", list, g_radar_nchanged > listed ? " ..." : "");
    }
    g_radar_rep_t0 = t, g_radar_nchanged = 0;
}

/* In the pass, after tiles_blit: the dirty squares of the radar's map drawn, while the radar is wanted. */
static void radar_map_update(id<MTLCommandBuffer> c) {
    if (!gta_menu_gta2_radar()) {                    /* off: nothing kept */
        if (g_radar_map) radar_map_free();
        return;
    }
    if (g_radar_failed) return;
    if (!g_radar_map && radar_map_make(c.device) != 0) return;
    radar_report();
    if (memcmp(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key)) {   /* other tiles, the same map: drawn anew */
        memcpy(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key);
        v3d_radar_dirty_all(&g_radar_dirty);
    }
    int whole = g_radar_dirty.ready, take[NCHUNK];
    int n = v3d_radar_dirty_take(&g_radar_dirty, NCHUNK, take);
    if (!n) return;
    if (!whole && !g_radar_squares) g_radar_t0 = now_s();
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = g_radar_scratch;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    pd.depthAttachment.texture = g_radar_depth;
    pd.depthAttachment.loadAction = MTLLoadActionClear, pd.depthAttachment.clearDepth = 1.0;
    pd.depthAttachment.storeAction = MTLStoreActionDontCare;
    int drawn = 0;
    for (; drawn < n; drawn++) {
        int ci = take[drawn], px[4];
        float vp[16], eye[3] = { (float)(ci % 16) * 16 + 8, (float)(ci / 16) * 16 + 8, 8 };
        v3d_radar_chunk_matrix(ci, vp);
        v3d_uni_t u;
        uniforms(&u, vp, eye, 0, 1);
        /* The radar keeps tint 1 (no scene tint), tone 1 and fog3.z 0 (no GTA III night or fog: the map does not darken). */
        u.tint[0] = u.tint[1] = u.tint[2] = 1;
        u.tone[0] = u.tone[1] = u.tone[2] = 1, u.fog3[2] = 0;
        memset(u.ao, 0, sizeof u.ao);                /* a flat map: no corner shading */
        id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
        if (!e) break;
        radar_draw_chunk(e, ci, &u);
        [e endEncoding];
        id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
        if (!b) break;
        v3d_radar_square(ci, px);
        [b copyFromTexture:g_radar_scratch sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                sourceSize:MTLSizeMake(V3D_RADAR_SQUARE, V3D_RADAR_SQUARE, 1) toTexture:g_radar_map destinationSlice:0
          destinationLevel:0 destinationOrigin:MTLOriginMake((NSUInteger)px[0], (NSUInteger)px[1], 0)];
        [b endEncoding];
        if (whole && g_radar_nchanged < (int)(sizeof g_radar_changed / sizeof g_radar_changed[0])) g_radar_changed[g_radar_nchanged] = ci;
        if (whole) g_radar_nchanged++;
    }
    if (drawn < n) {                                 /* an encoder not given: the rest tried again next frame */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] radar: %d squares of the map could not be drawn this frame; tried again\n", n - drawn);
        for (int k = drawn; k < n; k++) v3d_radar_dirty_mark(&g_radar_dirty, take[k]);
        g_radar_dirty.ready = whole;                 /* a map not whole stays hidden */
    }
    if (drawn) {
        id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
        [b generateMipmapsForTexture:g_radar_map];
        [b endEncoding];
    }
    if (whole) return;
    g_radar_squares += drawn;
    if (!g_radar_dirty.ready) return;
    char name[64];
    fprintf(stderr, "[3d] radar: map drawn for %s: %d squares, %.1f ms\n", level_name(name, sizeof name), g_radar_squares,
            (now_s() - g_radar_t0) * 1000.0);
    g_radar_squares = 0;
    radar_dump(c);
}

/* ---- GTA III's radar on screen (spec stage 5, gta2_view3d_radar.h) ----
 * In the bottom-left corner, sized by the HUD's applied scale; its top where the camera looks (g_cam.yaw), its range 1.5
 * times the half width of the game's own view rectangle, its centre the camera's target. Drawn last in city_pass, in
 * clip space with no depth: the map (g_radar_map through its border sampler), radardisc over it (a whole picture, not a
 * quarter: Task 2's findings), the arrows' dots, radar_north on the rim toward -y, then radar_centre turned by the
 * player's heading relative to the radar's top. It does not darken at night (spec decision 11): tint 1, tone 1, no fog,
 * today's or GTA III's. Shown only with "Radar" GTA III, its map whole, its three textures (the GTA III markers' cache),
 * the game's HUD shown and a view rectangle to read; otherwise the edge triangles stay, and the change is said. */
double gta2_ui_scale_applied(uint32_t w, uint32_t h);   /* gta2_widescreen.c: the --ui-scale the game's HUD takes (capped) */

/* The game's own view rectangle, x0 x1 y0 y1 in blocks: as the game left it (g_rect.saved, Q14) while the 3D view holds
 * it widened, else the words at the render camera's +0x78..+0x84 (Task 1: Q14 blocks). 0: no player to read. */
static int radar_rect(float rect[4]) {
    if (g_rect.held) {
        for (int i = 0; i < 4; i++) rect[i] = (float)(int32_t)g_rect.saved[i] / 16384.0f;
        return 1;
    }
    uint32_t player = player_of();
    if (!player) return 0;
    uint32_t cam = player + 0x14C;
    for (int i = 0; i < 4; i++) rect[i] = (float)(int32_t)MEM32(cam + v3d_rect_off[i]) / 16384.0f;
    return 1;
}

/* A change of the radar's state, said (the first 40). */
static void radar_say(int why) {
    static int last = -1, n;
    if (why == last) return;
    last = why;
    if (n++ >= 40) return;
    if (why == RADAR_SHOWN) { fprintf(stderr, "[3d] radar: on screen; the arrows out of view are its dots\n"); return; }
    if (why == RADAR_NO_TEXTURES) {
        static const char *const name[3] = { "radardisc", "radar_centre", "radar_north" };
        static const int which[3] = { G3K_TEX_DISC, G3K_TEX_CENTRE, G3K_TEX_NORTH };
        char list[64];
        int k = 0;
        list[0] = 0;
        for (int i = 0; i < 3; i++)
            if (!gta2_view3d_marks_texture(which[i])) k += snprintf(list + k, sizeof list - (size_t)k, " %s", name[i]);
        fprintf(stderr, "[3d] radar: not shown, textures missing:%s (%s); the edge arrows stay\n", list,
                gta2_view3d_marks_cache() ? "not in the GTA III markers' cache"
                                          : "the GTA III markers' cache could not be opened: see the [3d] marks line");
        return;
    }
    fprintf(stderr, "[3d] radar: not shown (%s); the edge arrows stay\n", k_radar_why[why]);
}

static int radar_setup(v3d_radar_t *rad, float W, float H, int hud) {
    float rect[4];
    int why = RADAR_SHOWN;
    if (!gta_menu_gta2_radar()) why = RADAR_OFF;
    else if (!radar_map_ready()) why = RADAR_NOT_READY;
    else if (!gta2_view3d_marks_texture(G3K_TEX_DISC) || !gta2_view3d_marks_texture(G3K_TEX_CENTRE) || !gta2_view3d_marks_texture(G3K_TEX_NORTH))
        why = RADAR_NO_TEXTURES;
    else if (!hud) why = RADAR_HUD_HIDDEN;
    else if (!radar_rect(rect) || !(rect[1] > rect[0])) why = RADAR_NO_VIEW;
    radar_say(why);
    if (why != RADAR_SHOWN) return why;
    v3d_radar_layout(rad, W, H, (float)gta2_ui_scale_applied((uint32_t)W, (uint32_t)H));
    rad->range = v3d_radar_range(rect), rad->yaw = g_cam.yaw;
    memcpy(rad->at, g_cam.tgt, sizeof rad->at);      /* the camera's target: the player, as live_camera followed it */
    return RADAR_SHOWN;
}

static int radar_draw(id<MTLRenderCommandEncoder> e, id<MTLBuffer> vb, size_t first, const v3d_radar_t *rad, const radar_dot_t *dots,
                      int nd, const v3d_uni_t *u) {
    id<MTLRenderPipelineState> bp = spr_blend_pp(5 | 6 << 8);   /* SRCALPHA, INVSRCALPHA (nil said once) */
    id<MTLTexture> disc = gta2_view3d_marks_texture(G3K_TEX_DISC), north = gta2_view3d_marks_texture(G3K_TEX_NORTH);
    id<MTLTexture> centre = gta2_view3d_marks_texture(G3K_TEX_CENTRE);
    if (!bp || !g_ds_off || !disc || !north || !centre || !g_radar_map || !g_radar_smp) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] radar: not drawn (%s); its dots left to the 2D arrows\n",
                                     !bp ? "no blended pipeline" : "a texture or state gone");
        return 0;
    }
    static const float white[4] = { 1, 1, 1, 1 };
    v3d_svert_t *o = (v3d_svert_t *)vb.contents + first;
    int n = 0, pinned = 0;
    const int nfan = v3d_radar_fan(o, rad);
    n += nfan;
    const int ndisc = v3d_radar_disc(o + n, rad, 0);
    n += ndisc;
    const int d0 = n;
    for (int k = 0; k < nd; k++) {
        float at[2];
        int shape;
        pinned += v3d_radar_point(rad, dots[k].p, at, &shape);
        n += v3d_radar_dot(o + n, rad, at, shape, dots[k].rgba);
    }
    const int ndots = n - d0, n0 = n;
    float at[2];
    v3d_radar_north(rad, at);
    n += v3d_radar_icon(o + n, rad, at, V3D_RADAR_ICON * rad->r, 0, white);   /* upright: only its place turns */
    at[0] = rad->cx, at[1] = rad->cy;
    n += v3d_radar_icon(o + n, rad, at, V3D_RADAR_ICON * rad->r, g_tgt_head - g_cam.yaw, white);   /* its point at the top: heading 0 */
    v3d_uni_t ru;
    clip_uniforms(&ru, u);                           /* clip space as given; not darkened, not fogged (decision 11, K1) */
    [e setRenderPipelineState:bp];
    [e setDepthStencilState:g_ds_off];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBuffer:vb offset:0 atIndex:0];
    [e setVertexBytes:&ru length:sizeof ru atIndex:1];
    [e setFragmentBytes:&ru length:sizeof ru atIndex:0];
    [e setFragmentTexture:g_radar_map atIndex:0];    /* 1. the map, black outside it */
    [e setFragmentSamplerState:g_radar_smp atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first vertexCount:(NSUInteger)nfan];
    [e setFragmentTexture:disc atIndex:0];           /* 2. the frame */
    [e setFragmentSamplerState:g_smp[1][0] atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first + (size_t)nfan vertexCount:(NSUInteger)ndisc];
    if (ndots)                                       /* 3. the dots: flat, the texture unread */
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first + (size_t)d0 vertexCount:(NSUInteger)ndots];
    [e setFragmentTexture:north atIndex:0];          /* 4. north */
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first + (size_t)n0 vertexCount:6];
    [e setFragmentTexture:centre atIndex:0];         /* 5. the player */
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first + (size_t)n0 + 6 vertexCount:6];
    g_ar_pinned += (uint64_t)pinned;
    return 1;
}

/* hle_metal_at_target's callback (gta2_present_hle.m's world_cb), with the 3D view on. */
void gta2_view3d_pass(void *cmdbuf, void *color) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)color;
    if (!city_ready() || !c || !t) return;            /* the 2D world was drawn: kept */
    tiles_blit(c);
    radar_map_update(c);                             /* the radar's map: its dirty squares, while "Radar" is GTA III */
    if (topdown_on()) { topdown_check(c, t); td_report(); return; }
    city_pass(c, t);
}

/* The 3D pass draws the frame's world (not the check, which only compares). */
int gta2_view3d_drawn(void) { return g_frame_on && city_ready() && !topdown_on(); }
int gta2_view3d_cam_yaw(float *yaw) {
    if (!g_cam3_ok || !gta2_view3d_drawn()) return 0;
    *yaw = g_cam3_yaw;
    return 1;
}
/* The 3D pass has work this frame: the city drawn, or the check. */
int gta2_view3d_active(void) { return g_frame_on && city_ready(); }

static void city_free(void) {
    g_city_live = 0;
    if (g_map_live) map_free();
    free(g_faces), g_faces = NULL, g_faces_cap = 0;  /* chunk_build's scratch (about 1 MB) */
    free(g_verts), g_verts = NULL, g_verts_cap = 0;
    tiles_free();
    [g_tiles_stage release], g_tiles_stage = nil, g_tiles_mips = 0;
    radar_map_free();                                /* the radar's map too: made again with the view */
    [g_depth release], g_depth = nil;
    [g_ck_color release], [g_ck_id release], [g_ck_depth release], [g_ck_shade release], [g_ck_shade_b release];
    g_ck_color = g_ck_id = g_ck_depth = g_ck_shade = g_ck_shade_b = nil;
    memset(&g_cam, 0, sizeof g_cam), g_cam_t = -1;
    memset(&g_speed, 0, sizeof g_speed), g_src = -1;
    free(g_sv), g_sv = NULL, g_sv_cap = 0;
    g_fx_reset = 1;                                  /* the view again later: the effects' time and pool anew */
}

/* ---- the fire: what a sprite tells of smoke, fire and explosions (reads only) ----
 * From the lift (src/recomp/gen_gta2, each address read there):
 *  - every particle spawner sets its sprite's type to 8 (push 8; call 0x4206F0) and its frame (+0x22; type 8
 *    draws from the code-object group, see the file comment) to BASE + an offset. BASE is the word
 *    [[0x665B40] + 0x8CA4], set at a level's load by sub_00488E50 from info(0x70)+0x1E, where info(kind) =
 *    [[0x665B40] + kind * 4 + 0x87F4] (sub_00488170) and +0x1E is a kind's first frame (sub_004883A0).
 *  - flames on a ped or a car are code object 0xC5 (sub_00493690), type 4: its frames run from info(0xC5)+0x1E,
 *    as many as the byte info+0x6C (sub_00488420 writes the pair for a kind; 8 when that byte is not 1..64).
 *  - a car (a type 2 sprite's owner): the word car+0x74 its damage (sub_00427180 adds to it, 0..32000; 0x7D01
 *    blown up, sub_0040F890 / sub_00426FA0), the byte car+0x8C its stage (3 at damage >= 16000, 4 at >= 25000:
 *    0x0042722A, 0x00427253), the byte car+0xA9 the countdown to the wreck's sprite (50 at the explosion,
 *    sub_00423830; sub_00429660 counts it down and calls sub_00427B60 at 0).
 * Read through guest_read (a page not mapped is not read); nothing is written. GTA2_3D_CHECK=fire logs what was
 * read (fire_frame): which particle frames burn near which car, by stage, and each explosion piece. */
#define OBJMGR_VA 0x00665B40u
#define FX_BASE_OFF 0x8CA4u
#define OBJ_INFO_OFF 0x87F4u
#define FLAME_KIND 0xC5u
#define CAR_WRECKED 0x7D01u
static uint32_t g_fx_key[3];                         /* the object manager, the map, the level: read again on a change */
static int g_fx_base = -1;                           /* BASE, -1 not read (yet) */
static int g_flame0 = -1, g_flame_n;                 /* code object 0xC5's frames */
static int fire_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "fire");
    return on;
}
/* Once per level (and until BASE is set): BASE and the flames' frames. */
static void fx_level_update(void) {
    uint32_t mgr = 0;
    if (guest_read(OBJMGR_VA, &mgr, 4)) mgr = 0;
    uint32_t key[3] = { mgr, g_dmap_va, (uint32_t)g_level };
    if (g_fx_base > 0 && !memcmp(key, g_fx_key, sizeof key)) return;
    if (memcmp(key, g_fx_key, sizeof key)) g_fx_reset = 1;   /* a level anew: the effects' time and pool too */
    memcpy(g_fx_key, key, sizeof key);
    g_fx_base = -1, g_flame0 = -1, g_flame_n = 0;
    uint16_t base = 0;
    if (!mgr || guest_read(mgr + FX_BASE_OFF, &base, 2) || !base) return;   /* not loaded yet: again next frame */
    g_fx_base = base;
    uint32_t info = 0;
    uint16_t f0 = 0;
    uint8_t n = 0;
    int n_ok = 0;
    if (!guest_read(mgr + OBJ_INFO_OFF + FLAME_KIND * 4, &info, 4) && info && !guest_read(info + 0x1E, &f0, 2) &&
        !guest_read(info + 0x6C, &n, 1))
        n_ok = n >= 1 && n <= 64, g_flame0 = f0, g_flame_n = n_ok ? n : 8;
    char lname[64];
    fprintf(stderr, "[3d] fx: %s: the particles' frames from BASE %d, a burning ped's flames %d..%d\n", level_name(lname, sizeof lname),
            g_fx_base, g_flame0, g_flame0 + g_flame_n - 1);
    if (fire_on()) {
        char name[64];
        fprintf(stderr, "[3d] fire: %s: BASE %d (particles' first code-object frame), flames (kind 0xC5) frames %d..%d (%s)\n",
                level_name(name, sizeof name), g_fx_base, g_flame0, g_flame0 + g_flame_n - 1,
                g_flame0 < 0 ? "not read" : n_ok ? "count from info+0x6C" : "count 8, info+0x6C not 1..64");
    }
}

/* ---- the arrow targets' classes (GTA III markers and radar, stage 0) ----
 * sub_004C7CF0 refreshes an arrow target's place each tick through a jump table of 7 code addresses at 0x4C7E24, one
 * per target type ([t+0x10], 0..6; recomp_0021.c, 0x004C7D03: MEM32(eax * 4 + 0x4C7E24)). The table is read once a
 * level (the same key as fx_level_update's), through guest_read, and each destination classed (gta2_view3d_marks.c):
 * no type number is written here. g_tgt_cls_ok 0: not read, every type unknown. */
static int g_tgt_cls[V3D_TGT_KINDS];
static int g_tgt_cls_ok;
static uint32_t g_tgt_key[3];
static int g_tgt_read;
static void marks_level_update(void) {
    if (g_tgt_read && !memcmp(g_tgt_key, g_fx_key, sizeof g_tgt_key)) return;
    memcpy(g_tgt_key, g_fx_key, sizeof g_tgt_key), g_tgt_read = 1;
    uint32_t dest[V3D_TGT_KINDS];
    g_tgt_cls_ok = guest_read(V3D_TGT_TABLE_VA, dest, sizeof dest) == 0;
    v3d_tgt_classes(dest, g_tgt_cls_ok, g_tgt_cls);
    char lname[64];
    if (!g_tgt_cls_ok) {
        fprintf(stderr, "[3d] marks: %s: target types: the table at 0x%06X could not be read; every type unknown\n",
                level_name(lname, sizeof lname), V3D_TGT_TABLE_VA);
        return;
    }
    char line[512];
    int n = 0;
    for (int k = 1; k < V3D_TGT_KINDS && n < (int)sizeof line; k++)
        n += snprintf(line + n, sizeof line - (size_t)n, "%s%d -> %06X %s", k > 1 ? ", " : "", k, dest[k], v3d_tgt_class_name(g_tgt_cls[k]));
    fprintf(stderr, "[3d] marks: target types: %s; 0 (empty) -> %06X (%s: sub_004C7CF0's table at 0x%06X, recomp_0021.c "
            "MEM32(eax * 4 + 0x4C7E24))\n", line, dest[0], level_name(lname, sizeof lname), V3D_TGT_TABLE_VA);
    for (int k = 1; k < V3D_TGT_KINDS; k++)
        if (g_tgt_cls[k] == V3D_TGT_UNKNOWN)
            fprintf(stderr, "[3d] marks: target type %d -> %06X, not one of the five known destinations: unknown (an arrow, no "
                    "cylinder)\n", k, dest[k]);
}
/* An arrow target's class: its type [tg+0x10] through the level's table (unknown when the table was not read). */
static int marks_class(uint32_t tg) {
    return g_tgt_cls_ok ? v3d_tgt_class(g_tgt_cls, MEM32(tg + 0x10)) : V3D_TGT_UNKNOWN;
}
/* GTA2_3D_CHECK=marks: every 30 frames, each shown arrow's target type, its class, the arrow's colour and whether the
 * target is in view; and once in those frames the game's own view rectangle (g_rect.saved, before the widening: Q14,
 * x0 x1 y0 y1, gta2_view3d_live.h) beside the camera's target, to confirm its units. */
static void marks_check(int i, uint32_t a, uint32_t tg, const float vp[16]) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "marks");
    if (!on || g_ar_frames % 30 != 0) return;
    static uint64_t rect_at;
    if (rect_at != g_ar_frames) {
        const uint32_t *r = g_rect.saved;
        rect_at = g_ar_frames;
        fprintf(stderr, "[3d] marks check: the game's view rect %d %d %d %d (Q14 x0 x1 y0 y1) = x %.2f..%.2f y %.2f..%.2f blocks, "
                "%.2f x %.2f, the camera's target %.2f %.2f, tick %u\n", (int32_t)r[0], (int32_t)r[1], (int32_t)r[2], (int32_t)r[3],
                (int32_t)r[0] / 16384.0, (int32_t)r[1] / 16384.0, (int32_t)r[2] / 16384.0, (int32_t)r[3] / 16384.0,
                ((int32_t)r[1] - (int32_t)r[0]) / 16384.0, ((int32_t)r[3] - (int32_t)r[2]) / 16384.0, g_cam.tgt[0], g_cam.tgt[1], TICK16());
    }
    uint32_t kind = MEM32(tg + 0x10);
    float p[3], clip[4];
    for (int k = 0; k < 3; k++) p[k] = (float)(int32_t)MEM32(tg + 0x14 + 4u * (uint32_t)k) / 16384.0f;
    int cls = marks_class(tg);
    fprintf(stderr, "[3d] marks check: arrow %d kind %u class %s colour %u at %.2f %.2f %.2f %s, tick %u\n", i, kind,
            v3d_tgt_class_name(cls), MEM32(a + 0x20), p[0], p[1], p[2], v3d_arrow_in_view(vp, p, clip) ? "in view" : "out of view",
            TICK16());
}

/* GTA2_3D_CHECK=fire: this frame's particles and burning cars (gta2_view3d_sprite), looked at in fire_frame. */
#define FIRE_CARS 16
#define FIRE_PARTS 1024
#define FIRE_TRACK 2048                              /* a power of two */
typedef struct { uint32_t car; float pos[3]; uint16_t damage; uint8_t stage, a9; int key; } fire_car_t;
typedef struct { uint32_t spr; int rel, flame; float pos[3], w, h; int px[2]; } fire_part_t;   /* px: its image, captured */
static fire_car_t g_fc[FIRE_CARS];
static int g_nfc;
static fire_part_t g_fp[FIRE_PARTS];
static int g_nfp, g_fp_under;
/* The cars followed: their last state, and the second's counts of particle frames near them. */
typedef struct { fire_car_t c; uint64_t seen; int in_sec; uint32_t hist[256], flames, wide; } fire_follow_t;
static fire_follow_t g_ff[FIRE_CARS];
static uint32_t g_fh[256], g_fh_wide, g_fh_flames;   /* every particle frame this second */
/* Each particle sprite followed from its first frame to its last: where it started and how its frames ran. */
typedef struct { uint32_t spr; int rel0, rel_min, rel_max, last_rel; uint32_t t0, t1; uint64_t f0, f1; float pos0[3], side_min, side_max; } fire_track_t;
static fire_track_t g_ftk[FIRE_TRACK];
/* Ended particles by first frame: how many, their lives in ticks, the frames they went through and their size on
 * the ground (the corners' larger side, blocks: the game scales a particle's image as it goes). */
typedef struct { uint32_t n, life_sum, life_max, life_min; int rel_min, rel_max; float side_min, side_max; } fire_phase_t;
static fire_phase_t g_fph[256];
static uint8_t g_fimg_said[256];                     /* a rel's image size said */
static uint64_t g_fire_frames;
static uint32_t g_fire_t0, g_fire_t5;

/* GTA2_3D_CHECK=shots (a word beside fire; a diagnostic): the weapon particles, read and logged (shots plan, stage
 * 0a). Every type 8 sprite whose rel is outside the ranges already known (g3fx_classify's classes, the ambient dot
 * 0x10, the fire's sparks 0x03..0x11 and 0x00) gets one line a world tick of its life: its place, its angle (the word
 * +0x00), the four corners [[spr+4]+0x0C+8k], its image's size, the sprite's own words +0x00..+0x34 printed raw (never
 * followed: +8 of a particle is not an object), and the frame's nearest ped (its sprite's fields, ped_read). Each
 * address is followed in a fixed table: a sprite met again after it was gone, or whose rel went back, is said so.
 * The bullet in flight is not a particle: it is a code object drawn as a type 4 sprite, its object at [spr+8] (type 4:
 * an object, as props_note reads it) and its kind at [obj+0x18]: 254 the machine gun's, 265 the pistol's (seen with
 * GTA2_3D_CHECK=props: work/shots/wall3, wall6). Any other type 4 code object seen moving 0.1 block or more in a tick
 * joins them (said once, at most SHOTS_KINDS kinds). Each gets the same line, "obj OBJ kind K" for "rel", with the
 * object's words +0x00..+0x4C.
 * Reads go through guest_read; nothing is written. The lines are capped at SHOTS_CAP a second, the rest counted. */
#define SHOTS_PARTS 512                              /* noted a frame */
#define SHOTS_TRACK 1024                             /* followed, by address */
#define SHOTS_CAP 400                                /* lines a second */
#define SHOTS_WORDS 14                               /* +0x00..+0x34 */
#define SHOTS_OBJ_WORDS 20                           /* a bullet object's +0x00..+0x4C */
#define SHOTS_KINDS 16                               /* the code object kinds followed as bullets */
#define SHOTS_WATCH 256                              /* type 4 code objects watched for motion, by address */
typedef struct { uint32_t spr; int rel; float pos[3]; uint32_t w[SHOTS_WORDS]; int32_t c[8]; uint8_t w_ok, c_ok, ow_ok; int px[2];
                 uint32_t obj, kind, ow[SHOTS_OBJ_WORDS]; } shots_part_t;
typedef struct { uint32_t spr, kind, tick; float pos[2]; } shots_watch_t;
static uint32_t g_sh_kind[SHOTS_KINDS] = { 254, 265 };
static int g_sh_nkind = 2;
static shots_watch_t g_sw[SHOTS_WATCH];
typedef struct { uint32_t spr, t0, t1; int rel0, last_rel; uint64_t f1; uint32_t lives; uint8_t obj; } shots_track_t;   /* obj: a bullet */
static shots_part_t g_sp[SHOTS_PARTS];
static int g_nsp, g_sp_over;
static shots_track_t g_stk[SHOTS_TRACK];
static uint64_t g_shots_frames;
static uint32_t g_shots_t0, g_shots_lines, g_shots_dropped;
static int check_word(const char *w);
static int shots_on(void) {
    static int on = -1;
    if (on < 0) on = check_word("shots");
    return on;
}
static int shots_known(int rel) {
    return g3fx_classify(rel, NULL, NULL) != G3FX_NONE || rel == 0x00 || (rel >= 0x03 && rel <= 0x11);
}
/* A type 4 code object's kind: followed as a bullet when it is one of g_sh_kind, or when this very sprite is seen moving
 * 0.1 block or more from one world tick to the next (the kind is then added, said once). */
static int shots_bullet_kind(uint32_t spr, uint32_t kind, const float pos[3]) {
    for (int i = 0; i < g_sh_nkind; i++) if (g_sh_kind[i] == kind) return 1;
    uint32_t tick = MEM16(TICK_VA), h = (spr >> 4) * 2654435761u >> 24 & (SHOTS_WATCH - 1);
    shots_watch_t *w = NULL;
    for (int k = 0; k < 8 && !w; k++, h = (h + 1) & (SHOTS_WATCH - 1))
        if (g_sw[h].spr == spr || !g_sw[h].spr) w = &g_sw[h];
    if (!w) w = &g_sw[(spr >> 4) * 2654435761u >> 24 & (SHOTS_WATCH - 1)];   /* the probe full: its first entry, replaced */
    if (w->spr == spr && w->kind == kind && w->tick == tick) return 0;       /* this tick already */
    int moved = w->spr == spr && w->kind == kind && (uint16_t)(tick - w->tick) == 1 &&
                hypotf(pos[0] - w->pos[0], pos[1] - w->pos[1]) >= 0.1f;
    float d = w->spr == spr ? hypotf(pos[0] - w->pos[0], pos[1] - w->pos[1]) : 0;
    *w = (shots_watch_t){ spr, kind, tick, { pos[0], pos[1] } };
    if (!moved || g_sh_nkind == SHOTS_KINDS) return 0;
    g_sh_kind[g_sh_nkind++] = kind;
    fprintf(stderr, "[3d] shots: tick %u code object kind %u moves (spr %08X at %.3f,%.3f, %.3f blocks in a tick): followed from now as a bullet\n",
            tick, kind, spr, pos[0], pos[1], d);
    return 1;
}
/* At a sprite's call: noted for shots_frame when it is a type 8 particle of a rel not already known, or a bullet. */
static void shots_note(uint32_t spr, uint32_t type, const v3d_sprite_t *s) {
    uint32_t obj = 0, kind = 0;
    if (type == 4) {                                 /* the bullet: a code object (type 4's +8 is its object) */
        if (guest_read(spr + 8, &obj, 4) || !obj || guest_read(obj + 0x18, &kind, 4) || !shots_bullet_kind(spr, kind, s->pos)) return;
    } else if (type != 8 || s->fx_rel < 0 || shots_known(s->fx_rel)) return;
    if (g_nsp == SHOTS_PARTS) { g_sp_over++; return; }
    shots_part_t *p = &g_sp[g_nsp++];
    memset(p, 0, sizeof *p);
    p->spr = spr, p->rel = obj ? -1 : s->fx_rel, p->obj = obj, p->kind = kind;
    if (obj && !guest_read(obj, p->ow, sizeof p->ow)) p->ow_ok = 1;
    memcpy(p->pos, s->pos, sizeof p->pos);
    uint8_t b[4 * SHOTS_WORDS];
    if (!guest_read(spr, b, sizeof b)) {
        p->w_ok = 1;
        for (int i = 0; i < SHOTS_WORDS; i++) p->w[i] = (uint32_t)b[4 * i] | (uint32_t)b[4 * i + 1] << 8 | (uint32_t)b[4 * i + 2] << 16 | (uint32_t)b[4 * i + 3] << 24;
        if (p->w[1] && !guest_read(p->w[1] + 0x0C, p->c, sizeof p->c)) p->c_ok = 1;   /* the corners, x and y Q14 */
    }
}
/* The captured image's size (texels) of the particle just noted, if it is this sprite's. */
static void shots_note_image(int w, int h) {
    if (shots_on() && g_nsp && g_sp[g_nsp - 1].spr == g_pend_va) g_sp[g_nsp - 1].px[0] = w, g_sp[g_nsp - 1].px[1] = h;
}
/* At a frame's end: a line for each noted particle not yet said this tick, with the frame's nearest ped. */
static void shots_frame(void) {
    uint32_t tick = MEM16(TICK_VA), now = hle_ticks_ms();
    uint64_t fr = ++g_shots_frames;
    if (!g_shots_t0) {
        g_shots_t0 = now;
        fprintf(stderr, "[3d] shots: the weapon particles (type 8, rel outside the known ranges) and the bullets (code objects of kinds 254, "
                        "265 and any seen moving), a line a tick each; at most %d lines a second, the rest counted and said\n", SHOTS_CAP);
    }
    if (now - g_shots_t0 >= 1000) {
        if (g_shots_dropped || g_sp_over)
            fprintf(stderr, "[3d] shots: tick %u over the cap of %d lines a second: %u lines left out; over %d particles a frame: %d\n", tick,
                    SHOTS_CAP, g_shots_dropped, SHOTS_PARTS, g_sp_over);
        g_shots_t0 = now, g_shots_lines = g_shots_dropped = 0, g_sp_over = 0;
    }
    uint32_t player = player_of(), me = 0;
    if (player && guest_read(player + 0x2C4, &me, 4)) me = 0;   /* the player's ped (0x004A7FA2) */
    for (int i = 0; i < g_nsp; i++) {
        shots_part_t *p = &g_sp[i];
        uint32_t h = (p->spr >> 4) * 2654435761u >> 22 & (SHOTS_TRACK - 1);
        shots_track_t *t = NULL, *empty = NULL, *old = NULL;
        for (int k = 0; k < SHOTS_TRACK && !t; k++, h = (h + 1) & (SHOTS_TRACK - 1)) {
            if (g_stk[h].spr == p->spr) t = &g_stk[h];
            else if (!g_stk[h].spr && !empty) empty = &g_stk[h];
            else if (g_stk[h].spr && g_stk[h].f1 + 1 < fr && (!old || g_stk[h].f1 < old->f1)) old = &g_stk[h];
            if (!g_stk[h].spr && empty) break;       /* the probe's end: not followed yet */
        }
        const char *what = "";
        char again[96] = "";
        if (!t) {                                    /* new: a free entry, else the longest gone */
            if (!(t = empty ? empty : old)) continue;
            *t = (shots_track_t){ p->spr, tick, tick, p->rel, p->rel, fr, 1, p->obj != 0 };
            what = " new";
        } else if (t->f1 + 1 < fr || p->rel < t->last_rel || (p->obj != 0) != t->obj) {   /* gone a frame, its frames
                                                                                        began again, or bullet <-> particle */
            char was[16], last[16];
            if (t->obj) snprintf(was, sizeof was, "bullet"), snprintf(last, sizeof last, "bullet");
            else snprintf(was, sizeof was, "rel %02x", t->rel0), snprintf(last, sizeof last, "%02x", t->last_rel);
            snprintf(again, sizeof again, " again (gone %u ticks, life %u, born %s, last %s)",
                     (uint32_t)(uint16_t)(tick - t->t1), (uint32_t)(uint16_t)(t->t1 - t->t0) + 1, was, last);
            t->t0 = tick, t->rel0 = p->rel, t->lives++, t->obj = p->obj != 0;
            what = again;
        } else if (t->t1 == tick) {                  /* said this tick */
            t->f1 = fr, t->last_rel = p->rel;
            continue;
        }
        t->t1 = tick, t->f1 = fr, t->last_rel = p->rel;
        if (g_shots_lines >= SHOTS_CAP) { g_shots_dropped++; continue; }
        g_shots_lines++;
        const v3d_sprite_t *best = NULL;             /* the frame's nearest ped */
        float bd = 1e9f;
        for (int k = 0; k < g_nspr; k++) {
            const v3d_sprite_t *q = &g_spr[k];
            if (q->kind != K_PED || !q->ped) continue;
            float d = hypotf(q->pos[0] - p->pos[0], q->pos[1] - p->pos[1]);
            if (d < bd) bd = d, best = q;
        }
        char buf[1536];
        char rel[32];
        if (p->obj) snprintf(rel, sizeof rel, "obj %08X kind %u", p->obj, p->kind);
        else snprintf(rel, sizeof rel, "rel %02x", p->rel);
        int at = snprintf(buf, sizeof buf, "[3d] shots: tick %u spr %08X %s%s age %u image %dx%d at %.3f,%.3f,%.3f", tick, p->spr, rel,
                          what, (uint32_t)(uint16_t)(tick - t->t0), p->px[0], p->px[1], p->pos[0], p->pos[1], p->pos[2]);
        if (p->w_ok) at += snprintf(buf + at, sizeof buf - (size_t)at, " ang %u", p->w[0] & 0xFFFFu);
        if (p->c_ok)
            at += snprintf(buf + at, sizeof buf - (size_t)at, " corners %.4f,%.4f %.4f,%.4f %.4f,%.4f %.4f,%.4f", p->c[0] / 16384.0, p->c[1] / 16384.0,
                           p->c[2] / 16384.0, p->c[3] / 16384.0, p->c[4] / 16384.0, p->c[5] / 16384.0, p->c[6] / 16384.0, p->c[7] / 16384.0);
        else at += snprintf(buf + at, sizeof buf - (size_t)at, " corners not read");
        if (p->w_ok) {
            at += snprintf(buf + at, sizeof buf - (size_t)at, " words");
            for (int k = 0; k < SHOTS_WORDS; k++) at += snprintf(buf + at, sizeof buf - (size_t)at, " %08X", p->w[k]);
        } else at += snprintf(buf + at, sizeof buf - (size_t)at, " words not read");
        if (p->ow_ok) {
            at += snprintf(buf + at, sizeof buf - (size_t)at, " objwords");
            for (int k = 0; k < SHOTS_OBJ_WORDS; k++) at += snprintf(buf + at, sizeof buf - (size_t)at, " %08X", p->ow[k]);
        }
        if (best)
            snprintf(buf + at, sizeof buf - (size_t)at, " ped %08X%s st %d flags %08X head %.1f at %.3f,%.3f,%.3f dist %.3f", best->ped,
                     best->ped == me ? " (player)" : "", best->anim_state, best->ped_flags, (double)(best->heading * 180.0f / (float)M_PI),
                     best->pos[0], best->pos[1], best->pos[2], bd);
        else snprintf(buf + at, sizeof buf - (size_t)at, " no ped drawn");
        fprintf(stderr, "%s\n", buf);
    }
    g_nsp = 0;
}

/* At a sprite's call: its fire fields (always), and with the check on, the frame's note of it. */
static void fx_read(uint32_t spr, uint32_t type, v3d_sprite_t *s) {
    s->fx_rel = -1, s->flame = 0, s->car_damage = 0, s->car_stage = 0, s->car_a9 = 0, s->car_deltas = 0;
    uint8_t a9 = 0;
    if (type == 8 || type == 4) {
        int f = MEM16(spr + 0x22);
        if (type == 8 && g_fx_base > 0 && f >= g_fx_base) s->fx_rel = f - g_fx_base;
        if (type == 8 && g_fx_base > 0 && f < g_fx_base) g_fp_under++;
        if (type == 4 && g_flame0 >= 0 && f >= g_flame0 && f < g_flame0 + g_flame_n) s->flame = (uint8_t)(1 + f - g_flame0);
    } else if (type == 2 && s->car) {
        uint8_t c[0xAA - 0x74];                      /* car+0x74 .. car+0xA9 in one read */
        if (!guest_read(s->car + 0x74, c, sizeof c))
            s->car_damage = (uint16_t)(c[0] | c[1] << 8), s->car_stage = c[0x8C - 0x74], s->car_a9 = a9 = c[0xA9 - 0x74];
        uint8_t dl[4];                               /* car+8: the delta mask (setters sub_00422F00, sub_004213D0; read at 0x0044B0C3) */
        if (!guest_read(s->car + 8, dl, sizeof dl)) s->car_deltas = (uint32_t)dl[0] | (uint32_t)dl[1] << 8 | (uint32_t)dl[2] << 16 | (uint32_t)dl[3] << 24;
    }
    if (shots_on()) shots_note(spr, type, s);       /* GTA2_3D_CHECK=shots */
    if (!fire_on()) return;
    if (s->kind == K_CAR && s->car) {                /* every car once (a key script's targets): where, and its state */
        static uint32_t seen[1024];
        uint32_t h = (s->car >> 4) * 2654435761u >> 22, k = 0;
        while (k < 1024 && seen[h] && seen[h] != s->car) h = (h + 1) & 1023, k++;
        if (k < 1024 && !seen[h])
            seen[h] = s->car, fprintf(stderr, "[3d] fire: tick %u car %08X key %d met at %.2f,%.2f,%.2f: damage %u stage %u\n",
                                      MEM16(TICK_VA), s->car, s->key, s->pos[0], s->pos[1], s->pos[2], s->car_damage, s->car_stage);
    }
    if (s->kind == K_CAR && (s->car_stage >= 3 || s->car_damage == CAR_WRECKED) && g_nfc < FIRE_CARS)
        g_fc[g_nfc++] = (fire_car_t){ s->car, { s->pos[0], s->pos[1], s->pos[2] }, s->car_damage, s->car_stage, a9, s->key };
    if ((s->fx_rel >= 0 || s->flame) && g_nfp < FIRE_PARTS) {
        fire_part_t *p = &g_fp[g_nfp++];
        uint32_t shape = MEM32(spr + 4);             /* the corners (see v3d_sprite_t): the piece's size on the ground */
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (uint32_t k = 0; shape && k < 4; k++) {
            float x = (float)(int32_t)MEM32(shape + 0x0C + 8 * k) / 16384.0f, y = (float)(int32_t)MEM32(shape + 0x10 + 8 * k) / 16384.0f;
            x0 = fminf(x0, x), x1 = fmaxf(x1, x), y0 = fminf(y0, y), y1 = fmaxf(y1, y);
        }
        *p = (fire_part_t){ spr, s->flame ? -1 : s->fx_rel, s->flame, { s->pos[0], s->pos[1], s->pos[2] }, shape ? x1 - x0 : 0, shape ? y1 - y0 : 0,
                            { 0, 0 } };
    }
}

/* GTA2_3D_CHECK=fire: the captured image's size (texels) of the particle just noted, if it is this sprite's. */
static void fire_note_image(int w, int h) {
    if (fire_on() && g_nfp && g_fp[g_nfp - 1].spr == g_pend_va) g_fp[g_nfp - 1].px[0] = w, g_fp[g_nfp - 1].px[1] = h;
}

/* The electro gun's colour (gta2_view3d_fx_electro_colour): the mean of the texels that show (g3sh_mean_rgb) of the
 * level's first electro sprite (rel 0xAF..0xBE) whose texels are at hand, read as arrow_seen reads them (the cache
 * d3d_raster_prepare made for this draw). A level anew (g_fx_key) forgets the last colour at its first electro sprite,
 * so another city's frame is never drawn in the last one's colour; until a measure, the effects keep the game's sprite. */
static void electro_note_image(int rel, const surf_t *t, int x0, int y0, int w, int h) {
    static uint32_t key[3];
    static int state;                                /* this level: 0 not tried, 1 tried (texels not at hand), 2 measured */
    if (g3fx_classify(rel, NULL, NULL) != G3FX_ELECTRO) return;
    if (memcmp(key, g_fx_key, sizeof key)) memcpy(key, g_fx_key, sizeof key), state = 0;
    if (state == 2) return;
    float rgb[3] = { 0, 0, 0 };
    int n = 0;
    if (t && t->argb && t->argb_gen == t->gen && t->argb_w == t->w && t->argb_h == t->h && w > 0 && h > 0)
        n = g3sh_mean_rgb(t->argb, t->keyed, t->w, x0, y0, w, h, rgb);
    if (n > 0 || state == 0) gta2_view3d_fx_electro_colour(rgb, n);
    state = n > 0 ? 2 : 1;
}

/* A second's counts of particle frames, as "rel:count" runs (hex rel). */
static void fire_hist_str(const uint32_t *h, char *out, size_t n) {
    size_t at = 0;
    out[0] = 0;
    for (int r = 0; r < 256 && at + 16 < n; r++)
        if (h[r]) at += (size_t)snprintf(out + at, n - at, " %02x:%u", r, h[r]);
}

static void fire_track_end(fire_track_t *t) {
    if (t->rel0 >= 0 && t->rel0 < 256) {
        fire_phase_t *ph = &g_fph[t->rel0];
        uint32_t life = (uint32_t)(uint16_t)(t->t1 - t->t0) + 1;
        if (!ph->n) ph->rel_min = t->rel_min, ph->rel_max = t->rel_max, ph->life_min = life, ph->side_min = t->side_min, ph->side_max = t->side_max;
        ph->side_min = fminf(ph->side_min, t->side_min), ph->side_max = fmaxf(ph->side_max, t->side_max);
        ph->n++, ph->life_sum += life;
        if (life > ph->life_max) ph->life_max = life;
        if (life < ph->life_min) ph->life_min = life;
        if (t->rel_min < ph->rel_min) ph->rel_min = t->rel_min;
        if (t->rel_max > ph->rel_max) ph->rel_max = t->rel_max;
    }
    t->spr = 0;
}

/* GTA2_3D_CHECK=fire, at a frame's end: the cars at stage 3 or more or blown up (a line on each change, and each
 * second their state and the particle frames seen within 2 blocks of them), every new explosion piece (rel 0x14
 * to 0x48: its frame, place and size), and every 5 s the ended particles by first frame (their lives and frames). */
static void fire_frame(void) {
    uint32_t tick = MEM16(TICK_VA), now = hle_ticks_ms();
    uint64_t fr = ++g_fire_frames;
    if (!g_fire_t0) g_fire_t0 = g_fire_t5 = now;
    for (int i = 0; i < g_nfc; i++) {                /* the cars: followed, and their changes said */
        fire_car_t *c = &g_fc[i];
        fire_follow_t *f = NULL, *old = &g_ff[0];
        for (int k = 0; k < FIRE_CARS && !f; k++) if (g_ff[k].c.car == c->car) f = &g_ff[k];
        if (!f) {
            for (int k = 0; k < FIRE_CARS; k++) if (g_ff[k].seen < old->seen) old = &g_ff[k];
            f = old;
            memset(f, 0, sizeof *f);
            fprintf(stderr, "[3d] fire: tick %u frame %llu car %08X key %d first seen: damage %u stage %u a9 %u at %.2f,%.2f,%.2f\n",
                    tick, (unsigned long long)fr, c->car, c->key, c->damage, c->stage, c->a9, c->pos[0], c->pos[1], c->pos[2]);
        } else if (c->stage != f->c.stage || (c->damage == CAR_WRECKED) != (f->c.damage == CAR_WRECKED) || (c->a9 == 0) != (f->c.a9 == 0)) {
            fprintf(stderr, "[3d] fire: tick %u frame %llu car %08X key %d changed: damage %u -> %u, stage %u -> %u, a9 %u -> %u at %.2f,%.2f,%.2f\n",
                    tick, (unsigned long long)fr, c->car, c->key, f->c.damage, c->damage, f->c.stage, c->stage, f->c.a9, c->a9,
                    c->pos[0], c->pos[1], c->pos[2]);
        }
        f->c = *c, f->seen = fr, f->in_sec = 1;
    }
    for (int i = 0; i < g_nfp; i++) {                /* the particles: counted, near each car seen this frame, and followed */
        fire_part_t *p = &g_fp[i];
        if (p->flame) g_fh_flames++;
        else if (p->rel < 256) g_fh[p->rel]++;
        else g_fh_wide++;
        for (int k = 0; k < FIRE_CARS; k++) {
            fire_follow_t *f = &g_ff[k];
            if (!f->c.car || f->seen != fr) continue;
            float dx = p->pos[0] - f->c.pos[0], dy = p->pos[1] - f->c.pos[1];
            if (dx * dx + dy * dy > 4.0f) continue;
            if (p->flame) f->flames++;
            else if (p->rel < 256) f->hist[p->rel]++;
            else f->wide++;
        }
        if (p->flame) continue;
        uint32_t h = (p->spr >> 4) * 2654435761u >> 21 & (FIRE_TRACK - 1);
        fire_track_t *t = NULL, *empty = NULL;       /* its entry within 64 probes, else the first free one */
        for (int k = 0; k < 64 && !t; k++, h = (h + 1) & (FIRE_TRACK - 1))
            if (g_ftk[h].spr == p->spr) t = &g_ftk[h];
            else if (!g_ftk[h].spr && !empty) empty = &g_ftk[h];
        if (!t && !(t = empty)) continue;
        if (t->spr && (t->f1 + 1 < fr || p->rel < t->last_rel - 8)) fire_track_end(t);   /* gone a frame, or its frames began again */
        if (!t->spr) {
            float side = fmaxf(p->w, p->h);
            *t = (fire_track_t){ p->spr, p->rel, p->rel, p->rel, p->rel, tick, tick, fr, fr, { p->pos[0], p->pos[1], p->pos[2] }, side, side };
            if (p->rel >= 0x14 && p->rel <= 0x48)
                fprintf(stderr, "[3d] fire: tick %u frame %llu piece %08X rel %02x at %.3f,%.3f,%.3f corners %.3fx%.3f image %dx%d\n", tick,
                        (unsigned long long)fr, p->spr, p->rel, p->pos[0], p->pos[1], p->pos[2], p->w, p->h, p->px[0], p->px[1]);
        }
        t->t1 = tick, t->f1 = fr, t->last_rel = p->rel;
        t->side_min = fminf(t->side_min, fmaxf(p->w, p->h)), t->side_max = fmaxf(t->side_max, fmaxf(p->w, p->h));
        if (p->rel < 256 && p->px[0] > 1 && !g_fimg_said[p->rel])
            g_fimg_said[p->rel] = 1, fprintf(stderr, "[3d] fire: rel %02x image %dx%d\n", p->rel, p->px[0], p->px[1]);
        if (p->rel < t->rel_min) t->rel_min = p->rel;
        if (p->rel > t->rel_max) t->rel_max = p->rel;
    }
    for (int k = 0; k < FIRE_TRACK; k++)             /* the particles not seen this frame or the last: ended */
        if (g_ftk[k].spr && g_ftk[k].f1 + 1 < fr) fire_track_end(&g_ftk[k]);
    g_nfc = g_nfp = 0;
    char buf[2048];
    if (now - g_fire_t0 >= 1000) {                   /* each second: the cars and every particle frame seen */
        for (int k = 0; k < FIRE_CARS; k++) {
            fire_follow_t *f = &g_ff[k];
            if (!f->c.car || !f->in_sec) continue;
            fire_hist_str(f->hist, buf, sizeof buf);
            fprintf(stderr, "[3d] fire: tick %u car %08X key %d damage %u%s stage %u a9 %u at %.2f,%.2f; near (2 blocks): flames %u,%s%s\n",
                    tick, f->c.car, f->c.key, f->c.damage, f->c.damage == CAR_WRECKED ? " (blown up)" : "", f->c.stage, f->c.a9,
                    f->c.pos[0], f->c.pos[1], f->flames, buf[0] ? " rels" : " no particle", buf);
            f->in_sec = 0, f->flames = f->wide = 0, memset(f->hist, 0, sizeof f->hist);
        }
        fire_hist_str(g_fh, buf, sizeof buf);
        if (buf[0] || g_fh_flames || g_fh_wide || g_fp_under)
            fprintf(stderr, "[3d] fire: tick %u all particles this second: flames %u, under BASE %d, rel >= 256 %u, rels%s\n", tick,
                    g_fh_flames, g_fp_under, g_fh_wide, buf);
        memset(g_fh, 0, sizeof g_fh), g_fh_wide = g_fh_flames = 0, g_fp_under = 0;
        g_fire_t0 = now;
    }
    if (now - g_fire_t5 >= 5000) {                   /* every 5 s: the ended particles by first frame */
        int said = 0;
        for (int r = 0; r < 256; r++) {
            fire_phase_t *ph = &g_fph[r];
            if (!ph->n) continue;
            if (!said++) fprintf(stderr, "[3d] fire: ended particles by first rel (count, life in ticks min/mean/max, rels seen, "
                                 "size on the ground in blocks min..max):\n");
            fprintf(stderr, "[3d] fire:   %02x: %u, %u/%.1f/%u, %02x..%02x, %.3f..%.3f\n", r, ph->n, ph->life_min, (double)ph->life_sum / ph->n,
                    ph->life_max, ph->rel_min, ph->rel_max, ph->side_min, ph->side_max);
        }
        memset(g_fph, 0, sizeof g_fph);
        g_fire_t5 = now;
    }
}
static void ped_log(void);
static void peds2_log(void);
static void cardetail_log(void);
static void sky_trace_log(void);

void gta2_view3d_draw_begin(void) {
    hle_metal_tri_hook = NULL, g_phase = 0;
    memset(g_arrow_drawn, 0, sizeof g_arrow_drawn);  /* until this frame's pass draws them */
    if (v3d_rect_frame_begin(&g_rect, 0, NULL, 0, 0, 0) >= 0) {   /* never: draw_end always follows; put back before anything else */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] render rect: still widened at a draw's start; put back\n");
    }
    g_draw_rect_ok = 0, g_tgt_ped = g_tgt_spr = 0, g_tgt_seen = 0;
    g_frame_on = gta2_view3d_on();
    if (!g_frame_on) {                               /* off, or not in a game: no hook */
        if (g_atlas && !g_gta2_3d_want) atlas_free();   /* turned off: the atlas goes (kept across the frontend) */
        if (g_city_live) city_free();                /* the level's map and tiles go, once */
        return;
    }
    if (g_tr == 1) g_tr = 2;
    if (!g_tr && ++g_tr_frames == 400 && getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "trace")) g_tr = 1;
    if (city_init() != 0) {                          /* no shaders: the world stays 2D */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] the city could not be made ready; the world is drawn in 2D\n");
        return;
    }
    static int mirror_read;
    if (!mirror_read && getenv("GTA2_3D_SIDE_MIRROR")) {   /* a diagnostic: sides mirrored against the game's rule (before the map is built) */
        v3d_side_mirror = (unsigned)strtoul(getenv("GTA2_3D_SIDE_MIRROR"), NULL, 0) & 15;
        fprintf(stderr, "[3d] map: sides mirrored 0x%x (GTA2_3D_SIDE_MIRROR)\n", v3d_side_mirror);
    }
    mirror_read = 1;
    g_city_live = 1;
    map_update();
    fx_level_update();                               /* the particles' BASE, once a level */
    marks_level_update();                            /* the arrow targets' classes, once a level (the same key) */
    tiles_update();
    if (g_tiles) anim_update(), classic_sky_update();
    tint_take();
    if (!city_ready()) return;                       /* no map or no tiles (said once): the world stays 2D */
    if (getenv("GTA2_3D_CULL")) g_cull = !strcmp(getenv("GTA2_3D_CULL"), "front") ? MTLCullModeFront : MTLCullModeNone;
    if (!g_atlas) {
        id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:ATLAS height:ATLAS mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite, d.storageMode = MTLStorageModePrivate;
        g_atlas = dev ? [dev newTextureWithDescriptor:d] : nil;
        if (!g_atlas) {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] capture: no %dx%d atlas; the world is drawn in 2D\n", ATLAS, ATLAS);
            return;
        }
    }
    static int dump_chosen;
    static uint64_t frames;
    if (!dump_chosen && ++frames > 600 && g_nspr >= 6 && getenv("GTA2_3D_ATLAS_DUMP"))   /* the last frame's count */
        dump_chosen = 1, g_dump_frame = 1;
    g_nspr = 0, g_state = 0, g_ax = g_ay = g_arow = g_full = 0, g_used_px = 0;
    g_phase = 1;
    if (topdown_on()) {                              /* the check: everything drawn in 2D, the sprites captured and noted */
        g_nmask = g_nshade = g_nshade_b = g_ntd_cars = 0, g_dump_frame = 0;
        hle_metal_tri_hook = tri_hook_topdown;
        return;
    }
    hle_metal_tri_hook = tri_hook;
    live_begin();                                    /* the 3D pass draws this frame: the rectangles widened */
}

void gta2_view3d_draw_end(void) {
    live_end();                                      /* first, and whatever F9 did since the draw's start */
    int td = hle_metal_tri_hook == tri_hook_topdown;
    hle_metal_tri_hook = g_tr == 1 && g_phase && !td ? tri_hook : NULL;   /* the trace frame: the rest of it too */
    if (!g_phase) return;
    g_phase = 0;
    scene_update();                                  /* the scene light now is the world's, not the HUD's 1.0 (see k_sky) */
    sprite_done();
    g_state = 0;
    if (fire_on()) fire_frame();
    if (shots_on()) shots_frame();
    if (td) return;
    if (g_full) {
        static uint32_t last;
        uint32_t t = hle_ticks_ms();
        if (!last || t - last >= 5000)
            last = t, fprintf(stderr, "[3d] capture: the %dx%d atlas is full; this frame's sprites after the %dth were left out\n",
                              ATLAS, ATLAS, g_nspr);
    }
    if (g_dump_frame) {
        g_dump_frame = 0, g_dump_rows = g_ay + g_arow;
        hle_metal_at_target(dump_atlas);
        if (g_dump_rows) fprintf(stderr, "[3d] atlas dump: no pass was drawing at the world's end; nothing written\n");
    }
    g_ck_frames++, g_ck_spr += (uint64_t)g_nspr;
    ped_log();                                       /* GTA2_3D_CHECK=peds */
    peds2_log();                                     /* GTA2_3D_CHECK=peds2 */
    cardetail_log();                                 /* GTA2_3D_CHECK=cardetail */
    sky_trace_log();                                 /* GTA2_3D_CHECK=sky */
    live_report(g_nspr);
    double used = 100.0 * (double)g_used_px / ((double)ATLAS * ATLAS);
    if (used > g_ck_used_max) g_ck_used_max = used;
    check_tick();
}

/* A car's key in the GTA2-to-GTA III table (config/gta2-gta3-cars.txt): its
 * GTA2 car model, the byte at [car+0x84]. The car is the owner of a type 2
 * sprite ([sprite+8], sub_0040FEB0) and ped+0x16C; it holds its sprite at
 * [car+0x50]. Checked in the lift:
 *  - sub_00421F40 (0x00421F49) reads the byte [car+0x84] and hands it to
 *    sub_004BF1F0, then (0x00421F5B) takes the same object's sprite at
 *    [car+0x50]; sub_00422020 does the same with both fields.
 *  - sub_004BF1F0 (0x004BF1F0..0x004BF1FC) is the car info lookup:
 *    [[style+0x5C] + (model & 0xFF) * 4], style = [0x670684]; sub_00420200
 *    (0x0042020C) calls a model valid when that entry is not 0.
 *  - sub_004C0410 builds that table from the CARI chunk: table[rec[0]] = rec
 *    (0x004C04FA), so an entry's first byte is its model, and it rewrites
 *    rec[1] to the running total of the models' sprites (0x004C051F): the
 *    model's base sprite number in the car group.
 * The model is taken only when its entry exists and names it back. If not
 * (no style, no entry), the key falls back to the car's base sprite number,
 * [[car+0x50]+0x22] (the sprite's number in its group, sub_004BA230 at
 * 0x004BA230), plus 256 so that it can never be read as a model number
 * (models are bytes). -1: no car, or no sprite either. Reads only. */
static int car_key(uint32_t car) {
    if (!car) return -1;
    uint32_t style = MEM32(STYLE_VA), tab = style ? MEM32(style + 0x5C) : 0;
    uint32_t model = MEM8(car + 0x84);
    uint32_t rec = tab ? MEM32(tab + model * 4) : 0;
    if (rec && MEM8(rec) == model) return (int)model;
    uint32_t spr = MEM32(car + 0x50);
    return spr ? 256 + (int)MEM16(spr + 0x22) : -1;
}

/* Each car key the 3D view meets, said once (Task 6 draws by it). */
static void car_key_note(uint32_t spr) {
    static uint8_t said[(256 + 65536) / 8];
    uint32_t car = MEM32(spr + 8);
    int key = car_key(car);
    if (key < 0 || said[key >> 3] & (1u << (key & 7))) return;
    said[key >> 3] |= (uint8_t)(1u << (key & 7));
    if (key < 256) {
        uint32_t rec = MEM32(MEM32(MEM32(STYLE_VA) + 0x5C) + (uint32_t)key * 4);
        fprintf(stderr, "[3d] cars: key %d (the car's model; base sprite %u, the sprite's %u, %ux%u px)\n",
                key, MEM8(rec + 1), MEM16(spr + 0x22), MEM8(rec + 2), MEM8(rec + 3));
    } else {
        fprintf(stderr, "[3d] cars: key %d (no model entry for byte %u: base sprite %d)\n", key, MEM8(car + 0x84), key - 256);
    }
}

/* The animation states a ped is drawn as a GTA III model in (walk, run, stand) and a person's size are
 * gta2_view3d_peds.h's (v3d_ped_gate, V3D_PED_BLOCKS_PER_UNIT), with their evidence. */

/* ---- the readers the people's drawing and GTA2_3D_CHECK=peds2 share (peds2.md 1.3, 4, 5) ----
 * Every read is checked (guest_read); nothing is written.
 *  - The ped pool [0x5E5BBC] (P2_POOL_VA): its active list at +4, the next ped at ped+0x160 (sub_00403890), walked
 *    at most P2_MAX steps.
 *  - p2_weapon: the type [w+0x1C] (p2_type_of) of the weapon GetCurrentWeapon (sub_00434D70) would give, read
 *    without calling it (it writes ped+0x170 and the flags): w238 (ped+0x238) 2, the player's (the game's own test,
 *    sub_004333A0(2): [ped+0x238] == 2, at 0x00434D72..0x00434D7D): P = [ped+0x15C], the
 *    index the word P+0x788 (-1 none), the array P+0x718 (0x004A4870); else in a car (+0x16C): -2, the car's own
 *    weapon (a pool lookup not repeated here); else flag 0x2000 ? +0x174 : flag 0x200 ? none : +0x170
 *    (0x00434E31..0x00434E4A). -1 none, -3 not readable.
 *  - p2_car_place: a car's place and heading from its sprite [car+0x50] as place_of_sprite reads them (+0x14 Q14,
 *    the word +0x00 through v3d_heading_of_ang16: 0 north, clockwise). 0 ok.
 *  - p2_door_of: which of car's four Car_Doors (car+0x0C+16i, sub_0041F860) ped uses: the door's user, the dword
 *    +0x08 of it, car+0x14+16i (sub_00421380). -1 none or not readable. */
#define P2_POOL_VA 0x005E5BBCu
#define P2_MAX 1024
static int p2_type_of(uint32_t w) {                  /* [w+0x1C], the weapon's type; -1 none, -3 not readable */
    int16_t t;
    if (!w) return -1;
    return guest_read(w + 0x1C, &t, 2) ? -3 : (int)t;
}
static int p2_weapon(uint32_t w238, uint32_t p15C, int in_car, uint32_t flags, uint32_t w170, uint32_t w174) {
    if (w238 == 2) {
        int16_t idx;
        uint32_t w = 0;
        if (!p15C || guest_read(p15C + 0x788, &idx, 2)) return -3;
        if (idx == -1) return -1;
        if (guest_read(p15C + 0x718 + 4 * (uint32_t)(int32_t)idx, &w, 4)) return -3;
        return p2_type_of(w);
    }
    if (in_car) return -2;
    if (flags & 0x2000u) return p2_type_of(w174);
    if (flags & 0x200u) return -1;
    return p2_type_of(w170);
}
static int p2_car_place(uint32_t car, float pos[2], float *head) {   /* 0 ok */
    uint32_t spr = 0;
    int32_t q[2];
    uint16_t a;
    if (!car || guest_read(car + 0x50, &spr, 4) || !spr || guest_read(spr, &a, 2) || guest_read(spr + 0x14, q, sizeof q)) return -1;
    pos[0] = (float)q[0] / 16384.0f, pos[1] = (float)q[1] / 16384.0f, *head = v3d_heading_of_ang16(a);
    return 0;
}
static int p2_door_of(uint32_t car, uint32_t ped) {
    uint32_t d[16];                                  /* car+0x0C .. +0x4B: the four Car_Doors */
    if (!car || !ped || guest_read(car + 0x0C, d, sizeof d)) return -1;
    for (int j = 0; j < 4; j++) if (d[4 * j + 2] == ped) return j;
    return -1;
}

/* A car model's CARI door list, by sub_004BF210's rule (0x004BF210..0x004BF224): rec + 14 + rec[4] (the byte),
 * with rec = [[style+0x5C] + model*4] (sub_004BF1F0, car_key's lookup: taken only when its first byte names the model
 * back), the list being {u8 count; {i8 rx, i8 ry}[count]} (px: +rx the car's left, +ry its nose). Read once per model
 * a level (the style [0x670684], a global of the image read as the rest of this file reads it, and g_level are the
 * key) into a static table; at most 4 points are kept, a longer list cut and said once. Copies the points to rx, ry
 * and returns how many (0..4); -1: no entry, or not readable. */
static int cari_doors(int model, int8_t rx[4], int8_t ry[4]) {
    static struct { int8_t n, rx[4], ry[4]; } doors[256];   /* n: -1 none */
    static uint8_t have[256];                        /* 1: doors[model] read this level */
    static uint32_t key_style;
    static int key_level = -2, said_cut;
    uint32_t style, tab = 0, rec = 0;
    if (model < 0 || model > 255) return -1;
    style = MEM32(STYLE_VA);
    if (style != key_style || g_level != key_level) memset(have, 0, sizeof have), key_style = style, key_level = g_level;
    if (!have[model]) {
        uint8_t head[5], n = 0;
        int8_t pt[8];
        have[model] = 1, doors[model].n = -1;
        if (style && !guest_read(style + 0x5C, &tab, 4) && tab && !guest_read(tab + (uint32_t)model * 4, &rec, 4) && rec &&
            !guest_read(rec, head, sizeof head) && head[0] == model && !guest_read(rec + 14 + head[4], &n, 1)) {
            int k = n > 4 ? 4 : n;
            if (!k || !guest_read(rec + 15 + head[4], pt, 2 * (size_t)k)) {
                doors[model].n = (int8_t)k;
                for (int i = 0; i < k; i++) doors[model].rx[i] = pt[2 * i], doors[model].ry[i] = pt[2 * i + 1];
                if (n > 4 && !said_cut++)
                    fprintf(stderr, "[3d] cars: model %d lists %u doors in its CARI; the first 4 are kept (said once)\n", model, n);
            }
        }
    }
    int k = doors[model].n;
    for (int i = 0; i < k; i++) rx[i] = doors[model].rx[i], ry[i] = doors[model].ry[i];
    return k;
}

/* A car model's CARI flags, the bytes rec+0x0C and rec+0x0D of the record car_key finds (rec = [[style+0x5C] +
 * model*4], sub_004BF1F0, taken only when its first byte names the model back), the ones the game's testers read:
 * 0x0041FEC0 (+0x0C & 4, the roof lights with the headlights) and 0x0041FF10 (+0x0D & 2, the pop-up headlights), and
 * the rest of the byte for the others (+0x0C & 0x20 the for-hire light, & 0x40 the roof decal, & 0x80 the rear
 * emergency lights: cardetail Task 1). Read once per model into g_cari, again when the style [0x670684] or the level
 * changes. Copies both to out; 0 0 for a key that is no model (256 and up, -1) or a record not readable. */
static uint8_t g_cari[256][2];
static void car_cari(int key, uint8_t out[2]) {
    static uint8_t have[256];                        /* 1: g_cari[model] read for this style and level */
    static uint32_t key_style;
    static int key_level = -2;
    out[0] = out[1] = 0;
    if (key < 0 || key > 255) return;
    uint32_t style = MEM32(STYLE_VA), tab = 0, rec = 0;
    if (style != key_style || g_level != key_level) memset(have, 0, sizeof have), key_style = style, key_level = g_level;
    if (!have[key]) {
        uint8_t first = 0;
        have[key] = 1, g_cari[key][0] = g_cari[key][1] = 0;
        if (style && !guest_read(style + 0x5C, &tab, 4) && tab && !guest_read(tab + (uint32_t)key * 4, &rec, 4) && rec &&
            !guest_read(rec, &first, 1) && first == key && guest_read(rec + 0x0C, g_cari[key], 2))
            g_cari[key][0] = g_cari[key][1] = 0;
    }
    out[0] = g_cari[key][0], out[1] = g_cari[key][1];
}

/* A car's absolute sprite index (v3d_sprite_t's car_sprite, v3d_car_t.sprite), as the trace read it (cardetail Task 1,
 * cardetail_log below): [[style+0x14]+0], the car group's first index (sub_004BF2A0 for type 2, 0x004BF2B3), kept per
 * style and level, plus the word [[car+0x50]+0x22], the car sprite's number in its group (sub_004BA230). It is the
 * index SPRX [style+0x20] and the deltas' table [style+0x54] take (gta2_hd.c comp_map). V3D_CAR_NO_SPRITE when not
 * read. */
static uint32_t car_sprite(uint32_t car) {
    static uint32_t key_style;
    static int key_level = -2, grp_ok;
    static uint16_t grp0;
    uint32_t style = MEM32(STYLE_VA), grp = 0, spr = 0;
    uint16_t fr = 0;
    if (!car || !style) return V3D_CAR_NO_SPRITE;
    if (style != key_style || g_level != key_level || !grp_ok) {   /* read again until it can be */
        key_style = style, key_level = g_level;
        grp_ok = !guest_read(style + 0x14, &grp, 4) && grp && !guest_read(grp, &grp0, 2);
    }
    if (!grp_ok || guest_read(car + 0x50, &spr, 4) || !spr || guest_read(spr + 0x22, &fr, 2)) return V3D_CAR_NO_SPRITE;
    return (uint32_t)grp0 + fr;
}

/* For the cars' roof and rear lights (gta2_view3d_cars.h): the style's picture of a car sprite, checked reads only. */
void gta2_view3d_style_id(uint32_t id[2]) { id[0] = MEM32(STYLE_VA), id[1] = (uint32_t)g_level; }

/* The size from SPRX ([style+0x20] + 8 abs, sub_004BF280: +4 w, +5 h) and the palette the game registers the sprite
 * with (0x004C27AB..0x004C27B7, before d3ddll's [0x5952E4]): its virtual palette is sub_004BF430(2, abs), the sprites'
 * base [[style+0x0C]+2] plus abs (the jump table at 0x4BF4C0 sends type 2 to 0x004BF44F), the physical one PALX at
 * [style+0x28] (sub_004BF530: the word at 2 * the virtual), its colours in PPAL [style+0x2C] as tiles_update reads a
 * tile's: colour c of palette p at (p / 64) * 65536 + c * 256 + (p % 64) * 4, as B, G, R. PALX has 16384 entries; a
 * physical palette past [style+0x8]'s count, as tiles_update, is not read. */
int gta2_view3d_car_sprite(uint32_t abs, int wh[2], uint32_t pal[256]) {
    static uint8_t page[255 * 256 + 4];              /* one palette's column of a PPAL page */
    uint32_t style = MEM32(STYLE_VA), sprx = 0, base_tab = 0, palx = 0, ppal = 0;
    uint16_t npal = 0, base = 0, p = 0;
    uint8_t sz[2];
    if (!style || guest_read(style + 0x20, &sprx, 4) || !sprx || guest_read(sprx + 8 * abs + 4, sz, 2) ||
        guest_read(style + 0x0C, &base_tab, 4) || !base_tab || guest_read(base_tab + 2, &base, 2) ||
        guest_read(style + 0x28, &palx, 4) || !palx || guest_read(style + 0x2C, &ppal, 4) || !ppal ||
        guest_read(style + 0x8, &npal, 2))
        return -1;
    uint32_t vpal = (uint32_t)(uint16_t)(base + abs);   /* the game's 16-bit add */
    if (vpal >= 16384 || guest_read(palx + 2 * vpal, &p, 2) || p >= npal ||
        guest_read(ppal + (uint32_t)(p >> 6) * 65536 + (uint32_t)(p & 63) * 4, page, sizeof page))
        return -1;
    for (int c = 0; c < 256; c++) {
        const uint8_t *q = page + c * 256;           /* B, G, R */
        pal[c] = (uint32_t)q[2] << 16 | (uint32_t)q[1] << 8 | q[0];
    }
    wh[0] = sz[0], wh[1] = sz[1];
    return 0;
}

/* The deltas' table [style+0x54] (gta2_hd.c comp_map, cd_deltas below): a count of sprites at +0, then per sprite a
 * record: its delta count at +2, from +4 per delta a pointer and a u16 size. */
int gta2_view3d_car_delta(uint32_t abs, int n, uint8_t *runs, uint32_t cap, uint32_t *size) {
    uint32_t style = MEM32(STYLE_VA), tab = 0, rec = 0, data = 0;
    uint16_t count = 0, sz = 0;
    uint8_t cnt = 0;
    if (n < 0 || !style || guest_read(style + 0x54, &tab, 4) || !tab || guest_read(tab, &count, 2) || abs >= count ||
        guest_read(tab + 4 + abs * 4, &rec, 4) || !rec || guest_read(rec + 2, &cnt, 1))
        return -1;
    if (n >= cnt) return 0;
    uint32_t d = rec + 4 + (uint32_t)n * 8;
    if (guest_read(d, &data, 4) || guest_read(d + 4, &sz, 2) || !data || sz > cap || (sz && guest_read(data, runs, sz))) return -1;
    *size = sz;
    return 1;
}

/* A car's doors and driver (v3d_sprite_t's car_door_frame, car_driver, car_door_user), for a type 2 sprite's car: one
 * checked read of car+0x0C..+0x57. The four 16-byte Car_Doors at car+0x0C+16i (sub_0041F860; the loop at 0x00423A70
 * runs 4), each one's byte +0x00 its open frame, 0 shut .. 4 open (sub_00421A00 counts it up, sub_00421A80 down), and
 * its dword +0x08 its user (sub_00421380; p2_door_of's field, kept so the jack scan in ped_stage2 reads no car again);
 * the driver car+0x54 (sub_004221D0 writes it). All 0 when not read. */
static void car_doors_read(uint32_t car, v3d_sprite_t *s) {
    uint8_t d[0x58 - 0x0C];                          /* car+0x0C .. +0x57 */
    memset(s->car_door_frame, 0, sizeof s->car_door_frame), s->car_driver = 0;
    memset(s->car_door_user, 0, sizeof s->car_door_user);
    if (!car || guest_read(car + 0x0C, d, sizeof d)) return;
    for (int i = 0; i < 4; i++) {
        const uint8_t *u = d + 16 * i + 8;
        s->car_door_frame[i] = d[16 * i];
        s->car_door_user[i] = (uint32_t)u[0] | (uint32_t)u[1] << 8 | (uint32_t)u[2] << 16 | (uint32_t)u[3] << 24;
    }
    s->car_driver = (uint32_t)d[0x54 - 0x0C] | (uint32_t)d[0x55 - 0x0C] << 8 | (uint32_t)d[0x56 - 0x0C] << 16 |
                    (uint32_t)d[0x57 - 0x0C] << 24;
}

/* ---- the GTA2 ped, read (v3d_sprite_t's ped fields) ----
 * A ped sprite (type 3) has its owner at [sprite+8], the object the
 * animation picker sub_00497DF0 runs on (this = the owner; called every tick
 * from sub_0049C460, 0x0049C5D7): +0x6C its animation state (0..0x15, the
 * jump table at 0x004992BC), +0x7C the ped, +0x80 the sprite, +0x68 the
 * frame in the cycle, +0x10 a sub-state. Both are read as the game itself
 * reads them for this very sprite, unchecked (as the cars' [sprite+8]):
 * sub_004BE060 takes [sprite+8] through sub_0040FEA0 (0x004BE2ED, type 3)
 * and the ped [owner+0x7C] through sub_00433A20 (0x004BE2F8), then reads the
 * ped's +0x15C and +0x21C (0x004BE301, 0x004BE30B). The ped's fields come in
 * one checked read, +0x154..+0x27F (a page not mapped is not read; then the
 * ped is not read at all and stays a sprite): +0x168 its physics object
 * (whose word +0x40 is its heading, Ang16: place_of_ped), +0x16C its car,
 * +0x1AC, +0x1B0, +0x1B4 its place (Q14), +0x21C its flags (0x2000000 hidden,
 * 0x1000000 burning, 0x800 armed), +0x244 the byte of its clothes' remap
 * (0xFF none: sub_00435720 at 0x00435762, the getter sub_00433BA0), +0x26C
 * its sprite set 0, 1 or 2 (the frame base 0, 0x9E or 0x13C, 0x00497E1C..
 * 0x00497E44). People stage 2's (peds2.md 1.1, 1.3, 4), from the same read: +0x154
 * the car whose door it works (0x0043D2E2..0x0043D3FB), the byte +0x24C that door
 * (sub_00403A60; with sub_0041F860 at 0x0043D3C7), +0x15C, +0x170, +0x174 and
 * +0x238 for the weapon (p2_weapon), the word +0x216 its health, +0x240, +0x278
 * and +0x27C; and in a second checked read the owner's +0x0C..+0x71: +0x0C and
 * +0x10, and the bytes +0x68 (the frame), +0x70 (the ticks into it) and +0x71
 * (the ticks a frame lasts), as sub_00497DF0 reads them (+0x70 against +0x71 at
 * 0x00499061); -1s when that read fails. The ped's own heading ([phys+0x40]), a third checked read, only
 * under GTA2_3D_CHECK=peds (for the facing line); the drawing uses the sprite's angle. Nothing is
 * written. ped 0 and -1s: not read. */
static int peds_check_on(void);
static void ped_read(uint32_t spr, v3d_sprite_t *s) {
    s->anim_state = s->ped_set = s->remap = -1, s->ped = s->owner = 0;
    s->ped_flags = 0, s->ped_in_car = 0, s->ped_head_ok = 0, s->ped_heading = 0;
    s->ped_car154 = s->ped_p15C = s->ped_w170 = s->ped_w174 = 0;
    s->ped_door = s->ped_hp = s->ped_w238 = s->ped_w240 = s->ped_pst = s->ped_psub = -1;
    s->ped_frame = s->ped_ticks = s->ped_per = s->ped_event = s->ped_sub = -1;
    uint32_t own = MEM32(spr + 8);
    if (!own) return;
    uint32_t ped = MEM32(own + 0x7C);
    if (!ped) return;
    uint8_t b[0x280 - 0x154];                        /* ped+0x154 .. ped+0x27F */
    if (guest_read(ped + 0x154, b, sizeof b)) return;
#define PED_U32(off) ((uint32_t)b[(off) - 0x154] | (uint32_t)b[(off) - 0x153] << 8 | (uint32_t)b[(off) - 0x152] << 16 | \
                      (uint32_t)b[(off) - 0x151] << 24)
    s->owner = own, s->ped = ped;
    s->anim_state = (int)MEM32(own + 0x6C);
    for (int i = 0; i < 3; i++) s->ped_pos[i] = (float)(int32_t)PED_U32(0x1AC + 4 * i) / 16384.0f;
    s->ped_flags = PED_U32(0x21C);
    s->ped_in_car = PED_U32(0x16C) != 0;
    s->remap = b[0x244 - 0x154], s->ped_set = (int)PED_U32(0x26C);
    uint32_t phys = PED_U32(0x168);
    s->ped_car154 = PED_U32(0x154), s->ped_door = b[0x24C - 0x154];
    s->ped_p15C = PED_U32(0x15C), s->ped_w170 = PED_U32(0x170), s->ped_w174 = PED_U32(0x174);
    s->ped_hp = (int16_t)(b[0x216 - 0x154] | b[0x217 - 0x154] << 8);
    s->ped_w238 = (int)PED_U32(0x238), s->ped_w240 = (int)PED_U32(0x240);
    s->ped_pst = (int)PED_U32(0x278), s->ped_psub = (int)PED_U32(0x27C);
#undef PED_U32
    uint8_t c[0x72 - 0x0C];                          /* the owner (the Char) +0x0C .. +0x71 */
    if (!guest_read(own + 0x0C, c, sizeof c)) {
#define CHR_U32(off) ((uint32_t)c[(off) - 0x0C] | (uint32_t)c[(off) - 0x0B] << 8 | (uint32_t)c[(off) - 0x0A] << 16 | \
                      (uint32_t)c[(off) - 0x09] << 24)
        s->ped_event = (int)CHR_U32(0x0C), s->ped_sub = (int)CHR_U32(0x10);
        s->ped_frame = c[0x68 - 0x0C], s->ped_ticks = c[0x70 - 0x0C], s->ped_per = c[0x71 - 0x0C];
#undef CHR_U32
    }
    uint16_t a16 = 0;
    if (peds_check_on() && v3d_ped_gate(s->anim_state) && !(s->ped_flags & 0x02000000u) && !s->ped_in_car && phys && !guest_read(phys + 0x40, &a16, 2))
        s->ped_heading = v3d_heading_of_ang16(a16), s->ped_head_ok = 1;
}

/* Stage 2's fields of a v3d_ped_t (gta2_view3d_peds.h), for ped_model: ped_read's, plus what is read here, at the draw,
 * only for the people the renderer is handed (checked reads, nothing written):
 *  - the weapon (p2_weapon on ped_read's fields);
 *  - the car whose door the ped works and that door: +0x154 and the byte +0x24C; when +0x154 is 0 and the state is 6,
 *    7 or 9, the frame's car sprite one of whose door users is the ped, the door its index (the users as
 *    car_doors_read captured them, p2_door_of's field: a cop's jack, which the trace showed with +0x154 0);
 *  - that car's place and heading (p2_car_place), at the ped's own z (+0x1B4);
 *  - that door's CARI point and the car's whole list (cari_doors on the car's model, the byte car+0x84: car_model_of). */
static int car_model_of(uint32_t car);
static void ped_stage2(const v3d_sprite_t *s, v3d_ped_t *p) {
    p->frame = s->ped_frame, p->ticks = s->ped_ticks, p->per = s->ped_per, p->event = s->ped_event, p->sub = s->ped_sub;
    p->pst = s->ped_pst, p->psub = s->ped_psub, p->hp = s->ped_hp, p->w238 = s->ped_w238, p->w240 = s->ped_w240;
    p->car = 0, p->door = -1, p->car_ok = 0, p->car_heading = 0, p->door_rx = p->door_ry = 0, p->door_pt_ok = 0;
    p->ndoors = 0;
    memset(p->car_pos, 0, sizeof p->car_pos);
    p->weapon = -3;
    if (!s->ped) return;
    p->weapon = p2_weapon((uint32_t)s->ped_w238, s->ped_p15C, s->ped_in_car, s->ped_flags, s->ped_w170, s->ped_w174);
    if (s->ped_car154) p->car = s->ped_car154, p->door = s->ped_door;
    else if (s->anim_state == 6 || s->anim_state == 7 || s->anim_state == 9)
        for (int i = 0; i < g_nspr && !p->car; i++)
            for (int d = 0; g_spr[i].kind == K_CAR && g_spr[i].car && d < 4 && !p->car; d++)
                if (g_spr[i].car_door_user[d] == s->ped) p->car = g_spr[i].car, p->door = d;
    if (!p->car) return;
    float xy[2], h;
    if (!p2_car_place(p->car, xy, &h))
        p->car_pos[0] = xy[0], p->car_pos[1] = xy[1], p->car_pos[2] = s->ped_pos[2], p->car_heading = h, p->car_ok = 1;
    int8_t rx[4], ry[4];
    int n = p->door >= 0 ? cari_doors(car_model_of(p->car), rx, ry) : -1;
    if (p->door >= 0 && p->door < n) p->door_rx = rx[p->door], p->door_ry = ry[p->door], p->door_pt_ok = 1;
    for (int i = 0; i < n; i++) p->doors_rx[i] = rx[i], p->doors_ry[i] = ry[i];
    p->ndoors = n > 0 ? n : 0;
}

/* ---- the seated: one walk of the ped pool a world tick (peds2.md 5) ----
 * A ped in a car has ped+0x16C the car and no Char (+0x168 0), so no sprite. The driver is car+0x54; a passenger is a
 * pool ped with +0x16C the car that is not the driver (no passenger list was found in the car). seated_walk walks the
 * pool (P2_POOL_VA: its active list at +4, the next ped at ped+0x160, sub_00403890) once a world tick (TICK16 changes,
 * or the level), at most P2_MAX steps (a cut walk is said once), one checked read of ped+0x160..+0x26F a ped, and
 * keeps in g_seated every ped with +0x16C not 0: the ped, its car, its remap (the byte +0x244), sprite set (+0x26C)
 * and door byte (+0x24C). Nothing is written. */
typedef struct { uint32_t ped, car; int remap, set, door; } seated_rec_t;
static seated_rec_t g_seated[P2_MAX];
static int g_seated_n;
static void seated_walk(void) {
    static uint32_t last16 = 0xFFFFFFFFu;
    static int last_level = -2, said_cut;
    uint32_t t16 = TICK16(), pool = 0, ped = 0;
    if (t16 == last16 && g_level == last_level) return;
    last16 = t16, last_level = g_level, g_seated_n = 0;
    if (guest_read(P2_POOL_VA, &pool, 4) || !pool || guest_read(pool + 4, &ped, 4)) return;
    int steps = 0;
    for (; ped && steps < P2_MAX; steps++) {
        uint8_t b[0x270 - 0x160];                    /* ped+0x160 .. ped+0x26F */
        if (guest_read(ped + 0x160, b, sizeof b)) break;
#define SEAT_U32(off) ((uint32_t)b[(off) - 0x160] | (uint32_t)b[(off) - 0x15F] << 8 | (uint32_t)b[(off) - 0x15E] << 16 | \
                       (uint32_t)b[(off) - 0x15D] << 24)
        uint32_t car = SEAT_U32(0x16C);
        if (car) g_seated[g_seated_n++] = (seated_rec_t){ ped, car, b[0x244 - 0x160], (int)SEAT_U32(0x26C), b[0x24C - 0x160] };
        ped = SEAT_U32(0x160);
#undef SEAT_U32
    }
    if (ped && steps == P2_MAX && !said_cut++)
        fprintf(stderr, "[3d] peds: the seated walk of the ped pool was cut at %d steps (tick %u, said once)\n", P2_MAX, t16);
}
/* The passengers of car: seated_walk's peds (walked first if this world tick has not been) with +0x16C the car that
 * are not driver, in the pool's order, at most cap of them (more said once): out_ped the ped, out_door its door byte
 * +0x24C. Returns how many were written. Their remap and set are in g_seated. */
static int seated_of_car(uint32_t car, uint32_t driver, uint32_t out_ped[], int out_door[], int cap) {
    static int said_cap;
    int n = 0;
    seated_walk();
    if (!car || cap <= 0) return 0;
    for (int i = 0; i < g_seated_n; i++) {
        if (g_seated[i].car != car || g_seated[i].ped == driver) continue;
        if (n == cap) {
            if (!said_cap++) fprintf(stderr, "[3d] peds: a car %08X has more than %d passengers; the rest left out (said once)\n", car, cap);
            break;
        }
        out_ped[n] = g_seated[i].ped, out_door[n] = g_seated[i].door, n++;
    }
    return n;
}
/* seated_walk's record of ped, or NULL. */
static const seated_rec_t *seated_find(uint32_t ped) {
    for (int i = 0; ped && i < g_seated_n; i++) if (g_seated[i].ped == ped) return &g_seated[i];
    return NULL;
}
/* 1: ped has a sprite of its own this frame (the people loop's: one the game has not seated yet, or no longer). */
static int ped_has_sprite(uint32_t ped) {
    for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_PED && g_spr[i].ped == ped) return 1;
    return 0;
}

/* The people seated in the car of sprite i, for gta2_view3d_peds_seated (draw_sprites, right after the people): the
 * driver car+0x54 (car_doors_read) in the driver's seat, and seated_of_car's passengers in the seats
 * g3pc_passenger_seats gives them (each one's door byte +0x24C the preference, through the car's CARI list; the back
 * seats when the car's GTA III model has them, a turned model's front ones; at most 3, decision 5; past them
 * V3D_SEAT_PAST, else with no seat V3D_SEAT_NONE), in the car's terms (the renderer turns them by the pose's flip), lit
 * and faded as the car. A ped with a sprite this frame is the people loop's, not drawn twice. The driver's remap, set
 * and own car come from the seated walk, else from one checked read of driver+0x16C..+0x26F (a shared traffic driver,
 * +0x16C another car: keyed by this car, g3pc_seated_key; a failed read leaves it out). The seats and the driver read
 * are worked out only for a car drawn as a model; another car's people go to the renderer only to be counted (the car
 * not a model). Nothing is written. */
#define CREW_CAP 32
static void seated_draw(id<MTLRenderCommandEncoder> e, const v3d_sprite_t *s, int i, uint32_t me) {
    uint32_t ped[CREW_CAP];
    int door[CREW_CAP], pref[CREW_CAP], seat[CREW_CAP], got = 0;
    if (!s->car) return;
    int n = seated_of_car(s->car, s->car_driver, ped, door, CREW_CAP);
    if (!s->car_driver && !n) return;
    v3d_car_pose_t pose;
    int posed = gta2_view3d_cars_pose(s->car, &pose);
    if (posed) {
        int8_t rx[4], ry[4];
        int nd = s->key >= 0 && s->key < 256 ? cari_doors(s->key, rx, ry) : -1;
        for (int k = 0; k < n; k++) pref[k] = g3pc_seat_of_door(g3pc_door_map(nd > 0 ? nd : 0, rx, ry, door[k]));
        got = g3pc_passenger_seats(ped, pref, n, pose.flip ? pose.model->has_frontseat : pose.model->has_backseat, seat);
    }
    v3d_seated_t q;
    memset(&q, 0, sizeof q);
    q.car = s->car, q.key = s->car;
    memcpy(q.shade, g_shade0[i], sizeof q.shade), q.alpha = g_fade[i];
    if (s->car_driver && !ped_has_sprite(s->car_driver)) {
        const seated_rec_t *r = seated_find(s->car_driver);
        uint32_t own = 0;
        int ok = 1;
        q.ped = s->car_driver, q.seat = G3PC_SEAT_DRIVER, q.is_player = q.ped == me, q.remap = 255, q.set = 0, q.pref_door = 0;
        if (posed && r) own = r->car, q.remap = r->remap, q.set = r->set, q.pref_door = r->door;
        else if (posed) {
            uint8_t b[0x270 - 0x16C];                /* driver+0x16C .. +0x26F: +0x16C its car, +0x244, +0x24C, +0x26C */
            ok = !guest_read(q.ped + 0x16C, b, sizeof b);
            if (ok) {
                own = (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
                q.remap = b[0x244 - 0x16C], q.pref_door = b[0x24C - 0x16C];
                q.set = (int)((uint32_t)b[0x26C - 0x16C] | (uint32_t)b[0x26D - 0x16C] << 8 | (uint32_t)b[0x26E - 0x16C] << 16 |
                              (uint32_t)b[0x26F - 0x16C] << 24);
            }
        }
        q.key = g3pc_seated_key(q.ped, own, s->car);
        if (ok) gta2_view3d_peds_seated(e, &q);
    }
    for (int k = 0; k < n; k++) {
        if (ped_has_sprite(ped[k])) continue;
        const seated_rec_t *r = seated_find(ped[k]);
        q.ped = ped[k], q.key = g3pc_seated_key(ped[k], s->car, s->car), q.is_player = ped[k] == me;
        q.remap = r ? r->remap : 255, q.set = r ? r->set : 0, q.pref_door = door[k];
        q.seat = !posed ? V3D_SEAT_NONE : seat[k] >= 0 ? seat[k] : got == 3 ? V3D_SEAT_PAST : V3D_SEAT_NONE;
        gta2_view3d_peds_seated(e, &q);
    }
}

/* GTA2_3D_CHECK=peds: the ped read against how it moves (a diagnostic).
 * Every world tick (30 a second) each drawn ped's speed over the ground since
 * its last tick goes into its state's histogram; every second, a line per
 * drawn ped (its fields, a few more of the ped's, its mean speed over the
 * second and the states it was in); every 10 s the histograms; each car
 * driver's (car model, remap, +0x238, +0x240, set) once. */
/* GTA2_3D_CHECK holds w as a whole comma-separated word ("peds" is not in "peds2"). */
static int check_word(const char *w) {
    const char *e = getenv("GTA2_3D_CHECK");
    size_t n = strlen(w);
    for (const char *p = e; p && *p; p = strchr(p, ',') ? strchr(p, ',') + 1 : NULL)
        if (!strncmp(p, w, n) && (p[n] == ',' || !p[n])) return 1;
    return 0;
}
int gta2_view3d_check_word(const char *w) { return check_word(w); }   /* gta2_view3d.h: for the cars' and others' checks */
static int peds_check_on(void) {
    static int on = -1;
    if (on < 0) on = check_word("peds");
    return on;
}
#define PT_N 256
#define PT_STATES 23                                 /* 0..21, 22 any other */
#define PT_BUCKETS 41                                /* 0.25 blocks/s each, the last 10 and over */
typedef struct { uint32_t ped, tick; float pos[3]; double path; uint32_t ticks, states; float v; } ped_track_t;
static ped_track_t g_pt[PT_N];
static uint32_t g_pt_hist[PT_STATES][PT_BUCKETS];
static int car_model_of(uint32_t car) {
    uint8_t m;
    return car && !guest_read(car + 0x84, &m, 1) ? (int)m : -1;
}
static ped_track_t *ped_track(uint32_t ped) {
    ped_track_t *old = &g_pt[0];
    for (int i = 0; i < PT_N; i++) {
        if (g_pt[i].ped == ped) return &g_pt[i];
        if (g_pt[i].tick < old->tick) old = &g_pt[i];
    }
    memset(old, 0, sizeof *old), old->ped = ped;
    return old;
}
static void ped_hist_say(uint32_t tick) {
    fprintf(stderr, "[3d] peds check: hist (tick %u): state, ticks seen, speed blocks/s p10 p50 p90 max-bucket, share under 0.25\n", tick);
    for (int s = 0; s < PT_STATES; s++) {
        uint64_t n = 0, c = 0;
        for (int b = 0; b < PT_BUCKETS; b++) n += g_pt_hist[s][b];
        if (!n) continue;
        float p[3] = { -1, -1, -1 }, q[3] = { 0.1f, 0.5f, 0.9f };
        int top = 0;
        for (int b = 0; b < PT_BUCKETS; b++) {
            c += g_pt_hist[s][b];
            if (g_pt_hist[s][b]) top = b;
            for (int k = 0; k < 3; k++) if (p[k] < 0 && (double)c >= q[k] * (double)n) p[k] = (float)b * 0.25f + 0.125f;
        }
        fprintf(stderr, "[3d] peds check: hist: st %d n %llu p10 %.2f p50 %.2f p90 %.2f max %.2f still %.0f%%\n", s == 22 ? -1 : s,
                (unsigned long long)n, p[0], p[1], p[2], (float)top * 0.25f, 100.0 * g_pt_hist[s][0] / (double)n);
    }
}
static void ped_driver_note(uint32_t car) {
    static uint32_t said[1024];
    static int nsaid;
    uint32_t drv = 0, d[12];
    if (guest_read(car + 0x54, &drv, 4) || !drv || guest_read(drv + 0x238, d, sizeof d)) return;   /* +0x238 .. +0x267 */
    uint8_t set = 0;
    uint32_t gang = 0;
    guest_read(drv + 0x26C, &set, 1), guest_read(drv + 0x17C, &gang, 4);
    int model = car_model_of(car);
    uint32_t key = (uint32_t)(model & 0xFF) | (d[3] & 0xFF) << 8 | (d[2] & 0x3F) << 16 | (d[0] & 0x7) << 22 | (uint32_t)(set & 0x3) << 25 |
                   (gang != 0) << 27;
    for (int i = 0; i < nsaid; i++) if (said[i] == key) return;
    if (nsaid == 1024) return;
    said[nsaid++] = key;
    fprintf(stderr, "[3d] peds check: driver: car model %d driver %08X remap %u w238 %d w240 %d set %u gang %08X\n", model, drv, d[3] & 0xFF,
            (int)d[0], (int)d[2], set, gang);
}
/* The facing (the people's yaw offset, gta2_view3d_peds.m's V3D_PED_YAW): for a walking or running ped that moved
 * in a tick, the angle from its heading ([ped+0x168]+0x40) to the way it moved, as a circular mean; and its
 * sprite's own angle (+0x00, as --fps blends it) against that heading. Said every 10 s with the histograms. */
static double g_face_c, g_face_s, g_sa_abs;
static uint64_t g_face_n, g_face_in30, g_sa_n, g_sa_same;
static void ped_facing_note(const v3d_sprite_t *s, float dx, float dy) {
    if (!s->ped_head_ok) return;
    float d = hypotf(dx, dy);
    if (d > 0.005f && (s->anim_state == 0 || s->anim_state == 1)) {
        float fx = sinf(s->ped_heading), fy = -cosf(s->ped_heading);
        float a = atan2f(fx * dy - fy * dx, fx * dx + fy * dy);    /* from the heading to the motion */
        g_face_c += cos(a), g_face_s += sin(a), g_face_n++;
        g_face_in30 += fabsf(a) < 30.0f * 3.14159265f / 180.0f;
    }
    float b = remainderf(s->heading - s->ped_heading, 2.0f * 3.14159265f);
    g_sa_abs += fabsf(b), g_sa_n++, g_sa_same += fabsf(b) < 0.01f;
}
static void ped_facing_say(void) {
    if (!g_face_n && !g_sa_n) return;
    fprintf(stderr, "[3d] peds check: facing: %llu moves of walkers and runners: the motion is %.1f deg from the heading "
            "(circular mean; %.0f%% within 30 deg); the sprite's angle against the heading: mean %.2f deg, the same in %.0f%% "
            "of %llu draws\n", (unsigned long long)g_face_n, atan2(g_face_s, g_face_c) * 180.0 / 3.14159265,
            g_face_n ? 100.0 * g_face_in30 / g_face_n : 0.0, g_sa_n ? g_sa_abs / g_sa_n * 180.0 / 3.14159265 : 0.0,
            g_sa_n ? 100.0 * g_sa_same / g_sa_n : 0.0, (unsigned long long)g_sa_n);
}
static void ped_log(void) {
    if (!peds_check_on()) return;
    static uint32_t last16 = 0xFFFFFFFFu, tick, log_tick, hist_tick;
    uint32_t t16 = TICK16();
    if (last16 != 0xFFFFFFFFu) tick += (uint16_t)(t16 - last16);
    last16 = t16;
    uint32_t player = player_of(), me = 0;
    if (player) guest_read(player + 0x2C4, &me, 4);
    int say = tick - log_tick >= 30;
    for (int i = 0; i < g_nspr; i++) {
        const v3d_sprite_t *s = &g_spr[i];
        if (s->kind == K_CAR && s->car) ped_driver_note(s->car);
        if (s->kind != K_PED || !s->ped) continue;
        ped_track_t *e = ped_track(s->ped);
        int st = s->anim_state >= 0 && s->anim_state < 22 ? s->anim_state : 22;
        if (e->tick != tick) {                       /* the ped's first draw in this tick */
            uint32_t dt = tick - e->tick;
            if (e->tick && dt <= 2) {
                float d = hypotf(s->ped_pos[0] - e->pos[0], s->ped_pos[1] - e->pos[1]);
                e->v = d * 30.0f / (float)dt, e->path += d, e->ticks += dt;
                ped_facing_note(s, s->ped_pos[0] - e->pos[0], s->ped_pos[1] - e->pos[1]);
                int b = (int)(e->v / 0.25f);
                g_pt_hist[st][b < PT_BUCKETS ? b : PT_BUCKETS - 1]++;
            } else e->path = 0, e->ticks = 0, e->states = 0, e->v = -1;
            e->tick = tick, memcpy(e->pos, s->ped_pos, sizeof e->pos);
            e->states |= 1u << st;
        }
        if (!say) continue;
        uint32_t o[0x18] = { 0 }, p[0x25] = { 0 }, car = 0, tgt = 0;   /* owner +0x00..+0x5F, ped +0x200..+0x293 */
        uint16_t fr = 0xFFFF;
        guest_read(s->owner, o, sizeof o);
        uint32_t ospr = 0;
        if (!guest_read(s->owner + 0x80, &ospr, 4) && ospr) guest_read(ospr + 0x22, &fr, 2);
        uint32_t of[2] = { 0 };
        guest_read(s->owner + 0x68, of, sizeof of);  /* +0x68 the frame in the cycle */
        guest_read(s->ped + 0x200, p, sizeof p);
        guest_read(s->ped + 0x16C, &car, 4), guest_read(s->ped + 0x170, &tgt, 4);
        uint32_t gang = 0;                           /* +0x17C: the gang (0x0043DCEA, 0x004407D3), its remap at +0x101 */
        uint8_t grm = 0xFF;
        if (!guest_read(s->ped + 0x17C, &gang, 4) && gang) guest_read(gang + 0x101, &grm, 1);
        const uint8_t *pb = (const uint8_t *)p;
        fprintf(stderr, "[3d] peds check: tick %u wt %u ped %08X%s st %d sub %d f %u fr %d rel %d set %d remap %d flags %08X w20A %d w238 %d b23C %u "
                        "w240 %d w248 %d w24C %d w270 %d b225 %u %u %u %u gang %08X grm %d car %d tgt %d pos %.2f %.2f %.2f v %.2f mean %.2f states %06X\n",
                tick, t16, s->ped, s->ped == me ? " (player)" : "", s->anim_state, (int)o[4], of[0], fr == 0xFFFF ? -1 : fr,
                fr == 0xFFFF || s->ped_set < 0 ? -1 : (int)fr - 0x9E * s->ped_set, s->ped_set, s->remap, p[0x1C / 4],
                (int)(int16_t)(pb[0x0A] | pb[0x0B] << 8), (int)p[0x38 / 4], pb[0x3C], (int)p[0x40 / 4], (int)p[0x48 / 4], (int)p[0x4C / 4],
                (int)p[0x70 / 4], pb[0x25], pb[0x26], pb[0x27], pb[0x28], gang, gang ? grm : -1, car_model_of(car), car_model_of(tgt),
                s->ped_pos[0], s->ped_pos[1], s->ped_pos[2], e->v, e->ticks ? e->path * 30.0 / e->ticks : -1.0, e->states);
        e->path = 0, e->ticks = 0, e->states = 1u << st;
    }
    if (say) log_tick = tick;
    if (tick - hist_tick >= 300) {
        hist_tick = tick, ped_hist_say(tick), ped_facing_say();
        /* the gangs: 10 records of 0x144 bytes at [0x5EB898] (sub_0045D0AC..0x0045D0DA: new 0xCA8, sub_0045AE60
         * builds 10 x 0x144), a ped's +0x17C points at one, its remap the byte at +0x101; said when they change */
        static uint32_t said_hash;
        uint32_t arr = 0, h = 2166136261u;
        uint8_t g[10][0x110];
        if (!guest_read(0x005EB898u, &arr, 4) && arr) {
            int ok = 1;
            for (int i = 0; i < 10 && ok; i++) ok = !guest_read(arr + 0x144u * (uint32_t)i, g[i], sizeof g[i]);
            for (int i = 0; ok && i < 10; i++) for (int k = 0; k < 0x110; k++) h = (h ^ g[i][k]) * 16777619u;
            if (ok && h != said_hash) {
                said_hash = h;
                for (int i = 0; i < 10; i++) {
                    char name[17];
                    int n = 0;
                    for (; n < 16 && g[i][n] >= 0x20 && g[i][n] < 0x7F; n++) name[n] = (char)g[i][n];
                    name[n] = 0;
                    fprintf(stderr, "[3d] peds check: gang %d at %08X: name \"%s\" remap %u\n", i, arr + 0x144u * (uint32_t)i, name, g[i][0x101]);
                }
            }
        }
    }
}

/* GTA2_3D_CHECK=peds2: what every ped near the player does, each world tick (people stage 2's trace, a
 * diagnostic; .superpowers/sdd/peds2-research/peds2.md). Read-only, checked reads, fixed static tables.
 *  - The ped pool [0x5E5BBC]: its active list at +4, the next ped at ped+0x160 (sub_00403890; peds2.md 1.3),
 *    walked once a world tick, at most 1024 steps (a cut walk is said).
 *  - A ped line for each ped within 10 blocks of the player (at most 64 a tick) that is the player, or in an anim
 *    state outside {0, 1, 2}, or has ped+0x154 or the flag 0x8000000, or changed since its last line (any field
 *    but f, tk and rel). Char = [ped+0x168] (st f tk per ev sub: Char+0x6C, the bytes +0x68 +0x70 +0x71 (the ticks a
 *    frame lasts, compared with +0x70 at 0x00499061), +0x0C, +0x10; peds2.md 1.1);
 *    pst ped+0x278/+0x27C, car154 +0x154, door the byte +0x24C, car16C +0x16C, flags +0x21C, hp the word +0x216,
 *    w238 +0x238, w240 +0x240; wpn [w+0x1C] of the weapon GetCurrentWeapon (sub_00434D70) would give, read
 *    without calling it: w238 2: the player's ([ped+0x15C]: index the word +0x788, -1 none, the array +0x718,
 *    sub_004A4870); else in a car: "car" (the car's own weapon, a pool lookup not repeated here); else flag
 *    0x2000 ? +0x174 : flag 0x200 ? none : +0x170 (0x00434E31..0x00434E4A). -1 none. rel: the ped's place
 *    (+0x1AC.., Q14) in the frame of the car [ped+0x154] (else +0x16C), blocks, x right, y forward; the car's
 *    place and heading from its sprite [car+0x50] as place_of_sprite reads them (+0x14 Q14, the word +0x00
 *    through v3d_heading_of_ang16: 0 north, clockwise, forward (sin h, -cos h) with y south).
 *  - A car line for each car of a ped line: its doors car+0x0C+16i (+0 the open frame 0..4, +4 the state,
 *    +8 the ped using it; peds2.md 1.3), the driver car+0x54, the passengers (pool peds with +0x16C the car,
 *    not the driver), and its place and heading.
 *  - A who line once per (remap, set, w238, w240, hp, wpn, car model) for the pool peds within 20 blocks.
 *  - The player's weapon, wanted points (the word ped+0x20A) and the police level [[0x66B7A0]+0x65C], each on a
 *    change; once a level, the drawn peds whose [spr+8] was their [ped+0x168].
 *  - Every 5 s of the wall clock while the world runs, an "at HH:MM:SS" line: the local time and the player's
 *    state (a live session's log, lined up with what the owner did). */
typedef struct {
    uint32_t ped, chr, car154, car16C, flags, w238, w240, pst[2], p15C, w170, w174, set;
    int32_t pos[3];
    int hp, remap, door, wanted;
} p2_ped_t;
static p2_ped_t g_p2[P2_MAX];
static int g_p2_n;
static struct { uint32_t ped, sig; } g_p2_last[2048];   /* the ped's last line's fields, hashed */
static uint64_t g_p2_who[4096];                          /* who keys said (0 empty) */
static int g_p2_who_n;
static int peds2_on(void) {
    static int on = -1;
    if (on < 0) on = check_word("peds2");
    return on;
}
static void p2_wpn_str(int t, char *b, size_t n) {
    if (t == -2) snprintf(b, n, "car");
    else if (t == -3) snprintf(b, n, "bad");
    else snprintf(b, n, "%d", t);
}
static uint32_t g_p2_pl_car, g_p2_pl_car_t;          /* the player's last car (+0x16C or +0x154) and when */
/* The car one of whose doors ped uses (car+0x14+16i), among the cars of this tick's pool peds (+0x154, +0x16C) and
 * the player's last car. */
static uint32_t p2_door_car(uint32_t ped) {
    for (int i = 0; i <= g_p2_n; i++)
        for (int k = 0; k < 2; k++) {
            uint32_t car = i == g_p2_n ? (k ? 0 : g_p2_pl_car) : k ? g_p2[i].car16C : g_p2[i].car154;
            if (p2_door_of(car, ped) >= 0) return car;
        }
    return 0;
}
static void peds2_log(void) {
    if (!peds2_on()) return;
    static uint32_t last16 = 0xFFFFFFFFu;
    static int said_on, said_cut, said_over, said_who_full, lvl = -2, lvl_said;
    static uint32_t lvl_ticks, lvl_same, lvl_differ;
    static int pw_idx = -9, pw_type = -9;
    uint32_t t16 = TICK16();
    if (t16 == last16) return;                       /* once a world tick */
    last16 = t16;
    if (!said_on)
        said_on = 1, fprintf(stderr, "[3d] peds2: on: a ped line each tick for the peds within 10 blocks of the player that are the player, "
                                     "in an anim state outside 0..2, at a car (+0x154, flag 0x8000000) or changed; car, who and weapon lines\n");
    /* the drawn peds: is the sprite's owner [spr+8] the ped's Char [ped+0x168]? Said once a level. */
    if (g_level != lvl) {
        if (lvl != -2 && !lvl_said && lvl_same + lvl_differ)
            fprintf(stderr, "[3d] peds2: level %d: drawn peds with [spr+8] == [ped+0x168] %u, not %u (over %u ticks)\n", lvl, lvl_same,
                    lvl_differ, lvl_ticks);
        lvl = g_level, lvl_said = 0, lvl_ticks = lvl_same = lvl_differ = 0;
    }
    lvl_ticks++;
    for (int i = 0; i < g_nspr; i++) {
        const v3d_sprite_t *s = &g_spr[i];
        uint32_t c = 0;
        if (s->kind != K_PED || !s->ped || guest_read(s->ped + 0x168, &c, 4)) continue;
        if (c == s->owner) lvl_same++; else lvl_differ++;
    }
    if (!lvl_said && lvl_ticks >= 1800) {
        lvl_said = 1;
        fprintf(stderr, "[3d] peds2: level %d: drawn peds with [spr+8] == [ped+0x168] %u, not %u (over %u ticks)\n", lvl, lvl_same,
                lvl_differ, lvl_ticks);
    }
    /* the pool */
    uint32_t pool = 0, ped = 0;
    g_p2_n = 0;
    if (guest_read(P2_POOL_VA, &pool, 4) || !pool || guest_read(pool + 4, &ped, 4)) return;
    int steps = 0;
    for (; ped && steps < P2_MAX; steps++) {
        uint8_t b[0x280 - 0x150];                    /* ped+0x150 .. ped+0x27F */
        if (guest_read(ped + 0x150, b, sizeof b)) break;
#define P2_U32(off) ((uint32_t)b[(off) - 0x150] | (uint32_t)b[(off) - 0x14F] << 8 | (uint32_t)b[(off) - 0x14E] << 16 | \
                     (uint32_t)b[(off) - 0x14D] << 24)
        p2_ped_t *p = &g_p2[g_p2_n++];
        p->ped = ped, p->car154 = P2_U32(0x154), p->p15C = P2_U32(0x15C), p->chr = P2_U32(0x168), p->car16C = P2_U32(0x16C);
        p->w170 = P2_U32(0x170), p->w174 = P2_U32(0x174);
        for (int k = 0; k < 3; k++) p->pos[k] = (int32_t)P2_U32(0x1AC + 4 * k);
        p->hp = (int16_t)(b[0x216 - 0x150] | b[0x217 - 0x150] << 8), p->flags = P2_U32(0x21C);
        p->wanted = (int16_t)(b[0x20A - 0x150] | b[0x20B - 0x150] << 8);
        p->w238 = P2_U32(0x238), p->w240 = P2_U32(0x240), p->remap = b[0x244 - 0x150], p->door = b[0x24C - 0x150];
        p->set = P2_U32(0x26C), p->pst[0] = P2_U32(0x278), p->pst[1] = P2_U32(0x27C);
        ped = P2_U32(0x160);
#undef P2_U32
    }
    if (ped && steps == P2_MAX && !said_cut++) fprintf(stderr, "[3d] peds2: the pool walk was cut at %d steps (tick %u)\n", P2_MAX, t16);
    /* the player */
    uint32_t player = player_of(), me = 0;
    if (!player || guest_read(player + 0x2C4, &me, 4) || !me) return;
    const p2_ped_t *pl = NULL;
    for (int i = 0; i < g_p2_n && !pl; i++) if (g_p2[i].ped == me) pl = &g_p2[i];
    if (!pl) return;
    float px = (float)pl->pos[0] / 16384.0f, py = (float)pl->pos[1] / 16384.0f;
    if (pl->car16C || pl->car154) g_p2_pl_car = pl->car16C ? pl->car16C : pl->car154, g_p2_pl_car_t = t16;
    {
        int16_t idx = -1;
        uint32_t w = 0;
        if (pl->p15C && !guest_read(pl->p15C + 0x788, &idx, 2)) {
            int t = idx == -1 ? -1 : guest_read(pl->p15C + 0x718 + 4 * (uint32_t)(int32_t)idx, &w, 4) ? -3 : p2_type_of(w);
            if (idx != pw_idx || t != pw_type)
                pw_idx = idx, pw_type = t, fprintf(stderr, "[3d] peds2: tick %u player weapon idx %d type %d\n", t16, idx, t);
        }
    }
    {                                                /* the player's wanted points, the word ped+0x20A (stage 1's w20A: 600 a star) */
        static int said_w = -99999;
        if (pl->wanted != said_w) said_w = pl->wanted, fprintf(stderr, "[3d] peds2: tick %u player wanted %d\n", t16, pl->wanted);
    }
    {                                                /* the police level the dispatch reads, [[0x66B7A0]+0x65C] (0x004AA81F..0x004AA828) */
        static int said_lvl = -9;
        uint32_t pm = 0;
        int32_t v = 0;
        if (!guest_read(0x0066B7A0u, &pm, 4) && pm && !guest_read(pm + 0x65C, &v, 4) && v != said_lvl)
            said_lvl = v, fprintf(stderr, "[3d] peds2: tick %u police level %d\n", t16, v);
    }
    {   /* every 5 s of the wall clock while the world runs: the local time and the player, to line a live session's
         * log up with what the owner did (trace.sh live) */
        static time_t t0, next;
        time_t now = time(NULL);
        if (!t0) t0 = now;
        if (now >= next) {
            struct tm lt;
            uint32_t c[0x70 / 4];
            int have_c = pl->chr && !guest_read(pl->chr, c, sizeof c);
            uint32_t car = pl->car16C ? pl->car16C : pl->car154;
            next = now + 5;
            localtime_r(&now, &lt);
            fprintf(stderr, "[3d] peds2: at %02d:%02d:%02d (+%lds) tick %u player st %d f %d hp %d pst %d/%d car %08X model %d door %d "
                            "wpn %d wanted %d flags %08X pos %.2f %.2f %.2f\n",
                    lt.tm_hour, lt.tm_min, lt.tm_sec, (long)(now - t0), t16, have_c ? (int)c[0x6C / 4] : -1,
                    have_c ? ((const uint8_t *)c)[0x68] : -1, pl->hp, (int)pl->pst[0], (int)pl->pst[1], car, car_model_of(car), pl->door,
                    pw_type, pl->wanted, pl->flags, px, py, (float)pl->pos[2] / 16384.0f);
        }
    }
    uint32_t cars[64];
    int ncars = 0, nlines = 0, over = 0;
    for (int i = 0; i < g_p2_n; i++) {
        const p2_ped_t *p = &g_p2[i];
        float wp[2] = { (float)p->pos[0] / 16384.0f, (float)p->pos[1] / 16384.0f }, wh;
        if (p->car16C && p->ped != me) p2_car_place(p->car16C, wp, &wh);   /* a seated ped's own +0x1AC is not kept up: its car's */
        float dx = wp[0] - px, dy = wp[1] - py, d = hypotf(dx, dy);
        if (d > 20.0f) continue;
        int wpn = p2_weapon(p->w238, p->p15C, p->car16C != 0, p->flags, p->w170, p->w174);
        char ws[8];
        p2_wpn_str(wpn, ws, sizeof ws);
        uint32_t car = p->car154 ? p->car154 : p->car16C, doorcar = 0;
        if (!car && (p->flags & 0x8000000u)) car = doorcar = p2_door_car(p->ped);   /* a door's user with no +0x154 (a cop's jack) */
        int model = car_model_of(p->car16C);
        /* who: once per key */
        uint64_t key = 1ull | (uint64_t)(p->remap & 0xFF) << 1 | (uint64_t)(p->set & 0x3) << 9 | (uint64_t)(p->w238 & 0xFF) << 11 |
                       (uint64_t)(p->w240 & 0xFF) << 19 | (uint64_t)(p->hp & 0xFFFF) << 27 | (uint64_t)(wpn & 0xFF) << 43 |
                       (uint64_t)(model & 0xFF) << 51;
        uint32_t h = (uint32_t)((key * 0x9E3779B97F4A7C15ull) >> 52);
        while (g_p2_who[h] && g_p2_who[h] != key) h = (h + 1) & 4095;
        if (!g_p2_who[h]) {
            if (g_p2_who_n < 3072) {
                g_p2_who[h] = key, g_p2_who_n++;
                fprintf(stderr, "[3d] peds2: who ped %08X remap %d set %u w238 %d w240 %d hp %d wpn %s car model %d\n", p->ped, p->remap,
                        p->set, (int)p->w238, (int)p->w240, p->hp, ws, model);
            } else if (!said_who_full++) fprintf(stderr, "[3d] peds2: the who table is full (3072 keys); no more who lines\n");
        }
        if (d > 10.0f) continue;
        /* the Char */
        uint32_t c[0x74 / 4];
        int have_c = p->chr && !guest_read(p->chr, c, sizeof c);
        const uint8_t *cb = (const uint8_t *)c;      /* +0x68, +0x70, +0x71 are bytes (sub_00497DF0: MEM8 reads only) */
        int st = have_c ? (int)c[0x6C / 4] : -1, f = have_c ? cb[0x68] : -1, tk = have_c ? cb[0x70] : -1, per = have_c ? cb[0x71] : -1;
        int ev = have_c ? (int)c[0x0C / 4] : -1, sub = have_c ? (int)c[0x10 / 4] : -1;
        uint32_t sig = 2166136261u, fl[] = { p->chr, (uint32_t)st, (uint32_t)ev, (uint32_t)sub, p->pst[0], p->pst[1], p->car154,
                                             (uint32_t)p->door, p->car16C, p->flags, (uint32_t)p->hp, p->w238, p->w240, (uint32_t)wpn };
        for (size_t k = 0; k < sizeof fl / sizeof fl[0]; k++) sig = (sig ^ fl[k]) * 16777619u;
        uint32_t hs = (p->ped >> 2) * 2654435761u >> 21, probes = 0;
        while (g_p2_last[hs].ped && g_p2_last[hs].ped != p->ped && probes++ < 2048) hs = (hs + 1) & 2047;
        int changed = g_p2_last[hs].ped != p->ped || g_p2_last[hs].sig != sig;
        int want = p->ped == me || (have_c && (st < 0 || st > 2)) || p->car154 || (p->flags & 0x8000000u) || changed;
        if (!want) continue;
        if (nlines == 64) { over++; continue; }
        nlines++;
        if (probes <= 2048) g_p2_last[hs].ped = p->ped, g_p2_last[hs].sig = sig;
        char rel[40] = "- -";
        float cp[2], ch;
        if (car && !p2_car_place(car, cp, &ch)) {
            float rx = (float)p->pos[0] / 16384.0f - cp[0], ry = (float)p->pos[1] / 16384.0f - cp[1];
            snprintf(rel, sizeof rel, "%.3f %.3f", rx * cosf(ch) + ry * sinf(ch), rx * sinf(ch) - ry * cosf(ch));
        }
        char dc[24] = "";
        if (doorcar) snprintf(dc, sizeof dc, " doorcar %08X", doorcar);
        fprintf(stderr, "[3d] peds2: tick %u ped %08X%s char %08X st %d f %d tk %d per %d ev %d sub %d pst %d/%d car154 %08X door %d car16C %08X "
                        "flags %08X hp %d w238 %d w240 %d wpn %s rel %s%s\n",
                t16, p->ped, p->ped == me ? " player" : "", p->chr, st, f, tk, per, ev, sub, (int)p->pst[0], (int)p->pst[1], p->car154, p->door,
                p->car16C, p->flags, p->hp, (int)p->w238, (int)p->w240, ws, rel, dc);
        for (int k = 0; car && k <= ncars; k++) {
            if (k == ncars) { if (ncars < 64) cars[ncars++] = car; break; }
            if (cars[k] == car) break;
        }
    }
    if (g_p2_pl_car && (uint16_t)(t16 - g_p2_pl_car_t) <= 150) {   /* the player's car a while after leaving it: its doors */
        int k = 0;
        while (k < ncars && cars[k] != g_p2_pl_car) k++;
        if (k == ncars && ncars < 64) cars[ncars++] = g_p2_pl_car;
    }
    if (over && !said_over++) fprintf(stderr, "[3d] peds2: tick %u: %d ped lines over the 64 a tick left out (said once)\n", t16, over);
    for (int k = 0; k < ncars; k++) {
        uint8_t d[0x58 - 0x0C];                      /* car+0x0C .. +0x57 */
        if (guest_read(cars[k] + 0x0C, d, sizeof d)) continue;
#define P2_C32(off) ((uint32_t)d[(off) - 0x0C] | (uint32_t)d[(off) - 0x0B] << 8 | (uint32_t)d[(off) - 0x0A] << 16 | \
                     (uint32_t)d[(off) - 0x09] << 24)
        uint32_t drv = P2_C32(0x54);
        char line[1024];                             /* every append below is bounded: at most ~920 bytes */
        int n = snprintf(line, sizeof line, "[3d] peds2: tick %u car %08X model %d doors", t16, cars[k], car_model_of(cars[k]));
        for (uint32_t i = 0; i < 4; i++)
            n += snprintf(line + n, sizeof line - (size_t)n, " %u/%u/%08X", d[16 * i], P2_C32(0x10 + 16 * i), P2_C32(0x14 + 16 * i));
#undef P2_C32
        int np = 0;
        for (int i = 0; i < g_p2_n; i++) np += g_p2[i].car16C == cars[k] && g_p2[i].ped != drv;
        n += snprintf(line + n, sizeof line - (size_t)n, " drv %08X pass %d", drv, np);
        for (int i = 0; i < g_p2_n && n < (int)sizeof line - 300; i++)
            if (g_p2[i].car16C == cars[k] && g_p2[i].ped != drv) n += snprintf(line + n, sizeof line - (size_t)n, " %08X", g_p2[i].ped);
        int in_pool = 0;
        for (int i = 0; i < g_p2_n && !in_pool; i++)
            if (g_p2[i].ped == drv) {                /* the driver's own fields (a shared driver has another +0x16C) */
                in_pool = 1;
                n += snprintf(line + n, sizeof line - (size_t)n, " drvinfo c16C %08X char %08X remap %d w238 %d w240 %d hp %d",
                              g_p2[i].car16C, g_p2[i].chr, g_p2[i].remap, (int)g_p2[i].w238, (int)g_p2[i].w240, g_p2[i].hp);
            }
        uint32_t dw[3] = { 0 };                      /* a driver not in the pool's active list: its +0x238 .. +0x243 */
        if (drv && !in_pool && !guest_read(drv + 0x238, dw, sizeof dw))
            n += snprintf(line + n, sizeof line - (size_t)n, " drvout w238 %d w240 %d", (int)dw[0], (int)dw[2]);
        float cp[2], ch;
        if (!p2_car_place(cars[k], cp, &ch)) snprintf(line + n, sizeof line - (size_t)n, " at %.3f %.3f h %.1f", cp[0], cp[1], ch * 180.0f / 3.14159265f);
        fprintf(stderr, "%s\n", line);
    }
}

/* ---- GTA2_3D_CHECK=cardetail: the light and dent bits, traced (GTA3 car details, Task 1; a diagnostic) ----
 * .superpowers/sdd/cardetail-research/cardetail.md. Off unless GTA2_3D_CHECK holds the word "cardetail". Every read
 * is checked (guest_read); nothing is written; static tables only.
 *  - Once a world tick (TICK16 changes), for each car drawn this frame (a type 2 sprite's owner, g_spr) within
 *    CD_RANGE blocks of the camera's look point (g_cam.look, x and y), one line: the delta mask car+8 (what the 2D
 *    draws over the car, gta2_hd.c's gta2_hd_composite), the intent byte car+0xA4, the engine state car+0x9C, the
 *    model (the byte car+0x84), its CARI flags rec+0x0C/+0x0D (rec = [[style+0x5C] + model*4], taken when its first
 *    byte names the model back), the car's absolute sprite index and its delta count, and its damage word car+0x74,
 *    driver car+0x54, place and heading (g_spr).
 *  - The absolute sprite index: [[style+0x14]+0], the car group's first index (sub_004BF2A0, type 2: 0x004BF2B3), plus
 *    the car sprite's number in its group, the word [[car+0x50]+0x22]; the index the deltas' table [style+0x54] and
 *    SPRX [style+0x20] are indexed by (gta2_hd.c comp_map; the composite's entry+4 under GTA2_HD_TRACE).
 *  - Once per model and style, from the style's own delta runs (style+0x54: per sprite a count at +2 and from +4 per
 *    delta a pointer and a size; runs of a u16 offset, a u8 length and that many pixels, pitch 256, walked as
 *    comp_map walks the unmirrored applier): each of the deltas CD_DELTAS' pixel centroid (image x, y; y down from the
 *    image's top) and pixel count, with the sprite's size (SPRX: +4 w, +5 h) and CARI's base sprite rec+1. */
#define CD_RANGE 12.0f
static const int CD_DELTAS[] = { 5, 6, 15, 16, 17, 18 };
static int cardetail_on(void) {
    static int on = -1;
    if (on < 0) on = check_word("cardetail");
    return on;
}
/* model's CARI record, or 0 (none, or not naming the model back) */
static uint32_t cd_cari(uint32_t style, int model) {
    uint32_t tab = 0, rec = 0;
    uint8_t m = 0;
    if (!style || model < 0 || model > 255 || guest_read(style + 0x5C, &tab, 4) || !tab ||
        guest_read(tab + (uint32_t)model * 4, &rec, 4) || !rec || guest_read(rec, &m, 1) || m != model)
        return 0;
    return rec;
}
/* The deltas of absolute sprite abs: its record in [style+0x54] and its delta count; -1 not readable */
static int cd_deltas(uint32_t style, uint32_t abs, uint32_t *rec_out) {
    uint32_t tab = 0, rec = 0;
    uint16_t n = 0;
    uint8_t cnt = 0;
    if (!style || guest_read(style + 0x54, &tab, 4) || !tab || guest_read(tab, &n, 2) || abs >= n ||
        guest_read(tab + 4 + abs * 4, &rec, 4) || !rec || guest_read(rec + 2, &cnt, 1))
        return -1;
    *rec_out = rec;
    return cnt;
}
/* Once per model and style: the centroids of CD_DELTAS in the model's sprite abs */
static void cd_model_note(uint32_t style, int model, uint32_t abs, uint32_t cari) {
    static uint8_t said[256];
    static uint32_t key_style;
    if (style != key_style) memset(said, 0, sizeof said), key_style = style;
    if (model < 0 || model > 255 || said[model]) return;
    said[model] = 1;
    uint32_t sprx = 0, drec = 0;
    uint8_t wh[2] = { 0, 0 }, base = 0;
    if (!guest_read(style + 0x20, &sprx, 4) && sprx) guest_read(sprx + 8 * abs + 4, wh, 2);
    if (cari) guest_read(cari + 1, &base, 1);
    int cnt = cd_deltas(style, abs, &drec);
    char line[768];
    int n = snprintf(line, sizeof line, "[3d] cardetail: model %d sprite %u %ux%u cari base %d deltas %d:", model, abs, wh[0], wh[1],
                     cari ? base : -1, cnt);
    for (size_t k = 0; k < sizeof CD_DELTAS / sizeof CD_DELTAS[0]; k++) {
        int d = CD_DELTAS[k];
        uint32_t data = 0, at = 0, px = 0;
        uint16_t size = 0;
        uint64_t sx = 0, sy = 0;
        const char *why = NULL;
        if (cnt < 0) why = "unread";
        else if (d >= cnt) why = "none";
        else if (guest_read(drec + 4 + (uint32_t)d * 8, &data, 4) || guest_read(drec + 4 + (uint32_t)d * 8 + 4, &size, 2) || !data || !size)
            why = "unread";
        int32_t cur = 0;
        while (!why && at < size) {
            uint8_t hd[3];
            if (size - at < 3 || guest_read(data + at, hd, 3)) { why = "bad"; break; }
            uint32_t off = (uint32_t)hd[0] | (uint32_t)hd[1] << 8, len = hd[2];
            at += 3;
            if (size - at < len) { why = "bad"; break; }
            cur += (int32_t)off;
            for (uint32_t i = 0; i < len; i++, cur++) sx += (uint32_t)(cur & 255), sy += (uint32_t)(cur >> 8), px++;
            at += len;
        }
        if (why) n += snprintf(line + n, sizeof line - (size_t)n, " d%d %s", d, why);
        else if (!px) n += snprintf(line + n, sizeof line - (size_t)n, " d%d empty", d);
        else n += snprintf(line + n, sizeof line - (size_t)n, " d%d %.1f,%.1f n%u", d, (double)sx / px, (double)sy / px, px);
    }
    fprintf(stderr, "%s\n", line);
}
static void cardetail_log(void) {
    if (!cardetail_on()) return;
    static uint32_t last16 = 0xFFFFFFFFu;
    static int said_on;
    uint32_t t16 = TICK16();
    if (t16 == last16 || !g_cam.have) return;        /* once a world tick */
    last16 = t16;
    if (!said_on)
        said_on = 1, fprintf(stderr, "[3d] cardetail: on: a line a tick for each drawn car within %.0f blocks of the camera's look point "
                                     "(mask car+8, a4, 9c, model, CARI +0x0C/+0x0D, absolute sprite and delta count); a model line once per "
                                     "model (deltas 5 6 15 16 17 18: image centroid x,y and pixel count)\n", (double)CD_RANGE);
    uint32_t style = MEM32(STYLE_VA), grp = 0;
    uint16_t grp0 = 0;
    int grp_ok = style && !guest_read(style + 0x14, &grp, 4) && grp && !guest_read(grp, &grp0, 2);
    uint32_t done[64];
    int ndone = 0;
    for (int i = 0; i < g_nspr && ndone < 64; i++) {
        const v3d_sprite_t *s = &g_spr[i];
        if (s->kind != K_CAR || !s->car) continue;
        if (hypotf(s->pos[0] - g_cam.look[0], s->pos[1] - g_cam.look[1]) > CD_RANGE) continue;
        int dup = 0;
        for (int k = 0; k < ndone && !dup; k++) dup = done[k] == s->car;
        if (dup) continue;
        done[ndone++] = s->car;
        uint32_t mask = 0, drv = 0, spr = 0;
        uint8_t c[0xA5 - 0x74];                      /* car+0x74 .. car+0xA4 */
        uint16_t fr = 0;
        if (guest_read(s->car + 8, &mask, 4) || guest_read(s->car + 0x54, &drv, 4) || guest_read(s->car + 0x74, c, sizeof c)) continue;
        int model = c[0x84 - 0x74];
        uint32_t cari = cd_cari(style, model);
        uint8_t f[2] = { 0, 0 };
        int f_ok = cari && !guest_read(cari + 0x0C, f, 2);
        int have_abs = grp_ok && !guest_read(s->car + 0x50, &spr, 4) && spr && !guest_read(spr + 0x22, &fr, 2);
        uint32_t abs = (uint32_t)grp0 + fr, drec = 0;
        int cnt = have_abs ? cd_deltas(style, abs, &drec) : -1;
        char cs[16], as[48];
        if (f_ok) snprintf(cs, sizeof cs, "%02X/%02X", f[0], f[1]); else snprintf(cs, sizeof cs, "-");
        if (have_abs) snprintf(as, sizeof as, "%u (grp %u + %u)", abs, grp0, fr); else snprintf(as, sizeof as, "-");
        fprintf(stderr, "[3d] cardetail: tick %u car %08X model %d mask %08X a4 %02X 9c %u cari %s sprite %s deltas %d dmg %u drv %08X "
                        "at %.2f %.2f h %.1f\n",
                t16, s->car, model, mask, c[0xA4 - 0x74], c[0x9C - 0x74], cs, as, cnt, (unsigned)(c[0] | c[1] << 8), drv, s->pos[0],
                s->pos[1], s->heading * 180.0f / 3.14159265f);
        if (have_abs) cd_model_note(style, model, abs, cari);
    }
}

/* ---- GTA2_3D_CHECK=sky: the scene light, the light list and the traffic lights, traced (GTA3 sky, Task 1; a diagnostic) ----
 * docs/superpowers/specs/2026-12-11-gta2-3d-sky-gta3-design.md, "Etapa 0". Off unless GTA2_3D_CHECK holds the word
 * "sky". Every read is checked (guest_read); nothing is written; static state only.
 *  - Once a second (hle_ticks_ms): the scene's ambient (gta2_light_ambient: d3ddll's [0xE10838] over 255), the lighting
 *    option byte [0x595011] (sub_004CB1D0 sets it from the registry's Screen\lighting, 1 when the value is missing),
 *    the level's own ambient, the Q14 dword [[0x6633C8]] that sub_00472110 hands gbh_SetAmbient while the option is on
 *    (0x0045A5FA, 0x00472129..0x00472132), the level (level_name) and the style (v3d_style_name).
 *  - Each frame: the light count [0xE43E38] (gbh_ResetLights, sub_00E01D40, zeroes it; gbh_AddLight, sub_00E01D70,
 *    adds one) and the first SKY_LIGHTS of the 44-byte records from 0xE459E0 (gta2_lighting.c's layout: +0 the word,
 *    bits 16-17 the type; +4 intensity, +8 radius, +14..+1C the place, +20..+28 the colour, floats), each place also
 *    less the render camera's ([0x5E3CC4] +0x98, +0x9C, +0xA0, Q14 blocks): a world place stays put while the camera
 *    moves, a camera-relative one moves with it.
 *  - Each world tick (TICK16 changes): each traffic light's lamp bar drawn this frame (a loose object of kind
 *    V3D_SIGNAL_LAMP_KIND, obj_read), its frame [spr+0x22] (549 red, 550 green, 551 amber), its heading [spr+0] and its
 *    place [spr+0x14..+0x1C], read again from the sprite (the props' lamp may have moved s->pos), and the housing (kind
 *    SKY_HOUSING_KIND, 0xAA) drawn nearest it within 1 block (x and y), with that housing's heading and the distance. */
#define SKY_LIGHTS 8
#define SKY_HOUSING_KIND 170
#define SKY_AMBIENT_VA 0x00E10838u
#define SKY_LIGHT_COUNT_VA 0x00E43E38u
#define SKY_LIGHT_TABLE_VA 0x00E459E0u
#define SKY_OPTION_VA 0x00595011u
#define SKY_LEVEL_AMBIENT_VA 0x006633C8u
static int sky_trace_on(void) {
    static int on = -1;
    if (on < 0) on = check_word("sky");
    return on;
}
/* A sprite's place (blocks), raw heading and frame, read from the sprite itself: 0 ok */
static int sky_spr_read(uint32_t spr, float pos[3], uint16_t *ang, uint16_t *frame) {
    int32_t p[3];
    if (!spr || guest_read(spr + 0x14, p, sizeof p) || guest_read(spr, ang, 2) || guest_read(spr + 0x22, frame, 2)) return -1;
    for (int i = 0; i < 3; i++) pos[i] = (float)p[i] / 16384.0f;
    return 0;
}
static void sky_trace_log(void) {
    if (!sky_trace_on()) return;
    static int said_on;
    static uint32_t last_sec;
    static uint32_t last16 = 0xFFFFFFFFu;
    static uint64_t frame;
    uint32_t now = hle_ticks_ms(), t16 = TICK16();
    frame++;
    if (!said_on)
        said_on = 1, fprintf(stderr, "[3d] sky: on: a scene line a second (ambient, the lighting option [0x595011], the level's ambient "
                                     "[[0x6633C8]] Q14), a lights line a frame (count [0xE43E38], the first %d records of 0xE459E0, place "
                                     "and place less the render camera's), a signal line a tick for each drawn lamp bar (kind %d) and its "
                                     "housing (kind %d) within 1 block\n", SKY_LIGHTS, V3D_SIGNAL_LAMP_KIND, SKY_HOUSING_KIND);
    if (!last_sec || now - last_sec >= 1000) {       /* the scene's light, once a second */
        last_sec = now;
        char lname[64], opt_s[8], lvl_s[48];
        uint8_t opt = 0;
        uint32_t lvl = 0, raw = 0;
        int32_t q = 0;
        float d3d = 0;
        if (!guest_read(SKY_OPTION_VA, &opt, 1)) snprintf(opt_s, sizeof opt_s, "%u", opt); else snprintf(opt_s, sizeof opt_s, "-");
        if (!guest_read(SKY_LEVEL_AMBIENT_VA, &lvl, 4) && lvl && !guest_read(lvl, &q, 4))
            snprintf(lvl_s, sizeof lvl_s, "%d (%.3f)", (int)q, (double)q / 16384.0);
        else snprintf(lvl_s, sizeof lvl_s, "-");
        int d_ok = !guest_read(SKY_AMBIENT_VA, &raw, 4);
        memcpy(&d3d, &raw, 4);
        const char *st = v3d_style_name();
        fprintf(stderr, "[3d] sky: scene tick %u level %s style %s ambient %.3f (d3ddll %s%.1f of 255) lighting %s level-ambient %s\n", t16,
                level_name(lname, sizeof lname), st ? st : "unknown", (double)gta2_light_ambient(), d_ok ? "" : "unread ", (double)d3d, opt_s,
                lvl_s);
    }
    {                                                /* the light list, each frame */
        int32_t n = 0, cq[3] = { 0, 0, 0 };
        uint32_t rc = 0;
        int n_ok = !guest_read(SKY_LIGHT_COUNT_VA, &n, 4);
        int c_ok = !guest_read(RENDER_CAM_VA, &rc, 4) && rc && !guest_read(rc + 0x98, cq, sizeof cq);
        float cam[3] = { (float)cq[0] / 16384.0f, (float)cq[1] / 16384.0f, (float)cq[2] / 16384.0f };
        char line[1600];
        size_t len = (size_t)snprintf(line, sizeof line, "[3d] sky: lights frame %llu tick %u count %s%d cam %s%.3f %.3f %.3f",
                                      (unsigned long long)frame, t16, n_ok ? "" : "unread ", (int)n, c_ok ? "" : "unread ", (double)cam[0],
                                      (double)cam[1], (double)cam[2]);
        int show = n_ok && n > 0 ? (n < SKY_LIGHTS ? (int)n : SKY_LIGHTS) : 0;
        for (int i = 0; i < show && len < sizeof line; i++) {
            uint32_t r[11];
            float f[11];
            if (guest_read(SKY_LIGHT_TABLE_VA + 44u * (uint32_t)i, r, sizeof r)) {
                len += (size_t)snprintf(line + len, sizeof line - len, " | %d unread", i);
                continue;
            }
            memcpy(f, r, sizeof f);
            len += (size_t)snprintf(line + len, sizeof line - len, " | %d w %08X t%u i %.2f r %.2f at %.3f %.3f %.3f rel %.3f %.3f %.3f c %.2f %.2f %.2f",
                                    i, r[0], (r[0] >> 16) & 3, (double)f[1], (double)f[2], (double)f[5], (double)f[6], (double)f[7],
                                    (double)(f[5] - cam[0]), (double)(f[6] - cam[1]), (double)(f[7] - cam[2]), (double)f[8], (double)f[9],
                                    (double)f[10]);
        }
        fprintf(stderr, "%s\n", line);
    }
    if (t16 == last16) return;                       /* the traffic lights, once a world tick */
    last16 = t16;
    uint32_t done[64];
    int ndone = 0;
    for (int i = 0; i < g_nspr && ndone < 64; i++) {
        const v3d_sprite_t *s = &g_spr[i];
        if (s->kind != K_OBJECT || !s->obj || s->obj_model != V3D_SIGNAL_LAMP_KIND) continue;
        int dup = 0;
        for (int k = 0; k < ndone && !dup; k++) dup = done[k] == s->obj;
        if (dup) continue;
        done[ndone++] = s->obj;
        float bp[3];
        uint16_t ba = 0, bf = 0;
        if (sky_spr_read(s->va, bp, &ba, &bf)) continue;
        int best = -1;
        float bd = 1.0f, hp[3] = { 0, 0, 0 };
        uint16_t ha = 0, hf = 0;
        for (int j = 0; j < g_nspr; j++) {
            const v3d_sprite_t *h = &g_spr[j];
            float p[3];
            uint16_t a = 0, f = 0;
            if (h->kind != K_OBJECT || !h->obj || h->obj_model != SKY_HOUSING_KIND || sky_spr_read(h->va, p, &a, &f)) continue;
            float d = hypotf(p[0] - bp[0], p[1] - bp[1]);
            if (d <= bd) bd = d, best = j, memcpy(hp, p, sizeof hp), ha = a, hf = f;
        }
        char hs[160];
        if (best < 0) snprintf(hs, sizeof hs, "housing none within 1 block");
        else
            snprintf(hs, sizeof hs, "housing %08X frame %u ang %u (%.1f) at %.3f %.3f %.3f d %.3f", g_spr[best].obj, hf, ha,
                     (double)(v3d_heading_of_ang16(ha) * 180.0f / 3.14159265f), (double)hp[0], (double)hp[1], (double)hp[2], (double)bd);
        fprintf(stderr, "[3d] sky: signal tick %u bar %08X frame %u ang %u (%.1f) at %.3f %.3f %.3f %s\n", t16, s->obj, bf, ba,
                (double)(v3d_heading_of_ang16(ba) * 180.0f / 3.14159265f), (double)bp[0], (double)bp[1], (double)bp[2], hs);
    }
}

/* ---- the style the game loaded, and GTA2_3D_CHECK=props (the map's furniture, read and logged) ----
 *
 * The style's name. The frontend object 0x5EC070 keeps the level's three file
 * paths, 256 bytes each: +0 the map, +0x100 the style, +0x200 the script
 * (the setters sub_0045E410, sub_0045E430 and sub_0045E450 copy 0xFF bytes to
 * +0, +0x100 and +0x200; the getters sub_0045E4E0 and sub_0045E4F0 return +0
 * and +0x100). The level's load takes the style from there: 0x0045B4A4 calls
 * sub_0045E4F0 and 0x0045B4B0 hands that path to sub_004C0820 with ecx =
 * [0x670684], the style object; 0x0045B4BA..0x0045B4C6 do the same with the
 * map path and sub_00464990. The path is "data\<name>.sty" (the default at
 * 0x5738A0 is "data\style.sty"). So the name is the file the game opened, not
 * a guess from its contents: "wil", "ste" or "bil" for wil.sty, ste.sty and
 * bil.sty, any case, the multiplayer and bonus maps that use them included;
 * NULL for any other style, or when it cannot be read. One checked read. */
#define FRONT_STY_OFF 0x100u
const char *v3d_style_name(void) {
    char p[256];
    if (guest_read(FRONT_VA + FRONT_STY_OFF, p, sizeof p)) return NULL;
    p[sizeof p - 1] = 0;
    const char *b = p;
    for (const char *q = p; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':') b = q + 1;
    static const char *names[] = { "wil", "ste", "bil" };
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(b, names[i], 3) && !strcasecmp(b + 3, ".sty")) return names[i];
    return NULL;
}

/* GTA2_3D_CHECK=props: a read-only log, for the street props of mode B.
 *  - Once per level, at the map's rebuild (map_update): the style's name and
 *    its path, then the map's floating lids by tile, commonest first. A
 *    floating lid is a block above its column's ground (the first block from
 *    the bottom with a lid and ground type 1..3) whose four sides are tile 0,
 *    with a lid, slope 0 and ground type 0 (air): the same rule as the
 *    research's census (.superpowers/sdd/objects-research/gta2-objects.md
 *    2.3). The block layout is v3d_dmap_t's.
 *  - Every 1 s, at the first sprite drawn after the second is up: that frame's
 *    each type 4 or 5 sprite (code and map objects; the game's own
 *    IsObjectSprite, sub_0040FE80, is type 4, 5 or 1, and GetObject,
 *    sub_0040FEC0, returns [spr+8] for those). Type 8 (particles) is never
 *    read as an object. Per sprite: obj = [spr+8], the model [obj+0x18]
 *    (sub_00483990 writes it), its info [obj+8] and that info's kind
 *    [info+0x24] (the check: equal to the model), [obj+4] (the check: the
 *    sprite itself), and the animation sub-object [obj+0x0C]: its byte +7 is
 *    the frame within the model (sub_00485FD0 steps it, 0x00485FFA..
 *    0x00486011, and wraps it at the byte [info+0x6C], the frame count), its
 *    byte +6 the ticks within that frame (wrapped at the signed byte
 *    [info+0x64]), its word +4 the loops left (at 0 sub_00485FD0 calls
 *    SetKind, sub_00485760, with [info+0x3C], 0x0048604D..0x00486051); the
 *    sprite's frame is [info+0x1E] + the byte +7 (0x0048602B..0x00486038).
 *    Also [spr+0x22], the sprite's frame, and its place and heading.
 *  - At once, each change of a drawn object's model, and of a map object's
 *    (type 5) animation frame (up to PROPS_TRACK objects followed by
 *    address): the falling states (a cone's 3 -> 155 -> 53) last under a
 *    second. A code object's frame (the spinning collectables) is not followed.
 * Everything through guest_read (a page not mapped is not read); nothing is written. */
static int props_check_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "props");
    return on;
}
#define PROPS_TRACK 256                              /* a power of two */
static struct { uint32_t obj, model; int frame; } g_props_tk[PROPS_TRACK];
static uint32_t g_props_t;                           /* the last per-second log (hle_ticks_ms) */
static uint64_t g_props_frame = UINT64_MAX;          /* the frame (g_ck_frames) that logs every object */
static void props_level(void) {
    if (!props_check_on() || !g_map_live) return;
    memset(g_props_tk, 0, sizeof g_props_tk);       /* a level anew: the objects' addresses mean other objects */
    char lname[64], path[256];
    if (guest_read(FRONT_VA + FRONT_STY_OFF, path, sizeof path)) path[0] = 0;
    path[sizeof path - 1] = 0;
    for (char *c = path; *c; c++)
        if (*c < 0x20 || *c >= 0x7F) { *c = 0; break; }
    const char *st = v3d_style_name();
    static uint32_t count[1024];
    memset(count, 0, sizeof count);
    uint32_t total = 0;
    for (int y = 0; y < 256; y++)
        for (int x = 0; x < 256; x++) {
            int ground = -1;
            for (int z = 0; z < 8; z++) {
                const uint8_t *b = v3d_block(&g_map, x, y, z);
                if (!b) continue;
                uint16_t lid = (uint16_t)(b[8] | b[9] << 8) & 0x3FF;
                if (ground < 0) {
                    if (lid && (b[11] & 3)) ground = z;
                    continue;
                }
                int sides = 0;
                for (int k = 0; k < 4; k++) sides |= (b[2 * k] | b[2 * k + 1] << 8) & 0x3FF;
                if (lid && !sides && b[11] == 0) count[lid]++, total++;   /* slope 0 (b[11] >> 2) and ground type 0 (b[11] & 3) */
            }
        }
    fprintf(stderr, "[3d] props: %s: style %s (\"%s\" at 0x%08X), %u floating lids\n", level_name(lname, sizeof lname),
            st ? st : "unknown", path, FRONT_VA + FRONT_STY_OFF, total);
    char line[512];
    int len = 0, shown = 0;
    for (;;) {                                       /* commonest first, 12 a line */
        uint32_t best = 0;
        int bt = -1;
        for (int t = 0; t < 1024; t++)
            if (count[t] > best) best = count[t], bt = t;
        if (bt < 0) break;
        len += snprintf(line + len, sizeof line - (size_t)len, " %d:%u", bt, best);
        count[bt] = 0;
        if (++shown % 12 == 0) fprintf(stderr, "[3d] props: %s lids by tile:%s\n", st ? st : "unknown", line), len = 0;
    }
    if (len) fprintf(stderr, "[3d] props: %s lids by tile:%s\n", st ? st : "unknown", line);
}
static void props_note(uint32_t spr, uint32_t type, const v3d_sprite_t *s) {
    if (!props_check_on() || (type != 4 && type != 5)) return;
    uint32_t now = hle_ticks_ms();
    if (g_props_frame != g_ck_frames && (!g_props_t || now - g_props_t >= 1000)) g_props_t = now, g_props_frame = g_ck_frames;
    uint32_t obj = 0, ospr = 0, model = 0, info = 0, anim = 0, ikind = 0;
    uint16_t sfr = 0, ifirst = 0, loops = 0;
    uint8_t a6 = 0, a7 = 0, icount = 0;
    int8_t idelay = 0;
    int ok = !guest_read(spr + 8, &obj, 4) && obj && !guest_read(obj + 4, &ospr, 4) && !guest_read(obj + 8, &info, 4) &&
             !guest_read(obj + 0x0C, &anim, 4) && !guest_read(obj + 0x18, &model, 4);
    guest_read(spr + 0x22, &sfr, 2);
    int iok = ok && info && !guest_read(info + 0x24, &ikind, 4) && !guest_read(info + 0x1E, &ifirst, 2) &&
              !guest_read(info + 0x6C, &icount, 1) && !guest_read(info + 0x64, &idelay, 1);
    int aok = ok && anim && !guest_read(anim + 4, &loops, 2) && !guest_read(anim + 6, &a6, 1) && !guest_read(anim + 7, &a7, 1);
    uint32_t motion = 0;                             /* the motion sub-object's word +0x28, the countdown sub_00487A30 runs */
    int16_t cdw = 0;                                 /* to 0 (0x00487B49..0x00487B5D); -1 not read. Task 9: 0 through a */
    int cd = ok && !guest_read(obj + 0x10, &motion, 4) && motion && !guest_read(motion + 0x28, &cdw, 2) ? cdw : -1;   /* cone's fall */
    char what[220];
    if (!ok) snprintf(what, sizeof what, "obj %08X not read", obj);
    else
        snprintf(what, sizeof what, "obj %08X model %u (info %08X kind %u%s, owner %s) anim %08X frame %d/%d tick %d/%d loops %d first %d cd %d",
                 obj, model, info, ikind, !iok ? " not read" : ikind == model ? "" : " DIFFERS", ospr == spr ? "ok" : "DIFFERS", anim,
                 aok ? a7 : -1, iok ? icount : -1, aok ? a6 : -1, iok ? idelay : -1, aok ? loops : -1, iok ? ifirst : -1, cd);
    if (g_props_frame == g_ck_frames)
        fprintf(stderr, "[3d] props: obj tick %u spr %08X type %u frame %u %s at %.3f,%.3f,%.3f heading %.1f\n", MEM16(TICK_VA), spr, type,
                sfr, what, s->pos[0], s->pos[1], s->pos[2], s->heading);
    if (!ok) return;
    uint32_t h = (obj >> 3) * 2654435761u >> 24, k = 0;
    while (k < PROPS_TRACK && g_props_tk[h].obj && g_props_tk[h].obj != obj) h = (h + 1) & (PROPS_TRACK - 1), k++;
    if (k == PROPS_TRACK) return;                    /* full: no change followed */
    int fr = aok && type == 5 ? a7 : -1;              /* a map object's frame; a code object's spin is not followed */
    if (g_props_tk[h].obj == obj && g_props_tk[h].model == model && g_props_tk[h].frame == fr) return;
    if (g_props_tk[h].obj == obj)
        fprintf(stderr, "[3d] props: change tick %u obj %08X model %u frame %d -> model %u frame %d (spr %08X type %u frame %u %s at %.3f,%.3f,%.3f heading %.1f)\n",
                MEM16(TICK_VA), obj, g_props_tk[h].model, g_props_tk[h].frame, model, fr, spr, type, sfr, what, s->pos[0], s->pos[1], s->pos[2],
                s->heading);
    g_props_tk[h].obj = obj, g_props_tk[h].model = model, g_props_tk[h].frame = fr;
}

/* A loose object's sprite (stage 3, gta2_view3d_props.h): for sprite types 4 (a code object) and 5 (a map object)
 * only, the types sub_0040FE80 takes as an object's (with 1, never drawn): sub_0040FEC0 returns their [spr+8], the
 * object, which sub_00482A30 wrote there (sub_00483990's call). A type 8 sprite (a particle) or any other is never
 * read through +8. Then the object's kind [obj+0x18] (sub_00483990: [esi+0x18] = edi), checked by its owner
 * [obj+4] == spr (sub_00483990). Every read checked (guest_read); nothing written. */
static void obj_read(uint32_t spr, uint32_t type, v3d_sprite_t *s) {
    uint32_t obj = 0, owner = 0, kind = 0;
    uint16_t fr = 0;
    s->obj = 0, s->obj_model = s->obj_frame = -1;
    if (type != 4 && type != 5) return;
    if (guest_read(spr + 8, &obj, 4) || !obj || guest_read(obj + 4, &owner, 4) || owner != spr || guest_read(obj + 0x18, &kind, 4) ||
        kind > 0xFFFF)
        return;
    s->obj = obj, s->obj_model = (int)kind;
    if (kind == V3D_SIGNAL_LAMP_KIND && !guest_read(spr + 0x22, &fr, 2)) s->obj_frame = fr;   /* the frame sub_004C3C70 sets */
}

void gta2_view3d_sprite(uint32_t spr) {
    if (!g_phase) return;
    sprite_done();
    uint32_t type = MEM32(spr + SPR_TYPE);
    if (type == 2) car_key_note(spr);
    memset(&g_pend, 0, sizeof g_pend);
    if (type == 2) g_pend.car = MEM32(spr + 8), g_pend.key = car_key(g_pend.car);   /* the owner: see car_key */
    if (type == 2) car_doors_read(g_pend.car, &g_pend);   /* its doors and driver (checked reads only) */
    if (type == 2) car_cari(g_pend.key, g_pend.cari);    /* its model's CARI flags (checked reads only) */
    if (type == 2) g_pend.car_sprite = car_sprite(g_pend.car);   /* its absolute sprite index (checked reads only) */
    if (type == 3) ped_read(spr, &g_pend);
    for (int i = 0; i < 3; i++) g_pend.pos[i] = (float)(int32_t)MEM32(spr + 0x14 + 4 * (uint32_t)i) / 16384.0f;
    g_pend.heading = v3d_heading_of_ang16(MEM16(spr));
    g_pend.kind = kind_of_type(type);
    fx_read(spr, type, &g_pend);                     /* the fire's fields (reads only) */
    obj_read(spr, type, &g_pend);                    /* a loose object's (types 4 and 5 only; reads only) */
    g_pend.bullet = type == 4 && g3sh_bullet_kind(g_pend.obj_model) ? (uint16_t)g_pend.obj_model : 0;   /* nothing new read */
    props_note(spr, type, &g_pend);                  /* GTA2_3D_CHECK=props (reads only) */
    g_pend_va = spr;
    target_note(spr, type, g_pend.pos, g_pend.heading);
    g_pend_tex = g_over_tex = NULL, g_body = -1;
    g_ck_calls++, g_ck_types[type <= 8 ? type : 9]++;
    if (g_tr == 1 && g_tr_lines++ < 1500)
        fprintf(stderr, "[3d] trace sprite %08X type %u pos %.2f %.2f %.2f\n", spr, type, g_pend.pos[0], g_pend.pos[1], g_pend.pos[2]);
    g_state = 1;
}

void gta2_view3d_sprite_end(void) {
    if (g_phase) sprite_done();
}

/* The process is leaving (gta2_main.c's hle_on_exit). That can be the
 * quit_grace or the watchdog thread while the game thread draws: only the
 * hook is taken away; the GPU objects are left to the process's end
 * (_exit follows at once), not released under a draw that may use them. */
void gta2_view3d_shutdown(void) {
    hle_metal_tri_hook = NULL;
}

/* The map the game keeps in memory, [[0x662C08]]: sub_004653C0 (recomp_0011.c, "mov eax, [esi+0x40008]" at
 * 0x004653D6) reads the column words through a POINTER at +0x40008, and (0x004653FA, "mov ecx, [esi+0x4000c]")
 * the 12-byte blocks through a POINTER at +0x4000C: block n is at [+0x4000C] + 12*n. sub_004646A0 stores both
 * (0x0046476F and 0x00464818). The lookup is base[y*256+x] (sub_0042A830: (y<<8)+x, in dwords), then the
 * column's height (byte 0) and offset (byte 1): z >= height or z < offset is air, else the block number is the
 * word at colwords[i + 1 + z - offset]. The pointers are guest addresses; the host address is the guest's
 * through MEM32, as everywhere in this file. Nothing here is copied: v3d_dmap_t looks at the live map. */
int v3d_dmap_from_guest(uint32_t dmap_va, v3d_dmap_t *out) {
    if (!dmap_va || !out) return -1;
    uint32_t cw = MEM32(dmap_va + 0x40008), bl = MEM32(dmap_va + 0x4000C);
    if (!cw || !bl) return -1;
    out->base = (const uint32_t *)(const void *)&MEM32(dmap_va);
    out->ncol = MEM32(dmap_va + 0x40000);
    out->nblocks = MEM32(dmap_va + 0x40004);
    out->colwords = (const uint32_t *)(const void *)&MEM32(cw);
    out->blocks = (const uint8_t *)(const void *)&MEM32(bl);
    out->owned = NULL;
    return 0;
}
