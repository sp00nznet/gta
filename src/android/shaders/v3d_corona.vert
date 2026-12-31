#version 450
struct CI { vec4 pos_sz; vec4 rgb_int; };
layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) readonly buffer Coronas { CI ci[]; };
layout(push_constant) uniform Cam { vec4 right; vec4 up; } cam;

layout(location = 0) out vec2 v_uv;
layout(location = 1) out vec3 v_col;
layout(location = 2) out float v_fog;

float v3d_fog(float dist) {
    float f = u.fog.z > 0.0 ? clamp((dist - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((dist - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

void main() {
    CI c = ci[gl_InstanceIndex];
    uint vid = uint(gl_VertexIndex);
    vec2 k = vec2(((vid & 1u) != 0u) ? 1.0 : -1.0, ((vid & 2u) != 0u) ? 1.0 : -1.0);
    vec3 p = c.pos_sz.xyz;
    float sz = c.pos_sz.w;
    vec3 toeye = u.eye.xyz - p;
    float d = length(toeye);
    vec3 q = p + (d > 1e-4 ? toeye / d : vec3(0.0)) * sz + (cam.right.xyz * k.x + cam.up.xyz * k.y) * sz;
    gl_Position = u.vp * vec4(q, 1.0);
    v_uv = vec2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5);
    v_col = c.rgb_int.rgb * c.rgb_int.w;
    v_fog = v3d_fog(d);
}
