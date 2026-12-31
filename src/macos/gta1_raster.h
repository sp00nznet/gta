/*
 * gta1_raster.h - GTA1's fills as spans (gta1_raster.c), drawn on the GPU
 * (gta1_gpu.m).
 */
#ifndef GTA1_RASTER_H
#define GTA1_RASTER_H
#include <stddef.h>
#include <stdint.h>

/* A row (or a column) of a fill. Pixel k of n, from (x, y) one step right
 * (or down) each, shows the texel at
 *
 *   u = bl + k * al + hi32(a0 + k * a),  v = bh + k * ah + hi32(b0 + k * b)
 *
 * (bytes, so mod 256) in the 64 KB page, through the shade table (its
 * colour at (lut & 0xFFFF00FF) | texel << 8): the fills' add/adc pairs
 * summed in closed form, so every pixel can be found on its own. Texel 0 is
 * left out unless `opaque`; `blend` mixes the colour with the pixel under it
 * through the table at `tab` (sub_00499B39). */
typedef struct {
    int32_t x, y;
    uint32_t n;
    uint8_t vertical, opaque, blend, bl, bh, al, ah;
    uint32_t a0, a, b0, b, page, lut, tab;
    /* For filtering only (the exact texel above never needs them): the
     * fractions of u and v are the high halves of a0 + k * a and b0 + k * b,
     * and the texels that belong with this one lie in umin..umax x
     * vmin..vmax of the page, the tile's 64 x 64 repeating (clamp 0) or the
     * sprite's rectangle ending at its edges (clamp 1). */
    uint8_t umin, umax, vmin, vmax, clamp;
} span_t;

/* gta1_gpu.m. gta1_gpu_wanted: a city frame is going to the GPU.
 * gta1_gpu_take: a fill's spans, in the order the game draws them; 1 when
 * the GPU draws them (the game's fill is skipped), 0 when the game's fill
 * must draw. gta1_gpu_missed: the game's own fill is about to draw. */
int gta1_gpu_wanted(void);
int gta1_gpu_checking(void);
int gta1_gpu_take(const span_t *s, size_t n, int fresh);
void gta1_gpu_missed(void);
void gta1_gpu_set(int on);
#endif
