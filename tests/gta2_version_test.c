/* gta2_version.h: version resources as version.dll reads them. The synthetic cases (blocks and PE files built
 * here, tests/gta2_version_blob.h) always run; the real part reads the user's own gta2.exe (beside $GTA2_DATA,
 * else gta2-game/extracted) and checks its version against data/attract/attr1.rep's header, the check
 * sub_0045F270 makes, and is skipped (77) when there is no gta2.exe. Under ASan/UBSan. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_version.h"
#include "gta2_version_blob.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fails++; } } while (0)

/* A copy of the block in a buffer of exactly GetFileVersionInfoSizeA's size, as the game mallocs it. */
static uint8_t *info_buffer(const vblob *v, uint32_t *cap) {
    *cap = gta2_ver_info_size(v->n);
    uint8_t *b = malloc(*cap);
    if (b) memset(b, 0xCD, *cap), gta2_ver_info_copy(v->b, v->n, b, *cap);
    return b;
}

static void test_root(void) {
    vblob v;
    vb_version(&v, 1, 9, 6, "9, 6, 0, 0");
    uint32_t cap, off, len;
    int text;
    uint8_t *b = info_buffer(&v, &cap);
    CHECK(cap == 2 * v.n + 4, "size %u for a %u-byte block", cap, v.n);
    CHECK(!memcmp(b, v.b, v.n), "the block copied");
    CHECK(!memcmp(b + v.n, "FE2X", 4), "the signature past the block");
    CHECK(vb_r16(b) == v.n, "wLength %u", vb_r16(b));
    const char *roots[] = { "\\", "", NULL, "\\\\" };
    for (int i = 0; i < 4; i++) {
        off = len = 99, text = 9;
        CHECK(gta2_ver_query(b, vb_r16(b), roots[i], &off, &len, &text) == 1, "root %d", i);
        CHECK(off == 40 && len == 52 && text == 0, "root %d: off %u len %u text %d", i, off, len, text);
    }
    gta2_ver_query(b, vb_r16(b), "\\", &off, &len, &text);
    /* sub_004D0920's reads: dwProductVersionMS's high word at +0x12, its low word at +0x10 */
    CHECK(vb_r32(b + off) == 0xFEEF04BDu, "signature %08X", vb_r32(b + off));
    CHECK(vb_r16(b + off + 0x12) == 9 && vb_r16(b + off + 0x10) == 6, "9.6, got %u.%u",
          vb_r16(b + off + 0x12), vb_r16(b + off + 0x10));
    free(b);
}

static void test_paths(void) {
    vblob v;
    vb_version(&v, 1, 9, 6, "9, 6, 0, 0");
    uint32_t cap, off, len;
    int text;
    uint8_t *b = info_buffer(&v, &cap);
    uint32_t wl = vb_r16(b);
    CHECK(gta2_ver_query(b, wl, "\\VarFileInfo\\Translation", &off, &len, &text) == 1, "Translation");
    CHECK(len == 4 && text == 0 && vb_r16(b + off) == 0x0409 && vb_r16(b + off + 2) == 0x04B0,
          "Translation: len %u %04X %04X", len, vb_r16(b + off), vb_r16(b + off + 2));
    CHECK(gta2_ver_query(b, wl, "\\stringfileinfo\\040904b0\\PRODUCTVERSION", &off, &len, &text) == 1, "no case");
    CHECK(text == 1 && len == 11, "ProductVersion: text %d, %u characters", text, len);
    uint32_t n = gta2_ver_text_ansi(b, off, len);
    CHECK(n == 11 && !memcmp(b + wl + 4 + off, "9, 6, 0, 0", 11), "ANSI copy, %u bytes", n);
    CHECK(!memcmp(b + wl, "FE2X", 4), "the copy leaves the signature");
    CHECK(gta2_ver_query(b, wl, "StringFileInfo\\040904B0\\CompanyName", &off, &len, &text) == 1 && len == 11,
          "no leading backslash, CompanyName");
    CHECK(gta2_ver_query(b, wl, "\\StringFileInfo\\\\040904B0\\", &off, &len, &text) == 1 && len == 0 && text == 1,
          "empty components skipped: the table itself");
    const char *missing[] = { "\\StringFileInfo\\040904B0\\FileVersion", "\\VarFileInfo\\Translatio",
                              "\\VarFileInfo\\TranslationX", "\\Translation", "\\StringFileInfo\\040904B1" };
    for (int i = 0; i < 5; i++) CHECK(gta2_ver_query(b, wl, missing[i], &off, &len, &text) == 0, "%s", missing[i]);
    free(b);
}

static void test_16bit(void) {
    vblob v;
    vb_version(&v, 0, 3, 10, "3.10");
    uint32_t off, len;
    int text;
    CHECK(gta2_ver_is16(v.b), "16-bit form");
    CHECK(gta2_ver_query(v.b, v.n, "\\", &off, &len, &text) == 1 && len == 52 && vb_r16(v.b + off + 0x12) == 3 &&
          vb_r16(v.b + off + 0x10) == 10, "root: len %u", len);
    CHECK(gta2_ver_query(v.b, v.n, "\\StringFileInfo\\040904e4\\ProductVersion", &off, &len, &text) == 1 &&
          len == 5 && text == 0 && !memcmp(v.b + off, "3.10", 5), "an ANSI string, in place");
    uint8_t out[4096];
    memset(out, 0xCD, sizeof out);
    gta2_ver_info_copy(v.b, v.n, out, sizeof out);
    CHECK(out[v.n] == 0xCD, "no signature after a 16-bit block");
}

/* Every truncation and every single-byte change of a block: an answer or a refusal, never a read past it (ASan). */
static void test_malformed(void) {
    vblob v;
    vb_version(&v, 1, 9, 6, "9, 6, 0, 0");
    const char *paths[] = { "\\", "\\StringFileInfo\\040904B0\\ProductVersion", "\\VarFileInfo\\Translation" };
    uint32_t off, len;
    int text, answered = 0;
    for (uint32_t n = 0; n <= v.n; n++) {
        uint8_t *b = malloc(n ? n : 1);
        memcpy(b, v.b, n);
        for (int p = 0; p < 3; p++)
            if (gta2_ver_query(b, n, paths[p], &off, &len, &text)) {
                answered++;
                CHECK(off <= n, "offset %u past %u bytes", off, n);
            }
        free(b);
    }
    CHECK(answered == 3, "only the whole block answers (%d)", answered);
    for (uint32_t i = 0; i < v.n; i++)
        for (int x = 0; x < 3; x++) {
            static const uint8_t vals[3] = { 0x00, 0xFF, 0x7F };
            uint8_t *b = malloc(v.n);
            memcpy(b, v.b, v.n);
            b[i] = vals[x];
            for (int p = 0; p < 3; p++)
                if (gta2_ver_query(b, v.n, paths[p], &off, &len, &text) && text && !gta2_ver_is16(b) && off < vb_r16(b)) {
                    uint8_t *big = calloc(1, 2u * v.n + 4 + 0x20000);
                    memcpy(big, b, v.n);
                    gta2_ver_text_ansi(big, off, len);
                    free(big);
                }
            free(b);
        }
    uint8_t tiny[6] = { 6, 0, 0, 0, 0, 0 };
    CHECK(gta2_ver_query(tiny, 6, "\\", &off, &len, &text) == 0, "a header with no key");
    CHECK(gta2_ver_query(NULL, 100, "\\", &off, &len, &text) == 0, "no block");
}

static void test_pe(void) {
    static uint8_t f[16384];
    vblob v96, v10, icon;
    vb_version(&v96, 1, 9, 6, "9, 6, 0, 0");
    vb_version(&v10, 1, 1, 0, "1, 0, 0, 0");
    memset(icon.b, 0x11, 40), icon.n = 40;
    size_t off;
    uint32_t size;

    vb_res one[] = { { 3, 1, 0x409, icon.b, icon.n }, { 16, 1, 0x809, v96.b, v96.n } };
    uint32_t n = vb_pe(f, sizeof f, one, 2);
    CHECK(gta2_ver_find(f, n, &off, &size) == 0 && size == v96.n && !memcmp(f + off, v96.b, size),
          "the one version resource, en-GB as gta2.exe's");

    vb_res langs[] = { { 16, 1, 0x407, v10.b, v10.n }, { 16, 1, 0x409, v96.b, v96.n } };
    n = vb_pe(f, sizeof f, langs, 2);
    CHECK(gta2_ver_find(f, n, &off, &size) == 0 && !memcmp(f + off, v96.b, v96.n), "US English before German");
    vb_res neutral[] = { { 16, 1, 0x000, v10.b, v10.n }, { 16, 1, 0x409, v96.b, v96.n } };
    n = vb_pe(f, sizeof f, neutral, 2);
    CHECK(gta2_ver_find(f, n, &off, &size) == 0 && !memcmp(f + off, v10.b, v10.n), "neutral first");
    vb_res first[] = { { 16, 1, 0x407, v10.b, v10.n }, { 16, 1, 0x40C, v96.b, v96.n } };
    n = vb_pe(f, sizeof f, first, 2);
    CHECK(gta2_ver_find(f, n, &off, &size) == 0 && !memcmp(f + off, v10.b, v10.n), "no English: the first");

    vb_res names[] = { { 16, 2, 0x409, v10.b, v10.n } };
    n = vb_pe(f, sizeof f, names, 1);
    CHECK(gta2_ver_find(f, n, &off, &size) == GTA2_VER_ERROR_RESOURCE_NAME_NOT_FOUND, "RT_VERSION 2 only");
    vb_res names2[] = { { 16, 2, 0x409, v10.b, v10.n }, { 16, 1, 0x409, v96.b, v96.n } };
    n = vb_pe(f, sizeof f, names2, 2);
    CHECK(gta2_ver_find(f, n, &off, &size) == 0 && !memcmp(f + off, v96.b, v96.n), "VS_VERSION_INFO after 2");
    vb_res icons[] = { { 3, 1, 0x409, icon.b, icon.n } };
    n = vb_pe(f, sizeof f, icons, 1);
    CHECK(gta2_ver_find(f, n, &off, &size) == GTA2_VER_ERROR_RESOURCE_TYPE_NOT_FOUND, "no RT_VERSION");

    n = vb_pe(f, sizeof f, one, 2);
    uint8_t keep[4];
    memcpy(keep, f + 0x58 + 96 + 16, 4);
    memset(f + 0x58 + 96 + 16, 0, 8);
    CHECK(gta2_ver_find(f, n, &off, &size) == GTA2_VER_ERROR_RESOURCE_DATA_NOT_FOUND, "no resource directory");
    memcpy(f + 0x58 + 96 + 16, keep, 4);
    vb_w32(f + 0x58 + 96 + 20, 0x100000);
    CHECK(gta2_ver_find(f, n, &off, &size) == GTA2_VER_ERROR_BAD_EXE_FORMAT, "a directory past its section");
    n = vb_pe(f, sizeof f, one, 2);
    f[0] = 'Z';
    CHECK(gta2_ver_find(f, n, &off, &size) == GTA2_VER_ERROR_BAD_EXE_FORMAT, "not MZ");
    f[0] = 'M';
    CHECK(gta2_ver_find(f, 0x50, &off, &size) == GTA2_VER_ERROR_BAD_EXE_FORMAT, "cut in the headers");
    CHECK(gta2_ver_find(f, 0x230, &off, &size) == GTA2_VER_ERROR_BAD_EXE_FORMAT, "cut in the resources");
    /* every truncation of the file: an answer only once the tree and the data are whole (the section's
     * padding after them may go) */
    long whole = -1;
    for (uint32_t k = 0; k <= n; k++) {
        uint8_t *c = malloc(k ? k : 1);
        memcpy(c, f, k);
        if (gta2_ver_find(c, k, &off, &size) == 0) {
            if (whole < 0) whole = k;
            CHECK(off + size <= k, "data past the cut at %u", k);
        } else CHECK(whole < 0, "a cut at %u refused after %ld answered", k, whole);
        free(c);
    }
    CHECK(whole == (long)(off + size), "the first whole length %ld, the data ends at %zu", whole, off + size);
}

/* The real gta2.exe: what sub_004D0920 reads, against the attract replay's header, as sub_0045F270 compares. */
static int test_real(void) {
    const char *dir = getenv("GTA2_DATA");
    char path[2048], rep[2048];
    FILE *fp = NULL;
    const char *cands[] = { "%s/../gta2.exe", "%s/gta2.exe" };
    for (int i = 0; dir && !fp && i < 2; i++) {
        snprintf(path, sizeof path, cands[i], dir);
        fp = fopen(path, "rb");
        snprintf(rep, sizeof rep, "%s/attract/attr1.rep", dir);
    }
    if (!fp) {
        snprintf(path, sizeof path, "gta2-game/extracted/gta2.exe");
        snprintf(rep, sizeof rep, "gta2-game/extracted/data/attract/attr1.rep");
        fp = fopen(path, "rb");
    }
    if (!fp) return 0;
    fseek(fp, 0, SEEK_END);
    long n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *f = malloc((size_t)n);
    CHECK(f && fread(f, 1, (size_t)n, fp) == (size_t)n, "read %s", path);
    fclose(fp);
    size_t off;
    uint32_t size, cap, voff, len;
    int text;
    CHECK(gta2_ver_find(f, (size_t)n, &off, &size) == 0, "%s's version resource", path);
    uint8_t *b = malloc(cap = gta2_ver_info_size(size));
    gta2_ver_info_copy(f + off, size, b, cap);
    free(f);
    CHECK(vb_r16(b) == size && !memcmp(b + size, "FE2X", 4), "a %u-byte block, wLength %u", size, vb_r16(b));
    CHECK(gta2_ver_query(b, vb_r16(b), "\\", &voff, &len, &text) == 1 && len == 52 && vb_r32(b + voff) == 0xFEEF04BDu,
          "VS_FIXEDFILEINFO");
    uint32_t major = vb_r16(b + voff + 0x12), minor = vb_r16(b + voff + 0x10);
    CHECK(major == 9 && minor == 6, "gta2.exe is 9.6, got %u.%u", major, minor);
    CHECK(gta2_ver_query(b, vb_r16(b), "\\VarFileInfo\\Translation", &voff, &len, &text) == 1 && len == 4 &&
          vb_r16(b + voff) == 0 && vb_r16(b + voff + 2) == 0x04B0, "Translation 0000 04B0");
    CHECK(gta2_ver_query(b, vb_r16(b), "\\StringFileInfo\\000004B0\\ProductVersion", &voff, &len, &text) == 1 && text,
          "ProductVersion");
    uint32_t an = gta2_ver_text_ansi(b, voff, len);
    CHECK(an == 11 && !memcmp(b + vb_r16(b) + 4 + voff, "9, 6, 0, 0", 11), "ProductVersion \"9, 6, 0, 0\" (%u bytes)", an);
    printf("gta2.exe (%s): VS_VERSIONINFO %u bytes, product version %u.%u\n", path, size, major, minor);
    free(b);
    if ((fp = fopen(rep, "rb"))) {
        char head[8] = { 0 };
        int rm = -1, rn = -1;
        CHECK(fread(head, 1, 7, fp) == 7 && sscanf(head, "v%d.%d", &rm, &rn) == 2, "%s's header", rep);
        fclose(fp);
        CHECK(rm == (int)major && rn == (int)minor, "the replay is v%d.%d, the exe %u.%u", rm, rn, major, minor);
        printf("attract replay (%s): v%d.%d, accepted\n", rep, rm, rn);
    }
    return 1;
}

int main(void) {
    test_root();
    test_paths();
    test_16bit();
    test_malformed();
    test_pe();
    int real = test_real();
    if (fails) { fprintf(stderr, "%d failures\n", fails); return 1; }
    if (!real) { printf("synthetic cases passed; no gta2.exe beside GTA2_DATA: real part skipped\n"); return 77; }
    printf("all version cases passed\n");
    return 0;
}
