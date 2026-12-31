/* GTA III car models for GTA2's 3D view: the loader of the cars cache (formats
 * v1, v2 and v3, written by tools/gta3_xbox_cars.py from the user's own GTA III Xbox
 * disc; the byte layout is in tools/gta3_xbox/cache.py), the table that maps a
 * GTA2 car to a GTA III model, and the per-car maths (fit, colour, wheels).
 * Pure C: no game data here, no drawing. The reader checks every count and
 * size against the file and never reads past it; any error frees all it
 * allocated and returns -1 with a reason that names the file. */
#ifndef GTA2_CARS3D_H
#define GTA2_CARS3D_H

#include <stddef.h>
#include <stdint.h>

#include "gta2_g3tex.h"             /* g3c_texture_t: textures.bin's one reader */

#define G3C_NO_TEXTURE 0xFFFFFFFFu
#define G3C_MAX_COLPAIRS 8
#define G3C_MAX_WHEEL_POINTS 16     /* wheel_* points kept per model */
#define G3C_FX_ROLES 4              /* smoke, fire, explosion, flame */
#define G3C_MAX_FX_TEX 8            /* textures kept per role */

/* The doors a car's people points name (v3: door_lf_dummy ... door_rr_dummy). */
enum { G3C_DOOR_LF, G3C_DOOR_RF, G3C_DOOR_LR, G3C_DOOR_RR, G3C_DOORS };
/* What the index lists a model as: a car, a wheel or (v3) a weapon. */
enum { G3C_ROLE_CAR, G3C_ROLE_WHEEL, G3C_ROLE_WEAPON };

typedef struct {
    float pos[3], nrm[3], uv[2];
    uint8_t prelight[4];            /* rgba */
} g3c_vertex_t;                     /* 36 bytes, as in the file */

typedef struct {
    uint32_t first, count;          /* in indices (whole triangles) */
    uint32_t tex;                   /* index into the cache's textures, G3C_NO_TEXTURE none */
    uint8_t paint;                  /* 0 fixed, 1 primary (60,255,0), 2 secondary (255,0,175) */
    uint8_t envmap;                 /* 0/1 */
    uint8_t rgba[4];                /* material colour */
} g3c_sub_t;

typedef struct {
    char name[24];                  /* "chassis_hi", "extra1", ...: all kept; the caller chooses */
    float m[12];                    /* part-to-model, 3 rows x 4, row-major */
    uint8_t dam;                    /* v2: 1 for a dented ("_dam") part; v1: 0 */
    int32_t pair;                   /* v2: the _ok/_dam part it goes with, -1 none; v1: -1 */
    uint32_t nverts, nidx, nsub;
    g3c_vertex_t *verts;
    uint16_t *idx;                  /* triangle list */
    g3c_sub_t *subs;
} g3c_part_t;

typedef struct {
    char name[24];                  /* a wheel point's name, "wheel_lf_dummy" ... */
    float pos[3];                   /* model space */
} g3c_point_t;

typedef struct {
    char name[64];                  /* the index's name ("banshee") */
    float bbox_min[3], bbox_max[3]; /* +Y forward, +Z up, GTA III's units */
    uint32_t ncolpairs;
    uint8_t colpairs[G3C_MAX_COLPAIRS][2][3];   /* [pair][0 primary, 1 secondary][rgb] */
    char wheel_name[24];            /* wheel model's name, "" for none */
    float wheel_scale;
    uint32_t nwheels;               /* the points whose names start "wheel_", in file order */
    g3c_point_t wheels[G3C_MAX_WHEEL_POINTS];
    int has_headlights, has_taillights;
    float headlights[3], taillights[3]; /* as given: one side; GTA III mirrors them across x */
    int has_engine, has_exhaust;    /* v2: the "engine" and "exhaust" points */
    float engine[3], exhaust[3];
    int has_muzzle;                 /* a weapon's "muzzle" fx point (where the 3D view puts its flash; a cache
                                       converted before it has none) */
    float muzzle[3];
    uint8_t role;                   /* G3C_ROLE_*: from the index line that lists the model */
    int has_frontseat, has_backseat;    /* v3: the "ped_frontseat" and "ped_backseat" points */
    float frontseat[3], backseat[3];
    uint32_t door_mask;             /* v3: bit 1u << G3C_DOOR_* for each hinge point the model has */
    float door[G3C_DOORS][3];       /* the hinge points (door_*_dummy), model space */
    uint32_t nparts;
    g3c_part_t *parts;
} g3c_model_t;

typedef struct {
    char sha256[65];                /* the disc image's, from index.txt */
    uint32_t nmodels;               /* cars, wheels, then (v3) weapons, in index order */
    g3c_model_t *models;
    uint32_t ntextures;
    g3c_texture_t *textures;
    uint8_t *tex_blob;              /* textures.bin as read; textures[].data points in */
    uint32_t version;               /* 1, 2 or 3: the index's */
    uint32_t fx_tex[G3C_FX_ROLES][G3C_MAX_FX_TEX];  /* v2: per role (smoke, fire, explosion, flame), texture indices in phase order */
    uint32_t nfx_tex[G3C_FX_ROLES];
} g3c_cache_t;

/* 0 ok, -1 with the reason in why (never NULL-checked away: why may be NULL
 * or whylen 0). On -1 *c is empty and nothing is left allocated. */
int g3c_open(g3c_cache_t *c, const char *dir, char *why, size_t whylen);
void g3c_close(g3c_cache_t *c);                     /* frees everything; safe twice */
const g3c_model_t *g3c_model(const g3c_cache_t *c, const char *name);   /* a car or wheel; NULL if absent or a weapon */
const g3c_model_t *g3c_weapon(const g3c_cache_t *c, const char *name);  /* NULL unless the role is weapon */

/* The table: one entry per line,
 * "<gta2-key> <gta3name|none> [scale=<f>] [flip] [burnt] [or=<gta3name>] [at=front|back]",
 * '#' starts a comment. or= names the model drawn when the first is not in the cache. */
typedef struct {
    int key;
    char name[32];                  /* the GTA III model, "" when none */
    int none;                       /* 1: drawn as a box on purpose */
    float scale;                    /* default 1 */
    int flip;                       /* 1: turned half a turn about z */
    int burnt;                      /* 1: always drawn charred (a wreck the game places) */
    char alt[32];                   /* or=: the model drawn when name is not in the cache, "" none */
    int at;                         /* at=: 0 centred, 1 front, -1 back (the model against that end of the sprite) */
} g3c_entry_t;

typedef struct {
    g3c_entry_t *e;
    size_t n;
} g3c_table_t;

int g3c_table_load(g3c_table_t *t, const char *path, char *why, size_t whylen);
void g3c_table_free(g3c_table_t *t);
const g3c_entry_t *g3c_table_get(const g3c_table_t *t, int gta2_key);   /* NULL if absent */

/* The model of e->name, else of e->alt (*used_alt = 1); NULL for none or when neither is in the cache. */
const g3c_model_t *g3c_entry_model(const g3c_cache_t *c, const g3c_entry_t *e, int *used_alt);
/* How far along the sprite's forward the model's centre moves: 0.5 * len * (1 - scale) * at; 0 for NULL or centred. */
float g3c_at_shift(const g3c_entry_t *e, float sprite_len);
/* scale= and at= belong to the primary model only: with used_alt 1 (the or= model drawn) the scale is 1 and the shift 0. */
float g3c_entry_scale(const g3c_entry_t *e, int used_alt);
float g3c_entry_at_shift(const g3c_entry_t *e, float sprite_len, int used_alt);

/* A car's state, read from the game every frame (never latched, so a car
 * object reused for a new car starts intact): WRECKED iff the damage
 * (car+0x74) is 0x7D01, the blown-up mark; else by the stage (car+0x8C):
 * 3 SMOKING, 4 or more BURNING, below 3 INTACT. */
enum { G3C_INTACT = 0, G3C_SMOKING = 1, G3C_BURNING = 2, G3C_WRECKED = 3 };
int g3c_car_state(uint16_t damage, uint8_t stage);

/* 1 if part i of m is drawn in state. A part is paired when its pair is in
 * range, points back at it and differs in dam (anything else is unpaired).
 * Unpaired: drawn iff not dam. Paired, the _dam side is used in BURNING and
 * WRECKED, and in SMOKING for the parts whose names start "bonnet" or
 * "bump_front"; else the _ok side: so a part and its pair are never both
 * drawn. A v1 model has no pairs and no dam parts: drawn as INTACT. */
int g3c_part_drawn(const g3c_model_t *m, uint32_t i, int state);

/* A car's dent mask, the low five bits of its delta word (car+8: the bit table of the cardetail plan's task 1; a bit is
 * set by a hit at its corner, sub_00422F00 and sub_004213D0, and cleared by the respray): the rear right, rear left,
 * front left and front right corners, and the windscreen. */
#define G3C_DENT_RR 0x01u
#define G3C_DENT_RL 0x02u
#define G3C_DENT_FL 0x04u
#define G3C_DENT_FR 0x08u
#define G3C_DENT_SCREEN 0x10u
#define G3C_DENT_MASK 0x1Fu

/* The mask of a car whose model is turned half a turn about z (a table entry with flip): its front left is the model's
 * rear right, so FL <-> RR and FR <-> RL; the screen stays. Its own inverse. */
uint32_t g3c_dents_flip(uint32_t dents);

/* g3c_part_drawn with the car's dents: a paired part takes its _dam side when g3c_part_drawn's rule for state says
 * dam, or when its corner's bit is set in dents; else its _ok side. The corner rule, by the part name's prefix:
 * wing_lf/wing_rf/wing_lr/wing_rr: FL/FR/RL/RR; bump_front, bonnet: FL or FR; bump_rear, boot: RL or RR;
 * windscreen: SCREEN; door_lf, door_lr: FL and RL; door_rf, door_rr: FR and RR. An unpaired part is as g3c_part_drawn.
 * With dents 0 it is g3c_part_drawn. */
int g3c_part_drawn_dented(const g3c_model_t *m, uint32_t i, int state, uint32_t dents);

/* 1 if the car is drawn charred: WRECKED, or its table entry says burnt. */
int g3c_charred(int state, int burnt_entry);

/* The state whose dented parts are drawn (g3c_part_drawn): a wreck the game
 * places (the table's burnt) is always dented, whatever its fields say;
 * any other car by its state. */
int g3c_dent_state(int state, int burnt_entry);

/* The state the car's engine particles follow (gta2_fx3d.h's
 * g3fx_emit_rate), G3C_INTACT for none: none for a wreck the game places
 * (only the fire GTA2 itself draws for it), and none for a blown-up car
 * until GTA2 lights its wreck's fire (car+0xA9, the countdown to the
 * wreck's sprite, back at 0); else the car's state. */
int g3c_emit_state(int state, int burnt_entry, uint8_t wreck_countdown);

/* Whether a failed open of the cache is to be tried again: the latch (failed)
 * after this pass.  A change of either option ("3D cars", "3D effects" against
 * the values seen last, held in *seen_cars and *seen_fx, -1 at the start)
 * clears it, so a turn-on is tried at once; with both options off it is
 * cleared too; otherwise it stays, so a persistent failure is not tried (and
 * said) every frame.  The seen values are updated. */
int g3c_retry_latch(int failed, int *seen_cars, int *seen_fx, int cars, int fx);

/* The model-to-GTA2 transform (3 rows x 4, row-major): a uniform scale s with
 * (bbox_max.y - bbox_min.y) * s == gta2_len (the caller multiplies the
 * entry's scale in), the bbox centre in x/y at the origin, bbox_min.z at 0.
 * flip is 1 for as is, -1 for half a turn about z (x and y negated, so not a
 * mirror). A model of no length gets s = 1. */
void g3c_fit(const g3c_model_t *m, float gta2_len, float flip, float out_m[12]);

/* The primary/secondary pair of the model whose primary is nearest rgb (squared
 * distance, the first on a tie); returns its index. No pairs: prim = rgb,
 * sec = rgb * 0.75, returns -1. */
int g3c_pick_colour(const g3c_model_t *m, const uint8_t rgb[3], uint8_t prim[3], uint8_t sec[3]);

/* spin += speed * dt / radius (no wrap; unchanged for radius <= 0);
 * steer = clamp(yaw_rate * 0.35, -0.6, 0.6) rad (this plan's constants). */
void g3c_wheels(float *spin, float *steer, float speed_blocks_s, float yaw_rate_rad_s,
                float wheel_radius, float dt);

/* One .g3m v1 on its own (the marks cache uses the cars' model format): 0 ok, -1 with the
 * reason in why; on -1 *m is empty and nothing is left allocated. ntextures is the
 * count of the textures.bin its sub-meshes index. g3c_model_free is safe on an empty model. */
int g3c_model_load(g3c_model_t *m, const char *dir, const char *file, uint32_t ntextures, char *why, size_t n);
void g3c_model_free(g3c_model_t *m);

#endif
