#version 450
// GTA2 on Android (docs/android.md), stage 2: d3d_metal.m's vertex function "vs", for every draw of
// d3d_vulkan.c (triangles, lines, points, clears, blits). A vertex is in screen space (x, y in pixels,
// z, rhw); clip space is Metal's, y up (vkh's viewport has a negative height), so the formula is
// Metal's and the pixels are the same.
// The vertex (d3d_vulkan.c's gv_t, 96 bytes): p, dif, spec, wp, base, then uv and mask.
layout(location = 0) in vec4 a_p;
layout(location = 1) in vec4 a_dif;
layout(location = 2) in vec4 a_spec;
layout(location = 3) in vec4 a_wp;
layout(location = 4) in vec4 a_base;
layout(location = 5) in vec2 a_uv;
layout(location = 6) in uvec2 a_mask;
// The target's size, after the fragment stage's 96 bytes (U, or BU for a blit).
layout(push_constant) uniform PC { layout(offset = 96) vec2 size; } pc;
layout(location = 0) out vec4 v_dif;
layout(location = 1) out vec4 v_spec;
layout(location = 2) out vec2 v_uv;
layout(location = 3) out vec4 v_wp;
layout(location = 4) out vec4 v_base;
layout(location = 5) flat out uvec2 v_mask;
layout(location = 6) noperspective out float v_rh;
void main() {
    float rhw = a_p.w;
    float w = rhw > 0.0 && !isinf(rhw) && !isnan(rhw) ? 1.0 / rhw : 1.0;
    float nx = a_p.x / pc.size.x * 2.0 - 1.0, ny = 1.0 - a_p.y / pc.size.y * 2.0;
    gl_Position = vec4(nx * w, ny * w, a_p.z * w, w);
    gl_PointSize = 1.0;
    v_dif = a_dif, v_spec = a_spec, v_uv = a_uv;
    v_wp = a_wp, v_base = a_base, v_mask = a_mask, v_rh = rhw;
}
