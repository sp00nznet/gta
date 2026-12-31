/* The corona queue and brightness (see gta2_view3d_corona.h). Pure C. */
#include <string.h>
#include "gta2_view3d_corona.h"

void v3d_corona_clear(v3d_corona_queue_t *q) {
    memset(q->n, 0, sizeof q->n);
    q->lost = 0;
}

int v3d_corona_push(v3d_corona_queue_t *q, int slot, const v3d_corona_t *c) {
    if (slot < 0 || slot >= V3D_CORONA_TEX || q->n[slot] >= V3D_CORONA_MAX || !(c->intensity > 0)) {
        q->lost++;
        return -1;
    }
    q->c[slot][q->n[slot]++] = *c;
    return 0;
}

float v3d_corona_bright_ambient(float a) {
    if (!(a == a)) a = 1.0f;                               /* NaN: daylight */
    float b = 1.0f - a;
    if (b < V3D_CORONA_DAY) b = V3D_CORONA_DAY;
    return b > 1.0f ? 1.0f : b;
}
