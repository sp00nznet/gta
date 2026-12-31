/*
 * gta2_light_native.h - d3ddll's corner lighting (sub_00E02A80) in plain C,
 * bit for bit the lifted function (gta2_light_native.c).
 */
#ifndef GTA2_LIGHT_NATIVE_H
#define GTA2_LIGHT_NATIVE_H
#include <stdint.h>

/* At the top of the lifted sub_00E02A80 (tools/patch_gen_gta2.py): 1 when the
 * call was done here (registers, flags, memory and the return as the lifted
 * function leaves them), 0 to let the lifted code run it. */
int gta2_light_native(void);
/* On or off (GTA2_LIGHT_LIFTED=1 starts it off); for the test. */
void gta2_light_native_set(int on);
typedef struct { uint64_t calls, lifted, culled, added; } gta2_light_native_stats_t;
const gta2_light_native_stats_t *gta2_light_native_stats(void);
#endif
