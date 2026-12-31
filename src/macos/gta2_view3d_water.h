/*
 * gta2_view3d_water.h - GTA2 in 3D: which faces of the city are water.
 *
 * Pure C: water is a lid at the ground level (z == 1.0, the floor) whose tile
 * is the base of one of the map's ANIM records (the game animates water by
 * that table, see gta2_view3d_tiles.h). Flat lids are never water: they are
 * drawn in the see-through passes, and "Tiles" must stay what it is today.
 */
#ifndef GTA2_VIEW3D_WATER_H
#define GTA2_VIEW3D_WATER_H

#include <stddef.h>
#include <stdint.h>
#include "gta2_view3d_map.h"
#include "gta2_view3d_tiles.h"

/* How many times the water texture repeats across one block: 1 = once, the size of GTA2's own water tile, so the
 * texture's scale matches the other lids. */
#define V3D_WATER_BLOCKS 1.0f
/* One scroll cycle in seconds: the spec's decision 3 pins the speed (slow, a swell, not a river). */
#define V3D_WATER_CYCLE_S 8.0
/* The water texture's brightness against the lids' shading: 1 = as the texture is; measured against the capture in Task 5. */
#define V3D_WATER_TONE 1.0f

/* Marks the base tile of each ANIM record in water (zeroed first). A record: u16 base, u8 rate, u8 repeat, u8 length,
 * u8 spare, u16 frames[length], back to back, no count. Returns the records; -1 for a record past len or a base >=
 * V3D_TILES, with water all 0. */
int v3d_anim_bases(const uint8_t *anim, size_t len, uint8_t water[V3D_TILES]);
/* The same from a GBMP file's ANIM chunk: 0 with nothing marked when there is none, -1 for a non-GBMP file or a chunk
 * that overruns (or a bad ANIM). Otherwise the records, as v3d_anim_bases. */
int v3d_anim_from_file(const uint8_t *gmp, size_t n, uint8_t water[V3D_TILES]);
/* 1 iff f is a non-flat lid at the ground (all four corners z == 1) whose tile is marked in water. */
int v3d_face_water(const v3d_face_t *f, const uint8_t water[V3D_TILES]);
/* Where in its scroll cycle the water is at this time: [0, 1). */
float v3d_water_phase(double seconds);

#ifdef __OBJC__
#import <Metal/Metal.h>
/* gta2_view3d_water.m, on the drawing thread inside the city's pass: 1 when "3D water" is "GTA III" and the cars'
 * cache (gta2_view3d_cars.h) holds water_old, after setting it as fragment texture 2 with the water's sampler (1:
 * repeating, linear mips, anisotropy 4, made once); 0 otherwise, and the water is drawn as its tiles. Each change of
 * that state is said once ("[3d] water: ..."). The texture is the cache's, valid until the next
 * gta2_view3d_cars_frame (the frame's command buffer keeps what it was given). */
int gta2_view3d_water_bind(id<MTLRenderCommandEncoder> e);
#endif

#endif
