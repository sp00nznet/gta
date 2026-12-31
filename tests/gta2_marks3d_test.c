/* The marks cache loader (gta2_marks3d.c). argv[1] is a fixture folder written by
 * `python3 -I tools/gta3_xbox_marks.py fixture <dir>`; the damaged copies are made
 * beside it (<dir>.t1 ...). Run under ASan/UBSan by CMake. */
#include "gta2_marks3d.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const char *fix;
static const char *const files[] = { "index.txt", "textures.bin", "arrow.g3m", "zonecylb.g3m" };
#define NFILES 4

static unsigned char *slurp(const char *path, long *n)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    if (!f) { printf("FAIL cannot read %s\n", path); exit(1); }
    fseek(f, 0, SEEK_END); *n = ftell(f); fseek(f, 0, SEEK_SET);
    b = malloc((size_t)*n + 1);
    if (fread(b, 1, (size_t)*n, f) != (size_t)*n) exit(1);
    fclose(f);
    return b;
}

/* dir gets a copy of the fixture; file `which` is cut to `cut` bytes (>= 0), has its text
 * `from` replaced by `to` (same length), or is left out (omit). */
static void make_copy(const char *dir, const char *which, long cut, const char *from, const char *to, int omit)
{
    int i;
    mkdir(dir, 0777);
    for (i = 0; i < NFILES; i++) {
        char a[1024], b[1024];
        long n;
        unsigned char *buf;
        FILE *out;
        int me = which && !strcmp(which, files[i]);
        if (me && omit) continue;
        snprintf(a, sizeof a, "%s/%s", fix, files[i]);
        snprintf(b, sizeof b, "%s/%s", dir, files[i]);
        buf = slurp(a, &n);
        if (me && from) {
            unsigned char *at = memmem(buf, (size_t)n, from, strlen(from));
            if (!at) { printf("FAIL %s not in %s\n", from, files[i]); exit(1); }
            memcpy(at, to, strlen(to));
        }
        out = fopen(b, "wb");
        if (!out) { printf("FAIL cannot write %s\n", b); exit(1); }
        fwrite(buf, 1, me && cut >= 0 && cut < n ? (size_t)cut : (size_t)n, out);
        fclose(out);
        free(buf);
    }
}

static void write_index(const char *dir, const char *text)
{
    char p[1024];
    FILE *f;
    snprintf(p, sizeof p, "%s/index.txt", dir);
    f = fopen(p, "w");
    if (!f) { printf("FAIL cannot write %s\n", p); exit(1); }
    fputs(text, f);
    fclose(f);
}

static int is_empty(const g3k_cache_t *c)
{
    static const g3k_cache_t zero;
    g3k_cache_t z = zero;
    int k;
    for (k = 0; k < G3K_TEXS; k++) z.tex_index[k] = -1;
    return !memcmp(c, &z, sizeof z);
}

static void test_open_fixture(void)
{
    g3k_cache_t c;
    char why[256], miss[128];
    int rc = g3k_open(&c, fix, why, sizeof why), k;
    CHECK(rc == 0);
    if (rc) { printf("  why: %s\n", why); return; }
    CHECK(strlen(c.sha256) == 64);
    CHECK(c.have_arrow && c.have_cyl);
    CHECK(c.arrow.nparts == 1 && c.arrow.parts[0].nverts == 6 && c.arrow.parts[0].nidx == 6);
    for (k = 0; k < 6; k++) {
        const float *nr = c.arrow.parts[0].verts[k].nrm;
        CHECK(fabsf(sqrtf(nr[0] * nr[0] + nr[1] * nr[1] + nr[2] * nr[2]) - 1.0f) < 1e-4f);
    }
    CHECK(c.arrow.bbox_min[2] == -1.0f && c.arrow.bbox_max[2] == 1.0f);
    CHECK(c.cyl.nparts == 1 && c.cyl.parts[0].nverts == 8 && c.cyl.parts[0].subs[0].tex == 0);
    CHECK(c.cyl.parts[0].subs[0].rgba[3] == 76);
    for (k = 0; k < G3K_TEXS; k++) CHECK(c.tex_index[k] >= 0 && c.tex_index[k] < (int)c.tex.ntextures);
    CHECK(!strcmp(c.tex.textures[c.tex_index[G3K_TEX_DISC]].name, "radardisc"));
    CHECK(!strcmp(c.tex.textures[c.tex_index[G3K_TEX_NORTH]].name, "radar_north"));
    CHECK(g3k_missing(&c, miss, sizeof miss) == 0 && miss[0] == 0);
    g3k_close(&c);
    CHECK(is_empty(&c));
}

static void test_open_missing(void)
{
    g3k_cache_t c;
    char why[256], dir[1024];
    int i;
    CHECK(g3k_open(&c, "/nonexistent-marks-folder", why, sizeof why) == -1);
    CHECK(is_empty(&c) && why[0]);
    for (i = 0; i < 2; i++) {                       /* no index, no textures */
        snprintf(dir, sizeof dir, "%s.m%d", fix, i);
        make_copy(dir, files[i], -1, NULL, NULL, 1);
        why[0] = 0;
        CHECK(g3k_open(&c, dir, why, sizeof why) == -1);
        CHECK(is_empty(&c) && strstr(why, files[i]));
    }
    CHECK(g3k_open(&c, "/nonexistent-marks-folder", NULL, 0) == -1);
}

static void test_open_truncated(void)
{
    g3k_cache_t c;
    char why[256], dir[1024];
    snprintf(dir, sizeof dir, "%s.t1", fix);
    make_copy(dir, "textures.bin", 40, NULL, NULL, 0);
    CHECK(g3k_open(&c, dir, why, sizeof why) == -1);
    CHECK(is_empty(&c) && why[0]);
    snprintf(dir, sizeof dir, "%s.t2", fix);
    make_copy(dir, "index.txt", 30, NULL, NULL, 0);
    CHECK(g3k_open(&c, dir, why, sizeof why) == -1);
    CHECK(is_empty(&c));
    snprintf(dir, sizeof dir, "%s.t3", fix);        /* a cut model is a missing piece, not a failure */
    make_copy(dir, "arrow.g3m", 50, NULL, NULL, 0);
    CHECK(g3k_open(&c, dir, why, sizeof why) == 0);
    CHECK(!c.have_arrow && c.have_cyl && why[0]);
    CHECK(c.arrow.parts == NULL);
    g3k_close(&c);
}

static void test_open_bad_version(void)
{
    g3k_cache_t c;
    char why[256], dir[1024];
    snprintf(dir, sizeof dir, "%s.v2", fix);
    make_copy(dir, NULL, -1, NULL, NULL, 0);
    write_index(dir, "g3marks 2 0000000000000000000000000000000000000000000000000000000000000000\n"
                     "model arrow arrow.g3m\nmodel zonecylb zonecylb.g3m\n");
    CHECK(g3k_open(&c, dir, why, sizeof why) == -1);
    CHECK(is_empty(&c) && strstr(why, "version"));
}

static void test_open_partial(void)
{
    g3k_cache_t c;
    char why[256], dir[1024], miss[256], idx[512];
    snprintf(dir, sizeof dir, "%s.p1", fix);
    make_copy(dir, "textures.bin", -1, "radardisc", "radardisX", 0);
    snprintf(idx, sizeof idx, "g3marks 1 %0*d\nmodel arrow arrow.g3m\n", 64, 0);
    write_index(dir, idx);
    CHECK(g3k_open(&c, dir, why, sizeof why) == 0);
    CHECK(c.have_arrow && !c.have_cyl);
    CHECK(c.tex_index[G3K_TEX_DISC] == -1 && c.tex_index[G3K_TEX_ZONE] >= 0);
    CHECK(g3k_missing(&c, miss, sizeof miss) == 2);
    CHECK(strstr(miss, "zonecylb") && strstr(miss, "radardisc") && !strstr(miss, "arrow"));
    CHECK(g3k_missing(&c, NULL, 0) == 2);
    CHECK(g3k_missing(&c, miss, 5) == 2 && strlen(miss) == 4);     /* cut to fit, still NUL-ended */
    g3k_close(&c);
}

static void test_close_twice(void)
{
    g3k_cache_t c;
    char why[256];
    CHECK(g3k_open(&c, fix, why, sizeof why) == 0);
    g3k_close(&c);
    g3k_close(&c);
    CHECK(is_empty(&c));
    CHECK(g3k_open(&c, "/nonexistent-marks-folder", why, sizeof why) == -1);
    g3k_close(&c);
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("usage: %s <fixture dir>\n", argv[0]); return 2; }
    fix = argv[1];
    test_open_fixture();
    test_open_missing();
    test_open_truncated();
    test_open_bad_version();
    test_open_partial();
    test_close_twice();
    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("gta2_marks3d: all passed\n");
    return 0;
}
