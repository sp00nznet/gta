/*
 * gta1_replay.c - GTA1 replayed by city frame, for tests.
 *
 * GTA1's city runs one logic step per frame, paced by sub_0047DC80 (three
 * ticks of a 70 Hz timer); its random numbers come from the CRT's rand
 * (sub_0049CB27, its state at 0x4B8E9C), never seeded, so the same start and
 * the same input give the same game. Key scripts by the clock (GTA_KEYS)
 * land on whatever frame is running; here they land on a frame number:
 *
 *   GTA1_TICK_KEYS="40:up*60,110:right*8"  key down at city frame 40, up 60 frames later
 *   GTA1_TICK_LOG=FILE                     each frame: its number, the shown frame's checksum, rand's state
 *   GTA1_TICK_SHOTS="100,200" + GTA_SHOTS  the shown frame at those frames, as tickNNNNN.ppm
 *
 * gta_frame_wait (gta_hooks.c) calls gta1_replay_frame at the top of each
 * city frame, before its logic runs. The city also reads the CRT's clock()
 * (sub_0049CCB8, ms since start) for its pager, messages and timers, so
 * during a replay clock() follows the frames instead: 3/70 s each (the
 * frame limiter's three ticks of 70 Hz) from an hour, past anything the front
 * end saw. Replays only: otherwise clock() is the original.
 *
 * Limits: the city's load also seeds a random pick with time() in seconds
 * (sub_0040C5C0), and the game most likely asks the mixer whether a sound has
 * ended, which follows the audio's real playback. So two runs match only
 * while no such event sets them apart: over 1025 frames with no keys once,
 * from frame 29 another time; over about 200 frames with keys. A tool for
 * scripted scenes and shots at fixed frames, not a regression test like
 * GTA2's. tools/compare_gta2_replay.py compares two
 * logs (and the shots) the same way as GTA2's.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "win32hle.h"
#include "gta_keys.h"

#define RAND_VA 0x004B8E9Cu

typedef struct { uint32_t frame; int vk, scan, down; char name[16]; } event_t;
static event_t *g_events;
static int g_nevents, g_next;
static uint32_t *g_shots;
static int g_nshots, g_next_shot;
static FILE *g_log;
static uint32_t g_frame;
static int g_on, g_city;
#define CLOCK_BASE 3600000u                           /* an hour: past any front end, the same each run */

static int by_frame(const void *a, const void *b) {
    const event_t *x = a, *y = b;
    if (x->frame != y->frame) return x->frame < y->frame ? -1 : 1;
    return x->down - y->down;                            /* ups first: a key let go and pressed again */
}
static int by_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

int gta1_replay_start(void) {
    const char *keys = getenv("GTA1_TICK_KEYS"), *log = getenv("GTA1_TICK_LOG"), *shots = getenv("GTA1_TICK_SHOTS");
    if (keys) {
        char *copy = strdup(keys), *save = NULL;
        for (char *it = strtok_r(copy, ",", &save); it; it = strtok_r(NULL, ",", &save)) {
            char *colon = strchr(it, ':');
            if (!colon) continue;
            *colon = 0;
            char *name = colon + 1, *star = strchr(name, '*');
            long hold = 1;
            if (star) *star = 0, hold = strtol(star + 1, NULL, 10);
            int vk, scan;
            if (!gta_keys_lookup(name, &vk, &scan) || hold < 1) { fprintf(stderr, "[replay] no key '%s'\n", name); continue; }
            event_t *grown = realloc(g_events, sizeof *g_events * (size_t)(g_nevents + 2));
            if (!grown) break;
            g_events = grown;
            uint32_t f = (uint32_t)strtoul(it, NULL, 10);
            event_t down = { f, vk, scan, 1, "" }, up = { f + (uint32_t)hold, vk, scan, 0, "" };
            snprintf(down.name, sizeof down.name, "%s", name), snprintf(up.name, sizeof up.name, "%s", name);
            g_events[g_nevents++] = down, g_events[g_nevents++] = up;
        }
        free(copy);
        qsort(g_events, (size_t)g_nevents, sizeof *g_events, by_frame);
    }
    if (shots) {
        char *copy = strdup(shots), *save = NULL;
        for (char *it = strtok_r(copy, ",", &save); it; it = strtok_r(NULL, ",", &save)) {
            uint32_t *grown = realloc(g_shots, sizeof *g_shots * (size_t)(g_nshots + 1));
            if (!grown) break;
            g_shots = grown;
            g_shots[g_nshots++] = (uint32_t)strtoul(it, NULL, 10);
        }
        free(copy);
        qsort(g_shots, (size_t)g_nshots, sizeof *g_shots, by_u32);
    }
    if (log && !(g_log = fopen(log, "w"))) { fprintf(stderr, "[replay] cannot open %s\n", log); return -1; }
    g_on = g_nevents || g_log || g_nshots;
    if (g_on) fprintf(stderr, "[replay] by city frame: %d key presses, %d shots%s\n", g_nevents / 2, g_nshots,
                      g_log ? ", logging every frame" : "");
    return 0;
}

static uint32_t checksum(const uint8_t *px, int w, int h, int pitch, int bpp) {
    uint32_t sum = 2166136261u;                          /* FNV-1a over every pixel */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w * bpp / 8; x++) sum = (sum ^ px[(size_t)y * pitch + x]) * 16777619u;
    return sum;
}
static void shoot(const uint8_t *px, int w, int h, int pitch, int bpp, const uint32_t *pal, uint32_t frame) {
    const char *dir = getenv("GTA_SHOTS");
    if (!dir) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/tick%05u.ppm", dir, frame);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t c[3];
            if (bpp == 16) {
                uint16_t v = *(const uint16_t *)(px + (size_t)y * pitch + 2 * (size_t)x);
                uint32_t r = v >> 11, g = v >> 5 & 63, b = v & 31;
                c[0] = (uint8_t)(r << 3 | r >> 2), c[1] = (uint8_t)(g << 2 | g >> 4), c[2] = (uint8_t)(b << 3 | b >> 2);
            } else {
                uint32_t e = pal ? pal[px[(size_t)y * pitch + x]] : 0;
                c[0] = (uint8_t)e, c[1] = (uint8_t)(e >> 8), c[2] = (uint8_t)(e >> 16);
            }
            fwrite(c, 1, 3, f);
        }
    fclose(f);
}

/* The top of a city frame (gta_frame_wait): keys due now go in, the state the
 * previous frame left is logged, and a shot is taken if one is due. */
void gta1_replay_frame(void) {
    if (!g_on) return;
    g_city = 1;
    uint32_t f = g_frame++;
    while (g_next < g_nevents && g_events[g_next].frame <= f) {
        event_t *e = &g_events[g_next++];
        hle_input_key(e->down, (uint32_t)e->vk, (uint32_t)e->scan);
        fprintf(stderr, "[replay] frame %u: %s %s\n", f, e->name, e->down ? "down" : "up");
    }
    const uint8_t *px;
    const uint32_t *pal;
    int w, h, pitch, bpp;
    int have = hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, NULL);
    if (g_log) {
        fprintf(g_log, "%u", f);
        if (have) fprintf(g_log, " frame %08X %dx%dx%d", checksum(px, w, h, pitch, bpp), w, h, bpp);
        {   /* GTA1_TICK_WATCH=VA,WORDS: those words too, before rand (finding the game's state, tests) */
            static uint32_t wva, wn; static int wset;
            if (!wset) { const char *v = getenv("GTA1_TICK_WATCH"); const char *c = v ? strchr(v, ',') : NULL;
                         wset = 1; if (c) wva = (uint32_t)strtoul(v, NULL, 16), wn = (uint32_t)strtoul(c + 1, NULL, 10); }
            for (uint32_t i = 0; i < wn; i++) fprintf(g_log, " %X", MEM32(wva + 4 * i));
        }
        fprintf(g_log, " rand %08X\n", MEM32(RAND_VA));
        fflush(g_log);
    }
    {   /* GTA1_TICK_DUMP=N,DIR: the game's globals at frame N, for finding what two runs disagree on (tests) */
        static long dump_at = -2; static char dump_dir[512];
        if (dump_at == -2) {
            const char *v = getenv("GTA1_TICK_DUMP"); const char *c = v ? strchr(v, ',') : NULL;
            dump_at = v && c ? strtol(v, NULL, 10) : -1;
            if (c) snprintf(dump_dir, sizeof dump_dir, "%s", c + 1);
        }
        if ((long)f >= dump_at - 2 && (long)f <= dump_at && dump_at >= 0) {
            char path[600]; snprintf(path, sizeof path, "%s/globals%05u.bin", dump_dir, f);
            FILE *d = fopen(path, "wb");
            if (d) { fwrite(&MEM8(0x004A7000u), 1, 0x007A0000u - 0x004A7000u, d); fclose(d); }
        }
    }
    while (g_next_shot < g_nshots && g_shots[g_next_shot] <= f) {
        if (g_shots[g_next_shot] == f && have) shoot(px, w, h, pitch, bpp, pal, f);
        g_next_shot++;
    }
}

/* clock() during a replay, from the first city frame on (tools/patch_gen.py
 * hooks sub_0049CCB8): 1 with *ms set, or 0 for the original. */
int gta1_clock(uint32_t *ms) {
    if (!g_on || !g_city) return 0;
    *ms = CLOCK_BASE + (uint32_t)((uint64_t)g_frame * 3000u / 70u);
    return 1;
}

