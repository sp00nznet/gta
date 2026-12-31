/*
 * gta1_hd.m - GTA1's block tiles dumped, and HD ones drawn in their place.
 *
 * The GPU renderer (gta1_gpu.m) draws each block face and wall from a 64x64
 * tile of 8-bit texels: the game's own, or a turned and mirrored copy of it
 * (the cache of turned tiles). A tile is known here by what it holds. Its
 * eight orientations are hashed and the smallest hash names it, so a tile
 * has one name however the game turns it, and the orientation it was found
 * in says how to turn the HD one back.
 *
 *   --dump-tiles DIR  each tile the city draws, once, as
 *                     DIR/gta1-tile-HHHHHHHHHHHHHHHH-SS.png: its texels in
 *                     its named orientation, through the shade table at the
 *                     shade SS it was first drawn with
 *   --hd DIR          PNGs of those names, any square size (an upscale of the
 *                     dump, say), drawn in place of the tiles
 *
 * An HD tile is lit as the game lights the tile: each pixel takes the ratio,
 * channel by channel, of its texel's colour at the shade it is drawn with to
 * that texel's colour at the dump's shade (SS). Which pixels are drawn stays
 * the game's (the texel decides, texel 0 included); only their colour comes
 * from the HD tile. No tile, dumped or HD, ships with this: they are made from
 * the player's own copy of the game. Built without ARC.
 */
#import <Metal/Metal.h>
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta1_hd.h"

#define SIDE 256                       /* each HD tile is held at 256 x 256 */
#define MAX_TILES 2048

/* Seen tiles: the plain hash of the texels as drawn -> name and orientation. */
typedef struct { uint64_t plain, name; uint8_t orient; } seen_t;
static seen_t *g_seen;
static size_t g_nseen, g_capseen;

/* HD tiles found: name -> file, shade, slice (0 = not loaded, -1 = failed). */
typedef struct { uint64_t name; uint8_t shade; int slice; char *path; } hd_t;
static hd_t *g_hd;
static size_t g_nhd;
static char g_dump[1024];
static uint64_t *g_dumped;
static size_t g_ndumped, g_capdumped;
static id<MTLDevice> g_dev;
static id<MTLTexture> g_tex;           /* texture2d_array, SIDE x SIDE, a slice per tile loaded */
static int g_slices, g_cap_slices, g_on, g_loaded, g_failed;

static uint64_t fnv(const uint8_t *p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

/* Orientation t (0..7) of a 64x64 tile: mirrored (t & 4), then turned a
 * quarter t & 3 times. Texel (x, y) as drawn is texel to(x, y) named. */
static void to(int t, int x, int y, int *ox, int *oy) {
    if (t & 4) x = 63 - x;
    for (int r = 0; r < (t & 3); r++) { int nx = 63 - y; y = x, x = nx; }
    *ox = x, *oy = y;
}
static void orient(const uint8_t *tile, int pitch, int t, uint8_t out[64 * 64]) {
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++) {
            int ox, oy;
            to(t, x, y, &ox, &oy);
            out[oy * 64 + ox] = tile[y * pitch + x];
        }
}

static int by_name(const void *a, const void *b) {
    uint64_t x = ((const hd_t *)a)->name, y = ((const hd_t *)b)->name;
    return x < y ? -1 : x > y;
}
static hd_t *find_hd(uint64_t name) {
    hd_t key = { .name = name };
    return g_nhd ? bsearch(&key, g_hd, g_nhd, sizeof *g_hd, by_name) : NULL;
}

int gta1_hd_start(const char *hd_dir, const char *dump_dir) {
    if (dump_dir && *dump_dir) snprintf(g_dump, sizeof g_dump, "%s", dump_dir);
    if (!hd_dir || !*hd_dir) return 0;
    DIR *d = opendir(hd_dir);
    if (!d) { fprintf(stderr, "[hd] no folder %s\n", hd_dir); return -1; }
    for (struct dirent *e; (e = readdir(d));) {
        unsigned long long name;
        unsigned shade;
        char tail[8];
        if ((sscanf(e->d_name, "gta1-tile-%16llx-%2x.%7s", &name, &shade, tail) != 3 &&
             sscanf(e->d_name, "gta1-sprite-%16llx-%2x.%7s", &name, &shade, tail) != 3) || strcasecmp(tail, "png")) continue;
        hd_t *grown = realloc(g_hd, (g_nhd + 1) * sizeof *g_hd);
        if (!grown) break;
        g_hd = grown;
        size_t len = strlen(hd_dir) + strlen(e->d_name) + 2;
        char *path = malloc(len);
        if (!path) break;
        snprintf(path, len, "%s/%s", hd_dir, e->d_name);
        g_hd[g_nhd++] = (hd_t){ .name = name, .shade = (uint8_t)shade, .path = path };
    }
    closedir(d);
    qsort(g_hd, g_nhd, sizeof *g_hd, by_name);
    fprintf(stderr, "[hd] %zu HD tiles and sprites in %s\n", g_nhd, hd_dir);
    g_on = g_nhd > 0;
    return 0;
}
int gta1_hd_on(void) { return g_on; }
int gta1_hd_dumping(void) { return g_dump[0] != 0; }

/* A tile's name and orientation, from the hash of its texels as drawn. */
static seen_t *name_of(const uint8_t *tile, int pitch) {
    uint8_t plain[64 * 64];
    for (int y = 0; y < 64; y++) memcpy(plain + y * 64, tile + y * pitch, 64);
    uint64_t h = fnv(plain, sizeof plain);
    for (size_t i = 0; i < g_nseen; i++) if (g_seen[i].plain == h) return &g_seen[i];   /* few hundred: a scan */
    uint64_t best = UINT64_MAX;
    int bt = 0;
    uint8_t o[64 * 64];
    for (int t = 0; t < 8; t++) {
        orient(plain, 64, t, o);
        uint64_t x = fnv(o, sizeof o);
        if (x < best) best = x, bt = t;
    }
    if (g_nseen == g_capseen) {
        size_t c = g_capseen ? g_capseen * 2 : 256;
        seen_t *grown = realloc(g_seen, c * sizeof *grown);
        if (!grown) return NULL;
        g_seen = grown, g_capseen = c;
    }
    g_seen[g_nseen] = (seen_t){ h, best, (uint8_t)bt };
    return &g_seen[g_nseen++];
}

static int write_png(const char *path, const uint8_t *rgba, int w, int h, int alpha) {
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate((void *)rgba, (size_t)w, (size_t)h, 8, (size_t)w * 4, cs,
                                            (CGBitmapInfo)(alpha ? kCGImageAlphaPremultipliedLast : kCGImageAlphaNoneSkipLast) |
                                            kCGBitmapByteOrder32Big);
    CGImageRef img = cg ? CGBitmapContextCreateImage(cg) : NULL;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)path, (CFIndex)strlen(path), false);
    CGImageDestinationRef dst = url ? CGImageDestinationCreateWithURL(url, CFSTR("public.png"), 1, NULL) : NULL;
    int ok = 0;
    if (dst && img) { CGImageDestinationAddImage(dst, img, NULL); ok = CGImageDestinationFinalize(dst); }
    if (dst) CFRelease(dst);
    if (url) CFRelease(url);
    if (img) CGImageRelease(img);
    if (cg) CGContextRelease(cg);
    CGColorSpaceRelease(cs);
    return ok;
}

/* 1 the first time a name is dumped (it is remembered), else 0. */
static int first_dump(uint64_t name) {
    for (size_t i = 0; i < g_ndumped; i++) if (g_dumped[i] == name) return 0;
    if (g_ndumped == g_capdumped) {
        size_t c = g_capdumped ? g_capdumped * 2 : 256;
        uint64_t *grown = realloc(g_dumped, c * sizeof *grown);
        if (!grown) return 0;
        g_dumped = grown, g_capdumped = c;
    }
    g_dumped[g_ndumped++] = name;
    return 1;
}
static void colour(const uint8_t *lut_block, uint8_t texel, uint8_t shade, uint8_t *rgb) {
    uint32_t at = (uint32_t)texel << 8 | shade;
    uint16_t c = (uint16_t)(lut_block[at] | lut_block[at + 1] << 8);
    uint32_t r = c >> 11, g = (c >> 5) & 63, b = c & 31;
    rgb[0] = (uint8_t)(r << 3 | r >> 2), rgb[1] = (uint8_t)(g << 2 | g >> 4), rgb[2] = (uint8_t)(b << 3 | b >> 2);
}

static void dump(const seen_t *s, const uint8_t *tile, int pitch, const uint8_t *lut_block, uint8_t shade) {
    if (!first_dump(s->name)) return;
    uint8_t named[64 * 64], rgba[64 * 64 * 4];
    orient(tile, pitch, s->orient, named);
    for (int i = 0; i < 64 * 64; i++) colour(lut_block, named[i], shade, rgba + 4 * i), rgba[4 * i + 3] = 255;
    char path[1200];
    snprintf(path, sizeof path, "%s/gta1-tile-%016llx-%02x.png", g_dump, (unsigned long long)s->name, shade);
    if (!write_png(path, rgba, 64, 64, 0) && g_ndumped < 4) fprintf(stderr, "[hd] could not write %s\n", path);
    if (g_ndumped % 100 == 0) fprintf(stderr, "[hd] %zu tiles dumped to %s\n", g_ndumped, g_dump);
}

/* An HD tile into its slice: decoded and drawn at SIDE x SIDE. */
static int load(hd_t *h) {
    if (h->slice) return h->slice;
    h->slice = -1;
    if (!g_tex) {
        g_cap_slices = g_nhd < MAX_TILES ? (int)g_nhd : MAX_TILES;
        MTLTextureDescriptor *td = [[MTLTextureDescriptor new] autorelease];
        td.textureType = MTLTextureType2DArray;
        td.pixelFormat = MTLPixelFormatRGBA8Unorm;
        td.width = SIDE, td.height = SIDE, td.arrayLength = (NSUInteger)g_cap_slices;
        td.mipmapLevelCount = 1;
        td.usage = MTLTextureUsageShaderRead;
        td.storageMode = MTLStorageModeShared;
        g_tex = [g_dev newTextureWithDescriptor:td];
        if (!g_tex) { fprintf(stderr, "[hd] no memory for %d HD tiles; off\n", g_cap_slices); g_on = 0; return -1; }
    }
    if (g_slices == g_cap_slices) return -1;
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8 *)h->path, (CFIndex)strlen(h->path), false);
    CGImageSourceRef src = url ? CGImageSourceCreateWithURL(url, NULL) : NULL;
    CGImageRef img = src ? CGImageSourceCreateImageAtIndex(src, 0, NULL) : NULL;
    uint8_t *rgba = img ? calloc(SIDE * SIDE, 4) : NULL;
    if (rgba) {
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef cg = CGBitmapContextCreate(rgba, SIDE, SIDE, 8, SIDE * 4, cs,   /* premultiplied: a sprite's edge */
                                                (CGBitmapInfo)kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        if (cg) {
            CGContextSetInterpolationQuality(cg, kCGInterpolationHigh);
            CGContextDrawImage(cg, CGRectMake(0, 0, SIDE, SIDE), img);
            CGContextRelease(cg);
            [g_tex replaceRegion:MTLRegionMake2D(0, 0, SIDE, SIDE) mipmapLevel:0 slice:(NSUInteger)g_slices
                       withBytes:rgba bytesPerRow:SIDE * 4 bytesPerImage:SIDE * SIDE * 4];
            h->slice = ++g_slices;                       /* slice + 1 */
            g_loaded++;
        }
        CGColorSpaceRelease(cs);
    }
    free(rgba);
    if (img) CGImageRelease(img);
    if (src) CFRelease(src);
    if (url) CFRelease(url);
    if (h->slice < 0 && g_failed++ < 5) fprintf(stderr, "[hd] could not read %s\n", h->path);
    return h->slice;
}

uint32_t gta1_hd_tile(void *device, const uint8_t *tile, const uint8_t *lut_block, uint8_t shade) {
    if (!g_on && !g_dump[0]) return 0;
    g_dev = (id<MTLDevice>)device;
    seen_t *s = name_of(tile, 256);
    if (!s) return 0;
    if (g_dump[0]) dump(s, tile, 256, lut_block, shade);
    hd_t *h = g_on ? find_hd(s->name) : NULL;
    if (!h) return 0;
    int slice;
    @autoreleasepool { slice = load(h); }
    if (slice <= 0) return 0;
    return (uint32_t)slice | (uint32_t)s->orient << 12 | (uint32_t)h->shade << 16;
}

/* A sprite: its w x h texels (rows 256 apart) named by their hash and size,
 * never turned (the game turns sprites by their corners, not their texels).
 * Dumped as gta1-sprite-HHHHHHHHHHHHHHHH-SS.png, texel 0 transparent. Damaged
 * cars and the like are other texels, so other names: drawn as the game's. */
uint32_t gta1_hd_sprite(void *device, const uint8_t *px, int w, int h, const uint8_t *lut_block, uint8_t shade) {
    if ((!g_on && !g_dump[0]) || w < 1 || h < 1 || w > 256 || h > 256) return 0;
    g_dev = (id<MTLDevice>)device;
    uint64_t name = 1469598103934665603ull;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) name = (name ^ px[y * 256 + x]) * 1099511628211ull;
    name = (name ^ (uint64_t)(w << 9 | h)) * 1099511628211ull;
    if (g_dump[0] && first_dump(name)) {
        uint8_t *rgba = calloc((size_t)w * (size_t)h, 4);
        if (rgba) {
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    uint8_t t = px[y * 256 + x], *o = rgba + 4 * ((size_t)y * w + x);
                    if (t) colour(lut_block, t, shade, o), o[3] = 255;
                }
            char path[1200];
            snprintf(path, sizeof path, "%s/gta1-sprite-%016llx-%02x.png", g_dump, (unsigned long long)name, shade);
            write_png(path, rgba, w, h, 1);
            free(rgba);
        }
    }
    hd_t *hd = g_on ? find_hd(name) : NULL;
    if (!hd) return 0;
    int slice;
    @autoreleasepool { slice = load(hd); }
    if (slice <= 0) return 0;
    return (uint32_t)slice | (uint32_t)hd->shade << 16;
}

void *gta1_hd_texture(void) { return g_tex; }

void gta1_hd_report(void) {
    if (g_on || g_dump[0])
        fprintf(stderr, "[hd] %zu tiles seen, %zu tiles and sprites dumped, %d HD ones drawn from (%d unreadable)\n",
                g_nseen, g_ndumped, g_loaded, g_failed);
}
