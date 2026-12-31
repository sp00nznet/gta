/* GTA III cars cache loader, table and per-car maths. argv[1] is a fixture
 * folder written by `python3 -I tools/gta3_xbox_cars.py fixture <dir>`; the
 * damaged copies are made beside it (<dir>.t1, <dir>.t2 ...). argv[2] is the
 * shipped table, argv[3] the GTA III car names it is checked against, argv[4] a v2 fixture
 * (`fixture-v2 <dir>`), argv[5] a v3 fixture (`fixture-v3 <dir>`). Run
 * under ASan and LeakSanitizer by CMake. */
#include "gta2_cars3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)

static const char *fix;

/* copy file name from the fixture to dir; cut >= 0 keeps only that many bytes; patch edits a byte */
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
    buf = malloc((size_t)n);
    if (fread(buf, 1, (size_t)n, in) != (size_t)n) exit(1);
    if (patch_at >= 0) buf[patch_at] = (unsigned char)patch_val;
    fwrite(buf, 1, cut >= 0 && cut < n ? (size_t)cut : (size_t)n, out);
    free(buf); fclose(in); fclose(out);
}

static void make_copy(const char *dir, const char *cut_name, long cut)
{
    const char *files[] = { "index.txt", "textures.bin", "testcar.g3m", "testwheel.g3m" };
    size_t i;
    mkdir(dir, 0777);
    for (i = 0; i < 4; i++)
        copy_file(dir, files[i], cut_name && !strcmp(cut_name, files[i]) ? cut : -1, -1, 0);
}

static void test_open_fixture(void)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    int rc = g3c_open(&c, fix, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL);
    CHECK(g3c_model(&c, "testwheel") != NULL);
    CHECK(g3c_model(&c, "nope") == NULL);
    CHECK(c.ntextures == 1 && c.textures[0].w == 2 && c.textures[0].mips == 2 && c.textures[0].bytes == 20);
    if (m) {
        CHECK(m->nparts == 2);
        CHECK(c.version == 1 && !m->has_engine && !m->has_exhaust && m->parts[1].dam == 0 && m->parts[1].pair == -1);
        CHECK(m->nwheels == 4);
        CHECK(!strcmp(m->wheels[0].name, "wheel_lf_dummy") && NEAR(m->wheels[0].pos[1], 1.5f));
        CHECK(!strcmp(m->parts[0].name, "chassis_hi") && !strcmp(m->parts[1].name, "bonnet_hi_ok"));
        CHECK(m->parts[0].nverts == 4 && m->parts[0].nidx == 6 && m->parts[0].nsub == 2);
        CHECK(m->parts[0].subs[0].paint == 1 && m->parts[0].subs[0].envmap == 1 && m->parts[0].subs[0].tex == 0);
        CHECK(m->parts[0].subs[1].tex == G3C_NO_TEXTURE && m->parts[0].subs[1].paint == 2);
        CHECK(NEAR(m->parts[0].m[11], 0.5f) && NEAR(m->parts[1].m[1], -1.0f));
        CHECK(m->parts[1].verts[0].prelight[0] == 10 && m->parts[1].verts[0].prelight[3] == 255);
        CHECK(NEAR(m->bbox_min[1], -2.0f) && NEAR(m->bbox_max[1], 2.0f));
        CHECK(m->ncolpairs == 2 && m->colpairs[1][1][0] == 255 && m->colpairs[0][0][1] == 255);
        CHECK(!strcmp(m->wheel_name, "testwheel") && NEAR(m->wheel_scale, 0.75f));
    }
    g3c_close(&c);
    g3c_close(&c);
}

static void test_open_fixture_v2(const char *dir)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    int rc = g3c_open(&c, dir, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(c.version == 2);
    CHECK(c.nfx_tex[1] == 1 && c.nfx_tex[0] == 0 && c.nfx_tex[2] == 0 && c.nfx_tex[3] == 0);
    CHECK(c.nfx_tex[1] == 1 && c.fx_tex[1][0] < c.ntextures && !strcmp(c.textures[c.fx_tex[1][0]].name, "testfire"));
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL);
    if (m) {
        CHECK(m->nparts == 3);
        CHECK(!strcmp(m->parts[1].name, "bonnet_hi_ok") && m->parts[1].dam == 0 && m->parts[1].pair == 2);
        CHECK(!strcmp(m->parts[2].name, "bonnet_hi_dam") && m->parts[2].dam == 1 && m->parts[2].pair == 1);
        CHECK(m->parts[0].dam == 0 && m->parts[0].pair == -1);
        CHECK(m->has_engine && NEAR(m->engine[1], 1.5f) && NEAR(m->engine[2], 0.75f));
        CHECK(m->has_exhaust && NEAR(m->exhaust[0], -0.5f) && NEAR(m->exhaust[1], -2.0f) && NEAR(m->exhaust[2], 0.25f));
    }
    g3c_close(&c);
}

/* v3: the seats, the door hinges and the weapon, as `fixture-v3` writes them. */
static void test_open_fixture_v3(const char *dir)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m, *w;
    int rc = g3c_open(&c, dir, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(c.version == 3);
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL && m->role == G3C_ROLE_CAR);
    if (m) {
        CHECK(m->nparts == 3 && m->has_engine && m->has_frontseat && m->has_backseat && !m->has_muzzle);
        CHECK(NEAR(m->frontseat[0], 0.40f) && NEAR(m->frontseat[1], 0.07f) && NEAR(m->frontseat[2], -0.26f));
        CHECK(NEAR(m->backseat[0], 0.40f) && NEAR(m->backseat[1], -0.90f) && NEAR(m->backseat[2], -0.26f));
        CHECK(m->door_mask == ((1u << G3C_DOOR_LF) | (1u << G3C_DOOR_RF)));
        CHECK(NEAR(m->door[G3C_DOOR_LF][0], -1.00f) && NEAR(m->door[G3C_DOOR_LF][1], 1.02f) && NEAR(m->door[G3C_DOOR_LF][2], -0.29f));
        CHECK(NEAR(m->door[G3C_DOOR_RF][0], 1.00f) && NEAR(m->door[G3C_DOOR_RF][1], 1.02f) && NEAR(m->door[G3C_DOOR_RF][2], -0.29f));
        CHECK(!strcmp(m->parts[1].name, "bonnet_hi_ok") && m->parts[1].pair == 2);     /* the parts after the block */
    }
    m = g3c_model(&c, "testwheel");
    CHECK(m != NULL && m->role == G3C_ROLE_WHEEL && !m->has_frontseat && !m->has_backseat && m->door_mask == 0);
    w = g3c_weapon(&c, "testgun");
    CHECK(w != NULL && w->role == G3C_ROLE_WEAPON && w->nparts == 1 && w->parts[0].nverts == 3);
    CHECK(w && w->parts[0].subs[0].tex < c.ntextures && w->nwheels == 0 && !w->has_engine && w->door_mask == 0);
    CHECK(w && w->has_muzzle && NEAR(w->muzzle[0], 0.0f) && NEAR(w->muzzle[1], 0.5f) && NEAR(w->muzzle[2], 0.125f));
    CHECK(g3c_weapon(&c, "testcar") == NULL && g3c_weapon(&c, "testwheel") == NULL && g3c_weapon(&c, "nope") == NULL);
    CHECK(g3c_model(&c, "testgun") == NULL);                       /* a weapon is not a car or a wheel */
    g3c_close(&c);
}

/* v3 points the model lacks, and names it does not know. */
static void test_v3_missing_points(const char *dir)
{
    char d[1024], a[1100], b[1100];
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    unsigned char *buf;
    long n, people = 376;                                          /* where the fixture's people block starts */
    FILE *f;
    snprintf(d, sizeof d, "%s.m1", dir);
    mkdir(d, 0777);
    {
        const char *files[] = { "index.txt", "textures.bin", "testcar.g3m", "testwheel.g3m", "weapon_testgun.g3m" };
        const char *save = fix;
        size_t i;
        fix = dir;
        for (i = 0; i < 5; i++) copy_file(d, files[i], -1, -1, 0);
        fix = save;
    }
    snprintf(a, sizeof a, "%s/testcar.g3m", dir);
    snprintf(b, sizeof b, "%s/testcar.g3m", d);
    f = fopen(a, "rb");
    if (!f) { printf("FAIL cannot read %s\n", a); exit(1); }
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)n);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) exit(1);
    fclose(f);
    f = fopen(b, "wb");
    {
        unsigned two = 2;
        fwrite(buf, 1, (size_t)people, f);                         /* up to the people count */
        fwrite(&two, 4, 1, f);
        fwrite(buf + people + 4, 1, 36, f);                        /* ped_frontseat */
        memcpy(buf + people + 4 + 36, "ped_unknown\0", 12);       /* the second: a name the reader skips */
        fwrite(buf + people + 4 + 36, 1, 36, f);
        fwrite(buf + people + 4 + 4 * 36, 1, (size_t)(n - (people + 4 + 4 * 36)), f);
    }
    fclose(f);
    free(buf);
    CHECK(g3c_open(&c, d, why, sizeof why) == 0);
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL && m->has_frontseat && !m->has_backseat && m->door_mask == 0 && m->nparts == 3);
    g3c_close(&c);
}

/* The v2 fixture has none of v3's flags, and the roles are right. */
static void test_v2_has_no_people(const char *dir)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    uint32_t i;
    CHECK(g3c_open(&c, dir, why, sizeof why) == 0);
    for (i = 0; i < c.nmodels; i++) {
        m = &c.models[i];
        CHECK(!m->has_frontseat && !m->has_backseat && m->door_mask == 0);
        CHECK(m->role == G3C_ROLE_CAR || m->role == G3C_ROLE_WHEEL);
    }
    m = g3c_model(&c, "testcar");
    CHECK(m && m->role == G3C_ROLE_CAR);
    m = g3c_model(&c, "testwheel");
    CHECK(m && m->role == G3C_ROLE_WHEEL);
    CHECK(g3c_weapon(&c, "testcar") == NULL);
    g3c_close(&c);
}

/* The state from the two fields the game holds, every frame: a reused car
 * object (damage back under 0x7D01, stage 0) is intact again. */
static void test_state_from_fields(void)
{
    CHECK(g3c_car_state(0x7D01, 0) == G3C_WRECKED);
    CHECK(g3c_car_state(0x7D01, 3) == G3C_WRECKED);
    CHECK(g3c_car_state(0x7D01, 4) == G3C_WRECKED);
    CHECK(g3c_car_state(20000, 3) == G3C_SMOKING);
    CHECK(g3c_car_state(0, 0) == G3C_INTACT);
    CHECK(g3c_car_state(100, 4) == G3C_BURNING);
    CHECK(g3c_car_state(31999, 5) == G3C_BURNING);
    CHECK(g3c_car_state(15000, 2) == G3C_INTACT);
    CHECK(g3c_car_state(0x7D00, 0) == G3C_INTACT);
    CHECK(g3c_charred(G3C_WRECKED, 0) && g3c_charred(G3C_INTACT, 1) && g3c_charred(G3C_BURNING, 1));
    CHECK(!g3c_charred(G3C_BURNING, 0) && !g3c_charred(G3C_SMOKING, 0) && !g3c_charred(G3C_INTACT, 0));
}

/* A wreck the game places is dented whatever its fields say and never gives off engine fire of its own;
 * a blown-up car gives none until its wreck's fire is lit (car+0xA9 back at 0). */
static void test_retry_latch(void)
{
    int sc = -1, sf = -1;
    /* first pass: nothing latched yet, the seen values are taken */
    CHECK(g3c_retry_latch(0, &sc, &sf, 0, 1) == 0 && sc == 0 && sf == 1);
    /* boxes + effects, the open failed: a persistent failure stays latched, pass after pass */
    for (int i = 0; i < 5; i++) CHECK(g3c_retry_latch(1, &sc, &sf, 0, 1) == 1);
    /* sequence 1: "3D cars" turned on -> tried again */
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 1) == 0);
    /* ...and failing again stays latched while nothing changes */
    for (int i = 0; i < 5; i++) CHECK(g3c_retry_latch(1, &sc, &sf, 1, 1) == 1);
    /* sequence 2: cars turned off (retried, fails again), then on again -> retried */
    CHECK(g3c_retry_latch(1, &sc, &sf, 0, 1) == 0);
    CHECK(g3c_retry_latch(1, &sc, &sf, 0, 1) == 1);
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 1) == 0);
    /* the effects option alone changes: retried */
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 1) == 1);
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 0) == 0);
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 0) == 1);
    CHECK(g3c_retry_latch(1, &sc, &sf, 1, 1) == 0);
    /* both off: cleared, and kept clear */
    CHECK(g3c_retry_latch(1, &sc, &sf, 0, 0) == 0);
    CHECK(g3c_retry_latch(1, &sc, &sf, 0, 0) == 0);
}

static void test_dent_and_emit(void)
{
    static const int all[] = { G3C_INTACT, G3C_SMOKING, G3C_BURNING, G3C_WRECKED };
    for (int i = 0; i < 4; i++) {
        CHECK(g3c_dent_state(all[i], 1) == G3C_WRECKED);
        CHECK(g3c_dent_state(all[i], 0) == all[i]);
        for (int a9 = 0; a9 <= 50; a9 += 49) CHECK(g3c_emit_state(all[i], 1, (uint8_t)a9) == G3C_INTACT);
    }
    CHECK(g3c_emit_state(G3C_WRECKED, 0, 50) == G3C_INTACT);
    CHECK(g3c_emit_state(G3C_WRECKED, 0, 1) == G3C_INTACT);
    CHECK(g3c_emit_state(G3C_WRECKED, 0, 0) == G3C_WRECKED);
    CHECK(g3c_emit_state(G3C_BURNING, 0, 0) == G3C_BURNING);
    CHECK(g3c_emit_state(G3C_BURNING, 0, 7) == G3C_BURNING);   /* the countdown means something only once blown up */
    CHECK(g3c_emit_state(G3C_SMOKING, 0, 0) == G3C_SMOKING);
    CHECK(g3c_emit_state(G3C_INTACT, 0, 0) == G3C_INTACT);
    /* a placed wreck whose damage reads blown up, its countdown at 0: still no engine fire */
    CHECK(g3c_emit_state(g3c_car_state(0x7D01, 0), 1, 0) == G3C_INTACT);
    CHECK(g3c_dent_state(g3c_car_state(0, 0), 1) == G3C_WRECKED);
}

static const int states[] = { G3C_INTACT, G3C_SMOKING, G3C_BURNING, G3C_WRECKED };

/* For every state: a part and the part it names as its pair are never both
 * drawn; of a true pair (mutual, one ok and one dam) exactly one is. */
static void check_never_both(const g3c_model_t *m)
{
    uint32_t i;
    size_t s;
    for (s = 0; s < 4; s++)
        for (i = 0; i < m->nparts; i++) {
            int32_t q = m->parts[i].pair;
            if (q < 0 || (uint32_t)q >= m->nparts) continue;
            if (g3c_part_drawn(m, i, states[s]) && g3c_part_drawn(m, (uint32_t)q, states[s]))
                printf("FAIL %s part %u/%d state %d: both drawn\n", m->name, i, q, states[s]), failures++;
            if (m->parts[q].pair != (int32_t)i || m->parts[q].dam == m->parts[i].dam) continue;
            if (g3c_part_drawn(m, i, states[s]) + g3c_part_drawn(m, (uint32_t)q, states[s]) != 1)
                printf("FAIL %s part %u/%d state %d: not exactly one of the pair\n", m->name, i, q, states[s]), failures++;
        }
}

static void test_part_drawn(const char *v2)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    size_t s;
    /* v1: no pairs, no dam parts: every part drawn in every state */
    if (g3c_open(&c, fix, why, sizeof why)) { CHECK(0); return; }
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL);
    if (m)
        for (s = 0; s < 4; s++)
            CHECK(g3c_part_drawn(m, 0, states[s]) && g3c_part_drawn(m, 1, states[s]) && !g3c_part_drawn(m, 2, states[s]));
    g3c_close(&c);
    /* v2: chassis_hi, bonnet_hi_ok <-> bonnet_hi_dam */
    if (v2) {
        if (g3c_open(&c, v2, why, sizeof why)) { CHECK(0); return; }
        m = g3c_model(&c, "testcar");
        CHECK(m && m->nparts == 3);
        if (m && m->nparts == 3) {
            CHECK(g3c_part_drawn(m, 0, G3C_INTACT) && g3c_part_drawn(m, 1, G3C_INTACT) && !g3c_part_drawn(m, 2, G3C_INTACT));
            for (s = 1; s < 4; s++)     /* the bonnet is dented from smoking on */
                CHECK(g3c_part_drawn(m, 0, states[s]) && !g3c_part_drawn(m, 1, states[s]) && g3c_part_drawn(m, 2, states[s]));
            check_never_both(m);
        }
        g3c_close(&c);
    }
    /* by hand: which parts dent when smoking, an unpaired dam part, a pair that does not point back */
    {
        static const struct { const char *name; uint8_t dam; int32_t pair; } pt[] = {
            { "chassis_hi", 0, -1 },
            { "bonnet_hi_ok", 0, 2 }, { "bonnet_hi_dam", 1, 1 },
            { "bump_front_hi_ok", 0, 4 }, { "bump_front_hi_dam", 1, 3 },
            { "door_lf_hi_ok", 0, 6 }, { "door_lf_hi_dam", 1, 5 },
            { "bump_rear_hi_ok", 0, 8 }, { "bump_rear_hi_dam", 1, 7 },
            { "windscreen_hi_dam", 1, -1 },     /* 9: a dam part with no _ok */
            { "boot_hi_ok", 0, 11 }, { "boot_hi_dam", 1, 12 },  /* 10, 11: 11 points elsewhere */
            { "wing_lf_hi_dam", 1, 11 },        /* 12 */
        };
        static g3c_part_t parts[sizeof pt / sizeof pt[0]];
        static const struct { uint32_t i; int drawn[4]; } want[] = {   /* INTACT SMOKING BURNING WRECKED */
            { 0, { 1, 1, 1, 1 } },
            { 1, { 1, 0, 0, 0 } }, { 2, { 0, 1, 1, 1 } },
            { 3, { 1, 0, 0, 0 } }, { 4, { 0, 1, 1, 1 } },
            { 5, { 1, 1, 0, 0 } }, { 6, { 0, 0, 1, 1 } },
            { 7, { 1, 1, 0, 0 } }, { 8, { 0, 0, 1, 1 } },
            { 9, { 0, 0, 0, 0 } },
            { 10, { 1, 1, 1, 1 } }, { 11, { 0, 0, 0, 0 } }, { 12, { 0, 0, 0, 0 } },
        };
        g3c_model_t hm;
        size_t i;
        memset(&hm, 0, sizeof hm);
        strcpy(hm.name, "byhand");
        for (i = 0; i < sizeof pt / sizeof pt[0]; i++) {
            memset(&parts[i], 0, sizeof parts[i]);
            strcpy(parts[i].name, pt[i].name);
            parts[i].dam = pt[i].dam;
            parts[i].pair = pt[i].pair;
        }
        hm.parts = parts;
        hm.nparts = (uint32_t)(sizeof pt / sizeof pt[0]);
        for (i = 0; i < sizeof want / sizeof want[0]; i++)
            for (s = 0; s < 4; s++)
                if (g3c_part_drawn(&hm, want[i].i, states[s]) != want[i].drawn[s])
                    printf("FAIL part %s state %d: drawn %d, want %d\n", pt[want[i].i].name, states[s],
                           g3c_part_drawn(&hm, want[i].i, states[s]), want[i].drawn[s]), failures++;
        check_never_both(&hm);
        CHECK(!g3c_part_drawn(&hm, hm.nparts, G3C_INTACT) && !g3c_part_drawn(NULL, 0, G3C_INTACT));
    }
}

/* ---- dents by corner ---- */
enum { DP_WING_LF, DP_WING_RF, DP_WING_LR, DP_WING_RR, DP_BUMP_FRONT, DP_BONNET, DP_BUMP_REAR, DP_BOOT, DP_WINDSCREEN,
       DP_DOOR_LF, DP_DOOR_LR, DP_DOOR_RF, DP_DOOR_RR, DP_PREFIXES };

/* A synthetic model: every prefix as an _ok/_dam pair (parts 2k, 2k+1), then an unpaired chassis_hi. */
static g3c_part_t dent_parts[DP_PREFIXES * 2 + 1];
static g3c_model_t dent_model;
static void dent_build(void)
{
    static const char *const names[DP_PREFIXES] = { "wing_lf", "wing_rf", "wing_lr", "wing_rr", "bump_front", "bonnet",
        "bump_rear", "boot", "windscreen", "door_lf", "door_lr", "door_rf", "door_rr" };
    int k;
    memset(dent_parts, 0, sizeof dent_parts);
    for (k = 0; k < DP_PREFIXES; k++) {
        snprintf(dent_parts[2 * k].name, sizeof dent_parts[0].name, "%s_hi_ok", names[k]);
        snprintf(dent_parts[2 * k + 1].name, sizeof dent_parts[0].name, "%s_hi_dam", names[k]);
        dent_parts[2 * k].pair = 2 * k + 1, dent_parts[2 * k + 1].pair = 2 * k, dent_parts[2 * k + 1].dam = 1;
    }
    strcpy(dent_parts[DP_PREFIXES * 2].name, "chassis_hi");
    dent_parts[DP_PREFIXES * 2].pair = -1;
    memset(&dent_model, 0, sizeof dent_model);
    strcpy(dent_model.name, "dents");
    dent_model.parts = dent_parts, dent_model.nparts = DP_PREFIXES * 2 + 1;
}
/* 1 if the _dam side of prefix k is the one drawn. */
static int dented(int k, int state, uint32_t dents)
{
    return g3c_part_drawn_dented(&dent_model, (uint32_t)(2 * k + 1), state, dents);
}
static void dent_check_pair(int k, int state, uint32_t dents)
{
    CHECK(dented(k, state, dents) + g3c_part_drawn_dented(&dent_model, (uint32_t)(2 * k), state, dents) == 1);
}

static void test_dents_each_bit(void)
{
    static const struct { uint32_t bit; int parts[4]; } want[] = {
        { G3C_DENT_RR, { DP_WING_RR, DP_BUMP_REAR, DP_BOOT, -1 } },
        { G3C_DENT_RL, { DP_WING_LR, DP_BUMP_REAR, DP_BOOT, -1 } },
        { G3C_DENT_FL, { DP_WING_LF, DP_BUMP_FRONT, DP_BONNET, -1 } },
        { G3C_DENT_FR, { DP_WING_RF, DP_BUMP_FRONT, DP_BONNET, -1 } },
        { G3C_DENT_SCREEN, { DP_WINDSCREEN, -1, -1, -1 } },
    };
    size_t w;
    int k, j;
    dent_build();
    CHECK(G3C_DENT_RR == 0x01u && G3C_DENT_RL == 0x02u && G3C_DENT_FL == 0x04u && G3C_DENT_FR == 0x08u);
    CHECK(G3C_DENT_SCREEN == 0x10u && G3C_DENT_MASK == 0x1Fu);
    for (w = 0; w < sizeof want / sizeof want[0]; w++)
        for (k = 0; k < DP_PREFIXES; k++) {
            int expect = 0;
            for (j = 0; j < 4; j++) expect |= want[w].parts[j] == k;
            CHECK(dented(k, G3C_INTACT, want[w].bit) == expect);
            dent_check_pair(k, G3C_INTACT, want[w].bit);
        }
}

static void test_dents_doors(void)
{
    dent_build();
    CHECK(!dented(DP_DOOR_LF, G3C_INTACT, G3C_DENT_FL) && !dented(DP_DOOR_LR, G3C_INTACT, G3C_DENT_FL));
    CHECK(!dented(DP_DOOR_LF, G3C_INTACT, G3C_DENT_RL));
    CHECK(dented(DP_DOOR_LF, G3C_INTACT, G3C_DENT_FL | G3C_DENT_RL) && dented(DP_DOOR_LR, G3C_INTACT, G3C_DENT_FL | G3C_DENT_RL));
    CHECK(!dented(DP_DOOR_RF, G3C_INTACT, G3C_DENT_FL | G3C_DENT_RL) && !dented(DP_DOOR_RR, G3C_INTACT, G3C_DENT_FL | G3C_DENT_RL));
    CHECK(!dented(DP_DOOR_RF, G3C_INTACT, G3C_DENT_FR) && !dented(DP_DOOR_RR, G3C_INTACT, G3C_DENT_RR));
    CHECK(dented(DP_DOOR_RF, G3C_INTACT, G3C_DENT_FR | G3C_DENT_RR) && dented(DP_DOOR_RR, G3C_INTACT, G3C_DENT_FR | G3C_DENT_RR));
    CHECK(!dented(DP_DOOR_LF, G3C_INTACT, G3C_DENT_FR | G3C_DENT_RR));
    CHECK(dented(DP_DOOR_LF, G3C_INTACT, G3C_DENT_MASK) && dented(DP_DOOR_RR, G3C_INTACT, G3C_DENT_MASK));
}

static void test_dents_union(void)
{
    int k;
    dent_build();
    CHECK(dented(DP_BONNET, G3C_SMOKING, 0) && dented(DP_BUMP_FRONT, G3C_SMOKING, 0));
    CHECK(!dented(DP_BOOT, G3C_SMOKING, 0) && !dented(DP_BUMP_REAR, G3C_SMOKING, 0) && !dented(DP_WING_LF, G3C_SMOKING, 0));
    CHECK(dented(DP_BONNET, G3C_SMOKING, G3C_DENT_RL) && dented(DP_BUMP_FRONT, G3C_SMOKING, G3C_DENT_RL));
    CHECK(dented(DP_BOOT, G3C_SMOKING, G3C_DENT_RL) && dented(DP_BUMP_REAR, G3C_SMOKING, G3C_DENT_RL) && dented(DP_WING_LR, G3C_SMOKING, G3C_DENT_RL));
    CHECK(!dented(DP_WING_RR, G3C_SMOKING, G3C_DENT_RL) && !dented(DP_WING_LF, G3C_SMOKING, G3C_DENT_RL));
    for (k = 0; k < DP_PREFIXES; k++) CHECK(dented(k, G3C_BURNING, 0) && dented(k, G3C_WRECKED, G3C_DENT_FL));
}

static void test_dents_flip(void)
{
    uint32_t d;
    CHECK(g3c_dents_flip(G3C_DENT_FL) == G3C_DENT_RR);
    CHECK(g3c_dents_flip(G3C_DENT_RR) == G3C_DENT_FL);
    CHECK(g3c_dents_flip(G3C_DENT_FR) == G3C_DENT_RL);
    CHECK(g3c_dents_flip(G3C_DENT_RL) == G3C_DENT_FR);
    CHECK(g3c_dents_flip(G3C_DENT_SCREEN) == G3C_DENT_SCREEN);
    CHECK(g3c_dents_flip(0) == 0);
    for (d = 0; d <= G3C_DENT_MASK; d++) CHECK(g3c_dents_flip(g3c_dents_flip(d)) == d);
}

static void test_dents_follow_mask(void)
{
    uint32_t d = G3C_DENT_FL | G3C_DENT_SCREEN;
    dent_build();
    CHECK(dented(DP_WING_LF, G3C_INTACT, d) && dented(DP_WINDSCREEN, G3C_INTACT, d));
    d = 0;                                          /* the respray clears the mask: the _ok sides are back */
    CHECK(!dented(DP_WING_LF, G3C_INTACT, d) && !dented(DP_WINDSCREEN, G3C_INTACT, d) && !dented(DP_BONNET, G3C_INTACT, d));
}

static void test_dents_zero_same(void)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    uint32_t i;
    size_t s;
    dent_build();
    for (s = 0; s < 4; s++)
        for (i = 0; i < dent_model.nparts; i++)
            CHECK(g3c_part_drawn_dented(&dent_model, i, states[s], 0) == g3c_part_drawn(&dent_model, i, states[s]));
    /* the unpaired part behaves as g3c_part_drawn whatever the dents */
    for (s = 0; s < 4; s++) CHECK(g3c_part_drawn_dented(&dent_model, DP_PREFIXES * 2, states[s], G3C_DENT_MASK) == 1);
    CHECK(!g3c_part_drawn_dented(&dent_model, dent_model.nparts, G3C_INTACT, 0) && !g3c_part_drawn_dented(NULL, 0, G3C_INTACT, 0));
    if (g3c_open(&c, fix, why, sizeof why)) { CHECK(0); return; }   /* a v1 model: no pairs, unchanged */
    m = g3c_model(&c, "testcar");
    CHECK(m != NULL);
    for (i = 0; m && i < m->nparts; i++)
        for (s = 0; s < 4; s++)
            CHECK(g3c_part_drawn_dented(m, i, states[s], G3C_DENT_MASK) == g3c_part_drawn(m, i, states[s]));
    g3c_close(&c);
}

static void test_light_points(void)
{
    g3c_cache_t c;
    char why[256];
    const g3c_model_t *m;
    const g3c_model_t *w;
    if (g3c_open(&c, fix, why, sizeof why)) { CHECK(0); return; }
    m = g3c_model(&c, "testcar");
    w = g3c_model(&c, "testwheel");
    CHECK(m && m->has_headlights && m->has_taillights);
    if (m) {
        CHECK(NEAR(m->headlights[0], 0.75f) && NEAR(m->headlights[1], 2.0f) && NEAR(m->headlights[2], 0.5f));
        CHECK(NEAR(m->taillights[0], 0.75f) && NEAR(m->taillights[1], -2.0f) && NEAR(m->taillights[2], 0.5f));
    }
    CHECK(w && !w->has_headlights && !w->has_taillights && w->nwheels == 0);
    g3c_close(&c);
}

static void test_open_missing_dir(void)
{
    g3c_cache_t c;
    char why[256];
    CHECK(g3c_open(&c, "/nonexistent/g3c-nothing-here", why, sizeof why) == -1);
    CHECK(strstr(why, "no index.txt") != NULL);
    CHECK(c.models == NULL && c.textures == NULL && c.tex_blob == NULL);
}

static void test_open_truncated(void)
{
    char dir[1024], why[256];
    g3c_cache_t c;
    long cuts[] = { 10, 40, 100, 200, 300 };
    size_t i;
    snprintf(dir, sizeof dir, "%s.t1", fix);
    for (i = 0; i < sizeof cuts / sizeof *cuts; i++) {
        make_copy(dir, "testcar.g3m", cuts[i]);
        CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
        CHECK(strstr(why, "testcar.g3m") != NULL);
    }
    /* half of it, as the plan says */
    {
        char p[1100];
        long n;
        FILE *f;
        snprintf(p, sizeof p, "%s/testcar.g3m", fix);
        f = fopen(p, "rb"); fseek(f, 0, SEEK_END); n = ftell(f); fclose(f);
        make_copy(dir, "testcar.g3m", n / 2);
        CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
        CHECK(strstr(why, "testcar.g3m") != NULL);
    }
    make_copy(dir, "textures.bin", 60);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "textures.bin") != NULL);
    make_copy(dir, "testwheel.g3m", 0);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "testwheel.g3m") != NULL);
    /* an extra byte past the data is refused too */
    make_copy(dir, NULL, -1);
    {
        char p[1100];
        FILE *f;
        snprintf(p, sizeof p, "%s/testwheel.g3m", dir);
        f = fopen(p, "ab"); fputc(0, f); fclose(f);
    }
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "testwheel.g3m") != NULL);
    /* and the untouched copy opens */
    make_copy(dir, NULL, -1);
    CHECK(g3c_open(&c, dir, why, sizeof why) == 0);
    g3c_close(&c);
}

static void test_open_bad_version(void)
{
    char dir[1024], p[1100], why[256];
    g3c_cache_t c;
    FILE *f;
    snprintf(dir, sizeof dir, "%s.t2", fix);
    make_copy(dir, NULL, -1);
    snprintf(p, sizeof p, "%s/index.txt", dir);
    f = fopen(p, "w");
    fprintf(f, "g3cars 4 %064d\ncar testcar testcar.g3m\n", 0);
    fclose(f);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "index.txt") != NULL);
    /* a model of version 2 under a v1 index */
    make_copy(dir, NULL, -1);
    copy_file(dir, "testcar.g3m", -1, 4, 2);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "testcar.g3m") != NULL);
    /* a name that is not NUL-terminated: the wheel name field filled */
    make_copy(dir, NULL, -1);
    /* a file named in the index but missing */
    snprintf(p, sizeof p, "%s/index.txt", dir);
    f = fopen(p, "a");
    fprintf(f, "car ghost ghost.g3m\n");
    fclose(f);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "ghost.g3m") != NULL);
}

/* v3: a v3 model under a v2 index, a weapon line in a v2 index, a truncated
 * people block: each -1 naming the file, and an empty cache. */
static void test_open_bad_v3(const char *v3, const char *v2)
{
    char dir[1024], p[1100], why[256];
    g3c_cache_t c;
    FILE *f;
    const char *files[] = { "index.txt", "textures.bin", "testcar.g3m", "testwheel.g3m", "weapon_testgun.g3m" };
    const char *save = fix;
    size_t i;
    snprintf(dir, sizeof dir, "%s.b1", v3);
    mkdir(dir, 0777);
    fix = v3;
    for (i = 0; i < 5; i++) copy_file(dir, files[i], !strcmp(files[i], "testcar.g3m") ? 376 + 4 + 36 + 5 : -1, -1, 0);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);               /* the cut inside the people block */
    CHECK(strstr(why, "testcar.g3m") != NULL && strstr(why, "truncated") != NULL);
    CHECK(c.nmodels == 0 && c.models == NULL && c.textures == NULL && c.version == 0);
    /* a v3 model under a v2 index (the v2 fixture's index, and its fx texture, with the v3 model) */
    fix = v2;
    for (i = 0; i < 4; i++) copy_file(dir, files[i], -1, -1, 0);
    fix = v3;
    copy_file(dir, "testcar.g3m", -1, -1, 0);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "testcar.g3m") != NULL && c.nmodels == 0 && c.models == NULL);
    /* a weapon line in a v2 index */
    fix = v2;
    copy_file(dir, "testcar.g3m", -1, -1, 0);
    snprintf(p, sizeof p, "%s/index.txt", dir);
    f = fopen(p, "a");
    fprintf(f, "weapon testgun weapon_testgun.g3m\n");
    fclose(f);
    CHECK(g3c_open(&c, dir, why, sizeof why) == -1);
    CHECK(strstr(why, "index.txt") != NULL && c.nmodels == 0 && c.models == NULL);
    fix = save;
}

static void test_table_parse(void)
{
    char p[1024], why[256];
    g3c_table_t t;
    const g3c_entry_t *e;
    FILE *f;
    snprintf(p, sizeof p, "%s.table.txt", fix);
    f = fopen(p, "w");
    fputs("12 taxi\n13 none\n14 police scale=1.1 flip\n# x\n\n   # indented comment\n", f);
    fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == 0);
    CHECK(t.n == 3);
    e = g3c_table_get(&t, 12);
    CHECK(e && !strcmp(e->name, "taxi") && !e->none && NEAR(e->scale, 1.0f) && !e->flip);
    e = g3c_table_get(&t, 13);
    CHECK(e && e->none && e->name[0] == 0);
    e = g3c_table_get(&t, 14);
    CHECK(e && !strcmp(e->name, "police") && NEAR(e->scale, 1.1f) && e->flip);
    CHECK(g3c_table_get(&t, 99) == NULL);
    g3c_table_free(&t);
    /* bad lines are refused with their line number */
    f = fopen(p, "w"); fputs("12 taxi\n12 bus\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1 && strstr(why, "line 2"));
    f = fopen(p, "w"); fputs("x taxi\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1 && strstr(why, "line 1"));
    f = fopen(p, "w"); fputs("1 taxi scale=0\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1);
    f = fopen(p, "w"); fputs("1 taxi wobble\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1);
    CHECK(g3c_table_load(&t, "/nonexistent/table.txt", why, sizeof why) == -1);
}

static void test_table_or_at(void)
{
    char p[1024], why[256];
    g3c_table_t t;
    const g3c_entry_t *e;
    FILE *f;
    static const char *bad[] = { "1 taxi or=\n", "1 taxi or=0123456789012345678901234567890123\n", "1 taxi or=none\n",
                                 "1 none or=coach\n", "1 taxi at=middle\n", "1 taxi at=\n", "1 taxi or=bus or=coach\n", "1 taxi at=front at=back\n", "1 taxi at=front at=front\n" };
    snprintf(p, sizeof p, "%s.table.txt", fix);
    f = fopen(p, "w");
    fputs("59 train_s or=coach\n55 linerun_box scale=0.55 at=front or=linerun\n56 taxi at=back flip burnt\n", f);
    fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == 0);
    e = g3c_table_get(&t, 59);
    CHECK(e && !strcmp(e->alt, "coach") && e->at == 0);
    e = g3c_table_get(&t, 55);
    CHECK(e && !strcmp(e->alt, "linerun") && e->at == 1 && NEAR(e->scale, 0.55f));
    e = g3c_table_get(&t, 56);
    CHECK(e && e->alt[0] == 0 && e->at == -1);
    g3c_table_free(&t);
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        f = fopen(p, "w"); fputs(bad[i], f); fclose(f);
        CHECK(g3c_table_load(&t, p, why, sizeof why) == -1 && strstr(why, "line 1"));
    }
}

static void test_entry_fallback(void)
{
    g3c_cache_t c;
    char why[256];
    int used = 7;
    g3c_entry_t e;
    const g3c_model_t *m;
    CHECK(g3c_open(&c, fix, why, sizeof why) == 0);
    memset(&e, 0, sizeof e); e.scale = 1.0f;
    strcpy(e.name, "nope"); strcpy(e.alt, "testcar");
    m = g3c_entry_model(&c, &e, &used);
    CHECK(m && !strcmp(m->name, "testcar") && used == 1);
    strcpy(e.name, "testcar"); strcpy(e.alt, "nope");
    m = g3c_entry_model(&c, &e, &used);
    CHECK(m && !strcmp(m->name, "testcar") && used == 0);
    strcpy(e.name, "nope"); strcpy(e.alt, "nope2");
    CHECK(g3c_entry_model(&c, &e, &used) == NULL);
    memset(&e, 0, sizeof e); e.none = 1;
    CHECK(g3c_entry_model(&c, &e, &used) == NULL);
    CHECK(g3c_entry_model(&c, NULL, &used) == NULL);
    g3c_close(&c);
}

static void test_at_shift(void)
{
    g3c_entry_t e;
    memset(&e, 0, sizeof e); e.scale = 0.55f;
    e.at = 1;  CHECK(NEAR(g3c_at_shift(&e, 2.0f), 0.45f));
    e.at = -1; CHECK(NEAR(g3c_at_shift(&e, 2.0f), -0.45f));
    e.at = 0;  CHECK(NEAR(g3c_at_shift(&e, 2.0f), 0.0f));
    CHECK(NEAR(g3c_at_shift(NULL, 2.0f), 0.0f));
    /* the or= model drawn: scale 1, centred; the primary keeps both */
    e.at = 1;
    CHECK(NEAR(g3c_entry_scale(&e, 1), 1.0f) && NEAR(g3c_entry_at_shift(&e, 2.0f, 1), 0.0f));
    CHECK(NEAR(g3c_entry_scale(&e, 0), 0.55f) && NEAR(g3c_entry_at_shift(&e, 2.0f, 0), 0.45f));
    CHECK(NEAR(g3c_entry_scale(NULL, 0), 1.0f) && NEAR(g3c_entry_at_shift(NULL, 2.0f, 0), 0.0f));
}

static void test_table_burnt(void)
{
    char p[1024], why[256];
    g3c_table_t t;
    const g3c_entry_t *e;
    FILE *f;
    snprintf(p, sizeof p, "%s.table.txt", fix);
    f = fopen(p, "w");
    fputs("72 kuruma burnt\n73 none\n74 police scale=1.2 flip burnt\n75 taxi\n", f);
    fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == 0);
    e = g3c_table_get(&t, 72);
    CHECK(e && !strcmp(e->name, "kuruma") && e->burnt && !e->flip && NEAR(e->scale, 1.0f));
    e = g3c_table_get(&t, 73);
    CHECK(e && e->none && !e->burnt);
    e = g3c_table_get(&t, 74);
    CHECK(e && e->burnt && e->flip && NEAR(e->scale, 1.2f));
    e = g3c_table_get(&t, 75);
    CHECK(e && !e->burnt);
    g3c_table_free(&t);
    f = fopen(p, "w"); fputs("72 kuruma burnt flip scale=1 extra\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1 && strstr(why, "line 1"));
    f = fopen(p, "w"); fputs("72 kuruma burned\n", f); fclose(f);
    CHECK(g3c_table_load(&t, p, why, sizeof why) == -1 && strstr(why, "burned"));
}

static void test_fit_length(void)
{
    g3c_model_t m;
    float o[12];
    memset(&m, 0, sizeof m);
    m.bbox_min[0] = -1; m.bbox_max[0] = 3;
    m.bbox_min[1] = -2; m.bbox_max[1] = 3;     /* length 5 */
    m.bbox_min[2] = 0.5f; m.bbox_max[2] = 2;
    g3c_fit(&m, 1.0f, 1.0f, o);
    CHECK(NEAR(o[5], 0.2f) && NEAR(o[0], 0.2f) && NEAR(o[10], 0.2f));
    CHECK(NEAR(o[5] * m.bbox_max[1] + o[7], 0.5f * o[5] * 5) && NEAR(o[5] * m.bbox_min[1] + o[7], -0.5f * o[5] * 5));
    CHECK(NEAR(o[0] * 1.0f + o[3], 0.0f));                  /* x centre 1 -> 0 */
    CHECK(NEAR(o[10] * m.bbox_min[2] + o[11], 0.0f));       /* bottom at 0 */
    g3c_fit(&m, 2.0f, -1.0f, o);                             /* half a turn: x, y negated */
    CHECK(NEAR(o[5], -0.4f) && NEAR(o[0], -0.4f) && NEAR(o[10], 0.4f));
    CHECK(NEAR(o[5] * 0.5f + o[7], 0.0f));                  /* y centre 0.5 -> 0 */
    m.bbox_max[1] = m.bbox_min[1];                           /* no length */
    g3c_fit(&m, 1.0f, 1.0f, o);
    CHECK(NEAR(o[5], 1.0f));
}

static void test_pick_colour(void)
{
    g3c_model_t m;
    uint8_t in[3] = { 200, 30, 30 }, p[3], s[3];
    memset(&m, 0, sizeof m);
    m.ncolpairs = 2;
    m.colpairs[0][0][0] = 255; m.colpairs[0][1][1] = 9;
    m.colpairs[1][0][2] = 255;
    CHECK(g3c_pick_colour(&m, in, p, s) == 0);
    CHECK(p[0] == 255 && p[1] == 0 && s[1] == 9);
    in[0] = 10; in[1] = 10; in[2] = 240;
    CHECK(g3c_pick_colour(&m, in, p, s) == 1 && p[2] == 255);
    m.ncolpairs = 0;
    in[0] = 100; in[1] = 40; in[2] = 255;
    CHECK(g3c_pick_colour(&m, in, p, s) == -1);
    CHECK(p[0] == 100 && p[1] == 40 && p[2] == 255 && s[0] == 75 && s[1] == 30 && s[2] == 191);
}

static void test_wheels(void)
{
    float spin = 1.0f, steer = 0.0f;
    g3c_wheels(&spin, &steer, 2.0f, 0.0f, 0.5f, 0.5f);
    CHECK(NEAR(spin, 3.0f) && NEAR(steer, 0.0f));
    g3c_wheels(&spin, &steer, 0.0f, 10.0f, 0.5f, 0.5f);
    CHECK(NEAR(steer, 0.6f) && NEAR(spin, 3.0f));
    g3c_wheels(&spin, &steer, 0.0f, -10.0f, 0.5f, 0.5f);
    CHECK(NEAR(steer, -0.6f));
    g3c_wheels(&spin, &steer, 0.0f, 1.0f, 0.5f, 0.5f);
    CHECK(NEAR(steer, 0.35f));
    g3c_wheels(&spin, &steer, 5.0f, 0.0f, 0.0f, 0.5f);       /* no radius: no spin, no NaN */
    CHECK(NEAR(spin, 3.0f));
}

/* The shipped table (config/gta2-gta3-cars.txt) against the GTA III car names
 * (tools/gta3_xbox/carnames.txt, names only): it parses with no error, it has
 * a line for each of GTA2's 83 car models (0..86 but 9, 15, 20 and 43, the
 * models of the CARI chunk of wil, ste and bil), each name is a GTA III car,
 * and the spec's fixed matches hold. */
static void test_real_table(const char *table, const char *names)
{
    static const struct { int key; const char *name; } spec[] = {
        { 56, "taxi" }, { 12, "police" }, { 34, "ambulan" }, { 17, "firetruk" },
        { 11, "bus" }, { 54, "rhino" }, { 27, "mrwhoop" }, { 41, "bobcat" },
    };
    char why[256], ln[128], known[64][32];
    int derived[64] = { 0 }, nderived = 0, nknown = 0, key, models = 0, mapped = 0, nones = 0, distinct = 0, uses[64] = { 0 };
    g3c_table_t t;
    FILE *f = fopen(names, "r");
    CHECK(f != NULL);
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        ln[strcspn(ln, "\r\n")] = 0;
        if (!ln[0] || ln[0] == '#') continue;
        char *sp = strchr(ln, ' ');
        if (sp) {
            CHECK(!strcmp(sp + 1, "derived"));
            *sp = 0;
            if (nknown < 64) derived[nknown] = 1, nderived++;
        }
        CHECK(nknown < 64 && strlen(ln) < sizeof known[0]);
        if (nknown < 64 && strlen(ln) < sizeof known[0]) strcpy(known[nknown++], ln);
    }
    fclose(f);
    CHECK(nknown == 56 && nderived == 4);
    int dused[64] = { 0 };
    why[0] = 0;
    CHECK(g3c_table_load(&t, table, why, sizeof why) == 0);
    if (why[0]) printf("%s\n", why);
    for (key = 0; key <= 86; key++) {
        const g3c_entry_t *e = g3c_table_get(&t, key);
        int i, found = 0;
        if (key == 9 || key == 15 || key == 20 || key == 43) { CHECK(e == NULL); continue; }
        models++;
        CHECK(e != NULL);
        if (!e) continue;
        /* Every car has a model; the ten wrecks (72..81) have a GTA III saloon, always burnt. */
        if (e->none) {
            nones++;
            printf("FAIL car %d: none\n", key), failures++;
            continue;
        }
        if ((key >= 72 && key <= 81) != (e->burnt != 0)) printf("FAIL car %d: burnt only for the wrecks\n", key), failures++;
        mapped++;
        for (i = 0; i < nknown; i++) {
            if (!strcmp(known[i], e->name)) { found = 1; dused[i] = 1; if (key < 72 || key > 81) uses[i]++; }
            if (e->alt[0] && !strcmp(known[i], e->alt)) { if (key < 72 || key > 81) uses[i]++; }
        }
        if (e->alt[0]) {
            int af = 0;
            for (i = 0; i < nknown; i++) if (!strcmp(known[i], e->alt) && !derived[i]) af = 1;
            if (!af) printf("FAIL car %d: or=%s is not a non-derived GTA III car\n", key, e->alt), failures++;
        }
        for (i = 0; i < nknown; i++)
            if (derived[i] && !strcmp(known[i], e->name) && !e->alt[0]) printf("FAIL car %d: derived '%s' has no or=\n", key, e->name), failures++;
        if (!found) printf("FAIL car %d: '%s' is not a GTA III car\n", key, e->name), failures++;
        /* Road cars only: the dodo is a plane, the rcbandit a toy. */
        if (!strcmp(e->name, "dodo") || !strcmp(e->name, "rcbandit"))
            printf("FAIL car %d: '%s' is not a road car\n", key, e->name), failures++;
    }
    CHECK(models == 83 && t.n == 83);
    CHECK(mapped == 83 && nones == 0);
    /* Variety: each GTA III car at most twice for the non-wreck keys (the wrecks 72..81 are exempt) (the stretch, the only limousine, three times), and
     * all 50 road cars but the borgnine (a taxi livery, and both GTA2 taxis have theirs) in use. */
    for (int i = 0; i < nknown; i++) {
        int most = !strcmp(known[i], "stretch") ? 3 : 2;
        if (derived[i]) { if (!dused[i]) printf("FAIL derived '%s' is not used\n", known[i]), failures++; continue; }
        if (uses[i]) distinct++;
        if (uses[i] > most) printf("FAIL '%s' is used %d times (at most %d)\n", known[i], uses[i], most), failures++;
    }
    CHECK(distinct == 49);
    for (size_t i = 0; i < sizeof spec / sizeof spec[0]; i++) {
        const g3c_entry_t *e = g3c_table_get(&t, spec[i].key);
        CHECK(e && !e->none && !strcmp(e->name, spec[i].name));
    }
    static const struct { int key; const char *name, *alt; } tr[] = {
        { 59, "train_s", "coach" }, { 60, "train_s", "barracks" }, { 61, "train_flat", "flatbed" }, { 66, "train_flat", "flatbed" },
        { 63, "linerun_cab", "yankee" }, { 64, "linerun_cab", "yankee" }, { 55, "linerun_box", "linerun" }, { 65, "linerun_box", "linerun" },
    };
    for (size_t i = 0; i < sizeof tr / sizeof *tr; i++) {
        const g3c_entry_t *e = g3c_table_get(&t, tr[i].key);
        CHECK(e && !strcmp(e->name, tr[i].name) && !strcmp(e->alt, tr[i].alt));
        if (tr[i].key == 55 || tr[i].key == 65) CHECK(e && e->at != 0);
    }
    { const g3c_entry_t *e = g3c_table_get(&t, 6); CHECK(e && !strcmp(e->name, "securica") && !e->alt[0]); }
    g3c_table_free(&t);
}

int main(int argc, char **argv)
{
    if (argc < 4) { printf("usage: %s <fixture dir> <table> <GTA III car names>\n", argv[0]); return 2; }
    fix = argv[1];
    test_open_fixture();
    if (argc > 4) test_open_fixture_v2(argv[4]);
    if (argc > 4) test_v2_has_no_people(argv[4]);
    if (argc > 5) { test_open_fixture_v3(argv[5]); test_v3_missing_points(argv[5]); }
    if (argc > 5) test_open_bad_v3(argv[5], argv[4]);
    test_state_from_fields();
    test_dent_and_emit(); test_retry_latch();
    test_part_drawn(argc > 4 ? argv[4] : NULL);
    test_light_points();
    test_dents_each_bit(); test_dents_doors(); test_dents_union();
    test_dents_flip(); test_dents_follow_mask(); test_dents_zero_same();
    test_open_missing_dir();
    test_open_truncated();
    test_open_bad_version();
    test_table_parse();
    test_table_burnt();
    test_table_or_at();
    test_entry_fallback();
    test_at_shift();
    test_fit_length();
    test_pick_colour();
    test_wheels();
    test_real_table(argv[2], argv[3]);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_cars3d: all tests passed\n");
    return 0;
}
