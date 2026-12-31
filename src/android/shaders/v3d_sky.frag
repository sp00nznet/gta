#version 450
layout(location = 0) in float v_y;

layout(push_constant) uniform SKY {
    vec4 bot;
    vec4 top;
    vec4 band;
} k;

layout(location = 0) out vec4 o_col;

void main() {
    o_col = vec4(mix(k.bot.rgb, k.top.rgb, clamp((v_y - k.band.x) / k.band.y, 0.0, 1.0)), 1.0);
}
