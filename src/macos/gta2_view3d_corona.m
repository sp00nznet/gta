/*
 * gta2_view3d_corona.m - the Metal side of GTA III's coronas in GTA2's 3D view (see gta2_view3d_corona.h).
 *
 * Whoever has a light queues a corona (gta2_view3d_corona_add) while the city's props and the cars
 * are drawn; gta2_view3d_corona_flush, after the sprites, copies each used slot's instances into
 * one of three MTLBuffers (cycled by frame, so the GPU never reads what is being written) and
 * draws one instanced strip of quads per slot, ONE, ONE, depth tested and not written. The GPU
 * objects (pipeline, depth state, sampler, buffers and the module's own glow texture) are made once,
 * on the first frame, and do not depend on the cars' cache: lamp coronas draw with the cars off.
 * The queue is one static array. No ARC.
 */
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gta2_view3d_corona.h"
#include "gta2_view3d_shaders.metal.h"

#define NBUF 3                                            /* instance buffers cycled by frame */
#define GLOW_N 64                                         /* the glow texture's side, texels */

_Static_assert(sizeof(v3d_corona_t) == 32, "v3d_corona_t is the shader's CI: packed_float3, float, packed_float3, float");

static v3d_corona_queue_t g_q;
static id<MTLRenderPipelineState> g_pp;
static id<MTLDepthStencilState> g_ds;
static id<MTLSamplerState> g_smp;
static id<MTLBuffer> g_buf[NBUF];
static id<MTLTexture> g_glow;
static int g_gpu;                                         /* 1 made, -1 could not be */
static id<MTLTexture> g_tex[V3D_CORONA_TEX];              /* this frame's slots (owned elsewhere, valid for the frame) */
static int g_ntex;
static uint8_t g_u[256];
static size_t g_ulen;
static float g_cam[8];                                    /* right.xyz 0, up.xyz 0 */
static float g_bright = V3D_CORONA_DAY;
static int g_frame_ok, g_cur;                             /* between frame's 1 and the flush; the buffer in use */
static int g_check = -1;
static uint64_t g_ck_frames, g_ck_n[V3D_CORONA_TEX], g_ck_lost;
static double g_ck_t0;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

/* A soft round glow: white, its value and alpha falling smoothly from the middle to nothing at the rim. */
static id<MTLTexture> make_glow(id<MTLDevice> dev) {
    static uint8_t px[GLOW_N * GLOW_N * 4];
    for (int y = 0; y < GLOW_N; y++)
        for (int x = 0; x < GLOW_N; x++) {
            float dx = ((float)x + 0.5f) / (GLOW_N * 0.5f) - 1.0f, dy = ((float)y + 0.5f) / (GLOW_N * 0.5f) - 1.0f;
            float r = sqrtf(dx * dx + dy * dy), f = 1.0f - r;
            f = f < 0 ? 0 : f * f * (3.0f - 2.0f * f);
            uint8_t v = (uint8_t)(f * 255.0f + 0.5f), *p = &px[(y * GLOW_N + x) * 4];
            p[0] = p[1] = p[2] = p[3] = v;
        }
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                 width:GLOW_N height:GLOW_N mipmapped:NO];
    id<MTLTexture> t = [dev newTextureWithDescriptor:d];
    if (t) [t replaceRegion:MTLRegionMake2D(0, 0, GLOW_N, GLOW_N) mipmapLevel:0 withBytes:px bytesPerRow:GLOW_N * 4];
    return t;
}

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_corona_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] coronas: the shaders did not compile: %s; no coronas\n", err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_corona_vs"], f = [lib newFunctionWithName:@"v3d_corona_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        g_pp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_pp) fprintf(stderr, "[3d] coronas: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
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
        for (int i = 0; i < NBUF; i++)
            g_buf[i] = [dev newBufferWithLength:sizeof g_q.c options:MTLResourceStorageModeShared];
        g_glow = make_glow(dev);
    }
    int ok = g_pp && g_ds && g_smp && g_glow;
    for (int i = 0; i < NBUF; i++) ok = ok && g_buf[i];
    if (!ok) {
        fprintf(stderr, "[3d] coronas: the GPU objects could not be made; no coronas\n");
        gta2_view3d_corona_exit();
        g_gpu = -1;
        return -1;
    }
    g_gpu = 1;
    return 0;
}

static void frame_end(void) {
    v3d_corona_clear(&g_q);
    g_frame_ok = 0, g_ntex = 0;
    memset(g_tex, 0, sizeof g_tex);
}

int gta2_view3d_corona_frame(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const float view[16], float bright) {
    frame_end();
    if (ulen > sizeof g_u) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] coronas: the frame's uniforms are %zu bytes, over the %zu kept; no coronas\n", ulen, sizeof g_u);
        return 0;
    }
    if (gpu_init(e.device) != 0) return 0;
    memcpy(g_u, u, ulen), g_ulen = ulen;
    /* The view is column-major: its x row (the camera's right) is 0, 4, 8; its y row (up) 1, 5, 9. */
    g_cam[0] = view[0], g_cam[1] = view[4], g_cam[2] = view[8], g_cam[3] = 0;
    g_cam[4] = view[1], g_cam[5] = view[5], g_cam[6] = view[9], g_cam[7] = 0;
    g_bright = bright;
    g_frame_ok = 1;
    return 1;
}

float gta2_view3d_corona_bright(void) { return g_bright; }

id<MTLTexture> gta2_view3d_corona_glow(void) { return g_frame_ok ? g_glow : nil; }

int gta2_view3d_corona_slot(id<MTLTexture> t) {
    if (!g_frame_ok || !t) return -1;
    for (int i = 0; i < g_ntex; i++)
        if (g_tex[i] == t) return i;
    if (g_ntex >= V3D_CORONA_TEX) return -1;
    g_tex[g_ntex] = t;
    return g_ntex++;
}

void gta2_view3d_corona_add(int slot, const float pos[3], float size, const float rgb[3], float intensity) {
    if (!g_frame_ok) return;
    v3d_corona_t c = { { pos[0], pos[1], pos[2] }, size, { rgb[0], rgb[1], rgb[2] }, intensity };
    if (slot >= g_ntex) { g_q.lost++; return; }               /* a slot that gta2_view3d_corona_slot did not give */
    v3d_corona_push(&g_q, slot, &c);
}

static void check_report(void) {
    if (g_check < 0) { const char *e = getenv("GTA2_3D_CHECK"); g_check = e && strstr(e, "coronas") != NULL; }
    if (!g_check) return;
    double t = now_s();
    if (!g_ck_t0) g_ck_t0 = t;
    if (t - g_ck_t0 < 5.0) return;
    fprintf(stderr, "[3d] coronas: %llu frames, per frame by slot", (unsigned long long)g_ck_frames);
    for (int i = 0; i < V3D_CORONA_TEX; i++)
        fprintf(stderr, " %.1f", g_ck_frames ? (double)g_ck_n[i] / (double)g_ck_frames : 0.0);
    fprintf(stderr, ", lost %llu\n", (unsigned long long)g_ck_lost);
    memset(g_ck_n, 0, sizeof g_ck_n), g_ck_frames = 0, g_ck_lost = 0, g_ck_t0 = t;
}

void gta2_view3d_corona_flush(id<MTLRenderCommandEncoder> e) {
    if (!g_frame_ok) return;
    check_report();
    if (g_check > 0) {
        g_ck_frames++, g_ck_lost += g_q.lost;
        for (int i = 0; i < V3D_CORONA_TEX; i++) g_ck_n[i] += (uint64_t)g_q.n[i];
    }
    int any = 0;
    for (int i = 0; i < g_ntex; i++) any |= g_q.n[i] > 0;
    if (any) {
        g_cur = (g_cur + 1) % NBUF;
        id<MTLBuffer> b = g_buf[g_cur];
        for (int i = 0; i < g_ntex; i++)
            if (g_q.n[i]) memcpy((char *)b.contents + (size_t)i * sizeof g_q.c[0], g_q.c[i], sizeof g_q.c[0][0] * (size_t)g_q.n[i]);
        [e setRenderPipelineState:g_pp];
        [e setDepthStencilState:g_ds];
        [e setCullMode:MTLCullModeNone];
        [e setVertexBytes:g_u length:g_ulen atIndex:1];
        [e setVertexBytes:g_cam length:sizeof g_cam atIndex:2];
        [e setFragmentSamplerState:g_smp atIndex:0];
        for (int i = 0; i < g_ntex; i++) {
            if (!g_q.n[i]) continue;
            [e setVertexBuffer:b offset:(NSUInteger)i * sizeof g_q.c[0] atIndex:0];
            [e setFragmentTexture:g_tex[i] atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:(NSUInteger)g_q.n[i]];
        }
    }
    if (g_q.lost) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] coronas: more than %d of a texture, or %d textures, in a frame; the rest have none\n",
                                     V3D_CORONA_MAX, V3D_CORONA_TEX);
    }
    frame_end();
}

void gta2_view3d_corona_exit(void) {
    [g_pp release], [g_ds release], [g_smp release], [g_glow release];
    for (int i = 0; i < NBUF; i++) [g_buf[i] release], g_buf[i] = nil;
    g_pp = nil, g_ds = nil, g_smp = nil, g_glow = nil, g_gpu = 0;
    frame_end();
}
