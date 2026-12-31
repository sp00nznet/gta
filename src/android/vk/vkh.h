/*
 * vkh.h - GTA2 on Android (docs/android.md), stage 2: a small Vulkan 1.3
 * helper in the shape of Metal, so that d3d_vulkan.c can mirror d3d_metal.m
 * call for call (and stage 3 the 3D view's .m files).
 *
 *   Metal                         vkh
 *   id<MTLDevice>, queue          vkh_init, vkh_dev
 *   id<MTLTexture>                vkh_tex_t: replaceRegion = vkh_tex_replace (staged into the
 *                                 command buffer's prologue, so it lands before everything the
 *                                 command buffer draws, as replaceRegion does), generateMipmaps
 *   id<MTLBuffer>                 vkh_buf_t; newBufferWithBytes = vkh_transient (a ring per commit)
 *   id<MTLCommandBuffer>          vkh_cmd_t: commit, waitUntilCompleted, status, completion
 *                                 handlers (vkh_on_done, run by vkh_poll), on a timeline semaphore
 *   render encoder                vkh_pass_begin/end (dynamic rendering, load and store)
 *   setBytes, setTexture,         vkh_set_bytes (push constants), vkh_set_tex / vkh_set_buf
 *   setBuffer                     (push descriptors); like Metal's, they outlive a pipeline change
 *   blit and compute encoders     vkh_copy_*, vkh_tex_mipmaps, vkh_dispatch
 *   MTLSamplerState               vkh_sampler (cached)
 *   binary archive                vkh_cache_save (the pipeline cache file)
 *
 * Hazards are the helper's, as in Metal: every texture's layout and last
 * access are tracked, and each use outside a pass gets the barrier it needs.
 * Inside a pass none can be recorded, so a texture a pass samples is made
 * ready first with vkh_use; vkh_set_tex on one that is not logs
 * "[vkh] <format> <w>x<h> not ready for sampling inside a pass" and counts a
 * bug (vkh_bugs). Buffers written by the GPU (a dispatch, a copy) are made
 * visible to whatever reads them next, in the same command buffer or a later
 * one, and to the host at the commit; a later write waits for earlier reads.
 *
 * Coordinates are Metal's: the viewport has a negative height, so clip-space
 * y points up and a shader ported from Metal draws the same pixels; the
 * fragment position (gl_FragCoord) and the scissor count from the top left,
 * as Metal's. Depth is 0 to 1.
 *
 * Threads: every call on one thread (the game's), no locks.
 */
#ifndef GTA2_VKH_H
#define GTA2_VKH_H

#include <stddef.h>
#include <stdint.h>
#include "vkh_loader.h"

typedef struct vkh_tex vkh_tex_t;   /* id<MTLTexture> */
typedef struct vkh_buf vkh_buf_t;   /* id<MTLBuffer> */
typedef struct vkh_cmd vkh_cmd_t;   /* id<MTLCommandBuffer> */
typedef struct vkh_pipe vkh_pipe_t; /* a pipeline and its layout */

/* ---- the device ---- */
typedef struct { VkInstance instance; VkPhysicalDevice phys; VkDevice dev; VkQueue queue; uint32_t family;
                 VkPhysicalDeviceProperties props; int bc, r32f_blend; } vkh_dev_t;
typedef struct { const char *cache_path; const char *fail_step; } vkh_init_t;   /* fail_step: GTA2_VK_FAIL, or NULL */
/* Vulkan 1.3 with VK_KHR_push_descriptor and VK_KHR_swapchain (instance: VK_KHR_surface,
 * VK_KHR_android_surface), and the features dynamicRendering, synchronization2, depthClamp,
 * independentBlend, storageBuffer16BitAccess and timelineSemaphore; each is logged "[vkh] <name>:
 * yes|no". textureCompressionBC (bc) and R32_SFLOAT colour-attachment blending (r32f_blend) are
 * recorded, not required. fail_step "loader", "instance" or "device" fails there on purpose, after
 * the steps before it, with "[vk] GTA2_VK_FAIL=<step>: failing on purpose (a test)". */
int  vkh_init(const vkh_init_t *o, char *step, size_t step_n, char *why, size_t why_n); /* 0, or -1: step loader|instance|device */
const vkh_dev_t *vkh_dev(void);                 /* NULL before init or after a failure */
void vkh_shutdown(void);                        /* waits for the GPU; every object vkh made is gone */
unsigned vkh_bugs(void);                        /* misuses logged so far (hazards inside a pass and the like) */

/* ---- textures ---- */
/* levels <= 0: the whole mip chain. A SAMPLED texture can also be vkh_tex_replace'd; one with
 * more than one level can be vkh_tex_mipmaps'd. TRANSIENT (with ATTACHMENT) asks for lazily
 * allocated memory, for a depth buffer stored VKH_DONTCARE. NULL, logged, when the device
 * cannot (a usage the format does not support, no memory). */
enum { VKH_TEX_SAMPLED = 1, VKH_TEX_STORAGE = 2, VKH_TEX_ATTACHMENT = 4, VKH_TEX_TRANSFER = 8, VKH_TEX_TRANSIENT = 16 };
vkh_tex_t *vkh_tex_new(VkFormat f, int w, int h, int levels, unsigned usage);
vkh_tex_t *vkh_tex_new_array(VkFormat f, int w, int h, int layers, int levels, unsigned usage);
void vkh_tex_release(vkh_tex_t *t);             /* freed once every command buffer committed so far is done */
int  vkh_tex_w(const vkh_tex_t *t), vkh_tex_h(const vkh_tex_t *t); VkFormat vkh_tex_format(const vkh_tex_t *t);
int  vkh_tex_replace(vkh_cmd_t *c, vkh_tex_t *t, int x, int y, int w, int h, const void *px, size_t row_bytes); /* staged, into c's prologue */
int  vkh_tex_replace_layer(vkh_cmd_t *c, vkh_tex_t *t, int layer, int x, int y, int w, int h, const void *px, size_t row_bytes);
int  vkh_tex_replace_level(vkh_cmd_t *c, vkh_tex_t *t, int layer, int level, int x, int y, int w, int h, const void *px, size_t row_bytes);
int  vkh_tex_replace_all_layers(vkh_cmd_t *c, vkh_tex_t *t, const void *px, size_t total_bytes);
void vkh_tex_mipmaps(vkh_cmd_t *c, vkh_tex_t *t);
enum { VKH_USE_ATTACH = 1, VKH_USE_SAMPLED, VKH_USE_STORAGE_R, VKH_USE_STORAGE_W, VKH_USE_COPY_SRC, VKH_USE_COPY_DST };
void vkh_use(vkh_cmd_t *c, vkh_tex_t *t, int use);   /* the barrier a use needs; outside a pass only */

/* ---- buffers ---- */
enum { VKH_DEVICE = 0, VKH_HOST_WRITE = 1, VKH_HOST_READ = 2 };   /* host read: HOST_CACHED */
vkh_buf_t *vkh_buf_new(size_t n, VkBufferUsageFlags usage, int host);
void *vkh_buf_map(vkh_buf_t *b); VkBuffer vkh_buf_handle(const vkh_buf_t *b); void vkh_buf_release(vkh_buf_t *b);
VkMemoryPropertyFlags vkh_buf_memflags(const vkh_buf_t *b);   /* the memory type it got */
/* The ring vkh_transient takes from: what one commit takes is reused once it is done. A request
 * that cannot fit (larger than the ring, or the ring full of uncommitted data) gets a buffer of
 * its own, released when its command buffer is done. */
#define VKH_RING_BYTES ((size_t)8 << 20)
void *vkh_transient(vkh_cmd_t *c, size_t n, size_t align, VkBuffer *buf, VkDeviceSize *off);   /* per commit, recycled when done */

/* ---- command buffers ----
 * vkh_cmd_begin's command buffer stays valid until it is committed, done and seen done by
 * vkh_poll (or vkh_shutdown); vkh_cmd_retain keeps it past that, until vkh_cmd_release.
 * Commits go in the order the command buffers were begun, and a texture is recorded only into the
 * newest command buffer that has used it: once a command buffer begun later has recorded a use of
 * a texture (a pass, a binding, a copy, a replace, vkh_use), an earlier one still open must not.
 * Either broken logs and counts a bug (vkh_bugs). */
vkh_cmd_t *vkh_cmd_begin(void);
void vkh_commit(vkh_cmd_t *c);                  /* submits [prologue, body]; signals the timeline */
void vkh_wait(vkh_cmd_t *c);  int vkh_done(const vkh_cmd_t *c);
void vkh_on_done(vkh_cmd_t *c, void (*fn)(void *), void *arg);   /* run by vkh_poll on this thread, in commit order */
void vkh_poll(void);
vkh_cmd_t *vkh_cmd_retain(vkh_cmd_t *c); void vkh_cmd_release(vkh_cmd_t *c);
VkCommandBuffer vkh_cmd_vk(vkh_cmd_t *c);       /* for code that records its own commands (stage 3) */

/* ---- passes ----
 * load: VKH_LOAD, VKH_CLEAR (clear[]: colour, or clear[0]: depth) or VKH_DONTCARE; store:
 * VKH_DONTCARE drops the result, anything else stores it. vkh_pass_begin makes each attachment
 * ready (outside the pass) and sets Metal's defaults: viewport and scissor the whole of the first
 * attachment, depth test and write off (compare always), no culling. */
enum { VKH_LOAD, VKH_CLEAR, VKH_DONTCARE };
typedef struct { vkh_tex_t *tex; int load; float clear[4]; int store; } vkh_attach_t;
void vkh_pass_begin(vkh_cmd_t *c, const vkh_attach_t *colors, int ncolor, const vkh_attach_t *depth);
void vkh_pass_end(vkh_cmd_t *c);  int vkh_in_pass(const vkh_cmd_t *c);

/* ---- pipelines ----
 * Binding i of a layout is bindings[i], in set 0, pushed (VK_KHR_push_descriptor); push_bytes of
 * push constants for every stage of the pipeline. Shader code sizes are in bytes
 * (gta2_spv_<name>_size). A blend entry left all zero means no blending, every channel written.
 * Pipelines live until vkh_shutdown. NULL, logged, on failure. */
typedef struct { VkDescriptorType type; VkShaderStageFlags stages; } vkh_binding_t;
typedef struct { const vkh_binding_t *bindings; int nbindings; uint32_t push_bytes; } vkh_layout_desc_t;
typedef struct { const uint32_t *vs, *fs; size_t vs_n, fs_n; vkh_layout_desc_t layout;
                 const VkVertexInputAttributeDescription *attrs; int nattrs; uint32_t stride;
                 VkPrimitiveTopology topology; VkFormat colors[4]; int ncolor; VkFormat depth;
                 VkPipelineColorBlendAttachmentState blend[4]; } vkh_gfx_desc_t;
vkh_pipe_t *vkh_pipe_graphics(const vkh_gfx_desc_t *d);   /* dynamic: viewport, scissor, depth test/write/op, cull */
vkh_pipe_t *vkh_pipe_compute(const uint32_t *cs, size_t n, const vkh_layout_desc_t *l);

/* ---- encoding ----
 * vkh_set_bytes keeps the bytes and pushes them for the pipeline's own stages at the next draw or
 * dispatch. vkh_set_tex outside a pass gets the texture ready for its binding's use (sampled, or
 * storage); inside one it only checks (the hazard rule above). */
void vkh_set_pipe(vkh_cmd_t *c, vkh_pipe_t *p);
void vkh_set_bytes(vkh_cmd_t *c, VkShaderStageFlags st, uint32_t off, const void *p, uint32_t n);
void vkh_set_tex(vkh_cmd_t *c, int binding, vkh_tex_t *t, VkSampler s);   /* push descriptor */
void vkh_set_buf(vkh_cmd_t *c, int binding, VkBuffer b, VkDeviceSize off, VkDeviceSize n);
void vkh_set_vertices(vkh_cmd_t *c, VkBuffer b, VkDeviceSize off);
void vkh_set_viewport(vkh_cmd_t *c, int w, int h);  void vkh_set_scissor(vkh_cmd_t *c, int x, int y, int w, int h);
void vkh_set_depth(vkh_cmd_t *c, int test, int write, VkCompareOp op);
void vkh_set_cull(vkh_cmd_t *c, VkCullModeFlags mode);
void vkh_draw(vkh_cmd_t *c, uint32_t first, uint32_t count);
void vkh_draw_instanced(vkh_cmd_t *c, uint32_t first, uint32_t count, uint32_t instances);
void vkh_draw_indexed(vkh_cmd_t *c, VkBuffer ib, VkDeviceSize ioff, VkIndexType itype,
                      uint32_t count, uint32_t first, int32_t voff, uint32_t instances);
void vkh_dispatch(vkh_cmd_t *c, uint32_t gx, uint32_t gy);              /* after vkh_set_pipe of a compute pipe */
void vkh_copy_tex(vkh_cmd_t *c, vkh_tex_t *src, vkh_tex_t *dst, int w, int h);
void vkh_copy_tex_at(vkh_cmd_t *c, vkh_tex_t *src, vkh_tex_t *dst, int dx, int dy, int w, int h);
void vkh_copy_tex_to_buf(vkh_cmd_t *c, vkh_tex_t *src, vkh_buf_t *dst, int w, int h);
void vkh_copy_buf(vkh_cmd_t *c, VkBuffer src, VkDeviceSize off, vkh_buf_t *dst, size_t n);
VkSampler vkh_sampler(VkFilter f, VkSamplerAddressMode a, float aniso);   /* cached; every mip level (linear between them) */
/* The same with mips 0: the base level only, whatever the texture's chain (Metal's MipFilterNotMipmapped). */
VkSampler vkh_sampler_mips(VkFilter f, VkSamplerAddressMode a, float aniso, int mips);
int  vkh_cache_save(void);                      /* the pipeline cache to o->cache_path: 0, or -1 */

#endif
