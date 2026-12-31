# GTA2 in 3D: GTA III's water — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the GTA2 3D view, draw the water (the floor's lids, z=0, whose tile the map animates) with GTA III's `water_old` texture from the user's disc: fixed to the world, scrolling slowly, opaque, lit like the lids. "Tiles" keeps today's animated tile.

**Architecture:**
- **Converter.** `tools/gta3_xbox_cars.py` also stores `water_old` of `models/particle.txd` in the cars cache's `textures.bin`, by name, as it stores the shadows.
- **Pure C.** A new pure-C module, `src/macos/gta2_view3d_water.{c,h}`, parses a map's ANIM records into the set of animated tiles and says whether a face is water.
- **The city.** `gta2_view3d.m` reads the level's ANIM from the game, puts the water faces in a 4th range of each chunk's buffer (`nwater`), and draws that range with a water pipeline from the city's shader library.
- **Texture and option.** A small `src/macos/gta2_view3d_water.m` binds the texture, which the cars' cache holds, and owns the option's log lines. The option is "3D water".

**Tech Stack:** Python 3 standard library; C11, Objective-C and Metal; CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-water-gta3-design.md` (approved by the owner on 11 Dec 2026, all recommendations). Research: `.superpowers/sdd/ao-water-research/notes.md` (scripts beside it).

**Starts:**
- Tasks 1 and 2 share no file and may run at once, Task 2 in its own worktree.
- Task 3 needs Task 2; Task 4 needs Tasks 1 and 3; Task 5 is last.

**Files shared with work in flight** (expect merge conflicts there; merge, never overwrite):
- `tools/gta3_xbox_cars.py`, `tests/gta3_xbox_cache_test.py`: the trains plan (`2026-12-11-gta2-3d-trains-gta3.md`, Task 3) changes the same summary and the same exact-stdout test.
- `src/macos/gta2_view3d.m`: the props plan (map faces, chunk rebuilds) and the peds2 trace. `chunk_build` and `draw_city` are touched here.
- `src/macos/gta2_view3d_shaders.metal.h`: the props and shadows libraries.
- `src/macos/gta2_view3d_cars.{m,h}`: the trains plan (`model_of`, the draw), peds2 Parts A–C, and the shadows already on main.
- `src/macos/gta_menu.c`, `src/macos/gta2_main.c`, `tools/audit_gta2_macos.py`, `tests/gta_menu_test.c`: the props plan's option. Check that the new menu id is still free.
- `CMakeLists.txt`, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`: every plan.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 (Apple Silicon) only, Metal only. No Vulkan, MoltenVK, DXVK, Wine, CrossOver or Rosetta. No new dependencies; the Python is standard library only, run with `python3 -I`.
- **Game logic:** visual only. Nothing changes in physics, collisions, scripts, missions or AI, and nothing writes to guest memory. Drowning stays the game's. `tools/compare_gta2_replay.py` reports 0 differing ticks with "3D water" on "GTA III" and on "tiles".
- **Other games:** GTA 1 and GTA London 1969/1961 do not change, and `gta1` still builds. The option exists only in GTA2's menu.
- **No game files in the repository or in releases.** `water_old` comes from the user's disc through the converter into the local cache. Real conversions go to `work/water/` (git-ignored), never into `build-macos/bin` before Task 5's install step.
- **No stubs, hacks or artificial returns.** A missing texture, cache or ANIM table means the tiles, with one log line saying why. No technique without information in the engine: no reflection, no transparency, no waves, no sea bed.
- **Values pinned by the spec:**
  - **Water** is a lid at z=0 (its corners at height 1 block) whose tile has an animation in the map's ANIM (and not a see-through flat lid, Task 2). The 608 above the floor (ste z 1–4, bil z 1–2) and the floor's other tiles stay tiles.
  - **Counts** (the real maps): wil **4942**, ste **5084**, bil **2607**.
  - **Scale:** one repeat of `water_old` per block (128 texels a block), `V3D_WATER_BLOCKS 1.0f`.
  - **Speed:** one cycle every 8 s of screen time, `V3D_WATER_CYCLE_S 8.0`.
  - **Tone:** `V3D_WATER_TONE 1.0f`. Task 5 may change it, with a capture.
  - **Same place and light:** the same height and place as today's lid. The lid's light level (0–3), the game's mean colour (tint) and the fog, as the other lids.
  - **Opaque:** depth is written, as today.
- **Names:**
  - ini `[game] water3d=gta3|tiles` (default `gta3`);
  - F10 item "3D water" with the choices "GTA III" and "Tiles", GTA2 only;
  - key-script command `host-water3d`;
  - audit tool flag `--water3d gta3|tiles`;
  - log prefix `[3d] water:`, and with an old cache, once: `[3d] water: convert again for GTA III water`.
- **Memory:** `leaks` gives the same count with the option on and off; no allocation per frame. The sampler and pipeline are made once, like the city's.
- **Machine and tests:**
  - every test and game run with `GTA_AUDIO_MUTE=1`;
  - every build and game run through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`;
  - build gate: every target builds, `gta1` included, and the full `ctest --test-dir build-macos` passes before each commit that touches C or CMake.
- **Owner's test batching (binding):** game runs (captures, replay compare, fps, `leaks`) happen once, in Task 5. Tasks 1, 2 and 4 do build, `ctest` and review only. Task 3 is a trace and runs the game.
- **Commits:** English, the repo's style, starting "GTA3 water for GTA2's 3D view: ...". No Co-Authored-By and no tool attribution. Stage only the task's files (`git add <paths>`, never `-A`).
- **Docs:** `docs/gta2-remaster-audit.md` sections are dated and in Portuguese; `docs/macos.md` and `docs/PROGRESS.md` in English.

## Review Focus

1. **"3D water" on "GTA III" with "3D cars" on boxes and "3D effects" on sprites:** the cars' cache is still opened for the water. With a cache from before this item, the tiles are drawn and the "convert again" line is said once. Pinned by Task 5's honesty runs.
2. **An ANIM that cannot be read, or is cut short:** nothing is water, the tiles are drawn everywhere, one log line, no crash. Pinned by `test_anim_truncated` and `test_anim_no_chunk` (Task 2).
3. **The 608 above the floor, and the floor's tiles the map does not animate:** both stay tiles. Pinned by `test_water_not_above_floor` and `test_water_needs_anim` (Task 2), and by the real counts.
4. **A session hours long:** the scroll stays smooth, with no float drift. Pinned by `test_water_phase` (Task 2), which uses a large time.
5. **F10 toggled mid-game, and the top-down check:** the water range changes pipeline with no mesh rebuild, and `GTA2_3D_CHECK=topdown` always compares the tile. Pinned by Task 4's draw rule and Task 5's toggle run.

---

### Task 1: `water_old` in the cars cache

**Files:**
- Modify: `tools/gta3_xbox_cars.py`; `tests/gta3_xbox_cache_test.py`.

**Interfaces:**
- Produces:
  - `WATER_TEXTURES = ("water_old",)`, taken from `models/particle.txd` by name in `env_map` (which then also returns the summary's water text).
  - The summary line after `shadows:` is one of:
    - `water: water_old from particle.txd`;
    - `water: none; not in particle.txd: water_old; the 3D view keeps the tiles`;
    - `water: none (no models/particle.txd); the 3D view keeps the tiles`.
  - The cache format does not change.

- [ ] **Step 1: Write the failing tests:**
  - `synthetic_disc`'s default particle list gains `water_old`.
  - `test_synthetic_convert`: 8 textures, `water_old` among the names, and the new line in the exact stdout.
  - `test_water_absent`: a particle.txd without it gives the "not in particle.txd" line and no such texture. No particle.txd gives the "(no models/particle.txd)" line.
  - `test_real_convert`: `water_old` is in `textures.bin`.
- [ ] **Step 2: Run** `python3 -I tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the tests, with `GTA3_XBOX_ISO` set for the real one, converting into `work/water/gta3-cars` through `slot.sh`. Expected: PASS, and the summary says `water: water_old from particle.txd`.
- [ ] **Step 5: Commit:** "GTA3 water for GTA2's 3D view: water_old in the cars cache".

### Task 2: Which faces are water (pure C)

**Files:**
- Create: `src/macos/gta2_view3d_water.h` and `src/macos/gta2_view3d_water.c`; `tests/gta2_view3d_water_test.c`.
- Modify: `CMakeLists.txt`, adding CTest `gta2_view3d_water` (the test links `gta2_view3d_water.c` and `gta2_view3d_map.c`, under ASan/UBSan). It runs from the source tree with `SKIP_RETURN_CODE 77`, as `gta2_view3d_map` does.

**Interfaces:**
- Consumes: `v3d_face_t`, `V3D_LID` and the GBMP chunk walk's layout (`gta2_view3d_map.{c,h}`); `V3D_TILES` (`gta2_view3d_tiles.h`).
- Produces:
  - `V3D_WATER_BLOCKS 1.0f`, `V3D_WATER_CYCLE_S 8.0`, `V3D_WATER_TONE 1.0f`, each with a comment giving its reason (the spec's decision 3; the tone measured in Task 5).
  - `int v3d_anim_bases(const uint8_t *anim, size_t len, uint8_t water[V3D_TILES])`.
    - It zeroes `water`, then marks each record's base tile. A record is u16 base, u8 rate, u8 repeat, u8 length, u8 spare, then u16 frames[length], back to back, with no count (the format note in `gta2_view3d_tiles.h`).
    - It returns the number of records. A record that runs past `len`, or a base ≥ `V3D_TILES`, returns -1 with `water` all 0.
  - `int v3d_anim_from_file(const uint8_t *gmp, size_t n, uint8_t water[V3D_TILES])`.
    - It finds the `ANIM` chunk of a GBMP file and passes it to `v3d_anim_bases`.
    - It returns 0 with nothing marked when the file has no ANIM, and -1 for a file that is not GBMP or has a chunk that overruns.
  - `int v3d_face_water(const v3d_face_t *f, const uint8_t water[V3D_TILES])` returns 1 iff `f->kind == V3D_LID`, `!f->flat` (a see-through lid keeps its class, so "Tiles" stays exactly today's), all four corners have z == 1.0f, and `water[f->tile]`.
  - `float v3d_water_phase(double seconds)` returns `fmod(seconds, V3D_WATER_CYCLE_S) / V3D_WATER_CYCLE_S`, in [0, 1), computed in double.

- [ ] **Step 1: Write the failing tests:**
  - `test_anim_bases`: records 608 (3 frames) and 700 (1 frame) return 2, with only 608 and 700 marked.
  - `test_anim_truncated`: a record that claims 5 frames but holds 2 returns -1, with nothing marked.
  - `test_anim_no_chunk`: a GBMP holding only a DMAP returns 0; bytes that are not GBMP return -1.
  - `test_water_lid_z0`: a lid with its corners at z 1 and tile 608 marked returns 1.
  - `test_water_needs_anim`: the same lid with tile 332 unmarked returns 0.
  - `test_water_not_above_floor`: tile 608 marked, a lid at z 4 (the lid of a z=3 block) returns 0, and a side face at z 0..1 returns 0.
  - `test_water_not_flat`: the z 1 lid with tile 608 marked and `flat` set returns 0.
  - `test_water_phase`: t = 0, 4, 8 and 1e6 + 2 give 0, 0.5, 0 and 0.25, within 1e-6.
  - **Real maps** (wil, ste, bil from `GTA2_DATA`, else `gta2-game/extracted/data`; exit 77 when none is found):
    - 608 is marked in each;
    - the water faces over all chunks (`v3d_chunk_faces` with the file's ANIM) are wil 4942, ste 5084 and bil 2607;
    - the test prints the counts by tile.

    If a count differs, do not change the number: stop and report the per-tile counts.
- [ ] **Step 2: Build and run** `ctest -R gta2_view3d_water` through `slot.sh`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build gate.** Expected: PASS. Commit: "GTA3 water for GTA2's 3D view: which faces are water, in pure C".

### Task 3: The game's ANIM at map build, traced (a trace, with a lasting log)

**Files:**
- Modify: `src/macos/gta2_view3d.m`:
  - `static int water_tiles_read(uint8_t out[V3D_TILES], char *src, size_t n)`, called in `map_update` when the map is made whole (`all`), before any `chunk_build`;
  - `chunk_build` counts `v3d_face_water` faces. The ranges and the drawing do not change yet.
- Modify: `docs/gta2-remaster-audit.md`: a dated section in Portuguese, "Vista 3D com a água do GTA III: a tabela ANIM do jogo, lida e registrada".

**Interfaces:**
- Consumes: Task 2's `v3d_anim_bases`, `v3d_anim_from_file` and `v3d_face_water`.
- Produces for Task 4: `water_tiles_read` filling `static uint8_t g_water[V3D_TILES]` at each map rebuild. It returns the record count, or -1 with all 0 and a reason in `src`.
- **The source is chosen in the lift** (`src/recomp/gen_gta2`), the first that holds, cited where it is read:
  1. The ANIM chunk kept by `sub_00464670`: `[map + 0x340]`, allocated by `sub_004059B0`, filled by `sub_00402FB0` and parsed by `sub_00464550`. Check which global holds `map` (the caller's ecx; is it `[0x662C08]`, whose +0 is the DMAP?), that the buffer lives through the level, and where its byte length can be read.
  2. The game's animation objects (`sub_004C3470`, base tile at +0x10, from `[0x671C0C]`'s pool), if the objects in use can be told apart.
  3. The level's own `.gmp` in the game's data folder, named by `level_name()`, through `v3d_anim_from_file`.
- Every guest read goes through `guest_read`; nothing is written.

- [ ] **Step 1: Read the lift** and choose the source. Write the addresses in a comment above `water_tiles_read`.
- [ ] **Step 2: Implement.**
  - One line per level: `[3d] water: the map's ANIM from <source>: N records; W water faces (608: n); g_anim[608] = t at the build`.
  - On failure, once: `[3d] water: no ANIM (<reason>); the water is drawn as tiles`.
- [ ] **Step 3: Build gate.**
- [ ] **Step 4: Trace run:** wil, ste and bil, 60 s each, through `slot.sh`, with the log. Expected: W is wil 4942, ste 5084 and bil 2607, as Task 2's file counts. Write in the audit section the source, the three lines, and whether `g_anim` alone could have marked the 608 at build time (the spec's builder check).
- [ ] **Step 5: Commit:** "GTA3 water for GTA2's 3D view: the game's ANIM read at the map's build and logged".

### Task 4: The water drawn, and the option

**Files:**
- Create: `src/macos/gta2_view3d_water.m`.
- Modify:
  - `src/macos/gta2_view3d.m`:
    - `chunk_t` gains `nwater`, and `chunk_build` gets a 4th pass for the water faces, after the flat two-sided ones; water faces leave passes 0–2;
    - `city_init` makes `g_water_pp` with `make_pp(dev, lib, @"v3d_water_vs", @"v3d_water_fs", 0, 0)`; a failure leaves the tiles and logs once, and the city is still made;
    - `uniforms()` sets `misc[2] = v3d_water_phase(now_s())` and `misc[3] = V3D_WATER_TONE`;
    - `draw_city` draws the water range;
    - the map's rebuild log counts the water range.
  - `src/macos/gta2_view3d_shaders.metal.h`:
    - in `k_v3d_src`, `v3d_water_vs` and `v3d_water_fs`;
    - the water vertex shader shares `v3d_vs`'s shading through one common function (so the lid light, tint and fog distance cannot drift), and passes the world x, y;
    - the fragment samples `texture2d<float>` at `texture(2)` with `sampler(1)` at `xy / V3D_WATER_BLOCKS + u.misc.z`, times `u.misc.w`, then `lit()`;
    - the constants are stringified from `gta2_view3d_water.h`.
  - `src/macos/gta2_view3d_cars.{m,h}`:
    - the cache is opened and kept while `cars3d || fx3d || water3d`, in `gta2_view3d_cars_start` and `gta2_view3d_cars_frame`; `g3c_retry_latch` takes `fx || water` as its second option;
    - `water_old` is looked up by name at `cache_open`, beside `shad_car`;
    - `int gta2_view3d_cars_water_texture(void)` returns -2 with no cache open, -1 when the cache lacks it, else its index.
  - `src/macos/gta_menu.c`: `g_water3d` (default 1); `int gta_menu_gta2_water3d(void)` and `void gta_menu_gta2_toggle_water3d(void)`; the ini read and write; the F10 item at `ID_WATER3D = 935`, or the next free pair if in-flight work took it. A bad value logs `[3d] water: water3d=%s is not gta3 or tiles; using gta3`.
  - `src/macos/gta2_main.c`: `host-water3d`, as `host-props3d`.
  - `tools/audit_gta2_macos.py`: `--water3d gta3|tiles` into the session's ini, with the cars' lines.
  - `tests/gta_menu_test.c`; `CMakeLists.txt` (`gta2_view3d_water.c` and `.m` in the GTA2 target).

**Interfaces:**
- Consumes:
  - Task 1's `water_old`;
  - Task 2's constants and `v3d_water_phase`;
  - Task 3's `g_water`;
  - `gta2_view3d_cars_texture(dev, i)`.
- Produces: `int gta2_view3d_water_bind(id<MTLRenderCommandEncoder> e)`. It returns 1 when "3D water" is "GTA III" and `water_old` is at hand, after setting fragment texture 2 and sampler 1. The sampler repeats, uses linear mips and anisotropy 4, and is made once. Otherwise it returns 0.
  - It logs once per change of state:
    - `[3d] water: GTA III water (water_old)`;
    - `[3d] water: tiles (the option)`;
    - `[3d] water: no GTA III cache open; the tiles are drawn`;
    - `[3d] water: convert again for GTA III water`.
- **The draw rule:** after the three passes, each visible chunk's water range is drawn:
  - with `g_water_pp` when `!check && g_water_pp && gta2_view3d_water_bind(e)`;
  - else with `g_pp[check][0]`, today's tile;
  - with cull `g_cull` and the depth written.

  The option is read each frame, so a toggle needs no rebuild.

- [ ] **Step 1: Write the failing test** in `tests/gta_menu_test.c`:
  - GTA2's menu has "3D water" with 2 choices, "GTA III" ticked;
  - choosing "Tiles" saves `water3d=tiles`, and starting again reads it back;
  - GTA1's menu has no "3D water".
- [ ] **Step 2: Build and run** `ctest -R gta_menu` through `slot.sh`. Expected: FAIL.
- [ ] **Step 3: Implement** to the interfaces above.
- [ ] **Step 4: Build gate.** Expected: PASS. Review the draw rule and the cache's open conditions against Review Focus 1 and 5. Commit: "GTA3 water for GTA2's 3D view: GTA III's water drawn, with the option".

### Task 5: Seen, measured and written up (the plan's one batch of game runs)

**Files:**
- Modify:
  - `docs/macos.md`: the GTA2 in 3D section covers "3D water", `water3d=`, converting again for the water, and the limits;
  - `docs/gta2-remaster-audit.md`: a dated section in Portuguese, "Vista 3D com a água do GTA III: medido e escrito";
  - `docs/PROGRESS.md`.
- Captures in `work/water/`.

- [ ] **Step 1: Captures** with `--cars3d-dir work/water/gta3-cars`, before ("Tiles") and after ("GTA III"):
  - the wil coast;
  - water under a bridge or pier, with lid light 2;
  - a ste water mirror at z 3 or 4, which stays a tile;
  - a night level, if the route reaches one;
  - a car falling into the water, if a route has one (the game is unchanged).
- [ ] **Step 2: The builder's checks**, each with its capture:
  - **The floor's other tiles:** what are wil 332 and 836, ste 572, 670 and 546, bil 938 and 559? If one is water with another look (shore foam), stop and report: it becomes water only by style and tile, with its capture, by the owner's word.
  - **The tone:** does open water with the light `water_old` shine brighter than the street? If so, set `V3D_WATER_TONE`, rebuild, run `ctest`, and take the capture again.
- [ ] **Step 3: Honesty and toggle runs:**
  - "3D cars" on boxes and "3D effects" on sprites, with "3D water" on "GTA III": the water still comes;
  - a cache from before Task 1: tiles, and the "convert again" line once;
  - F10 "3D water" toggled twice in play, with captures before and after;
  - `GTA2_3D_CHECK=topdown`: the water is compared as the tile.
- [ ] **Step 4: Replay compare:** walk (1037), drive (1483) and fire (1661 and 1712), each with "GTA III" and "tiles". Expected: 0 differing ticks.
- [ ] **Step 5: `leaks`** with the option on and off. Expected: the same count. **Fps:** 1080p and 4K with `--fps 120`, in a view with a lot of water, 3 alternating runs per option, the first window dropped.
- [ ] **Step 6: Install,** after every check passed and with the controller's go-ahead (other runs use the folder): `python3 -I tools/gta3_xbox_cars.py convert <iso> build-macos/bin/gta3-cars`.
- [ ] **Step 7: Docs.** State the limits: no reflection, no waves, no splash or wake, the 608 above the floor kept as a tile, and the other floor tiles as found.
- [ ] **Step 8: Build gate.** Commit: "GTA3 water for GTA2's 3D view: seen, measured and written up".
