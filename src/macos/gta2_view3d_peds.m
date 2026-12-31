/*
 * gta2_view3d_peds.m - GTA2 in 3D: the people drawn with the user's own GTA
 * III ped models and animations. See gta2_view3d_peds.h.
 *
 * What is drawn (the spec's stage 1):
 *  - the model the table picks for the ped (g3p_table_pick: the player is
 *    GTA III's player, the rest by remap and sprite set; a stable pick from
 *    the ped's pointer among a key's models);
 *  - its place is the game's: the sprite's place (blended between ticks by
 *    --fps, as mode A draws the sprite), its feet there: each model's feet
 *    are measured once, posed at its idle clip's first frame (the cache's box
 *    is the bind pose, which lies along +x, not the standing ped); turned to
 *    the sprite's own angle (the ped's heading [ped+0x168]+0x40 at a tick) plus the model's yaw offset
 *    (V3D_PED_YAW, measured with GTA2_3D_CHECK=peds: the heading against the
 *    way the ped moves), scaled by V3D_PED_BLOCKS_PER_UNIT;
 *  - its clip from its speed over the ground (idle, walk, run with
 *    hysteresis), measured on ped+0x1AC between the game's ticks in its
 *    pool slot, played at that speed over the clip's stride (the feet do not
 *    slide; g3p_step clamps the rate to 0.5..2), on the game's time (paused,
 *    it stands), the root's travel dropped (the game moves the ped), a clip
 *    change cross-faded over 0.15 s, walk and run in step;
 *  - the skeleton posed on the CPU (g3p_pose_full), the skin on the GPU:
 *    one palette a ped (setVertexBytes: the 16 bones' skin matrices and the
 *    rigid parts' own, all times the model-to-world), see the shader;
 *  - lit as the cars: prelight + ambient + the cars' sun on the normal,
 *    times the game's light of the ped's sprite, then the city's fog; a ped
 *    fading out at the view's edge cut by the cars' ordered dither.
 *
 * People stage 2, Part A (gta2_view3d_peds.h): each ped goes through one
 * dispatch, in this order: 1. the car states (a door: draw_door; the jacked:
 * draw_jacked), 2. the falls (Part B: draw_fall), 3. the combat (Part C:
 * g3pa_action, drawn by draw_loco with the armed set, the base or upper
 * clip and the weapon in the hand), 4. locomotion (draw_loco: stage 1's
 * clips above; both after a get-up when the ped lay), 5. anything else: the
 * last 3D pose (draw_held), or with none the sprite, both counted by state.
 * Every branch poses through the action layer (g3p_act_step, a pose,
 * g3p_act_finish, or g3p_act_hold for the last known pose) and draws with
 * ped_submit; Part A keeps its memory in the slot's user[0] (U_*), Part B in
 * user[1] (g3pf_mem_t), Part C in user[2] (g3pa_set_note). The seated
 * (gta2_view3d_peds_seated) sit in the GTA III car the cars drew this frame
 * (gta2_view3d_cars_pose), at its scale, with no shadow.
 *
 * Resources: the cache (CPU) is read at start (gta2_main.c) or when the
 * option is turned on, and freed when it is turned off, all on the drawing
 * thread but the start. A model's GPU buffers are made at its first draw and
 * kept, by model, in g_pm; textures likewise. They go when the cache does.
 * Nothing is allocated per frame: the animation states live in a fixed pool
 * (g3p_pool_t), the palette and the draw's constants on the stack.
 */
#import <Metal/Metal.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "win32hle.h"
#include "gta2_peds3d.h"
#include "gta2_peds3d_arms.h"
#include "gta2_peds3d_car.h"
#include "gta2_peds3d_fall.h"
#include "gta2_shots3d.h"
#include "gta2_view3d.h"
#include "gta2_view3d_carfit.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_peds.h"
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_shaders.metal.h"

extern int g_gta2_3d_want;                                        /* gta_menu.c */
int gta_menu_gta2_peds3d(void);                                   /* gta_menu.c: 1 GTA III models, 0 sprites */
const char *gta_menu_gta2_peds3d_dir(char *buf, size_t n);        /* ...the cache folder */
const char *gta_menu_gta2_dir(char *buf, size_t n);               /* ...the ini's folder */

#define AMBIENT 0.55f                                /* the cars' light (gta2_view3d_cars.m) */
#define SUN 0.6f
#define MAX_RIGID 8                                  /* rigid parts a model (GTA III's: head and two hands) */
#define PAL_N (G3P_MAX_BONES + MAX_RIGID)
#define TICKS_PER_S 30                               /* GTA2's world ticks */
/* The model's facing against the ped's heading, radians, added to the heading. GTA III's posed peds face +Y of
 * model space, which v3d_car_matrix's mapping puts on the heading's forward; GTA2_3D_CHECK=peds measures the
 * heading against the way each walking or running ped moves ("[3d] peds check: facing"): see the report. */
#define V3D_PED_YAW 0.0f
/* The weapon in a hand: a fixed rotation after the hand matrix (W_ped * hand * V3D_WEAPON_FIX, 3 rows of 4). The
 * identity: re3 attaches a weapon at the hand's frame as it is (its RpAtomic's frame parented to the hand), until Task 5's
 * captures say otherwise. The weapon's muzzle (weapon.dat's fire offset, in the weapon's model space = re3's hand frame)
 * is taken through this same matrix (muzzle_note), so it follows any change here: apply no inverse to it. */
#define V3D_WEAPON_FIX { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 }
#define FOOT_MIN 0.3f                                /* GTA III units: a foot offset outside these is not a standing ped */
#define FOOT_MAX 2.0f

typedef struct {
    uint32_t first, count;                           /* in the model's index buffer */
    uint32_t tex;
    float rgba[4];
} item_t;
typedef struct {
    int state;                                       /* 0 not made, 1 made, -1 could not be */
    id<MTLBuffer> vb, ib;
    item_t *items;
    int nitems;
    int nrigid;
    int rigid_bone[MAX_RIGID];
    float rigid_m[MAX_RIGID][12];
    const g3p_anim_t *anim[G3P_CLIPS];               /* the group's clips (sprint may be NULL) */
    float dur[G3P_CLIPS], stride[G3P_CLIPS];
    float foot;                                      /* GTA III units from the origin (the waist) down to the feet */
    const g3p_anim_t *fall[G3PF_ROLES];              /* Part B's role clips: the five fixed, FWD and BACK picked for this
                                                       model (g3pf_pick, its idle as the stand); NULL: none, the state holds */
    int8_t fall_face[G3PF_ROLES];                    /* ...each one's end facing (g3pf_end_facing), measured once */
    /* Part C's: each armed set's clips (g3pa_set_clip, else the group's), their durations and strides (set GROUP: the
     * group's, as anim, dur and stride); each combat clip's upper-body mask on this skeleton, in g_arm_anim's order
     * (g3pa_upper_mask; 0 for an upper clip: no upper body for it, said once, counted); 1 when the skeleton has an SRhand */
    const g3p_anim_t *set_anim[G3PA_SETS][G3P_CLIPS];
    float set_dur[G3PA_SETS][G3P_CLIPS], set_stride[G3PA_SETS][G3P_CLIPS];
    uint32_t arm_mask[G3PA_MAX_CLIPS];
    int hand;
    int hand_said;                                   /* "<model> has no SRhand" said (weapon_note) */
} pmodel_t;

static g3p_cache_t g_c;
static g3p_table_t g_t;
static g3p_groups_t g_g;
static int g_open;                                   /* the cache, the table and the groups read */
static int g_failed;                                 /* ...could not be, said; tried again once the option was off */
static int g_want_said = -1;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static pmodel_t *g_pm;
static id<MTLTexture> *g_tex;
static int8_t *g_tex_state;                          /* 0 not made, 1 made, -1 could not be */
static int16_t g_name_model[G3P_TABLE_NAMES];        /* the table's name i: -2 not looked up, -1 not in the cache, else the model */
static g3p_pool_t g_pool;
static const g3p_anim_t *g_car_anim[G3PC_CLIPS][2];  /* Part A's clips by side (g3pc_clip_name), looked up when the cache
                                                       opens; NULL: the cache lacks it (said once), its state keeps the sprite */
static const char *g_arm_name[G3PA_MAX_CLIPS];       /* Part C's clips (g3pa_clip_names: the upper clips, the punch's base,
                                                       the sets' clips) ... */
static const g3p_anim_t *g_arm_anim[G3PA_MAX_CLIPS]; /* ... looked up when the cache opens; NULL: the cache lacks it (said
                                                       once): the group's clip drawn for a set's, no layer for an upper */
static int g_arm_n;
static id<MTLRenderPipelineState> g_pp;
static id<MTLDepthStencilState> g_ds;
static id<MTLSamplerState> g_smp;
static id<MTLTexture> g_white;
static int g_gpu;                                    /* 1 made, -1 could not be */

/* The frame's state. */
static int g_frame_ok, g_bound;
static uint8_t g_u[256];
static size_t g_ulen;
static double g_prev_t;
static int g_have_t;
static float g_dt;
static uint64_t g_tick;
/* The frame's muzzles (gta2_view3d_peds_muzzle): a weapon drawn in a hand notes its ped's, emptied each frame. */
typedef struct { uint32_t ped; float pos[3], dir[3]; } muzzle_t;
static muzzle_t g_muzzle[V3D_MUZZLES];
static int g_nmuzzle;

/* The 5 s line's counts. */
static uint32_t g_rep_t0;
static uint64_t g_rep_frames, g_n_model, g_n_state[V3D_PED_STATES + 1], g_n_hidden, g_n_car, g_n_nokey, g_n_missing, g_n_nogpu,
    g_n_full, g_n_unread;
/* ...people stage 2, Part A: the models at a door (on the 3D car, at the GTA2 door point), the jacked, the held poses; the
 * sprites for a missing clip or no scale; the seated drawn (drivers, passengers, of them shuffling) and not (no seat,
 * past 3, the car not a model, no model or clip for the ped) */
static uint64_t g_n_door3d, g_n_doorfb, g_n_jacked, g_n_hold, g_n_clipmiss, g_n_noscale, g_n_seat_drv, g_n_seat_pas,
    g_n_shuffle, g_n_seat_none, g_n_seat_past, g_n_seat_nocar, g_n_seat_nomodel;
/* ...Part B: the models lying (of them dead: g3pf_dead), falling (knocked down, diving, burning, falling), getting up;
 * a fall state held because its model or the cache has no clip for the role; an unnamed state (or a fall frame with
 * the game's clock unread) held at the last 3D pose, by state; and with no pose to hold, the sprite, by state */
static uint64_t g_n_lying, g_n_dead, g_n_falling, g_n_getup, g_n_nofall, g_n_held[V3D_PED_STATES + 1],
    g_n_nopose[V3D_PED_STATES + 1];
/* ...Part C: the models with a weapon in the hand (armed: drawn or not), of the combat drawn the weapon's clip looped
 * (a gun aimed and fired: one drawing; a bat raised), the punches and the throws; the weapons drawn, and not by reason
 * (G3PA_W_*); the armed peds whose GTA2 weapon type has no GTA III model; a combat clip the cache lacks (no layer, or
 * the group's clips under it); an upper clip that moves none of the model's upper body (no Smid, or no track under it:
 * no layer) */
static uint64_t g_n_armed, g_n_wclip, g_n_punch, g_n_throw, g_n_wdrawn, g_n_wnot[G3PA_W_REASONS], g_n_wunknown, g_n_armclip,
    g_n_noupper;
/* ...the shots (6b): the weapons drawn with no muzzle point (a cache converted before it), and the muzzles past
 * V3D_MUZZLES a frame (not noted: their flash stays at GTA2's place) */
static uint64_t g_n_nomuzzle, g_n_muzzle_lost;

/* Part A's memory in a slot's user[0] (a slot reset zeroes it): */
#define U_PULLED 0x01u       /* the ped pulled a driver out (a pull-out seen in state 6 or 9): state 6's get-in follows one */
#define U_RHS 0x02u          /* its last door was on the model's right (RHS) */
#define U_SEAT_SHIFT 2       /* bits 2..4: its last seat (the model's G3PC_SEAT_*) + 1; 0 none */
#define U_SHUFFLED 0x20u     /* seated as the driver after a right door: CAR_shuffle_RHS has played */
#define U_SEATED 0x40u       /* seated on its last frame */
#define U_ST18 0x80u         /* in state 18 on its last frame (hidden, transitional: a ped created at a jack, the trace) */
#define U_JACKED 0x100u      /* thrown out of its car: state 8 plays car_jackedLHS */

/* ---- the cache ---- */

static void gpu_models_free(void) {
    for (uint32_t i = 0; g_pm && i < g_c.nmodels; i++) {
        [g_pm[i].vb release], [g_pm[i].ib release];
        free(g_pm[i].items);
    }
    free(g_pm), g_pm = NULL;
    for (uint32_t i = 0; g_tex && i < g_c.ntextures; i++) [g_tex[i] release];
    free(g_tex), g_tex = NULL;
    free(g_tex_state), g_tex_state = NULL;
}

static void cache_close(void) {
    if (!g_open) return;
    gpu_models_free();
    memset(g_car_anim, 0, sizeof g_car_anim);
    memset(g_arm_anim, 0, sizeof g_arm_anim);
    g3p_close(&g_c);
    g_open = 0;
    g3p_pool_init(&g_pool, TICKS_PER_S);
}

static int exists(const char *path) { struct stat st; return stat(path, &st) == 0; }

/* name in the cache's folder if it is there, else beside the ini (CMake copies config/'s there). */
static void config_path(const char *dir, const char *name, char *out, size_t n) {
    char idir[PATH_MAX];
    snprintf(out, n, "%s/%s", dir, name);
    if (!exists(out) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(out, n, "%s/%s", idir, name);
}

/* name joins names[0..*n) unless it is there already. */
static void name_add(const char *names[], int *n, const char *name) {
    for (int k = 0; k < *n; k++) if (!strcmp(names[k], name)) return;
    names[(*n)++] = name;
}

/* People stage 2's clips (final review, Important 2): Part A's are every g3pc_clip_name, Part B's the five fixed fall
 * roles and every FWD and BACK candidate, Part C's every g3pa_clip_names. A cache converted before they joined
 * pedclips.txt lacks them (no EV_dive: converted before Part B's Task 1): said once, by name, with "convert again"; a
 * car state whose clip is missing then keeps its sprite (counted "clip missing"), a fall its last 3D pose (counted
 * "no fall clip"), an armed set's clip is the group's and a missing upper or punch clip is left out (counted "combat
 * clip missing"), never another clip. */
static void stage2_clips(const char *dir) {
    static int said;
    const char *names[2 * G3PC_CLIPS + G3PF_ROLES + 16 + G3PA_MAX_CLIPS];
    char buf[512];
    int n = 0;
    for (int c = 0; c < G3PC_CLIPS; c++)
        for (int r = 0; r < 2; r++) {
            name_add(names, &n, g3pc_clip_name(c, r));   /* CAR_sit, CAR_sitp, CAR_shuffle_RHS: one side */
            g_car_anim[c][r] = g3p_anim(&g_c, g3pc_clip_name(c, r));
        }
    for (int r = 0; r < G3PF_ROLES; r++) if (g3pf_role_clip(r)) name_add(names, &n, g3pf_role_clip(r));
    for (int k = 0; k < g3pf_fwd_ncand && n < (int)(sizeof names / sizeof names[0]); k++) name_add(names, &n, g3pf_fwd_cand[k]);
    for (int k = 0; k < g3pf_back_ncand && n < (int)(sizeof names / sizeof names[0]); k++) name_add(names, &n, g3pf_back_cand[k]);
    g_arm_n = g3pa_clip_names(g_arm_name, G3PA_MAX_CLIPS);
    for (int k = 0; k < g_arm_n; k++) {
        g_arm_anim[k] = g3p_anim(&g_c, g_arm_name[k]);
        if (n < (int)(sizeof names / sizeof names[0])) name_add(names, &n, g_arm_name[k]);
    }
    if (g3p_missing(&g_c, names, n, buf, sizeof buf) > 0 && !said++)
        fprintf(stderr, "[3d] peds: the cache lacks %s; convert again for people stage 2 (python3 tools/gta3_xbox_peds.py "
                "convert <iso> %s); those states keep their sprites, a fall its last 3D pose, an armed ped its group's "
                "clips\n", buf, dir);
}

static void cache_open(void) {
    char dir[PATH_MAX], table[PATH_MAX], groups[PATH_MAX], why[512];
    if (!gta_menu_gta2_peds3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] peds: no folder for the GTA III people (no ini path); the people are drawn as sprites\n");
        g_failed = 1;
        return;
    }
    config_path(dir, "gta2-gta3-peds.txt", table, sizeof table);
    config_path(dir, "gta3-ped-animgroups.txt", groups, sizeof groups);
    if (g3p_open(&g_c, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] peds: %s; the people are drawn as sprites (convert your own GTA III Xbox disc: "
                "python3 tools/gta3_xbox_peds.py convert <iso> %s)\n", why, dir);
        g_failed = 1;
        return;
    }
    if (g3p_table_load(&g_t, table, why, sizeof why) != 0 || g3p_groups_load(&g_g, groups, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] peds: %s; the people are drawn as sprites\n", why);
        g3p_close(&g_c);
        g_failed = 1;
        return;
    }
    g_pm = calloc(g_c.nmodels ? g_c.nmodels : 1, sizeof *g_pm);
    g_tex = calloc(g_c.ntextures ? g_c.ntextures : 1, sizeof *g_tex);
    g_tex_state = calloc(g_c.ntextures ? g_c.ntextures : 1, 1);
    if (!g_pm || !g_tex || !g_tex_state) {
        free(g_pm), free(g_tex), free(g_tex_state), g_pm = NULL, g_tex = NULL, g_tex_state = NULL;
        g3p_close(&g_c);
        fprintf(stderr, "[3d] peds: no memory for the models' state; the people are drawn as sprites\n");
        g_failed = 1;
        return;
    }
    for (int i = 0; i < G3P_TABLE_NAMES; i++) g_name_model[i] = -2;
    stage2_clips(dir);
    g3p_pool_init(&g_pool, TICKS_PER_S);
    g_have_t = 0;
    g_open = 1, g_failed = 0;
    fprintf(stderr, "[3d] peds: GTA III people from %s: %u models, %u clips, %u textures (disc %.12s...); the table %s, "
            "%u names; the groups %s, %u; %.4f blocks a GTA III unit; idle under %.2f blocks/s, run from %.2f\n",
            dir, g_c.nmodels, g_c.nanims, g_c.ntextures, g_c.sha256, table, g_t.nnames, groups, g_g.n,
            V3D_PED_BLOCKS_PER_UNIT, V3D_PED_WALK_MIN, V3D_PED_RUN_MIN);
}

void gta2_view3d_peds_start(void) {
    if (!g_gta2_3d_want) return;                     /* read at the first 3D frame, if F9 turns the view on */
    if (gta_menu_gta2_peds3d()) cache_open();
    else fprintf(stderr, "[3d] peds: sprites (the option: [game] peds3d=sprites)\n");
    g_want_said = gta_menu_gta2_peds3d();
}

/* ---- the GPU ---- */

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_peds_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] peds: the shaders did not compile: %s; the people are drawn as sprites\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_ped_vs"], f = [lib newFunctionWithName:@"v3d_ped_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        g_pp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_pp) fprintf(stderr, "[3d] peds: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
        [d release];
        [v release], [f release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = YES;
        g_ds = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
        sd.maxAnisotropy = 4;
        g_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1 height:1 mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead, td.storageMode = MTLStorageModeShared;
        g_white = [dev newTextureWithDescriptor:td];
        static const uint32_t white = 0xFFFFFFFFu;
        [g_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white bytesPerRow:4];
    }
    if (!g_pp || !g_ds || !g_smp || !g_white) {
        fprintf(stderr, "[3d] peds: no pipeline; the people are drawn as sprites\n");
        return -1;
    }
    g_gpu = 1;
    return 0;
}

static id<MTLTexture> texture(id<MTLDevice> dev, uint32_t i) {
    if (i >= g_c.ntextures) return nil;
    if (g_tex_state[i]) return g_tex_state[i] > 0 ? g_tex[i] : nil;
    g_tex_state[i] = -1;
    id<MTLTexture> x = gta2_view3d_g3_texture_make(dev, &g_c.textures[i], "peds");
    if (!x) return nil;
    g_tex[i] = x, g_tex_state[i] = 1;
    return x;
}

/* ---- matrices (3 rows x 4, row-major, as gta2_peds3d.h) ---- */
static void m34_mul(const float a[12], const float b[12], float o[12]) {
    float r[12];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
        r[i * 4 + 3] += a[i * 4 + 3];
    }
    memcpy(o, r, sizeof r);
}
static void m34_apply(const float m[12], const float v[3], float o[3]) {
    for (int i = 0; i < 3; i++) o[i] = m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2] + m[i * 4 + 3];
}

/* The lowest point of model m posed at a's time t (the root's travel dropped): the body through the skin, the
 * rigid parts through their bone (never the inverse bind). */
static float posed_min_z(const g3p_model_t *m, const g3p_anim_t *a, float t) {
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], lo = INFINITY;
    g3p_pose_full(m, a, t, NULL, 0.0f, 0.0f, 1, pal, world);
    for (uint32_t i = 0; i < m->nparts; i++) {
        const g3p_part_t *p = &m->parts[i];
        float rm[12], o[3];
        if (p->bone >= 0) g3p_rigid_matrix(world[p->bone], p->m, rm);
        for (uint32_t k = 0; k < p->nverts; k++) {
            const g3p_vertex_t *v = &p->verts[k];
            if (p->bone >= 0) m34_apply(rm, v->pos, o);
            else {
                o[2] = 0;
                for (int j = 0; j < 4; j++) {
                    float q[3];
                    if (!v->w[j]) continue;
                    m34_apply(pal[v->bone[j]], v->pos, q);
                    o[2] += v->w[j] / 255.0f * q[2];
                }
            }
            if (o[2] < lo) lo = o[2];
        }
    }
    return lo;
}

/* Part B's clips for model m, once, at its make: the five fixed roles by name, FWD (ends face down) and BACK (face up)
 * the first candidate of each list that ends so on this skeleton (g3pf_pick, its idle's first pose as the stand), and
 * each role's end facing. A model with no FWD or BACK holds those states' last pose (counted "no fall clip"), said
 * here once. */
static void fall_roles(const g3p_model_t *m, pmodel_t *g) {
    const g3p_anim_t *stand = g->anim[G3P_IDLE], *fc[8], *bc[8];
    int nf = g3pf_fwd_ncand < 8 ? g3pf_fwd_ncand : 8, nb = g3pf_back_ncand < 8 ? g3pf_back_ncand : 8;
    for (int r = 0; r < G3PF_ROLES; r++) {
        const char *name = g3pf_role_clip(r);
        g->fall[r] = name ? g3p_anim(&g_c, name) : NULL;
        g->fall_face[r] = (int8_t)g3pf_end_facing(m, stand, g->fall[r]);
    }
    for (int k = 0; k < nf; k++) fc[k] = g3p_anim(&g_c, g3pf_fwd_cand[k]);
    for (int k = 0; k < nb; k++) bc[k] = g3p_anim(&g_c, g3pf_back_cand[k]);
    g->fall[G3PF_FWD] = g3pf_pick(m, stand, -1, fc, nf), g->fall_face[G3PF_FWD] = g->fall[G3PF_FWD] ? -1 : 0;
    g->fall[G3PF_BACK] = g3pf_pick(m, stand, 1, bc, nb), g->fall_face[G3PF_BACK] = g->fall[G3PF_BACK] ? 1 : 0;
    if (!g->fall[G3PF_FWD] || !g->fall[G3PF_BACK])
        fprintf(stderr, "[3d] peds: %s has no fall clip ending face %s in the cache; its falls %s hold the last 3D pose\n",
                m->name, !g->fall[G3PF_FWD] && !g->fall[G3PF_BACK] ? "down or up" : !g->fall[G3PF_FWD] ? "down" : "up",
                !g->fall[G3PF_FWD] && !g->fall[G3PF_BACK] ? "forward and backward" : !g->fall[G3PF_FWD] ? "forward" : "backward");
}

/* Part C's for model m, once, at its make: each armed set's clips (the set's own where the cache has it, else the
 * group's), their durations and strides; each combat clip's upper-body mask (g3pa_upper_mask, as g3p_act_locals takes
 * it): an upper clip the cache has whose mask is 0 (the skeleton has no Smid, or the clip no track under it) would mix
 * nothing, so it is said here once for the model, by clip, and each frame that draws it counted "no upper body";
 * whether it has an SRhand (g3pa_hand_matrix finds one: the weapon's place). */
static void arm_make(const g3p_model_t *m, pmodel_t *g) {
    static const float w0[G3P_MAX_BONES][12];
    float h[12];
    for (int set = 0; set < G3PA_SETS; set++)
        for (int k = 0; k < G3P_CLIPS; k++) {
            const char *name = g3pa_set_clip(set, k);
            const g3p_anim_t *a = name ? g3p_anim(&g_c, name) : NULL;
            g->set_anim[set][k] = a ? a : g->anim[k];
            g->set_dur[set][k] = a ? a->duration : g->dur[k];
            g->set_stride[set][k] = a ? g3p_anim_stride(a) : g->stride[k];
        }
    char none[256];
    size_t at = 0;
    none[0] = 0;
    for (int k = 0; k < g_arm_n; k++) {
        g->arm_mask[k] = g3pa_upper_mask(m, g_arm_anim[k]);
        if (g_arm_anim[k] && g3pa_is_upper(g_arm_name[k]) && !g->arm_mask[k] && at + 32 < sizeof none)
            at += (size_t)snprintf(none + at, sizeof none - at, "%s%s", at ? ", " : "", g_arm_name[k]);
    }
    if (at)
        fprintf(stderr, "[3d] peds: %s has no upper body (Smid) for %s; its armed peds are drawn without that clip (no aiming, "
                "firing, bat or moving punch or throw)\n", m->name, none);
    g->hand = g3pa_hand_matrix(m, w0, h) == 0;
}

/* Models sharing one .g3p (g3p_open read it once) share the GPU buffers too: the first of them. */
static int gpu_index(int mi) {
    const g3p_model_t *m = &g_c.models[mi];
    if (!m->shared) return mi;
    for (int j = 0; j < mi; j++) if (!g_c.models[j].shared && g_c.models[j].parts == m->parts) return j;
    return mi;
}

/* A model's buffers and what its draw needs: its parts' vertices (a rigid part's weights and indices rewritten to
 * its own palette entry), their indices made the model's, an item a sub-mesh; its group's clips, their strides and
 * durations; its feet; Part B's fall clips and Part C's armed sets and masks. -1 if it cannot be made (said once). */
static int model_make(id<MTLDevice> dev, int mi) {
    pmodel_t *g = &g_pm[mi];
    if (g->state) return g->state > 0 ? 0 : -1;
    g->state = -1;
    const g3p_model_t *m = &g_c.models[mi];
    int src = gpu_index(mi);
    for (int k = 0; k < G3P_CLIPS; k++) {
        const char *name = g3p_group_clip(&g_g, m->group, k);
        g->anim[k] = name ? g3p_anim(&g_c, name) : NULL;
        g->dur[k] = g->anim[k] ? g->anim[k]->duration : 0;
        g->stride[k] = g3p_anim_stride(g->anim[k]);
        if (!g->anim[k] && k != G3P_SPRINT) {
            fprintf(stderr, "[3d] peds: %s's group %s has no %s clip%s%s in the cache; its peds are drawn as sprites\n", m->name, m->group,
                    k == G3P_IDLE ? "idle" : k == G3P_WALK ? "walk" : "run", name ? " " : "", name ? name : "");
            return -1;
        }
    }
    g->nrigid = 0;
    for (uint32_t p = 0; p < m->nparts; p++) {
        if (m->parts[p].bone < 0) continue;
        if (g->nrigid == MAX_RIGID) {
            fprintf(stderr, "[3d] peds: %s has more than %d rigid parts; its peds are drawn as sprites\n", m->name, MAX_RIGID);
            return -1;
        }
        g->rigid_bone[g->nrigid] = m->parts[p].bone;
        memcpy(g->rigid_m[g->nrigid], m->parts[p].m, sizeof g->rigid_m[0]);
        g->nrigid++;
    }
    /* The feet: the idle clip's first frame, standing (the cache's box is the bind pose, lying along +x). */
    float lo = posed_min_z(m, g->anim[G3P_IDLE], 0.0f);
    g->foot = -lo;
    if (!(g->foot >= FOOT_MIN && g->foot <= FOOT_MAX)) {
        fprintf(stderr, "[3d] peds: %s's feet are %.2f under its origin at its idle, not a standing ped; its peds are drawn as sprites\n",
                m->name, g->foot);
        return -1;
    }
    fall_roles(m, g);
    arm_make(m, g);
    if (src != mi) {                                 /* the same file as an earlier model: its buffers */
        if (model_make(dev, src) != 0) return -1;
        pmodel_t *s = &g_pm[src];
        g->vb = [s->vb retain], g->ib = [s->ib retain];
        g->items = malloc(sizeof *g->items * (size_t)(s->nitems ? s->nitems : 1));
        if (!g->items) { [g->vb release], [g->ib release], g->vb = g->ib = nil; return -1; }
        memcpy(g->items, s->items, sizeof *g->items * (size_t)s->nitems), g->nitems = s->nitems;
        g->state = 1;
        return 0;
    }
    size_t nv = 0, ni = 0, ns = 0;
    for (uint32_t p = 0; p < m->nparts; p++) nv += m->parts[p].nverts, ni += m->parts[p].nidx, ns += m->parts[p].nsub;
    g3p_vertex_t *v = malloc(sizeof *v * (nv ? nv : 1));
    uint32_t *ix = malloc(sizeof *ix * (ni ? ni : 1));
    g->items = calloc(ns ? ns : 1, sizeof *g->items);
    if (!v || !ix || !g->items) {
        free(v), free(ix), free(g->items), g->items = NULL;
        fprintf(stderr, "[3d] peds: no memory for %s; drawn as sprites\n", m->name);
        return -1;
    }
    size_t ov = 0, oi = 0;
    int r = 0;
    g->nitems = 0;
    for (uint32_t p = 0; p < m->nparts; p++) {
        const g3p_part_t *pt = &m->parts[p];
        memcpy(v + ov, pt->verts, sizeof *v * pt->nverts);
        if (pt->bone >= 0) {                         /* a rigid part: all its weight on its own matrix, 16 + r */
            for (uint32_t k = 0; k < pt->nverts; k++) {
                memset(v[ov + k].w, 0, 4), memset(v[ov + k].bone, 0, 4);
                v[ov + k].w[0] = 255, v[ov + k].bone[0] = (uint8_t)(G3P_MAX_BONES + r);
            }
            r++;
        }
        for (uint32_t k = 0; k < pt->nidx; k++) ix[oi + k] = (uint32_t)ov + pt->idx[k];
        for (uint32_t s = 0; s < pt->nsub; s++) {
            const g3c_sub_t *sb = &pt->subs[s];
            item_t *it = &g->items[g->nitems++];
            it->first = (uint32_t)oi + sb->first, it->count = sb->count, it->tex = sb->tex;
            for (int c = 0; c < 4; c++) it->rgba[c] = sb->rgba[c] / 255.0f;
        }
        ov += pt->nverts, oi += pt->nidx;
    }
    g->vb = nv ? [dev newBufferWithBytes:v length:sizeof *v * nv options:MTLResourceStorageModeShared] : nil;
    g->ib = ni ? [dev newBufferWithBytes:ix length:sizeof *ix * ni options:MTLResourceStorageModeShared] : nil;
    free(v), free(ix);
    if (!g->vb || !g->ib) {
        [g->vb release], [g->ib release], g->vb = g->ib = nil;
        free(g->items), g->items = NULL, g->nitems = 0;
        fprintf(stderr, "[3d] peds: no GPU buffers for %s; drawn as sprites\n", m->name);
        return -1;
    }
    fprintf(stderr, "[3d] peds: %s (group %s): feet %.2f units under its origin at %s, strides walk %.3f run %.3f units/s "
            "(rate 1 at %.2f and %.2f blocks/s), %d rigid parts\n", m->name, m->group, g->foot, g->anim[G3P_IDLE]->name,
            g->stride[G3P_WALK], g->stride[G3P_RUN], g->stride[G3P_WALK] * V3D_PED_BLOCKS_PER_UNIT,
            g->stride[G3P_RUN] * V3D_PED_BLOCKS_PER_UNIT, g->nrigid);
    g->state = 1;
    return 0;
}

/* The model the table's name stands for, looked up once a name (said once): -1 none. */
static int model_of_name(const char *name) {
    ptrdiff_t i = (name - g_t.names[0]) / G3P_NAME;
    int k = i >= 0 && i < G3P_TABLE_NAMES && name == g_t.names[i] ? (int)i : -1;
    if (k >= 0 && g_name_model[k] != -2) return g_name_model[k];
    const g3p_model_t *m = g3p_model(&g_c, name);
    int r = m ? (int)(m - g_c.models) : -1;
    if (!m) fprintf(stderr, "[3d] peds: the table names %s, which is not in the cache; those peds are drawn as sprites\n", name);
    if (k >= 0) g_name_model[k] = (int16_t)r;
    return r;
}

/* ---- drawing ---- */
typedef struct { float col[4]; float shade[4]; float sun[4]; float light[4]; } pd_t;   /* the shader's PD */

int gta2_view3d_peds_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, double game_t, uint64_t tick, int reset) {
    g_frame_ok = 0, g_bound = 0, g_nmuzzle = 0;
    if (g_exit) return 0;
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
    int want = gta_menu_gta2_peds3d();
    if (want != g_want_said) {
        fprintf(stderr, "[3d] peds: %s (the option)\n", want ? "GTA III models" : "sprites");
        g_want_said = want;
    }
    if (!want) {
        if (g_open) cache_close(), fprintf(stderr, "[3d] peds: the GTA III people freed\n");
        g_failed = 0;                                /* turned on again later: tried again */
        return 0;
    }
    if (!g_open && !g_failed) cache_open();
    if (!g_open) return 0;
    if (gpu_init(enc.device) != 0) return 0;
    if (ulen > sizeof g_u) return 0;
    /* the game's time and tick: a new level or view (reset), or either going back, starts the animations anew */
    if (reset || !g_have_t || game_t < g_prev_t || tick < g_tick) g3p_pool_init(&g_pool, TICKS_PER_S), g_dt = 0;
    else g_dt = (float)(game_t - g_prev_t);
    g_prev_t = game_t, g_have_t = 1, g_tick = tick;
    memcpy(g_u, u, ulen), g_ulen = ulen;
    g_rep_frames++;
    g_frame_ok = 1;
    return 1;
}

static void bind_frame(id<MTLRenderCommandEncoder> e) {
    [e setRenderPipelineState:g_pp];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:g_u length:g_ulen atIndex:1];
    [e setFragmentBytes:g_u length:g_ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    g_bound = 1;
}

/* A (remap, set) the table has no model for, said once each. */
static void nokey_note(int remap, int set) {
    static uint8_t said[256][4];
    int r = remap & 0xFF, s = set >= 0 && set < 3 ? set : 3;
    if (said[r][s]) return;
    said[r][s] = 1;
    fprintf(stderr, "[3d] peds: no model in the table for remap %d set %d; those peds are drawn as sprites\n", remap, set);
}

/* The model of a key (the table's pick, stable by key), looked up in the cache and made on the GPU: its index, or -1
 * no model in the table (said once), -2 not in the cache, -3 no GPU model. */
static int pick_model(id<MTLDevice> dev, int remap, int set, int is_player, uint32_t key, const char **name_out) {
    const char *name = g3p_table_pick(&g_t, remap, set, is_player, key);
    if (!name) { nokey_note(remap, set); return -1; }
    int mi = model_of_name(name);
    if (mi < 0) return -2;
    if (model_make(dev, mi) != 0) return -3;
    *name_out = name;
    return mi;
}

/* The skin draw of model mi posed (pal, world: g3p_act_finish's or g3p_act_hold's) at w (model to world, 3x4), lit by
 * shade and faded by alpha, and GTA III's blob under the feet at shadow (NULL: none, a seated ped), turned to heading.
 * Every branch's last step. */
static void ped_submit(id<MTLRenderCommandEncoder> e, int mi, float pal[G3P_MAX_BONES][12], float world[G3P_MAX_BONES][12],
                       const float w[12], const float shade[3], float alpha, const float *shadow, float heading) {
    const pmodel_t *g = &g_pm[mi];
    id<MTLDevice> dev = e.device;
    float out[PAL_N][12];
    for (int i = 0; i < G3P_MAX_BONES; i++) m34_mul(w, pal[i], out[i]);
    for (int r = 0; r < g->nrigid; r++) {
        float rm[12];
        g3p_rigid_matrix(world[g->rigid_bone[r]], g->rigid_m[r], rm);
        m34_mul(w, rm, out[G3P_MAX_BONES + r]);
    }
    if (!g_bound) bind_frame(e);
    [e setVertexBuffer:g->vb offset:0 atIndex:0];
    [e setVertexBytes:out length:sizeof out[0] * (size_t)(G3P_MAX_BONES + g->nrigid) atIndex:3];
    pd_t d;
    float sun[3] = { -0.4f, -0.3f, 0.85f }, l = sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);   /* the cars' */
    d.sun[0] = sun[0] / l, d.sun[1] = sun[1] / l, d.sun[2] = sun[2] / l, d.sun[3] = 0;
    d.shade[0] = shade[0], d.shade[1] = shade[1], d.shade[2] = shade[2], d.shade[3] = alpha;
    for (int i = 0; i < g->nitems; i++) {
        const item_t *it = &g->items[i];
        id<MTLTexture> t = it->tex != G3C_NO_TEXTURE ? texture(dev, it->tex) : nil;
        memcpy(d.col, it->rgba, sizeof d.col);
        d.light[0] = AMBIENT, d.light[1] = SUN, d.light[2] = t ? 1.0f : 0.0f, d.light[3] = 0;
        [e setFragmentBytes:&d length:sizeof d atIndex:1];
        [e setFragmentTexture:t ? t : g_white atIndex:0];
        [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:it->count indexType:MTLIndexTypeUInt32 indexBuffer:g->ib
               indexBufferOffset:(NSUInteger)it->first * 4];
    }
    if (shadow) gta2_view3d_shadow_ped(shadow, heading, alpha);   /* GTA III's blob under the feet (gta2_view3d_shadow.h) */
}

/* A ped's model-to-world in a GTA III car: the car's matrix as drawn (column-major 4x4) times T(at) S(k), at in the car
 * model's units, made the people's 3x4 rows once here (Ruling A4's crossing: v3d_rows34_of_mat44). */
static void car_place(const v3d_car_pose_t *pose, const float at[3], float k, float w[12]) {
    float c[12], ts[12] = { k, 0, 0, at[0], 0, k, 0, at[1], 0, 0, k, at[2] };
    v3d_rows34_of_mat44(pose->m, c);
    m34_mul(c, ts, w);
}

/* One ped of state st counted by state in n (the 5 s line's lists; a state outside 0..21 is "other"). */
static void count_in(uint64_t n[V3D_PED_STATES + 1], int st) { n[st >= 0 && st < V3D_PED_STATES ? st : V3D_PED_STATES]++; }
/* One sprite of state st kept, counted by state (as stage 1). */
static void count_state(int st) { count_in(g_n_state, st); }

/* Part B's action for a fall role's clip a: the clip at t in mode, the root's x and y dropped (decision 10). Its key is
 * the same whatever t and mode (g3p_act_key), so a fall held at its end in the lying state that follows is the same
 * action: no fade, and the get-up sees the lying was the last thing drawn. */
static g3p_act_t fall_act(const g3p_anim_t *a, float t, int mode) {
    g3p_act_t act = { a, t, mode, NULL, 0.0f, G3P_HOLD, G3P_ROOT_DROP_XY };
    return act;
}
static uint32_t fall_key(const g3p_anim_t *a) {
    g3p_act_t act = fall_act(a, 0.0f, G3P_HOLD);
    return g3p_act_key(&act);
}

/* Part B's memory in user[1] (g3pf_mem_t) and whether the slot's last action is its role's clip on this model. */
static g3pf_mem_t fall_mem(const pmodel_t *g, const g3p_slot_t *s, int *same) {
    g3pf_mem_t mem = g3pf_mem_unpack(s->user[1]);
    const g3p_anim_t *a = mem.role >= 0 && mem.role < G3PF_ROLES ? g->fall[mem.role] : NULL;
    *same = a && s->act_have && s->act_key == fall_key(a);
    return mem;
}

/* Part C: a weapon not in the hand (the 5 s line counts each), said once: no cache or an old one once each; a weapon not
 * in the cache or not made on the GPU once a weapon type (type, 0..10); no SRhand once a ped model (pmodel_t.hand_said). */
static void weapon_note(int r, int type, const char *name, int mi) {
    static uint8_t said[G3PA_W_REASONS][16];
    const g3c_cache_t *c = gta2_view3d_cars_cache();
    const char *model = g_c.models[mi].name;
    char why[128];
    if (r <= G3PA_W_DRAWN || r >= G3PA_W_REASONS) return;
    if (r == G3PA_W_NO_HAND) {
        if (g_pm[mi].hand_said) return;
        g_pm[mi].hand_said = 1;
    } else {
        int k = r == G3PA_W_NO_MODEL || r == G3PA_W_NO_GPU ? (type >= 0 && type < 16 ? type : 15) : 0;
        if (said[r][k]) return;
        said[r][k] = 1;
    }
    if (r == G3PA_W_NO_CACHE) snprintf(why, sizeof why, "no cars cache");
    else if (r == G3PA_W_OLD_CACHE) snprintf(why, sizeof why, "a v%u cars cache, convert again", c ? c->version : 0u);
    else if (r == G3PA_W_NO_MODEL) snprintf(why, sizeof why, "no %s in it", name);
    else if (r == G3PA_W_NO_HAND) snprintf(why, sizeof why, "%s has no SRhand", model);
    else snprintf(why, sizeof why, "%s could not be made on the GPU", name);
    fprintf(stderr, "[3d] peds: armed peds drawn without the weapon in hand: %s\n", why);
}

/* The shots (6b): the muzzle of a weapon drawn in ped's hand at mw (its drawn matrix), noted for the frame
 * (gta2_view3d_peds_muzzle). A weapon with no muzzle point (a cache converted before it) is counted and said once. */
static void muzzle_note(uint32_t ped, const char *name, const float mw[12]) {
    const g3c_model_t *wm = gta2_view3d_cars_weapon_model(name);
    muzzle_t mz;
    if (!wm || !ped) return;
    if (!wm->has_muzzle) {
        static int said;
        g_n_nomuzzle++;
        if (!said++)
            fprintf(stderr, "[3d] peds: the weapon %s has no muzzle point (a cars cache converted before it; convert again): "
                    "no GTA III flash at its muzzle\n", name);
        return;
    }
    if (g3sh_muzzle(mw, wm->muzzle, wm->bbox_min, wm->bbox_max, mz.pos, mz.dir) != 0) return;   /* a flat matrix: none */
    if (g_nmuzzle >= V3D_MUZZLES) { g_n_muzzle_lost++; return; }
    mz.ped = ped;
    g_muzzle[g_nmuzzle++] = mz;
}

int gta2_view3d_peds_muzzle(uint32_t ped, float pos[3], float dir[3]) {
    for (int i = 0; ped && i < g_nmuzzle; i++)
        if (g_muzzle[i].ped == ped) {
            memcpy(pos, g_muzzle[i].pos, sizeof g_muzzle[i].pos), memcpy(dir, g_muzzle[i].dir, sizeof g_muzzle[i].dir);
            return 1;
        }
    return 0;
}

/* Part C: the weapon name (an exact default.ide name, g3pa_weapon_t.model) in model mi's right hand, posed (world: the
 * bone world matrices g3p_act_finish gave) and placed at w: drawn by the cars' cache at W_ped * hand * V3D_WEAPON_FIX,
 * lit and faded as the ped; the people's pipeline bound again after it; its muzzle noted for the frame (muzzle_note).
 * Not drawn: counted and said by reason. */
static void weapon_in_hand(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, float world[G3P_MAX_BONES][12],
                           const float w[12], const char *name) {
    const g3p_model_t *m = &g_c.models[mi];
    int cache = gta2_view3d_cars_weapons_state();
    float hand[12];
    int have_hand = g_pm[mi].hand && g3pa_hand_matrix(m, world, hand) == 0;
    int r = g3pa_weapon_reason(cache, cache > 0 && gta2_view3d_cars_weapon_model(name), have_hand);
    g_n_armed++;
    if (r == G3PA_W_DRAWN) {
        static const float fix[12] = V3D_WEAPON_FIX;
        float mw[12];
        m34_mul(w, hand, mw);
        m34_mul(mw, fix, mw);
        int drawn = gta2_view3d_cars_weapon(e, g_u, g_ulen, name, mw, p->shade, p->alpha);
        bind_frame(e);                               /* the encoder holds the cars' pipeline: the people's again */
        if (drawn) { g_n_wdrawn++, muzzle_note(p->ped, name, mw); return; }
        r = G3PA_W_NO_GPU;
    }
    g_n_wnot[r]++;
    weapon_note(r, p->weapon, name, mi);
}

/* Part C: an armed ped whose GTA2 weapon type has no GTA III model (-2 the car's own, -3 unreadable, 11 and up):
 * counted, said once; drawn unarmed (states 0, 1, 2), or held at its last 3D pose (3). */
static void unknown_note(int type) {
    static int said;
    g_n_wunknown++;
    if (!said++)
        fprintf(stderr, "[3d] peds: armed peds drawn without the weapon in hand: a GTA2 weapon type with no GTA III match (%d; "
                "-2 the car's own, -3 unreadable); drawn unarmed, or held\n", type);
}

/* The index of a combat clip (g3pa_action's base or upper) in g_arm_name; -1 none. */
static int arm_index(const char *name) {
    for (int k = 0; name && k < g_arm_n; k++) if (!strcmp(g_arm_name[k], name)) return k;
    return -1;
}
/* A combat clip's time at phase: phased by the game (a punch, a throw: decision 1), or with phase < 0 looped on the
 * action's age (the gun out: GTA2 shows one frame, so the clip runs on the game's clock while 0x800 holds). */
static float arm_time(const g3p_anim_t *a, float phase, float age) {
    if (phase >= 0.0f) return g3p_once_time(a, phase);
    return a->duration > 0.0f ? fmodf(age, a->duration) : 0.0f;
}

/* 3. The combat (Part C, arm: g3pa_action's answer) and 4. locomotion (arm NULL: states 0, 1, 2 and 5): stage 1's clip
 * from the speed over the ground (speed, clip: the dispatch's g3p_speed_note and g3p_choose_hyst), the set's clips
 * (arm's armed set: idle_armed, run_1armed, ..., g3pa_set_clip; else, and for any clip a set has not, the group's), at
 * the scale off a car (V3D_PED_BLOCKS_PER_UNIT, blended back from a car's). user[2] (Part C's memory) holds the set the
 * slot's cycle last ran with: a change carries the cycle into the new set's clips in step (g3pa_set_carry), and since
 * the set is folded into the action's key (g3pa_key, Ruling C2) the pose fades over 0.15 s. Plain locomotion is
 * G3P_ACT_LOCO (g3p_slot_locals). The combat's action: a base clip phased by the game (FIGHTpunch, G3P_HOLD) or the set's
 * locomotion, and the upper clip (the gun out, a moving punch, a throw) mixed over it at w = 1 on its upper-body mask.
 * A ped that lay on its last frame (user[1], the lying the slot's last action) first gets up (Part B, and before combat:
 * Ruling C1): GTA2 has no get-up state (the trace: 10, 13 and 19 go straight to 0, 14 to 2), so Getup or Getup_front,
 * by the facing it lay with (g3pf_getup_role), plays over G3PF_GETUP_S on the game's clock from the change, its root's
 * x and y dropped; then locomotion or combat through the usual 0.15 s fade. Stage 1's clip, speed and scale go on under
 * the get-up and a punch, so the walk they fade into is in step. The weapon arm names is in the hand throughout, the
 * get-up included (decision 11). */
static int draw_loco(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, g3p_slot_t *s, const g3pa_out_t *arm,
                     float speed, int clip) {
    const g3p_model_t *m = &g_c.models[mi];
    const pmodel_t *g = &g_pm[mi];
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_dt);
    if (!(sc > 0.0f)) { g_n_noscale++; return 0; }
    /* the cycle, played at the speed over the ground in the set's clips */
    int set = arm && arm->set > G3PA_SET_GROUP && arm->set < G3PA_SETS ? arm->set : G3PA_SET_GROUP;
    int was = g3pa_set_note(&s->user[2], set);
    if (was >= 0) g3pa_set_carry(s, g->set_dur[was], g->set_dur[set]);
    g3p_step(s, clip, speed, g->set_stride[set][clip], sc, g_dt, g->set_dur[set]);
    /* the get-up (Part B) */
    int same, up_role = -1;
    g3pf_mem_t mem = fall_mem(g, s, &same);
    int up = g3pf_getup_next(&mem, same, s->act_age);
    if (up == G3PF_UP_GOING) up_role = mem.role;
    else if (up == G3PF_UP_START) {
        up_role = g3pf_getup_role(mem.facing);
        if (!g->fall[up_role]) up_role = -1, g_n_nofall++;   /* the cache lacks it (said once): straight to locomotion */
    }
    g3p_locals_t l;
    if (up_role >= 0) {
        const g3p_anim_t *a = g->fall[up_role];
        g3p_act_t act = fall_act(a, 0.0f, G3P_HOLD);
        g3p_act_step(s, g3p_act_key(&act), g_dt);
        act.t = g3p_once_time(a, s->act_age / G3PF_GETUP_S);
        g3p_act_locals(m, &act, &l);
        g3pf_out_t o = { up_role, s->act_age / G3PF_GETUP_S, G3P_HOLD };
        g3pf_mem_t now = g3pf_mem_after(p->state, &o, g->fall_face[up_role]);
        s->user[1] = g3pf_mem_pack(&now);
        g_n_getup++;
    } else if (arm) {                                /* the combat (Part C) */
        int bi = arm_index(arm->base), ui = arm_index(arm->upper);
        const g3p_anim_t *base = bi >= 0 ? g_arm_anim[bi] : NULL, *upper = ui >= 0 ? g_arm_anim[ui] : NULL;
        if ((arm->base && !base) || (arm->upper && !upper)) g_n_armclip++;   /* the cache lacks it (said once) */
        g3p_act_t act = { .a = base, .up = upper, .root = G3P_ROOT_DROP_XY };
        g3p_act_step(s, g3pa_key(&act, set), g_dt);
        if (base) g3p_locals(m, base, arm_time(base, arm->base_phase, s->act_age), G3P_HOLD, &l);
        else g3p_slot_locals(m, s, g->set_anim[set], &l);
        if (upper) {
            g3p_locals_t ul;
            g3p_locals(m, upper, arm_time(upper, arm->up_phase, s->act_age), G3P_HOLD, &ul);
            g3p_locals_mix(m, &l, &ul, 1.0f, g->arm_mask[ui]);
            if (!g->arm_mask[ui]) g_n_noupper++;     /* no upper body for it (said once at the make): nothing mixed */
        }
        if (p->state == 4) {
            if (arm->model) g_n_throw++;
            else g_n_punch++;
        } else if (arm->upper) g_n_wclip++;
    } else {
        g3p_act_step(s, G3P_ACT_LOCO, g_dt);
        g3p_slot_locals(m, s, g->set_anim[set], &l);
    }
    if (up_role < 0) s->user[1] = 0;                 /* standing: no fall to remember */
    /* model to world: GTA III's +X right, +Y forward, +Z up onto the ped's right, its heading and up (as
     * v3d_car_matrix maps a car), scaled, its feet on the ped's z */
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    /* Off any car: Part A's memory cleared, as a walk always did; but states 3 and 4 keep it, as when they were sprites
     * (before Part C): the trace has a cop pulling a driver out (9) and then punching (4), and U_PULLED, the door side
     * and the seat must reach a get-in (6) after it, or state 6 would open the door again and phase its get-in as a
     * plain one (g3pc_door_phase's pulled: frames 4..8 the get-in after a pull-out, else 0..4 the open, 5..8 the
     * get-in); U_SEATED, U_ST18 and U_JACKED, kept likewise, give state 8 the jacked clip as they did across a sprite
     * frame. */
    if (p->state != 3 && p->state != 4) s->user[0] = 0;
    ped_submit(e, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    if (arm && arm->model) weapon_in_hand(e, p, mi, world, w, arm->model);
    g_n_model++;
    return 1;
}

/* 1. A car's door (states 6, 7, 9, with p->car): the clip and phase from the game (g3pc_door_phase); the side and seat
 * from the door's place in the car's CARI list (g3pc_door_map, g3pc_flip_door for a turned model, g3pc_seat_of_door).
 * With the car drawn as a GTA III model that has that door and seat, the ped is anchored in the car (g3pc_anchor: the
 * get-in's last root, or the get-out's first, on the seat) at the car's scale; else (decision 6) the same clip at the
 * CARI door point, facing the car, at V3D_PED_BLOCKS_PER_UNIT. A frame that is no door frame holds the last pose. */
static int draw_door(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, g3p_slot_t *s) {
    const g3p_model_t *m = &g_c.models[mi];
    const pmodel_t *g = &g_pm[mi];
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
             : p->door_pt_ok && p->door_rx < 0;      /* a marker door or none: by its CARI point (-rx the car's right) */
    const g3p_anim_t *a = rc == 0 ? g_car_anim[clip][side] : NULL;
    const g3p_anim_t *ref = anchored ? g_car_anim[exit ? G3PC_GETOUT : G3PC_GETIN][side] : NULL;
    if ((rc == 0 && !a) || (anchored && !ref)) { g_n_clipmiss++; return 0; }
    float sc = g3p_scale_step(s, anchored ? pose.scale : V3D_PED_BLOCKS_PER_UNIT, g_dt);
    if (!(sc > 0.0f)) { g_n_noscale++; return 0; }
    float wn[12];
    if (anchored) {
        float root[3], anchor[3];
        g3p_root_at(m, ref, exit ? 0.0f : ref->duration, G3P_HOLD, root);
        seatp[2] += V3D_SEAT_LIFT;
        g3pc_anchor(seatp, root, anchor);
        car_place(&pose, anchor, sc / pose.scale_frame, wn);   /* k: the ped's world size is exactly the slot's scale */
    } else {
        float at[3] = { p->pos[0], p->pos[1], p->pos[2] }, h = p->car_ok ? p->car_heading : p->heading;
        if (p->car_ok && p->door_pt_ok) {            /* the CARI point: +rx the car's left, +ry its nose, 64 a block */
            float fx = sinf(h), fy = -cosf(h), rx = cosf(h), ry = sinf(h);   /* forward and right on the y-down map */
            float l = -p->door_rx / 64.0f, f = p->door_ry / 64.0f;
            at[0] = p->car_pos[0] + l * rx + f * fx, at[1] = p->car_pos[1] + l * ry + f * fy, at[2] = p->car_pos[2];
        }
        g3p_world_matrix(h + V3D_PED_YAW, at, g->foot, sc, wn);
    }
    float w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    if (rc != 0) {                                   /* no door frame: the last known pose, at the door's place now */
        if (g3p_act_hold(m, s, wn, pal, world) != 0) { count_state(st); return 0; }
        memcpy(w, wn, sizeof w);
        g_n_hold++;
    } else {
        if (clip == G3PC_PULLOUT) u |= U_PULLED;
        g3p_act_t act = { a, g3p_once_time(a, phase), G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_KEEP };
        g3p_act_step(s, g3p_act_key(&act), g_dt);
        g3p_locals_t l;
        g3p_act_locals(m, &act, &l);
        g3p_act_finish(m, s, &l, G3P_ROOT_KEEP, wn, pal, world, w);
    }
    s->user[0] = (st == 7 ? 0u : (u & U_PULLED)) | (side ? U_RHS : 0u) |
                 (anchored ? (uint32_t)(seat + 1) << U_SEAT_SHIFT : 0u);
    ped_submit(e, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    if (anchored) g_n_door3d++;
    else g_n_doorfb++;
    g_n_model++;
    return 1;
}

/* 1. The driver thrown out (state 8 after a seat, after state 18, or first seen in it): car_jackedLHS (the driver's
 * side, door 0), phased by the game's 4 frames, its root's x and y dropped at the ped's GTA2 place: the game throws
 * the victim at once (the trace). */
static int draw_jacked(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, g3p_slot_t *s) {
    const g3p_model_t *m = &g_c.models[mi];
    const pmodel_t *g = &g_pm[mi];
    const g3p_anim_t *a = g_car_anim[G3PC_JACKED][0];
    if (!a) { g_n_clipmiss++; return 0; }
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_dt);
    if (!(sc > 0.0f)) { g_n_noscale++; return 0; }
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    float ph = g3p_game_phase(p->frame, (float)p->ticks, p->per, 4);
    if (ph < 0.0f) {                                 /* the frame clock unread: the last known pose */
        if (g3p_act_hold(m, s, wn, pal, world) != 0) { count_state(p->state); return 0; }
        memcpy(w, wn, sizeof w);
        g_n_hold++;
    } else {
        g3p_act_t act = { a, g3p_once_time(a, ph), G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_DROP_XY };
        g3p_act_step(s, g3p_act_key(&act), g_dt);
        g3p_locals_t l;
        g3p_act_locals(m, &act, &l);
        g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    }
    s->user[0] = U_JACKED;
    ped_submit(e, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    g_n_jacked++, g_n_model++;
    return 1;
}

/* The last 3D pose (decision 2: g3p_act_hold) at the ped's GTA2 place now, off a car's scale (as a fall's), counted in
 * held by its state (held NULL: a fall with no clip for its role, counted "no fall clip"); or, with none drawn before,
 * the sprite, counted in g_n_nopose by state (Part A's memory cleared, as its sprite case did). A hold changes no
 * memory (user[0], user[1], user[2]): the pose held is still what the ped last did, so a body held in an unnamed state
 * still gets up after it, and a jacked driver held still lies as B1 says. 1 drawn, 0 the sprite. */
static int draw_held(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, g3p_slot_t *s, uint64_t *held) {
    const g3p_model_t *m = &g_c.models[mi];
    const pmodel_t *g = &g_pm[mi];
    if (!s->act_have) { s->user[0] = 0; count_in(g_n_nopose, p->state); return 0; }
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_dt);
    if (!(sc > 0.0f)) { g_n_noscale++; return 0; }
    float wn[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    if (g3p_act_hold(m, s, wn, pal, world) != 0) { count_in(g_n_nopose, p->state); return 0; }
    if (held) count_in(held, p->state);
    else g_n_nofall++;
    ped_submit(e, mi, pal, world, wn, p->shade, p->alpha, p->pos, p->heading);
    g_n_model++;
    return 1;
}

/* 2. The falls (Part B, gta2_peds3d_fall.h): knocked down (8 but the jacked), diving or burning (12), falling (15, 16),
 * lying and dead (10, 13, 14, 19, 20, 21). g3pf_action gives the role and its phase from the game's frame and ticks
 * (decision 1); the role's clip for this model (pmodel_t.fall) plays there, held at its end (the cowering looped on the
 * action's age), its root's x and y dropped, so the body lies at GTA2's place at the height of the clip's root
 * (decision 10), its feet measured at the idle as stage 1's. The memory (user[1]) says what was played, whether it
 * ended and how the model lies: a body that already fell lies at that fall's end, one first seen lying at the
 * state's own at once. A jacked driver (Part A's car_jackedLHS on its last frame) lies as if KNOCK had ended (Ruling
 * B1). No clip for the role (the model has no FWD or BACK, or the cache lacks it), or the game's clock unread: the last
 * 3D pose. */
static int draw_fall(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p, int mi, g3p_slot_t *s, const g3pf_out_t *o) {
    const g3p_model_t *m = &g_c.models[mi];
    const pmodel_t *g = &g_pm[mi];
    const g3p_anim_t *a = o->role >= 0 && o->role < G3PF_ROLES ? g->fall[o->role] : NULL;
    /* the clock read, or a phase that needs none (a body at its fall's end, the cowering's loop) */
    int clock = (p->frame >= 0 && p->ticks >= 0) || o->mode == G3P_LOOP || o->phase >= 1.0f;
    if (!a || !clock) return draw_held(e, p, mi, s, a ? g_n_held : NULL);
    float sc = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, g_dt);   /* a victim thrown from a car eases back from its scale */
    if (!(sc > 0.0f)) { g_n_noscale++; return 0; }
    g3p_act_t act = fall_act(a, 0.0f, o->mode);
    g3p_act_step(s, g3p_act_key(&act), g_dt);
    act.t = o->phase < 0.0f ? s->act_age : g3p_once_time(a, o->phase);   /* < 0: on the game's clock since it began */
    g3p_locals_t l;
    g3p_act_locals(m, &act, &l);
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    g3p_world_matrix(p->heading + V3D_PED_YAW, p->pos, g->foot, sc, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_DROP_XY, wn, pal, world, w);
    g3pf_mem_t now = g3pf_mem_after(p->state, o, g->fall_face[o->role]);
    s->user[1] = g3pf_mem_pack(&now);
    s->user[0] = 0;                                  /* off any car: the jack is over */
    ped_submit(e, mi, pal, world, w, p->shade, p->alpha, p->pos, p->heading);
    if (g3pf_lying(p->state)) g_n_lying++;
    else g_n_falling++;
    if (g3pf_dead(p->pst, p->hp)) g_n_dead++;
    g_n_model++;
    return 1;
}

int gta2_view3d_peds_draw(id<MTLRenderCommandEncoder> e, const v3d_ped_t *p) {
    if (!g_frame_ok) return 0;
    if (!p->ped) { g_n_unread++; return 0; }
    int st = p->state;
    int loco = v3d_ped_gate(st), door = (st == 6 || st == 7 || st == 9) && p->car, st8 = st == 8, st18 = st == 18;
    /* Every state is drawn by a branch below, held at the last 3D pose, or (with none) the sprite counted by state. */
    if (!st18 && (p->flags & 0x02000000u)) { g_n_hidden++; return 0; }   /* hidden: as sub_004BE060 tests it (0x004BE30B) */
    if (!st18 && !door && p->in_car) { g_n_car++; return 0; }   /* 18 takes both tests after Part A's note, below */
    const char *name = NULL;
    int mi = pick_model(e.device, p->remap, p->set, p->is_player, p->ped, &name);
    if (mi < 0) {
        if (mi == -1) g_n_nokey++;
        else if (mi == -2) g_n_missing++;
        else g_n_nogpu++;
        return 0;
    }
    g3p_slot_t *s = g3p_pool_get(&g_pool, p->ped, name, p->tick_pos, g_tick);
    if (!s) { g_n_full++; return 0; }

    /* 1. the car states (Part A) */
    if (door) return draw_door(e, p, mi, s);
    if (st8 && ((s->user[0] & (U_SEATED | U_ST18 | U_JACKED)) || !s->act_have)) return draw_jacked(e, p, mi, s);
    if (st18) {                                      /* Ruling B4: an unnamed state, the last 3D pose (decision 2) */
        int r = 0;
        if (p->flags & 0x02000000u) g_n_hidden++;    /* the game does not show it: neither do we */
        else if (p->in_car) g_n_car++;
        else r = draw_held(e, p, mi, s, g_n_held);  /* held by state, or the sprite counted no pose */
        s->user[0] = U_ST18;                         /* Part A's note for the jack that follows, whatever was drawn */
        return r;
    }
    /* 2. the falls (Part B); its unnamed states (11, 17, outside 0..21) hold below */
    int same;
    g3pf_mem_t mem = fall_mem(&g_pm[mi], s, &same);
    g3pf_in_t in = { st, p->frame, p->ticks, p->per, p->flags, p->psub, -1, 0, !s->act_have };
    g3pf_in_prev(&in, &mem, same, (s->user[0] & U_JACKED) != 0);   /* with Ruling B1 */
    g3pf_out_t out;
    if (g3pf_action(&in, &out) == G3PF_DRAW) return draw_fall(e, p, mi, s, &out);
    /* 3. the combat (Part C, gta2_peds3d_arms.h): armed (0x800) in 0, 1 or 2, state 3, the hand attacks of 4; stage 1's
     * clip by speed is the armed walk's and tells a moving punch from a standing one */
    float speed = 0.0f;
    int clip = G3P_IDLE;
    if (loco || st == 3 || st == 4) {
        speed = g3p_speed_note(s, p->tick_pos, g_tick, TICKS_PER_S);
        clip = g3p_choose_hyst(s->clip, speed, V3D_PED_WALK_MIN, V3D_PED_RUN_MIN, V3D_PED_HYST);
    }
    if (st == 4 && (p->frame < 0 || p->ticks < 0)) return draw_held(e, p, mi, s, g_n_held);   /* the swing's clock unread */
    g3pa_in_t ain = { st, p->frame, p->ticks, p->per, p->flags, p->weapon, clip };
    g3pa_out_t aout;
    if (g3pa_action(&ain, &aout) == G3PA_DRAW) return draw_loco(e, p, mi, s, &aout, speed, clip);
    if (aout.reason == G3PA_UNKNOWN_TYPE) unknown_note(p->weapon);
    /* 4. locomotion */
    if (loco) return draw_loco(e, p, mi, s, NULL, speed, clip);
    /* 5. anything else (decision 2): the last 3D pose, counted held by state; with none, the sprite, counted no pose */
    return draw_held(e, p, mi, s, g_n_held);
}

/* A seated ped (decisions 3, 5, 9): CAR_sit for the driver, CAR_sitp for a passenger, its root kept, its origin on the
 * model's seat (+ V3D_SEAT_LIFT) in the GTA III car as drawn, at the car's scale; its slot the key's
 * (g3pc_seated_key), so the tick it sits takes over the door's pose, place and scale with a fade. A driver whose last
 * door was the model's right (RHS) plays CAR_shuffle_RHS first (decision 2b: anchored at the driver seat - its root's
 * end, on the game's clock since it sat), then sits. No shadow: the car's covers it. */
int gta2_view3d_peds_seated(id<MTLRenderCommandEncoder> e, const v3d_seated_t *q) {
    if (!g_frame_ok) return 0;
    v3d_car_pose_t pose;
    if (!gta2_view3d_cars_pose(q->car, &pose) || !(pose.scale_frame > 0.0f)) { g_n_seat_nocar++; return 0; }
    if (q->seat == V3D_SEAT_PAST) { g_n_seat_past++; return 0; }
    int ms = g3pc_flip_seat(q->seat, pose.flip), driver = q->seat == G3PC_SEAT_DRIVER;
    float seatp[3];
    if (ms < 0 || g3pc_seat_pos(pose.model, ms, seatp) != 0) { g_n_seat_none++; return 0; }
    const char *name = NULL;
    int mi = pick_model(e.device, q->remap, q->set, q->is_player, q->key, &name);
    const g3p_anim_t *sit = g_car_anim[driver ? G3PC_SIT : G3PC_SITP][0], *sh = g_car_anim[G3PC_SHUFFLE][1];
    if (mi < 0 || !sit) { g_n_seat_nomodel++; return 0; }
    const g3p_model_t *m = &g_c.models[mi];
    float wp[3];                                     /* the seat in the world: the slot's place (a jump resets it) */
    for (int r = 0; r < 3; r++) wp[r] = pose.m[r] * seatp[0] + pose.m[4 + r] * seatp[1] + pose.m[8 + r] * seatp[2] + pose.m[12 + r];
    g3p_slot_t *s = g3p_pool_get(&g_pool, q->key, name, wp, g_tick);
    float sc = s ? g3p_scale_step(s, pose.scale, g_dt) : 0.0f;
    if (!(sc > 0.0f)) { g_n_seat_nomodel++; return 0; }
    uint32_t u = s->user[0];
    int shuffle = 0;
    if (driver && ms == G3PC_SEAT_DRIVER && (u & U_RHS) && !(u & U_SHUFFLED)) {
        if (!sh) { g_n_seat_nomodel++; return 0; }   /* the cache lacks it (said once): never another clip */
        g3p_act_t sa = { sh, 0.0f, G3P_HOLD, NULL, 0.0f, G3P_HOLD, G3P_ROOT_KEEP };
        if (s->act_key == g3p_act_key(&sa) && s->act_age >= sh->duration) u |= U_SHUFFLED;   /* played through: it sits */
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
    g3p_act_step(s, g3p_act_key(&act), g_dt);
    act.t = s->act_age;                              /* the shuffle on the game's clock since it began; the sit looped */
    g3p_locals_t l;
    g3p_act_locals(m, &act, &l);
    float wn[12], w[12], pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
    car_place(&pose, anchor, sc / pose.scale_frame, wn);
    g3p_act_finish(m, s, &l, G3P_ROOT_KEEP, wn, pal, world, w);
    s->user[0] = (u & (U_RHS | U_SHUFFLED)) | U_SEATED | (uint32_t)(ms + 1) << U_SEAT_SHIFT;
    ped_submit(e, mi, pal, world, w, q->shade, q->alpha, NULL, 0.0f);
    if (shuffle) g_n_shuffle++;
    if (driver) g_n_seat_drv++;
    else g_n_seat_pas++;
    return 1;
}

/* A by-state list of n, a frame each over f frames (" 3 0.5, 17 0.1", or " none"), into buf; its sum. */
static uint64_t by_state(const uint64_t n[V3D_PED_STATES + 1], double f, char *buf, size_t len) {
    size_t at = 0;
    uint64_t sum = 0;
    buf[0] = 0;
    for (int k = 0; k <= V3D_PED_STATES; k++) {
        sum += n[k];
        if (!n[k] || at + 24 >= len) continue;
        if (k == V3D_PED_STATES) at += (size_t)snprintf(buf + at, len - at, "%sother %.1f", at ? ", " : " ", n[k] / f);
        else at += (size_t)snprintf(buf + at, len - at, "%s%d %.1f", at ? ", " : " ", k, n[k] / f);
    }
    if (!at) snprintf(buf, len, " none");
    return sum;
}

void gta2_view3d_peds_end(void) {
    g_frame_ok = 0;
    if (!g_open) return;
    uint32_t t = hle_ticks_ms();
    if (!g_rep_t0) g_rep_t0 = t;
    if (t - g_rep_t0 < 5000 || !g_rep_frames) return;
    double f = (double)g_rep_frames;
    char st[256], held[256], nopose[256];
    uint64_t gated = by_state(g_n_state, f, st, sizeof st), nheld = by_state(g_n_held, f, held, sizeof held);
    uint64_t nnopose = by_state(g_n_nopose, f, nopose, sizeof nopose);
    uint64_t kept = gated + nnopose + g_n_hidden + g_n_car + g_n_nokey + g_n_missing + g_n_nogpu + g_n_full + g_n_clipmiss +
                    g_n_noscale + g_n_unread;
    fprintf(stderr, "[3d] peds: a frame over %llu frames: %.1f GTA III models (at a door %.1f on the 3D car, %.1f at the GTA2 "
            "door point (door fallback); victims %.1f; holds %.1f; lying %.1f (dead %.1f), falling %.1f, getting up %.1f, "
            "no fall clip %.1f; held %.1f by state:%s), sprites %.1f (by state:%s; no pose to hold by state:%s; hidden %.1f, "
            "in a car %.1f, no model in the table %.1f, not in the cache %.1f, no GPU model %.1f, pool full %.1f, clip missing "
            "%.1f, no scale %.1f, not read %.1f); seated %.1f drivers, %.1f passengers (shuffles %.1f); not seated: no seat "
            "%.1f, past 3 %.1f, the car not a model %.1f, no model or clip %.1f; armed %.1f (weapons drawn %.1f; not drawn: "
            "no cars cache %.1f, an old cars cache %.1f, not in it %.1f, no SRhand %.1f, not made on the GPU %.1f), firing "
            "or a bat raised (the weapon's clip) %.1f, punching %.1f, throwing %.1f, unknown weapon types %.1f, combat clip "
            "missing %.1f, no upper body %.1f; weapons with no muzzle point %.1f, muzzles past %d a frame %llu\n",
            (unsigned long long)g_rep_frames, g_n_model / f, g_n_door3d / f, g_n_doorfb / f, g_n_jacked / f, g_n_hold / f,
            g_n_lying / f, g_n_dead / f, g_n_falling / f, g_n_getup / f, g_n_nofall / f, nheld / f, held,
            kept / f, st, nopose, g_n_hidden / f, g_n_car / f, g_n_nokey / f, g_n_missing / f, g_n_nogpu / f,
            g_n_full / f, g_n_clipmiss / f, g_n_noscale / f, g_n_unread / f, g_n_seat_drv / f, g_n_seat_pas / f,
            g_n_shuffle / f, g_n_seat_none / f, g_n_seat_past / f, g_n_seat_nocar / f, g_n_seat_nomodel / f,
            g_n_armed / f, g_n_wdrawn / f, g_n_wnot[G3PA_W_NO_CACHE] / f, g_n_wnot[G3PA_W_OLD_CACHE] / f,
            g_n_wnot[G3PA_W_NO_MODEL] / f, g_n_wnot[G3PA_W_NO_HAND] / f, g_n_wnot[G3PA_W_NO_GPU] / f, g_n_wclip / f,
            g_n_punch / f, g_n_throw / f, g_n_wunknown / f, g_n_armclip / f, g_n_noupper / f, g_n_nomuzzle / f, V3D_MUZZLES,
            (unsigned long long)g_n_muzzle_lost);
    g_rep_t0 = t, g_rep_frames = g_n_model = g_n_hidden = g_n_car = g_n_nokey = g_n_missing = g_n_nogpu = g_n_full = g_n_unread = 0;
    g_n_door3d = g_n_doorfb = g_n_jacked = g_n_hold = g_n_clipmiss = g_n_noscale = 0;
    g_n_seat_drv = g_n_seat_pas = g_n_shuffle = g_n_seat_none = g_n_seat_past = g_n_seat_nocar = g_n_seat_nomodel = 0;
    g_n_lying = g_n_dead = g_n_falling = g_n_getup = g_n_nofall = 0;
    g_n_armed = g_n_wclip = g_n_punch = g_n_throw = g_n_wdrawn = g_n_wunknown = g_n_armclip = g_n_noupper = 0;
    g_n_nomuzzle = g_n_muzzle_lost = 0;
    memset(g_n_wnot, 0, sizeof g_n_wnot);
    memset(g_n_state, 0, sizeof g_n_state);
    memset(g_n_held, 0, sizeof g_n_held);
    memset(g_n_nopose, 0, sizeof g_n_nopose);
}

void gta2_view3d_peds_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        cache_close();
        [g_pp release], [g_ds release], [g_smp release], [g_white release];
        g_pp = nil, g_ds = nil, g_smp = nil, g_white = nil, g_gpu = 0;
    } else if (g_open) {
        fprintf(stderr, "[3d] peds: the process leaves from %s; the models are left to its end\n",
                g_draw_thread_set ? "another thread" : "before any 3D frame");
    }
}
