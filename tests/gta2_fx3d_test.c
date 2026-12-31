/* GTA III fire for GTA2's 3D view: the frame classes and the engine particle
 * pool (src/macos/gta2_fx3d.c). Run under ASan/UBSan by CMake. */
#include "gta2_fx3d.h"
#include "gta2_cars3d.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-4f)

static g3fx_pool_t pool;            /* 512 slots: static, as the game keeps it */

static int classify(int rel, int *phase, int *len)
{
    *phase = *len = -1;
    return g3fx_classify(rel, phase, len);
}

/* Each range's edges and the rels just outside, through a frame less BASE for
 * two BASEs (305 in all three cities, and one that differs). */
static void test_classify_base(void)
{
    static const struct { int rel, kind, phase, len; } t[] = {
        { 0x13, G3FX_NONE, 0, 0 },
        { 0x14, G3FX_EXPLOSION, 0, 17 },  { 0x23, G3FX_EXPLOSION, 15, 17 }, { 0x24, G3FX_EXPLOSION, 16, 17 },
        { 0x29, G3FX_EXPLOSION, 0, 15 },  { 0x37, G3FX_EXPLOSION, 14, 15 },
        { 0x38, G3FX_EXPLOSION, 0, 17 },  { 0x48, G3FX_EXPLOSION, 16, 17 },
        { 0x49, G3FX_JET, 0, 16 },
        { 0x5F, G3FX_NONE, 0, 0 },
        { 0x60, G3FX_SMOKE, 0, 15 },      { 0x61, G3FX_SMOKE, 1, 15 },      { 0x6E, G3FX_SMOKE, 14, 15 },
        { 0x6F, G3FX_NONE, 0, 0 },
        { 0x92, G3FX_NONE, 0, 0 },
        { 0x93, G3FX_FIRE, 0, 16 },       { 0x94, G3FX_FIRE, 1, 16 },       { 0xA2, G3FX_FIRE, 15, 16 },
        { 0xA3, G3FX_SMOKE, 0, 12 },      /* the rocket's trail (test_classify_trail) */
        { 0x00, G3FX_NONE, 0, 0 },        { 0x10, G3FX_NONE, 0, 0 },        { 0x7F, G3FX_SPARK, 0, 4 },
        { 0xC5, G3FX_NONE, 0, 0 },        { 0xC6, G3FX_FLASH, 0, 3 },       { 0xC7, G3FX_FLASH, 1, 3 },
        { 0xC8, G3FX_FLASH, 2, 3 },       { 0xC9, G3FX_NONE, 0, 0 },        { -1, G3FX_NONE, 0, 0 },          { 0x114, G3FX_NONE, 0, 0 },
    };
    static const int bases[] = { 305, 290 };
    size_t b, i;
    int phase, len;
    for (b = 0; b < sizeof bases / sizeof bases[0]; b++) {
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            int frame = bases[b] + t[i].rel;
            int k = classify(frame - bases[b], &phase, &len);
            if (k != t[i].kind || phase != t[i].phase || len != t[i].len) {
                printf("FAIL base %d rel 0x%X: kind %d phase %d len %d, want %d %d %d\n", bases[b], t[i].rel,
                       k, phase, len, t[i].kind, t[i].phase, t[i].len);
                failures++;
            }
        }
    }
    /* phase and len may be NULL */
    CHECK(g3fx_classify(0x94, NULL, NULL) == G3FX_FIRE);
    CHECK(g3fx_classify(0x50, NULL, NULL) == G3FX_JET);
}

/* Each ring rel is RING (one GTA III explosion per sprite), phase 0..3 of 4,
 * and its neighbours are the fireballs' ranges, not the ring. */
static void test_classify_ring(void)
{
    int rel, phase, len;
    for (rel = 0x25; rel <= 0x28; rel++) {
        CHECK(classify(rel, &phase, &len) == G3FX_RING);
        CHECK(phase == rel - 0x25 && len == 4);
    }
    CHECK(classify(0x24, &phase, &len) == G3FX_EXPLOSION);
    CHECK(classify(0x29, &phase, &len) == G3FX_EXPLOSION);
}

/* The flamethrower's jet (0x49..0x58) and the electro gun's pieces (0xAF..0xBE): the exact ranges the shots
 * trace saw (shots-findings 9), the neighbours unchanged. */
static void test_classify_jet_electro(void)
{
    int rel, phase, len;
    CHECK(classify(0x48, &phase, &len) == G3FX_EXPLOSION);
    CHECK(classify(0x49, &phase, &len) == G3FX_JET && phase == 0 && len == 16);
    CHECK(classify(0x58, &phase, &len) == G3FX_JET && phase == 15 && len == 16);
    CHECK(classify(0x59, &phase, &len) == G3FX_NONE && phase == 0 && len == 0);
    CHECK(classify(0xAE, &phase, &len) == G3FX_SMOKE);   /* the rocket's trail's last frame (test_classify_trail) */
    CHECK(classify(0xAF, &phase, &len) == G3FX_ELECTRO && phase == 0 && len == 16);
    CHECK(classify(0xBE, &phase, &len) == G3FX_ELECTRO && phase == 15 && len == 16);
    CHECK(classify(0xBF, &phase, &len) == G3FX_NONE);
    /* the jet's phase and len over its 16 frames */
    for (rel = 0x49; rel <= 0x58; rel++) {
        CHECK(classify(rel, &phase, &len) == G3FX_JET);
        CHECK(phase == rel - 0x49 && len == 16);
    }
    /* what stays GTA2's: the ambient dot, the fire's sparks; the smoke the fire plan's */
    CHECK(classify(0x10, &phase, &len) == G3FX_NONE && classify(0x00, &phase, &len) == G3FX_NONE);
    for (rel = 0x03; rel <= 0x11; rel++) CHECK(classify(rel, &phase, &len) == G3FX_NONE);
    for (rel = 0x61; rel <= 0x6E; rel++) CHECK(classify(rel, &phase, &len) == G3FX_SMOKE && phase == rel - 0x60 && len == 15);
    /* the classes the caller sets, never the classifier's */
    for (rel = -1; rel < 0x200; rel++) CHECK(g3fx_classify(rel, NULL, NULL) != G3FX_BULLET);
    CHECK(G3FX_PED_FLAME == 5 && G3FX_KINDS == 11);
}

static void test_pool_cap(void)
{
    float at[3] = { 1, 2, 3 };
    int i;
    g3fx_init(&pool);
    CHECK(pool.nlive == 0 && pool.replaced == 0);
    for (i = 0; i < 600; i++) {
        at[0] = (float)i;
        g3fx_emit(&pool, i & 1 ? G3FX_FIRE : G3FX_SMOKE, at, 5.0f);
    }
    CHECK(pool.nlive == 512 && pool.replaced == 88);
    g3fx_step(&pool, 5.0f);
    CHECK(pool.nlive == 512);
    /* the oldest went: emits 0..87 are gone, 88..599 are all there */
    {
        static unsigned char seen[600];
        int ok = 1;
        memset(seen, 0, sizeof seen);
        for (i = 0; i < G3FX_POOL; i++)
            if (pool.p[i].kind != G3FX_NONE) seen[(int)pool.p[i].origin[0]] = 1;
        for (i = 0; i < 600; i++) ok &= seen[i] == (i >= 88);
        CHECK(ok);
    }
    /* a kind that is not an engine particle is ignored */
    g3fx_emit(&pool, G3FX_RING, at, 5.0f);
    CHECK(pool.nlive == 512 && pool.replaced == 88);
    /* all die after their life; the pool takes new ones without replacing */
    g3fx_step(&pool, 6.5f);
    CHECK(pool.nlive == 0);
    g3fx_emit(&pool, G3FX_SMOKE, at, 6.5f);
    CHECK(pool.nlive == 1 && pool.replaced == 88);
    g3fx_init(&pool);
    CHECK(pool.nlive == 0 && pool.replaced == 0);
}

static int only_live(void)
{
    int i, n = -1;
    for (i = 0; i < G3FX_POOL; i++)
        if (pool.p[i].kind != G3FX_NONE) { if (n >= 0) return -2; n = i; }
    return n;
}

static void test_pool_step(void)
{
    float at[3] = { 10, 20, 2 };
    int i;
    g3fx_init(&pool);
    g3fx_emit(&pool, G3FX_SMOKE, at, 100.0f);
    i = only_live();
    CHECK(i >= 0);
    if (i < 0) return;
    CHECK(NEAR(pool.p[i].size, G3FX_SMOKE_SIZE0) && NEAR(pool.p[i].alpha, G3FX_SMOKE_ALPHA0));
    g3fx_step(&pool, 100.5f);
    CHECK(pool.nlive == 1 && NEAR(pool.p[i].pos[2], 2.15f) && NEAR(pool.p[i].t, 0.5f));
    CHECK(NEAR(pool.p[i].pos[0], 10.0f) && NEAR(pool.p[i].pos[1], 20.0f));
    CHECK(pool.p[i].size > G3FX_SMOKE_SIZE0 && pool.p[i].size < G3FX_SMOKE_SIZE1);
    CHECK(NEAR(pool.p[i].alpha, G3FX_SMOKE_ALPHA0 * 0.5f));
    g3fx_step(&pool, 101.0f);                       /* 1 s: risen 0.3 blocks */
    CHECK(pool.nlive == 1 && NEAR(pool.p[i].pos[2] - 2.0f, 0.3f) && NEAR(pool.p[i].size, G3FX_SMOKE_SIZE1));
    CHECK(NEAR(pool.p[i].alpha, 0.0f));
    g3fx_step(&pool, 101.01f);                      /* past its life: dead */
    CHECK(pool.nlive == 0 && pool.p[i].kind == G3FX_NONE);
    /* fire rises slower and starts opaque */
    g3fx_emit(&pool, G3FX_FIRE, at, 200.0f);
    i = only_live();
    CHECK(i >= 0);
    if (i < 0) return;
    g3fx_step(&pool, 201.0f);
    CHECK(NEAR(pool.p[i].pos[2] - 2.0f, G3FX_FIRE_RISE) && NEAR(pool.p[i].size, G3FX_FIRE_SIZE1));
    /* time going back (a level reload) kills it rather than drawing it */
    g3fx_step(&pool, 150.0f);
    CHECK(pool.nlive == 0);
}

static void test_emit_rate(void)
{
    CHECK(g3fx_emit_rate(G3C_INTACT, G3FX_SMOKE) == 0 && g3fx_emit_rate(G3C_INTACT, G3FX_FIRE) == 0);
    CHECK(g3fx_emit_rate(G3C_SMOKING, G3FX_SMOKE) == 6 && g3fx_emit_rate(G3C_SMOKING, G3FX_FIRE) == 0);
    CHECK(g3fx_emit_rate(G3C_BURNING, G3FX_FIRE) == 10 && g3fx_emit_rate(G3C_BURNING, G3FX_SMOKE) == 4);
    CHECK(g3fx_emit_rate(G3C_WRECKED, G3FX_FIRE) == 8 && g3fx_emit_rate(G3C_WRECKED, G3FX_SMOKE) == 0);
    CHECK(g3fx_emit_rate(G3C_BURNING, G3FX_RING) == 0 && g3fx_emit_rate(99, G3FX_FIRE) == 0);
}

/* The muzzle flash (0xC6..0xC8, 3 ticks): the range the shots trace saw, the neighbours not flashes. */
static void test_classify_flash(void)
{
    int phase, len;
    CHECK(classify(0xC5, &phase, &len) == G3FX_NONE && phase == 0 && len == 0);
    CHECK(classify(0xC6, &phase, &len) == G3FX_FLASH && phase == 0 && len == 3);
    CHECK(classify(0xC8, &phase, &len) == G3FX_FLASH && phase == 2 && len == 3);
    CHECK(classify(0xC9, &phase, &len) == G3FX_NONE && phase == 0 && len == 0);
}

/* The sparks (0x7F..0x82, 6 ticks: bullet impacts and car scrapes alike): the exact range the shots trace saw
 * (shots-findings 5), the neighbours not sparks. */
static void test_classify_spark(void)
{
    int phase, len;
    CHECK(classify(0x7E, &phase, &len) == G3FX_NONE && phase == 0 && len == 0);
    CHECK(classify(0x7F, &phase, &len) == G3FX_SPARK && phase == 0 && len == 4);
    CHECK(classify(0x82, &phase, &len) == G3FX_SPARK && phase == 3 && len == 4);
    CHECK(classify(0x83, &phase, &len) == G3FX_NONE && phase == 0 && len == 0);
}

/* The rocket's flight trail (0xA3..0xAE, sub_0048DFC0's frames; fx2 research): GTA III's smoke, phase and len over its
 * 12 frames, and its neighbours the fire's last frame and the electro gun's first, unchanged. These two edges were
 * NONE before the trail was drawn: the 2D card was kept for it until then. */
static void test_classify_trail(void)
{
    int rel, phase, len;
    for (rel = 0xA3; rel <= 0xAE; rel++) {
        CHECK(classify(rel, &phase, &len) == G3FX_SMOKE);
        CHECK(phase == rel - 0xA3 && len == 12);
    }
    CHECK(classify(0xA2, &phase, &len) == G3FX_FIRE && phase == 15 && len == 16);
    CHECK(classify(0xAF, &phase, &len) == G3FX_ELECTRO && phase == 0);
    /* not smoke: the car's splash (0x84..0x92, the water spec) and the fire's sparks (0x03..0x11) stay GTA2's */
    for (rel = 0x83; rel <= 0x92; rel++) CHECK(classify(rel, &phase, &len) != G3FX_SMOKE);
    for (rel = 0x03; rel <= 0x11; rel++) CHECK(classify(rel, &phase, &len) == G3FX_NONE);
}

int main(void)
{
    test_classify_base();
    test_classify_spark();
    test_classify_flash();
    test_classify_ring();
    test_classify_jet_electro();
    test_classify_trail();
    test_pool_cap();
    test_pool_step();
    test_emit_rate();
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_fx3d: all tests passed\n");
    return 0;
}
