/*
 * gta1_fps.c - GTA1's city at 60 or 120 frames a second, its logic at its own
 * 23.3 (--fps, F10's Frame rate).
 *
 * The city runs one logic step and one draw per frame, three ticks of a 70 Hz
 * timer apart (sub_0047DC80, which gta_frame_wait sleeps through). Its logic
 * has no time step of its own, so it is left alone: every logic step and every
 * draw of the game happens as before. While the frame limiter waits for the
 * next step, this module draws frames of its own with the game's draw
 * (sub_00430D40), showing the world between the last two steps:
 *
 *   - the camera (the player's view record, 0x74F160 + 0x1BC per player: its
 *     height +0x18 and position +0x1C, +0x20, 64 units a block);
 *   - each object as it is drawn (sub_0047C050's argument, and the object
 *     attached to it at +0x50: x, y, z in 16.16 at +0, +4, +8 and the angle
 *     at +0x18, 1024 a turn, as sub_0047C130 reads them).
 *
 * The positions are those the game's own draw drew (recorded there, around
 * the draw at 0x0041499E), blended between the step before and the last one,
 * so the picture moves evenly a step behind the logic, as GTA2's does. A step
 * may be drawn late, a frame being shown when its time comes (up to 16.7 ms
 * at 60 Hz): the blend goes by an even clock of steps, a tick of the 70 Hz
 * timer further behind so that the step it blends to is there, and the time
 * lost is taken from the next wait (gta_frame_wait), so the logic keeps its
 * 23.3 a second.
 *
 * Such a frame is drawn inside a transaction. The game's .data (its globals
 * and object pools, 0x4AB000-0x791000) is copied before it and put back after
 * it, all but the 70 Hz timer's count (0x775580), which another thread keeps,
 * and the cache of turned tiles' table (sub_00497DFC; 0x78C114, 0x78C120-724
 * and its nodes at 0x78C740): the tiles' pixels it lists are outside .data,
 * so put back alone it named other tiles, and the ground was drawn from them
 * in the wrong colours. It holds copies of tiles only.
 * Whatever the draw changed (the HUD's and pager's counters, each object's
 * projected corners, the render's scratch) is as the game left it, and the
 * blended positions are put back too. A test drew such a frame inside the
 * game's own frame and then that frame again: 59 times out of 59, the frame
 * and every word of .data came out as they had without it.
 * GTA1_FPS_CHECK=1 compares .data after each frame with it as it was before,
 * and each turned tile cached with the tile it stands for.
 *
 * The frames go to the screen through gta1_present.m, from the drawing page
 * (the game's own frame, a step ahead, is never shown). At 30, the default,
 * nothing here runs. A jump of four blocks or more (a respawn, a new camera)
 * is not blended.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "win32hle.h"
#include "gta1_present.h"

#define FRAME_NS   (3000000000ull / 70ull)           /* the limiter's three ticks of 70 Hz */
#define DATA_LO    0x004AB000u                       /* .data, its uninitialised part included */
#define DATA_HI    0x00791000u
#define CACHE_TAB  0x0078C120u                       /* the cache of turned tiles: its entry for each tile */
#define CACHE_TILES 384u
#define CACHE_HEAD 0x0078C114u                       /* its nodes by use: the last, and (after the table) the first to go */
#define CACHE_TAIL 0x0078C720u
#define CACHE_NODE 0x0078C740u                       /* the nodes, 16 bytes each: before, after, page, u, v, tile */
#define CACHE_MAX  64u
#define TIMER_VA   0x00775580u                       /* the 70 Hz timer's count: never rolled back */
#define CAM_VA     0x0074F160u                       /* the player's view records (sub_004644E0) */
#define CAM_STRIDE 0x1BCu
#define PLAYER_VA  0x0074F83Cu                       /* the player whose view is drawn */
#define LAG_NS     (FRAME_NS / 3)                    /* frames are shown a tick more than a step behind */
#define DRAW_VA    0x00430D40u
#define CAM_JUMP   (4 * 64)                          /* four blocks */
#define OBJ_JUMP   (4 * 64 << 16)
#define MAXOBJ     4096
#define HASH       8192

int g_gta1_fps = 30;
extern uint32_t g_rows_va;

typedef struct { uint32_t pos; int32_t x, y, z; uint16_t rot; } rec_t;
static rec_t g_prev2[MAXOBJ], g_prev[MAXOBJ], g_cur[MAXOBJ], g_applied[MAXOBJ];   /* the last three steps drawn */
static int g_nprev, g_ncur, g_napplied;
static int16_t g_hash2[HASH], g_hash[HASH];          /* g_prev2's and g_prev's entries by their record's address */
static int32_t g_cam_prev2[3], g_cam_prev[3], g_cam_cur[3];
static int g_have_prev2, g_older;                    /* a frame of ours between the two steps before the last */
static int g_have_prev, g_have_cur, g_capture, g_in_extra, g_check;
static float g_alpha;
static uint64_t g_tick_ns;
static uint64_t g_show_now, g_show_ns, g_show_dt;    /* the last frame of ours: its start, its time smoothed, their period */
static uint8_t *g_snap;
static uint64_t g_cache_bad;                         /* GTA1_FPS_CHECK: frames after which a cached tile was wrong */
static uint64_t g_extras, g_frames, g_check_bad, g_blended, g_report_ns, g_draw_sum, g_show_sum;

static uint64_t now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static uint32_t slot_of(uint32_t pos) { return (pos >> 2) * 2654435761u >> 19; }   /* 13 bits */

void gta1_fps_set(int fps) {
    fps = fps == 60 || fps == 120 ? fps : 30;
    if (fps == g_gta1_fps) return;
    g_gta1_fps = fps;
    g_have_prev = g_have_cur = 0;
    gta1_present_need(fps > 30);
    fprintf(stderr, "[fps] the city at %s frames a second\n", fps > 30 ? (fps == 60 ? "60" : "120") : "its own 23.3");
}
int gta1_fps_now(void) { return g_gta1_fps; }

static uint32_t cam_va(void) {
    uint32_t p = MEM32(PLAYER_VA);
    return p < 4 ? CAM_VA + CAM_STRIDE * p : 0;
}
static void cam_read(int32_t c[3]) {
    uint32_t v = cam_va();
    for (int i = 0; i < 3; i++) c[i] = v ? (int32_t)MEM32(v + 0x18 + 4u * (uint32_t)i) : 0;
}

/* Around the game's own draw (patch_gen.py's LINE at 0x0041499E): the
 * positions of the step just run, as it draws them. */
void gta1_fps_draw(int end) {
    if (g_gta1_fps <= 30 || !gta1_present_on()) { g_capture = 0; return; }
    if (end) { g_capture = 0; return; }
    uint64_t now = now_ns();
    if (g_have_cur && now - g_tick_ns > 500000000ull) g_have_cur = g_have_prev = 0, g_ncur = g_nprev = 0;   /* a new city, or back from the menu: nothing to blend from */
    memcpy(g_prev2, g_prev, sizeof g_prev[0] * (size_t)g_nprev);
    memcpy(g_hash2, g_hash, sizeof g_hash);
    memcpy(g_cam_prev2, g_cam_prev, sizeof g_cam_prev);
    g_have_prev2 = g_have_prev;
    memcpy(g_prev, g_cur, sizeof g_cur[0] * (size_t)g_ncur);
    g_nprev = g_ncur, g_ncur = 0;
    for (int i = 0; i < HASH; i++) g_hash[i] = -1;
    for (int i = 0; i < g_nprev; i++) {
        uint32_t s = slot_of(g_prev[i].pos);
        while (g_hash[s] >= 0) s = (s + 1) & (HASH - 1);
        g_hash[s] = (int16_t)i;
    }
    memcpy(g_cam_prev, g_cam_cur, sizeof g_cam_cur);
    cam_read(g_cam_cur);
    g_have_prev = g_have_cur, g_have_cur = 1;
    /* The step's time on an even clock, not when it came to be drawn, which
     * a frame of ours still being shown holds up: the one before's and a
     * step, following the earliest. */
    uint64_t due = g_tick_ns + FRAME_NS;
    int64_t late = (int64_t)(now - due);
    g_tick_ns = !g_have_prev || late < 0 || late > (int64_t)FRAME_NS ? now : due + (uint64_t)late / 32;
    g_capture = 1;
}

static const rec_t *find(const rec_t *r, const int16_t *hash, uint32_t pos) {
    for (uint32_t s = slot_of(pos); hash[s] >= 0; s = (s + 1) & (HASH - 1))
        if (r[hash[s]].pos == pos) return &r[hash[s]];
    return NULL;
}
static int far(const rec_t *a, const rec_t *b) {
    return abs(b->x - a->x) > OBJ_JUMP || abs(b->y - a->y) > OBJ_JUMP || abs(b->z - a->z) > OBJ_JUMP;
}
static int32_t lerp(int32_t a, int32_t b, float t) { return a + (int32_t)((float)(b - a) * t); }
static uint16_t lerp_angle(uint16_t a, uint16_t b, float t) {   /* 1024 a turn, the short way round */
    int d = ((int)(b & 1023) - (int)(a & 1023) + 1536) % 1024 - 512;
    return (uint16_t)(((int)(a & 1023) + (int)((float)d * t) + 1024) % 1024);
}

/* At the top of sub_0047C050 (the object being drawn) and at 0x0047C05F (the
 * object attached to it, +0x50), from patch_gen.py: a record with x, y, z in
 * 16.16 at +0, +4, +8 and the angle at +0x18, before the draw reads it. */
void gta1_fps_object(uint32_t pos) {
    if (!pos || (!g_capture && !g_in_extra)) return;
    rec_t now = { pos, (int32_t)MEM32(pos), (int32_t)MEM32(pos + 4), (int32_t)MEM32(pos + 8), MEM16(pos + 0x18) };
    if (g_capture) {
        if (g_ncur < MAXOBJ) g_cur[g_ncur++] = now;
        return;
    }
    const rec_t *b = &now, *a = find(g_prev, g_hash, pos);
    if (!a || g_napplied >= MAXOBJ) return;              /* new since the step before: where it is */
    for (int k = 0; k < g_napplied; k++) if (g_applied[k].pos == pos) return;   /* drawn twice: blended once */
    if (far(a, &now)) return;
    if (g_older) {                                       /* between the two before: where it was, if not there either */
        b = a;
        const rec_t *o = find(g_prev2, g_hash2, pos);
        if (o && !far(o, b)) a = o;
    }
    g_applied[g_napplied++] = now;
    MEM32(pos) = (uint32_t)lerp(a->x, b->x, g_alpha);
    MEM32(pos + 4) = (uint32_t)lerp(a->y, b->y, g_alpha);
    MEM32(pos + 8) = (uint32_t)lerp(a->z, b->z, g_alpha);
    MEM16(pos + 0x18) = lerp_angle(a->rot, b->rot, g_alpha);
    g_blended++;
}

/* GTA1_FPS_CHECK: the entries of the cache of turned tiles (sub_00497DFC)
 * whose pixels, which are not in .data, are not the tile the entry names.
 * A turned tile's column 63 - i is row i of the tile. */
static int cache_wrong(void) {
    int bad = 0;
    for (uint32_t t = 0; t < CACHE_TILES; t++) {
        uint32_t n = MEM32(CACHE_TAB + 4 * t);
        if (!n) continue;
        uint32_t src = MEM32(0x0078C110u) + ((t >> 4) << 16) + ((t >> 2 & 3) << 14) + ((t & 3) << 6);
        uint32_t dst = MEM32(n + 8) + ((uint32_t)MEM8(n + 0xD) << 8) + MEM8(n + 0xC);
        int ok = MEM16(n + 0xE) == t;
        for (uint32_t i = 0; ok && i < 64; i++)
            for (uint32_t j = 0; ok && j < 64; j++) ok = MEM8(dst + (j << 8) + 63 - i) == MEM8(src + (i << 8) + j);
        bad += !ok;
    }
    return bad;
}

static int cam_far(const int32_t *a, const int32_t *b) { return abs(b[1] - a[1]) >= CAM_JUMP || abs(b[2] - a[2]) >= CAM_JUMP; }
/* A frame between the last two steps, alpha of the way (below 0, between the
 * two before them), drawn, shown and rolled back. */
static void extra(float alpha) {
    if (!g_snap && !(g_snap = malloc(DATA_HI - DATA_LO))) return;
    memcpy(g_snap, &MEM8(DATA_LO), DATA_HI - DATA_LO);
    uint32_t cam = cam_va();
    g_older = alpha < 0;
    g_alpha = !g_older ? alpha : g_have_prev2 ? 1 + alpha : 1;
    const int32_t *from = g_cam_prev, *to = g_cam_cur;
    if (g_older) to = g_cam_prev, from = g_have_prev2 && !cam_far(g_cam_prev2, g_cam_prev) ? g_cam_prev2 : g_cam_prev;
    if (cam && g_have_prev && !cam_far(g_cam_prev, g_cam_cur))
        for (int i = 0; i < 3; i++) MEM32(cam + 0x18 + 4u * (uint32_t)i) = (uint32_t)lerp(from[i], to[i], g_alpha);
    g_napplied = 0, g_in_extra = g_have_prev;
    uint64_t t0 = now_ns();
    hle_call_guest(DRAW_VA, 0, NULL);
    g_in_extra = 0;
    for (int k = 0; k < g_napplied; k++) {               /* the positions, wherever they live */
        const rec_t *r = &g_applied[k];
        MEM32(r->pos) = (uint32_t)r->x, MEM32(r->pos + 4) = (uint32_t)r->y, MEM32(r->pos + 8) = (uint32_t)r->z;
        MEM16(r->pos + 0x18) = r->rot;
    }
    uint32_t row0 = MEM32(g_rows_va), row1 = MEM32(g_rows_va + 4);
    gta1_present_override(&MEM8(row0), (int)(row1 - row0));
    hle_screen_hold(250);                                /* flips and the pump leave the screen to us */
    uint64_t t1 = now_ns();
    hle_screen_present();
    g_draw_sum += t1 - t0, g_show_sum += now_ns() - t1;
    /* Rolled back, but for the timer's count (another thread counts it) and the
     * cache of turned tiles' table: its pixels are not in .data, and stay. */
    uint32_t nodes = 0;
    for (uint32_t n = MEM32(CACHE_TAIL); n && nodes < CACHE_MAX; n = MEM32(n + 4)) nodes++;
    const uint32_t kept[][2] = { { TIMER_VA, TIMER_VA + 4 }, { CACHE_HEAD, CACHE_HEAD + 4 }, { CACHE_TAB, CACHE_TAIL + 4 },
                                 { CACHE_NODE, CACHE_NODE + 16 * nodes } };
    const uint32_t nkept = sizeof kept / sizeof *kept;
    uint32_t at = DATA_LO;
    for (uint32_t k = 0; k <= nkept; k++) {
        uint32_t end = k < nkept ? kept[k][0] : DATA_HI;
        memcpy(&MEM8(at), g_snap + (at - DATA_LO), end - at);
        if (k < nkept) at = kept[k][1];
    }
    if (g_check) {
        const uint32_t *a = (const uint32_t *)g_snap, *b = (const uint32_t *)&MEM8(DATA_LO);
        size_t bad = 0;
        for (uint32_t i = 0, k = 0; i < (DATA_HI - DATA_LO) / 4; i++) {
            uint32_t va = DATA_LO + 4 * i;
            while (k < nkept && va >= kept[k][1]) k++;
            if ((k == nkept || va < kept[k][0]) && a[i] != b[i]) bad++;
        }
        if (bad) g_check_bad++, fprintf(stderr, "[fps] check: %zu words of .data differ after a frame of ours\n", bad);
        int wrong = cache_wrong();
        if (wrong && g_cache_bad++ < 5) fprintf(stderr, "[fps] check: %d of the turned tiles cached are not the tiles they stand for\n", wrong);
    }
    g_extras++;
}

/* The frame limiter (gta_frame_wait): until the timer has ticked `ticks`
 * times, frames of ours at the chosen rate. 1 when it waited, 0 to leave it. */
int gta1_fps_wait(uint32_t ticks) {
    if (g_gta1_fps <= 30 || !gta1_present_on() || !g_have_cur) return 0;
    uint64_t period = FRAME_NS * ticks / 3u, step = 1000000000ull / (uint64_t)g_gta1_fps;
    uint64_t t0 = g_tick_ns;
    int shown = 0;
    g_frames++;
    for (uint64_t k = 0;;) {
        uint64_t now = now_ns(), due = t0 + k * step;
        if (shown && MEM32(TIMER_VA) >= ticks) break;
        if (now + 200000 >= due) {
            if (shown && now > due + step) { k = (now - t0) / step; continue; }   /* late: the frames missed are dropped */
            /* when it is shown: the frames' times smoothed, the screen's being
             * even and the draw's start not; what is drawn when stays as it is */
            uint64_t dt = now - g_show_now;
            g_show_now = now;
            if (dt > 3 * step) g_show_ns = now, g_show_dt = step;   /* the first, or a stop */
            else {
                g_show_dt += ((int64_t)dt - (int64_t)g_show_dt) / 64;
                g_show_ns += g_show_dt;
                g_show_ns += (int64_t)(now - g_show_ns) / 8;
            }
            float a = (float)((int64_t)(g_show_ns - t0) - (int64_t)LAG_NS) / (float)period;
            extra(a > 1 ? 1 : a < -1 ? -1 : a);
            shown = 1, k++;
            continue;
        }
        hle_block_begin();                               /* the timer's thread runs guest code: let it */
        uint64_t wait = due - now - 200000;
        struct timespec ts = { 0, (long)(wait < 250000 ? wait : 250000) };
        nanosleep(&ts, NULL);
        hle_block_end();
    }
    uint64_t now = now_ns();
    if (now - g_report_ns >= 5000000000ull) {
        if (g_report_ns)
            fprintf(stderr, "[fps] %.1f frames a second shown over %.1f steps (a frame: %.1f ms drawn, %.1f ms presenting); %llu objects blended%s\n",
                    (double)g_extras * 1e9 / (double)(now - g_report_ns), (double)g_frames * 1e9 / (double)(now - g_report_ns),
                    g_extras ? (double)g_draw_sum / 1e6 / (double)g_extras : 0, g_extras ? (double)g_show_sum / 1e6 / (double)g_extras : 0,
                    (unsigned long long)g_blended, g_check ? (g_check_bad || g_cache_bad ? ", check: DIFFERENCES" : ", check: .data as before") : "");
        g_report_ns = now, g_extras = g_frames = g_blended = g_draw_sum = g_show_sum = 0;
    }
    return 1;
}

void gta1_fps_start(void) {
    extern int (*gta_frame_extra)(uint32_t);
    g_check = getenv("GTA1_FPS_CHECK") != NULL;
    gta_frame_extra = gta1_fps_wait;
}
