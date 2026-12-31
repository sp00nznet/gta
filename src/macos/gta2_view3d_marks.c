/* gta2_view3d_marks.c: the GTA III markers and radar for GTA2 in 3D, pure C. See the header. */
#include "gta2_view3d_marks.h"

#include <math.h>
#include <string.h>

/* sub_004C7CF0's case labels (recomp_0021.c, L_004C7D0A .. L_004C7DF9). */
int v3d_tgt_class_of(uint32_t dest) {
    switch (dest) {
    case 0x004C7D0Au: return V3D_TGT_PERSON;         /* [t+0xC], sub_00461DB0, the ped's +0x2C4 */
    case 0x004C7D60u: return V3D_TGT_SPRITE;         /* [t+0], sub_00433B40, its own place: moves, never a place */
    case 0x004C7DA2u: return V3D_TGT_CAR;            /* [t+4], sub_004215B0, the car's sprite +0x50 */
    case 0x004C7DC1u: return V3D_TGT_OBJECT;         /* [t+8], sub_004828B0, the object's sprite */
    case 0x004C7DF9u: return V3D_TGT_PLACE;          /* the switch's end: the coordinates kept */
    default: return V3D_TGT_UNKNOWN;
    }
}

void v3d_tgt_classes(const uint32_t dest[V3D_TGT_KINDS], int ok, int out[V3D_TGT_KINDS]) {
    for (int k = 0; k < V3D_TGT_KINDS; k++) out[k] = ok ? v3d_tgt_class_of(dest[k]) : V3D_TGT_UNKNOWN;
}

int v3d_tgt_class(const int cls[V3D_TGT_KINDS], uint32_t kind) {
    return kind >= 1 && kind < V3D_TGT_KINDS ? cls[kind] : V3D_TGT_UNKNOWN;   /* 0: the target empty */
}

const char *v3d_tgt_class_name(int cls) {
    switch (cls) {
    case V3D_TGT_PERSON: return "person";
    case V3D_TGT_SPRITE: return "ped or sprite";
    case V3D_TGT_CAR: return "car";
    case V3D_TGT_OBJECT: return "object";
    case V3D_TGT_PLACE: return "place";
    default: return "unknown";
    }
}

unsigned v3d_marks_use(int marks3d, int radar) {
    unsigned u = 0;
    if (marks3d) u |= V3D_MARKS_CACHE | V3D_MARKS_MODELS;
    if (radar) u |= V3D_MARKS_CACHE | V3D_MARKS_RADAR;
    return u;
}

unsigned v3d_mark_plan(int in_view, int cls, int model_ok, int cyl_ok, int radar_ok) {
    unsigned p = 0;
    if (in_view) {
        p |= model_ok ? V3D_MARK_MODEL : V3D_MARK_SIMPLE;
        if (cls == V3D_TGT_PLACE && cyl_ok) p |= V3D_MARK_CYLINDER;   /* only a place: never under a car or a person */
    }
    if (radar_ok) p |= V3D_MARK_DOT;
    else if (!in_view) p |= V3D_MARK_EDGE;
    return p;
}

float v3d_mark_spin(double t_s) {
    double f = t_s / V3D_MARK_SPIN_S;
    f -= floor(f);
    return (float)(2.0 * M_PI * f);
}

/* p through part matrix m (3 rows x 4, row-major); with w 0 a direction. */
static void part_xform(const float m[12], const float p[3], float w, float out[3]) {
    for (int r = 0; r < 3; r++) out[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3] * w;
}

int v3d_mark_arrow(v3d_svert_t *o, int cap, const g3c_model_t *m, int tip_sign, float head_frac, const float tip[3],
                   float scale, float spin, const float eye[3], const float body[4], const float head[4]) {
    if (!m || !m->nparts || !m->parts) return 0;
    const g3c_part_t *pt = &m->parts[0];
    uint32_t ntri = pt->nidx / 3;
    if (!ntri || !pt->verts || !pt->idx) return 0;
    if ((uint64_t)ntri * 3 > (uint64_t)(cap > 0 ? cap : 0)) return -1;
    /* the extent of part 0 in model space: the axis through the middle of x, y; the tip at the tip's end of Z */
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (uint32_t i = 0; i < ntri * 3; i++) {
        uint16_t vi = pt->idx[i];
        if (vi >= pt->nverts) return 0;              /* the loader checks this; a model built otherwise draws nothing */
        float q[3];
        part_xform(pt->m, pt->verts[vi].pos, 1, q);
        for (int k = 0; k < 3; k++) lo[k] = fminf(lo[k], q[k]), hi[k] = fmaxf(hi[k], q[k]);
    }
    float len = hi[2] - lo[2];
    if (!(len > 1e-6f)) return 0;
    float up = tip_sign > 0 ? -1.0f : 1.0f;          /* half a turn about x for a tip at +Z: y and z change sign */
    float c[3] = { (lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f, tip_sign > 0 ? hi[2] : lo[2] };
    float s = V3D_MARK_LEN * scale / len, cs = cosf(spin), sn = sinf(spin);
    float v[3] = { eye[0] - tip[0], eye[1] - tip[1], eye[2] - tip[2] }, vl = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (vl > 1e-6f) v[0] /= vl, v[1] /= vl, v[2] /= vl;
    else v[0] = v[1] = v[2] = 0;                     /* the eye at the tip: every face 0.6 */
    float reach = head_frac * V3D_MARK_LEN * scale;
    /* The head's back face lies on the head's boundary itself (0.400 in Task 2's findings): within, by a hair's
     * tolerance; the shaft's nearest centroid is at 0.564 of the length. */
    float slack = 1e-3f * V3D_MARK_LEN * scale;
    v3d_svert_t *w = o;
    for (uint32_t t = 0; t < ntri; t++) {
        float p[3][3], nsum[3] = { 0, 0, 0 };
        for (int j = 0; j < 3; j++) {
            const g3c_vertex_t *vx = &pt->verts[pt->idx[3 * t + (uint32_t)j]];
            float q[3], n[3];
            part_xform(pt->m, vx->pos, 1, q);
            part_xform(pt->m, vx->nrm, 0, n);
            float x = (q[0] - c[0]) * s, y = (q[1] - c[1]) * s * up, z = (q[2] - c[2]) * s * up;
            p[j][0] = tip[0] + x * cs - y * sn, p[j][1] = tip[1] + x * sn + y * cs, p[j][2] = tip[2] + z;
            float ny = n[1] * up;
            nsum[0] += n[0] * cs - ny * sn, nsum[1] += n[0] * sn + ny * cs, nsum[2] += n[2] * up;
        }
        float nl = sqrtf(nsum[0] * nsum[0] + nsum[1] * nsum[1] + nsum[2] * nsum[2]);
        float dot = nl > 1e-6f ? (nsum[0] * v[0] + nsum[1] * v[1] + nsum[2] * v[2]) / nl : 0;
        float shade = 0.6f + 0.3f * fmaxf(0.0f, dot);
        float cz = (p[0][2] + p[1][2] + p[2][2]) / 3.0f - tip[2];
        const float *col = head_frac <= 0 || cz <= reach + slack ? head : body;
        for (int j = 0; j < 3; j++, w++) {
            memset(w, 0, sizeof *w);
            w->p[0] = p[j][0], w->p[1] = p[j][1], w->p[2] = p[j][2];
            w->col[0] = col[0] * shade, w->col[1] = col[1] * shade, w->col[2] = col[2] * shade, w->col[3] = col[3];
            w->info = V3D_SPR_FLAT;
        }
    }
    return (int)(w - o);
}

int v3d_mark_cylinder(v3d_svert_t *o, int cap, const g3c_model_t *m, const float foot[3], const float rgba[4]) {
    if (!m || !m->nparts || !m->parts) return 0;
    const g3c_part_t *pt = &m->parts[0];
    uint32_t ntri = pt->nidx / 3;
    if (!ntri || !pt->verts || !pt->idx) return 0;
    float rx = (m->bbox_max[0] - m->bbox_min[0]) * 0.5f, ry = (m->bbox_max[1] - m->bbox_min[1]) * 0.5f, r = fmaxf(rx, ry);
    if (!(r > 1e-6f)) return 0;
    if ((uint64_t)ntri * 3 > (uint64_t)(cap > 0 ? cap : 0)) return -1;
    for (uint32_t i = 0; i < ntri * 3; i++)
        if (pt->idx[i] >= pt->nverts) return 0;      /* the loader checks this; a model built otherwise draws nothing */
    float s = V3D_MARK_CYL_RADIUS * V3D_MARK_CYL_SCALE / r;
    float cx = (m->bbox_min[0] + m->bbox_max[0]) * 0.5f, cy = (m->bbox_min[1] + m->bbox_max[1]) * 0.5f;
    static const float rect[4] = { 0, 0, 1, 1 };
    v3d_svert_t *w = o;
    for (uint32_t t = 0; t < ntri; t++) {
        float a = 255.0f;                            /* the sub-mesh holding this triangle (the first, when none does) */
        if (pt->subs && pt->nsub) {
            a = pt->subs[0].rgba[3];
            for (uint32_t k = 0; k < pt->nsub; k++)
                if (3 * t >= pt->subs[k].first && 3 * t < pt->subs[k].first + pt->subs[k].count) a = pt->subs[k].rgba[3];
        }
        for (int j = 0; j < 3; j++, w++) {
            const g3c_vertex_t *vx = &pt->verts[pt->idx[3 * t + (uint32_t)j]];
            float q[3];
            part_xform(pt->m, vx->pos, 1, q);
            memset(w, 0, sizeof *w);
            w->p[0] = foot[0] + (q[0] - cx) * s, w->p[1] = foot[1] + (q[1] - cy) * s, w->p[2] = foot[2] + (q[2] - m->bbox_min[2]) * s;
            w->uv[0] = vx->uv[0], w->uv[1] = vx->uv[1];
            memcpy(w->rect, rect, sizeof w->rect);
            w->col[0] = rgba[0], w->col[1] = rgba[1], w->col[2] = rgba[2], w->col[3] = rgba[3] * a / 255.0f;
            w->info = 0;
        }
    }
    return (int)(w - o);
}
