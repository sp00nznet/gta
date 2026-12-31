#ifndef GTA2_FPS_ANGLE_H
#define GTA2_FPS_ANGLE_H
#include <stdint.h>

/* GTA2's Ang16 runs 0..1439 for a turn (the game wraps it at 0x00401C19).
 * The angle between two ticks' prev and cur at t in [0, 1], the short way
 * round. A turn of a quarter or more in one tick is a cut (a respawn, a new
 * sprite in an old slot): no blend, -1. */
static inline int gta2_fps_blend_angle(uint16_t prev, uint16_t cur, float t) {
    int d = (int)cur - (int)prev;
    if (d > 720) d -= 1440;
    if (d < -720) d += 1440;
    if (d <= -360 || d >= 360) return -1;
    int a = (int)prev + (int)((float)d * t);
    return a < 0 ? a + 1440 : a >= 1440 ? a - 1440 : a;
}
#endif
