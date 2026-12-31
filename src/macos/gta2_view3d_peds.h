/*
 * gta2_view3d_peds.h - GTA2 in 3D: the people drawn with the user's own GTA
 * III ped models and animations (the cache tools/gta3_xbox_peds.py writes
 * from their GTA III Xbox disc, read by gta2_peds3d.c), in place of the
 * upright sprites of mode A.
 *
 * The option is F10's "3D people" and gta2-macos.ini's [game]
 * peds3d=gta3|sprites (default gta3) with [game] peds3d_dir=PATH (default
 * gta3-peds/ beside the ini; a relative path is taken from the ini's folder);
 * gta_menu.c owns them. The table GTA2 ped -> GTA III model
 * (gta2-gta3-peds.txt) and the animation groups (gta3-ped-animgroups.txt) are
 * read from that folder if it has them, else beside the ini (CMake copies
 * both from config/ there).
 *
 * Stage 1 of the spec (2026-12-10-gta2-3d-peds-gta3-design.md): a ped is a
 * model only while it walks, runs or stands (V3D_PED_GATE), is not hidden and
 * not in a car, and the table gives it a model; the clip (idle, walk, run)
 * comes from its speed over the ground, measured between the game's ticks.
 * Any other ped keeps its sprite, counted by state in the 5 s line. With the
 * option off, no folder or a broken one, every ped is the sprite and
 * "[3d] peds: ..." says why once.
 *
 * Stage 2 (2026-12-11-gta2-3d-peds2-gta3-design.md), Part A, the cars: every
 * ped is drawn through the action layer (g3p_act_*), so a change of what it
 * does fades its pose and place over 0.15 s. Locomotion is states 0, 1, 2 and
 * 5. A ped working a car's door (states 6, 7, 9) plays GTA III's open, get-in,
 * pull-out, get-out and close clips, phased by the game, anchored to the GTA
 * III car when "3D cars" draws it with that door and seat, else at the CARI
 * door point (decision 6); the driver thrown out (state 8 after a seat) plays
 * car_jackedLHS; the driver and up to 3 passengers sit in a GTA III car
 * (gta2_view3d_peds_seated), at the car's scale (decisions 3, 5, 9). A clip
 * the cache lacks keeps its state's sprite, said once and counted.
 *
 * Part B, the falls (gta2_peds3d_fall.h): knocked down (8 but the jacked),
 * diving or burning (12), falling forward or back (15, 16), lying and dead
 * (10, 13, 14, 19, 20, 21) play GTA III's KD_front, EV_dive, handsCOWER and
 * the model's own forward and backward falls (chosen by how each ends, face
 * down or up), phased by the game and held at the end, the root's x and y
 * dropped: a body lies at GTA2's place, at the height of the clip's root
 * (decision 10). Dead is ped+0x278 == 9 with hp 0, not the state. A ped that
 * lay plays Getup or Getup_front before it walks again (GTA2 has no get-up
 * state). Every other state (11, 17, 18, 6, 7 or 9 off a car, outside 0..21)
 * holds the last 3D pose (decision 2), or with none keeps the sprite; both
 * are counted by state.
 *
 * Part C, combat (gta2_peds3d_arms.h): an armed ped (0x800 in states 0, 1, 2,
 * and state 3) walks, runs and stands with GTA III's armed clips (idle_armed,
 * run_1armed, run_armed, the rocket's) and, the gun out, loops its weapon's
 * clip from data/weapon.dat on the upper body (aiming and firing are one
 * drawing); state 4 punches (FIGHTpunch standing, FIGHTppunch on the upper
 * body moving) or throws a molotov or grenade (WEAPON_throw), phased by the
 * game. The weapon is the GTA III model in the right hand (SRhand), from the
 * cars' cache, which "3D people" opens too; one not drawn (no cars cache, an
 * old one, a name not in it, no SRhand, one the GPU could not make, a GTA2
 * type with no GTA III model) is said once by reason and counted, and the ped
 * is drawn with its clips. Every
 * state is now drawn, held at the last 3D pose, or counted.
 *
 * The shots (gta2_shots3d.h, 6b): a weapon drawn in a hand notes its muzzle
 * for the frame (gta2_view3d_peds_muzzle): its "muzzle" point (the cars
 * converter writes it: data/weapon.dat's fire offset, else the box's far end)
 * through the matrix it was drawn with. The effects centre GTA III's muzzle
 * flash there.
 *
 * Only what is drawn changes: the game's memory is read, never written.
 */
#ifndef GTA2_VIEW3D_PEDS_H
#define GTA2_VIEW3D_PEDS_H

#include <stdint.h>

/* The animation states ([owner+0x6C], 0..21: the jump table at 0x004992BC of
 * the picker sub_00497DF0) a ped may be drawn as a GTA III model in: walk,
 * run and stand, each confirmed with GTA2_3D_CHECK=peds (Task 3: wil, ste,
 * bil, walking, driving, shooting with the police after the player) against
 * its speed and the frames sub_00497DF0 picks for it:
 *  - 0 walk: frames 0..7 (0x25.. with a weapon); 0.47 blocks/s (1/64 block a
 *    tick), some 0.94; upright, legs apart, in the ped sheet.
 *  - 1 run: frames 8..15 (0x2D.. with a weapon); 1.875 blocks/s (1/16 block a
 *    tick), cops after the player 1.4..1.9; also 0 against a wall.
 *  - 2 stand: frames 0x35..0x38, 0x8B with a weapon (ped+0x21C & 0x800); still.
 *  - 5: the people stage 2 trace (.superpowers/sdd/peds2-research/trace-findings.md, medium confidence) shows a
 *    one-shot hop between running and a stop (the player's run up to a car door passes through it); drawn by speed
 *    as 0..2 (the plan's decision 8).
 * Out (other branches of gta2_view3d_peds_draw): 3 (never seen; armed, Part C's, else the last 3D pose) and 4 (frames
 * 0x73..0x82: the hand attack, a punch or a throw: Part C's combat, phased by the game); 6 (getting into a car), 7,
 * 8 and 9 (thrown, getting out): Part A's; 8, 10, 12..16 (falling, lying 0x48) and 19..21 (dead, 0x9B..0x9D): Part
 * B's; 11, 17, 18 (noted by Part A first) and a state outside 0..21: the last 3D pose. */
#define V3D_PED_STATES 22
static inline int v3d_ped_gate(int state) {
    static const uint8_t gate[V3D_PED_STATES] = { 1, 1, 1, 0, 0, 1 };
    return state >= 0 && state < V3D_PED_STATES && gate[state];
}

/* A person's size: GTA III units to blocks, one scale for everyone, so that
 * people and cars keep GTA III's proportion. The median of the GTA III car
 * models' fit (g3c_fit's uniform scale, blocks a GTA III unit, the table's
 * scale applied) over the 31 models drawn in wil, ste and bil with
 * GTA2_3D_CHECK=peds (Task 3): 0.139 (yankee) to 0.268 (mule), mean 0.190,
 * median 0.1888 (mafia). A GTA III person (1.8 units) is 0.34 blocks. */
#define V3D_PED_BLOCKS_PER_UNIT 0.1888f

/* The clip from the speed over the ground (blocks/s, eased between ticks):
 * idle under V3D_PED_WALK_MIN, walk under V3D_PED_RUN_MIN, else run. Task 3
 * measured walkers at 0.47 blocks/s (1/64 block a tick; 0.94 in 15% of
 * ticks) and runners at 1.875 (1/16 block a tick; cops 1.4..1.9), standing
 * peds at 0 (98% of their ticks): the thresholds sit between. Going down a
 * clip waits until the speed is V3D_PED_HYST under its threshold. */
#define V3D_PED_WALK_MIN 0.25f
#define V3D_PED_RUN_MIN 1.2f
#define V3D_PED_HYST 0.15f

/* A seated ped's waist above the car model's seat point (GTA III units, the car model's z): 0 until Task 7 tunes it
 * with captures (the spec leaves the seat-to-waist offset to the builder). CAR_sit's root is at its origin (0, 0, 0
 * in the converted cache) and CAR_getin_*'s last root lands on the seat (g3pc_anchor), so 0 already sits the waist on
 * the model's seat point. */
#define V3D_SEAT_LIFT 0.0f

/* A ped as mode A captured it this frame. */
typedef struct {
    uint32_t ped;            /* the ped (guest pointer, [[sprite+8]+0x7C]); its animation is keyed by it */
    int remap, set;          /* its clothes' remap (byte ped+0x244, 255 none) and sprite set (ped+0x26C: 0 civilian,
                                1 player and gangs, 2 police): the table's key */
    int is_player;           /* the ped at player+0x2C4 */
    int state;               /* its animation state [owner+0x6C] */
    uint32_t flags;          /* ped+0x21C: 0x2000000 hidden, 0x1000000 burning, 0x800 armed */
    int in_car;              /* ped+0x16C is not 0 */
    float pos[3];            /* where it is drawn (blocks): the sprite's place, which --fps blends between ticks */
    float tick_pos[3];       /* ped+0x1AC..0x1B4, the place of the last tick: its speed is measured on it */
    float heading;           /* radians, 0 north, clockwise (the sprite's own angle, blended by --fps; v3d_heading_of_ang16) */
    float shade[3];          /* the game's light of its sprite (the vertex colour) */
    float alpha;             /* 1, or less while it fades out at the view's edge */
    /* Stage 2 (ped_read and ped_stage2 in gta2_view3d.m; peds2.md 1.1, 1.3, 4). All checked reads, nothing written;
     * with ped 0 none of these is read (-1s, car 0). */
    int frame, ticks, per;   /* the Char's bytes +0x68 (the frame in the cycle), +0x70 (the ticks into it) and +0x71 (the
                                ticks a frame lasts), as sub_00497DF0 reads them (compared at 0x00499061); -1 unread */
    int event, sub;          /* the Char's +0x0C and +0x10; -1 unread */
    uint32_t car;            /* the car whose door it works: ped+0x154; when that is 0 and the state is 6, 7 or 9, the
                                frame's car sprite whose door user car+0x14+16i is this ped (a cop's jack); 0 none */
    int door;                /* that door's GTA2 index: the byte ped+0x24C, or the i above; -1 none */
    int pst, psub;           /* ped+0x278 and ped+0x27C; -1 unread */
    int hp;                  /* the word ped+0x216 (signed); -1 unread */
    int w238, w240;          /* ped+0x238, ped+0x240; -1 unread */
    int weapon;              /* the type [w+0x1C] of the weapon sub_00434D70 would give, read without calling it (it writes):
                                -1 none, -2 in a car (the car's own), -3 not readable */
    float car_pos[3];        /* car's place (blocks), from its sprite [car+0x50]+0x14 (Q14), as place_of_sprite reads it,
                                at the ped's own z (ped+0x1B4) */
    float car_heading;       /* ...and heading, the word [car+0x50]+0x00 through v3d_heading_of_ang16 */
    int car_ok;              /* 1: car_pos and car_heading were read */
    int8_t door_rx, door_ry; /* the door's point in the car's CARI list (sub_004BF210; px: +rx the car's left, +ry its nose) */
    int door_pt_ok;          /* 1: the list has that door */
    int ndoors;              /* the car's whole CARI door list (0..4 points; 0 unread), for g3pc_door_map's front or rear */
    int8_t doors_rx[4], doors_ry[4];
} v3d_ped_t;

/* A ped seated in a car (ped+0x16C, its Char freed), for the seated draw: the driver (car+0x54) or a passenger (a
 * pool ped with +0x16C the car that is not its driver; seated_of_car in gta2_view3d.m). */
typedef struct {
    uint32_t ped, car, key;  /* key: its animation slot's, g3pc_seated_key (a shared driver keyed by the car) */
    int remap, set, is_player;   /* as v3d_ped_t's */
    int seat, pref_door;     /* the seat it takes in the car's terms (G3PC_SEAT_*: DRIVER for the driver, a passenger's
                                from g3pc_passenger_seats; the car's pose flip turns it into the model's), or
                                V3D_SEAT_NONE / V3D_SEAT_PAST; and its door byte ped+0x24C as the preference */
    float shade[3], alpha;   /* the car's light and fade */
} v3d_seated_t;
#define V3D_SEAT_NONE (-1)   /* a passenger the model has no seat for */
#define V3D_SEAT_PAST (-2)   /* a passenger past the 3 drawn (decision 5) */

/* The frame's muzzle of ped (v3d_ped_t.ped): 1 when that ped was drawn this frame with a GTA III weapon in its hand
 * that has a muzzle point, pos that point through the weapon's drawn matrix (blocks) and dir the weapon's long axis in
 * the world (unit, g3sh_muzzle); else 0 (not drawn as a model, unarmed, its weapon not drawn, a cache without the
 * point: said once, or past V3D_MUZZLES this frame: counted). Valid from the people's draw to the next
 * gta2_view3d_peds_frame; nothing is read from the game. */
#define V3D_MUZZLES 256
int gta2_view3d_peds_muzzle(uint32_t ped, float pos[3], float dir[3]);

void gta2_view3d_peds_start(void);      /* gta2_main.c, before the game runs: the cache read if "3D people" says gta3 */
void gta2_view3d_peds_exit(void);       /* gta2_main.c's exit (any thread), as gta2_view3d_cars_exit */

#ifdef __OBJC__
#import <Metal/Metal.h>
/* Once a pass, before its people: the option followed (the cache read or
 * freed here, on the drawing thread), the frame's uniforms (U), the game's
 * time (s, standing while paused), its world tick (unwrapped, never going
 * back) and reset 1 when the level or the view began anew (the animation
 * pool emptied). 1: models may be drawn. */
int gta2_view3d_peds_frame(id<MTLRenderCommandEncoder> enc, const void *u, size_t ulen, double game_t, uint64_t tick, int reset);
/* 1: drawn with its model; 0: the caller draws the sprite (the reason counted). */
int gta2_view3d_peds_draw(id<MTLRenderCommandEncoder> enc, const v3d_ped_t *p);
/* A ped seated in a car (no sprite of its own), after the people and before any glass: 1 drawn, sitting in the GTA III
 * car gta2_view3d_cars_pose gives; 0 not (the car not a model, no seat, past 3, no model for the ped: counted). */
int gta2_view3d_peds_seated(id<MTLRenderCommandEncoder> enc, const v3d_seated_t *p);
void gta2_view3d_peds_end(void);        /* the 5 s line */
#endif

#endif
