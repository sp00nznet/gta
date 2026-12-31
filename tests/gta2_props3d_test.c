/* GTA III street props for GTA2's 3D view: the props cache loader, the table,
 * the placement on a hand-built map's floating lids, the face skip that hides
 * a replaced lid, and the loose objects' pose. argv[1] is a fixture folder
 * written by `python3 -I tools/gta3_xbox_props.py fixture <dir>`; the damaged
 * copies and the table files are made beside it (<dir>.t1, <dir>.table.txt ...).
 * argv[2] and argv[3] (required: the test fails without them) are the shipped table
 * (config/gta2-gta3-props.txt) and the disc's prop names
 * (tools/gta3_xbox/propnames.txt): test_real_props_table checks the one
 * against the other. Run under ASan/UBSan by CMake. */
#include "gta2_props3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gta2_view3d_peds.h"
#include "gta2_view3d_shadow.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((float)(a) - (float)(b)) < 1e-4f)
#define PI_F 3.14159265358979f

static const char *fix;
static g3o_cache_t cache;
static const float S = V3D_PED_BLOCKS_PER_UNIT;

/* ---- the fixture's copies ------------------------------------------------- */

static const char *const files[] = { "index.txt", "textures.bin", "testlamp.g3o", "testcone.g3o", "testtree.g3o" };
#define NFILES 5

static long file_size(const char *dir, const char *name)
{
    char a[1024];
    struct stat st;
    snprintf(a, sizeof a, "%s/%s", dir, name);
    return stat(a, &st) ? -1 : (long)st.st_size;
}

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
    buf = malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, in) != (size_t)n) exit(1);
    if (patch_at >= 0) buf[patch_at] = (unsigned char)patch_val;
    fwrite(buf, 1, cut >= 0 && cut < n ? (size_t)cut : (size_t)n, out);
    free(buf); fclose(in); fclose(out);
}

static void make_copy(const char *dir, const char *which, long cut, long patch_at, int patch_val)
{
    int i;
    mkdir(dir, 0777);
    for (i = 0; i < NFILES; i++) {
        int me = which && !strcmp(which, files[i]);
        copy_file(dir, files[i], me ? cut : -1, me ? patch_at : -1, patch_val);
    }
}

static void write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f) { printf("FAIL cannot write %s\n", path); exit(1); }
    fputs(text, f);
    fclose(f);
}

static int is_empty(const g3o_cache_t *c)
{
    static const g3o_cache_t zero;
    return !memcmp(c, &zero, sizeof zero);
}

/* ---- the loader ---------------------------------------------------------- */

static void test_open_fixture(void)
{
    g3o_cache_t c;
    char why[256];
    const g3o_model_t *lamp, *cone, *tree;
    int rc = g3o_open(&c, fix, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(strlen(c.sha256) == 64 && c.nmodels == 3 && c.ntextures == 1);
    CHECK(c.textures[0].w == 2 && c.textures[0].mips == 2 && c.textures[0].bytes == 20);
    lamp = g3o_model(&c, "testlamp");
    cone = g3o_model(&c, "testcone");
    tree = g3o_model(&c, "testtree");
    CHECK(lamp && cone && tree);
    CHECK(g3o_model(&c, "testlamp.g3o") == NULL && g3o_model(&c, "nope") == NULL && g3o_model(&c, NULL) == NULL);
    if (lamp) {
        CHECK(NEAR(lamp->bbox_min[0], -0.5f) && NEAR(lamp->bbox_min[2], -3.0f) && NEAR(lamp->bbox_max[0], 2.5f)
              && NEAR(lamp->bbox_max[2], 3.0f));
        CHECK(lamp->nlights == 1);
        CHECK(NEAR(lamp->lights[0].pos[0], 2.0f) && NEAR(lamp->lights[0].pos[1], 0.0f) && NEAR(lamp->lights[0].pos[2], 5.0f));
        CHECK(lamp->lights[0].rgba[0] == 249 && lamp->lights[0].rgba[1] == 145 && lamp->lights[0].rgba[2] == 34
              && lamp->lights[0].rgba[3] == 200);
        CHECK(NEAR(lamp->lights[0].corona_size, 2.5f) && NEAR(lamp->lights[0].range, 18.0f) && lamp->lights[0].flash == 1);
        CHECK(lamp->natomics == 1 && lamp->whole == 0 && lamp->damaged == -1);
        CHECK(lamp->atomics[0].nverts == 4 && lamp->atomics[0].nidx == 6 && lamp->atomics[0].nsub == 1);
        CHECK(lamp->atomics[0].subs[0].tex == 0 && lamp->atomics[0].subs[0].rgba[0] == 255);
        CHECK(NEAR(lamp->atomics[0].verts[1].pos[0], 2.5f) && NEAR(lamp->atomics[0].verts[2].uv[1], 1.0f)
              && lamp->atomics[0].verts[0].prelight[3] == 255 && lamp->atomics[0].idx[5] == 3);
    }
    if (cone) {
        CHECK(cone->natomics == 2 && cone->whole == 0 && cone->damaged == 1 && cone->nlights == 0);
        CHECK(cone->atomics[1].role == 1 && cone->atomics[1].subs[0].tex == G3C_NO_TEXTURE);
        CHECK(cone->atomics[1].subs[0].rgba[0] == 200 && cone->atomics[1].subs[0].rgba[1] == 150);
    }
    if (tree) CHECK(tree->natomics == 1 && NEAR(tree->bbox_max[2], 4.0f));
    g3o_close(&c);
    CHECK(is_empty(&c));
    g3o_close(&c);
}

static void test_open_missing(void)
{
    g3o_cache_t c;
    char why[256], dir[1024];
    int i;
    CHECK(g3o_open(&c, "/nonexistent/gta3-props", why, sizeof why) == -1);
    CHECK(why[0] != 0 && is_empty(&c));
    CHECK(g3o_open(&c, "/nonexistent/gta3-props", NULL, 0) == -1);
    CHECK(g3o_open(&c, NULL, why, sizeof why) == -1 && is_empty(&c));
    for (i = 0; i < NFILES; i++) {                      /* each file missing in turn */
        char path[1100];
        snprintf(dir, sizeof dir, "%s.m%d", fix, i);
        make_copy(dir, NULL, -1, -1, 0);
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        remove(path);
        why[0] = 0;
        CHECK(g3o_open(&c, dir, why, sizeof why) == -1);
        if (!strstr(why, files[i])) printf("FAIL missing %s: why '%s'\n", files[i], why), failures++;
        CHECK(is_empty(&c));
    }
}

static void test_open_truncated(void)
{
    g3o_cache_t c;
    char why[256], dir[1024], idx[1024];
    FILE *f;
    unsigned char text[512];
    size_t ntext;
    int i, k = 0;
    snprintf(idx, sizeof idx, "%s/index.txt", fix);
    f = fopen(idx, "rb");
    ntext = fread(text, 1, sizeof text, f);
    fclose(f);
    for (i = 0; i < NFILES; i++) {                      /* every file cut at every length short of whole */
        long n = file_size(fix, files[i]), cut;
        CHECK(n > 0);
        for (cut = 0; cut < n; cut++) {
            int rc;
            /* index.txt has no end marker: a cut that ends a whole line (or drops the final newline) is a shorter,
             * whole index */
            if (i == 0 && cut > 0 && (text[cut - 1] == '\n' || text[cut] == '\n' || (size_t)cut == ntext - 1)) continue;
            snprintf(dir, sizeof dir, "%s.t%d", fix, k++ % 4);
            make_copy(dir, files[i], cut, -1, 0);
            why[0] = 0;
            rc = g3o_open(&c, dir, why, sizeof why);
            if (rc != -1 || !why[0] || !is_empty(&c)) {
                printf("FAIL %s cut at %ld: rc %d, why '%s'\n", files[i], cut, rc, why);
                failures++;
                if (!rc) g3o_close(&c);
            }
        }
    }
    snprintf(dir, sizeof dir, "%s.t9", fix);            /* a byte past the end of a model */
    make_copy(dir, NULL, -1, -1, 0);
    {
        char path[1100];
        snprintf(path, sizeof path, "%s/testlamp.g3o", dir);
        f = fopen(path, "ab");
        fputc(0, f);
        fclose(f);
    }
    CHECK(g3o_open(&c, dir, why, sizeof why) == -1 && strstr(why, "past the end") && is_empty(&c));
}

static void test_open_bad_version(void)
{
    g3o_cache_t c;
    char why[256], dir[1024];
    size_t i;
    static const struct { const char *file; long at; int val; const char *says; } bad[] = {
        { "index.txt", 8, '2', "index.txt" },           /* g3props 2 */
        { "index.txt", 0, 'p', "index.txt" },           /* a peds cache's index (g3peds) is foreign */
        { "testlamp.g3o", 4, 2, "testlamp.g3o" },
        { "testlamp.g3o", 0, 'X', "testlamp.g3o" },
        { "textures.bin", 4, 2, "textures.bin" },
        { "testlamp.g3o", 68, 5, "role" },              /* the atomic's role is 0 or 1 */
        { "testcone.g3o", 184, 0, "two atomics" },      /* a whole one twice */
        { "testcone.g3o", 36, 3, "atomics" },           /* natomics 3 */
        { "testlamp.g3o", 32, 200, "lights" },          /* too many lights */
    };
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        snprintf(dir, sizeof dir, "%s.v%zu", fix, i);
        make_copy(dir, bad[i].file, -1, bad[i].at, bad[i].val);
        why[0] = 0;
        CHECK(g3o_open(&c, dir, why, sizeof why) == -1);
        if (!strstr(why, bad[i].says)) printf("FAIL bad %zu: why '%s'\n", i, why), failures++;
        CHECK(is_empty(&c));
    }
    {                                                    /* the same name twice; a folder in a file name */
        char path[1100];
        snprintf(dir, sizeof dir, "%s.v20", fix);
        make_copy(dir, NULL, -1, -1, 0);
        snprintf(path, sizeof path, "%s/index.txt", dir);
        write_text(path, "g3props 1 3942404a0a5b1d9ce4db7fb80030ccaa59d5c25a193cb1de076e7e1058ba3e79\n"
                         "prop a testlamp.g3o\nprop a testtree.g3o\n");
        CHECK(g3o_open(&c, dir, why, sizeof why) == -1 && strstr(why, "twice") && is_empty(&c));
        write_text(path, "g3props 1 3942404a0a5b1d9ce4db7fb80030ccaa59d5c25a193cb1de076e7e1058ba3e79\n"
                         "prop a ../testlamp.g3o\n");
        CHECK(g3o_open(&c, dir, why, sizeof why) == -1 && strstr(why, "line 2") && is_empty(&c));
        write_text(path, "g3props 1 3942404a0a5b1d9ce4db7fb80030ccaa59d5c25a193cb1de076e7e1058ba3e79\n"
                         "prop a testlamp.g3o\nprop b testlamp.g3o\n");      /* two names, one file: read once, shared */
        CHECK(g3o_open(&c, dir, why, sizeof why) == 0 && c.nmodels == 2);
        if (c.nmodels == 2) {
            CHECK(c.models[1].shared == 1 && c.models[0].shared == 0 && c.models[1].lights == c.models[0].lights);
        }
        g3o_close(&c);
    }
}

/* ---- the table ------------------------------------------------------------ */

static char table_path[1100];

static const char *const TABLE =
    "# a test table\n"
    "tile wil 203 pair testlamp lamp at 0.82 0.30 pole 0.90 0.00 below 194   # a pair\n"
    "tile wil 737 one testlamp lamp at 0.80 0.30 pole 0.40 0.90\n"
    "tile wil 750 one testlamp lamp at 0.50 0.80 pole 0.50 1.1776 below 757,97 yaw 0\n"   /* testlamp's arm is 0.3776: Q = P */
    "tile wil 760 one testlamp lamp at 0.50 0.50 pole 0.50 1.40\n"    /* the tile's arm 0.9, the model's 0.3776 */
    "tile wil 761 one testlamp lamp at 0.50 0.50 pole 0.50 2.00\n"    /* Q 1.12 from P */
    "tile wil 856 patch testtree,testtree trunk yaw 30\n"
    "tile ste 96 one nonesuch lamp at 0.5 0.5 pole 0.5 0.0\n"
    "object 3 testcone whole\n"
    "object 4 testcone damaged\n"
    "object 53 testcone lying\n"
    "object 155 testcone falling\n"
    "object 170 - hide\n"
    "object 9 missingmodel whole\n";

static g3o_table_t table;

static void load_table(void)
{
    char why[256];
    snprintf(table_path, sizeof table_path, "%s.table.txt", fix);
    write_text(table_path, TABLE);
    if (g3o_table_load(&table, table_path, why, sizeof why)) { printf("FAIL the test table: %s\n", why); exit(1); }
}

static void test_table_parse(void)
{
    const g3o_tile_rule_t *r;
    const g3o_obj_rule_t *o;
    g3o_table_t t;
    char why[256], path[1100];
    size_t i;
    CHECK(table.ntiles == 7 && table.nobjs == 6);
    r = g3o_tile_rule(&table, "wil", 203);
    CHECK(r && r->group == G3O_PAIR && r->role == G3O_LAMP && r->nmodels == 1 && !strcmp(r->models[0], "testlamp"));
    if (r) CHECK(NEAR(r->at[0], 0.82f) && NEAR(r->at[1], 0.30f) && NEAR(r->pole[0], 0.90f) && NEAR(r->pole[1], 0.0f)
                 && r->nbelow == 1 && r->below[0] == 194);
    r = g3o_tile_rule(&table, "wil", 750);
    CHECK(r && NEAR(r->pole[1], 1.1776f) && r->nbelow == 2 && r->below[0] == 757 && r->below[1] == 97);
    r = g3o_tile_rule(&table, "wil", 856);
    CHECK(r && r->group == G3O_PATCH && r->role == G3O_TRUNK && r->nmodels == 2 && NEAR(r->yaw, 30.0f));
    CHECK(g3o_tile_rule(&table, "ste", 203) == NULL && g3o_tile_rule(&table, "bil", 96) == NULL
          && g3o_tile_rule(NULL, "wil", 203) == NULL && g3o_tile_rule(&table, NULL, 203) == NULL);
    o = g3o_obj_rule(&table, 53);
    CHECK(o && o->pose == G3O_OBJ_LYING && !strcmp(o->model, "testcone"));
    CHECK(g3o_obj_rule(&table, 170) && g3o_obj_rule(&table, 170)->pose == G3O_OBJ_HIDE && g3o_obj_rule(&table, 99) == NULL);
    CHECK(o && o->yaw == 0.0f);
    snprintf(path, sizeof path, "%s.objyaw.txt", fix);  /* the optional yaw, and the traffic light's pose */
    write_text(path, "object 22 bench whole yaw 90\nobject 170 trafficlight1 signal\nobject 21 barrier lying yaw -90.5\n");
    CHECK(g3o_table_load(&t, path, why, sizeof why) == 0 && t.nobjs == 3);
    o = g3o_obj_rule(&t, 22);
    CHECK(o && o->pose == G3O_OBJ_WHOLE && NEAR(o->yaw, 90.0f));
    o = g3o_obj_rule(&t, 170);
    CHECK(o && o->pose == G3O_OBJ_SIGNAL && o->yaw == 0.0f && !strcmp(o->model, "trafficlight1"));
    o = g3o_obj_rule(&t, 21);
    CHECK(o && o->pose == G3O_OBJ_LYING && NEAR(o->yaw, -90.5f));
    g3o_table_free(&t);
    /* stage 3's poses: spin (a pickup, a model) and decal (the GTA2 sprite laid flat: no model, '-') */
    write_text(path, "object 200 colt45 spin\nobject 9 - decal\nobject 1 - hide\n");
    CHECK(g3o_table_load(&t, path, why, sizeof why) == 0 && t.nobjs == 3);
    o = g3o_obj_rule(&t, 200);
    CHECK(o && o->pose == G3O_OBJ_SPIN && !strcmp(o->model, "colt45") && o->yaw == 0.0f);
    o = g3o_obj_rule(&t, 9);
    CHECK(o && o->pose == G3O_OBJ_DECAL && o->yaw == 0.0f);
    g3o_table_free(&t);

    CHECK(g3o_table_load(&t, "/nonexistent/props.txt", why, sizeof why) == -1 && why[0] && t.ntiles == 0 && t.tiles == NULL);
    CHECK(g3o_table_load(&t, "/nonexistent/props.txt", NULL, 0) == -1);
    /* a bad line reports its number; nothing is left */
    {
        static const struct { const char *text; const char *says; } bad[] = {
            { "# c\n\ntile wil 203 one testlamp lamp at 0.5 0.5 pole 0.5 0.5\ntile wil 203 one testlamp lamp at 0.5 0.5 pole 0.5 0.5\n", "line 4" },
            { "# c\n\ntile xxx 203 one testlamp lamp at 0.5 0.5 pole 0.5 0.5\n", "line 3" },
            { "tile wil 203 one testlamp lamp at 0.5 0.5\n", "line 1" },                    /* no pole */
            { "tile wil 203 one testlamp lamp at 1.5 0.5 pole 0 0\n", "line 1" },          /* at outside 0..1 */
            { "tile wil 203 one testlamp lamp at 0.5 0.5 pole 2.5 0\n", "line 1" },        /* pole outside -1..2 */
            { "tile wil 203 patch testlamp lamp at 0.5 0.5 pole 0 0\n", "line 1" },        /* a lamp is not a patch */
            { "tile wil 203 one testlamp trunk\n", "line 1" },                             /* a trunk is a patch */
            { "tile wil 1023 patch tree trunk\n", "line 1" },
            { "tile wil 5 patch a,,b trunk\n", "line 1" },
            { "tile wil 5 patch tree trunk yaw\n", "line 1" },
            { "tile wil 5 patch tree trunk speed 3\n", "line 1" },
            { "tile wil 5 patch tree trunk yaw 1 yaw 2\n", "line 1" },
            { "object 3 cone whole\nobject 3 cone lying\n", "line 2" },
            { "object 3 cone sideways\n", "line 1" },
            { "object x cone whole\n", "line 1" },
            { "object 3 cone whole yaw\n", "line 1" },                                  /* yaw without its degrees */
            { "object 3 cone whole spin 90\n", "line 1" },
            { "object 3 cone whole yaw 400\n", "line 1" },
            { "object 170 - hide yaw 90\n", "line 1" },                                 /* hide and signal take no yaw */
            { "object 170 trafficlight1 signal yaw 90\n", "line 1" },
            { "# c\nobject 9 oil decal\n", "line 2" },                                 /* a decal has no model */
            { "object 200 - spin\n", "line 1" },                                       /* a spin needs one */
            { "object 3 - whole\n", "line 1" },                                        /* '-' is no model: decal, hide */
            { "object 170 - signal\n", "line 1" },
            { "object 200 colt45 spin yaw 90\n", "line 1" },                           /* spin and decal take no yaw */
            { "object 9 - decal yaw 90\n", "line 1" },
            { "dance 3\n", "line 1" },
        };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            snprintf(path, sizeof path, "%s.bad%zu.txt", fix, i);
            write_text(path, bad[i].text);
            why[0] = 0;
            CHECK(g3o_table_load(&t, path, why, sizeof why) == -1);
            if (!strstr(why, bad[i].says) || !strstr(why, path)) printf("FAIL bad table %zu: why '%s'\n", i, why), failures++;
            CHECK(t.ntiles == 0 && t.nobjs == 0 && t.tiles == NULL && t.objs == NULL);
        }
    }
    snprintf(path, sizeof path, "%s.empty.txt", fix);   /* an empty table is a table with no rules */
    write_text(path, "# nothing\n");
    CHECK(g3o_table_load(&t, path, why, sizeof why) == 0 && t.ntiles == 0 && t.nobjs == 0);
    g3o_table_free(&t);
    g3o_table_free(&t);
}

/* Task 11: the hung heads' points of a lamp line (heads <u> <v> [<u> <v>]). */
static void test_table_heads(void)
{
    g3o_table_t t;
    char why[256], path[1100];
    const g3o_tile_rule_t *r;
    size_t i;
    snprintf(path, sizeof path, "%s.heads.txt", fix);
    write_text(path, "tile ste 96 one lamp1 lamp at 0.50 0.79 pole 0.50 1.50 below 97 heads 0.30 0.79 0.70 0.79\n"
                     "tile ste 98 one lamp1 lamp heads 0.5 0.5 at 0.59 0.49 pole -0.50 0.50\n"
                     "tile ste 99 pair lamp1 lamp at 0.59 0.49 pole -0.50 0.50 heads 0.25 0.75\n"
                     "tile ste 100 one lamp1 lamp at 0.59 0.49 pole -0.50 0.50\n");
    CHECK(g3o_table_load(&t, path, why, sizeof why) == 0 && t.ntiles == 4);
    r = g3o_tile_rule(&t, "ste", 96);
    CHECK(r && r->nheads == 2 && r->nbelow == 1);
    if (r) CHECK(r->heads[0][0] == 0.30f && r->heads[0][1] == 0.79f && r->heads[1][0] == 0.70f && r->heads[1][1] == 0.79f);
    r = g3o_tile_rule(&t, "ste", 98);
    CHECK(r && r->nheads == 1 && r->heads[0][0] == 0.5f && r->heads[0][1] == 0.5f && NEAR(r->at[0], 0.59f));
    r = g3o_tile_rule(&t, "ste", 99);
    CHECK(r && r->group == G3O_PAIR && r->nheads == 1 && r->heads[0][0] == 0.25f && r->heads[0][1] == 0.75f);
    r = g3o_tile_rule(&t, "ste", 100);
    CHECK(r && r->nheads == 0);
    g3o_table_free(&t);
    {
        static const struct { const char *text; const char *says; } bad[] = {
            { "# c\ntile wil 856 patch tree trunk heads 0.5 0.5\n", "line 2" },                                         /* a trunk */
            { "tile ste 96 one l lamp at 0.5 0.5 pole 0.5 1.5 heads 0.3 0.79 0.7 0.79 0.5 0.5\n", "line 1" },           /* a third point */
            { "\ntile ste 96 one l lamp at 0.5 0.5 pole 0.5 1.5 heads 1.3 0.79\n", "line 2" },                          /* outside 0..1 */
            { "tile ste 96 one l lamp at 0.5 0.5 pole 0.5 1.5 heads 0.3 0.79 heads 0.7 0.79\n", "line 1" },              /* twice */
            { "# c\n# d\ntile ste 96 pair l lamp at 0.5 0.5 pole 0.5 1.5 heads 0.3 0.79 0.7 0.79\n", "line 3" },       /* two on a pair */
            { "tile ste 96 one l lamp at 0.5 0.5 pole 0.5 1.5 heads 0.3\n", "line 1" },                                   /* half a point */
            { "tile ste 96 one l lamp at 0.5 0.5 pole 0.5 1.5 heads 0.3 0.79 0.7\n", "line 1" },
        };
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            snprintf(path, sizeof path, "%s.badheads%zu.txt", fix, i);
            write_text(path, bad[i].text);
            why[0] = 0;
            CHECK(g3o_table_load(&t, path, why, sizeof why) == -1);
            if (!strstr(why, bad[i].says) || !strstr(why, path)) printf("FAIL bad heads table %zu: why '%s'\n", i, why), failures++;
            CHECK(t.ntiles == 0 && t.tiles == NULL);
        }
    }
}

/* ---- a hand-built map ---------------------------------------------------- */

static uint32_t base[256 * 256], colwords[1 << 16];
static uint8_t blocks[12 * 512];
static uint32_t ncw;
static int nb;
static v3d_dmap_t map;

static void map_init(void)
{
    memset(base, 0, sizeof base), memset(colwords, 0, sizeof colwords), memset(blocks, 0, sizeof blocks);
    ncw = 1;                                            /* column 0: height 0, all air */
    nb = 1;                                             /* block 0 is air */
    map.base = base, map.colwords = colwords, map.blocks = blocks, map.nblocks = 512, map.ncol = 1 << 16, map.owned = NULL;
}

/* a block: the four side words, the lid word and the slope/ground byte; its number */
static int blk(unsigned l, unsigned r, unsigned t, unsigned b, unsigned lid, unsigned byte)
{
    uint8_t *p = blocks + 12 * (size_t)nb;
    p[0] = l & 255, p[1] = l >> 8, p[2] = r & 255, p[3] = r >> 8, p[4] = t & 255, p[5] = t >> 8, p[6] = b & 255, p[7] = b >> 8;
    p[8] = lid & 255, p[9] = lid >> 8, p[11] = (uint8_t)byte;
    return nb++;
}

static void column(int x, int y, int height, const int *b)
{
    base[y * 256 + x] = ncw;
    colwords[ncw++] = (uint32_t)height;                  /* offset 0 */
    for (int z = 0; z < height; z++) colwords[ncw++] = (uint32_t)b[z];
}

static int FIELD, ROAD, PAVE, ground_blk;

/* a plate of field at level 0 over x0..x1, y0..y1, its top at height 1 */
static void plate(int x0, int x1, int y0, int y1)
{
    int b[1] = { FIELD };
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) column(x, y, 1, b);
}

static void plate_init(void)
{
    map_init();
    FIELD = blk(0, 0, 0, 0, 100, 3);
    ROAD = blk(0, 0, 0, 0, 101, 1);
    PAVE = blk(0, 0, 0, 0, 102, 2);
    ground_blk = FIELD;
    plate(5, 30, 5, 30);
}

/* a floating lid block over a field: the lamp at level z (the column: field, air, ..., the lid) */
static int float_at(int x, int y, int z, unsigned lid_word)
{
    int b[8] = { ground_blk }, id = blk(0, 0, 0, 0, lid_word, 0);
    b[z] = id;
    column(x, y, z + 1, b);
    return id;
}

static int FIXED_PLACE_CAP = 64;

static void place_tables(g3o_place_t *p, int *n)
{
    CHECK(g3o_place_init(p, (uint32_t)FIXED_PLACE_CAP) == 0);
    *n = g3o_place_map(p, &map, &table, "wil", &cache);
}

static int any_skip(const g3o_place_t *p)
{
    for (size_t i = 0; i < 256 * 256 * 8; i++)
        if (p->skip[i]) return 1;
    return 0;
}

static void apply(const float m[12], const float v[3], float o[3])
{
    for (int r = 0; r < 3; r++) o[r] = m[4 * r] * v[0] + m[4 * r + 1] * v[1] + m[4 * r + 2] * v[2] + m[4 * r + 3];
}

/* where the tile's point (u, v) lies on the lid of block (x, y, z), read off the lid's own face: the corners
 * with the texel coordinates (0,0), (1,0) and (0,1) give the affine map, independent of the placement's maths. */
static int tile_point_world(int x, int y, int z, float u, float v, float out[2])
{
    static v3d_face_t f[4096];
    size_t n = v3d_chunk_faces(&map, x >> 4, y >> 4, f, 4096), i;
    for (i = 0; i < n; i++) {
        const v3d_face_t *q = &f[i];
        int c00 = -1, c10 = -1, c01 = -1, k;
        if (q->kind != V3D_LID || !NEAR(q->p[0][0], (float)x) || !NEAR(q->p[0][1], (float)y) || !NEAR(q->p[0][2], (float)z + 1)) continue;
        for (k = 0; k < 4; k++) {
            if (q->uv[k][0] == 0 && q->uv[k][1] == 0) c00 = k;
            if (q->uv[k][0] == 1 && q->uv[k][1] == 0) c10 = k;
            if (q->uv[k][0] == 0 && q->uv[k][1] == 1) c01 = k;
        }
        if (c00 < 0 || c10 < 0 || c01 < 0) continue;
        for (k = 0; k < 2; k++)
            out[k] = q->p[c00][k] + u * (q->p[c10][k] - q->p[c00][k]) + v * (q->p[c01][k] - q->p[c00][k]);
        return 1;
    }
    return 0;
}

/* ---- the face skip -------------------------------------------------------- */

static int skip_one(void *ctx, int x, int y, int z, int kind)
{
    const int *w = ctx;
    return x == w[0] && y == w[1] && z == w[2] && kind == w[3];
}

static void test_faces_skip_null_same(void)
{
    static v3d_face_t a[8192], b[8192];
    size_t na, nb2;
    plate_init();
    float_at(10, 10, 1, 737);
    float_at(11, 10, 2, 750 | 1u << 13 | 2u << 14);
    na = v3d_chunk_faces(&map, 0, 0, a, 8192);
    nb2 = v3d_chunk_faces_skip(&map, 0, 0, NULL, NULL, b, 8192);
    CHECK(na > 0 && na == nb2 && !memcmp(a, b, na * sizeof a[0]));
    CHECK(v3d_chunk_faces_skip(&map, 0, 0, NULL, NULL, NULL, 0) == na);          /* a call with cap 0 sizes the buffer */
    CHECK(v3d_chunk_faces_skip(&map, 0, 0, skip_one, (int[]){ 10, 10, 1, V3D_LID }, NULL, 0) == na - 1);
}

static void test_faces_skip_lid(void)
{
    static v3d_face_t a[8192], b[8192];
    size_t na, nb2, i, j, lids = 0;
    int w[4] = { 10, 10, 1, V3D_LID };
    plate_init();
    float_at(10, 10, 1, 737);
    float_at(11, 10, 1, 737);
    na = v3d_chunk_faces(&map, 0, 0, a, 8192);
    nb2 = v3d_chunk_faces_skip(&map, 0, 0, skip_one, w, b, 8192);
    CHECK(nb2 == na - 1);
    /* b is a with exactly the lid of block (10,10,1) removed, in order */
    for (i = j = 0; i < na; i++) {
        int is = a[i].kind == V3D_LID && a[i].tile == 737 && a[i].p[0][0] < 10.5f && a[i].p[0][1] < 10.5f && a[i].p[0][2] > 1.5f;
        if (is) { lids++; continue; }
        if (j >= nb2 || memcmp(&a[i], &b[j], sizeof a[i])) { CHECK(0); break; }
        j++;
    }
    CHECK(lids == 1 && j == nb2);
}

/* ---- lamps ---------------------------------------------------------------- */

static void check_lamp_fit(const g3o_inst_t *in, int x, int y, int z, unsigned word, const g3o_tile_rule_t *r, float ground)
{
    float A[2], P[2], lw[3], ow[3] = { 0, 0, 0 }, ow2[3], lit[3] = { 2, 0, 5 }, foot[3] = { 0, 0, -3 }, fw[3], dx, dy, ex, ey;
    (void)word;
    CHECK(tile_point_world(x, y, z, r->at[0], r->at[1], A) && tile_point_world(x, y, z, r->pole[0], r->pole[1], P));
    apply(in->m, lit, lw);
    apply(in->m, ow, ow2);
    apply(in->m, foot, fw);
    CHECK(NEAR(lw[0], A[0]) && NEAR(lw[1], A[1]));                          /* the light on the lamp point */
    CHECK(NEAR(fw[2], ground));                                              /* the foot on the ground */
    dx = lw[0] - ow2[0], dy = lw[1] - ow2[1];                                  /* (light - origin) along (at - pole) */
    ex = A[0] - P[0], ey = A[1] - P[1];
    CHECK(fabsf(dx * ey - dy * ex) < 1e-4f && dx * ex + dy * ey > 0);
    CHECK(NEAR(lw[2], fw[2] + 8 * S));                                       /* the model's own height, scaled */
}

static void test_place_lamp_rotations(void)
{
    static const int tiles[2] = { 737, 750 };            /* a pole inside the tile; a pole half a block past its edge */
    for (int t = 0; t < 2; t++)
        for (int rot = 0; rot < 4; rot++)
            for (int flip = 0; flip < 2; flip++) {
                g3o_place_t p;
                int n;
                unsigned word = (unsigned)tiles[t] | (unsigned)flip << 13 | (unsigned)rot << 14;
                const g3o_tile_rule_t *r = g3o_tile_rule(&table, "wil", tiles[t]);
                plate_init();
                float_at(12, 12, 1, word);
                place_tables(&p, &n);
                CHECK(n == 1 && p.placed == 1 && p.n == 1);
                if (n == 1) {
                    CHECK(p.inst[0].model == g3o_model(&cache, "testlamp") && p.inst[0].atomic == 0);
                    check_lamp_fit(&p.inst[0], 12, 12, 1, word, r, 1.0f);
                    CHECK(p.inst[0].chunk == 0 && p.inst[0].chunk2 == 0);
                    CHECK(g3o_skip(&p, 12, 12, 1, V3D_LID) && !g3o_skip(&p, 12, 12, 1, V3D_LEFT) && !g3o_skip(&p, 12, 12, 0, V3D_LID));
                }
                g3o_place_free(&p);
            }
    /* a yaw turns the lamp off the line and the light still lands on the lamp point */
    {
        g3o_place_t p;
        g3o_table_t t2;
        char why[200], path[1100];
        int n;
        float A[2], lw[3], lit[3] = { 2, 0, 5 };
        snprintf(path, sizeof path, "%s.yaw.txt", fix);
        write_text(path, "tile wil 737 one testlamp lamp at 0.80 0.30 pole 0.40 0.90 yaw 90\n");
        CHECK(g3o_table_load(&t2, path, why, sizeof why) == 0);
        plate_init();
        float_at(12, 12, 1, 737);
        CHECK(g3o_place_init(&p, 4) == 0);
        n = g3o_place_map(&p, &map, &t2, "wil", &cache);
        CHECK(n == 1 && tile_point_world(12, 12, 1, 0.8f, 0.3f, A));
        if (n == 1) { apply(p.inst[0].m, lit, lw); CHECK(NEAR(lw[0], A[0]) && NEAR(lw[1], A[1])); }
        g3o_place_free(&p);
        g3o_table_free(&t2);
    }
}

static void test_place_refuse(void)
{
    g3o_place_t p;
    int n, road[1] = { 0 }, b3[3];
    /* road under the foot (750's pole is in the column south of the lamp) */
    plate_init();
    float_at(10, 10, 1, 750);
    road[0] = ROAD;
    column(10, 11, 1, road);
    place_tables(&p, &n);
    CHECK(n == 0 && p.road == 1 && p.solid == 0 && p.offmap == 0 && p.height == 0 && p.placed == 0 && !any_skip(&p));
    CHECK(p.keep_nohead == 1 && p.hung == 0);                  /* testlamp's light is off its geometry: no head to hang */
    g3o_place_free(&p);
    /* a solid block between the ground and the lid at the foot */
    plate_init();
    float_at(10, 10, 2, 750);
    b3[0] = FIELD, b3[1] = 0, b3[2] = FIELD;
    column(10, 11, 3, b3);
    place_tables(&p, &n);
    CHECK(n == 0 && p.solid == 1 && p.road == 0 && !any_skip(&p) && p.keep_nohead == 1);
    g3o_place_free(&p);
    /* off the map: the foot is south of row 255 */
    plate_init();
    float_at(10, 255, 1, 750);
    place_tables(&p, &n);
    CHECK(n == 0 && p.offmap == 1 && !any_skip(&p) && p.keep_nohead == 1);
    g3o_place_free(&p);
    /* no ground under the foot at all */
    plate_init();
    float_at(10, 10, 1, 750);
    column(10, 11, 0, road);
    place_tables(&p, &n);
    CHECK(n == 0 && p.noground == 1 && !any_skip(&p) && p.keep_nohead == 1);
    g3o_place_free(&p);
    /* the light 1.49 blocks above the lid's surface: three levels up on a field (the lid's z + 1 is 4, the light 2.51) */
    plate_init();
    float_at(10, 10, 3, 737);
    place_tables(&p, &n);
    CHECK(n == 0 && p.height == 1 && !any_skip(&p) && p.keep_nohead == 1);
    g3o_place_free(&p);
    /* a model the cache lacks */
    {
        g3o_table_t t2;
        char why[200], path[1100];
        snprintf(path, sizeof path, "%s.nomodel.txt", fix);
        write_text(path, "tile wil 737 one nonesuch lamp at 0.80 0.30 pole 0.40 0.90\n");
        CHECK(g3o_table_load(&t2, path, why, sizeof why) == 0);
        plate_init();
        float_at(10, 10, 1, 737);
        CHECK(g3o_place_init(&p, 4) == 0);
        n = g3o_place_map(&p, &map, &t2, "wil", &cache);
        CHECK(n == 0 && p.nomodel == 1 && !any_skip(&p));
        g3o_place_free(&p);
        g3o_table_free(&t2);
    }
    /* a full pool counts full and places nothing more; nothing is skipped for the refused group */
    plate_init();
    float_at(10, 10, 1, 737);
    float_at(14, 10, 1, 737);
    CHECK(g3o_place_init(&p, 1) == 0);
    n = g3o_place_map(&p, &map, &table, "wil", &cache);
    CHECK(n == 1 && p.full == 1 && p.placed == 1 && g3o_skip(&p, 10, 10, 1, V3D_LID) && !g3o_skip(&p, 14, 10, 1, V3D_LID));
    g3o_place_free(&p);
    /* a ground of pavement stands a lamp as well as field */
    plate_init();
    ground_blk = PAVE;
    float_at(12, 12, 1, 737);
    place_tables(&p, &n);
    CHECK(n == 1);
    g3o_place_free(&p);
    /* other arguments: nothing placed, nothing crashes */
    CHECK(g3o_place_init(&p, 4) == 0);
    CHECK(g3o_place_map(&p, &map, &table, NULL, &cache) == 0 && g3o_place_map(&p, NULL, &table, "wil", &cache) == 0
          && g3o_place_map(&p, &map, NULL, "wil", &cache) == 0 && g3o_place_map(&p, &map, &table, "wil", NULL) == 0);
    g3o_place_free(&p);
    g3o_place_free(&p);
    CHECK(g3o_skip(NULL, 1, 1, 1, 0) == 0);
}

static void test_place_below(void)
{
    g3o_place_t p;
    int n, col[3], pole;
    plate_init();
    float_at(10, 10, 2, 750);                                /* the pole is in the column south of it (10, 11) */
    pole = blk(757, 97, 0, 5, 0, 0);                         /* a pole: left and right sides; the bottom is another tile */
    col[0] = FIELD, col[1] = pole, col[2] = 0;
    column(10, 11, 2, col);
    place_tables(&p, &n);
    CHECK(n == 1);
    CHECK(g3o_skip(&p, 10, 11, 1, V3D_LEFT) && g3o_skip(&p, 10, 11, 1, V3D_RIGHT));
    CHECK(!g3o_skip(&p, 10, 11, 1, V3D_TOP) && !g3o_skip(&p, 10, 11, 1, V3D_BOTTOM) && !g3o_skip(&p, 10, 11, 1, V3D_LID));
    CHECK(!g3o_skip(&p, 10, 10, 1, V3D_LEFT) && g3o_skip(&p, 10, 10, 2, V3D_LID));
    g3o_place_free(&p);
}

/* Ruling L: two lamps share GTA2's pole column (10, 11): one from the north (750 as drawn), one from the south (750
 * turned half a turn, its pole point at (10.5, 11.82)). The pole's sides go only when both are placed; with the
 * southern one refused (three levels up: height) its tile stays, and so does the pole it hangs from. */
static void test_place_below_shared(void)
{
    g3o_place_t p;
    int n, col[3], pole;
    for (int refused = 0; refused < 2; refused++) {
        plate_init();
        float_at(10, 10, 2, 750);
        float_at(10, 12, refused ? 4 : 2, 750u | 2u << 14);
        pole = blk(757, 97, 0, 0, 0, 0);                     /* both cards cross its top and bottom edges: no other tile there */
        col[0] = FIELD, col[1] = pole, col[2] = 0;
        column(10, 11, 2, col);
        place_tables(&p, &n);
        if (!refused) {
            CHECK(n == 2 && p.placed == 2);
            CHECK(g3o_skip(&p, 10, 11, 1, V3D_LEFT) && g3o_skip(&p, 10, 11, 1, V3D_RIGHT));
        } else {
            CHECK(n == 1 && p.height == 1 && g3o_skip(&p, 10, 10, 2, V3D_LID) && !g3o_skip(&p, 10, 12, 4, V3D_LID));
            CHECK(!g3o_skip(&p, 10, 11, 1, V3D_LEFT) && !g3o_skip(&p, 10, 11, 1, V3D_RIGHT));
        }
        g3o_place_free(&p);
    }
}

static void test_place_base(void)
{
    g3o_place_t p;
    int n;
    /* wil 760: the tile's pole is 0.9 from its lamp point, testlamp's arm 0.3776, so the model's base Q (0.52 from P) is in the
     * lamp's own column, P in the next one south */
    plate_init();
    ground_blk = ROAD;                                       /* road under Q, field under P */
    float_at(10, 10, 1, 760);
    place_tables(&p, &n);
    CHECK(n == 0 && p.road == 1 && p.reach == 0 && !any_skip(&p));
    g3o_place_free(&p);
    plate_init();
    {
        int rd[1] = { ROAD };
        float_at(10, 10, 1, 760);                            /* field under Q, road under P: the model stands on the field */
        column(10, 11, 1, rd);
    }
    place_tables(&p, &n);
    CHECK(n == 1 && p.road == 0);
    if (n == 1) {
        float lit[3] = { 2, 0, 5 }, foot[3] = { 0, 0, -3 }, o[3];
        apply(p.inst[0].m, foot, o);
        CHECK(NEAR(o[2], 1.0f));
        apply(p.inst[0].m, (float[3]){ 0, 0, 0 }, o);
        CHECK(o[0] > 10 && o[0] < 11 && o[1] > 10 && o[1] < 11);     /* the base is in the lamp's column */
        (void)lit;
    }
    g3o_place_free(&p);
    /* the base on the ground's own height, not P's: a raised block under Q only */
    plate_init();
    {
        int lamp = blk(0, 0, 0, 0, 760, 0), c[3] = { FIELD, PAVE, lamp };
        column(10, 10, 3, c);                                /* two blocks of ground under Q; P's column has one */
    }
    place_tables(&p, &n);
    CHECK(n == 1);
    if (n == 1) {
        float foot[3] = { 0, 0, -3 }, o[3];
        apply(p.inst[0].m, foot, o);
        CHECK(NEAR(o[2], 2.0f));                             /* Q's ground (two blocks high), not P's one */
    }
    g3o_place_free(&p);
    /* reach: Q 1.12 blocks from P */
    plate_init();
    float_at(10, 10, 1, 761);
    place_tables(&p, &n);
    CHECK(n == 0 && p.reach == 1 && p.road == 0 && !any_skip(&p));
    g3o_place_free(&p);
}

/* Task 10: a lamp is not placed through a drawn face (bil's girder, a gantry's deck). testlamp's card on wil 750 stands
 * at x 10.5 from y 10.71 to 11.27 and z 1 to 2.13: it crosses the edge y 11 between the lamp's column and its pole's. */
static void test_place_through(void)
{
    g3o_place_t p;
    int n, col[3];
    /* the pole column's top side (on y 11) is another tile, a fence or a lattice the card goes through: refused, every
     * tile kept */
    plate_init();
    float_at(10, 10, 2, 750);
    col[0] = FIELD, col[1] = blk(757, 97, 5, 0, 0, 0), col[2] = 0;
    column(10, 11, 2, col);
    place_tables(&p, &n);
    CHECK(n == 0 && p.wall == 1 && p.placed == 0 && !any_skip(&p));
    g3o_place_free(&p);
    /* that side is the rule's own `below` tile, GTA2's pole: placed, and the side is hidden with the pole */
    plate_init();
    float_at(10, 10, 2, 750);
    col[0] = FIELD, col[1] = blk(757, 97, 97, 0, 0, 0), col[2] = 0;
    column(10, 11, 2, col);
    place_tables(&p, &n);
    CHECK(n == 1 && p.wall == 0 && g3o_skip(&p, 10, 11, 1, V3D_TOP) && g3o_skip(&p, 10, 10, 2, V3D_LID));
    g3o_place_free(&p);
    /* wil 760 one level up (the card from z 1 to 2.13 in column (10, 10)) under a deck: a lid at z 2 with no ground
     * (the lid of a level-1 block of ground type 0) between the field and the lamp: the pole would go through it */
    plate_init();
    col[0] = FIELD, col[1] = blk(0, 0, 0, 0, 300, 0), col[2] = blk(0, 0, 0, 0, 760, 0);
    column(10, 10, 3, col);
    place_tables(&p, &n);
    CHECK(n == 0 && p.wall == 1 && !any_skip(&p));
    g3o_place_free(&p);
    /* the same deck over the next column: nothing in the way */
    plate_init();
    col[0] = FIELD, col[1] = blk(0, 0, 0, 0, 300, 0);
    column(11, 10, 2, col);
    float_at(10, 10, 2, 760);
    place_tables(&p, &n);
    CHECK(n == 1 && p.wall == 0 && g3o_skip(&p, 10, 10, 2, V3D_LID));
    g3o_place_free(&p);
    /* a neighbouring lamp card of the same tile is not a deck (wil's 203 pairs back to back): wil 750 one level lower,
     * its card up to z 2.13 over the next 750 lid (surface 2) in column (10, 11); both lamps stand */
    plate_init();
    float_at(10, 10, 1, 750);
    float_at(10, 11, 1, 750);
    place_tables(&p, &n);
    CHECK(n == 2 && p.wall == 0 && g3o_skip(&p, 10, 10, 1, V3D_LID) && g3o_skip(&p, 10, 11, 1, V3D_LID));
    g3o_place_free(&p);
}

/* a two-light model by hand: the struct is public */
static g3o_model_t twin_model;
static g3o_cache_t twin_cache;
static void twin_init(float x0, float x1)
{
    static g3o_light_t lights[2];
    static g3o_atomic_t dummy;
    memset(&twin_model, 0, sizeof twin_model);
    lights[0] = (g3o_light_t){ { x0, 0, 5 }, { 255, 255, 255, 255 }, 1, 1, 0 };
    lights[1] = (g3o_light_t){ { x1, 0, 5 }, { 255, 255, 255, 255 }, 1, 1, 0 };
    strcpy(twin_model.name, "twin");
    twin_model.bbox_min[2] = -3, twin_model.bbox_max[2] = 3;
    twin_model.nlights = 2, twin_model.lights = lights;
    twin_model.natomics = 1, twin_model.atomics[0] = dummy, twin_model.whole = 0, twin_model.damaged = -1;
    memset(&twin_cache, 0, sizeof twin_cache);
    twin_cache.nmodels = 1, twin_cache.models = &twin_model;
}

static void test_place_two_lights(void)
{
    g3o_table_t t2;
    char why[200], path[1100];
    snprintf(path, sizeof path, "%s.twin.txt", fix);
    write_text(path, "tile wil 203 pair twin lamp at 0.82 0.30 pole 0.90 0.00\n");
    CHECK(g3o_table_load(&t2, path, why, sizeof why) == 0);
    const g3o_tile_rule_t *r = g3o_tile_rule(&t2, "wil", 203);
    for (int sym = 0; sym < 2; sym++)
        for (int rot = 0; rot < 4; rot++)
            for (int flip = 0; flip < 2; flip++) {
                g3o_place_t p;
                unsigned word = 203u | (unsigned)flip << 13 | (unsigned)rot << 14;
                float A0[2], A1[2], P0[2], P1[2], A[2], P[2], l0[3], l1[3], o[3], l0m[3] = { sym ? -2 : 2, 0, 5 }, l1m[3] = { sym ? 2 : 4, 0, 5 };
                int n;
                twin_init(l0m[0], l1m[0]);
                plate_init();
                float_at(12, 12, 1, word);
                float_at(13, 12, 1, word);
                CHECK(g3o_place_init(&p, 8) == 0);
                n = g3o_place_map(&p, &map, &t2, "wil", &twin_cache);
                CHECK(n == 1);
                if (n == 1) {
                    CHECK(tile_point_world(12, 12, 1, r->at[0], r->at[1], A0) && tile_point_world(13, 12, 1, r->at[0], r->at[1], A1));
                    CHECK(tile_point_world(12, 12, 1, r->pole[0], r->pole[1], P0) && tile_point_world(13, 12, 1, r->pole[0], r->pole[1], P1));
                    A[0] = (A0[0] + A1[0]) / 2, A[1] = (A0[1] + A1[1]) / 2, P[0] = (P0[0] + P1[0]) / 2, P[1] = (P0[1] + P1[1]) / 2;
                    apply(p.inst[0].m, l0m, l0);
                    apply(p.inst[0].m, l1m, l1);
                    apply(p.inst[0].m, (float[3]){ 0, 0, 0 }, o);
                    /* the lights' mean on the lamp point; their line along the at points */
                    CHECK(NEAR((l0[0] + l1[0]) / 2, A[0]) && NEAR((l0[1] + l1[1]) / 2, A[1]));
                    {
                        float lx = l1[0] - l0[0], ly = l1[1] - l0[1], px = A1[0] - A0[0], py = A1[1] - A0[1];
                        CHECK(fabsf(lx * py - ly * px) < 1e-4f);
                        if (sym) CHECK(lx * px + ly * py > 0);   /* a tie takes the first orientation: light 1 toward the second tile's point */
                    }
                    if (sym) {
                        CHECK(NEAR(o[0], A[0]) && NEAR(o[1], A[1]));        /* symmetric: the base is under the lamp point either way */
                    } else {
                        /* the half turn's base is 2A - Q: the chosen one is not farther from P */
                        float qx = o[0], qy = o[1], ax = 2 * A[0] - qx, ay = 2 * A[1] - qy;
                        CHECK(hypotf(qx - P[0], qy - P[1]) <= hypotf(ax - P[0], ay - P[1]) + 1e-5f);
                    }
                }
                g3o_place_free(&p);
            }
    g3o_table_free(&t2);
}

static void test_pair_chain(void)
{
    g3o_place_t p;
    int n;
    float A0[2], A1[2], lw[3], lit[3] = { 2, 0, 5 };
    plate_init();
    float_at(10, 10, 1, 203);
    float_at(11, 10, 1, 203 | 1u << 13);
    float_at(12, 10, 1, 203);
    place_tables(&p, &n);
    CHECK(n == 2 && p.placed == 2);                          /* the first two make a pair; the third is alone */
    if (n == 2) {
        const g3o_tile_rule_t *r = g3o_tile_rule(&table, "wil", 203);
        float Ae[2], Pe[2], ow[3] = { 0, 0, 0 }, ow2[3], dx, dy, ex, ey, B[2];
        CHECK(tile_point_world(10, 10, 1, r->at[0], r->at[1], A0) && tile_point_world(11, 10, 1, r->at[0], r->at[1], A1));
        Ae[0] = (A0[0] + A1[0]) / 2, Ae[1] = (A0[1] + A1[1]) / 2;     /* the lamp point of the pair: the mean */
        apply(p.inst[0].m, lit, lw);
        CHECK(NEAR(lw[0], Ae[0]) && NEAR(lw[1], Ae[1]));
        CHECK(tile_point_world(10, 10, 1, r->pole[0], r->pole[1], Pe) && tile_point_world(11, 10, 1, r->pole[0], r->pole[1], B));
        Pe[0] = (Pe[0] + B[0]) / 2, Pe[1] = (Pe[1] + B[1]) / 2;
        apply(p.inst[0].m, ow, ow2);
        dx = lw[0] - ow2[0], dy = lw[1] - ow2[1], ex = Ae[0] - Pe[0], ey = Ae[1] - Pe[1];
        CHECK(fabsf(dx * ey - dy * ex) < 1e-4f && dx * ex + dy * ey > 0);
        CHECK(tile_point_world(12, 10, 1, r->at[0], r->at[1], A0));  /* the lone one: its own point */
        apply(p.inst[1].m, lit, lw);
        CHECK(NEAR(lw[0], A0[0]) && NEAR(lw[1], A0[1]));
    }
    CHECK(g3o_skip(&p, 10, 10, 1, V3D_LID) && g3o_skip(&p, 11, 10, 1, V3D_LID) && g3o_skip(&p, 12, 10, 1, V3D_LID));
    g3o_place_free(&p);
    /* a column: the south neighbour pairs when no east one does; then the scan goes on by y */
    plate_init();
    float_at(10, 10, 1, 203);
    float_at(10, 11, 1, 203);
    place_tables(&p, &n);
    CHECK(n == 1 && g3o_skip(&p, 10, 10, 1, V3D_LID) && g3o_skip(&p, 10, 11, 1, V3D_LID));
    g3o_place_free(&p);
    /* two tiles at different levels are not a pair */
    plate_init();
    float_at(10, 10, 1, 203);
    float_at(11, 10, 2, 203);
    place_tables(&p, &n);
    CHECK(n == 2);
    g3o_place_free(&p);
}

static void test_pair_chunk_edge(void)
{
    g3o_place_t p;
    static v3d_face_t a[8192], b[8192];
    int n;
    size_t na, nb2;
    plate_init();
    float_at(15, 10, 1, 203);
    float_at(16, 10, 1, 203);
    place_tables(&p, &n);
    CHECK(n == 1);
    if (n == 1) CHECK(p.inst[0].chunk == 0 && p.inst[0].chunk2 == 1);
    CHECK(g3o_skip(&p, 15, 10, 1, V3D_LID) && g3o_skip(&p, 16, 10, 1, V3D_LID));
    na = v3d_chunk_faces(&map, 0, 0, a, 8192);
    nb2 = v3d_chunk_faces_skip(&map, 0, 0, g3o_skip, &p, b, 8192);
    CHECK(nb2 == na - 1);
    na = v3d_chunk_faces(&map, 1, 0, a, 8192);
    nb2 = v3d_chunk_faces_skip(&map, 1, 0, g3o_skip, &p, b, 8192);
    CHECK(nb2 == na - 1);
    g3o_place_free(&p);
}

/* ---- patches -------------------------------------------------------------- */

static void fill_patch(int x0, int x1, int y0, int y1, int z)
{
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) float_at(x, y, z, 856);
}

static int has_tree(const g3o_place_t *p, float cx, float cy)
{
    for (uint32_t i = 0; i < p->n; i++)
        if (NEAR(p->inst[i].m[3], cx) && NEAR(p->inst[i].m[7], cy)) return 1;
    return 0;
}

/* One GTA2 tree: four canopy tiles round the block corner (cx, cy), each turned so the crown's centre (the picture's
 * u 1, v 1 corner) falls on that corner, as the real maps draw them: NW rotation 0, NE 1, SW 3, SE 2. With flip, the
 * east tiles are mirrored instead of turned (NE flip, SE flip + rotation 3). skip (0..3, NW NE SW SE; -1 none) leaves
 * one out. */
#define CANOPY_ROT(r) (856u | (unsigned)(r) << 14)
#define CANOPY_FLIP 0x2000u
static void crown_at(int cx, int cy, int z, int flip, int skip)
{
    static const unsigned turned[4] = { CANOPY_ROT(0), CANOPY_ROT(1), CANOPY_ROT(3), CANOPY_ROT(2) };
    static const unsigned mirrored[4] = { CANOPY_ROT(0), CANOPY_ROT(0) | CANOPY_FLIP, CANOPY_ROT(3), CANOPY_ROT(3) | CANOPY_FLIP };
    for (int k = 0; k < 4; k++)
        if (k != skip) float_at(cx - 1 + (k & 1), cy - 1 + (k >> 1), z, (flip ? mirrored : turned)[k]);
}

static int lids_hidden(const g3o_place_t *p, int cx, int cy, int z)
{
    int n = 0;
    for (int k = 0; k < 4; k++) n += g3o_skip((void *)p, cx - 1 + (k & 1), cy - 1 + (k >> 1), z, V3D_LID) != 0;
    return n;
}

static void test_patch_crowns(void)
{
    g3o_place_t p;
    int n;
    /* one crown at an odd corner and one at an even corner: one tree each, its trunk on the shared corner */
    plate_init();
    crown_at(11, 11, 1, 0, -1);
    crown_at(22, 20, 1, 0, -1);
    place_tables(&p, &n);
    CHECK(n == 2 && p.placed == 2 && p.patch_partial == 0 && p.patch_stray == 0);
    CHECK(has_tree(&p, 11, 11) && has_tree(&p, 22, 20));
    CHECK(lids_hidden(&p, 11, 11, 1) == 4 && lids_hidden(&p, 22, 20, 1) == 4);
    if (n == 2) {
        CHECK(p.inst[0].model == g3o_model(&cache, "testtree") && NEAR(p.inst[0].m[11], 1.0f));     /* the trunk on the ground */
        CHECK(NEAR(p.inst[0].m[0], S * cosf(30 * PI_F / 180)) && NEAR(p.inst[0].m[1], S * sinf(30 * PI_F / 180)));  /* yaw 30 */
    }
    g3o_place_free(&p);
    /* the same crown drawn with mirrored tiles */
    plate_init();
    crown_at(15, 16, 1, 1, -1);
    place_tables(&p, &n);
    CHECK(n == 1 && has_tree(&p, 15, 16) && lids_hidden(&p, 15, 16, 1) == 4);
    g3o_place_free(&p);
    /* two crowns side by side, and a staggered one touching them: one patch, a tree per crown, none between */
    plate_init();
    crown_at(11, 11, 1, 0, -1);
    crown_at(13, 11, 1, 0, -1);
    crown_at(15, 12, 1, 0, -1);
    place_tables(&p, &n);
    CHECK(n == 3 && has_tree(&p, 11, 11) && has_tree(&p, 13, 11) && has_tree(&p, 15, 12) && !has_tree(&p, 12, 11));
    CHECK(lids_hidden(&p, 11, 11, 1) == 4 && lids_hidden(&p, 13, 11, 1) == 4 && lids_hidden(&p, 15, 12, 1) == 4);
    g3o_place_free(&p);
    /* a crown cut to three tiles (and to two) still has its tree */
    plate_init();
    crown_at(11, 11, 1, 0, 3);
    float_at(20, 20, 1, CANOPY_ROT(0));                      /* the NW and NE quarters of the crown at (21, 21) */
    float_at(21, 20, 1, CANOPY_ROT(1));
    place_tables(&p, &n);
    CHECK(n == 2 && has_tree(&p, 11, 11) && lids_hidden(&p, 11, 11, 1) == 3);
    CHECK(has_tree(&p, 21, 21) && lids_hidden(&p, 21, 21, 1) == 2 && p.patch_stray == 0);
    g3o_place_free(&p);
    /* the same rule on two levels is two patches */
    plate_init();
    for (int k = 0; k < 4; k++) {
        static const unsigned w[4] = { CANOPY_ROT(0), CANOPY_ROT(1), CANOPY_ROT(3), CANOPY_ROT(2) };
        int c[3] = { FIELD, blk(0, 0, 0, 0, w[k], 0), blk(0, 0, 0, 0, w[k], 0) };
        column(10 + (k & 1), 10 + (k >> 1), 3, c);
    }
    place_tables(&p, &n);
    CHECK(n == 2);
    g3o_place_free(&p);
}

/* A tile whose crown corner no other tile of the patch shares belongs to no crown: its patch keeps all its tiles. */
static void test_patch_stray(void)
{
    g3o_place_t p;
    int n;
    plate_init();
    crown_at(11, 11, 1, 0, -1);
    float_at(12, 10, 1, CANOPY_ROT(0));                      /* touches the crown; its own corner (13, 11) has no other tile */
    crown_at(21, 21, 1, 0, -1);                              /* a crown of its own, elsewhere */
    float_at(26, 26, 1, CANOPY_ROT(0));                      /* a lone tile */
    place_tables(&p, &n);
    CHECK(n == 1 && has_tree(&p, 21, 21) && lids_hidden(&p, 21, 21, 1) == 4);
    CHECK(p.patch_stray == 2 && p.patch_partial == 0);
    CHECK(lids_hidden(&p, 11, 11, 1) == 0 && !g3o_skip(&p, 12, 10, 1, V3D_LID) && !g3o_skip(&p, 26, 26, 1, V3D_LID));
    g3o_place_free(&p);
    /* a lone tile pointing off the map's west edge: no crown either */
    plate_init();
    float_at(0, 10, 1, CANOPY_ROT(1));
    place_tables(&p, &n);
    CHECK(n == 0 && p.patch_stray == 1 && !any_skip(&p));
    g3o_place_free(&p);
}

static void test_patch_all_or_none(void)
{
    g3o_place_t p;
    int n, c[2];
    plate_init();
    crown_at(11, 11, 1, 0, -1);
    crown_at(13, 11, 1, 0, -1);
    c[0] = ROAD, c[1] = blk(0, 0, 0, 0, CANOPY_ROT(2), 0);
    column(13, 11, 2, c);                                    /* the second crown's trunk (the corner's SE block) on a road */
    place_tables(&p, &n);
    CHECK(n == 0 && p.patch_partial == 1 && p.road == 1 && p.placed == 0 && p.patch_stray == 0 && !any_skip(&p));
    g3o_place_free(&p);
}

/* Task 10: the GTA2 tree is its canopy lids and, on each, a spire (a 3-sided diagonal slope, codes 49-52 with lid 1023,
 * rising to the crown's centre: every canopy tile of the three maps but 10 of ste's). The spires go with the lids where the
 * GTA III tree stands, and stay with them where it does not. */
static void spire_crown_at(int cx, int cy, int z)
{
    static const unsigned turned[4] = { CANOPY_ROT(0), CANOPY_ROT(1), CANOPY_ROT(3), CANOPY_ROT(2) };
    static const int code[4] = { 52, 51, 50, 49 };           /* NW, NE, SW, SE: each rising to the shared corner */
    for (int k = 0; k < 4; k++) {
        int c[8] = { ground_blk }, x = cx - 1 + (k & 1), y = cy - 1 + (k >> 1);
        c[z] = blk(0, 0, 0, 0, turned[k], 0);
        c[z + 1] = blk(849, 849, 849, 849, 1023, (unsigned)code[k] << 2);
        column(x, y, z + 2, c);
    }
}

static int spire_hidden(const g3o_place_t *p, int x, int y, int z)
{
    int n = 0;
    for (int kind = V3D_LEFT; kind <= V3D_BOTTOM; kind++) n += g3o_skip((void *)p, x, y, z, kind) != 0;
    return n;
}

static void test_patch_spires(void)
{
    g3o_place_t p;
    int n, c[3];
    plate_init();
    spire_crown_at(11, 11, 1);
    place_tables(&p, &n);
    CHECK(n == 1 && has_tree(&p, 11, 11) && lids_hidden(&p, 11, 11, 1) == 4);
    for (int k = 0; k < 4; k++) CHECK(spire_hidden(&p, 10 + (k & 1), 10 + (k >> 1), 2) == 4);
    CHECK(!g3o_skip(&p, 10, 10, 2, V3D_LID));               /* the spire's lid word is the dummy: nothing else of it */
    g3o_place_free(&p);
    /* the tree refused (its trunk's block on a road): the lids and the spires stay */
    plate_init();
    spire_crown_at(11, 11, 1);
    c[0] = ROAD, c[1] = blk(0, 0, 0, 0, CANOPY_ROT(2), 0), c[2] = blk(849, 849, 849, 849, 1023, 49u << 2);
    column(11, 11, 3, c);
    place_tables(&p, &n);
    CHECK(n == 0 && p.road == 1 && !any_skip(&p));
    g3o_place_free(&p);
    /* a plain block over a canopy tile is not a spire: it stays */
    plate_init();
    spire_crown_at(11, 11, 1);
    c[0] = FIELD, c[1] = blk(0, 0, 0, 0, CANOPY_ROT(0), 0), c[2] = blk(849, 849, 849, 849, 300, 0);
    column(10, 10, 3, c);
    place_tables(&p, &n);
    CHECK(n == 1 && spire_hidden(&p, 10, 10, 2) == 0 && spire_hidden(&p, 11, 11, 2) == 4);
    g3o_place_free(&p);
}

static void test_place_rebuild(void)
{
    g3o_place_t p;
    int n, a, b;
    plate_init();
    a = float_at(10, 10, 1, 737);
    b = float_at(20, 20, 1, 737);
    place_tables(&p, &n);
    CHECK(n == 2 && g3o_skip(&p, 10, 10, 1, V3D_LID) && g3o_skip(&p, 20, 20, 1, V3D_LID));
    blocks[12 * a + 8] = 5, blocks[12 * a + 9] = 0;           /* the lid changed to a tile the table does not know */
    n = g3o_place_map(&p, &map, &table, "wil", &cache);
    CHECK(n == 1 && p.n == 1 && p.placed == 1 && !g3o_skip(&p, 10, 10, 1, V3D_LID) && g3o_skip(&p, 20, 20, 1, V3D_LID));
    blocks[12 * b + 11] = 3;                                 /* the second block is now ground: no longer floating */
    n = g3o_place_map(&p, &map, &table, "wil", &cache);
    CHECK(n == 0 && !any_skip(&p));
    blocks[12 * a + 8] = 737 & 255, blocks[12 * a + 9] = 737 >> 8;
    n = g3o_place_map(&p, &map, &table, "wil", &cache);
    CHECK(n == 1 && g3o_skip(&p, 10, 10, 1, V3D_LID));
    g3o_place_free(&p);
}

/* ---- the loose objects ----------------------------------------------------- */

static void test_object_pose(void)
{
    g3o_pose_t o;
    const g3o_model_t *cone = g3o_model(&cache, "testcone");
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, &o) == 1 && o.model == cone && o.atomic == 0 && o.tilt == 0 && !o.hide);
    CHECK(g3o_object_pose(&table, &cache, 4, 0.0f, &o) == 1 && o.model == cone && o.atomic == 1 && o.tilt == 0 && !o.hide);
    CHECK(g3o_object_pose(&table, &cache, 53, 0.0f, &o) == 1 && o.model == cone && o.atomic == 1 && NEAR(o.tilt, PI_F / 2));
    CHECK(g3o_object_pose(&table, &cache, 155, 0.5f, &o) == 1 && o.model == cone && o.atomic == 1 && NEAR(o.tilt, PI_F / 4));
    CHECK(g3o_object_pose(&table, &cache, 155, 0.0f, &o) == 1 && o.tilt == 0);
    CHECK(g3o_object_pose(&table, &cache, 155, 1.0f, &o) == 1 && NEAR(o.tilt, PI_F / 2));
    CHECK(g3o_object_pose(&table, &cache, 155, 7.0f, &o) == 1 && NEAR(o.tilt, PI_F / 2));      /* clamped */
    CHECK(g3o_object_pose(&table, &cache, 155, -3.0f, &o) == 1 && o.tilt == 0);
    CHECK(g3o_object_pose(&table, &cache, 155, NAN, &o) == 1 && o.tilt == 0);
    CHECK(g3o_object_pose(&table, &cache, 170, 0.0f, &o) == 1 && o.hide == 1 && o.model == NULL);
    CHECK(g3o_object_pose(&table, NULL, 170, 0.0f, &o) == 1 && o.hide == 1);                   /* hide needs no model */
    /* a damaged, lying or falling pose of a model with no damaged atomic is the whole one */
    {
        g3o_table_t t2;
        char why[200], path[1100];
        snprintf(path, sizeof path, "%s.obj2.txt", fix);
        write_text(path, "object 7 testtree damaged\nobject 8 testtree lying\nobject 10 testtree falling\n");
        CHECK(g3o_table_load(&t2, path, why, sizeof why) == 0);
        CHECK(g3o_object_pose(&t2, &cache, 7, 0.0f, &o) == 1 && o.atomic == 0);
        CHECK(g3o_object_pose(&t2, &cache, 8, 0.0f, &o) == 1 && o.atomic == 0 && g3o_object_pose(&t2, &cache, 10, 0.5f, &o) == 1 && o.atomic == 0);
        g3o_table_free(&t2);
        /* the rule's yaw goes to the pose in radians; signal is the whole atomic, upright, flagged */
        write_text(path, "object 22 testcone lying yaw 90\nobject 170 testcone signal\n");
        CHECK(g3o_table_load(&t2, path, why, sizeof why) == 0);
        CHECK(g3o_object_pose(&t2, &cache, 22, 0.0f, &o) == 1 && NEAR(o.yaw, PI_F / 2) && NEAR(o.tilt, PI_F / 2) && !o.signal);
        CHECK(g3o_object_pose(&t2, &cache, 170, 0.7f, &o) == 1 && o.signal && o.atomic == 0 && o.tilt == 0 && o.yaw == 0 && !o.hide);
        g3o_table_free(&t2);
    }
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, &o) == 1 && o.yaw == 0 && !o.signal);
}

/* A box model in memory: x -1..1, y -2..3, z -0.5..1.5 (GTA III units), no geometry (the matrix needs only the box). */
static g3o_model_t box_model(void)
{
    g3o_model_t m;
    memset(&m, 0, sizeof m);
    m.bbox_min[0] = -1, m.bbox_min[1] = -2, m.bbox_min[2] = -0.5f;
    m.bbox_max[0] = 1, m.bbox_max[1] = 3, m.bbox_max[2] = 1.5f;
    m.damaged = -1;
    return m;
}

static void test_object_matrix(void)
{
    g3o_model_t md = box_model();
    g3o_pose_t p;
    const float pos[3] = { 40.25f, 60.5f, 2.0f };
    float m[12], w[3], lo;
    memset(&p, 0, sizeof p);
    p.model = &md;
    /* upright, heading 0 (north): the box's bottom on pos, its +Y to the north (world -y), its +X to the east */
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 0, 0, -0.5f }, w);
    CHECK(NEAR(w[0], 40.25f) && NEAR(w[1], 60.5f) && NEAR(w[2], 2.0f));
    apply(m, (float[]){ 0, 1, -0.5f }, w);
    CHECK(NEAR(w[0], 40.25f) && NEAR(w[1], 60.5f - S) && NEAR(w[2], 2.0f));
    apply(m, (float[]){ 1, 0, 1.5f }, w);
    CHECK(NEAR(w[0], 40.25f + S) && NEAR(w[1], 60.5f) && NEAR(w[2], 2.0f + 2 * S));
    /* heading 90 degrees (east): +Y to the east */
    g3o_object_matrix(&p, pos, PI_F / 2, m);
    apply(m, (float[]){ 0, 1, -0.5f }, w);
    CHECK(NEAR(w[0], 40.25f + S) && NEAR(w[1], 60.5f));
    /* lying (90 degrees): tipped forward over its front bottom edge (y 3): the top at the front, on the ground's side
     * of nothing, its lowest point on pos's floor, the back (y -2) now 5 units up */
    p.tilt = PI_F / 2;
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 0, 3, -0.5f }, w);                 /* the edge it turned over stays */
    CHECK(NEAR(w[0], 40.25f) && NEAR(w[1], 60.5f - 3 * S) && NEAR(w[2], 2.0f));
    apply(m, (float[]){ 0, 0, 1.5f }, w);                  /* the top's middle: 2 units ahead of the edge, 3 up */
    CHECK(NEAR(w[1], 60.5f - 5 * S) && NEAR(w[2], 2.0f + 3 * S));
    apply(m, (float[]){ 0, -2, -0.5f }, w);                /* the back's bottom edge: 5 units up, over the front edge */
    CHECK(NEAR(w[1], 60.5f - 3 * S) && NEAR(w[2], 2.0f + 5 * S));
    /* any tilt of the fall: no corner under the floor, one on it */
    for (int k = 0; k <= 8; k++) {
        p.tilt = PI_F / 2 * (float)k / 8.0f;
        g3o_object_matrix(&p, pos, 1.0f, m);
        lo = 1e9f;
        for (int c = 0; c < 8; c++) {
            apply(m, (float[]){ c & 1 ? 1.0f : -1.0f, c & 2 ? 3.0f : -2.0f, c & 4 ? 1.5f : -0.5f }, w);
            if (w[2] < lo) lo = w[2];
        }
        CHECK(NEAR(lo, 2.0f));
    }
    /* falling toward the heading: at heading 90 degrees the top goes east */
    p.tilt = PI_F / 4;
    g3o_object_matrix(&p, pos, PI_F / 2, m);
    {
        float a[3], b[3];
        apply(m, (float[]){ 0, 0, -0.5f }, a);
        apply(m, (float[]){ 0, 0, 1.5f }, b);
        CHECK(b[0] - a[0] > 0.1f * S && NEAR(b[1], a[1]) && b[2] > a[2]);
    }
    /* yaw 90: the model's +X turns to its +Y (then north at heading 0); the tip edge is the turned box's front (x 1) */
    p.tilt = 0, p.yaw = PI_F / 2;
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 1, 0, -0.5f }, w);
    CHECK(NEAR(w[0], 40.25f) && NEAR(w[1], 60.5f - S) && NEAR(w[2], 2.0f));
    p.tilt = PI_F / 2;
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 1, 0, -0.5f }, w);                 /* on the turned box's front bottom edge: stays */
    CHECK(NEAR(w[1], 60.5f - S) && NEAR(w[2], 2.0f));
}

/* An object's ground shadow is its model's box as it stands, seen from above: the box's corners through the matrix,
 * measured along the model's +Y (its heading) and across; z the box's lowest point. */
static void test_object_footprint(void)
{
    g3o_model_t md = box_model();                    /* x -1..1, y -2..3, z -0.5..1.5 */
    g3o_pose_t p;
    const float pos[3] = { 40.25f, 60.5f, 2.0f };
    float m[12], c[2], z, h, half[2];
    memset(&p, 0, sizeof p);
    p.model = &md;
    g3o_object_matrix(&p, pos, 0.0f, m);             /* upright, facing north: the box's middle 0.5 unit north of pos */
    g3o_object_footprint(&md, m, 1.0f, 0.0f, c, &z, &h, half);
    CHECK(NEAR(c[0], 40.25f) && NEAR(c[1], 60.5f - 0.5f * S));
    CHECK(fabsf(remainderf(h, 2 * PI_F)) < 1e-4f && NEAR(half[0], 2.5f * S) && NEAR(half[1], 1.0f * S));
    CHECK(NEAR(z, 2.0f + G3O_SHADOW_RISE));          /* its corner reaches 0.51 block: the rise is capped */
    g3o_object_footprint(&md, m, 2.0f, 0.0f, c, &z, &h, half);   /* spread: the halves grow, the middle stays */
    CHECK(NEAR(c[1], 60.5f - 0.5f * S) && NEAR(half[0], 5.0f * S) && NEAR(half[1], 2.0f * S));
    g3o_object_matrix(&p, pos, PI_F / 2, m);         /* facing east */
    g3o_object_footprint(&md, m, 1.0f, 0.0f, c, &z, &h, half);
    CHECK(NEAR(c[0], 40.25f + 0.5f * S) && NEAR(c[1], 60.5f) && NEAR(remainderf(h - PI_F / 2, 2 * PI_F), 0));
    CHECK(NEAR(half[0], 2.5f * S) && NEAR(half[1], 1.0f * S));
    p.tilt = PI_F / 2;                               /* lying, tipped forward over y 3: 2 units long (its height), 5 up */
    g3o_object_matrix(&p, pos, 0.0f, m);
    g3o_object_footprint(&md, m, 1.0f, 0.0f, c, &z, &h, half);
    CHECK(NEAR(half[0], 1.0f * S) && NEAR(half[1], 1.0f * S));
    CHECK(NEAR(z, 2.0f + hypotf(S, S)));              /* the lowest point (the floor) and the corner's reach, 0.27 */
    CHECK(NEAR(c[0], 40.25f) && NEAR(c[1], 60.5f - 4.0f * S));
    p.tilt = 0, p.yaw = PI_F / 2;                    /* yaw 90: the box's length runs across the heading */
    g3o_object_matrix(&p, pos, 0.0f, m);
    g3o_object_footprint(&md, m, 1.0f, 0.0f, c, &z, &h, half);
    CHECK(NEAR(half[0] > half[1] ? half[0] : half[1], 2.5f * S) && NEAR(half[0] < half[1] ? half[0] : half[1], 1.0f * S));
}

/* Rows x 10..12: y 9 flat at level 1 (ground 2), y 10 a 45 degree ramp at level 1 (code 41, up: the high edge
 * north), ground 2 at y 10 falling to 1 at y 11, y 11 flat at level 0 (ground 1). */
static float ramp_ground(float x, float y)
{
    int by = (int)floorf(y);
    (void)x;
    return by == 9 ? 2.0f : by == 10 ? 2.0f - (y - 10.0f) : by == 11 ? 1.0f : NAN;
}

/* The shadows plan's deferred minor (a piece is dropped whole if a point lacks ground): an object's shadow on a ramp,
 * across its crest and across its foot, lies on the ground everywhere and loses no piece. */
static void test_object_shadow_ramp(void)
{
    static v3d_shadow_vtx_t v[512];
    g3o_model_t md = box_model();
    g3o_pose_t p;
    float m[12], c[2], z, h, half[2];
    static const float at[][3] = { { 11.5f, 10.5f, 1.5f }, { 11.5f, 10.02f, 1.98f }, { 11.5f, 10.97f, 1.03f } };
    map_init();
    {
        int top = blk(0, 0, 0, 0, 100, 2), ramp = blk(0, 0, 0, 0, 100, 2 | 41 << 2), b2[2] = { top, top }, b3[2] = { top, ramp },
            b1[1] = { top };
        for (int x = 10; x <= 12; x++) column(x, 9, 2, b2), column(x, 10, 2, b3), column(x, 11, 1, b1);
    }
    memset(&p, 0, sizeof p);
    p.model = &md;
    for (size_t k = 0; k < sizeof at / sizeof at[0]; k++) {
        g3o_object_matrix(&p, at[k], 0.3f, m);
        g3o_object_footprint(&md, m, 1.0f / 0.7f, 0.0f, c, &z, &h, half);   /* as the view: over shad_ped's core */
        int n = v3d_shadow_mesh(&map, c[0], c[1], z, h, half[0], half[1], v, 512);
        float area = 0;
        CHECK(n > 0);
        for (int i = 0; i < n; i++) {
            float g = ramp_ground(v[i].p[0], v[i].p[1]);
            if (!(fabsf(v[i].p[2] - (g + V3D_SHADOW_LIFT)) < 1e-3f))
                printf("FAIL ramp shadow %zu: vertex %d at %.3f,%.3f z %.3f, ground %.3f\n", k, i, v[i].p[0], v[i].p[1], v[i].p[2], g),
                    failures++;
        }
        for (int i = 0; i + 2 < n; i += 3)              /* the pieces' area seen from above: the whole rectangle */
            area += 0.5f * fabsf((v[i + 1].p[0] - v[i].p[0]) * (v[i + 2].p[1] - v[i].p[1]) -
                                 (v[i + 2].p[0] - v[i].p[0]) * (v[i + 1].p[1] - v[i].p[1]));
        CHECK(fabsf(area - 4 * half[0] * half[1]) < 1e-3f);
    }
}

/* A spinning pickup's bob lifts the model, not its shadow's ground search: beside a wall one block over the pickup's
 * floor, the search (the floor plus G3O_SHADOW_RISE, under v3d_ground_z's half block) must not reach the wall's top,
 * bob or not. The pickup's box is wide enough that its shadow's reach is capped at the rise. */
static void test_spin_shadow_wall(void)
{
    static v3d_shadow_vtx_t v[512];
    g3o_model_t md = box_model();
    g3o_pose_t p;
    float m[12], c[2], z, h, half[2], lift;
    map_init();
    {
        int fld = blk(0, 0, 0, 0, 100, 3), wall = blk(0, 0, 0, 0, 100, 3), b1[1] = { fld }, b2[2] = { fld, wall };
        for (int y = 8; y <= 12; y++) column(10, y, 1, b1), column(11, y, 2, b2);   /* x 10: floor 1; x 11: a wall, top 2 */
    }
    memset(&p, 0, sizeof p);
    p.model = &md;
    g3o_spin(G3O_SPIN_PERIOD / 2.0, &p.yaw, &lift);         /* the top of the bob */
    CHECK(NEAR(lift, G3O_SPIN_BOB));
    {
        const float at[3] = { 10.8f, 10.5f, 1.0f + lift };  /* the pickup lifted by its bob, 0.2 block from the wall */
        g3o_object_matrix(&p, at, 0.0f, m);
    }
    g3o_object_footprint(&md, m, 1.0f / 0.7f, lift, c, &z, &h, half);
    CHECK(NEAR(z, 1.0f + G3O_SHADOW_RISE));                 /* from the floor, not the lifted model */
    int n = v3d_shadow_mesh(&map, c[0], c[1], z, h, half[0], half[1], v, 512);
    CHECK(n > 0);
    for (int i = 0; i < n; i++)
        if (v[i].p[2] > 1.5f) printf("FAIL spin shadow on the wall's top: vertex %d at %.3f,%.3f z %.3f\n", i, v[i].p[0], v[i].p[1],
                                     v[i].p[2]), failures++;
    g3o_object_footprint(&md, m, 1.0f / 0.7f, 0.0f, c, &z, &h, half);   /* without the drop: the hazard the drop avoids */
    n = v3d_shadow_mesh(&map, c[0], c[1], z, h, half[0], half[1], v, 512);
    {
        int on_wall = 0;
        for (int i = 0; i < n; i++) on_wall |= v[i].p[2] > 1.5f;
        CHECK(on_wall);
    }
}

/* A traffic light in memory, shaped as trafficlight1: a pole at x 3 (its two lowest vertices at z -3), an arm to x -3.7
 * where two heads face +Y and -Y (a light each at y 0.7 and -0.5, z 2.8). */
static g3o_vertex_t sig_verts[4];
static g3o_light_t sig_lights[2];
static g3o_model_t signal_model(void)
{
    g3o_model_t m;
    memset(&m, 0, sizeof m), memset(sig_verts, 0, sizeof sig_verts), memset(sig_lights, 0, sizeof sig_lights);
    sig_verts[0].pos[0] = 2.9f, sig_verts[0].pos[2] = -3;
    sig_verts[1].pos[0] = 3.1f, sig_verts[1].pos[2] = -3;
    sig_verts[2].pos[0] = 3.0f, sig_verts[2].pos[2] = 3.5f;
    sig_verts[3].pos[0] = -3.7f, sig_verts[3].pos[2] = 3.5f;
    m.bbox_min[0] = -4, m.bbox_min[1] = -1, m.bbox_min[2] = -3;
    m.bbox_max[0] = 3.5f, m.bbox_max[1] = 1, m.bbox_max[2] = 4;
    m.natomics = 1, m.atomics[0].nverts = 4, m.atomics[0].verts = sig_verts, m.damaged = -1;
    sig_lights[0].pos[0] = -3.7f, sig_lights[0].pos[1] = 0.7f, sig_lights[0].pos[2] = 2.8f;
    sig_lights[1].pos[0] = -3.7f, sig_lights[1].pos[1] = -0.5f, sig_lights[1].pos[2] = 2.8f;
    m.nlights = 2, m.lights = sig_lights;
    return m;
}

/* a road x 10..(10 + width - 1) between pavements, y 5..30, its top at 1 */
static void road_plate(int width)
{
    int r[1] = { 0 }, pv[1] = { 0 };
    plate_init();
    r[0] = ROAD, pv[0] = PAVE;
    for (int y = 5; y <= 30; y++)
        for (int x = 5; x <= 30; x++) column(x, y, 1, x >= 10 && x < 10 + width ? r : pv);
}

static void test_signal_fit(void)
{
    g3o_model_t md = signal_model();
    const float arm = hypotf(3.0f + 3.7f, 0.1f) * S;     /* pole to heads (the lights' mean), blocks: 1.265 */
    float m[12], head[3], w[3], pos[3] = { 12.3f, 10.0f, 3.0f };
    road_plate(4);
    /* facing north over a 4-wide road (x 10..13): the nearest pole is east (x 14.1 at least: heads 0.54 east of pos;
     * a west pole needs them 1.14 off), the arm back west over the road */
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_OK);
    apply(m, (float[]){ 3.0f, 0, -3.0f }, w);
    CHECK(w[0] >= 14.1f - 1e-3f && w[0] < 14.13f && NEAR(w[1], 10.0f) && NEAR(w[2], 1.0f));
    apply(m, (float[]){ -3.7f, 0.1f, 2.8f }, w);           /* the heads' middle: an arm west of the pole */
    CHECK(fabsf(w[0] - (12.3f + 0.54f)) < 2e-3f && NEAR(w[1], 10.0f));   /* e = -0.54: the first step whose pole is off the kerb */
    CHECK(fabsf(head[0] - w[0]) < 5e-3f && head[1] < 10.0f - 0.05f && NEAR(head[2], 1.0f + 5.8f * S));   /* the north-facing head */
    /* facing south from the same place: the same pole, the south head */
    CHECK(g3o_signal_fit(&map, &md, 0, pos, PI_F, m, head) == G3O_FIT_OK && head[1] > 10.0f + 0.05f);
    apply(m, (float[]){ 3.0f, 0, -3.0f }, w);
    CHECK(w[0] >= 14.1f - 1e-3f && w[0] < 14.13f);
    /* nearer the west kerb: the pole goes west (x 9.9 at most), the heads a hair west of pos */
    pos[0] = 11.2f;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_OK);
    apply(m, (float[]){ 3.0f, 0, -3.0f }, w);
    CHECK(w[0] <= 9.9f + 1e-3f && w[0] > 9.87f && NEAR(w[1], 10.0f));
    /* over the pavement: the heads at pos itself; of the two ways the arm can run (a tie), toward the driver's right
     * (facing north: the driver looks south, his right is west), so the pole stands east */
    pos[0] = 20.5f;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_OK);
    apply(m, (float[]){ 3.0f, 0, -3.0f }, w);
    CHECK(NEAR(w[0], 20.5f + arm) && NEAR(w[1], 10.0f));
    apply(m, (float[]){ -3.7f, 0.1f, 2.8f }, w);
    CHECK(NEAR(w[0], 20.5f) && NEAR(w[1], 10.0f));
    /* a median: the signal at its north edge facing west (the driver's right is south): the pole on the median, its
     * heads as near as can be */
    {
        int fld[1] = { 0 };
        road_plate(9);                                   /* road x 10..18 */
        fld[0] = FIELD;
        for (int x = 5; x <= 30; x++) column(x, 15, 1, fld);   /* a field across it at y 15 */
        float p2[3] = { 14.0f, 15.0f, 3.0f };
        CHECK(g3o_signal_fit(&map, &md, 0, p2, 3 * PI_F / 2, m, head) == G3O_FIT_OK);
        apply(m, (float[]){ 3.0f, 0, -3.0f }, w);
        CHECK(NEAR(w[0], 14.0f) && w[1] > 15.1f - 1e-3f && w[1] < 15.9f + 1e-3f);   /* on the median, off its kerbs */
        apply(m, (float[]){ -3.7f, 0.1f, 2.8f }, w);
        CHECK(fabsf(w[1] - 15.0f) <= 1.0f && w[1] < 15.0f);                       /* reaching north, as near as it can */
    }
    /* refused: a road too wide for the arm (heads more than a block off), too high, no pavement across the facing */
    road_plate(9);
    pos[0] = 14.0f;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_REACH);
    road_plate(4);
    pos[0] = 12.3f, pos[2] = 4.5f;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_HEIGHT);
    pos[2] = 3.0f;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, PI_F / 2, m, head) == G3O_FIT_REACH);  /* facing east: the road both ways */
    CHECK(g3o_signal_fit(NULL, &md, 0, pos, 0.0f, m, head) == G3O_FIT_NOMODEL &&
          g3o_signal_fit(&map, NULL, 0, pos, 0.0f, m, head) == G3O_FIT_NOMODEL);
    md.nlights = 0;
    CHECK(g3o_signal_fit(&map, &md, 0, pos, 0.0f, m, head) == G3O_FIT_NOMODEL);
    CHECK(!strcmp(g3o_fit_reason(G3O_FIT_REACH), "reach") && !strcmp(g3o_fit_reason(99), "?"));
}

/* GTA2's lamp-bar frame to the lamp it lights: 549 red the top, 551 amber the middle, 550 green the bottom */
static void test_signal_lamp_of_frame(void)
{
    CHECK(g3o_signal_lamp_of_frame(549) == G3O_LAMP_TOP);
    CHECK(g3o_signal_lamp_of_frame(551) == G3O_LAMP_MIDDLE);
    CHECK(g3o_signal_lamp_of_frame(550) == G3O_LAMP_BOTTOM);
    CHECK(g3o_signal_lamp_of_frame(548) == -1 && g3o_signal_lamp_of_frame(552) == -1 && g3o_signal_lamp_of_frame(0) == -1 &&
          g3o_signal_lamp_of_frame(-1) == -1);
}

/* trafficlight1's six lights, as the cache has them: three a head, one above another (z 3.161, 2.829, 2.483), the
 * heads at y 0.769 (facing +Y) and -0.419 (facing -Y), listed out of order */
static g3o_light_t sig6_lights[6];
static void test_signal_lamp(void)
{
    g3o_model_t md = signal_model();
    static const float L[6][3] = { { -3.684f, 0.769f, 2.829f }, { -3.684f, 0.769f, 2.483f }, { -3.715f, -0.419f, 3.161f },
                                   { -3.715f, -0.419f, 2.829f }, { -3.715f, -0.419f, 2.483f }, { -3.684f, 0.769f, 3.161f } };
    static const float Z[3] = { 3.161f, 2.829f, 2.483f };         /* top, middle, bottom */
    const float r = 0.45f * (3.161f - 2.483f) / 2 * S;            /* the lens: 0.45 of the lamps' spacing */
    float m[12], head[3], out[12], c[3], w[3], d[3], pos[3] = { 12.3f, 10.0f, 3.0f };
    memset(sig6_lights, 0, sizeof sig6_lights);
    for (int k = 0; k < 6; k++) memcpy(sig6_lights[k].pos, L[k], sizeof L[k]);
    md.nlights = 6, md.lights = sig6_lights;
    road_plate(4);
    for (int south = 0; south < 2; south++) {
        float h = south ? PI_F : 0.0f, f[2] = { sinf(h), -cosf(h) };
        CHECK(g3o_signal_fit(&map, &md, 0, pos, h, m, head) == G3O_FIT_OK);
        for (int lamp = 0; lamp < 3; lamp++) {
            /* the lamp: the light at its height on the head facing the signal's way (the heads face outward: the one
             * north of the arm faces north, the smaller world y) */
            float q[3] = { -3.684f, 0.769f, Z[lamp] }, q2[3] = { -3.715f, -0.419f, Z[lamp] }, w2[3];
            apply(m, q, w), apply(m, q2, w2);
            if (south ? w2[1] > w[1] : w2[1] < w[1]) memcpy(w, w2, sizeof w);
            CHECK(south ? w[1] > 10.0f : w[1] < 10.0f);
            CHECK(g3o_signal_lamp(&md, m, h, lamp, out) == 1);
            apply(out, (float[]){ 0, 0, 0 }, c);
            CHECK(fabsf(c[0] - (w[0] + 0.01f * f[0])) < 1e-4f && fabsf(c[1] - (w[1] + 0.01f * f[1])) < 1e-4f && NEAR(c[2], w[2]));
            apply(out, (float[]){ 1, 0, 0 }, d);                 /* across: horizontal, square to the facing, r long */
            for (int j = 0; j < 3; j++) d[j] -= c[j];
            CHECK(NEAR(d[2], 0) && fabsf(d[0] * f[0] + d[1] * f[1]) < 1e-5f && fabsf(hypotf(d[0], d[1]) - r) < 1e-5f);
            apply(out, (float[]){ 0, 0, 1 }, d);                 /* up: r */
            CHECK(NEAR(d[0], c[0]) && NEAR(d[1], c[1]) && fabsf(d[2] - c[2] - r) < 1e-5f);
            apply(out, (float[]){ 0, 1, 0 }, d);                 /* the disc's normal: the facing */
            for (int j = 0; j < 3; j++) d[j] -= c[j];
            CHECK(d[0] * f[0] + d[1] * f[1] > 0 && NEAR(d[2], 0));
        }
        CHECK(g3o_signal_lamp(&md, m, h, 3, out) == 0 && g3o_signal_lamp(&md, m, h, -1, out) == 0);
    }
    /* no lamp: a head with one light (the 2-light model), or none */
    {
        g3o_model_t m2 = signal_model();
        CHECK(g3o_signal_fit(&map, &m2, 0, pos, 0.0f, m, head) == G3O_FIT_OK);
        CHECK(g3o_signal_lamp(&m2, m, 0.0f, G3O_LAMP_TOP, out) == 0);
        CHECK(g3o_signal_lamp(NULL, m, 0.0f, G3O_LAMP_TOP, out) == 0);
    }
}

/* Task 10 fix round 1, the owner's "bigger": a pickup scaled so that its box's longer horizontal side is as long as
 * the longer side of the GTA2 image it replaces (the card as drawn), uniformly; the scale reaches the matrix and so
 * the shadow's footprint. */
static void test_spin_scale(void)
{
    g3o_model_t md = box_model();                        /* x 2 units, y 5: the footprint's longer side 5 units */
    g3o_pose_t p;
    float m[12], w[3], c[2], z, h, half[2], k;
    const float pos[3] = { 40.25f, 60.5f, 2.0f };
    k = g3o_spin_scale(&md, 0.5f, 0.3f);
    CHECK(fabsf(k - 0.5f / (5.0f * S)) < 1e-4f);
    CHECK(fabsf(g3o_spin_scale(&md, 0.3f, 0.75f) - 0.75f / (5.0f * S)) < 1e-4f);   /* the image's longer side, either */
    CHECK(g3o_spin_scale(NULL, 0.5f, 0.5f) == 1.0f && g3o_spin_scale(&md, 0, 0.5f) == 1.0f &&
          g3o_spin_scale(&md, 0.5f, -1.0f) == 1.0f && g3o_spin_scale(&md, NAN, 0.5f) == 1.0f);
    {
        g3o_model_t flat = box_model();
        flat.bbox_max[0] = flat.bbox_min[0], flat.bbox_max[1] = flat.bbox_min[1];
        CHECK(g3o_spin_scale(&flat, 0.5f, 0.5f) == 1.0f);
    }
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, &p) == 1 && p.scale == 1.0f);
    memset(&p, 0, sizeof p);
    p.model = &md, p.scale = k;
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 0, 0, -0.5f }, w);                                         /* the bottom still on pos */
    CHECK(NEAR(w[0], 40.25f) && NEAR(w[1], 60.5f) && NEAR(w[2], 2.0f));
    apply(m, (float[]){ 0, 1, -0.5f }, w);
    CHECK(NEAR(w[1], 60.5f - S * k));
    g3o_object_footprint(&md, m, 1.0f, 0.0f, c, &z, &h, half);
    CHECK(fabsf(2 * half[0] - 0.5f) < 1e-4f && fabsf(2 * half[1] - 0.2f) < 1e-4f);   /* 5 x 2 units to 0.5 x 0.2 */
    p.scale = 0;                                                                   /* 0: as 1 */
    g3o_object_matrix(&p, pos, 0.0f, m);
    apply(m, (float[]){ 0, 1, -0.5f }, w);
    CHECK(NEAR(w[1], 60.5f - S));
}

/* The owner's "lit": a pickup's fixed light of its own in place of the prelight and the lid; every other object
 * keeps the cars' rule (prelight + ambient, times the lid's shade). */
static void test_pickup_light(void)
{
    g3o_pose_t p;
    g3o_lit_t l;
    memset(&p, 0, sizeof p);
    p.spin = 1;
    l = g3o_object_lit(&p, 0.55f, NULL);
    CHECK(l.self == G3O_PICKUP_LIGHT && l.ambient == 0);
    CHECK(NEAR(g3o_lit_value(l, 0, 0.0f, 0.2f), G3O_PICKUP_LIGHT) && NEAR(g3o_lit_value(l, 2, 0.8f, 1.0f), G3O_PICKUP_LIGHT));
    CHECK(G3O_PICKUP_LIGHT > 0.55f);                     /* brighter than a model with no prelight under a full lid */
    p.spin = 0;                                          /* not a pickup: unchanged */
    l = g3o_object_lit(&p, 0.55f, NULL);
    CHECK(l.self == 0 && l.ambient == 0.55f);
    CHECK(NEAR(g3o_lit_value(l, 0, 0.3f, 0.5f), (0.3f + 0.55f) * 0.5f) && NEAR(g3o_lit_value(l, 1, 0.0f, 0.2f), 0.55f * 0.2f));
    p.signal = 1;
    CHECK(g3o_object_lit(&p, 0.55f, NULL).self == 0);
    CHECK(g3o_object_lit(NULL, 0.55f, NULL).self == 0 && g3o_object_lit(NULL, 0.55f, NULL).ambient == 0.55f);
}

/* The final review's I1: a pickup's card is one of 8 frames of a spin in its plane, so its longer side swings between
 * the upright/across frames and the diagonal ones. The scale its model takes is steady once the kind has turned once:
 * the largest card seen for the kind, whatever frame it was first seen at. */
static void test_spin_steady(void)
{
    g3o_model_t md = box_model();                        /* the footprint's longer side 5 units */
    static g3o_spin_sizes_t sz;
    /* a 55 x 14 px pistol (GTA2's frames, 64 px a block) turned 0, 45, 90, ... 315 degrees: its card's bounding box */
    float w[8], h[8], first = 0, k;
    for (int f = 0; f < 8; f++) {
        float a = (float)f * PI_F / 4, c = fabsf(cosf(a)), s2 = fabsf(sinf(a));
        w[f] = (55 * c + 14 * s2) / 64.0f, h[f] = (55 * s2 + 14 * c) / 64.0f;
    }
    CHECK(fmaxf(w[1], h[1]) < 0.9f * fmaxf(w[0], h[0]));  /* the swing the review measured: the diagonal frame ~11% less */
    g3o_spin_sizes_clear(&sz);
    for (int t = 0; t < 24; t++) {                       /* three turns, starting at a diagonal frame */
        int f = (t + 1) % 8;
        float side = g3o_spin_side(&sz, 200, w[f], h[f]);
        k = g3o_spin_scale(&md, side, side);
        if (t == 8) first = k;
        if (t >= 8) CHECK(k == first);                   /* steady from the second turn on (already from the first upright frame) */
    }
    CHECK(NEAR(first, (55.0f / 64.0f) / (5.0f * S)));      /* the largest card: the upright frame's 55 px */
    CHECK(NEAR(g3o_spin_side(&sz, 200, w[1], h[1]), 55.0f / 64.0f));   /* a diagonal frame keeps it */
    CHECK(NEAR(g3o_spin_side(&sz, 201, w[1], h[1]), fmaxf(w[1], h[1])));   /* another kind: its own */
    CHECK(NEAR(g3o_spin_side(&sz, 200, 0, 0.5f), 55.0f / 64.0f));   /* no card this frame: the kind's size as it is */
    CHECK(g3o_spin_side(&sz, 202, -1, 0.5f) == 0);       /* none, and none seen */
    CHECK(NEAR(g3o_spin_side(&sz, G3O_KINDS, 0.3f, 0.2f), 0.3f) && NEAR(g3o_spin_side(&sz, -1, 0.3f, 0.2f), 0.3f));
    CHECK(NEAR(g3o_spin_side(&sz, G3O_KINDS, 0.1f, 0.1f), 0.1f));   /* outside the kinds: kept nowhere */
    g3o_spin_sizes_clear(&sz);                           /* a new level: grown again from the frame seen */
    CHECK(NEAR(g3o_spin_side(&sz, 200, w[1], h[1]), fmaxf(w[1], h[1])));
    CHECK(g3o_spin_side(NULL, 200, 0.3f, 0.2f) == 0.3f);  /* no sizes: this frame's */
}

/* The final review's I2: an object whose atomic has no prelight (the converter's black fill: the car mine, kind 10)
 * is lit as GTA2 lit the card it replaces (the sprite's shade), not by the cars' rule on a black prelight; one with a
 * prelight keeps the rule, a pickup its own light. */
static void test_unlit_object(void)
{
    g3o_vertex_t v[3];
    g3o_atomic_t a;
    g3o_model_t md = box_model();
    g3o_cache_t c;
    g3o_pose_t p;
    g3o_lit_t l;
    const float card[3] = { 0.40f, 0.45f, 0.50f };
    memset(v, 0, sizeof v), memset(&a, 0, sizeof a);
    for (int i = 0; i < 3; i++) v[i].prelight[3] = 255; /* the converter's fill: 0 0 0 255 */
    a.verts = v, a.nverts = 3;
    CHECK(g3o_atomic_prelit(&a) == 0);
    v[2].prelight[1] = 1;                                /* one channel of one vertex lit: a prelight */
    CHECK(g3o_atomic_prelit(&a) == 1);
    a.nverts = 0;
    CHECK(g3o_atomic_prelit(&a) == 0 && g3o_atomic_prelit(NULL) == 0);
    for (uint32_t m = 0; m < cache.nmodels; m++)         /* the fixture's models all carry a prelight, read so */
        for (uint32_t k = 0; k < cache.models[m].natomics; k++) CHECK(cache.models[m].atomics[k].prelit == 1);
    /* the pose says so: a cache whose testcone has no prelight */
    strcpy(md.name, "testcone");
    md.natomics = 1, md.whole = 0, md.atomics[0].prelit = 0;
    memset(&c, 0, sizeof c);
    c.nmodels = 1, c.models = &md;
    CHECK(g3o_object_pose(&table, &c, 3, 0.0f, &p) == 1 && p.unlit == 1);
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, &p) == 1 && p.unlit == 0);
    /* lit by the card: the fixed light 1 times the card's colour, no ambient, no lid */
    memset(&p, 0, sizeof p);
    p.unlit = 1;
    l = g3o_object_lit(&p, 0.55f, card);
    CHECK(l.self == 1.0f && l.ambient == 0);
    for (int k = 0; k < 3; k++) CHECK(NEAR(g3o_lit_value(l, k, 0.0f, 0.2f), card[k]) && NEAR(g3o_lit_value(l, k, 0.0f, 1.0f), card[k]));
    CHECK(g3o_object_lit(&p, 0.55f, NULL).self == 0 && g3o_object_lit(&p, 0.55f, NULL).ambient == 0.55f);   /* no card */
    CHECK(g3o_object_lit(&p, 0.55f, (float[]){ NAN, 0.5f, 0.5f }).self == 0);
    l = g3o_object_lit(&p, 0.55f, (float[]){ 1.5f, -0.5f, 0.5f });   /* clamped to 0..1 */
    CHECK(NEAR(l.rgb[0], 1.0f) && NEAR(l.rgb[1], 0.0f) && NEAR(l.rgb[2], 0.5f));
    p.spin = 1;                                          /* a pickup with no prelight: its own light, white */
    l = g3o_object_lit(&p, 0.55f, card);
    CHECK(l.self == G3O_PICKUP_LIGHT && NEAR(l.rgb[0], 1) && NEAR(l.rgb[1], 1) && NEAR(l.rgb[2], 1));
    p.spin = 0, p.unlit = 0;                             /* a prelight: the rule, the card unused */
    l = g3o_object_lit(&p, 0.55f, card);
    CHECK(l.self == 0 && l.ambient == 0.55f && NEAR(g3o_lit_value(l, 0, 0.3f, 0.5f), (0.3f + 0.55f) * 0.5f));
}

/* The owner's "3D pendurado": past the reach, the heads hang at GTA2's housing itself, turned as the fit turns them
 * for a tie (the arm toward the driver's right), the head facing the signal's way lit as usual; no map needed. */
static void test_signal_hang(void)
{
    g3o_model_t md = signal_model();
    static const float L[6][3] = { { -3.684f, 0.769f, 2.829f }, { -3.684f, 0.769f, 2.483f }, { -3.715f, -0.419f, 3.161f },
                                   { -3.715f, -0.419f, 2.829f }, { -3.715f, -0.419f, 2.483f }, { -3.684f, 0.769f, 3.161f } };
    float m[12], head[3], out[12], w[3], mid[3] = { 0, 0, 0 }, pos[3] = { 14.0f, 10.0f, 4.0f };
    memset(sig6_lights, 0, sizeof sig6_lights);
    for (int k = 0; k < 6; k++) {
        memcpy(sig6_lights[k].pos, L[k], sizeof L[k]);
        for (int j = 0; j < 3; j++) mid[j] += L[k][j] / 6;
    }
    md.nlights = 6, md.lights = sig6_lights;
    for (int south = 0; south < 2; south++) {
        float hd = south ? PI_F : 0.0f;
        CHECK(g3o_signal_hang(&md, 0, pos, hd, m, head) == G3O_FIT_OK);
        apply(m, mid, w);                                /* the lights' middle on GTA2's housing */
        CHECK(NEAR(w[0], 14.0f) && NEAR(w[1], 10.0f) && NEAR(w[2], 4.0f));
        CHECK(south ? head[1] > 10.0f + 0.05f : head[1] < 10.0f - 0.05f);   /* the head facing its way */
        CHECK(fabsf(head[0] - 14.0f) < 0.01f && fabsf(head[2] - 4.0f) < 0.01f);
        apply(m, (float[]){ 3.0f, 0, -3.0f }, w);        /* where the pole would be: the arm toward the driver's right */
        CHECK(south ? w[0] < 14.0f - 1.0f : w[0] > 14.0f + 1.0f);
        CHECK(NEAR(m[10], S));                           /* GTA III's size, upright */
        for (int lamp = 0; lamp < 3; lamp++) CHECK(g3o_signal_lamp(&md, m, hd, lamp, out) == 1);
    }
    CHECK(g3o_signal_hang(NULL, 0, pos, 0.0f, m, head) == G3O_FIT_NOMODEL);
    CHECK(g3o_signal_hang(&md, 3, pos, 0.0f, m, head) == G3O_FIT_NOMODEL);
    md.nlights = 0;
    CHECK(g3o_signal_hang(&md, 0, pos, 0.0f, m, head) == G3O_FIT_NOMODEL);
}

/* A traffic light's heads, arm and pole in two subs (test_head_tris, test_head_box). */
static void heads_model(g3o_model_t *mdp)
{
    static g3o_vertex_t v[9];
    static uint16_t ix[12] = { 0, 1, 2, 2, 3, 4, 5, 6, 7, 0, 2, 8 };
    static g3c_sub_t sub[2];
    static g3o_light_t lt[2];
    g3o_model_t md;
    static const float P[9][3] = { { -3.9f, 0.9f, 2.3f }, { -3.5f, 0.9f, 2.3f }, { -3.7f, 0.9f, 3.7f },    /* a head */
                                   { 3.0f, 0.0f, 3.5f }, { 2.9f, 0.0f, 3.6f },                            /* the arm */
                                   { 2.9f, 0.0f, -3.0f }, { 3.1f, 0.0f, -3.0f }, { 3.0f, 0.0f, 3.4f },    /* the pole */
                                   { -3.8f, -0.6f, 2.5f } };                                              /* the other head */
    memset(&md, 0, sizeof md), memset(v, 0, sizeof v), memset(sub, 0, sizeof sub), memset(lt, 0, sizeof lt);
    for (int i = 0; i < 9; i++) memcpy(v[i].pos, P[i], sizeof P[i]);
    lt[0].pos[0] = -3.7f, lt[0].pos[1] = 0.77f, lt[0].pos[2] = 2.48f;
    lt[1].pos[0] = -3.7f, lt[1].pos[1] = -0.42f, lt[1].pos[2] = 3.16f;
    sub[0].first = 0, sub[0].count = 6;                  /* the head's triangle, then one from it out to the arm */
    sub[1].first = 6, sub[1].count = 6;                  /* the pole's, then the other head's */
    md.natomics = 1, md.damaged = -1, md.nlights = 2, md.lights = lt;
    md.atomics[0].nverts = 9, md.atomics[0].verts = v, md.atomics[0].nidx = 12, md.atomics[0].idx = ix;
    md.atomics[0].nsub = 2, md.atomics[0].subs = sub;
    *mdp = md;
}

/* The heads alone: the triangles within the lights' box grown by G3O_HEAD_GROW, sub by sub; the arm's and the pole's
 * left out. */
static void test_head_tris(void)
{
    g3o_model_t md;
    uint32_t out[12], first[2], count[2];
    heads_model(&md);
    CHECK(g3o_head_tris(&md, 0, out, 12, first, count) == 6);
    CHECK(out[0] == 0 && out[1] == 1 && out[2] == 2 && first[0] == 0 && count[0] == 3);
    CHECK(out[3] == 0 && out[4] == 2 && out[5] == 8 && first[1] == 3 && count[1] == 3);
    CHECK(g3o_head_tris(&md, 0, out, 5, first, count) == 0);    /* too small */
    CHECK(g3o_head_tris(&md, 1, out, 12, first, count) == 0);   /* no such atomic */
    md.nlights = 0;
    CHECK(g3o_head_tris(&md, 0, out, 12, first, count) == 0);
    CHECK(G3O_HEAD_GROW == 0.6f);
}

/* ---- Task 11: the hung lamps ------------------------------------------------ */

/* A lamp by hand: a light at (2, 0, 5); a head triangle round it, (2 -+ half, -0.1, 4.9) and (2, 0.1, 5.3); an arm
 * (0, 0, 5), (2, 0, 5), (1, 0, 5.1); a pole quad at x -0.1..0.1, z -3..5. Its light 8 units (1.5104 blocks) over its
 * foot, its head's top 0.3 unit (0.05664 block) over its light. headlamp's half is 0.2 (its box (-0.1, -0.1, -3) to
 * (2.2, 0.1, 5.3)); widehead's 0.53, a head 0.2 block long that crosses a wall by 0.1 from a block's edge. */
static g3o_vertex_t hl_verts[2][10];
static uint16_t hl_idx[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 6, 8, 9 };
static g3c_sub_t hl_sub[1];
static g3o_light_t hl_light[1];
static g3o_model_t headlamp, hl_models[3];
static g3o_cache_t hl_cache;
static g3o_table_t hl_table;

static void hang_model(g3o_model_t *m, const char *name, float half, g3o_vertex_t *v)
{
    const float pts[10][3] = { { 2 - half, -0.1f, 4.9f }, { 2 + half, -0.1f, 4.9f }, { 2.0f, 0.1f, 5.3f },      /* the head */
                               { 0, 0, 5 }, { 2, 0, 5 }, { 1, 0, 5.1f },                                           /* the arm */
                               { -0.1f, 0, -3 }, { 0.1f, 0, -3 }, { 0.1f, 0, 5 }, { -0.1f, 0, 5 } };               /* the pole */
    memset(m, 0, sizeof *m), memset(v, 0, 10 * sizeof *v);
    for (int i = 0; i < 10; i++) memcpy(v[i].pos, pts[i], sizeof pts[i]), memset(v[i].prelight, 128, 4);
    strcpy(m->name, name);
    m->bbox_min[0] = -0.1f, m->bbox_min[1] = -0.1f, m->bbox_min[2] = -3;
    m->bbox_max[0] = 2 + half, m->bbox_max[1] = 0.1f, m->bbox_max[2] = 5.3f;
    hl_sub[0].first = 0, hl_sub[0].count = 12, hl_sub[0].tex = G3C_NO_TEXTURE, memset(hl_sub[0].rgba, 255, 4);
    hl_light[0] = (g3o_light_t){ { 2, 0, 5 }, { 255, 255, 255, 255 }, 1, 1, 0 };
    m->nlights = 1, m->lights = hl_light;
    m->natomics = 1, m->whole = 0, m->damaged = -1;
    m->atomics[0].nverts = 10, m->atomics[0].verts = v, m->atomics[0].nidx = 12, m->atomics[0].idx = hl_idx;
    m->atomics[0].nsub = 1, m->atomics[0].subs = hl_sub, m->atomics[0].prelit = 1;
}

static const char *const HANG_TABLE =
    "tile wil 737 one headlamp lamp at 0.80 0.30 pole 0.40 0.90\n"
    "tile wil 750 one headlamp lamp at 0.50 0.80 pole 0.50 1.1776 below 757,97\n"         /* the arm 0.3776: Q = P */
    "tile wil 761 one headlamp lamp at 0.50 0.50 pole 0.50 2.00\n"                        /* Q 1.12 from P: reach */
    "tile wil 203 pair headlamp lamp at 0.82 0.30 pole 0.90 0.05\n"
    "tile wil 740 one headlamp lamp at 0.80 0.30 pole 0.40 0.90 heads 0.30 0.79 0.70 0.79\n"
    "tile wil 741 one testlamp lamp at 0.80 0.30 pole 0.40 0.90\n"                        /* no head */
    "tile wil 742 one widehead lamp at 0.00 0.50 pole 1.00 0.50\n"                        /* its head on the west edge */
    "tile wil 743 one nonesuch lamp at 0.80 0.30 pole 0.40 0.90\n"
    "tile wil 744 one widehead lamp at 0.05 0.50 pole -0.50 0.50\n"                       /* its origin across x 12 from its head */
    "tile wil 600 one headlamp lamp at 0.5 0.79 pole 0.5 1.5 below 601\n"                 /* Task 12: the lamps on solid blocks */
    "tile wil 610 one headlamp lamp at 0.5 0.79 pole 0.5 1.5 below 601 heads 0.30 0.79 0.70 0.79\n"
    "tile wil 620 one testlamp lamp at 0.5 0.79 pole 0.5 1.5 below 601\n"
    "tile wil 621 one nonesuch lamp at 0.5 0.79 pole 0.5 1.5 below 601\n";

static void hang_init(void)
{
    char why[256], path[1100];
    hang_model(&headlamp, "headlamp", 0.2f, hl_verts[0]);
    hl_models[0] = headlamp;
    hang_model(&hl_models[1], "widehead", 0.53f, hl_verts[1]);
    hl_models[2] = *g3o_model(&cache, "testlamp");
    hl_models[2].shared = 1;
    memset(&hl_cache, 0, sizeof hl_cache);
    hl_cache.nmodels = 3, hl_cache.models = hl_models;
    snprintf(path, sizeof path, "%s.hang.txt", fix);
    write_text(path, HANG_TABLE);
    if (g3o_table_load(&hl_table, path, why, sizeof why)) { printf("FAIL the hang table: %s\n", why); exit(1); }
}

static int hang_place(g3o_place_t *p, uint32_t cap)
{
    CHECK(g3o_place_init(p, cap) == 0);
    return g3o_place_map(p, &map, &hl_table, "wil", &hl_cache);
}

static uint32_t count_skips(const g3o_place_t *p)
{
    uint32_t n = 0;
    for (size_t i = 0; i < 256 * 256 * 8; i++) n += (uint32_t)__builtin_popcount(p->skip[i]);
    return n;
}

/* a hung head's light (model (2, 0, 5)) and the top of its head (model (2, 0.1, 5.3)) in the world */
static void hung_points(const g3o_inst_t *in, float light[3], float top[3])
{
    apply(in->m, (float[3]){ 2, 0, 5 }, light);
    apply(in->m, (float[3]){ 2.0f, 0.1f, 5.3f }, top);
}

#define LIGHT2 (2u << 10)                                   /* a lid word's light level 2 (bits 10-11) */

static void check_hung_one(const g3o_place_t *p, int n, uint32_t reason, int x, int y, int z, unsigned word, float u, float v)
{
    CHECK(n == 1 && reason == 1 && p->placed == 0 && p->hung == 1 && p->hung_heads == 1 && p->n == 1 && p->hung_nocol == 0);
    CHECK(count_skips(p) == 1 && g3o_skip((void *)p, x, y, z, V3D_LID));
    if (p->n == 1) {
        const g3o_inst_t *in = &p->inst[0];
        float A[2], l[3], t[3];
        CHECK(in->hung == 1 && in->light == (word >> 10 & 3) && in->model == g3o_model(&hl_cache, "headlamp") && in->atomic == 0);
        CHECK(tile_point_world(x, y, z, u, v, A));
        hung_points(in, l, t);
        CHECK(NEAR(l[0], A[0]) && NEAR(l[1], A[1]));          /* the light on the tile's lamp point */
        CHECK(NEAR(t[2], (float)z + 1));                       /* the head's top on the lid's surface */
        CHECK(NEAR(l[2], (float)z + 1 - 0.3f * S));
    }
}

/* The maps of test_place_hang_reasons, one a refusal of the fit (k 0..HANG_REASONS - 1): the lamp's place (x, y, z),
 * its lid word and its at point. */
#define HANG_REASONS 7
static void reason_map(int k, int *x, int *y, int *z, unsigned *word, float at[2])
{
    int col[4];
    const unsigned W750 = 750u | LIGHT2;
    plate_init();
    *x = 10, *y = 10, *z = 1, *word = W750, at[0] = 0.50f, at[1] = 0.80f;
    switch (k) {
    case 0:                                                 /* road under the foot (750's pole is in the column south of the lamp) */
        col[0] = ROAD, column(10, 11, 1, col);
        break;
    case 1:                                                 /* a solid block between the ground and the lid at the foot */
        *z = 2;
        col[0] = FIELD, col[1] = 0, col[2] = FIELD, column(10, 11, 3, col);
        break;
    case 2:                                                 /* off the map */
        *y = 255;
        break;
    case 3:                                                 /* no ground at the foot */
        column(10, 11, 0, col);
        break;
    case 4:                                                 /* height: three levels up */
        *z = 3, *word = 737u | LIGHT2, at[0] = 0.80f, at[1] = 0.30f;
        break;
    case 5:                                                 /* reach: Q 1.12 blocks from P */
        *word = 761u | LIGHT2, at[0] = 0.50f, at[1] = 0.50f;
        break;
    default:                                                /* a wall the standing model's arm goes through (the pole */
        *z = 2;                                             /* column's top side, on y 11, at the arm's level 2) while its */
        col[0] = FIELD, col[1] = 0, col[2] = blk(0, 0, 5, 0, 0, 0), column(10, 11, 3, col);   /* head, 0.16 block short of y 11, stays clear */
        break;
    }
    float_at(*x, *y, *z, *word);
}

/* Every refusal of the fit hangs the head: its counter 1, nothing standing, the lamp's lid alone hidden, the instance's
 * light the lid's own (level 2 here). */
static void test_place_hang_reasons(void)
{
    for (int k = 0; k < HANG_REASONS; k++) {
        g3o_place_t p;
        int n, x, y, z;
        unsigned word;
        float at[2];
        reason_map(k, &x, &y, &z, &word, at);
        n = hang_place(&p, 16);
        uint32_t reason = k == 0 ? p.road : k == 1 ? p.solid : k == 2 ? p.offmap : k == 3 ? p.noground : k == 4 ? p.height
                        : k == 5 ? p.reach : p.wall;
        check_hung_one(&p, n, reason, x, y, z, word, at[0], at[1]);
        if (k == 4 && p.n == 1) {                           /* the light 0.05664 under the lid's surface, 4 */
            float l[3], t[3];
            hung_points(&p.inst[0], l, t);
            CHECK(NEAR(l[2], 3.94336f) && NEAR(t[2], 4.0f));
        }
        g3o_place_free(&p);
    }
}

/* The hung head turns as the standing lamp does: the same turn at level 3 (height) as at level 1 (standing), for every
 * rotation and flip; its arm along (at - pole). */
static void test_place_hang_facing(void)
{
    const g3o_tile_rule_t *r = g3o_tile_rule(&hl_table, "wil", 750);
    for (int rot = 0; rot < 4; rot++)
        for (int flip = 0; flip < 2; flip++) {
            g3o_place_t p;
            unsigned word = 750u | (unsigned)flip << 13 | (unsigned)rot << 14;
            float ms[12] = { 0 }, A[2], P[2], o[3], l[3], t[3];
            int n;
            plate_init();
            float_at(12, 12, 1, word);
            n = hang_place(&p, 8);
            CHECK(n == 1 && p.placed == 1 && p.hung == 0);
            if (n == 1) memcpy(ms, p.inst[0].m, sizeof ms);
            g3o_place_free(&p);
            plate_init();
            float_at(12, 12, 3, word);
            n = hang_place(&p, 8);
            CHECK(n == 1 && p.hung == 1 && p.height == 1);
            if (n == 1) {
                const float *m = p.inst[0].m;
                CHECK(fabsf(m[0] - ms[0]) < 1e-6f && fabsf(m[1] - ms[1]) < 1e-6f && fabsf(m[4] - ms[4]) < 1e-6f && fabsf(m[5] - ms[5]) < 1e-6f);
                CHECK(tile_point_world(12, 12, 3, r->at[0], r->at[1], A) && tile_point_world(12, 12, 3, r->pole[0], r->pole[1], P));
                apply(m, (float[3]){ 0, 0, 0 }, o);
                hung_points(&p.inst[0], l, t);
                CHECK(NEAR(l[0], A[0]) && NEAR(l[1], A[1]));
                CHECK((l[0] - o[0]) * (A[0] - P[0]) + (l[1] - o[1]) * (A[1] - P[1]) > 0);   /* away from the pole */
                CHECK(fabsf((l[0] - o[0]) * (A[1] - P[1]) - (l[1] - o[1]) * (A[0] - P[0])) < 1e-4f);
            }
            g3o_place_free(&p);
        }
}

/* ste 96 and bil 576: two heads on the crossbar, each on its own point, the same turn; one lid hidden. */
static void test_place_hang_two_heads(void)
{
    g3o_place_t p;
    int n;
    unsigned word = 740u | 1u << 13 | 3u << 14;
    plate_init();
    float_at(12, 12, 3, word);
    n = hang_place(&p, 8);
    CHECK(n == 2 && p.hung == 1 && p.hung_heads == 2 && p.placed == 0 && p.height == 1);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 2) {
        float A[2], l[3], t[3];
        CHECK(p.inst[0].hung && p.inst[1].hung);
        CHECK(p.inst[0].m[0] == p.inst[1].m[0] && p.inst[0].m[1] == p.inst[1].m[1] && p.inst[0].m[4] == p.inst[1].m[4]
              && p.inst[0].m[5] == p.inst[1].m[5]);
        for (int k = 0; k < 2; k++) {
            CHECK(tile_point_world(12, 12, 3, k ? 0.70f : 0.30f, 0.79f, A));
            hung_points(&p.inst[k], l, t);
            CHECK(NEAR(l[0], A[0]) && NEAR(l[1], A[1]) && NEAR(t[2], 4.0f));
        }
    }
    g3o_place_free(&p);
}

/* A pair hangs one head, its light on the mean of its two at points; both lids hidden. */
static void test_place_hang_pair(void)
{
    g3o_place_t p;
    int n;
    const g3o_tile_rule_t *r = g3o_tile_rule(&hl_table, "wil", 203);
    plate_init();
    float_at(12, 12, 3, 203);
    float_at(13, 12, 3, 203 | 1u << 13);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.hung == 1 && p.hung_heads == 1 && p.height == 1);
    CHECK(count_skips(&p) == 2 && g3o_skip(&p, 12, 12, 3, V3D_LID) && g3o_skip(&p, 13, 12, 3, V3D_LID));
    if (n == 1) {
        float A0[2], A1[2], l[3], t[3];
        CHECK(tile_point_world(12, 12, 3, r->at[0], r->at[1], A0) && tile_point_world(13, 12, 3, r->at[0], r->at[1], A1));
        hung_points(&p.inst[0], l, t);
        CHECK(NEAR(l[0], (A0[0] + A1[0]) / 2) && NEAR(l[1], (A0[1] + A1[1]) / 2) && NEAR(t[2], 4.0f));
    }
    g3o_place_free(&p);
}

/* What keeps the tile: no head triangle, the head through a wall, a full pool, no model; nothing hidden for it. */
static void test_place_hang_keep(void)
{
    g3o_place_t p;
    int n, col[5];
    plate_init();                                            /* testlamp: its light is off its geometry */
    float_at(12, 12, 3, 741);
    n = hang_place(&p, 8);
    CHECK(n == 0 && p.height == 1 && p.keep_nohead == 1 && p.hung == 0 && p.keep_wall == 0 && !any_skip(&p));
    g3o_place_free(&p);
    plate_init();                                            /* widehead on the west edge: through the next block's side */
    float_at(12, 12, 3, 742);
    col[0] = FIELD, col[1] = 0, col[2] = 0, col[3] = blk(0, 5, 0, 0, 0, 0), column(11, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 0 && p.height == 1 && p.keep_wall == 1 && p.hung == 0 && p.keep_nohead == 0 && !any_skip(&p));
    g3o_place_free(&p);
    plate_init();                                            /* the same without the wall: hung */
    float_at(12, 12, 3, 742);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.hung == 1 && p.keep_wall == 0);
    g3o_place_free(&p);
    plate_init();                                            /* a pool of 1: a standing lamp, then a tall one */
    float_at(10, 10, 1, 737);
    float_at(14, 10, 3, 737);
    n = hang_place(&p, 1);
    CHECK(n == 1 && p.placed == 1 && p.full == 1 && p.hung == 0 && p.height == 0);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 10, 10, 1, V3D_LID) && !g3o_skip(&p, 14, 10, 3, V3D_LID));
    g3o_place_free(&p);
    plate_init();                                            /* a model the cache lacks */
    float_at(12, 12, 3, 743);
    n = hang_place(&p, 8);
    CHECK(n == 0 && p.nomodel == 1 && p.hung == 0 && p.height == 0 && !any_skip(&p));
    g3o_place_free(&p);
}

/* A lamp lid over a column with no ground at all is hung, no fit judged. */
static void test_place_hang_nocol(void)
{
    g3o_place_t p;
    int n, col[4] = { 0, 0, 0, 0 };
    plate_init();
    col[3] = blk(0, 0, 0, 0, 737u | LIGHT2, 0);
    column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.hung == 1 && p.hung_heads == 1 && p.hung_nocol == 1 && p.placed == 0);
    CHECK(p.road + p.solid + p.offmap + p.noground + p.height + p.reach + p.wall + p.nomodel == 0);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 1) {
        float A[2], l[3], t[3];
        CHECK(p.inst[0].hung == 1 && p.inst[0].light == 2);
        CHECK(tile_point_world(12, 12, 3, 0.80f, 0.30f, A));
        hung_points(&p.inst[0], l, t);
        CHECK(NEAR(l[0], A[0]) && NEAR(l[1], A[1]) && NEAR(t[2], 4.0f));
    }
    g3o_place_free(&p);
}

/* Ruling L with a hung lamp: a standing and a hung lamp share GTA2's pole column (10, 11): the pole stays (pole_kept);
 * a hung lamp alone hides no pole side. */
static void test_place_hang_pole_kept(void)
{
    g3o_place_t p;
    int n, col[3];
    for (int alone = 0; alone < 2; alone++) {
        plate_init();
        if (!alone) float_at(10, 10, 2, 750);
        float_at(10, 12, 4, 750u | 2u << 14);
        col[0] = FIELD, col[1] = blk(757, 97, 0, 0, 0, 0), col[2] = 0;
        column(10, 11, 2, col);
        n = hang_place(&p, 8);
        CHECK(n == (alone ? 1 : 2) && p.hung == 1 && p.placed == (alone ? 0u : 1u) && p.pole_kept == (alone ? 0u : 1u));
        CHECK(!g3o_skip(&p, 10, 11, 1, V3D_LEFT) && !g3o_skip(&p, 10, 11, 1, V3D_RIGHT) && g3o_skip(&p, 10, 12, 4, V3D_LID));
        CHECK(count_skips(&p) == (alone ? 1u : 2u));
        g3o_place_free(&p);
    }
}

/* The standing path is unchanged by a hung neighbour: the same instance, the same count, the skips one bit apart (the
 * tall lamp's lid); every lamp group is exactly one of standing, hung, nomodel, keep_nohead, keep_wall or full. */
static void test_place_hang_standing_same(void)
{
    g3o_place_t a, b;
    int na, nb3;
    uint32_t diff = 0;
    plate_init();
    float_at(10, 10, 1, 737);
    na = hang_place(&a, 8);
    float_at(14, 10, 3, 737);
    nb3 = hang_place(&b, 8);
    CHECK(na == 1 && nb3 == 2 && a.placed == 1 && b.placed == 1 && b.hung == 1);
    CHECK(!memcmp(&a.inst[0], &b.inst[0], sizeof a.inst[0]));
    for (size_t i = 0; i < 256 * 256 * 8; i++) diff += (uint32_t)__builtin_popcount(a.skip[i] ^ b.skip[i]);
    CHECK(diff == 1 && g3o_skip(&b, 14, 10, 3, V3D_LID) && !g3o_skip(&a, 14, 10, 3, V3D_LID));
    CHECK(1 == a.placed + a.hung + a.nomodel + a.keep_nohead + a.keep_wall + a.full);
    CHECK(2 == b.placed + b.hung + b.nomodel + b.keep_nohead + b.keep_wall + b.full);
    CHECK(b.n == b.placed + b.hung_heads);
    g3o_place_free(&a);
    g3o_place_free(&b);
    /* every kind at once, in the scan's order: standing, no model, no head, through a wall, hung (two heads), and one
     * more the pool lacks */
    plate_init();
    float_at(6, 6, 1, 737);
    float_at(10, 6, 3, 743);
    float_at(12, 6, 3, 741);
    float_at(16, 6, 3, 742);
    {
        int col[4] = { FIELD, 0, 0, blk(0, 5, 0, 0, 0, 0) };
        column(15, 6, 4, col);
    }
    float_at(18, 6, 3, 740);
    float_at(22, 6, 3, 737);
    na = hang_place(&a, 3);
    CHECK(na == 3 && a.placed == 1 && a.hung == 1 && a.hung_heads == 2 && a.nomodel == 1 && a.keep_nohead == 1
          && a.keep_wall == 1 && a.full == 1);
    CHECK(6 == a.placed + a.hung + a.nomodel + a.keep_nohead + a.keep_wall + a.full && a.n == a.placed + a.hung_heads);
    g3o_place_free(&a);
}

/* Minor 3 of Task 11's review: a hung head's "past" side of a face is its light's, not its model's origin. widehead
 * (a head 0.2 block long) on wil 744 three up: its light at x 12.05, its origin 0.3776 west of it across the wall at
 * x 12 (the right side of (11, 12, 3)); the head crosses back over the wall by 0.05 only, less than G3O_THROUGH. */
static void test_through_head_side(void)
{
    g3o_place_t p;
    int n, col[4] = { 0, 0, 0, 0 };
    plate_init();
    float_at(12, 12, 3, 744);
    col[0] = FIELD, col[3] = blk(0, 5, 0, 0, 0, 0), column(11, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.height == 1 && p.hung == 1 && p.keep_wall == 0 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 1) {
        float l[3], o[3], t[3];
        hung_points(&p.inst[0], l, t);
        apply(p.inst[0].m, (float[3]){ 0, 0, 0 }, o);
        CHECK(NEAR(l[0], 12.05f) && o[0] < 12.0f);
    }
    g3o_place_free(&p);
}

/* ---- Task 12: the lamps on solid blocks, hung under the beams ---------------------------------------------------- */

#define FLAT (1u << 12)                                     /* a face word's flat bit */
#define LIGHT1 (1u << 10)

static int PAVE2;                                           /* pavement whose lid has light level 2 */

static void nf_init(void)
{
    plate_init();
    PAVE2 = blk(0, 0, 0, 0, 102u | LIGHT2, 2);
}

/* a beam's block: a flat top side and its reverse on the bottom, the lamp lid (flat, light 1) of tile t */
static int beam_blk(int t, unsigned side_flat, unsigned lid_flat)
{
    return blk(0, 0, 21u | side_flat, 21, (unsigned)t | lid_flat | LIGHT1, 0);
}

/* nf = nf_under + nf_top + nf_noroom + nf_opaque + nf_nomodel + nf_full; n = placed + hung_heads + nf_heads */
static void nf_identities(const g3o_place_t *p)
{
    CHECK(p->nf == p->nf_under + p->nf_top + p->nf_noroom + p->nf_opaque + p->nf_nomodel + p->nf_full);
    CHECK(p->n == p->placed + p->hung_heads + p->nf_heads);
}

/* the Task 11 counts are all 0 (a map of Task 12 lamps only) */
static int t11_zero(const g3o_place_t *p)
{
    return p->placed + p->road + p->solid + p->offmap + p->noground + p->height + p->nomodel + p->reach + p->wall + p->full
           + p->hung + p->hung_heads + p->hung_nocol + p->keep_nohead + p->keep_wall + p->pole_kept == 0;
}

/* One head of a Task 12 lamp at (x, y, z): hung, light lev, its light on the tile's point (u, v), its head's top at top. */
static void check_nf_head(const g3o_inst_t *in, int x, int y, int z, float u, float v, float top, int lev)
{
    float A[2], l[3], t[3];
    CHECK(in->hung == 1 && in->light == lev && in->model == g3o_model(&hl_cache, "headlamp") && in->atomic == 0);
    CHECK(tile_point_world(x, y, z, u, v, A));
    hung_points(in, l, t);
    CHECK(NEAR(l[0], A[0]) && NEAR(l[1], A[1]));
    CHECK(NEAR(t[2], top) && NEAR(l[2], top - 0.3f * S));
}

/* A beam over air: the head hangs under the block (its top at z), lit by the pavement two levels down; the lid alone is
 * hidden, the beam's sides drawn. */
static void test_nf_beam(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(600, FLAT, FLAT), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.nf == 1 && p.nf_under == 1 && p.nf_top == 0 && p.nf_heads == 1 && p.placed == 0 && p.hung == 0 && p.n == 1);
    CHECK(t11_zero(&p) && p.nf_deep == 0);
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 1) {
        float l[3], t[3];
        check_nf_head(&p.inst[0], 12, 12, 3, 0.5f, 0.79f, 3.0f, 2);
        hung_points(&p.inst[0], l, t);
        CHECK(NEAR(t[2], 3.0f) && NEAR(l[2], 2.94336f));
    }
    g3o_place_free(&p);
}

/* The same beam on a `heads` line: two heads, each light on its point, one lid hidden. */
static void test_nf_beam_two_heads(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(610, FLAT, FLAT), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 2 && p.nf == 1 && p.nf_under == 1 && p.nf_heads == 2 && p.n == 2 && t11_zero(&p));
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    for (int k = 0; k < 2 && n == 2; k++) check_nf_head(&p.inst[k], 12, 12, 3, k ? 0.70f : 0.30f, 0.79f, 3.0f, 2);
    g3o_place_free(&p);
}

/* An open lid (code 63, no side) over pavement one level down: hung under its lid (z + 1); the standing fit, which
 * would accept this place, is not tried. */
static void test_nf_open(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = 0, col[2] = PAVE2, col[3] = blk(0, 0, 0, 0, 600u | FLAT | LIGHT1, 63u << 2), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.nf == 1 && p.nf_top == 1 && p.nf_under == 0 && p.nf_heads == 1 && p.placed == 0 && t11_zero(&p));
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 1) check_nf_head(&p.inst[0], 12, 12, 3, 0.5f, 0.79f, 4.0f, 2);
    g3o_place_free(&p);
}

/* An open slope (code 41: up, lo 0, hi 1, its lid 1 - fy over the block's floor) at z 4 over three empty levels: the
 * head's top at the slope's lowest height over the head's footprint (y 0.79 + 0.03776 in the cell: 0.17224), so the
 * whole head stays under the panel. Its light finds no ground two levels down: no light pool (nf_deep). */
static void test_nf_slope(void)
{
    g3o_place_t p;
    int n, col[5] = { 0, 0, 0, 0, 0 };
    nf_init();
    col[0] = FIELD, col[4] = blk(0, 0, 0, 0, 600u | FLAT | LIGHT1, 41u << 2), column(12, 12, 5, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.nf == 1 && p.nf_top == 1 && p.nf_heads == 1 && t11_zero(&p) && p.nf_deep == 1);
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 4, V3D_LID));
    if (n == 1) {
        const g3o_inst_t *in = &p.inst[0];
        float l[3], t[3];
        CHECK(in->hung == 1 && in->light == 0);             /* the field's light, level 0 */
        hung_points(in, l, t);
        CHECK(NEAR(l[0], 12.5f) && NEAR(l[1], 12.79f) && NEAR(t[2], 4.17224f) && NEAR(l[2], 4.11560f));
        for (int i = 0; i < 3; i++) {                       /* the head triangle's three vertices */
            float w[3];
            apply(in->m, hl_verts[0][i].pos, w);
            CHECK(w[2] <= 4.0f + (1.0f - (w[1] - 12.0f)) + 1e-4f);
        }
    }
    g3o_place_free(&p);
}

/* GTA2's pole column's own top block (both drawn sides are the rule's `below` tile, more pole under it): hung under its
 * lid (z + 1); every pole side drawn, and the pole point's column keeps GTA2's pole (Ruling L). */
static void test_nf_poletop(void)
{
    g3o_place_t p;
    int n, col[4], pole;
    nf_init();
    pole = blk(601u | FLAT, 601, 0, 0, 0, 0);
    col[0] = FIELD, col[1] = pole, col[2] = pole, col[3] = blk(601u | FLAT, 601, 0, 0, 600u | FLAT | LIGHT1, 0);
    column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.nf == 1 && p.nf_top == 1 && p.nf_under == 0 && p.nf_heads == 1 && t11_zero(&p));
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    CHECK(p.pole_left[13 * 256 + 12] == 1);                 /* the pole point (0.5, 1.5) of the tile */
    if (n == 1) check_nf_head(&p.inst[0], 12, 12, 3, 0.5f, 0.79f, 4.0f, 0);
    g3o_place_free(&p);
}

/* The beam standing on pavement (no room under it): see-through (flat sides), so its head hangs under its own top. */
static void test_nf_fallback(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = 0, col[2] = PAVE2, col[3] = beam_blk(600, FLAT, FLAT), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 1 && p.nf == 1 && p.nf_under == 0 && p.nf_top == 1 && p.nf_heads == 1 && t11_zero(&p));
    nf_identities(&p);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 12, 12, 3, V3D_LID));
    if (n == 1) check_nf_head(&p.inst[0], 12, 12, 3, 0.5f, 0.79f, 4.0f, 2);
    g3o_place_free(&p);
}

/* The same block with opaque sides on pavement: no underside and no inside to hang a head in; kept. */
static void test_nf_noroom(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = 0, col[2] = PAVE2, col[3] = beam_blk(600, 0, FLAT), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 0 && p.nf == 1 && p.nf_noroom == 1 && p.nf_heads == 0 && !any_skip(&p) && t11_zero(&p));
    nf_identities(&p);
    g3o_place_free(&p);
}

/* A lamp lid with no flat bit: a real surface under the lamp; kept. */
static void test_nf_opaque(void)
{
    g3o_place_t p;
    int n, col[4];
    nf_init();
    col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(600, FLAT, 0), column(12, 12, 4, col);
    n = hang_place(&p, 8);
    CHECK(n == 0 && p.nf == 1 && p.nf_opaque == 1 && !any_skip(&p) && t11_zero(&p));
    nf_identities(&p);
    g3o_place_free(&p);
}

/* A missing model, a model with no head, a full pool: kept, nothing hidden for them. */
static void test_nf_keep(void)
{
    g3o_place_t p;
    int n, col[4];
    for (int k = 0; k < 2; k++) {
        nf_init();
        col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(k ? 620 : 621, FLAT, FLAT), column(12, 12, 4, col);
        n = hang_place(&p, 8);
        CHECK(n == 0 && p.nf == 1 && p.nf_nomodel == 1 && !any_skip(&p) && t11_zero(&p));
        nf_identities(&p);
        g3o_place_free(&p);
    }
    nf_init();                                              /* a pool of 1, its one place taken by a standing lamp */
    float_at(8, 8, 1, 737);
    col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(600, FLAT, FLAT), column(12, 12, 4, col);
    n = hang_place(&p, 1);
    CHECK(n == 1 && p.placed == 1 && p.nf == 1 && p.nf_full == 1 && p.nf_heads == 0 && p.full == 0);
    CHECK(count_skips(&p) == 1 && g3o_skip(&p, 8, 8, 1, V3D_LID) && !g3o_skip(&p, 12, 12, 3, V3D_LID));
    nf_identities(&p);
    g3o_place_free(&p);
}

/* Task 11's lamps are untouched by a Task 12 lamp: each of test_place_hang_reasons' maps with and without a beam lamp
 * gives the same instances first and the same Task 11 counts; the skips differ in the beam's lid alone. */
static void test_nf_floating_same(void)
{
    for (int k = 0; k < HANG_REASONS; k++) {
        g3o_place_t a, b;
        int na, nbm, x, y, z, col[4];
        unsigned word;
        float at[2];
        uint32_t diff = 0;
        reason_map(k, &x, &y, &z, &word, at);
        PAVE2 = blk(0, 0, 0, 0, 102u | LIGHT2, 2);
        na = hang_place(&a, 16);
        col[0] = FIELD, col[1] = PAVE2, col[2] = 0, col[3] = beam_blk(600, FLAT, FLAT), column(20, 25, 4, col);
        nbm = hang_place(&b, 16);
        CHECK(na == 1 && nbm == 2 && b.nf == 1 && b.nf_under == 1 && b.nf_heads == 1 && a.nf == 0);
        CHECK(!memcmp(a.inst, b.inst, (size_t)a.n * sizeof a.inst[0]));
        CHECK(a.placed == b.placed && a.road == b.road && a.solid == b.solid && a.offmap == b.offmap && a.noground == b.noground
              && a.height == b.height && a.nomodel == b.nomodel && a.reach == b.reach && a.wall == b.wall && a.full == b.full
              && a.pole_kept == b.pole_kept && a.hung == b.hung && a.hung_heads == b.hung_heads && a.hung_nocol == b.hung_nocol
              && a.keep_nohead == b.keep_nohead && a.keep_wall == b.keep_wall && a.patch_partial == b.patch_partial
              && a.patch_stray == b.patch_stray);
        for (size_t i = 0; i < 256 * 256 * 8; i++) diff += (uint32_t)__builtin_popcount(a.skip[i] ^ b.skip[i]);
        CHECK(diff == 1 && g3o_skip(&b, 20, 25, 3, V3D_LID) && !g3o_skip(&a, 20, 25, 3, V3D_LID));
        CHECK(1 == b.placed + b.hung + b.nomodel + b.keep_nohead + b.keep_wall + b.full);
        nf_identities(&a);
        nf_identities(&b);
        g3o_place_free(&a);
        g3o_place_free(&b);
    }
}

/* The hung matrix: the light on at, the head's top at top, GTA III's size, make_matrix's turn. */
static void test_lamp_hang(void)
{
    static const float TH[4] = { 0.0f, PI_F / 2, PI_F, 1.0f };
    float m[12], at[2] = { 12.3f, 7.6f }, l[3], t[3];
    g3o_model_t md = headlamp;
    for (int k = 0; k < 4; k++) {
        CHECK(g3o_lamp_hang(&headlamp, 0, TH[k], at, 4.0f, m) == G3O_FIT_OK);
        apply(m, (float[3]){ 2, 0, 5 }, l);
        apply(m, (float[3]){ 2.0f, 0.1f, 5.3f }, t);
        CHECK(NEAR(l[0], 12.3f) && NEAR(l[1], 7.6f) && NEAR(t[2], 4.0f) && NEAR(l[2], 3.94336f));
        CHECK(m[10] == S);
        CHECK(fabsf(m[0] - S * cosf(TH[k])) < 1e-6f && fabsf(m[1] - S * sinf(TH[k])) < 1e-6f
              && fabsf(m[4] - S * sinf(TH[k])) < 1e-6f && fabsf(m[5] + S * cosf(TH[k])) < 1e-6f);
    }
    CHECK(g3o_lamp_hang(NULL, 0, 0.0f, at, 4.0f, m) == G3O_FIT_NOMODEL);
    CHECK(g3o_lamp_hang(&headlamp, 1, 0.0f, at, 4.0f, m) == G3O_FIT_NOMODEL);
    CHECK(g3o_lamp_hang(&headlamp, -1, 0.0f, at, 4.0f, m) == G3O_FIT_NOMODEL);
    CHECK(g3o_lamp_hang(g3o_model(&cache, "testlamp"), 0, 0.0f, at, 4.0f, m) == G3O_FIT_NOMODEL);   /* no head */
    md.nlights = 0;
    CHECK(g3o_lamp_hang(&md, 0, 0.0f, at, 4.0f, m) == G3O_FIT_NOMODEL);
}

/* The head measured: its index count, as g3o_head_tris counts it, and its box. */
static void test_head_box(void)
{
    float lo[3] = { 7, 7, 7 }, hi[3] = { 7, 7, 7 };
    g3o_model_t md;
    uint32_t out[12];
    CHECK(g3o_head_box(&headlamp, 0, lo, hi) == 3);
    CHECK(NEAR(lo[0], 1.8f) && NEAR(lo[1], -0.1f) && NEAR(lo[2], 4.9f) && NEAR(hi[0], 2.2f) && NEAR(hi[1], 0.1f) && NEAR(hi[2], 5.3f));
    heads_model(&md);
    CHECK(g3o_head_box(&md, 0, lo, hi) == 6 && g3o_head_tris(&md, 0, out, 12, NULL, NULL) == 6);
    CHECK(NEAR(lo[0], -3.9f) && NEAR(lo[1], -0.6f) && NEAR(lo[2], 2.3f) && NEAR(hi[0], -3.5f) && NEAR(hi[1], 0.9f) && NEAR(hi[2], 3.7f));
    lo[0] = lo[1] = lo[2] = 7;
    CHECK(g3o_head_box(NULL, 0, lo, hi) == 0 && g3o_head_box(&md, 1, lo, hi) == 0);
    md.nlights = 0;
    CHECK(g3o_head_box(&md, 0, lo, hi) == 0);
    CHECK(lo[0] == 7 && lo[1] == 7 && lo[2] == 7);
    CHECK(g3o_head_box(g3o_model(&cache, "testlamp"), 0, lo, hi) == 0 && lo[0] == 7);
}

/* A loose object on a ramp: GTA2's z stays flat (ste's knocked cone at 2.000 on a ramp at 2.35); its foot goes to the
 * ramp's surface, never down. */
static void test_object_floor(void)
{
    int c[2];
    plate_init();                                        /* field, its top at 1 */
    c[0] = FIELD, c[1] = blk(0, 0, 0, 0, 101, 41u << 2 | 1);   /* a road ramp up north: 2 at y 12, 1 at y 13 */
    column(12, 12, 2, c);
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 12.5f, 12.5f, 1.0f }), 1.5f));
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 12.5f, 12.9f, 1.0f }), 1.1f));
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 20.5f, 20.5f, 1.0f }), 1.0f));   /* flat: GTA2's z */
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 12.5f, 12.5f, 1.7f }), 1.7f));   /* over the ramp: not lowered */
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 20.5f, 20.5f, 2.0f }), 2.0f));
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 12.5f, 12.1f, 1.0f }), 1.0f));   /* 1.9: more than half a block up */
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 2.5f, 2.5f, 1.0f }), 1.0f));     /* no ground */
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ -1.0f, 2.5f, 1.0f }), 1.0f));    /* off the map */
    CHECK(NEAR(g3o_object_floor(NULL, (float[]){ 12.5f, 12.5f, 1.0f }), 1.0f));
    /* water: a level-0 lid of ground type 3 (field) on nearly every water block of the three maps (wil 4960 of 5063,
     * ste 6204 of 6204, bil 2669 of 2691); an object sinking in it (z 0.5-1.0, a car's mine) stays sunk */
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 20.5f, 20.5f, 0.7f }), 0.7f));
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 20.5f, 20.5f, 0.55f }), 0.55f));
    c[1] = blk(0, 0, 0, 0, 102, 2);                      /* a raised flat pavement block: a kerb, a step, not a ramp */
    column(14, 14, 2, c);
    CHECK(NEAR(g3o_object_floor(&map, (float[]){ 14.5f, 14.5f, 1.7f }), 1.7f));
}

/* Stage 3: spin is the whole atomic, upright, flagged (its turn and bob are g3o_spin's); decal draws no model (it
 * needs none, like hide) and is flagged for the caller to lay the card flat. */
static void test_object_spin_decal(void)
{
    g3o_table_t t;
    g3o_pose_t o;
    char why[200], path[1100];
    const g3o_model_t *cone = g3o_model(&cache, "testcone");
    snprintf(path, sizeof path, "%s.obj3.txt", fix);
    write_text(path, "object 200 testcone spin\nobject 9 - decal\nobject 201 missingmodel spin\n");
    CHECK(g3o_table_load(&t, path, why, sizeof why) == 0);
    CHECK(g3o_object_pose(&t, &cache, 200, 0.5f, &o) == 1 && o.model == cone && o.atomic == cone->whole && o.spin && !o.decal
          && o.tilt == 0 && o.yaw == 0 && !o.hide && !o.signal);
    CHECK(g3o_object_pose(&t, &cache, 9, 0.0f, &o) == 1 && o.decal && !o.spin && !o.hide && o.model == NULL);
    CHECK(g3o_object_pose(&t, NULL, 9, 0.0f, &o) == 1 && o.decal);                 /* a decal needs no model */
    CHECK(g3o_object_pose(&t, &cache, 201, 0.0f, &o) == 0);                        /* a spin whose model is missing: the card */
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, &o) == 1 && !o.spin && !o.decal);
    g3o_table_free(&t);
}

/* The pickups' turn and bob, from the screen clock alone: a turn and a bob every G3O_SPIN_PERIOD seconds, the bob
 * G3O_SPIN_BOB high, starting from the floor. */
static void test_spin_clock(void)
{
    float yaw, lift, lo = 1e9f, hi = -1e9f;
    g3o_spin(0.0, &yaw, &lift);
    CHECK(NEAR(yaw, 0) && NEAR(lift, 0));
    g3o_spin(G3O_SPIN_PERIOD / 4.0, &yaw, &lift);
    CHECK(NEAR(yaw, PI_F / 2) && NEAR(lift, G3O_SPIN_BOB / 2));
    g3o_spin(G3O_SPIN_PERIOD / 2.0, &yaw, &lift);
    CHECK(NEAR(yaw, PI_F) && NEAR(lift, G3O_SPIN_BOB));
    g3o_spin(3.0 * G3O_SPIN_PERIOD, &yaw, &lift);
    CHECK(fabsf(remainderf(yaw, 2 * PI_F)) < 1e-3f && lift < 1e-4f);
    for (int k = 0; k < 1000; k++) {                                               /* hours in: still within the turn */
        g3o_spin(86400.0 * 3 + k * 0.0137, &yaw, &lift);
        CHECK(yaw >= 0 && yaw < 2 * PI_F + 1e-4f);
        if (lift < lo) lo = lift;
        if (lift > hi) hi = lift;
    }
    CHECK(lo >= 0 && lo < 1e-3f && hi <= G3O_SPIN_BOB + 1e-6f && hi > G3O_SPIN_BOB - 1e-3f);
    CHECK(G3O_SPIN_BOB == 0.05f);
}

static void test_object_pose_unknown(void)
{
    g3o_pose_t o;
    memset(&o, 0x5a, sizeof o);
    CHECK(g3o_object_pose(&table, &cache, 99, 0.0f, &o) == 0);                  /* no rule: the card stays */
    CHECK(g3o_object_pose(&table, &cache, 9, 0.0f, &o) == 0);                   /* a rule whose model the cache lacks */
    CHECK(g3o_object_pose(&table, NULL, 3, 0.0f, &o) == 0);                     /* no cache */
    CHECK(g3o_object_pose(NULL, &cache, 3, 0.0f, &o) == 0);
    CHECK(g3o_object_pose(&table, &cache, -1, 0.0f, &o) == 0 && g3o_object_pose(&table, &cache, 65536, 0.0f, &o) == 0);
    CHECK(g3o_object_pose(&table, &cache, 3, 0.0f, NULL) == 0);
}

/* Whether name is a line of the prop names file (lower case, '#' comments). */
static int in_propnames(const char *names_path, const char *name)
{
    char line[256];
    int found = 0;
    FILE *f = fopen(names_path, "r");
    if (!f) return 0;
    while (!found && fgets(line, sizeof line, f)) {
        char *h = strchr(line, '#');
        size_t n;
        if (h) *h = 0;
        n = strcspn(line, " \t\r\n");
        line[n] = 0;
        found = n && strcmp(line, name) == 0;
    }
    fclose(f);
    return found;
}

/* The shipped table: it parses, every model it names is one of the disc's prop names, and its lamp lines are the
 * real lamp tiles (Task 3: ste 55, 891, 892 and bil 830, 886 are overhead wires, not lamps). */
static void test_real_props_table(const char *table_file, const char *names_path)
{
    static const struct { const char *style; int tile; } wires[] = { { "ste", 55 }, { "ste", 891 }, { "ste", 892 },
                                                                     { "bil", 830 }, { "bil", 886 } };
    g3o_table_t t;
    char why[256];
    uint32_t i, lamps = 0;
    int k;
    if (g3o_table_load(&t, table_file, why, sizeof why)) {
        printf("FAIL the shipped table: %s\n", why);
        failures++;
        return;
    }
    CHECK(t.ntiles > 0);
    for (i = 0; i < t.ntiles; i++) {
        const g3o_tile_rule_t *r = &t.tiles[i];
        if (r->role == G3O_LAMP) lamps++;
        for (k = 0; k < r->nmodels; k++)
            if (!in_propnames(names_path, r->models[k])) {
                printf("FAIL tile %s %d: model %s is not in %s\n", r->style, r->tile, r->models[k], names_path);
                failures++;
            }
        for (k = 0; k < (int)(sizeof wires / sizeof wires[0]); k++)
            if (!strcmp(r->style, wires[k].style) && r->tile == wires[k].tile) {
                printf("FAIL tile %s %d is a wire, not a lamp\n", r->style, r->tile);
                failures++;
            }
    }
    CHECK(lamps > 0);
    {   /* Task 11: ste 96 and bil 576 hang two heads on the crossbar; every lamp is one of the three lamp models */
        static const char *const st[2] = { "ste", "bil" };
        static const int tl[2] = { 96, 576 };
        for (k = 0; k < 2; k++) {
            const g3o_tile_rule_t *r = g3o_tile_rule(&t, st[k], tl[k]);
            CHECK(r && r->nheads == 2);
            if (r) CHECK(r->heads[0][0] == 0.30f && r->heads[0][1] == 0.79f && r->heads[1][0] == 0.70f && r->heads[1][1] == 0.79f);
        }
        for (i = 0; i < t.ntiles; i++)
            for (k = 0; t.tiles[i].role == G3O_LAMP && k < t.tiles[i].nmodels; k++)
                if (strcmp(t.tiles[i].models[k], "lamppost1") && strcmp(t.tiles[i].models[k], "doublestreetlght1")
                    && strcmp(t.tiles[i].models[k], "streetlamp2")) {
                    printf("FAIL lamp %s %d: model %s is not a lamp model\n", t.tiles[i].style, t.tiles[i].tile, t.tiles[i].models[k]);
                    failures++;
                }
    }
    {   /* the canopies (Task 3): each style's one canopy tile is a patch of trees */
        static const struct { const char *style; int tile; } canopies[] = { { "wil", 856 }, { "ste", 526 }, { "bil", 219 } };
        for (k = 0; k < (int)(sizeof canopies / sizeof canopies[0]); k++) {
            const g3o_tile_rule_t *r = g3o_tile_rule(&t, canopies[k].style, canopies[k].tile);
            if (!r || r->group != G3O_PATCH || r->role != G3O_TRUNK) {
                printf("FAIL tile %s %d (a canopy) has no patch trunk line\n", canopies[k].style, canopies[k].tile);
                failures++;
            }
        }
    }
    for (i = 0; i < t.nobjs; i++)
        if (t.objs[i].pose != G3O_OBJ_HIDE && t.objs[i].pose != G3O_OBJ_DECAL && !in_propnames(names_path, t.objs[i].model)) {
            printf("FAIL object %d: model %s is not in %s\n", t.objs[i].gta2model, t.objs[i].model, names_path);
            failures++;
        }
    CHECK(in_propnames(names_path, "lamppost1") && !in_propnames(names_path, "lamppost"));   /* the lookup itself */
    /* stage 3: the cone's three states (Task 3's chain 3 -> 155 -> 53; the fall drawn lying, Ruling G: no fraction in
     * game), the traffic light's housing as a signal, and no line for its lamp bar (255: its card follows the housing) */
    {
        const g3o_obj_rule_t *a = g3o_obj_rule(&t, 3), *b = g3o_obj_rule(&t, 155), *c = g3o_obj_rule(&t, 53), *d = g3o_obj_rule(&t, 170);
        CHECK(a && a->pose == G3O_OBJ_WHOLE && b && b->pose == G3O_OBJ_LYING && c && c->pose == G3O_OBJ_LYING);
        CHECK(a && b && c && !strcmp(a->model, "trafficcone") && !strcmp(b->model, "trafficcone") && !strcmp(c->model, "trafficcone"));
        CHECK(d && d->pose == G3O_OBJ_SIGNAL && !strcmp(d->model, "trafficlight1") && g3o_obj_rule(&t, 255) == NULL);
    }
    /* stage 3 (Task 9b): every weapon (200-210) and power-up (228-240) collectable spins, X6's hand-table weapons, the
     * tokens, the skulls, the mine, oil and the flat remains as decals */
    {
        static const struct { int kind; const char *model; int pose; } want[] = {
            { 200, "colt45", G3O_OBJ_SPIN }, { 201, "uzi", G3O_OBJ_SPIN }, { 202, "rocket", G3O_OBJ_SPIN },
            { 203, "colt45", G3O_OBJ_SPIN }, { 207, "bat", G3O_OBJ_SPIN }, { 209, "uzi", G3O_OBJ_SPIN },
            { 210, "colt45", G3O_OBJ_SPIN }, { 230, "health", G3O_OBJ_SPIN }, { 231, "bodyarmour", G3O_OBJ_SPIN },
            { 233, "bribe", G3O_OBJ_SPIN }, { 266, "package1", G3O_OBJ_SPIN }, { 286, "killfrenzy", G3O_OBJ_SPIN },
            { 10, "mine", G3O_OBJ_WHOLE }, { 8, "-", G3O_OBJ_DECAL }, { 9, "-", G3O_OBJ_DECAL }, { 52, "-", G3O_OBJ_DECAL },
            { 51, "-", G3O_OBJ_DECAL }, { 44, "-", G3O_OBJ_DECAL }, { 1, "-", G3O_OBJ_DECAL }, { 18, "-", G3O_OBJ_DECAL },
        };
        for (k = 0; k < (int)(sizeof want / sizeof want[0]); k++) {
            const g3o_obj_rule_t *r = g3o_obj_rule(&t, want[k].kind);
            if (!r || r->pose != want[k].pose || strcmp(r->model, want[k].model)) {
                printf("FAIL object %d: wanted %s pose %d\n", want[k].kind, want[k].model, want[k].pose);
                failures++;
            }
        }
        /* Rulings AC and AD: the bullets in flight (254, 265) and the bullet after its hit (120) are the shots plan's */
        CHECK(g3o_obj_rule(&t, 254) == NULL && g3o_obj_rule(&t, 265) == NULL && g3o_obj_rule(&t, 120) == NULL);
        for (k = 200; k <= 240; k++)
            if ((k <= 210 || (k >= 215 && k <= 218) || k >= 228) && !(g3o_obj_rule(&t, k) && g3o_obj_rule(&t, k)->pose == G3O_OBJ_SPIN)) {
                printf("FAIL collectable %d does not spin\n", k);
                failures++;
            }
    }
    g3o_table_free(&t);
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
    load_table();
    test_table_parse();
    test_table_heads();
    if (g3o_open(&cache, fix, why, sizeof why)) {
        printf("FAIL the fixture does not open: %s\n", why);
        return 1;
    }
    test_faces_skip_null_same();
    test_faces_skip_lid();
    test_place_lamp_rotations();
    test_place_refuse();
    test_place_below();
    test_place_below_shared();
    test_place_base();
    test_place_through();
    test_place_two_lights();
    test_pair_chain();
    test_pair_chunk_edge();
    test_patch_crowns();
    test_patch_stray();
    test_patch_all_or_none();
    test_patch_spires();
    test_place_rebuild();
    test_object_pose();
    test_object_pose_unknown();
    test_object_spin_decal();
    test_spin_clock();
    test_object_matrix();
    test_object_footprint();
    test_object_shadow_ramp();
    test_spin_shadow_wall();
    test_signal_fit();
    test_signal_lamp_of_frame();
    test_signal_lamp();
    test_spin_scale();
    test_pickup_light();
    test_spin_steady();
    test_unlit_object();
    test_signal_hang();
    test_head_tris();
    test_object_floor();
    hang_init();
    test_head_box();
    test_lamp_hang();
    test_place_hang_reasons();
    test_place_hang_facing();
    test_place_hang_two_heads();
    test_place_hang_pair();
    test_place_hang_keep();
    test_place_hang_nocol();
    test_place_hang_pole_kept();
    test_place_hang_standing_same();
    test_through_head_side();
    test_nf_beam();
    test_nf_beam_two_heads();
    test_nf_open();
    test_nf_slope();
    test_nf_poletop();
    test_nf_fallback();
    test_nf_noroom();
    test_nf_opaque();
    test_nf_keep();
    test_nf_floating_same();
    if (argc >= 4) test_real_props_table(argv[2], argv[3]);
    else printf("FAIL the shipped table and the prop names were not given (argv[2], argv[3])\n"), failures++;
    g3o_close(&cache);
    g3o_table_free(&table);
    g3o_table_free(&hl_table);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_props3d: all tests passed\n");
    return 0;
}
