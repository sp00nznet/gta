/*
 * gta2_view3d_rain.h - GTA2 in 3D: GTA III's rain under GTA III's sky (the sky plan's Task 8): falling drops and
 * splashes on the ground around the player, as much of them as the rainy weather weighs in the sky's mix.
 *
 * With "3D sky" at gta3 (gta2_view3d_sky.h) and the rainy weight above 0, once a frame in the city's pass, after the
 * coronas' flush and before the arrows:
 *  - the drops: RAINDROP's frames (raindrop1-4) and RAINDROP_SMALL's (rainsmall), taken in turn, upright quads facing
 *    the camera's right, their half side rain.txt's size in GTA III units, in blocks, times V3D_RAIN_SCALE. They
 *    fall from the eye's z + V3D_RAIN_TOP down to their own column's ground (g3s_ground_z: the street, a roof, a
 *    bridge's deck) in their particle's life (rain.txt), inside a box of
 *    +- V3D_RAIN_HALF blocks around the camera's target, fixed in the world (a drop that leaves the box as the player
 *    walks comes in at its other side);
 *  - the splashes: RAIN_SPLASH's frames (splash1-5) played over its life, upright and facing the camera like GTA III's
 *    particles, standing on their column's ground (g3s_ground_z, where the drops land) in the same box, their half side
 *    rain.txt's size likewise.
 * Both are additive (ONE, ONE), their colour particle.cfg's grey (V3D_RAIN_*_GREY) times the texture's colour and
 * alpha, times the city's tone (rain receives light, as the smoke does), thinned by the city's fog; depth tested, not
 * written. A drop or splash over a covered point (g3s_covered: a roof, a bridge, a tunnel's ceiling) is not drawn, and
 * with the eye covered none are.
 *
 * The places come from a fixed-seed LCG of our own (g3s_rain_rand from g3s_rain_seed of V3D_RAIN_SEED), stepped by game
 * time: each drop and splash is drawn again from the LCG at every new life, from its index and the number of lives
 * since game time 0, and laid in the box by g3s_rain_wrap. The game's own
 * random numbers are never read or advanced. A paused game stands its rain still.
 *
 * Classic draws nothing (ruling K13): the classic sky has no rain. A texture the cache lacks leaves its drops undrawn.
 * GTA2_3D_CHECK=sky: a line every 5 s, "[3d] rain: check: ...", with this frame's amount and the drops and splashes
 * drawn, covered and left without a texture.
 *
 * The pools are fixed: two static lists and three instance buffers made once (cycled by frame), nothing a frame. The
 * game's memory is never read or written here: the map is the 3D view's copy.
 */
#ifndef GTA2_VIEW3D_RAIN_H
#define GTA2_VIEW3D_RAIN_H

#include "gta2_sky.h"

/* The box around the camera's target, half its side in blocks, and how far over the eye the drops start. */
#define V3D_RAIN_HALF 6.0f
#define V3D_RAIN_TOP 3.0f
/* The pools, fixed. */
#define V3D_RAIN_MAX 1024
#define V3D_SPLASH_MAX 128
/* The amount used at full rain (the rainy weight 1; fewer as it weighs less), chosen from the view's geometry: this task
 * has no game run, and the sky's Task 10 captures check it by eye. The box is 12 x 12 blocks; the drops fall from 3
 * blocks over the eye, which stands 1.5 to 2 blocks over the target in the follow cameras (more as GTA III's camera
 * pitches down), so about 5 blocks: some 720 cubic blocks. 640 drops are about 0.9 a cubic block, about 4.4 over each
 * square block of street, each a streak of half a block or so: rain that reads as heavy without hiding the street.
 * 96 splashes of 0.25 s are 384 a second on the box's 144 square blocks, about 2.7 a square block a second. */
#define V3D_RAIN_DROPS 640
#define V3D_RAIN_SPLASHES 96
/* rain.txt's sizes are GTA III's (RAINDROP 0.4, RAINDROP_SMALL 0.3, RAIN_SPLASH 0.08 units on the owner's disc). GTA2's
 * camera stands about four times as far from the player, in GTA III units, as GTA III's own (FOOT_BACK 4 blocks, 21
 * units, against GTA III's on-foot follow distance of about 5), so the particles are drawn four times their size to
 * look on the screen as big as GTA III's. */
#define V3D_RAIN_SCALE 4.0f
/* particle.cfg's colour columns B C D of the three particles (the owner's disc: RAINDROP 64, RAINDROP_SMALL 16,
 * RAIN_SPLASH 32, a grey each), which rain.txt does not keep. */
#define V3D_RAIN_DROP_GREY (64.0f / 255.0f)
#define V3D_RAIN_SMALL_GREY (16.0f / 255.0f)
#define V3D_RAIN_SPLASH_GREY (32.0f / 255.0f)
/* The LCG's fixed seed (g3s_rain_seed; any number, this one is ours). */
#define V3D_RAIN_SEED 0x2A5C3E91u

#ifdef __OBJC__
#import <Metal/Metal.h>
/* Once a frame, from the city's pass, after gta2_view3d_corona_flush and before the arrows: u the city's uniforms
 * (U, ulen bytes), view the camera's view (column-major), eye its eye and tgt its target (blocks), m the 3D view's map
 * (NULL: nothing is covered), game_t the game time this frame shows (s). Nothing when the rainy weight is 0 (classic,
 * or a weather without rain). The encoder's pipeline, depth state and buffers are then the rain's: the caller sets its
 * own. */
void gta2_view3d_rain_draw(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const float view[16], const float eye[3],
                           const float tgt[3], const v3d_dmap_t *m, double game_t);
#endif
/* The process is leaving (any thread, before the sky's exit: the rain uses its textures): the GPU objects are freed if
 * this is the drawing thread, else left to _exit; no frame draws again. */
void gta2_view3d_rain_exit(void);

#endif
