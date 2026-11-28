/* pad.c -- the Xbox (XInput) controller as GTA1's keys. pcrecomp's presenter
 * maps it (present_pad_keys: controller.ini beside the executable, each pad
 * input pressing a key, posted to the game window with the key's scan code,
 * which is how GTA1 reads its ten bindings: HKLM\...\Grand Theft Auto\Controls,
 * the defaults in iat_bridge.c). So the pad does whatever that key does, in
 * the menus and on the street. The file is written with the text below on the
 * first run; controller=0 in the settings, the F10 menu or --no-pad turn it
 * off, and the pad only acts while the game's window is in front.
 */
#include "remaster.h"

static const char k_default_ini[] =
"; Grand Theft Auto recompiled -- Xbox controller mapping.\r\n"
"; Each pad input presses a key, so it does whatever that key does in the game;\r\n"
"; the keys below are the game's own defaults. Delete this file to get these back.\r\n"
";\r\n"
"; Keys: a letter or digit, SPACE CTRL SHIFT ALT TAB ENTER ESCAPE BACKSPACE,\r\n"
"; UPARROW DOWNARROW LEFTARROW RIGHTARROW, F1-F12, INS DEL HOME END PGUP PGDN,\r\n"
"; [ ] SEMICOLON ' , . / - = `, or NONE.\r\n"
"\r\n"
"rt = CTRL              ; attack\r\n"
"lt = SPACE             ; brake, jump\r\n"
"a = ENTER              ; get in or out of a car; menus: select\r\n"
"b = SPACE              ; brake, jump\r\n"
"x = TAB                ; special (the horn)\r\n"
"y = ENTER              ; get in or out of a car\r\n"
"lb = Z                 ; previous weapon\r\n"
"rb = X                 ; next weapon\r\n"
"start = ESCAPE         ; the quit prompt; menus: back\r\n"
"back = ESCAPE\r\n"
"left_stick = NONE\r\n"
"right_stick = NONE\r\n"
"dpad_up = UPARROW      ; forwards, accelerate\r\n"
"dpad_down = DOWNARROW  ; backwards, reverse\r\n"
"dpad_left = LEFTARROW  ; turn left\r\n"
"dpad_right = RIGHTARROW ; turn right\r\n"
"\r\n"
"; the left stick\r\n"
"stick_up = UPARROW\r\n"
"stick_down = DOWNARROW\r\n"
"stick_left = LEFTARROW\r\n"
"stick_right = RIGHTARROW\r\n"
"\r\n"
"stick_deadzone = 0.30  ; 0..1 of the stick's travel that is ignored\r\n"
"trigger_press = 60     ; 0..255 of a trigger's travel that counts as pressed\r\n";

void pad_start(void) {
    if (!g_rm.classic) present_pad_keys(k_default_ini);
}
