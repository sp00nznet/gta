/*
 * gta2_view3d_carfit.c - GTA III cars in GTA2's 3D view: the per-car maths.
 * See gta2_view3d_carfit.h.
 */
#include <math.h>
#include <string.h>
#include "gta2_cars3d.h"
#include "gta2_view3d_carfit.h"

#define PI_F 3.14159265358979f

int v3d_roof_rgb(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h,
                 uint16_t *hist, uint8_t out[3]) {
    if (!argb || !hist || w <= 0 || h <= 0) return 0;
    int best[2] = { -1, -1 }, bestn[2] = { 0, 0 };   /* [0] coloured texels, [1] near-black ones */
    for (int pass = 0; pass < 2; pass++)             /* count, then clear */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                size_t i = (size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x);
                uint32_t p = argb[i];
                if ((keyed && keyed[i]) || p >> 24 < 0x80) continue;
                unsigned r = p >> 16 & 0xFF, g = p >> 8 & 0xFF, b = p & 0xFF;
                unsigned k = (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
                if (pass) { hist[k] = 0; continue; }
                int dark = r <= 0x18 && g <= 0x18 && b <= 0x18;
                if (hist[k] < 0xFFFF) hist[k]++;
                if (hist[k] > bestn[dark]) bestn[dark] = hist[k], best[dark] = (int)k;
            }
    int k = best[0] >= 0 ? best[0] : best[1];
    if (k < 0) return 0;
    unsigned sum[3] = { 0, 0, 0 }, n = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x);
            uint32_t p = argb[i];
            if ((keyed && keyed[i]) || p >> 24 < 0x80) continue;
            unsigned r = p >> 16 & 0xFF, g = p >> 8 & 0xFF, b = p & 0xFF;
            if ((int)((r >> 3) << 10 | (g >> 3) << 5 | (b >> 3)) != k) continue;
            sum[0] += r, sum[1] += g, sum[2] += b, n++;
        }
    for (int c = 0; c < 3; c++) out[c] = (uint8_t)((sum[c] + n / 2) / n);
    return (int)n;
}

void v3d_car_place(const float c[4][3], v3d_car_place_t *p) {
    float top[2] = { (c[0][0] + c[1][0]) * 0.5f, (c[0][1] + c[1][1]) * 0.5f };
    float bot[2] = { (c[3][0] + c[2][0]) * 0.5f, (c[3][1] + c[2][1]) * 0.5f };
    float dx = bot[0] - top[0], dy = bot[1] - top[1], len = hypotf(dx, dy);   /* the front is the image's bottom: see the .h */
    p->centre[0] = (c[0][0] + c[1][0] + c[2][0] + c[3][0]) * 0.25f;
    p->centre[1] = (c[0][1] + c[1][1] + c[2][1] + c[3][1]) * 0.25f;
    p->centre[2] = c[0][2];
    p->len = len;
    p->width = hypotf(c[1][0] - c[0][0], c[1][1] - c[0][1]);
    if (len > 1e-6f) p->fwd[0] = dx / len, p->fwd[1] = dy / len;
    else p->fwd[0] = 0, p->fwd[1] = -1;              /* no length: north */
}

float v3d_car_pitch(const v3d_dmap_t *m, const v3d_car_place_t *p) {
    if (!m || p->len <= 0) return 0;
    float d = 0.4f * p->len, hf, hb;
    if (v3d_ground_z(m, p->centre[0] + p->fwd[0] * d, p->centre[1] + p->fwd[1] * d, p->centre[2], &hf) != 0 ||
        v3d_ground_z(m, p->centre[0] - p->fwd[0] * d, p->centre[1] - p->fwd[1] * d, p->centre[2], &hb) != 0)
        return 0;
    if (fabsf(hf - hb) > 1.5f) return 0;
    return atan2f(hf - hb, 2 * d);
}

void v3d_car_matrix(const float fit[12], float lift, float pitch, const float fwd[2], const float pos[3], float out[16]) {
    float f[12], a[12];
    memcpy(f, fit, sizeof f);
    f[11] += lift;
    float cp = cosf(pitch), sp = sinf(pitch);
    for (int c = 0; c < 4; c++) {                    /* a = rot_x(pitch) * f */
        a[c] = f[c];
        a[4 + c] = cp * f[4 + c] - sp * f[8 + c];
        a[8 + c] = sp * f[4 + c] + cp * f[8 + c];
    }
    float right[2] = { -fwd[1], fwd[0] };
    memset(out, 0, 16 * sizeof(float));
    for (int c = 0; c < 4; c++) {                    /* world = right * x + fwd * y + up * z (+ pos) */
        out[c * 4 + 0] = right[0] * a[c] + fwd[0] * a[4 + c];
        out[c * 4 + 1] = right[1] * a[c] + fwd[1] * a[4 + c];
        out[c * 4 + 2] = a[8 + c];
    }
    out[12] += pos[0], out[13] += pos[1], out[14] += pos[2], out[15] = 1;
}

float v3d_car_yaw(const float fwd[2]) { return atan2f(fwd[0], -fwd[1]); }

void v3d_mat44_of_rows34(const float r[12], float o[16]) {
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 3; row++) o[col * 4 + row] = r[row * 4 + col];
        o[col * 4 + 3] = col == 3 ? 1.0f : 0.0f;
    }
}

void v3d_rows34_of_mat44(const float m[16], float r[12]) {
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 4; col++) r[row * 4 + col] = m[col * 4 + row];
}

void v3d_motion_frame(v3d_motions_t *mt) { mt->frame++; }

static float wrap_pi(float a) {
    while (a > PI_F) a -= 2 * PI_F;
    while (a < -PI_F) a += 2 * PI_F;
    return a;
}

v3d_motion_t *v3d_motion_note(v3d_motions_t *mt, uint32_t car, const float pos[2], float yaw, double t, float radius) {
    if (!car) return NULL;
    v3d_motion_t *e = NULL, *old = &mt->e[0];
    for (int i = 0; i < V3D_MOTION_N; i++) {
        if (mt->e[i].car == car) { e = &mt->e[i]; break; }
        if (mt->e[i].seen < old->seen || (old->car && !mt->e[i].car)) old = &mt->e[i];   /* the free or the stalest */
    }
    int fresh = !e || mt->frame - e->seen > V3D_MOTION_AGE;
    if (!e) e = old;
    if (!fresh && hypotf(pos[0] - e->pos[0], pos[1] - e->pos[1]) > 2.0f) fresh = 1;
    if (fresh) {
        memset(e, 0, sizeof *e);
        e->car = car, e->pos[0] = pos[0], e->pos[1] = pos[1], e->yaw = yaw, e->t = t;
        for (int g = 0; g < 4; g++) e->door[g] = -1;  /* unset: the first ease snaps to the game's frame */
    } else if (t > e->t) {
        float dt = (float)(t - e->t);
        float fx = sinf(yaw), fy = -cosf(yaw);       /* the heading's forward */
        float v = ((pos[0] - e->pos[0]) * fx + (pos[1] - e->pos[1]) * fy) / dt;
        float w = wrap_pi(yaw - e->yaw) / dt;
        float k = dt / 0.15f < 1 ? dt / 0.15f : 1;   /* eased over 0.15 s: a tick's steps are uneven */
        e->speed += (v - e->speed) * k, e->yaw_rate += (w - e->yaw_rate) * k;
        float turn = e->speed < -0.05f ? -e->yaw_rate : e->yaw_rate;   /* backing up, the wheels turn the other way */
        g3c_wheels(&e->spin, &e->steer, e->speed, turn, radius, dt);
        e->spin = fmodf(e->spin, 2 * PI_F);
        e->pos[0] = pos[0], e->pos[1] = pos[1], e->yaw = yaw, e->t = t;
    }
    e->seen = mt->frame;
    return e;
}

v3d_motion_t *v3d_motion_find(v3d_motions_t *mt, uint32_t car) {
    for (int i = 0; car && i < V3D_MOTION_N; i++) if (mt->e[i].car == car) return &mt->e[i];
    return NULL;
}

int v3d_car_extra(uint32_t car, int n) { return n > 0 ? (int)((car >> 4) % (uint32_t)n) : -1; }
