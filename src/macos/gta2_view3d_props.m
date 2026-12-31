/*
 * gta2_view3d_props.m - GTA2 in 3D (mode B): the street props drawn with the
 * user's own GTA III models. See gta2_view3d_props.h.
 *
 * Stage 1, the lamps (the spec's "No jogo: mobília de ladrilho"):
 *  - the placement is gta2_props3d.c's (g3o_place_map): the table's tiles on
 *    the map's floating lids become instances of GTA III models, and the faces
 *    it hides (the replaced lid, GTA2's own pole sides) are left out of the
 *    chunks' meshes through v3d_chunk_faces_skip (gta2_view3d.m's
 *    chunk_build);
 *  - it runs at a level's (or the view's) first map, again whenever a chunk's
 *    hash changes (a block destroyed, a mission's map change), and when the
 *    option or the cache changes; every chunk whose hidden faces changed is
 *    made again (the old skips kept and compared chunk by chunk: an instance
 *    names only the chunks of its tiles, but GTA2's pole may stand in
 *    another);
 *  - the drawing: each model's atomic has its GPU buffers, made once (the
 *    vertices as the cache has them, the indices widened to 32 bits), and
 *    each placement its instance buffer (the 3x4 and the light level at the
 *    foot), grouped by model and atomic. A frame draws, per model and atomic,
 *    the instances within the view's fog end, one instanced draw per material
 *    (its texture), the solid materials first, then the see-through ones (a
 *    material alpha under 255 or a texture with alpha, as the cars take
 *    them) blended far first, without writing the depth;
 *  - the light: the cars' rule without the sun (the props have no normals):
 *    the prelight plus the cars' ambient (0.55), times the scene's tint and
 *    the light level of the ground's lid at the foot (the lid word's bits
 *    10-11, the city's own lid levels);
 *  - the hung lamps (Task 11, the owner's "3D pendurado"): a lamp that cannot
 *    stand is a placement instance flagged hung, drawn with its model's head
 *    triangles alone (head_make's index buffers, as the hung traffic heads):
 *    grouped apart from the standing instances of the same model, culled by
 *    the head's own box, lit by the props' rule with its lamp tile's lid
 *    level (the instance's light) in place of the foot's; no shadow; the
 *    lamps on solid blocks (Task 12, "Embaixo da viga") are hung instances
 *    too, drawn the same way, their light the road's under them;
 *  - the logs: a line at the cache's open (and once, the models the table
 *    names that the cache lacks), a line a level with the props placed, the
 *    heads hung, why lamps do not stand and the tiles kept by reason, the
 *    lamp tiles on solid blocks by how they hang or why they stay, and
 *    every 5 s under GTA2_3D_CHECK=props the props drawn a frame (the hung
 *    heads among them, each handed to the night's lamps).
 *
 * Stage 3, the loose objects (the spec's "No jogo: objetos soltos"): the
 * sprite pass hands over each sprite of type 4 or 5 with its object's model
 * (gta2_view3d.m's obj_read); the table's `object` line for that model gives
 * the GTA III model and its pose (g3o_object_pose, g3o_object_matrix), drawn
 * alone with the lamps' shaders and light, the sprite's fade cut by an
 * ordered dither; the traffic light's housing is fitted to the map
 * (g3o_signal_fit) and its lamp bar's card moved to the model's heads. A
 * model with no line, or whose model or fit fails, keeps its card; the 5 s
 * line under GTA2_3D_CHECK=props counts the cards by model.
 *
 * Stage 3's collectables and floor items (the spec's "Coletáveis e chão",
 * Task 9b): a pickup's `spin` turns about its vertical and bobs by the screen
 * clock (g3o_spin; drawing only, nothing of the game read for it); a `decal`
 * draws no model and hands the card back to be laid flat on the ground
 * (gta2_view3d.m's decal_geom). Every model drawn (not a decal, not hidden)
 * queues its blob shadow (gta2_view3d_shadow_box with GTA III's shad_ped),
 * the box it covers seen from above (g3o_object_footprint) over shad_ped's
 * core; the shadows module draws it only when "3D effects" is gta3 and the
 * cars' cache has the texture, as the cars' and the people's.
 *
 * Resources: the cache, the table, the placement's pool (sized once, at the
 * open) and the models' buffers live while the option is on, opened at start
 * (gta2_main.c) or at the first map after the option turns on, and freed when
 * it turns off, all on the drawing thread but the start. If the cache, a
 * model's buffers or the GPU fail, everything goes and the tiles come back
 * (the chunks they were hidden in made again). Nothing is allocated a frame:
 * the lists of the instances drawn are the pool's, sized at the open.
 */
#import <Metal/Metal.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include "win32hle.h"
#include "gta2_hle_extensions.h"
#include "gta2_props3d.h"
#include "gta2_view3d.h"
#include "gta2_view3d_cars.h"
#include "gta2_view3d_peds.h"                  /* V3D_PED_BLOCKS_PER_UNIT */
#include "gta2_view3d_night.h"                  /* the 2dfx lamps at night (the sky's Task 6) */
#include "gta2_view3d_props.h"
#include "gta2_view3d_shadow.h"
#include "gta2_view3d_shaders.metal.h"

int gta_menu_gta2_props3d(void);                                  /* gta_menu.c: 1 GTA III models, 0 tiles */
const char *gta_menu_gta2_props3d_dir(char *buf, size_t n);       /* ...the cache folder */
const char *gta_menu_gta2_dir(char *buf, size_t n);               /* ...the ini's folder */

#define AMBIENT 0.55f                                /* the cars' (gta2_view3d_cars.m): prelight + this */
#define POOL 16384                                   /* instances a placement can hold (wil places 706 lamps) */
#define CELLS (256 * 256 * 8)                        /* g3o_place_t's skip: a byte a block, ((y * 256) + x) * 8 + z */
#define VIS_MAX 1024                                 /* instances a draw: their list goes by setVertexBytes (4 KB) */

typedef struct {
    int state[G3O_MAX_ATOMICS];                      /* 0 not made, 1 made, -1 could not be */
    id<MTLBuffer> vb[G3O_MAX_ATOMICS], ib[G3O_MAX_ATOMICS];
    uint8_t *trans[G3O_MAX_ATOMICS];                 /* a sub-mesh's material is see-through */
    int any_trans[G3O_MAX_ATOMICS];
    /* a model's heads alone (g3o_head_tris), made at the first hung one (a traffic light's, a hung lamp's): their
     * indices, by sub-mesh */
    int hstate[G3O_MAX_ATOMICS];                     /* 0 not made, 1 made, -1 could not be */
    id<MTLBuffer> hb[G3O_MAX_ATOMICS];
    uint32_t *hfirst[G3O_MAX_ATOMICS], *hcount[G3O_MAX_ATOMICS];
} gmodel_t;
typedef struct { int mi, atomic, hung; uint32_t first, count, nvis; } group_t;   /* instances [first, first + count) of the
                                                                                  * buffer; hung: the heads alone */
typedef struct { float r[12]; float misc[4]; } ginst_t;                    /* the shader's OI: 64 bytes */
typedef struct { float d; uint32_t i; } far_t;
typedef struct { float col[4]; float light[4]; } od_t;                     /* the shader's OD */

static g3o_cache_t g_c;
static g3o_table_t g_t;
static g3o_place_t g_p;
static uint8_t *g_skip_old;                          /* the skips before a placement, for the chunks to make again */
static int g_open;                                   /* the cache, the table and the pool */
static int g_placed;                                 /* g_p's skips are the meshes' (the placement drawn) */
static int g_failed;                                 /* the cache, the GPU or a model could not be: said; tried again once the option was off */
static int g_want_said = -1;
static int g_exit;
static pthread_t g_draw_thread;
static int g_draw_thread_set;
static gmodel_t *g_gm;
static id<MTLTexture> *g_tex;
static int8_t *g_tex_state;                          /* 0 not made, 1 made, -1 could not be */
static uint32_t *g_gcount;                           /* [nmodels * G3O_MAX_ATOMICS * 2]: instances by model, atomic and hung, then
                                                        where they go */
static group_t *g_groups;
static int g_ngroups;
static float (*g_pos)[4];                            /* an instance's centre and radius (blocks), in the buffer's order */
static far_t *g_far;
static uint32_t *g_vis;
static id<MTLBuffer> g_inst;
static id<MTLRenderPipelineState> g_pp_solid, g_pp_blend;
static id<MTLDepthStencilState> g_ds_write, g_ds_test;
static id<MTLSamplerState> g_smp;
static id<MTLTexture> g_white;
static int g_gpu;                                    /* 1 made, -1 could not be */
static uint32_t g_map_gen = 1;                       /* the placements made (a map anew or changed): the traffic lights' fits follow */
static g3o_spin_sizes_t g_spin_sz;                   /* each pickup kind's largest card this level (g3o_spin_side): its size */

/* GTA2_3D_CHECK=props: the 5 s line's counts. */
static uint32_t g_rep_t0;
static uint64_t g_rep_frames, g_n_drawn, g_n_hung, g_n_far, g_n_draws;

static int check_on(void) {
    static int on = -1;
    if (on < 0) on = getenv("GTA2_3D_CHECK") && strstr(getenv("GTA2_3D_CHECK"), "props");
    return on;
}
static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + t.tv_nsec * 1e-9; }
static int exists(const char *path) { struct stat st; return stat(path, &st) == 0; }

/* ---- the cache ---- */

static void gpu_models_free(void) {
    for (uint32_t i = 0; g_gm && i < g_c.nmodels; i++)
        for (int a = 0; a < G3O_MAX_ATOMICS; a++) {
            [g_gm[i].vb[a] release], [g_gm[i].ib[a] release], free(g_gm[i].trans[a]);
            [g_gm[i].hb[a] release], free(g_gm[i].hfirst[a]), free(g_gm[i].hcount[a]);
        }
    free(g_gm), g_gm = NULL;
    for (uint32_t i = 0; g_tex && i < g_c.ntextures; i++) [g_tex[i] release];
    free(g_tex), g_tex = NULL;
    free(g_tex_state), g_tex_state = NULL;
}

static void cache_close(void) {
    if (!g_open) return;
    gpu_models_free();
    [g_inst release], g_inst = nil;
    free(g_skip_old), free(g_gcount), free(g_groups), free(g_pos), free(g_far), free(g_vis);
    g_skip_old = NULL, g_gcount = NULL, g_groups = NULL, g_pos = NULL, g_far = NULL, g_vis = NULL;
    g3o_place_free(&g_p);
    g3o_table_free(&g_t);
    g3o_close(&g_c);
    g_open = 0, g_placed = 0, g_ngroups = 0;
}

/* The models the table names that the cache lacks, said once at the open (a lamp's or tree's tiles stay, `nomodel`; a
 * loose object's card stays). An index.txt cut
 * at a line's end reads as a shorter cache, so this is where a cut cache shows. */
static void say_missing(void) {
    char list[400];
    size_t at = 0;
    uint32_t n = 0;
    list[0] = 0;
    for (uint32_t i = 0; i < g_t.ntiles + g_t.nobjs; i++) {
        int pose = i < g_t.ntiles ? -1 : g_t.objs[i - g_t.ntiles].pose;
        int nm = i < g_t.ntiles ? g_t.tiles[i].nmodels : pose == G3O_OBJ_HIDE || pose == G3O_OBJ_DECAL ? 0 : 1;
        for (int k = 0; k < nm; k++) {
            const char *name = i < g_t.ntiles ? g_t.tiles[i].models[k] : g_t.objs[i - g_t.ntiles].model;
            if (g3o_model(&g_c, name) || strstr(list, name)) continue;   /* a name said once (a substring match only ever says fewer) */
            n++;
            if (at + strlen(name) + 8 < sizeof list) at += (size_t)snprintf(list + at, sizeof list - at, "%s%s", at ? ", " : "", name);
            else if (at >= 3 && at + 5 < sizeof list && strcmp(list + at - 3, "...")) at += (size_t)snprintf(list + at, sizeof list - at, ", ...");
        }
    }
    if (n) fprintf(stderr, "[3d] props: the table names %u model%s the cache lacks: %s; their tiles and cards stay "
                   "(a cache older than the table: convert again)\n", n, n == 1 ? "" : "s", list);
}

static void cache_open(void) {
    char dir[PATH_MAX], idir[PATH_MAX], table[PATH_MAX], why[512];
    if (!gta_menu_gta2_props3d_dir(dir, sizeof dir)) {
        fprintf(stderr, "[3d] props: no folder for the GTA III models (no ini path); the map's tiles are drawn\n");
        g_failed = 1;
        return;
    }
    snprintf(table, sizeof table, "%s/gta2-gta3-props.txt", dir);
    if (!exists(table) && gta_menu_gta2_dir(idir, sizeof idir)) snprintf(table, sizeof table, "%s/gta2-gta3-props.txt", idir);
    if (g3o_open(&g_c, dir, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] props: %s; the map's tiles are drawn (convert your own GTA III Xbox disc: "
                "python3 tools/gta3_xbox_props.py convert <iso> %s)\n", why, dir);
        g_failed = 1;
        return;
    }
    if (g3o_table_load(&g_t, table, why, sizeof why) != 0) {
        fprintf(stderr, "[3d] props: the table: %s; the map's tiles are drawn\n", why);
        g3o_close(&g_c);
        g_failed = 1;
        return;
    }
    uint32_t nm = g_c.nmodels ? g_c.nmodels : 1, nt = g_c.ntextures ? g_c.ntextures : 1;
    g_gm = calloc(nm, sizeof *g_gm);
    g_tex = calloc(nt, sizeof *g_tex);
    g_tex_state = calloc(nt, 1);
    g_gcount = calloc((size_t)nm * G3O_MAX_ATOMICS * 2, sizeof *g_gcount);
    g_groups = calloc((size_t)nm * G3O_MAX_ATOMICS * 2, sizeof *g_groups);
    g_skip_old = calloc(CELLS, 1);
    g_pos = calloc(POOL, sizeof *g_pos);
    g_far = calloc(POOL, sizeof *g_far);
    g_vis = calloc(POOL, sizeof *g_vis);
    int pool = g3o_place_init(&g_p, POOL);
    g_open = 1;                                      /* cache_close frees what was made */
    if (!g_gm || !g_tex || !g_tex_state || !g_gcount || !g_groups || !g_skip_old || !g_pos || !g_far || !g_vis || pool != 0) {
        cache_close();
        fprintf(stderr, "[3d] props: no memory for the models' state and the placement; the map's tiles are drawn\n");
        g_failed = 1;
        return;
    }
    g_failed = 0;
    fprintf(stderr, "[3d] props: GTA III models from %s: %u models, %u textures (disc %.12s...); the table %s, %u tile lines, "
            "%u object lines; %.4f blocks a GTA III unit\n", dir, g_c.nmodels, g_c.ntextures, g_c.sha256, table, g_t.ntiles,
            g_t.nobjs, V3D_PED_BLOCKS_PER_UNIT);
    say_missing();
}

void gta2_view3d_props_start(void) {
    if (!g_gta2_3d_want) return;                     /* read at the first 3D frame, if F9 turns the view on */
    if (gta_menu_gta2_props3d()) cache_open();
    else fprintf(stderr, "[3d] props: tiles (the option: [game] props3d=tiles)\n");
    g_want_said = gta_menu_gta2_props3d();
}

/* ---- the GPU ---- */

static int gpu_init(id<MTLDevice> dev) {
    if (g_gpu) return g_gpu > 0 ? 0 : -1;
    g_gpu = -1;
    if (!dev) return -1;
    @autoreleasepool {
        NSError *err = nil;
        id<MTLLibrary> lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_v3d_props_src] options:nil error:&err];
        if (!lib) {
            fprintf(stderr, "[3d] props: the shaders did not compile: %s\n", err ? err.localizedDescription.UTF8String : "?");
            return -1;
        }
        id<MTLFunction> v = [lib newFunctionWithName:@"v3d_prop_vs"], f = [lib newFunctionWithName:@"v3d_prop_fs"];
        for (int t = 0; t < 2; t++) {
            MTLRenderPipelineDescriptor *d = [[MTLRenderPipelineDescriptor alloc] init];
            d.vertexFunction = v, d.fragmentFunction = f;
            d.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
            d.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
            if (t) {
                d.colorAttachments[0].blendingEnabled = YES;
                d.colorAttachments[0].sourceRGBBlendFactor = d.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorSourceAlpha;
                d.colorAttachments[0].destinationRGBBlendFactor = d.colorAttachments[0].destinationAlphaBlendFactor =
                    MTLBlendFactorOneMinusSourceAlpha;
            }
            id<MTLRenderPipelineState> p = v && f ? [dev newRenderPipelineStateWithDescriptor:d error:&err] : nil;
            if (!p) fprintf(stderr, "[3d] props: pipeline: %s\n", err ? err.localizedDescription.UTF8String : "?");
            if (t) g_pp_blend = p; else g_pp_solid = p;
            [d release];
        }
        [v release], [f release], [lib release];
        MTLDepthStencilDescriptor *dd = [[MTLDepthStencilDescriptor alloc] init];
        dd.depthCompareFunction = MTLCompareFunctionLess, dd.depthWriteEnabled = YES;
        g_ds_write = [dev newDepthStencilStateWithDescriptor:dd];
        dd.depthWriteEnabled = NO;
        g_ds_test = [dev newDepthStencilStateWithDescriptor:dd];
        [dd release];
        MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
        sd.minFilter = sd.magFilter = MTLSamplerMinMagFilterLinear, sd.mipFilter = MTLSamplerMipFilterLinear;
        sd.sAddressMode = sd.tAddressMode = MTLSamplerAddressModeRepeat;
        sd.maxAnisotropy = 4;
        g_smp = [dev newSamplerStateWithDescriptor:sd];
        [sd release];
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1 height:1 mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead, td.storageMode = MTLStorageModeShared;
        g_white = [dev newTextureWithDescriptor:td];
        static const uint32_t white = 0xFFFFFFFFu;
        [g_white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&white bytesPerRow:4];
    }
    if (!g_pp_solid || !g_pp_blend || !g_ds_write || !g_ds_test || !g_smp || !g_white) return -1;
    g_gpu = 1;
    return 0;
}

/* The cache's texture i on the GPU, made at its first use; nil if it cannot be (said once a kind): drawn untextured. */
static id<MTLTexture> texture(id<MTLDevice> dev, uint32_t i) {
    if (i >= g_c.ntextures) return nil;
    if (g_tex_state[i]) return g_tex_state[i] > 0 ? g_tex[i] : nil;
    g_tex_state[i] = -1;
    id<MTLTexture> x = gta2_view3d_g3_texture_make(dev, &g_c.textures[i], "props");
    if (!x) return nil;
    g_tex[i] = x, g_tex_state[i] = 1;
    return x;
}

/* A model's atomic on the GPU: its vertices as the cache has them, its indices as 32 bits. -1 if it cannot be (said). */
static int model_make(id<MTLDevice> dev, int mi, int ai) {
    gmodel_t *g = &g_gm[mi];
    if (g->state[ai]) return g->state[ai] > 0 ? 0 : -1;
    g->state[ai] = -1;
    const g3o_model_t *m = &g_c.models[mi];
    const g3o_atomic_t *a = &m->atomics[ai];
    uint32_t *ix = malloc(sizeof *ix * (a->nidx ? a->nidx : 1));
    g->trans[ai] = calloc(a->nsub ? a->nsub : 1, 1);
    if (!ix || !g->trans[ai] || !a->nverts || !a->nidx) {
        free(ix), free(g->trans[ai]), g->trans[ai] = NULL;
        fprintf(stderr, "[3d] props: %s's atomic %d has no geometry or no memory for it\n", m->name, ai);
        return -1;
    }
    for (uint32_t k = 0; k < a->nidx; k++) ix[k] = a->idx[k];
    g->vb[ai] = [dev newBufferWithBytes:a->verts length:sizeof *a->verts * a->nverts options:MTLResourceStorageModeShared];
    g->ib[ai] = [dev newBufferWithBytes:ix length:sizeof *ix * a->nidx options:MTLResourceStorageModeShared];
    free(ix);
    if (!g->vb[ai] || !g->ib[ai]) {
        [g->vb[ai] release], [g->ib[ai] release], g->vb[ai] = g->ib[ai] = nil;
        fprintf(stderr, "[3d] props: no GPU buffers for %s\n", m->name);
        return -1;
    }
    for (uint32_t s = 0; s < a->nsub; s++) {
        const g3c_sub_t *sb = &a->subs[s];
        g->trans[ai][s] = sb->rgba[3] < 255 || (sb->tex < g_c.ntextures && (g_c.textures[sb->tex].flags & 1));
        g->any_trans[ai] |= g->trans[ai][s];
    }
    g->state[ai] = 1;
    return 0;
}

/* A model's heads alone on the GPU (g3o_head_tris: a traffic light hung past the reach, a hung lamp), after model_make.
 * -1 if they cannot be (said once). */
static int head_make(id<MTLDevice> dev, int mi, int ai) {
    gmodel_t *g = &g_gm[mi];
    if (g->hstate[ai]) return g->hstate[ai] > 0 ? 0 : -1;
    g->hstate[ai] = -1;
    const g3o_model_t *m = &g_c.models[mi];
    const g3o_atomic_t *a = &m->atomics[ai];
    uint32_t *ix = malloc(sizeof *ix * (a->nidx ? a->nidx : 1)), n;
    g->hfirst[ai] = calloc(a->nsub ? a->nsub : 1, sizeof *g->hfirst[ai]);
    g->hcount[ai] = calloc(a->nsub ? a->nsub : 1, sizeof *g->hcount[ai]);
    n = ix && g->hfirst[ai] && g->hcount[ai] ? g3o_head_tris(m, ai, ix, a->nidx, g->hfirst[ai], g->hcount[ai]) : 0;
    if (n) g->hb[ai] = [dev newBufferWithBytes:ix length:sizeof *ix * n options:MTLResourceStorageModeShared];
    free(ix);
    if (!g->hb[ai]) {
        free(g->hfirst[ai]), free(g->hcount[ai]), g->hfirst[ai] = g->hcount[ai] = NULL;
        fprintf(stderr, "[3d] props: %s has no heads to hang (%u triangles within its lights' box) or no buffer for them\n",
                m->name, n / 3);
        return -1;
    }
    g->hstate[ai] = 1;
    return 0;
}

/* The light level (0..3) of the lid a thing stands on at (x, y, z): the block whose top is at z. */
static int floor_light(const v3d_dmap_t *m, float x, float y, float z) {
    int lv = (int)ceilf(z - 1e-3f) - 1;
    if (!m || !(x >= 0 && y >= 0 && x < 256 && y < 256) || lv < 0 || lv > 7) return 0;
    const uint8_t *b = v3d_block(m, (int)x, (int)y, lv);
    unsigned lid = b ? (unsigned)(b[8] | b[9] << 8) : 0;
    return lid & 0x3FF ? (int)(lid >> 10 & 3) : 0;
}
/* ...at an instance's foot: the block whose top the model's base stands on. */
static int foot_light(const v3d_dmap_t *m, const g3o_inst_t *in) {
    return floor_light(m, in->m[3], in->m[7], in->m[11] + in->m[10] * in->model->bbox_min[2]);
}

/* An instance's group: by model, atomic and hung. */
static uint32_t group_key(const g3o_inst_t *in) {
    return ((uint32_t)(in->model - g_c.models) * G3O_MAX_ATOMICS + (uint32_t)in->atomic) * 2 + (in->hung ? 1u : 0u);
}

/* The placement's instances on the GPU, grouped by model, atomic and hung, and their models' buffers (a hung group's
 * heads too: placement hung only models with a head, so a failure there is the GPU's or the memory's). -1 if any cannot
 * be (said): the caller takes the props away. */
static int instances_make(id<MTLDevice> dev, const v3d_dmap_t *m) {
    uint32_t nk = g_c.nmodels * G3O_MAX_ATOMICS * 2, n = g_p.n;
    [g_inst release], g_inst = nil;
    g_ngroups = 0;
    memset(g_gcount, 0, sizeof *g_gcount * nk);
    for (uint32_t i = 0; i < n; i++) g_gcount[group_key(&g_p.inst[i])]++;
    uint32_t at = 0;
    for (uint32_t k = 0; k < nk; k++) {
        if (!g_gcount[k]) continue;
        int mi = (int)(k / 2 / G3O_MAX_ATOMICS), ai = (int)(k / 2 % G3O_MAX_ATOMICS), hung = (int)(k % 2);
        if (model_make(dev, mi, ai) != 0 || (hung && head_make(dev, mi, ai) != 0)) return -1;
        g_groups[g_ngroups++] = (group_t){ mi, ai, hung, at, g_gcount[k], 0 };
        uint32_t c = g_gcount[k];
        g_gcount[k] = at, at += c;                   /* now where the next of them goes */
    }
    if (!n) return 0;
    g_inst = [dev newBufferWithLength:sizeof(ginst_t) * n options:MTLResourceStorageModeShared];
    if (!g_inst) {
        fprintf(stderr, "[3d] props: no GPU buffer for %u instances\n", n);
        return -1;
    }
    ginst_t *gi = (ginst_t *)g_inst.contents;
    for (uint32_t i = 0; i < n; i++) {
        const g3o_inst_t *in = &g_p.inst[i];
        const g3o_model_t *md = in->model;
        uint32_t slot = g_gcount[group_key(in)]++;
        memcpy(gi[slot].r, in->m, sizeof gi[slot].r);
        /* a hung head's light is its lamp tile's lid level (it has no foot) */
        gi[slot].misc[0] = in->hung ? (float)in->light : (float)foot_light(m, in), gi[slot].misc[1] = gi[slot].misc[2] = gi[slot].misc[3] = 0;
        float c[3], h = 0, lo[3], hi[3];
        if (!in->hung || !g3o_head_box(md, in->atomic, lo, hi))   /* culled by its head's box when hung */
            memcpy(lo, md->bbox_min, sizeof lo), memcpy(hi, md->bbox_max, sizeof hi);
        for (int r = 0; r < 3; r++) {
            float mc = 0.5f * (lo[r] + hi[r]), e = hi[r] - lo[r];
            c[r] = mc, h += e * e;
        }
        for (int r = 0; r < 3; r++) g_pos[slot][r] = in->m[4 * r] * c[0] + in->m[4 * r + 1] * c[1] + in->m[4 * r + 2] * c[2] + in->m[4 * r + 3];
        g_pos[slot][3] = 0.5f * sqrtf(h) * in->m[10];
    }
    return 0;
}

/* dirty[ci] set for each chunk whose skips differ between a and b (b NULL: none hidden); how many were not set before. */
static int chunks_changed(const uint8_t *a, const uint8_t *b, uint8_t dirty[V3D_NCHUNK]) {
    static const uint8_t zero[V3D_CHUNK * 8];
    int n = 0;
    for (int ci = 0; ci < V3D_NCHUNK; ci++) {
        int cx = ci % 16, cy = ci / 16, diff = 0;
        for (int y = cy * V3D_CHUNK; y < cy * V3D_CHUNK + V3D_CHUNK && !diff; y++) {
            size_t o = ((size_t)y * 256 + (size_t)cx * V3D_CHUNK) * 8;
            diff = memcmp(a + o, b ? b + o : zero, V3D_CHUNK * 8) != 0;
        }
        if (diff && !dirty[ci]) dirty[ci] = 1, n++;
    }
    return n;
}

/* Everything taken away (the option off, or a failure): the chunks whose faces were hidden marked, then the cache
 * closed, so that they are made again with the tiles. */
static int drop(uint8_t dirty[V3D_NCHUNK]) {
    int n = g_open && g_placed ? chunks_changed(g_p.skip, NULL, dirty) : 0;
    cache_close();
    return n;
}

static int place(const v3d_dmap_t *m, int anew, uint8_t dirty[V3D_NCHUNK]) {
    id<MTLDevice> dev = (id<MTLDevice>)hle_metal_device();
    int first = !g_placed;
    uint32_t was = g_placed ? g_p.placed : 0, was_hung = g_placed ? g_p.hung_heads + g_p.nf_heads : 0;
    if (g_placed) memcpy(g_skip_old, g_p.skip, CELLS);
    else memset(g_skip_old, 0, CELLS);
    const char *st = v3d_style_name();
    double t0 = now_s();
    g_map_gen++;                                     /* the traffic lights' fits are made again */
    if (anew == 2 || first) g3o_spin_sizes_clear(&g_spin_sz);   /* a new level (its own sprites): the pickups' sizes anew */
    g3o_place_map(&g_p, m, &g_t, st, &g_c);
    double ms = (now_s() - t0) * 1000.0;
    if (instances_make(dev, m) != 0) {
        g_placed = 1;                                /* the skips just made go too: the chunks before them are the old ones' */
        memcpy(g_p.skip, g_skip_old, CELLS);
        int n = drop(dirty);
        g_failed = 1;
        fprintf(stderr, "[3d] props: the GTA III models could not be put on the GPU; the map's tiles are drawn\n");
        return n;
    }
    g_placed = 1;
    int n = chunks_changed(g_skip_old, g_p.skip, dirty);
    if (anew == 2 || first) {
        if (!st)
            fprintf(stderr, "[3d] props: the level's style is not wil, ste or bil; no props placed, the tiles stay\n");
        else
            fprintf(stderr, "[3d] props: %s: %u GTA III props placed, %u lamp heads hung (%u lamps); lamps not standing: road %u, "
                    "solid %u, off the map %u, no ground %u, height %u, reach %u, through a wall %u, no ground in the column %u; "
                    "tiles kept: no model %u, no head %u, head through a wall %u, patch partly refused %u, patch with a tile in no "
                    "crown %u, pool full %u; GTA2 poles kept %u; lamp tiles not floating %u: hung under their block %u, under "
                    "their top %u (%u heads); kept: no room %u, opaque lid %u, no model %u, pool full %u; heads too high for a "
                    "light pool %u (%.1f ms, %d chunks made again)\n",
                    st, g_p.placed, g_p.hung_heads, g_p.hung, g_p.road, g_p.solid, g_p.offmap, g_p.noground, g_p.height, g_p.reach,
                    g_p.wall, g_p.hung_nocol, g_p.nomodel, g_p.keep_nohead, g_p.keep_wall, g_p.patch_partial, g_p.patch_stray,
                    g_p.full, g_p.pole_kept, g_p.nf, g_p.nf_under, g_p.nf_top, g_p.nf_heads, g_p.nf_noroom, g_p.nf_opaque,
                    g_p.nf_nomodel, g_p.nf_full, g_p.nf_deep, ms, n);
    } else if (g_p.placed != was || g_p.hung_heads + g_p.nf_heads != was_hung) {
        fprintf(stderr, "[3d] props: the map changed: %u props placed and %u heads hung (%u and %u before), %d chunks made again "
                "(%.1f ms)\n", g_p.placed, g_p.hung_heads + g_p.nf_heads, was, was_hung, n, ms);
    }
    return n;
}

int gta2_view3d_props_map(const v3d_dmap_t *m, int anew, uint8_t dirty[V3D_NCHUNK]) {
    if (g_exit) return 0;
    if (!g_draw_thread_set) g_draw_thread = pthread_self(), g_draw_thread_set = 1;
    int want = gta_menu_gta2_props3d();
    if (want != g_want_said) {
        fprintf(stderr, "[3d] props: %s (the option)\n", want ? "GTA III models" : "tiles");
        g_want_said = want;
    }
    if (!want) {
        int n = 0;
        if (g_open) n = drop(dirty), fprintf(stderr, "[3d] props: the GTA III models freed; the map's tiles are back (%d chunks made again)\n", n);
        g_failed = 0;                                /* turned on again later: tried again */
        return n;
    }
    if (!g_open && !g_failed) cache_open();
    if (!g_open || !m) return 0;
    if (g_placed && !anew) return 0;
    if (gpu_init((id<MTLDevice>)hle_metal_device()) != 0) {
        int n = drop(dirty);
        g_failed = 1;
        fprintf(stderr, "[3d] props: no GPU pipeline; the map's tiles are drawn\n");
        return n;
    }
    return place(m, anew, dirty);
}

v3d_face_skip_fn gta2_view3d_props_skip(void **ctx) {
    if (g_open && g_placed && !g_exit) { *ctx = &g_p; return g3o_skip; }
    *ctx = NULL;
    return NULL;
}

/* ---- drawing ---- */

static int far_first(const void *a, const void *b) {
    float x = ((const far_t *)a)->d, y = ((const far_t *)b)->d;
    return x < y ? 1 : x > y ? -1 : 0;
}

/* A group's materials of one kind (solid, or see-through), for its instances listed in g_vis; a hung group's heads alone. */
static void draw_group(id<MTLRenderCommandEncoder> e, id<MTLDevice> dev, const group_t *g, int trans) {
    const gmodel_t *gm = &g_gm[g->mi];
    const g3o_atomic_t *a = &g_c.models[g->mi].atomics[g->atomic];
    const uint32_t *vis = g_vis + g->first;
    [e setVertexBuffer:gm->vb[g->atomic] offset:0 atIndex:0];
    for (uint32_t off = 0; off < g->nvis; off += VIS_MAX) {
        uint32_t cnt = g->nvis - off < VIS_MAX ? g->nvis - off : VIS_MAX;
        [e setVertexBytes:vis + off length:sizeof *vis * cnt atIndex:3];
        for (uint32_t s = 0; s < a->nsub; s++) {
            const g3c_sub_t *sb = &a->subs[s];
            uint32_t icount = g->hung ? gm->hcount[g->atomic][s] : sb->count, ifirst = g->hung ? gm->hfirst[g->atomic][s] : sb->first;
            if (gm->trans[g->atomic][s] != trans || !icount) continue;
            id<MTLTexture> t = sb->tex != G3C_NO_TEXTURE ? texture(dev, sb->tex) : nil;
            od_t d = { { sb->rgba[0] / 255.0f, sb->rgba[1] / 255.0f, sb->rgba[2] / 255.0f, sb->rgba[3] / 255.0f },
                       { AMBIENT, t ? 1.0f : 0.0f, trans ? 1.0f : 0.0f, 1.0f } };   /* light.w 1: no fade */
            [e setFragmentBytes:&d length:sizeof d atIndex:1];
            [e setFragmentTexture:t ? t : g_white atIndex:0];
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:icount indexType:MTLIndexTypeUInt32
                         indexBuffer:g->hung ? gm->hb[g->atomic] : gm->ib[g->atomic] indexBufferOffset:(NSUInteger)ifirst * 4
                       instanceCount:cnt];
            g_n_draws++;
        }
    }
}

static int g_trans_due;                              /* props_draw drew solids whose groups have see-through materials */

void gta2_view3d_props_draw_trans(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen) {
    if (!g_trans_due) return;
    g_trans_due = 0;
    if (g_exit || !g_open || !g_placed || !g_inst || g_gpu <= 0 || !g_ngroups) return;
    id<MTLDevice> dev = e.device;
    [e setRenderPipelineState:g_pp_blend];
    [e setDepthStencilState:g_ds_test];
    [e setCullMode:MTLCullModeNone];
    [e setVertexBytes:u length:ulen atIndex:1];
    [e setFragmentBytes:u length:ulen atIndex:0];
    [e setVertexBuffer:g_inst offset:0 atIndex:2];
    [e setFragmentSamplerState:g_smp atIndex:0];
    for (int k = 0; k < g_ngroups; k++) {
        group_t *g = &g_groups[k];
        if (!g->nvis || !g_gm[g->mi].any_trans[g->atomic]) continue;
        qsort(g_far + g->first, g->nvis, sizeof *g_far, far_first);
        for (uint32_t i = 0; i < g->nvis; i++) g_vis[g->first + i] = g_far[g->first + i].i;
        draw_group(e, dev, g, 1);
    }
}

void gta2_view3d_props_draw(id<MTLRenderCommandEncoder> e, const float eye[3], const void *u, size_t ulen, float far) {
    g_trans_due = 0;
    if (g_exit || !g_open || !g_placed || !g_inst || g_gpu <= 0 || !g_ngroups) return;
    id<MTLDevice> dev = e.device;
    [e setRenderPipelineState:g_pp_solid];
    [e setDepthStencilState:g_ds_write];
    [e setCullMode:MTLCullModeNone];                 /* the matrix mirrors (model +Y is north): drawn both sides, as the cars */
    [e setVertexBytes:u length:ulen atIndex:1];
    [e setFragmentBytes:u length:ulen atIndex:0];
    [e setVertexBuffer:g_inst offset:0 atIndex:2];
    [e setFragmentSamplerState:g_smp atIndex:0];
    int any_trans = 0;
    const ginst_t *gi = (const ginst_t *)g_inst.contents;
    for (int k = 0; k < g_ngroups; k++) {
        group_t *g = &g_groups[k];
        g->nvis = 0;
        for (uint32_t i = g->first; i < g->first + g->count; i++) {
            float dx = g_pos[i][0] - eye[0], dy = g_pos[i][1] - eye[1], dz = g_pos[i][2] - eye[2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (d - g_pos[i][3] > far) { g_n_far++; continue; }
            g_far[g->first + g->nvis] = (far_t){ d, i };
            g_vis[g->first + g->nvis++] = i;
            gta2_view3d_night_prop(g_c.models[g->mi].name, gi[i].r);   /* its 2dfx lamps' coronas and pools */
            g_n_hung += g->hung != 0;                /* a hung head handed to the night's lamps (Task 11's and Task 12's) */
        }
        g_n_drawn += g->nvis;
        if (!g->nvis) continue;
        any_trans |= g_gm[g->mi].any_trans[g->atomic];
        draw_group(e, dev, g, 0);
    }
    g_trans_due = any_trans;                         /* the leaves wait for the blob shadows (props_draw_trans) */
    g_rep_frames++;
    if (!check_on()) return;
    uint32_t t = hle_ticks_ms();
    if (!g_rep_t0) g_rep_t0 = t;
    if (t - g_rep_t0 < 5000) return;
    double f = (double)g_rep_frames;
    fprintf(stderr, "[3d] props: a frame over %llu frames: %.1f GTA III props drawn (%.1f of them hung lamp heads, handed to "
            "the night's lamps) of %u placed and hung (%.1f past the fog, %.1f draws)\n", (unsigned long long)g_rep_frames, g_n_drawn / f, g_n_hung / f, g_p.n, g_n_far / f,
            g_n_draws / f);
    g_rep_t0 = t, g_rep_frames = g_n_drawn = g_n_hung = g_n_far = g_n_draws = 0;
}

/* ---- the loose objects (stage 3) ----
 * Each object the sprite pass hands over is looked up by its GTA2 model in the table's `object` lines
 * (g3o_object_pose) and drawn alone, as a single instance (setVertexBytes: nothing allocated), with the lamps'
 * shaders and light (the floor's lid level under the sprite) and the sprite's fade cut by the ordered dither.
 *  - falling: drawn lying at once (Ruling G's fallback). GTA2 keeps no fraction of a fall: the countdown that was
 *    to give it, the word [[obj+0x10]+0x28] sub_00487A30 runs to 0 (0x00487B49..0x00487B5D), reads 0 through a
 *    cone's whole fall in game (Task 9, work/o9/cones: 17 frames of model 155, "cd 0" in each).
 *  - signal: the traffic light's housing, placed by g3o_signal_fit on the live map. Its lamp bar (kind 0xFF) is
 *    then drawn as GTA III's lit lamp (gta2_view3d_props_signal_lamp; Ruling AA, the owner's "nada fica 2D"): the
 *    lamp its frame lights (g3o_signal_lamp_of_frame) on the head facing its way, a lens-sized disc square to that
 *    head (g3o_signal_lamp: on the lamp's 2dfx light, the dome of the lens), emissive in the frame's own colour (its
 *    image's commonest, taken from its texels as a car's roof is). The card stays only when the housing's fit is
 *    refused; with the fit but no lamp (a frame not one of the three, its texels not at hand, a head without three
 *    lights) the card moves to the heads, as before. */

#define SIGNALS 64                                   /* traffic lights drawn a frame */
#define KINDS 512                                    /* GTA2 kinds counted by the 5 s line (they are under 0x128) */
static struct { float pos[3], heading, head[3], m[12]; const g3o_model_t *md; } g_sig[SIGNALS];
/* The traffic lights' fits, kept while their object, place and heading and the map stay (the fit scans the map:
 * a few hundred ground lookups each), until the map is placed again (g_map_gen). */
static struct { uint32_t obj; float pos[3], heading; uint32_t gen; int rc; float m[12], head[3]; uint64_t frame; } g_fit[SIGNALS];

/* shad_ped's alpha is at least half of its peak over 0.7 of the quad (gta2_view3d_shadow.h, V3D_SHADOW_PED): an
 * object's quad is its box over this, so that the shadow's core covers the box as a person's covers the person. */
#define SHADOW_CORE 0.7f
static int g_nsig;
static double g_spin_t;                              /* this frame's screen clock (objects_begin), seconds: the pickups' turn */
static const void *g_ou;                             /* this frame's U, its size and map (objects_begin) */
static size_t g_oulen;
static const v3d_dmap_t *g_omap;
static uint64_t g_oframe;
/* GTA2_3D_CHECK=props: the 5 s line's counts. */
static uint32_t g_orep_t0;
static uint64_t g_orep_frames, g_o_model, g_o_hidden, g_o_card, g_o_lamp_lit, g_o_lamp_moved, g_o_lamp_kept, g_o_spin, g_o_decal, g_o_hung;
static uint8_t g_o_lamp_rgb[3][3];                   /* the last colour each lamp (G3O_LAMP_*) was lit in, for the line */
static uint8_t g_o_lamp_seen[3];
static uint32_t g_o_cards[KINDS], g_o_refused[G3O_FIT_NREASONS];

static void objects_report(void) {
    if (!check_on()) return;
    uint32_t t = hle_ticks_ms();
    if (!g_orep_t0) g_orep_t0 = t;
    if (t - g_orep_t0 < 5000 || !g_orep_frames) return;
    double f = (double)g_orep_frames;
    char cards[400], refused[200];
    size_t at = 0;
    cards[0] = refused[0] = 0;
    for (int k = 0; k < KINDS; k++)
        if (g_o_cards[k] && at + 24 < sizeof cards) at += (size_t)snprintf(cards + at, sizeof cards - at, " %d:%.1f", k, g_o_cards[k] / f);
    at = 0;
    for (int r = 1; r < G3O_FIT_NREASONS; r++)
        if (g_o_refused[r]) at += (size_t)snprintf(refused + at, sizeof refused - at, " %s %.1f", g3o_fit_reason(r), g_o_refused[r] / f);
    char lit[80];
    at = 0, lit[0] = 0;
    for (int l = 0; l < 3; l++)
        if (g_o_lamp_seen[l])
            at += (size_t)snprintf(lit + at, sizeof lit - at, " %s #%02X%02X%02X", l == G3O_LAMP_TOP ? "top" : l == G3O_LAMP_MIDDLE ? "middle" : "bottom",
                                   g_o_lamp_rgb[l][0], g_o_lamp_rgb[l][1], g_o_lamp_rgb[l][2]);
    fprintf(stderr, "[3d] props: loose objects a frame over %llu frames: %.1f GTA III models (%.1f of them spinning pickups, %.1f "
            "traffic lights' heads hung past the reach), %.1f hidden, %.1f decals, %.1f cards (by model:%s); traffic lights refused:%s; "
            "signal lamps lit %.1f (%s), cards at a model's heads %.1f, kept %.1f\n", (unsigned long long)g_orep_frames, g_o_model / f,
            g_o_spin / f, g_o_hung / f, g_o_hidden / f, g_o_decal / f, g_o_card / f, cards[0] ? cards : " none",
            refused[0] ? refused : " none", g_o_lamp_lit / f, lit[0] ? lit + 1 : "none", g_o_lamp_moved / f, g_o_lamp_kept / f);
    g_orep_t0 = t, g_orep_frames = g_o_model = g_o_hidden = g_o_card = g_o_lamp_lit = g_o_lamp_moved = g_o_lamp_kept = 0;
    g_o_spin = g_o_decal = g_o_hung = 0;
    memset(g_o_lamp_seen, 0, sizeof g_o_lamp_seen);
    memset(g_o_cards, 0, sizeof g_o_cards), memset(g_o_refused, 0, sizeof g_o_refused);
}

int gta2_view3d_props_objects_begin(const void *u, size_t ulen, const v3d_dmap_t *map) {
    g_nsig = 0;
    if (g_exit || !g_open || g_gpu <= 0 || !gta_menu_gta2_props3d()) return 0;
    g_ou = u, g_oulen = ulen, g_omap = map;
    g_spin_t = now_s();
    g_oframe++, g_orep_frames++;
    objects_report();
    return 1;
}

/* g3o_signal_fit through g_fit: the same object at the same place, heading and map takes its last fit. With no live
 * map nothing is fitted and nothing kept. */
static int signal_fit(const v3d_obj_t *o, const g3o_pose_t *p, float m[12], float head[3]) {
    int k = -1, old = 0;
    if (!g_omap) return G3O_FIT_NOMODEL;             /* no live map: refused this frame, not kept (the map may come
                                                        live without a placement) */
    for (int i = 0; i < SIGNALS; i++) {
        if (g_fit[i].obj == o->obj && g_fit[i].gen == g_map_gen && !memcmp(g_fit[i].pos, o->pos, sizeof g_fit[i].pos) &&
            g_fit[i].heading == o->heading) { k = i; break; }
        if (g_fit[i].frame < g_fit[old].frame) old = i;
    }
    if (k < 0) {
        k = old;
        g_fit[k].obj = o->obj, memcpy(g_fit[k].pos, o->pos, sizeof g_fit[k].pos), g_fit[k].heading = o->heading, g_fit[k].gen = g_map_gen;
        g_fit[k].rc = g3o_signal_fit(g_omap, p->model, p->atomic, o->pos, o->heading, g_fit[k].m, g_fit[k].head);
    }
    g_fit[k].frame = g_oframe;
    memcpy(m, g_fit[k].m, sizeof g_fit[k].m), memcpy(head, g_fit[k].head, sizeof g_fit[k].head);
    return g_fit[k].rc;
}

/* One model's atomic at matrix m: the solid materials, then the see-through ones blended; with heads, a signal's heads
 * alone (head_make). lit: the object's light (g3o_object_lit: a fixed light, a pickup's G3O_PICKUP_LIGHT or the card's
 * for a model with no prelight, goes to the shader as the instance's misc.y, in place of the prelight and the lid, its
 * colour lit.rgb times the material's). 0 if its buffers cannot be. */
static int object_draw(id<MTLRenderCommandEncoder> e, const g3o_model_t *md, int ai, const float m[12], int light, float fade,
                       g3o_lit_t lit, int heads) {
    id<MTLDevice> dev = e.device;
    int mi = (int)(md - g_c.models);
    if (model_make(dev, mi, ai) != 0 || (heads && head_make(dev, mi, ai) != 0)) return 0;
    const gmodel_t *gm = &g_gm[mi];
    const g3o_atomic_t *a = &md->atomics[ai];
    ginst_t gi;
    static const uint32_t first = 0;
    memcpy(gi.r, m, sizeof gi.r);
    gi.misc[0] = (float)light, gi.misc[1] = lit.self, gi.misc[2] = gi.misc[3] = 0;
    [e setCullMode:MTLCullModeNone];                 /* the matrix mirrors (model +Y is north), as the lamps' */
    [e setVertexBytes:g_ou length:g_oulen atIndex:1];
    [e setFragmentBytes:g_ou length:g_oulen atIndex:0];
    [e setFragmentSamplerState:g_smp atIndex:0];
    [e setVertexBuffer:gm->vb[ai] offset:0 atIndex:0];
    [e setVertexBytes:&gi length:sizeof gi atIndex:2];
    [e setVertexBytes:&first length:sizeof first atIndex:3];
    for (int trans = 0; trans < 2; trans++) {
        if (trans && !gm->any_trans[ai]) break;
        [e setRenderPipelineState:trans ? g_pp_blend : g_pp_solid];
        [e setDepthStencilState:trans ? g_ds_test : g_ds_write];
        for (uint32_t s = 0; s < a->nsub; s++) {
            const g3c_sub_t *sb = &a->subs[s];
            uint32_t cnt = heads ? gm->hcount[ai][s] : sb->count, at = heads ? gm->hfirst[ai][s] : sb->first;
            if (gm->trans[ai][s] != trans || !cnt) continue;
            id<MTLTexture> t = sb->tex != G3C_NO_TEXTURE ? texture(dev, sb->tex) : nil;
            od_t d = { { sb->rgba[0] / 255.0f * lit.rgb[0], sb->rgba[1] / 255.0f * lit.rgb[1], sb->rgba[2] / 255.0f * lit.rgb[2],
                         sb->rgba[3] / 255.0f },
                       { lit.ambient, t ? 1.0f : 0.0f, trans ? 1.0f : 0.0f, fade } };
            [e setFragmentBytes:&d length:sizeof d atIndex:1];
            [e setFragmentTexture:t ? t : g_white atIndex:0];
            [e drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:cnt indexType:MTLIndexTypeUInt32
                         indexBuffer:heads ? gm->hb[ai] : gm->ib[ai] indexBufferOffset:(NSUInteger)at * 4 instanceCount:1];
        }
    }
    return 1;
}

int gta2_view3d_props_object(id<MTLRenderCommandEncoder> e, const v3d_obj_t *o) {
    if (g_exit || !g_open || g_gpu <= 0 || !g_ou || !o) return 0;
    g3o_pose_t p;
    float m[12], head[3], fade = o->alpha < 1.0f ? (o->alpha > 0.0f ? o->alpha : 0.0f) : 1.0f;
    int rc = G3O_FIT_OK, light, hung = 0;
    float lift = 0;                                  /* a spin's bob: the model off its floor (the shadow stays on it) */
    if (!g3o_object_pose(&g_t, &g_c, o->model, 1.0f, &p)) goto card;   /* a fall: its end (no fraction in game) */
    if (p.hide) { g_o_hidden++; return 1; }
    if (p.decal) { g_o_decal++; return 2; }
    if (p.signal) {
        rc = signal_fit(o, &p, m, head);
        if (rc == G3O_FIT_REACH) {                   /* no pole within reach (bil's six over the road under the railway): the
                                                        heads alone, hung at the card's middle (the owner's "3D pendurado") */
            /* The anchors differ on purpose: a fitted signal's heads are placed by its pole (within a block of pos.z,
             * g3o_signal_fit's R_HEIGHT), a hung one has no pole and takes the place the card was seen at, its middle */
            float at[3] = { o->pos[0], o->pos[1], o->pos[2] + 0.5f * o->size[1] };
            if (g3o_signal_hang(p.model, p.atomic, at, o->heading, m, head) == G3O_FIT_OK) hung = 1;
        }
        if (rc != G3O_FIT_OK && !hung) { g_o_refused[rc]++; goto card; }
        if (hung) {                                  /* the road's lid under it, as a fitted one takes its pole foot's */
            float g;
            light = g_omap && v3d_ground_z(g_omap, o->pos[0], o->pos[1], o->pos[2], &g) == 0
                        ? floor_light(g_omap, o->pos[0], o->pos[1], g) : floor_light(g_omap, o->pos[0], o->pos[1], o->pos[2]);
        } else {
            light = floor_light(g_omap, m[3], m[7], m[11] + m[10] * p.model->bbox_min[2]);
        }
    } else if (p.spin) {                             /* turned and lifted by the screen clock alone (not the sprite's heading), */
        float at[3] = { o->pos[0], o->pos[1], g3o_object_floor(g_omap, o->pos) };   /* scaled to its card ("maior"), */
        float side = g3o_spin_side(&g_spin_sz, o->model, o->size[0], o->size[1]);   /* its kind's largest: steady through */
        g3o_spin(g_spin_t, &p.yaw, &lift);                                         /* GTA2's spin frames */
        at[2] += lift;
        p.scale = g3o_spin_scale(p.model, side, side);
        g3o_object_matrix(&p, at, 0.0f, m);
        light = floor_light(g_omap, o->pos[0], o->pos[1], o->pos[2]);
    } else {                                         /* on a ramp's surface where GTA2 keeps the z under it */
        float at[3] = { o->pos[0], o->pos[1], g3o_object_floor(g_omap, o->pos) };
        g3o_object_matrix(&p, at, o->heading, m);
        light = floor_light(g_omap, o->pos[0], o->pos[1], o->pos[2]);
    }
    if (!object_draw(e, p.model, p.atomic, m, light, fade, g3o_object_lit(&p, AMBIENT, o->shade), hung)) {
        if (hung) g_o_refused[rc]++;                 /* no heads to hang (head_make): the reach refusal stands */
        goto card;
    }
    if (!hung) {                                     /* its blob shadow, queued for draw_sprites' flush (a hung head: none) */
        float c[2], z, h, half[2];
        g3o_object_footprint(p.model, m, 1.0f / SHADOW_CORE, lift, c, &z, &h, half);
        gta2_view3d_shadow_box(c[0], c[1], z, h, half[0], half[1], fade, V3D_SHADOW_TEX_PED);
    }
    g_o_spin += p.spin != 0, g_o_hung += hung;
    if (p.signal && g_nsig < SIGNALS) {
        memcpy(g_sig[g_nsig].pos, o->pos, sizeof g_sig[0].pos), memcpy(g_sig[g_nsig].head, head, sizeof head);
        memcpy(g_sig[g_nsig].m, m, sizeof m), g_sig[g_nsig].md = p.model;
        g_sig[g_nsig++].heading = o->heading;
    }
    g_o_model++;
    return 1;
card:
    g_o_card++;
    if (o->model >= 0 && o->model < KINDS) g_o_cards[o->model]++;
    return 0;
}

/* A unit disc in model x-z (+y its normal) as the props' vertices (g3o_vertex_t): 8 triangles about its middle, drawn
 * unindexed from setVertexBytes. */
#define DISC_SIDES 8
static g3o_vertex_t g_disc[DISC_SIDES * 3];
static void disc_make(void) {
    if (g_disc[1].pos[0] != 0) return;
    for (int k = 0; k < DISC_SIDES; k++) {
        float a0 = 6.28318531f * (float)k / DISC_SIDES, a1 = 6.28318531f * (float)(k + 1) / DISC_SIDES;
        g3o_vertex_t *v = &g_disc[3 * k];
        memset(v, 0, 3 * sizeof *v);
        v[1].pos[0] = cosf(a0), v[1].pos[2] = sinf(a0);
        v[2].pos[0] = cosf(a1), v[2].pos[2] = sinf(a1);
        for (int j = 0; j < 3; j++) memset(v[j].prelight, 255, 4);
    }
}

int gta2_view3d_props_signal_lamp(id<MTLRenderCommandEncoder> e, const v3d_lamp_t *l, float out[3]) {
    for (int i = 0; i < g_nsig; i++) {
        float dh = remainderf(l->heading - g_sig[i].heading, 6.28318531f), dm[12];
        if (hypotf(l->pos[0] - g_sig[i].pos[0], l->pos[1] - g_sig[i].pos[1]) > 0.2f || fabsf(l->pos[2] - g_sig[i].pos[2]) > 0.05f ||
            fabsf(dh) > 0.1f)
            continue;
        int lamp = g3o_signal_lamp_of_frame(l->frame);
        if (lamp >= 0 && l->rgb_ok && g3o_signal_lamp(g_sig[i].md, g_sig[i].m, g_sig[i].heading, lamp, dm)) {
            /* the lit lens: emissive (light.y -1) in the frame's colour, the sprite's fade, no texture */
            ginst_t gi;
            static const uint32_t first = 0;
            float fade = l->alpha < 1.0f ? (l->alpha > 0.0f ? l->alpha : 0.0f) : 1.0f;
            od_t d = { { l->rgb[0] / 255.0f, l->rgb[1] / 255.0f, l->rgb[2] / 255.0f, 1 }, { 0, -1.0f, 0, fade } };
            disc_make();
            memcpy(gi.r, dm, sizeof gi.r);
            gi.misc[0] = gi.misc[1] = gi.misc[2] = gi.misc[3] = 0;
            [e setRenderPipelineState:g_pp_solid];
            [e setDepthStencilState:g_ds_write];
            [e setCullMode:MTLCullModeNone];
            [e setVertexBytes:g_disc length:sizeof g_disc atIndex:0];
            [e setVertexBytes:g_ou length:g_oulen atIndex:1];
            [e setVertexBytes:&gi length:sizeof gi atIndex:2];
            [e setVertexBytes:&first length:sizeof first atIndex:3];
            [e setFragmentBytes:g_ou length:g_oulen atIndex:0];
            [e setFragmentBytes:&d length:sizeof d atIndex:1];
            [e setFragmentTexture:g_white atIndex:0];
            [e setFragmentSamplerState:g_smp atIndex:0];
            [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:DISC_SIDES * 3];
            memcpy(g_o_lamp_rgb[lamp], l->rgb, 3), g_o_lamp_seen[lamp] = 1;
            g_o_lamp_lit++;
            out[0] = dm[3], out[1] = dm[7], out[2] = dm[11];   /* the lens' centre, for the sky's glow */
            return 2;
        }
        float f[2] = { sinf(l->heading), -cosf(l->heading) };
        out[0] = g_sig[i].head[0] + 0.03f * f[0], out[1] = g_sig[i].head[1] + 0.03f * f[1];
        out[2] = g_sig[i].head[2] - 0.03f;           /* the card's bottom: its 4 texels (1/16 block) about the heads' middle */
        g_o_lamp_moved++;
        return 1;
    }
    g_o_lamp_kept++;
    return 0;
}

void gta2_view3d_props_stop(void) {
    g_exit = 1;
    if (g_draw_thread_set && pthread_equal(pthread_self(), g_draw_thread)) {
        cache_close();
        [g_pp_solid release], [g_pp_blend release], [g_ds_write release], [g_ds_test release], [g_smp release], [g_white release];
        g_pp_solid = g_pp_blend = nil, g_ds_write = g_ds_test = nil, g_smp = nil, g_white = nil, g_gpu = 0;
    } else if (g_open) {
        fprintf(stderr, "[3d] props: the process leaves from %s; the models are left to its end\n",
                g_draw_thread_set ? "another thread" : "before any 3D frame");
    }
}
