/*
 * gta2_metal_present.m - GTA2's frame from its GPU texture into the
 * presenter's target, as the readback path would have shown it.
 *
 * The readback path packs the frame into the primary surface's format
 * (RGB565 for GTA2) on the GPU, copies it to memory, applies the display
 * gamma there (gta2_gamma_filter: bit-replicated to 8 bits, then the table)
 * and uploads it to SDL again. This shader does the same arithmetic in one
 * pass: the quantization is pack's own expression, so the picture is the
 * same to the bit; tests/gta2_metal_present_test.m checks it against
 * gta2_gamma_filter. Built without ARC.
 */
#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_metal_present.h"
#include "gta2_smaa.h"

static const char *k_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct VO { float4 pos [[position]]; };\n"
/* One triangle over the whole target: (-1,1), (3,1), (-1,-3). */
"vertex VO pv(uint vid [[vertex_id]]) {\n"
"    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));\n"
"    VO o; o.pos = float4(p.x * 2 - 1, 1 - p.y * 2, 0, 1); return o;\n"
"}\n"
/* d3d_metal.m's pack: the channel rounded to b bits; then widened to 8 by
 * repeating its bits (565's 5 bits: q << 3 | q >> 2), as SDL converts. */
"static uint widen(float c, uint b) {\n"
"    if (b == 0u) return 0u;\n"
"    uint q = uint(clamp(c, 0.0f, 1.0f) * float((1u << b) - 1u) + 0.5f);\n"
"    if (b >= 8u) return q >> (b - 8u);\n"
"    uint v = q << (8u - b), top = v;\n"
"    for (uint s = b; s < 8u; s += b) v |= top >> s;\n"
"    return v;\n"
"}\n"
"fragment float4 pf(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]],\n"
"                   constant uchar *lut [[buffer(0)]], constant uint4 &bits [[buffer(1)]]) {\n"
"    uint2 p = uint2(in.pos.xy);\n"
"    if (p.x >= t.get_width() || p.y >= t.get_height()) return float4(0, 0, 0, 1);\n"
"    float4 c = t.read(p);\n"
"    float3 o;\n"
"    for (uint i = 0; i < 3u; i++) o[i] = float(lut[i * 256u + widen(c[i], bits[i])]) / 255.0f;\n"
"    return float4(o, 1);\n"
"}\n"
/* The picture effects (gta2_metal_present_picture), all after the gamma, on
 * the frame as pf shows it: a contrast-adaptive sharpen over the four
 * neighbours (AMD's CAS idea: less where the local contrast is already high),
 * contrast about mid-grey, saturation and vibrance about Rec. 709 luma (vibrance
 * favouring the less saturated colours), and a vignette in the corners.
 * Optional too: FXAA (Lottes' FXAA 3.11 console form, on the shown image,
 * with its own bilinear taps) before the rest, and a 3D colour LUT (.cube)
 * after the grading, before the vignette.
 * Bloom (gta2_metal_present_bloom) is screen-blended in after the sharpen,
 * from the frame's bloom texture (bl_*, below), before the grading.
 * a: sharpen, contrast, saturation, vibrance; b: vignette, fxaa, lut strength,
 * lut size; c: bloom amount (the strength over the levels summed). */
"struct FX { float4 a; float4 b; float4 c; };\n"
"static float3 shown(texture2d<float, access::read> t, int2 q, constant uchar *lut, constant uint4 &bits) {\n"
"    q = clamp(q, int2(0), int2(int(t.get_width()) - 1, int(t.get_height()) - 1));\n"
"    float4 c = t.read(uint2(q));\n"
"    float3 o;\n"
"    for (uint i = 0; i < 3u; i++) o[i] = float(lut[i * 256u + widen(c[i], bits[i])]) / 255.0f;\n"
"    return o;\n"
"}\n"
"static float3 bilin(texture2d<float, access::read> t, float2 x, constant uchar *lut, constant uint4 &bits) {\n"
"    float2 f = x - 0.5f, b = floor(f), w = f - b;\n"
"    int2 i = int2(b);\n"
"    return mix(mix(shown(t, i, lut, bits), shown(t, i + int2(1, 0), lut, bits), w.x),\n"
"               mix(shown(t, i + int2(0, 1), lut, bits), shown(t, i + int2(1, 1), lut, bits), w.x), w.y);\n"
"}\n"
"static float luma(float3 c) { return dot(c, float3(0.299f, 0.587f, 0.114f)); }\n"
"static float3 fxaa(texture2d<float, access::read> t, int2 p, float3 m, constant uchar *lut, constant uint4 &bits) {\n"
"    float lNW = luma(shown(t, p + int2(-1, -1), lut, bits)), lNE = luma(shown(t, p + int2(1, -1), lut, bits));\n"
"    float lSW = luma(shown(t, p + int2(-1, 1), lut, bits)), lSE = luma(shown(t, p + int2(1, 1), lut, bits));\n"
"    float lM = luma(m);\n"
"    float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE))), lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));\n"
"    float2 dir = float2(-((lNW + lNE) - (lSW + lSE)), (lNW + lSW) - (lNE + lSE));\n"
"    float reduce = max((lNW + lNE + lSW + lSE) * (0.25f / 8.0f), 1.0f / 128.0f);\n"
"    float rcp = 1.0f / (min(fabs(dir.x), fabs(dir.y)) + reduce);\n"
"    dir = clamp(dir * rcp, float2(-8.0f), float2(8.0f));\n"
"    float2 c = float2(p) + 0.5f;\n"
"    float3 a = 0.5f * (bilin(t, c + dir * (1.0f / 3.0f - 0.5f), lut, bits) + bilin(t, c + dir * (2.0f / 3.0f - 0.5f), lut, bits));\n"
"    float3 b = a * 0.5f + 0.25f * (bilin(t, c - dir * 0.5f, lut, bits) + bilin(t, c + dir * 0.5f, lut, bits));\n"
"    float lB = luma(b);\n"
"    return (lB < lMin || lB > lMax) ? a : b;\n"
"}\n"
"fragment float4 pf_fx(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]],\n"
"                      texture3d<float, access::sample> grade [[texture(1)]], texture2d<float> glow [[texture(2)]],\n"
"                      constant uchar *lut [[buffer(0)]], constant uint4 &bits [[buffer(1)]], constant FX &fx [[buffer(2)]]) {\n"
"    int2 p = int2(in.pos.xy);\n"
"    if (p.x >= int(t.get_width()) || p.y >= int(t.get_height())) return float4(0, 0, 0, 1);\n"
"    float3 c = shown(t, p, lut, bits);\n"
"    if (fx.b.y > 0) c = fxaa(t, p, c, lut, bits);\n"
"    if (fx.a.x > 0) {\n"
"        float3 n = shown(t, p + int2(0, -1), lut, bits), s = shown(t, p + int2(0, 1), lut, bits);\n"
"        float3 w = shown(t, p + int2(-1, 0), lut, bits), e = shown(t, p + int2(1, 0), lut, bits);\n"
"        float3 mn = min(c, min(min(n, s), min(w, e))), mx = max(c, max(max(n, s), max(w, e)));\n"
"        float3 amp = sqrt(clamp(min(mn, 1 - mx) / max(mx, float3(1e-5)), 0.0f, 1.0f));\n"
"        float3 k = -amp / mix(8.0f, 5.0f, fx.a.x);\n"
"        c = clamp((c + k * (n + s + w + e)) / (1 + 4 * k), 0.0f, 1.0f);\n"
"    }\n"
"    if (fx.c.x > 0) {\n"
"        constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
"        float2 uv = (float2(p) + 0.5f) / float2(t.get_width(), t.get_height());\n"
"        float3 g = clamp(glow.sample(lin, uv).rgb * fx.c.x, 0.0f, 1.0f);\n"
"        c = 1 - (1 - c) * (1 - g);\n"
"    }\n"
"    if (fx.a.y != 0) c = clamp((c - 0.5f) * (1 + fx.a.y) + 0.5f, 0.0f, 1.0f);\n"
"    float l = dot(c, float3(0.2126f, 0.7152f, 0.0722f));\n"
"    if (fx.a.z != 0) c = clamp(mix(float3(l), c, 1 + fx.a.z), 0.0f, 1.0f);\n"
"    if (fx.a.w != 0) {\n"
"        float sat = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));\n"
"        l = dot(c, float3(0.2126f, 0.7152f, 0.0722f));\n"
"        c = clamp(mix(float3(l), c, 1 + fx.a.w * (1 - sat)), 0.0f, 1.0f);\n"
"    }\n"
"    if (fx.b.z > 0) {\n"
"        constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
"        float n = fx.b.w;\n"
"        float3 g = grade.sample(lin, c * ((n - 1) / n) + 0.5f / n).rgb;\n"
"        c = clamp(mix(c, g, fx.b.z), 0.0f, 1.0f);\n"
"    }\n"
"    if (fx.b.x > 0) {\n"
"        float2 uv = (float2(p) + 0.5f) / float2(t.get_width(), t.get_height()) - 0.5f;\n"
"        float d = length(uv) * 1.41421356f;\n"
"        c *= 1 - fx.b.x * smoothstep(0.5f, 1.0f, d);\n"
"    }\n"
"    return float4(c, 1);\n"
"}\n"
/* Bloom, made with the frame on Direct3D's queue (gta2_metal_present_bloom_frame).
 * bl_pre: 4x4 texels of the frame to one (a quarter of each side), as four
 * bilinear taps each the mean of 2x2 texels, averaged with 1/(1+luma)
 * weights (a lone bright group does not flicker); then the display table on
 * that mean (bloom needs no exact quantization), and kept above a soft
 * threshold on its brightest channel (knee k),
 * rescaled so that white gives its whole colour (a frame has no HDR range).
 * bl_down: half the size again, the 13-tap filter (Jimenez, "Next generation
 * post processing in Call of Duty: Advanced Warfare", SIGGRAPH 2014).
 * bl_up: the smaller level blurred by a 3x3 tent, added to this level. */
"fragment float4 bl_pre(VO in [[stage_in]], texture2d<float> t [[texture(0)]],\n"
"                       constant uchar *lut [[buffer(0)]], constant uint4 &bits [[buffer(1)]], constant float4 &th [[buffer(2)]]) {\n"
"    constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
"    float2 d = 1.0f / float2(t.get_width(), t.get_height()), o = floor(in.pos.xy) * 4;\n"
"    float3 s = 0; float n = 0;\n"
"    for (int y = 0; y < 2; y++) for (int x = 0; x < 2; x++) {\n"
"        float3 c = t.sample(lin, (o + float2(2 * x + 1, 2 * y + 1)) * d).rgb;\n"
"        float w = 1 / (1 + luma(c));\n"
"        s += c * w, n += w;\n"
"    }\n"
"    s /= n;\n"
"    float3 c;\n"
"    for (uint i = 0; i < 3u; i++) c[i] = bits[i] ? float(lut[i * 256u + uint(clamp(s[i], 0.0f, 1.0f) * 255.0f + 0.5f)]) / 255.0f : 0.0f;\n"

"    float b = max(c.r, max(c.g, c.b)), k = th.y;\n"
"    float soft = clamp(b - th.x + k, 0.0f, 2 * k);\n"
"    soft = soft * soft / (4 * k + 1e-5f);\n"
"    return float4(c * (max(soft, b - th.x) / (max(b, 1e-5f) * (1 - th.x))), 1);\n"
"}\n"
"fragment float4 bl_down(VO in [[stage_in]], texture2d<float> s [[texture(0)]], constant float2 &size [[buffer(0)]]) {\n"
"    constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
"    float2 uv = in.pos.xy / size, d = 1.0f / float2(s.get_width(), s.get_height());\n"
"#define S(x, y) s.sample(lin, uv + float2(x, y) * d).rgb\n"
"    float3 r = S(0, 0) * 0.125f + (S(-2, -2) + S(2, -2) + S(-2, 2) + S(2, 2)) * 0.03125f\n"
"             + (S(0, -2) + S(-2, 0) + S(2, 0) + S(0, 2)) * 0.0625f + (S(-1, -1) + S(1, -1) + S(-1, 1) + S(1, 1)) * 0.125f;\n"
"#undef S\n"
"    return float4(r, 1);\n"
"}\n"
"fragment float4 bl_up(VO in [[stage_in]], texture2d<float> lo [[texture(0)]], texture2d<float, access::read> hi [[texture(1)]],\n"
"                      constant float2 &size [[buffer(0)]]) {\n"
"    constexpr sampler lin(filter::linear, address::clamp_to_edge);\n"
"    float2 uv = in.pos.xy / size, d = 1.0f / float2(lo.get_width(), lo.get_height());\n"
"#define S(x, y) lo.sample(lin, uv + float2(x, y) * d).rgb\n"
"    float3 r = (S(-1, -1) + S(1, -1) + S(-1, 1) + S(1, 1) + 2 * (S(0, -1) + S(-1, 0) + S(1, 0) + S(0, 1)) + 4 * S(0, 0)) / 16;\n"
"#undef S\n"
"    return float4(hi.read(uint2(in.pos.xy)).rgb + r, 1);\n"
"}\n"
/* The scaler (gta2_metal_present_scaler), on Direct3D's queue with the frame.
 * Lanczos-3, one axis a pass: sc_h from the frame to its shown width (each
 * tap the frame as pf quantizes it, widened to 8 bits), sc_v from there to
 * the shown height. Weights over linear light (sRGB's curve), normalized;
 * when shrinking, the kernel is widened by the ratio (supersampling's
 * downsample: every source pixel counts). The result is clamped and rounded
 * to 8 bits: the presenter then reads it with 8-bit channels, exactly.
 * lin: sRGB's curve for each 8-bit value (made on the CPU, exactly).
 * k: the source-over-shown ratio on this axis, the kernel's scale (the
 * ratio, at least 1), its reach (3 times that), the source's last index.
 * sc_q: the frame quantized as pf does, for MetalFX's input. */
"static float lanczos3(float x) {\n"
"    x = fabs(x);\n"
"    if (x < 1e-5f) return 1;\n"
"    if (x >= 3) return 0;\n"
"    float a = M_PI_F * x;\n"
"    return 3 * sin(a) * sin(a / 3) / (a * a);\n"
"}\n"
"static float3 to_srgb(float3 c) { return select(1.055f * precise::pow(c, 1 / 2.4f) - 0.055f, c * 12.92f, c <= 0.0031308f); }\n"
"fragment float4 sc_h(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]],\n"
"                     constant uint4 &bits [[buffer(1)]], constant float4 &k [[buffer(2)]], constant float *lin [[buffer(3)]]) {\n"
"    int y = int(in.pos.y);\n"
"    float c = in.pos.x * k.x - 0.5f;\n"
"    int lo = int(ceil(c - k.z)), hi = int(floor(c + k.z));\n"
"    float3 acc = 0; float ws = 0;\n"
"    for (int i = lo; i <= hi; i++) {\n"
"        float w = lanczos3((float(i) - c) / k.y);\n"
"        float4 v = t.read(uint2(clamp(i, 0, int(k.w)), y));\n"
"        acc += w * float3(lin[widen(v.r, bits.r)], lin[widen(v.g, bits.g)], lin[widen(v.b, bits.b)]), ws += w;\n"
"    }\n"
"    return float4(float3(half3(acc / ws)), 1);                /* rounded to the half the target keeps */\n"
"}\n"
"fragment float4 sc_v(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]], constant float4 &k [[buffer(2)]]) {\n"
"    int x = int(in.pos.x);\n"
"    float c = in.pos.y * k.x - 0.5f;\n"
"    int lo = int(ceil(c - k.z)), hi = int(floor(c + k.z));\n"
"    float3 acc = 0; float ws = 0;\n"
"    for (int i = lo; i <= hi; i++) {\n"
"        float w = lanczos3((float(i) - c) / k.y);\n"
"        acc += w * t.read(uint2(x, clamp(i, 0, int(k.w)))).rgb, ws += w;\n"
"    }\n"
"    float3 o = to_srgb(clamp(acc / ws, 0.0f, 1.0f));\n"
"    return float4(floor(o * 255.0f + 0.5f) / 255.0f, 1);\n"
"}\n"
/* Ambient occlusion (gta2_metal_present_ao), on the world before the HUD,
 * from the distances Direct3D drew with it (d3d_metal.m, hle_metal_ao: per
 * pixel, the distance from the camera in blocks, 1 / rhw of the nearest
 * surface; 65504 where none, as under a sprite or the sky). A point is put
 * back in camera space, in blocks: ((x - cx) d / F, (y - cy) d / F, d), F the
 * pixels a block spans at distance 1 (measured from the frame's own tiles).
 * Its normal comes from the neighbours (the side that differs less, so edges
 * keep their own). 16 points of a disc of k.y blocks around it, turned by a
 * per-pixel noise, occlude it by how far in front of its surface they are
 * (normal-oriented hemisphere SSAO), fading with distance: the ground at a
 * wall's foot and the wall's foot darken, a roof's edge does not. ao_raw
 * works at half the size (each of its pixels for the top-left one of 2 x 2);
 * with its distance; ao_apply takes the 3 x 3 half-size values around a
 * pixel, weighted by how alike their distances are to its own, and
 * multiplies the world by them.
 * k: F, radius (blocks), strength, 0. */
"static float3 ao_pos(texture2d<float, access::read> d, int2 q, float F) {\n"
"    q = clamp(q, int2(0), int2(d.get_width(), d.get_height()) - 1);\n"
"    float z = d.read(uint2(q)).r;\n"
"    float2 c = (float2(q) + 0.5f - float2(d.get_width(), d.get_height()) * 0.5f) * z / F;\n"
"    return float3(c, z);\n"
"}\n"
"fragment float4 ao_raw(VO in [[stage_in]], texture2d<float, access::read> d [[texture(0)]], constant float4 &k [[buffer(0)]]) {\n"
"    int2 p = int2(in.pos.xy) * 2;\n"
"    float3 P = ao_pos(d, p, k.x);\n"
"    if (P.z > 1000.0f || k.x <= 0) return float4(1, 65504, 0, 1);\n"
"    float3 l = ao_pos(d, p - int2(1, 0), k.x), r = ao_pos(d, p + int2(1, 0), k.x);\n"
"    float3 u = ao_pos(d, p - int2(0, 1), k.x), w = ao_pos(d, p + int2(0, 1), k.x);\n"
"    float3 dx = abs(r.z - P.z) < abs(P.z - l.z) ? r - P : P - l;\n"
"    float3 dy = abs(w.z - P.z) < abs(P.z - u.z) ? w - P : P - u;\n"
"    if (max(abs(dx.z), abs(dy.z)) > 100.0f) return float4(1, P.z, 0, 1);\n"
"    float3 N = normalize(cross(dx, dy));\n"
"    if (N.z > 0) N = -N;\n"                                          /* towards the camera (it looks along +z) */
"    float R = k.y, rpx = min(k.x * R / P.z, 96.0f);\n"
"    float rot = fract(52.9829189f * fract(dot(in.pos.xy, float2(0.06711056f, 0.00583715f)))) * 6.2831853f, occ = 0;\n"
"    for (int i = 0; i < 12; i++) {\n"
"        float t = (float(i) + 0.5f) / 12.0f, a = rot + float(i) * 2.3999632f;\n"
"        float3 Q = ao_pos(d, p + int2(round(float2(cos(a), sin(a)) * rpx * sqrt(t))), k.x);\n"
"        if (Q.z > 1000.0f) continue;\n"
"        float3 V = Q - P;\n"
"        float d2 = dot(V, V);\n"
"        if (d2 < 1e-6f || d2 > R * R) continue;\n"
"        occ += max(dot(N, V) * rsqrt(d2) - 0.1f, 0.0f) * (1.0f - d2 / (R * R));\n"
"    }\n"
"    return float4(saturate(1.0f - k.z * occ / 12.0f * 2.0f), P.z, 0, 1);\n"
"}\n"
"fragment float4 ao_apply(VO in [[stage_in]], texture2d<float, access::read> raw [[texture(0)]],\n"
"                         texture2d<float, access::read> d [[texture(1)]]) {\n"
"    int2 p = int2(in.pos.xy), h = p / 2;\n"
"    int2 hl = int2(raw.get_width(), raw.get_height()) - 1;\n"
"    float z = d.read(uint2(p)).r, s = 0, n = 0;\n"
"    if (z > 1000.0f) return float4(1);\n"
"    for (int y = -1; y <= 1; y++) for (int x = -1; x <= 1; x++) {\n"
"        float2 v = raw.read(uint2(clamp(h + int2(x, y), int2(0), hl))).rg;\n"     /* occlusion, its distance */
"        float wt = v.y > 1000.0f ? 0.0f : 1.0f / (1.0f + 64.0f * abs(v.y - z));\n"
"        s += v.x * wt, n += wt;\n"
"    }\n"
"    float a = n > 0 ? s / n : 1.0f;\n"
"    return float4(a, a, a, 1);\n"
"}\n"
"fragment float4 sc_q(VO in [[stage_in]], texture2d<float, access::read> t [[texture(0)]], constant uint4 &bits [[buffer(1)]]) {\n"
"    float4 v = t.read(uint2(in.pos.xy));\n"
"    return float4(float3(float(widen(v.r, bits.r)), float(widen(v.g, bits.g)), float(widen(v.b, bits.b))) / 255.0f, 1);\n"
"}\n";

static id<MTLDevice> g_dev;
static id<MTLRenderPipelineState> g_pipe, g_pipe_fx, g_pipe_pre, g_pipe_down, g_pipe_up, g_pipe_sch, g_pipe_scv, g_pipe_scq;
static id<MTLRenderPipelineState> g_pipe_ao_raw, g_pipe_ao_apply;
static float g_fx[12];                               /* sharpen, contrast, saturation, vibrance, vignette, fxaa, lut; bloom */
static int g_fx_on;
static id<MTLTexture> g_grade, g_grade_identity;    /* the 3D LUT; a 2x2x2 identity when none */
static float g_grade_strength;

/* Bloom: the frame's own levels, made by the command buffer that copies the
 * frame (so ready when it is), kept per ring entry: a quarter-size texture
 * for each, the levels below shared (that queue runs one frame's work after
 * the other's). */
#define BL_LEVELS 5                                  /* 1/4, 1/8, 1/16, 1/32, 1/64 of each side */
#define BL_SLOTS 16
static float g_bloom, g_bloom_th = 0.75f;
static id<MTLTexture> g_bl_down[BL_LEVELS], g_bl_up[BL_LEVELS], g_bl_out[BL_SLOTS], g_black;
static const void *g_bl_of[BL_SLOTS];               /* the frame texture each slot's bloom is of */
static uint8_t g_bl_lut[3][256];                     /* the display table the presenter last drew with */
static int g_bl_lut_set;
static int g_bl_world;                               /* level 0 holds this frame's world (bl_pre at world time) */

static void fx_update(void) {
    g_fx[6] = g_grade ? g_grade_strength : 0;
    g_fx[7] = g_grade ? (float)g_grade.width : 2;
    g_fx_on = 0;
    for (int i = 0; i < 7; i++) g_fx_on |= g_fx[i] != 0;
    g_fx_on |= g_bloom > 0;
}
int gta2_metal_present_bloom_on(void) { return g_bloom > 0; }
void gta2_metal_present_bloom(float strength, float threshold) {
    g_bloom = strength < 0 ? 0 : strength > 2 ? 2 : strength;
    g_bloom_th = threshold < 0 ? 0 : threshold > 0.95f ? 0.95f : threshold;   /* the rescale divides by 1 - it */
    fx_update();
}

static id<MTLTexture> bl_tex(id<MTLTexture> t, int w, int h) {
    if (t && (int)t.width == w && (int)t.height == h) return t;
    [t release];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRG11B10Float
                                                                                 width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead, d.storageMode = MTLStorageModePrivate;
    return [g_dev newTextureWithDescriptor:d];
}
/* The scaler's sRGB-to-linear table (sc_h's lin), and when bl_pass binds it. */
static float g_sc_lin[256];
static int g_sc_lin_pending;
static void bl_pass(id<MTLCommandBuffer> c, id<MTLTexture> out, id<MTLRenderPipelineState> pipe,
                    id<MTLTexture> t0, id<MTLTexture> t1, const void *b0, size_t n0, const void *b1, size_t n1,
                    const void *b2, size_t n2) {
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = out;
    pd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    [e setRenderPipelineState:pipe];
    [e setFragmentTexture:t0 atIndex:0];
    if (t1) [e setFragmentTexture:t1 atIndex:1];
    if (b0) [e setFragmentBytes:b0 length:n0 atIndex:0];
    if (b1) [e setFragmentBytes:b1 length:n1 atIndex:1];
    if (b2) [e setFragmentBytes:b2 length:n2 atIndex:2];
    if (g_sc_lin_pending) [e setFragmentBytes:g_sc_lin length:sizeof g_sc_lin atIndex:3];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
}
/* The levels for a w x h frame. 0, or -1. */
static int bl_levels(int fw, int fh) {
    int w = (fw + 3) / 4, h = (fh + 3) / 4;
    for (int l = 0; l < BL_LEVELS; l++) {
        g_bl_down[l] = bl_tex(g_bl_down[l], w, h);
        if (l) g_bl_up[l] = bl_tex(g_bl_up[l], w, h);
        if (!g_bl_down[l] || (l && !g_bl_up[l])) return -1;
        w = w > 1 ? (w + 1) / 2 : 1, h = h > 1 ? (h + 1) / 2 : 1;
    }
    return 0;
}
/* Level 0, the bright parts of `frame` as shown, into cmdbuf. 0, or -1. */
static int bl_pre(id<MTLCommandBuffer> c, id<MTLTexture> t, const uint32_t bits[4]) {
    if (!g_pipe_pre || !c || !t || t.device != g_dev || !bits) return -1;
    for (int i = 0; i < 3; i++) if (bits[i] > 16) return -1;
    if (bl_levels((int)t.width, (int)t.height) != 0) return -1;
    if (!g_bl_lut_set)                                   /* before the first frame drawn: no table yet */
        for (int i = 0; i < 3; i++) for (int v = 0; v < 256; v++) g_bl_lut[i][v] = (uint8_t)v;
    @autoreleasepool {
        uint32_t b[4] = { bits[0], bits[1], bits[2], 0 };
        float th[4] = { g_bloom_th, 0.1f, 0, 0 };
        bl_pass(c, g_bl_down[0], g_pipe_pre, t, nil, g_bl_lut, sizeof g_bl_lut, b, sizeof b, th, sizeof th);
    }
    return 0;
}
int gta2_metal_present_bloom_world(void *cmdbuf, void *target, const uint32_t bits[4]) {
    g_bl_world = 0;
    if (g_bloom <= 0) return 0;
    if (bl_pre((id<MTLCommandBuffer>)cmdbuf, (id<MTLTexture>)target, bits) != 0) return -1;
    g_bl_world = 1;
    return 0;
}
int gta2_metal_present_bloom_frame(void *cmdbuf, void *frame, int slot, const uint32_t bits[4]) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)frame;
    int world = g_bl_world;
    g_bl_world = 0;                                      /* used by this frame, or by none */
    if (slot < 0 || slot >= BL_SLOTS) return -1;
    g_bl_of[slot] = NULL;
    if (g_bloom <= 0 || !world) return 0;                /* no world drawn (a menu): no bloom */
    if (!c || !t || t.device != g_dev) return -1;
    if (!g_bl_down[0] || (int)g_bl_down[0].width != ((int)t.width + 3) / 4 ||
        (int)g_bl_down[0].height != ((int)t.height + 3) / 4) return 0;   /* a world of another size */
    if (bl_levels((int)t.width, (int)t.height) != 0) return -1;
    (void)bits;
    g_bl_out[slot] = bl_tex(g_bl_out[slot], (int)g_bl_down[0].width, (int)g_bl_down[0].height);
    if (!g_bl_out[slot]) return -1;
    @autoreleasepool {
        for (int l = 1; l < BL_LEVELS; l++) {
            float sz[2] = { (float)g_bl_down[l].width, (float)g_bl_down[l].height };
            bl_pass(c, g_bl_down[l], g_pipe_down, g_bl_down[l - 1], nil, sz, sizeof sz, NULL, 0, NULL, 0);
        }
        for (int l = BL_LEVELS - 2; l >= 0; l--) {       /* up[l] = down[l] + tent(up[l + 1]); the smallest is its own */
            id<MTLTexture> lo = l == BL_LEVELS - 2 ? g_bl_down[l + 1] : g_bl_up[l + 1];
            id<MTLTexture> out = l ? g_bl_up[l] : g_bl_out[slot];
            float sz[2] = { (float)out.width, (float)out.height };
            bl_pass(c, out, g_pipe_up, lo, g_bl_down[l], sz, sizeof sz, NULL, 0, NULL, 0);
        }
    }
    g_bl_of[slot] = t;
    return 0;
}
/* The scaler: each flip's frame at the size it is shown at (the presenter
 * says which, gta2_metal_present_scale_to), made by the command buffer that
 * copies it, kept per ring entry like bloom's. */
static int g_sc_mode, g_sc_w, g_sc_h;                /* off, Lanczos, MetalFX; the shown size */
static id<MTLTexture> g_sc_out[BL_SLOTS], g_sc_mid, g_sc_q;
static const void *g_sc_of[BL_SLOTS];               /* the frame texture each slot's output is of */
static id g_fx_scaler;                               /* id<MTLFXSpatialScaler>, for g_fx_in -> g_fx_outsz */
static int g_fx_in[2], g_fx_outsz[2], g_fx_ok = -1;
static uint64_t g_sc_frames, g_sc_fx_frames, g_sc_skipped;
#define SC_MAX_RATIO 8                               /* a kernel 49 taps wide at most */

static id<MTLTexture> sc_tex(id<MTLTexture> t, MTLPixelFormat f, int w, int h, MTLTextureUsage u) {
    if (t && (int)t.width == w && (int)t.height == h && t.pixelFormat == f && (t.usage & u) == u) return t;
    [t release];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:f width:(NSUInteger)w
                                                                                height:(NSUInteger)h mipmapped:NO];
    d.usage = u, d.storageMode = MTLStorageModePrivate;
    return [g_dev newTextureWithDescriptor:d];
}
static void sc_release(void) {
    for (int s = 0; s < BL_SLOTS; s++) [g_sc_out[s] release], g_sc_out[s] = nil, g_sc_of[s] = NULL;
    [g_sc_mid release], [g_sc_q release], [g_fx_scaler release];
    g_sc_mid = g_sc_q = nil, g_fx_scaler = nil, g_fx_in[0] = g_fx_outsz[0] = 0;
}
static int fx_supported(void) {
    if (g_fx_ok < 0) g_fx_ok = g_dev && [MTLFXSpatialScalerDescriptor supportsDevice:g_dev];
    return g_fx_ok;
}
int gta2_metal_present_scaler(int mode) {
    if (mode < 0 || mode > 2) mode = 0;
    if (mode == 2 && !fx_supported()) mode = 1;
    if (mode != g_sc_mode) sc_release();
    g_sc_mode = mode;
    return mode;
}
int gta2_metal_present_scaler_on(void) { return g_sc_mode; }
void gta2_metal_present_scale_to(int w, int h) { g_sc_w = w > 0 ? w : 0, g_sc_h = h > 0 ? h : 0; }

/* MetalFX's spatial scaler for this input and output size, made once. */
static id fx_scaler(int iw, int ih, int ow, int oh) {
    if (g_fx_scaler && g_fx_in[0] == iw && g_fx_in[1] == ih && g_fx_outsz[0] == ow && g_fx_outsz[1] == oh) return g_fx_scaler;
    [g_fx_scaler release];
    g_fx_scaler = nil;
    MTLFXSpatialScalerDescriptor *d = [[MTLFXSpatialScalerDescriptor alloc] init];
    d.inputWidth = (NSUInteger)iw, d.inputHeight = (NSUInteger)ih, d.outputWidth = (NSUInteger)ow, d.outputHeight = (NSUInteger)oh;
    d.colorTextureFormat = MTLPixelFormatBGRA8Unorm, d.outputTextureFormat = MTLPixelFormatBGRA8Unorm;
    d.colorProcessingMode = MTLFXSpatialScalerColorProcessingModePerceptual;   /* display values, not linear */
    g_fx_scaler = [d newSpatialScalerWithDevice:g_dev];
    [d release];
    g_fx_in[0] = iw, g_fx_in[1] = ih, g_fx_outsz[0] = ow, g_fx_outsz[1] = oh;
    return g_fx_scaler;
}

int gta2_metal_present_scale_frame(void *cmdbuf, void *frame, int slot, const uint32_t bits[4]) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)frame;
    if (slot < 0 || slot >= BL_SLOTS) return -1;
    g_sc_of[slot] = NULL;
    int ow = g_sc_w, oh = g_sc_h;
    if (!g_sc_mode || ow <= 0 || oh <= 0) return 0;
    if (!c || !t || t.device != g_dev || !bits || !g_pipe_sch) return -1;
    int w = (int)t.width, h = (int)t.height;
    if (ow == w && oh == h) return 0;                    /* shown at its own size: nothing to do */
    if (w > ow * SC_MAX_RATIO || h > oh * SC_MAX_RATIO) { g_sc_skipped++; return 0; }
    for (int i = 0; i < 3; i++) if (bits[i] > 16) return -1;
    uint32_t b[4] = { bits[0], bits[1], bits[2], 0 };
    int fx = g_sc_mode == 2 && ow >= w && oh >= h;       /* MetalFX enlarges; shrinking stays Lanczos */
    MTLTextureUsage ou = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    id sc = nil;
    if (fx) {
        @autoreleasepool { sc = fx_scaler(w, h, ow, oh); }
        if (!sc) fx = 0;
        else ou |= [sc outputTextureUsage];
    }
    g_sc_out[slot] = sc_tex(g_sc_out[slot], MTLPixelFormatBGRA8Unorm, ow, oh, ou);
    if (!g_sc_out[slot]) return -1;
    @autoreleasepool {
        if (fx) {
            g_sc_q = sc_tex(g_sc_q, MTLPixelFormatBGRA8Unorm, w, h,
                            MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead | [sc colorTextureUsage]);
            if (!g_sc_q) return -1;
            bl_pass(c, g_sc_q, g_pipe_scq, t, nil, NULL, 0, b, sizeof b, NULL, 0);
            id<MTLFXSpatialScaler> s = (id<MTLFXSpatialScaler>)sc;
            s.colorTexture = g_sc_q, s.outputTexture = g_sc_out[slot];
            s.inputContentWidth = (NSUInteger)w, s.inputContentHeight = (NSUInteger)h;
            [s encodeToCommandBuffer:c];
            g_sc_fx_frames++;
        } else {
            g_sc_mid = sc_tex(g_sc_mid, MTLPixelFormatRGBA16Float, ow, h, MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
            if (!g_sc_mid) return -1;
            float rx = (float)w / (float)ow, ry = (float)h / (float)oh;
            float kx[4] = { rx, rx > 1 ? rx : 1, 3 * (rx > 1 ? rx : 1), (float)(w - 1) };
            float ky[4] = { ry, ry > 1 ? ry : 1, 3 * (ry > 1 ? ry : 1), (float)(h - 1) };
            g_sc_lin_pending = 1;
            bl_pass(c, g_sc_mid, g_pipe_sch, t, nil, NULL, 0, b, sizeof b, kx, sizeof kx);
            g_sc_lin_pending = 0;
            bl_pass(c, g_sc_out[slot], g_pipe_scv, g_sc_mid, nil, NULL, 0, NULL, 0, ky, sizeof ky);
        }
    }
    g_sc_of[slot] = t;
    g_sc_frames++;
    return 0;
}
void *gta2_metal_present_scaled(void *frame, int w, int h) {
    if (!frame) return NULL;
    for (int s = 0; s < BL_SLOTS; s++)
        if (g_sc_of[s] == frame && g_sc_out[s] && (int)g_sc_out[s].width == w && (int)g_sc_out[s].height == h) return g_sc_out[s];
    return NULL;
}
void gta2_metal_present_scale_report(void) {
    if (!g_sc_mode) return;
    fprintf(stderr, "[present] scaler %s: %llu frames scaled to %dx%d (%llu by MetalFX), %llu past %dx left as they were\n",
            g_sc_mode == 2 ? "metalfx" : "lanczos", (unsigned long long)g_sc_frames, g_sc_w, g_sc_h,
            (unsigned long long)g_sc_fx_frames, (unsigned long long)g_sc_skipped, SC_MAX_RATIO);
}

/* SMAA: on the world as drawn, before the HUD (gta2_world_drawn): a copy of
 * the target, anti-aliased back into it. The HUD drawn next keeps its pixels. */
static int g_smaa;
static id<MTLTexture> g_aa_copy;
static uint64_t g_smaa_frames;
int gta2_metal_present_smaa(int on) {
    if (on && (!g_dev || gta2_smaa_init(g_dev) != 0)) on = 0;
    g_smaa = on != 0;
    if (!g_smaa) [g_aa_copy release], g_aa_copy = nil, gta2_smaa_release();   /* frame-sized: let go */
    return g_smaa;
}
int gta2_metal_present_smaa_on(void) { return g_smaa; }
int gta2_metal_present_aa_world(void *cmdbuf, void *target) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)target;
    if (!g_smaa) return 0;
    if (!c || !t || t.device != g_dev || t.pixelFormat != MTLPixelFormatBGRA8Unorm ||
        !(t.usage & MTLTextureUsageRenderTarget)) return -1;
    g_aa_copy = sc_tex(g_aa_copy, MTLPixelFormatBGRA8Unorm, (int)t.width, (int)t.height, MTLTextureUsageShaderRead);
    if (!g_aa_copy) return -1;
    @autoreleasepool {
        id<MTLBlitCommandEncoder> b = [c blitCommandEncoder];
        [b copyFromTexture:t sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0, 0, 0)
                sourceSize:MTLSizeMake(t.width, t.height, 1) toTexture:g_aa_copy destinationSlice:0
          destinationLevel:0 destinationOrigin:MTLOriginMake(0, 0, 0)];
        [b endEncoding];
    }
    if (gta2_smaa_encode(c, g_aa_copy, t) != 0) return -1;
    g_smaa_frames++;
    return 0;
}
uint64_t gta2_metal_present_smaa_frames(void) { return g_smaa_frames; }

/* Ambient occlusion: on the world as drawn, before the HUD. */
static float g_ao, g_ao_radius = 0.75f;
static id<MTLTexture> g_ao_raw;
static uint64_t g_ao_frames, g_ao_unscaled;
void gta2_metal_present_ao(float strength, float radius) {
    g_ao = strength < 0 ? 0 : strength > 1 ? 1 : strength;
    g_ao_radius = radius >= 0.25f && radius <= 3 ? radius : 0.75f;
    if (!g_ao) [g_ao_raw release], g_ao_raw = nil;
}
int gta2_metal_present_ao_on(void) { return g_ao > 0; }
int gta2_metal_present_ao_world(void *cmdbuf, void *target, void *dist, float block_px) {
    id<MTLCommandBuffer> c = (id<MTLCommandBuffer>)cmdbuf;
    id<MTLTexture> t = (id<MTLTexture>)target, d = (id<MTLTexture>)dist;
    if (g_ao <= 0) return 0;
    if (!d || block_px <= 0) { g_ao_unscaled++; return 0; }   /* no distances, or no tile measured yet: none */
    if (!c || !t || t.device != g_dev || d.width != t.width || d.height != t.height || !g_pipe_ao_raw) return -1;
    g_ao_raw = sc_tex(g_ao_raw, MTLPixelFormatRG16Float, ((int)t.width + 1) / 2, ((int)t.height + 1) / 2,
                      MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead);
    if (!g_ao_raw) return -1;
    float k[4] = { block_px, g_ao_radius, g_ao, 0 };
    @autoreleasepool {
        bl_pass(c, g_ao_raw, g_pipe_ao_raw, d, nil, k, sizeof k, NULL, 0, NULL, 0);
        MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
        pd.colorAttachments[0].texture = t;
        pd.colorAttachments[0].loadAction = MTLLoadActionLoad;
        pd.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
        [e setRenderPipelineState:g_pipe_ao_apply];
        [e setFragmentTexture:g_ao_raw atIndex:0];
        [e setFragmentTexture:d atIndex:1];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
    }
    g_ao_frames++;
    return 0;
}
void gta2_metal_present_ao_report(float block_px) {
    if (g_ao > 0)
        fprintf(stderr, "[present] ambient occlusion: %llu frames, %llu without distances or scale; a block is %.1f px at distance 1\n",
                (unsigned long long)g_ao_frames, (unsigned long long)g_ao_unscaled, block_px);
}

void gta2_metal_present_picture(const float fx[6]) {
    for (int i = 0; i < 6; i++) g_fx[i] = fx ? fx[i] : 0;
    fx_update();
}
int gta2_metal_present_lut(const float *rgb, int n, float strength) {
    [g_grade release];
    g_grade = nil, g_grade_strength = 0;
    if (rgb && n >= 2 && n <= 64 && g_dev) {
        MTLTextureDescriptor *d = [[MTLTextureDescriptor alloc] init];
        d.textureType = MTLTextureType3D, d.pixelFormat = MTLPixelFormatRGBA32Float;
        d.width = d.height = d.depth = (NSUInteger)n, d.usage = MTLTextureUsageShaderRead;
        d.storageMode = MTLStorageModeShared;
        g_grade = [g_dev newTextureWithDescriptor:d];
        [d release];
        float *rgba = malloc((size_t)n * n * n * 16);
        if (!g_grade || !rgba) { free(rgba); [g_grade release]; g_grade = nil; fx_update(); return -1; }
        for (int i = 0; i < n * n * n; i++)
            rgba[4 * i] = rgb[3 * i], rgba[4 * i + 1] = rgb[3 * i + 1], rgba[4 * i + 2] = rgb[3 * i + 2], rgba[4 * i + 3] = 1;
        [g_grade replaceRegion:MTLRegionMake3D(0, 0, 0, (NSUInteger)n, (NSUInteger)n, (NSUInteger)n) mipmapLevel:0 slice:0
                     withBytes:rgba bytesPerRow:(NSUInteger)n * 16 bytesPerImage:(NSUInteger)n * n * 16];
        free(rgba);
        g_grade_strength = strength;
    }
    fx_update();
    return g_grade || !rgb ? 0 : -1;
}

int gta2_metal_present_init(void *device) {
    id<MTLDevice> dev = (id<MTLDevice>)device;
    if (!dev) return -1;
    if (g_pipe && g_dev == dev) return 0;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[present] the shader: %s\n", err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> vs = [lib newFunctionWithName:@"pv"], fs = [lib newFunctionWithName:@"pf"];
        id<MTLFunction> fsx = [lib newFunctionWithName:@"pf_fx"];
        id<MTLFunction> fpre = [lib newFunctionWithName:@"bl_pre"], fdown = [lib newFunctionWithName:@"bl_down"];
        id<MTLFunction> fup = [lib newFunctionWithName:@"bl_up"];
        id<MTLFunction> fsch = [lib newFunctionWithName:@"sc_h"], fscv = [lib newFunctionWithName:@"sc_v"];
        id<MTLFunction> fscq = [lib newFunctionWithName:@"sc_q"];
        id<MTLFunction> faor = [lib newFunctionWithName:@"ao_raw"], faoa = [lib newFunctionWithName:@"ao_apply"];
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
        d.vertexFunction = vs, d.fragmentFunction = fs;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        id<MTLRenderPipelineState> p = [dev newRenderPipelineStateWithDescriptor:d error:&err];
        d.fragmentFunction = fsx;
        id<MTLRenderPipelineState> px = p ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRG11B10Float;
        d.fragmentFunction = fpre;
        id<MTLRenderPipelineState> bp = px ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.fragmentFunction = fdown;
        id<MTLRenderPipelineState> bd = bp ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.fragmentFunction = fup;
        id<MTLRenderPipelineState> bu = bd ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
        d.fragmentFunction = fsch;
        id<MTLRenderPipelineState> sh = bu ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        d.fragmentFunction = fscv;
        id<MTLRenderPipelineState> sv = sh ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.fragmentFunction = fscq;
        id<MTLRenderPipelineState> sq = sv ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatRG16Float;
        d.fragmentFunction = faor;
        id<MTLRenderPipelineState> ar = sq ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;    /* multiplied into the world: dst * src */
        d.colorAttachments[0].blendingEnabled = YES;
        d.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorSourceColor;
        d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorZero;
        d.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOne;
        d.fragmentFunction = faoa;
        id<MTLRenderPipelineState> aa = ar ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
        [d release], [vs release], [fs release], [fsx release], [fpre release], [fdown release], [fup release], [lib release];
        [fsch release], [fscv release], [fscq release], [faor release], [faoa release];
        if (!p || !px || !bp || !bd || !bu || !sh || !sv || !sq || !ar || !aa) {
            fprintf(stderr, "[present] the pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
            [p release], [px release], [bp release], [bd release], [bu release], [sh release], [sv release];
            return -1;
        }
        [g_pipe release], [g_pipe_fx release], [g_pipe_pre release], [g_pipe_down release], [g_pipe_up release];
        [g_pipe_sch release], [g_pipe_scv release], [g_pipe_scq release];
        g_pipe = p, g_pipe_fx = px, g_pipe_pre = bp, g_pipe_down = bd, g_pipe_up = bu, g_dev = dev;
        g_pipe_sch = sh, g_pipe_scv = sv, g_pipe_scq = sq, g_fx_ok = -1;
        [g_pipe_ao_raw release], [g_pipe_ao_apply release];
        g_pipe_ao_raw = ar, g_pipe_ao_apply = aa;
        for (int i = 0; i < 256; i++) {
            double c = i / 255.0;
            g_sc_lin[i] = (float)(c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
        }
        if (!g_black) {                                  /* bound when a frame has no bloom */
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                         width:1 height:1 mipmapped:NO];
            d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
            g_black = [dev newTextureWithDescriptor:d];
            uint32_t z = 0;
            [g_black replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&z bytesPerRow:4];
        }
        if (!g_grade_identity) {                         /* bound when there is no LUT (strength 0) */
            MTLTextureDescriptor *d = [[MTLTextureDescriptor alloc] init];
            d.textureType = MTLTextureType3D, d.pixelFormat = MTLPixelFormatRGBA32Float;
            d.width = d.height = d.depth = 2, d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
            g_grade_identity = [dev newTextureWithDescriptor:d];
            [d release];
            float id8[8 * 4];
            for (int i = 0; i < 8; i++) id8[4 * i] = (float)(i & 1), id8[4 * i + 1] = (float)((i >> 1) & 1), id8[4 * i + 2] = (float)(i >> 2), id8[4 * i + 3] = 1;
            [g_grade_identity replaceRegion:MTLRegionMake3D(0, 0, 0, 2, 2, 2) mipmapLevel:0 slice:0 withBytes:id8
                                bytesPerRow:2 * 16 bytesPerImage:4 * 16];
        }
    }
    return 0;
}

int gta2_metal_present_encode(void *encoder, void *texture, int w, int h,
                              const uint32_t bits[3], const uint8_t lut[3][256]) {
    id<MTLRenderCommandEncoder> e = (id<MTLRenderCommandEncoder>)encoder;
    id<MTLTexture> t = (id<MTLTexture>)texture;
    if (!g_pipe || !e || !t || !bits || !lut || w <= 0 || h <= 0) return -1;
    if (t.device != g_dev) return -1;
    uint32_t b[4] = { bits[0], bits[1], bits[2], 0 };
    for (int i = 0; i < 3; i++) if (b[i] > 16) return -1;
    MTLViewport vp = { 0, 0, (double)w, (double)h, 0, 1 };
    MTLScissorRect sr = { 0, 0, (NSUInteger)w, (NSUInteger)h };
    [e setViewport:vp];
    [e setScissorRect:sr];
    [e setCullMode:MTLCullModeNone];
    [e setTriangleFillMode:MTLTriangleFillModeFill];
    memcpy(g_bl_lut, lut, sizeof g_bl_lut), g_bl_lut_set = 1;   /* the next frames' bloom sees what is shown */
    id<MTLTexture> glow = nil;
    const void *of = t;                                  /* a scaled frame: the bloom of the frame it is of */
    for (int s = 0; s < BL_SLOTS; s++) if (g_sc_of[s] && g_sc_out[s] == t) of = g_sc_of[s];
    for (int s = 0; g_bloom > 0 && s < BL_SLOTS; s++) if (g_bl_of[s] == of) glow = g_bl_out[s];
    g_fx[8] = glow ? g_bloom / BL_LEVELS : 0;          /* the levels are summed: their mean, times the strength */
    [e setRenderPipelineState:g_fx_on ? g_pipe_fx : g_pipe];   /* off: the exact path, untouched */
    [e setFragmentTexture:t atIndex:0];
    [e setFragmentBytes:lut length:3 * 256 atIndex:0];
    [e setFragmentBytes:b length:sizeof b atIndex:1];
    if (g_fx_on) {
        [e setFragmentBytes:g_fx length:sizeof g_fx atIndex:2];
        [e setFragmentTexture:g_grade ? g_grade : g_grade_identity atIndex:1];
        [e setFragmentTexture:glow ? glow : g_black atIndex:2];
    }
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    return 0;
}
