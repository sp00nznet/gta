#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_col;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_col;
layout(location = 2) out float v_dist;

void main() {
    gl_Position = u.vp * vec4(a_p, 1.0);
    v_uv = a_uv;
    v_col = a_col;
    v_dist = distance(a_p, u.eye.xyz);
}
