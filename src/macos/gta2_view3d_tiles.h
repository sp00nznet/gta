/*
 * gta2_view3d_tiles.h - GTA2 in 3D: which tile each face shows now (the
 * game's tile animation) and an HD pack's tiles for the 3D tile array.
 *
 * Pure C, no guest memory and no Metal (gta2_view3d.m reads the game's
 * table and the pack's images and hands them here), so it links into its
 * unit test alone (tests/gta2_view3d_tiles_test.c).
 *
 * The animation, from GTA 2 Recompiled (MIT, commit f0dbee9, docs/re/),
 * CHECKED in the lift (src/recomp/gen_gta2): the style object [0x670684]
 * keeps at +0x40 a table of 1024 words, one per tile, made by sub_004BF7B0
 * as tile i -> i for 0..991 and 0 for 992..1023 (0x004BF7F1..0x004BF833).
 * The map's ANIM chunk is read by sub_00464670 (into [map+0x340]) and
 * parsed by sub_00464550: each record (base tile u16, frame rate u8,
 * repeat u8, length u8, a spare byte, then the frames' tiles u16) goes to
 * sub_004C3470, which takes an animation object from [0x671C0C]'s free list
 * (sub_004C3380) and fills it (sub_004C32A0: +0 frame, +2 last frame, +4
 * rate, +6 repeat, +0xC the record, +0x10 the base tile). Each tick
 * sub_004C3300 counts +0xA down and steps the frame; sub_004C3260 then
 * writes the frame's tile over the base's entry: sub_004BF770,
 * [[style+0x40] + 2 * base] = tile. Every face drawer looks its tile up
 * there before drawing (sub_004BF6B0, e.g. the side drawer at 0x0046C78F,
 * the lid drawer at 0x0046E09C). So that table is the animation's state:
 * the 3D view draws face tile t as table[t], as the game does.
 */
#ifndef GTA2_VIEW3D_TILES_H
#define GTA2_VIEW3D_TILES_H

#include <stdint.h>

#define V3D_TILES 1024

/* The tile each map tile is drawn as, from the game's table (V3D_TILES
 * words). An entry past 1023 (never written by the game) is left as the tile
 * itself and counted in *bad. Returns how many of the map's tiles (0..991)
 * are drawn as another one now (0: nothing animated this frame). */
int v3d_tile_remap(const uint16_t *game, uint16_t out[V3D_TILES], int *bad);

/* HD tiles: an HD pack image of tile t (gta2_hd.c, R G B A, w x w texels,
 * w = 64 * the pack's scale) into the 3D view's HD array, n x n BGRA8.
 * The colours are the image's: averaged over each output texel's square of
 * the image when the image is larger than n, repeated when smaller. The
 * alpha is the original tile's own: 0 where its index (idx, 64 x 64) is 0,
 * the texels the flat faces cut, as the original array has it; so an HD
 * tile never cuts other texels than the original (the 2D path keeps the
 * original's alpha too, gta2_hd_texture). */
void v3d_hd_texels(const uint8_t *rgba, int w, const uint8_t idx[64 * 64], int n, uint8_t *bgra);

/* The HD array's side for a pack of the largest scale `scale` (2, 4 or 8):
 * 64 * scale, held at 256 (a full 1024-tile array of 256 x 256 BGRA8 with
 * its mip levels is about 350 MB; an 8x pack's 512 x 512 would be four
 * times that). 0 for no HD. */
int v3d_hd_side(int scale);

#endif
