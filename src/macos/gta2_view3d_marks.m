/*
 * gta2_view3d_marks.m - GTA2 in 3D: the GTA III markers' cache, its GPU textures and the arrows' vertex ring.
 *
 * The option "3D markers" ([game] marks3d=gta3|simple, gta_menu.c) says whether the mission arrows are GTA III's
 * arrow model or the simple home-made arrow (gta2_view3d_arrow.c). With gta3, the cache (gta2_marks3d.h: the user's
 * own disc, converted by tools/gta3_xbox_marks.py into [game] marks3d_dir, gta3-marks/ beside the ini) is opened at
 * start (gta2_main.c), as gta2_view3d_props.m opens the props' cache, or at the first 3D frame after the option turns
 * on; it is freed when the option turns off. A missing folder, model or texture is said once and leaves that piece
 * to the simple drawing. The textures are made on the GPU at their first use (gta2_view3d_g3_texture_make).
 *
 * The ring: the arrows' vertices go into one of V3D_MARK_RING shared buffers a frame (the presenter's wait in
 * hle_metal_frame(take) leaves at most one 3D frame outstanding), so the CPU never writes a buffer the GPU may still
 * read and nothing is allocated a frame. The buffers are made at the first request, at the largest size the caller
 * can need (every arrow at its largest); made again only if a later request is larger (a cache with a larger arrow
 * opened): the frames in flight keep theirs, the command buffers retaining what they use.
 */
#import <Metal/Metal.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "gta2_hle_extensions.h"
#include "gta2_view3d.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_marks.h"

int gta_menu_gta2_marks3d(void);                                  /* gta_menu.c: 1 GTA III models, 0 simple */
int gta_menu_gta2_radar(void);                                    /* ...1 GTA III's radar, 0 off: it takes its textures from here too */
const char *gta_menu_gta2_marks3d_dir(char *buf, size_t n);       /* ...the cache folder */

static g3k_cache_t g_k;
static int g_open;                                   /* g_k holds the cache */
static int g_failed;                                 /* the cache could not be opened: said; tried again once the option was off */
static int g_want_said = -1;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static id<MTLTexture> g_tex[G3K_TEXS];
static int8_t g_tex_state[G3K_TEXS];                 /* 0 not made, 1 made, -1 could not be */
static id<MTLBuffer> g_ring[V3D_MARK_RING];
static size_t g_ring_bytes;                          /* the ring's buffers' size, 0 none */
static size_t g_ring_fail;                           /* a size the ring could not be made at (said): not tried again at it or above */
static int g_ring_at;

static void on_draw_thread(void) {
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
}

static void cache_close(void) {
    for (int k = 0; k < G3K_TEXS; k++) [g_tex[k] release], g_tex[k] = nil, g_tex_state[k] = 0;
    if (g_open) g3k_close(&g_k);
    g_open = 0;
}

static void ring_free(void) {
    for (int k = 0; k < V3D_MARK_RING; k++) [g_ring[k] release], g_ring[k] = nil;
    g_ring_bytes = 0;
}

static void cache_open(void) {
    char dir[PATH_MAX], why[512], miss[256];
    struct stat st;
    if (!gta_menu_gta2_marks3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] marks: no folder (no ini path to find gta3-marks beside); the simple arrows stay\n");
        g_failed = 1;
        return;
    }
    if (stat(dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        fprintf(stderr, "[3d] marks: no folder (python3 tools/gta3_xbox_marks.py convert <iso> %s); the simple arrows stay\n", dir);
        g_failed = 1;
        return;
    }
    why[0] = 0;
    if (g3k_open(&g_k, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] marks: %s: %s; the simple arrows stay (python3 tools/gta3_xbox_marks.py convert <iso> %s)\n", dir, why, dir);
        g_failed = 1;
        return;
    }
    g_open = 1, g_failed = 0;
    int ntex = 0;
    for (int k = 0; k < G3K_TEXS; k++) ntex += g_k.tex_index[k] >= 0;
    /* g3k_open keeps a model's load error in why even when it returns 0: it is the reason only when a piece is missing */
    int nmiss = g3k_missing(&g_k, miss, sizeof miss);
    fprintf(stderr, "[3d] marks: GTA III markers from %s: arrow %s, zonecylb %s, textures %d of %d (disc %.12s...); missing: %s%s%s%s%s\n",
            dir, g_k.have_arrow ? "yes" : "no", g_k.have_cyl ? "yes" : "no", ntex, G3K_TEXS, g_k.sha256, nmiss ? miss : "none",
            nmiss && why[0] ? " (" : "", nmiss && why[0] ? why : "", nmiss && why[0] ? ")" : "",
            g_k.have_arrow ? "" : "; the simple arrows stay");
}

void gta2_view3d_marks_start(void) {
    if (!g_gta2_3d_want) return;                     /* read at the first 3D frame, if F9 turns the view on */
    if (!gta_menu_gta2_marks3d()) fprintf(stderr, "[3d] marks: simple arrows (the option: [game] marks3d=simple)\n");
    if (v3d_marks_use(gta_menu_gta2_marks3d(), gta_menu_gta2_radar()) & V3D_MARKS_CACHE) cache_open();   /* the radar's textures too */
    g_want_said = gta_menu_gta2_marks3d();
}

const g3k_cache_t *gta2_view3d_marks_cache(void) {
    if (g_exit) return NULL;
    on_draw_thread();
    int models = gta_menu_gta2_marks3d();
    if (models != g_want_said) {
        fprintf(stderr, "[3d] marks: %s (the option)\n", models ? "GTA III models" : "simple arrows");
        g_want_said = models;
    }
    /* open while "3D markers" or "Radar" wants it; the caller draws the models only with "3D markers" at GTA III models */
    if (!(v3d_marks_use(models, gta_menu_gta2_radar()) & V3D_MARKS_CACHE)) {
        if (g_open) cache_close(), fprintf(stderr, "[3d] marks: the GTA III markers' cache freed (\"3D markers\" simple, \"Radar\" off)\n");
        g_failed = 0;                                /* wanted again later: tried again */
        return NULL;
    }
    if (!g_open && !g_failed) cache_open();
    return g_open ? &g_k : NULL;
}

id<MTLTexture> gta2_view3d_marks_texture(int which) {
    if (g_exit || !g_open || which < 0 || which >= G3K_TEXS || g_k.tex_index[which] < 0) return nil;
    if (g_tex_state[which]) return g_tex_state[which] > 0 ? g_tex[which] : nil;
    g_tex_state[which] = -1;                         /* tried once; gta2_view3d_g3_texture_make says why */
    id<MTLTexture> x = gta2_view3d_g3_texture_make((id<MTLDevice>)hle_metal_device(), &g_k.tex.textures[g_k.tex_index[which]], "marks");
    if (!x) return nil;
    g_tex[which] = x, g_tex_state[which] = 1;
    return x;
}

id<MTLBuffer> gta2_view3d_marks_ring(size_t bytes) {
    if (g_exit || !bytes) return nil;
    on_draw_thread();
    if (bytes > g_ring_bytes) {
        if (g_ring_fail && bytes >= g_ring_fail) return nil;
        id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
        int ok = dev != nil;
        ring_free();
        for (int k = 0; k < V3D_MARK_RING && ok; k++) {
            g_ring[k] = [dev newBufferWithLength:bytes options:MTLResourceStorageModeShared];
            ok = g_ring[k] != nil;
        }
        if (!ok) {
            ring_free();
            g_ring_fail = bytes;
            fprintf(stderr, "[3d] marks: no %d vertex buffers of %zu bytes for the arrows; the arrows are left to the 2D\n",
                    V3D_MARK_RING, bytes);
            return nil;
        }
        g_ring_bytes = bytes;
    }
    return g_ring[g_ring_at];
}

void gta2_view3d_marks_frame(void) {
    g_ring_at = (g_ring_at + 1) % V3D_MARK_RING;
}

void gta2_view3d_marks_exit(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        cache_close();
        ring_free();
    } else if (g_open || g_ring_bytes) {
        fprintf(stderr, "[3d] marks: the process leaves from %s; the markers are left to its end\n",
                g_draw_thread_set ? "another thread" : "before any 3D frame");
    }
}
