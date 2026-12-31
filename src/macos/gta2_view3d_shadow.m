/*
 * gta2_view3d_shadow.m - GTA III's blob shadows for GTA2's 3D view (see gta2_view3d_shadow.h).
 *
 * Cars and people queue a shadow each while they are drawn (gta2_view3d_cars.m, gta2_view3d_peds.m);
 * gta2_view3d_draw_sprites flushes the queue before its blended sprites. A shadow is its triangles on
 * the ground (v3d_shadow_mesh), kept in one static array a texture, so the flush sends each array as
 * it is, in setVertexBytes chunks: nothing is allocated per frame. One pipeline (k_v3d_shadow_src),
 * SRCALPHA / INVSRCALPHA, depth tested and not written.
 *
 * The glows (gta2_view3d_night.m's pools and beams) are laid the same way into one static array a kind
 * and drawn after the dark shadows by a second pipeline (k_v3d_glow_src), ONE / ONE, made at the first
 * frame that has a glow to draw (never with the classic sky). No ARC.
 */
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gta2_view3d_cars.h"
#include "gta2_view3d_shaders.metal.h"
#include "gta2_view3d_shadow.h"

int gta_menu_gta2_fx3d(void);                                     /* 1 GTA III effects (F10 "3D effects"; gta_menu.c) */

#define MAX_VERTS 12288                                           /* a frame's, a texture: 4096 triangles (a car's shadow is 2 to about 30) */
#define CHUNK_VERTS 168                                           /* 56 triangles * 3 vertices * 24 bytes: under setVertexBytes' 4 KB */
#define GLOW_CHUNK 111                                            /* 37 triangles * 3 vertices * 36 bytes: under 4 KB */

_Static_assert(sizeof(v3d_shadow_vtx_t) == 24, "v3d_shadow_vtx_t is the shader's SHV: packed_float3, packed_float2, float");
_Static_assert(sizeof(v3d_glow_vtx_t) == 36, "v3d_glow_vtx_t is the shader's GLV: packed_float3, packed_float2, packed_float4");

static v3d_shadow_vtx_t g_v[2][MAX_VERTS];                        /* V3D_SHADOW_TEX_CAR's, V3D_SHADOW_TEX_PED's */
static int g_nv[2], g_lost;
static id<MTLRenderPipelineState> g_pp;
static id<MTLDepthStencilState> g_ds;
static id<MTLSamplerState> g_smp;
static int g_gpu;                                                 /* 1 made, -1 could not be */
static id<MTLTexture> g_tex[2];                                   /* the cars' cache's (owned there), valid for the frame */
static uint8_t g_u[256];
static size_t g_ulen;
static const v3d_dmap_t *g_map;
static int g_frame_ok;                                            /* between gta2_view3d_shadow_frame's 1 and the flush */
static int g_said_old;
static float g_strength = V3D_SHADOW_STRENGTH;                    /* gta2_view3d_shadow_set_strength */
/* the glows */
static v3d_glow_vtx_t g_gv[2][MAX_VERTS];                         /* V3D_GLOW_POOL's, V3D_GLOW_BEAM's */
static v3d_shadow_vtx_t g_gmesh[MAX_VERTS];                       /* one glow's triangles, before they take their colour */
static int g_ngv[2], g_glost;
static id<MTLTexture> g_gtex[2];                                  /* gta2_view3d_shadow_glow_textures' (owned elsewhere), for the frame */
static id<MTLRenderPipelineState> g_gpp, g_spp;
static int g_ggpu, g_sgpu;                                        /* 1 made, -1 could not be */
static int g_glow_ok;                                             /* the glows' queue is open: a live map, U kept */
/* the 3D ground skidmarks */
#define SKID_TEX_N 64
static v3d_glow_vtx_t g_sv[MAX_VERTS];
static int g_nsv, g_slost;
static id<MTLTexture> g_stex;
static int g_skid_ok;                                             /* the skidmarks' queue is open: "3D effects" on, their pipeline made */

/* The depth state and the sampler, shared by the dark shadows and the glows: 0, or -1. */
static int common_init(id<MTLDevice> dev) {
    if (!g_ds) {
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = NO;
        g_ds = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
    }
    if (!g_smp) {
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
        g_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
    }
    return g_ds && g_smp ? 0 : -1;
}

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_shadow_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] shadows: the shaders did not compile: %s; the cars keep the rectangle\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_shad_vs"], f = [lib newFunctionWithName:@"v3d_shad_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
        d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        g_pp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_pp) fprintf(stderr, "[3d] shadows: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
        [d release], [v release], [f release], [lib release];
    }
    if (!g_pp || common_init(dev) != 0) return -1;
    g_gpu = 1;
    return 0;
}

/* The glows' pipeline (k_v3d_glow_src, ONE / ONE), at the first frame with a glow to draw: 0, or -1 (said once). */
static int glow_init(id<MTLDevice> dev) {
    if (g_ggpu) return g_ggpu > 0 ? 0 : -1;
    g_ggpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_glow_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] shadows: the glows' shaders did not compile: %s; no light pools or headlight beams\n",
                    err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_glow_vs"], f = [lib newFunctionWithName:@"v3d_glow_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        g_gpp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        if (!g_gpp) fprintf(stderr, "[3d] shadows: the glows' pipeline: %s; no light pools or headlight beams\n",
                            err ? err.localizedDescription.UTF8String : "?");
        [d release], [v release], [f release], [lib release];
    }
    if (!g_gpp || common_init(dev) != 0) return -1;
    g_ggpu = 1;
    return 0;
}

static int skid_init(id<MTLDevice> dev) {
    if (g_sgpu) return g_sgpu > 0 ? 0 : -1;
    g_sgpu = -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_glow_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] skidmarks: the shader did not build (%s); the marks keep GTA2's cards\n",
                    err ? err.localizedDescription.UTF8String : "no reason given");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_glow_vs"], f = [lib newFunctionWithName:@"v3d_skid_fs"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = v, d.fragmentFunction = f;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
        d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        g_spp = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        [d release], [v release], [f release], [lib release];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:SKID_TEX_N height:SKID_TEX_N mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        g_stex = [dev newTextureWithDescriptor:td];
        if (g_stex) {
            static uint8_t px[SKID_TEX_N * SKID_TEX_N * 4];
            v3d_skid_tex_fill(px, SKID_TEX_N, SKID_TEX_N);
            [g_stex replaceRegion:MTLRegionMake2D(0, 0, SKID_TEX_N, SKID_TEX_N) mipmapLevel:0 withBytes:px bytesPerRow:SKID_TEX_N * 4];
        }
    }
    if (!g_spp || !g_stex || common_init(dev) != 0) {
        fprintf(stderr, "[3d] skidmarks: %s could not be made; the marks keep GTA2's cards\n",
                !g_spp ? "the pipeline" : !g_stex ? "the texture" : "the depth state or the sampler");
        return -1;
    }
    g_sgpu = 1;
    fprintf(stderr, "[3d] skidmarks: GTA2's tyre marks laid on the ground as strips (\"3D effects\"), a drawn tread texture "
            "(GTA III's own skid texture is not in the converted cache)\n");
    return 0;
}

static void frame_end(void) {
    g_nv[0] = g_nv[1] = 0, g_frame_ok = 0, g_tex[0] = g_tex[1] = nil, g_map = NULL;
    g_ngv[0] = g_ngv[1] = 0, g_glow_ok = 0, g_gtex[0] = g_gtex[1] = nil;
    g_nsv = 0, g_skid_ok = 0;
}

int gta2_view3d_shadow_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, const v3d_dmap_t *map) {
    frame_end();
    if (!map) return 0;                                /* no live map: today's drawing, the rectangle stays */
    if (ulen > sizeof g_u) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] shadows: the frame's uniforms are %zu bytes, over the %zu kept; no GTA III shadows "
                                     "or glows, the cars keep the rectangle\n", ulen, sizeof g_u);
        return 0;
    }
    memcpy(g_u, u, ulen), g_ulen = ulen;
    g_map = map;
    g_glow_ok = 1;                                     /* the glows' queue: whatever "3D effects" and the cars' cache say */
    /* the skidmarks' queue: "3D effects" on, a live map to lay them on, their pipeline made (else the cards stay) */
    g_skid_ok = gta_menu_gta2_fx3d() && map && skid_init(enc.device) == 0;
    if (!gta_menu_gta2_fx3d()) return 0;               /* the dark shadows follow "3D effects" */
    int idx[2];
    if (!gta2_view3d_cars_shadow_textures(idx)) return 0;     /* said by the cars: no folder, or a broken one */
    if (idx[0] < 0 || idx[1] < 0) {                    /* an old cache, or a disc without them: today's drawing */
        if (!g_said_old)
            g_said_old = 1, fprintf(stderr, "[3d] cars: convert again for GTA III shadows (the cache has no %s; if the converter "
                                    "said \"shadows: ... not in particle.txd\", your disc has none and converting again will "
                                    "not help); the cars keep the dark rectangle\n",
                                    idx[0] < 0 && idx[1] < 0 ? "shad_car or shad_ped" : idx[0] < 0 ? "shad_car" : "shad_ped");
        return 0;
    }
    if (gpu_init(enc.device) != 0) return 0;
    g_tex[0] = gta2_view3d_cars_texture(enc.device, (uint32_t)idx[0]);
    g_tex[1] = gta2_view3d_cars_texture(enc.device, (uint32_t)idx[1]);
    if (!g_tex[0] || !g_tex[1]) { g_tex[0] = g_tex[1] = nil; return 0; }
    g_frame_ok = 1;
    return 1;
}

void gta2_view3d_shadow_box(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha, int tex) {
    if (!g_frame_ok || (tex != V3D_SHADOW_TEX_CAR && tex != V3D_SHADOW_TEX_PED)) return;
    v3d_shadow_vtx_t *v = &g_v[tex][g_nv[tex]];
    int n = v3d_shadow_mesh(g_map, cx, cy, z, heading, half_len, half_wid, v, MAX_VERTS - g_nv[tex]);
    if (n < 0) { g_lost++; return; }                   /* no room left this frame */
    for (int i = 0; i < n; i++) v[i].a = g_strength * alpha;
    g_nv[tex] += n;                                    /* 0: no ground under it, no shadow */
}

void gta2_view3d_shadow_car(float cx, float cy, float z, float heading, float half_len, float half_wid, float alpha) {
    gta2_view3d_shadow_box(cx, cy, z, heading, half_len + V3D_SHADOW_CAR_MARGIN, half_wid + V3D_SHADOW_CAR_MARGIN, alpha,
                           V3D_SHADOW_TEX_CAR);
}

void gta2_view3d_shadow_ped(const float feet[3], float heading, float alpha) {
    gta2_view3d_shadow_box(feet[0], feet[1], feet[2], heading, V3D_SHADOW_PED * 0.5f, V3D_SHADOW_PED * 0.5f, alpha,
                           V3D_SHADOW_TEX_PED);
}

id<MTLTexture> gta2_view3d_shadow_texture(int tex) {
    return g_frame_ok && (tex == V3D_SHADOW_TEX_CAR || tex == V3D_SHADOW_TEX_PED) ? g_tex[tex] : nil;
}

void gta2_view3d_shadow_glow_textures(id<MTLTexture> pool, id<MTLTexture> beam) {
    if (!g_glow_ok) return;
    g_gtex[V3D_GLOW_POOL] = pool, g_gtex[V3D_GLOW_BEAM] = beam;
}

void gta2_view3d_shadow_glow(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                             float alpha, int kind) {
    if (!g_glow_ok || (kind != V3D_GLOW_POOL && kind != V3D_GLOW_BEAM) || !g_gtex[kind] || !(alpha > 0)) return;
    int n = v3d_shadow_mesh(g_map, cx, cy, z, heading, half_len, half_wid, g_gmesh, MAX_VERTS - g_ngv[kind]);
    if (n < 0) { g_glost++; return; }                  /* no room left this frame */
    v3d_glow_vtx_t *v = &g_gv[kind][g_ngv[kind]];
    for (int i = 0; i < n; i++) {
        memcpy(v[i].p, g_gmesh[i].p, sizeof v[i].p), memcpy(v[i].uv, g_gmesh[i].uv, sizeof v[i].uv);
        v[i].rgba[0] = rgb[0], v[i].rgba[1] = rgb[1], v[i].rgba[2] = rgb[2], v[i].rgba[3] = alpha;
    }
    g_ngv[kind] += n;                                  /* 0: no ground under it, no glow */
}

int gta2_view3d_shadow_skid(float cx, float cy, float z, float heading, float half_len, float half_wid, const float rgb[3],
                            float alpha) {
    if (!g_skid_ok) return 0;
    if (!(alpha > 0)) return 1;                        /* faded out: nothing to draw, and no card either */
    int n = v3d_shadow_mesh(g_map, cx, cy, z, heading, half_len, half_wid, g_gmesh, MAX_VERTS - g_nsv);
    if (n < 0) {                                       /* no room left this frame: the card stays */
        if (!g_slost++) fprintf(stderr, "[3d] skidmarks: over %d vertices in a frame; the rest keep GTA2's cards\n", MAX_VERTS);
        return 0;
    }
    if (n == 0) return 0;                              /* no ground under it: the card stays */
    v3d_glow_vtx_t *v = &g_sv[g_nsv];
    for (int i = 0; i < n; i++) {
        memcpy(v[i].p, g_gmesh[i].p, sizeof v[i].p), memcpy(v[i].uv, g_gmesh[i].uv, sizeof v[i].uv);
        v[i].rgba[0] = rgb[0], v[i].rgba[1] = rgb[1], v[i].rgba[2] = rgb[2], v[i].rgba[3] = alpha;
    }
    g_nsv += n;
    return 1;
}

static void skid_flush(id<MTLRenderCommandEncoder> e) {
    if (!g_skid_ok || !g_nsv) return;
    [e setRenderPipelineState:g_spp];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:g_u length:g_ulen atIndex:1];
    [e setFragmentBytes:g_u length:g_ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    [e setFragmentTexture:g_stex atIndex:0];
    for (int at = 0; at < g_nsv; at += GLOW_CHUNK) {
        int n = g_nsv - at < GLOW_CHUNK ? g_nsv - at : GLOW_CHUNK;
        [e setVertexBytes:&g_sv[at] length:sizeof g_sv[0] * (size_t)n atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)n];
    }
}

/* The glows queued, after the dark shadows: one texture a kind. */
static void glow_flush(id<MTLRenderCommandEncoder> e) {
    if (g_glost) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] shadows: more than %d vertices of light pools or of headlight beams in a frame; "
                                     "the rest are not drawn\n", MAX_VERTS);
        g_glost = 0;
    }
    if (!g_ngv[0] && !g_ngv[1]) return;
    if (glow_init(e.device) != 0) return;
    [e setRenderPipelineState:g_gpp];
    [e setDepthStencilState:g_ds];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:g_u length:g_ulen atIndex:1];
    [e setFragmentBytes:g_u length:g_ulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    for (int k = 0; k < 2; k++) {                      /* the pools, then the beams */
        if (!g_ngv[k] || !g_gtex[k]) continue;
        [e setFragmentTexture:g_gtex[k] atIndex:0];
        for (int at = 0; at < g_ngv[k]; at += GLOW_CHUNK) {
            int n = g_ngv[k] - at < GLOW_CHUNK ? g_ngv[k] - at : GLOW_CHUNK;
            [e setVertexBytes:&g_gv[k][at] length:sizeof g_gv[k][0] * (size_t)n atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)n];
        }
    }
}

void gta2_view3d_shadow_flush(id<MTLRenderCommandEncoder> e) {
    skid_flush(e);                                     /* the tyre marks on the road, beneath the cars' shadows */
    if (!g_frame_ok) {
        if (g_glow_ok) glow_flush(e);
        frame_end();
        return;
    }
    if (g_lost) {
        static int said;
        if (!said) said = 1, fprintf(stderr, "[3d] shadows: more than %d vertices of one texture in a frame; the rest have none\n",
                                     MAX_VERTS);
        g_lost = 0;
    }
    if (g_nv[0] || g_nv[1]) {
        [e setRenderPipelineState:g_pp];
        [e setDepthStencilState:g_ds];
        [e setCullMode:MTLCullModeNone];
        [e setVertexBytes:g_u length:g_ulen atIndex:1];
        [e setFragmentBytes:g_u length:g_ulen atIndex:0];
        [e setFragmentSamplerState:g_smp atIndex:0];
        for (int t = 0; t < 2; t++) {                  /* the cars', then the people's: one texture each */
            if (!g_nv[t]) continue;
            [e setFragmentTexture:g_tex[t] atIndex:0];
            for (int at = 0; at < g_nv[t]; at += CHUNK_VERTS) {
                int n = g_nv[t] - at < CHUNK_VERTS ? g_nv[t] - at : CHUNK_VERTS;
                [e setVertexBytes:&g_v[t][at] length:sizeof g_v[t][0] * (size_t)n atIndex:0];
                [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:(NSUInteger)n];
            }
        }
    }
    if (g_glow_ok) glow_flush(e);                      /* the light on the ground, over the dark */
    frame_end();                                       /* a shadow queued after this one is not drawn */
}

void gta2_view3d_shadow_set_strength(float s) {
    g_strength = isnan(s) ? V3D_SHADOW_STRENGTH : s < 0.0f ? 0.0f : s > 1.0f ? 1.0f : s;
}

void gta2_view3d_shadow_exit(void) {
    [g_pp release], [g_ds release], [g_smp release], [g_gpp release], [g_spp release], [g_stex release];
    g_pp = nil, g_ds = nil, g_smp = nil, g_gpu = 0, g_gpp = nil, g_ggpu = 0, g_spp = nil, g_stex = nil, g_sgpu = 0;
    frame_end();
}
