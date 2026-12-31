#version 450
struct SKI { vec4 pos; vec4 cb; vec4 ct; vec4 sz; };
layout(set = 0, binding = 0) readonly buffer SkyIns { SKI ins[]; };
layout(push_constant) uniform SkyCam {
    mat4 vp;
    vec4 right;
    vec4 up;
} sc;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec4 v_col;

void main() {
    SKI s = ins[gl_InstanceIndex];
    uint vid = uint(gl_VertexIndex);
    vec2 k = vec2(((vid & 1u) != 0u) ? 1.0 : -1.0, ((vid & 2u) != 0u) ? 1.0 : -1.0);
    vec3 q = s.pos.xyz + sc.right.xyz * (k.x * s.sz.x) + sc.up.xyz * (k.y * s.sz.y);
    gl_Position = sc.vp * vec4(q, 1.0);
    v_uv = vec2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5);
    v_col = k.y > 0.0 ? s.ct : s.cb;
}
