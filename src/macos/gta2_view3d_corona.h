/*
 * gta2_view3d_corona.h - GTA III's coronas in GTA2's 3D view: the glow of a car's lamp, a street
 * lamp or the sky's lights, one pass shared by whoever has a light to show.
 *
 * A corona is a camera-facing quad at a point, drawn additively (ONE, ONE), depth tested and not
 * written, after the sprites. It is moved toward the eye by its own size, so the lamp housing or
 * the car body that holds the light does not cut it, while a wall between the eye and the light
 * still hides it. Its colour is rgb * intensity * texture, thinned by the city's fog at the point.
 *
 * Here (pure C, tested): the capped static queue and the brightness rule. gta2_view3d_corona.m
 * has the Metal side. Only what is drawn changes: the game's memory is never touched.
 */
#ifndef GTA2_VIEW3D_CORONA_H
#define GTA2_VIEW3D_CORONA_H

#include <stdint.h>

#define V3D_CORONA_MAX 2048                               /* coronas of one texture in a frame */
#define V3D_CORONA_TEX 8                                  /* textures (slots) in a frame */
/* GTA III's sunny midday SprBght (data/timecyc.dat): the weakest a corona gets. */
#define V3D_CORONA_DAY 0.3f

/* A corona: its place (blocks), its half side (blocks), its colour 0..1 and the final intensity
 * factor; 32 bytes, the shader's instance (k_v3d_corona_src in gta2_view3d_shaders.metal.h). */
typedef struct { float pos[3]; float size; float rgb[3]; float intensity; } v3d_corona_t;

/* One frame's coronas: c[slot][0..n[slot]-1]; lost counts the ones not kept (since the last clear). */
typedef struct { v3d_corona_t c[V3D_CORONA_TEX][V3D_CORONA_MAX]; int n[V3D_CORONA_TEX]; uint32_t lost; } v3d_corona_queue_t;

void v3d_corona_clear(v3d_corona_queue_t *q);
/* Adds c to the slot: 0, or -1 (counted in lost) when the slot is out of range, the slot is full or
 * the intensity is not above 0. */
int v3d_corona_push(v3d_corona_queue_t *q, int slot, const v3d_corona_t *c);
/* The brightness from GTA2's game light a (0..1: gta2_view3d_sky_light(), g3s_game_light of the scene
 * light read at the world's end, in every "3D sky" mode): clamp(max(V3D_CORONA_DAY, 1 - a),
 * V3D_CORONA_DAY, 1). GTA2's daylight (1) gives GTA III's midday, a dark level up to 1. */
float v3d_corona_bright_ambient(float a);

#ifdef __OBJC__
#import <Metal/Metal.h>
/* Begins a frame (once a pass, after the uniforms, before the props draw): clears the queue and
 * keeps U (the frame's uniforms), the camera's right and up (the view's rows) and bright (the car coronas'). 1: coronas
 * are drawn this frame; 0: nothing is (the GPU objects could not be made, said once). */
int gta2_view3d_corona_frame(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const float view[16], float bright);
/* This frame's brightness: the car coronas multiply it into their intensity (with the GTA III sky the city's pass
 * gives the hour's SprBght, clamped to 0..1, else v3d_corona_bright_ambient). A GTA III 2dfx lamp's corona
 * (gta2_view3d_night.h) does not: it keeps its own colour and size, as re3 registers it. */
float gta2_view3d_corona_bright(void);
/* This frame's slot for a texture (the same for the same texture), or -1 for nil or when the slots are full. */
int gta2_view3d_corona_slot(id<MTLTexture> t);
/* The module's own soft round glow (made once, on first use of a frame; valid until
 * gta2_view3d_corona_exit), for a corona that has no GTA III texture; nil outside a frame. */
id<MTLTexture> gta2_view3d_corona_glow(void);
/* Queued between frame and flush, on the drawing thread; intensity is final (bright already in it). */
void gta2_view3d_corona_add(int slot, const float pos[3], float size, const float rgb[3], float intensity);
/* Draws one instanced draw per used slot and ends the frame. The encoder's pipeline, depth state
 * and buffers 0 to 2 are then the coronas': the caller sets its own. */
void gta2_view3d_corona_flush(id<MTLRenderCommandEncoder> e);
void gta2_view3d_corona_exit(void);                       /* the drawing thread's: the GPU objects released */
#endif

#endif
