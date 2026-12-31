/*
 * gta2_present_vk.c - GTA2 on Android (docs/android.md), stage 2: the host's
 * wiring of the Vulkan renderer, the counterpart of the Mac's
 * gta2_present_hle.m. gta2_main.c (shared with the Mac) starts Direct3D on
 * the GPU by its Mac name, hle_d3d_metal_enable, unless GTA2_SOFTWARE_D3D is
 * set; here that is Vulkan (d3d_vulkan.c). Frames come down to memory and
 * SDL's renderer shows them ("[present] frames through memory"); presenting
 * them from the GPU, and choosing the window's API for it, come later in
 * stage 2.
 */
#include "d3d_gpu.h"
#include "d3d_vk.h"
#include "gta2_view3d_vk_int.h"

/* 0 and Vulkan draws, or -1 and the software rasteriser does (d3d_vulkan.c says why). */
int hle_d3d_metal_enable(void) { return hle_d3d_vulkan_enable(); }

static void v3d_cb(vkh_cmd_t *cmd, vkh_tex_t *color, const uint32_t bits[4]) {
    (void)bits;
    v3d_vk_pass(cmd, color);
}

/* After the world is drawn (0x0045A619): while the 3D view draws this frame, the city into the Vulkan target, cleared
 * first when no pass is open (the Mac's gta2_world_drawn does the same into the Metal target). */
void gta2_world_drawn(void) {
    if (gta2_view3d_drawn()) hle_vk_at_target_ex(v3d_cb, 1);
}
