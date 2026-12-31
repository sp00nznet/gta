/* gta2_view3d_shadow.c - GTA III's blob shadows on the map's ground, cut along the block lines
 * (pure C; see the .h). */
#include <math.h>
#include "gta2_view3d_shadow.h"

/* A convex polygon of at most 12 points (the rectangle cut by a block's four sides has at most 8). */
typedef struct { float p[12][2]; int n; } poly_t;

/* The part of a on the side of the line x[axis] = at that keep says (+1 above, -1 below). */
static void clip(const poly_t *a, poly_t *b, int axis, float at, int keep) {
    b->n = 0;
    for (int i = 0; i < a->n; i++) {
        const float *p = a->p[i], *q = a->p[(i + 1) % a->n];
        float dp = (p[axis] - at) * (float)keep, dq = (q[axis] - at) * (float)keep;
        if (dp >= 0) b->p[b->n][0] = p[0], b->p[b->n][1] = p[1], b->n++;
        if ((dp >= 0) != (dq >= 0)) {
            float t = dp / (dp - dq);
            float *o = b->p[b->n++];
            o[0] = p[0] + (q[0] - p[0]) * t, o[1] = p[1] + (q[1] - p[1]) * t;
            o[axis] = at;                                 /* on the line exactly */
        }
    }
}

int v3d_shadow_mesh(const v3d_dmap_t *m, float cx, float cy, float z, float heading, float half_len, float half_wid,
                    v3d_shadow_vtx_t *out, int cap) {
    if (!(half_len > 0 && half_wid > 0) || !isfinite(cx) || !isfinite(cy) || !isfinite(z) || !isfinite(heading)
        || half_len > 8 || half_wid > 8)
        return 0;                                         /* nothing, or more than 8 blocks out: no shadow */
    float fx = sinf(heading), fy = -cosf(heading);    /* forward: 0 north (y -1), clockwise */
    float rx = -fy, ry = fx;                          /* right */
    static const float k[4][2] = { { -1, +1 }, { -1, -1 }, { +1, -1 }, { +1, +1 } };   /* (right, forward): FL, RL, RR, FR */
    poly_t whole = { .n = 4 };
    float lo[2] = { INFINITY, INFINITY }, hi[2] = { -INFINITY, -INFINITY };
    for (int i = 0; i < 4; i++) {
        float w = k[i][0] * half_wid, l = k[i][1] * half_len;
        whole.p[i][0] = cx + rx * w + fx * l;
        whole.p[i][1] = cy + ry * w + fy * l;
        for (int a = 0; a < 2; a++) lo[a] = fminf(lo[a], whole.p[i][a]), hi[a] = fmaxf(hi[a], whole.p[i][a]);
    }
    int n = 0;
    for (int by = (int)floorf(lo[1]); by <= (int)floorf(hi[1]); by++)
        for (int bx = (int)floorf(lo[0]); bx <= (int)floorf(hi[0]); bx++) {
            poly_t a, b;                                  /* the part over block (bx, by) */
            clip(&whole, &a, 0, (float)bx, +1);
            clip(&a, &b, 0, (float)(bx + 1), -1);
            clip(&b, &a, 1, (float)by, +1);
            clip(&a, &b, 1, (float)(by + 1), -1);
            if (b.n < 3) continue;
            float area = 0;
            for (int i = 0; i < b.n; i++) {
                int j = (i + 1) % b.n;
                area += b.p[i][0] * b.p[j][1] - b.p[j][0] * b.p[i][1];
            }
            if (fabsf(area) < 1e-8f) continue;            /* a sliver along a block line */
            v3d_shadow_vtx_t v[12];
            int ok = 1;
            for (int i = 0; i < b.n && ok; i++) {
                /* the block's own ground: a point on its side is looked up just inside it */
                float gx = fminf(fmaxf(b.p[i][0], (float)bx + 1e-4f), (float)(bx + 1) - 1e-4f);
                float gy = fminf(fmaxf(b.p[i][1], (float)by + 1e-4f), (float)(by + 1) - 1e-4f), g = 0;
                if (v3d_ground_z(m, gx, gy, z, &g) != 0) ok = 0;
                float dx = b.p[i][0] - cx, dy = b.p[i][1] - cy;
                v[i].p[0] = b.p[i][0], v[i].p[1] = b.p[i][1], v[i].p[2] = g + V3D_SHADOW_LIFT;
                v[i].uv[0] = 0.5f + 0.5f * (dx * rx + dy * ry) / half_wid;    /* left 0, right 1 */
                v[i].uv[1] = 0.5f - 0.5f * (dx * fx + dy * fy) / half_len;    /* front 0, rear 1 */
                v[i].a = 1;
            }
            if (!ok) continue;                            /* no ground under this block: this piece has no shadow */
            if (n + 3 * (b.n - 2) > cap) return -1;
            for (int i = 1; i + 1 < b.n; i++) out[n++] = v[0], out[n++] = v[i], out[n++] = v[i + 1];
        }
    return n;
}

int v3d_skid_kind(int obj_model) {
    switch (obj_model) {
    case 117: case 120: case 250: case 147: return V3D_SKID_RUBBER;
    case 118: case 121: case 253: case 144: return V3D_SKID_OIL;
    case 116: case 119: case 249: case 146: return V3D_SKID_BLOOD;
    case 126: case 125: case 124: case 145: return V3D_SKID_MUD;
    default: return V3D_SKID_NONE;
    }
}

void v3d_skid_style(int skid_kind, float rgb[3], float *alpha) {
    switch (skid_kind) {
    case V3D_SKID_OIL:
        rgb[0] = 0.06f, rgb[1] = 0.06f, rgb[2] = 0.09f;
        *alpha = 0.56f;
        break;
    case V3D_SKID_BLOOD:
        rgb[0] = 0.42f, rgb[1] = 0.03f, rgb[2] = 0.03f;
        *alpha = 0.68f;
        break;
    case V3D_SKID_MUD:
        rgb[0] = 0.20f, rgb[1] = 0.14f, rgb[2] = 0.08f;
        *alpha = 0.56f;
        break;
    default: /* V3D_SKID_RUBBER */
        rgb[0] = 0.04f, rgb[1] = 0.04f, rgb[2] = 0.04f;
        *alpha = 0.64f;
        break;
    }
}

void v3d_skid_tex_fill(uint8_t *rgba, int w, int h) {
    for (int y = 0; y < h; y++) {
        float v = ((float)y + 0.5f) / (float)h;
        /* Soft end-cap feather so chained segments blend into one continuous tyre ribbon. */
        float ev = v < 0.14f ? v / 0.14f : v > 0.86f ? (1.0f - v) / 0.14f : 1.0f;
        ev = ev * ev * (3.0f - 2.0f * ev);
        for (int x = 0; x < w; x++) {
            float u = ((float)x + 0.5f) / (float)w;
            float dx = fabsf(u - 0.5f) * 2.0f; /* 0 at centre, 1 at outer edge */
            float edge = 1.0f - dx;
            edge = edge <= 0.0f ? 0.0f : edge < 0.35f ? (edge / 0.35f) : 1.0f;
            edge = edge * edge * (3.0f - 2.0f * edge);
            /* Subtle dual tyre-tread grooves + fine rubber stipple grain. */
            float groove = 0.82f + 0.18f * cosf(dx * 3.14159265f * 3.0f);
            uint32_t hash = ((uint32_t)x * 374761393u + (uint32_t)y * 668265263u) ^ 0x5BF03635u;
            hash = (hash ^ (hash >> 13)) * 1274126177u;
            float grain = 0.88f + 0.12f * (float)((hash >> 16) & 255u) / 255.0f;
            float a = edge * ev * groove * grain;
            if (a < 0.0f) a = 0.0f;
            if (a > 1.0f) a = 1.0f;
            uint8_t *p = &rgba[(y * w + x) * 4];
            p[0] = 255, p[1] = 255, p[2] = 255, p[3] = (uint8_t)(a * 255.0f + 0.5f);
        }
    }
}
