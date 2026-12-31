# GTA2 in 3D, mode B: people stage 2, Part 0 (the base) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Lay the base that Parts A–D (cars, falls and deaths, combat, special police) are planned and built on. It has three pieces:
- a traced answer to every open question about GTA2's ped states;
- caches that hold every clip, seat, door and weapon those parts draw;
- a pose engine that can play a one-shot clip by phase, hold its last frame, layer the upper body, anchor or drop the root, and blend the scale.

**Architecture:**
- **0a, the trace.** A read-only log under `GTA2_3D_CHECK=peds2`, in `gta2_view3d.m`. Run scripts under `work/peds2/` drive the spec's decision-7 scenarios. A findings file turns the logs into the table Parts A–D are written from.
- **0b, the converters.**
  - The peds converter adds the clips listed in a data file, `tools/gta3_xbox/pedclips.txt`.
  - The cars cache goes to v3. It adds the seat and door dummies, plus a weapons role read from `models/Generic/weapons.dff` with the textures of `models/generic.txd`, then `models/misc.txd`.
  - `gta2_cars3d.c` reads v3, and still reads v1 and v2.
- **0c, the pose engine.** New pure-C functions in `gta2_peds3d.{c,h}`, beside the stage-1 ones, which do not change. Nothing new is drawn.

**Tech Stack:** Python 3 standard library; C11 and Objective-C; CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-peds2-gta3-design.md` (approved on 11 Dec 2026; Part 0 and decisions 2, 2b, 3, 5, 6, 7, 9, 10, 11, 12).
- Research, with addresses: `.superpowers/sdd/peds2-research/peds2.md`.
- The builder check: `.superpowers/sdd/peds2-research/builder-check.md`. Its answers are now the spec's decisions.
- Stage 1: `docs/superpowers/plans/2026-12-10-gta2-3d-peds-gta3.md`.

**Starts and file ownership.** The three tasks run at once, each in its own worktree. They share no file, so they merge in any order.

| task | owns (only this task edits these) |
|---|---|
| 1 (0a) | `src/macos/gta2_view3d.m`; `docs/gta2-remaster-audit.md`; `work/peds2/` (git-ignored); `.superpowers/sdd/peds2-research/trace-findings.md` (git-ignored) |
| 2 (0b) | `tools/gta3_xbox_peds.py`, `tools/gta3_xbox_cars.py`, `tools/gta3_xbox/cache.py`, `tools/gta3_xbox/pedclips.txt` (new); `tests/gta3_xbox_cache_test.py`, `tests/gta3_xbox_peds_cache_test.py`; `src/macos/gta2_cars3d.{c,h}`, `tests/gta2_cars3d_test.c`; `src/macos/gta2_view3d_cars.m` (one log line in `cache_open`); `docs/macos.md`; `CMakeLists.txt`, **only** the `gta2_cars3d` test hunk (today lines 289–303) |
| 3 (0c) | `src/macos/gta2_peds3d.{c,h}`; `tests/gta2_peds3d_test.c`. No CMake change: `gta2_peds3d_test` is already registered. |

The header changes in `gta2_cars3d.h` (Task 2) and `gta2_peds3d.h` (Task 3) only add things. `gta2_peds3d.h` includes `gta2_cars3d.h`, so both merge cleanly.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No Vulkan, MoltenVK, Wine or Rosetta. No new dependencies. Python is standard library only, run with `python3 -I`.
- **Game logic and memory:**
  - Nothing writes to guest memory, not even in the trace build or a test build.
  - The trace uses only the game's own name codes and key scripts.
  - Every pointer chase uses the checked `guest_read`.
- **Replay:** `tools/compare_gta2_replay.py` reports 0 differing ticks for any change that runs in the game. In Part 0, that is the trace on against the trace off.
- **Game-run checks:** captures, replay, fps and leaks are batched into the final task of each Part's plan. Part 0 runs only the trace.
- **Other games:** GTA1 and the Londons are untouched.
- **No game files in the repo.**
  - Fixtures are synthetic.
  - Real conversions go into `/private/tmp/claude-501/s/141904988071/scratchpad/` (`peds2-cache/peds/` and `peds2-cache/cars/`). They never go into `/Users/erik-martins/Desktop/recomp-new-worl/build-macos/bin`.
- **The option:** the same "3D people". With it on sprites, everything is as today. Part 0 changes no drawing, so stage-1 output is unchanged.
- **Honesty:**
  - No stub and no false return.
  - A value that cannot be computed is reported (−1 or a log), never invented.
  - An old cache keeps working and says once that it should be converted again.
- **Values pinned by the spec, where Part 0 touches them:**
  - the scale blend lasts 0.2 s, from `V3D_PED_BLOCKS_PER_UNIT` (0.1888) to the car's fit scale (decision 9);
  - at most 3 passengers are drawn, plus the driver. The seats are `ped_frontseat` (front passenger), the mirrored `ped_frontseat` (driver), and `ped_backseat` and its mirror (back) (decision 5);
  - the door opens at most about 70° (decision 4: Part A uses the door dummies Task 2 stores);
  - death and fall clips drop the root's x and y and keep its z (decision 10);
  - car clips are anchored to the GTA III car's door or seat;
  - a part fails if wil at 1080p averages more than 10% under "sprites" (decision 13: measured in each Part's final task, not here).
- **Note on the blend time:** the spec says stage 1 blends clips over 0.2 s. In fact its `FADE_S` is 0.15 s (`gta2_peds3d.c`). Part 0 does not change `FADE_S`. The 0.2 s value is only the new scale blend's.
- **Memory:** `leaks` unchanged, and no allocation per frame. The trace keeps fixed static tables, and the pose engine works on stack and caller arrays.
- **Machine and tests:**
  - every game run is silent, with `GTA_AUDIO_MUTE=1`;
  - builds and game runs go through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`;
  - the build gate is every target, `gta1` included, and the full `ctest --test-dir build-macos`, before each commit that touches C or CMake.
- **Addresses:** every GTA2 address used is cited where it is used, from `peds2.md`, and checked in the lift.
- **Commits:**
  - in English, starting "GTA3 people stage 2 for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution.

## Review Focus

1. **An old v1 or v2 cars cache after the update.** It opens and draws exactly as before. It has no seats, doors or weapons, and it logs `[3d] cars: convert again ...` once. Pinned by Task 2's `test_open_fixture_v2` (unchanged), `test_v2_has_no_people` and `test_v2_stays_v2`.
2. **A GTA III car missing some dummies:** no back seat, no rear doors, or no seat at all (5 models). Its flags are 0. A missing seat is never placed at (0, 0, 0). Pinned by Task 2's `test_v3_missing_points` (C) and `test_fixture_v3_roundtrip` (Python).
3. **A one-shot clip at or past its end, or a bad phase:** t ≥ duration, phase > 1, < 0 or NaN. It holds the last key and never wraps to the first frame, so a dead body does not pop upright. Pinned by Task 3's `test_hold_at_end` and `test_phase_clamp`.
4. **A partial clip layered over a base:** the legs and waist come from the base, never from the bind pose, even when the upper clip is a full-body clip. Pinned by Task 3's `test_layer_legs_from_base` and `test_layer_full_clip_upper`.
5. **The trace on a freed Char, car or weapon pointer, or a looping ped list:** checked reads and a bounded walk, so there is no crash and no write. `GTA2_3D_CHECK=peds` keeps its old output, and `peds2` is a separate word. Pinned by Task 1's replay step and its 10-minute run.

---

### Task 1 (0a): The trace run and its findings

**Files:**
- Modify `src/macos/gta2_view3d.m`:
  - add `static int check_word(const char *w)`. It is true when `GTA2_3D_CHECK` holds `w` as a whole comma-separated word.
  - switch `peds_check_on` to `check_word("peds")`, so that `peds2` alone does not turn on the stage-1 log;
  - add `static void peds2_log(void)`, called right after `ped_log()` (today line 2873).
- Create (git-ignored, at the main checkout's absolute path, as `work/peds/` was):
  - `work/peds2/trace.sh`;
  - `work/peds2/replay.sh`;
  - `work/peds2/tab2.py`;
  - `work/peds2/README.txt`.
- Create (git-ignored): `.superpowers/sdd/peds2-research/trace-findings.md`, the deliverable.
- Modify `docs/gta2-remaster-audit.md`: a dated section in Portuguese with the findings' summary.

**Interfaces:**
- Consumes: the addresses in `peds2.md` §1.2–§1.4, §4 and §6, and the existing `guest_read`, `player_of`, `TICK16` and `car_model_of`.
- Produces, for the Part A–D plans, the findings table in `trace-findings.md`. Each row cites its log lines and captures.
  - **States 5–9, 11, 12, 15–18 and 21:**
    - the name;
    - the frames (relative to the set base), ticks per frame, and total ticks;
    - the states before and after;
    - the `+0x278/+0x27C` seen with each;
    - the `Char+0x70` direction (counting up or down). Parts A and B phase clips by it.
  - **The doors:**
    - the driver's door index (`ped+0x24C`) and its CARI `rx` sign;
    - the ped's place in the car's frame at the door;
    - therefore GTA III LHS or RHS for the driver, and the side passengers use (decision 2b);
    - the door frame timeline (0..4, 2 ticks a frame, the 50-tick hold) against the anim frames of states 6, 7 and 9.
  - **The jack and the cop jack:** the jacker's and the victim's state sequences, with ticks. Whether the victim is pulled out over time or thrown out at once.
  - **The weapons:** the GTA2 type numbers (`[w+0x1C]`), each against the weapon the HUD shows in a capture, for fists and every weapon `GODOFGTA` gives.
  - **Who is who:** remap, set, `+0x238`, `+0x240`, health and car model for cops, SWAT, FBI, army, medic and fireman. "Not reached" is allowed for medic and fireman (decision 12).
  - **Seated peds:** `ped+0x168 == 0` and `ped+0x16C == car` confirmed, and the passenger counts per car seen.
  - **Death:** `ped+0x216` at 0 in states 19, 20 and 21, or not.
  - **Unresolved:** every question the runs could not answer, each with the exact live command for the owner (decision 7).

- [ ] **Step 1: Write the log.** It is read-only, runs only when `check_word("peds2")` is true, and is off by default.
  - **Which peds:** each world tick, walk the ped pool with checked reads. The pool is `[0x5E5BBC]`, its active list at `+4`, and the next ped at `ped+0x160`. Stop at 1024 steps, and say so if the walk is cut.
  - **The per-tick line,** at most 64 peds a tick: every ped within 10 blocks of the player that is one of these:
    - the player;
    - in an anim state outside {0, 1, 2};
    - with `ped+0x154 != 0` or flag `0x8000000`;
    - changed since its last line.

    The line is `[3d] peds2: tick T ped P [player] char C st S f F tk K ev E sub U pst A/B car154 X door D car16C Y flags F hp H w238 W w240 O wpn T rel x y`. Its fields:
    - `char`: Char = `[ped+0x168]`;
    - `st`, `f`, `tk`, `ev`, `sub`: `Char+0x6C`, `+0x68`, `+0x70`, `+0x0C` and `+0x10`;
    - `pst`: `+0x278/+0x27C`;
    - `car154`, `door`, `car16C`, `flags`, `hp`, `w238`, `w240`: `+0x154`, `+0x24C`, `+0x16C`, `+0x21C`, `+0x216`, `+0x238` and `+0x240`;
    - `wpn`: the weapon type, read by the logic in `peds2.md` §4, without calling `sub_00434D70`;
    - `rel`: the ped's place `+0x1AC..+0x1B4` (Q14), rotated into the frame of the car `[ped+0x154]` (or `+0x16C`), in blocks, x right and y forward. The car's place and angle are read from its sprite `[car+0x50]` with the offsets the view's sprite reader already uses; cite them.
  - **The car line,** each tick, for every car in a ped line: `[3d] peds2: tick T car C model M doors f/s/u ×4 drv D pass n P1 P2 ...`. The doors are `car+0x0C+16·i`: `+0` frame, `+4` state, `+8` user. The driver is `car+0x54`. Passengers are pool peds with `+0x16C == car` that are not the driver.
  - **The who line,** once per distinct key, as `ped_driver_note` does: `[3d] peds2: who ped P remap R set S w238 W w240 O hp H wpn T car model M`, for every pool ped within 20 blocks.
  - **The player's weapon line,** on each change: `[3d] peds2: player weapon idx I type T`.
  - **Once per level:** the count of drawn peds where `[spr+8] == [ped+0x168]` held, against the count where it did not.
  - **Allocation:** none. Fixed static tables only.
- [ ] **Step 2: Build gate** through the slot. Expected: every target builds, and `ctest` passes.
- [ ] **Step 3: Write `work/peds2/trace.sh MODE NAME [SECS]`,** on the model of `work/peds/peds.sh`.
  - **Settings:**
    - `WT` is required and names the worktree;
    - game `/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted`;
    - `GTA_AUDIO_MUTE=1 GTA2_3D=1 GTA2_3D_CHECK=${CHECK-peds2}`;
    - `--tick-keys` and `--tick-shots` through `tools/audit_gta2_macos.py`;
    - the frontend and name codes as `peds.sh` types them.
  - **Modes,** one per decision-7 scenario:
    - `car`: walk to a parked car, enter, drive, stop, exit. Then enter beside a driven car (a jack).
    - `copjack`: get 1–2 stars, sit stopped in a car, and wait for a cop to pull the player out.
    - `weapons`: punch with fists first, then `GODOFGTA`. For each weapon: switch, take a HUD capture, and fire at peds for 3 s. This includes the electro weapons, for states 17 and 21.
    - `runover`: drive through pedestrians, then stand in a busy road.
    - `wanted`: `GODOFGTA`, then attack cops and their cars until 4, 5 and 6 stars, and stay until the player dies.
    - `emergency`: kill a ped and wait for the ambulance. Set a car on fire and wait for the fire truck.
    - `live`: `--live-input` with the log on, for the owner.
  - **Routes:** found from the map as `work/o3/runs2.sh` did (`work/o3/tools/walk.py`).
  - **Captures:** every 15 ticks around each door, jack and death.
  - Each run leaves `NAME/run.log`, `NAME/ticks.log` and its PNGs.
- [ ] **Step 4: Run every mode** through the slot, 120–300 s each. Retry a mode whose scenario was not reached once, with a changed route.
  - `tab2.py LOG...` tabulates the runs:
    - each state's frames, ticks per frame and transitions;
    - the door timelines;
    - the jack sequences;
    - who is who.
  - A scenario still not reached goes to the findings' "Unresolved" list, with the `live` command for the owner. It does not block the task.
- [ ] **Step 5: Replay and safety.** `work/peds2/replay.sh` runs the `weapons` route twice, `CHECK=peds2` against `CHECK=` (both with 3D on).
  - Expected: `compare_gta2_replay.py` reports 0 differing ticks.
  - A run with `CHECK=peds` still prints its stage-1 `[3d] peds check:` lines, and no `peds2` lines.
  - One 10-minute `wanted` run with `peds2` has no crash.
  - `leaks`, with the check on and off, gives the same count.
- [ ] **Step 6: Write `trace-findings.md`** with the table above. Name each state, or say why not. Add the Portuguese summary to `docs/gta2-remaster-audit.md`.
- [ ] **Step 7: Build gate, then commit** `src/macos/gta2_view3d.m` and `docs/gta2-remaster-audit.md`: "GTA3 people stage 2 for GTA2's 3D view: every ped state traced and logged".

### Task 2 (0b): Every clip, seat, door and weapon converted

**Files:**
- Create `tools/gta3_xbox/pedclips.txt`. Format: one clip name per line, `#` comments, and a `# part X` header per block, so Parts A–D can extend it. It starts with:
  - **Part A, cars:** `CAR_open_LHS CAR_open_RHS CAR_getin_LHS CAR_getin_RHS CAR_getout_LHS CAR_getout_RHS CAR_close_LHS CAR_close_RHS CAR_pullout_LHS CAR_pullout_RHS car_jackedLHS car_jackedRHS CAR_Qjack CAR_Qjacked CAR_shuffle_RHS CAR_sit CAR_sitp`
  - **Part B, falls and deaths:** `KD_front KD_back KD_left KD_right FALL_fall FALL_collapse KO_shot_front KO_shot_stom KO_skid_front KO_skid_back Getup Getup_front handsCOWER`
  - **Part C, combat:**
    - `FIGHTppunch FIGHTpunch`;
    - weapon.dat's clips (research §2.1): `KICK_floor WEAPON_bat_h WEAPON_bat_v WEAPON_hgun_body RBLOCK_Cshoot WEAPON_pump WEAPON_start_throw WEAPON_throw WEAPON_AK_body WEAPON_sniper bomber`;
    - armed locomotion (decision 11): `run_armed run_1armed idle_armed walk_rocket run_rocket idle_rocket`.
- Modify `tools/gta3_xbox_peds.py`:
  - `PEDCLIPS_FILE`;
  - `read_pedclips(text, name="pedclips.txt") -> list[str]`, which raises `ValueError` naming the line for a duplicate (case-insensitive) or a line with two words;
  - `wanted_clips(groups, used_groups, extra) -> list[str]`: the groups' `SLOTS` clips first, as today, then `extra` in file order, case-insensitively without repeats;
  - the summary gains `clips: N (groups G, pedclips.txt L)`.
- Modify `tools/gta3_xbox/cache.py`:
  - `VERSION_3 = 3`;
  - `Model.people_points` (a list of `(name, (x, y, z))`);
  - `Cache.weapons` (a list of `(name, file)`);
  - the v3 writer and reader;
  - `fixture_v3()`;
  - the docstring's v3 paragraph.
- Modify `tools/gta3_xbox_cars.py`:
  - `PEOPLE_DUMMIES = ("ped_frontseat", "ped_backseat", "door_lf_dummy", "door_rf_dummy", "door_lr_dummy", "door_rr_dummy")`;
  - `weapon_model(clump, name, dicts, textures)`, on the model of `wheel_model`: the atomic `<name>_l0` at `IDENTITY`;
  - writes v3;
  - the `fixture-v3` command;
  - the summary lines `people points: frontseat N, backseat N, doors lf N rf N lr N rr N` and `weapons: <names> from weapons.dff` (or `none (no models/Generic/weapons.dff)`).
- Modify `src/macos/gta2_cars3d.{c,h}`, `tests/gta2_cars3d_test.c` and `src/macos/gta2_view3d_cars.m` (`cache_open`, one line).
- Modify `CMakeLists.txt`, in the cars3d hunk only:
  - add test `gta2_cars3d_fixture_v3_write` (`fixture-v3` into `${CMAKE_BINARY_DIR}/cars3d-fixture-v3`) to the `cars3d_fixture` setup;
  - pass that folder as `gta2_cars3d`'s 5th argument.
- Modify `tests/gta3_xbox_cache_test.py`, `tests/gta3_xbox_peds_cache_test.py` and `docs/macos.md`. The docs say the cars cache must be converted again (v3) for stage 2.

**Interfaces:**
- **Cars cache v3** is v2 with these changes only:
  - **`index.txt`:**
    - the first line is `g3cars 3 <sha256>`;
    - it gains lines `weapon <gta3name> <file>`, with file `weapon_<name>.g3m`;
    - a `weapon` line in a v1 or v2 index is an error naming the line.
  - **`.g3m` version 3:** after the fx block comes u32 `npeople`, then `npeople` × (char[24] name, f32 pos[3]).
    - Each entry is one of `PEOPLE_DUMMIES` the model has, the first of each, matched case-insensitively.
    - The position is in model space, through the full frame chain, as the wheel points are.
    - A weapon model has 1 part at identity, with 0 wheel, fx and people points.
- **The weapons:**
  - They are the `objs` entries of `default.ide` that have an atomic `<name>_l0` in `models/Generic/weapons.dff`, with textures from `models/generic.txd`, then `models/misc.txd`.
  - The weapons live in the cars cache because they are rigid G3MD models, drawn the cars' way. Part C reads them through `g3c_weapon`.
  - This plan does not parse `data/weapon.dat`; Part C does.
- **C, `gta2_cars3d.h`:**
  - `G3C_VERSIONS "1 2 3"`;
  - `enum { G3C_DOOR_LF, G3C_DOOR_RF, G3C_DOOR_LR, G3C_DOOR_RR, G3C_DOORS };`
  - `enum { G3C_ROLE_CAR, G3C_ROLE_WHEEL, G3C_ROLE_WEAPON };`
  - new `g3c_model_t` fields:
    - `uint8_t role`;
    - `int has_frontseat, has_backseat`;
    - `float frontseat[3], backseat[3]`;
    - `uint32_t door_mask` (bit `1u << G3C_DOOR_*`);
    - `float door[G3C_DOORS][3]` (the hinge points).
  - `const g3c_model_t *g3c_weapon(const g3c_cache_t *c, const char *name)`: NULL unless the role is weapon.
  - The reader's `version == 2` branches become `version >= 2`. Unknown people-point names are skipped, as unknown fx names are.
- **The old-cache line,** said once per open when `g_c.version < 3`: `[3d] cars: convert again for GTA III doors, seats and weapons (the cache is v%u; they need v3)`.
- **`fixture_v3()`** is `fixture_v2()` plus these:
  - `testcar` gets `ped_frontseat` (0.40, 0.07, −0.26), `ped_backseat` (0.40, −0.90, −0.26), `door_lf_dummy` (−1.00, 1.02, −0.29) and `door_rf_dummy` (1.00, 1.02, −0.29);
  - every other model gets no people points;
  - one weapon `testgun`: 1 part, 3 vertices, textured.

- [ ] **Step 1: Write the failing Python tests.**
  - **In `gta3_xbox_peds_cache_test.py`:**
    - `test_pedclips_file`: the shipped file parses, and it holds `CAR_shuffle_RHS`, `CAR_sit`, `CAR_sitp`, `handsCOWER`, `Getup`, `Getup_front`, `FIGHTppunch` and `FIGHTpunch`.
    - `test_pedclips_errors`: `"a\nA\n"` raises with "line 2".
    - `test_wanted_clips`: two groups sharing `sprint_civi`, plus extra `["CAR_sit", "sprint_civi"]`, give the slots in order, then `CAR_sit` once.
    - `test_real_convert` (gated on `GTA3_XBOX_ISO`) also asserts that every `pedclips.txt` name is in `anims.bin`.
  - **In `gta3_xbox_cache_test.py`:**
    - `test_fixture_v3_roundtrip`.
    - `test_v2_stays_v2`: written v2, read back with no people points and no weapons.
    - `test_reader_refuses_v3_damage`: a truncated people block, or a `weapon` line in a v2 index, raises.
    - `test_convert_writes_a_version_the_game_reads`, updated: `_3` and `"1 2 3"`.
    - `test_synthetic_convert`, updated: `testcar_dff()` gains the three dummy frames, and `synthetic_disc()` gains `weapons.dff` with `testgun_l0` and an `objs` line for `testgun`. The exact new summary lines are asserted.
    - `test_weapons_absent`.
    - `test_real_convert_v3` (gated):
      - `kuruma` and `police` have `ped_frontseat` and the lf/rf doors;
      - the weapons include `colt45 uzi ak47 m16 shotgun rocket flame molotov grenade sniper bat`, each with 1 part and no missing texture.
- [ ] **Step 2: Run** `python3 -I -m unittest tests/gta3_xbox_cache_test.py tests/gta3_xbox_peds_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement the Python.** Run the tests again. Expected: PASS.
- [ ] **Step 4: Write the failing C tests** in `tests/gta2_cars3d_test.c`, with `main` taking an optional `argv[5]`:
  - `test_open_fixture_v3(dir)`:
    - the version is 3;
    - `testcar`'s seats and `door_mask == (1u<<G3C_DOOR_LF | 1u<<G3C_DOOR_RF)` hold their values within 1e-6;
    - `g3c_weapon(c, "testgun")` is non-NULL with role weapon and 1 part;
    - `g3c_weapon(c, "testcar")` is NULL.
  - `test_v3_missing_points`: a v3 model with only `ped_frontseat` has `has_backseat == 0` and `door_mask == 0`.
  - `test_v2_has_no_people`: the v2 fixture has every new flag at 0, and role car or wheel.
  - `test_open_bad_version`, extended: `g3cars 4`, a v3 model under a v2 index, and a truncated people block each give −1 with a reason that names the file, and an empty cache (ASan clean).
- [ ] **Step 5: Implement `gta2_cars3d.{c,h}`** and the `cache_open` line. Build gate through the slot, `ctest -R gta2_cars3d` included. Expected: PASS.
- [ ] **Step 6: Real conversions** with `GTA3_XBOX_ISO` set, into the scratch `peds2-cache/peds/` and `peds2-cache/cars/`.
  - Run the gated tests.
  - Record both summaries and the size of `anims.bin`.
  - Any `pedclips.txt` name missing from `ped.ifp` fails the conversion by name. Fix the list from the disc, never by skipping.
  - No game run: the game-run checks are batched into Part A's final task.
- [ ] **Step 7: Build gate, then commit:** "GTA3 people stage 2 for GTA2's 3D view: the clips, seats, doors and weapons converted".

### Task 3 (0c): The pose engine

**Files:**
- Modify `src/macos/gta2_peds3d.h` and `gta2_peds3d.c`, adding only.
  - `g3p_pose_blend`, `g3p_pose_full`, `g3p_pose`, `g3p_pose_slot`, `g3p_step`, `g3p_pool_get`, `slot_reset` and `FADE_S` keep their bodies.
  - The check: `git diff -U0 main -- src/macos/gta2_peds3d.c | grep -c '^-[^-]'` prints 0.
- Modify `tests/gta2_peds3d_test.c`.

**Interfaces** (produced for Parts A–C):
- `enum { G3P_LOOP = 0, G3P_HOLD = 1 };` HOLD clamps t into [0, duration], so the last key holds; LOOP wraps, as stage 1 does.
- `enum { G3P_ROOT_KEEP = 0, G3P_ROOT_DROP_XY = 1 };` These are the values of stage 1's `drop_root_xy`.
  - KEEP is the anchored mode for car clips. The caller puts the model origin at the door or seat point.
  - DROP_XY is for locomotion, falls and death: x and y are zeroed, and z comes from the clip.
- `typedef struct { float q[G3P_MAX_BONES][4]; float t[G3P_MAX_BONES][3]; } g3p_locals_t;` One local rotation and translation per bone.
- `#define G3P_ALL_BONES 0xFFFFu` and `#define G3P_SCALE_BLEND_S 0.2f`.
- `void g3p_locals(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, g3p_locals_t *out)` samples one clip.
  - With `a` NULL, the result is the bind pose.
  - A bone with no track keeps its bind local.
  - The root takes its track's translation, as `layer()` does today.
  - A NaN t samples t = 0.
- `void g3p_locals_mix(const g3p_model_t *m, g3p_locals_t *dst, const g3p_locals_t *src, float w, uint32_t mask)`.
  - For each bone i < nbones with bit i in `mask`: q = slerp(dst, src, w) and t = lerp.
  - w is clamped to 0..1. At w ≤ 0, `dst` is unchanged.
- `void g3p_locals_pose(const g3p_model_t *m, const g3p_locals_t *l, int root, float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12])`: the root rule, the chain, and the palette. Either output may be NULL, as in `g3p_pose_blend`.
- `uint32_t g3p_anim_mask(const g3p_model_t *m, const g3p_anim_t *a)` gives the bones `a` keys (tracks with keys, matched by name).
- `uint32_t g3p_subtree_mask(const g3p_model_t *m, const char *bone)` gives the bone (case-insensitive) and every bone below it, or 0 if it is absent.
  - The upper body is `g3p_subtree_mask(m, "Smid")`.
  - A partial clip's layer mask is `g3p_anim_mask(m, upper) & g3p_subtree_mask(m, "Smid")`.
  - A full clip used as the upper layer uses the subtree mask alone.
- `float g3p_once_time(const g3p_anim_t *a, float phase)`: phase clamped to 0..1 (NaN gives 0), times the duration. A NULL clip gives 0.
- `float g3p_game_phase(int frame, float ticks_in_frame, int ticks_per_frame, int nframes)` returns `clamp((frame + clamp(ticks_in_frame / ticks_per_frame, 0, 1)) / nframes, 0, 1)`.
  - It returns −1 when `nframes <= 0`, `ticks_per_frame <= 0` or `frame < 0`. The caller then keeps the last pose (decision 2).
  - Task 1's findings give the per-state values and the counting direction of `Char+0x70`.
- `void g3p_root_at(const g3p_anim_t *a, float t, int mode, float out[3])`: the translation of the clip's root track (its first track with a translation) at t, or 0 if it has none. Parts A and B take the clip's travel from it, end minus start, so a get-in ends on the seat.
- Scale:
  - `g3p_slot_t` gains `float scale, scale_from, scale_to, scale_age`. All zero, after `slot_reset`'s memset, means "not set yet".
  - `float g3p_scale_step(g3p_slot_t *s, float target, float dt)`:
    - dt is clamped to 0..0.1;
    - the first call snaps to `target`;
    - a new target starts a linear blend from the current scale over `G3P_SCALE_BLEND_S`;
    - it returns the current scale.

- [ ] **Step 1: Freeze stage 1's output before any edit.** Add `test_stage1_golden` and run it on today's code.
  - It covers, on the fixture: `g3p_pose_blend` palettes and world matrices for 6 fixed inputs (each clip at t = 0, 0.37 and duration + 0.2; a two-clip blend at 0.5; a three-clip mix with cmix 0.3), with `drop_root_xy` 0 and 1.
  - It also covers `g3p_step` for 10 fixed steps.
  - Print the numbers once and paste them into the test as constants (1e-6).
  - Expected: PASS on the unmodified code. Commit nothing yet.
- [ ] **Step 2: Write the failing tests.** Each uses a synthetic 16-bone model and clips built in the test: root `Swaist`, legs under it, `Smid` with 8 bones under it.
  - `test_locals_match_pose_blend`: `g3p_locals` + `g3p_locals_mix` + `g3p_locals_pose` (LOOP) equal `g3p_pose_blend` for the Step 1 inputs, within 1e-5.
  - `test_hold_at_end`: HOLD at t = duration and duration + 5 equals the last key. LOOP at duration equals the first.
  - `test_phase_clamp`:
    - `g3p_once_time` at −1, 0.5, 2 and NaN gives 0, d/2, d and 0;
    - `g3p_game_phase(3, 1, 2, 8) == 0.4375`;
    - `(7, 5, 2, 8) == 1`;
    - `(0, 0, 0, 8) == -1`.
  - `test_subtree_mask`: `Smid` gives exactly its 9 bones, `nope` gives 0, and the mask is case-insensitive.
  - `test_layer_legs_from_base`: a 9-bone upper clip over walk at w = 1. The legs and waist equal walk's exactly, and the 9 bones equal the upper clip's.
  - `test_layer_full_clip_upper`: a full-body upper clip with the subtree mask. The legs are still walk's.
  - `test_layer_weight`: at w = 0.5, a masked bone is halfway (by slerp), and an unmasked bone is untouched.
  - `test_root_modes`: KEEP keeps the root's x, y and z. DROP_XY zeroes x and y and keeps z (a fall clip ending at z −0.9 ends at −0.9).
  - `test_root_at`: start, end and travel on a clip moving (+0.79, +0.30, −0.46). A clip with no translation gives 0.
  - `test_scale_blend`:
    - the first call to 0.1888 returns 0.1888;
    - a retarget to 0.268 gives the midpoint at 0.1 s and 0.268 at 0.2 s and after;
    - a retarget mid-blend continues from the current value with no jump (|Δ| ≤ one step's change);
    - a slot reset snaps again.
  - `test_real_upper_mask`, only when `argv[4]` (the real cache) is given: in every model, `g3p_subtree_mask(m, "Smid")` has 9 bones, and no name containing "leg" or "foot", nor the root.
- [ ] **Step 3: Run** `ctest -R gta2_peds3d` through the slot. Expected: the new tests FAIL to build or FAIL; `test_stage1_golden` passes.
- [ ] **Step 4: Implement** in `gta2_peds3d.c`. Reuse the file's `find_track`, `sample`, `slerp`, `quat_from_matrix`, `quat_to_matrix` and `mat_mul`, with no allocation. Stage 1's functions are not edited (the diff check under Files).
- [ ] **Step 5: Run** `ctest -R gta2_peds3d`, then the full build gate. Expected: PASS, `test_stage1_golden` included. No game run: the drawing is untouched, and the golden and match tests are the proof.
- [ ] **Step 6: Commit:** "GTA3 people stage 2 for GTA2's 3D view: one-shot clips, held frames, upper-body layers and the scale blend".
