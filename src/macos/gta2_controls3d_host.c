/*
 * gta2_controls3d_host.c - GTA III controls for GTA2's 3D view: the host's
 * side, on the game's thread (see gta2_controls3d_host.h).
 *
 * GTA2's 12 controls (sub_0044BF30, the bindings' loader): binding i keeps
 * the scan code's low byte at [0x5E8F5C + 4i] and the extended bit at
 * [0x5E8F1C + 4i]; the registry's default for it is the dword
 * [0x591E9C + 4i]. Read through gta2_replay_read_at, never written.
 *
 * Every state here is touched only on the game's thread (C14): the key hook
 * (screen.c's, inside the pump), the pad's hook (gta_pad_pump), the pump
 * (frame_pump), the tick (the lift's sub_00445A20), the 3D pass and the
 * script's queued items (gta2_main.c's window_pump).
 *
 * The translator (gta2_controls3d.c) owns GTA2's four arrows while the option
 * is "GTA III": the hand's arrows and its free W A S D pass through c3_key,
 * the pad's left stick and dpad through c3_pad, the tick script's mc-* through
 * gta2_controls3d_script; once a world tick c3_tick turns the screen's
 * direction into GTA2's up, left and right. Its changes go in through
 * hle_input_key, the keyboard's own path. `g_on` is when c3 holds the keys'
 * state: set after a resync, at the first pump the option is on and F10's
 * menu closed; cleared, its keys handed back (c3_off, C8), by the first hook
 * that sees the option off.
 */
#include <math.h>
#ifdef __ANDROID__
#include <pthread.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "gta2_controls3d.h"
#include "gta2_controls3d_host.h"
#include "gta2_view3d.h"
#include "gta_keys.h"

#define KEYS_SCAN_VA    0x005E8F5Cu
#define KEYS_EXT_VA     0x005E8F1Cu
#define KEYS_DEFAULT_VA 0x00591E9Cu
/* do_debug_keys: the registry's, read once at start (0x00451D48); GTA2 acts
 * on C and Home only while it is nonzero (stage0.md, C16). */
#define DEBUG_KEYS_VA   0x005EAD87u
/* The game's state word, [[0x5EB4FC]+0]: F6's pause writes 2 (0x0045A6E6) and
 * 1 back (0x0045BA69); Esc's quit prompt leaves it 1 (stage0.md, C17). */
#define GAME_VA         0x005EB4FCu
#define GAME_PAUSED     2u
/* The player, [[0x5EB4FC]+0x38] (0x004C5F35): its control mode +0x68, 0 in
 * control (the table at 0x4A81CC switches on it); its ped +0x2C4 (0x004A7FA2);
 * the ped's car +0x16C (sub_00416B60) and its heading [[ped+0x168]+0x40]
 * (Ang16, gta2_view3d.m). The quit prompt, the byte [player+0x78A] (C17): Esc
 * (sub_004A7010's DIK 0x01 case, 0x004A7053, single player) sets it in
 * sub_004C5F60 (0x004C5F64, called at 0x004A708D); while it is set the next
 * Enter or Esc goes to the prompt (sub_004C5F30 at 0x004C5F38, sub_004C8690
 * from 0x004A7029), which clears it at 0x004C86A8 (Enter: quit) or 0x004C86F8
 * (Esc: back); the player's constructor zeroes it (0x004A85CF). The world
 * ticks on under it (stage0.md). */
#define PLAYER_OFF      0x38u
#define MODE_OFF        0x68u
#define PED_OFF         0x2C4u
#define PROMPT_OFF      0x78Au
#define CAR_OFF         0x16Cu
#define PHYS_OFF        0x168u
#define HEADING_OFF     0x40u
#define STILL_MS        250u                 /* the pause guard: a world tick standing this long while the translator acts */
#define MOVE_LOG_MAX    200                  /* translator on/off lines a run */
#define PI_F            3.14159265358979f
#define STICK_DEAD      4500                 /* the right stick's dead zone (~14%) */
#define CAM_KEYS        (1u << C3K_Q | 1u << C3K_E | 1u << C3K_R | 1u << C3K_C | 1u << C3K_HOME | 1u << C3K_CAPS)

int  gta_menu_gta2_controls3d(void);                                          /* gta_menu.c */
int  gta_menu_gta2_walk2d(void);
void gta_menu_gta2_cam3d(float *mouse_deg, float *stick_deg_s, int *invert_y);
extern void (*gta_pad_cam_hook)(int16_t rx, int16_t ry, unsigned buttons);   /* gta_pad.c */

static int g_log = -1;                   /* GTA2_3D_CTRL_LOG, read at the first tick */
static uint32_t g_last = ~0u;            /* the last tick seen */
static int g_audit;                      /* GTA2_SCRIPTED_INPUT_ONLY: the script's input alone, focus or not */
static int g_want_seen = -1;             /* the option as last logged */
static int g_walk_seen = -1;             /* move_wanted() as last logged */

/* GTA2's bindings, read at the first tick of each game the option is on in. */
static int g_bind_read, g_bind_ok;
static unsigned g_free;                  /* c3_key_scan bits no control is bound to */

/* The camera's input, drained by gta2_controls3d_cam_input. */
static float g_turn_yaw, g_turn_pitch;   /* radians since the last drain */
static int g_centre, g_dist = 1;         /* a centre press; the distance, 0 near .. 2 far, middle at start */
static int g_set_yaw;                    /* host-camyaw's, for the next drain */
static float g_set_yaw_to;
static unsigned g_keys_down;             /* C3K_* bits: the camera keys the host took down */
static int g_mid, g_pad_r3;              /* the middle button and R3, held: look behind */
static unsigned g_pad_btn;               /* the pad's camera buttons last pump */
static uint32_t g_pad_t;                 /* the pad hook's last call, ms */
static int g_live;                       /* the camera takes the mouse and the stick: active, the menu closed, not paused */
static float g_mouse_deg = 0.15f, g_stick_deg = 180.0f;
static int g_invert;

/* The relative mouse (C7): dinput.c asks once per change for an exclusive
 * mouse (`was`), so the host's wish and the game's are joined here. */
static void (*g_rel_saved)(int on);
static int g_rel_game, g_rel_host;
static int g_raw_x, g_raw_y, g_raw_ok;
/* What the key hook cannot see (I1): F10's menu eats every key-up while open,
 * and focus can go and come back; the host's keyboard state is read again then. */
static int g_menu_was, g_focus_was;
static int g_caps_game;                  /* the game has a Caps Lock down the hook passed */

/* The key hook F10's was (gta_menu.c's menu_key). */
static int (*g_prev_key)(int sdl_scancode, int down);
extern int (*gta_pad_move_hook)(int16_t lx, int16_t ly, unsigned dpad);      /* gta_pad.c */
extern int (*gta_pad_triggers_drive)(void);                                  /* gta_pad.c */

#ifdef __ANDROID__
/* The touch overlay's camera (TouchPad.java, through gta2_android_touch.c's JNI, on the UI thread): its drags and
 * buttons, taken by the next gta2_controls3d_cam_input under the lock; and what the overlay asks back to pick its
 * layout (gta2_controls3d_state_bits), set each frame. */
static pthread_mutex_t g_touch_lock = PTHREAD_MUTEX_INITIALIZER;
static float g_touch_yaw, g_touch_pitch;
static int g_touch_centre, g_touch_dist_step, g_touch_behind;
static _Atomic int g_state_bits;
#endif

/* The translator. */
static c3_t g_c3;
static int g_on;                         /* c3 holds the movement keys' state (see the top) */
static int g_moves_ok;                   /* GTA2's controls 0-3 are the arrows (c3_moves_default) */
static uint32_t g_tick_ms;               /* the host's clock at the last new world tick */
static int g_act_seen = -1, g_act_lines; /* the translator as last logged; the lines so far */
static c3_still_t g_still;               /* the 3D view's standing frames (C18) */
static int g_vk[4], g_scan[4];           /* gta_keys_lookup's up, down, left and right, by C3_* bit */
static int g_keys_ok;                    /* all four found: without them the translator stays off (no key sent as vk 0) */
static unsigned g_arrows, g_wasd;        /* the directions the hand's arrows and free W A S D hold (C3_* bits) */
static unsigned g_wasd_taken, g_wasd_passed;   /* C3K_W..C3K_D: the downs the key hook took, and passed */

int gta2_controls3d_wanted(void) { return gta_menu_gta2_controls3d(); }
/* The translator holds the movement keys: with the 3D view drawn while "3D controls" is GTA III, without it while
 * "2D walking" is the screen's direction (c3_walk_view). */
static int move_wanted(void) { return gta2_view3d_drawn() ? gta2_controls3d_wanted() : gta_menu_gta2_walk2d(); }
static int active(void) { return gta2_controls3d_wanted() && gta2_view3d_drawn(); }   /* mode C */

static void rel_send(void) { if (g_rel_saved) g_rel_saved(g_rel_game || g_rel_host); }
static void rel_wrap(int on) { g_rel_game = on != 0; rel_send(); }   /* the game's wish; with "GTA 2" it passes unchanged */

static int paused(void) {
    uint32_t game = 0, word = 0;
    return gta2_replay_read_at(GAME_VA, 0, &game, 4) && gta2_replay_read_at(game, 0, &word, 4) && word == GAME_PAUSED;
}
static int focused(void) {
#ifdef __ANDROID__
    return 1;
#else
    SDL_Window *w = hle_screen_sdl_window();
    return w && (SDL_GetWindowFlags(w) & SDL_WINDOW_INPUT_FOCUS);
#endif
}

static void log_option(void) { fprintf(stderr, "[3d] controls: %s\n", g_want_seen ? "GTA III" : "GTA 2"); }

static int bit_index(unsigned ctrl) { return ctrl == C3_UP ? 0 : ctrl == C3_DOWN ? 1 : ctrl == C3_LEFT ? 2 : 3; }
/* c3's changes into the game, the keyboard's way. */
static void send_keys(const c3_key_t *out, int n) {
    for (int i = 0; i < n; i++) {
        int k = bit_index(out[i].ctrl);
        hle_input_key(out[i].down, (uint32_t)g_vk[k], (uint32_t)g_scan[k]);
    }
}
static void log_act(int act, uint32_t tick, const char *why) {
    if (act == g_act_seen) return;
    g_act_seen = act;
    if (g_act_lines >= MOVE_LOG_MAX) {            /* said once, then silent */
        if (g_act_lines == MOVE_LOG_MAX) g_act_lines++, fprintf(stderr, "[3d] controls: translator: further on/off lines suppressed\n");
        return;
    }
    g_act_lines++;
    if (act) fprintf(stderr, "[3d] controls: translator on (tick %u)\n", tick);
    else fprintf(stderr, "[3d] controls: translator off (tick %u): %s\n", tick, why);
}

/* The arrows the game has down (C3_* bits). */
static unsigned game_arrows(void) {
    static const uint32_t vk[4] = { 0x26, 0x28, 0x25, 0x27 };   /* VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT */
    unsigned passed = 0;
    for (int i = 0; i < 4; i++) if (hle_input_vk(vk[i]) & 0x80) passed |= 1u << i;
    return passed;
}
/* The hand's arrows and free W A S D held on the keyboard now (none in audit
 * mode: physical keys stay out), and the arrows the game has down; the key
 * hook's own record of them brought to the same. */
static void move_state(unsigned *keys, unsigned *phys, unsigned *passed) {
    static const SDL_Scancode arrow[4] = { SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT };
    static const SDL_Scancode wasd[4] = { SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D };
    static const int wasd_k[4] = { C3K_W, C3K_S, C3K_A, C3K_D };
    static const uint32_t wasd_vk[4] = { 'W', 'S', 'A', 'D' };
    *phys = *passed = g_wasd = 0;
    const Uint8 *kb = g_audit ? NULL : SDL_GetKeyboardState(NULL);
    for (int i = 0; i < 4; i++) {
        unsigned bit = 1u << i, kbit = 1u << wasd_k[i];   /* C3_UP, C3_DOWN, C3_LEFT, C3_RIGHT; its W A S D */
        if (kb && kb[arrow[i]]) *phys |= bit;
        g_wasd_taken &= ~kbit, g_wasd_passed &= ~kbit;
        if (kb && kb[wasd[i]] && g_bind_ok && (g_free & kbit)) {   /* a free W A S D held: its up goes where the game says its down went */
            g_wasd |= bit;
            if (hle_input_vk(wasd_vk[i]) & 0x80) g_wasd_passed |= kbit;
            else g_wasd_taken |= kbit;
        }
    }
    g_arrows = *phys, *keys = *phys | g_wasd;
    *passed = game_arrows();
}
static void move_resync(void) {
    unsigned keys, phys, passed;
    move_state(&keys, &phys, &passed);
    c3_resync(&g_c3, keys, phys, passed);
}
/* The option went off: c3's keys handed back before anyone else sends one (C8). */
static void move_off(void) {
    if (!g_on || move_wanted()) return;
    /* What the game has down, and the hand's arrows: SDL's now, so one let go in
     * F10's menu goes up. With the menu open, the key hook's own record
     * instead: the menu eats downs and ups alike, and an arrow pressed there
     * must not go down now, its up eaten too, with no resync to follow while
     * the option is off. The game then has what the hook saw, as with "GTA 2". */
    if (!g_audit && hle_screen_menu_open()) c3_resync(&g_c3, g_c3.keys, g_c3.phys, game_arrows());
    else if (!g_audit) move_resync();
    c3_key_t out[8];
    int n = c3_off(&g_c3, out);
    send_keys(out, n);
    g_on = 0;
    if (g_act_seen > 0) log_act(0, g_last, gta2_view3d_drawn() ? "the 3D controls are GTA 2's" : "2D walking is GTA 2's");
}
/* The option is on and F10's menu closed: c3 takes the keys' state from the
 * keyboard and the game (after gta_pad's first hooked pump sent its ups). */
static void move_on(void) {
    move_resync();
    g_on = 1, g_act_seen = -1;
}

static void log_bindings(void) {
    for (unsigned i = 0; i < 12; i++) {
        uint32_t scan = 0, ext = 0, def = 0;
        int ok = gta2_replay_read_at(KEYS_SCAN_VA, 4 * i, &scan, 4) && gta2_replay_read_at(KEYS_EXT_VA, 4 * i, &ext, 4)
                 && gta2_replay_read_at(KEYS_DEFAULT_VA, 4 * i, &def, 4);
        if (ok) fprintf(stderr, "[3d] controls: GTA2's keys: %u scan 0x%02X ext %u (default 0x%02X)\n", i, scan, ext, def);
        else fprintf(stderr, "[3d] controls: GTA2's keys: %u unreadable\n", i);
    }
}

/* The camera keys GTA2 leaves free, from its 12 bindings and the debug flag. */
static void read_bindings(void) {
    static const char *const name[C3K_COUNT] = { "W", "A", "S", "D", "Q", "E", "R", "C", "Home", "CapsLock" };
    c3_bind_t b[12];
    uint8_t debug = 0;
    int ok = gta2_replay_read_at(DEBUG_KEYS_VA, 0, &debug, 1);
    for (unsigned i = 0; i < 12 && ok; i++) {
        uint32_t scan = 0, ext = 0;
        ok = gta2_replay_read_at(KEYS_SCAN_VA, 4 * i, &scan, 4) && gta2_replay_read_at(KEYS_EXT_VA, 4 * i, &ext, 4);
        b[i].scan = (uint8_t)scan, b[i].ext = ext != 0;
    }
    g_bind_read = 1, g_bind_ok = ok;
    if (!ok) {
        g_free = 0, g_moves_ok = 0;
        fprintf(stderr, "[3d] controls: GTA III: GTA2's key bindings are unreadable; no camera key taken\n");
        return;
    }
    g_free = c3_free_keys(b, debug != 0);
    g_moves_ok = g_keys_ok && c3_moves_default(b);
    g_menu_was = 1;                               /* the keys read again at the next pump, now that the free ones are known */
    if (g_on) move_resync();                      /* the free W A S D, now known */
    unsigned unbound = c3_free_keys(b, 0);
    char taken[96] = "", left[160] = "";
    for (int k = C3K_Q; k <= C3K_CAPS; k++) {
        char *to = (g_free >> k & 1) ? taken : left;
        size_t n = strlen(to), room = to == taken ? sizeof taken : sizeof left;
        snprintf(to + n, room - n, "%s%s%s", n ? " " : "", name[k],
                 !(g_free >> k & 1) && (unbound >> k & 1) ? " (GTA2's debug keys are on)" : "");
    }
    fprintf(stderr, "[3d] controls: GTA III: camera keys taken: %s; left to the game (bound in its controls): %s\n",
            taken[0] ? taken : "none", left[0] ? left : "none");
    if (g_keys_ok && !g_moves_ok)
        fprintf(stderr, "[3d] controls: GTA2's movement keys are not the arrows; the translator stays off\n");
}

/* The first reason the translator may not drive the ped this tick, or NULL
 * with its Ang16 and the shown camera's yaw. */
static const char *may_act(uint16_t *a, int *have_a, float *yaw) {
    *yaw = NAN, *have_a = 0;
    uint32_t game = 0, player = 0, mode = 0, ped = 0, car = 0, phys = 0;
    uint8_t prompt = 0;
    float cam = 0;
    const char *why = NULL;
    int cam_ok = gta2_view3d_cam_yaw(&cam);
    if (!c3_walk_view(gta2_view3d_drawn(), gta2_controls3d_wanted(), cam_ok, cam, gta_menu_gta2_walk2d(), yaw, &why)) {
        *yaw = NAN;
        return why;
    }
    if (!gta2_replay_read_at(GAME_VA, 0, &game, 4) || !gta2_replay_read_at(game, PLAYER_OFF, &player, 4)
        || !gta2_replay_read_at(player, MODE_OFF, &mode, 4))
        return "the player is unreadable";
    if (mode != 0) return "the player is not in control";
    if (!gta2_replay_read_at(player, PED_OFF, &ped, 4) || !ped) return "no ped";
    if (!gta2_replay_read_at(ped, CAR_OFF, &car, 4)) return "the ped is unreadable";
    if (car) return "in a car";
    if (!gta2_replay_read_at(ped, PHYS_OFF, &phys, 4) || !gta2_replay_read_at(phys, HEADING_OFF, a, 2))
        return "the heading is unreadable";
    *have_a = 1;
    if (!gta2_replay_read_at(player, PROMPT_OFF, &prompt, 1)) return "the quit prompt is unreadable";
    if (prompt) return "the quit prompt is open";
    if (hle_screen_menu_open()) return "the F10 menu is open";
    if (!g_moves_ok) return "GTA2's movement keys are not the arrows";
    if (!g_audit && !focused()) return "the window has no focus";
    return NULL;
}

/* Once a world tick, with c3 holding the keys: GTA2's up, left and right. */
static void move_tick(uint32_t tick) {
    uint16_t a = 0;
    int have_a;
    float yaw;
    const char *why = may_act(&a, &have_a, &yaw);
    int act = why == NULL;
    if (g_log) {                                  /* the state the decision starts from; "-" for what is not known */
        float ang = 0;
        char si[16] = "-", sy[16] = "-", sa[16] = "-", sr[16] = "-", se[16] = "-";
        int intent = c3_intent(&g_c3, &ang);
        if (intent) snprintf(si, sizeof si, "%.3f", (double)ang);
        if (!isnan(yaw)) snprintf(sy, sizeof sy, "%.4f", (double)yaw);
        if (have_a) snprintf(sa, sizeof sa, "%u", (unsigned)a);
        if (act && intent) {                      /* c3_tick's own error, before its wrap band (a left intent is negative) */
            int req, e = c3_error(&g_c3, a, yaw, ang, &req);
            snprintf(sr, sizeof sr, "%d", req), snprintf(se, sizeof se, "%d", e);
        }
        fprintf(stderr, "[ctrl3d] tick %u act %d intent %s yaw %s a %s req %s e %s held %#x passed %#x\n", tick, act, si, sy,
                sa, sr, se, g_c3.held, g_c3.passed);
    }
    c3_key_t out[8];
    int n = c3_tick(&g_c3, act, a, yaw, out);
    send_keys(out, n);
    log_act(act, tick, why);
}

void gta2_controls3d_tick(uint32_t tick) {
    if (g_log < 0) g_log = getenv("GTA2_3D_CTRL_LOG") != NULL;
    move_off();
    if (!g_log && !move_wanted() && !gta2_controls3d_wanted()) return;
    if (tick == g_last) return;
    int new_game = g_last == ~0u || tick < g_last;   /* the counter restarted */
    g_last = tick;
    if (new_game) g_bind_read = 0;
    if (g_log && new_game) log_bindings();
    if ((move_wanted() || gta2_controls3d_wanted()) && !g_bind_read) read_bindings();
    g_tick_ms = hle_ticks_ms();
    if (g_on) move_tick(tick);
}

void gta2_controls3d_script(unsigned dirs, int down) {
    dirs &= C3_UP | C3_DOWN | C3_LEFT | C3_RIGHT;
    if (down) g_c3.script |= dirs;
    else g_c3.script &= ~dirs;
}

static int key_index(int sc) {
    switch (sc) {
    case SDL_SCANCODE_Q: return C3K_Q;
    case SDL_SCANCODE_E: return C3K_E;
    case SDL_SCANCODE_R: return C3K_R;
    case SDL_SCANCODE_C: return C3K_C;
    case SDL_SCANCODE_HOME: return C3K_HOME;
    case SDL_SCANCODE_CAPSLOCK: return C3K_CAPS;   /* on macOS: down as it locks, up as it unlocks */
    default: return -1;
    }
}
/* The hand's movement keys, while c3 holds their state: the arrows (their
 * screen direction and GTA2's control) and W A S D when GTA2 leaves them free
 * (a direction only). -1: not one of them. An arrow is c3's to take or pass
 * (it knows what the game has down); a W A S D is taken while the translator
 * acts, and its repeats and its up go where its down went. An arrow and a
 * W A S D on one direction hold it until both are up. */
static int move_key(int sc, int down) {
    unsigned dir, ctrl = 0;
    int k = -1;
    switch (sc) {
    case SDL_SCANCODE_UP: dir = ctrl = C3_UP; break;
    case SDL_SCANCODE_DOWN: dir = ctrl = C3_DOWN; break;
    case SDL_SCANCODE_LEFT: dir = ctrl = C3_LEFT; break;
    case SDL_SCANCODE_RIGHT: dir = ctrl = C3_RIGHT; break;
    case SDL_SCANCODE_W: dir = C3_UP, k = C3K_W; break;
    case SDL_SCANCODE_A: dir = C3_LEFT, k = C3K_A; break;
    case SDL_SCANCODE_S: dir = C3_DOWN, k = C3K_S; break;
    case SDL_SCANCODE_D: dir = C3_RIGHT, k = C3K_D; break;
    default: return -1;
    }
    if (k < 0) {
        g_arrows = down ? g_arrows | dir : g_arrows & ~dir;
        int took = c3_key(&g_c3, dir, ctrl, down);
        if (!down && (g_wasd & dir)) c3_key(&g_c3, dir, 0, 1);   /* a W A S D still holds the direction */
        return took;
    }
    unsigned bit = 1u << k;
    if (!down) {
        int took = (g_wasd_taken & bit) != 0;
        g_wasd_taken &= ~bit, g_wasd_passed &= ~bit;
        if (g_wasd & dir) {
            g_wasd &= ~dir;
            if (!(g_arrows & dir)) c3_key(&g_c3, dir, 0, 0);
        }
        return took;
    }
    if (g_wasd_taken & bit) return 1;             /* a repeat */
    if (g_wasd_passed & bit) return 0;
    if (!(g_bind_ok && (g_free & bit))) return -1;   /* bound in GTA2's controls: the game's */
    g_wasd |= dir;
    if (c3_key(&g_c3, dir, 0, 1)) g_wasd_taken |= bit;
    else g_wasd_passed |= bit;
    return (g_wasd_taken & bit) != 0;
}

/* F10's hook first; then the movement keys while c3 holds them; then, in mode
 * C, the camera keys GTA2 leaves free. A camera key taken down has its up
 * taken too, whatever happened in between. */
static int key_hook(int sdl_scancode, int down) {
    if (g_prev_key && g_prev_key(sdl_scancode, down)) return 1;
    move_off();
    if (g_on) {
        int took = move_key(sdl_scancode, down);
        if (took >= 0) return took;
    }
    int k = key_index(sdl_scancode);
    if (k < 0) return 0;
    unsigned bit = 1u << k;
    if (!down) {
        if (!(g_keys_down & bit)) {
            if (k == C3K_CAPS) g_caps_game = 0;
            return 0;
        }
        g_keys_down &= ~bit;
        return 1;
    }
    if (g_keys_down & bit) return 1;              /* a repeat */
    if (!active() || !g_bind_ok || !(g_free & bit & CAM_KEYS)) {
        if (k == C3K_CAPS) g_caps_game = 1;
        return 0;
    }
    g_keys_down |= bit;
    if (k == C3K_R) g_centre = 1;
    else if (k == C3K_C || k == C3K_HOME) g_dist = (g_dist + 1) % 3;
    return 1;
}

/* The right stick past the dead zone, -1..1, with a smooth blended curve for fine aim. */
static float stick(int16_t v) {
    int a = v < 0 ? -(int)v : v;
    if (a <= STICK_DEAD) return 0;
    float f = (float)(a - STICK_DEAD) / (float)(32767 - STICK_DEAD);
    f = f > 1 ? 1 : f;
    f = f * (0.4f + 0.6f * f);
    return v < 0 ? -f : f;
}
/* gta_pad.c's camera hook: the right stick turns, R3 looks behind, L3
 * centres, Back steps the distance. */
static void pad_cam(int16_t rx, int16_t ry, unsigned buttons) {
    uint32_t now = hle_ticks_ms();
    float dt = g_pad_t ? (float)(now - g_pad_t) / 1000.0f : 0;
    g_pad_t = now;
    unsigned pressed = buttons & ~g_pad_btn;
    g_pad_btn = buttons;
    if (!gta2_controls3d_wanted()) { g_pad_r3 = 0; return; }
    g_pad_r3 = g_live && (buttons & 1);
    if (!g_live) return;
    if (pressed & 2) g_centre = 1;
    if (pressed & 4) g_dist = (g_dist + 1) % 3;
    if (dt > 0.1f) dt = 0.1f;                     /* a stall turns on, not in one step */
    float k = g_stick_deg * PI_F / 180.0f * dt;
    g_turn_yaw += stick(rx) * k;
    g_turn_pitch += stick(ry) * k * (g_invert ? -1.0f : 1.0f);
}

/* gta_pad.c's move hook: the left stick and the dpad are c3's while the
 * option is on. The pump the option comes on, c3 does not hold the keys yet:
 * the stick sends nothing, gta_pad sends its ups, and the pump's resync
 * (move_on) starts c3 from what the game then has down (C8). */
static int pad_move(int16_t lx, int16_t ly, unsigned dpad) {
    move_off();
    if (!g_keys_ok || !move_wanted()) return 0;   /* no keys to send: gta_pad keeps its own */
    if (g_on) {
        c3_key_t out[8];
        int n = c3_pad(&g_c3, lx, ly, dpad, out);
        send_keys(out, n);
    }
    return 1;
}

/* 1: the player is in a car now (mode 0, his ped's car set), by checked reads. */
static int player_in_car_live(void) {
    uint32_t game = 0, player = 0, mode = 0, ped = 0, car = 0;
    if (!gta2_replay_read_at(GAME_VA, 0, &game, 4) || !gta2_replay_read_at(game, PLAYER_OFF, &player, 4)
        || !gta2_replay_read_at(player, MODE_OFF, &mode, 4) || mode != 0)
        return 0;
    if (!gta2_replay_read_at(player, PED_OFF, &ped, 4) || !ped) return 0;
    if (!gta2_replay_read_at(ped, CAR_OFF, &car, 4)) return 0;
    return car != 0;
}

/* gta_pad.c's trigger hook: RT and LT are gas and brake (the dpad's up and down, through pad_move) while the option is
 * "GTA III", the 3D view is drawn, the menu is closed and the player drives; otherwise they stay Special 3 and 2. */
static int triggers_drive_hook(void) {
    return g_keys_ok && gta2_controls3d_wanted() && gta2_view3d_drawn() && !hle_screen_menu_open() && player_in_car_live();
}

#ifdef __ANDROID__
void gta2_controls3d_touch_look(float d_yaw, float d_pitch) {
    if (!isfinite(d_yaw) || !isfinite(d_pitch)) return;
    pthread_mutex_lock(&g_touch_lock);
    g_touch_yaw += d_yaw;
    g_touch_pitch += d_pitch;
    pthread_mutex_unlock(&g_touch_lock);
}

void gta2_controls3d_touch_cam(int action) {
    pthread_mutex_lock(&g_touch_lock);
    if (action == GTA2_TOUCH_CAM_DIST) g_touch_dist_step++;
    else if (action == GTA2_TOUCH_CAM_CENTRE) g_touch_centre = 1;
    else if (action == GTA2_TOUCH_CAM_BEHIND_DOWN) g_touch_behind = 1;
    else if (action == GTA2_TOUCH_CAM_BEHIND_UP) g_touch_behind = 0;
    pthread_mutex_unlock(&g_touch_lock);
}

int gta2_controls3d_state_bits(void) {
    return g_state_bits;
}

/* Each frame: what the overlay reads back, and its camera input dropped while the camera is not the player's. */
static void touch_frame(int want, int live) {
    g_state_bits = (gta2_view3d_drawn() ? GTA2_TOUCH_3D : 0) | (player_in_car_live() ? GTA2_TOUCH_IN_CAR : 0)
                 | (hle_screen_menu_open() ? GTA2_TOUCH_MENU : 0) | (want ? GTA2_TOUCH_GTA3 : 0);
    if (live) return;
    pthread_mutex_lock(&g_touch_lock);
    g_touch_yaw = g_touch_pitch = 0;
    g_touch_centre = g_touch_dist_step = g_touch_behind = 0;
    pthread_mutex_unlock(&g_touch_lock);
}

/* The overlay's input since the last update, taken: its drag added to the turn (its pitch as the mouse's, F10's invert
 * applied), a distance step and a centre as the pad's Back and L3. Returns 1 while its look-behind is held. */
static int touch_take(void) {
    pthread_mutex_lock(&g_touch_lock);
    float ty = g_touch_yaw, tp = g_touch_pitch;
    int tc = g_touch_centre, td = g_touch_dist_step, tb = g_touch_behind;
    g_touch_yaw = g_touch_pitch = 0;
    g_touch_centre = g_touch_dist_step = 0;
    pthread_mutex_unlock(&g_touch_lock);
    if (td > 0) g_dist = (g_dist + td) % 3;
    if (tc) g_centre = 1;
    g_turn_yaw += ty;
    g_turn_pitch += tp * (g_invert ? -1.0f : 1.0f);
    return tb;
}
#endif

void gta2_controls3d_start(void) {
    static const char *const name[4] = { "up", "down", "left", "right" };
    g_keys_ok = 1;
    for (int i = 0; i < 4 && g_keys_ok; i++) g_keys_ok = gta_keys_lookup(name[i], &g_vk[i], &g_scan[i]);
    if (!g_keys_ok) fprintf(stderr, "[3d] controls: GTA_KEYS has no arrow keys; the translator stays off\n");
    g_audit = getenv("GTA2_SCRIPTED_INPUT_ONLY") != NULL;
    gta_menu_gta2_cam3d(&g_mouse_deg, &g_stick_deg, &g_invert);
    g_prev_key = hle_screen_key_hook;
    hle_screen_key_hook = key_hook;
    g_rel_saved = hle_input_relative_hook;
    hle_input_relative_hook = rel_wrap;
    gta_pad_cam_hook = pad_cam;
    gta_pad_move_hook = pad_move;
    gta_pad_triggers_drive = triggers_drive_hook;
    g_want_seen = gta2_controls3d_wanted();
    log_option();
}

/* The camera keys as the keyboard holds them now, after the menu closed or
 * focus came back (outside audit mode: the script's ups reach the hook). */
static void keys_resync(void) {
    static const SDL_Scancode sc[C3K_COUNT] = { [C3K_Q] = SDL_SCANCODE_Q, [C3K_E] = SDL_SCANCODE_E, [C3K_R] = SDL_SCANCODE_R,
                                                [C3K_C] = SDL_SCANCODE_C, [C3K_HOME] = SDL_SCANCODE_HOME };
    const Uint8 *kb = SDL_GetKeyboardState(NULL);
    unsigned phys = 0;
    for (int k = C3K_Q; k <= C3K_HOME; k++) if (kb[sc[k]]) phys |= 1u << k;
    unsigned was = g_keys_down;
    g_keys_down = c3_cam_resync(g_keys_down, phys, (SDL_GetModState() & KMOD_CAPS) != 0, g_caps_game,
                                g_bind_ok ? g_free & CAM_KEYS : 0);
    if (g_keys_down != was) fprintf(stderr, "[3d] controls: camera keys resynced (%#x to %#x)\n", was, g_keys_down);
    if (g_on) move_resync();                      /* the arrows let go while the menu ate their ups (C5) */
}

/* The pause guard: while the translator acts, its keys go up at once when
 * ticks stop coming (F6's pause, a stall), the menu opens or focus goes; the
 * next tick that may act takes over again. */
static void move_guard(void) {
    if (!g_c3.active) return;
    const char *why = hle_screen_menu_open() ? "the F10 menu is open"
                    : !g_audit && !focused() ? "the window has no focus"
                    : paused() ? "the game is paused"
                    : hle_ticks_ms() - g_tick_ms > STILL_MS ? "the world tick stood 250 ms" : NULL;
    if (!why) return;
    c3_key_t out[8];
    int n = c3_tick(&g_c3, 0, 0, 0, out);
    send_keys(out, n);
    log_act(0, g_last, why);
}

void gta2_controls3d_frame(void) {
    int want = gta2_controls3d_wanted(), walk = move_wanted();
    move_off();
    if (want != g_want_seen) {
        g_want_seen = want;
        log_option();
        if (want) g_bind_read = 0;               /* read again at the next tick: the controls may have changed while off */
        g_menu_was = 1, g_focus_was = 0;          /* turned on: the keys read at the first pump the menu is closed */
    }
    if (walk != g_walk_seen) {                    /* the 3D view shown or hidden, or either option changed */
        fprintf(stderr, "[controls] on foot: %s (%s view)\n", walk ? "the screen's direction" : "GTA 2's",
                gta2_view3d_drawn() ? "3D" : "2D");
        g_walk_seen = walk;
        if (walk) g_bind_read = 0, g_menu_was = 1, g_focus_was = 0;
    }
    if ((want || walk) && !g_audit) {
        int menu = hle_screen_menu_open(), focus = focused();
        if (!menu && (g_menu_was || (focus && !g_focus_was))) keys_resync();
        g_menu_was = menu, g_focus_was = focus;
    }
    if (walk && g_keys_ok && !g_on && (g_audit || !hle_screen_menu_open())) move_on();
    move_guard();
    int live = want && gta2_view3d_drawn() && !hle_screen_menu_open() && !paused();
    if (live != g_rel_host) g_rel_host = live, rel_send();
    g_live = live;
#ifdef __ANDROID__
    touch_frame(want, live);
#endif
    if (!live) {                                  /* the mouse let go: its movement is not the camera's */
        g_raw_ok = 0, g_mid = 0, g_turn_yaw = g_turn_pitch = 0;
        return;
    }
    int x, y;
    hle_input_raw(&x, &y);
    if (g_raw_ok && (g_audit || focused())) {
        float k = g_mouse_deg * PI_F / 180.0f;
        g_turn_yaw += (float)(x - g_raw_x) * k;
        g_turn_pitch += (float)(y - g_raw_y) * k * (g_invert ? -1.0f : 1.0f);
    }
    g_raw_x = x, g_raw_y = y, g_raw_ok = 1;
    g_mid = (hle_input_vk(0x04) & 0x80) != 0;     /* VK_MBUTTON */
}

void gta2_controls3d_cam_input(int in_car, v3d_cam_in_t *out) {
    c3_cam_still(&g_still, 1, hle_ticks_ms());
    memset(out, 0, sizeof *out);
    int behind = 0;
#ifdef __ANDROID__
    behind = touch_take();                        /* the overlay's drag joins the mouse's turn; its buttons as the pad's */
#endif
    out->d_yaw = g_turn_yaw, out->d_pitch = g_turn_pitch;
    g_turn_yaw = g_turn_pitch = 0;
    int left = (g_keys_down >> C3K_Q) & 1, right = (g_keys_down >> C3K_E) & 1;
    if ((g_keys_down >> C3K_CAPS & 1) || g_mid || g_pad_r3 || behind) out->look = V3D_LOOK_BEHIND;
    else if (in_car && left != right) out->look = left ? V3D_LOOK_LEFT : V3D_LOOK_RIGHT;   /* the sides: in a car */
    out->centre = g_centre, g_centre = 0;
    out->dist = g_dist;
    out->set_yaw = g_set_yaw, out->yaw = g_set_yaw_to, g_set_yaw = 0;
}

void gta2_controls3d_cam_still(void) {
    if (c3_cam_still(&g_still, 0, hle_ticks_ms())) g_turn_yaw = g_turn_pitch = 0;
}

int gta2_controls3d_camyaw_of(const char *cmd, double *deg) {
    char *end;
    if (strncasecmp(cmd, "camyaw=", 7)) return 0;
    *deg = strtod(cmd + 7, &end);
    return end != cmd + 7 && !*end && isfinite(*deg);
}

void gta2_controls3d_host(const char *cmd) {
    double deg;
    if (gta2_controls3d_camyaw_of(cmd, &deg)) {
        g_set_yaw = 1, g_set_yaw_to = (float)(remainder(deg, 360.0) * (double)PI_F / 180.0);
        fprintf(stderr, "[3d] controls: host-camyaw: the camera to %.1f degrees\n", deg);
        return;
    }
    fprintf(stderr, "[3d] controls: no command '%s'\n", cmd);
}
