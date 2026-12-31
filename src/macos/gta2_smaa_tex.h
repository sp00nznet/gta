#ifndef GTA2_SMAA_TEX_H
#define GTA2_SMAA_TEX_H
#include <stdint.h>

/* SMAA's lookup textures (gta2_smaa_tex.c, ported from SMAA's scripts). */
#define GTA2_SMAA_AREA_W 160
#define GTA2_SMAA_AREA_H 560
#define GTA2_SMAA_SEARCH_W 64
#define GTA2_SMAA_SEARCH_H 16
/* The area texture, RG8, rows top first. all_offsets 0 makes only the
 * subsample-0 parts (all SMAA 1x reads) and leaves the rest 0. */
void gta2_smaa_area_tex(uint8_t out[GTA2_SMAA_AREA_W * GTA2_SMAA_AREA_H * 2], int all_offsets);
/* The search texture, R8, rows top first. */
void gta2_smaa_search_tex(uint8_t out[GTA2_SMAA_SEARCH_W * GTA2_SMAA_SEARCH_H]);

#endif
