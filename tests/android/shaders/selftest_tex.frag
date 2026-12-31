#version 450
// The texel under the pixel, as the game's shaders read textures (texelFetch, no filtering).
layout(set = 0, binding = 0) uniform sampler2D u_tex;
layout(location = 0) out vec4 o_col;
void main() {
    o_col = texelFetch(u_tex, ivec2(gl_FragCoord.xy), 0);
}
