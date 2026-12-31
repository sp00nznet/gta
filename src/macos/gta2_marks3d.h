/* GTA III's mission arrow and zone cylinder, and the radar's textures, for
 * GTA2's 3D view: the loader of the marks cache (g3marks 1, written by
 * tools/gta3_xbox_marks.py from the user's own GTA III Xbox disc; the layout is
 * in tools/gta3_xbox/cache.py). The models are the cars' .g3m v1, read by
 * g3c_model_load; the textures are textures.bin, found by name. Pure C, no
 * game data, no drawing. Every piece is optional: a cache missing some still
 * opens, and g3k_missing says what it lacks. */
#ifndef GTA2_MARKS3D_H
#define GTA2_MARKS3D_H

#include <stddef.h>

#include "gta2_cars3d.h"

/* the textures, by their names in textures.bin: zonewhite64, radardisc, radar_centre, radar_north */
enum { G3K_TEX_ZONE, G3K_TEX_DISC, G3K_TEX_CENTRE, G3K_TEX_NORTH, G3K_TEXS };

typedef struct {
    char sha256[65];                /* the disc image's, from index.txt */
    int have_arrow, have_cyl;       /* the models "arrow" and "zonecylb" loaded */
    g3c_model_t arrow, cyl;
    g3t_set_t tex;                  /* textures.bin as read */
    int tex_index[G3K_TEXS];        /* into tex.textures, -1 for one the cache lacks */
} g3k_cache_t;

/* 0 ok (also when pieces are missing: see g3k_missing), -1 with the reason in why when
 * there is no usable index.txt or textures.bin or the version is not 1. On -1 nothing is
 * held. why may be NULL or n 0. */
int g3k_open(g3k_cache_t *c, const char *dir, char *why, size_t n);
void g3k_close(g3k_cache_t *c);                     /* frees everything; safe twice */
/* Writes the names of what is absent ("arrow, radardisc") into out and returns how many
 * (0: out is ""). */
int g3k_missing(const g3k_cache_t *c, char *out, size_t n);

#endif
