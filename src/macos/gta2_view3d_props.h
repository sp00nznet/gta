/*
 * gta2_view3d_props.h - GTA2 in 3D (mode B): the street props drawn with the
 * user's own GTA III models (the cache tools/gta3_xbox_props.py writes from
 * their GTA III Xbox disc, read by gta2_props3d.c) in place of the map's lamp
 * and tree tiles and of the loose objects' cards (cones, bins, boxes, the
 * traffic lights, the pickups).
 *
 * The option is F10's "3D objects" and gta2-macos.ini's [game]
 * props3d=gta3|tiles (default gta3) with [game] props3d_dir=PATH (default
 * gta3-props/ beside the ini; a relative path is taken from the ini's folder);
 * gta_menu.c owns them. The table GTA2 tile -> GTA III model is
 * gta2-gta3-props.txt in that folder if it has one, else beside the ini (CMake
 * copies config/gta2-gta3-props.txt there). With the option off, no folder, a
 * broken folder, a style the table does not know or a GPU failure, the map's
 * tiles are drawn as before, and "[3d] props: ..." says why once.
 *
 * Only what is drawn changes: the game's memory is read, never written, and
 * the props have no collision.
 */
#ifndef GTA2_VIEW3D_PROPS_H
#define GTA2_VIEW3D_PROPS_H

#include <stddef.h>
#include <stdint.h>
#include "gta2_view3d_map.h"

void gta2_view3d_props_start(void);     /* gta2_main.c, before the game runs: the cache read if 3D is on and "3D objects" says gta3 */
void gta2_view3d_props_stop(void);      /* gta2_main.c's exit (any thread): everything freed on the drawing thread, else left to _exit */

/* gta2_view3d.m's map_update, at each draw, before the map's chunks are made:
 * the option followed (the cache read or freed here), and the props placed on
 * m anew when anew says so (2 a new map or level, 1 a chunk of it changed) or
 * the option or the cache changed. dirty[ci] is set for every chunk whose
 * hidden faces that changed, so that the caller makes it again; returns how
 * many it set. m NULL: nothing placed (the map is gone). */
int gta2_view3d_props_map(const v3d_dmap_t *m, int anew, uint8_t dirty[V3D_NCHUNK]);
/* chunk_build's face skip for v3d_chunk_faces_skip: the callback (NULL when nothing is hidden) and its context. */
typedef int (*v3d_face_skip_fn)(void *ctx, int x, int y, int z, int kind);
v3d_face_skip_fn gta2_view3d_props_skip(void **ctx);

/* A loose object as its sprite shows it this frame (stage 3): a sprite of
 * type 4 (a code object) or 5 (a map object) only, whose owner the caller
 * read with the checked guest read (gta2_view3d.m's obj_read). */
typedef struct {
    uint32_t obj;            /* the object (guest pointer, [sprite+8]) */
    int model;               /* its GTA2 model (kind), [obj+0x18] */
    float pos[3];            /* the sprite's place (blocks): the foot */
    float heading;           /* the sprite's heading (radians, the view's) */
    float alpha;             /* 1, or less while it fades out at the view's edge */
    float size[2];           /* its card as drawn (blocks): the image's opaque part, wide and high (spr_geom's billboard).
                              * A pickup's model is scaled to its kind's largest (g3o_spin_side, g3o_spin_scale); a
                              * traffic light hung past the reach hangs at its middle */
    float shade[3];          /* the card's light before its fade (rgb 0..1, the sprite's shade): a model with no
                              * prelight (the car mine) is lit so (g3o_object_lit) */
} v3d_obj_t;

/* GTA2's traffic light (Task 3, the junction code sub_004C3C70): a housing,
 * kind 0xAA (push 0xaa at 0x004C3D61), and its lamp bar, kind 0xFF (push 0xff
 * at 0x004C3DE2), 0.094 block ahead of it, its frame (549 red, 550 green, 551
 * amber) set by that code. */
#define V3D_SIGNAL_LAMP_KIND 255

/* A traffic light's lamp bar as its sprite shows it this frame. */
typedef struct {
    float pos[3];            /* the sprite's place (blocks) */
    float heading;           /* the sprite's heading (radians, the view's) */
    int frame;               /* its frame ([sprite+0x22]): 549 red, 550 green, 551 amber */
    uint8_t rgb[3];          /* its image's commonest colour (v3d_roof_rgb, from its texels) */
    int rgb_ok;              /* 0 when its texels were not at hand: the card stays */
    float alpha;             /* 1, or less while it fades out at the view's edge */
} v3d_lamp_t;

#ifdef __OBJC__
#import <Metal/Metal.h>
/* After the city's faces, in the same encoder: the placed props within far
 * blocks of the eye (the view's fog end), one instanced draw per model,
 * atomic and material: the solid materials only. A hung lamp (Task 11: a
 * lamp that cannot stand, GTA2's pole kept) is drawn as its model's head
 * alone, lit with its lamp tile's lid level; no arm, no pole, no shadow;
 * its matrix is the whole model's, so the model's 2dfx light lands on the
 * head. u is the city's U (ulen
 * bytes; its eye, fog, lid light levels and tint are the props' too). The
 * encoder's pipeline, depth state, cull mode, buffers 0-3, fragment buffers
 * 0-1, texture 0 and sampler 0 are then the props', for the caller to set
 * again. */
void gta2_view3d_props_draw(id<MTLRenderCommandEncoder> e, const float eye[3], const void *u, size_t ulen, float far);
/* The see-through materials of the props gta2_view3d_props_draw drew this
 * frame (a tree's leaves), blended far first, the depth tested and not
 * written: after the blob shadows (gta2_view3d_shadow_flush), so that a
 * shadow behind a crown does not darken its leaves (Task 10's review,
 * concern 5), and after the sprite cards' solid pass, so that a card behind
 * a crown does not show through them (the final review's Minor 2). Once a
 * frame: a second call does nothing; nothing at all with "3D objects" on
 * tiles. The encoder's state is then the props', as above. */
void gta2_view3d_props_draw_trans(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen);
/* The sprite pass's loose objects (draw_sprites, after the people, before
 * the cards): 1 when this frame can draw them (the option on, the cache and
 * the GPU ready), 0 the cards stay. u is the city's U (ulen bytes), map the
 * live map (NULL: none; the traffic lights then keep their cards). Also the
 * 5 s line under GTA2_3D_CHECK=props: the objects drawn, hidden and left as
 * cards a frame, the cards by model id. */
int gta2_view3d_props_objects_begin(const void *u, size_t ulen, const v3d_dmap_t *map);
/* A loose object drawn with its GTA III model, as the table's `object` line
 * for its model says: 1 drawn (its blob shadow queued: call it between
 * gta2_view3d_shadow_frame and gta2_view3d_shadow_flush), or hidden by the
 * table (the caller leaves its card out); 2 a decal: no model, the caller
 * lays the card flat on the ground; 0 the card stays (no line, the model or
 * its fit refused, the GPU failed). A pickup (the table's spin) is scaled
 * to its kind's largest card (o->size through g3o_spin_side: steady through
 * GTA2's spin frames) and lit by G3O_PICKUP_LIGHT; another object whose
 * model has no prelight (the car mine) is lit by its card's light
 * (o->shade); a traffic light whose
 * fit the reach refuses has its heads alone hung at its card's middle
 * (g3o_signal_hang: no pole, no shadow), its lamps lit as a fitted one's.
 * On 1 the encoder's pipeline, depth state,
 * cull mode, vertex buffers 0-3, fragment buffers 0-1, texture 0 and sampler
 * 0 are then the props'. */
int gta2_view3d_props_object(id<MTLRenderCommandEncoder> e, const v3d_obj_t *o);
/* A traffic light's lamp bar (kind V3D_SIGNAL_LAMP_KIND), after its housing
 * (gta2_view3d_props_object, the same frame): 2 drawn as GTA III's lit lamp
 * (the caller leaves its card out): the lamp its frame lights on the head
 * this frame drew for its housing, a lens-sized emissive disc in rgb, the
 * frame's colour; 1 with out the place its card moves to (the heads' middle,
 * a hair in front) when the housing was drawn but the lamp cannot be (a
 * frame not 549-551, no colour, no three lights); 0 when its housing kept its
 * card (the bar stays). On 2 out also takes the lit lens' centre, world blocks (the translation of g3o_signal_lamp's
 * matrix: the lens' dome, 0.01 in front of it), for a fitted and a hung head alike (the sky's glow, Task 7). On 2 the
 * encoder's state is the props', as above. */
int gta2_view3d_props_signal_lamp(id<MTLRenderCommandEncoder> e, const v3d_lamp_t *l, float out[3]);
#endif

#endif
