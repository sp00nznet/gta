#ifndef GTA2_SMAA_H
#define GTA2_SMAA_H

/* SMAA 1x (gta2_smaa.m). Pipelines and lookup textures on this device: 0, or -1. */
int gta2_smaa_init(void *device);
/* Encodes SMAA into cmdbuf (an id<MTLCommandBuffer> with no encoder open):
 * color (BGRA8, as shown before the display table) anti-aliased into out,
 * a render target of the same size (BGRA8Unorm). 0, or -1. */
int gta2_smaa_encode(void *cmdbuf, void *color, void *out);
/* The frame-sized work textures let go (SMAA turned off): the next encode makes
 * them again. Pipelines and lookup textures stay. */
void gta2_smaa_release(void);

#endif
