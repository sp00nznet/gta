#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec3 v_col;
layout(location = 2) in float v_fog;

layout(set = 0, binding = 2) uniform sampler2D tex;

layout(location = 0) out vec4 o_col;

void main() {
    o_col = vec4(v_col * texture(tex, v_uv).rgb * (1.0 - v_fog), 1.0);
}
