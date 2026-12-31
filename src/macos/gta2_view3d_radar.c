/*
 * gta2_view3d_radar.c - GTA2 in 3D: GTA III's radar, pure C (gta2_view3d_radar.h).
 */
#include <math.h>
#include <string.h>

#include "gta2_view3d_radar.h"

void v3d_radar_chunk_matrix(int ci, float vp[16]) {
    float cx = (float)(ci % 16), cy = (float)(ci / 16);
    const float s = 2.0f / 16.0f;                    /* 16 blocks over clip -1..1 */
    memset(vp, 0, 16 * sizeof(float));
    vp[0] = s, vp[12] = -2.0f * cx - 1.0f;           /* x: 16 cx -> -1, 16 cx + 16 -> +1 */
    vp[5] = -s, vp[13] = 2.0f * cy + 1.0f;           /* y: 16 cy (north) -> +1, 16 cy + 16 -> -1 */
    vp[10] = -1.0f / 8.0f, vp[14] = 1.0f;            /* depth: z 8 -> 0, z 0 -> 1 */
    vp[15] = 1.0f;                                   /* orthographic: w 1 */
}

void v3d_radar_square(int ci, int px[4]) {
    px[0] = ci % 16 * V3D_RADAR_SQUARE, px[1] = ci / 16 * V3D_RADAR_SQUARE;
    px[2] = px[3] = V3D_RADAR_SQUARE;
}

void v3d_radar_dirty_all(v3d_radar_dirty_t *d) {
    memset(d->dirty, 1, sizeof d->dirty);
    d->ndirty = V3D_NCHUNK, d->ready = 0;
}

void v3d_radar_dirty_mark(v3d_radar_dirty_t *d, int ci) {
    if (ci < 0 || ci >= V3D_NCHUNK || d->dirty[ci]) return;
    d->dirty[ci] = 1, d->ndirty++;
}

int v3d_radar_dirty_take(v3d_radar_dirty_t *d, int max, int out[]) {
    int n = 0;
    for (int i = 0; i < V3D_NCHUNK && n < max && d->ndirty > 0; i++)
        if (d->dirty[i]) d->dirty[i] = 0, d->ndirty--, out[n++] = i;
    if (d->ndirty == 0) d->ready = 1;
    return n;
}

/* ---- the radar on screen ---- */

void v3d_radar_layout(v3d_radar_t *r, float W, float H, float ui) {
    float m = V3D_RADAR_MARGIN * H * ui;
    r->r = 0.5f * V3D_RADAR_DIAM * H * ui;
    r->cx = m + r->r, r->cy = H - m - r->r;          /* the bottom-left corner, at the real edges */
    r->W = W, r->H = H;
}

float v3d_radar_range(const float rect[4]) { return V3D_RADAR_RANGE_F * (rect[1] - rect[0]) * 0.5f; }

int v3d_radar_point(const v3d_radar_t *r, const float p[3], float out[2], int *shape) {
    float fx = sinf(r->yaw), fy = -cosf(r->yaw);     /* forward, where the camera looks: the radar's top */
    float dx = p[0] - r->at[0], dy = p[1] - r->at[1], dz = p[2] - r->at[2];
    float u = dx * -fy + dy * fx, v = dx * fx + dy * fy;   /* right = (cos yaw, sin yaw) = (-fy, fx) */
    float d = hypotf(u, v), k;
    int pinned = d > r->range;                       /* beyond the range (a range of 0: anything away from the player) */
    if (pinned) k = r->r / d;                        /* onto the rim, in its direction (d > range >= 0: d > 0) */
    else k = r->range > 0 ? r->r / r->range : 0;     /* in range: the player's own point is the centre */
    out[0] = r->cx + u * k, out[1] = r->cy - v * k;
    *shape = dz > V3D_RADAR_HEIGHT ? V3D_RADAR_UP : dz < -V3D_RADAR_HEIGHT ? V3D_RADAR_DOWN : V3D_RADAR_SQ;
    return pinned;
}

/* A vertex at pixel (x, y), clip space, z 0. */
static void vert(v3d_svert_t *o, const v3d_radar_t *r, float x, float y, float u, float v, const float rect[4], const float rgba[4],
                 uint32_t info) {
    o->p[0] = x / r->W * 2.0f - 1.0f, o->p[1] = 1.0f - y / r->H * 2.0f, o->p[2] = 0;
    o->uv[0] = u, o->uv[1] = v;
    memcpy(o->rect, rect, sizeof o->rect);
    memcpy(o->col, rgba, sizeof o->col);
    o->info = info;
}
static const float k_white[4] = { 1, 1, 1, 1 }, k_dark[4] = { 0, 0, 0, 1 }, k_unit[4] = { 0, 0, 1, 1 };

/* The map's vertex at fraction f of the radius (0 the centre, 1 the rim) and a turn of a (radians, clockwise from the
 * top): its pixel, and its world point / 256 blocks as its uv. */
static void map_vert(v3d_svert_t *o, const v3d_radar_t *r, float f, float a) {
    static const float everywhere[4] = { -1e9f, -1e9f, 1e9f, 1e9f };   /* the map's border sampler shows outside it */
    float sa = sinf(a) * f, ca = cosf(a) * f;
    float u = r->range * sa, v = r->range * ca;      /* right and forward, blocks */
    float fx = sinf(r->yaw), fy = -cosf(r->yaw);
    float wx = r->at[0] + u * -fy + v * fx, wy = r->at[1] + u * fx + v * fy;
    vert(o, r, r->cx + r->r * sa, r->cy - r->r * ca, wx / V3D_RADAR_MAP_BLOCKS, wy / V3D_RADAR_MAP_BLOCKS, everywhere, k_white, 0);
}

int v3d_radar_fan(v3d_svert_t *o, const v3d_radar_t *r) {
    v3d_svert_t centre, prev, next;
    map_vert(&centre, r, 0, 0);                      /* the player's own point */
    map_vert(&prev, r, 1, 0);                        /* the top */
    for (int k = 0; k < V3D_RADAR_FAN; k++) {
        map_vert(&next, r, 1, 2.0f * (float)M_PI * (float)(k + 1) / (float)V3D_RADAR_FAN);
        o[3 * k] = centre, o[3 * k + 1] = prev, o[3 * k + 2] = next;
        prev = next;
    }
    return 3 * V3D_RADAR_FAN;
}

/* Two triangles over the pixel rectangle x0..x1, y0..y1 with uvs u0..u1, v0..v1 (corner for corner). */
static int quad(v3d_svert_t *o, const v3d_radar_t *r, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                const float rgba[4], uint32_t info) {
    vert(o + 0, r, x0, y0, u0, v0, k_unit, rgba, info), vert(o + 1, r, x1, y0, u1, v0, k_unit, rgba, info);
    vert(o + 2, r, x1, y1, u1, v1, k_unit, rgba, info), vert(o + 3, r, x0, y0, u0, v0, k_unit, rgba, info);
    vert(o + 4, r, x1, y1, u1, v1, k_unit, rgba, info), vert(o + 5, r, x0, y1, u0, v1, k_unit, rgba, info);
    return 6;
}

int v3d_radar_disc(v3d_svert_t *o, const v3d_radar_t *r, int quarter) {
    float x0 = r->cx - r->r, y0 = r->cy - r->r, x1 = r->cx + r->r, y1 = r->cy + r->r;
    if (!quarter) return quad(o, r, x0, y0, x1, y1, 0, 0, 1, 1, k_white, 0);
    int n = 0;                                       /* each quadrant the whole texture: (0, 0) at its outer corner */
    n += quad(o + n, r, x0, y0, r->cx, r->cy, 0, 0, 1, 1, k_white, 0);   /* top-left */
    n += quad(o + n, r, r->cx, y0, x1, r->cy, 1, 0, 0, 1, k_white, 0);   /* top-right: u mirrored */
    n += quad(o + n, r, x0, r->cy, r->cx, y1, 0, 1, 1, 0, k_white, 0);   /* bottom-left: v mirrored */
    n += quad(o + n, r, r->cx, r->cy, x1, y1, 1, 1, 0, 0, k_white, 0);   /* bottom-right: both */
    return n;
}

int v3d_radar_icon(v3d_svert_t *o, const v3d_radar_t *r, const float at[2], float side, float angle, const float rgba[4]) {
    static const float corner[4][4] = { { -1, -1, 0, 0 }, { 1, -1, 1, 0 }, { 1, 1, 1, 1 }, { -1, 1, 0, 1 } };   /* x y (y down), u v */
    static const int tri[6] = { 0, 1, 2, 0, 2, 3 };
    float s = sinf(angle), c = cosf(angle), h = 0.5f * side;
    for (int k = 0; k < 6; k++) {
        const float *q = corner[tri[k]];
        float x = q[0] * h, y = q[1] * h;            /* clockwise on the screen (y down): the top (0, -h) turns to the right */
        vert(o + k, r, at[0] + x * c - y * s, at[1] + x * s + y * c, q[2], q[3], k_unit, rgba, 0);
    }
    return 6;
}

void v3d_radar_north(const v3d_radar_t *r, float out[2]) {
    float fx = sinf(r->yaw), fy = -cosf(r->yaw);     /* north (0, -1): u = -right.y = -fx, v = -f.y = -fy */
    out[0] = r->cx + r->r * -fx, out[1] = r->cy - r->r * -fy;
}

int v3d_radar_dot(v3d_svert_t *o, const v3d_radar_t *r, const float at[2], int shape, const float rgba[4]) {
    float h = 0.5f * V3D_RADAR_DOT * r->r;
    int n = 0;
    for (int pass = 0; pass < 2; pass++) {           /* the dark shape 1.5 times the size, then the colour over it */
        const float *col = pass ? rgba : k_dark;
        float e = pass ? h : 1.5f * h;
        if (shape == V3D_RADAR_SQ) {
            n += quad(o + n, r, at[0] - e, at[1] - e, at[0] + e, at[1] + e, 0, 0, 0, 0, col, V3D_SPR_FLAT);
        } else {
            float tip = shape == V3D_RADAR_UP ? -e : e;   /* y down: up is -y */
            vert(o + n++, r, at[0], at[1] + tip, 0, 0, k_unit, col, V3D_SPR_FLAT);
            vert(o + n++, r, at[0] + e, at[1] - tip, 0, 0, k_unit, col, V3D_SPR_FLAT);
            vert(o + n++, r, at[0] - e, at[1] - tip, 0, 0, k_unit, col, V3D_SPR_FLAT);
        }
    }
    return n;
}
