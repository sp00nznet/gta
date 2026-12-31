#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_rect;
layout(location = 3) in vec4 a_col;
layout(location = 4) in uint a_info;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;

layout(location = 0) out vec2 v_uv;
layout(location = 1) flat out vec4 v_rect;
layout(location = 2) out vec4 v_col;
layout(location = 3) out float v_dist;
layout(location = 4) flat out uint v_info;

void main() {
    gl_Position = u.vp * vec4(a_p, 1.0);
    v_uv = a_uv;
    v_rect = a_rect;
    v_col = a_col;
    v_dist = distance(a_p, u.eye.xyz);
    v_info = a_info;
}
