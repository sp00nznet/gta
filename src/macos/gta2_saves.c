/*
 * gta2_saves.c - GTA2's status saves, written whole or not at all.
 *
 * sub_0047EF40 saves a slot to the file its caller names, or else to
 * "player\plyslot%d.svg" formatted into 0x005E9808, opening it seven times through
 * the CRT: "wb" for the 0x748-byte header, then "ab" for each of three size
 * and payload pairs, closing it each time. A crash or a full disk in between
 * left a truncated save in place of the old one.
 *
 * Here, once the routine has its name, it writes under that name plus ".tmp"
 * instead (a copy of the name, so no caller's string is touched): every chunk,
 * unchanged, goes into plyslotN.svg.tmp, and when the routine returns that
 * file is synced, renamed over plyslotN.svg and the directory synced. Until the rename the old save is
 * untouched; after it the new one is whole. If the routine does not reach
 * its return (the game's own error exits), nothing is renamed, and the next
 * save starts its temporary file afresh. The order follows the transaction
 * the parallel audit validated (fsync, rename, directory fsync; plain fsync,
 * not F_FULLFSYNC). GTA2_DIRECT_SAVES=1 keeps the original in-place writes.
 *
 * GTA2_SAVE_TEST_KILL=before_rename|after_rename kills the process at that
 * point, for the interruption test (tools/audit_gta2_macos.py's scenarios).
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "win32hle.h"

#define NAME_CAP 256u                                /* longest name taken */

static char g_dest[1024], g_tmp[1024];
static int g_active;

static void test_kill(const char *stage) {
    const char *at = getenv("GTA2_SAVE_TEST_KILL");
    if (at && !strcmp(at, stage)) {
        fprintf(stderr, "[saves] test: killed %s\n", stage);
        fflush(stderr);
        raise(SIGKILL);
    }
}

/* Where the routine's two ways to the file name meet (0x0047EF7B): the name
 * is in ebx, a caller's string or the formatted plyslot%d.svg. The returned
 * name (ebx from here to the routine's end, which pops the caller's back) is
 * this file's own copy with ".tmp"; the caller's string is not written. */
static uint32_t g_tmp_va;
uint32_t gta2_save_redirect(uint32_t name_va) {
    g_active = 0;
    const char *name = name_va ? (const char *)hle_ptr(name_va) : NULL;
    size_t n = name ? strnlen(name, NAME_CAP) : 0;
    if (getenv("GTA2_SAVE_TRACE")) fprintf(stderr, "[saves] trace: routine saves '%.*s'\n", (int)n, name ? name : "");
    if (getenv("GTA2_DIRECT_SAVES") || n < 5 || n + 5 > NAME_CAP || strcasecmp(name + n - 4, ".svg")) return name_va;
    if (!g_tmp_va) {
        void *p = hle_alloc(NAME_CAP);
        if (!p) return name_va;
        g_tmp_va = hle_va(p);
    }
    char *tmp = (char *)hle_ptr(g_tmp_va);
    memcpy(tmp, name, n);
    memcpy(tmp + n, ".tmp", 5);
    hle_host_path_for_write(name, g_dest, sizeof g_dest, 1);
    hle_host_path_for_write(tmp, g_tmp, sizeof g_tmp, 0);
    if (unlink(g_tmp) == 0) fprintf(stderr, "[saves] an interrupted save's temporary file removed\n");
    hle_path_changed();
    g_active = 1;
    return g_tmp_va;
}

/* At the routine's return (0x0047F0A4): publish the whole file. */
void gta2_save_commit(void) {
    if (getenv("GTA2_SAVE_TRACE")) fprintf(stderr, "[saves] trace: routine returns, active %d\n", g_active);
    if (!g_active) return;
    g_active = 0;
    int fd = open(g_tmp, O_RDONLY);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) < 0 || st.st_size <= 0) {
        fprintf(stderr, "[saves] %s missing or empty: the save is not published\n", g_tmp);
        if (fd >= 0) close(fd);
        return;
    }
    int ok = fsync(fd) == 0;
    close(fd);
    if (!ok) { fprintf(stderr, "[saves] cannot sync %s (%s): not published\n", g_tmp, strerror(errno)); return; }
    test_kill("before_rename");
    if (rename(g_tmp, g_dest) != 0) {
        fprintf(stderr, "[saves] cannot replace %s (%s): the old save stays\n", g_dest, strerror(errno));
        return;
    }
    hle_path_changed();
    test_kill("after_rename");
    char dir[1024];
    snprintf(dir, sizeof dir, "%s", g_dest);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0; else strcpy(dir, ".");
    int dfd = open(dir, O_RDONLY);
    int dir_ok = dfd >= 0 && fsync(dfd) == 0;
    if (dfd >= 0) close(dfd);
    fprintf(stderr, "[saves] %s written whole (%lld bytes)%s\n", g_dest, (long long)st.st_size,
            dir_ok ? "" : "; the directory could not be synced");
}
