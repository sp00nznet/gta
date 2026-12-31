#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in float v_fog;

layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 2) uniform sampler2D tex;
layout(push_constant) uniform RCol { vec4 col; } rc;

layout(location = 0) out vec4 o_col;

void main() {
    vec4 x = texture(tex, v_uv);
    o_col = vec4(rc.col.rgb * x.rgb * x.a * u.tone.rgb * (1.0 - v_fog), 1.0);
}
