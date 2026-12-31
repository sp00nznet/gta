#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) flat in vec4 v_rect;
layout(location = 2) in vec4 v_col;
layout(location = 3) in float v_dist;
layout(location = 4) flat in uint v_info;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) uniform sampler2D atlas;

layout(location = 0) out vec4 o_col;

float v3d_fog(float d) {
    float f = u.fog.z > 0.0 ? clamp((d - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((d - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

vec4 spr_tex() {
    if ((v_info & 0x100u) != 0u) return vec4(1.0);
    vec4 x = texture(atlas, clamp(v_uv, v_rect.xy, v_rect.zw));
    if ((v_info & 0x200u) == 0u || x.a >= 0.5) return x;
    uint d = (v_info >> 10) & 3u;
    vec2 step_uv = vec2(d == 0u ? 1.0 : (d == 1u ? -1.0 : 0.0),
                        d == 2u ? 1.0 : (d == 3u ? -1.0 : 0.0)) / vec2(textureSize(atlas, 0));
    vec2 uv = v_uv;
    for (int i = 0; i < 32; i++) {
        uv += step_uv;
        if (any(lessThan(uv, v_rect.xy)) || any(greaterThan(uv, v_rect.zw))) break;
        x = texture(atlas, uv);
        if (x.a >= 0.5) return x;
    }
    return x;
}

void main() {
    vec4 x = spr_tex();
#ifdef BLEND
    if (x.a < 0.5 / 255.0) discard;
    vec4 c = x * v_col;
    c.rgb *= u.tone.rgb;
    c.a *= 1.0 - v3d_fog(v_dist);
    o_col = c;
#elif defined(ADD)
    if (x.a < 0.5 / 255.0) discard;
    vec4 c = x * v_col;
    c.a *= 1.0 - v3d_fog(v_dist);
    o_col = c;
#else
    if (x.a < 0.5) discard;
    o_col = vec4(mix(x.rgb * v_col.rgb * u.tone.rgb, u.sky.rgb, v3d_fog(v_dist)), 1.0);
#endif
}
