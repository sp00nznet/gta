#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_pre;
layout(location = 2) flat in vec3 v_shade;
layout(location = 3) in float v_dist;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 3) uniform OD {
    vec4 col, light;
} d;
layout(set = 0, binding = 4) uniform sampler2D tex;

layout(location = 0) out vec4 o_col;

float v3d_fog(float dist) {
    float f = u.fog.z > 0.0 ? clamp((dist - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((dist - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

float bayer4(uvec2 q) {
    uint x = q.x & 3u, y = q.y & 3u;
    uint b = (((x ^ y) & 1u) << 3) | ((y & 1u) << 2) | ((((x ^ y) >> 1) & 1u) << 1) | ((y >> 1) & 1u);
    return float(b);
}

void main() {
    vec4 c = d.col;
    if (d.light.y > 0.0) c *= texture(tex, v_uv);
    if (d.light.z > 0.0) {
        if (c.a < 0.5 / 255.0) discard;
    } else {
        c.a = 1.0;
    }
    if (d.light.w < 1.0) {
        if (d.light.w * 16.0 <= bayer4(uvec2(gl_FragCoord.xy)) + 0.5) discard;
    }
    vec3 rgb = d.light.y < 0.0 ? c.rgb : c.rgb * (v_pre + d.light.x) * v_shade;
    rgb = mix(rgb, u.sky.rgb, v3d_fog(v_dist));
    o_col = vec4(rgb, c.a);
}
