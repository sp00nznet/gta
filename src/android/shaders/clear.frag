#version 450
// GTA2 on Android (docs/android.md), stage 2: d3d_metal.m's "fs_clear" and, with -DDIST=1,
// "fs_clear_d": a clear is a quad of the clear colour (the distance target gets "none", 65504).
layout(location = 0) in vec4 v_dif;
layout(location = 0) out vec4 o_c;
#ifdef DIST
layout(location = 1) out float o_d;
#endif
void main() {
    o_c = v_dif;
#ifdef DIST
    o_d = 65504.0;
#endif
}
