/* GTA2 on Android (docs/android.md): the app's entry. SDLActivity loads
 * libmain.so and calls SDL_main on its SDL thread. This file:
 *   1. starts the log (gta2_android_log.c) and says what this build is;
 *   2. sets the game's variables: the defaults (the game's path, Vulkan's
 *      pipeline cache GTA2_VK_CACHE), then files/env.txt (GTA2_SOFTWARE_D3D=1
 *      there draws Direct3D in software instead of Vulkan);
 *   3. reserves the guest's 4 GB at RECOMP_MEM_BASE (hle_mem_init) and
 *      proves the checked reads work on this device (android_vm_read);
 *   3b. brings up SDL's pads; only when env.txt sets GTA2_PAD_FILE (a test),
 *      attaches the test pad, an SDL virtual gamepad driven by that file
 *      (gta2_android_pad.c); then the touch overlay's pad, "GTA2 touch"
 *      (gta2_android_touch.c), when the overlay is shown;
 *   4. runs the Mac's main (gta2_host_main, src/macos/gta2_main.c) on a
 *      thread with a 64 MB stack, from the game folder (the cwd), as
 *        gta2 --run --fullscreen --game <files>/gta2/game [files/args.txt lines]
 *   5. ends the process with the game's code, so a relaunch is a fresh process.
 *
 * files/env.txt: "VAR=value" lines, set with overwrite after the defaults; a
 * line whose first non-blank character is '#' is a comment; a value that
 * starts with @FILES@ has it replaced by the files folder.
 * files/args.txt: one extra argument per line (empty lines skipped).
 * GTA2_TEST_EXIT=1 (test only, set from a test's env.txt, which stop.sh
 * deletes): one marker line on stdout, then _exit(0) with no flush, as the
 * game's ExitProcess path ends; the marker must be in the log file. */
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define SDL_MAIN_HANDLED
#include <SDL2/SDL.h>
#include <libavutil/avutil.h>
#include "win32hle.h"
#include "android_vm_read.h"
#include "gta2_android_log.h"
#include "gta2_android_pad.h"
#include "gta2_android_touch.h"

int gta2_host_main(int argc, char **argv);   /* src/macos/gta2_main.c's main, renamed by cmake/Gta2Android.cmake */

#define GAME_STACK (64u << 20)
#define MAX_ARGS 64

static char s_files[1024];
static char s_game[1100];                    /* <files>/gta2/game, the --game folder */

/* value with a leading @FILES@ replaced by the files folder, into out */
static void expand(const char *value, char *out, size_t n) {
    static const char tok[] = "@FILES@";
    if (!strncmp(value, tok, sizeof tok - 1)) snprintf(out, n, "%s%s", s_files, value + sizeof tok - 1);
    else snprintf(out, n, "%s", value);
}

static void set_var(const char *name, const char *value) {
    char v[2048];
    expand(value, v, sizeof v);
    setenv(name, v, 1);
}

static int valid_name(const char *s, size_t n) {
    if (!n || !(s[0] == '_' || (s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z'))) return 0;
    for (size_t i = 1; i < n; i++)
        if (!(s[i] == '_' || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= 'a' && s[i] <= 'z') || (s[i] >= '0' && s[i] <= '9')))
            return 0;
    return 1;
}

static void chomp(char *s) {
    size_t n = strlen(s);
    while (n && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = 0;
}

static void read_env_txt(void) {
    char path[1100], line[2048];
    snprintf(path, sizeof path, "%s/env.txt", s_files);
    FILE *f = fopen(path, "r");
    if (!f) return;
    for (int no = 1; fgets(line, sizeof line, f); no++) {
        chomp(line);
        const char *p = line + strspn(line, " \t");
        if (!*p || *p == '#') continue;
        const char *eq = strchr(p, '=');
        if (!eq || !valid_name(p, (size_t)(eq - p))) {
            printf("[android] env.txt line %d is not VAR=value: ignored\n", no);
            continue;
        }
        char name[256];
        snprintf(name, sizeof name, "%.*s", (int)(eq - p), p);
        set_var(name, eq + 1);
        printf("[android] env.txt: %s=%s\n", name, getenv(name));
    }
    fclose(f);
}

/* argv: gta2 --run --fullscreen --game <files>/gta2/game, then files/args.txt's lines */
static int build_args(char **argv) {
    static char extra[MAX_ARGS][1024];
    snprintf(s_game, sizeof s_game, "%s/gta2/game", s_files);
    int argc = 0;
    argv[argc++] = "gta2";
    argv[argc++] = "--run";
    argv[argc++] = "--fullscreen";
    argv[argc++] = "--game";
    argv[argc++] = s_game;
    char path[1100];
    snprintf(path, sizeof path, "%s/args.txt", s_files);
    FILE *f = fopen(path, "r");
    if (f) {
        char line[1024];
        for (int k = 0; fgets(line, sizeof line, f);) {
            chomp(line);
            if (!line[0]) continue;
            if (argc == MAX_ARGS) {
                printf("[android] args.txt: more than %d arguments, the rest ignored\n", MAX_ARGS - 5);
                break;
            }
            snprintf(extra[k], sizeof extra[k], "%s", line);
            printf("[android] args.txt: %s\n", extra[k]);
            argv[argc++] = extra[k++];
        }
        fclose(f);
    }
    argv[argc] = NULL;
    return argc;
}

/* The /proc/self/maps line whose range holds addr. */
static void log_maps_line(uintptr_t addr) {
    FILE *f = fopen("/proc/self/maps", "r");
    char line[512];
    int found = 0;
    if (f) {
        while (!found && fgets(line, sizeof line, f)) {
            uintptr_t lo, hi;
            if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR, &lo, &hi) == 2 && lo <= addr && addr < hi) {
                chomp(line);
                printf("[android] maps: %s\n", line);
                found = 1;
            }
        }
        fclose(f);
    }
    if (!found) printf("[android] maps: no line holds %#" PRIxPTR "%s\n", addr, f ? "" : " (/proc/self/maps unreadable)");
}

/* The checked reads (android_vm_read, process_vm_readv) on this device: a
 * local variable reads, the guest block's reserved (PROT_NONE) page 0x10000
 * fails with EFAULT and no signal. */
static void check_reads(void) {
    volatile uint64_t local = 0x4754413200000000ull | (uint64_t)getpid();
    uint64_t got = 0;
    errno = 0;
    if (!android_vm_read((const void *)&local, &got, sizeof got)) {
        printf("[android] checked reads broken: a mapped page did not read (errno %d, %s)\n", errno, strerror(errno));
        return;
    }
    if (got != local) {
        printf("[android] checked reads broken: a mapped page read %#" PRIx64 ", not %#" PRIx64 "\n", got, (uint64_t)local);
        return;
    }
    const void *reserved = (const void *)((uintptr_t)g_mem_base + 0x10000u);
    uint8_t buf[16];
    errno = 0;
    if (android_vm_read(reserved, buf, sizeof buf)) {
        printf("[android] checked reads broken: the reserved page at %p read\n", reserved);
        return;
    }
    if (errno != EFAULT) {
        printf("[android] checked reads broken: the reserved page at %p failed with errno %d (%s), not EFAULT\n", reserved,
               errno, strerror(errno));
        return;
    }
    printf("[android] checked reads: a mapped page reads, a reserved page does not\n");
}

struct game { int argc; char **argv; int rc; };

static void *game_thread(void *arg) {
    struct game *g = arg;
    g->rc = gta2_host_main(g->argc, g->argv);
    return NULL;
}

__attribute__((visibility("default"))) int SDL_main(int argc, char *argv[]) {
    (void)argc, (void)argv;                  /* SDLActivity's own; the game's are built below */
    const char *files = SDL_AndroidGetInternalStoragePath();
    snprintf(s_files, sizeof s_files, "%s", files ? files : "/data/local/tmp/gta2");
    mkdir(s_files, 0700);
    gta2_android_log_start(s_files);
    printf("[android] GTA2 stage 2, files at %s\n", s_files);
    /* The movies are win32hle's bink.c on our ffmpeg (tools/android/build_ffmpeg.sh), staged by
     * cmake/Gta2Android.cmake with bink-gta2-layout.patch: GTA2's (older) Bink has StretchWidth and
     * StretchHeight before Frames, so its end test (FrameNum == Frames, at +0x14 and +0x10) reads the
     * real fields and a movie ends by itself. bink.c answers every Bink call GTA2 imports, the BinkBuffer
     * family included; BinkOpenMiles and BinkGetSummary are gta2_main.c's. */
    printf("[android] Bink movies: win32hle's bink.c on ffmpeg %s (LGPL 2.1+), GTA2's Bink 1.x layout\n",
           av_version_info());

    set_var("HLE_EXE_PATH", "@FILES@/gta2/gta2");
    /* Vulkan's pipeline cache (d3d_vulkan.c, vkh): built once, read back by each start after. */
    char cache_dir[1100];
    snprintf(cache_dir, sizeof cache_dir, "%s/cache", s_files);
    if (mkdir(cache_dir, 0700) != 0 && errno != EEXIST)
        printf("[android] cannot make %s: %s (the pipeline cache stays in memory)\n", cache_dir, strerror(errno));
    set_var("GTA2_VK_CACHE", "@FILES@/cache/vk-pipelines.bin");
    read_env_txt();
    /* gta2_main.c draws Direct3D on the GPU (Vulkan, d3d_vulkan.c) unless GTA2_SOFTWARE_D3D is set. */
    printf("[android] Direct3D: Vulkan unless env.txt sets GTA2_SOFTWARE_D3D=1\n");
    const char *test_exit = getenv("GTA2_TEST_EXIT");
    if (test_exit && !strcmp(test_exit, "1")) {
        printf("[android] GTA2_TEST_EXIT: this line, then _exit(0)\n");
        _exit(0);
    }

    hle_mem_init();                          /* the guest's 4 GB, or hle_fatal */
#ifdef RECOMP_MEM_BASE
    printf("[android] guest memory at %#" PRIxPTR " (RECOMP_MEM_BASE), 4 GB reserved\n", (uintptr_t)g_mem_base);
#else
    printf("[android] guest memory at %#" PRIxPTR " (chosen at run time), 4 GB reserved\n", (uintptr_t)g_mem_base);
#endif
    log_maps_line((uintptr_t)g_mem_base);
    check_reads();

    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
    /* AAudio, with no fallback: during a movie two SDL audio devices play at once (gta_mixer.c's and
     * dsound.c's, the movie's sound), and SDL 2.32's OpenSL ES backend keeps one player in file-scope
     * globals; AAudio gives each device its own stream. Set before the game thread, so before gta_mixer.c
     * brings up SDL audio. */
    SDL_SetHint(SDL_HINT_AUDIODRIVER, "aaudio");
    printf("[android] audio: SDL's AAudio driver (two devices play at once during a movie)\n");

    /* SDL's pads, always: the touch overlay's pad needs them, and a physical pad is found through them. Then the
     * test pad, only for a test's env.txt (stop.sh deletes it and pad.txt), then the touch pad: in that order the
     * test pad is device index 0, the one gta_pad.c opens first, so a test drives the game with its own file.
     * Both before the game thread, so gta_pad.c finds them as it finds a plugged-in pad. */
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER) != 0) {
        printf("[android] no SDL joystick subsystem (%s): no test pad, no touch pad, no physical pad\n", SDL_GetError());
    } else {
        const char *pad_file = getenv("GTA2_PAD_FILE");
        if (pad_file && *pad_file) gta2_android_pad_start(pad_file);   /* logs its own failure */
        gta2_android_touch_start();                                    /* logs its own state and failure */
    }

    static char *args[MAX_ARGS + 1];
    struct game g = { build_args(args), args, 1 };   /* rc 1 unless the game runs and says otherwise */
    /* The game starts in its own folder, as a Windows shortcut's "Start in" gives it. gta2_main.c looks
     * up the lifted DLLs' names (hle_host_path, without case) against the cwd before its own chdir there:
     * from "/", on Android's case-sensitive storage, "dmavideo.dll" would not find the owner's
     * Dmavideo.dll, which the Mac's file system finds by ignoring case. Without the folder the chdir
     * fails and gta2_main.c says so itself ("no game folder at ..."). */
    if (chdir(s_game) != 0 && errno != ENOENT) printf("[android] cannot enter %s: %s\n", s_game, strerror(errno));
    pthread_attr_t attr;
    pthread_t th;
    pthread_attr_init(&attr);
    int err = pthread_attr_setstacksize(&attr, GAME_STACK);
    if (!err) {
        printf("[android] game thread: 64 MB stack\n");
        err = pthread_create(&th, &attr, game_thread, &g);
    }
    pthread_attr_destroy(&attr);
    if (err) {
        printf("[android] no game thread: %s\n", strerror(err));
    } else {
        pthread_join(th, NULL);
        printf("[android] game returned %d\n", g.rc);
    }
    gta2_android_log_stop();
    exit(g.rc);
}
