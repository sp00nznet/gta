#version 450
struct RI { vec4 c; vec4 ax; vec4 ay; };
layout(set = 0, binding = 0) uniform U {
    mat4 vp;
    vec4 eye, fog, sky, lid, side, misc, tint, ao, tone, fog3;
} u;
layout(set = 0, binding = 1) readonly buffer RainIns { RI ri[]; };

layout(location = 0) out vec2 v_uv;
layout(location = 1) out float v_fog;

float v3d_fog(float dist) {
    float f = u.fog.z > 0.0 ? clamp((dist - u.fog.x) / (u.fog.y - u.fog.x), 0.0, 1.0) : 0.0;
    if (u.fog3.z > 0.0)
        f = max(f, clamp((dist - u.fog3.x) / max(u.fog3.y - u.fog3.x, 1e-3), 0.0, 1.0));
    return f;
}

void main() {
    RI r = ri[gl_InstanceIndex];
    uint vid = uint(gl_VertexIndex);
    vec2 k = vec2(((vid & 1u) != 0u) ? 1.0 : -1.0, ((vid & 2u) != 0u) ? 1.0 : -1.0);
    vec3 q = r.c.xyz + r.ax.xyz * k.x + r.ay.xyz * k.y;
    gl_Position = u.vp * vec4(q, 1.0);
    v_uv = vec2(k.x * 0.5 + 0.5, 0.5 - k.y * 0.5);
    v_fog = v3d_fog(distance(q, u.eye.xyz));
}
