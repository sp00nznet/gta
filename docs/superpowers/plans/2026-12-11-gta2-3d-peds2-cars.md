# GTA2 in 3D, mode B: people stage 2, Part A (cars) — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With "3D people" and "3D cars" at GTA III, the GTA III car door swings with GTA2's door. The ped at the door plays GTA III's open, get-in, pull-out, get-out and close clips, phased by the game. The jacked driver plays `car_jacked`. The driver and up to 3 passengers sit in the car, seen through the glass.

**Architecture:**
- **The action layer** (pure C, `gta2_peds3d.{c,h}`). A ped's pose this frame is one "action": a base clip at a time, an optional upper-body layer, and a root mode. A change of action fades the pose and the world placement from what was last drawn, over 0.15 s. Stage-1 locomotion runs through it too, so every change, in both directions, is continuous. Parts B and C draw through the same layer.
- **The car rules** (pure C, new `gta2_peds3d_car.{c,h}`): the GTA2 → GTA III door map from the CARI list, the seats, the door hinge matrix and its easing, the clip and phase per door state, the anchors, the seat assignment and the stable scale target.
- **The read** (`gta2_view3d.m`): the Char's frame clock, the ped's car work, health and weapon fields, the cars' doors and driver, the CARI door points, and one pool walk a world tick for the seated peds. Checked reads only.
- **The drawing:**
  - `gta2_view3d_cars.m` swings the door parts, the solid ones and the queued glass, and keeps each drawn car's pose for the people.
  - `gta2_view3d_peds.m` draws door peds anchored to the 3D car, and seated peds right after the cars' solid parts, so before any glass.

**Tech Stack:** C11, Objective-C, Metal; CTest with ASan/UBSan; Python 3 standard library for the logs.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-peds2-gta3-design.md` (approved 11 Dec 2026). This plan is its Part A, with decisions 1, 2, 2b, 3, 4, 5, 6, 8, 9 and 13.
- Facts: `.superpowers/sdd/peds2-research/trace-findings.md` (the trace) and `peds2.md` (addresses, §1.3, §3, §5).
- The base this builds on: `docs/superpowers/plans/2026-12-11-gta2-3d-peds2-base.md`, and on main: `g3p_locals*`, `g3p_scale_step`, cars cache v3 (`frontseat`, `backseat`, `door[]`, `door_mask`), and `tools/gta3_xbox/pedclips.txt` (part A block).
- Carried from the base ledger (`.superpowers/sdd/2026-12-11-gta2-3d-peds2-base/progress.md`) and the Part 0 final review (`.superpowers/sdd/2026-12-11-gta2-3d-peds2-base/final-review.md`, Important 1–2, Minor 1 and 4, and the triage's three Part A gates):
  - `g3p_root_at` fixed to bone 0's named track, as `g3p_locals` and `layer()` take it, before its first caller (Task 1);
  - one stable scale target per car: `g3c_fit`'s scale, cached per car key (Tasks 2 and 4). `g3p_scale_step`'s 0 return is documented and guarded (Task 1);
  - an old peds cache says once, by name, which stage-2 clips it lacks, with "convert again". It never falls back silently (Tasks 1 and 5);
  - real bind locals checked rigid (Task 1);
  - the dead test loop at k = 16..G3P_MAX_BONES (Task 1);
  - `gta2_view3d_cars.m:590`'s `strstr("peds")` matching `peds2` (Task 4).
  - Part A anchors with `g3p_root_at` only after Task 1 has made it agree with `g3p_locals` bone 0.

**Depends on:**
- Base Task 1 (the trace, 83247e7 and 2e9c3c5, per the final review) is on main before Task 3: `check_word` and `peds2_log` sit in the region of `gta2_view3d.m` that Tasks 3 and 4 edit. Check this with `git log --oneline main -- src/macos/gta2_view3d.m`.
- Parts B and C come after this plan on the shared files, in the order A, then B, then C.

**File ownership.** Only the listed task edits these files while this plan runs.

| task | owns |
|---|---|
| 1 | `src/macos/gta2_peds3d.{c,h}` (adding, plus the fixes to `g3p_root_at` and `g3p_scale_step`), `tests/gta2_peds3d_test.c` |
| 2 | `src/macos/gta2_peds3d_car.{c,h}` (new), `tests/gta2_peds3d_car_test.c` (new), `CMakeLists.txt` (the new test target, and the source in the `gta2` list) |
| 3 | `src/macos/gta2_view3d.m` (`ped_read`, the car read, the seated walk), `src/macos/gta2_view3d_peds.h` (`v3d_ped_t`, `v3d_seated_t`), `src/macos/gta2_view3d_cars.h` (`v3d_car_t`) |
| 4 | `src/macos/gta2_view3d_cars.{h,m}`, `src/macos/gta2_view3d_carfit.{c,h}`, `tests/gta2_view3d_carfit_test.c`, `src/macos/gta2_view3d.{h,m}` (`gta2_view3d_check_word` only) |
| 5 | `src/macos/gta2_view3d_peds.{h,m}`, `src/macos/gta2_view3d.m` (`draw_sprites`: the seated call) |
| 6, 7 | the findings and ledger, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `work/peds2/` (git-ignored) |

Tasks 1 and 2 share no file, so they may run in parallel. Part B's Task 1 and Part C's Task 1 may run alongside this plan, in their own worktrees. When they land, the `CMakeLists.txt` hunks merge by keeping both sides.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. Python is standard library only, run with `python3 -I`.
- **Game logic and memory:** nothing writes to guest memory. Every new pointer chase uses the checked `guest_read`.
- **Replay:** `tools/compare_gta2_replay.py` reports 0 differing ticks between peds3d gta3 and sprites.
- **Other games:** GTA1 and the Londons are untouched.
- **No game files in the repo:**
  - Real conversions go only into `/private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache/` (`peds/` and `cars/`), never into `/Users/erik-martins/Desktop/recomp-new-worl/build-macos/bin`.
  - If they are absent, convert them again:
    - `python3 -I tools/gta3_xbox_peds.py convert "<iso>" <cache>/peds`;
    - `python3 -I tools/gta3_xbox_cars.py convert "<iso>" <cache>/cars`;
    - the ISO is `/Users/erik-martins/Desktop/recomp-new-worl/Grand Theft Auto III (Australia)/Grand Theft Auto III (Australia).iso`.
- **Silent runs:** every game run sets `GTA_AUDIO_MUTE=1`.
- **The slot:** builds and runs go through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`.
- **The build gate:** every target, `gta1` included, then the full ctest: `cmake --build build-macos -j 6 && ctest --test-dir build-macos --output-on-failure`, through the slot. It runs before each commit that touches C, Objective-C or CMake.
- **The owner's process rule:**
  - Per task: build, unit tests, ctest and review.
  - Game runs (captures, the replay compare, fps, leaks) happen once, in the final task (Task 7).
  - The exception is a recon task that exists to read the game. This plan has none: Task 6 reads an existing log.
- **Memory:** `leaks` unchanged with the option on and off. No allocation per frame: fixed static tables and the caller's arrays.
- **Fps** (decision 13): the part fails if wil at 1080p, on an idle machine, averages more than 10% under "sprites". The expected fix is to skip passengers beyond the fog's end.
- **The option:**
  - The option is "3D people". With it on sprites, everything is as today.
  - Doors and seated peds need both "3D people" and "3D cars" at GTA III.
  - Otherwise a door ped uses the GTA2 door point (decision 6), and nothing swings or sits.
- **Honesty:** no stub and no false return. Whatever is not drawn is counted in the 5 s `[3d] peds:` line by reason.
- **Values pinned by the spec:**
  - door angle = θmax × GTA2 door frame / 4, eased between ticks, θmax about 70° (decision 4: `V3D_DOOR_MAX_DEG 70.0f`, tuned by eye in Task 7);
  - the scale blend is 0.2 s (`G3P_SCALE_BLEND_S`) from `V3D_PED_BLOCKS_PER_UNIT` (0.1888) to the car's fit scale (decisions 3 and 9);
  - at most 3 passengers plus the driver (decision 5);
  - a driver whose door is opposite the wheel slides over with `CAR_shuffle_RHS` (decision 2b);
  - one-shot clips are phased by the game, never free-running (decision 1). The one exception is `CAR_shuffle_RHS`, which has no GTA2 time at all: it plays on the game's clock after the ped is seated.
- **Addresses:** every GTA2 address is cited where it is used, from `peds2.md` or `trace-findings.md`.
- **Commits:**
  - in English, starting "GTA3 people stage 2 for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution.

## Review Focus

1. **A ped enters a car with no GTA III door or seat:**
   - "3D cars" on boxes, a boat, a tank, a bus's third door (CARI rx 64/84), or one of the 5 models with no seat.
   - Expected: the door clip runs at the CARI door point at 0.1888 scale. Nothing swings, nobody sits, and nothing crashes.
   - Pinned by Task 2 (`test_door_map_marker`, `test_seat_missing`) and Task 7's honesty run.
2. **The shared traffic driver:** one dummy ped is `car+0x54` of many cars, with its own +0x16C pointing elsewhere.
   - Expected: each car draws its own driver, keyed by the car, so pool slots do not thrash or jump.
   - Pinned by Task 2 (`test_seated_key`).
3. **The tick the ped is seated** (`+0x16C` set, its Char freed):
   - Expected: no pop in pose, place or size. The action fade, the world blend and the scale blend carry across, because the seated draw uses the same slot.
   - Pinned by Task 1 (`test_act_fade`, `test_act_world_blend`).
4. **The car's fit scale jitters frame to frame** (its length comes from the blended corners):
   - Expected: the scale blend does not restart every frame, because its target is the car key's first fit scale, cached.
   - Pinned by Task 2 (`test_key_scale`).
5. **A bus with 30 aboard, or passengers re-ordered in the pool:**
   - Expected: the same 3 sit in the same seats every frame, and the rest are counted.
   - Pinned by Task 2 (`test_passenger_seats`).

---

### Task 1: The action layer, with fades for both pose and placement

**Files:**
- Modify `src/macos/gta2_peds3d.h` and `gta2_peds3d.c`.
  - Stage 1's functions keep their bodies.
  - Of base Task 3's, only `g3p_root_at` and `g3p_scale_step` change, as below. Nothing calls either yet.
- Modify `tests/gta2_peds3d_test.c`.

**Interfaces:**
- **Changed (final review, Important 1):** `void g3p_root_at(const g3p_model_t *m, const g3p_anim_t *a, float t, int mode, float out[3])`.
  - It takes the translation of bone 0's named track, `find_track(a, 0, m->bones[0].name)`, the track `layer()` and `g3p_locals` use.
  - It gives 0 when that track has no translation, or when `m` or `a` is NULL.
- **Changed (Minor 4 and the triage):** `g3p_scale_step` returns 0 when the slot has no scale yet and the target is not a positive finite number. A NULL slot with such a target also returns 0. The header says so: "0: not set yet; the caller does not draw the ped this frame and counts it". Every caller in Parts A to C checks for it.
- **New (Important 2):** `int g3p_missing(const g3p_cache_t *c, const char *const names[], int n, char *buf, size_t len)`.
  - It returns how many of `names` the cache lacks, case-insensitively, and writes them comma-separated into `buf`, cut with "..." if long.
  - The choice: the clip names are the marker, not a version or hash in the peds index. A hash would demand a new conversion for every `pedclips.txt` edit (Part B adds one clip), while a missing name is exactly what the drawing cannot do without.
- Consumes `g3p_locals`, `g3p_locals_mix`, `g3p_locals_pose`, `g3p_anim_mask`, `g3p_subtree_mask`, `g3p_pose_slot` and `FADE_S` (0.15 s).
- Produces, for Part A's Task 5 and Parts B and C:
  - **`g3p_slot_t` gains these fields.** `slot_reset`'s memset zeroes all of them.
    - `g3p_locals_t act_last, act_from`: the pose last drawn, after its root rule, and the pose being faded from;
    - `float act_fade`: 1 at a change, down to 0 over `FADE_S`;
    - `float act_age`: seconds since the action last changed;
    - `uint32_t act_key`;
    - `int act_have`: a pose was drawn;
    - `float w_last[12], w_from[12]`: the model-to-world matrices, last drawn and being faded from;
    - `uint32_t user[4]`: the drawing's own per-ped memory. `user[0]` is Part A's, `[1]` Part B's, `[2]` Part C's.
  - **The action:** `typedef struct { const g3p_anim_t *a; float t; int mode; const g3p_anim_t *up; float up_t; int up_mode; int root; } g3p_act_t;`
    - `up` NULL means no upper layer.
    - `root` is `G3P_ROOT_KEEP` or `G3P_ROOT_DROP_XY`.
  - `#define G3P_ACT_LOCO 1u`: the key of stage-1 locomotion.
  - `uint32_t g3p_act_key(const g3p_act_t *a)`: a hash of `a`, `up` and `root`. It is never 0 and never `G3P_ACT_LOCO`.
  - `void g3p_slot_locals(const g3p_model_t *m, const g3p_slot_t *s, const g3p_anim_t *const anim[G3P_CLIPS], g3p_locals_t *out)`: stage 1's slot pose as locals.
  - `void g3p_act_locals(const g3p_model_t *m, const g3p_act_t *act, g3p_locals_t *out)`: the base at `t` in `mode`. When there is an upper layer, it is mixed at w = 1 over the mask `g3p_anim_mask(m, up) & g3p_subtree_mask(m, "Smid")`.
  - `void g3p_act_step(g3p_slot_t *s, uint32_t key, float dt)`:
    - dt is clamped to 0..0.1;
    - a key different from `act_key` with `act_have` set copies `act_last` into `act_from` and `w_last` into `w_from`, then sets `act_fade = 1` and `act_age = 0`;
    - otherwise `act_fade` goes down by dt / `FADE_S`, and `act_age` goes up by dt.
  - `void g3p_act_finish(const g3p_model_t *m, g3p_slot_t *s, const g3p_locals_t *now, int root, const float w_now[12], float out_palette[G3P_MAX_BONES][12], float out_world[G3P_MAX_BONES][12], float out_w[12])`:
    - applies `root` to `now`;
    - mixes `act_from` over it by `act_fade`, on all bones;
    - stores the result in `act_last` and sets `act_have`;
    - poses it with `G3P_ROOT_KEEP`;
    - `out_w = g3p_world_mix(w_from, w_now, 1 − act_fade)`, then stores it in `w_last`.
  - `int g3p_act_hold(const g3p_model_t *m, const g3p_slot_t *s, const float w_now[12], float out_palette[...], float out_world[...])`: poses `act_last` again, for "the last known 3D pose". Returns −1 when `act_have` is 0.
  - `void g3p_world_mix(const float a[12], const float b[12], float w, float out[12])`:
    - the translation is lerped;
    - the rotation is slerped, after the uniform scale (the norm of the first column) is taken out;
    - the scale is lerped;
    - w is clamped to 0..1, and NaN counts as 0.

- [ ] **Step 1: Write the failing tests** in `tests/gta2_peds3d_test.c`. They use the fixture cache and the synthetic 16-bone model of base Task 3.
  - `test_slot_locals_match_pose_slot`: for the 10 `g3p_step` states of `test_stage1_golden`, including the third clip mid-fade, `g3p_slot_locals` followed by `g3p_locals_pose(DROP_XY)` equals `g3p_pose_slot(..., 1, ...)` within 1e-5.
  - `test_act_key`:
    - the same (a, up, root) gives the same key;
    - a change in any one of them gives a different key;
    - the key is never 0 and never `G3P_ACT_LOCO`.
  - `test_act_fade`. Key A runs for 0.3 s, then key B starts. The drawn locals:
    - equal A's last pose on B's first frame (within 1e-6);
    - are the slerp midpoint at 0.075 s;
    - are exactly B's at 0.15 s and after.
  - `test_act_world_blend`: `out_w` starts at the old matrix, is the midpoint (translation, slerped rotation, scale) at 0.075 s, and is `w_now` at 0.15 s.
  - `test_act_root_drop_stored`: a `DROP_XY` action, then a `KEEP` one. The faded root goes from (0, 0, z_old) to the KEEP root, and no x or y from the dropped clip comes back.
  - `test_act_upper_layer`: walk with a 9-bone upper clip. The legs and waist are walk's, and the 9 bones are the upper clip's.
  - `test_act_hold`: after a finish, `g3p_act_hold` gives the same palette within 1e-6. A fresh slot gives −1.
  - `test_slot_user_reset`: after `g3p_pool_get` resets a slot (a 2-block jump), `user[]`, `act_have` and `act_fade` are 0.
  - **Carried from the base ledger:**
    - Fix the dead loop at k = 16..G3P_MAX_BONES in the identity check: it must cover bones from `nbones` up to `G3P_MAX_BONES`.
    - `test_real_bind_rigid`, in `test_real` (only when `argv[4]`, the real peds cache, is given): every model's every bone bind local has an orthonormal 3×3 (|RᵀR − I| < 1e-4), and a quaternion round trip gives it back within 1e-4.
  - **From the final review:**
    - `test_root_at_bone0`:
      - a synthetic clip lists a translated `Smid` track before the root's track;
      - `g3p_root_at` gives the root track's translation, and equals `g3p_locals(...).t[0]` within 1e-6 at t 0, at half its duration and at its end;
      - the existing `test_root_at` passes with the model argument added.
    - `test_real_root_track` (gated on `argv[4]`): for every clip, `g3p_root_at` equals `g3p_locals` bone 0's translation at the clip's end.
    - `test_scale_step_unset`:
      - a fresh slot with target NaN or −1 returns 0;
      - so does a NULL slot with NaN;
      - a NULL slot with 0.19 returns 0.19.
    - `test_missing`:
      - names {"walk_civi", "nope", "CAR_SIT"} against the fixture (which has `walk_civi` and no car clips) give 2 and "nope, CAR_SIT";
      - a 10-byte buffer ends in "...";
      - a NULL cache gives n.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_peds3d --output-on-failure` through the slot. Expected: the new tests FAIL; `test_stage1_golden` passes.
- [ ] **Step 3: Implement** in `gta2_peds3d.c`.
  - Reuse `slerp`, `quat_from_matrix` and `quat_to_matrix`.
  - No allocation.
  - The diff check `git diff -U0 main -- src/macos/gta2_peds3d.c | grep -c '^-[^-]'` shows removed lines only inside `g3p_root_at` and `g3p_scale_step`.
- [ ] **Step 4: Run** `ctest -R gta2_peds3d`, and once by hand with the real cache as `argv[4]`. Then run the build gate. Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the action layer, with fades for both pose and placement".

### Task 2: The car rules in pure C

**Files:**
- Create `src/macos/gta2_peds3d_car.h` and `gta2_peds3d_car.c` (prefix `g3pc_`). They include `gta2_cars3d.h` and `gta2_peds3d.h`.
- Create `tests/gta2_peds3d_car_test.c`.
- Modify `CMakeLists.txt`:
  - add the source to the `gta2` list;
  - add the target `gta2_peds3d_car_test`, built from the test, `gta2_peds3d_car.c`, `gta2_peds3d.c`, `gta2_cars3d.c` and `gta2_g3tex.c`, with ASan and UBSan as `gta2_peds3d_test` has;
  - add the test `gta2_peds3d_car`, which takes `${CMAKE_BINARY_DIR}/cars3d-fixture-v3` and requires the `cars3d_fixture` fixture.

**Interfaces** (produced for Tasks 4 and 5):
- **The seats:** `enum { G3PC_SEAT_DRIVER, G3PC_SEAT_FRONT, G3PC_SEAT_BACK_L, G3PC_SEAT_BACK_R, G3PC_SEATS };`
- **The car clips:** `enum { G3PC_OPEN, G3PC_GETIN, G3PC_PULLOUT, G3PC_GETOUT, G3PC_CLOSE, G3PC_JACKED, G3PC_SIT, G3PC_SITP, G3PC_SHUFFLE, G3PC_CLIPS };`
- `const char *g3pc_clip_name(int clip, int right)`. It gives `CAR_open_LHS/RHS`, `CAR_getin_*`, `CAR_pullout_*`, `CAR_getout_*`, `CAR_close_*`, `car_jackedLHS/RHS`, `CAR_sit`, `CAR_sitp` and `CAR_shuffle_RHS` (one side only).
- `int g3pc_door_map(int n, const int8_t rx[], const int8_t ry[], int d)`: maps GTA2 door d of a CARI list to `G3C_DOOR_*`, or −1.
  - The side: rx > 0 is the car's left, rx < 0 its right (trace: CARI +rx is the left, +ry the nose, 4 models).
  - The door is the rear one when another door on the same side has a larger ry; otherwise it is the front one.
  - The result is −1 for rx 0, for |rx| ≥ 48 (the buses' marker door at 64/84, peds2.md §1.3), and for d outside 0..n−1.
- `int g3pc_seat_of_door(int g3door)` maps LF → DRIVER, RF → FRONT, LR → BACK_L and RR → BACK_R; anything else gives −1.
- `int g3pc_seat_pos(const g3c_model_t *m, int seat, float out[3])`, in model space. Returns 0, or −1 when the model lacks the seat point.
  - FRONT is `frontseat`, and DRIVER is `frontseat` with x negated (peds2.md §5: `ped_frontseat` is the right seat, the wheel at x −0.40).
  - BACK_R is `backseat`, and BACK_L is `backseat` with x negated.
- `int g3pc_side_of_seat(int seat)` returns 0 (LHS) for DRIVER and BACK_L, and 1 (RHS) for FRONT and BACK_R.
- `void g3pc_door_matrix(const float hinge[3], int g3door, float frac, float max_deg, float out[12])`: the model-space part matrix T(h) · Rz(sign · frac · max) · T(−h).
  - The sign is −1 for LF and LR and +1 for RF and RR, so that the door's rear edge swings outward.
  - frac is clamped to 0..1, and NaN counts as 0.
- `float g3pc_door_ease(float shown, int frame, float dt)`: moves toward target = clamp(frame, 0, 4) / 4 by at most `G3PC_DOOR_RATE` (2.5 a second: the trace's opening, 3 ticks a frame) times dt, then clamps the result to target ± 0.25.
  - So it never lags the game by more than one door frame. The closing runs a frame a tick (trace: frames 3, 2, 1, 0 at t0+21..+24).
  - It snaps to the target when shown is below 0 (−1: unset; a new or reused car, from `v3d_motion_note`).
  - dt is clamped to 0..0.1.
- `int g3pc_door_phase(int st, int f, int tk, int per, int pulled, int *clip, float *phase)`: the trace's door timelines. Returns 0, or −1 when the frame is not a door frame (the caller holds the last pose).
  - Let u = per > 0 ? clamp(tk / per, 0, 1) : 0.
  - **st 6, getting in:**
    - f 9..12: PULLOUT at (f − 9 + u) / 4;
    - f 0..4 and not pulled: OPEN at (f + u) / 5;
    - f 4..8 after a pull-out: GETIN at (f − 4 + u) / 5;
    - f 5..8 without one: GETIN at (f − 5 + u) / 4.
  - **st 7, getting out:** f 0..4: GETOUT at (f + u) / 5; f 5..8: CLOSE at (f − 5 + u) / 4.
  - **st 9, the cop's jack:** f 0..4: OPEN at (f + u) / 5; f 9: PULLOUT at 1. f 9 lasts one tick, and the driver is out at its end.
- `void g3pc_anchor(const float seat[3], const float root_end[3], float out[3])` returns `seat − root_end`. The ped's model origin goes there, in car model space, facing the car's forward. This is what lands GETIN's last root on the seat (peds2.md §7.5). `root_end` is `g3p_root_at(m, clip, duration, G3P_HOLD)` (Task 1's bone-0 version).
- `float g3pc_key_scale(float *cached, float now)`: the stable scale target, one per car key.
  - It returns `*cached` when that is above 0.
  - Otherwise it stores `now` and returns it. A non-finite or non-positive `now` is not stored, and 0 is returned.
  - The cars draw keeps the cache, `float g_key_scale[KEYS]`, zeroed when its cache closes (Task 4). A key's first fit scale (`g3c_fit` with the table's scale) is its target for the whole run, so sprite jitter never restarts the 0.2 s blend.
- `uint32_t g3pc_seated_key(uint32_t ped, uint32_t ped_car, uint32_t car)` returns `ped` when `ped_car == car`, else `car`. The case of another car is the shared traffic driver (trace: "the car's driver before the jack was not a ped of its own").
- `int g3pc_passenger_seats(const uint32_t ped[], const int pref[], int n, int has_back, int seat_out[])`:
  - It goes through the passengers in ascending pointer order. Each takes its preferred seat (from its door) if the model has it and it is free; otherwise the first free of FRONT, BACK_R, BACK_L. The back seats count only with `has_back`.
  - `seat_out` is in input order, −1 for not drawn.
  - It returns how many have a seat. `n` may be anything; at most 3 sit.

- [ ] **Step 1: Write the failing tests:**
  - `test_door_map`:
    - model 68's (20, 17), (−20, 17) gives door 0 LF and door 1 RF;
    - a 4-door (16, 0), (−16, 0), (16, −10), (−16, −10) gives LF, RF, LR, RR.
  - `test_door_map_marker`:
    - a bus (18, 30), (−18, 30), (64, −20): the third gives −1;
    - rx 0 gives −1;
    - d = n gives −1.
  - `test_seat_pos`: on the cars v3 fixture's `testcar`:
    - DRIVER is (−0.40, 0.07, −0.26), FRONT (0.40, 0.07, −0.26), BACK_R (0.40, −0.90, −0.26) and BACK_L (−0.40, −0.90, −0.26), within 1e-6.
  - `test_seat_missing`: a model with only a front seat gives −1 for both back seats; with none at all, −1 for all four.
  - `test_door_swing`:
    - LF at frac 1, max 70: the point hinge + (0, −1, 0) goes to (h.x − sin 70°, h.y − cos 70°, h.z);
    - RF mirrors it in x;
    - frac 0 is the identity;
    - −1, 2 and NaN clamp to 0, 1 and 0.
  - `test_door_ease`:
    - from 0 toward frame 1 at dt 0.05: 0.125, then 0.25, then it stays;
    - from 0 straight to frame 4 at dt 0.1: 0.75, the one-frame bound;
    - closing, a frame a tick: shown 1.0, frame 3 at dt 1/30 gives 0.9167; then frame 2 gives 0.75;
    - −1 snaps to the target;
    - frame 9 clamps to 4.
  - `test_door_phase`. Each tuple is (st, f, tk, per, pulled) → (clip, phase), exact:
    - (6, 0, 0, 4, 0) → OPEN 0;
    - (6, 2, 2, 4, 0) → OPEN 0.5;
    - (6, 4, 3, 3, 0) → OPEN 1;
    - (6, 9, 0, 3, 0) → PULLOUT 0;
    - (6, 12, 3, 3, 1) → PULLOUT 1;
    - (6, 4, 0, 2, 1) → GETIN 0;
    - (6, 8, 2, 2, 1) → GETIN 1;
    - (6, 5, 0, 2, 0) → GETIN 0;
    - (6, 8, 2, 2, 0) → GETIN 1;
    - (7, 0, 0, 3, 0) → GETOUT 0;
    - (7, 4, 3, 3, 0) → GETOUT 1;
    - (7, 5, 0, 2, 0) → CLOSE 0;
    - (7, 8, 2, 2, 0) → CLOSE 1;
    - (9, 2, 0, 3, 0) → OPEN 0.4;
    - (9, 9, 0, 0, 0) → PULLOUT 1.

    These give −1: (6, 13, ...), (7, 9, ...), (9, 6, ...) and (2, 0, ...). With per 0, u is 0.
  - `test_anchor`: the seat (0.4, 0.07, −0.26) with root_end (0.79, 0.30, −0.46) gives (−0.39, −0.23, 0.20).
  - `test_key_scale`:
    - cached 0, now 0.19 → 0.19, stored;
    - then now 0.1915 or 0.25 → 0.19;
    - cached 0 with NaN or −1 → 0, and nothing is stored.
  - `test_seated_key`: (P, C, C) → P; (P, C2, C) → C.
  - `test_passenger_seats`:
    - with has_back 1, peds [p3, p1, p2] with pref [FRONT, BACK_L, −1], ascending p1 < p2 < p3, give [BACK_R, BACK_L, FRONT];
    - the same three in any input order give each ped the same seat;
    - with has_back 0, only one gets a seat (FRONT, the lowest pointer), and the result is 1;
    - n = 30 gives 3 seats and 27 × −1.
  - **Gated on `argv[2]` (the real peds cache) and `argv[3]` (the real cars cache).** They print the numbers they check.
    - `test_real_anchor_sides`: for `kuruma` and `police`, with anchors from each side's GETIN end:
      - A(DRIVER, LHS).x < the driver seat's x − 0.4 (it starts outside the left side);
      - A(FRONT, RHS).x > the front seat's x + 0.4.
    - `test_real_close_outside`: `CAR_close_LHS`'s first root is within 0.25 units of `CAR_getout_LHS`'s last. So CLOSE is the close from outside, after the get-out.
      - If this fails, change `g3pc_door_phase` so that st 7 f 5..8 holds GETOUT at 1, update `test_door_phase`, and note it in the ledger.
    - `test_real_shuffle_spans`: on `kuruma`, A = the driver seat − `CAR_shuffle_RHS`'s root end. A + its first root lies within 0.3 units of the front seat.
    - `test_real_clips_present`: every `g3pc_clip_name` is in the peds cache.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_peds3d_car --output-on-failure` through the slot. Expected: FAIL (no source yet).
- [ ] **Step 3: Implement.** No allocation.
- [ ] **Step 4: Run** the test, and once by hand with the real caches as `argv[2..3]`. Record the printed numbers in the ledger. Then the build gate. Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the doors, seats and car clips in pure C".

### Task 3: The game read for stage 2

**Files:**
- Modify `src/macos/gta2_view3d.m`, `src/macos/gta2_view3d_peds.h` (the structs only) and `src/macos/gta2_view3d_cars.h` (`v3d_car_t` only).

**Interfaces:**
- **`v3d_ped_t` gains these fields:**
  - `int frame, ticks, per`: the bytes Char+0x68, +0x70 and +0x71, as `sub_00497DF0` reads them, with the comparison at `0x00499061`. −1 when unread.
  - `int event, sub`: Char+0x0C and +0x10.
  - `uint32_t car; int door`: the car the ped works a door of, and the GTA2 door index.
    - Normally `ped+0x154` and the byte `ped+0x24C`.
    - When +0x154 is 0 and the state is 6, 7 or 9, it is the car of this frame's car sprites whose door user `car+0x14+16i` is the ped, with door = i. This is the cop's jack.
    - 0 and −1 for none.
  - `int pst, psub`: `ped+0x278` and `+0x27C`.
  - `int hp`: the word `ped+0x216`.
  - `int w238, w240`.
  - `int weapon`: the weapon type `[w+0x1C]`, read by the logic of `peds2.md` §4 without calling `sub_00434D70`.
    - The player: `[ped+0x15C]`, with the index the word +0x788 and the array +0x718 (`0x004A4870`).
    - In a car: −2.
    - Otherwise: flag 0x2000 ? +0x174 : flag 0x200 ? none : +0x170 (`0x00434E31..0x00434E4A`).
    - −1 none, −3 unreadable.
  - `float car_pos[3], car_heading; int car_ok`: the car's place, from its sprite `[car+0x50]`: +0x14 in Q14, and the word +0x00 through `v3d_heading_of_ang16`, as `place_of_sprite` reads it. The z is the ped's own.
  - `int8_t door_rx, door_ry; int door_pt_ok`: the CARI point of that door.
- **`v3d_car_t` gains these fields:**
  - `uint8_t door_frame[4]`: the bytes `car+0x0C+16i` (0 shut .. 4 open; `sub_00421A00`, `sub_00421A80`);
  - `int ndoors; int8_t door_rx[4], door_ry[4]`: the CARI list;
  - `uint32_t driver`: `car+0x54` (`sub_004221D0`).
- **The CARI list** of a model is read with `sub_004BF210`'s rule: `rec + 14 + rec[4]` with `rec = [[style+0x5C] + model·4]` (car_key's lookup). Its layout is `{u8 count; {i8 rx, i8 ry}[count]}`.
  - It is read once per model a level and cached in a static `[256]` table.
  - At most 4 points are kept, and a count above 4 is cut and said once.
- **`v3d_seated_t`**, in `gta2_view3d_peds.h`:
  - `uint32_t ped, car, key` (key from `g3pc_seated_key`);
  - `int remap, set, is_player, seat, pref_door`;
  - `float shade[3], alpha` (the car's).
- **The seated walk**, `static void seated_walk(void)`:
  - once a world tick (TICK16 changes);
  - the pool `[0x5E5BBC]`, its active list at +4, the next ped at `ped+0x160` (`sub_00403890`), at most 1024 steps, a cut said once;
  - it records the peds with `+0x16C != 0` (ped, car, remap +0x244, set +0x26C, door byte +0x24C) in a static `[1024]` table.
  - `int seated_of_car(uint32_t car, uint32_t driver, uint32_t out_ped[], int out_door[], int cap)` gives the passengers: table peds with that car that are not the driver.
- **The reads:**
  - The ped block widens to one checked read of `ped+0x154..+0x27F`. If it fails, the ped stays unread, as today.
  - The Char's +0x0C..+0x71 is one checked read.
  - All the rest are checked reads.

- [ ] **Step 1: Implement the reads.** Cite each address beside its read. Nothing is drawn differently yet, since `gta2_view3d_peds_draw` still gates on 0..2.
- [ ] **Step 2: Build gate.** Expected: every target builds and ctest passes. The reviewer checks that every new read is a `guest_read`, that every loop is bounded, and that nothing writes.
- [ ] **Step 3: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the door, seat, health and weapon fields read".

### Task 4: The doors swing, and each car's pose is kept for its people

**Files:**
- Modify:
  - `src/macos/gta2_view3d_cars.{h,m}`;
  - `src/macos/gta2_view3d_carfit.{c,h}`: `v3d_motion_t` gains `float door[4]`, −1 at every (re)start;
  - `tests/gta2_view3d_carfit_test.c`;
  - `src/macos/gta2_view3d.{h,m}`: `int gta2_view3d_check_word(const char *w)`, exporting `check_word`.

**Interfaces:**
- Consumes Task 2's `g3pc_door_map`, `g3pc_door_matrix`, `g3pc_door_ease` and Task 3's `v3d_car_t` door fields.
- Produces, for Task 5:
  - `typedef struct { float m[16]; float scale, scale_frame; const g3c_model_t *model; float door_frac[G3C_DOORS]; } v3d_car_pose_t;`
    - `m` is the car's model-to-world matrix as drawn (column-major, the fit scale in it).
    - `scale` is the car key's stable target, `g3pc_key_scale(&g_key_scale[key], this frame's fit scale)` (final review triage: one value per car key, never recomputed from the sprite). `g_key_scale` is zeroed in `cache_close`.
    - `scale_frame` is this frame's `g3c_fit` scale, the one in `m`.
  - `int gta2_view3d_cars_pose(uint32_t car, v3d_car_pose_t *out)`: 1 when the car was drawn as a model this frame. It comes from a static `[512]` table filled by `gta2_view3d_cars_draw` and emptied by `gta2_view3d_cars_frame`.
  - `#define V3D_DOOR_MAX_DEG 70.0f`.

- [ ] **Step 1: Write the failing test** `test_motion_door_reset` in `tests/gta2_view3d_carfit_test.c`: a new car's `door[]` are −1, and stay −1 after a 2-block jump. Run `ctest -R gta2_view3d_carfit`. Expected: FAIL.
- [ ] **Step 2: Implement:**
  - **The motion note:** `v3d_motion_note` resets `door[]`, and is called for every drawn car (radius 0 when it has no wheel).
  - **Door items:** `item_t` gains `int8_t door`, the `G3C_DOOR_*` of a part named `door_lf*`, `door_rf*`, `door_lr*` or `door_rr*`, else −1. It is set only when the model's `door_mask` has that bit.
  - **The stable scale:** the per-key cache `g_key_scale[KEYS]` (`KEYS` 512, as `g_keymodel`); keys past it use this frame's scale.
  - **Each frame, when both options are at GTA III:**
    - each GTA2 door i < `ndoors` maps by `g3pc_door_map`;
    - `door[g] = g3pc_door_ease(door[g], door_frame[i], dt)`, where dt is the game time since the car's last note;
    - `door_m[g] = mat · g3pc_door_matrix(m->door[g], g, door[g], V3D_DOOR_MAX_DEG)`.
  - **Drawing:** `draw_model` draws a door item with its `door_m`, and queues its glass with that matrix in `trans_t.m`. Unmapped doors stay shut.
  - **The pose:** `gta2_view3d_cars_draw` records the pose.
  - **The check:** line 590's `strstr(..., "peds")` becomes `gta2_view3d_check_word("peds")`.
- [ ] **Step 3: Run** `ctest -R gta2_view3d_carfit`, then the build gate. Expected: PASS. With either option off, the cars draw exactly as before: `door_m` is not used.
- [ ] **Step 4: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the GTA III doors swing with GTA2's".

### Task 5: The people at the door, the jacked driver, and the seated

**Files:**
- Modify:
  - `src/macos/gta2_view3d_peds.{h,m}`;
  - `src/macos/gta2_view3d.m`, in `draw_sprites` only: after the people loop, for each car with `model[i]`, the driver (`v3d_car_t.driver`) and `seated_of_car` give the `v3d_seated_t`s, then `gta2_view3d_peds_seated` is called.

**Interfaces:**
- Consumes:
  - Task 1's `g3p_act_*`, `g3p_slot_locals` and `g3p_world_mix`;
  - Task 2's `g3pc_*`;
  - Task 3's fields;
  - Task 4's `gta2_view3d_cars_pose`.
- Produces:
  - `int gta2_view3d_peds_seated(id<MTLRenderCommandEncoder> e, const v3d_seated_t *p)`: 1 when drawn.
  - A dispatch in `gta2_view3d_peds_draw` that Parts B and C extend. Its order:
    1. the car states (A);
    2. the falls (B);
    3. the combat (C);
    4. locomotion;
    5. anything else: the sprite, counted by state, as today.
  - `static void ped_submit(e, mi, pal, world, w)`: the skin draw and the shadow, shared by every branch.
  - `user[0]` holds Part A's memory: pulled, side, last seat, shuffled, and whether the ped was seated or in st 18 on its last frame.

- [ ] **Step 1: Implement the branches:**
  - **The old cache** (final review, Important 2): in `cache_open`, `g3p_missing(&g_c, part A's names, ...)`, where Part A's names are every `g3pc_clip_name`.
    - When it finds any, it says once: `[3d] peds: the cache lacks <names>; convert again for people stage 2 (python3 tools/gta3_xbox_peds.py convert <iso> <dir>); those states keep their sprites`.
    - A state whose clip is missing then keeps its sprite, counted `clip missing`. It never falls back to another clip.
    - Parts B and C add their own name lists to the same check.
  - **Locomotion** is states 0, 1 and 2, plus 5. The trace shows 5 is a hop between running and a stop (M); decision 8 draws it by speed, as stage 1 draws 0..2. It goes through `g3p_slot_locals` and `g3p_act_finish` with `G3P_ACT_LOCO`.
  - **The door, states 6, 7 and 9, with `p->car` set:**
    - The clip and phase come from `g3pc_door_phase`, with `pulled` kept in `user[0]`. The time is `g3p_once_time(clip, phase)` with `G3P_HOLD` and `G3P_ROOT_KEEP`.
    - The side and seat come from `g3pc_door_map` → `g3pc_seat_of_door` on the ped's CARI list.
    - **With a car pose that has that door and seat:**
      - the anchor is `g3pc_anchor(seat + (0, 0, V3D_SEAT_LIFT), root_end(GETIN for entries, the start of GETOUT for exits))`;
      - `w_now = car m · T(anchor) · S(k)`, with `k = slot scale / pose scale`;
      - the slot's scale is `g3p_scale_step(s, pose.scale, dt)`, with `pose.scale` the car key's cached target (Task 4). A 0 return skips the ped this frame, counted `no scale`;
      - k uses this frame's drawn scale, `pose.scale_frame`, so the ped's world size is exactly the slot's.
    - **Otherwise (decision 6):**
      - the same clip at the CARI door point (`car_pos` + (−rx / 64) · right + (ry / 64) · forward), facing the car's heading, at `V3D_PED_BLOCKS_PER_UNIT`;
      - with no CARI point, at the ped's own place;
      - counted as `door fallback`.
    - A −1 from `g3pc_door_phase` holds the last pose (`g3p_act_hold`).
  - **The jacked driver, st 8** — when `user[0]` says the ped was seated or in st 18 on its last frame, or the slot is new:
    - `car_jackedLHS` (the driver's side, door 0), phased by `g3p_game_phase(f, tk, per, 4)`, with `G3P_ROOT_DROP_XY` at the ped's GTA2 place. The game throws the victim at once (trace).
    - Any other st 8 is Part B's.
  - **Seated:**
    - `CAR_sit` for the driver and `CAR_sitp` for passengers, with `G3P_ROOT_KEEP` at the seat + (0, 0, `V3D_SEAT_LIFT`).
    - Passenger seats come from `g3pc_passenger_seats`, with pref from each ped's door.
    - The slot is the key's (`g3pc_seated_key`), with the model from `g3p_table_pick(remap, set, is_player, key)`.
    - No shadow is drawn.
  - **Shuffle (decision 2b):** a seated driver whose `user[0]` side is RHS, and who has not shuffled yet, plays `CAR_shuffle_RHS` at `act_age`, anchored at the driver seat − its root end, then `CAR_sit`.
  - **Constants:**
    - `V3D_SEAT_LIFT` is 0.0f GTA III units until Task 7 tunes it;
    - the scale target off a car is `V3D_PED_BLOCKS_PER_UNIT`.
  - **The 5 s line gains:**
    - door peds (on the 3D car, fallback);
    - victims;
    - seated (drivers, passengers);
    - not seated, by reason: no seat, past 3, the car not a model;
    - shuffles;
    - holds.
- [ ] **Step 2: Build gate.**
  - Expected: PASS, the stage-1 tests unchanged.
  - The reviewer checks:
    - no allocation in the draw;
    - with "3D people" on sprites, nothing new is called;
    - with "3D cars" on boxes, no seated ped is drawn.
- [ ] **Step 3: Commit:** "GTA3 people stage 2 for GTA2's 3D view: the doors worked, the jacked thrown out, and the driver and passengers seated".

### Task 6: The owner's live log, when it exists

**Files:**
- Modify (only if the log shows a difference):
  - `src/macos/gta2_peds3d_car.c` and `tests/gta2_peds3d_car_test.c`;
  - `.superpowers/sdd/peds2-research/trace-findings.md` (git-ignored).

- [ ] **Step 1: Look for the log.** `ls /Users/erik-martins/Desktop/recomp-new-worl/work/peds2/live*/run.log`.
  - If there is none: write "live log not yet: jack of a driven car, passenger doors 1–2 still from the traffic runs" in the ledger, and go to Task 7. This does not block anything.
- [ ] **Step 2: Tabulate it.** From `work/peds2`, run `python3 -I tab2.py live*/run.log --only seq`, `--only rel` and `--only doors`. Check two things:
  - **A jack of a car with its own driver:**
    - the victim is seated, then st 8 at the door's frame 4, as in car4 730;
    - the jacker runs f 9..12, then 4..8.
  - **Passengers entering or leaving by doors 1 and 2:** the rel x sign is −rx (right for door 1, left for door 2), as `g3pc_door_map` assumes.
- [ ] **Step 3: If either differs,** change the rule and its test (decision 8). Stop and report only if the door path itself is wrong. Add the rows to `trace-findings.md`.
- [ ] **Step 4: Build gate** if anything changed. Commit: "GTA3 people stage 2 for GTA2's 3D view: the car rules checked against the owner's session".

### Task 7: The game runs, tuned, measured and written up

**Files:**
- Modify:
  - `src/macos/gta2_view3d_cars.m` (`V3D_DOOR_MAX_DEG`) and `src/macos/gta2_view3d_peds.m` (`V3D_SEAT_LIFT`), only if tuned;
  - `docs/macos.md`, `docs/gta2-remaster-audit.md` (a dated section in Portuguese) and `docs/PROGRESS.md`;
  - `work/peds2/trace.sh` (git-ignored): an env `X` appended to the audit tool's arguments.

**Settings used below:**
- `S=/private/tmp/claude-501/s/141904988071/scratchpad/peds2-cache`;
- `X="--peds3d gta3 --peds3d-dir $S/peds --cars3d gta3 --cars3d-dir $S/cars"`;
- every run goes through the slot as `WT=<this worktree> X=... zsh work/peds2/trace.sh MODE NAME SECS`.

- [ ] **Step 1: The caches.** Check that `$S/peds` and `$S/cars` exist and that the cars cache's index starts `g3cars 3`. Otherwise convert them (Global Constraints).
- [ ] **Step 2: Captures** into `work/peds2/A-*/` from three runs: `car` (A-car, 140 s), `copjack` (A-cop, 140 s) and `runover` (A-run, 100 s). Check them by eye:
  - **the door:**
    - it opens outward, on its hinge, at ~70°;
    - adjust `V3D_DOOR_MAX_DEG` and the sign by eye if needed;
  - **the people:**
    - the player opens, pulls out and gets in (car4's 712..750);
    - the victim is thrown out;
    - the get-out (852..876);
    - the cop's jack (1086..1104);
  - **the seated:**
    - the driver is visible through the windscreen, with the bottom on the seat; tune `V3D_SEAT_LIFT` if needed;
    - the police car's crew sits;
  - **continuity:** no pop in size or place at the seat. Use 5 consecutive captures around tick 750.
- [ ] **Step 3: Honesty.** One `car` run with `--cars3d boxes` (A-box).
  - Expected:
    - the door clips run at the CARI point;
    - nothing swings;
    - nobody sits;
    - the 5 s line counts `door fallback`.
- [ ] **Step 4: The replay compare.** Run `car` twice, as `X` with `--peds3d gta3` and with `--peds3d sprites`, then `python3 tools/compare_gta2_replay.py A-car-spr A-car`.
  - Expected: 0 differing ticks.
- [ ] **Step 5: Leaks.** Run `leaks <pid>` at 100 s in a 130 s `car` run, with gta3 and with sprites.
  - Expected: the same count. The system's known XPC nodes are named.
- [ ] **Step 6: Fps.** In wil, at 1920x1080 and 3840x2160, with `--fps 120`:
  - 3 alternating runs of gta3 against sprites, on an idle machine;
  - the mean of the audit report's `fps_windows`, with the first window dropped.
  - Expected at 1080p: the mean with gta3 is at least 90% of the sprites' mean.
  - If it is not: do not draw passengers beyond the fog's end (decision 13), then measure again.
- [ ] **Step 7: Docs.**
  - `docs/macos.md`: what is drawn now; that doors and seats need both options; the limits:
    - the 4th+ passenger is not drawn;
    - no steering wheel;
    - boats and no-door models use the GTA2 point.
  - The audit doc: the measurements.
  - `PROGRESS.md`.
- [ ] **Step 8: Build gate,** then commit: "GTA3 people stage 2 for GTA2's 3D view: the cars part checked in the game, measured and written up".
