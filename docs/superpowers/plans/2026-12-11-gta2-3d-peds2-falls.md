# GTA2 in 3D, mode B: people stage 2, Part B (falls and deaths) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With "3D people" at GTA III, a ped that is knocked down, run over, falls, dives, lies, dies or gets up is a GTA III model playing GTA III's clips. A dead body stays on the ground as a model, at GTA2's place. A state the trace could not name holds the last 3D pose and is counted.

**Architecture:**
- **The fall rules** (pure C, new `gta2_peds3d_fall.{c,h}`, prefix `g3pf_`):
  - the GTA2 state → fall role, phase and mode table, from the trace;
  - a measure of whether a clip ends face down or face up, so the forward and backward falls are chosen from the disc's own data, not from clip names;
  - the get-up rule;
  - the dead rule.
- **The drawing** (`gta2_view3d_peds.m`): a falls branch in Part A's dispatch, after the car states, through Part A's action layer.
  - Clips are held at the end (`G3P_HOLD`) with the root's x and y dropped, so the body lies where GTA2 puts it, its height from the clip's root.
  - Unnamed states re-pose the last drawn pose (`g3p_act_hold`).
- **One clip added:** `EV_dive`, for the dive in state 12, appended to `tools/gta3_xbox/pedclips.txt`'s part B block. The peds cache is converted again into the scratch folder.

**Tech Stack:** C11, Objective-C, Metal; Python 3 standard library (the clip list and its test); CTest with ASan/UBSan.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-peds2-gta3-design.md`, Part B, with decisions 1, 2 (the owner's: unknown = last 3D pose), 8, 10 and 13.
- Facts: `.superpowers/sdd/peds2-research/trace-findings.md` ("Anim states" and "Death and health").
- Addresses: `peds2.md` §1.1 and §1.2.
- Ruling Z2 of the base ledger: state 17 holds the last pose until the owner's session names it.

**What the trace changed from the spec's list** (decision 8, written here so the reviewer can check it):
- **12 is a dive or stagger** (fleeing), a burning stagger, or a run-over's single tick. It is not getting up.
- **No getting-up state was seen.** 10, 13 and 19 (alive) go straight to 0, and 14 goes to 2. So getting up is drawn from the change itself (Task 2).
- **8 was seen only for jack victims, which are Part A's.** Any other 8 is a knock-down here.
- **Dead is `pst 9` and `hp 0`, not the state.** 19 and 14 also hold live peds, and `pst 9/15` with hp 50 is a ped removed off the area.

**Depends on:**
- Part A's Tasks 1 (the action layer), 3 (the read: `pst`, `psub`, `hp`, `frame`, `ticks`, `per`) and 5 (the dispatch and `ped_submit` in `gta2_view3d_peds.m`) are on main before Task 2.
- Order on the shared files: A, then B, then C.
  - `gta2_view3d_peds.m`: Task 2 lands after Part A's Task 5 and before Part C's Task 2.
  - `CMakeLists.txt`: separate hunks, both kept.

**File ownership:**

| task | owns |
|---|---|
| 1 | `src/macos/gta2_peds3d_fall.{c,h}` (new), `tests/gta2_peds3d_fall_test.c` (new), `CMakeLists.txt` (its test target, and the source in the `gta2` list), `tools/gta3_xbox/pedclips.txt` (part B block), `tests/gta3_xbox_peds_cache_test.py` (one assertion) |
| 2 | `src/macos/gta2_view3d_peds.{h,m}` |
| 3, 4 | the findings and ledger, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `work/peds2/` (git-ignored) |

Task 1 may run in parallel with Part A, in its own worktree.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. Python is standard library only, run with `python3 -I`.
- **Game memory:** nothing writes to guest memory. Every new pointer chase uses the checked `guest_read`. This part adds no read: it uses Part A's.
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
  - Game runs (captures, the replay compare, fps, leaks) happen once, in Task 4.
  - Task 3 reads an existing log only.
- **Memory:** `leaks` unchanged with the option on and off. No allocation per frame.
- **Fps** (decision 13): the part fails if wil at 1080p, on an idle machine, averages more than 10% under "sprites".
- **The option:** "3D people". With it on sprites, everything is as today. Falls and deaths need only "3D people".
- **Honesty:**
  - No stub and no false return.
  - A state held at its last pose, and a ped with no pose to hold, are counted by state in the 5 s `[3d] peds:` line.
  - The "no pose" case keeps its sprite (nothing is invented).
- **Values pinned by the spec and the trace:**
  - the root's x and y are dropped in every fall and death clip, and z comes from the clip (decision 10);
  - one-shots are phased by the game (decision 1);
  - the fall length is `G3PF_FALL_TICKS` 11: states 15 and 16 last 10–11 ticks, and their Char+0x70 counts the whole fall;
  - an unnamed state holds the last 3D pose (decision 2).
- **Addresses:** every GTA2 address is cited where it is used.
- **Commits:**
  - in English, starting "GTA3 people stage 2 for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution.

## Review Focus

1. **A body first seen already lying or dead** (it came into view that way):
   - Expected: the matching clip's last frame at once, never a fall replayed from standing.
   - Pinned by Task 1 (`test_fall_table`: the `slot_new` rows).
2. **Alive in a "dead" state:** 19 with hp 30, 14 with hp 100.
   - Expected: drawn lying, not counted dead, then up with the get-up clip that fits how it lies.
   - Pinned by Task 1 (`test_dead`, `test_getup`).
3. **An unnamed state** (11, 17, 18, or anything above 21):
   - With a pose drawn before: it holds that pose at GTA2's place.
   - With none: the sprite. Both are counted.
   - Pinned by Task 1 (`test_fall_table`: HOLD_LAST rows) and Task 2's counts.
4. **The run-over case:** one tick of 12, then 19 or 20 at once.
   - Expected: a fall played over the first `G3PF_FALL_TICKS`, not a pop from standing to lying.
   - Pinned by Task 1 (`test_fall_table`: the 19 row after an unfinished DIVE).
5. **A burning ped in 12 for 60 ticks** (the player, wan2 395..454):
   - Expected: `handsCOWER` looping on the game's clock, not a frozen dive.
   - Pinned by Task 1 (`test_fall_table`: the burning row).

---

### Task 1: The fall rules in pure C, and EV_dive converted

**Files:**
- Create `src/macos/gta2_peds3d_fall.h` and `gta2_peds3d_fall.c`. They include `gta2_peds3d.h`.
- Create `tests/gta2_peds3d_fall_test.c`.
- Modify `CMakeLists.txt`:
  - add the source to the `gta2` list;
  - add the target `gta2_peds3d_fall_test`, built from the test, `gta2_peds3d_fall.c`, `gta2_peds3d.c` and `gta2_g3tex.c`, with ASan and UBSan as `gta2_peds3d_test` has;
  - add the test `gta2_peds3d_fall`.
- Modify:
  - `tools/gta3_xbox/pedclips.txt`: add `EV_dive` to the part B block;
  - `tests/gta3_xbox_peds_cache_test.py`: `test_pedclips_file` also asserts `EV_dive`.

**Interfaces** (produced for Task 2):
- **The roles:** `enum { G3PF_KNOCK, G3PF_FWD, G3PF_BACK, G3PF_DIVE, G3PF_COWER, G3PF_GETUP, G3PF_GETUP_FRONT, G3PF_ROLES };`
  - The fixed clips: KNOCK `KD_front`, DIVE `EV_dive`, COWER `handsCOWER`, GETUP `Getup`, GETUP_FRONT `Getup_front`.
  - FWD and BACK are chosen per model by `g3pf_pick`.
  - `const char *g3pf_role_clip(int role)` gives the fixed clips' names, and NULL for FWD and BACK.
- **The candidates:** `extern const char *const g3pf_fwd_cand[]` (`KO_shot_front`, `KO_shot_stom`, `KD_back`, `FALL_collapse`) and `g3pf_back_cand[]` (`KO_shot_front`, `KO_shot_stom`, `KD_front`, `KO_skid_back`), each with a count.
- `int g3pf_end_facing(const g3p_model_t *m, const g3p_anim_t *stand, const g3p_anim_t *a)`. Returns +1 (face up), −1 (face down) or 0.
  - Take the bone `Smid` (the root if absent).
  - Its chest direction is d = R_stand(Smid)ᵀ · (0, 1, 0), where R_stand(Smid) is Smid's world rotation in `stand` at t 0.
  - Then take R_end · d, where R_end is Smid's world rotation in `a` at its end (`G3P_HOLD`, `G3P_ROOT_DROP_XY`).
  - Its z above 0.5 is +1, below −0.5 is −1, otherwise 0.
- `const g3p_anim_t *g3pf_pick(const g3p_model_t *m, const g3p_anim_t *stand, int want, const g3p_anim_t *const cand[], int n)`: the first non-NULL candidate whose end facing is `want`; NULL if none.
- **The input:** `typedef struct { int st, f, tk, per; uint32_t flags; int psub; int prev_role, prev_done, slot_new; } g3pf_in_t;`
  - `prev_role`: the last fall role played (−1 none).
  - `prev_done`: whether it reached its end (phase ≥ 0.99).
- **The output:** `typedef struct { int role; float phase; int mode; } g3pf_out_t;`
  - `phase` < 0 with `G3P_LOOP` means it plays on the game's clock.
  - The root is always `G3P_ROOT_DROP_XY`.
- `enum { G3PF_NOT_MINE = 0, G3PF_DRAW = 1, G3PF_HOLD_LAST = 2 };`
- `int g3pf_action(const g3pf_in_t *in, g3pf_out_t *out)`. The rules:
  - **u** = per > 0 ? clamp(tk / per, 0, 1) : 0. **fall** = clamp(tk / `G3PF_FALL_TICKS`, 0, 1).
  - **st 8** (not a jack victim; Part A takes those first): KNOCK at (f + u) / 4, HOLD.
  - **st 12:**
    - burning (flag 0x1000000, or psub 26): COWER, LOOP, phase −1;
    - otherwise: DIVE at (f + u) / 9, HOLD. A run-over, psub 15, is the same at f 0.
  - **st 15:** FWD at fall. **st 16:** BACK at fall. Both HOLD.
  - **Lying and dead, states 10, 13, 14, 19, 20 and 21:**
    - with `prev_done`: `prev_role` at 1;
    - else if `slot_new`: the default at 1;
    - else: the default at fall (the run-over and burnt cases).
    - The defaults: 10 → KNOCK; 13, 19 and 21 → FWD; 14 and 20 → BACK.
  - **11, 17, 18, and states ≥ 22 or < 0:** HOLD_LAST.
  - **Everything else** (0..7 and 9): NOT_MINE. Locomotion is stage 1's, the car states are A's, and 3 and 4 are C's.
- `int g3pf_dead(int pst, int hp)` returns `pst == 9 && hp == 0`.
- **Getting up:**
  - `int g3pf_getup_role(int facing)`: GETUP_FRONT for −1, else GETUP.
  - `#define G3PF_GETUP_S 0.5f`: the get-up plays over 0.5 s on the game's clock, from the tick the ped leaves a lying state for 0, 1 or 2. GTA2 gives it no time of its own (trace), so 0.5 s keeps it short of the walk.

- [ ] **Step 1: Write the failing tests.** They use a synthetic 16-bone model and clips built in the test, as base Task 3's do. `Smid`'s end rotation is −90° or +90° about x.
  - `test_end_facing`:
    - the chest-down clip gives −1;
    - the chest-up one gives +1;
    - the stand clip itself gives 0.
  - `test_pick`:
    - with candidates [up, down], want −1 gives down and want +1 gives up;
    - [up, up] with want −1 gives NULL;
    - NULL entries are skipped.
  - `test_fall_table`. Each row is (st, f, tk, per, flags, psub, prev_role, prev_done, slot_new) → (result, role, phase, mode), with the phase within 1e-5:
    - (8, 2, 1, 3, 0, 17, −1, 0, 0) → DRAW KNOCK 0.58333 HOLD;
    - (12, 4, 1, 2, 0, 24, −1, 0, 0) → DRAW DIVE 0.5 HOLD;
    - (12, 10, 0, 2, 0x1000000, 26, −1, 0, 0) → DRAW COWER −1 LOOP;
    - (12, 0, 0, 0, 0, 15, −1, 0, 0) → DRAW DIVE 0 HOLD;
    - (15, 0, 6, 0, 0, 22, −1, 0, 0) → DRAW FWD 0.54545;
    - (15, 7, 12, 0, ...) → FWD 1;
    - (16, 3, 11, 0, 0, 15, ...) → BACK 1;
    - (10, 3, 30, 0, 0, 25, KNOCK, 1, 0) → KNOCK 1;
    - (13, 7, 20, 0, 0, 22, FWD, 1, 0) → FWD 1;
    - (14, 0, 5, 0, 0, 15, DIVE, 1, 0) → DIVE 1;
    - (19, 7, 5, 0, 0, 15, DIVE, 0, 0) → FWD 0.45455, the run over;
    - (20, 0, 40, 0, 0, 15, −1, 0, 1) → BACK 1, first seen;
    - (21, 0, 3, 0, 0, 15, −1, 0, 0) → FWD 0.27273;
    - 11, 17, 18, 22 and −1 → HOLD_LAST;
    - 0, 2, 3, 4, 5, 6, 7 and 9 → NOT_MINE.
  - `test_dead`:
    - (9, 0) → 1;
    - (9, 50) → 0, a ped removed off the area;
    - (8, 0) → 0.
  - `test_getup`:
    - facing −1 gives GETUP_FRONT;
    - facing +1 and 0 give GETUP.
  - `test_real_fall_roles`, only when `argv[1]` (the real peds cache) is given. For every model:
    - `g3pf_pick` finds a FWD (want −1) and a BACK (want +1);
    - the five fixed clips are in the cache;
    - each model's picks and the facing of KNOCK, DIVE and COWER's ends are printed, once per distinct result.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_peds3d_fall --output-on-failure` and `python3 -I -m unittest tests/gta3_xbox_peds_cache_test.py -v` through the slot. Expected: FAIL.
- [ ] **Step 3: Implement the C.** No allocation. Use `g3p_locals` and `g3p_locals_pose` for the world rotations.
- [ ] **Step 4: Add `EV_dive`** to `pedclips.txt`. Convert the peds cache again: `python3 -I tools/gta3_xbox_peds.py convert "<iso>" /private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache/peds`, with `GTA3_XBOX_ISO` set for the gated Python test.
  - Expected: the summary's clip count is one higher, and `EV_dive` is in `anims.bin`.
  - A name missing from `ped.ifp` fails by name. Fix the name from the disc's list (`peds2.md` §2.1), never by dropping it.
- [ ] **Step 5: Run** both tests, then `gta2_peds3d_fall_test` by hand with the new cache as `argv[1]`. Record the printed picks in the ledger. Then the build gate. Expected: PASS.
- [ ] **Step 6: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the falls, deaths and getting up in pure C".

### Task 2: Falls, lying, deaths and getting up drawn; unnamed states held

**Files:**
- Modify `src/macos/gta2_view3d_peds.m`. Also its header's comment, which lists the states drawn.

**Interfaces:**
- Consumes:
  - Task 1's `g3pf_*`;
  - Part A's `g3p_act_*`, `ped_submit`, the dispatch, and `v3d_ped_t`'s `pst`, `psub`, `hp`, `frame`, `ticks` and `per`.
- Produces:
  - `user[1]`: Part B's per-ped memory. It holds the last fall role played, whether it finished, and the facing it ended with (from the model's cached facings).
  - The dispatch's "anything else" changes from "the sprite" to: `g3p_act_hold` when the slot has a pose, else the sprite. Both are counted by state. States 3 and 4 still go to the sprite until Part C claims them.

- [ ] **Step 1: Implement:**
  - **The old cache:** Part B's names (the five fixed role clips, and every name in `g3pf_fwd_cand` and `g3pf_back_cand`) join Part A's `g3p_missing` check in `cache_open`. The check says the missing ones once, with "convert again". A missing `EV_dive` means a cache converted before Task 1.
  - **At `model_make`,** per model:
    - the role clips: the fixed five, and FWD and BACK by `g3pf_pick` with the model's idle as `stand`;
    - each role's end facing.
    - A model with no FWD or BACK draws those states as held poses, counted `no fall clip`, and says so once.
  - **The falls branch** comes after Part A's car branch:
    - `g3pf_action` → the role's clip at `g3p_once_time(clip, phase)` in the mode, or for a phase < 0, the slot's `act_age` looped;
    - the root is `G3P_ROOT_DROP_XY`;
    - `w_now = g3p_world_matrix(heading, pos, foot, scale)`, with the feet measured at the idle as stage 1 does: the lying height comes from the clip's root z (decision 10);
    - `scale = g3p_scale_step(s, V3D_PED_BLOCKS_PER_UNIT, dt)`, so a victim thrown from a car eases back from the car's scale. A 0 return (Part A's Task 1: "not set yet") skips the ped this frame, counted;
    - `slot_new` is "the slot had no pose" (`act_have` 0 before this frame);
    - `user[1]` is updated.
  - **Getting up:** in the locomotion branch, when `user[1]` says the ped lay on its last frame:
    - `g3pf_getup_role(the stored facing)`, at phase `act_age / G3PF_GETUP_S`, with `G3P_HOLD` and `G3P_ROOT_DROP_XY`;
    - then locomotion, through the usual 0.15 s fade.
  - **The 5 s line gains:**
    - lying;
    - dead (`g3pf_dead`);
    - falling;
    - getting up;
    - held, by state;
    - no pose to hold, by state (the sprite).
- [ ] **Step 2: Build gate.**
  - Expected: PASS.
  - The reviewer checks:
    - no allocation in the draw;
    - "3D people" on sprites calls nothing new;
    - states 3 and 4 are untouched;
    - every held or sprite case is counted.
- [ ] **Step 3: Commit:** "GTA3 people stage 2 for GTA2's 3D view: knocked down, fallen, dead and back up as GTA III models".

### Task 3: The owner's live log, when it exists (states 17 and 11)

**Files:**
- Modify (only if the log names them):
  - `src/macos/gta2_peds3d_fall.c` and `tests/gta2_peds3d_fall_test.c`;
  - `.superpowers/sdd/peds2-research/trace-findings.md` (git-ignored).

- [ ] **Step 1: Look for the log.** `ls /Users/erik-martins/Desktop/recomp-new-worl/work/peds2/live*/run.log`.
  - If there is none: write "live log not yet: 17 and 11 held at the last pose (Ruling Z2)" in the ledger, and go to Task 4. This does not block anything.
- [ ] **Step 2: Tabulate.** From `work/peds2`: `python3 -I tab2.py live*/run.log --only ped`, for each ped seen in st 17 or 11. Also look at the run's captures at those ticks.
- [ ] **Step 3: Apply only what the log shows** (decision 8):
  - **17, if it follows an electrogun hit** (the player's weapon 3 firing, the ped within reach), with the arms up and the skeleton frames: COWER, LOOP, phase −1 (the spec's "eletrocutado → handsCOWER").
  - **11, if it sits between a lying state and 0, 2 or 12:**
    - the get-up role by the stored facing;
    - phased (f + u) / N, with N the frame count the log shows;
    - HOLD.
  - Move each one's rows in `test_fall_table` from HOLD_LAST to the new result.
  - Add the rows to `trace-findings.md`.
  - A state the log shows doing something else stays HOLD_LAST, with the reason in the ledger.
- [ ] **Step 4: Build gate** if anything changed. Commit: "GTA3 people stage 2 for GTA2's 3D view: states 17 and 11 named from the owner's session".

### Task 4: The game runs, measured and written up

**Files:**
- Modify:
  - `docs/macos.md`, `docs/gta2-remaster-audit.md` (a dated section in Portuguese) and `docs/PROGRESS.md`;
  - `work/peds2/trace.sh` (git-ignored): the env `X`, if Part A's Task 7 did not add it.

**Settings used below:**
- `S=/private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache`;
- `X="--peds3d gta3 --peds3d-dir $S/peds --cars3d gta3 --cars3d-dir $S/cars"`;
- every run goes through the slot as `WT=<this worktree> X=... zsh work/peds2/trace.sh MODE NAME SECS`.

- [ ] **Step 1: Captures** into `work/peds2/B-*/`. Check them by eye:
  - **`runover` (B-run, 140 s):** the two peds run over at 857 and 904 fall and lie at GTA2's place as models, and the bodies stay until their slots are freed.
  - **`weapons` (B-wpn, 160 s):**
    - peds falling forward and backward;
    - lying alive, then getting up (wpn3's 1062..1066 and 1478..1489);
    - dead in 19, 20 and 21, with the burnt one at 1365.
  - **`copjack` (B-cop, 140 s):**
    - the thrown player lying (1113..1121);
    - st 18 holding the pose until the respawn.

  Expected throughout:
  - no ped of these states is a sprite, apart from the counted "no pose" cases;
  - no body floats or sinks;
  - no pop from standing to lying.
- [ ] **Step 2: The replay compare.** Run `weapons` with `--peds3d gta3` and with `--peds3d sprites`, then `python3 tools/compare_gta2_replay.py B-wpn-spr B-wpn`.
  - Expected: 0 differing ticks.
- [ ] **Step 3: Leaks.** Run `leaks <pid>` at 100 s in a 130 s `weapons` run, with gta3 and with sprites.
  - Expected: the same count. The system's known XPC nodes are named.
- [ ] **Step 4: Fps.** In wil, at 1920x1080 and 3840x2160, with `--fps 120`:
  - 3 alternating runs of gta3 against sprites, on an idle machine;
  - the mean of the audit report's `fps_windows`, with the first window dropped.
  - Expected at 1080p: the mean with gta3 is at least 90% of the sprites' mean.
- [ ] **Step 5: Docs.**
  - **`docs/macos.md`:**
    - the states now drawn;
    - the FWD and BACK picks from the disc;
    - the get-up's 0.5 s;
    - the limits:
      - no hit direction is readable;
      - 17 and 11 as Task 3 left them;
      - a burnt body is not tinted.
  - **The audit doc:** the measurements.
  - **`PROGRESS.md`.**
- [ ] **Step 6: Build gate,** then commit: "GTA3 people stage 2 for GTA2's 3D view: the falls part checked in the game, measured and written up".
