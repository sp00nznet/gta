#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_dist;
layout(location = 2) flat in uint v_tile;
layout(location = 3) flat in vec3 v_shade;
layout(location = 4) in vec2 v_st;
layout(location = 5) flat in uint v_ao;
layout(location = 6) flat in float v_lidl;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 2) uniform sampler2DArray tiles;

layout(location = 0) out vec4 o_col;

float v3d_fog(float d) {
    float f = u.fog.z > 0.0 ? clamp((d - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((d - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

float ambient_ao(vec2 st, uint ao, float strength, float radius) {
    if ((ao & 0xFFu) == 0u || strength == 0.0 || !(radius > 0.0)) return 1.0;
    float occ = 0.0;
    for (uint i = 0u; i < 8u; i++) {
        if (((ao >> i) & 1u) != 0u) {
            float dist;
            if (i == 0u) dist = st.y;
            else if (i == 1u) dist = 1.0 - st.x;
            else if (i == 2u) dist = 1.0 - st.y;
            else if (i == 3u) dist = st.x;
            else {
                float kx = (i == 5u || i == 6u) ? 1.0 : 0.0;
                float ky = (i >= 6u) ? 1.0 : 0.0;
                dist = length(st - vec2(kx, ky));
            }
            float q = min(dist / radius, 1.0);
            float w = (1.0 - q) * (1.0 - q);
            occ = max(occ, w);
        }
    }
    return 1.0 - strength * occ;
}

void main() {
    vec4 c = texture(tiles, vec3(v_uv, float(v_tile)));
#ifdef ALPHA
    if (c.a < 0.5) discard;
#endif
    vec3 shade = v_shade;
    if (v_ao != 0u && u.ao.x > 0.0) {
        float f = ambient_ao(v_st, v_ao, u.ao.x, u.ao.y);
        shade = v_lidl >= 0.0 ? u.tint.rgb * min(v_lidl, f) : v_shade * f;
    }
    vec3 rgb = c.rgb * shade * u.tone.rgb;
    rgb = mix(rgb, u.sky.rgb, v3d_fog(v_dist));
    o_col = vec4(rgb, 1.0);
}
