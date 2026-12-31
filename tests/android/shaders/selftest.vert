#version 450
// The self-test's vertex: a clip-space position and a colour, passed through.
layout(location = 0) in vec4 a_pos;
layout(location = 1) in vec4 a_col;
layout(location = 0) out vec4 v_col;
void main() {
    gl_Position = a_pos;
    v_col = a_col;
}
