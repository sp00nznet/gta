#ifndef GTA1_PRESENT_H
#define GTA1_PRESENT_H

/* GTA1's frames drawn on the GPU with GTA2's presenter (gta2_metal_present.m):
 * picture presets, FXAA, a .cube LUT and the scaler, all optional. With all
 * of them off the presenter is screen.c's own path, untouched. */

/* After hle_screen_open: the presenter on SDL's Metal device. 0, or -1 when
 * SDL does not render with Metal (the effects then stay off). */
int gta1_present_start(void);
/* 0 Classic (the original picture), 1 Enhanced, 2 Remastered. */
void gta1_present_preset(int preset);
/* 0 off, 1 FXAA, 2 SMAA (on the world alone, the HUD kept). */
void gta1_present_aa(int mode);
/* 0 off (screen.c's scaling), 1 Lanczos, 2 MetalFX when enlarging. Returns the mode set. */
int gta1_present_scaler(int mode);
/* A .cube 3D LUT at strength 0..1. 0, or -1 (refused, with the reason printed). */
int gta1_present_lut(const char *path, float strength);
int gta1_present_preset_of(const char *name);    /* -1 if none */
int gta1_present_scaler_of(const char *name);    /* -1 if none */
void gta1_present_report(void);

/* The world before the HUD (main.c, at the top of sub_00483390): whether it
 * is wanted (SMAA or bloom on), and the city's pixels (RGB565, w x h, valid
 * until the next call) with the page they were drawn in. */
int gta1_present_world_wanted(void);
void gta1_present_world_taken(const uint16_t *px, int w, int h, const void *page);
/* 60/120 FPS (gta1_fps.c): whether the presenter is up; that it must take
 * every frame (the frames between the game's are only on the GPU path); and
 * the pixels of the next frame presented, the drawing page's (RGB565 at the
 * frame's size), instead of the page shown. */
int gta1_present_on(void);
void gta1_present_need(int on);
void gta1_present_override(const uint8_t *px, int pitch);
/* Bloom over the world: strength 0..2 (0 off), -1 for the preset's. */
void gta1_present_bloom(float strength);
/* The HUD enlarged in whole pixels, from the edge each element lies at:
 * 1 as drawn, 2..4, or 0 for the size it had at 640x480. */
void gta1_present_hud(int scale);
/* The HUD enlarged by Scale2x / Scale3x (1) instead of whole pixels (0). */
void gta1_present_hud_smooth(int on);
/* The picture's gamma, 0.5..3.0 (1 the original): 255 * (v / 255) ^ (1 / gamma). */
void gta1_present_gamma(float gamma);

#endif
