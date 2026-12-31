#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec3 a_n;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_pre;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) uniform CD {
    mat4 m;
    vec4 col, shade, sun, light, camx, camy, misc;
} d;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_n;
layout(location = 2) out vec3 v_pre;
layout(location = 3) out vec3 v_vd;
layout(location = 4) out float v_dist;

void main() {
    vec4 w = d.m * vec4(a_p, 1.0);
    gl_Position = u.vp * w;
    v_uv = a_uv;
    v_n = (d.m * vec4(a_n, 0.0)).xyz;
    v_pre = a_pre.rgb;
    v_vd = w.xyz - u.eye.xyz;
    v_dist = length(v_vd);
}
