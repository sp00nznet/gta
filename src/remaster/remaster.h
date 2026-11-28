/* The remaster: settings, the resolution, the pad, around pcrecomp's presenter
 * (runtime/present: the window, scaling, fullscreen, the F10 menu, the pad as
 * keys). Everything here sits around the game's own code; --classic turns it
 * off. */
#ifndef GTA_REMASTER_H
#define GTA_REMASTER_H
#include <stdint.h>
#include "present/present.h"

typedef struct {
    int classic;        /* --classic: the original 640x480 window, GDI, no pad */
    int res_w, res_h;   /* the in-game resolution (the front end is always 640x480) */
    int view;           /* percent: 100 = the original zoom at any size (Hor+); less shows more city */
} remaster_t;

extern remaster_t g_rm;

/* settings.c */
void remaster_parse_args(int *argc, char **argv);   /* takes our --flags out of argv */
void remaster_save(void);

/* hires.c */
void hires_init(void);
int  hires_mode_count(void);
void hires_mode(int i, uint32_t *w, uint32_t *h);

/* pad.c: the Xbox controller as the game's keys (controller.ini) */
void pad_start(void);

#endif
