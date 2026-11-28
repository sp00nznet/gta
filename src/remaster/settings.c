/* settings.c -- the remaster's settings: <exe>.ini beside the executable, and
 * the command line, which wins. The presenter (pcrecomp runtime/present) keeps
 * its own keys in the same section; these are GTA's.
 *
 *   [remaster]
 *   resolution=1920x1080
 *   view=100              the city's zoom, percent of the original (less shows more)
 *   ; the presenter's: scale=sharp vivid=0 fullscreen=0 vsync=1 controller=1 window=x,y,w,h
 *   [net]
 *   join=192.168.1.20      where a network game's host is (127.0.0.1)
 *   port=2350              the port it listens on
 *   coop=1                 network games are co-op on the campaign (docs/coop.md)
 *
 *   --classic  --res WxH  --view PCT  --join ADDR[:PORT]  --port N  --coop, and the
 *   presenter's --scale NAME  --look vivid  --fullscreen  --windowed  --vsync 0|1  --gdi  --no-pad
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "remaster.h"
#include "../net/dplay.h"

remaster_t g_rm = { 0, 1280, 720, 100 };

static void load(void) {
    char v[64];
    present_load_settings();
    if (present_ini_get("remaster", "resolution", "", v, sizeof v) &&
        sscanf(v, "%dx%d", &g_rm.res_w, &g_rm.res_h) != 2) g_rm.res_w = 1280, g_rm.res_h = 720;
    g_rm.view = present_ini_int("remaster", "view", 100);
    present_ini_get("net", "join", g_dp_join, g_dp_join, sizeof g_dp_join);
    g_dp_port = present_ini_int("net", "port", g_dp_port);
    g_coop = present_ini_int("net", "coop", 0);
}

void remaster_save(void) {
    char v[64];
    sprintf(v, "%dx%d", g_rm.res_w, g_rm.res_h);
    present_ini_set("remaster", "resolution", v);
    present_ini_set_int("remaster", "view", g_rm.view);
}

void remaster_parse_args(int *argc, char **argv) {
    int i, o = 1;
    load();
    for (i = 1; i < *argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--classic")) g_rm.classic = 1;
        else if (present_arg(*argc, argv, &i)) continue;
        else if (!strcmp(a, "--res") && i + 1 < *argc) sscanf(argv[++i], "%dx%d", &g_rm.res_w, &g_rm.res_h);
        else if (!strcmp(a, "--view") && i + 1 < *argc) g_rm.view = atoi(argv[++i]);
        else if (!strcmp(a, "--join") && i + 1 < *argc) lstrcpynA(g_dp_join, argv[++i], sizeof g_dp_join);
        else if (!strcmp(a, "--port") && i + 1 < *argc) g_dp_port = atoi(argv[++i]);
        else if (!strcmp(a, "--coop")) g_coop = 1;
        else argv[o++] = argv[i];
    }
    *argc = o;
    if (g_rm.view < 40 || g_rm.view > 200) g_rm.view = 100;
    if (g_rm.classic) { g_rm.res_w = 640; g_rm.res_h = 480; }
}
