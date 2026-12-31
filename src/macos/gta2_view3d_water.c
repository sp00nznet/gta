/* gta2_view3d_water.c - GTA2 in 3D: which faces are water. See gta2_view3d_water.h. */
#include <math.h>
#include <string.h>
#include "gta2_view3d_water.h"

int v3d_anim_bases(const uint8_t *anim, size_t len, uint8_t water[V3D_TILES]) {
    memset(water, 0, V3D_TILES);
    if (!anim && len) return -1;
    int n = 0;
    size_t at = 0;
    while (at + 6 <= len) {
        unsigned base = anim[at] | (unsigned)anim[at + 1] << 8;
        size_t rec = 6 + 2 * (size_t)anim[at + 4];
        if (base >= V3D_TILES || rec > len - at) { memset(water, 0, V3D_TILES); return -1; }
        water[base] = 1;
        n++;
        at += rec;
    }
    if (at != len) { memset(water, 0, V3D_TILES); return -1; }   /* a stub of a record at the end */
    return n;
}

int v3d_anim_from_file(const uint8_t *gmp, size_t n, uint8_t water[V3D_TILES]) {
    const uint8_t *a; size_t len;
    memset(water, 0, V3D_TILES);
    int r = v3d_gbmp_chunk(gmp, n, "ANIM", &a, &len);
    if (r != 0) return r < 0 ? -1 : 0;
    return v3d_anim_bases(a, len, water);
}

int v3d_face_water(const v3d_face_t *f, const uint8_t water[V3D_TILES]) {
    if (!f || f->kind != V3D_LID || f->flat || f->tile >= V3D_TILES || !water[f->tile]) return 0;
    for (int c = 0; c < 4; c++) if (f->p[c][2] != 1.0f) return 0;
    return 1;
}

float v3d_water_phase(double seconds) {
    return (float)(fmod(seconds, V3D_WATER_CYCLE_S) / V3D_WATER_CYCLE_S);
}
