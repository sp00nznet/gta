/* The car lights' rules (see gta2_view3d_carlight.h). Pure C. */
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "gta2_view3d_carlight.h"

#define CL(n) (1u << (n))

/* Each light's delta bit (the bit table in the header). */
static const uint8_t k_bit[V3D_CL_N] = { 6, 23, 5, 22, 15, 16, 17, 18 };

uint32_t v3d_carlight_not_light(int model, uint8_t cari0) {
    if (model == V3D_CL_DISPLAY_MODEL) return CL(V3D_CL_ROOF_A) | CL(V3D_CL_ROOF_B) | CL(V3D_CL_REAR_R) | CL(V3D_CL_REAR_L);
    return cari0 & V3D_CL_CARI_DECAL ? CL(V3D_CL_ROOF_A) : 0;
}

uint32_t v3d_carlight_lit(uint32_t deltas, int model, uint8_t cari0) {
    uint32_t lit = 0;
    for (int l = 0; l < V3D_CL_N; l++)
        if (deltas >> k_bit[l] & 1u) lit |= CL(l);
    return lit & ~v3d_carlight_not_light(model, cari0);
}

int v3d_carlight_measure_ready(int part_ok, uint32_t deltas) { return part_ok && !(deltas & V3D_CL_DOOR_BITS); }

int v3d_carlight_bit(int light) { return light >= 0 && light < V3D_CL_N ? k_bit[light] : -1; }

int v3d_carlight_point(const g3c_model_t *m, int light, int flip, float out[3]) {
    if (!m || light < V3D_CL_HEAD_L || light > V3D_CL_BRAKE_R) return 0;
    int head = light == V3D_CL_HEAD_L || light == V3D_CL_HEAD_R, left = light == V3D_CL_HEAD_L || light == V3D_CL_BRAKE_L;
    /* turned half a turn, the car's front is the model's back and its left the model's right */
    int front_dummy = flip ? !head : head, minus_x = flip ? !left : left;
    if (!(front_dummy ? m->has_headlights : m->has_taillights)) return 0;
    const float *p = front_dummy ? m->headlights : m->taillights;
    float x = fabsf(p[0]);
    out[0] = minus_x ? -x : x, out[1] = p[1], out[2] = p[2];
    return 1;
}

float v3d_carlight_intensity(int light, float bright, float alpha) {
    if (light < V3D_CL_HEAD_L || light >= V3D_CL_N) return 0;
    float i = light >= V3D_CL_ROOF_A ? alpha : bright * alpha * (light >= V3D_CL_BRAKE_L ? V3D_CL_BRAKE_GAIN : 1.0f);
    return i > 0 ? i : 0;                            /* NaN fails the test too */
}

/* The runs' walk (see v3d_delta_centroid): each pixel's place (x, y) and index to f, as comp_map's two appliers move
 * their cursors (the mirrored one's edi, 0x004C02D0's arithmetic, kept as gta2_hd.c has it); w, h 0: no place check
 * (the colour needs none). -1 for runs cut short or a pixel outside w x h, else the pixel count.
 * A copy of gta2_hd.c's comp_map walk (its run loop, about lines 406-420), which this must match: change both together
 * (ruling CD6: kept a copy, gta2_hd.c being the HD pack's path). */
typedef void (*pixel_fn)(void *ctx, int x, int y, uint8_t idx);
static int walk(const uint8_t *runs, uint32_t size, int w, int h, int mirrored, pixel_fn f, void *ctx) {
    int32_t cur = 0, edi = w - 1;                    /* the normal applier's cursor; the mirrored one's */
    int n = 0;
    for (uint32_t at = 0; at < size;) {
        if (size - at < 3) return -1;
        uint32_t off = (uint32_t)runs[at] | (uint32_t)runs[at + 1] << 8, len = runs[at + 2];
        at += 3;
        if (size - at < len) return -1;
        cur += (int32_t)off;
        edi += (int32_t)off;
        int32_t t2 = (int32_t)(off & 0xFFu) * 2;
        edi -= t2;
        if (t2 >= 0x100) edi += 0x200;
        for (uint32_t i = 0; i < len; i++, cur++, edi--) {
            int32_t to = mirrored ? edi : cur;
            if (w > 0 && (cur < 0 || to < 0 || (cur & 255) >= w || (cur >> 8) >= h || (to & 255) >= w || (to >> 8) >= h))
                return -1;
            f(ctx, to & 255, to >> 8, runs[at + i]);
            n++;
        }
        at += len;
    }
    return n;
}

typedef struct { double sx, sy; } centroid_t;
static void centroid_px(void *ctx, int x, int y, uint8_t idx) {
    centroid_t *c = ctx;
    (void)idx;
    c->sx += x + 0.5, c->sy += y + 0.5;
}

int v3d_delta_centroid(const uint8_t *runs, uint32_t size, int w, int h, int mirrored, float out[2]) {
    if (w <= 0 || h <= 0 || (size && !runs)) return -1;
    centroid_t c = { 0, 0 };
    int n = walk(runs, size, w, h, mirrored, centroid_px, &c);
    if (n > 0) out[0] = (float)(c.sx / n), out[1] = (float)(c.sy / n);
    return n;
}

static void histogram_px(void *ctx, int x, int y, uint8_t idx) {
    (void)x, (void)y;
    ((uint32_t *)ctx)[idx]++;
}

static uint32_t luma(uint32_t c) { return 299u * (c >> 16 & 255u) + 587u * (c >> 8 & 255u) + 114u * (c & 255u); }

int v3d_delta_colour(const uint8_t *runs, uint32_t size, const uint32_t pal[256], uint8_t out[3]) {
    if (size && !runs) return -1;
    uint32_t hist[256] = { 0 };                      /* the pixels by index: one index, one luminance */
    int n = walk(runs, size, 0, 0, 0, histogram_px, hist);
    if (n <= 0) return n;
    uint32_t want = (uint32_t)n / 4 ? (uint32_t)n / 4 : 1, took = 0;
    uint64_t sum[3] = { 0, 0, 0 };
    uint8_t used[256] = { 0 };
    while (took < want) {                            /* the brightest index left (the lower first on a tie), as many as wanted */
        int best = -1;
        for (int i = 0; i < 256; i++)
            if (hist[i] && !used[i] && (best < 0 || luma(pal[i]) > luma(pal[best]))) best = i;
        used[best] = 1;
        uint32_t k = hist[best] < want - took ? hist[best] : want - took;
        sum[0] += (uint64_t)k * (pal[best] >> 16 & 255u), sum[1] += (uint64_t)k * (pal[best] >> 8 & 255u), sum[2] += (uint64_t)k * (pal[best] & 255u);
        took += k;
    }
    for (int c = 0; c < 3; c++) out[c] = (uint8_t)((sum[c] + want / 2) / want);
    return n;
}

void v3d_delta_to_model(const float px[2], int w, int h, const float part[4], const g3c_model_t *m, float out[2]) {
    float s = w > 0 ? px[0] / (float)w : 0.5f, t = h > 0 ? px[1] / (float)h : 0.5f;
    float s0 = part[0], s1 = part[2], t0 = part[1], t1 = part[3];
    if (!(s1 - s0 > 0)) s0 = 0, s1 = 1;              /* a part of no width: the whole image */
    if (!(t1 - t0 > 0)) t0 = 0, t1 = 1;
    float un = (s - s0) / (s1 - s0), vn = (t - t0) / (t1 - t0);
    float cx = 0.5f * (m->bbox_min[0] + m->bbox_max[0]);
    out[0] = cx - (un - 0.5f) * (m->bbox_max[0] - m->bbox_min[0]);
    out[1] = m->bbox_min[1] + vn * (m->bbox_max[1] - m->bbox_min[1]);
}

/* A vertex of part pt in model space: through its part-to-model matrix (3 rows of 4, row-major). */
static void to_model(const g3c_part_t *pt, const float q[3], float o[3]) {
    const float *a = pt->m;
    for (int r = 0; r < 3; r++) o[r] = a[r * 4] * q[0] + a[r * 4 + 1] * q[1] + a[r * 4 + 2] * q[2] + a[r * 4 + 3];
}

int v3d_model_top_z(const g3c_cache_t *c, const g3c_model_t *m, float x, float y, float *z) {
    if (!m || !z) return 0;
    int hit = 0;
    float top = 0;
    for (uint32_t i = 0; i < m->nparts; i++) {
        const g3c_part_t *pt = &m->parts[i];
        if (!strncmp(pt->name, "extra", 5) || !g3c_part_drawn(m, i, G3C_INTACT)) continue;
        for (uint32_t k = 0; k < pt->nsub; k++) {
            const g3c_sub_t *sb = &pt->subs[k];
            if (sb->rgba[3] < 255 || (c && sb->tex < c->ntextures && (c->textures[sb->tex].flags & 1))) continue;
            if (sb->first > pt->nidx || sb->count > pt->nidx - sb->first) continue;
            for (uint32_t t = sb->first; t + 3 <= sb->first + sb->count; t += 3) {
                float p[3][3];
                int ok = 1;
                for (int v = 0; v < 3 && ok; v++) {
                    uint16_t ix = pt->idx[t + (uint32_t)v];
                    if (ix >= pt->nverts) ok = 0;
                    else to_model(pt, pt->verts[ix].pos, p[v]);
                }
                if (!ok) continue;
                /* barycentric in x, y; an upright triangle has no area there */
                float d = (p[1][1] - p[2][1]) * (p[0][0] - p[2][0]) + (p[2][0] - p[1][0]) * (p[0][1] - p[2][1]);
                if (fabsf(d) < 1e-12f) continue;
                float a = ((p[1][1] - p[2][1]) * (x - p[2][0]) + (p[2][0] - p[1][0]) * (y - p[2][1])) / d;
                float b = ((p[2][1] - p[0][1]) * (x - p[2][0]) + (p[0][0] - p[2][0]) * (y - p[2][1])) / d;
                float g = 1.0f - a - b;
                const float eps = -1e-5f;            /* the edges belong to the triangle */
                if (a < eps || b < eps || g < eps) continue;
                float zz = a * p[0][2] + b * p[1][2] + g * p[2][2];
                if (!hit || zz > top) top = zz, hit = 1;
            }
        }
    }
    if (hit) *z = top;
    return hit;
}
