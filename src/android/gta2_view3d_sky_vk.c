/*
 * gta2_view3d_sky_vk.c - Android Vulkan 3D sky, clouds/sun/moon/stars, night lamps/beams, and rain.
 * Mirrors src/macos/gta2_view3d_sky.m, gta2_view3d_night.m, and gta2_view3d_rain.m.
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
#include "gta2_props3d.h"
#include "gta2_vk_g3tex.h"
#include "gta2_view3d_vk_int.h"
#include "v3d_sky_vert.spv.h"
#include "v3d_sky_frag.spv.h"
#include "v3d_skyobj_vert.spv.h"
#include "v3d_skyobj_add_frag.spv.h"
#include "v3d_skyobj_alpha_frag.spv.h"
#include "v3d_rain_vert.spv.h"
#include "v3d_rain_frag.spv.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int gta_menu_gta2_sky3d(void);
int gta_menu_gta2_sky3d_time(void);
int gta_menu_gta2_sky3d_hour(void);
int gta_menu_gta2_sky3d_weather(void);
const char *gta_menu_gta2_sky3d_dir(char *buf, size_t n);

static double sky_now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* ========================================================================
 * SKY (gradient + sun, moon, clouds, stars)
 * ======================================================================== */

enum { SRC_LEVEL, SRC_CLOCK3D, SRC_MAC, SRC_FIXED, SRC_ENV };
static const char *const k_src_name[5] = { "GTA2's light", "3D clock", "Device clock", "fixed hour", "GTA2_3D_SKY" };
static const char *const k_weather_name[G3S_WEATHERS] = { "sunny", "cloudy", "rain", "fog" };
static const char *const k_sky_tex[] = {
    "corona", "coronastar", "coronamoon", "cloud1", "cloud2", "cloud3", "cloudhilit",
    "cloudmasked", "headlight", "shad_exp", "lamp_shad_64", "pointlight"
};
#define NSKYTEX ((int)(sizeof k_sky_tex / sizeof *k_sky_tex))

typedef struct { float pos[4], cb[4], ct[4], sz[4]; } skyobj_t;
#define SKYOBJ_MAX 16

static g3s_cache_t g_sky_c;
static int g_sky_open, g_sky_failed, g_sky_want_said = -1, g_sky_exit;
static pthread_t g_sky_thread;
static int g_sky_thread_set;
static vkh_tex_t **g_sky_tex;
static int8_t *g_sky_tex_state;
static vkh_pipe_t *g_sky_pp, *g_so_add, *g_so_alpha;
static int g_sky_gpu, g_so_gpu;

static int g_sky_on;
static float g_sky_scene = 1.0f, g_sky_a = 1.0f, g_sky_hour = 12.0f, g_sky_mix = 1.0f;
static int g_sky_src = -1, g_sky_from, g_sky_to, g_sky_wx_snap = 1;
static double g_sky_wx_t;
static g3s_row_t g_sky_row;
static float g_sky_tone[3] = { 1.0f, 1.0f, 1.0f };
static int g_sky_bright_said;
static float g_sky_level_a = -1.0f, g_sky_level_hour;
static double g_sky_clock_t0 = -1;
static int g_sky_clock_start = -1;
static int g_sky_env_read, g_sky_env_ok, g_sky_env_weather;
static float g_sky_env_hour;

static void sky_on_draw_thread(void) {
    if (!g_sky_thread_set) g_sky_thread = pthread_self(), g_sky_thread_set = 1;
}

static int sky_tex_index(const char *name) {
    for (uint32_t i = 0; i < g_sky_c.tex.ntextures; i++)
        if (!strcasecmp(g_sky_c.tex.textures[i].name, name)) return (int)i;
    return -1;
}

static void sky_cache_close(void) {
    if (g_sky_tex)
        for (uint32_t i = 0; i < g_sky_c.tex.ntextures; i++) vkh_tex_release(g_sky_tex[i]);
    free(g_sky_tex), g_sky_tex = NULL;
    free(g_sky_tex_state), g_sky_tex_state = NULL;
    if (g_sky_open) g3s_close(&g_sky_c);
    g_sky_open = 0, g_sky_level_a = -1.0f;
}

static void sky_tex_note(const char *name, const char **seen, int *nseen, int cap, int *found, char *miss, size_t mn) {
    if (!name || !name[0]) return;
    for (int i = 0; i < *nseen; i++) if (!strcasecmp(seen[i], name)) return;
    if (*nseen == cap) return;
    seen[(*nseen)++] = name;
    if (sky_tex_index(name) >= 0) { (*found)++; return; }
    size_t l = strlen(miss);
    if (l + strlen(name) + 3 < mn) snprintf(miss + l, mn - l, "%s%s", l ? ", " : "", name);
}

static void sky_cache_open(void) {
    char dir[PATH_MAX], why[512], miss[512] = "";
    struct stat st;
    g_sky_failed = 1;
    if (!gta_menu_gta2_sky3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] sky: no folder (no ini path to find gta3-sky beside); the classic sky\n");
        return;
    }
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "[3d] sky: no folder %s; the classic sky\n", dir);
        return;
    }
    why[0] = 0;
    if (g3s_open(&g_sky_c, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] sky: %s: %s; the classic sky\n", dir, why);
        return;
    }
    uint32_t n = g_sky_c.tex.ntextures;
    g_sky_tex = calloc(n ? n : 1, sizeof *g_sky_tex);
    g_sky_tex_state = calloc(n ? n : 1, sizeof *g_sky_tex_state);
    if (!g_sky_tex || !g_sky_tex_state) {
        free(g_sky_tex), g_sky_tex = NULL;
        free(g_sky_tex_state), g_sky_tex_state = NULL;
        g3s_close(&g_sky_c);
        return;
    }
    g_sky_open = 1, g_sky_failed = 0, g_sky_level_a = -1.0f;
    const char *seen[64];
    int nseen = 0, found = 0;
    for (int i = 0; i < NSKYTEX; i++) sky_tex_note(k_sky_tex[i], seen, &nseen, 64, &found, miss, sizeof miss);
    for (int r = 0; r < g_sky_c.nrain; r++)
        for (int t = 0; t < g_sky_c.rain[r].ntex; t++) sky_tex_note(g_sky_c.rain[r].tex[t], seen, &nseen, 64, &found, miss, sizeof miss);
    for (uint32_t i = 0; i < g_sky_c.nlights; i++) {
        sky_tex_note(g_sky_c.lights[i].corona, seen, &nseen, 64, &found, miss, sizeof miss);
        sky_tex_note(g_sky_c.lights[i].shadow, seen, &nseen, 64, &found, miss, sizeof miss);
    }
    fprintf(stderr, "[3d] sky: GTA III sky from %s (disc %.12s...): %u lights, %d rain, textures %d/%d (missing: %s)\n",
            dir, g_sky_c.sha256, g_sky_c.nlights, g_sky_c.nrain, found, nseen, miss[0] ? miss : "none");
}

void gta2_view3d_sky_start(void) {
    if (!g_gta2_3d_want) return;
    if (gta_menu_gta2_sky3d()) sky_cache_open();
    else fprintf(stderr, "[3d] sky: classic (the option: [game] sky3d=classic)\n");
    g_sky_want_said = gta_menu_gta2_sky3d();
}

static void sky_env_read(void) {
    if (g_sky_env_read) return;
    g_sky_env_read = 1;
    const char *e = getenv("GTA2_3D_SKY");
    if (!e) return;
    if (g3s_parse_env(e, &g_sky_env_hour, &g_sky_env_weather) == 0) g_sky_env_ok = 1;
}

static int sky_clamp_idx(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }

int gta2_view3d_sky_update(double game_t, float scene) {
    g_sky_scene = scene, g_sky_a = g3s_game_light(scene), g_sky_on = 0;
    g3s_tone(NULL, NULL, g_sky_a, 0, g_sky_tone);
    if (g_sky_exit) return 0;
    sky_on_draw_thread();
    int want = gta_menu_gta2_sky3d();
    if (want != g_sky_want_said) {
        fprintf(stderr, "[3d] sky: %s (the option)\n", want ? "GTA III" : "classic");
        g_sky_want_said = want;
    }
    if (!want) {
        if (g_sky_open) sky_cache_close(), fprintf(stderr, "[3d] sky: the GTA III sky freed\n");
        g_sky_failed = 0, g_sky_clock_start = -1, g_sky_wx_snap = 1;
        return 0;
    }
    if (!g_sky_open && !g_sky_failed) sky_cache_open();
    if (!g_sky_open) { g_sky_wx_snap = 1; return 0; }
    sky_env_read();
    int src = g_sky_env_ok ? SRC_ENV : sky_clamp_idx(gta_menu_gta2_sky3d_time(), 4);
    int start = sky_clamp_idx(gta_menu_gta2_sky3d_hour(), G3S_HOURS);
    switch (src) {
    case SRC_ENV: g_sky_hour = g_sky_env_hour; break;
    case SRC_LEVEL:
        if (g_sky_a != g_sky_level_a) g_sky_level_a = g_sky_a, g_sky_level_hour = g3s_hour_level(&g_sky_c, g_sky_a);
        g_sky_hour = g_sky_level_hour;
        break;
    case SRC_CLOCK3D:
        if (g_sky_src != SRC_CLOCK3D || g_sky_clock_start != start || g_sky_clock_t0 < 0 || game_t < g_sky_clock_t0)
            g_sky_clock_t0 = game_t, g_sky_clock_start = start;
        g_sky_hour = g3s_hour_run((float)start, game_t - g_sky_clock_t0);
        break;
    case SRC_MAC: {
        time_t now = time(NULL);
        struct tm lt;
        g_sky_hour = localtime_r(&now, &lt) ? g3s_hour_mac(&lt) : 12.0f;
        break;
    }
    default: g_sky_hour = (float)start; break;
    }
    g_sky_src = src;
    int wx = g_sky_env_ok ? g_sky_env_weather : sky_clamp_idx(gta_menu_gta2_sky3d_weather(), G3S_WEATHERS);
    if (g_sky_env_ok || g_sky_wx_snap) {
        g_sky_from = g_sky_to = wx, g_sky_mix = 1.0f, g_sky_wx_snap = 0;
    } else {
        if (wx != g_sky_to) {
            g3s_weather_change(&g_sky_from, &g_sky_to, &g_sky_mix, wx);
            fprintf(stderr, "[3d] sky: weather %s -> %s\n", k_weather_name[g_sky_from], k_weather_name[g_sky_to]);
        }
        g_sky_mix = g3s_weather_step(g_sky_mix, (float)(game_t - g_sky_wx_t));
        if (g_sky_mix >= 1.0f) g_sky_from = g_sky_to;
    }
    g_sky_wx_t = game_t;
    g3s_mix(&g_sky_c, g_sky_hour, g_sky_from, g_sky_to, g_sky_mix, &g_sky_row);
    if (g3s_tone(&g_sky_c, &g_sky_row, g_sky_a, src == SRC_LEVEL, g_sky_tone) && !g_sky_bright_said) {
        g_sky_bright_said = 1;
        fprintf(stderr, "[3d] sky: hour brighter than city (%s, a=%.2f)\n", k_src_name[src], (double)g_sky_a);
    }
    g_sky_on = 1;
    return 1;
}

float gta2_view3d_sky_light(void) { return g_sky_a; }
void gta2_view3d_sky_new_level(void) { g_sky_bright_said = 0, g_sky_wx_snap = 1; }
const g3s_row_t *gta2_view3d_sky_row(void) { return g_sky_on ? &g_sky_row : NULL; }
float gta2_view3d_sky_hour(void) { return g_sky_hour; }
const g3s_cache_t *gta2_view3d_sky_cache(void) { return g_sky_open && !g_sky_exit ? &g_sky_c : NULL; }
float gta2_view3d_sky_weight(int weather) { return g_sky_on ? g3s_weight(g_sky_from, g_sky_to, g_sky_mix, weather) : 0.0f; }

int gta2_view3d_sky_uniforms(float sky[4], float tone[4], float fog3[4]) {
    tone[0] = g_sky_tone[0], tone[1] = g_sky_tone[1], tone[2] = g_sky_tone[2], tone[3] = 1.0f;
    if (!g_sky_on) {
        fog3[0] = fog3[1] = fog3[2] = fog3[3] = 0.0f;
        return 0;
    }
    for (int i = 0; i < 3; i++) sky[i] = g_sky_row.c[G3S_SKY_BOT + i] / 255.0f;
    sky[3] = 1.0f;
    float f[2];
    g3s_fog_blocks(&g_sky_row, f);
    fog3[0] = f[0], fog3[1] = f[1], fog3[2] = 1.0f, fog3[3] = 0.0f;
    return 1;
}

static int sky_gpu_init(void) {
    if (g_sky_gpu) return g_sky_gpu > 0 ? 0 : -1;
    g_sky_gpu = -1;
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_sky_vert, .vs_n = gta2_spv_v3d_sky_vert_size,
        .fs = gta2_spv_v3d_sky_frag, .fs_n = gta2_spv_v3d_sky_frag_size,
        .layout = { .bindings = NULL, .nbindings = 0, .push_bytes = 48 },
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_none() },
    };
    g_sky_pp = vkh_pipe_graphics(&d);
    if (!g_sky_pp) return -1;
    g_sky_gpu = 1;
    return 0;
}

static int skyobj_gpu_init(void) {
    if (g_so_gpu) return g_so_gpu > 0 ? 0 : -1;
    g_so_gpu = -1;
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_skyobj_vert, .vs_n = gta2_spv_v3d_skyobj_vert_size,
        .fs = gta2_spv_v3d_skyobj_add_frag, .fs_n = gta2_spv_v3d_skyobj_add_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 96 },
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_add_keep_alpha() },
    };
    g_so_add = vkh_pipe_graphics(&d);
    d.fs = gta2_spv_v3d_skyobj_alpha_frag;
    d.fs_n = gta2_spv_v3d_skyobj_alpha_frag_size;
    d.blend[0] = v3d_vk_blend_alpha_keep_alpha();
    g_so_alpha = vkh_pipe_graphics(&d);
    if (!g_so_add || !g_so_alpha) return -1;
    g_so_gpu = 1;
    return 0;
}

static void so_add(skyobj_t *list, int *n, const float c[3], float hx, float hy, const float cb[4], const float ct[4]) {
    if (*n >= SKYOBJ_MAX) return;
    skyobj_t *o = &list[(*n)++];
    o->pos[0] = c[0], o->pos[1] = c[1], o->pos[2] = c[2], o->pos[3] = 0;
    memcpy(o->cb, cb, sizeof o->cb), memcpy(o->ct, ct, sizeof o->ct);
    o->sz[0] = hx, o->sz[1] = hy, o->sz[2] = o->sz[3] = 0;
}

/* One draw: the list's quads in the texture `name`, blended as GTA III blends that texture (g3s_sky_blend, as the
 * Mac's so_draw); nothing if the cache lacks it, it could not be made, or it is not a sky sprite. */
static void so_draw(vkh_cmd_t *cmd, const char *name, const skyobj_t *list, int n, const float pc[24]) {
    int blend = g3s_sky_blend(name);
    if (n <= 0 || blend == G3S_BLEND_NONE) return;
    vkh_tex_t *t = gta2_view3d_sky_texture_vk(cmd, name);
    if (!t) return;
    VkSampler smp = vkh_sampler_mips(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f, 0);   /* level 0, as the Mac's */
    vkh_set_pipe(cmd, blend == G3S_BLEND_ALPHA ? g_so_alpha : g_so_add);
    vkh_set_bytes(cmd, VK_SHADER_STAGE_VERTEX_BIT, 0, pc, 96);
    if (v3d_vk_bind_ssbo(cmd, 0, list, (size_t)n * sizeof *list) != 0) return;
    vkh_set_tex(cmd, 1, t, smp);
    vkh_draw_instanced(cmd, 0, 4, (uint32_t)n);
}

static void so_at(const float eye[3], const float d[3], float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = eye[i] + d[i] * V3D_SKY_DIST;
}

static void so_dir_az_el(float az, float el, float d[3]) {
    float a = az * (float)M_PI / 180.0f, e = el * (float)M_PI / 180.0f;
    d[0] = cosf(e) * cosf(a), d[1] = cosf(e) * sinf(a), d[2] = sinf(e);
}

static const float k_star_r[11][2] = {
    { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 },
    { 1, 4 }, { 1.8f, 3.4f }, { 1.8f, 2.6f }, { 1, 2 },
    { 1.4f, 1 }, { 2, 0 }
};
#define STAR_STEP 0.05f
#define STAR_U0 (-0.22f)
#define STAR_V0 0.10f
#define STAR_HALF 1.5f
#define STAR_BIG_U 0.22f
#define STAR_BIG_V 0.26f
#define STAR_BIG_HALF 4.0f

static int so_heading(const float view[16], float hf[3], float hr[3]) {
    float f[2] = { view[2], view[6] }, u[2] = { view[1], view[5] }, r[2] = { view[0], view[4] };
    float lf = hypotf(f[0], f[1]), lr = hypotf(r[0], r[1]);
    if (lf < 0.05f) lf = hypotf(u[0], u[1]), f[0] = u[0], f[1] = u[1];
    if (lf < 0.05f || lr < 0.05f || isnan(lf) || isnan(lr)) return 0;
    hf[0] = f[0] / lf, hf[1] = f[1] / lf, hf[2] = 0;
    hr[0] = r[0] / lr, hr[1] = r[1] / lr, hr[2] = 0;
    return 1;
}

static void so_star_dir(const float hf[3], const float hr[3], float u, float v, float d[3]) {
    float x = hf[0] + hr[0] * u, y = hf[1] + hr[1] * u, z = v, l = sqrtf(x * x + y * y + z * z);
    d[0] = x / l, d[1] = y / l, d[2] = z / l;
}

static void skyobj_draw(vkh_cmd_t *cmd, const float vp[16], const float view[16], const float eye[3]) {
    if (skyobj_gpu_init() != 0) return;
    float pc[24];
    memcpy(pc, vp, 64);
    pc[16] = view[0], pc[17] = view[4], pc[18] = view[8], pc[19] = 0;
    pc[20] = view[1], pc[21] = view[5], pc[22] = view[9], pc[23] = 0;
    float foggy = gta2_view3d_sky_weight(G3S_FOGGY);
    float cover = gta2_view3d_sky_weight(G3S_CLOUDY) + gta2_view3d_sky_weight(G3S_RAINY);
    float moon, stars, vis = 1.0f - fmaxf(foggy, cover);
    vis = vis < 0.0f ? 0.0f : vis > 1.0f ? 1.0f : vis;
    g3s_night_sky(g_sky_hour, foggy, cover, &moon, &stars);
    skyobj_t list[SKYOBJ_MAX];
    int n;
    float c[3], d[3];
    vkh_set_depth(cmd, 0, 0, VK_COMPARE_OP_ALWAYS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);

    /* The low clouds, as the Mac's (gta2_view3d_sky.m): a ring of V3D_CLOUDS quads, 30 degrees apart, cloud1-3 in
     * turn, each at its own elevation of 4 to 10 degrees, V3D_CLOUD_HALF_W by V3D_CLOUD_HALF_H (re3's size), added in
     * LowClouds times the clear sky's share (g3s_low_clouds): cloud1-3 have no alpha and are black around the cloud,
     * so a cloud only lightens the sky by its texture's shape, never a dark box. */
    {
        float lo[3], k0[4];
        g3s_low_clouds(&g_sky_row, foggy, cover, lo);
        k0[0] = lo[0], k0[1] = lo[1], k0[2] = lo[2], k0[3] = 1.0f;
        if (k0[0] > 0.0f || k0[1] > 0.0f || k0[2] > 0.0f)
            for (int k = 0; k < 3; k++) {
                static const char *const tn[3] = { "cloud1", "cloud2", "cloud3" };
                n = 0;
                for (int i = k; i < V3D_CLOUDS; i += 3) {
                    so_dir_az_el((float)i * (360.0f / V3D_CLOUDS),
                                 4.0f + 6.0f * (float)((i * 7) % V3D_CLOUDS) / (V3D_CLOUDS - 1), d);
                    so_at(eye, d, c);
                    so_add(list, &n, c, V3D_CLOUD_HALF_W, V3D_CLOUD_HALF_H, k0, k0);
                }
                so_draw(cmd, tn[k], list, n, pc);
            }
    }

    g3s_sun_dir(g_sky_hour, d);
    if (d[2] > 0.0f && vis > 0.0f) {
        float sz = g_sky_row.c[G3S_SUN_SZ] * V3D_SUN_SCALE, k0[4], k1[4];
        for (int i = 0; i < 3; i++) {
            k0[i] = g_sky_row.c[G3S_SUN_CORE + i] / 255.0f * vis;
            k1[i] = g_sky_row.c[G3S_SUN_CORONA + i] / 255.0f * vis;
        }
        k0[3] = k1[3] = 1.0f;
        n = 0;
        so_at(eye, d, c);
        so_add(list, &n, c, sz * V3D_SUN_CORONA_X, sz * V3D_SUN_CORONA_X, k1, k1);
        so_add(list, &n, c, sz, sz, k0, k0);
        so_draw(cmd, "corona", list, n, pc);
    }

    if (moon > 0.0f) {
        float k0[4] = { moon, moon, moon, 1 };
        float el = V3D_MOON_ELEV * (float)M_PI / 180.0f;
        d[0] = 0.8f * cosf(el), d[1] = 0.6f * cosf(el), d[2] = sinf(el);
        n = 0;
        so_at(eye, d, c);
        so_add(list, &n, c, V3D_MOON_SIZE, V3D_MOON_SIZE, k0, k0);
        so_draw(cmd, "coronamoon", list, n, pc);
    }

    float hf[3], hr[3];
    if (stars > 0.0f && so_heading(view, hf, hr)) {
        float w = 0.85f * stars, k0[4] = { w, w, w, 1 };
        n = 0;
        for (int i = 0; i < 11; i++) {
            so_star_dir(hf, hr, STAR_U0 + k_star_r[i][0] * STAR_STEP, STAR_V0 + k_star_r[i][1] * STAR_STEP, d);
            so_at(eye, d, c);
            so_add(list, &n, c, STAR_HALF, STAR_HALF, k0, k0);
        }
        double t = sky_now_s();
        float tw = 0.8f + 0.2f * sinf((float)(t * 3.1)) * sinf((float)(t * 1.3 + 1.0));
        float kb = 0.85f * stars * tw, k1[4] = { kb, kb, kb, 1 };
        so_star_dir(hf, hr, STAR_BIG_U, STAR_BIG_V, d);
        so_at(eye, d, c);
        so_add(list, &n, c, STAR_BIG_HALF, STAR_BIG_HALF, k1, k1);
        so_draw(cmd, "coronastar", list, n, pc);
    }
}

void gta2_view3d_sky_draw_vk(vkh_cmd_t *cmd, const float vp[16], const float view[16], const float eye[3]) {
    if (!g_sky_on || g_sky_exit || !cmd || sky_gpu_init() != 0) return;
    float fwd[3] = { view[2], view[6], view[10] };
    struct { float bot[4], top[4], band[4]; } k;
    for (int i = 0; i < 3; i++) {
        k.bot[i] = g_sky_row.c[G3S_SKY_BOT + i] / 255.0f;
        k.top[i] = g_sky_row.c[G3S_SKY_TOP + i] / 255.0f;
    }
    k.bot[3] = k.top[3] = 1.0f;
    k.band[0] = v3d_sky_horizon_ndc(vp, eye, fwd), k.band[1] = V3D_SKY_BAND, k.band[2] = k.band[3] = 0.0f;
    vkh_set_pipe(cmd, g_sky_pp);
    vkh_set_depth(cmd, 0, 0, VK_COMPARE_OP_ALWAYS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_bytes(cmd, VK_SHADER_STAGE_FRAGMENT_BIT, 0, &k, sizeof k);
    vkh_draw(cmd, 0, 3);
    skyobj_draw(cmd, vp, view, eye);
}

vkh_tex_t *gta2_view3d_sky_texture_vk(vkh_cmd_t *cmd, const char *name) {
    if (g_sky_exit || !g_sky_open || !cmd || !name) return NULL;
    int i = sky_tex_index(name);
    if (i < 0) return NULL;
    if (g_sky_tex_state[i]) return g_sky_tex_state[i] > 0 ? g_sky_tex[i] : NULL;
    g_sky_tex_state[i] = -1;
    int again;
    vkh_tex_t *x = v3d_vk_tex_from_g3t(cmd, &g_sky_c.tex.textures[i], "sky", &again);
    if (!x) {
        if (again) g_sky_tex_state[i] = 0;                 /* a passing failure: tried again at the next sight */
        return NULL;
    }
    g_sky_tex[i] = x, g_sky_tex_state[i] = 1;
    return x;
}

void gta2_view3d_sky_exit(void) {
    g_sky_exit = 1;
    if (g_sky_thread_set && pthread_equal(pthread_self(), g_sky_thread)) {
        sky_cache_close();
        g_sky_pp = g_so_add = g_so_alpha = NULL;
        g_sky_gpu = g_so_gpu = 0;
    }
}

/* ========================================================================
 * NIGHT (2dfx lamp coronas, ground pools, traffic signal glow, headlight beams)
 * ======================================================================== */

#define NIGHT_MEMO 16
typedef struct { char name[G3S_NAME]; vkh_tex_t *t; int slot; } night_memo_t;
typedef struct { float at[3], half, rgb[3], alpha; vkh_tex_t *t; } night_pool_t;

static int g_night_on, g_night_exit;
static vkh_cmd_t *g_night_cmd;
static const g3s_cache_t *g_night_cache;
static g3s_row_t g_night_row;
static float g_night_hour, g_night_wet, g_night_foggy, g_night_eye[3];
static uint32_t g_night_ms;
static night_memo_t g_night_memo[NIGHT_MEMO];
static int g_night_nmemo;
static night_pool_t g_night_pool[V3D_NIGHT_POOLS];
static int g_night_npool;

static night_memo_t *night_memo(const char *name) {
    if (!name || !name[0]) return NULL;
    for (int i = 0; i < g_night_nmemo; i++)
        if (!strcmp(g_night_memo[i].name, name)) return &g_night_memo[i];
    if (g_night_nmemo >= NIGHT_MEMO) return NULL;
    night_memo_t *m = &g_night_memo[g_night_nmemo++];
    snprintf(m->name, sizeof m->name, "%s", name);
    m->t = gta2_view3d_sky_texture_vk(g_night_cmd, name);
    m->slot = -2;
    return m;
}

void gta2_view3d_night_frame_vk(vkh_cmd_t *cmd, const float eye[3]) {
    g_night_on = 0, g_night_npool = 0, g_night_nmemo = 0;
    g_night_ms = hle_ticks_ms();
    const g3s_row_t *r = gta2_view3d_sky_row();
    g_night_cache = gta2_view3d_sky_cache();
    g_night_cmd = cmd;
    if (!g_night_exit && r && g_night_cache && cmd && eye) {
        g_night_row = *r;
        g_night_hour = gta2_view3d_sky_hour();
        g_night_wet = gta2_view3d_sky_weight(G3S_RAINY);
        g_night_foggy = gta2_view3d_sky_weight(G3S_FOGGY);
        memcpy(g_night_eye, eye, sizeof g_night_eye);
        g_night_on = 1;
    }
}

void gta2_view3d_night_lamp(const float at[3], const g3s_light_t *l, uint32_t index, uint8_t seed) {
    if (!g_night_on || !l || !at) return;
    if (!g3s_lamp_on(l->flash, g_night_hour, g_night_wet, g_night_ms, index, seed)) return;
    float dx = at[0] - g_night_eye[0], dy = at[1] - g_night_eye[1], dz = at[2] - g_night_eye[2];
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    float rgb[3] = { l->rgba[0] / 255.0f, l->rgba[1] / 255.0f, l->rgba[2] / 255.0f };
    float in = g3s_corona_fade(d, l->corona_far * V3D_PED_BLOCKS_PER_UNIT);
    if (in > 0 && l->corona_size > 0) {
        night_memo_t *m = night_memo(l->corona);
        if (m && m->t) {
            if (m->slot == -2) m->slot = gta2_view3d_corona_slot_vk(m->t);
            if (m->slot >= 0) {
                float size = l->corona_size * V3D_PED_BLOCKS_PER_UNIT * g3s_corona_fog_scale(g_night_foggy, d);
                gta2_view3d_corona_add(m->slot, at, size, rgb, in);
            }
        }
    }
    float pa = g3s_pool_alpha(l->shadow_intensity, &g_night_row);
    if (l->shadow_size > 0 && pa > 0 && g_night_npool < V3D_NIGHT_POOLS) {
        night_memo_t *m = night_memo(l->shadow);
        if (m && m->t) {
            night_pool_t *p = &g_night_pool[g_night_npool++];
            memcpy(p->at, at, sizeof p->at), memcpy(p->rgb, rgb, sizeof p->rgb);
            p->half = l->shadow_size * V3D_PED_BLOCKS_PER_UNIT, p->alpha = pa, p->t = m->t;
        }
    }
}

void gta2_view3d_night_prop(const char *model, const float m[12]) {
    if (!g_night_on || !model || !m) return;
    const g3s_light_t *l = NULL;
    uint32_t n = g3s_lights(g_night_cache, model, &l);
    if (!n) return;
    uint8_t seed = g3s_seed(m[3], m[7]);
    for (uint32_t i = 0; i < n; i++) {
        const float *p = l[i].pos;
        float at[3];
        for (int r = 0; r < 3; r++) at[r] = m[4 * r] * p[0] + m[4 * r + 1] * p[1] + m[4 * r + 2] * p[2] + m[4 * r + 3];
        gta2_view3d_night_lamp(at, &l[i], i, seed);
    }
}

void gta2_view3d_night_signal(const float lens[3], int frame, float fade) {
    int lamp = g3o_signal_lamp_of_frame(frame);
    float rgb[3], size, fa = fade < 1.0f ? (fade > 0.0f ? fade : 0.0f) : 1.0f;
    if (!g_night_on || !lens || lamp < 0 || !(fa > 0)) return;
    if (g3s_signal_corona(lamp, &g_night_row, rgb, &size) < 0) return;
    float dx = lens[0] - g_night_eye[0], dy = lens[1] - g_night_eye[1], dz = lens[2] - g_night_eye[2];
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    float in = g3s_corona_fade(d, G3S_SIGNAL_FAR) * fa;
    if (in > 0) {
        night_memo_t *m = night_memo("coronastar");
        if (m && m->t) {
            if (m->slot == -2) m->slot = gta2_view3d_corona_slot_vk(m->t);
            if (m->slot >= 0) gta2_view3d_corona_add(m->slot, lens, size, rgb, in);
        }
    }
    float pa = g3s_signal_pool(&g_night_row) * fa;
    if (pa > 0 && g_night_npool < V3D_NIGHT_POOLS) {
        g3s_row_t unit = g_night_row;
        float prgb[3], psize;
        unit.c[G3S_SPR_BGHT] = 1.0f / 0.7f;
        if (g3s_signal_corona(lamp, &unit, prgb, &psize) < 0) return;
        night_memo_t *m = night_memo("shad_exp");
        if (m && m->t) {
            night_pool_t *p = &g_night_pool[g_night_npool++];
            memcpy(p->at, lens, sizeof p->at), memcpy(p->rgb, prgb, sizeof p->rgb);
            p->half = G3S_SIGNAL_POOL_HALF, p->alpha = pa, p->t = m->t;
        }
    }
}

static void night_beam(const float at[3], const float fwd[2], float wid, float alpha) {
    static const float rgb[3] = V3D_BEAM_RGB;
    float h = atan2f(fwd[0], -fwd[1]);
    gta2_view3d_shadow_glow(at[0] + fwd[0] * V3D_BEAM_LEN * 0.5f, at[1] + fwd[1] * V3D_BEAM_LEN * 0.5f, at[2], h,
                            V3D_BEAM_LEN * 0.5f, wid * 0.5f, rgb, alpha, V3D_GLOW_BEAM);
}

void gta2_view3d_night_ground(void) {
    if (!g_night_on) return;
    g_night_on = 0;
    vkh_tex_t *pool_tex = g_night_npool ? g_night_pool[0].t : NULL;
    float ls = g_night_row.c[G3S_LIGHT_SHD] / 100.0f;
    ls = ls > 0 ? (ls < 1 ? ls : 1) : 0;
    const v3d_headlight_t *h = NULL;
    int nh = ls > 0 ? gta2_view3d_cars_headlights(&h) : 0;
    night_memo_t *bm = nh ? night_memo("headlight") : NULL;
    vkh_tex_t *beam_tex = bm ? bm->t : NULL;
    gta2_view3d_shadow_glow_textures_vk(pool_tex, beam_tex);
    for (int i = 0; i < g_night_npool; i++) {
        const night_pool_t *p = &g_night_pool[i];
        if (p->t != pool_tex) continue;
        gta2_view3d_shadow_glow(p->at[0], p->at[1], p->at[2], 0.0f, p->half, p->half, p->rgb, p->alpha, V3D_GLOW_POOL);
    }
    if (nh && !beam_tex) return;
    for (int i = 0; i < nh; i++) {
        float a = ls * h[i].alpha * V3D_BEAM_GAIN;
        if (!(a > 0)) continue;
        if (i + 1 < nh && h[i + 1].fwd[0] == h[i].fwd[0] && h[i + 1].fwd[1] == h[i].fwd[1] &&
            hypotf(h[i + 1].pos[0] - h[i].pos[0], h[i + 1].pos[1] - h[i].pos[1]) < V3D_BEAM_PAIR) {
            float mid[3] = {
                0.5f * (h[i].pos[0] + h[i + 1].pos[0]),
                0.5f * (h[i].pos[1] + h[i + 1].pos[1]),
                0.5f * (h[i].pos[2] + h[i + 1].pos[2])
            };
            night_beam(mid, h[i].fwd, V3D_BEAM_WID, a);
            i++;
        } else {
            night_beam(h[i].pos, h[i].fwd, V3D_BEAM_WID * 0.5f, a);
        }
    }
}

void gta2_view3d_night_exit(void) {
    g_night_exit = 1, g_night_on = 0, g_night_cmd = NULL;
}

/* ========================================================================
 * RAIN (falling drops and splashes)
 * ======================================================================== */

#define RAIN_NINST (V3D_RAIN_MAX + V3D_SPLASH_MAX)
#define RAIN_NGROUP (3 * G3S_MAX_RAIN_TEX)
enum { RAIN_DROP, RAIN_SMALL, RAIN_SPLASH };

typedef struct { float c[4], ax[4], ay[4]; } rain_inst_t;
_Static_assert(sizeof(rain_inst_t) == 48, "rain_inst_t matches RI in v3d_rain.vert");

static vkh_pipe_t *g_rain_pp;
static int g_rain_gpu, g_rain_exit;
static rain_inst_t g_rain_inst[RAIN_NINST], g_rain_sorted[RAIN_NINST];
static uint8_t g_rain_group[RAIN_NINST];

static int rain_gpu_init(void) {
    if (g_rain_gpu) return g_rain_gpu > 0 ? 0 : -1;
    g_rain_gpu = -1;
    static const vkh_binding_t b[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_rain_vert, .vs_n = gta2_spv_v3d_rain_vert_size,
        .fs = gta2_spv_v3d_rain_frag, .fs_n = gta2_spv_v3d_rain_frag_size,
        .layout = { .bindings = b, .nbindings = 3, .push_bytes = 16 },
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_add_keep_alpha() },
    };
    g_rain_pp = vkh_pipe_graphics(&d);
    if (!g_rain_pp) return -1;
    g_rain_gpu = 1;
    return 0;
}

static int64_t rain_life_of(uint32_t index, uint32_t salt, double t, float life_ms, float *frac) {
    uint32_t s = g3s_rain_seed(V3D_RAIN_SEED ^ salt ^ 0x6C8E9CF5u, index, 0);
    double k = t * 1000.0 / (double)life_ms + (double)g3s_rain_rand(&s), f = floor(k);
    *frac = (float)(k - f);
    return (int64_t)f;
}

static void rain_put(int *n, int group, const float c[3], const float ax[3], const float ay[3]) {
    rain_inst_t *o = &g_rain_inst[*n];
    g_rain_group[*n] = (uint8_t)group;
    for (int i = 0; i < 3; i++) o->c[i] = c[i], o->ax[i] = ax[i], o->ay[i] = ay[i];
    o->c[3] = o->ax[3] = o->ay[3] = 0.0f;
    (*n)++;
}

void gta2_view3d_rain_draw_vk(vkh_cmd_t *cmd, const void *u, size_t ulen, const float view[16], const float eye[3],
                              const float tgt[3], const v3d_dmap_t *m, double game_t) {
    float amount = gta2_view3d_sky_weight(G3S_RAINY);
    const g3s_cache_t *c = gta2_view3d_sky_cache();
    if (!(amount > 0.0f) || !c || c->nrain < 3 || g_rain_exit || !cmd || ulen > 4096) return;
    if (g3s_covered(m, eye[0], eye[1], eye[2])) return;
    if (rain_gpu_init() != 0) return;
    if (amount > 1.0f) amount = 1.0f;
    int ndrops = (int)lrintf(amount * V3D_RAIN_DROPS), nsplash = (int)lrintf(amount * V3D_RAIN_SPLASHES);
    if (ndrops > V3D_RAIN_MAX) ndrops = V3D_RAIN_MAX;
    if (nsplash > V3D_SPLASH_MAX) nsplash = V3D_SPLASH_MAX;

    float rx = view[0], ry = view[4], rl = hypotf(rx, ry);
    if (!(rl > 1e-3f)) rx = 1.0f, ry = 0.0f, rl = 1.0f;
    rx /= rl, ry /= rl;
    float top = eye[2] + V3D_RAIN_TOP;
    int n = 0;

    for (int i = 0; i < ndrops; i++) {
        int p = (i & 1) ? RAIN_SMALL : RAIN_DROP;
        const g3s_rain_t *r = &c->rain[p];
        if (r->ntex <= 0 || !(r->life > 0.0f)) continue;
        float f;
        int64_t life = rain_life_of((uint32_t)i, 0u, game_t, r->life, &f);
        uint32_t s = g3s_rain_seed(V3D_RAIN_SEED, (uint32_t)i, life);
        float x = g3s_rain_wrap(g3s_rain_rand(&s), tgt[0], V3D_RAIN_HALF);
        float y = g3s_rain_wrap(g3s_rain_rand(&s), tgt[1], V3D_RAIN_HALF);
        int frame = (int)(g3s_rain_rand(&s) * (float)r->ntex);
        float fall = top - g3s_ground_z(m, x, y, top);
        if (!(fall > 0.5f)) continue;
        float z = top - fall * f;
        if (g3s_covered(m, x, y, z)) continue;
        float h = r->size * V3D_PED_BLOCKS_PER_UNIT * V3D_RAIN_SCALE;
        float at[3] = { x, y, z }, ax[3] = { rx * h, ry * h, 0.0f }, ay[3] = { 0.0f, 0.0f, h };
        rain_put(&n, p * G3S_MAX_RAIN_TEX + (frame < r->ntex ? frame : r->ntex - 1), at, ax, ay);
    }

    const g3s_rain_t *sp = &c->rain[RAIN_SPLASH];
    for (int j = 0; j < nsplash && sp->ntex > 0 && sp->life > 0.0f; j++) {
        float f;
        int64_t life = rain_life_of((uint32_t)j, 0x5A5A5A5Au, game_t, sp->life, &f);
        uint32_t s = g3s_rain_seed(V3D_RAIN_SEED ^ 0x5A5A5A5Au, (uint32_t)j, life);
        float x = g3s_rain_wrap(g3s_rain_rand(&s), tgt[0], V3D_RAIN_HALF);
        float y = g3s_rain_wrap(g3s_rain_rand(&s), tgt[1], V3D_RAIN_HALF);
        float g = g3s_ground_z(m, x, y, top);
        if (!(g > 0.0f)) continue;
        if (g3s_covered(m, x, y, g)) continue;
        int frame = (int)(f * (float)sp->ntex);
        float h = sp->size * V3D_PED_BLOCKS_PER_UNIT * V3D_RAIN_SCALE;
        float at[3] = { x, y, g + h }, ax[3] = { rx * h, ry * h, 0.0f }, ay[3] = { 0.0f, 0.0f, h };
        rain_put(&n, RAIN_SPLASH * G3S_MAX_RAIN_TEX + (frame < sp->ntex ? frame : sp->ntex - 1), at, ax, ay);
    }
    if (n == 0) return;

    int count[RAIN_NGROUP] = { 0 }, first[RAIN_NGROUP], fill[RAIN_NGROUP], at = 0;
    for (int i = 0; i < n; i++) count[g_rain_group[i]]++;
    for (int k = 0; k < RAIN_NGROUP; k++) first[k] = at, at += count[k];
    memcpy(fill, first, sizeof fill);
    for (int i = 0; i < n; i++) g_rain_sorted[fill[g_rain_group[i]]++] = g_rain_inst[i];

    VkSampler smp = vkh_sampler_mips(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f, 0);   /* level 0, as the Mac's */
    vkh_set_pipe(cmd, g_rain_pp);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, u, ulen) != 0) return;

    for (int k = 0; k < RAIN_NGROUP; k++) {
        if (!count[k]) continue;
        int p = k / G3S_MAX_RAIN_TEX;
        vkh_tex_t *t = gta2_view3d_sky_texture_vk(cmd, c->rain[p].tex[k % G3S_MAX_RAIN_TEX]);
        if (!t) continue;
        float grey = p == RAIN_DROP ? V3D_RAIN_DROP_GREY : p == RAIN_SMALL ? V3D_RAIN_SMALL_GREY : V3D_RAIN_SPLASH_GREY;
        float col[4] = { grey, grey, grey, 1.0f };
        if (v3d_vk_bind_ssbo(cmd, 1, &g_rain_sorted[first[k]], (size_t)count[k] * sizeof(rain_inst_t)) != 0) continue;
        vkh_set_tex(cmd, 2, t, smp);
        vkh_set_bytes(cmd, VK_SHADER_STAGE_FRAGMENT_BIT, 0, col, sizeof col);
        vkh_draw_instanced(cmd, 0, 4, (uint32_t)count[k]);
    }
}

void gta2_view3d_rain_exit(void) {
    g_rain_exit = 1, g_rain_pp = NULL, g_rain_gpu = 0;
}
