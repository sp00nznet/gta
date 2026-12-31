/*
 * gta2_view3d.h - GTA2 in 3D: the optional third-person view (--3d).
 *
 * The game's world is drawn flat, from above. With the option on, the same
 * world is drawn as a 3D city seen from behind the player, on the GPU: the
 * buildings and the ground from the map, the cars and the people as models
 * in place of their sprites, the game's own camera and logic untouched. It
 * needs Direct3D on Metal (not GTA2_SOFTWARE_D3D) and a game in progress
 * (not a menu or a loading screen); otherwise the 2D picture is shown.
 *
 * Chosen by --3d, by F10's "3D view" item and the ini's [game] mode3d=on,
 * and flipped in the game by F9 (SDL scancode F9, DirectInput 0x43). F9 is a
 * host key like F10: the host takes it and the game never sees it; GTA2's
 * own keys are the ones of its controls screen and none of them is F9.
 *
 * This file holds the plumbing only. The hooks below are wired in the lift by
 * tools/patch_gen_gta2.py; with the option off each one tests a flag and
 * returns.
 */
#ifndef GTA2_VIEW3D_H
#define GTA2_VIEW3D_H

#include <stdint.h>

extern int g_gta2_3d_want;          /* --3d / ini / menu: 0 off, 1 on */
int  gta2_view3d_on(void);          /* wanted, Metal present (not GTA2_SOFTWARE_D3D), in a game ([0x5EB4FC] != 0); read once a frame, at its start */
void gta2_view3d_toggle(void);      /* F9 */
void gta2_view3d_draw_begin(void);  /* top of the game's draw, sub_00461960 */
void gta2_view3d_draw_end(void);    /* after the world is drawn, 0x0045A619, before gta2_world_drawn's work */
void gta2_view3d_sprite(uint32_t spr); /* sub_004BE060 entry, ecx = the sprite */
void gta2_view3d_sprite_end(void);  /* sub_004BE060 on its way out, 0x004BE563 */
void gta2_view3d_arrows_begin(void); /* the HUD's arrows about to be drawn, sub_004C84C0 called at 0x004CA4D8 */
void gta2_view3d_arrow_one(uint32_t arrow); /* sub_004C82C0 entry, ecx = the arrow drawn */
void gta2_view3d_arrows_end(void);  /* sub_004C84C0 returned */
void gta2_view3d_shutdown(void);    /* the process is leaving (hle_on_exit, any thread): the hook goes */
void gta2_view3d_pass(void *cmdbuf, void *color);  /* hle_metal_at_target's callback when gta2_view3d_active() (latched per frame): the city */
int  gta2_view3d_active(void);      /* 1: the 3D pass has work this frame (on at its start, the map and tiles ready): the city or the check */
int  gta2_view3d_drawn(void);       /* 1: the 3D pass draws the world this frame (on, ready, not the top-down check) */
int  gta2_view3d_cam_yaw(float *yaw);   /* 1 and the shown camera's heading (radians, 0 north, clockwise: gta2_view3d_cam.h) when the last frame drawn had GTA III's camera on the ped on foot */
int  gta2_view3d_check_word(const char *w);   /* 1: GTA2_3D_CHECK holds w as a whole comma-separated word ("peds" is not in "peds2") */
const char *v3d_style_name(void);  /* the style the game loaded: "wil", "ste", "bil" (wil.sty, ste.sty, bil.sty, the path at [0x5EC070+0x100]) or NULL */
struct surf;
void gta2_view3d_forget(struct surf *s);   /* a texture going away (hle_metal_free_hook): its kept sprite parts go */

#endif
