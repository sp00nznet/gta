/* gta2_present_pick_test.c - the presenter's choice of frame at 60 and 120
 * frames a second (src/macos/gta2_present_pick.h): every flipped frame drawn
 * once, in order, a flip late; never one twice while a newer one waits.
 *
 * A model of d3d_metal.m's ring: frames flip at uneven times (as GTA2's tick
 * draws and the blended ones between ticks come), each done on the GPU some
 * milliseconds later, and the presenter draws right after each flip. The old
 * rule ("the one before while the newest is still on the GPU") is modelled
 * too, to show that the check finds what it caused: frames drawn twice. */
#include <stdio.h>
#include <stdlib.h>
#include "gta2_present_pick.h"

#define N 4000

static unsigned rng = 12345;
static unsigned rnd(unsigned m) { rng = rng * 1103515245u + 12345u; return (rng >> 16) % m; }

/* The old rule, as it was: the newest unless it is not done and the one before is. */
static int old_pick_prev(int prev_ok, int newest_done, int prev_done) { return prev_ok && !newest_done && prev_done; }

/* Runs N flips, with a pause (repaints, no flip) from flip PAUSE_AT for PAUSE_N repaints; shown[] the frame drawn at
 * each present. Returns how many draws repeated the frame drawn before while frames kept flipping (a repaint's own
 * repeat of a standing frame is no fault). */
#define PAUSE_AT 2000
#define PAUSE_N 20
static int run(int use_old, int *shown, int *nshown, int *max_lag, int *dropped, int *paused_last) {
    static double flip_t[N], done_t[N];
    static int drawn[N];
    double t = 0;
    for (int k = 0; k < N; k++) {
        t += (k % 2) ? 8.0 : 25.0;                       /* the tick's draw, then an extra 8 ms later (a2-camlog's pattern) */
        t += (double)rnd(30) / 10.0;                     /* and some jitter */
        if (k == PAUSE_AT) t += 300.0 * PAUSE_N;
        flip_t[k] = t;
        done_t[k] = t + 1.0 + (double)rnd(120) / 10.0;   /* the GPU: 1 to 13 ms after the flip */
        drawn[k] = 0;
    }
    int repeats = 0, last = -1, n = 0;
    *max_lag = 0, *dropped = 0, *paused_last = 1;
    for (int k = 0; k < N; k++) {
        if (k == PAUSE_AT)                               /* the game stands: repaints of what was flipped last */
            for (int r = 0; r < PAUSE_N; r++) {
                double now = flip_t[k - 1] + 300.0 * (r + 1);
                int i = k - 1, p = k - 2;
                int pick = use_old ? old_pick_prev(1, done_t[i] <= now, done_t[p] <= now) : gta2_present_pick_prev(0, 0, 1);
                int s = pick ? p : i;
                drawn[s] = 1, shown[n++] = s, last = s;
                if (s != k - 1) *paused_last = 0;
            }
        double now = flip_t[k] + 0.2;                    /* the presenter draws right after the flip */
        int i = k, p = k - 1, prev_ok = p >= 0;
        int pick = use_old ? old_pick_prev(prev_ok, done_t[i] <= now, prev_ok && done_t[p] <= now)
                           : gta2_present_pick_prev(0, 1, prev_ok);
        int s = pick ? p : i;                            /* (not done: the presenter waits for it) */
        drawn[s] = 1, shown[n++] = s;
        /* the flip after the first frame and the one after the pause show the standing frame once more: the step into
         * the frame of latency (the first frame and a repaint draw the newest) */
        if (s == last && k != 1 && k != PAUSE_AT) repeats++;
        if (k - s > *max_lag) *max_lag = k - s;
        last = s;
    }
    *nshown = n;
    for (int k = 0; k < N - 1; k++) if (!drawn[k]) (*dropped)++;
    return repeats;
}

int main(void) {
    static int shown[N + PAUSE_N];
    int fails = 0, n, lag, dropped, paused_last;

    int rep = run(0, shown, &n, &lag, &dropped, &paused_last);
    for (int k = 1; k < n; k++)
        if (shown[k] < shown[k - 1]) { fprintf(stderr, "frame %d drawn after %d: not in order\n", shown[k], shown[k - 1]); fails++; break; }
    if (rep) fprintf(stderr, "%d frames drawn twice while flipping\n", rep), fails++;
    if (dropped) fprintf(stderr, "%d frames never drawn\n", dropped), fails++;
    if (lag != 1) fprintf(stderr, "frames drawn up to %d flips late, not a steady 1\n", lag), fails++;
    if (!paused_last) fprintf(stderr, "a paused game's repaints did not show its last frame\n"), fails++;
    printf("new rule: %d repeats, %d dropped, %d flip late, paused shows the last frame: %s\n", rep, dropped, lag,
           paused_last ? "yes" : "no");

    int old_rep = run(1, shown, &n, &lag, &dropped, &paused_last);
    printf("old rule: %d repeats, %d dropped (the model finds them)\n", old_rep, dropped);
    if (!old_rep || !dropped) fprintf(stderr, "the model does not show the old rule's repeats\n"), fails++;

    /* 30 frames a second: always the newest. A repaint: the newest. No frame before (the first, a new size): the newest. */
    if (gta2_present_pick_prev(1, 1, 1)) fprintf(stderr, "wait_latest drew the one before\n"), fails++;
    if (gta2_present_pick_prev(0, 0, 1)) fprintf(stderr, "a repaint drew the one before\n"), fails++;
    if (gta2_present_pick_prev(0, 1, 0)) fprintf(stderr, "drew a frame before that is not there\n"), fails++;

    if (fails) { fprintf(stderr, "gta2_present_pick: %d failures\n", fails); return 1; }
    printf("gta2_present_pick: ok\n");
    return 0;
}
