/*
 * gta2_view3d_models_vk.c - Android Vulkan 3D GTA III cars (with dents, swinging doors,
 * wheels, paint, MatFX env map, headlights/brake/siren/roof/rear coronas, weapons in hand),
 * GTA III skinned people (Stage 1 + Stage 2 car/fall/combat poses), and GTA III street props
 * (lamps, hung heads, trees, loose objects, pickups, decals, traffic lights & lit lenses).
 * Mirrors src/macos/gta2_view3d_{cars,peds,props}.m.
 */
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "win32hle.h"
#include "gta2_cars3d.h"
#include "gta2_peds3d.h"
#include "gta2_peds3d_arms.h"
#include "gta2_peds3d_car.h"
#include "gta2_peds3d_fall.h"
#include "gta2_props3d.h"
#include "gta2_shots3d.h"
#include "gta2_view3d_carfit.h"
#include "gta2_view3d_carlight.h"
#include "gta2_vk_g3tex.h"
#include "gta2_view3d_vk_int.h"
#include "v3d_car_vert.spv.h"
#include "v3d_car_frag.spv.h"
#include "v3d_ped_vert.spv.h"
#include "v3d_ped_frag.spv.h"
#include "v3d_prop_vert.spv.h"
#include "v3d_prop_frag.spv.h"

int gta_menu_gta2_cars3d(void);
int gta_menu_gta2_fx3d(void);
int gta_menu_gta2_water3d(void);
int gta_menu_gta2_peds3d(void);
int gta_menu_gta2_props3d(void);
const char *gta_menu_gta2_cars3d_dir(char *buf, size_t n);
const char *gta_menu_gta2_peds3d_dir(char *buf, size_t n);
const char *gta_menu_gta2_props3d_dir(char *buf, size_t n);
const char *gta_menu_gta2_dir(char *buf, size_t n);

static int file_exists(const char *path) { struct stat st; return stat(path, &st) == 0; }
static double mod_now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }

/* ========================================================================
 * CARS (and weapons in hand)
 * ======================================================================== */

#define CAR_PI_F 3.14159265358979f
#define CAR_AMBIENT 0.55f
#define CAR_SUN 0.6f
#define CAR_ENV_STRENGTH 0.3f
#define CAR_KEYS 512
#define CAR_MAX_EXTRAS 16
#define CAR_MAX_TRANS 4096
#define CAR_MAX_POSES 512
#define CHAR_PAINT (12.0f / 255.0f)
#define CHAR_TEX 0.22f
#define CHAR_PRE 0.5f
#define ENGINE_LIFT 0.06f
#define ROOF_N 4

typedef struct {
    uint32_t first, count, tex;
    int16_t part;
    uint8_t paint, env, trans;
    int8_t door;
    float rgba[4];
} car_item_t;
typedef struct {
    int state;
    vkh_buf_t *vb, *ib;
    car_item_t *items;
    int nitems, extra[CAR_MAX_EXTRAS], nextra, wheel;
    float centre[3], radius;
} car_gmodel_t;
typedef struct { float d; int gm; float m[16], col[2][4], shade[4]; uint32_t first; int charred; } car_trans_t;
typedef struct { uint32_t car; v3d_car_pose_t pose; } car_pose_rec_t;
typedef struct { int8_t state; float p[3], rgb[3]; } roof_pt_t;
typedef struct { uint8_t done, waiting; uint32_t id[2], sprite; int mi; roof_pt_t d[ROOF_N]; } roof_key_t;
typedef struct { float m[16], col[4], shade[4], sun[4], light[4], camx[4], camy[4], misc[4]; } car_cd_t;

static g3c_cache_t g_cc;
static g3c_table_t g_ct;
static int g_c_open, g_c_failed, g_c_want_said = -1, g_c_seen_cars = -1, g_c_seen_fx = -1, g_c_exit;
static pthread_t g_c_thread;
static int g_c_thread_set;
static car_gmodel_t *g_cgm;
static vkh_tex_t **g_ctex;
static int8_t *g_ctex_state;
static int g_c_env = -1, g_c_shad[2] = { -1, -1 }, g_c_water = -1, g_c_corona = -1;
static int g_c_keymodel[CAR_KEYS];
static float g_c_key_scale[CAR_KEYS];
static vkh_pipe_t *g_c_pp_solid, *g_c_pp_trans;
static int g_c_gpu;
static v3d_motions_t g_c_motion;

static int g_c_frame_ok;
static uint8_t g_c_u[256];
static size_t g_c_ulen;
static float g_c_camx[4], g_c_camy[4];
static double g_c_game_t;
static const v3d_dmap_t *g_c_map;
static car_trans_t *g_c_trans;
static int g_c_ntrans, g_c_trans_next, g_c_trans_sorted;
static car_pose_rec_t g_c_pose[CAR_MAX_POSES];
static int g_c_npose;
static v3d_headlight_t g_c_head[V3D_HEADLIGHTS_MAX];
static int g_c_nhead, g_c_cl_slot;
static roof_key_t g_c_roof[CAR_KEYS];
static uint8_t g_c_roof_runs[65536];

static void car_gpu_models_free(void) {
    for (uint32_t i = 0; g_cgm && i < g_cc.nmodels; i++) {
        vkh_buf_release(g_cgm[i].vb), vkh_buf_release(g_cgm[i].ib);
        free(g_cgm[i].items);
    }
    free(g_cgm), g_cgm = NULL;
    for (uint32_t i = 0; g_ctex && i < g_cc.ntextures; i++) vkh_tex_release(g_ctex[i]);
    free(g_ctex), g_ctex = NULL;
    free(g_ctex_state), g_ctex_state = NULL;
}

static void car_cache_close(void) {
    if (!g_c_open) return;
    car_gpu_models_free();
    g3c_table_free(&g_ct);
    g3c_close(&g_cc);
    g_c_open = 0, g_c_env = -1, g_c_shad[0] = g_c_shad[1] = -1, g_c_water = -1, g_c_corona = -1;
    memset(&g_c_motion, 0, sizeof g_c_motion);
    memset(g_c_roof, 0, sizeof g_c_roof);
    memset(g_c_key_scale, 0, sizeof g_c_key_scale);
}

static void car_cache_open(void) {
    char dir[PATH_MAX], idir[PATH_MAX], table[PATH_MAX], why[512];
    if (!gta_menu_gta2_cars3d_dir(dir, sizeof dir)) { g_c_failed = 1; return; }
    snprintf(table, sizeof table, "%s/gta2-gta3-cars.txt", dir);
    if (!file_exists(table) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(table, sizeof table, "%s/gta2-gta3-cars.txt", idir);
    if (g3c_open(&g_cc, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] cars: %s; boxes\n", why);
        g_c_failed = 1;
        return;
    }
    if (g3c_table_load(&g_ct, table, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] cars: table: %s; boxes\n", why);
        g3c_close(&g_cc);
        g_c_failed = 1;
        return;
    }
    g_cgm = calloc(g_cc.nmodels ? g_cc.nmodels : 1, sizeof *g_cgm);
    g_ctex = calloc(g_cc.ntextures ? g_cc.ntextures : 1, sizeof *g_ctex);
    g_ctex_state = calloc(g_cc.ntextures ? g_cc.ntextures : 1, 1);
    if (!g_cgm || !g_ctex || !g_ctex_state) {
        free(g_cgm), free(g_ctex), free(g_ctex_state), g_cgm = NULL, g_ctex = NULL, g_ctex_state = NULL;
        g3c_table_free(&g_ct), g3c_close(&g_cc);
        g_c_failed = 1;
        return;
    }
    for (int k = 0; k < CAR_KEYS; k++) g_c_keymodel[k] = -2;
    g_c_env = -1, g_c_shad[0] = g_c_shad[1] = -1, g_c_water = -1, g_c_corona = -1;
    for (uint32_t i = 0; i < g_cc.ntextures; i++) {
        if (!strcasecmp(g_cc.textures[i].name, "reflection01") || !strcasecmp(g_cc.textures[i].name, "xvehicleenv128")) g_c_env = (int)i;
        if (!strcasecmp(g_cc.textures[i].name, "shad_car")) g_c_shad[0] = (int)i;
        if (!strcasecmp(g_cc.textures[i].name, "shad_ped")) g_c_shad[1] = (int)i;
        if (!strcasecmp(g_cc.textures[i].name, "water_old")) g_c_water = (int)i;
        if (!strcasecmp(g_cc.textures[i].name, "corona")) g_c_corona = (int)i;
    }
    g_c_open = 1, g_c_failed = 0;
    fprintf(stderr, "[3d] cars: GTA III models from %s: %u models, %u textures (table %zu entries)\n",
            dir, g_cc.nmodels, g_cc.ntextures, g_ct.n);
}

void gta2_view3d_cars_start(void) {
    if (!g_gta2_3d_want) return;
    if (gta_menu_gta2_cars3d() || gta_menu_gta2_fx3d() || gta_menu_gta2_water3d() || gta_menu_gta2_peds3d()) car_cache_open();
    g_c_want_said = gta_menu_gta2_cars3d();
    g_c_seen_cars = gta_menu_gta2_cars3d() || gta_menu_gta2_peds3d();
    g_c_seen_fx = gta_menu_gta2_fx3d() || gta_menu_gta2_water3d();
}

static int car_gpu_init(void) {
    if (g_c_gpu) return g_c_gpu > 0 ? 0 : -1;
    g_c_gpu = -1;
    static const vkh_binding_t b[4] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[4] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT, 24 },
        { 3, 0, VK_FORMAT_R8G8B8A8_UNORM, 32 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_car_vert, .vs_n = gta2_spv_v3d_car_vert_size,
        .fs = gta2_spv_v3d_car_frag, .fs_n = gta2_spv_v3d_car_frag_size,
        .layout = { .bindings = b, .nbindings = 4, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 4, .stride = sizeof(g3c_vertex_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_none() },
    };
    g_c_pp_solid = vkh_pipe_graphics(&d);
    d.blend[0] = v3d_vk_blend_alpha();
    g_c_pp_trans = vkh_pipe_graphics(&d);
    if (!g_c_pp_solid || !g_c_pp_trans) return -1;
    g_c_gpu = 1;
    return 0;
}

static vkh_tex_t *car_texture(vkh_cmd_t *cmd, uint32_t i) {
    if (i >= g_cc.ntextures) return NULL;
    if (g_ctex_state[i]) return g_ctex_state[i] > 0 ? g_ctex[i] : NULL;
    g_ctex_state[i] = -1;
    int again;
    vkh_tex_t *x = v3d_vk_tex_from_g3t(cmd, &g_cc.textures[i], "cars", &again);
    if (!x) {
        if (again) g_ctex_state[i] = 0;                 /* a passing failure: tried again at the next sight */
        return NULL;
    }
    g_ctex[i] = x, g_ctex_state[i] = 1;
    return x;
}

static int8_t car_part_door(const g3c_model_t *m, const char *name) {
    static const char *const stem[G3C_DOORS] = { "door_lf", "door_rf", "door_lr", "door_rr" };
    for (int g = 0; g < G3C_DOORS; g++)
        if (!strncmp(name, stem[g], 7)) return m->door_mask & (1u << g) ? (int8_t)g : -1;
    return -1;
}

static int car_model_make(int mi) {
    car_gmodel_t *g = &g_cgm[mi];
    if (g->state) return g->state > 0 ? 0 : -1;
    g->state = -1;
    const g3c_model_t *m = &g_cc.models[mi];
    size_t nv = 0, ni = 0, ns = 0;
    for (uint32_t p = 0; p < m->nparts; p++) nv += m->parts[p].nverts, ni += m->parts[p].nidx, ns += m->parts[p].nsub;
    g3c_vertex_t *v = malloc(sizeof *v * (nv ? nv : 1));
    uint32_t *ix = malloc(sizeof *ix * (ni ? ni : 1));
    g->items = calloc(ns ? ns : 1, sizeof *g->items);
    if (!v || !ix || !g->items) {
        free(v), free(ix), free(g->items), g->items = NULL;
        return -1;
    }
    size_t ov = 0, oi = 0;
    g->nextra = 0;
    for (uint32_t p = 0; p < m->nparts; p++) {
        const g3c_part_t *pt = &m->parts[p];
        const float *a = pt->m;
        for (uint32_t k = 0; k < pt->nverts; k++) {
            g3c_vertex_t o = pt->verts[k];
            const float *q = pt->verts[k].pos, *n = pt->verts[k].nrm;
            for (int r = 0; r < 3; r++) {
                o.pos[r] = a[r * 4] * q[0] + a[r * 4 + 1] * q[1] + a[r * 4 + 2] * q[2] + a[r * 4 + 3];
                o.nrm[r] = a[r * 4] * n[0] + a[r * 4 + 1] * n[1] + a[r * 4 + 2] * n[2];
            }
            v[ov + k] = o;
        }
        for (uint32_t k = 0; k < pt->nidx; k++) ix[oi + k] = (uint32_t)ov + pt->idx[k];
        int8_t door = car_part_door(m, pt->name);
        for (uint32_t s = 0; s < pt->nsub; s++) {
            const g3c_sub_t *sb = &pt->subs[s];
            car_item_t *it = &g->items[g->nitems++];
            it->first = (uint32_t)oi + sb->first, it->count = sb->count, it->tex = sb->tex, it->part = (int16_t)p;
            it->paint = sb->paint, it->env = sb->envmap, it->door = door;
            for (int c = 0; c < 4; c++) it->rgba[c] = sb->rgba[c] / 255.0f;
            it->trans = sb->rgba[3] < 255 || (sb->tex < g_cc.ntextures && (g_cc.textures[sb->tex].flags & 1));
        }
        if (!strncmp(pt->name, "extra", 5) && g->nextra < CAR_MAX_EXTRAS) g->extra[g->nextra++] = (int)p;
        ov += pt->nverts, oi += pt->nidx;
    }
    g->vb = nv ? v3d_vk_buf_upload(v, sizeof *v * nv, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) : NULL;
    g->ib = ni ? v3d_vk_buf_upload(ix, sizeof *ix * ni, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) : NULL;
    free(v), free(ix);
    if (!g->vb || !g->ib) {
        vkh_buf_release(g->vb), vkh_buf_release(g->ib), g->vb = g->ib = NULL;
        free(g->items), g->items = NULL, g->nitems = 0;
        return -1;
    }
    for (int c = 0; c < 3; c++) g->centre[c] = 0.5f * (m->bbox_min[c] + m->bbox_max[c]);
    g->radius = 0.5f * (m->bbox_max[2] - m->bbox_min[2]);
    g->wheel = -1;
    if (m->wheel_name[0]) {
        const g3c_model_t *w = g3c_model(&g_cc, m->wheel_name);
        if (w && car_model_make((int)(w - g_cc.models)) == 0) g->wheel = (int)(w - g_cc.models);
    }
    g->state = 1;
    return 0;
}

static void car_mul(const float a[16], const float b[16], float o[16]) {
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++) {
            float s = 0;
            for (int j = 0; j < 4; j++) s += a[j * 4 + k] * b[c * 4 + j];
            r[c * 4 + k] = s;
        }
    memcpy(o, r, sizeof r);
}

static void car_wheel_local(const float t[3], float z, float x, float s, const float c[3], float o[16]) {
    float cz = cosf(z), sz = sinf(z), cx = cosf(x), sx = sinf(x);
    float r[9] = { cz, sz, 0, -sz * cx, cz * cx, sx, sz * sx, -cz * sx, cx };
    memset(o, 0, 16 * sizeof(float));
    for (int col = 0; col < 3; col++)
        for (int row = 0; row < 3; row++) o[col * 4 + row] = r[col * 3 + row] * s;
    for (int row = 0; row < 3; row++) o[12 + row] = t[row] - (o[row] * c[0] + o[4 + row] * c[1] + o[8 + row] * c[2]);
    o[15] = 1;
}

static void car_cd_base(car_cd_t *d, const float m[16], const float shade[4], int dither) {
    memcpy(d->m, m, sizeof d->m);
    memcpy(d->shade, shade, sizeof d->shade);
    float s[3] = { -0.4f, -0.3f, 0.85f }, l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    d->sun[0] = s[0] / l, d->sun[1] = s[1] / l, d->sun[2] = s[2] / l, d->sun[3] = 0;
    memcpy(d->camx, g_c_camx, sizeof d->camx), memcpy(d->camy, g_c_camy, sizeof d->camy);
    d->misc[0] = dither ? 1.0f : 0.0f, d->misc[1] = d->misc[2] = d->misc[3] = 1.0f;
}

static void car_draw_item(vkh_cmd_t *cmd, const car_gmodel_t *g, const car_item_t *it, car_cd_t *d,
                          const float col[2][4], int charred) {
    static const float burnt[4] = { CHAR_PAINT, CHAR_PAINT, CHAR_PAINT, 1 };
    int paint = it->paint == 1 || it->paint == 2;
    const float *c = paint ? (charred ? burnt : col[it->paint - 1]) : it->rgba;
    d->col[0] = c[0], d->col[1] = c[1], d->col[2] = c[2], d->col[3] = it->rgba[3];
    vkh_tex_t *t = it->tex != G3C_NO_TEXTURE ? car_texture(cmd, it->tex) : NULL;
    vkh_tex_t *w = v3d_vk_white_tex(cmd);
    if (!w) return;
    d->light[0] = CAR_AMBIENT, d->light[1] = CAR_SUN, d->light[2] = t ? 1.0f : 0.0f;
    d->misc[1] = charred ? CHAR_TEX : 1.0f, d->misc[2] = charred ? CHAR_PRE : 1.0f;
    d->misc[3] = charred && !paint ? CHAR_TEX : 1.0f;
    vkh_tex_t *env = it->env && g_c_env >= 0 && !charred ? car_texture(cmd, (uint32_t)g_c_env) : NULL;
    d->light[3] = env ? CAR_ENV_STRENGTH : 0.0f;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
    if (v3d_vk_bind_ubo(cmd, 1, d, sizeof *d) != 0) return;
    vkh_set_tex(cmd, 2, t ? t : w, smp);
    vkh_set_tex(cmd, 3, env ? env : w, smp);
    vkh_draw_indexed(cmd, vkh_buf_handle(g->ib), (VkDeviceSize)it->first * 4, VK_INDEX_TYPE_UINT32, it->count, 0, 0, 1);
}

static void car_bind_frame(vkh_cmd_t *cmd, int trans) {
    vkh_set_pipe(cmd, trans ? g_c_pp_trans : g_c_pp_solid);
    vkh_set_depth(cmd, 1, trans ? 0 : 1, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    v3d_vk_bind_ubo(cmd, 0, g_c_u, g_c_ulen);
}

static void car_draw_model(vkh_cmd_t *cmd, int mi, const float m[16], const float col[2][4],
                           const float shade[4], int extra_part, float dist, int state, int charred,
                           const float door_m[][16], unsigned swung, uint32_t dents) {
    car_gmodel_t *g = &g_cgm[mi];
    const g3c_model_t *md = &g_cc.models[mi];
    car_cd_t d;
    car_cd_base(&d, m, shade, shade[3] < 0.999f);
    const float *bound = m;
    vkh_set_vertices(cmd, vkh_buf_handle(g->vb), 0);
    for (int i = 0; i < g->nitems; i++) {
        const car_item_t *it = &g->items[i];
        int skip = !g3c_part_drawn_dented(md, (uint32_t)it->part, state, dents);
        for (int k = 0; k < g->nextra; k++) skip |= g->extra[k] == it->part && it->part != extra_part;
        if (skip) continue;
        const float *im = door_m && it->door >= 0 && (swung >> it->door & 1u) ? door_m[it->door] : m;
        if (it->trans) {
            if (g_c_ntrans == CAR_MAX_TRANS) continue;
            car_trans_t *q = &g_c_trans[g_c_ntrans++];
            q->d = dist, q->gm = mi, memcpy(q->m, im, sizeof q->m), memcpy(q->col, col, sizeof q->col);
            memcpy(q->shade, shade, sizeof q->shade), q->first = (uint32_t)i, q->charred = charred;
            continue;
        }
        if (im != bound) memcpy(d.m, im, sizeof d.m), bound = im;
        car_draw_item(cmd, g, it, &d, col, charred);
    }
}

int gta2_view3d_cars_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], double game_t,
                              const v3d_dmap_t *map) {
    g_c_frame_ok = 0, g_c_ntrans = 0, g_c_trans_next = 0, g_c_trans_sorted = 0, g_c_npose = 0, g_c_nhead = 0, g_c_cl_slot = -2;
    if (g_c_exit) return 0;
    if (!g_c_thread_set) g_c_thread = pthread_self(), g_c_thread_set = 1;
    int want = gta_menu_gta2_cars3d(), fx = gta_menu_gta2_fx3d(), water = gta_menu_gta2_water3d(), people = gta_menu_gta2_peds3d();
    if (want != g_c_want_said) {
        fprintf(stderr, "[3d] cars: %s (the option)\n", want ? "GTA III models" : "boxes");
        g_c_want_said = want;
    }
    g_c_camx[0] = view[0], g_c_camx[1] = view[4], g_c_camx[2] = view[8], g_c_camx[3] = 0;
    g_c_camy[0] = view[1], g_c_camy[1] = view[5], g_c_camy[2] = view[9], g_c_camy[3] = 0;
    g_c_failed = g3c_retry_latch(g_c_failed, &g_c_seen_cars, &g_c_seen_fx, want || people, fx || water);
    if (!want && !fx && !water && !people) {
        if (g_c_open) car_cache_close();
        return 0;
    }
    if (!g_c_open && !g_c_failed) car_cache_open();
    if (!g_c_open || !want) return 0;
    if (car_gpu_init() != 0) return 0;
    if (!g_c_trans && !(g_c_trans = malloc(sizeof *g_c_trans * CAR_MAX_TRANS))) return 0;
    if (ulen > sizeof g_c_u) return 0;
    memcpy(g_c_u, u, ulen), g_c_ulen = ulen;
    g_c_game_t = game_t, g_c_map = map;
    v3d_motion_frame(&g_c_motion);
    car_bind_frame(cmd, 0);
    g_c_frame_ok = 1;
    return 1;
}

static int car_model_of(int key) {
    if (key < 0) return -1;
    if (key < CAR_KEYS && g_c_keymodel[key] != -2) return g_c_keymodel[key] < 0 ? -1 : g_c_keymodel[key];
    const g3c_entry_t *en = g3c_table_get(&g_ct, key);
    int r = -1;
    if (en && !en->none) {
        int alt = 0;
        const g3c_model_t *m = g3c_entry_model(&g_cc, en, &alt);
        if (m) r = (int)(m - g_cc.models);
    }
    if (key < CAR_KEYS) g_c_keymodel[key] = r;
    return r;
}

static const roof_key_t *car_roof_measure(const v3d_car_t *car, int mi, const g3c_model_t *m, int flip) {
    if (car->key < 0 || car->key >= CAR_KEYS || car->sprite == V3D_CAR_NO_SPRITE) return NULL;
    uint32_t id[2];
    gta2_view3d_style_id(id);
    roof_key_t *k = &g_c_roof[car->key];
    if (k->done && k->id[0] == id[0] && k->id[1] == id[1] && k->sprite == car->sprite && k->mi == mi) return k;
    if (!v3d_carlight_measure_ready(car->part_ok, car->deltas)) { k->done = 0, k->waiting = 1; return NULL; }
    memset(k, 0, sizeof *k);
    k->done = 1, k->id[0] = id[0], k->id[1] = id[1], k->sprite = car->sprite, k->mi = mi;
    int wh[2] = { 0, 0 }, spr = 0;
    uint32_t pal[256];
    for (int i = 0; i < ROOF_N; i++) {
        roof_pt_t *d = &k->d[i];
        int dn = v3d_carlight_bit(V3D_CL_ROOF_A + i);
        uint32_t size = 0;
        int r = gta2_view3d_car_delta(car->sprite, dn, g_c_roof_runs, sizeof g_c_roof_runs, &size);
        float px[2], xy[2], z;
        uint8_t rgb[3];
        if (r == 0) { d->state = 0; continue; }
        if (r > 0 && !spr) spr = gta2_view3d_car_sprite(car->sprite, wh, pal) == 0 ? 1 : -1;
        if (r < 0 || spr < 0 || v3d_delta_centroid(g_c_roof_runs, size, wh[0], wh[1], 0, px) <= 0 ||
            v3d_delta_colour(g_c_roof_runs, size, pal, rgb) <= 0) {
            d->state = -1;
            continue;
        }
        if (flip)
            px[0] = (car->part[0] + car->part[2]) * (float)wh[0] - px[0],
            px[1] = (car->part[1] + car->part[3]) * (float)wh[1] - px[1];
        v3d_delta_to_model(px, wh[0], wh[1], car->part, m, xy);
        if (!v3d_model_top_z(&g_cc, m, xy[0], xy[1], &z)) { d->state = -1; continue; }
        d->state = 1, d->p[0] = xy[0], d->p[1] = xy[1], d->p[2] = z;
        for (int c = 0; c < 3; c++) d->rgb[c] = rgb[c] / 255.0f;
    }
    return k;
}

static void car_lights(vkh_cmd_t *cmd, const v3d_car_t *car, int mi, const g3c_model_t *m, const float mat[16],
                       int flip, const float fwd[2]) {
    static const float head_rgb[3] = V3D_CL_HEAD_RGB, brake_rgb[3] = V3D_CL_BRAKE_RGB;
    const uint32_t heads_brakes = 1u << V3D_CL_HEAD_L | 1u << V3D_CL_HEAD_R | 1u << V3D_CL_BRAKE_L | 1u << V3D_CL_BRAKE_R;
    const roof_key_t *rk = car_roof_measure(car, mi, m, flip);
    if (!(car->alpha > 0)) return;
    int model = car->key >= 0 && car->key < 256 ? car->key : -1;
    uint32_t lit = v3d_carlight_lit(car->deltas, model, car->cari[0]);
    if (!lit) return;
    if (g_c_cl_slot == -2) {
        vkh_tex_t *t = g_c_corona >= 0 ? car_texture(cmd, (uint32_t)g_c_corona) : NULL;
        g_c_cl_slot = t ? gta2_view3d_corona_slot_vk(t) : -1;
    }
    float bright = gta2_view3d_corona_bright();
    for (int l = V3D_CL_HEAD_L; l <= V3D_CL_BRAKE_R && (lit & heads_brakes); l++) {
        if (!(lit >> l & 1u)) continue;
        float p[3], w[3];
        if (!v3d_carlight_point(m, l, flip, p)) continue;
        for (int r = 0; r < 3; r++) w[r] = mat[r] * p[0] + mat[4 + r] * p[1] + mat[8 + r] * p[2] + mat[12 + r];
        int head = l == V3D_CL_HEAD_L || l == V3D_CL_HEAD_R;
        if (head && g_c_nhead < V3D_HEADLIGHTS_MAX) {
            v3d_headlight_t *h = &g_c_head[g_c_nhead++];
            memcpy(h->pos, w, sizeof h->pos), h->fwd[0] = fwd[0], h->fwd[1] = fwd[1], h->alpha = car->alpha;
        }
        float in = v3d_carlight_intensity(l, bright, car->alpha);
        if (!(in > 0) || g_c_cl_slot < 0) continue;
        if (head) gta2_view3d_corona_add(g_c_cl_slot, w, V3D_CL_HEAD_SIZE, head_rgb, in);
        else gta2_view3d_corona_add(g_c_cl_slot, w, V3D_CL_BRAKE_SIZE, brake_rgb, in);
    }
    for (int i = 0; i < ROOF_N; i++) {
        int l = V3D_CL_ROOF_A + i;
        if (!(lit >> l & 1u)) continue;
        const roof_pt_t *d = rk ? &rk->d[i] : NULL;
        if (!d || d->state != 1) continue;
        float w[3];
        for (int r = 0; r < 3; r++) w[r] = mat[r] * d->p[0] + mat[4 + r] * d->p[1] + mat[8 + r] * d->p[2] + mat[12 + r];
        w[2] += V3D_CL_ROOF_LIFT;
        float in = v3d_carlight_intensity(l, bright, car->alpha);
        if (!(in > 0) || g_c_cl_slot < 0) continue;
        gta2_view3d_corona_add(g_c_cl_slot, w, V3D_CL_SIREN_SIZE, d->rgb, in);
    }
}

int gta2_view3d_cars_draw_vk(vkh_cmd_t *cmd, const v3d_car_t *car) {
    if (!g_c_frame_ok) return 0;
    int mi = car_model_of(car->key);
    if (mi < 0 || car_model_make(mi) != 0) return 0;
    const g3c_model_t *m = &g_cc.models[mi];
    const g3c_entry_t *en = g3c_table_get(&g_ct, car->key);
    car_gmodel_t *g = &g_cgm[mi];

    v3d_car_place_t pl;
    v3d_car_place(car->corner, &pl);
    float fwd[2] = { pl.fwd[0], pl.fwd[1] };
    float yaw = v3d_car_yaw(fwd);
    float fit[12];
    int used_alt = en && strcmp(m->name, en->name);
    float escale = g3c_entry_scale(en, used_alt);
    g3c_fit(m, pl.len * escale, 1.0f, fit);
    float s = fit[10];
    float pitch = v3d_car_pitch(g_c_map, &pl);
    float shift = g3c_entry_at_shift(en, pl.len, used_alt);
    float mc[3] = { pl.centre[0] + fwd[0] * shift, pl.centre[1] + fwd[1] * shift, pl.centre[2] };
    if (en && en->flip) fwd[0] = -fwd[0], fwd[1] = -fwd[1], pitch = -pitch;
    const car_gmodel_t *wg = g->wheel >= 0 ? &g_cgm[g->wheel] : NULL;
    float wr = wg ? wg->radius * m->wheel_scale : 0, low = m->bbox_min[2];
    for (uint32_t k = 0; wg && k < m->nwheels; k++) if (m->wheels[k].pos[2] - wr < low) low = m->wheels[k].pos[2] - wr;
    float mat[16];
    v3d_car_matrix(fit, s * (m->bbox_min[2] - low), pitch, fwd, mc, mat);

    uint8_t prim[3], sec[3], grey[3] = { 128, 128, 128 };
    g3c_pick_colour(m, car->roof_ok ? car->roof : grey, prim, sec);
    float col[2][4] = {
        { prim[0] / 255.0f, prim[1] / 255.0f, prim[2] / 255.0f, 1 },
        { sec[0] / 255.0f, sec[1] / 255.0f, sec[2] / 255.0f, 1 }
    };
    float shade[4] = { car->shade[0], car->shade[1], car->shade[2], car->alpha };
    const float *eye = (const float *)(const void *)(g_c_u + 64);
    float dist = hypotf(hypotf(mc[0] - eye[0], mc[1] - eye[1]), mc[2] - eye[2]);
    int extra = g->nextra ? g->extra[v3d_car_extra(car->car, g->nextra)] : -1;
    int burnt = en && en->burnt, state = g3c_car_state(car->damage, car->stage), charred = g3c_charred(state, burnt);
    uint32_t dents = car->deltas & G3C_DENT_MASK;
    if (en && en->flip) dents = g3c_dents_flip(dents);
    int dent = g3c_dent_state(state, burnt), emit = g3c_emit_state(state, burnt, car->wreck_countdown);
    const v3d_motion_t *was = v3d_motion_find(&g_c_motion, car->car);
    float dt = was && g_c_game_t > was->t ? (float)(g_c_game_t - was->t) : 0.0f;
    v3d_motion_t *mo = v3d_motion_note(&g_c_motion, car->car, pl.centre, yaw, g_c_game_t, wr * s);
    float door_m[G3C_DOORS][16], frac[G3C_DOORS] = { 0 };
    unsigned swung = 0;
    if (mo && gta_menu_gta2_peds3d())
        for (int i = 0; i < car->ndoors && i < 4; i++) {
            int gd = g3pc_flip_door(g3pc_door_map(car->ndoors, car->door_rx, car->door_ry, i), en && en->flip);
            if (gd < 0 || !(m->door_mask & (1u << gd)) || (swung >> gd & 1u)) continue;
            mo->door[gd] = g3pc_door_ease(mo->door[gd], car->door_frame[i], dt);
            float d34[12], d44[16];
            g3pc_door_matrix(m->door[gd], gd, mo->door[gd], V3D_DOOR_MAX_DEG, d34);
            v3d_mat44_of_rows34(d34, d44);
            car_mul(mat, d44, door_m[gd]);
            frac[gd] = mo->door[gd], swung |= 1u << gd;
        }
    car_draw_model(cmd, mi, mat, col, shade, extra, dist, dent, charred, door_m, swung, dents);
    if (g_c_npose < CAR_MAX_POSES) {
        car_pose_rec_t *r = &g_c_pose[g_c_npose++];
        r->car = car->car;
        memcpy(r->pose.m, mat, sizeof r->pose.m);
        r->pose.scale_frame = s;
        r->pose.scale = car->key < CAR_KEYS ? g3pc_key_scale(&g_c_key_scale[car->key], s) : s;
        r->pose.model = m, r->pose.flip = en && en->flip;
        memcpy(r->pose.door_frac, frac, sizeof r->pose.door_frac);
    }
    gta2_view3d_shadow_car(mc[0], mc[1], mc[2], yaw, 0.5f * (m->bbox_max[1] - m->bbox_min[1]) * s,
                           0.5f * (m->bbox_max[0] - m->bbox_min[0]) * s, car->alpha);
    if (!charred) car_lights(cmd, car, mi, m, mat, en && en->flip, pl.fwd);
    if (emit != G3C_INTACT) {
        float ep[3] = { 0, 0.75f * m->bbox_max[1], 0.6f * m->bbox_max[2] }, w[3];
        if (m->has_engine) memcpy(ep, m->engine, sizeof ep);
        for (int r = 0; r < 3; r++) w[r] = mat[r] * ep[0] + mat[4 + r] * ep[1] + mat[8 + r] * ep[2] + mat[12 + r];
        w[2] += ENGINE_LIFT;
        gta2_view3d_fx_engine(car->car, emit, w);
    }
    if (wg) {
        float spin = mo ? mo->spin : 0, steer = mo ? mo->steer : 0;
        if (en && en->flip) spin = -spin;
        for (uint32_t k = 0; k < m->nwheels; k++) {
            const char *n = m->wheels[k].name;
            int left = n[6] == 'l', front = n[7] == 'f';
            float w[16], wm[16];
            car_wheel_local(m->wheels[k].pos, (front ? -steer : 0) + (left ? CAR_PI_F : 0),
                            left ? spin : -spin, m->wheel_scale, wg->centre, w);
            car_mul(mat, w, wm);
            car_draw_model(cmd, g->wheel, wm, col, shade, -1, dist, dent, charred, NULL, 0, 0);
        }
    }
    return 1;
}

int gta2_view3d_cars_headlights(const v3d_headlight_t **out) { *out = g_c_head; return g_c_frame_ok ? g_c_nhead : 0; }

int gta2_view3d_cars_pose(uint32_t car, v3d_car_pose_t *out) {
    for (int i = 0; car && i < g_c_npose; i++)
        if (g_c_pose[i].car == car) { *out = g_c_pose[i].pose; return 1; }
    return 0;
}

static int car_far_first(const void *a, const void *b) {
    float x = ((const car_trans_t *)a)->d, y = ((const car_trans_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

int gta2_view3d_cars_glass_vk(vkh_cmd_t *cmd, float d) {
    if (!g_c_frame_ok || g_c_trans_next >= g_c_ntrans) return 0;
    if (!g_c_trans_sorted) qsort(g_c_trans, (size_t)g_c_ntrans, sizeof *g_c_trans, car_far_first), g_c_trans_sorted = 1;
    if (!(g_c_trans[g_c_trans_next].d > d)) return 0;
    car_bind_frame(cmd, 1);
    int bound = -1, n = 0;
    for (; g_c_trans_next < g_c_ntrans && g_c_trans[g_c_trans_next].d > d; g_c_trans_next++, n++) {
        const car_trans_t *q = &g_c_trans[g_c_trans_next];
        const car_gmodel_t *g = &g_cgm[q->gm];
        if (bound != q->gm) vkh_set_vertices(cmd, vkh_buf_handle(g->vb), 0), bound = q->gm;
        car_cd_t c;
        car_cd_base(&c, q->m, q->shade, 0);
        car_draw_item(cmd, g, &g->items[q->first], &c, q->col, q->charred);
    }
    return n;
}

void gta2_view3d_cars_end_vk(vkh_cmd_t *cmd) {
    gta2_view3d_cars_glass_vk(cmd, -1.0f);
    g_c_frame_ok = 0;
}

const g3c_cache_t *gta2_view3d_cars_cache(void) { return g_c_open && !g_c_exit ? &g_cc : NULL; }
const g3c_model_t *gta2_view3d_cars_weapon_model(const char *name) { return g3c_weapon(gta2_view3d_cars_cache(), name); }
int gta2_view3d_cars_weapons_state(void) {
    const g3c_cache_t *c = gta2_view3d_cars_cache();
    return !c ? 0 : c->version >= 3 ? 1 : -1;
}

int gta2_view3d_cars_weapon_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const char *name, const float m[12],
                               const float shade[3], float alpha) {
    const g3c_model_t *w = name && m && shade ? gta2_view3d_cars_weapon_model(name) : NULL;
    if (!w || !u || !ulen || car_gpu_init() != 0) return 0;
    int mi = (int)(w - g_cc.models);
    if (car_model_make(mi) != 0) return 0;
    const car_gmodel_t *g = &g_cgm[mi];
    float m44[16], sh[4] = { shade[0], shade[1], shade[2], alpha };
    static const float white[2][4] = { { 1, 1, 1, 1 }, { 1, 1, 1, 1 } };
    v3d_mat44_of_rows34(m, m44);
    car_cd_t d;
    car_cd_base(&d, m44, sh, 0);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_vertices(cmd, vkh_buf_handle(g->vb), 0);
    if (v3d_vk_bind_ubo(cmd, 0, u, ulen) != 0) return 0;
    for (int pass = 0; pass < 2; pass++) {
        vkh_set_pipe(cmd, pass ? g_c_pp_trans : g_c_pp_solid);
        vkh_set_depth(cmd, 1, pass ? 0 : 1, VK_COMPARE_OP_LESS);
        d.misc[0] = pass || alpha >= 0.999f ? 0.0f : 1.0f;
        for (int i = 0; i < g->nitems; i++)
            if (g->items[i].trans == pass) car_draw_item(cmd, g, &g->items[i], &d, white, 0);
    }
    return 1;
}

vkh_tex_t *gta2_view3d_cars_texture_vk(vkh_cmd_t *cmd, uint32_t i) { return g_c_open && !g_c_exit ? car_texture(cmd, i) : NULL; }
int gta2_view3d_cars_water_texture(void) { return !g_c_open || g_c_exit ? -2 : g_c_water; }
int gta2_view3d_cars_shadow_textures(int idx[2]) {
    if (!g_c_open || g_c_exit) return 0;
    idx[0] = g_c_shad[0], idx[1] = g_c_shad[1];
    return 1;
}

void gta2_view3d_cars_exit(void) {
    g_c_exit = 1;
    if (g_c_thread_set && pthread_equal(pthread_self(), g_c_thread)) {
        car_cache_close();
        free(g_c_trans), g_c_trans = NULL;
        gta2_view3d_shadow_exit();
        gta2_view3d_corona_exit();
        g_c_pp_solid = g_c_pp_trans = NULL, g_c_gpu = 0;
    }
}

/* ========================================================================
 * PEDS (skinned people, Stage 1 + Stage 2 car/fall/combat)
 * ======================================================================== */

#define PED_AMBIENT 0.55f
#define PED_SUN 0.6f
#define PED_MAX_RIGID 8
#define PED_PAL_N (G3P_MAX_BONES + PED_MAX_RIGID)
#define PED_TICKS_PER_S 30
#define V3D_PED_YAW 0.0f
#define V3D_WEAPON_FIX { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }
#define PED_FOOT_MIN 0.3f
#define PED_FOOT_MAX 2.0f

#define U_PULLED 0x01u
#define U_RHS 0x02u
#define U_SEAT_SHIFT 2
#define U_SHUFFLED 0x20u
#define U_SEATED 0x40u
#define U_ST18 0x80u
#define U_JACKED 0x100u

typedef struct { uint32_t first, count, tex; float rgba[4]; } ped_item_t;
typedef struct {
    int state, shared_bufs;
    vkh_buf_t *vb, *ib;
    ped_item_t *items;
    int nitems, nrigid, rigid_bone[PED_MAX_RIGID];
    float rigid_m[PED_MAX_RIGID][12];
    const g3p_anim_t *anim[G3P_CLIPS];
    float dur[G3P_CLIPS], stride[G3P_CLIPS], foot;
    const g3p_anim_t *fall[G3PF_ROLES];
    int8_t fall_face[G3PF_ROLES];
    const g3p_anim_t *set_anim[G3PA_SETS][G3P_CLIPS];
    float set_dur[G3PA_SETS][G3P_CLIPS], set_stride[G3PA_SETS][G3P_CLIPS];
    uint32_t arm_mask[G3PA_MAX_CLIPS];
    int hand;
} ped_pmodel_t;
typedef struct { float col[4], shade[4], sun[4], light[4]; } ped_pd_t;
typedef struct { uint32_t ped; float pos[3], dir[3]; } ped_muzzle_t;

static g3p_cache_t g_pc;
static g3p_table_t g_pt;
static g3p_groups_t g_pg;
static int g_p_open, g_p_failed, g_p_want_said = -1, g_p_exit;
static pthread_t g_p_thread;
static int g_p_thread_set;
static ped_pmodel_t *g_pm;
static vkh_tex_t **g_ptex;
static int8_t *g_ptex_state;
static int16_t g_p_name_model[G3P_TABLE_NAMES];
static g3p_pool_t g_p_pool;
static const g3p_anim_t *g_p_car_anim[G3PC_CLIPS][2];
static const char *g_p_arm_name[G3PA_MAX_CLIPS];
static const g3p_anim_t *g_p_arm_anim[G3PA_MAX_CLIPS];
static int g_p_arm_n;
static vkh_pipe_t *g_p_pp;
static int g_p_gpu, g_p_frame_ok, g_p_bound;
static uint8_t g_p_u[256];
static size_t g_p_ulen;
static double g_p_prev_t;
static int g_p_have_t;
static float g_p_dt;
static uint64_t g_p_tick;
static ped_muzzle_t g_p_muzzle[V3D_MUZZLES];
static int g_p_nmuzzle;

static void ped_gpu_models_free(void) {
    for (uint32_t i = 0; g_pm && i < g_pc.nmodels; i++) {
        if (!g_pm[i].shared_bufs) vkh_buf_release(g_pm[i].vb), vkh_buf_release(g_pm[i].ib);
        free(g_pm[i].items);
    }
    free(g_pm), g_pm = NULL;
    for (uint32_t i = 0; g_ptex && i < g_pc.ntextures; i++) vkh_tex_release(g_ptex[i]);
    free(g_ptex), g_ptex = NULL;
    free(g_ptex_state), g_ptex_state = NULL;
}

static void ped_cache_close(void) {
    if (!g_p_open) return;
    ped_gpu_models_free();
    memset(g_p_car_anim, 0, sizeof g_p_car_anim);
    memset(g_p_arm_anim, 0, sizeof g_p_arm_anim);
    g3p_close(&g_pc);
    g_p_open = 0;
    g3p_pool_init(&g_p_pool, PED_TICKS_PER_S);
}

static void ped_config_path(const char *dir, const char *name, char *out, size_t n) {
    char idir[PATH_MAX];
    snprintf(out, n, "%s/%s", dir, name);
    if (!file_exists(out) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(out, n, "%s/%s", idir, name);
}

static void ped_cache_open(void) {
    char dir[PATH_MAX], table[PATH_MAX], groups[PATH_MAX], why[512];
    if (!gta_menu_gta2_peds3d_dir(dir, sizeof dir)) { g_p_failed = 1; return; }
    ped_config_path(dir, "gta2-gta3-peds.txt", table, sizeof table);
    ped_config_path(dir, "gta3-ped-animgroups.txt", groups, sizeof groups);
    if (g3p_open(&g_pc, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] peds: %s; sprites\n", why);
        g_p_failed = 1;
        return;
    }
    if (g3p_table_load(&g_pt, table, why, sizeof why) != 0 || g3p_groups_load(&g_pg, groups, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] peds: %s; sprites\n", why);
        g3p_close(&g_pc);
        g_p_failed = 1;
        return;
    }
    g_pm = calloc(g_pc.nmodels ? g_pc.nmodels : 1, sizeof *g_pm);
    g_ptex = calloc(g_pc.ntextures ? g_pc.ntextures : 1, sizeof *g_ptex);
    g_ptex_state = calloc(g_pc.ntextures ? g_pc.ntextures : 1, 1);
    if (!g_pm || !g_ptex || !g_ptex_state) {
        free(g_pm), free(g_ptex), free(g_ptex_state), g_pm = NULL, g_ptex = NULL, g_ptex_state = NULL;
        g3p_close(&g_pc);
        g_p_failed = 1;
        return;
    }
    for (int i = 0; i < G3P_TABLE_NAMES; i++) g_p_name_model[i] = -2;
    for (int c = 0; c < G3PC_CLIPS; c++)
        for (int r = 0; r < 2; r++) g_p_car_anim[c][r] = g3p_anim(&g_pc, g3pc_clip_name(c, r));
    g_p_arm_n = g3pa_clip_names(g_p_arm_name, G3PA_MAX_CLIPS);
    for (int k = 0; k < g_p_arm_n; k++) g_p_arm_anim[k] = g3p_anim(&g_pc, g_p_arm_name[k]);
    g3p_pool_init(&g_p_pool, PED_TICKS_PER_S);
    g_p_have_t = 0, g_p_open = 1, g_p_failed = 0;
    fprintf(stderr, "[3d] peds: GTA III people from %s: %u models, %u clips, %u textures\n",
            dir, g_pc.nmodels, g_pc.nanims, g_pc.ntextures);
}

void gta2_view3d_peds_start(void) {
    if (!g_gta2_3d_want) return;
    if (gta_menu_gta2_peds3d()) ped_cache_open();
    g_p_want_said = gta_menu_gta2_peds3d();
}

static int ped_gpu_init(void) {
    if (g_p_gpu) return g_p_gpu > 0 ? 0 : -1;
    g_p_gpu = -1;
    static const vkh_binding_t b[4] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[6] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32_SFLOAT, 24 },
        { 3, 0, VK_FORMAT_R8G8B8A8_UNORM, 32 },
        { 4, 0, VK_FORMAT_R8G8B8A8_UNORM, 36 },
        { 5, 0, VK_FORMAT_R8G8B8A8_UINT, 40 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_ped_vert, .vs_n = gta2_spv_v3d_ped_vert_size,
        .fs = gta2_spv_v3d_ped_frag, .fs_n = gta2_spv_v3d_ped_frag_size,
        .layout = { .bindings = b, .nbindings = 4, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 6, .stride = sizeof(g3p_vertex_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_none() },
    };
    g_p_pp = vkh_pipe_graphics(&d);
    if (!g_p_pp) return -1;
    g_p_gpu = 1;
    return 0;
}

static vkh_tex_t *ped_texture(vkh_cmd_t *cmd, uint32_t i) {
    if (i >= g_pc.ntextures) return NULL;
    if (g_ptex_state[i]) return g_ptex_state[i] > 0 ? g_ptex[i] : NULL;
    g_ptex_state[i] = -1;
    int again;
    vkh_tex_t *x = v3d_vk_tex_from_g3t(cmd, &g_pc.textures[i], "peds", &again);
    if (!x) {
        if (again) g_ptex_state[i] = 0;                 /* a passing failure: tried again at the next sight */
        return NULL;
    }
    g_ptex[i] = x, g_ptex_state[i] = 1;
    return x;
}

static void ped_m34_mul(const float a[12], const float b[12], float o[12]) {
    float r[12];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
        r[i * 4 + 3] += a[i * 4 + 3];
    }
    memcpy(o, r, sizeof r);
}
static void ped_m34_apply(const float m[12], const float v[3], float o[3]) {
    for (int i = 0; i < 3; i++) o[i] = m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2] + m[i * 4 + 3];
}

static float ped_posed_min_z(const g3p_model_t *m, const g3p_anim_t *a, float t) {
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], lo = INFINITY;
    g3p_pose_full(m, a, t, NULL, 0.0f, 0.0f, 1, pal, world);
    for (uint32_t i = 0; i < m->nparts; i++) {
        const g3p_part_t *p = &m->parts[i];
        float rm[12], o[3];
        if (p->bone >= 0) g3p_rigid_matrix(world[p->bone], p->m, rm);
        for (uint32_t k = 0; k < p->nverts; k++) {
            const g3p_vertex_t *v = &p->verts[k];
            if (p->bone >= 0) ped_m34_apply(rm, v->pos, o);
            else {
                o[2] = 0;
                for (int j = 0; j < 4; j++) {
                    float q[3];
                    if (!v->w[j]) continue;
                    ped_m34_apply(pal[v->bone[j]], v->pos, q);
                    o[2] += v->w[j] / 255.0f * q[2];
                }
            }
            if (o[2] < lo) lo = o[2];
        }
    }
    return lo;
}

static int ped_gpu_index(int mi) {
    const g3p_model_t *m = &g_pc.models[mi];
    if (!m->shared) return mi;
    for (int j = 0; j < mi; j++) if (!g_pc.models[j].shared && g_pc.models[j].parts == m->parts) return j;
    return mi;
}

static int ped_model_make(int mi) {
    ped_pmodel_t *g = &g_pm[mi];
    if (g->state) return g->state > 0 ? 0 : -1;
    g->state = -1;
    const g3p_model_t *m = &g_pc.models[mi];
    int src = ped_gpu_index(mi);
    for (int k = 0; k < G3P_CLIPS; k++) {
        const char *name = g3p_group_clip(&g_pg, m->group, k);
        g->anim[k] = name ? g3p_anim(&g_pc, name) : NULL;
        g->dur[k] = g->anim[k] ? g->anim[k]->duration : 0;
        g->stride[k] = g3p_anim_stride(g->anim[k]);
        if (!g->anim[k] && k != G3P_SPRINT) return -1;
    }
    g->nrigid = 0;
    for (uint32_t p = 0; p < m->nparts; p++) {
        if (m->parts[p].bone < 0) continue;
        if (g->nrigid == PED_MAX_RIGID) return -1;
        g->rigid_bone[g->nrigid] = m->parts[p].bone;
        memcpy(g->rigid_m[g->nrigid], m->parts[p].m, sizeof g->rigid_m[0]);
        g->nrigid++;
    }
    g->foot = -ped_posed_min_z(m, g->anim[G3P_IDLE], 0.0f);
    if (!(g->foot >= PED_FOOT_MIN && g->foot <= PED_FOOT_MAX)) return -1;
    {
        const g3p_anim_t *stand = g->anim[G3P_IDLE], *fc[8], *bc[8];
        int nf = g3pf_fwd_ncand < 8 ? g3pf_fwd_ncand : 8, nb = g3pf_back_ncand < 8 ? g3pf_back_ncand : 8;
        for (int r = 0; r < G3PF_ROLES; r++) {
            const char *name = g3pf_role_clip(r);
            g->fall[r] = name ? g3p_anim(&g_pc, name) : NULL;
            g->fall_face[r] = (int8_t)g3pf_end_facing(m, stand, g->fall[r]);
        }
        for (int k = 0; k < nf; k++) fc[k] = g3p_anim(&g_pc, g3pf_fwd_cand[k]);
        for (int k = 0; k < nb; k++) bc[k] = g3p_anim(&g_pc, g3pf_back_cand[k]);
        g->fall[G3PF_FWD] = g3pf_pick(m, stand, -1, fc, nf), g->fall_face[G3PF_FWD] = g->fall[G3PF_FWD] ? -1 : 0;
        g->fall[G3PF_BACK] = g3pf_pick(m, stand, 1, bc, nb), g->fall_face[G3PF_BACK] = g->fall[G3PF_BACK] ? 1 : 0;
    }
    {
        static const float w0[G3P_MAX_BONES][12];
        float h[12];
        for (int set = 0; set < G3PA_SETS; set++)
            for (int k = 0; k < G3P_CLIPS; k++) {
                const char *name = g3pa_set_clip(set, k);
                const g3p_anim_t *a = name ? g3p_anim(&g_pc, name) : NULL;
                g->set_anim[set][k] = a ? a : g->anim[k];
                g->set_dur[set][k] = a ? a->duration : g->dur[k];
                g->set_stride[set][k] = a ? g3p_anim_stride(a) : g->stride[k];
            }
        for (int k = 0; k < g_p_arm_n; k++) g->arm_mask[k] = g3pa_upper_mask(m, g_p_arm_anim[k]);
        g->hand = g3pa_hand_matrix(m, w0, h) == 0;
    }
    if (src != mi) {
        if (ped_model_make(src) != 0) return -1;
        ped_pmodel_t *s = &g_pm[src];
        g->vb = s->vb, g->ib = s->ib, g->shared_bufs = 1;
        g->items = malloc(sizeof *g->items * (size_t)(s->nitems ? s->nitems : 1));
        if (!g->items) { g->vb = g->ib = NULL; return -1; }
        memcpy(g->items, s->items, sizeof *g->items * (size_t)s->nitems), g->nitems = s->nitems;
        g->state = 1;
        return 0;
    }
    size_t nv = 0, ni = 0, ns = 0;
    for (uint32_t p = 0; p < m->nparts; p++) nv += m->parts[p].nverts, ni += m->parts[p].nidx, ns += m->parts[p].nsub;
    g3p_vertex_t *v = malloc(sizeof *v * (nv ? nv : 1));
    uint32_t *ix = malloc(sizeof *ix * (ni ? ni : 1));
    g->items = calloc(ns ? ns : 1, sizeof *g->items);
    if (!v || !ix || !g->items) { free(v), free(ix), free(g->items), g->items = NULL; return -1; }
    size_t ov = 0, oi = 0;
    int r = 0;
    g->nitems = 0;
    for (uint32_t p = 0; p < m->nparts; p++) {
        const g3p_part_t *pt = &m->parts[p];
        memcpy(v + ov, pt->verts, sizeof *v * pt->nverts);
        if (pt->bone >= 0) {
            for (uint32_t k = 0; k < pt->nverts; k++) {
                memset(v[ov + k].w, 0, 4), memset(v[ov + k].bone, 0, 4);
                v[ov + k].w[0] = 255, v[ov + k].bone[0] = (uint8_t)(G3P_MAX_BONES + r);
            }
            r++;
        }
        for (uint32_t k = 0; k < pt->nidx; k++) ix[oi + k] = (uint32_t)ov + pt->idx[k];
        for (uint32_t s = 0; s < pt->nsub; s++) {
            const g3c_sub_t *sb = &pt->subs[s];
            ped_item_t *it = &g->items[g->nitems++];
            it->first = (uint32_t)oi + sb->first, it->count = sb->count, it->tex = sb->tex;
            for (int c = 0; c < 4; c++) it->rgba[c] = sb->rgba[c] / 255.0f;
        }
        ov += pt->nverts, oi += pt->nidx;
    }
    g->vb = nv ? v3d_vk_buf_upload(v, sizeof *v * nv, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) : NULL;
    g->ib = ni ? v3d_vk_buf_upload(ix, sizeof *ix * ni, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) : NULL;
    free(v), free(ix);
    if (!g->vb || !g->ib) {
        vkh_buf_release(g->vb), vkh_buf_release(g->ib), g->vb = g->ib = NULL;
        free(g->items), g->items = NULL, g->nitems = 0;
        return -1;
    }
    g->state = 1;
    return 0;
}

static int ped_model_of_name(const char *name) {
    ptrdiff_t i = (name - g_pt.names[0]) / G3P_NAME;
    int k = i >= 0 && i < G3P_TABLE_NAMES && name == g_pt.names[i] ? (int)i : -1;
    if (k >= 0 && g_p_name_model[k] != -2) return g_p_name_model[k];
    const g3p_model_t *m = g3p_model(&g_pc, name);
    int r = m ? (int)(m - g_pc.models) : -1;
    if (k >= 0) g_p_name_model[k] = (int16_t)r;
    return r;
}

int gta2_view3d_peds_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, double game_t, uint64_t tick, int reset) {
    (void)cmd;
    g_p_frame_ok = 0, g_p_bound = 0, g_p_nmuzzle = 0;
    if (g_p_exit) return 0;
    if (!g_p_thread_set) g_p_thread = pthread_self(), g_p_thread_set = 1;
    int want = gta_menu_gta2_peds3d();
    if (want != g_p_want_said) {
        fprintf(stderr, "[3d] peds: %s (the option)\n", want ? "GTA III models" : "sprites");
        g_p_want_said = want;
    }
    if (!want) {
        if (g_p_open) ped_cache_close();
        g_p_failed = 0;
        return 0;
    }
    if (!g_p_open && !g_p_failed) ped_cache_open();
    if (!g_p_open || ped_gpu_init() != 0 || ulen > sizeof g_p_u) return 0;
    if (reset || !g_p_have_t || game_t < g_p_prev_t || tick < g_p_tick) g3p_pool_init(&g_p_pool, PED_TICKS_PER_S), g_p_dt = 0;
    else g_p_dt = (float)(game_t - g_p_prev_t);
    g_p_prev_t = game_t, g_p_have_t = 1, g_p_tick = tick;
    memcpy(g_p_u, u, ulen), g_p_ulen = ulen;
    g_p_frame_ok = 1;
    return 1;
}

static void ped_bind_frame(vkh_cmd_t *cmd) {
    vkh_set_pipe(cmd, g_p_pp);
    vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    v3d_vk_bind_ubo(cmd, 0, g_p_u, g_p_ulen);
    g_p_bound = 1;
}

static int ped_pick_model(int remap, int set, int is_player, uint32_t key, const char **name_out) {
    const char *name = g3p_table_pick(&g_pt, remap, set, is_player, key);
    if (!name) return -1;
    int mi = ped_model_of_name(name);
    if (mi < 0 || ped_model_make(mi) != 0) return -1;
    *name_out = name;
    return mi;
}

static void ped_submit(vkh_cmd_t *cmd, int mi, float pal[G3P_MAX_BONES][12], float world[G3P_MAX_BONES][12],
                       const float w[12], const float shade[3], float alpha, const float *shadow, float heading) {
    const ped_pmodel_t *g = &g_pm[mi];
    vkh_tex_t *wt = v3d_vk_white_tex(cmd);
    if (!wt) return;
    float out[PED_PAL_N][12];
    for (int i = 0; i < G3P_MAX_BONES; i++) ped_m34_mul(w, pal[i], out[i]);
    for (int r = 0; r < g->nrigid; r++) {
        float rm[12];
        g3p_rigid_matrix(world[g->rigid_bone[r]], g->rigid_m[r], rm);
        ped_m34_mul(w, rm, out[G3P_MAX_BONES + r]);
    }
    if (!g_p_bound) ped_bind_frame(cmd);
    vkh_set_vertices(cmd, vkh_buf_handle(g->vb), 0);
    if (v3d_vk_bind_ssbo(cmd, 1, out, sizeof out[0] * (size_t)(G3P_MAX_BONES + g->nrigid)) != 0) return;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
    ped_pd_t d;
    float sun[3] = { -0.4f, -0.3f, 0.85f }, l = sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
    d.sun[0] = sun[0] / l, d.sun[1] = sun[1] / l, d.sun[2] = sun[2] / l, d.sun[3] = 0;
    d.shade[0] = shade[0], d.shade[1] = shade[1], d.shade[2] = shade[2], d.shade[3] = alpha;
    for (int i = 0; i < g->nitems; i++) {
        const ped_item_t *it = &g->items[i];
        vkh_tex_t *t = it->tex != G3C_NO_TEXTURE ? ped_texture(cmd, it->tex) : NULL;
        memcpy(d.col, it->rgba, sizeof d.col);
        d.light[0] = PED_AMBIENT, d.light[1] = PED_SUN, d.light[2] = t ? 1.0f : 0.0f, d.light[3] = 0;
        if (v3d_vk_bind_ubo(cmd, 2, &d, sizeof d) != 0) continue;
        vkh_set_tex(cmd, 3, t ? t : wt, smp);
        vkh_draw_indexed(cmd, vkh_buf_handle(g->ib), (VkDeviceSize)it->first * 4, VK_INDEX_TYPE_UINT32, it->count, 0, 0, 1);
    }
    if (shadow) gta2_view3d_shadow_ped(shadow, heading, alpha);
}

static void ped_car_place(const v3d_car_pose_t *pose, const float at[3], float k, float w[12]) {
    float c[12], ts[12] = { k, 0, 0, at[0], 0, k, 0, at[1], 0, 0, k, at[2] };
    v3d_rows34_of_mat44(pose->m, c);
    ped_m34_mul(c, ts, w);
}

static g3p_act_t ped_fall_act(const g3p_anim_t *a, float t, int mode) {
    return (g3p_act_t){ a, t, mode, NULL, 0.0f, G3P_HOLD, G3P_ROOT_DROP_XY };
}
static g3pf_mem_t ped_fall_mem(const ped_pmodel_t *g, const g3p_slot_t *s, int *same) {
    g3pf_mem_t mem = g3pf_mem_unpack(s->user[1]);
    const g3p_anim_t *a = mem.role >= 0 && mem.role < G3PF_ROLES ? g->fall[mem.role] : NULL;
    g3p_act_t act = ped_fall_act(a, 0.0f, G3P_HOLD);
    *same = a && s->act_have && s->act_key == g3p_act_key(&act);
    return mem;
}

static void ped_muzzle_note(uint32_t ped, const char *name, const float mw[12]) {
    const g3c_model_t *wm = gta2_view3d_cars_weapon_model(name);
    ped_muzzle_t mz;
    if (!wm || !ped || !wm->has_muzzle) return;
    if (g3sh_muzzle(mw, wm->muzzle, wm->bbox_min, wm->bbox_max, mz.pos, mz.dir) != 0) return;
    if (g_p_nmuzzle >= V3D_MUZZLES) return;
    mz.ped = ped;
    g_p_muzzle[g_p_nmuzzle++] = mz;
}

int gta2_view3d_peds_muzzle(uint32_t ped, float pos[3], float dir[3]) {
    for (int i = 0; ped && i < g_p_nmuzzle; i++)
        if (g_p_muzzle[i].ped == ped) {
            memcpy(pos, g_p_muzzle[i].pos, sizeof g_p_muzzle[i].pos);
            memcpy(dir, g_p_muzzle[i].dir, sizeof g_p_muzzle[i].dir);
            return 1;
        }
    return 0;
}

static void ped_weapon_in_hand(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, float world[G3P_MAX_BONES][12],
                               const float w[12], const char *name) {
    const g3p_model_t *m = &g_pc.models[mi];
    int cache = gta2_view3d_cars_weapons_state();
    float hand[12];
    int have_hand = g_pm[mi].hand && g3pa_hand_matrix(m, world, hand) == 0;
    if (g3pa_weapon_reason(cache, cache > 0 && gta2_view3d_cars_weapon_model(name), have_hand) == G3PA_W_DRAWN) {
        static const float fix[12] = V3D_WEAPON_FIX;
        float mw[12];
        ped_m34_mul(w, hand, mw);
        ped_m34_mul(mw, fix, mw);
        int drawn = gta2_view3d_cars_weapon_vk(cmd, g_p_u, g_p_ulen, name, mw, p->shade, p->alpha);
        ped_bind_frame(cmd);
        if (drawn) ped_muzzle_note(p->ped, name, mw);
    }
}

static int ped_arm_index(const char *name) {
    for (int k = 0; name && k < g_p_arm_n; k++) if (!strcmp(g_p_arm_name[k], name)) return k;
    return -1;
}
static float ped_arm_time(const g3p_anim_t *a, float phase, float age) {
    if (phase >= 0.0f) return g3p_once_time(a, phase);
    return a->duration > 0.0f ? fmodf(age, a->duration) : 0.0f;
}

static int ped_draw_loco(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, g3p_slot_t *s, const g3pa_out_t *arm,
                         float speed, int clip) {
    const g3p_model_t *m = &g_pc.models[mi];
    const ped_pmodel_t *g = &g_pm[mi];
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_p_dt);
    if (!(sc > 0.0f)) return 0;
    int set = arm && arm->set > G3PA_SET_GROUP && arm->set < G3PA_SETS ? arm->set : G3PA_SET_GROUP;
    int was = g3pa_set_note(&s->user[2], set);
    if (was >= 0) g3pa_set_carry(s, g->set_dur[was], g->set_dur[set]);
    g3p_step(s, clip, speed, g->set_stride[set][clip], sc, g_p_dt, g->set_dur[set]);
    int same, up_role = -1;
    g3pf_mem_t mem = ped_fall_mem(g, s, &same);
    int up = g3pf_getup_next(&mem, same, s->act_age);
    if (up == G3PF_UP_GOING) up_role = mem.role;
    else if (up == G3PF_UP_START) {
        up_role = g3pf_getup_role(mem.facing);
        if (!g->fall[up_role]) up_role = -1;
    }
    g3p_locals_t l;
    if (up_role >= 0) {
        const g3p_anim_t *a = g->fall[up_role];
        g3p_act_t act = ped_fall_act(a, 0.0f, G3P_HOLD);
        g3p_act_step(s, g3p_act_key(&act), g_p_dt);
        act.t = g3p_once_time(a, s->act_age / G3PF_GETUP_S);
        g3p_act_locals(m, &act, &l);
        g3pf_out_t o = { up_role, s->act_age / G3PF_GETUP_S, G3P_HOLD };
        g3pf_mem_t now = g3pf_mem_after(p->state, &o, g->fall_face[up_role]);
        s->user[1] = g3pf_mem_pack(&now);
    } else if (arm) {
        int bi = ped_arm_index(arm->base), ui = ped_arm_index(arm->upper);
        const g3p_anim_t *base = bi >= 0 ? g_p_arm_anim[bi] : NULL, *upper = ui >= 0 ? g_p_arm_anim[ui] : NULL;
        g3p_act_t act = { .a = base, .up = upper, .root = G3P_ROOT_DROP_XY };
        g3p_act_step(s, g3pa_key(&act, set), g_p_dt);
        if (base) g3p_locals(m, base, ped_arm_time(base, arm->base_phase, s->act_age), G3P_HOLD, &l);
        else g3p_slot_locals(m, s, g->set_anim[set], &l);
        if (upper) {
            g3p_locals_t ul;
            g3p_locals(m, upper, ped_arm_time(upper, arm->up_phase, s->act_age), G3P_HOLD, &ul);
            g3p_locals_mix(m, &l, &ul, 1.0f, g->arm_mask[ui]);
        }
    } else {
        g3p_act_step(s, G3P_ACT_LOCO, g_p_dt);
        g3p_slot_locals(m, s, g->set_anim[set], &l);
    }
    if (up_role < 0) s->user[1] = 0;
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    if (p->state != 3 && p->state != 4) s->user[0] = 0;
    ped_submit(cmd, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    if (arm && arm->model) ped_weapon_in_hand(cmd, p, mi, world, w, arm->model);
    return 1;
}

static int ped_draw_door(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, g3p_slot_t *s) {
    const g3p_model_t *m = &g_pc.models[mi];
    const ped_pmodel_t *g = &g_pm[mi];
    uint32_t u = s->user[0];
    int clip = -1, st = p->state, exit = st == 7;
    float phase = 0;
    int rc = g3pc_door_phase(st, p->frame, p->ticks, p->per, (u & U_PULLED) != 0, &clip, &phase);
    int gcar = g3pc_door_map(p->ndoors, p->doors_rx, p->doors_ry, p->door), seat = -1;
    v3d_car_pose_t pose;
    float seatp[3];
    int anchored = 0;
    if (gta2_view3d_cars_pose(p->car, &pose) && pose.scale_frame > 0.0f) {
        int gm = g3pc_flip_door(gcar, pose.flip);
        seat = g3pc_seat_of_door(gm);
        anchored = gm >= 0 && (pose.model->door_mask >> gm & 1u) && g3pc_seat_pos(pose.model, seat, seatp) == 0;
    }
    int side = anchored ? g3pc_side_of_seat(seat)
             : gcar >= 0 ? g3pc_side_of_seat(g3pc_seat_of_door(gcar))
             : p->door_pt_ok && p->door_rx < 0;
    const g3p_anim_t *a = rc == 0 ? g_p_car_anim[clip][side] : NULL;
    const g3p_anim_t *ref = anchored ? g_p_car_anim[exit ? G3PC_GETOUT : G3PC_GETIN][side] : NULL;
    if ((rc == 0 && !a) || (anchored && !ref)) return 0;
    float sc = g3p_scale_step(s, anchored ? pose.scale : V3D_PED_BLOCKS_PER_UNIT, g_p_dt);
    if (!(sc > 0.0f)) return 0;
    float wn[12];
    if (anchored) {
        float root[3], anchor[3];
        g3p_root_at(m, ref, exit ? 0.0f : ref->duration, G3P_HOLD, root);
        seatp[2] += V3D_SEAT_LIFT;
        g3pc_anchor(seatp, root, anchor);
        ped_car_place(&pose, anchor, sc / pose.scale_frame, wn);
    } else {
        float at[3] = { p->pos[0], p->pos[1], p->pos[2] }, h = p->car_ok ? p->car_heading : p->heading;
        if (p->car_ok && p->door_pt_ok) {
            float fx = sinf(h), fy = -cosf(h), rx = cosf(h), ry = sinf(h);
            float l = -p->door_rx / 64.0f, f = p->door_ry / 64.0f;
            at[0] = p->car_pos[0] + l * rx + f * fx, at[1] = p->car_pos[1] + l * ry + f * fy, at[2] = p->car_pos[2];
        }
        g3p_world_matrix(h + V3D_PED_YAW, at, g->foot, sc, wn);
    }
    float w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    if (rc != 0) {
        if (g3p_act_hold(m, s, wn, pal, world) != 0) return 0;
        memcpy(w, wn, sizeof w);
    } else {
        if (clip == G3PC_PULLOUT) u |= U_PULLED;
        g3p_act_t act = { a, g3p_once_time(a, phase), G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_KEEP };
        g3p_act_step(s, g3p_act_key(&act), g_p_dt);
        g3p_locals_t l;
        g3p_act_locals(m, &act, &l);
        g3p_act_finish(m, s, &l, G3P_ROOT_KEEP, wn, pal, world, w);
    }
    s->user[0] = (st == 7 ? 0u : (u & U_PULLED)) | (side ? U_RHS : 0u) |
                 (anchored ? (uint32_t)(seat + 1) << U_SEAT_SHIFT : 0u);
    ped_submit(cmd, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    return 1;
}

static int ped_draw_jacked(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, g3p_slot_t *s) {
    const g3p_model_t *m = &g_pc.models[mi];
    const ped_pmodel_t *g = &g_pm[mi];
    const g3p_anim_t *a = g_p_car_anim[G3PC_JACKED][0];
    if (!a) return 0;
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_p_dt);
    if (!(sc > 0.0f)) return 0;
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    float ph = g3p_game_phase(p->frame, (float)p->ticks, p->per, 4);
    if (ph < 0.0f) {
        if (g3p_act_hold(m, s, wn, pal, world) != 0) return 0;
        memcpy(w, wn, sizeof w);
    } else {
        g3p_act_t act = { a, g3p_once_time(a, ph), G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_DROP_XY };
        g3p_act_step(s, g3p_act_key(&act), g_p_dt);
        g3p_locals_t l;
        g3p_act_locals(m, &act, &l);
        g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    }
    s->user[0] = U_JACKED;
    ped_submit(cmd, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    return 1;
}

static int ped_draw_held(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, g3p_slot_t *s) {
    const g3p_model_t *m = &g_pc.models[mi];
    const ped_pmodel_t *g = &g_pm[mi];
    if (!s->act_have) { s->user[0] = 0; return 0; }
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_p_dt);
    if (!(sc > 0.0f)) return 0;
    float wn[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    if (g3p_act_hold(m, s, wn, pal, world) != 0) return 0;
    ped_submit(cmd, mi, pal, world, wn, p->shade, p->alpha, p->pos, p->heading);
    return 1;
}

static int ped_draw_fall(vkh_cmd_t *cmd, const v3d_ped_t *p, int mi, g3p_slot_t *s, const g3pf_out_t *o) {
    const g3p_model_t *m = &g_pc.models[mi];
    const ped_pmodel_t *g = &g_pm[mi];
    const g3p_anim_t *a = o->role >= 0 && o->role < G3PF_ROLES ? g->fall[o->role] : NULL;
    int clock = (p->frame >= 0 && p->ticks >= 0) || o->mode == G3P_LOOP || o->phase >= 1.0f;
    if (!a || !clock) return ped_draw_held(cmd, p, mi, s);
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_p_dt);
    if (!(sc > 0.0f)) return 0;
    g3p_act_t act = ped_fall_act(a, 0.0f, o->mode);
    g3p_act_step(s, g3p_act_key(&act), g_p_dt);
    act.t = o->phase < 0.0f ? s->act_age : g3p_once_time(a, o->phase);
    g3p_locals_t l;
    g3p_act_locals(m, &act, &l);
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    g3pf_mem_t now = g3pf_mem_after(p->state, o, g->fall_face[o->role]);
    s->user[1] = g3pf_mem_pack(&now);
    s->user[0] = 0;
    ped_submit(cmd, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    return 1;
}

int gta2_view3d_peds_draw_vk(vkh_cmd_t *cmd, const v3d_ped_t *p) {
    if (!g_p_frame_ok || !p->ped) return 0;
    int st = p->state;
    int loco = v3d_ped_gate(st), door = (st == 6 || st == 7 || st == 9) && p->car, st8 = st == 8, st18 = st == 18;
    if (!st18 && (p->flags & 0x02000000u)) return 0;
    if (!st18 && !door && p->in_car) return 0;
    const char *name = NULL;
    int mi = ped_pick_model(p->remap, p->set, p->is_player, p->ped, &name);
    if (mi < 0) return 0;
    g3p_slot_t *s = g3p_pool_get(&g_p_pool, p->ped, name, p->tick_pos, g_p_tick);
    if (!s) return 0;
    if (door) return ped_draw_door(cmd, p, mi, s);
    if (st8 && ((s->user[0] & (U_SEATED | U_ST18 | U_JACKED)) || !s->act_have)) return ped_draw_jacked(cmd, p, mi, s);
    if (st18) {
        int r = 0;
        if (!(p->flags & 0x02000000u) && !p->in_car) r = ped_draw_held(cmd, p, mi, s);
        s->user[0] = U_ST18;
        return r;
    }
    int same;
    g3pf_mem_t mem = ped_fall_mem(&g_pm[mi], s, &same);
    g3pf_in_t in = { st, p->frame, p->ticks, p->per, p->flags, p->psub, -1, 0, !s->act_have };
    g3pf_in_prev(&in, &mem, same, (s->user[0] & U_JACKED) != 0);
    g3pf_out_t out;
    if (g3pf_action(&in, &out) == G3PF_DRAW) return ped_draw_fall(cmd, p, mi, s, &out);
    float speed = 0.0f;
    int clip = G3P_IDLE;
    if (loco || st == 3 || st == 4) {
        speed = g3p_speed_note(s, p->tick_pos, g_p_tick, PED_TICKS_PER_S);
        clip = g3p_choose_hyst(s->clip, speed, V3D_PED_WALK_MIN, V3D_PED_RUN_MIN, V3D_PED_HYST);
    }
    if (st == 4 && (p->frame < 0 || p->ticks < 0)) return ped_draw_held(cmd, p, mi, s);
    g3pa_in_t ain = { st, p->frame, p->ticks, p->per, p->flags, p->weapon, clip };
    g3pa_out_t aout;
    if (g3pa_action(&ain, &aout) == G3PA_DRAW) return ped_draw_loco(cmd, p, mi, s, &aout, speed, clip);
    if (loco) return ped_draw_loco(cmd, p, mi, s, NULL, speed, clip);
    return ped_draw_held(cmd, p, mi, s);
}

int gta2_view3d_peds_seated_vk(vkh_cmd_t *cmd, const v3d_seated_t *q) {
    if (!g_p_frame_ok) return 0;
    v3d_car_pose_t pose;
    if (!gta2_view3d_cars_pose(q->car, &pose) || !(pose.scale_frame > 0.0f)) return 0;
    if (q->seat == V3D_SEAT_PAST) return 0;
    int ms = g3pc_flip_seat(q->seat, pose.flip), driver = q->seat == G3PC_SEAT_DRIVER;
    float seatp[3];
    if (ms < 0 || g3pc_seat_pos(pose.model, ms, seatp) != 0) return 0;
    const char *name = NULL;
    int mi = ped_pick_model(q->remap, q->set, q->is_player, q->key, &name);
    const g3p_anim_t *sit = g_p_car_anim[driver ? G3PC_SIT : G3PC_SITP][0], *sh = g_p_car_anim[G3PC_SHUFFLE][1];
    if (mi < 0 || !sit) return 0;
    const g3p_model_t *m = &g_pc.models[mi];
    float wp[3];
    for (int r = 0; r < 3; r++) wp[r] = pose.m[r] * seatp[0] + pose.m[4 + r] * seatp[1] + pose.m[8 + r] * seatp[2] + pose.m[12 + r];
    g3p_slot_t *s = g3p_pool_get(&g_p_pool, q->key, name, wp, g_p_tick);
    float sc = s ? g3p_scale_step(s, pose.scale, g_p_dt) : 0.0f;
    if (!(sc > 0.0f)) return 0;
    uint32_t u = s->user[0];
    int shuffle = 0;
    if (driver && ms == G3PC_SEAT_DRIVER && (u & U_RHS) && !(u & U_SHUFFLED)) {
        if (!sh) return 0;
        g3p_act_t sa = { sh, 0.0f, G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_KEEP };
        if (s->act_key == g3p_act_key(&sa) && s->act_age >= sh->duration) u |= U_SHUFFLED;
        else shuffle = 1;
    }
    float anchor[3] = { seatp[0], seatp[1], seatp[2] + V3D_SEAT_LIFT };
    g3p_act_t act = { sit, 0.0f, G3P_LOOP, NULL, 0.0f, G3P_LOOP, G3P_ROOT_KEEP };
    if (shuffle) {
        float re[3];
        g3p_root_at(m, sh, sh->duration, G3P_HOLD, re);
        g3pc_anchor(anchor, re, anchor);
        act.a = sh, act.mode = G3P_HOLD;
    }
    g3p_act_step(s, g3p_act_key(&act), g_p_dt);
    act.t = s->act_age;
    g3p_locals_t l;
    g3p_act_locals(m, &act, &l);
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    ped_car_place(&pose, anchor, sc / pose.scale_frame, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_KEEP, wn, pal, world, w);
    s->user[0] = (u & (U_RHS | U_SHUFFLED)) | U_SEATED | (uint32_t)(ms + 1) << U_SEAT_SHIFT;
    ped_submit(cmd, mi, pal, world, w, q->shade, q->alpha, NULL, 0.0f);
    return 1;
}

void gta2_view3d_peds_end(void) { g_p_frame_ok = 0; }

void gta2_view3d_peds_exit(void) {
    g_p_exit = 1;
    if (g_p_thread_set && pthread_equal(pthread_self(), g_p_thread)) {
        ped_cache_close();
        g_p_pp = NULL, g_p_gpu = 0;
    }
}

/* ========================================================================
 * PROPS (street lamps, hung lamp heads, trees, loose objects, pickups, signals)
 * ======================================================================== */

#define PROP_AMBIENT 0.55f
#define PROP_POOL 16384
#define PROP_CELLS (256 * 256 * 8)
#define PROP_VIS_MAX 1024
#define PROP_SIGNALS 64
#define PROP_SHADOW_CORE 0.7f
#define PROP_DISC_SIDES 8

typedef struct {
    int state[G3O_MAX_ATOMICS];
    vkh_buf_t *vb[G3O_MAX_ATOMICS], *ib[G3O_MAX_ATOMICS];
    uint8_t *trans[G3O_MAX_ATOMICS];
    int any_trans[G3O_MAX_ATOMICS];
    int hstate[G3O_MAX_ATOMICS];
    vkh_buf_t *hb[G3O_MAX_ATOMICS];
    uint32_t *hfirst[G3O_MAX_ATOMICS], *hcount[G3O_MAX_ATOMICS];
} prop_gmodel_t;
typedef struct { int mi, atomic, hung; uint32_t first, count, nvis; } prop_group_t;
typedef struct { float r[12]; float misc[4]; } prop_inst_t;
typedef struct { float d; uint32_t i; } prop_far_t;
typedef struct { float col[4], light[4]; } prop_od_t;

static g3o_cache_t g_oc;
static g3o_table_t g_ot;
static g3o_place_t g_op;
static uint8_t *g_o_skip_old;
static int g_o_open, g_o_placed, g_o_failed, g_o_want_said = -1, g_o_exit;
static pthread_t g_o_thread;
static int g_o_thread_set;
static prop_gmodel_t *g_ogm;
static vkh_tex_t **g_otex;
static int8_t *g_otex_state;
static uint32_t *g_o_gcount, *g_o_vis;
static prop_group_t *g_o_groups;
static int g_o_ngroups;
static float (*g_o_pos)[4];
static prop_far_t *g_o_far;
static vkh_buf_t *g_o_inst;
static vkh_pipe_t *g_o_pp_solid, *g_o_pp_blend;
static int g_o_gpu, g_o_trans_due;
static uint32_t g_o_map_gen = 1;
static g3o_spin_sizes_t g_o_spin_sz;

static struct { float pos[3], heading, head[3], m[12]; const g3o_model_t *md; } g_o_sig[PROP_SIGNALS];
static struct { uint32_t obj; float pos[3], heading; uint32_t gen; int rc; float m[12], head[3]; uint64_t frame; } g_o_fit[PROP_SIGNALS];
static int g_o_nsig;
static double g_o_spin_t;
static const void *g_o_u;
static size_t g_o_ulen;
static const v3d_dmap_t *g_o_map;
static uint64_t g_o_frame;
static g3o_vertex_t g_o_disc[PROP_DISC_SIDES * 3];

static void prop_gpu_models_free(void) {
    for (uint32_t i = 0; g_ogm && i < g_oc.nmodels; i++)
        for (int a = 0; a < G3O_MAX_ATOMICS; a++) {
            vkh_buf_release(g_ogm[i].vb[a]), vkh_buf_release(g_ogm[i].ib[a]), free(g_ogm[i].trans[a]);
            vkh_buf_release(g_ogm[i].hb[a]), free(g_ogm[i].hfirst[a]), free(g_ogm[i].hcount[a]);
        }
    free(g_ogm), g_ogm = NULL;
    for (uint32_t i = 0; g_otex && i < g_oc.ntextures; i++) vkh_tex_release(g_otex[i]);
    free(g_otex), g_otex = NULL;
    free(g_otex_state), g_otex_state = NULL;
}

static void prop_cache_close(void) {
    if (!g_o_open) return;
    prop_gpu_models_free();
    vkh_buf_release(g_o_inst), g_o_inst = NULL;
    free(g_o_skip_old), free(g_o_gcount), free(g_o_groups), free(g_o_pos), free(g_o_far), free(g_o_vis);
    g_o_skip_old = NULL, g_o_gcount = NULL, g_o_groups = NULL, g_o_pos = NULL, g_o_far = NULL, g_o_vis = NULL;
    g3o_place_free(&g_op);
    g3o_table_free(&g_ot);
    g3o_close(&g_oc);
    g_o_open = 0, g_o_placed = 0, g_o_ngroups = 0;
}

static void prop_cache_open(void) {
    char dir[PATH_MAX], idir[PATH_MAX], table[PATH_MAX], why[512];
    if (!gta_menu_gta2_props3d_dir(dir, sizeof dir)) { g_o_failed = 1; return; }
    snprintf(table, sizeof table, "%s/gta2-gta3-props.txt", dir);
    if (!file_exists(table) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(table, sizeof table, "%s/gta2-gta3-props.txt", idir);
    if (g3o_open(&g_oc, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] props: %s; tiles\n", why);
        g_o_failed = 1;
        return;
    }
    if (g3o_table_load(&g_ot, table, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] props: table: %s; tiles\n", why);
        g3o_close(&g_oc);
        g_o_failed = 1;
        return;
    }
    uint32_t nm = g_oc.nmodels ? g_oc.nmodels : 1, nt = g_oc.ntextures ? g_oc.ntextures : 1;
    g_ogm = calloc(nm, sizeof *g_ogm);
    g_otex = calloc(nt, sizeof *g_otex);
    g_otex_state = calloc(nt, 1);
    g_o_gcount = calloc((size_t)nm * G3O_MAX_ATOMICS * 2, sizeof *g_o_gcount);
    g_o_groups = calloc((size_t)nm * G3O_MAX_ATOMICS * 2, sizeof *g_o_groups);
    g_o_skip_old = calloc(PROP_CELLS, 1);
    g_o_pos = calloc(PROP_POOL, sizeof *g_o_pos);
    g_o_far = calloc(PROP_POOL, sizeof *g_o_far);
    g_o_vis = calloc(PROP_POOL, sizeof *g_o_vis);
    int pool = g3o_place_init(&g_op, PROP_POOL);
    g_o_open = 1;
    if (!g_ogm || !g_otex || !g_otex_state || !g_o_gcount || !g_o_groups || !g_o_skip_old || !g_o_pos || !g_o_far || !g_o_vis || pool != 0) {
        prop_cache_close();
        g_o_failed = 1;
        return;
    }
    g_o_failed = 0;
    fprintf(stderr, "[3d] props: GTA III models from %s: %u models, %u textures\n", dir, g_oc.nmodels, g_oc.ntextures);
}

void gta2_view3d_props_start(void) {
    if (!g_gta2_3d_want) return;
    if (gta_menu_gta2_props3d()) prop_cache_open();
    g_o_want_said = gta_menu_gta2_props3d();
}

static int prop_gpu_init(void) {
    if (g_o_gpu) return g_o_gpu > 0 ? 0 : -1;
    g_o_gpu = -1;
    static const vkh_binding_t b[5] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R8G8B8A8_UNORM, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_prop_vert, .vs_n = gta2_spv_v3d_prop_vert_size,
        .fs = gta2_spv_v3d_prop_frag, .fs_n = gta2_spv_v3d_prop_frag_size,
        .layout = { .bindings = b, .nbindings = 5, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 3, .stride = sizeof(g3o_vertex_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_none() },
    };
    g_o_pp_solid = vkh_pipe_graphics(&d);
    d.blend[0] = v3d_vk_blend_alpha();
    g_o_pp_blend = vkh_pipe_graphics(&d);
    if (!g_o_pp_solid || !g_o_pp_blend) return -1;
    g_o_gpu = 1;
    return 0;
}

static vkh_tex_t *prop_texture(vkh_cmd_t *cmd, uint32_t i) {
    if (i >= g_oc.ntextures) return NULL;
    if (g_otex_state[i]) return g_otex_state[i] > 0 ? g_otex[i] : NULL;
    g_otex_state[i] = -1;
    int again;
    vkh_tex_t *x = v3d_vk_tex_from_g3t(cmd, &g_oc.textures[i], "props", &again);
    if (!x) {
        if (again) g_otex_state[i] = 0;                 /* a passing failure: tried again at the next sight */
        return NULL;
    }
    g_otex[i] = x, g_otex_state[i] = 1;
    return x;
}

static int prop_model_make(int mi, int ai) {
    prop_gmodel_t *g = &g_ogm[mi];
    if (g->state[ai]) return g->state[ai] > 0 ? 0 : -1;
    g->state[ai] = -1;
    const g3o_model_t *m = &g_oc.models[mi];
    const g3o_atomic_t *a = &m->atomics[ai];
    uint32_t *ix = malloc(sizeof *ix * (a->nidx ? a->nidx : 1));
    g->trans[ai] = calloc(a->nsub ? a->nsub : 1, 1);
    if (!ix || !g->trans[ai] || !a->nverts || !a->nidx) { free(ix), free(g->trans[ai]), g->trans[ai] = NULL; return -1; }
    for (uint32_t k = 0; k < a->nidx; k++) ix[k] = a->idx[k];
    g->vb[ai] = v3d_vk_buf_upload(a->verts, sizeof *a->verts * a->nverts, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    g->ib[ai] = v3d_vk_buf_upload(ix, sizeof *ix * a->nidx, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    free(ix);
    if (!g->vb[ai] || !g->ib[ai]) { vkh_buf_release(g->vb[ai]), vkh_buf_release(g->ib[ai]), g->vb[ai] = g->ib[ai] = NULL; return -1; }
    for (uint32_t s = 0; s < a->nsub; s++) {
        const g3c_sub_t *sb = &a->subs[s];
        g->trans[ai][s] = sb->rgba[3] < 255 || (sb->tex < g_oc.ntextures && (g_oc.textures[sb->tex].flags & 1));
        g->any_trans[ai] |= g->trans[ai][s];
    }
    g->state[ai] = 1;
    return 0;
}

static int prop_head_make(int mi, int ai) {
    prop_gmodel_t *g = &g_ogm[mi];
    if (g->hstate[ai]) return g->hstate[ai] > 0 ? 0 : -1;
    g->hstate[ai] = -1;
    const g3o_model_t *m = &g_oc.models[mi];
    const g3o_atomic_t *a = &m->atomics[ai];
    uint32_t *ix = malloc(sizeof *ix * (a->nidx ? a->nidx : 1)), n;
    g->hfirst[ai] = calloc(a->nsub ? a->nsub : 1, sizeof *g->hfirst[ai]);
    g->hcount[ai] = calloc(a->nsub ? a->nsub : 1, sizeof *g->hcount[ai]);
    n = ix && g->hfirst[ai] && g->hcount[ai] ? g3o_head_tris(m, ai, ix, a->nidx, g->hfirst[ai], g->hcount[ai]) : 0;
    if (n) g->hb[ai] = v3d_vk_buf_upload(ix, sizeof *ix * n, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    free(ix);
    if (!g->hb[ai]) { free(g->hfirst[ai]), free(g->hcount[ai]), g->hfirst[ai] = g->hcount[ai] = NULL; return -1; }
    g->hstate[ai] = 1;
    return 0;
}

static int prop_floor_light(const v3d_dmap_t *m, float x, float y, float z) {
    int lv = (int)ceilf(z - 1e-3f) - 1;
    if (!m || !(x >= 0 && y >= 0 && x < 256 && y < 256) || lv < 0 || lv > 7) return 0;
    const uint8_t *b = v3d_block(m, (int)x, (int)y, lv);
    unsigned lid = b ? (unsigned)(b[8] | b[9] << 8) : 0;
    return lid & 0x3FF ? (int)(lid >> 10 & 3) : 0;
}

static uint32_t prop_group_key(const g3o_inst_t *in) {
    return ((uint32_t)(in->model - g_oc.models) * G3O_MAX_ATOMICS + (uint32_t)in->atomic) * 2 + (in->hung ? 1u : 0u);
}

static int prop_instances_make(const v3d_dmap_t *m) {
    uint32_t nk = g_oc.nmodels * G3O_MAX_ATOMICS * 2, n = g_op.n;
    vkh_buf_release(g_o_inst), g_o_inst = NULL;
    g_o_ngroups = 0;
    memset(g_o_gcount, 0, sizeof *g_o_gcount * nk);
    for (uint32_t i = 0; i < n; i++) g_o_gcount[prop_group_key(&g_op.inst[i])]++;
    uint32_t at = 0;
    for (uint32_t k = 0; k < nk; k++) {
        if (!g_o_gcount[k]) continue;
        int mi = (int)(k / 2 / G3O_MAX_ATOMICS), ai = (int)(k / 2 % G3O_MAX_ATOMICS), hung = (int)(k % 2);
        if (prop_model_make(mi, ai) != 0 || (hung && prop_head_make(mi, ai) != 0)) return -1;
        g_o_groups[g_o_ngroups++] = (prop_group_t){ mi, ai, hung, at, g_o_gcount[k], 0 };
        uint32_t c = g_o_gcount[k];
        g_o_gcount[k] = at, at += c;
    }
    if (!n) return 0;
    g_o_inst = vkh_buf_new(sizeof(prop_inst_t) * n, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VKH_HOST_WRITE);
    if (!g_o_inst) return -1;
    prop_inst_t *gi = (prop_inst_t *)vkh_buf_map(g_o_inst);
    for (uint32_t i = 0; i < n; i++) {
        const g3o_inst_t *in = &g_op.inst[i];
        const g3o_model_t *md = in->model;
        uint32_t slot = g_o_gcount[prop_group_key(in)]++;
        memcpy(gi[slot].r, in->m, sizeof gi[slot].r);
        int fl = prop_floor_light(m, in->m[3], in->m[7], in->m[11] + in->m[10] * md->bbox_min[2]);
        gi[slot].misc[0] = in->hung ? (float)in->light : (float)fl;
        gi[slot].misc[1] = gi[slot].misc[2] = gi[slot].misc[3] = 0;
        float c[3], h = 0, lo[3], hi[3];
        if (!in->hung || !g3o_head_box(md, in->atomic, lo, hi))
            memcpy(lo, md->bbox_min, sizeof lo), memcpy(hi, md->bbox_max, sizeof hi);
        for (int r = 0; r < 3; r++) {
            float mc = 0.5f * (lo[r] + hi[r]), e = hi[r] - lo[r];
            c[r] = mc, h += e * e;
        }
        for (int r = 0; r < 3; r++) g_o_pos[slot][r] = in->m[4 * r] * c[0] + in->m[4 * r + 1] * c[1] + in->m[4 * r + 2] * c[2] + in->m[4 * r + 3];
        g_o_pos[slot][3] = 0.5f * sqrtf(h) * in->m[10];
    }
    return 0;
}

static int prop_chunks_changed(const uint8_t *a, const uint8_t *b, uint8_t dirty[V3D_NCHUNK]) {
    static const uint8_t zero[V3D_CHUNK * 8];
    int n = 0;
    for (int ci = 0; ci < V3D_NCHUNK; ci++) {
        int cx = ci % 16, cy = ci / 16, diff = 0;
        for (int y = cy * V3D_CHUNK; y < cy * V3D_CHUNK + V3D_CHUNK && !diff; y++) {
            size_t o = ((size_t)y * 256 + (size_t)cx * V3D_CHUNK) * 8;
            diff = memcmp(a + o, b ? b + o : zero, V3D_CHUNK * 8) != 0;
        }
        if (diff && !dirty[ci]) dirty[ci] = 1, n++;
    }
    return n;
}

static int prop_drop(uint8_t dirty[V3D_NCHUNK]) {
    int n = g_o_open && g_o_placed ? prop_chunks_changed(g_op.skip, NULL, dirty) : 0;
    prop_cache_close();
    return n;
}

int gta2_view3d_props_map(const v3d_dmap_t *m, int anew, uint8_t dirty[V3D_NCHUNK]) {
    if (g_o_exit) return 0;
    if (!g_o_thread_set) g_o_thread = pthread_self(), g_o_thread_set = 1;
    int want = gta_menu_gta2_props3d();
    if (want != g_o_want_said) {
        fprintf(stderr, "[3d] props: %s (the option)\n", want ? "GTA III models" : "tiles");
        g_o_want_said = want;
    }
    if (!want) {
        int n = g_o_open ? prop_drop(dirty) : 0;
        g_o_failed = 0;
        return n;
    }
    if (!g_o_open && !g_o_failed) prop_cache_open();
    if (!g_o_open || !m) return 0;
    if (g_o_placed && !anew) return 0;
    if (prop_gpu_init() != 0) { g_o_failed = 1; return prop_drop(dirty); }
    int first = !g_o_placed;
    if (g_o_placed) memcpy(g_o_skip_old, g_op.skip, PROP_CELLS);
    else memset(g_o_skip_old, 0, PROP_CELLS);
    const char *st = v3d_style_name();
    g_o_map_gen++;
    if (anew == 2 || first) g3o_spin_sizes_clear(&g_o_spin_sz);
    g3o_place_map(&g_op, m, &g_ot, st, &g_oc);
    if (prop_instances_make(m) != 0) {
        g_o_placed = 1;
        memcpy(g_op.skip, g_o_skip_old, PROP_CELLS);
        int n = prop_drop(dirty);
        g_o_failed = 1;
        return n;
    }
    g_o_placed = 1;
    return prop_chunks_changed(g_o_skip_old, g_op.skip, dirty);
}

v3d_face_skip_fn gta2_view3d_props_skip(void **ctx) {
    if (g_o_open && g_o_placed && !g_o_exit) { *ctx = &g_op; return g3o_skip; }
    *ctx = NULL;
    return NULL;
}

static int prop_far_first(const void *a, const void *b) {
    float x = ((const prop_far_t *)a)->d, y = ((const prop_far_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void prop_draw_group(vkh_cmd_t *cmd, const prop_group_t *g, int trans) {
    const prop_gmodel_t *gm = &g_ogm[g->mi];
    const g3o_atomic_t *a = &g_oc.models[g->mi].atomics[g->atomic];
    const uint32_t *vis = g_o_vis + g->first;
    vkh_tex_t *wt = v3d_vk_white_tex(cmd);
    if (!wt) return;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
    vkh_set_vertices(cmd, vkh_buf_handle(gm->vb[g->atomic]), 0);
    VkBuffer ib = vkh_buf_handle(g->hung ? gm->hb[g->atomic] : gm->ib[g->atomic]);
    for (uint32_t off = 0; off < g->nvis; off += PROP_VIS_MAX) {
        uint32_t cnt = g->nvis - off < PROP_VIS_MAX ? g->nvis - off : PROP_VIS_MAX;
        if (v3d_vk_bind_ssbo(cmd, 2, vis + off, sizeof *vis * cnt) != 0) continue;
        for (uint32_t s = 0; s < a->nsub; s++) {
            const g3c_sub_t *sb = &a->subs[s];
            uint32_t icount = g->hung ? gm->hcount[g->atomic][s] : sb->count;
            uint32_t ifirst = g->hung ? gm->hfirst[g->atomic][s] : sb->first;
            if (gm->trans[g->atomic][s] != trans || !icount) continue;
            vkh_tex_t *t = sb->tex != G3C_NO_TEXTURE ? prop_texture(cmd, sb->tex) : NULL;
            prop_od_t d = {
                { sb->rgba[0] / 255.0f, sb->rgba[1] / 255.0f, sb->rgba[2] / 255.0f, sb->rgba[3] / 255.0f },
                { PROP_AMBIENT, t ? 1.0f : 0.0f, trans ? 1.0f : 0.0f, 1.0f }
            };
            if (v3d_vk_bind_ubo(cmd, 3, &d, sizeof d) != 0) continue;
            vkh_set_tex(cmd, 4, t ? t : wt, smp);
            vkh_draw_indexed(cmd, ib, (VkDeviceSize)ifirst * 4, VK_INDEX_TYPE_UINT32, icount, 0, 0, cnt);
        }
    }
}

void gta2_view3d_props_draw_trans_vk(vkh_cmd_t *cmd, const void *u, size_t ulen) {
    if (!g_o_trans_due) return;
    g_o_trans_due = 0;
    if (g_o_exit || !g_o_open || !g_o_placed || !g_o_inst || g_o_gpu <= 0 || !g_o_ngroups) return;
    vkh_set_pipe(cmd, g_o_pp_blend);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, u, ulen) != 0) return;
    vkh_set_buf(cmd, 1, vkh_buf_handle(g_o_inst), 0, 0);
    for (int k = 0; k < g_o_ngroups; k++) {
        prop_group_t *g = &g_o_groups[k];
        if (!g->nvis || !g_ogm[g->mi].any_trans[g->atomic]) continue;
        qsort(g_o_far + g->first, g->nvis, sizeof *g_o_far, prop_far_first);
        for (uint32_t i = 0; i < g->nvis; i++) g_o_vis[g->first + i] = g_o_far[g->first + i].i;
        prop_draw_group(cmd, g, 1);
    }
}

void gta2_view3d_props_draw_vk(vkh_cmd_t *cmd, const float eye[3], const void *u, size_t ulen, float far) {
    g_o_trans_due = 0;
    if (g_o_exit || !g_o_open || !g_o_placed || !g_o_inst || g_o_gpu <= 0 || !g_o_ngroups) return;
    vkh_set_pipe(cmd, g_o_pp_solid);
    vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, u, ulen) != 0) return;
    vkh_set_buf(cmd, 1, vkh_buf_handle(g_o_inst), 0, 0);
    int any_trans = 0;
    const prop_inst_t *gi = (const prop_inst_t *)vkh_buf_map(g_o_inst);
    for (int k = 0; k < g_o_ngroups; k++) {
        prop_group_t *g = &g_o_groups[k];
        g->nvis = 0;
        for (uint32_t i = g->first; i < g->first + g->count; i++) {
            float dx = g_o_pos[i][0] - eye[0], dy = g_o_pos[i][1] - eye[1], dz = g_o_pos[i][2] - eye[2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d - g_o_pos[i][3] > far) continue;
            g_o_far[g->first + g->nvis] = (prop_far_t){ d, i };
            g_o_vis[g->first + g->nvis++] = i;
            gta2_view3d_night_prop(g_oc.models[g->mi].name, gi[i].r);
        }
        if (!g->nvis) continue;
        any_trans |= g_ogm[g->mi].any_trans[g->atomic];
        prop_draw_group(cmd, g, 0);
    }
    g_o_trans_due = any_trans;
}

int gta2_view3d_props_objects_begin(const void *u, size_t ulen, const v3d_dmap_t *map) {
    g_o_nsig = 0;
    if (g_o_exit || !g_o_open || g_o_gpu <= 0 || !gta_menu_gta2_props3d()) return 0;
    g_o_u = u, g_o_ulen = ulen, g_o_map = map;
    g_o_spin_t = mod_now_s();
    g_o_frame++;
    return 1;
}

static int prop_signal_fit(const v3d_obj_t *o, const g3o_pose_t *p, float m[12], float head[3]) {
    int k = -1, old = 0;
    if (!g_o_map) return G3O_FIT_NOMODEL;
    for (int i = 0; i < PROP_SIGNALS; i++) {
        if (g_o_fit[i].obj == o->obj && g_o_fit[i].gen == g_o_map_gen &&
            !memcmp(g_o_fit[i].pos, o->pos, sizeof g_o_fit[i].pos) && g_o_fit[i].heading == o->heading) {
            k = i;
            break;
        }
        if (g_o_fit[i].frame < g_o_fit[old].frame) old = i;
    }
    if (k < 0) {
        k = old;
        g_o_fit[k].obj = o->obj, memcpy(g_o_fit[k].pos, o->pos, sizeof g_o_fit[k].pos);
        g_o_fit[k].heading = o->heading, g_o_fit[k].gen = g_o_map_gen;
        g_o_fit[k].rc = g3o_signal_fit(g_o_map, p->model, p->atomic, o->pos, o->heading, g_o_fit[k].m, g_o_fit[k].head);
    }
    g_o_fit[k].frame = g_o_frame;
    memcpy(m, g_o_fit[k].m, sizeof g_o_fit[k].m), memcpy(head, g_o_fit[k].head, sizeof g_o_fit[k].head);
    return g_o_fit[k].rc;
}

static int prop_object_draw(vkh_cmd_t *cmd, const g3o_model_t *md, int ai, const float m[12], int light, float fade,
                            g3o_lit_t lit, int heads) {
    int mi = (int)(md - g_oc.models);
    if (prop_model_make(mi, ai) != 0 || (heads && prop_head_make(mi, ai) != 0)) return 0;
    const prop_gmodel_t *gm = &g_ogm[mi];
    const g3o_atomic_t *a = &md->atomics[ai];
    vkh_tex_t *wt = v3d_vk_white_tex(cmd);
    if (!wt) return 0;
    prop_inst_t gi;
    static const uint32_t first = 0;
    memcpy(gi.r, m, sizeof gi.r);
    gi.misc[0] = (float)light, gi.misc[1] = lit.self, gi.misc[2] = gi.misc[3] = 0;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_vertices(cmd, vkh_buf_handle(gm->vb[ai]), 0);
    if (v3d_vk_bind_ubo(cmd, 0, g_o_u, g_o_ulen) != 0) return 0;
    if (v3d_vk_bind_ssbo(cmd, 1, &gi, sizeof gi) != 0) return 0;
    if (v3d_vk_bind_ssbo(cmd, 2, &first, sizeof first) != 0) return 0;
    VkBuffer ib = vkh_buf_handle(heads ? gm->hb[ai] : gm->ib[ai]);
    for (int trans = 0; trans < 2; trans++) {
        if (trans && !gm->any_trans[ai]) break;
        vkh_set_pipe(cmd, trans ? g_o_pp_blend : g_o_pp_solid);
        vkh_set_depth(cmd, 1, trans ? 0 : 1, VK_COMPARE_OP_LESS);
        for (uint32_t s = 0; s < a->nsub; s++) {
            const g3c_sub_t *sb = &a->subs[s];
            uint32_t cnt = heads ? gm->hcount[ai][s] : sb->count, at = heads ? gm->hfirst[ai][s] : sb->first;
            if (gm->trans[ai][s] != trans || !cnt) continue;
            vkh_tex_t *t = sb->tex != G3C_NO_TEXTURE ? prop_texture(cmd, sb->tex) : NULL;
            prop_od_t d = {
                { sb->rgba[0] / 255.0f * lit.rgb[0], sb->rgba[1] / 255.0f * lit.rgb[1],
                  sb->rgba[2] / 255.0f * lit.rgb[2], sb->rgba[3] / 255.0f },
                { lit.ambient, t ? 1.0f : 0.0f, trans ? 1.0f : 0.0f, fade }
            };
            if (v3d_vk_bind_ubo(cmd, 3, &d, sizeof d) != 0) continue;
            vkh_set_tex(cmd, 4, t ? t : wt, smp);
            vkh_draw_indexed(cmd, ib, (VkDeviceSize)at * 4, VK_INDEX_TYPE_UINT32, cnt, 0, 0, 1);
        }
    }
    return 1;
}

int gta2_view3d_props_object_vk(vkh_cmd_t *cmd, const v3d_obj_t *o) {
    if (g_o_exit || !g_o_open || g_o_gpu <= 0 || !g_o_u || !o) return 0;
    g3o_pose_t p;
    float m[12], head[3], fade = o->alpha < 1.0f ? (o->alpha > 0.0f ? o->alpha : 0.0f) : 1.0f;
    int rc = G3O_FIT_OK, light, hung = 0;
    float lift = 0;
    if (!g3o_object_pose(&g_ot, &g_oc, o->model, 1.0f, &p)) return 0;
    if (p.hide) return 1;
    if (p.decal) return 2;
    if (p.signal) {
        rc = prop_signal_fit(o, &p, m, head);
        if (rc == G3O_FIT_REACH) {
            float at[3] = { o->pos[0], o->pos[1], o->pos[2] + 0.5f * o->size[1] };
            if (g3o_signal_hang(p.model, p.atomic, at, o->heading, m, head) == G3O_FIT_OK) hung = 1;
        }
        if (rc != G3O_FIT_OK && !hung) return 0;
        if (hung) {
            float g;
            light = g_o_map && v3d_ground_z(g_o_map, o->pos[0], o->pos[1], o->pos[2], &g) == 0
                        ? prop_floor_light(g_o_map, o->pos[0], o->pos[1], g)
                        : prop_floor_light(g_o_map, o->pos[0], o->pos[1], o->pos[2]);
        } else {
            light = prop_floor_light(g_o_map, m[3], m[7], m[11] + m[10] * p.model->bbox_min[2]);
        }
    } else if (p.spin) {
        float at[3] = { o->pos[0], o->pos[1], g3o_object_floor(g_o_map, o->pos) };
        float side = g3o_spin_side(&g_o_spin_sz, o->model, o->size[0], o->size[1]);
        g3o_spin(g_o_spin_t, &p.yaw, &lift);
        at[2] += lift;
        p.scale = g3o_spin_scale(p.model, side, side);
        g3o_object_matrix(&p, at, 0.0f, m);
        light = prop_floor_light(g_o_map, o->pos[0], o->pos[1], o->pos[2]);
    } else {
        float at[3] = { o->pos[0], o->pos[1], g3o_object_floor(g_o_map, o->pos) };
        g3o_object_matrix(&p, at, o->heading, m);
        light = prop_floor_light(g_o_map, o->pos[0], o->pos[1], o->pos[2]);
    }
    if (!prop_object_draw(cmd, p.model, p.atomic, m, light, fade, g3o_object_lit(&p, PROP_AMBIENT, o->shade), hung))
        return 0;
    if (!hung) {
        float c[2], z, h, half[2];
        g3o_object_footprint(p.model, m, 1.0f / PROP_SHADOW_CORE, lift, c, &z, &h, half);
        gta2_view3d_shadow_box(c[0], c[1], z, h, half[0], half[1], fade, V3D_SHADOW_TEX_PED);
    }
    if (p.signal && g_o_nsig < PROP_SIGNALS) {
        memcpy(g_o_sig[g_o_nsig].pos, o->pos, sizeof g_o_sig[0].pos);
        memcpy(g_o_sig[g_o_nsig].head, head, sizeof head);
        memcpy(g_o_sig[g_o_nsig].m, m, sizeof m), g_o_sig[g_o_nsig].md = p.model;
        g_o_sig[g_o_nsig++].heading = o->heading;
    }
    return 1;
}

static void prop_disc_make(void) {
    if (g_o_disc[1].pos[0] != 0) return;
    for (int k = 0; k < PROP_DISC_SIDES; k++) {
        float a0 = 6.28318531f * (float)k / PROP_DISC_SIDES, a1 = 6.28318531f * (float)(k + 1) / PROP_DISC_SIDES;
        g3o_vertex_t *v = &g_o_disc[3 * k];
        memset(v, 0, 3 * sizeof *v);
        v[1].pos[0] = cosf(a0), v[1].pos[2] = sinf(a0);
        v[2].pos[0] = cosf(a1), v[2].pos[2] = sinf(a1);
        for (int j = 0; j < 3; j++) memset(v[j].prelight, 255, 4);
    }
}

int gta2_view3d_props_signal_lamp_vk(vkh_cmd_t *cmd, const v3d_lamp_t *l, float out[3]) {
    for (int i = 0; i < g_o_nsig; i++) {
        float dh = remainderf(l->heading - g_o_sig[i].heading, 6.28318531f), dm[12];
        if (hypotf(l->pos[0] - g_o_sig[i].pos[0], l->pos[1] - g_o_sig[i].pos[1]) > 0.2f ||
            fabsf(l->pos[2] - g_o_sig[i].pos[2]) > 0.05f || fabsf(dh) > 0.1f)
            continue;
        int lamp = g3o_signal_lamp_of_frame(l->frame);
        if (lamp >= 0 && l->rgb_ok && g3o_signal_lamp(g_o_sig[i].md, g_o_sig[i].m, g_o_sig[i].heading, lamp, dm)) {
            vkh_tex_t *wt = v3d_vk_white_tex(cmd);
            if (!wt) return 0;
            prop_inst_t gi;
            static const uint32_t first = 0;
            float fade = l->alpha < 1.0f ? (l->alpha > 0.0f ? l->alpha : 0.0f) : 1.0f;
            prop_od_t d = { { l->rgb[0] / 255.0f, l->rgb[1] / 255.0f, l->rgb[2] / 255.0f, 1 }, { 0, -1.0f, 0, fade } };
            prop_disc_make();
            memcpy(gi.r, dm, sizeof gi.r);
            gi.misc[0] = gi.misc[1] = gi.misc[2] = gi.misc[3] = 0;
            VkBuffer vb;
            VkDeviceSize vboff;
            void *dst = vkh_transient(cmd, sizeof g_o_disc, 16, &vb, &vboff);
            if (!dst) return 0;
            memcpy(dst, g_o_disc, sizeof g_o_disc);
            VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
            vkh_set_pipe(cmd, g_o_pp_solid);
            vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
            vkh_set_cull(cmd, VK_CULL_MODE_NONE);
            vkh_set_vertices(cmd, vb, vboff);
            if (v3d_vk_bind_ubo(cmd, 0, g_o_u, g_o_ulen) != 0) return 0;
            if (v3d_vk_bind_ssbo(cmd, 1, &gi, sizeof gi) != 0) return 0;
            if (v3d_vk_bind_ssbo(cmd, 2, &first, sizeof first) != 0) return 0;
            if (v3d_vk_bind_ubo(cmd, 3, &d, sizeof d) != 0) return 0;
            vkh_set_tex(cmd, 4, wt, smp);
            vkh_draw(cmd, 0, PROP_DISC_SIDES * 3);
            out[0] = dm[3], out[1] = dm[7], out[2] = dm[11];
            return 2;
        }
        float f[2] = { sinf(l->heading), -cosf(l->heading) };
        out[0] = g_o_sig[i].head[0] + 0.03f * f[0], out[1] = g_o_sig[i].head[1] + 0.03f * f[1];
        out[2] = g_o_sig[i].head[2] - 0.03f;
        return 1;
    }
    return 0;
}

void gta2_view3d_props_stop(void) {
    g_o_exit = 1;
    if (g_o_thread_set && pthread_equal(pthread_self(), g_o_thread)) {
        prop_cache_close();
        g_o_pp_solid = g_o_pp_blend = NULL, g_o_gpu = 0;
    }
}
