/*
 * gta2_smaa.m - SMAA 1x on Metal, for GTA2's frames (--aa smaa).
 *
 * A Metal Shading Language port of SMAA.hlsl from SMAA
 * (https://github.com/iryoku/smaa, commit 71c806a8): luma edge detection,
 * blending weight calculation with diagonal and corner detection, and
 * neighbourhood blending, with the HIGH preset's settings (threshold 0.1,
 * 16 search steps, 8 diagonal steps, corner rounding 25). No predication,
 * reprojection or temporal parts. Texture coordinates are Direct3D's
 * (origin at the top left), as Metal's, so the area and search textures
 * (gta2_smaa_tex.c) are used as SMAA publishes them, without flipping.
 * Built without ARC.
 *
 * Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
 * Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
 * Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
 * Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
 * Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to
 * use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
 * of the Software, and to permit persons to whom the Software is furnished to
 * do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software. As clarification, there
 * is no requirement that the copyright notice and permission be included in
 * binary distributions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#import <Metal/Metal.h>
#include <stdio.h>
#include <stdlib.h>
#include "gta2_smaa.h"
#include "gta2_smaa_tex.h"

static const char *k_smaa_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VO { float4 pos [[position]]; };\n"
"vertex VO smaa_vs(uint vid [[vertex_id]]) {\n"
"    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));\n"
"    VO o; o.pos = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1); return o;\n"
"}\n"
"constexpr sampler LS(filter::linear, address::clamp_to_edge);\n"
"constexpr sampler PS(filter::nearest, address::clamp_to_edge);\n"
"#define SMAA_THRESHOLD 0.1f\n"
"#define SMAA_MAX_SEARCH_STEPS 16\n"
"#define SMAA_MAX_SEARCH_STEPS_DIAG 8\n"
"#define SMAA_CORNER_ROUNDING 25\n"
"#define SMAA_LOCAL_CONTRAST_ADAPTATION_FACTOR 2.0f\n"
"#define SMAA_AREATEX_MAX_DISTANCE 16.0f\n"
"#define SMAA_AREATEX_MAX_DISTANCE_DIAG 20.0f\n"
"#define SMAA_AREATEX_PIXEL_SIZE (1.0f / float2(160.0f, 560.0f))\n"
"#define SMAA_AREATEX_SUBTEX_SIZE (1.0f / 7.0f)\n"
"#define SMAA_SEARCHTEX_SIZE float2(66.0f, 33.0f)\n"
"#define SMAA_SEARCHTEX_PACKED_SIZE float2(64.0f, 16.0f)\n"
"#define SMAA_CORNER_ROUNDING_NORM (float(SMAA_CORNER_ROUNDING) / 100.0f)\n"
"#define LZ(t, c) t.sample(LS, c, level(0))\n"
"#define LZO(t, c, o) t.sample(LS, c, level(0), o)\n"
/* rt: SMAA_RT_METRICS, (1 / width, 1 / height, width, height). */

/* ---- first pass: SMAALumaEdgeDetectionPS ---- */
"fragment float4 smaa_edges(VO in [[stage_in]], texture2d<float> col [[texture(0)]], constant float4 &rt [[buffer(0)]]) {\n"
"    float2 tc = in.pos.xy * rt.xy;\n"
"    float4 o0 = rt.xyxy * float4(-1.0f, 0.0f, 0.0f, -1.0f) + tc.xyxy;\n"
"    float4 o1 = rt.xyxy * float4( 1.0f, 0.0f, 0.0f,  1.0f) + tc.xyxy;\n"
"    float4 o2 = rt.xyxy * float4(-2.0f, 0.0f, 0.0f, -2.0f) + tc.xyxy;\n"
"    float3 w = float3(0.2126f, 0.7152f, 0.0722f);\n"
"    float L = dot(col.sample(PS, tc).rgb, w);\n"
"    float Lleft = dot(col.sample(PS, o0.xy).rgb, w);\n"
"    float Ltop = dot(col.sample(PS, o0.zw).rgb, w);\n"
"    float4 delta;\n"
"    delta.xy = abs(L - float2(Lleft, Ltop));\n"
"    float2 edges = step(float2(SMAA_THRESHOLD), delta.xy);\n"
"    if (dot(edges, float2(1.0f)) == 0.0f) { discard_fragment(); return float4(0); }\n"
"    float Lright = dot(col.sample(PS, o1.xy).rgb, w);\n"
"    float Lbottom = dot(col.sample(PS, o1.zw).rgb, w);\n"
"    delta.zw = abs(L - float2(Lright, Lbottom));\n"
"    float2 maxDelta = max(delta.xy, delta.zw);\n"
"    float Lleftleft = dot(col.sample(PS, o2.xy).rgb, w);\n"
"    float Ltoptop = dot(col.sample(PS, o2.zw).rgb, w);\n"
"    delta.zw = abs(float2(Lleft, Ltop) - float2(Lleftleft, Ltoptop));\n"
"    maxDelta = max(maxDelta.xy, delta.zw);\n"
"    float finalDelta = max(maxDelta.x, maxDelta.y);\n"
"    edges.xy *= step(finalDelta, SMAA_LOCAL_CONTRAST_ADAPTATION_FACTOR * delta.xy);\n"
"    return float4(edges, 0.0f, 0.0f);\n"
"}\n"

/* ---- second pass: diagonal searches ---- */
"static float2 decode_diag(float2 e) {\n"
"    e.r = e.r * abs(5.0f * e.r - 5.0f * 0.75f);\n"
"    return round(e);\n"
"}\n"
"static float4 decode_diag(float4 e) {\n"
"    e.rb = e.rb * abs(5.0f * e.rb - 5.0f * 0.75f);\n"
"    return round(e);\n"
"}\n"
"static float2 search_diag1(texture2d<float> et, float2 texcoord, float2 dir, thread float2 &e, float4 rt) {\n"
"    float4 coord = float4(texcoord, -1.0f, 1.0f);\n"
"    float3 t = float3(rt.xy, 1.0f);\n"
"    while (coord.z < float(SMAA_MAX_SEARCH_STEPS_DIAG - 1) && coord.w > 0.9f) {\n"
"        coord.xyz = t * float3(dir, 1.0f) + coord.xyz;\n"
"        e = LZ(et, coord.xy).rg;\n"
"        coord.w = dot(e, float2(0.5f, 0.5f));\n"
"    }\n"
"    return coord.zw;\n"
"}\n"
"static float2 search_diag2(texture2d<float> et, float2 texcoord, float2 dir, thread float2 &e, float4 rt) {\n"
"    float4 coord = float4(texcoord, -1.0f, 1.0f);\n"
"    coord.x += 0.25f * rt.x;\n"
"    float3 t = float3(rt.xy, 1.0f);\n"
"    while (coord.z < float(SMAA_MAX_SEARCH_STEPS_DIAG - 1) && coord.w > 0.9f) {\n"
"        coord.xyz = t * float3(dir, 1.0f) + coord.xyz;\n"
"        e = LZ(et, coord.xy).rg;\n"
"        e = decode_diag(e);\n"
"        coord.w = dot(e, float2(0.5f, 0.5f));\n"
"    }\n"
"    return coord.zw;\n"
"}\n"
"static float2 area_diag(texture2d<float> at, float2 dist, float2 e, float offset) {\n"
"    float2 texcoord = float2(SMAA_AREATEX_MAX_DISTANCE_DIAG) * e + dist;\n"
"    texcoord = SMAA_AREATEX_PIXEL_SIZE * texcoord + 0.5f * SMAA_AREATEX_PIXEL_SIZE;\n"
"    texcoord.x += 0.5f;\n"
"    texcoord.y += SMAA_AREATEX_SUBTEX_SIZE * offset;\n"
"    return LZ(at, texcoord).rg;\n"
"}\n"
"static float2 diag_weights(texture2d<float> et, texture2d<float> at, float2 texcoord, float2 e, float4 rt) {\n"
"    float2 weights = float2(0.0f);\n"
"    float4 d;\n"
"    float2 end;\n"
"    if (e.r > 0.0f) {\n"
"        d.xz = search_diag1(et, texcoord, float2(-1.0f, 1.0f), end, rt);\n"
"        d.x += float(end.y > 0.9f);\n"
"    } else\n"
"        d.xz = float2(0.0f);\n"
"    d.yw = search_diag1(et, texcoord, float2(1.0f, -1.0f), end, rt);\n"
"    if (d.x + d.y > 2.0f) {\n"
"        float4 coords = float4(-d.x + 0.25f, d.x, d.y, -d.y - 0.25f) * rt.xyxy + texcoord.xyxy;\n"
"        float4 c;\n"
"        c.xy = LZO(et, coords.xy, int2(-1, 0)).rg;\n"
"        c.zw = LZO(et, coords.zw, int2( 1, 0)).rg;\n"
"        float4 dc = decode_diag(c);\n"
"        c = float4(dc.y, dc.x, dc.w, dc.z);\n"                       /* c.yxwz = decode(c.xyzw) */
"        float2 cc = float2(2.0f) * c.xz + c.yw;\n"
"        if (d.z >= 0.9f) cc.x = 0.0f;\n"                              /* SMAAMovc(bool2(step(0.9, d.zw)), cc, 0) */
"        if (d.w >= 0.9f) cc.y = 0.0f;\n"
"        weights += area_diag(at, d.xy, cc, 0.0f);\n"
"    }\n"
"    d.xz = search_diag2(et, texcoord, float2(-1.0f, -1.0f), end, rt);\n"
"    if (LZO(et, texcoord, int2(1, 0)).r > 0.0f) {\n"
"        d.yw = search_diag2(et, texcoord, float2(1.0f, 1.0f), end, rt);\n"
"        d.y += float(end.y > 0.9f);\n"
"    } else\n"
"        d.yw = float2(0.0f);\n"
"    if (d.x + d.y > 2.0f) {\n"
"        float4 coords = float4(-d.x, -d.x, d.y, d.y) * rt.xyxy + texcoord.xyxy;\n"
"        float4 c;\n"
"        c.x = LZO(et, coords.xy, int2(-1, 0)).g;\n"
"        c.y = LZO(et, coords.xy, int2( 0, -1)).r;\n"
"        c.zw = LZO(et, coords.zw, int2( 1, 0)).gr;\n"
"        float2 cc = float2(2.0f) * c.xz + c.yw;\n"
"        if (d.z >= 0.9f) cc.x = 0.0f;\n"
"        if (d.w >= 0.9f) cc.y = 0.0f;\n"
"        weights += area_diag(at, d.xy, cc, 0.0f).gr;\n"
"    }\n"
"    return weights;\n"
"}\n"

/* ---- second pass: horizontal and vertical searches ---- */
"static float search_length(texture2d<float> st, float2 e, float offset) {\n"
"    float2 scale = SMAA_SEARCHTEX_SIZE * float2(0.5f, -1.0f);\n"
"    float2 bias = SMAA_SEARCHTEX_SIZE * float2(offset, 1.0f);\n"
"    scale += float2(-1.0f, 1.0f);\n"
"    bias += float2(0.5f, -0.5f);\n"
"    scale *= 1.0f / SMAA_SEARCHTEX_PACKED_SIZE;\n"
"    bias *= 1.0f / SMAA_SEARCHTEX_PACKED_SIZE;\n"
"    return LZ(st, scale * e + bias).r;\n"
"}\n"
"static float search_x_left(texture2d<float> et, texture2d<float> st, float2 texcoord, float end, float4 rt) {\n"
"    float2 e = float2(0.0f, 1.0f);\n"
"    while (texcoord.x > end && e.g > 0.8281f && e.r == 0.0f) {\n"
"        e = LZ(et, texcoord).rg;\n"
"        texcoord = -float2(2.0f, 0.0f) * rt.xy + texcoord;\n"
"    }\n"
"    float offset = -(255.0f / 127.0f) * search_length(st, e, 0.0f) + 3.25f;\n"
"    return rt.x * offset + texcoord.x;\n"
"}\n"
"static float search_x_right(texture2d<float> et, texture2d<float> st, float2 texcoord, float end, float4 rt) {\n"
"    float2 e = float2(0.0f, 1.0f);\n"
"    while (texcoord.x < end && e.g > 0.8281f && e.r == 0.0f) {\n"
"        e = LZ(et, texcoord).rg;\n"
"        texcoord = float2(2.0f, 0.0f) * rt.xy + texcoord;\n"
"    }\n"
"    float offset = -(255.0f / 127.0f) * search_length(st, e, 0.5f) + 3.25f;\n"
"    return -rt.x * offset + texcoord.x;\n"
"}\n"
"static float search_y_up(texture2d<float> et, texture2d<float> st, float2 texcoord, float end, float4 rt) {\n"
"    float2 e = float2(1.0f, 0.0f);\n"
"    while (texcoord.y > end && e.r > 0.8281f && e.g == 0.0f) {\n"
"        e = LZ(et, texcoord).rg;\n"
"        texcoord = -float2(0.0f, 2.0f) * rt.xy + texcoord;\n"
"    }\n"
"    float offset = -(255.0f / 127.0f) * search_length(st, e.gr, 0.0f) + 3.25f;\n"
"    return rt.y * offset + texcoord.y;\n"
"}\n"
"static float search_y_down(texture2d<float> et, texture2d<float> st, float2 texcoord, float end, float4 rt) {\n"
"    float2 e = float2(1.0f, 0.0f);\n"
"    while (texcoord.y < end && e.r > 0.8281f && e.g == 0.0f) {\n"
"        e = LZ(et, texcoord).rg;\n"
"        texcoord = float2(0.0f, 2.0f) * rt.xy + texcoord;\n"
"    }\n"
"    float offset = -(255.0f / 127.0f) * search_length(st, e.gr, 0.5f) + 3.25f;\n"
"    return -rt.y * offset + texcoord.y;\n"
"}\n"
"static float2 area_ortho(texture2d<float> at, float2 dist, float e1, float e2, float offset) {\n"
"    float2 texcoord = float2(SMAA_AREATEX_MAX_DISTANCE) * round(4.0f * float2(e1, e2)) + dist;\n"
"    texcoord = SMAA_AREATEX_PIXEL_SIZE * texcoord + 0.5f * SMAA_AREATEX_PIXEL_SIZE;\n"
"    texcoord.y = SMAA_AREATEX_SUBTEX_SIZE * offset + texcoord.y;\n"
"    return LZ(at, texcoord).rg;\n"
"}\n"
"static float2 corner_h(texture2d<float> et, float2 weights, float4 texcoord, float2 d) {\n"
"    float2 leftRight = step(d.xy, d.yx);\n"
"    float2 rounding = (1.0f - SMAA_CORNER_ROUNDING_NORM) * leftRight;\n"
"    rounding /= leftRight.x + leftRight.y;\n"
"    float2 factor = float2(1.0f);\n"
"    factor.x -= rounding.x * LZO(et, texcoord.xy, int2(0,  1)).r;\n"
"    factor.x -= rounding.y * LZO(et, texcoord.zw, int2(1,  1)).r;\n"
"    factor.y -= rounding.x * LZO(et, texcoord.xy, int2(0, -2)).r;\n"
"    factor.y -= rounding.y * LZO(et, texcoord.zw, int2(1, -2)).r;\n"
"    return weights * saturate(factor);\n"
"}\n"
"static float2 corner_v(texture2d<float> et, float2 weights, float4 texcoord, float2 d) {\n"
"    float2 leftRight = step(d.xy, d.yx);\n"
"    float2 rounding = (1.0f - SMAA_CORNER_ROUNDING_NORM) * leftRight;\n"
"    rounding /= leftRight.x + leftRight.y;\n"
"    float2 factor = float2(1.0f);\n"
"    factor.x -= rounding.x * LZO(et, texcoord.xy, int2( 1, 0)).g;\n"
"    factor.x -= rounding.y * LZO(et, texcoord.zw, int2( 1, 1)).g;\n"
"    factor.y -= rounding.x * LZO(et, texcoord.xy, int2(-2, 0)).g;\n"
"    factor.y -= rounding.y * LZO(et, texcoord.zw, int2(-2, 1)).g;\n"
"    return weights * saturate(factor);\n"
"}\n"
/* SMAABlendingWeightCalculationVS + PS; subsampleIndices 0 (SMAA 1x). */
"fragment float4 smaa_weights(VO in [[stage_in]], texture2d<float> et [[texture(0)]], texture2d<float> at [[texture(1)]],\n"
"                             texture2d<float> st [[texture(2)]], constant float4 &rt [[buffer(0)]]) {\n"
"    float2 texcoord = in.pos.xy * rt.xy;\n"
"    float2 pixcoord = texcoord * rt.zw;\n"
"    float4 offset0 = rt.xyxy * float4(-0.25f, -0.125f,  1.25f, -0.125f) + texcoord.xyxy;\n"
"    float4 offset1 = rt.xyxy * float4(-0.125f, -0.25f, -0.125f,  1.25f) + texcoord.xyxy;\n"
"    float4 offset2 = rt.xxyy * (float4(-2.0f, 2.0f, -2.0f, 2.0f) * float(SMAA_MAX_SEARCH_STEPS)) + float4(offset0.xz, offset1.yw);\n"
"    float4 weights = float4(0.0f);\n"
"    float2 e = et.sample(LS, texcoord).rg;\n"
"    if (e.g > 0.0f) {\n"
"        weights.rg = diag_weights(et, at, texcoord, e, rt);\n"
"        if (weights.r == -weights.g) {\n"
"            float2 d;\n"
"            float3 coords;\n"
"            coords.x = search_x_left(et, st, offset0.xy, offset2.x, rt);\n"
"            coords.y = offset1.y;\n"
"            d.x = coords.x;\n"
"            float e1 = LZ(et, coords.xy).r;\n"
"            coords.z = search_x_right(et, st, offset0.zw, offset2.y, rt);\n"
"            d.y = coords.z;\n"
"            d = abs(round(rt.zz * d - pixcoord.xx));\n"
"            float2 sqrt_d = sqrt(d);\n"
"            float e2 = LZO(et, coords.zy, int2(1, 0)).r;\n"
"            weights.rg = area_ortho(at, sqrt_d, e1, e2, 0.0f);\n"
"            coords.y = texcoord.y;\n"
"            weights.rg = corner_h(et, weights.rg, coords.xyzy, d);\n"
"        } else\n"
"            e.r = 0.0f;\n"
"    }\n"
"    if (e.r > 0.0f) {\n"
"        float2 d;\n"
"        float3 coords;\n"
"        coords.y = search_y_up(et, st, offset1.xy, offset2.z, rt);\n"
"        coords.x = offset0.x;\n"
"        d.x = coords.y;\n"
"        float e1 = LZ(et, coords.xy).g;\n"
"        coords.z = search_y_down(et, st, offset1.zw, offset2.w, rt);\n"
"        d.y = coords.z;\n"
"        d = abs(round(rt.ww * d - pixcoord.yy));\n"
"        float2 sqrt_d = sqrt(d);\n"
"        float e2 = LZO(et, coords.xz, int2(0, 1)).g;\n"
"        weights.ba = area_ortho(at, sqrt_d, e1, e2, 0.0f);\n"
"        coords.x = texcoord.x;\n"
"        weights.ba = corner_v(et, weights.ba, coords.xyxz, d);\n"
"    }\n"
"    return weights;\n"
"}\n"

/* ---- third pass: SMAANeighborhoodBlendingVS + PS ---- */
"fragment float4 smaa_blend(VO in [[stage_in]], texture2d<float> col [[texture(0)]], texture2d<float> bt [[texture(1)]],\n"
"                           constant float4 &rt [[buffer(0)]]) {\n"
"    float2 texcoord = in.pos.xy * rt.xy;\n"
"    float4 offset = rt.xyxy * float4(1.0f, 0.0f, 0.0f, 1.0f) + texcoord.xyxy;\n"
"    float4 a;\n"
"    a.x = bt.sample(LS, offset.xy).a;\n"
"    a.y = bt.sample(LS, offset.zw).g;\n"
"    float4 here = bt.sample(LS, texcoord);\n"
"    a.w = here.x, a.z = here.z;\n"                                        /* a.wz = sample.xz */
"    if (dot(a, float4(1.0f)) < 1e-5f) return LZ(col, texcoord);\n"
"    bool h = max(a.x, a.z) > max(a.y, a.w);\n"
"    float4 blendingOffset = float4(0.0f, a.y, 0.0f, a.w);\n"
"    float2 blendingWeight = a.yw;\n"
"    if (h) blendingOffset = float4(a.x, 0.0f, a.z, 0.0f), blendingWeight = a.xz;\n"
"    blendingWeight /= dot(blendingWeight, float2(1.0f));\n"
"    float4 blendingCoord = blendingOffset * float4(rt.xy, -rt.xy) + texcoord.xyxy;\n"
"    float4 color = blendingWeight.x * LZ(col, blendingCoord.xy);\n"
"    color += blendingWeight.y * LZ(col, blendingCoord.zw);\n"
"    return color;\n"
"}\n";

static id<MTLDevice> g_dev;
static id<MTLRenderPipelineState> g_edges_p, g_weights_p, g_blend_p;
static id<MTLTexture> g_area, g_search, g_edges, g_weights;
static int g_failed;

static id<MTLRenderPipelineState> smaa_pipe(id<MTLLibrary> lib, id<MTLFunction> vs, NSString *fs, MTLPixelFormat f, NSError **err) {
    id<MTLFunction> fn = [lib newFunctionWithName:fs];
    if (!fn) return nil;
    MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
    d.vertexFunction = vs, d.fragmentFunction = fn, d.colorAttachments[0].pixelFormat = f;
    id<MTLRenderPipelineState> p = [g_dev newRenderPipelineStateWithDescriptor:d error:err];
    [d release], [fn release];
    return p;
}
static id<MTLTexture> lookup_tex(MTLPixelFormat f, int w, int h, const void *px, int bpp) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:(NSUInteger)w
                                                                                height:(NSUInteger)h mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [g_dev newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0 withBytes:px
         bytesPerRow:(NSUInteger)(w * bpp)];
    return t;
}

int gta2_smaa_init(void *device) {
    id<MTLDevice> dev = (id<MTLDevice>)device;
    if (!dev) return -1;
    if (g_dev == dev && g_blend_p) return 0;
    if (g_failed) return -1;
    @autoreleasepool {
        g_dev = dev;
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_smaa_src] options:nil error:&err];
        id<MTLFunction> vs = lib ? [lib newFunctionWithName:@"smaa_vs"] : nil;
        if (vs) {
            g_edges_p = smaa_pipe(lib, vs, @"smaa_edges", MTLPixelFormatRG8Unorm, &err);
            g_weights_p = smaa_pipe(lib, vs, @"smaa_weights", MTLPixelFormatRGBA8Unorm, &err);
            g_blend_p = smaa_pipe(lib, vs, @"smaa_blend", MTLPixelFormatBGRA8Unorm, &err);
        }
        [vs release], [lib release];
        if (!g_edges_p || !g_weights_p || !g_blend_p) {
            fprintf(stderr, "[present] SMAA shaders: %s\n", err ? err.localizedDescription.UTF8String : "?");
            g_failed = 1;
            return -1;
        }
        uint8_t *area = malloc(GTA2_SMAA_AREA_W * GTA2_SMAA_AREA_H * 2), search[GTA2_SMAA_SEARCH_W * GTA2_SMAA_SEARCH_H];
        if (!area) { g_failed = 1; return -1; }
        gta2_smaa_area_tex(area, 0);                     /* SMAA 1x reads subsample 0 only */
        gta2_smaa_search_tex(search);
        g_area = lookup_tex(MTLPixelFormatRG8Unorm, GTA2_SMAA_AREA_W, GTA2_SMAA_AREA_H, area, 2);
        g_search = lookup_tex(MTLPixelFormatR8Unorm, GTA2_SMAA_SEARCH_W, GTA2_SMAA_SEARCH_H, search, 1);
        free(area);
        if (!g_area || !g_search) { g_failed = 1; return -1; }
    }
    return 0;
}

static id<MTLTexture> work_tex(id<MTLTexture> t, MTLPixelFormat f, int w, int h) {
    if (t && (int)t.width == w && (int)t.height == h) return t;
    [t release];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:(NSUInteger)w
                                                                                height:(NSUInteger)h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
    return [g_dev newTextureWithDescriptor:d];
}
static void pass(id<MTLCommandBuffer> c, id<MTLTexture> out, id<MTLRenderPipelineState> p, MTLLoadAction load,
                 id<MTLTexture> t0, id<MTLTexture> t1, id<MTLTexture> t2, const float rt[4]) {
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = out;
    pd.colorAttachments[0].loadAction = load;
    pd.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    [e setRenderPipelineState:p];
    [e setFragmentTexture:t0 atIndex:0];
    if (t1) [e setFragmentTexture:t1 atIndex:1];
    if (t2) [e setFragmentTexture:t2 atIndex:2];
    [e setFragmentBytes:rt length:sizeof(float) * 4 atIndex:0];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}

int gta2_smaa_encode(void *cmdbuf, void *color, void *out) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> in = (id<MTLTexture>)color, o = (id<MTLTexture>)out;
    if (!g_blend_p || !c || !in || !o || in.width != o.width || in.height != o.height) return -1;
    int w = (int)in.width, h = (int)in.height;
    g_edges = work_tex(g_edges, MTLPixelFormatRG8Unorm, w, h);
    g_weights = work_tex(g_weights, MTLPixelFormatRGBA8Unorm, w, h);
    if (!g_edges || !g_weights) return -1;
    float rt[4] = { 1.0f / (float)w, 1.0f / (float)h, (float)w, (float)h };
    @autoreleasepool {
        pass(c, g_edges, g_edges_p, MTLLoadActionClear, in, nil, nil, rt);        /* edges: only where found */
        pass(c, g_weights, g_weights_p, MTLLoadActionDontCare, g_edges, g_area, g_search, rt);
        pass(c, o, g_blend_p, MTLLoadActionDontCare, in, g_weights, nil, rt);
    }
    return 0;
}
void gta2_smaa_release(void) {
    [g_edges release], [g_weights release];
    g_edges = g_weights = nil;
}
