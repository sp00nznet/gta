#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec2 a_uv;
layout(location = 2) in vec4 a_pre;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
struct OI { vec4 r0, r1, r2, misc; };
layout(set = 0, binding = 1) readonly buffer Inst { OI inst[]; };
layout(set = 0, binding = 2) readonly buffer Vis { uint vis[]; };

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_pre;
layout(location = 2) flat out vec3 v_shade;
layout(location = 3) out float v_dist;

void main() {
    OI m = inst[vis[gl_InstanceIndex]];
    vec4 p = vec4(a_p, 1.0);
    vec3 w = vec3(dot(m.r0, p), dot(m.r1, p), dot(m.r2, p));
    gl_Position = u.vp * vec4(w, 1.0);
    v_uv = a_uv;
    v_pre = a_pre.rgb;
    v_shade = u.tint.rgb * u.lid[min(uint(m.misc.x), 3u)] * u.tone.rgb;
    if (m.misc.y > 0.0) {
        v_pre = vec3(m.misc.y);
        v_shade = u.tone.rgb;
    }
    v_dist = distance(w, u.eye.xyz);
}
