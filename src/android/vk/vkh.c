/*
 * Adapted from ps3recomp (MIT, Copyright (c) 2026 Ned Heller / sp00nznet),
 * libs/video/rsx_vulkan_backend.c at e85647a, lines 383-489 (the pipeline
 * cache file) and 490-583 (device picking); see
 * src/android/vk/LICENSE.ps3recomp.txt.
 *
 * vkh.c - GTA2 on Android (docs/android.md), stage 2: the Metal-shaped
 * Vulkan helper (vkh.h).
 *
 * Layout tracking. Each texture has one tracked state for all its levels:
 * its layout, the stages and accesses of its last use, and that use. A use
 * outside a pass (vkh_use, and every copy, mipmap, dispatch binding and pass
 * attachment) records the barrier from that state to the new one, none
 * between two reads in one layout. States follow recording order, so command
 * buffers are committed in the order they were begun, and a texture is
 * recorded only into the newest command buffer that has used it: once one
 * begun later has recorded a use of it, an earlier one still open must not
 * (its barriers would start from the later one's state). Breaking either
 * rule logs and counts a bug.
 *
 * Buffers. Within a command buffer, a GPU write before a read, or any access
 * before a write, gets one global barrier. At the commit, one more barrier
 * from everything still pending to all later commands and the host, so the
 * next command buffers and the host see the writes, and a later write waits
 * for the reads.
 *
 * The prologue. Each command buffer is two: a prologue, submitted first, and
 * the body. vkh_tex_replace records its staged copy into the prologue, so the
 * new pixels are there before anything the body draws, as Metal's
 * replaceRegion. A texture the body already uses is put back in the layout
 * the body found it in; a fresh texture first used by a body gets its first
 * layout (GENERAL) in the prologue, so a later replace in the same command
 * buffer cannot be lost to a transition from UNDEFINED.
 *
 * The ring. vkh_transient takes from one host-visible buffer, at offsets that
 * only grow (64-bit, taken modulo its size). What a command buffer took is
 * reused once it is done; a request waits for the oldest command buffer in
 * its way, or gets a buffer of its own when the way is blocked by data not
 * yet committed.
 */
#include "vkh.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VKH_MAX_BINDINGS 8
#define VKH_MAX_PUSH 256
#define VKH_LOG(...) fprintf(stderr, "[vkh] " __VA_ARGS__)

#define WRITE_ACCESS (VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | \
                      VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | \
                      VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_HOST_WRITE_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT)
#define SHADER_STAGES (VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | \
                       VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT)

struct vkh_tex {
    VkImage img;
    VkImageView view;
    VkDeviceMemory mem;
    VkFormat fmt;
    int w, h, levels, layers;
    unsigned usage;                     /* VKH_TEX_* */
    VkImageAspectFlags aspect;
    /* the tracked state */
    VkImageLayout layout;
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 access;
    int use;                            /* VKH_USE_*, 0 for none yet */
    /* the state the body of command buffer touch_serial found it in */
    uint64_t touch_serial;
    uint64_t last_serial;               /* the newest command buffer that recorded a use of it */
    VkImageLayout entry_layout;
    VkPipelineStageFlags2 entry_stage;
    VkAccessFlags2 entry_access;
    struct vkh_tex *prev, *next;        /* every live texture */
};

struct vkh_buf {
    VkBuffer buf;
    VkDeviceMemory mem;
    VkMemoryPropertyFlags flags;
    size_t n;
    void *map;
    struct vkh_buf *prev, *next;        /* every live buffer */
};

struct vkh_pipe {
    VkPipeline pipe;
    VkPipelineLayout layout;
    VkDescriptorSetLayout dsl;
    VkPipelineBindPoint bp;
    VkShaderStageFlags push_stages;
    uint32_t push_bytes;
    int nbindings;
    VkDescriptorType types[VKH_MAX_BINDINGS];
    struct vkh_pipe *next;
};

typedef struct { void (*fn)(void *); void *arg; } vkh_cb_t;
typedef struct { vkh_tex_t *t; VkSampler s; VkBuffer b; VkDeviceSize off, n; int set, checked; } vkh_bind_t;

enum { CMD_FREE, CMD_OPEN, CMD_COMMITTED };

struct vkh_cmd {
    VkCommandBuffer pro, body;
    int state, pro_open, refs, polled;
    uint64_t serial;                    /* begin order */
    uint64_t value;                     /* the timeline value its commit signals; 0 before */
    int in_pass, pass_w, pass_h;
    vkh_pipe_t *pipe;
    vkh_bind_t bind[VKH_MAX_BINDINGS];
    int desc_dirty;
    uint8_t push[VKH_MAX_PUSH];
    int push_dirty;
    /* buffer accesses since the last global barrier */
    VkPipelineStageFlags2 bw_stage, br_stage;
    VkAccessFlags2 bw_access;
    uint64_t ring_lo;                   /* its first ring offset, or UINT64_MAX */
    vkh_cb_t *cbs; int ncb, cbcap;
    vkh_buf_t **own; int nown, owncap;  /* transient buffers of its own */
    struct vkh_cmd *next;               /* in flight, or free */
    struct vkh_cmd *all_next;           /* every command buffer made, for vkh_shutdown */
};

typedef struct vkh_dead {
    uint64_t value;                     /* free once the timeline reaches it */
    vkh_tex_t *t;
    vkh_buf_t *b;
    struct vkh_dead *next;
} vkh_dead_t;

static struct {
    int up;
    vkh_dev_t d;
    VkPhysicalDeviceMemoryProperties mem;
    int aniso;                          /* samplerAnisotropy enabled */
    VkCommandPool pool;
    VkSemaphore timeline;
    uint64_t last_value, done_value, serial;
    int open;                           /* command buffers begun, not yet committed */
    vkh_cmd_t *flight_head, *flight_tail, *free_cmds, *all_cmds, *open_list[64];
    int nopen_list;
    vkh_dead_t *dead_head, *dead_tail;
    vkh_tex_t *texs;
    vkh_buf_t *bufs;
    vkh_pipe_t *pipes;
    struct { VkFilter f; VkSamplerAddressMode a; float aniso; int mips; VkSampler s; } samplers[32];
    int nsamplers;
    struct { vkh_buf_t *buf; uint8_t *map; uint64_t head; } ring;
    VkPipelineCache cache;
    char cache_path[1024];
    unsigned bugs;
    int polling;
} g;

static void bug(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void bug(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fputs("[vkh] ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
    g.bugs++;
}

unsigned vkh_bugs(void) { return g.bugs; }
const vkh_dev_t *vkh_dev(void) { return g.up ? &g.d : NULL; }

/* ---------------------------------------------------------------- formats */

static const char *fmt_name(VkFormat f)
{
    switch (f) {
    case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case VK_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case VK_FORMAT_R8_UINT: return "R8_UINT";
    case VK_FORMAT_R8_UNORM: return "R8_UNORM";
    case VK_FORMAT_R16_UINT: return "R16_UINT";
    case VK_FORMAT_R32_UINT: return "R32_UINT";
    case VK_FORMAT_R32_SFLOAT: return "R32_SFLOAT";
    case VK_FORMAT_R16G16B16A16_SFLOAT: return "R16G16B16A16_SFLOAT";
    case VK_FORMAT_D32_SFLOAT: return "D32_SFLOAT";
    default: return "format";
    }
}

/* Bytes per texel of the formats vkh_tex_replace and the copies take; 0 for any other. */
static size_t fmt_bytes(VkFormat f)
{
    switch (f) {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8_UNORM: return 1;
    case VK_FORMAT_R16_UINT: case VK_FORMAT_R5G6B5_UNORM_PACK16: case VK_FORMAT_R16_SFLOAT: return 2;
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_R32_UINT:
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_D32_SFLOAT: return 4;
    case VK_FORMAT_R16G16B16A16_SFLOAT: case VK_FORMAT_R32G32_SFLOAT: return 8;
    case VK_FORMAT_R32G32B32A32_SFLOAT: return 16;
    default: return 0;
    }
}

static int fmt_is_depth(VkFormat f)
{
    return f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D16_UNORM || f == VK_FORMAT_D24_UNORM_S8_UINT ||
           f == VK_FORMAT_D32_SFLOAT_S8_UINT || f == VK_FORMAT_X8_D24_UNORM_PACK32;
}

/* ---------------------------------------------------------------- memory */

static int find_memory(uint32_t bits, VkMemoryPropertyFlags need, VkMemoryPropertyFlags prefer, uint32_t *out)
{
    for (int pass = 0; pass < 2; pass++) {
        VkMemoryPropertyFlags want = pass == 0 ? need | prefer : need;
        for (uint32_t i = 0; i < g.mem.memoryTypeCount; i++)
            if ((bits & (1u << i)) && (g.mem.memoryTypes[i].propertyFlags & want) == want) {
                *out = i;
                return 0;
            }
    }
    return -1;
}

static VkDeviceMemory alloc_memory(VkMemoryRequirements r, VkMemoryPropertyFlags need, VkMemoryPropertyFlags prefer,
                                   VkMemoryPropertyFlags *got)
{
    uint32_t type;
    if (find_memory(r.memoryTypeBits, need, prefer, &type) != 0) return VK_NULL_HANDLE;
    VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                .allocationSize = r.size, .memoryTypeIndex = type };
    VkDeviceMemory m = VK_NULL_HANDLE;
    if (vkAllocateMemory(g.d.dev, &ai, NULL, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    if (got) *got = g.mem.memoryTypes[type].propertyFlags;
    return m;
}

/* ---------------------------------------------------------------- buffers */

vkh_buf_t *vkh_buf_new(size_t n, VkBufferUsageFlags usage, int host)
{
    if (!g.up || n == 0) return NULL;
    vkh_buf_t *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    VkBufferCreateInfo bi = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = n, .usage = usage,
                              .sharingMode = VK_SHARING_MODE_EXCLUSIVE };
    if (vkCreateBuffer(g.d.dev, &bi, NULL, &b->buf) != VK_SUCCESS) {
        VKH_LOG("vkCreateBuffer of %zu bytes failed\n", n);
        free(b);
        return NULL;
    }
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(g.d.dev, b->buf, &r);
    VkMemoryPropertyFlags need, prefer = 0;
    if (host == VKH_HOST_READ)
        need = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT |
               VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
    else if (host == VKH_HOST_WRITE)
        need = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
        prefer = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    else
        need = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    b->mem = alloc_memory(r, need, prefer, &b->flags);
    if (!b->mem || vkBindBufferMemory(g.d.dev, b->buf, b->mem, 0) != VK_SUCCESS ||
        (host != VKH_DEVICE && vkMapMemory(g.d.dev, b->mem, 0, VK_WHOLE_SIZE, 0, &b->map) != VK_SUCCESS)) {
        VKH_LOG("no memory for a buffer of %zu bytes (%s)\n", n,
                host == VKH_HOST_READ ? "host visible, coherent and cached" :
                host == VKH_HOST_WRITE ? "host visible and coherent" : "device local");
        if (b->mem) vkFreeMemory(g.d.dev, b->mem, NULL);
        vkDestroyBuffer(g.d.dev, b->buf, NULL);
        free(b);
        return NULL;
    }
    b->n = n;
    b->next = g.bufs;
    if (g.bufs) g.bufs->prev = b;
    g.bufs = b;
    return b;
}

void *vkh_buf_map(vkh_buf_t *b) { return b ? b->map : NULL; }
VkBuffer vkh_buf_handle(const vkh_buf_t *b) { return b ? b->buf : VK_NULL_HANDLE; }
VkMemoryPropertyFlags vkh_buf_memflags(const vkh_buf_t *b) { return b ? b->flags : 0; }

static void buf_destroy(vkh_buf_t *b)
{
    if (b->prev) b->prev->next = b->next; else g.bufs = b->next;
    if (b->next) b->next->prev = b->prev;
    if (b->map) vkUnmapMemory(g.d.dev, b->mem);
    vkDestroyBuffer(g.d.dev, b->buf, NULL);
    vkFreeMemory(g.d.dev, b->mem, NULL);
    free(b);
}

/* ---------------------------------------------------------------- the timeline */

static uint64_t timeline_now(void)
{
    uint64_t v = g.done_value;
    if (vkGetSemaphoreCounterValue(g.d.dev, g.timeline, &v) == VK_SUCCESS && v > g.done_value) g.done_value = v;
    return g.done_value;
}

static void timeline_wait(uint64_t value)
{
    if (value <= g.done_value) return;
    VkSemaphoreWaitInfo wi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1,
                               .pSemaphores = &g.timeline, .pValues = &value };
    VkResult r = vkWaitSemaphores(g.d.dev, &wi, UINT64_MAX);
    if (r != VK_SUCCESS) VKH_LOG("vkWaitSemaphores for %llu failed (%d)\n", (unsigned long long)value, (int)r);
    timeline_now();
}

/* Released objects wait for every command buffer that might use them: those committed so far and
 * those still open, which take the next values. */
static void defer_free(vkh_tex_t *t, vkh_buf_t *b)
{
    vkh_dead_t *d = calloc(1, sizeof *d);
    if (!d) {                                    /* no memory to wait with: wait now */
        vkDeviceWaitIdle(g.d.dev);
        if (t) {
            if (t->prev) t->prev->next = t->next; else g.texs = t->next;
            if (t->next) t->next->prev = t->prev;
            vkDestroyImageView(g.d.dev, t->view, NULL);
            vkDestroyImage(g.d.dev, t->img, NULL);
            vkFreeMemory(g.d.dev, t->mem, NULL);
            free(t);
        }
        if (b) buf_destroy(b);
        return;
    }
    d->value = g.last_value + (uint64_t)g.open;
    d->t = t, d->b = b;
    if (g.dead_tail) g.dead_tail->next = d; else g.dead_head = d;
    g.dead_tail = d;
}

static void tex_destroy(vkh_tex_t *t)
{
    if (t->prev) t->prev->next = t->next; else g.texs = t->next;
    if (t->next) t->next->prev = t->prev;
    vkDestroyImageView(g.d.dev, t->view, NULL);
    vkDestroyImage(g.d.dev, t->img, NULL);
    vkFreeMemory(g.d.dev, t->mem, NULL);
    free(t);
}

static void free_dead(int all)
{
    vkh_dead_t **pp = &g.dead_head, *last = NULL;
    while (*pp) {
        vkh_dead_t *d = *pp;
        if (all || d->value <= g.done_value) {
            *pp = d->next;
            if (d->t) tex_destroy(d->t);
            if (d->b) buf_destroy(d->b);
            free(d);
        } else {
            last = d;
            pp = &d->next;
        }
    }
    g.dead_tail = last;
}

void vkh_buf_release(vkh_buf_t *b)
{
    if (b) defer_free(NULL, b);
}

/* ---------------------------------------------------------------- command buffers */

static void cmd_recycle(vkh_cmd_t *c)
{
    vkResetCommandBuffer(c->pro, 0);
    vkResetCommandBuffer(c->body, 0);
    c->state = CMD_FREE;
    c->next = g.free_cmds;
    g.free_cmds = c;
}

vkh_cmd_t *vkh_cmd_begin(void)
{
    if (!g.up) return NULL;
    if (g.nopen_list == (int)(sizeof g.open_list / sizeof g.open_list[0])) {
        bug("vkh_cmd_begin: %d command buffers open at once", g.nopen_list);
        return NULL;
    }
    vkh_cmd_t *c = g.free_cmds;
    if (c) {
        g.free_cmds = c->next;
    } else {
        c = calloc(1, sizeof *c);
        if (!c) return NULL;
        VkCommandBuffer two[2];
        VkCommandBufferAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                           .commandPool = g.pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
                                           .commandBufferCount = 2 };
        if (vkAllocateCommandBuffers(g.d.dev, &ai, two) != VK_SUCCESS) {
            VKH_LOG("vkAllocateCommandBuffers failed\n");
            free(c);
            return NULL;
        }
        c->pro = two[0], c->body = two[1];
        c->all_next = g.all_cmds;
        g.all_cmds = c;
    }
    VkCommandBuffer pro = c->pro, body = c->body;
    vkh_cb_t *cbs = c->cbs;
    int cbcap = c->cbcap;
    vkh_buf_t **own = c->own;
    int owncap = c->owncap;
    vkh_cmd_t *all_next = c->all_next;
    memset(c, 0, sizeof *c);
    c->pro = pro, c->body = body, c->cbs = cbs, c->cbcap = cbcap, c->own = own, c->owncap = owncap;
    c->all_next = all_next;
    c->state = CMD_OPEN;
    c->refs = 1;                                 /* the helper's, until vkh_poll sees it done */
    c->serial = ++g.serial;
    c->ring_lo = UINT64_MAX;
    VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(c->body, &bi);
    g.open++;
    g.open_list[g.nopen_list++] = c;
    return c;
}

static VkCommandBuffer prologue(vkh_cmd_t *c)
{
    if (!c->pro_open) {
        VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
        vkBeginCommandBuffer(c->pro, &bi);
        c->pro_open = 1;
    }
    return c->pro;
}

static void image_barrier(VkCommandBuffer cb, vkh_tex_t *t, VkImageLayout from, VkImageLayout to,
                          VkPipelineStageFlags2 src_stage, VkAccessFlags2 src_access,
                          VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst_access,
                          uint32_t level, uint32_t nlevels)
{
    VkImageMemoryBarrier2 b = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
        .srcStageMask = src_stage ? src_stage : VK_PIPELINE_STAGE_2_NONE, .srcAccessMask = src_access,
        .dstStageMask = dst_stage, .dstAccessMask = dst_access,
        .oldLayout = from, .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = t->img,
        .subresourceRange = { t->aspect, level, nlevels, 0, (uint32_t)t->layers },
    };
    VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1,
                            .pImageMemoryBarriers = &b };
    vkCmdPipelineBarrier2(cb, &di);
}

/* c records a use of t (its body or its prologue): never after a command buffer begun later did. */
static void recorder(vkh_cmd_t *c, vkh_tex_t *t)
{
    if (c->serial < t->last_serial) {
        bug("a %s %dx%d recorded into command buffer %llu after %llu, begun later, used it", fmt_name(t->fmt),
            t->w, t->h, (unsigned long long)c->serial, (unsigned long long)t->last_serial);
        return;
    }
    t->last_serial = c->serial;
}

/* The body of c uses t: the first time in c, note the state it was found in (a fresh texture
 * gets its first layout in the prologue). */
static void touch(vkh_cmd_t *c, vkh_tex_t *t)
{
    recorder(c, t);
    if (t->touch_serial == c->serial) return;
    t->touch_serial = c->serial;
    if (t->layout == VK_IMAGE_LAYOUT_UNDEFINED) {
        image_barrier(prologue(c), t, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                      VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, 0, VK_REMAINING_MIP_LEVELS);
        t->layout = VK_IMAGE_LAYOUT_GENERAL;
        t->stage = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        t->access = 0;
        t->use = 0;
    }
    t->entry_layout = t->layout;
    t->entry_stage = t->stage;
    t->entry_access = t->access;
}

typedef struct { VkImageLayout layout; VkPipelineStageFlags2 stage; VkAccessFlags2 access; } use_t;

static use_t use_info(const vkh_tex_t *t, int use)
{
    int depth = t->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    switch (use) {
    case VKH_USE_ATTACH:
        if (depth)
            return (use_t){ VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT };
        return (use_t){ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT };
    case VKH_USE_SAMPLED:
        return (use_t){ VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, SHADER_STAGES, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT };
    case VKH_USE_STORAGE_R:
        return (use_t){ VK_IMAGE_LAYOUT_GENERAL, SHADER_STAGES, VK_ACCESS_2_SHADER_STORAGE_READ_BIT };
    case VKH_USE_STORAGE_W:
        return (use_t){ VK_IMAGE_LAYOUT_GENERAL, SHADER_STAGES,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT };
    case VKH_USE_COPY_SRC:
        return (use_t){ VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT };
    default:
        return (use_t){ VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT };
    }
}

/* Records, into c's body (outside a pass), the barrier t needs for `use`. */
static void barrier_to(vkh_cmd_t *c, vkh_tex_t *t, int use)
{
    touch(c, t);
    use_t u = use_info(t, use);
    if (t->layout == u.layout && !(t->access & WRITE_ACCESS) && !(u.access & WRITE_ACCESS)) {
        t->stage |= u.stage;                     /* a read after reads: none needed */
        t->access |= u.access;
        t->use = use;
        return;
    }
    image_barrier(c->body, t, t->layout, u.layout, t->stage, t->access & WRITE_ACCESS, u.stage, u.access,
                  0, VK_REMAINING_MIP_LEVELS);
    t->layout = u.layout, t->stage = u.stage, t->access = u.access, t->use = use;
}

void vkh_use(vkh_cmd_t *c, vkh_tex_t *t, int use)
{
    if (!c || !t) return;
    if (c->in_pass) {
        bug("vkh_use of a %s %dx%d inside a pass (barriers go before vkh_pass_begin)", fmt_name(t->fmt), t->w, t->h);
        return;
    }
    if (use < VKH_USE_ATTACH || use > VKH_USE_COPY_DST) {
        bug("vkh_use: no use %d", use);
        return;
    }
    barrier_to(c, t, use);
}

/* Buffer hazards: a GPU write since the last global barrier before a read, or any access before
 * a write, gets one barrier. */
static void buf_access(vkh_cmd_t *c, VkPipelineStageFlags2 stage, int reads, int writes, VkAccessFlags2 waccess)
{
    if ((writes && (c->bw_stage | c->br_stage)) || (reads && c->bw_stage)) {
        VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                                .srcStageMask = c->bw_stage | c->br_stage, .srcAccessMask = c->bw_access,
                                .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
        VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1,
                                .pMemoryBarriers = &mb };
        vkCmdPipelineBarrier2(c->body, &di);
        c->bw_stage = c->br_stage = 0;
        c->bw_access = 0;
    }
    if (writes) c->bw_stage |= stage, c->bw_access |= waccess;
    if (reads) c->br_stage |= stage;
}

void vkh_commit(vkh_cmd_t *c)
{
    if (!c || c->state != CMD_OPEN) {
        bug("vkh_commit of a command buffer that is not open");
        return;
    }
    if (c->in_pass) {
        bug("vkh_commit inside a pass: the pass ended here");
        vkh_pass_end(c);
    }
    /* Begin order: an earlier command buffer still open would see states recorded after it. */
    for (int i = 0; i < g.nopen_list; i++)
        if (g.open_list[i] != c && g.open_list[i]->serial < c->serial) {
            bug("command buffer %llu committed before %llu, begun earlier", (unsigned long long)c->serial,
                (unsigned long long)g.open_list[i]->serial);
            break;
        }
    for (int i = 0; i < g.nopen_list; i++)
        if (g.open_list[i] == c) {
            g.open_list[i] = g.open_list[--g.nopen_list];
            break;
        }
    if (c->bw_stage | c->br_stage) {             /* buffer accesses, for later commands and the host */
        VkMemoryBarrier2 mb = { .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                                .srcStageMask = c->bw_stage | c->br_stage, .srcAccessMask = c->bw_access,
                                .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                                .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT |
                                                 VK_ACCESS_2_HOST_READ_BIT };
        VkDependencyInfo di = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1,
                                .pMemoryBarriers = &mb };
        vkCmdPipelineBarrier2(c->body, &di);
    }
    vkEndCommandBuffer(c->body);
    if (c->pro_open) vkEndCommandBuffer(c->pro);
    c->value = ++g.last_value;
    c->state = CMD_COMMITTED;
    g.open--;
    VkCommandBufferSubmitInfo cbs[2] = {
        { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = c->pro },
        { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = c->body },
    };
    VkSemaphoreSubmitInfo sig = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = g.timeline,
                                  .value = c->value, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT };
    VkSubmitInfo2 si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
                         .commandBufferInfoCount = c->pro_open ? 2u : 1u,
                         .pCommandBufferInfos = c->pro_open ? cbs : cbs + 1,
                         .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &sig };
    VkResult r = vkQueueSubmit2(g.d.queue, 1, &si, VK_NULL_HANDLE);
    if (r != VK_SUCCESS) {
        /* Nothing will signal it: the host does, so no one waits for ever. */
        bug("vkQueueSubmit2 failed (%d): command buffer %llu dropped", (int)r, (unsigned long long)c->serial);
        vkDeviceWaitIdle(g.d.dev);
        VkSemaphoreSignalInfo s = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO, .semaphore = g.timeline,
                                    .value = c->value };
        vkSignalSemaphore(g.d.dev, &s);
    }
    c->next = NULL;
    if (g.flight_tail) g.flight_tail->next = c; else g.flight_head = c;
    g.flight_tail = c;
}

void vkh_wait(vkh_cmd_t *c)
{
    if (!c || c->state != CMD_COMMITTED) {
        bug("vkh_wait on a command buffer not committed");
        return;
    }
    timeline_wait(c->value);
}

int vkh_done(const vkh_cmd_t *c)
{
    if (!c || c->state != CMD_COMMITTED) return 0;
    return c->value <= g.done_value || c->value <= timeline_now();
}

void vkh_on_done(vkh_cmd_t *c, void (*fn)(void *), void *arg)
{
    if (!c || !fn) return;
    if (c->ncb == c->cbcap) {
        int cap = c->cbcap ? c->cbcap * 2 : 4;
        vkh_cb_t *n = realloc(c->cbs, (size_t)cap * sizeof *n);
        if (!n) {
            bug("no memory for a completion handler");
            return;
        }
        c->cbs = n, c->cbcap = cap;
    }
    c->cbs[c->ncb++] = (vkh_cb_t){ fn, arg };
}

void vkh_poll(void)
{
    if (!g.up || g.polling) return;
    g.polling = 1;
    timeline_now();
    while (g.flight_head && g.flight_head->value <= g.done_value) {
        vkh_cmd_t *c = g.flight_head;
        g.flight_head = c->next;
        if (!g.flight_head) g.flight_tail = NULL;
        for (int i = 0; i < c->ncb; i++) c->cbs[i].fn(c->cbs[i].arg);
        c->ncb = 0;
        for (int i = 0; i < c->nown; i++) buf_destroy(c->own[i]);
        c->nown = 0;
        c->ring_lo = UINT64_MAX;
        c->polled = 1;
        if (--c->refs == 0) cmd_recycle(c);
        else c->next = NULL;
    }
    free_dead(0);
    g.polling = 0;
}

vkh_cmd_t *vkh_cmd_retain(vkh_cmd_t *c)
{
    if (c) c->refs++;
    return c;
}

void vkh_cmd_release(vkh_cmd_t *c)
{
    if (!c || c->state == CMD_FREE) return;
    /* The helper's own reference goes in vkh_poll, never here. */
    if (c->refs <= 1 && !c->polled) {
        bug("vkh_cmd_release of command buffer %llu, never retained", (unsigned long long)c->serial);
        return;
    }
    if (--c->refs == 0) cmd_recycle(c);
}

VkCommandBuffer vkh_cmd_vk(vkh_cmd_t *c) { return c ? c->body : VK_NULL_HANDLE; }

/* ---------------------------------------------------------------- the ring */

/* The lowest ring offset still in use: open command buffers' and those in flight not done. */
static int ring_low(uint64_t *lo, vkh_cmd_t **oldest)
{
    int any = 0;
    *lo = UINT64_MAX;
    *oldest = NULL;
    for (int i = 0; i < g.nopen_list; i++)
        if (g.open_list[i]->ring_lo != UINT64_MAX && g.open_list[i]->ring_lo < *lo)
            *lo = g.open_list[i]->ring_lo, *oldest = NULL, any = 1;
    for (vkh_cmd_t *c = g.flight_head; c; c = c->next)
        if (c->ring_lo != UINT64_MAX && c->value > g.done_value && c->ring_lo < *lo)
            *lo = c->ring_lo, *oldest = c, any = 1;
    return any;
}

void *vkh_transient(vkh_cmd_t *c, size_t n, size_t align, VkBuffer *buf, VkDeviceSize *off)
{
    if (!c || c->state != CMD_OPEN || n == 0) return NULL;
    if (align < 4) align = 4;
    if (align & (align - 1)) {
        bug("vkh_transient: alignment %zu is not a power of two", align);
        return NULL;
    }
    const uint64_t size = VKH_RING_BYTES;
    if (n <= size) {
        for (int tries = 0; tries < 1024; tries++) {
            uint64_t pos = (g.ring.head + align - 1) & ~(uint64_t)(align - 1);
            if (pos % size + n > size) pos = (pos / size + 1) * size;   /* never across the end */
            uint64_t lo;
            vkh_cmd_t *oldest;
            /* First against the done value already seen: it only lags the GPU, so a command buffer it
             * counts as running may be done, never the reverse, and lo can only be too low. A fit here
             * is a fit. Only a miss asks the timeline (a kernel call) and looks again. */
            int fits = !ring_low(&lo, &oldest) || pos + n - lo <= size;
            if (!fits && oldest) {
                timeline_now();
                fits = !ring_low(&lo, &oldest) || pos + n - lo <= size;
            }
            if (fits) {
                if (c->ring_lo == UINT64_MAX) c->ring_lo = pos;
                g.ring.head = pos + n;
                *buf = vkh_buf_handle(g.ring.buf);
                *off = pos % size;
                return g.ring.map + pos % size;
            }
            if (!oldest) break;                  /* blocked by data not committed yet */
            timeline_wait(oldest->value);
        }
    }
    /* A buffer of its own, released when c is done. */
    if (c->nown == c->owncap) {
        int cap = c->owncap ? c->owncap * 2 : 4;
        vkh_buf_t **o = realloc(c->own, (size_t)cap * sizeof *o);
        if (!o) return NULL;
        c->own = o, c->owncap = cap;
    }
    vkh_buf_t *b = vkh_buf_new(n, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                   VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                   VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKH_HOST_WRITE);
    if (!b) return NULL;
    c->own[c->nown++] = b;
    *buf = b->buf;
    *off = 0;
    return b->map;
}

/* ---------------------------------------------------------------- textures */

vkh_tex_t *vkh_tex_new_array(VkFormat f, int w, int h, int layers, int levels, unsigned usage)
{
    if (!g.up || w <= 0 || h <= 0 || layers <= 0) return NULL;
    int full = 1;
    for (int m = w > h ? w : h; m > 1; m >>= 1) full++;
    if (levels <= 0 || levels > full) levels = full;
    int depth = fmt_is_depth(f);
    VkImageUsageFlags iu = 0;
    VkFormatFeatureFlags need = 0;
    if (usage & VKH_TEX_SAMPLED)
        iu |= VK_IMAGE_USAGE_SAMPLED_BIT, need |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if (usage & VKH_TEX_STORAGE)
        iu |= VK_IMAGE_USAGE_STORAGE_BIT, need |= VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
    if (usage & VKH_TEX_ATTACHMENT) {
        iu |= depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        need |= depth ? VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT;
    }
    if ((usage & VKH_TEX_TRANSIENT) && (usage & VKH_TEX_ATTACHMENT) && !(usage & ~(VKH_TEX_ATTACHMENT | VKH_TEX_TRANSIENT)))
        iu |= VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
    else {
        if (usage & (VKH_TEX_TRANSFER | VKH_TEX_SAMPLED)) iu |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (usage & VKH_TEX_TRANSFER) iu |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (levels > 1) iu |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (iu & (VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT))
            need |= VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if (levels > 1) need |= VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    }
    VkFormatProperties fp;
    vkGetPhysicalDeviceFormatProperties(g.d.phys, f, &fp);
    if ((fp.optimalTilingFeatures & need) != need) {
        VKH_LOG("%s cannot be used so (features 0x%x, needed 0x%x)\n", fmt_name(f),
                (unsigned)fp.optimalTilingFeatures, (unsigned)need);
        return NULL;
    }
    vkh_tex_t *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->fmt = f, t->w = w, t->h = h, t->levels = levels, t->layers = layers, t->usage = usage;
    t->aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    t->layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkImageCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
                              .format = f, .extent = { (uint32_t)w, (uint32_t)h, 1 }, .mipLevels = (uint32_t)levels,
                              .arrayLayers = (uint32_t)layers, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
                              .usage = iu, .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                              .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
    if (vkCreateImage(g.d.dev, &ici, NULL, &t->img) != VK_SUCCESS) {
        VKH_LOG("vkCreateImage %s %dx%dx%d failed\n", fmt_name(f), w, h, layers);
        free(t);
        return NULL;
    }
    VkMemoryRequirements r;
    vkGetImageMemoryRequirements(g.d.dev, t->img, &r);
    t->mem = alloc_memory(r, (iu & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) ? 0 : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                          (iu & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT) ? VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT : 0,
                          NULL);
    VkImageViewCreateInfo vi = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = t->img,
                                 .viewType = layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .format = f,
                                 .subresourceRange = { t->aspect, 0, (uint32_t)levels, 0, (uint32_t)layers } };
    if (!t->mem || vkBindImageMemory(g.d.dev, t->img, t->mem, 0) != VK_SUCCESS ||
        vkCreateImageView(g.d.dev, &vi, NULL, &t->view) != VK_SUCCESS) {
        VKH_LOG("no memory or view for %s %dx%dx%d (%llu bytes)\n", fmt_name(f), w, h, layers, (unsigned long long)r.size);
        if (t->mem) vkFreeMemory(g.d.dev, t->mem, NULL);
        vkDestroyImage(g.d.dev, t->img, NULL);
        free(t);
        return NULL;
    }
    t->next = g.texs;
    if (g.texs) g.texs->prev = t;
    g.texs = t;
    return t;
}

vkh_tex_t *vkh_tex_new(VkFormat f, int w, int h, int levels, unsigned usage)
{
    return vkh_tex_new_array(f, w, h, 1, levels, usage);
}

void vkh_tex_release(vkh_tex_t *t)
{
    if (t) defer_free(t, NULL);
}

int vkh_tex_w(const vkh_tex_t *t) { return t ? t->w : 0; }
int vkh_tex_h(const vkh_tex_t *t) { return t ? t->h : 0; }
VkFormat vkh_tex_format(const vkh_tex_t *t) { return t ? t->fmt : VK_FORMAT_UNDEFINED; }

int vkh_tex_replace_level(vkh_cmd_t *c, vkh_tex_t *t, int layer, int level, int x, int y, int w, int h, const void *px, size_t row_bytes)
{
    if (!c || !t || c->state != CMD_OPEN || !px) return -1;
    if (layer < 0 || layer >= t->layers || level < 0 || level >= t->levels) {
        bug("vkh_tex_replace_level: layer %d/%d level %d/%d out of range", layer, t->layers, level, t->levels);
        return -1;
    }
    int mw = t->w >> level; if (mw < 1) mw = 1;
    int mh = t->h >> level; if (mh < 1) mh = 1;
    size_t bpp = fmt_bytes(t->fmt);
    if (!bpp || t->aspect != VK_IMAGE_ASPECT_COLOR_BIT || !(t->usage & (VKH_TEX_SAMPLED | VKH_TEX_TRANSFER)) ||
        (t->usage & VKH_TEX_TRANSIENT)) {
        bug("vkh_tex_replace: a %s %dx%d it cannot write (format or usage)", fmt_name(t->fmt), t->w, t->h);
        return -1;
    }
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > mw || y + h > mh || row_bytes < (size_t)w * bpp) {
        bug("vkh_tex_replace: region %d,%d %dx%d (rows of %zu bytes) outside %s %dx%d", x, y, w, h, row_bytes,
            fmt_name(t->fmt), mw, mh);
        return -1;
    }
    size_t row = (size_t)w * bpp;
    VkBuffer sb;
    VkDeviceSize soff;
    uint8_t *dst = vkh_transient(c, row * (size_t)h, 16, &sb, &soff);
    if (!dst) return -1;
    for (int r = 0; r < h; r++) memcpy(dst + (size_t)r * row, (const uint8_t *)px + (size_t)r * row_bytes, row);
    recorder(c, t);
    VkCommandBuffer cb = prologue(c);
    VkImageLayout back;
    VkPipelineStageFlags2 from_stage;
    VkAccessFlags2 from_access;
    VkImageLayout from;
    int touched = t->touch_serial == c->serial;
    if (touched) {                               /* the body found it so: it goes back so */
        from = back = t->entry_layout;
        from_stage = t->entry_stage, from_access = t->entry_access;
    } else {
        from = t->layout;
        from_stage = t->stage, from_access = t->access;
        back = (t->usage & VKH_TEX_SAMPLED) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    }
    image_barrier(cb, t, from, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, from_stage, from_access & WRITE_ACCESS,
                  VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0, VK_REMAINING_MIP_LEVELS);
    VkBufferImageCopy region = { .bufferOffset = soff, .imageSubresource = { t->aspect, (uint32_t)level, (uint32_t)layer, 1 },
                                 .imageOffset = { x, y, 0 }, .imageExtent = { (uint32_t)w, (uint32_t)h, 1 } };
    vkCmdCopyBufferToImage(cb, sb, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    if (touched) {
        image_barrier(cb, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, back, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                      VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                      VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, 0, VK_REMAINING_MIP_LEVELS);
    } else if (back == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        use_t u = use_info(t, VKH_USE_SAMPLED);
        image_barrier(cb, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, back, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                      VK_ACCESS_2_TRANSFER_WRITE_BIT, u.stage, u.access, 0, VK_REMAINING_MIP_LEVELS);
        t->layout = back, t->stage = u.stage, t->access = u.access, t->use = VKH_USE_SAMPLED;
    } else {
        t->layout = back, t->stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        t->access = VK_ACCESS_2_TRANSFER_WRITE_BIT, t->use = VKH_USE_COPY_DST;
    }
    return 0;
}

int vkh_tex_replace_layer(vkh_cmd_t *c, vkh_tex_t *t, int layer, int x, int y, int w, int h, const void *px, size_t row_bytes)
{
    return vkh_tex_replace_level(c, t, layer, 0, x, y, w, h, px, row_bytes);
}

int vkh_tex_replace(vkh_cmd_t *c, vkh_tex_t *t, int x, int y, int w, int h, const void *px, size_t row_bytes)
{
    return vkh_tex_replace_level(c, t, 0, 0, x, y, w, h, px, row_bytes);
}

int vkh_tex_replace_all_layers(vkh_cmd_t *c, vkh_tex_t *t, const void *px, size_t total_bytes)
{
    if (!c || !t || c->state != CMD_OPEN || !px) return -1;
    size_t bpp = fmt_bytes(t->fmt);
    size_t need = (size_t)t->w * (size_t)t->h * bpp * (size_t)t->layers;
    if (!bpp || total_bytes < need) return -1;
    VkBuffer sb;
    VkDeviceSize soff;
    void *dst = vkh_transient(c, need, 16, &sb, &soff);
    if (!dst) return -1;
    memcpy(dst, px, need);
    recorder(c, t);
    VkCommandBuffer cb = prologue(c);
    VkImageLayout back = (t->usage & VKH_TEX_SAMPLED) ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    image_barrier(cb, t, t->layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, t->stage, t->access & WRITE_ACCESS,
                  VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, 0, VK_REMAINING_MIP_LEVELS);
    VkBufferImageCopy region = { .bufferOffset = soff, .imageSubresource = { t->aspect, 0, 0, (uint32_t)t->layers },
                                 .imageOffset = { 0, 0, 0 }, .imageExtent = { (uint32_t)t->w, (uint32_t)t->h, 1 } };
    vkCmdCopyBufferToImage(cb, sb, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    if (back == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        use_t u = use_info(t, VKH_USE_SAMPLED);
        image_barrier(cb, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, back, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                      VK_ACCESS_2_TRANSFER_WRITE_BIT, u.stage, u.access, 0, VK_REMAINING_MIP_LEVELS);
        t->layout = back, t->stage = u.stage, t->access = u.access, t->use = VKH_USE_SAMPLED;
    } else {
        t->layout = back, t->stage = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
        t->access = VK_ACCESS_2_TRANSFER_WRITE_BIT, t->use = VKH_USE_COPY_DST;
    }
    return 0;
}

void vkh_tex_mipmaps(vkh_cmd_t *c, vkh_tex_t *t)
{
    if (!c || !t || t->levels < 2) return;
    if (c->in_pass) {
        bug("vkh_tex_mipmaps inside a pass");
        return;
    }
    barrier_to(c, t, VKH_USE_COPY_DST);          /* every level */
    int w = t->w, h = t->h;
    for (int i = 1; i < t->levels; i++) {
        image_barrier(c->body, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, (uint32_t)i - 1, 1);
        int nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
        VkImageBlit b = { .srcSubresource = { t->aspect, (uint32_t)i - 1, 0, (uint32_t)t->layers },
                          .srcOffsets = { { 0, 0, 0 }, { w, h, 1 } },
                          .dstSubresource = { t->aspect, (uint32_t)i, 0, (uint32_t)t->layers },
                          .dstOffsets = { { 0, 0, 0 }, { nw, nh, 1 } } };
        vkCmdBlitImage(c->body, t->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->img,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
        w = nw, h = nh;
    }
    /* Levels 0..n-2 are sources now, the last a destination: all to one layout again. */
    int sampled = (t->usage & VKH_TEX_SAMPLED) != 0;
    use_t u = sampled ? use_info(t, VKH_USE_SAMPLED) : use_info(t, VKH_USE_COPY_SRC);
    image_barrier(c->body, t, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, u.layout, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                  VK_ACCESS_2_TRANSFER_READ_BIT, u.stage, u.access, 0, (uint32_t)t->levels - 1);
    image_barrier(c->body, t, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, u.layout, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                  VK_ACCESS_2_TRANSFER_WRITE_BIT, u.stage, u.access, (uint32_t)t->levels - 1, 1);
    t->layout = u.layout, t->stage = u.stage, t->access = u.access;
    t->use = sampled ? VKH_USE_SAMPLED : VKH_USE_COPY_SRC;
}

/* ---------------------------------------------------------------- passes */

void vkh_pass_begin(vkh_cmd_t *c, const vkh_attach_t *colors, int ncolor, const vkh_attach_t *depth)
{
    if (!c || c->state != CMD_OPEN) return;
    if (c->in_pass) {
        bug("vkh_pass_begin inside a pass: the first ended here");
        vkh_pass_end(c);
    }
    if (ncolor < 0 || ncolor > 4) {
        bug("vkh_pass_begin with %d colour attachments", ncolor);
        return;
    }
    VkRenderingAttachmentInfo ca[4], da;
    int w = 0, h = 0;
    for (int i = 0; i < ncolor; i++) {
        vkh_tex_t *t = colors[i].tex;
        barrier_to(c, t, VKH_USE_ATTACH);
        if (!w) w = t->w, h = t->h;
        ca[i] = (VkRenderingAttachmentInfo){
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = t->view,
            .imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .loadOp = colors[i].load == VKH_CLEAR ? VK_ATTACHMENT_LOAD_OP_CLEAR :
                      colors[i].load == VKH_DONTCARE ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD,
            .storeOp = colors[i].store == VKH_DONTCARE ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
        };
        memcpy(ca[i].clearValue.color.float32, colors[i].clear, sizeof colors[i].clear);
    }
    if (depth) {
        vkh_tex_t *t = depth->tex;
        barrier_to(c, t, VKH_USE_ATTACH);
        if (!w) w = t->w, h = t->h;
        da = (VkRenderingAttachmentInfo){
            .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = t->view,
            .imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
            .loadOp = depth->load == VKH_CLEAR ? VK_ATTACHMENT_LOAD_OP_CLEAR :
                      depth->load == VKH_DONTCARE ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD,
            .storeOp = depth->store == VKH_DONTCARE ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE,
        };
        da.clearValue.depthStencil.depth = depth->clear[0];
    }
    if (!w) {
        bug("vkh_pass_begin with no attachment");
        return;
    }
    /* What the pass's draws read (vertices, storage) that the GPU wrote before. */
    buf_access(c, VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | SHADER_STAGES, 1, 0, 0);
    VkRenderingInfo ri = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
                           .renderArea = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } }, .layerCount = 1,
                           .colorAttachmentCount = (uint32_t)ncolor, .pColorAttachments = ca,
                           .pDepthAttachment = depth ? &da : NULL };
    vkCmdBeginRendering(c->body, &ri);
    c->in_pass = 1, c->pass_w = w, c->pass_h = h;
    c->pipe = NULL;
    vkh_set_viewport(c, w, h);
    vkh_set_scissor(c, 0, 0, w, h);
    vkh_set_depth(c, 0, 0, VK_COMPARE_OP_ALWAYS);
    vkCmdSetCullMode(c->body, VK_CULL_MODE_NONE);
}

void vkh_pass_end(vkh_cmd_t *c)
{
    if (!c || !c->in_pass) {
        bug("vkh_pass_end outside a pass");
        return;
    }
    vkCmdEndRendering(c->body);
    c->in_pass = 0;
    c->pipe = NULL;
}

int vkh_in_pass(const vkh_cmd_t *c) { return c && c->in_pass; }

/* ---------------------------------------------------------------- pipelines */

static VkShaderModule module(const uint32_t *code, size_t n)
{
    VkShaderModuleCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = n, .pCode = code };
    VkShaderModule m = VK_NULL_HANDLE;
    if (!code || n < 20 || n % 4 || vkCreateShaderModule(g.d.dev, &ci, NULL, &m) != VK_SUCCESS) return VK_NULL_HANDLE;
    return m;
}

static int make_layout(vkh_pipe_t *p, const vkh_layout_desc_t *l, VkShaderStageFlags push_stages)
{
    if (l->nbindings < 0 || l->nbindings > VKH_MAX_BINDINGS || l->push_bytes > g.d.props.limits.maxPushConstantsSize ||
        l->push_bytes > VKH_MAX_PUSH || l->push_bytes % 4) {
        VKH_LOG("a pipeline layout of %d bindings and %u push bytes is not one vkh makes\n", l->nbindings,
                (unsigned)l->push_bytes);
        return -1;
    }
    VkDescriptorSetLayoutBinding b[VKH_MAX_BINDINGS];
    for (int i = 0; i < l->nbindings; i++) {
        b[i] = (VkDescriptorSetLayoutBinding){ .binding = (uint32_t)i, .descriptorType = l->bindings[i].type,
                                               .descriptorCount = 1, .stageFlags = l->bindings[i].stages };
        p->types[i] = l->bindings[i].type;
    }
    p->nbindings = l->nbindings;
    if (l->nbindings) {
        VkDescriptorSetLayoutCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                               .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
                                               .bindingCount = (uint32_t)l->nbindings, .pBindings = b };
        if (vkCreateDescriptorSetLayout(g.d.dev, &di, NULL, &p->dsl) != VK_SUCCESS) return -1;
    }
    VkPushConstantRange pr = { .stageFlags = push_stages, .offset = 0, .size = l->push_bytes };
    VkPipelineLayoutCreateInfo li = { .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                      .setLayoutCount = l->nbindings ? 1u : 0u, .pSetLayouts = &p->dsl,
                                      .pushConstantRangeCount = l->push_bytes ? 1u : 0u, .pPushConstantRanges = &pr };
    if (vkCreatePipelineLayout(g.d.dev, &li, NULL, &p->layout) != VK_SUCCESS) return -1;
    p->push_stages = push_stages;
    p->push_bytes = l->push_bytes;
    return 0;
}

static void pipe_destroy(vkh_pipe_t *p)
{
    if (p->pipe) vkDestroyPipeline(g.d.dev, p->pipe, NULL);
    if (p->layout) vkDestroyPipelineLayout(g.d.dev, p->layout, NULL);
    if (p->dsl) vkDestroyDescriptorSetLayout(g.d.dev, p->dsl, NULL);
    free(p);
}

vkh_pipe_t *vkh_pipe_graphics(const vkh_gfx_desc_t *d)
{
    if (!g.up || !d || d->ncolor < 0 || d->ncolor > 4 || d->nattrs < 0 || d->nattrs > 16) return NULL;
    vkh_pipe_t *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->bp = VK_PIPELINE_BIND_POINT_GRAPHICS;
    VkShaderModule vs = module(d->vs, d->vs_n), fs = module(d->fs, d->fs_n);
    if (!vs || !fs || make_layout(p, &d->layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT) != 0) {
        VKH_LOG("a graphics pipeline's shaders or layout failed\n");
        if (vs) vkDestroyShaderModule(g.d.dev, vs, NULL);
        if (fs) vkDestroyShaderModule(g.d.dev, fs, NULL);
        pipe_destroy(p);
        return NULL;
    }
    VkPipelineShaderStageCreateInfo st[2] = {
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
          .module = vs, .pName = "main" },
        { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
          .module = fs, .pName = "main" },
    };
    VkVertexInputBindingDescription vb = { .binding = 0, .stride = d->stride, .inputRate = VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription attrs[16];
    for (int i = 0; i < d->nattrs; i++) attrs[i] = d->attrs[i], attrs[i].binding = 0;
    VkPipelineVertexInputStateCreateInfo vi = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = d->nattrs ? 1u : 0u, .pVertexBindingDescriptions = &vb,
        .vertexAttributeDescriptionCount = (uint32_t)d->nattrs, .pVertexAttributeDescriptions = attrs };
    VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                  .topology = d->topology };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
                                             .viewportCount = 1, .scissorCount = 1 };
    int has_depth = d->depth != VK_FORMAT_UNDEFINED;
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                  .depthClampEnable = has_depth ? VK_TRUE : VK_FALSE,
                                                  .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
                                                  .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                                .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                 .depthCompareOp = VK_COMPARE_OP_ALWAYS };
    VkPipelineColorBlendAttachmentState blend[4];
    for (int i = 0; i < d->ncolor; i++) {
        blend[i] = d->blend[i];
        if (!blend[i].blendEnable && !blend[i].colorWriteMask)
            blend[i].colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                      VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    }
    VkPipelineColorBlendStateCreateInfo cb = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                               .attachmentCount = (uint32_t)d->ncolor, .pAttachments = blend };
    VkDynamicState dyn[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                             VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                             VK_DYNAMIC_STATE_CULL_MODE };
    VkPipelineDynamicStateCreateInfo dy = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                            .dynamicStateCount = sizeof dyn / sizeof dyn[0], .pDynamicStates = dyn };
    VkPipelineRenderingCreateInfo rc = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
                                         .colorAttachmentCount = (uint32_t)d->ncolor, .pColorAttachmentFormats = d->colors,
                                         .depthAttachmentFormat = d->depth };
    VkGraphicsPipelineCreateInfo gi = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &rc,
                                        .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
                                        .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
                                        .pMultisampleState = &ms, .pDepthStencilState = has_depth ? &ds : NULL,
                                        .pColorBlendState = &cb, .pDynamicState = &dy, .layout = p->layout };
    VkResult r = vkCreateGraphicsPipelines(g.d.dev, g.cache, 1, &gi, NULL, &p->pipe);
    vkDestroyShaderModule(g.d.dev, vs, NULL);
    vkDestroyShaderModule(g.d.dev, fs, NULL);
    if (r != VK_SUCCESS) {
        VKH_LOG("vkCreateGraphicsPipelines failed (%d)\n", (int)r);
        p->pipe = VK_NULL_HANDLE;
        pipe_destroy(p);
        return NULL;
    }
    p->next = g.pipes;
    g.pipes = p;
    return p;
}

vkh_pipe_t *vkh_pipe_compute(const uint32_t *cs, size_t n, const vkh_layout_desc_t *l)
{
    if (!g.up || !l) return NULL;
    vkh_pipe_t *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->bp = VK_PIPELINE_BIND_POINT_COMPUTE;
    VkShaderModule m = module(cs, n);
    if (!m || make_layout(p, l, VK_SHADER_STAGE_COMPUTE_BIT) != 0) {
        VKH_LOG("a compute pipeline's shader or layout failed\n");
        if (m) vkDestroyShaderModule(g.d.dev, m, NULL);
        pipe_destroy(p);
        return NULL;
    }
    VkComputePipelineCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT,
                   .module = m, .pName = "main" },
        .layout = p->layout };
    VkResult r = vkCreateComputePipelines(g.d.dev, g.cache, 1, &ci, NULL, &p->pipe);
    vkDestroyShaderModule(g.d.dev, m, NULL);
    if (r != VK_SUCCESS) {
        VKH_LOG("vkCreateComputePipelines failed (%d)\n", (int)r);
        p->pipe = VK_NULL_HANDLE;
        pipe_destroy(p);
        return NULL;
    }
    p->next = g.pipes;
    g.pipes = p;
    return p;
}

/* ---------------------------------------------------------------- encoding */

void vkh_set_pipe(vkh_cmd_t *c, vkh_pipe_t *p)
{
    if (!c || !p) return;
    if ((p->bp == VK_PIPELINE_BIND_POINT_GRAPHICS) != (c->in_pass != 0)) {
        bug("vkh_set_pipe: a %s pipeline %s a pass", p->bp == VK_PIPELINE_BIND_POINT_GRAPHICS ? "graphics" : "compute",
            c->in_pass ? "inside" : "outside");
        return;
    }
    if (c->pipe != p) {
        vkCmdBindPipeline(c->body, p->bp, p->pipe);
        c->pipe = p;
        c->desc_dirty = c->push_dirty = 1;       /* Metal's bindings outlive the pipeline */
        for (int i = 0; i < VKH_MAX_BINDINGS; i++) c->bind[i].checked = 0;   /* their use may differ */
    }
}

void vkh_set_bytes(vkh_cmd_t *c, VkShaderStageFlags st, uint32_t off, const void *p, uint32_t n)
{
    (void)st;                                    /* pushed for the pipeline's own stages */
    if (!c || !p) return;
    if ((uint64_t)off + n > VKH_MAX_PUSH) {
        bug("vkh_set_bytes: %u bytes at %u, past %d", (unsigned)n, (unsigned)off, VKH_MAX_PUSH);
        return;
    }
    memcpy(c->push + off, p, n);
    c->push_dirty = 1;
}

/* A texture binding against the pipeline's binding type: inside a pass, checked (the hazard
 * rule); outside, given the barrier its use needs (a storage image read only stays so when the
 * caller made it VKH_USE_STORAGE_R; otherwise it may be written). */
static void prepare(vkh_cmd_t *c, int i)
{
    vkh_tex_t *t = c->bind[i].t;
    if (!t || !c->pipe || i >= c->pipe->nbindings) return;
    if (c->in_pass) recorder(c, t);              /* outside a pass barrier_to notes it */
    int storage = c->pipe->types[i] == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
    if (c->in_pass) {
        int ready = storage ? (t->use == VKH_USE_STORAGE_R || t->use == VKH_USE_STORAGE_W)
                            : (t->use == VKH_USE_SAMPLED && t->layout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        if (!ready) bug("%s %dx%d not ready for sampling inside a pass", fmt_name(t->fmt), t->w, t->h);
    } else if (storage) {
        if (!(t->use == VKH_USE_STORAGE_R && !(t->access & WRITE_ACCESS))) barrier_to(c, t, VKH_USE_STORAGE_W);
    } else {
        barrier_to(c, t, VKH_USE_SAMPLED);
    }
    c->bind[i].checked = 1;
}

void vkh_set_tex(vkh_cmd_t *c, int binding, vkh_tex_t *t, VkSampler s)
{
    if (!c || !t || binding < 0 || binding >= VKH_MAX_BINDINGS) return;
    c->bind[binding] = (vkh_bind_t){ .t = t, .s = s, .set = 1 };
    c->desc_dirty = 1;
    prepare(c, binding);                         /* with no pipeline yet: at the draw or dispatch */
}

void vkh_set_buf(vkh_cmd_t *c, int binding, VkBuffer b, VkDeviceSize off, VkDeviceSize n)
{
    if (!c || binding < 0 || binding >= VKH_MAX_BINDINGS) return;
    c->bind[binding] = (vkh_bind_t){ .b = b, .off = off, .n = n ? n : VK_WHOLE_SIZE, .set = 1 };
    c->desc_dirty = 1;
}

/* Before a draw or a dispatch: the bindings and bytes the pipeline needs, pushed. */
static void flush(vkh_cmd_t *c)
{
    vkh_pipe_t *p = c->pipe;
    for (int i = 0; i < p->nbindings; i++)       /* outside a pass every time: the texture may have moved on */
        if (c->bind[i].t && (!c->in_pass || !c->bind[i].checked)) prepare(c, i);
    if (c->desc_dirty && p->nbindings) {
        VkWriteDescriptorSet w[VKH_MAX_BINDINGS];
        VkDescriptorImageInfo ii[VKH_MAX_BINDINGS];
        VkDescriptorBufferInfo bi[VKH_MAX_BINDINGS];
        uint32_t n = 0;
        for (int i = 0; i < p->nbindings; i++) {
            vkh_bind_t *b = &c->bind[i];
            if (!b->set) continue;
            VkDescriptorType ty = p->types[i];
            w[n] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = (uint32_t)i,
                                           .descriptorCount = 1, .descriptorType = ty };
            if (ty == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER || ty == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                ty == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
                if (!b->t) continue;
                ii[n] = (VkDescriptorImageInfo){ .sampler = ty == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ? b->s : VK_NULL_HANDLE,
                                                 .imageView = b->t->view, .imageLayout = b->t->layout };
                w[n].pImageInfo = &ii[n];
            } else {
                if (!b->b) continue;
                bi[n] = (VkDescriptorBufferInfo){ b->b, b->off, b->n };
                w[n].pBufferInfo = &bi[n];
            }
            n++;
        }
        if (n) vkCmdPushDescriptorSetKHR(c->body, p->bp, p->layout, 0, n, w);
    }
    c->desc_dirty = 0;
    if (c->push_dirty && p->push_bytes) vkCmdPushConstants(c->body, p->layout, p->push_stages, 0, p->push_bytes, c->push);
    c->push_dirty = 0;
}

void vkh_set_vertices(vkh_cmd_t *c, VkBuffer b, VkDeviceSize off)
{
    if (c && b) vkCmdBindVertexBuffers(c->body, 0, 1, &b, &off);
}

void vkh_set_viewport(vkh_cmd_t *c, int w, int h)
{
    if (!c) return;
    /* Metal's: clip-space y up (a negative height, Vulkan 1.1's maintenance1). */
    VkViewport v = { .x = 0, .y = (float)h, .width = (float)w, .height = -(float)h, .minDepth = 0, .maxDepth = 1 };
    vkCmdSetViewport(c->body, 0, 1, &v);
}

void vkh_set_scissor(vkh_cmd_t *c, int x, int y, int w, int h)
{
    if (!c) return;
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    VkRect2D r = { { x, y }, { (uint32_t)(w > 0 ? w : 0), (uint32_t)(h > 0 ? h : 0) } };
    vkCmdSetScissor(c->body, 0, 1, &r);
}

void vkh_set_depth(vkh_cmd_t *c, int test, int write, VkCompareOp op)
{
    if (!c) return;
    vkCmdSetDepthTestEnable(c->body, test ? VK_TRUE : VK_FALSE);
    vkCmdSetDepthWriteEnable(c->body, write ? VK_TRUE : VK_FALSE);
    vkCmdSetDepthCompareOp(c->body, op);
}

void vkh_set_cull(vkh_cmd_t *c, VkCullModeFlags mode)
{
    if (c) vkCmdSetCullMode(c->body, mode);
}

void vkh_draw(vkh_cmd_t *c, uint32_t first, uint32_t count)
{
    if (!c) return;
    if (!c->in_pass || !c->pipe || c->pipe->bp != VK_PIPELINE_BIND_POINT_GRAPHICS) {
        bug("vkh_draw %s", !c->in_pass ? "outside a pass" : "with no graphics pipeline");
        return;
    }
    flush(c);
    vkCmdDraw(c->body, count, 1, first, 0);
}

void vkh_draw_instanced(vkh_cmd_t *c, uint32_t first, uint32_t count, uint32_t instances)
{
    if (!c) return;
    if (!c->in_pass || !c->pipe || c->pipe->bp != VK_PIPELINE_BIND_POINT_GRAPHICS) {
        bug("vkh_draw_instanced %s", !c->in_pass ? "outside a pass" : "with no graphics pipeline");
        return;
    }
    flush(c);
    vkCmdDraw(c->body, count, instances, first, 0);
}

void vkh_draw_indexed(vkh_cmd_t *c, VkBuffer ib, VkDeviceSize ioff, VkIndexType itype,
                      uint32_t count, uint32_t first, int32_t voff, uint32_t instances)
{
    if (!c || !ib) return;
    if (!c->in_pass || !c->pipe || c->pipe->bp != VK_PIPELINE_BIND_POINT_GRAPHICS) {
        bug("vkh_draw_indexed %s", !c->in_pass ? "outside a pass" : "with no graphics pipeline");
        return;
    }
    flush(c);
    vkCmdBindIndexBuffer(c->body, ib, ioff, itype);
    vkCmdDrawIndexed(c->body, count, instances, first, voff, 0);
}

void vkh_dispatch(vkh_cmd_t *c, uint32_t gx, uint32_t gy)
{
    if (!c) return;
    if (c->in_pass || !c->pipe || c->pipe->bp != VK_PIPELINE_BIND_POINT_COMPUTE) {
        bug("vkh_dispatch %s", c->in_pass ? "inside a pass" : "with no compute pipeline");
        return;
    }
    buf_access(c, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, 1, 1, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    flush(c);
    vkCmdDispatch(c->body, gx, gy, 1);
}

void vkh_copy_tex_at(vkh_cmd_t *c, vkh_tex_t *src, vkh_tex_t *dst, int dx, int dy, int w, int h)
{
    if (!c || !src || !dst) return;
    if (c->in_pass) {
        bug("vkh_copy_tex_at inside a pass");
        return;
    }
    barrier_to(c, src, VKH_USE_COPY_SRC);
    barrier_to(c, dst, VKH_USE_COPY_DST);
    VkImageCopy r = { .srcSubresource = { src->aspect, 0, 0, 1 }, .dstSubresource = { dst->aspect, 0, 0, 1 },
                      .dstOffset = { dx, dy, 0 }, .extent = { (uint32_t)w, (uint32_t)h, 1 } };
    vkCmdCopyImage(c->body, src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->img,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
}

void vkh_copy_tex(vkh_cmd_t *c, vkh_tex_t *src, vkh_tex_t *dst, int w, int h)
{
    vkh_copy_tex_at(c, src, dst, 0, 0, w, h);
}

void vkh_copy_tex_to_buf(vkh_cmd_t *c, vkh_tex_t *src, vkh_buf_t *dst, int w, int h)
{
    if (!c || !src || !dst) return;
    if (c->in_pass) {
        bug("vkh_copy_tex_to_buf inside a pass");
        return;
    }
    if ((size_t)w * (size_t)h * fmt_bytes(src->fmt) > dst->n || !fmt_bytes(src->fmt)) {
        bug("vkh_copy_tex_to_buf: %s %dx%d does not fit %zu bytes", fmt_name(src->fmt), w, h, dst->n);
        return;
    }
    barrier_to(c, src, VKH_USE_COPY_SRC);
    buf_access(c, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 0, 1, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkBufferImageCopy r = { .imageSubresource = { src->aspect, 0, 0, 1 }, .imageExtent = { (uint32_t)w, (uint32_t)h, 1 } };
    vkCmdCopyImageToBuffer(c->body, src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst->buf, 1, &r);
}

void vkh_copy_buf(vkh_cmd_t *c, VkBuffer src, VkDeviceSize off, vkh_buf_t *dst, size_t n)
{
    if (!c || !src || !dst || n == 0) return;
    if (c->in_pass) {
        bug("vkh_copy_buf inside a pass");
        return;
    }
    if (n > dst->n) {
        bug("vkh_copy_buf: %zu bytes into %zu", n, dst->n);
        return;
    }
    buf_access(c, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, 1, 1, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkBufferCopy r = { .srcOffset = off, .dstOffset = 0, .size = n };
    vkCmdCopyBuffer(c->body, src, dst->buf, 1, &r);
}

VkSampler vkh_sampler(VkFilter f, VkSamplerAddressMode a, float aniso)
{
    return vkh_sampler_mips(f, a, aniso, 1);
}

VkSampler vkh_sampler_mips(VkFilter f, VkSamplerAddressMode a, float aniso, int mips)
{
    if (!g.up) return VK_NULL_HANDLE;
    if (!g.aniso || aniso < 1.0f) aniso = 1.0f;
    if (aniso > g.d.props.limits.maxSamplerAnisotropy) aniso = g.d.props.limits.maxSamplerAnisotropy;
    mips = mips != 0;
    for (int i = 0; i < g.nsamplers; i++)
        if (g.samplers[i].f == f && g.samplers[i].a == a && g.samplers[i].aniso == aniso && g.samplers[i].mips == mips)
            return g.samplers[i].s;
    if (g.nsamplers == (int)(sizeof g.samplers / sizeof g.samplers[0])) {
        VKH_LOG("more than %d samplers\n", g.nsamplers);
        return VK_NULL_HANDLE;
    }
    VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = f, .minFilter = f,
                               .mipmapMode = f == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                                                   : VK_SAMPLER_MIPMAP_MODE_NEAREST,
                               .addressModeU = a, .addressModeV = a, .addressModeW = a,
                               .borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK,
                               .anisotropyEnable = aniso > 1.0f ? VK_TRUE : VK_FALSE, .maxAnisotropy = aniso,
                               .minLod = 0, .maxLod = mips ? VK_LOD_CLAMP_NONE : 0 };   /* 0: level 0 only */
    VkSampler s;
    if (vkCreateSampler(g.d.dev, &si, NULL, &s) != VK_SUCCESS) return VK_NULL_HANDLE;
    g.samplers[g.nsamplers].f = f, g.samplers[g.nsamplers].a = a, g.samplers[g.nsamplers].aniso = aniso;
    g.samplers[g.nsamplers].mips = mips;
    g.samplers[g.nsamplers++].s = s;
    return s;
}

/* ---------------------------------------------------------------- the pipeline cache */

/* The file at cache_path seeds the cache when its header is this device's and driver's (a stale
 * one is not handed to the driver). */
static void cache_open(const char *path)
{
    void *data = NULL;
    size_t size = 0;
    g.cache_path[0] = 0;
    if (path && *path && strlen(path) < sizeof g.cache_path - 8) {
        strcpy(g.cache_path, path);
        FILE *f = fopen(path, "rb");
        if (f) {
            if (fseek(f, 0, SEEK_END) == 0) {
                long n = ftell(f);
                if (n > 0 && n < (256L << 20) && fseek(f, 0, SEEK_SET) == 0 && (data = malloc((size_t)n))) {
                    if (fread(data, 1, (size_t)n, f) == (size_t)n) size = (size_t)n;
                    else free(data), data = NULL;
                }
            }
            fclose(f);
        }
        if (size) {
            VkPipelineCacheHeaderVersionOne hd;
            int ok = size >= sizeof hd;
            if (ok) {
                memcpy(&hd, data, sizeof hd);
                ok = hd.headerSize >= sizeof hd && hd.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                     hd.vendorID == g.d.props.vendorID && hd.deviceID == g.d.props.deviceID &&
                     memcmp(hd.pipelineCacheUUID, g.d.props.pipelineCacheUUID, VK_UUID_SIZE) == 0;
            }
            if (!ok) {
                VKH_LOG("pipeline cache: %s is another device's or driver's (%zu bytes): not used\n", path, size);
                free(data), data = NULL, size = 0;
            }
        }
    }
    VkPipelineCacheCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
                                     .initialDataSize = size, .pInitialData = data };
    VkResult r = vkCreatePipelineCache(g.d.dev, &ci, NULL, &g.cache);
    if (r != VK_SUCCESS && size) {               /* a blob the driver refused outright */
        VKH_LOG("pipeline cache: the driver refused %s (%d): starting empty\n", path, (int)r);
        ci.initialDataSize = 0, ci.pInitialData = NULL, size = 0;
        r = vkCreatePipelineCache(g.d.dev, &ci, NULL, &g.cache);
    }
    free(data);
    if (r != VK_SUCCESS) {
        g.cache = VK_NULL_HANDLE;
        VKH_LOG("pipeline cache: not created (%d)\n", (int)r);
    } else if (!g.cache_path[0]) {
        VKH_LOG("pipeline cache: in memory only (no path)\n");
    } else if (size) {
        VKH_LOG("pipeline cache: %zu bytes from %s\n", size, path);
    } else {
        VKH_LOG("pipeline cache: none yet\n");
    }
}

int vkh_cache_save(void)
{
    if (!g.up || !g.cache || !g.cache_path[0]) return -1;
    size_t size = 0;
    if (vkGetPipelineCacheData(g.d.dev, g.cache, &size, NULL) != VK_SUCCESS || !size) return -1;
    void *data = malloc(size);
    if (!data) return -1;
    int rc = -1;
    if (vkGetPipelineCacheData(g.d.dev, g.cache, &size, data) == VK_SUCCESS) {
        char tmp[sizeof g.cache_path + 8];
        snprintf(tmp, sizeof tmp, "%s.tmp", g.cache_path);
        FILE *f = fopen(tmp, "wb");
        int ok = f && fwrite(data, 1, size, f) == size;
        if (f && fclose(f) != 0) ok = 0;
        if (ok && rename(tmp, g.cache_path) == 0) {
            VKH_LOG("pipeline cache: %zu bytes saved to %s\n", size, g.cache_path);
            rc = 0;
        } else {
            remove(tmp);
            VKH_LOG("pipeline cache: could not write %s\n", tmp);
        }
    }
    free(data);
    return rc;
}

/* ---------------------------------------------------------------- init */

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    for (uint32_t i = 0; i < n; i++)
        if (strcmp(e[i].extensionName, name) == 0) return 1;
    return 0;
}

static int device_rank(VkPhysicalDeviceType t)
{
    switch (t) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 4;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
    default: return 1;
    }
}

/* A queue family with graphics and compute, or -1. */
static int find_family(VkPhysicalDevice pd)
{
    uint32_t n = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, NULL);
    if (n == 0 || n > 64) return -1;
    VkQueueFamilyProperties q[64];
    vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, q);
    for (uint32_t i = 0; i < n; i++)
        if ((q[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) ==
            (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT))
            return (int)i;
    return -1;
}

static void teardown(void)
{
    if (g.d.dev) {
        if (vkDeviceWaitIdle) vkDeviceWaitIdle(g.d.dev);
        if (g.timeline && vkGetSemaphoreCounterValue) {
            int up = g.up;
            g.up = 1;                            /* vkh_poll runs the last handlers */
            g.done_value = g.last_value;
            vkh_poll();
            g.up = up;
        }
        if (vkDestroyImage) {                    /* the device functions are all there */
            free_dead(1);
            while (g.pipes) {
                vkh_pipe_t *p = g.pipes;
                g.pipes = p->next;
                pipe_destroy(p);
            }
            while (g.texs) tex_destroy(g.texs);
            while (g.bufs) buf_destroy(g.bufs);
            for (int i = 0; i < g.nsamplers; i++) vkDestroySampler(g.d.dev, g.samplers[i].s, NULL);
            if (g.cache) vkDestroyPipelineCache(g.d.dev, g.cache, NULL);
            if (g.pool) vkDestroyCommandPool(g.d.dev, g.pool, NULL);   /* and every command buffer */
            if (g.timeline) vkDestroySemaphore(g.d.dev, g.timeline, NULL);
        }
        if (vkDestroyDevice) vkDestroyDevice(g.d.dev, NULL);
    }
    while (g.all_cmds) {
        vkh_cmd_t *c = g.all_cmds;
        g.all_cmds = c->all_next;
        free(c->cbs), free(c->own), free(c);
    }
    if (g.d.instance && vkDestroyInstance) vkDestroyInstance(g.d.instance, NULL);
    vkh_unload();
    unsigned bugs = g.bugs;
    memset(&g, 0, sizeof g);
    g.bugs = bugs;
}

void vkh_shutdown(void)
{
    if (g.up || g.d.dev || g.d.instance) teardown();
}

static int fail_here(const vkh_init_t *o, const char *step, char *why, size_t why_n)
{
    if (!o || !o->fail_step || strcmp(o->fail_step, step) != 0) return 0;
    fprintf(stderr, "[vk] GTA2_VK_FAIL=%s: failing on purpose (a test)\n", step);
    snprintf(why, why_n, "GTA2_VK_FAIL=%s", step);
    return 1;
}

static int init_instance(char *why, size_t why_n)
{
    uint32_t v = VK_API_VERSION_1_0;
    if (vkEnumerateInstanceVersion && vkEnumerateInstanceVersion(&v) != VK_SUCCESS) v = VK_API_VERSION_1_0;
    if (v < VK_API_VERSION_1_3) {
        snprintf(why, why_n, "the Vulkan loader is %u.%u, not 1.3", VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v));
        return -1;
    }
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &n, NULL);
    VkExtensionProperties *e = calloc(n ? n : 1, sizeof *e);
    if (!e) return -1;
    vkEnumerateInstanceExtensionProperties(NULL, &n, e);
    static const char *const need[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME };
    for (int i = 0; i < 2; i++) {
        int yes = has_ext(e, n, need[i]);
        VKH_LOG("%s: %s\n", need[i], yes ? "yes" : "no");
        if (!yes) {
            snprintf(why, why_n, "no %s", need[i]);
            free(e);
            return -1;
        }
    }
    free(e);
    VkApplicationInfo ai = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "gta2",
                             .applicationVersion = 1, .pEngineName = "vkh", .apiVersion = VK_API_VERSION_1_3 };
    VkInstanceCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &ai,
                                .enabledExtensionCount = 2, .ppEnabledExtensionNames = need };
    VkResult r = vkCreateInstance(&ci, NULL, &g.d.instance);
    if (r != VK_SUCCESS) {
        g.d.instance = VK_NULL_HANDLE;
        snprintf(why, why_n, "vkCreateInstance failed (%d)", (int)r);
        return -1;
    }
    if (vkh_load_instance(g.d.instance) != 0) {
        snprintf(why, why_n, "no instance function %s", vkh_load_missing());
        return -1;
    }
    return 0;
}

static int init_device(char *why, size_t why_n)
{
    uint32_t n = 0;
    if (vkEnumeratePhysicalDevices(g.d.instance, &n, NULL) != VK_SUCCESS || n == 0) {
        snprintf(why, why_n, "no Vulkan device");
        return -1;
    }
    if (n > 16) n = 16;
    VkPhysicalDevice devs[16];
    vkEnumeratePhysicalDevices(g.d.instance, &n, devs);
    int best = -1, best_rank = -1;
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devs[i], &p);
        int usable = find_family(devs[i]) >= 0, rank = device_rank(p.deviceType);
        VKH_LOG("device %u: %s (type %d, Vulkan %u.%u.%u)%s\n", i, p.deviceName, (int)p.deviceType,
                VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
                VK_API_VERSION_PATCH(p.apiVersion), usable ? "" : ": no graphics and compute queue");
        if (usable && rank > best_rank) best = (int)i, best_rank = rank;
    }
    if (best < 0) {
        snprintf(why, why_n, "no device with a graphics and compute queue");
        return -1;
    }
    g.d.phys = devs[best];
    g.d.family = (uint32_t)find_family(g.d.phys);
    vkGetPhysicalDeviceProperties(g.d.phys, &g.d.props);
    vkGetPhysicalDeviceMemoryProperties(g.d.phys, &g.mem);
    const VkPhysicalDeviceProperties *pp = &g.d.props;
    VKH_LOG("%s, Vulkan %u.%u.%u, driver 0x%x\n", pp->deviceName, VK_API_VERSION_MAJOR(pp->apiVersion),
            VK_API_VERSION_MINOR(pp->apiVersion), VK_API_VERSION_PATCH(pp->apiVersion), (unsigned)pp->driverVersion);

    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 };
    VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11 };
    vkGetPhysicalDeviceFeatures2(g.d.phys, &f2);
    uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(g.d.phys, NULL, &ne, NULL);
    VkExtensionProperties *e = calloc(ne ? ne : 1, sizeof *e);
    if (!e) return -1;
    vkEnumerateDeviceExtensionProperties(g.d.phys, NULL, &ne, e);
    struct { const char *name; int yes; } need[] = {
        { "Vulkan 1.3", pp->apiVersion >= VK_API_VERSION_1_3 },
        { VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, has_ext(e, ne, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME) },
        { VK_KHR_SWAPCHAIN_EXTENSION_NAME, has_ext(e, ne, VK_KHR_SWAPCHAIN_EXTENSION_NAME) },
        { "dynamicRendering", f13.dynamicRendering },
        { "synchronization2", f13.synchronization2 },
        { "depthClamp", f2.features.depthClamp },
        { "independentBlend", f2.features.independentBlend },
        { "storageBuffer16BitAccess", f11.storageBuffer16BitAccess },
        { "timelineSemaphore", f12.timelineSemaphore },
    };
    free(e);
    const char *missing = NULL;
    for (size_t i = 0; i < sizeof need / sizeof need[0]; i++) {
        VKH_LOG("%s: %s\n", need[i].name, need[i].yes ? "yes" : "no");
        if (!need[i].yes && !missing) missing = need[i].name;
    }
    VkFormatProperties r32;
    vkGetPhysicalDeviceFormatProperties(g.d.phys, VK_FORMAT_R32_SFLOAT, &r32);
    g.d.bc = f2.features.textureCompressionBC != 0;
    g.d.r32f_blend = (r32.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT) != 0;
    g.aniso = f2.features.samplerAnisotropy != 0;
    VKH_LOG("bc %d, r32f_blend %d, samplerAnisotropy %d\n", g.d.bc, g.d.r32f_blend, g.aniso);
    if (missing) {
        snprintf(why, why_n, "the device has no %s", missing);
        return -1;
    }

    /* Only what is used is enabled. */
    VkPhysicalDeviceVulkan13Features e13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
                                             .dynamicRendering = VK_TRUE, .synchronization2 = VK_TRUE };
    VkPhysicalDeviceVulkan12Features e12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
                                             .pNext = &e13, .timelineSemaphore = VK_TRUE };
    VkPhysicalDeviceVulkan11Features e11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
                                             .pNext = &e12, .storageBuffer16BitAccess = VK_TRUE };
    VkPhysicalDeviceFeatures2 e2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &e11 };
    e2.features.depthClamp = VK_TRUE;
    e2.features.independentBlend = VK_TRUE;
    e2.features.textureCompressionBC = g.d.bc ? VK_TRUE : VK_FALSE;
    e2.features.samplerAnisotropy = g.aniso ? VK_TRUE : VK_FALSE;
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = g.d.family,
                                   .queueCount = 1, .pQueuePriorities = &prio };
    static const char *const exts[] = { VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo di = { .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &e2, .queueCreateInfoCount = 1,
                              .pQueueCreateInfos = &qi, .enabledExtensionCount = 2, .ppEnabledExtensionNames = exts };
    VkResult r = vkCreateDevice(g.d.phys, &di, NULL, &g.d.dev);
    if (r != VK_SUCCESS) {
        g.d.dev = VK_NULL_HANDLE;
        snprintf(why, why_n, "vkCreateDevice failed (%d)", (int)r);
        return -1;
    }
    if (vkh_load_device(g.d.dev) != 0) {
        snprintf(why, why_n, "no device function %s", vkh_load_missing());
        return -1;
    }
    vkGetDeviceQueue(g.d.dev, g.d.family, 0, &g.d.queue);
    VkCommandPoolCreateInfo pi = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                   .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
                                   .queueFamilyIndex = g.d.family };
    VkSemaphoreTypeCreateInfo ti = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
                                     .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE, .initialValue = 0 };
    VkSemaphoreCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &ti };
    if (vkCreateCommandPool(g.d.dev, &pi, NULL, &g.pool) != VK_SUCCESS ||
        vkCreateSemaphore(g.d.dev, &si, NULL, &g.timeline) != VK_SUCCESS) {
        snprintf(why, why_n, "no command pool or timeline semaphore");
        return -1;
    }
    return 0;
}

int vkh_init(const vkh_init_t *o, char *step, size_t step_n, char *why, size_t why_n)
{
    if (g.up) return 0;
    const char *at = "loader";
    why[0] = 0;
    if (fail_here(o, "loader", why, why_n) || vkh_load(why, why_n) != 0) goto fail;
    at = "instance";
    if (fail_here(o, "instance", why, why_n) || init_instance(why, why_n) != 0) goto fail;
    at = "device";
    if (fail_here(o, "device", why, why_n) || init_device(why, why_n) != 0) goto fail;
    g.up = 1;                                    /* the ring is a buffer like any other */
    g.ring.buf = vkh_buf_new(VKH_RING_BYTES, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                                 VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VKH_HOST_WRITE);
    if (!g.ring.buf) {
        g.up = 0;
        snprintf(why, why_n, "no memory for the %zu-byte ring", (size_t)VKH_RING_BYTES);
        goto fail;
    }
    g.ring.map = g.ring.buf->map;
    cache_open(o ? o->cache_path : NULL);
    return 0;
fail:
    if (!why[0]) snprintf(why, why_n, "failed");
    snprintf(step, step_n, "%s", at);
    teardown();
    return -1;
}
