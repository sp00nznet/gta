/* GTA III street props for GTA2's 3D view (mode B): the loader of the props
 * cache (format v1, written by tools/gta3_xbox_props.py from the user's own
 * GTA III Xbox disc; the byte layout is in tools/gta3_xbox/cache.py, the
 * g3props part), the table config/gta2-gta3-props.txt, the placement of the
 * props on the map's floating lids, and the pose of a loose object's model.
 * Pure C: no game data here, no drawing (the later tasks draw what this
 * places).
 *
 * The reader checks every count and size against the file and never reads
 * past it; any error frees all it allocated and returns -1 with a reason that
 * names the file or the table line. Placement allocates only in
 * g3o_place_init: g3o_place_map allocates nothing and can be run again on the
 * same pool whenever the map changes.
 *
 * Matrices are 3 rows x 4, row-major, column vectors (the translation is
 * m[3], m[7], m[11]), as in gta2_cars3d.h. A placed matrix takes a model
 * point (+X right, +Y forward, +Z up, GTA III units) to the world (blocks;
 * x east, y south, z up): it scales by V3D_PED_BLOCKS_PER_UNIT and turns
 * about the vertical, and model +Y is north (world -y), as the cars' matrix
 * has it, so its determinant is negative (the drawing task sets the winding).
 *
 * The map's furniture. A "floating lid" is a block above its column's
 * ground (the first block from the bottom with a lid and ground type 1..3)
 * whose four sides are tile 0, with a lid, slope 0 and ground type 0:
 * the tile is drawn on the lid, at the block level z, its surface at z + 1.
 * The table names the tiles that are a lamp head or a canopy; placement
 * replaces those lids by models.
 *
 * The table. "tile <style> <tile> <one|pair|patch> <model>[,<model>...]
 * <lamp|trunk> [at <u> <v>] [pole <u> <v>] [below <tile>[,<tile>...]]
 * [yaw <deg>] [heads <u> <v> [<u> <v>]]", "object <gta2model> <gta3model|-> <whole|damaged|falling|
 * lying|hide|signal|spin|decal> [yaw <deg>]", '#' starts a comment (hide,
 * signal, spin and decal take no yaw; '-', no model, is the model of decal
 * and hide only, and decal takes no other). at and pole are points of the tile
 * (u right, v down, 0..1 for at; -1..2 for pole: the real pole stands up to
 * half a block past the lamp tile's edge), before the face's flip and
 * rotation. A lamp tile needs both, a trunk neither. A list of models is
 * picked by a hash of the group's first cell (a patch: each tree's corner).
 * heads (a lamp only, each 0..1, at most once; two points on a `one` line
 * only) gives the points of the tile where a hung lamp's heads hang (below).
 *
 * Hung lamps (the owner's "3D pendurado", 2026-12-12, Task 11). A lamp group
 * the fit refuses, whatever the reason (road, solid, off the map, no ground,
 * height, reach, through a wall), and a lamp lid whose column has no ground
 * at all, keeps GTA2's pole and hangs the head of its model alone, no arm and
 * no pole (g3o_head_tris' triangles), at its place: the lights' mean on the
 * head point (heads', else at; a pair: the mean of its tiles'), the head's
 * top at the lid's surface (z + 1), turned as the standing fit turns it. Its
 * lids are hidden; its pole point's column keeps GTA2's pole (Ruling L). The
 * tile stays only when the model is missing or has no lights (nomodel), has
 * no head triangle (keep_nohead), its head alone would go through a drawn
 * face by more than G3O_THROUGH (keep_wall), or the pool is full (full).
 *
 * Lamps on solid blocks (the owner's "Embaixo da viga", 2026-12-12, Task 12). A
 * lamp rule's lid on a block that is not a floating lid (it has drawn sides, a
 * slope or a ground type: GTA2's beams, gantries and pole tops) hangs its heads
 * too, never standing, one per tile or a `heads` line's two, turned and put in
 * xy as a Task 11 head. The head's top goes at the block's underside: under
 * the block (z) when the level under it is air or a lidless block of ground
 * type 0 and the head crosses no drawn face there; under its lid (z + 1) for an
 * open lid (no side, ground type 0) and for GTA2's pole column's top block
 * (every drawn side a `below` tile); under an open slope's lowest height over
 * the head; and under its own top (z + 1) for a block with no room under it
 * that GTA2 draws see-through (ground type 0, every drawn side flat or the
 * reverse of a flat one). Its lid, flat and transparent outside the lamp, is
 * hidden: the block's plain top is no lid. Its light is the road's under the
 * head. Kept as a tile, counted: no room and not see-through, a lamp lid that
 * is not flat, no model or head, or a full pool.
 *
 * Trees (decision of the owner, 2026-12-11, replacing the fixed 2x2 grid).
 * A patch is the 4-connected tiles of one patch rule at one level. The
 * canopy picture is a quarter crown centred on the tile's bottom-right
 * corner (u 1, v 1); the face's flip and rotation take that point to one of
 * the block's four corners, the tile's crown corner. A crown is a block
 * corner that at least 2 of the patch's tiles have as their crown corner
 * (they are then among the 4 blocks round it): one GTA III tree, its trunk
 * on that corner, on the ground of the block south-east of it. A tile whose
 * crown corner no other tile shares is a stray. A patch is replaced whole
 * or not at all: one stray (patch_stray) or one tree refused by the foot
 * rule (patch_partial) and it keeps all its tiles. No height rule for trees.
 */
#ifndef GTA2_PROPS3D_H
#define GTA2_PROPS3D_H

#include <stddef.h>
#include <stdint.h>

#include "gta2_cars3d.h"            /* g3c_texture_t, g3c_sub_t: the same textures.bin and sub-mesh */
#include "gta2_view3d_map.h"

#define G3O_NAME 24                 /* a model's name, with its NUL */
#define G3O_MAX_LIGHTS 64
#define G3O_MAX_ATOMICS 2

/* ---- <name>.g3o ----------------------------------------------------------- */

typedef struct {
    float pos[3];                   /* model space */
    uint8_t rgba[4];
    float corona_size, range;
    uint32_t flash;
} g3o_light_t;                      /* 28 bytes, as in the file */

typedef struct {
    float pos[3], uv[2];
    uint8_t prelight[4];            /* rgba */
} g3o_vertex_t;                     /* 24 bytes, as in the file */

typedef struct {
    uint32_t role;                  /* 0 whole, 1 damaged */
    uint32_t nverts, nidx, nsub;
    g3o_vertex_t *verts;
    uint16_t *idx;                  /* triangle list */
    g3c_sub_t *subs;
    int prelit;                     /* 0: every vertex's prelight is black (g3o_atomic_prelit): the converter's fill for a
                                     * geometry with no prelight on the disc (the weapons, the mine) */
} g3o_atomic_t;

typedef struct {
    char name[G3O_NAME];
    float bbox_min[3], bbox_max[3]; /* the whole atomic's, model space */
    uint32_t nlights;
    g3o_light_t *lights;            /* IDE order */
    uint32_t natomics;              /* 1 or 2 */
    g3o_atomic_t atomics[G3O_MAX_ATOMICS];
    int whole, damaged;             /* the atomics' indices by role; damaged -1 when there is none */
    int shared;                     /* the arrays belong to an earlier model that named the same file */
} g3o_model_t;

typedef struct {
    char sha256[65];                /* the disc image's, from index.txt */
    uint32_t nmodels;               /* in index order */
    g3o_model_t *models;
    uint32_t ntextures;
    g3c_texture_t *textures;
    uint8_t *tex_blob;              /* textures.bin as read; textures[].data points in */
} g3o_cache_t;

/* 0 ok, -1 with the reason in why (why may be NULL or n 0). On -1 *c is empty
 * and nothing is left allocated. */
int g3o_open(g3o_cache_t *c, const char *dir, char *why, size_t n);
void g3o_close(g3o_cache_t *c);                     /* frees everything; safe twice */
const g3o_model_t *g3o_model(const g3o_cache_t *c, const char *name);  /* by index name; NULL if absent */

/* ---- the table ------------------------------------------------------------ */

#define G3O_MAX_MODELS 8            /* models in one rule's list */
#define G3O_MAX_BELOW 8             /* tiles in one rule's below list */

enum { G3O_ONE, G3O_PAIR, G3O_PATCH };
enum { G3O_LAMP, G3O_TRUNK };

typedef struct {
    char style[4];                  /* "wil", "ste", "bil" */
    int tile;                       /* 0..1022 */
    int group;                      /* G3O_ONE, G3O_PAIR, G3O_PATCH */
    int role;                       /* G3O_LAMP, G3O_TRUNK */
    int nmodels;
    char models[G3O_MAX_MODELS][G3O_NAME];
    float at[2], pole[2];           /* lamp only */
    int nbelow;
    uint16_t below[G3O_MAX_BELOW];  /* side tiles hidden in the pole's column, lamp only */
    float yaw;                      /* degrees, added to the fit */
    int nheads;                     /* lamp only: 0 a hung lamp hangs one head at `at`; 1 or 2 the points below */
    float heads[2][2];              /* the hung heads' points of the tile (u, v, 0..1), before the face's flip and rotation */
} g3o_tile_rule_t;

enum { G3O_OBJ_WHOLE, G3O_OBJ_DAMAGED, G3O_OBJ_FALLING, G3O_OBJ_LYING, G3O_OBJ_HIDE, G3O_OBJ_SIGNAL, G3O_OBJ_SPIN, G3O_OBJ_DECAL };

typedef struct {
    int gta2model;                  /* the object's GTA2 model id */
    char model[G3O_NAME];           /* "-" for decal and hide: no model */
    int pose;                       /* G3O_OBJ_* */
    float yaw;                      /* degrees about the model's vertical, from its +X toward its +Y; 0 when not given */
} g3o_obj_rule_t;

typedef struct {
    uint32_t ntiles, nobjs;
    g3o_tile_rule_t *tiles;
    g3o_obj_rule_t *objs;
} g3o_table_t;

/* 0 ok, -1 with "<path> line N: <what>" in why. On -1 *t is empty. */
int g3o_table_load(g3o_table_t *t, const char *path, char *why, size_t n);
void g3o_table_free(g3o_table_t *t);                /* safe twice */
const g3o_tile_rule_t *g3o_tile_rule(const g3o_table_t *t, const char *style, int tile);   /* NULL if none */
const g3o_obj_rule_t *g3o_obj_rule(const g3o_table_t *t, int gta2model);                   /* NULL if none */

/* ---- placement ------------------------------------------------------------ */

typedef struct {
    const g3o_model_t *model;
    int atomic;                     /* the whole atomic's index */
    float m[12];                    /* model to world, 3 x 4 row-major */
    uint16_t chunk, chunk2;         /* the 16x16 chunks (cy * 16 + cx) of the first and the second tile of the group; equal when alone */
    uint8_t hung;                   /* 1: a hung lamp's head (Task 11's or Task 12's), its head triangles alone drawn (g3o_head_tris) */
    uint8_t light;                  /* a hung head's light level (0..3): Task 11's, its lamp tile's (bits 10-11 of the hidden lid
                                     * word); Task 12's, the road's under it (the ground's lid word under its head point) */
} g3o_inst_t;

typedef struct {
    const g3o_tile_rule_t *rule;
    uint8_t x, y, z0, z1;           /* GTA2's pole column and its levels, from the ground's next to the lamp's */
} g3o_below_t;                      /* a placed lamp's `below` sides, hidden once every lamp is judged */

typedef struct {
    g3o_inst_t *inst;
    uint32_t cap, n;                /* the pool and its fill; n is what g3o_place_map returns */
    /* why groups were not placed (a group counted once, its first reason; a patch counted as patch_stray when a tile
     * belongs to no crown, else as patch_partial when it has any refused tree, each refused tree then counted by its
     * reason too; reach: the model's base would stand more
     * than a block from the tile's own pole point; wall: the model would go through a drawn face, a wall, a fence, a
     * girder's side or a deck, G3O_THROUGH; pole_kept: a placed lamp's GTA2 pole column whose sides stay, because
     * another lamp whose pole point falls in it was not placed, Ruling L). road .. wall count the fit's refusals: why a
     * lamp does not stand, whether it then hangs or keeps its tile. placed counts the standing props (lamps and trees);
     * hung the lamp groups hung, hung_heads their instances (2 for a `heads` pair), hung_nocol those of hung whose
     * column has no ground; keep_nohead the lamps kept as tiles because the model has no head triangle, keep_wall because
     * the head alone would go through a drawn face. n = placed + hung_heads, and every lamp group is exactly one of:
     * standing, hung, nomodel, keep_nohead, keep_wall or full. */
    uint32_t placed, road, solid, offmap, noground, height, nomodel, reach, wall, patch_partial, patch_stray, full, pole_kept;
    uint32_t hung, hung_heads, hung_nocol, keep_nohead, keep_wall;
    /* Task 12, the lamp tiles on solid blocks (a lamp rule's lid that floating_word refuses), none of them in the counts
     * above: nf such tiles; nf_under hung under their block, nf_top under their top (an open lid, an open slope, a pole
     * column's top block, or a see-through block with no room under it), nf_heads their instances; kept as tiles:
     * nf_noroom (no room under the block and not see-through, or the head would go through a drawn face there),
     * nf_opaque (the lamp lid has no flat bit), nf_nomodel (no model, no lights or no head triangle), nf_full (the pool).
     * nf = nf_under + nf_top + nf_noroom + nf_opaque + nf_nomodel + nf_full; n = placed + hung_heads + nf_heads.
     * nf_deep: the hung heads, Task 11's and Task 12's, whose light finds no ground within v3d_ground_z's reach (two
     * levels) under it, where the night's light pool (v3d_shadow_mesh) is not laid: a corona and no pool. */
    uint32_t nf, nf_under, nf_top, nf_heads, nf_noroom, nf_opaque, nf_nomodel, nf_full, nf_deep;
    uint8_t *skip;                  /* [256*256*8]: bit V3D_* kind of the block (x, y, z) is hidden */
    uint8_t *state;                 /* scratch of g3o_place_map */
    uint32_t *queue;                /* scratch of g3o_place_map */
    uint8_t *pole_left;             /* scratch: [256*256] a lamp that was not placed has its pole point in that column */
    g3o_below_t *below;             /* scratch: [cap] the placed lamps' pole sides */
    uint32_t nbelow;
} g3o_place_t;

/* The pool and its scratch, all allocated here: 0 ok, -1 out of memory (nothing kept). */
int g3o_place_init(g3o_place_t *p, uint32_t max_instances);
void g3o_place_free(g3o_place_t *p);                /* safe twice */
/* Places the table's props on the map's floating lids, from scratch: the
 * instances, the skips and the counts are rebuilt, so it is run again after
 * the map changes. Returns the instance count (also p->n). style is the
 * map's style name ("wil", "ste", "bil"); NULL, or any argument NULL, places
 * nothing. A full pool counts p->full and places nothing more. A placed
 * crown hides its canopy lids and, on each, GTA2's spire (the 3-sided
 * diagonal slope, codes 49-52 with lid tile 1023, that rises to the crown's
 * centre); a lamp whose model would go through a drawn face is refused
 * (wall, G3O_THROUGH). A lamp that does not stand, and a lamp lid whose
 * column has no ground, hangs its head (hung, above) unless its model has no
 * head, its head would go through a drawn face or the pool is full. Then a
 * lamp rule's lid on a block that is not a floating lid hangs its heads
 * (Task 12, nf above, the header's "Lamps on solid blocks"). */
int g3o_place_map(g3o_place_t *p, const v3d_dmap_t *m, const g3o_table_t *t, const char *style, const g3o_cache_t *c);
/* The callback of v3d_chunk_faces_skip: p is the g3o_place_t. */
int g3o_skip(void *p, int x, int y, int z, int kind);

/* ---- a loose object's model ------------------------------------------------ */

typedef struct {
    const g3o_model_t *model;       /* NULL when hide */
    int atomic;                     /* the atomic to draw */
    float tilt;                     /* radians about the axis perpendicular to the sprite's heading (horizontal),
                                     * the model's top falling toward the heading; 0 upright */
    float yaw;                      /* radians about the model's vertical (the rule's yaw), before the tilt */
    int hide;                       /* draw nothing, and skip the card too */
    int signal;                     /* a traffic light: placed by g3o_signal_fit, not by g3o_object_matrix */
    int spin;                       /* a pickup: turned and lifted by g3o_spin (the screen clock) */
    int decal;                      /* no model: the GTA2 card is laid flat on the ground (the caller draws it) */
    float scale;                    /* the model's size over GTA III's own (g3o_spin_scale for a pickup); 1 from
                                     * g3o_object_pose, and 0 is taken as 1 */
    int unlit;                      /* its atomic has no prelight (g3o_atomic_t.prelit 0): g3o_object_lit lights it as
                                     * GTA2 lit the card it replaces */
} g3o_pose_t;

/* 1 with *out set; 0 when the table has no rule for gta2model, or its model
 * is not in the cache (hide and decal need no model): the card stays. whole,
 * signal and spin give the whole atomic, tilt 0. damaged, lying and falling
 * give the damaged atomic (the whole one when the model has none); lying is
 * tilted 90 degrees, falling 90 degrees * fall (clamped to 0..1). */
int g3o_object_pose(const g3o_table_t *t, const g3o_cache_t *c, int gta2model, float fall, g3o_pose_t *out);

/* A loose object's model to the world (3 x 4, as the placement's): the model
 * turned by the pose's yaw, then tipped by its tilt about its front bottom
 * edge (the edge at the turned model's largest +Y and its box's bottom, so
 * that it stays on the ground and falls forward), then stood with its box's
 * bottom on pos (blocks: the sprite's place, its floor) and its +Y along the
 * sprite's heading (radians, the view's: 0 north, then clockwise: forward is
 * (sin h, -cos h) in the world's x east, y south). */
void g3o_object_matrix(const g3o_pose_t *p, const float pos[3], float heading, float m[12]);

/* A pickup's turn and bob (the spin pose), drawing only: at t seconds of the
 * screen clock, yaw (radians, 0..2 pi) a whole turn every G3O_SPIN_PERIOD
 * seconds (chosen: GTA III's pickups turn about once in two) and lift (blocks, 0 to
 * G3O_SPIN_BOB, from the floor up and back once a period) to add to the
 * object's place. The pose's yaw is set to it and g3o_object_matrix stands
 * the model at its place lifted so, heading 0. */
#define G3O_SPIN_PERIOD 2.048

/* A pickup's size (the owner's "bigger", Task 10 fix round 1): the uniform scale that makes the model's footprint,
 * its box's longer horizontal side at GTA III's own size, as long as the longer side of the GTA2 image it replaces
 * as the game draws it (w, h: the card's showing part, in blocks). GTA III's pickups are 0.1-0.3 block long at their
 * own size, GTA2's images several times that. 1 when md is NULL, its box has no horizontal size, or w or h is not
 * positive. */
float g3o_spin_scale(const g3o_model_t *md, float w, float h);

/* A pickup's steady size (the final review's I1): GTA2's pickups are 8-frame spins in the image's plane (the weapon
 * upright, diagonal, across, diagonal again), so the longer side of the card swings 20-30% from frame to frame (a
 * pistol about 55 px against 45, a rocket launcher 130 against 95), and a model scaled to each frame's card would
 * grow and shrink several times a turn. g3o_spin_side gives instead the largest longer side seen for the kind since
 * the sizes were cleared (a new level), this frame's included: steady once a pickup of that kind has turned once.
 * Pass it as both w and h of g3o_spin_scale. A kind outside 0..G3O_KINDS-1 is kept nowhere (this frame's longer side);
 * w or h not positive leaves the kind's size as it is (0 when none: g3o_spin_scale's 1). */
#define G3O_KINDS 512
typedef struct {
    float side[G3O_KINDS];          /* blocks; 0 none seen */
} g3o_spin_sizes_t;
void g3o_spin_sizes_clear(g3o_spin_sizes_t *s);
float g3o_spin_side(g3o_spin_sizes_t *s, int kind, float w, float h);

/* A loose object's foot (Task 10 fix round 1, found in the cone captures): GTA2's z, raised to the ground under
 * (x, y) where that is higher (v3d_ground_z near z: a ramp's surface up to half a block over it). GTA2 keeps an
 * object's z flat across a ramp: ste's knocked cone slides onto the bridge's ramp at (50.3, 146.7) still at 2.000
 * with the ramp's surface at 2.35, and drawn there it lies buried. Only a slope's surface (codes 1-44) raises it, never
 * a flat lid: over water the level-0 lid is ground too, and an object sinking there (a car's mine) stays sunk. Never
 * lowered; GTA2's z with no map, no ground or no slope. */
float g3o_object_floor(const v3d_dmap_t *map, const float pos[3]);

/* A loose object's light, as the props shader takes it (rgb = texel x (prelight + ambient) x the lid's shade, the
 * cars' rule without the sun). Two have a fixed light of their own in place of the prelight and the lid's shade
 * (self, times rgb):
 *  - a pickup: G3O_PICKUP_LIGHT, white (the owner's "lit": GTA III lights its pickups itself, and the weapons carry no
 *    prelight on the disc, so the cars' rule leaves them at 0.55 of the lid's light, near black);
 *  - any other object whose atomic has no prelight (p->unlit: the car mine, kind 10): the light GTA2 gives the card
 *    it replaces (card: the sprite's shade before its fade, rgb 0..1), so that it is as bright as GTA2 draws it, at
 *    night too. The final review's I2: the cars' rule would light the converter's black fill, not a light the disc
 *    has. With no card (NULL, or a channel not finite) such an object keeps the rule.
 * Every other object keeps the rule. g3o_lit_value is what the shader computes for channel k (0..2). */
#define G3O_PICKUP_LIGHT 1.0f
typedef struct {
    float ambient;                  /* added to the prelight (0 with a fixed light) */
    float self;                     /* > 0: the fixed light, in place of the prelight and the lid's shade */
    float rgb[3];                   /* the fixed light's colour (the material's colour times it); 1 1 1 otherwise */
} g3o_lit_t;
g3o_lit_t g3o_object_lit(const g3o_pose_t *p, float ambient, const float card[3]);
float g3o_lit_value(g3o_lit_t l, int k, float prelight, float shade);
/* 0 when every vertex's prelight rgb is 0 (or a has no vertex), else 1. */
int g3o_atomic_prelit(const g3o_atomic_t *a);
#define G3O_SPIN_BOB 0.05f
void g3o_spin(double t, float *yaw, float *lift);

/* A placed object's ground shadow (the rectangle gta2_view3d_shadow_box
 * takes): the model's box corners through m, measured along the model's +Y
 * as it lies on the ground (its +X when +Y stands nearly upright) and across,
 times spread. c the middle (blocks, x y), heading the view's (0 north,
 * clockwise) of that length axis, half[0] along it, half[1] across. z, the
 * height the ground is looked for near (v3d_ground_z: up to half a block
 * over it), is the object's floor (the box's lowest point less drop: a
 * spin's bob, which lifts the model off its floor and must not lift the
 * search) raised by how far the rectangle reaches
 * from its middle, at most G3O_SHADOW_RISE: GTA2's steepest slopes (codes
 * 41-44) rise a block in a block, so an object at a ramp's foot whose shadow
 * reaches up the ramp finds the ramp there, not the ground under it; never
 * half a block or more, so that a wall beside the object (its top a block
 * over the object's floor) is not taken for its ground. */
#define G3O_SHADOW_RISE 0.49f

/* How far (blocks) a lamp's model may go past a drawn face it crosses before it is refused as "wall" (g3o_place_map):
 * more is a pole through a wall, a fence, a girder's lattice or a deck (Task 10: bil's three doublestreetlght1 inside
 * the railway girder at x 75.66, their arms out through its side by 0.124; wil's and ste's lamps under a
 * gantry's deck, the pole up through it by 0.95). Less is a pole's back against the wall it is mounted on, as the
 * three maps measure it: lamppost1 0.010 to 0.018, doublestreetlght1 0.040. */
#define G3O_THROUGH 0.0625f
void g3o_object_footprint(const g3o_model_t *md, const float m[12], float spread, float drop, float c[2], float *z,
                          float *heading, float half[2]);

/* The reasons a fit is refused (as the placement counts them): 0 ok. */
enum { G3O_FIT_OK, G3O_FIT_ROAD, G3O_FIT_SOLID, G3O_FIT_OFFMAP, G3O_FIT_NOGROUND, G3O_FIT_HEIGHT, G3O_FIT_NOMODEL, G3O_FIT_REACH,
       G3O_FIT_WALL, G3O_FIT_NREASONS };
const char *g3o_fit_reason(int rc);                 /* "ok", "road", "solid", "off the map", "no ground", "height", "no model", "reach",
                                                     * "wall" */

/* A traffic light's model (a pole with an arm, its signal heads at the arm's
 * end facing both ways along the model's Y: trafficlight1) for GTA2's
 * hanging signal at pos (blocks, the housing sprite's place) facing heading
 * (as g3o_object_matrix's). The arm runs across the signal's facing, either
 * way; its heads hang at pos + e along the arm and its pole stands an arm's
 * length back. The smallest |e| (0.02 block steps, up to a block) whose pole
 * stands on pavement or field (and 0.1 block either way along the arm: off
 * the kerb), under no solid block up to the signal's level and on the map,
 * wins; on a tie the heads on the driver's right of pos (the lanes the signal
 * faces), then the arm reaching toward the driver's right. So the heads hang
 * as near GTA2's housing as a pole can stand, never stretched. Refused (the
 * reason returned, the card stays): G3O_FIT_REACH when no such pole is within
 * a block, G3O_FIT_HEIGHT when the heads' height is more than a block from
 * pos's, G3O_FIT_NOMODEL for no model, lights or pole. On G3O_FIT_OK, m is
 * the model's matrix and head the middle of its lights that face the
 * signal's way (world, blocks). The pole is where the atomic's lowest
 * vertices are (within 0.25 unit of its bottom); the heads are the mean of
 * the model's lights. */
int g3o_signal_fit(const v3d_dmap_t *map, const g3o_model_t *md, int atomic, const float pos[3], float heading, float m[12],
                   float head[3]);

/* A traffic light the fit refuses for reach (no pole can stand within a block: bil's six-lane road under the railway)
 * hung instead (the owner's "3D pendurado", Task 10 fix round 1): the model turned as g3o_signal_fit turns it for a
 * tie (its arm toward the driver's right), with the middle of its lights exactly at pos, GTA2's housing; head the
 * middle of the lights that face heading. Only its heads are drawn (g3o_head_tris): no pole, no arm. 0 (G3O_FIT_OK),
 * or G3O_FIT_NOMODEL for no model, no lights or no pole (the arm's direction is the pole's to the lights). */
int g3o_signal_hang(const g3o_model_t *md, int atomic, const float pos[3], float heading, float m[12], float head[3]);

/* A traffic light's or a lamp's heads alone: the atomic's triangles whose three vertices lie within the box of the
 * model's lights grown by G3O_HEAD_GROW (model units) each way (trafficlight1's heads reach 0.24-0.29 about their lamps
 * and their hoods 0.6 over the top one; its arm and pole run out of that box; a lamp's arm root and pole likewise).
 * idx gets them, sub by sub in the atomic's order (the atomic's own indices), sub_first[s] and sub_count[s] (the
 * atomic's nsub of each) where each sub's are in idx. Returns how many indices; 0 when md has no lights, the atomic is
 * out of range, or cap is too small. */
#define G3O_HEAD_GROW 0.6f
uint32_t g3o_head_tris(const g3o_model_t *md, int atomic, uint32_t *idx, uint32_t cap, uint32_t *sub_first, uint32_t *sub_count);
/* The head g3o_head_tris takes, measured: its index count (as g3o_head_tris counts it) and the box of those triangles'
 * vertices in model space. 0 for no model, no lights, an atomic out of range or no head triangle, lo and hi untouched.
 * g3o_head_tris, g3o_head_box and the placement's head check through a drawn face share one triangle test. */
uint32_t g3o_head_box(const g3o_model_t *md, int atomic, float lo[3], float hi[3]);
/* A hung lamp's matrix (Task 11): the model turned by theta (radians, as the placement's make_matrix turns it: model +Y
 * north, theta in the world's (x, y) numbers) at GTA III's size, the mean of its lights in xy on at (blocks) and the top
 * of its head triangles (g3o_head_box) at top. G3O_FIT_OK, or G3O_FIT_NOMODEL for a NULL model, no lights, an atomic out
 * of range or no head triangle. */
int g3o_lamp_hang(const g3o_model_t *md, int atomic, float theta, const float at[2], float top, float m[12]);

/* The lamp GTA2's lamp bar lights (kind 0xFF, its frame set by the junction
 * code sub_004C3C70): 549 red the top lamp, 551 amber the middle, 550 green
 * the bottom, as on GTA III's heads; -1 for any other frame (the bar keeps
 * its card). */
enum { G3O_LAMP_TOP, G3O_LAMP_MIDDLE, G3O_LAMP_BOTTOM };
int g3o_signal_lamp_of_frame(int frame);

/* The lens of a traffic light's lamp (G3O_LAMP_*): on the model md placed at
 * m (g3o_signal_fit's), the head whose lights face heading (as the fit picks
 * them), its light at that height (top the highest of its three). 1 with out
 * the 3 x 4 taking a unit disc in model x-z (x across, z up; +y the normal,
 * toward the facing) to the world: centred on that 2dfx light (the lens'
 * dome) and 0.01 block in front of it, its radius 0.45 of the head's lamp
 * spacing (the lenses sit side by side in the head). 0 (the card stays) when
 * md is NULL, lamp is out of range, or that head has not exactly three lights
 * one above another. */
int g3o_signal_lamp(const g3o_model_t *md, const float m[12], float heading, int lamp, float out[12]);

#endif
