#version 450
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_col;

layout(set = 0, binding = 1) uniform sampler2D tex;

layout(location = 0) out vec4 o_col;

void main() {
    vec4 x = texture(tex, v_uv);
#ifdef ALPHA
    o_col = vec4(v_col.rgb * x.rgb, x.a * v_col.a);
#else
    o_col = vec4(v_col.rgb * x.rgb, 1.0);
#endif
}
