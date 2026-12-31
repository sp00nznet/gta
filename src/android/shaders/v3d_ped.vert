#version 450
layout(location = 0) in vec3 a_p;
layout(location = 1) in vec3 a_n;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_pre;
layout(location = 4) in vec4 a_w;
layout(location = 5) in uvec4 a_b;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
struct PM { vec4 r0, r1, r2; };
layout(set = 0, binding = 1) readonly buffer Pal { PM pal[]; };

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_n;
layout(location = 2) out vec3 v_pre;
layout(location = 3) out float v_dist;

void main() {
    vec4 p = vec4(a_p, 1.0);
    vec4 q = vec4(a_n, 0.0);
    vec3 w = vec3(0.0);
    vec3 n = vec3(0.0);
    for (int k = 0; k < 4; k++) {
        float f = a_w[k];
        if (f <= 0.0) continue;
        PM m = pal[a_b[k]];
        w += f * vec3(dot(m.r0, p), dot(m.r1, p), dot(m.r2, p));
        n += f * vec3(dot(m.r0, q), dot(m.r1, q), dot(m.r2, q));
    }
    gl_Position = u.vp * vec4(w, 1.0);
    v_uv = a_uv;
    v_n = n;
    v_pre = a_pre.rgb;
    v_dist = distance(w, u.eye.xyz);
}
