/* GTA III sky for GTA2's 3D view: the sky cache loader, the time cycle mix, the
 * clock, the fog, the game's light, the city's tone, the shadows' strength, the weathers' weights, the rain's cover, the change between weathers, the horizon and the night's lamps. argv[1] is a fixture folder written by
 * `python3 -I tools/gta3_xbox_sky.py fixture <dir>`; damaged copies are made
 * beside it (<dir>.t1 ...). Run under ASan/UBSan by CMake. */
#include "gta2_sky.h"
#include "gta2_props3d.h"                         /* G3O_LAMP_*: the order g3s_signal_corona takes */
#include "gta2_view3d_cam.h"
#include "gta2_view3d_shadow.h"                    /* V3D_SHADOW_STRENGTH, the classic shadows' */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b, e) (fabs((double)(a) - (double)(b)) < (e))

static const char *fix;
static const char *const files[] = { "index.txt", "textures.bin", "timecyc.bin", "lights.bin", "rain.txt" };
#define NFILES 5

static void copy_file(const char *dir, const char *name, long cut, long patch_at, int patch_val)
{
    char a[1024], b[1024];
    FILE *in, *out;
    unsigned char *buf;
    long n;
    snprintf(a, sizeof a, "%s/%s", fix, name);
    snprintf(b, sizeof b, "%s/%s", dir, name);
    in = fopen(a, "rb");
    out = fopen(b, "wb");
    if (!in || !out) { printf("FAIL cannot copy %s\n", name); exit(1); }
    fseek(in, 0, SEEK_END); n = ftell(in); fseek(in, 0, SEEK_SET);
    buf = malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, in) != (size_t)n) exit(1);
    if (patch_at >= 0) buf[patch_at] = (unsigned char)patch_val;
    fwrite(buf, 1, cut >= 0 && cut < n ? (size_t)cut : (size_t)n, out);
    free(buf); fclose(in); fclose(out);
}

/* a copy of the fixture in dir, one file cut or patched; which NULL leaves a whole copy; skip leaves one file out */
static void make_copy(const char *dir, const char *which, long cut, long patch_at, int patch_val, const char *skip)
{
    int i;
    mkdir(dir, 0777);
    for (i = 0; i < NFILES; i++) {
        int me = which && !strcmp(which, files[i]);
        if (skip && !strcmp(skip, files[i])) continue;
        copy_file(dir, files[i], me ? cut : -1, me ? patch_at : -1, patch_val);
    }
}

static int is_empty(const g3s_cache_t *c)
{
    static const g3s_cache_t zero;
    return !memcmp(c, &zero, sizeof zero);
}

static g3s_cache_t cache;

/* ---- the loader ----------------------------------------------------------- */

static void test_open_fixture(void)
{
    g3s_cache_t c;
    char why[256];
    const g3s_light_t *l = NULL;
    int rc = g3s_open(&c, fix, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(strlen(c.sha256) == 64 && c.tex.ntextures == 1 && !strcmp(c.tex.textures[0].name, "corona"));
    CHECK(c.nlights == 2 && c.nmodels == 1 && c.nrain == 5);
    CHECK(g3s_lights(&c, "testlamp", &l) == 2 && l);
    if (l) {
        CHECK(NEAR(l[0].pos[2], 4.0, 1e-6) && l[0].rgba[0] == 255 && l[0].rgba[1] == 200 && l[0].rgba[2] == 100);
        CHECK(!strcmp(l[0].corona, "corona") && !l[0].shadow[0] && NEAR(l[0].corona_far, 100.0, 1e-6));
        CHECK(NEAR(l[0].range, 20.0, 1e-6) && NEAR(l[0].corona_size, 1.0, 1e-6));
        CHECK(l[0].flash == 0 && l[1].flash == 1 && NEAR(l[1].pos[0], 1.0, 1e-6) && l[1].rgba[1] == 0);
    }
    CHECK(g3s_lights(&c, "nolamp", &l) == 0 && l == NULL);
    CHECK(g3s_lights(&c, NULL, &l) == 0);
    CHECK(!strcmp(c.rain[0].name, "RAINDROP") && NEAR(c.rain[0].size, 0.5, 1e-6) && NEAR(c.rain[0].life, 1000, 1e-6)
          && c.rain[0].ntex == 1 && !strcmp(c.rain[0].tex[0], "corona"));
    CHECK(!strcmp(c.rain[4].name, "RAIN_SPLASHUP") && NEAR(c.rain[4].life, 25, 1e-6));
    /* the sunny midnight and midday rows, by the fixture's values */
    CHECK(c.rows[G3S_SUNNY][0].c[G3S_AMB] == 74 && c.rows[G3S_SUNNY][0].c[G3S_DIR + 2] == 105);
    CHECK(c.rows[G3S_SUNNY][12].c[G3S_AMB] == 85 && c.rows[G3S_SUNNY][12].c[G3S_SKY_TOP + 1] == 200);
    CHECK(NEAR(c.rows[G3S_SUNNY][12].c[G3S_SPR_BGHT], 0.3, 1e-6));
    CHECK(c.rows[G3S_SUNNY][12].c[G3S_FAR_CLP] == 2000 && c.rows[G3S_FOGGY][5].c[G3S_FAR_CLP] == 200
          && c.rows[G3S_FOGGY][5].c[G3S_FOG_ST] == -30);
    CHECK(c.rows[G3S_SUNNY][12].c[G3S_BOTTOM_CLOUD + 2] == 180);
    CHECK(c.rows[G3S_SUNNY][12].c[G3S_BLUR] == 32 && c.rows[G3S_SUNNY][12].c[G3S_BLUR + 3] == 80);   /* the motion blur's R, A */
    g3s_close(&c);
    CHECK(is_empty(&c));
    g3s_close(&c);                                      /* twice is safe */
}

static void test_open_missing(void)
{
    g3s_cache_t c;
    char why[256];
    char d[1024];
    int i;
    CHECK(g3s_open(&c, "/nonexistent/sky-cache", why, sizeof why) == -1 && why[0] && is_empty(&c));
    CHECK(g3s_open(&c, NULL, why, sizeof why) == -1 && why[0] && is_empty(&c));
    CHECK(g3s_open(&c, "/nonexistent/sky-cache", NULL, 0) == -1);
    for (i = 0; i < NFILES; i++) {
        snprintf(d, sizeof d, "%s.m%d", fix, i);
        make_copy(d, NULL, -1, -1, 0, files[i]);
        why[0] = 0;
        CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
        if (!why[0] || strncmp(why, files[i], strlen(files[i]))) printf("  %s: why: %s\n", files[i], why);
    }
}

static void test_open_truncated(void)
{
    g3s_cache_t c;
    char why[256];
    char d[1024];
    static const struct { const char *file; long cut; } cuts[] = {
        { "timecyc.bin", 0 }, { "timecyc.bin", 19 }, { "timecyc.bin", 20 }, { "timecyc.bin", 15000 },
        { "lights.bin", 0 }, { "lights.bin", 11 }, { "lights.bin", 12 }, { "lights.bin", 12 + 116 + 50 },
        { "textures.bin", 5 }, { "index.txt", 0 }, { "index.txt", 40 }, { "index.txt", 100 },
        { "rain.txt", 0 }, { "rain.txt", 30 },
    };
    size_t i;
    for (i = 0; i < sizeof cuts / sizeof *cuts; i++) {
        snprintf(d, sizeof d, "%s.t%zu", fix, i);
        make_copy(d, cuts[i].file, cuts[i].cut, -1, 0, NULL);
        why[0] = 0;
        CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
        if (!why[0]) printf("  %s cut at %ld gave no reason\n", cuts[i].file, cuts[i].cut);
    }
    /* a too-small why buffer must not overrun (ASan) */
    snprintf(d, sizeof d, "%s.t0", fix);
    CHECK(g3s_open(&c, d, why, 4) == -1 && strlen(why) == 3);
}

static void test_open_bad_version(void)
{
    g3s_cache_t c;
    char why[256];
    char d[1024];
    snprintf(d, sizeof d, "%s.v1", fix);
    make_copy(d, "timecyc.bin", -1, 4, 2, NULL);        /* version 2 */
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
    snprintf(d, sizeof d, "%s.v2", fix);
    make_copy(d, "lights.bin", -1, 4, 9, NULL);
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
    snprintf(d, sizeof d, "%s.v3", fix);
    make_copy(d, "index.txt", -1, 6, '2', NULL);        /* "g3sky 2 ..." */
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && strstr(why, "g3sky 1") && is_empty(&c));
}

static void test_open_bad_magic(void)
{
    g3s_cache_t c;
    char why[256];
    char d[1024];
    snprintf(d, sizeof d, "%s.g1", fix);
    make_copy(d, "timecyc.bin", -1, 0, 'X', NULL);
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
    snprintf(d, sizeof d, "%s.g2", fix);
    make_copy(d, "lights.bin", -1, 1, 'X', NULL);
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
    snprintf(d, sizeof d, "%s.g3", fix);
    make_copy(d, "index.txt", -1, 0, 'X', NULL);
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && why[0] && is_empty(&c));
    snprintf(d, sizeof d, "%s.g4", fix);
    make_copy(d, NULL, -1, -1, 0, NULL);                  /* a NaN in the first float: not finite */
    {
        char p[1100];
        FILE *f;
        unsigned char nan4[4] = { 0, 0, 0xc0, 0x7f };
        snprintf(p, sizeof p, "%s/timecyc.bin", d);
        f = fopen(p, "r+b");
        if (f) { fseek(f, 20, SEEK_SET); fwrite(nan4, 1, 4, f); fclose(f); }
    }
    CHECK(g3s_open(&c, d, why, sizeof why) == -1 && strstr(why, "finite") && is_empty(&c));
}

/* ---- the mix -------------------------------------------------------------- */

static void test_mix_noon(void)
{
    g3s_row_t r;
    int k;
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(!memcmp(&r, &cache.rows[G3S_SUNNY][12], sizeof r));
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_FOGGY, 0.0f, &r);
    CHECK(!memcmp(&r, &cache.rows[G3S_SUNNY][12], sizeof r));
    for (k = 0; k < G3S_COLS; k++) CHECK(r.c[k] == cache.rows[G3S_SUNNY][12].c[k]);
}

static void test_mix_half_hour(void)
{
    g3s_row_t r;
    int k;
    g3s_mix(&cache, 18.5f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    for (k = 0; k < G3S_COLS; k++)
        CHECK(NEAR(r.c[k], (cache.rows[G3S_SUNNY][18].c[k] + cache.rows[G3S_SUNNY][19].c[k]) / 2, 1e-4));
    CHECK(NEAR(r.c[G3S_AMB], (85 + 74) / 2.0, 1e-4));
}

static void test_mix_wrap(void)
{
    g3s_cache_t c;
    g3s_row_t a, b;
    memset(&c, 0, sizeof c);
    c.rows[G3S_SUNNY][23].c[G3S_FAR_CLP] = 100;
    c.rows[G3S_SUNNY][0].c[G3S_FAR_CLP] = 300;
    g3s_mix(&c, 23.5f, G3S_SUNNY, G3S_SUNNY, 0.0f, &a);
    CHECK(NEAR(a.c[G3S_FAR_CLP], 200, 1e-3));
    g3s_mix(&c, 24.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &a);
    g3s_mix(&c, 0.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &b);
    CHECK(!memcmp(&a, &b, sizeof a) && NEAR(a.c[G3S_FAR_CLP], 300, 1e-3));
    g3s_mix(&c, 48.5f, G3S_SUNNY, G3S_SUNNY, 0.0f, &a);          /* modulo 24 */
    g3s_mix(&c, 0.5f, G3S_SUNNY, G3S_SUNNY, 0.0f, &b);
    CHECK(!memcmp(&a, &b, sizeof a));
    g3s_mix(&c, -0.5f, G3S_SUNNY, G3S_SUNNY, 0.0f, &a);          /* 23.5 */
    CHECK(NEAR(a.c[G3S_FAR_CLP], 200, 1e-3));
}

/* A hour a hair under 0 is 23.9999999 in double and 24.0f in float: row 23 to row 0 by the whole fraction, never
 * rows[w][24] (ASan would say). */
static void test_mix_tiny_negative(void)
{
    g3s_cache_t *c = calloc(1, sizeof *c);
    g3s_row_t a;
    if (!c) { printf("FAIL no memory\n"); failures++; return; }
    c->rows[G3S_SUNNY][23].c[G3S_FAR_CLP] = 100;
    c->rows[G3S_SUNNY][0].c[G3S_FAR_CLP] = 300;
    g3s_mix(c, -1e-7f, G3S_SUNNY, G3S_SUNNY, 0.0f, &a);
    CHECK(NEAR(a.c[G3S_FAR_CLP], 300, 1e-3));
    free(c);
}

static void test_mix_weather(void)
{
    g3s_row_t r;
    g3s_mix(&cache, 0.0f, G3S_SUNNY, G3S_FOGGY, 0.25f, &r);
    CHECK(NEAR(r.c[G3S_FAR_CLP], 2000 * 0.75 + 200 * 0.25, 1e-3));
    CHECK(NEAR(r.c[G3S_FOG_ST], 100 * 0.75 + -30 * 0.25, 1e-3));
}

static void test_hour_level(void)
{
    float h;
    CHECK(g3s_hour_level(&cache, 1.0f) == 12.0f);
    CHECK(g3s_hour_level(&cache, 1.2f) == 12.0f);
    h = g3s_hour_level(&cache, 0.6f);
    CHECK(NEAR(h, 18.0 + 49.0 / 60.0, 1.0 / 60.0));
    if (!NEAR(h, 18.0 + 49.0 / 60.0, 1.0 / 60.0)) printf("  got %f\n", h);
    CHECK(g3s_hour_level(&cache, 0.1f) == 0.0f);
}

/* ---- the city's tone and the shadows' strength ---------------------------- */

/* The fixture's sunny Amb + Dir: midday (340, 340, 340), midnight (174, 174, 151), so T at 0:00 is (0.512, 0.512, 0.444). */
static int tone_at(float hour, float a, int level_source, float e[3])
{
    g3s_row_t r;
    g3s_mix(&cache, hour, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    e[0] = e[1] = e[2] = -1.0f;
    return g3s_tone(&cache, &r, a, level_source, e);
}

static int tone_near(const float e[3], double r, double g, double b, double eps)
{
    int ok = NEAR(e[0], r, eps) && NEAR(e[1], g, eps) && NEAR(e[2], b, eps);
    if (!ok) printf("  E %f %f %f, wanted %f %f %f\n", (double)e[0], (double)e[1], (double)e[2], r, g, b);
    return ok;
}

static void test_tone_noon(void)
{
    float e[3];
    CHECK(tone_at(12.0f, 1.0f, 0, e) == 0);
    CHECK(e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
}

static void test_tone_midnight(void)
{
    float e[3];
    CHECK(tone_at(0.0f, 1.0f, 0, e) == 0);
    CHECK(tone_near(e, 0.512, 0.512, 0.444, 0.005));
}

/* a level GTA2 already darkens to half: only what the hour adds beyond it */
static void test_tone_dark_level(void)
{
    float e[3];
    CHECK(tone_at(0.0f, 0.5f, 0, e) == 1);             /* red and green: T 0.512 over a 0.5 */
    CHECK(tone_near(e, 1.0, 1.0, 0.888, 0.005));
}

static void test_tone_never_brighter(void)
{
    float e[3];
    CHECK(tone_at(12.0f, 0.5f, 0, e) == 1);            /* the hour brighter than the city */
    CHECK(e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
}

/* h1: the game made the light, the hour follows it, nothing more */
static void test_tone_level_source(void)
{
    static const float as[] = { 1.0f, 0.5f, 0.1f, 0.0f };
    static const float hours[] = { 0.0f, 12.0f, 18.5f };
    float e[3];
    for (unsigned i = 0; i < sizeof as / sizeof *as; i++)
        for (unsigned h = 0; h < sizeof hours / sizeof *hours; h++) {
            CHECK(tone_at(hours[h], as[i], 1, e) == 0);
            CHECK(e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
        }
}

/* the default city (scene 0.30) through the game's light: darkened by the night hour once; with the raw 0.30 every
 * T would be over a and nothing would darken */
static void test_tone_city(void)
{
    float e[3];
    CHECK(tone_at(0.0f, g3s_game_light(0.30f), 0, e) == 0);
    CHECK(tone_near(e, 0.512, 0.512, 0.444, 0.005));
    CHECK(tone_at(0.0f, 0.30f, 0, e) == 1);
    CHECK(e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
}

/* the classic sky (no cache, no row): tone 1, as before the GTA III sky (ruling K13); a <= 0 or NaN: 1 */
static void test_tone_classic(void)
{
    g3s_row_t r;
    float e[3] = { -1, -1, -1 };
    CHECK(g3s_tone(NULL, NULL, 1.0f, 0, e) == 0 && e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
    e[0] = e[1] = e[2] = -1;
    CHECK(g3s_tone(&cache, NULL, 0.5f, 0, e) == 0 && e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
    g3s_mix(&cache, 0.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    e[0] = e[1] = e[2] = -1;
    CHECK(g3s_tone(NULL, &r, 0.5f, 0, e) == 0 && e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
    e[0] = e[1] = e[2] = -1;
    CHECK(tone_at(0.0f, 0.0f, 0, e) == 1 && e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);   /* a black city */
    CHECK(tone_at(0.0f, NAN, 0, e) == 0 && e[0] == 1.0f && e[1] == 1.0f && e[2] == 1.0f);
}

/* Shdw / 255 with the GTA III sky; the classic strength, exactly, without it (ruling K13) */
static void test_shadow_strength(void)
{
    g3s_row_t r;
    CHECK(g3s_shadow_strength(NULL, V3D_SHADOW_STRENGTH) == V3D_SHADOW_STRENGTH);
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(g3s_shadow_strength(&r, V3D_SHADOW_STRENGTH) == V3D_SHADOW_STRENGTH);   /* sunny midday's 150 */
    g3s_mix(&cache, 0.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(NEAR(g3s_shadow_strength(&r, V3D_SHADOW_STRENGTH), 200.0 / 255.0, 1e-6));
    r.c[G3S_SHDW] = 300.0f;
    CHECK(g3s_shadow_strength(&r, V3D_SHADOW_STRENGTH) == 1.0f);
    r.c[G3S_SHDW] = -5.0f;
    CHECK(g3s_shadow_strength(&r, V3D_SHADOW_STRENGTH) == 0.0f);
}

/* ---- the game's light, the weights, the horizon --------------------------- */

static void test_game_light(void)
{
    CHECK(g3s_game_light(0.30f) == 1.0f && g3s_game_light(1.0f) == 1.0f);
    CHECK(NEAR(g3s_game_light(0.15f), 0.5, 1e-6));
    CHECK(NEAR(g3s_game_light(0.10f), 0.3333, 1e-4));
    CHECK(g3s_game_light(0.0f) == 0.0f && g3s_game_light(-0.2f) == 0.0f);
    CHECK(g3s_game_light(NAN) == 1.0f);
    CHECK(G3S_DAY_SCENE == 0.30f);
}

/* h1 in a story city: the scene light at the world's end through the game's light */
static void test_hour_city(void)
{
    float h;
    CHECK(g3s_hour_level(&cache, g3s_game_light(0.30f)) == 12.0f);
    h = g3s_hour_level(&cache, g3s_game_light(0.18f));
    CHECK(NEAR(h, 18.0 + 49.0 / 60.0, 1.0 / 60.0));
    if (!NEAR(h, 18.0 + 49.0 / 60.0, 1.0 / 60.0)) printf("  got %f\n", h);
    CHECK(g3s_hour_level(&cache, g3s_game_light(0.10f)) == 0.0f);
}

static void test_weight(void)
{
    CHECK(NEAR(g3s_weight(G3S_SUNNY, G3S_RAINY, 0.25f, G3S_RAINY), 0.25, 1e-6));
    CHECK(NEAR(g3s_weight(G3S_SUNNY, G3S_RAINY, 0.25f, G3S_SUNNY), 0.75, 1e-6));
    CHECK(NEAR(g3s_weight(G3S_RAINY, G3S_RAINY, 0.3f, G3S_RAINY), 1.0, 1e-6));
    CHECK(g3s_weight(G3S_SUNNY, G3S_FOGGY, 0.25f, G3S_CLOUDY) == 0.0f);
}

/* ---- the rain's cover and the change between weathers (Task 8) ---- */

/* A hand-built map, as gta2_props3d_test.c builds one: column (10, 10) all air, (11, 10) a ground block with a lid at
 * level 0, air at 1 and a block with a lid at 2 (its top at 3); (12, 10) the ground block alone; (13, 10) the ground
 * block under a 45-degree slope up (code 41: its high edge north, -y) at level 1; (14, 10) a field block with no lid. */
static uint32_t cv_base[256 * 256], cv_colwords[64];
static uint8_t cv_blocks[12 * 5];

static void cover_map(v3d_dmap_t *m)
{
    uint32_t n = 1;                                     /* colwords[0]: height 0, the all-air column */
    memset(cv_base, 0, sizeof cv_base), memset(cv_colwords, 0, sizeof cv_colwords), memset(cv_blocks, 0, sizeof cv_blocks);
    cv_blocks[12 * 1 + 8] = 5;                          /* block 1: lid tile 5 */
    cv_blocks[12 * 2 + 8] = 7;                          /* block 2: lid tile 7 */
    cv_blocks[12 * 3 + 8] = 9, cv_blocks[12 * 3 + 11] = (41 << 2) | 1;   /* block 3: lid tile 9, slope 41, road */
    cv_blocks[12 * 4 + 11] = 3;                         /* block 4: no lid, field */
    cv_base[10 * 256 + 11] = n;
    cv_colwords[n++] = 3;                               /* height 3, offset 0 */
    cv_colwords[n++] = 1, cv_colwords[n++] = 0, cv_colwords[n++] = 2;
    cv_base[10 * 256 + 12] = n;
    cv_colwords[n++] = 1, cv_colwords[n++] = 1;
    cv_base[10 * 256 + 13] = n;
    cv_colwords[n++] = 2, cv_colwords[n++] = 1, cv_colwords[n++] = 3;
    cv_base[10 * 256 + 14] = n;
    cv_colwords[n++] = 1, cv_colwords[n++] = 4;
    memset(m, 0, sizeof *m);
    m->base = cv_base, m->colwords = cv_colwords, m->ncol = n, m->blocks = cv_blocks, m->nblocks = 5;
}

static void test_covered(void)
{
    v3d_dmap_t m;
    cover_map(&m);
    CHECK(g3s_covered(&m, 10.5f, 10.5f, 1.0f) == 0);   /* an open column */
    CHECK(g3s_covered(&m, 11.5f, 10.5f, 1.0f) == 1);   /* on the ground lid, a lid two levels above */
    CHECK(g3s_covered(&m, 11.5f, 10.5f, 3.5f) == 0);   /* above the top lid */
    CHECK(g3s_covered(&m, 11.5f, 10.5f, 3.0f) == 0);   /* on it */
    CHECK(g3s_covered(&m, 12.5f, 10.5f, 0.999f) == 0); /* a hair under the ground lid it stands on: not a roof */
    CHECK(g3s_covered(&m, 12.5f, 10.5f, -0.5f) == 1);  /* under the map's floor, that lid is over it */
    CHECK(g3s_covered(&m, -3.0f, 10.5f, 1.0f) == 0);   /* off the map */
    CHECK(g3s_covered(&m, 11.5f, 10.5f, NAN) == 0);
    CHECK(g3s_covered(NULL, 11.5f, 10.5f, 1.0f) == 0);
}

static void test_ground_z(void)
{
    v3d_dmap_t m;
    cover_map(&m);
    CHECK(g3s_ground_z(&m, 10.5f, 10.5f, 9.0f) == 0.0f);   /* an open column falls to 0 */
    CHECK(g3s_ground_z(&m, 11.5f, 10.5f, 4.0f) == 3.0f);   /* the lid at level 2, one level down: its top */
    CHECK(g3s_ground_z(&m, 11.5f, 10.5f, 3.0f) == 3.0f);   /* standing on it */
    CHECK(g3s_ground_z(&m, 11.5f, 10.5f, 2.5f) == 1.0f);   /* under it: the ground lid */
    CHECK(g3s_ground_z(&m, 12.5f, 10.5f, 9.0f) == 1.0f);
    CHECK(NEAR(g3s_ground_z(&m, 13.5f, 10.25f, 9.0f), 1.75, 1e-5));   /* the slope's own height, a quarter from its high edge */
    CHECK(NEAR(g3s_ground_z(&m, 13.5f, 10.75f, 9.0f), 1.25, 1e-5));
    CHECK(g3s_ground_z(&m, 14.5f, 10.5f, 9.0f) == 1.0f);   /* a solid block without a lid */
    CHECK(g3s_ground_z(&m, -3.0f, 10.5f, 9.0f) == 0.0f && g3s_ground_z(NULL, 11.5f, 10.5f, 9.0f) == 0.0f);
    CHECK(g3s_ground_z(&m, 11.5f, 10.5f, NAN) == 0.0f);
}

static void test_weather_blend(void)
{
    CHECK(V3D_WEATHER_BLEND_S == 60.0f);
    CHECK(NEAR(g3s_weather_step(0.0f, 30.0f), 0.5, 1e-6));
    CHECK(g3s_weather_step(0.9f, 6.0f) == 1.0f);
    CHECK(NEAR(g3s_weather_step(0.25f, -5.0f), 0.25, 1e-6));
    CHECK(NEAR(g3s_weather_step(0.25f, NAN), 0.25, 1e-6));
}

static void test_weather_change(void)
{
    int from = G3S_SUNNY, to = G3S_RAINY;
    float mix = 0.4f;
    g3s_weather_change(&from, &to, &mix, G3S_FOGGY);
    CHECK(from == G3S_SUNNY && to == G3S_FOGGY && mix == 0.0f);
    from = G3S_SUNNY, to = G3S_RAINY, mix = 0.6f;
    g3s_weather_change(&from, &to, &mix, G3S_FOGGY);
    CHECK(from == G3S_RAINY && to == G3S_FOGGY && mix == 0.0f);
    from = G3S_SUNNY, to = G3S_RAINY, mix = 0.6f;
    g3s_weather_change(&from, &to, &mix, G3S_RAINY);
    CHECK(from == G3S_SUNNY && to == G3S_RAINY && NEAR(mix, 0.6, 1e-6));
    from = G3S_SUNNY, to = G3S_SUNNY, mix = 1.0f;
    g3s_weather_change(&from, &to, &mix, G3S_RAINY);
    CHECK(from == G3S_SUNNY && to == G3S_RAINY && mix == 0.0f);
}

static void test_rain_place(void)
{
    uint32_t a = g3s_rain_seed(7u, 3u, 100), b = g3s_rain_seed(7u, 3u, 100), s;
    float x, r;
    CHECK(a == b);                                       /* fixed: the same seed, index and life */
    CHECK(g3s_rain_seed(7u, 4u, 100) != a && g3s_rain_seed(7u, 3u, 101) != a);
    s = a;
    for (int i = 0; i < 1000; i++) { r = g3s_rain_rand(&s); CHECK(r >= 0.0f && r < 1.0f); if (!(r >= 0.0f && r < 1.0f)) break; }
    s = 1u;                                              /* the LCG's step: 1 x 1664525 + 1013904223 */
    r = g3s_rain_rand(&s);
    CHECK(s == 1015568748u && NEAR(r, (double)(1015568748u >> 8) / 16777216.0, 1e-7));
    /* in the box around the centre, and fixed in the world as the centre moves while it stays inside */
    x = g3s_rain_wrap(0.25f, 100.0f, 6.0f);              /* lattice point 3 + 12 k: 99 */
    CHECK(NEAR(x, 99.0, 1e-4));
    CHECK(NEAR(g3s_rain_wrap(0.25f, 101.5f, 6.0f), 99.0, 1e-4));
    CHECK(NEAR(g3s_rain_wrap(0.25f, 106.0f, 6.0f), 111.0, 1e-4));   /* 99 left the box [100, 112): in at 111 */
    for (int i = 0; i < 50; i++) {
        float c = -30.0f + 2.37f * (float)i, v = g3s_rain_wrap((float)i / 50.0f, c, 6.0f);
        CHECK(v >= c - 6.0f && v < c + 6.0f);
    }
    CHECK(g3s_rain_wrap(0.5f, 10.0f, 0.0f) == 10.0f && g3s_rain_wrap(NAN, 10.0f, 6.0f) == 10.0f);
}

static void mat_mul(const float a[16], const float b[16], float o[16])
{
    int c, r, k;
    for (c = 0; c < 4; c++)
        for (r = 0; r < 4; r++) {
            float s = 0;
            for (k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
}

/* the 3D view's own camera (v3d_cam_matrices) looking north, pitched down by deg, fovy 60, square */
static float horizon_at(float deg)
{
    v3d_cam_t cam;
    float view[16], proj[16], vp[16], fwd[3], r = deg * 3.14159265f / 180.0f;
    memset(&cam, 0, sizeof cam);
    cam.eye[0] = 100, cam.eye[1] = 100, cam.eye[2] = 10;
    fwd[0] = 0, fwd[1] = -cosf(r), fwd[2] = -sinf(r);
    cam.look[0] = cam.eye[0] + 5 * fwd[0], cam.look[1] = cam.eye[1] + 5 * fwd[1], cam.look[2] = cam.eye[2] + 5 * fwd[2];
    v3d_cam_matrices(&cam, 1.0f, 60.0f, view, proj);
    mat_mul(proj, view, vp);
    return v3d_sky_horizon_ndc(vp, cam.eye, fwd);
}

static void test_horizon(void)
{
    float h0 = horizon_at(0.0f), h20 = horizon_at(20.0f);
    {   /* not a camera: a NaN in the eye or the forward gives 1e6 (only SkyBot), never -1e6 (all SkyTop) */
        v3d_cam_t cam;
        float view[16], proj[16], vp[16], fwd[3] = { 0, -1, 0 }, eye[3] = { 100, 100, 10 }, bad[3] = { NAN, NAN, NAN };
        memset(&cam, 0, sizeof cam);
        memcpy(cam.eye, eye, sizeof eye);
        cam.look[0] = 100, cam.look[1] = 95, cam.look[2] = 10;
        v3d_cam_matrices(&cam, 1.0f, 60.0f, view, proj);
        mat_mul(proj, view, vp);
        CHECK(v3d_sky_horizon_ndc(vp, bad, fwd) == 1e6f);
        CHECK(v3d_sky_horizon_ndc(vp, eye, bad) == 1e6f);
        fwd[2] = NAN;
        CHECK(v3d_sky_horizon_ndc(vp, eye, fwd) == 1e6f);
        fwd[0] = 0, fwd[1] = 0, fwd[2] = -1;             /* straight down: above the screen */
        CHECK(v3d_sky_horizon_ndc(vp, eye, fwd) == 1e6f);
        fwd[2] = 1;                                      /* straight up: below it */
        CHECK(v3d_sky_horizon_ndc(vp, eye, fwd) == -1e6f); }
    CHECK(NEAR(h0, 0.0, 1e-4));
    CHECK(NEAR(h20, tan(20.0 * M_PI / 180.0) / tan(30.0 * M_PI / 180.0), 1e-3) && NEAR(h20, 0.630, 1e-3));
    if (!NEAR(h20, 0.630, 1e-3)) printf("  got %f\n", h20);
}

static void test_sky_grad(void)
{
    CHECK(NEAR(v3d_sky_grad(1.0f, 0.630f), 0.370, 1e-5));
    CHECK(NEAR(v3d_sky_grad(0.5f, 0.0f), 0.5, 1e-6));
    CHECK(v3d_sky_grad(-0.2f, 0.0f) == 0.0f);
    CHECK(v3d_sky_grad(1.0f, -0.5f) == 1.0f);
    CHECK(v3d_sky_grad(1.0f, 1.2f) == 0.0f);
    CHECK(V3D_SKY_BAND == 1.0f);
}

/* ---- the clock, the environment, the fog -------------------------------- */

static void test_hour_run(void)
{
    struct tm t;
    CHECK(NEAR(g3s_hour_run(23.0f, 120.0), 1.0, 1e-5));
    CHECK(NEAR(g3s_hour_run(0.0f, 0.0), 0.0, 1e-9));
    CHECK(NEAR(g3s_hour_run(12.0f, 30.0), 12.5, 1e-5));
    CHECK(g3s_hour_run(5.0f, 24.0 * 60 * 60) == 5.0f);
    memset(&t, 0, sizeof t);
    t.tm_hour = 18, t.tm_min = 30, t.tm_sec = 36;
    CHECK(NEAR(g3s_hour_mac(&t), 18.51, 1e-4));
}

static void test_env_parse(void)
{
    float h = -1;
    int w = -1;
    CHECK(g3s_parse_env("19.5,sunny", &h, &w) == 0 && h == 19.5f && w == G3S_SUNNY);
    CHECK(g3s_parse_env("0,rain", &h, &w) == 0 && h == 0.0f && w == G3S_RAINY);
    CHECK(g3s_parse_env("6,cloudy", &h, &w) == 0 && w == G3S_CLOUDY);
    CHECK(g3s_parse_env("24,fog", &h, &w) == 0 && h == 24.0f && w == G3S_FOGGY);
    h = -1, w = -1;
    CHECK(g3s_parse_env("25,sunny", &h, &w) == -1);
    CHECK(g3s_parse_env("12,snow", &h, &w) == -1);
    CHECK(g3s_parse_env("abc", &h, &w) == -1);
    CHECK(g3s_parse_env("", &h, &w) == -1);
    CHECK(g3s_parse_env("-1,sunny", &h, &w) == -1);
    CHECK(g3s_parse_env("12,sunny,", &h, &w) == -1);
    CHECK(g3s_parse_env("12 ,sunny", &h, &w) == -1);
    CHECK(g3s_parse_env("12", &h, &w) == -1);
    CHECK(g3s_parse_env("nan,sunny", &h, &w) == -1);
    CHECK(g3s_parse_env(NULL, &h, &w) == -1);
    CHECK(h == -1 && w == -1);
}

static void test_fog_blocks(void)
{
    g3s_row_t r;
    float f[2];
    memset(&r, 0, sizeof r);
    r.c[G3S_FAR_CLP] = 2000, r.c[G3S_FOG_ST] = -30;
    g3s_fog_blocks(&r, f);
    CHECK(NEAR(f[1], 377.6, 1e-2) && NEAR(f[0], -5.664, 1e-3));
}

static void test_sun_dir(void)
{
    float d[3];
    g3s_sun_dir(6.0f, d);
    CHECK(NEAR(d[2], 0, 1e-5) && NEAR(d[0], -0.8, 1e-5) && NEAR(d[1], -0.6, 1e-5));
    g3s_sun_dir(18.0f, d);
    CHECK(NEAR(d[2], 0, 1e-5));
    g3s_sun_dir(12.0f, d);
    CHECK(NEAR(d[2], 1, 1e-5) && NEAR(d[0], 0, 1e-5) && NEAR(d[1], 0, 1e-5));
    g3s_sun_dir(9.0f, d);
    {
        double hl = sqrt((double)d[0] * d[0] + (double)d[1] * d[1]);
        CHECK(hl > 0.1 && NEAR(d[0] / hl, -0.8, 1e-5) && NEAR(d[1] / hl, -0.6, 1e-5));
        CHECK(NEAR(d[2], sin(3.14159265358979 * 0.5 * sin(3.14159265358979 / 4)), 1e-5));
        CHECK(NEAR(sqrt((double)d[0] * d[0] + (double)d[1] * d[1] + (double)d[2] * d[2]), 1, 1e-5));
    }
    g3s_sun_dir(0.0f, d);
    CHECK(d[2] < 0);                                 /* under the horizon at midnight */
    g3s_sun_dir(30.0f, d);                           /* modulo 24: 6:00 */
    CHECK(NEAR(d[2], 0, 1e-5) && d[0] < 0);
}

static void test_night_sky(void)
{
    static const struct { float h, f, c, moon, stars; } k[] = {
        { 3, 0, 0, 1, 1 }, { 3, 0.25f, 0.5f, 0.5f, 0.5f }, { 1.5f, 0, 0, 0.5f, 1 }, { 22.5f, 0, 0, 0, 0.5f },
        { 5.5f, 0, 0, 0.1667f, 0.5f }, { 12, 0, 0, 0, 0 }, { 6, 0, 0, 0, 0 }, { 0, 0, 0, 0, 1 }, { 23, 0, 0, 0, 1 },
        { 21.99f, 0, 0, 0, 0 }, { 3, 1, 0, 0, 0 }, { 3, 0, 1, 0, 0 } };
    for (unsigned i = 0; i < sizeof k / sizeof *k; i++) {
        float m = -1, s = -1;
        g3s_night_sky(k[i].h, k[i].f, k[i].c, &m, &s);
        if (!NEAR(m, k[i].moon, 1e-3) || !NEAR(s, k[i].stars, 1e-3))
            printf("night_sky %u: hour %g gave %g %g, wanted %g %g\n", i, (double)k[i].h, (double)m, (double)s,
                   (double)k[i].moon, (double)k[i].stars);
        CHECK(NEAR(m, k[i].moon, 1e-3) && NEAR(s, k[i].stars, 1e-3));
    }
}

/* The clouds as GTA III draws them (re3's CClouds::Render): cloud1-3 have no alpha and are black around the cloud, so
 * they are added, never laid over the sky with alpha (that made grey-black boxes in the daytime sky); the fluffy
 * clouds' cloudmasked is the alpha one. */
static void test_sky_blend(void)
{
    static const char *const add[] = { "cloud1", "cloud2", "cloud3", "cloudhilit", "corona", "coronastar", "coronamoon",
                                       "CLOUD1", "Corona" };
    for (unsigned i = 0; i < sizeof add / sizeof *add; i++) {
        if (g3s_sky_blend(add[i]) != G3S_BLEND_ADD) printf("sky_blend: %s is not added\n", add[i]);
        CHECK(g3s_sky_blend(add[i]) == G3S_BLEND_ADD);
    }
    CHECK(g3s_sky_blend("cloudmasked") == G3S_BLEND_ALPHA && g3s_sky_blend("CloudMasked") == G3S_BLEND_ALPHA);
    CHECK(g3s_sky_blend("raindrop1") == G3S_BLEND_NONE && g3s_sky_blend("") == G3S_BLEND_NONE && g3s_sky_blend(NULL) == G3S_BLEND_NONE);
}

/* LowClouds / 255 x (1 - max(foggy, cover)), clamped */
static void test_low_clouds(void)
{
    g3s_row_t r;
    float c[3];
    memset(&r, 0, sizeof r);
    r.c[G3S_LOW_CLOUDS] = 120, r.c[G3S_LOW_CLOUDS + 1] = 100, r.c[G3S_LOW_CLOUDS + 2] = 100;   /* the sunny noon's */
    r.c[G3S_BOTTOM_CLOUD] = r.c[G3S_BOTTOM_CLOUD + 1] = r.c[G3S_BOTTOM_CLOUD + 2] = 10;       /* not read */
    g3s_low_clouds(&r, 0, 0, c);
    CHECK(NEAR(c[0], 120 / 255.0, 1e-5) && NEAR(c[1], 100 / 255.0, 1e-5) && NEAR(c[2], 100 / 255.0, 1e-5));
    g3s_low_clouds(&r, 0.25f, 0.5f, c);              /* the larger of the two */
    CHECK(NEAR(c[0], 60 / 255.0, 1e-5) && NEAR(c[1], 50 / 255.0, 1e-5));
    g3s_low_clouds(&r, 1, 0, c);
    CHECK(c[0] == 0 && c[1] == 0 && c[2] == 0);
    g3s_low_clouds(&r, NAN, NAN, c);
    CHECK(NEAR(c[0], 120 / 255.0, 1e-5));
    r.c[G3S_LOW_CLOUDS] = 300, r.c[G3S_LOW_CLOUDS + 1] = -5;
    g3s_low_clouds(&r, 0, 0, c);
    CHECK(c[0] == 1 && c[1] == 0);
    g3s_low_clouds(NULL, 0, 0, c);
    CHECK(c[0] == 0 && c[1] == 0 && c[2] == 0);
}

/* ---- the night: lamps, coronas and pools (Task 6) ------------------------- */

/* re3's night: whole hours from 19:00 to 6:59, no fade */
static void test_night(void)
{
    CHECK(g3s_night(18.99f) == 0 && g3s_night(7.0f) == 0 && g3s_night(12.0f) == 0);
    CHECK(g3s_night(19.0f) == 1 && g3s_night(23.5f) == 1 && g3s_night(0.0f) == 1 && g3s_night(6.99f) == 1);
}

/* the flash table: seed 0 and index 0 unless given; dry unless given */
static void test_lamp_on(void)
{
    /* steady and night */
    CHECK(g3s_lamp_on(0, 12.0f, 0, 0, 0, 0) == 1);
    CHECK(g3s_lamp_on(1, 12.0f, 0, 0, 0, 0) == 0 && g3s_lamp_on(1, 18.99f, 0, 0, 0, 0) == 0 && g3s_lamp_on(1, 7.0f, 0, 0, 0, 0) == 0);
    CHECK(g3s_lamp_on(1, 19.0f, 0, 0, 0, 0) == 1 && g3s_lamp_on(1, 0.0f, 0, 0, 0, 0) == 1 && g3s_lamp_on(1, 6.99f, 0, 0, 0, 0) == 1);
    /* flash1 */
    CHECK(g3s_lamp_on(4, 12.0f, 0, 0, 0, 0) == 0 && g3s_lamp_on(4, 12.0f, 0, 512, 0, 0) == 1);
    CHECK(g3s_lamp_on(4, 12.0f, 0, 1023, 0, 0) == 1 && g3s_lamp_on(4, 12.0f, 0, 1024, 0, 0) == 0);
    CHECK(g3s_lamp_on(4, 12.0f, 0, 0, 1, 0) == 0 && g3s_lamp_on(4, 12.0f, 0, 384, 1, 0) == 1);
    CHECK(g3s_lamp_on(5, 12.0f, 0, 512, 0, 0) == 0 && g3s_lamp_on(5, 0.0f, 0, 512, 0, 0) == 1);
    /* flash2 and flash3 */
    CHECK(g3s_lamp_on(6, 12.0f, 0, 1024, 0, 0) == 1 && g3s_lamp_on(6, 12.0f, 0, 0, 2, 0) == 0);
    CHECK(g3s_lamp_on(8, 12.0f, 0, 2048, 0, 0) == 1 && g3s_lamp_on(8, 12.0f, 0, 0, 4, 0) == 1);
    /* flicker */
    CHECK(g3s_lamp_on(2, 12.0f, 0, 0, 0, 0) == 0 && g3s_lamp_on(2, 12.0f, 0, 0x20, 0, 0) == 1);
    CHECK(g3s_lamp_on(2, 12.0f, 0, 2048, 0, 0) == 1 && g3s_lamp_on(2, 12.0f, 0, 0, 0, 0x60) == 1);
    CHECK(g3s_lamp_on(3, 12.0f, 0, 0x20, 0, 0) == 0 && g3s_lamp_on(3, 12.0f, 0.6f, 0x20, 0, 0) == 1);
    CHECK(g3s_lamp_on(3, 0.0f, 0, 0x20, 0, 0) == 1);
    /* random flicker */
    CHECK(g3s_lamp_on(10, 12.0f, 0, 0, 0, 17) == 1 && g3s_lamp_on(10, 12.0f, 0, 0, 0, 16) == 0);
    CHECK(g3s_lamp_on(10, 12.0f, 0, 0, 0, 2) == 0 && g3s_lamp_on(10, 12.0f, 0, 0x40, 0, 2) == 1);
    CHECK(g3s_lamp_on(11, 12.0f, 0, 0, 0, 17) == 0 && g3s_lamp_on(11, 0.0f, 0, 0, 0, 17) == 1);
    /* never lit here: the traffic light's (Task 7), the bridge's and the unknown */
    CHECK(g3s_lamp_on(12, 0.0f, 0, 0, 0, 0) == 0 && g3s_lamp_on(13, 0.0f, 0, 0, 0, 0) == 0);
    CHECK(g3s_lamp_on(14, 0.0f, 0, 0, 0, 0) == 0 && g3s_lamp_on(15, 0.0f, 0, 0, 0, 0) == 0);
}

static void test_seed(void)
{
    int seen[256] = { 0 }, n = 0;
    CHECK(g3s_seed(123.5f, 77.25f) == g3s_seed(123.5f, 77.25f));
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            uint8_t s = g3s_seed(100.0f + (float)x, 100.0f + (float)y);
            if (!seen[s]) seen[s] = 1, n++;
        }
    if (n < 48) printf("seed: %d distinct bytes of 64\n", n);
    CHECK(n >= 48);
}

static void test_corona_fade(void)
{
    CHECK(NEAR(g3s_corona_fade(0.0f, 18.88f), 1, 1e-6) && NEAR(g3s_corona_fade(9.44f, 18.88f), 1, 1e-6));
    CHECK(NEAR(g3s_corona_fade(14.16f, 18.88f), 0.5, 1e-5));
    CHECK(g3s_corona_fade(18.88f, 18.88f) == 0.0f && g3s_corona_fade(30.0f, 18.88f) == 0.0f);
    CHECK(g3s_corona_fade(1.0f, 0.0f) == 0.0f);
}

static void test_corona_fog_scale(void)
{
    CHECK(NEAR(g3s_corona_fog_scale(0.0f, 10.0f), 1, 1e-6));
    CHECK(NEAR(g3s_corona_fog_scale(1.0f, 3.776f), 1.5, 1e-5));
    CHECK(NEAR(g3s_corona_fog_scale(1.0f, 100.0f), 2, 1e-6));
    CHECK(NEAR(g3s_corona_fog_scale(0.5f, 7.552f), 1.5, 1e-5));
}

/* intensity / 255 x SprBght, clamped (re3; the cache's sunny 12:00 SprBght is 0.3, its 0:00 1) */
static void test_pool_alpha(void)
{
    g3s_row_t r;
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(NEAR(g3s_pool_alpha(255, &r), 0.3, 1e-6));
    g3s_mix(&cache, 0.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(NEAR(g3s_pool_alpha(255, &r), 1, 1e-6));
    CHECK(NEAR(g3s_pool_alpha(128, &r), 0.50196, 1e-5));
    CHECK(g3s_pool_alpha(0, &r) == 0.0f);
    r.c[G3S_SPR_BGHT] = 2.0f;
    CHECK(g3s_pool_alpha(255, &r) == 1.0f);
    CHECK(g3s_pool_alpha(255, NULL) == 0.0f);
}

/* a model's lights by name in any case: GTA III's names are not case-sensitive (the 2dfx's "Streetlamp1", the props'
 * "streetlamp1") */
static void test_lights_any_case(void)
{
    const g3s_light_t *l = NULL;
    CHECK(g3s_lights(&cache, "TestLamp", &l) == 2 && l);
    CHECK(g3s_lights(&cache, "TESTLAMP", &l) == 2 && l);
}

/* the traffic light's corona (re3 DisplayActualLight): the lamp's colour x SprBght x 0.7, 1.75 x SprSz blocks wide */
static void test_signal_corona(void)
{
    g3s_row_t r;
    float rgb[3] = { 9, 9, 9 }, size = 9;
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(g3s_signal_corona(0, &r, rgb, &size) == 0);
    CHECK(NEAR(rgb[0], 0.21, 1e-5) && NEAR(rgb[1], 0, 1e-5) && NEAR(rgb[2], 0, 1e-5));
    CHECK(NEAR(size, 0.3304, 1e-4));
    g3s_mix(&cache, 0.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(g3s_signal_corona(1, &r, rgb, &size) == 0);
    CHECK(NEAR(rgb[0], 0.7, 1e-5) && NEAR(rgb[1], 0.35137, 1e-5) && NEAR(rgb[2], 0, 1e-5));
    CHECK(g3s_signal_corona(2, &r, rgb, &size) == 0);
    CHECK(NEAR(rgb[0], 0, 1e-5) && NEAR(rgb[1], 0.7, 1e-5) && NEAR(rgb[2], 0, 1e-5));
    rgb[0] = rgb[1] = rgb[2] = 5, size = 6;
    CHECK(g3s_signal_corona(3, &r, rgb, &size) == -1);
    CHECK(g3s_signal_corona(-1, &r, rgb, &size) == -1);
    CHECK(rgb[0] == 5 && rgb[1] == 5 && rgb[2] == 5 && size == 6);
    CHECK(g3s_signal_corona(0, NULL, rgb, &size) == -1);
    CHECK(G3O_LAMP_TOP == 0 && G3O_LAMP_MIDDLE == 1 && G3O_LAMP_BOTTOM == 2);
}

/* the light under the lens: LightOnGround / 8, clamped */
static void test_signal_pool(void)
{
    g3s_row_t r;
    g3s_mix(&cache, 12.0f, G3S_SUNNY, G3S_SUNNY, 0.0f, &r);
    CHECK(NEAR(g3s_signal_pool(&r), 0.125, 1e-6));
    r.c[G3S_LIGHT_ON_GROUND] = 16.0f;
    CHECK(g3s_signal_pool(&r) == 1.0f);
    r.c[G3S_LIGHT_ON_GROUND] = -3.0f;
    CHECK(g3s_signal_pool(&r) == 0.0f);
    CHECK(g3s_signal_pool(NULL) == 0.0f);
    CHECK(NEAR(G3S_SIGNAL_FAR, 9.44, 1e-4) && NEAR(G3S_SIGNAL_POOL_HALF, 1.5104, 1e-4));
}

int main(int argc, char **argv)
{
    char why[256];
    if (argc < 2) { printf("usage: %s <fixture dir>\n", argv[0]); return 2; }
    fix = argv[1];
    test_open_fixture();
    test_open_missing();
    test_open_truncated();
    test_open_bad_version();
    test_open_bad_magic();
    if (g3s_open(&cache, fix, why, sizeof why)) {
        printf("FAIL the fixture does not open: %s\n", why);
        return 1;
    }
    test_mix_noon();
    test_mix_half_hour();
    test_mix_wrap();
    test_mix_tiny_negative();
    test_mix_weather();
    test_hour_level();
    test_hour_city();
    test_tone_noon();
    test_tone_midnight();
    test_tone_dark_level();
    test_tone_never_brighter();
    test_tone_level_source();
    test_tone_city();
    test_tone_classic();
    test_shadow_strength();
    test_pool_alpha();
    test_lights_any_case();
    test_signal_corona();
    test_signal_pool();
    g3s_close(&cache);
    test_game_light();
    test_weight();
    test_covered();
    test_ground_z();
    test_weather_blend();
    test_weather_change();
    test_rain_place();
    test_horizon();
    test_sky_grad();
    test_hour_run();
    test_env_parse();
    test_fog_blocks();
    test_sun_dir();
    test_night_sky();
    test_sky_blend();
    test_low_clouds();
    test_night();
    test_lamp_on();
    test_seed();
    test_corona_fade();
    test_corona_fog_scale();
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_sky: all tests passed\n");
    return 0;
}
