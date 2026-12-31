#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in uint a_info;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) readonly buffer Anim { uint anim[]; };

layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_dist;
layout(location = 2) flat out uint v_tile;
layout(location = 3) flat out vec3 v_shade;
layout(location = 4) out vec2 v_st;
layout(location = 5) flat out uint v_ao;
layout(location = 6) flat out float v_lidl;

void main() {
    uint tile = anim[a_info & 0x3FFu] & 0x3FFu;
    uint light = (a_info >> 10) & 3u;
    uint kind = (a_info >> 12) & 7u;
    gl_Position = u.vp * vec4(a_p, 1.0);
#ifdef WATER
    v_uv = a_p.xy;
    v_ao = 0u;
#else
    v_uv = a_uv * u.misc.x + u.misc.y;
    v_ao = (a_info >> 16) & 0xFFu;
#endif
    v_dist = distance(a_p, u.eye.xyz);
    v_tile = tile;
    float s = kind == 0u ? u.lid[light] : u.side[min(kind, 4u) - 1u];
    v_shade = u.tint.rgb * s;
    uint corner = (a_info >> 24) & 3u;
    v_st = vec2((corner == 1u || corner == 2u) ? 1.0 : 0.0, corner >= 2u ? 1.0 : 0.0);
    v_lidl = kind == 0u ? u.lid[light] : -1.0;
}
