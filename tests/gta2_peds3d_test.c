/* GTA III peds cache loader, tables, pose and pool. argv[1] is a fixture
 * folder written by `python3 -I tools/gta3_xbox_peds.py fixture <dir>`; the
 * damaged copies are made beside it (<dir>.t1, <dir>.t2 ...). argv[2] is the
 * shipped peds table, argv[3] the shipped animation groups, argv[4] (optional)
 * a real cache folder: checked when it holds an index.txt, else skipped. Run
 * under ASan/UBSan by CMake. */
#include "gta2_peds3d.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)
#define NEAR(a, b) (fabsf((a) - (b)) < 1e-5f)
#define NEAR4(a, b) (fabsf((a) - (b)) < 1e-4f)

static const char *fix;

static int eq(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static const char *const files[] = { "index.txt", "textures.bin", "testped.g3p", "anims.bin" };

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

/* a copy of the fixture in dir, with one file cut or one byte patched */
static void make_copy(const char *dir, const char *which, long cut, long patch_at, int patch_val)
{
    size_t i;
    mkdir(dir, 0777);
    for (i = 0; i < 4; i++) {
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

static int is_empty(const g3p_cache_t *c)
{
    static const g3p_cache_t zero;
    return !memcmp(c, &zero, sizeof zero);
}

/* ---- matrices, for the expected values ---------------------------------- */

static void mul(const float a[12], const float b[12], float o[12])
{
    int i, j;
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 4; j++)
            o[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j];
        o[i * 4 + 3] += a[i * 4 + 3];
    }
}

static void apply(const float m[12], const float v[3], float o[3])
{
    int i;
    for (i = 0; i < 3; i++) o[i] = m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2] + m[i * 4 + 3];
}

static int is_identity(const float m[12], float tol)
{
    static const float id[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    int i;
    for (i = 0; i < 12; i++)
        if (!(fabsf(m[i] - id[i]) <= tol)) return 0;
    return 1;
}

/* ---- the loader ---------------------------------------------------------- */

static void test_open_fixture(void)
{
    g3p_cache_t c;
    char why[256];
    const g3p_model_t *m;
    const g3p_anim_t *w, *idle;
    int rc = g3p_open(&c, fix, why, sizeof why);
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(strlen(c.sha256) == 64);
    CHECK(c.nmodels == 1 && c.nanims == 2 && c.ntextures == 1);
    CHECK(c.textures[0].w == 2 && c.textures[0].mips == 2 && c.textures[0].bytes == 20);
    m = g3p_model(&c, "testped");
    CHECK(m != NULL);
    CHECK(g3p_model(&c, "testped.g3p") == NULL && g3p_model(&c, "nope") == NULL && g3p_model(&c, NULL) == NULL);
    if (m) {
        CHECK(!strcmp(m->group, "man"));
        CHECK(m->nbones == 3);
        CHECK(!strcmp(m->bones[0].name, "root") && m->bones[0].parent == -1);
        CHECK(!strcmp(m->bones[1].name, "child") && m->bones[1].parent == 0);
        CHECK(!strcmp(m->bones[2].name, "grandchild") && m->bones[2].parent == 1);
        CHECK(NEAR(m->bones[1].local[11], 0.5f) && NEAR(m->bones[2].inv[11], -2.0f));
        CHECK(m->nparts == 2);
        CHECK(!strcmp(m->parts[0].name, "body") && m->parts[0].bone == -1);
        CHECK(!strcmp(m->parts[1].name, "head") && m->parts[1].bone == 2);
        CHECK(m->parts[0].nverts == 4 && m->parts[0].nidx == 6 && m->parts[0].nsub == 1);
        CHECK(m->parts[1].nverts == 3 && m->parts[1].nidx == 3 && m->parts[1].nsub == 1);
        CHECK(m->parts[0].subs[0].tex == 0 && m->parts[1].subs[0].tex == G3C_NO_TEXTURE);
        CHECK(m->parts[1].subs[0].rgba[0] == 200 && m->parts[1].subs[0].rgba[1] == 150);
        CHECK(NEAR(m->parts[1].m[11], 0.25f));
        CHECK(m->parts[0].verts[1].w[0] == 127 && m->parts[0].verts[1].w[1] == 128);
        CHECK(m->parts[0].verts[3].bone[0] == 1 && m->parts[0].verts[3].bone[1] == 2);
        CHECK(NEAR(m->parts[0].verts[2].pos[2], 1.0f) && NEAR(m->parts[0].verts[2].uv[0], 1.0f));
        CHECK(m->parts[1].verts[0].prelight[3] == 255 && m->parts[1].idx[2] == 2);
        CHECK(NEAR(m->bbox_min[0], -0.25f) && NEAR(m->bbox_max[2], 2.0f));
    }
    w = g3p_anim(&c, "test_walk");
    idle = g3p_anim(&c, "test_idle");
    CHECK(w && idle && g3p_anim(&c, "nope") == NULL);
    if (w) {
        CHECK(NEAR(w->duration, 1.0f) && w->ntracks == 3);
        CHECK(!strcmp(w->tracks[0].bone, "root") && w->tracks[0].has_trans == 1 && w->tracks[0].nkeys == 2);
        CHECK(NEAR(w->tracks[0].keys[1].t[1], 1.0f) && NEAR(w->tracks[0].keys[1].time, 1.0f));
        CHECK(w->tracks[1].has_trans == 0 && NEAR(w->tracks[1].keys[1].q[2], 0.5f));
        CHECK(!strcmp(w->tracks[2].bone, "grandchild") && w->tracks[2].nkeys == 0);
    }
    if (idle) CHECK(NEAR(idle->duration, 2.0f) && idle->ntracks == 2);
    g3p_close(&c);
    CHECK(is_empty(&c));
    g3p_close(&c);
}

static void test_open_missing(void)
{
    g3p_cache_t c;
    char why[256], dir[1024];
    CHECK(g3p_open(&c, "/nonexistent/gta3-peds", why, sizeof why) == -1);
    CHECK(why[0] != 0 && is_empty(&c));
    CHECK(g3p_open(&c, "/nonexistent/gta3-peds", NULL, 0) == -1);
    /* each file missing in turn */
    for (size_t i = 0; i < 4; i++) {
        char path[1100];
        snprintf(dir, sizeof dir, "%s.m%zu", fix, i);
        make_copy(dir, NULL, -1, -1, 0);
        snprintf(path, sizeof path, "%s/%s", dir, files[i]);
        remove(path);
        why[0] = 0;
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1);
        CHECK(strstr(why, files[i]) != NULL && is_empty(&c));
    }
}

static void test_open_truncated(void)
{
    g3p_cache_t c;
    char why[256], dir[1024];
    int k = 0;
    /* every file cut at every length short of whole: -1, a reason, nothing kept */
    for (size_t i = 0; i < 4; i++) {
        long n = file_size(fix, files[i]), cut;
        CHECK(n > 0);
        for (cut = 0; cut < n; cut++) {
            int rc;
            if (i == 0 && cut == n - 1) continue;           /* index.txt without its final newline is whole */
            snprintf(dir, sizeof dir, "%s.t%d", fix, k++ % 4);
            make_copy(dir, files[i], cut, -1, 0);
            why[0] = 0;
            rc = g3p_open(&c, dir, why, sizeof why);
            if (rc != -1 || !why[0] || !is_empty(&c)) {
                printf("FAIL %s cut at %ld: rc %d, why '%s'\n", files[i], cut, rc, why);
                failures++;
                if (!rc) g3p_close(&c);
            }
        }
    }
    /* a byte past the end of the model */
    snprintf(dir, sizeof dir, "%s.t9", fix);
    make_copy(dir, NULL, -1, -1, 0);
    {
        char path[1100];
        FILE *f;
        snprintf(path, sizeof path, "%s/testped.g3p", dir);
        f = fopen(path, "ab");
        fputc(0, f);
        fclose(f);
    }
    CHECK(g3p_open(&c, dir, why, sizeof why) == -1 && strstr(why, "past the end") && is_empty(&c));
}

static void test_open_bad_version(void)
{
    g3p_cache_t c;
    char why[256], dir[1024];
    static const struct { const char *file; long at; int val; const char *says; } bad[] = {
        { "index.txt", 7, '2', "index.txt" },          /* g3peds 2 */
        { "index.txt", 0, 'G', "index.txt" },          /* a cars cache's index? */
        { "testped.g3p", 4, 2, "testped.g3p" },
        { "testped.g3p", 0, 'X', "testped.g3p" },
        { "anims.bin", 4, 2, "anims.bin" },
        { "anims.bin", 3, 'X', "anims.bin" },
        { "textures.bin", 4, 2, "textures.bin" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        snprintf(dir, sizeof dir, "%s.v%zu", fix, i);
        make_copy(dir, bad[i].file, -1, bad[i].at, bad[i].val);
        why[0] = 0;
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1);
        if (!strstr(why, bad[i].says)) printf("FAIL bad %zu: why '%s'\n", i, why), failures++;
        CHECK(is_empty(&c));
    }
    /* structurally wrong content: a bone whose parent is not earlier; a bad weight sum;
     * an index's last line that is not "anims anims.bin"; a sub-mesh with paint */
    {
        char path[1100];
        snprintf(dir, sizeof dir, "%s.v20", fix);
        make_copy(dir, "testped.g3p", -1, 36 + 24, 1);          /* root's parent = 1 */
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1 && strstr(why, "parent"));
        /* body part: head 36 + 3*124 + nparts 4 = 412; part head 88; vertex 0's w[0] at 40 */
        snprintf(dir, sizeof dir, "%s.v21", fix);
        make_copy(dir, "testped.g3p", -1, 412 + 88 + 36, 254);
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1 && strstr(why, "weights"));
        snprintf(dir, sizeof dir, "%s.v22", fix);
        make_copy(dir, NULL, -1, -1, 0);
        snprintf(path, sizeof path, "%s/index.txt", dir);
        {
            char text[512];
            FILE *f = fopen(path, "rb");
            size_t n = fread(text, 1, sizeof text - 1, f);
            fclose(f);
            text[n] = 0;
            *strstr(text, "anims anims.bin") = 0;
            write_text(path, text);
        }
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1 && strstr(why, "index.txt"));
        /* body sub-mesh: after 4 vertices (176) and 6 indices (12); paint at +12 */
        snprintf(dir, sizeof dir, "%s.v23", fix);
        make_copy(dir, "testped.g3p", -1, 412 + 88 + 176 + 12 + 12, 1);
        CHECK(g3p_open(&c, dir, why, sizeof why) == -1 && strstr(why, "paint"));
        CHECK(is_empty(&c));
    }
}

/* ---- the tables ---------------------------------------------------------- */

static void test_table_pick(void)
{
    g3p_table_t t;
    char why[256], path[1024];
    const char *a, *seen[3] = { 0 };
    int i, n = 0;
    snprintf(path, sizeof path, "%s.table.txt", fix);
    write_text(path, "# test table\n"
                     "player player\n"
                     "5 cop   # cops\n"
                     "\n"
                     "none nobody\n"
                     "default a b c\n");
    CHECK(g3p_table_load(&t, path, why, sizeof why) == 0);
    CHECK(eq(g3p_table_pick(&t, 5, 0, 1, 0x1234), "player"));
    CHECK(eq(g3p_table_pick(&t, 5, 0, 0, 0x1234), "cop"));
    CHECK(eq(g3p_table_pick(&t, 5, 0, 0, 0x9999), "cop"));
    CHECK(eq(g3p_table_pick(&t, 255, 0, 0, 0x10), "nobody"));
    a = g3p_table_pick(&t, 7, 0, 0, 0x5000);
    CHECK(a && (!strcmp(a, "a") || !strcmp(a, "b") || !strcmp(a, "c")));
    CHECK(a && g3p_table_pick(&t, 7, 0, 0, 0x5000) == a);           /* stable */
    CHECK(a && g3p_table_pick(&t, 300, 0, 0, 0x5000) == a);         /* outside 0..255: default */
    CHECK(a && g3p_table_pick(&t, -1, 0, 0, 0x5000) == a);
    /* the hash spreads ped pointers (4-aligned, close together) over the list */
    for (i = 0; i < 64; i++) {
        const char *p = g3p_table_pick(&t, 7, 0, 0, 0x01000000u + 0x300u * (uint32_t)i);
        int k;
        for (k = 0; k < n && seen[k] != p; k++) {}
        if (k == n && n < 3) seen[n++] = p;
    }
    CHECK(n == 3);

    /* no player line: default; no default: NULL */
    write_text(path, "5 cop\n");
    CHECK(g3p_table_load(&t, path, why, sizeof why) == 0);
    CHECK(g3p_table_pick(&t, 5, 0, 1, 1) == NULL && g3p_table_pick(&t, 6, 0, 0, 1) == NULL);
    CHECK(eq(g3p_table_pick(&t, 5, 0, 0, 1), "cop"));

    /* the set qualifier */
    write_text(path, "player pl\n0@2 cop\n0@1 gangx\n5 any\n5@2 swat\ndefault civ1 civ2\n");
    CHECK(g3p_table_load(&t, path, why, sizeof why) == 0);
    CHECK(eq(g3p_table_pick(&t, 0, 2, 0, 7), "cop"));
    CHECK(eq(g3p_table_pick(&t, 0, 1, 0, 7), "gangx"));
    CHECK(g3p_table_pick(&t, 0, 0, 0, 7) && strncmp(g3p_table_pick(&t, 0, 0, 0, 7), "civ", 3) == 0);
    CHECK(g3p_table_pick(&t, 0, 3, 0, 7) == NULL);               /* an unknown set: no default */
    CHECK(eq(g3p_table_pick(&t, 5, 2, 0, 7), "swat"));           /* (remap, set) before the plain remap */
    CHECK(eq(g3p_table_pick(&t, 5, 1, 0, 7), "any"));            /* the plain remap, any set */
    CHECK(g3p_table_pick(&t, 33, 2, 0, 7) == NULL);              /* unlisted, police: none */
    CHECK(g3p_table_pick(&t, 33, 1, 0, 7) == NULL);              /* unlisted, gang: none */
    CHECK(g3p_table_pick(&t, 33, 0, 0, 7) && strncmp(g3p_table_pick(&t, 33, 0, 0, 7), "civ", 3) == 0);
    CHECK(eq(g3p_table_pick(&t, 25, 1, 1, 7), "pl"));            /* the player, whatever the set */
    write_text(path, "default@1 g1\ndefault@0 c\n");
    CHECK(g3p_table_load(&t, path, why, sizeof why) == 0);
    CHECK(eq(g3p_table_pick(&t, 9, 1, 0, 7), "g1") && eq(g3p_table_pick(&t, 9, 0, 0, 7), "c"));
    CHECK(g3p_table_pick(&t, 9, 2, 0, 7) == NULL);

    /* bad tables */
    {
        static const char *const bad[] = {
            "5\n",                      /* no model */
            "255 cop\n",                /* 255 is spelled none */
            "-1 cop\n",
            "5x cop\n",
            "cops cop\n",
            "5 cop\n5 swat\n",          /* twice */
            "5@2 a\n5@2 b\n",
            "default a\ndefault@0 b\n",
            "5@ cop\n",                /* bad qualifiers */
            "5@9 cop\n",
            "5@x cop\n",
            "5@12 cop\n",
            "5@1@2 cop\n",
            "player@1 cop\n",
            "@1 cop\n",
            "player a\nplayer b\n",
            "5 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n",   /* name too long */
        };
        for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            write_text(path, bad[k]);
            why[0] = 0;
            if (g3p_table_load(&t, path, why, sizeof why) != -1 || !strstr(why, "line"))
                printf("FAIL bad table %zu: why '%s'\n", k, why), failures++;
        }
    }
    CHECK(g3p_table_load(&t, "/nonexistent/table.txt", why, sizeof why) == -1 && why[0]);
}

static void test_shipped_table(const char *path, const char *namesfile)
{
    g3p_table_t t;
    char why[256];
    why[0] = 0;
    CHECK(g3p_table_load(&t, path, why, sizeof why) == 0);
    if (why[0]) printf("  why: %s\n", why);
    CHECK(eq(g3p_table_pick(&t, 0, 1, 1, 0x1000), "player"));
    CHECK(eq(g3p_table_pick(&t, 0, 2, 0, 0x1000), "cop"));      /* police */
    CHECK(g3p_table_pick(&t, 0, 1, 0, 0x1000) == NULL || !eq(g3p_table_pick(&t, 0, 1, 0, 0x1000), "cop"));
    CHECK(g3p_table_pick(&t, 40, 0, 0, 0x1000) != NULL);        /* a civilian: the default */
    CHECK(g3p_table_pick(&t, 100, 2, 0, 0x1000) == NULL);       /* unseen SWAT/FBI/army: a sprite */
    CHECK(g3p_table_pick(&t, 100, 1, 0, 0x1000) == NULL);       /* an unseen gang: a sprite */

    /* every model the table names is a GTA III ped (tools/gta3_xbox/pednames.txt) */
    {
        FILE *f = fopen(namesfile, "r");
        static char names[256][40];
        int nn = 0;
        uint32_t i;
        char line[256];
        CHECK(f != NULL);
        while (f && fgets(line, sizeof line, f) && nn < 256) {
            if (line[0] == '#' || line[0] == '\n') continue;
            line[strcspn(line, "\r\n")] = 0;
            snprintf(names[nn++], sizeof names[0], "%s", line);
        }
        if (f) fclose(f);
        CHECK(nn > 50);
        CHECK(t.nnames > 0);
        for (i = 0; i < t.nnames; i++) {
            int k, ok = 0;
            for (k = 0; k < nn; k++) if (!strcmp(names[k], t.names[i])) { ok = 1; break; }
            if (!ok) printf("FAIL table model '%s' is not in pednames.txt\n", t.names[i]), failures++;
        }
    }
}

static void test_groups(const char *shipped)
{
    g3p_groups_t g;
    char why[256], path[1024];
    why[0] = 0;
    CHECK(g3p_groups_load(&g, shipped, why, sizeof why) == 0);
    if (why[0]) printf("  why: %s\n", why);
    CHECK(g.n >= 2);
    CHECK(eq(g3p_group_clip(&g, "man", G3P_WALK), "walk_civi"));
    CHECK(eq(g3p_group_clip(&g, "man", G3P_IDLE), "idle_stance"));
    CHECK(eq(g3p_group_clip(&g, "player", G3P_RUN), "run_player"));
    CHECK(eq(g3p_group_clip(&g, "man", G3P_SPRINT), "sprint_civi"));
    CHECK(g3p_group_clip(&g, "nope", G3P_WALK) == NULL);
    CHECK(g3p_group_clip(&g, "man", 4) == NULL && g3p_group_clip(&g, "man", -1) == NULL);

    snprintf(path, sizeof path, "%s.groups.txt", fix);
    write_text(path, "# x\nman idle=i1 sprint=s1 run=r1 walk=w1   # any order\n");
    CHECK(g3p_groups_load(&g, path, why, sizeof why) == 0 && g.n == 1);
    CHECK(eq(g3p_group_clip(&g, "man", G3P_IDLE), "i1") && eq(g3p_group_clip(&g, "man", G3P_WALK), "w1"));
    {
        static const char *const bad[] = {
            "man walk=a run=b sprint=c\n",                      /* no idle */
            "man walk=a run=b sprint=c idle=d walk=e\n",        /* twice */
            "man walk=a run=b sprint=c idle=\n",
            "man walk=a run=b sprint=c jump=d\n",
            "man walk=a run=b sprint=c idle=d\nman walk=a run=b sprint=c idle=d\n",
        };
        for (size_t k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            write_text(path, bad[k]);
            why[0] = 0;
            if (g3p_groups_load(&g, path, why, sizeof why) != -1 || !strstr(why, "line"))
                printf("FAIL bad groups %zu: why '%s'\n", k, why), failures++;
        }
    }
}

/* ---- the clip and its pace ---------------------------------------------- */

static void test_choose(void)
{
    CHECK(g3p_choose(0.0f, 0.1f, 1.0f) == G3P_IDLE);
    CHECK(g3p_choose(0.09f, 0.1f, 1.0f) == G3P_IDLE);
    CHECK(g3p_choose(0.1f, 0.1f, 1.0f) == G3P_WALK);
    CHECK(g3p_choose(0.5f, 0.1f, 1.0f) == G3P_WALK);
    CHECK(g3p_choose(1.0f, 0.1f, 1.0f) == G3P_RUN);
    CHECK(g3p_choose(7.0f, 0.1f, 1.0f) == G3P_RUN);
}

static void test_stride(const g3p_cache_t *c)
{
    CHECK(NEAR(g3p_anim_stride(g3p_anim(c, "test_walk")), 1.0f));
    CHECK(g3p_anim_stride(g3p_anim(c, "test_idle")) == 0.0f);
    CHECK(g3p_anim_stride(NULL) == 0.0f);
}

/* ---- the pose ------------------------------------------------------------ */

static void test_pose_bind(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "testped");
    float pal[G3P_MAX_BONES][12];
    int i;
    if (!m) { CHECK(0); return; }
    g3p_pose(m, g3p_anim(c, "test_idle"), 0.0f, NULL, 0.0f, 0.0f, 0, pal);
    for (i = 0; i < G3P_MAX_BONES; i++)
        if (!is_identity(pal[i], 1e-4f)) printf("FAIL bind: palette %d is not the identity\n", i), failures++;
    /* no clip at all: the bind pose */
    g3p_pose(m, NULL, 0.0f, NULL, 0.0f, 0.0f, 0, pal);
    for (i = 0; i < G3P_MAX_BONES; i++) CHECK(is_identity(pal[i], 1e-4f));
    /* the idle clip at 2.0 loops back to its start */
    g3p_pose(m, g3p_anim(c, "test_idle"), 2.0f, NULL, 0.0f, 0.0f, 0, pal);
    for (i = 0; i < 3; i++) CHECK(is_identity(pal[i], 1e-4f));
    /* at 1.0 the child has turned (q 0.5,0,0,0.5 halfway: 45 deg about x) */
    g3p_pose(m, g3p_anim(c, "test_idle"), 1.0f, NULL, 0.0f, 0.0f, 0, pal);
    CHECK(is_identity(pal[0], 1e-4f));
    CHECK(NEAR4(pal[1][5], cosf((float)M_PI / 4)) && NEAR4(pal[1][9], sinf((float)M_PI / 4)));
}

static void test_pose_drop_root(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "testped");
    const g3p_anim_t *w = g3p_anim(c, "test_walk");
    float pal[G3P_MAX_BONES][12];
    if (!m || !w) { CHECK(0); return; }
    /* the root's track translation (0, 0.5, 0) at 0.5 replaces its bind (0, 0, 1): palette = T * inv */
    g3p_pose(m, w, 0.5f, NULL, 0.0f, 0.0f, 0, pal);
    CHECK(NEAR(pal[0][3], 0.0f) && NEAR(pal[0][7], 0.5f) && NEAR(pal[0][11], -1.0f));
    g3p_pose(m, w, 0.5f, NULL, 0.0f, 0.0f, 1, pal);
    CHECK(NEAR(pal[0][3], 0.0f) && NEAR(pal[0][7], 0.0f) && NEAR(pal[0][11], -1.0f));
    /* looping: 1.25 is 0.25 */
    g3p_pose(m, w, 1.25f, NULL, 0.0f, 0.0f, 0, pal);
    CHECK(NEAR(pal[0][7], 0.25f));
    g3p_pose(m, w, -0.75f, NULL, 0.0f, 0.0f, 0, pal);
    CHECK(NEAR(pal[0][7], 0.25f));
}

/* the skinned body and a rigid part (the head, on the grandchild) at test_walk 0.5 */
static void test_pose_rigid(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "testped");
    const g3p_anim_t *w = g3p_anim(c, "test_walk");
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], rm[12], o[3], e[3];
    float s = sinf((float)M_PI / 4), co = cosf((float)M_PI / 4);
    const float v[3] = { 0.125f, 0.0f, 0.0f };
    const float inbone[3] = { 0.125f, 0.0f, 0.75f };   /* in the child's frame: + m's 0.25 + the grandchild's 0.5 */
    if (!m || !w) { CHECK(0); return; }
    g3p_pose_full(m, w, 0.5f, NULL, 0.0f, 0.0f, 0, pal, world);
    /* root at (0, 0.5, 0); the child 0.5 above it, turned 45 deg about z */
    e[0] = co * inbone[0] - s * inbone[1];
    e[1] = s * inbone[0] + co * inbone[1] + 0.5f;
    e[2] = inbone[2] + 0.5f;
    g3p_rigid_matrix(world[m->parts[1].bone], m->parts[1].m, rm);
    apply(rm, v, o);
    CHECK(NEAR(o[0], e[0]) && NEAR(o[1], e[1]) && NEAR(o[2], e[2]));
    /* the palette is world * inv */
    {
        float x[12];
        int i, k, ok = 1;
        for (i = 0; i < 3; i++) {
            mul(world[i], m->bones[i].inv, x);
            for (k = 0; k < 12; k++) ok &= NEAR(x[k], pal[i][k]);
        }
        CHECK(ok);
    }
    /* a body vertex fully on the grandchild, (0, 0, 2) in skeleton space, follows it like the
     * grandchild's origin: palette[2] * (0, 0, 2) == world[2]'s translation */
    {
        const float bv[3] = { 0.0f, 0.0f, 2.0f };
        apply(pal[2], bv, o);
        CHECK(NEAR(o[0], world[2][3]) && NEAR(o[1], world[2][7]) && NEAR(o[2], world[2][11]));
    }
    /* g3p_pose gives the same palette */
    {
        float p2[G3P_MAX_BONES][12];
        g3p_pose(m, w, 0.5f, NULL, 0.0f, 0.0f, 0, p2);
        CHECK(!memcmp(p2, pal, sizeof p2));
    }
}

static void test_blend_half(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "testped");
    float pal[G3P_MAX_BONES][12], h = (float)M_SQRT1_2;
    g3p_key_t ka = { 0.0f, { 0, 0, 0, 1 }, { 0, 0, 0 } };
    g3p_key_t kb = { 0.0f, { h, 0, 0, h }, { 0, 0, 0 } };                 /* 90 deg about x */
    g3p_track_t ta = { "CHILD", 1, 0, &ka }, tb = { "child", 1, 0, &kb };  /* names: any case */
    g3p_anim_t a = { "a", 1.0f, 1, &ta }, b = { "b", 1.0f, 1, &tb };
    float s = sinf((float)M_PI / 4), co = cosf((float)M_PI / 4);
    if (!m) { CHECK(0); return; }
    g3p_pose(m, &a, 0.3f, &b, 0.7f, 0.5f, 0, pal);
    /* the child's rotation is 45 deg about x; the root's is the bind's */
    CHECK(NEAR4(pal[1][0], 1.0f) && NEAR4(pal[1][5], co) && NEAR4(pal[1][6], -s) && NEAR4(pal[1][9], s)
          && NEAR4(pal[1][10], co));
    CHECK(is_identity(pal[0], 1e-4f));
    g3p_pose(m, &a, 0.3f, &b, 0.7f, 0.0f, 0, pal);
    CHECK(is_identity(pal[1], 1e-4f));
    g3p_pose(m, &a, 0.3f, &b, 0.7f, 1.0f, 0, pal);
    CHECK(NEAR4(pal[1][5], 0.0f) && NEAR4(pal[1][9], 1.0f));
    /* the far way round (-q is the same rotation): still the short midpoint */
    kb.q[0] = -h; kb.q[3] = -h;
    g3p_pose(m, &a, 0.3f, &b, 0.7f, 0.5f, 0, pal);
    CHECK(NEAR4(pal[1][5], co) && NEAR4(pal[1][9], s));
}

/* ---- the pool ------------------------------------------------------------ */

static void test_pool_reuse(void)
{
    static g3p_pool_t p;
    float pos[3] = { 10.0f, 20.0f, 2.0f };
    g3p_slot_t *s;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x1000, "cop", pos, 0);
    CHECK(s && s->clip == -1 && s->t == 0.0f);
    if (!s) return;
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    CHECK(s->clip == G3P_WALK && s->t > 0.0f);
    /* a small move keeps it */
    pos[0] += 0.5f;
    CHECK(g3p_pool_get(&p, 0x1000, "cop", pos, 1) == s && s->t > 0.0f);
    /* a new model on the same pointer resets it */
    s = g3p_pool_get(&p, 0x1000, "swat", pos, 2);
    CHECK(s && s->t == 0.0f && s->clip == -1 && !strcmp(s->model, "swat"));
    if (!s) return;
    g3p_step(s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    CHECK(s->t > 0.0f);
    /* a 2-block jump resets it */
    pos[1] += 2.0f;
    s = g3p_pool_get(&p, 0x1000, "swat", pos, 3);
    CHECK(s && s->t == 0.0f && s->clip == -1 && s->prev_clip == -1 && s->blend == 0.0f);
    CHECK(g3p_pool_get(&p, 0, "swat", pos, 3) == NULL);
}

static void test_pool_gate_reentry(void)
{
    static g3p_pool_t p;
    float pos[3] = { 1.0f, 1.0f, 2.0f };
    g3p_slot_t *s;
    float t;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x2000, "cop", pos, 100);
    if (!s) { CHECK(0); return; }
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    t = s->t;
    /* gated off (drawn as a sprite) for 0.5 s, then back */
    CHECK(g3p_pool_get(&p, 0x2000, "cop", pos, 115) == s);
    CHECK(s->t == t && s->clip == G3P_WALK);
    /* unseen for over 2 s: a new ped on that pointer */
    CHECK(g3p_pool_get(&p, 0x2000, "cop", pos, 115 + 61) == s && s->t == 0.0f && s->clip == -1);
}

static void test_pool_full(void)
{
    static g3p_pool_t p;
    float pos[3] = { 0, 0, 0 };
    uint32_t i;
    int all = 1;
    g3p_pool_init(&p, 30);
    for (i = 0; i < G3P_POOL; i++)
        all &= g3p_pool_get(&p, 0x10000 + 4 * i, "cop", pos, 0) != NULL;
    CHECK(all);
    CHECK(g3p_pool_get(&p, 0x10000, "cop", pos, 1) != NULL);          /* a known ped still has its slot */
    CHECK(g3p_pool_get(&p, 0x90000, "cop", pos, 1) == NULL && p.full == 1);
    /* 2 s later, with one ped seen recently: the stale ones are freed for the new */
    CHECK(g3p_pool_get(&p, 0x10004, "cop", pos, 50) != NULL);
    CHECK(g3p_pool_get(&p, 0x90000, "cop", pos, 62) != NULL);
    for (i = 0; i < G3P_POOL - 2; i++)
        all &= g3p_pool_get(&p, 0xA0000 + 4 * i, "cop", pos, 62) != NULL;
    CHECK(all);
    CHECK(g3p_pool_get(&p, 0xF0000, "cop", pos, 62) == NULL && p.full == 2);
}

static void test_dt_clamp(void)
{
    g3p_slot_t s;
    static g3p_pool_t p;
    float pos[3] = { 0, 0, 0 };
    g3p_slot_t *q;
    g3p_pool_init(&p, 30);
    q = g3p_pool_get(&p, 0x3000, "cop", pos, 0);
    if (!q) { CHECK(0); return; }
    s = *q;
    /* rate 1 (speed = stride * scale): at most 0.1 s */
    g3p_step(&s, G3P_WALK, 2.0f, 1.0f, 2.0f, 5.0f, NULL);
    CHECK(s.t > 0.0f && s.t <= 0.1f * 1.0f + 1e-6f);
    /* rate clamped to 2 */
    s = *q;
    g3p_step(&s, G3P_RUN, 100.0f, 1.0f, 1.0f, 5.0f, NULL);
    CHECK(NEAR(s.t, 0.2f));
    /* rate clamped to 0.5 */
    s = *q;
    g3p_step(&s, G3P_WALK, 0.01f, 1.0f, 1.0f, 0.1f, NULL);
    CHECK(NEAR(s.t, 0.05f));
    /* idle plays at 1; no stride plays at 1; paused (dt 0 or less) stands still */
    s = *q;
    g3p_step(&s, G3P_IDLE, 0.0f, 0.0f, 1.0f, 0.05f, NULL);
    CHECK(NEAR(s.t, 0.05f));
    s = *q;
    g3p_step(&s, G3P_WALK, 3.0f, 0.0f, 1.0f, 0.05f, NULL);
    CHECK(NEAR(s.t, 0.05f));
    g3p_step(&s, G3P_WALK, 3.0f, 0.0f, 1.0f, 0.0f, NULL);
    g3p_step(&s, G3P_WALK, 3.0f, 0.0f, 1.0f, -1.0f, NULL);
    CHECK(NEAR(s.t, 0.05f));
}

static void test_crossfade(void)
{
    static g3p_pool_t p;
    float pos[3] = { 0, 0, 0 };
    g3p_slot_t *s;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x4000, "cop", pos, 0);
    if (!s) { CHECK(0); return; }
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    CHECK(s->clip == G3P_WALK && s->prev_clip == -1 && s->blend == 0.0f);   /* the first clip: no fade */
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    g3p_step(s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    CHECK(s->clip == G3P_RUN && s->prev_clip == G3P_WALK);
    CHECK(NEAR(s->t, 0.05f) && NEAR(s->prev_t, 0.15f));
    CHECK(NEAR(s->blend, 1.0f - 0.05f / 0.15f));
    g3p_step(s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    g3p_step(s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    CHECK(s->blend == 0.0f && s->prev_clip == -1);
}


/* ---- Task 6's additions: the shared file, hysteresis, phase, the old clip's rate, speed ---- */

/* two index lines naming the same .g3p: one load, both models usable, closed once (ASan sees a double free) */
static void test_shared_file(void)
{
    char dir[1100], path[1200], why[256];
    g3p_cache_t c;
    const g3p_model_t *a, *b;
    FILE *f;
    char line[512], sha[80];
    snprintf(dir, sizeof dir, "%s.shared", fix);
    make_copy(dir, NULL, -1, -1, 0);
    snprintf(path, sizeof path, "%s/index.txt", fix);
    f = fopen(path, "r");
    if (!f || !fgets(line, sizeof line, f)) { CHECK(0); if (f) fclose(f); return; }
    fclose(f);
    if (sscanf(line, "g3peds 1 %79s", sha) != 1) { CHECK(0); return; }
    snprintf(path, sizeof path, "%s/index.txt", dir);
    snprintf(line, sizeof line, "g3peds 1 %s\nped testped testped.g3p man\nped twin testped.g3p woman\nanims anims.bin\n", sha);
    write_text(path, line);
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL shared: %s\n", why); failures++; return; }
    a = g3p_model(&c, "testped");
    b = g3p_model(&c, "twin");
    CHECK(c.nmodels == 2 && a && b);
    if (a && b) {
        CHECK(!a->shared && b->shared && a->parts == b->parts && b->nparts == a->nparts && b->nbones == a->nbones);
        CHECK(!strcmp(b->group, "woman") && !strcmp(a->group, "man"));
    }
    g3p_close(&c);
    CHECK(is_empty(&c));
}

static void test_choose_hyst(void)
{
    /* thresholds 0.25 and 1.2, margin 0.15: up at the threshold, down only margin under it */
    CHECK(g3p_choose_hyst(-1, 0.2f, 0.25f, 1.2f, 0.15f) == G3P_IDLE);
    CHECK(g3p_choose_hyst(G3P_IDLE, 0.25f, 0.25f, 1.2f, 0.15f) == G3P_WALK);
    CHECK(g3p_choose_hyst(G3P_WALK, 0.2f, 0.25f, 1.2f, 0.15f) == G3P_WALK);
    CHECK(g3p_choose_hyst(G3P_WALK, 0.09f, 0.25f, 1.2f, 0.15f) == G3P_IDLE);
    CHECK(g3p_choose_hyst(G3P_WALK, 1.2f, 0.25f, 1.2f, 0.15f) == G3P_RUN);
    CHECK(g3p_choose_hyst(G3P_RUN, 1.1f, 0.25f, 1.2f, 0.15f) == G3P_RUN);
    CHECK(g3p_choose_hyst(G3P_RUN, 1.0f, 0.25f, 1.2f, 0.15f) == G3P_WALK);
    CHECK(g3p_choose_hyst(G3P_RUN, 0.2f, 0.25f, 1.2f, 0.15f) == G3P_WALK);   /* one step down at a time... */
    CHECK(g3p_choose_hyst(G3P_RUN, 0.05f, 0.25f, 1.2f, 0.15f) == G3P_IDLE);  /* ...unless under both */
    CHECK(g3p_choose_hyst(G3P_RUN, 0.2f, 0.25f, 1.2f, 0.0f) == G3P_IDLE);    /* no margin: g3p_choose */
}

static void slot_new(g3p_slot_t *s)
{
    memset(s, 0, sizeof *s);
    s->ped = 1, s->clip = s->prev_clip = s->prev2_clip = -1, s->rate = s->prev_rate = s->prev2_rate = 1.0f;
}

static void test_phase_and_rates(void)
{
    static const float dur[G3P_CLIPS] = { 2.0f, 1.0f, 0.5f, 0.4f };
    g3p_slot_t s;
    /* walk to run keeps the point of the cycle: walk 0.3 of 1 s -> run at 0.3 of 0.5 s */
    slot_new(&s);
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.1f, dur);
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.1f, dur);
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.1f, dur);
    CHECK(NEAR4(s.t, 0.3f));
    g3p_step(&s, G3P_RUN, 2.0f, 1.0f, 1.0f, 0.0f, dur);
    CHECK(s.clip == G3P_RUN && s.prev_clip == G3P_WALK && NEAR4(s.t, 0.15f) && NEAR4(s.prev_t, 0.3f));
    /* the old clip goes on at its own rate (1), the new at its own (2) */
    g3p_step(&s, G3P_RUN, 2.0f, 1.0f, 1.0f, 0.05f, dur);
    CHECK(NEAR4(s.t, 0.25f) && NEAR4(s.prev_t, 0.35f));
    /* back to walk mid-fade: walk takes over where it is, the fade turned round (no jump) */
    {
        float b = s.blend, wt = s.prev_t, rt = s.t;
        g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.0f, dur);
        CHECK(s.clip == G3P_WALK && s.prev_clip == G3P_RUN && NEAR4(s.t, wt) && NEAR4(s.prev_t, rt));
        CHECK(NEAR4(s.blend, 1.0f - b));
    }
    /* to idle: starts at 0 (not a cycle); the heavier of walk (now ~0.67) and run fades out */
    g3p_step(&s, G3P_IDLE, 0.0f, 1.0f, 1.0f, 0.0f, dur);
    CHECK(s.clip == G3P_IDLE && s.prev_clip == G3P_WALK && s.t == 0.0f && s.blend == 1.0f);
    /* no durations: the new clip at 0, as before */
    slot_new(&s);
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.1f, NULL);
    g3p_step(&s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.0f, NULL);
    CHECK(s.t == 0.0f);
}

/* the picture does not jump when a third clip arrives mid-fade (a standing ped breaking into a run: idle -> walk
 * on the first tick, walk -> run two ticks later, 0.15 s fade): the child bone turns 0, 30 and 90 degrees about x in
 * the idle, the walk and the run, and slerp between those is linear in the angle, so the angle shown is the
 * weighted sum of the clips' */
static float shown_angle(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS])
{
    float pal[G3P_MAX_BONES][12];
    g3p_pose_slot(m, s, anim, 0, pal, NULL);
    return atan2f(pal[1][9], pal[1][5]);
}

static void test_third_clip_continuous(const g3p_cache_t *c)
{
    const g3p_model_t *m = g3p_model(c, "testped");
    const float deg = (float)M_PI / 180.0f;
    g3p_key_t k[4];
    g3p_track_t t[4];
    g3p_anim_t an[4];
    const g3p_anim_t *anim[G3P_CLIPS];
    const float ang[4] = { 0.0f, 30.0f, 90.0f, 60.0f };
    g3p_slot_t s;
    float before, w;
    int i;
    if (!m) { CHECK(0); return; }
    for (i = 0; i < 4; i++) {
        memset(&k[i], 0, sizeof k[i]);
        k[i].q[0] = sinf(ang[i] * deg / 2), k[i].q[3] = cosf(ang[i] * deg / 2);
        memset(&t[i], 0, sizeof t[i]), memset(&an[i], 0, sizeof an[i]);
        strcpy(t[i].bone, "child"), t[i].nkeys = 1, t[i].keys = &k[i];
        strcpy(an[i].name, "x"), an[i].duration = 1.0f, an[i].ntracks = 1, an[i].tracks = &t[i];
        anim[i] = &an[i];
    }
    slot_new(&s);
    g3p_step(&s, G3P_IDLE, 0.0f, 0.0f, 1.0f, 0.033f, NULL);
    g3p_step(&s, G3P_WALK, 0.0f, 1.0f, 1.0f, 0.0f, NULL);     /* the first tick: idle -> walk */
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.067f, NULL);   /* two ticks on: idle still the heavier (0.55) */
    CHECK(s.clip == G3P_WALK && s.prev_clip == G3P_IDLE && s.blend > 0.5f);
    w = s.blend;
    before = shown_angle(m, &s, anim);
    CHECK(NEAR4(before, (1.0f - w) * 30.0f * deg));
    g3p_step(&s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.0f, NULL);      /* the third clip: the picture stays */
    CHECK(s.clip == G3P_RUN && s.blend == 1.0f && s.prev2_clip >= 0);
    CHECK(NEAR4(shown_angle(m, &s, anim), before));
    /* and goes on smoothly to the run over the fade (idle 0, walk 30, run 90: monotonic here) */
    {
        float last = before;
        for (i = 0; i < 20; i++) {
            float a;
            g3p_step(&s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.01f, NULL);
            a = shown_angle(m, &s, anim);
            CHECK(a >= last - 1e-4f && a - last < 0.2f);
            last = a;
        }
        CHECK(s.prev_clip == -1 && s.prev2_clip == -1 && NEAR4(last, 90.0f * deg));
    }
    /* walk heavier when the run arrives: also no jump; then a fourth clip mid-fade drops the lightest of the three */
    slot_new(&s);
    g3p_step(&s, G3P_IDLE, 0.0f, 0.0f, 1.0f, 0.033f, NULL);
    g3p_step(&s, G3P_WALK, 0.0f, 1.0f, 1.0f, 0.0f, NULL);
    g3p_step(&s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.1f, NULL);       /* (a step is at most 0.1 s) */
    before = shown_angle(m, &s, anim);
    g3p_step(&s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.0f, NULL);
    CHECK(NEAR4(shown_angle(m, &s, anim), before));
    g3p_step(&s, G3P_RUN, 1.0f, 1.0f, 1.0f, 0.03f, NULL);
    /* the walk 0.533, the idle 0.267 and the run 0.2 (the first fade's step is clamped to 0.1 s) are on screen:
     * the lightest (the run) is dropped and the other two renormalised: 2/3 walk (30) + 1/3 idle (0) = 20 degrees */
    g3p_step(&s, G3P_SPRINT, 1.0f, 1.0f, 1.0f, 0.0f, NULL);
    CHECK(s.prev2_clip == G3P_IDLE && s.prev_clip == G3P_WALK && NEAR4(s.prev2_mix, 1.0f / 3.0f));
    CHECK(NEAR4(shown_angle(m, &s, anim), 20.0f * deg));
}

/* the ped's model-to-world matrix: like the cars' test_heading, the same mirror (the map is y-down) */
static void world_point(const float w[12], float x, float y, float z, float o[3])
{
    for (int r = 0; r < 3; r++) o[r] = w[4 * r] * x + w[4 * r + 1] * y + w[4 * r + 2] * z + w[4 * r + 3];
}

static void test_heading(void)
{
    const float pos[3] = { 10.0f, 20.0f, 2.0f }, sc = 0.5f, foot = 0.8f;
    float w[12], o[3];
    /* heading 0: faces north (-y); the ped's right (+X) is east, its feet at pos z */
    g3p_world_matrix(0.0f, pos, foot, sc, w);
    world_point(w, 0, 1, 0, o);   CHECK(NEAR(o[0], 10.0f) && NEAR(o[1], 19.5f));      /* front: north */
    world_point(w, 1, 0, 0, o);   CHECK(NEAR(o[0], 10.5f) && NEAR(o[1], 20.0f));      /* right: east, not swapped */
    world_point(w, 0, -1, 0, o);  CHECK(NEAR(o[0], 10.0f) && NEAR(o[1], 20.5f));      /* back: south */
    world_point(w, 0, 0, 2, o);   CHECK(NEAR(o[2], 2.0f + foot * sc + 2 * sc));       /* up, the feet offset on z */
    world_point(w, 0, 0, -foot, o); CHECK(NEAR(o[2], 2.0f));                          /* the model's lowest point on the ground */
    /* heading pi/2: faces east; its right is south */
    g3p_world_matrix((float)M_PI / 2, pos, 0.0f, 1.0f, w);
    world_point(w, 0, 1, 0, o);   CHECK(NEAR(o[0], 11.0f) && NEAR(o[1], 20.0f));
    world_point(w, 1, 0, 0, o);   CHECK(NEAR(o[0], 10.0f) && NEAR(o[1], 21.0f));
    /* heading pi: faces south; its right is west */
    g3p_world_matrix((float)M_PI, pos, 0.0f, 1.0f, w);
    world_point(w, 0, 1, 0, o);   CHECK(NEAR4(o[0], 10.0f) && NEAR4(o[1], 21.0f));
    world_point(w, 1, 0, 0, o);   CHECK(NEAR4(o[0], 9.0f) && NEAR4(o[1], 20.0f));
    /* heading -pi/2: faces west; the same mirror as the cars (determinant of the ground part is -scale^2) */
    g3p_world_matrix(-(float)M_PI / 2, pos, 0.0f, 2.0f, w);
    world_point(w, 0, 1, 0, o);   CHECK(NEAR(o[0], 8.0f) && NEAR(o[1], 20.0f));
    CHECK(NEAR(w[0] * w[5] - w[1] * w[4], -4.0f));
}

static void test_pos_null_then_real(void)
{
    static g3p_pool_t p;
    float pos[3] = { 50.0f, 60.0f, 2.0f };
    g3p_slot_t *s;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x5000, "cop", NULL, 0);
    if (!s) { CHECK(0); return; }
    g3p_step(s, G3P_WALK, 1.0f, 1.0f, 1.0f, 0.05f, NULL);
    /* the first real place after none is no jump */
    CHECK(g3p_pool_get(&p, 0x5000, "cop", pos, 1) == s && s->clip == G3P_WALK && s->t > 0.0f && s->have_pos);
    /* a NULL place keeps the last one */
    CHECK(g3p_pool_get(&p, 0x5000, "cop", NULL, 2) == s && NEAR(s->pos[0], 50.0f) && s->t > 0.0f);
    pos[0] += 3.0f;
    CHECK(g3p_pool_get(&p, 0x5000, "cop", pos, 3) == s && s->clip == -1);   /* a real jump still resets */
}

static void test_speed_note(void)
{
    g3p_slot_t s;
    float pos[3] = { 10.0f, 10.0f, 2.0f };
    int i;
    slot_new(&s);
    CHECK(g3p_speed_note(&s, pos, 100, 30) == 0.0f && s.spd_n == 1);
    CHECK(g3p_speed_note(&s, pos, 100, 30) == 0.0f);                 /* the same tick: nothing new */
    pos[1] += 1.0f / 64.0f;                                         /* a walker's tick: 0.47 blocks/s */
    CHECK(NEAR4(g3p_speed_note(&s, pos, 101, 30), 30.0f / 64.0f));   /* the first measure sets it */
    pos[1] += 1.0f / 32.0f;
    CHECK(NEAR4(g3p_speed_note(&s, pos, 102, 30), 30.0f / 64.0f + (30.0f / 32.0f - 30.0f / 64.0f) / 3.0f));
    pos[2] += 5.0f;                                                 /* up or down is not over the ground */
    {
        float v = s.speed;
        CHECK(NEAR4(g3p_speed_note(&s, pos, 103, 30), v - v / 3.0f));
    }
    pos[0] += 1.0f / 16.0f, pos[1] += 1.0f / 16.0f;                 /* two ticks apart: over both */
    {
        float v = s.speed, w = sqrtf(2.0f) / 16.0f * 30.0f / 2.0f;
        CHECK(NEAR4(g3p_speed_note(&s, pos, 105, 30), v + (w - v) / 3.0f));
    }
    {
        float v = s.speed;
        pos[0] += 9.0f;                                             /* a gap of 3 ticks: starts again, speed kept */
        CHECK(g3p_speed_note(&s, pos, 108, 30) == v && s.spd_n == 1);
    }
    for (i = 0; i < 40; i++) g3p_speed_note(&s, pos, 109 + (uint64_t)i, 30);
    CHECK(s.speed < 1e-3f);                                         /* standing: down to 0 */
}

/* ---- stage 1's output, frozen before stage 2 (the golden numbers) -------- */

/* A third clip for the golden three-clip mix: the child turns about y, the root moves. */
static g3p_key_t gold_x_root[2] = { { 0.0f, { 0, 0, 0, 1 }, { 0.1f, -0.2f, 0.9f } },
                                    { 0.5f, { 0, 0, 0, 1 }, { 0.3f, 0.4f, 1.1f } } };
static g3p_key_t gold_x_child[2] = { { 0.0f, { 0, 0.258819f, 0, 0.965926f }, { 0, 0, 0 } },
                                     { 0.5f, { 0, -0.5f, 0, 0.866025f }, { 0, 0, 0 } } };
static g3p_track_t gold_x_tracks[2] = { { "root", 2, 1, gold_x_root }, { "child", 2, 0, gold_x_child } };
static const g3p_anim_t gold_x = { "gold_x", 0.5f, 2, gold_x_tracks };

#define GOLD_POSES 16
#define GOLD_STEPS 10
#define GOLD_STEP_VALS 11

/* the golden inputs: test_walk and test_idle at 0, 0.37 and duration + 0.2; a two-clip blend at 0.5; a three-clip mix
 * with cmix 0.3; each with drop_root_xy 0 then 1. Out: bones 0..2's palette then world. */
static void gold_poses(const g3p_cache_t *c, float out[GOLD_POSES][6][12])
{
    const g3p_model_t *m = g3p_model(c, "testped");
    const g3p_anim_t *w = g3p_anim(c, "test_walk"), *i = g3p_anim(c, "test_idle");
    struct { const g3p_anim_t *a; float t; const g3p_anim_t *b; float tb; const g3p_anim_t *c; float tc, bl, cm; } in[8] = {
        { w, 0.0f, NULL, 0, NULL, 0, 0, 0 },  { w, 0.37f, NULL, 0, NULL, 0, 0, 0 }, { w, 1.2f, NULL, 0, NULL, 0, 0, 0 },
        { i, 0.0f, NULL, 0, NULL, 0, 0, 0 },  { i, 0.37f, NULL, 0, NULL, 0, 0, 0 }, { i, 2.2f, NULL, 0, NULL, 0, 0, 0 },
        { w, 0.37f, i, 0.8f, NULL, 0, 0.5f, 0 },
        { w, 0.37f, i, 0.8f, &gold_x, 0.2f, 0.6f, 0.3f },
    };
    int k, d, b;
    for (k = 0; k < 8; k++)
        for (d = 0; d < 2; d++) {
            float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12];
            g3p_pose_blend(m, in[k].a, in[k].t, in[k].b, in[k].tb, in[k].c, in[k].tc, in[k].bl, in[k].cm, d, pal, world);
            for (b = 3; b < G3P_MAX_BONES; b++)
                if (!is_identity(pal[b], 0.0f) || !is_identity(world[b], 0.0f)) CHECK(0);
            for (b = 0; b < 3; b++) {
                memcpy(out[2 * k + d][b], pal[b], sizeof pal[b]);
                memcpy(out[2 * k + d][3 + b], world[b], sizeof world[b]);
            }
        }
}

/* ten steps of a slot through a fade, a third clip, a turn back, a fourth clip and the end of the fade; out: clip,
 * prev_clip, prev2_clip, t, prev_t, prev2_t, rate, prev_rate, prev2_rate, blend, prev2_mix after each; states (may
 * be NULL): the slot after each */
static void gold_steps(float out[GOLD_STEPS][GOLD_STEP_VALS], g3p_slot_t states[GOLD_STEPS])
{
    static const float dur[G3P_CLIPS] = { 2.0f, 1.0f, 0.6f, 0.45f };
    static const struct { int clip; float speed, dt; } st[GOLD_STEPS] = {
        { G3P_IDLE, 0.0f, 0.033f }, { G3P_WALK, 0.8f, 0.05f }, { G3P_WALK, 1.0f, 0.05f }, { G3P_RUN, 2.5f, 0.04f },
        { G3P_RUN, 2.5f, 0.2f },    { G3P_WALK, 1.0f, 0.03f }, { G3P_RUN, 3.0f, 0.03f }, { G3P_SPRINT, 5.0f, 0.02f },
        { G3P_IDLE, 0.0f, 0.02f },  { G3P_IDLE, 0.0f, 0.1f },
    };
    g3p_slot_t s;
    int k;
    slot_new(&s);
    for (k = 0; k < GOLD_STEPS; k++) {
        g3p_step(&s, st[k].clip, st[k].speed, 1.25f, 0.8f, st[k].dt, dur);
        out[k][0] = (float)s.clip, out[k][1] = (float)s.prev_clip, out[k][2] = (float)s.prev2_clip;
        out[k][3] = s.t, out[k][4] = s.prev_t, out[k][5] = s.prev2_t;
        out[k][6] = s.rate, out[k][7] = s.prev_rate, out[k][8] = s.prev2_rate;
        out[k][9] = s.blend, out[k][10] = s.prev2_mix;
        if (states) states[k] = s;
    }
}

/* the numbers stage 1 gave on the golden inputs, printed once before any stage-2 edit (bd88873) */
static const float GOLD_POSE[GOLD_POSES][6][12] = {
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.370000005f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.835807323f, -0.549022853f, 0.0f, 0.0f, 0.549022853f, 0.835807323f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.200000048f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.95105648f, -0.309017062f, 0.0f, 0.0f, 0.309017062f, 0.95105648f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 2.0f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.429786861f, 0.0f, 0.286524564f, 0.958072901f, 0.0628906488f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.429786861f, 0.0f, 0.286524564f, 0.958072901f, 0.0628906488f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.0f, 0.0f, 0.286524564f, 0.958072901f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, -0.143262282f, 0.0f, 0.286524564f, 0.958072901f, 1.97903645f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.429786861f, 0.0f, 0.286524564f, 0.958072901f, 0.0628906488f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.429786861f, 0.0f, 0.286524564f, 0.958072901f, 0.0628906488f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, 0.0f, 0.0f, 0.286524564f, 0.958072901f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.958072901f, -0.286524564f, -0.143262282f, 0.0f, 0.286524564f, 0.958072901f, 1.97903645f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.234651774f, 0.0f, 0.156434521f, 0.987688303f, 0.0184675455f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.234651774f, 0.0f, 0.156434521f, 0.987688303f, 0.0184675455f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.0f, 0.0f, 0.156434521f, 0.987688303f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, -0.0782172605f, 0.0f, 0.156434521f, 0.987688303f, 1.99384415f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.234651774f, 0.0f, 0.156434521f, 0.987688303f, 0.0184675455f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.234651774f, 0.0f, 0.156434521f, 0.987688303f, 0.0184675455f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, 0.0f, 0.0f, 0.156434521f, 0.987688303f, 1.5f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.987688303f, -0.156434521f, -0.0782172605f, 0.0f, 0.156434521f, 0.987688303f, 1.99384415f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.185000002f, 0.0f, 0.0f, 1.0f, -0.5f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, -0.0694918036f, 0.286216915f, 0.907079577f, -0.308685213f, 0.648027837f, 0.0463278666f, 0.308685213f, 0.950035334f, -0.425053f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, -0.0694918036f, 0.286216915f, 0.907079577f, -0.308685213f, 0.648027837f, 0.0463278666f, 0.308685213f, 0.950035334f, -0.425053f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.185000002f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, 0.0f, 0.286216915f, 0.907079577f, -0.308685213f, 0.185000002f, 0.0463278666f, 0.308685213f, 0.950035334f, 1.0f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, 0.0231639333f, 0.286216915f, 0.907079577f, -0.308685213f, 0.0306573957f, 0.0463278666f, 0.308685213f, 0.950035334f, 1.47501767f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -0.5f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, -0.0694918036f, 0.286216915f, 0.907079577f, -0.308685213f, 0.463027835f, 0.0463278666f, 0.308685213f, 0.950035334f, -0.425053f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, -0.0694918036f, 0.286216915f, 0.907079577f, -0.308685213f, 0.463027835f, 0.0463278666f, 0.308685213f, 0.950035334f, -0.425053f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, 0.0f, 0.286216915f, 0.907079577f, -0.308685213f, 0.0f, 0.0463278666f, 0.308685213f, 0.950035334f, 1.0f, },
        { 0.957044184f, -0.286216915f, 0.0463278666f, 0.0231639333f, 0.286216915f, 0.907079577f, -0.308685213f, -0.154342607f, 0.0463278666f, 0.308685213f, 0.950035334f, 1.47501767f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0324000046f, 0.0f, 1.0f, 0.0f, 0.15519999f, 0.0f, 0.0f, 1.0f, -0.403599977f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.0145419538f, 0.227240846f, 0.937476456f, -0.263627648f, 0.550641477f, 0.0501045696f, 0.259096146f, 0.964551032f, -0.350426555f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.0145419538f, 0.227240846f, 0.937476456f, -0.263627648f, 0.550641477f, 0.0501045696f, 0.259096146f, 0.964551032f, -0.350426555f, },
        { 1.0f, 0.0f, 0.0f, 0.0324000046f, 0.0f, 1.0f, 0.0f, 0.15519999f, 0.0f, 0.0f, 1.0f, 0.596400023f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.0324000046f, 0.227240846f, 0.937476456f, -0.263627648f, 0.15519999f, 0.0501045696f, 0.259096146f, 0.964551032f, 1.09640002f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.0383526869f, 0.227240846f, 0.937476456f, -0.263627648f, 0.0233861655f, 0.0501045696f, 0.259096146f, 0.964551032f, 1.57867551f, },
    },
    {
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -0.403599977f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, -0.0178580508f, 0.227240846f, 0.937476456f, -0.263627648f, 0.395441473f, 0.0501045696f, 0.259096146f, 0.964551032f, -0.350426555f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, -0.0178580508f, 0.227240846f, 0.937476456f, -0.263627648f, 0.395441473f, 0.0501045696f, 0.259096146f, 0.964551032f, -0.350426555f, },
        { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.596400023f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.0f, 0.227240846f, 0.937476456f, -0.263627648f, 0.0f, 0.0501045696f, 0.259096146f, 0.964551032f, 1.09640002f, },
        { 0.972548783f, -0.232394353f, 0.0119053666f, 0.00595268328f, 0.227240846f, 0.937476456f, -0.263627648f, -0.131813824f, 0.0501045696f, 0.259096146f, 0.964551032f, 1.57867551f, },
    },
};
static const float GOLD_STEP[GOLD_STEPS][GOLD_STEP_VALS] = {
    { 0.0f, -1.0f, -1.0f, 0.0329999998f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, },
    { 1.0f, 0.0f, -1.0f, 0.0400000028f, 0.0830000043f, 0.0f, 0.800000012f, 1.0f, 1.0f, 0.666666687f, 0.0f, },
    { 1.0f, 0.0f, -1.0f, 0.0900000036f, 0.133000001f, 0.0f, 1.0f, 1.0f, 1.0f, 0.333333373f, 0.0f, },
    { 2.0f, 1.0f, 0.0f, 0.134000003f, 0.129999995f, 0.173000008f, 2.0f, 1.0f, 1.0f, 0.733333349f, 0.333333373f, },
    { 2.0f, 1.0f, 0.0f, 0.333999991f, 0.229999989f, 0.273000002f, 2.0f, 1.0f, 1.0f, 0.0666667223f, 0.333333373f, },
    { 1.0f, 2.0f, 1.0f, 0.586666584f, 0.393999994f, 0.25999999f, 1.0f, 2.0f, 1.0f, 0.800000012f, 0.0454545803f, },
    { 2.0f, 2.0f, 1.0f, 0.453999996f, 0.453999996f, 0.616666555f, 2.0f, 2.0f, 1.0f, 0.800000012f, 0.207547158f, },
    { 3.0f, 2.0f, 2.0f, 0.380499959f, 0.493999988f, 0.493999988f, 2.0f, 2.0f, 2.0f, 0.866666675f, 0.23981899f, },
    { 0.0f, 2.0f, 2.0f, 0.0199999996f, 0.533999979f, 0.533999979f, 1.0f, 2.0f, 2.0f, 0.866666675f, 0.23981899f, },
    { 0.0f, 2.0f, 2.0f, 0.120000005f, 0.733999968f, 0.733999968f, 1.0f, 2.0f, 2.0f, 0.200000048f, 0.23981899f, },
};

static void test_stage1_golden(const g3p_cache_t *c)
{
    static float pose[GOLD_POSES][6][12], step[GOLD_STEPS][GOLD_STEP_VALS];
    int k, r, j, bad = 0;
    if (!g3p_model(c, "testped")) { CHECK(0); return; }
    gold_poses(c, pose);
    gold_steps(step, NULL);
    for (k = 0; k < GOLD_POSES; k++)
        for (r = 0; r < 6; r++)
            for (j = 0; j < 12; j++)
                if (!(fabsf(pose[k][r][j] - GOLD_POSE[k][r][j]) <= 1e-6f)) {
                    if (bad++ < 8) printf("FAIL golden pose %d %s %d [%d]: %.9g, frozen %.9g\n", k / 2,
                                          r < 3 ? "palette" : "world", r % 3, j, (double)pose[k][r][j],
                                          (double)GOLD_POSE[k][r][j]);
                }
    for (k = 0; k < GOLD_STEPS; k++)
        for (j = 0; j < GOLD_STEP_VALS; j++)
            if (!(fabsf(step[k][j] - GOLD_STEP[k][j]) <= 1e-6f)) {
                if (bad++ < 8) printf("FAIL golden step %d value %d: %.9g, frozen %.9g\n", k, j, (double)step[k][j],
                                      (double)GOLD_STEP[k][j]);
            }
    CHECK(bad == 0);
}

/* ---- stage 2: one-shot clips, held frames, upper-body layers, root modes, the scale blend ---- */

/* A synthetic 16-bone skeleton laid out as GTA III's (the cop's order): Swaist the root, the legs under it, Smid with
 * 8 bones under it. Each bind local turns a little and moves; inv is the bind world's inverse. */
static const struct { const char *name; int parent; } syn_bones[16] = {
    { "Swaist", -1 },     { "Supperlegr", 0 }, { "Slowerlegr", 1 }, { "Sfootr", 2 },       { "Supperlegl", 0 },
    { "Slowerlegl", 4 },  { "Sfootl", 5 },     { "Smid", 0 },       { "Storso", 7 },       { "Shead", 8 },
    { "Supperarmr", 8 },  { "Slowerarmr", 10 }, { "SRhand", 11 },   { "Supperarml", 8 },   { "Slowerarml", 13 },
    { "SLhand", 14 },
};
#define SYN_UPPER 0xFF80u                       /* Smid (7) and the 8 bones under it */

static g3p_model_t syn;

/* a unit quaternion: angle about the (normalised) axis */
static void axis_quat(float ax, float ay, float az, float ang, float q[4])
{
    float n = sqrtf(ax * ax + ay * ay + az * az), s = sinf(ang / 2) / n;
    q[0] = ax * s, q[1] = ay * s, q[2] = az * s, q[3] = cosf(ang / 2);
}

static void quat_mat(const float q[4], const float t[3], float m[12])
{
    float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = 1 - 2 * (y * y + z * z), m[1] = 2 * (x * y - z * w), m[2] = 2 * (x * z + y * w), m[3] = t[0];
    m[4] = 2 * (x * y + z * w), m[5] = 1 - 2 * (x * x + z * z), m[6] = 2 * (y * z - x * w), m[7] = t[1];
    m[8] = 2 * (x * z - y * w), m[9] = 2 * (y * z + x * w), m[10] = 1 - 2 * (x * x + y * y), m[11] = t[2];
}

static void rigid_inverse(const float m[12], float o[12])
{
    int r, c;
    for (r = 0; r < 3; r++)
        for (c = 0; c < 3; c++) o[4 * r + c] = m[4 * c + r];
    for (r = 0; r < 3; r++) o[4 * r + 3] = -(o[4 * r] * m[3] + o[4 * r + 1] * m[7] + o[4 * r + 2] * m[11]);
}

static void syn_build(void)
{
    float world[16][12];
    int i;
    memset(&syn, 0, sizeof syn);
    strcpy(syn.name, "syn");
    strcpy(syn.group, "man");
    syn.nbones = 16;
    for (i = 0; i < 16; i++) {
        g3p_bone_t *b = &syn.bones[i];
        float q[4], t[3] = { 0.05f * (float)(i % 3), 0.1f + 0.02f * (float)i, 0.3f - 0.01f * (float)i };
        strcpy(b->name, syn_bones[i].name);
        b->parent = syn_bones[i].parent;
        axis_quat(1.0f + (float)i, 0.5f, -0.25f * (float)i, 0.1f + 0.05f * (float)i, q);
        quat_mat(q, t, b->local);
        if (b->parent < 0) memcpy(world[i], b->local, sizeof world[i]);
        else mul(world[b->parent], b->local, world[i]);
        rigid_inverse(world[i], b->inv);
    }
}

/* clips built here: up to 16 tracks of 3 keys (times 0, duration / 2, duration) */
typedef struct {
    g3p_anim_t a;
    g3p_track_t tr[16];
    g3p_key_t k[16][3];
} syn_clip_t;

/* a clip keying the bones in mask (by name, in reverse order: the lookup by name is tested), seed varies the turns;
 * root_trans: the root's track moves from (0.1, 0.2, 0.3) */
static void syn_clip(syn_clip_t *c, const char *name, float dur, uint32_t mask, float seed, int root_trans)
{
    int i, k, n = 0;
    memset(c, 0, sizeof *c);
    strcpy(c->a.name, name);
    c->a.duration = dur;
    c->a.tracks = c->tr;
    for (i = 15; i >= 0; i--) {
        g3p_track_t *t = &c->tr[n];
        if (!(mask >> i & 1u)) continue;
        strcpy(t->bone, syn_bones[i].name);
        t->nkeys = 3;
        t->has_trans = i == 0 && root_trans;
        t->keys = c->k[n];
        for (k = 0; k < 3; k++) {
            g3p_key_t *key = &c->k[n][k];
            key->time = dur * (float)k / 2.0f;
            axis_quat(0.3f + seed, 1.0f + 0.1f * (float)i, 0.2f * (float)k - 0.3f, seed * (0.4f + 0.3f * (float)k)
                      + 0.07f * (float)i, key->q);
            if (t->has_trans) {
                key->t[0] = 0.1f + 0.05f * (float)k * seed;
                key->t[1] = 0.2f + 0.4f * (float)k;
                key->t[2] = 0.3f - 0.1f * (float)k;
            }
        }
        n++;
    }
    c->a.ntracks = (uint32_t)n;
}

/* a quaternion equal up to sign */
static int same_rot(const float a[4], const float b[4], float tol)
{
    float d = fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return d > 1.0f - tol;
}

static int near_mats(float a[G3P_MAX_BONES][12], float b[G3P_MAX_BONES][12], float tol)
{
    int i, k;
    for (i = 0; i < G3P_MAX_BONES; i++)
        for (k = 0; k < 12; k++)
            if (!(fabsf(a[i][k] - b[i][k]) <= tol)) return 0;
    return 1;
}

/* the stage-2 path (sample each clip, mix the old pose, mix it over the new, pose) against g3p_pose_blend */
static int locals_vs_blend(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
                           const g3p_anim_t *c, float tc, float blend, float cmix, int drop)
{
    float pa[G3P_MAX_BONES][12], wa[G3P_MAX_BONES][12], pb[G3P_MAX_BONES][12], wb[G3P_MAX_BONES][12];
    g3p_locals_t la, lb, lc;
    g3p_pose_blend(m, a, t, b, tb, c, tc, blend, cmix, drop, pa, wa);
    g3p_locals(m, a, t, G3P_LOOP, &la);
    if (b && blend > 0.0f) {
        g3p_locals(m, b, tb, G3P_LOOP, &lb);
        if (c) {
            g3p_locals(m, c, tc, G3P_LOOP, &lc);
            g3p_locals_mix(m, &lb, &lc, cmix, G3P_ALL_BONES);
        }
        g3p_locals_mix(m, &la, &lb, blend, G3P_ALL_BONES);
    }
    g3p_locals_pose(m, &la, drop ? G3P_ROOT_DROP_XY : G3P_ROOT_KEEP, pb, wb);
    return near_mats(pa, pb, 1e-5f) && near_mats(wa, wb, 1e-5f);
}

static void test_locals_match_pose_blend(const g3p_cache_t *cache)
{
    const g3p_model_t *m = g3p_model(cache, "testped");
    const g3p_anim_t *w = g3p_anim(cache, "test_walk"), *i = g3p_anim(cache, "test_idle");
    static syn_clip_t walk, up, full;
    float pal[G3P_MAX_BONES][12];
    int d;
    if (!m || !w || !i) { CHECK(0); return; }
    /* the Step 1 golden inputs, on the fixture */
    for (d = 0; d < 2; d++) {
        CHECK(locals_vs_blend(m, w, 0.0f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, w, 0.37f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, w, 1.2f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, i, 0.0f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, i, 0.37f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, i, 2.2f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(m, w, 0.37f, i, 0.8f, NULL, 0, 0.5f, 0, d));
        CHECK(locals_vs_blend(m, w, 0.37f, i, 0.8f, &gold_x, 0.2f, 0.6f, 0.3f, d));
        CHECK(locals_vs_blend(m, NULL, 0.0f, NULL, 0, NULL, 0, 0, 0, d));
    }
    /* past the skeleton's 3 bones: the identity rotation, no translation */
    {
        g3p_locals_t l;
        int k, ok = 1;
        memset(&l, 0x7f, sizeof l);
        g3p_locals(m, w, 0.37f, G3P_LOOP, &l);
        for (k = 3; k < G3P_MAX_BONES; k++)
            ok &= l.q[k][0] == 0.0f && l.q[k][1] == 0.0f && l.q[k][2] == 0.0f && l.q[k][3] == 1.0f && l.t[k][0] == 0.0f
                  && l.t[k][1] == 0.0f && l.t[k][2] == 0.0f;
        CHECK(ok);
    }
    /* the synthetic skeleton: bones with no track keep the bind, the lookup is by name */
    syn_build();
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&up, "up", 0.8f, SYN_UPPER, 0.9f, 0);
    syn_clip(&full, "full", 1.5f, G3P_ALL_BONES, -0.6f, 1);
    for (d = 0; d < 2; d++) {
        CHECK(locals_vs_blend(&syn, &walk.a, 0.3f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(&syn, &up.a, 0.7f, NULL, 0, NULL, 0, 0, 0, d));
        CHECK(locals_vs_blend(&syn, &walk.a, 0.3f, &up.a, 0.2f, NULL, 0, 0.4f, 0, d));
        CHECK(locals_vs_blend(&syn, &up.a, 0.3f, &walk.a, 1.7f, &full.a, -0.4f, 0.8f, 0.55f, d));
    }
    /* the bind pose: the identity palette */
    {
        g3p_locals_t l;
        int k;
        g3p_locals(&syn, NULL, 0.0f, G3P_HOLD, &l);
        g3p_locals_pose(&syn, &l, G3P_ROOT_KEEP, pal, NULL);
        for (k = 0; k < G3P_MAX_BONES; k++) CHECK(is_identity(pal[k], 1e-5f));
    }
}

static void test_hold_at_end(void)
{
    static syn_clip_t walk;
    g3p_locals_t l;
    int i;
    syn_build();
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    /* HOLD at the end and past it: the last key, the root's translation included */
    for (int pass = 0; pass < 3; pass++) {
        float t = pass == 0 ? 1.0f : pass == 1 ? 6.0f : INFINITY;
        int ok = 1;
        g3p_locals(&syn, &walk.a, t, G3P_HOLD, &l);
        for (i = 0; i < 16; i++) {
            const g3p_key_t *last = &walk.k[15 - i][2];      /* bone i's track is the (15 - i)th */
            ok &= same_rot(l.q[i], last->q, 1e-6f);
        }
        ok &= NEAR(l.t[0][0], walk.k[15][2].t[0]) && NEAR(l.t[0][1], walk.k[15][2].t[1])
              && NEAR(l.t[0][2], walk.k[15][2].t[2]);
        CHECK(ok);
    }
    /* before the start: the first key; NaN samples 0 */
    g3p_locals(&syn, &walk.a, -3.0f, G3P_HOLD, &l);
    CHECK(same_rot(l.q[4], walk.k[11][0].q, 1e-6f) && NEAR(l.t[0][1], 0.2f));
    g3p_locals(&syn, &walk.a, NAN, G3P_HOLD, &l);
    CHECK(same_rot(l.q[4], walk.k[11][0].q, 1e-6f) && NEAR(l.t[0][1], 0.2f));
    g3p_locals(&syn, &walk.a, NAN, G3P_LOOP, &l);
    CHECK(same_rot(l.q[4], walk.k[11][0].q, 1e-6f) && NEAR(l.t[0][1], 0.2f));
    /* LOOP at the end wraps to the first key */
    g3p_locals(&syn, &walk.a, 1.0f, G3P_LOOP, &l);
    {
        int ok = 1;
        for (i = 0; i < 16; i++) ok &= same_rot(l.q[i], walk.k[15 - i][0].q, 1e-6f);
        CHECK(ok && NEAR(l.t[0][1], 0.2f));
    }
    /* a bone without a track (a leg, and the root, in an upper-body clip) keeps its bind local */
    {
        static syn_clip_t up;
        float m[12];
        int ok = 1, b;
        syn_clip(&up, "up", 0.8f, SYN_UPPER, 0.9f, 0);
        g3p_locals(&syn, &up.a, 0.8f, G3P_HOLD, &l);
        for (b = 0; b < 3; b++) {
            quat_mat(l.q[b], l.t[b], m);
            for (i = 0; i < 12; i++) ok &= fabsf(m[i] - syn.bones[b].local[i]) < 1e-5f;
        }
        CHECK(ok);
    }
}

static void test_phase_clamp(void)
{
    static syn_clip_t walk;
    syn_build();
    syn_clip(&walk, "walk", 1.6f, G3P_ALL_BONES, 0.4f, 1);
    CHECK(g3p_once_time(&walk.a, -1.0f) == 0.0f);
    CHECK(NEAR(g3p_once_time(&walk.a, 0.5f), 0.8f));
    CHECK(NEAR(g3p_once_time(&walk.a, 2.0f), 1.6f));
    CHECK(g3p_once_time(&walk.a, NAN) == 0.0f);
    CHECK(g3p_once_time(NULL, 0.5f) == 0.0f);
    CHECK(g3p_game_phase(3, 1.0f, 2, 8) == 0.4375f);
    CHECK(g3p_game_phase(7, 5.0f, 2, 8) == 1.0f);
    CHECK(g3p_game_phase(0, 0.0f, 0, 8) == -1.0f);
    CHECK(g3p_game_phase(0, 0.0f, 2, 0) == -1.0f && g3p_game_phase(-1, 0.0f, 2, 8) == -1.0f);
    CHECK(g3p_game_phase(0, 0.0f, 2, 8) == 0.0f && g3p_game_phase(2, -4.0f, 2, 8) == 0.25f);
    CHECK(g3p_game_phase(12, 0.0f, 2, 8) == 1.0f && g3p_game_phase(1, NAN, 2, 4) == 0.25f);
}

static void test_subtree_mask(void)
{
    syn_build();
    CHECK(g3p_subtree_mask(&syn, "Smid") == SYN_UPPER);
    CHECK(__builtin_popcount(g3p_subtree_mask(&syn, "Smid")) == 9);
    CHECK(g3p_subtree_mask(&syn, "sMID") == SYN_UPPER);
    CHECK(g3p_subtree_mask(&syn, "nope") == 0);
    CHECK(g3p_subtree_mask(&syn, "Swaist") == 0xFFFFu);
    CHECK(g3p_subtree_mask(&syn, "Supperlegl") == 0x70u);
    CHECK(g3p_subtree_mask(&syn, "SLhand") == 0x8000u);
    CHECK(g3p_subtree_mask(NULL, "Smid") == 0 && g3p_subtree_mask(&syn, NULL) == 0);
    {
        static syn_clip_t c;
        syn_clip(&c, "c", 1.0f, 0x0F81u, 0.2f, 0);          /* the root, Smid, Storso, Shead, the right upper arm */
        CHECK(g3p_anim_mask(&syn, &c.a) == 0x0F81u);
        CHECK((g3p_anim_mask(&syn, &c.a) & g3p_subtree_mask(&syn, "Smid")) == 0x0F80u);
        c.tr[0].nkeys = 0;                                   /* a track with no keys does not count (Slowerarmr's) */
        CHECK(g3p_anim_mask(&syn, &c.a) == 0x0781u && g3p_anim_mask(&syn, NULL) == 0);
    }
}

/* a partial upper clip over a walk: masked bones from the upper clip, the rest the walk's untouched */
static void layer_case(const g3p_anim_t *upper, uint32_t mask)
{
    static syn_clip_t walk;
    g3p_locals_t base, up, mixed;
    int i, legs_ok = 1, upper_ok = 1;
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    g3p_locals(&syn, &walk.a, 0.3f, G3P_LOOP, &base);
    g3p_locals(&syn, upper, 0.45f, G3P_HOLD, &up);
    mixed = base;
    g3p_locals_mix(&syn, &mixed, &up, 1.0f, mask);
    for (i = 0; i < 16; i++) {
        if (SYN_UPPER >> i & 1u) {
            upper_ok &= same_rot(mixed.q[i], up.q[i], 1e-6f);
            upper_ok &= NEAR(mixed.t[i][0], up.t[i][0]) && NEAR(mixed.t[i][1], up.t[i][1]) && NEAR(mixed.t[i][2], up.t[i][2]);
        } else {
            legs_ok &= !memcmp(mixed.q[i], base.q[i], sizeof base.q[i]) && !memcmp(mixed.t[i], base.t[i], sizeof base.t[i]);
        }
    }
    CHECK(legs_ok);
    CHECK(upper_ok);
}

static void test_layer_legs_from_base(void)
{
    static syn_clip_t up;
    syn_build();
    syn_clip(&up, "up", 0.8f, SYN_UPPER, 0.9f, 0);
    CHECK((g3p_anim_mask(&syn, &up.a) & g3p_subtree_mask(&syn, "Smid")) == SYN_UPPER);
    layer_case(&up.a, g3p_anim_mask(&syn, &up.a) & g3p_subtree_mask(&syn, "Smid"));
    /* without the mask, the partial clip's missing bones would take the bind (the legs lying down): the mask is
     * what keeps them */
    {
        static syn_clip_t walk;
        g3p_locals_t base, l;
        syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
        g3p_locals(&syn, &walk.a, 0.3f, G3P_LOOP, &base);
        g3p_locals(&syn, &up.a, 0.45f, G3P_HOLD, &l);
        CHECK(!same_rot(base.q[1], l.q[1], 1e-3f));
    }
}

static void test_layer_full_clip_upper(void)
{
    static syn_clip_t full;
    syn_build();
    syn_clip(&full, "full", 1.5f, G3P_ALL_BONES, -0.6f, 1);
    layer_case(&full.a, g3p_subtree_mask(&syn, "Smid"));
}

static void test_layer_weight(void)
{
    static syn_clip_t walk, up;
    g3p_locals_t base, l, mixed;
    float d0, dh, a0, ah;
    syn_build();
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&up, "up", 0.8f, SYN_UPPER, 0.9f, 0);
    g3p_locals(&syn, &walk.a, 0.3f, G3P_LOOP, &base);
    g3p_locals(&syn, &up.a, 0.45f, G3P_HOLD, &l);
    mixed = base;
    g3p_locals_mix(&syn, &mixed, &l, 0.5f, SYN_UPPER);
    /* Shead (9): halfway by slerp, the angle to each end the same, half the whole */
    d0 = fabsf(base.q[9][0] * l.q[9][0] + base.q[9][1] * l.q[9][1] + base.q[9][2] * l.q[9][2] + base.q[9][3] * l.q[9][3]);
    dh = fabsf(base.q[9][0] * mixed.q[9][0] + base.q[9][1] * mixed.q[9][1] + base.q[9][2] * mixed.q[9][2]
               + base.q[9][3] * mixed.q[9][3]);
    a0 = 2.0f * acosf(fminf(d0, 1.0f));
    ah = 2.0f * acosf(fminf(dh, 1.0f));
    CHECK(a0 > 0.2f && fabsf(ah - a0 / 2) < 1e-3f);
    dh = fabsf(l.q[9][0] * mixed.q[9][0] + l.q[9][1] * mixed.q[9][1] + l.q[9][2] * mixed.q[9][2] + l.q[9][3] * mixed.q[9][3]);
    CHECK(fabsf(2.0f * acosf(fminf(dh, 1.0f)) - a0 / 2) < 1e-3f);
    /* an unmasked bone (a leg) is untouched */
    CHECK(!memcmp(mixed.q[2], base.q[2], sizeof base.q[2]) && !memcmp(mixed.t[2], base.t[2], sizeof base.t[2]));
    /* w at or under 0 (or NaN) changes nothing; over 1 is 1 */
    mixed = base;
    g3p_locals_mix(&syn, &mixed, &l, 0.0f, G3P_ALL_BONES);
    g3p_locals_mix(&syn, &mixed, &l, -1.0f, G3P_ALL_BONES);
    g3p_locals_mix(&syn, &mixed, &l, NAN, G3P_ALL_BONES);
    CHECK(!memcmp(&mixed, &base, sizeof base));
    g3p_locals_mix(&syn, &mixed, &l, 7.0f, SYN_UPPER);
    CHECK(same_rot(mixed.q[9], l.q[9], 1e-6f));
}

static void test_root_modes(void)
{
    static syn_clip_t fall;
    g3p_locals_t l;
    float world[G3P_MAX_BONES][12], pal[G3P_MAX_BONES][12];
    int k;
    syn_build();
    syn_clip(&fall, "fall", 1.2f, G3P_ALL_BONES, 0.7f, 1);
    /* the fall's root goes from (0.2, 0.5, 0) to (0.35, 1.55, -0.9) */
    for (k = 0; k < 3; k++) {
        g3p_key_t *key = &fall.k[15][k];
        key->t[0] = 0.2f + 0.075f * (float)k, key->t[1] = 0.5f + 0.525f * (float)k, key->t[2] = -0.45f * (float)k;
    }
    g3p_locals(&syn, &fall.a, 0.6f, G3P_HOLD, &l);
    g3p_locals_pose(&syn, &l, G3P_ROOT_KEEP, pal, world);
    CHECK(NEAR(world[0][3], 0.275f) && NEAR(world[0][7], 1.025f) && NEAR(world[0][11], -0.45f));
    g3p_locals_pose(&syn, &l, G3P_ROOT_DROP_XY, NULL, world);
    CHECK(world[0][3] == 0.0f && world[0][7] == 0.0f && NEAR(world[0][11], -0.45f));
    /* held at its end: it lies at the clip's own height, -0.9, and nowhere else */
    g3p_locals(&syn, &fall.a, 9.0f, G3P_HOLD, &l);
    g3p_locals_pose(&syn, &l, G3P_ROOT_DROP_XY, pal, world);
    CHECK(world[0][3] == 0.0f && world[0][7] == 0.0f && NEAR(world[0][11], -0.9f));
    /* the children follow the root: Smid's world is the root's times its local */
    {
        float lm[12], e[12];
        int ok = 1;
        quat_mat(l.q[7], l.t[7], lm);
        mul(world[0], lm, e);
        for (k = 0; k < 12; k++) ok &= fabsf(e[k] - world[7][k]) < 1e-5f;
        CHECK(ok);
        mul(world[7], syn.bones[7].inv, e);
        for (k = 0, ok = 1; k < 12; k++) ok &= fabsf(e[k] - pal[7][k]) < 1e-5f;
        CHECK(ok);
    }
    for (k = (int)syn.nbones; k < G3P_MAX_BONES; k++) CHECK(is_identity(world[k], 0.0f));
    /* a skeleton of fewer bones (the first 9: the root, the legs, Smid, Storso): the bones from nbones up are the
     * identity in both outputs */
    {
        static g3p_model_t s9;
        int ok = 1;
        s9 = syn;
        s9.nbones = 9;
        g3p_locals(&s9, &fall.a, 0.6f, G3P_HOLD, &l);
        memset(world, 0x7f, sizeof world);
        memset(pal, 0x7f, sizeof pal);
        g3p_locals_pose(&s9, &l, G3P_ROOT_DROP_XY, pal, world);
        for (k = (int)s9.nbones; k < G3P_MAX_BONES; k++) ok &= is_identity(world[k], 0.0f) && is_identity(pal[k], 0.0f);
        CHECK(ok && !is_identity(world[8], 1e-3f));
    }
}

static void test_root_at(void)
{
    static syn_clip_t mv, still;
    float s[3], e[3];
    syn_build();
    syn_clip(&mv, "move", 1.0f, G3P_ALL_BONES, 0.3f, 1);
    /* the root track moves (+0.79, +0.30, -0.46) over the clip */
    for (int k = 0; k < 3; k++) {
        g3p_key_t *key = &mv.k[15][k];
        key->t[0] = 0.1f + 0.395f * (float)k, key->t[1] = 0.2f + 0.15f * (float)k, key->t[2] = 0.3f - 0.23f * (float)k;
    }
    g3p_root_at(&syn, &mv.a, 0.0f, G3P_HOLD, s);
    g3p_root_at(&syn, &mv.a, 1.0f, G3P_HOLD, e);
    CHECK(NEAR(s[0], 0.1f) && NEAR(s[1], 0.2f) && NEAR(s[2], 0.3f));
    CHECK(NEAR(e[0] - s[0], 0.79f) && NEAR(e[1] - s[1], 0.30f) && NEAR(e[2] - s[2], -0.46f));
    g3p_root_at(&syn, &mv.a, 0.5f, G3P_HOLD, e);
    CHECK(NEAR(e[0], 0.495f) && NEAR(e[1], 0.35f) && NEAR(e[2], 0.07f));
    g3p_root_at(&syn, &mv.a, 1.0f, G3P_LOOP, e);            /* looping, the end is the start */
    CHECK(NEAR(e[0], 0.1f) && NEAR(e[1], 0.2f) && NEAR(e[2], 0.3f));
    g3p_root_at(&syn, &mv.a, 5.0f, G3P_HOLD, e);
    CHECK(NEAR(e[0], 0.89f) && NEAR(e[1], 0.5f) && NEAR(e[2], -0.16f));
    /* no translation: 0 */
    syn_clip(&still, "still", 1.0f, G3P_ALL_BONES, 0.3f, 0);
    e[0] = e[1] = e[2] = 9.0f;
    g3p_root_at(&syn, &still.a, 0.5f, G3P_HOLD, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f && e[2] == 0.0f);
    e[0] = e[1] = e[2] = 9.0f;
    g3p_root_at(&syn, NULL, 0.5f, G3P_HOLD, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f && e[2] == 0.0f);
    e[0] = e[1] = e[2] = 9.0f;
    g3p_root_at(NULL, &mv.a, 0.5f, G3P_HOLD, e);
    CHECK(e[0] == 0.0f && e[1] == 0.0f && e[2] == 0.0f);
}

/* the root's track is bone 0's by name, not the first track with a translation: here Smid's track, translated, comes
 * before the root's */
static void test_root_at_bone0(void)
{
    static syn_clip_t c;
    const g3p_track_t *smid, *root;
    int k, ok = 1;
    syn_build();
    syn_clip(&c, "smid_first", 1.2f, G3P_ALL_BONES, 0.5f, 1);
    smid = &c.tr[15 - 7];                                   /* bone i's track is the (15 - i)th */
    root = &c.tr[15];
    CHECK(!strcmp(smid->bone, "Smid") && !strcmp(root->bone, "Swaist") && root->has_trans);
    c.tr[15 - 7].has_trans = 1;
    for (k = 0; k < 3; k++) {
        c.k[15 - 7][k].t[0] = 2.0f + (float)k, c.k[15 - 7][k].t[1] = -3.0f, c.k[15 - 7][k].t[2] = 4.0f - (float)k;
    }
    for (k = 0; k < 3; k++) {
        float t = 0.6f * (float)k, at[3];
        g3p_locals_t l;
        g3p_root_at(&syn, &c.a, t, G3P_HOLD, at);
        g3p_locals(&syn, &c.a, t, G3P_HOLD, &l);
        ok &= fabsf(at[0] - l.t[0][0]) <= 1e-6f && fabsf(at[1] - l.t[0][1]) <= 1e-6f && fabsf(at[2] - l.t[0][2]) <= 1e-6f;
        ok &= NEAR(at[1], 0.2f + 0.4f * (float)k);         /* the root track's, not Smid's -3 */
    }
    CHECK(ok);
}

static void test_scale_blend(void)
{
    static g3p_pool_t p;
    float pos[3] = { 5.0f, 5.0f, 2.0f }, a, b, step;
    g3p_slot_t *s;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x6000, "cop", pos, 0);
    if (!s) { CHECK(0); return; }
    CHECK(s->scale == 0.0f && s->scale_to == 0.0f);          /* not set yet */
    CHECK(g3p_scale_step(s, 0.1888f, 0.033f) == 0.1888f);    /* the first call snaps */
    CHECK(g3p_scale_step(s, 0.1888f, 0.033f) == 0.1888f);
    /* a new target: linear over 0.2 s */
    CHECK(NEAR(g3p_scale_step(s, 0.268f, 0.1f), (0.1888f + 0.268f) / 2));
    CHECK(NEAR(g3p_scale_step(s, 0.268f, 0.1f), 0.268f));
    CHECK(g3p_scale_step(s, 0.268f, 0.1f) == 0.268f);
    /* dt is clamped to 0..0.1: a long frame is one 0.1 s step; a negative one stands still */
    CHECK(NEAR(g3p_scale_step(s, 0.1888f, 5.0f), (0.1888f + 0.268f) / 2));
    CHECK(NEAR(g3p_scale_step(s, 0.1888f, -1.0f), (0.1888f + 0.268f) / 2));
    CHECK(NEAR(g3p_scale_step(s, 0.1888f, 0.1f), 0.1888f));
    /* a retarget mid-blend goes on from where it is, with no jump */
    g3p_scale_step(s, 0.268f, 0.05f);
    a = g3p_scale_step(s, 0.268f, 0.03f);
    step = (0.268f - 0.1888f) * 0.03f / G3P_SCALE_BLEND_S;
    b = g3p_scale_step(s, 0.15f, 0.03f);
    CHECK(fabsf(b - a) <= step + 1e-6f && b < a);
    CHECK(NEAR(b, a + (0.15f - a) * 0.03f / G3P_SCALE_BLEND_S));
    for (int i = 0; i < 10; i++) b = g3p_scale_step(s, 0.15f, 0.033f);
    CHECK(b == 0.15f);
    /* a slot reset (a jump) snaps again */
    pos[0] += 4.0f;
    s = g3p_pool_get(&p, 0x6000, "cop", pos, 1);
    CHECK(s && s->scale == 0.0f && s->scale_to == 0.0f);
    if (s) CHECK(g3p_scale_step(s, 0.268f, 0.033f) == 0.268f);
}

static void test_scale_step_unset(void)
{
    static g3p_pool_t p;
    float pos[3] = { 5.0f, 5.0f, 2.0f };
    g3p_slot_t fresh, *s;
    slot_new(&fresh);
    CHECK(g3p_scale_step(&fresh, NAN, 0.033f) == 0.0f);
    CHECK(g3p_scale_step(&fresh, -1.0f, 0.033f) == 0.0f);
    CHECK(g3p_scale_step(&fresh, INFINITY, 0.033f) == 0.0f && fresh.scale_to == 0.0f);   /* still not set */
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x7000, "cop", pos, 0);
    CHECK(s && g3p_scale_step(s, NAN, 0.033f) == 0.0f && g3p_scale_step(s, -1.0f, 0.033f) == 0.0f);
    CHECK(g3p_scale_step(NULL, NAN, 0.033f) == 0.0f);
    CHECK(g3p_scale_step(NULL, -1.0f, 0.033f) == 0.0f && g3p_scale_step(NULL, 0.0f, 0.033f) == 0.0f);
    CHECK(g3p_scale_step(NULL, 0.19f, 0.033f) == 0.19f);
    /* once set, a bad target keeps the scale */
    CHECK(g3p_scale_step(&fresh, 0.19f, 0.033f) == 0.19f && g3p_scale_step(&fresh, NAN, 0.033f) == 0.19f);
}

static void test_missing(const g3p_cache_t *c)
{
    static const char *const names[] = { "test_walk", "nope", "CAR_SIT" };
    static const char *const cased[] = { "TEST_WALK", "test_idle" };
    char buf[64], small[10];
    CHECK(g3p_missing(c, names, 3, buf, sizeof buf) == 2);
    CHECK(eq(buf, "nope, CAR_SIT"));
    CHECK(g3p_missing(c, names, 3, small, sizeof small) == 2);
    CHECK(strlen(small) == sizeof small - 1 && !strcmp(small + strlen(small) - 3, "..."));
    CHECK(g3p_missing(c, names, 1, buf, sizeof buf) == 0 && buf[0] == 0);   /* nothing missing: an empty list */
    /* exact names, as g3p_anim finds them: another case is missing */
    CHECK(g3p_missing(c, cased, 2, buf, sizeof buf) == 1 && eq(buf, "TEST_WALK"));
    CHECK(g3p_missing(NULL, names, 3, buf, sizeof buf) == 3 && eq(buf, "test_walk, nope, CAR_SIT"));
    CHECK(g3p_missing(c, names, 3, NULL, 0) == 2 && g3p_missing(c, NULL, 3, buf, sizeof buf) == 0);
}

/* the 10 golden steps' slots: g3p_slot_locals posed with DROP_XY is g3p_pose_slot's pose, a third clip mid-fade
 * included (a NULL sprint clip, then a real one) */
static void test_slot_locals_match_pose_slot(const g3p_cache_t *c)
{
    static float step[GOLD_STEPS][GOLD_STEP_VALS];
    g3p_slot_t states[GOLD_STEPS];
    const g3p_model_t *m = g3p_model(c, "testped");
    const g3p_anim_t *w = g3p_anim(c, "test_walk"), *i = g3p_anim(c, "test_idle");
    int k, pass, ok = 1, third = 0;
    if (!m || !w || !i) { CHECK(0); return; }
    gold_steps(step, states);
    for (pass = 0; pass < 2; pass++) {
        const g3p_anim_t *anim[G3P_CLIPS] = { i, w, &gold_x, pass ? w : NULL };
        for (k = 0; k < GOLD_STEPS; k++) {
            float pa[G3P_MAX_BONES][12], wa[G3P_MAX_BONES][12], pb[G3P_MAX_BONES][12], wb[G3P_MAX_BONES][12];
            g3p_locals_t l;
            third += states[k].prev2_clip >= 0 && states[k].blend > 0.0f;
            g3p_pose_slot(m, &states[k], anim, 1, pa, wa);
            g3p_slot_locals(m, &states[k], anim, &l);
            g3p_locals_pose(m, &l, G3P_ROOT_DROP_XY, pb, wb);
            if (!near_mats(pa, pb, 1e-5f) || !near_mats(wa, wb, 1e-5f)) { printf("FAIL slot locals step %d pass %d\n", k, pass); ok = 0; }
        }
    }
    CHECK(ok && third > 0);
}

/* two locals equal: rotations up to sign, component by component, and translations, within tol */
static int locals_near(const g3p_model_t *m, const g3p_locals_t *a, const g3p_locals_t *b, float tol)
{
    uint32_t i;
    int k;
    for (i = 0; i < m->nbones; i++) {
        float d = a->q[i][0] * b->q[i][0] + a->q[i][1] * b->q[i][1] + a->q[i][2] * b->q[i][2] + a->q[i][3] * b->q[i][3];
        float sg = d < 0.0f ? -1.0f : 1.0f;
        for (k = 0; k < 4; k++) if (!(fabsf(a->q[i][k] - sg * b->q[i][k]) <= tol)) return 0;
        for (k = 0; k < 3; k++) if (!(fabsf(a->t[i][k] - b->t[i][k]) <= tol)) return 0;
    }
    return 1;
}

static float quat_angle(const float a[4], const float b[4])
{
    float d = fabsf(a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]);
    return 2.0f * acosf(fminf(d, 1.0f));
}

static void test_act_key(void)
{
    static syn_clip_t c1, c2;
    g3p_act_t a = { &c1.a, 0.2f, G3P_LOOP, NULL, 0.0f, G3P_LOOP, G3P_ROOT_KEEP }, b;
    uint32_t k = g3p_act_key(&a), keys[8];
    int i, j, ok = 1;
    syn_build();
    syn_clip(&c1, "c1", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&c2, "c2", 1.0f, SYN_UPPER, 0.9f, 0);
    b = a;
    b.t = 0.9f, b.mode = G3P_HOLD, b.up_t = 0.3f, b.up_mode = G3P_HOLD;           /* times and modes are not the action */
    CHECK(g3p_act_key(&b) == k);
    keys[0] = k;
    b = a, b.a = &c2.a, keys[1] = g3p_act_key(&b);
    b = a, b.a = NULL, keys[2] = g3p_act_key(&b);
    b = a, b.up = &c2.a, keys[3] = g3p_act_key(&b);
    b = a, b.up = &c1.a, keys[4] = g3p_act_key(&b);
    b = a, b.root = G3P_ROOT_DROP_XY, keys[5] = g3p_act_key(&b);
    b = a, b.a = &c2.a, b.up = &c1.a, keys[6] = g3p_act_key(&b);                  /* the two clips swapped */
    b = a, b.a = NULL, b.up = NULL, b.root = G3P_ROOT_KEEP, keys[7] = g3p_act_key(&b);
    for (i = 0; i < 8; i++) {
        ok &= keys[i] != 0 && keys[i] != G3P_ACT_LOCO;
        for (j = 0; j < i; j++) if (keys[i] == keys[j] && !(i == 7 && j == 2)) ok = 0;
    }
    CHECK(ok && keys[7] == keys[2]);
    /* never 0 or LOCO, over many actions */
    {
        static syn_clip_t many[64];
        for (i = 0; i < 64; i++) {
            g3p_act_t x = { &many[i].a, 0.0f, G3P_LOOP, i & 1 ? &many[63 - i].a : NULL, 0.0f, G3P_LOOP,
                           i & 2 ? G3P_ROOT_DROP_XY : G3P_ROOT_KEEP };
            uint32_t kx = g3p_act_key(&x);
            ok &= kx != 0 && kx != G3P_ACT_LOCO;
        }
        CHECK(ok);
    }
}

/* one frame of the action layer: step, the action's pose at its time, finish; the drawn locals are act_last */
static void act_frame(g3p_slot_t *s, const g3p_act_t *act, uint32_t key, float dt, const float w_now[12],
                      float pal[G3P_MAX_BONES][12], float out_w[12], g3p_locals_t *now)
{
    g3p_locals_t l;
    g3p_act_step(s, key, dt);
    g3p_act_locals(&syn, act, &l);
    if (now) *now = l;
    g3p_act_finish(&syn, s, &l, act->root, w_now, pal, NULL, out_w);
}

static void test_act_fade(void)
{
    static syn_clip_t ca, cb;
    static g3p_slot_t s;
    g3p_act_t a = { NULL, 0.0f, G3P_LOOP, NULL, 0.0f, G3P_LOOP, G3P_ROOT_KEEP }, b;
    float pal[G3P_MAX_BONES][12], w[12], ow[12];
    g3p_locals_t a_last, bnow;
    uint32_t ka, kb;
    int f, i;
    syn_build();
    syn_clip(&ca, "ca", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&cb, "cb", 1.4f, G3P_ALL_BONES, -0.7f, 1);
    g3p_world_matrix(0.0f, (const float[3]){ 0, 0, 0 }, 0.0f, 1.0f, w);
    a.a = &ca.a;
    b = a, b.a = &cb.a, b.mode = G3P_HOLD;
    ka = g3p_act_key(&a), kb = g3p_act_key(&b);
    memset(&s, 0, sizeof s);
    for (f = 0; f < 12; f++) {                              /* A for 0.3 s */
        a.t = 0.025f * (float)f;
        act_frame(&s, &a, ka, 0.025f, w, pal, ow, NULL);
    }
    CHECK(s.act_have == 1 && s.act_fade == 0.0f && NEAR(s.act_age, 0.275f));
    a_last = s.act_last;
    /* B's first frame: A's last pose */
    b.t = 0.0f;
    act_frame(&s, &b, kb, 0.025f, w, pal, ow, &bnow);
    CHECK(s.act_fade == 1.0f && s.act_age == 0.0f && s.act_key == kb);
    CHECK(locals_near(&syn, &s.act_last, &a_last, 1e-6f));
    CHECK(!locals_near(&syn, &bnow, &a_last, 1e-2f));
    /* 0.075 s on: halfway, by slerp (the angle to each end half the whole), translations at the middle */
    for (f = 1; f <= 3; f++) {
        b.t = s.act_age + 0.025f;
        act_frame(&s, &b, kb, 0.025f, w, pal, ow, &bnow);
    }
    CHECK(fabsf(s.act_fade - 0.5f) < 1e-5f && NEAR(s.act_age, 0.075f));
    {
        int ok = 1;
        for (i = 0; i < 16; i++) {
            float whole = quat_angle(bnow.q[i], a_last.q[i]);
            ok &= fabsf(quat_angle(s.act_last.q[i], bnow.q[i]) - whole / 2) < 1e-3f
                  && fabsf(quat_angle(s.act_last.q[i], a_last.q[i]) - whole / 2) < 1e-3f;
            for (int k = 0; k < 3; k++) ok &= NEAR(s.act_last.t[i][k], (bnow.t[i][k] + a_last.t[i][k]) / 2);
        }
        CHECK(ok);
    }
    /* 0.15 s on, and after: B's own, exactly */
    for (f = 4; f <= 8; f++) {
        b.t = s.act_age + 0.025f;
        act_frame(&s, &b, kb, 0.025f, w, pal, ow, &bnow);
        if (f >= 6) CHECK(s.act_fade == 0.0f && !memcmp(&s.act_last, &bnow, sizeof bnow));
    }
    /* the same key goes on with no fade; dt is clamped to 0..0.1 */
    act_frame(&s, &b, kb, 5.0f, w, pal, ow, NULL);
    CHECK(NEAR(s.act_age, 0.2f + 0.1f) && s.act_fade == 0.0f);
    g3p_act_step(&s, kb, NAN);
    g3p_act_step(&s, kb, -1.0f);
    CHECK(NEAR(s.act_age, 0.3f));
}

/* a matrix's entries within tol */
static int near12(const float a[12], const float b[12], float tol)
{
    for (int k = 0; k < 12; k++) if (!(fabsf(a[k] - b[k]) <= tol)) return 0;
    return 1;
}

static void test_act_world_blend(void)
{
    static syn_clip_t ca, cb;
    static g3p_slot_t s;
    g3p_act_t a = { NULL, 0.0f, G3P_LOOP, NULL, 0.0f, G3P_LOOP, G3P_ROOT_DROP_XY }, b;
    const float pa[3] = { 10.0f, 20.0f, 2.0f }, pb[3] = { 10.6f, 19.2f, 3.0f }, pm[3] = { 10.3f, 19.6f, 2.5f };
    float pal[G3P_MAX_BONES][12], w_old[12], w_now[12], w_mid[12], ow[12];
    int f;
    syn_build();
    syn_clip(&ca, "ca", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&cb, "cb", 1.4f, G3P_ALL_BONES, -0.7f, 1);
    /* the placements are g3p_world_matrix's: mirrors (the map is y-down), the case the mix must handle */
    g3p_world_matrix(0.3f, pa, -1.0f, 0.18f, w_old);
    g3p_world_matrix(1.9f, pb, -1.0f, 0.26f, w_now);
    g3p_world_matrix(1.1f, pm, -1.0f, 0.22f, w_mid);
    a.a = &ca.a;
    b = a, b.a = &cb.a;
    memset(&s, 0, sizeof s);
    for (f = 0; f < 4; f++) act_frame(&s, &a, g3p_act_key(&a), 0.025f, w_old, pal, ow, NULL);
    CHECK(near12(ow, w_old, 0.0f) && near12(s.w_last, w_old, 0.0f));
    act_frame(&s, &b, g3p_act_key(&b), 0.025f, w_now, pal, ow, NULL);        /* the change: still the old place */
    CHECK(near12(ow, w_old, 1e-6f));
    for (f = 1; f <= 3; f++) act_frame(&s, &b, g3p_act_key(&b), 0.025f, w_now, pal, ow, NULL);
    CHECK(near12(ow, w_mid, 1e-5f));                    /* 0.075 s: half the turn, the way and the scale */
    for (f = 4; f <= 6; f++) act_frame(&s, &b, g3p_act_key(&b), 0.025f, w_now, pal, ow, NULL);
    CHECK(near12(ow, w_now, 0.0f) && near12(s.w_last, w_now, 0.0f));
    /* g3p_world_mix by itself */
    {
        float r0[12], r1[12], rm[12], o[12], det;
        const float p0[3] = { 0, 0, 0 }, p1[3] = { 2, 4, 6 }, p2[3] = { 1, 2, 3 };
        /* rotations (det +1): the same rule, no mirror */
        g3p_world_matrix(0.2f, p0, 0.0f, 1.0f, r0);
        g3p_world_matrix(1.4f, p1, 0.0f, 3.0f, r1);
        g3p_world_matrix(0.8f, p2, 0.0f, 2.0f, rm);
        r0[1] = -r0[1], r0[5] = -r0[5], r0[9] = -r0[9];
        r1[1] = -r1[1], r1[5] = -r1[5], r1[9] = -r1[9];
        rm[1] = -rm[1], rm[5] = -rm[5], rm[9] = -rm[9];
        g3p_world_mix(r0, r1, 0.5f, o);
        CHECK(near12(o, rm, 1e-5f));
        /* the mirrored mix stays a mirror */
        g3p_world_mix(w_old, w_now, 0.37f, o);
        det = o[0] * (o[5] * o[10] - o[6] * o[9]) - o[1] * (o[4] * o[10] - o[6] * o[8]) + o[2] * (o[4] * o[9] - o[5] * o[8]);
        CHECK(det < 0.0f);
        /* determinants of different signs: no slerp, the nearer end */
        g3p_world_mix(r0, w_now, 0.49f, o);
        CHECK(near12(o, r0, 0.0f));
        g3p_world_mix(r0, w_now, 0.5f, o);
        CHECK(near12(o, w_now, 0.0f));
        /* w clamped, NaN 0 */
        g3p_world_mix(w_old, w_now, NAN, o);
        CHECK(near12(o, w_old, 0.0f));
        g3p_world_mix(w_old, w_now, -2.0f, o);
        CHECK(near12(o, w_old, 0.0f));
        g3p_world_mix(w_old, w_now, 7.0f, o);
        CHECK(near12(o, w_now, 0.0f));
    }
}

static void test_act_root_drop_stored(void)
{
    static syn_clip_t fall, sit;
    static g3p_slot_t s;
    g3p_act_t d = { NULL, 0.5f, G3P_HOLD, NULL, 0.0f, G3P_LOOP, G3P_ROOT_DROP_XY }, k;
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], w[12], ow[12], z_old, kr[3];
    g3p_locals_t l, now;
    int f, ok = 1;
    syn_build();
    syn_clip(&fall, "fall", 1.0f, G3P_ALL_BONES, 0.7f, 1);
    syn_clip(&sit, "sit", 1.0f, G3P_ALL_BONES, -0.2f, 1);
    for (f = 0; f < 3; f++) {                               /* the KEEP clip's root at (0.8, -0.6, 0.15) throughout */
        sit.k[15][f].t[0] = 0.8f, sit.k[15][f].t[1] = -0.6f, sit.k[15][f].t[2] = 0.15f;
    }
    kr[0] = 0.8f, kr[1] = -0.6f, kr[2] = 0.15f;
    g3p_world_matrix(0.0f, (const float[3]){ 0, 0, 0 }, 0.0f, 1.0f, w);
    d.a = &fall.a;
    k = d, k.a = &sit.a, k.root = G3P_ROOT_KEEP;
    memset(&s, 0, sizeof s);
    for (f = 0; f < 4; f++) act_frame(&s, &d, g3p_act_key(&d), 0.025f, w, pal, ow, &now);
    z_old = now.t[0][2];
    CHECK(now.t[0][0] != 0.0f && now.t[0][1] != 0.0f);     /* the dropped clip does move in x and y ... */
    CHECK(s.act_last.t[0][0] == 0.0f && s.act_last.t[0][1] == 0.0f && s.act_last.t[0][2] == z_old);   /* ... dropped */
    for (f = 0; f < 8; f++) {
        float fade, x;
        g3p_act_step(&s, g3p_act_key(&k), 0.025f);
        g3p_act_locals(&syn, &k, &l);
        fade = s.act_fade;
        g3p_act_finish(&syn, &s, &l, k.root, w, pal, world, ow);
        /* the root from (0, 0, z_old) to the KEEP root, on the line between them: no x or y of the fall */
        x = (1.0f - fade) * kr[0];
        ok &= NEAR(s.act_last.t[0][0], x) && NEAR(s.act_last.t[0][1], (1.0f - fade) * kr[1])
              && NEAR(s.act_last.t[0][2], z_old + (1.0f - fade) * (kr[2] - z_old));
        ok &= NEAR(world[0][3], s.act_last.t[0][0]) && NEAR(world[0][7], s.act_last.t[0][1]);   /* posed KEEP */
        if (f == 0) ok &= fade == 1.0f && s.act_last.t[0][0] == 0.0f && s.act_last.t[0][1] == 0.0f;
    }
    CHECK(ok);
    CHECK(s.act_fade == 0.0f && NEAR(s.act_last.t[0][0], 0.8f) && NEAR(s.act_last.t[0][1], -0.6f)
          && NEAR(s.act_last.t[0][2], 0.15f));
}

static void test_act_upper_layer(void)
{
    static syn_clip_t walk, up;
    g3p_act_t act = { NULL, 0.3f, G3P_LOOP, NULL, 0.45f, G3P_HOLD, G3P_ROOT_DROP_XY };
    g3p_locals_t l, base, upl;
    int i, legs_ok = 1, upper_ok = 1;
    syn_build();
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    syn_clip(&up, "up", 0.8f, SYN_UPPER, 0.9f, 0);
    act.a = &walk.a;
    g3p_locals(&syn, &walk.a, 0.3f, G3P_LOOP, &base);
    g3p_locals(&syn, &up.a, 0.45f, G3P_HOLD, &upl);
    /* no upper layer: the base alone */
    g3p_act_locals(&syn, &act, &l);
    CHECK(!memcmp(&l, &base, sizeof l));
    act.up = &up.a;
    g3p_act_locals(&syn, &act, &l);
    for (i = 0; i < 16; i++) {
        if (SYN_UPPER >> i & 1u) {
            upper_ok &= same_rot(l.q[i], upl.q[i], 1e-6f);
            upper_ok &= NEAR(l.t[i][0], upl.t[i][0]) && NEAR(l.t[i][1], upl.t[i][1]) && NEAR(l.t[i][2], upl.t[i][2]);
        } else {
            legs_ok &= !memcmp(l.q[i], base.q[i], sizeof base.q[i]) && !memcmp(l.t[i], base.t[i], sizeof base.t[i]);
        }
    }
    CHECK(legs_ok && upper_ok);
    /* a NULL action: the bind pose */
    g3p_act_locals(&syn, NULL, &l);
    g3p_locals(&syn, NULL, 0.0f, G3P_HOLD, &base);
    CHECK(!memcmp(&l, &base, sizeof l));
}

static void test_act_hold(void)
{
    static syn_clip_t walk;
    static g3p_slot_t s, fresh;
    g3p_act_t act = { NULL, 0.3f, G3P_LOOP, NULL, 0.0f, G3P_LOOP, G3P_ROOT_DROP_XY };
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], hp[G3P_MAX_BONES][12], hw[G3P_MAX_BONES][12], w[12], ow[12];
    g3p_locals_t l;
    syn_build();
    syn_clip(&walk, "walk", 1.0f, G3P_ALL_BONES, 0.4f, 1);
    act.a = &walk.a;
    g3p_world_matrix(0.7f, (const float[3]){ 3, 4, 2 }, -1.0f, 0.2f, w);
    memset(&fresh, 0, sizeof fresh);
    CHECK(g3p_act_hold(&syn, &fresh, w, hp, hw) == -1);
    CHECK(g3p_act_hold(&syn, NULL, w, hp, hw) == -1);
    memset(&s, 0, sizeof s);
    g3p_act_step(&s, g3p_act_key(&act), 0.033f);
    g3p_act_locals(&syn, &act, &l);
    g3p_act_finish(&syn, &s, &l, act.root, w, pal, world, ow);
    CHECK(g3p_act_hold(&syn, &s, w, hp, hw) == 0);
    CHECK(near_mats(pal, hp, 1e-6f) && near_mats(world, hw, 1e-6f));
    CHECK(g3p_act_hold(&syn, &s, w, hp, NULL) == 0 && g3p_act_hold(&syn, &s, w, NULL, hw) == 0);
    /* Ruling A10: held at a new place (the car moved on), then a new action: the fade starts from the held pose at the
     * held place, not from where the last finish left it */
    {
        static syn_clip_t other;
        g3p_act_t c = act;
        g3p_locals_t held = s.act_last;
        float w2[12], w3[12];
        syn_clip(&other, "other", 1.2f, G3P_ALL_BONES, -0.5f, 1);
        c.a = &other.a;
        g3p_world_matrix(1.2f, (const float[3]){ 4, 6, 2 }, -1.0f, 0.2f, w2);
        g3p_world_matrix(1.5f, (const float[3]){ 5, 7, 2 }, -1.0f, 0.2f, w3);
        CHECK(g3p_act_hold(&syn, &s, w2, hp, hw) == 0 && g3p_act_hold(&syn, &s, w2, hp, hw) == 0);
        CHECK(near12(s.w_last, w2, 0.0f));
        CHECK(g3p_act_hold(&syn, &s, NULL, hp, hw) == 0 && near12(s.w_last, w2, 0.0f));   /* no place: kept */
        act_frame(&s, &c, g3p_act_key(&c), 0.025f, w3, pal, ow, NULL);
        CHECK(s.act_fade == 1.0f && near12(ow, w2, 0.0f));
        CHECK(locals_near(&syn, &s.act_last, &held, 1e-6f));
    }
    /* a hold mid-fade: the held placement is w_now and the held pose is the one last drawn (the mix); both are what
     * the next fade starts from, for a new action and for the same action going on */
    {
        static syn_clip_t cb, cc;
        static g3p_slot_t s2, s3;
        g3p_act_t a = act, b = act, c = act;
        const float pa[3] = { 0, 0, 2 }, pb[3] = { 1, 0, 2 }, ph[3] = { 1.5f, 0.5f, 2 }, pc[3] = { 2, 1, 2 };
        float wa[12], wb[12], wh[12], wc[12], mid[12], fade;
        g3p_locals_t held, bnow, expect;
        syn_clip(&cb, "cb", 1.4f, G3P_ALL_BONES, -0.7f, 1);
        syn_clip(&cc, "cc", 0.9f, G3P_ALL_BONES, 0.2f, 1);
        b.a = &cb.a, c.a = &cc.a;
        g3p_world_matrix(0.2f, pa, -1.0f, 0.2f, wa);
        g3p_world_matrix(0.9f, pb, -1.0f, 0.2f, wb);
        g3p_world_matrix(1.6f, ph, -1.0f, 0.2f, wh);
        g3p_world_matrix(2.1f, pc, -1.0f, 0.2f, wc);
        memset(&s2, 0, sizeof s2);
        for (int f = 0; f < 3; f++) act_frame(&s2, &a, g3p_act_key(&a), 0.025f, wa, pal, ow, NULL);
        for (int f = 0; f < 3; f++) act_frame(&s2, &b, g3p_act_key(&b), 0.025f, wb, pal, ow, NULL);
        CHECK(s2.act_fade > 0.5f && s2.act_fade < 0.8f);
        g3p_world_mix(wa, wb, 1.0f - s2.act_fade, mid);
        CHECK(near12(ow, mid, 0.0f) && !near12(ow, wb, 1e-3f));         /* mid-fade: drawn between the two places */
        held = s2.act_last;
        CHECK(g3p_act_hold(&syn, &s2, wh, hp, hw) == 0);
        CHECK(near12(s2.w_last, wh, 0.0f) && locals_near(&syn, &s2.act_last, &held, 0.0f));
        s3 = s2;
        /* a new action: from the held place and pose, no jump */
        act_frame(&s2, &c, g3p_act_key(&c), 0.025f, wc, pal, ow, NULL);
        CHECK(near12(ow, wh, 0.0f) && locals_near(&syn, &s2.act_last, &held, 1e-6f));
        /* the same action going on: its fade goes on from the held place and pose, not from A's */
        g3p_act_step(&s3, g3p_act_key(&b), 0.025f);
        fade = s3.act_fade;
        CHECK(fade > 0.0f);
        b.t = 0.3f;
        g3p_act_locals(&syn, &b, &bnow);
        g3p_act_finish(&syn, &s3, &bnow, b.root, wb, pal, NULL, ow);
        g3p_world_mix(wh, wb, 1.0f - fade, mid);
        CHECK(near12(ow, mid, 1e-6f));
        expect = bnow;
        expect.t[0][0] = expect.t[0][1] = 0.0f;                     /* b's DROP_XY */
        g3p_locals_mix(&syn, &expect, &held, fade, G3P_ALL_BONES);
        CHECK(locals_near(&syn, &s3.act_last, &expect, 1e-6f));
    }
}

static void test_slot_user_reset(void)
{
    static g3p_pool_t p;
    float pos[3] = { 5.0f, 5.0f, 2.0f };
    g3p_slot_t *s;
    int k;
    g3p_pool_init(&p, 30);
    s = g3p_pool_get(&p, 0x6100, "cop", pos, 0);
    if (!s) { CHECK(0); return; }
    CHECK(s->act_have == 0 && s->act_fade == 0.0f && s->act_key == 0 && !s->user[0] && !s->user[3]);
    for (k = 0; k < 4; k++) s->user[k] = 0xABCD0000u + (uint32_t)k;
    s->act_have = 1, s->act_fade = 0.5f, s->act_age = 1.0f, s->act_key = 77;
    pos[0] += 0.5f;                                         /* half a block: the same ped, kept */
    s = g3p_pool_get(&p, 0x6100, "cop", pos, 1);
    CHECK(s && s->user[2] == 0xABCD0002u && s->act_have == 1);
    pos[0] += 2.0f;                                         /* a 2-block jump: reset */
    s = g3p_pool_get(&p, 0x6100, "cop", pos, 2);
    if (!s) { CHECK(0); return; }
    CHECK(!s->user[0] && !s->user[1] && !s->user[2] && !s->user[3]);
    CHECK(s->act_have == 0 && s->act_fade == 0.0f && s->act_age == 0.0f && s->act_key == 0);
}

/* the real skeletons: the upper body is Smid's 9 bones, never a leg, a foot or the root */
static void test_real_upper_mask(const char *dir)
{
    g3p_cache_t c;
    char why[256], probe[1100];
    struct stat st;
    uint32_t i, k;
    int bad = 0;
    snprintf(probe, sizeof probe, "%s/index.txt", dir);
    if (stat(probe, &st)) { printf("gta2_peds3d: no real cache at %s, upper mask skipped\n", dir); return; }
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL real cache: %s\n", why); failures++; return; }
    for (i = 0; i < c.nmodels; i++) {
        const g3p_model_t *m = &c.models[i];
        uint32_t mask = g3p_subtree_mask(m, "Smid");
        int ok = __builtin_popcount(mask) == 9 && !(mask & 1u);
        for (k = 0; k < m->nbones; k++) {
            char low[24];
            size_t j;
            if (!(mask >> k & 1u)) continue;
            for (j = 0; j < sizeof low; j++) low[j] = (char)tolower((unsigned char)m->bones[k].name[j]);
            low[sizeof low - 1] = 0;
            if (strstr(low, "leg") || strstr(low, "foot")) ok = 0;
        }
        if (!ok) { printf("FAIL %s: Smid's subtree is 0x%04x\n", m->name, mask); bad++; }
    }
    printf("gta2_peds3d: real cache: Smid's subtree is 9 upper-body bones in all %u peds\n", c.nmodels - (uint32_t)bad);
    CHECK(bad == 0);
    g3p_close(&c);
}

/* a 3x3's rotation as a quaternion (Shepperd), the test's own */
static void mat_quat(const float m[12], float q[4])
{
    float tr = m[0] + m[5] + m[10], s, n;
    if (tr > 0.0f) {
        s = sqrtf(tr + 1.0f) * 2.0f;
        q[0] = (m[9] - m[6]) / s, q[1] = (m[2] - m[8]) / s, q[2] = (m[4] - m[1]) / s, q[3] = 0.25f * s;
    } else if (m[0] >= m[5] && m[0] >= m[10]) {
        s = sqrtf(1.0f + m[0] - m[5] - m[10]) * 2.0f;
        q[0] = 0.25f * s, q[1] = (m[1] + m[4]) / s, q[2] = (m[2] + m[8]) / s, q[3] = (m[9] - m[6]) / s;
    } else if (m[5] >= m[10]) {
        s = sqrtf(1.0f + m[5] - m[0] - m[10]) * 2.0f;
        q[0] = (m[1] + m[4]) / s, q[1] = 0.25f * s, q[2] = (m[6] + m[9]) / s, q[3] = (m[2] - m[8]) / s;
    } else {
        s = sqrtf(1.0f + m[10] - m[0] - m[5]) * 2.0f;
        q[0] = (m[2] + m[8]) / s, q[1] = (m[6] + m[9]) / s, q[2] = 0.25f * s, q[3] = (m[4] - m[1]) / s;
    }
    n = sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int k = 0; k < 4; k++) q[k] /= n;
}

/* a bind local's distance from rigid: |R^T R - I| and a quaternion round trip, the larger */
static float bind_off_rigid(const float l[12])
{
    float q[4], r[12], e = 0.0f;
    int x, y, k;
    for (x = 0; x < 3; x++)
        for (y = 0; y < 3; y++) {
            float d = l[x] * l[y] + l[4 + x] * l[4 + y] + l[8 + x] * l[8 + y] - (x == y ? 1.0f : 0.0f);
            if (fabsf(d) > e) e = fabsf(d);
        }
    mat_quat(l, q);
    quat_mat(q, (const float[3]){ l[3], l[7], l[11] }, r);
    for (k = 0; k < 12; k++) if (fabsf(r[k] - l[k]) > e) e = fabsf(r[k] - l[k]);
    return e;
}

/* Ruling A9: the locals path keeps a bone's bind as a quaternion and a translation only where a clip has no track for
 * it, so a bind local must be rigid wherever a base clip leaves its bone untracked. The real disc's binds are sheared
 * in many peds (columns of length 1, up to ~0.18 off square), on bones every base clip tracks: allowed, and counted.
 * A base clip is any clip that keys a bone outside Smid's subtree; one keying only that subtree (FIGHTppunch,
 * WEAPON_hgun_body, bomber) is an upper layer, mixed over a base through its mask, and its untracked bones come from
 * the base. */
static void test_real_bind_rigid(const char *dir)
{
    g3p_cache_t c;
    char why[256], probe[1100];
    struct stat st;
    uint32_t i, b, k, nbase = 0, nlayer = 0, sheared = 0, untracked = 0;
    int bad = 0;
    snprintf(probe, sizeof probe, "%s/index.txt", dir);
    if (stat(probe, &st)) { printf("gta2_peds3d: no real cache at %s, rigid binds skipped\n", dir); return; }
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL real cache: %s\n", why); failures++; return; }
    for (i = 0; i < c.nmodels; i++) {
        const g3p_model_t *m = &c.models[i];
        uint32_t all = m->nbones >= 32 ? 0xFFFFFFFFu : (1u << m->nbones) - 1u, upper = g3p_subtree_mask(m, "Smid"), rigid = 0;
        for (b = 0; b < m->nbones; b++) {
            if (bind_off_rigid(m->bones[b].local) < 1e-4f) rigid |= 1u << b;
            else sheared++;
        }
        for (k = 0; k < c.nanims; k++) {
            const g3p_anim_t *a = &c.anims[k];
            uint32_t keyed = g3p_anim_mask(m, a), miss = all & ~keyed;
            if (!(keyed & ~upper)) {                    /* an upper-body layer clip */
                if (i == 0) nlayer++;
                continue;
            }
            if (i == 0) nbase++;
            for (b = 0; b < m->nbones; b++) {
                if (!(miss >> b & 1u)) continue;
                untracked++;
                if (!(rigid >> b & 1u) && bad++ < 8)
                    printf("FAIL %s: base clip %s leaves bone %u (%s) untracked, and its bind is off rigid by %g\n",
                           m->name, a->name, b, m->bones[b].name, (double)bind_off_rigid(m->bones[b].local));
            }
        }
    }
    printf("gta2_peds3d: real cache: %u base clips, %u upper layers; %u untracked base bones all rigid; %u sheared binds "
           "(tracked by every base clip)\n", nbase, nlayer, untracked - (uint32_t)bad, sheared);
    CHECK(bad == 0 && nbase > 0);
    g3p_close(&c);
}

/* every real clip's root end, as g3p_root_at gives it, is g3p_locals' bone 0 at the clip's end, for every ped */
static void test_real_root_track(const char *dir)
{
    g3p_cache_t c;
    char why[256], probe[1100];
    struct stat st;
    uint32_t i, k, moved = 0, still = 0;
    int bad = 0;
    snprintf(probe, sizeof probe, "%s/index.txt", dir);
    if (stat(probe, &st)) { printf("gta2_peds3d: no real cache at %s, root track skipped\n", dir); return; }
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL real cache: %s\n", why); failures++; return; }
    for (i = 0; i < c.nmodels; i++) {
        const g3p_model_t *m = &c.models[i];
        for (k = 0; k < c.nanims; k++) {
            const g3p_anim_t *a = &c.anims[k];
            const g3p_track_t *tr = NULL;
            g3p_locals_t l;
            float at[3];
            uint32_t j;
            for (j = 0; j < a->ntracks && !tr; j++)
                if (!strcasecmp(a->tracks[j].bone, m->bones[0].name) && a->tracks[j].nkeys) tr = &a->tracks[j];
            g3p_root_at(m, a, a->duration, G3P_HOLD, at);
            g3p_locals(m, a, a->duration, G3P_HOLD, &l);
            if (tr && tr->has_trans) {
                moved++;
                if (!(fabsf(at[0] - l.t[0][0]) <= 1e-6f && fabsf(at[1] - l.t[0][1]) <= 1e-6f
                      && fabsf(at[2] - l.t[0][2]) <= 1e-6f)) {
                    if (bad++ < 8) printf("FAIL %s %s: root end (%g %g %g), bone 0 (%g %g %g)\n", m->name, a->name,
                                          (double)at[0], (double)at[1], (double)at[2], (double)l.t[0][0],
                                          (double)l.t[0][1], (double)l.t[0][2]);
                }
            } else {
                still++;
                if (at[0] != 0.0f || at[1] != 0.0f || at[2] != 0.0f) {
                    if (bad++ < 8) printf("FAIL %s %s: no root translation, root_at not 0\n", m->name, a->name);
                }
            }
        }
    }
    printf("gta2_peds3d: real cache: root end = bone 0 for %u ped x clip pairs (%u with no root translation: 0)\n",
           moved + still - (uint32_t)bad, still);
    CHECK(bad == 0 && moved > 0);
    g3p_close(&c);
}

/* ---- the user's real cache (optional) ------------------------------------ */

/* the box of a ped posed at a's time t (root x/y dropped): the skinned body through the palette,
 * the rigid parts through bone world * m; head: the mean z of the rigid part on a bone named
 * "Shead" (0 if none) */
static void posed_box(const g3p_model_t *m, const g3p_anim_t *a, float t, float lo[3], float hi[3], float *head)
{
    float pal[G3P_MAX_BONES][12], world[G3P_MAX_BONES][12], o[3], sum = 0.0f;
    uint32_t i, k, j, n = 0;
    g3p_pose_full(m, a, t, NULL, 0.0f, 0.0f, 1, pal, world);
    for (j = 0; j < 3; j++) { lo[j] = 1e9f; hi[j] = -1e9f; }
    for (i = 0; i < m->nparts; i++) {
        const g3p_part_t *p = &m->parts[i];
        float rm[12];
        int is_head = p->bone >= 0 && !strcasecmp(m->bones[p->bone].name, "Shead");
        if (p->bone >= 0) g3p_rigid_matrix(world[p->bone], p->m, rm);
        for (k = 0; k < p->nverts; k++) {
            const g3p_vertex_t *v = &p->verts[k];
            if (p->bone >= 0) {
                apply(rm, v->pos, o);
            } else {
                o[0] = o[1] = o[2] = 0.0f;
                for (j = 0; j < 4; j++) {
                    float q[3];
                    if (!v->w[j]) continue;
                    apply(pal[v->bone[j]], v->pos, q);
                    o[0] += v->w[j] / 255.0f * q[0]; o[1] += v->w[j] / 255.0f * q[1]; o[2] += v->w[j] / 255.0f * q[2];
                }
            }
            for (j = 0; j < 3; j++) { if (o[j] < lo[j]) lo[j] = o[j]; if (o[j] > hi[j]) hi[j] = o[j]; }
            if (is_head) { sum += o[2]; n++; }
        }
    }
    *head = n ? sum / (float)n : 0.0f;
}

static void test_real(const char *dir, const char *groups_path)
{
    g3p_cache_t c;
    g3p_groups_t g;
    char why[256], probe[1100];
    struct stat st;
    uint32_t i, k;
    int bad = 0;
    snprintf(probe, sizeof probe, "%s/index.txt", dir);
    if (stat(probe, &st)) { printf("gta2_peds3d: no real cache at %s, skipped\n", dir); return; }
    CHECK(g3p_groups_load(&g, groups_path, why, sizeof why) == 0);
    if (g3p_open(&c, dir, why, sizeof why)) { printf("FAIL real cache: %s\n", why); failures++; return; }
    printf("gta2_peds3d: real cache: %u peds, %u anims, %u textures\n", c.nmodels, c.nanims, c.ntextures);
    CHECK(c.nmodels >= 78 && g3p_model(&c, "cop") && g3p_model(&c, "player"));
    for (i = 0; i < c.nmodels; i++) {
        const g3p_model_t *m = &c.models[i];
        float pal[G3P_MAX_BONES][12];
        /* the bind pose is the identity palette for every ped */
        g3p_pose(m, NULL, 0.0f, NULL, 0.0f, 0.0f, 0, pal);
        for (k = 0; k < m->nbones; k++)
            if (!is_identity(pal[k], 2e-3f)) { printf("FAIL %s: bind palette %u\n", m->name, k); bad++; break; }
        /* each of the group's clips is in the cache */
        for (k = 0; k < G3P_CLIPS; k++) {
            const char *clip = g3p_group_clip(&g, m->group, (int)k);
            if (!clip || !g3p_anim(&c, clip)) { printf("FAIL %s: group %s clip %u\n", m->name, m->group, k); bad++; }
        }
    }
    CHECK(bad == 0);
    /* GTA III's bind pose lies along +x (the box's longest side); a clip's root rotation (about -y)
     * stands the ped up. Every ped posed at its group's idle, first frame: it stands (its height on z,
     * GTA III's ~1.5..2.2), its head (the rigid part on the head bone) at the top. */
    {
        const g3p_model_t *cop = g3p_model(&c, "cop");
        const g3p_anim_t *walk = g3p_anim(&c, "walk_civi"), *idle = g3p_anim(&c, "idle_stance");
        float stride;
        if (cop) {
            printf("gta2_peds3d: cop's bind box %.2f x %.2f x %.2f\n", cop->bbox_max[0] - cop->bbox_min[0],
                   cop->bbox_max[1] - cop->bbox_min[1], cop->bbox_max[2] - cop->bbox_min[2]);
            CHECK(cop->bbox_max[0] - cop->bbox_min[0] > 1.5f && cop->bbox_max[2] - cop->bbox_min[2] < 1.2f);
        }
        bad = 0;
        for (i = 0; i < c.nmodels; i++) {
            const g3p_model_t *m = &c.models[i];
            float lo[3], hi[3], head = 0.0f;
            posed_box(m, g3p_anim(&c, g3p_group_clip(&g, m->group, G3P_IDLE)), 0.0f, lo, hi, &head);
            if (m == cop || i == 0 || i == c.nmodels - 1)
                printf("gta2_peds3d: %s at %s: %.2f x %.2f x %.2f (z %.2f..%.2f), head at z %.2f\n", m->name,
                       g3p_group_clip(&g, m->group, G3P_IDLE), hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], lo[2],
                       hi[2], head);
            if (!(hi[2] - lo[2] > 1.4f && hi[2] - lo[2] < 2.4f && hi[0] - lo[0] < 1.4f && hi[1] - lo[1] < 1.4f
                  && head > hi[2] - 0.4f)) {
                printf("FAIL %s does not stand at its idle: %.2f x %.2f x %.2f, head at z %.2f of %.2f\n", m->name,
                       hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], head, hi[2]);
                bad++;
            }
        }
        CHECK(bad == 0);
        stride = g3p_anim_stride(walk);
        printf("gta2_peds3d: walk_civi stride %.3f per s, idle_stance %.3f\n", stride, g3p_anim_stride(idle));
        CHECK(walk && stride > 0.5f && stride < 3.0f);
    }
    g3p_close(&c);
}

int main(int argc, char **argv)
{
    g3p_cache_t c;
    char why[256];
    if (argc < 4) { printf("usage: %s <fixture dir> <peds table> <anim groups> [real cache]\n", argv[0]); return 2; }
    fix = argv[1];
    test_open_fixture();
    test_open_missing();
    test_open_truncated();
    test_open_bad_version();
    test_table_pick();
    test_shipped_table(argv[2], argc > 5 ? argv[5] : "tools/gta3_xbox/pednames.txt");
    test_groups(argv[3]);
    test_choose();
    if (g3p_open(&c, fix, why, sizeof why) == 0) {
        test_stride(&c);
        test_pose_bind(&c);
        test_pose_drop_root(&c);
        test_pose_rigid(&c);
        test_blend_half(&c);
        test_third_clip_continuous(&c);
        test_stage1_golden(&c);
        test_locals_match_pose_blend(&c);
        test_slot_locals_match_pose_slot(&c);
        test_missing(&c);
        g3p_close(&c);
    } else {
        printf("FAIL the fixture does not open: %s\n", why);
        failures++;
    }
    test_pool_reuse();
    test_pool_gate_reentry();
    test_pool_full();
    test_dt_clamp();
    test_crossfade();
    test_shared_file();
    test_choose_hyst();
    test_phase_and_rates();
    test_heading();
    test_pos_null_then_real();
    test_speed_note();
    test_hold_at_end();
    test_phase_clamp();
    test_subtree_mask();
    test_layer_legs_from_base();
    test_layer_full_clip_upper();
    test_layer_weight();
    test_root_modes();
    test_root_at();
    test_scale_blend();
    test_root_at_bone0();
    test_scale_step_unset();
    test_act_key();
    test_act_fade();
    test_act_world_blend();
    test_act_root_drop_stored();
    test_act_upper_layer();
    test_act_hold();
    test_slot_user_reset();
    if (argc > 4) test_real(argv[4], argv[3]);
    if (argc > 4) test_real_upper_mask(argv[4]);
    if (argc > 4) test_real_bind_rigid(argv[4]);
    if (argc > 4) test_real_root_track(argv[4]);
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("gta2_peds3d: all tests passed\n");
    return 0;
}
