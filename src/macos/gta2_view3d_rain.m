/*
 * gta2_view3d_rain.m - GTA III's rain in GTA2's 3D view (see gta2_view3d_rain.h).
 *
 * Each frame the drops and splashes in use are made on the CPU into one static list, sorted by texture (a count and a
 * place for each), and written into one of three MTLBuffers (cycled by frame, so the GPU never reads what is being
 * written); then one instanced strip of quads is drawn a texture. The GPU objects (the pipeline, the depth state, the
 * sampler and the buffers) are made at the first frame with rain and freed at the process's end on the drawing
 * thread, as the sky's are. The textures are the sky's (gta2_view3d_sky_texture: made and kept there until its cache
 * closes), held only for the frame. Nothing is allocated a frame. No ARC.
 */
#import <Metal/Metal.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "gta2_view3d.h"                             /* gta2_view3d_check_word */
#include "gta2_view3d_peds.h"                        /* V3D_PED_BLOCKS_PER_UNIT: GTA III units to blocks */
#include "gta2_view3d_rain.h"
#include "gta2_view3d_shaders.metal.h"               /* k_v3d_rain_src */
#include "gta2_view3d_sky.h"

#define NBUF 3                                       /* instance buffers cycled by frame */
#define NINST (V3D_RAIN_MAX + V3D_SPLASH_MAX)
#define NGROUP (3 * G3S_MAX_RAIN_TEX)                /* RAINDROP's, RAINDROP_SMALL's and RAIN_SPLASH's frames */
enum { P_DROP, P_SMALL, P_SPLASH };                  /* rain.txt's particles 0, 1 and 2 */

typedef struct { float c[4], ax[4], ay[4]; } inst_t; /* the shader's RI: the centre, the half sides along x and y */
_Static_assert(sizeof(inst_t) == 48, "inst_t is the shader's RI: three float4");

static id<MTLRenderPipelineState> g_pp;
static id<MTLDepthStencilState> g_ds;
static id<MTLSamplerState> g_smp;
static id<MTLBuffer> g_buf[NBUF];
static int g_gpu;                                    /* 1 made, -1 could not be (said) */
static int g_cur;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static inst_t g_inst[NINST];                         /* this frame's, in the order made */
static uint8_t g_group[NINST];                       /* ...and the texture group of each */
static int g_check = -1;
static double g_ck_t0;
static int g_ck_drops, g_ck_splashes, g_ck_covered, g_ck_notex, g_ck_eye;
static float g_ck_amount;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void gpu_free(void) {
    [g_pp release], g_pp = nil;
    [g_ds release], g_ds = nil;
    [g_smp release], g_smp = nil;
    for (int i = 0; i < NBUF; i++) [g_buf[i] release], g_buf[i] = nil;
}

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_rain_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] rain: the shaders did not compile: %s; no rain\n", err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_rain_vs"], f = [lib newFunctionWithName:@"v3d_rain_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;   /* the city's pass (gta2_view3d.m's city_pass) */
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;   /* the target's alpha is left alone */
        g_pp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_pp) fprintf(stderr, "[3d] rain: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
        [d release], [v release], [f release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = NO;
        g_ds = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterNotMipmapped;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        g_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
        for (int i = 0; i < NBUF; i++) g_buf[i] = [dev newBufferWithLength:sizeof g_inst options:MTLResourceStorageModeShared];
    }
    int ok = g_pp && g_ds && g_smp;
    for (int i = 0; i < NBUF; i++) ok = ok && g_buf[i];
    if (!ok) {
        fprintf(stderr, "[3d] rain: the GPU objects could not be made; no rain\n");
        gpu_free();
        return -1;
    }
    g_gpu = 1;
    return 0;
}

/* GTA2_3D_CHECK=sky: a line every 5 s. */
static void check_report(void) {
    if (g_check < 0) g_check = gta2_view3d_check_word("sky");
    if (!g_check) return;
    double t = now_s();
    if (g_ck_t0 && t - g_ck_t0 < 5.0) return;
    g_ck_t0 = t;
    fprintf(stderr, "[3d] rain: check: amount %.2f, %d drops and %d splashes drawn, %d covered, %d without a texture%s\n",
            (double)g_ck_amount, g_ck_drops, g_ck_splashes, g_ck_covered, g_ck_notex, g_ck_eye ? "; the eye is covered" : "");
}

/* The life a particle's index is in at game time t (s) and how far through it (0..1): lives of life_ms, each index
 * starting at its own fixed phase so they do not all start together. */
static int64_t life_of(uint32_t index, uint32_t salt, double t, float life_ms, float *frac) {
    uint32_t s = g3s_rain_seed(V3D_RAIN_SEED ^ salt ^ 0x6C8E9CF5u, index, 0);   /* the phase: apart from the places' */
    double k = t * 1000.0 / (double)life_ms + (double)g3s_rain_rand(&s), f = floor(k);
    *frac = (float)(k - f);
    return (int64_t)f;
}

static void put(int *n, int group, const float c[3], const float ax[3], const float ay[3]) {
    inst_t *o = &g_inst[*n];
    g_group[*n] = (uint8_t)group;
    for (int i = 0; i < 3; i++) o->c[i] = c[i], o->ax[i] = ax[i], o->ay[i] = ay[i];
    o->c[3] = o->ax[3] = o->ay[3] = 0.0f;
    (*n)++;
}

void gta2_view3d_rain_draw(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const float view[16], const float eye[3],
                           const float tgt[3], const v3d_dmap_t *m, double game_t) {
    float amount = gta2_view3d_sky_weight(G3S_RAINY);   /* 0 when classic (K13) or with no rain in the mix */
    const g3s_cache_t *c = gta2_view3d_sky_cache();
    g_ck_amount = amount, g_ck_drops = g_ck_splashes = g_ck_covered = g_ck_notex = g_ck_eye = 0;
    if (!(amount > 0.0f) || !c || c->nrain < 3 || g_exit || !e || ulen > 4096) { check_report(); return; }
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
    if (g3s_covered(m, eye[0], eye[1], eye[2])) { g_ck_eye = 1; check_report(); return; }
    if (gpu_init(e.device) != 0) return;
    if (amount > 1.0f) amount = 1.0f;
    int ndrops = (int)lrintf(amount * V3D_RAIN_DROPS), nsplash = (int)lrintf(amount * V3D_RAIN_SPLASHES);
    if (ndrops > V3D_RAIN_MAX) ndrops = V3D_RAIN_MAX;
    if (nsplash > V3D_SPLASH_MAX) nsplash = V3D_SPLASH_MAX;

    /* The camera's right on the ground (the view's x row: 0, 4, 8); the drops stand upright along z. */
    float rx = view[0], ry = view[4], rl = hypotf(rx, ry);
    if (!(rl > 1e-3f)) rx = 1.0f, ry = 0.0f, rl = 1.0f;
    rx /= rl, ry /= rl;
    float top = eye[2] + V3D_RAIN_TOP;
    int n = 0;

    /* The drops: even indices RAINDROP (a frame of raindrop1-4 a life), odd ones RAINDROP_SMALL; each life falls from
     * top to its own column's ground (g3s_ground_z: the street, a roof, a bridge), at a place the LCG draws for that
     * life. */
    for (int i = 0; i < ndrops; i++) {
        int p = (i & 1) ? P_SMALL : P_DROP;
        const g3s_rain_t *r = &c->rain[p];
        if (r->ntex <= 0 || !(r->life > 0.0f)) continue;
        float f;
        int64_t life = life_of((uint32_t)i, 0u, game_t, r->life, &f);
        uint32_t s = g3s_rain_seed(V3D_RAIN_SEED, (uint32_t)i, life);
        float x = g3s_rain_wrap(g3s_rain_rand(&s), tgt[0], V3D_RAIN_HALF);
        float y = g3s_rain_wrap(g3s_rain_rand(&s), tgt[1], V3D_RAIN_HALF);
        int frame = (int)(g3s_rain_rand(&s) * (float)r->ntex);
        float fall = top - g3s_ground_z(m, x, y, top);
        if (!(fall > 0.5f)) continue;                    /* a roof just under the start: no room to fall */
        float z = top - fall * f;
        if (g3s_covered(m, x, y, z)) { g_ck_covered++; continue; }
        float h = r->size * V3D_PED_BLOCKS_PER_UNIT * V3D_RAIN_SCALE;
        float at[3] = { x, y, z }, ax[3] = { rx * h, ry * h, 0.0f }, ay[3] = { 0.0f, 0.0f, h };
        put(&n, p * G3S_MAX_RAIN_TEX + (frame < r->ntex ? frame : r->ntex - 1), at, ax, ay);
    }
    int nd = n;

    /* The splashes: RAIN_SPLASH's frames played over its life, standing on their column's ground, where the drops land. */
    const g3s_rain_t *sp = &c->rain[P_SPLASH];
    for (int j = 0; j < nsplash && sp->ntex > 0 && sp->life > 0.0f; j++) {
        float f, g;
        int64_t life = life_of((uint32_t)j, 0x5A5A5A5Au, game_t, sp->life, &f);
        uint32_t s = g3s_rain_seed(V3D_RAIN_SEED ^ 0x5A5A5A5Au, (uint32_t)j, life);
        float x = g3s_rain_wrap(g3s_rain_rand(&s), tgt[0], V3D_RAIN_HALF);
        float y = g3s_rain_wrap(g3s_rain_rand(&s), tgt[1], V3D_RAIN_HALF);
        g = g3s_ground_z(m, x, y, top);
        if (!(g > 0.0f)) continue;                       /* an open column, off the map or no map: no ground to splash on */
        if (g3s_covered(m, x, y, g)) { g_ck_covered++; continue; }
        int frame = (int)(f * (float)sp->ntex);
        float h = sp->size * V3D_PED_BLOCKS_PER_UNIT * V3D_RAIN_SCALE;
        float at[3] = { x, y, g + h }, ax[3] = { rx * h, ry * h, 0.0f }, ay[3] = { 0.0f, 0.0f, h };
        put(&n, P_SPLASH * G3S_MAX_RAIN_TEX + (frame < sp->ntex ? frame : sp->ntex - 1), at, ax, ay);
    }
    g_ck_drops = nd, g_ck_splashes = n - nd;
    if (n == 0) { check_report(); return; }

    /* Sorted by texture into this frame's buffer: a count and a first place a group. */
    int count[NGROUP] = { 0 }, first[NGROUP], at = 0;
    for (int i = 0; i < n; i++) count[g_group[i]]++;
    for (int k = 0; k < NGROUP; k++) first[k] = at, at += count[k];
    g_cur = (g_cur + 1) % NBUF;
    inst_t *dst = (inst_t *)g_buf[g_cur].contents;
    int fill[NGROUP];
    memcpy(fill, first, sizeof fill);
    for (int i = 0; i < n; i++) dst[fill[g_group[i]]++] = g_inst[i];

    [e setRenderPipelineState:g_pp];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:u length:ulen atIndex:1];
    [e setFragmentBytes:u length:ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    for (int k = 0; k < NGROUP; k++) {
        if (!count[k]) continue;
        int p = k / G3S_MAX_RAIN_TEX;
        id<MTLTexture> t = gta2_view3d_sky_texture(e.device, c->rain[p].tex[k % G3S_MAX_RAIN_TEX]);
        if (!t) { g_ck_notex += count[k]; continue; }
        float grey = p == P_DROP ? V3D_RAIN_DROP_GREY : p == P_SMALL ? V3D_RAIN_SMALL_GREY : V3D_RAIN_SPLASH_GREY;
        float col[4] = { grey, grey, grey, 1.0f };
        [e setFragmentBytes:col length:sizeof col atIndex:1];
        [e setFragmentTexture:t atIndex:0];
        [e setVertexBuffer:g_buf[g_cur] offset:(NSUInteger)first[k] * sizeof(inst_t) atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)count[k]];
    }
    check_report();
}

void gta2_view3d_rain_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) gpu_free();
    else if (g_gpu > 0)
        fprintf(stderr, "[3d] rain: the process leaves from another thread; the rain's GPU objects are left to its end\n");
}
