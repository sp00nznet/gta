/*
 * gta2_fps.c - GTA2 at 60 or 120 frames a second, its logic at 30 (--fps).
 *
 * GTA2 ticks every 33 ms of timeGetTime and draws at most one frame per tick
 * (sub_00462A30: a tick when due, else a draw if a tick is undrawn, else
 * input). Its logic has no time delta: running it faster runs the game faster.
 * So the tick is left alone, and between two ticks the loop draws extra
 * frames (sub_00461960, the game's own draw and flip) showing the world
 * between the last two ticks: the render camera (+0x98, +0x9C, +0xA0) and
 * each sprite's position (+0x14, +0x18, +0x1C, read by sub_004BE060) and
 * rotation (+0x00, Ang16: 1440 a turn, the short way round) are set
 * to the blend for the draw and put back right after it, so the tick never
 * sees them. Every draw is blended, the tick's own included, so the picture
 * moves evenly, a tick behind the logic at most. Sprite frames, the HUD,
 * timers and lighting stay per tick. A jump of three blocks or more
 * (respawn, teleport, a new camera) is not blended.
 *
 * The approach is the one GTA 2 Recompiled describes and uses
 * (docs/re/framerate.md, src/gta2_framerate.c; MIT, almost-drowned-rat,
 * f0dbee9): this host's code, on this lift's hooks (tools/patch_gen_gta2.py).
 * With the option the scheduler accumulates its deadline (the game's own
 * catch-up mode) so that a late frame never delays a tick. Off (30, the
 * default) nothing here runs. tools/compare_gta2_replay.py on two replay-walk
 * sessions, with and without, checks that every tick's state is the same.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdlib.h>
#include "win32hle.h"
#include "gta2_fps_angle.h"

int g_gta2_fps = 30;                                 /* --fps 30 | 60 | 120 */

#define GAME_VA      0x005EB4FCu
#define NEXT_TICK_VA 0x00662748u                     /* the scheduler's deadline (timeGetTime ms) */
#define UNDRAWN_VA   0x00662740u                     /* ticks since the last draw */
#define CATCHUP_VA   0x00673598u                     /* registry min_frame_rate: accumulate the deadline */
#define NETWORK_VA   0x00673E2Cu
#define TICK_NS      33000000ull
#define JUMP         (3 << 14)                       /* three blocks, 18.14 */

static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }

static uint64_t g_tick_ns, g_last_draw_ns;
static uint32_t g_tick_id, g_draw_id, g_extras_in_tick;
static uint32_t g_step_next, g_step_undrawn;         /* the step's entry state */
static float g_alpha = 1.0f;
static int g_lerp;
static uint64_t g_extra, g_draws, g_report_ns;
static uint64_t g_spr_draw, g_spr_tick_sum, g_spr_extra_sum;   /* sprites drawn: this frame, per kind */
static int g_in_extra;
static int32_t g_shown_cam[2];                       /* the camera the last frame showed */
static double g_step_sum, g_step_max, g_tick_step_sum;
static uint64_t g_step_n, g_tick_step_n;

static int32_t lerp(int32_t a, int32_t b, float t) { return a + (int32_t)((float)(b - a) * t); }
static int jumped(const int32_t *a, const int32_t *b) {
    for (int i = 0; i < 2; i++) { int32_t d = b[i] - a[i]; if (d > JUMP || d < -JUMP) return 1; }
    return 0;
}

/* ---- the render camera: game->cur_player (+0x1C) + 0x14C ---- */
static uint32_t g_cam, g_cam_used;
static int32_t g_cam_prev[3], g_cam_cur[3], g_cam_saved[3];
static int g_cam_ok;
static uint32_t render_cam(void) {
    uint32_t game = MEM32(GAME_VA), player = game ? MEM32(game + 0x1C) : 0;
    return player ? player + 0x14C : 0;
}
static void after_tick(void) {
    g_tick_ns = now_ns(), g_tick_id++, g_extras_in_tick = 0;
    uint32_t cam = render_cam();
    if (!cam) { g_cam_ok = 0; return; }
    int32_t now[3] = { (int32_t)MEM32(cam + 0x98), (int32_t)MEM32(cam + 0x9C), (int32_t)MEM32(cam + 0xA0) };
    g_cam_ok = cam == g_cam;
    if (g_cam_ok) {
        double dx = (double)(now[0] - g_cam_cur[0]), dy = (double)(now[1] - g_cam_cur[1]);
        double d = __builtin_sqrt(dx * dx + dy * dy) / 16384.0;
        if (d > 0 && d < 1.0) g_tick_step_sum += d, g_tick_step_n++;
    }
    memcpy(g_cam_prev, g_cam_ok ? g_cam_cur : now, sizeof now);
    memcpy(g_cam_cur, now, sizeof now);
    g_cam = cam;
}

/* ---- sprites: pointer -> its last two ticks' positions (pools reuse objects:
 * an entry not seen in the tick before has no history and is not blended) ---- */
#define SLOTS 8192
typedef struct { uint32_t ptr, tick, draw; int32_t prev[3], cur[3]; uint16_t aprev, acur; } slot_t;
static slot_t g_slots[SLOTS];
static slot_t *slot_of(uint32_t p) {
    uint32_t h = (p * 2654435761u) >> 19;
    for (int i = 0; i < 32; i++) {
        slot_t *s = &g_slots[(h + (uint32_t)i) & (SLOTS - 1)];
        if (s->ptr == p) return s;
        if (!s->ptr || g_tick_id - s->tick > 2) { memset(s, 0, sizeof *s); s->ptr = p; return s; }
    }
    return NULL;
}
#define SAVED 8192
static struct { uint32_t spr; int32_t v[3]; uint16_t angle; } g_saved[SAVED];
static int g_nsaved;

/* The top of sub_004BE060 (thiscall, the sprite in ecx). */
void gta2_fps_sprite(void) {
    if (g_gta2_fps <= 30) return;
    uint32_t spr = g_ecx;
    if (!spr) return;
    slot_t *s = slot_of(spr);
    if (!s || (g_lerp && s->draw == g_draw_id)) return;  /* drawn already in this frame: as it is now */
    int32_t now[3] = { (int32_t)MEM32(spr + 0x14), (int32_t)MEM32(spr + 0x18), (int32_t)MEM32(spr + 0x1C) };
    uint16_t angle = MEM16(spr);                         /* Ang16: 1440 a turn (wrapped at 0x00401C19) */
    if (s->tick != g_tick_id) {                          /* first sight in this tick: the tick's position */
        if (s->tick && s->tick == g_tick_id - 1) memcpy(s->prev, s->cur, sizeof now), s->aprev = s->acur;
        else memcpy(s->prev, now, sizeof now), s->aprev = angle;
        memcpy(s->cur, now, sizeof now), s->acur = angle;
        s->tick = g_tick_id;
    }
    s->draw = g_draw_id;
    g_spr_draw++;
    if (!g_lerp || g_alpha >= 1.0f || jumped(s->prev, s->cur) || g_nsaved == SAVED) return;
    if (memcmp(now, s->cur, sizeof now) || angle != s->acur) return;   /* changed since the tick: not ours */
    g_saved[g_nsaved].spr = spr, memcpy(g_saved[g_nsaved].v, now, sizeof now), g_saved[g_nsaved].angle = angle;
    g_nsaved++;
    for (int i = 0; i < 3; i++) MEM32(spr + 0x14 + 4 * (uint32_t)i) = (uint32_t)lerp(s->prev[i], s->cur[i], g_alpha);
    /* The rotation the short way round; a quarter turn or more in one tick
     * is a cut (a respawn, a new sprite in an old slot), not blended. */
    int a = s->acur != s->aprev ? gta2_fps_blend_angle(s->aprev, s->acur, g_alpha) : -1;
    if (a >= 0) {
        MEM16(spr) = (uint16_t)a;
        static int trace = -1, n;
        if (trace < 0) trace = getenv("GTA2_FPS_ANGLE_TRACE") != NULL;
        if (trace && n < 60)
            n++, fprintf(stderr, "[fps-angle] tick %u %s sprite %08X %u -> %u, alpha %.2f: drawn %u\n",
                         MEM16(0x005E5BF8u), g_in_extra ? "extra" : "tick ", spr, s->aprev, s->acur, g_alpha, MEM16(spr));
    }
}

/* The sprite gta2_fps_sprite moved for this draw: its place (+0x14, Q14)
 * and angle (+0x00) as the tick left them, which it puts back after the
 * draw. 1, else 0 (not moved: what it holds is the tick's). The sprite's
 * world corners ([[spr+4]+0x0C]) stay the tick's; the 3D view carries them
 * along (v3d_spr_follow). Read only. */
int gta2_fps_sprite_tick(uint32_t spr, int32_t pos[3], uint16_t *angle) {
    if (!g_lerp) return 0;
    for (int i = g_nsaved - 1; i >= 0; i--)          /* the sprite being drawn is the last one moved */
        if (g_saved[i].spr == spr) {
            for (int k = 0; k < 3; k++) pos[k] = g_saved[i].v[k];
            *angle = g_saved[i].angle;
            return 1;
        }
    return 0;
}

/* This draw's blend, 0..1 from the tick before the last to the last (1
 * without --fps): GTA2 in 3D's camera runs on the same time as the sprites. */
float gta2_fps_alpha(void) { return g_alpha; }

/* The top of sub_00461960, the draw: the blend for this frame. */
void gta2_fps_draw_begin(void) {
    if (g_gta2_fps <= 30) return;
    g_draw_id++, g_draws++;
    g_spr_draw = 0;
    g_nsaved = 0, g_cam_used = 0, g_lerp = 0, g_alpha = 1.0f;
    if (!g_tick_ns) return;
    float a = (float)(now_ns() - g_tick_ns) / (float)TICK_NS;
    g_alpha = a < 0 ? 0 : a > 1 ? 1 : a;
    g_lerp = 1;
    uint32_t cam = render_cam();
    if (g_cam_ok && cam == g_cam && !jumped(g_cam_prev, g_cam_cur)) {
        for (int i = 0; i < 3; i++) {
            g_cam_saved[i] = (int32_t)MEM32(cam + 0x98 + 4 * (uint32_t)i);
            MEM32(cam + 0x98 + 4 * (uint32_t)i) = (uint32_t)lerp(g_cam_prev[i], g_cam_cur[i], g_alpha);
        }
        g_cam_used = cam;
    }
    if (cam) {                                           /* how far the shown camera moved since the last frame */
        int32_t x = (int32_t)MEM32(cam + 0x98), y = (int32_t)MEM32(cam + 0x9C);
        double d = ((double)(x - g_shown_cam[0]) * (x - g_shown_cam[0]) + (double)(y - g_shown_cam[1]) * (y - g_shown_cam[1]));
        d = d > 0 ? __builtin_sqrt(d) / 16384.0 : 0;
        if (d > 0 && d < 1.0) { g_step_sum += d, g_step_n++; if (d > g_step_max) g_step_max = d; }
        g_shown_cam[0] = x, g_shown_cam[1] = y;
        static int trace = -1, n;
        if (trace < 0) trace = getenv("GTA2_FPS_TRACE") ? atoi(getenv("GTA2_FPS_TRACE")) : 0;
        if (trace && MEM16(0x005E5BF8u) >= (unsigned)trace && n < 48)
            n++, fprintf(stderr, "[fps-trace] tick %u %s alpha %.3f cam %d %d used %d\n", MEM16(0x005E5BF8u),
                         g_in_extra ? "extra" : "tick ", g_alpha, x, y, g_cam_used != 0);
    }
}
/* After a draw: every blended value back to the tick's. */
static void draw_end(void) {
    for (int i = g_nsaved - 1; i >= 0; i--)
    {
        for (int k = 0; k < 3; k++) MEM32(g_saved[i].spr + 0x14 + 4 * (uint32_t)k) = (uint32_t)g_saved[i].v[k];
        MEM16(g_saved[i].spr) = g_saved[i].angle;
    }
    g_nsaved = 0;
    if (g_cam_used)
        for (int i = 0; i < 3; i++) MEM32(g_cam_used + 0x98 + 4 * (uint32_t)i) = (uint32_t)g_cam_saved[i];
    g_cam_used = 0, g_lerp = 0;
    g_last_draw_ns = now_ns();
    if (g_in_extra) g_spr_extra_sum += g_spr_draw; else g_spr_tick_sum += g_spr_draw;
    g_spr_draw = 0;
}

/* The top of sub_00462A30, one loop step. */
void gta2_fps_step_begin(void) {
    if (g_gta2_fps <= 30) return;
    g_step_next = MEM32(NEXT_TICK_VA), g_step_undrawn = MEM8(UNDRAWN_VA);
    if (MEM32(GAME_VA) && !MEM32(NETWORK_VA)) MEM8(CATCHUP_VA) = 1;   /* a late frame must not delay the tick */
}

/* Where the step's branches meet (0x00462B67): a tick snapshots, a draw is
 * put back, and a step that did neither may draw an extra frame or rest. */
void gta2_fps_step_end(void) {
    if (g_gta2_fps <= 30 || !MEM32(GAME_VA) || MEM32(NETWORK_VA)) return;
    int ticked = MEM32(NEXT_TICK_VA) != g_step_next;
    int drew = !ticked && g_step_undrawn && !MEM8(UNDRAWN_VA);
    if (ticked) { after_tick(); return; }
    if (drew) { draw_end(); return; }
    if (MEM8(UNDRAWN_VA) || !g_tick_ns) return;          /* a tick waits for its draw */
    /* The tick's own draw comes right after it; the extra frames at even
     * points through the tick: 60 one at its middle, 120 three at quarters. */
    uint64_t now = now_ns(), per_tick = (uint64_t)g_gta2_fps / 30, slot = TICK_NS / per_tick;
    uint64_t due = g_tick_ns + (uint64_t)(g_extras_in_tick + 1) * slot, next_tick = g_tick_ns + TICK_NS;
    if (g_extras_in_tick + 1 < per_tick && now + 2000000ull < next_tick && now >= due) {
        uint32_t r[8] = { g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi };
        g_in_extra = 1;
        hle_call_guest(0x00461960u, 0, NULL);            /* the game's draw and flip, blended */
        g_eax = r[0], g_ecx = r[1], g_edx = r[2], g_ebx = r[3], g_esp = r[4], g_ebp = r[5], g_esi = r[6], g_edi = r[7];
        draw_end();                                      /* counts this frame as extra */
        g_in_extra = 0;
        g_extra++, g_extras_in_tick++;
    } else {                                             /* rest to the next frame or tick, not a spin */
        uint64_t until = g_extras_in_tick + 1 < per_tick && due < next_tick ? due : next_tick;
        if (until > now + 1500000ull) {
            struct timespec ts = { 0, (long)(until - now - 1000000ull) };
            hle_block_begin();
            nanosleep(&ts, NULL);
            hle_block_end();
        }
    }
    if (now - g_report_ns >= 5000000000ull) {
        uint64_t tick_draws = g_draws - g_extra;
        if (g_report_ns) fprintf(stderr, "[fps] target %d: %llu draws, %llu of them extra, in %u ticks; "
                                 "sprites a frame %.1f on ticks, %.1f extra; camera moving: %.4f blocks a tick, %.4f a frame (max %.4f)\n", g_gta2_fps,
                                 (unsigned long long)g_draws, (unsigned long long)g_extra, g_tick_id,
                                 tick_draws ? (double)g_spr_tick_sum / (double)tick_draws : 0.0,
                                 g_extra ? (double)g_spr_extra_sum / (double)g_extra : 0.0,
                                 g_tick_step_n ? g_tick_step_sum / (double)g_tick_step_n : 0.0,
                                 g_step_n ? g_step_sum / (double)g_step_n : 0.0, g_step_max);
        g_step_sum = g_step_max = g_tick_step_sum = 0, g_step_n = g_tick_step_n = 0;
        g_report_ns = now, g_draws = g_extra = 0, g_spr_tick_sum = g_spr_extra_sum = 0;
    }
}

