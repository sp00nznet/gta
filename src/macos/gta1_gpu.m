/*
 * gta1_gpu.m - GTA1's city drawn on the GPU, from the game's own fills.
 *
 * GTA1 draws its city in software with three fills (gta1_raster.c models
 * each, pixel for pixel, and checks the models against the game): block
 * faces, walls and polygons (the sprites, some blended over what is under
 * them). The models give each fill as spans, a row or a column whose pixels
 * each follow from a closed form (gta1_raster.h). Here the spans of one city
 * frame, in the order the game draws them, become one instanced draw: a quad
 * per span, a fragment per pixel finding its texel and colour on its own.
 * The target holds the frame's 16-bit words exactly (R16Uint), and blended
 * spans read the pixel under them where they are drawn (Apple GPUs keep
 * overlapping fragments in the order drawn). The texels and the shade and
 * blend tables are the game's memory, copied per frame by the 64 KB blocks
 * the spans use.
 *
 * --gpu-city (or GTA1_GPU=1) draws the city here in place of the game's
 * fills: each fill's spans are taken and the fill skipped, and where the HUD
 * goes over the city (or before a fill no model covers) they are drawn into
 * the frame itself. The frame's page is wrapped as a Metal buffer without a
 * copy (unified memory), so the GPU draws straight into the memory the game
 * then draws its HUD into and shows. Everything after the city (the HUD, the
 * effects, 60/120 FPS) runs as before. Where the page cannot be wrapped, the
 * frame is copied in and out.
 *
 * GTA1_GPU_CHECK=1 draws each city frame here as well, beside the game's
 * fills, from the frame as it was before the city went in, and compares it
 * with the game's where the HUD goes over it, every pixel; the game shows its
 * own frame. For tests. Built without ARC.
 */
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "gta1_raster.h"
#include "gta1_hd.h"

extern uint32_t g_rows_va;

/* A span as the shader takes it: the 64 KB blocks as slots in `mem`. */
typedef struct {
    int32_t x, y;
    uint32_t n, flags;                 /* 1 vertical, 2 opaque, 4 blend */
    uint32_t bytes;                    /* bl | bh << 8 | al << 16 | ah << 24 */
    uint32_t a0, a, b0, b;
    uint32_t page, lut, tab;           /* slot; slot << 8 | the shade (lut's low byte); slot */
    uint32_t rect;                     /* umin | umax << 8 | vmin << 16 | vmax << 24 (filtering) */
    uint32_t hd;                       /* 0, or the HD slice + 1 | orientation << 12 | its shade << 16 */
} gspan_t;

#define MAX_SLOTS 512                  /* 32 MB of blocks a frame at most */
static int g_mode = -1, g_up, g_dead;  /* 0 off, 1 check (GTA1_GPU_CHECK), 2 draw (--gpu-city, GTA1_GPU) */
static id<MTLDevice> g_dev;
static id<MTLCommandQueue> g_q;
static id<MTLRenderPipelineState> g_pipe;
static id<MTLTexture> g_target;
static int g_tw, g_th;
static id<MTLBuffer> g_mem, g_spans_buf;
static id<MTLTexture> g_no_hd;
static id<MTLSamplerState> g_smp;
static uint32_t g_tile_hd[MAX_SLOTS][16];   /* per slot's 16 tiles: what gta1_hd_tile said, + 1 (0: not asked) */
static size_t g_spans_cap;
static gspan_t *g_spans;
static size_t g_n, g_cap;
static int16_t g_slot_of[65536];       /* block -> slot + 1, this frame */
static uint16_t g_blocks[MAX_SLOTS];
static uint8_t g_whole[MAX_SLOTS];     /* the slot's block was read whole (so can be compared) */
static int g_nblocks, g_overflow, g_missed, g_in_city;
static uint16_t *g_start;              /* the frame before the city */
static size_t g_start_n;
static int g_sw, g_sh;
static uint64_t g_flushes, g_skipped, g_frames, g_bad_frames, g_bad_px, g_spans_total, g_unreadable;
static double g_ms;

static const char *k_src =
"#include <metal_stdlib>\n"
"using namespace metal;\n"
"struct GSpan { int x, y; uint n, flags, bytes, a0, a, b0, b, page, lut, tab, rect, hd; };\n"
"struct Opts { uint filter, hd, shadevis; };\n"
"struct VO { float4 pos [[position]]; uint span [[flat]]; };\n"
"vertex VO g1c_vs(uint vid [[vertex_id]], uint iid [[instance_id]],\n"
"                 const device GSpan *sp [[buffer(0)]], constant float2 &size [[buffer(1)]]) {\n"
"    GSpan s = sp[iid];\n"
"    float2 c = float2(vid & 1, vid >> 1);\n"
"    float2 ext = (s.flags & 1) ? float2(1, s.n) : float2(s.n, 1);\n"
"    float2 p = float2(s.x, s.y) + c * ext;\n"
"    VO o;\n"
"    o.pos = float4(p.x / size.x * 2 - 1, 1 - p.y / size.y * 2, 0, 1);\n"
"    o.span = iid;\n"
"    return o;\n"
"}\n"
"static uint hi32(uint base, uint k, uint add) {\n"       /* (base + k * add) >> 32, in 32 bits */
"    uint lo = k * add, hi = mulhi(k, add);\n"
"    return hi + (lo + base < lo ? 1u : 0u);\n"
"}\n"
"static uint word(const device uchar *m, uint at) { return uint(m[at]) | uint(m[at + 1]) << 8; }\n"
"static float3 rgb(uint c) { return float3((c >> 11) & 31, (c >> 5) & 63, c & 31) / float3(31, 63, 31); }\n"
"static uint pack565(float3 f) { uint3 q = uint3(round(saturate(f) * float3(31, 63, 31))); return q.x << 11 | q.y << 5 | q.z; }\n"
"static uint texel_at(int i, uint lo, uint hi, bool clamp_) {\n"       /* the tile repeats; a sprite ends at its edge */
"    return clamp_ ? uint(clamp(i, int(lo), int(hi))) : lo + (uint(i - int(lo)) & 63u);\n"
"}\n"
/* Smooth: the colour from the four texels round the sample point, through
 * the shade table and mixed in RGB; texel 0, where it means nothing drawn,
 * left out. Which pixels are drawn stays the game's (the nearest texel). */
"static uint smooth(GSpan s, uint k, uint u, uint v, const device uchar *mem) {\n"
"    float fu = float((s.a0 + k * s.a) >> 16) / 65536.0, fv = float((s.b0 + k * s.b) >> 16) / 65536.0;\n"
"    float su = float(u) + fu - 0.5, sv = float(v) + fv - 0.5;\n"
"    int iu = int(floor(su)), iv = int(floor(sv));\n"
"    float tu = su - float(iu), tv = sv - float(iv);\n"
"    bool cl = (s.flags & 8) != 0;\n"
"    uint umin = s.rect & 0xFF, umax = (s.rect >> 8) & 0xFF, vmin = (s.rect >> 16) & 0xFF, vmax = s.rect >> 24;\n"
"    float3 acc = 0; float wsum = 0;\n"
"    for (int dy = 0; dy < 2; dy++)\n"
"        for (int dx = 0; dx < 2; dx++) {\n"
"            uint uu = texel_at(iu + dx, umin, umax, cl), vv = texel_at(iv + dy, vmin, vmax, cl);\n"
"            uint t = mem[s.page * 65536 + (vv << 8) + uu];\n"
"            if (t == 0 && !(s.flags & 2)) continue;\n"
"            float w = (dx ? tu : 1 - tu) * (dy ? tv : 1 - tv);\n"
"            acc += w * rgb(word(mem, (s.lut >> 8) * 65536 + (t << 8) + (s.lut & 0xFF)));\n"
"            wsum += w;\n"
"        }\n"
"    return wsum > 0 ? pack565(acc / wsum) : 0xFFFFFFFFu;\n"
"}\n"
"fragment ushort g1c_fs(VO in [[stage_in]], const device GSpan *sp [[buffer(0)]],\n"
"                       const device uchar *mem [[buffer(1)]], constant Opts &opt [[buffer(2)]],\n"
"                       texture2d_array<float> hdt [[texture(0)]], sampler smp [[sampler(0)]],\n"
"                       ushort under [[color(0)]]) {\n"
"    GSpan s = sp[in.span];\n"
"    uint k = (s.flags & 1) ? uint(in.pos.y) - uint(s.y) : uint(in.pos.x) - uint(s.x);\n"
"    uint u = ((s.bytes & 0xFF) + k * ((s.bytes >> 16) & 0xFF) + hi32(s.a0, k, s.a)) & 0xFF;\n"
"    uint v = (((s.bytes >> 8) & 0xFF) + k * (s.bytes >> 24) + hi32(s.b0, k, s.b)) & 0xFF;\n"
"    uint texel = mem[s.page * 65536 + (v << 8) + u];\n"
"    if (texel == 0 && !(s.flags & 2)) discard_fragment();\n"
"    uint c = word(mem, (s.lut >> 8) * 65536 + (texel << 8) + (s.lut & 0xFF));\n"
"    if (opt.shadevis) { uint g = s.lut & 0xFF; return ushort((g >> 3) << 11 | (g >> 2) << 5 | (g >> 3)); }\n"
"    if (opt.hd && s.hd) {\n"                                /* the HD tile, turned as drawn, lit as the texel */
"        float fu = float((s.a0 + k * s.a) >> 16) / 65536.0, fv = float((s.b0 + k * s.b) >> 16) / 65536.0;\n"
"        float2 at;\n"
"        if (s.flags & 8) {\n"                                 /* a sprite: its rectangle, never turned */
"            uint umin = s.rect & 0xFF, vmin = (s.rect >> 16) & 0xFF;\n"
"            float2 size = float2(((s.rect >> 8) & 0xFF) - umin + 1, (s.rect >> 24) - vmin + 1);\n"
"            at = clamp((float2(float(u) - float(umin) + fu, float(v) - float(vmin) + fv)) / size, 0.0, 1.0);\n"
"        } else {\n"
"            float x = float((u - (s.rect & 0xFF)) & 63) + fu, y = float((v - ((s.rect >> 16) & 0xFF)) & 63) + fv;\n"
"            uint t = (s.hd >> 12) & 7;\n"
"            if (t & 4) x = 64 - x;\n"
"            for (uint r = 0; r < (t & 3); r++) { float nx = 64 - y; y = x; x = nx; }\n"
"            at = float2(x, y) / 64.0;\n"
"        }\n"
"        float4 q = hdt.sample(smp, at, (s.hd & 0xFFF) - 1);\n"   /* premultiplied: the clear texels round a sprite add nothing */
"        float3 hdc = q.a > 1.0 / 255 ? q.rgb / q.a : rgb(c);\n"
"        uint lb = (s.lut >> 8) * 65536 + (texel << 8);\n"
"        float3 now = rgb(word(mem, lb + (s.lut & 0xFF))), ref = rgb(word(mem, lb + ((s.hd >> 16) & 0xFF)));\n"
"        c = pack565(hdc * (now + 1.0 / 32) / (ref + 1.0 / 32));\n"
"    } else if (opt.filter) { uint f = smooth(s, k, u, v, mem); if (f != 0xFFFFFFFFu) c = f; }\n"
"    if (s.flags & 4) {\n"                                  /* sub_00499B39's blend, channel by channel */
"        uint t = s.tab * 65536, d = under;\n"
"        uint b = mem[t + ((c & 0x1F) << 8) + (d & 0x1F)];\n"
"        uint r = (uint(mem[t + ((c >> 11) << 8) + (d >> 11)]) << 3) & 0xFF;\n"
"        uint g = mem[t + (((c >> 5) & 0x3F) << 8) + ((d >> 5) & 0x3F)];\n"
"        c = ((r << 8 | b) + (g << 5)) & 0xFFFF;\n"
"    }\n"
"    return ushort(c);\n"
"}\n";

static int mode(void) {
    if (g_mode < 0) g_mode = getenv("GTA1_GPU_CHECK") ? 1 : getenv("GTA1_GPU") ? 2 : 0;
    return g_mode;
}
/* F10's City renderer and --gpu-city: taken at the next city frame's start,
 * never inside one (a frame's fills all go one way). */
static int g_mode_next = -1;
static int g_filter;                   /* F10's Texture filtering: 0 the game's texels, 1 smooth */
void gta1_gpu_filter(int on) { g_filter = on != 0; }
void gta1_gpu_set(int on) { g_mode_next = on ? 2 : 0; }
int gta1_gpu_wanted(void) { return mode() && !g_dead && g_in_city; }
int gta1_gpu_checking(void) { return mode() == 1; }

static void fail(const char *why) {
    if (!g_dead) fprintf(stderr, "[gpu] GTA1's city on the GPU: %s; off\n", why);
    g_dead = 1;
}

static int up(void) {
    if (g_up) return 0;
    g_up = 1;
    @autoreleasepool {
        g_dev = MTLCreateSystemDefaultDevice();
        if (!g_dev) return fail("no Metal device"), -1;
        g_q = [g_dev newCommandQueue];
        NSError *err = nil;
        id<MTLLibrary> lib = [g_dev newLibraryWithSource:[NSString stringWithUTF8String:k_src] options:nil error:&err];
        if (!lib) { fprintf(stderr, "[gpu] %s\n", err.localizedDescription.UTF8String); return fail("the shader did not build"), -1; }
        MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor new] autorelease];
        id<MTLFunction> vs = [lib newFunctionWithName:@"g1c_vs"], fs = [lib newFunctionWithName:@"g1c_fs"];
        d.vertexFunction = vs, d.fragmentFunction = fs;
        d.colorAttachments[0].pixelFormat = MTLPixelFormatR16Uint;
        g_pipe = [g_dev newRenderPipelineStateWithDescriptor:d error:&err];
        [vs release], [fs release], [lib release];
        if (!g_pipe) { fprintf(stderr, "[gpu] %s\n", err.localizedDescription.UTF8String); return fail("no pipeline"), -1; }
        g_mem = [g_dev newBufferWithLength:(NSUInteger)MAX_SLOTS * 65536 options:MTLResourceStorageModeShared];
        if (!g_mem) return fail("no memory for the texels"), -1;
        MTLTextureDescriptor *td = [[MTLTextureDescriptor new] autorelease];   /* bound when no HD tile is */
        td.textureType = MTLTextureType2DArray, td.pixelFormat = MTLPixelFormatRGBA8Unorm;
        td.width = 1, td.height = 1, td.arrayLength = 1, td.usage = MTLTextureUsageShaderRead;
        g_no_hd = [g_dev newTextureWithDescriptor:td];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor new] autorelease];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
        g_smp = [g_dev newSamplerStateWithDescriptor:sd];
        if (!g_no_hd || !g_smp) return fail("no sampler"), -1;
    }
    fprintf(stderr, g_mode == 1 ? "[gpu] GTA1's city drawn on the GPU beside the game's, and compared (GTA1_GPU_CHECK)\n"
                                : "[gpu] GTA1's city drawn on the GPU\n");
    return 0;
}

/* The slot for the 64 KB block holding va, copied in at first use: -1 when
 * full or not readable (vm_read refuses where the game has no memory). */
static int slot(uint32_t va, int fresh) {
    uint16_t blk = (uint16_t)(va >> 16);
    if (g_slot_of[blk]) {
        int s = g_slot_of[blk] - 1;
        if (!fresh || (g_whole[s] && !memcmp((const uint8_t *)g_mem.contents + (size_t)s * 65536,
                                              (const void *)&MEM8((uint32_t)blk << 16), 65536))) return s;
        g_slot_of[blk] = 0;                              /* changed since: a new copy */
    }
    if (g_nblocks == MAX_SLOTS) return g_overflow = 1, -1;
    int s = g_nblocks;
    mach_vm_size_t got = 0;
    uint8_t *dst = (uint8_t *)g_mem.contents + (size_t)s * 65536;
    kern_return_t kr = mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)&MEM8((uint32_t)blk << 16),
                                              65536, (mach_vm_address_t)(uintptr_t)dst, &got);
    g_whole[s] = kr == KERN_SUCCESS && got == 65536;
    if (!g_whole[s]) {
        /* part of it may be the game's: what can be read, by its 16 KB pages */
        memset(dst, 0, 65536);
        int any = 0;
        for (uint32_t o = 0; o < 65536; o += 16384) {
            got = 0;
            if (mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)&MEM8(((uint32_t)blk << 16) + o), 16384,
                                       (mach_vm_address_t)(uintptr_t)(dst + o), &got) == KERN_SUCCESS) any = 1;
        }
        if (!any) return g_unreadable++, -1;
    }
    g_blocks[s] = blk;
    memset(g_tile_hd[s], 0, sizeof g_tile_hd[s]);
    g_slot_of[blk] = (int16_t)(s + 1);
    g_nblocks++;
    return s;
}

/* `fresh`: the polygons' pages, which the game may write between two of them
 * (the sprites' are made up as they are drawn), are compared with their copy
 * at each one; the faces' and walls' change only by sub_0049B044. */
static void flush(void), unwrap(void);
/* A polygon's sprite, its rectangle in its page: dumped, and its HD one if
 * there is one. Each polygon, its page being made up as sprites are drawn. */
static uint32_t sprite_of(int ps, int ls, const span_t *sp) {
    if (!gta1_hd_on() && !gta1_hd_dumping()) return 0;
    if (sp->umax < sp->umin || sp->vmax < sp->vmin) return 0;
    const uint8_t *m = (const uint8_t *)g_mem.contents;
    return gta1_hd_sprite(g_dev, m + (size_t)ps * 65536 + (size_t)sp->vmin * 256 + sp->umin,
                          sp->umax - sp->umin + 1, sp->vmax - sp->vmin + 1, m + (size_t)ls * 65536, (uint8_t)sp->lut);
}
/* A block's tile (64 x 64 at umin, vmin of its page): dumped, and its HD
 * tile if there is one (gta1_hd.m). Once per slot and tile. */
static uint32_t hd_of(int ps, int ls, uint8_t umin, uint8_t vmin, uint8_t shade) {
    if (!gta1_hd_on() && !gta1_hd_dumping()) return 0;
    uint32_t *c = &g_tile_hd[ps][(vmin >> 6) << 2 | umin >> 6];
    if (!*c) {
        const uint8_t *m = (const uint8_t *)g_mem.contents;
        *c = gta1_hd_tile(g_dev, m + (size_t)ps * 65536 + (size_t)vmin * 256 + umin, m + (size_t)ls * 65536, shade) + 1;
    }
    return *c - 1;
}
int gta1_gpu_take(const span_t *s, size_t n, int fresh) {
    if (!gta1_gpu_wanted() || up() != 0) return 0;
    size_t had = g_n;
    uint32_t sprite_hd = 0;                              /* a polygon's spans share its sprite */
    for (size_t i = 0; i < n; i++) {
        int ps = slot(s[i].page, fresh && (i == 0 || s[i].page >> 16 != s[i - 1].page >> 16));
        int ls = slot(s[i].lut, 0), ts = s[i].blend ? slot(s[i].tab, 0) : 0;
        if (g_n == g_cap && ps >= 0 && ls >= 0 && ts >= 0) {
            size_t c = g_cap ? g_cap * 2 : 16384;
            gspan_t *grown = realloc(g_spans, c * sizeof *grown);
            if (grown) g_spans = grown, g_cap = c;
        }
        if (ps < 0 || ls < 0 || ts < 0 || g_n == g_cap) {
            /* this fill cannot go to the GPU: checking, the frame is not compared; drawing,
             * the spans before it are drawn and copied back, and the game's fill draws it */
            if (g_mode == 1) { g_missed = 1; return 0; }
            g_n = had;
            flush();
            return 0;
        }
        g_spans[g_n++] = (gspan_t){
            .x = s[i].x, .y = s[i].y, .n = s[i].n,
            .flags = (s[i].vertical ? 1u : 0u) | (s[i].opaque ? 2u : 0u) | (s[i].blend ? 4u : 0u),
            .bytes = (uint32_t)s[i].bl | (uint32_t)s[i].bh << 8 | (uint32_t)s[i].al << 16 | (uint32_t)s[i].ah << 24,
            .a0 = s[i].a0, .a = s[i].a, .b0 = s[i].b0, .b = s[i].b,
            .page = (uint32_t)ps, .lut = (uint32_t)ls << 8 | (s[i].lut & 0xFFu), .tab = (uint32_t)ts,
            .rect = (uint32_t)s[i].umin | (uint32_t)s[i].umax << 8 | (uint32_t)s[i].vmin << 16 | (uint32_t)s[i].vmax << 24,
            .hd = s[i].clamp ? (i == 0 ? (sprite_hd = sprite_of(ps, ls, &s[i])) : sprite_hd)
                             : hd_of(ps, ls, s[i].umin, s[i].vmin, (uint8_t)s[i].lut) };
        if (s[i].clamp) g_spans[g_n - 1].flags |= 8u;
    }
    return g_mode == 2;                                  /* drawing: the game's fill is skipped */
}

/* The top of sub_0049B044 (tools/patch_gen.py): a tile copied, turned, into
 * the cache of turned tiles, 64 rows down from dst - 63. The blocks it
 * writes are copied again when next used; the spans before keep the copy
 * they read, as the game's fills did. */
void gta1_gpu_tile_written(uint32_t dst) {
    if (!g_in_city) return;
    g_slot_of[(uint16_t)((dst - 0x3Fu) >> 16)] = 0;
    g_slot_of[(uint16_t)((dst + 0x3F00u) >> 16)] = 0;
}

/* A fill the models do not cover is about to draw: checking, the frame
 * cannot be compared; drawing, what is pending goes in first. */
void gta1_gpu_missed(void) {
    if (!g_in_city) return;
    if (g_mode == 1) g_missed = 1;
    else flush();
}

/* The frame's pixels by its row table. */
static int frame(int *w, int *h) {
    const uint8_t *px;
    const uint32_t *pal;
    int pitch, bpp;
    return hle_dd_frame(&px, w, h, &pitch, &bpp, &pal, NULL) && bpp == 16 && *w > 0 && *h > 0;
}
static const uint16_t *row(int y) { return (const uint16_t *)&MEM8(MEM32(g_rows_va + 4u * (uint32_t)y)); }
/* The rows' pitch when they lie one after another, else 0. */
static size_t rows_pitch(int h) {
    if (h < 2) return 0;
    ptrdiff_t p = (const uint8_t *)row(1) - (const uint8_t *)row(0);
    if (p <= 0) return 0;
    for (int y = 2; y < h; y++) if ((const uint8_t *)row(y) - (const uint8_t *)row(0) != p * y) return 0;
    return (size_t)p;
}

/* The top of the city's draw (sub_004389F0, tools/patch_gen.py): the frame
 * as it is, and the spans start again. */
void gta1_gpu_city(void) {
    if (g_in_city) flush();                              /* a city draw left before the HUD: its spans go in */
    g_in_city = 0;
    if (g_mode_next >= 0 && mode() != 1) {               /* (checking stays checking) */
        if (g_mode != g_mode_next) fprintf(stderr, "[gpu] the city drawn by the %s\n", g_mode_next ? "GPU" : "game's own fills");
        g_mode = g_mode_next;
    }
    g_mode_next = -1;
    static double last;
    double now = CACurrentMediaTime();
    if (now - last > 0.5) unwrap();
    last = now;
    if (!mode() || g_dead || !frame(&g_sw, &g_sh)) return;
    for (int i = 0; i < g_nblocks; i++) g_slot_of[g_blocks[i]] = 0;
    g_nblocks = 0, g_n = 0, g_missed = 0, g_overflow = 0;
    g_in_city = 1;
    if (g_mode != 1) return;
    size_t need = (size_t)g_sw * (size_t)g_sh;
    if (g_start_n < need) {
        free(g_start);
        if (!(g_start = malloc(need * 2))) { g_start_n = 0; return; }
        g_start_n = need;
    }
    for (int y = 0; y < g_sh; y++) memcpy(g_start + (size_t)y * g_sw, row(y), (size_t)g_sw * 2);
}

/* The pending spans drawn over the target, which first takes the frame:
 * `start` (checking: the frame before the city), else the frame's rows as
 * they are (drawing: the game's fills have not touched them). 0, or -1. */
static int encode(id<MTLTexture> t, int w, int h);
static int render(int w, int h, const uint16_t *start) {
    if (!g_target || g_tw != w || g_th != h) {
        [g_target release];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Uint
                                                                                     width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
        td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        g_target = [g_dev newTextureWithDescriptor:td];
        if (!g_target) return fail("no target"), -1;
        g_tw = w, g_th = h;
    }
    size_t pitch = start ? (size_t)w * 2 : rows_pitch(h);
    if (start || pitch)
        [g_target replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0
                      withBytes:start ? (const void *)start : (const void *)row(0) bytesPerRow:pitch];
    else
        for (int y = 0; y < h; y++)
            [g_target replaceRegion:MTLRegionMake2D(0, (NSUInteger)y, (NSUInteger)w, 1) mipmapLevel:0
                          withBytes:row(y) bytesPerRow:(NSUInteger)w * 2];
    return encode(g_target, w, h);
}

/* The pending spans drawn into t (which holds the frame already). 0, or -1. */
static int encode(id<MTLTexture> t, int w, int h) {
    size_t bytes = (g_n ? g_n : 1) * sizeof(gspan_t);
    if (g_spans_cap < bytes) {
        [g_spans_buf release];
        g_spans_buf = [g_dev newBufferWithLength:bytes options:MTLResourceStorageModeShared];
        if (!g_spans_buf) { g_spans_cap = 0; return fail("no memory for the spans"), -1; }
        g_spans_cap = bytes;
    }
    if (g_n) memcpy(g_spans_buf.contents, g_spans, g_n * sizeof(gspan_t));
    id<MTLCommandBuffer> c = [g_q commandBuffer];
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = t;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:rp];
    if (g_n) {
        float size[2] = { (float)w, (float)h };
        [e setRenderPipelineState:g_pipe];
        [e setVertexBuffer:g_spans_buf offset:0 atIndex:0];
        [e setVertexBytes:size length:sizeof size atIndex:1];
        [e setFragmentBuffer:g_spans_buf offset:0 atIndex:0];
        [e setFragmentBuffer:g_mem offset:0 atIndex:1];
        static int vis = -1;
        if (vis < 0) vis = getenv("GTA1_GPU_SHADEVIS") != NULL;   /* each pixel its face's shade, as grey (tests) */
        uint32_t opts[3] = { g_mode == 2 ? (uint32_t)g_filter : 0,   /* checking: the game's texels, always */
                             g_mode == 2 && gta1_hd_texture() ? 1u : 0u, g_mode == 2 ? (uint32_t)vis : 0 };
        [e setFragmentBytes:opts length:sizeof opts atIndex:2];
        [e setFragmentTexture:gta1_hd_texture() ? (id<MTLTexture>)gta1_hd_texture() : g_no_hd atIndex:0];
        [e setFragmentSamplerState:g_smp atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangleStrip vertexStart:0 vertexCount:4 instanceCount:g_n];
    }
    [e endEncoding];
    [c commit];
    [c waitUntilCompleted];
    if (c.status != MTLCommandBufferStatusCompleted) return fail("a frame did not draw"), -1;
    g_spans_total += g_n;
    g_n = 0;
    return 0;
}

/* The frame's own memory as a texture the GPU draws into: the page its rows
 * lie in, wrapped without a copy (unified memory). One per page (the game
 * flips between two), made again if the page moves or changes size; nil
 * when the rows are not one block, or the alignment does not allow it. */
#define WRAPS 4
static struct { uintptr_t at; size_t pitch; int w, h; id<MTLBuffer> buf; id<MTLTexture> tex; } g_wrap[WRAPS];
static int g_wrap_next, g_wrap_off;
static id<MTLTexture> frame_texture(int w, int h) {
    if (g_wrap_off) return nil;
    size_t pitch = rows_pitch(h);
    if (!pitch) return nil;
    uintptr_t at = (uintptr_t)row(0);
    for (int i = 0; i < WRAPS; i++)
        if (g_wrap[i].tex && g_wrap[i].at == at && g_wrap[i].pitch == pitch && g_wrap[i].w == w && g_wrap[i].h == h) return g_wrap[i].tex;
    size_t page = (size_t)getpagesize(), align = [g_dev minimumLinearTextureAlignmentForPixelFormat:MTLPixelFormatR16Uint];
    uintptr_t base = at & ~(uintptr_t)(page - 1);
    size_t off = at - base, len = (off + pitch * (size_t)h + page - 1) & ~(page - 1);
    /* the pages round the frame must be the game's, readable: vm_read says */
    uint8_t probe;
    mach_vm_size_t got = 0;
    if (off % align || pitch % align ||
        mach_vm_read_overwrite(mach_task_self(), base + len - 1, 1, (mach_vm_address_t)(uintptr_t)&probe, &got) != KERN_SUCCESS) {
        g_wrap_off = 1;
        fprintf(stderr, "[gpu] the frame's memory cannot be drawn into directly; copied in and out instead\n");
        return nil;
    }
    int i = g_wrap_next++ % WRAPS;
    [g_wrap[i].tex release], [g_wrap[i].buf release];
    g_wrap[i].tex = nil;
    g_wrap[i].buf = [g_dev newBufferWithBytesNoCopy:(void *)base length:len options:MTLResourceStorageModeShared deallocator:nil];
    if (!g_wrap[i].buf) return nil;
    MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR16Uint
                                                                                 width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    td.storageMode = MTLStorageModeShared;
    g_wrap[i].tex = [g_wrap[i].buf newTextureWithDescriptor:td offset:off bytesPerRow:pitch];
    g_wrap[i].at = at, g_wrap[i].pitch = pitch, g_wrap[i].w = w, g_wrap[i].h = h;
    return g_wrap[i].tex;
}

/* The pages may go: a mode set frees the surfaces, and one made after may
 * lie at the same address. A mode is only set from the front end, so the
 * wraps go whenever the city has not been drawn for half a second. */
static void unwrap(void) {
    for (int i = 0; i < WRAPS; i++) [g_wrap[i].tex release], [g_wrap[i].buf release], g_wrap[i].tex = nil, g_wrap[i].buf = nil;
}

/* Drawing: the pending spans drawn into the frame (in place, or drawn and
 * copied back). */
static void flush(void) {
    if (g_mode != 2 || !g_up || g_dead || !g_n) return;
    int w, h;
    if (!frame(&w, &h)) { g_n = 0; return; }
    @autoreleasepool {
        double t0 = CACurrentMediaTime();
        id<MTLTexture> t = frame_texture(w, h);
        if (t) {
            if (encode(t, w, h) == 0) g_ms += (CACurrentMediaTime() - t0) * 1000.0, g_flushes++;
            return;
        }
        if (render(w, h, NULL) != 0) return;
        size_t pitch = rows_pitch(h);
        if (pitch)
            [g_target getBytes:(void *)row(0) bytesPerRow:pitch fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0];
        else
            for (int y = 0; y < h; y++)
                [g_target getBytes:(void *)row(y) bytesPerRow:(NSUInteger)w * 2
                        fromRegion:MTLRegionMake2D(0, (NSUInteger)y, (NSUInteger)w, 1) mipmapLevel:0];
        g_ms += (CACurrentMediaTime() - t0) * 1000.0;
        g_flushes++;
    }
}

/* The city drawn, the HUD not yet (the top of sub_00483390). Drawing: the
 * city's spans go into the frame. Checking: drawn over the frame from before
 * the city, and compared with the game's. */
void gta1_gpu_city_done(void) {
    if (!g_in_city) return;
    int w, h;
    if (g_mode == 2) {
        flush();
        g_in_city = 0;
        if (++g_frames % 1000 == 0)
            fprintf(stderr, "[gpu] %llu city frames drawn on the GPU (%llu spans), %.2f ms a frame%s\n",
                    (unsigned long long)g_frames, (unsigned long long)g_spans_total, g_ms / (double)g_frames,
                    g_wrap_off ? " with the copies in and out" : ", into the frame's own memory");
        return;
    }
    g_in_city = 0;
    if (g_dead || !g_up || !frame(&w, &h) || w != g_sw || h != g_sh) return;
    if (g_missed || g_overflow) {
        if (g_skipped++ < 5) fprintf(stderr, "[gpu] a frame's spans could not all be had (%s); not compared\n",
                                     g_overflow ? "too many blocks" : "a fill not modelled, or a block not readable");
        return;
    }
    @autoreleasepool {
        double t0 = CACurrentMediaTime();
        if (render(w, h, g_start) != 0) return;
        g_ms += (CACurrentMediaTime() - t0) * 1000.0;
        /* every pixel against the game's */
        uint16_t *got = malloc((size_t)w * (size_t)h * 2);
        if (!got) return;
        [g_target getBytes:got bytesPerRow:(NSUInteger)w * 2 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0];
        uint64_t bad = 0;
        int fx = -1, fy = -1;
        for (int y = 0; y < h; y++) {
            const uint16_t *want = row(y), *have = got + (size_t)y * w;
            for (int x = 0; x < w; x++)
                if (have[x] != want[x]) { if (fx < 0) fx = x, fy = y; bad++; }
        }
        {   /* GTA1_GPU_SHOTS=DIR: the first frame that differs, as the GPU drew it, the game did, and before the city (tests) */
            const char *dir = getenv("GTA1_GPU_SHOTS");
            static int shot;
            if (dir && bad && !shot++) {
                const uint16_t *imgs[3] = { got, NULL, g_start };
                const char *names[3] = { "gpu", "game", "start" };
                for (int i = 0; i < 3; i++) {
                    char path[1024];
                    snprintf(path, sizeof path, "%s/city-%s.ppm", dir, names[i]);
                    FILE *f = fopen(path, "wb");
                    if (!f) continue;
                    fprintf(f, "P6\n%d %d\n255\n", w, h);
                    for (int y = 0; y < h; y++)
                        for (int x = 0; x < w; x++) {
                            uint16_t v = imgs[i] ? imgs[i][(size_t)y * w + x] : row(y)[x];
                            uint8_t c[3] = { (uint8_t)((v >> 11) << 3), (uint8_t)(((v >> 5) & 63) << 2), (uint8_t)((v & 31) << 3) };
                            fwrite(c, 1, 3, f);
                        }
                    fclose(f);
                }
            }
        }
        free(got);
        g_frames++, g_bad_frames += bad != 0, g_bad_px += bad;
        if (bad && g_bad_frames <= 5) fprintf(stderr, "[gpu] frame %llu: %llu pixels differ, the first at %d,%d\n",
                                              (unsigned long long)g_frames, (unsigned long long)bad, fx, fy);
        if (g_frames % 100 == 0)
            fprintf(stderr, "[gpu] check: %llu city frames drawn on the GPU (%llu spans, %d blocks this one, %.2f ms a frame); "
                    "%llu frames and %llu pixels differ from the game's\n", (unsigned long long)g_frames,
                    (unsigned long long)g_spans_total, g_nblocks, g_ms / (double)g_frames,
                    (unsigned long long)g_bad_frames, (unsigned long long)g_bad_px);
    }
}
