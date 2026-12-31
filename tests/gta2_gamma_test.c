#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef GTA2_GAMMA_PURE_TEST
#include <SDL2/SDL.h>
#endif
#include "gta2_gamma.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
static gta2_gamma gamma_state;

int main(void) {
    gta2_gamma *g = &gamma_state;
    gta2_gamma_init(g);
    uint16_t identity[3][256], ramp[3][256];
    memcpy(identity, g->ramp, sizeof identity);
    for (int c = 0; c < 3; c++) {
        CHECK(identity[c][0] == 0);
        CHECK(identity[c][255] == 65535);
    }
    uint8_t padded[16] = { 0x00, 0xF8, 0xE0, 0x07, 0x55, 0x55, 0x55, 0x55,
                           0x1F, 0x00, 0xFF, 0xFF, 0xAA, 0xAA, 0xAA, 0xAA };
    uint8_t original[sizeof padded];
    memcpy(original, padded, sizeof padded);
    const uint8_t *pixels = padded;
    int pitch = 8, bpp = 16;
    CHECK(gta2_gamma_filter(g, &pixels, 2, 2, &pitch, &bpp, NULL) == 0);
    CHECK(pixels == padded && pitch == 8 && bpp == 16 && !g->pixels);

    /* Independent expected mapping: red always white, green always black,
     * blue inverted. This is deliberately not a single exposure multiplier. */
    for (int i = 0; i < 256; i++) {
        ramp[0][i] = 65535;
        ramp[1][i] = 0;
        ramp[2][i] = (uint16_t)((255 - i) * 257);
    }
    CHECK(gta2_gamma_set(g, ramp) == 1);
    CHECK(gta2_gamma_filter(g, &pixels, 2, 2, &pitch, &bpp, NULL) == 1);
    CHECK(pitch == 8 && bpp == 32 && pixels != padded);
    const uint32_t *out = (const uint32_t *)pixels;
    CHECK(out[0] == 0xFFFF00FF && out[1] == 0xFFFF00FF);
    CHECK(out[2] == 0xFFFF0000 && out[3] == 0xFFFF0000);
    CHECK(!memcmp(padded, original, sizeof padded));
    uint32_t *allocation = g->pixels;

    /* Unaligned 32-bit source and padded rows, including arbitrary alpha. */
    uint8_t storage[17] = {0};
    uint32_t rgb = 0x12345678;
    memcpy(storage + 1, &rgb, 4);
    memcpy(storage + 9, &rgb, 4);
    pixels = storage + 1; pitch = 8; bpp = 32;
    CHECK(gta2_gamma_filter(g, &pixels, 1, 2, &pitch, &bpp, NULL) == 1);
    out = (const uint32_t *)pixels;
    CHECK(out[0] == 0xFFFF0087 && out[1] == 0xFFFF0087);
    CHECK(g->pixels == allocation);

    uint32_t palette[256] = {0};
    palette[3] = 0x00785634;  /* PALETTEENTRY: R=0x34, G=0x56, B=0x78 */
    uint8_t indices[2] = {3, 0};
    pixels = indices; pitch = 2; bpp = 8;
    CHECK(gta2_gamma_filter(g, &pixels, 2, 1, &pitch, &bpp, palette) == 1);
    out = (const uint32_t *)pixels;
    CHECK(out[0] == 0xFFFF0087 && out[1] == 0xFFFF00FF);

#ifndef GTA2_GAMMA_PURE_TEST
    /* Exhaustive RGB565 decode comparison against SDL rather than another
     * copy of the renderer's bit expansion. Then apply a known curve. */
    uint16_t *all = malloc(65536 * sizeof *all);
    uint32_t *reference = malloc(65536 * sizeof *reference);
    CHECK(all && reference);
    if (!all || !reference) return 1;
    for (unsigned i = 0; i < 65536; i++) all[i] = (uint16_t)i;
    CHECK(SDL_ConvertPixels(256, 256, SDL_PIXELFORMAT_RGB565, all, 512,
                            SDL_PIXELFORMAT_ARGB8888, reference, 1024) == 0);
    for (int i = 0; i < 256; i++) {
        ramp[0][i] = (uint16_t)((255 - i) * 257);
        ramp[1][i] = (uint16_t)((i / 2) * 257);
        ramp[2][i] = (uint16_t)(i * 257);
    }
    gta2_gamma_set(g, ramp);
    pixels = (const uint8_t *)all; pitch = 512; bpp = 16;
    CHECK(gta2_gamma_filter(g, &pixels, 256, 256, &pitch, &bpp, NULL) == 1);
    out = (const uint32_t *)pixels;
    unsigned mismatches = 0;
    for (unsigned i = 0; i < 65536; i++) {
        unsigned r = 255 - ((reference[i] >> 16) & 255);
        unsigned green = ((reference[i] >> 8) & 255) / 2;
        uint32_t expected = 0xFF000000u | r << 16 | green << 8 | (reference[i] & 255);
        if (out[i] != expected) mismatches++;
        CHECK(all[i] == i);
    }
    CHECK(mismatches == 0);
    if (mismatches) fprintf(stderr, "%u RGB565 mismatches against SDL\n", mismatches);
    free(all); free(reference);
#endif

    CHECK(gta2_gamma_set(g, ramp) == 0); /* unchanged ramp, no rebuild */
    CHECK(gta2_gamma_set(g, identity) == 1);
    pixels = padded; pitch = 8; bpp = 16;
    CHECK(gta2_gamma_filter(g, &pixels, 2, 2, &pitch, &bpp, NULL) == 0);
    CHECK(pixels == padded && pitch == 8 && bpp == 16);
    CHECK(gta2_gamma_filter(g, &pixels, INT_MAX, INT_MAX, &pitch, &bpp, NULL) == -1);
    CHECK(gta2_gamma_filter(g, &pixels, 2, -1, &pitch, &bpp, NULL) == -1);
    pitch = 1;
    CHECK(gta2_gamma_filter(g, &pixels, 2, 2, &pitch, &bpp, NULL) == -1);
    CHECK(gta2_gamma_filter(g, NULL, 2, 2, &pitch, &bpp, NULL) == -1);
    CHECK(!memcmp(padded, original, sizeof padded));
    gta2_gamma_destroy(g);
    printf("gamma pixels: %s\n", failures ? "FAIL" : "PASS");
    return !!failures;
}
