/* gta2_controls3d.c: GTA III controls for GTA2's 3D view, the translator. See the header. */
#include <math.h>
#include <stdlib.h>
#include "gta2_controls3d.h"
#include "gta2_view3d_cam.h"

#define C3_TURN (C3_LEFT | C3_RIGHT)

/* DirectInput's codes for the camera's keys; Home is 0xC7, the extended 0x47 */
const c3_bind_t c3_key_scan[C3K_COUNT] = {
    [C3K_W] = { 0x11, 0 }, [C3K_A] = { 0x1E, 0 }, [C3K_S] = { 0x1F, 0 }, [C3K_D] = { 0x20, 0 },
    [C3K_Q] = { 0x10, 0 }, [C3K_E] = { 0x12, 0 }, [C3K_R] = { 0x13, 0 }, [C3K_C] = { 0x2E, 0 },
    [C3K_HOME] = { 0x47, 1 }, [C3K_CAPS] = { 0x3A, 0 },
};

int c3_step(int run) {
    return run <= 0 ? 0 : run == 1 ? C3_STEP1 : run == 2 ? C3_STEP2 : C3_STEP3;
}

int c3_intent(const c3_t *c, float *angle) {
    float a;
    if (c->stick_on) a = c->stick_angle;
    else {
        unsigned b = c->keys | c->dpad | c->script;
        int x = !!(b & C3_RIGHT) - !!(b & C3_LEFT), y = !!(b & C3_UP) - !!(b & C3_DOWN);
        if (!x && !y) return 0;
        a = atan2f((float)x, (float)y);
    }
    if (angle) *angle = a;
    return 1;
}

/* The keys wanted with an axis's two opposite controls both asked for: the one
 * the game has down stays, or neither goes down. Both already down (only the
 * hand can do that, its keys pass) are left as they are. Never an up for a key
 * someone holds, never a down that makes a pair. */
static unsigned one_per_axis(unsigned want, unsigned cur) {
    static const unsigned pair[2] = { C3_UP | C3_DOWN, C3_TURN };
    for (int i = 0; i < 2; i++)
        if ((want & pair[i]) == pair[i] && (cur & pair[i]) != pair[i])
            want = (want & ~pair[i]) | (cur & pair[i]);
    return want;
}

/* The changes from cur to want: every up, the turn keys first; then the downs,
 * UP first. `one`: at most one down, and none with an up. */
static int changes(unsigned cur, unsigned want, int one, c3_key_t out[8]) {
    static const unsigned up_order[4] = { C3_LEFT, C3_RIGHT, C3_UP, C3_DOWN };
    static const unsigned down_order[4] = { C3_UP, C3_LEFT, C3_RIGHT, C3_DOWN };
    int n = 0;
    for (int i = 0; i < 4; i++)
        if (cur & ~want & up_order[i]) { out[n].ctrl = (uint8_t)up_order[i]; out[n].down = 0; n++; }
    if (one && n) return n;
    for (int i = 0; i < 4; i++)
        if (want & ~cur & down_order[i]) {
            out[n].ctrl = (uint8_t)down_order[i]; out[n].down = 1; n++;
            if (one) break;
        }
    return n;
}

static unsigned applied(unsigned cur, const c3_key_t *out, int n) {
    for (int i = 0; i < n; i++) cur = out[i].down ? cur | out[i].ctrl : cur & ~(unsigned)out[i].ctrl;
    return cur;
}

int c3_key(c3_t *c, unsigned dir, unsigned ctrl, int down) {
    if (down) { c->keys |= dir; c->phys |= ctrl; }
    else { c->keys &= ~dir; c->phys &= ~ctrl; }
    if (c->active && dir) return 1;
    if (down) c->passed |= ctrl; else c->passed &= ~ctrl;
    return 0;
}

/* gta_pad.c's pad_axis: on at +-12000, off inside +-8000, one key per side. */
static unsigned pad_axis(unsigned k, int v, unsigned neg, unsigned pos) {
    int n = (k & neg) != 0, p = (k & pos) != 0;
    if (v <= -C3_STICK_ON && !n) k = (k | neg) & ~pos;
    else if (v >= C3_STICK_ON && !p) k = (k | pos) & ~neg;
    else if (n && v > -C3_STICK_OFF) k &= ~neg;
    else if (p && v < C3_STICK_OFF) k &= ~pos;
    return k;
}

int c3_pad(c3_t *c, int16_t lx, int16_t ly, unsigned dpad, c3_key_t out[8]) {
    float x = lx, y = ly, len = sqrtf(x * x + y * y);
    if (len >= C3_STICK_ON) c->stick_on = 1;
    else if (len < C3_STICK_OFF) c->stick_on = 0;
    if (c->stick_on) c->stick_angle = atan2f(x, -y);   /* the stick up (y < 0) is away from the camera */
    c->dpad = dpad & (C3_UP | C3_DOWN | C3_TURN);
    c->stick_keys = pad_axis(c->stick_keys, lx, C3_LEFT, C3_RIGHT);
    c->stick_keys = pad_axis(c->stick_keys, ly, C3_UP, C3_DOWN);
    c->pad_keys = c->stick_keys | c->dpad;
    if (c->active) return 0;
    unsigned want = one_per_axis(c->phys | c->pad_keys, c->passed);
    int n = changes(c->passed, want, 0, out);
    c->passed = want;
    return n;
}

static int wrap_ang16(int e) {   /* into (-720, 720] */
    e %= 1440;
    if (e < 0) e += 1440;
    return e > 720 ? e - 1440 : e;
}

int c3_error(const c3_t *c, uint16_t a, float cam_yaw, float ang, int *req) {
    int r = v3d_ang16_of_heading(cam_yaw + ang);
    unsigned side = c->held & C3_TURN;
    int s = c3_step(c->turn_run);
    if (req) *req = r;
    /* the error once the step the held key has already asked for is turned */
    return wrap_ang16(r - ((int)a + (side == C3_LEFT ? s : side == C3_RIGHT ? -s : 0)));
}

/* The translator's keys for this tick, from the intent at screen angle `ang`. */
static unsigned wanted(const c3_t *c, uint16_t a, float cam_yaw, float ang) {
    unsigned side = c->held & C3_TURN;
    int e = c3_error(c, a, cam_yaw, ang, NULL);
    /* a held turn key keeps its side across the half-turn wrap */
    if (side == C3_LEFT && e <= -720 + C3_WRAP_BAND) e += 1440;
    if (side == C3_RIGHT && e >= 720 - C3_WRAP_BAND) e -= 1440;
    unsigned turn = e > C3_SETTLE ? C3_LEFT : e < -C3_SETTLE ? C3_RIGHT : 0;
    /* a turn back the other way needs more than an overshoot or a trembling camera */
    if (turn && c->last_turn && turn != c->last_turn && abs(e) <= C3_REVERSE) turn = 0;
    return turn | (abs(e) < C3_WALK_MAX ? C3_UP : 0);
}

int c3_tick(c3_t *c, int may_act, uint16_t a, float cam_yaw, c3_key_t out[8]) {
    unsigned cur = c->held | c->passed;
    int n;
    if (!may_act) {
        unsigned want = one_per_axis(c->phys | c->pad_keys, cur);
        n = changes(cur, want, 0, out);
        c->held = 0; c->passed = want;
        c->active = 0; c->turn_run = 0; c->last_turn = 0;
        return n;
    }
    float ang;
    unsigned want = 0;
    if (c3_intent(c, &ang)) want = wanted(c, a, cam_yaw, ang);
    else c->last_turn = 0;
    n = changes(cur, want, 1, out);
    unsigned now = applied(cur, out, n), turn = now & C3_TURN;
    c->turn_run = turn ? (turn == (c->held & C3_TURN) ? c->turn_run + 1 : 1) : 0;
    if (turn) c->last_turn = turn;
    c->held = now; c->passed = 0; c->active = 1;
    return n;
}

void c3_resync(c3_t *c, unsigned keys, unsigned phys, unsigned passed) {
    unsigned keep = c->held & passed;
    c->keys = keys; c->phys = phys;
    if ((keep & C3_TURN) != (c->held & C3_TURN)) c->turn_run = 0;
    c->held = keep;
    c->passed = passed & ~keep;
}

int c3_off(c3_t *c, c3_key_t out[8]) {
    unsigned cur = c->held | c->passed, want = one_per_axis(c->phys, cur);
    int n = changes(cur, want, 0, out);
    c->held = 0; c->passed = want;
    c->active = 0; c->turn_run = 0; c->last_turn = 0;
    c->stick_on = 0; c->stick_keys = c->pad_keys = c->dpad = 0;
    return n;
}

int c3_same_key(c3_bind_t a, c3_bind_t b) {
    int ea = a.ext || (a.scan & 0x80), eb = b.ext || (b.scan & 0x80);
    return (a.scan & 0x7F) == (b.scan & 0x7F) && ea == eb;
}

int c3_moves_default(const c3_bind_t b[12]) {
    static const c3_bind_t arrows[4] = { { 0x48, 1 }, { 0x50, 1 }, { 0x4B, 1 }, { 0x4D, 1 } };
    for (int i = 0; i < 4; i++)
        if (!c3_same_key(b[i], arrows[i])) return 0;
    return 1;
}

unsigned c3_free_keys(const c3_bind_t b[12], int debug_keys) {
    unsigned free_ = 0;
    for (int k = 0; k < C3K_COUNT; k++) {
        int bound = debug_keys && (k == C3K_C || k == C3K_HOME);   /* GTA2's own debug keys (C16) */
        for (int i = 0; i < 12 && !bound; i++) bound = c3_same_key(b[i], c3_key_scan[k]);
        if (!bound) free_ |= 1u << k;
    }
    return free_;
}

unsigned c3_cam_resync(unsigned taken, unsigned phys, int caps_locked, int caps_game, unsigned may_take) {
    const unsigned caps = 1u << C3K_CAPS;
    unsigned out = taken & phys & ~caps;
    if (caps_locked && ((taken & caps) || (!caps_game && (may_take & caps)))) out |= caps;
    return out;
}

int c3_cam_still(c3_still_t *s, int moving, uint32_t now_ms) {
    if (moving || !s->seen) { s->since = now_ms; s->seen = 1; }
    return !moving && now_ms - s->since > C3_STILL_MS;   /* unsigned: across the clock's wrap */
}

int c3_walk_view(int drawn, int controls3d, int cam_ok, float cam_yaw, int walk2d, float *yaw, const char **why) {
    if (drawn) {
        if (!controls3d) { *why = "the 3D controls are GTA 2's"; return 0; }
        if (!cam_ok) { *why = "no GTA III camera on the ped on foot"; return 0; }
        *yaw = cam_yaw;
        return 1;
    }
    if (!walk2d) { *why = "2D walking is GTA 2's"; return 0; }
    *yaw = C3_YAW_2D;
    return 1;
}
