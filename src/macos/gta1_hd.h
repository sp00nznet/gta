/*
 * gta1_hd.h - GTA1's block tiles dumped, and HD ones drawn in their place
 * (gta1_hd.m).
 */
#ifndef GTA1_HD_H
#define GTA1_HD_H
#include <stdint.h>

int gta1_hd_start(const char *hd_dir, const char *dump_dir);
int gta1_hd_on(void);
int gta1_hd_dumping(void);
/* A 64x64 tile (rows 256 apart) drawn with the shade table's 64 KB block and
 * shade: 0, or its HD slice + 1 | orientation << 12 | the HD tile's shade << 16. */
uint32_t gta1_hd_tile(void *mtl_device, const uint8_t *tile, const uint8_t *lut_block, uint8_t shade);
/* A sprite of w x h texels (rows 256 apart): 0, or its HD slice + 1 | its shade << 16. */
uint32_t gta1_hd_sprite(void *mtl_device, const uint8_t *px, int w, int h, const uint8_t *lut_block, uint8_t shade);
void *gta1_hd_texture(void);           /* id<MTLTexture>, a 2D array; nil before the first HD tile */
void gta1_hd_report(void);
#endif
