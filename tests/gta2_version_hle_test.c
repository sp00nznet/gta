/* GTA2's version.dll answers (gta2_version_hle.c) through the real guest ABI: registered ahead of win32hle's as
 * gta2_main.c registers them, called with guest strings and buffers, their results and GetLastError read back.
 * PE files built here (tests/gta2_version_blob.h) in a scratch C: drive; then, when the user's gta2.exe is found
 * (beside $GTA2_DATA, else gta2-game/extracted), sub_004D0920's own sequence on it, which must give 9.6. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "win32hle.h"
#include "host.h"
#include "gta2_version_blob.h"

const recomp_dispatch_entry_t recomp_dispatch_table[1];
const uint32_t recomp_dispatch_count = 0;
extern const win32hle_shim gta2_version_shims[];
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)
#define VA(p) hle_va(p)

static uint32_t call(const char *name, int count, uint32_t *args) {
    return hle_call_guest(hle_resolve(name), count, args);
}
static uint32_t last_error(void) { return call("GetLastError", 0, NULL); }
static char *gstr(const char *s) { char *g = hle_alloc((uint32_t)strlen(s) + 1); strcpy(g, s); return g; }

static uint32_t size_of(const char *name, uint32_t *handle) {
    uint32_t args[] = { name ? VA(gstr(name)) : 0, VA(handle) };
    *handle = 0xDEADBEEF;
    return call("GetFileVersionInfoSizeA", 2, args);
}
static uint32_t info(const char *name, uint32_t size, void *buf) {
    uint32_t args[] = { VA(gstr(name)), 0, size, VA(buf) };
    return call("GetFileVersionInfoA", 4, args);
}
static uint32_t query(void *block, const char *sub, uint32_t *ptr, uint32_t *len) {
    uint32_t args[] = { VA(block), sub ? VA(gstr(sub)) : 0, VA(ptr), VA(len) };
    *ptr = 0x12345678, *len = 0x9ABCDEF0;
    return call("VerQueryValueA", 4, args);
}

static void write_file(const char *dir, const char *name, const uint8_t *b, uint32_t n) {
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *fp = fopen(p, "wb");
    CHECK(fp && fwrite(b, 1, n, fp) == n);
    if (fp) fclose(fp);
}

static void test_synthetic(const char *tmp) {
    static uint8_t f[16384];
    vblob v, icon;
    vb_version(&v, 1, 9, 6, "9, 6, 0, 0");
    memset(icon.b, 0x11, 40), icon.n = 40;
    vb_res with[] = { { 3, 1, 0x409, icon.b, icon.n }, { 16, 1, 0x409, v.b, v.n } };
    write_file(tmp, "TEST.EXE", f, vb_pe(f, sizeof f, with, 2));
    vb_res without[] = { { 3, 1, 0x409, icon.b, icon.n } };
    write_file(tmp, "nover.exe", f, vb_pe(f, sizeof f, without, 1));
    write_file(tmp, "plain.txt", (const uint8_t *)"not a program\n", 14);
    char sub[PATH_MAX];
    snprintf(sub, sizeof sub, "%s/sub", tmp);
    mkdir(sub, 0755);
    hle_set_drive('C', tmp);
    CHECK(chdir(tmp) == 0);
    hle_path_changed();
    hle_module_add("C:\\TEST.EXE", 0x00400000u, 0, 0, 1);

    uint32_t *h = hle_alloc(4), *ptr = hle_alloc(4), *len = hle_alloc(4);
    uint32_t size = size_of("test.exe", h);
    CHECK(size == 2 * v.n + 4);
    CHECK(*h == 0);
    CHECK(last_error() == 0);
    uint8_t *buf = hle_alloc(size);
    CHECK(info("TEST.EXE", size, buf) == 1);
    CHECK(!memcmp(buf, v.b, v.n) && !memcmp(buf + v.n, "FE2X", 4));

    CHECK(query(buf, "\\", ptr, len) == 1);
    CHECK(*ptr == VA(buf) + 40 && *len == 52);
    CHECK(MEM32(*ptr) == 0xFEEF04BDu && MEM16(*ptr + 0x12) == 9 && MEM16(*ptr + 0x10) == 6);
    CHECK(query(buf, NULL, ptr, len) == 1 && *ptr == VA(buf) + 40);
    CHECK(query(buf, "\\VarFileInfo\\Translation", ptr, len) == 1 && *len == 4 && MEM16(*ptr) == 0x0409 &&
          MEM16(*ptr + 2) == 0x04B0);
    CHECK(query(buf, "\\StringFileInfo\\040904B0\\ProductVersion", ptr, len) == 1);
    CHECK(*len == 11 && *ptr > VA(buf) + v.n + 4 && *ptr + *len <= VA(buf) + size);
    CHECK(!strcmp((const char *)hle_ptr(*ptr), "9, 6, 0, 0"));
    CHECK(query(buf, "\\StringFileInfo\\040904B0\\Comments", ptr, len) == 0 && *len == 0 && *ptr == 0x12345678);
    CHECK(last_error() == 1813);

    /* GetFileVersionInfoA into a buffer the size of the resource alone: the block, no signature */
    uint8_t *exact = hle_alloc(v.n + 8);
    memset(exact, 0xCD, v.n + 8);
    CHECK(info("TEST.EXE", v.n, exact) == 1 && !memcmp(exact, v.b, v.n) && exact[v.n] == 0xCD);
    uint32_t nodata[] = { VA(gstr("TEST.EXE")), 0, size, 0 };
    CHECK(call("GetFileVersionInfoA", 4, nodata) == 0 && last_error() == 13);

    /* failures, with the errors Windows leaves */
    CHECK(size_of("missing.exe", h) == 0 && *h == 0 && last_error() == 2);
    CHECK(size_of("nover.exe", h) == 0 && last_error() == 1813);
    CHECK(size_of("plain.txt", h) == 0 && last_error() == 193);
    CHECK(size_of("", h) == 0 && last_error() == 161);
    CHECK(size_of(NULL, h) == 0 && last_error() == 87);
    CHECK(info("missing.exe", size, buf) == 0 && last_error() == 2);

    /* a bare name from another current directory: the program's own folder (C:\TEST.EXE's) */
    CHECK(chdir(sub) == 0);
    hle_path_changed();
    CHECK(size_of("TEST.EXE", h) == 2 * v.n + 4);
    CHECK(size_of("C:\\TEST.EXE", h) == 2 * v.n + 4);
    CHECK(size_of("sub\\TEST.EXE", h) == 0 && last_error() == 2);
    CHECK(chdir(tmp) == 0);
    hle_path_changed();
}

/* sub_004D0920 on the user's gta2.exe: GetFileVersionInfoSizeA("GTA2.EXE"), malloc, GetFileVersionInfoA,
 * VerQueryValueA("\\"), then dwProductVersionMS's words into [0x673F54] and [0x673F58]. */
static int test_real(void) {
    const char *dir = getenv("GTA2_DATA");
    char game[PATH_MAX], p[PATH_MAX + 16];
    int found = 0;
    if (dir) {
        snprintf(p, sizeof p, "%s/..", dir);
        found = realpath(p, game) && (snprintf(p, sizeof p, "%s/gta2.exe", game), access(p, R_OK) == 0);
        if (!found) found = realpath(dir, game) && (snprintf(p, sizeof p, "%s/gta2.exe", game), access(p, R_OK) == 0);
    }
    if (!found) found = realpath("gta2-game/extracted", game) && (snprintf(p, sizeof p, "%s/gta2.exe", game), access(p, R_OK) == 0);
    if (!found) return 0;
    hle_set_drive('C', game);
    CHECK(chdir(game) == 0);
    hle_path_changed();
    uint32_t *h = hle_alloc(4), *ptr = hle_alloc(4), *len = hle_alloc(4);
    uint32_t size = size_of("GTA2.EXE", h);
    CHECK(size == 2 * 0x344 + 4);
    uint8_t *buf = hle_alloc(size);
    CHECK(info("GTA2.EXE", size, buf) == 1);
    CHECK(query(buf, "\\", ptr, len) == 1 && *len == 52);
    uint32_t major = MEM16(*ptr + 0x12), minor = MEM32(*ptr + 0x10) & 0xFFFFu;
    CHECK(major == 9 && minor == 6);
    printf("GTA2.EXE through the guest ABI: GetFileVersionInfoSizeA %u, version %u.%u\n", size, major, minor);
    return 1;
}

int main(void) {
    win32hle_register(gta2_version_shims);
    recomp_host_init();
    char tmpl[PATH_MAX], tmp[PATH_MAX];
    snprintf(tmpl, sizeof tmpl, "%s/gta2-version.XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    CHECK(mkdtemp(tmpl) != NULL && realpath(tmpl, tmp));
    char start[PATH_MAX];
    CHECK(getcwd(start, sizeof start) != NULL);
    test_synthetic(tmp);
    int real = test_real();
    CHECK(chdir(start) == 0);
    const char *names[] = { "TEST.EXE", "nover.exe", "plain.txt", "sub" };
    for (int i = 0; i < 4; i++) {
        char q[PATH_MAX + 16];
        snprintf(q, sizeof q, "%s/%s", tmp, names[i]);
        remove(q);
    }
    rmdir(tmp);
    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    if (!real) { printf("guest ABI cases passed; no gta2.exe beside GTA2_DATA: real part skipped\n"); return 77; }
    printf("all guest ABI version cases passed\n");
    return 0;
}
