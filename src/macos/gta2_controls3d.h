/*
 * gta2_controls3d.h - GTA III controls for GTA2's 3D view: the translator.
 *
 * Pure C and libm: no SDL, no win32hle and no guest memory. On foot, the
 * direction the player asks for on the screen (arrows, WASD, the pad's stick
 * and dpad, the tick script) is turned into GTA2's own up, left and right keys
 * once a world tick, with a one-tick prediction of GTA2's turn ramp. It also
 * keeps who owns each movement key (the hand, the pad, the translator), so a
 * key never goes down twice or up while another source holds it. It returns
 * the key changes to make; the host sends them (gta2_controls3d_host.c).
 *
 * Ang16 is GTA2's angle: 1440 to a turn, 0 facing south, 720 north (see
 * gta2_view3d_cam.h). GTA2's right key lowers it, its left key raises it.
 * GTA2 reads one keyboard event a tick, so two changes sent in one tick reach
 * it a tick apart (Task 1, stage0.md).
 */
#ifndef GTA2_CONTROLS3D_H
#define GTA2_CONTROLS3D_H

#include <stdint.h>

#define C3_STEP1 20                 /* the turn's ramp, Ang16 units a tick (work/fire/p4) */
#define C3_STEP2 40
#define C3_STEP3 48
#define C3_SETTLE 24                /* half a full step: release within this */
#define C3_WALK_MAX 192             /* up only below this |error| (~48 deg: crisp pivots without wide walking arcs) */
#define C3_STICK_ON 7500
#define C3_STICK_OFF 5000
#define C3_WRAP_BAND 96             /* a held turn key keeps its side while |error| is this close to a half turn */
#define C3_REVERSE 48               /* a turn the other way from the last needs |error| above this (one full step) */

enum { C3_UP = 1, C3_DOWN = 2, C3_LEFT = 4, C3_RIGHT = 8 };   /* GTA2's movement controls (mask bits 0-3), and screen directions */
typedef struct { uint8_t ctrl, down; } c3_key_t;              /* a change to make in the game: one C3_* control */
typedef struct { uint8_t scan, ext; } c3_bind_t;              /* GTA2's binding: [0x5E8F5C + 4i], [0x5E8F1C + 4i] */
enum { C3K_W, C3K_A, C3K_S, C3K_D, C3K_Q, C3K_E, C3K_R, C3K_C, C3K_HOME, C3K_CAPS, C3K_COUNT };
extern const c3_bind_t c3_key_scan[C3K_COUNT];   /* W 0x11, A 0x1E, S 0x1F, D 0x20, Q 0x10, E 0x12, R 0x13, C 0x2E, Home 0x47 ext, Caps 0x3A */

/* Zero-initialise. Touched only on the game's thread. */
typedef struct {
    unsigned keys, dpad, script;   /* screen directions held: keyboard, the pad's dpad, the tick script */
    int stick_on; float stick_angle;
    unsigned stick_keys;           /* the arrows the stick alone gives by today's per-axis rule (gta_pad.c's pad_axis) */
    unsigned pad_keys;             /* the arrows today's pad rule gives (two keys per axis, the dpad) */
    unsigned phys;                 /* GTA2's arrows held on the keyboard */
    unsigned passed;               /* the hand's movement keys the game has down */
    unsigned held;                 /* the translator's keys the game has down */
    int active, turn_run;
    unsigned last_turn;            /* C3_LEFT or C3_RIGHT: the side of the last turn key held while acting, 0 none */
} c3_t;

/* 1 and the screen angle (radians: 0 away from the camera, +pi/2 screen
 * right), or 0. The stick wins; otherwise keys | dpad | script, opposite
 * directions cancelling, gives one of 8. */
int      c3_intent(const c3_t *c, float *angle);
/* A physical key: `dir` its screen direction, `ctrl` the C3_* control it is in
 * GTA2 (either may be 0). Returns 1 when the host takes it (the game never sees
 * it), 0 when it passes to the game. */
int      c3_key(c3_t *c, unsigned dir, unsigned ctrl, int down);
/* The pad's left stick and dpad (C3_* bits) this pump: the changes to send
 * (none while the translator is active). */
int      c3_pad(c3_t *c, int16_t lx, int16_t ly, unsigned dpad, c3_key_t out[8]);
/* Once a world tick: `may_act` the translator may drive the ped, `a` its
 * Ang16, `cam_yaw` the shown camera's heading (gta2_view3d_cam.h). Returns the
 * changes to send, ups first.
 * - Not acting: the game is brought to phys | pad_keys and the translator lets go.
 * - Acting: req = the intent's heading; e = req - (a + the step the held turn
 *   key has already asked for), in (-720, 720]. A held turn key keeps its side
 *   while e is within C3_WRAP_BAND of the half-turn wrap. The turn key is none
 *   within C3_SETTLE, and none for a turn against the last one within
 *   C3_REVERSE; else LEFT for e > 0, RIGHT for e < 0. UP while |e| < C3_WALK_MAX.
 * - It sends every up a tick needs but at most one down, and none with an up
 *   (C19): GTA2 reads one event a tick (C18), so a single change lands in the
 *   tick it is sent and the one-tick prediction holds. A tick that sends two
 *   ups (the intent gone, or swung past C3_WALK_MAX) is not exact: the second
 *   up, and a down sent the tick after, reach the game a tick late, so the
 *   ramp runs a tick ahead of the game's for that turn. The cost is an early
 *   release and a press again on the same side; C3_REVERSE keeps it from
 *   becoming a flip. */
int      c3_tick(c3_t *c, int may_act, uint16_t a, float cam_yaw, c3_key_t out[8]);
/* c3_tick's error for the intent at screen angle `ang` (radians), before the
 * wrap band: e = req - (a + the step the held turn key has already asked for),
 * in (-720, 720]; `req` (may be NULL) the intent's Ang16 heading. The one rule
 * both c3_tick and the host's log use. */
int      c3_error(const c3_t *c, uint16_t a, float cam_yaw, float ang, int *req);
/* The host's own view of the keys after something the hooks did not see (the
 * option turned on, the F10 menu closed, focus regained): `keys` and `phys`
 * from the keyboard, `passed` the movement keys the game has down. A key the
 * game has down and nobody holds is released at the next tick. */
void     c3_resync(c3_t *c, unsigned keys, unsigned phys, unsigned passed);
/* The option turns off: the changes that leave the game with the hand's arrows
 * (`phys`) alone. The pad's keys go up, for gta_pad.c resumes from nothing held,
 * and the pad's and the translator's state is cleared (C8). */
int      c3_off(c3_t *c, c3_key_t out[8]);
int      c3_same_key(c3_bind_t a, c3_bind_t b);    /* equal as scan & 0x7F with extended = ext || scan & 0x80 */
int      c3_moves_default(const c3_bind_t b[12]);  /* 1: bindings 0-3 are the arrows up, down, left, right (0x48, 0x50, 0x4B, 0x4D, extended) */
/* Bit k: c3_key_scan[k] is bound to none of the 12, and is not one of GTA2's
 * debug keys (C and Home) while `debug_keys`, GTA2's do_debug_keys byte
 * (0x5EAD87), is nonzero (C16). */
unsigned c3_free_keys(const c3_bind_t b[12], int debug_keys);
/* The camera keys the host took (C3K_* bits, gta2_controls3d_host.c) after something its key hook did not see
 * (F10's menu closed: screen.c's menu eats the key-ups; focus came back). `phys`: the C3K_* keys held now;
 * `caps_locked`: Caps Lock's lock (SDL on macOS gives it as the key's down and up); `caps_game`: the game has a
 * Caps Lock down the hook passed; `may_take`: the camera keys GTA2 leaves free. A taken key now up is let go and
 * none is added, except Caps Lock, which follows its lock: kept or added while locked (added only when the host
 * may take it and the game has no down of it), let go when unlocked. */
unsigned c3_cam_resync(unsigned taken, unsigned phys, int caps_locked, int caps_game, unsigned may_take);
/* The 3D view's frames with GTA III's camera, as the game time moves or stands (C18). A draw that only repeats
 * a tick (the game time stands for a frame or two) keeps the mouse's and the stick's turn collected since the
 * last drain for the next frame that moves; a game time standing for more than C3_STILL_MS of host time (F6's
 * pause, a long stall) drops it. Zero-initialise. */
#define C3_STILL_MS 100
typedef struct { uint32_t since; int seen; } c3_still_t;   /* since: the host's clock (ms) at the last frame that moved */
/* Each frame: `moving` the game time moved (or the camera's first frame), `now_ms` the host's clock (ms, any
 * wrap). 1: drop the turn so far (the game time has stood for more than C3_STILL_MS); 0: use it (moving) or keep
 * it waiting (standing). */
int      c3_cam_still(c3_still_t *s, int moving, uint32_t now_ms);
int      c3_step(int run);                         /* the turn step after `run` ticks held: 20, 40, then 48; 0 for run 0 */
/* GTA2's own top-down view (the 2D view) never turns: the screen's up is north (-y) and its right east (+x), so its
 * yaw is 0 in gta2_view3d_cam.h's headings. Measured in the game (the church garden, the original controls): the ped
 * walking 2.1 blocks south (+y) and 0.3 east (+x) scrolled the city 320 pixels up the 1080-line screen and a little
 * left (docs/macos.md, "2D walking"). */
#define C3_YAW_2D 0.0f
/* The option that walks the ped on foot, and the camera's yaw it walks by. With the 3D view drawn (`drawn`), "3D
 * controls" governs: `controls3d` GTA III, and GTA III's camera on the ped (`cam_ok`, its yaw `cam_yaw`). Without
 * it, "2D walking": `walk2d` the screen's direction, by C3_YAW_2D. 1 and *yaw: the translator may walk the ped;
 * 0 and *why: the game's own controls. */
int      c3_walk_view(int drawn, int controls3d, int cam_ok, float cam_yaw, int walk2d, float *yaw, const char **why);

#endif
