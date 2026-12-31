/*
 * d3d_vk.h - GTA2 on Android (docs/android.md), stage 2: Direct3D's drawing
 * on the GPU through Vulkan (d3d_vulkan.c), win32hle's d3d_metal.m on the
 * Mac. The names the shared C reads keep their Mac names (hle_metal_*,
 * gta2_hle_extensions.h); what only the Mac's .m files use gets a
 * Vulkan-typed hle_vk_* name here.
 */
#ifndef GTA2_D3D_VK_H
#define GTA2_D3D_VK_H
#include "vkh.h"

/* d3d_gpu.h's renderer on Vulkan: 0, and hle_d3d_gpu is it, with the ddraw
 * hooks set ("[vk] drawing on <device> (Vulkan a.b.c)"); or -1, with
 * "[vk] <step> failed (<why>): software rendering", everything it made gone
 * (vkh_shutdown), and d3d.c's software rasteriser drawing. Steps: loader,
 * instance, device (vkh_init), shaders (modules and pipelines), textures
 * (the blank textures bound when a draw has none). */
int hle_d3d_vulkan_enable(void);

/* The device (hle_metal_device): NULL unless hle_d3d_vulkan_enable succeeded. */
const vkh_dev_t *hle_vk_device(void);

/* GTA2's 3D view (gta2_view3d_vk.c), as d3d_metal.m's hle_metal_* serve gta2_view3d.m:
 * - hle_vk_tri_hook: each triangle that would be drawn, after the zero-area and cull checks, before it is batched;
 *   1: not drawn. NULL unless the 3D view is capturing.
 * - hle_vk_is_sprite_shadow: the renderer's own test for a sprite's shadow triangle.
 * - hle_vk_copy_texels: a surface's w x h texels at (x, y), the colour key applied, into dst (RGBA8, storage) at
 *   (dx, dy), queued and encoded outside a pass before the command buffer is committed. 0 queued, -1 not.
 * - hle_vk_at_target_ex: fn run outside a pass on the command buffer being filled, with the colour texture of the pass's
 *   target (else the last target drawn to, its pass begun first, cleared when whole); nothing when there is none.
 * - hle_vk_cmd: the command buffer being filled (begun if none), for staged uploads into its prologue (vkh_tex_replace*,
 *   legal while a pass is open); NULL while Vulkan does not draw. */
extern int (*hle_vk_tri_hook)(const void *st, const void *a, const void *b, const void *c);
int  hle_vk_is_sprite_shadow(const void *st, const void *a, const void *b, const void *c);
int  hle_vk_copy_texels(void *tex, int x, int y, int w, int h, vkh_tex_t *dst, int dx, int dy);
void hle_vk_at_target_ex(void (*fn)(vkh_cmd_t *cmd, vkh_tex_t *color, const uint32_t bits[4]), int whole);
vkh_cmd_t *hle_vk_cmd(void);

#endif
