# GTA2 in 3D: GTA III's shadows under cars and people — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the 3D view, replace the hard black rectangle under GTA III cars with GTA III's soft `shad_car` texture, and add `shad_ped` straight under GTA III people.

**Architecture:**
- The cars converter also packs `shad_car` and `shad_ped` into `textures.bin`.
- A pure-C helper works out the four ground corners of a shadow quad.
- A small Metal file draws the quads in `draw_sprites`, before the models, with depth test on and depth write off.
- The old rectangle stays wherever the new shadow is not drawn.

**Tech Stack:** Python 3 stdlib; C11, Objective-C and Metal; CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-shadows-gta3-design.md` (approved 11 Dec 2026). Research: `.superpowers/sdd/shadows-research/shadows.md`.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. Python standard library only.
- **No game files in the repo.** The real conversion goes to scratch (`/private/tmp/claude-501/s/141904988071/scratchpad/shadow-cache/`), never into the user's `build-macos/bin`.
- **No logic change:**
  - no write to guest memory;
  - `tools/compare_gta2_replay.py` shows 0 differing ticks for walk, drive and fire, with fx3d gta3 and fx3d sprites;
  - nothing changes with 3D off.
- **The option:**
  - The new shadows follow "3D effects" (`fx3d=gta3`).
  - With `fx3d=sprites`, with boxes cars, with a sprite ped, or with a cache lacking the textures, today's drawing is unchanged.
  - A cache lacking the textures logs `[3d] cars: convert again for GTA III shadows` once.
- **Values pinned by the spec:**
  - strength 150/255, GTA III's midday `timecyc.dat` value;
  - the ped shadow straight down, with no sun offset;
  - no shadow if there is no ground within 2 levels below.
- **Memory:** `leaks` count unchanged, with no allocation per frame.
- **Machine and tests:**
  - silent runs with `GTA_AUDIO_MUTE=1`;
  - builds and game runs through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`;
  - build gate: all targets including `gta1`, and the full `ctest`.
- **Commits:** English, starting "GTA3 shadows for GTA2's 3D view: ...". No Co-Authored-By and no tool attribution.

## Review Focus

1. **A car on a slope or a block edge:** the quad follows the four ground heights. It does not float, and it is not cut. Pinned by `test_shadow_slope` and a capture.
2. **A car in the air:** the shadow stays on the ground; with no ground, there is none. Pinned by `test_shadow_no_ground`.
3. **An old v2 cache without the textures:** the old rectangle stays, with one log line. Pinned by an honesty run.
4. **Toggling "3D effects" or "3D cars" mid-game:** the new shadow and the old rectangle never show together. Pinned by a toggle run with captures.
5. **A crowd:** many peds, one quad each, without allocation or an fps drop. Pinned by the Task 2 fps table.

---

### Task 1: The shadows drawn

**Files:**
- Modify:
  - `tools/gta3_xbox_cars.py`: add `shad_car` and `shad_ped` from `models/particle.txd`, by name, the way the fire textures are added;
  - `tests/gta3_xbox_cache_test.py`: `test_real_convert` checks both names;
  - the fixture gains both names.
- Create:
  - `src/macos/gta2_view3d_shadow.c` and `.h` (pure C);
  - `src/macos/gta2_view3d_shadow.m` (Metal);
  - `tests/gta2_view3d_shadow_test.c` (CTest `gta2_view3d_shadow`, linking `gta2_view3d_map.c`).
- Modify:
  - `src/macos/gta2_view3d.m` (`draw_sprites`, around lines 1479-1485);
  - `src/macos/gta2_view3d_cars.m` (find the two textures at open);
  - `src/macos/gta2_view3d_peds.m` (report the drawn peds' feet positions);
  - `src/macos/gta2_view3d_shaders.metal.h`;
  - `CMakeLists.txt`.

**Interfaces:**
- `int v3d_shadow_quad(const v3d_dmap_t *m, float cx, float cy, float z, float heading, float half_len, float half_wid, float out[4][3])`
  - Returns 0 with the four corners counter-clockwise, each on `v3d_ground_z` at its own x,y near `z`, plus 0.01.
  - Returns -1 if any corner has no ground within 2 levels below `z`.
- The car's half sizes come from its model bbox × the fit scale, plus a margin. Measure the margin from GTA III's look, write it as a named constant with a comment, and report it.
- A ped's quad is a square of side `V3D_SHADOW_PED` blocks under the feet. The value is measured from the model width and written as a named constant.

- [ ] **Step 1: Write the failing tests:**
  - `test_shadow_flat`: heading 0 and π/2 on flat ground give the expected corners within 1e-4.
  - `test_shadow_slope`: on a synthetic slope block, the corners' z follows the slope.
  - `test_shadow_no_ground`: z 5 above empty columns gives -1.
- [ ] **Step 2: Run** `ctest -R gta2_view3d_shadow` through the slot. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - The shadow pipeline uses alpha blending with strength 150/255 × the texture alpha, multiplied by the 3D view's fog.
  - Depth test is on and depth write is off. It draws before the models.
  - The old rectangle is drawn only for cars that did not get the new shadow.
- [ ] **Step 4: Convert into the scratch cache** with `GTA3_XBOX_ISO` set, and run the Python test.
  - Take captures with that cache in `work/s1/`: a wil street with cars and people, a car on a slope, and a jump if one is reachable.
  - Run an honesty run with an old cache: the rectangle stays and the log line appears once.
  - Run a toggle run: F10 "3D effects" twice, with captures.
- [ ] **Step 5: Replay compare and leaks** as in the Global Constraints.
- [ ] **Step 6: Build gate.** Commit: "GTA3 shadows for GTA2's 3D view: GTA III's soft shadows under cars and people".

### Task 2: Measured and written up

**Files:**
- Modify:
  - `docs/macos.md`;
  - `docs/gta2-remaster-audit.md` (a dated section, in Portuguese);
  - `docs/PROGRESS.md`.

- [ ] **Step 1: Fps.** Measure at 1080p and 4K with `--fps 120`, in wil and ste: fx3d gta3 against sprites, 3 alternating runs each, with the first window dropped.
- [ ] **Step 2: Docs.**
  - Say that the car cache must be converted again for shadows.
  - State the limits: no building shadows, no sun offset, fixed strength.
- [ ] **Step 3: Build gate.** Commit: "GTA3 shadows for GTA2's 3D view: measured and written up".
