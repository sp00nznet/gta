/*
 * gta2_view3d_arrow.h - GTA2 in 3D: the mission arrows. Pure C and libm, no
 * Metal and no guest memory: gta2_view3d.m reads the game's arrows and the
 * colours of their sprites as the game draws them, and fills these; the
 * unit test does it from numbers.
 *
 * Units are blocks, x east, y south, z up, as the map's. Clip space is
 * Metal's (x right, y up, z 0..1), as v3d_cam_matrices gives it.
 *
 * The rules (Task 8 of the plan):
 *  - a target in view gets an arrow floating over it, its tip
 *    V3D_ARROW_LIFT blocks above the target, bobbing V3D_ARROW_BOB blocks at
 *    V3D_ARROW_BOB_HZ;
 *  - a target out of view gets an arrow on the screen's edge, pointing along
 *    the target's projected direction;
 *  - the colours are those of the game's own arrow sprites, each arrow its
 *    own (sub_004C82C0: a base sprite of the arrow's frame under every
 *    arrow, the gang's colour for the level's three; an overlay for colours
 *    1 to 3; the base's other remap for the flashing colour 5), and the
 *    brief's when those cannot be read.
 *
 * The game's addresses cited here are from GTA 2 Recompiled (MIT,
 * almost-drowned-rat, commit f0dbee9, docs/re/), each checked in this lift
 * (src/recomp/gen_gta2): see the arrows' section of gta2_view3d.m.
 */
#ifndef GTA2_VIEW3D_ARROW_H
#define GTA2_VIEW3D_ARROW_H

#include <stdint.h>
#include "gta2_view3d_spr.h"

#define V3D_ARROW_N 17               /* the manager's arrows (sub_004C7080: 0x11 of 0x7C bytes) */
#define V3D_ARROW_LIFT 1.2f          /* blocks from the target to the tip */
#define V3D_ARROW_BOB 0.1f           /* blocks */
#define V3D_ARROW_BOB_HZ 1.0f
#define V3D_ARROW_VERTS 48           /* the 3D arrow: a pyramid head (4 sides, its top) and a shaft (4 sides, its top) */
#define V3D_EDGE_VERTS 6             /* the edge arrow: its outline, then its fill */
#define V3D_EDGE_MARGIN 0.08f        /* of the screen's height, from each edge to the arrow's middle */
#define V3D_EDGE_SIZE 0.07f          /* of the screen's height, the arrow's length */

/* The tip's lift over the target at time t (seconds): V3D_ARROW_LIFT plus the bob. */
float v3d_arrow_lift(double t_s);

/* The target's clip coordinates through vp (column-major) and whether it is
 * in view: in front of the camera and inside the screen. */
int v3d_arrow_in_view(const float vp[16], const float p[3], float clip[4]);

/* The arrow over a target: its tip at `tip`, pointing down, `scale` times its
 * size, a face square to the camera's right (x, y; unit length), flat
 * colours shaded by face: the head (a pyramid) `head`, the shaft `body`.
 * Returns V3D_ARROW_VERTS. */
int v3d_arrow_3d(v3d_svert_t *o, const float tip[3], float scale, const float right[2], const float head[4],
                 const float body[4]);

/* The arrow on the screen's edge for a target out of view, from its clip
 * coordinates (any w: behind the camera too), on a W x H screen: a triangle
 * in clip space (z 0, w 1), its middle on the rectangle V3D_EDGE_MARGIN in
 * from the edges, along the target's direction from the screen's centre,
 * pointing that way; a dark outline under it. dir_out (unit, screen pixels
 * with y up) and at_out (clip x, y of its middle) if not NULL. Returns
 * V3D_EDGE_VERTS. */
int v3d_arrow_edge(v3d_svert_t *o, const float clip[4], float W, float H, const float rgba[4], float dir_out[2],
                   float at_out[2]);

/* The game's flash (sub_004C82C0, 0x004C82E8..0x004C8307): the remap 7 while
 * [[0x5E8108]] % 6 < 3, else the remap 2. */
int v3d_arrow_flash_on(uint32_t counter);

/* The colour that most of an image's texels show: argb texels (stride a
 * row), keyed[i] nonzero where the colour key cuts (may be NULL); texels cut,
 * under half alpha or near black (the outline, max channel under 0x30) left
 * out; 4-bit buckets a channel, the fullest bucket's mean. Returns the texels
 * in that bucket, 0 if none showed (rgb untouched). */
int v3d_arrow_dominant(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h,
                       float rgb[3]);

/* One arrow's sprites as last seen drawn (sub_004C82C0): the base by its
 * remap (0: remap 2, 1: remap 7), the overlay (colours 1..3). key: the
 * frame and colour they were drawn for (v3d_arrow_key); a sprite seen under
 * another key is not this arrow's now. state 0 unseen, 1 seen (rgb: its
 * texels' colour, v3d_arrow_dominant), -1 drawn but its texels could not be
 * read. */
typedef struct { float rgb[3]; int state; uint32_t key; } v3d_arrow_seen_t;
typedef struct { v3d_arrow_seen_t base[2], over; } v3d_arrow_cols_t;
/* The draw's inputs: the base sprite's frame (the word [arrow+0x24]) and the colour ([arrow+0x20]). */
uint32_t v3d_arrow_key(uint32_t frame, int code);
/* A sprite's colour as the 3D arrow shows it: the hue of the game's, its
 * brightest channel raised to 1 (the game draws the sprite at a vertex alpha
 * of 0x70 over the map, sub_004CBA50 with 1 and 0xE into sub_004CB050, so
 * the palette's colour is dim on its own; black stays black). */
void v3d_arrow_bright(const float rgb[3], float out[3]);

enum { V3D_ARROW_COL_NONE, V3D_ARROW_COL_GAME, V3D_ARROW_COL_BRIEF };
/* An arrow's colours, body and head, by its code ([arrow+0x20]: 1 yellow,
 * 2 red, 3 green, 4 mission, 5 flashing) and key, as the game draws it
 * (sub_004C82C0): the body the base sprite's, at remap 7 while
 * v3d_arrow_flash_on(counter) for code 5, else at remap 2; the head the
 * overlay's for codes 1..3, else the body's. Each brightened
 * (v3d_arrow_bright). A sprite drawn but not read gives the brief's colour:
 * FFD000, E02020, 20C040, FFD000, and for 5 FFD000 on and off at 2 Hz by t_s
 * (alpha 0 off). Returns V3D_ARROW_COL_GAME (all the game's),
 * V3D_ARROW_COL_BRIEF (one at least the brief's), or V3D_ARROW_COL_NONE (a
 * sprite not seen under this key yet: not drawn, body and head untouched). */
int v3d_arrow_colour(const v3d_arrow_cols_t *c, int code, uint32_t key, uint32_t counter, double t_s, float body[4],
                     float head[4]);

#endif
