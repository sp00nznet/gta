/* GTA2 on Android (docs/android.md): a gamepad driven by a file, for tests.
 *
 * Only when files/env.txt sets GTA2_PAD_FILE (a test's env file; stop.sh
 * deletes env.txt and pad.txt) does the app's entry call
 * gta2_android_pad_start. It attaches an SDL virtual joystick, "GTA2 pad
 * file", of type SDL_JOYSTICK_TYPE_GAMECONTROLLER with 6 axes and the 15
 * standard buttons, so SDL makes its controller mapping and the game's
 * gta_pad.c opens it through SDL_GameController as it opens any pad. Nothing
 * is written into the game's memory: the pad's state goes through SDL alone.
 *
 * The file holds one line, "SEQ BUTTONS LX LY MS":
 *   SEQ      unsigned 64-bit decimal; a line is applied once, when its SEQ
 *            differs from the last one applied;
 *   BUTTONS  hex (0x optional), bit i = SDL_GameControllerButton i, up to
 *            0x7fff (A 0x1, B 0x2, X 0x4, Y 0x8, BACK 0x10, START 0x40,
 *            LB 0x200, RB 0x400, DPAD_UP 0x800, DPAD_DOWN 0x1000,
 *            DPAD_LEFT 0x2000, DPAD_RIGHT 0x4000);
 *   LX LY    the left stick, -32768..32767, up negative;
 *   MS       1..30000: the pad goes back to neutral after that many ms.
 * The file is polled every 10 ms; a malformed line is logged once and
 * ignored. */
#ifndef GTA2_ANDROID_PAD_H
#define GTA2_ANDROID_PAD_H

#include <stdint.h>

#define GTA2_PAD_BUTTONS 15                  /* SDL_CONTROLLER_BUTTON_A .. DPAD_RIGHT */

typedef struct {
    uint64_t seq;
    unsigned buttons;                        /* bit i = SDL_GameControllerButton i */
    int lx, ly;
    int ms;
} gta2_pad_line;

/* One "SEQ BUTTONS LX LY MS" line (a trailing \r or \n allowed) into out:
 * 1 when every field is there and in range with nothing after it, else 0. */
int gta2_android_pad_parse(const char *line, gta2_pad_line *out);

/* Attaches the virtual pad and starts the thread that polls path: 0 when
 * both are done, else -1 with a log line. Called after
 * SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER), only when
 * GTA2_PAD_FILE is set, before the game thread starts. */
int gta2_android_pad_start(const char *path);

#endif
