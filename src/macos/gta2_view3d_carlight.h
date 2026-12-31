/*
 * gta2_view3d_carlight.h - GTA2's car lights on the GTA III models in GTA2's 3D view: which of the car's delta bits
 * (car+8, the mask GTA2's 2D draws over the car, gta2_hd.c) are lit lamps, and where a lamp sits on the model.
 *
 * The bits are the traced ones (.superpowers/sdd/cardetail-research/trace-findings.md, cardetail Task 1, and the
 * spec's corrected table, ruling CD1):
 *  - 6 / 23 the headlight left / right, on every model, the pop-up one too (sub_00425590 sets them, sub_00425650
 *    clears them; a pop-up model, CARI +0x0D & 2, tester 0x0041FF10, steps 11..14 -> 6 and 28..31 -> 23 in
 *    sub_00423C30: those are the lamp rising, not lit, and on any other model the doors 2 and 3 frames);
 *  - 5 / 22 the brake light left / right (sub_004213D0 sets, sub_00421430 clears);
 *  - 15 / 16 the roof: 16 the siren's phase B; 15 the siren's phase A, the roof lights with the headlights (CARI
 *    +0x0C & 4, tester 0x0041FEC0), the for-hire light (+0x0C & 0x20, sub_00423B50) or a roof decal (+0x0C & 0x40,
 *    set once at the car's creation, 0x00426C1C..0x00426C32: model 67's dish in wil, no light);
 *  - 17 / 18 the rear emergency light right / left (0x004229E0, 0x00422920).
 * A lamp broken by a dent is a bit the game cleared: the mask is the truth, nothing is kept between frames.
 *
 * Unmirrored deltas (bits under 22) are the car's left, GTA III's -x; GTA III gives each lamp dummy for one side and
 * mirrors it across x. The heads and brakes sit at GTA III's lamp dummies; the roof and rear lights, which GTA III's
 * models have no dummy for, at the place GTA2's own picture of the car gives them: the centroid of their delta's pixels
 * (the style's runs, as gta2_hd.c's comp_map walks them) mapped onto the model's box and dropped onto the top of its
 * solid mesh, in the colour of the delta's brightest pixels. Pure C, tested (tests/gta2_view3d_carlight_test.c). Only
 * what is drawn changes.
 */
#ifndef GTA2_VIEW3D_CARLIGHT_H
#define GTA2_VIEW3D_CARLIGHT_H

#include <stdint.h>
#include "gta2_cars3d.h"

enum { V3D_CL_HEAD_L, V3D_CL_HEAD_R, V3D_CL_BRAKE_L, V3D_CL_BRAKE_R, V3D_CL_ROOF_A, V3D_CL_ROOF_B, V3D_CL_REAR_R,
       V3D_CL_REAR_L, V3D_CL_N };

/* How the headlight and brake-light coronas are drawn (gta2_view3d_cars.m), GTA III's "corona" texture at the lamp's
 * point, intensity gta2_view3d_corona_bright() (weak by day, strong in the dark: the owner's decision 1) times the
 * car's fade. Starting values, to be set by eye against GTA III captures in the plan's Task 7:
 *  - HEAD_RGB: white, the spec's colour for a headlight (GTA III's head coronas are a near-white glow);
 *  - BRAKE_RGB: red, the spec's colour for a brake light;
 *  - HEAD_SIZE: the corona's half side in blocks: about half a GTA III unit at the cars' fit (some 0.2 blocks a unit),
 *    a glow a little wider than the lamp, as GTA III's reads beside the car body;
 *  - BRAKE_SIZE: a little smaller, the tail lamps being smaller than the headlights on GTA III's models;
 *  - BRAKE_GAIN: the brake's intensity over the head's: a red corona adds one channel of three, so at the head's
 *    intensity it reads fainter than GTA III's brake, which is the stronger of its rear coronas. */
#define V3D_CL_HEAD_RGB { 1.0f, 1.0f, 1.0f }
#define V3D_CL_BRAKE_RGB { 1.0f, 0.0f, 0.0f }
#define V3D_CL_HEAD_SIZE 0.10f
#define V3D_CL_BRAKE_SIZE 0.08f
#define V3D_CL_BRAKE_GAIN 1.5f
/* The roof and rear lights (siren, roof light, for-hire light, rear emergency lights), likewise starting values for Task
 * 7's captures:
 *  - SIREN_SIZE: the corona's half side in blocks, a little over the headlight's: GTA III's siren coronas are the
 *    largest a car shows;
 *  - ROOF_LIFT: blocks over the top of the model's solid mesh at the light's place, a light bar's height over the roof
 *    (the corona is also moved toward the eye by its size, so the roof does not cut it). */
#define V3D_CL_SIREN_SIZE 0.13f
#define V3D_CL_ROOF_LIFT 0.02f
/* Not a light (v3d_carlight_not_light): model 19's display (its creation leaves it out of the decal rule,
 * sub_004217D0: car+0x84 == 0x13, called at 0x00426C27) and the roof decal's CARI flag (+0x0C & 0x40: the tester
 * 0x0041FEF0, through sub_00421680, called at 0x00426C1C). */
#define V3D_CL_DISPLAY_MODEL 19
#define V3D_CL_CARI_DECAL 0x40u

/* The car's lit lamps, a mask of 1u << V3D_CL_*, from its delta mask: HEAD_L/R bits 6/23, BRAKE_L/R 5/22, ROOF_A/B
 * 15/16, REAR_R/L 17/18. A pop-up model's lit lamp is 6/23 as every model's (the trace, CD1), so no pop-up flag is
 * taken: 11..14/28..31 are never a light, rising lamp or door frame. model: the car's key when it is under 256 (its
 * GTA2 model), else -1; cari0: its model's CARI flags byte rec+0x0C (v3d_car_t.cari[0]; 0 when unread). The ROOF and
 * REAR bits that are no light (v3d_carlight_not_light) are never lit: the caller counts them as "not a light". */
uint32_t v3d_carlight_lit(uint32_t deltas, int model, uint8_t cari0);

/* The lights of a car whose bits are no light, a mask of 1u << V3D_CL_*, by the game's own rules (the trace, cardetail
 * Task 1): model V3D_CL_DISPLAY_MODEL's 11..20 are a display (the script command 0x0047D1E0 writes them), so all its
 * ROOF and REAR; any other model with the roof decal's flag (cari0 & V3D_CL_CARI_DECAL: set once at the car's creation,
 * sub_00421810 at 0x00426C1C..0x00426C32, never cleared; the TV van's dish, model 67 in wil, 340 pixels of delta 15)
 * has its 15 a decal, so its ROOF_A; its 16, the siren's phase B, stays a light (CD4). 0 for any other car. */
uint32_t v3d_carlight_not_light(int model, uint8_t cari0);

/* The delta bit of a light (the table above), -1 for none. The ROOF and REAR bits, under 22, are their delta's number
 * in the style too (sub_004C0290 applies delta n for bit n). */
int v3d_carlight_bit(int light);

/* 1 and out, the model-space point of a HEAD_* or BRAKE_* lamp; 0 (out untouched) for any other light or when the
 * model lacks the dummy. HEAD uses the model's "headlights", BRAKE its "taillights"; the left is x = -|x|, the right
 * +|x|. flip: the table entry turns the model half a turn, so the car's front lamps are the model's taillights, its
 * brake lights the model's headlights, and its left the model's +x. */
int v3d_carlight_point(const g3c_model_t *m, int light, int flip, float out[3]);

/* A light's corona intensity: for a HEAD_* or BRAKE_* lamp bright (the frame's corona brightness,
 * gta2_view3d_corona_bright(): weak by day) times alpha (the car's fade), times V3D_CL_BRAKE_GAIN for a brake; for a ROOF_*
 * or REAR_* light alpha alone, at any hour (GTA III's sirens show at noon; the dimming is the heads' and brakes', the
 * plan's ruling). 0 when that is not above 0 (a car faded out at the view's edge, alpha 0; a dark frame; NaN) or for
 * no light: the caller then queues and counts no corona. */
float v3d_carlight_intensity(int light, float bright, float alpha);

/* ---- the roof and rear lights' place and colour, from GTA2's own picture of the car ----
 * The style's deltas (style+0x54: per absolute sprite a count at +2 and from +4 per delta a pointer and a u16 size):
 * runs of a u16 offset, a u8 length and that many palette indices, the offset moving a cursor on from the end of the
 * run before, pitch 256 (x = cursor & 255, y = cursor >> 8). */

/* Walks runs (size bytes) as gta2_hd.c's comp_map walks the game's two appliers: unmirrored as sub_004C0290 (the bits
 * under 22), or mirrored across the sprite's width as sub_004C02D0 (bits from 22: pixel x lands at w - 1 - x). The pixel
 * count, with the centroid at pixel centres (x + 0.5, y + 0.5) in out; 0 (out untouched) for no pixel; -1 for runs cut
 * short, a pixel outside w x h, or w or h not above 0. */
int v3d_delta_centroid(const uint8_t *runs, uint32_t size, int w, int h, int mirrored, float out[2]);

/* The mean rgb (rounded) of the brightest quarter of the runs' pixels (at least one; by luminance 299 R + 587 G + 114 B,
 * the lower palette index first on a tie), through pal: the sprite's palette, colour c as 0x00RRGGBB (PPAL's B, G, R
 * bytes read as a little-endian word). The pixel count; 0 (out untouched) for none; -1 for runs cut short. */
int v3d_delta_colour(const uint8_t *runs, uint32_t size, const uint32_t pal[256], uint8_t out[3]);

/* Image pixel px (of a w x h sprite) to the model's x, y, over its box: un, vn are the pixel's fractions within part,
 * the image's part that shows (s0, t0, s1, t1, fractions of w and h: v3d_car_t.part), so its edges are the box's (the
 * fit, g3c_fit, scales the box's length to the part's and centres it there); y = bbox_min.y + vn * (bbox_max.y -
 * bbox_min.y), the image's bottom being the front (the trace: the headlight delta in the bottom rows); x = centre.x -
 * (un - 0.5) * (bbox_max.x - bbox_min.x), image +x being the car's left (the trace: delta 6 at x > w/2 on all 15
 * models), GTA III's -x. A part of no width or height on an axis is taken as the whole image on it. Both axes are
 * proportional to the box, not the inverse of the car's uniform fit: x is a fraction of the model's own width, and a
 * table entry's scale= and at= are not applied (in today's table only the trailers, keys 55 and 65, have them, and
 * they have no light deltas). */
void v3d_delta_to_model(const float px[2], int w, int h, const float part[4], const g3c_model_t *m, float out[2]);

/* The delta bits of the doors' frames: 7..10 / 24..27 doors 0 / 1, 11..14 / 28..31 doors 2 / 3 (or, on a pop-up model,
 * its lamp rising). An open door widens the car's picture, and with it the image's part that shows. */
#define V3D_CL_DOOR_BITS 0xFF007F80u

/* 1 when a car's draw may measure its key's roof and rear lights (v3d_delta_to_model against its part): part_ok, the
 * part came from the image's texels (not opaque_part's whole-image fallback for want of them), and no door bit
 * (V3D_CL_DOOR_BITS) is set in deltas. 0: the measurement waits for a later draw. */
int v3d_carlight_measure_ready(int part_ok, uint32_t deltas);

/* 1 and *z, the highest z (model space) where the vertical line at x, y meets a triangle of m's solid intact mesh; 0
 * (*z untouched) when none does. The solid intact mesh: the parts g3c_part_drawn(m, i, G3C_INTACT) draws, the extraN
 * left out (one is shown a car, which is not known here), each part's vertices through its part-to-model matrix, less
 * its see-through sub-meshes (a material alpha under 255, or a texture of c with the alpha flag, as the cars' drawing
 * sorts them; c may be NULL, and then only the material alpha is known). A triangle standing upright (no area seen from
 * above) is not met; its edges are; an index past the part's vertices or a sub-mesh past its indices is not read. */
int v3d_model_top_z(const g3c_cache_t *c, const g3c_model_t *m, float x, float y, float *z);

#endif
