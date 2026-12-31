/*
 * gta2_view3d_vk.c - Android Vulkan 3D view for GTA 2 (stage 3).
 * Mirrors src/macos/gta2_view3d.m on Vulkan 1.3 via vkh:
 *   - 3D city meshes (16x16 chunks, animated tiles, GTA III water, AO-ready)
 *   - Sprite capture into 2048x2048 RGBA8 atlas via hle_vk_copy_texels
 *   - GTA III cars, people, props, effects, shadows, coronas, sky, night, rain
 *   - Widened render rect, chase & GTA III 3D camera + controls3d yaw
 *   - Mission arrows (3D GTA III arrow + ground cylinder / simple arrow / edge) & GTA III radar
 * Only what is drawn changes; guest memory is read via checked reads (android_vm_read), never written
 * (except the temporary render-rect widening during draw_begin..draw_end, matching macOS).
 */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "win32hle.h"
#include "d3d_raster.h"
#include "android_vm_read.h"
#include "d3d_vk.h"
#include "gta2_controls3d_host.h"
#include "gta2_fx3d.h"
#include "gta2_peds3d_car.h"
#include "gta2_shots3d.h"
#include "gta2_view3d_arrow.h"
#include "gta2_view3d_cam.h"
#include "gta2_view3d_carfit.h"
#include "gta2_view3d_live.h"
#include "gta2_view3d_map.h"
#include "gta2_view3d_marks.h"
#include "gta2_view3d_radar.h"
#include "gta2_view3d_spr.h"
#include "gta2_view3d_tiles.h"
#include "gta2_view3d_water.h"
#include "gta2_vk_g3tex.h"
#include "gta2_view3d_vk_int.h"
#include "v3d_city_vert.spv.h"
#include "v3d_water_vert.spv.h"
#include "v3d_city_frag.spv.h"
#include "v3d_city_alpha_frag.spv.h"
#include "v3d_water_frag.spv.h"
#include "v3d_spr_vert.spv.h"
#include "v3d_spr_frag.spv.h"
#include "v3d_spr_blend_frag.spv.h"
#include "v3d_spr_add_frag.spv.h"

void gta_menu_gta2_toggle_3d(void);
int gta_menu_gta2_marks3d(void);
int gta_menu_gta2_fx3d(void);
int gta_menu_gta2_radar(void);
int gta_menu_gta2_dist3d(void);                      /* gta_menu.c: F10's "3D distance", 0 near, 1 far, 2 farther */
extern float gta2_light_ambient(void);
extern float gta2_fps_alpha(void);
extern int gta2_fps_sprite_tick(uint32_t spr, int32_t pos[3], uint16_t *angle);   /* gta2_fps.c */
extern double gta2_ui_scale_applied(uint32_t w, uint32_t h);
int gta2_hd_on(void);                                   /* gta2_hd.c: an HD tile pack is on (drawn in 2D only here) */

#define GAME_VA 0x005EB4FCu
#define DMAP_PTR_VA 0x00662C08u
#define STYLE_VA 0x00670684u
#define FRONT_VA 0x005EC070u
#define FRONT_STY_OFF 0x100u
#define TICK_VA 0x005E5BF8u
#define OBJMGR_VA 0x00671574u
#define FX_BASE_OFF 0x7A4u
#define OBJ_INFO_OFF 0x240u
#define FLAME_KIND 0xC5u
#define ANIM_POOL_VA 0x00671C0Cu
#define ANIM_POOL_BYTES 0x4BCu
#define ANIM_OBJS 50
#define ANIM_OBJ_BYTES 0x18u
#define ANIM_MAX_BYTES 0x10000u
#define P2_POOL_VA 0x005E5BBCu
#define P2_MAX 1024
#define HUD_VA 0x00672F40u
#define ARROWS_OF_HUD 0x1F18u
#define ARROW_BYTES 0x7Cu
#define ARROW_GHOST 0.4f
#define ARROW_COUNTER_VA 0x005E8108u
#define PLAYER_OF_GAME 0x1Cu
#define TICK16() ((uint32_t)MEM16(TICK_VA))

#define ATLAS 2048
#define MAX_SPRITES 2048
#define SPR_TYPE 0x30u
#define NCHUNK V3D_NCHUNK
#define FOVY 60.0f
#define RECT_F 4.0f
#define FADE_BAND 1.5f
#define SIDE_BORDER (0.5f / ATLAS)
#define SHADOW_GROW 0.08f
#define DECAL_LIFT 0.015f
#define SPR_VERTS (V3D_BOX_VERTS + 6)
#define V3D_MIRRORED 1u
#define V3D_KEYED 2u
#define V3D_OVERLAID 4u
#define PART_SLOTS 1024
#define SPR_BLENDS 8
#define CREW_CAP 32

typedef struct { float p[3]; float uv[2]; uint32_t info; } v3d_vert_t;
_Static_assert(sizeof(v3d_vert_t) == 24, "v3d_vert_t == 24 bytes");
_Static_assert(sizeof(v3d_svert_t) == 56, "v3d_svert_t == 56 bytes");

enum { K_OBJECT, K_CAR, K_PED, K_KINDS };

typedef struct {
    float pos[3], heading;
    int kind;
    uint16_t atlas_rect[4];
    float uv[4][2];
    uint32_t flags;
    float shade[4];
    int blend;
    float corner[4][3], part[4];
    uint16_t over_rect[4];
    float over_uv[4][2], over_shade[4];
    uint32_t car;
    int key;
    uint8_t roof[3], roof_ok, part_ok, decal;
    int fx_rel;
    uint8_t flame, car_stage, car_a9;
    uint16_t car_damage, bullet;
    uint32_t car_deltas, va;
    uint32_t ped, owner;
    int anim_state, ped_set, remap;
    float ped_pos[3];
    uint32_t ped_flags;
    uint8_t ped_in_car;
    uint32_t obj;
    int obj_model, obj_frame;
    uint32_t ped_car154, ped_p15C, ped_w170, ped_w174;
    int ped_door, ped_hp, ped_w238, ped_w240, ped_pst, ped_psub;
    int ped_frame, ped_ticks, ped_per, ped_event, ped_sub;
    uint8_t car_door_frame[4], cari[2];
    uint32_t car_driver, car_door_user[4], car_sprite;
} v3d_sprite_t;

typedef struct { int x0, y0, w, h; float u0, u1, v0, v1; } texrect_t;
typedef struct {
    const surf_t *t;
    uint32_t gen;
    int x0, y0, w, h, tw, th;
    float u0, u1, v0, v1, f[4];
    uint8_t roof[3], roof_state, f_ok;
} part_slot_t;
typedef struct { uint64_t hash; int have; vkh_buf_t *vb; uint32_t nopaque, none, nalpha, nwater; } chunk_t;
typedef struct { float d; int i; } spr_far_t;
typedef struct { float p[3], rgba[4]; } radar_dot_t;
typedef struct { uint32_t ped, car; int remap, set, door; } seated_rec_t;

static int guest_read(uint32_t va, void *out, size_t n) {
    return android_vm_read(hle_ptr(va), out, n) ? 0 : -1;
}
static uint32_t rd32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static double now_s(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* ---- State ---- */
static int g_frame_on;
static vkh_tex_t *g_atlas;
static v3d_sprite_t g_spr[MAX_SPRITES];
static int g_nspr, g_phase, g_state, g_tile_bilinear, g_spr_bilinear;
static double g_tint_sum[3];
static uint64_t g_tint_n;
static float g_tint[3] = { 1, 1, 1 };
static int g_tint_have;
static v3d_sprite_t g_pend;
static uint32_t g_pend_va;
static int g_body = -1;
static float g_body_xy[2];
static surf_t *g_over_tex, *g_pend_tex;
static int g_ax, g_ay, g_arow, g_full;
static part_slot_t g_part[PART_SLOTS];
static int g_part_used;

static float g_lid_light[4] = { 1.0f, 0.87f, 0.73f, 0.60f };
static float g_side_shade[4] = { 1.0f, 0.7f, 0.6f, 0.75f };
static const float k_sky[3] = { 0.48f, 0.55f, 0.62f };
static float g_sky[3] = { 0.48f, 0.55f, 0.62f };
static float g_scene = 1.0f;

static chunk_t g_ch[NCHUNK];
static v3d_dmap_t g_map;
static uint32_t g_dmap_va, g_dmap_key[4];
static int g_level = -1, g_map_live;
static v3d_sweep_t g_sweep;
static v3d_face_t *g_faces;
static size_t g_faces_cap;
static v3d_vert_t *g_verts;
static size_t g_verts_cap;
static uint8_t g_water[V3D_TILES];

static vkh_tex_t *g_tiles;                 /* the style's tiles, uploaded into the command buffer's prologue (tiles_update) */
static int g_tiles_mips;                   /* their mip levels still to make, outside a pass (v3d_vk_pass) */
static uint32_t g_tiles_key[5];
static uint32_t g_tiles_bad[5];            /* the key whose upload failed: not tried again until the style or level changes */
static uint16_t g_anim[V3D_TILES];
static uint32_t g_anim32[V3D_TILES];
/* City geometry is clockwise; with vkh's negative-height viewport and CCW frontFace, CULL_FRONT culls back faces. */
static VkCullModeFlags g_cull = VK_CULL_MODE_FRONT_BIT;

static vkh_pipe_t *g_pp_city[2]; /* 0 opaque, 1 alpha-cut */
static vkh_pipe_t *g_pp_water;
static vkh_pipe_t *g_pp_spr_solid;
static struct { int used, key; vkh_pipe_t *p; } g_spr_bp[SPR_BLENDS];
static vkh_tex_t *g_depth;
static int g_city, g_city_live;

static v3d_cam_t g_cam;
static int g_cam3_ok;
static float g_cam3_yaw;
static double g_cam_t = -1;
static float g_draw_rect[4];
static int g_draw_rect_ok;
static float g_game_view[4];                         /* the game's own view rectangle, not widened (v3d_rect_game): the live fade's */
static v3d_appear_t g_appear;                        /* what came into the game's draw, and when (v3d_appear_alpha) */
static float g_fog[2] = { 20.0f, 40.0f };            /* the city's fog, start and end (blocks): F10's "3D distance" (v3d_dist_fog) */
static v3d_rect_hold_t g_rect;
static v3d_speed_t g_speed;
static uint32_t g_tgt_ped, g_tgt_spr;
static int g_tgt_seen;
static double g_game_t;
static uint32_t g_game_n;
static v3d_gtime_t g_gtime;
static float g_tgt_pos[3], g_tgt_head;

static v3d_svert_t *g_sv;
static size_t g_sv_cap;
static float g_fade[MAX_SPRITES];
static float g_shade0[MAX_SPRITES][3];
static double g_fx_t0;
static int g_fx_reset = 1;
static uint32_t g_fx_key[3];
static int g_fx_base = -1, g_flame0 = -1, g_flame_n;

static int g_tgt_cls[V3D_TGT_KINDS];
static int g_tgt_cls_ok, g_tgt_read;
static uint32_t g_tgt_key[3];

static v3d_arrow_cols_t g_acol[V3D_ARROW_N];
static uint8_t g_arrow_drawn[V3D_ARROW_N];
static int g_arrow_win, g_arrow_cur = -1, g_arrow_role, g_arrow_code, g_arrow_phase;
static uint32_t g_arrow_key;
static const void *g_arrow_tex;
static int (*g_arrow_prev)(const void *, const void *, const void *, const void *);

static v3d_radar_dirty_t g_radar_dirty;
static vkh_tex_t *g_radar_map, *g_radar_scratch, *g_radar_depth;
static uint32_t g_radar_tiles_key[5];
static int g_radar_failed;

static seated_rec_t g_seated[P2_MAX];
static int g_seated_n;

/* The 3D view can draw this frame: its pipelines, a map and the tiles on the GPU. Else the world stays 2D (the
 * triangle hook is not set). */
static int city_ready(void) { return g_city > 0 && g_map_live && g_tiles; }

/* ---- Public checks & toggles ---- */

int gta2_view3d_on(void) {
    if (!g_gta2_3d_want) return 0;
    if (getenv("GTA2_SOFTWARE_D3D") || !hle_vk_device()) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] the software renderer has no 3D view; shown in 2D\n");
        return 0;
    }
    return MEM32(GAME_VA) != 0;
}

void gta2_view3d_toggle(void) { gta_menu_gta2_toggle_3d(); }

int gta2_view3d_check_word(const char *w) {
    const char *e = getenv("GTA2_3D_CHECK");
    size_t n = w ? strlen(w) : 0;
    if (!e || !n) return 0;
    for (const char *p = e; (p = strstr(p, w)) != NULL; p += n)
        if ((p == e || p[-1] == ',') && (!p[n] || p[n] == ',')) return 1;
    return 0;
}

const char *v3d_style_name(void) {
    char p[256];
    if (guest_read(FRONT_VA + FRONT_STY_OFF, p, sizeof p)) return NULL;
    p[sizeof p - 1] = 0;
    const char *b = p;
    for (const char *q = p; *q; q++)
        if (*q == '\\' || *q == '/' || *q == ':') b = q + 1;
    static const char *names[] = { "wil", "ste", "bil" };
    for (int i = 0; i < 3; i++)
        if (!strncasecmp(b, names[i], 3) && !strcasecmp(b + 3, ".sty")) return names[i];
    return NULL;
}

/* ---- Sprite capture & atlas ---- */

static int tile_overlay(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    return st->blend && (a->a < 0.99f || b->a < 0.99f || c->a < 0.99f);
}
static void tint_note(const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    const rvert_t *v[3] = { a, b, c };
    for (int i = 0; i < 3; i++) g_tint_sum[0] += v[i]->r, g_tint_sum[1] += v[i]->g, g_tint_sum[2] += v[i]->b;
    g_tint_n += 3;
}
static void tint_take(void) {
    if (g_tint_n >= 300) {
        float t[3], k = g_tint_have ? 0.05f : 1.0f;
        for (int i = 0; i < 3; i++) t[i] = (float)(g_tint_sum[i] / (double)g_tint_n), g_tint[i] += (t[i] - g_tint[i]) * k;
        g_tint_have = 1;
    }
    g_tint_sum[0] = g_tint_sum[1] = g_tint_sum[2] = 0, g_tint_n = 0;
}

static int kind_of_type(uint32_t t) {
    switch (t) {
    case 2: return K_CAR;
    case 3: return K_PED;
    default: return K_OBJECT;
    }
}

static float minf3(float a, float b, float c) { return fminf(a, fminf(b, c)); }
static float maxf3(float a, float b, float c) { return fmaxf(a, fmaxf(b, c)); }
static void mean_rgba(const rvert_t *a, const rvert_t *b, const rvert_t *c, float o[4]) {
    o[0] = (a->r + b->r + c->r) / 3, o[1] = (a->g + b->g + c->g) / 3;
    o[2] = (a->b + b->b + c->b) / 3, o[3] = (a->a + b->a + c->a) / 3;
}

static texrect_t tex_rect(const surf_t *t, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    texrect_t r;
    r.u0 = minf3(a->u, b->u, c->u), r.u1 = maxf3(a->u, b->u, c->u);
    r.v0 = minf3(a->v, b->v, c->v), r.v1 = maxf3(a->v, b->v, c->v);
    int x0 = (int)floorf(r.u0 * (float)t->w + 1e-3f), x1 = (int)ceilf(r.u1 * (float)t->w - 1e-3f);
    int y0 = (int)floorf(r.v0 * (float)t->h + 1e-3f), y1 = (int)ceilf(r.v1 * (float)t->h - 1e-3f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > t->w) x1 = t->w;
    if (y1 > t->h) y1 = t->h;
    r.x0 = x0, r.y0 = y0, r.w = x1 - x0, r.h = y1 - y0;
    return r;
}

static int opaque_scan(const surf_t *t, const texrect_t *r, float f[4]) {
    int x0 = r->w, y0 = r->h, x1 = -1, y1 = -1;
    for (int y = 0; y < r->h; y++)
        for (int x = 0; x < r->w; x++) {
            size_t i = (size_t)(r->y0 + y) * (size_t)t->w + (size_t)(r->x0 + x);
            if ((t->keyed && t->keyed[i]) || t->argb[i] >> 24 < 0x80) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    if (x1 < 0) return 0;
    float U0 = r->u0 * (float)t->w - (float)r->x0, U1 = r->u1 * (float)t->w - (float)r->x0;
    float V0 = r->v0 * (float)t->h - (float)r->y0, V1 = r->v1 * (float)t->h - (float)r->y0;
    if (U1 - U0 < 1e-3f || V1 - V0 < 1e-3f) return 0;
    f[0] = fmaxf(0, ((float)x0 - U0) / (U1 - U0)), f[2] = fminf(1, ((float)x1 + 1 - U0) / (U1 - U0));
    f[1] = fmaxf(0, ((float)y0 - V0) / (V1 - V0)), f[3] = fminf(1, ((float)y1 + 1 - V0) / (V1 - V0));
    return 1;
}

static void roof_take(const surf_t *t, const texrect_t *r, part_slot_t *e) {
    static uint16_t hist[V3D_ROOF_BINS];
    e->roof_state = v3d_roof_rgb(t->argb, t->keyed, t->w, r->x0, r->y0, r->w, r->h, hist, e->roof) > 0 ? 1 : 2;
}

static void opaque_part(const surf_t *t, const texrect_t *r, float f[4], uint8_t roof[3], uint8_t *roof_ok, uint8_t *part_ok) {
    f[0] = f[1] = 0, f[2] = f[3] = 1;
    if (roof_ok) *roof_ok = 0;
    if (part_ok) *part_ok = 0;
    if (!t->argb || t->argb_gen != t->gen || t->argb_w != t->w || t->argb_h != t->h) return;
    uintptr_t k = (uintptr_t)t >> 4;
    k ^= (uintptr_t)r->x0 * 0x9E37u ^ (uintptr_t)r->y0 * 0x85EBu ^ (uintptr_t)r->w * 0xC2B3u ^ (uintptr_t)r->h * 0x27D5u;
    part_slot_t *e = &g_part[(k ^ k >> 10) & (PART_SLOTS - 1)];
    if (e->t == t && e->gen == t->gen && e->x0 == r->x0 && e->y0 == r->y0 && e->w == r->w && e->h == r->h &&
        e->tw == t->w && e->th == t->h && e->u0 == r->u0 && e->u1 == r->u1 && e->v0 == r->v0 && e->v1 == r->v1) {
        memcpy(f, e->f, sizeof e->f);
    } else {
        int ok = opaque_scan(t, r, f);
        *e = (part_slot_t){ t, t->gen, r->x0, r->y0, r->w, r->h, t->w, t->h, r->u0, r->u1, r->v0, r->v1,
                            { f[0], f[1], f[2], f[3] }, { 0 }, 0, (uint8_t)ok };
        g_part_used = 1;
    }
    if (part_ok) *part_ok = e->f_ok;
    if (!roof) return;
    if (!e->roof_state) roof_take(t, r, e);
    if (e->roof_state == 1) memcpy(roof, e->roof, 3), *roof_ok = 1;
}

void gta2_view3d_forget(struct surf *s) {
    if (!g_part_used || !s) return;
    for (int i = 0; i < PART_SLOTS; i++) if (g_part[i].t == s) g_part[i].t = NULL;
}

static void electro_note_image(int rel, const surf_t *t, int x0, int y0, int w, int h) {
    static uint32_t key[3];
    static int state;
    if (g3fx_classify(rel, NULL, NULL) != G3FX_ELECTRO) return;
    if (memcmp(key, g_fx_key, sizeof key)) memcpy(key, g_fx_key, sizeof key), state = 0;
    if (state == 2) return;
    float rgb[3] = { 0, 0, 0 };
    int n = 0;
    if (t && t->argb && t->argb_gen == t->gen && t->argb_w == t->w && t->argb_h == t->h && w > 0 && h > 0)
        n = g3sh_mean_rgb(t->argb, t->keyed, t->w, x0, y0, w, h, rgb);
    if (n > 0 || state == 0) gta2_view3d_fx_electro_colour(rgb, n);
    state = n > 0 ? 2 : 1;
}

static int atlas_put(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c, uint16_t rect[4], float uv[4][2]) {
    surf_t *t = st->tex;
    texrect_t r = tex_rect(t, a, b, c);
    int w = r.w, h = r.h;
    if (w <= 0 || h <= 0) return -1;
    if (g_full) return -2;
    if (g_ax + w > ATLAS) g_ax = 0, g_ay += g_arow + 1, g_arow = 0;
    if (w > ATLAS || g_ay + h > ATLAS) { g_full = 1; return -2; }
    if (hle_vk_copy_texels(t, r.x0, r.y0, w, h, g_atlas, g_ax, g_ay)) return -3;
    rect[0] = (uint16_t)g_ax, rect[1] = (uint16_t)g_ay, rect[2] = (uint16_t)w, rect[3] = (uint16_t)h;
    float au0 = ((float)g_ax + r.u0 * (float)t->w - (float)r.x0) / ATLAS;
    float au1 = ((float)g_ax + r.u1 * (float)t->w - (float)r.x0) / ATLAS;
    float av0 = ((float)g_ay + r.v0 * (float)t->h - (float)r.y0) / ATLAS;
    float av1 = ((float)g_ay + r.v1 * (float)t->h - (float)r.y0) / ATLAS;
    uv[0][0] = au0, uv[0][1] = av0, uv[1][0] = au1, uv[1][1] = av0;
    uv[2][0] = au1, uv[2][1] = av1, uv[3][0] = au0, uv[3][1] = av1;
    g_ax += w + 1;
    if (h > g_arow) g_arow = h;
    return 0;
}

static void capture(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    if (g_nspr == MAX_SPRITES) { g_full = 1; return; }
    v3d_sprite_t *s = &g_spr[g_nspr];
    *s = g_pend;
    s->va = g_pend_va;
    if (atlas_put(st, a, b, c, s->atlas_rect, s->uv) != 0) return;
    g_body = g_nspr++, g_body_xy[0] = a->x, g_body_xy[1] = a->y;
    texrect_t r = tex_rect(st->tex, a, b, c);
    if (s->kind == K_CAR || (s->kind == K_OBJECT && s->obj_model == V3D_SIGNAL_LAMP_KIND))
        opaque_part(st->tex, &r, s->part, s->roof, &s->roof_ok, &s->part_ok);
    else opaque_part(st->tex, &r, s->part, NULL, NULL, NULL);
    electro_note_image(s->fx_rel, st->tex, r.x0, r.y0, r.w, r.h);
    float ds = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    float dt = (b->u - a->u) * (c->v - a->v) - (b->v - a->v) * (c->u - a->u);
    s->flags = (ds * dt < 0 ? V3D_MIRRORED : 0) | (st->colorkey ? V3D_KEYED : 0);
    mean_rgba(a, b, c, s->shade);
    s->blend = st->blend ? (st->srcblend | st->dstblend << 8) : 0;
    uint32_t shape = MEM32(g_pend_va + 4);
    float z = (float)(((int32_t)MEM32(g_pend_va + 0x1C) + 0x80) & ~0xFF) / 16384.0f;
    for (int k = 0; k < 4; k++) {
        s->corner[k][0] = (float)(int32_t)MEM32(shape + 0x0C + 8u * (uint32_t)k) / 16384.0f;
        s->corner[k][1] = (float)(int32_t)MEM32(shape + 0x10 + 8u * (uint32_t)k) / 16384.0f;
        s->corner[k][2] = z;
    }
    /* With --fps the place and angle are blended for this draw, the corners not: they go with the sprite (v3d_spr_follow) */
    int32_t tick_q[3];
    uint16_t tick_ang;
    if (gta2_fps_sprite_tick(g_pend_va, tick_q, &tick_ang)) {
        const float tick_pos[2] = { (float)tick_q[0] / 16384.0f, (float)tick_q[1] / 16384.0f };
        v3d_spr_follow(s->corner, tick_pos, v3d_heading_of_ang16(tick_ang), s->pos, s->heading);
    }
    g_spr_bilinear = st->bilinear;
}

static void capture_over(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    v3d_sprite_t *s = &g_spr[g_body];
    if (atlas_put(st, a, b, c, s->over_rect, s->over_uv) != 0) return;
    s->flags |= V3D_OVERLAID;
    mean_rgba(a, b, c, s->over_shade);
}

static int tri_hook(const void *vst, const void *va, const void *vb, const void *vc) {
    const rstate_t *st = vst;
    const rvert_t *a = va, *b = vb, *c = vc;
    if (!g_phase) return 0;
    if (g_state == 0) {
        g_tile_bilinear = st->bilinear;
        if (!tile_overlay(st, a, b, c)) tint_note(a, b, c);
        return 1;
    }
    if (hle_vk_is_sprite_shadow(st, a, b, c)) return 1;
    if (g_state == 1 && st->tex) {
        g_pend_tex = st->tex, g_state = 2;
        capture(st, a, b, c);
    } else if (g_state == 2 && st->tex == g_pend_tex) {
        g_state = 3;
    } else if (g_state == 3 && g_body >= 0 && g_spr[g_body].kind == K_CAR && st->tex && st->tex != g_pend_tex &&
               a->x == g_body_xy[0] && a->y == g_body_xy[1]) {
        g_over_tex = st->tex, g_state = 4;
        capture_over(st, a, b, c);
    } else if (g_state == 4 && st->tex == g_over_tex) {
        g_state = 5;
    }
    return 1;
}

int gta2_view3d_offscreen_kept(void) {
    return g_phase && g_state > 0 && hle_vk_tri_hook == tri_hook;
}

static void atlas_free(void) { vkh_tex_release(g_atlas), g_atlas = NULL; }

/* ---- Map chunks & water ANIM ---- */

static void chunk_free(chunk_t *c) { vkh_buf_release(c->vb); memset(c, 0, sizeof *c); }

static void map_free(void) {
    for (int i = 0; i < NCHUNK; i++) chunk_free(&g_ch[i]);
    v3d_radar_dirty_all(&g_radar_dirty);
    memset(&g_map, 0, sizeof g_map);
    g_dmap_va = 0, g_level = -1, g_map_live = 0;
    memset(&g_sweep, 0, sizeof g_sweep);
}

static uint32_t face_info(const v3d_face_t *f) {
    return (uint32_t)f->tile | (uint32_t)(f->light & 3) << 10 | (uint32_t)(f->kind & 7) << 12 |
           (uint32_t)(f->flat & 1) << 15 | (uint32_t)f->ao << 16;
}
static v3d_vert_t *put_face(v3d_vert_t *o, const v3d_face_t *f) {
    static const int T[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
    int tri = !memcmp(f->p[3], f->p[2], sizeof f->p[2]);
    uint32_t info = face_info(f);
    for (int t = 0; t < (tri ? 1 : 2); t++)
        for (int k = 0; k < 3; k++, o++) {
            int i = T[t][k];
            memcpy(o->p, f->p[i], sizeof o->p), memcpy(o->uv, f->uv[i], sizeof o->uv);
            o->info = f->ao ? info | (uint32_t)i << 24 : info;
        }
    return o;
}

static int anim_record_at(uint32_t va, uint32_t room) {
    uint8_t h[6], fr[2 * 255];
    if (room < sizeof h || guest_read(va, h, sizeof h) != 0) return 0;
    unsigned b = h[0] | (unsigned)h[1] << 8, len = h[4];
    if (b < 1 || b >= 992 || len < 1 || sizeof h + 2 * len > room || guest_read(va + 6, fr, 2 * len) != 0) return 0;
    for (unsigned i = 0; i < len; i++) {
        unsigned t = fr[2 * i] | (unsigned)fr[2 * i + 1] << 8;
        if (t < 1 || t >= 992) return 0;
    }
    return 1;
}

static int water_tiles_read(uint8_t out[V3D_TILES]) {
    memset(out, 0, V3D_TILES);
    uint32_t map = 0, buf = 0, pool = 0;
    uint8_t p[ANIM_POOL_BYTES];
    if (guest_read(DMAP_PTR_VA, &map, 4) != 0 || !map) return -1;
    if (guest_read(map + 0x340, &buf, 4) != 0 || !buf) return -1;
    if (guest_read(ANIM_POOL_VA, &pool, 4) != 0 || !pool || guest_read(pool, p, sizeof p) != 0) return -1;
    uint32_t end = 0;
    int recs = 0;
    uint16_t base[ANIM_OBJS];
    for (int k = 0; k < ANIM_OBJS; k++) {
        const uint8_t *o = p + 8 + k * ANIM_OBJ_BYTES;
        uint32_t rec = rd32(o + 0xC);
        if (!rec) continue;
        uint8_t hdr[6];
        if (rec < buf || rec - buf >= ANIM_MAX_BYTES || guest_read(rec, hdr, sizeof hdr) != 0) return -1;
        uint32_t e = rec - buf + 6 + 2 * (uint32_t)hdr[4];
        end = e > end ? e : end;
        base[recs++] = (uint16_t)(o[0x10] | o[0x11] << 8);
    }
    if (!recs || end > ANIM_MAX_BYTES || anim_record_at(buf + end, ANIM_MAX_BYTES - end)) return -1;
    uint8_t *a = malloc(end);
    if (!a) return -1;
    int ok = guest_read(buf, a, end) == 0, got = ok ? v3d_anim_bases(a, end, out) : -1;
    free(a);
    if (!ok || got != recs) { memset(out, 0, V3D_TILES); return -1; }
    for (int i = 0; i < recs; i++)
        if (base[i] >= V3D_TILES || !out[base[i]]) { memset(out, 0, V3D_TILES); return -1; }
    return recs;
}

static int chunk_build(int ci) {
    chunk_t *c = &g_ch[ci];
    int cx = ci % 16, cy = ci / 16;
    void *sctx;
    v3d_face_skip_fn skip = gta2_view3d_props_skip(&sctx);
    size_t n = v3d_chunk_faces_skip(&g_map, cx, cy, skip, sctx, NULL, 0);
    if (n > g_faces_cap) {
        free(g_faces);
        g_faces_cap = n + n / 2;
        g_faces = malloc(sizeof *g_faces * g_faces_cap);
        if (!g_faces) { g_faces_cap = 0; return -1; }
    }
    v3d_ao_t ao = { .on = 0 };   /* no corners: the AO option's hook (stage 2 Task 4) is not on Android yet; said once */
    static int said_ao;
    if (!said_ao) said_ao = 1, fprintf(stderr, "[3d] ambient occlusion: not in the Vulkan 3D view yet; corners off\n");
    n = v3d_chunk_faces_ao(&g_map, cx, cy, skip, sctx, &ao, g_faces, n);
    if (6 * n > g_verts_cap) {
        free(g_verts);
        g_verts_cap = 6 * n + 3 * n;
        g_verts = malloc(sizeof *g_verts * g_verts_cap);
        if (!g_verts) { g_verts_cap = 0; return -1; }
    }
    v3d_vert_t *o = g_verts;
    for (int pass = 0; pass < 4; pass++) {
        v3d_vert_t *start = o;
        for (size_t i = 0; i < n; i++) {
            const v3d_face_t *f = &g_faces[i];
            if (f->tile >= 992 || f->tile == 0) continue;
            int water = v3d_face_water(f, g_water);
            int cls = water ? 3 : !f->flat ? 0 : f->two_sided ? 2 : 1;
            if (cls != pass) continue;
            o = put_face(o, f);
        }
        uint32_t k = (uint32_t)(o - start);
        if (pass == 0) c->nopaque = k; else if (pass == 1) c->none = k; else if (pass == 2) c->nalpha = k; else c->nwater = k;
    }
    vkh_buf_release(c->vb), c->vb = NULL;
    size_t bytes = (size_t)(o - g_verts) * sizeof *g_verts;
    if (bytes) {
        c->vb = v3d_vk_buf_upload(g_verts, bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        if (!c->vb) { c->nopaque = c->none = c->nalpha = c->nwater = 0; return -1; }
    }
    return 0;
}

static void map_update(void) {
    uint32_t gmap = MEM32(DMAP_PTR_VA), dmap = gmap ? MEM32(gmap) : 0;
    int level = MEM8(FRONT_VA + 0x403);
    if (!dmap) { if (g_map_live) map_free(); return; }
    uint32_t key[4] = { MEM32(dmap + 0x40008), MEM32(dmap + 0x4000C), MEM32(dmap + 0x40000), MEM32(dmap + 0x40004) };
    int all = dmap != g_dmap_va || level != g_level || !g_map_live || memcmp(key, g_dmap_key, sizeof key);
    uint32_t tick = MEM16(TICK_VA);
    int range[2][2], nrange = all ? 0 : v3d_sweep_next(&g_sweep, tick, range);
    if (all) {
        map_free();
        if (v3d_dmap_from_guest(dmap, &g_map) != 0) {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] map: [[0x662C08]] = %08X has no column words or blocks; no city, the world is "
                                         "drawn in 2D\n", dmap);
            memset(g_water, 0, sizeof g_water);
            return;
        }
        g_dmap_va = dmap, g_level = level, g_map_live = 1;
        gta2_view3d_sky_new_level();
        memcpy(g_dmap_key, key, sizeof key);
        water_tiles_read(g_water);
        v3d_sweep_done(&g_sweep, tick);
        nrange = 1, range[0][0] = 0, range[0][1] = NCHUNK;
    }
    static uint8_t need[NCHUNK];
    int changed = 0;
    memset(need, 0, sizeof need);
    for (int k = 0; k < nrange; k++)
        for (int i = range[k][0]; i < range[k][1]; i++) {
            uint64_t h = v3d_chunk_hash(&g_map, i % 16, i / 16);
            if (g_ch[i].have && g_ch[i].hash == h) continue;
            g_ch[i].hash = h, g_ch[i].have = 1, need[i] = 1, changed++;
        }
    gta2_view3d_props_map(&g_map, all ? 2 : changed ? 1 : 0, need);
    for (int i = 0; i < NCHUNK; i++)
        if (need[i]) {
            chunk_build(i);
            v3d_radar_dirty_mark(&g_radar_dirty, i);
        }
}

/* ---- Tiles (64x64 x 1024 array) ---- */

static void tiles_free(void) {
    vkh_tex_release(g_tiles), g_tiles = NULL, g_tiles_mips = 0;
    memset(g_tiles_key, 0, sizeof g_tiles_key);
}

/* A failed upload: said once a key, the key latched so that the 16 MB are not read again each frame; the world 2D. */
static void tiles_fail(const uint32_t key[5], const char *why) {
    if (memcmp(g_tiles_bad, key, sizeof g_tiles_bad))
        fprintf(stderr, "[3d] tiles: %s; no city, the world is drawn in 2D until the style or the level changes\n", why);
    memcpy(g_tiles_bad, key, sizeof g_tiles_bad);
    tiles_free();
}

static void tiles_update(void) {
    uint32_t style = MEM32(STYLE_VA);
    uint32_t tile = style ? MEM32(style + 0x3C) : 0, palx = style ? MEM32(style + 0x28) : 0, ppal = style ? MEM32(style + 0x2C) : 0;
    uint32_t key[5] = { style, tile, palx, ppal, (uint32_t)g_level };
    if (g_tiles && !memcmp(key, g_tiles_key, sizeof key)) return;
    if (!memcmp(key, g_tiles_bad, sizeof key)) return;   /* failed for this style and level: said, 2D */
    tiles_free();
    if (!style || !tile || !palx || !ppal) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] tiles: no style in memory ([0x670684] %08X); no city, the world is drawn in 2D\n", style);
        return;
    }
    static int said_hd;                              /* the Mac's 3D view draws an HD pack's tiles; this one does not yet */
    if (gta2_hd_on() && !said_hd)
        said_hd = 1, fprintf(stderr, "[3d] HD tiles: not drawn by the Vulkan 3D view; it draws the style's own tiles (the 2D view keeps the pack)\n");
    uint32_t palb = MEM32(style + 0x10), ntiles = palb ? MEM16(palb) : 0, npal = MEM16(style + 0x8);
    if (ntiles > 1024) ntiles = 1024;
    size_t total = (size_t)1024 * 64 * 64 * 4;
    uint8_t *cpu = calloc(1, total);
    uint8_t *page = malloc(65536), *ppage = malloc(65536), pal[256][4];
    if (!cpu || !page || !ppage) {
        free(cpu), free(page), free(ppage);
        tiles_fail(key, "no memory for the 16 MB of tiles");
        return;
    }
    int bad_pages = 0, bad_pal = 0;
    int page_ok = 0, ppage_ok = 0;
    uint32_t page_at = 0xFFFFFFFFu, ppage_at = 0xFFFFFFFFu;
    for (uint32_t t = 0; t < ntiles; t++) {
        uint32_t px = tile + ((t & ~3u) * 64 + (t & 3u)) * 64;
        if ((px & ~0xFFFFu) != page_at) {
            page_at = px & ~0xFFFFu, page_ok = guest_read(page_at, page, 65536) == 0;
            bad_pages += !page_ok;
        }
        uint32_t p = MEM16(palx + 2 * t);
        int pal_ok = p < npal;
        bad_pal += !pal_ok;
        if (pal_ok && ppal + (p >> 6) * 65536 != ppage_at)
            ppage_at = ppal + (p >> 6) * 65536, ppage_ok = guest_read(ppage_at, ppage, 65536) == 0;
        if (page_ok && pal_ok && ppage_ok) {
            for (int c = 0; c < 256; c++) {
                const uint8_t *q = ppage + c * 256 + (p & 63) * 4;
                pal[c][0] = q[0], pal[c][1] = q[1], pal[c][2] = q[2], pal[c][3] = c ? 255 : 0;
            }
            const uint8_t *src = page + (px & 0xFFFFu);
            uint8_t *dst = cpu + (size_t)t * 64 * 64 * 4;
            for (int y = 0; y < 64; y++)
                for (int x = 0; x < 64; x++) memcpy(dst + 4 * (y * 64 + x), pal[src[y * 256 + x]], 4);
        }
    }
    free(page), free(ppage);
    /* Up now, before the triangle hook takes the 2D world: into the prologue of the command buffer being filled (legal
     * in a pass), the mip levels made by the next 3D pass (v3d_vk_pass). A failure keeps this level 2D. */
    vkh_cmd_t *cmd = hle_vk_cmd();
    g_tiles = cmd ? vkh_tex_new_array(VK_FORMAT_B8G8R8A8_UNORM, 64, 64, 1024, 0, VKH_TEX_SAMPLED) : NULL;
    int up = g_tiles && vkh_tex_replace_all_layers(cmd, g_tiles, cpu, total) == 0;
    free(cpu);
    if (!up) {
        tiles_fail(key, !cmd ? "no command buffer to upload them with" : !g_tiles ? "no texture array" : "their upload failed");
        return;
    }
    g_tiles_mips = 1;
    memcpy(g_tiles_key, key, sizeof key);
    fprintf(stderr, "[3d] tiles: %u of the style's tiles for level %d (%u physical palettes; %d pages and %d palettes unreadable)\n",
            ntiles, g_level, npal, bad_pages, bad_pal);
}

static void anim_update(void) {
    uint32_t style = MEM32(STYLE_VA), tab = style ? MEM32(style + 0x40) : 0;
    uint16_t game[V3D_TILES];
    int bad = 0, n = -1;
    if (tab && guest_read(tab, game, sizeof game) == 0) n = v3d_tile_remap(game, g_anim, &bad);
    if (n < 0) for (int t = 0; t < V3D_TILES; t++) g_anim[t] = (uint16_t)t;
    for (int t = 0; t < V3D_TILES; t++) g_anim32[t] = g_anim[t];
}

/* ---- Pipelines ---- */

static VkBlendFactor blend_factor(int f) {
    switch (f) {
    case 1: return VK_BLEND_FACTOR_ZERO;
    case 2: return VK_BLEND_FACTOR_ONE;
    case 3: return VK_BLEND_FACTOR_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 7: return VK_BLEND_FACTOR_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 9: return VK_BLEND_FACTOR_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 11: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return VK_BLEND_FACTOR_ONE;
    }
}

static vkh_pipe_t *make_spr_pipe(int blend) {
    static const vkh_binding_t b[2] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription attrs[5] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 20 },
        { 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 36 },
        { 4, 0, VK_FORMAT_R32_UINT, 52 },
    };
    int add = blend && (blend >> 8) == 2;
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_spr_vert, .vs_n = gta2_spv_v3d_spr_vert_size,
        .fs = !blend ? gta2_spv_v3d_spr_frag : add ? gta2_spv_v3d_spr_add_frag : gta2_spv_v3d_spr_blend_frag,
        .fs_n = !blend ? gta2_spv_v3d_spr_frag_size : add ? gta2_spv_v3d_spr_add_frag_size : gta2_spv_v3d_spr_blend_frag_size,
        .layout = { .bindings = b, .nbindings = 2, .push_bytes = 0 },
        .attrs = attrs, .nattrs = 5, .stride = sizeof(v3d_svert_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { blend ? v3d_vk_blend_custom(blend_factor(blend & 0xFF), blend_factor(blend >> 8),
                                               blend_factor(blend & 0xFF), blend_factor(blend >> 8))
                         : v3d_vk_blend_none() },
    };
    return vkh_pipe_graphics(&d);
}

static vkh_pipe_t *spr_blend_pp(int blend) {
    for (int i = 0; i < SPR_BLENDS; i++)
        if (g_spr_bp[i].used && g_spr_bp[i].key == blend) return g_spr_bp[i].p;
    for (int i = 0; i < SPR_BLENDS; i++)
        if (!g_spr_bp[i].used) {
            g_spr_bp[i].used = 1, g_spr_bp[i].key = blend;
            return g_spr_bp[i].p = make_spr_pipe(blend);
        }
    return NULL;
}

static int city_init(void) {
    if (g_city) return g_city > 0 ? 0 : -1;
    g_city = -1;
    static const vkh_binding_t cb[3] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_VERTEX_BIT },
        { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
    };
    static const VkVertexInputAttributeDescription cattrs[3] = {
        { 0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 12 },
        { 2, 0, VK_FORMAT_R32_UINT, 20 },
    };
    vkh_gfx_desc_t d = {
        .vs = gta2_spv_v3d_city_vert, .vs_n = gta2_spv_v3d_city_vert_size,
        .fs = gta2_spv_v3d_city_frag, .fs_n = gta2_spv_v3d_city_frag_size,
        .layout = { .bindings = cb, .nbindings = 3, .push_bytes = 0 },
        .attrs = cattrs, .nattrs = 3, .stride = sizeof(v3d_vert_t),
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
        .colors = { V3D_VK_COLOR_FMT }, .ncolor = 1, .depth = V3D_VK_DEPTH_FMT,
        .blend = { v3d_vk_blend_none() },
    };
    g_pp_city[0] = vkh_pipe_graphics(&d);
    d.fs = gta2_spv_v3d_city_alpha_frag, d.fs_n = gta2_spv_v3d_city_alpha_frag_size;
    g_pp_city[1] = vkh_pipe_graphics(&d);
    d.vs = gta2_spv_v3d_water_vert, d.vs_n = gta2_spv_v3d_water_vert_size;
    d.fs = gta2_spv_v3d_water_frag, d.fs_n = gta2_spv_v3d_water_frag_size;
    g_pp_water = vkh_pipe_graphics(&d);
    g_pp_spr_solid = make_spr_pipe(0);
    if (!g_pp_city[0] || !g_pp_city[1] || !g_pp_water || !g_pp_spr_solid) {   /* vkh said which and why */
        fprintf(stderr, "[3d] city: its pipelines could not be made (%s); no city, the world is drawn in 2D\n",
                !g_pp_city[0] ? "city" : !g_pp_city[1] ? "city, alpha cut" : !g_pp_water ? "water" : "sprites");
        return -1;
    }
    g_city = 1;
    return 0;
}

static void mat_mul(const float a[16], const float b[16], float o[16]) {
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
}

static int chunk_visible(const float m[16], int ci, const float eye[3], float far) {
    float lo[3] = { (float)(ci % 16) * 16, (float)(ci / 16) * 16, 0 }, hi[3] = { lo[0] + 16, lo[1] + 16, 8 };
    for (int p = 0; p < 5; p++) {
        float pl[4];
        for (int c = 0; c < 4; c++) {
            float r3 = m[c * 4 + 3];
            pl[c] = p == 0 ? r3 + m[c * 4] : p == 1 ? r3 - m[c * 4] : p == 2 ? r3 + m[c * 4 + 1] : p == 3 ? r3 - m[c * 4 + 1] : m[c * 4 + 2];
        }
        float x = pl[0] >= 0 ? hi[0] : lo[0], y = pl[1] >= 0 ? hi[1] : lo[1], z = pl[2] >= 0 ? hi[2] : lo[2];
        if (pl[0] * x + pl[1] * y + pl[2] * z + pl[3] < 0) return 0;
    }
    if (far > 0) {
        float d2 = 0;
        for (int i = 0; i < 3; i++) {
            float v = eye[i] < lo[i] ? lo[i] - eye[i] : eye[i] > hi[i] ? eye[i] - hi[i] : 0;
            d2 += v * v;
        }
        if (d2 > far * far) return 0;
    }
    return 1;
}

static void uniforms(v3d_vk_uni_t *u, const float vp[16], const float eye[3], int fog, int lit) {
    memset(u, 0, sizeof *u);
    memcpy(u->vp, vp, sizeof u->vp);
    u->eye[0] = eye[0], u->eye[1] = eye[1], u->eye[2] = eye[2];
    u->fog[0] = g_fog[0], u->fog[1] = g_fog[1], u->fog[2] = fog ? 1.0f : 0.0f;
    if (!gta2_view3d_sky_uniforms(u->sky, u->tone, u->fog3))
        u->sky[0] = g_sky[0], u->sky[1] = g_sky[1], u->sky[2] = g_sky[2], u->sky[3] = 1;
    if (!lit || !fog) { u->tone[0] = u->tone[1] = u->tone[2] = u->tone[3] = 1; u->fog3[2] = 0; }
    for (int i = 0; i < 4; i++) u->lid[i] = lit ? g_lid_light[i] : 1, u->side[i] = lit ? g_side_shade[i] : 1;
    for (int i = 0; i < 3; i++) u->tint[i] = lit ? g_tint[i] : 1;
    u->tint[3] = 1;
    u->misc[0] = 63.0f / 64.0f, u->misc[1] = 0.5f / 64.0f;
    u->misc[2] = v3d_water_phase(now_s()), u->misc[3] = V3D_WATER_TONE;
}

static void draw_city(vkh_cmd_t *cmd, const float vp[16], const float eye[3], float far, const v3d_vk_uni_t *u) {
    if (!g_tiles) return;
    VkSampler smp = vkh_sampler(g_tile_bilinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 4.0f);
    vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
    if (v3d_vk_bind_ubo(cmd, 0, u, sizeof *u) != 0) return;
    if (v3d_vk_bind_ssbo(cmd, 1, g_anim32, sizeof g_anim32) != 0) return;
    vkh_set_tex(cmd, 2, g_tiles, smp);
    uint8_t vis[NCHUNK];
    for (int i = 0; i < NCHUNK; i++) vis[i] = g_ch[i].vb && chunk_visible(vp, i, eye, far);
    for (int a = 0; a < 3; a++) {
        vkh_set_pipe(cmd, g_pp_city[a != 0]);
        vkh_set_cull(cmd, a == 2 ? VK_CULL_MODE_NONE : g_cull);
        for (int i = 0; i < NCHUNK; i++) {
            if (!vis[i]) continue;
            uint32_t n = a == 0 ? g_ch[i].nopaque : a == 1 ? g_ch[i].none : g_ch[i].nalpha;
            if (!n) continue;
            uint32_t first = a == 0 ? 0 : a == 1 ? g_ch[i].nopaque : g_ch[i].nopaque + g_ch[i].none;
            vkh_set_vertices(cmd, vkh_buf_handle(g_ch[i].vb), (VkDeviceSize)first * sizeof(v3d_vert_t));
            vkh_draw(cmd, 0, n);
        }
    }
    uint32_t nwater = 0;
    for (int i = 0; i < NCHUNK; i++) nwater += vis[i] ? g_ch[i].nwater : 0;
    if (!nwater) return;
    int gta3 = g_pp_water && gta2_view3d_water_bind_vk(cmd);
    vkh_set_pipe(cmd, gta3 ? g_pp_water : g_pp_city[0]);
    if (!gta3) vkh_set_tex(cmd, 2, g_tiles, smp);
    vkh_set_cull(cmd, g_cull);
    for (int i = 0; i < NCHUNK; i++) {
        if (!vis[i] || !g_ch[i].nwater) continue;
        uint32_t first = g_ch[i].nopaque + g_ch[i].none + g_ch[i].nalpha;
        vkh_set_vertices(cmd, vkh_buf_handle(g_ch[i].vb), (VkDeviceSize)first * sizeof(v3d_vert_t));
        vkh_draw(cmd, 0, g_ch[i].nwater);
    }
}

/* ---- Guest readers (cars, peds, objects, style deltas) ---- */

static uint32_t player_of(void) {
    uint32_t game = MEM32(GAME_VA);
    return game ? MEM32(game + PLAYER_OF_GAME) : 0;
}

static int car_key(uint32_t car) {
    if (!car) return -1;
    uint32_t style = MEM32(STYLE_VA), tab = style ? MEM32(style + 0x5C) : 0;
    uint32_t model = MEM8(car + 0x84), rec = tab ? MEM32(tab + model * 4) : 0;
    if (rec && MEM8(rec) == model) return (int)model;
    uint32_t spr = MEM32(car + 0x50);
    return spr ? 256 + (int)MEM16(spr + 0x22) : -1;
}

static int car_model_of(uint32_t car) {
    uint8_t m = 0;
    return car && !guest_read(car + 0x84, &m, 1) ? (int)m : -1;
}

static int cari_doors(int model, int8_t rx[4], int8_t ry[4]) {
    static struct { int8_t n, rx[4], ry[4]; } doors[256];
    static uint8_t have[256];
    static uint32_t key_style;
    static int key_level = -2;
    if (model < 0 || model > 255) return -1;
    uint32_t style = MEM32(STYLE_VA), tab = 0, rec = 0;
    if (style != key_style || g_level != key_level) memset(have, 0, sizeof have), key_style = style, key_level = g_level;
    if (!have[model]) {
        uint8_t head[5], n = 0;
        int8_t pt[8];
        have[model] = 1, doors[model].n = -1;
        if (style && !guest_read(style + 0x5C, &tab, 4) && tab && !guest_read(tab + (uint32_t)model * 4, &rec, 4) && rec &&
            !guest_read(rec, head, sizeof head) && head[0] == model && !guest_read(rec + 14 + head[4], &n, 1)) {
            int k = n > 4 ? 4 : n;
            if (!k || !guest_read(rec + 15 + head[4], pt, 2 * (size_t)k)) {
                doors[model].n = (int8_t)k;
                for (int i = 0; i < k; i++) doors[model].rx[i] = pt[2 * i], doors[model].ry[i] = pt[2 * i + 1];
            }
        }
    }
    int k = doors[model].n;
    for (int i = 0; i < k; i++) rx[i] = doors[model].rx[i], ry[i] = doors[model].ry[i];
    return k;
}

static void car_cari(int key, uint8_t out[2]) {
    static uint8_t g_cari[256][2], have[256];
    static uint32_t key_style;
    static int key_level = -2;
    out[0] = out[1] = 0;
    if (key < 0 || key > 255) return;
    uint32_t style = MEM32(STYLE_VA), tab = 0, rec = 0;
    if (style != key_style || g_level != key_level) memset(have, 0, sizeof have), key_style = style, key_level = g_level;
    if (!have[key]) {
        uint8_t first = 0;
        have[key] = 1, g_cari[key][0] = g_cari[key][1] = 0;
        if (style && !guest_read(style + 0x5C, &tab, 4) && tab && !guest_read(tab + (uint32_t)key * 4, &rec, 4) && rec &&
            !guest_read(rec, &first, 1) && first == key && guest_read(rec + 0x0C, g_cari[key], 2))
            g_cari[key][0] = g_cari[key][1] = 0;
    }
    out[0] = g_cari[key][0], out[1] = g_cari[key][1];
}

static uint32_t car_sprite(uint32_t car) {
    static uint32_t key_style;
    static int key_level = -2, grp_ok;
    static uint16_t grp0;
    uint32_t style = MEM32(STYLE_VA), grp = 0, spr = 0;
    uint16_t fr = 0;
    if (!car || !style) return V3D_CAR_NO_SPRITE;
    if (style != key_style || g_level != key_level || !grp_ok) {
        key_style = style, key_level = g_level;
        grp_ok = !guest_read(style + 0x14, &grp, 4) && grp && !guest_read(grp, &grp0, 2);
    }
    if (!grp_ok || guest_read(car + 0x50, &spr, 4) || !spr || guest_read(spr + 0x22, &fr, 2)) return V3D_CAR_NO_SPRITE;
    return (uint32_t)grp0 + fr;
}

void gta2_view3d_style_id(uint32_t id[2]) { id[0] = MEM32(STYLE_VA), id[1] = (uint32_t)g_level; }

int gta2_view3d_car_sprite(uint32_t abs, int wh[2], uint32_t pal[256]) {
    static uint8_t page[255 * 256 + 4];
    uint32_t style = MEM32(STYLE_VA), sprx = 0, base_tab = 0, palx = 0, ppal = 0;
    uint16_t npal = 0, base = 0, p = 0;
    uint8_t sz[2];
    if (!style || guest_read(style + 0x20, &sprx, 4) || !sprx || guest_read(sprx + 8 * abs + 4, sz, 2) ||
        guest_read(style + 0x0C, &base_tab, 4) || !base_tab || guest_read(base_tab + 2, &base, 2) ||
        guest_read(style + 0x28, &palx, 4) || !palx || guest_read(style + 0x2C, &ppal, 4) || !ppal ||
        guest_read(style + 0x8, &npal, 2))
        return -1;
    uint32_t vpal = (uint32_t)(uint16_t)(base + abs);
    if (vpal >= 16384 || guest_read(palx + 2 * vpal, &p, 2) || p >= npal ||
        guest_read(ppal + (uint32_t)(p >> 6) * 65536 + (uint32_t)(p & 63) * 4, page, sizeof page))
        return -1;
    for (int c = 0; c < 256; c++) {
        const uint8_t *q = page + c * 256;
        pal[c] = (uint32_t)q[2] << 16 | (uint32_t)q[1] << 8 | q[0];
    }
    wh[0] = sz[0], wh[1] = sz[1];
    return 0;
}

int gta2_view3d_car_delta(uint32_t abs, int n, uint8_t *runs, uint32_t cap, uint32_t *size) {
    uint32_t style = MEM32(STYLE_VA), tab = 0, rec = 0, data = 0;
    uint16_t count = 0, sz = 0;
    uint8_t cnt = 0;
    if (n < 0 || !style || guest_read(style + 0x54, &tab, 4) || !tab || guest_read(tab, &count, 2) || abs >= count ||
        guest_read(tab + 4 + abs * 4, &rec, 4) || !rec || guest_read(rec + 2, &cnt, 1))
        return -1;
    if (n >= cnt) return 0;
    uint32_t d = rec + 4 + (uint32_t)n * 8;
    if (guest_read(d, &data, 4) || guest_read(d + 4, &sz, 2) || !data || sz > cap || (sz && guest_read(data, runs, sz))) return -1;
    *size = sz;
    return 1;
}

static void car_doors_read(uint32_t car, v3d_sprite_t *s) {
    uint8_t d[0x58 - 0x0C];
    memset(s->car_door_frame, 0, sizeof s->car_door_frame), s->car_driver = 0;
    memset(s->car_door_user, 0, sizeof s->car_door_user);
    if (!car || guest_read(car + 0x0C, d, sizeof d)) return;
    for (int i = 0; i < 4; i++) {
        const uint8_t *u = d + 16 * i + 8;
        s->car_door_frame[i] = d[16 * i];
        s->car_door_user[i] = rd32(u);
    }
    s->car_driver = rd32(d + (0x54 - 0x0C));
}

static int p2_type_of(uint32_t w) { int16_t t; return !w ? -1 : guest_read(w + 0x1C, &t, 2) ? -3 : (int)t; }
static int p2_weapon(uint32_t w238, uint32_t p15C, int in_car, uint32_t flags, uint32_t w170, uint32_t w174) {
    if (w238 == 2) {
        int16_t idx;
        uint32_t w = 0;
        if (!p15C || guest_read(p15C + 0x788, &idx, 2)) return -3;
        if (idx == -1) return -1;
        if (guest_read(p15C + 0x718 + 4 * (uint32_t)(int32_t)idx, &w, 4)) return -3;
        return p2_type_of(w);
    }
    if (in_car) return -2;
    if (flags & 0x2000u) return p2_type_of(w174);
    if (flags & 0x200u) return -1;
    return p2_type_of(w170);
}
static int p2_car_place(uint32_t car, float pos[2], float *head) {
    uint32_t spr = 0;
    int32_t q[2];
    uint16_t a;
    if (!car || guest_read(car + 0x50, &spr, 4) || !spr || guest_read(spr, &a, 2) || guest_read(spr + 0x14, q, sizeof q)) return -1;
    pos[0] = (float)q[0] / 16384.0f, pos[1] = (float)q[1] / 16384.0f, *head = v3d_heading_of_ang16(a);
    return 0;
}

static void ped_read(uint32_t spr, v3d_sprite_t *s) {
    s->anim_state = s->ped_set = s->remap = -1, s->ped = s->owner = 0, s->ped_flags = 0, s->ped_in_car = 0;
    s->ped_car154 = s->ped_p15C = s->ped_w170 = s->ped_w174 = 0;
    s->ped_door = s->ped_hp = s->ped_w238 = s->ped_w240 = s->ped_pst = s->ped_psub = -1;
    s->ped_frame = s->ped_ticks = s->ped_per = s->ped_event = s->ped_sub = -1;
    uint32_t own = MEM32(spr + 8);
    if (!own) return;
    uint32_t ped = MEM32(own + 0x7C);
    if (!ped) return;
    uint8_t b[0x280 - 0x154];
    if (guest_read(ped + 0x154, b, sizeof b)) return;
#define PED_U32(off) rd32(b + ((off) - 0x154))
    s->owner = own, s->ped = ped, s->anim_state = (int)MEM32(own + 0x6C);
    for (int i = 0; i < 3; i++) s->ped_pos[i] = (float)(int32_t)PED_U32(0x1AC + 4 * i) / 16384.0f;
    s->ped_flags = PED_U32(0x21C), s->ped_in_car = PED_U32(0x16C) != 0;
    s->remap = b[0x244 - 0x154], s->ped_set = (int)PED_U32(0x26C);
    s->ped_car154 = PED_U32(0x154), s->ped_door = b[0x24C - 0x154];
    s->ped_p15C = PED_U32(0x15C), s->ped_w170 = PED_U32(0x170), s->ped_w174 = PED_U32(0x174);
    s->ped_hp = (int16_t)(b[0x216 - 0x154] | b[0x217 - 0x154] << 8);
    s->ped_w238 = (int)PED_U32(0x238), s->ped_w240 = (int)PED_U32(0x240);
    s->ped_pst = (int)PED_U32(0x278), s->ped_psub = (int)PED_U32(0x27C);
#undef PED_U32
    uint8_t c[0x72 - 0x0C];
    if (!guest_read(own + 0x0C, c, sizeof c)) {
        s->ped_event = (int)rd32(c), s->ped_sub = (int)rd32(c + 4);
        s->ped_frame = c[0x68 - 0x0C], s->ped_ticks = c[0x70 - 0x0C], s->ped_per = c[0x71 - 0x0C];
    }
}

static void ped_stage2(const v3d_sprite_t *s, v3d_ped_t *p) {
    p->frame = s->ped_frame, p->ticks = s->ped_ticks, p->per = s->ped_per, p->event = s->ped_event, p->sub = s->ped_sub;
    p->pst = s->ped_pst, p->psub = s->ped_psub, p->hp = s->ped_hp, p->w238 = s->ped_w238, p->w240 = s->ped_w240;
    p->car = 0, p->door = -1, p->car_ok = 0, p->car_heading = 0, p->door_rx = p->door_ry = 0, p->door_pt_ok = 0;
    p->ndoors = 0, p->weapon = -3;
    memset(p->car_pos, 0, sizeof p->car_pos);
    if (!s->ped) return;
    p->weapon = p2_weapon((uint32_t)s->ped_w238, s->ped_p15C, s->ped_in_car, s->ped_flags, s->ped_w170, s->ped_w174);
    if (s->ped_car154) p->car = s->ped_car154, p->door = s->ped_door;
    else if (s->anim_state == 6 || s->anim_state == 7 || s->anim_state == 9)
        for (int i = 0; i < g_nspr && !p->car; i++)
            for (int d = 0; g_spr[i].kind == K_CAR && g_spr[i].car && d < 4 && !p->car; d++)
                if (g_spr[i].car_door_user[d] == s->ped) p->car = g_spr[i].car, p->door = d;
    if (!p->car) return;
    float xy[2], h;
    if (!p2_car_place(p->car, xy, &h))
        p->car_pos[0] = xy[0], p->car_pos[1] = xy[1], p->car_pos[2] = s->ped_pos[2], p->car_heading = h, p->car_ok = 1;
    int8_t rx[4], ry[4];
    int n = p->door >= 0 ? cari_doors(car_model_of(p->car), rx, ry) : -1;
    if (p->door >= 0 && p->door < n) p->door_rx = rx[p->door], p->door_ry = ry[p->door], p->door_pt_ok = 1;
    for (int i = 0; i < n; i++) p->doors_rx[i] = rx[i], p->doors_ry[i] = ry[i];
    p->ndoors = n > 0 ? n : 0;
}

static void seated_walk(void) {
    static uint32_t last16 = 0xFFFFFFFFu;
    static int last_level = -2;
    uint32_t t16 = TICK16(), pool = 0, ped = 0;
    if (t16 == last16 && g_level == last_level) return;
    last16 = t16, last_level = g_level, g_seated_n = 0;
    if (guest_read(P2_POOL_VA, &pool, 4) || !pool || guest_read(pool + 4, &ped, 4)) return;
    for (int steps = 0; ped && steps < P2_MAX; steps++) {
        uint8_t b[0x270 - 0x160];
        if (guest_read(ped + 0x160, b, sizeof b)) break;
        uint32_t car = rd32(b + (0x16C - 0x160));
        if (car) g_seated[g_seated_n++] = (seated_rec_t){ ped, car, b[0x244 - 0x160], (int)rd32(b + (0x26C - 0x160)), b[0x24C - 0x160] };
        ped = rd32(b);
    }
}

static int seated_of_car(uint32_t car, uint32_t driver, uint32_t out_ped[], int out_door[], int cap) {
    int n = 0;
    seated_walk();
    if (!car || cap <= 0) return 0;
    for (int i = 0; i < g_seated_n && n < cap; i++) {
        if (g_seated[i].car != car || g_seated[i].ped == driver) continue;
        out_ped[n] = g_seated[i].ped, out_door[n] = g_seated[i].door, n++;
    }
    return n;
}
static const seated_rec_t *seated_find(uint32_t ped) {
    for (int i = 0; ped && i < g_seated_n; i++) if (g_seated[i].ped == ped) return &g_seated[i];
    return NULL;
}
static int ped_has_sprite(uint32_t ped) {
    for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_PED && g_spr[i].ped == ped) return 1;
    return 0;
}

static void seated_draw(vkh_cmd_t *cmd, const v3d_sprite_t *s, int i, uint32_t me) {
    uint32_t ped[CREW_CAP];
    int door[CREW_CAP], pref[CREW_CAP], seat[CREW_CAP], got = 0;
    if (!s->car) return;
    int n = seated_of_car(s->car, s->car_driver, ped, door, CREW_CAP);
    if (!s->car_driver && !n) return;
    v3d_car_pose_t pose;
    int posed = gta2_view3d_cars_pose(s->car, &pose);
    if (posed) {
        int8_t rx[4], ry[4];
        int nd = s->key >= 0 && s->key < 256 ? cari_doors(s->key, rx, ry) : -1;
        for (int k = 0; k < n; k++) pref[k] = g3pc_seat_of_door(g3pc_door_map(nd > 0 ? nd : 0, rx, ry, door[k]));
        got = g3pc_passenger_seats(ped, pref, n, pose.flip ? pose.model->has_frontseat : pose.model->has_backseat, seat);
    }
    v3d_seated_t q;
    memset(&q, 0, sizeof q);
    q.car = s->car, q.key = s->car;
    memcpy(q.shade, g_shade0[i], sizeof q.shade), q.alpha = g_fade[i];
    if (s->car_driver && !ped_has_sprite(s->car_driver)) {
        const seated_rec_t *r = seated_find(s->car_driver);
        uint32_t own = 0;
        int ok = 1;
        q.ped = s->car_driver, q.seat = G3PC_SEAT_DRIVER, q.is_player = q.ped == me, q.remap = 255, q.set = 0, q.pref_door = 0;
        if (posed && r) own = r->car, q.remap = r->remap, q.set = r->set, q.pref_door = r->door;
        else if (posed) {
            uint8_t b[0x270 - 0x16C];
            ok = !guest_read(q.ped + 0x16C, b, sizeof b);
            if (ok) {
                own = rd32(b);
                q.remap = b[0x244 - 0x16C], q.pref_door = b[0x24C - 0x16C];
                q.set = (int)rd32(b + (0x26C - 0x16C));
            }
        }
        q.key = g3pc_seated_key(q.ped, own, s->car);
        if (ok) gta2_view3d_peds_seated_vk(cmd, &q);
    }
    for (int k = 0; k < n; k++) {
        if (ped_has_sprite(ped[k])) continue;
        const seated_rec_t *r = seated_find(ped[k]);
        q.ped = ped[k], q.key = g3pc_seated_key(ped[k], s->car, s->car), q.is_player = ped[k] == me;
        q.remap = r ? r->remap : 255, q.set = r ? r->set : 0, q.pref_door = door[k];
        q.seat = !posed ? V3D_SEAT_NONE : seat[k] >= 0 ? seat[k] : got == 3 ? V3D_SEAT_PAST : V3D_SEAT_NONE;
        gta2_view3d_peds_seated_vk(cmd, &q);
    }
}

static void fx_level_update(void) {
    uint32_t mgr = 0;
    if (guest_read(OBJMGR_VA, &mgr, 4)) mgr = 0;
    uint32_t key[3] = { mgr, g_dmap_va, (uint32_t)g_level };
    if (g_fx_base > 0 && !memcmp(key, g_fx_key, sizeof key)) return;
    if (memcmp(key, g_fx_key, sizeof key)) g_fx_reset = 1;
    memcpy(g_fx_key, key, sizeof key);
    g_fx_base = -1, g_flame0 = -1, g_flame_n = 0;
    uint16_t base = 0;
    if (!mgr || guest_read(mgr + FX_BASE_OFF, &base, 2) || !base) return;
    g_fx_base = base;
    uint32_t info = 0;
    uint16_t f0 = 0;
    uint8_t n = 0;
    if (!guest_read(mgr + OBJ_INFO_OFF + FLAME_KIND * 4, &info, 4) && info &&
        !guest_read(info + 0x1E, &f0, 2) && !guest_read(info + 0x6C, &n, 1))
        g_flame0 = f0, g_flame_n = (n >= 1 && n <= 64) ? n : 8;
}

static void marks_level_update(void) {
    if (g_tgt_read && !memcmp(g_tgt_key, g_fx_key, sizeof g_tgt_key)) return;
    memcpy(g_tgt_key, g_fx_key, sizeof g_tgt_key), g_tgt_read = 1;
    uint32_t dest[V3D_TGT_KINDS];
    g_tgt_cls_ok = guest_read(V3D_TGT_TABLE_VA, dest, sizeof dest) == 0;
    v3d_tgt_classes(dest, g_tgt_cls_ok, g_tgt_cls);
}

static int marks_class(uint32_t tg) {
    return g_tgt_cls_ok ? v3d_tgt_class(g_tgt_cls, MEM32(tg + 0x10)) : V3D_TGT_UNKNOWN;
}

static void fx_read(uint32_t spr, uint32_t type, v3d_sprite_t *s) {
    s->fx_rel = -1, s->flame = 0, s->car_damage = 0, s->car_stage = 0, s->car_a9 = 0, s->car_deltas = 0;
    if (type == 8 || type == 4) {
        int f = MEM16(spr + 0x22);
        if (type == 8 && g_fx_base > 0 && f >= g_fx_base) s->fx_rel = f - g_fx_base;
        if (type == 4 && g_flame0 >= 0 && f >= g_flame0 && f < g_flame0 + g_flame_n) s->flame = (uint8_t)(1 + f - g_flame0);
    } else if (type == 2 && s->car) {
        uint8_t c[0xAA - 0x74];
        if (!guest_read(s->car + 0x74, c, sizeof c))
            s->car_damage = (uint16_t)(c[0] | c[1] << 8), s->car_stage = c[0x8C - 0x74], s->car_a9 = c[0xA9 - 0x74];
        uint8_t dl[4];
        if (!guest_read(s->car + 8, dl, sizeof dl)) s->car_deltas = rd32(dl);
    }
}

static void obj_read(uint32_t spr, uint32_t type, v3d_sprite_t *s) {
    uint32_t obj = 0, owner = 0, kind = 0;
    uint16_t fr = 0;
    s->obj = 0, s->obj_model = s->obj_frame = -1;
    if (type != 4 && type != 5) return;
    if (guest_read(spr + 8, &obj, 4) || !obj || guest_read(obj + 4, &owner, 4) || owner != spr ||
        guest_read(obj + 0x18, &kind, 4) || kind > 0xFFFF) return;
    s->obj = obj, s->obj_model = (int)kind;
    if (kind == V3D_SIGNAL_LAMP_KIND && !guest_read(spr + 0x22, &fr, 2)) s->obj_frame = fr;
}

/* ---- Sprites draw ---- */

static v3d_svert_t *sv_room(size_t n) {
    if (n <= g_sv_cap) return g_sv;
    free(g_sv);
    g_sv_cap = n + n / 2 + 64;
    g_sv = malloc(sizeof *g_sv * g_sv_cap);
    if (!g_sv) g_sv_cap = 0;
    return g_sv;
}
static void rect_of(const uint16_t a[4], float r[4]) {
    r[0] = ((float)a[0] + 0.5f) / ATLAS, r[1] = ((float)a[1] + 0.5f) / ATLAS;
    r[2] = ((float)(a[0] + a[2]) - 0.5f) / ATLAS, r[3] = ((float)(a[1] + a[3]) - 0.5f) / ATLAS;
}
static int over_geom(v3d_svert_t *o, const v3d_sprite_t *s, float h, float lift, uint32_t info) {
    if (!(s->flags & V3D_OVERLAID)) return 0;
    float c[4][3], rect[4];
    for (int k = 0; k < 4; k++) c[k][0] = s->corner[k][0], c[k][1] = s->corner[k][1], c[k][2] = s->corner[k][2] + h + lift;
    rect_of(s->over_rect, rect);
    return v3d_spr_box(o, c, 0, s->over_uv, rect, s->over_shade, 0, info);
}
static int decal_geom(v3d_svert_t *o, const v3d_sprite_t *s) {
    float rect[4], c[4][3], g;
    rect_of(s->atlas_rect, rect);
    for (int k = 0; k < 4; k++) {
        c[k][0] = s->corner[k][0], c[k][1] = s->corner[k][1];
        c[k][2] = (g_map_live && v3d_ground_z(&g_map, c[k][0], c[k][1], s->pos[2], &g) == 0 ? g : s->corner[k][2]) + DECAL_LIFT;
    }
    return v3d_spr_box(o, c, 0, s->uv, rect, s->shade, 0, 0);
}
static int spr_geom(v3d_svert_t *o, const v3d_sprite_t *s, const float right[2]) {
    float rect[4], c[4][3], uv[4][2];
    if (s->decal) return decal_geom(o, s);
    rect_of(s->atlas_rect, rect);
    v3d_spr_part(s->corner, s->uv, s->part, c, uv);
    if (s->kind == K_CAR) {
        int n = v3d_spr_box(o, c, V3D_CAR_HEIGHT, uv, rect, s->shade, SIDE_BORDER, 0);
        return n + over_geom(o + n, s, V3D_CAR_HEIGHT, 0.005f, 0);
    }
    float w = (s->part[2] - s->part[0]) * (float)s->atlas_rect[2] / V3D_PX_PER_BLOCK;
    float h = (s->part[3] - s->part[1]) * (float)s->atlas_rect[3] / V3D_PX_PER_BLOCK;
    return v3d_spr_billboard(o, s->pos, w, h, right, (s->flags & V3D_MIRRORED) != 0, uv, rect, s->shade, 0);
}
static int spr_solid(const v3d_sprite_t *s) { return !s->blend || (s->blend == (5 | 6 << 8) && s->shade[3] >= 0.999f); }
static int spr_far_first(const void *a, const void *b) {
    float x = ((const spr_far_t *)a)->d, y = ((const spr_far_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* The game's live area, as the Mac's view (gta2_view3d.m, fade_sprites, where it was measured): GTA2 makes its cars and
 * people just outside its own view rectangle and removes them a little further out, and this view sees past it, so a
 * car or a ped fades in where the game makes it and out toward where the game removes it (v3d_live_fade, shared).
 * GTA2_3D_LIVE_FADE=0 (env.txt) leaves it out, a measurement lever. */
static int live_fade_on(void) {
    static int on = -1;
    if (on < 0) on = !(getenv("GTA2_3D_LIVE_FADE") && !strcmp(getenv("GTA2_3D_LIVE_FADE"), "0"));
    return on;
}
static float live_alpha(const v3d_sprite_t *s) {
    if ((s->kind != K_CAR && s->kind != K_PED) || !g_draw_rect_ok || !live_fade_on()) return 1.0f;
    return v3d_live_fade(&g_appear, s->kind == K_CAR ? V3D_LIVE_CAR : V3D_LIVE_PED, s->va, g_game_view, s->pos[0], s->pos[1], g_game_t);
}
static void fade_sprites(const float eye[3]) {
    float fx = g_cam.look[0] - eye[0], fy = g_cam.look[1] - eye[1];
    if (hypotf(fx, fy) < 1e-3f) fx = sinf(g_cam.yaw), fy = -cosf(g_cam.yaw);
    v3d_appear_frame(&g_appear);
    for (int i = 0; i < g_nspr; i++) {
        v3d_sprite_t *s = &g_spr[i];
        float a = g_draw_rect_ok ? v3d_fade_alpha(g_draw_rect, s->pos[0], s->pos[1], fx, fy, FADE_BAND) : 1.0f;
        a = fminf(a, live_alpha(s));
        g_fade[i] = a;
        memcpy(g_shade0[i], s->shade, sizeof g_shade0[i]);
        if (a >= 1.0f) continue;
        if (!s->blend || s->blend == (5 | 6 << 8)) s->blend = 5 | 6 << 8, s->shade[3] *= a, s->over_shade[3] *= a;
        else for (int k = 0; k < 4; k++) s->shade[k] *= a, s->over_shade[k] *= a;
    }
}

static int car_model(vkh_cmd_t *cmd, const v3d_sprite_t *s) {
    v3d_car_t c;
    float uv[4][2];
    memset(&c, 0, sizeof c);
    v3d_spr_part(s->corner, s->uv, s->part, c.corner, uv);
    c.car = s->car, c.key = s->key;
    for (int k = 0; k < 3; k++) c.shade[k] = s->shade[k];
    c.alpha = s->blend == (5 | 6 << 8) ? s->shade[3] : 1.0f;
    memcpy(c.roof, s->roof, sizeof c.roof), c.roof_ok = s->roof_ok;
    c.damage = s->car_damage, c.stage = s->car_stage, c.wreck_countdown = s->car_a9, c.deltas = s->car_deltas;
    memcpy(c.door_frame, s->car_door_frame, sizeof c.door_frame), c.driver = s->car_driver;
    memcpy(c.cari, s->cari, sizeof c.cari), c.sprite = s->car_sprite;
    memcpy(c.part, s->part, sizeof c.part), c.part_ok = s->part_ok;
    int nd = s->key >= 0 && s->key < 256 ? cari_doors(s->key, c.door_rx, c.door_ry) : -1;
    c.ndoors = nd > 0 ? nd : 0;
    return gta2_view3d_cars_draw_vk(cmd, &c);
}

static int ped_model(vkh_cmd_t *cmd, const v3d_sprite_t *s, int i, uint32_t me) {
    v3d_ped_t p;
    p.ped = s->ped, p.remap = s->remap, p.set = s->ped_set, p.is_player = s->ped && s->ped == me;
    p.state = s->anim_state, p.flags = s->ped_flags, p.in_car = s->ped_in_car;
    memcpy(p.pos, s->pos, sizeof p.pos), memcpy(p.tick_pos, s->ped_pos, sizeof p.tick_pos);
    p.heading = s->heading;
    memcpy(p.shade, g_shade0[i], sizeof p.shade);
    p.alpha = g_fade[i];
    ped_stage2(s, &p);
    return gta2_view3d_peds_draw_vk(cmd, &p);
}

static int fx_take(const v3d_sprite_t *s, int i, const float eye[3]) {
    v3d_fx_sprite_t f;
    f.rel = s->fx_rel, f.flame = s->flame, f.bullet = s->bullet;
    memcpy(f.pos, s->pos, sizeof f.pos);
    f.w = hypotf(s->corner[1][0] - s->corner[0][0], s->corner[1][1] - s->corner[0][1]);
    f.h = hypotf(s->corner[3][0] - s->corner[0][0], s->corner[3][1] - s->corner[0][1]);
    f.px_w = (float)s->atlas_rect[2], f.px_h = (float)s->atlas_rect[3];
    memcpy(f.shade, g_shade0[i], sizeof f.shade);
    f.fade = g_fade[i];
    f.d = hypotf(hypotf(s->pos[0] - eye[0], s->pos[1] - eye[1]), s->pos[2] - eye[2]);
    f.addr = s->va;
    g3sh_axis(s->corner, f.axis, &f.len, &f.wid);
    f.tick = g_game_n;
    return gta2_view3d_fx_sprite(&f);
}

static void spr_bind(vkh_cmd_t *cmd, VkBuffer vb, VkDeviceSize vboff, const v3d_vk_uni_t *u) {
    VkSampler smp = vkh_sampler(g_spr_bilinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_vertices(cmd, vb, vboff);
    v3d_vk_bind_ubo(cmd, 0, u, sizeof *u);
    vkh_set_tex(cmd, 1, g_atlas, smp);
}

static void draw_sprites(vkh_cmd_t *cmd, const float view[16], const float eye[3], const v3d_vk_uni_t *u, double game_t) {
    if (!g_nspr || !g_atlas) {
        gta2_view3d_shadow_frame_vk(cmd, u, sizeof *u, g_map_live ? &g_map : NULL);
        gta2_view3d_night_ground();
        gta2_view3d_shadow_flush_vk(cmd);
        return;
    }
    float right[2] = { view[0], view[4] }, rl = hypotf(right[0], right[1]);
    if (rl < 1e-4f) right[0] = 1, right[1] = 0;
    else right[0] /= rl, right[1] /= rl;
    fade_sprites(eye);
    static uint8_t model[MAX_SPRITES];
    memset(model, 0, sizeof model);
    int cars = gta2_view3d_cars_frame_vk(cmd, u, sizeof *u, view, game_t, g_map_live ? &g_map : NULL);
    int shadows = gta2_view3d_shadow_frame_vk(cmd, u, sizeof *u, g_map_live ? &g_map : NULL);
    int reset = g_fx_reset;
    if (reset) g_fx_t0 = game_t, g_fx_reset = 0;
    int fx = gta2_view3d_fx_frame_vk(cmd, u, sizeof *u, view, (float)(game_t - g_fx_t0), reset);
    int peds = gta2_view3d_peds_frame_vk(cmd, u, sizeof *u, game_t, (uint64_t)g_game_n, reset);
    if (cars) for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_CAR) model[i] = (uint8_t)car_model(cmd, &g_spr[i]);
    if (peds) {
        uint32_t player = player_of(), me = 0;
        if (player && guest_read(player + 0x2C4, &me, 4)) me = 0;
        for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_PED) model[i] = (uint8_t)ped_model(cmd, &g_spr[i], i, me);
        for (int i = 0; i < g_nspr; i++) if (g_spr[i].kind == K_CAR) seated_draw(cmd, &g_spr[i], i, me);
    }
    if (fx) {
        static g3sh_ped_t shooters[V3D_FX_PEDS];
        int nshoot = 0;
        for (int i = 0; peds && i < g_nspr; i++) {
            if (g_spr[i].kind != K_PED || !model[i] || !g_spr[i].ped) continue;
            if (nshoot < V3D_FX_PEDS) shooters[nshoot].ped = g_spr[i].ped, memcpy(shooters[nshoot].pos, g_spr[i].pos, sizeof shooters[0].pos);
            nshoot++;
        }
        gta2_view3d_fx_peds(shooters, nshoot);
    }
    for (int i = 0; i < g_nspr; i++) g_spr[i].decal = 0;
    if (gta2_view3d_props_objects_begin(u, sizeof *u, g_map_live ? &g_map : NULL)) {
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            if (model[i] || s->kind != K_OBJECT || !s->obj || s->obj_model < 0 || s->obj_model == V3D_SIGNAL_LAMP_KIND || s->flame || s->bullet)
                continue;
            v3d_obj_t o = {
                s->obj, s->obj_model, { s->pos[0], s->pos[1], s->pos[2] }, s->heading, g_fade[i],
                { (s->part[2] - s->part[0]) * (float)s->atlas_rect[2] / V3D_PX_PER_BLOCK,
                  (s->part[3] - s->part[1]) * (float)s->atlas_rect[3] / V3D_PX_PER_BLOCK },
                { g_shade0[i][0], g_shade0[i][1], g_shade0[i][2] }
            };
            int r = gta2_view3d_props_object_vk(cmd, &o);
            s->decal = r == 2;
            if (r != 2) model[i] = (uint8_t)r;
        }
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            float at[3];
            if (model[i] || s->kind != K_OBJECT || !s->obj || s->obj_model != V3D_SIGNAL_LAMP_KIND) continue;
            v3d_lamp_t l = { { s->pos[0], s->pos[1], s->pos[2] }, s->heading, s->obj_frame,
                             { s->roof[0], s->roof[1], s->roof[2] }, s->roof_ok, g_fade[i] };
            int r = gta2_view3d_props_signal_lamp_vk(cmd, &l, at);
            if (r == 2) model[i] = 1, gta2_view3d_night_signal(at, l.frame, l.alpha);
            else if (r == 1) memcpy(s->pos, at, sizeof at);
        }
    }
    /* GTA2's tyre marks as strips on the ground with "3D effects", the card kept when a strip cannot be drawn (as the
     * Mac's gta2_view3d.m draw_sprites; gta2_view3d_shadow_skid) */
    if (gta_menu_gta2_fx3d()) {
        for (int i = 0; i < g_nspr; i++) {
            v3d_sprite_t *s = &g_spr[i];
            int sk = !model[i] && s->kind == K_OBJECT && s->obj && s->obj_model >= 0 ? v3d_skid_kind(s->obj_model) : V3D_SKID_NONE;
            if (!sk) continue;
            float axis[3], len = 0, wid = 0, rgb[3], alpha = 0;
            int ok = g3sh_axis(s->corner, axis, &len, &wid) == 0;
            float heading = ok ? atan2f(axis[0], -axis[1]) : s->heading;
            float cx = 0.25f * (s->corner[0][0] + s->corner[1][0] + s->corner[2][0] + s->corner[3][0]);
            float cy = 0.25f * (s->corner[0][1] + s->corner[1][1] + s->corner[2][1] + s->corner[3][1]);
            v3d_skid_style(sk, rgb, &alpha);
            if (gta2_view3d_shadow_skid(cx, cy, s->pos[2], heading, fmaxf(len * 0.56f, 0.055f), fmaxf(wid * 0.68f, 0.042f), rgb,
                                        alpha * g_fade[i]))
                model[i] = 1;
        }
    }
    gta2_view3d_night_ground();
    gta2_view3d_shadow_flush_vk(cmd);
    if (fx)
        for (int i = 0; i < g_nspr; i++)
            if (!model[i] && (g_spr[i].fx_rel >= 0 || g_spr[i].flame || g_spr[i].bullet))
                model[i] = (uint8_t)fx_take(&g_spr[i], i, eye);

    int ncar = 0;
    for (int i = 0; i < g_nspr; i++) ncar += g_spr[i].kind == K_CAR;
    v3d_svert_t *o = sv_room((size_t)g_nspr * SPR_VERTS + (size_t)ncar * 6), *p = o;
    if (!o) goto cars_end;
    static spr_far_t far[MAX_SPRITES];
    static int start[MAX_SPRITES + 1];
    int nb = 0;
    for (int i = 0; i < g_nspr; i++)
        if (model[i]) continue;
        else if (spr_solid(&g_spr[i])) p += spr_geom(p, &g_spr[i], right);
        else far[nb].d = hypotf(hypotf(g_spr[i].pos[0] - eye[0], g_spr[i].pos[1] - eye[1]), g_spr[i].pos[2] - eye[2]), far[nb++].i = i;
    int nsolid = (int)(p - o);
    for (int i = 0; i < g_nspr; i++)
        if (g_spr[i].kind == K_CAR && !(shadows && model[i])) {
            float c[4][3], uv[4][2], shadow[4] = { 0, 0, 0, 0.35f * g_fade[i] };
            v3d_spr_part(g_spr[i].corner, g_spr[i].uv, g_spr[i].part, c, uv);
            p += v3d_spr_ground(p, c, c[0][2] + 0.01f, SHADOW_GROW, shadow, 0);
        }
    int nshadow = (int)(p - o) - nsolid;
    qsort(far, (size_t)nb, sizeof far[0], spr_far_first);
    for (int k = 0; k < nb; k++) start[k] = (int)(p - o), p += spr_geom(p, &g_spr[far[k].i], right);
    start[nb] = (int)(p - o);
    if (p == o) goto cars_end;

    VkBuffer vb;
    VkDeviceSize vboff;
    size_t bytes = sizeof *o * (size_t)(p - o);
    void *dst = vkh_transient(cmd, bytes, 16, &vb, &vboff);
    if (!dst) goto cars_end;
    memcpy(dst, o, bytes);

    spr_bind(cmd, vb, vboff, u);
    if (nsolid) {
        vkh_set_pipe(cmd, g_pp_spr_solid);
        vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
        vkh_draw(cmd, 0, (uint32_t)nsolid);
    }
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    vkh_pipe_t *sp = nshadow ? spr_blend_pp(5 | 6 << 8) : NULL;
    if (sp) {
        vkh_set_pipe(cmd, sp);
        vkh_draw(cmd, (uint32_t)nsolid, (uint32_t)nshadow);
    }
    gta2_view3d_props_draw_trans_vk(cmd, u, sizeof *u);
    spr_bind(cmd, vb, vboff, u);
    vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
    for (int k = 0; k < nb; k++) {
        vkh_pipe_t *bp = spr_blend_pp(g_spr[far[k].i].blend);
        if (!bp) continue;
        if (cars && gta2_view3d_cars_glass_vk(cmd, far[k].d)) spr_bind(cmd, vb, vboff, u), vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
        if (fx && gta2_view3d_fx_draw_vk(cmd, far[k].d)) spr_bind(cmd, vb, vboff, u), vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
        vkh_set_pipe(cmd, bp);
        vkh_draw(cmd, (uint32_t)start[k], (uint32_t)(start[k + 1] - start[k]));
    }
cars_end:
    gta2_view3d_props_draw_trans_vk(cmd, u, sizeof *u);
    if (peds) gta2_view3d_peds_end();
    if (fx) gta2_view3d_fx_end_vk(cmd);
    if (cars) gta2_view3d_cars_end_vk(cmd);
}

/* ---- Live camera & widened render rect ---- */

static void place_q14(uint32_t at, v3d_place_t *p) {
    p->ok = 1;
    for (int i = 0; i < 3; i++) p->pos[i] = (float)(int32_t)MEM32(at + 4 * (uint32_t)i) / 16384.0f;
}
static void place_of_sprite(uint32_t spr, v3d_place_t *p) {
    if (!spr) return;
    place_q14(spr + 0x14, p);
    p->heading = v3d_heading_of_ang16(MEM16(spr));
}
static void place_of_ped(uint32_t ped, v3d_place_t *on_foot, v3d_place_t *car) {
    if (!ped) return;
    uint32_t phys = MEM32(ped + 0x168), veh = MEM32(ped + 0x16C);
    place_q14(ped + 0x1AC, on_foot);
    on_foot->heading = phys ? v3d_heading_of_ang16(MEM16(phys + 0x40)) : g_cam.yaw;
    if (veh) place_of_sprite(MEM32(veh + 0x50), car);
}
static uint32_t live_read(v3d_live_in_t *in, uint32_t *ped_out, uint32_t *spr_out) {
    memset(in, 0, sizeof *in);
    *ped_out = *spr_out = 0;
    uint32_t player = player_of();
    if (!player) return 0;
    in->mode = (int)MEM32(player + 0x68);
    uint32_t ped = MEM32(player + 0x2C4), aux = player + 0x208, aux_ped = 0, aux_obj = 0;
    if (in->mode == 2 || in->mode == 3) aux_ped = MEM32(aux + 0x34), aux_obj = MEM32(aux + 0x38);
    place_of_ped(ped, &in->ped, &in->car);
    place_of_ped(aux_ped, &in->aux_ped, &in->aux_car);
    if (aux_obj) place_of_sprite(MEM32(aux_obj + 0x50), &in->aux_obj);
    uint32_t rc = player + 0x14C;
    in->centre.ok = 1;
    in->centre.pos[0] = (float)(int32_t)MEM32(rc + 0x98) / 16384.0f;
    in->centre.pos[1] = (float)(int32_t)MEM32(rc + 0x9C) / 16384.0f;
    in->centre.pos[2] = g_cam.have ? g_cam.tgt[2] : 2.0f;
    in->centre.heading = g_cam.yaw;
    v3d_target_t t;
    switch (v3d_pick_target(in, 0, &t)) {
    case V3D_SRC_PED: *ped_out = ped; break;
    case V3D_SRC_AUX_PED: *ped_out = aux_ped; break;
    case V3D_SRC_CAR: *spr_out = MEM32(MEM32(ped + 0x16C) + 0x50); break;
    case V3D_SRC_AUX_CAR: *spr_out = MEM32(MEM32(aux_ped + 0x16C) + 0x50); break;
    case V3D_SRC_AUX_OBJ: *spr_out = MEM32(aux_obj + 0x50); break;
    default: break;
    }
    return player;
}
static void target_note(uint32_t spr, uint32_t type, const float pos[3], float heading) {
    uint32_t own = g_tgt_ped && type == 3 ? MEM32(spr + 8) : 0;
    if (!(g_tgt_spr && spr == g_tgt_spr) && !(own && MEM32(own + 0x7C) == g_tgt_ped)) return;
    memcpy(g_tgt_pos, pos, sizeof g_tgt_pos), g_tgt_head = heading, g_tgt_seen = 1;
}
static void game_time(void) {
    g_game_t = v3d_game_time(&g_gtime, TICK16(), gta2_fps_alpha());
    g_game_n = g_gtime.n;
}
static void live_begin(void) {
    v3d_live_in_t in;
    g_tgt_seen = 0, g_draw_rect_ok = 0;
    uint32_t player = live_read(&in, &g_tgt_ped, &g_tgt_spr);
    game_time();
    if (!player) return;
    uint32_t cam = player + 0x14C;
    v3d_rect_frame_begin(&g_rect, 1, (uint32_t *)(void *)&MEM32(cam), RECT_F,
                         (int32_t)MEM32(0x005E3DC8u), (int32_t)MEM32(0x005E3E30u));
    for (int i = 0; i < 4; i++) g_draw_rect[i] = (float)(int32_t)MEM32(cam + v3d_rect_off[i]) / 16384.0f;
    v3d_rect_game(&g_rect, (uint32_t *)(void *)&MEM32(cam), g_game_view, NULL);   /* the game's own (not widened) */
    g_draw_rect_ok = 1;
}
static void live_end(void) { v3d_rect_frame_end(&g_rect); }
static int solid_cb(void *ctx, float x, float y, float z) { return v3d_solid(ctx, x, y, z); }
static void live_camera(void) {
    v3d_live_in_t in;
    uint32_t ped, spr;
    v3d_target_t t;
    memset(&t, 0, sizeof t);
    live_read(&in, &ped, &spr);
    int src = v3d_pick_target(&in, 0, &t);
    if (src == V3D_SRC_NONE) t.x = g_cam.tgt[0], t.y = g_cam.tgt[1], t.z = g_cam.tgt[2], t.heading = g_cam.yaw;
    float tick_pos[3] = { t.x, t.y, t.z };
    t.speed = v3d_speed_note(&g_speed, TICK16(), src, tick_pos);
    if (g_tgt_seen && ((ped && ped == g_tgt_ped) || (spr && spr == g_tgt_spr))) {
        t.x = g_tgt_pos[0], t.y = g_tgt_pos[1], t.z = g_tgt_pos[2];
        if (spr) t.heading = g_tgt_head;
    }
    double now = g_game_t, dt = g_cam_t >= 0 ? now - g_cam_t : 0;
    if (dt < 0) dt = 0;
    if (dt > 0.25) dt = 0.25;
    int c3 = gta2_controls3d_wanted() && in.mode == 0 && (src == V3D_SRC_PED || src == V3D_SRC_CAR);
    static v3d_cam_in_t ci_held = { .dist = 1 };
    if (c3) {
        v3d_cam_in_t ci;
        if (dt > 0 || !g_cam.have) gta2_controls3d_cam_input(src == V3D_SRC_CAR, &ci), ci_held = ci;
        else { gta2_controls3d_cam_still(); ci = ci_held; ci.d_yaw = ci.d_pitch = 0, ci.centre = ci.set_yaw = 0; }
        v3d_cam_update_gta3(&g_cam, &t, &ci, dt, g_map_live ? solid_cb : NULL, &g_map);
    } else {
        if (gta2_controls3d_wanted()) { v3d_cam_in_t drop; gta2_controls3d_cam_input(src == V3D_SRC_CAR, &drop); }
        g_cam.gta3 = 0;
        v3d_cam_update(&g_cam, &t, dt, g_map_live ? solid_cb : NULL, &g_map);
    }
    g_cam3_ok = c3 && src == V3D_SRC_PED;
    g_cam3_yaw = c3 ? g_cam.base : g_cam.yaw;
    g_tgt_head = t.heading;
    g_cam_t = now;
}

/* ---- Radar map & HUD draw ---- */

static int radar_map_ready(void) { return g_radar_map && g_radar_dirty.ready; }

static void radar_map_free(void) {
    vkh_tex_release(g_radar_map), g_radar_map = NULL;
    vkh_tex_release(g_radar_scratch), g_radar_scratch = NULL;
    vkh_tex_release(g_radar_depth), g_radar_depth = NULL;
    v3d_radar_dirty_all(&g_radar_dirty);
}

static int radar_map_make(void) {
    g_radar_map = vkh_tex_new(V3D_VK_COLOR_FMT, V3D_RADAR_TEX, V3D_RADAR_TEX, 0, VKH_TEX_SAMPLED | VKH_TEX_TRANSFER);
    g_radar_scratch = vkh_tex_new(V3D_VK_COLOR_FMT, V3D_RADAR_SQUARE, V3D_RADAR_SQUARE, 1, VKH_TEX_ATTACHMENT | VKH_TEX_TRANSFER);
    g_radar_depth = vkh_tex_new(V3D_VK_DEPTH_FMT, V3D_RADAR_SQUARE, V3D_RADAR_SQUARE, 1, VKH_TEX_ATTACHMENT | VKH_TEX_TRANSIENT);
    if (!g_radar_map || !g_radar_scratch || !g_radar_depth) { radar_map_free(); g_radar_failed = 1; return -1; }
    v3d_radar_dirty_all(&g_radar_dirty);
    memcpy(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key);
    return 0;
}

static void radar_draw_chunk(vkh_cmd_t *cmd, int ci, const v3d_vk_uni_t *u) {
    const chunk_t *ch = &g_ch[ci];
    if (!ch->vb || !g_tiles) return;
    VkSampler smp = vkh_sampler(g_tile_bilinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 4.0f);
    vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    if (v3d_vk_bind_ubo(cmd, 0, u, sizeof *u) != 0) return;
    if (v3d_vk_bind_ssbo(cmd, 1, g_anim32, sizeof g_anim32) != 0) return;
    vkh_set_tex(cmd, 2, g_tiles, smp);
    const uint32_t n[4] = { ch->nopaque, ch->none, ch->nalpha, ch->nwater };
    uint32_t first = 0;
    for (int a = 0; a < 4; a++) {
        if (n[a]) {
            vkh_set_pipe(cmd, g_pp_city[a == 1 || a == 2]);
            vkh_set_vertices(cmd, vkh_buf_handle(ch->vb), (VkDeviceSize)first * sizeof(v3d_vert_t));
            vkh_draw(cmd, 0, n[a]);
        }
        first += n[a];
    }
}

static void radar_map_update(vkh_cmd_t *cmd) {
    if (!gta_menu_gta2_radar()) { if (g_radar_map) radar_map_free(); return; }
    if (g_radar_failed || !g_tiles) return;
    if (!g_radar_map && radar_map_make() != 0) return;
    if (memcmp(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key)) {
        memcpy(g_radar_tiles_key, g_tiles_key, sizeof g_radar_tiles_key);
        v3d_radar_dirty_all(&g_radar_dirty);
    }
    int take[NCHUNK], n = v3d_radar_dirty_take(&g_radar_dirty, NCHUNK, take);
    if (!n) return;
    vkh_use(cmd, g_tiles, VKH_USE_SAMPLED);
    vkh_attach_t ca = { .tex = g_radar_scratch, .load = VKH_CLEAR, .clear = { 0, 0, 0, 1 }, .store = VKH_LOAD };
    vkh_attach_t da = { .tex = g_radar_depth, .load = VKH_CLEAR, .clear = { 1.0f, 0, 0, 0 }, .store = VKH_DONTCARE };
    for (int drawn = 0; drawn < n; drawn++) {
        int ci = take[drawn], px[4];
        float vp[16], eye[3] = { (float)(ci % 16) * 16 + 8, (float)(ci / 16) * 16 + 8, 8 };
        v3d_radar_chunk_matrix(ci, vp);
        v3d_vk_uni_t u;
        uniforms(&u, vp, eye, 0, 1);
        u.tint[0] = u.tint[1] = u.tint[2] = 1;
        u.tone[0] = u.tone[1] = u.tone[2] = 1, u.fog3[2] = 0;
        memset(u.ao, 0, sizeof u.ao);
        vkh_pass_begin(cmd, &ca, 1, &da);
        radar_draw_chunk(cmd, ci, &u);
        vkh_pass_end(cmd);
        v3d_radar_square(ci, px);
        vkh_copy_tex_at(cmd, g_radar_scratch, g_radar_map, px[0], px[1], V3D_RADAR_SQUARE, V3D_RADAR_SQUARE);
    }
    vkh_tex_mipmaps(cmd, g_radar_map);
}

static int radar_rect(float rect[4]) {
    uint32_t player = g_rect.held ? 0 : player_of();
    if (!g_rect.held && !player) return 0;
    return v3d_rect_game(&g_rect, player ? (uint32_t *)(void *)&MEM32(player + 0x14C) : NULL, rect, NULL);
}

static int radar_setup(vkh_cmd_t *cmd, v3d_radar_t *rad, float W, float H, int hud) {
    float rect[4];
    if (!gta_menu_gta2_radar() || !radar_map_ready() || !hud) return 0;
    if (!gta2_view3d_marks_texture_vk(cmd, G3K_TEX_DISC) ||
        !gta2_view3d_marks_texture_vk(cmd, G3K_TEX_CENTRE) ||
        !gta2_view3d_marks_texture_vk(cmd, G3K_TEX_NORTH)) return 0;
    if (!radar_rect(rect) || !(rect[1] > rect[0])) return 0;
    v3d_radar_layout(rad, W, H, (float)gta2_ui_scale_applied((uint32_t)W, (uint32_t)H));
    rad->range = v3d_radar_range(rect), rad->yaw = g_cam.yaw;
    memcpy(rad->at, g_cam.tgt, sizeof rad->at);
    return 1;
}

/* ---- Mission arrows & radar draw ---- */

static uint32_t arrows_va(void) { uint32_t h = MEM32(HUD_VA); return h ? h + ARROWS_OF_HUD : 0; }
static uint32_t arrow_counter(void) { uint32_t p = MEM32(ARROW_COUNTER_VA); return p ? MEM32(p) : 0; }
static int arrow_shown(uint32_t a) {
    if (!MEM32(a + 0x30 + 0x10) && !MEM32(a + 0x54 + 0x10)) return 0;
    if (!MEM8(a + 0x2D)) return 0;
    if (MEM8(0x00673E2Cu)) {
        uint32_t pl = MEM32(a + 0x30 + 0x0C), ped = pl ? MEM32(pl + 0x2C4) : 0;
        if (ped && (MEM32(ped + 0x21C) & 0x02000000u)) return 0;
    }
    return 1;
}
static void arrow_seen(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c, int role) {
    v3d_arrow_seen_t *s;
    if (role == 0) s = &g_acol[g_arrow_cur].base[g_arrow_phase];
    else if (g_arrow_code >= 1 && g_arrow_code <= 3) s = &g_acol[g_arrow_cur].over;
    else return;
    const surf_t *t = st->tex;
    float rgb[3];
    int n = 0;
    texrect_t r = tex_rect(t, a, b, c);
    if (t->argb && t->argb_gen == t->gen && t->argb_w == t->w && t->argb_h == t->h && r.w > 0 && r.h > 0)
        n = v3d_arrow_dominant(t->argb, t->keyed, t->w, r.x0, r.y0, r.w, r.h, rgb);
    int was = s->key == g_arrow_key ? s->state : 0;
    s->key = g_arrow_key;
    if (n > 0) s->rgb[0] = rgb[0], s->rgb[1] = rgb[1], s->rgb[2] = rgb[2], s->state = 1;
    else if (was == 0) s->state = -1;
}
static int arrow_tri(const void *vst, const void *va, const void *vb, const void *vc) {
    const rstate_t *st = vst;
    int i = g_arrow_cur;
    if (i >= 0 && st->tex && st->tex != g_arrow_tex) {
        int role = g_arrow_tex ? 1 : 0;
        if (g_arrow_role < 2) arrow_seen(st, va, vb, vc, role);
        g_arrow_tex = st->tex, g_arrow_role = role + 1;
    }
    if (i >= 0 && g_arrow_drawn[i]) return 1;
    return g_arrow_prev ? g_arrow_prev(vst, va, vb, vc) : 0;
}

void gta2_view3d_arrows_begin(void) {
    if (!g_frame_on || g_arrow_win) return;
    g_arrow_win = 1, g_arrow_cur = -1, g_arrow_tex = NULL;
    g_arrow_prev = hle_vk_tri_hook;
    hle_vk_tri_hook = arrow_tri;
}
void gta2_view3d_arrow_one(uint32_t a) {
    if (!g_arrow_win) return;
    uint32_t base = arrows_va(), off = a - base;
    g_arrow_cur = base && off % ARROW_BYTES == 0 && off / ARROW_BYTES < V3D_ARROW_N ? (int)(off / ARROW_BYTES) : -1;
    g_arrow_tex = NULL, g_arrow_role = 0;
    g_arrow_code = (int)MEM32(a + 0x20);
    g_arrow_key = v3d_arrow_key(MEM16(a + 0x24), g_arrow_code);
    g_arrow_phase = g_arrow_code == 5 && v3d_arrow_flash_on(arrow_counter()) ? 1 : 0;
}
void gta2_view3d_arrows_end(void) {
    if (!g_arrow_win) return;
    g_arrow_win = 0, g_arrow_cur = -1;
    if (hle_vk_tri_hook == arrow_tri) hle_vk_tri_hook = g_arrow_prev;
    g_arrow_prev = NULL;
}

static void clip_uniforms(v3d_vk_uni_t *o, const v3d_vk_uni_t *u) {
    *o = *u;
    memset(o->vp, 0, sizeof o->vp), o->vp[0] = o->vp[5] = o->vp[10] = o->vp[15] = 1;
    o->fog[2] = 0, o->fog3[2] = 0;
    for (int i = 0; i < 4; i++) o->tint[i] = 1, o->tone[i] = 1;
    memset(o->ao, 0, sizeof o->ao);
}

static int radar_draw_vk(vkh_cmd_t *cmd, VkBuffer vb, VkDeviceSize vboff, v3d_svert_t *o_base, size_t first,
                         const v3d_radar_t *rad, const radar_dot_t *dots, int nd, const v3d_vk_uni_t *u) {
    vkh_pipe_t *bp = spr_blend_pp(5 | 6 << 8);
    vkh_tex_t *disc = gta2_view3d_marks_texture_vk(cmd, G3K_TEX_DISC);
    vkh_tex_t *north = gta2_view3d_marks_texture_vk(cmd, G3K_TEX_NORTH);
    vkh_tex_t *centre = gta2_view3d_marks_texture_vk(cmd, G3K_TEX_CENTRE);
    if (!bp || !disc || !north || !centre || !g_radar_map) return 0;
    static const float white[4] = { 1, 1, 1, 1 };
    v3d_svert_t *o = o_base + first;
    int n = 0;
    const int nfan = v3d_radar_fan(o, rad); n += nfan;
    const int ndisc = v3d_radar_disc(o + n, rad, 0); n += ndisc;
    const int d0 = n;
    for (int k = 0; k < nd; k++) {
        float at[2];
        int shape;
        v3d_radar_point(rad, dots[k].p, at, &shape);
        n += v3d_radar_dot(o + n, rad, at, shape, dots[k].rgba);
    }
    const int ndots = n - d0, n0 = n;
    float at[2];
    v3d_radar_north(rad, at);
    n += v3d_radar_icon(o + n, rad, at, V3D_RADAR_ICON * rad->r, 0, white);
    at[0] = rad->cx, at[1] = rad->cy;
    n += v3d_radar_icon(o + n, rad, at, V3D_RADAR_ICON * rad->r, g_tgt_head - g_cam.yaw, white);
    v3d_vk_uni_t ru;
    clip_uniforms(&ru, u);
    VkSampler rsmp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, 1.0f);
    VkSampler lsmp = vkh_sampler(VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
    vkh_set_pipe(cmd, bp);
    vkh_set_depth(cmd, 0, 0, VK_COMPARE_OP_ALWAYS);
    vkh_set_cull(cmd, VK_CULL_MODE_NONE);
    vkh_set_vertices(cmd, vb, vboff);
    if (v3d_vk_bind_ubo(cmd, 0, &ru, sizeof ru) != 0) return 0;
    vkh_set_tex(cmd, 1, g_radar_map, rsmp);
    vkh_draw(cmd, (uint32_t)first, (uint32_t)nfan);
    vkh_set_tex(cmd, 1, disc, lsmp);
    vkh_draw(cmd, (uint32_t)(first + (size_t)nfan), (uint32_t)ndisc);
    if (ndots) vkh_draw(cmd, (uint32_t)(first + (size_t)d0), (uint32_t)ndots);
    vkh_set_tex(cmd, 1, north, lsmp);
    vkh_draw(cmd, (uint32_t)(first + (size_t)n0), 6);
    vkh_set_tex(cmd, 1, centre, lsmp);
    vkh_draw(cmd, (uint32_t)(first + (size_t)n0 + 6), 6);
    return 1;
}

static void draw_arrows(vkh_cmd_t *cmd, const float vp[16], const float view[16], float W, float H, const v3d_vk_uni_t *u) {
    int hud = !MEM8(0x005EAD64u);
    const g3k_cache_t *mk = gta2_view3d_marks_cache();
    int models = (v3d_marks_use(gta_menu_gta2_marks3d(), gta_menu_gta2_radar()) & V3D_MARKS_MODELS) != 0;
    v3d_radar_t rad;
    int radar_ok = radar_setup(cmd, &rad, W, H, hud);
    if (!hud) return;
    uint32_t base = g_atlas ? arrows_va() : 0;
    if (!base && !radar_ok) return;
    const g3c_model_t *am = models && mk && mk->have_arrow && mk->arrow.nparts ? &mk->arrow : NULL;
    int per = V3D_ARROW_VERTS;
    if (am && (int)(am->parts[0].nidx / 3 * 3) > per) per = (int)(am->parts[0].nidx / 3 * 3);
    const g3c_model_t *cm = models && mk && mk->have_cyl && mk->cyl.nparts ? &mk->cyl : NULL;
    vkh_tex_t *ztex = cm ? gta2_view3d_marks_texture_vk(cmd, G3K_TEX_ZONE) : NULL;
    int cyl_ok = cm && ztex;
    int cper = cyl_ok ? (int)(cm->parts[0].nidx / 3 * 3) : 0;
    size_t cbase = (size_t)V3D_ARROW_N * (size_t)(2 * per + V3D_EDGE_VERTS);
    size_t rbase = cbase + (size_t)V3D_ARROW_N * (size_t)cper;
    size_t room = rbase + V3D_RADAR_VERTS + (size_t)V3D_ARROW_N * V3D_RADAR_DOT_VERTS;
    VkBuffer vb;
    VkDeviceSize vboff;
    v3d_svert_t *o = vkh_transient(cmd, sizeof(v3d_svert_t) * room, 16, &vb, &vboff);
    if (!o) return;
    int n3 = 0, ne = 0, nc = 0, nd = 0;
    v3d_svert_t edge[V3D_ARROW_N * V3D_EDGE_VERTS];
    radar_dot_t dots[V3D_ARROW_N];
    uint8_t mark[V3D_ARROW_N] = { 0 };
    float right[2] = { view[0], view[4] }, rl = hypotf(right[0], right[1]);
    if (rl < 1e-4f) right[0] = 1, right[1] = 0;
    else right[0] /= rl, right[1] /= rl;
    uint32_t counter = base ? arrow_counter() : 0;

    for (int i = 0; base && i < V3D_ARROW_N; i++) {
        uint32_t a = base + ARROW_BYTES * (uint32_t)i, tg = MEM32(a + 0x78);
        if (!arrow_shown(a) || !tg || !MEM32(tg + 0x10)) continue;
        float p[3], rgba[4], head[4], clip[4];
        for (int k = 0; k < 3; k++) p[k] = (float)(int32_t)MEM32(tg + 0x14 + 4u * (uint32_t)k) / 16384.0f;
        int code = (int)MEM32(a + 0x20);
        int src = v3d_arrow_colour(&g_acol[i], code, v3d_arrow_key(MEM16(a + 0x24), code), counter, g_game_t, rgba, head);
        if (src == V3D_ARROW_COL_NONE) continue;
        if (rgba[3] <= 0) { g_arrow_drawn[i] = 1; continue; }
        int in = v3d_arrow_in_view(vp, p, clip);
        unsigned plan = v3d_mark_plan(in, marks_class(tg), am != NULL, cyl_ok, radar_ok);
        if (plan & (V3D_MARK_MODEL | V3D_MARK_SIMPLE)) {
            float d = hypotf(hypotf(p[0] - g_cam.eye[0], p[1] - g_cam.eye[1]), p[2] - g_cam.eye[2]);
            float tip[3] = { p[0], p[1], p[2] + v3d_arrow_lift(g_game_t) }, sc = fmaxf(1.0f, d / 20.0f);
            int k = plan & V3D_MARK_MODEL ? v3d_mark_arrow(o + n3, per, am, V3D_MARK_ARROW_TIP, V3D_MARK_HEAD_FRAC, tip, sc,
                                                           v3d_mark_spin(g_game_t), g_cam.eye, rgba, head) : 0;
            if (k > 0) n3 += k;
            else n3 += v3d_arrow_3d(o + n3, tip, sc, right, head, rgba);
            mark[i] = 1;
            if (plan & V3D_MARK_CYLINDER) {
                float gz, foot[3] = { p[0], p[1], 0 };
                if (g_map_live && v3d_ground_z(&g_map, p[0], p[1], p[2], &gz) == 0) {
                    foot[2] = gz;
                    int kc = v3d_mark_cylinder(o + cbase + (size_t)nc, cper, cm, foot, rgba);
                    if (kc > 0) nc += kc;
                }
            }
        } else if (plan & V3D_MARK_EDGE) {
            ne += v3d_arrow_edge(edge + ne, clip, W, H, head, NULL, NULL);
            mark[i] = 2;
        }
        if (plan & V3D_MARK_DOT) {
            memcpy(dots[nd].p, p, sizeof dots[nd].p), memcpy(dots[nd].rgba, head, sizeof dots[nd].rgba);
            nd++;
            if (!mark[i]) mark[i] = 3;
        }
    }
    if (n3 || ne || nc) {
        memcpy(o + n3, o, sizeof o[0] * (size_t)n3);
        for (int k = n3; k < 2 * n3; k++) o[k].col[3] = ARROW_GHOST;
        memcpy(o + 2 * n3, edge, sizeof edge[0] * (size_t)ne);
        v3d_vk_uni_t w = *u, s;
        w.fog[2] = 0, w.fog3[2] = 0, w.tone[0] = w.tone[1] = w.tone[2] = 1;
        memset(w.ao, 0, sizeof w.ao);
        clip_uniforms(&s, u);
        VkSampler nsmp = vkh_sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1.0f);
        vkh_pipe_t *bp = spr_blend_pp(5 | 6 << 8);
        vkh_set_cull(cmd, VK_CULL_MODE_NONE);
        vkh_set_vertices(cmd, vb, vboff);
        vkh_set_tex(cmd, 1, g_atlas, nsmp);
        if (n3) {
            v3d_vk_bind_ubo(cmd, 0, &w, sizeof w);
            if (bp) {
                vkh_set_pipe(cmd, bp);
                vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_GREATER_OR_EQUAL);
                vkh_draw(cmd, (uint32_t)n3, (uint32_t)n3);
            }
            vkh_set_pipe(cmd, g_pp_spr_solid);
            vkh_set_depth(cmd, 1, 1, VK_COMPARE_OP_LESS);
            vkh_draw(cmd, 0, (uint32_t)n3);
            for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 1) g_arrow_drawn[i] = 1;
        }
        if (nc && bp && ztex) {
            v3d_vk_bind_ubo(cmd, 0, &w, sizeof w);
            vkh_set_pipe(cmd, bp);
            vkh_set_depth(cmd, 1, 0, VK_COMPARE_OP_LESS);
            vkh_set_tex(cmd, 1, ztex, nsmp);
            vkh_draw(cmd, (uint32_t)cbase, (uint32_t)nc);
            vkh_set_tex(cmd, 1, g_atlas, nsmp);
        }
        if (ne && bp) {
            v3d_vk_bind_ubo(cmd, 0, &s, sizeof s);
            vkh_set_pipe(cmd, bp);
            vkh_set_depth(cmd, 0, 0, VK_COMPARE_OP_ALWAYS);
            vkh_draw(cmd, (uint32_t)(2 * n3), (uint32_t)ne);
            for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 2) g_arrow_drawn[i] = 1;
        }
    }
    if (radar_ok && radar_draw_vk(cmd, vb, vboff, o, rbase, &rad, dots, nd, u))
        for (int i = 0; i < V3D_ARROW_N; i++) if (mark[i] == 3) g_arrow_drawn[i] = 1;
}

/* ---- Main 3D render pass ---- */

static void city_pass(vkh_cmd_t *cmd, vkh_tex_t *color) {
    int W = vkh_tex_w(color), H = vkh_tex_h(color);
    if (W <= 0 || H <= 0) return;
    live_camera();
    float view[16], proj[16], vp[16];
    v3d_cam_matrices(&g_cam, (float)W / (float)H, FOVY, view, proj);
    mat_mul(proj, view, vp);
    if (!g_depth || vkh_tex_w(g_depth) != W || vkh_tex_h(g_depth) != H) {
        vkh_tex_release(g_depth);
        g_depth = vkh_tex_new(V3D_VK_DEPTH_FMT, W, H, 1, VKH_TEX_ATTACHMENT | VKH_TEX_TRANSIENT);
    }
    gta2_view3d_sky_update(g_game_t, g_scene);
    gta2_view3d_shadow_set_strength(g3s_shadow_strength(gta2_view3d_sky_row(), V3D_SHADOW_STRENGTH));
    v3d_vk_uni_t u;
    v3d_dist_fog(gta_menu_gta2_dist3d(), g_fog);     /* F10's "3D distance", at once */
    uniforms(&u, vp, g_cam.eye, 1, 1);

    /* Ensure textures sampled inside the pass are in SHADER_READ_ONLY_OPTIMAL before vkh_pass_begin. */
    if (g_tiles) vkh_use(cmd, g_tiles, VKH_USE_SAMPLED);
    if (g_atlas) vkh_use(cmd, g_atlas, VKH_USE_SAMPLED);
    if (g_radar_map && radar_map_ready()) vkh_use(cmd, g_radar_map, VKH_USE_SAMPLED);

    vkh_attach_t ca = { .tex = color, .load = VKH_CLEAR, .clear = { u.sky[0], u.sky[1], u.sky[2], 1.0f }, .store = VKH_LOAD };
    vkh_attach_t da = { .tex = g_depth, .load = VKH_CLEAR, .clear = { 1.0f, 0, 0, 0 }, .store = VKH_DONTCARE };
    vkh_pass_begin(cmd, &ca, 1, g_depth ? &da : NULL);
    if (g_depth) {
        gta2_view3d_sky_draw_vk(cmd, vp, view, g_cam.eye);
        const g3s_row_t *sky_row = gta2_view3d_sky_row();
        float corona_bright = sky_row ? fminf(fmaxf(sky_row->c[G3S_SPR_BGHT], 0.0f), 1.0f)
                                      : v3d_corona_bright_ambient(gta2_view3d_sky_light());
        gta2_view3d_corona_frame_vk(cmd, &u, sizeof u, view, corona_bright);
        gta2_view3d_night_frame_vk(cmd, g_cam.eye);
        draw_city(cmd, vp, g_cam.eye, g_fog[1] + 1.0f, &u);
        gta2_view3d_props_draw_vk(cmd, g_cam.eye, &u, sizeof u, g_fog[1]);
        draw_sprites(cmd, view, g_cam.eye, &u, g_game_t);
        gta2_view3d_props_draw_trans_vk(cmd, &u, sizeof u);
        gta2_view3d_corona_flush_vk(cmd);
        gta2_view3d_rain_draw_vk(cmd, &u, sizeof u, view, g_cam.eye, g_cam.tgt, g_map_live ? &g_map : NULL, g_game_t);
        draw_arrows(cmd, vp, view, (float)W, (float)H, &u);
    }
    vkh_pass_end(cmd);
}

void v3d_vk_pass(vkh_cmd_t *c, vkh_tex_t *t) {
    if (!city_ready() || !c || !t) return;
    if (g_tiles_mips) vkh_tex_mipmaps(c, g_tiles), g_tiles_mips = 0;   /* outside a pass, before the first draw with them */
    radar_map_update(c);
    city_pass(c, t);
}

int gta2_view3d_drawn(void) { return g_frame_on && city_ready(); }
int gta2_view3d_cam_yaw(float *yaw) {
    if (!g_cam3_ok || !gta2_view3d_drawn()) return 0;
    *yaw = g_cam3_yaw;
    return 1;
}

static void city_free(void) {
    g_city_live = 0;
    if (g_map_live) map_free();
    free(g_faces), g_faces = NULL, g_faces_cap = 0;
    free(g_verts), g_verts = NULL, g_verts_cap = 0;
    tiles_free();
    radar_map_free();
    vkh_tex_release(g_depth), g_depth = NULL;
    memset(&g_cam, 0, sizeof g_cam), g_cam_t = -1;
    memset(&g_speed, 0, sizeof g_speed);
    free(g_sv), g_sv = NULL, g_sv_cap = 0;
    g_fx_reset = 1;
}

/* ---- Frame lifecycle hooks ---- */

void gta2_view3d_draw_begin(void) {
    hle_vk_tri_hook = NULL, g_phase = 0;
    memset(g_arrow_drawn, 0, sizeof g_arrow_drawn);
    v3d_rect_frame_begin(&g_rect, 0, NULL, 0, 0, 0);
    g_draw_rect_ok = 0, g_tgt_ped = g_tgt_spr = 0, g_tgt_seen = 0;
    g_frame_on = gta2_view3d_on();
    if (!g_frame_on) {
        if (g_atlas && !g_gta2_3d_want) atlas_free();
        if (g_city_live) city_free();
        return;
    }
    if (city_init() != 0) return;
    g_city_live = 1;
    map_update();
    fx_level_update();
    marks_level_update();
    tiles_update();
    if (g_tiles) {
        anim_update();
        float a = gta2_light_ambient();
        for (int i = 0; i < 3; i++) g_sky[i] = k_sky[i] * a;
    }
    tint_take();
    if (!city_ready()) return;
    if (!g_atlas) {
        g_atlas = vkh_tex_new(V3D_VK_COLOR_FMT, ATLAS, ATLAS, 1, VKH_TEX_SAMPLED | VKH_TEX_STORAGE);
        if (!g_atlas) {                              /* tried again each frame: said once */
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] capture: no %dx%d atlas; the world is drawn in 2D\n", ATLAS, ATLAS);
            return;
        }
    }
    g_nspr = 0, g_state = 0, g_ax = g_ay = g_arow = g_full = 0;
    g_phase = 1;
    hle_vk_tri_hook = tri_hook;
    live_begin();
}

void gta2_view3d_draw_end(void) {
    live_end();
    hle_vk_tri_hook = NULL;
    if (!g_phase) return;
    g_phase = 0;
    g_scene = gta2_light_ambient();
    g_state = 0;
    if (g_full) {                                    /* as the Mac's: at most once every 5 s */
        static uint32_t last;
        uint32_t t = hle_ticks_ms();
        if (!last || t - last >= 5000)
            last = t, fprintf(stderr, "[3d] capture: the %dx%d atlas is full; this frame's sprites after the %dth were left out\n",
                              ATLAS, ATLAS, g_nspr);
    }
}

void gta2_view3d_sprite(uint32_t spr) {
    if (!g_phase) return;
    g_state = 0;
    uint32_t type = MEM32(spr + SPR_TYPE);
    memset(&g_pend, 0, sizeof g_pend);
    if (type == 2) {
        g_pend.car = MEM32(spr + 8), g_pend.key = car_key(g_pend.car);
        car_doors_read(g_pend.car, &g_pend);
        car_cari(g_pend.key, g_pend.cari);
        g_pend.car_sprite = car_sprite(g_pend.car);
    }
    if (type == 3) ped_read(spr, &g_pend);
    for (int i = 0; i < 3; i++) g_pend.pos[i] = (float)(int32_t)MEM32(spr + 0x14 + 4 * (uint32_t)i) / 16384.0f;
    g_pend.heading = v3d_heading_of_ang16(MEM16(spr));
    g_pend.kind = kind_of_type(type);
    fx_read(spr, type, &g_pend);
    obj_read(spr, type, &g_pend);
    g_pend.bullet = type == 4 && g3sh_bullet_kind(g_pend.obj_model) ? (uint16_t)g_pend.obj_model : 0;
    g_pend_va = spr;
    target_note(spr, type, g_pend.pos, g_pend.heading);
    g_pend_tex = g_over_tex = NULL, g_body = -1;
    g_state = 1;
}

void gta2_view3d_sprite_end(void) {
    if (g_phase) g_state = 0;
}

void gta2_view3d_shutdown(void) {
    hle_vk_tri_hook = NULL;
}

int v3d_dmap_from_guest(uint32_t dmap_va, v3d_dmap_t *out) {
    if (!dmap_va || !out) return -1;
    uint32_t cw = MEM32(dmap_va + 0x40008), bl = MEM32(dmap_va + 0x4000C);
    if (!cw || !bl) return -1;
    out->base = (const uint32_t *)(const void *)&MEM32(dmap_va);
    out->ncol = MEM32(dmap_va + 0x40000);
    out->nblocks = MEM32(dmap_va + 0x40004);
    out->colwords = (const uint32_t *)(const void *)&MEM32(cw);
    out->blocks = (const uint8_t *)(const void *)&MEM32(bl);
    out->owned = NULL;
    return 0;
}
