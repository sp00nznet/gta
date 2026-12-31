/*
 * gta2_view3d_shaders.metal.h - GTA2 in 3D: the city's shaders, as a C
 * string compiled at run time (as gta2_metal_present.m embeds its own).
 * Included by gta2_view3d.m, and for their own libraries below by the cars,
 * the effects, the people, the props, the shadows, the coronas and the sky
 * (gta2_view3d_{cars,fx,peds,props,shadow,corona,sky}.m).
 *
 * A vertex (v3d_vert_t in gta2_view3d.m): its place in blocks, its tile's
 * texel coordinates (0..1 across the tile), and info: the tile (bits 0-9),
 * a lid's light level (10-11), the face's kind (12-14, V3D_LID..V3D_BOTTOM),
 * the flat bit (15), the face's ambient occlusion marks (16-23,
 * v3d_face_t.ao: edges 0-3, corners 4-7) and, on a marked face only, the
 * face's corner the vertex is (24-25), which gives the place across the face
 * (st: (0,0) (1,0) (1,1) (0,1)). The tiles are one 64x64 texture array, a slice a
 * tile, alpha 0 where a texel is index 0 (seen through on flat faces only).
 * The tile drawn is the game's animation's frame of it (buffer 2, a word a
 * tile, gta2_view3d_tiles.h); buffer 3 gives that tile's slice + 1 in the
 * HD pack's array (texture 1), 0 for the original's.
 *
 * The uniforms (U): the view and projection, the eye (for the fog), the fog
 * (start, end, on), the sky's colour (the fog's), the lids' light levels and
 * the sides' shade by kind, misc: x, y map the 0..1 texel coordinates into
 * the tile as d3ddll does (63 texels of 64, see gta2_view3d.m), and the
 * tint: the game's own colour of its lit tiles (their vertex colour), which
 * the light level and the side's shade scale, ao: the corners' ambient
 * occlusion, x its strength (0 off) and y its radius in blocks, and the GTA
 * III sky's (gta2_view3d_sky.h): tone, the city's tone E (rgb, g3s_tone; 1
 * when classic, under h1, in the top-down check and the radar), and fog3,
 * GTA III's fog: x FogSt and y FarClp in blocks, z on (0: off, so classic,
 * the top-down check and the radar).
 *
 * The tone multiplies what receives light, after its shade: the city's lit()
 * (so the ambient occlusion's lids and the water too), the cars, the people,
 * the props (their shade, a pickup's own light too; not a traffic light's lit
 * lens), the solid sprites, the sprites blended over what is behind, and GTA
 * III's smoke. What gives light keeps it: the sprites added (destination ONE,
 * v3d_spr_fs_add), GTA III's fire and explosions, the sky, the coronas, the
 * pools, the beams and the dark shadows.
 *
 * The fog (V3D_MSL_FOG's v3d_fog, every library here): the larger of today's
 * term (fog: 20 to 40 blocks, or further by "3D distance", the floor) and GTA III's, from FogSt to FarClp,
 * which can only close it more. Its colour is u.sky: g_sky when classic, SkyBot
 * with the GTA III sky, so a building fading out meets the sky's own colour at
 * the horizon.
 *
 * The ambient occlusion is a term of its own, worked out per fragment
 * (ambient_ao, the twin of gta2_view3d_map.c's v3d_ao_factor: the fall-off
 * varies inside a face): on a marked face, a lid's shade is the tint times
 * the smaller of its light level and the term (a lid darker than the corner
 * stays as dark), a side's is its shade times the term. An unmarked face, or
 * ao.x 0, keeps its shade as it is.
 *
 * The water (v3d_water_*): the lids gta2_view3d_water.h calls water, drawn
 * with GTA III's water_old (texture 2, sampler 1, repeating) in place of
 * their tile, fixed to the world (its x, y in blocks / V3D_WATER_BLOCKS)
 * and scrolled by misc.z (v3d_water_phase), times misc.w (V3D_WATER_TONE).
 * Its vertex shader is v3d_vs's (v3d_vert: the same place, light, tint and
 * fog distance; no ambient occlusion), and its colour goes through the same lit().
 *
 * The _id fragment functions also write each pixel's face class (1 + kind *
 * 4 + light, + 32 on a flat face, 0 nothing) into a second target, for the top-down check;
 * v3d_mask_* fill the sprites' screen triangles there with 255; v3d_shade_*
 * draw the game's tile triangles with their vertex colours (the game's
 * lighting, pixel by pixel); v3d_cmp compares the game's own picture with
 * the 3D one lit by it, by class.
 *
 * What moves (v3d_spr_*): v3d_svert_t of gta2_view3d_spr.h. The image comes
 * from the atlas, clamped to its rect, times the game's shade of the sprite
 * (col); V3D_SPR_FLAT (0x100) is untextured (a car's shadow), V3D_SPR_SIDE
 * (0x200) a box's side, which looks into the image (bits 10-11) for the
 * first texel that shows, up to 32. v3d_spr_fs is
 * the solid draw (the colour key's texels cut), v3d_spr_fs_blend the
 * blended one (the game's blend state on the pipeline; its fog thins it),
 * v3d_spr_fs_add the blended one whose destination is ONE (light added: no
 * tone), v3d_spr_fs_id the top-down check's, writing class info & 0xFF (64: a
 * car's top, compared without the tiles' shade: its own is in col).
 */
#ifndef GTA2_VIEW3D_SHADERS_METAL_H
#define GTA2_VIEW3D_SHADERS_METAL_H

#include "gta2_view3d_water.h"                     /* V3D_WATER_BLOCKS, into the water's shader */

#define V3D_MSL_STR_(x) #x
#define V3D_MSL_STR(x) V3D_MSL_STR_(x)

/* The uniforms (U, v3d_uni_t in gta2_view3d.m), one definition for every library here: a float4x4 and ten float4,
 * 224 bytes (gta2_view3d.m asserts the C struct's size). */
#define V3D_MSL_U "struct U { float4x4 vp; float4 eye; float4 fog; float4 sky; float4 lid; float4 side; float4 misc; float4 tint; float4 ao;\n" \
                  "           float4 tone; float4 fog3; };\n"
/* The fog's fraction at distance d (blocks) from the eye: today's term (0 with fog.z off), or GTA III's from FogSt to
 * FarClp when fog3.z is on, whichever is larger. Needs U. */
#define V3D_MSL_FOG \
    "static float v3d_fog(float d, constant U &u) {\n" \
    "    float f = u.fog.z > 0 ? saturate((d - u.fog.x) / (u.fog.y - u.fog.x)) : 0.0f;\n" \
    "    if (u.fog3.z > 0) f = max(f, saturate((d - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3f)));\n" \
    "    return f;\n" \
    "}\n"

static const char *k_v3d_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct V { packed_float3 p; packed_float2 uv; uint info; };\n"
V3D_MSL_U
V3D_MSL_FOG
"struct VO { float4 pos [[position]]; float2 uv; float dist; uint tile [[flat]]; uint hd [[flat]]; float3 shade [[flat]]; uint id [[flat]];\n"
"            float2 st; uint ao [[flat]]; float lidl [[flat]]; };\n"
"static VO v3d_vert(V a, constant U &u, constant ushort *anim, constant ushort *hd) {\n"
"    float3 p = float3(a.p);\n"
"    uint tile = anim[a.info & 0x3FFu] & 0x3FFu, light = (a.info >> 10) & 3u, kind = (a.info >> 12) & 7u;\n"
"    VO o;\n"
"    o.pos = u.vp * float4(p, 1);\n"
"    o.uv = float2(a.uv) * u.misc.x + u.misc.y;\n"
"    o.dist = distance(p, u.eye.xyz);\n"
"    o.tile = tile, o.hd = hd[tile];\n"
"    o.shade = u.tint.rgb * (kind == 0u ? u.lid[light] : u.side[min(kind, 4u) - 1u]);\n"
"    o.id = 1u + kind * 4u + light + ((a.info >> 15) & 1u) * 32u;\n"
"    uint corner = (a.info >> 24) & 3u;\n"
"    o.st = float2(corner == 1u || corner == 2u ? 1 : 0, corner >= 2u ? 1 : 0);\n"
"    o.ao = (a.info >> 16) & 0xFFu;\n"
"    o.lidl = kind == 0u ? u.lid[light] : -1;\n"
"    return o;\n"
"}\n"
"vertex VO v3d_vs(uint vid [[vertex_id]], const device V *v [[buffer(0)]], constant U &u [[buffer(1)]],\n"
"                 constant ushort *anim [[buffer(2)]], constant ushort *hd [[buffer(3)]]) {\n"
"    return v3d_vert(v[vid], u, anim, hd);\n"
"}\n"
/* v3d_ao_factor (gta2_view3d_map.c), line for line. */
"static float ambient_ao(float2 st, uint ao, float strength, float radius) {\n"
"    if ((ao & 0xFFu) == 0u || strength == 0 || !(radius > 0)) return 1.0f;\n"
"    const float d[4] = { st.y, 1 - st.x, 1 - st.y, st.x };\n"
"    const float KX[4] = { 0, 1, 1, 0 }, KY[4] = { 0, 0, 1, 1 };\n"
"    float occ = 0;\n"
"    for (uint i = 0; i < 8u; i++) if ((ao >> i) & 1u) {\n"
"        float dist = i < 4u ? d[i] : length(float2(st.x - KX[i - 4u], st.y - KY[i - 4u]));\n"
"        float q = dist / radius; if (q > 1) q = 1;\n"
"        float w = (1 - q) * (1 - q);\n"
"        if (w > occ) occ = w;\n"
"    }\n"
"    return 1 - strength * occ;\n"
"}\n"
"static float4 lit(VO in, float4 c, constant U &u) {\n"
"    float3 shade = in.shade;\n"
"    if (in.ao != 0u && u.ao.x > 0) {\n"
"        float f = ambient_ao(in.st, in.ao, u.ao.x, u.ao.y);\n"
"        shade = in.lidl >= 0 ? u.tint.rgb * min(in.lidl, f) : in.shade * f;\n"
"    }\n"
"    float3 rgb = c.rgb * shade * u.tone.rgb;\n"
"    rgb = mix(rgb, u.sky.rgb, v3d_fog(in.dist, u));\n"
"    return float4(rgb, 1);\n"
"}\n"
"static float4 tex(VO in, texture2d_array<float> t, texture2d_array<float> h, sampler s) {\n"
"    return in.hd != 0u ? h.sample(s, in.uv, in.hd - 1u) : t.sample(s, in.uv, in.tile);\n"
"}\n"
"fragment float4 v3d_fs(VO in [[stage_in]], texture2d_array<float> t [[texture(0)]], texture2d_array<float> h [[texture(1)]],\n"
"                       sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    return lit(in, tex(in, t, h, s), u);\n"
"}\n"
"fragment float4 v3d_fs_alpha(VO in [[stage_in]], texture2d_array<float> t [[texture(0)]], texture2d_array<float> h [[texture(1)]],\n"
"                             sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 c = tex(in, t, h, s);\n"
"    if (c.a < 0.5f) discard_fragment();\n"
"    return lit(in, c, u);\n"
"}\n"
/* The water: v3d_vs's vertex with the world's x, y (blocks) in place of the tile's texel coordinates. */
"vertex VO v3d_water_vs(uint vid [[vertex_id]], const device V *v [[buffer(0)]], constant U &u [[buffer(1)]],\n"
"                       constant ushort *anim [[buffer(2)]], constant ushort *hd [[buffer(3)]]) {\n"
"    V a = v[vid];\n"
"    VO o = v3d_vert(a, u, anim, hd);\n"
"    o.uv = float2(a.p[0], a.p[1]);\n"
"    o.ao = 0u;\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_water_fs(VO in [[stage_in]], texture2d<float> w [[texture(2)]], sampler s [[sampler(1)]],\n"
"                             constant U &u [[buffer(0)]]) {\n"
"    return lit(in, w.sample(s, in.uv / " V3D_MSL_STR(V3D_WATER_BLOCKS) " + u.misc.z) * u.misc.w, u);\n"
"}\n"
"struct FO { float4 c [[color(0)]]; uint id [[color(1)]]; };\n"
"fragment FO v3d_fs_id(VO in [[stage_in]], texture2d_array<float> t [[texture(0)]], texture2d_array<float> h [[texture(1)]],\n"
"                      sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    FO o; o.c = lit(in, tex(in, t, h, s), u); o.id = in.id; return o;\n"
"}\n"
"fragment FO v3d_fs_id_alpha(VO in [[stage_in]], texture2d_array<float> t [[texture(0)]], texture2d_array<float> h [[texture(1)]],\n"
"                            sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 c = tex(in, t, h, s);\n"
"    if (c.a < 0.5f) discard_fragment();\n"
"    FO o; o.c = lit(in, c, u); o.id = in.id; return o;\n"
"}\n"
/* The sprites' triangles, in the game's screen pixels, masked out of the check. */
"struct MO { float4 pos [[position]]; };\n"
"vertex MO v3d_mask_vs(uint vid [[vertex_id]], const device packed_float2 *v [[buffer(0)]], constant float2 &size [[buffer(1)]]) {\n"
"    float2 p = float2(v[vid]);\n"
"    MO o; o.pos = float4(p.x / size.x * 2 - 1, 1 - p.y / size.y * 2, 0, 1); return o;\n"
"}\n"
"fragment FO v3d_mask_fs(MO in [[stage_in]]) { FO o; o.c = float4(0); o.id = 255u; return o; }\n"
/* The game's own lighting of its tiles: their triangles with their vertex
 * colours, in the order drawn (the last one at a pixel is the one shown). */
"struct SV { packed_float2 p; packed_float3 c; };\n"
"struct SO { float4 pos [[position]]; float3 c; };\n"
"vertex SO v3d_shade_vs(uint vid [[vertex_id]], const device SV *v [[buffer(0)]], constant float2 &size [[buffer(1)]]) {\n"
"    SV a = v[vid]; float2 p = float2(a.p);\n"
"    SO o; o.pos = float4(p.x / size.x * 2 - 1, 1 - p.y / size.y * 2, 0, 1); o.c = float3(a.c); return o;\n"
"}\n"
"fragment float4 v3d_shade_fs(SO in [[stage_in]]) { return float4(in.c, 1); }\n"
/* What moves. */
"struct SPV { packed_float3 p; packed_float2 uv; packed_float4 rect; packed_float4 col; uint info; };\n"
"struct SPO { float4 pos [[position]]; float2 uv; float4 rect [[flat]]; float4 col; float dist; uint info [[flat]]; };\n"
"vertex SPO v3d_spr_vs(uint vid [[vertex_id]], const device SPV *v [[buffer(0)]], constant U &u [[buffer(1)]]) {\n"
"    SPV a = v[vid]; float3 p = float3(a.p);\n"
"    SPO o; o.pos = u.vp * float4(p, 1); o.uv = float2(a.uv); o.rect = float4(a.rect); o.col = float4(a.col);\n"
"    o.dist = distance(p, u.eye.xyz); o.info = a.info; return o;\n"
"}\n"
"static float4 spr_tex(SPO in, texture2d<float> t, sampler s) {\n"
"    if ((in.info & 0x100u) != 0u) return float4(1);\n"
"    float4 x = t.sample(s, clamp(in.uv, in.rect.xy, in.rect.zw));\n"
"    if ((in.info & 0x200u) == 0u || x.a >= 0.5f) return x;\n"
"    uint d = (in.info >> 10) & 3u;\n"
"    float2 step = float2(d == 0u ? 1.0f : d == 1u ? -1.0f : 0.0f, d == 2u ? 1.0f : d == 3u ? -1.0f : 0.0f) /\n"
"                  float2(t.get_width(), t.get_height());\n"
"    float2 uv = in.uv;\n"
"    for (int i = 0; i < 32; i++) {\n"
"        uv += step;\n"
"        if (any(uv < in.rect.xy) || any(uv > in.rect.zw)) break;\n"
"        x = t.sample(s, uv);\n"
"        if (x.a >= 0.5f) return x;\n"
"    }\n"
"    return x;\n"
"}\n"
"static float spr_fog(SPO in, constant U &u) { return v3d_fog(in.dist, u); }\n"
"fragment float4 v3d_spr_fs(SPO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = spr_tex(in, t, s);\n"
"    if (x.a < 0.5f) discard_fragment();\n"
"    return float4(mix(x.rgb * in.col.rgb * u.tone.rgb, u.sky.rgb, spr_fog(in, u)), 1);\n"
"}\n"
"fragment float4 v3d_spr_fs_blend(SPO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = spr_tex(in, t, s);\n"
"    if (x.a < 0.5f / 255.0f) discard_fragment();\n"
"    float4 c = x * in.col; c.rgb *= u.tone.rgb; c.a *= 1 - spr_fog(in, u); return c;\n"
"}\n"
"fragment float4 v3d_spr_fs_add(SPO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = spr_tex(in, t, s);\n"
"    if (x.a < 0.5f / 255.0f) discard_fragment();\n"
"    float4 c = x * in.col; c.a *= 1 - spr_fog(in, u); return c;\n"
"}\n"
"fragment FO v3d_spr_fs_id(SPO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = spr_tex(in, t, s);\n"
"    if (x.a < 0.5f) discard_fragment();\n"
"    FO o; o.c = float4(x.rgb * in.col.rgb, 1); o.id = in.info & 0xFFu; return o;\n"
"}\n"
/* c[0]: pixels masked; c[1]: pixels where the game drew no tile; then per
 * class k (0..20, 21 a car's top), 5 words: pixels, pixels differing by more than 24/255 in
 * a channel, and sums (0..255 a pixel) of the game's shade's luminance, of
 * the game's picture's and of the 3D one's (unlit, times the game's shade). */
"kernel void v3d_cmp(texture2d<float, access::read> a [[texture(0)]], texture2d<float, access::read> b [[texture(1)]],\n"
"                    texture2d<uint, access::read> id [[texture(2)]], texture2d<float, access::read> sh [[texture(3)]],\n"
"                    texture2d<float, access::read> shb [[texture(4)]],\n"
"                    device atomic_uint *c [[buffer(0)]], uint2 g [[thread_position_in_grid]]) {\n"
"    if (g.x >= a.get_width() || g.y >= a.get_height()) return;\n"
"    uint k = id.read(g).r;\n"
"    if (k == 255u) { atomic_fetch_add_explicit(&c[0], 1u, memory_order_relaxed); return; }\n"
"    float4 s = sh.read(g), sb = shb.read(g);\n"
"    if (k == 64u) s = float4(1);\n"
"    else if (sb.a >= 0.5f && ((k & 32u) != 0u || s.a < 0.5f)) s = sb;\n"
"    if (s.a < 0.5f) { atomic_fetch_add_explicit(&c[1], 1u, memory_order_relaxed); return; }\n"
"    k = k == 64u ? 21u : min(k & 31u, 20u);\n"
"    float3 x = a.read(g).rgb, y = saturate(b.read(g).rgb * s.rgb);\n"
"    bool d = any(abs(x - y) * 255.0f > 24.5f);\n"
"    const float3 w = float3(0.299f, 0.587f, 0.114f);\n"
"    device atomic_uint *q = c + 2 + k * 5;\n"
"    atomic_fetch_add_explicit(&q[0], 1u, memory_order_relaxed);\n"
"    if (d) atomic_fetch_add_explicit(&q[1], 1u, memory_order_relaxed);\n"
"    atomic_fetch_add_explicit(&q[2], uint(dot(s.rgb, w) * 255.0f + 0.5f), memory_order_relaxed);\n"
"    atomic_fetch_add_explicit(&q[3], uint(dot(x, w) * 255.0f + 0.5f), memory_order_relaxed);\n"
"    atomic_fetch_add_explicit(&q[4], uint(dot(y, w) * 255.0f + 0.5f), memory_order_relaxed);\n"
"}\n";

/* GTA III's cars (gta2_view3d_cars.m), a library of their own. A vertex is
 * the cache's (gta2_cars3d.h's g3c_vertex_t: place, normal, uv, prelight,
 * 36 bytes), already in its model's space. U is the city's (buffer 1 of the
 * vertex, 0 of the fragment stage); CD the draw's (buffer 2, 1): the model
 * to world matrix, the material's colour (the paint put in), the game's light
 * of the car (rgb) and its alpha, the sun's direction, light: x ambient, y
 * the sun, z textured, w the env map's strength; cam: the camera's right and
 * up (the env map's axes, as GTA III's MatFX env map follows the view);
 * misc.x 1: the fade's alpha cuts by an ordered dither (the solid pass);
 * misc.y the texture's factor, misc.z the prelight's, misc.w an untextured
 * material's (all 1, less on a burnt car: gta2_view3d_cars.m's CHAR_*).
 * Lit as RenderWare lights a vehicle: prelight + ambient + the sun on the
 * normal, times the material and its texture, plus the env map, then the
 * game's light of the car and the city's tone, then the city's fog. */
static const char *k_v3d_cars_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct CV { packed_float3 p; packed_float3 n; packed_float2 uv; uchar4 pre; };\n"
"struct CD { float4x4 m; float4 col; float4 shade; float4 sun; float4 light; float4 camx; float4 camy; float4 misc; };\n"
"struct CO { float4 pos [[position]]; float2 uv; float3 n; float3 pre; float3 vd; float dist; };\n"
"vertex CO v3d_car_vs(uint vid [[vertex_id]], const device CV *v [[buffer(0)]], constant U &u [[buffer(1)]],\n"
"                     constant CD &d [[buffer(2)]]) {\n"
"    CV a = v[vid];\n"
"    float4 w = d.m * float4(float3(a.p), 1);\n"
"    CO o; o.pos = u.vp * w; o.uv = float2(a.uv);\n"
"    o.n = (d.m * float4(float3(a.n), 0)).xyz;\n"
"    o.pre = float3(a.pre.rgb) / 255.0f;\n"
"    o.vd = w.xyz - u.eye.xyz; o.dist = length(o.vd);\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_car_fs(CO in [[stage_in]], texture2d<float> t [[texture(0)]], texture2d<float> env [[texture(1)]],\n"
"                           sampler s [[sampler(0)]], constant U &u [[buffer(0)]], constant CD &d [[buffer(1)]]) {\n"
"    float4 c = d.col;\n"
"    if (d.light.z > 0) { float4 x = t.sample(s, in.uv); x.rgb *= d.misc.y; c *= x; }\n"
"    else c.rgb *= d.misc.w;\n"
"    float3 n = normalize(in.n);\n"
"    if (dot(n, in.vd) > 0) n = -n;\n"
"    float3 lit = in.pre * d.misc.z + d.light.x + d.light.y * max(dot(n, d.sun.xyz), 0.0f);\n"
"    float3 rgb = c.rgb * lit;\n"
"    if (d.light.w > 0) {\n"
"        float2 e = float2(dot(n, d.camx.xyz), -dot(n, d.camy.xyz)) * 0.5f + 0.5f;\n"
"        rgb += env.sample(s, e).rgb * d.light.w;\n"
"    }\n"
"    rgb *= d.shade.rgb * u.tone.rgb;\n"
"    float a = c.a * d.shade.a;\n"
"    if (d.misc.x > 0) {\n"
"        const float bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };\n"
"        uint2 q = uint2(in.pos.xy) & 3u;\n"
"        if (d.shade.a * 16.0f <= bayer[q.y * 4u + q.x] + 0.5f) discard_fragment();\n"
"        a = 1;\n"
"    }\n"
"    rgb = mix(rgb, u.sky.rgb, v3d_fog(in.dist, u));\n"
"    return float4(rgb, a);\n"
"}\n";

/* GTA III's street props (gta2_view3d_props.m), a library of their own,
 * drawn instanced. A vertex is the props cache's (gta2_props3d.h's
 * g3o_vertex_t: place, uv, prelight, 24 bytes) in its model's space; an
 * instance (buffer 2) is the model-to-world 3x4 as three float4 rows and
 * misc.x the light level (0..3) of the ground's lid at its foot; buffer 3
 * lists the instances drawn (instance_id indexes it). U is the city's (buffer
 * 1 of the vertex, 0 of the fragment stage); PD the material's (buffer 1 of
 * the fragment stage): its colour, light.x the ambient (the cars' factor),
 * light.y textured (under 0: emissive, its colour as it is, unlit and
 * untextured: a traffic light's lit lens), light.z blended (a see-through material: its alpha kept,
 * else 1), light.w the fade (1 none; under 1 a loose object fading at the
 * view's edge, cut by the cars' ordered dither). Lit as the cars are but with no sun (the models have no normals):
 * prelight + ambient, times the material and its texture, times the scene's
 * tint, the lid's light level at the foot and the city's tone, then the
 * city's fog. A pickup (misc.y over 0, G3O_PICKUP_LIGHT) has that light in
 * place of the prelight and the tint and lid, still times the tone. */
static const char *k_v3d_props_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct OV { packed_float3 p; packed_float2 uv; uchar4 pre; };\n"
"struct OI { float4 r0, r1, r2, misc; };\n"
"struct OD { float4 col; float4 light; };\n"
"struct OO { float4 pos [[position]]; float2 uv; float3 pre; float3 shade; float dist; };\n"
"vertex OO v3d_prop_vs(uint vid [[vertex_id]], uint iid [[instance_id]], const device OV *v [[buffer(0)]],\n"
"                      constant U &u [[buffer(1)]], const device OI *inst [[buffer(2)]], constant uint *vis [[buffer(3)]]) {\n"
"    OV a = v[vid];\n"
"    OI m = inst[vis[iid]];\n"
"    float4 p = float4(float3(a.p), 1);\n"
"    float3 w = float3(dot(m.r0, p), dot(m.r1, p), dot(m.r2, p));\n"
"    OO o; o.pos = u.vp * float4(w, 1); o.uv = float2(a.uv);\n"
"    o.pre = float3(a.pre.rgb) / 255.0f;\n"
"    o.shade = u.tint.rgb * u.lid[min(uint(m.misc.x), 3u)] * u.tone.rgb;\n"
"    if (m.misc.y > 0) { o.pre = float3(m.misc.y); o.shade = u.tone.rgb; }   /* a pickup's own light (G3O_PICKUP_LIGHT) */\n"
"    o.dist = distance(w, u.eye.xyz);\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_prop_fs(OO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]],\n"
"                            constant U &u [[buffer(0)]], constant OD &d [[buffer(1)]]) {\n"
"    float4 c = d.col;\n"
"    if (d.light.y > 0) c *= t.sample(s, in.uv);\n"
"    if (d.light.z > 0) { if (c.a < 0.5f / 255.0f) discard_fragment(); }\n"
"    else c.a = 1;\n"
"    if (d.light.w < 1) {\n"
"        const float bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };\n"
"        uint2 q = uint2(in.pos.xy) & 3u;\n"
"        if (d.light.w * 16.0f <= bayer[q.y * 4u + q.x] + 0.5f) discard_fragment();\n"
"    }\n"
"    float3 rgb = d.light.y < 0 ? c.rgb : c.rgb * (in.pre + d.light.x) * in.shade;\n"
"    rgb = mix(rgb, u.sky.rgb, v3d_fog(in.dist, u));\n"
"    return float4(rgb, c.a);\n"
"}\n";

/* GTA III's particles (gta2_view3d_fx.m), a library of their own: a quad's
 * vertices already in the world (blocks), facing the camera; the texture is
 * the cache's (particle.txd's smoke, flame and explosion images), times the
 * vertex colour (rgb, and alpha the particle's fade). U is the city's
 * (buffer 1 of the vertex, 0 of the fragment stage). The pipeline's blend
 * says how it adds: fire and explosions SRCALPHA, ONE (light added, as GTA
 * III draws them: v3d_fx_fs); smoke SRCALPHA, INVSRCALPHA, which receives
 * light and so takes the city's tone (v3d_fx_smoke_fs). The city's fog thins
 * both. */
static const char *k_v3d_fx_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct FV { packed_float3 p; packed_float2 uv; packed_float4 col; };\n"
"struct FO { float4 pos [[position]]; float2 uv; float4 col; float dist; };\n"
"vertex FO v3d_fx_vs(uint vid [[vertex_id]], const device FV *v [[buffer(0)]], constant U &u [[buffer(1)]]) {\n"
"    FV a = v[vid]; float3 p = float3(a.p);\n"
"    FO o; o.pos = u.vp * float4(p, 1); o.uv = float2(a.uv); o.col = float4(a.col); o.dist = distance(p, u.eye.xyz);\n"
"    return o;\n"
"}\n"
"static float4 fx_col(FO in, texture2d<float> t, sampler s, constant U &u) {\n"
"    float4 c = t.sample(s, in.uv) * in.col;\n"
"    c.a *= 1 - v3d_fog(in.dist, u);\n"
"    return c;\n"
"}\n"
"fragment float4 v3d_fx_fs(FO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 c = fx_col(in, t, s, u);\n"
"    if (c.a < 0.5f / 255.0f) discard_fragment();\n"
"    return c;\n"
"}\n"
"fragment float4 v3d_fx_smoke_fs(FO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 c = fx_col(in, t, s, u);\n"
"    if (c.a < 0.5f / 255.0f) discard_fragment();\n"
"    c.rgb *= u.tone.rgb;\n"
"    return c;\n"
"}\n";


/* GTA III's people (gta2_view3d_peds.m), a library of their own, next to the
 * cars'. A vertex is the peds cache's (gta2_peds3d.h's g3p_vertex_t, 44
 * bytes: place, normal, uv, prelight, 4 weights summing 255 and 4 matrix
 * indices); the body's in the skeleton's space, a rigid part's (head, hands)
 * in its own, its indices rewritten when the buffer is made to its own
 * matrix (16 + its number among the rigid parts) with all the weight. The
 * palette (buffer 3, a 3x4 a matrix as three float4 rows) is the ped's, made
 * on the CPU each frame: matrix i < 16 is the model-to-world times bone i's
 * world times its inverse bind (the skin), 16 + r the model-to-world times
 * the rigid part's bone world times its part-to-bone (never through the
 * inverse bind). U is the city's (buffer 1 of the vertex, 0 of the fragment
 * stage); PD the draw's (buffer 1 of the fragment stage): the material's colour, the game's
 * light of the ped (rgb) and its fade (a), the sun's direction (the cars'),
 * light: x ambient, y the sun, z textured. Lit as the cars are: prelight +
 * ambient + the sun on the normal, times the material and its texture (its
 * see-through texels cut), then the game's light of the ped and the city's
 * tone, then the city's fog; a fading ped cut by the cars' ordered dither. */
static const char *k_v3d_peds_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct PV { packed_float3 p; packed_float3 n; packed_float2 uv; uchar4 pre; uchar4 w; uchar4 b; };\n"
"struct PM { float4 r0, r1, r2; };\n"
"struct PD { float4 col; float4 shade; float4 sun; float4 light; };\n"
"struct PO { float4 pos [[position]]; float2 uv; float3 n; float3 pre; float dist; };\n"
"vertex PO v3d_ped_vs(uint vid [[vertex_id]], const device PV *v [[buffer(0)]], constant U &u [[buffer(1)]],\n"
"                     constant PM *pal [[buffer(3)]]) {\n"
"    PV a = v[vid];\n"
"    float4 p = float4(float3(a.p), 1), q = float4(float3(a.n), 0);\n"
"    float3 w = float3(0), n = float3(0);\n"
"    for (int k = 0; k < 4; k++) {\n"
"        float f = float(a.w[k]) / 255.0f;\n"
"        if (f <= 0) continue;\n"
"        PM m = pal[a.b[k]];\n"
"        w += f * float3(dot(m.r0, p), dot(m.r1, p), dot(m.r2, p));\n"
"        n += f * float3(dot(m.r0, q), dot(m.r1, q), dot(m.r2, q));\n"
"    }\n"
"    PO o; o.pos = u.vp * float4(w, 1); o.uv = float2(a.uv); o.n = n;\n"
"    o.pre = float3(a.pre.rgb) / 255.0f; o.dist = distance(w, u.eye.xyz);\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_ped_fs(PO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]],\n"
"                           constant U &u [[buffer(0)]], constant PD &d [[buffer(1)]]) {\n"
"    float4 c = d.col;\n"
"    if (d.light.z > 0) c *= t.sample(s, in.uv);\n"
"    if (c.a < 0.5f) discard_fragment();\n"
"    float3 n = normalize(in.n);\n"
"    float3 rgb = c.rgb * (in.pre + d.light.x + d.light.y * max(dot(n, d.sun.xyz), 0.0f)) * d.shade.rgb * u.tone.rgb;\n"
"    if (d.shade.a < 0.999f) {\n"
"        const float bayer[16] = { 0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5 };\n"
"        uint2 g = uint2(in.pos.xy) & 3u;\n"
"        if (d.shade.a * 16.0f <= bayer[g.y * 4u + g.x] + 0.5f) discard_fragment();\n"
"    }\n"
"    rgb = mix(rgb, u.sky.rgb, v3d_fog(in.dist, u));\n"
"    return float4(rgb, 1);\n"
"}\n";

/* GTA III's blob shadows (gta2_view3d_shadow.m), a library of their own: a
 * vertex is v3d_shadow_vtx_t (gta2_view3d_shadow.h: place on the ground in
 * blocks, uv, alpha). U is the city's (buffer 1 of the vertex, 0 of the
 * fragment stage). The colour is black; its alpha the texture's (shad_car or
 * shad_ped) times the vertex's (the strength, GTA III's 150/255 or the hour's
 * Shdw / 255, times the fade), thinned by the city's fog; no tone. The
 * pipeline blends SRCALPHA, INVSRCALPHA. */
static const char *k_v3d_shadow_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct SHV { packed_float3 p; packed_float2 uv; float a; };\n"
"struct SHO { float4 pos [[position]]; float2 uv; float a; float dist; };\n"
"vertex SHO v3d_shad_vs(uint vid [[vertex_id]], constant SHV *v [[buffer(0)]], constant U &u [[buffer(1)]]) {\n"
"    SHV a = v[vid]; float3 p = float3(a.p);\n"
"    SHO o; o.pos = u.vp * float4(p, 1); o.uv = float2(a.uv); o.a = a.a; o.dist = distance(p, u.eye.xyz); return o;\n"
"}\n"
"fragment float4 v3d_shad_fs(SHO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float fog = v3d_fog(in.dist, u);\n"
"    return float4(0, 0, 0, t.sample(s, in.uv).a * in.a * (1 - fog));\n"
"}\n";

/* The glows (gta2_view3d_shadow.m's second pipeline, gta2_view3d_night.m's light pools and headlight beams): the
 * shadows' cut rectangles on the ground, lit. A vertex is v3d_glow_vtx_t (36 bytes: place in blocks, uv, colour and
 * alpha). U is the city's (buffer 1 of the vertex, 0 of the fragment stage). The colour is rgb x alpha x the texture's
 * alpha x its luminance (0.299, 0.587, 0.114), thinned by GTA III's fog (v3d_fog, K7); no tone (light added). For a
 * texture without alpha (GTA III's shad_exp and headlight: alpha 1) that is its luminance; for a white one with alpha,
 * its alpha. The pipeline blends ONE, ONE. */
static const char *k_v3d_glow_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct GLV { packed_float3 p; packed_float2 uv; packed_float4 rgba; };\n"
"struct GLO { float4 pos [[position]]; float2 uv; float4 c; float dist; };\n"
"vertex GLO v3d_glow_vs(uint vid [[vertex_id]], constant GLV *v [[buffer(0)]], constant U &u [[buffer(1)]]) {\n"
"    GLV a = v[vid]; float3 p = float3(a.p);\n"
"    GLO o; o.pos = u.vp * float4(p, 1); o.uv = float2(a.uv); o.c = float4(a.rgba); o.dist = distance(p, u.eye.xyz); return o;\n"
"}\n"
"fragment float4 v3d_glow_fs(GLO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = t.sample(s, in.uv);\n"
"    float k = x.a * dot(x.rgb, float3(0.299, 0.587, 0.114)) * in.c.a * (1 - v3d_fog(in.dist, u));\n"
"    return float4(in.c.rgb * k, 1);\n"
"}\n"
"fragment float4 v3d_skid_fs(GLO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]], constant U &u [[buffer(0)]]) {\n"
"    float4 x = t.sample(s, in.uv);\n"
"    return float4(in.c.rgb, x.a * in.c.a * (1 - v3d_fog(in.dist, u)));\n"
"}\n";

/* The coronas (gta2_view3d_corona.m): an instance (v3d_corona_t, 32 bytes) a camera-facing quad of 4
 * strip vertices, its half side the corona's size, moved toward the eye by that size (so the lamp's
 * housing does not cut it). Buffer 0 the instances, 1 U, 2 the camera's right and up. The colour is
 * rgb * intensity * the texture's, times one minus the city's fog at the corona's place; the pipeline
 * blends ONE, ONE. */
static const char *k_v3d_corona_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct CI { packed_float3 pos; float size; packed_float3 rgb; float intensity; };\n"
"struct CO { float4 pos [[position]]; float2 uv; float3 col; float fog; };\n"
"vertex CO v3d_corona_vs(uint vid [[vertex_id]], uint iid [[instance_id]], const device CI *ci [[buffer(0)]],\n"
"                        constant U &u [[buffer(1)]], constant float4 *cam [[buffer(2)]]) {\n"
"    CI c = ci[iid];\n"
"    float2 k = float2((vid & 1u) ? 1.0 : -1.0, (vid & 2u) ? 1.0 : -1.0);\n"
"    float3 p = float3(c.pos);\n"
"    float3 toeye = u.eye.xyz - p;\n"
"    float d = length(toeye);\n"
"    float3 q = p + (d > 1e-4 ? toeye / d : float3(0)) * c.size + (cam[0].xyz * k.x + cam[1].xyz * k.y) * c.size;\n"
"    CO o; o.pos = u.vp * float4(q, 1); o.uv = float2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5); o.col = float3(c.rgb) * c.intensity;\n"
"    o.fog = v3d_fog(d, u);\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_corona_fs(CO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
"    return float4(in.col * t.sample(s, in.uv).rgb * (1 - in.fog), 1);\n"
"}\n";

/* GTA III's sky (gta2_view3d_sky.m), a library of its own: one triangle over the whole screen, drawn first in the
 * city's pass, depth compared always and not written. Its varying y is the pixel's NDC y. The colour is re3's band
 * (CClouds::RenderBackground): SkyBot at the horizon to SkyTop half a screen above it (SKY.band.y, V3D_SKY_BAND), plain
 * SkyTop above the band, SkyBot below the horizon: mix(bot, top, saturate((y - horizon) / band)), the twin of
 * gta2_sky.c's v3d_sky_grad. SKY (fragment buffer 0): bot and top 0..1, band.x the horizon's NDC y. */
static const char *k_v3d_sky_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct SKY { float4 bot; float4 top; float4 band; };\n"
"struct SKO { float4 pos [[position]]; float y; };\n"
"vertex SKO v3d_sky_vs(uint vid [[vertex_id]]) {\n"
"    float2 p = float2(vid == 1u ? 3.0f : -1.0f, vid == 2u ? 3.0f : -1.0f);\n"
"    SKO o; o.pos = float4(p, 1, 1); o.y = p.y; return o;\n"
"}\n"
"fragment float4 v3d_sky_fs(SKO in [[stage_in]], constant SKY &k [[buffer(0)]]) {\n"
"    return float4(mix(k.bot.rgb, k.top.rgb, saturate((in.y - k.band.x) / k.band.y)), 1);\n"
"}\n";

/* The sun, moon, clouds and stars (gta2_view3d_sky.m), a library of its own, drawn after the gradient: camera-facing quads
 * of 4 strip vertices, instanced. An instance (SKI, 64 bytes): the centre (world, w unused), the colour of its bottom
 * edge, of its top edge, and the half sides (x right, y up). Vertex buffer 0 the instances, 1 the camera's right and up
 * (two float4), 2 the view-projection (float4x4). The pass does not test or write depth. Fragments: v3d_skyobj_add_fs
 * gives colour x the texture's rgb (the sun, moon, stars and low clouds, blended ONE, ONE); v3d_skyobj_alpha_fs gives
 * colour x rgb with the texture's alpha x the colour's alpha (a texture with alpha, blended SRCALPHA, ONE_MINUS_SRCALPHA).
 * Which one a texture takes is g3s_sky_blend's (gta2_sky.h), as GTA III blends it. */
static const char *k_v3d_skyobj_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct SKI { float4 pos; float4 cb; float4 ct; float4 sz; };\n"
"struct SKP { float4 pos [[position]]; float2 uv; float4 col; };\n"
"vertex SKP v3d_skyobj_vs(uint vid [[vertex_id]], uint iid [[instance_id]], const device SKI *ins [[buffer(0)]],\n"
"                         constant float4 *cam [[buffer(1)]], constant float4x4 &vp [[buffer(2)]]) {\n"
"    SKI s = ins[iid];\n"
"    float2 k = float2((vid & 1u) ? 1.0 : -1.0, (vid & 2u) ? 1.0 : -1.0);\n"
"    float3 q = s.pos.xyz + cam[0].xyz * (k.x * s.sz.x) + cam[1].xyz * (k.y * s.sz.y);\n"
"    SKP o; o.pos = vp * float4(q, 1); o.uv = float2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5);\n"
"    o.col = k.y > 0 ? s.ct : s.cb;\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_skyobj_add_fs(SKP in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
"    return float4(in.col.rgb * t.sample(s, in.uv).rgb, 1);\n"
"}\n"
"fragment float4 v3d_skyobj_alpha_fs(SKP in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]]) {\n"
"    float4 x = t.sample(s, in.uv);\n"
"    return float4(in.col.rgb * x.rgb, x.a * in.col.a);\n"
"}\n";


/* GTA III's rain (gta2_view3d_rain.m), a library of its own: an instance (RI, 48 bytes: the centre, then the half sides
 * along the quad's x and y, all in blocks) a quad of 4 strip vertices, already turned (the drops and splashes stand
 * upright, facing the camera's right). Vertex buffer 0 the instances, 1 U; fragment buffer 0 U, 1 the particle's colour.
 * The colour is col x the texture's rgb x its alpha (white with alpha or black without, both read right) x the city's
 * tone (rain receives light, as the smoke does), times one minus the city's fog at the vertex; the pipeline blends
 * ONE, ONE, depth tested and not written. */
static const char *k_v3d_rain_src __attribute__((unused)) =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
V3D_MSL_U
V3D_MSL_FOG
"struct RI { float4 c; float4 ax; float4 ay; };\n"
"struct RO { float4 pos [[position]]; float2 uv; float fog; };\n"
"vertex RO v3d_rain_vs(uint vid [[vertex_id]], uint iid [[instance_id]], const device RI *ri [[buffer(0)]],\n"
"                      constant U &u [[buffer(1)]]) {\n"
"    RI r = ri[iid];\n"
"    float2 k = float2((vid & 1u) ? 1.0 : -1.0, (vid & 2u) ? 1.0 : -1.0);\n"
"    float3 q = r.c.xyz + r.ax.xyz * k.x + r.ay.xyz * k.y;\n"
"    RO o; o.pos = u.vp * float4(q, 1); o.uv = float2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5);\n"
"    o.fog = v3d_fog(distance(q, u.eye.xyz), u);\n"
"    return o;\n"
"}\n"
"fragment float4 v3d_rain_fs(RO in [[stage_in]], texture2d<float> t [[texture(0)]], sampler s [[sampler(0)]],\n"
"                            constant U &u [[buffer(0)]], constant float4 &col [[buffer(1)]]) {\n"
"    float4 x = t.sample(s, in.uv);\n"
"    return float4(col.rgb * x.rgb * x.a * u.tone.rgb * (1 - in.fog), 1);\n"
"}\n";

#endif
