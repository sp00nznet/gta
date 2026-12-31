/* GTA III fire for GTA2's 3D view: which GTA2 particle frames are fire, smoke
 * or explosion, and a fixed pool of draw-only engine particles (the fire and
 * smoke a burning or smoking car gives off at its model's engine point, as GTA
 * III does). Pure C: no game data, no drawing, no allocation (the pool is a
 * fixed array the caller owns). Nothing here is written to the game. */
#ifndef GTA2_FX3D_H
#define GTA2_FX3D_H

#include <stdint.h>

/* ---- the classes of a type-8 sprite's frame ------------------------------ */

/* rel = the sprite's frame less BASE (MEM16(MEM32(0x665B40)+0x8CA4), read at
 * run time; 305 in wil, ste and bil). The ranges, from the runtime log
 * (.superpowers/sdd/2026-12-10-gta2-3d-fire-wrecks-gta3/task-1-fire-log.md),
 * with the research's tolerant edges:
 *   SMOKE      0x60..0x6E  (stage-3 cars emit 0x61..0x66), and
 *              0xA3..0xAE  (the rocket's flight trail: its spawner sub_0048DFC0's
 *                           frames, 0xA4..0xA8 seen in the rocket runs; the
 *                           fx2 research, .superpowers/sdd/fx2-research/fx2.md,
 *                           which plans GTA III's smokeII for it)
 *   FIRE       0x93..0xA2  (stage-4 cars and burning wrecks emit 0x94..0xA2)
 *   EXPLOSION  0x14..0x24  (the fireballs, 0x14..0x23 seen),
 *              0x29..0x37 and 0x38..0x48 (not seen in play; kept for tolerance)
 *   RING       0x25..0x28  (the shock ring: ONE sprite per explosion, at the
 *                           car's centre; each is drawn as one GTA III explosion)
 * and, from the shots trace (.superpowers/sdd/fx2-research/shots-findings.md,
 * finding 9; exact, no margin):
 *   JET        0x49..0x58  (the flamethrower's jet: 0x4A..0x58 drawn, 12 ticks)
 *   ELECTRO    0xAF..0xBE  (the electro gun's pieces: 0xB0..0xBC seen)
 *   FLASH      0xC6..0xC8  (GTA2's muzzle flash, 3 ticks)
 *   SPARK      0x7F..0x82  (the sparks, 6 ticks: a bullet's impact and a car
 *                           scraping alike, finding 5)
 *   NONE       anything else
 * *phase = rel less its range's start, *len = the range's length (for
 * EXPLOSION, of the sub-range rel is in); both 0 for NONE; either may be NULL.
 * The other kinds are never returned: PED_FLAME is a burning ped's flames
 * (code object 0xC5, a type-4 sprite), BULLET the type-4 bullet object's
 * class, both set by the caller.
 * G3FX_KINDS counts them all (the effects' per-kind counters). */
enum { G3FX_NONE = 0, G3FX_SMOKE = 1, G3FX_FIRE = 2, G3FX_EXPLOSION = 3, G3FX_RING = 4, G3FX_PED_FLAME = 5, G3FX_JET = 6,
       G3FX_ELECTRO = 7, G3FX_FLASH = 8, G3FX_SPARK = 9, G3FX_BULLET = 10, G3FX_KINDS = 11 };
int g3fx_classify(int rel, int *phase, int *len);

/* ---- the engine particle pool -------------------------------------------- */

#define G3FX_POOL 512               /* fixed: when full, the oldest is replaced */
#define G3FX_LIFE 1.0f              /* seconds */
#define G3FX_SMOKE_RISE 0.3f        /* blocks a second, up (+z) */
#define G3FX_FIRE_RISE 0.15f
#define G3FX_SMOKE_SIZE0 0.25f      /* quad side, blocks, at birth and at death (Task 5, by eye) */
#define G3FX_SMOKE_SIZE1 0.90f
#define G3FX_FIRE_SIZE0 0.20f
#define G3FX_FIRE_SIZE1 0.45f
#define G3FX_SMOKE_ALPHA0 0.9f      /* at birth; falls linearly to 0 at death */
#define G3FX_FIRE_ALPHA0 1.0f

typedef struct {
    int kind;                       /* G3FX_SMOKE or G3FX_FIRE; G3FX_NONE when the slot is free */
    uint32_t seq;                   /* emission order: the smallest live one is the oldest */
    float origin[3];                /* where it was emitted, GTA2 blocks */
    float born;                     /* game seconds */
    /* set by g3fx_step: */
    float pos[3];                   /* origin risen */
    float t;                        /* age / life, 0..1 */
    float size, alpha;
} g3fx_particle_t;

typedef struct {
    g3fx_particle_t p[G3FX_POOL];
    uint32_t nlive;                 /* the live slots after the last emit or step */
    uint32_t replaced;              /* live particles replaced since init (for the 5 s log) */
    uint32_t seq;
} g3fx_pool_t;

void g3fx_init(g3fx_pool_t *p);     /* empty, counters 0; also to clear (a level change) */

/* Emit one particle of kind (G3FX_SMOKE or G3FX_FIRE; others are ignored) at
 * pos at game time now, in a free slot, else in place of the oldest (counted
 * in replaced). Its pos, size and alpha start at their birth values. */
void g3fx_emit(g3fx_pool_t *p, int kind, const float pos[3], float now);

/* Age every live particle to game time now: age = now - born; dead past
 * G3FX_LIFE (or if time went back); else t = age / life, pos = origin raised
 * by the kind's rise * age, size from SIZE0 to SIZE1 and alpha from ALPHA0 to
 * 0, both linear in t. Recounts nlive. */
void g3fx_step(g3fx_pool_t *p, float now);

/* Particles a second a car gives off, by its state (G3C_* of gta2_cars3d.h)
 * and kind: SMOKING 6 smoke; BURNING 10 fire and 4 smoke; WRECKED 8 fire;
 * INTACT (and any other kind or state) 0. */
int g3fx_emit_rate(int state, int kind);

#endif
