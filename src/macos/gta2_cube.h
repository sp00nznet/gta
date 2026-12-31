#ifndef GTA2_CUBE_H
#define GTA2_CUBE_H

/* A .cube 3D LUT (Adobe/Resolve text form: LUT_3D_SIZE n, then n^3 lines of
 * r g b in 0..1, red fastest), read from path. 0 with *rgb (n^3 RGB triples,
 * the caller frees it) and *n; or -1 with *why, the reason (*rgb NULL). */
int gta2_cube_read(const char *path, float **rgb, int *n, const char **why);

#endif
