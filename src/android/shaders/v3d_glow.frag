#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_c;
layout(location = 2) in float v_dist;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) uniform sampler2D tex;

layout(location = 0) out vec4 o_col;

float v3d_fog(float dist) {
    float f = u.fog.z > 0.0 ? clamp((dist - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((dist - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

void main() {
    vec4 x = texture(tex, v_uv);
    float k = x.a * dot(x.rgb, vec3(0.299, 0.587, 0.114)) * v_c.a * (1.0 - v3d_fog(v_dist));
    o_col = vec4(v_c.rgb * k, 1.0);
}
