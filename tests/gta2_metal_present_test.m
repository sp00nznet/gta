/* The direct presentation shader (gta2_metal_present.m) against the readback
 * path it replaces: d3d_metal.m's pack of each channel into the surface's
 * format, then gta2_gamma_filter on the CPU (or, for an identity ramp, SDL's
 * bit-replicating RGB565 -> RGB888). Every pixel must match exactly, for
 * RGB565 and XRGB8888 surfaces and for identity, curved, per-channel and
 * non-monotonic ramps. Needs a Metal device; skips (77) without one. */
#import <Metal/Metal.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_gamma.h"
#include "gta2_metal_present.h"

enum { W = 263, H = 97 };

/* d3d_metal.m's pack kernel, on the CPU: the same expression. */
static uint32_t quant(uint8_t byte, uint32_t bits) {
    float c = (float)byte / 255.0f;
    return (uint32_t)(c * (float)((1u << bits) - 1u) + 0.5f);
}
static uint32_t replicate(uint32_t q, uint32_t bits) {
    uint32_t v = q << (8 - bits), top = v;
    for (uint32_t s = bits; s < 8; s += bits) v |= top >> s;
    return v;
}

/* The readback path's picture, XRGB8888, for BGRA source bytes. */
static void reference(const uint8_t *bgra, int bpp, const uint16_t ramp[3][256], uint32_t *out) {
    static uint8_t packed[W * H * 4];
    for (int i = 0; i < W * H; i++) {
        const uint8_t *p = bgra + 4 * i;                 /* B, G, R, A */
        if (bpp == 16) {
            uint16_t v = (uint16_t)(quant(p[2], 5) << 11 | quant(p[1], 6) << 5 | quant(p[0], 5));
            memcpy(packed + 2 * i, &v, 2);
        } else {
            uint32_t v = quant(p[2], 8) << 16 | quant(p[1], 8) << 8 | quant(p[0], 8);
            memcpy(packed + 4 * i, &v, 4);
        }
    }
    gta2_gamma g;
    gta2_gamma_init(&g);
    gta2_gamma_set(&g, ramp);
    const uint8_t *px = packed;
    int pitch = W * bpp / 8, b = bpp;
    int r = gta2_gamma_filter(&g, &px, W, H, &pitch, &b, NULL);
    if (r < 0) { fprintf(stderr, "filter failed\n"); exit(1); }
    for (int i = 0; i < W * H; i++) {
        if (r == 1) { memcpy(&out[i], px + 4 * (size_t)i, 4); out[i] &= 0xFFFFFFu; continue; }
        /* identity: what SDL shows of the surface's own pixels */
        if (bpp == 16) {
            uint16_t v;
            memcpy(&v, packed + 2 * i, 2);
            out[i] = replicate(v >> 11, 5) << 16 | replicate((v >> 5) & 63, 6) << 8 | replicate(v & 31, 5);
        } else {
            memcpy(&out[i], packed + 4 * i, 4);
        }
    }
    gta2_gamma_destroy(&g);
}

/* The picture effects on the CPU, on the shown (exact) image: what
 * gta2_metal_present.m's pf_fx computes, in the same order. */
static void shown_px(const uint32_t *img, int x, int y, float o[3]) {
    x = x < 0 ? 0 : x >= W ? W - 1 : x, y = y < 0 ? 0 : y >= H ? H - 1 : y;
    uint32_t v = img[y * W + x];
    o[0] = (float)((v >> 16) & 255) / 255.0f, o[1] = (float)((v >> 8) & 255) / 255.0f, o[2] = (float)(v & 255) / 255.0f;
}
static float clampf(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float luma(const float c[3]) { return c[0] * 0.299f + c[1] * 0.587f + c[2] * 0.114f; }
static void bilin(const uint32_t *img, float x, float y, float o[3]) {
    float fx = x - 0.5f, fy = y - 0.5f, bx = floorf(fx), by = floorf(fy), wx = fx - bx, wy = fy - by;
    float a[3], b[3], c[3], d[3];
    shown_px(img, (int)bx, (int)by, a), shown_px(img, (int)bx + 1, (int)by, b);
    shown_px(img, (int)bx, (int)by + 1, c), shown_px(img, (int)bx + 1, (int)by + 1, d);
    for (int i = 0; i < 3; i++) {
        float t = a[i] + (b[i] - a[i]) * wx, u = c[i] + (d[i] - c[i]) * wx;
        o[i] = t + (u - t) * wy;
    }
}
static void fxaa_ref(const uint32_t *img, int x, int y, float m[3]) {
    float nw[3], ne[3], sw[3], se[3], ra[3], rb[3], t1[3], t2[3];
    shown_px(img, x - 1, y - 1, nw), shown_px(img, x + 1, y - 1, ne), shown_px(img, x - 1, y + 1, sw), shown_px(img, x + 1, y + 1, se);
    float lNW = luma(nw), lNE = luma(ne), lSW = luma(sw), lSE = luma(se), lM = luma(m);
    float lMin = fminf(lM, fminf(fminf(lNW, lNE), fminf(lSW, lSE))), lMax = fmaxf(lM, fmaxf(fmaxf(lNW, lNE), fmaxf(lSW, lSE)));
    float dx = -((lNW + lNE) - (lSW + lSE)), dy = (lNW + lSW) - (lNE + lSE);
    float reduce = fmaxf((lNW + lNE + lSW + lSE) * (0.25f / 8.0f), 1.0f / 128.0f);
    float rcp = 1.0f / (fminf(fabsf(dx), fabsf(dy)) + reduce);
    dx = fmaxf(-8, fminf(8, dx * rcp)), dy = fmaxf(-8, fminf(8, dy * rcp));
    float cx = (float)x + 0.5f, cy = (float)y + 0.5f;
    bilin(img, cx + dx * (1.0f / 3 - 0.5f), cy + dy * (1.0f / 3 - 0.5f), t1);
    bilin(img, cx + dx * (2.0f / 3 - 0.5f), cy + dy * (2.0f / 3 - 0.5f), t2);
    for (int i = 0; i < 3; i++) ra[i] = 0.5f * (t1[i] + t2[i]);
    bilin(img, cx - dx * 0.5f, cy - dy * 0.5f, t1);
    bilin(img, cx + dx * 0.5f, cy + dy * 0.5f, t2);
    for (int i = 0; i < 3; i++) rb[i] = ra[i] * 0.5f + 0.25f * (t1[i] + t2[i]);
    float lB = luma(rb);
    for (int i = 0; i < 3; i++) m[i] = (lB < lMin || lB > lMax) ? ra[i] : rb[i];
}
static float g_lut_invert;                               /* the test's LUT: 0 none, else the strength of 1 - c */
static void fx_ref(const uint32_t *img, int x, int y, const float fx[6], float c[3]) {
    shown_px(img, x, y, c);
    if (fx[5] > 0) fxaa_ref(img, x, y, c);
    if (fx[0] > 0) {
        float n[3], s[3], w[3], e[3];
        shown_px(img, x, y - 1, n), shown_px(img, x, y + 1, s), shown_px(img, x - 1, y, w), shown_px(img, x + 1, y, e);
        for (int i = 0; i < 3; i++) {
            float mn = fminf(c[i], fminf(fminf(n[i], s[i]), fminf(w[i], e[i])));
            float mx = fmaxf(c[i], fmaxf(fmaxf(n[i], s[i]), fmaxf(w[i], e[i])));
            float amp = sqrtf(clampf(fminf(mn, 1 - mx) / fmaxf(mx, 1e-5f)));
            float k = -amp / (8.0f + (5.0f - 8.0f) * fx[0]);
            c[i] = clampf((c[i] + k * (n[i] + s[i] + w[i] + e[i])) / (1 + 4 * k));
        }
    }
    if (fx[1] != 0) for (int i = 0; i < 3; i++) c[i] = clampf((c[i] - 0.5f) * (1 + fx[1]) + 0.5f);
    float l = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    if (fx[2] != 0) for (int i = 0; i < 3; i++) c[i] = clampf(l + (c[i] - l) * (1 + fx[2]));
    if (fx[3] != 0) {
        float sat = fmaxf(c[0], fmaxf(c[1], c[2])) - fminf(c[0], fminf(c[1], c[2]));
        l = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
        for (int i = 0; i < 3; i++) c[i] = clampf(l + (c[i] - l) * (1 + fx[3] * (1 - sat)));
    }
    if (g_lut_invert > 0)
        for (int i = 0; i < 3; i++) c[i] = clampf(c[i] + ((1 - c[i]) - c[i]) * g_lut_invert);
    if (fx[4] > 0) {
        float u = ((float)x + 0.5f) / W - 0.5f, v = ((float)y + 0.5f) / H - 0.5f;
        float d = sqrtf(u * u + v * v) * 1.41421356f, t = clampf((d - 0.5f) / 0.5f);
        float sm = t * t * (3 - 2 * t);
        for (int i = 0; i < 3; i++) c[i] *= 1 - fx[4] * sm;
    }
}

static int run(id<MTLDevice> dev, id<MTLCommandQueue> q, id<MTLTexture> src, const uint8_t *bgra,
               int bpp, const uint16_t ramp[3][256], const char *name, const float *fx) {
    static uint32_t want[W * H];
    static uint8_t got[W * H * 4];
    reference(bgra, bpp, ramp, want);
    gta2_gamma g;
    gta2_gamma_init(&g);
    gta2_gamma_set(&g, ramp);
    uint8_t lut[3][256];
    gta2_gamma_table(&g, lut);
    gta2_gamma_destroy(&g);
    uint32_t bits[3] = { bpp == 16 ? 5u : 8u, bpp == 16 ? 6u : 8u, bpp == 16 ? 5u : 8u };

    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:W height:H mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> dst = [dev newTextureWithDescriptor:d];
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = dst;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].clearColor = MTLClearColorMake(1, 0, 1, 1);   /* any pixel not drawn shows */
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> c = [q commandBuffer];
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    gta2_metal_present_picture(fx);
    int enc = gta2_metal_present_encode(e, src, W, H, bits, lut);
    gta2_metal_present_picture(NULL);
    [e endEncoding];
    [c commit];
    [c waitUntilCompleted];
    [dst getBytes:got bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
    [dst release];
    if (enc != 0 || c.status != MTLCommandBufferStatusCompleted) {
        fprintf(stderr, "FAIL %s: encode %d, status %d\n", name, enc, (int)c.status);
        return 1;
    }
    int bad = 0;
    if (fx) {                                            /* the effects: within one level of the CPU's */
        int worst = 0;
        for (int i = 0; i < W * H; i++) {
            float c[3];
            fx_ref(want, i % W, i / W, fx, c);
            for (int k = 0; k < 3; k++) {
                int ref = (int)(c[k] * 255.0f + 0.5f), g = got[4 * i + 2 - k];
                int d = abs(ref - g);
                if (d > worst) worst = d;
                if (d > 1) {
                    if (bad < 5) fprintf(stderr, "FAIL %s: pixel %d,%d channel %d: got %d, want %d\n", name, i % W, i / W, k, g, ref);
                    bad++;
                }
            }
        }
        printf("%s %s: %d channels off by more than 1 (worst %d)\n", bad ? "FAIL" : "ok  ", name, bad, worst);
        return bad != 0;
    }
    for (int i = 0; i < W * H; i++) {
        uint32_t v = (uint32_t)got[4 * i + 2] << 16 | (uint32_t)got[4 * i + 1] << 8 | got[4 * i];
        if (v != want[i] || got[4 * i + 3] != 255) {
            if (bad < 5)
                fprintf(stderr, "FAIL %s: pixel %d,%d source BGRA %02X%02X%02X%02X: got %06X/%02X, want %06X\n", name,
                        i % W, i / W, bgra[4 * i], bgra[4 * i + 1], bgra[4 * i + 2], bgra[4 * i + 3], v, got[4 * i + 3], want[i]);
            bad++;
        }
    }
    printf("%s %s: %d of %d pixels differ\n", bad ? "FAIL" : "ok  ", name, bad, W * H);
    return bad != 0;
}

/* Bloom: a 128x128 frame drawn through the presenter after its bloom was
 * made on the same queue (as the flip makes it). Returns the 8-bit picture. */
enum { BW = 128, BH = 128 };
static int bloom_draw(id<MTLDevice> dev, id<MTLCommandQueue> q, id<MTLTexture> frame, id<MTLTexture> made_for,
                      float strength, float threshold, uint8_t out[BW * BH * 4]) {
    static const uint32_t bits[4] = { 8, 8, 8, 0 };
    uint8_t lut[3][256];
    for (int c = 0; c < 3; c++) for (int i = 0; i < 256; i++) lut[c][i] = (uint8_t)i;
    gta2_metal_present_bloom(strength, threshold);
    id<MTLCommandBuffer> c0 = [q commandBuffer];
    int made = gta2_metal_present_bloom_world(c0, made_for, bits);
    made |= gta2_metal_present_bloom_frame(c0, made_for, 3, bits);
    [c0 commit];
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:BW height:BH mipmapped:NO];
    d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> dst = [dev newTextureWithDescriptor:d];
    MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
    pd.colorAttachments[0].texture = dst;
    pd.colorAttachments[0].loadAction = MTLLoadActionClear;
    pd.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> c = [q commandBuffer];
    id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
    int enc = gta2_metal_present_encode(e, frame, BW, BH, bits, (const uint8_t (*)[256])lut);
    [e endEncoding];
    [c commit];
    [c waitUntilCompleted];
    [dst getBytes:out bytesPerRow:BW * 4 fromRegion:MTLRegionMake2D(0, 0, BW, BH) mipmapLevel:0];
    [dst release];
    gta2_metal_present_bloom(0, 0.75f);
    return made != 0 || enc != 0 || c0.status != MTLCommandBufferStatusCompleted || c.status != MTLCommandBufferStatusCompleted;
}
static id<MTLTexture> bloom_frame_tex(id<MTLDevice> dev, int square, uint8_t grey) {
    static uint8_t px[BW * BH * 4];
    for (int y = 0; y < BH; y++)
        for (int x = 0; x < BW; x++) {
            int in = square && x >= 56 && x < 72 && y >= 56 && y < 72;
            uint8_t v = in ? 255 : grey;
            uint8_t *p = px + 4 * (y * BW + x);
            p[0] = p[1] = p[2] = v, p[3] = 255;
        }
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:BW height:BH mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [dev newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, BW, BH) mipmapLevel:0 withBytes:px bytesPerRow:BW * 4];
    return t;
}
static int same(const uint8_t *a, const uint8_t *b) { return !memcmp(a, b, BW * BH * 4); }
static int bloom_tests(id<MTLDevice> dev, id<MTLCommandQueue> q) {
    static uint8_t plain[BW * BH * 4], got[BW * BH * 4];
    int fails = 0;
    id<MTLTexture> sq = bloom_frame_tex(dev, 1, 0), grey = bloom_frame_tex(dev, 0, 128);
    /* A white square on black: white stays white, the black around it glows,
     * less with distance, the same on each side; nothing is drawn darker. */
    fails += bloom_draw(dev, q, sq, sq, 0, 0.75f, plain);
    fails += bloom_draw(dev, q, sq, sq, 1.0f, 0.75f, got);
#define G(x, y) got[4 * ((y) * BW + (x)) + 1]
    int d2 = G(73, 64), d8 = G(79, 64), d24 = G(95, 64), d48 = G(119, 64), left8 = G(48, 64), up8 = G(64, 48);
    int darker = 0;
    for (int i = 0; i < BW * BH * 4; i++) if ((i & 3) != 3 && got[i] < plain[i]) darker++;
    int ok = G(64, 64) == 255 && d2 > d8 && d8 > d24 && d24 >= d48 && d2 >= 16 && d48 <= 8 &&
             abs(d8 - left8) <= 2 && abs(d8 - up8) <= 2 && !darker && got[4 * (64 * BW + 79)] == G(79, 64);
    printf("%s bloom square: centre %d, glow at 2/8/24/48 px %d/%d/%d/%d, left/up at 8 px %d/%d, %d darker\n",
           ok ? "ok  " : "FAIL", G(64, 64), d2, d8, d24, d48, left8, up8, darker);
    fails += !ok;
#undef G
    /* Under the threshold (mid-grey, threshold 0.9): no glow, the exact picture. */
    fails += bloom_draw(dev, q, grey, grey, 0, 0.75f, plain);
    fails += bloom_draw(dev, q, grey, grey, 1.0f, 0.9f, got);
    ok = same(plain, got);
    printf("%s bloom under the threshold: %s\n", ok ? "ok  " : "FAIL", ok ? "identical" : "differs");
    fails += !ok;
    /* A frame whose bloom was never made (made for another): drawn exactly. */
    fails += bloom_draw(dev, q, sq, sq, 0, 0.75f, plain);
    fails += bloom_draw(dev, q, sq, grey, 1.0f, 0.75f, got);
    ok = same(plain, got);
    printf("%s bloom of another frame not used: %s\n", ok ? "ok  " : "FAIL", ok ? "identical" : "differs");
    fails += !ok;
    /* Bloom on a resampled frame (the scaler on): the glow of the frame it
     * is of, as drawn at the smaller size; none at strength 0. */
    {
        static const uint32_t bits8[4] = { 8, 8, 8, 0 };
        uint8_t lut[3][256];
        for (int c = 0; c < 3; c++) for (int i = 0; i < 256; i++) lut[c][i] = (uint8_t)i;
        static uint8_t small[2][64 * 64 * 4];
        gta2_metal_present_scaler(1);
        for (int k = 0; k < 2; k++) {
            gta2_metal_present_bloom(k ? 1.0f : 0, 0.75f);
            gta2_metal_present_scale_to(64, 64);
            id<MTLCommandBuffer> c0 = [q commandBuffer];
            gta2_metal_present_bloom_world(c0, sq, bits8);
            gta2_metal_present_bloom_frame(c0, sq, 3, bits8);
            gta2_metal_present_scale_frame(c0, sq, 3, bits8);
            [c0 commit];
            id<MTLTexture> s = (id<MTLTexture>)gta2_metal_present_scaled(sq, 64, 64);
            MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                         width:64 height:64 mipmapped:NO];
            d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
            id<MTLTexture> dst = [dev newTextureWithDescriptor:d];
            MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
            pd.colorAttachments[0].texture = dst;
            pd.colorAttachments[0].loadAction = MTLLoadActionClear;
            pd.colorAttachments[0].storeAction = MTLStoreActionStore;
            id<MTLCommandBuffer> c = [q commandBuffer];
            id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
            if (s) gta2_metal_present_encode(e, s, 64, 64, bits8, (const uint8_t (*)[256])lut);
            [e endEncoding];
            [c commit];
            [c waitUntilCompleted];
            [dst getBytes:small[k] bytesPerRow:64 * 4 fromRegion:MTLRegionMake2D(0, 0, 64, 64) mipmapLevel:0];
            [dst release];
            if (!s) fails++;
        }
        /* 4 px right of the square at this size (8 in the frame, where bloom gives about 12). */
        int g0 = small[0][4 * (32 * 64 + 40) + 1], g1 = small[1][4 * (32 * 64 + 40) + 1];
        int centre = small[1][4 * (32 * 64 + 32) + 1];
        int ok = g0 == 0 && g1 >= 8 && centre == 255;
        printf("%s bloom on a resampled frame: beside the square %d without, %d with; centre %d\n",
               ok ? "ok  " : "FAIL", g0, g1, centre);
        fails += !ok;
        gta2_metal_present_bloom(0, 0.75f);
        gta2_metal_present_scaler(0);
        gta2_metal_present_scale_to(0, 0);
    }
    [sq release], [grey release];
    return fails;
}

/* The scaler (gta2_metal_present_scale_frame), against the same Lanczos-3
 * on the CPU in double precision (the GPU's middle texture is half floats,
 * so a channel may be 1 off; never more). */
static double lanczos3d(double x) {
    x = fabs(x);
    if (x < 1e-5) return 1;
    if (x >= 3) return 0;
    double a = M_PI * x;
    return 3 * sin(a) * sin(a / 3) / (a * a);
}
static double to_lin_d(double c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
static double to_srgb_d(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1 / 2.4) - 0.055; }
/* src: BGRA bytes, w x h; out: BGRA bytes, ow x oh. */
static void scale_ref(const uint8_t *src, int w, int h, const uint32_t bits[3], int ow, int oh, uint8_t *out) {
    double *mid = malloc(sizeof *mid * 3 * (size_t)ow * h);
    double rx = (double)w / ow, ry = (double)h / oh, sx = rx > 1 ? rx : 1, sy = ry > 1 ? ry : 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < ow; x++) {
            double c = (x + 0.5) * rx - 0.5, acc[3] = { 0, 0, 0 }, ws = 0;
            for (int i = (int)ceil(c - 3 * sx); i <= (int)floor(c + 3 * sx); i++) {
                double wt = lanczos3d((i - c) / sx);
                const uint8_t *p = src + 4 * ((size_t)y * w + (i < 0 ? 0 : i >= w ? w - 1 : i));
                for (int k = 0; k < 3; k++) {             /* red, green, blue: bytes 2, 1, 0 */
                    uint32_t b = bits[k], q = quant(p[2 - k], b);
                    acc[k] += wt * to_lin_d((b >= 8 ? q : replicate(q, b)) / 255.0);
                }
                ws += wt;
            }
            for (int k = 0; k < 3; k++) mid[3 * ((size_t)y * ow + x) + k] = (double)(_Float16)(acc[k] / ws);
        }
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) {
            double c = (y + 0.5) * ry - 0.5, acc[3] = { 0, 0, 0 }, ws = 0;
            for (int i = (int)ceil(c - 3 * sy); i <= (int)floor(c + 3 * sy); i++) {
                double wt = lanczos3d((i - c) / sy);
                const double *m = mid + 3 * ((size_t)(i < 0 ? 0 : i >= h ? h - 1 : i) * ow + x);
                for (int k = 0; k < 3; k++) acc[k] += wt * m[k];
                ws += wt;
            }
            uint8_t *o = out + 4 * ((size_t)y * ow + x);
            for (int k = 0; k < 3; k++) {
                double v = acc[k] / ws;
                v = v < 0 ? 0 : v > 1 ? 1 : v;
                o[2 - k] = (uint8_t)floor(to_srgb_d(v) * 255 + 0.5);
            }
            o[3] = 255;
        }
    free(mid);
}
/* The frame resampled to ow x oh on the GPU, read back; NULL if it has none. */
static uint8_t *scale_gpu(id<MTLDevice> dev, id<MTLCommandQueue> q, id<MTLTexture> src, int slot, int ow, int oh,
                          const uint32_t bits[3]) {
    uint32_t b[4] = { bits[0], bits[1], bits[2], 0 };
    gta2_metal_present_scale_to(ow, oh);
    id<MTLCommandBuffer> c = [q commandBuffer];
    int r = gta2_metal_present_scale_frame(c, src, slot, b);
    [c commit];
    [c waitUntilCompleted];
    id<MTLTexture> s = (id<MTLTexture>)gta2_metal_present_scaled(src, ow, oh);
    if (r != 0 || !s || c.status != MTLCommandBufferStatusCompleted) return NULL;
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:(NSUInteger)ow height:(NSUInteger)oh mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> sh = [dev newTextureWithDescriptor:d];
    c = [q commandBuffer];
    id<MTLBlitCommandEncoder> bl = [c blitCommandEncoder];
    [bl copyFromTexture:s toTexture:sh];
    [bl endEncoding];
    [c commit];
    [c waitUntilCompleted];
    uint8_t *out = malloc((size_t)ow * oh * 4);
    [sh getBytes:out bytesPerRow:(NSUInteger)ow * 4 fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)ow, (NSUInteger)oh) mipmapLevel:0];
    [sh release];
    return out;
}
static id<MTLTexture> frame_tex(id<MTLDevice> dev, const uint8_t *px, int w, int h) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:(NSUInteger)w height:(NSUInteger)h mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [dev newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)w, (NSUInteger)h) mipmapLevel:0 withBytes:px bytesPerRow:(NSUInteger)w * 4];
    return t;
}
static int scale_case(id<MTLDevice> dev, id<MTLCommandQueue> q, id<MTLTexture> src, const uint8_t *bgra, int w, int h,
                      const uint32_t bits[3], int ow, int oh, const char *name) {
    uint8_t *got = scale_gpu(dev, q, src, 2, ow, oh, bits), *want = malloc((size_t)ow * oh * 4);
    if (!got) { printf("FAIL %s: not resampled\n", name); free(want); return 1; }
    scale_ref(bgra, w, h, bits, ow, oh, want);
    long off1 = 0, more = 0;
    for (long i = 0; i < (long)ow * oh * 4; i++) {
        if ((i & 3) == 3) continue;
        int d = abs(got[i] - want[i]);
        off1 += d == 1, more += d > 1;
    }
    int ok = !more && off1 * 100 < (long)ow * oh * 3;    /* under 1% of the channels 1 off */
    printf("%s %s: %dx%d -> %dx%d, %ld channels 1 off, %ld more\n", ok ? "ok  " : "FAIL", name, w, h, ow, oh, off1, more);
    free(got), free(want);
    return !ok;
}
static int scaler_tests(id<MTLDevice> dev, id<MTLCommandQueue> q, id<MTLTexture> src, const uint8_t *bgra) {
    int fails = 0;
    static const uint32_t b565[3] = { 5, 6, 5 }, b888[3] = { 8, 8, 8 };
    if (gta2_metal_present_scaler(1) != 1) { printf("FAIL scaler: Lanczos not set\n"); return 1; }
    fails += scale_case(dev, q, src, bgra, W, H, b565, 131, 48, "lanczos down ~2x rgb565");
    fails += scale_case(dev, q, src, bgra, W, H, b888, 87, 33, "lanczos down ~3x xrgb8888");
    fails += scale_case(dev, q, src, bgra, W, H, b565, 400, 150, "lanczos up ~1.5x rgb565");
    fails += scale_case(dev, q, src, bgra, W, H, b888, 263, 200, "lanczos one axis only");
    /* A flat colour stays that colour, exactly (the weights are normalized). */
    static uint8_t flat[W * H * 4];
    for (int i = 0; i < W * H; i++) flat[4 * i] = 40, flat[4 * i + 1] = 200, flat[4 * i + 2] = 117, flat[4 * i + 3] = 255;
    id<MTLTexture> ft = frame_tex(dev, flat, W, H);
    int sizes[3][2] = { { 131, 48 }, { 500, 190 }, { 1000, 380 } };
    for (int m = 1; m <= 2; m++) {
        int mode = gta2_metal_present_scaler(m);
        if (m == 2 && mode != 2) { printf("ok   metalfx: not supported here, Lanczos instead (skipped)\n"); break; }
        for (int k = 0; k < 3; k++) {
            uint8_t *got = scale_gpu(dev, q, ft, 1, sizes[k][0], sizes[k][1], b565);
            uint8_t want[3] = { (uint8_t)replicate(quant(40, 5), 5), (uint8_t)replicate(quant(200, 6), 6),
                                (uint8_t)replicate(quant(117, 5), 5) };
            long bad = 0;
            int worst = 0;
            for (long i = 0; got && i < (long)sizes[k][0] * sizes[k][1]; i++)
                for (int c = 0; c < 3; c++) {
                    int d = abs(got[4 * i + c] - want[c]);
                    if (d > worst) worst = d;
                    bad += d > (m == 2 ? 1 : 0);          /* MetalFX: its own arithmetic, within 1 */
                }
            int ok = got && !bad;
            printf("%s %s flat colour -> %dx%d: worst %d\n", ok ? "ok  " : "FAIL", m == 2 ? "metalfx" : "lanczos",
                   sizes[k][0], sizes[k][1], worst);
            fails += !ok;
            free(got);
        }
    }
    /* MetalFX on the swept/random frame: made at the size, an edge is kept
     * (its output is not a blur of everything into grey). */
    if (gta2_metal_present_scaler(2) == 2) {
        uint8_t *got = scale_gpu(dev, q, src, 4, 2 * W, 2 * H, b888);
        long sum = 0, n = 0;
        for (int y = 0; got && y < 2 * H; y++)
            for (int x = 1; x < 2 * W; x++) sum += abs(got[4 * (y * 2 * W + x) + 1] - got[4 * (y * 2 * W + x - 1) + 1]), n++;
        int ok = got && sum / (n ? n : 1) >= 8;           /* random texels: neighbours differ a lot */
        printf("%s metalfx 2x of the test frame: mean neighbour difference %ld\n", ok ? "ok  " : "FAIL", n ? sum / n : 0);
        fails += !ok;
        free(got);
    }
    gta2_metal_present_scaler(1);
    /* Past 8x smaller, and the frame's own size: nothing made. */
    uint8_t *none = scale_gpu(dev, q, src, 5, W / 9, H / 9, b565);
    uint8_t *same_sz = scale_gpu(dev, q, src, 6, W, H, b565);
    int ok = !none && !same_sz;
    printf("%s scaler leaves alone: past 8x %s, own size %s\n", ok ? "ok  " : "FAIL", none ? "made" : "not made",
           same_sz ? "made" : "not made");
    fails += !ok;
    free(none), free(same_sz);
    /* The presenter draws a resampled frame with 8-bit channels exactly. */
    uint8_t *ref = scale_gpu(dev, q, src, 7, 131, 48, b565);
    id<MTLTexture> s = (id<MTLTexture>)gta2_metal_present_scaled(src, 131, 48);
    if (ref && s) {
        uint8_t lut[3][256];
        for (int c = 0; c < 3; c++) for (int i = 0; i < 256; i++) lut[c][i] = (uint8_t)i;
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:131 height:48 mipmapped:NO];
        d.usage = MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
        id<MTLTexture> dst = [dev newTextureWithDescriptor:d];
        MTLRenderPassDescriptor *pd = [MTLRenderPassDescriptor renderPassDescriptor];
        pd.colorAttachments[0].texture = dst;
        pd.colorAttachments[0].loadAction = MTLLoadActionClear;
        pd.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandBuffer> c = [q commandBuffer];
        id<MTLRenderCommandEncoder> e = [c renderCommandEncoderWithDescriptor:pd];
        uint32_t b8[3] = { 8, 8, 8 };
        gta2_metal_present_encode(e, s, 131, 48, b8, (const uint8_t (*)[256])lut);
        [e endEncoding];
        [c commit];
        [c waitUntilCompleted];
        uint8_t *drawn = malloc(131 * 48 * 4);
        [dst getBytes:drawn bytesPerRow:131 * 4 fromRegion:MTLRegionMake2D(0, 0, 131, 48) mipmapLevel:0];
        long diff = 0;
        for (int i = 0; i < 131 * 48 * 4; i++) if ((i & 3) != 3 && drawn[i] != ref[i]) diff++;
        ok = !diff;
        printf("%s presenter draws a resampled frame exactly: %ld channels differ\n", ok ? "ok  " : "FAIL", diff);
        fails += !ok;
        free(drawn);
        [dst release];
    } else {
        printf("FAIL presenter draw of a resampled frame: none made\n");
        fails++;
    }
    free(ref);
    gta2_metal_present_scaler(0);
    gta2_metal_present_scale_to(0, 0);
    [ft release];
    return fails;
}

/* SMAA (gta2_metal_present_aa_world): in place on a render target, as on
 * the world before the HUD. Shapes drawn aliased (a pixel is in if its centre is), against
 * their true coverage (16 x 16 samples a pixel). */
enum { SW = 160, SH = 120 };
typedef int (*inside_fn)(double x, double y);
static int in_slope(double x, double y) { return y > 0.3 * x + 40.0; }          /* a shallow edge */
static int in_steep(double x, double y) { return x > 0.35 * y + 60.0; }         /* a steep one */
static int in_diag(double x, double y) { return y > x - 20.0; }                 /* 45 degrees */
static int in_flat(double x, double y) { (void)x; return y > 60.0; }           /* horizontal, the whole width */
static int in_none(double x, double y) { (void)x, (void)y; return 0; }
static void shape(inside_fn in, uint8_t lo, uint8_t hi, uint8_t *px, double *cover) {
    for (int y = 0; y < SH; y++)
        for (int x = 0; x < SW; x++) {
            int c = in(x + 0.5, y + 0.5);
            uint8_t v = c ? hi : lo;
            uint8_t *p = px + 4 * (y * SW + x);
            p[0] = p[1] = p[2] = v, p[3] = 255;
            if (cover) {
                int n = 0;
                for (int sy = 0; sy < 16; sy++) for (int sx = 0; sx < 16; sx++) n += in(x + (sx + 0.5) / 16, y + (sy + 0.5) / 16);
                cover[y * SW + x] = n / 256.0;
            }
        }
}
static int smaa_gpu(id<MTLDevice> dev, id<MTLCommandQueue> q, const uint8_t *px, uint8_t *out) {
    MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:SW height:SH mipmapped:NO];
    d.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget, d.storageMode = MTLStorageModeShared;
    id<MTLTexture> t = [dev newTextureWithDescriptor:d];
    [t replaceRegion:MTLRegionMake2D(0, 0, SW, SH) mipmapLevel:0 withBytes:px bytesPerRow:SW * 4];
    id<MTLCommandBuffer> c = [q commandBuffer];
    int r = gta2_metal_present_aa_world(c, t);
    [c commit];
    [c waitUntilCompleted];
    [t getBytes:out bytesPerRow:SW * 4 fromRegion:MTLRegionMake2D(0, 0, SW, SH) mipmapLevel:0];
    [t release];
    return r == 0 && c.status == MTLCommandBufferStatusCompleted ? 0 : -1;
}
static int smaa_unchanged(id<MTLDevice> dev, id<MTLCommandQueue> q, inside_fn in, uint8_t lo, uint8_t hi, const char *name) {
    static uint8_t px[SW * SH * 4], got[SW * SH * 4];
    shape(in, lo, hi, px, NULL);
    int r = smaa_gpu(dev, q, px, got);
    long diff = 0;
    for (int i = 0; i < SW * SH * 4; i++) if ((i & 3) != 3 && got[i] != px[i]) diff++;
    int ok = !r && !diff;
    printf("%s smaa leaves %s alone: %ld channels changed\n", ok ? "ok  " : "FAIL", name, diff);
    return !ok;
}
static int smaa_better(id<MTLDevice> dev, id<MTLCommandQueue> q, inside_fn in, const char *name) {
    static uint8_t px[SW * SH * 4], got[SW * SH * 4];
    static double cover[SW * SH];
    const uint8_t lo = 30, hi = 220;
    shape(in, lo, hi, px, cover);
    int r = smaa_gpu(dev, q, px, got);
    double e0 = 0, e1 = 0;
    long n = 0, changed = 0, away = 0;
    for (int y = 4; y < SH - 4; y++)                     /* away from the frame's border */
        for (int x = 4; x < SW - 4; x++) {
            int i = y * SW + x;
            double want = lo + cover[i] * (hi - lo);
            changed += got[4 * i + 1] != px[4 * i + 1];
            if (cover[i] <= 0.0 || cover[i] >= 1.0) { away += got[4 * i + 1] != px[4 * i + 1]; continue; }
            e0 += fabs(px[4 * i + 1] - want), e1 += fabs(got[4 * i + 1] - want), n++;
        }
    e0 /= n ? n : 1, e1 /= n ? n : 1;
    int ok = !r && changed > 0 && e1 < 0.6 * e0;
    printf("%s smaa %s: mean error on the edge %.1f -> %.1f levels (%ld edge pixels, %ld changed, %ld of them off the edge)\n",
           ok ? "ok  " : "FAIL", name, e0, e1, n, changed, away);
    return !ok;
}
static int smaa_tests(id<MTLDevice> dev, id<MTLCommandQueue> q) {
    int fails = 0;
    if (gta2_metal_present_smaa(1) != 1) { printf("FAIL smaa: could not be made\n"); return 1; }
    fails += smaa_unchanged(dev, q, in_none, 90, 90, "a flat colour");
    fails += smaa_unchanged(dev, q, in_flat, 30, 220, "a straight horizontal edge");
    fails += smaa_unchanged(dev, q, in_slope, 100, 115, "an edge below the threshold");
    fails += smaa_better(dev, q, in_slope, "shallow edge (slope 0.3)");
    fails += smaa_better(dev, q, in_steep, "steep edge (slope 1/0.35)");
    fails += smaa_better(dev, q, in_diag, "45-degree edge");
    gta2_metal_present_smaa(0);
    return fails;
}

int main(void) {
    @autoreleasepool {
        id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
        if (!dev) { printf("skipped: no Metal device\n"); return 77; }
        if (gta2_metal_present_init(dev) != 0) { fprintf(stderr, "FAIL: init\n"); return 1; }
        id<MTLCommandQueue> q = [dev newCommandQueue];

        /* Source: the first rows sweep every byte value in every channel
         * (and every alpha), the rest are pseudo-random. */
        static uint8_t bgra[W * H * 4];
        uint32_t seed = 0x2A2A2A2Au;
        for (int i = 0; i < W * H; i++)
            for (int k = 0; k < 4; k++) {
                seed = seed * 1664525u + 1013904223u;
                bgra[4 * i + k] = i < 256 ? (uint8_t)(i + 85 * k) : (uint8_t)(seed >> 24);
            }
        MTLTextureDescriptor *d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:W height:H mipmapped:NO];
        d.usage = MTLTextureUsageShaderRead, d.storageMode = MTLStorageModeShared;
        id<MTLTexture> src = [dev newTextureWithDescriptor:d];
        [src replaceRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0 withBytes:bgra bytesPerRow:W * 4];

        static uint16_t identity[3][256], curve[3][256], split[3][256], odd[3][256];
        for (int c = 0; c < 3; c++)
            for (int i = 0; i < 256; i++) {
                identity[c][i] = (uint16_t)(i * 257);
                curve[c][i] = (uint16_t)lround(65535.0 * pow(i / 255.0, 1.0 / 1.4));
                split[c][i] = (uint16_t)lround(65535.0 * pow(i / 255.0, c == 0 ? 0.6 : c == 1 ? 1.0 : 2.2));
                odd[c][i] = (uint16_t)((255 - i) * 257 ^ (c * 0x1234) ^ (i * 97));   /* not monotonic */
            }
        int fails = 0;
        fails += run(dev, q, src, bgra, 16, identity, "rgb565 identity", NULL);
        fails += run(dev, q, src, bgra, 16, curve, "rgb565 gamma 1.4", NULL);
        fails += run(dev, q, src, bgra, 16, split, "rgb565 per-channel", NULL);
        fails += run(dev, q, src, bgra, 16, odd, "rgb565 non-monotonic", NULL);
        fails += run(dev, q, src, bgra, 32, identity, "xrgb8888 identity", NULL);
        fails += run(dev, q, src, bgra, 32, curve, "xrgb8888 gamma 1.4", NULL);
        fails += run(dev, q, src, bgra, 32, odd, "xrgb8888 non-monotonic", NULL);

        /* The picture effects, one at a time and together, against the CPU. */
        static const struct { float fx[6]; const char *name; } k_fx[] = {
            { { 0.5f, 0, 0, 0, 0 }, "fx sharpen 0.5" }, { { 1.0f, 0, 0, 0, 0 }, "fx sharpen 1.0" },
            { { 0, 0.15f, 0, 0, 0 }, "fx contrast +0.15" }, { { 0, -0.3f, 0, 0, 0 }, "fx contrast -0.3" },
            { { 0, 0, 0.25f, 0, 0 }, "fx saturation +0.25" }, { { 0, 0, -1.0f, 0, 0 }, "fx saturation -1 (grey)" },
            { { 0, 0, 0, 0.4f, 0 }, "fx vibrance +0.4" }, { { 0, 0, 0, 0, 0.6f }, "fx vignette 0.6" },
            { { 0.4f, 0.08f, 0.05f, 0.25f, 0.25f }, "fx all together" },
            { { 0, 0, 0, 0, 0, 1 }, "fx FXAA" },
            { { 0.4f, 0.08f, 0.05f, 0.25f, 0.25f, 1 }, "fx all together with FXAA" },
        };
        for (size_t i = 0; i < sizeof k_fx / sizeof *k_fx; i++)
            fails += run(dev, q, src, bgra, 16, curve, k_fx[i].name, k_fx[i].fx);
        /* A 3D LUT: the identity changes nothing; inverting (affine, so the
         * trilinear taps give it exactly) at full and half strength. */
        enum { N = 17 };
        static float lut_id[N * N * N * 3], lut_inv[N * N * N * 3];
        for (int b = 0, i = 0; b < N; b++)
            for (int g = 0; g < N; g++)
                for (int r = 0; r < N; r++, i++) {
                    float v[3] = { (float)r / (N - 1), (float)g / (N - 1), (float)b / (N - 1) };
                    for (int k = 0; k < 3; k++) lut_id[3 * i + k] = v[k], lut_inv[3 * i + k] = 1 - v[k];
                }
        static const float none[6] = { 0 };
        gta2_metal_present_lut(lut_id, N, 1.0f);
        fails += run(dev, q, src, bgra, 16, curve, "fx LUT identity", none);
        gta2_metal_present_lut(lut_inv, N, 1.0f), g_lut_invert = 1.0f;
        fails += run(dev, q, src, bgra, 16, curve, "fx LUT invert", none);
        gta2_metal_present_lut(lut_inv, N, 0.5f), g_lut_invert = 0.5f;
        fails += run(dev, q, src, bgra, 16, curve, "fx LUT invert at half strength", none);
        gta2_metal_present_lut(NULL, 0, 0), g_lut_invert = 0;
        /* Off again: the exact path. */
        fails += run(dev, q, src, bgra, 16, curve, "rgb565 gamma 1.4 after effects", NULL);

        fails += bloom_tests(dev, q);
        /* Off again after bloom: the exact path. */
        fails += run(dev, q, src, bgra, 16, curve, "rgb565 gamma 1.4 after bloom", NULL);

        fails += scaler_tests(dev, q, src, bgra);
        fails += smaa_tests(dev, q);
        /* Off again after the scaler: the exact path. */
        fails += run(dev, q, src, bgra, 16, curve, "rgb565 gamma 1.4 after the scaler", NULL);

        /* No encoder (the presenter's fallback case): refused, not drawn. */
        uint8_t lut[3][256] = { { 0 } };
        uint32_t bits[3] = { 5, 6, 5 };
        if (gta2_metal_present_encode(NULL, src, W, H, bits, lut) != -1) { fprintf(stderr, "FAIL: NULL encoder\n"); fails++; }
        [src release], [q release];
        printf("%s\n", fails ? "FAILED" : "all passed");
        return fails != 0;
    }
}
