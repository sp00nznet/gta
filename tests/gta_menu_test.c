/* gta_menu.c's GTA1 picture items (Bloom, HUD size, filter and text, Gamma), chosen as the
 * F10 popup would choose them, saved to the ini and read back. The host is
 * stubbed: the popup hands the items and the callback to the test, and the
 * program's path puts gta-macos.ini in a temporary folder. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <math.h>
#include <SDL2/SDL.h>
#include "win32hle.h"
#include "remaster.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); failures++; } } while (0)

remaster_t g_rm;
int (*hle_screen_key_hook)(int, int);
static char g_path[1024], g_ini[1100];
int hle_exe_path(char *out, size_t n) { snprintf(out, n, "%s", g_path); return 1; }
int hle_screen_scale(const char *name) { (void)name; return 1; }
void hle_screen_fullscreen(int on) { (void)on; }
const char *hle_screen_settings(int *bars, int *full) { if (bars) *bars = 0; if (full) *full = 0; return "sharp"; }
static const hle_menu_item_t *g_items;
static int g_n;
static void (*g_chosen)(int);
void hle_screen_menu(const hle_menu_item_t *items, int n, void (*chosen)(int)) { g_items = items, g_n = n, g_chosen = chosen; }
void mixer_mute(int m) { (void)m; }
extern int g_gta2_3d_want;                         /* gta_menu.c's */
SDL_Keymod SDL_GetModState(void) { return KMOD_NONE; }

void gta_menu_start(void), gta_menu_open(void), gta_menu_start_gta2(void);
float gta_menu_bloom(void), gta_menu_gamma(void);
int gta_menu_hud(void), gta_menu_hud_smooth(void), gta_menu_hud_text(void);
void gta_menu_set_bloom(float), gta_menu_set_gamma(float), gta_menu_set_hud(int), gta_menu_set_hud_smooth(int);
void gta_menu_set_hud_text(int);
int gta_menu_gta2_water3d(void);
void gta_menu_gta2_toggle_water3d(void);
int gta_menu_gta2_marks3d(void);
void gta_menu_gta2_toggle_marks3d(void);
const char *gta_menu_gta2_marks3d_dir(char *buf, size_t n);
int gta_menu_gta2_radar(void);
void gta_menu_gta2_toggle_radar(void);
int gta_menu_gta2_sky3d(void), gta_menu_gta2_sky3d_time(void), gta_menu_gta2_sky3d_hour(void), gta_menu_gta2_sky3d_weather(void);
void gta_menu_gta2_toggle_sky3d(void);
const char *gta_menu_gta2_sky3d_dir(char *buf, size_t n);
int gta_menu_gta2_controls3d(void);
void gta_menu_gta2_set_controls3d(int on), gta_menu_gta2_toggle_controls3d(void);
void gta_menu_gta2_cam3d(float *mouse_deg, float *stick_deg_s, int *invert_y);
int gta_menu_gta2_dist3d(void);
int gta_menu_gta2_walk2d(void);

static const hle_menu_item_t *item(const char *label) {
    for (int i = 0; i < g_n; i++) if (!strcmp(g_items[i].label, label)) return &g_items[i];
    return NULL;
}
/* The one sub-item ticked, -1 for none, -2 for more than one. */
static int ticked(const char *label) {
    const hle_menu_item_t *m = item(label);
    int t = -1;
    for (int k = 0; m && k < m->nsub; k++) if (m->sub[k].checked) t = t == -1 ? k : -2;
    return t;
}
static void choose(const char *label, int k) {
    const hle_menu_item_t *m = item(label);
    CHECK(m && k < m->nsub);
    if (m && k < m->nsub) g_chosen(m->sub[k].id);
}
static void ini_is(const char *text) {
    FILE *f = fopen(g_ini, "w");
    if (f) fputs(text, f), fclose(f);
}
/* The ini as it is now, into buf ("" with none). */
static const char *ini_now(char *buf, size_t n) {
    FILE *f = fopen(g_ini, "r");
    size_t k = f ? fread(buf, 1, n - 1, f) : 0;
    if (f) fclose(f);
    buf[k] = 0;
    return buf;
}

int main(void) {
    const char *tmp = getenv("TMPDIR");
    char base[900];
    snprintf(base, sizeof base, "%s/gta_menu_test.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    char *d = mkdtemp(base);
    if (!d) { perror("mkdtemp"); return 1; }
    snprintf(g_path, sizeof g_path, "%s/gta1", d);
    snprintf(g_ini, sizeof g_ini, "%s/gta-macos.ini", d);

    /* Bloom: the picture's with no ini; each item saved and read back */
    gta_menu_start();
    CHECK(gta_menu_bloom() == -1);
    gta_menu_open();
    CHECK(item("Bloom") && item("Bloom")->nsub == 5 && ticked("Bloom") == 0);
    const float bloom[5] = { -1, 0, 0.25f, 0.5f, 1.0f };
    for (int k = 4; k >= 0; k--) {
        choose("Bloom", k);
        CHECK(gta_menu_bloom() == bloom[k] && ticked("Bloom") == k);
        gta_menu_set_bloom(1.5f);
        gta_menu_start();
        CHECK(gta_menu_bloom() == bloom[k]);
    }
    gta_menu_set_bloom(0.7f), g_chosen(0);             /* --bloom's 0.7: saved as a number */
    gta_menu_set_bloom(-1), gta_menu_start();
    CHECK(fabsf(gta_menu_bloom() - 0.7f) < 0.005f);
    gta_menu_open();
    CHECK(ticked("Bloom") == -1);
    ini_is("[present]\nbloom=9\n");
    gta_menu_set_bloom(-1), gta_menu_start();
    CHECK(gta_menu_bloom() == -1);                     /* out of range: left as it was */
    ini_is("[present]\nbloom=Strong\n");
    gta_menu_start();
    CHECK(gta_menu_bloom() == 1.0f);

    /* HUD size: original with no ini; each item saved and read back */
    remove(g_ini);
    gta_menu_set_hud(1), gta_menu_start();
    gta_menu_open();
    CHECK(item("HUD size") && item("HUD size")->nsub == 5 && ticked("HUD size") == 0);
    const int hud[5] = { 1, 0, 2, 3, 4 };
    for (int k = 4; k >= 0; k--) {
        choose("HUD size", k);
        CHECK(gta_menu_hud() == hud[k] && ticked("HUD size") == k);
        gta_menu_set_hud(3), gta_menu_start();
        CHECK(gta_menu_hud() == hud[k]);
    }
    ini_is("[present]\nhud=Auto\n");
    gta_menu_set_hud(1), gta_menu_start();
    CHECK(gta_menu_hud() == 0);
    ini_is("[present]\nhud=7\n");
    gta_menu_set_hud(1), gta_menu_start();
    CHECK(gta_menu_hud() == 1);                        /* not an item: left as it was */

    /* HUD filter: sharp with no ini; smooth chosen, saved and read back */
    remove(g_ini);
    gta_menu_set_hud_smooth(0), gta_menu_start();
    gta_menu_open();
    CHECK(item("HUD filter") && item("HUD filter")->nsub == 2 && ticked("HUD filter") == 0);
    for (int k = 1; k >= 0; k--) {
        choose("HUD filter", k);
        CHECK(gta_menu_hud_smooth() == k && ticked("HUD filter") == k);
        gta_menu_set_hud_smooth(!k), gta_menu_start();
        CHECK(gta_menu_hud_smooth() == k);
    }

    /* HUD text: the game's letters with no ini; HD chosen, saved and read back */
    remove(g_ini);
    gta_menu_set_hud_text(0), gta_menu_start();
    gta_menu_open();
    CHECK(item("HUD text") && item("HUD text")->nsub == 2 && ticked("HUD text") == 0);
    for (int k = 1; k >= 0; k--) {
        choose("HUD text", k);
        CHECK(gta_menu_hud_text() == k && ticked("HUD text") == k);
        gta_menu_set_hud_text(!k), gta_menu_start();
        CHECK(gta_menu_hud_text() == k);
    }
    ini_is("[present]\nhudtext=HD\n");
    gta_menu_set_hud_text(0), gta_menu_start();
    CHECK(gta_menu_hud_text() == 1);
    ini_is("[present]\nhudtext=big\n");
    gta_menu_set_hud_text(1), gta_menu_start();
    CHECK(gta_menu_hud_text() == 0);                   /* not "hd": the game's letters */

    /* Gamma: 1.0 with no ini; each item saved and read back */
    remove(g_ini);
    gta_menu_set_gamma(1), gta_menu_start();
    gta_menu_open();
    CHECK(item("Gamma") && item("Gamma")->nsub == 5 && ticked("Gamma") == 0);
    const float gamma[5] = { 1.0f, 1.2f, 1.4f, 1.6f, 0.8f };
    for (int k = 4; k >= 0; k--) {
        choose("Gamma", k);
        CHECK(gta_menu_gamma() == gamma[k] && ticked("Gamma") == k);
        gta_menu_set_gamma(2.5f), gta_menu_start();
        CHECK(fabsf(gta_menu_gamma() - gamma[k]) < 0.005f);
    }
    gta_menu_set_gamma(2.2f), g_chosen(0);             /* --gamma's 2.2: kept as a number */
    gta_menu_set_gamma(1), gta_menu_start();
    CHECK(fabsf(gta_menu_gamma() - 2.2f) < 0.005f);
    gta_menu_open();
    CHECK(ticked("Gamma") == -1);
    ini_is("[present]\ngamma=9\n");
    gta_menu_set_gamma(1), gta_menu_start();
    CHECK(gta_menu_gamma() == 1.0f);                   /* out of range: left as it was */

    /* GTA2 in 3D: the GTA2 menu has "3D view" Off/On; On is saved as [game] mode3d=on and read back; GTA1 has none */
    remove(g_ini);
    g_gta2_3d_want = 0;
    gta_menu_start(), gta_menu_open();
    CHECK(!item("3D view"));                           /* GTA1's menu */
    CHECK(!item("3D water"));
    CHECK(!item("3D markers"));
    CHECK(!item("Radar"));
    CHECK(gta_menu_gta2_radar() == 0);                 /* not GTA2: no radar */
    CHECK(!item("3D sky") && !item("3D sky time") && !item("3D sky hour") && !item("3D weather"));
    CHECK(gta_menu_gta2_sky3d() == 0);                 /* not GTA2: no GTA III sky */
    CHECK(!item("3D controls"));
    CHECK(gta_menu_gta2_controls3d() == 0);            /* not GTA2: no GTA III controls */
    CHECK(!item("3D distance") && gta_menu_gta2_dist3d() == 0);   /* not GTA2: no 3D distance */
    CHECK(!item("2D walking"));
    CHECK(gta_menu_gta2_walk2d() == 0);                /* not GTA2: GTA1's and London's own walking */
    CHECK(g_n == 16);                                  /* GTA1's items */
    {   char gta1[4096];                               /* GTA1's saved ini has none of GTA2's controls (C12) */
        g_chosen(0);
        ini_now(gta1, sizeof gta1);
        CHECK(gta1[0] && !strstr(gta1, "controls3d") && !strstr(gta1, "cam3d_") && !strstr(gta1, "walk2d")); }
    gta_menu_start_gta2();
    snprintf(g_ini, sizeof g_ini, "%s/gta2-macos.ini", d);
    remove(g_ini);
    gta_menu_open();
    CHECK(item("3D view") && item("3D view")->nsub == 2 && ticked("3D view") == 0);
    choose("3D view", 1);
    CHECK(g_gta2_3d_want == 1 && ticked("3D view") == 1);
    ini_is("[game]\nmode3d=on\n");
    g_gta2_3d_want = 0, gta_menu_start_gta2();
    CHECK(g_gta2_3d_want == 1);                        /* read back from the ini */
    choose("3D view", 0);
    CHECK(g_gta2_3d_want == 0);
    g_gta2_3d_want = 1, gta_menu_start_gta2();
    CHECK(g_gta2_3d_want == 0);                        /* mode3d=off */
    remove(g_ini);

    /* GTA2 in 3D's water: "3D water" GTA III / Tiles, GTA III ticked with no ini; Tiles saved as [game] water3d=tiles and
     * read back as the game starts again; a bad value is GTA III; the key script's toggle flips it and saves */
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_water3d() == 1);
    CHECK(item("3D water") && item("3D water")->nsub == 2 && ticked("3D water") == 0);
    CHECK(item("3D water") && !strcmp(item("3D water")->sub[0].label, "GTA III") && !strcmp(item("3D water")->sub[1].label, "Tiles"));
    choose("3D water", 1);
    CHECK(gta_menu_gta2_water3d() == 0 && ticked("3D water") == 1);
    char saved[4096];
    CHECK(strstr(ini_now(saved, sizeof saved), "water3d=tiles\n") != NULL);
    choose("3D water", 0);                             /* back to GTA III in memory and in the ini */
    CHECK(gta_menu_gta2_water3d() == 1 && ticked("3D water") == 0);
    ini_is(saved), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_water3d() == 0);               /* water3d=tiles read back */
    ini_is("[game]\nwater3d=sea\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_water3d() == 1);               /* not gta3 or tiles: GTA III, said */
    gta_menu_gta2_toggle_water3d();
    CHECK(gta_menu_gta2_water3d() == 0 && strstr(ini_now(saved, sizeof saved), "water3d=tiles\n") != NULL);
    gta_menu_gta2_toggle_water3d();
    CHECK(gta_menu_gta2_water3d() == 1 && strstr(ini_now(saved, sizeof saved), "water3d=gta3\n") != NULL);
    remove(g_ini);

    /* GTA2 in 3D's markers: "3D markers" GTA III models / Simple, right after "3D objects", GTA III ticked with no ini;
     * Simple saved as [game] marks3d=simple and read back; a bad value is GTA III; the key script's toggle flips it and
     * saves; the folder gta3-marks beside the ini, or [game] marks3d_dir (relative to the ini's folder, or absolute) */
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_marks3d() == 1);
    CHECK(item("3D markers") && item("3D markers")->nsub == 2 && ticked("3D markers") == 0);
    CHECK(item("3D markers") && !strcmp(item("3D markers")->sub[0].label, "GTA III models")
          && !strcmp(item("3D markers")->sub[1].label, "Simple"));
    CHECK(item("3D objects") && item("3D markers") == item("3D objects") + 1);
    choose("3D markers", 1);
    CHECK(gta_menu_gta2_marks3d() == 0 && ticked("3D markers") == 1);
    CHECK(strstr(ini_now(saved, sizeof saved), "marks3d=simple\n") != NULL);
    choose("3D markers", 0);
    CHECK(gta_menu_gta2_marks3d() == 1 && ticked("3D markers") == 0);
    ini_is(saved), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_marks3d() == 0);               /* marks3d=simple read back */
    ini_is("[game]\nmarks3d=fancy\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_marks3d() == 1);               /* not gta3 or simple: GTA III, said */
    gta_menu_gta2_toggle_marks3d();
    CHECK(gta_menu_gta2_marks3d() == 0 && strstr(ini_now(saved, sizeof saved), "marks3d=simple\n") != NULL);
    gta_menu_gta2_toggle_marks3d();
    CHECK(gta_menu_gta2_marks3d() == 1 && strstr(ini_now(saved, sizeof saved), "marks3d=gta3\n") != NULL);
    {   char want[1200], got[1200];
        snprintf(want, sizeof want, "%s/gta3-marks", d);
        CHECK(gta_menu_gta2_marks3d_dir(got, sizeof got) && !strcmp(got, want));
        ini_is("[game]\nmarks3d_dir=cache/m\n"), gta_menu_start_gta2();
        snprintf(want, sizeof want, "%s/cache/m", d);
        CHECK(gta_menu_gta2_marks3d_dir(got, sizeof got) && !strcmp(got, want));
        ini_is("[game]\nmarks3d_dir=/tmp/m\n"), gta_menu_start_gta2();
        CHECK(gta_menu_gta2_marks3d_dir(got, sizeof got) && !strcmp(got, "/tmp/m")); }
    remove(g_ini);

    /* GTA2 in 3D's radar: "Radar" GTA III / Off, right after "3D markers", GTA III ticked with no ini; Off saved as
     * [game] radar=off and read back; a bad value is GTA III; the key script's toggle flips it and saves */
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_radar() == 1);
    CHECK(item("Radar") && item("Radar")->nsub == 2 && ticked("Radar") == 0);
    CHECK(item("Radar") && !strcmp(item("Radar")->sub[0].label, "GTA III") && !strcmp(item("Radar")->sub[1].label, "Off"));
    CHECK(item("3D markers") && item("Radar") == item("3D markers") + 1);
    choose("Radar", 1);
    CHECK(gta_menu_gta2_radar() == 0 && ticked("Radar") == 1);
    CHECK(strstr(ini_now(saved, sizeof saved), "radar=off\n") != NULL);
    choose("Radar", 0);
    CHECK(gta_menu_gta2_radar() == 1 && ticked("Radar") == 0);
    CHECK(strstr(ini_now(saved, sizeof saved), "radar=gta3\n") != NULL);
    ini_is("[game]\nradar=off\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_radar() == 0);                 /* radar=off read back */
    ini_is("[game]\nradar=round\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_radar() == 1);                 /* not gta3 or off: GTA III, said */
    gta_menu_gta2_toggle_radar();
    CHECK(gta_menu_gta2_radar() == 0 && strstr(ini_now(saved, sizeof saved), "radar=off\n") != NULL);
    gta_menu_gta2_toggle_radar();
    CHECK(gta_menu_gta2_radar() == 1 && strstr(ini_now(saved, sizeof saved), "radar=gta3\n") != NULL);
    remove(g_ini);

    /* GTA2 in 3D's sky: "3D sky" GTA III / Classic, "3D sky time" GTA2's light / 3D clock / Mac clock / Fixed hour,
     * "3D sky hour" 00:00 to 23:00 and "3D weather" Sunny / Cloudy / Rain / Fog, in that order right after "3D water";
     * with no ini GTA III, GTA2's light, 12:00 and Sunny; each saved as [game] sky3d, sky3d_time, sky3d_hour and
     * sky3d_weather and read back; a bad value is the default, said; the key script's toggle flips "3D sky" and saves;
     * the folder gta3-sky beside the ini, or [game] sky3d_dir (relative to the ini's folder, or absolute) */
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_sky3d() == 1 && gta_menu_gta2_sky3d_time() == 0 && gta_menu_gta2_sky3d_hour() == 12
          && gta_menu_gta2_sky3d_weather() == 0);
    CHECK(item("3D sky") && item("3D sky")->nsub == 2 && ticked("3D sky") == 0);
    CHECK(item("3D sky") && !strcmp(item("3D sky")->sub[0].label, "GTA III") && !strcmp(item("3D sky")->sub[1].label, "Classic"));
    CHECK(item("3D water") && item("3D sky") == item("3D water") + 1 && item("3D sky time") == item("3D water") + 2
          && item("3D sky hour") == item("3D water") + 3 && item("3D weather") == item("3D water") + 4);
    CHECK(item("3D sky time") && item("3D sky time")->nsub == 4 && ticked("3D sky time") == 0);
    CHECK(item("3D sky time") && !strcmp(item("3D sky time")->sub[0].label, "GTA2's light")
          && !strcmp(item("3D sky time")->sub[1].label, "3D clock") && !strcmp(item("3D sky time")->sub[2].label, "Mac clock")
          && !strcmp(item("3D sky time")->sub[3].label, "Fixed hour"));
    CHECK(item("3D sky hour") && item("3D sky hour")->nsub == 24 && ticked("3D sky hour") == 12);
    CHECK(item("3D sky hour") && !strcmp(item("3D sky hour")->sub[0].label, "00:00")
          && !strcmp(item("3D sky hour")->sub[23].label, "23:00"));
    CHECK(item("3D weather") && item("3D weather")->nsub == 4 && ticked("3D weather") == 0);
    CHECK(item("3D weather") && !strcmp(item("3D weather")->sub[0].label, "Sunny") && !strcmp(item("3D weather")->sub[1].label, "Cloudy")
          && !strcmp(item("3D weather")->sub[2].label, "Rain") && !strcmp(item("3D weather")->sub[3].label, "Fog"));
    {   /* the ids are K1's: 610..611, 612..615, 620..643, 616..619 (under 1000, which are the scalings) */
        const hle_menu_item_t *m;
        CHECK((m = item("3D sky")) && m->sub[0].id == 610 && m->sub[1].id == 611);
        CHECK((m = item("3D sky time")) && m->sub[0].id == 612 && m->sub[3].id == 615);
        CHECK((m = item("3D weather")) && m->sub[0].id == 616 && m->sub[3].id == 619);
        CHECK((m = item("3D sky hour")) && m->sub[0].id == 620 && m->sub[23].id == 643); }
    choose("3D sky", 1);
    CHECK(gta_menu_gta2_sky3d() == 0 && ticked("3D sky") == 1);
    CHECK(strstr(ini_now(saved, sizeof saved), "sky3d=classic\n") != NULL);
    choose("3D sky", 0);
    CHECK(gta_menu_gta2_sky3d() == 1 && strstr(ini_now(saved, sizeof saved), "sky3d=gta3\n") != NULL);
    {   static const char *const tkey[4] = { "level", "clock3d", "mac", "fixed" }, *const wkey[4] = { "sunny", "cloudy", "rain", "fog" };
        char want[64];
        for (int k = 3; k >= 0; k--) {
            choose("3D sky time", k);
            snprintf(want, sizeof want, "sky3d_time=%s\n", tkey[k]);
            CHECK(gta_menu_gta2_sky3d_time() == k && ticked("3D sky time") == k && strstr(ini_now(saved, sizeof saved), want));
            choose("3D weather", k);
            snprintf(want, sizeof want, "sky3d_weather=%s\n", wkey[k]);
            CHECK(gta_menu_gta2_sky3d_weather() == k && ticked("3D weather") == k && strstr(ini_now(saved, sizeof saved), want));
        }
        choose("3D sky hour", 23);
        CHECK(gta_menu_gta2_sky3d_hour() == 23 && ticked("3D sky hour") == 23 && strstr(ini_now(saved, sizeof saved), "sky3d_hour=23\n"));
        choose("3D sky hour", 0);
        CHECK(gta_menu_gta2_sky3d_hour() == 0 && strstr(ini_now(saved, sizeof saved), "sky3d_hour=0\n")); }
    ini_is("[game]\nsky3d=classic\nsky3d_time=mac\nsky3d_hour=19\nsky3d_weather=fog\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_sky3d() == 0 && gta_menu_gta2_sky3d_time() == 2 && gta_menu_gta2_sky3d_hour() == 19
          && gta_menu_gta2_sky3d_weather() == 3);   /* read back */
    ini_is("[game]\nsky3d=night\nsky3d_time=sundial\nsky3d_hour=24\nsky3d_weather=snow\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_sky3d() == 1 && gta_menu_gta2_sky3d_time() == 0 && gta_menu_gta2_sky3d_hour() == 12
          && gta_menu_gta2_sky3d_weather() == 0);   /* not theirs: the defaults, said */
    ini_is("[game]\nsky3d_hour=5\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_sky3d_hour() == 5);
    ini_is("[game]\nsky3d_hour=7x\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_sky3d_hour() == 12);           /* not a whole hour 0..23: 12, said */
    gta_menu_gta2_toggle_sky3d();
    CHECK(gta_menu_gta2_sky3d() == 0 && strstr(ini_now(saved, sizeof saved), "sky3d=classic\n") != NULL);
    gta_menu_gta2_toggle_sky3d();
    CHECK(gta_menu_gta2_sky3d() == 1 && strstr(ini_now(saved, sizeof saved), "sky3d=gta3\n") != NULL);
    {   char want[1200], got[1200];
        ini_is("[game]\n"), gta_menu_start_gta2();
        snprintf(want, sizeof want, "%s/gta3-sky", d);
        CHECK(gta_menu_gta2_sky3d_dir(got, sizeof got) && !strcmp(got, want));
        ini_is("[game]\nsky3d_dir=cache/s\n"), gta_menu_start_gta2();
        snprintf(want, sizeof want, "%s/cache/s", d);
        CHECK(gta_menu_gta2_sky3d_dir(got, sizeof got) && !strcmp(got, want));
        ini_is("[game]\nsky3d_dir=/tmp/s\n"), gta_menu_start_gta2();
        CHECK(gta_menu_gta2_sky3d_dir(got, sizeof got) && !strcmp(got, "/tmp/s")); }
    remove(g_ini);

    /* GTA2 in 3D's controls: "3D controls" GTA III / GTA 2, right after "3D weather", GTA III by default with no
     * controls3d in the ini (GTA 2's arrows turn the ped on the spot, the 3D view spinning with it), GTA 2 ticked when
     * set (ids 938 and 939, C1); GTA III saved as [game] controls3d=gta3, with cam3d_mouse, cam3d_stick and
     * cam3d_invert_y, and read back; a bad value is GTA III, said; the camera's settings 0.15 degrees a pixel, 180 a second and not inverted by
     * default, out of range (0.01..2, 30..720, 0 or 1) the default, said; the key script's toggle flips it and saves */
    gta_menu_start_gta2();
    CHECK(gta_menu_gta2_controls3d() == 1);            /* no controls3d in the ini: GTA III, the default */
    gta_menu_gta2_set_controls3d(0);
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_controls3d() == 0);
    {   float m = 0, st = 0;
        int inv = -1;
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.15f) < 1e-6f && st == 180.0f && inv == 0); }
    CHECK(item("3D controls") && item("3D controls")->nsub == 2 && ticked("3D controls") == 1);
    CHECK(item("3D controls") && !strcmp(item("3D controls")->sub[0].label, "GTA III")
          && !strcmp(item("3D controls")->sub[1].label, "GTA 2") && item("3D controls")->hint
          && !strcmp(item("3D controls")->hint, "with the 3D view"));
    CHECK(item("3D weather") && item("3D controls") == item("3D weather") + 1);
    CHECK(item("3D controls") && item("3D controls")->sub[0].id == 938 && item("3D controls")->sub[1].id == 939);
    choose("3D controls", 0);
    CHECK(gta_menu_gta2_controls3d() == 1 && ticked("3D controls") == 0);
    ini_now(saved, sizeof saved);
    CHECK(strstr(saved, "controls3d=gta3\n") && strstr(saved, "cam3d_mouse=0.15\n") && strstr(saved, "cam3d_stick=180\n")
          && strstr(saved, "cam3d_invert_y=0\n"));
    gta_menu_gta2_set_controls3d(0);
    ini_is(saved), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_controls3d() == 1);            /* controls3d=gta3 read back */
    choose("3D controls", 1);
    CHECK(gta_menu_gta2_controls3d() == 0 && ticked("3D controls") == 1
          && strstr(ini_now(saved, sizeof saved), "controls3d=gta2\n") != NULL);
    gta_menu_gta2_set_controls3d(0);
    ini_is("[game]\ncontrols3d=x\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_controls3d() == 1);            /* not gta3 or gta2: GTA III, said */
    gta_menu_gta2_toggle_controls3d();
    CHECK(gta_menu_gta2_controls3d() == 0 && strstr(ini_now(saved, sizeof saved), "controls3d=gta2\n") != NULL);
    gta_menu_gta2_toggle_controls3d();
    CHECK(gta_menu_gta2_controls3d() == 1 && strstr(ini_now(saved, sizeof saved), "controls3d=gta3\n") != NULL);
    {   float m = 0, st = 0;
        int inv = -1;
        ini_is("[game]\ncam3d_mouse=0.5\ncam3d_stick=360\ncam3d_invert_y=1\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.5f) < 1e-6f && st == 360.0f && inv == 1);   /* read back */
        gta_menu_gta2_toggle_controls3d();                            /* and saved as read */
        ini_now(saved, sizeof saved);
        CHECK(strstr(saved, "cam3d_mouse=0.5\n") && strstr(saved, "cam3d_stick=360\n") && strstr(saved, "cam3d_invert_y=1\n"));
        ini_is("[game]\ncam3d_mouse=0.01\ncam3d_stick=720\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.01f) < 1e-6f && st == 720.0f);               /* the ranges' ends */
        ini_is("[game]\ncam3d_mouse=2\ncam3d_stick=30\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 2.0f) < 1e-6f && st == 30.0f);
        ini_is("[game]\ncam3d_mouse=2.5\ncam3d_stick=29\ncam3d_invert_y=2\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.15f) < 1e-6f && st == 180.0f && inv == 0);  /* out of range: the defaults, said */
        ini_is("[game]\ncam3d_mouse=0.5\ncam3d_stick=360\ncam3d_invert_y=1\n"), gta_menu_start_gta2();
        ini_is("[game]\ncam3d_mouse=0.009\ncam3d_stick=721\ncam3d_invert_y=yes\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.15f) < 1e-6f && st == 180.0f && inv == 0);
        ini_is("[game]\ncam3d_mouse=0.2x\ncam3d_stick=nan\n"), gta_menu_start_gta2();
        gta_menu_gta2_cam3d(&m, &st, &inv);
        CHECK(fabsf(m - 0.15f) < 1e-6f && st == 180.0f); }        /* not a number: the defaults */

    /* GTA2's 2D walking: "2D walking" Screen direction / GTA 2 (original), after "3D distance", the screen's
     * direction by default with no walk2d in the ini (ids 942 and 943); saved as [game] walk2d=screen or original and
     * read back; a bad value is the screen's direction, said */
    remove(g_ini);
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_walk2d() == 1);                /* no walk2d in the ini: the screen's direction, the default */
    CHECK(item("2D walking") && item("2D walking")->nsub == 2 && ticked("2D walking") == 0);
    CHECK(item("2D walking") && !strcmp(item("2D walking")->sub[0].label, "Screen direction")
          && !strcmp(item("2D walking")->sub[1].label, "GTA 2 (original)") && item("2D walking")->hint
          && !strcmp(item("2D walking")->hint, "without the 3D view"));
    CHECK(item("3D distance") && item("2D walking") == item("3D distance") + 1);   /* after "3D distance" */
    CHECK(item("2D walking") && item("2D walking")->sub[0].id == 942 && item("2D walking")->sub[1].id == 943);
    choose("2D walking", 1);
    CHECK(gta_menu_gta2_walk2d() == 0 && ticked("2D walking") == 1
          && strstr(ini_now(saved, sizeof saved), "walk2d=original\n") != NULL);
    gta_menu_start_gta2();
    CHECK(gta_menu_gta2_walk2d() == 0);                /* walk2d=original read back */
    choose("2D walking", 0);
    CHECK(gta_menu_gta2_walk2d() == 1 && ticked("2D walking") == 0
          && strstr(ini_now(saved, sizeof saved), "walk2d=screen\n") != NULL);
    ini_is("[game]\nwalk2d=original\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_walk2d() == 0);
    ini_is("[game]\nwalk2d=screen\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_walk2d() == 1);
    ini_is("[game]\nwalk2d=original\n"), gta_menu_start_gta2();
    ini_is("[game]\nwalk2d=sideways\n"), gta_menu_start_gta2();
    CHECK(gta_menu_gta2_walk2d() == 1);                /* not screen or original: the screen's direction, said */
    gta_menu_open();
    CHECK(g_n == 25 && g_n <= 28);                     /* GTA2's items, within g_main's room */
    remove(g_ini);

    /* GTA2 in 3D's distance: "3D distance" Near (as before) / Far / Farther right after "3D controls", ids 650..652;
     * Far with no dist3d in the ini; each saved as [game] dist3d=near, far or farther and read back; a bad value is Far,
     * said; GTA1 has none (above) */
    gta_menu_start_gta2(), gta_menu_open();
    CHECK(gta_menu_gta2_dist3d() == 1 && ticked("3D distance") == 1);
    CHECK(item("3D distance") && item("3D distance") == item("3D controls") + 1 && item("3D distance")->nsub == 3);
    CHECK(item("3D distance") && !strcmp(item("3D distance")->sub[0].label, "Near (as before)")
          && !strcmp(item("3D distance")->sub[1].label, "Far") && !strcmp(item("3D distance")->sub[2].label, "Farther"));
    CHECK(item("3D distance") && item("3D distance")->sub[0].id == 650 && item("3D distance")->sub[2].id == 652);
    {   static const char *const key[3] = { "near", "far", "farther" };
        char want[64];
        for (int k = 0; k < 3; k++) {
            choose("3D distance", k);
            snprintf(want, sizeof want, "dist3d=%s\n", key[k]);
            CHECK(gta_menu_gta2_dist3d() == k && ticked("3D distance") == k && strstr(ini_now(saved, sizeof saved), want));
        }
        for (int k = 0; k < 3; k++) {
            snprintf(want, sizeof want, "[game]\ndist3d=%s\n", key[k]);
            ini_is(want), gta_menu_start_gta2();
            CHECK(gta_menu_gta2_dist3d() == k);       /* read back */
        }
        ini_is("[game]\ndist3d=far\n"), gta_menu_start_gta2();
        ini_is("[game]\ndist3d=Near\n"), gta_menu_start_gta2();
        CHECK(gta_menu_gta2_dist3d() == 0);           /* any case */
        ini_is("[game]\ndist3d=200\n"), gta_menu_start_gta2();
        CHECK(gta_menu_gta2_dist3d() == 1); }         /* not near, far or farther: Far, said */
    remove(g_ini);

    remove(g_ini);
    rmdir(d);
    if (failures) { fprintf(stderr, "%d failures\n", failures); return 1; }
    printf("gta_menu: Bloom, HUD size, HUD filter, HUD text, Gamma, GTA2 3D view, 3D water, 3D markers, Radar, 3D sky, 3D controls, 3D distance and 2D walking chosen, saved and read back\n");
    return 0;
}
