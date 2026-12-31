/* One reader for textures.bin (the converter's G3TX v1), shared by the GTA III
 * cars, people and props loaders for GTA2's 3D view. Pure C, no GPU. */
#ifndef GTA2_G3TEX_H
#define GTA2_G3TEX_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    char name[32];
    uint32_t format;                /* 0 BGRA8, 1 BC1, 2 BC2, 3 BC3 */
    uint16_t w, h, mips, flags;     /* flags bit 0: has alpha */
    uint32_t bytes;
    const uint8_t *data;            /* every mip, largest first; owned by the set */
} g3c_texture_t;

typedef struct {
    uint32_t ntextures;
    g3c_texture_t *textures;
    uint8_t *blob;                  /* textures.bin as read; textures[].data points in */
} g3t_set_t;

/* 0 ok, -1 with the reason in why (why may be NULL or n 0). On -1 *s is empty
 * and nothing is left allocated. */
int g3t_load(g3t_set_t *s, const char *dir, char *why, size_t n);
/* Frees the set and empties it; safe on an empty or already freed set. */
void g3t_free(g3t_set_t *s);

#endif
