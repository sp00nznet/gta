/*
 * gta2_replay.c - GTA2 runs repeated by the game's own tick.
 *
 * GTA2's logic is per tick, with fixed-point state and no time delta, and its
 * random numbers are the CRT's rand seeded with srand(1) (0x00472625,
 * 0x00472642). A key script timed by the wall clock lands on a slightly
 * different tick each run (two seconds held: 59 to 61 ticks), so runs drift
 * apart. These scripts are timed by the world tick instead:
 *
 *   GTA2_TICK_KEYS="60:up*60,130:left*15"  key down at world tick 60, up 60
 *                                          ticks later (names as GTA_KEYS;
 *                                          host-... goes to the host, once,
 *                                          its commas kept: host-mouse=40,0;
 *                                          mc-up .. mc-downright: a screen
 *                                          direction for the 3D controls'
 *                                          translator, held like a key)
 *   GTA2_TICK_LOG=path                      a line per tick: player, vehicle,
 *                                          cash, actions and the rand state
 *   GTA2_TICK_SHOTS="50,120"                the first frame flipped once the
 *                                          world has run that many ticks, as
 *                                          tickNNNNN.ppm in GTA_SHOTS's folder
 *
 * The hook is the top of sub_00445A20, which increments the world tick
 * (0x005E5BF8) once per tick and stays still in a pause; keys go in through
 * the same HLE input as any key, on the game's thread. Only the frontend
 * before the city is still driven by GTA_KEYS's clock. Reads are checked
 * (mach_vm_read), so a loading or freed object logs as null.
 */
#ifdef __ANDROID__
#include "android_vm_read.h"    /* GTA2 on Android (docs/android.md): process_vm_readv in place of mach */
#else
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "win32hle.h"
#include "gta_keys.h"
#include "gta2_controls3d.h"
#include "gta2_controls3d_host.h"

#define TICK_VA  0x005E5BF8u
#define GAME_VA  0x005EB4FCu
#define RAND_VA  0x00595410u

/* The name: a key, host-... (host-size=3840x2160; vk -1) or mc-... (vk -2, scan its C3_* directions). */
typedef struct { uint32_t tick; int vk, scan, down; char name[40]; } event_t;
static event_t *g_events;
static int g_nevents, g_next_event;
static FILE *g_log;
static uint32_t *g_shots;
static int g_nshots, g_next_shot;
static uint32_t g_last_tick = ~0u, g_ticks_seen;
static int g_on;

/* A checked read of guest memory (1 on success): a loading or freed object
 * reads as nothing rather than faulting. */
int gta2_replay_read_at(uint32_t base, unsigned off, void *dst, size_t n) {
    uint64_t va = (uint64_t)base + off;
    if (!base || va + n > UINT64_C(0x100000000)) return 0;
#ifdef __ANDROID__
    return android_vm_read(hle_ptr((uint32_t)va), dst, n);
#else
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), (mach_vm_address_t)(uintptr_t)hle_ptr((uint32_t)va), n,
                                  (mach_vm_address_t)(uintptr_t)dst, &got) == KERN_SUCCESS && got == n;
#endif
}
static int read_at(uint32_t base, unsigned off, void *dst, size_t n) { return gta2_replay_read_at(base, off, dst, n); }
static uint32_t ptr_at(uint32_t base, unsigned off) { uint32_t v = 0; return read_at(base, off, &v, 4) ? v : 0; }

static int by_tick(const void *a, const void *b) {
    const event_t *x = a, *y = b;
    if (x->tick != y->tick) return x->tick < y->tick ? -1 : 1;
    return y->down - x->down < 0 ? -1 : y->down - x->down > 0;   /* ups before downs on one tick */
}
/* The translator's screen directions by name (C3_* bits), or 0. */
static int mc_dirs(const char *name) {
    static const struct { const char *name; int dirs; } mc[] = {
        { "mc-up", C3_UP }, { "mc-down", C3_DOWN }, { "mc-left", C3_LEFT }, { "mc-right", C3_RIGHT },
        { "mc-upleft", C3_UP | C3_LEFT }, { "mc-upright", C3_UP | C3_RIGHT },
        { "mc-downleft", C3_DOWN | C3_LEFT }, { "mc-downright", C3_DOWN | C3_RIGHT },
    };
    for (size_t i = 0; i < sizeof mc / sizeof mc[0]; i++)
        if (!strcasecmp(name, mc[i].name)) return mc[i].dirs;
    return 0;
}
static int by_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

int gta2_replay_start(void) {
    const char *keys = getenv("GTA2_TICK_KEYS"), *log = getenv("GTA2_TICK_LOG"), *shots = getenv("GTA2_TICK_SHOTS");
    if (keys) {
        char *copy = strdup(keys), *save = NULL;
        int args_of = -1;                                /* the host item just read, which a comma may have split */
        for (char *it = strtok_r(copy, ",", &save); it; it = strtok_r(NULL, ",", &save)) {
            char *colon = strchr(it, ':');
            if (!colon) {                                /* host-mouse=40,0: the rest of a host item's arguments */
                if (args_of < 0) continue;
                event_t *d = &g_events[args_of], *u = d + 1;
                size_t n = strlen(d->name);
                if (n + 1 + strlen(it) >= sizeof d->name) {
                    fprintf(stderr, "[replay] no key '%s,%s'\n", d->name, it);
                    g_nevents -= 2, args_of = -1;
                    continue;
                }
                snprintf(d->name + n, sizeof d->name - n, ",%s", it), snprintf(u->name, sizeof u->name, "%s", d->name);
                continue;
            }
            args_of = -1;
            *colon = 0;
            char *name = colon + 1, *star = strchr(name, '*');
            long hold = 1;
            if (star) *star = 0, hold = strtol(star + 1, NULL, 10);
            int vk, scan;
            if (!strncasecmp(name, "host-", 5)) vk = -1, scan = 0, hold = 1;   /* a host command (host-3d: F9); the hook is set later */
            else if ((scan = mc_dirs(name))) {                                 /* before the key names (C15) */
                if (hold < 1) { fprintf(stderr, "[replay] '%s*%ld': held for less than a tick\n", name, hold); continue; }
                vk = -2;
            }
            else if (!gta_keys_lookup(name, &vk, &scan) || hold < 1) { fprintf(stderr, "[replay] no key '%s'\n", name); continue; }
            g_events = realloc(g_events, sizeof *g_events * (size_t)(g_nevents + 2));
            uint32_t t = (uint32_t)strtoul(it, NULL, 10);
            event_t down = { t, vk, scan, 1, "" }, up = { t + (uint32_t)hold, vk, scan, 0, "" };
            snprintf(down.name, sizeof down.name, "%s", name), snprintf(up.name, sizeof up.name, "%s", name);
            if (vk == -1) args_of = g_nevents;
            g_events[g_nevents++] = down, g_events[g_nevents++] = up;
        }
        free(copy);
        qsort(g_events, (size_t)g_nevents, sizeof *g_events, by_tick);
    }
    if (shots) {
        char *copy = strdup(shots), *save = NULL;
        for (char *it = strtok_r(copy, ",", &save); it; it = strtok_r(NULL, ",", &save)) {
            g_shots = realloc(g_shots, sizeof *g_shots * (size_t)(g_nshots + 1));
            g_shots[g_nshots++] = (uint32_t)strtoul(it, NULL, 10);
        }
        free(copy);
        qsort(g_shots, (size_t)g_nshots, sizeof *g_shots, by_u32);
    }
    if (log && !(g_log = fopen(log, "w"))) { fprintf(stderr, "[replay] cannot open %s\n", log); return -1; }
    g_on = g_nevents || g_log || g_nshots;
    if (g_on) fprintf(stderr, "[replay] by world tick: %d key presses, %d shots%s\n", g_nevents / 2, g_nshots,
                      g_log ? ", logging every tick" : "");
    return 0;
}

/* The top of sub_00445A20: the world is about to run tick `t` (the counter
 * before its increment). Keys due by then go in now; the state the previous
 * tick left is logged. */
static void replay_tick(void) {
    uint16_t t16 = MEM16(TICK_VA);
    uint32_t t = t16;
    if (t == g_last_tick) return;                        /* not a new tick */
    if (t < g_last_tick && g_last_tick != ~0u) g_next_event = 0;   /* a new game: the script again */
    g_last_tick = t, g_ticks_seen++;
    while (g_next_event < g_nevents && g_events[g_next_event].tick <= t) {
        event_t *e = &g_events[g_next_event++];
        if (e->tick < t) continue;                       /* already past (the city began later) */
        if (e->vk == -2) {                               /* the translator's direction, held like a key (C15: before host items) */
            gta2_controls3d_script((unsigned)e->scan, e->down);
            fprintf(stderr, "[replay] tick %u: %s %s\n", t, e->name, e->down ? "down" : "up");
            continue;
        }
        if (e->vk < 0) {                                 /* a host command, on its down only */
            if (e->down && gta_keys_host_hook) gta_keys_host_hook(e->name + 5), fprintf(stderr, "[replay] tick %u: %s\n", t, e->name);
            else if (e->down) fprintf(stderr, "[replay] tick %u: %s, no host to take it\n", t, e->name);
            continue;
        }
        hle_input_key(e->down, (uint32_t)e->vk, (uint32_t)e->scan);
        fprintf(stderr, "[replay] tick %u: %s %s\n", t, e->name, e->down ? "down" : "up");
    }
    if (!g_log) return;
    uint32_t game = ptr_at(GAME_VA, 0), player = ptr_at(game, 0x38), ped = ptr_at(player, 0x2C4);
    uint32_t vehicle = ptr_at(ped, 0x16C), physics = ptr_at(ped, 0x168), sprite = ptr_at(vehicle, 0x50);
    int32_t pos[3] = { 0 }, vpos[3] = { 0 }, cash = 0;
    uint16_t heading = 0;
    uint8_t act[12] = { 0 };
    uint32_t rnd = MEM32(RAND_VA);
    int has_pos = read_at(ped, 0x1AC, pos, sizeof pos), has_v = read_at(sprite, 0x14, vpos, sizeof vpos);
    int has_cash = read_at(player, 0x2D4, &cash, 4), has_h = read_at(vehicle ? sprite : physics, vehicle ? 0 : 0x40, &heading, 2);
    read_at(player, 0x78, act, sizeof act);
    unsigned mask = 0;
    for (int i = 0; i < 12; i++) if (act[i]) mask |= 1u << i;
    fprintf(g_log, "%u", t);
    if (has_pos) fprintf(g_log, " ped %d %d %d", pos[0], pos[1], pos[2]); else fputs(" ped -", g_log);
    if (vehicle && has_v) fprintf(g_log, " car %d %d %d", vpos[0], vpos[1], vpos[2]); else fputs(" car -", g_log);
    fprintf(g_log, has_h ? " heading %u" : " heading -", heading);
    fprintf(g_log, has_cash ? " cash %d" : " cash -", cash);
    fprintf(g_log, " actions %u rand %08X\n", mask, rnd);
}
/* The lift's call, every tick: the script's keys of the tick first, then the
 * 3D controls' (which read only, and return at once unless they have work). */
void gta2_replay_tick(void) {
    if (g_on) replay_tick();
    gta2_controls3d_tick(MEM16(TICK_VA));
}

/* A shot is due when the world has run a listed number of ticks (the
 * counter has passed it) and none was taken for it yet. The presenter asks
 * with each frame it shows; the tick it gets is the one in the name. */
/* Only a flip's presentation: its frame was drawn after the last tick. A
 * repaint between a tick and its draw still shows the tick before. */
extern int hle_dd_flipping(void);
int gta2_replay_shot_due(uint32_t *tick) {
    if (g_next_shot >= g_nshots || !hle_dd_flipping()) return 0;
    uint32_t now = MEM16(TICK_VA);
    if (now < g_shots[g_next_shot]) return 0;
    *tick = now;
    while (g_next_shot < g_nshots && g_shots[g_next_shot] <= now) g_next_shot++;
    return 1;
}
int gta2_replay_shot_wanted(void) {
    return g_next_shot < g_nshots && hle_dd_flipping() && MEM16(TICK_VA) >= g_shots[g_next_shot];
}
void gta2_replay_write_shot(uint32_t tick, const uint8_t *px, int w, int h, int pitch, int bpp) {
    const char *dir = getenv("GTA_SHOTS");
    if (!dir || w <= 0 || h <= 0 || (bpp != 16 && bpp != 32)) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/tick%05u.ppm", dir, tick);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++) {
        const uint8_t *row = px + (size_t)y * (size_t)pitch;
        for (int x = 0; x < w; x++) {
            uint8_t rgb[3];
            if (bpp == 32) rgb[0] = row[4 * x + 2], rgb[1] = row[4 * x + 1], rgb[2] = row[4 * x];
            else {
                uint16_t v = (uint16_t)(row[2 * x] | row[2 * x + 1] << 8);
                unsigned r = v >> 11, g = (v >> 5) & 63, b = v & 31;   /* bit replication, as presented */
                rgb[0] = (uint8_t)(r << 3 | r >> 2), rgb[1] = (uint8_t)(g << 2 | g >> 4), rgb[2] = (uint8_t)(b << 3 | b >> 2);
            }
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
    fprintf(stderr, "[replay] shot at world tick %u\n", tick);
}
void gta2_replay_end(void) {
    if (g_log) { fflush(g_log); }
}
