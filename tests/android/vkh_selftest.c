/*
 * vkh_selftest.c - GTA2 on Android (docs/android.md), stage 2: the Vulkan
 * helper (src/android/vk) proven on the tablet's GPU. Run by
 * tools/android/vk_selftest.sh from /data/local/tmp/gta2-vkh:
 *
 *   gta2-vkh-selftest --cache PATH [--again]
 *
 * Prints "vkh selftest: <name> ok" or "vkh selftest: <name> FAIL (<why>)"
 * per test, then "vkh selftest: <k> of 10 ok"; exit 0 only when all pass.
 * Tests 1-8 are the plan's; 9 and 10 came from the review of Task 1 (buffers
 * across commits, and the rule on recording into an older command buffer).
 * vkh_init's log (stderr) is caught in init.log beside the binary and
 * printed, for the probe and the pipeline cache's line. --again: the cache
 * file of the run before must be read back.
 */
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vkh.h"
#include "selftest_color.spv.h"
#include "selftest_pack.spv.h"
#include "selftest_tex.spv.h"
#include "selftest_unpack.spv.h"
#include "selftest_vert.spv.h"

static char g_why[512];
static char g_initlog[16384];
static int g_again;

static int fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static int fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_why, sizeof g_why, fmt, ap);
    va_end(ap);
    return -1;
}

static uint32_t g_rand = 1;
static uint32_t next_rand(void)    /* xorshift32, seed 1 */
{
    g_rand ^= g_rand << 13;
    g_rand ^= g_rand >> 17;
    g_rand ^= g_rand << 5;
    return g_rand;
}

/* ---- 1. probe ---- */
static int t_probe(void)
{
    char step[32] = "", why[256] = "";
    const char *log = "init.log";
    fflush(stderr);
    int saved = dup(2), fd = open(log, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (saved < 0 || fd < 0) return fail("cannot catch the init log in %s", log);
    dup2(fd, 2);
    close(fd);
    vkh_init_t o = { .cache_path = getenv("VKH_SELFTEST_CACHE"), .fail_step = getenv("GTA2_VK_FAIL") };
    int rc = vkh_init(&o, step, sizeof step, why, sizeof why);
    fflush(stderr);
    dup2(saved, 2);
    close(saved);
    FILE *f = fopen(log, "r");
    if (f) {
        size_t n = fread(g_initlog, 1, sizeof g_initlog - 1, f);
        g_initlog[n] = 0;
        fclose(f);
    }
    printf("--- vkh_init's log ---\n%s--- end of the log ---\n", g_initlog);
    if (rc != 0) return fail("vkh_init failed at %s: %s", step, why);
    const vkh_dev_t *d = vkh_dev();
    if (!d) return fail("vkh_dev() is NULL after a good init");
    const VkPhysicalDeviceProperties *p = &d->props;
    printf("vkh: %s, Vulkan %u.%u.%u, driver 0x%x\n", p->deviceName, VK_API_VERSION_MAJOR(p->apiVersion),
           VK_API_VERSION_MINOR(p->apiVersion), VK_API_VERSION_PATCH(p->apiVersion), (unsigned)p->driverVersion);

    /* The required items, asked of the device again here, not taken from the helper. */
    VkPhysicalDeviceVulkan13Features f13 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES };
    VkPhysicalDeviceVulkan12Features f12 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13 };
    VkPhysicalDeviceVulkan11Features f11 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12 };
    VkPhysicalDeviceFeatures2 f2 = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11 };
    vkGetPhysicalDeviceFeatures2(d->phys, &f2);
    uint32_t ne = 0;
    vkEnumerateDeviceExtensionProperties(d->phys, NULL, &ne, NULL);
    VkExtensionProperties *e = calloc(ne ? ne : 1, sizeof *e);
    if (!e) return fail("no memory");
    vkEnumerateDeviceExtensionProperties(d->phys, NULL, &ne, e);
    int push = 0, swap = 0;
    for (uint32_t i = 0; i < ne; i++) {
        push |= strcmp(e[i].extensionName, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME) == 0;
        swap |= strcmp(e[i].extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
    }
    free(e);
    struct { const char *name; int yes; } need[] = {
        { "Vulkan 1.3", p->apiVersion >= VK_API_VERSION_1_3 },
        { VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME, push },
        { VK_KHR_SWAPCHAIN_EXTENSION_NAME, swap },
        { "dynamicRendering", f13.dynamicRendering },
        { "synchronization2", f13.synchronization2 },
        { "depthClamp", f2.features.depthClamp },
        { "independentBlend", f2.features.independentBlend },
        { "storageBuffer16BitAccess", f11.storageBuffer16BitAccess },
        { "timelineSemaphore", f12.timelineSemaphore },
    };
    int missing = 0;
    for (size_t i = 0; i < sizeof need / sizeof need[0]; i++) {
        printf("vkh: %s %s\n", need[i].name, need[i].yes ? "yes" : "no");
        missing += !need[i].yes;
    }
    printf("vkh: bc %d\nvkh: r32f_blend %d\n", d->bc, d->r32f_blend);

    vkh_buf_t *b = vkh_buf_new(4096, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VKH_HOST_READ);
    if (!b) return fail("no readback buffer (host visible, coherent and cached)");
    VkMemoryPropertyFlags m = vkh_buf_memflags(b);
    printf("vkh: readback memory flags 0x%x:%s%s%s%s%s\n", (unsigned)m,
           m & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ? " DEVICE_LOCAL" : "",
           m & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT ? " HOST_VISIBLE" : "",
           m & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ? " HOST_COHERENT" : "",
           m & VK_MEMORY_PROPERTY_HOST_CACHED_BIT ? " HOST_CACHED" : "",
           m & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT ? " LAZILY_ALLOCATED" : "");
    vkh_buf_release(b);
    if (missing) return fail("%d required items missing", missing);
    if (!(m & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) return fail("the readback memory is not HOST_CACHED");
    return 0;
}

/* ---- 2, 3. pack and unpack ---- */
typedef struct { uint32_t dim[4], sh[4], bits[4]; } pk_t;   /* the shaders' PK */

static vkh_pipe_t *g_pack, *g_unpack;

static int pipes_compute(void)
{
    if (g_pack) return 0;
    static const vkh_binding_t b[2] = { { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT },
                                        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT } };
    vkh_layout_desc_t l = { b, 2, sizeof(pk_t) };
    g_pack = vkh_pipe_compute(gta2_spv_selftest_pack, gta2_spv_selftest_pack_size, &l);
    g_unpack = vkh_pipe_compute(gta2_spv_selftest_unpack, gta2_spv_selftest_unpack_size, &l);
    return g_pack && g_unpack ? 0 : fail("the pack and unpack pipelines failed");
}

/* A w x h surface of `bpp` bits, rows `pitch` bytes apart, unpacked into an RGBA8 target and
 * packed back: every row's first w * bpp / 8 bytes must come back. masks[]: R, G, B, A. */
static int pack_unpack(int w, int h, int pitch, int bpp, const uint32_t masks[4])
{
    if (pipes_compute() != 0) return -1;
    pk_t k = { { (uint32_t)w, (uint32_t)h, (uint32_t)pitch, (uint32_t)bpp }, { 0 }, { 0 } };
    uint32_t keep = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t m = masks[i];
        keep |= m;
        while (m && !(m & 1)) m >>= 1, k.sh[i]++;
        while (m & 1) m >>= 1, k.bits[i]++;
    }
    size_t n = (size_t)pitch * (size_t)h, row = (size_t)w * (size_t)bpp / 8;
    VkBufferUsageFlags bu = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                            VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    vkh_buf_t *in = vkh_buf_new(n, bu, VKH_HOST_READ), *out = vkh_buf_new(n, bu, VKH_HOST_READ);
    vkh_tex_t *t = vkh_tex_new(VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
                               VKH_TEX_SAMPLED | VKH_TEX_STORAGE | VKH_TEX_ATTACHMENT | VKH_TEX_TRANSFER);
    if (!in || !out || !t) return fail("no buffers or target");
    uint8_t *src = vkh_buf_map(in), *dst = vkh_buf_map(out);
    for (size_t i = 0; i < n; i += 4) {          /* pixels with no bits outside the masks */
        uint32_t r = next_rand();
        uint32_t v = bpp == 16 ? ((r & keep & 0xffff) | ((r >> 16) & keep) << 16) : (r & keep);
        memcpy(src + i, &v, 4);
    }
    memset(dst, 0, n);
    vkh_cmd_t *c = vkh_cmd_begin();
    vkh_set_pipe(c, g_unpack);
    vkh_set_tex(c, 0, t, VK_NULL_HANDLE);
    vkh_set_buf(c, 1, vkh_buf_handle(in), 0, n);
    vkh_set_bytes(c, VK_SHADER_STAGE_COMPUTE_BIT, 0, &k, sizeof k);
    vkh_dispatch(c, (uint32_t)(w + 15) / 16, (uint32_t)(h + 15) / 16);
    vkh_set_pipe(c, g_pack);                     /* the bindings and bytes stay, as Metal's */
    vkh_set_buf(c, 1, vkh_buf_handle(out), 0, n);
    vkh_dispatch(c, (uint32_t)(w + 15) / 16, (uint32_t)(h + 15) / 16);
    vkh_commit(c);
    vkh_wait(c);
    vkh_poll();
    int rc = 0;
    for (int y = 0; y < h && rc == 0; y++)
        if (memcmp(src + (size_t)y * pitch, dst + (size_t)y * pitch, row) != 0) {
            for (size_t x = 0; x < row; x++)
                if (src[(size_t)y * pitch + x] != dst[(size_t)y * pitch + x]) {
                    rc = fail("row %d byte %zu: 0x%02x came back 0x%02x", y, x, src[(size_t)y * pitch + x],
                              dst[(size_t)y * pitch + x]);
                    break;
                }
        }
    vkh_buf_release(in);
    vkh_buf_release(out);
    vkh_tex_release(t);
    return rc;
}

static int t_565(void)
{
    static const uint32_t m[4] = { 0xf800, 0x07e0, 0x001f, 0 };
    g_rand = 1;
    return pack_unpack(61, 37, 128, 16, m);
}

static int t_8888(void)
{
    static const uint32_t rgb[4] = { 0xff0000, 0xff00, 0xff, 0 }, argb[4] = { 0xff0000, 0xff00, 0xff, 0xff000000u };
    g_rand = 1;
    if (pack_unpack(61, 37, 256, 32, rgb) != 0) return -1;
    if (pack_unpack(61, 37, 256, 32, argb) != 0) {
        char w[sizeof g_why];
        snprintf(w, sizeof w, "%s", g_why);
        return fail("with alpha: %s", w);
    }
    return 0;
}

/* ---- 4, 5, 6. passes ---- */
typedef struct { float pos[4], col[4]; } vtx_t;  /* selftest.vert's inputs */

static vkh_pipe_t *gfx_pipe(const uint32_t *fs, size_t fs_n, VkFormat depth, const vkh_binding_t *b, int nb,
                            const VkPipelineColorBlendAttachmentState *blend)
{
    static const VkVertexInputAttributeDescription attrs[2] = {
        { .location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = 0 },
        { .location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32A32_SFLOAT, .offset = 16 },
    };
    vkh_gfx_desc_t d = { .vs = gta2_spv_selftest_vert, .vs_n = gta2_spv_selftest_vert_size, .fs = fs, .fs_n = fs_n,
                         .layout = { b, nb, 0 }, .attrs = attrs, .nattrs = 2, .stride = sizeof(vtx_t),
                         .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, .colors = { VK_FORMAT_R8G8B8A8_UNORM },
                         .ncolor = 1, .depth = depth };
    if (blend) d.blend[0] = *blend;
    return vkh_pipe_graphics(&d);
}

static vkh_tex_t *target(int w, int h)
{
    return vkh_tex_new(VK_FORMAT_R8G8B8A8_UNORM, w, h, 1,
                       VKH_TEX_SAMPLED | VKH_TEX_STORAGE | VKH_TEX_ATTACHMENT | VKH_TEX_TRANSFER);
}

/* n vertices into c's ring, bound. */
static void vertices(vkh_cmd_t *c, const vtx_t *v, int n)
{
    VkBuffer b;
    VkDeviceSize off;
    void *p = vkh_transient(c, sizeof *v * (size_t)n, 16, &b, &off);
    memcpy(p, v, sizeof *v * (size_t)n);
    vkh_set_vertices(c, b, off);
}

static void quad(vtx_t *v, float x0, float y0, float x1, float y1, float z, const float col[4])
{
    const float xy[6][2] = { { x0, y0 }, { x1, y0 }, { x1, y1 }, { x0, y0 }, { x1, y1 }, { x0, y1 } };
    for (int i = 0; i < 6; i++) {
        v[i] = (vtx_t){ { xy[i][0], xy[i][1], z, 1 }, { 0 } };
        memcpy(v[i].col, col, sizeof v[i].col);
    }
}

/* The target's pixels into host memory, RGBA bytes. */
static uint8_t *read_back(vkh_tex_t *t, vkh_buf_t **keep)
{
    int w = vkh_tex_w(t), h = vkh_tex_h(t);
    *keep = vkh_buf_new((size_t)w * (size_t)h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VKH_HOST_READ);
    if (!*keep) return NULL;
    vkh_cmd_t *c = vkh_cmd_begin();
    vkh_copy_tex_to_buf(c, t, *keep, w, h);
    vkh_commit(c);
    vkh_wait(c);
    vkh_poll();
    return vkh_buf_map(*keep);
}

static int t_blend(void)
{
    VkPipelineColorBlendAttachmentState bl = {
        .blendEnable = VK_TRUE, .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .colorBlendOp = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
        .alphaBlendOp = VK_BLEND_OP_ADD, .colorWriteMask = 0xf };
    vkh_pipe_t *p = gfx_pipe(gta2_spv_selftest_color, gta2_spv_selftest_color_size, VK_FORMAT_UNDEFINED, NULL, 0, &bl);
    vkh_tex_t *t = target(64, 64);
    if (!p || !t) return fail("no pipeline or target");
    /* One triangle whose right edge is x = 0 (the target's middle) and which covers the whole left half. */
    const float red[4] = { 1, 0, 0, 128 / 255.0f };
    vtx_t v[3] = { { { -2, -1, 0, 1 }, { 0 } }, { { 0, -1, 0, 1 }, { 0 } }, { { 0, 3, 0, 1 }, { 0 } } };
    for (int i = 0; i < 3; i++) memcpy(v[i].col, red, sizeof red);
    vkh_cmd_t *c = vkh_cmd_begin();
    vkh_attach_t a = { .tex = t, .load = VKH_CLEAR, .clear = { 0, 0, 1, 1 } };
    vkh_pass_begin(c, &a, 1, NULL);
    vkh_set_pipe(c, p);
    vertices(c, v, 3);
    vkh_draw(c, 0, 3);
    vkh_pass_end(c);
    vkh_commit(c);
    vkh_buf_t *rb;
    uint8_t *px = read_back(t, &rb);
    if (!px) return fail("no readback");
    const uint8_t *q = px + (32 * 64 + 16) * 4, *r = px + (32 * 64 + 48) * 4;
    int rc = 0;
    if (abs(q[0] - 128) > 1 || q[1] != 0 || abs(q[2] - 127) > 1)
        rc = fail("pixel (16,32) is (%d,%d,%d), not (128,0,127)", q[0], q[1], q[2]);
    else if (r[0] != 0 || r[1] != 0 || r[2] != 255)
        rc = fail("pixel (48,32), outside the triangle, is (%d,%d,%d), not the clear (0,0,255)", r[0], r[1], r[2]);
    printf("vkh selftest: pass_blend: (16,32) = (%d,%d,%d,%d), (48,32) = (%d,%d,%d,%d)\n", q[0], q[1], q[2], q[3],
           r[0], r[1], r[2], r[3]);
    vkh_buf_release(rb);
    vkh_tex_release(t);
    return rc;
}

static int t_depth(void)
{
    vkh_pipe_t *p = gfx_pipe(gta2_spv_selftest_color, gta2_spv_selftest_color_size, VK_FORMAT_D32_SFLOAT, NULL, 0, NULL);
    vkh_tex_t *t = target(64, 64);
    vkh_tex_t *z = vkh_tex_new(VK_FORMAT_D32_SFLOAT, 64, 64, 1, VKH_TEX_ATTACHMENT | VKH_TEX_TRANSIENT);
    if (!p || !t || !z) return fail("no pipeline, target or depth");
    const float green[4] = { 0, 1, 0, 1 }, red[4] = { 1, 0, 0, 1 };
    vtx_t v[12];
    quad(v, -0.5f, -0.5f, 0.5f, 0.5f, 0.5f, green);
    quad(v + 6, -0.75f, -0.75f, 0.75f, 0.75f, 0.7f, red);
    vkh_cmd_t *c = vkh_cmd_begin();
    vkh_attach_t a = { .tex = t, .load = VKH_CLEAR, .clear = { 0, 0, 0, 1 } };
    vkh_attach_t da = { .tex = z, .load = VKH_CLEAR, .clear = { 1.0f }, .store = VKH_DONTCARE };
    vkh_pass_begin(c, &a, 1, &da);
    vkh_set_pipe(c, p);
    vkh_set_depth(c, 1, 1, VK_COMPARE_OP_LESS);
    vertices(c, v, 12);
    vkh_draw(c, 0, 6);
    vkh_draw(c, 6, 6);
    vkh_pass_end(c);
    vkh_commit(c);
    vkh_buf_t *rb;
    uint8_t *px = read_back(t, &rb);
    if (!px) return fail("no readback");
    const uint8_t *q = px + (32 * 64 + 32) * 4, *r = px + (32 * 64 + 4) * 4;
    int rc = 0;
    if (q[0] != 0 || q[1] != 255 || q[2] != 0)
        rc = fail("the centre is (%d,%d,%d), not green", q[0], q[1], q[2]);
    else if (r[0] != 0 || r[1] != 0 || r[2] != 0)
        rc = fail("pixel (4,32), outside both quads, is (%d,%d,%d), not black", r[0], r[1], r[2]);
    else if (px[(32 * 64 + 10) * 4] != 255)
        rc = fail("pixel (10,32), where only the red quad is, is not red");
    vkh_buf_release(rb);
    vkh_tex_release(t);
    vkh_tex_release(z);
    return rc;
}

static int t_texture(void)
{
    static const vkh_binding_t b[1] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT } };
    vkh_pipe_t *p = gfx_pipe(gta2_spv_selftest_tex, gta2_spv_selftest_tex_size, VK_FORMAT_UNDEFINED, b, 1, NULL);
    vkh_tex_t *t = target(4, 4), *tx = vkh_tex_new(VK_FORMAT_B8G8R8A8_UNORM, 4, 4, 1, VKH_TEX_SAMPLED);
    VkSampler s = vkh_sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 1);
    if (!p || !t || !tx || !s) return fail("no pipeline, target, texture or sampler");
    uint8_t texels[4][4][4];                     /* B, G, R, A */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++) {
            texels[y][x][0] = (uint8_t)(16 * x + 1), texels[y][x][1] = (uint8_t)(16 * y + 2);
            texels[y][x][2] = (uint8_t)(200 + x + 4 * y), texels[y][x][3] = (uint8_t)(255 - 7 * (x + 4 * y));
        }
    unsigned bugs0 = vkh_bugs();
    vkh_cmd_t *c = vkh_cmd_begin();
    if (vkh_tex_replace(c, tx, 0, 0, 4, 4, texels, 16) != 0) return fail("vkh_tex_replace refused");
    vkh_use(c, tx, VKH_USE_SAMPLED);
    vtx_t v[6];
    const float none[4] = { 0 };
    quad(v, -1, -1, 1, 1, 0, none);
    vkh_attach_t a = { .tex = t, .load = VKH_DONTCARE };
    vkh_pass_begin(c, &a, 1, NULL);
    vkh_set_pipe(c, p);
    vkh_set_tex(c, 0, tx, s);
    vertices(c, v, 6);
    vkh_draw(c, 0, 6);
    vkh_pass_end(c);
    vkh_commit(c);
    vkh_buf_t *rb;
    uint8_t *px = read_back(t, &rb);
    if (!px) return fail("no readback");
    int rc = 0;
    if (vkh_bugs() != bugs0) rc = fail("%u hazard bugs counted on a texture made ready", vkh_bugs() - bugs0);
    for (int y = 0; y < 4 && rc == 0; y++)
        for (int x = 0; x < 4 && rc == 0; x++) {
            const uint8_t *q = px + (y * 4 + x) * 4, *e = texels[y][x];
            if (q[0] != e[2] || q[1] != e[1] || q[2] != e[0] || q[3] != e[3])
                rc = fail("pixel (%d,%d) is (%d,%d,%d,%d), the texel (%d,%d,%d,%d)", x, y, q[0], q[1], q[2], q[3],
                          e[2], e[1], e[0], e[3]);
        }
    vkh_buf_release(rb);
    if (rc != 0) return rc;

    /* The hazard rule: the target, last a copy source, sampled inside a pass without vkh_use. */
    vkh_tex_t *other = target(4, 4);
    c = vkh_cmd_begin();
    vkh_attach_t a2 = { .tex = other, .load = VKH_CLEAR };
    vkh_pass_begin(c, &a2, 1, NULL);
    vkh_set_pipe(c, p);
    vkh_set_tex(c, 0, t, s);                     /* counted, not drawn */
    vkh_pass_end(c);
    vkh_commit(c);
    vkh_wait(c);
    vkh_poll();
    if (vkh_bugs() != bugs0 + 1)
        rc = fail("sampling a texture not made ready inside a pass counted %u bugs, not 1", vkh_bugs() - bugs0);
    else
        printf("vkh selftest: texture_fetch: the hazard rule counted the unready texture (a [vkh] line above)\n");
    vkh_tex_release(other);
    vkh_tex_release(t);
    vkh_tex_release(tx);
    return rc;
}

/* ---- 7. the ring ---- */
static int g_order[8], g_norder;
static void on_done(void *arg) { if (g_norder < 8) g_order[g_norder++] = (int)(intptr_t)arg; }

static int t_ring(void)
{
    size_t n = VKH_RING_BYTES / 4 * 3;
    vkh_buf_t *dst[3];
    VkBuffer ring[3];
    vkh_cmd_t *last = NULL;
    g_norder = 0;
    for (int i = 0; i < 3; i++) {
        dst[i] = vkh_buf_new(n, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VKH_HOST_READ);
        if (!dst[i]) return fail("no readback buffer %d", i);
        vkh_cmd_t *c = vkh_cmd_begin();
        VkBuffer b;
        VkDeviceSize off;
        uint32_t *p = vkh_transient(c, n, 256, &b, &off);
        if (!p) return fail("vkh_transient refused %zu bytes", n);
        if (off + n > VKH_RING_BYTES) return fail("commit %d's slice ends past the ring", i);
        ring[i] = b;                             /* the ring each time: no buffer of its own */
        if (i > 0 && ring[i] != ring[0]) return fail("commit %d got a buffer of its own, not the ring", i);
        for (size_t j = 0; j < n / 4; j++) p[j] = (uint32_t)j * 2654435761u ^ (uint32_t)(i + 1) * 0x9e3779b9u;
        vkh_copy_buf(c, b, off, dst[i], n);
        vkh_on_done(c, on_done, (void *)(intptr_t)i);
        vkh_commit(c);
        last = c;
    }
    vkh_wait(last);
    vkh_poll();
    int rc = 0;
    for (int i = 0; i < 3 && rc == 0; i++) {
        const uint32_t *q = vkh_buf_map(dst[i]);
        for (size_t j = 0; j < n / 4; j++)
            if (q[j] != ((uint32_t)j * 2654435761u ^ (uint32_t)(i + 1) * 0x9e3779b9u)) {
                rc = fail("commit %d's pattern differs at word %zu", i, j);
                break;
            }
    }
    if (rc == 0 && (g_norder != 3 || g_order[0] != 0 || g_order[1] != 1 || g_order[2] != 2))
        rc = fail("vkh_on_done ran %d times, order %d %d %d", g_norder, g_order[0], g_order[1], g_order[2]);
    for (int i = 0; i < 3; i++) vkh_buf_release(dst[i]);
    return rc;
}

/* ---- 8. the pipeline cache ---- */
static int t_cache(void)
{
    if (vkh_cache_save() != 0) return fail("vkh_cache_save failed");
    const char *line = strstr(g_initlog, "[vkh] pipeline cache: ");
    if (!line) return fail("no pipeline cache line in the init log");
    char text[256];
    size_t len = strcspn(line, "\n");
    snprintf(text, sizeof text, "%.*s", (int)(len < sizeof text ? len : sizeof text - 1), line);
    if (g_again) {
        unsigned long long n = 0;
        char from[160] = "";
        if (sscanf(text, "[vkh] pipeline cache: %llu bytes from %159s", &n, from) != 2 || n == 0)
            return fail("run again, the init log says '%s', not the cache read back", text);
    } else if (strcmp(text, "[vkh] pipeline cache: none yet") != 0) {
        return fail("first run, the init log says '%s', not 'none yet'", text);
    }
    return 0;
}

/* ---- 9. buffers across commits ---- */
/* A GPU write in one commit, read by the GPU in the next; then a write after that read, in a third.
 * Four commits in a row with no wait between: A writes pattern 1 into a device-local buffer, B copies
 * it out, C writes pattern 2 over it, E copies it out. B must see pattern 1 (written before, and not
 * yet overwritten by C), E pattern 2. Each commit holds one buffer access only, so every dependency
 * here is the one vkh_commit records. */
static uint32_t pat(int k, size_t j) { return (uint32_t)j * 0x01000193u ^ (uint32_t)k * 0x85ebca6bu; }

static int t_buffers(void)
{
    const size_t n = (size_t)2 << 20;
    vkh_buf_t *d = vkh_buf_new(n, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, VKH_DEVICE);
    vkh_buf_t *r1 = vkh_buf_new(n, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VKH_HOST_READ);
    vkh_buf_t *r2 = vkh_buf_new(n, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VKH_HOST_READ);
    if (!d || !r1 || !r2) return fail("no buffers");
    memset(vkh_buf_map(r1), 0, n);
    memset(vkh_buf_map(r2), 0, n);
    vkh_cmd_t *last = NULL;
    for (int step = 0; step < 4; step++) {
        vkh_cmd_t *c = vkh_cmd_begin();
        if (step == 0 || step == 2) {            /* the GPU writes d */
            VkBuffer b;
            VkDeviceSize off;
            uint32_t *p = vkh_transient(c, n, 256, &b, &off);
            if (!p) return fail("vkh_transient refused %zu bytes", n);
            for (size_t j = 0; j < n / 4; j++) p[j] = pat(step / 2 + 1, j);
            vkh_copy_buf(c, b, off, d, n);
        } else {                                 /* the GPU reads d */
            vkh_copy_buf(c, vkh_buf_handle(d), 0, step == 1 ? r1 : r2, n);
        }
        vkh_commit(c);
        last = c;
    }
    vkh_wait(last);
    vkh_poll();
    int rc = 0;
    const uint32_t *q1 = vkh_buf_map(r1), *q2 = vkh_buf_map(r2);
    for (size_t j = 0; j < n / 4 && rc == 0; j++) {
        if (q1[j] != pat(1, j)) rc = fail("the read after the first write: word %zu is 0x%08x, not 0x%08x", j, q1[j], pat(1, j));
        else if (q2[j] != pat(2, j)) rc = fail("the read after the second write: word %zu is 0x%08x, not 0x%08x", j, q2[j], pat(2, j));
    }
    vkh_buf_release(d);
    vkh_buf_release(r1);
    vkh_buf_release(r2);
    return rc;
}

/* ---- 10. recording into an older command buffer ---- */
/* Two command buffers open; the newer one uses a texture, then the older one does: one bug. The second
 * use is a read in the same layout, so it records no barrier and the GPU work stays valid; then both
 * are committed in begin order, which counts nothing more. */
static int t_record_rule(void)
{
    vkh_tex_t *t = target(4, 4);
    if (!t) return fail("no texture");
    unsigned bugs0 = vkh_bugs();
    vkh_cmd_t *c0 = vkh_cmd_begin(), *c1 = vkh_cmd_begin();
    vkh_use(c1, t, VKH_USE_SAMPLED);
    if (vkh_bugs() != bugs0) return fail("a use in the newest command buffer counted a bug");
    vkh_use(c0, t, VKH_USE_SAMPLED);
    unsigned after = vkh_bugs() - bugs0;
    vkh_commit(c0);
    vkh_commit(c1);
    vkh_wait(c1);
    vkh_poll();
    vkh_tex_release(t);
    if (after != 1) return fail("a use in the older command buffer counted %u bugs, not 1", after);
    if (vkh_bugs() != bugs0 + 1) return fail("the commits in begin order counted %u more bugs", vkh_bugs() - bugs0 - 1);
    printf("vkh selftest: record_order_rule: the use in the older command buffer was counted (a [vkh] line above)\n");
    return 0;
}

int main(int argc, char **argv)
{
    const char *cache = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--again") == 0) g_again = 1;
        else if (strcmp(argv[i], "--cache") == 0 && i + 1 < argc) cache = argv[++i];
        else {
            fprintf(stderr, "usage: %s --cache PATH [--again]\n", argv[0]);
            return 2;
        }
    }
    if (!cache) {
        fprintf(stderr, "usage: %s --cache PATH [--again]\n", argv[0]);
        return 2;
    }
    setenv("VKH_SELFTEST_CACHE", cache, 1);
    setvbuf(stdout, NULL, _IOLBF, 0);
    static const struct { const char *name; int (*fn)(void); } tests[] = {
        { "probe", t_probe }, { "pack_unpack_565", t_565 }, { "pack_unpack_8888", t_8888 },
        { "pass_blend", t_blend }, { "depth", t_depth }, { "texture_fetch", t_texture },
        { "transient_ring", t_ring }, { "pipeline_cache", t_cache },
        { "buffers_across_commits", t_buffers }, { "record_order_rule", t_record_rule },
    };
    int ok = 0, up = 1;
    for (size_t i = 0; i < sizeof tests / sizeof tests[0]; i++) {
        g_why[0] = 0;
        int rc = up ? tests[i].fn() : fail("no device (probe failed)");
        if (i == 0 && rc != 0) up = 0;
        if (rc == 0) {
            printf("vkh selftest: %s ok\n", tests[i].name);
            ok++;
        } else {
            printf("vkh selftest: %s FAIL (%s)\n", tests[i].name, g_why);
        }
    }
    if (up) printf("vkh selftest: %u bugs counted in all (2 expected: texture_fetch's and record_order_rule's)\n",
                   vkh_bugs());
    vkh_shutdown();
    int all = (int)(sizeof tests / sizeof tests[0]);
    printf("vkh selftest: %d of %d ok\n", ok, all);
    return ok == all ? 0 : 1;
}
