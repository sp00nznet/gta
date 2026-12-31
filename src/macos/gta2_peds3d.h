/* GTA III people for GTA2's 3D view (mode B): the loader of the peds cache
 * (format v1, written by tools/gta3_xbox_peds.py from the user's own GTA III
 * Xbox disc; the byte layout is in tools/gta3_xbox/cache.py, the g3peds part),
 * the table that maps a GTA2 ped to a GTA III model, the animation groups, and
 * the per-ped maths: the clip choice, the pose (a bone palette) and a fixed
 * pool of per-ped animation states. Pure C: no game data here, no drawing.
 *
 * The reader checks every count and size against the file and never reads past
 * it; any error frees all it allocated and returns -1 with a reason that names
 * the file. Nothing allocates after g3p_open: the tables, the groups and the
 * pool are fixed-size structs, and the pose works on the caller's arrays.
 *
 * Matrices are 3 rows x 4, row-major, column vectors (the translation is
 * m[3], m[7], m[11]), as in the cache and in gta2_cars3d.h.
 *
 * The bind pose. GTA III's peds lie in their bind pose: the height runs
 * along +x of the skeleton's space (bbox_min/max are that box), and every clip's
 * root rotation (about -y, ~90 degrees) stands the ped up: posed, +Z is up, the
 * ped faces and walks toward +Y, its right is +x, and its origin is the waist
 * (the feet near z -1.0 for the 1.8-unit cop). So a = b = NULL (the bind
 * pose) is for checking, not for drawing.
 *
 * Skinning. The skinned body (part bone -1) has its vertices in the
 * skeleton's space (the bind chain from the root's local); a body vertex goes
 * to model space as sum_k w[k]/255 * palette[bone[k]] * v, where
 * palette[i] = boneWorld[i] * inv[i] (the identity at the bind pose).
 * A rigid part (bone >= 0, a head or a hand) is in part space and NEVER goes
 * through the inverse bind: its vertices go to model space as
 * boneWorld[bone] * m * v, built with g3p_rigid_matrix from the bone world
 * matrices g3p_pose_full gives. */
#ifndef GTA2_PEDS3D_H
#define GTA2_PEDS3D_H

#include <stddef.h>
#include <stdint.h>

#include "gta2_cars3d.h"            /* g3c_texture_t, g3c_sub_t: the same textures.bin and sub-mesh */

#define G3P_MAX_BONES 16

typedef struct {
    float pos[3], nrm[3], uv[2];
    uint8_t prelight[4];            /* rgba */
    uint8_t w[4];                   /* skin weights, sum 255 */
    uint8_t bone[4];                /* skeleton indices, < nbones */
} g3p_vertex_t;                     /* 44 bytes, as in the file */

typedef struct {
    char name[24];                  /* "Swaist", ... */
    int32_t parent;                 /* -1 for the root (bone 0), else an earlier bone */
    float local[12];                /* bind-pose local */
    float inv[12];                  /* inverse bind */
} g3p_bone_t;

typedef struct {
    char name[24];
    int32_t bone;                   /* -1: the skinned body; else the bone a rigid part follows */
    float m[12];                    /* part to bone; the identity for the body */
    uint32_t nverts, nidx, nsub;
    g3p_vertex_t *verts;
    uint16_t *idx;                  /* triangle list */
    g3c_sub_t *subs;                /* paint 0, envmap 0 */
} g3p_part_t;

typedef struct {
    char name[32];                  /* the index's GTA III name ("cop") */
    char group[24];                 /* its animation group ("man") */
    float bbox_min[3], bbox_max[3]; /* bind pose (lying along +x, see above), GTA III's units */
    uint32_t nbones;                /* 1..G3P_MAX_BONES */
    g3p_bone_t bones[G3P_MAX_BONES];
    uint32_t nparts;
    g3p_part_t *parts;
    uint32_t shared;                /* 1: parts are an earlier model's (index lines naming the same file share one load) */
} g3p_model_t;

typedef struct {
    float time;
    float q[4];                     /* x y z w: the local rotation, applied as is */
    float t[3];                     /* the local translation when the track has one, else 0 */
} g3p_key_t;

typedef struct {
    char bone[24];                  /* matched to the skeleton by name, case-insensitive */
    uint32_t nkeys;                 /* 0: the bone keeps its bind local */
    uint32_t has_trans;             /* 0/1 */
    g3p_key_t *keys;                /* times non-decreasing */
} g3p_track_t;

typedef struct {
    char name[24];                  /* "walk_civi" */
    float duration;                 /* seconds, >= 0 */
    uint32_t ntracks;
    g3p_track_t *tracks;
} g3p_anim_t;

typedef struct {
    char sha256[65];                /* the disc image's, from index.txt */
    uint32_t nmodels;               /* in index order */
    g3p_model_t *models;
    uint32_t nanims;
    g3p_anim_t *anims;
    uint32_t ntextures;
    g3c_texture_t *textures;
    uint8_t *tex_blob;              /* textures.bin as read; textures[].data points in */
} g3p_cache_t;

/* 0 ok, -1 with the reason in why (why may be NULL or n 0). On -1 *c is empty
 * and nothing is left allocated. */
int g3p_open(g3p_cache_t *c, const char *dir, char *why, size_t n);
void g3p_close(g3p_cache_t *c);                     /* frees everything; safe twice */
const g3p_model_t *g3p_model(const g3p_cache_t *c, const char *name);  /* by index name; NULL if absent */
const g3p_anim_t *g3p_anim(const g3p_cache_t *c, const char *name);    /* NULL if absent */

/* ---- the peds table -------------------------------------------------------
 * One line per key: "<key> <model> [<model>...]", '#' starts a comment. key is
 * a remap number 0..254, "none" (remap 0xFF), "player" or "default", each with an
 * optional "@<set>" (0..2: the ped's sprite set, ped+0x26C: 0 civilians, 1 the
 * player and gangs, 2 police); each key at most once. A plain "default" means
 * "default@0". "player" takes no set. No allocation: the struct holds it all. */
#define G3P_TABLE_KEYS 258          /* remaps 0..255 (255 = none), player, default */
#define G3P_TABLE_SETS 4            /* sprite sets 0..2, and 3 = any set */
#define G3P_TABLE_NAMES 1024        /* model names over all lines */
#define G3P_NAME 32

typedef struct {
    uint16_t first[G3P_TABLE_SETS][G3P_TABLE_KEYS], count[G3P_TABLE_SETS][G3P_TABLE_KEYS];
    uint32_t nnames;
    char names[G3P_TABLE_NAMES][G3P_NAME];
} g3p_table_t;

int g3p_table_load(g3p_table_t *t, const char *path, char *why, size_t n);
/* is_player: the "player" list. Else the first of: the list of (remap, set),
 * the list of the plain remap (255: "none"), "default@set". Sets other than
 * 0..2 have no default. The pick from a list is stable: a hash of ped_ptr
 * modulo its length. NULL (no model: the ped stays a sprite) when nothing matches. */
const char *g3p_table_pick(const g3p_table_t *t, int remap, int set, int is_player, uint32_t ped_ptr);

/* ---- the animation groups -------------------------------------------------
 * config/gta3-ped-animgroups.txt: "<group> walk=<a> run=<a> sprint=<a> idle=<a>",
 * '#' comments, all four clips on every line, each group once. */
enum { G3P_IDLE = 0, G3P_WALK = 1, G3P_RUN = 2, G3P_SPRINT = 3, G3P_CLIPS = 4 };
#define G3P_MAX_GROUPS 32

typedef struct {
    uint32_t n;
    char group[G3P_MAX_GROUPS][24];
    char clip[G3P_MAX_GROUPS][G3P_CLIPS][24];      /* [group][G3P_IDLE..G3P_SPRINT] */
} g3p_groups_t;

int g3p_groups_load(g3p_groups_t *g, const char *path, char *why, size_t n);
const char *g3p_group_clip(const g3p_groups_t *g, const char *group, int clip);   /* NULL if unknown */

/* ---- the clip and its pace ------------------------------------------------ */

/* G3P_IDLE below walk_min, G3P_WALK below run_min, else G3P_RUN (the
 * thresholds are the caller's). */
int g3p_choose(float speed, float walk_min, float run_min);
/* The same with hysteresis: from prev (the clip playing, -1 none) the step
 * down to a slower clip waits until speed is margin under its threshold
 * (a ped whose measured speed hovers at a threshold does not flip clips). */
int g3p_choose_hyst(int prev, float speed, float walk_min, float run_min, float margin);

/* The forward (+Y) travel per second of the clip's root (its first track with
 * a translation): (last key's y - first key's y) / (their time apart), in GTA
 * III units at rate 1. 0 when no track moves (an idle). */
float g3p_anim_stride(const g3p_anim_t *a);

/* ---- the pose -------------------------------------------------------------
 * Samples a at time t and b at tb (each looping over its duration, slerp
 * between keys, the first/last key before/after them), mixes the rotations
 * by blend (0 = a only, 1 = b only; translations are mixed linearly), and
 * chains to model space. a NULL: the bind pose stands in for it. b NULL (or
 * blend 0 or less): no mix, a alone (a fade whose old clip is gone ends).
 * Bones without a track (or with no keys) keep their bind local. The root's
 * track translation replaces the root's local translation; other bones keep
 * their bind translation. drop_root_xy zeroes the x and y of the root's
 * translation after the mix (the game moves the ped, not the clip).
 * out_palette[i] = boneWorld[i] * inv[i]; bones past nbones are the identity. */
void g3p_pose(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
              float blend, int drop_root_xy, float out_palette[G3P_MAX_BONES][12]);
/* The same, also giving the bone world matrices (either output may be NULL). */
void g3p_pose_full(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
                   float blend, int drop_root_xy, float out_palette[G3P_MAX_BONES][12],
                   float out_world[G3P_MAX_BONES][12]);
/* The same with a third clip: the old pose is b at tb mixed with c at tc (cmix = c's share of it, 0..1; c NULL:
 * b alone), then mixed with a by blend as above. */
void g3p_pose_blend(const g3p_model_t *m, const g3p_anim_t *a, float t, const g3p_anim_t *b, float tb,
                    const g3p_anim_t *c, float tc, float blend, float cmix, int drop_root_xy,
                    float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12]);
/* A rigid part's part-to-model matrix: bone_world * m (no inverse bind). */
void g3p_rigid_matrix(const float bone_world[12], const float m[12], float out[12]);

/* A pose as per-bone locals (stage 2: g3p_locals and the functions after it; the action layer keeps two in each
 * slot). */
typedef struct {
    float q[G3P_MAX_BONES][4];                      /* each bone's local rotation (x y z w, unit) ... */
    float t[G3P_MAX_BONES][3];                      /* ... and translation */
} g3p_locals_t;

/* ---- the pool of per-ped animation states --------------------------------- */
#define G3P_POOL 256

typedef struct {
    uint32_t ped;                   /* the GTA2 ped pointer; 0 marks a free slot */
    char model[G3P_NAME];           /* the model's name when the slot was set */
    int clip;                       /* the current clip (G3P_IDLE..), -1 before the first step */
    int prev_clip;                  /* the clip being faded out, -1 none */
    float t, prev_t;                /* their play times, seconds (not wrapped: g3p_pose loops) */
    float rate, prev_rate;          /* their play rates (the old clip keeps its own while it fades) */
    float blend;                    /* the weight of the old pose (prev_clip and prev2_clip): 1 at a change, down to 0
                                       over 0.15 s; the current clip has 1 - blend */
    int prev2_clip;                 /* a second clip in the old pose (a change mid-fade), -1 none */
    float prev2_t, prev2_rate;
    float prev2_mix;                /* its share of the old pose, 0..1 (prev_clip has the rest) */
    float pos[3];                   /* the last position given, GTA2 blocks ... */
    int have_pos;                   /* ...if one was (a NULL pos leaves it, and is no jump) */
    uint64_t frame;                 /* the last frame it was seen */
    /* the ped's speed over the ground, measured by g3p_speed_note between the game's ticks */
    float spd_pos[3];               /* the place at spd_tick */
    uint64_t spd_tick;
    uint32_t spd_n;                 /* ticks measured since the slot was (re)set; 0: no place yet */
    float speed;                    /* blocks/s, eased */
    float scale, scale_from, scale_to, scale_age;   /* the drawing scale and its blend (g3p_scale_step); all 0: not set yet */
    /* the action layer (g3p_act_step, g3p_act_finish): a slot reset zeroes all of it */
    g3p_locals_t act_last;          /* the pose last drawn, after its root rule ... */
    g3p_locals_t act_from;          /* ... and the pose being faded from */
    float act_fade;                 /* act_from's weight: 1 at a change, down to 0 over 0.15 s */
    float act_age;                  /* seconds since the action last changed */
    uint32_t act_key;               /* the action's key (g3p_act_key, or G3P_ACT_LOCO); 0 before the first */
    int act_have;                   /* 1: a pose was drawn (act_last and w_last hold it) */
    float w_last[12], w_from[12];   /* the model-to-world matrices: last drawn, and being faded from */
    uint32_t user[4];               /* the drawing's own per-ped memory: [0] cars (Part A), [1] falls (Part B),
                                       [2] combat (Part C), [3] free */
} g3p_slot_t;

typedef struct {
    uint32_t frames_per_s;          /* the frame clock's rate (g3p_pool_init) */
    uint32_t full;                  /* how many g3p_pool_get calls found no slot */
    g3p_slot_t slots[G3P_POOL];
} g3p_pool_t;

/* Empties the pool; frame numbers given to g3p_pool_get count at frames_per_s
 * (0 is taken as 30) and must never go back (a counter that restarts, at a new
 * level, calls g3p_pool_init again first). */
void g3p_pool_init(g3p_pool_t *p, uint32_t frames_per_s);
/* The slot of ped (non-zero), seen now at pos (GTA2 blocks) on frame. A slot
 * is (re)set (no clip, times 0, no blend) when it is new, when its model is
 * not model, when pos is more than 1 block from the last pos given (none yet,
 * or pos NULL: no jump), or when it was not
 * seen for over 2 s (a reused ped pointer). A new ped takes a free slot; when
 * there is none, the slots unseen for over 2 s are freed first. NULL when the
 * pool is still full (counted in p->full) or ped is 0. */
g3p_slot_t *g3p_pool_get(g3p_pool_t *p, uint32_t ped, const char *model, const float pos[3], uint64_t frame);

/* The ped's speed (blocks/s over the ground, x and y) from its place pos at
 * the game's tick `tick` (a counter that never goes back, ticks_per_s a
 * second): on each new tick, the distance from the last tick's place over
 * the ticks between, eased (a third of the way a tick: GTA2 moves a walker
 * 1/64 block most ticks and 1/32 some); the first measured tick sets it.
 * A gap of more than 2 ticks (unseen) measures nothing and starts again
 * from pos. Returns s->speed (0 until a tick is measured). */
float g3p_speed_note(g3p_slot_t *s, const float pos[3], uint64_t tick, uint32_t ticks_per_s);

/* Advances the slot by dt seconds (clamped to 0..0.1) at the rate
 * speed / (stride * scale), clamped to 0.5..2.0 (1 for G3P_IDLE or no stride);
 * speed in GTA2 blocks/s, stride from g3p_anim_stride, scale in GTA2 blocks
 * per GTA III unit. A clip change cross-fades over 0.15 s from the old clip
 * (blend 1 -> 0; the old clip goes on at its own rate); the first clip starts
 * with none. The new clip starts at 0, or, between the cycles G3P_WALK,
 * G3P_RUN and G3P_SPRINT with dur (the clips' durations in seconds, may be
 * NULL) given, at the old clip's phase (the same fraction of its cycle: the
 * feet stay in step). A change back to the clip still fading out takes it
 * back where it is (no jump); a change to a third clip mid-fade makes the pose
 * on screen (the current clip and the one fading out, by their weights) the
 * old pose, which fades out whole, so the new clip starts at weight 0 and the
 * picture does not jump (a fourth clip drops the lightest of the three).
 * Draw with g3p_pose_slot. */
void g3p_step(g3p_slot_t *s, int clip, float speed, float stride, float scale, float dt, const float dur[G3P_CLIPS]);

/* Poses the ped the slot describes: anim[clip] are the group's clips (may be NULL; sprint may be). */
void g3p_pose_slot(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS],
                   int drop_root_xy, float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12]);

/* The ped's model-to-world matrix (3x4, row-major, as the pose's): GTA III's +X right, +Y forward, +Z up onto the
 * ped's right, its heading (radians, the game's: forward is (sin h, -cos h) on the y-down map) and up, as
 * v3d_car_matrix maps a car (a mirror: the map is y-down), scaled by scale (blocks per GTA III unit), at pos
 * with its feet (foot, model units) on pos[2]. */
void g3p_world_matrix(float heading, const float pos[3], float foot, float scale, float w[12]);

/* ---- stage 2: one-shot clips, held frames, per-bone layers, root modes ------
 * The pose in steps, for poses that are more than stage 1's cross-fade of whole clips: sample each clip into
 * per-bone locals (g3p_locals), mix some bones of one set over another (g3p_locals_mix), then chain them to model
 * space (g3p_locals_pose). g3p_locals + g3p_locals_mix over G3P_ALL_BONES + g3p_locals_pose (G3P_LOOP) is what
 * g3p_pose_blend does. No allocation: the locals are the caller's. */
enum { G3P_LOOP = 0, G3P_HOLD = 1 };                /* t wraps over the duration; t held in 0..duration (the last key holds) */
enum { G3P_ROOT_KEEP = 0, G3P_ROOT_DROP_XY = 1 };   /* stage 1's drop_root_xy values. KEEP: anchored (car clips: the caller
                                                       puts the model origin at the door or seat point); DROP_XY: x and y
                                                       zeroed, z from the clip (locomotion, falls, death) */
#define G3P_ALL_BONES 0xFFFFu
#define G3P_SCALE_BLEND_S 0.2f                      /* g3p_scale_step's blend, seconds */

/* Samples a at t in mode (G3P_LOOP or G3P_HOLD; a NaN t samples 0). a NULL: the bind pose. A bone with no track (or
 * a track with no keys) keeps its bind local; the root (bone 0) takes its track's translation, the others keep
 * their bind translation, as in g3p_pose_blend. Bones past nbones: the identity rotation, no translation.
 * The bind's rotation is taken as a quaternion, so it is exact only for a rigid bind local; the real disc's binds can be
 * sheared (many peds, on bones every base clip tracks), and a bind is used only for a bone the clip leaves untracked
 * (an upper-body layer clip's legs, which its mask takes from the base). */
void g3p_locals(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, g3p_locals_t *out);
/* For each bone i < nbones with bit i in mask: dst's rotation slerped toward src's by w (the short way), its
 * translation lerped. w is clamped to 0..1; at w <= 0 (or NaN) dst is unchanged. */
void g3p_locals_mix(const g3p_model_t *m, g3p_locals_t *dst, const g3p_locals_t *src, float w, uint32_t mask);
/* The root rule (root: G3P_ROOT_KEEP or G3P_ROOT_DROP_XY), the chain and the palette, as g3p_pose_blend: either
 * output may be NULL; bones past nbones are the identity. */
void g3p_locals_pose(const g3p_model_t *m, const g3p_locals_t *l, int root, float out_palette[G3P_MAX_BONES][12],
                     float out_world[G3P_MAX_BONES][12]);
/* The bones a keys (tracks with keys, matched to the skeleton by name): bit i for bone i. */
uint32_t g3p_anim_mask(const g3p_model_t *m, const g3p_anim_t *a);
/* The bone named bone (case-insensitive) and every bone below it; 0 if it is absent. The upper body is
 * g3p_subtree_mask(m, "Smid"). A partial clip's layer mask is g3p_anim_mask(m, upper) & that; a full clip used as
 * the upper layer takes the subtree mask alone. */
uint32_t g3p_subtree_mask(const g3p_model_t *m, const char *bone);
/* A one-shot clip's time at phase (clamped to 0..1, NaN 0): phase * duration. 0 for a NULL clip. */
float g3p_once_time(const g3p_anim_t *a, float phase);
/* The phase of a GTA2 animation: (frame + clamp(ticks_in_frame / ticks_per_frame, 0, 1)) / nframes, clamped to
 * 0..1; -1 when nframes <= 0, ticks_per_frame <= 0 or frame < 0 (the caller then keeps the last pose). */
float g3p_game_phase(int frame, float ticks_in_frame, int ticks_per_frame, int nframes);
/* The translation of a's root track at t in mode: the track of m's bone 0 by name, the one g3p_locals takes bone 0's
 * translation from (so out is g3p_locals(m, a, t, mode).t[0] whenever that track has a translation). 0 when it has
 * none, or m or a is NULL. A clip's travel is its end minus its start (a get-in ends on the seat). */
void g3p_root_at(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, float out[3]);

/* The slot's drawing scale (blocks per GTA III unit) toward target: dt clamped to 0..0.1; the first call (the slot
 * new or reset: scale_to 0) snaps to target; a new target starts a linear blend from the current scale over
 * G3P_SCALE_BLEND_S (a ped's size does not jump at a car door). A target that is not a positive finite number
 * changes nothing. Returns the current scale; for a NULL slot, target when it is a positive finite number.
 * 0: not set yet; the caller does not draw the ped this frame and counts it (a slot with no scale yet and a bad
 * target, or a NULL slot with a bad target). */
float g3p_scale_step(g3p_slot_t *s, float target, float dt);

/* ---- stage 2: the action layer ----------------------------------------------
 * What the drawing does with a ped each frame, whatever it is doing: one action (a base clip, maybe an upper-body
 * layer, a root rule) gives the pose; a change of action fades the last drawn pose and the last placement into the
 * new ones over 0.15 s, so neither the body nor the place jumps. Per frame: g3p_act_step(slot, key, dt), the pose
 * (g3p_act_locals, or g3p_slot_locals for stage-1 locomotion), then g3p_act_finish. No allocation. */

/* The clip names (exactly, as g3p_anim looks them up) of names[0..n) the cache lacks: their count, and buf (len
 * bytes, may be NULL or 0) says them comma-separated, cut with "..." when they do not fit. A NULL cache lacks all n.
 * A cache converted before a clip joined pedclips.txt lacks it: the caller says "convert again". */
int g3p_missing(const g3p_cache_t *c, const char *const names[], int n, char *buf, size_t len);

typedef struct {
    const g3p_anim_t *a;            /* the base clip (NULL: the bind pose) ... */
    float t;                        /* ... at t ... */
    int mode;                       /* ... in G3P_LOOP or G3P_HOLD */
    const g3p_anim_t *up;           /* the upper-body layer (Smid's subtree); NULL: none */
    float up_t;
    int up_mode;
    int root;                       /* G3P_ROOT_KEEP or G3P_ROOT_DROP_XY */
} g3p_act_t;

#define G3P_ACT_LOCO 1u                             /* the key of stage-1 locomotion (g3p_slot_locals) */

/* A hash of a's clips (a and up) and its root rule: the same for the same action, whatever its times. Never 0 and
 * never G3P_ACT_LOCO. t, up_t and the modes are not in it: the same one-shot started again back to back (a punch,
 * then a punch) is no change (no fade, act_age goes on). A caller that restarts a clip folds a restart marker (a
 * count, a set: Part C's ruling C2) into the key itself, e.g. key ^ mix of the marker, kept off 0 and LOCO. */
uint32_t g3p_act_key(const g3p_act_t *a);
/* Stage 1's slot pose (g3p_pose_slot's clips, times and weights) as locals: g3p_locals_pose of it with
 * G3P_ROOT_DROP_XY is g3p_pose_slot with drop_root_xy 1. anim as g3p_pose_slot's (may hold NULLs). */
void g3p_slot_locals(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS],
                     g3p_locals_t *out);
/* The action's pose: its base clip at t in mode; with an upper layer, that clip mixed over it at w = 1 on the bones
 * g3p_anim_mask(m, up) & g3p_subtree_mask(m, "Smid"). The root rule is g3p_act_finish's. act NULL: the bind pose. */
void g3p_act_locals(const g3p_model_t *m, const g3p_act_t *act, g3p_locals_t *out);
/* Before the pose, each frame: dt clamped to 0..0.1 (NaN 0). A key other than act_key starts a fade when a pose was
 * drawn (act_have): act_from = act_last, w_from = w_last, act_fade 1; any key change sets act_age 0. Otherwise
 * act_fade goes down by dt / 0.15 s (to 0) and act_age up by dt. The change frame does not advance either: the
 * first frame of an action is drawn with act_age 0 and act_fade 1 (phase maths such as act_age / duration starts at
 * 0 there), and the fade ends 0.15 s of frames after it. */
void g3p_act_step(g3p_slot_t *s, uint32_t key, float dt);
/* After the pose: now with its root rule (root), act_from mixed over it by act_fade on all bones, is the pose drawn:
 * stored in act_last (act_have 1) and posed with G3P_ROOT_KEEP into out_palette and out_world (either may be NULL).
 * out_w = g3p_world_mix(w_from, w_now, 1 - act_fade), stored in w_last (w_now NULL: neither out_w nor w_last
 * changes; a caller that draws passes it). s NULL: now with its root rule, out_w = w_now. now must not be NULL
 * (asserted): without it nothing is written, the outputs and the slot are left as they are. */
void g3p_act_finish(const g3p_model_t *m, g3p_slot_t *s, const g3p_locals_t *now, int root, const float w_now[12],
                    float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12], float out_w[12]);
/* "The last known 3D pose": act_last posed again (G3P_ROOT_KEEP), for a state with no clip of its own; the caller
 * draws it at w_now, its current placement (also mid-fade: the held placement is w_now, not the fade's mix). The
 * held pose at w_now is what is on screen, so it is what the next fade starts from: w_last = w_now (w_now NULL keeps
 * w_last), and act_from, w_from = the held pose and place, so a fade in progress goes on from them too (a new key's
 * fade takes act_last and w_last in g3p_act_step). act_key, act_age and act_fade are left as they are. 0, or -1 when
 * no pose was drawn (act_have 0, or s NULL; nothing changes): the caller then draws the sprite. */
int g3p_act_hold(const g3p_model_t *m, g3p_slot_t *s, const float w_now[12],
                 float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12]);
/* A model-to-world matrix (3x4, row-major) between a (w 0) and b (w 1): the translation lerped, the rotation
 * slerped after the uniform scale (the first column's length) is taken out, the scale lerped. A mirror (the 3x3's
 * determinant negative, as every g3p_world_matrix is) has its model-y column negated before and after, so the slerp
 * sees rotations; a and b of different determinant signs are not slerped: out is b when w >= 0.5, else a. w is
 * clamped to 0..1, NaN counts as 0; out is exactly a at 0 and b at 1. */
void g3p_world_mix(const float a[12], const float b[12], float w, float out[12]);

#endif
