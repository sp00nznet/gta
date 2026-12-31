/*
 * gta2_view3d_marks.h - GTA2 in 3D: the GTA III markers and radar, pure C.
 * No Metal and no guest memory: gta2_view3d.m reads the game and hands the
 * numbers to these functions; the unit test hands them its own.
 *
 * The class of each arrow target type, read from the game; the draw plan of one arrow; GTA III's arrow's geometry.
 * sub_004C7CF0 refreshes a target's place each tick: it checks the type
 * ([t+0x10]) is at most 6 and jumps through a table of 7 code addresses at
 * 0x4C7E24 (src/recomp/gen_gta2/recomp_0021.c, 0x004C7D03:
 * MEM32(eax * 4 + 0x4C7E24)). The lift knows five destinations; which one a
 * destination is says what the target is:
 *   0x4C7D0A  [t+0xC] through sub_00461DB0, then the ped's +0x2C4: a person;
 *   0x4C7D60  [t+0] through sub_00433B40, its own place: a ped or a sprite
 *             (never a place: it moves);
 *   0x4C7DA2  [t+4] through sub_004215B0, then the car's sprite +0x50: a car;
 *   0x4C7DC1  [t+8] through sub_004828B0, then the object's sprite: an object;
 *   0x4C7DF9  nothing (the switch's end): the coordinates kept, a place.
 * Any other address is unknown. No type number is written in the code: the
 * table is read once a level and classed here.
 */
#ifndef GTA2_VIEW3D_MARKS_H
#define GTA2_VIEW3D_MARKS_H

#include <stdint.h>

#include "gta2_cars3d.h"                             /* g3c_model_t: the arrow model, as gta2_marks3d.h loads it */
#include "gta2_view3d_spr.h"                         /* v3d_svert_t, V3D_SPR_FLAT */

enum { V3D_TGT_UNKNOWN, V3D_TGT_PERSON, V3D_TGT_SPRITE, V3D_TGT_CAR, V3D_TGT_OBJECT, V3D_TGT_PLACE };
#define V3D_TGT_KINDS 7                              /* the table's entries: types 0..6 */
#define V3D_TGT_TABLE_VA 0x004C7E24u                 /* sub_004C7CF0's jump table */

/* The class of one destination of the table. */
int v3d_tgt_class_of(uint32_t dest);
/* The class of each type from the table's 7 destinations; ok 0 (the table
 * could not be read): every type unknown. */
void v3d_tgt_classes(const uint32_t dest[V3D_TGT_KINDS], int ok, int out[V3D_TGT_KINDS]);
/* The class of a target of this type: 0 (empty) and anything over 6 unknown. */
int v3d_tgt_class(const int cls[V3D_TGT_KINDS], uint32_t kind);
/* "person", "ped or sprite", "car", "object", "place" or "unknown". */
const char *v3d_tgt_class_name(int cls);

/* ---- what the two options want of the cache ----
 * "3D markers" (marks3d: 1 GTA III models, 0 simple) and "Radar" (radar: 1 GTA III, 0 off) are separate options (spec
 * objective 5, decision 12), and both take from the one cache: the arrow and the cylinder for the first, radardisc,
 * radar_centre and radar_north for the second. The cache is open while either wants it (V3D_MARKS_CACHE); its models
 * are drawn only with "3D markers" at GTA III models (V3D_MARKS_MODELS), never because the radar opened it; its radar
 * textures are used only with "Radar" at GTA III (V3D_MARKS_RADAR). Both off: closed, everything freed. */
enum { V3D_MARKS_CACHE = 1, V3D_MARKS_MODELS = 2, V3D_MARKS_RADAR = 4 };
unsigned v3d_marks_use(int marks3d, int radar);

/* ---- the draw plan of one arrow ----
 * In view: GTA III's arrow model if it is at hand, else the simple arrow; and the cylinder under a place. Out of
 * view: a dot on the radar if it is drawn, else the edge triangle; never both. */
enum { V3D_MARK_MODEL = 1, V3D_MARK_SIMPLE = 2, V3D_MARK_CYLINDER = 4, V3D_MARK_DOT = 8, V3D_MARK_EDGE = 16 };
unsigned v3d_mark_plan(int in_view, int cls, int model_ok, int cyl_ok, int radar_ok);

/* ---- GTA III's arrow over a target ----
 * The values pinned by the spec (docs/superpowers/specs/2026-12-11-gta2-3d-hud-gta3-design.md, the plan's "Values
 * pinned by the spec"): 0.9 block long, the home-made arrow's head plus shaft (gta2_view3d_arrow.c: HEAD_H 0.45 +
 * SHAFT_H 0.45), one turn every 2 s. The model's facts from the user's disc (Task 2's findings,
 * .superpowers/sdd/hud-research/task-2-findings.md, "arrow"): its long axis is Z, its tip at the MINUS end
 * (z = -0.5571 of +-0.5571: a downward arrow when upright), and its head's 30 triangles lie within
 * (-0.1114 - -0.5571) / 1.1142 = 0.400 of the length from the tip, the shaft's 22 beyond 0.564 (none straddles). */
#define V3D_MARK_LEN 0.9f                /* blocks, at scale 1 */
#define V3D_MARK_SPIN_S 2.0f             /* seconds a turn */
#define V3D_MARK_ARROW_TIP (-1)          /* the tip's Z sign in arrow.DFF: -1, at -Z */
#define V3D_MARK_HEAD_FRAC 0.4f          /* the head: the triangles within 0.4 of the length from the tip */
#define V3D_MARK_RING 4                  /* the vertex buffers in turn: the presenter's wait in hle_metal_frame(take) leaves at
                                          * most one 3D frame outstanding; the rest is slack */

/* The arrow's turn at time t (s): 2 pi x frac(t / V3D_MARK_SPIN_S). */
float v3d_mark_spin(double t_s);

/* GTA III's arrow over a target: 3 vertices a triangle of part 0 (its matrix applied), V3D_SPR_FLAT. The model is
 * scaled uniformly to a Z length of V3D_MARK_LEN x scale, turned half a turn about x when tip_sign is +1 (its tip at
 * +Z), so that it points down, turned by spin about the vertical through the tip (+x toward +y), and moved so that
 * its tip (the middle of its x, y extent, at the tip's end of Z) is at tip. Each triangle is shaded
 * 0.6 + 0.3 x max(0, n . v), n its turned normal (its vertices' normals summed), v the unit vector from the tip to
 * eye; it takes head when its centroid lies within head_frac of the length from the tip (head_frac 0: all head),
 * else body (compared with 1e-3 of the length of slack: the real head's back face lies exactly on the 0.4 boundary,
 * where float rounding could tip it either way; the shaft's nearest centroid is at 0.564). Returns the vertices written, 0 for a model with no length, or -1 when cap is short (nothing written). */
int v3d_mark_arrow(v3d_svert_t *o, int cap, const g3c_model_t *m, int tip_sign, float head_frac, const float tip[3],
                   float scale, float spin, const float eye[3], const float body[4], const float head[4]);

/* ---- GTA III's cylinder under a place ----
 * The model zonecylb (radius ~0.5 units, textured with zonewhite64), drawn under a place the arrow points at. */
#define V3D_MARK_CYL_RADIUS 0.5f         /* blocks: the model's xy half-extent is scaled to this ... */
#define V3D_MARK_CYL_SCALE 1.0f          /* ... times this uniform factor (Task 8 may lower it by capture; a storey's height at least) */

/* Part 0's triangles (its matrix applied) with the model's uvs, rect {0, 0, 1, 1}, info 0 (textured), scaled
 * uniformly by V3D_MARK_CYL_RADIUS x V3D_MARK_CYL_SCALE / the larger xy half-extent of the model's bbox, the bbox's xy
 * centre put on foot's xy and bbox_min.z on foot's z. The colour is rgba, its alpha x the alpha of the sub-mesh the
 * triangle belongs to / 255. Returns the vertices written, 0 for a model with no extent, or -1 when cap is short
 * (nothing written). */
int v3d_mark_cylinder(v3d_svert_t *o, int cap, const g3c_model_t *m, const float foot[3], const float rgba[4]);

#ifdef __OBJC__
#import <Metal/Metal.h>
#include "gta2_marks3d.h"
/* gta2_view3d_marks.m: the cache opened and closed by the option "3D markers", its GPU textures and the ring. */
const g3k_cache_t *gta2_view3d_marks_cache(void);   /* NULL with the option simple or no cache open; the drawing thread */
id<MTLTexture> gta2_view3d_marks_texture(int which); /* G3K_TEX_*: made at its first use; nil when the cache lacks it */
/* This frame's vertex buffer, at least bytes: made once at the largest size asked; nil when it cannot be (said once). */
id<MTLBuffer> gta2_view3d_marks_ring(size_t bytes);
void gta2_view3d_marks_frame(void);                  /* the ring's next buffer: once a 3D pass */
void gta2_view3d_marks_start(void);                  /* gta2_main.c, before the game runs: the cache read if 3D is on and the option gta3 */
void gta2_view3d_marks_exit(void);                   /* gta2_main.c's exit (any thread): freed on the drawing thread, else left to _exit */
#endif

#endif
