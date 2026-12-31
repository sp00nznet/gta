/*
 * gta2_view3d_world_vk.c - Android Vulkan 3D water, markers cache, blob shadows & glows,
 * coronas, and particle/shot effects (FX).
 * Mirrors src/macos/gta2_view3d_{water,marks,shadow,corona,fx}.m.
 */
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "win32hle.h"
#include "gta2_fx3d.h"
#include "gta2_shots3d.h"
#include "gta2_vk_g3tex.h"
#include "gta2_view3d_vk_int.h"
#include "v3d_shad_vert.spv.h"
#include "v3d_shad_frag.spv.h"
#include "v3d_glow_vert.spv.h"
#include "v3d_glow_frag.spv.h"
#include "v3d_skid_frag.spv.h"
#include "v3d_corona_vert.spv.h"
#include "v3d_corona_frag.spv.h"
#include "v3d_fx_vert.spv.h"
#include "v3d_fx_frag.spv.h"
#include "v3d_fx_smoke_frag.spv.h"

int gta_menu_gta2_water3d(void);
int gta_menu_gta2_marks3d(void);
int gta_menu_gta2_radar(void);
const char *gta_menu_gta2_marks3d_dir(char *buf, size_t n);
int gta_menu_gta2_fx3d(void);

/* ========================================================================
 * WATER (binds water_old from cars cache at binding 2)
 * ======================================================================== */

enum { W_NOTHING, W_GTA3, W_OPTION, W_NO_CACHE, W_OLD_CACHE, W_NO_GPU };
static int g_water_said = W_NOTHING;

static void water_say(int state) {
    if (state == g_water_said) return;
    g_water_said = state;
    switch (state) {
    case W_GTA3: fprintf(stderr, "[3d] water: GTA III water (water_old)\n"); break;
    case W_OPTION: fprintf(stderr, "[3d] water: tiles (the option)\n"); break;
    case W_NO_CACHE: fprintf(stderr, "[3d] water: no GTA III cache open; the tiles are drawn\n"); break;
    case W_OLD_CACHE: fprintf(stderr, "[3d] water: convert again for GTA III water\n"); break;
    case W_NO_GPU: fprintf(stderr, "[3d] water: water_old could not be made on the GPU; the tiles are drawn\n"); break;
    }
}

int gta2_view3d_water_bind_vk(vkh_cmd_t *cmd) {
    if (!gta_menu_gta2_water3d()) { water_say(W_OPTION); return 0; }
    int i = gta2_view3d_cars_water_texture();
    if (i == -2) { water_say(W_NO_CACHE); return 0; }
    if (i < 0) { water_say(W_OLD_CACHE); return 0; }
    vkh_tex_t *t = gta2_view3d_cars_texture_vk(cmd, (uint32_t)i);
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.0f);
    if (!t || !smp) { water_say(W_NO_GPU); return 0; }
    vkh_set_tex(cmd, 2, t, smp);
    water_say(W_GTA3);
    return 1;
}

/* ========================================================================
 * MARKS (GTA III arrow, cylinder, and radar textures cache)
 * ======================================================================== */

static g3k_cache_t g_mk;
static int g_mk_open, g_mk_failed, g_mk_want_said = -1, g_mk_exit;
static pthread_t g_mk_thread;
static int g_mk_thread_set;
static vkh_tex_t *g_mk_tex[G3K_TEXS];
static int8_t g_mk_tex_state[G3K_TEXS];

static void mk_on_thread(void) {
    if (!g_mk_thread_set) g_mk_thread = pthread_self(), g_mk_thread_set = 1;
}

static void mk_close(void) {
    for (int k = 0; k < G3K_TEXS; k++) vkh_tex_release(g_mk_tex[k]), g_mk_tex[k] = NULL, g_mk_tex_state[k] = 0;
    if (g_mk_open) g3k_close(&g_mk);
    g_mk_open = 0;
}

static void mk_open(void) {
    char dir[PATH_MAX], why[512], miss[256];
    struct stat st;
    if (!gta_menu_gta2_marks3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] marks: no folder; the simple arrows stay\n");
        g_mk_failed = 1;
        return;
    }
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "[3d] marks: no folder %s; the simple arrows stay\n", dir);
        g_mk_failed = 1;
        return;
    }
    why[0] = 0;
    if (g3k_open(&g_mk, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] marks: %s: %s; the simple arrows stay\n", dir, why);
        g_mk_failed = 1;
        return;
    }
    g_mk_open = 1, g_mk_failed = 0;
    int ntex = 0;
    for (int k = 0; k < G3K_TEXS; k++) ntex += g_mk.tex_index[k] >= 0;
    int nmiss = g3k_missing(&g_mk, miss, sizeof miss);
    fprintf(stderr, "[3d] marks: GTA III markers from %s: arrow %s, cyl %s, tex %d/%d (missing: %s)\n",
            dir, g_mk.have_arrow ? "yes" : "no", g_mk.have_cyl ? "yes" : "no", ntex, G3K_TEXS, nmiss ? miss : "none");
}

void gta2_view3d_marks_start(void) {
    if (!g_gta2_3d_want) return;
    if (!gta_menu_gta2_marks3d()) fprintf(stderr, "[3d] marks: simple arrows (the option)\n");
    if (v3d_marks_use(gta_menu_gta2_marks3d(), gta_menu_gta2_radar()) & V3D_MARKS_CACHE) mk_open();
    g_mk_want_said = gta_menu_gta2_marks3d();
}

const g3k_cache_t *gta2_view3d_marks_cache(void) {
    if (g_mk_exit) return NULL;
    mk_on_thread();
    int models = gta_menu_gta2_marks3d();
    if (models != g_mk_want_said) {
        fprintf(stderr, "[3d] marks: %s (the option)\n", models ? "GTA III models" : "simple arrows");
        g_mk_want_said = models;
    }
    if (!(v3d_marks_use(models, gta_menu_gta2_radar()) & V3D_MARKS_CACHE)) {
        if (g_mk_open) mk_close();
        g_mk_failed = 0;
        return NULL;
    }
    if (!g_mk_open && !g_mk_failed) mk_open();
    return g_mk_open ? &g_mk : NULL;
}

vkh_tex_t *gta2_view3d_marks_texture_vk(vkh_cmd_t *cmd, int which) {
    if (g_mk_exit || !g_mk_open || which < 0 || which >= G3K_TEXS || g_mk.tex_index[which] < 0) return NULL;
    if (g_mk_tex_state[which]) return g_mk_tex_state[which] > 0 ? g_mk_tex[which] : NULL;
    g_mk_tex_state[which] = -1;
    int again;
    vkh_tex_t *x = v3d_vk_tex_from_g3t(cmd, &g_mk.tex.textures[g_mk.tex_index[which]], "marks", &again);
    if (!x) {
        if (again) g_mk_tex_state[which] = 0;                 /* a passing failure: tried again at the next sight */
        return NULL;
    }
    g_mk_tex[which] = x, g_mk_tex_state[which] = 1;
    return x;
}


void gta2_view3d_marks_exit(void) {
    g_mk_exit = 1;
    if (g_mk_thread_set && pthread_equal(pthread_self(), g_mk_thread)) mk_close();
}

/* ========================================================================
 * SHADOWS & GLOWS
 * ======================================================================== */

#define SHAD_MAX_VERTS 12288
_Static_assert(sizeof(v3d_shadow_vtx_t) == 24, "v3d_shadow_vtx_t == 24 bytes");
_Static_assert(sizeof(v3d_glow_vtx_t) == 36, "v3d_glow_vtx_t == 36 bytes");

static v3d_shadow_vtx_t g_sh_v[2][SHAD_MAX_VERTS];
static int g_sh_nv[2];
static vkh_pipe_t *g_sh_pp, *g_gl_pp;
static int g_sh_gpu, g_gl_gpu;
static vkh_tex_t *g_sh_tex[2];
static uint8_t g_sh_u[256];
static size_t g_sh_ulen;
static const v3d_dmap_t *g_sh_map;
static int g_sh_frame_ok, g_sh_said_old;
static float g_sh_strength = V3D_SHADOW_STRENGTH;

static v3d_glow_vtx_t g_gl_v[2][SHAD_MAX_VERTS];
static v3d_shadow_vtx_t g_gl_mesh[SHAD_MAX_VERTS];
static int g_gl_nv[2], g_gl_ok;
static vkh_tex_t *g_gl_tex[2];
#define SKID_TEX_N 64
static v3d_glow_vtx_t g_sk_v[SHAD_MAX_VERTS];
static int g_sk_nv, g_sk_gpu, g_sk_ok;                 /* g_sk_ok: the skidmarks' queue is open this frame */
static vkh_pipe_t *g_sk_pp;
static vkh_tex_t *g_sk_tex;

static int shad_gpu_init(void) {
    if (g_sh_gpu) return g_sh_gpu > 0 ? 0 : -1;
    g_sh_gpu = -1;
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32_SFLOAT, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_shad_vert, .vs_n = gta2_spv_v3d_shad_vert_size,
        .fs = gta2_spv_v3d_shad_frag, .fs_n = gta2_spv_v3d_shad_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 3, .stride = sizeof(v3d_shadow_vtx_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_alpha() },
    };
    g_sh_pp = vkh_pipe_graphics(&d);
    if (!g_sh_pp) return -1;
    g_sh_gpu = 1;
    return 0;
}

static int glow_gpu_init(void) {
    if (g_gl_gpu) return g_gl_gpu > 0 ? 0 : -1;
    g_gl_gpu = -1;
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_glow_vert, .vs_n = gta2_spv_v3d_glow_vert_size,
        .fs = gta2_spv_v3d_glow_frag, .fs_n = gta2_spv_v3d_glow_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 3, .stride = sizeof(v3d_glow_vtx_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_add() },
    };
    g_gl_pp = vkh_pipe_graphics(&d);
    if (!g_gl_pp) return -1;
    g_gl_gpu = 1;
    return 0;
}

static int skid_gpu_init(vkh_cmd_t *cmd) {
    if (g_sk_gpu) return g_sk_gpu > 0 ? 0 : -1;
    g_sk_gpu = -1;
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_glow_vert, .vs_n = gta2_spv_v3d_glow_vert_size,
        .fs = gta2_spv_v3d_skid_frag, .fs_n = gta2_spv_v3d_skid_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 3, .stride = sizeof(v3d_glow_vtx_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_alpha() },
    };
    g_sk_pp = vkh_pipe_graphics(&d);
    g_sk_tex = vkh_tex_new(VK_FORMAT_R8G8B8A8_UNORM, SKID_TEX_N, SKID_TEX_N, 1, VKH_TEX_SAMPLED);
    int up = -1;
    if (g_sk_tex) {
        static uint8_t px[SKID_TEX_N * SKID_TEX_N * 4];
        v3d_skid_tex_fill(px, SKID_TEX_N, SKID_TEX_N);
        up = vkh_tex_replace(cmd, g_sk_tex, 0, 0, SKID_TEX_N, SKID_TEX_N, px, SKID_TEX_N * 4);
    }
    if (!g_sk_pp || up != 0) {
        fprintf(stderr, "[3d] skidmarks: %s could not be made; the marks keep GTA2's cards\n",
                !g_sk_pp ? "the pipeline" : "the texture");
        return -1;
    }
    g_sk_gpu = 1;
    fprintf(stderr, "[3d] skidmarks: GTA2's tyre marks laid on the ground as strips (\"3D effects\"), a drawn tread texture "
            "(GTA III's own skid texture is not in the converted cache)\n");
    return 0;
}

static void shad_frame_end(void) {
    g_sh_nv[0] = g_sh_nv[1] = 0, g_sh_frame_ok = 0, g_sh_tex[0] = g_sh_tex[1] = NULL, g_sh_map = NULL;
    g_gl_nv[0] = g_gl_nv[1] = 0, g_gl_ok = 0, g_gl_tex[0] = g_gl_tex[1] = NULL;
    g_sk_nv = 0, g_sk_ok = 0;
}

int gta2_view3d_shadow_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const v3d_dmap_t *map) {
    shad_frame_end();
    if (!map || ulen > sizeof g_sh_u) return 0;
    memcpy(g_sh_u, u, ulen), g_sh_ulen = ulen;
    g_sh_map = map;
    g_gl_ok = 1;
    /* the skidmarks' queue: "3D effects" on and their pipeline made (else the cards stay) */
    g_sk_ok = gta_menu_gta2_fx3d() && skid_gpu_init(cmd) == 0;
    if (!gta_menu_gta2_fx3d()) return 0;
    int idx[2];
    if (!gta2_view3d_cars_shadow_textures(idx)) return 0;
    if (idx[0] < 0 || idx[1] < 0) {
        if (!g_sh_said_old)
            g_sh_said_old = 1, fprintf(stderr, "[3d] cars: convert again for GTA III shadows\n");
        return 0;
    }
    if (shad_gpu_init() != 0) return 0;
    g_sh_tex[0] = gta2_view3d_cars_texture_vk(cmd, (uint32_t)idx[0]);
    g_sh_tex[1] = gta2_view3d_cars_texture_vk(cmd, (uint32_t)idx[1]);
    if (!g_sh_tex[0] || !g_sh_tex[1]) { g_sh_tex[0] = g_sh_tex[1] = NULL; return 0; }
    g_sh_frame_ok = 1;
    return 1;
}

void gta2_view3d_shadow_box(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha, int tex) {
    if (!g_sh_frame_ok || (tex != V3D_SHADOW_TEX_CAR && tex != V3D_SHADOW_TEX_PED)) return;
    v3d_shadow_vtx_t *v = &g_sh_v[tex][g_sh_nv[tex]];
    int n = v3d_shadow_mesh(g_sh_map, cx, cy, z, heading, half_len, half_wid, v, SHAD_MAX_VERTS - g_sh_nv[tex]);
    if (n <= 0) return;
    for (int i = 0; i < n; i++) v[i].a = g_sh_strength * alpha;
    g_sh_nv[tex] += n;
}

void gta2_view3d_shadow_car(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha) {
    gta2_view3d_shadow_box(cx, cy, z, heading, half_len + V3D_SHADOW_CAR_MARGIN, half_wid + V3D_SHADOW_CAR_MARGIN, alpha,
                           V3D_SHADOW_TEX_CAR);
}

void gta2_view3d_shadow_ped(const float feet[3], float heading, float alpha) {
    gta2_view3d_shadow_box(feet[0], feet[1], feet[2], heading, V3D_SHADOW_PED * 0.5f, V3D_SHADOW_PED * 0.5f, alpha,
                           V3D_SHADOW_TEX_PED);
}

void gta2_view3d_shadow_glow_textures_vk(vkh_tex_t *pool, vkh_tex_t *beam) {
    if (!g_gl_ok) return;
    g_gl_tex[V3D_GLOW_POOL] = pool, g_gl_tex[V3D_GLOW_BEAM] = beam;
}

void gta2_view3d_shadow_glow(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                             float alpha, int kind) {
    if (!g_gl_ok || (kind != V3D_GLOW_POOL && kind != V3D_GLOW_BEAM) || !g_gl_tex[kind] || !(alpha > 0)) return;
    int n = v3d_shadow_mesh(g_sh_map, cx, cy, z, heading, half_len, half_wid, g_gl_mesh, SHAD_MAX_VERTS - g_gl_nv[kind]);
    if (n <= 0) return;
    v3d_glow_vtx_t *v = &g_gl_v[kind][g_gl_nv[kind]];
    for (int i = 0; i < n; i++) {
        memcpy(v[i].p, g_gl_mesh[i].p, sizeof v[i].p), memcpy(v[i].uv, g_gl_mesh[i].uv, sizeof v[i].uv);
        v[i].rgba[0] = rgb[0], v[i].rgba[1] = rgb[1], v[i].rgba[2] = rgb[2], v[i].rgba[3] = alpha;
    }
    g_gl_nv[kind] += n;
}

int gta2_view3d_shadow_skid(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                            float alpha) {
    if (!g_sk_ok) return 0;
    if (!(alpha > 0)) return 1;                        /* faded out: nothing to draw, and no card either */
    int n = v3d_shadow_mesh(g_sh_map, cx, cy, z, heading, half_len, half_wid, g_gl_mesh, SHAD_MAX_VERTS - g_sk_nv);
    if (n < 0) {                                       /* no room left this frame: the card stays */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] skidmarks: over %d vertices in a frame; the rest keep GTA2's cards\n", SHAD_MAX_VERTS);
        return 0;
    }
    if (n == 0) return 0;                              /* no ground under it: the card stays */
    v3d_glow_vtx_t *v = &g_sk_v[g_sk_nv];
    for (int i = 0; i < n; i++) {
        memcpy(v[i].p, g_gl_mesh[i].p, sizeof v[i].p), memcpy(v[i].uv, g_gl_mesh[i].uv, sizeof v[i].uv);
        v[i].rgba[0] = rgb[0], v[i].rgba[1] = rgb[1], v[i].rgba[2] = rgb[2], v[i].rgba[3] = alpha;
    }
    g_sk_nv += n;
    return 1;
}

static void skid_flush_vk(vkh_cmd_t *cmd) {
    if (!g_sk_ok || !g_sk_nv) return;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
    vkh_set_pipe(cmd, g_sk_pp);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, g_sh_u, g_sh_ulen) != 0) return;
    VkBuffer vb;
    VkDeviceSize off;
    size_t bytes = (size_t)g_sk_nv * sizeof(v3d_glow_vtx_t);
    void *p = vkh_transient(cmd, bytes, 16, &vb, &off);
    if (!p) return;
    memcpy(p, g_sk_v, bytes);
    vkh_set_tex(cmd, 1, g_sk_tex, smp);
    vkh_set_vertices(cmd, vb, off);
    vkh_draw(cmd, 0, (uint32_t)g_sk_nv);
}

static void glow_flush_vk(vkh_cmd_t *cmd) {
    if (!g_gl_nv[0] && !g_gl_nv[1]) return;
    if (glow_gpu_init() != 0) return;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
    vkh_set_pipe(cmd, g_gl_pp);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, g_sh_u, g_sh_ulen) != 0) return;
    for (int k = 0; k < 2; k++) {
        if (!g_gl_nv[k] || !g_gl_tex[k]) continue;
        VkBuffer vb;
        VkDeviceSize off;
        size_t bytes = (size_t)g_gl_nv[k] * sizeof(v3d_glow_vtx_t);
        void *p = vkh_transient(cmd, bytes, 16, &vb, &off);
        if (!p) continue;
        memcpy(p, g_gl_v[k], bytes);
        vkh_set_tex(cmd, 1, g_gl_tex[k], smp);
        vkh_set_vertices(cmd, vb, off);
        vkh_draw(cmd, 0, (uint32_t)g_gl_nv[k]);
    }
}

void gta2_view3d_shadow_flush_vk(vkh_cmd_t *cmd) {
    skid_flush_vk(cmd);                                /* the tyre marks on the road, beneath the cars' shadows */
    if (!g_sh_frame_ok) {
        if (g_gl_ok) glow_flush_vk(cmd);
        shad_frame_end();
        return;
    }
    if (g_sh_nv[0] || g_sh_nv[1]) {
        VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
        vkh_set_pipe(cmd, g_sh_pp);
        vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
        vkh_set_cull(cmd, VK_CULL_MODE_NONE);
        if (v3d_vk_bind_ubo(cmd, 0, g_sh_u, g_sh_ulen) == 0) {
            for (int t = 0; t < 2; t++) {
                if (!g_sh_nv[t]) continue;
                VkBuffer vb;
                VkDeviceSize off;
                size_t bytes = (size_t)g_sh_nv[t] * sizeof(v3d_shadow_vtx_t);
                void *p = vkh_transient(cmd, bytes, 16, &vb, &off);
                if (!p) continue;
                memcpy(p, g_sh_v[t], bytes);
                vkh_set_tex(cmd, 1, g_sh_tex[t], smp);
                vkh_set_vertices(cmd, vb, off);
                vkh_draw(cmd, 0, (uint32_t)g_sh_nv[t]);
            }
        }
    }
    if (g_gl_ok) glow_flush_vk(cmd);
    shad_frame_end();
}

void gta2_view3d_shadow_set_strength(float s) {
    g_sh_strength = isnan(s) ? V3D_SHADOW_STRENGTH : s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
}

void gta2_view3d_shadow_exit(void) {
    vkh_tex_release(g_sk_tex);
    g_sh_pp = g_gl_pp = g_sk_pp = NULL, g_sk_tex = NULL, g_sh_gpu = g_gl_gpu = g_sk_gpu = 0;
    shad_frame_end();
}

/* ========================================================================
 * CORONAS
 * ======================================================================== */

#define CORONA_GLOW_N 64
_Static_assert(sizeof(v3d_corona_t) == 32, "v3d_corona_t == 32 bytes");

static v3d_corona_queue_t g_cq;
static vkh_pipe_t *g_cor_pp;
static vkh_tex_t *g_cor_glow;
static int g_cor_gpu, g_cor_ok, g_cor_ntex;
static vkh_tex_t *g_cor_tex[V3D_CORONA_TEX];
static uint8_t g_cor_u[256];
static size_t g_cor_ulen;
static float g_cor_cam[8];
static float g_cor_bright = V3D_CORONA_DAY;

static vkh_tex_t *make_corona_glow(vkh_cmd_t *cmd) {
    static uint8_t px[CORONA_GLOW_N * CORONA_GLOW_N * 4];
    for (int y = 0; y < CORONA_GLOW_N; y++)
        for (int x = 0; x < CORONA_GLOW_N; x++) {
            float dx = ((float)x + 0.5f) / (CORONA_GLOW_N * 0.5f) - 1.0f;
            float dy = ((float)y + 0.5f) / (CORONA_GLOW_N * 0.5f) - 1.0f;
            float r = sqrtf(dx * dx + dy * dy), f = 1.0f - r;
            f = f < 0 ? 0 : f * f * (3.0f - 2.0f * f);
            uint8_t v = (uint8_t)(f * 255.0f + 0.5f), *p = &px[(y * CORONA_GLOW_N + x) * 4];
            p[0] = p[1] = p[2] = p[3] = v;
        }
    vkh_tex_t *t = vkh_tex_new(VK_FORMAT_R8G8B8A8_UNORM, CORONA_GLOW_N, CORONA_GLOW_N, 1, VKH_TEX_SAMPLED);
    if (t) vkh_tex_replace(cmd, t, 0, 0, CORONA_GLOW_N, CORONA_GLOW_N, px, CORONA_GLOW_N * 4);
    return t;
}

static int cor_gpu_init(vkh_cmd_t *cmd) {
    if (g_cor_gpu) return g_cor_gpu > 0 ? 0 : -1;
    g_cor_gpu = -1;
    static const vkh_binding_t b[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_corona_vert, .vs_n = gta2_spv_v3d_corona_vert_size,
        .fs = gta2_spv_v3d_corona_frag, .fs_n = gta2_spv_v3d_corona_frag_size,
        .layout = { .bindings = b, .nbindings = 3, .push_bytes = 32 },
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_add() },
    };
    g_cor_pp = vkh_pipe_graphics(&d);
    g_cor_glow = make_corona_glow(cmd);
    if (!g_cor_pp || !g_cor_glow) return -1;
    g_cor_gpu = 1;
    return 0;
}

static void cor_frame_end(void) {
    v3d_corona_clear(&g_cq);
    g_cor_ok = 0, g_cor_ntex = 0;
    memset(g_cor_tex, 0, sizeof g_cor_tex);
}

int gta2_view3d_corona_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], float bright) {
    cor_frame_end();
    if (ulen > sizeof g_cor_u || cor_gpu_init(cmd) != 0) return 0;
    memcpy(g_cor_u, u, ulen), g_cor_ulen = ulen;
    g_cor_cam[0] = view[0], g_cor_cam[1] = view[4], g_cor_cam[2] = view[8], g_cor_cam[3] = 0;
    g_cor_cam[4] = view[1], g_cor_cam[5] = view[5], g_cor_cam[6] = view[9], g_cor_cam[7] = 0;
    g_cor_bright = bright;
    g_cor_ok = 1;
    return 1;
}

float gta2_view3d_corona_bright(void) { return g_cor_bright; }
vkh_tex_t *gta2_view3d_corona_glow_vk(void) { return g_cor_ok ? g_cor_glow : NULL; }

int gta2_view3d_corona_slot_vk(vkh_tex_t *t) {
    if (!g_cor_ok || !t) return -1;
    for (int i = 0; i < g_cor_ntex; i++)
        if (g_cor_tex[i] == t) return i;
    if (g_cor_ntex >= V3D_CORONA_TEX) return -1;
    g_cor_tex[g_cor_ntex] = t;
    return g_cor_ntex++;
}

void gta2_view3d_corona_add(int slot, const float pos[3], float size, const float rgb[3], float intensity) {
    if (!g_cor_ok || slot >= g_cor_ntex) return;
    v3d_corona_t c = { { pos[0], pos[1], pos[2] }, size, { rgb[0], rgb[1], rgb[2] }, intensity };
    v3d_corona_push(&g_cq, slot, &c);
}

void gta2_view3d_corona_flush_vk(vkh_cmd_t *cmd) {
    if (!g_cor_ok) return;
    int any = 0;
    for (int i = 0; i < g_cor_ntex; i++) any |= g_cq.n[i] > 0;
    if (any) {
        VkSampler smp = vkh_sampler_mips(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f, 0);   /* level 0, as the Mac's */
        vkh_set_pipe(cmd, g_cor_pp);
        vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
        vkh_set_cull(cmd, VK_CULL_MODE_NONE);
        vkh_set_bytes(cmd, VK_SHADER_STAGE_VERTEX_BIT, 0, g_cor_cam, sizeof g_cor_cam);
        if (v3d_vk_bind_ubo(cmd, 0, g_cor_u, g_cor_ulen) == 0) {
            for (int i = 0; i < g_cor_ntex; i++) {
                if (!g_cq.n[i]) continue;
                if (v3d_vk_bind_ssbo(cmd, 1, g_cq.c[i], sizeof g_cq.c[0][0] * (size_t)g_cq.n[i]) != 0) continue;
                vkh_set_tex(cmd, 2, g_cor_tex[i], smp);
                vkh_draw_instanced(cmd, 0, 4, (uint32_t)g_cq.n[i]);
            }
        }
    }
    cor_frame_end();
}

void gta2_view3d_corona_exit(void) {
    if (g_cor_glow) vkh_tex_release(g_cor_glow), g_cor_glow = NULL;
    g_cor_pp = NULL, g_cor_gpu = 0;
    cor_frame_end();
}

/* ========================================================================
 * FX (smoke, fire, explosions, flamethrower, electro, tracers, sparks, flashes)
 * ======================================================================== */

enum { ROLE_SMOKE, ROLE_FIRE, ROLE_EXPLOSION, ROLE_FLAME };

#define SMOKE_GREY 0.62f
#define SMOKE_ALPHA 0.9f
#define SMOKE_GROW 0.3f
#define FIRE_TO_SMOKE 0.55f
#define FIRE_ALPHA_END 0.6f
#define FIRE_SMOKE_GREY 0.18f
#define FIRE_SMOKE_ALPHA 0.55f
#define FIRE_GROW 0.3f
#define EXPLO_ALPHA 0.35f
#define EXPLO_CROWD 5.0f
#define EXPLO_FADE 0.6f
#define EXPLO_ALPHA_END 0.2f
#define RING_ALPHA 0.6f
#define EXPLO_GROW 0.2f
#define EXPLO_LIFT 0.35f
#define RING_SCALE 0.5f
#define ENGINE_SMOKE_GREY 1.0f
#define ENGINE_JITTER 0.05f
#define MAX_DT 0.25f
#define ELECTRO_ALPHA 0.9f
#define ELECTRO_STAR 1.5f
#define ELECTRO_STAR_ALPHA 0.45f
#define SHOT_MOVE_MIN 1e-4f
#define SPARKS_BORN 256
#define MAX_FX_Q (2048 + G3FX_POOL + G3SH_PUFFS)

typedef struct {
    float d, c[3], w, h, rot, col[4];
    uint32_t tex;
    uint8_t add, explo, corners;
    float p[4][3];
} fxq_t;
typedef struct { float p[3]; float uv[2]; float col[4]; } fxv_t;
_Static_assert(sizeof(fxv_t) == 36, "fxv_t == 36 bytes");

static fxq_t g_fx_q[MAX_FX_Q];
static fxv_t g_fx_v[MAX_FX_Q * 6];
static int g_fx_nq, g_fx_next, g_fx_built;
static VkBuffer g_fx_vb;
static VkDeviceSize g_fx_vboff;
static g3fx_pool_t g_fx_pool;
static float g_fx_now, g_fx_prev;
static int g_fx_have_t, g_fx_on, g_fx_exit;
static uint32_t g_fx_jit;
static const g3c_cache_t *g_fx_c;
static uint8_t g_fx_u[256];
static size_t g_fx_ulen;
static float g_fx_right[3], g_fx_up[3];
static uint32_t g_fx_tex_key;
static int g_fx_shot[G3SH_TEXS];
static float g_fx_electro_rgb[3];
static int g_fx_electro_n;
static g3sh_track_t g_fx_track;
static g3sh_seen_t g_fx_seen;
static uint32_t g_fx_track_tick;
static int g_fx_track_have;
static g3sh_puffs_t g_fx_puffs;
static float g_fx_born[SPARKS_BORN][3];
static uint32_t g_fx_born_tick[SPARKS_BORN];
static int g_fx_nborn;
static g3sh_ped_t g_fx_peds[V3D_FX_PEDS];
static int g_fx_npeds;
static vkh_pipe_t *g_fx_pp[2];
static int g_fx_gpu;

static uint32_t fx_ntex(int role) {
    if (!g_fx_c || g_fx_c->version < 2) return 0;
    uint32_t n = g_fx_c->nfx_tex[role] < G3C_MAX_FX_TEX ? g_fx_c->nfx_tex[role] : G3C_MAX_FX_TEX;
    for (uint32_t k = 0; k < n; k++) if (g_fx_c->fx_tex[role][k] >= g_fx_c->ntextures) return 0;
    return n;
}
static uint32_t fx_tex_of(int role, float t) {
    uint32_t n = fx_ntex(role), k = (uint32_t)(t * (float)n);
    return g_fx_c->fx_tex[role][k < n ? k : n - 1];
}
static float fx_hash01(uint32_t x) {
    x ^= x >> 16, x *= 0x7FEB352Du, x ^= x >> 15, x *= 0x846CA68Bu, x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

static int fx_gpu_init(void) {
    if (g_fx_gpu) return g_fx_gpu > 0 ? 0 : -1;
    g_fx_gpu = -1;
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_fx_vert, .vs_n = gta2_spv_v3d_fx_vert_size,
        .fs = gta2_spv_v3d_fx_smoke_frag, .fs_n = gta2_spv_v3d_fx_smoke_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 3, .stride = sizeof(fxv_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_alpha() },
    };
    g_fx_pp[0] = vkh_pipe_graphics(&d);
    d.fs = gta2_spv_v3d_fx_frag, d.fs_n = gta2_spv_v3d_fx_frag_size;
    d.blend[0] = v3d_vk_blend_src_add();
    g_fx_pp[1] = vkh_pipe_graphics(&d);
    if (!g_fx_pp[0] || !g_fx_pp[1]) return -1;
    g_fx_gpu = 1;
    return 0;
}

static void fx_shots_lookup(const g3c_cache_t *c) {
    for (int k = 0; k < G3SH_TEXS; k++) {
        g_fx_shot[k] = -1;
        for (uint32_t i = 0; i < c->ntextures; i++)
            if (!strcasecmp(c->textures[i].name, g3sh_tex_name[k])) { g_fx_shot[k] = (int)i; break; }
    }
}

int gta2_view3d_fx_frame_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], float level_t, int reset) {
    (void)cmd;
    g_fx_on = 0, g_fx_nq = 0, g_fx_next = 0, g_fx_built = 0, g_fx_c = NULL, g_fx_nborn = 0, g_fx_npeds = 0;
    g_fx_vb = VK_NULL_HANDLE;
    if (g_fx_exit) return 0;
    if (reset || !g_fx_have_t || level_t < g_fx_now) {
        g3fx_init(&g_fx_pool), g_fx_now = g_fx_prev = level_t, g_fx_have_t = 1;
        g3sh_track_init(&g_fx_track), g_fx_track_have = 0, g3sh_seen_init(&g_fx_seen);
        g3sh_puffs_init(&g_fx_puffs);
    } else g_fx_prev = g_fx_now, g_fx_now = level_t;
    if (!gta_menu_gta2_fx3d()) return 0;
    const g3c_cache_t *c = gta2_view3d_cars_cache();
    if (!c) return 0;
    g_fx_c = c;
    uint32_t total = fx_ntex(ROLE_SMOKE) + fx_ntex(ROLE_FIRE) + fx_ntex(ROLE_EXPLOSION) + fx_ntex(ROLE_FLAME);
    if (!total) { g_fx_c = NULL; return 0; }
    uint32_t key = c->version << 24 | (c->ntextures & 0xFFFFu) << 8 | total;
    if (key != g_fx_tex_key) g_fx_tex_key = key, fx_shots_lookup(c);
    if (fx_gpu_init() != 0 || ulen > sizeof g_fx_u) { g_fx_c = NULL; return 0; }
    memcpy(g_fx_u, u, ulen), g_fx_ulen = ulen;
    for (int k = 0; k < 3; k++) g_fx_right[k] = view[k * 4], g_fx_up[k] = view[k * 4 + 1];
    g3fx_step(&g_fx_pool, g_fx_now);
    g3sh_puffs_step(&g_fx_puffs, g_fx_now);
    g_fx_on = 1;
    return 1;
}

static fxq_t *fx_q_add(float d) {
    if (g_fx_nq == MAX_FX_Q) return NULL;
    fxq_t *q = &g_fx_q[g_fx_nq++];
    memset(q, 0, sizeof *q);
    q->d = d;
    return q;
}

static int fx_moved(const g3sh_slot_t *tr) {
    return tr->has_motion && hypotf(hypotf(tr->motion[0], tr->motion[1]), tr->motion[2]) >= SHOT_MOVE_MIN;
}

static int fx_electro(const v3d_fx_sprite_t *s, float t) {
    if (!(s->wid > 1e-4f) || !g3sh_have(g_fx_shot, G3FX_ELECTRO) || !g_fx_electro_n || g_fx_nq + 2 > MAX_FX_Q) return 0;
    const float *eye = (const float *)(const void *)(g_fx_u + 64);
    float a[3], b[3], fade = s->fade * (1 - t);
    g3sh_electro_ends(s->pos, s->axis, s->len, s->wid, a, b);
    fxq_t *r = fx_q_add(s->d), *st = fx_q_add(s->d);
    g3sh_ribbon(a, b, s->wid, eye, g_fx_right, r->p);
    r->corners = 1, r->tex = (uint32_t)g_fx_shot[G3SH_STREEK], r->add = 1;
    for (int k = 0; k < 3; k++) r->c[k] = st->c[k] = 0.5f * (a[k] + b[k]);
    st->w = st->h = ELECTRO_STAR * s->wid, st->tex = (uint32_t)g_fx_shot[G3SH_CORONASTAR], st->add = 1;
    for (int k = 0; k < 3; k++) r->col[k] = st->col[k] = g_fx_electro_rgb[k];
    r->col[3] = ELECTRO_ALPHA * fade, st->col[3] = ELECTRO_STAR_ALPHA * fade;
    return 1;
}

static int fx_bullet(const v3d_fx_sprite_t *s, const g3sh_slot_t *tr, float h) {
    if (!g3sh_have(g_fx_shot, G3FX_BULLET)) return 0;
    fxq_t *q = fx_q_add(s->d);
    if (!q) return 0;
    const float *eye = (const float *)(const void *)(g_fx_u + 64);
    int moving = fx_moved(tr);
    float a[3], b[3] = { s->pos[0], s->pos[1], s->pos[2] + 0.5f * h };
    for (int k = 0; k < 3; k++) a[k] = b[k] - (moving ? tr->motion[k] : s->axis[k] * s->len);
    g3sh_ribbon(a, b, G3SH_BULLET_W, eye, g_fx_right, q->p);
    q->corners = 1, q->tex = (uint32_t)g_fx_shot[G3SH_STREEK], q->add = 1;
    for (int k = 0; k < 3; k++) q->c[k] = 0.5f * (a[k] + b[k]), q->col[k] = 1;
    q->col[3] = s->fade;
    return 1;
}

static int fx_spark(const v3d_fx_sprite_t *s, const g3sh_slot_t *tr, float side) {
    if (!g3sh_have(g_fx_shot, G3FX_SPARK)) return 0;
    fxq_t *q = fx_q_add(s->d);
    if (!q) return 0;
    const float *eye = (const float *)(const void *)(g_fx_u + 64);
    float b[3] = { s->pos[0], s->pos[1], s->pos[2] + 0.5f * side };
    if (fx_moved(tr)) {
        float a[3];
        for (int k = 0; k < 3; k++) a[k] = b[k] - tr->motion[k];
        g3sh_ribbon(a, b, G3SH_SPARK_W, eye, g_fx_right, q->p);
        q->corners = 1, q->tex = (uint32_t)g_fx_shot[G3SH_STREEK];
        for (int k = 0; k < 3; k++) q->c[k] = 0.5f * (a[k] + b[k]);
    } else {
        memcpy(q->c, b, sizeof q->c);
        q->w = q->h = side, q->tex = (uint32_t)g_fx_shot[G3SH_WHITE];
    }
    q->add = 1;
    for (int k = 0; k < 3; k++) q->col[k] = 1;
    q->col[3] = s->fade;
    return 1;
}

static int fx_flash(const v3d_fx_sprite_t *s, int phase) {
    if (!g3sh_have(g_fx_shot, G3FX_FLASH)) return 0;
    int born;
    const g3sh_slot_t *tr = g3sh_track_note(&g_fx_track, s->addr, G3FX_FLASH, s->rel, s->pos, s->tick, &born);
    if (!g3sh_flash_first(phase, s->tick, tr->tick0, &g_fx_seen)) return 1;
    fxq_t *q = fx_q_add(s->d);
    if (!q) return 0;
    float dir[3];
    int owner = g3sh_flash_owner(g_fx_peds, g_fx_npeds, s->pos, s->axis);
    if (!(owner >= 0 && gta2_view3d_peds_muzzle(g_fx_peds[owner].ped, q->c, dir))) {
        memcpy(q->c, s->pos, sizeof q->c);
        q->c[2] += 0.5f * G3SH_FLASH_SIZE;
    }
    q->w = q->h = G3SH_FLASH_SIZE, q->add = 1;
    q->tex = (uint32_t)g_fx_shot[G3SH_GUNFLASH1 + g3sh_flash_pick(s->addr, tr->tick0)];
    for (int k = 0; k < 3; k++) q->col[k] = 1;
    q->col[3] = s->fade;
    return 1;
}

int gta2_view3d_fx_sprite(const v3d_fx_sprite_t *s) {
    if (!g_fx_on || g_fx_built) return 0;
    if (!g_fx_track_have || s->tick != g_fx_track_tick)
        g3sh_track_age(&g_fx_track, s->tick), g_fx_track_tick = s->tick, g_fx_track_have = 1, g3sh_seen_note(&g_fx_seen, s->tick);
    int phase = 0, len = 0, kind = s->bullet ? G3FX_BULLET : s->flame ? G3FX_PED_FLAME : g3fx_classify(s->rel, &phase, &len);
    if (kind == G3FX_NONE) return 0;
    float t = len ? ((float)phase + 0.5f) / (float)len : 0, grow = 1, w = s->w, h = s->h;
    if (kind == G3FX_ELECTRO) return fx_electro(s, t);
    if (kind == G3FX_FLASH) return fx_flash(s, phase);
    if (!(w > 1e-4f && h > 1e-4f)) w = s->px_w / V3D_PX_PER_BLOCK, h = s->px_h / V3D_PX_PER_BLOCK;
    if (kind == G3FX_BULLET || kind == G3FX_SPARK) {
        int born;
        const g3sh_slot_t *tr = g3sh_track_note(&g_fx_track, s->addr, kind, kind == G3FX_BULLET ? -1 : s->rel, s->pos, s->tick, &born);
        if (born && kind == G3FX_SPARK && g_fx_nborn < SPARKS_BORN)
            memcpy(g_fx_born[g_fx_nborn], s->pos, sizeof g_fx_born[0]), g_fx_born_tick[g_fx_nborn++] = s->tick;
        return kind == G3FX_BULLET ? fx_bullet(s, tr, h) : fx_spark(s, tr, fmaxf(w, h));
    }
    if (kind != G3FX_PED_FLAME) w = h = fmaxf(w, h);
    float col[4] = { 1, 1, 1, 1 };
    uint32_t tex;
    int add = 1;
    switch (kind) {
    case G3FX_PED_FLAME:
        if (!fx_ntex(ROLE_FLAME)) return 0;
        tex = g_fx_c->fx_tex[ROLE_FLAME][(uint32_t)(s->flame - 1) % fx_ntex(ROLE_FLAME)];
        break;
    case G3FX_SMOKE:
        if (!fx_ntex(ROLE_SMOKE)) return 0;
        tex = fx_tex_of(ROLE_SMOKE, t), add = 0, grow = 1 + SMOKE_GROW * t;
        for (int k = 0; k < 3; k++) col[k] = SMOKE_GREY * s->shade[k];
        col[3] = SMOKE_ALPHA * (1 - t);
        break;
    case G3FX_FIRE:
        if (!fx_ntex(ROLE_FIRE)) return 0;
        grow = 1 + FIRE_GROW * t;
        if (t < FIRE_TO_SMOKE || !fx_ntex(ROLE_SMOKE)) {
            float f = fminf(t / FIRE_TO_SMOKE, 1);
            tex = fx_tex_of(ROLE_FIRE, f), col[3] = 1 - (1 - FIRE_ALPHA_END) * f;
        } else {
            float f = (t - FIRE_TO_SMOKE) / (1 - FIRE_TO_SMOKE);
            tex = fx_tex_of(ROLE_SMOKE, f), add = 0;
            for (int k = 0; k < 3; k++) col[k] = FIRE_SMOKE_GREY * s->shade[k];
            col[3] = FIRE_SMOKE_ALPHA * (1 - f);
        }
        break;
    case G3FX_JET:
        if (!fx_ntex(ROLE_FLAME)) return 0;
        tex = fx_tex_of(ROLE_FLAME, (float)phase / (float)len), grow = 1 + FIRE_GROW * t;
        col[3] = 1 - (1 - FIRE_ALPHA_END) * t;
        break;
    case G3FX_EXPLOSION:
    case G3FX_RING:
        if (!fx_ntex(ROLE_EXPLOSION)) return 0;
        tex = fx_tex_of(ROLE_EXPLOSION, t), grow = 1 + EXPLO_GROW * t;
        col[3] = (kind == G3FX_RING ? RING_ALPHA : EXPLO_ALPHA) *
                 (t < EXPLO_FADE ? 1 : 1 - (1 - EXPLO_ALPHA_END) * (t - EXPLO_FADE) / (1 - EXPLO_FADE));
        if (kind == G3FX_RING) w *= RING_SCALE, h *= RING_SCALE;
        break;
    default: return 0;
    }
    fxq_t *q = fx_q_add(s->d);
    if (!q) return 0;
    col[3] *= s->fade;
    w *= grow, h *= grow;
    int explo = kind == G3FX_EXPLOSION || kind == G3FX_RING;
    q->c[0] = s->pos[0], q->c[1] = s->pos[1], q->c[2] = s->pos[2] + (explo ? EXPLO_LIFT : 0.5f) * h;
    q->w = w, q->h = h, q->tex = tex, q->add = (uint8_t)add, q->explo = (uint8_t)explo;
    if (explo) {
        uint32_t k, k2;
        memcpy(&k, &s->pos[0], 4), k ^= 0x9E3779B9u;
        memcpy(&k2, &s->pos[1], 4);
        q->rot = 6.2831853f * fx_hash01(k * 31u + k2);
    }
    memcpy(q->col, col, sizeof q->col);
    return 1;
}

void gta2_view3d_fx_electro_colour(const float rgb[3], int texels) {
    if (texels > 0 && rgb) memcpy(g_fx_electro_rgb, rgb, sizeof g_fx_electro_rgb), g_fx_electro_n = texels;
    else g_fx_electro_n = 0;
}

void gta2_view3d_fx_peds(const g3sh_ped_t *p, int n) {
    g_fx_npeds = 0;
    if (!g_fx_on || g_fx_built || !p || n <= 0) return;
    g_fx_npeds = n < V3D_FX_PEDS ? n : V3D_FX_PEDS;
    memcpy(g_fx_peds, p, sizeof g_fx_peds[0] * (size_t)g_fx_npeds);
}

void gta2_view3d_fx_engine(uint32_t car, int state, const float pos[3]) {
    if (!g_fx_on || g_fx_built) return;
    static const int kinds[2] = { G3FX_SMOKE, G3FX_FIRE }, roles[2] = { ROLE_SMOKE, ROLE_FIRE };
    for (int k = 0; k < 2; k++) {
        int rate = g3fx_emit_rate(state, kinds[k]);
        if (rate <= 0 || !fx_ntex(roles[k])) continue;
        float ph = fx_hash01(car * 2654435761u + (uint32_t)k), t0 = fmaxf(g_fx_prev, g_fx_now - MAX_DT), r = (float)rate;
        int a = (int)floorf(r * t0 + ph), b = (int)floorf(r * g_fx_now + ph);
        for (int i = a + 1; i <= b; i++) {
            float jx = 2 * fx_hash01(++g_fx_jit) - 1, jy = 2 * fx_hash01(++g_fx_jit) - 1;
            float p[3] = { pos[0] + ENGINE_JITTER * jx, pos[1] + ENGINE_JITTER * jy, pos[2] };
            g3fx_emit(&g_fx_pool, kinds[k], p, ((float)i - ph) / r);
        }
    }
}

static int fx_far_first(const void *a, const void *b) {
    float x = ((const fxq_t *)a)->d, y = ((const fxq_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void fx_build(vkh_cmd_t *cmd) {
    g_fx_built = 1;
    const float *eye = (const float *)(const void *)(g_fx_u + 64);
    const float *tint = (const float *)(const void *)(g_fx_u + 160);
    if (g_fx_nborn) {
        int group[SPARKS_BORN];
        g3sh_groups((const float (*)[3])g_fx_born, g_fx_nborn, G3SH_PUFF_NEAR, group);
        for (int i = 0; i < g_fx_nborn; i++) {
            if (group[i] != i) continue;
            if (!g3sh_track_bullet_end(&g_fx_track, g_fx_born[i], G3SH_PUFF_NEAR, g_fx_born_tick[i])) continue;
            if (g_fx_shot[G3SH_SMOKE] >= 0) g3sh_puff_emit(&g_fx_puffs, g_fx_born[i], g_fx_now);
        }
    }
    for (int i = 0; i < G3SH_PUFFS && g_fx_shot[G3SH_SMOKE] >= 0; i++) {
        const g3sh_puff_t *p = &g_fx_puffs.p[i];
        if (!p->live) continue;
        float c[3] = { p->pos[0], p->pos[1], p->pos[2] + 0.5f * p->size };
        fxq_t *q = fx_q_add(hypotf(hypotf(c[0] - eye[0], c[1] - eye[1]), c[2] - eye[2]));
        if (!q) break;
        memcpy(q->c, c, sizeof q->c);
        q->w = q->h = p->size, q->rot = (float)p->seq * 2.39996f, q->tex = (uint32_t)g_fx_shot[G3SH_SMOKE];
        for (int k = 0; k < 3; k++) q->col[k] = ENGINE_SMOKE_GREY * tint[k];
        q->col[3] = p->alpha;
    }
    for (int i = 0; i < G3FX_POOL; i++) {
        const g3fx_particle_t *p = &g_fx_pool.p[i];
        if (p->kind == G3FX_NONE) continue;
        int smoke = p->kind == G3FX_SMOKE;
        if (!fx_ntex(smoke ? ROLE_SMOKE : ROLE_FIRE)) continue;
        fxq_t *q = fx_q_add(hypotf(hypotf(p->pos[0] - eye[0], p->pos[1] - eye[1]), p->pos[2] - eye[2]));
        if (!q) break;
        memcpy(q->c, p->pos, sizeof q->c);
        q->w = q->h = p->size, q->rot = (float)p->seq * 2.39996f;
        q->tex = fx_tex_of(smoke ? ROLE_SMOKE : ROLE_FIRE, p->t), q->add = (uint8_t)!smoke;
        for (int k = 0; k < 3; k++) q->col[k] = smoke ? ENGINE_SMOKE_GREY * tint[k] : 1;
        q->col[3] = p->alpha;
    }
    if (!g_fx_nq) return;
    for (int i = 0; i < g_fx_nq; i++) {
        if (!g_fx_q[i].explo) continue;
        int n = 0;
        for (int j = 0; j < g_fx_nq; j++)
            n += g_fx_q[j].explo && fabsf(g_fx_q[j].c[0] - g_fx_q[i].c[0]) < 1 && fabsf(g_fx_q[j].c[1] - g_fx_q[i].c[1]) < 1;
        if ((float)n > EXPLO_CROWD) g_fx_q[i].col[3] *= EXPLO_CROWD / (float)n;
    }
    qsort(g_fx_q, (size_t)g_fx_nq, sizeof g_fx_q[0], fx_far_first);
    for (int i = 0; i < g_fx_nq; i++) {
        const fxq_t *q = &g_fx_q[i];
        if (q->corners) {
            static const int at[6] = { 0, 1, 2, 0, 2, 3 };
            static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
            for (int v = 0; v < 6; v++) {
                fxv_t *o = &g_fx_v[i * 6 + v];
                memcpy(o->p, q->p[at[v]], sizeof o->p);
                memcpy(o->uv, uv[at[v]], sizeof o->uv);
                memcpy(o->col, q->col, sizeof o->col);
            }
            continue;
        }
        float cr = cosf(q->rot), sr = sinf(q->rot);
        static const float corner[6][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
        for (int v = 0; v < 6; v++) {
            float x = corner[v][0] * 0.5f * q->w, y = corner[v][1] * 0.5f * q->h;
            float rx = x * cr - y * sr, ry = x * sr + y * cr;
            fxv_t *o = &g_fx_v[i * 6 + v];
            for (int k = 0; k < 3; k++) o->p[k] = q->c[k] + g_fx_right[k] * rx + g_fx_up[k] * ry;
            o->uv[0] = corner[v][0] > 0 ? 1 : 0, o->uv[1] = corner[v][1] > 0 ? 0 : 1;
            memcpy(o->col, q->col, sizeof o->col);
        }
    }
    size_t bytes = sizeof g_fx_v[0] * 6 * (size_t)g_fx_nq;
    void *dst = vkh_transient(cmd, bytes, 16, &g_fx_vb, &g_fx_vboff);
    if (!dst) { g_fx_vb = VK_NULL_HANDLE, g_fx_next = g_fx_nq; return; }
    memcpy(dst, g_fx_v, bytes);
}

int gta2_view3d_fx_draw_vk(vkh_cmd_t *cmd, float d) {
    if (!g_fx_on) return 0;
    if (!g_fx_built) fx_build(cmd);
    if (g_fx_next >= g_fx_nq || !(g_fx_q[g_fx_next].d > d) || !g_fx_vb) return 0;
    VkSampler smp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_set_vertices(cmd, g_fx_vb, g_fx_vboff);
    if (v3d_vk_bind_ubo(cmd, 0, g_fx_u, g_fx_ulen) != 0) return 0;
    int n = 0, pipe = -1;
    while (g_fx_next < g_fx_nq && g_fx_q[g_fx_next].d > d) {
        int i = g_fx_next, j = i + 1;
        while (j < g_fx_nq && g_fx_q[j].d > d && g_fx_q[j].tex == g_fx_q[i].tex && g_fx_q[j].add == g_fx_q[i].add) j++;
        g_fx_next = j;
        vkh_tex_t *t = gta2_view3d_cars_texture_vk(cmd, g_fx_q[i].tex);
        if (!t) continue;
        if (pipe != g_fx_q[i].add) vkh_set_pipe(cmd, g_fx_pp[g_fx_q[i].add]), pipe = g_fx_q[i].add;
        vkh_set_tex(cmd, 1, t, smp);
        vkh_draw(cmd, (uint32_t)i * 6, (uint32_t)(j - i) * 6);
        n += j - i;
    }
    return n ? n : 1;
}

void gta2_view3d_fx_end_vk(vkh_cmd_t *cmd) {
    if (!g_fx_on) return;
    gta2_view3d_fx_draw_vk(cmd, -1.0f);
    g_fx_vb = VK_NULL_HANDLE, g_fx_on = 0;
}

void gta2_view3d_fx_exit(void) {
    g_fx_exit = 1, g_fx_on = 0, g_fx_pp[0] = g_fx_pp[1] = NULL, g_fx_gpu = 0;
}
