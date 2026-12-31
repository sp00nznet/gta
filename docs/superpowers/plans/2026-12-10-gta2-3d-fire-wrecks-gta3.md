# GTA2 in 3D, mode B: burnt cars, burning cars and GTA III fire — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the GTA2 3D view:
- a car that explodes is drawn charred and dented, from its own GTA III model;
- a smoking or burning car shows GTA III dents, and smoke or engine fire;
- GTA2's fire, smoke and explosion particles, and the flames on burning peds, are drawn with GTA III's particle textures.

**Architecture:**
- **Converter:** the cars converter writes a cache v2. It adds the `_dam` parts, paired with their `_ok` parts, the engine and exhaust points, and the particle textures.
- **Loader:** `gta2_cars3d.c` reads v1 and v2.
- **Effects module:** a new pure-C `src/macos/gta2_fx3d.{c,h}`. It classifies GTA2 particle frames, groups the big explosion's four quarters, and runs a fixed pool of draw-only engine particles.
- **Drawing:** `gta2_view3d_cars.m` draws the stages and the charring. A new `gta2_view3d_fx.m` draws the GTA III particles in place of the matched sprites.

**Tech Stack:** Python 3 standard library (converter); C11, Objective-C and Metal; CTest.

**Spec:** `docs/superpowers/specs/2026-12-10-gta2-3d-fire-wrecks-gta3-design.md` (approved on 10 Dec 2026). Research: `.superpowers/sdd/peds-research/gta2-car-fire-state.md` in the main checkout. It builds on `docs/superpowers/plans/2026-12-10-gta2-3d-cars-gta3.md` (cache v1, `g3c_*`, `car_key`).

**Starts:** after the mode B cars' final review is pushed.
- Task 2 (Python only) may run before that.
- People stage 1 runs on its own plan. When both touch `gta2_view3d.m`, this plan's game-side tasks go first (spec decision 11).

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. The Python is standard library only. No GPL code.
- **No game files in the repo or in releases.** The converter is for the user's own disc.
- **No logic changes:**
  - No write to guest memory.
  - `tools/compare_gta2_replay.py` reports 0 differing ticks with fx3d gta3, sprites and 3D off, with cars3d gta3 and boxes, walk, drive and the fire replay (Task 1), with F9 and option toggles.
- **No invented fire:** a GTA III effect is drawn only where GTA2 has its particle or flame sprite, or on a car whose `car+0x8C` stage, or wreck state, says so.
- **Optional and honest:**
  - ini `[game] fx3d=gta3|sprites` (default `gta3`); F10 item "3D effects", with "GTA III" and "Sprites" (GTA2 only). Log prefix `[3d] fx:`.
  - Charring and dents follow "3D cars".
  - With fx3d off, or no particle textures, the sprites are drawn exactly as today.
  - A v1 cache works: no dents, the engine point from the bbox, the particles as sprites, and one log line asking to re-run the converter.
- **Memory:**
  - `leaks` gives the same count on and off.
  - The engine particle pool is fixed at `G3FX_POOL = 512`. When it is full, the oldest is replaced, counted in the 5 s log.
- **Silent runs** (`GTA_AUDIO_MUTE=1`). Everything goes through `work/scripts/slot.sh`.
- **Build gate:** every target, `gta1` included, and the full ctest, before each C/CMake commit.
- **Commits:** English, the repo's style, no Co-Authored-By or tool attribution. Push after each task's review.
- **Addresses:** every GTA2 address is cited from the lift.
  - Wrecked: `MEM16(car+0x74) == 0x7D01` (`sub_0040F890`).
  - Stage: `MEM8(car+0x8C)`, 3 or 4 (`sub_00427180`).
  - BASE: `MEM16(MEM32(0x665B40)+0x8CA4)`.
  - 0xC5 first frame: `MEM16(MEM32(MEM32(0x665B40)+0xC5*4+0x87F4)+0x1E)`.
  - Ped on fire: `ped+0x21C & 0x1000000`.

## Cache format v2 (the interface between Task 2 and Task 3)

v2 is v1 (in the cars plan) with these changes only:

- **`index.txt`:**
  - The first line is `g3cars 2 <sha256>`.
  - New lines `fx <role> <texname>`, where `<role>` is in {`smoke`, `fire`, `explosion`, `flame`} and the textures are in `textures.bin`. Several lines per role are allowed, in phase order.
- **`.g3m` version = 2:**
  - After each part's name: `u8 dam` (1 if the part's name contains `_dam`), `u8 pad[3]` and `i32 pair`.
    - For a `_dam` part, `pair` is the index of its `_ok` part.
    - For an `_ok` part that has one, `pair` is the index of its `_dam` part.
    - Otherwise it is -1.
    - Pairs are matched by the name with `_ok` or `_dam` removed.
  - After the wheel block: `u32 nfx`, then nfx × (char[24] name, float pos[3]). The names are `engine` and `exhaust`.
    - They come from the model's dummies if present (GTA III names such as `exhaust`).
    - Otherwise from the bbox: the engine at (0, 0.75·max.y, 0.6·max.z), the exhaust at (0.5·min.x, min.y, 0.2·max.z).
- **What is kept:** `_dam` parts are now kept. `_lo` and `_vlo` are still dropped. The bbox stays over the non-`_dam` parts.

## Review Focus

1. **Car pointer reuse:** a wrecked car object reused for a new car. The new car must not keep the charring or the dents. State is read every frame, never latched. Pinned in Task 3 (`test_state_from_fields`) and Task 5's replay.
2. **Many burning cars** (a chain of explosions, a burning wreck yard): the pool caps at 512, replaces the oldest, and fps holds. Pinned in Task 3 (`test_pool_cap`) and Task 6's fps run with the fire replay.
3. **The big explosion's quarters arriving over different frames, or two explosions side by side:** each group draws once and none is lost. Pinned in Task 3 (`test_group_quarters`, `test_two_explosions`).
4. **A v1 cache, or a v2 without particle textures:** cars as before, particles as sprites, one log line. Pinned in Task 3's loader tests and Task 5's honesty runs.
5. **A city whose BASE differs** (ste, bil): BASE is read at run time, never 305. Pinned in Task 1's log (BASE per city) and Task 3 (`test_classify_base`).

---

### Task 1: The fire, read and logged (recon with a lasting log)

**Files:**
- Modify: `src/macos/gta2_view3d.m`:
  - at capture, for a type-8 sprite, store `rel = frame − BASE` (BASE read once per level);
  - for a type-4 sprite, store whether its frame is in the 0xC5 range;
  - for `K_CAR`, store `damage = MEM16(car+0x74)` and `stage = MEM8(car+0x8C)`;
  - add `GTA2_3D_CHECK=fire`: a per-second log of the cars with stage ≥ 3 or wrecked (damage, stage, `car+0xA9`) and a histogram of the type-8 rels seen near each, plus one line per big-explosion quarter (rel, position, frame number).
- Create: `work/fire/` key script and replay. The player shoots a parked car until it burns and explodes, in wil, ste and bil.
- Modify: `docs/gta2-remaster-audit.md` (the confirmed meanings, dated).

**Interfaces:**
- Produces (for Tasks 3 and 5):
  - `v3d_sprite_t` gains `int fx_rel` (-1 if none), `uint8_t flame`, `uint16_t car_damage`, `uint8_t car_stage`.
  - The settled range table: which rels are smoke, fire and explosion, and the phase length of each.
  - The quarter grouping rule (how far apart the four quarter sprites are, and over how many frames they arrive).
  - Whether a stage-4 car explodes by itself.
  - BASE in each city.

- [ ] **Step 1:** Make the key script and replay. Run it with `GTA2_3D_CHECK=fire` in the three cities.
- [ ] **Step 2:** Settle the names. Stage 3 should emit smoke rels (0x60..0x6E) and stage 4 fire rels (0x93..0xA2). If the log says otherwise, the stage → effect mapping follows the log (spec decision 5). Record it.
- [ ] **Step 3:** Record the quarter geometry and the BASE values in the ledger notes and in the audit.
- [ ] **Step 4:** Build gate. Commit: "GTA3 fire for GTA2's 3D view: the fire read and logged".

### Task 2: The converter's cache v2

**Files:**
- Modify: `tools/gta3_xbox_cars.py`, `tools/gta3_xbox/cache.py` (v2 writer and reader; v1 reader kept for tests) and `tests/gta3_xbox_cache_test.py`.

**Interfaces:**
- Produces:
  - cache v2, above;
  - `fixture <outdir>` writes v2: "testcar" gets a `bonnet_hi_dam` paired with `bonnet_hi_ok`, both fx points, and one `fx fire` texture;
  - `fixture-v1 <outdir>` writes the old fixture for the v1 tests.
  - The particle textures are picked from `particle.txd` on the disc by the implementer. GTA III's smoke, fire and explosion sprites are listed with their names in the task report. 2–6 per role, in phase order.

- [ ] **Step 1: Write the failing tests:**
  - `test_fixture_v2_roundtrip`;
  - `test_pairs`: `bonnet_hi_ok.pair` is the dam part's index and back;
  - `test_fx_points`: `engine` and `exhaust` are present;
  - `test_real_convert_v2`, gated on `GTA3_XBOX_ISO`:
    - line 1 `g3cars 2 `;
    - `banshee.g3m` has ≥ 4 `_dam` parts, each paired;
    - ≥ 1 `fx` line per role;
    - the folder is under 24 MB, and the size is reported.
- [ ] **Step 2: Run** `python3 -I -m unittest tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the tests. Convert into `build-macos/bin/gta3-cars/`, through the slot. Record the summary line and the size.
- [ ] **Step 5: Commit:** "GTA3 cars for GTA2's 3D view: the cache keeps the dents, the engine and the fire".

### Task 3: Loader v2, the stages and the fx module (pure C)

**Files:**
- Modify:
  - `src/macos/gta2_cars3d.{c,h}`: accept versions 1 and 2. `g3c_part_t` gains `uint8_t dam; int32_t pair;`, `g3c_model_t` gains `int has_engine, has_exhaust; float engine[3], exhaust[3];`, and `g3c_cache_t` gains the fx texture indices per role.
  - The table option `burnt` is added to `g3c_table_load` (`g3c_entry_t.burnt`).
- Create:
  - `src/macos/gta2_fx3d.h` and `src/macos/gta2_fx3d.c`;
  - `tests/gta2_fx3d_test.c` (CTest `gta2_fx3d`).
- Modify: `tests/gta2_cars3d_test.c` (v1 and v2 fixtures) and `CMakeLists.txt`.

**Interfaces:**
- **Car state:**
  - `int g3c_car_state(uint16_t damage, uint8_t stage)` returns G3C_INTACT, G3C_SMOKING, G3C_BURNING or G3C_WRECKED.
    - Wrecked if `damage == 0x7D01`.
    - Else by stage, 3 → SMOKING and 4 → BURNING, or as Task 1 settled.
  - `int g3c_part_drawn(const g3c_model_t *m, uint32_t i, int state)`:
    - INTACT: the non-dam parts.
    - SMOKING: `bonnet*` and `bump_front*` use their dam part when paired; others are non-dam.
    - BURNING and WRECKED: every paired part uses its dam part.
    - A part is never drawn together with its pair.
  - `int g3c_charred(int state, int burnt_entry)`: wrecked, or a `burnt` table entry.
- **The fx module:**
  - `int g3fx_classify(int rel, int *phase, int *len)` returns G3FX_NONE, G3FX_SMOKE, G3FX_FIRE, G3FX_EXPLOSION or G3FX_QUARTER, from Task 1's table.
  - `int g3fx_group_quarters(const g3fx_quarter_t *q, int n, g3fx_blast_t *out, int max)` merges quarters within Task 1's distance into one blast at their centre, sized to cover them.
  - `g3fx_pool_t` has a fixed `G3FX_POOL 512`:
    - `void g3fx_emit(g3fx_pool_t *p, int kind, const float pos[3], float now)` replaces the oldest when full and counts the replacements;
    - `void g3fx_step(g3fx_pool_t *p, float now)` handles age, rise (smoke 0.3 blocks/s), growth, alpha, and life 1.0 s;
    - `int g3fx_emit_rate(int state)` gives the particles per second: smoking 6 smoke; burning 10 fire + 4 smoke; wrecked 8 fire; intact 0.

- [ ] **Step 1: Write the failing tests:**
  - `test_open_v1_and_v2`: both fixtures open; v1 has no dam parts and no engine point.
  - `test_state_from_fields`: (0x7D01, any) → WRECKED; (20000, 3) → SMOKING; (0, 0) → INTACT; (100, 4) → BURNING.
  - `test_part_drawn`: per state on the fixture; ok and dam are never both drawn.
  - `test_table_burnt`: `72 kuruma burnt` parses with burnt = 1.
  - `test_classify_base`: rels at each range edge and just outside.
  - `test_group_quarters` and `test_two_explosions`.
  - `test_pool_cap`: 600 emits give 512 live and 88 replaced.
  - `test_pool_step`: a smoke particle rises 0.3 in 1 s and is dead after its life.
- [ ] **Step 2: Build and run** `ctest -R 'gta2_fx3d|gta2_cars3d'`. Expected: FAIL.
- [ ] **Step 3: Implement.** No allocation after open; ASan clean.
- [ ] **Step 4: Full build gate.** Commit: "GTA3 fire for GTA2's 3D view: the stages, the dents and the particles in C".

### Task 4: The wreck lines of the table

**Files:**
- Modify: `config/gta2-gta3-cars.txt` (keys 72..81 get a common GTA III saloon, `burnt`, with a `#` reason; each model still used at most twice, the Stretch excepted) and `tests/gta2_cars3d_test.c` (`test_real_table` passes).

- [ ] **Step 1:** Fill the lines. Run `ctest -R gta2_cars3d`. Commit: "GTA3 cars for GTA2's 3D view: the wrecks the game places, burnt".

### Task 5: Drawn in the 3D view

**Files:**
- Modify:
  - `src/macos/gta2_view3d_cars.m`: per car, `g3c_car_state` from the captured fields, then `g3c_part_drawn` and the charring (paint → (12,12,12), textures × 0.22, no env map, prelight × 0.5; tuned by eye, values in a comment). It emits engine particles at the model's engine point (or exhaust for smoke), transformed by the car's matrix, at `g3fx_emit_rate`.
  - `src/macos/gta2_view3d.m`: for sprites with `fx_rel` classified, or `flame`, set `model[i]` when the fx pass draws them. Quarters are collected for grouping.
  - `src/macos/gta_menu.c` and `src/macos/gta2_main.c`: "3D effects" and `fx3d`.
- Create: `src/macos/gta2_view3d_fx.m`: camera-facing quads with the role textures. Fire and explosion are additive; smoke uses SRCALPHA and INVSRCALPHA, far to near with the blended sprites. The size is GTA2 px / `V3D_PX_PER_BLOCK`, and the fade is the sprite's.
- Modify: `CMakeLists.txt`.

- [ ] **Step 1: Implement** as above. The quarters are drawn as one GTA III explosion per group. Unmatched sprites stay as they are.
- [ ] **Step 2: Captures** with the fire replay, in `work/f5/` (4–6 small PNGs): smoking, burning, the explosion, the charred wreck, a placed wreck (if a mission or level has one; else note it), a burning ped. Check by eye against the spec.
- [ ] **Step 3: Honesty runs:**
  - (a) a v1 cache: no dents, sprites for particles, one log line;
  - (b) fx3d=sprites: identical to today.
- [ ] **Step 4: Replay compare** (the fire replay, walk, drive; fx3d gta3, sprites and 3D off; F9 and option toggles). Expected: 0 differ. **Leaks** on and off. Expected: the same count.
- [ ] **Step 5: Build gate.** Commit: "GTA3 fire for GTA2's 3D view: burnt cars, burning cars and GTA III fire drawn".

### Task 6: Measured, soaked and written up

**Files:**
- Modify: `docs/macos.md` (the 3D cars part: dents, charring, the fire, the option, re-running the converter for v2, and the limits), `docs/gta2-remaster-audit.md` (dated, in Portuguese) and `docs/PROGRESS.md`.

- [ ] **Step 1:** Fps with the fire replay at the explosion (wil, 1080p and 4K, `--fps 120`), fx3d gta3 against sprites.
- [ ] **Step 2:** A 30-minute soak with a city change and repeated explosions (the fire script looped), `leaks` every 5 minutes. Expected: no growth.
- [ ] **Step 3:** Docs.
- [ ] **Step 4:** Full build gate. Commit: "GTA3 fire for GTA2's 3D view: measured, soaked and written up". Push after review.
