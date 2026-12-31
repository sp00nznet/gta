/* gta2_view3d_live.c: the live camera's target and the widened render rectangle of GTA2 in 3D. See the header. */
#include <math.h>
#include <string.h>
#include "gta2_view3d_live.h"

const uint32_t v3d_rect_off[V3D_RECT_WORDS] = { 0x78, 0x7C, 0x80, 0x84, 0x20, 0x24, 0x28, 0x2C };

static int32_t clampi(int64_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : (int32_t)v; }

void v3d_rect_widen(const int32_t view[4], const int32_t margin[4], float f, int32_t lo, int32_t hi,
                    int32_t out_view[4], int32_t out_margin[4]) {
    for (int a = 0; a < 2; a++) {                        /* x, then y */
        int64_t v0 = view[2 * a], v1 = view[2 * a + 1];
        int64_t c2 = v0 + v1;                            /* twice the centre */
        int64_t half2 = (int64_t)llround((double)(v1 - v0) * (double)f);   /* twice the new half-width */
        int32_t n0 = clampi((c2 - half2) / 2, lo, hi), n1 = clampi((c2 + half2) / 2, lo, hi);
        out_view[2 * a] = n0, out_view[2 * a + 1] = n1;
        /* the game's margins: margin x0 = view x0 - m, margin x1 = view x1 + m */
        out_margin[2 * a] = (int32_t)((int64_t)n0 - (v0 - margin[2 * a]));
        out_margin[2 * a + 1] = (int32_t)((int64_t)n1 + (margin[2 * a + 1] - v1));
    }
}

int v3d_rect_hold(v3d_rect_hold_t *h, uint32_t *cam, float f, int32_t lo, int32_t hi) {
    if (h->held || !cam || !(f > 1.0f)) return 0;
    int32_t view[4], margin[4], nv[4], nm[4];
    for (int i = 0; i < V3D_RECT_WORDS; i++) h->saved[i] = cam[v3d_rect_off[i] / 4];
    for (int i = 0; i < 4; i++) view[i] = (int32_t)h->saved[i], margin[i] = (int32_t)h->saved[4 + i];
    v3d_rect_widen(view, margin, f, lo, hi, nv, nm);
    for (int i = 0; i < 4; i++) h->put[i] = (uint32_t)nv[i], h->put[4 + i] = (uint32_t)nm[i];
    for (int i = 0; i < V3D_RECT_WORDS; i++) cam[v3d_rect_off[i] / 4] = h->put[i];
    h->cam = cam, h->held = 1;
    return 1;
}

int v3d_rect_release(v3d_rect_hold_t *h) {
    if (!h->held) return 0;
    int changed = 0;
    for (int i = 0; i < V3D_RECT_WORDS; i++) {
        uint32_t *w = &h->cam[v3d_rect_off[i] / 4];
        if (*w == h->put[i]) *w = h->saved[i];
        else changed++;
    }
    h->held = 0, h->cam = NULL;
    return changed;
}

int v3d_rect_frame_begin(v3d_rect_hold_t *h, int drawing, uint32_t *cam, float f, int32_t lo, int32_t hi) {
    int stale = h->held ? v3d_rect_release(h) : -1;
    if (drawing && cam) v3d_rect_hold(h, cam, f, lo, hi);
    return stale;
}
int v3d_rect_frame_end(v3d_rect_hold_t *h) { return h->held ? v3d_rect_release(h) : -1; }

float v3d_fade_alpha(const float rect[4], float x, float y, float fx, float fy, float band) {
    if (x < rect[0] || x > rect[1] || y < rect[2] || y > rect[3]) return 0;
    float l = hypotf(fx, fy);
    if (l < 1e-6f || !(band > 0)) return 1;
    fx /= l, fy /= l;
    float t = INFINITY;                                  /* the way out, going along (fx, fy) */
    if (fx > 1e-6f) t = fminf(t, (rect[1] - x) / fx);
    if (fx < -1e-6f) t = fminf(t, (rect[0] - x) / fx);
    if (fy > 1e-6f) t = fminf(t, (rect[3] - y) / fy);
    if (fy < -1e-6f) t = fminf(t, (rect[2] - y) / fy);
    float a = t / band;
    return a < 0 ? 0 : a > 1 ? 1 : a;
}

float v3d_live_out(const float rect[4], float x, float y) {
    return fmaxf(fmaxf(rect[0] - x, x - rect[1]), fmaxf(rect[2] - y, y - rect[3]));
}

float v3d_live_alpha(const float rect[4], float x, float y, float edge, float band) {
    float out = v3d_live_out(rect, x, y);
    if (!(band > 0)) return out < edge ? 1.0f : 0.0f;
    float a = (edge - out) / band;
    return a < 0 ? 0 : a > 1 ? 1 : a;
}

void v3d_dist_fog(int step, float fog[2]) {
    static const float k[3][2] = { { 20.0f, 40.0f }, { 28.0f, 56.0f }, { 40.0f, 80.0f } };
    if (step < 0 || step > 2) step = 0;
    fog[0] = k[step][0], fog[1] = k[step][1];
}

void v3d_appear_frame(v3d_appear_t *a) { a->frame++; }

float v3d_appear_alpha(v3d_appear_t *a, uint32_t va, float x, float y, float out, double t, float edge_in, float jump, float fade_s) {
    if (!va) return 1.0f;
    uint32_t h = (va * 2654435761u) >> 20 & (V3D_APPEAR_N - 1);
    int k = 0;
    while (k < V3D_APPEAR_N && a->s[h].va && a->s[h].va != va) h = (h + 1) & (V3D_APPEAR_N - 1), k++;
    if (k == V3D_APPEAR_N) return 1.0f;                  /* full (the game's pool is far smaller): whole */
    v3d_appear_slot_t *e = &a->s[h];
    if (e->va != va || e->seen != a->frame) {            /* (a second call in the same draw changes nothing) */
        int anew = e->va != va || e->seen + 1 != a->frame || hypotf(x - e->x, y - e->y) >= jump;
        if (anew) e->va = va, e->t0 = out > -edge_in ? t : -1e30;
        e->seen = a->frame, e->x = x, e->y = y;
    }
    if (!(fade_s > 0)) return 1.0f;
    double f = (t - e->t0) / fade_s;
    return f >= 1 ? 1.0f : f <= 0 ? 0.0f : (float)f;
}

float v3d_live_fade(v3d_appear_t *a, int kind, uint32_t va, const float view[4], float x, float y, double t) {
    static const float ring[3][2] = { { 0, 0 }, { 8.0f, 3.0f }, { 1.0f, 1.5f } };   /* edge, band: other, cars, people */
    if (kind != V3D_LIVE_CAR && kind != V3D_LIVE_PED) return 1.0f;
    float out = v3d_live_out(view, x, y);
    float al = v3d_live_alpha(view, x, y, ring[kind][0], ring[kind][1]);
    float in = v3d_appear_alpha(a, va, x, y, out, t, V3D_LIVE_EDGE_IN, V3D_LIVE_JUMP, V3D_LIVE_FADE_IN_S);
    return fminf(al, in);
}

int v3d_rect_game(const v3d_rect_hold_t *h, const uint32_t *cam, float view[4], float margin[4]) {
    if (!h->held && !cam) return 0;
    for (int i = 0; i < 4; i++) {
        uint32_t v = h->held ? h->saved[i] : cam[v3d_rect_off[i] / 4];
        uint32_t m = h->held ? h->saved[4 + i] : cam[v3d_rect_off[4 + i] / 4];
        if (view) view[i] = (float)(int32_t)v / 16384.0f;
        if (margin) margin[i] = (float)(int32_t)m / 16384.0f;
    }
    return 1;
}

const char *const v3d_src_name[7] = { "none", "the player's ped", "the player's car", "the aux camera's ped",
                                      "the aux camera's ped's car", "the aux camera's object", "the render camera's centre" };

static void put(v3d_target_t *t, const v3d_place_t *p, int in_car, float speed) {
    memset(t, 0, sizeof *t);
    t->x = p->pos[0], t->y = p->pos[1], t->z = p->pos[2], t->heading = p->heading;
    t->in_car = in_car, t->speed = in_car ? speed : 0;
}

#define AUX_OFF 3.0f                                     /* blocks: an aux target this far off the view is not followed */
int v3d_pick_target(const v3d_live_in_t *in, float speed, v3d_target_t *t) {
    if (in->mode == 2 || in->mode == 3) {                /* the render camera is the aux camera (player+0x208) */
        const v3d_place_t *p = NULL;
        int src = V3D_SRC_NONE, car = 0;
        if (in->aux_obj.ok) p = &in->aux_obj, src = V3D_SRC_AUX_OBJ;
        else if (in->aux_car.ok) p = &in->aux_car, src = V3D_SRC_AUX_CAR, car = 1;
        else if (in->aux_ped.ok) p = &in->aux_ped, src = V3D_SRC_AUX_PED;
        /* What the game shows is the aux camera, the render camera's centre:
         * an aux target 3 blocks or more off it is not where the picture is
         * (BUSTED: the tick the player is moved to the police station the aux
         * camera's ped is still the player, while the view stays on the
         * arrest; work/t7/r7b). The centre is followed then. */
        if (p && in->centre.ok && hypotf(p->pos[0] - in->centre.pos[0], p->pos[1] - in->centre.pos[1]) >= AUX_OFF) p = NULL;
        if (p) return put(t, p, car, speed), src;
        if (in->centre.ok) return put(t, &in->centre, 0, speed), V3D_SRC_CENTRE;
        return V3D_SRC_NONE;
    }
    if (in->car.ok) return put(t, &in->car, 1, speed), V3D_SRC_CAR;
    if (in->ped.ok) return put(t, &in->ped, 0, speed), V3D_SRC_PED;
    if (in->centre.ok) return put(t, &in->centre, 0, speed), V3D_SRC_CENTRE;
    return V3D_SRC_NONE;
}

#define TICK_S 0.033f                                    /* GTA2's tick: 33 ms of timeGetTime (gta2_fps.c) */
#define JUMP 3.0f

float v3d_speed_note(v3d_speed_t *s, uint32_t tick, int src, const float pos[3]) {
    if (s->have && src == s->src && tick == s->tick) return s->speed;   /* the same tick: as measured */
    float d = 0;
    if (s->have) d = sqrtf((pos[0] - s->pos[0]) * (pos[0] - s->pos[0]) + (pos[1] - s->pos[1]) * (pos[1] - s->pos[1]) +
                           (pos[2] - s->pos[2]) * (pos[2] - s->pos[2]));
    if (!s->have || src != s->src || tick < s->tick || tick - s->tick > 30 || d >= JUMP) s->speed = 0;
    else s->speed = d / ((float)(tick - s->tick) * TICK_S);
    s->tick = tick, s->src = src, s->have = 1;
    memcpy(s->pos, pos, sizeof s->pos);
    return s->speed;
}

double v3d_game_time(v3d_gtime_t *g, uint32_t tick16, float alpha) {
    tick16 &= 0xFFFFu;
    if (!g->have) g->have = 1, g->tick = tick16, g->n = 1, g->t = 0;
    int d = (int16_t)(uint16_t)(tick16 - g->tick);
    g->tick = tick16;
    g->n += d >= 0 && d <= 30 ? (uint32_t)d : 1u;
    double t = ((double)g->n - 1.0 + (double)alpha) * 0.033;
    if (t > g->t) g->t = t;                          /* never back: see the header */
    return g->t;
}
