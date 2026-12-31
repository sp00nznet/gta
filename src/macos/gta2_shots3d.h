/* GTA3 shots for GTA2's 3D view: what is new and testable in drawing GTA2's
 * weapon particles with GTA III's textures (the flamethrower's jet, the
 * electro gun's pieces, the bullet's tracer, the sparks and the impact puff;
 * the flash, its owner and the weapon's muzzle). Pure C: no game data, no drawing, no allocation. Nothing here
 * is written to the game. The facts are the shots trace's
 * (.superpowers/sdd/fx2-research/shots-findings.md). */
#ifndef GTA2_SHOTS3D_H
#define GTA2_SHOTS3D_H

#include <stdint.h>

/* ---- a sprite's axis --------------------------------------------------- */

/* The axis of a sprite the game draws along its angle, from its four corners
 * (gta2_view3d.m's v3d_sprite_t corner[]: [[spr+4]+0x0C..] in blocks, corner
 * 0 the image's top-left, then round). V3D_FX_AXIS (shots-findings 3): the
 * edge corner 0 -> corner 3 (the image's left edge) is the long side and
 * points forward along the sprite's angle word, for the flash, the jet, the
 * bullet and (one life traced only: M) the electro gun's pieces.
 * axis = that edge as a unit vector in xy, z 0; len its length; wid the
 * other side's (corner 0 -> corner 1). Returns 0, or -1 when the 0 -> 3 edge
 * is degenerate (shorter than 1e-6 block): axis is then (1, 0, 0) and len 0
 * (wid is still the other side's). */
int g3sh_axis(const float corner[4][3], float axis[3], float *len, float *wid);

/* ---- a ribbon ------------------------------------------------------------- */

/* A strip of the given width from a to b, turned to face the eye as far as it
 * can: out = a-s, a+s, b+s, b-s with s = normalize((b - a) x (eye - mid)) *
 * width/2 (mid = (a + b) / 2), so out[0] is the image's top-left, round to
 * out[3] its bottom-left (the image's v runs from a to b).
 * Seen end-on or of no length (that cross product under 1e-6, or a = b), it
 * is a square of side width facing the eye, centred at mid: mid -s -t, mid
 * +s -t, mid +s +t, mid -s +t with s = right * width/2 and t square to right
 * and the view (normalize(right x (eye - mid)) * width/2; a fixed axis square
 * to right when the eye is at mid). Always finite for finite input. */
void g3sh_ribbon(const float a[3], const float b[3], float width, const float eye[3], const float right[3],
                 float out[4][3]);

/* ---- an electro gun's piece -------------------------------------------- */

#define G3SH_LIFT 0.01f             /* block: off the street, as the shadows (gta2_view3d.m) */

/* The ends of an electro piece's ribbon (g3sh_ribbon, width wid): along its
 * axis (g3sh_axis), len long, centred at its place pos lifted by wid/2 +
 * G3SH_LIFT (Ruling S19). pos is the sprite's z, the street it stands on:
 * the ribbon, turned to the eye, reaches wid/2 either side of its line, so
 * from any eye it stays above the street, inside the upright card the 3D
 * view draws from pos for the game's sprite. */
void g3sh_electro_ends(const float pos[3], const float axis[3], float len, float wid, float a[3], float b[3]);

/* ---- a frame's colour ----------------------------------------------------- */

/* The mean colour (0..1) of the texels of the w x h rect at (x0, y0) of an
 * image of row stride `stride` (argb: 0xAARRGGBB; keyed: nonzero where the
 * colour key cuts, may be NULL) that show as the atlas copy shows them: not
 * keyed, alpha at least half (0x80). Returns how many; 0 leaves rgb untouched. */
int g3sh_mean_rgb(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h, float rgb[3]);

/* ---- the bullets in flight and their sparks ------------------------------- */

/* A bullet in flight is a type 4 code object of one of these kinds ([obj+0x18],
 * read by gta2_view3d.m's obj_read), 0.1875 block a tick, straight; the
 * silenced machine gun and the dual pistol use them too (shots-findings 2). */
#define G3SH_KIND_MG 254
#define G3SH_KIND_PISTOL 265
int g3sh_bullet_kind(int obj_kind);          /* 1 for those two kinds, else 0 */

/* By eye, the ribbons' widths (block): the tracer within the spec's 0.03..0.06,
 * a spark's trail thinner. */
#define G3SH_BULLET_W 0.045f
#define G3SH_SPARK_W 0.02f

/* The table of the particles followed by their sprite's address (shots-findings
 * 4: one sprite keeps one particle for its life, its rel never going back; an
 * address is reused at once, across kinds, restarting at its new kind's birth).
 * Fixed: G3SH_TRACK slots, a slot freed when unseen more than G3SH_STALE ticks. */
#define G3SH_TRACK 1024
#define G3SH_STALE 3                /* world ticks */
/* The bullets' ends (shots-findings 5: a bullet's sparks start where it was last seen 0..2 ticks before, and its
 * sprite is often taken by a spark at once, so its slot is reborn): a ring of the last G3SH_ENDS. */
#define G3SH_ENDS 64
#define G3SH_END_TICKS 2            /* world ticks */
typedef struct { float pos[3]; uint32_t tick; } g3sh_end_t;   /* a bullet's last place and the tick it was seen there */
typedef struct {
    uint32_t addr, tick0, tick;     /* the sprite's address; the tick it was born and the one it was last seen */
    int cls, rel;                   /* its G3FX_* class and rel (-1 a bullet) */
    float pos[3], motion[3];        /* its place at tick's first sighting; the move from the sighting before (has_motion) */
    uint8_t used, has_motion;
} g3sh_slot_t;
typedef struct {
    g3sh_slot_t s[G3SH_TRACK];
    uint32_t replaced;              /* slots taken from a live particle (the table full) since init: the 5 s line */
    g3sh_end_t ends[G3SH_ENDS];     /* the bullets' ends, at ends[nends % G3SH_ENDS] the next */
    uint32_t nends;                 /* how many were pushed since init */
} g3sh_track_t;

void g3sh_track_init(g3sh_track_t *t);       /* empty, no ends, counters 0; also the effects' reset */

/* A sighting of the sprite at addr, of class cls (G3FX_*) and rel (-1 for a
 * bullet), at pos in world tick `tick`. *born is 1 when it is a new particle:
 * the address not held, its class changed, its rel went back (rel < the
 * slot's), or last seen more than G3SH_STALE ticks ago; a newborn has tick0 =
 * tick, its pos, and has_motion 0. Else, on a later tick, motion = pos less
 * the place noted at its last tick's first sighting, has_motion 1, and the
 * place, rel and tick become this sighting's; a further sighting in the same
 * tick changes nothing. When every slot is live, the one least recently seen
 * (the first such on a tie) is replaced and counted in replaced. A bullet's
 * slot reborn as anything, or replaced, first pushes the bullet's end (its
 * place and tick) into ends. Never NULL. */
const g3sh_slot_t *g3sh_track_note(g3sh_track_t *t, uint32_t addr, int cls, int rel, const float pos[3], uint32_t tick, int *born);

/* Frees the slots unseen for more than G3SH_STALE ticks (or seen "after"
 * tick: time went back). */
void g3sh_track_age(g3sh_track_t *t, uint32_t tick);

/* 1 when a bullet was last seen at a tick in [tick - G3SH_END_TICKS, tick],
 * within `within` of p in xy: a live bullet's slot (its place at its last
 * tick) or one of the ends. Else 0. */
int g3sh_track_bullet_end(const g3sh_track_t *t, const float p[3], float within, uint32_t tick);

/* ---- the impact puff ------------------------------------------------------ */

/* Single-link groups of the n points p: two points closer than `within`
 * (block, in 3D) are in one group, and so on through the chain. group[i] is
 * the index of its group's first point. Returns the number of groups. */
int g3sh_groups(const float (*p)[3], int n, float within, int group[]);

/* A bullet's impact: the sparks born in one frame grouped (g3sh_groups) this
 * near, a puff for each group that starts at a bullet's end (car scrapes
 * have the same sparks and no bullet: no puff). */
#define G3SH_PUFF_NEAR 0.25f        /* block */

/* GTA III's bullethitsmoke puff, a fixed pool aged by the effects' time. By eye: */
#define G3SH_PUFFS 64
#define G3SH_PUFF_LIFE 0.5f         /* s */
#define G3SH_PUFF_SIZE0 0.25f       /* block: the side at birth... */
#define G3SH_PUFF_SIZE1 0.6f        /* ...and at its life's end, linear between */
#define G3SH_PUFF_ALPHA0 0.7f       /* at birth, linear down to 0 */
typedef struct {
    float pos[3], born, t, size, alpha; /* its place, the time it was emitted, t = its age / life, its side and alpha */
    uint32_t seq;                   /* its order of emission (from 1) */
    uint8_t live;
} g3sh_puff_t;
typedef struct {
    g3sh_puff_t p[G3SH_PUFFS];
    uint32_t nlive, replaced, seq;  /* the live puffs; the live ones replaced (the pool full) since init; the last seq */
} g3sh_puffs_t;

void g3sh_puffs_init(g3sh_puffs_t *q);       /* empty, counters 0 */
/* A puff at pos, born at `now`: t 0, SIZE0, ALPHA0. When every one is live,
 * the oldest (the lowest seq) gives way, counted in replaced. */
void g3sh_puff_emit(g3sh_puffs_t *q, const float pos[3], float now);
/* Each live puff at `now`: t = (now - born) / G3SH_PUFF_LIFE, size SIZE0 to
 * SIZE1 and alpha ALPHA0 to 0, linear in t; dead past t 1 or when time went
 * back (now before born). The same now twice changes nothing. */
void g3sh_puffs_step(g3sh_puffs_t *q, float now);

/* ---- the muzzle flash ------------------------------------------------------ */

/* GTA2's flash sprite (0xC6..0xC8) lives 3 ticks; GTA III's gunflash is drawn on the first only (the particle's tracker
 * slot, tick0) and GTA2's is hidden on all three. The picture, 0..3 (gunflash1..4), is a hash of the sprite's address
 * and its first tick (the same life, the same picture). */
int g3sh_flash_pick(uint32_t addr, uint32_t tick0);
#define G3SH_FLASH_SIZE 0.25f       /* block: the side of its camera-facing quad, by eye */

/* The world ticks the effects drew (a sprite of theirs seen on it): a ring of the last G3SH_SEEN, a tick noted once. */
#define G3SH_SEEN 3
typedef struct { uint32_t t[G3SH_SEEN]; uint32_t n; } g3sh_seen_t;   /* t[(n - 1) % G3SH_SEEN] the last; n noted since init */
void g3sh_seen_init(g3sh_seen_t *s);                /* none; also the effects' reset */
void g3sh_seen_note(g3sh_seen_t *s, uint32_t tick); /* the same tick as the last again changes nothing */
int g3sh_seen_has(const g3sh_seen_t *s, uint32_t tick);
/* 1 when a flash sighting draws GTA III's flash: on its life's first tick seen (tick == the slot's tick0), unless one of
 * the life's earlier ticks (tick - phase .. tick - 1; phase its frame in 0xC6..0xC8, 0..2) was drawn: the life was
 * there and handled then, and this is a slot the full table took from it, reborn. So a replaced live flash draws no
 * second flash, and a life whose 0xC6 tick the draw missed (a gap of ticks, Ruling S20) still draws once, late. */
int g3sh_flash_first(int phase, uint32_t tick, uint32_t tick0, const g3sh_seen_t *seen);

/* The flash's owner (shots-findings 1: the flash stands G3SH_FLASH_AHEAD in front of its shooter along the sprite's
 * axis, 177 of 177 lives): the people drawn as GTA III models this frame, by their ped and place (blocks). */
typedef struct { uint32_t ped; float pos[3]; } g3sh_ped_t;
#define G3SH_FLASH_AHEAD 0.304f     /* block: the flash in front of its shooter (shots-findings 1, 177 of 177 lives) */
#define G3SH_OWNER_TOL 0.1f         /* block: more than a running ped's 1/16 block a tick (gta2_view3d_peds.h) */
/* The index of the ped of p[0..n) nearest in xy to flash - G3SH_FLASH_AHEAD * axis (axis: the flash sprite's,
 * g3sh_axis), if it is within G3SH_OWNER_TOL of it (the first on a tie); else -1. */
int g3sh_flash_owner(const g3sh_ped_t *p, int n, const float flash[3], const float axis[3]);

/* A GTA III weapon's muzzle in the world: m its model-to-world matrix as drawn (3 rows of 4, row-major: the people's
 * W_ped * hand * V3D_WEAPON_FIX), muzzle its "muzzle" point (model space), lo..hi its box. pos = m * muzzle; dir the
 * box's longest side (the first on a tie) toward its far end (the end farther from the origin, the hand; the positive
 * one on a tie: the converter's rule) through m's rotation, unit. 0, or -1 when that axis has no length in the world
 * (pos is still set, dir left as it was). The muzzle is taken through the drawn m, so it follows the drawn barrel
 * whatever V3D_WEAPON_FIX is (no inverse). dir is the box's, not the fire offset's: they differ for the rocket launcher
 * (box long in z, offset along x); nothing draws with it yet. */
int g3sh_muzzle(const float m[12], const float muzzle[3], const float lo[3], const float hi[3], float pos[3], float dir[3]);

/* ---- the textures ------------------------------------------------------- */

/* The shot textures the cars converter keeps by name in textures.bin, from
 * particle.txd (tools/gta3_xbox_cars.py SHOT_TEXTURES): all added (BC1) but
 * bullethitsmoke, see-through (BC3). */
enum { G3SH_GUNFLASH1, G3SH_GUNFLASH2, G3SH_GUNFLASH3, G3SH_GUNFLASH4, G3SH_STREEK, G3SH_WHITE, G3SH_CORONASTAR, G3SH_SMOKE,
       G3SH_TEXS };
extern const char *const g3sh_tex_name[G3SH_TEXS];

/* 1 when a G3FX_* kind (gta2_fx3d.h) can be drawn from these texture indices
 * (-1 absent): JET always (it uses the fx cache's flame role); ELECTRO needs
 * STREEK and CORONASTAR; BULLET STREEK; SPARK STREEK and WHITE; FLASH all
 * four GUNFLASH. Any other kind: 0. */
int g3sh_have(const int tex[G3SH_TEXS], int kind);

#endif
