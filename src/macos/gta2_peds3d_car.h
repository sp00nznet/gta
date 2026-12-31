/* GTA III people in cars for GTA2's 3D view (peds2 Part A): the rules that turn what GTA2 says of a car and of the people
 * in it into doors, seats and the clips of a ped getting in and out. Pure C: no game data, no drawing, no allocation.
 *
 * Space and layout. Everything here is in the car model's space (+Y forward, +Z up, +X the car's right, as
 * gta2_cars3d.h). Matrices are 3 rows x 4, row-major, column vectors (the translation is m[3], m[7], m[11]), the
 * layout of the cache. g3pc_door_matrix gives that layout too; the draw in gta2_view3d_cars.m converts it to its
 * column-major 4x4 where it needs one. */
#ifndef GTA2_PEDS3D_CAR_H
#define GTA2_PEDS3D_CAR_H

#include <stdint.h>

#include "gta2_cars3d.h"
#include "gta2_peds3d.h"

enum { G3PC_SEAT_DRIVER, G3PC_SEAT_FRONT, G3PC_SEAT_BACK_L, G3PC_SEAT_BACK_R, G3PC_SEATS };
enum { G3PC_OPEN, G3PC_GETIN, G3PC_PULLOUT, G3PC_GETOUT, G3PC_CLOSE, G3PC_JACKED, G3PC_SIT, G3PC_SITP, G3PC_SHUFFLE,
       G3PC_CLIPS };

/* How fast a door's shown opening follows the game's frame (fraction of the full swing a second): the trace's opening
 * is 3 ticks a frame, 4 frames. */
#define G3PC_DOOR_RATE 2.5f

/* The name of a clip in the peds cache: right 0 the left side (LHS), 1 the right (RHS). SIT, SITP and JACKED's
 * names are side-less or carry the side in a different spelling (car_jackedLHS); SHUFFLE has only the right. NULL for
 * a clip outside 0..G3PC_CLIPS-1. */
const char *g3pc_clip_name(int clip, int right);

/* Door d of a CARI door list (n doors, positions rx, ry: +rx the car's left, +ry its nose) as a G3C_DOOR_*, or -1.
 * The door is the rear one when another door on the same side has a larger ry, else the front one. -1 for rx 0, for
 * |rx| >= 48 (a bus's marker door) and for d outside 0..n-1. Marker doors do not count as the other door. */
int g3pc_door_map(int n, const int8_t rx[], const int8_t ry[], int d);

/* The seat of a G3C_DOOR_*: LF DRIVER, RF FRONT, LR BACK_L, RR BACK_R; -1 for anything else. */
int g3pc_seat_of_door(int g3door);

/* The seat's point in model space: FRONT is frontseat, DRIVER frontseat with x negated (ped_frontseat is the right
 * seat); BACK_R is backseat, BACK_L backseat with x negated. 0, or -1 when the model lacks the point (or the seat). */
int g3pc_seat_pos(const g3c_model_t *m, int seat, float out[3]);

/* A table entry with flip turns the car's model half a turn about z (gta2_view3d_cars.m), so the car's front left is the
 * model's rear right: the car's door g3door is the model's 3 - g3door, and its seat the model's 3 - seat (DRIVER <->
 * BACK_R, FRONT <-> BACK_L; the seat behind a door turns with it). flip 0 gives the index as is; -1 for an index
 * outside 0..3, either way. */
int g3pc_flip_door(int g3door, int flip);
int g3pc_flip_seat(int seat, int flip);

/* 0 (LHS) for DRIVER and BACK_L, 1 (RHS) for FRONT and BACK_R; -1 for anything else. */
int g3pc_side_of_seat(int seat);

/* The part matrix of a door swung about its hinge: T(h) * Rz(sign * frac * max_deg) * T(-h), 3x4 row-major in model
 * space. sign is -1 for LF and LR, +1 for RF and RR (the rear edge swings outward). frac is clamped to 0..1, NaN is 0.
 * Another g3door gives the identity. */
void g3pc_door_matrix(const float hinge[3], int g3door, float frac, float max_deg, float out[12]);

/* The shown opening (0..1) one step on: toward clamp(frame, 0, 4) / 4 by at most G3PC_DOOR_RATE * dt (dt clamped to
 * 0..0.1), then within target +- 0.25, so it never lags the game by more than one door frame. shown < 0 (unset: a new
 * or reused car) or NaN snaps to the target. */
float g3pc_door_ease(float shown, int frame, float dt);

/* The door timelines of the trace: state st, animation frame f, ticks tk in the frame of per ticks. Gives the clip
 * (G3PC_OPEN, GETIN, PULLOUT, GETOUT, CLOSE) and its phase 0..1 and returns 0; -1 when the frame is not a door frame
 * (the caller holds the last pose). pulled: the ped was pulled out of a car by this one (st 6 only). */
int g3pc_door_phase(int st, int f, int tk, int per, int pulled, int *clip, float *phase);

/* The ped's model origin in car model space: seat - root_end, root_end being the g3p_root_at(m, clip, duration,
 * G3P_HOLD) of the get-in clip. */
void g3pc_anchor(const float seat[3], const float root_end[3], float out[3]);

/* A car key's stable scale target. *cached > 0 is returned as is; else a finite positive now is stored and returned,
 * and anything else gives 0 and stores nothing. */
float g3pc_key_scale(float *cached, float now);

/* The key a seated ped is drawn under: ped when it is the car's own (ped_car == car), else car (the traffic driver that
 * belongs to the car and not to a ped of its own). */
uint32_t g3pc_seated_key(uint32_t ped, uint32_t ped_car, uint32_t car);

/* The passengers' seats. The passengers go in ascending ped order (ties by index); each takes the seat pref[i] (one of
 * FRONT, BACK_L, BACK_R; other values: none) when it is free and the model has it, else the first free of FRONT,
 * BACK_R, BACK_L. The back seats count only with has_back. seat_out[i] is the seat, -1 for not drawn. Returns how
 * many have a seat (at most 3). n may be anything; n <= 0 gives 0. */
int g3pc_passenger_seats(const uint32_t ped[], const int pref[], int n, int has_back, int seat_out[]);

#endif
