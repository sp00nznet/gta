/* gta2_view3d_arrow.c: the mission arrows of GTA2 in 3D, as geometry and colours. See the header. */
#include <math.h>
#include <string.h>
#include "gta2_view3d_arrow.h"

#define PI_D 3.14159265358979323846
#define HEAD_H 0.45f                                 /* blocks, at scale 1: the head's height */
#define HEAD_W 0.30f                                 /* ...its half width */
#define SHAFT_H 0.45f
#define SHAFT_W 0.12f

float v3d_arrow_lift(double t_s) {
    return V3D_ARROW_LIFT + V3D_ARROW_BOB * (float)sin(2.0 * PI_D * V3D_ARROW_BOB_HZ * t_s);
}

int v3d_arrow_in_view(const float vp[16], const float p[3], float clip[4]) {
    for (int r = 0; r < 4; r++) clip[r] = vp[r] * p[0] + vp[4 + r] * p[1] + vp[8 + r] * p[2] + vp[12 + r];
    float w = clip[3];
    return w > 0.05f && fabsf(clip[0]) <= w && fabsf(clip[1]) <= w;
}

static v3d_svert_t *put(v3d_svert_t *o, const float p[3], const float rgba[4], float shade) {
    memset(o, 0, sizeof *o);
    o->p[0] = p[0], o->p[1] = p[1], o->p[2] = p[2];
    o->col[0] = rgba[0] * shade, o->col[1] = rgba[1] * shade, o->col[2] = rgba[2] * shade, o->col[3] = rgba[3];
    o->info = V3D_SPR_FLAT;
    return o + 1;
}
static v3d_svert_t *tri(v3d_svert_t *o, const float a[3], const float b[3], const float c[3], const float rgba[4], float shade) {
    o = put(o, a, rgba, shade);
    o = put(o, b, rgba, shade);
    return put(o, c, rgba, shade);
}
static v3d_svert_t *quad(v3d_svert_t *o, const float a[3], const float b[3], const float c[3], const float d[3],
                         const float rgba[4], float shade) {
    o = tri(o, a, b, c, rgba, shade);
    return tri(o, a, c, d, rgba, shade);
}
/* A face's shade by the way it faces: +q (towards the camera) 0.9, the camera's right and left 0.72, away 0.6. */
static const float k_side_shade[4] = { 0.72f, 0.9f, 0.72f, 0.6f };

int v3d_arrow_3d(v3d_svert_t *o, const float tip[3], float scale, const float right[2], const float head[4],
                 const float body[4]) {
    v3d_svert_t *s = o;
    float r[2] = { right[0], right[1] }, q[2] = { -right[1], right[0] };   /* q: towards the camera, square to right */
    /* the four corners of a square of half width h at height z, going +r+q, -r+q, -r-q, +r-q: side k from corner k to k+1 */
    static const float SG[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
    float hb = tip[2] + HEAD_H * scale, st = hb + SHAFT_H * scale;
    float hd[4][3], sb[4][3], stop[4][3];
    for (int k = 0; k < 4; k++) {
        float a = SG[k][0], b = SG[k][1];
        hd[k][0] = tip[0] + (a * r[0] + b * q[0]) * HEAD_W * scale, hd[k][1] = tip[1] + (a * r[1] + b * q[1]) * HEAD_W * scale;
        hd[k][2] = hb;
        sb[k][0] = tip[0] + (a * r[0] + b * q[0]) * SHAFT_W * scale, sb[k][1] = tip[1] + (a * r[1] + b * q[1]) * SHAFT_W * scale;
        sb[k][2] = hb;
        stop[k][0] = sb[k][0], stop[k][1] = sb[k][1], stop[k][2] = st;
    }
    /* side k (corners k, k+1) faces: 0 -> +q, 1 -> -r, 2 -> -q, 3 -> +r; its shade by that */
    static const int FACING[4] = { 1, 0, 3, 2 };     /* into k_side_shade: +q, -r, -q, +r */
    for (int k = 0; k < 4; k++) {
        int n = (k + 1) & 3;
        o = tri(o, tip, hd[n], hd[k], head, k_side_shade[FACING[k]]);
    }
    o = quad(o, hd[0], hd[1], hd[2], hd[3], head, 1.0f);             /* the head's top, around the shaft */
    for (int k = 0; k < 4; k++) {
        int n = (k + 1) & 3;
        o = quad(o, sb[k], sb[n], stop[n], stop[k], body, k_side_shade[FACING[k]]);
    }
    o = quad(o, stop[0], stop[1], stop[2], stop[3], body, 1.0f);
    return (int)(o - s);
}

int v3d_arrow_edge(v3d_svert_t *o, const float clip[4], float W, float H, const float rgba[4], float dir_out[2],
                   float at_out[2]) {
    /* The screen offset of a point in front is (x/w * W/2, y/w * H/2): along (x W, y H). Behind the camera
     * (w < 0) x/w turns over, but (x, y) still points to the side it lies on, so the same (x W, y H). */
    float dx = clip[0] * W, dy = clip[1] * H, l = hypotf(dx, dy);
    if (l < 1e-6f) dx = 0, dy = -1, l = 1;           /* straight behind: down, turn round */
    dx /= l, dy /= l;
    float m = V3D_EDGE_MARGIN * H, hx = W * 0.5f - m, hy = H * 0.5f - m;
    if (hx < 1) hx = 1;
    if (hy < 1) hy = 1;
    float t = fminf(fabsf(dx) > 1e-6f ? hx / fabsf(dx) : 1e30f, fabsf(dy) > 1e-6f ? hy / fabsf(dy) : 1e30f);
    float ax = dx * t, ay = dy * t, s = V3D_EDGE_SIZE * H, px = -dy, py = dx;
    static const float BLACK[4] = { 0, 0, 0, 0.6f };
    for (int pass = 0; pass < 2; pass++) {
        float k = pass ? 1.0f : 1.3f;
        float v[3][2] = { { ax + dx * s * 0.5f * k, ay + dy * s * 0.5f * k },
                          { ax - dx * s * 0.5f * k + px * s * 0.4f * k, ay - dy * s * 0.5f * k + py * s * 0.4f * k },
                          { ax - dx * s * 0.5f * k - px * s * 0.4f * k, ay - dy * s * 0.5f * k - py * s * 0.4f * k } };
        for (int i = 0; i < 3; i++) {
            float p[3] = { v[i][0] / (W * 0.5f), v[i][1] / (H * 0.5f), 0 };
            o = put(o, p, pass ? rgba : BLACK, 1.0f);
        }
    }
    if (dir_out) dir_out[0] = dx, dir_out[1] = dy;
    if (at_out) at_out[0] = ax / (W * 0.5f), at_out[1] = ay / (H * 0.5f);
    return V3D_EDGE_VERTS;
}

int v3d_arrow_flash_on(uint32_t counter) { return counter % 6u < 3u; }

int v3d_arrow_dominant(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h,
                       float rgb[3]) {
    static const int NB = 4096;
    uint32_t n[4096], sum[4096][3];
    memset(n, 0, sizeof n), memset(sum, 0, sizeof sum);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)(y0 + y) * (size_t)stride + (size_t)(x0 + x);
            uint32_t c = argb[i];
            if ((keyed && keyed[i]) || c >> 24 < 0x80) continue;
            uint32_t r = (c >> 16) & 0xFF, g = (c >> 8) & 0xFF, b = c & 0xFF;
            if (r < 0x30 && g < 0x30 && b < 0x30) continue;
            int k = (int)((r >> 4) << 8 | (g >> 4) << 4 | (b >> 4));
            n[k]++, sum[k][0] += r, sum[k][1] += g, sum[k][2] += b;
        }
    int best = -1;
    for (int k = 0; k < NB; k++) if (n[k] && (best < 0 || n[k] > n[best])) best = k;
    if (best < 0) return 0;
    for (int c = 0; c < 3; c++) rgb[c] = (float)sum[best][c] / (float)n[best] / 255.0f;
    return (int)n[best];
}

static void hex(uint32_t v, float a, float rgba[4]) {
    rgba[0] = (float)(v >> 16 & 0xFF) / 255.0f, rgba[1] = (float)(v >> 8 & 0xFF) / 255.0f, rgba[2] = (float)(v & 0xFF) / 255.0f;
    rgba[3] = a;
}
uint32_t v3d_arrow_key(uint32_t frame, int code) { return (frame & 0xFFFFu) | ((uint32_t)code & 0xFFu) << 16; }
void v3d_arrow_bright(const float rgb[3], float out[3]) {
    float m = fmaxf(rgb[0], fmaxf(rgb[1], rgb[2]));
    for (int c = 0; c < 3; c++) out[c] = m > 0 ? rgb[c] / m : 0;
}
/* One sprite's colour: 1 the game's, 2 the brief's, 0 unseen under this key. */
static int slot_colour(const v3d_arrow_seen_t *s, uint32_t key, int code, double t_s, float rgba[4]) {
    if (!s->state || s->key != key) return 0;
    if (s->state > 0) {
        v3d_arrow_bright(s->rgb, rgba);
        rgba[3] = 1;
        return 1;
    }
    static const uint32_t BRIEF[6] = { 0xFFD000, 0xFFD000, 0xE02020, 0x20C040, 0xFFD000, 0xFFD000 };
    int on = code != 5 || fmod(t_s < 0 ? 0 : t_s, 0.5) < 0.25;
    hex(BRIEF[code >= 1 && code <= 5 ? code : 0], on ? 1.0f : 0.0f, rgba);
    return 2;
}
int v3d_arrow_colour(const v3d_arrow_cols_t *c, int code, uint32_t key, uint32_t counter, double t_s, float body[4],
                     float head[4]) {
    float b[4], h[4];
    int sb = slot_colour(&c->base[code == 5 && v3d_arrow_flash_on(counter) ? 1 : 0], key, code, t_s, b), sh = sb;
    if (!sb) return V3D_ARROW_COL_NONE;
    if (code >= 1 && code <= 3) {
        if (!(sh = slot_colour(&c->over, key, code, t_s, h))) return V3D_ARROW_COL_NONE;
    } else memcpy(h, b, sizeof h);
    memcpy(body, b, sizeof b), memcpy(head, h, sizeof h);
    return sb == 1 && sh == 1 ? V3D_ARROW_COL_GAME : V3D_ARROW_COL_BRIEF;
}
