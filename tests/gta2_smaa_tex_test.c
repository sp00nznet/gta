/* SMAA's area and search textures from gta2_smaa_tex.c against the headers
 * SMAA publishes (Textures/AreaTex.h, Textures/SearchTex.h), byte for byte.
 * The headers are not in this repository: pass their paths, or the test
 * only checks that the textures are made (and how long the area takes). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "gta2_smaa_tex.h"

/* The 0x.. bytes after the first '{' of a generated header. */
static long read_hex(const char *path, uint8_t *out, long max) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    long n = 0;
    int c, in = 0;
    while ((c = fgetc(f)) != EOF && n < max + 1) {
        if (c == '{') in = 1;
        if (!in || c != '0') continue;
        if ((c = fgetc(f)) != 'x') continue;
        unsigned v;
        if (fscanf(f, "%2x", &v) == 1) { if (n < max) out[n] = (uint8_t)v; n++; }
    }
    fclose(f);
    return n;
}
static int compare(const char *name, const uint8_t *got, const char *path, long size) {
    uint8_t *want = malloc((size_t)size + 1);
    long n = read_hex(path, want, size);
    if (n != size) { printf("FAIL %s: %s has %ld bytes, %ld expected\n", name, path, n, size); free(want); return 1; }
    long diff = 0, first = -1;
    for (long i = 0; i < size; i++) if (got[i] != want[i]) { if (first < 0) first = i; diff++; }
    printf("%s %s: %ld of %ld bytes differ from %s", diff ? "FAIL" : "ok  ", name, diff, size, path);
    if (diff) printf(" (first at %ld: %d, published %d)", first, got[first], want[first]);
    printf("\n");
    free(want);
    return diff != 0;
}
int main(int argc, char **argv) {
    static uint8_t area[GTA2_SMAA_AREA_W * GTA2_SMAA_AREA_H * 2], area0[sizeof area], search[GTA2_SMAA_SEARCH_W * GTA2_SMAA_SEARCH_H];
    clock_t t0 = clock();
    gta2_smaa_area_tex(area0, 0);
    clock_t t1 = clock();
    gta2_smaa_area_tex(area, 1);
    clock_t t2 = clock();
    gta2_smaa_search_tex(search);
    printf("ok   made: area for SMAA 1x in %.0f ms, all subsamples in %.0f ms\n",
           1000.0 * (double)(t1 - t0) / CLOCKS_PER_SEC, 1000.0 * (double)(t2 - t1) / CLOCKS_PER_SEC);
    int fails = 0;
    /* SMAA 1x's parts (subsample 0: rows 0..79 of the orthogonal and of the diagonal half) are the same either way. */
    long d0 = 0;
    for (int y = 0; y < 80; y++) d0 += memcmp(area + y * GTA2_SMAA_AREA_W * 2, area0 + y * GTA2_SMAA_AREA_W * 2, GTA2_SMAA_AREA_W * 2) != 0;
    printf("%s subsample 0 alone: %ld rows differ\n", d0 ? "FAIL" : "ok  ", d0);
    fails += d0 != 0;
    char ap[1024], sp[1024];
    const char *ref = getenv("GTA2_SMAA_REF");            /* a folder with AreaTex.h and SearchTex.h */
    if (argc < 3 && ref) {
        snprintf(ap, sizeof ap, "%s/AreaTex.h", ref), snprintf(sp, sizeof sp, "%s/SearchTex.h", ref);
        argv[1] = ap, argv[2] = sp, argc = 3;
    }
    if (argc >= 3) {
        fails += compare("area texture", area, argv[1], (long)sizeof area);
        fails += compare("search texture", search, argv[2], (long)sizeof search);
    } else {
        printf("(no published headers given, GTA2_SMAA_REF or two paths: not compared)\n");
    }
    printf("%s\n", fails ? "FAILED" : "all passed");
    return fails != 0;
}
