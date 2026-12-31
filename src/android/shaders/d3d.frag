#version 450
// GTA2 on Android (docs/android.md), stage 2: d3d_metal.m's fragment functions "fs" and, with
// -DDIST=1, "fs_d" (the distance target of the ambient occlusion besides). shade() is d3d_raster.c's
// shade() as d3d_metal.m has it - the colour and alpha operations, colour key, alpha test, specular
// and fog, and the GTA2 build's per-pixel lights, soft shadows and anisotropic taps - with the texture
// read texel by texel (texelFetch: the sampler's filtering is never used), so the renderers draw alike.
layout(location = 0) in vec4 v_dif;
layout(location = 1) in vec4 v_spec;
layout(location = 2) in vec2 v_uv;
layout(location = 3) in vec4 v_wp;
layout(location = 4) in vec4 v_base;
layout(location = 5) flat in uvec2 v_mask;
layout(location = 6) noperspective in float v_rh;
// What a draw is shaded with: rstate_t's per-pixel part (d3d_vulkan.c's gu_t).
// a: tex, colorkey, bilinear, wrap_u; b: wrap_v, colorop, colorarg1, colorarg2;
// c: alphaop, alphaarg1, alphaarg2, alphatest; d: alphafunc, specular, fog, 0; fogc.w: alpharef
layout(push_constant) uniform U { ivec4 a; ivec4 b; ivec4 c; ivec4 d; vec4 tf; vec4 fogc; } u;
// The lights (d3d_vulkan.c's ls_t). Per light: (x, y, z, radius), (r, g, b, intensity),
// (radius^2, 1/radius); h: the count, the added ambient, the soft shadows' radius, the aniso taps.
layout(set = 0, binding = 2, std140) uniform LS { vec4 h; vec4 l[192]; } ls;
layout(set = 0, binding = 0) uniform sampler2D tx;    // BGRA8, the argb cache
layout(set = 0, binding = 1) uniform usampler2D kt;   // R8_UINT, the colour key per texel
layout(location = 0) out vec4 o_c;
#ifdef DIST
layout(location = 1) out float o_d;
#endif

bool cmp(int f, float a, float b) {
    switch (f) {
    case 1: return false;
    case 2: return a < b;
    case 3: return a == b;
    case 4: return a <= b;
    case 5: return a > b;
    case 6: return a != b;
    case 7: return a >= b;
    default: return true;
    }
}
vec4 arg(int a, vec4 tex, vec4 dif, vec4 tf) {
    vec4 o = (a & 0xF) == 2 ? tex : (a & 0xF) == 3 ? tf : dif;
    if ((a & 0x20) != 0) o = vec4(o.w);
    if ((a & 0x10) != 0) o = 1.0 - o;
    return o;
}
vec4 op(int o, vec4 a, vec4 b) {
    switch (o) {
    case 2: return a;
    case 3: return b;
    case 4: return a * b;
    case 5: return min(a * b * 2.0, vec4(1.0));
    case 6: return min(a * b * 4.0, vec4(1.0));
    case 7: return min(a + b, vec4(1.0));
    case 8: return clamp(a + b - 0.5, vec4(0.0), vec4(1.0));
    case 10: return max(a - b, vec4(0.0));
    case 11: return min(a + b - a * b, vec4(1.0));
    default: return b;
    }
}
// Metal's i % n with C's sign (truncating division), then made positive; GLSL leaves % of negatives undefined.
int wrap(int i, int n, bool w) {
    if (w) {
        int r = i - (i / n) * n;
        return r < 0 ? r + n : r;
    }
    return clamp(i, 0, n - 1);
}

vec4 shade() {
    vec4 dif = v_dif, tex = vec4(1.0), col;
    // GTA2 build, per-pixel lighting: d3ddll's vertex lighting at each pixel, from the interpolated world
    // position, for the lights the mask says reach the polygon.
    if (v_wp.w > 0.5) {
        vec3 acc = vec3(0.0);
        uint m = v_mask.x, hi = v_mask.y, base = 0u;
        while (m != 0u || hi != 0u) {
            if (m == 0u) { m = hi; hi = 0u; base = 32u; continue; }
            int i = int(base + uint(findLSB(m)));
            m &= m - 1u;
            vec3 d = v_wp.xyz - ls.l[3 * i].xyz;
            float d2 = dot(d, d);
            if (d2 > ls.l[3 * i + 2].x) continue;
            float f = (ls.l[3 * i].w - sqrt(d2)) * ls.l[3 * i + 2].y;
            if (f > 0.0) acc += f * ls.l[3 * i + 1].w * ls.l[3 * i + 1].xyz;
        }
        dif.xyz = min(v_base.xyz * acc + ls.h.y, vec3(255.0)) / 255.0;
    }
    bool has = u.a.x != 0, ck = u.a.y != 0;
    // GTA2 build, soft shadows: a sprite's shadow takes the mean coverage of its silhouette over a disc
    // of ls.h.z texels (13 taps of 4 bilinear texels each), inward only.
    if (has && v_base.w > 0.5 && ls.h.z > 0.0) {
        ivec2 sz = textureSize(tx, 0);
        int w = sz.x, h = sz.y;
        bool wu = u.a.w != 0, wv = u.b.x != 0;
        float r = ls.h.z, cov = 0.0;
        for (int t = 0; t < 13; t++) {
            float ang = 0.5235988 * float(2 * t + (t > 6 ? 1 : 0));
            vec2 o = t == 0 ? vec2(0.0) : vec2(cos(ang), sin(ang)) * (t > 6 ? 0.5 * r : r);
            float x = v_uv.x * float(w) - 0.5 + o.x, y = v_uv.y * float(h) - 0.5 + o.y;
            float x0 = floor(x), y0 = floor(y), fx = x - x0, fy = y - y0;
            int xs[2] = int[2](wrap(int(x0), w, wu), wrap(int(x0) + 1, w, wu));
            int ys[2] = int[2](wrap(int(y0), h, wv), wrap(int(y0) + 1, h, wv));
            float wt[4] = float[4]((1.0 - fx) * (1.0 - fy), fx * (1.0 - fy), (1.0 - fx) * fy, fx * fy);
            for (int k = 0; k < 4; k++) {
                ivec2 p = ivec2(xs[k & 1], ys[k >> 1]);
                cov += wt[k] * (ck && texelFetch(kt, p, 0).x != 0u ? 0.0 : texelFetch(tx, p, 0).w);
            }
        }
        cov /= 13.0;
        if (cov <= 0.5) discard;
        vec4 c2 = vec4(0.0, 0.0, 0.0, dif.w * smoothstep(0.5, 1.0, cov));
        if (u.c.w != 0 && !cmp(u.d.x, c2.w * 255.0, u.fogc.w)) discard;
        return c2;
    }
    if (has) {
        ivec2 sz = textureSize(tx, 0);
        int w = sz.x, h = sz.y;
        bool wu = u.a.w != 0, wv = u.b.x != 0;
        if (u.a.z == 0) {
            ivec2 p = ivec2(wrap(int(floor(v_uv.x * float(w))), w, wu), wrap(int(floor(v_uv.y * float(h))), h, wv));
            tex = texelFetch(tx, p, 0);
            if (ck && texelFetch(kt, p, 0).x != 0u) discard;
        } else {
            // A keyed texel counts as transparent black, so edges fade instead of fringing.
            vec4 acc = vec4(0.0);
            float kw = 0.0;
            // GTA2 build, anisotropic filtering (at most ls.h.w taps) along the pixel's longer extent in the
            // texture; elsewhere one tap, the same arithmetic as without it.
            vec2 ax = vec2(0.0);
            int n = 1;
            if (ls.h.w > 1.0) {
                vec2 tsz = vec2(float(w), float(h)), ddx = dFdx(v_uv) * tsz, ddy = dFdy(v_uv) * tsz;
                float lx = length(ddx), ly = length(ddy), big = max(lx, ly), small = max(min(lx, ly), 1.0);
                if (big > 1.0) {
                    n = int(min(ceil(big / small), ls.h.w));
                    ax = (lx >= ly ? ddx : ddy) / tsz;
                }
            }
            float tw = 1.0 / float(n);
            for (int s = 0; s < n; s++) {
                vec2 uv = n > 1 ? v_uv + ax * ((float(s) + 0.5) * tw - 0.5) : v_uv;
                float x = uv.x * float(w) - 0.5, y = uv.y * float(h) - 0.5;
                float x0 = floor(x), y0 = floor(y), fx = x - x0, fy = y - y0;
                int xs[2] = int[2](wrap(int(x0), w, wu), wrap(int(x0) + 1, w, wu));
                int ys[2] = int[2](wrap(int(y0), h, wv), wrap(int(y0) + 1, h, wv));
                float wt[4] = float[4]((1.0 - fx) * (1.0 - fy), fx * (1.0 - fy), (1.0 - fx) * fy, fx * fy);
                for (int k = 0; k < 4; k++) {
                    ivec2 p = ivec2(xs[k & 1], ys[k >> 1]);
                    if (ck && texelFetch(kt, p, 0).x != 0u) { kw += wt[k] * tw; continue; }
                    acc += texelFetch(tx, p, 0) * (wt[k] * tw);
                }
            }
            if (ck && kw > 0.5) discard;
            tex = acc;
        }
    }
    col.xyz = has && u.b.y != 1 ? op(u.b.y, arg(u.b.z, tex, dif, u.tf), arg(u.b.w, tex, dif, u.tf)).xyz : dif.xyz;
    col.w = has && u.c.x != 1 ? op(u.c.x, arg(u.c.y, tex, dif, u.tf), arg(u.c.z, tex, dif, u.tf)).w : dif.w;
    if (u.c.w != 0 && !cmp(u.d.x, col.w * 255.0, u.fogc.w)) discard;
    if (u.d.y != 0) col.xyz = min(col.xyz + v_spec.xyz, vec3(1.0));
    if (u.d.z != 0) {
        float f = clamp(v_spec.w, 0.0, 1.0);
        col.xyz = col.xyz * f + u.fogc.xyz * (1.0 - f);
    }
    return col;
}

void main() {
    o_c = shade();
#ifdef DIST
    // The distance from the camera (1 / rhw, rhw linear on the screen); "none" (65504) without perspective.
    o_d = v_rh > 0.01 ? 1.0 / v_rh : 65504.0;
#endif
}
