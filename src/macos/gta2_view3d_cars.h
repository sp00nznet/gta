/*
 * gta2_view3d_cars.h - GTA2 in 3D (mode A): the cars drawn with the user's
 * own GTA III models (the cache tools/gta3_xbox_cars.py writes from their
 * GTA III Xbox disc, read by gta2_cars3d.c), in place of mode A's boxes.
 *
 * The option is F10's "3D cars" and gta2-macos.ini's [game] cars3d=gta3|boxes
 * (default gta3) with [game] cars3d_dir=PATH (default gta3-cars/ beside the
 * ini; a relative path is taken from the ini's folder); gta_menu.c owns them.
 * The table GTA2 car -> GTA III model is gta2-gta3-cars.txt in that folder if
 * it has one, else beside the ini (CMake copies config/gta2-gta3-cars.txt
 * there). With the option off, no folder, a broken folder or a car the
 * table does not map, the car is mode A's box, and "[3d] cars: ..." says why
 * once (a car without a model is counted in the 5 s line).
 *
 * Only what is drawn changes: the game's memory is read, never written.
 */
#ifndef GTA2_VIEW3D_CARS_H
#define GTA2_VIEW3D_CARS_H

#include <stdint.h>
#include "gta2_cars3d.h"
#include "gta2_view3d_map.h"

/* A car as mode A captured it this frame. */
typedef struct {
    uint32_t car;            /* the car (guest pointer, [sprite+8]); its motion and extra are keyed by it */
    int key;                 /* its key in the table (car_key in gta2_view3d.m), -1 none */
    float corner[4][3];      /* the world corners of its image's part that shows: top-left, top-right, bottom-right, bottom-left */
    float shade[3];          /* the game's light of the car (its sprite's vertex colour) */
    float alpha;             /* 1, or less while it fades out at the view's edge */
    uint8_t roof[3];         /* its image's commonest colour (v3d_roof_rgb) ... */
    int roof_ok;             /* ...if its texels were at hand */
    uint16_t damage;         /* car+0x74 (0x7D01 blown up), car+0x8C its stage, car+0xA9 the countdown to the wreck's */
    uint8_t stage, wreck_countdown;   /* sprite (50 at the explosion, 0 after): read this frame, all 0 if unread */
    uint8_t door_frame[4];   /* each door's open frame, the byte car+0x0C+16i: 0 shut .. 4 open (sub_00421A00 counts up,
                                sub_00421A80 down); all 0 if unread */
    int ndoors;              /* the model's CARI door list (sub_004BF210: rec + 14 + rec[4], rec its car info entry), at most 4 */
    int8_t door_rx[4], door_ry[4];   /* its points (px: +rx the car's left, +ry its nose); 0 doors if unread */
    uint32_t deltas;         /* car+8, the delta mask (its low five bits G3C_DENT_*: the dents); 0 if unread */
    uint32_t driver;         /* car+0x54 (sub_004221D0 writes it); 0 none or unread */
    uint8_t cari[2];         /* its model's CARI flags rec+0x0C, rec+0x0D (car_cari in gta2_view3d.m); 0 0 if no model or unread */
    uint32_t sprite;         /* its absolute sprite index (car_sprite in gta2_view3d.m), V3D_CAR_NO_SPRITE if unread */
    float part[4];           /* its image's part that shows: s0, t0, s1, t1, fractions of the image's width and height (the
                                corners are that part's: opaque_part in gta2_view3d.m) */
    uint8_t part_ok;         /* 1: part came from the image's texels; 0: the whole image, for want of them */
} v3d_car_t;
#define V3D_CAR_NO_SPRITE 0xFFFFFFFFu

/* gta2_view3d.m, for the cars' roof and rear lights (measured once a key and style: gta2_view3d_cars.m), on the drawing
 * thread, from the style in memory by checked reads only (nothing written):
 *  - gta2_view3d_style_id: what a measurement is kept against, the style [0x670684] and the level's number (a level
 *    loads its own style, perhaps where the last one was);
 *  - gta2_view3d_car_sprite: absolute sprite abs's size (SPRX, [style+0x20] + 8 abs: +4 w, +5 h) and its own palette,
 *    the default one the game registers it with (not a remap), colour c as 0x00RRGGBB; 0 ok, -1 not readable;
 *  - gta2_view3d_car_delta: delta n of sprite abs, its runs copied into runs (cap bytes) and their size; 1 read, 0 the
 *    sprite has no delta n (its count, at +2 of its record in [style+0x54], is n or less), -1 not readable. */
void gta2_view3d_style_id(uint32_t id[2]);
int gta2_view3d_car_sprite(uint32_t abs, int wh[2], uint32_t pal[256]);
int gta2_view3d_car_delta(uint32_t abs, int n, uint8_t *runs, uint32_t cap, uint32_t *size);

/* A GTA III door's full swing (degrees) at GTA2's door frame 4 (the spec's decision 4; tuned by eye in Task 7). */
#define V3D_DOOR_MAX_DEG 70.0f

/* A car as gta2_view3d_cars_draw drew it this frame, for its people (gta2_view3d_peds.m):
 *  - m: the model-to-world matrix as drawn (column-major 4x4, m[col * 4 + row], the fit scale in it);
 *  - scale: the car key's stable scale (g3pc_key_scale: the first frame's fit scale of the key, kept while the cache
 *    is open; this frame's for a key past the drawing's key table);
 *  - scale_frame: this frame's g3c_fit scale, the one in m;
 *  - model: the GTA III model drawn;
 *  - door_frac: by the model's G3C_DOOR_*, the shown opening 0..1 its door is drawn at; 0 for a door that does not
 *    swing (none mapped, no hinge, or not both "3D cars" and "3D people" at GTA III);
 *  - flip: 1 when the table entry turns the model half a turn, so the car's doors and seats are the model's
 *    g3pc_flip_door and g3pc_flip_seat of them (the car's front-left door is the model's G3C_DOOR_RR). */
typedef struct {
    float m[16];
    float scale, scale_frame;
    const g3c_model_t *model;
    float door_frac[G3C_DOORS];
    int flip;
} v3d_car_pose_t;
/* 1 and *out when car was drawn as a model this frame (after gta2_view3d_cars_frame, on the drawing thread); 0 not
 * (a box, not drawn yet, or more cars than the pose table keeps, said once). */
int gta2_view3d_cars_pose(uint32_t car, v3d_car_pose_t *out);

/* A lit headlight as gta2_view3d_cars_draw drew it this frame (its corona; gta2_view3d_carlight.h's HEAD_L or HEAD_R
 * lit, the model having the lamp, the car not charred), for the sky's beam on the ground: its world point (blocks), the
 * car's forward (the unit heading on the ground, the car's and not the model's: a flipped entry's car still drives
 * this way) and the car's fade (1, or less at the view's edge). */
typedef struct { float pos[3]; float fwd[2]; float alpha; } v3d_headlight_t;
#define V3D_HEADLIGHTS_MAX 512
/* The frame's lit headlights so far (at most V3D_HEADLIGHTS_MAX; past it they are counted in the 5 s line), *out the
 * array (never NULL). Valid from the cars' draws until gta2_view3d_cars_end; 0 outside them, and with "3D cars" not at
 * GTA III (no car is drawn as a model). On the drawing thread. */
int gta2_view3d_cars_headlights(const v3d_headlight_t **out);

void gta2_view3d_cars_start(void);      /* gta2_main.c, before the game runs: the cache read if "3D cars", "3D effects", "3D water" or
                                           "3D people" says gta3 */
void gta2_view3d_cars_exit(void);       /* gta2_main.c's exit (any thread): everything freed on the drawing thread, else (or before
                                           any 3D frame) left to _exit */

#ifdef __OBJC__
#import <Metal/Metal.h>
/* Once a pass, before its cars: the option followed (the cache read or freed
 * here, on the drawing thread), the frame's uniforms (mode A's U, bytes),
 * its view matrix (column-major; the camera's right and up for the env map),
 * the game time (s) the picture shows and the map. 1: models may be drawn. */
int gta2_view3d_cars_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, const float view[16], double game_t,
                           const v3d_dmap_t *map);
/* 1: drawn with its model (its solid parts now, its see-through ones queued
 * by the car's distance from the eye); 0: the caller draws the box. */
int gta2_view3d_cars_draw(id<MTLRenderCommandEncoder> enc, const v3d_car_t *car);
/* The queued see-through parts farther than d (the same eye distance), far
 * first, not drawn before: called before each of the caller's own blended
 * sprites, far to near, so a windscreen and what is behind it blend in
 * order. Returns how many it drew: the encoder's pipeline, depth state,
 * buffers 0-2 and textures 0-1 are then the cars', for the caller to set
 * again. */
int gta2_view3d_cars_glass(id<MTLRenderCommandEncoder> enc, float d);
void gta2_view3d_cars_end(id<MTLRenderCommandEncoder> enc);   /* the see-through parts still queued (nearest), the 5 s line */
/* For the effects (gta2_view3d_fx.m), on the drawing thread after gta2_view3d_cars_frame: the cache if it is
 * open (it is kept while "3D cars", "3D effects", "3D water" or "3D people" wants it), else NULL; and its texture i on the GPU (nil if
 * it cannot be made). Both valid until the next gta2_view3d_cars_frame. */
const g3c_cache_t *gta2_view3d_cars_cache(void);
id<MTLTexture> gta2_view3d_cars_texture(id<MTLDevice> dev, uint32_t i);
/* For the people's weapons (gta2_view3d_peds.m), likewise: the weapon model of the open cache by its exact name (the
 * item's name in default.ide), NULL if none or no cache open; and what the cache has: 0 not open, -1 open but a v1 or v2
 * cache (no weapons), 1 a v3. */
const g3c_model_t *gta2_view3d_cars_weapon_model(const char *name);
int gta2_view3d_cars_weapons_state(void);
/* The weapon name at the model-to-world matrix m (3 rows of 4, row-major, as the people's), lit by shade (rgb) and drawn
 * with alpha, using the frame uniforms u (the people's; it does not need the cars drawn, only gta2_view3d_cars_frame
 * called first in the pass, which takes the env map's camera whatever the options). 1 drawn, 0 not (no such weapon, no
 * cache, no GPU model, a NULL argument). After it the encoder holds the cars' pipeline and buffers, not the caller's. */
int gta2_view3d_cars_weapon(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const char *name, const float m[12],
                            const float shade[3], float alpha);
/* For the shadows (gta2_view3d_shadow.m), likewise: GTA III's blob shadows of the open cache, looked up by name
 * when it opened: idx[0] shad_car's texture, idx[1] shad_ped's, -1 each one it has not (an old cache). 0: no cache open. */
int gta2_view3d_cars_shadow_textures(int idx[2]);
/* For the water (gta2_view3d_water.m), likewise: GTA III's water_old in the open cache, looked up by name when it
 * opened: its texture index; -1 the cache has none (an old cache); -2 no cache open. */
int gta2_view3d_cars_water_texture(void);
/* A G3TX texture (the cars' or the people's cache) made on the GPU, retained (the caller releases it); nil if it
 * cannot be, said once a kind as "[3d] <who>: ...". */
id<MTLTexture> gta2_view3d_g3_texture_make(id<MTLDevice> dev, const g3c_texture_t *t, const char *who);
#endif

#endif
