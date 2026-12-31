/*
 * gta2_view3d_sky.m - GTA2 in 3D: GTA III's sky, fog and light (see gta2_view3d_sky.h).
 *
 * The cache (gta2_sky.h) is opened at start or at the first frame the option is on, as gta2_view3d_marks.m opens the
 * markers': a missing or broken folder is said once ("...; convert again for GTA III sky") and latched, so it is not
 * read again until the option has been off. Turning the option off frees it ("[3d] sky: classic (the option)"). The
 * textures are made on the GPU at their first use; the sky's pipeline once, kept across caches. Nothing is allocated
 * a frame. No ARC.
 *
 * Not taken from re3 (CTimeCycle, CClouds), each by the spec's word:
 *   - The fog's colour. re3 fogs toward (SkyTop + 2 x SkyBot) / 3 and hides the seam with a horizon band in that
 *     colour. Here the fog is SkyBot (the uniforms' sky), so a building fading out meets the sky's own colour at the
 *     horizon (the spec's anti-goal "Faixa na linha do horizonte"), and no band is needed (ruling R5).
 *   - The flat grey 50, 50, 50 background re3 draws when the camera looks within about 26 degrees of straight down
 *     (forward z below -0.9, CClouds::RenderBackground's dark background). GTA2's camera looks 18 to 20 degrees down,
 *     and a grey background behind a SkyBot fog would itself make a band (ruling R6). Straight down shows SkyBot.
 */
#import <Metal/Metal.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "gta2_view3d.h"
#include "gta2_view3d_cars.h"                        /* gta2_view3d_g3_texture_make */
#include "gta2_view3d_shaders.metal.h"               /* k_v3d_sky_src */
#include "gta2_view3d_sky.h"

int gta_menu_gta2_sky3d(void);                       /* gta_menu.c: 1 GTA III's sky, 0 classic */
int gta_menu_gta2_sky3d_time(void);                  /* ...the hour's source: 0 GTA2's light, 1 the 3D clock, 2 the Mac's, 3 fixed */
int gta_menu_gta2_sky3d_hour(void);                  /* ...the fixed hour, and the 3D clock's start: 0..23 */
int gta_menu_gta2_sky3d_weather(void);               /* ...the weather, G3S_* */
const char *gta_menu_gta2_sky3d_dir(char *buf, size_t n);

enum { SRC_LEVEL, SRC_CLOCK3D, SRC_MAC, SRC_FIXED, SRC_ENV };
static const char *const k_src_name[5] = { "GTA2's light", "3D clock", "Mac clock", "fixed hour", "GTA2_3D_SKY" };
static const char *const k_weather_name[G3S_WEATHERS] = { "sunny", "cloudy", "rain", "fog" };
/* The textures the sky's tasks draw with (tools/gta3_xbox_sky.py's SKY_TEXTURES), said at open with the rain's and the
 * lights' own. */
static const char *const k_sky_tex[] = { "corona", "coronastar", "coronamoon", "cloud1", "cloud2", "cloud3", "cloudhilit",
                                         "cloudmasked", "headlight", "shad_exp", "lamp_shad_64", "pointlight" };
#define NSKYTEX ((int)(sizeof k_sky_tex / sizeof *k_sky_tex))

static g3s_cache_t g_c;
static int g_open;                                   /* g_c holds the cache */
static int g_failed;                                 /* it could not be opened: said; tried again once the option was off */
static int g_want_said = -1;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static id<MTLTexture> *g_tex;                        /* a cache texture each, made at first use */
static int8_t *g_tex_state;                          /* 0 not made, 1 made, -1 could not be */
static id<MTLRenderPipelineState> g_pp;
static id<MTLDepthStencilState> g_ds;
static int g_gpu;                                    /* 1 made, -1 could not be (said) */

/* This frame's sky (gta2_view3d_sky_update). */
static int g_on;
static float g_scene = 1.0f, g_a = 1.0f, g_hour = 12.0f, g_mix = 1.0f;
static int g_src = -1, g_from, g_to;
static int g_wx_snap = 1;                            /* the next weather is taken at once (start, sky on, level, GTA2_3D_SKY) */
static double g_wx_t;                                /* the game time the blend last stepped at */
static g3s_row_t g_row;
static float g_tone[3] = { 1.0f, 1.0f, 1.0f };       /* E (g3s_tone): 1 when classic */
static int g_bright_said;                            /* "the hour is brighter than the city" said this level */
static float g_level_a = -1.0f, g_level_hour;        /* h1's last a and hour: g3s_hour_level only when a changes */
static double g_clock_t0 = -1;                       /* the 3D clock: the game time it started at, and its start hour */
static int g_clock_start = -1;
static int g_env_read, g_env_ok, g_env_weather;      /* GTA2_3D_SKY, read once */
static float g_env_hour;
static int g_check = -1;
static double g_ck_t0;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void on_draw_thread(void) {
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
}

static int tex_index(const char *name) {
    for (uint32_t i = 0; i < g_c.tex.ntextures; i++)
        if (!strcasecmp(g_c.tex.textures[i].name, name)) return (int)i;
    return -1;
}

static void cache_close(void) {
    if (g_tex)
        for (uint32_t i = 0; i < g_c.tex.ntextures; i++) [g_tex[i] release];
    free(g_tex), g_tex = NULL;
    free(g_tex_state), g_tex_state = NULL;
    if (g_open) g3s_close(&g_c);
    g_open = 0, g_level_a = -1.0f;
}

/* Adds name to the list (once) and, when the cache lacks it, to miss. */
static void tex_note(const char *name, const char **seen, int *nseen, int cap, int *found, char *miss, size_t mn) {
    if (!name || !name[0]) return;
    for (int i = 0; i < *nseen; i++) if (!strcasecmp(seen[i], name)) return;
    if (*nseen == cap) return;
    seen[(*nseen)++] = name;
    if (tex_index(name) >= 0) { (*found)++; return; }
    size_t l = strlen(miss);
    if (l + strlen(name) + 3 < mn) snprintf(miss + l, mn - l, "%s%s", l ? ", " : "", name);
}

static void cache_open(void) {
    char dir[PATH_MAX], why[512], miss[512] = "";
    struct stat st;
    g_failed = 1;
    if (!gta_menu_gta2_sky3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] sky: no folder (no ini path to find gta3-sky beside); the classic sky; convert again for GTA III sky\n");
        return;
    }
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "[3d] sky: no folder %s (python3 tools/gta3_xbox_sky.py convert <iso> %s); the classic sky; convert again for "
                        "GTA III sky\n", dir, dir);
        return;
    }
    why[0] = 0;
    if (g3s_open(&g_c, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] sky: %s: %s; the classic sky; convert again for GTA III sky\n", dir, why);
        return;
    }
    uint32_t n = g_c.tex.ntextures;
    g_tex = calloc(n ? n : 1, sizeof *g_tex);
    g_tex_state = calloc(n ? n : 1, sizeof *g_tex_state);
    if (!g_tex || !g_tex_state) {
        free(g_tex), g_tex = NULL;
        free(g_tex_state), g_tex_state = NULL;
        g3s_close(&g_c);
        fprintf(stderr, "[3d] sky: no memory for %u textures' places; the classic sky\n", n);
        return;
    }
    g_open = 1, g_failed = 0, g_level_a = -1.0f;
    const char *seen[64];
    int nseen = 0, found = 0;
    for (int i = 0; i < NSKYTEX; i++) tex_note(k_sky_tex[i], seen, &nseen, 64, &found, miss, sizeof miss);
    for (int r = 0; r < g_c.nrain; r++)
        for (int t = 0; t < g_c.rain[r].ntex; t++) tex_note(g_c.rain[r].tex[t], seen, &nseen, 64, &found, miss, sizeof miss);
    for (uint32_t i = 0; i < g_c.nlights; i++) {
        tex_note(g_c.lights[i].corona, seen, &nseen, 64, &found, miss, sizeof miss);
        tex_note(g_c.lights[i].shadow, seen, &nseen, 64, &found, miss, sizeof miss);
    }
    fprintf(stderr, "[3d] sky: GTA III sky from %s (disc %.12s...): %d hours, %d weathers (%s, %s, %s, %s), %u lights of %u models, "
                    "%d rain particles; textures %d of %d found, missing: %s\n", dir, g_c.sha256, G3S_HOURS, G3S_WEATHERS,
            k_weather_name[0], k_weather_name[1], k_weather_name[2], k_weather_name[3], g_c.nlights, g_c.nmodels, g_c.nrain, found,
            nseen, miss[0] ? miss : "none");
}

void gta2_view3d_sky_start(void) {
    if (!g_gta2_3d_want) return;                     /* read at the first 3D frame, if F9 turns the view on */
    if (gta_menu_gta2_sky3d()) cache_open();
    else fprintf(stderr, "[3d] sky: classic (the option: [game] sky3d=classic)\n");
    g_want_said = gta_menu_gta2_sky3d();
}

static void env_read(void) {
    if (g_env_read) return;
    g_env_read = 1;
    const char *e = getenv("GTA2_3D_SKY");
    if (!e) return;
    if (g3s_parse_env(e, &g_env_hour, &g_env_weather) != 0) {
        fprintf(stderr, "[3d] sky: GTA2_3D_SKY=%s is not <hour 0..24>,<sunny|cloudy|rain|fog>; the menu's hour and weather\n", e);
        return;
    }
    g_env_ok = 1;
    fprintf(stderr, "[3d] sky: GTA2_3D_SKY: hour %.2f, %s, over the menu's\n", (double)g_env_hour, k_weather_name[g_env_weather]);
}

static int clamp_idx(int v, int n) { return v < 0 ? 0 : v >= n ? n - 1 : v; }

/* GTA2_3D_CHECK=sky: a line every 5 s. */
static void check_report(void) {
    if (g_check < 0) g_check = gta2_view3d_check_word("sky");
    if (!g_check) return;
    double t = now_s();
    if (g_ck_t0 && t - g_ck_t0 < 5.0) return;
    g_ck_t0 = t;
    if (!g_on) {
        fprintf(stderr, "[3d] sky: check: scene %.3f a %.3f: classic (%s)\n", (double)g_scene, (double)g_a,
                !gta_menu_gta2_sky3d() ? "the option" : "no cache");
        return;
    }
    int hm = (int)(g_hour * 60.0f + 0.5f) % (24 * 60);
    fprintf(stderr, "[3d] sky: check: scene %.3f a %.3f hour %02d:%02d (%s) weather %s to %s mix %.2f E %.2f %.2f %.2f\n",
            (double)g_scene, (double)g_a, hm / 60, hm % 60, k_src_name[g_src], k_weather_name[g_from], k_weather_name[g_to],
            (double)g_mix, (double)g_tone[0], (double)g_tone[1], (double)g_tone[2]);
}

int gta2_view3d_sky_update(double game_t, float scene) {
    g_scene = scene, g_a = g3s_game_light(scene), g_on = 0;
    g3s_tone(NULL, NULL, g_a, 0, g_tone);            /* classic: tone 1, today's picture */
    if (g_exit) return 0;
    on_draw_thread();
    int want = gta_menu_gta2_sky3d();
    if (want != g_want_said) {
        fprintf(stderr, "[3d] sky: %s (the option)\n", want ? "GTA III" : "classic");
        g_want_said = want;
    }
    if (!want) {
        if (g_open) cache_close(), fprintf(stderr, "[3d] sky: the GTA III sky freed\n");
        g_failed = 0;                                /* turned on again later: tried again */
        g_clock_start = -1;                          /* ...and the 3D clock starts again */
        g_wx_snap = 1;                               /* ...and the weather is taken at once */
        check_report();
        return 0;
    }
    if (!g_open && !g_failed) cache_open();
    if (!g_open) { g_wx_snap = 1; check_report(); return 0; }
    env_read();
    int src = g_env_ok ? SRC_ENV : clamp_idx(gta_menu_gta2_sky3d_time(), 4);
    int start = clamp_idx(gta_menu_gta2_sky3d_hour(), G3S_HOURS);
    switch (src) {
    case SRC_ENV: g_hour = g_env_hour; break;
    case SRC_LEVEL:                                  /* h1: the same sunny brightness as the game's light */
        if (g_a != g_level_a) g_level_a = g_a, g_level_hour = g3s_hour_level(&g_c, g_a);
        g_hour = g_level_hour;
        break;
    case SRC_CLOCK3D:                                /* h2: from "3D sky hour", one game minute a game second */
        if (g_src != SRC_CLOCK3D || g_clock_start != start || g_clock_t0 < 0 || game_t < g_clock_t0)
            g_clock_t0 = game_t, g_clock_start = start;
        g_hour = g3s_hour_run((float)start, game_t - g_clock_t0);
        break;
    case SRC_MAC: {                                  /* h3 */
        time_t now = time(NULL);
        struct tm lt;
        g_hour = localtime_r(&now, &lt) ? g3s_hour_mac(&lt) : 12.0f;
        break;
    }
    default: g_hour = (float)start; break;           /* h4 */
    }
    g_src = src;
    /* The weather: GTA2_3D_SKY's, and the menu's at start, at the sky's turning on and at a new level, at once (captures
     * must not wait); a change of the menu's while the sky is on blends over V3D_WEATHER_BLEND_S game seconds, one
     * made mid-blend going on from the heavier of the two (g3s_weather_change). */
    int wx = g_env_ok ? g_env_weather : clamp_idx(gta_menu_gta2_sky3d_weather(), G3S_WEATHERS);
    if (g_env_ok || g_wx_snap) {
        g_from = g_to = wx, g_mix = 1.0f, g_wx_snap = 0;
    } else {
        if (wx != g_to) {
            g3s_weather_change(&g_from, &g_to, &g_mix, wx);
            fprintf(stderr, "[3d] sky: the weather turns from %s to %s over %.0f game seconds\n", k_weather_name[g_from],
                    k_weather_name[g_to], (double)V3D_WEATHER_BLEND_S);
        }
        g_mix = g3s_weather_step(g_mix, (float)(game_t - g_wx_t));
        if (g_mix >= 1.0f) g_from = g_to;            /* the blend is done: one weather again */
    }
    g_wx_t = game_t;
    g3s_mix(&g_c, g_hour, g_from, g_to, g_mix, &g_row);
    /* E: only what the hour takes beyond the game's light; never brighter (the hour brighter than the city said once a level) */
    if (g3s_tone(&g_c, &g_row, g_a, src == SRC_LEVEL, g_tone) && !g_bright_said) {
        int hm = (int)(g_hour * 60.0f + 0.5f) % (24 * 60);
        g_bright_said = 1;
        fprintf(stderr, "[3d] sky: the hour %02d:%02d (%s) is brighter than the city (the game's light a %.2f): E %.2f %.2f %.2f, "
                        "the city keeps the game's light where the hour would lighten it\n", hm / 60, hm % 60,
                k_src_name[src], (double)g_a, (double)g_tone[0], (double)g_tone[1], (double)g_tone[2]);
    }
    g_on = 1;
    check_report();
    return 1;
}

float gta2_view3d_sky_light(void) { return g_a; }
void gta2_view3d_sky_new_level(void) { g_bright_said = 0, g_wx_snap = 1; }
const g3s_row_t *gta2_view3d_sky_row(void) { return g_on ? &g_row : NULL; }
float gta2_view3d_sky_hour(void) { return g_hour; }
const g3s_cache_t *gta2_view3d_sky_cache(void) { return g_open && !g_exit ? &g_c : NULL; }
float gta2_view3d_sky_weight(int weather) { return g_on ? g3s_weight(g_from, g_to, g_mix, weather) : 0.0f; }

int gta2_view3d_sky_uniforms(float sky[4], float tone[4], float fog3[4]) {
    tone[0] = g_tone[0], tone[1] = g_tone[1], tone[2] = g_tone[2], tone[3] = 1.0f;   /* E; 1 when classic */
    if (!g_on) {
        fog3[0] = fog3[1] = fog3[2] = fog3[3] = 0.0f;
        return 0;
    }
    for (int i = 0; i < 3; i++) sky[i] = g_row.c[G3S_SKY_BOT + i] / 255.0f;
    sky[3] = 1.0f;
    float f[2];
    g3s_fog_blocks(&g_row, f);
    fog3[0] = f[0], fog3[1] = f[1], fog3[2] = 1.0f, fog3[3] = 0.0f;
    return 1;
}

static void skyobj_free(void);
static void gpu_free(void) {
    skyobj_free();
    [g_pp release], g_pp = nil;
    [g_ds release], g_ds = nil;
}

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_sky_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] sky: the shaders did not compile: %s; the sky is SkyBot alone\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_sky_vs"], f = [lib newFunctionWithName:@"v3d_sky_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;   /* the city's pass (gta2_view3d.m's city_pass) */
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        g_pp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_pp) fprintf(stderr, "[3d] sky: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
        [d release], [v release], [f release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionAlways, dd.depthWriteEnabled = NO;
        g_ds = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
    }
    if (!g_pp || !g_ds) {
        fprintf(stderr, "[3d] sky: the gradient's GPU objects could not be made; the sky is SkyBot alone\n");
        gpu_free();
        return -1;
    }
    g_gpu = 1;
    return 0;
}

/* ---- the sun, moon, clouds and stars (sky Task 9), drawn after the gradient ----
 * Every number here is by eye except where a line says re3's (Clouds.cpp, CClouds::Render), and has its reason beside it
 * or in gta2_sky.h. Drawn only with the GTA III sky on (K13: classic draws nothing here). */
typedef struct { float pos[4], cb[4], ct[4], sz[4]; } skyobj_t;     /* the shader's SKI */
#define SKYOBJ_MAX 16                                /* one group's instances: the clouds' 12, the stars' 12 */

static id<MTLRenderPipelineState> g_so_add, g_so_alpha;
static id<MTLSamplerState> g_so_smp;
static int g_so_gpu;                                 /* 1 made, -1 could not be (said) */

static void skyobj_free(void) {
    [g_so_add release], g_so_add = nil;
    [g_so_alpha release], g_so_alpha = nil;
    [g_so_smp release], g_so_smp = nil;
}

static int skyobj_init(id<MTLDevice> dev) {
    if (g_so_gpu) return g_so_gpu > 0 ? 0 : -1;
    g_so_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_skyobj_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] sky: the sun, moon, clouds and stars did not compile: %s; none of them\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_skyobj_vs"];
        id<MTLFunction> fa = [lib newFunctionWithName:@"v3d_skyobj_add_fs"], fb = [lib newFunctionWithName:@"v3d_skyobj_alpha_fs"];
        for (int k = 0; k < 2; k++) {
            MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = v, d.fragmentFunction = k ? fb : fa;
            d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
            d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceRGBBlendFactor = k ? MTLBlendFactorSourceAlpha : MTLBlendFactorOne;
            d.colorAttachments[0].destinationRGBBlendFactor = k ? MTLBlendFactorOneMinusSourceAlpha : MTLBlendFactorOne;
            d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
            d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;      /* the target's alpha is left alone */
            id<MTLRenderPipelineState> pp = v && (k ? fb : fa) ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
            if (!pp) fprintf(stderr, "[3d] sky: sun/moon/clouds/stars pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
            if (k) g_so_alpha = pp; else g_so_add = pp;
            [d release];
        }
        [v release], [fa release], [fb release], [lib release];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        g_so_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
    }
    if (!g_so_add || !g_so_alpha || !g_so_smp) {
        fprintf(stderr, "[3d] sky: the sun, moon, clouds and stars' GPU objects could not be made; none of them\n");
        skyobj_free();
        return -1;
    }
    g_so_gpu = 1;
    return 0;
}

/* Adds one quad: centre c, half sides hx and hy (blocks), bottom edge colour cb, top edge colour ct (rgba). */
static void so_add(skyobj_t *list, int *n, const float c[3], float hx, float hy, const float cb[4], const float ct[4]) {
    if (*n >= SKYOBJ_MAX) return;
    skyobj_t *o = &list[(*n)++];
    o->pos[0] = c[0], o->pos[1] = c[1], o->pos[2] = c[2], o->pos[3] = 0;
    memcpy(o->cb, cb, sizeof o->cb), memcpy(o->ct, ct, sizeof o->ct);
    o->sz[0] = hx, o->sz[1] = hy, o->sz[2] = o->sz[3] = 0;
}

/* One draw: the list's quads in the texture `name`, blended as GTA III blends that texture (g3s_sky_blend); nothing if
 * the cache lacks it, it could not be made, or it is not a sky sprite. */
static void so_draw(id<MTLRenderCommandEncoder> e, const char *name, const skyobj_t *list, int n) {
    int blend = g3s_sky_blend(name);
    if (n <= 0 || blend == G3S_BLEND_NONE) return;
    id<MTLTexture> t = gta2_view3d_sky_texture(e.device, name);
    if (!t) return;
    [e setRenderPipelineState:blend == G3S_BLEND_ALPHA ? g_so_alpha : g_so_add];
    [e setVertexBytes:list length:(NSUInteger)n * sizeof *list atIndex:0];
    [e setFragmentTexture:t atIndex:0];
    [e setFragmentSamplerState:g_so_smp atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)n];
}

static void so_at(const float eye[3], const float d[3], float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = eye[i] + d[i] * V3D_SKY_DIST;
}

/* The point of the sky at elevation el (degrees) and azimuth az (degrees, from +x toward +y). */
static void so_dir_az_el(float az, float el, float d[3]) {
    float a = az * (float)M_PI / 180.0f, e = el * (float)M_PI / 180.0f;
    d[0] = cosf(e) * cosf(a), d[1] = cosf(e) * sinf(a), d[2] = sinf(e);
}

/* The "R" of re3's stars, laid out by eye (re3's table is not copied), 11 points on a grid of 0.05 tangent units: the
 * stem of 5, the bowl of 4, the leg of 2. x grows to the camera's right, y up. */
static const float k_star_r[11][2] = {
    { 0, 0 }, { 0, 1 }, { 0, 2 }, { 0, 3 }, { 0, 4 },
    { 1, 4 }, { 1.8f, 3.4f }, { 1.8f, 2.6f }, { 1, 2 },
    { 1.4f, 1 }, { 2, 0 } };
#define STAR_STEP 0.05f          /* a grid unit as a tangent: 3 degrees, so the R is 6 by 12 degrees, small and legible */
#define STAR_U0 (-0.22f)         /* the R's left edge, to the camera's left of the middle (the big star takes the right) */
#define STAR_V0 0.10f            /* its foot over the horizon: 6 degrees; the top is at 17, in the band the camera sees */
#define STAR_HALF 1.5f           /* a star's half side in blocks: 1.1 degrees at V3D_SKY_DIST */
#define STAR_BIG_U 0.22f         /* the big star: right of the R, mid height */
#define STAR_BIG_V 0.26f
#define STAR_BIG_HALF 4.0f       /* its half side, a bit under 3 times a star's */

/* Camera-fixed star positions: the camera's heading on the ground (forward, else the view's up when looking down) and
 * its right, not its pitch, so the R stays over the horizon ahead while the city turns under it. 0 when there is no heading. */
static int so_heading(const float view[16], float hf[3], float hr[3]) {
    float f[2] = { view[2], view[6] }, u[2] = { view[1], view[5] }, r[2] = { view[0], view[4] };
    float lf = hypotf(f[0], f[1]), lr = hypotf(r[0], r[1]);
    if (lf < 0.05f) lf = hypotf(u[0], u[1]), f[0] = u[0], f[1] = u[1];     /* looking straight down: up is ahead */
    if (lf < 0.05f || lr < 0.05f || isnan(lf) || isnan(lr)) return 0;
    hf[0] = f[0] / lf, hf[1] = f[1] / lf, hf[2] = 0;
    hr[0] = r[0] / lr, hr[1] = r[1] / lr, hr[2] = 0;
    return 1;
}

static void so_star_dir(const float hf[3], const float hr[3], float u, float v, float d[3]) {
    float x = hf[0] + hr[0] * u, y = hf[1] + hr[1] * u, z = v, l = sqrtf(x * x + y * y + z * z);
    d[0] = x / l, d[1] = y / l, d[2] = z / l;
}

/* Called from gta2_view3d_sky_draw after the gradient. */
static void skyobj_draw(id<MTLRenderCommandEncoder> e, const float vp[16], const float view[16], const float eye[3]) {
    if (skyobj_init(e.device) != 0) return;
    float cam[8] = { view[0], view[4], view[8], 0, view[1], view[5], view[9], 0 };   /* the view's x (right) and y (up) rows */
    float foggy = gta2_view3d_sky_weight(G3S_FOGGY);
    float cover = gta2_view3d_sky_weight(G3S_CLOUDY) + gta2_view3d_sky_weight(G3S_RAINY);
    float moon, stars, vis = 1.0f - fmaxf(foggy, cover);
    vis = vis < 0.0f ? 0.0f : vis > 1.0f ? 1.0f : vis;
    g3s_night_sky(g_hour, foggy, cover, &moon, &stars);
    skyobj_t list[SKYOBJ_MAX];
    int n;
    float c[3], d[3];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:cam length:sizeof cam atIndex:1];
    [e setVertexBytes:vp length:16 * sizeof *vp atIndex:2];

    /* The low clouds: a ring of V3D_CLOUDS quads, 30 degrees apart, cloud1-3 in turn, each at its own elevation of 4 to
     * 10 degrees (a fixed shuffle, so neighbours differ), long and low (V3D_CLOUD_HALF_W by V3D_CLOUD_HALF_H, re3's
     * size). As re3 draws them: added (cloud1-3 are black where there is no cloud, and have no alpha), in LowClouds
     * times the clear sky's share (g3s_low_clouds). So a cloud can only lighten the sky, by its texture's shape. */
    {
        float lo[3], k0[4];
        g3s_low_clouds(&g_row, foggy, cover, lo);
        k0[0] = lo[0], k0[1] = lo[1], k0[2] = lo[2], k0[3] = 1.0f;
        if (k0[0] > 0.0f || k0[1] > 0.0f || k0[2] > 0.0f)
            for (int k = 0; k < 3; k++) {
                static const char *const tn[3] = { "cloud1", "cloud2", "cloud3" };
                n = 0;
                for (int i = k; i < V3D_CLOUDS; i += 3) {
                    so_dir_az_el((float)i * (360.0f / V3D_CLOUDS), 4.0f + 6.0f * (float)((i * 7) % V3D_CLOUDS) / (V3D_CLOUDS - 1), d);
                    so_at(eye, d, c);
                    so_add(list, &n, c, V3D_CLOUD_HALF_W, V3D_CLOUD_HALF_H, k0, k0);
                }
                so_draw(e, tn[k], list, n);
            }
    }

    /* The sun, above the horizon only: the core (SunCore, SunSz x V3D_SUN_SCALE) and the wide corona (SunCorona), both
     * the "corona" texture, additive, faded by the same cover as the night's sky (a cloudy or foggy day hides it). */
    g3s_sun_dir(g_hour, d);
    if (d[2] > 0.0f && vis > 0.0f) {
        float sz = g_row.c[G3S_SUN_SZ] * V3D_SUN_SCALE, k0[4], k1[4];
        for (int i = 0; i < 3; i++)
            k0[i] = g_row.c[G3S_SUN_CORE + i] / 255.0f * vis, k1[i] = g_row.c[G3S_SUN_CORONA + i] / 255.0f * vis;
        k0[3] = k1[3] = 1.0f;
        n = 0;
        so_at(eye, d, c);
        so_add(list, &n, c, sz * V3D_SUN_CORONA_X, sz * V3D_SUN_CORONA_X, k1, k1);
        so_add(list, &n, c, sz, sz, k0, k0);
        so_draw(e, "corona", list, n);
    }

    /* The moon: "coronamoon", brightness `moon`, at the sun's azimuth turned half a circle (0.8, 0.6) and V3D_MOON_ELEV. */
    if (moon > 0.0f) {
        float k0[4] = { moon, moon, moon, 1 };
        float el = V3D_MOON_ELEV * (float)M_PI / 180.0f;
        d[0] = 0.8f * cosf(el), d[1] = 0.6f * cosf(el), d[2] = sinf(el);
        n = 0;
        so_at(eye, d, c);
        so_add(list, &n, c, V3D_MOON_SIZE, V3D_MOON_SIZE, k0, k0);
        so_draw(e, "coronamoon", list, n);
    }

    /* The stars: 11 "coronastar" sprites in an R and one big star that twinkles, fixed to the camera's heading,
     * additive, brightness `stars` (re3 confirmed by Task 1). The twinkle is two slow sines, 0.6 to 1.0 of the
     * brightness, on the host's clock: it is a look, not a game state. */
    float hf[3], hr[3];
    if (stars > 0.0f && so_heading(view, hf, hr)) {
        float w = 0.85f * stars, k0[4] = { w, w, w, 1 };
        n = 0;
        for (int i = 0; i < 11; i++) {
            so_star_dir(hf, hr, STAR_U0 + k_star_r[i][0] * STAR_STEP, STAR_V0 + k_star_r[i][1] * STAR_STEP, d);
            so_at(eye, d, c);
            so_add(list, &n, c, STAR_HALF, STAR_HALF, k0, k0);
        }
        double t = now_s();
        float tw = 0.8f + 0.2f * sinf((float)(t * 3.1)) * sinf((float)(t * 1.3 + 1.0));
        float kb = 0.85f * stars * tw, k1[4] = { kb, kb, kb, 1 };
        so_star_dir(hf, hr, STAR_BIG_U, STAR_BIG_V, d);
        so_at(eye, d, c);
        so_add(list, &n, c, STAR_BIG_HALF, STAR_BIG_HALF, k1, k1);
        so_draw(e, "coronastar", list, n);
    }
}

void gta2_view3d_sky_draw(id<MTLRenderCommandEncoder> e, const float vp[16], const float view[16], const float eye[3]) {
    if (!g_on || g_exit || !e || gpu_init(e.device) != 0) return;
    /* The view is column-major: its z row, the camera's forward, is 2, 6, 10. */
    float fwd[3] = { view[2], view[6], view[10] };
    struct { float bot[4], top[4], band[4]; } k;
    for (int i = 0; i < 3; i++) k.bot[i] = g_row.c[G3S_SKY_BOT + i] / 255.0f, k.top[i] = g_row.c[G3S_SKY_TOP + i] / 255.0f;
    k.bot[3] = k.top[3] = 1.0f;
    k.band[0] = v3d_sky_horizon_ndc(vp, eye, fwd), k.band[1] = V3D_SKY_BAND, k.band[2] = k.band[3] = 0.0f;
    [e setRenderPipelineState:g_pp];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setFragmentBytes:&k length:sizeof k atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    skyobj_draw(e, vp, view, eye);                   /* then the clouds, sun, moon and stars (K13: only here, never classic) */
}

id<MTLTexture> gta2_view3d_sky_texture(id<MTLDevice> dev, const char *name) {
    if (g_exit || !g_open || !dev || !name) return nil;
    int i = tex_index(name);
    if (i < 0) return nil;
    if (g_tex_state[i]) return g_tex_state[i] > 0 ? g_tex[i] : nil;
    g_tex_state[i] = -1;                             /* tried once; gta2_view3d_g3_texture_make says why */
    id<MTLTexture> x = gta2_view3d_g3_texture_make(dev, &g_c.tex.textures[i], "sky");
    if (!x) return nil;
    g_tex[i] = x, g_tex_state[i] = 1;
    return x;
}

void gta2_view3d_sky_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        cache_close();
        gpu_free();
    } else if (g_open || g_gpu > 0) {
        fprintf(stderr, "[3d] sky: the process leaves from %s; the sky is left to its end\n",
                g_draw_thread_set ? "another thread" : "before any 3D frame");
    }
}
