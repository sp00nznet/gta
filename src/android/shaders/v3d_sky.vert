#version 450
layout(location = 0) out float v_y;

void main() {
    uint vid = uint(gl_VertexIndex);
    vec2 p = vec2(vid == 1u ? 3.0 : -1.0, vid == 2u ? 3.0 : -1.0);
    gl_Position = vec4(p, 1.0, 1.0);
    v_y = p.y;
}
