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
layout(set = 0, binding = 2) uniform sampler2D water_tex;

layout(location = 0) out vec4 o_col;

float v3d_fog(float d) {
    float f = u.fog.z > 0.0 ? clamp((d - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((d - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

void main() {
    vec4 c = texture(water_tex, v_uv + vec2(u.misc.z)) * u.misc.w;
    vec3 rgb = c.rgb * v_shade * u.tone.rgb;
    rgb = mix(rgb, u.sky.rgb, v3d_fog(v_dist));
    o_col = vec4(rgb, 1.0);
}
