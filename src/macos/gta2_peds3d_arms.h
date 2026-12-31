/* GTA III people for GTA2's 3D view, combat (peds2 Part C): the weapon in a ped's hand, the punches and the throws, as
 * pure rules over what the game says of the ped. Pure C: no game data, no drawing, no allocation.
 *
 * The weapon table maps a GTA2 weapon type (ped+0x... the weapon in use; the trace's numbers) to a GTA III weapon model
 * (an exact default.ide name, looked up with g3c_weapon in the cars cache), the upper-body clip of data/weapon.dat and
 * the armed locomotion set. g3pa_action turns (state, frame, ticks, flags, weapon) into what to draw: the base
 * clip or the set's locomotion, the upper clip, the phase of each, and the model in the hand. */
#ifndef GTA2_PEDS3D_ARMS_H
#define GTA2_PEDS3D_ARMS_H

#include "gta2_peds3d.h"

/* The armed locomotion sets. GROUP: the ped group's own clips. */
enum { G3PA_SET_GROUP, G3PA_SET_1ARMED, G3PA_SET_ARMED, G3PA_SET_ROCKET, G3PA_SETS };

/* The set's clip for G3P_IDLE, G3P_WALK, G3P_RUN or G3P_SPRINT; NULL means the group's own (and for any other
 * argument). */
const char *g3pa_set_clip(int set, int clip);

typedef struct {
    int type;                       /* the GTA2 weapon type, 0..10 */
    const char *model;              /* the GTA III weapon, its exact default.ide name */
    const char *upper;              /* the upper-body clip (data/weapon.dat) */
    int set;                        /* G3PA_SET_* */
    int thrown;                     /* 1: a molotov or a grenade, thrown in state 4 */
} g3pa_weapon_t;

/* The row of type; NULL when there is none (-1 no weapon, -2 in a car, -3 unreadable, 11 and up). */
const g3pa_weapon_t *g3pa_weapon(int type);

typedef struct {
    int st, f, tk, per;             /* the ped's state, the animation frame, ticks in the frame, ticks per frame */
    uint32_t flags;                 /* the ped's flags (0x800: armed and aiming) */
    int weapon;                     /* the weapon type, or -1 none, -2 in a car, -3 unreadable */
    int moving;                     /* stage 1's clip by speed (G3P_IDLE..G3P_SPRINT); G3P_IDLE means standing still */
} g3pa_in_t;

typedef struct {
    const char *base;               /* the base clip; NULL: the locomotion of set */
    float base_phase;               /* < 0: loops on the game's clock */
    int set;                        /* G3PA_SET_* of that locomotion */
    const char *upper;              /* the upper-body clip, NULL none */
    float up_phase;                 /* < 0: loops */
    const char *model;              /* the weapon model in the hand, NULL none */
    int reason;                     /* G3PA_OK or G3PA_UNKNOWN_TYPE */
} g3pa_out_t;

enum { G3PA_NOT_MINE = 0, G3PA_DRAW = 1 };
enum { G3PA_OK, G3PA_UNKNOWN_TYPE };

/* G3PA_DRAW when combat draws the ped (out filled), else G3PA_NOT_MINE (out is the empty result: no clips, no model,
 * set GROUP; reason says whether a weapon type had no row). */
int g3pa_action(const g3pa_in_t *in, g3pa_out_t *out);

/* The matrix, model space, that puts a weapon in the hand: the bone "SRhand" (case-insensitive), times the rigid part
 * on it when there is one. 0 ok, -1 when the model has no SRhand (or an argument is NULL). world: the bone world
 * matrices of the pose. */
int g3pa_hand_matrix(const g3p_model_t *m, const float world[G3P_MAX_BONES][12], float out[12]);

/* ---- for the drawing (gta2_view3d_peds.m) ---- */

/* Every clip g3pa_action and g3pa_set_clip can name (the upper clips, the punch's two, the sets' clips), each once, in
 * a fixed order: the first max of them into names, their count (0 for a NULL names or max <= 0). At most
 * G3PA_MAX_CLIPS. For the cache's "convert again" check and the drawing's lookup when the cache opens. */
#define G3PA_MAX_CLIPS 16
int g3pa_clip_names(const char *names[], int max);

/* 1 when name (exactly) is one of the upper-body clips g3pa_action can give (each weapon's upper, the moving punch),
 * 0 for the standing punch, the sets' clips, anything else and NULL. */
int g3pa_is_upper(const char *name);

/* The bones an upper clip a moves on model m: g3p_anim_mask(m, a) & g3p_subtree_mask(m, "Smid"), the mask the drawing
 * mixes it over. 0 when m has no Smid, when a has no track under it, or for a NULL m or a: the layer would mix nothing
 * (the drawing says so once per model and counts it). */
uint32_t g3pa_upper_mask(const g3p_model_t *m, const g3p_anim_t *a);

/* The action key of a ped combat draws (Ruling C2): g3p_act_key(act) with the set folded in, as
 * key ^ (set + 1) * 0x9E3779B1, kept off 0 and G3P_ACT_LOCO (then 2). So a change of set, of base or of upper clip
 * (starting or stopping fire, a punch) fades over the action layer's 0.15 s. The group's plain locomotion (no base, no
 * upper: a thrown weapon carried) is G3P_ACT_LOCO itself, the unarmed walk's key: the same pose, no fade. act NULL
 * counts as no clips with root 0. */
uint32_t g3pa_key(const g3p_act_t *act, int set);

/* Part C's memory, the slot's user[2] (a slot reset zeroes it): the armed set the slot's locomotion cycle last ran
 * with, as set + 1; 0, or anything out of range, reads as G3PA_SET_GROUP (an unarmed ped's). g3pa_set_note stores set
 * (a set out of range is the group's) and returns the set before it when that differs, else -1. -1 for a NULL mem. */
int g3pa_set_note(uint32_t *mem, int set);

/* The set changed (g3pa_set_note): the slot's stage-1 cycle carried into the new set's clips. The current clip's time
 * goes to the same fraction of its cycle (from_dur: the old set's clip durations, to_dur: the new set's), so the feet
 * stay in step; kept when either duration is not positive. The cross-fade of stage 1 (prev_clip, prev2_clip) is dropped:
 * its clips were the old set's; the action layer's fade (the key changes with the set) covers the change. Nothing for a
 * NULL slot or durations, or before the slot's first step (clip -1). */
void g3pa_set_carry(g3p_slot_t *s, const float from_dur[G3P_CLIPS], const float to_dur[G3P_CLIPS]);

/* Why the weapon in a hand is not drawn. cache_state: gta2_view3d_cars_weapons_state (0 no cars cache open, -1 a v1 or
 * v2 cache: no weapons, 1 a v3); have_model: the cache has the weapon's model; have_hand: the ped's model has an SRhand.
 * The first that fails, in that order; G3PA_W_DRAWN when none does. G3PA_W_NO_GPU is the caller's (the draw itself
 * failed). */
enum { G3PA_W_DRAWN, G3PA_W_NO_CACHE, G3PA_W_OLD_CACHE, G3PA_W_NO_MODEL, G3PA_W_NO_HAND, G3PA_W_NO_GPU, G3PA_W_REASONS };
int g3pa_weapon_reason(int cache_state, int have_model, int have_hand);

#endif
