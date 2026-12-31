/* gta2_controls3d_test.c: GTA III controls for GTA2's 3D view, the translator (pure C).
 *
 * The test keeps a model of the game: its key state, fed by the changes c3
 * returns and by the keys c3_key lets through, and GTA2's turn. In world tick
 * t the decision K(t) is made, the heading moves by the step of the last
 * tick's keys (its ramp: c3_step of the ticks held), UP walks 1/16 block along
 * the heading, and then the game reads its keys for the next tick. GTA2 reads
 * one keyboard event a tick (Task 1, C18): the model runs both ways, one event
 * a tick and every event at once, and the rules must hold in both. Run under
 * ASan and UBSan by CMake. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gta2_controls3d.h"
#include "gta2_view3d_cam.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { if (fails < 40) { fprintf(stderr, "FAIL %s:%d ", __func__, __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } fails++; } } while (0)
static const float PI = 3.14159265358979f;
static const float UNIT = 2 * 3.14159265358979f / 1440;   /* one Ang16 step, as radians */
enum { LR = C3_LEFT | C3_RIGHT };

static int wrap(int e) { e %= 1440; if (e < 0) e += 1440; return e > 720 ? e - 1440 : e; }   /* (-720, 720] */
static int opposite(unsigned k) { return (k & (C3_UP | C3_DOWN)) == (C3_UP | C3_DOWN) || (k & LR) == LR; }

/* ---- the game ---- */
typedef struct {
    unsigned keys;           /* the game's keys once every event sent so far is read */
    unsigned now;            /* the keys read so far */
    unsigned mask;           /* the last tick's keys: this tick's motion */
    c3_key_t q[64]; int qn;  /* events not read yet */
    int one;                 /* 1: one event read a tick (GTA2); 0: all of them */
    int run; unsigned run_key;
    int a; double x, y;
} game_t;

static void g_init(game_t *g, int a, int one) { memset(g, 0, sizeof *g); g->a = a; g->one = one; }

static void g_push(game_t *g, unsigned ctrl, int down) {
    if (g->qn == 64) { CHECK(0, "event queue full"); return; }
    g->q[g->qn].ctrl = (uint8_t)ctrl; g->q[g->qn].down = (uint8_t)down; g->qn++;
    g->keys = down ? g->keys | ctrl : g->keys & ~ctrl;
}

/* c3's changes, checked against the game's keys before they are queued:
 * one change a control, ups first, no down for a key down, no up for a key
 * up or for one `others` (another source) still holds. */
static void g_send(game_t *g, const c3_key_t *out, int n, unsigned others, const char *what) {
    unsigned seen = 0; int downs = 0;
    CHECK(n >= 0 && n <= 8, "%s: %d changes", what, n);
    for (int i = 0; i < n && i < 8; i++) {
        unsigned k = out[i].ctrl;
        CHECK(k == C3_UP || k == C3_DOWN || k == C3_LEFT || k == C3_RIGHT, "%s: control %u", what, k);
        CHECK(!(seen & k), "%s: control %u changed twice in one call", what, k);
        seen |= k;
        if (out[i].down) {
            CHECK(!(g->keys & k), "%s: a down for %u, which the game has down", what, k);
            downs = 1;
        } else {
            CHECK(!downs, "%s: an up after a down", what);
            CHECK(g->keys & k, "%s: an up for %u, which the game has up", what, k);
            CHECK(!(others & k), "%s: an up for %u, which another source holds", what, k);
        }
        g_push(g, k, out[i].down);
    }
    CHECK(!opposite(g->keys), "%s: the game's keys %#x", what, g->keys);
}

/* one world tick after the decision: the last tick's keys move the ped, then the game reads */
static void g_tick(game_t *g) {
    unsigned turn = g->mask & LR;
    g->run = turn ? (turn == g->run_key ? g->run + 1 : 1) : 0;
    g->run_key = turn;
    int s = c3_step(g->run);
    g->a = ((g->a + (turn == C3_LEFT ? s : turn == C3_RIGHT ? -s : 0)) % 1440 + 1440) % 1440;
    if (g->mask & C3_UP) {
        double r = g->a * (2 * 3.14159265358979 / 1440);
        g->x += sin(r) / 16; g->y += cos(r) / 16;   /* Ang16 a faces (sin a, cos a) */
    }
    int n = g->one ? (g->qn > 0) : g->qn;
    for (int i = 0; i < n; i++) {
        g->now = g->q[i].down ? g->now | g->q[i].ctrl : g->now & ~(unsigned)g->q[i].ctrl;
        CHECK(!opposite(g->now), "the game read %#x", g->now);
    }
    memmove(g->q, g->q + n, (size_t)(g->qn - n) * sizeof g->q[0]);
    g->qn -= n;
    g->mask = g->now;
}

/* the heading after this tick's motion, as the game will move it */
static int g_next_a(const game_t *g) {
    unsigned turn = g->mask & LR;
    int run = turn ? (turn == g->run_key ? g->run + 1 : 1) : 0, s = c3_step(run);
    return ((g->a + (turn == C3_LEFT ? s : turn == C3_RIGHT ? -s : 0)) % 1440 + 1440) % 1440;
}

/* C19: while acting, every up a tick needs but at most one down, and no down with an up. */
static void check_acting_shape(const c3_key_t *out, int n) {
    int ups = 0, downs = 0;
    for (int i = 0; i < n; i++) { if (out[i].down) downs++; else ups++; }
    CHECK(downs <= 1 && !(downs && ups), "acting: %d ups and %d downs in one tick", ups, downs);
}

static int tick(c3_t *c, game_t *g, int may_act, float yaw) {
    c3_key_t out[8];
    int n = c3_tick(c, may_act, (uint16_t)g->a, yaw, out);
    if (may_act) check_acting_shape(out, n);
    g_send(g, out, n, may_act ? 0 : c->phys | c->pad_keys, may_act ? "tick" : "tick off");
    g_tick(g);
    return n;
}

static int hand(c3_t *c, game_t *g, unsigned dir, unsigned ctrl, int down) {
    int took = c3_key(c, dir, ctrl, down);
    if (!took && ctrl) g_push(g, ctrl, down);   /* the key reaches the game */
    return took;
}

static int pad(c3_t *c, game_t *g, int lx, int ly, unsigned dpad) {
    c3_key_t out[8];
    int n = c3_pad(c, (int16_t)lx, (int16_t)ly, dpad, out);
    if (c->active) CHECK(n == 0, "pad: %d changes while active", n);
    g_send(g, out, n, c->phys | c->pad_keys, "pad");
    return n;
}

static int steps_to(int d) {   /* the least number of ramp steps whose sum reaches d */
    int n = 0, sum = 0;
    while (sum < d) sum += c3_step(++n);
    return n;
}

static unsigned lcg = 12345;
static int jitter(void) { lcg = lcg * 1103515245u + 12345u; return (int)((lcg >> 16) % 3) - 1; }

/* ---- the tests ---- */
static void test_step(void) {
    static const int want[6] = { 0, 20, 40, 48, 48, 48 };
    for (int r = 0; r < 6; r++) CHECK(c3_step(r) == want[r], "c3_step(%d) %d", r, c3_step(r));
    CHECK(c3_step(-1) == 0 && c3_step(1000) == 48, "the ends");
}

static void test_intent(void) {
    static const struct { unsigned b; float ang; } dirs[8] = {
        { C3_UP, 0 }, { C3_UP | C3_RIGHT, 0.25f }, { C3_RIGHT, 0.5f }, { C3_DOWN | C3_RIGHT, 0.75f },
        { C3_DOWN, 1 }, { C3_DOWN | C3_LEFT, -0.75f }, { C3_LEFT, -0.5f }, { C3_UP | C3_LEFT, -0.25f } };
    for (int src = 0; src < 3; src++)
        for (int i = 0; i < 8; i++) {
            c3_t c = { 0 };
            float ang = 99;
            if (src == 0) c.keys = dirs[i].b; else if (src == 1) c.dpad = dirs[i].b; else c.script = dirs[i].b;
            CHECK(c3_intent(&c, &ang) == 1 && fabsf(ang - dirs[i].ang * PI) < 1e-5f, "source %d dir %#x: %g", src, dirs[i].b, ang);
        }
    c3_t c = { 0 };
    float ang = 0;
    CHECK(c3_intent(&c, &ang) == 0, "nothing held");
    c.keys = C3_UP; c.script = C3_DOWN;
    CHECK(c3_intent(&c, &ang) == 0, "up with down gives none");
    c.dpad = C3_LEFT | C3_RIGHT;
    CHECK(c3_intent(&c, &ang) == 0, "all four give none");
    c.dpad = C3_LEFT;
    CHECK(c3_intent(&c, &ang) == 1 && fabsf(ang + PI / 2) < 1e-5f, "up and down cancel, left stays: %g", ang);

    /* the stick wins, and switches on at C3_STICK_ON (7500) and off below C3_STICK_OFF (5000), along a diagonal (up-right) */
    c3_key_t out[8];
    memset(&c, 0, sizeof c);
    c.keys = C3_LEFT;
    c3_pad(&c, 5303, -5303, 0, out);   /* 7499.6 */
    CHECK(!c.stick_on && c3_intent(&c, &ang) == 1 && fabsf(ang + PI / 2) < 1e-5f, "below C3_STICK_ON the keys: %g", ang);
    c3_pad(&c, 5304, -5304, 0, out);   /* 7501.0 */
    CHECK(c.stick_on && c3_intent(&c, &ang) == 1 && fabsf(ang - PI / 4) < 1e-4f, "the stick wins: %g", ang);
    c3_pad(&c, 3536, -3536, 0, out);   /* 5000.7 */
    CHECK(c.stick_on && c3_intent(&c, &ang) == 1 && fabsf(ang - PI / 4) < 1e-4f, "still on at C3_STICK_OFF: %g", ang);
    c3_pad(&c, 3535, -3535, 0, out);   /* 4999.2 */
    CHECK(!c.stick_on && c3_intent(&c, &ang) == 1 && fabsf(ang + PI / 2) < 1e-5f, "off below C3_STICK_OFF: %g", ang);
    c3_pad(&c, 0, 20000, 0, out);
    CHECK(c3_intent(&c, &ang) == 1 && fabsf(fabsf(ang) - PI) < 1e-5f, "the stick down: %g", ang);
}

/* From every heading to every heading (steps of 5), asked for by the tick script's up. */
static void test_reach_every_heading(void) {
    for (int one = 0; one < 2; one++)
        for (int a0 = 0; a0 < 1440; a0 += 5)
            for (int r = 0; r < 1440; r += 5) {
                c3_t c = { 0 };
                game_t g;
                g_init(&g, a0, one);
                c.script = C3_UP;
                float yaw = v3d_heading_of_ang16((uint16_t)r);
                int e0 = abs(wrap(r - a0)), k = e0 > C3_SETTLE ? steps_to(e0 - C3_SETTLE) : 0;
                unsigned side = 0;
                int released = 0, before = fails;
                for (int t = 0; t <= k + 12 && fails == before; t++) {
                    tick(&c, &g, 1, yaw);
                    unsigned turn = g.keys & LR;
                    CHECK(!(g.keys & C3_DOWN), "one %d a0 %d req %d tick %d: DOWN", one, a0, r, t);
                    CHECK(!turn || !side || turn == side, "one %d a0 %d req %d tick %d: the turn key flipped side", one, a0, r, t);
                    CHECK(!(released && turn), "one %d a0 %d req %d tick %d: a turn key after the release", one, a0, r, t);
                    if (turn) side = turn; else if (side) released = 1;
                    if (t >= k + 2)
                        CHECK(abs(wrap(r - g.a)) <= C3_SETTLE, "one %d a0 %d req %d: |e| %d at tick %d (k %d)",
                              one, a0, r, abs(wrap(r - g.a)), t, k);
                }
            }
}

/* Asked for the heading behind it, with the camera trembling a unit: one side, settled. */
static void test_half_turn_one_side(void) {
    int k = steps_to(720 - C3_SETTLE);
    for (int one = 0; one < 2; one++)
        for (int a0 = 0; a0 < 1440; a0 += 3) {
            c3_t c = { 0 };
            game_t g;
            g_init(&g, a0, one);
            c.script = C3_UP;
            int r = (a0 + 720) % 1440, before = fails;
            float base = v3d_heading_of_ang16((uint16_t)r);
            unsigned side = 0;
            for (int t = 0; t < k + 40 && fails == before; t++) {
                tick(&c, &g, 1, base + (float)jitter() * UNIT);
                unsigned turn = g.keys & LR;
                CHECK(!turn || !side || turn == side, "one %d a0 %d tick %d: both sides", one, a0, t);
                if (turn) side = turn;
                if (t >= k + 3)
                    CHECK(abs(wrap(r - g.a)) <= C3_SETTLE + 1, "one %d a0 %d: |e| %d at tick %d", one, a0, abs(wrap(r - g.a)), t);
            }
            CHECK(side, "a0 %d: no turn", a0);
        }
}

/* UP is down exactly in the ticks where the error after this tick's motion is under C3_WALK_MAX. */
static void test_walk_rule(void) {
    int up = 0, not_up = 0;
    for (int one = 0; one < 2; one++)
        for (int a0 = 0; a0 < 1440; a0 += 15)
            for (int r = 0; r < 1440; r += 15) {
                c3_t c = { 0 };
                game_t g;
                g_init(&g, a0, one);
                c.script = C3_UP;
                float yaw = v3d_heading_of_ang16((uint16_t)r);
                for (int t = 0, before = fails; t < 30 && fails == before; t++) {
                    int e = abs(wrap(r - g_next_a(&g)));
                    tick(&c, &g, 1, yaw);
                    int walks = (g.keys & C3_UP) != 0;
                    CHECK(walks == (e < C3_WALK_MAX), "one %d a0 %d req %d tick %d: |e| %d, UP %d", one, a0, r, t, e, walks);
                    if (walks) up++; else not_up++;
                }
            }
    CHECK(up > 1000 && not_up > 1000, "both cases seen: %d %d", up, not_up);
}

/* Turn until UP and LEFT are both held (from a0 asked req), for the tests below. */
static void walk_and_turn(c3_t *c, game_t *g, int a0, int r, int one, float *yaw) {
    memset(c, 0, sizeof *c);
    g_init(g, a0, one);
    c->script = C3_UP;
    *yaw = v3d_heading_of_ang16((uint16_t)r);
    for (int t = 0; t < 40 && g->keys != (C3_UP | C3_LEFT); t++) tick(c, g, 1, *yaw);
    CHECK(g->keys == (C3_UP | C3_LEFT) && g->now == g->keys, "walking and turning left: %#x", g->keys);
}

static void test_intent_zero_releases(void) {
    for (int one = 0; one < 2; one++)
        for (int r = 300; r <= 700; r += 100) {
            c3_t c; game_t g; float yaw;
            c3_key_t out[8];
            walk_and_turn(&c, &g, 0, r, one, &yaw);
            c.script = 0;
            int n = c3_tick(&c, 1, (uint16_t)g.a, yaw, out);
            int ups = 0;
            for (int i = 0; i < n; i++) ups += !out[i].down;
            CHECK(n == 2 && ups == 2, "req %d: %d changes, %d ups", r, n, ups);
            g_send(&g, out, n, 0, "intent gone");
            CHECK(g.keys == 0 && c.held == 0, "req %d: all up: %#x", r, g.keys);
            g_tick(&g);
            g_tick(&g);
            int a2 = g.a;
            for (int t = 0; t < 5; t++) { tick(&c, &g, 1, yaw); CHECK(g.a == a2, "req %d: still turning", r); }
        }
}

static void test_release_on_every_change(void) {
    for (int other = 0; other < 3; other++) {
        c3_t c; game_t g; float yaw;
        walk_and_turn(&c, &g, 0, 500, 1, &yaw);
        if (other == 1) CHECK(hand(&c, &g, C3_DOWN, C3_DOWN, 1) == 1, "the down arrow is taken while active");
        if (other == 2) pad(&c, &g, 0, 0, C3_RIGHT);
        c3_key_t out[8];
        int n = c3_tick(&c, 0, (uint16_t)g.a, yaw, out), ups = 0;
        unsigned want = c.phys | c.pad_keys;
        for (int i = 0; i < n; i++) {
            if (!out[i].down) ups |= out[i].ctrl;
            else CHECK(want & out[i].ctrl, "other %d: %u down, not held", other, out[i].ctrl);
        }
        CHECK(ups == (C3_UP | C3_LEFT), "other %d: ups %#x", other, ups);
        g_send(&g, out, n, want, "released");
        CHECK(g.keys == want && !c.active && !c.held && c.passed == want, "other %d: the game %#x, want %#x", other, g.keys, want);
    }
}

static void test_hand_keys_back(void) {
    for (int wants_up = 0; wants_up < 2; wants_up++) {
        c3_t c = { 0 };
        game_t g;
        g_init(&g, 720, 1);
        CHECK(hand(&c, &g, C3_UP, C3_UP, 1) == 0 && c.passed == C3_UP, "inactive, the arrow passes");
        g_tick(&g);
        /* the hand's up is the intent: away from the camera, at the ped's own heading or behind it */
        float yaw = v3d_heading_of_ang16(wants_up ? 720 : 0);
        c3_key_t out[8];
        int n = c3_tick(&c, 1, (uint16_t)g.a, yaw, out);
        if (wants_up) CHECK(n == 0, "kept, no change: %d", n);
        else CHECK(n == 1 && out[0].ctrl == C3_UP && !out[0].down, "released in the game: %d", n);
        g_send(&g, out, n, 0, "take over");
        g_tick(&g);
        for (int t = 0; t < 8; t++) tick(&c, &g, 1, yaw);
        CHECK(!(g.keys & C3_UP) == !wants_up, "UP %#x", g.keys);
        n = tick(&c, &g, 0, yaw);
        CHECK(g.keys == C3_UP, "control let go: the hand's up is down again: %#x (%d changes)", g.keys, n);
        CHECK(hand(&c, &g, C3_UP, C3_UP, 0) == 0 && g.keys == 0 && c.passed == 0, "and its release passes");
    }
}

static void test_no_double_key(void) {
    c3_t c = { 0 };
    game_t g;
    g_init(&g, 720, 1);
    float yaw = v3d_heading_of_ang16(720);
    /* the hand's up, then the pad's: one down */
    CHECK(hand(&c, &g, C3_UP, C3_UP, 1) == 0, "the hand's up passes");
    CHECK(pad(&c, &g, 0, -20000, 0) == 0, "the pad's up adds nothing");
    /* the translator */
    for (int t = 0; t < 5; t++) tick(&c, &g, 1, yaw);
    CHECK(g.keys == C3_UP && c.held == C3_UP, "the translator holds UP: %#x", g.keys);
    CHECK(hand(&c, &g, C3_UP, C3_UP, 0) == 1, "the hand's release is taken");
    CHECK(pad(&c, &g, 0, -20000, C3_UP) == 0, "the pad changes nothing while active");
    /* off: the pad still holds up */
    tick(&c, &g, 0, yaw);
    CHECK(g.keys == C3_UP && c.passed == C3_UP, "the pad's up stays: %#x", g.keys);
    pad(&c, &g, 0, 0, C3_UP);
    CHECK(g.keys == C3_UP, "the dpad still holds it");
    pad(&c, &g, 0, 0, 0);
    CHECK(g.keys == 0, "nobody holds it: up");
    /* the hand's left and the pad's right: never both */
    CHECK(hand(&c, &g, C3_LEFT, C3_LEFT, 1) == 0, "left passes");
    pad(&c, &g, 20000, 0, 0);
    CHECK(g.keys == C3_LEFT, "the pad's right waits: %#x", g.keys);
    CHECK(hand(&c, &g, C3_LEFT, C3_LEFT, 0) == 0, "left's release passes");
    pad(&c, &g, 20000, 0, 0);
    CHECK(g.keys == C3_RIGHT, "now the pad's right: %#x", g.keys);
    /* the translator again, the stick right is its intent */
    for (int t = 0; t < 30; t++) tick(&c, &g, 1, yaw);
    CHECK(c.active && !(g.keys & C3_DOWN), "acting: %#x", g.keys);

    /* the option off (C8): the translator's keys and the pad's go up, the hand's stay */
    CHECK(hand(&c, &g, C3_DOWN, C3_DOWN, 1) == 1, "the hand's down is taken while active");
    c3_key_t out[8];
    int n = c3_off(&c, out);
    g_send(&g, out, n, c.phys, "off");
    CHECK(g.keys == C3_DOWN && !c.active && !c.held && c.passed == C3_DOWN && !c.pad_keys && !c.stick_on,
          "off: the hand's down alone: %#x", g.keys);
    g_tick(&g); g_tick(&g); g_tick(&g);
    CHECK(hand(&c, &g, C3_DOWN, C3_DOWN, 0) == 0 && g.keys == 0, "the hand lets go");
    /* gta_pad resumes from nothing held: its right goes down */
    CHECK(!(g.keys & C3_RIGHT), "gta_pad's right would be a second down");
    g_push(&g, C3_RIGHT, 1);
    /* the option on: gta_pad's first hooked pump sends its ups, c3 starts from the game's keys */
    g_push(&g, C3_RIGHT, 0);
    c3_resync(&c, 0, 0, g.keys);
    CHECK(c.passed == 0, "no pad key in passed");
    pad(&c, &g, 20000, 0, 0);
    CHECK(g.keys == C3_RIGHT, "the stick's right, once: %#x", g.keys);
    for (int t = 0; t < 20; t++) tick(&c, &g, 1, yaw);
    n = c3_off(&c, out);
    g_send(&g, out, n, c.phys, "off again");
    CHECK(g.keys == 0, "off with the stick held: all up: %#x", g.keys);
    for (int t = 0; t < 4; t++) g_tick(&g);
    CHECK(g.now == 0 && g.qn == 0, "the game read them all");
}

/* gta_pad.c's pad_axis, as it is under GTA2's profile (gta_pad_profile_gta2 sets 5000/7500, C3_STICK_OFF/ON; GTA1
 * and London keep 8000/12000): the reference for the inactive pad. */
static void ref_axis(unsigned *k, int v, unsigned neg, unsigned pos) {
    enum { OFF = C3_STICK_OFF, ON = C3_STICK_ON };
    int n = (*k & neg) != 0, p = (*k & pos) != 0;
    if (v <= -ON && !n) { *k |= neg; if (p) *k &= ~pos; }
    else if (v >= ON && !p) { *k |= pos; if (n) *k &= ~neg; }
    else if (n && v > -OFF) *k &= ~neg;
    else if (p && v < OFF) *k &= ~pos;
}

static void test_pad_today_rule(void) {
    static const int v[] = { 0, 4999, 5000, 5001, 7499, 7500, 7501, 32767, 7499, 5001, 5000, 4999, 0,
                             -4999, -5000, -5001, -7499, -7500, -7501, -32768, -7499, -5001, -5000, -4999, 0,
                             32767, -32768, 32767, 6000, -6000, -32768, 0 };
    static const struct { int ax; unsigned dpad; } runs[] = {
        { 0, 0 }, { 0, C3_UP }, { 0, C3_DOWN }, { 1, 0 }, { 1, C3_LEFT }, { 1, C3_RIGHT }, { 2, 0 } };
    int seen = 0;
    for (unsigned i = 0; i < sizeof runs / sizeof runs[0]; i++) {
        c3_t c = { 0 };
        game_t g;
        g_init(&g, 0, 1);
        unsigned ref = 0;
        for (unsigned j = 0; j < sizeof v / sizeof v[0]; j++) {
            int lx = runs[i].ax != 1 ? v[j] : 0, ly = runs[i].ax != 0 ? v[j] : 0;
            unsigned dpad = (j & 4) ? runs[i].dpad : 0;
            ref_axis(&ref, lx, C3_LEFT, C3_RIGHT);
            ref_axis(&ref, ly, C3_UP, C3_DOWN);
            pad(&c, &g, lx, ly, dpad);
            CHECK(g.keys == (ref | dpad) && c.pad_keys == (ref | dpad), "run %u step %u (%d, %d, dpad %#x): %#x, today %#x",
                  i, j, lx, ly, dpad, g.keys, ref | dpad);
            seen |= ref;
        }
    }
    CHECK(seen == 15, "all four arrows seen: %#x", seen);
}

static void test_bindings(void) {
    c3_bind_t def[12] = { { 0xC8, 0 }, { 0xD0, 0 }, { 0xCB, 0 }, { 0xCD, 0 }, { 0x1D, 0 }, { 0x1C, 0 },
                          { 0x39, 0 }, { 0x2C, 0 }, { 0x2D, 0 }, { 0x0F, 0 }, { 0x38, 0 }, { 0x36, 0 } };
    c3_bind_t b[12];
    unsigned all = (1u << C3K_COUNT) - 1;
    CHECK(c3_moves_default(def), "the defaults Task 1 logged (0xC8)");
    memcpy(b, def, sizeof b);
    b[0] = (c3_bind_t){ 0x48, 1 }; b[1] = (c3_bind_t){ 0x50, 1 }; b[2] = (c3_bind_t){ 0x4B, 1 }; b[3] = (c3_bind_t){ 0x4D, 1 };
    CHECK(c3_moves_default(b), "the other stored form (0x48 with ext)");
    memcpy(b, def, sizeof b);
    b[0] = (c3_bind_t){ 0x11, 0 };
    CHECK(!c3_moves_default(b), "up bound to W");
    CHECK(!(c3_free_keys(b, 0) & (1u << C3K_W)) && (c3_free_keys(b, 0) | (1u << C3K_W)) == all, "W bound: %#x", c3_free_keys(b, 0));
    memcpy(b, def, sizeof b);
    b[2] = (c3_bind_t){ 0x48, 0 };   /* the numpad's 8, not the arrow */
    CHECK(!c3_moves_default(b), "0x48 without ext is not the up arrow");
    CHECK(c3_free_keys(def, 0) == all, "the defaults leave all ten: %#x", c3_free_keys(def, 0));
    memcpy(b, def, sizeof b);
    b[9] = (c3_bind_t){ 0x10, 0 };
    CHECK(c3_free_keys(b, 0) == (all & ~(1u << C3K_Q)), "Q bound: %#x", c3_free_keys(b, 0));
    b[10] = (c3_bind_t){ 0xC7, 0 };  /* Home as DirectInput stores it */
    CHECK(c3_free_keys(b, 0) == (all & ~(1u << C3K_Q) & ~(1u << C3K_HOME)), "Home bound: %#x", c3_free_keys(b, 0));
    /* C16: C and Home are GTA2's debug keys while do_debug_keys is set */
    CHECK(c3_free_keys(def, 1) == (all & ~(1u << C3K_C) & ~(1u << C3K_HOME)), "debug keys: %#x", c3_free_keys(def, 1));
    CHECK(c3_same_key((c3_bind_t){ 0xC8, 0 }, (c3_bind_t){ 0x48, 1 }) && c3_same_key((c3_bind_t){ 0x47, 2 }, (c3_bind_t){ 0xC7, 0 }),
          "the two forms are one key");
    CHECK(!c3_same_key((c3_bind_t){ 0x10, 0 }, (c3_bind_t){ 0x90, 0 }) && !c3_same_key((c3_bind_t){ 0x48, 0 }, (c3_bind_t){ 0xC8, 0 }),
          "extended is part of the key");
    CHECK(c3_key_scan[C3K_W].scan == 0x11 && c3_key_scan[C3K_HOME].scan == 0x47 && c3_key_scan[C3K_HOME].ext &&
          c3_key_scan[C3K_CAPS].scan == 0x3A && !c3_key_scan[C3K_CAPS].ext, "the table");
}

/* C5: a key the game has down and the hand let go unseen is released at the next tick. */
static void test_resync_releases(void) {
    for (int act = 0; act < 2; act++) {
        c3_t c = { 0 };
        game_t g;
        g_init(&g, 720, 1);
        g_push(&g, C3_UP, 1);            /* held by the hand before the option came on */
        g_push(&g, C3_LEFT, 1);
        g_tick(&g); g_tick(&g);
        c3_resync(&c, C3_LEFT, C3_LEFT, g.keys);   /* the hand let UP go while F10 was open; LEFT is still held */
        CHECK(c.keys == C3_LEFT && c.phys == C3_LEFT && c.passed == (C3_UP | C3_LEFT) && !c.held, "resynced");
        /* acting, the left arrow asks for west, 360 to the left of the ped: LEFT stays, UP goes; not acting, the hand's LEFT stays */
        tick(&c, &g, act, v3d_heading_of_ang16(720));
        CHECK(g.keys == C3_LEFT, "act %d: the game %#x", act, g.keys);
    }
    /* acting: the translator's keys the game still has are kept with their ramp, a lost one is pressed again */
    c3_t c; game_t g; float yaw;
    walk_and_turn(&c, &g, 0, 500, 1, &yaw);
    int run = c.turn_run;
    c3_resync(&c, 0, 0, C3_UP | C3_LEFT);
    CHECK(c.held == (C3_UP | C3_LEFT) && c.passed == 0 && c.turn_run == run, "kept: %#x run %d", c.held, c.turn_run);
    g_push(&g, C3_LEFT, 0);                 /* lost (focus) */
    c3_resync(&c, 0, 0, g.keys);
    CHECK(c.held == C3_UP && c.turn_run == 0, "LEFT dropped: %#x run %d", c.held, c.turn_run);
    tick(&c, &g, 1, yaw);
    CHECK(g.keys == (C3_UP | C3_LEFT), "pressed again: %#x", g.keys);
}

/* My additions to the brief's rules: a held key keeps its side only across the
 * wrap (a camera swung the other way mid-turn is followed, not spun to), and a
 * turn the other way needs more than one step's error. */
static void test_wrap_and_reverse(void) {
    c3_t c; game_t g; float yaw;
    walk_and_turn(&c, &g, 0, 500, 1, &yaw);
    int a1 = g.a, r = ((a1 - 300) % 1440 + 1440) % 1440, most = a1;
    yaw = v3d_heading_of_ang16((uint16_t)r);   /* the camera swung right: the target is 300 to the right */
    int t;
    for (t = 0; t < 30 && !(abs(wrap(r - g.a)) <= C3_SETTLE && !(g.keys & LR)); t++) {
        tick(&c, &g, 1, yaw);
        if (wrap(g.a - a1) > wrap(most - a1)) most = g.a;
    }
    CHECK(t < 16 && wrap(most - a1) <= 100, "followed in %d ticks, %d further left first", t, wrap(most - a1));
    /* settled after a right turn: 40 to the left is left alone, 60 is turned to */
    for (int i = 0; i < 5; i++) tick(&c, &g, 1, yaw);
    CHECK(c.last_turn == C3_RIGHT, "the last turn right");
    int a2 = g.a;
    yaw = v3d_heading_of_ang16((uint16_t)((a2 + 40) % 1440));
    for (int i = 0; i < 5; i++) { tick(&c, &g, 1, yaw); CHECK(!(g.keys & LR) && g.a == a2, "40 back: no turn"); }
    yaw = v3d_heading_of_ang16((uint16_t)((a2 + 60) % 1440));
    tick(&c, &g, 1, yaw);
    CHECK((g.keys & LR) == C3_LEFT, "60 back: turned to %#x", g.keys);
    /* the same side needs only C3_SETTLE */
    walk_and_turn(&c, &g, 0, 500, 1, &yaw);
    for (int i = 0; i < 20; i++) tick(&c, &g, 1, yaw);
    a2 = g.a;
    yaw = v3d_heading_of_ang16((uint16_t)((a2 + 30) % 1440));
    tick(&c, &g, 1, yaw);
    CHECK((g.keys & LR) == C3_LEFT, "30 further on the same side: turned: %#x", g.keys);
}

/* C20's wrap band: the target starts 715 to one side and, a tick after the turn key
 * goes down, jumps a further 40..96 the same way (a camera swinging past the half
 * turn). The error crosses the +-720 wrap with the key held: it keeps its side, no
 * flip, and the long way round is finished. */
static void test_wrap_band(void) {
    static const int jump[] = { 40, 60, 80, 96 };
    for (int one = 0; one < 2; one++)
        for (int dir = -1; dir <= 1; dir += 2)
            for (unsigned j = 0; j < sizeof jump / sizeof jump[0]; j++)
                for (int a0 = 0; a0 < 1440; a0 += 45) {
                    c3_t c = { 0 };
                    game_t g;
                    g_init(&g, a0, one);
                    c.script = C3_UP;
                    int r = ((a0 + dir * 715) % 1440 + 1440) % 1440, before = fails;
                    unsigned side = 0, want = dir > 0 ? C3_LEFT : C3_RIGHT;
                    int k = steps_to(715 + jump[j] - C3_SETTLE);
                    for (int t = 0; t <= k + 12 && fails == before; t++) {
                        if (t == 1) r = ((r + dir * jump[j]) % 1440 + 1440) % 1440;
                        tick(&c, &g, 1, v3d_heading_of_ang16((uint16_t)r));
                        unsigned turn = g.keys & LR;
                        CHECK(!turn || turn == want, "one %d dir %d jump %d a0 %d tick %d: turned %#x", one, dir, jump[j], a0, t, turn);
                        if (turn) side = turn;
                        if (t >= k + 2)
                            CHECK(abs(wrap(r - g.a)) <= C3_SETTLE, "one %d dir %d jump %d a0 %d: |e| %d at tick %d",
                                  one, dir, jump[j], a0, abs(wrap(r - g.a)), t);
                    }
                    CHECK(side == want, "one %d dir %d jump %d a0 %d: the last turn %#x", one, dir, jump[j], a0, side);
                }
}

/* C19 directly: the hand's DOWN and RIGHT are down when the translator takes over, and it wants UP and LEFT. */
static void test_acting_shape(void) {
    for (int one = 0; one < 2; one++) {
        c3_t c = { 0 };
        game_t g;
        g_init(&g, 720, one);
        hand(&c, &g, C3_DOWN, C3_DOWN, 1);
        hand(&c, &g, C3_RIGHT, C3_RIGHT, 1);
        g_tick(&g); g_tick(&g);
        c.keys = 0; c.script = C3_UP;
        float yaw = v3d_heading_of_ang16(720 + 120);   /* 120 to the left: UP and LEFT */
        c3_key_t out[8];
        int n = c3_tick(&c, 1, (uint16_t)g.a, yaw, out);
        CHECK(n == 2 && !out[0].down && !out[1].down, "one %d: the first tick, the two ups alone: %d", one, n);
        g_send(&g, out, n, 0, "shape 1"); g_tick(&g);
        n = c3_tick(&c, 1, (uint16_t)g.a, yaw, out);
        CHECK(n == 1 && out[0].down && out[0].ctrl == C3_UP, "one %d: then UP alone: %d", one, n);
        g_send(&g, out, n, 0, "shape 2"); g_tick(&g);
        n = c3_tick(&c, 1, (uint16_t)g.a, yaw, out);
        CHECK(n == 1 && out[0].down && out[0].ctrl == C3_LEFT, "one %d: then LEFT: %d", one, n);
        g_send(&g, out, n, 0, "shape 3"); g_tick(&g);
        CHECK(g.keys == (C3_UP | C3_LEFT), "one %d: %#x", one, g.keys);
    }
}

/* "Left" held 600 ticks with GTA III's tether camera following the ped: a wide circle. */
static void test_tether_circle(void) {
    c3_t c = { 0 };
    game_t g;
    g_init(&g, 720, 1);
    g.x = g.y = 100;
    v3d_cam_t cam;
    memset(&cam, 0, sizeof cam);
    v3d_cam_in_t in;
    memset(&in, 0, sizeof in);
    in.dist = 1;
    const float D = 2.0f;   /* CAM3_FOOT[1] */
    v3d_target_t tg = { (float)g.x, (float)g.y, 2, v3d_heading_of_ang16((uint16_t)g.a), 0, 0 };
    v3d_cam_update_gta3(&cam, &tg, &in, 1.0 / 30, NULL, NULL);
    CHECK(hand(&c, &g, C3_LEFT, 0, 1) == 0, "A passes while inactive");
    static double px[600], py[600];
    static int turned[600];   /* the heading turned since tick 0, unwrapped */
    int up = 0, last = g.a;
    float worst = 0;
    for (int t = 0; t < 600; t++) {
        tick(&c, &g, 1, cam.yaw);
        up += (g.keys & C3_UP) != 0;
        tg.x = (float)g.x; tg.y = (float)g.y; tg.heading = v3d_heading_of_ang16((uint16_t)g.a);
        v3d_cam_update_gta3(&cam, &tg, &in, 1.0 / 30, NULL, NULL);
        px[t] = g.x; py[t] = g.y;
        turned[t] = (t ? turned[t - 1] : 0) + wrap(g.a - last);
        last = g.a;
        float d = hypotf(cam.eye[0] - tg.x, cam.eye[1] - tg.y);
        if (t > 30 && fabsf(d - D) > worst) worst = fabsf(d - D);
    }
    /* the centroid of whole laps from tick 100: a part lap would pull it off the circle's centre */
    int end = 599;
    while (end > 100 && abs(turned[end] - turned[100]) % 1440 > 24) end--;
    int laps = abs(turned[end] - turned[100]) / 1440;
    double cx = 0, cy = 0, rmin = 1e9, rmax = 0;
    for (int t = 100; t < end; t++) { cx += px[t]; cy += py[t]; }
    cx /= end - 100; cy /= end - 100;
    for (int t = 100; t < 600; t++) {
        double r = hypot(px[t] - cx, py[t] - cy);
        if (r < rmin) rmin = r;
        if (r > rmax) rmax = r;
    }
    printf("tether circle: UP %d/600, %d laps in ticks 100..%d, radius %.2f..%.2f, camera distance off by %.3f at most\n",
           up, laps, end, rmin, rmax, worst);
    CHECK(laps >= 1, "no whole lap: turned %d", turned[599] - turned[100]);
    CHECK(up >= 480, "UP in %d of 600 ticks", up);
    /* The circle's radius is the rope, D (the ped walks across it round the camera's eye): the brief's
     * "at least 2 blocks" is D itself, so the bound is D within 10% either way. A spin in place would be
     * (1/16) / (48 * 2pi / 1440) = 0.30 block. */
    CHECK(rmin >= 0.9 * D && rmax <= 1.1 * D, "the path %.2f..%.2f from its centroid, the rope %.2f", rmin, rmax, D);
    CHECK(worst <= 0.15f, "the camera's distance off by %.3f", worst);
}

/* Every direction held for 10 s on foot, through the translator and GTA III's camera together, as the arrows, the
 * dpad or a stick pushed straight would ask: up and down walk a straight line (down after its half turn), the sides and the diagonals walk the
 * tether's wide circle round the camera (test_tether_circle), and none of them stands and spins. A yaw fed back from
 * the ped's own heading (the spin the tether fixed) turns ~3600 degrees on the spot here, at a radius of 0.3 block. */
static void test_hold_directions(void) {
    static const struct { unsigned dir; const char *name; int straight; } k[] = {
        { C3_UP, "up", 1 }, { C3_DOWN, "down", 1 }, { C3_LEFT, "left", 0 }, { C3_RIGHT, "right", 0 },
        { C3_UP | C3_LEFT, "up-left", 0 }, { C3_UP | C3_RIGHT, "up-right", 0 },
        { C3_DOWN | C3_LEFT, "down-left", 0 }, { C3_DOWN | C3_RIGHT, "down-right", 0 },
    };
    const float D = 2.0f;   /* CAM3_FOOT[1] */
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        c3_t c = { 0 };
        game_t g;
        g_init(&g, 720, 1);
        g.x = g.y = 100;
        v3d_cam_t cam;
        memset(&cam, 0, sizeof cam);
        v3d_cam_in_t in;
        memset(&in, 0, sizeof in);
        in.dist = 1;
        v3d_target_t tg = { (float)g.x, (float)g.y, 2, v3d_heading_of_ang16((uint16_t)g.a), 0, 0 };
        v3d_cam_update_gta3(&cam, &tg, &in, 1.0 / 30, NULL, NULL);
        for (int t = 0; t < 30; t++) {   /* a second standing: the camera settles behind */
            tick(&c, &g, 1, cam.yaw);
            v3d_cam_update_gta3(&cam, &tg, &in, 1.0 / 30, NULL, NULL);
        }
        hand(&c, &g, k[i].dir, 0, 1);
        double x0 = g.x, y0 = g.y, path = 0;
        int turned = 0, last = g.a, up = 0;
        for (int t = 0; t < 300; t++) {
            double px = g.x, py = g.y;
            tick(&c, &g, 1, cam.yaw);
            up += (g.keys & C3_UP) != 0;
            tg.x = (float)g.x; tg.y = (float)g.y; tg.heading = v3d_heading_of_ang16((uint16_t)g.a);
            v3d_cam_update_gta3(&cam, &tg, &in, 1.0 / 30, NULL, NULL);
            path += hypot(g.x - px, g.y - py);
            turned += wrap(g.a - last);
            last = g.a;
        }
        double net = hypot(g.x - x0, g.y - y0), radius = turned ? path / (abs(turned) * UNIT) : 1e9;
        printf("held %-10s 10 s: path %.2f, net %.2f, UP %d/300, turned %d deg, radius %.2f\n",
               k[i].name, path, net, up, turned / 4, radius);
        CHECK(up >= 270 && path >= 0.9 * 300 / 16.0, "%s: walked %.2f blocks, UP %d of 300 ticks", k[i].name, path, up);
        if (k[i].straight)
            CHECK(net >= 0.95 * path && abs(turned) <= 720 + 2 * C3_STEP3, "%s: curved, net %.2f of %.2f, turned %d", k[i].name, net, path, turned);
        else
            CHECK(radius >= 0.8 * D, "%s: a circle of %.2f blocks, the rope %.2f", k[i].name, radius, D);
    }
}

/* GTA2's 2D view with "2D walking" at the screen's direction: the translator walks by the 2D view's fixed yaw
 * (c3_walk_view, C3_YAW_2D), with no camera at all. Each of the 8 directions held for 10 s on the arrows walks a
 * straight line the way it points on the screen (up north, right east, the diagonals between) to within the
 * translator's settle, turning once at the start and never spinning. With the option at GTA 2 (original) the translator lets the arrows through: left held
 * turns the ped where it stands, as GTA2 always has; and with the 3D view drawn "3D controls" governs instead. */
static void hold_2d(int walk2d, unsigned dir, double *ang_off, double *path, double *net, int *turned, int *up) {
    c3_t c = { 0 };
    game_t g;
    g_init(&g, 720, 1);
    g.x = g.y = 100;
    float yaw = NAN;
    const char *why = NULL;
    int may = c3_walk_view(0, 1, 0, 0, walk2d, &yaw, &why);
    for (int t = 0; t < 30; t++) tick(&c, &g, may, yaw);   /* a second standing */
    for (unsigned b = C3_UP; b <= C3_RIGHT; b <<= 1)
        if (dir & b) hand(&c, &g, b, b, 1);                 /* the arrows themselves: a direction and GTA2's control */
    double x0 = g.x, y0 = g.y;
    int last = g.a;
    *path = 0, *turned = 0, *up = 0;
    for (int t = 0; t < 300; t++) {
        double px = g.x, py = g.y;
        tick(&c, &g, may, yaw);
        *up += (g.keys & C3_UP) != 0;
        *path += hypot(g.x - px, g.y - py);
        *turned += wrap(g.a - last);
        last = g.a;
    }
    double dx = g.x - x0, dy = g.y - y0;
    *net = hypot(dx, dy);
    int sx = !!(dir & C3_RIGHT) - !!(dir & C3_LEFT), sy = !!(dir & C3_UP) - !!(dir & C3_DOWN);
    double want = C3_YAW_2D + atan2(sx, sy), got = atan2(dx, -dy);   /* headings: 0 north (-y), clockwise */
    *ang_off = fabs(remainder(got - want, 2 * 3.14159265358979)) * 180 / 3.14159265358979;
}

static void test_walk_2d(void) {
    static const struct { unsigned dir; const char *name; } k[] = {
        { C3_UP, "up" }, { C3_DOWN, "down" }, { C3_LEFT, "left" }, { C3_RIGHT, "right" },
        { C3_UP | C3_LEFT, "up-left" }, { C3_UP | C3_RIGHT, "up-right" },
        { C3_DOWN | C3_LEFT, "down-left" }, { C3_DOWN | C3_RIGHT, "down-right" },
    };
    float yaw = NAN;
    const char *why = NULL;
    CHECK(c3_walk_view(0, 0, 0, 0, 1, &yaw, &why) == 1 && yaw == C3_YAW_2D, "2D, screen: the 2D view's yaw");
    CHECK(c3_walk_view(0, 1, 1, 1.0f, 0, &yaw, &why) == 0 && why, "2D, original: GTA2's own, whatever the 3D option");
    CHECK(c3_walk_view(1, 1, 1, 1.25f, 0, &yaw, &why) == 1 && yaw == 1.25f, "3D drawn, GTA III: the camera's yaw");
    CHECK(c3_walk_view(1, 0, 1, 1.25f, 1, &yaw, &why) == 0 && why, "3D drawn, GTA 2: GTA2's own, whatever the 2D option");
    CHECK(c3_walk_view(1, 1, 0, 0, 1, &yaw, &why) == 0 && why, "3D drawn, no camera on the ped: GTA2's own");
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        double off, path, net;
        int turned, up;
        hold_2d(1, k[i].dir, &off, &path, &net, &turned, &up);
        printf("2D held %-10s 10 s: path %.2f, net %.2f, %.1f deg off the screen's direction, UP %d/300, turned %d deg\n",
               k[i].name, path, net, off, up, turned / 4);
        CHECK(up >= 270 && path >= 0.9 * 300 / 16.0, "%s: walked %.2f blocks, UP %d of 300 ticks", k[i].name, path, up);
        CHECK(net >= 0.95 * path && abs(turned) <= 720 + 2 * C3_STEP3, "%s: curved or spun, net %.2f of %.2f, turned %d",
              k[i].name, net, path, turned);
        /* the translator lets the turn key go within C3_SETTLE (6 degrees), as in the 3D view; the first turn's arc adds a little */
        CHECK(off <= C3_SETTLE / 4.0 + 1.0, "%s: walked %.1f degrees off the screen's direction", k[i].name, off);
    }
    {   double off, path, net;   /* the original: left turns on the spot */
        int turned, up;
        hold_2d(0, C3_LEFT, &off, &path, &net, &turned, &up);
        printf("2D original, left held 10 s: path %.2f, UP %d/300, turned %d deg\n", path, up, turned / 4);
        CHECK(up == 0 && path == 0 && turned >= 300 * C3_STEP3 - 2 * C3_STEP3, "original left: path %.2f, turned %d", path, turned); }
}

/* The camera keys the host took, after F10's menu closed or focus came back (Task 5, I1): a key let go while the hook
 * could not see it is let go, none is added but Caps Lock, which follows its lock: kept or added while locked when the
 * host may take it and the game has no down of it, and let go when unlocked. */
static void test_cam_resync(void) {
    const unsigned Q = 1u << C3K_Q, E = 1u << C3K_E, R = 1u << C3K_R, C = 1u << C3K_C, H = 1u << C3K_HOME, CAPS = 1u << C3K_CAPS;
    const unsigned all = Q | E | R | C | H | CAPS;
    CHECK(c3_cam_resync(Q | E, E, 0, 0, all) == E, "Q let go in the menu: %#x", c3_cam_resync(Q | E, E, 0, 0, all));
    CHECK(c3_cam_resync(Q, Q, 0, 0, all) == Q, "Q still held");
    CHECK(c3_cam_resync(0, Q | E | R | C | H, 0, 0, all) == 0, "a key pressed in the menu is not added");
    CHECK(c3_cam_resync(Q | CAPS, Q, 0, 0, all) == Q, "Caps unlocked in the menu: let go");
    CHECK(c3_cam_resync(CAPS, 0, 1, 0, all) == CAPS, "Caps still locked: kept");
    CHECK(c3_cam_resync(CAPS, CAPS, 0, 0, all) == 0, "Caps follows its lock, not the key's state");
    CHECK(c3_cam_resync(0, 0, 1, 0, all) == CAPS, "Caps locked in the menu: added");
    CHECK(c3_cam_resync(0, 0, 1, 1, all) == 0, "Caps locked while the game had its down: the game's");
    CHECK(c3_cam_resync(0, 0, 1, 0, all & ~CAPS) == 0, "Caps bound in GTA2: never added");
    CHECK(c3_cam_resync(CAPS, 0, 1, 1, all & ~CAPS) == CAPS, "Caps taken before stays the host's while locked");
}

/* C18: a draw that repeats a tick keeps the turn for the next frame that moves; a game time standing for more than
 * 0.1 s of host time (a pause) drops it, and keeps dropping it until the game time moves again. */
static void test_cam_still(void) {
    c3_still_t s = { 0 };
    CHECK(!c3_cam_still(&s, 1, 1000), "a frame that moves uses the turn");
    CHECK(!c3_cam_still(&s, 0, 1016), "a draw that repeats the tick: the turn waits");
    CHECK(!c3_cam_still(&s, 0, 1033), "a second one: still waits");
    CHECK(!c3_cam_still(&s, 1, 1050), "the next tick: used");
    CHECK(!c3_cam_still(&s, 0, 1150), "0.1 s standing exactly: waits");
    CHECK(c3_cam_still(&s, 0, 1151), "more than 0.1 s standing (a pause): dropped");
    CHECK(c3_cam_still(&s, 0, 4000), "and dropped while the pause lasts");
    CHECK(!c3_cam_still(&s, 1, 4016), "the game time moves again: used");
    CHECK(!c3_cam_still(&s, 0, 4100), "a new stand waits again");
    c3_still_t f = { 0 };
    CHECK(!c3_cam_still(&f, 0, 500), "standing from the first frame: waits");
    CHECK(!c3_cam_still(&f, 0, 600), "0.1 s from the first frame seen");
    CHECK(c3_cam_still(&f, 0, 601), "then dropped");
    c3_still_t w = { 0 };
    CHECK(!c3_cam_still(&w, 1, 0xFFFFFFC0u), "moving just before the clock wraps");
    CHECK(!c3_cam_still(&w, 0, 0x00000010u), "80 ms later, across the wrap: waits");
    CHECK(c3_cam_still(&w, 0, 0x00000030u), "112 ms later, across the wrap: dropped");
}

/* c3_error: the error c3_tick acts on, which the host's [ctrl3d] log prints (review I1). */
static void test_error(void) {
    float yaw = v3d_heading_of_ang16(100);
    c3_t c = { 0 };
    int req = -1;
    CHECK(c3_error(&c, 0, yaw, 0, &req) == 100 && req == 100, "no key held: %d, req %d", c3_error(&c, 0, yaw, 0, NULL), req);
    c.held = C3_UP | C3_LEFT, c.turn_run = 1;
    CHECK(c3_error(&c, 0, yaw, 0, NULL) == 80, "LEFT held a tick: its 20 counted: %d", c3_error(&c, 0, yaw, 0, NULL));
    c.held = C3_RIGHT, c.turn_run = 3;
    CHECK(c3_error(&c, 0, yaw, 0, NULL) == 148, "RIGHT held three ticks: its 48 counted: %d", c3_error(&c, 0, yaw, 0, NULL));
    c.held = 0, c.turn_run = 0;
    CHECK(c3_error(&c, 1400, yaw, 0, NULL) == 140, "across 0: %d", c3_error(&c, 1400, yaw, 0, NULL));
    CHECK(c3_error(&c, 820, yaw, 0, NULL) == 720, "a half turn is +720: %d", c3_error(&c, 820, yaw, 0, NULL));
    CHECK(c3_error(&c, 0, v3d_heading_of_ang16(0), PI / 2, &req) == wrap(req) && req == v3d_ang16_of_heading(v3d_heading_of_ang16(0) + PI / 2),
          "the intent's angle joins the camera's: req %d", req);
    /* c3_tick acts on it: inside C3_SETTLE no turn key, past it the side of its sign */
    game_t g;
    g_init(&g, 0, 1);
    c3_t d = { 0 };
    d.keys = C3_UP;
    tick(&d, &g, 1, v3d_heading_of_ang16(C3_SETTLE));
    CHECK(!(g.keys & LR) && c3_error(&d, 0, v3d_heading_of_ang16(C3_SETTLE), 0, NULL) == C3_SETTLE, "settled: %#x", g.keys);
    tick(&d, &g, 1, v3d_heading_of_ang16(1440 - C3_SETTLE - 1));   /* e -25 */
    CHECK((g.keys & LR) == C3_RIGHT, "past the settle, right: %#x", g.keys);
}

int main(void) {
    test_step(); test_intent(); test_reach_every_heading(); test_half_turn_one_side(); test_walk_rule();
    test_intent_zero_releases(); test_release_on_every_change(); test_hand_keys_back(); test_no_double_key();
    test_pad_today_rule(); test_bindings(); test_resync_releases(); test_wrap_and_reverse(); test_wrap_band(); test_acting_shape(); test_tether_circle(); test_hold_directions(); test_walk_2d(); test_cam_resync();
    test_cam_still(); test_error();
    if (fails) { printf("gta2_controls3d: %d failures\n", fails); return 1; }
    printf("gta2_controls3d: all passed\n");
    return 0;
}
