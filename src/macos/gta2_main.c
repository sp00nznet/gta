/*
 * Grand Theft Auto 2 (1999) static recompilation -- the native macOS host.
 *
 * The same shape as src/macos/main.c (GTA1's): the lifted C on pcrecomp's
 * runtime/win32hle, a 64-bit arm64 program, the guest's 4 GB one block of the
 * host's memory. win32hle answers Kernel32/User32/Gdi32/Advapi32 and
 * DirectInput. Miles uses gta_mss.c and the shared SDL mixer, including its
 * software positional provider; Bink uses win32hle's FFmpeg player.
 * DirectPlay goes through gta_net.c. dmavideo.dll and d3ddll.dll are lifted
 * beside the EXE; Direct3D uses Metal or the reference software rasterizer.
 * gta2_gamma_hle.c implements the primary surface's display gamma.
 *
 * The lift is a separate one (src/recomp/gen_gta2), made without GTA1's
 * patch_gen: those patches are by GTA1 address and would land in GTA2's
 * code as corruption. No remaster hooks here: the game as it shipped.
 */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <limits.h>
#include <math.h>
#include <SDL2/SDL.h>

#include "win32hle.h"
#include "gta_mixer.h"
#include "gta_keys.h"
#include "gta2_gamma.h"
#include "gta2_diagnostics.h"
#include "gta2_metal_present.h"
#include "gta2_hle_extensions.h"
#include "gta2_controls3d_host.h"
#include "../remaster/remaster.h"   /* g_rm: the menu's settings */
#include "pe_loader.h"
#include "host.h"

/* the Miles answers and the DirectPlay star (shared with GTA1's host) */
extern const win32hle_shim gta_mss_shims[];
extern const win32hle_shim gta_net_shims[];
/* version.dll on the exe's own RT_VERSION resource (gta2_version_hle.c) */
extern const win32hle_shim gta2_version_shims[];

#define GTA2_IMAGE_BASE 0x00400000u
#define GTA2_EXE_NAME   "gta2.exe"

static int g_headless, g_fullscreen = -1;   /* -1: as the settings say */
static int g_res_w, g_res_h;                 /* --res */
static int g_gamma_setting;                 /* --gamma, Manager units (10 = 1.0) */
static int g_capture_presented;
static int g_scripted_input_only;
void gta_menu_start_gta2(void);
int  hle_d3d_metal_enable(void);   /* win32hle's d3d_metal.m */
void gta_pad_profile_gta2(void);
void gta_pad_start(void);
void gta_pad_pump(void);
static int g_autotap;                        /* --autotap S: press Enter after S seconds (bring-up: the input past the intro) */
static unsigned g_watchdog_s;
extern int win32hle_trace;

/* ---- GTA2's own answers ----------------------------------------------- */

/* Message boxes print; headless, a question is answered No. */
static int g_msg_no;
static void gta2_MessageBoxA(void) {
    uint32_t type = A32(3), buttons = type & 0xF;
    uint32_t answer = g_msg_no && (buttons == 4 || buttons == 3) ? 7u
                    : (buttons == 4 || buttons == 3) ? 6u : 1u;
    fprintf(stderr, "[messagebox] %s: %s -> %u\n",
            ASTR(2) ? ASTR(2) : "", ASTR(1) ? ASTR(1) : "", answer);
    RET(answer, 4);
}

/* DPLAYX ordinal 5, which GTA2 imports (with 1, DirectPlayCreate): the
 * service-provider enumeration, answered as gta_net.c answers ordinal 2 --
 * one provider, or the game's network path never lights up. */
extern void x_DirectPlayEnumerateA(void);
static void gta2_dp_enumerate5(void) { x_DirectPlayEnumerateA(); }

/* DirectInput8Create(hinst, version, iid, &out, outer): win32hle has DirectInput
 * 3 and 5. GTA2 links only this one export; DIERR_NOTINITIALIZED sends it to
 * its own Win32 input path (the menus are window messages, as GTA1's are).
 * Five arguments: getting the count wrong desynchronises the guest's stack
 * a long way from here. */
static void gta2_DirectInput8Create(void) {
    fprintf(stderr, "[host] DirectInput8Create: not implemented; the game's Win32 input will carry\n");
    if (A32(3)) MEM32(A32(3)) = 0;
    RET(0x80070057u /* DIERR_... E_INVALIDARG */, 5);
}

/* DirectMusic, for the version check: after DirectDraw7 answers its
 * QueryInterface, GTA2 CoCreates CLSID_DirectMusic, and that is the last
 * gate before "Incorrect version of DirectX" aborts the boot. The game's
 * sound is Miles (its 52 mss32 imports); DirectMusic is asked for its
 * existence, so a COM object that answers IUnknown is what the check needs
 * -- if it calls further, the trace will say which. */
static const uint8_t CLSID_DirectMusic[16] = {   /* {636B9F10-0C7D-11D1-95B2-0020AFDC7421} */
    0x10, 0x9F, 0x6B, 0x63, 0x7D, 0x0C, 0xD1, 0x11, 0x95, 0xB2, 0x00, 0x20, 0xAF, 0xDC, 0x74, 0x21 };
static void dm_QueryInterface(void) {                  /* (this, iid, &out): we are whatever was asked */
    if (A32(2)) MEM32(A32(2)) = A32(0);
    MEM32(A32(0) + 4)++;
    RET(0, 3);
}
static void dm_AddRef(void)  { MEM32(A32(0) + 4)++; RET(1, 1); }
static void dm_Release(void) { uint32_t n = MEM32(A32(0) + 4) ? --MEM32(A32(0) + 4) : 0; RET(n, 1); }
static const win32hle_shim g_dmusic_vt[] = {
    { "IDirectMusic::QueryInterface", dm_QueryInterface },
    { "IDirectMusic::AddRef",         dm_AddRef },
    { "IDirectMusic::Release",        dm_Release },
    { 0, 0 }
};
static uint32_t dmusic_create(const uint8_t *iid, uint32_t *out) {
    static uint32_t vt;
    (void)iid;
    if (!vt) vt = hle_com_vtable(g_dmusic_vt);
    *out = hle_com_new(vt, 8);
    fprintf(stderr, "[host] DirectMusic created for the version check\n");
    return 0;                                        /* S_OK */
}

/* ---- the lifted engine DLL: dmavideo.dll, GTA2's video layer ----------
 * Civilization III's Linux host is the pattern (src/linux/main.c): the DLL
 * is lifted with the game (its Vid_* exports in the merged dispatch), the
 * host maps it at its own base, binds its imports, runs its DllMain, and
 * GetProcAddress answers from the export directory of the mapped image --
 * a lifted-code address, which recomp_lookup finds. */
static struct { const char *name; uint32_t base; char host[PATH_MAX]; int loaded; } g_lifted_dlls[] = {
    { "dmavideo.dll", 0x01000000u, "", 0 },
    { "d3ddll.dll",   0x00E00000u, "", 0 },   /* the Direct3D renderer, on the same lift-and-answer path */
};
#define NLIFTEDDLL ((int)(sizeof g_lifted_dlls / sizeof *g_lifted_dlls))

/* Renderers the host denies, as a machine without them would: GTA2's
 * renderer interface (its gbh_* family) lives in d3ddll.dll, which is also
 * the software rasteriser (its own table/shade banks over DirectDraw) --
 * there is no renderer without it, so nothing is denied today. 3dfx and
 * Glide stay off: a Voodoo card this host does not have. */
static const char *const k_renderer_deny[] = { "3dfx.dll", "DMAGlide.dll", 0 };

static int lifted_dll_of(const char *name) {
    if (!name) return -1;
    const char *b = strrchr(name, '\\');
    b = b ? b + 1 : name;
    for (int i = 0; i < NLIFTEDDLL; i++) if (!strcasecmp(b, g_lifted_dlls[i].name)) return i;
    return -1;
}
static int renderer_denied(const char *name) {
    if (!name) return 0;
    const char *b = strrchr(name, '\\');
    b = b ? b + 1 : name;
    for (int i = 0; k_renderer_deny[i]; i++) if (!strcasecmp(b, k_renderer_deny[i])) return 1;
    return 0;
}
static int lifted_dll_index(uint32_t h) {
    for (int i = 0; i < NLIFTEDDLL; i++) if (g_lifted_dlls[i].loaded && g_lifted_dlls[i].base == h) return i;
    return -1;
}

extern const win32hle_shim win32hle_module[];

static recomp_func_t hle_fn(const win32hle_shim *t, const char *name) {
    for (; t->name; t++) if (!strcmp(t->name, name)) return t->fn;
    return NULL;
}
static recomp_func_t g_win32hle_LoadLibraryA, g_win32hle_GetProcAddress;

static void gta2_LoadLibraryA(void) {
    const char *name = ASTR(0);
    int i = name ? lifted_dll_of(name) : -1;
    if (i >= 0 && renderer_denied(name)) {
        fprintf(stderr, "[host] %s: not on this machine (the software renderer carries)\n", name);
        RET(0, 1);
    }
    if (i < 0) { g_win32hle_LoadLibraryA(); return; }
    if (!g_lifted_dlls[i].loaded) {
        pe_image img;
        char guest[64];
        uint32_t args[3];
        if (recomp_pe_map(g_lifted_dlls[i].host, &img) != 0 || img.base != g_lifted_dlls[i].base) {
            fprintf(stderr, "[host] cannot map %s at 0x%08X\n", g_lifted_dlls[i].host, g_lifted_dlls[i].base);
            RET(0, 1);
        }
        snprintf(guest, sizeof guest, "C:\\%s", g_lifted_dlls[i].name);
        hle_module_add(guest, img.base, img.resource_rva, img.resource_size, 0);
        int unresolved = recomp_pe_bind(&img, hle_resolve_or_stub);
        g_lifted_dlls[i].loaded = 1;
        args[0] = img.base; args[1] = 1; args[2] = 0;          /* DLL_PROCESS_ATTACH */
        uint32_t ok = hle_call_guest(img.entry, 3, args);
        fprintf(stderr, "[load] %s at 0x%08X, %d imports not implemented, DllMain -> %u\n",
                g_lifted_dlls[i].name, img.base, unresolved, ok);
    }
    RET(g_lifted_dlls[i].base, 1);
}

/* A lifted DLL's export, by name or ordinal, from the export directory of
 * the image in guest memory. The name pointers -- the one the game handed
 * GetProcAddress and the ones in the DLL's table -- are guest VAs: hle_ptr
 * carries each before strcmp touches it, or the raw deref faults inside the
 * DLL's own data. */
static uint32_t export_of(uint32_t base, uint32_t which) {
    uint32_t rva = MEM32(base + MEM32(base + 0x3C) + 0x78);
    uint32_t ed, nfun, nnames, funcs, names, ords, idx;
    if (!rva) return 0;
    ed = base + rva, nfun = MEM32(ed + 20), nnames = MEM32(ed + 24);
    funcs = base + MEM32(ed + 28), names = base + MEM32(ed + 32), ords = base + MEM32(ed + 36);
    idx = which - MEM32(ed + 16);
    if (which >= 0x10000u) {
        const char *want = (const char *)hle_ptr(which);
        idx = ~0u;
        for (uint32_t k = 0; k < nnames; k++)
            if (!strcmp((const char *)hle_ptr(base + MEM32(names + 4 * k)), want)) { idx = MEM16(ords + 2 * k); break; }
    }
    return idx < nfun ? base + MEM32(funcs + 4 * idx) : 0;
}

static void gta2_GetProcAddress(void) {
    if (lifted_dll_index(A32(0)) < 0) { g_win32hle_GetProcAddress(); return; }
    uint32_t va = export_of(A32(0), A32(1));
    if (getenv("GTA_TRACE"))
        fprintf(stderr, "[load] GetProcAddress(%s, %s) -> 0x%08X\n", g_lifted_dlls[lifted_dll_index(A32(0))].name,
                A32(1) >= 0x10000u ? (const char *)(uintptr_t)hle_ptr(A32(1)) : "(by ordinal)", va);
    if (!va) hle_set_last_error(127);                   /* ERROR_PROC_NOT_FOUND */
    RET(va, 2);
}

/* As on Windows: a static destructor may still read something the DLL made,
 * so nothing is unloaded. */
static void gta2_FreeLibrary(void) { RET(1, 1); }

/* GetKeyboardLayoutNameA(char name[9]): the game reads the active layout for
 * its input configuration. The US layout's name, as any Windows a game was
 * configured on had. */
static void gta2_GetKeyboardLayoutNameA(void) {
    snprintf(ASTR(0), 9, "00000409");
    RET(1, 1);
}

/* BinkGetSummary(bink, buf): a short text about the movie, into the game's
 * buffer. BinkOpenMiles(hMSS): route the movie's sound through Miles --
 * bink.c already plays it through DirectSound, so a no-op that says yes.
 * (BinkBufferSetDDPrimary and BinkBufferCheckWinPos are win32hle's bink.c's
 * now: its blit path lands on the DirectDraw primary.) */
static void gta2_BinkGetSummary(void) {
    uint32_t buf = A32(1);
    snprintf(buf ? ASTR(1) : "", buf ? 128 : 0, "RAD Game Tools Bink and Smacker, win32hle");
    RET(buf, 2);
}
static void gta2_BinkOpenMiles(void) { RET(1, 1); }

/* GTA2's own registry, two settings in Screen: videoname is the video layer
 * (dmavideo.dll, its default) and rendername the renderer (d3ddll.dll, its
 * default -- the gbh_* interface and the software rasteriser). The defaults
 * are what this host runs: seeded only so the keys exist. */
static void gta2_registry_seed(void) {
    hle_reg_set_string(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "videoname", "dmavideo.dll");
    hle_reg_set_string(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "rendername", "d3ddll.dll");
    hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "videodevice", 0);
    /* The resolution: GTA2 reads its fullscreen mode here as it starts (the
     * GTA2 Manager's choice), and dmavideo and d3ddll take any size the
     * display lists -- widescreen and 4K included, the HUD to its corners.
     * --res, else the menu's (gta2-macos.ini), else 1920x1080. */
    hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "full_width", (uint32_t)g_rm.res_w);
    hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "full_height", (uint32_t)g_rm.res_h);
    if (g_gamma_setting)
        hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "gamma", (uint32_t)g_gamma_setting);
    /* "3D Sound", the GTA2 Manager's box: the world's sounds through Miles'
     * DirectSound3D provider (gta_mss.c's, in software) -- positioned,
     * fading with distance -- rather than the thinner stereo fallback. */
    hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Sound", "do_3d_sound", 1);
    /* "Lighting", the GTA2 Manager's box: Screen\lighting, which sub_004CB1D0 reads into [0x595011] (missing: 1, the
     * game's default, and what runs unless asked). GTA2_GAME_LIGHTING=0 or 1 sets it, for a check of the game's own
     * lighting off and on (the sky trace, GTA2_3D_CHECK=sky). */
    const char *gl = getenv("GTA2_GAME_LIGHTING");
    if (gl && (!strcmp(gl, "0") || !strcmp(gl, "1")))
        hle_reg_set_dword(0x80000002u, "SOFTWARE\\DMA Design Ltd\\GTA2\\Screen", "lighting", (uint32_t)(gl[0] - '0'));
}

static const win32hle_shim g_gta2_shims[] = {
    { "MessageBoxA",              gta2_MessageBoxA },
    { "dplayx.dll#5",             gta2_dp_enumerate5 },
    { "LoadLibraryA",             gta2_LoadLibraryA },
    { "GetProcAddress",          gta2_GetProcAddress },
    { "FreeLibrary",              gta2_FreeLibrary },
    { "GetKeyboardLayoutNameA",  gta2_GetKeyboardLayoutNameA },
    { "_BinkGetSummary@8",        gta2_BinkGetSummary },
    { "_BinkOpenMiles@4",          gta2_BinkOpenMiles },
    { 0, 0 }
};

/* ---- the bring-up tracer (pcrecomp's RECOMP_TRACE contract) ------------
 * The lifted C's RECOMP_ENTER calls recomp_trace_enter and keeps the last
 * entries in g_enter_trace; a fault report prints them, so the run names
 * its own path into the crash. --calltrace FILE writes every entry too. */
uint32_t g_enter_trace[1024];
uint32_t g_enter_idx;
static FILE *s_calltrace;
static void calltrace_open(const char *path) {
    s_calltrace = fopen(path, "w");
    if (s_calltrace) setvbuf(s_calltrace, NULL, _IOFBF, 64u << 10);
    else fprintf(stderr, "[trace] cannot write %s\n", path);
}
void recomp_trace_enter(uint32_t va) {
    g_enter_trace[g_enter_idx++ & (1024 - 1)] = va;
    if (s_calltrace) { fprintf(s_calltrace, "%u %08X\n", (unsigned)(uintptr_t)pthread_self() & 0xffffu, va); }
}

/* gbh's screen table (d3ddll's MakeScreenTable: a row pointer per screen
 * line) lives here, relocated by tools/patch_gen_gta2.py: its own room in
 * d3ddll ends at 1710 lines, where the lights table begins. A line each up to
 * GTA2_MAX_RES; --res and the menu's size are held to that. */
#define GTA2_MAX_RES 8192
uint32_t g_gta2_screen_table;
extern int g_gta2_ws;                    /* gta2_widescreen.c */
extern int g_gta2_3d_want;               /* gta_menu.c: the 3D view wanted (gta2_view3d.m) */
void gta2_view3d_toggle(void);           /* ...F9 */
void gta2_view3d_shutdown(void);
void gta2_view3d_forget(struct surf *s);
void gta2_view3d_cars_start(void), gta2_view3d_cars_exit(void);   /* gta2_view3d_cars.m */
void gta2_view3d_fx_exit(void);                                  /* gta2_view3d_fx.m */
void gta2_view3d_peds_start(void), gta2_view3d_peds_exit(void);   /* gta2_view3d_peds.m */
void gta_menu_gta2_toggle_peds3d(void);                          /* gta_menu.c: F10's "3D people" */
void gta2_view3d_props_start(void), gta2_view3d_props_stop(void); /* gta2_view3d_props.m */
void gta_menu_gta2_toggle_props3d(void);                         /* gta_menu.c: F10's "3D objects" */
void gta2_view3d_marks_start(void), gta2_view3d_marks_exit(void); /* gta2_view3d_marks.m */
void gta_menu_gta2_toggle_marks3d(void);                         /* gta_menu.c: F10's "3D markers" */
void gta_menu_gta2_toggle_radar(void);                           /* gta_menu.c: F10's "Radar" */
void gta_menu_gta2_toggle_water3d(void);                         /* gta_menu.c: F10's "3D water" */
void gta2_view3d_sky_start(void), gta2_view3d_sky_exit(void);     /* gta2_view3d_sky.m */
void gta2_view3d_night_exit(void);                               /* gta2_view3d_night.m */
void gta2_view3d_rain_exit(void);                                /* gta2_view3d_rain.m */
void gta_menu_gta2_toggle_sky3d(void);                           /* gta_menu.c: F10's "3D sky" */
void gta_menu_gta2_set_controls3d(int on), gta_menu_gta2_toggle_controls3d(void);   /* ...F10's "3D controls" */
static int g_controls3d_arg = -1;        /* --controls3d gta3|gta2; else GTA2_CONTROLS3D, else F10's "3D controls" */
void gta_menu_gta2_toggle_cars3d(void);                          /* gta_menu.c */
void gta_menu_gta2_toggle_fx3d(void);                            /* ...F10's "3D effects" */
static int cli_3d;
extern int g_gta2_fps;                   /* gta2_fps.c */
static int g_preset_arg = -1;            /* --preset; else GTA2_PRESET, else F10's Picture */
static int g_aa_arg = -1;                /* --aa; else F10's Anti-aliasing */
static const char *g_lut_arg;            /* --lut FILE.cube[:strength] or GTA2_LUT */
static const char *g_bloom_arg;          /* --bloom STRENGTH[:THRESHOLD] or GTA2_BLOOM */
static int g_scaler_arg = -1;            /* --scaler off|lanczos|metalfx or GTA2_SCALER; else F10's Resampling */
extern int gta_menu_gta2_scaler(void);
extern void gta_menu_gta2_set_scaler(int mode);
static double g_ui_arg = 0;              /* --ui-scale 0.5..1.5 or GTA2_UI_SCALE */
extern void gta2_ui_scale_set(double u);
static double g_view_arg = 0;            /* --view 1.0..1.5 or GTA2_VIEW; else F10's View */
extern void gta2_view_set(double v);
extern int gta_menu_gta2_view(void);
extern void gta_menu_gta2_set_view(int pct);
static const char *g_ao_arg;             /* --ao STRENGTH[:RADIUS] or GTA2_AO; else the picture preset's */
static int g_aniso_arg = -1;             /* --aniso 0|2..16 or GTA2_ANISO (off unless asked) */
static int g_shadows_arg = -1;           /* --shadows soft|original or GTA2_SHADOWS; else the picture preset's */
static int g_lighting_arg = -1;          /* --lighting vertex|pixel or GTA2_LIGHTING; else the picture preset's */
extern int gta_menu_gta2_aa(void);
extern void gta_menu_gta2_set_aa(int on);
extern int gta_menu_gta2_picture(void);
extern void gta_menu_gta2_set_picture(int p);
int gta2_hd_start(const char *dir);
void gta2_hd_report(void);
void gta2_lighting_report(void);
int gta2_hd_texture(struct surf *s, int *w, int *h, const uint32_t **argb, const uint8_t **keyed);
void gta2_hd_forget(struct surf *s);
/* A texture going away (hle_metal_free_hook): the HD pack's tie, if a pack is
 * on, and the 3D view's kept sprite parts (gta2_view3d_forget tests a flag
 * when it has none). */
static const char *g_hd_pack;            /* --hd-pack: a compiled HD pack (gta2_hd.c) */
static void surf_freed(struct surf *s) {
    if (g_hd_pack) gta2_hd_forget(s);
    gta2_view3d_forget(s);
}
int gta2_widescreen_start(void);
void gta2_tile_report(void);
void gta2_ws_selftest_report(void);
int gta2_replay_start(void);
int gta2_replay_shot_due(uint32_t *tick);
void gta2_replay_write_shot(uint32_t tick, const uint8_t *px, int w, int h, int pitch, int bpp);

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
    fprintf(stderr, "last functions entered (oldest of 24 first):\n");
    for (int i = 24; i >= 1; i--) {
        if ((int)g_enter_idx < i) break;
        fprintf(stderr, "  0x%08X\n", g_enter_trace[(g_enter_idx - i) & (1024 - 1)]);
    }
    fprintf(stderr, "guest stack at %08X:", g_esp);
    for (int k = 0; k < 64; k++) fprintf(stderr, "%s%08X", k % 8 ? " " : "\n  ", MEM32(g_esp + 4 * k));
    fprintf(stderr, "\n  below esp (the callee frames):\n");
    for (int k = 0; k < 24; k++) fprintf(stderr, "%s%08X", k % 8 ? " " : "\n  ", MEM32(g_esp - 0x10 - 4 * k));
    fprintf(stderr, "\n");
}

static void on_fault(int sig, siginfo_t *si, void *uc) {
    static volatile int once;
    (void)uc;
    /* A locked surface's guarded pixels (d3d_metal.m's lazy locks): brought
     * down from the GPU, and the access goes ahead. */
    if ((sig == SIGBUS || sig == SIGSEGV) && hle_metal_fault(si->si_addr)) return;
    if (__sync_lock_test_and_set(&once, 1)) _exit(3);
    char why[96];
    snprintf(why, sizeof why, "fault: signal %d, address %p", sig, si->si_addr);
    report(why);
    if (s_calltrace) fflush(s_calltrace);    /* the calltrace keeps the run's last steps */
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

/* ---- the pump ---------------------------------------------------------- */

static long g_shown;
static uint32_t checksum(const uint8_t *px, int w, int h, int pitch, int bpp) {
    uint32_t sum = 0;
    for (int y = 0; y < h; y += 4)
        for (int x = 0; x < w * bpp / 8; x += 16) sum = sum * 31 + px[(size_t)y * pitch + x];
    return sum;
}

/* Optional validation capture at the presentation boundary, after gamma.
 * The normal GTA_SHOTS path remains the unmodified guest framebuffer. */
static void capture_presented(const uint8_t *px, int w, int h, int pitch, int bpp) {
    static uint32_t next;
    static long frame;
    uint32_t tick;
    if (bpp != 8 && gta2_replay_shot_due(&tick)) gta2_replay_write_shot(tick, px, w, h, pitch, bpp);   /* GTA2_TICK_SHOTS */
    uint32_t now = hle_ticks_ms();
    if ((int32_t)(now - next) < 0) return;
    next = now + 3333;
    const uint32_t *pal = NULL;
    if (bpp == 8) {
        const uint8_t *raw;
        int rw, rh, rp, rb;
        hle_dd_frame(&raw, &rw, &rh, &rp, &rb, &pal, NULL);
    }
    gta_shoot(px, w, h, pitch, bpp, pal, frame++);
}

#define QUIT_GRACE_S 3
/* ExitProcess (hle_exit), before the process goes, from whichever thread
 * calls it (the game's, quit_grace's or the watchdog's): the 3D view's hook
 * is taken away; its GPU objects stay until _exit, which follows at once. */
static void gta2_on_exit(int code) {
    (void)code;
    gta2_view3d_shutdown();
    gta2_view3d_peds_exit();                 /* the people's GPU objects and cache, likewise */
    gta2_view3d_props_stop();                /* the street props' GPU objects and cache, likewise */
    gta2_view3d_marks_exit();                /* the GTA III markers' GPU objects and cache, likewise */
    gta2_view3d_rain_exit();                 /* the rain's GPU objects, before the sky whose textures it uses */
    gta2_view3d_night_exit();                /* the night's lamps, before the sky whose textures they use */
    gta2_view3d_sky_exit();                  /* the GTA III sky's GPU objects and cache, likewise */
    gta2_view3d_fx_exit();                   /* the effects' GPU objects, likewise (before the cars': they use its textures) */
    gta2_view3d_cars_exit();                 /* freed if this is the drawing thread, else left to _exit too */
}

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

static uint16_t diagnostic_host_keys(void) {
    static const unsigned keys[12] = {0x26,0x28,0x25,0x27,0xA2,0x0D,0x20,0x5A,0x58,0x09,0xA4,0xA1};
    uint16_t mask = 0;
    for (int i = 0; i < 12; i++) if (hle_input_vk(keys[i]) & 0x80) mask |= 1u << i;
    return mask;
}

/* Audit mode only: scripted keys enter through the HLE API, while SDL input
 * from a physical keyboard/mouse must not mix with a reproducibility run.
 * Window close/focus/resize events still work. Normal play never installs it. */
static int scripted_input_filter(void *unused, SDL_Event *event) {
    (void)unused;
    switch (event->type) {
    case SDL_KEYDOWN: case SDL_KEYUP: case SDL_TEXTINPUT: case SDL_TEXTEDITING:
    case SDL_MOUSEMOTION: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: case SDL_MOUSEWHEEL:
        return 0;
    default: return 1;
    }
}

/* Window tests (a key script's host-fullscreen, host-windowed,
 * host-size=WxH): the script's thread asks, the video thread does it in the
 * pump, and the window's state is logged a moment later (macOS animates
 * full screen into its own Space). Logged at start too, once it exists. */
static volatile int g_win_req, g_win_req_w, g_win_req_h;
static atomic_int g_3d_req;              /* host-3d presses waiting for the pump */
static atomic_int g_cars3d_req;          /* ...and host-cars3d's */
static atomic_int g_fx3d_req;            /* ...and host-fx3d's */
static atomic_int g_peds3d_req;          /* ...and host-peds3d's */
static atomic_int g_props3d_req;         /* ...and host-props3d's */
static atomic_int g_marks3d_req;         /* ...and host-marks3d's */
static atomic_int g_radar_req;           /* ...and host-radar's */
static atomic_int g_water3d_req;         /* ...and host-water3d's */
static atomic_int g_sky3d_req;           /* ...and host-sky3d's */
static uint32_t g_win_report_at;
static const char *g_win_why = "start";

/* The scripted hand (host-mouse=DX,DY, host-mouseabs=X,Y, host-click=l|m|r,
 * host-wheel=N, host-keydown=NAME, host-keyup=NAME): what a physical mouse or
 * key gives after SDL. host-controls3d (F10's "3D controls" flipped) and
 * host-camyaw=DEG (gta2_controls3d_host.c) take the same queue (C2), so they
 * run on the game's thread in the order the script gave them. The script's
 * thread (GTA_KEYS's, or the tick's) queues the item; the pump gives it on
 * the game's thread, as screen.c gives SDL's. A key NAME is an SDL scancode name (Up, W, Home, CapsLock, F10), or one of
 * gta_keys' names below; it goes to the host's key hook first, as a physical
 * key does, and to the game (gta_keys_lookup's vk and scan) unless the hook
 * takes it. A key neither knows is not guessed. */
#define WM_MOUSEMOVE   0x0200u
#define WM_LBUTTONDOWN 0x0201u
#define WM_LBUTTONUP   0x0202u
#define WM_RBUTTONDOWN 0x0204u
#define WM_RBUTTONUP   0x0205u
#define WM_MBUTTONDOWN 0x0207u
#define WM_MBUTTONUP   0x0208u
enum { HAND_MOUSE, HAND_MOUSEABS, HAND_CLICK, HAND_WHEEL, HAND_KEY, HAND_CONTROLS3D, HAND_CAMYAW };
typedef struct { int kind, a, b, sc, vk, scan; char cmd[48]; } hand_t;   /* a, b: dx, dy / x, y / button 0-2 / notches / down */
static hand_t g_hand[32];
static int g_nhand;
static pthread_mutex_t g_hand_lock = PTHREAD_MUTEX_INITIALIZER;
static const struct { const char *keys, *sdl; } k_hand_alias[] = {   /* gta_keys' name, SDL's */
    { "enter", "Return" }, { "esc", "Escape" }, { "lctrl", "Left Ctrl" }, { "lalt", "Left Alt" },
    { "rshift", "Right Shift" }, { "ctrl", "Left Ctrl" }, { "shift", "Left Shift" }, { "space", "Space" },
    { "tab", "Tab" }, { "backspace", "Backspace" }, { "delete", "Delete" },
};
static int hand_parse(const char *cmd, hand_t *it) {
    int n = 0;
    char c;
    memset(it, 0, sizeof *it);
    if (strlen(cmd) >= sizeof it->cmd) return 0;
    snprintf(it->cmd, sizeof it->cmd, "%s", cmd);
    if (sscanf(cmd, "mouse=%d,%d%n", &it->a, &it->b, &n) == 2 && !cmd[n]) it->kind = HAND_MOUSE;
    else if (sscanf(cmd, "mouseabs=%d,%d%n", &it->a, &it->b, &n) == 2 && !cmd[n]) it->kind = HAND_MOUSEABS;
    else if (sscanf(cmd, "click=%c%n", &c, &n) == 1 && !cmd[n] && strchr("lmr", tolower((unsigned char)c)))
        it->kind = HAND_CLICK, it->a = (int)(strchr("lmr", tolower((unsigned char)c)) - "lmr");
    else if (sscanf(cmd, "wheel=%d%n", &it->a, &n) == 1 && !cmd[n] && it->a >= -100 && it->a <= 100) it->kind = HAND_WHEEL;
    else if (!strcasecmp(cmd, "controls3d")) it->kind = HAND_CONTROLS3D;
    else if (!strncasecmp(cmd, "camyaw=", 7)) {      /* degrees: 0 north, clockwise */
        double deg;
        if (!gta2_controls3d_camyaw_of(cmd, &deg)) return 0;
        it->kind = HAND_CAMYAW;
    }
    else if (!strncasecmp(cmd, "keydown=", 8) || !strncasecmp(cmd, "keyup=", 6)) {
        it->kind = HAND_KEY, it->b = !strncasecmp(cmd, "keydown=", 8);
        const char *name = cmd + (it->b ? 8 : 6), *sdl = name, *keys = name;
        for (size_t k = 0; k < sizeof k_hand_alias / sizeof k_hand_alias[0]; k++)
            if (!strcasecmp(name, k_hand_alias[k].keys) || !strcasecmp(name, k_hand_alias[k].sdl)) {
                sdl = k_hand_alias[k].sdl, keys = k_hand_alias[k].keys;
                break;
            }
        it->sc = (int)SDL_GetScancodeFromName(sdl);
        gta_keys_lookup(keys, &it->vk, &it->scan);    /* vk stays 0 for a key the game is not given by name */
        if (it->sc == SDL_SCANCODE_UNKNOWN && !it->vk) return 0;
    } else return 0;
    return 1;
}
static void hand_queue(const char *cmd) {
    hand_t it;
    if (!hand_parse(cmd, &it)) { fprintf(stderr, "[window] no host command '%s'\n", cmd); return; }
    pthread_mutex_lock(&g_hand_lock);
    int full = g_nhand == (int)(sizeof g_hand / sizeof g_hand[0]);
    if (!full) g_hand[g_nhand++] = it;
    pthread_mutex_unlock(&g_hand_lock);
    if (full) fprintf(stderr, "[window] host queue full: '%s' dropped\n", cmd);
}
/* In the pump: a click's button goes up at the next pump, then the queue. */
static void hand_pump(void) {
    static const uint32_t down_msg[3] = { WM_LBUTTONDOWN, WM_MBUTTONDOWN, WM_RBUTTONDOWN };
    static const uint32_t up_msg[3] = { WM_LBUTTONUP, WM_MBUTTONUP, WM_RBUTTONUP };
    static unsigned clicked;                         /* buttons a click left down, by bit */
    int x, y;
    for (int b = 0; b < 3; b++)
        if (clicked & 1u << b) hle_input_position(&x, &y), hle_input_mouse(up_msg[b], x, y);
    clicked = 0;
    hand_t items[sizeof g_hand / sizeof g_hand[0]];
    pthread_mutex_lock(&g_hand_lock);
    int n = g_nhand;
    memcpy(items, g_hand, sizeof items[0] * (size_t)n);
    g_nhand = 0;
    pthread_mutex_unlock(&g_hand_lock);
    for (int i = 0; i < n; i++) {
        hand_t *it = &items[i];
        switch (it->kind) {
        case HAND_MOUSE: hle_input_motion(it->a, it->b); break;
        case HAND_MOUSEABS: hle_input_mouse(WM_MOUSEMOVE, it->a, it->b); break;
        case HAND_CLICK: hle_input_position(&x, &y), hle_input_mouse(down_msg[it->a], x, y), clicked |= 1u << it->a; break;
        case HAND_WHEEL: hle_input_wheel(120 * it->a); break;
        case HAND_KEY:
            if (it->sc != SDL_SCANCODE_UNKNOWN && hle_screen_key_hook && hle_screen_key_hook(it->sc, it->b)) break;
            if (it->vk) hle_input_key(it->b, (uint32_t)it->vk, (uint32_t)it->scan);
            else fprintf(stderr, "[window] no host command '%s'\n", it->cmd);
            break;
        case HAND_CONTROLS3D: gta_menu_gta2_toggle_controls3d(); break;   /* as F10 would; logged by gta2_controls3d_frame */
        case HAND_CAMYAW: gta2_controls3d_host(it->cmd); break;
        }
    }
}

static void host_command(const char *cmd) {
    int w, h;
    if (!strcasecmp(cmd, "fullscreen")) g_win_req = 1;
    else if (!strcasecmp(cmd, "windowed")) g_win_req = 2;
    else if (sscanf(cmd, "size=%dx%d", &w, &h) == 2 && w >= 320 && h >= 240) g_win_req_w = w, g_win_req_h = h, g_win_req = 3;
    else if (!strcasecmp(cmd, "cars3d")) atomic_fetch_add(&g_cars3d_req, 1);   /* F10's "3D cars": in the pump too, as the menu */
    else if (!strcasecmp(cmd, "fx3d")) atomic_fetch_add(&g_fx3d_req, 1);       /* F10's "3D effects", likewise */
    else if (!strcasecmp(cmd, "peds3d")) atomic_fetch_add(&g_peds3d_req, 1);   /* F10's "3D people", likewise */
    else if (!strcasecmp(cmd, "props3d")) atomic_fetch_add(&g_props3d_req, 1); /* F10's "3D objects", likewise */
    else if (!strcasecmp(cmd, "marks3d")) atomic_fetch_add(&g_marks3d_req, 1); /* F10's "3D markers", likewise */
    else if (!strcasecmp(cmd, "radar")) atomic_fetch_add(&g_radar_req, 1);     /* F10's "Radar", likewise */
    else if (!strcasecmp(cmd, "water3d")) atomic_fetch_add(&g_water3d_req, 1); /* F10's "3D water", likewise */
    else if (!strcasecmp(cmd, "sky3d")) atomic_fetch_add(&g_sky3d_req, 1);     /* F10's "3D sky", likewise */
    else if (!strcasecmp(cmd, "3d")) atomic_fetch_add(&g_3d_req, 1);   /* F9, from a key script's thread: done in the pump, as F9 itself */
    else hand_queue(cmd);                                              /* the scripted hand, or "no host command" */
}
static void window_report(const char *why) {
    SDL_Window *win = hle_screen_sdl_window();
    SDL_Renderer *ren = win ? SDL_GetRenderer(win) : NULL;
    if (!win || !ren) return;
    int ww = 0, wh = 0, pw = 0, ph = 0, d = SDL_GetWindowDisplayIndex(win);
    SDL_GetWindowSize(win, &ww, &wh);
    SDL_GetRendererOutputSize(ren, &pw, &ph);
    SDL_DisplayMode dm = { 0 };
    SDL_GetCurrentDisplayMode(d, &dm);
    uint32_t f = SDL_GetWindowFlags(win);
    SDL_Rect use = { 0 };
    SDL_GetDisplayUsableBounds(d, &use);
    fprintf(stderr, "[window] %s: %s, %dx%d points, %dx%d pixels, display %d %dx%d at %d Hz, %s presentation; "
            "usable %dx%d, top inset %d\n", why,
            (f & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP ? "fullscreen" : "windowed",
            ww, wh, pw, ph, d, dm.w, dm.h, dm.refresh_rate, gta2_present_direct() ? "direct" : "memory",
            use.w, use.h, gta2_display_top_inset());
}
static void window_pump(uint32_t now) {
    hand_pump();
    for (int n = atomic_exchange(&g_3d_req, 0); n > 0; n--) gta2_view3d_toggle();
    for (int n = atomic_exchange(&g_cars3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_cars3d();
    for (int n = atomic_exchange(&g_fx3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_fx3d();
    for (int n = atomic_exchange(&g_peds3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_peds3d();
    for (int n = atomic_exchange(&g_props3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_props3d();
    for (int n = atomic_exchange(&g_marks3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_marks3d();
    for (int n = atomic_exchange(&g_radar_req, 0); n > 0; n--) gta_menu_gta2_toggle_radar();
    for (int n = atomic_exchange(&g_water3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_water3d();
    for (int n = atomic_exchange(&g_sky3d_req, 0); n > 0; n--) gta_menu_gta2_toggle_sky3d();
    int req = g_win_req;
    if (req) {
        g_win_req = 0;
        SDL_Window *win = hle_screen_sdl_window();
        if (req == 1) hle_screen_fullscreen(1), g_win_why = "host-fullscreen";
        else if (req == 2) hle_screen_fullscreen(0), g_win_why = "host-windowed";
        else if (win) {
            if ((SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP)
                hle_screen_fullscreen(0);                /* a size is for a window */
            SDL_SetWindowSize(win, g_win_req_w, g_win_req_h);
            g_win_why = "host-size";
        }
        g_win_report_at = now + 2500;
        if (!g_win_report_at) g_win_report_at = 1;
    }
    if (g_win_report_at && (int32_t)(now - g_win_report_at) >= 0) { g_win_report_at = 0; window_report(g_win_why); }
}

static void frame_pump(void) {
    static int watching;
    if (!watching && SDL_WasInit(SDL_INIT_EVENTS)) { SDL_AddEventWatch(quit_watch, NULL); watching = 1; }
    static uint32_t next;
    const uint8_t *px;
    const uint32_t *pal;
    int w, h, pitch, bpp;
    hle_screen_pump();
    if (!g_scripted_input_only) gta_pad_pump();
    gta2_controls3d_frame();                         /* audit mode too (C4): the key hook's camera, the mouse, the pause */
    uint32_t now = hle_ticks_ms();
    static int reported;
    if (!reported && hle_screen_sdl_window()) reported = 1, g_win_report_at = now + 1000;
    window_pump(now);
    gta2_present_preset(gta_menu_gta2_picture());   /* F10's Picture, at once (no-op unless it changed) */
    gta2_present_aa(gta_menu_gta2_aa());
    gta2_present_scaler(gta_menu_gta2_scaler());
    gta2_view_set(gta_menu_gta2_view() / 100.0);      /* F10's View, at once */
    static uint32_t tiles_at;
    if ((int32_t)(now - tiles_at) >= 0) tiles_at = now + 10000, gta2_tile_report(), gta2_ws_selftest_report(), gta2_hd_report(), gta2_lighting_report(),
                                                    gta2_present_scale_report();
    gta2_diagnostics_pump(now);
    if ((int32_t)(now - next) < 0 || !hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, NULL)) return;
    next = now + 3333;
    if (gta2_present_direct())                       /* memory holds no picture to sum */
        fprintf(stderr, "[host] frame %ld on the GPU (%dx%dx%d)\n", g_shown, w, h, bpp);
    else
        fprintf(stderr, "[host] frame %ld checksum %08X (%dx%dx%d)\n",
                g_shown, checksum(px, w, h, pitch, bpp), w, h, bpp);
    if (!g_capture_presented) gta_shoot(px, w, h, pitch, bpp, pal, g_shown);
    g_shown++;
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
#define GTA2_EXE_STAMP 0x408EC2ACu   /* the freeware build lifted here */

int main(int argc, char **argv) {
    const char *game = "gta2-game/extracted";
    const char *scale = NULL;
    int run = 0;
    setvbuf(stderr, NULL, _IONBF, 0);

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--calltrace") && i + 1 < argc) { calltrace_open(argv[++i]); continue; }
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless")) { g_headless = 1; g_msg_no = 1; }
        else if (!strcmp(argv[i], "--fullscreen")) g_fullscreen = 1;
        else if (!strcmp(argv[i], "--mute")) hle_dsound_set_master(0.0f), mixer_mute(1);
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = argv[++i];
        else if (!strcmp(argv[i], "--res") && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &g_res_w, &g_res_h) != 2 || g_res_w < 640 || g_res_h < 480 ||
                g_res_w > GTA2_MAX_RES || g_res_h > GTA2_MAX_RES) {
                fprintf(stderr, "--res WxH, from 640x480 (the original) to %dx%d\n", GTA2_MAX_RES, GTA2_MAX_RES);
                return 1;
            }
        }
        else if (!strcmp(argv[i], "--3d")) g_gta2_3d_want = cli_3d = 1;   /* the third-person view (gta2_view3d.m) */
        else if (!strcmp(argv[i], "--widescreen")) g_gta2_ws = 1;   /* Hor+ (gta2_widescreen.c) */
        else if (!strcmp(argv[i], "--controls3d") && i + 1 < argc) {   /* GTA III's controls in the 3D view, or GTA2's */
            const char *v = argv[++i];
            g_controls3d_arg = !strcmp(v, "gta3") ? 1 : !strcmp(v, "gta2") ? 0 : -1;
            if (g_controls3d_arg < 0) { fprintf(stderr, "--controls3d gta3 or gta2\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--ui-scale") && i + 1 < argc) {   /* the HUD's size: 0.5 .. 1.5 of the original's */
            char *end;
            g_ui_arg = strtod(argv[++i], &end);
            if (*end || !(g_ui_arg >= 0.5 && g_ui_arg <= 1.5)) { fprintf(stderr, "--ui-scale 0.5 .. 1.5 (1.0 the original)\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--view") && i + 1 < argc) {   /* the camera further back: 1.0 (original) .. 1.5 */
            char *end;
            g_view_arg = strtod(argv[++i], &end);
            if (*end || !(g_view_arg >= 1.0 && g_view_arg <= 1.5)) { fprintf(stderr, "--view 1.0 (the original) .. 1.5\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--hd-pack") && i + 1 < argc) g_hd_pack = argv[++i];   /* gta2_hd.c */
        else if (!strcmp(argv[i], "--aa") && i + 1 < argc) {        /* off, fxaa or smaa */
            const char *v = argv[++i];
            g_aa_arg = !strcmp(v, "off") ? 0 : !strcmp(v, "fxaa") ? 1 : !strcmp(v, "smaa") ? 2 : -1;
            if (g_aa_arg < 0) { fprintf(stderr, "--aa off, fxaa or smaa\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--lut") && i + 1 < argc) g_lut_arg = argv[++i];   /* FILE.cube[:strength] */
        else if (!strcmp(argv[i], "--bloom") && i + 1 < argc) g_bloom_arg = argv[++i];   /* 0..2[:0..1] */
        else if (!strcmp(argv[i], "--scaler") && i + 1 < argc) {   /* the frame resampled to the shown size */
            g_scaler_arg = gta2_present_scaler_of(argv[++i]);
            if (g_scaler_arg < 0) { fprintf(stderr, "--scaler off, lanczos or metalfx\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--ao") && i + 1 < argc) g_ao_arg = argv[++i];   /* 0..1[:0.25..3] */
        else if (!strcmp(argv[i], "--aniso") && i + 1 < argc) {   /* anisotropic filtering: 0 off, 2..16 taps */
            g_aniso_arg = atoi(argv[++i]);
            if (g_aniso_arg != 0 && (g_aniso_arg < 2 || g_aniso_arg > 16)) { fprintf(stderr, "--aniso 0 (off) or 2..16\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--shadows") && i + 1 < argc) {   /* sprites' shadows: soft edge or the original */
            const char *v = argv[++i];
            if (strcmp(v, "soft") && strcmp(v, "original")) { fprintf(stderr, "--shadows soft or original\n"); return 1; }
            g_shadows_arg = !strcmp(v, "soft");
        }
        else if (!strcmp(argv[i], "--lighting") && i + 1 < argc) {   /* d3ddll's lights at corners or per pixel */
            const char *v = argv[++i];
            if (strcmp(v, "vertex") && strcmp(v, "pixel")) { fprintf(stderr, "--lighting vertex or pixel\n"); return 1; }
            g_lighting_arg = !strcmp(v, "pixel");
        }
        else if (!strcmp(argv[i], "--preset") && i + 1 < argc) {   /* picture: classic, enhanced, remastered */
            g_preset_arg = gta2_present_preset_of(argv[++i]);
            if (g_preset_arg < 0) { fprintf(stderr, "--preset classic, enhanced or remastered\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) {      /* 60/120 interpolated (gta2_fps.c) */
            g_gta2_fps = atoi(argv[++i]);
            if (g_gta2_fps != 30 && g_gta2_fps != 60 && g_gta2_fps != 120) { fprintf(stderr, "--fps 30, 60 or 120\n"); return 1; }
        }
        else if (!strcmp(argv[i], "--gamma") && i + 1 < argc) {
            char *end;
            errno = 0;
            double value = strtod(argv[++i], &end);
            if (end == argv[i] || *end || errno || !isfinite(value) || value < 0.5 || value > 3.0) {
                fprintf(stderr, "--gamma 0.5..3.0 (1.0 is original; rounded to tenths)\n");
                return 1;
            }
            g_gamma_setting = (int)lround(value * 10.0);
        }
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--autotap") && i + 1 < argc) g_autotap = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--trace")) win32hle_trace = 1;
        else {
            printf("usage: gta2 [--run] [--headless | --fullscreen] [--scale sharp|smooth|crt|nearest|integer] [--res WxH] [--widescreen] [--3d] [--controls3d gta3|gta2] [--view 1.0..1.5] [--ui-scale 0.5..1.5] [--fps 30|60|120] [--hd-pack DIR] [--preset classic|enhanced|remastered] [--aa off|fxaa|smaa] [--lut FILE.cube[:0..1]] [--bloom 0..2[:0..1]] [--lighting vertex|pixel] [--shadows soft|original] [--aniso 0|2..16] [--ao 0..1[:blocks]] [--scaler off|lanczos|metalfx] [--gamma 0.5..3.0]\n"
                   "            [--game DIR] [--mute] [--watchdog S] [--trace]\n"
                   "\n"
                   "--game DIR is the game's install folder (default ./gta2-game/extracted).\n");
            return !strcmp(argv[i], "--help") || !strcmp(argv[i], "-h") ? 0 : 1;
        }
    }

    char game_full[PATH_MAX], exe_host[PATH_MAX + 16];
    if (!realpath(game, game_full)) { fprintf(stderr, "no game folder at %s\n", game); return 1; }
    hle_set_drive('C', game_full);
    if (!hle_host_path("C:\\" GTA2_EXE_NAME, exe_host, sizeof exe_host)) {
        fprintf(stderr, "no %s in %s\n", GTA2_EXE_NAME, game_full);
        return 1;
    }
    uint32_t stamp = exe_stamp(exe_host);
    if (stamp != GTA2_EXE_STAMP) {
        fprintf(stderr, "%s is not the build this host was lifted from (PE timestamp 0x%08X, wanted 0x%08X).\n",
                exe_host, stamp, GTA2_EXE_STAMP);
        return 1;
    }

    signal(SIGPIPE, SIG_IGN);
    {
        static uint8_t alt[1 << 20];           /* a lazy lock's fault draws on Metal from here */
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

    win32hle_register(g_gta2_shims);     /* first: the game's own answers win */
    win32hle_register(gta2_version_shims);   /* ahead of advapi32.c's failures: the replays' version check */
    g_win32hle_LoadLibraryA = hle_fn(win32hle_module, "LoadLibraryA");
    g_win32hle_GetProcAddress = hle_fn(win32hle_module, "GetProcAddress");
    {   /* where each lifted DLL's file is, on the host. hle_host_path fills
         * the path whether or not it exists; the return is existence, not
         * success. */
        for (int i = 0; i < NLIFTEDDLL; i++) {
            hle_host_path(g_lifted_dlls[i].name, g_lifted_dlls[i].host, sizeof g_lifted_dlls[i].host);
            if (!g_lifted_dlls[i].host[0])
                fprintf(stderr, "[host] no %s beside the game\n", g_lifted_dlls[i].name);
        }
    }
    win32hle_register(gta_mss_shims);    /* GTA1's Miles answers: the shared names */
    win32hle_register(gta_net_shims);    /* DirectPlayCreate (ordinal 1) */
    hle_com_register_class(CLSID_DirectMusic, dmusic_create);   /* the version check's last gate */
    recomp_host_init();
    printf("Grand Theft Auto 2 recomp host (native macOS)\n  lifted functions in dispatch: %u\n", recomp_dispatch_count);

    pe_image img;
    if (recomp_pe_map(exe_host, &img) != 0 || img.base != GTA2_IMAGE_BASE) {
        fprintf(stderr, "cannot map %s at 0x%08X\n", exe_host, GTA2_IMAGE_BASE);
        return 1;
    }
    hle_module_add("C:\\" GTA2_EXE_NAME, img.base, img.resource_rva, img.resource_size, 1);
    int unresolved = recomp_pe_bind(&img, hle_resolve_or_stub);
    printf("  mapped %s: 0x%08X-0x%08X, %d imports not implemented yet\n",
           exe_host, img.base, img.base + img.span, unresolved);
    hle_set_command_line("\"C:\\" GTA2_EXE_NAME "\"");

    uint32_t pe = GTA2_IMAGE_BASE + MEM32(GTA2_IMAGE_BASE + 0x3C);
    uint32_t entry_va = GTA2_IMAGE_BASE + MEM32(pe + 0x28);
    if (!run) {
        printf("\n(dry run: image mapped and bound; --run enters 0x%08X)\n", entry_va);
        return 0;
    }

    if (chdir(game_full) != 0) { fprintf(stderr, "cannot enter %s\n", game_full); return 1; }

    g_rm.res_w = 1920, g_rm.res_h = 1080;   /* the default, as GTA1's here */
    gta_menu_start_gta2();               /* gta2-macos.ini's settings, and F10 */
    {   const char *e = getenv("GTA2_3D");      /* GTA2_3D=1 or 0 over the ini, --3d over both */
        if (e && (!strcmp(e, "0") || !strcmp(e, "1"))) g_gta2_3d_want = e[0] == '1';
        else if (e) fprintf(stderr, "[3d] GTA2_3D=%s is not 0 or 1; ignored\n", e);
        if (cli_3d) g_gta2_3d_want = 1;
    }
    {   const char *e = getenv("GTA2_CONTROLS3D");   /* GTA2_CONTROLS3D=gta3 or gta2 over the ini, --controls3d over both */
        if (e && (!strcmp(e, "gta3") || !strcmp(e, "gta2"))) gta_menu_gta2_set_controls3d(e[3] == '3');
        else if (e) fprintf(stderr, "[3d] controls: GTA2_CONTROLS3D=%s is not gta3 or gta2; ignored\n", e);
        if (g_controls3d_arg >= 0) gta_menu_gta2_set_controls3d(g_controls3d_arg);
    }
    gta2_view3d_cars_start();            /* 3D on and [game] cars3d=gta3: the GTA III models read now (else at F9) */
    gta2_view3d_peds_start();            /* ...and [game] peds3d=gta3: the GTA III people */
    gta2_view3d_props_start();           /* ...and [game] props3d=gta3: the GTA III street props */
    gta2_view3d_marks_start();           /* ...and [game] marks3d=gta3: GTA III's mission arrow */
    gta2_view3d_sky_start();             /* ...and [game] sky3d=gta3: GTA III's sky, fog and light */
    if (g_res_w) g_rm.res_w = g_res_w, g_rm.res_h = g_res_h;   /* --res wins, this run */
    if (g_rm.res_w > GTA2_MAX_RES || g_rm.res_h > GTA2_MAX_RES || g_rm.res_w < 640 || g_rm.res_h < 480)
        g_rm.res_w = 1920, g_rm.res_h = 1080;
    hle_dd_extra_mode_w = g_rm.res_w, hle_dd_extra_mode_h = g_rm.res_h;   /* offered even if not a usual size */
    void *rows = hle_alloc(GTA2_MAX_RES * 4);
    if (!rows) { fprintf(stderr, "no guest memory for gbh's screen table\n"); return 1; }
    g_gta2_screen_table = hle_va(rows);
    extern int gta_menu_gta2_widescreen(void);
    if (getenv("GTA2_WIDESCREEN") || gta_menu_gta2_widescreen()) g_gta2_ws = 1;   /* also F10's Widescreen */
    if (gta2_widescreen_start() != 0) { fprintf(stderr, "no guest memory for the widescreen bounds\n"); return 1; }
    if (gta2_replay_start() != 0) return 1;
    if (!g_hd_pack) g_hd_pack = getenv("GTA2_HD_PACK");
    if (g_hd_pack) {
        if (gta2_hd_start(g_hd_pack) != 0) return 1;
        hle_metal_texture_hook = gta2_hd_texture;
    }
    hle_metal_free_hook = surf_freed;
    fprintf(stderr, "[host] GTA2 at %dx%d (--res, or F10's Resolution for the next start)\n", g_rm.res_w, g_rm.res_h);
    gta2_registry_seed();                /* the Manager's settings: renderer, 3D sound, resolution */
    /* Direct3D on the GPU (win32hle's d3d_metal.m) unless GTA2_SOFTWARE_D3D:
     * at 1080p the software rasteriser fills ~18 frames a second, not 30.
     * Without a Metal device it falls back to software by itself. */
    {   extern int gta_menu_gta2_fps(void);   /* F10's Frame rate, unless --fps said */
        static int from_cli = -1;
        if (from_cli < 0) from_cli = g_gta2_fps != 30;
        if (!from_cli && gta_menu_gta2_fps() > 30) g_gta2_fps = gta_menu_gta2_fps(); }
    if (getenv("GTA2_FPS")) {
        int f = atoi(getenv("GTA2_FPS"));
        if (f == 60 || f == 120) g_gta2_fps = f;
    }
    if (g_gta2_fps > 30) {               /* the presenter paces flips to this rate, not its default 60 */
        char v[8];
        snprintf(v, sizeof v, "%d", g_gta2_fps);
        setenv("HLE_MAX_FPS", v, 1);
        fprintf(stderr, "[fps] %d frames a second, the logic at 30: extra frames blended between ticks\n", g_gta2_fps);
        /* A frame is 16 or 8 ms here: the presenter shows each flip the
         * frame flipped before it, a steady frame late, rather than waiting
         * for the GPU (gta2_present_pick.h; at 30 it waits, for the frame of
         * the tick itself). */
        hle_metal_wait_latest = 0;
    }
    if (!getenv("GTA2_SOFTWARE_D3D")) hle_d3d_metal_enable();
    /* Locks guard GPU-held pixels instead of reading them back at once
     * (d3d_metal.m); GTA2_EAGER_LOCKS reads them back, for comparisons. */
    hle_metal_lazy_locks = !getenv("GTA2_EAGER_LOCKS");
    if (!hle_metal_lazy_locks) fprintf(stderr, "[host] locks read the GPU's pixels back at once (GTA2_EAGER_LOCKS)\n");
    if (scale && !hle_screen_scale(scale))
        fprintf(stderr, "[host] no scaling \"%s\": sharp, smooth, crt, nearest or integer\n", scale);
    int full = g_fullscreen > 0 || (g_fullscreen < 0 && g_rm.fullscreen);
    if (hle_screen_open("Grand Theft Auto 2", full, g_headless) != 0) return 1;
    g_scripted_input_only = getenv("GTA2_SCRIPTED_INPUT_ONLY") != NULL;
    if (g_scripted_input_only) {
        SDL_SetEventFilter(scripted_input_filter, NULL);
        hle_screen_confine(0);
        fprintf(stderr, "[host] audit input: GTA_KEYS only; physical input ignored in this process\n");
    }
    hle_set_pump_hook(frame_pump);
    gta_pad_profile_gta2();              /* a controller on GTA2's keys */
    if (!g_scripted_input_only) gta_pad_start();
    gta2_controls3d_start();             /* audit mode too (C4): the key hook after F10's, the pad's camera, the relative mouse */
    gta2_gamma_start();                 /* display ramp; never changes guest pixels */
    if (g_preset_arg < 0 && getenv("GTA2_PRESET")) g_preset_arg = gta2_present_preset_of(getenv("GTA2_PRESET"));
    if (g_preset_arg >= 0) gta_menu_gta2_set_picture(g_preset_arg);   /* this run's (the pump applies it), and F10 shows it */
    if (g_aa_arg >= 0) gta_menu_gta2_set_aa(g_aa_arg);
    if (!g_ui_arg && getenv("GTA2_UI_SCALE")) g_ui_arg = atof(getenv("GTA2_UI_SCALE"));
    if (g_ui_arg) {
        if (!(g_ui_arg >= 0.5 && g_ui_arg <= 1.5)) { fprintf(stderr, "GTA2_UI_SCALE 0.5 .. 1.5\n"); return 1; }
        gta2_ui_scale_set(g_ui_arg);
        fprintf(stderr, "[hud] scale %.2f of the original's, kept at the screen's edges\n", g_ui_arg);
    }
    if (!g_view_arg && getenv("GTA2_VIEW")) g_view_arg = atof(getenv("GTA2_VIEW"));
    if (g_view_arg) {                    /* this run's (the pump applies it); F10 checks it when it is one of its steps */
        if (!(g_view_arg >= 1.0 && g_view_arg <= 1.5)) { fprintf(stderr, "GTA2_VIEW 1.0 .. 1.5\n"); return 1; }
        gta_menu_gta2_set_view((int)(g_view_arg * 100 + 0.5));
        fprintf(stderr, "[view] the camera %.2fx further back: more of the city counts as on screen\n", g_view_arg);
    }
    if (gta2_diagnostics_start(diagnostic_host_keys) != 0) return 1;
    g_capture_presented = getenv("GTA2_CAPTURE_PRESENTED") != NULL || getenv("GTA2_TICK_SHOTS") != NULL;
    if (g_capture_presented) hle_screen_frame_hook = capture_presented;
    /* Frames stay on the GPU (gta2_present_hle.m), except for GTA_SHOTS of
     * the guest's own framebuffer, which reads them from memory. */
    if (getenv("GTA_SHOTS") && !g_capture_presented)
        fprintf(stderr, "[present] GTA_SHOTS records memory's frames: frames through memory\n");
    else if (gta2_present_start(g_capture_presented ? capture_presented : NULL, 3333) != 0)
        fprintf(stderr, "[present] frames through memory\n");
    if (!g_lut_arg) g_lut_arg = getenv("GTA2_LUT");
    if (g_lut_arg) {                     /* FILE.cube, or FILE.cube:0.5 for half strength */
        char path[1024];
        snprintf(path, sizeof path, "%s", g_lut_arg);
        float strength = 1;
        char *colon = strrchr(path, ':');
        if (colon && colon > path + 1) { strength = (float)atof(colon + 1); *colon = 0; }
        if (gta2_present_load_lut(path, strength) != 0) return 1;
    }
    if (g_lighting_arg < 0 && getenv("GTA2_LIGHTING")) g_lighting_arg = !strcmp(getenv("GTA2_LIGHTING"), "pixel");
    if (g_lighting_arg >= 0) gta2_present_lighting(g_lighting_arg);
    if (g_shadows_arg < 0 && getenv("GTA2_SHADOWS")) g_shadows_arg = !strcmp(getenv("GTA2_SHADOWS"), "soft");
    if (g_shadows_arg >= 0) gta2_present_shadows(g_shadows_arg);
    if (g_aniso_arg < 0 && getenv("GTA2_ANISO")) g_aniso_arg = atoi(getenv("GTA2_ANISO"));
    if (g_aniso_arg >= 0) gta2_present_aniso(g_aniso_arg);
    if (!g_ao_arg) g_ao_arg = getenv("GTA2_AO");
    if (g_ao_arg) {                      /* strength, or strength:radius in blocks */
        char *end;
        double s = strtod(g_ao_arg, &end), r = -1;
        if (*end == ':') r = strtod(end + 1, &end);
        if (end == g_ao_arg || *end || !isfinite(s) || s < 0 || s > 1 || (r != -1 && (!isfinite(r) || r < 0.25 || r > 3))) {
            fprintf(stderr, "--ao 0..1 (0 off), or 0..1:0.25..3 with the radius in blocks\n");
            return 1;
        }
        gta2_present_ao((float)s, (float)r);
    }
    if (g_scaler_arg < 0 && getenv("GTA2_SCALER")) {
        g_scaler_arg = gta2_present_scaler_of(getenv("GTA2_SCALER"));
        if (g_scaler_arg < 0) { fprintf(stderr, "GTA2_SCALER off, lanczos or metalfx\n"); return 1; }
    }
    if (g_scaler_arg >= 0) gta_menu_gta2_set_scaler(g_scaler_arg);   /* this run's (the pump applies it), and F10 shows it */
    if (gta_menu_gta2_scaler() && !gta2_present_direct())
        fprintf(stderr, "[present] scaler: needs frames on the GPU (Metal Direct3D, direct presentation): SDL scales them\n");
    if (!g_bloom_arg) g_bloom_arg = getenv("GTA2_BLOOM");
    if (g_bloom_arg) {                   /* strength, or strength:threshold */
        char *end;
        double s = strtod(g_bloom_arg, &end), t = -1;
        if (*end == ':') t = strtod(end + 1, &end);
        if (end == g_bloom_arg || *end || !isfinite(s) || s < 0 || s > 2 || (t != -1 && (!isfinite(t) || t < 0 || t > 1))) {
            fprintf(stderr, "--bloom 0..2 (0 off), or 0..2:0..1 with the threshold\n");
            return 1;
        }
        gta2_present_bloom((float)s, (float)t);
    }

    if (g_watchdog_s) {
        pthread_t t;
        pthread_create(&t, NULL, watchdog, NULL);
        pthread_detach(t);
    }
    gta_keys_host_hook = host_command;   /* host-fullscreen, host-windowed, host-size=WxH */
    hle_on_exit = gta2_on_exit;          /* the process leaving: what the host holds goes first */
    gta_keys_start(g_autotap);
    printf("  entering 0x%08X\n\n", entry_va);
    fflush(stdout);
    uint32_t rc = hle_call_guest(entry_va, 0, NULL);
    printf("\nentry returned eax=%08X\n", rc);
    hle_exit((int)rc);
    return 0;
}
