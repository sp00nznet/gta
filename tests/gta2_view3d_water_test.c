/* gta2_view3d_water.h: which faces are water. The synthetic cases always run; the real maps (wil, ste, bil in
 * $GTA2_DATA, else gta2-game/extracted/data) are the user's own files and are skipped (77) when none is found. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_view3d_water.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

static int marked(const uint8_t w[V3D_TILES]) { int n = 0; for (int i = 0; i < V3D_TILES; i++) n += w[i] != 0; return n; }

/* base, rate 4, repeat 1, length, spare, frames */
static size_t rec(uint8_t *o, unsigned base, int length, int claimed) {
    o[0] = base & 255; o[1] = base >> 8; o[2] = 4; o[3] = 1; o[4] = (uint8_t)claimed; o[5] = 0;
    for (int i = 0; i < length; i++) { o[6 + 2 * i] = (base + 1 + i) & 255; o[7 + 2 * i] = (base + 1 + i) >> 8; }
    return 6 + 2 * (size_t)length;
}

static void test_anim_bases(void) {
    uint8_t a[64], w[V3D_TILES]; size_t n = 0;
    n += rec(a + n, 608, 3, 3); n += rec(a + n, 700, 1, 1);
    memset(w, 9, sizeof w);
    CHECK(v3d_anim_bases(a, n, w) == 2, "two records");
    CHECK(w[608] && w[700] && marked(w) == 2, "only 608 and 700 marked (%d)", marked(w));
    CHECK(v3d_anim_bases(a, 0, w) == 0 && marked(w) == 0, "empty chunk");
    rec(a, 1024, 0, 0);
    CHECK(v3d_anim_bases(a, 6, w) == -1 && marked(w) == 0, "a base past the tiles");
}

static void test_anim_truncated(void) {
    uint8_t a[64], w[V3D_TILES]; size_t n = 0;
    n += rec(a + n, 608, 1, 1);
    n += rec(a + n, 700, 2, 5);                 /* claims 5 frames, holds 2 */
    CHECK(v3d_anim_bases(a, n, w) == -1 && marked(w) == 0, "truncated record");
}

static size_t chunk(uint8_t *o, const char *tag, const uint8_t *d, uint32_t sz) {
    memcpy(o, tag, 4); memcpy(o + 4, &sz, 4); if (sz) memcpy(o + 8, d, sz); return 8 + (size_t)sz;
}
static void test_anim_no_chunk(void) {
    uint8_t f[128], d[4] = { 1, 2, 3, 4 }, w[V3D_TILES]; size_t n = 0;
    memcpy(f, "GBMP", 4); f[4] = 8; f[5] = 0; n = 6;
    n += chunk(f + n, "DMAP", d, 4);
    memset(w, 9, sizeof w);
    CHECK(v3d_anim_from_file(f, n, w) == 0 && marked(w) == 0, "GBMP with only a DMAP");
    uint8_t a[16]; size_t an = rec(a, 608, 2, 2);
    n += chunk(f + n, "ANIM", a, (uint32_t)an);
    CHECK(v3d_anim_from_file(f, n, w) == 1 && w[608] && marked(w) == 1, "ANIM found after the DMAP");
    CHECK(v3d_anim_from_file(f, n - 3, w) == -1, "an overrunning chunk");
    memcpy(f, "XBMP", 4);
    CHECK(v3d_anim_from_file(f, n, w) == -1, "not GBMP");
}

static v3d_face_t lid(float z, unsigned tile) {
    v3d_face_t f; memset(&f, 0, sizeof f);
    static const float xy[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    for (int c = 0; c < 4; c++) { f.p[c][0] = xy[c][0]; f.p[c][1] = xy[c][1]; f.p[c][2] = z; }
    f.tile = (uint16_t)tile; f.kind = V3D_LID;
    return f;
}
static void test_water_faces(void) {
    uint8_t w[V3D_TILES] = { 0 }; w[608] = 1;
    v3d_face_t f = lid(1.0f, 608);
    CHECK(v3d_face_water(&f, w) == 1, "a lid at z 1 of an animated tile");
    f = lid(1.0f, 332);
    CHECK(v3d_face_water(&f, w) == 0, "tile 332 not marked");
    f = lid(4.0f, 608);
    CHECK(v3d_face_water(&f, w) == 0, "the lid of a z=3 block");
    f = lid(1.0f, 608); f.kind = V3D_LEFT; f.p[0][2] = 0; f.p[1][2] = 0;
    CHECK(v3d_face_water(&f, w) == 0, "a side face at z 0..1");
    f = lid(1.0f, 608); f.flat = 1;
    CHECK(v3d_face_water(&f, w) == 0, "a flat lid");
    f = lid(1.0f, 608); f.p[2][2] = 1.5f;
    CHECK(v3d_face_water(&f, w) == 0, "one corner raised (a slope)");
}

static void test_water_phase(void) {
    CHECK(fabsf(v3d_water_phase(0) - 0.0f) < 1e-6f, "t 0");
    CHECK(fabsf(v3d_water_phase(4) - 0.5f) < 1e-6f, "t 4");
    CHECK(fabsf(v3d_water_phase(8) - 0.0f) < 1e-6f, "t 8");
    CHECK(fabsf(v3d_water_phase(1e6 + 2) - 0.25f) < 1e-6f, "t 1e6+2");
}

static int real_maps(void) {
    const char *dir = getenv("GTA2_DATA");
    if (!dir || !*dir) dir = "gta2-game/extracted/data";
    static const char *names[] = { "wil.gmp", "ste.gmp", "bil.gmp" };
    static const size_t want[] = { 4942, 5084, 2607 };
    int found = 0;
    for (int k = 0; k < 3; k++) {
        char path[1024]; snprintf(path, sizeof path, "%s/%s", dir, names[k]);
        FILE *fp = fopen(path, "rb");
        if (!fp) continue;
        fseek(fp, 0, SEEK_END); long n = ftell(fp); fseek(fp, 0, SEEK_SET);
        uint8_t *buf = malloc((size_t)n);
        if (!buf || fread(buf, 1, (size_t)n, fp) != (size_t)n) { fprintf(stderr, "FAIL reading %s\n", path); fails++; fclose(fp); free(buf); continue; }
        fclose(fp); found++;
        uint8_t w[V3D_TILES]; v3d_dmap_t m;
        int recs = v3d_anim_from_file(buf, (size_t)n, w);
        if (recs < 0 || v3d_dmap_from_file(buf, (size_t)n, &m)) { fprintf(stderr, "FAIL %s: ANIM %d or no DMAP\n", names[k], recs); fails++; free(buf); continue; }
        CHECK(w[608], "%s: 608 not marked", names[k]);
        size_t total = 0, by[V3D_TILES] = { 0 };
        v3d_face_t *fb = NULL; size_t fcap = 0;
        for (int cy = 0; cy < 16; cy++) for (int cx = 0; cx < 16; cx++) {
            size_t need = v3d_chunk_faces(&m, cx, cy, NULL, 0);
            if (need > fcap) { fcap = need; fb = realloc(fb, fcap * sizeof *fb); }
            size_t got = need ? v3d_chunk_faces(&m, cx, cy, fb, fcap) : 0;
            for (size_t i = 0; i < got; i++) if (v3d_face_water(&fb[i], w)) { total++; by[fb[i].tile]++; }
        }
        printf("%s: %d ANIM records, %zu water faces; by tile:", names[k], recs, total);
        for (int t = 0; t < V3D_TILES; t++) if (by[t]) printf(" %d:%zu", t, by[t]);
        printf("\n");
        CHECK(total == want[k], "%s: %zu water faces, expected %zu", names[k], total, want[k]);
        free(fb); v3d_dmap_free(&m); free(buf);
    }
    return found;
}

int main(void) {
    test_anim_bases(); test_anim_truncated(); test_anim_no_chunk(); test_water_faces(); test_water_phase();
    int found = real_maps();
    if (fails) { printf("FAILED (%d)\n", fails); return 1; }
    if (!found) { printf("synthetic cases passed; no map under GTA2_DATA: real-map part skipped\n"); return 77; }
    printf("all passed\n");
    return 0;
}
