/*
 * gta2_view3d_fx.m - GTA2 in 3D: smoke, fire and explosions drawn with GTA
 * III's particle textures. See gta2_view3d_fx.h.
 *
 * A taken sprite is one quad facing the camera (GTA III's particles face the
 * view), its bottom middle at the sprite's place, its size the game's (the
 * corners it puts the image on: the game grows its particles by scaling
 * them, a fireball from 0.01 to 1.5 blocks and the ring from 1 to 4.7, not
 * by their images alone; the image's pixels / V3D_PX_PER_BLOCK when there
 * are no corners). Its phase, the frame within its range (gta2_fx3d.h),
 * picks its texture from the role's list (the cache's index, in phase
 * order) and its fade, and grows it a little:
 *  - smoke (rel 0x60..0x6E): smokeII_1..4, grey times the game's light of
 *    it, SMOKE_ALPHA falling to 0;
 *  - fire (0x93..0xA2, "an orange flame growing into a dark cloud", the
 *    runtime log): flame1 then flame5, added, for the first FIRE_TO_SMOKE of
 *    its frames, then the smoke textures, dark, see-through, fading out;
 *  - an explosion's fireball (0x14..0x24, and the ranges not seen in play)
 *    and its ring (0x25..0x28, ONE sprite an explosion at the car's centre,
 *    drawn as one GTA III explosion RING_SCALE of its size): explo01..13 by
 *    phase, added, fading over the last 40%;
 *  - a burning ped's flames (code object 0xC5): flame01..21 by the game's
 *    own flame frame, added (the spec's decision 10: with or without 3D peds);
 *  - the flamethrower's jet (0x49..0x58, 12 ticks, 0.25 to 0.55 block, the
 *    shots trace): the flame role by phase, added, the fire's growth and
 *    the fire's flame fade (1 to FIRE_ALPHA_END over its life);
 *  - the electro gun's pieces (0xAF..0xBE): a streek ribbon (g3sh_ribbon)
 *    along the piece's axis (g3sh_axis: corner 0 -> 3; the trace saw one
 *    bolt only, so that this axis is the piece's long side is a weak
 *    inference), its length and width the corners', centred at its place
 *    lifted by half its width + 0.01 (off the street, Ruling S19), added,
 *    in the mean colour of GTA2's own frame (measured by gta2_view3d.m from
 *    the frame's texels, gta2_view3d_fx_electro_colour), fading out over
 *    its life; and a fainter coronastar at its middle. Until the colour is
 *    measured the piece stays the game's sprite (counted): no colour is
 *    invented. It needs the shot textures streek and coronastar (the cars
 *    converter keeps them by name); without them it stays the game's and
 *    "convert again for GTA III shots" is said once;
 *  - a bullet in flight (a type 4 code object of kind 254 or 265, 0.1875
 *    block a tick: gta2_view3d.m's bullet field): a streek tracer
 *    (G3SH_BULLET_W wide, added) from where it was last seen to where it
 *    is, by its move since then (the table below): a tick before, or after
 *    2-3 ticks missed (a dropped frame) the bullet's real path over them,
 *    never divided by the gap (Ruling S20); newborn or not moving, its
 *    image's length behind it along its axis. At the height of the card the
 *    3D view draws for it, its place's z plus half its drawn height (Ruling
 *    S16: no lift). No gravity or speed is added: the move is the game's;
 *  - a spark (0x7F..0x82; a bullet's impact or a car scraping, the same
 *    rels and the same skin, Ruling S13): moving, a streek trail
 *    (G3SH_SPARK_W wide) by its move; still or newborn, a white quad facing
 *    the camera, the corners' larger side; both added.
 *    The bullets and sparks are followed by their sprite's address in a fixed
 *    table (g3sh_track_note, gta2_shots3d.h), emptied with the pool and aged
 *    once a world tick (at the tick's first sprite). Without streek (and
 *    white, for the sparks) they stay the game's sprites;
 *  - a bullet's impact: the sparks born in a frame (the first SPARKS_BORN;
 *    more are counted) are grouped at the frame's first draw (g3sh_groups,
 *    G3SH_PUFF_NEAR), and a group whose first spark starts where a bullet
 *    ended (g3sh_track_bullet_end: a car's scrape has the same sparks and no
 *    bullet, and gets none; counted) emits one GTA III bullethitsmoke puff
 *    at the level's time, from a fixed pool (g3sh_puffs_t) aged and emptied
 *    as the engine particles'. Drawn see-through, facing the camera, standing
 *    on the spark's place, grey times the city's light (U.tint), growing and
 *    fading over G3SH_PUFF_LIFE; without the texture, no puff.
 *  - GTA2's muzzle flash (0xC6..0xC8, 3 ticks): followed by address like the
 *    shots; GTA III's gunflash1..4 (g3sh_flash_pick of the address and the
 *    life's first tick) is drawn only on the life's first tick seen
 *    (g3sh_flash_first: a slot the full table took from a live flash is
 *    reborn later, after a drawn tick of the life, and draws none; a life
 *    whose 0xC6 tick the draw missed draws on its first tick seen, late, so
 *    never no flash), camera-facing, G3SH_FLASH_SIZE a side,
 *    added, and GTA2's own flash is hidden on all three ticks, so that never
 *    both show (Ruling S11). Its place: its shooter is the person drawn as a
 *    GTA III model this frame (gta2_view3d_fx_peds) nearest the point
 *    G3SH_FLASH_AHEAD behind the flash along its axis, within G3SH_OWNER_TOL
 *    (g3sh_flash_owner); when that one was drawn holding a GTA III weapon
 *    (gta2_view3d_peds_muzzle), the flash is centred at the weapon's muzzle
 *    as drawn this frame; else (no owner: a sprite, or "3D people" off; or
 *    the owner holds none) it stands on the particle's place as it is read
 *    each frame (a shooter that moves it moves the flash). It needs all four
 *    gunflash textures; without them it stays the game's.
 * Anything else (other type-8 frames: debris, the rocket's trail) is the
 * game's sprite as before, counted in the 5 s line.
 *
 * The engine particles (gta2_fx3d.h's fixed pool of G3FX_POOL) are emitted
 * by the cars' draw at g3fx_emit_rate a second, spread over the frame's time
 * (born when they are due), aged by the level's game time: they stand while
 * the game is paused and are dropped when the level or the view starts anew.
 *
 * Resources: two pipelines, a depth state and a sampler (made once), the
 * textures the cars' cache keeps (never held past a frame), and the frame's
 * vertices: a fixed array, put into one buffer a frame (as the sprites'),
 * released at the frame's end. Nothing is allocated per particle.
 */
#import <Metal/Metal.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "win32hle.h"
#include "gta2_cars3d.h"
#include "gta2_fx3d.h"
#include "gta2_shots3d.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_fx.h"
#include "gta2_view3d_peds.h"
#include "gta2_view3d_shaders.metal.h"
#include "gta2_view3d_spr.h"

int gta_menu_gta2_fx3d(void);                        /* gta_menu.c: 1 GTA III's effects, 0 the game's sprites */

enum { ROLE_SMOKE, ROLE_FIRE, ROLE_EXPLOSION, ROLE_FLAME };   /* the cache's fx_tex roles (gta2_cars3d.h) */
static const char *const k_role[4] = { "smoke", "fire", "explosion", "flame" };

/* The curves, by eye against GTA III (t: the phase, 0..1 over the range). */
#define SMOKE_GREY 0.62f                             /* the game's smoke: light grey, times its light */
#define SMOKE_ALPHA 0.9f                             /* at t 0, falling to 0 at 1 */
#define SMOKE_GROW 0.3f                              /* the size times 1 + GROW t */
#define FIRE_TO_SMOKE 0.55f                          /* the fire's frames drawn as flame; past it, the dark cloud */
#define FIRE_ALPHA_END 0.6f                          /* the flame's alpha at FIRE_TO_SMOKE */
#define FIRE_SMOKE_GREY 0.18f
#define FIRE_SMOKE_ALPHA 0.55f
#define FIRE_GROW 0.3f
#define EXPLO_ALPHA 0.35f                            /* a fireball's (and the ring's, RING_ALPHA)... */
#define EXPLO_CROWD 5.0f                             /* ...shared when more overlap: GTA2 keeps some 25 fireballs at
                                                        one place, which added at full would be a white column; each
                                                        then takes EXPLO_CROWD / (the explosion quads within a block) */
#define EXPLO_FADE 0.6f                              /* full until then, then down to EXPLO_ALPHA_END of it */
#define EXPLO_ALPHA_END 0.2f
#define RING_ALPHA 0.6f
#define EXPLO_GROW 0.2f
#define EXPLO_LIFT 0.35f                             /* an explosion's quad: its middle this much of its side up (the rest
                                                        is under the street, a dome rather than a column) */
#define RING_SCALE 0.5f                              /* the ring's size (1 to 4.7 blocks) to one GTA III explosion */
#define ENGINE_SMOKE_GREY 1.0f                       /* the engine's smoke, times the city's light (U.tint) */
#define ENGINE_JITTER 0.05f                          /* blocks, each way, about the engine point */
#define MAX_DT 0.25f                                 /* the most of the game's time a frame's emission covers */
#define ELECTRO_ALPHA 0.9f                           /* the electro ribbon's, at t 0, falling to 0 at 1 */
#define ELECTRO_STAR 1.5f                            /* the coronastar's side, times the piece's width */
#define ELECTRO_STAR_ALPHA 0.45f
#define SHOT_MOVE_MIN 1e-4f                          /* block: a tick's move shorter than this is no move (a still spark) */

#define SPARKS_BORN 256                              /* the sparks born a frame kept for the puffs (more are counted) */

#define MAX_Q (2048 + G3FX_POOL + G3SH_PUFFS)        /* the sprites a frame (gta2_view3d.m's MAX_SPRITES) and the pools */
/* A quad: camera-facing (c its middle, w x h turned by rot), or with corners set, the four corners p (p[0] the image's
 * top-left, round to p[3] its bottom-left; c then only its middle). */
typedef struct { float d; float c[3]; float w, h, rot; float col[4]; uint32_t tex; uint8_t add, explo, corners; float p[4][3]; } fxq_t;
typedef struct { float p[3]; float uv[2]; float col[4]; } fxv_t;   /* the shader's FV */

static fxq_t g_q[MAX_Q];
static fxv_t g_v[MAX_Q * 6];
static int g_nq, g_next, g_built, g_lost;
static id<MTLBuffer> g_vb;
static g3fx_pool_t g_pool;
static float g_now, g_prev;
static int g_have_t;
static uint32_t g_jit;
static int g_on;                                     /* this frame draws the effects */
static const g3c_cache_t *g_c;                       /* ...from this cache (gta2_view3d_cars_cache) */
static uint8_t g_u[256];
static size_t g_ulen;
static float g_right[3], g_up[3];
static int g_want_said = -1, g_why_said = -1;
static uint32_t g_tex_said_key;
static int g_shot[G3SH_TEXS];                        /* the shot textures' indices in the cache, -1 absent (looked up with
                                                        g_tex_said_key: once a cache) */
static float g_electro_rgb[3];                       /* the electro gun's colour (gta2_view3d_fx_electro_colour) */
static int g_electro_n;                              /* ...over this many texels; 0 not measured */
static uint32_t g_electro_seq, g_electro_said;       /* said once a measure */
static g3sh_track_t g_track;                         /* the bullets and sparks followed by address (emptied with the pool) */
static g3sh_seen_t g_seen;                           /* the world ticks drawn (noted at a tick's first sprite), for a flash's
                                                        first tick (g3sh_flash_first); emptied with the pool */
static uint32_t g_track_tick;                        /* the world tick the table was last aged at... */
static int g_track_have;                             /* ...if it was since it was emptied */
static g3sh_puffs_t g_puffs;                         /* the impact puffs (emptied with the pool) */
static float g_born[SPARKS_BORN][3];                 /* the sparks born this frame: their places... */
static uint32_t g_born_tick[SPARKS_BORN];            /* ...and world ticks */
static int g_nborn;
static g3sh_ped_t g_peds[V3D_FX_PEDS];               /* the frame's people drawn as models (gta2_view3d_fx_peds) */
static int g_npeds;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;

static id<MTLRenderPipelineState> g_pp[2];           /* 0 see-through (smoke), 1 added (fire, explosions) */
static id<MTLDepthStencilState> g_ds;
static id<MTLSamplerState> g_smp;
static int g_gpu;                                    /* 1 made, -1 could not be */

/* The 5 s line. */
static uint32_t g_rep_t0, g_live_max;
static uint64_t g_rep_frames, g_n_kind[G3FX_KINDS], g_n_unknown, g_n_live, g_n_electro_wait;
static uint64_t g_n_puffs, g_n_no_bullet, g_n_born_lost, g_n_flash_lives;
static uint64_t g_n_flash_muzzle, g_n_flash_place, g_n_flash_unarmed, g_n_peds_lost;   /* the flashes drawn at a muzzle, at
                                                        the particle's place; of those, the owner found but holding no GTA
                                                        III weapon; the people past V3D_FX_PEDS */
static uint32_t g_replaced0, g_track_replaced0, g_puffs_max, g_puffs_replaced0;

static uint32_t ntex(int role) {
    if (!g_c || g_c->version < 2) return 0;
    uint32_t n = g_c->nfx_tex[role] < G3C_MAX_FX_TEX ? g_c->nfx_tex[role] : G3C_MAX_FX_TEX;
    for (uint32_t k = 0; k < n; k++) if (g_c->fx_tex[role][k] >= g_c->ntextures) return 0;   /* the loader checks; never trusted twice */
    return n;
}
static uint32_t tex_of(int role, float t) {          /* the role's texture for phase t (0..1) */
    uint32_t n = ntex(role), k = (uint32_t)(t * (float)n);
    return g_c->fx_tex[role][k < n ? k : n - 1];
}
static float hash01(uint32_t x) {
    x ^= x >> 16, x *= 0x7FEB352Du, x ^= x >> 15, x *= 0x846CA68Bu, x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f);
}

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_fx_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] fx: the shaders did not compile: %s; the game's sprites are drawn\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        /* the smoke's fragment takes the city's tone (it receives light); fire's and explosions' add light and do not */
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_fx_vs"], f[2] = { [lib newFunctionWithName:@"v3d_fx_smoke_fs"],
                                                                             [lib newFunctionWithName:@"v3d_fx_fs"] };
        for (int a = 0; a < 2; a++) {
            MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = v, d.fragmentFunction = f[a];
            d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
            d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            d.colorAttachments[0].blendingEnabled = YES;
            d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
            d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor =
                a ? MTLBlendFactorOne : MTLBlendFactorOneMinusSourceAlpha;
            g_pp[a] = v && f[a] ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
            if (!g_pp[a]) fprintf(stderr, "[3d] fx: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
            [d release];
        }
        [v release], [f[0] release], [f[1] release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = NO;
        g_ds = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        g_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
    }
    if (!g_pp[0] || !g_pp[1] || !g_ds || !g_smp) {
        fprintf(stderr, "[3d] fx: no pipelines; the game's sprites are drawn\n");
        return -1;
    }
    g_gpu = 1;
    return 0;
}

/* The shot textures by name (gta2_shots3d.h's g3sh_tex_name: the cars converter keeps them in textures.bin, no index line). */
static void shots_lookup(const g3c_cache_t *c) {
    for (int k = 0; k < G3SH_TEXS; k++) {
        g_shot[k] = -1;
        for (uint32_t i = 0; i < c->ntextures; i++)
            if (!strcasecmp(c->textures[i].name, g3sh_tex_name[k])) { g_shot[k] = (int)i; break; }
    }
}
/* Which were found, and once, the ones a cache made before them lacks. */
static void shots_say(void) {
    char found[256], absent[256];
    size_t nf = 0, na = 0;
    found[0] = absent[0] = 0;
    for (int k = 0; k < G3SH_TEXS; k++) {
        int have = g_shot[k] >= 0;
        char *b = have ? found : absent;
        size_t *n = have ? &nf : &na;
        if (*n + 32 < sizeof found) *n += (size_t)snprintf(b + *n, sizeof found - *n, "%s%s", *n ? ", " : "", g3sh_tex_name[k]);
    }
    fprintf(stderr, "[3d] fx: GTA III shot textures: %s; the jet %s, the electro gun %s, the bullets %s, the sparks %s, "
            "the impacts %s, the flashes %s\n",
            nf ? found : "none", ntex(ROLE_FLAME) ? "from the flames" : "the game's (no flames)",
            g3sh_have(g_shot, G3FX_ELECTRO) ? "streek and coronastar" : "the game's",
            g3sh_have(g_shot, G3FX_BULLET) ? "a streek tracer" : "the game's",
            g3sh_have(g_shot, G3FX_SPARK) ? "streek and white" : "the game's",
            g_shot[G3SH_SMOKE] >= 0 ? "a bullethitsmoke puff" : "no puff",
            g3sh_have(g_shot, G3FX_FLASH) ? "gunflash, at the GTA III weapon's muzzle when the shooter holds one" : "the game's");
    if (na) fprintf(stderr, "[3d] fx: convert again for GTA III shots (the cars folder has no %s)\n", absent);
}

/* Why the effects are off, said once a reason (0 the option, 1 no cache, 2 a v1 cache or no textures, 3 no GPU). */
static void why(int r, uint32_t version) {
    if (r == g_why_said) return;
    g_why_said = r;
    if (r == 1) fprintf(stderr, "[3d] fx: no GTA III cars folder open (see \"[3d] cars:\"); smoke, fire and explosions stay the game's sprites\n");
    else if (r == 2)
        fprintf(stderr, "[3d] fx: the GTA III cars folder is version %u, without particle textures: no dents, and smoke, fire and "
                "explosions stay the game's sprites; convert your disc again for them (python3 tools/gta3_xbox_cars.py convert "
                "<your GTA III Xbox iso> <the folder>)\n", version);
}

int gta2_view3d_fx_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, const float view[16], float level_t, int reset) {
    g_on = 0, g_nq = 0, g_next = 0, g_built = 0, g_c = NULL, g_nborn = 0, g_npeds = 0;
    if (g_vb) [g_vb release], g_vb = nil;            /* a frame that did not reach its end */
    if (g_exit) return 0;
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
    if (reset || !g_have_t || level_t < g_now) {
        g3fx_init(&g_pool), g_now = g_prev = level_t, g_have_t = 1, g_replaced0 = 0;
        g3sh_track_init(&g_track), g_track_have = 0, g_track_replaced0 = 0, g3sh_seen_init(&g_seen);
        g3sh_puffs_init(&g_puffs), g_puffs_replaced0 = 0;
    }
    else g_prev = g_now, g_now = level_t;
    int want = gta_menu_gta2_fx3d();
    if (want != g_want_said) {
        fprintf(stderr, "[3d] fx: %s (the option)\n", want ? "GTA III's smoke, fire and explosions" : "the game's sprites");
        g_want_said = want, g_why_said = -1;
    }
    if (!want) return 0;
    const g3c_cache_t *c = gta2_view3d_cars_cache();
    if (!c) { why(1, 0); return 0; }
    g_c = c;
    uint32_t total = ntex(ROLE_SMOKE) + ntex(ROLE_FIRE) + ntex(ROLE_EXPLOSION) + ntex(ROLE_FLAME);
    if (!total) { why(2, c->version), g_c = NULL; return 0; }
    uint32_t key = c->version << 24 | (c->ntextures & 0xFFFFu) << 8 | total;   /* the textures said once a cache (again when it changes) */
    if (key != g_tex_said_key) {
        g_tex_said_key = key;
        shots_lookup(c);
        char buf[512];
        size_t at = 0;
        buf[0] = 0;
        for (int r = 0; r < 4 && at + 64 < sizeof buf; r++) {
            at += (size_t)snprintf(buf + at, sizeof buf - at, "%s%s %u", r ? "; " : "", k_role[r], ntex(r));
            for (uint32_t k = 0; k < ntex(r) && at + 40 < sizeof buf; k++)
                at += (size_t)snprintf(buf + at, sizeof buf - at, "%s%s", k ? ", " : " (", c->textures[c->fx_tex[r][k]].name);
            if (ntex(r) && at + 2 < sizeof buf) at += (size_t)snprintf(buf + at, sizeof buf - at, ")");
        }
        fprintf(stderr, "[3d] fx: GTA III particle textures: %s%s\n", buf,
                ntex(ROLE_FLAME) ? "" : "; burning peds keep the game's flames");
        shots_say();
    }
    if (g_electro_seq != g_electro_said) {            /* a colour measured (once a level): said once */
        g_electro_said = g_electro_seq;
        if (g_electro_n)
            fprintf(stderr, "[3d] fx: the electro gun's colour, the mean of GTA2's frame: #%02X%02X%02X (%d texels)\n",
                    (int)lroundf(g_electro_rgb[0] * 255), (int)lroundf(g_electro_rgb[1] * 255), (int)lroundf(g_electro_rgb[2] * 255),
                    g_electro_n);
    }
    if (gpu_init(enc.device) != 0) { g_c = NULL; return 0; }
    g_why_said = -1;
    if (ulen > sizeof g_u) { g_c = NULL; return 0; }
    memcpy(g_u, u, ulen), g_ulen = ulen;
    for (int k = 0; k < 3; k++) g_right[k] = view[k * 4], g_up[k] = view[k * 4 + 1];   /* the view's rows: the camera's right, up */
    g3fx_step(&g_pool, g_now);
    g3sh_puffs_step(&g_puffs, g_now);
    g_on = 1;
    return 1;
}

static fxq_t *q_add(float d) {
    if (g_nq == MAX_Q) { g_lost++; return NULL; }
    fxq_t *q = &g_q[g_nq++];
    memset(q, 0, sizeof *q);
    q->d = d;
    return q;
}

/* An electro gun's piece: a streek ribbon along its axis (corner 0 -> 3: the one bolt traced, a weak inference), its
 * length and width the corners', centred at its place lifted off the street (g3sh_electro_ends, Ruling S19), and a
 * coronastar at its middle; both added, in the colour measured from GTA2's frame. 1 taken; 0 the game's sprite. */
static int electro(const v3d_fx_sprite_t *s, float t) {
    if (!(s->wid > 1e-4f)) return 0;                 /* no width from its corners: the game's sprite */
    if (!g3sh_have(g_shot, G3FX_ELECTRO)) return 0;  /* said once: convert again */
    if (!g_electro_n) { g_n_electro_wait++; return 0; }   /* the colour not measured yet: no colour invented */
    if (g_nq + 2 > MAX_Q) { g_lost++; return 0; }
    const float *eye = (const float *)(const void *)(g_u + 64);   /* U.eye */
    float a[3], b[3], fade = s->fade * (1 - t);
    g3sh_electro_ends(s->pos, s->axis, s->len, s->wid, a, b);
    fxq_t *r = q_add(s->d), *st = q_add(s->d);
    g3sh_ribbon(a, b, s->wid, eye, g_right, r->p);
    r->corners = 1, r->tex = (uint32_t)g_shot[G3SH_STREEK], r->add = 1;
    for (int k = 0; k < 3; k++) r->c[k] = st->c[k] = 0.5f * (a[k] + b[k]);   /* the star at the ribbon's middle, lifted with it */
    st->w = st->h = ELECTRO_STAR * s->wid, st->tex = (uint32_t)g_shot[G3SH_CORONASTAR], st->add = 1;
    for (int k = 0; k < 3; k++) r->col[k] = st->col[k] = g_electro_rgb[k];
    r->col[3] = ELECTRO_ALPHA * fade, st->col[3] = ELECTRO_STAR_ALPHA * fade;
    g_n_kind[G3FX_ELECTRO]++;
    return 1;
}

/* The table slot's move since the tick before, if it has one at least SHOT_MOVE_MIN long. */
static int moved(const g3sh_slot_t *tr) {
    return tr->has_motion && hypotf(hypotf(tr->motion[0], tr->motion[1]), tr->motion[2]) >= SHOT_MOVE_MIN;
}

/* A bullet in flight: a streek tracer to its place from where it was last seen (tr: its table slot; a tick before, or
 * after a 2-3 tick gap its real path over them, Ruling S20), or, newborn or not moving, from its image's length behind
 * it along its axis; at the height of its card's middle (h: its drawn height; Ruling S16), added. 1 taken; 0 the
 * game's sprite. */
static int bullet(const v3d_fx_sprite_t *s, const g3sh_slot_t *tr, float h) {
    if (!g3sh_have(g_shot, G3FX_BULLET)) return 0;   /* said once: convert again */
    fxq_t *q = q_add(s->d);
    if (!q) return 0;
    const float *eye = (const float *)(const void *)(g_u + 64);   /* U.eye */
    int moving = moved(tr);
    float a[3], b[3] = { s->pos[0], s->pos[1], s->pos[2] + 0.5f * h };
    for (int k = 0; k < 3; k++) a[k] = b[k] - (moving ? tr->motion[k] : s->axis[k] * s->len);
    g3sh_ribbon(a, b, G3SH_BULLET_W, eye, g_right, q->p);
    q->corners = 1, q->tex = (uint32_t)g_shot[G3SH_STREEK], q->add = 1;
    for (int k = 0; k < 3; k++) q->c[k] = 0.5f * (a[k] + b[k]), q->col[k] = 1;
    q->col[3] = s->fade;
    g_n_kind[G3FX_BULLET]++;
    return 1;
}

/* A spark (a bullet's impact or a car's scrape): moving, a thin streek trail to its place from where it was the tick
 * before; still or newborn, a white quad facing the camera of side its corners' larger (side); both standing on its
 * place as its card does (their middle side / 2 up), added. 1 taken; 0 the game's sprite. */
static int spark(const v3d_fx_sprite_t *s, const g3sh_slot_t *tr, float side) {
    if (!g3sh_have(g_shot, G3FX_SPARK)) return 0;    /* said once: convert again */
    fxq_t *q = q_add(s->d);
    if (!q) return 0;
    const float *eye = (const float *)(const void *)(g_u + 64);   /* U.eye */
    float b[3] = { s->pos[0], s->pos[1], s->pos[2] + 0.5f * side };
    if (moved(tr)) {
        float a[3];
        for (int k = 0; k < 3; k++) a[k] = b[k] - tr->motion[k];
        g3sh_ribbon(a, b, G3SH_SPARK_W, eye, g_right, q->p);
        q->corners = 1, q->tex = (uint32_t)g_shot[G3SH_STREEK];
        for (int k = 0; k < 3; k++) q->c[k] = 0.5f * (a[k] + b[k]);
    } else {
        memcpy(q->c, b, sizeof q->c);
        q->w = q->h = side, q->tex = (uint32_t)g_shot[G3SH_WHITE];
    }
    q->add = 1;
    for (int k = 0; k < 3; k++) q->col[k] = 1;
    q->col[3] = s->fade;
    g_n_kind[G3FX_SPARK]++;
    return 1;
}

/* GTA2's muzzle flash (phase: its frame in 0xC6..0xC8): followed by address (one particle for its 3 ticks), taken on
 * every tick so GTA2's own never shows; GTA III's gunflash drawn on the life's first tick seen only
 * (g3sh_flash_first), centred at its owner's GTA III muzzle as drawn this frame (g3sh_flash_owner,
 * gta2_view3d_peds_muzzle), else standing on the particle's place of this frame (half its side up, as the game's card).
 * 1 taken; 0 the game's sprite (no gunflash textures). */
static int flash(const v3d_fx_sprite_t *s, int phase) {
    if (!g3sh_have(g_shot, G3FX_FLASH)) return 0;    /* said once: convert again */
    int born;
    const g3sh_slot_t *tr = g3sh_track_note(&g_track, s->addr, G3FX_FLASH, s->rel, s->pos, s->tick, &born);
    g_n_flash_lives += (uint64_t)born;
    if (!g3sh_flash_first(phase, s->tick, tr->tick0, &g_seen)) return 1;   /* the life's later ticks (or a slot reborn
                                                                     there): GTA2's flash hidden, none drawn */
    fxq_t *q = q_add(s->d);
    if (!q) return 0;
    float dir[3];
    int owner = g3sh_flash_owner(g_peds, g_npeds, s->pos, s->axis);
    if (owner >= 0 && gta2_view3d_peds_muzzle(g_peds[owner].ped, q->c, dir)) g_n_flash_muzzle++;   /* centred there */
    else {
        g_n_flash_place++, g_n_flash_unarmed += owner >= 0;
        memcpy(q->c, s->pos, sizeof q->c);
        q->c[2] += 0.5f * G3SH_FLASH_SIZE;
    }
    q->w = q->h = G3SH_FLASH_SIZE, q->add = 1;
    q->tex = (uint32_t)g_shot[G3SH_GUNFLASH1 + g3sh_flash_pick(s->addr, tr->tick0)];
    for (int k = 0; k < 3; k++) q->col[k] = 1;
    q->col[3] = s->fade;
    g_n_kind[G3FX_FLASH]++;
    return 1;
}

int gta2_view3d_fx_sprite(const v3d_fx_sprite_t *s) {
    if (!g_on || g_built) return 0;
    if (!g_track_have || s->tick != g_track_tick)    /* the first sprite of a new world tick: the table aged, the tick noted */
        g3sh_track_age(&g_track, s->tick), g_track_tick = s->tick, g_track_have = 1, g3sh_seen_note(&g_seen, s->tick);
    int phase = 0, len = 0, kind = s->bullet ? G3FX_BULLET : s->flame ? G3FX_PED_FLAME : g3fx_classify(s->rel, &phase, &len);
    if (kind == G3FX_NONE) { g_n_unknown += s->rel >= 0; return 0; }
    float t = len ? ((float)phase + 0.5f) / (float)len : 0, grow = 1, w = s->w, h = s->h;
    if (kind == G3FX_ELECTRO) return electro(s, t);
    if (kind == G3FX_FLASH) return flash(s, phase);
    if (!(w > 1e-4f && h > 1e-4f)) w = s->px_w / V3D_PX_PER_BLOCK, h = s->px_h / V3D_PX_PER_BLOCK;
    if (kind == G3FX_BULLET || kind == G3FX_SPARK) { /* followed by address, drawn or not */
        int born;
        const g3sh_slot_t *tr = g3sh_track_note(&g_track, s->addr, kind, kind == G3FX_BULLET ? -1 : s->rel, s->pos, s->tick, &born);
        if (born && kind == G3FX_SPARK) {            /* kept for the impact puffs (grouped at build) */
            if (g_nborn < SPARKS_BORN) memcpy(g_born[g_nborn], s->pos, sizeof g_born[0]), g_born_tick[g_nborn++] = s->tick;
            else g_n_born_lost++;
        }
        return kind == G3FX_BULLET ? bullet(s, tr, h) : spark(s, tr, fmaxf(w, h));
    }
    if (kind != G3FX_PED_FLAME) w = h = fmaxf(w, h); /* GTA III's particle images are square */
    float col[4] = { 1, 1, 1, 1 };
    uint32_t tex;
    int add = 1;
    switch (kind) {
    case G3FX_PED_FLAME:                             /* a burning ped's flames, by the game's flame frame */
        if (!ntex(ROLE_FLAME)) return 0;
        tex = g_c->fx_tex[ROLE_FLAME][(uint32_t)(s->flame - 1) % ntex(ROLE_FLAME)];
        break;
    case G3FX_SMOKE:
        if (!ntex(ROLE_SMOKE)) return 0;
        tex = tex_of(ROLE_SMOKE, t), add = 0, grow = 1 + SMOKE_GROW * t;
        for (int k = 0; k < 3; k++) col[k] = SMOKE_GREY * s->shade[k];
        col[3] = SMOKE_ALPHA * (1 - t);
        break;
    case G3FX_FIRE:
        if (!ntex(ROLE_FIRE)) return 0;
        grow = 1 + FIRE_GROW * t;
        if (t < FIRE_TO_SMOKE || !ntex(ROLE_SMOKE)) {
            float f = fminf(t / FIRE_TO_SMOKE, 1);
            tex = tex_of(ROLE_FIRE, f), col[3] = 1 - (1 - FIRE_ALPHA_END) * f;
        } else {
            float f = (t - FIRE_TO_SMOKE) / (1 - FIRE_TO_SMOKE);
            tex = tex_of(ROLE_SMOKE, f), add = 0;
            for (int k = 0; k < 3; k++) col[k] = FIRE_SMOKE_GREY * s->shade[k];
            col[3] = FIRE_SMOKE_ALPHA * (1 - f);
        }
        break;
    case G3FX_JET:                                   /* the flamethrower's jet: a flame, as the fire's, by phase / 16 */
        if (!ntex(ROLE_FLAME)) return 0;
        tex = tex_of(ROLE_FLAME, (float)phase / (float)len), grow = 1 + FIRE_GROW * t;
        col[3] = 1 - (1 - FIRE_ALPHA_END) * t;
        break;
    case G3FX_EXPLOSION:
    case G3FX_RING:
        if (!ntex(ROLE_EXPLOSION)) return 0;
        tex = tex_of(ROLE_EXPLOSION, t), grow = 1 + EXPLO_GROW * t;
        col[3] = (kind == G3FX_RING ? RING_ALPHA : EXPLO_ALPHA) *
                 (t < EXPLO_FADE ? 1 : 1 - (1 - EXPLO_ALPHA_END) * (t - EXPLO_FADE) / (1 - EXPLO_FADE));
        if (kind == G3FX_RING) w *= RING_SCALE, h *= RING_SCALE;
        break;
    default:                                         /* a class with no quad here */
        return 0;
    }
    fxq_t *q = q_add(s->d);
    if (!q) return 0;                                /* full (said in the 5 s line): the game's sprite */
    g_n_kind[kind]++;
    col[3] *= s->fade;
    w *= grow, h *= grow;
    int explo = kind == G3FX_EXPLOSION || kind == G3FX_RING;
    q->c[0] = s->pos[0], q->c[1] = s->pos[1], q->c[2] = s->pos[2] + (explo ? EXPLO_LIFT : 0.5f) * h;
    q->w = w, q->h = h, q->tex = tex, q->add = (uint8_t)add, q->explo = (uint8_t)explo;
    if (explo) {                                     /* each fireball turned its own way (its place stays put: a stable turn) */
        uint32_t k;
        memcpy(&k, &s->pos[0], 4), k ^= 0x9E3779B9u;
        uint32_t k2;
        memcpy(&k2, &s->pos[1], 4);
        q->rot = 6.2831853f * hash01(k * 31u + k2);
    }
    memcpy(q->col, col, sizeof q->col);
    return 1;
}

void gta2_view3d_fx_peds(const g3sh_ped_t *p, int n) {
    g_npeds = 0;
    if (!g_on || g_built || !p || n <= 0) return;
    g_npeds = n < V3D_FX_PEDS ? n : V3D_FX_PEDS;
    memcpy(g_peds, p, sizeof g_peds[0] * (size_t)g_npeds);
    if (n > V3D_FX_PEDS) g_n_peds_lost += (uint64_t)(n - V3D_FX_PEDS);
}

void gta2_view3d_fx_engine(uint32_t car, int state, const float pos[3]) {
    if (!g_on || g_built) return;
    static const int kinds[2] = { G3FX_SMOKE, G3FX_FIRE }, roles[2] = { ROLE_SMOKE, ROLE_FIRE };
    for (int k = 0; k < 2; k++) {
        int rate = g3fx_emit_rate(state, kinds[k]);
        if (rate <= 0 || !ntex(roles[k])) continue;
        float ph = hash01(car * 2654435761u + (uint32_t)k), t0 = fmaxf(g_prev, g_now - MAX_DT), r = (float)rate;
        /* the particles due between the last frame and this one, each at its own time (a car's phase apart) */
        int a = (int)floorf(r * t0 + ph), b = (int)floorf(r * g_now + ph);
        for (int i = a + 1; i <= b; i++) {
            float jx = 2 * hash01(++g_jit) - 1, jy = 2 * hash01(++g_jit) - 1;
            float p[3] = { pos[0] + ENGINE_JITTER * jx, pos[1] + ENGINE_JITTER * jy, pos[2] };
            g3fx_emit(&g_pool, kinds[k], p, ((float)i - ph) / r);
        }
    }
}

/* At the first draw: the pool's particles queued, every quad sorted far first and made vertices, in one buffer. */
static int far_first(const void *a, const void *b) {
    float x = ((const fxq_t *)a)->d, y = ((const fxq_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}
/* The sparks born this frame grouped: a puff for each group that starts at a bullet's end, at the level's time. */
static void puffs_emit(void) {
    int group[SPARKS_BORN];
    if (!g_nborn) return;
    g3sh_groups((const float (*)[3])g_born, g_nborn, G3SH_PUFF_NEAR, group);
    for (int i = 0; i < g_nborn; i++) {
        if (group[i] != i) continue;                 /* not its group's first spark */
        if (!g3sh_track_bullet_end(&g_track, g_born[i], G3SH_PUFF_NEAR, g_born_tick[i])) { g_n_no_bullet++; continue; }
        if (g_shot[G3SH_SMOKE] >= 0) g3sh_puff_emit(&g_puffs, g_born[i], g_now);   /* without bullethitsmoke, no puff */
    }
}
static void build(id<MTLDevice> dev) {
    g_built = 1;
    const float *eye = (const float *)(const void *)(g_u + 64), *tint = (const float *)(const void *)(g_u + 160);   /* U.eye, U.tint */
    uint32_t live = 0;
    puffs_emit();
    for (int i = 0; i < G3SH_PUFFS && g_shot[G3SH_SMOKE] >= 0; i++) {   /* the puffs: see-through, grey times the light */
        const g3sh_puff_t *p = &g_puffs.p[i];
        if (!p->live) continue;
        float c[3] = { p->pos[0], p->pos[1], p->pos[2] + 0.5f * p->size };   /* standing on the spark's place */
        fxq_t *q = q_add(hypotf(hypotf(c[0] - eye[0], c[1] - eye[1]), c[2] - eye[2]));
        if (!q) break;
        memcpy(q->c, c, sizeof q->c);
        q->w = q->h = p->size, q->rot = (float)p->seq * 2.39996f, q->tex = (uint32_t)g_shot[G3SH_SMOKE];
        for (int k = 0; k < 3; k++) q->col[k] = ENGINE_SMOKE_GREY * tint[k];
        q->col[3] = p->alpha;
    }
    g_n_puffs += g_puffs.nlive;
    if (g_puffs.nlive > g_puffs_max) g_puffs_max = g_puffs.nlive;
    for (int i = 0; i < G3FX_POOL; i++) {
        const g3fx_particle_t *p = &g_pool.p[i];
        if (p->kind == G3FX_NONE) continue;
        live++;
        int smoke = p->kind == G3FX_SMOKE;
        if (!ntex(smoke ? ROLE_SMOKE : ROLE_FIRE)) continue;
        fxq_t *q = q_add(hypotf(hypotf(p->pos[0] - eye[0], p->pos[1] - eye[1]), p->pos[2] - eye[2]));
        if (!q) break;
        memcpy(q->c, p->pos, sizeof q->c);
        q->w = q->h = p->size, q->rot = (float)p->seq * 2.39996f;
        q->tex = tex_of(smoke ? ROLE_SMOKE : ROLE_FIRE, p->t), q->add = (uint8_t)!smoke;
        for (int k = 0; k < 3; k++) q->col[k] = smoke ? ENGINE_SMOKE_GREY * tint[k] : 1;
        q->col[3] = p->alpha;
    }
    g_n_live += live;
    if (live > g_live_max) g_live_max = live;
    if (!g_nq) return;
    for (int i = 0; i < g_nq; i++) {                 /* the explosions' crowding (EXPLO_CROWD): a few a frame, so pairwise */
        if (!g_q[i].explo) continue;
        int n = 0;
        for (int j = 0; j < g_nq; j++)
            n += g_q[j].explo && fabsf(g_q[j].c[0] - g_q[i].c[0]) < 1 && fabsf(g_q[j].c[1] - g_q[i].c[1]) < 1;
        if ((float)n > EXPLO_CROWD) g_q[i].col[3] *= EXPLO_CROWD / (float)n;
    }
    qsort(g_q, (size_t)g_nq, sizeof g_q[0], far_first);
    for (int i = 0; i < g_nq; i++) {
        const fxq_t *q = &g_q[i];
        if (q->corners) {                            /* its own corners: p[0] top-left round to p[3] bottom-left */
            static const int at[6] = { 0, 1, 2, 0, 2, 3 };
            static const float uv[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
            for (int v = 0; v < 6; v++) {
                fxv_t *o = &g_v[i * 6 + v];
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
            fxv_t *o = &g_v[i * 6 + v];
            for (int k = 0; k < 3; k++) o->p[k] = q->c[k] + g_right[k] * rx + g_up[k] * ry;
            o->uv[0] = corner[v][0] > 0 ? 1 : 0, o->uv[1] = corner[v][1] > 0 ? 0 : 1;
            memcpy(o->col, q->col, sizeof o->col);
        }
    }
    g_vb = [dev newBufferWithBytes:g_v length:sizeof g_v[0] * 6 * (size_t)g_nq options:MTLResourceStorageModeShared];
    if (!g_vb) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] fx: no vertex buffer for %d quads; that frame's effects left out\n", g_nq);
        g_next = g_nq;
    }
}

int gta2_view3d_fx_draw(id<MTLRenderCommandEncoder> e, float d) {
    if (!g_on) return 0;
    if (!g_built) build(e.device);
    if (g_next >= g_nq || !(g_q[g_next].d > d) || !g_vb) return 0;
    id<MTLDevice> dev = e.device;
    [e setCullMode:MTLCullModeNone];
    [e setDepthStencilState:g_ds];
    [e setVertexBuffer:g_vb offset:0 atIndex:0];
    [e setVertexBytes:g_u length:g_ulen atIndex:1];
    [e setFragmentBytes:g_u length:g_ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    int n = 0, pipe = -1;
    while (g_next < g_nq && g_q[g_next].d > d) {
        int i = g_next, j = i + 1;                   /* a run of the same texture and blend */
        while (j < g_nq && g_q[j].d > d && g_q[j].tex == g_q[i].tex && g_q[j].add == g_q[i].add) j++;
        g_next = j;
        id<MTLTexture> t = gta2_view3d_cars_texture(dev, g_q[i].tex);
        if (!t) continue;                            /* not made (said once by the cars): left out */
        if (pipe != g_q[i].add) [e setRenderPipelineState:g_pp[g_q[i].add]], pipe = g_q[i].add;
        [e setFragmentTexture:t atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:(NSUInteger)i * 6 vertexCount:(NSUInteger)(j - i) * 6];
        n += j - i;
    }
    return n ? n : 1;                                /* the state was set either way */
}

void gta2_view3d_fx_end(id<MTLRenderCommandEncoder> e) {
    if (!g_on) return;
    gta2_view3d_fx_draw(e, -1.0f);                   /* what is left: nearer than every blended sprite */
    if (g_vb) [g_vb release], g_vb = nil;
    g_on = 0;
    g_rep_frames++;
    uint32_t t = hle_ticks_ms();
    if (!g_rep_t0) g_rep_t0 = t;
    if (t - g_rep_t0 < 5000) return;
    double f = (double)g_rep_frames;
    uint64_t taken = 0;
    for (int k = 0; k < G3FX_KINDS; k++) taken += g_n_kind[k];
    char wait[96] = "", lost[80] = "", peds[96] = "";
    if (g_n_electro_wait)
        snprintf(wait, sizeof wait, "; %.1f electro pieces the game's (electro: colour not measured yet)", g_n_electro_wait / f);
    if (g_n_born_lost)
        snprintf(lost, sizeof lost, "; %llu sparks born past the %d a frame kept for the puffs", (unsigned long long)g_n_born_lost,
                 SPARKS_BORN);
    if (g_n_peds_lost)
        snprintf(peds, sizeof peds, "; %llu people drawn as models past the %d a frame looked at as shooters",
                 (unsigned long long)g_n_peds_lost, V3D_FX_PEDS);
    fprintf(stderr, "[3d] fx: a frame over %llu frames: %.1f sprites drawn as GTA III's (smoke %.1f, fire %.1f, explosion %.1f, "
            "ring %.1f, flames %.1f, jets %.1f, electro pieces %.1f, bullets %.1f, sparks %.1f, flashes %.1f of %.1f flash lives: "
            "over the 5 s %llu at a GTA III muzzle, %llu at the particle's place, of them %llu whose shooter held no GTA III weapon), %.1f "
            "particles not recognized (the "
            "game's sprites), engine particles %.1f live (most %u), %u replaced (the pool full), %u shots followed replaced (the "
            "table full), impact puffs %.1f live (most %u), %u replaced (the pool full), %llu spark groups with no bullet%s%s%s%s\n",
            (unsigned long long)g_rep_frames, taken / f, g_n_kind[G3FX_SMOKE] / f, g_n_kind[G3FX_FIRE] / f,
            g_n_kind[G3FX_EXPLOSION] / f, g_n_kind[G3FX_RING] / f, g_n_kind[G3FX_PED_FLAME] / f, g_n_kind[G3FX_JET] / f,
            g_n_kind[G3FX_ELECTRO] / f, g_n_kind[G3FX_BULLET] / f, g_n_kind[G3FX_SPARK] / f, g_n_kind[G3FX_FLASH] / f,
            g_n_flash_lives / f, (unsigned long long)g_n_flash_muzzle, (unsigned long long)g_n_flash_place,
            (unsigned long long)g_n_flash_unarmed, g_n_unknown / f, g_n_live / f,
            g_live_max, g_pool.replaced - g_replaced0, g_track.replaced - g_track_replaced0, g_n_puffs / f, g_puffs_max,
            g_puffs.replaced - g_puffs_replaced0, (unsigned long long)g_n_no_bullet, wait,
            lost, peds, g_lost ? "; quads left out (too many)" : "");
    g_rep_t0 = t, g_rep_frames = g_n_unknown = g_n_live = g_n_electro_wait = 0, g_live_max = 0, g_lost = 0;
    g_n_puffs = g_n_no_bullet = g_n_born_lost = g_n_flash_lives = 0, g_puffs_max = 0;
    g_n_flash_muzzle = g_n_flash_place = g_n_flash_unarmed = g_n_peds_lost = 0;
    memset(g_n_kind, 0, sizeof g_n_kind);
    g_replaced0 = g_pool.replaced, g_track_replaced0 = g_track.replaced, g_puffs_replaced0 = g_puffs.replaced;
}

void gta2_view3d_fx_electro_colour(const float rgb[3], int texels) {
    g_electro_n = texels > 0 ? texels : 0;
    if (g_electro_n) memcpy(g_electro_rgb, rgb, sizeof g_electro_rgb);
    g_electro_seq++;
}

void gta2_view3d_fx_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        [g_vb release], g_vb = nil;
        [g_pp[0] release], [g_pp[1] release], [g_ds release], [g_smp release];
        g_pp[0] = g_pp[1] = nil, g_ds = nil, g_smp = nil, g_gpu = 0;
    }
}
