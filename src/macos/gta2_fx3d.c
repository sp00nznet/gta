/* GTA III fire for GTA2's 3D view: frame classes and the engine particle pool.
 * See gta2_fx3d.h. */
#include "gta2_fx3d.h"

#include <string.h>

#include "gta2_cars3d.h"

static const struct { int lo, hi, kind; } ranges[] = {
    { 0x14, 0x24, G3FX_EXPLOSION },
    { 0x25, 0x28, G3FX_RING },
    { 0x29, 0x37, G3FX_EXPLOSION },
    { 0x38, 0x48, G3FX_EXPLOSION },
    { 0x49, 0x58, G3FX_JET },
    { 0x60, 0x6E, G3FX_SMOKE },
    { 0x7F, 0x82, G3FX_SPARK },
    { 0x93, 0xA2, G3FX_FIRE },
    { 0xA3, 0xAE, G3FX_SMOKE },     /* the rocket's trail (sub_0048DFC0), drawn as GTA III's smoke */
    { 0xAF, 0xBE, G3FX_ELECTRO },
    { 0xC6, 0xC8, G3FX_FLASH },
};

int g3fx_classify(int rel, int *phase, int *len)
{
    size_t i;
    for (i = 0; i < sizeof ranges / sizeof ranges[0]; i++) {
        if (rel >= ranges[i].lo && rel <= ranges[i].hi) {
            if (phase) *phase = rel - ranges[i].lo;
            if (len) *len = ranges[i].hi - ranges[i].lo + 1;
            return ranges[i].kind;
        }
    }
    if (phase) *phase = 0;
    if (len) *len = 0;
    return G3FX_NONE;
}

void g3fx_init(g3fx_pool_t *p)
{
    memset(p, 0, sizeof *p);
}

void g3fx_emit(g3fx_pool_t *p, int kind, const float pos[3], float now)
{
    g3fx_particle_t *s = NULL;
    uint32_t i;
    if (kind != G3FX_SMOKE && kind != G3FX_FIRE) return;
    for (i = 0; i < G3FX_POOL; i++) {
        if (p->p[i].kind == G3FX_NONE) { s = &p->p[i]; break; }
        /* the oldest: the smallest seq, counted from the newest so wrap-around is harmless */
        if (!s || p->seq - p->p[i].seq > p->seq - s->seq) s = &p->p[i];
    }
    if (s->kind != G3FX_NONE) p->replaced++;
    else p->nlive++;
    memset(s, 0, sizeof *s);
    s->kind = kind;
    s->seq = p->seq++;
    memcpy(s->origin, pos, sizeof s->origin);
    memcpy(s->pos, pos, sizeof s->pos);
    s->born = now;
    s->size = kind == G3FX_SMOKE ? G3FX_SMOKE_SIZE0 : G3FX_FIRE_SIZE0;
    s->alpha = kind == G3FX_SMOKE ? G3FX_SMOKE_ALPHA0 : G3FX_FIRE_ALPHA0;
}

void g3fx_step(g3fx_pool_t *p, float now)
{
    uint32_t i, n = 0;
    for (i = 0; i < G3FX_POOL; i++) {
        g3fx_particle_t *s = &p->p[i];
        float age, t;
        int smoke;
        if (s->kind == G3FX_NONE) continue;
        age = now - s->born;
        if (!(age >= 0.0f && age <= G3FX_LIFE)) {  /* dead, time went back, or NaN */
            s->kind = G3FX_NONE;
            continue;
        }
        smoke = s->kind == G3FX_SMOKE;
        t = age / G3FX_LIFE;
        s->t = t;
        s->pos[0] = s->origin[0];
        s->pos[1] = s->origin[1];
        s->pos[2] = s->origin[2] + (smoke ? G3FX_SMOKE_RISE : G3FX_FIRE_RISE) * age;
        s->size = smoke ? G3FX_SMOKE_SIZE0 + (G3FX_SMOKE_SIZE1 - G3FX_SMOKE_SIZE0) * t
                        : G3FX_FIRE_SIZE0 + (G3FX_FIRE_SIZE1 - G3FX_FIRE_SIZE0) * t;
        s->alpha = (smoke ? G3FX_SMOKE_ALPHA0 : G3FX_FIRE_ALPHA0) * (1.0f - t);
        n++;
    }
    p->nlive = n;
}

int g3fx_emit_rate(int state, int kind)
{
    switch (state) {
    case G3C_SMOKING: return kind == G3FX_SMOKE ? 6 : 0;
    case G3C_BURNING: return kind == G3FX_FIRE ? 10 : kind == G3FX_SMOKE ? 4 : 0;
    case G3C_WRECKED: return kind == G3FX_FIRE ? 8 : 0;
    default: return 0;
    }
}
