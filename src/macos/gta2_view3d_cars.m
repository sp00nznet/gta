/*
 * gta2_view3d_cars.m - GTA2 in 3D (mode A): the cars drawn with the user's
 * own GTA III models. See gta2_view3d_cars.h.
 *
 * What is drawn, "as close to GTA III as the data allows" (the spec's
 * decisions 3-10):
 *  - the model is fitted to the GTA2 car: scaled so that its length is the
 *    length of the car's image's part that shows (times the table's scale),
 *    on its centre, turned to the car's heading (the image's bottom is the
 *    car's front, as measured: v3d_car_place; plus half a turn if the table
 *    says flip), pitched by the
 *    ground's slope under it (v3d_car_pitch), its wheels' bottom on the
 *    car's z (gta2_view3d_carfit.h);
 *  - its parts are the cache's, all but the extras: GTA III shows one
 *    extraN of a model, here the car's (v3d_car_extra);
 *  - the paint: the model's carcols.dat pair whose primary is nearest the
 *    commonest colour of the GTA2 car's image (g3c_pick_colour), on the
 *    materials GTA III paints (60,255,0 primary, 255,0,175 secondary);
 *  - the light: prelight + ambient + a fixed sun (-0.4, -0.3, 0.85) on the
 *    normal, as RenderWare lights a vehicle, plus GTA III's vehicle env map
 *    ("reflection01", which the converter takes from particle.txd) on the
 *    env-mapped materials, then the game's light of the car (its sprite's
 *    vertex colour, as mode A's box takes it) and the city's fog;
 *  - the wheels: the model's wheel at each wheel_*_dummy, scaled by the
 *    model's wheel scale, the left ones turned to face out, spinning with
 *    the car's speed and the front ones steering with its yaw rate, both
 *    measured from mode A's positions between frames, keyed by the car
 *    (v3d_motion_note);
 *  - the doors, with "3D people" at GTA III too: each GTA2 door of the car's CARI list mapped to the model's
 *    (g3pc_door_map), its part (door_lf* .. door_rr*, its dented pair and its glass) swung about the model's hinge by
 *    V3D_DOOR_MAX_DEG times its opening, eased toward GTA2's door frame (g3pc_door_ease, keyed by the car with its
 *    motion); a door with no hinge or no GTA2 door stays shut. Each drawn car's pose is kept the frame for its people
 *    (gta2_view3d_cars_pose);
 *  - the see-through materials (a material alpha under 255 or a texture
 *    with alpha: GTA III's windows) after every car's solid ones, blended,
 *    far first;
 *  - a car fading out at the view's edge is cut by an ordered dither in its
 *    solid parts, and its see-through ones take the fade's alpha;
 *  - its damage, as GTA2 says it this frame (never latched: a car object
 *    reused for a new car starts intact): the state g3c_car_state gives
 *    from car+0x74 and car+0x8C picks the dented ("_dam") parts of a v2
 *    cache by g3c_part_drawn_dented (smoking: the bonnet and front bumper; burning
 *    and blown up: every part that has one; and by corner, the car's dent mask
 *    car+8 & G3C_DENT_MASK, turned by g3c_dents_flip for a flipped entry: the
 *    wing, bumper, bonnet or boot of a hit corner, the windscreen, a door when
 *    both its corners are hit; the respray clears the mask and the _ok parts
 *    are back), and a blown-up car (from the
 *    explosion on, 0x7D01, the spec's decision 1) or a wreck the game places
 *    (the table's burnt) is drawn charred, as GTA III draws a wreck: the
 *    paint near black, the textures darkened, no env map, the prelight
 *    halved (CHAR_*; tuned by eye against GTA III); a placed wreck is also
 *    always dented (g3c_dent_state);
 *  - a smoking, burning or wrecked car gives off GTA III's engine smoke and
 *    fire at its model's engine point (gta2_view3d_fx.h), the wreck only
 *    once GTA2 lights its own fire (car+0xA9, the countdown to the wreck's
 *    sprite, back at 0): none during the explosion, as in GTA2; a placed
 *    wreck never (g3c_emit_state): only the fire GTA2 draws for it;
 *  - the delta mask (car+8, which sub_0044B0C0 compares at 0x0044B0C3) is read every frame (fx_read) and its bits are the
 *    traced ones (cardetail Task 1): 0..3 the dents rear right, rear left, front left, front right, 4 the windscreen
 *    (G3C_DENT_*, drawn here); 5/22 the brake lights and 6/23 the headlights (on every model, the pop-up one too: its
 *    11..14/28..31 are the lamp rising, on any other model the doors 2 and 3 frames), drawn here as GTA III's coronas
 *    (car_lights); 16 the siren's phase B and 15 its phase A, the roof lights with the headlights (CARI +0x0C & 4), the
 *    for-hire light (& 0x20) or a roof decal (& 0x40, no light: v3d_carlight_not_light); 17/18 the rear emergency
 *    lights; 7..10/24..27 and 11..14/28..31 the doors' frames. gta2_view3d_carlight.h has the rules and the addresses.
 *    A lamp broken by a dent is a bit the game cleared, so it stays dark; a charred car shows no light. The roof and
 *    rear lights (15..18), which GTA III's models have no dummy for, are coronas at the place and in the colour GTA2's
 *    own picture of the car gives them (roof_measure: once a key and style), lit while their bit is, so the siren
 *    alternates as the game's.
 *
 * Resources: the cache (CPU) is read at start (gta2_main.c) or when the
 * option is turned on, and freed when it is turned off, all on the drawing
 * thread but the start. A model's GPU buffers (its parts' vertices put into
 * the model's space, and their indices) are made at its first draw and kept,
 * by model, in g_gm; textures likewise, in g_tex, BC1/2/3 as Metal's BC
 * formats. They go when the cache does. At exit (gta2_view3d_cars_exit) the
 * drawing thread frees everything; another thread (quit_grace, the
 * watchdog) only stops the drawing, the rest going with the process, as
 * gta2_view3d.m does with its own objects.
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
#include "win32hle.h"
#include "gta2_cars3d.h"
#include "gta2_peds3d_car.h"
#include "gta2_view3d_carfit.h"
#include "gta2_view3d.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_carlight.h"
#include "gta2_view3d_corona.h"
#include "gta2_view3d_fx.h"
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_shaders.metal.h"

int gta_menu_gta2_cars3d(void);                                   /* gta_menu.c: 1 GTA III models, 0 boxes */
int gta_menu_gta2_fx3d(void);                                     /* ...1 GTA III effects (which take their textures from this cache) */
int gta_menu_gta2_water3d(void);                                  /* ...1 GTA III water (its texture, water_old, from this cache too) */
int gta_menu_gta2_peds3d(void);                                   /* ...1 GTA III people (the doors swing only with both) */
const char *gta_menu_gta2_cars3d_dir(char *buf, size_t n);        /* ...the cache folder */
const char *gta_menu_gta2_dir(char *buf, size_t n);               /* ...the ini's folder */

#define PI_F 3.14159265358979f
#define AMBIENT 0.55f
#define SUN 0.6f
#define ENV_STRENGTH 0.3f
#define KEYS 512                                     /* keys with their model looked up once (models are bytes; the fallback is 256+) */
#define MAX_EXTRAS 16                                /* extraN parts kept a model (GTA III's have up to 6) */
#define MAX_TRANS 4096                               /* see-through draws a frame */
#define MAX_POSES 512                                /* cars whose drawn pose is kept a frame, for their people */
/* A burnt car (GTA III's wreck, by eye against it): the paint (both colours) this near black, the
 * textures and the untextured materials times CHAR_TEX, the prelight times CHAR_PRE, no env map. */
#define CHAR_PAINT (12.0f / 255.0f)
#define CHAR_TEX 0.22f
#define CHAR_PRE 0.5f
#define ENGINE_LIFT 0.06f                            /* blocks over the engine point: the particles start at the bonnet, not in it */

typedef struct {
    uint32_t first, count;                           /* in the model's index buffer */
    uint32_t tex;
    int16_t part;
    uint8_t paint, env, trans;
    int8_t door;                                     /* the G3C_DOOR_* its part swings with (door_lf* .. door_rr*, the model
                                                        having that hinge), else -1 */
    float rgba[4];
} item_t;
typedef struct {
    int state;                                       /* 0 not made, 1 made, -1 could not be */
    id<MTLBuffer> vb, ib;
    item_t *items;
    int nitems;
    int extra[MAX_EXTRAS];                           /* the parts named extraN */
    int nextra;
    int wheel;                                       /* the wheel model's index, -1 none */
    float centre[3], radius;                         /* (a wheel model's) bbox centre and half its height */
} gmodel_t;

static g3c_cache_t g_c;
static g3c_table_t g_t;
static int g_open;                                   /* the cache and the table read */
static int g_failed;                                 /* ...could not be, said; tried again when an option (cars, effects, water) changes (g3c_retry_latch) */
static int g_want_said = -1;
static int g_seen_cars = -1, g_seen_fx = -1;         /* the options g_failed was last judged against (cars: cars or people; fx: effects or water) */
static int g_exit;                                   /* the process is leaving: nothing more is drawn */
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static gmodel_t *g_gm;
static id<MTLTexture> *g_tex;
static int8_t *g_tex_state;                          /* 0 not made, 1 made, -1 could not be */
static int g_env = -1;                               /* the env map's texture, -1 none */
static int g_shad[2] = { -1, -1 };                   /* GTA III's blob shadows, shad_car and shad_ped (gta2_view3d_shadow.m), -1 none */
static int g_water = -1;                             /* GTA III's water_old (gta2_view3d_water.m), -1 none */
static int g_corona = -1;                            /* GTA III's corona (particle.txd), the car lights' glow, -1 none */
static int g_keymodel[KEYS];                         /* -2 not looked up; -1 box; else the model */
static float g_key_scale[KEYS];                      /* each key's stable fit scale (g3pc_key_scale), 0 not yet; zeroed with the cache */
static id<MTLRenderPipelineState> g_pp_solid, g_pp_trans;
static id<MTLDepthStencilState> g_ds_write, g_ds_test;
static id<MTLSamplerState> g_smp;
static id<MTLTexture> g_white;
static int g_gpu;                                    /* 1 made, -1 could not be */
static v3d_motions_t g_motion;

/* The frame's state. */
static int g_frame_ok;
static uint8_t g_u[256];
static size_t g_ulen;
static float g_camx[4], g_camy[4];
static double g_game_t;
static const v3d_dmap_t *g_map;
typedef struct { float d; int gm; float m[16]; float col[2][4]; float shade[4]; uint32_t first; int charred; } trans_t;
static trans_t *g_trans;
static int g_ntrans, g_trans_lost, g_trans_next, g_trans_sorted;   /* the queue, and how far gta2_view3d_cars_glass drew it */
typedef struct { uint32_t car; v3d_car_pose_t pose; } pose_rec_t;
static pose_rec_t g_pose[MAX_POSES];                 /* the cars drawn as models this frame (gta2_view3d_cars_pose) */
static int g_npose;
static v3d_headlight_t g_head[V3D_HEADLIGHTS_MAX];   /* the frame's lit headlights (gta2_view3d_cars_headlights) */
static int g_nhead;
static int g_cl_slot;                                /* the corona's slot this frame: -2 not asked yet, -1 none */
/* The roof and rear lights' places (roof_measure), a key's ROOF_A, ROOF_B, REAR_R, REAR_L (deltas 15..18): kept against
 * the style and level, the car's sprite and the model they were measured on; cleared with the cache. */
#define ROOF_N 4
typedef struct {
    int8_t state;                                    /* 1 measured; 0 the sprite has no such delta; -1 cannot be */
    float p[3];                                      /* model space, the top of the solid mesh there (flip applied) */
    float rgb[3];                                    /* the delta's brightest pixels, 0..1 */
} roof_pt_t;
typedef struct {
    uint8_t done;                                    /* measured for id, sprite and mi */
    uint8_t waiting;                                 /* drawn, not measured yet: no known part or a door open so far */
    uint32_t id[2], sprite;
    int mi;
    roof_pt_t d[ROOF_N];
} roof_key_t;
static roof_key_t g_roof[KEYS];
static uint8_t g_roof_runs[65536];                   /* a delta's runs (a u16 size at most) while one is measured */

/* The 5 s line's counts. */
static uint32_t g_rep_t0;
static uint64_t g_rep_frames, g_n_model, g_n_none, g_n_noentry, g_n_missing, g_n_nogpu, g_n_nokey;
/* ...and the car lights': heads, brakes and roof/rear lights drawn (queued as coronas), lit lamps with no point (the
 * model lacks the dummy; a roof/rear light whose delta the sprite has not or that could not be placed), lit lamps not
 * drawn for want of the corona (an old cache), ROOF/REAR bits that are no light (v3d_carlight_not_light), headlights
 * past the list */
static uint64_t g_n_cl_head, g_n_cl_brake, g_n_cl_roof, g_n_cl_nopoint, g_n_cl_nocorona, g_n_cl_notlight, g_n_head_lost;
static uint64_t g_n_cl_nopart;                       /* lit roof/rear lights of a key not measured yet (roof_measure waits) */

/* GTA2_3D_CHECK=vehicles2: once a second, one frame's trains, trucks and trailers, where they are and what drew
 * them, from the v3d_car_t the draw gets (nothing else is read, nothing written). A trailer (55, 65, 66) with a cab
 * (63, 64) within V2_HITCH blocks says which of its ends faces the cab: front if its forward points at the cab's
 * centre. A car whose centre lies on a 66 (the transporter) says its height over it. */
#define V2_MAX 64                                    /* cars kept of the logged frame; past it they are counted, not kept */
#define V2_HITCH 2.5f
typedef struct { uint32_t car; int key, mi; v3d_car_place_t pl; uint16_t damage; uint8_t stage; } v2_car_t;
static int g_v2 = -1;                                /* the check on (-1 not read yet) */
static int g_v2_frame;                               /* this frame is the one logged */
static uint32_t g_v2_t0;
static v2_car_t g_v2_cars[V2_MAX];
static int g_v2_n, g_v2_lost;

/* ---- the cache ---- */

static void gpu_models_free(void) {
    for (uint32_t i = 0; g_gm && i < g_c.nmodels; i++) {
        [g_gm[i].vb release], [g_gm[i].ib release];
        free(g_gm[i].items);
    }
    free(g_gm), g_gm = NULL;
    for (uint32_t i = 0; g_tex && i < g_c.ntextures; i++) [g_tex[i] release];
    free(g_tex), g_tex = NULL;
    free(g_tex_state), g_tex_state = NULL;
}

static void cache_close(void) {
    if (!g_open) return;
    gpu_models_free();
    g3c_table_free(&g_t);
    g3c_close(&g_c);
    g_open = 0, g_env = -1, g_shad[0] = g_shad[1] = -1, g_water = -1, g_corona = -1;
    memset(&g_motion, 0, sizeof g_motion);
    memset(g_roof, 0, sizeof g_roof);                /* measured on this cache's models */
    memset(g_key_scale, 0, sizeof g_key_scale);
}

static int exists(const char *path) { struct stat st; return stat(path, &st) == 0; }

static void cache_open(void) {
    char dir[PATH_MAX], idir[PATH_MAX], table[PATH_MAX], why[512];
    if (!gta_menu_gta2_cars3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] cars: no folder for the GTA III models (no ini path); the cars are drawn as boxes\n");
        g_failed = 1;
        return;
    }
    snprintf(table, sizeof table, "%s/gta2-gta3-cars.txt", dir);
    if (!exists(table) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(table, sizeof table, "%s/gta2-gta3-cars.txt", idir);
    if (g3c_open(&g_c, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] cars: %s; the cars are drawn as boxes (convert your own GTA III Xbox disc: "
                "python3 tools/gta3_xbox_cars.py convert <iso> %s)\n", why, dir);
        g_failed = 1;
        return;
    }
    if (g_c.version < 3) fprintf(stderr, "[3d] cars: convert again for GTA III doors, seats and weapons (the cache is v%u; they need v3)\n", g_c.version);
    if (g3c_table_load(&g_t, table, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] cars: the table: %s; the cars are drawn as boxes\n", why);
        g3c_close(&g_c);
        g_failed = 1;
        return;
    }
    g_gm = calloc(g_c.nmodels ? g_c.nmodels : 1, sizeof *g_gm);
    g_tex = calloc(g_c.ntextures ? g_c.ntextures : 1, sizeof *g_tex);
    g_tex_state = calloc(g_c.ntextures ? g_c.ntextures : 1, 1);
    if (!g_gm || !g_tex || !g_tex_state) {
        free(g_gm), free(g_tex), free(g_tex_state), g_gm = NULL, g_tex = NULL, g_tex_state = NULL;
        g3c_table_free(&g_t), g3c_close(&g_c);
        fprintf(stderr, "[3d] cars: no memory for the models' state; the cars are drawn as boxes\n");
        g_failed = 1;
        return;
    }
    for (int k = 0; k < KEYS; k++) g_keymodel[k] = -2;
    g_env = -1, g_shad[0] = g_shad[1] = -1, g_water = -1, g_corona = -1;
    for (uint32_t i = 0; i < g_c.ntextures; i++) {
        if (!strcasecmp(g_c.textures[i].name, "reflection01") || !strcasecmp(g_c.textures[i].name, "xvehicleenv128")) g_env = (int)i;
        if (!strcasecmp(g_c.textures[i].name, "shad_car")) g_shad[0] = (int)i;
        if (!strcasecmp(g_c.textures[i].name, "shad_ped")) g_shad[1] = (int)i;
        if (!strcasecmp(g_c.textures[i].name, "water_old")) g_water = (int)i;
        if (!strcasecmp(g_c.textures[i].name, "corona")) g_corona = (int)i;
    }
    g_open = 1, g_failed = 0;
    fprintf(stderr, "[3d] cars: GTA III models from %s: %u models, %u textures (disc %.12s...), env map %s; the table %s, %zu entries\n",
            dir, g_c.nmodels, g_c.ntextures, g_c.sha256, g_env >= 0 ? g_c.textures[g_env].name : "none (paint without reflections)",
            table, g_t.n);
    if (g_corona < 0) fprintf(stderr, "[3d] cars: convert again for GTA III car lights (the cache has no corona)\n");
}

void gta2_view3d_cars_start(void) {
    if (!g_gta2_3d_want) return;                     /* read at the first 3D frame, if F9 turns the view on */
    if (gta_menu_gta2_cars3d() || gta_menu_gta2_fx3d() || gta_menu_gta2_water3d() || gta_menu_gta2_peds3d()) cache_open();
    if (!gta_menu_gta2_cars3d()) fprintf(stderr, "[3d] cars: boxes (the option: [game] cars3d=boxes)\n");
    g_want_said = gta_menu_gta2_cars3d();
    g_seen_cars = gta_menu_gta2_cars3d() || gta_menu_gta2_peds3d(), g_seen_fx = gta_menu_gta2_fx3d() || gta_menu_gta2_water3d();   /* a failure just said is not tried again at once */
}

/* ---- the GPU ---- */

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_cars_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] cars: the shaders did not compile: %s; the cars are drawn as boxes\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_car_vs"], f = [lib newFunctionWithName:@"v3d_car_fs"];
        for (int t = 0; t < 2; t++) {
            MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = v, d.fragmentFunction = f;
            d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
            d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            if (t) {
                d.colorAttachments[0].blendingEnabled = YES;
                d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
                d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor =
                    MTLBlendFactorOneMinusSourceAlpha;
            }
            id<MTLRenderPipelineState> p = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
            if (!p) fprintf(stderr, "[3d] cars: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
            if (t) g_pp_trans = p; else g_pp_solid = p;
            [d release];
        }
        [v release], [f release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = YES;
        g_ds_write = [dev newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = NO;
        g_ds_test = [dev newDepthStencilStateWithDescriptor:dd];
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
    if (!g_pp_solid || !g_pp_trans || !g_ds_write || !g_ds_test || !g_smp || !g_white) {
        fprintf(stderr, "[3d] cars: no pipelines; the cars are drawn as boxes\n");
        return -1;
    }
    g_gpu = 1;
    return 0;
}

/* A cache texture (textures.bin's G3TX, BGRA8 or BC1/2/3 with its mip chain) on the GPU, retained; nil if it
 * cannot be (said once a kind, under who's prefix). The people's cache (gta2_view3d_peds.m) has the same format. */
id<MTLTexture> gta2_view3d_g3_texture_make(id<MTLDevice> dev, const g3c_texture_t *t, const char *who) {
    static const MTLPixelFormat fmt[4] = { MTLPixelFormatBGRA8Unorm, MTLPixelFormatBC1_RGBA, MTLPixelFormatBC2_RGBA, MTLPixelFormatBC3_RGBA };
    static const uint32_t block[4] = { 0, 8, 16, 16 };
    if (t->format > 3) return nil;
    if (t->format && !dev.supportsBCTextureCompression) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: this GPU has no BC textures; those materials are drawn untextured\n", who);
        return nil;
    }
    uint32_t full = 1;                               /* a full chain's levels: log2(max(w, h)) + 1 */
    for (uint32_t s = t->w > t->h ? t->w : t->h; s > 1; s >>= 1) full++;
    uint32_t mips = t->mips ? t->mips : 1;
    if (mips > full) {                               /* more levels than the size has: the extra ones are not drawn */
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: texture %s (%ux%u) has %u mip levels, %u at most; %u used\n",
                                     who, t->name, t->w, t->h, mips, full, full);
        mips = full;
    }
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:fmt[t->format] width:t->w height:t->h mipmapped:mips > 1];
    d.mipmapLevelCount = mips;
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> x = [dev newTextureWithDescriptor:d];
    if (!x) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] %s: texture %s (%ux%u) could not be made; drawn untextured\n", who, t->name, t->w, t->h);
        return nil;
    }
    const uint8_t *p = t->data;
    uint32_t w = t->w, h = t->h;
    for (uint32_t l = 0; l < d.mipmapLevelCount; l++) {
        NSUInteger row = t->format ? (NSUInteger)((w + 3) / 4) * block[t->format] : (NSUInteger)w * 4;
        NSUInteger rows = t->format ? (NSUInteger)((h + 3) / 4) : h;
        [x replaceRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:l withBytes:p bytesPerRow:row];
        p += row * rows;
        w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1;
    }
    return x;
}

/* The cache's texture i on the GPU, made at its first use; nil if it cannot be (said once a kind). */
static id<MTLTexture> texture(id<MTLDevice> dev, uint32_t i) {
    if (i >= g_c.ntextures) return nil;
    if (g_tex_state[i]) return g_tex_state[i] > 0 ? g_tex[i] : nil;
    g_tex_state[i] = -1;
    id<MTLTexture> x = gta2_view3d_g3_texture_make(dev, &g_c.textures[i], "cars");
    if (!x) return nil;
    g_tex[i] = x, g_tex_state[i] = 1;
    return x;
}

/* The G3C_DOOR_* a part named door_lf*, door_rf*, door_lr* or door_rr* swings with (its dented "_dam" pair too), when
 * the model has that door's hinge (door_mask); else -1. */
static int8_t part_door(const g3c_model_t *m, const char *name) {
    static const char *const stem[G3C_DOORS] = { "door_lf", "door_rf", "door_lr", "door_rr" };
    for (int g = 0; g < G3C_DOORS; g++)
        if (!strncmp(name, stem[g], 7)) return m->door_mask & (1u << g) ? (int8_t)g : -1;
    return -1;
}

/* A model's buffers: its parts' vertices put into the model's space (the
 * part's 3x4, the normal by its 3x3), their indices made the model's; an
 * item a sub-mesh. -1 if it cannot be made (said once). */
static int model_make(id<MTLDevice> dev, int mi) {
    gmodel_t *g = &g_gm[mi];
    if (g->state) return g->state > 0 ? 0 : -1;
    g->state = -1;
    const g3c_model_t *m = &g_c.models[mi];
    size_t nv = 0, ni = 0, ns = 0;
    for (uint32_t p = 0; p < m->nparts; p++) nv += m->parts[p].nverts, ni += m->parts[p].nidx, ns += m->parts[p].nsub;
    g3c_vertex_t *v = malloc(sizeof *v * (nv ? nv : 1));
    uint32_t *ix = malloc(sizeof *ix * (ni ? ni : 1));
    g->items = calloc(ns ? ns : 1, sizeof *g->items);
    if (!v || !ix || !g->items) {
        free(v), free(ix), free(g->items), g->items = NULL;
        fprintf(stderr, "[3d] cars: no memory for %s; drawn as boxes\n", m->name);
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
        /* every part, the dented ones (v2) too: which are drawn is the car's state's (g3c_part_drawn) */
        int8_t door = part_door(m, pt->name);
        for (uint32_t s = 0; s < pt->nsub; s++) {
            const g3c_sub_t *sb = &pt->subs[s];
            item_t *it = &g->items[g->nitems++];
            it->first = (uint32_t)oi + sb->first, it->count = sb->count, it->tex = sb->tex, it->part = (int16_t)p;
            it->paint = sb->paint, it->env = sb->envmap, it->door = door;
            for (int c = 0; c < 4; c++) it->rgba[c] = sb->rgba[c] / 255.0f;
            it->trans = sb->rgba[3] < 255 || (sb->tex < g_c.ntextures && (g_c.textures[sb->tex].flags & 1));
        }
        if (!strncmp(pt->name, "extra", 5) && g->nextra < MAX_EXTRAS) g->extra[g->nextra++] = (int)p;
        ov += pt->nverts, oi += pt->nidx;
    }
    g->vb = nv ? [dev newBufferWithBytes:v length:sizeof *v * nv options:MTLResourceStorageModeShared] : nil;
    g->ib = ni ? [dev newBufferWithBytes:ix length:sizeof *ix * ni options:MTLResourceStorageModeShared] : nil;
    free(v), free(ix);
    if (!g->vb || !g->ib) {
        [g->vb release], [g->ib release], g->vb = g->ib = nil;
        free(g->items), g->items = NULL, g->nitems = 0;
        fprintf(stderr, "[3d] cars: no GPU buffers for %s; drawn as boxes\n", m->name);
        return -1;
    }
    for (int c = 0; c < 3; c++) g->centre[c] = 0.5f * (m->bbox_min[c] + m->bbox_max[c]);
    g->radius = 0.5f * (m->bbox_max[2] - m->bbox_min[2]);
    g->wheel = -1;
    if (m->wheel_name[0]) {
        const g3c_model_t *w = g3c_model(&g_c, m->wheel_name);
        if (w && model_make(dev, (int)(w - g_c.models)) == 0) g->wheel = (int)(w - g_c.models);
        else {
            static int said;
            if (!said) said = 1, fprintf(stderr, "[3d] cars: %s's wheel %s is not in the cache or not drawable; drawn without wheels\n",
                                         m->name, m->wheel_name);
        }
    }
    g->state = 1;
    return 0;
}

/* ---- matrices (column-major, m[col * 4 + row]) ---- */
static void mul(const float a[16], const float b[16], float o[16]) {
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++) {
            float s = 0;
            for (int j = 0; j < 4; j++) s += a[j * 4 + k] * b[c * 4 + j];
            r[c * 4 + k] = s;
        }
    memcpy(o, r, sizeof r);
}
/* translate(t) * rot_z(z) * rot_x(x) * scale(s) * translate(-c) */
static void wheel_local(const float t[3], float z, float x, float s, const float c[3], float o[16]) {
    float cz = cosf(z), sz = sinf(z), cx = cosf(x), sx = sinf(x);
    float r[9] = { cz, sz, 0, -sz * cx, cz * cx, sx, sz * sx, -cz * sx, cx };   /* columns of rot_z * rot_x */
    memset(o, 0, 16 * sizeof(float));
    for (int col = 0; col < 3; col++)
        for (int row = 0; row < 3; row++) o[col * 4 + row] = r[col * 3 + row] * s;
    for (int row = 0; row < 3; row++) o[12 + row] = t[row] - (o[row] * c[0] + o[4 + row] * c[1] + o[8 + row] * c[2]);
    o[15] = 1;
}

/* ---- drawing ---- */
typedef struct { float m[16]; float col[4]; float shade[4]; float sun[4]; float light[4]; float camx[4]; float camy[4]; float misc[4]; } cd_t;

static void cd_base(cd_t *d, const float m[16], const float shade[4], int dither) {
    memcpy(d->m, m, sizeof d->m);
    memcpy(d->shade, shade, sizeof d->shade);
    float s[3] = { -0.4f, -0.3f, 0.85f }, l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    d->sun[0] = s[0] / l, d->sun[1] = s[1] / l, d->sun[2] = s[2] / l, d->sun[3] = 0;
    memcpy(d->camx, g_camx, sizeof d->camx), memcpy(d->camy, g_camy, sizeof d->camy);
    d->misc[0] = dither ? 1.0f : 0.0f, d->misc[1] = d->misc[2] = d->misc[3] = 1.0f;
}

static void draw_item(id<MTLRenderCommandEncoder> e, id<MTLDevice> dev, const gmodel_t *g, const item_t *it, cd_t *d,
                      const float col[2][4], int charred) {
    static const float burnt[4] = { CHAR_PAINT, CHAR_PAINT, CHAR_PAINT, 1 };
    int paint = it->paint == 1 || it->paint == 2;
    const float *c = paint ? (charred ? burnt : col[it->paint - 1]) : it->rgba;
    d->col[0] = c[0], d->col[1] = c[1], d->col[2] = c[2], d->col[3] = it->rgba[3];
    id<MTLTexture> t = it->tex != G3C_NO_TEXTURE ? texture(dev, it->tex) : nil;
    d->light[0] = AMBIENT, d->light[1] = SUN, d->light[2] = t ? 1.0f : 0.0f;
    d->misc[1] = charred ? CHAR_TEX : 1.0f, d->misc[2] = charred ? CHAR_PRE : 1.0f;
    d->misc[3] = charred && !paint ? CHAR_TEX : 1.0f;   /* an untextured paint is CHAR_PAINT already */
    id<MTLTexture> env = it->env && g_env >= 0 && !charred ? texture(dev, (uint32_t)g_env) : nil;
    d->light[3] = env ? ENV_STRENGTH : 0.0f;
    [e setVertexBytes:d length:sizeof *d atIndex:2];
    [e setFragmentBytes:d length:sizeof *d atIndex:1];
    [e setFragmentTexture:t ? t : g_white atIndex:0];
    [e setFragmentTexture:env ? env : g_white atIndex:1];
    [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:it->count indexType:MTLIndexTypeUInt32 indexBuffer:g->ib
           indexBufferOffset:(NSUInteger)it->first * 4];
}

static void bind_frame(id<MTLRenderCommandEncoder> e, int trans) {
    [e setRenderPipelineState:trans ? g_pp_trans : g_pp_solid];
    [e setDepthStencilState:trans ? g_ds_test : g_ds_write];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:g_u length:g_ulen atIndex:1];
    [e setFragmentBytes:g_u length:g_ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
}

/* A model's solid items (or all, see-through ones queued), extras but the chosen one left out, and of a
 * part and its dented pair the one the car's state and its dents take (g3c_part_drawn_dented; a swung door is the
 * one drawn, ok or dam). An item of a door in the swung mask
 * (bit 1 << G3C_DOOR_*) is drawn, or its glass queued, with that door's matrix door_m[g]; door_m NULL or swung 0:
 * every item with m. */
static void draw_model(id<MTLRenderCommandEncoder> e, id<MTLDevice> dev, int mi, const float m[16], const float col[2][4],
                       const float shade[4], int extra_part, float dist, int state, int charred,
                       const float door_m[][16], unsigned swung, uint32_t dents) {
    gmodel_t *g = &g_gm[mi];
    const g3c_model_t *md = &g_c.models[mi];
    cd_t d;
    cd_base(&d, m, shade, shade[3] < 0.999f);
    const float *bound = m;                          /* the matrix in d */
    [e setVertexBuffer:g->vb offset:0 atIndex:0];
    for (int i = 0; i < g->nitems; i++) {
        const item_t *it = &g->items[i];
        int skip = !g3c_part_drawn_dented(md, (uint32_t)it->part, state, dents);
        for (int k = 0; k < g->nextra; k++) skip |= g->extra[k] == it->part && it->part != extra_part;
        if (skip) continue;
        const float *im = door_m && it->door >= 0 && (swung >> it->door & 1u) ? door_m[it->door] : m;
        if (it->trans) {
            if (g_ntrans == MAX_TRANS) { g_trans_lost++; continue; }
            trans_t *q = &g_trans[g_ntrans++];
            q->d = dist, q->gm = mi, memcpy(q->m, im, sizeof q->m), memcpy(q->col, col, sizeof q->col);
            memcpy(q->shade, shade, sizeof q->shade), q->first = (uint32_t)i, q->charred = charred;
            continue;
        }
        if (im != bound) memcpy(d.m, im, sizeof d.m), bound = im;
        draw_item(e, dev, g, it, &d, col, charred);
    }
}

int gta2_view3d_cars_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, const float view[16], double game_t,
                           const v3d_dmap_t *map) {
    g_frame_ok = 0, g_ntrans = 0, g_trans_next = 0, g_trans_sorted = 0, g_npose = 0, g_nhead = 0, g_cl_slot = -2;
    if (g_exit) return 0;
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
    int want = gta_menu_gta2_cars3d(), fx = gta_menu_gta2_fx3d(), water = gta_menu_gta2_water3d(), people = gta_menu_gta2_peds3d();
    if (want != g_want_said) {
        fprintf(stderr, "[3d] cars: %s (the option)\n", want ? "GTA III models" : "boxes");
        g_want_said = want;
    }
    /* the view's rows: the camera's right and up, for the env map; set before any return, so that a weapon in a hand
     * (gta2_view3d_cars_weapon, after this in the same pass) has this pass's camera with "3D cars" on boxes too */
    g_camx[0] = view[0], g_camx[1] = view[4], g_camx[2] = view[8], g_camx[3] = 0;
    g_camy[0] = view[1], g_camy[1] = view[5], g_camy[2] = view[9], g_camy[3] = 0;
    g_failed = g3c_retry_latch(g_failed, &g_seen_cars, &g_seen_fx, want || people, fx || water);   /* an option changed: tried again */
    if (!want && !fx && !water && !people) {         /* the effects, the water and the people (their weapons) use the cache too */
        if (g_open) cache_close(), fprintf(stderr, "[3d] cars: the GTA III models freed\n");
        return 0;
    }
    if (!g_open && !g_failed) cache_open();
    if (!g_open || !want) return 0;                  /* boxes: the cache kept for the effects, the water or the people alone */
    id<MTLDevice> dev = enc.device;
    if (gpu_init(dev) != 0) return 0;
    if (!g_trans && !(g_trans = malloc(sizeof *g_trans * MAX_TRANS))) return 0;
    if (ulen > sizeof g_u) return 0;
    memcpy(g_u, u, ulen), g_ulen = ulen;
    g_game_t = game_t, g_map = map;
    v3d_motion_frame(&g_motion);
    g_rep_frames++;
    if (g_v2 < 0) g_v2 = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "vehicles2");
    if (g_v2) {
        uint32_t now = hle_ticks_ms();
        if (!g_v2_t0) g_v2_t0 = now;
        g_v2_frame = now - g_v2_t0 >= 1000, g_v2_n = 0, g_v2_lost = 0;
    }
    bind_frame(enc, 0);
    g_frame_ok = 1;
    return 1;
}

/* The model for a key, said once a key (keys past KEYS: once in all): -1 a box. */
static int model_of(int key) {
    if (key < 0) { g_n_nokey++; return -1; }
    if (key < KEYS && g_keymodel[key] != -2) {
        int r = g_keymodel[key];
        if (r == -1) g_n_none++;
        else if (r == -3) g_n_noentry++;
        else if (r == -4) g_n_missing++;
        return r < 0 ? -1 : r;
    }
    static int said_far;
    int say = key < KEYS || !said_far;
    if (key >= KEYS) said_far = 1;
    const g3c_entry_t *en = g3c_table_get(&g_t, key);
    int r;
    if (!en) {
        r = -3, g_n_noentry++;
        if (say) fprintf(stderr, "[3d] cars: key %d has no entry in the table; drawn as a box\n", key);
    } else if (en->none) {
        r = -1, g_n_none++;
        if (say) fprintf(stderr, "[3d] cars: key %d is none in the table; drawn as a box\n", key);
    } else {
        int alt = 0;
        const g3c_model_t *m = g3c_entry_model(&g_c, en, &alt);
        if (!m) {
            r = -4, g_n_missing++;
            if (say) {
                if (en->alt[0]) fprintf(stderr, "[3d] cars: key %d -> %s (or %s), which is not in the cache; drawn as a box\n", key, en->name, en->alt);
                else fprintf(stderr, "[3d] cars: key %d -> %s, which is not in the cache; drawn as a box\n", key, en->name);
            }
        } else {
            r = (int)(m - g_c.models);
            if (say && alt) fprintf(stderr, "[3d] cars: key %d -> %s not in the cache; using %s\n", key, en->name, en->alt);
            if (say) fprintf(stderr, "[3d] cars: key %d -> %s%s%s\n", key, m->name, en->flip ? " (turned)" : "",
                             g3c_entry_scale(en, alt) != 1.0f ? " (scaled)" : "");   /* the or= model: scale 1 */
        }
    }
    if (key < KEYS) g_keymodel[key] = r;
    return r < 0 ? -1 : r;
}

/* GTA2_3D_CHECK=vehicles2: a car of the logged frame kept, with what drew it (mi: the model; -1 a box by the
 * table or the cache, -5 a box for want of its GPU buffers). */
static void v2_note(const v3d_car_t *car, int mi) {
    if (!g_v2_frame) return;
    if (g_v2_n == V2_MAX) { g_v2_lost++; return; }
    v2_car_t *v = &g_v2_cars[g_v2_n++];
    v->car = car->car, v->key = car->key, v->mi = mi, v->damage = car->damage, v->stage = car->stage;
    v3d_car_place(car->corner, &v->pl);
}

/* A key's roof and rear lights' places (g_roof), measured once a key, style and level (and again if the car's sprite
 * or the key's model differs), at the key's first draw with the style at hand and the image's part known: a draw whose
 * part is opaque_part's whole-image fallback (no texels at hand) or whose doors are open (their frames widen the
 * picture) is no measure (v3d_carlight_measure_ready): the key waits, marked, for a later draw, its lit lights counted
 * in the 5 s line, and the keys still waiting named there too. Then, on the CPU: for each of the deltas
 * 15..18 of the car's sprite (gta2_view3d_car_delta: the style's own runs) its pixels' centroid (v3d_delta_centroid,
 * unmirrored: bits under 22) and the colour of its brightest quarter through the sprite's own palette
 * (gta2_view3d_car_sprite: the default one the game registers the sprite with, not the car's remap: a light keeps its
 * colour on a recoloured car), the centroid mapped onto the model's box (v3d_delta_to_model; a flipped entry turns the
 * model half a turn, so the image's part is taken mirrored both ways) and dropped onto the top of the model's solid
 * intact mesh there (v3d_model_top_z). A delta that cannot be read or placed is no corona; the log names the key and
 * model once. NULL for a key past KEYS, a car whose sprite was not read or a key still waiting. */
static const roof_key_t *roof_measure(const v3d_car_t *car, int mi, const g3c_model_t *m, int flip) {
    if (car->key < 0 || car->key >= KEYS || car->sprite == V3D_CAR_NO_SPRITE) return NULL;
    uint32_t id[2];
    gta2_view3d_style_id(id);
    roof_key_t *k = &g_roof[car->key];
    if (k->done && k->id[0] == id[0] && k->id[1] == id[1] && k->sprite == car->sprite && k->mi == mi) return k;
    if (!v3d_carlight_measure_ready(car->part_ok, car->deltas)) {
        k->done = 0, k->waiting = 1;                 /* tried again at the key's next draw */
        return NULL;
    }
    memset(k, 0, sizeof *k);
    k->done = 1, k->id[0] = id[0], k->id[1] = id[1], k->sprite = car->sprite, k->mi = mi;
    int wh[2] = { 0, 0 }, spr = 0;                   /* the sprite's size and palette, read at its first delta: 1 read, -1 not */
    uint32_t pal[256];
    char bad[96] = "";
    size_t nb = 0;
    for (int i = 0; i < ROOF_N; i++) {
        roof_pt_t *d = &k->d[i];
        int dn = v3d_carlight_bit(V3D_CL_ROOF_A + i);
        uint32_t size = 0;
        int r = gta2_view3d_car_delta(car->sprite, dn, g_roof_runs, sizeof g_roof_runs, &size);
        const char *why = NULL;
        float px[2], xy[2], z;
        uint8_t rgb[3];
        if (r == 0) { d->state = 0; continue; }      /* the sprite has no such delta: the car has no such light */
        if (r > 0 && !spr) spr = gta2_view3d_car_sprite(car->sprite, wh, pal) == 0 ? 1 : -1;
        if (r < 0) why = "unread";
        else if (spr < 0) why = "no size or palette";
        else if (v3d_delta_centroid(g_roof_runs, size, wh[0], wh[1], 0, px) <= 0 || v3d_delta_colour(g_roof_runs, size, pal, rgb) <= 0)
            why = "bad runs";
        else {
            if (flip)                                /* the part's mirror both ways: the model's back is the car's front */
                px[0] = (car->part[0] + car->part[2]) * (float)wh[0] - px[0], px[1] = (car->part[1] + car->part[3]) * (float)wh[1] - px[1];
            v3d_delta_to_model(px, wh[0], wh[1], car->part, m, xy);
            if (!v3d_model_top_z(&g_c, m, xy[0], xy[1], &z)) why = "off the model";
        }
        if (why) {
            d->state = -1;
            if (nb < sizeof bad) nb += (size_t)snprintf(bad + nb, sizeof bad - nb, "%s%d %s", nb ? ", " : "", dn, why);
            continue;
        }
        d->state = 1, d->p[0] = xy[0], d->p[1] = xy[1], d->p[2] = z;
        for (int c = 0; c < 3; c++) d->rgb[c] = rgb[c] / 255.0f;
    }
    static uint8_t said[KEYS];
    if (bad[0] && !said[car->key])
        said[car->key] = 1, fprintf(stderr, "[3d] cars: key %d (%s): delta %s of sprite %u; that roof or rear light is not drawn (said once)\n",
                                    car->key, m->name, bad, car->sprite);
    return k;
}

/* A drawn car's lights, as GTA III's coronas: each lamp the delta mask lights (v3d_carlight_lit: 6/23 the heads on
 * every model, the pop-up one too, 5/22 the brakes, 15..18 the roof and rear lights but those that are no light by the
 * car's model and CARI flags), heads and brakes at the model's lamp point (v3d_carlight_point, flip for a turned entry)
 * through the car's matrix mat, white heads and red brakes (V3D_CL_*), intensity the frame's corona brightness times
 * the car's fade (v3d_carlight_intensity); a roof or rear light at its point from GTA2's picture (roof_measure, key's
 * model mi), V3D_CL_ROOF_LIFT up, in its delta's colour, at the car's fade alone (GTA III's sirens show by day), while
 * its bit is lit, so the siren's two phases alternate as the game writes them. A car faded out (alpha 0,
 * outside the draw rectangle) shows nothing and is not counted; a lamp whose intensity is 0 (a dark frame) queues no
 * corona and is not counted as drawn. A lit headlight of a visible car goes into the frame's list for the sky's beam
 * (fwd: the car's forward), the corona drawn or not. Only for a car drawn as a model, so only with "3D cars" at GTA
 * III; the caller leaves out a charred car. */
static void car_lights(id<MTLDevice> dev, const v3d_car_t *car, int mi, const g3c_model_t *m, const float mat[16], int flip,
                       const float fwd[2]) {
    static const float head_rgb[3] = V3D_CL_HEAD_RGB, brake_rgb[3] = V3D_CL_BRAKE_RGB;
    const uint32_t heads_brakes = 1u << V3D_CL_HEAD_L | 1u << V3D_CL_HEAD_R | 1u << V3D_CL_BRAKE_L | 1u << V3D_CL_BRAKE_R;
    const roof_key_t *rk = roof_measure(car, mi, m, flip);   /* at the key's first draw (and on a new style) */
    if (!(car->alpha > 0)) return;                   /* faded out: no lamp shows, none is counted */
    int model = car->key >= 0 && car->key < 256 ? car->key : -1;
    uint32_t lit = v3d_carlight_lit(car->deltas, model, car->cari[0]);
    g_n_cl_notlight += (uint64_t)__builtin_popcount(v3d_carlight_lit(car->deltas, -1, 0) & ~lit);
    if (!lit) return;
    if (g_cl_slot == -2) {                           /* the first lit lamp of the frame asks for the corona's slot */
        id<MTLTexture> t = g_corona >= 0 ? texture(dev, (uint32_t)g_corona) : nil;
        g_cl_slot = t ? gta2_view3d_corona_slot(t) : -1;
    }
    float bright = gta2_view3d_corona_bright();
    for (int l = V3D_CL_HEAD_L; l <= V3D_CL_BRAKE_R && (lit & heads_brakes); l++) {
        if (!(lit >> l & 1u)) continue;
        float p[3], w[3];
        if (!v3d_carlight_point(m, l, flip, p)) { g_n_cl_nopoint++; continue; }
        for (int r = 0; r < 3; r++) w[r] = mat[r] * p[0] + mat[4 + r] * p[1] + mat[8 + r] * p[2] + mat[12 + r];
        int head = l == V3D_CL_HEAD_L || l == V3D_CL_HEAD_R;
        if (head && g_nhead < V3D_HEADLIGHTS_MAX) {
            v3d_headlight_t *h = &g_head[g_nhead++];
            memcpy(h->pos, w, sizeof h->pos), h->fwd[0] = fwd[0], h->fwd[1] = fwd[1], h->alpha = car->alpha;
        } else if (head) g_n_head_lost++;
        float in = v3d_carlight_intensity(l, bright, car->alpha);
        if (!(in > 0)) continue;                     /* nothing to add: not pushed (it would count as lost), not counted */
        if (g_cl_slot < 0) { g_n_cl_nocorona++; continue; }
        if (head) gta2_view3d_corona_add(g_cl_slot, w, V3D_CL_HEAD_SIZE, head_rgb, in), g_n_cl_head++;
        else gta2_view3d_corona_add(g_cl_slot, w, V3D_CL_BRAKE_SIZE, brake_rgb, in), g_n_cl_brake++;
    }
    /* the roof and rear lights: at their measured point, V3D_CL_ROOF_LIFT blocks up, in their delta's colour, at the
     * car's fade at any hour (v3d_carlight_intensity: not dimmed by day) */
    for (int i = 0; i < ROOF_N; i++) {
        int l = V3D_CL_ROOF_A + i;
        if (!(lit >> l & 1u)) continue;
        const roof_pt_t *d = rk ? &rk->d[i] : NULL;
        if (!d && car->key >= 0 && car->key < KEYS && g_roof[car->key].waiting) { g_n_cl_nopart++; continue; }
        if (!d || d->state != 1) { g_n_cl_nopoint++; continue; }
        float w[3];
        for (int r = 0; r < 3; r++) w[r] = mat[r] * d->p[0] + mat[4 + r] * d->p[1] + mat[8 + r] * d->p[2] + mat[12 + r];
        w[2] += V3D_CL_ROOF_LIFT;
        float in = v3d_carlight_intensity(l, bright, car->alpha);
        if (!(in > 0)) continue;
        if (g_cl_slot < 0) { g_n_cl_nocorona++; continue; }
        gta2_view3d_corona_add(g_cl_slot, w, V3D_CL_SIREN_SIZE, d->rgb, in), g_n_cl_roof++;
    }
}

int gta2_view3d_cars_draw(id<MTLRenderCommandEncoder> e, const v3d_car_t *car) {
    if (!g_frame_ok) return 0;
    int mi = model_of(car->key);
    if (mi < 0) { v2_note(car, -1); return 0; }
    id<MTLDevice> dev = e.device;
    if (model_make(dev, mi) != 0) { g_n_nogpu++; v2_note(car, -5); return 0; }
    v2_note(car, mi);
    const g3c_model_t *m = &g_c.models[mi];
    const g3c_entry_t *en = g3c_table_get(&g_t, car->key);
    gmodel_t *g = &g_gm[mi];

    v3d_car_place_t pl;
    v3d_car_place(car->corner, &pl);
    float fwd[2] = { pl.fwd[0], pl.fwd[1] };
    float yaw = v3d_car_yaw(fwd);                    /* the heading: 0 north, clockwise */
    float fit[12];
    int used_alt = en && strcmp(m->name, en->name);   /* the or= model: the entry's scale= and at= are its primary's */
    float escale = g3c_entry_scale(en, used_alt);
    g3c_fit(m, pl.len * escale, 1.0f, fit);
    float s = fit[10];                               /* the uniform scale */
    static int peds_check = -1;                      /* GTA2_3D_CHECK=peds: each model's scale once, for the people's */
    static uint8_t said_fit[1024];
    if (peds_check < 0) peds_check = gta2_view3d_check_word("peds");
    if (peds_check && mi < 1024 && !said_fit[mi])
        said_fit[mi] = 1, fprintf(stderr, "[3d] peds check: car fit: key %d -> %s, %.5f blocks a GTA III unit (car length %.3f blocks, table scale %.2f)\n",
                                  car->key, m->name, s, pl.len, escale);
    float pitch = v3d_car_pitch(g_map, &pl);
    /* the model's centre along the sprite's forward (before flip): a trailer or cab against its end of the sprite */
    float shift = g3c_entry_at_shift(en, pl.len, used_alt), mc[3] = { pl.centre[0] + fwd[0] * shift, pl.centre[1] + fwd[1] * shift, pl.centre[2] };
    if (en && en->flip) fwd[0] = -fwd[0], fwd[1] = -fwd[1], pitch = -pitch;   /* half a turn: the model's front is the car's back */
    /* the wheels' bottom on the ground: g3c_fit puts the body's bbox bottom there */
    const gmodel_t *wg = g->wheel >= 0 ? &g_gm[g->wheel] : NULL;
    float wr = wg ? wg->radius * m->wheel_scale : 0, low = m->bbox_min[2];
    for (uint32_t k = 0; wg && k < m->nwheels; k++) if (m->wheels[k].pos[2] - wr < low) low = m->wheels[k].pos[2] - wr;
    float mat[16];
    v3d_car_matrix(fit, s * (m->bbox_min[2] - low), pitch, fwd, mc, mat);

    uint8_t prim[3], sec[3], grey[3] = { 128, 128, 128 };
    g3c_pick_colour(m, car->roof_ok ? car->roof : grey, prim, sec);
    float col[2][4] = { { prim[0] / 255.0f, prim[1] / 255.0f, prim[2] / 255.0f, 1 }, { sec[0] / 255.0f, sec[1] / 255.0f, sec[2] / 255.0f, 1 } };
    float shade[4] = { car->shade[0], car->shade[1], car->shade[2], car->alpha };
    const float *eye = (const float *)(const void *)(g_u + 64);   /* U.eye, after the 4x4 */
    float dist = hypotf(hypotf(mc[0] - eye[0], mc[1] - eye[1]), mc[2] - eye[2]);
    int extra = g->nextra ? g->extra[v3d_car_extra(car->car, g->nextra)] : -1;
    int burnt = en && en->burnt, state = g3c_car_state(car->damage, car->stage), charred = g3c_charred(state, burnt);
    uint32_t dents = car->deltas & G3C_DENT_MASK;
    if (en && en->flip) dents = g3c_dents_flip(dents);   /* the model's front is the car's back */
    int dent = g3c_dent_state(state, burnt), emit = g3c_emit_state(state, burnt, car->wreck_countdown);
    /* the motion, noted for every drawn car (radius 0 without a wheel model: no spin); the doors' dt is the game time
     * since the car's last note, taken before this one moves it on */
    const v3d_motion_t *was = v3d_motion_find(&g_motion, car->car);
    float dt = was && g_game_t > was->t ? (float)(g_game_t - was->t) : 0.0f;
    v3d_motion_t *mo = v3d_motion_note(&g_motion, car->car, pl.centre, yaw, g_game_t, wr * s);
    /* The doors, when "3D people" is at GTA III too ("3D cars" is, or nothing is drawn here): each door of the car's
     * CARI list as the model's (g3pc_door_map, then g3pc_flip_door: a flipped entry turns the model half a turn, so the
     * car's left front is the model's right rear), when the model has its hinge, its shown opening eased toward the
     * game's frame (g3pc_door_ease) and swung about the hinge: door_m[g] = mat * the door's 3x4, the one crossing of
     * layouts here (v3d_mat44_of_rows34). A door mapped twice keeps the first. The rest stay shut. */
    float door_m[G3C_DOORS][16], frac[G3C_DOORS] = { 0 };
    unsigned swung = 0;
    if (mo && gta_menu_gta2_peds3d())
        for (int i = 0; i < car->ndoors && i < 4; i++) {
            int gd = g3pc_flip_door(g3pc_door_map(car->ndoors, car->door_rx, car->door_ry, i), en && en->flip);
            if (gd < 0) continue;
            if (!(m->door_mask & (1u << gd)) || (swung >> gd & 1u)) continue;
            mo->door[gd] = g3pc_door_ease(mo->door[gd], car->door_frame[i], dt);
            float d34[12], d44[16];
            g3pc_door_matrix(m->door[gd], gd, mo->door[gd], V3D_DOOR_MAX_DEG, d34);
            v3d_mat44_of_rows34(d34, d44);
            mul(mat, d44, door_m[gd]);
            frac[gd] = mo->door[gd], swung |= 1u << gd;
        }
    draw_model(e, dev, mi, mat, col, shade, extra, dist, dent, charred, door_m, swung, dents);
    /* the pose, for the car's people (gta2_view3d_cars_pose) */
    if (g_npose < MAX_POSES) {
        pose_rec_t *r = &g_pose[g_npose++];
        r->car = car->car;
        memcpy(r->pose.m, mat, sizeof r->pose.m);
        r->pose.scale_frame = s;
        r->pose.scale = car->key < KEYS ? g3pc_key_scale(&g_key_scale[car->key], s) : s;
        r->pose.model = m;
        r->pose.flip = en && en->flip;
        memcpy(r->pose.door_frac, frac, sizeof r->pose.door_frac);
    } else {
        static int said_poses;
        if (!said_poses++) fprintf(stderr, "[3d] cars: more than %d cars drawn in a frame; the rest keep no pose for their people (said once)\n", MAX_POSES);
    }
    /* GTA III's blob shadow (gta2_view3d_shadow.h) on the ground under the model's box: half its length and width at the fit scale */
    gta2_view3d_shadow_car(mc[0], mc[1], mc[2], yaw, 0.5f * (m->bbox_max[1] - m->bbox_min[1]) * s,
                           0.5f * (m->bbox_max[0] - m->bbox_min[0]) * s, car->alpha);
    if (!charred) car_lights(dev, car, mi, m, mat, en && en->flip, pl.fwd);   /* a burnt car has no lamp left */
    if (emit != G3C_INTACT) {
        /* the engine point (v2's; else, a v1 cache, the converter's bbox rule), into the world by the car's matrix */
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
            const char *n = m->wheels[k].name;        /* wheel_<l|r><f|b|m>_dummy */
            int left = n[6] == 'l', front = n[7] == 'f';
            float w[16], wm[16];
            /* GTA III turns the left wheels half a turn to face out; turning right is clockwise from above (-z) */
            wheel_local(m->wheels[k].pos, (front ? -steer : 0) + (left ? PI_F : 0), left ? spin : -spin, m->wheel_scale, wg->centre, w);
            mul(mat, w, wm);
            draw_model(e, dev, g->wheel, wm, col, shade, -1, dist, dent, charred, NULL, 0, 0);
        }
    }
    g_n_model++;
    return 1;
}

int gta2_view3d_cars_headlights(const v3d_headlight_t **out) {
    *out = g_head;
    return g_frame_ok ? g_nhead : 0;
}

int gta2_view3d_cars_pose(uint32_t car, v3d_car_pose_t *out) {
    for (int i = 0; car && i < g_npose; i++)
        if (g_pose[i].car == car) { *out = g_pose[i].pose; return 1; }
    return 0;
}

static int far_first(const void *a, const void *b) {
    float x = ((const trans_t *)a)->d, y = ((const trans_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

int gta2_view3d_cars_glass(id<MTLRenderCommandEncoder> e, float d) {
    if (!g_frame_ok || g_trans_next >= g_ntrans) return 0;
    if (!g_trans_sorted) qsort(g_trans, (size_t)g_ntrans, sizeof *g_trans, far_first), g_trans_sorted = 1;
    if (!(g_trans[g_trans_next].d > d)) return 0;
    id<MTLDevice> dev = e.device;
    bind_frame(e, 1);
    int bound = -1, n = 0;
    for (; g_trans_next < g_ntrans && g_trans[g_trans_next].d > d; g_trans_next++, n++) {
        const trans_t *q = &g_trans[g_trans_next];
        const gmodel_t *g = &g_gm[q->gm];
        if (bound != q->gm) [e setVertexBuffer:g->vb offset:0 atIndex:0], bound = q->gm;
        cd_t c;
        cd_base(&c, q->m, q->shade, 0);
        draw_item(e, dev, g, &g->items[q->first], &c, q->col, q->charred);
    }
    return n;
}

/* GTA2_3D_CHECK=vehicles2: the keys logged (the train's pieces, the trucks, the trailers, and the stand-ins' kin). */
static int v2_key(int key) {
    static const int keys[] = { 6, 7, 54, 55, 58, 59, 60, 61, 63, 64, 65, 66 };
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) if (keys[i] == key) return 1;
    return 0;
}

/* Why a car was a box: as model_of says it once a key. */
static const char *v2_why(const v2_car_t *v) {
    if (v->mi == -5) return "no GPU model";
    if (v->key < 0) return "no key";
    const g3c_entry_t *en = g3c_table_get(&g_t, v->key);
    return !en ? "no entry" : en->none ? "none" : "missing";
}

/* The logged frame's lines (see g_v2). */
static void v2_log(void) {
    int keyed = 0;
    for (int i = 0; i < g_v2_n; i++) keyed += v2_key(g_v2_cars[i].key);
    fprintf(stderr, "[3d] vehicles2 check: frame at game %.1f s: %d cars, %d of the keys%s\n", g_game_t, g_v2_n, keyed,
            g_v2_lost ? " (more cars than kept: the rest not logged)" : "");
    for (int i = 0; i < g_v2_n; i++) {
        const v2_car_t *v = &g_v2_cars[i];
        const v2_car_t *on = NULL;                   /* the 66 under this car's centre */
        for (int j = 0; j < g_v2_n && !on; j++) {
            const v2_car_t *t = &g_v2_cars[j];
            if (j == i || t->key != 66) continue;
            float dx = v->pl.centre[0] - t->pl.centre[0], dy = v->pl.centre[1] - t->pl.centre[1];
            float along = dx * t->pl.fwd[0] + dy * t->pl.fwd[1], across = -dx * t->pl.fwd[1] + dy * t->pl.fwd[0];
            if (fabsf(along) <= 0.5f * t->pl.len && fabsf(across) <= 0.5f * t->pl.width) on = t;
        }
        if (!v2_key(v->key) && !on) continue;
        char what[64], hitch[96] = "", over[64] = "";
        if (v->mi >= 0) snprintf(what, sizeof what, "%s", g_c.models[v->mi].name);
        else snprintf(what, sizeof what, "box (%s)", v2_why(v));
        if (v->key == 55 || v->key == 65 || v->key == 66) {
            const v2_car_t *cab = NULL;              /* the nearest cab within V2_HITCH */
            float best = V2_HITCH;
            for (int j = 0; j < g_v2_n; j++) {
                const v2_car_t *c = &g_v2_cars[j];
                if (c->key != 63 && c->key != 64) continue;
                float d = hypotf(c->pl.centre[0] - v->pl.centre[0], c->pl.centre[1] - v->pl.centre[1]);
                if (d <= best) best = d, cab = c;
            }
            if (cab) {
                float dot = v->pl.fwd[0] * (cab->pl.centre[0] - v->pl.centre[0]) + v->pl.fwd[1] * (cab->pl.centre[1] - v->pl.centre[1]);
                snprintf(hitch, sizeof hitch, " hitch %s (cab %08X key %d, %.2f blocks)", dot > 0 ? "front" : "back", cab->car, cab->key, best);
            } else snprintf(hitch, sizeof hitch, " hitch none (no cab within %.1f blocks)", V2_HITCH);
        }
        if (on) snprintf(over, sizeof over, " on 66: dz %.3f (trailer %08X)", v->pl.centre[2] - on->pl.centre[2], on->car);
        fprintf(stderr, "[3d] vehicles2 check: key %d car %08X at %.2f %.2f %.2f fwd %.3f %.3f len %.2f damage 0x%04X stage %u -> %s%s%s\n",
                v->key, v->car, v->pl.centre[0], v->pl.centre[1], v->pl.centre[2], v->pl.fwd[0], v->pl.fwd[1], v->pl.len, v->damage,
                v->stage, what, hitch, over);
    }
}

void gta2_view3d_cars_end(id<MTLRenderCommandEncoder> e) {
    gta2_view3d_cars_glass(e, -1.0f);                 /* what is left: nearer than every blended sprite */
    g_frame_ok = 0;
    if (g_v2_frame) v2_log(), g_v2_frame = 0, g_v2_t0 = hle_ticks_ms();
    if (!g_open) return;
    uint32_t t = hle_ticks_ms();
    if (!g_rep_t0) g_rep_t0 = t;
    if (t - g_rep_t0 < 5000 || !g_rep_frames) return;
    double f = (double)g_rep_frames;
    int waiting = 0;                                 /* keys drawn whose roof and rear lights are not measured yet */
    for (int k = 0; k < KEYS; k++) waiting += g_roof[k].waiting;
    fprintf(stderr, "[3d] cars: a frame over %llu frames: %.1f GTA III models, boxes %.1f (none in the table %.1f, no entry %.1f, "
            "not in the cache %.1f, no GPU model %.1f, no car %.1f)%s; lights: headlights %.1f, brake lights %.1f, roof/rear "
            "lights %.1f (lit, waiting for a known part %.1f; keys waiting %d), lit with no lamp point %.1f, not drawn %.1f%s, "
            "roof/rear bits not a light %.1f%s\n",
            (unsigned long long)g_rep_frames, g_n_model / f,
            (g_n_none + g_n_noentry + g_n_missing + g_n_nogpu + g_n_nokey) / f, g_n_none / f, g_n_noentry / f, g_n_missing / f,
            g_n_nogpu / f, g_n_nokey / f, g_trans_lost ? "; see-through parts left out (too many)" : "", g_n_cl_head / f,
            g_n_cl_brake / f, g_n_cl_roof / f, g_n_cl_nopart / f, waiting, g_n_cl_nopoint / f, g_n_cl_nocorona / f, g_corona < 0 ? " (no corona in the cache)" : "",
            g_n_cl_notlight / f, g_n_head_lost ? " (headlights past the sky's list)" : "");
    g_rep_t0 = t, g_rep_frames = g_n_model = g_n_none = g_n_noentry = g_n_missing = g_n_nogpu = g_n_nokey = 0, g_trans_lost = 0;
    g_n_cl_head = g_n_cl_brake = g_n_cl_roof = g_n_cl_nopart = g_n_cl_nopoint = g_n_cl_nocorona = g_n_cl_notlight = g_n_head_lost = 0;
}

const g3c_cache_t *gta2_view3d_cars_cache(void) { return g_open && !g_exit ? &g_c : NULL; }
const g3c_model_t *gta2_view3d_cars_weapon_model(const char *name) { return g3c_weapon(gta2_view3d_cars_cache(), name); }
int gta2_view3d_cars_weapons_state(void) {
    const g3c_cache_t *c = gta2_view3d_cars_cache();
    return !c ? 0 : c->version >= 3 ? 1 : -1;
}

/* A weapon of the open cache at the model-to-world matrix m (3 rows of 4, row-major, the people's), for the people's
 * hands (gta2_view3d_peds.m): the people's frame uniforms u, the cars' light, its own pipelines and buffers (it does not
 * need the cars drawn: the env map's camera is this pass's, which gta2_view3d_cars_frame sets before it returns, "3D
 * cars" on boxes too). Solid items first, then the see-through ones at once with the blended pipeline (no queue). */
int gta2_view3d_cars_weapon(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const char *name, const float m[12],
                            const float shade[3], float alpha) {
    const g3c_model_t *w = name && m && shade ? gta2_view3d_cars_weapon_model(name) : NULL;
    if (!w || !u || !ulen) return 0;
    id<MTLDevice> dev = e.device;
    if (gpu_init(dev) != 0) return 0;
    int mi = (int)(w - g_c.models);
    if (model_make(dev, mi) != 0) return 0;
    const gmodel_t *g = &g_gm[mi];
    float m44[16], sh[4] = { shade[0], shade[1], shade[2], alpha };
    static const float white[2][4] = { { 1, 1, 1, 1 }, { 1, 1, 1, 1 } };
    v3d_mat44_of_rows34(m, m44);
    cd_t d;
    cd_base(&d, m44, sh, 0);                         /* the dither: each pass's, below */
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:u length:ulen atIndex:1];
    [e setFragmentBytes:u length:ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    [e setVertexBuffer:g->vb offset:0 atIndex:0];
    for (int pass = 0; pass < 2; pass++) {
        [e setRenderPipelineState:pass ? g_pp_trans : g_pp_solid];
        [e setDepthStencilState:pass ? g_ds_test : g_ds_write];
        d.misc[0] = pass || alpha >= 0.999f ? 0.0f : 1.0f;   /* the dither cuts the solid parts; the see-through ones take the alpha */
        for (int i = 0; i < g->nitems; i++)
            if (g->items[i].trans == pass) draw_item(e, dev, g, &g->items[i], &d, white, 0);
    }
    return 1;
}
id<MTLTexture> gta2_view3d_cars_texture(id<MTLDevice> dev, uint32_t i) { return g_open && !g_exit ? texture(dev, i) : nil; }
int gta2_view3d_cars_water_texture(void) { return !g_open || g_exit ? -2 : g_water; }
int gta2_view3d_cars_shadow_textures(int idx[2]) {
    if (!g_open || g_exit) return 0;
    idx[0] = g_shad[0], idx[1] = g_shad[1];
    return 1;
}

void gta2_view3d_cars_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        cache_close();
        free(g_trans), g_trans = NULL;
        gta2_view3d_shadow_exit();
        gta2_view3d_corona_exit();
        [g_pp_solid release], [g_pp_trans release], [g_ds_write release], [g_ds_test release], [g_smp release], [g_white release];
        g_pp_solid = g_pp_trans = nil, g_ds_write = g_ds_test = nil, g_smp = nil, g_white = nil, g_gpu = 0;
    } else {
        fprintf(stderr, "[3d] cars: the process leaves from %s; the models are left to its end\n",
                g_draw_thread_set ? "another thread" : "before any 3D frame");
    }
}
