/* gta2_fps_angle.h: the rotation blend of --fps's extra frames. */
#include <stdio.h>
#include "gta2_fps_angle.h"

static int fails;
static void expect(uint16_t p, uint16_t c, float t, int want, const char *what) {
    int got = gta2_fps_blend_angle(p, c, t);
    if (got != want) { fprintf(stderr, "FAIL %s: %u -> %u at %.2f gave %d, want %d\n", what, p, c, t, got, want); fails++; }
}
int main(void) {
    expect(612, 564, 0.25f, 600, "turning left");
    expect(564, 612, 0.5f, 588, "turning right");
    expect(1430, 10, 0.5f, 0, "across zero, up");          /* +20 the short way: 1440 = 0 */
    expect(1430, 10, 0.25f, 1435, "across zero, up, before it");
    expect(10, 1430, 0.5f, 0, "across zero, down");
    expect(10, 1430, 0.75f, 1435, "across zero, down, past it");
    expect(0, 0, 0.5f, 0, "still");
    expect(100, 100, 0.9f, 100, "still, late");
    expect(0, 359, 1.0f, 359, "just under a quarter turn");
    expect(0, 360, 0.5f, -1, "a quarter turn: a cut");
    expect(0, 1080, 0.5f, -1, "a quarter turn back across zero: a cut");
    expect(200, 920, 0.5f, -1, "half a turn: a cut");
    expect(700, 660, 0.0f, 700, "the tick before");
    expect(700, 660, 1.0f, 660, "the tick");
    for (int p = 0; p < 1440; p += 7)
        for (int d = -359; d <= 359; d += 13) {
            int c = (p + d + 1440) % 1440;
            for (int k = 0; k <= 4; k++) {
                int a = gta2_fps_blend_angle((uint16_t)p, (uint16_t)c, (float)k / 4);
                if (a < 0 || a >= 1440) { fprintf(stderr, "FAIL range %d %d\n", p, c); fails++; continue; }
                int off = (a - p + 1440) % 1440;                  /* how far it went, the same way as d */
                if (off > 720) off -= 1440;
                int lo = d < 0 ? d : 0, hi = d < 0 ? 0 : d;
                if (off < lo || off > hi) { fprintf(stderr, "FAIL path %d -> %d at %d/4: %d\n", p, c, k, a); fails++; }
            }
        }
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
