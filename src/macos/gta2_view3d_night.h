/*
 * gta2_view3d_night.h - GTA2 in 3D: the night under GTA III's sky (the sky plan's Task 6): the 2dfx lamps of GTA III's
 * street props, as coronas and as pools of light on the ground, and the cars' headlight beams on the ground.
 *
 * With "3D sky" at gta3 (gta2_view3d_sky.h), each frame takes the sky's row, hour, rainy and foggy weights and the
 * screen clock (gta2_view3d_night_frame). Then:
 *  - every GTA III prop drawn ("3D objects" at GTA III: gta2_view3d_props_draw) hands over its model and matrix
 *    (gta2_view3d_night_prop); each 2dfx light of that model (lights.bin of the sky's cache) that is lit by its flash
 *    type (g3s_lamp_on: the hour, the rain, the screen clock, the light's index in its model and the object's byte
 *    g3s_seed of its place) gets a corona in its own texture, size and colour, faded by distance (g3s_corona_fade) and
 *    grown by fog (g3s_corona_fog_scale), as re3 registers a 2dfx corona: no SprSz, no SprBght, no
 *    gta2_view3d_corona_bright(); and, when its shadow size is above 0, a pool of light under it, its colour at
 *    g3s_pool_alpha (intensity / 255 x SprBght), kept for the ground;
 *  - in the sprite pass, just before the shadows' flush (ruling K9), gta2_view3d_night_ground lays the pools and one
 *    headlight beam a car (gta2_view3d_cars_headlights, "3D cars" at GTA III) on the ground as glows
 *    (gta2_view3d_shadow_glow), the beam at LightShd / 100, so there is none by day.
 * Classic does nothing here. A light whose texture the cache lacks is counted, not drawn.
 *
 * A lamp of any other source (props' hung lamp heads, a traffic light) goes through gta2_view3d_night_lamp with its
 * world point and a g3s_light_t: its 2dfx light from lights.bin (g3s_lights of its model), or one filled from a table.
 *
 * The game's own light list stays unused (spec decision 6): with the game's lighting on it holds 24 to 29 lights in
 * world places, the traffic lights' among them (Task 1's findings), for later work.
 *
 * GTA2_3D_CHECK=sky: a line every 5 s, "[3d] night: check: ...", with the lamps lit, coronas, pools and beams a frame,
 * the lights of unknown flash types and the ones lost (no corona slot, the pool list full, another pool texture) or
 * without a texture.
 *
 * Only what is drawn changes: the game's memory is never read or written here.
 */
#ifndef GTA2_VIEW3D_NIGHT_H
#define GTA2_VIEW3D_NIGHT_H

#include <stdint.h>

#include "gta2_sky.h"

/* Pools of light kept a frame (a lamp in view with a shadow size: wil places about 700 lamps, about a third of them in
 * view at once). Past it they are counted as lost. */
#define V3D_NIGHT_POOLS 512

/* The headlight beam, by eye (the findings leave it alone; re3's own numbers are not copied). The texture, GTA III's
 * "headlight" of particle.txd, is one picture for a car's two lamps: two bright lobes at its bottom edge, 0.375 of its
 * width apart, opening into one fan toward its top. So a car's two lit heads (gta2_view3d_cars_headlights lists them one
 * after the other, with the same forward) share one beam; a lone lit head has a beam of half the width at its lamp.
 *  - V3D_BEAM_LEN: the beam's length ahead of the lamps, blocks. A GTA2 car is about one block long: the light reaches
 *    about two car lengths ahead, as GTA III's does about two of its car lengths.
 *  - V3D_BEAM_WID: the beam's width, blocks. A GTA III car fitted to GTA2's sprite has its heads about 0.35 block
 *    apart, and the texture's lobes are 0.375 of its width apart: 0.35 / 0.375, about 0.9.
 *  - V3D_BEAM_RGB: a warm white, the halogen lamps of GTA III's cars (their head coronas are white too).
 *  - V3D_BEAM_GAIN: the beam's strength at full night (LightShd 100): the texture's middle is about 0.6 luminance, so
 *    the street under the beam gains about 0.3 over a city the night's tone has darkened to about half.
 *  - V3D_BEAM_PAIR: two lit heads farther apart than this (blocks) are not one car's pair. */
#define V3D_BEAM_LEN 1.8f
#define V3D_BEAM_WID 0.9f
#define V3D_BEAM_RGB { 1.0f, 0.95f, 0.8f }
#define V3D_BEAM_GAIN 0.5f
#define V3D_BEAM_PAIR 0.8f

/* Once a pass, from the city's pass, after gta2_view3d_corona_frame and before the props draw, with the eye (blocks):
 * this frame's row, hour, rainy and foggy weights and hle_ticks_ms(). Nothing when the sky is classic. */
void gta2_view3d_night_frame(const float eye[3]);
/* A GTA III prop drawn this frame: its model's name (matched in any case) and its model-to-world 3 x 4 (row-major,
 * blocks). Each lit 2dfx light of the model gets its corona and pool (gta2_view3d_night_lamp), at the matrix times the
 * light's place, with the light's index in the model and g3s_seed of the matrix's translation. Nothing for a model with
 * no lights, outside a frame or with the sky classic. */
void gta2_view3d_night_prop(const char *model, const float m[12]);
/* One lamp: its world point at (blocks), its light l (colour, corona texture and size, corona far clip, shadow texture,
 * size and intensity, flash type, all in GTA III's units as lights.bin has them; pos and range unread), its index
 * within its model (the flashes' phase) and its object's byte (g3s_seed). */
void gta2_view3d_night_lamp(const float at[3], const g3s_light_t *l, uint32_t index, uint8_t seed);
/* A traffic light's lit lamp (gta2_view3d_props_signal_lamp returned 2): its lens' centre at lens (blocks), the lamp bar's
 * frame (549 red, 551 amber, 550 green) and its sprite fade (0..1). With the sky on, at any hour (re3 lights the lamp by
 * the signal, not the night), queues re3's corona for that lamp (g3s_signal_corona: its colour times SprBght times 0.7,
 * no tone, no gta2_view3d_corona_bright; faded by g3s_corona_fade at G3S_SIGNAL_FAR and by fade) and a pool of light on
 * the ground under it (shad_exp, G3S_SIGNAL_POOL_HALF wide, the lamp's colour at g3s_signal_pool times fade), in the
 * lamps' pool list, bound and loss count. Same call window as gta2_view3d_night_lamp: between gta2_view3d_night_frame and
 * gta2_view3d_night_ground. A frame that lights no lamp (not 549 to 551), a sky that is classic or a call outside the
 * window queues nothing. */
void gta2_view3d_night_signal(const float lens[3], int frame, float fade);
/* In the sprite pass, between gta2_view3d_shadow_frame and its flush (immediately before the flush, after the car and
 * people models and the objects): the pools kept, then the headlight beams. Ends the night's frame. */
void gta2_view3d_night_ground(void);
/* The process is leaving (any thread, before the sky's exit: the lamps use its textures): nothing is owned here; no
 * frame starts again. */
void gta2_view3d_night_exit(void);

#endif
