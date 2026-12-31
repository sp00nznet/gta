#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_n;
layout(location = 2) in vec3 v_pre;
layout(location = 3) in vec3 v_vd;
layout(location = 4) in float v_dist;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) uniform CD {
    mat4 m;
    vec4 col, shade, sun, light, camx, camy, misc;
} d;
layout(set = 0, binding = 2) uniform sampler2D tex;
layout(set = 0, binding = 3) uniform sampler2D env_tex;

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
    if (d.light.z > 0.0) {
        vec4 x = texture(tex, v_uv);
        x.rgb *= d.misc.y;
        c *= x;
    } else {
        c.rgb *= d.misc.w;
    }
    vec3 n = normalize(v_n);
    if (dot(n, v_vd) > 0.0) n = -n;
    vec3 lit = v_pre * d.misc.z + d.light.x + d.light.y * max(dot(n, d.sun.xyz), 0.0);
    vec3 rgb = c.rgb * lit;
    if (d.light.w > 0.0) {
        vec2 e = vec2(dot(n, d.camx.xyz), -dot(n, d.camy.xyz)) * 0.5 + 0.5;
        rgb += texture(env_tex, e).rgb * d.light.w;
    }
    rgb *= d.shade.rgb * u.tone.rgb;
    float a = c.a * d.shade.a;
    if (d.misc.x > 0.0) {
        if (d.shade.a * 16.0 <= bayer4(uvec2(gl_FragCoord.xy)) + 0.5) discard;
        a = 1.0;
    }
    rgb = mix(rgb, u.sky.rgb, v3d_fog(v_dist));
    o_col = vec4(rgb, a);
}
