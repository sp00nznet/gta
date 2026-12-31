#version 450
// The vertex colour, for the blend and depth tests.
layout(location = 0) in vec4 v_col;
layout(location = 0) out vec4 o_col;
void main() {
    o_col = v_col;
}
