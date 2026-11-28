/* present.c -- GTA1 on pcrecomp's presenter (runtime/present, pcrecomp's
 * docs/PRESENT.md). The game still draws into the DirectDraw shim's surfaces
 * exactly as it did; at each flip ddraw_shim.c hands the frame to
 * present_show, which takes the game's window over the first time and scales
 * the frame into it with Direct3D 11 (GDI without it):
 *
 *   window       resizable, per-monitor DPI aware (main.c), letterboxed
 *   F11, Alt+Enter  borderless fullscreen on the window's monitor, and back
 *   F12          scaling: sharp (sharp-bilinear), smooth, crt, nearest, integer
 *   F9           color: natural, vivid
 *   F10          the settings menu (also a right-click: the game has no use for it)
 *
 * 16-bit frames (in game) go up as B5G6R5 textures where the GPU has the
 * format; 8-bit frames (the front end) through the palette. --classic skips
 * all of it. iat_bridge.c keeps the game from undoing the window: its moves,
 * sizes and styles are ignored (g_present_owns_window), MGL's subclassing goes
 * under the presenter (present_swap_game_proc), and F9-F12 and Alt+Enter are
 * taken out of its message loop (present_takes_message).
 *
 * This file is GTA's part: its name, its [remaster] section, a 16:9 first
 * window, and the in-game resolution in the menu.
 */
#include <windows.h>
#include <stdio.h>
#include "remaster.h"

enum { ID_RES = 200 };

static void gta_menu(void *mv) {
    HMENU m = (HMENU)mv, res = CreatePopupMenu();
    int i, n = hires_mode_count();
    char label[64];
    for (i = 0; i < n; i++) {
        uint32_t w, h;
        hires_mode(i, &w, &h);
        sprintf(label, "%ux%u%s", w, h, w * 3 == h * 4 ? "" : "  widescreen");
        AppendMenuA(res, MF_STRING | ((int)w == g_rm.res_w && (int)h == g_rm.res_h ? MF_CHECKED : 0),
                    ID_RES + i, label);
    }
    AppendMenuA(m, MF_POPUP, (UINT_PTR)res, "Resolution in game (from the next game)");
}

static void gta_command(int id) {
    uint32_t w, h;
    if (id < ID_RES || id >= ID_RES + hires_mode_count()) return;
    hires_mode(id - ID_RES, &w, &h);
    g_rm.res_w = (int)w; g_rm.res_h = (int)h;
    remaster_save();
}

present_hooks present_title = {
    .name = "Grand Theft Auto (recompiled)",
    .section = "remaster",
    .scale = PRESENT_SHARP,
    .shape_w = 16, .shape_h = 9,   /* the first window: 16:9 at 85% of the work area's height */
    .menu_anywhere = 1,            /* GTA1 has no use for the right button */
    .menu = gta_menu,
    .command = gta_command,
};
