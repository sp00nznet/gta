#ifndef GTA2_GAMMA_H
#define GTA2_GAMMA_H
#include <stddef.h>
#include <stdint.h>

/* Display state, never guest/game state. All operations use the video thread. */
typedef struct {
    uint16_t ramp[3][256];
    uint32_t channels[3][256];
    uint32_t rgb565[65536];
    uint32_t *pixels;
    size_t capacity;
    int identity, rgb565_valid;
} gta2_gamma;

void gta2_gamma_init(gta2_gamma *gamma);
void gta2_gamma_destroy(gta2_gamma *gamma);
int gta2_gamma_set(gta2_gamma *gamma, const uint16_t ramp[3][256]);
/* Returns -1 on invalid input/allocation failure, 0 for an identity ramp,
 * or 1 with a tightly packed XRGB8888 replacement. Input is never written. */
int gta2_gamma_filter(gta2_gamma *gamma, const uint8_t **px, int w, int h,
                      int *pitch, int *bpp, const uint32_t *pal);

/* The 8-bit output per channel (red, green, blue) that gta2_gamma_filter
 * applies, for a presenter doing the same on the GPU. */
void gta2_gamma_table(const gta2_gamma *gamma, uint8_t out[3][256]);

/* Wire the DirectDraw interface and the GTA2-only presentation filter. */
void gta2_gamma_start(void);
/* The ramp the game set last (identity until it sets one). */
const gta2_gamma *gta2_gamma_current(void);
#endif
