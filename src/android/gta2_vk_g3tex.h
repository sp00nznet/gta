/*
 * gta2_vk_g3tex.h - Android Vulkan 3D helpers: shared uniform block, pipeline blend helpers,
 * static buffer upload, 1x1 white fallback texture, and GTA III G3TX texture upload (BGRA8 and
 * software BC1/BC2/BC3 decode with full mip chain into the command buffer's prologue).
 */
#ifndef GTA2_VK_G3TEX_H
#define GTA2_VK_G3TEX_H

#include <stddef.h>
#include <stdint.h>
#include "vkh.h"
#include "gta2_cars3d.h"

#define V3D_VK_COLOR_FMT VK_FORMAT_R8G8B8A8_UNORM
#define V3D_VK_DEPTH_FMT VK_FORMAT_D32_SFLOAT
#define V3D_VK_UBO_ALIGN 256u

/* Shared 3D frame uniform block (matches U in every v3d_*.vert/frag shader). */
typedef struct {
    float vp[16];
    float eye[4], fog[4], sky[4], lid[4], side[4], misc[4], tint[4], ao[4], tone[4], fog3[4];
} v3d_vk_uni_t;
_Static_assert(sizeof(v3d_vk_uni_t) == 224, "v3d_vk_uni_t matches U in v3d_* GLSL shaders");

/* Blend attachment state builders. */
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_none(void) {
    return (VkPipelineColorBlendAttachmentState){
        .blendEnable = VK_FALSE,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_custom(VkBlendFactor src_rgb, VkBlendFactor dst_rgb,
                                                                      VkBlendFactor src_a, VkBlendFactor dst_a) {
    return (VkPipelineColorBlendAttachmentState){
        .blendEnable = VK_TRUE,
        .srcColorBlendFactor = src_rgb, .dstColorBlendFactor = dst_rgb, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = src_a, .dstAlphaBlendFactor = dst_a, .alphaBlendOp = VK_BLEND_OP_ADD,
        .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT
    };
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_alpha(void) {
    return v3d_vk_blend_custom(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                               VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA);
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_add(void) {
    return v3d_vk_blend_custom(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
                               VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_src_add(void) {
    return v3d_vk_blend_custom(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE,
                               VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE);
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_add_keep_alpha(void) {
    return v3d_vk_blend_custom(VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE,
                               VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE);
}
static inline VkPipelineColorBlendAttachmentState v3d_vk_blend_alpha_keep_alpha(void) {
    return v3d_vk_blend_custom(VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                               VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE);
}

/* Uploads bytes into a transient UBO/SSBO slice and binds it at `binding`. Returns 0 on success. */
int v3d_vk_bind_ubo(vkh_cmd_t *cmd, int binding, const void *data, size_t len);
int v3d_vk_bind_ssbo(vkh_cmd_t *cmd, int binding, const void *data, size_t len);

/* Creates a host-visible persistent buffer and copies `data` into it. */
vkh_buf_t *v3d_vk_buf_upload(const void *data, size_t bytes, VkBufferUsageFlags usage);

/* Uploads a G3TX texture (BGRA8 or BC1/BC2/BC3 decoded to BGRA8 on the CPU, its mip levels) into cmd's prologue.
 * NULL when it could not: *again (may be NULL) is then 1 when the failure may pass (no memory to decode, a level not
 * staged) and the caller should try again later, 0 when it will not (a bad texture, no image for it). Said once a
 * kind of failure, with who. */
vkh_tex_t *v3d_vk_tex_from_g3t(vkh_cmd_t *cmd, const g3c_texture_t *t, const char *who, int *again);

/* Shared 1x1 opaque white texture, lazily uploaded into cmd's prologue. */
vkh_tex_t *v3d_vk_white_tex(vkh_cmd_t *cmd);
void v3d_vk_g3tex_exit(void);

#endif
