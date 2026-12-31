/* gta_menu.c -- F10, the settings menu, for the native macOS host.
 *
 * Modeled on redalert2-recomp's src/linux/menu.c (the same win32hle popup,
 * hle_screen_menu): drawn over the picture, the game's input paused while it
 * is open. Scaling and fullscreen take effect at once and are remembered in
 * gta-macos.ini beside the program; the in-game resolution and the view are
 * the remaster's (src/remaster/hires.c) and are read as the next game
 * starts, as Options would.
 *
 * On a Mac keyboard the F keys are media keys unless fn is held: F10 is the
 * menu, and so is Cmd+M.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <limits.h>
#include <math.h>
#include <SDL2/SDL.h>

#include "win32hle.h"
#include "gta_mixer.h"
#include "../remaster/remaster.h"      /* g_rm */

enum { ID_SCALE = 100, ID_FULL = 200, ID_RES = 300, ID_VIEW = 400, ID_SOUND = 500, ID_WIDE = 600, ID_FPS = 700, ID_PIC = 800, ID_AA = 900, ID_HUDF = 940, ID_HUDT = 945, ID_SCL = 950, ID_GVIEW = 960, ID_3D = 975, ID_CARS3D = 977, ID_FX3D = 965, ID_PEDS3D = 967, ID_PROPS3D = 930, ID_MARKS3D = 932, ID_RADAR = 934, ID_WATER3D = 936, ID_SKY3D = 610, ID_SKY3D_TIME = 612, ID_SKY3D_WEATHER = 616, ID_SKY3D_HOUR = 620, ID_CONTROLS3D = 938, ID_DIST3D = 650, ID_WALK2D = 942, ID_GPU = 970, ID_FILT = 980, ID_BLOOM = 985, ID_HUD = 990, ID_GAMMA = 995, ID_SCALE_BASE = 1000 };

static const char *const k_scale[] = { "sharp", "smooth", "crt", "nearest", "integer" };
static const char *const k_scale_label[] = { "Sharp (default)", "Smooth", "CRT", "Nearest", "Whole pixels" };

/* The remaster's resolutions (hires.c k_modes), as Options lists them. */
static const struct { int w, h; } k_res[] = {
    { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1600, 1200 },
    { 1280, 720 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 },
    { 2560, 1080 }, { 2560, 1440 }, { 3440, 1440 }, { 3840, 2160 },
    { 3840, 1080 }, { 5120, 1440 }, { 5120, 2880 },
};
#define NRES ((int)(sizeof k_res / sizeof *k_res))

static int k_views[] = { 100, 90, 75, 60, 45 };

static char g_ini[PATH_MAX];
static int g_muted;
static int g_wide;                      /* GTA2: Hor+ widescreen, for the next start */
static int g_gta2;                     /* GTA2's menu: its own ini, no remaster view */
int g_gta2_3d_want;                    /* GTA2 in 3D: 0 off, 1 on (--3d / ini / menu / F9); the menu owns it, as it does the other GTA2 options, so GTA1 links without gta2_view3d.m and never reads it */
void gta_menu_save(void);
static void save_all(void);
void gta_menu_gta2_toggle_3d(void) {     /* F9, from the menu or a key script */
    g_gta2_3d_want = !g_gta2_3d_want;
    fprintf(stderr, "[3d] %s\n", g_gta2_3d_want ? "on" : "off");
    gta_menu_save();
}
int gta_menu_gta2_widescreen(void) { return g_gta2 && g_wide; }
static int g_fps = 30;                  /* GTA2: frames a second, for the next start */
static const int k_fps[3] = { 30, 60, 120 };
int gta_menu_gta2_fps(void) { return g_gta2 ? g_fps : 30; }
int gta_menu_fps(void) { return g_fps; }                     /* GTA1: at once (gta1_fps.c) */
void gta_menu_set_fps(int f) { if (f == 30 || f == 60 || f == 120) g_fps = f; }
static int g_pic;                       /* picture preset, at once (GTA1: gta1_present.m) */
static const char *const k_pic[3] = { "Classic", "Enhanced", "Remastered" };
int gta_menu_gta2_picture(void) { return g_gta2 ? g_pic : 0; }
int gta_menu_picture(void) { return g_pic; }
void gta_menu_gta2_set_picture(int p) { if (p >= 0 && p < 3) g_pic = p; }
static int g_aa;                        /* anti-aliasing, at once: 0 off, 1 FXAA, 2 SMAA (on the world alone) */
static const char *const k_aa[] = { "off", "fxaa", "smaa" };
static const char *const k_aa_label[] = { "Off", "FXAA", "SMAA 1x" };
static hle_menu_item_t g_aam[3];
int gta_menu_gta2_aa(void) { return g_gta2 ? g_aa : 0; }
int gta_menu_aa(void) { return g_aa; }
void gta_menu_gta2_set_aa(int mode) { if (mode >= 0 && mode < 3) g_aa = mode; }

static hle_menu_item_t g_sclm[3];
static int g_scl;                       /* the frame resampled to the shown size (both games' presenters) */
static const char *const k_scl[] = { "off", "lanczos", "metalfx" };
static const char *const k_scl_label[] = { "Off (the scaling above)", "Lanczos", "MetalFX (when enlarging)" };
int gta_menu_gta2_scaler(void) { return g_gta2 ? g_scl : 0; }
int gta_menu_scaler(void) { return g_scl; }
void gta_menu_gta2_set_scaler(int m) { if (m >= 0 && m < 3) g_scl = m; }
/* GTA1: the city drawn by the GPU in place of the game's fills (gta1_gpu.m), at once. */
static int g_gpu_city;
static hle_menu_item_t g_gpum[2];
int gta_menu_gpu_city(void) { return g_gpu_city; }
void gta_menu_set_gpu_city(int on) { g_gpu_city = on != 0; }
/* GTA1: its textures smoothed when the GPU draws the city, at once. */
static int g_filt;
static hle_menu_item_t g_filtm[2];
int gta_menu_filter(void) { return g_filt; }
void gta_menu_set_filter(int on) { g_filt = on != 0; }
/* GTA1: bloom on the city (gta1_present.m), at once: the picture's (-1;
 * Remastered's 0.5, none in the others), or a strength of 0..2. */
static const float k_bloom[] = { -1, 0, 0.25f, 0.5f, 1.0f };
static const char *const k_bloom_key[] = { "picture", "off", "soft", "medium", "strong" };
static const char *const k_bloom_label[] = { "The picture's (on in Remastered)", "Off", "Soft", "Medium", "Strong" };
#define NBLOOM ((int)(sizeof k_bloom / sizeof *k_bloom))
static float g_bloom = -1;
static hle_menu_item_t g_bloomm[NBLOOM];
float gta_menu_bloom(void) { return g_bloom; }
void gta_menu_set_bloom(float s) { g_bloom = s < 0 ? -1 : s > 2 ? 2 : s; }
/* GTA1: the HUD enlarged (gta1_present.m), at once: 1 as drawn, 0 its 640x480 size, 2..4. */
static const int k_hud[] = { 1, 0, 2, 3, 4 };
static const char *const k_hud_key[] = { "original", "auto", "2", "3", "4" };
static const char *const k_hud_label[] = { "Original (one pixel per pixel)", "As at 640x480", "2x", "3x", "4x" };
#define NHUD ((int)(sizeof k_hud / sizeof *k_hud))
static int g_hud = 1;
static hle_menu_item_t g_hudm[NHUD];
int gta_menu_hud(void) { return g_hud; }
void gta_menu_set_hud(int s) { if (s >= 0 && s <= 4) g_hud = s; }
/* GTA1: the HUD enlarged by whole pixels (0) or Scale2x / Scale3x (1), at once. */
static int g_hudf;
static hle_menu_item_t g_hudfm[2];
int gta_menu_hud_smooth(void) { return g_hudf; }
void gta_menu_set_hud_smooth(int on) { g_hudf = on != 0; }
/* GTA1: the HUD's letters as the game drew them (0) or drawn anew in HD (1), at once. */
static int g_hudt;
static hle_menu_item_t g_hudtm[2];
int gta_menu_hud_text(void) { return g_hudt; }
void gta_menu_set_hud_text(int on) { g_hudt = on != 0; }
/* GTA1: the picture's gamma (gta1_present.m), at once; it has none of its own. */
static const float k_gamma[] = { 1.0f, 1.2f, 1.4f, 1.6f, 0.8f };
static const char *const k_gamma_label[] = { "1.0 (original)", "1.2 (brighter)", "1.4", "1.6", "0.8 (darker)" };
#define NGAMMA ((int)(sizeof k_gamma / sizeof *k_gamma))
static float g_gamma = 1;
static hle_menu_item_t g_gammam[NGAMMA];
float gta_menu_gamma(void) { return g_gamma; }
void gta_menu_set_gamma(float g) { if (g >= 0.5f && g <= 3.0f) g_gamma = g; }
/* GTA2: the camera further back (gta2_widescreen.c's --view), at once. */
static const int k_gview[] = { 100, 115, 130, 150 };
static int g_gview = 100;
static hle_menu_item_t g_gviewm[4];
static hle_menu_item_t g_3dm[2];
/* GTA2 in 3D: the cars drawn with the user's GTA III models (gta2_view3d_cars.m) or as boxes, at once;
 * the models' folder (the converter's output), gta3-cars/ beside the ini unless the ini says. */
static int g_cars3d = 1;
static char g_cars3d_dir[PATH_MAX];
static hle_menu_item_t g_cars3dm[2];
/* GTA2 in 3D: smoke, fire and explosions drawn with GTA III's particle textures (gta2_view3d_fx.m) or
 * as the game's sprites, at once; the textures come from the same converted folder as the cars. */
static int g_fx3d = 1;
static hle_menu_item_t g_fx3dm[2];
/* GTA2 in 3D: the people drawn with the user's GTA III ped models and animations (gta2_view3d_peds.m) or as the
 * game's sprites, at once; the models' folder (the peds converter's output), gta3-peds/ beside the ini unless the ini says. */
static int g_peds3d = 1;
static char g_peds3d_dir[PATH_MAX];
static hle_menu_item_t g_peds3dm[2];
/* GTA2 in 3D: the street props (the lamps, the trees, the loose objects) drawn with the user's GTA III models
 * (gta2_view3d_props.m) or as the map's tiles and GTA2's cards; the change makes the map's meshes again. The models' folder (the props converter's output), gta3-props/ beside
 * the ini unless the ini says. */
static int g_props3d = 1;
static char g_props3d_dir[PATH_MAX];
static hle_menu_item_t g_props3dm[2];
/* GTA2 in 3D: the mission arrows drawn with GTA III's arrow model (gta2_view3d_marks.m) or as the simple home-made
 * arrow, at once. The markers' folder (the marks converter's output), gta3-marks/ beside the ini unless the ini says. */
static int g_marks3d = 1;
static char g_marks3d_dir[PATH_MAX];
static hle_menu_item_t g_marks3dm[2];
/* GTA2 in 3D: GTA III's radar in the bottom-left corner, its map GTA2's city from above (gta2_view3d.m), or none. */
static int g_radar = 1;
static hle_menu_item_t g_radarm[2];
/* GTA2 in 3D: the water drawn with GTA III's water_old (gta2_view3d_water.m) or as the map's animated tile, at once (no
 * mesh is made again); the texture comes from the same converted folder as the cars. */
static int g_water3d = 1;
static hle_menu_item_t g_water3dm[2];
/* GTA2 in 3D: GTA III's sky, fog and light from the user's own disc (gta2_view3d_sky.m), or the classic sky, at once.
 * The hour's source (GTA2's light, the 3D clock, the Mac's clock or a fixed hour), the fixed hour (also where the 3D
 * clock starts) and the weather, in G3S_* order (gta2_sky.h). The cache's folder (the sky converter's output),
 * gta3-sky/ beside the ini unless the ini says. */
static int g_sky3d = 1, g_sky3d_time, g_sky3d_hour = 12, g_sky3d_weather;
static char g_sky3d_dir[PATH_MAX];
static const char *const k_sky_time[4] = { "level", "clock3d", "mac", "fixed" };
static const char *const k_sky_time_label[4] = { "GTA2's light", "3D clock", "Mac clock", "Fixed hour" };
static const char *const k_sky_weather[4] = { "sunny", "cloudy", "rain", "fog" };
static const char *const k_sky_weather_label[4] = { "Sunny", "Cloudy", "Rain", "Fog" };
static hle_menu_item_t g_sky3dm[2], g_skytimem[4], g_skyhourm[24], g_skyweatherm[4];
/* GTA2 in 3D: GTA III's controls (gta2_controls3d_host.c), at once: its camera turned by the mouse and the right stick,
 * and on foot the screen's direction walked (1, the default: with GTA2's own the arrows turn the ped where it stands,
 * and the camera behind turns with it, so the 3D view seems to spin); or GTA2's own (0). The camera's settings: degrees
 * a game pixel of the mouse, degrees a second of the right stick at full tilt, and the mouse's and stick's up and down
 * inverted. */
static int g_controls3d = 1, g_cam3d_invert_y;
static float g_cam3d_mouse = 0.15f, g_cam3d_stick = 180.0f;
static hle_menu_item_t g_controls3dm[2];
/* GTA2 in 3D: how far the 3D view sees (gta2_view3d.m's fog, chunks and props), at once: 0 Near, today's fog from 20 to
 * 40 blocks; 1 Far (the default), 2 Farther. The steps' distances are v3d_dist_fog's (gta2_view3d_live.h). */
static int g_dist3d = 1;
static const char *const k_dist3d[3] = { "near", "far", "farther" };
static const char *const k_dist3d_label[3] = { "Near (as before)", "Far", "Farther" };
static hle_menu_item_t g_dist3dm[3];
/* GTA2's 2D view (the 3D view not drawn), on foot: the arrows, the dpad and the left stick walk the screen's direction,
 * through the 3D controls' translator with the 2D view's fixed yaw (1, the default; gta2_controls3d.h's c3_walk_view);
 * or GTA2's own, up forward and the sides turning the ped where it stands (0). In a car GTA2's own either way. */
static int g_walk2d = 1;
static hle_menu_item_t g_walk2dm[2];
static char g_skyhour_label[24][8];
static char g_gview_label[4][32];
int gta_menu_gta2_view(void) { return g_gta2 ? g_gview : 100; }
void gta_menu_gta2_set_view(int pct) { if (pct >= 100 && pct <= 150) g_gview = pct; }   /* --view too: any step */
static hle_menu_item_t g_main[28], g_scale[SCALE_COUNT], g_res[NRES], g_view[5], g_sound[2], g_fpsm[3], g_picm[3];
static char g_fps_label[3][24];
static char g_res_label[NRES][40], g_view_label[5][24];

/* ---- the ini (gta-macos.ini beside the program) ------------------------ */

/* The ini's folder; NULL without one. */
const char *gta_menu_gta2_dir(char *buf, size_t n) {
    if (!g_ini[0] || !n) return NULL;
    snprintf(buf, n, "%s", g_ini);
    char *slash = strrchr(buf, '/');
    if (slash) *slash = 0;
    else snprintf(buf, n, ".");
    return buf;
}
int gta_menu_gta2_cars3d(void) { return g_gta2 && g_cars3d; }
void gta_menu_gta2_toggle_cars3d(void) {   /* the "3D cars" item flipped from a key script (host-cars3d), as the menu would */
    g_cars3d = !g_cars3d;
    save_all();
}
int gta_menu_gta2_fx3d(void) { return g_gta2 && g_fx3d; }
void gta_menu_gta2_toggle_fx3d(void) {     /* the "3D effects" item flipped from a key script (host-fx3d), as the menu would */
    g_fx3d = !g_fx3d;
    save_all();
}
int gta_menu_gta2_peds3d(void) { return g_gta2 && g_peds3d; }
void gta_menu_gta2_toggle_peds3d(void) {   /* the "3D people" item flipped from a key script (host-peds3d), as the menu would */
    g_peds3d = !g_peds3d;
    save_all();
}
int gta_menu_gta2_props3d(void) { return g_gta2 && g_props3d; }
void gta_menu_gta2_toggle_props3d(void) {  /* the "3D objects" item flipped from a key script (host-props3d), as the menu would */
    g_props3d = !g_props3d;
    save_all();
}
int gta_menu_gta2_marks3d(void) { return g_gta2 && g_marks3d; }
void gta_menu_gta2_toggle_marks3d(void) {  /* the "3D markers" item flipped from a key script (host-marks3d), as the menu would */
    g_marks3d = !g_marks3d;
    save_all();
}
int gta_menu_gta2_radar(void) { return g_gta2 && g_radar; }
void gta_menu_gta2_toggle_radar(void) {    /* the "Radar" item flipped from a key script (host-radar), as the menu would */
    g_radar = !g_radar;
    save_all();
}
int gta_menu_gta2_water3d(void) { return g_gta2 && g_water3d; }
void gta_menu_gta2_toggle_water3d(void) {  /* the "3D water" item flipped from a key script (host-water3d), as the menu would */
    g_water3d = !g_water3d;
    save_all();
}
int gta_menu_gta2_sky3d(void) { return g_gta2 && g_sky3d; }
void gta_menu_gta2_toggle_sky3d(void) {    /* the "3D sky" item flipped from a key script (host-sky3d), as the menu would */
    g_sky3d = !g_sky3d;
    save_all();
}
int gta_menu_gta2_dist3d(void) { return g_gta2 ? g_dist3d : 0; }   /* 0 near, 1 far, 2 farther */
int gta_menu_gta2_controls3d(void) { return g_gta2 && g_controls3d; }
void gta_menu_gta2_set_controls3d(int on) { g_controls3d = on != 0; }   /* --controls3d, GTA2_CONTROLS3D: this run's */
void gta_menu_gta2_toggle_controls3d(void) {  /* the "3D controls" item flipped from a key script (host-controls3d), as the menu would */
    g_controls3d = !g_controls3d;
    save_all();
}
int gta_menu_gta2_walk2d(void) { return g_gta2 && g_walk2d; }
void gta_menu_gta2_cam3d(float *mouse_deg, float *stick_deg_s, int *invert_y) {
    *mouse_deg = g_cam3d_mouse, *stick_deg_s = g_cam3d_stick, *invert_y = g_cam3d_invert_y;
}
int gta_menu_gta2_sky3d_time(void) { return g_sky3d_time; }       /* 0 GTA2's light, 1 the 3D clock, 2 the Mac's, 3 fixed */
int gta_menu_gta2_sky3d_hour(void) { return g_sky3d_hour; }       /* 0..23 */
int gta_menu_gta2_sky3d_weather(void) { return g_sky3d_weather; } /* 0 sunny, 1 cloudy, 2 rain, 3 fog */
/* The GTA III sky's folder: [game] sky3d_dir (from the ini's folder when relative), else gta3-sky beside the ini. */
const char *gta_menu_gta2_sky3d_dir(char *buf, size_t n) {
    char dir[PATH_MAX];
    if (g_sky3d_dir[0] == '/') { snprintf(buf, n, "%s", g_sky3d_dir); return buf; }
    if (!gta_menu_gta2_dir(dir, sizeof dir)) return NULL;
    snprintf(buf, n, "%s/%s", dir, g_sky3d_dir[0] ? g_sky3d_dir : "gta3-sky");
    return buf;
}
/* The GTA III props' folder: [game] props3d_dir (from the ini's folder when relative), else gta3-props beside the ini. */
const char *gta_menu_gta2_props3d_dir(char *buf, size_t n) {
    char dir[PATH_MAX];
    if (g_props3d_dir[0] == '/') { snprintf(buf, n, "%s", g_props3d_dir); return buf; }
    if (!gta_menu_gta2_dir(dir, sizeof dir)) return NULL;
    snprintf(buf, n, "%s/%s", dir, g_props3d_dir[0] ? g_props3d_dir : "gta3-props");
    return buf;
}
/* The GTA III markers' folder: [game] marks3d_dir (from the ini's folder when relative), else gta3-marks beside the ini. */
const char *gta_menu_gta2_marks3d_dir(char *buf, size_t n) {
    char dir[PATH_MAX];
    if (g_marks3d_dir[0] == '/') { snprintf(buf, n, "%s", g_marks3d_dir); return buf; }
    if (!gta_menu_gta2_dir(dir, sizeof dir)) return NULL;
    snprintf(buf, n, "%s/%s", dir, g_marks3d_dir[0] ? g_marks3d_dir : "gta3-marks");
    return buf;
}
/* The GTA III people's folder: [game] peds3d_dir (from the ini's folder when relative), else gta3-peds beside the ini. */
const char *gta_menu_gta2_peds3d_dir(char *buf, size_t n) {
    char dir[PATH_MAX];
    if (g_peds3d_dir[0] == '/') { snprintf(buf, n, "%s", g_peds3d_dir); return buf; }
    if (!gta_menu_gta2_dir(dir, sizeof dir)) return NULL;
    snprintf(buf, n, "%s/%s", dir, g_peds3d_dir[0] ? g_peds3d_dir : "gta3-peds");
    return buf;
}
/* The GTA III models' folder: [game] cars3d_dir (from the ini's folder when relative), else gta3-cars beside the ini. */
const char *gta_menu_gta2_cars3d_dir(char *buf, size_t n) {
    char dir[PATH_MAX];
    if (g_cars3d_dir[0] == '/') { snprintf(buf, n, "%s", g_cars3d_dir); return buf; }
    if (!gta_menu_gta2_dir(dir, sizeof dir)) return NULL;
    snprintf(buf, n, "%s/%s", dir, g_cars3d_dir[0] ? g_cars3d_dir : "gta3-cars");
    return buf;
}

static int ini_get(const char *sec, const char *key, char *out, size_t n) {
    FILE *f = g_ini[0] ? fopen(g_ini, "r") : NULL;
    char line[256];
    int in = 0, found = 0;
    out[0] = 0;
    while (f && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '[') {
            char sec_line[64];
            snprintf(sec_line, sizeof sec_line, "[%s]", sec);
            in = !strncasecmp(line, sec_line, strlen(sec_line));
            continue;
        }
        if (!in) continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        if (!strcasecmp(line, key)) { snprintf(out, n, "%s", eq + 1); found = 1; break; }
    }
    if (f) fclose(f);
    return found;
}
static void ini_set(const char *sec, const char *key, const char *val) {
    /* read-modify-write the whole file: a handful of keys, and the menu is
     * not a hot path */
    char buf[16384] = "";
    FILE *f = g_ini[0] ? fopen(g_ini, "rb") : NULL;
    if (f) { size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f); }
    char need[256];
    snprintf(need, sizeof need, "%s=%s", key, val);
    FILE *o = g_ini[0] ? fopen(g_ini, "wb") : NULL;
    if (!o) return;
    int in_sec = 0, done = 0;
    for (char *p = buf; *p;) {
        char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p + 1) : strlen(p);
        if (*p == '[') {
            if (in_sec && !done) fprintf(o, "%s\n", need), done = 1;
            char sec_line[64];
            snprintf(sec_line, sizeof sec_line, "[%s]", sec);
            in_sec = !strncasecmp(p, sec_line, strlen(sec_line));
        }
        if (in_sec && !done && !strncasecmp(p, key, strlen(key)) && p[strlen(key)] == '=') {
            fprintf(o, "%s\n", need);
            done = 1;
        } else fwrite(p, 1, len, o);
        p += len;
    }
    if (!done) {
        if (buf[0] && buf[strlen(buf) - 1] != '\n') fputc('\n', o);
        if (!in_sec) fprintf(o, "[%s]\n", sec);
        fprintf(o, "%s\n", need);
    }
    fclose(o);
}

static void save_all(void) {
    int bars, full;
    const char *scale = hle_screen_settings(&bars, &full);
    ini_set("present", "scale", scale);
    ini_set("present", "fullscreen", full ? "1" : "0");
    char v[16];
    snprintf(v, sizeof v, "%dx%d", g_rm.res_w, g_rm.res_h);
    ini_set("game", "res", v);
    if (!g_gta2) {
        snprintf(v, sizeof v, "%d", g_rm.view);
        ini_set("game", "view", v);
    }
    ini_set("sound", "mute", g_muted ? "1" : "0");
    if (g_gta2) ini_set("game", "widescreen", g_wide ? "1" : "0");
    if (g_gta2) ini_set("game", "mode3d", g_gta2_3d_want ? "on" : "off");
    if (g_gta2) ini_set("game", "cars3d", g_cars3d ? "gta3" : "boxes");
    if (g_gta2) ini_set("game", "fx3d", g_fx3d ? "gta3" : "sprites");
    if (g_gta2) ini_set("game", "peds3d", g_peds3d ? "gta3" : "sprites");
    if (g_gta2) ini_set("game", "props3d", g_props3d ? "gta3" : "tiles");
    if (g_gta2) ini_set("game", "marks3d", g_marks3d ? "gta3" : "simple");
    if (g_gta2) ini_set("game", "radar", g_radar ? "gta3" : "off");
    if (g_gta2) ini_set("game", "water3d", g_water3d ? "gta3" : "tiles");
    if (g_gta2) {
        ini_set("game", "sky3d", g_sky3d ? "gta3" : "classic");
        ini_set("game", "sky3d_time", k_sky_time[g_sky3d_time]);
        snprintf(v, sizeof v, "%d", g_sky3d_hour);
        ini_set("game", "sky3d_hour", v);
        ini_set("game", "sky3d_weather", k_sky_weather[g_sky3d_weather]);
    }
    if (g_gta2) {
        ini_set("game", "dist3d", k_dist3d[g_dist3d]);
        ini_set("game", "controls3d", g_controls3d ? "gta3" : "gta2");
        ini_set("game", "walk2d", g_walk2d ? "screen" : "original");
        snprintf(v, sizeof v, "%g", (double)g_cam3d_mouse);
        ini_set("game", "cam3d_mouse", v);
        snprintf(v, sizeof v, "%g", (double)g_cam3d_stick);
        ini_set("game", "cam3d_stick", v);
        ini_set("game", "cam3d_invert_y", g_cam3d_invert_y ? "1" : "0");
    }
    if (g_gta2) { snprintf(v, sizeof v, "%d", g_gview); ini_set("game", "camera", v); }
    snprintf(v, sizeof v, "%d", g_fps); ini_set("game", "fps", v);
    ini_set("present", "picture", k_pic[g_pic]);
    ini_set("present", "aa", k_aa[g_aa]);
    ini_set("present", "scaler", k_scl[g_scl]);
    if (!g_gta2) ini_set("present", "city", g_gpu_city ? "gpu" : "software");
    if (!g_gta2) ini_set("present", "filter", g_filt ? "smooth" : "off");
    if (!g_gta2) {   /* a strength of the command line's that no item has: as a number */
        const char *key = NULL;
        for (int k = 0; k < NBLOOM; k++) if (g_bloom == k_bloom[k]) key = k_bloom_key[k];
        if (!key) snprintf(v, sizeof v, "%.2f", g_bloom), key = v;
        ini_set("present", "bloom", key);
        for (int k = 0; k < NHUD; k++) if (g_hud == k_hud[k]) ini_set("present", "hud", k_hud_key[k]);
        ini_set("present", "hudfilter", g_hudf ? "smooth" : "sharp");
        ini_set("present", "hudtext", g_hudt ? "hd" : "original");
        snprintf(v, sizeof v, "%.2f", g_gamma);
        ini_set("present", "gamma", v);
    }
}

/* ---- the menu ----------------------------------------------------------- */

static void menu_open(void);

/* The DualSense touchpad opens it (gta_pad.c), as F10 does. */
void gta_menu_open(void) { menu_open(); }

static void menu_chosen(int id) {
    if (id >= ID_SCALE_BASE) {                        /* scaling: at once, as F12 does */
        int k = id - ID_SCALE_BASE;
        hle_screen_scale(k_scale[k]);
    }
    else if (id == ID_FULL) hle_screen_fullscreen(-1);
    else if (id >= ID_RES && id < ID_RES + NRES) {    /* for the next game, as Options */
        g_rm.res_w = k_res[id - ID_RES].w;
        g_rm.res_h = k_res[id - ID_RES].h;
    }
    else if (id >= ID_VIEW && id < ID_VIEW + 5) g_rm.view = k_views[id - ID_VIEW];
    else if (id == ID_WIDE) g_wide = !g_wide;
    else if (id == ID_3D || id == ID_3D + 1) g_gta2_3d_want = id - ID_3D;
    else if (id == ID_CARS3D || id == ID_CARS3D + 1) g_cars3d = id - ID_CARS3D == 0;
    else if (id == ID_FX3D || id == ID_FX3D + 1) g_fx3d = id - ID_FX3D == 0;
    else if (id == ID_PEDS3D || id == ID_PEDS3D + 1) g_peds3d = id - ID_PEDS3D == 0;
    else if (id == ID_PROPS3D || id == ID_PROPS3D + 1) g_props3d = id - ID_PROPS3D == 0;
    else if (id == ID_MARKS3D || id == ID_MARKS3D + 1) g_marks3d = id - ID_MARKS3D == 0;
    else if (id == ID_RADAR || id == ID_RADAR + 1) g_radar = id - ID_RADAR == 0;
    else if (id == ID_WATER3D || id == ID_WATER3D + 1) g_water3d = id - ID_WATER3D == 0;
    else if (id == ID_SKY3D || id == ID_SKY3D + 1) g_sky3d = id - ID_SKY3D == 0;
    else if (id >= ID_SKY3D_TIME && id < ID_SKY3D_TIME + 4) g_sky3d_time = id - ID_SKY3D_TIME;
    else if (id >= ID_SKY3D_WEATHER && id < ID_SKY3D_WEATHER + 4) g_sky3d_weather = id - ID_SKY3D_WEATHER;
    else if (id >= ID_SKY3D_HOUR && id < ID_SKY3D_HOUR + 24) g_sky3d_hour = id - ID_SKY3D_HOUR;
    else if (id == ID_CONTROLS3D || id == ID_CONTROLS3D + 1) g_controls3d = id - ID_CONTROLS3D == 0;
    else if (id >= ID_DIST3D && id < ID_DIST3D + 3) g_dist3d = id - ID_DIST3D;
    else if (id == ID_WALK2D || id == ID_WALK2D + 1) g_walk2d = id - ID_WALK2D == 0;
    else if (id >= ID_GVIEW && id < ID_GVIEW + 4) g_gview = k_gview[id - ID_GVIEW];
    else if (id >= ID_FPS && id < ID_FPS + 3) g_fps = k_fps[id - ID_FPS];
    else if (id >= ID_PIC && id < ID_PIC + 3) g_pic = id - ID_PIC;
    else if (id >= ID_AA && id < ID_AA + 3) g_aa = id - ID_AA;
    else if (id >= ID_SCL && id < ID_SCL + 3) g_scl = id - ID_SCL;
    else if (id == ID_GPU || id == ID_GPU + 1) g_gpu_city = id - ID_GPU;
    else if (id == ID_FILT || id == ID_FILT + 1) g_filt = id - ID_FILT;
    else if (id >= ID_BLOOM && id < ID_BLOOM + NBLOOM) g_bloom = k_bloom[id - ID_BLOOM];
    else if (id >= ID_HUD && id < ID_HUD + NHUD) g_hud = k_hud[id - ID_HUD];
    else if (id == ID_HUDF || id == ID_HUDF + 1) g_hudf = id - ID_HUDF;
    else if (id == ID_HUDT || id == ID_HUDT + 1) g_hudt = id - ID_HUDT;
    else if (id >= ID_GAMMA && id < ID_GAMMA + NGAMMA) g_gamma = k_gamma[id - ID_GAMMA];
    else if (id == ID_SOUND) {
        g_muted = !g_muted;
        mixer_mute(g_muted);
    }
    save_all();
    if (id == 0) return;                              /* a grayed item */
    menu_open();                                      /* as the Windows presenter: stays up */
}

static void menu_open(void) {
    const char *cur_scale = hle_screen_settings(NULL, NULL);
    for (int k = 0; k < SCALE_COUNT; k++) {
        g_scale[k].label = k_scale_label[k];
        g_scale[k].id = ID_SCALE_BASE + k;
        g_scale[k].checked = cur_scale && !strcasecmp(cur_scale, k_scale[k]);
    }
    int n = 0;
    g_main[n].label = "Scaling";  g_main[n].hint = "F12";
    g_main[n].sub = g_scale, g_main[n].nsub = SCALE_COUNT, g_main[n].id = 0, n++;
    {   int bars, full;
        hle_screen_settings(&bars, &full);
        g_main[n].label = "Fullscreen"; g_main[n].hint = "F11";
        g_main[n].id = ID_FULL, g_main[n].checked = full, n++; }
    for (int k = 0; k < NRES; k++) {
        snprintf(g_res_label[k], sizeof g_res_label[k], "%d x %d%s",
                 k_res[k].w, k_res[k].h, k < 4 ? "" : " (widescreen)");
        g_res[k].label = g_res_label[k];
        g_res[k].id = ID_RES + k;
        g_res[k].checked = g_rm.res_w == k_res[k].w && g_rm.res_h == k_res[k].h;
    }
    g_main[n].label = "Resolution"; g_main[n].hint = g_gta2 ? "next start" : "next game";
    g_main[n].sub = g_res, g_main[n].nsub = NRES, g_main[n].id = 0, n++;
    for (int k = 0; k < 5 && !g_gta2; k++) {
        snprintf(g_view_label[k], sizeof g_view_label[k], k_views[k] == 100 ? "100%% (original)" : "%d%% zoom out", k_views[k]);
        g_view[k].label = g_view_label[k];
        g_view[k].id = ID_VIEW + k;
        g_view[k].checked = g_rm.view == k_views[k];
    }
    if (!g_gta2) {
    g_main[n].label = "View"; g_main[n].hint = "zoom";
    g_main[n].sub = g_view, g_main[n].nsub = 5, g_main[n].id = 0, n++;
    /* GTA1's picture on the GPU (gta1_present.m): FXAA on the whole frame,
     * SMAA on the world alone (the city kept before the HUD is drawn). */
    for (int k = 0; k < 3; k++)
        g_picm[k].label = k_pic[k], g_picm[k].id = ID_PIC + k, g_picm[k].checked = g_pic == k;
    g_main[n].label = "Picture"; g_main[n].hint = NULL;
    g_main[n].sub = g_picm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
    for (int k = 0; k < 3; k++)
        g_aam[k].label = k_aa_label[k], g_aam[k].id = ID_AA + k, g_aam[k].checked = g_aa == k;
    g_main[n].label = "Anti-aliasing"; g_main[n].hint = NULL;
    g_main[n].sub = g_aam, g_main[n].nsub = 3, g_main[n].id = 0, n++;
    for (int k = 0; k < 3; k++)
        g_sclm[k].label = k_scl_label[k], g_sclm[k].id = ID_SCL + k, g_sclm[k].checked = g_scl == k;
    g_main[n].label = "Resampling"; g_main[n].hint = NULL;
    g_main[n].sub = g_sclm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
    for (int k = 0; k < 3; k++) {   /* GTA1: frames drawn between its 23.3 steps (gta1_fps.c), at once */
        snprintf(g_fps_label[k], sizeof g_fps_label[k], k ? "%d (blended)" : "%d (original)", k ? k_fps[k] : 23);
        g_fpsm[k].label = g_fps_label[k], g_fpsm[k].id = ID_FPS + k, g_fpsm[k].checked = g_fps == k_fps[k];
    }
    g_main[n].label = "Frame rate"; g_main[n].hint = NULL;
    g_main[n].sub = g_fpsm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
    g_gpum[0].label = "Software (original)", g_gpum[0].id = ID_GPU, g_gpum[0].checked = !g_gpu_city;
    g_gpum[1].label = "GPU (the same picture, faster at 4K)", g_gpum[1].id = ID_GPU + 1, g_gpum[1].checked = g_gpu_city;
    g_main[n].label = "City renderer"; g_main[n].hint = NULL;
    g_main[n].sub = g_gpum, g_main[n].nsub = 2, g_main[n].id = 0, n++;
    g_filtm[0].label = "Off (the game's texels)", g_filtm[0].id = ID_FILT, g_filtm[0].checked = !g_filt;
    g_filtm[1].label = "Smooth", g_filtm[1].id = ID_FILT + 1, g_filtm[1].checked = g_filt;
    g_main[n].label = "Texture filtering"; g_main[n].hint = g_gpu_city ? NULL : "with the GPU renderer";
    g_main[n].sub = g_filtm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
    for (int k = 0; k < NBLOOM; k++)
        g_bloomm[k].label = k_bloom_label[k], g_bloomm[k].id = ID_BLOOM + k, g_bloomm[k].checked = g_bloom == k_bloom[k];
    g_main[n].label = "Bloom"; g_main[n].hint = NULL;
    g_main[n].sub = g_bloomm, g_main[n].nsub = NBLOOM, g_main[n].id = 0, n++;
    for (int k = 0; k < NHUD; k++)
        g_hudm[k].label = k_hud_label[k], g_hudm[k].id = ID_HUD + k, g_hudm[k].checked = g_hud == k_hud[k];
    g_main[n].label = "HUD size"; g_main[n].hint = NULL;
    g_main[n].sub = g_hudm, g_main[n].nsub = NHUD, g_main[n].id = 0, n++;
    g_hudfm[0].label = "Sharp (whole pixels)", g_hudfm[0].id = ID_HUDF, g_hudfm[0].checked = !g_hudf;
    g_hudfm[1].label = "Smooth (Scale2x, Scale3x)", g_hudfm[1].id = ID_HUDF + 1, g_hudfm[1].checked = g_hudf;
    g_main[n].label = "HUD filter"; g_main[n].hint = g_hud == 1 ? "with HUD size" : NULL;
    g_main[n].sub = g_hudfm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
    g_hudtm[0].label = "The game's letters", g_hudtm[0].id = ID_HUDT, g_hudtm[0].checked = !g_hudt;
    g_hudtm[1].label = "Drawn anew in HD", g_hudtm[1].id = ID_HUDT + 1, g_hudtm[1].checked = g_hudt;
    g_main[n].label = "HUD text"; g_main[n].hint = NULL;
    g_main[n].sub = g_hudtm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
    for (int k = 0; k < NGAMMA; k++)
        g_gammam[k].label = k_gamma_label[k], g_gammam[k].id = ID_GAMMA + k, g_gammam[k].checked = fabsf(g_gamma - k_gamma[k]) < 0.005f;
    g_main[n].label = "Gamma"; g_main[n].hint = NULL;
    g_main[n].sub = g_gammam, g_main[n].nsub = NGAMMA, g_main[n].id = 0, n++;
    }
    if (g_gta2) {   /* more world at the sides, past 4:3; it widens what the game counts as on screen */
        g_main[n].label = "Widescreen (Hor+)"; g_main[n].hint = "next start";
        g_main[n].id = ID_WIDE, g_main[n].checked = g_wide, n++;
        g_3dm[0].label = "Off", g_3dm[0].id = ID_3D, g_3dm[0].checked = !g_gta2_3d_want;
        g_3dm[1].label = "On", g_3dm[1].id = ID_3D + 1, g_3dm[1].checked = g_gta2_3d_want;
        g_main[n].label = "3D view"; g_main[n].hint = "F9";   /* the city seen from behind the player, on the GPU */
        g_main[n].sub = g_3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_cars3dm[0].label = "GTA III models", g_cars3dm[0].id = ID_CARS3D, g_cars3dm[0].checked = g_cars3d;
        g_cars3dm[1].label = "Boxes", g_cars3dm[1].id = ID_CARS3D + 1, g_cars3dm[1].checked = !g_cars3d;
        g_main[n].label = "3D cars"; g_main[n].hint = "with the 3D view";   /* the cars from your own GTA III disc, converted */
        g_main[n].sub = g_cars3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_fx3dm[0].label = "GTA III", g_fx3dm[0].id = ID_FX3D, g_fx3dm[0].checked = g_fx3d;
        g_fx3dm[1].label = "Sprites", g_fx3dm[1].id = ID_FX3D + 1, g_fx3dm[1].checked = !g_fx3d;
        g_main[n].label = "3D effects"; g_main[n].hint = "with the 3D view";   /* smoke, fire, explosions: GTA III's textures */
        g_main[n].sub = g_fx3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_peds3dm[0].label = "GTA III models", g_peds3dm[0].id = ID_PEDS3D, g_peds3dm[0].checked = g_peds3d;
        g_peds3dm[1].label = "Sprites", g_peds3dm[1].id = ID_PEDS3D + 1, g_peds3dm[1].checked = !g_peds3d;
        g_main[n].label = "3D people"; g_main[n].hint = "with the 3D view";   /* the people from your own GTA III disc, converted */
        g_main[n].sub = g_peds3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_props3dm[0].label = "GTA III models", g_props3dm[0].id = ID_PROPS3D, g_props3dm[0].checked = g_props3d;
        g_props3dm[1].label = "Tiles", g_props3dm[1].id = ID_PROPS3D + 1, g_props3dm[1].checked = !g_props3d;
        g_main[n].label = "3D objects"; g_main[n].hint = "with the 3D view";   /* the street lamps, trees and loose objects from your own GTA III disc, converted */
        g_main[n].sub = g_props3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_marks3dm[0].label = "GTA III models", g_marks3dm[0].id = ID_MARKS3D, g_marks3dm[0].checked = g_marks3d;
        g_marks3dm[1].label = "Simple", g_marks3dm[1].id = ID_MARKS3D + 1, g_marks3dm[1].checked = !g_marks3d;
        g_main[n].label = "3D markers"; g_main[n].hint = "with the 3D view";   /* the mission arrows: GTA III's arrow from your own disc, converted */
        g_main[n].sub = g_marks3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_radarm[0].label = "GTA III", g_radarm[0].id = ID_RADAR, g_radarm[0].checked = g_radar;
        g_radarm[1].label = "Off", g_radarm[1].id = ID_RADAR + 1, g_radarm[1].checked = !g_radar;
        g_main[n].label = "Radar"; g_main[n].hint = "with the 3D view";   /* GTA III's radar, its map GTA2's city from above */
        g_main[n].sub = g_radarm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_water3dm[0].label = "GTA III", g_water3dm[0].id = ID_WATER3D, g_water3dm[0].checked = g_water3d;
        g_water3dm[1].label = "Tiles", g_water3dm[1].id = ID_WATER3D + 1, g_water3dm[1].checked = !g_water3d;
        g_main[n].label = "3D water"; g_main[n].hint = "with the 3D view";   /* GTA III's water texture from your own disc, converted */
        g_main[n].sub = g_water3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        g_sky3dm[0].label = "GTA III", g_sky3dm[0].id = ID_SKY3D, g_sky3dm[0].checked = g_sky3d;
        g_sky3dm[1].label = "Classic", g_sky3dm[1].id = ID_SKY3D + 1, g_sky3dm[1].checked = !g_sky3d;
        g_main[n].label = "3D sky"; g_main[n].hint = "with the 3D view";   /* GTA III's sky, fog and light from your own disc, converted */
        g_main[n].sub = g_sky3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        for (int k = 0; k < 4; k++)
            g_skytimem[k].label = k_sky_time_label[k], g_skytimem[k].id = ID_SKY3D_TIME + k, g_skytimem[k].checked = g_sky3d_time == k;
        g_main[n].label = "3D sky time"; g_main[n].hint = "with the 3D sky";   /* the hour the sky shows */
        g_main[n].sub = g_skytimem, g_main[n].nsub = 4, g_main[n].id = 0, n++;
        for (int k = 0; k < 24; k++) {
            snprintf(g_skyhour_label[k], sizeof g_skyhour_label[k], "%02d:00", k);
            g_skyhourm[k].label = g_skyhour_label[k], g_skyhourm[k].id = ID_SKY3D_HOUR + k, g_skyhourm[k].checked = g_sky3d_hour == k;
        }
        g_main[n].label = "3D sky hour"; g_main[n].hint = "fixed, or the 3D clock's start";
        g_main[n].sub = g_skyhourm, g_main[n].nsub = 24, g_main[n].id = 0, n++;
        for (int k = 0; k < 4; k++)
            g_skyweatherm[k].label = k_sky_weather_label[k], g_skyweatherm[k].id = ID_SKY3D_WEATHER + k,
            g_skyweatherm[k].checked = g_sky3d_weather == k;
        g_main[n].label = "3D weather"; g_main[n].hint = "with the 3D sky";
        g_main[n].sub = g_skyweatherm, g_main[n].nsub = 4, g_main[n].id = 0, n++;
        g_controls3dm[0].label = "GTA III", g_controls3dm[0].id = ID_CONTROLS3D, g_controls3dm[0].checked = g_controls3d;
        g_controls3dm[1].label = "GTA 2", g_controls3dm[1].id = ID_CONTROLS3D + 1, g_controls3dm[1].checked = !g_controls3d;
        g_main[n].label = "3D controls"; g_main[n].hint = "with the 3D view";   /* GTA III's camera, mouse and right stick */
        g_main[n].sub = g_controls3dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        for (int k = 0; k < 3; k++)   /* both views: the Mac's (gta2_view3d.m) and the tablet's Vulkan one (src/android) */
            g_dist3dm[k].label = k_dist3d_label[k], g_dist3dm[k].id = ID_DIST3D + k, g_dist3dm[k].checked = g_dist3d == k;
        g_main[n].label = "3D distance"; g_main[n].hint = "with the 3D view";   /* how far the 3D view sees before its fog */
        g_main[n].sub = g_dist3dm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
        g_walk2dm[0].label = "Screen direction", g_walk2dm[0].id = ID_WALK2D, g_walk2dm[0].checked = g_walk2d;
        g_walk2dm[1].label = "GTA 2 (original)", g_walk2dm[1].id = ID_WALK2D + 1, g_walk2dm[1].checked = !g_walk2d;
        g_main[n].label = "2D walking"; g_main[n].hint = "without the 3D view";   /* on foot; a car drives as GTA2's */
        g_main[n].sub = g_walk2dm, g_main[n].nsub = 2, g_main[n].id = 0, n++;
        for (int k = 0; k < 4; k++) {   /* more of the city around the player; like Widescreen, more counts as on screen */
            snprintf(g_gview_label[k], sizeof g_gview_label[k], k ? "%d%%" : "%d%% (original)", k_gview[k]);
            g_gviewm[k].label = g_gview_label[k], g_gviewm[k].id = ID_GVIEW + k, g_gviewm[k].checked = g_gview == k_gview[k];
        }
        g_main[n].label = "View"; g_main[n].hint = "camera distance";
        g_main[n].sub = g_gviewm, g_main[n].nsub = 4, g_main[n].id = 0, n++;
        for (int k = 0; k < 3; k++) {   /* above 30, frames blended between the 30 Hz ticks */
            snprintf(g_fps_label[k], sizeof g_fps_label[k], k ? "%d (blended)" : "%d (original)", k_fps[k]);
            g_fpsm[k].label = g_fps_label[k], g_fpsm[k].id = ID_FPS + k, g_fpsm[k].checked = g_fps == k_fps[k];
        }
        g_main[n].label = "Frame rate"; g_main[n].hint = "next start";
        g_main[n].sub = g_fpsm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
#ifndef __ANDROID__   /* GTA2 on Android (docs/android.md): no GPU presenter in stage 0, so no Picture, Anti-aliasing or Resampling */
        for (int k = 0; k < 3; k++)   /* Classic: the original picture; the others add effects */
            g_picm[k].label = k_pic[k], g_picm[k].id = ID_PIC + k, g_picm[k].checked = g_pic == k;
        g_main[n].label = "Picture"; g_main[n].hint = NULL;
        g_main[n].sub = g_picm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
        for (int k = 0; k < 3; k++)
            g_aam[k].label = k_aa_label[k], g_aam[k].id = ID_AA + k, g_aam[k].checked = g_aa == k;
        g_main[n].label = "Anti-aliasing"; g_main[n].hint = NULL;
        g_main[n].sub = g_aam, g_main[n].nsub = 3, g_main[n].id = 0, n++;
        for (int k = 0; k < 3; k++)   /* on the GPU, to the size shown: supersampling's downsample, or MetalFX */
            g_sclm[k].label = k_scl_label[k], g_sclm[k].id = ID_SCL + k, g_sclm[k].checked = g_scl == k;
        g_main[n].label = "Resampling"; g_main[n].hint = NULL;
        g_main[n].sub = g_sclm, g_main[n].nsub = 3, g_main[n].id = 0, n++;
#endif
    }
    g_sound[0].label = "On",  g_sound[0].id = ID_SOUND, g_sound[0].checked = !g_muted;
    g_sound[1].label = "Muted", g_sound[1].id = ID_SOUND, g_sound[1].checked = g_muted;
    g_main[n].label = "Sound"; g_main[n].hint = NULL;
    g_main[n].sub = g_sound, g_main[n].nsub = 2, g_main[n].id = 0, n++;
    hle_screen_menu(g_main, n, menu_chosen);
}

/* F10 (fn+F10 on a Mac) and Cmd+M open the menu; the host takes the key. */
static int menu_key(int sdl_scancode, int down) {
    if (!down) return 0;
    if (sdl_scancode == SDL_SCANCODE_F10 || (sdl_scancode == SDL_SCANCODE_M && (SDL_GetModState() & KMOD_GUI))) {
        menu_open();
        return 1;
    }
    if (sdl_scancode == SDL_SCANCODE_F9 && g_gta2) {   /* GTA2 in 3D, at once */
        gta_menu_gta2_toggle_3d();
        return 1;
    }
    return 0;
}

/* GTA2's menu (gta2_main.c): gta2-macos.ini; scaling, fullscreen, the
 * resolution (GTA2 takes it as it starts) and sound. */
void gta_menu_start_gta2(void);

void gta_menu_start(void) {
    char v[64];
    if (hle_exe_path(g_ini, sizeof g_ini - 20)) {
        char *slash = strrchr(g_ini, '/');
#ifdef __ANDROID__
        strcpy(slash ? slash + 1 : g_ini, "gta2-android.ini");   /* GTA2 on Android (docs/android.md): only GTA2 is built there */
#else
        strcpy(slash ? slash + 1 : g_ini, g_gta2 ? "gta2-macos.ini" : "gta-macos.ini");
#endif
        if (ini_get("present", "scale", v, sizeof v)) {
            if (!hle_screen_scale(v)) g_rm.scale = SCALE_SHARP;
            for (int k = 0; k < SCALE_COUNT; k++) if (!strcasecmp(v, k_scale[k])) g_rm.scale = k;
        }
        if (ini_get("present", "fullscreen", v, sizeof v) && !strcmp(v, "1")) g_rm.fullscreen = 1;
        if (ini_get("game", "res", v, sizeof v)) {
            int w, h;
            if (sscanf(v, "%dx%d", &w, &h) == 2 && w >= 640 && h >= 480) g_rm.res_w = w, g_rm.res_h = h;
        }
        if (!g_gta2 && ini_get("game", "view", v, sizeof v)) {
            int z = atoi(v);
            if (z >= 25 && z <= 100) g_rm.view = z;
        }
        if (g_gta2 && ini_get("game", "widescreen", v, sizeof v)) g_wide = !strcmp(v, "1");
        if (g_gta2 && ini_get("game", "mode3d", v, sizeof v)) g_gta2_3d_want = !strcasecmp(v, "on");
        if (g_gta2 && ini_get("game", "cars3d", v, sizeof v)) {
            if (!strcasecmp(v, "boxes")) g_cars3d = 0;
            else if (!strcasecmp(v, "gta3")) g_cars3d = 1;
            else {
                fprintf(stderr, "[3d] cars: cars3d=%s is not gta3 or boxes; using gta3\n", v);
                g_cars3d = 1;
            }
        }
        if (g_gta2) ini_get("game", "cars3d_dir", g_cars3d_dir, sizeof g_cars3d_dir);
        if (g_gta2 && ini_get("game", "fx3d", v, sizeof v)) {
            if (!strcasecmp(v, "sprites")) g_fx3d = 0;
            else if (!strcasecmp(v, "gta3")) g_fx3d = 1;
            else {
                fprintf(stderr, "[3d] fx: fx3d=%s is not gta3 or sprites; using gta3\n", v);
                g_fx3d = 1;
            }
        }
        if (g_gta2 && ini_get("game", "peds3d", v, sizeof v)) {
            if (!strcasecmp(v, "sprites")) g_peds3d = 0;
            else if (!strcasecmp(v, "gta3")) g_peds3d = 1;
            else {
                fprintf(stderr, "[3d] peds: peds3d=%s is not gta3 or sprites; using gta3\n", v);
                g_peds3d = 1;
            }
        }
        if (g_gta2) ini_get("game", "peds3d_dir", g_peds3d_dir, sizeof g_peds3d_dir);
        if (g_gta2 && ini_get("game", "props3d", v, sizeof v)) {
            if (!strcasecmp(v, "tiles")) g_props3d = 0;
            else if (!strcasecmp(v, "gta3")) g_props3d = 1;
            else {
                fprintf(stderr, "[3d] props: props3d=%s is not gta3 or tiles; using gta3\n", v);
                g_props3d = 1;
            }
        }
        if (g_gta2) ini_get("game", "props3d_dir", g_props3d_dir, sizeof g_props3d_dir);
        if (g_gta2 && ini_get("game", "marks3d", v, sizeof v)) {
            if (!strcasecmp(v, "simple")) g_marks3d = 0;
            else if (!strcasecmp(v, "gta3")) g_marks3d = 1;
            else {
                fprintf(stderr, "[3d] marks: marks3d=%s is not gta3 or simple; using gta3\n", v);
                g_marks3d = 1;
            }
        }
        if (g_gta2) ini_get("game", "marks3d_dir", g_marks3d_dir, sizeof g_marks3d_dir);
        if (g_gta2 && ini_get("game", "radar", v, sizeof v)) {
            if (!strcasecmp(v, "off")) g_radar = 0;
            else if (!strcasecmp(v, "gta3")) g_radar = 1;
            else {
                fprintf(stderr, "[3d] radar: radar=%s is not gta3 or off; using gta3\n", v);
                g_radar = 1;
            }
        }
        if (g_gta2 && ini_get("game", "water3d", v, sizeof v)) {
            if (!strcasecmp(v, "tiles")) g_water3d = 0;
            else if (!strcasecmp(v, "gta3")) g_water3d = 1;
            else {
                fprintf(stderr, "[3d] water: water3d=%s is not gta3 or tiles; using gta3\n", v);
                g_water3d = 1;
            }
        }
        if (g_gta2 && ini_get("game", "sky3d", v, sizeof v)) {
            if (!strcasecmp(v, "classic")) g_sky3d = 0;
            else if (!strcasecmp(v, "gta3")) g_sky3d = 1;
            else {
                fprintf(stderr, "[3d] sky: sky3d=%s is not gta3 or classic; using gta3\n", v);
                g_sky3d = 1;
            }
        }
        if (g_gta2) ini_get("game", "sky3d_dir", g_sky3d_dir, sizeof g_sky3d_dir);
        if (g_gta2 && ini_get("game", "sky3d_time", v, sizeof v)) {
            int k = 0;
            while (k < 4 && strcasecmp(v, k_sky_time[k])) k++;
            if (k == 4) fprintf(stderr, "[3d] sky: sky3d_time=%s is not level, clock3d, mac or fixed; using level\n", v), k = 0;
            g_sky3d_time = k;
        }
        if (g_gta2 && ini_get("game", "sky3d_hour", v, sizeof v)) {
            char *end;
            long h = strtol(v, &end, 10);
            if (end == v || *end || h < 0 || h > 23) fprintf(stderr, "[3d] sky: sky3d_hour=%s is not 0 to 23; using 12\n", v), h = 12;
            g_sky3d_hour = (int)h;
        }
        if (g_gta2 && ini_get("game", "sky3d_weather", v, sizeof v)) {
            int k = 0;
            while (k < 4 && strcasecmp(v, k_sky_weather[k])) k++;
            if (k == 4) fprintf(stderr, "[3d] sky: sky3d_weather=%s is not sunny, cloudy, rain or fog; using sunny\n", v), k = 0;
            g_sky3d_weather = k;
        }
        if (g_gta2 && ini_get("game", "dist3d", v, sizeof v)) {
            int k = 0;
            while (k < 3 && strcasecmp(v, k_dist3d[k])) k++;
            if (k == 3) fprintf(stderr, "[3d] distance: dist3d=%s is not near, far or farther; using far\n", v), k = 1;
            g_dist3d = k;
        }
        if (g_gta2 && ini_get("game", "controls3d", v, sizeof v)) {
            if (!strcasecmp(v, "gta2")) g_controls3d = 0;
            else if (!strcasecmp(v, "gta3")) g_controls3d = 1;
            else {
                fprintf(stderr, "[3d] controls: controls3d=%s is not gta3 or gta2; using gta3\n", v);
                g_controls3d = 1;
            }
        }
        if (g_gta2 && ini_get("game", "walk2d", v, sizeof v)) {
            if (!strcasecmp(v, "original")) g_walk2d = 0;
            else if (!strcasecmp(v, "screen")) g_walk2d = 1;
            else {
                fprintf(stderr, "[controls] walk2d=%s is not screen or original; using screen\n", v);
                g_walk2d = 1;
            }
        }
        if (g_gta2 && ini_get("game", "cam3d_mouse", v, sizeof v)) {
            char *end;
            double d = strtod(v, &end);
            if (end == v || *end || !(d >= 0.01 && d <= 2.0))
                fprintf(stderr, "[3d] controls: cam3d_mouse=%s is not 0.01 to 2 degrees a pixel; using 0.15\n", v), d = 0.15;
            g_cam3d_mouse = (float)d;
        }
        if (g_gta2 && ini_get("game", "cam3d_stick", v, sizeof v)) {
            char *end;
            double d = strtod(v, &end);
            if (end == v || *end || !(d >= 30.0 && d <= 720.0))
                fprintf(stderr, "[3d] controls: cam3d_stick=%s is not 30 to 720 degrees a second; using 180\n", v), d = 180.0;
            g_cam3d_stick = (float)d;
        }
        if (g_gta2 && ini_get("game", "cam3d_invert_y", v, sizeof v)) {
            if (strcmp(v, "0") && strcmp(v, "1")) fprintf(stderr, "[3d] controls: cam3d_invert_y=%s is not 0 or 1; using 0\n", v);
            g_cam3d_invert_y = !strcmp(v, "1");
        }
        if (g_gta2 && ini_get("game", "camera", v, sizeof v)) gta_menu_gta2_set_view(atoi(v));
        if (g_gta2 && ini_get("present", "fxaa", v, sizeof v)) g_aa = !strcmp(v, "1");   /* the older key */
        if (ini_get("present", "aa", v, sizeof v))
            for (int k = 0; k < 3; k++) if (!strcasecmp(v, k_aa[k])) g_aa = k;
        if (ini_get("present", "scaler", v, sizeof v))
            for (int k = 0; k < 3; k++) if (!strcasecmp(v, k_scl[k])) g_scl = k;
        if (ini_get("present", "picture", v, sizeof v))
            for (int k = 0; k < 3; k++) if (!strcasecmp(v, k_pic[k])) g_pic = k;
        if (!g_gta2 && ini_get("present", "city", v, sizeof v)) g_gpu_city = !strcasecmp(v, "gpu");
        if (!g_gta2 && ini_get("present", "filter", v, sizeof v)) g_filt = !strcasecmp(v, "smooth");
        if (!g_gta2 && ini_get("present", "bloom", v, sizeof v)) {
            int named = 0;
            for (int k = 0; k < NBLOOM; k++) if (!strcasecmp(v, k_bloom_key[k])) g_bloom = k_bloom[k], named = 1;
            char *end;
            double b = strtod(v, &end);
            if (!named && end != v && !*end && b >= 0 && b <= 2) g_bloom = (float)b;
        }
        if (!g_gta2 && ini_get("present", "hud", v, sizeof v))
            for (int k = 0; k < NHUD; k++) if (!strcasecmp(v, k_hud_key[k])) g_hud = k_hud[k];
        if (!g_gta2 && ini_get("present", "hudfilter", v, sizeof v)) g_hudf = !strcasecmp(v, "smooth");
        if (!g_gta2 && ini_get("present", "hudtext", v, sizeof v)) g_hudt = !strcasecmp(v, "hd");
        if (!g_gta2 && ini_get("present", "gamma", v, sizeof v)) {
            char *end;
            double g = strtod(v, &end);
            if (end != v && !*end) gta_menu_set_gamma((float)g);
        }
        if (ini_get("game", "fps", v, sizeof v)) {
            int f = atoi(v);
            if (f == 30 || f == 60 || f == 120) g_fps = f;
        }
        if (ini_get("sound", "mute", v, sizeof v) && !strcmp(v, "1")) {
            g_muted = 1;
            mixer_mute(1);
        }
    } else g_ini[0] = 0;
    hle_screen_key_hook = menu_key;
}

void gta_menu_save(void) { save_all(); }

void gta_menu_start_gta2(void) { g_gta2 = 1; gta_menu_start(); }
