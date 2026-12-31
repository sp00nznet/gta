/*
 * d3d_vulkan.c - GTA2 on Android (docs/android.md), stage 2: Direct3D's
 * drawing on the GPU through Vulkan, on the helper src/android/vk (vkh):
 * the renderer d3d_gpu.h describes, in place of d3d_raster.c. It is the
 * Android counterpart of win32hle's d3d_metal.m (GTA2 build), function for
 * function and with its logic; a comment marks each place where Vulkan asks
 * for something Metal does by itself.
 *
 * Every surface Direct3D draws into gets a texture (RGBA8, whatever the
 * surface's own format), and its z-buffer a depth texture. Triangles go in
 * batches: consecutive ones with the same state are one draw. The fragment
 * shader (shaders/d3d.frag) is d3d_raster.c's shade() - stage 0's colour and
 * alpha operations, colour key, alpha test, specular and fog - with the
 * texture read texel by texel as it reads it, so both renderers draw alike;
 * blending and the depth test are the GPU's own.
 *
 * Pixels go between memory and the GPU through a host-visible buffer, packed
 * and unpacked by two compute kernels into the surface's own format. Down
 * when DirectDraw is about to touch a surface; up when a surface changed in
 * memory since the GPU last had it, before the GPU draws into it, unless the
 * first thing drawn is a clear of all of it. A blit with either end on the
 * GPU is drawn there; and a flip starts the new front down without waiting,
 * into a ring of 8 buffers, for the presenter to show when it is there
 * (hle_dd_frame_hook). So the game does not wait for the GPU in a frame.
 *
 * Metal to vkh: a command buffer is vkh_cmd_t (commit, waitUntilCompleted,
 * status: vkh_commit, vkh_wait, vkh_done; retain and release as Metal's);
 * the vertex pool is the helper's per-commit ring (vkh_transient), taken in
 * chunks; replaceRegion is vkh_tex_replace, staged into the command buffer's
 * prologue (a texture never changes under queued work: a new one per content
 * generation, as Metal makes); setFragmentBytes is push constants, except
 * the lights, a uniform buffer from the ring written again only when they
 * change within a command buffer. Inside a pass no barrier can be recorded,
 * so a render target a blit samples is made ready first (vkh_use), the open
 * pass closed for it.
 *
 * Not here yet (stage 2's later tasks): the GTA2 extensions of
 * d3d_metal.m - lazy locks, colour fills, the lights, ambient occlusion,
 * anisotropic filtering and soft shadows setters, the 3D view's triangle
 * hook and texel copies, hle_metal_at_target - and direct presentation (the
 * ring of textures). Their switches keep d3d_metal.m's initial values
 * (src/android/gta2_android_nogpu.c), so the paths they open stay closed,
 * as on a Mac where they are off. The [vk] stats (HLE_VKSTATS) come later.
 *
 * Threads: every call on the game thread, as vkh's.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "d3d_gpu.h"
#include "gta2_hle_extensions.h"
#include "d3d_vk.h"
#include "d3d_vert.spv.h"
#include "d3d_frag.spv.h"
#include "clear_frag.spv.h"
#include "blit_frag.spv.h"
#include "pack_comp.spv.h"
#include "unpack_comp.spv.h"
#include "keycopy_comp.spv.h"

/* ---- what this side keeps ---- */
/* The shaders' vertex (d3d.vert), 96 bytes: Metal's GV with uv and mask last, so every vec4 is 16-aligned. */
typedef struct { float p[4], dif[4], spec[4], wp[4], base[4], uv[2]; uint32_t mask[2]; } gv_t;
/* GTA2 build: per-pixel lighting. The lights d3ddll had for the batch being
 * drawn (the shaders' LS), and the lit vertices of the draw in progress. */
#define LIGHTS 64
typedef struct { float h[4]; float l[LIGHTS * 3][4]; } ls_t;
static ls_t g_ls;
static int g_lit_n;
static float g_lit_xy[4][2], g_lit_wp[4][3], g_lit_base[4][3];
static uint32_t g_lit_mask[2];
typedef struct { int32_t a[4], b[4], c[4], d[4]; float tf[4], fogc[4]; } gu_t;   /* ...and U */
typedef struct { uint32_t dim[4], sh[4], bits[4]; } gpk_t;               /* ...and PK */
typedef struct { int32_t d[4], s[4]; uint32_t key[4], sh[4], bits[4]; } gbu_t;   /* ...and BU */
_Static_assert(sizeof(gv_t) == 96, "d3d.vert's vertex is 96 bytes");
_Static_assert(sizeof(gu_t) == 96 && sizeof(gbu_t) <= 96, "U and BU sit before the target's size, at 96");
_Static_assert(sizeof(ls_t) == 16 * (1 + 3 * LIGHTS), "LS is std140: vec4 h, vec4 l[192]");
/* Push constants of every graphics pipeline: U (or BU) at 0, the target's size (the vertex stage's) at 96. */
#define PUSH_SIZE_AT 96u
#define PUSH_BYTES 104u

/* A surface on the GPU: as a render target (colour), a z-buffer (depth), or
 * a texture (tex and its colour key). */
typedef struct {
    surf_t *s;
    vkh_tex_t *color, *depth, *tex, *key;
    vkh_buf_t *xfer;                     /* the pixels on their way, in the surface's format... */
    size_t xfer_n;                       /* ...its size */
    uint32_t gen;                        /* s->gen when memory and colour last agreed */
    int stale;                           /* memory has the newer pixels, whatever gen says */
    int dirty;                           /* the GPU has the newer pixels */
    uint32_t tex_gen;                    /* the argb cache's gen that tex holds */
    int depth_new;                       /* depth texture never cleared yet */
    uint32_t epoch;                      /* passes begun on it */
    vkh_cmd_t *pending;                  /* a download under way, of the colour as it was at epoch... */
    uint32_t pending_epoch;              /* ...this */
    int tex_hd;                          /* GTA2 build: tex holds the host's bigger picture */
    int sampled;                         /* Vulkan: colour made ready for sampling (vkh_use), and not used since */
} grec_t;

static int g_on;
static VkSampler g_nearest;                                       /* texelFetch ignores it, Vulkan wants one */
static vkh_pipe_t *g_clear_pipe[2][2][2];                         /* [depth?][colour?][alpha?] */
static vkh_pipe_t *g_pack, *g_unpack;
static vkh_pipe_t *g_keycopy;                                     /* GTA2 build: the 3D view's copies (a later task) */
static vkh_pipe_t *g_blit_pipe[2][2];                             /* [depth?][alpha?] */
static vkh_tex_t *g_blank, *g_blank_key;                          /* bound when a draw has no texture */
typedef struct { int key; vkh_pipe_t *p; } pipe_ent_t;
static pipe_ent_t *g_pipes;                                       /* blend key -> pipeline */
static int g_npipes, g_cap_pipes;
static int g_cache_new;                                           /* pipelines made since the cache file was written */
static uint32_t g_cache_ms;                                       /* ...the last of them, then */

static vkh_cmd_t *g_cb;                                           /* being filled */
static vkh_cmd_t *g_last;                                         /* the last committed */
static int g_enc;                                                 /* a pass is open (Metal's render encoder) */
static surf_t *g_ts, *g_zs;                                       /* the pass's target and z-buffer */
static surf_t *g_draw_ts;                                         /* last render target drawn or cleared to */

/* GTA2's 3D view (d3d_vk.h): hle_vk_copy_texels' queued keycopy dispatches, and the triangle hook. */
typedef struct { vkh_tex_t *tex, *key, *dst; int32_t k[12]; } kcopy_t;
#define KCOPIES 4096
static kcopy_t g_kc[KCOPIES];
static int g_nkc;
int (*hle_vk_tri_hook)(const void *st, const void *a, const void *b, const void *c);

static grec_t **g_dirty;
static int g_ndirty, g_cap_dirty;

/* Vertex memory: chunks of the helper's per-commit ring, back when the GPU is done with the commit. */
#define VCHUNK (256u << 10)
static uint8_t *g_vb;                                             /* the chunk being filled, or NULL */
static VkBuffer g_vb_buf;
static VkDeviceSize g_vb_off;
static uint32_t g_voff;
/* The lights as the ring holds them for this command buffer (g_ls_ok), bound at each draw. */
static int g_ls_ok;
static VkBuffer g_ls_buf;
static VkDeviceSize g_ls_off;

/* The batch being gathered: one state, one kind of primitive. */
static rstate_t g_bst;
static int g_bkind = -1;                                          /* 0 triangles, 1 lines, 2 points */
static uint32_t g_bstart, g_bcount;

static int g_trace = -1;
static int trace(void) { if (g_trace < 0) g_trace = getenv("HLE_VKTRACE") != NULL; return g_trace; }

/* ---- records ---- */
static grec_t *rec(surf_t *s) {
    if (!s->gpu) {
        grec_t *r = (grec_t *)calloc(1, sizeof *r);
        if (!r) hle_fatal("[vk] no memory for a surface's record");
        r->s = s, r->stale = 1;
        s->gpu = r;
    }
    return (grec_t *)s->gpu;
}
static void rec_free(grec_t *r) {
    if (r->pending) vkh_cmd_release(r->pending);
    vkh_tex_release(r->color), vkh_tex_release(r->depth), vkh_tex_release(r->tex), vkh_tex_release(r->key);
    vkh_buf_release(r->xfer);
    free(r);
}
static void add_dirty(grec_t *r) {
    if (r->dirty) return;
    r->dirty = 1;
    if (g_ndirty == g_cap_dirty) {
        g_cap_dirty = g_cap_dirty ? g_cap_dirty * 2 : 16;
        g_dirty = (grec_t **)realloc(g_dirty, sizeof *g_dirty * (size_t)g_cap_dirty);
        if (!g_dirty) hle_fatal("[vk] no memory for the dirty list");
    }
    g_dirty[g_ndirty++] = r;
}
static void forget_dirty(grec_t *r) {
    for (int i = 0; i < g_ndirty; i++) if (g_dirty[i] == r) { g_dirty[i] = g_dirty[--g_ndirty]; break; }
}

/* A surface's format for the kernels. 0 if they cannot carry it. */
static int fmt_of(const surf_t *s, gpk_t *k) {
    if (s->bpp != 16 && s->bpp != 32) return 0;
    uint32_t m[4] = { s->rmask, s->gmask, s->bmask, s->amask };
    if (!s->pf_flags && !s->rmask) {
        if (s->bpp == 16) m[0] = 0xF800, m[1] = 0x07E0, m[2] = 0x001F, m[3] = 0;
        else m[0] = 0xFF0000, m[1] = 0xFF00, m[2] = 0xFF, m[3] = 0;
    }
    memset(k, 0, sizeof *k);
    k->dim[0] = (uint32_t)s->w, k->dim[1] = (uint32_t)s->h, k->dim[2] = (uint32_t)s->pitch, k->dim[3] = (uint32_t)s->bpp;
    for (int i = 0; i < 4; i++) {
        uint32_t v = m[i];
        int sh = 0, n = 0;
        if (v) { while (!(v & 1u)) v >>= 1, sh++; while (v & 1u) v >>= 1, n++; }
        k->sh[i] = (uint32_t)sh, k->bits[i] = (uint32_t)n;
    }
    return 1;
}
static int has_alpha(const surf_t *s) { gpk_t k; return fmt_of(s, &k) && k.bits[3]; }

/* ---- command buffers ---- */
static void end_pass(void);
static void encode_copies(void);
static void save_cache(int now);
static vkh_cmd_t *cb(void) {
    if (!g_cb) {
        vkh_cmd_t *c = vkh_cmd_begin();
        if (!c) hle_fatal("[vk] no command buffer to record into (vkh_cmd_begin failed)");
        g_cb = vkh_cmd_retain(c);
    }
    if (g_nkc && !g_enc) encode_copies();
    return g_cb;
}
static void commit(int wait) {
    end_pass();
    if (g_nkc) encode_copies();
    g_vb = NULL;                                         /* the ring takes it back when the GPU is done with it */
    g_ls_ok = 0;                                         /* the lights go into the next command buffer's ring */
    if (!g_cb) { if (wait && g_last) vkh_wait(g_last); return; }
    vkh_commit(g_cb);
    if (g_last) vkh_cmd_release(g_last);
    g_last = g_cb, g_cb = NULL;
    if (wait) vkh_wait(g_last);
    vkh_poll();                                          /* Vulkan: completions, the ring and released objects */
}

/* ---- textures ---- */
static vkh_tex_t *new_tex(VkFormat f, int w, int h, unsigned use) { return vkh_tex_new(f, w, h, 1, use); }
static void ensure_xfer(grec_t *r) {
    size_t n = (size_t)r->s->pitch * (size_t)r->s->h;
    if (r->xfer && r->xfer_n >= n) return;
    vkh_buf_release(r->xfer);
    r->xfer = vkh_buf_new(n, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VKH_HOST_READ);
    r->xfer_n = r->xfer ? n : 0;
}
static void dispatch(vkh_pipe_t *p, vkh_tex_t *t, vkh_buf_t *b, const gpk_t *k) {
    vkh_cmd_t *c = cb();
    if (p == g_pack) vkh_use(c, t, VKH_USE_STORAGE_R);  /* Vulkan: read only, so no write hazard is assumed */
    vkh_set_pipe(c, p);
    vkh_set_tex(c, 0, t, VK_NULL_HANDLE);
    vkh_set_buf(c, 1, vkh_buf_handle(b), 0, 0);          /* as 16-bit words... */
    vkh_set_buf(c, 2, vkh_buf_handle(b), 0, 0);          /* ...and as 32-bit ones */
    vkh_set_bytes(c, VK_SHADER_STAGE_COMPUTE_BIT, 0, k, sizeof *k);
    vkh_dispatch(c, (k->dim[0] + 15) / 16, (k->dim[1] + 15) / 16);
}
/* The render target's colour texture, made or remade to its size (NULL, logged by vkh, without memory). */
static grec_t *target(surf_t *s) {
    grec_t *r = rec(s);
    if (!r->color || vkh_tex_w(r->color) != s->w || vkh_tex_h(r->color) != s->h) {
        vkh_tex_release(r->color);
        r->color = new_tex(VK_FORMAT_R8G8B8A8_UNORM, s->w, s->h,
                           VKH_TEX_ATTACHMENT | VKH_TEX_SAMPLED | VKH_TEX_STORAGE | VKH_TEX_TRANSFER);
        r->stale = 1, r->sampled = 0;
    }
    return r;
}
static grec_t *zbuffer(surf_t *z) {
    grec_t *r = rec(z);
    if (!r->depth || vkh_tex_w(r->depth) != z->w || vkh_tex_h(r->depth) != z->h) {
        vkh_tex_release(r->depth);
        r->depth = new_tex(VK_FORMAT_D32_SFLOAT, z->w, z->h, VKH_TEX_ATTACHMENT);
        r->depth_new = 1;
    }
    return r;
}
/* The pixels in memory up to the GPU (outside any pass). */
static void upload(grec_t *r) {
    gpk_t k;
    if (fmt_of(r->s, &k)) {
        ensure_xfer(r);
        if (r->xfer) {
            memcpy(vkh_buf_map(r->xfer), r->s->px, (size_t)r->s->pitch * (size_t)r->s->h);
            dispatch(g_unpack, r->color, r->xfer, &k);
            r->sampled = 0;
        }
    }
    r->gen = r->s->gen, r->stale = 0;
}
/* A texture's pixels as d3d_raster_prepare left them (argb, keyed), or a
 * bigger picture of them the host gives instead (GTA2 build:
 * hle_metal_texture_hook, an HD pack's tile in its cache slot). NULL when
 * the surface has no argb cache, or (logged by vkh) no memory for a texture. */
static grec_t *texture(surf_t *s) {
    grec_t *r = rec(s);
    if (!s->argb) return NULL;
    int w = s->w, h = s->h;
    const uint32_t *argb = s->argb;
    const uint8_t *keyed = s->keyed;
    int hd = hle_metal_texture_hook && hle_metal_texture_hook(s, &w, &h, &argb, &keyed);
    if (!r->tex || !r->key || vkh_tex_w(r->tex) != w || vkh_tex_h(r->tex) != h) {
        vkh_tex_release(r->tex), vkh_tex_release(r->key);
        r->tex = new_tex(VK_FORMAT_B8G8R8A8_UNORM, w, h, VKH_TEX_SAMPLED);
        r->key = new_tex(VK_FORMAT_R8_UINT, w, h, VKH_TEX_SAMPLED);
        r->tex_gen = 0;
    }
    if (r->tex_gen != s->argb_gen || !r->tex_gen || r->tex_hd != hd) {
        if (r->tex_gen) {                                /* draws queued on the old pixels keep them */
            vkh_tex_release(r->tex), vkh_tex_release(r->key);
            r->tex = new_tex(VK_FORMAT_B8G8R8A8_UNORM, w, h, VKH_TEX_SAMPLED);
            r->key = new_tex(VK_FORMAT_R8_UINT, w, h, VKH_TEX_SAMPLED);
        }
        if (r->tex && r->key) {
            vkh_tex_replace(cb(), r->tex, 0, 0, w, h, argb, (size_t)w * 4);
            vkh_tex_replace(cb(), r->key, 0, 0, w, h, keyed, (size_t)w);
        }
        r->tex_gen = s->argb_gen, r->tex_hd = hd;
    }
    return r->tex && r->key ? r : NULL;
}

/* ---- passes ---- */
static void flush_batch(void);
static void end_pass(void) {
    if (!g_enc) {
        if (g_nkc) encode_copies();
        return;
    }
    vkh_pass_end(g_cb);
    g_enc = 0, g_ts = g_zs = NULL;
    if (g_nkc) encode_copies();
}
/* A pass drawing into t (and its z-buffer): its pixels go up first if
 * memory has newer ones, unless `whole` - all of it is about to be cleared.
 * 0, or -1 (nothing drawn) when there is no memory for its textures. */
static int begin_pass(surf_t *t, int whole) {
    surf_t *z = t->zbuf;
    if (g_enc && g_ts == t && g_zs == z) return 0;
    end_pass();
    grec_t *r = target(t), *zr = z ? zbuffer(z) : NULL;
    if (!r->color || (zr && !zr->depth)) return -1;
    if (whole) r->gen = t->gen, r->stale = 0;
    else if (!r->dirty && (r->stale || r->gen != t->gen)) upload(r);
    vkh_attach_t ca = { .tex = r->color, .load = VKH_LOAD, .store = VKH_LOAD };   /* stored: anything but VKH_DONTCARE */
    vkh_attach_t da = { 0 };
    if (zr) {
        da.tex = zr->depth, da.load = zr->depth_new ? VKH_CLEAR : VKH_LOAD, da.clear[0] = 1.0f, da.store = VKH_LOAD;
        zr->depth_new = 0;
    }
    vkh_cmd_t *c = cb();
    vkh_pass_begin(c, &ca, 1, zr ? &da : NULL);         /* depth clamped: vkh's pipelines with depth clamp */
    g_enc = 1;
    r->epoch++;
    r->sampled = 0;
    float size[2] = { (float)t->w, (float)t->h };
    vkh_set_bytes(c, VK_SHADER_STAGE_VERTEX_BIT, PUSH_SIZE_AT, size, sizeof size);
    g_ts = t, g_zs = z;
    add_dirty(r);
    return 0;
}

/* ---- pipelines ---- */
static VkBlendFactor factor(int f) {
    switch (f) {
    case 1: return VK_BLEND_FACTOR_ZERO;
    case 3: return VK_BLEND_FACTOR_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 7: return VK_BLEND_FACTOR_DST_ALPHA;
    case 8: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 9: return VK_BLEND_FACTOR_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case 11: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
/* The vertex (gv_t) as d3d.vert's attributes. */
static const VkVertexInputAttributeDescription k_attrs[7] = {
    { 0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0 },  { 1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16 },
    { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32 }, { 3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 48 },
    { 4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 64 }, { 5, 0, VK_FORMAT_R32G32_SFLOAT, 80 },
    { 6, 0, VK_FORMAT_R32G32_UINT, 88 },
};
/* The layouts: a draw's texture, colour key and lights; a clear's nothing; a blit's source; the kernels'. */
static const vkh_binding_t k_draw_bind[3] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
                                              { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT },
                                              { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_SHADER_STAGE_FRAGMENT_BIT } };
static const vkh_layout_desc_t k_draw_layout = { k_draw_bind, 3, PUSH_BYTES };
static const vkh_layout_desc_t k_clear_layout = { NULL, 0, PUSH_BYTES };
static const vkh_binding_t k_blit_bind[1] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_FRAGMENT_BIT } };
static const vkh_layout_desc_t k_blit_layout = { k_blit_bind, 1, PUSH_BYTES };
static const vkh_binding_t k_pk_bind[3] = { { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT },
                                            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT },
                                            { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_COMPUTE_BIT } };
static const vkh_layout_desc_t k_pk_layout = { k_pk_bind, 3, sizeof(gpk_t) };
static const vkh_binding_t k_kc_bind[3] = { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_COMPUTE_BIT },
                                            { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, VK_SHADER_STAGE_COMPUTE_BIT },
                                            { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_COMPUTE_BIT } };
static const vkh_layout_desc_t k_kc_layout = { k_kc_bind, 3, 48 };   /* KC: int4 s, d, n */
static vkh_pipe_t *make_pipe(const uint32_t *fs, size_t fs_n, const vkh_layout_desc_t *l, int depth, int blend, int src,
                             int dst, int write, int alpha, VkPrimitiveTopology topology) {
    vkh_gfx_desc_t d;
    memset(&d, 0, sizeof d);
    d.vs = gta2_spv_d3d_vert, d.vs_n = gta2_spv_d3d_vert_size, d.fs = fs, d.fs_n = fs_n, d.layout = *l;
    d.attrs = k_attrs, d.nattrs = 7, d.stride = sizeof(gv_t), d.topology = topology;
    d.colors[0] = VK_FORMAT_R8G8B8A8_UNORM, d.ncolor = 1;
    d.depth = depth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_UNDEFINED;
    VkPipelineColorBlendAttachmentState *b = &d.blend[0];
    b->colorWriteMask = !write ? 0 : alpha ? VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
                                                 VK_COLOR_COMPONENT_A_BIT
                                           : VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    b->colorBlendOp = b->alphaBlendOp = VK_BLEND_OP_ADD;
    if (blend) {
        VkBlendFactor s = factor(src), t = factor(dst);
        if (src == 12) s = VK_BLEND_FACTOR_SRC_ALPHA, t = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;   /* BOTHSRCALPHA */
        if (src == 13) s = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, t = VK_BLEND_FACTOR_SRC_ALPHA;   /* BOTHINVSRCALPHA */
        b->blendEnable = VK_TRUE;
        b->srcColorBlendFactor = b->srcAlphaBlendFactor = s;
        b->dstColorBlendFactor = b->dstAlphaBlendFactor = t;
    } else if (!write) {
        /* Vulkan: vkh reads an all-zero entry as "every channel"; blending one by zero keeps the mask empty. */
        b->blendEnable = VK_TRUE;
        b->srcColorBlendFactor = b->srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        b->dstColorBlendFactor = b->dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    }
    vkh_pipe_t *p = vkh_pipe_graphics(&d);
    if (!p) fprintf(stderr, "[vk] a pipeline failed (depth %d, blend %d %d %d, write %d, alpha %d, topology %d)\n", depth,
                    blend, src, dst, write, alpha, (int)topology);
    return p;
}
/* The draw pipeline of a state's key (Metal's key, and the topology), made the first time it is asked
 * for and kept, as d3d_metal.m's pipe_for keeps its dictionary's; NULL, logged, when it cannot be made.
 * hle_d3d_vulkan_enable makes the commonest one first (make_pipes), so d3d.frag is proven at enable. */
static vkh_pipe_t *draw_pipe(int depth, int alpha, int blend, int src, int dst, int kind) {
    int key = depth | alpha << 1 | blend << 2 | src << 3 | dst << 8 | kind << 16;
    for (int i = 0; i < g_npipes; i++) if (g_pipes[i].key == key) return g_pipes[i].p;
    static const VkPrimitiveTopology topo[3] = { VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
                                                 VK_PRIMITIVE_TOPOLOGY_POINT_LIST };
    vkh_pipe_t *p = make_pipe(gta2_spv_d3d_frag, gta2_spv_d3d_frag_size, &k_draw_layout, depth, blend, src, dst, 1, alpha,
                              topo[kind]);
    if (!p) return NULL;
    if (g_npipes == g_cap_pipes) {
        g_cap_pipes = g_cap_pipes ? g_cap_pipes * 2 : 32;
        g_pipes = (pipe_ent_t *)realloc(g_pipes, sizeof *g_pipes * (size_t)g_cap_pipes);
        if (!g_pipes) hle_fatal("[vk] no memory for the pipeline table");
    }
    g_pipes[g_npipes++] = (pipe_ent_t){ key, p };
    g_cache_new++, g_cache_ms = hle_ticks_ms();
    return p;
}
static vkh_pipe_t *pipe_for(const rstate_t *st, int kind) {
    int depth = st->target->zbuf != NULL, alpha = has_alpha(st->target);
    int blend = st->blend, src = blend ? st->srcblend : 0, dst = blend ? st->dstblend : 0;
    return draw_pipe(depth, alpha, blend, src, dst, kind);
}
/* Direct3D's compare functions (d3d_metal.m's make_ds): 1..8, the rest always. */
static VkCompareOp compare(int func) {
    static const VkCompareOp f[9] = { VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS,
        VK_COMPARE_OP_EQUAL, VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL,
        VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS };
    return f[func >= 0 && func <= 8 ? func : 0];
}
/* The pipeline cache file, written again once the pipelines made since have settled (2 s without a new one). */
static void save_cache(int now) {
    if (!g_cache_new || (!now && hle_ticks_ms() - g_cache_ms < 2000)) return;
    vkh_cache_save();
    g_cache_new = 0;
}

/* ---- vertices ---- */
static gv_t *vspace(uint32_t n) {
    uint32_t need = n * (uint32_t)sizeof(gv_t);
    if (!g_vb || g_voff + need > VCHUNK) {
        flush_batch();
        /* Vulkan: the ring replaces Metal's pool of buffers; past its size a commit gets buffers of its own. */
        g_vb = vkh_transient(cb(), VCHUNK, 256, &g_vb_buf, &g_vb_off);
        if (!g_vb) hle_fatal("[vk] no memory for %u KB of vertices", VCHUNK >> 10);
        g_voff = 0;
    }
    gv_t *p = (gv_t *)(g_vb + g_voff);
    g_voff += need;
    return p;
}
static void put(gv_t *o, const rvert_t *v, const rvert_t *col) {
    o->p[0] = v->x, o->p[1] = v->y, o->p[2] = v->z, o->p[3] = v->rhw;
    o->dif[0] = col->r, o->dif[1] = col->g, o->dif[2] = col->b, o->dif[3] = col->a;
    o->spec[0] = col->sr, o->spec[1] = col->sg, o->spec[2] = col->sb, o->spec[3] = v->fog;
    o->uv[0] = v->u, o->uv[1] = v->v;
    memset(o->wp, 0, sizeof o->wp), memset(o->base, 0, sizeof o->base), o->mask[0] = o->mask[1] = 0;
}
static int is_shadow(const rvert_t *v) {
    return v->r == 0 && v->g == 0 && v->b == 0 && fabsf(v->a * 255.0f - 160.0f) < 0.5f;
}
/* GTA2: a sprite's shadow (d3ddll draws it with the sprite's texture, black,
 * alpha 0xA0, blended by its alpha: sub_004BE060's quad at 0x004BE43B). */
static int is_sprite_shadow(const rstate_t *st, const rvert_t *va, const rvert_t *vb, const rvert_t *vc) {
    return st->blend && st->srcblend == 5 && st->dstblend == 6 && st->tex && !st->flat && is_shadow(va) && is_shadow(vb) &&
           is_shadow(vc);
}
/* The lit vertex at v's screen position, if the draw in progress has one. */
static int lit_of(const rvert_t *v) {
    for (int i = 0; i < g_lit_n; i++) if (g_lit_xy[i][0] == v->x && g_lit_xy[i][1] == v->y) return i;
    return -1;
}
/* The lights for this command buffer's draws: into its ring once, again after a change (bound at binding 2). */
static void bind_lights(vkh_cmd_t *c) {
    if (!g_ls_ok) {
        VkDeviceSize align = vkh_dev()->props.limits.minUniformBufferOffsetAlignment;
        void *p = vkh_transient(c, sizeof g_ls, align > 16 ? (size_t)align : 16, &g_ls_buf, &g_ls_off);
        if (!p) hle_fatal("[vk] no memory for the lights (%zu bytes)", sizeof g_ls);
        memcpy(p, &g_ls, sizeof g_ls);
        g_ls_ok = 1;
    }
    vkh_set_buf(c, 2, g_ls_buf, g_ls_off, sizeof g_ls);
}

static void flush_batch(void) {
    if (g_bkind < 0 || !g_bcount) { g_bkind = -1; return; }
    const rstate_t *st = &g_bst;
    int kind = g_bkind;
    uint32_t start = g_bstart, count = g_bcount;
    g_bkind = -1, g_bcount = 0;
    surf_t *t = st->target;
    vkh_pipe_t *p = pipe_for(st, kind);
    if (!p) return;
    if (begin_pass(t, 0) != 0) return;
    vkh_cmd_t *c = g_cb;
    vkh_set_pipe(c, p);
    int zon = st->zenable && t->zbuf, zf = st->zfunc >= 1 && st->zfunc <= 8 ? st->zfunc : 8;
    vkh_set_depth(c, zon, zon && st->zwrite != 0, compare(zf));
    vkh_set_scissor(c, st->clip_l, st->clip_t, st->clip_r - st->clip_l, st->clip_b - st->clip_t);
    gu_t u;
    memset(&u, 0, sizeof u);
    grec_t *tr = st->tex ? texture(st->tex) : NULL;
    static int point = -1;                               /* HLE_VK_POINT: nearest only, a diagnostic for comparisons */
    if (point < 0) point = getenv("HLE_VK_POINT") != NULL;
    u.a[0] = tr != NULL, u.a[1] = st->colorkey, u.a[2] = point ? 0 : st->bilinear, u.a[3] = st->wrap_u;
    u.b[0] = st->wrap_v, u.b[1] = st->colorop, u.b[2] = st->colorarg1, u.b[3] = st->colorarg2;
    u.c[0] = st->alphaop, u.c[1] = st->alphaarg1, u.c[2] = st->alphaarg2, u.c[3] = st->alphatest;
    u.d[0] = st->alphafunc, u.d[1] = st->specular, u.d[2] = st->fog;
    memcpy(u.tf, st->tfactor, sizeof u.tf);
    u.fogc[0] = st->fog_r, u.fogc[1] = st->fog_g, u.fogc[2] = st->fog_b, u.fogc[3] = st->alpharef;
    vkh_set_bytes(c, VK_SHADER_STAGE_FRAGMENT_BIT, 0, &u, sizeof u);
    bind_lights(c);
    vkh_set_tex(c, 0, tr ? tr->tex : g_blank, g_nearest);
    vkh_set_tex(c, 1, tr ? tr->key : g_blank_key, g_nearest);
    vkh_set_vertices(c, g_vb_buf, g_vb_off);
    vkh_draw(c, start, count);
}
/* Room for n more vertices of a kind in the batch, which st may end. */
static gv_t *batch(const rstate_t *st, int kind, uint32_t n) {
    if (g_bkind != kind || memcmp(&g_bst, st, sizeof *st)) flush_batch();
    gv_t *p = vspace(n);                                 /* a new chunk ends the batch too */
    if (g_bkind < 0) {
        g_bst = *st, g_bkind = kind, g_bcount = 0;
        g_bstart = (uint32_t)(((uint8_t *)p - g_vb) / sizeof(gv_t));
    }
    g_bcount += n;
    return p;
}

/* ---- the renderer ---- */
static void m_triangle(const rstate_t *st, const rvert_t *a, const rvert_t *b, const rvert_t *c) {
    if (!st->target) return;
    g_draw_ts = st->target;                              /* GTA2: hle_vk_at_target_ex's target with no pass open */
    float area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
    if (area == 0 || !isfinite(area)) return;
    /* Screen y runs down: a clockwise triangle has a positive area here. */
    if (st->cull == 2 && area > 0) return;
    if (st->cull == 3 && area < 0) return;
    /* GTA2 build, the 3D view (gta2_view3d_vk.c): each triangle that would be drawn, after the cull as on the Mac
     * (d3d_metal-present.patch), before it is batched; 1: not drawn. Read once: the exit clears it. */
    int (*hook)(const void *, const void *, const void *, const void *) = hle_vk_tri_hook;
    if (hook && hook(st, a, b, c)) return;
    gv_t *o = batch(st, 0, 3);
    put(&o[0], a, a), put(&o[1], b, st->flat ? a : b), put(&o[2], c, st->flat ? a : c);
    /* GTA2: a sprite's shadow, softened when asked (soft shadows' radius in g_ls.h[2]). */
    if (g_ls.h[2] > 0 && is_sprite_shadow(st, a, b, c))
        o[0].base[3] = o[1].base[3] = o[2].base[3] = 1;
    int ia, ib, ic;                                      /* GTA2: lit by d3ddll, lit per pixel instead */
    if (g_lit_n && hle_metal_pixel_lights && !st->flat && (ia = lit_of(a)) >= 0 && (ib = lit_of(b)) >= 0 &&
        (ic = lit_of(c)) >= 0) {
        int ix[3] = { ia, ib, ic };
        for (int k = 0; k < 3; k++) {
            memcpy(o[k].wp, g_lit_wp[ix[k]], sizeof g_lit_wp[0]), o[k].wp[3] = 1;
            memcpy(o[k].base, g_lit_base[ix[k]], sizeof g_lit_base[0]);
            o[k].mask[0] = g_lit_mask[0], o[k].mask[1] = g_lit_mask[1];
        }
    }
}
static void m_line(const rstate_t *st, const rvert_t *a, const rvert_t *b) {
    if (!st->target) return;
    if (a == b || (a->x == b->x && a->y == b->y)) {
        gv_t *o = batch(st, 2, 1);
        put(&o[0], a, a);
    } else {
        gv_t *o = batch(st, 1, 2);
        put(&o[0], a, a), put(&o[1], b, b);
    }
}
static void m_clear(surf_t *t, int l, int tp, int r, int b, uint32_t flags, uint32_t argb, float z) {
    if (!flags) return;
    g_draw_ts = t;
    /* The clear is a quad drawn in the pass, after the triangles queued
     * before it (flushed here first): it relies on staying in submission
     * order with them, as d3d_raster.c's clear follows its own queue. */
    flush_batch();
    int depth = t->zbuf != NULL, colour = (flags & 1) != 0;
    if ((flags & 2) && !depth && !colour) return;
    if (begin_pass(t, colour && l == 0 && tp == 0 && r == t->w && b == t->h) != 0) return;
    int alpha = has_alpha(t);
    vkh_cmd_t *c = g_cb;
    vkh_set_pipe(c, g_clear_pipe[depth][colour][1]);
    int dz = depth && (flags & 2);
    vkh_set_depth(c, dz, dz, VK_COMPARE_OP_ALWAYS);
    vkh_set_scissor(c, l, tp, r - l, b - tp);
    rvert_t v[4];
    memset(v, 0, sizeof v);
    float zz = z < 0 ? 0 : z > 1 ? 1 : z;
    float xs[4] = { (float)l, (float)r, (float)l, (float)r }, ys[4] = { (float)tp, (float)tp, (float)b, (float)b };
    for (int i = 0; i < 4; i++) {
        v[i].x = xs[i], v[i].y = ys[i], v[i].z = zz, v[i].rhw = 1;
        v[i].r = (float)((argb >> 16) & 0xFF) / 255.f, v[i].g = (float)((argb >> 8) & 0xFF) / 255.f;
        v[i].b = (float)(argb & 0xFF) / 255.f, v[i].a = alpha ? (float)(argb >> 24) / 255.f : 1.f;
    }
    gv_t *o = vspace(6);
    uint32_t start = (uint32_t)(((uint8_t *)o - g_vb) / sizeof(gv_t));
    put(&o[0], &v[0], &v[0]), put(&o[1], &v[1], &v[1]), put(&o[2], &v[2], &v[2]);
    put(&o[3], &v[1], &v[1]), put(&o[4], &v[3], &v[3]), put(&o[5], &v[2], &v[2]);
    vkh_set_vertices(c, g_vb_buf, g_vb_off);
    vkh_draw(c, start, 6);
}
/* ---- down to memory ----
 * A download packs the colour into the record's buffer; when it is done the
 * buffer goes to the pixels in memory, and the record is clean unless a pass
 * began on it since. */
static void start_download(grec_t *r) {
    gpk_t k;
    if (r->pending || !fmt_of(r->s, &k)) return;
    end_pass();
    ensure_xfer(r);
    if (!r->xfer) return;                                /* no memory (vkh said so): it stays on the GPU */
    dispatch(g_pack, r->color, r->xfer, &k);
    r->sampled = 0;
    r->pending = vkh_cmd_retain(cb()), r->pending_epoch = r->epoch;
}
static void finish_download(grec_t *r) {
    vkh_cmd_release(r->pending);
    r->pending = NULL;
    memcpy(r->s->px, vkh_buf_map(r->xfer), (size_t)r->s->pitch * (size_t)r->s->h);
    if (r->pending_epoch == r->epoch) r->dirty = 0, forget_dirty(r);
    hle_dd_mark(r->s);
    r->gen = r->s->gen, r->stale = 0;
}
/* One surface's pixels into memory, now: DirectDraw is about to touch it. */
static void m_touch(surf_t *s) {
    if (g_bkind >= 0 && (g_bst.tex == s || g_bst.target == s)) flush_batch();
    grec_t *r = (grec_t *)s->gpu;
    if (!r || !r->dirty) return;
    flush_batch();
    if (r->pending && r->pending_epoch != r->epoch) {    /* an older picture: it can wait */
        vkh_wait(r->pending);
        finish_download(r);
    }
    if (!r->pending) { start_download(r); commit(0); }
    if (!r->pending) { r->dirty = 0, forget_dirty(r); return; }   /* a format the kernels cannot carry: as it is */
    vkh_wait(r->pending);
    finish_download(r);
}
/* Every surface the GPU holds newer pixels of, into memory. */
static void m_sync(void) {
    flush_batch();
    end_pass();
    for (int i = 0; i < g_ndirty; i++)
        if (g_dirty[i]->pending && g_dirty[i]->pending_epoch != g_dirty[i]->epoch) {
            vkh_wait(g_dirty[i]->pending);
            finish_download(g_dirty[i--]);               /* it may have left the list */
        }
    for (int i = 0; i < g_ndirty; i++) start_download(g_dirty[i]);
    commit(1);
    while (g_ndirty) {
        grec_t *r = g_dirty[0];
        if (r->pending) finish_download(r);
        else r->dirty = 0, forget_dirty(r);             /* a format the kernels cannot carry: as it is */
    }
}
/* ---- what the presenter shows ----
 * Each flip starts the new front's picture down into one of the ring's
 * buffers, and the presenter shows the one the flip before started, which is
 * there by then: every frame shown once, in step with the flips, and the game
 * never waits for the GPU. With none on its way (the first flip, or one after
 * a flip of pixels from memory), the flip waits for its own. The front stays
 * newer on the GPU than in memory until DirectDraw touches it. */
#define RING 8
static vkh_buf_t *g_ring[RING];
static size_t g_ring_n[RING];
static vkh_cmd_t *g_ring_cb[RING];
static int g_show = -1, g_coming = -1;                            /* ring entries: shown, on its way */
static int g_show_new;                                            /* not yet seen by the presenter */
static uint32_t g_show_gen, g_flip_ms;
static surf_t *g_show_s;                                          /* the primary they are of */
static void show_none(void) { g_show = g_coming = -1, g_show_s = NULL; }
const vkh_dev_t *hle_vk_device(void) { return g_on ? vkh_dev() : NULL; }

/* The frame to show for the primary, or NULL for its own pixels. Also
 * finishes downloads that are done, waiting for none. */
static const uint8_t *m_frame(surf_t *p) {
    static int busy;
    if (busy) return NULL;
    busy = 1;
    for (int i = 0; i < g_ndirty; i++) {
        grec_t *r = g_dirty[i];
        if (r->pending && vkh_done(r->pending)) {
            finish_download(r);
            i = -1;                                      /* the list may have changed */
        }
    }
    busy = 0;
    if (g_show < 0 || p != g_show_s) return NULL;
    if (g_show_new) g_show_new = 0, g_show_gen = p->gen;  /* the flip's own mark: from here, any other is a change */
    else if (p->gen != g_show_gen) { show_none(); return NULL; }   /* written since, in memory */
    /* The game has stopped flipping: its last frame, once it is down. */
    if (g_coming >= 0 && g_coming != g_show && hle_ticks_ms() - g_flip_ms > 100 && vkh_done(g_ring_cb[g_coming]))
        g_show = g_coming;
    return (const uint8_t *)vkh_buf_map(g_ring[g_show]);
}
/* A ring entry to put the next frame in: never the one shown. */
static int ring_free(void) {
    for (int i = 0; i < RING; i++) {
        if (i == g_show) continue;
        return i;
    }
    return -1;
}
static void show_flip(grec_t *r) {
    gpk_t k;
    if (!fmt_of(r->s, &k)) { show_none(); return; }
    if (g_coming >= 0) {
        vkh_wait(g_ring_cb[g_coming]);                   /* started a frame ago: done by now */
        g_show = g_coming, g_show_s = r->s;
    }
    g_show_new = 1;                                      /* this flip's mark is not a change */
    int i = ring_free();
    if (i < 0) { show_none(); return; }
    end_pass();
    size_t n = (size_t)r->s->pitch * (size_t)r->s->h;
    if (!g_ring[i] || g_ring_n[i] < n) {
        vkh_buf_release(g_ring[i]);
        g_ring[i] = vkh_buf_new(n, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VKH_HOST_READ);
        g_ring_n[i] = g_ring[i] ? n : 0;
        if (!g_ring[i]) { show_none(); return; }         /* no memory (vkh said so): memory's pixels, as they are */
    }
    dispatch(g_pack, r->color, g_ring[i], &k);
    r->sampled = 0;
    commit(0);
    if (g_ring_cb[i]) vkh_cmd_release(g_ring_cb[i]);
    g_ring_cb[i] = vkh_cmd_retain(g_last);
    g_flip_ms = hle_ticks_ms();
    if (g_show < 0 || g_show_s != r->s) {               /* nothing to show yet (memory's pixels are older): this one, now */
        vkh_wait(g_ring_cb[i]);
        g_show = i, g_show_s = r->s, g_coming = -1;
        return;
    }
    g_coming = i;
}
static void m_end_scene(surf_t *t) {
    flush_batch();
    grec_t *r = t ? (grec_t *)t->gpu : NULL;
    if (t && t->primary && r && r->dirty) start_download(r);   /* drawn straight to the screen: show it */
    commit(0);
}

/* ---- DirectDraw's side ---- */
static void m_free(surf_t *s) {
    if (hle_metal_free_hook) hle_metal_free_hook(s);
    flush_batch();                                       /* a batch may draw with it */
    if (s == g_draw_ts) g_draw_ts = NULL;
    if (s == g_show_s) show_none();
    grec_t *r = (grec_t *)s->gpu;
    if (!r) return;
    forget_dirty(r);
    s->gpu = NULL;
    if (g_ts == s || g_zs == s) end_pass();
    commit(1);                                           /* nothing in flight may still read it */
    rec_free(r);
}
/* The pixels changed places: the records follow them, each still as far
 * ahead of or behind its pixels as it was. The new front's picture starts
 * down for the presenter. */
static void m_flip(surf_t *front, surf_t *back) {
    grec_t *f = (grec_t *)front->gpu, *b = (grec_t *)back->gpu;
    int f_ok = f && !f->stale && f->gen == front->gen, b_ok = b && !b->stale && b->gen == back->gen;
    flush_batch();
    end_pass();
    front->gpu = b, back->gpu = f;
    /* Newer on the GPU is never also newer in memory. Flip marks the front
     * (gen + 1) after this. */
    if (b) b->s = front, b->gen = front->gen + 1, b->stale = !b_ok && !b->dirty;
    if (f) f->s = back, f->gen = back->gen, f->stale = !f_ok && !f->dirty;
    if (b && b->dirty) show_flip(b);
    else show_none();
    save_cache(0);                                       /* Vulkan: the pipelines made so far, once they settle */
}
/* A blit on the GPU, when either end has newer pixels there: the
 * destination becomes the GPU's. Not for a surface onto itself, nor
 * between formats the kernels cannot carry. */
static int m_blit(surf_t *d, int dl, int dt, int dr, int db, surf_t *s, int sl, int st, int sr, int sb,
                  int keyed, uint32_t klo, uint32_t khi) {
    grec_t *rd = (grec_t *)d->gpu, *rs = (grec_t *)s->gpu;
    gpk_t kd, ks;
    if (s == d || !((rd && rd->dirty) || (rs && rs->dirty))) return 0;
    if (!fmt_of(d, &kd) || !fmt_of(s, &ks) || d->bpp != s->bpp) return 0;
    if (dr - dl <= 0 || db - dt <= 0 || sr - sl <= 0 || sb - st <= 0) return 1;
    flush_batch();
    if (!(rs && rs->dirty)) {                            /* the source's pixels up, if they are not there */
        end_pass();
        rs = target(s);
        if (!rs->color) return 1;                        /* no memory (vkh said so): nothing drawn */
        if (rs->stale || rs->gen != s->gen) upload(rs);
    }
    /* An empty destination is no pass at all: nothing changes. */
    if ((dl > d->w || dt > d->h || dr < 0 || db < 0)) return 1;
    /* Vulkan: the pass samples the source, made ready outside a pass (the open one closed first). */
    if (!rs->sampled) {
        end_pass();
        vkh_use(cb(), rs->color, VKH_USE_SAMPLED);
        rs->sampled = 1;
    }
    if (begin_pass(d, 0) != 0) return 1;
    vkh_cmd_t *c = g_cb;
    vkh_set_pipe(c, g_blit_pipe[d->zbuf != NULL][has_alpha(d)]);
    vkh_set_depth(c, 0, 0, VK_COMPARE_OP_ALWAYS);
    int l = dl < 0 ? 0 : dl, t = dt < 0 ? 0 : dt, r = dr > d->w ? d->w : dr, b = db > d->h ? d->h : db;
    if (l >= r || t >= b) return 1;
    vkh_set_scissor(c, l, t, r - l, b - t);
    gbu_t u;
    memset(&u, 0, sizeof u);
    u.d[0] = dl, u.d[1] = dt, u.d[2] = dr - dl, u.d[3] = db - dt;
    u.s[0] = sl, u.s[1] = st, u.s[2] = sr - sl, u.s[3] = sb - st;
    u.key[0] = (uint32_t)keyed, u.key[1] = klo, u.key[2] = khi;
    memcpy(u.sh, ks.sh, sizeof u.sh), memcpy(u.bits, ks.bits, sizeof u.bits);
    vkh_set_bytes(c, VK_SHADER_STAGE_FRAGMENT_BIT, 0, &u, sizeof u);
    vkh_set_tex(c, 0, rs->color, g_nearest);
    rvert_t v[4];
    memset(v, 0, sizeof v);
    float xs[4] = { (float)l, (float)r, (float)l, (float)r }, ys[4] = { (float)t, (float)t, (float)b, (float)b };
    for (int i = 0; i < 4; i++) v[i].x = xs[i], v[i].y = ys[i], v[i].rhw = 1;
    gv_t *o = vspace(6);
    uint32_t start = (uint32_t)(((uint8_t *)o - g_vb) / sizeof(gv_t));
    put(&o[0], &v[0], &v[0]), put(&o[1], &v[1], &v[1]), put(&o[2], &v[2], &v[2]);
    put(&o[3], &v[1], &v[1]), put(&o[4], &v[3], &v[3]), put(&o[5], &v[2], &v[2]);
    vkh_set_vertices(c, g_vb_buf, g_vb_off);
    vkh_draw(c, start, 6);
    return 1;
}

static const d3d_gpu_t g_vulkan = { "vulkan", m_triangle, m_line, m_clear, m_end_scene, m_sync };

/* ---- starting ---- */
/* The kernels and the clear and blit pipelines: 0, or -1 with why. */
static int make_pipes(char *why, size_t why_n) {
    g_pack = vkh_pipe_compute(gta2_spv_pack_comp, gta2_spv_pack_comp_size, &k_pk_layout);
    g_unpack = vkh_pipe_compute(gta2_spv_unpack_comp, gta2_spv_unpack_comp_size, &k_pk_layout);
    g_keycopy = vkh_pipe_compute(gta2_spv_keycopy_comp, gta2_spv_keycopy_comp_size, &k_kc_layout);
    if (!g_pack || !g_unpack || !g_keycopy) {
        snprintf(why, why_n, "the %s kernel", !g_pack ? "pack" : !g_unpack ? "unpack" : "keycopy");
        return -1;
    }
    for (int d = 0; d < 2; d++)
        for (int c = 0; c < 2; c++)
            for (int a = 0; a < 2; a++) {
                g_clear_pipe[d][c][a] = make_pipe(gta2_spv_clear_frag, gta2_spv_clear_frag_size, &k_clear_layout, d, 0, 0, 0,
                                                  c, a, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                if (!g_clear_pipe[d][c][a]) {
                    snprintf(why, why_n, "the clear pipeline (depth %d, colour %d, alpha %d)", d, c, a);
                    return -1;
                }
            }
    for (int d = 0; d < 2; d++)
        for (int a = 0; a < 2; a++) {
            g_blit_pipe[d][a] = make_pipe(gta2_spv_blit_frag, gta2_spv_blit_frag_size, &k_blit_layout, d, 0, 0, 0, 1, a,
                                          VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
            if (!g_blit_pipe[d][a]) {
                snprintf(why, why_n, "the blit pipeline (depth %d, alpha %d)", d, a);
                return -1;
            }
        }
    /* d3d.frag, the main shader: Metal compiles it with the library at enable, Vulkan's driver when a
     * pipeline is made, so one is made here (opaque triangles, no depth, no alpha: the commonest key,
     * kept in the table). The other states' pipelines are made when first drawn, as Metal's. */
    if (!draw_pipe(0, 0, 0, 0, 0, 0)) {
        snprintf(why, why_n, "the draw pipeline");
        return -1;
    }
    fprintf(stderr, "[vk] shaders ready: pack, unpack and keycopy kernels; clear, blit and draw pipelines\n");
    return 0;
}
/* The textures bound when a draw has none: one white texel, not keyed. 0, or -1 with why. */
static int make_blanks(char *why, size_t why_n) {
    g_nearest = vkh_sampler(VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0);
    g_blank = new_tex(VK_FORMAT_B8G8R8A8_UNORM, 1, 1, VKH_TEX_SAMPLED);
    g_blank_key = new_tex(VK_FORMAT_R8_UINT, 1, 1, VKH_TEX_SAMPLED);
    if (!g_nearest || !g_blank || !g_blank_key) {
        snprintf(why, why_n, "no %s", !g_nearest ? "sampler" : "1x1 texture");
        return -1;
    }
    uint32_t white = 0xFFFFFFFFu;
    uint8_t zero = 0;
    if (vkh_tex_replace(cb(), g_blank, 0, 0, 1, 1, &white, 4) != 0 ||
        vkh_tex_replace(cb(), g_blank_key, 0, 0, 1, 1, &zero, 1) != 0) {
        commit(1);
        snprintf(why, why_n, "the 1x1 textures' pixels");
        return -1;
    }
    commit(1);
    return 0;
}
/* A step failed: the line, and everything made so far gone. */
static int give_up(const char *step, const char *why) {
    fprintf(stderr, "[vk] %s failed (%s): software rendering\n", step, why);
    vkh_shutdown();                                      /* waits for the GPU; every pipeline, texture and buffer gone */
    g_cb = g_last = NULL;
    g_pack = g_unpack = g_keycopy = NULL;
    g_npipes = 0, g_cache_new = 0;                       /* the table's pipelines went with vkh_shutdown */
    memset(g_clear_pipe, 0, sizeof g_clear_pipe), memset(g_blit_pipe, 0, sizeof g_blit_pipe);
    g_blank = g_blank_key = NULL, g_nearest = VK_NULL_HANDLE;
    g_vb = NULL, g_ls_ok = 0, g_enc = 0, g_nkc = 0, g_draw_ts = NULL;
    return -1;
}

/* ---- GTA2's 3D view (d3d_vk.h) ---- */
int hle_vk_is_sprite_shadow(const void *st, const void *a, const void *b, const void *c) {
    return is_sprite_shadow((const rstate_t *)st, (const rvert_t *)a, (const rvert_t *)b, (const rvert_t *)c);
}

static void encode_copies(void) {
    int n = g_nkc;
    if (!n) return;
    g_nkc = 0;
    if (!g_cb) {
        vkh_cmd_t *c = vkh_cmd_begin();
        if (!c) hle_fatal("[vk] no command buffer for keycopy");
        g_cb = vkh_cmd_retain(c);
    }
    vkh_cmd_t *c = g_cb;
    vkh_set_pipe(c, g_keycopy);
    for (int i = 0; i < n; i++) {
        kcopy_t *kc = &g_kc[i];
        vkh_set_tex(c, 0, kc->tex, g_nearest);
        vkh_set_tex(c, 1, kc->key, g_nearest);
        vkh_set_tex(c, 2, kc->dst, VK_NULL_HANDLE);
        vkh_set_bytes(c, VK_SHADER_STAGE_COMPUTE_BIT, 0, kc->k, sizeof kc->k);
        vkh_dispatch(c, ((uint32_t)kc->k[2] + 15u) / 16u, ((uint32_t)kc->k[3] + 15u) / 16u);
    }
}

int hle_vk_copy_texels(void *tex, int x, int y, int w, int h, vkh_tex_t *dst, int dx, int dy) {
    surf_t *s = (surf_t *)tex;
    if (!s || !dst || !g_on || !g_keycopy || w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > s->w || y + h > s->h) return -1;
    if (dx < 0 || dy < 0 || dx + w > vkh_tex_w(dst) || dy + h > vkh_tex_h(dst) ||
        vkh_tex_format(dst) != VK_FORMAT_R8G8B8A8_UNORM)
        return -1;
    grec_t *r = texture(s);
    if (!r || !r->tex || !r->key) return -1;
    if (g_nkc == KCOPIES) end_pass();
    /* The copy keeps raw pointers (Metal retains them): they stay valid because a command buffer is open from here on.
     * A texture released before the copy is encoded (texture() recreating it, m_free) is freed only once every command
     * buffer open or committed at its release is done (vkh_tex_release), and this copy is encoded into that open one:
     * commit() and end_pass() encode the queue before anything else ends it. */
    cb();
    kcopy_t *kc = &g_kc[g_nkc++];
    kc->tex = r->tex, kc->key = r->key, kc->dst = dst;
    int32_t k[12] = { x, y, w, h, dx, dy, 0, 0, s->w, s->h, vkh_tex_w(r->tex), vkh_tex_h(r->tex) };
    memcpy(kc->k, k, sizeof k);
    return 0;
}

void hle_vk_at_target_ex(void (*fn)(vkh_cmd_t *cmd, vkh_tex_t *color, const uint32_t bits[4]), int whole) {
    if (!fn || !g_on) return;
    flush_batch();
    surf_t *t = g_ts ? g_ts : g_draw_ts;
    gpk_t k;
    if (!t || !fmt_of(t, &k)) return;
    if (!g_ts && begin_pass(t, whole) != 0) return;
    grec_t *r = (grec_t *)t->gpu;
    if (!r || !r->color) return;
    end_pass();
    r->sampled = 0;
    fn(cb(), r->color, k.bits);
    r->sampled = 0;
}

vkh_cmd_t *hle_vk_cmd(void) { return g_on ? cb() : NULL; }

int hle_d3d_vulkan_enable(void) {
    if (g_on) return 0;
    char step[32] = "", why[256] = "";
    vkh_init_t o = { getenv("GTA2_VK_CACHE"), getenv("GTA2_VK_FAIL") };
    if (vkh_init(&o, step, sizeof step, why, sizeof why) != 0) return give_up(step, why);
    if (make_pipes(why, sizeof why) != 0) return give_up("shaders", why);
    if (make_blanks(why, sizeof why) != 0) return give_up("textures", why);
    hle_dd_free_hook = m_free;
    hle_dd_flip_hook = m_flip;
    hle_dd_sync_hook = m_touch;
    hle_dd_blit_hook = m_blit;
    hle_dd_frame_hook = m_frame;
    hle_d3d_gpu = &g_vulkan;
    g_on = 1;
    const VkPhysicalDeviceProperties *pp = &vkh_dev()->props;
    fprintf(stderr, "[vk] drawing on %s (Vulkan %u.%u.%u)\n", pp->deviceName, VK_API_VERSION_MAJOR(pp->apiVersion),
            VK_API_VERSION_MINOR(pp->apiVersion), VK_API_VERSION_PATCH(pp->apiVersion));
    if (trace()) fprintf(stderr, "[vk] HLE_VKTRACE on\n");
    vkh_cache_save();                                    /* the kernels' and the clear and blit pipelines' */
    return 0;
}
