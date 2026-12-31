# GTA2 in 3D, mode B: people stage 2, Part C (combat) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With "3D people" at GTA III, an armed ped holds the GTA III weapon in its right hand (`SRhand`) whenever GTA2 shows it armed (flag 0x800). It walks, runs and stands with GTA III's armed clips. It aims and fires with the weapon's clip on the upper body, over its legs walking or standing. It punches with `FIGHTppunch`/`FIGHTpunch`, and throws molotovs and grenades with `WEAPON_throw`.

**Architecture:**
- **The combat rules** (pure C, new `gta2_peds3d_arms.{c,h}`, prefix `g3pa_`):
  - the GTA2 → GTA III weapon table, from the trace's type numbers and the disc's `data/weapon.dat`;
  - the armed clip sets;
  - the state → base, upper layer and phase rules;
  - the hand matrix.
- **The weapons' cache** stays the cars cache (base Ruling R).
  - `gta2_view3d_cars.m` opens it for "3D people" too, and gains a draw of one weapon model at a given matrix.
  - Its absence is said once and counted; it is never silent.
- **The drawing** (`gta2_view3d_peds.m`): a combat branch in Part A's dispatch, after Part B's falls, through Part A's action layer.
  - The upper clip is mixed over the base by `g3p_anim_mask(up) & g3p_subtree_mask("Smid")`.
  - The weapon is drawn at `W_ped · hand`, as a rigid part is.

**Tech Stack:** C11, Objective-C, Metal; Python 3 standard library (one test); CTest with ASan/UBSan.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-peds2-gta3-design.md`, Part C, with decisions 1, 8, 11 and 13.
- Facts: `.superpowers/sdd/peds2-research/trace-findings.md` ("Firing, by weapon" and "The weapons", with `work/peds2/hud_wpn2.png`).
- Background: `peds2.md` §2.1 (weapon.dat's clips) and §4 (the weapon read, the GTA III models, the hand).
- The Part 0 final review: `.superpowers/sdd/2026-12-11-gta2-3d-peds2-base/final-review.md`, Important 3, Minor 6 and 7, and the triage's regex test.

**What the trace changed from the spec's list** (decision 8, written here for the reviewer):
- **Firing a gun is not a state.** Pistol, machine guns, electrogun, shotgun, flamethrower and dual pistol fire in st 2 with flag 0x800.
- **State 4 is the hand attack:**
  - a fists punch (0x800 while the arm is out);
  - a molotov or grenade throw (no 0x800);
  - a cop beating a lying ped.
- **State 5 is not a punch** (it is Part A's hop).
- **0x800 is "the gun is out"**, which in GTA2 is also when it fires: one upper clip loops while it is set. Aiming and firing are one drawing.

**Depends on:**
- On main before Task 2: Part A's Task 4 (`gta2_view3d_cars.m` after its doors).
- On main before Task 3:
  - Part A's Tasks 1 (the action layer and `g3p_missing`), 3 (`v3d_ped_t.weapon`, `frame`, `ticks`, `per`) and 5 (the dispatch, `ped_submit`);
  - Part B's Task 2 (`gta2_view3d_peds.m` after its falls branch).
- Order on the shared files: A, then B, then C.
  - `gta2_view3d_peds.m`: C's Task 3 last.
  - `gta2_view3d_cars.m`: C's Task 2 after A's Task 4.
  - `CMakeLists.txt`: separate hunks, both kept.

**File ownership:**

| task | owns |
|---|---|
| 1 | `src/macos/gta2_peds3d_arms.{c,h}` (new), `tests/gta2_peds3d_arms_test.c` (new), `CMakeLists.txt` (its test target, and the source in the `gta2` list), `tests/gta3_xbox_cache_test.py` (`test_real_convert_v3` only), the texture-source text in `docs/superpowers/specs/2026-12-11-gta2-3d-peds2-gta3-design.md` (line 70), `docs/superpowers/plans/2026-12-11-gta2-3d-peds2-base.md` (lines 14 and 216) and `docs/macos.md` (the stage-2 paragraph) |
| 2 | `src/macos/gta2_view3d_cars.{h,m}` |
| 3 | `src/macos/gta2_view3d_peds.{h,m}` |
| 4, 5 | the findings and ledger, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `work/peds2/` (git-ignored) |

Task 1 may run in parallel with Part A, in its own worktree.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. Python is standard library only, run with `python3 -I`.
- **Game memory:** nothing writes to guest memory. Every new pointer chase uses the checked `guest_read`. The weapon read is Part A's (Task 3), `sub_00434D70`'s logic without calling it.
- **Replay:** `tools/compare_gta2_replay.py` reports 0 differing ticks between peds3d gta3 and sprites.
- **Other games:** GTA1 and the Londons are untouched.
- **No game files in the repo:**
  - Real conversions go only into `/private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache/` (`peds/` and `cars/`), never into `/Users/erik-martins/Desktop/recomp-new-worl/build-macos/bin`.
  - The ISO is `/Users/erik-martins/Desktop/recomp-new-worl/Grand Theft Auto III (Australia)/Grand Theft Auto III (Australia).iso`.
- **Silent runs:** every game run sets `GTA_AUDIO_MUTE=1`.
- **The slot:** builds and runs go through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`.
- **The build gate:** every target, `gta1` included, then the full ctest: `cmake --build build-macos -j 6 && ctest --test-dir build-macos --output-on-failure`, through the slot. It runs before each commit that touches C, Objective-C or CMake.
- **The owner's process rule:**
  - Per task: build, unit tests, ctest and review.
  - Game runs (captures, the replay compare, fps, leaks) happen once, in Task 5.
  - Task 4 reads an existing log only.
- **Memory:** `leaks` unchanged with the option on and off. No allocation per frame.
- **Fps** (decision 13): the part fails if wil at 1080p, on an idle machine, averages more than 10% under "sprites". The expected fix is to skip weapons beyond the fog's end.
- **The option:**
  - "3D people". With it on sprites, everything is as today.
  - The weapon model needs the cars cache, which this part opens for "3D people" too. "3D cars" on boxes does not take the weapon away.
  - Doors and seats keep Part A's rule.
- **Honesty:**
  - No stub and no false return.
  - A weapon not drawn is said once by reason and counted in the 5 s line. The reasons: no cars cache, a v1/v2 cache, a name not in it, no `SRhand`, or a GTA2 type with no GTA III match.
  - The ped is still drawn with its armed clips.
- **Values pinned by the spec:**
  - the weapon is in the right hand whenever flag 0x800 is set (decision 11);
  - the electrogun uses `colt45` and the electro-baton uses `bat` (the spec's listed swaps);
  - one-shots (punch, throw) are phased by the game (decision 1). Firing has no GTA2 phase (st 2 shows one frame), so its upper clip loops on the game's clock while 0x800 holds.
- **Weapon names:** looked up by the exact `default.ide` name. `g3c_weapon` is case-sensitive, and the converter keeps the IDE's case (`tools/gta3_xbox_cars.py:448`; final review Minor 7).
- **Addresses:** every GTA2 address is cited where it is used.
- **Commits:**
  - in English, starting "GTA3 people stage 2 for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution.

## Review Focus

1. **A weapon type with no GTA III match:**
   - the car's own weapon (−2), unreadable (−3), types ≥ 11, or the electro-baton (7, never seen) if its model is missing.
   - Expected: no model in the hand, the base clips unchanged, counted.
   - Pinned by Task 1 (`test_weapon_unknown`).
2. **Fists:** a punch with 0x800 and type −1.
   - Expected: no model; the punch clip phased by the swing's frames.
   - Pinned by Task 1 (`test_punch`).
3. **A ped model without `SRhand`.**
   - Expected: no weapon drawn, said once, counted.
   - Pinned by Task 1 (`test_hand_matrix`).
4. **"3D cars" on boxes, or a v1/v2 cars cache, with "3D people" at GTA III.**
   - Expected: the cache still opens for the weapons. With v1/v2 there are none: one line, armed clips without the model.
   - Pinned by Task 2's open rule and Task 5's honesty run.
5. **A throw (st 4 without 0x800) with a molotov or grenade.**
   - Expected: `WEAPON_throw` on the upper body, with the thrown weapon in hand. GTA2's throw frames show it, though the flag is not set (decision 8).
   - Pinned by Task 1 (`test_throw`).

---

### Task 1: The combat rules in pure C, and the weapons' texture record corrected

**Files:**
- Create `src/macos/gta2_peds3d_arms.h` and `gta2_peds3d_arms.c`. They include `gta2_peds3d.h`.
- Create `tests/gta2_peds3d_arms_test.c`.
- Modify `CMakeLists.txt`:
  - add the source to the `gta2` list;
  - add the target `gta2_peds3d_arms_test`, built from the test, `gta2_peds3d_arms.c`, `gta2_peds3d.c`, `gta2_cars3d.c` and `gta2_g3tex.c`, with ASan and UBSan;
  - add the test `gta2_peds3d_arms`.
- Modify `tests/gta3_xbox_cache_test.py`, in `test_real_convert_v3`.
- Modify the texture-source text: the spec's line 70, the base plan's lines 14 and 216, and `docs/macos.md`'s stage-2 paragraph.

**Interfaces** (produced for Task 3):
- **The armed sets:** `enum { G3PA_SET_GROUP, G3PA_SET_1ARMED, G3PA_SET_ARMED, G3PA_SET_ROCKET, G3PA_SETS };`
- `const char *g3pa_set_clip(int set, int clip)`: the set's clip for `G3P_IDLE`, `G3P_WALK`, `G3P_RUN` or `G3P_SPRINT`; NULL means the group's own.
  - 1ARMED: `idle_armed`, NULL, `run_1armed`, NULL.
  - ARMED: `idle_armed`, NULL, `run_armed`, NULL.
  - ROCKET: `idle_rocket`, `walk_rocket`, `run_rocket`, NULL.
  - GROUP: all NULL.
- **The weapon table:** `typedef struct { int type; const char *model; const char *upper; int set; int thrown; } g3pa_weapon_t;` and `const g3pa_weapon_t *g3pa_weapon(int type)`, NULL for no match.
  - The models are exact `default.ide` names. The upper clips are `data/weapon.dat`'s (peds2.md §2.1).

  | type | GTA2 (trace, HUD) | model | upper | set | thrown |
  |---|---|---|---|---|---|
  | 0 | pistol | `colt45` | `WEAPON_hgun_body` | 1ARMED | 0 |
  | 1 | machine gun | `uzi` | `WEAPON_hgun_body` | 1ARMED | 0 |
  | 2 | rocket launcher | `rocket` | `WEAPON_sniper` | ROCKET | 0 |
  | 3 | electrogun (spec swap) | `colt45` | `WEAPON_hgun_body` | 1ARMED | 0 |
  | 4 | molotov | `molotov` | `WEAPON_throw` | GROUP | 1 |
  | 5 | grenade | `grenade` | `WEAPON_throw` | GROUP | 1 |
  | 6 | shotgun | `shotgun` | `WEAPON_pump` | ARMED | 0 |
  | 7 | electro-baton (spec swap; not seen) | `bat` | `WEAPON_bat_h` | GROUP | 0 |
  | 8 | flamethrower | `flame` | `WEAPON_pump` | ARMED | 0 |
  | 9 | silenced machine gun (the HUD: an SMG with a long silencer) | `uzi` | `WEAPON_hgun_body` | 1ARMED | 0 |
  | 10 | dual pistol (right hand only) | `colt45` | `WEAPON_hgun_body` | 1ARMED | 0 |

- **The input:** `typedef struct { int st, f, tk, per; uint32_t flags; int weapon; int moving; } g3pa_in_t;` `moving` is the stage-1 clip chosen by speed, not `G3P_IDLE`.
- **The output:** `typedef struct { const char *base; float base_phase; int set; const char *upper; float up_phase; const char *model; int reason; } g3pa_out_t;`
  - `base` NULL means the locomotion of `set`.
  - A phase < 0 means it loops on the game's clock.
- `enum { G3PA_NOT_MINE = 0, G3PA_DRAW = 1 };` and `enum { G3PA_OK, G3PA_UNKNOWN_TYPE };`
- `int g3pa_action(const g3pa_in_t *in, g3pa_out_t *out)`. The rules:
  - **The swing's phase:** p = (f + clamp(tk / P, 0, 1)) / 8, with P = per > 0 ? per : 3 (the trace: st 4 runs frames 0..7 at 3 ticks a frame).
  - **st 4, types 4 and 5:** GROUP locomotion, the upper `WEAPON_throw` at p, the model of the type.
  - **st 4, any other type:** fists, or a cop beating with a pistol in its belt.
    - Moving: GROUP locomotion, with the upper `FIGHTppunch` at p.
    - Still: base `FIGHTpunch` at p, with no upper.
    - No model.
  - **st 0, 1 or 2 with 0x800, and st 3** (never seen; "stand armed", L):
    - With a table weapon that is not thrown: the weapon's set as the locomotion, its upper clip looped (−1), its model.
    - With a thrown one: GROUP locomotion, no upper, its model.
    - Type −1: NOT_MINE, OK (stage 1's locomotion).
    - Types −2, −3, 11 and above, and any other with no table row: NOT_MINE with UNKNOWN_TYPE, counted by the caller.
  - **Anything else:** NOT_MINE, OK.
- `int g3pa_hand_matrix(const g3p_model_t *m, const float world[G3P_MAX_BONES][12], float out[12])`:
  - the bone `SRhand`, case-insensitive;
  - with a rigid part on it, `g3p_rigid_matrix(world[b], part.m)`; otherwise `world[b]`;
  - −1 when there is no `SRhand`.

- [ ] **Step 1: Write the failing tests:**
  - `test_weapon_table`:
    - types 0..10 give exactly the table's rows, with the model strings compared case-sensitively;
    - −1, −2, −3, 11 and 15 give NULL.
  - `test_set_clip`: as listed above, and `G3P_SPRINT` is NULL for every set.
  - `test_punch`:
    - (4, 3, 1, 3, 0x800, −1, still): base `FIGHTpunch` at 0.41667, no upper, no model;
    - moving: base NULL, GROUP, upper `FIGHTppunch` at 0.41667;
    - per 0 counts as 3.
  - `test_throw`:
    - (4, 4, 0, 3, 0, 4, still): base NULL, GROUP, upper `WEAPON_throw` at 0.5, model `molotov`;
    - type 5 gives `grenade`.
  - `test_fire`:
    - (2, 0, 0, 0, 0x800, 0, still): 1ARMED, `WEAPON_hgun_body` at −1, `colt45`;
    - (1, ..., 0x800, 6, moving): ARMED, `WEAPON_pump`, `shotgun`;
    - type 2 gives ROCKET, `WEAPON_sniper`, `rocket`;
    - type 9 gives `uzi`; type 3 and type 10 give `colt45`;
    - (2, ..., flags 0, type 0) gives NOT_MINE;
    - (3, ..., flags 0, type 0) gives DRAW, as st 2 armed.
  - `test_weapon_unknown`:
    - st 2 with 0x800 and types −2, −3 and 11 gives NOT_MINE with UNKNOWN_TYPE;
    - type −1 gives NOT_MINE with OK.
  - `test_hand_matrix`: a synthetic model with `SRhand` at bone 5.
    - With a rigid part on it at T(0.1, 0, 0), the result is world[5] · that part matrix, within 1e-6.
    - Without the part, it is world[5].
    - With no `SRhand`, it is −1.
  - **Gated on `argv[1]` (the real peds cache) and `argv[2]` (the real cars cache):**
    - `test_real_clips`: every `upper`, `g3pa_set_clip` name, `FIGHTppunch` and `FIGHTpunch` is in the peds cache.
    - `test_real_weapons`: every table model resolves through `g3c_weapon(c, exact name)` to 1 part.
    - `test_real_hands`: every peds model has `SRhand`. It prints the ones without, if any.
  - **In `tests/gta3_xbox_cache_test.py`** (the final review's triage): `test_real_convert_v3` drops the `assertNotRegex` on the "textures not found" text. It asserts the data instead: every sub-mesh of each listed weapon has `tex != cache.NO_TEXTURE`. Every GTA III weapon material names a texture (`colt_all`, `uzi_all`, ...; peds2.md §4).
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_peds3d_arms --output-on-failure` through the slot. Expected: FAIL.
- [ ] **Step 3: Implement.** No allocation.
- [ ] **Step 4: Correct the texture source** (final review, Minor 6, and Ruling U): weapon textures come from `models/generic.txd`, then `models/misc.txd`.
  - The spec's line 70 (in Portuguese, as the spec is written).
  - The base plan's lines 14 and 216.
  - `docs/macos.md`'s stage-2 paragraph.
- [ ] **Step 5: Run**:
  - the arms test, then once by hand with the real caches as `argv[1..2]`;
  - `GTA3_XBOX_ISO=... python3 -I -m unittest tests/gta3_xbox_cache_test.py -v`;
  - then the build gate.

  Expected: PASS.
- [ ] **Step 6: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the weapons, punches and throws in pure C".

### Task 2: The weapons' cache opened for the people, and a weapon drawn at a matrix

**Files:**
- Modify `src/macos/gta2_view3d_cars.{h,m}`.

**Interfaces:**
- **The open rule** (final review, Important 3):
  - The cache opens when "3D cars", "3D fire" or "3D people" is at GTA III: `gta2_view3d_cars_start`, line 228, and `gta2_view3d_cars_frame`.
  - It closes only when none of the three wants it.
  - The retry latch takes `cars || people` as its cars option: `g3c_retry_latch(g_failed, &g_seen_cars, &g_seen_fx, want || people, fx)`.
  - With "3D cars" on boxes, the frame still returns 0 for the cars, and keeps the cache.
- **The accessor:** `const g3c_model_t *gta2_view3d_cars_weapon_model(const char *name)`. It is `g3c_weapon(&g_c, name)` when the cache is open, else NULL. `g_c` is static to this file.
- `int gta2_view3d_cars_weapons_state(void)`:
  - 0 when the cache is not open;
  - −1 when it is open but v1/v2;
  - 1 when it is v3.
- `int gta2_view3d_cars_weapon(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const char *name, const float m[12], const float shade[3], float alpha)`:
  - It draws the weapon model `name` (exact) at the model-to-world matrix `m`: 3 rows of 4, row-major, as the people's.
  - It uses the cars' light, the uniforms given (the people's frame, so it works when the cars' frame returned 0), its own `gpu_init` and `model_make`, and the solid pipeline. A see-through item is drawn at once with the blended one.
  - It returns 1 when drawn, else 0. After it, the encoder holds the cars' pipeline and buffers.

- [ ] **Step 1: Implement.** The cars draw itself is unchanged: the reviewer diffs `gta2_view3d_cars_draw`.
- [ ] **Step 2: Build gate.** Expected: PASS.
- [ ] **Step 3: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the GTA III weapons opened and drawn for the people".

### Task 3: Armed, firing, punching and throwing drawn

**Files:**
- Modify `src/macos/gta2_view3d_peds.{h,m}`, including the header comment that lists the states drawn.

**Interfaces:**
- Consumes:
  - Task 1's `g3pa_*` and Task 2's `gta2_view3d_cars_weapon*`;
  - Part A's `g3p_act_*`, `g3p_slot_locals`, `g3p_missing`, `ped_submit`, the dispatch and `v3d_ped_t.weapon`;
  - Part B's branch order.
- Produces:
  - `user[2]`: Part C's per-ped memory. It holds the armed set last used, so a set change starts the action fade.
  - States 3 and 4 leave Part B's "still sprites" exception: every state is now drawn, held, or counted.
  - `#define V3D_WEAPON_FIX`: a fixed rotation applied after the hand matrix. It is the identity (re3 attaches at identity, L) until Task 5's capture says otherwise.

- [ ] **Step 1: Implement:**
  - **At `model_make`,** per model:
    - each armed set's clips, strides and durations (`g3pa_set_clip`, else the group's);
    - the upper clips' masks (`g3p_anim_mask(up) & g3p_subtree_mask(m, "Smid")`);
    - the `SRhand` lookup.
  - **The old cache:** Part C's clip names join Part A's `g3p_missing` check in `cache_open`, said once with "convert again".
  - **The combat branch**, after Part B's, using `g3pa_action`:
    - **Locomotion as the base:** `g3p_step` with the set's strides and durations, then `g3p_slot_locals` with the set's clips.
    - **A single-clip base** (`FIGHTpunch`): `g3p_locals` at `g3p_once_time(base, phase)`, `G3P_HOLD`.
    - **The upper:** `g3p_locals` mixed at w = 1 over its mask; a phase < 0 means `fmodf(act_age, duration)`.
    - **The key:** `g3p_act_key({base, upper, DROP_XY})` with the set folded in, so starting or stopping fire fades over 0.15 s.
    - **The world:** `g3p_world_matrix` at `g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, dt)`. A 0 return skips the ped, counted.
    - **The weapon:**
      - with a model, `gta2_view3d_cars_weapon(e, u, ulen, model, W_ped · hand · V3D_WEAPON_FIX, shade, alpha)`;
      - then the people's pipeline is bound again;
      - when not drawn, the reason is counted and said once: `[3d] peds: armed peds drawn without the weapon in hand: <no cars cache | a v%u cars cache, convert again | no <name> in it | <model> has no SRhand>`.
  - **The 5 s line gains:**
    - armed;
    - firing;
    - punching;
    - throwing;
    - weapons drawn;
    - weapons not drawn, by reason;
    - unknown weapon types.
- [ ] **Step 2: Build gate.**
  - Expected: PASS.
  - The reviewer checks:
    - no allocation in the draw;
    - "3D people" on sprites calls nothing new;
    - every weapon not drawn is counted.
- [ ] **Step 3: Commit:** "GTA3 people stage 2 for GTA2's 3D view: guns in hand, aiming, firing, punching and throwing".

### Task 4: The owner's live log, when it exists

**Files:**
- Modify (only if the log shows a difference):
  - `src/macos/gta2_peds3d_arms.c` and `tests/gta2_peds3d_arms_test.c`;
  - `.superpowers/sdd/peds2-research/trace-findings.md` (git-ignored).

- [ ] **Step 1: Look for the log.** `ls /Users/erik-martins/Desktop/recomp-new-worl/work/peds2/live*/run.log`.
  - If there is none: write "live log not yet: NPC fire and the squads' weapons from the scripted runs only" in the ledger, and go to Task 5. This does not block anything.
- [ ] **Step 2: Tabulate.** From `work/peds2`: `python3 -I tab2.py live*/run.log --only weapons`, `--only who` and `--only ped`. Check:
  - whether NPCs that fire (cops, and SWAT, FBI and the army if they came) carry 0x800 while firing, in st 2 or st 0/1;
  - every NPC weapon type seen has a table row;
  - type 7 (the electro-baton), if seen, against the HUD.
- [ ] **Step 3: Apply only what the log shows** (decision 8): a missing row, or a firing state other than 2 with 0x800. Update the table and `test_weapon_table` and `test_fire`, and add the rows to `trace-findings.md`.
- [ ] **Step 4: Build gate** if anything changed. Commit: "GTA3 people stage 2 for GTA2's 3D view: the weapons checked against the owner's session".

### Task 5: The game runs, tuned, measured and written up

**Files:**
- Modify:
  - `src/macos/gta2_view3d_peds.m` (`V3D_WEAPON_FIX`), only if tuned;
  - `docs/macos.md`, `docs/gta2-remaster-audit.md` (a dated section in Portuguese) and `docs/PROGRESS.md`;
  - `work/peds2/trace.sh` (git-ignored): the env `X`, if Part A's Task 7 did not add it.

**Settings used below:**
- `S=/private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache`;
- `X="--peds3d gta3 --peds3d-dir $S/peds --cars3d gta3 --cars3d-dir $S/cars"`;
- every run goes through the slot as `WT=<this worktree> X=... zsh work/peds2/trace.sh MODE NAME SECS`.

- [ ] **Step 1: Captures** into `work/peds2/C-*/`. Check them by eye:
  - **`weapons` (C-wpn, 160 s):**
    - each of the 11 switches (wpn2's HUD ticks 70..382): the weapon in the right hand, the right model;
    - firing each one, with the upper clip over the standing legs;
    - the molotov and grenade throws;
    - adjust `V3D_WEAPON_FIX` by eye if the gun points wrong, and record the value.
  - **`copjack` (C-cop, 140 s):** the cop's punches (1105..1121).
  - **The first route of `weapons` (wpn1's 330..414):** the fists' punches, walking and still.
- [ ] **Step 2: Honesty.**
  - One `weapons` run with `--cars3d boxes` (C-box). Expected: the weapons still in hand.
  - One with a v2 cars cache, made by `python3 -I tools/gta3_xbox_cars.py fixture-v2` into the scratch folder. Expected: one "convert again" line, and armed clips without models.
- [ ] **Step 3: The replay compare.** Run `weapons` with `--peds3d gta3` and with `--peds3d sprites`, then `python3 tools/compare_gta2_replay.py C-wpn-spr C-wpn`.
  - Expected: 0 differing ticks.
- [ ] **Step 4: Leaks.** Run `leaks <pid>` at 100 s in a 130 s `weapons` run, with gta3 and with sprites.
  - Expected: the same count. The system's known XPC nodes are named.
- [ ] **Step 5: Fps.** In wil, at 1920x1080 and 3840x2160, with `--fps 120`:
  - 3 alternating runs of gta3 against sprites, on an idle machine;
  - the mean of the audit report's `fps_windows`, with the first window dropped.
  - Expected at 1080p: the mean with gta3 is at least 90% of the sprites' mean.
  - If it is not: do not draw weapons beyond the fog's end (decision 13), then measure again.
- [ ] **Step 6: Docs.**
  - **`docs/macos.md`:**
    - the weapon table with its swaps: electrogun → `colt45`, electro-baton → `bat`, silenced machine gun → `uzi`, dual pistol → one `colt45`;
    - that weapons come from the cars cache, with textures from `generic.txd` then `misc.txd`, and that the cache opens for "3D people" too;
    - the limits:
      - aiming and firing are one drawing;
      - no muzzle flash, which is the "shots, blood and sparks" item.
  - **The audit doc:** the measurements.
  - **`PROGRESS.md`.**
- [ ] **Step 7: Build gate,** then commit: "GTA3 people stage 2 for GTA2's 3D view: the combat part checked in the game, measured and written up".
