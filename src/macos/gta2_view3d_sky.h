/*
 * gta2_view3d_sky.h - GTA2 in 3D: GTA III's sky, fog and light, from the timecyc.dat of the user's own disc.
 *
 * The option "3D sky" ([game] sky3d=gta3|classic, gta_menu.c) says whether the 3D view shows GTA III's sky or the
 * classic one. With gta3, the cache (gta2_sky.h: tools/gta3_xbox_sky.py's output in [game] sky3d_dir, gta3-sky/ beside
 * the ini) is read at start (gta2_main.c) or at the first 3D frame after the option turns on, and freed when it turns
 * off. A missing or broken cache is said once and leaves the classic sky, until the option is turned off and on again.
 *
 * Each frame, from the city's pass, gta2_view3d_sky_update takes the scene light read at the world's end
 * (gta2_light_ambient() at gta2_view3d_draw_end, 0x0045A619) and makes the game's light a of it (g3s_game_light), the
 * hour (GTA2_3D_SKY, else F10's "3D sky time": h1 GTA2's light by g3s_hour_level of a, h2 the 3D clock from "3D sky
 * hour" with the game's time, h3 the Mac's clock, h4 the fixed hour), the weather (GTA2_3D_SKY, else "3D weather": at
 * once at start, at the option's turning on, at a new level and with GTA2_3D_SKY; a change of "3D weather" while the
 * sky is on blends over V3D_WEATHER_BLEND_S game seconds, g3s_weather_change and g3s_weather_step), the mixed timecyc row and the city's tone E (g3s_tone: what the hour takes beyond the game's light; 1
 * under h1). The city's uniforms then take SkyBot as the sky and fog colour, E as the tone and GTA III's fog from FogSt
 * to FarClp; gta2_view3d_sky_draw paints the gradient before the city.
 *
 * Classic draws exactly what the 3D view drew before: the caller's g_sky, tone 1, GTA III's fog off. Nothing here
 * reads or writes the game's memory: the hour and the weather live only in the 3D view.
 */
#ifndef GTA2_VIEW3D_SKY_H
#define GTA2_VIEW3D_SKY_H

#include "gta2_sky.h"

/* At start, as the cars do: with the 3D view and the option on, the cache is read now (else at the first frame). */
void gta2_view3d_sky_start(void);
/* The process is leaving (any thread): freed if this is the drawing thread, else left to _exit. */
void gta2_view3d_sky_exit(void);

/* Once a frame, from the city's pass, with the scene light read at the world's end: follows the option, sets a, the
 * hour, the weather and the row. 1 when the GTA III sky is on this frame. */
int gta2_view3d_sky_update(double game_t, float scene);
/* This frame's game light a (g3s_game_light of the scene); valid when classic too. */
float gta2_view3d_sky_light(void);
/* A level's map was read anew (gta2_view3d.m): the once-a-level lines may be said again, and the weather is taken at once. */
void gta2_view3d_sky_new_level(void);
/* This frame's mixed row; NULL when classic. */
const g3s_row_t *gta2_view3d_sky_row(void);
/* This frame's hour, 0..24 (valid while the row is not NULL; the last one, or 12, otherwise). */
float gta2_view3d_sky_hour(void);
/* The open cache; NULL when there is none. */
const g3s_cache_t *gta2_view3d_sky_cache(void);
/* Weather w's weight in this frame's mix (g3s_weight); 0 when classic. */
float gta2_view3d_sky_weight(int weather);
/* The city's uniforms' sky part. On: 1, sky = SkyBot / 255, tone = (E, 1), fog3 = (FogSt, FarClp in blocks, 1, 0).
 * Classic: 0, after writing tone = 1 and fog3 = 0; sky is left to the caller (g_sky). */
int gta2_view3d_sky_uniforms(float sky[4], float tone[4], float fog3[4]);

#ifdef __OBJC__
#import <Metal/Metal.h>
/* First in the city's encoder: one full-screen triangle, depth compared always and not written, mix(SkyBot, SkyTop,
 * v3d_sky_grad(y, horizon)) per pixel (re3's band). Nothing when classic. The encoder's pipeline, depth state and
 * fragment buffer 0 are then the sky's: the caller sets its own. */
void gta2_view3d_sky_draw(id<MTLRenderCommandEncoder> e, const float vp[16], const float view[16], const float eye[3]);
/* The cache's texture by name, made on the GPU once (retained here until the cache closes), or nil. */
id<MTLTexture> gta2_view3d_sky_texture(id<MTLDevice> dev, const char *name);
#endif

#endif
