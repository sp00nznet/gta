/* GTA2's display gamma, independent of the guest's drawing and logic.
 * A 16-bit DirectDraw ramp maps each 8-bit channel to a normalized output;
 * RGB565 uses the same bit expansion as SDL's RGB565 -> RGB888 conversion.
 * Identity frames retain their original pointer, format and pitch. */
#include "gta2_gamma.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void build_channels(gta2_gamma *g) {
    g->identity = 1;
    for (int c = 0; c < 3; c++)
        for (unsigned i = 0; i < 256; i++) {
            unsigned value = ((unsigned)g->ramp[c][i] + 128u) / 257u;
            g->channels[c][i] = value << (16 - 8 * c);
            if (value != i) g->identity = 0;
        }
    g->rgb565_valid = 0;
}

void gta2_gamma_init(gta2_gamma *g) {
    memset(g, 0, sizeof *g);
    for (int c = 0; c < 3; c++)
        for (unsigned i = 0; i < 256; i++) g->ramp[c][i] = (uint16_t)(i * 257u);
    build_channels(g);
}

void gta2_gamma_destroy(gta2_gamma *g) {
    free(g->pixels);
    g->pixels = NULL;
    g->capacity = 0;
}

int gta2_gamma_set(gta2_gamma *g, const uint16_t ramp[3][256]) {
    if (!memcmp(g->ramp, ramp, sizeof g->ramp)) return 0;
    memcpy(g->ramp, ramp, sizeof g->ramp);
    build_channels(g);
    return 1;
}

void gta2_gamma_table(const gta2_gamma *g, uint8_t out[3][256]) {
    for (int c = 0; c < 3; c++)
        for (int i = 0; i < 256; i++) out[c][i] = (uint8_t)(g->channels[c][i] >> (16 - 8 * c));
}

static uint32_t color(const gta2_gamma *g, uint32_t rgb) {
    return 0xFF000000u | g->channels[0][(rgb >> 16) & 255]
                       | g->channels[1][(rgb >> 8) & 255]
                       | g->channels[2][rgb & 255];
}

int gta2_gamma_filter(gta2_gamma *g, const uint8_t **px, int w, int h,
                      int *pitch, int *bpp, const uint32_t *pal) {
    if (!px || !*px || !pitch || !bpp || w <= 0 || h <= 0) return -1;
    if (*bpp != 8 && *bpp != 16 && *bpp != 32) return -1;
    size_t row = (size_t)w * (unsigned)(*bpp / 8);
    if (*pitch <= 0 || row > (size_t)*pitch || w > INT_MAX / 4) return -1;
    if ((size_t)h > SIZE_MAX / (size_t)w / sizeof(uint32_t)) return -1;
    if (g->identity) return 0;
    size_t count = (size_t)w * (size_t)h;
    if (count > g->capacity) {
        uint32_t *grown = realloc(g->pixels, count * sizeof *grown);
        if (!grown) return -1;
        g->pixels = grown;
        g->capacity = count;
    }
    if (*bpp == 16 && !g->rgb565_valid) {
        for (unsigned i = 0; i < 65536; i++) {
            unsigned r = i >> 11, green = (i >> 5) & 63, b = i & 31;
            uint32_t rgb = ((r << 3) | (r >> 2)) << 16
                         | ((green << 2) | (green >> 4)) << 8 | (b << 3) | (b >> 2);
            g->rgb565[i] = color(g, rgb);
        }
        g->rgb565_valid = 1;
    }
    for (int y = 0; y < h; y++) {
        const uint8_t *src = *px + (size_t)y * (size_t)*pitch;
        uint32_t *dst = g->pixels + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) {
            if (*bpp == 16) {
                uint16_t value;
                memcpy(&value, src + 2 * (size_t)x, sizeof value);
                dst[x] = g->rgb565[value];
            } else if (*bpp == 32) {
                uint32_t value;
                memcpy(&value, src + 4 * (size_t)x, sizeof value);
                dst[x] = color(g, value);
            } else {
                /* PALETTEENTRY layout is 0x00BBGGRR, as in screen.c. */
                uint32_t entry = pal ? pal[src[x]] : 0;
                uint32_t rgb = (entry & 255) << 16 | (entry & 0xFF00) | (entry >> 16 & 255);
                dst[x] = color(g, rgb);
            }
        }
    }
    *px = (const uint8_t *)g->pixels;
    *pitch = w * 4;
    *bpp = 32;
    return 1;
}
