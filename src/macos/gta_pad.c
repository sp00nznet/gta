/* gta_pad.c -- an SDL2 gamepad mapped to the game's own keys, for the native
 * macOS host.
 *
 * The Windows remaster maps an Xbox controller through XInput onto the
 * game's key bindings (controller.ini, src/remaster/pad.c); here an
 * SDL_GameController is mapped onto the same bindings, synthesized as the
 * keyboard the game reads: win32hle's hle_input_key posts the WM_KEYDOWN /
 * WM_KEYUP a real keypress gives, with the binding's scan code, and the
 * game's WndProc cannot tell it from the keyboard.
 *
 * The bindings are GTA Settings' "Default Keys": the scan codes seeded into
 * the registry (main.c k_controls):
 *   turn left/right/forwards/backwards  arrows
 *   brake                              space
 *   enter/exit vehicle                 enter
 *   attack                             left ctrl
 *   next/previous weapon               X / Z
 *   special                            tab
 *
 * SDL's positions, so the same code serves every pad:
 *   Xbox    A vehicle, B attack, X brake, Y special
 *   PS5     cross vehicle, circle attack, square brake, triangle special
 * The stick and the dpad steer, the shoulders change weapon, Start (PS:
 * Options) is Esc. On a DualSense the touchpad opens the F10 settings menu.
 * The stick is a key past 12000 and lets it go under 8000.
 *
 * GTA2 (gta_pad_profile_gta2) reads the keyboard through DirectInput, which
 * tells the left Ctrl, Alt and Shift from the right ones: attack is the left
 * Ctrl there, and the triggers are its two more keys, Special 2 (left Alt)
 * and Special 3 (right Shift) -- its own defaults (0x591E9C in gta2.exe).
 * GTA2's profile also takes the stick at 7500 and lets it go under 5000 (the
 * 3D controls' translator, gta2_controls3d.h C3_STICK_ON/OFF, keeps the same
 * rule for the pad it hands back), and opens the F10 menu from Guide/Home and
 * from L3 and R3 pressed together too, for pads with no touchpad. GTA1 and
 * London keep 12000/8000 and the touchpad alone.
 *
 * A pad macOS has no mapping for (a Bluetooth pad SDL did not recognise,
 * which happens before its first input report) is mapped by hand from its
 * USB vendor and product ids, the way SDL's own database does. And a pad
 * that goes away mid-game is picked up again: the pump re-opens it.
 *
 * GTA2's 3D controls (gta2_controls3d_host.c) may hook three parts, NULL
 * otherwise (GTA1 never sets them): the left stick and the dpad
 * (gta_pad_move_hook), the right stick, R3, L3 and Back, read only while
 * gta_pad_cam_hook is set, and the triggers (gta_pad_triggers_drive: while it
 * says so, in a car in the 3D view, RT and LT are the dpad's up and down, gas
 * and brake as GTA III's, and not Special 3 and 2; a trigger still held when
 * it stops says nothing until let go). Every other button keeps the map above.
 */
#include <stdio.h>
#include <string.h>
#include <SDL2/SDL.h>

#include "win32hle.h"

/* The game's bindings: scan codes, and the virtual keys Windows pairs with
 * them (the game's WndProc reads both out of the message). */
typedef struct { uint32_t vk, scan; } gta_key_t;
static const gta_key_t k_up    = { 0x26, 0xC8 };
static const gta_key_t k_down  = { 0x28, 0xD0 };
static const gta_key_t k_left  = { 0x25, 0xCB };
static const gta_key_t k_right = { 0x27, 0xCD };
static const gta_key_t k_brake = { 0x20, 0x39 };
static const gta_key_t k_enter = { 0x0D, 0x1C };
static const gta_key_t k_atk   = { 0x11, 0x1D };
static const gta_key_t k_nextw = { 0x58, 0x2D };
static const gta_key_t k_prevw = { 0x5A, 0x2C };
static const gta_key_t k_spec  = { 0x09, 0x0F };
static const gta_key_t k_esc   = { 0x1B, 0x01 };
static const gta_key_t k_lctrl = { 0xA2, 0x1D };   /* GTA2: DirectInput's DIK_LCONTROL */
static const gta_key_t k_lalt  = { 0xA4, 0x38 };   /* GTA2's Special 2 */
static const gta_key_t k_rshift = { 0xA1, 0x36 };  /* GTA2's Special 3 */

static SDL_GameController *g_pad;

/* A button's state last pump: only the changes post messages, as a key does. */
enum { BTN_A, BTN_B, BTN_X, BTN_Y, BTN_LB, BTN_RB, BTN_START, BTN_STICK_UP, BTN_STICK_DOWN,
       BTN_STICK_LEFT, BTN_STICK_RIGHT, BTN_DPAD_UP, BTN_DPAD_DOWN, BTN_DPAD_LEFT, BTN_DPAD_RIGHT,
       BTN_TOUCH, BTN_LT, BTN_RT, BTN_COUNT };
static const gta_key_t *k_map[BTN_COUNT] = {
    [BTN_A] = &k_enter, [BTN_B] = &k_atk, [BTN_X] = &k_brake, [BTN_Y] = &k_spec,
    [BTN_LB] = &k_prevw, [BTN_RB] = &k_nextw, [BTN_START] = &k_esc,
    [BTN_STICK_UP] = &k_up, [BTN_STICK_DOWN] = &k_down, [BTN_STICK_LEFT] = &k_left, [BTN_STICK_RIGHT] = &k_right,
    [BTN_DPAD_UP] = &k_up, [BTN_DPAD_DOWN] = &k_down, [BTN_DPAD_LEFT] = &k_left, [BTN_DPAD_RIGHT] = &k_right,
};
static int g_held[BTN_COUNT];

/* The left stick (SDL's -32768..32767, y down) and the dpad (1 up, 2 down,
 * 4 left, 8 right) each pump: nonzero takes them, and they send no keys.
 * All zero once when the pad goes away. */
int (*gta_pad_move_hook)(int16_t lx, int16_t ly, unsigned dpad);
/* The right stick and the buttons 1 R3, 2 L3, 4 Back each pump; all zero
 * once when the pad goes away. */
void (*gta_pad_cam_hook)(int16_t rx, int16_t ry, unsigned buttons);
/* Each pump, with the move hook set: nonzero, RT and LT go to the move hook
 * as the dpad's up and down (gas and brake) instead of Special 3 and 2. */
int (*gta_pad_triggers_drive)(void);
static int g_moved;                             /* the move hook took the stick and the dpad last pump */
static int g_trig_wait[2];                      /* LT, RT: driven last; no Special until it is let go once */
static int g_stick_off = 8000, g_stick_on = 12000;   /* pad_axis's hysteresis: GTA2's profile lowers it */
static int g_menu_chord;                        /* GTA2's profile: Guide, or L3 and R3 together, open F10 too */
static const char *g_help = "A/cross the vehicle, B/circle attacks, X/square brakes, Y/triangle special, shoulders weapons";

/* GTA2's bindings: the left Ctrl attacks, the triggers are Special 2 and 3. */
void gta_pad_profile_gta2(void) {
    k_map[BTN_B] = &k_lctrl;
    k_map[BTN_LT] = &k_lalt;
    k_map[BTN_RT] = &k_rshift;
    g_stick_off = 5000, g_stick_on = 7500;      /* gta2_controls3d.h C3_STICK_OFF/ON */
    g_menu_chord = 1;
    g_help = "A/cross the vehicle, B/circle attacks, X/square jumps (brakes), Y/triangle special, "
             "shoulders weapons, triggers specials 2 and 3, Guide or L3+R3 the menu";
}

/* the F10 menu (gta_menu.c): the DualSense touchpad opens it */
void gta_menu_open(void);

static void set_key(const gta_key_t *k, int down) { hle_input_key(down, k->vk, k->scan); }

static void pad_button(int idx, int down) {
    if (idx < 0 || idx >= BTN_COUNT || g_held[idx] == down) return;
    g_held[idx] = down;
    if (k_map[idx]) set_key(k_map[idx], down);
    else if (idx == BTN_TOUCH && down) gta_menu_open();
}

/* The stick is two keys, one per axis, with hysteresis: a stick that leans
 * a little must not chatter between left and right. */
static void pad_axis(int axis, int16_t v, int neg_idx, int pos_idx) {
    const int OFF = g_stick_off, ON = g_stick_on;
    int neg = g_held[neg_idx], pos = g_held[pos_idx];
    if (axis == SDL_CONTROLLER_AXIS_LEFTX || axis == SDL_CONTROLLER_AXIS_LEFTY) {
        if (v <= -ON && !neg) { pad_button(neg_idx, 1); if (pos) pad_button(pos_idx, 0); }
        else if (v >= ON && !pos) { pad_button(pos_idx, 1); if (neg) pad_button(neg_idx, 0); }
        else if (neg && v > -OFF) pad_button(neg_idx, 0);
        else if (pos && v < OFF) pad_button(pos_idx, 0);
    }
}

/* One joystick's USB vendor and product, out of SDL's GUID. */
static void guid_ids(SDL_JoystickGUID g, uint16_t *vendor, uint16_t *product) {
    *vendor  = (uint16_t)((uint16_t)g.data[4] | ((uint16_t)g.data[5] << 8));
    *product = (uint16_t)((uint16_t)g.data[6] | ((uint16_t)g.data[7] << 8));
}

/* A minimal standard mapping, by vendor/product, for a pad SDL has none for.
 * The layout is HID-order, which every HID pad we care about follows. */
static int map_by_hand(int i) {
    SDL_JoystickGUID g = SDL_JoystickGetDeviceGUID(i);
    uint16_t vendor, product;
    char guid[33], mapping[256];
    guid_ids(g, &vendor, &product);
    SDL_JoystickGetGUIDString(g, guid, sizeof guid);
    /* Sony (054c: DualSense 0ce6, DualSense Edge 0df2, DS4 05c4/09cc) and
     * Microsoft (045e) pads all follow it; anything else is a guess, and a
     * wrong guess just means buttons swap. */
    if (vendor != 0x054c && vendor != 0x045e) return 0;
    snprintf(mapping, sizeof mapping,
             "%s,Generic HID pad,a:b0,b:b1,x:b2,y:b3,back:b6,start:b7,guide:b8,"
             "leftshoulder:b4,rightshoulder:b5,leftstick:b9,rightstick:b10,"
             "leftx:a0,lefty:a1,rightx:a2,righty:a3,"
             "dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,"
             "lefttrigger:a4,righttrigger:a5,", guid);
    return SDL_GameControllerAddMapping(mapping) >= 0;
}

/* SDL's controller subsystem is brought up once. Bringing it up again on each
 * look for a pad (the pump's, while none is there) leaked a hash table each
 * time under SDL3's SDL2 compatibility layer (seen by leaks(1)). */
static int g_sdl_pads = -1;                     /* -1 not tried, 0 failed, 1 up */
static void pad_connect(void) {
    if (g_sdl_pads < 0) g_sdl_pads = SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) == 0;
    if (!g_sdl_pads) return;
    for (int i = 0; i < SDL_NumJoysticks() && !g_pad; i++) {
        if (!SDL_IsGameController(i) && !map_by_hand(i)) continue;
        if (!SDL_IsGameController(i)) continue;
        g_pad = SDL_GameControllerOpen(i);
        if (g_pad) {
            const char *name = SDL_GameControllerName(g_pad);
            SDL_GameControllerType t = SDL_GameControllerGetType(g_pad);
            fprintf(stderr, "[pad] %s connected%s: stick/dpad steer, %s, Start/Options Esc%s\n",
                    name ? name : "a controller",
                    t == SDL_CONTROLLER_TYPE_PS5 ? " (DualSense" :
                    t == SDL_CONTROLLER_TYPE_PS4 ? " (DualShock" : "", g_help,
                    t == SDL_CONTROLLER_TYPE_PS5 || t == SDL_CONTROLLER_TYPE_PS4 ? ", touchpad the menu)" : "");
        }
    }
}

void gta_pad_start(void) { pad_connect(); }

/* Called from the pump: the game is not polling SDL, so the pad is read here,
 * once per frame's message loop. A pad that went away is looked for again. */
void gta_pad_pump(void) {
    if (!g_pad || !SDL_GameControllerGetAttached(g_pad)) {
        if (g_pad) {
            SDL_GameControllerClose(g_pad);
            g_pad = NULL;
            fprintf(stderr, "[pad] disconnected\n");
            if (gta_pad_move_hook) gta_pad_move_hook(0, 0, 0);   /* nothing held on a pad that is gone */
            if (gta_pad_cam_hook) gta_pad_cam_hook(0, 0, 0);
        }
        static uint32_t last_look;                  /* a pad plugged in is found within a second */
        uint32_t now = SDL_GetTicks();
        if (now - last_look < 1000) return;
        last_look = now;
        pad_connect();
        if (!g_pad) return;
    }
    int16_t lx = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTX);
    int16_t ly = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_LEFTY);
    int lt = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
    int rt = SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    int trig_drive = gta_pad_move_hook && gta_pad_triggers_drive && gta_pad_triggers_drive();
    if (trig_drive) g_trig_wait[0] = g_trig_wait[1] = 1;   /* out of the car with a trigger held: no Special 2/3 */
    else {
        if (lt <= 8000) g_trig_wait[0] = 0;
        if (rt <= 8000) g_trig_wait[1] = 0;
    }
    int moved = 0;
    if (gta_pad_move_hook) {
        unsigned dpad = (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP) ? 1u : 0)
                      | (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN) ? 2u : 0)
                      | (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT) ? 4u : 0)
                      | (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) ? 8u : 0);
        if (trig_drive) {
            if (rt > 8000) dpad |= 1u;
            if (lt > 8000) dpad |= 2u;
        }
        moved = gta_pad_move_hook(lx, ly, dpad) != 0;
    }
    if (moved && !g_moved)                          /* taken: the keys the stick and the dpad hold go up, once */
        for (int idx = BTN_STICK_UP; idx <= BTN_DPAD_RIGHT; idx++) pad_button(idx, 0);
    g_moved = moved;                                /* given back: today's rule, from nothing held */
    if (!moved) {
        pad_axis(SDL_CONTROLLER_AXIS_LEFTX, lx, BTN_STICK_LEFT, BTN_STICK_RIGHT);
        pad_axis(SDL_CONTROLLER_AXIS_LEFTY, ly, BTN_STICK_UP, BTN_STICK_DOWN);
    }
    pad_button(BTN_A, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_A));
    pad_button(BTN_B, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_B));
    pad_button(BTN_X, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_X));
    pad_button(BTN_Y, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_Y));
    pad_button(BTN_LB, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER));
    pad_button(BTN_RB, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER));
    pad_button(BTN_START, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_START));
    if (!moved) {
        pad_button(BTN_DPAD_UP, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_UP));
        pad_button(BTN_DPAD_DOWN, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN));
        pad_button(BTN_DPAD_LEFT, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT));
        pad_button(BTN_DPAD_RIGHT, SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT));
    }
    int ls = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_LEFTSTICK) != 0;
    int rs = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_RIGHTSTICK) != 0;
    int chord = g_menu_chord && ls && rs;       /* L3+R3: the menu's, not the camera's centre and look behind */
    int menu_btn = SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_TOUCHPAD)
                || (g_menu_chord && (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_GUIDE) || chord));
    pad_button(BTN_TOUCH, menu_btn);
    /* the triggers as buttons, with hysteresis (they are 0..32767) */
    pad_button(BTN_LT, !trig_drive && !g_trig_wait[0] && (g_held[BTN_LT] ? lt > 8000 : lt > 16000));
    pad_button(BTN_RT, !trig_drive && !g_trig_wait[1] && (g_held[BTN_RT] ? rt > 8000 : rt > 16000));
    if (gta_pad_cam_hook)
        gta_pad_cam_hook(SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTX),
                         SDL_GameControllerGetAxis(g_pad, SDL_CONTROLLER_AXIS_RIGHTY),
                         (chord ? 0u : (rs ? 1u : 0) | (ls ? 2u : 0))
                         | (SDL_GameControllerGetButton(g_pad, SDL_CONTROLLER_BUTTON_BACK) ? 4u : 0));
}
