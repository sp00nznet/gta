/*
 * gta2_view3d_tiles.c - GTA2 in 3D: the tiles' animation and HD texels.
 * See gta2_view3d_tiles.h.
 */
#include <string.h>
#include "gta2_view3d_tiles.h"

int v3d_tile_remap(const uint16_t *game, uint16_t out[V3D_TILES], int *bad) {
    int moved = 0, b = 0;
    for (int t = 0; t < V3D_TILES; t++) {
        uint16_t v = game ? game[t] : (uint16_t)t;
        if (v >= V3D_TILES) v = (uint16_t)t, b++;
        out[t] = v;
        moved += v != t && t < 992;                   /* 992..1023 the engine's own, 0 in the game's table */
    }
    if (bad) *bad = b;
    return moved;
}

void v3d_hd_texels(const uint8_t *rgba, int w, const uint8_t idx[64 * 64], int n, uint8_t *bgra) {
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            uint8_t *o = bgra + 4 * ((size_t)y * (size_t)n + (size_t)x);
            /* the image's square under this texel: [x0, x1) x [y0, y1), at least one texel */
            int x0 = x * w / n, x1 = (x + 1) * w / n, y0 = y * w / n, y1 = (y + 1) * w / n;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            uint32_t s[3] = { 0, 0, 0 }, k = 0;
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++) {
                    const uint8_t *p = rgba + 4 * ((size_t)j * (size_t)w + (size_t)i);
                    s[0] += p[0], s[1] += p[1], s[2] += p[2], k++;
                }
            o[0] = (uint8_t)((s[2] + k / 2) / k), o[1] = (uint8_t)((s[1] + k / 2) / k), o[2] = (uint8_t)((s[0] + k / 2) / k);
            o[3] = idx[(y * 64 / n) * 64 + x * 64 / n] ? 255 : 0;
        }
}

int v3d_hd_side(int scale) {
    if (scale != 2 && scale != 4 && scale != 8) return 0;
    int s = 64 * scale;
    return s > 256 ? 256 : s;
}
