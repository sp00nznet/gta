/*
 * gta2_hd.c - GTA2 tiles, sprites and font glyphs from an HD pack (--hd-pack
 * DIR, a directory made by tools/gta2_hd_pack.py compile; the pack format is
 * docs/gta2-hd-pack.md).
 *
 * Identity comes from the game, never from a texture's address. The loaded
 * style is recognised by the SHA256 of its palette index (PALX) in
 * memory (style+0x28) against the pack's styles, again as each style's
 * registrations start (the three cities share their sprite pages). Then, as the game registers each image with d3ddll,
 * the image is matched by what it is and checked by the SHA256 of its
 * indices against the pack's entry: a tile at 0x004C3089 (esi the tile), a
 * sprite or glyph with its default palette at 0x004C27DD (esi its absolute
 * SPRX index), a remap at 0x004C2898 (edi the remap; the index from the
 * record's place in SPRX). Anything that does not match stays original.
 * A descriptor whose palette the game changes (gbh_AssignPalette), whose
 * pixels it locks (gbh_LockTexture) or that it frees (gbh_FreeTexture) loses
 * its HD image. Sprites with deltas (cars' lights, doors and damage, some
 * HUD icons) are composed by the game into a cache entry: see
 * gta2_hd_composite. Other work buffers stay original.
 *
 * d3ddll uploads a descriptor into a cache slot lazily (sub_00E02810 ->
 * sub_00E061D0, 0x00E02939): there the drawn DirectDraw surface is tied to
 * the image, with the surface's generation after the upload; any later
 * change to the surface moves the generation on and ends the tie.
 *
 * d3d_metal.m asks (hle_metal_texture_hook) when it builds the slot's
 * texture: the answer is the slot scaled by the pack's factor, nearest, with
 * the image's corner (the upload writes it at the slot's top left) in the HD
 * colours. Each colour goes through what the original texel went through:
 * d3ddll's palette conversion keeps a channel's top bits for the surface's
 * format, and the rasteriser widens them back to 8 (d3d_raster.c's
 * tex_cache). Alpha and the colour key are the original texel's, so the
 * coverage never changes. UVs are the slot's, normalised, so the bigger
 * texture maps the same way. A pack that is the original scaled up nearest
 * therefore draws the same picture.
 */
#ifdef __ANDROID__
#include "android_sha256.h"     /* GTA2 on Android (docs/android.md): in place of CommonCrypto */
#include "android_vm_read.h"    /* ... and process_vm_readv in place of mach */
#else
#include <CommonCrypto/CommonDigest.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "ddraw_int.h"

#define STYLE_VA 0x00670684u                         /* the loaded style object */

enum { K_TILE, K_SPRITE, K_DELTA };                 /* a delta: index the sprite, variant its number */
/* A remap's delta: index the sprite | its palette key << 16 (the key: the
 * virtual palette, as the composition cache records it; 0 the default). */
#define DELTA_INDEX(sprite, key) ((uint32_t)(sprite) | (uint32_t)(key) << 16)
typedef struct { char name[16]; uint32_t bytes; uint8_t sha[32]; } style_t;
typedef struct {
    int style, kind, variant; uint32_t index; int w, h, scale; uint8_t sha[32]; char file[256]; uint8_t *rgba; uint64_t used;
    char orig_file[256]; uint8_t *orig;            /* sprites and deltas: the x1 original (RGBA), to check against */
    int restyle;                                   /* a glyph drawn anew (font-restyle-v1): its own alpha, not the original's */
} entry_t;
static style_t g_styles[8];
static int g_nstyles;
static entry_t *g_entries;
static int g_nentries;
static char g_dir[1024];
static int g_on;

/* entry lookup: (style, kind, index, variant) -> entry */
#define ESLOTS 65536
static int32_t *g_emap;
static uint64_t ekey(int style, int kind, uint32_t index, int variant) {
    return (uint64_t)(style + 1) << 56 | (uint64_t)kind << 52 | (uint64_t)(uint16_t)(variant + 1) << 32 | index;
}
/* A remapped car's palette key -> its remap number (from the pack's remap deltas). */
#define KSLOTS 256
static struct { int style; uint16_t key; int remap; } g_keyremap[KSLOTS];
static int g_nkeyremap;
static int remap_of_key(int style, uint16_t key) {
    for (int i = 0; i < g_nkeyremap; i++) if (g_keyremap[i].style == style && g_keyremap[i].key == key) return g_keyremap[i].remap;
    return -1;
}
static uint32_t ehash(uint64_t k) { return (uint32_t)((k * 0x9E3779B97F4A7C15ull) >> 48) & (ESLOTS - 1); }
static void emap_add(int e) {
    entry_t *x = &g_entries[e];
    uint64_t k = ekey(x->style, x->kind, x->index, x->variant);
    for (uint32_t i = 0, h = ehash(k); i < ESLOTS; i++) {
        int32_t *slot = &g_emap[(h + i) & (ESLOTS - 1)];
        if (*slot < 0) { *slot = e; return; }
    }
}
static int emap_find(int style, int kind, uint32_t index, int variant) {
    uint64_t k = ekey(style, kind, index, variant);
    for (uint32_t i = 0, h = ehash(k); i < ESLOTS; i++) {
        int32_t e = g_emap[(h + i) & (ESLOTS - 1)];
        if (e < 0) return -1;
        if (ekey(g_entries[e].style, g_entries[e].kind, g_entries[e].index, g_entries[e].variant) == k) return e;
    }
    return -1;
}

/* the style in memory: its PALX's address and which pack style it is */
static uint32_t g_sprg_va = 0xFFFFFFFFu;
static int g_cur_style = -1;

/* descriptor -> entry, for this style's registrations */
#define DSLOTS 16384
static struct { uint32_t desc; int entry; } g_desc[DSLOTS];
/* slot surface -> entry and the surface's generation after the upload */
#define SSLOTS 512                                   /* power of two; the cache has fewer slots */
static struct {
    surf_t *s; int entry; uint32_t gen; uint32_t *argb; uint8_t *keyed; uint32_t argb_gen; int w, h;
    uint32_t deltas;                               /* a composed car: its deltas over sprite `entry` (0: none) */
    uint16_t dkey;                                 /* ...from the remap with this palette key (0: the default palette) */
} g_slot[SSLOTS];
static uint64_t g_hits, g_ties, g_refused, g_untied;  /* HD textures given, uploads tied, refused, untied */
static uint64_t g_comp_ties, g_comp_used, g_comp_refused, g_comp_missing, g_comp_remap_used;   /* composed cars: tied, shown, not the expected picture, a delta not in the pack */
static uint64_t g_img_bytes, g_img_peak, g_img_loads;  /* pack images in memory: now, at most; reads */
static uint64_t g_slot_bytes, g_slot_peak;             /* the slots' composed pictures */
/* Pack images stay in memory after use, up to this many bytes (GTA2_HD_BUDGET_MB,
 * 0 for no limit): past it, the least recently used go first. An image is only
 * read while a slot's picture is composed, so one that went is read again. */
static uint64_t g_img_budget = 256ull << 20, g_img_clock, g_img_evicted;
static uint64_t g_img_pin = UINT64_MAX;               /* images used since this clock stay (one composition's) */

static uint64_t img_size(const entry_t *e) { return (uint64_t)e->w * e->scale * (uint64_t)e->h * e->scale * 4u; }
static void img_trim(int keep) {
    while (g_img_budget && g_img_bytes > g_img_budget) {
        int lru = -1;
        for (int i = 0; i < g_nentries; i++)
            if (g_entries[i].rgba && i != keep && g_entries[i].used < g_img_pin &&
                (lru < 0 || g_entries[i].used < g_entries[lru].used)) lru = i;
        if (lru < 0) return;                             /* only the one in use: it stays */
        free(g_entries[lru].rgba), g_entries[lru].rgba = NULL;
        g_img_bytes -= img_size(&g_entries[lru]), g_img_evicted++;
    }
}
/* Entry ei's image in memory: 0, or -1 (unreadable or no memory). */
static int img_load(int ei) {
    entry_t *e = &g_entries[ei];
    e->used = ++g_img_clock;
    if (e->rgba) return 0;
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", g_dir, e->file);
    FILE *f = fopen(path, "rb");
    size_t n = (size_t)img_size(e);
    e->rgba = f ? malloc(n) : NULL;
    if (!f || !e->rgba || fread(e->rgba, 1, n, f) != n) {
        fprintf(stderr, "[hd] cannot read %s: the image stays original\n", path);
        free(e->rgba), e->rgba = NULL;
        if (f) fclose(f);
        return -1;
    }
    fclose(f);
    g_img_loads++, g_img_bytes += n;
    if (g_img_bytes > g_img_peak) g_img_peak = g_img_bytes;
    img_trim(ei);
    return 0;
}

static int hexsha(const char *h, uint8_t out[32]) {
    for (int i = 0; i < 32; i++) {
        unsigned v;
        if (sscanf(h + 2 * i, "%2x", &v) != 1) return 0;
        out[i] = (uint8_t)v;
    }
    return h[64] == 0 || h[64] == ' ' || h[64] == '\n';
}

static int g_trace = -1;                             /* GTA2_HD_TRACE */
int gta2_hd_start(const char *dir) {
#ifdef __ANDROID__
    /* GTA2 on Android, stage 0: Direct3D is the software rasteriser, which asks no texture hook. */
    if (dir) {
        fprintf(stderr, "[hd] HD packs need Direct3D on the GPU (Android stage 4): not loaded\n");
        return -1;
    }
#endif
    if (!dir) return 0;
    g_trace = getenv("GTA2_HD_TRACE") != NULL;
    snprintf(g_dir, sizeof g_dir, "%s", dir);
    char path[1200];
    snprintf(path, sizeof path, "%s/index.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) { fprintf(stderr, "[hd] no compiled pack at %s (tools/gta2_hd_pack.py compile)\n", dir); return -1; }
    char line[1024], name[64], sh[80], file[300], orig[300];
    if (!fgets(line, sizeof line, f) || strncmp(line, "gta2-hd-compiled 3", 18)) {
        fprintf(stderr, "[hd] %s is not a compiled pack v3: compile it again\n", path);
        fclose(f);
        return -1;
    }
    g_emap = malloc(sizeof *g_emap * ESLOTS);
    if (!g_emap) { fclose(f); return -1; }
    memset(g_emap, 0xFF, sizeof *g_emap * ESLOTS);
    while (fgets(line, sizeof line, f)) {
        unsigned bytes, index, key = 0;
        int w, h, scale, variant = -1, kind = -1, remap = -1;
        orig[0] = 0;
        if (sscanf(line, "style %15s %u %64s", name, &bytes, sh) == 3 && g_nstyles < 8) {
            style_t *st = &g_styles[g_nstyles];
            snprintf(st->name, sizeof st->name, "%s", name);
            st->bytes = bytes;
            if (hexsha(sh, st->sha)) g_nstyles++;
            continue;
        }
        char mark[16] = "";
        if (sscanf(line, "tile %15s %u %d %d %d %64s %299s", name, &index, &w, &h, &scale, sh, file) == 7) kind = K_TILE;
        else if (sscanf(line, "sprite %15s %u %d %d %d %d %64s %299s %299s %15s", name, &index, &variant, &w, &h, &scale, sh, file,
                        orig, mark) >= 9)
            kind = K_SPRITE;
        else if (sscanf(line, "delta %15s %u %d %d %d %d %64s %299s %299s", name, &index, &variant, &w, &h, &scale, sh, file,
                        orig) == 9)
            kind = K_DELTA;
        else if (sscanf(line, "deltar %15s %u %d %d %u %d %d %d %64s %299s %299s", name, &index, &variant, &remap, &key, &w,
                        &h, &scale, sh, file, orig) == 11 && index < 65536 && key > 0 && key < 65536 && remap >= 0)
            kind = K_DELTA;
        if (kind < 0) continue;
        int st = -1;
        for (int i = 0; i < g_nstyles; i++) if (!strcmp(g_styles[i].name, name)) st = i;
        if (st < 0 || w < 1 || h < 1 || w > 256 || h > 256 || (scale != 2 && scale != 4 && scale != 8) ||
            variant < -1 || strstr(file, "..") || strstr(orig, "..") || g_nentries >= ESLOTS / 2) continue;
        g_entries = realloc(g_entries, sizeof *g_entries * (size_t)(g_nentries + 1));
        entry_t *e = &g_entries[g_nentries];
        memset(e, 0, sizeof *e);
        e->style = st, e->kind = kind, e->index = index, e->variant = variant, e->w = w, e->h = h, e->scale = scale;
        snprintf(e->file, sizeof e->file, "%s", file);
        snprintf(e->orig_file, sizeof e->orig_file, "%s", orig);
        e->restyle = kind == K_SPRITE && !strcmp(mark, "restyle");
        if (remap >= 0) {                                    /* a remap's delta: keyed by its palette */
            e->index = DELTA_INDEX(index, key);
            int known = remap_of_key(st, (uint16_t)key);
            if (known >= 0 && known != remap) continue;      /* one key, one remap */
            if (known < 0) {
                if (g_nkeyremap >= KSLOTS) continue;
                g_keyremap[g_nkeyremap].style = st, g_keyremap[g_nkeyremap].key = (uint16_t)key;
                g_keyremap[g_nkeyremap++].remap = remap;
            }
        }
        if (!hexsha(sh, e->sha) || emap_find(st, kind, e->index, variant) >= 0) continue;
        emap_add(g_nentries++);
    }
    fclose(f);
    g_on = g_nentries > 0;
    const char *budget = getenv("GTA2_HD_BUDGET_MB");
    if (budget) g_img_budget = (uint64_t)strtoull(budget, NULL, 10) << 20;
    if (getenv("GTA2_HD_PRELOAD")) {                     /* diagnostic: every image read once, the budget applied */
        int bad = 0;
        for (int i = 0; i < g_nentries; i++) bad += img_load(i) != 0;
        fprintf(stderr, "[hd] preload: %d images read (%d unreadable); %.1f MB in memory (peak %.1f, budget %s)\n",
                g_nentries - bad, bad, g_img_bytes / 1048576.0, g_img_peak / 1048576.0,
                g_img_budget ? budget ? budget : "256" : "none");
    }
    fprintf(stderr, "[hd] pack %s: %d images for %d styles\n", dir, g_nentries, g_nstyles);
    return 0;
}

#ifdef __ANDROID__
static void sha256(const void *p, size_t n, uint8_t out[32]) { android_sha256(p, n, out); }
#else
static void sha256(const void *p, size_t n, uint8_t out[32]) { CC_SHA256(p, (CC_LONG)n, out); }
#endif

/* The style in memory, recognised by its PALX (style+0x28): again
 * whenever `force` (a style's registrations starting) or the pages move. */
/* Remap registrations made before the style was known (a district's load
 * registers its remaps before its default sprites, while its palette index
 * is not yet the one the pack names): tied once it is, see identify_style.
 * Only this load's: the list starts again at each remap matrix's start. */
#define PSLOTS 65536                                 /* the whole matrix: ~40000 in wil (peds 474 x 53) */
static struct { uint32_t index, remap, desc, px; uint8_t w, h; } g_pend[PSLOTS];
static int g_npend;
static void tie_pending(void);
static void identify_style(int force) {
    uint32_t style = MEM32(STYLE_VA), sprg = style ? MEM32(style + 0x28) : 0;   /* PALX */
    if (!force && sprg == g_sprg_va) return;
    int was = g_cur_style, now = -1;
    for (int i = 0; sprg && i < g_nstyles; i++) {
        /* A checked copy: a smaller style's pages (the frontend's) end
         * before this size, and reading past them would fault. */
        uint32_t n = g_styles[i].bytes;
        uint8_t got[32], *copy = (uint64_t)sprg + n <= UINT64_C(0x100000000) ? malloc(n) : NULL;
#ifdef __ANDROID__
        int ok = copy && android_vm_read(hle_ptr(sprg), copy, n);
#else
        mach_vm_size_t read = 0;
        int ok = copy && mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)hle_ptr(sprg), n,
                                                (mach_vm_address_t)(uintptr_t)copy, &read) == KERN_SUCCESS && read == n;
#endif
        if (ok) sha256(copy, n, got);
        free(copy);
        if (ok && !memcmp(got, g_styles[i].sha, 32)) { now = i; break; }
    }
    /* Another style (or the same one moved): its descriptors are new ones.
     * The same style again keeps the ties of registrations made already
     * (tiles and sprites register separately); freed descriptors untie
     * themselves (gta2_hd_desc_changed, gbh_FreeTexture). */
    if (now != was || sprg != g_sprg_va) memset(g_desc, 0, sizeof g_desc);
    if (now != was || sprg != g_sprg_va)
        fprintf(stderr, "[hd] style in memory: %s\n", now >= 0 ? g_styles[now].name : "none of the pack's (it stays original)");
    if (force && g_trace > 0) {
        static int told;
        if (told++ < 12) fprintf(stderr, "[hdtrace] identify (forced): PALX %08X -> %s\n", sprg, now >= 0 ? g_styles[now].name : "none");
    }
    g_sprg_va = sprg, g_cur_style = now;
    if (now >= 0 && g_npend) tie_pending();
}

/* Tie descriptor `desc` to entry `e` if the w x h indices at `px` (pitch
 * 256) are the entry's. */
/* GTA2_HD_TRACE: what each registered descriptor is (tile, sprite, remap), so
 * an upload left without a pack image can say what it was. */
#define WSLOTS 131072
static struct { uint32_t desc; uint8_t kind; int16_t variant; uint32_t index; } g_what[WSLOTS];
static void what_note(uint32_t desc, int kind, uint32_t index, int variant) {
    if (g_trace < 0) g_trace = getenv("GTA2_HD_TRACE") != NULL;
    if (g_trace <= 0 || !desc) return;
    uint32_t hh = (desc * 2654435761u) >> 18;
    for (int i = 0; i < WSLOTS; i++) {
        int k = (int)((hh + (uint32_t)i) & (WSLOTS - 1));
        if (!g_what[k].desc || g_what[k].desc == desc) {
            g_what[k].desc = desc, g_what[k].kind = (uint8_t)kind, g_what[k].index = index, g_what[k].variant = (int16_t)variant;
            return;
        }
    }
}
static const char *what_of(uint32_t desc, char *buf, size_t n) {
    uint32_t hh = (desc * 2654435761u) >> 18;
    for (int i = 0; i < WSLOTS; i++) {
        int k = (int)((hh + (uint32_t)i) & (WSLOTS - 1));
        if (g_what[k].desc == desc) {
            if (g_what[k].kind == K_TILE) snprintf(buf, n, "tile %u", g_what[k].index);
            else if (g_what[k].variant < 0) snprintf(buf, n, "sprite %u", g_what[k].index);
            else if (g_what[k].variant == 999) snprintf(buf, n, "an instance of sprite %u (sub_004C2A00)", g_what[k].index);
            else snprintf(buf, n, "sprite %u remap %d", g_what[k].index, g_what[k].variant);
            return buf;
        }
        if (!g_what[k].desc) break;
    }
    return "not registered as a tile or sprite";
}
/* Which sprite's pixels px is (the SPRX records at style+0x20, 8 bytes each:
 * the pixels' place in SPRG at +0); -1 if none. */
static int sprite_of_px(uint32_t px) {
    uint32_t st = MEM32(STYLE_VA), sprx = st ? MEM32(st + 0x20) : 0, sprg = st ? MEM32(st + 0x1C) : 0;
    if (!sprx) return -1;
    for (int i = 0; i < 4096; i++) {
        uint32_t r = MEM32(sprx + 8u * (uint32_t)i);
        if (r == px || (sprg && sprg + r == px)) return i;
    }
    return -1;
}
static void tie_desc(uint32_t desc, int e, uint32_t px, int w, int h) {
    if (e < 0 || !desc || !px || w != g_entries[e].w || h != g_entries[e].h) return;
    uint8_t compact[256 * 256], got[32];
    for (int y = 0; y < h; y++) memcpy(compact + (size_t)w * y, (uint8_t *)hle_ptr(px) + 256 * y, (size_t)w);
    sha256(compact, (size_t)w * h, got);
    if (memcmp(got, g_entries[e].sha, 32)) { g_refused++; return; }
    uint32_t hh = (desc * 2654435761u) >> 18;
    for (int i = 0; i < DSLOTS; i++) {
        int k = (int)((hh + (uint32_t)i) & (DSLOTS - 1));
        if (!g_desc[k].desc || g_desc[k].desc == desc) { g_desc[k].desc = desc, g_desc[k].entry = e; return; }
    }
}

/* Cars with deltas (damage, doors, lights): sub_0044B0C0 composes a sprite
 * and its deltas into a cache entry's buffer, which d3ddll uploads under the
 * entry's own descriptor (its pixels at desc+20). At 0x0044B1B6 the entry is
 * composed: +0 its pixels (pitch 256), +4 the sprite (absolute SPRX index),
 * +8 the deltas, +0x12 the palette's key. A bit under 22 is stored delta n =
 * bit (sub_004C0290); 22 and up, delta bit - 17 mirrored across the sprite's
 * width (sub_004C02D0), applied in bit order. The upload of those pixels is
 * tied to the base sprite with the deltas; the picture is checked against
 * the originals before any HD is used. A remapped car (+0x12 its remap's
 * virtual palette) takes that remap's sprite and deltas when the pack has
 * them (deltar lines); without them, or for a partly cached composition in
 * another order, it stays original. */
#define CSLOTS 64
static struct { uint32_t px, deltas; uint16_t sprite, key; } g_comp[CSLOTS];
static uint16_t g_up_key;                           /* the tied composition's palette key (traces) */
void gta2_hd_composite(uint32_t entry) {
    if (g_trace < 0) g_trace = getenv("GTA2_HD_TRACE") != NULL;
    if (!entry) return;
    uint32_t px = MEM32(entry), deltas = MEM32(entry + 8);
    uint16_t sprite = MEM16(entry + 4);
    if (g_trace)
        fprintf(stderr, "[hdtrace] composite entry %08X px %08X sprite %u deltas %08X drawn %u key %u\n", entry,
                px, sprite, deltas, MEM16(entry + 0x10), MEM16(entry + 0x12));
    if (!g_on || !px) return;
    int free_at = -1;
    for (int i = 0; i < CSLOTS; i++) {
        if (g_comp[i].px == px) { g_comp[i].deltas = deltas, g_comp[i].sprite = sprite, g_comp[i].key = MEM16(entry + 0x12); return; }
        if (!g_comp[i].px && free_at < 0) free_at = i;
    }
    if (free_at >= 0)
        g_comp[free_at].px = px, g_comp[free_at].deltas = deltas, g_comp[free_at].sprite = sprite, g_comp[free_at].key = MEM16(entry + 0x12);
}
static int comp_of(uint32_t px) {
    for (int i = 0; px && i < CSLOTS; i++) if (g_comp[i].px == px) return i;
    return -1;
}

/* Where each pixel of the composed w x h sprite comes from: src[i] -1 the
 * sprite, else the pack entry of the delta that wrote it last, from its
 * position from[i] (mirrored when mir[i]). The runs are the style's own in
 * memory (style+0x54: per sprite, a count at +2 and from +4 per delta a
 * pointer and a size), walked as the two appliers walk them. 0, or -1 when
 * a delta is unknown, missing from the pack, or writes outside the sprite. */
static int comp_map(int style, uint32_t sprite, uint16_t dkey, uint32_t deltas, int w, int h, int *src, uint16_t *from,
                    uint8_t *mir) {
    for (int i = 0; i < w * h; i++) src[i] = -1, from[i] = 0, mir[i] = 0;
    uint32_t st = MEM32(STYLE_VA), tab = st ? MEM32(st + 0x54) : 0;
    if (!tab || sprite >= MEM16(tab)) return -1;
    uint32_t rec = MEM32(tab + 4 + sprite * 4);
    if (!rec) return -1;
    for (int bit = 0; bit < 32; bit++) {
        if (!(deltas >> bit & 1u)) continue;
        int mirrored = bit >= 22, n = mirrored ? bit - 17 : bit;
        if (n >= MEM8(rec + 2)) return -1;
        uint32_t d = rec + 4 + (uint32_t)n * 8, data = MEM32(d), size = MEM16(d + 4);
        if (!data || !size) return -1;
        int e = emap_find(style, K_DELTA, DELTA_INDEX(sprite, dkey), n);
        if (e < 0) { g_comp_missing++; return -1; }
        if (g_entries[e].w != w || g_entries[e].h != h) return -1;
        /* gta2_view3d_carlight.c's walk() is a copy of this walk (the 3D view's car lights): change both together. */
        int32_t cur = 0, edi = w - 1;                    /* the normal applier's cursor; the mirrored one's */
        for (uint32_t at = 0; at < size;) {
            if (size - at < 3) return -1;
            uint32_t off = MEM16(data + at), len = MEM8(data + at + 2);
            at += 3;
            if (size - at < len) return -1;
            cur += (int32_t)off;
            edi += (int32_t)off;
            int32_t t2 = (int32_t)(off & 0xFFu) * 2;
            edi -= t2;
            if (t2 >= 0x100) edi += 0x200;
            for (uint32_t i = 0; i < len; i++, cur++, edi--) {
                int32_t to = mirrored ? edi : cur;
                if (cur < 0 || to < 0 || (cur & 255) >= w || (cur >> 8) >= h || (to & 255) >= w || (to >> 8) >= h) return -1;
                int k = (to >> 8) * w + (to & 255);
                src[k] = e, from[k] = (uint16_t)cur, mir[k] = (uint8_t)mirrored;
            }
            at += len;
        }
    }
    return 0;
}

/* 0x004C3089: tile `tile` registered as descriptor `desc`. */
void gta2_hd_tile(uint32_t tile, uint32_t desc) {
    if (!g_on || !desc) return;
    identify_style((tile & 0xFFFF) == 0);                /* tile 0 starts a style's tiles (0..1023) */
    if (g_cur_style < 0) return;
    what_note(desc, K_TILE, tile & 0xFFFF, -1);
    tie_desc(desc, emap_find(g_cur_style, K_TILE, tile & 0xFFFF, -1), MEM32(desc + 0x14), 64, 64);
}
/* The 3D view's tile array (gta2_view3d.m), which is made from the style's
 * tiles in memory rather than from d3ddll's uploads: the pack's scale for
 * tile `tile` of the style in memory, 0 when the pack is off, the style is
 * not one of its or the tile is not in it. */
int gta2_hd_tile_scale(uint32_t tile) {
    if (!g_on) return 0;
    identify_style(0);
    if (g_cur_style < 0) return 0;
    int e = emap_find(g_cur_style, K_TILE, tile & 0xFFFF, -1);
    return e >= 0 && g_entries[e].w == 64 && g_entries[e].h == 64 ? g_entries[e].scale : 0;
}
/* ...and its image: R G B A, *side x *side (64 x the scale), if the tile's
 * indices (idx, 64 x 64, as the style holds them) are the pack entry's, as
 * tie_desc checks a registration's. Valid until the next call (the images'
 * budget may let it go then). 1 given; 0 not in the pack, -1 refused (other
 * indices) or unreadable. */
int gta2_hd_tile_image(uint32_t tile, const uint8_t idx[64 * 64], int *side, const uint8_t **rgba) {
    if (!gta2_hd_tile_scale(tile)) return 0;
    int e = emap_find(g_cur_style, K_TILE, tile & 0xFFFF, -1);
    uint8_t got[32];
    sha256(idx, 64 * 64, got);
    if (memcmp(got, g_entries[e].sha, 32) || img_load(e) != 0) return -1;
    *side = 64 * g_entries[e].scale, *rgba = g_entries[e].rgba;
    return 1;
}
int gta2_hd_on(void) { return g_on; }
/* 0x004C27DD: sprite `abs` (absolute SPRX index; record at `rec`) registered
 * with its default palette as `desc`. */
void gta2_hd_sprite(uint32_t abs, uint32_t rec, uint32_t desc) {
    if (g_trace > 0) fprintf(stderr, "[hdtrace] sprite %u rec %08X (px %08X %ux%u) desc %08X\n", abs, rec, rec ? MEM32(rec) : 0,
                             rec ? MEM8(rec + 4) : 0, rec ? MEM8(rec + 5) : 0, desc);
    if (!g_on || !desc || !rec) return;
    identify_style(abs == 0);                            /* sprite 0 starts the default registrations */
    if (g_cur_style < 0) return;
    what_note(desc, K_SPRITE, abs, -1);
    tie_desc(desc, emap_find(g_cur_style, K_SPRITE, abs, -1), MEM32(rec), MEM8(rec + 4), MEM8(rec + 5));
}
/* 0x004C2898: a remap registration: record `rec`, remap `remap`, as `desc`.
 * The absolute index is the record's place in SPRX (style+0x20). */
void gta2_hd_sprite_remap(uint32_t rec, uint32_t remap, uint32_t desc) {
    if (!g_on || !desc || !rec) return;
    uint32_t style = MEM32(STYLE_VA), sprx = style ? MEM32(style + 0x20) : 0;
    /* A district's load registers its remaps before its default sprites, and
     * its PALX can sit where the last style's did (the frontend's): the
     * address alone would keep the old identity and leave every remap
     * untied. The matrix starts at the first record, remap 0: identify
     * again there, once a load. */
    if (rec == sprx && remap == 0) g_npend = 0;         /* a remap matrix starts: this load's list */
    identify_style(rec == sprx && remap == 0);
    if (g_trace > 0 && (!sprx || rec < sprx || (rec - sprx) % 8)) {
        static int told;
        if (told++ < 5)
            fprintf(stderr, "[hdtrace] remap registration left out (not a SPRX record): sprx %08X rec %08X remap %u desc %08X\n",
                    sprx, rec, remap, desc);
    }
    if (!sprx || rec < sprx || (rec - sprx) % 8) return;
    if (g_cur_style < 0) {                               /* not known yet: once it is */
        if (g_npend < PSLOTS) {
            g_pend[g_npend].index = (rec - sprx) / 8, g_pend[g_npend].remap = remap, g_pend[g_npend].desc = desc;
            g_pend[g_npend].px = MEM32(rec), g_pend[g_npend].w = MEM8(rec + 4), g_pend[g_npend].h = MEM8(rec + 5);
            g_npend++;
        }
        return;
    }
    what_note(desc, K_SPRITE, (rec - sprx) / 8, (int)remap);
    tie_desc(desc, emap_find(g_cur_style, K_SPRITE, (rec - sprx) / 8, (int)remap), MEM32(rec), MEM8(rec + 4), MEM8(rec + 5));
}
static void tie_pending(void) {
    int n = g_npend;
    g_npend = 0;
    for (int i = 0; i < n; i++) {
        what_note(g_pend[i].desc, K_SPRITE, g_pend[i].index, (int)g_pend[i].remap);
        tie_desc(g_pend[i].desc, emap_find(g_cur_style, K_SPRITE, g_pend[i].index, (int)g_pend[i].remap), g_pend[i].px,
                 g_pend[i].w, g_pend[i].h);
    }
    if (n) fprintf(stderr, "[hd] %d remap registrations from before the style was known, tied where the pack has them\n", n);
}
/* 0x004C2A9A: sub_004C2A00 registered an instance of a sprite (its pixels at
 * px) as `desc`: a copy the game draws into later (LockTexture), so no HD is
 * tied to it; traced, so an upload of it says what it is. */
void gta2_hd_instance(uint32_t px, uint32_t desc) {
    if (!g_on || !desc) return;
    identify_style(0);
    int sp = sprite_of_px(px);
    what_note(desc, K_SPRITE, sp >= 0 ? (uint32_t)sp : 0xFFFFu, 999);
}
static int desc_entry(uint32_t desc) {
    uint32_t h = (desc * 2654435761u) >> 18;
    for (int i = 0; i < DSLOTS; i++) {
        int k = (int)((h + (uint32_t)i) & (DSLOTS - 1));
        if (g_desc[k].desc == desc) return g_desc[k].entry;
        if (!g_desc[k].desc) return -1;
    }
    return -1;
}
/* gbh_AssignPalette (0x00E03FC0), gbh_LockTexture (0x00E03F70) or
 * gbh_FreeTexture (0x00E03D00) on `desc`: its colours or pixels are the
 * game's own from now on, or it is gone - no HD for it. */
void gta2_hd_desc_changed(uint32_t desc) {
    if (!g_on) return;
    uint32_t h = (desc * 2654435761u) >> 18;
    for (int i = 0; i < DSLOTS; i++) {
        int k = (int)((h + (uint32_t)i) & (DSLOTS - 1));
        if (g_desc[k].desc == desc) { if (g_desc[k].entry >= 0) g_untied++; g_desc[k].entry = -1; return; }
        if (!g_desc[k].desc) return;
    }
}
static int slot_of(surf_t *s, int make) {        /* open addressing on the surface's address */
    uint32_t h = (uint32_t)(((uintptr_t)s >> 4) * 2654435761u) >> 23;
    for (int i = 0; i < SSLOTS; i++) {
        int k = (int)((h + (uint32_t)i) & (SSLOTS - 1));
        if (g_slot[k].s == s) return k;
        if (!g_slot[k].s) {
            if (!make) return -1;
            g_slot[k].s = s, g_slot[k].entry = -1;
            return k;
        }
    }
    return -1;
}

/* Around the upload at 0x00E02939: descriptor in esi, cache slot in edi.
 * The uploader's first argument is the slot's texture object [edi+0x24]
 * (pushed right before the call), its DirectDraw surface at +0x5C. */
static surf_t *g_up_surf;
static int g_up_entry;
static uint32_t g_up_deltas;
static uint16_t g_up_dkey;
void gta2_hd_upload_begin(uint32_t desc, uint32_t slot) {
    g_up_surf = NULL;
    if (!g_on || !slot) return;
    uint32_t tex = MEM32(slot + 0x24);
    if (tex < 0x10000u) return;
    /* The upload writes the system-memory surface, then IDirect3DTexture2::Load
     * (0x00E0643A) copies it into the object at +0x50, whose surface the
     * draws use; without one, the surface itself is drawn. */
    uint32_t drawn = MEM32(tex + 0x50) >= 0x10000u ? MEM32(tex + 0x50) : tex;
    g_up_surf = hle_dd_surf(MEM32(drawn + 0x5C));
    g_up_entry = g_up_surf ? desc_entry(desc) : -1;
    g_up_deltas = 0, g_up_dkey = 0;
    int c = g_up_surf && g_up_entry < 0 && g_cur_style >= 0 ? comp_of(MEM32(desc + 20)) : -1;
    if (c >= 0 && g_comp[c].deltas) {                    /* a composed car: its sprite, with the deltas */
        /* In a remap the pack has deltas for: that remap's sprite and deltas;
         * else the default's (a remap without them is then refused by the check). */
        int remap = remap_of_key(g_cur_style, g_comp[c].key);
        g_up_entry = emap_find(g_cur_style, K_SPRITE, g_comp[c].sprite, remap);
        g_up_deltas = g_up_entry >= 0 ? g_comp[c].deltas : 0;
        g_up_dkey = remap >= 0 ? g_comp[c].key : 0;
        g_up_key = g_comp[c].key;
        if (g_up_entry >= 0) g_comp_ties++;
    }
    if (g_trace > 0 && g_up_entry < 0 && g_up_surf) {
        char what[64];
        fprintf(stderr, "[hdtrace] upload desc %08X (%08X %08X %08X %08X %08X %08X) %dx%d: %s%s\n", desc, MEM32(desc), MEM32(desc + 4),
                MEM32(desc + 8), MEM32(desc + 12), MEM32(desc + 16), MEM32(desc + 20), g_up_surf->w, g_up_surf->h,
                what_of(desc, what, sizeof what), comp_of(MEM32(desc + 20)) >= 0 ? " (a composed car)" : "");
        int sp = sprite_of_px(MEM32(desc + 20));
        if (sp >= 0) fprintf(stderr, "[hdtrace]   its pixels are sprite %d's\n", sp);
    }
}
void gta2_hd_upload_end(void) {
    if (!g_up_surf) return;
    int k = slot_of(g_up_surf, g_up_entry >= 0);
    if (k >= 0) {
        g_slot[k].entry = g_up_entry, g_slot[k].gen = g_up_surf->gen, g_slot[k].argb_gen = 0;
        g_slot[k].deltas = g_up_entry >= 0 ? g_up_deltas : 0;
        g_slot[k].dkey = g_up_entry >= 0 ? g_up_dkey : 0;
        if (g_up_entry >= 0) g_ties++;
    }
    g_up_surf = NULL;
}

static int bits_of(uint32_t m) { int n = 0; while (m) n += (int)(m & 1u), m >>= 1; return n; }
static int shift_of(uint32_t m) { int n = 0; if (!m) return 0; while (!(m & 1u)) m >>= 1, n++; return n; }
/* An 8-bit channel as the texel would have it: d3ddll keeps its top bits for
 * the surface, the rasteriser widens them as round(q / max * 255). */
static uint32_t through(uint32_t c8, int bits) {
    if (bits <= 0) return 255;
    if (bits >= 8) return c8;
    uint32_t q = c8 >> (8 - bits), max = (1u << bits) - 1u;
    return (uint32_t)((float)q / (float)max * 255.f + .5f);
}

/* Entry ei's x1 original in memory (kept: small). 0, or -1. */
static int orig_load(int ei) {
    entry_t *e = &g_entries[ei];
    if (e->orig) return 0;
    if (!e->orig_file[0]) return -1;
    char path[1400];
    snprintf(path, sizeof path, "%s/%s", g_dir, e->orig_file);
    FILE *f = fopen(path, "rb");
    size_t n = (size_t)e->w * (size_t)e->h * 4;
    e->orig = f ? malloc(n) : NULL;
    if (!f || !e->orig || fread(e->orig, 1, n, f) != n) {
        fprintf(stderr, "[hd] cannot read %s\n", path);
        free(e->orig), e->orig = NULL;
        if (f) fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

/* A composed car's sources (comp_map), checked: each visible texel of the
 * upload must be what the originals give (the sprite's, or the delta's at
 * its source), through the surface's widths. Loads and pins the images.
 * 0, or -1 (stays original). */
static int comp_ready(surf_t *s, int k, int rb, int gb, int bb, int *src, uint16_t *from, uint8_t *mir) {
    entry_t *e = &g_entries[g_slot[k].entry];
    int w = e->w, h = e->h;
    if (comp_map(e->style, e->index, g_slot[k].dkey, g_slot[k].deltas, w, h, src, from, mir) != 0) {
        if (g_trace > 0) fprintf(stderr, "[hdtrace] car %u deltas %08X: the deltas could not be mapped\n", e->index, g_slot[k].deltas);
        return -1;
    }
    if (orig_load(g_slot[k].entry) != 0 || img_load(g_slot[k].entry) != 0) return -1;
    for (int i = 0; i < w * h; i++) {
        if (src[i] < 0 || g_entries[src[i]].rgba) continue;
        if (orig_load(src[i]) != 0 || img_load(src[i]) != 0) return -1;
    }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            size_t o = (size_t)y * (size_t)s->w + (size_t)x;
            uint32_t v = s->argb[o];
            if (s->keyed[o] || !(v >> 24)) continue;
            int i = y * w + x;
            const uint8_t *c = src[i] < 0 ? e->orig + (size_t)i * 4
                                          : g_entries[src[i]].orig + ((size_t)(from[i] >> 8) * (size_t)w + (from[i] & 255)) * 4;
            uint32_t want = through(c[0], rb) << 16 | through(c[1], gb) << 8 | through(c[2], bb);
            if ((v & 0xFFFFFFu) != want) {
                if (g_trace > 0)
                    fprintf(stderr, "[hdtrace] car %u deltas %08X key %u: pixel %d,%d is %06X, the originals give %06X (%s)\n",
                            e->index, g_slot[k].deltas, g_up_key, x, y, v & 0xFFFFFFu, want, src[i] < 0 ? "sprite" : "delta");
                return -1;
            }
        }
    return 0;
}

/* d3d_metal.m's texture(): the slot's picture with the HD tile, if tied and
 * unchanged since the upload. */
int gta2_hd_texture(surf_t *s, int *w, int *h, const uint32_t **argb, const uint8_t **keyed) {
    if (!g_on || !s->argb) return 0;
    int k = slot_of(s, 0);
    if (k < 0 || g_slot[k].entry < 0) return 0;
    if (s->gen != g_slot[k].gen) { g_slot[k].entry = -1; return 0; }   /* changed since: not the tile any more */
    entry_t *e = &g_entries[g_slot[k].entry];
    int sc = e->scale, W = s->w * sc, H = s->h * sc;
    if (e->w > s->w || e->h > s->h) return 0;
    if (!g_slot[k].argb || g_slot[k].argb_gen != s->argb_gen || g_slot[k].w != W || g_slot[k].h != H) {
        uint32_t rm = s->rmask, gm = s->gmask, bm = s->bmask;
        if (!s->pf_flags && !rm) rm = s->bpp == 16 ? 0xF800 : 0xFF0000, gm = s->bpp == 16 ? 0x07E0 : 0xFF00, bm = s->bpp == 16 ? 0x1F : 0xFF;
        int rb = bits_of(rm), gb = bits_of(gm), bb = bits_of(bm);
        static int src[256 * 256];
        static uint16_t from[256 * 256];
        static uint8_t mir[256 * 256];
        int comp = g_slot[k].deltas != 0;
        g_img_pin = g_img_clock + 1;                      /* this composition's images stay while it is made */
        int ok = comp ? comp_ready(s, k, rb, gb, bb, src, from, mir) : img_load(g_slot[k].entry);
        if (ok != 0) {
            g_img_pin = UINT64_MAX;
            img_trim(-1);
            if (comp) g_comp_refused++;
            g_slot[k].entry = -1;                         /* the slot stays original */
            return 0;
        }
        if (g_slot[k].argb) g_slot_bytes -= (uint64_t)g_slot[k].w * (uint64_t)g_slot[k].h * 5u;
        free(g_slot[k].argb), free(g_slot[k].keyed);
        g_slot[k].argb = malloc((size_t)W * H * 4), g_slot[k].keyed = malloc((size_t)W * H);
        if (!g_slot[k].argb || !g_slot[k].keyed) {
            free(g_slot[k].argb), free(g_slot[k].keyed);
            g_slot[k].argb = NULL, g_slot[k].keyed = NULL;
            return 0;
        }
        g_slot[k].w = W, g_slot[k].h = H;
        g_slot_bytes += (uint64_t)W * (uint64_t)H * 5u;
        if (g_slot_bytes > g_slot_peak) g_slot_peak = g_slot_bytes;
        (void)shift_of;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                size_t o = (size_t)(y / sc) * (size_t)s->w + (size_t)(x / sc), d = (size_t)y * W + (size_t)x;
                uint32_t v = s->argb[o];
                uint8_t key = s->keyed[o];
                if (e->restyle && !comp && x / sc < e->w && y / sc < e->h) {   /* a new letter: where it is drawn */
                    const uint8_t *p = e->rgba + ((size_t)y * (size_t)(e->w * sc) + (size_t)x) * 4;
                    if (p[3] >= 128) v = 0xFF000000u | through(p[0], rb) << 16 | through(p[1], gb) << 8 | through(p[2], bb), key = 0;
                    else v &= 0x00FFFFFFu, key = 1;
                } else if (x / sc < e->w && y / sc < e->h && !key && (v >> 24)) {
                    const uint8_t *p = e->rgba + ((size_t)y * (size_t)(e->w * sc) + (size_t)x) * 4;
                    int i = (y / sc) * e->w + x / sc;
                    if (comp && src[i] >= 0) {                /* the delta's HD block at its source, flipped if mirrored */
                        int fx = from[i] & 255, fy = from[i] >> 8, ix = x % sc, iy = y % sc;
                        if (mir[i]) ix = sc - 1 - ix;
                        p = g_entries[src[i]].rgba + ((size_t)(fy * sc + iy) * (size_t)(e->w * sc) + (size_t)(fx * sc + ix)) * 4;
                    }
                    v = (v & 0xFF000000u) | through(p[0], rb) << 16 | through(p[1], gb) << 8 | through(p[2], bb);
                }
                g_slot[k].argb[d] = v, g_slot[k].keyed[d] = key;
            }
        g_slot[k].argb_gen = s->argb_gen, g_slot[k].w = W, g_slot[k].h = H;
        g_img_pin = UINT64_MAX;
        img_trim(-1);
        if (comp) g_comp_used++, g_comp_remap_used += g_slot[k].dkey != 0;
    }
    *w = W, *h = H, *argb = g_slot[k].argb, *keyed = g_slot[k].keyed;
    g_hits++;
    return 1;
}

/* A surface going away takes its tie with it. */
void gta2_hd_forget(surf_t *s) {                    /* the record stays (probe chains), the tie goes */
    int k = slot_of(s, 0);
    if (k < 0) return;
    if (g_slot[k].argb) g_slot_bytes -= (uint64_t)g_slot[k].w * (uint64_t)g_slot[k].h * 5u;
    free(g_slot[k].argb), free(g_slot[k].keyed);
    g_slot[k].argb = NULL, g_slot[k].keyed = NULL, g_slot[k].entry = -1, g_slot[k].argb_gen = 0, g_slot[k].gen = 0;
    g_slot[k].w = g_slot[k].h = 0, g_slot[k].deltas = 0, g_slot[k].dkey = 0;
}

void gta2_hd_report(void) {
    if (g_on) fprintf(stderr, "[hd] %llu slot uploads tied to pack images, %llu HD texture uses, %llu refused (indices differ), "
                      "%llu untied (palette or pixels changed by the game, or freed)\n", (unsigned long long)g_ties,
                      (unsigned long long)g_hits, (unsigned long long)g_refused, (unsigned long long)g_untied);
    int slots = 0;
    for (int k = 0; k < SSLOTS; k++) slots += g_slot[k].argb != NULL;
    if (g_on) fprintf(stderr, "[hd] cars with deltas: %llu uploads tied, %llu shown in HD (%llu of them remapped), %llu refused "
                      "(not the expected picture: a remap the pack has no deltas for, or another order), %llu with a delta "
                      "not in the pack\n",
                      (unsigned long long)g_comp_ties, (unsigned long long)g_comp_used, (unsigned long long)g_comp_remap_used,
                      (unsigned long long)g_comp_refused, (unsigned long long)g_comp_missing);
    if (g_on) fprintf(stderr, "[hd] memory: pack images %.1f MB (peak %.1f, %llu reads, %llu let go, budget %llu MB), "
                      "composed slots %.1f MB in %d (peak %.1f)\n",
                      g_img_bytes / 1048576.0, g_img_peak / 1048576.0, (unsigned long long)g_img_loads,
                      (unsigned long long)g_img_evicted, (unsigned long long)(g_img_budget >> 20),
                      g_slot_bytes / 1048576.0, slots, g_slot_peak / 1048576.0);
}
