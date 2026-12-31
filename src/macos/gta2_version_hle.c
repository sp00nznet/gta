/* version.dll for GTA2: GetFileVersionInfoSizeA, GetFileVersionInfoA and
 * VerQueryValueA on the named file's own RT_VERSION resource
 * (gta2_version.c). win32hle's advapi32.c answers all three as failures (no
 * version resources there), and GTA2 takes its own version from them:
 * sub_004D1170 calls sub_004D0920, which reads GTA2.EXE's VS_FIXEDFILEINFO
 * ("\\") and keeps dwProductVersionMS's words in [0x673F54] and [0x673F58].
 * The replays carry that version ("v9.6" in data/attract/attr*.rep) and
 * sub_0045F270 refuses one whose version differs, a hard error that ends the
 * game: the attract mode, a minute idle on the menu, quit the game. These
 * answers are registered ahead of win32hle's, for GTA2 alone (gta2_main.c);
 * GTA1 keeps advapi32.c's (its exe imports no version.dll). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "gta2_version.h"

#define MAX_FILE (256u << 20)

/* The file named, found as win32hle's LoadLibraryA finds a module (the
 * search LoadLibraryEx's data-file load makes): the name as given, absolute
 * or from the current directory, then a bare name in the program's own
 * folder (GetModuleFileNameA's). 1 with its host path. */
static int find_file(const char *name, char *host, size_t n) {
    if (hle_host_path(name, host, n)) return 1;
    uint32_t get_name = hle_resolve("GetModuleFileNameA");
    if (strpbrk(name, "\\/:") || !get_name) return 0;
    char *exe = hle_alloc(260);
    if (!exe) return 0;
    uint32_t args[3] = { 0, hle_va(exe), 260 };
    int found = 0;
    if (hle_call_guest(get_name, 3, args)) {
        char g[600];
        const char *bs = strrchr(exe, '\\');
        snprintf(g, sizeof g, "%.*s\\%s", bs ? (int)(bs - exe) : 0, exe, name);
        found = hle_host_path(g, host, n);
    }
    hle_free(exe);
    return found;
}

/* The named file's version resource, copied out (free it): 0, or the Win32
 * error Windows leaves. */
static uint32_t load_version(const char *name, uint8_t **res, uint32_t *size, char *host, size_t host_n) {
    *res = NULL, *size = 0, host[0] = 0;
    if (!name) return GTA2_VER_ERROR_INVALID_PARAMETER;
    if (!*name) return GTA2_VER_ERROR_BAD_PATHNAME;
    if (!find_file(name, host, host_n)) return GTA2_VER_ERROR_FILE_NOT_FOUND;
    FILE *fp = fopen(host, "rb");
    if (!fp) return GTA2_VER_ERROR_FILE_NOT_FOUND;
    uint32_t err = GTA2_VER_ERROR_BAD_EXE_FORMAT;
    uint8_t *file = NULL;
    long len = fseek(fp, 0, SEEK_END) == 0 ? ftell(fp) : -1;
    if (len > 0 && (unsigned long)len <= MAX_FILE && fseek(fp, 0, SEEK_SET) == 0 && (file = malloc((size_t)len)) &&
        fread(file, 1, (size_t)len, fp) == (size_t)len) {
        size_t off;
        err = gta2_ver_find(file, (size_t)len, &off, size);
        if (!err && !(*res = malloc(*size ? *size : 1))) err = GTA2_VER_ERROR_RESOURCE_DATA_NOT_FOUND;
        if (!err) memcpy(*res, file + off, *size);
    }
    free(file);
    fclose(fp);
    if (err) *size = 0;
    return err;
}

static void v_GetFileVersionInfoSizeA(void) {            /* (name, &handle) */
    char host[1024];
    uint8_t *res;
    uint32_t size, err = load_version(ASTR(0), &res, &size, host, sizeof host);
    free(res);
    if (A32(1)) MEM32(A32(1)) = 0;
    fprintf(stderr, "[version] GetFileVersionInfoSizeA(\"%s\"): ", ASTR(0) ? ASTR(0) : "(null)");
    if (err) {
        fprintf(stderr, "error %u\n", err);
        hle_set_last_error(err);
        RET(0, 2);
    }
    fprintf(stderr, "%s, a %u-byte VS_VERSIONINFO\n", host, size);
    hle_set_last_error(0);
    RET(gta2_ver_info_size(size), 2);
}

static void v_GetFileVersionInfoA(void) {                /* (name, handle (unused), size, data) */
    uint32_t cap = A32(2), data = A32(3);
    if (!data) { hle_set_last_error(GTA2_VER_ERROR_INVALID_DATA); RET(0, 4); }
    char host[1024];
    uint8_t *res;
    uint32_t size, err = load_version(ASTR(0), &res, &size, host, sizeof host);
    if (err) { hle_set_last_error(err); RET(0, 4); }
    gta2_ver_info_copy(res, size, (uint8_t *)hle_ptr(data), cap);
    free(res);
    hle_set_last_error(0);
    RET(1, 4);
}

static void v_VerQueryValueA(void) {                     /* (block, sub-block, &value, &length) */
    uint32_t block = A32(0), out = A32(2), out_len = A32(3), off, len;
    int text;
    if (!block) RET(0, 4);
    uint8_t *b = (uint8_t *)hle_ptr(block);
    uint32_t avail = MEM16(block);                       /* the block's own wLength */
    if (!gta2_ver_query(b, avail, ASTR(1), &off, &len, &text)) {
        if (out_len) MEM32(out_len) = 0;
        hle_set_last_error(GTA2_VER_ERROR_RESOURCE_TYPE_NOT_FOUND);
        RET(0, 4);
    }
    if (text && !gta2_ver_is16(b)) {                     /* a string: its ANSI copy past the block */
        len = gta2_ver_text_ansi(b, off, len);
        off += avail + 4u;
    }
    if (out) MEM32(out) = block + off;
    if (out_len) MEM32(out_len) = len;
    RET(1, 4);
}

const win32hle_shim gta2_version_shims[] = {
    { "GetFileVersionInfoSizeA", v_GetFileVersionInfoSizeA },
    { "GetFileVersionInfoA",     v_GetFileVersionInfoA },
    { "VerQueryValueA",          v_VerQueryValueA },
    { 0, 0 }
};
