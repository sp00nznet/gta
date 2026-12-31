/*
 * gta2_view3d_shadow.h - GTA2 in 3D: GTA III's blob shadows (shad_car, shad_ped of its
 * models/particle.txd, kept in the cars' cache by tools/gta3_xbox_cars.py) under the cars and
 * the people drawn with GTA III models, in place of the old dark rectangle.
 *
 * They follow F10's "3D effects" ([game] fx3d=gta3). A car drawn as a box, a ped that is a
 * sprite, fx3d=sprites or a cache without the two textures keep what they had. The cache
 * without them logs "[3d] cars: convert again for GTA III shadows" once.
 *
 * Placing (as GTA III's CShadows does for a car): the shadow is the car's model box turned with
 * the car, straight under it (no sun offset), strength 150/255 times the texture's alpha (the
 * midday Shdw of GTA III's timecyc.dat), or the hour's Shdw / 255 with the GTA III sky
 * (gta2_view3d_shadow_set_strength). A person's is a square under the feet, also straight down
 * (the owner's decision).
 *
 * On the ground: the rectangle is cut along the map's block lines (x and y whole numbers), and
 * each piece is laid on its own block's ground (v3d_ground_z) plus V3D_SHADOW_LIFT. A block's
 * ground is one plane (flat, or a slope of codes 1-44), so every point of a piece, not only its
 * corners, lies at the ground's height plus the lift: across a ramp's crest or foot the shadow
 * bends with the ground instead of sinking into it or floating over it, and at a step between
 * two levels it steps too. A piece over a block with no ground within two levels below the car
 * is left out on its own; the rest of the shadow stays (a car in the air has its shadow on the
 * ground under it, or, where there is none, no shadow there).
 *
 * The glows (the GTA III sky's night, gta2_view3d_night.h): the same cut rectangles on the ground, lit instead of
 * darkened: a 2dfx lamp's pool of light and a car's headlight beam, added (ONE, ONE) after the dark shadows. Their
 * queue opens whenever the map is live, whatever "3D effects" says and whatever the cars' cache holds.
 *
 * Only what is drawn changes: the game's memory is read, never written.
 */
#ifndef GTA2_VIEW3D_SHADOW_H
#define GTA2_VIEW3D_SHADOW_H

#include "gta2_view3d_map.h"

/* GTA III's Shdw at midday, 150 of 255 (data/timecyc.dat, SUNNY), times the texture's alpha: the strength by
 * default, and with "3D sky" at classic. */
#define V3D_SHADOW_STRENGTH (150.0f / 255.0f)
/* A shadow lies this far (blocks) above the ground so that the ground does not cut it. */
#define V3D_SHADOW_LIFT 0.01f
/* A car's half sizes are its model box's (the box times the fit scale) plus this, blocks. Measured
 * on shad_car (the disc's, 32x32): its alpha is at least half of its peak from texel 1 to 29 of 32
 * across and from 1 to 28 down, 0.89 of the quad. The quad is therefore the body's half size over
 * 0.89 (+0.03 block on a car half a block wide) plus 0.04 block of the soft rim that shows around
 * the body, as GTA III's does: 0.07. */
#define V3D_SHADOW_CAR_MARGIN 0.07f
/* A person's shadow is a square of this side, blocks, centred under the feet. Measured: the 79 ped
 * models of the user's cache are 0.33 to 0.53 (median 0.41) GTA III units deep and 0.59 to 0.99
 * (median 0.73) wide in the bind pose (arms out); 0.73 units at 0.1888 blocks a unit
 * (V3D_PED_BLOCKS_PER_UNIT) is 0.138 block. shad_ped's alpha is at least half of its peak from
 * texel 4 to 26 of 32, 0.7 of the quad, so the quad is 0.138 / 0.7 = 0.197: 0.20. */
#define V3D_SHADOW_PED 0.20f

/* A vertex of a shadow: its place (blocks), its texture coordinates (u 0 on the left, 1 on the
 * right; v 0 at the front, 1 at the rear) and its alpha; 24 bytes, the shader's SHV
 * (k_v3d_shadow_src in gta2_view3d_shaders.metal.h). */
typedef struct { float p[3]; float uv[2]; float a; } v3d_shadow_vtx_t;

/* The triangles of a shadow on the map m's ground: the rectangle at (cx, cy) turned to heading
 * (radians, 0 north, clockwise: v3d_car_yaw), half_len along the heading and half_wid across, cut
 * along the block lines; each piece on its block's ground near z (v3d_ground_z) plus
 * V3D_SHADOW_LIFT, a piece over a block with no ground left out. Writes at most cap vertices to
 * out, three a triangle, alpha 1. Returns how many (0: no ground under any of it), or -1 if cap
 * is too small for them (out then unspecified). */
int v3d_shadow_mesh(const v3d_dmap_t *m, float cx, float cy, float z, float heading, float half_len, float half_wid,
                    v3d_shadow_vtx_t *out, int cap);

/* A vertex of a glow: its place (blocks), its texture coordinates (as v3d_shadow_vtx_t's) and its colour 0..1 with the
 * glow's alpha; 36 bytes, the shader's GLV (k_v3d_glow_src). */
typedef struct { float p[3]; float uv[2]; float rgba[4]; } v3d_glow_vtx_t;
/* The glows' kinds, one texture each a frame: a lamp's pool of light, a headlight's beam. */
enum { V3D_GLOW_POOL, V3D_GLOW_BEAM };

/* The textures a shadow can use: GTA III's car blob and its person blob. */
enum { V3D_SHADOW_TEX_CAR = 0, V3D_SHADOW_TEX_PED = 1 };

/* GTA2's 16 tyre skidmark code objects. sub_0049E100 picks one of four sets by a name it compares (the
 * three cities and the rest) and, within a set, one of four by its argument 0..3 (the jump tables at
 * 0x49E200..0x49E230 of gta2.exe): argument 0 is 117/120/250/147, 1 is 118/121/253/144, 2 is
 * 116/119/249/146, 3 is 126/125/124/145 (v3d_skid_kind's four kinds). Which surface each argument
 * stands for (rubber, oil, blood, mud) is not proven from the code, nor are v3d_skid_style's colours
 * the game's: a reading, which a wrong guess only tints. Drawn as strips laid on the ground ("3D effects"). */
enum { V3D_SKID_NONE = 0, V3D_SKID_RUBBER = 1, V3D_SKID_OIL = 2, V3D_SKID_BLOOD = 3, V3D_SKID_MUD = 4 };
int v3d_skid_kind(int obj_model);
void v3d_skid_style(int skid_kind, float rgb[3], float *alpha);
/* Fills a w x h RGBA8 tread texture for the strips: white, its alpha soft at the sides and the ends (so chained marks
 * join) with two grooves and a fixed grain. Drawn here, not GTA III's: the converted caches carry no skid texture. */
void v3d_skid_tex_fill(uint8_t *rgba, int w, int h);

#ifdef __OBJC__
#import <Metal/Metal.h>
/* Once a pass, after gta2_view3d_cars_frame: the option and the cache's two textures (looked up by
 * the cars when their cache opens; said once if they are not there), the frame's uniforms (U),
 * the map. 1: shadows are drawn this frame, and the old rectangle of a car drawn as a model stays
 * out; 0: no dark shadows. The glows' queue opens whenever map is not NULL (and U fits), whatever the
 * return value. */
int gta2_view3d_shadow_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, const v3d_dmap_t *map);
/* Queued between gta2_view3d_shadow_frame and gta2_view3d_shadow_flush (a shadow queued at any
 * other time is not drawn), on the drawing thread:
 * - any rectangle: its centre, z (the ground is looked for near it), heading and half sizes as
 *   v3d_shadow_mesh takes them, alpha its fade, tex V3D_SHADOW_TEX_CAR or V3D_SHADOW_TEX_PED (a
 *   street object's shadow, sized from its model, uses this with the person's blob);
 * - a car's: the model box's half sizes, to which V3D_SHADOW_CAR_MARGIN is added;
 * - a person's: its feet and heading, a V3D_SHADOW_PED square. */
void gta2_view3d_shadow_box(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha, int tex);
void gta2_view3d_shadow_car(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha);
void gta2_view3d_shadow_ped(const float feet[3], float heading, float alpha);
/* The frame's texture tex (nil when this frame draws no shadows): the cars' cache's, valid until
 * gta2_view3d_shadow_flush. */
id<MTLTexture> gta2_view3d_shadow_texture(int tex);
/* The glows' textures this frame (owned elsewhere, valid until the flush), set before the glows are queued: a nil
 * texture means that kind is neither queued nor drawn. */
void gta2_view3d_shadow_glow_textures(id<MTLTexture> pool, id<MTLTexture> beam);
/* A glow, queued between gta2_view3d_shadow_frame and the flush, on the drawing thread: the rectangle as
 * v3d_shadow_mesh takes it, laid on the ground near z, each vertex rgb (0..1) with alpha; kind V3D_GLOW_POOL or
 * V3D_GLOW_BEAM. Nothing for an alpha not above 0, a kind with no texture, or outside a frame; past the queue's room
 * (12288 vertices a kind) counted and said once. */
void gta2_view3d_shadow_glow(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                             float alpha, int kind);
/* A skidmark, queued as a glow is (same rectangle, laid on the ground near z), drawn alpha-blended with the skid texture
 * before the dark shadows. Returns 1 when the strip stands for the card now (queued, or faded to nothing) and the card is left
 * out; 0 when the card must stay: "3D effects" off, no live map, the pipeline not made, no ground under it, or the
 * frame's room (12288 vertices) full. */
int gta2_view3d_shadow_skid(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                            float alpha);
/* Draws what is queued, depth tested and not written (under the models' pixels the depth test
 * hides them): the dark shadows, then the glows (ONE, ONE: rgb x alpha x the texture's alpha x its
 * luminance, thinned by the fog; no tone). Ends the frame: nothing more is queued until the next
 * gta2_view3d_shadow_frame. The encoder's pipeline, depth state and buffers are then these: the
 * caller sets its own. */
void gta2_view3d_shadow_flush(id<MTLRenderCommandEncoder> enc);
void gta2_view3d_shadow_exit(void);   /* the drawing thread's: the GPU objects released */
/* The dark shadows' strength from now on (0..1, clamped; NaN keeps V3D_SHADOW_STRENGTH), on the drawing thread: the 3D
 * view sets it each frame, the hour's Shdw / 255 with the GTA III sky, V3D_SHADOW_STRENGTH when classic. */
void gta2_view3d_shadow_set_strength(float s);
#endif

#endif
