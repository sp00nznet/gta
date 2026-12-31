/*
 * gta2_view3d_carfit.h - GTA III cars in GTA2's 3D view: the per-car maths
 * between mode A's captured car and the model (gta2_view3d_cars.m draws).
 * Pure C, no Metal and no guest memory: the unit test drives it with numbers.
 *
 * Units are blocks, x east, y south, z up (the map's). A car comes as mode
 * A's corners: the world corners the game puts its image's top-left,
 * top-right, bottom-right and bottom-left on, trimmed to the part of the
 * image that shows (v3d_spr_part). A car's front is its image's bottom
 * edge: the car looks from the top edge's middle to the bottom edge's
 * middle. Measured, not assumed: in classic-driving (work/b6/r6), every
 * moving car of the 14 models seen moved toward its corners' bottom edge
 * (frame-to-frame steps of 0.02 to 1 block: 4,867 toward the bottom edge,
 * none toward the top). The car's facing is taken from the corners alone,
 * not from the sprite's Ang16 heading [sprite+0x00]: the corners are where
 * the game draws the car, whatever that angle's convention (0 is south, as
 * v3d_heading_of_ang16 now reads it).
 *
 * GTA III's model space is +X right, +Y forward, +Z up (right-handed); the
 * GTA2 world is left-handed (y south), so the model-to-world matrix maps the
 * model's right, forward and up onto the car's: what is on the car's right
 * stays on its right, seen from above.
 */
#ifndef GTA2_VIEW3D_CARFIT_H
#define GTA2_VIEW3D_CARFIT_H

#include <stdint.h>
#include "gta2_view3d_map.h"

#define V3D_ROOF_BINS 32768      /* 5 bits a channel */

/* The roof's colour of a car's image: among the texels of the rect (x0, y0,
 * w, h) of an ARGB image stride texels wide that show (alpha at least half,
 * not keyed; keyed may be NULL), the commonest colour quantized to 5 bits a
 * channel, given as the mean of the texels in that bin. Near-black texels
 * (no channel over 0x18: the image's outline) count only when nothing else
 * shows. hist: V3D_ROOF_BINS zeroed counters, left zeroed. Returns the
 * texels in the bin, 0 when none shows (out untouched). */
int v3d_roof_rgb(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h,
                 uint16_t *hist, uint8_t out[3]);

/* A car's place from its corners c (the image's top-left, top-right,
 * bottom-right, bottom-left): the centre (x, y their mean, z the corners'),
 * the unit forward (x, y: from the top edge's middle to the bottom edge's,
 * the car's front), the length (between those middles) and the width (top
 * edge). */
typedef struct { float centre[3]; float fwd[2]; float len, width; } v3d_car_place_t;
void v3d_car_place(const float c[4][3], v3d_car_place_t *p);

/* The pitch (radians, nose up > 0) of a car of place p on the map's ground:
 * the ground's heights 0.4 of the length ahead of and behind the centre,
 * near the car's z (v3d_ground_z), over 0.8 of the length; 0 if either is
 * not found or they differ by more than 1.5 blocks (a wall, a bridge). */
float v3d_car_pitch(const v3d_dmap_t *m, const v3d_car_place_t *p);

/* The model-to-world matrix (column-major 4x4, m[col * 4 + row]): fit (the
 * model's 3x4 row-major g3c_fit), lifted by lift blocks (the wheels' bottom
 * to the ground), turned up by pitch about the model's x, onto the car's
 * axes (forward fwd, right (-fwd.y, fwd.x), up z), at pos. */
void v3d_car_matrix(const float fit[12], float lift, float pitch, const float fwd[2], const float pos[3], float out[16]);

/* The crossing of the two matrix layouts: the cache's and the people's 3 rows x 4, row-major (r[row * 4 + col], the
 * translation r[3], r[7], r[11]: gta2_peds3d.h, gta2_peds3d_car.h), and the cars' column-major 4x4 (o[col * 4 + row],
 * the bottom row 0 0 0 1). v3d_rows34_of_mat44 drops the bottom row (an affine 4x4, as every matrix here). */
void v3d_mat44_of_rows34(const float r[12], float o[16]);
void v3d_rows34_of_mat44(const float m[16], float r[12]);

/* A forward (x, y) as a heading: radians, 0 north, clockwise (east pi/2), as v3d_motion_note takes it. */
float v3d_car_yaw(const float fwd[2]);

/* Each car's motion, keyed by the car (the guest pointer): speed along its
 * forward (blocks/s, negative backwards) and yaw rate (rad/s, heading per
 * second: clockwise from above > 0), eased, and its wheels' spin and steer
 * (g3c_wheels), and its doors' shown openings (the drawing's, eased by
 * g3pc_door_ease). Measured when the game time moves on; a car not seen for
 * V3D_MOTION_AGE frames, or that jumped more than 2 blocks in a step (a slot
 * the game gave another car), starts again at rest, its doors unset. */
#define V3D_MOTION_N 256
#define V3D_MOTION_AGE 90
typedef struct {
    uint32_t car, seen;              /* seen: the frame it was last noted at */
    float pos[2], yaw;
    double t;                        /* the game time of pos (s) */
    float speed, yaw_rate, spin, steer;
    float door[4];                   /* by the model's G3C_DOOR_*: the shown opening 0..1; -1 unset (at every (re)start) */
} v3d_motion_t;
typedef struct { v3d_motion_t e[V3D_MOTION_N]; uint32_t frame; } v3d_motions_t;
void v3d_motion_frame(v3d_motions_t *mt);                  /* a frame begins */
/* The car's entry after noting it at pos, heading yaw (radians, 0 north,
 * clockwise), game time t; radius: its wheels' (blocks, <= 0 none).
 * NULL for car 0. */
v3d_motion_t *v3d_motion_note(v3d_motions_t *mt, uint32_t car, const float pos[2], float yaw, double t, float radius);
/* The car's entry as it was last noted (its t the game time of that note), or NULL: not noted, or car 0. The entry
 * may be stale: noted more than V3D_MOTION_AGE frames ago (its seen against the frame), it is still found until another
 * car takes its slot, and the next v3d_motion_note of the car starts it again at rest. */
v3d_motion_t *v3d_motion_find(v3d_motions_t *mt, uint32_t car);

/* Which of a model's n extras a car shows (GTA III draws one): (car >> 4) % n; -1 for none. */
int v3d_car_extra(uint32_t car, int n);

#endif
