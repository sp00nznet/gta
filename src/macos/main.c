/*
 * Grand Theft Auto (1997) static recompilation -- the native macOS host.
 *
 * The same lifted C as the Windows build (src/recomp/gen), on pcrecomp's
 * runtime/win32hle instead of the Windows engine: every Win32 import the
 * game makes is answered by win32hle itself (files, windows and messages,
 * GDI and palettes, DirectDraw in software, Winsock, the registry, Miles
 * by our own gta_mss.c), so no Wine, no Rosetta, no Windows DLLs: a 64-bit
 * arm64 program whose guest is the game's own code.
 *
 * The guest's 4 GB is one block of the host's memory at RECOMP_MEM_BASE
 * (win32hle's guest_mem.c), the image goes at its own address in it, and
 * what is specific to this game is what is here: where the image goes, the
 * registry the game cannot start without, the remaster settings, and the
 * fault report.
 *
 * Modeled on redalert2-recomp's src/linux/main.c and this repo's
 * src/engine/main.c.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <limits.h>
#include <SDL2/SDL.h>

#include "win32hle.h"
#include "gta_mixer.h"
#include "gta_keys.h"
#include "pe_loader.h"
#include "host.h"
#include "gta1_present.h"
#include "gta1_text.h"

#include "../remaster/remaster.h"   /* g_rm (defined in gta_hooks.c) */

/* the Miles answers (gta_mss.c) and the Smacker answers (gta_smack.c) */
extern const win32hle_shim gta_mss_shims[];
extern const win32hle_shim gta_smack_shims[];
extern const win32hle_shim gta_net_shims[];

/* the network game (gta_net.c): where the host is */
extern char g_dp_join[128];
extern int  g_dp_port;

/* the F10 settings menu (gta_menu.c) and the gamepad (gta_pad.c) */
void gta_menu_start(void);
void gta_pad_start(void);
void gta_pad_pump(void);

#define GTA_IMAGE_BASE 0x00400000u
#define GTA_EXE_NAME   "WINO\\Grand Theft Auto.exe"

static int g_headless, g_fullscreen = -1;   /* -1: as the settings say */
static int g_pacing_even = 1;                /* the default: one present per game frame -- the game writes
                                             * the primary in passes (city, then HUD), and a flip under
                                             * 48 ms after the last one shown waits for the pump, which
                                             * shows the finished frame (--pacing all: every write) */
static unsigned g_watchdog_s;
extern int win32hle_trace;

/* ---- game-specific answers ------------------------------------------- */

/* Message boxes print; headless, a question is answered No (as RA2's host
 * answers: a MessageBox in an unattended run must not stop it). */
static int g_msg_no;
static void gta_MessageBoxA(void) {
    uint32_t type = A32(3), buttons = type & 0xF;
    uint32_t answer = g_msg_no && (buttons == 4 || buttons == 3) ? 7u
                    : (buttons == 4 || buttons == 3) ? 6u : 1u;
    fprintf(stderr, "[messagebox] %s: %s -> %u\n",
            ASTR(2) ? ASTR(2) : "", ASTR(1) ? ASTR(1) : "", answer);
    RET(answer, 4);
}

static const win32hle_shim g_gta_shims[] = {
    { "MessageBoxA", gta_MessageBoxA },
    { 0, 0 }
};

/*
 * A registry of the game's own, for the two keys it cannot start without
 * (src/engine/iat_bridge.c): the installer and GTA Settings.exe write these,
 * and a failed lookup is fatal (FatalError -257). The bindings are scan
 * codes (0x80 set = extended key), the "Default Keys" preset of GTA
 * Settings.exe: turn left, turn right, forwards, backwards, brake,
 * enter/exit vehicle, attack, next weapon, previous weapon, special.
 */
#define HKLM 0x80000002u
static const uint32_t k_controls[10] = { 0xCB, 0xCD, 0xC8, 0xD0, 0x39, 0x1C, 0x1D, 0x2D, 0x2C, 0x0F };

static void registry_seed(void) {
    char name[16];
    for (int i = 0; i < 10; i++) {
        snprintf(name, sizeof name, "Control %d", i);
        hle_reg_set_dword(HKLM, "SOFTWARE\\DMA Design\\Grand Theft Auto\\Controls", name, k_controls[i]);
    }
    hle_reg_set_dword(HKLM, "SOFTWARE\\DMA Design\\Grand Theft Auto", "Language", 0);
}

/* ---- faults and the watchdog ------------------------------------------ */

static void report(const char *why) {
    fprintf(stderr, "\n=== %s ===\n  in lifted sub_%08X, last import %s\n", why, g_cur_func,
            g_cur_import ? g_cur_import : "(none)");
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    fprintf(stderr, "last indirect calls (newest first):\n");
    for (int i = 1; i <= 40 && i <= (int)g_icall_trace_idx; i++) {
        uint32_t k = (g_icall_trace_idx - i) & (ICALL_TRACE_SIZE - 1);
        const char *nm = hle_name(g_icall_trace[k]);
        fprintf(stderr, "  0x%08X  from 0x%08X  %s\n", g_icall_trace[k], g_icall_from[k], nm ? nm : "");
    }
    fprintf(stderr, "guest stack at %08X:", g_esp);
    for (int k = 0; k < 64; k++) fprintf(stderr, "%s%08X", k % 8 ? " " : "\n  ", MEM32(g_esp + 4 * k));
    fprintf(stderr, "\n");
}

static void on_fault(int sig, siginfo_t *si, void *uc) {
    static volatile int once;
    (void)uc;
    if (__sync_lock_test_and_set(&once, 1)) _exit(3);
    char why[96];
    snprintf(why, sizeof why, "fault: signal %d, address %p", sig, si->si_addr);
    report(why);
    fflush(stderr);
    _exit(3);
}

static void *watchdog(void *arg) {
    (void)arg;
    sleep(g_watchdog_s);
    fprintf(stderr, "\n[watchdog] %u s: in sub_%08X, last import %s, %u indirect calls\n",
            g_watchdog_s, g_cur_func, g_cur_import ? g_cur_import : "(none)", g_icall_count);
    fflush(stderr);
    hle_exit(4);
    return NULL;
}

/* ---- the pump: what the host does while the game pumps messages ------- */

/*
 * --pacing even: the game's own in-game cadence is ~48-52 ms a frame (the
 * engine's, at any resolution), and 22 frames a second on a 60 Hz display
 * holds each one for 2 then 3 vsyncs alternately -- the picture is even but
 * the motion stutters. Holding every frame for at least ~48 ms makes the
 * display skip to the game's own rhythm instead: frames that arrive a few ms
 * apart show together, and the cadence stays even. screen.c's hook draws
 * the primary; wrapping it decides when. */
static void (*s_show_frame)(void);
static uint32_t g_last_show;
static void pacing_hook(void) {
    if (g_pacing_even) {
        uint32_t now = hle_ticks_ms();
        if (g_last_show && (int32_t)(now - g_last_show) < 48) return;   /* hold */
        g_last_show = now;
    }
    s_show_frame();
}

/* Every ~3.3 s, a checksum of the frame: a run's progress can be seen from
 * the log (headless) without a picture. The seq the primary carries counts
 * the frames the game flipped, so a rate goes here too. */
static long g_shown;
static uint32_t checksum(const uint8_t *px, int w, int h, int pitch, int bpp) {
    uint32_t sum = 0;
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w * bpp / 8; x += 16) sum = sum * 31 + px[(size_t)y * pitch + x];
    return sum;
}
static uint32_t g_last_seq, g_seq_per_s, g_seq_tick;
/* What reached the screen: presents a second, and of them the distinct game
 * frames (a frame the game flipped but the presenter never showed is lost to
 * the eye). The frame hook runs on each present. */
static uint32_t g_shown_per_s, g_distinct_per_s, g_shown_seq_last = ~0u;
static void count_shown(const uint8_t *px, int w, int h, int pitch, int bpp) {
    (void)px, (void)w, (void)h, (void)pitch, (void)bpp;
    unsigned seq = 0;
    const uint8_t *p; const uint32_t *pal; int a, b, c, d;
    g_shown_per_s++;
    static int log_iv = -1;
    static uint32_t last_at;
    if (log_iv < 0) log_iv = getenv("GTA_PRESENT_LOG") != NULL;
    if (log_iv) { uint32_t now = hle_ticks_ms(); if (last_at) fprintf(stderr, "[present] +%u\n", now - last_at); last_at = now; }
    if (hle_dd_frame(&p, &a, &b, &c, &d, &pal, &seq) && seq != g_shown_seq_last) g_distinct_per_s++, g_shown_seq_last = seq;
}
static uint32_t g_seq_last_at, g_seq_max_gap;   /* pacing: the worst gap between two flips, in ms */

/* Quit from the window's close button or Cmd+Q is SDL_QUIT, which the
 * presenter turns into WM_CLOSE. Give the game a moment to exit on its own,
 * then go: RA2's host had to, and the quit prompt may be unanswered. */
#define QUIT_GRACE_S 3
static void *quit_grace(void *arg) {
    (void)arg;
    sleep(QUIT_GRACE_S);
    fprintf(stderr, "[host] quit: the game did not exit in %d s, leaving\n", QUIT_GRACE_S);
    hle_exit(0);
    return NULL;
}
static int quit_watch(void *ud, SDL_Event *e) {
    static int once;
    (void)ud;
    if (e->type == SDL_QUIT && !once++) {
        pthread_t t;
        pthread_create(&t, NULL, quit_grace, NULL);
        pthread_detach(t);
    }
    return 1;
}

/* ---- the world before the HUD -------------------------------------------
 * sub_00430D40 draws a frame into the page the row table points at: the city
 * (sub_004389F0), then the HUD over it (sub_00483390: the score, the arrow,
 * the pager). tools/patch_gen.py calls here at the top of sub_00483390. While
 * gta1_present.m wants the world alone (SMAA, bloom), the city is copied out
 * before the HUD lands on it, with the page it is in. */
extern uint32_t g_rows_va;
extern void gta1_gpu_city_done(void), gta1_gpu_set(int on);
void gta1_world_drawn(void) {
    static uint16_t *buf;
    static size_t n;
    const uint8_t *px;
    const uint32_t *pal;
    int w, h, pitch, bpp;
    gta1_gpu_city_done();                                /* GTA1_GPU_CHECK: the city drawn on the GPU too */
    gta1_text_begin();                                   /* the HUD's letters, from here on (HD text) */
    if (!gta1_present_world_wanted()) return;
    if (!hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, NULL) || bpp != 16 || w <= 0 || h <= 0) return;
    if (n < (size_t)w * h) {
        free(buf);
        n = (size_t)w * h;
        if (!(buf = malloc(n * 2))) { n = 0; return; }
    }
    for (int y = 0; y < h; y++)
        memcpy(buf + (size_t)y * w, &MEM8(MEM32(g_rows_va + 4u * (uint32_t)y)), (size_t)w * 2);
    gta1_present_world_taken(buf, w, h, &MEM8(MEM32(g_rows_va)));
}

/* F10's Picture, Anti-aliasing and Resampling (gta_menu.c), at once:
 * applied when they change. */
extern int gta_menu_picture(void), gta_menu_aa(void), gta_menu_scaler(void), gta_menu_fps(void);
extern void gta1_fps_set(int fps);
extern void gta1_fps_start(void);
extern int gta_menu_gpu_city(void), gta_menu_filter(void);
extern void gta1_gpu_filter(int on);
extern float gta_menu_bloom(void);
extern int gta_menu_hud(void);
extern float gta_menu_gamma(void);
extern int gta_menu_hud_smooth(void), gta_menu_hud_text(void);
static void picture_from_menu(void) {
    static int pic = -1, aa = -1, scl = -1, fps = -1, gpu = -1, filt = -1;
    static float bloom = -2;
    static int hud = -1;
    static float gamma = -1;
    static int hudf = -1, hudt = -1;
    if (gta_menu_gpu_city() != gpu) gta1_gpu_set(gpu = gta_menu_gpu_city());
    if (gta_menu_filter() != filt) gta1_gpu_filter(filt = gta_menu_filter());
    if (gta_menu_fps() != fps) gta1_fps_set(fps = gta_menu_fps());
    if (gta_menu_picture() != pic) gta1_present_preset(pic = gta_menu_picture());
    if (gta_menu_aa() != aa) gta1_present_aa(aa = gta_menu_aa());
    if (gta_menu_bloom() != bloom) gta1_present_bloom(bloom = gta_menu_bloom());
    if (gta_menu_hud() != hud) gta1_present_hud(hud = gta_menu_hud());
    if (gta_menu_gamma() != gamma) gta1_present_gamma(gamma = gta_menu_gamma());
    if (gta_menu_hud_smooth() != hudf) gta1_present_hud_smooth(hudf = gta_menu_hud_smooth());
    if (gta_menu_hud_text() != hudt) gta1_text_set(hudt = gta_menu_hud_text());
    if (gta_menu_scaler() != scl) scl = gta1_present_scaler(gta_menu_scaler());
}

static void frame_pump(void) {
    static int watching;
    if (!watching && SDL_WasInit(SDL_INIT_EVENTS)) { SDL_AddEventWatch(quit_watch, NULL); watching = 1; }
    static uint32_t next;
    const uint8_t *px;
    const uint32_t *pal;
    int w, h, pitch, bpp;
    unsigned seq = 0;
    hle_screen_pump();
    picture_from_menu();
    gta_pad_pump();                       /* the game does not poll SDL: the pad is read here */
    uint32_t now = hle_ticks_ms();
    if (hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, &seq) && seq != g_last_seq) {
        if (g_seq_last_at) {
            uint32_t gap = now - g_seq_last_at;
            if (gap > g_seq_max_gap) g_seq_max_gap = gap;
        }
        g_seq_last_at = now;
        g_last_seq = seq, g_seq_per_s++;
    }
    if (now - g_seq_tick >= 1000) {
        fprintf(stderr, "[perf] %u game frames/s, worst gap %u ms, %u of them shown (%u presents)%s\n",
                g_seq_per_s, g_seq_max_gap, g_distinct_per_s, g_shown_per_s,
                g_seq_per_s && g_seq_max_gap > 60 ? "  <-- judder" : "");
        g_seq_tick = now, g_seq_per_s = 0, g_seq_max_gap = 0, g_shown_per_s = 0, g_distinct_per_s = 0;
    }
    if ((int32_t)(now - next) < 0 || !hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, NULL)) return;
    static int every = -1;                /* GTA_SHOT_EVERY=MS: sample faster (a run of frames for a look) */
    if (every < 0) every = getenv("GTA_SHOT_EVERY") ? atoi(getenv("GTA_SHOT_EVERY")) : 0;
    next = now + (every > 0 ? (uint32_t)every : 3333u);
    fprintf(stderr, "[host] frame %ld checksum %08X (%dx%dx%d)\n",
            g_shown, checksum(px, w, h, pitch, bpp), w, h, bpp);
    gta_shoot(px, w, h, pitch, bpp, pal, g_shown++);
}

/* ---- main -------------------------------------------------------------- */

static uint32_t exe_stamp(const char *path) {
    uint8_t head[4096] = { 0 };
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    uint32_t nt = n >= 0x40 ? *(const uint32_t *)(head + 0x3C) : 0;
    return nt && nt < sizeof head - 12 ? *(const uint32_t *)(head + nt + 8) : 0;
}
#define GTA_EXE_STAMP 0x3dcfd617u   /* the freeware build this repo lifts */

int main(int argc, char **argv) {
    char game_buf[PATH_MAX];
    const char *game = "game";
    const char *scale = NULL, *lut = NULL;
    int run = 0, preset = -1, aa = -1, scaler = -1, fps = -1, gpu_city = 0, filter = -1, hud = -1, hudf = -1, hudt = -1;
    const char *hd_dir = NULL, *dump_dir = NULL;
    float lut_strength = 1.0f, bloom = -1, gamma = -1;
    setvbuf(stderr, NULL, _IONBF, 0);

    g_rm.res_w = 1920; g_rm.res_h = 1080;   /* the remaster's defaults; --classic for 640x480 */
    g_rm.view = 100;
    g_rm.scale = SCALE_SHARP;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless")) { g_headless = 1; g_msg_no = 1; }
        else if (!strcmp(argv[i], "--fullscreen")) g_fullscreen = 1;
        else if (!strcmp(argv[i], "--classic")) g_rm.classic = 1;
        else if (!strcmp(argv[i], "--mute")) hle_dsound_set_master(0.0f), mixer_mute(1);
        else if (!strcmp(argv[i], "--pacing") && i + 1 < argc) {
            const char *m = argv[++i];
            extern int gta_present_at_frame;
            g_pacing_even = strcmp(m, "all") != 0;                       /* all: every write, at once */
            gta_present_at_frame = strcmp(m, "even") != 0 && strcmp(m, "all") != 0;   /* frame, the default */
        }
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = argv[++i];
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &g_rm.res_w, &g_rm.res_h) != 2)
                { fprintf(stderr, "--res WxH\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--view") && i + 1 < argc) g_rm.view = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--join") && i + 1 < argc) snprintf(g_dp_join, sizeof g_dp_join, "%s", argv[++i]);
        else if (!strcmp(argv[i], "--port") && i + 1 < argc) g_dp_port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--trace")) win32hle_trace = 1;
        else if (!strcmp(argv[i], "--preset") && i + 1 < argc) {
            if ((preset = gta1_present_preset_of(argv[++i])) < 0) { fprintf(stderr, "--preset classic|enhanced|remastered\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--aa") && i + 1 < argc) {
            const char *m = argv[++i];
            if (strcmp(m, "off") && strcmp(m, "fxaa") && strcmp(m, "smaa")) { fprintf(stderr, "--aa off|fxaa|smaa\n"); return 1; }
            aa = !strcmp(m, "fxaa") ? 1 : !strcmp(m, "smaa") ? 2 : 0;
        }
        else if (!strcmp(argv[i], "--scaler") && i + 1 < argc) {
            if ((scaler = gta1_present_scaler_of(argv[++i])) < 0) { fprintf(stderr, "--scaler off|lanczos|metalfx\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--lut") && i + 1 < argc) lut = argv[++i];
        else if (!strcmp(argv[i], "--lut-strength") && i + 1 < argc) lut_strength = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--bloom") && i + 1 < argc) {
            char *end;
            double b = strtod(argv[++i], &end);
            if (end == argv[i] || *end || !(b >= 0 && b <= 2)) { fprintf(stderr, "--bloom 0..2 (0 off)\n"); return 1; }
            bloom = (float)b;
        }
        else if (!strcmp(argv[i], "--hud") && i + 1 < argc) {
            const char *m = argv[++i];
            hud = !strcmp(m, "original") || !strcmp(m, "1") ? 1 : !strcmp(m, "auto") ? 0 :
                  !strcmp(m, "2") ? 2 : !strcmp(m, "3") ? 3 : !strcmp(m, "4") ? 4 : -1;
            if (hud < 0) { fprintf(stderr, "--hud original|auto|2|3|4\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--hud-filter") && i + 1 < argc) {
            const char *m = argv[++i];
            if (strcmp(m, "sharp") && strcmp(m, "smooth")) { fprintf(stderr, "--hud-filter sharp|smooth\n"); return 1; }
            hudf = !strcmp(m, "smooth");
        }
        else if (!strcmp(argv[i], "--hud-text") && i + 1 < argc) {
            const char *m = argv[++i];
            if (strcmp(m, "original") && strcmp(m, "hd")) { fprintf(stderr, "--hud-text original|hd\n"); return 1; }
            hudt = !strcmp(m, "hd");
        }
        else if (!strcmp(argv[i], "--gamma") && i + 1 < argc) {
            char *end;
            double g = strtod(argv[++i], &end);
            if (end == argv[i] || *end || !(g >= 0.5 && g <= 3.0)) { fprintf(stderr, "--gamma 0.5..3.0 (1 the original)\n"); return 1; }
            gamma = (float)g;
        }
        else if (!strcmp(argv[i], "--gpu-city")) gpu_city = 1;
        else if (!strcmp(argv[i], "--hd") && i + 1 < argc) hd_dir = argv[++i];
        else if (!strcmp(argv[i], "--dump-tiles") && i + 1 < argc) dump_dir = argv[++i];
        else if (!strcmp(argv[i], "--filter") && i + 1 < argc) {
            const char *f = argv[++i];
            if (strcmp(f, "off") && strcmp(f, "smooth")) { fprintf(stderr, "--filter off|smooth\n"); return 1; }
            filter = !strcmp(f, "smooth");
        }
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) {
            fps = atoi(argv[++i]);
            if (fps != 30 && fps != 60 && fps != 120) { fprintf(stderr, "--fps 30|60|120\n"); return 1; }
        }
        else {
            printf("usage: gta1 [--run] [--headless | --fullscreen] [--scale sharp|smooth|crt|nearest|integer]\n"
                   "            [--res WxH] [--view 25..100] [--classic] [--pacing frame|even|all] [--game DIR]\n"
                   "            [--join ADDR[:PORT]] [--port N] [--mute] [--watchdog S] [--trace]\n"
                   "            [--preset classic|enhanced|remastered] [--aa off|fxaa|smaa] [--bloom 0..2] [--hud original|auto|2|3|4] [--hud-filter sharp|smooth] [--hud-text original|hd] [--gamma 0.5..3.0]\n"
                   "            [--scaler off|lanczos|metalfx] [--lut FILE.cube] [--lut-strength 0..1]\n"
                   "            [--fps 30|60|120] [--gpu-city] [--filter off|smooth] [--hd DIR] [--dump-tiles DIR]\n"
                   "\n"
                   "--game DIR is the game's install root: the folder holding WINO and GTADATA\n"
                   "            (default ./game). Controls: arrows move, Enter the car, Ctrl attack,\n"
                   "            Space brake, Z/X weapons, Tab special, Esc quit.\n");
            return !strcmp(argv[i], "--help") || !strcmp(argv[i], "-h") ? 0 : 1;
        }
    }

    char game_full[PATH_MAX], exe_host[PATH_MAX + 16];
    if (!realpath(game, game_full)) {
        /* not where we were invoked: try beside the binary
         * (build-macos/bin -> the repo root -> game) */
        char here[PATH_MAX];
        if (hle_exe_path(here, sizeof here)) {
            char *slash = strrchr(here, '/');
            if (slash) *slash = 0;
            char *bin = strrchr(here, '/');
            if (bin && !strcmp(bin + 1, "bin")) *bin = 0;
            snprintf(game_buf, sizeof game_buf, "%s/game", here);
            if (!realpath(game_buf, game_full)) {
                fprintf(stderr, "no game folder at %s (or %s)\n", game, game_buf);
                return 1;
            }
            game = game_buf;
        } else {
            fprintf(stderr, "no game folder at %s\n", game);
            return 1;
        }
    }
    hle_set_drive('C', game_full);
    /* An overlay on the game's folder: the files the game probes for but the
     * host answers itself. MGL checks that C:\WINDOWS\SYSTEM32\ddraw.dll
     * exists before it will use DirectDraw at all (GetSystemDirectoryA +
     * FindFirstFileA); win32hle answers LoadLibraryA("ddraw.dll") from its
     * own pseudo-module, so the file is never read -- but it must be found.
     * Writes under C:\ also land here, keeping the game folder pristine.
     * The stub is written here if the folder has none. */
    char overlay_full[PATH_MAX] = { 0 };
    if (!realpath("macos-overlay", overlay_full)) {
        /* not where we were invoked: beside the game folder. It need not
         * exist yet: the stub is written below. */
        char *slash = strrchr(game_full, '/');
        if (slash) snprintf(overlay_full, sizeof overlay_full, "%.*s/macos-overlay", (int)(slash - game_full), game_full);
    }
    if (overlay_full[0]) {
        char solved[PATH_MAX], stub[PATH_MAX + 32];
        mkdir(overlay_full, 0755);
        if (realpath(overlay_full, solved)) snprintf(overlay_full, sizeof overlay_full, "%s", solved);
        snprintf(stub, sizeof stub, "%s/WINDOWS", overlay_full), mkdir(stub, 0755);
        snprintf(stub, sizeof stub, "%s/WINDOWS/SYSTEM32", overlay_full), mkdir(stub, 0755);
        snprintf(stub, sizeof stub, "%s/WINDOWS/SYSTEM32/ddraw.dll", overlay_full);
        FILE *f = fopen(stub, "rb");
        if (!f) { f = fopen(stub, "wb"); if (f) fputs("MZ", f); }   /* a stub: never read, only found */
        if (!f) fprintf(stderr, "[host] cannot write the ddraw.dll stub: %s\n", strerror(errno));
        if (f) fclose(f);
        hle_set_overlay(game_full, overlay_full);
        fprintf(stderr, "[host] overlay %s on %s\n", overlay_full, game_full);
    } else fprintf(stderr, "[host] no overlay: MGL's ddraw.dll probe will fail\n");
    if (!hle_host_path("C:\\" GTA_EXE_NAME, exe_host, sizeof exe_host)) {
        fprintf(stderr, "no %s in %s\n", GTA_EXE_NAME, game_full);
        return 1;
    }
    uint32_t stamp = exe_stamp(exe_host);
    if (stamp != GTA_EXE_STAMP) {
        fprintf(stderr, "%s is not the build this host was lifted from (PE timestamp 0x%08X, wanted 0x%08X).\n",
                exe_host, stamp, GTA_EXE_STAMP);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);           /* a recorder whose ffmpeg went away gets an error, not a signal */
    {   /* faults report on their own stack: a guest stack overflow is one */
        static uint8_t alt[1 << 16];
        stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt };
        sigaltstack(&ss, NULL);
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_fault;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGFPE, &sa, NULL);
        sigaction(SIGILL, &sa, NULL);
    }

    win32hle_register(g_gta_shims);     /* first: the game's own answers win */
    win32hle_register(gta_mss_shims);   /* then our Miles, over win32hle's mss */
    win32hle_register(gta_smack_shims); /* and our Smacker (the video is skipped) */
    win32hle_register(gta_net_shims);    /* and our DirectPlay (the network game) */
    recomp_host_init();
    registry_seed();
    printf("Grand Theft Auto recomp host (native macOS)\n  lifted functions in dispatch: %u\n", recomp_dispatch_count);

    pe_image img;
    if (recomp_pe_map(exe_host, &img) != 0 || img.base != GTA_IMAGE_BASE) {
        fprintf(stderr, "cannot map %s at 0x%08X\n", exe_host, GTA_IMAGE_BASE);
        return 1;
    }
    hle_module_add("C:\\" GTA_EXE_NAME, img.base, img.resource_rva, img.resource_size, 1);
    int unresolved = recomp_pe_bind(&img, hle_resolve_or_stub);
    printf("  mapped %s: 0x%08X-0x%08X, %d imports not implemented yet\n",
           exe_host, img.base, img.base + img.span, unresolved);
    hle_set_command_line("\"C:\\" GTA_EXE_NAME "\"");

    /* The remaster's hooks (gta_hooks.c): the widescreen mode records in the
     * image we just mapped, and the row table in guest memory. */
    hires_init();

    /* The entry point, read from the header of the image we just mapped:
     * the CRT startup, which reads its own command line (GetCommandLineA).
     * src/engine/main.c does the same on Windows. */
    uint32_t pe = GTA_IMAGE_BASE + MEM32(GTA_IMAGE_BASE + 0x3C);
    uint32_t entry_va = GTA_IMAGE_BASE + MEM32(pe + 0x28);
    if (!run) {
        printf("\n(dry run: image mapped and bound; --run enters 0x%08X)\n", entry_va);
        return 0;
    }

    /* Run from the directory holding the executable: the game finds its data
     * as ..\gtadata\, which is C:\GTADATA the way the drive is mapped. */
    char *slash = strrchr(exe_host, '/');
    if (slash) *slash = 0;
    if (chdir(exe_host) != 0) { fprintf(stderr, "cannot enter %s\n", exe_host); return 1; }
    if (slash) *slash = '/';

    if (scale && !hle_screen_scale(scale))
        fprintf(stderr, "[host] no scaling \"%s\": sharp, smooth, crt, nearest or integer\n", scale);
    gta_menu_start();                     /* the ini's settings, and F10 */
    {   /* the picture: the command line wins over the ini, as F10 then shows it */
        extern void gta_menu_gta2_set_picture(int), gta_menu_gta2_set_aa(int), gta_menu_gta2_set_scaler(int);
        if (preset >= 0) gta_menu_gta2_set_picture(preset);
        if (aa >= 0) gta_menu_gta2_set_aa(aa);
        if (scaler >= 0) gta_menu_gta2_set_scaler(scaler);
        extern void gta_menu_set_fps(int), gta_menu_set_gpu_city(int);
        if (fps > 0) gta_menu_set_fps(fps == 30 ? 30 : fps);
        if (gpu_city || getenv("GTA1_GPU")) gta_menu_set_gpu_city(1);
        extern void gta_menu_set_filter(int);
        if (filter >= 0) gta_menu_set_filter(filter);
        extern void gta_menu_set_bloom(float);
        if (bloom >= 0) gta_menu_set_bloom(bloom);
        extern void gta_menu_set_hud(int);
        if (hud >= 0) gta_menu_set_hud(hud);
        extern void gta_menu_set_hud_smooth(int);
        if (hudf >= 0) gta_menu_set_hud_smooth(hudf);
        extern void gta_menu_set_hud_text(int);
        if (hudt >= 0) gta_menu_set_hud_text(hudt);
        extern void gta_menu_set_gamma(float);
        if (gamma > 0) gta_menu_set_gamma(gamma);
        extern int gta1_hd_start(const char *, const char *);
        if ((hd_dir || dump_dir) && !gpu_city && !getenv("GTA1_GPU"))
            fprintf(stderr, "[hd] HD tiles and dumps take the GPU renderer (--gpu-city, or F10's City renderer)\n");
        gta1_hd_start(hd_dir, dump_dir);
    }
    if (g_fullscreen > 0) g_rm.fullscreen = 1;   /* the command line wins over the ini */
    if (hle_screen_open("Grand Theft Auto", g_rm.fullscreen, g_headless) != 0) return 1;
    hle_set_pump_hook(frame_pump);
    if (!hle_screen_frame_hook) hle_screen_frame_hook = count_shown;
    /* Picture effects on the GPU (gta1_present.m): taken only while one is on. */
    picture_from_menu();                  /* the choices first: the presenter starts with them */
    gta1_fps_start();                     /* 60/120: frames between the city's steps (gta1_fps.c) */
    if (!g_headless && gta1_present_start() == 0) {
        if (lut) gta1_present_lut(lut, lut_strength);
        atexit(gta1_present_report);
        { extern void gta1_hd_report(void); atexit(gta1_hd_report); atexit(gta1_text_report); }
    }
    gta_pad_start();                      /* a controller maps to the game's keys */
    if (g_pacing_even) {
        s_show_frame = hle_dd_primary_hook;      /* screen.c's: the picture (NULL headless) */
        if (s_show_frame) {
            hle_dd_primary_hook = pacing_hook;
            fprintf(stderr, "[host] pacing even: holding each frame ~48 ms (--pacing all turns it off)\n");
        }
    }

    if (g_watchdog_s) {
        pthread_t t;
        pthread_create(&t, NULL, watchdog, NULL);
        pthread_detach(t);
    }
    gta_keys_start(0);                    /* GTA_KEYS: a bring-up run's key script */
    {   /* GTA1_TICK_KEYS / _LOG / _SHOTS: replay by city frame (gta1_replay.c) */
        extern int gta1_replay_start(void);
        extern void gta1_replay_frame(void);
        extern void (*gta_frame_hook)(void);
        if (gta1_replay_start() == 0) gta_frame_hook = gta1_replay_frame;
    }
    printf("  entering 0x%08X\n\n", entry_va);
    fflush(stdout);
    uint32_t rc = hle_call_guest(entry_va, 0, NULL);
    printf("\nentry returned eax=%08X\n", rc);
    hle_exit((int)rc);
    return 0;
}
