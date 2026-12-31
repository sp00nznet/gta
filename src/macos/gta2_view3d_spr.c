/* gta2_view3d_spr.c: what moves in GTA2 in 3D, as geometry. See the header. */
#include <math.h>
#include <string.h>
#include "gta2_view3d_spr.h"

static v3d_svert_t *put(v3d_svert_t *o, float x, float y, float z, float u, float v, const float rect[4], const float col[4],
                        uint32_t info) {
    o->p[0] = x, o->p[1] = y, o->p[2] = z, o->uv[0] = u, o->uv[1] = v;
    memcpy(o->rect, rect, sizeof o->rect), memcpy(o->col, col, sizeof o->col);
    o->info = info;
    return o + 1;
}
/* A quad's two triangles, corners q[0..3] in order, with their UVs. */
static v3d_svert_t *quad(v3d_svert_t *o, const float q[4][3], const float t[4][2], const float rect[4], const float col[4],
                         uint32_t info) {
    static const int I[6] = { 0, 1, 2, 0, 2, 3 };
    for (int i = 0; i < 6; i++) o = put(o, q[I[i]][0], q[I[i]][1], q[I[i]][2], t[I[i]][0], t[I[i]][1], rect, col, info);
    return o;
}

int v3d_spr_box(v3d_svert_t *o, const float c[4][3], float height, const float uv[4][2], const float rect[4],
                const float rgba[4], float border, uint32_t info) {
    v3d_svert_t *s = o;
    float top[4][3];
    for (int k = 0; k < 4; k++) top[k][0] = c[k][0], top[k][1] = c[k][1], top[k][2] = c[k][2] + height;
    o = quad(o, top, uv, rect, rgba, info);
    if (height <= 0) return (int)(o - s);
    float cu = (uv[0][0] + uv[1][0] + uv[2][0] + uv[3][0]) / 4, cv = (uv[0][1] + uv[1][1] + uv[2][1] + uv[3][1]) / 4;
    float in[4][2];                                  /* the border's texels: each corner's UV, `border` in on both axes */
    for (int k = 0; k < 4; k++) {
        float du = cu - uv[k][0], dv = cv - uv[k][1];
        in[k][0] = uv[k][0] + (du > 0 ? border : du < 0 ? -border : 0);
        in[k][1] = uv[k][1] + (dv > 0 ? border : dv < 0 ? -border : 0);
    }
    float dark[4] = { rgba[0] * V3D_SIDE_SHADE, rgba[1] * V3D_SIDE_SHADE, rgba[2] * V3D_SIDE_SHADE, rgba[3] };
    for (int k = 0; k < 4; k++) {
        int n = (k + 1) & 3;
        float q[4][3] = { { top[k][0], top[k][1], top[k][2] }, { top[n][0], top[n][1], top[n][2] },
                          { c[n][0], c[n][1], c[n][2] }, { c[k][0], c[k][1], c[k][2] } };
        float t[4][2] = { { in[k][0], in[k][1] }, { in[n][0], in[n][1] }, { in[n][0], in[n][1] }, { in[k][0], in[k][1] } };
        /* into the image: across the edge, toward the middle */
        uint32_t dir = fabsf(uv[n][1] - uv[k][1]) < fabsf(uv[n][0] - uv[k][0]) ? (cv > uv[k][1] ? 2u : 3u) : (cu > uv[k][0] ? 0u : 1u);
        o = quad(o, q, t, rect, dark, info | V3D_SPR_SIDE | dir << V3D_SPR_IN_SHIFT);
    }
    return (int)(o - s);
}

void v3d_spr_part(const float c[4][3], const float uv[4][2], const float f[4], float oc[4][3], float ouv[4][2]) {
    const float st[4][2] = { { f[0], f[1] }, { f[2], f[1] }, { f[2], f[3] }, { f[0], f[3] } };
    for (int k = 0; k < 4; k++) {
        float s = st[k][0], t = st[k][1];
        for (int i = 0; i < 3; i++) oc[k][i] = c[0][i] + s * (c[1][i] - c[0][i]) + t * (c[3][i] - c[0][i]);
        for (int i = 0; i < 2; i++) ouv[k][i] = uv[0][i] + s * (uv[1][i] - uv[0][i]) + t * (uv[3][i] - uv[0][i]);
    }
}

int v3d_spr_billboard(v3d_svert_t *o, const float pos[3], float w, float h, const float right[2], int mirrored,
                      const float uv[4][2], const float rect[4], const float rgba[4], uint32_t info) {
    float hx = right[0] * w / 2, hy = right[1] * w / 2;
    float q[4][3] = { { pos[0] - hx, pos[1] - hy, pos[2] + h }, { pos[0] + hx, pos[1] + hy, pos[2] + h },
                      { pos[0] + hx, pos[1] + hy, pos[2] }, { pos[0] - hx, pos[1] - hy, pos[2] } };
    static const int M[2][4] = { { 0, 1, 2, 3 }, { 1, 0, 3, 2 } };
    float t[4][2];
    for (int k = 0; k < 4; k++) t[k][0] = uv[M[mirrored != 0][k]][0], t[k][1] = uv[M[mirrored != 0][k]][1];
    return (int)(quad(o, q, t, rect, rgba, info) - o);
}

int v3d_spr_ground(v3d_svert_t *o, const float c[4][3], float z, float grow, const float rgba[4], uint32_t info) {
    float q[4][3], t[4][2] = { { 0 } }, rect[4] = { 0 };
    float eu[2] = { c[1][0] - c[0][0], c[1][1] - c[0][1] }, ev[2] = { c[3][0] - c[0][0], c[3][1] - c[0][1] };
    float lu = hypotf(eu[0], eu[1]), lv = hypotf(ev[0], ev[1]);
    for (int i = 0; i < 2; i++) eu[i] = lu > 0 ? eu[i] / lu * grow : 0, ev[i] = lv > 0 ? ev[i] / lv * grow : 0;
    static const float su[4] = { -1, 1, 1, -1 }, sv[4] = { -1, -1, 1, 1 };   /* each corner's way out, along the edges */
    for (int k = 0; k < 4; k++)
        q[k][0] = c[k][0] + su[k] * eu[0] + sv[k] * ev[0], q[k][1] = c[k][1] + su[k] * eu[1] + sv[k] * ev[1], q[k][2] = z;
    return (int)(quad(o, q, t, rect, rgba, info | V3D_SPR_FLAT) - o);
}

void v3d_spr_follow(float c[4][3], const float tick_pos[2], float tick_heading, const float pos[2], float heading) {
    float d = heading - tick_heading, cs = cosf(d), sn = sinf(d);
    for (int k = 0; k < 4; k++) {
        float x = c[k][0] - tick_pos[0], y = c[k][1] - tick_pos[1];
        c[k][0] = pos[0] + x * cs - y * sn;
        c[k][1] = pos[1] + x * sn + y * cs;
    }
}
