/* GTA III people for GTA2's 3D view, part B: the falls, the deaths and the getting up, as pure rules. Which of the
 * few fall clips a GTA2 ped state plays, at what phase, and which way up the ped ends (a clip is chosen by the
 * facing of its last pose, per model, so a fall forward lands on the face for every skeleton). No game data, no
 * drawing, no allocation: the drawing code in gta2_view3d_peds.m asks g3pf_action and poses the answer.
 *
 * The states are the game's ped states (ped+0x1A0 "pst"): 8 knocked down (jacked), 10/13/14/19/20/21 lying or dead,
 * 12 diving or burning, 15 and 16 falling, 11/17/18 and the rest held at the last pose. */
#ifndef GTA2_PEDS3D_FALL_H
#define GTA2_PEDS3D_FALL_H

#include <stdint.h>

#include "gta2_peds3d.h"

/* the roles: the clips the fall rules play. FWD and BACK are chosen per model by g3pf_pick. */
enum { G3PF_KNOCK, G3PF_FWD, G3PF_BACK, G3PF_DIVE, G3PF_COWER, G3PF_GETUP, G3PF_GETUP_FRONT, G3PF_ROLES };

/* The fixed roles' clip names (KD_front, EV_dive, handsCOWER, Getup, Getup_front); NULL for FWD, BACK and any role
 * out of range. */
const char *g3pf_role_clip(int role);

/* The candidates for FWD (the ped ends face down) and BACK (face up), in order of preference. */
extern const char *const g3pf_fwd_cand[];
extern const int g3pf_fwd_ncand;
extern const char *const g3pf_back_cand[];
extern const int g3pf_back_ncand;

/* Which way up a ped ends clip a: +1 face up, -1 face down, 0 neither (upright, on a side). The chest direction is
 * taken in the stand clip's first pose (d = R_stand(Smid)^T * (0,1,0), the root when there is no Smid), turned by
 * Smid's rotation at the end of a (held, root x and y dropped); the z of that vector: above 0.5 up, below -0.5
 * down. 0 for a NULL model or clip. */
int g3pf_end_facing(const g3p_model_t *m, const g3p_anim_t *stand, const g3p_anim_t *a);

/* The first non-NULL candidate whose end facing is want (+1 or -1); NULL if none (NULL entries are skipped). */
const g3p_anim_t *g3pf_pick(const g3p_model_t *m, const g3p_anim_t *stand, int want, const g3p_anim_t *const cand[],
                            int n);

#define G3PF_FALL_TICKS 11              /* a fall (states 15, 16 and the lying ones after a run-over) lasts this many game ticks */
#define G3PF_GETUP_S 0.5f               /* the get-up plays over this many seconds, on the game's clock */

typedef struct {
    int st;                             /* the ped's state */
    int f;                              /* its animation frame */
    int tk;                             /* the Char's ticks (+0x70): in the frame for states 8 and 12, in the whole fall
                                           for 15, 16 and the lying ones */
    int per;                            /* ticks per frame (0: none) */
    uint32_t flags;
    int psub;                           /* the sub-state (26: burning; 15: run over) */
    int prev_role;                      /* the last fall role played (-1 none) */
    int prev_done;                      /* it reached its end (phase >= 0.99) */
    int slot_new;                       /* the ped was not seen before this frame */
} g3pf_in_t;

typedef struct {
    int role;                           /* G3PF_* */
    float phase;                        /* 0..1; < 0 with G3P_LOOP: plays on the game's clock */
    int mode;                           /* G3P_HOLD, or G3P_LOOP for the cowering */
} g3pf_out_t;

enum { G3PF_NOT_MINE = 0, G3PF_DRAW = 1, G3PF_HOLD_LAST = 2 };
/* G3PF_DRAW: out says what to play (the root is always G3P_ROOT_DROP_XY). G3PF_HOLD_LAST: the ped keeps its last 3D
 * pose. G3PF_NOT_MINE: another part draws this state (out is set to role -1). */
int g3pf_action(const g3pf_in_t *in, g3pf_out_t *out);

/* pst == 9 (dead) and hp == 0; a ped removed off the area is 9 with hp > 0. */
int g3pf_dead(int pst, int hp);

/* The get-up clip for a ped that lay with facing (g3pf_end_facing): Getup_front for face down, else Getup. */
int g3pf_getup_role(int facing);

/* The lying and dead states: 10, 13, 14, 19, 20 and 21. */
int g3pf_lying(int st);

/* Part B's memory of a ped between frames (the drawing keeps it packed in its animation slot's user[1]; a slot reset
 * zeroes it, which unpacks as no memory). */
typedef struct {
    int role;                           /* the last fall role played (G3PF_*, the get-up included), -1 none */
    int done;                           /* it reached its end: G3P_HOLD at phase >= 0.99 */
    int lay;                            /* the ped ended it on the ground: a lying state, or a fall role but the
                                           cowering and the get-ups played to its end */
    int facing;                         /* the role's end facing for the ped's model (g3pf_end_facing): -1, 0, +1 */
} g3pf_mem_t;

uint32_t g3pf_mem_pack(const g3pf_mem_t *m);    /* 0 for a NULL m or role -1 */
g3pf_mem_t g3pf_mem_unpack(uint32_t u);         /* 0: role -1, the rest 0 */
/* The memory after a fall drawn in state st: g3pf_action's out, and facing, the end facing of out's role. */
g3pf_mem_t g3pf_mem_after(int st, const g3pf_out_t *out, int facing);

/* What locomotion draws for a ped with memory mem; same: the slot's last action is mem's role's clip (its action key),
 * age: that action's age, seconds. G3PF_UP_GOING: the get-up mem names goes on (age under G3PF_GETUP_S);
 * G3PF_UP_START: the ped lay, so g3pf_getup_role(mem->facing) starts; G3PF_UP_NONE: locomotion. */
enum { G3PF_UP_NONE = 0, G3PF_UP_START = 1, G3PF_UP_GOING = 2 };
int g3pf_getup_next(const g3pf_mem_t *mem, int same, float age);

/* in's prev_role and prev_done from the memory mem (same: as g3pf_getup_next's): the role only while the slot's last
 * action is its clip and the ped ended it on the ground (mem->lay): a lying state that follows an upright end (a get-up
 * just played, the cowering) falls from the ped's ticks, never holds that standing end. jacked: Part A's car_jackedLHS was the last thing drawn; in a lying state that counts as KNOCK
 * ended (Ruling B1). */
void g3pf_in_prev(g3pf_in_t *in, const g3pf_mem_t *mem, int same, int jacked);

#endif
