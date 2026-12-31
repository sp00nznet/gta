/* GTA3 shots for GTA2's 3D view: the axis, the ribbon, the mean colour, the
 * bullets' kinds, the table of followed particles, the flash's owner and the
 * weapon's muzzle, and the textures each kind needs. See gta2_shots3d.h. */
#include "gta2_shots3d.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "gta2_fx3d.h"

const char *const g3sh_tex_name[G3SH_TEXS] = {
    "gunflash1", "gunflash2", "gunflash3", "gunflash4", "streek", "white", "coronastar", "bullethitsmoke",
};

int g3sh_axis(const float corner[4][3], float axis[3], float *len, float *wid)
{
    float dx = corner[3][0] - corner[0][0], dy = corner[3][1] - corner[0][1];
    float l = sqrtf(dx * dx + dy * dy);
    float wx = corner[1][0] - corner[0][0], wy = corner[1][1] - corner[0][1];
    *wid = sqrtf(wx * wx + wy * wy);
    if (!(l >= 1e-6f)) {                            /* degenerate (or NaN): no direction to take */
        axis[0] = 1, axis[1] = 0, axis[2] = 0;
        *len = 0;
        return -1;
    }
    axis[0] = dx / l, axis[1] = dy / l, axis[2] = 0;
    *len = l;
    return 0;
}

static void cross3(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}
static float len3(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

void g3sh_ribbon(const float a[3], const float b[3], float width, const float eye[3], const float right[3],
                 float out[4][3])
{
    float d[3], mid[3], to_eye[3], c[3], s[3], t[3], l;
    int k;
    for (k = 0; k < 3; k++) {
        d[k] = b[k] - a[k];
        mid[k] = 0.5f * (a[k] + b[k]);
        to_eye[k] = eye[k] - mid[k];
    }
    cross3(d, to_eye, c);
    l = len3(c);
    if (l >= 1e-6f && (d[0] != 0 || d[1] != 0 || d[2] != 0)) {
        for (k = 0; k < 3; k++) {
            s[k] = c[k] / l * 0.5f * width;
            out[0][k] = a[k] - s[k];
            out[1][k] = a[k] + s[k];
            out[2][k] = b[k] + s[k];
            out[3][k] = b[k] - s[k];
        }
        return;
    }
    /* end-on or of no length: a square facing the eye, across right */
    cross3(right, to_eye, c);
    l = len3(c);
    if (!(l >= 1e-6f)) {                            /* the eye at mid (or along right): the axis least along right */
        float ax[3] = { 0, 0, 0 };
        int m = 0;
        for (k = 1; k < 3; k++)
            if (fabsf(right[k]) < fabsf(right[m])) m = k;
        ax[m] = 1;
        cross3(right, ax, c);
        l = len3(c);
    }
    for (k = 0; k < 3; k++) {
        s[k] = right[k] * 0.5f * width;
        t[k] = l >= 1e-6f ? c[k] / l * 0.5f * width : 0;
        out[0][k] = mid[k] - s[k] - t[k];
        out[1][k] = mid[k] + s[k] - t[k];
        out[2][k] = mid[k] + s[k] + t[k];
        out[3][k] = mid[k] - s[k] + t[k];
    }
}

void g3sh_electro_ends(const float pos[3], const float axis[3], float len, float wid, float a[3], float b[3])
{
    float lift = 0.5f * wid + G3SH_LIFT;           /* the ribbon's half width faces the eye at most: above the street */
    int k;
    for (k = 0; k < 3; k++) {
        a[k] = pos[k] - axis[k] * 0.5f * len;
        b[k] = pos[k] + axis[k] * 0.5f * len;
    }
    a[2] += lift, b[2] += lift;
}

int g3sh_mean_rgb(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h, float rgb[3])
{
    uint64_t sum[3] = { 0, 0, 0 };
    int n = 0, x, y;
    if (!argb || w <= 0 || h <= 0) return 0;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            size_t i = (size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x);
            uint32_t p = argb[i];
            if ((keyed && keyed[i]) || p >> 24 < 0x80) continue;
            sum[0] += p >> 16 & 0xFF, sum[1] += p >> 8 & 0xFF, sum[2] += p & 0xFF;
            n++;
        }
    if (!n) return 0;
    for (x = 0; x < 3; x++) rgb[x] = (float)((double)sum[x] / (double)n / 255.0);
    return n;
}

int g3sh_bullet_kind(int obj_kind)
{
    return obj_kind == G3SH_KIND_MG || obj_kind == G3SH_KIND_PISTOL;
}

void g3sh_track_init(g3sh_track_t *t)
{
    memset(t, 0, sizeof *t);
}

const g3sh_slot_t *g3sh_track_note(g3sh_track_t *t, uint32_t addr, int cls, int rel, const float pos[3], uint32_t tick, int *born)
{
    g3sh_slot_t *s = NULL, *free_s = NULL, *old = NULL;
    int i, k;
    for (i = 0; i < G3SH_TRACK; i++) {
        g3sh_slot_t *c = &t->s[i];
        if (!c->used) {
            if (!free_s) free_s = c;
            continue;
        }
        if (c->addr == addr) { s = c; break; }
        if (!old || tick - c->tick > tick - old->tick) old = c;   /* the least recently seen, the first on a tie */
    }
    if (s && s->cls == cls && rel >= s->rel && tick - s->tick <= G3SH_STALE) {   /* the same particle */
        *born = 0;
        if (tick != s->tick) {                      /* a later tick: its move since the last tick's first sighting */
            for (k = 0; k < 3; k++) s->motion[k] = pos[k] - s->pos[k], s->pos[k] = pos[k];
            s->has_motion = 1, s->rel = rel, s->tick = tick;
        }
        return s;
    }
    if (!s) {
        s = free_s;
        if (!s) s = old, t->replaced++;              /* full: the least recently seen gives way */
    }
    if (s->used && s->cls == G3FX_BULLET) {          /* a bullet's slot reborn or replaced: its end kept */
        g3sh_end_t *e = &t->ends[t->nends++ % G3SH_ENDS];
        for (k = 0; k < 3; k++) e->pos[k] = s->pos[k];
        e->tick = s->tick;
    }
    memset(s, 0, sizeof *s);
    s->addr = addr, s->tick0 = s->tick = tick, s->cls = cls, s->rel = rel, s->used = 1;
    for (k = 0; k < 3; k++) s->pos[k] = pos[k];
    *born = 1;
    return s;
}

void g3sh_track_age(g3sh_track_t *t, uint32_t tick)
{
    int i;
    for (i = 0; i < G3SH_TRACK; i++)
        if (t->s[i].used && tick - t->s[i].tick > G3SH_STALE) t->s[i].used = 0;
}

static int end_near(const float a[3], uint32_t at, const float p[3], float within, uint32_t tick)
{
    float dx = a[0] - p[0], dy = a[1] - p[1];
    return tick - at <= G3SH_END_TICKS && dx * dx + dy * dy <= within * within;   /* at after tick wraps: far */
}

int g3sh_track_bullet_end(const g3sh_track_t *t, const float p[3], float within, uint32_t tick)
{
    uint32_t i, n = t->nends < G3SH_ENDS ? t->nends : G3SH_ENDS;
    for (i = 0; i < G3SH_TRACK; i++) {
        const g3sh_slot_t *s = &t->s[i];
        if (s->used && s->cls == G3FX_BULLET && end_near(s->pos, s->tick, p, within, tick)) return 1;
    }
    for (i = 0; i < n; i++)
        if (end_near(t->ends[i].pos, t->ends[i].tick, p, within, tick)) return 1;
    return 0;
}

static int group_root(int group[], int i)
{
    int r = i;
    while (group[r] != r) r = group[r];
    while (group[i] != r) {                          /* the path shortened */
        int up = group[i];
        group[i] = r, i = up;
    }
    return r;
}

int g3sh_groups(const float (*p)[3], int n, float within, int group[])
{
    int i, j, count = 0;
    float w2 = within * within;
    for (i = 0; i < n; i++) group[i] = i;
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++) {
            float dx = p[i][0] - p[j][0], dy = p[i][1] - p[j][1], dz = p[i][2] - p[j][2];
            if (dx * dx + dy * dy + dz * dz < w2) {
                int a = group_root(group, i), b = group_root(group, j);
                if (a < b) group[b] = a;             /* the lower index is the root: each group's first point */
                else if (b < a) group[a] = b;
            }
        }
    for (i = 0; i < n; i++) {
        group[i] = group_root(group, i);
        count += group[i] == i;
    }
    return count;
}

void g3sh_puffs_init(g3sh_puffs_t *q)
{
    memset(q, 0, sizeof *q);
}

void g3sh_puff_emit(g3sh_puffs_t *q, const float pos[3], float now)
{
    g3sh_puff_t *p = NULL;
    int i, k;
    for (i = 0; i < G3SH_PUFFS && !p; i++)
        if (!q->p[i].live) p = &q->p[i];
    if (!p) {                                        /* full: the oldest gives way */
        p = &q->p[0];
        for (i = 1; i < G3SH_PUFFS; i++)
            if (q->p[i].seq < p->seq) p = &q->p[i];
        q->replaced++;
    } else q->nlive++;
    memset(p, 0, sizeof *p);
    for (k = 0; k < 3; k++) p->pos[k] = pos[k];
    p->born = now, p->size = G3SH_PUFF_SIZE0, p->alpha = G3SH_PUFF_ALPHA0, p->seq = ++q->seq, p->live = 1;
}

void g3sh_puffs_step(g3sh_puffs_t *q, float now)
{
    int i;
    for (i = 0; i < G3SH_PUFFS; i++) {
        g3sh_puff_t *p = &q->p[i];
        float t;
        if (!p->live) continue;
        t = (now - p->born) / G3SH_PUFF_LIFE;
        if (!(t >= 0 && t <= 1)) {                   /* past its life, or time went back */
            p->live = 0, q->nlive--;
            continue;
        }
        p->t = t;
        p->size = G3SH_PUFF_SIZE0 + (G3SH_PUFF_SIZE1 - G3SH_PUFF_SIZE0) * t;
        p->alpha = G3SH_PUFF_ALPHA0 * (1 - t);
    }
}

int g3sh_flash_pick(uint32_t addr, uint32_t tick0)
{
    uint32_t x = addr * 2654435761u ^ (tick0 + 0x9E3779B9u) * 0x85EBCA6Bu;   /* the same mix as the effects' hash01 */
    x ^= x >> 16, x *= 0x7FEB352Du, x ^= x >> 15, x *= 0x846CA68Bu, x ^= x >> 16;
    return (int)((x >> 8) * 4u >> 24);                  /* the top two of its 24 bits' range: 0..3 */
}

void g3sh_seen_init(g3sh_seen_t *s)
{
    memset(s, 0, sizeof *s);
}

void g3sh_seen_note(g3sh_seen_t *s, uint32_t tick)
{
    if (s->n && s->t[(s->n - 1) % G3SH_SEEN] == tick) return;
    s->t[s->n % G3SH_SEEN] = tick;
    s->n++;
}

int g3sh_seen_has(const g3sh_seen_t *s, uint32_t tick)
{
    uint32_t i, n = s->n < G3SH_SEEN ? s->n : G3SH_SEEN;
    for (i = 0; i < n; i++)
        if (s->t[i] == tick) return 1;
    return 0;
}

int g3sh_flash_first(int phase, uint32_t tick, uint32_t tick0, const g3sh_seen_t *seen)
{
    int k;
    if (tick != tick0) return 0;
    for (k = 1; k <= phase; k++)
        if (g3sh_seen_has(seen, tick - (uint32_t)k)) return 0;
    return 1;
}

int g3sh_flash_owner(const g3sh_ped_t *p, int n, const float flash[3], const float axis[3])
{
    float bx = flash[0] - G3SH_FLASH_AHEAD * axis[0], by = flash[1] - G3SH_FLASH_AHEAD * axis[1];
    float best = G3SH_OWNER_TOL;
    int i, at = -1;
    for (i = 0; p && i < n; i++) {
        float d = hypotf(p[i].pos[0] - bx, p[i].pos[1] - by);
        if (d <= best && (at < 0 || d < best)) best = d, at = i;
    }
    return at;
}

int g3sh_muzzle(const float m[12], const float muzzle[3], const float lo[3], const float hi[3], float pos[3], float dir[3])
{
    float side[3], d[3], l, sign;
    int i, k = 0;
    for (i = 0; i < 3; i++) pos[i] = m[i * 4] * muzzle[0] + m[i * 4 + 1] * muzzle[1] + m[i * 4 + 2] * muzzle[2] + m[i * 4 + 3];
    for (i = 0; i < 3; i++) side[i] = hi[i] - lo[i];
    for (i = 1; i < 3; i++) if (side[i] > side[k]) k = i;
    sign = fabsf(hi[k]) >= fabsf(lo[k]) ? 1.0f : -1.0f;
    for (i = 0; i < 3; i++) d[i] = sign * m[i * 4 + k];
    l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (!(l >= 1e-9f)) return -1;                   /* a flat matrix (or NaN): no axis */
    for (i = 0; i < 3; i++) dir[i] = d[i] / l;
    return 0;
}

int g3sh_have(const int tex[G3SH_TEXS], int kind)
{
    switch (kind) {
    case G3FX_JET: return 1;
    case G3FX_ELECTRO: return tex[G3SH_STREEK] >= 0 && tex[G3SH_CORONASTAR] >= 0;
    case G3FX_BULLET: return tex[G3SH_STREEK] >= 0;
    case G3FX_SPARK: return tex[G3SH_STREEK] >= 0 && tex[G3SH_WHITE] >= 0;
    case G3FX_FLASH:
        return tex[G3SH_GUNFLASH1] >= 0 && tex[G3SH_GUNFLASH2] >= 0 && tex[G3SH_GUNFLASH3] >= 0 && tex[G3SH_GUNFLASH4] >= 0;
    default: return 0;
    }
}
