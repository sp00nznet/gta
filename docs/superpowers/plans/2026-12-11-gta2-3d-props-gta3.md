# GTA2 in 3D, mode B: street props with the user's GTA III models — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the GTA2 3D view, replace three kinds of things with props from the user's own GTA III Xbox disc:
- **Lamp tiles:** stage 1, plus traffic lights if they are plain tiles.
- **Tree-canopy tiles:** stage 2.
- **Loose object sprites:** stage 3, cones, bins, boxes, barrels, hydrants, benches, barriers and wall phones, including their fallen and broken states.

**Architecture:**
- **Converter.** A stdlib Python converter, `tools/gta3_xbox_props.py`, writes a `gta3-props/` cache folder (format below). It reuses `tools/gta3_xbox`'s readers.
- **Placement, in pure C.** A pure-C module, `src/macos/gta2_props3d.{c,h}`, does four things:
  - loads the cache and the table;
  - places props for the whole map, grouping lamp pairs and canopy patches and checking the foot;
  - answers which map faces to skip;
  - gives a loose object's pose.
- **Metal pass.** A new file, `src/macos/gta2_view3d_props.m`, draws the placed props instanced, per model, with distance culling. It also replaces the billboards of mapped loose objects in the sprite pass, the way `gta2_view3d_cars.m` replaces car boxes.

**Tech Stack:** Python 3 standard library for the converter. C11, Objective-C and Metal for the runtime. CTest runs the C and Python tests.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-props-gta3-design.md`, approved on 11 Dec 2026.
- Research: `.superpowers/sdd/objects-research/gta2-objects.md` and `gta3-props.md`.
- Builder-check counts: `/private/tmp/claude-501/s/141904988071/scratchpad/check/` (`under.py`, `pair.py`).
- It builds on the cars and peds plans: `docs/superpowers/plans/2026-12-10-gta2-3d-cars-gta3.md` and `2026-12-10-gta2-3d-peds-gta3.md`.

**Starts:**
- Tasks 1 and 2 have no shared files and may run in parallel, Task 1 in its own worktree.
- Task 3 is runtime recon and may run alongside Task 1.
- Task 4 onwards runs in order.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 and Metal only. No new dependencies. The Python is standard library only.
- **Format sources:** public descriptions only (the GTAMods wiki for IDE, 2DFX and object.dat; librw/re3 behaviour descriptions). No GPL code is copied.
- **No game files in the repo or in releases:**
  - The output goes to `build-macos/bin/gta3-props/` or to a user path.
  - Before the final install, real conversions go to a scratch folder. Never write into the user's `build-macos/bin`.
- **No logic changes:**
  - Nothing writes to guest memory.
  - `tools/compare_gta2_replay.py` reports 0 differing ticks with props3d set to gta3, set to tiles, and with the 3D view off.
  - Props have no collision; they are drawing only.
- **Nothing invented, nothing doubled:**
  - A face or sprite is skipped only where its prop is actually drawn.
  - If the cache, the model or the GPU fails, the tile or card comes back.
  - A prop whose foot would land on road, in a solid block, off the map, or (for lamps) more than 1 block off the gap is not placed. The log counts it by reason.
- **Optional and honest:**
  - With the option off, the 3D view is byte-for-byte today's. Mesh hashes and faces are unchanged.
  - The same holds with a missing or invalid folder, and `[3d] props: ...` says why, once.
- **Memory:**
  - `leaks` gives the same count with props3d on and off.
  - No allocation per frame.
  - Placement buffers are sized at level load and rebuilt only when the map changes.
- **Silent tests:**
  - Every game run uses `GTA_AUDIO_MUTE=1`.
  - Builds and runs go through `zsh work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`.
- **Build gate:** every target builds, `gta1` included, and the full `ctest --test-dir build-macos` passes before each commit that touches C or CMake.
- **Names:**
  - ini settings: `[game] props3d=gta3|tiles` (default `gta3`) and `[game] props3d_dir=PATH` (default `gta3-props/` beside the ini);
  - F10 item "3D objects", with the choices "GTA III models" and "Tiles", GTA2 only;
  - audit tool flags: `--props3d gta3|tiles` and `--props3d-dir`;
  - log prefix: `[3d] props:`;
  - converter command: `python3 tools/gta3_xbox_props.py convert <iso> <outdir>`.
- **Scale:** `V3D_PED_BLOCKS_PER_UNIT` (0.1888 blocks per GTA III unit, `gta2_view3d_peds.h`). It is never stretched to fit.
- **Commits:**
  - in English and in the repo's style, starting "GTA3 street props for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution;
  - push to origin main after each task's review.
- **Addresses:** every GTA2 address used is checked in the lift and cited where it is used.

## Cache format v1 (the interface between Task 1 and Task 4)

All files are little-endian.

- **`index.txt`:**
  - the first line is `g3props 1 <sha256-of-iso>`;
  - then one line per prop: `prop <gta3name> <file>`.
- **`textures.bin`:** the cars' `G3TX` v1, written by `tools/gta3_xbox/cache.py`'s `TextureWriter`.
- **`<name>.g3o`:**
  - **Header:** `'G3OB'`, u32 version = 1, then float `bbox_min[3]` and `bbox_max[3]`. The box is the whole atomic's, in model space, +Z up, in GTA III units.
  - **Lights:** u32 `nlights`. Per light:
    - float `pos[3]` (model space);
    - u8 `rgba[4]`;
    - float `corona_size`, float `range`;
    - u32 `flash`.

    The values are the IDE `2dfx` entries for the model id, kept raw, in IDE order.
  - **Atomics:** u32 `natomics` (1 or 2). Per atomic:
    - u32 `role` (0 whole, 1 damaged);
    - u32 `nverts`, `nidx`, `nsub`;
    - `nverts` × 24-byte vertex: float `pos[3]`, float `uv[2]`, u8 `prelight rgba[4]`;
    - u16 `idx[nidx]`;
    - `nsub` × the cars' 20-byte sub-mesh (`g3c_sub_t`: first, count, tex, paint 0, envmap 0, rgba).
  - **Atomic roles:**
    - Each atomic is in its own geometry space, and the frame chain is ignored.
    - The damaged atomic is the first one whose IDE distance is not greater than the previous one's.
    - A real far LOD, such as `lamppost2`'s `_L1`, is dropped.
- **Textures:** looked up in the prop's own TXD first, then in `generic.txd`. A missing texture gives `G3C_NO_TEXTURE` and is listed in the summary.

## Table format (the interface between Tasks 4, 5, 8 and 9)

The file is `config/gta2-gta3-props.txt`, with `#` comments.

- **Tile lines:** `tile <style> <tile> <one|pair|patch> <model>[,<model>...] <lamp|trunk> [at <u> <v>] [pole <u> <v>] [below <tile>[,<tile>...]] [yaw <deg>] [heads <u> <v> [<u> <v>]]`
  - `<style>` is `wil`, `ste` or `bil`.
  - `at` and `pole` are the lamp point and the pole point, in the tile's own space (0..1, before the face's flip and rotation). They are required for `lamp`.
  - A list of models is picked stably by a hash of the group's first cell.
  - `heads` (Task 11, added 2026-12-12) gives the one or two points, in the same tile space, where a lamp the fit refuses hangs its GTA III head with no pole (ste 96 and bil 576 hang two). Without it the head hangs at `at`, or for a `pair` at the mean of the group's tiles. It is for `lamp` lines only, and two points only on a `one` line.
- **Object lines:** `object <gta2model> <gta3model> <whole|damaged|falling|lying|hide|signal> [yaw <deg>]` (Ruling AB, added in Task 9)
  - `yaw` turns the model about its vertical before the pose's tilt, from its +X toward its +Y, -360..360. `hide` and `signal` take no yaw. A line has 4 tokens, or 6 with `yaw <deg>`.
  - `signal` is the traffic light's housing (kind 170). It is placed by `g3o_signal_fit` on the live map, not by `g3o_object_matrix`. Its lamp bar (kind 255) has no line: its frame lights the model's matching lamp (Ruling AA).

## Review Focus

1. **The map changes in play**, for example when a block is destroyed or a mission alters the map. A chunk hash changes, and placement and skips are rebuilt, so the map is left with no hole and no doubled prop. Pinned in Task 4 (`test_place_rebuild`) and in Task 6's run.
2. **Ragged groups:**
   - lamp tiles in chains of 3, for example ste 55;
   - a pair split across a 16×16 chunk edge;
   - a lone tile from a `pair` line;
   - a canopy patch with one blocked tree.

   Grouping is deterministic and complete. Pinned in Task 4 (`test_pair_chain`, `test_pair_chunk_edge`, `test_patch_all_or_none`).
3. **The option toggled mid-game.** The F10 "3D objects" toggle rebuilds the mesh both ways, so it never shows a hole or a tile and a prop together. Pinned in Task 6's toggle run, with captures before and after.
4. **A missing, old, foreign or partial cache, or a table naming a model the cache lacks:** tiles and cards stay, one reason line is logged, and nothing crashes. Pinned in Task 4's open tests and Task 6's honesty runs.
5. **A loose object's sprite reused for another kind.** The +8 of a type 8 sprite or a non-object sprite is never read. A model id not in the table keeps the card. Pinned in Task 4 (`test_object_pose_unknown`) and Task 9's gate on the sprite type.

---

### Task 1: The props converter and its cache

**Files:**
- Create:
  - `tools/gta3_xbox_props.py`;
  - `tools/gta3_xbox/ide.py` (objs/tobj/2dfx lines; object.dat parsing is not needed);
  - `tools/gta3_xbox/propnames.txt` (the candidate list from `gta3-props.md` §2, names only).
- Modify: `tools/gta3_xbox/cache.py` (the `g3props` writer and reader).
- Create: `tests/gta3_xbox_props_test.py` (CTest `gta3_xbox_props`).

**Interfaces:**
- Consumes:
  - `xdvdfs.Disc`, `img.unpack_xbox` and `rw.read_clump`;
  - `txd.read_txd` and `cache.TextureWriter`.
- Produces:
  - **`convert <iso> <outdir>`:** writes format v1 atomically (write `<outdir>.tmp`, then rename). It prints `converted N props, L lights, T textures; skipped: <name> (<reason>)...`.
  - **`fixture <outdir>`:** writes a cache with no disc. It holds:
    - `testlamp`: 1 atomic, one light at (2, 0, 5), and a box with z from -3 to 3;
    - `testcone`: 2 atomics, whole and damaged;
    - `testtree`: 1 atomic;
    - one BGRA8 texture.
  - **Python access:** `cache.read_props(folder)` returns `{name: PropModel}`.

- [ ] **Step 1: Write the failing tests:**
  - `test_fixture_roundtrip`: write the fixture, read it back, and it is equal.
  - `test_atomic_rename`.
  - `test_ide_2dfx_synthetic`: a 2dfx light line parses to pos, rgba, corona and flash.
  - `test_damaged_rule`:
    - distances (59, 58) give roles (0, 1);
    - (78, 250, 60) keeps 0 and 1, with `_L1` dropped as the LOD, and `_L2` becomes damaged;
    - (55,) gives (0,).
  - `test_real_convert`, gated on `GTA3_XBOX_ISO`:
    - `index.txt` starts with `g3props 1`;
    - every name in `propnames.txt` is either converted or listed as skipped with a reason;
    - `lamppost1`, `doublestreetlght1` and `trafficlight1` each have ≥ 1 light;
    - `trafficcone` has 1 atomic and `lamppost1` has 2;
    - every sub-mesh has envmap 0;
    - the folder is under 3 MB.
- [ ] **Step 2: Run** `python3 -I -m unittest tests/gta3_xbox_props_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - The prelight is kept as is.
  - A second UV set is ignored.
  - `glass1` missing from `newsstand1` is a listed missing texture, not a failure.
- [ ] **Step 4: Run the tests.** Then convert once into `/private/tmp/claude-501/s/141904988071/scratchpad/props-cache/` and record the summary line. Expected: exit 0.
- [ ] **Step 5: Commit:** "GTA3 street props for GTA2's 3D view: the converter and its cache".

### Task 2: One textures.bin reader in C

**Files:**
- Create: `src/macos/gta2_g3tex.{c,h}`.
- Modify:
  - `src/macos/gta2_cars3d.{c,h}` and `src/macos/gta2_peds3d.{c,h}`: use the shared reader and delete their copies;
  - `CMakeLists.txt`.

**Interfaces:**
- Produces:
  - `int g3t_load(g3t_set_t *s, const char *dir, char *why, size_t n)`;
  - `void g3t_free(g3t_set_t *s)`.

  `g3t_set_t` holds `ntextures`, `g3c_texture_t *textures` and the blob. It has the same rules and messages as `gta2_cars3d.c`'s `load_textures` today. The type `g3c_texture_t` keeps its name.

- [ ] **Step 1:** Move the code. No behaviour change.
- [ ] **Step 2: Build gate.** `ctest` must pass with the cars and peds tests unchanged, including their truncated and bad-version textures cases.
- [ ] **Step 3: Commit:** "GTA3 cars and people for GTA2's 3D view: one textures.bin reader".

### Task 3: The map's furniture, read and logged (recon with a lasting log)

**Files:**
- Modify: `src/macos/gta2_view3d.m`:
  - add `const char *v3d_style_name(void)`, which returns `"wil"`, `"ste"`, `"bil"` or NULL. It is found from what the game loaded, for example the style file it opened or a hash of the style's TILE chunk. The recon decides which, and cites it.
  - add `GTA2_3D_CHECK=props`, which logs:
    - once per level: the style name and the counts of floating lids by tile;
    - every 1 s: each visible type 4 or 5 sprite, with `[spr+8]`, `[obj+0x18]` (the model), `[obj+0x0C]` (the animation frame) and its position.
- Create: `<this plan's workspace>/task-3-findings.md`, untracked.
- Modify: `docs/gta2-remaster-audit.md`, a dated section in Portuguese.

**Interfaces:**
- Produces, for Tasks 5 and 9:
  - `v3d_style_name()`;
  - **The traffic light finding:** a plain tile (and its ids), an animated tile (ANIM chunk), or none.
  - **Pole sides:** for each lamp tile in wil (203, 737), ste (55, 891, 892) and bil (830, 886), whether the flat sides in the column below it are the GTA2 pole. Cover 194 in wil, 832 under 886 in bil, and 990 and 112 under 891 and 892 in ste. Back each with an image.
  - **Each lamp tile's lamp and pole points** (`at`, `pole`), measured on the tile image, and whether its pair is one lamp or two. Use `t203x4.png` and `lamp_tiles.png` in the scratch folder.
  - **The cone chain, confirmed at runtime:** 3 → 155 → 53 near ste (51, 162). Also the frame field that gives the fall fraction.

- [ ] **Step 1:** Run wil, ste and bil for 60 s each with `GTA2_3D_CHECK=props`, then a ste drive through the cones. Record the logs.
- [ ] **Step 2:** Take the tile images and make captures. Settle the points, the pole sides and the traffic light.
- [ ] **Step 3:** Build gate. Commit: "GTA3 street props for GTA2's 3D view: the map's furniture read and logged".

### Task 4: Loader, table, placement and pose (pure C)

**Files:**
- Create:
  - `src/macos/gta2_props3d.h` and `src/macos/gta2_props3d.c`;
  - `tests/gta2_props3d_test.c` (CTest `gta2_props3d`). It runs `gta3_xbox_props.py fixture` first and links `gta2_view3d_map.c`.
- Modify:
  - `src/macos/gta2_view3d_map.{c,h}`: add `size_t v3d_chunk_faces_skip(const v3d_dmap_t *m, int cx, int cy, int (*skip)(void *ctx, int x, int y, int z, int kind), void *ctx, v3d_face_t *out, size_t cap)`. `v3d_chunk_faces` calls it with `skip = NULL`, so its output is unchanged.
  - `CMakeLists.txt`: the GTA2 target and the test only.

**Interfaces:**
- Consumes: cache format v1, the table format, `v3d_block`, `v3d_ground_z`, `g3t_load` and `V3D_PED_BLOCKS_PER_UNIT`.
- Produces:
  - **Cache:**
    - `int g3o_open(g3o_cache_t *c, const char *dir, char *why, size_t n)`, with the same rules as `g3p_open`;
    - `void g3o_close(g3o_cache_t *c)`;
    - `const g3o_model_t *g3o_model(const g3o_cache_t *c, const char *name)`.
  - **Table:**
    - `int g3o_table_load(g3o_table_t *t, const char *path, char *why, size_t n)`;
    - `const g3o_tile_rule_t *g3o_tile_rule(const g3o_table_t *t, const char *style, int tile)`;
    - `const g3o_obj_rule_t *g3o_obj_rule(const g3o_table_t *t, int gta2model)`.
  - **Placement:**
    - `int g3o_place_map(g3o_place_t *p, const v3d_dmap_t *m, const g3o_table_t *t, const char *style, const g3o_cache_t *c)` returns the instance count.
    - `p` holds:
      - the instances: model, atomic, a 3×4 world matrix, and the owner chunk;
      - a skip bitmap per (x, y, z, kind) for each replaced lid and each `below` side;
      - the reason counts: `placed`, `road`, `solid`, `offmap`, `height`, `nomodel`, `patch_partial`.
    - `p` is preallocated by `g3o_place_init(p, max_instances)`. A full pool counts `full` and places nothing more.
    - `int g3o_skip(void *p, int x, int y, int z, int kind)` is the callback for `v3d_chunk_faces_skip`.
  - **Rules (from the spec):**
    - **Floating lid:** a block above its column's ground whose four sides are tile 0, with a lid, slope 0 and ground type 0.
    - **Pairs:** pair each tile with its same-tile neighbour at the same z, scanning by y then x and pairing greedily. A leftover tile is a lone `one`.
    - **Lamp fit:**
      - The model is turned so that (light − origin) in xy points along (at − pole), after the face's flip and rotation.
      - It is moved so that the light lands on the lamp point. The lamp point is the mean of the pair's points; a model with 2 lights matches its two lights to the two points.
      - The foot is the model's `bbox_min.z` on `v3d_ground_z` at the pole's xy.
      - The ground must be pavement or field. No solid block may lie between the ground and the lid at the pole.
      - |the light's world z − the lid's z + 1| must be ≤ 1 block.
    - **Patches:**
      - Patches are 4-connected same-rule tiles.
      - The trees go on a grid of 2×2 cells at even x and y. A grid cell gets a tree if ≥ 2 of its 4 tiles are in the patch.
      - The trunk goes at the cell's centre, on the ground. There is no height rule.
      - A patch with any refused tree places none (`patch_partial`).
  - **Loose object pose:** `int g3o_object_pose(const g3o_table_t *t, const g3o_cache_t *c, int gta2model, float fall, g3o_pose_t *out)`.
    - It returns 0 when there is no rule, or the model is missing, so the card stays.
    - `out` gives the model, the atomic and the tilt. `lying` is 90°. `falling` is 90° × `fall` (0..1). `hide` means draw nothing and skip the card.
    - The tilt is about the axis perpendicular to the sprite's heading.

- [ ] **Step 1: Write the failing tests**, on small synthetic `v3d_dmap_t` maps built in the test.
  - **Cache and table:**
    - `test_open_fixture`;
    - `test_open_missing`, `test_open_truncated` and `test_open_bad_version`;
    - `test_table_parse`, including a bad line that reports its line number.
  - **Faces:**
    - `test_faces_skip_null_same`: `v3d_chunk_faces_skip` with NULL gives the same faces as `v3d_chunk_faces`.
    - `test_faces_skip_lid`: the skipped lid is missing and nothing else is.
  - **Lamp placement:**
    - `test_place_lamp_rotations`: for all 4 rotations × 2 flips, the light lands on the lamp point within 1e-4 and the foot is on the ground.
    - `test_place_refuse`: road under the foot, a solid block in the way, off the map, and the height off by 1.5 blocks. Each case is counted by its reason and adds no skip.
    - `test_pair_chain`: 3 in a row give 1 pair and 1 lone tile.
    - `test_pair_chunk_edge`: a pair across x = 15/16 gives one instance and two skipped lids.
  - **Patches:** `test_patch_grid` and `test_patch_all_or_none`.
  - **Rebuild:** `test_place_rebuild`: after a lid changes in the map, placing again follows it.
  - **Loose objects:**
    - `test_object_pose`: covers whole, damaged, lying, falling at 0.5 and hide.
    - `test_object_pose_unknown`.
- [ ] **Step 2: Build and run** `ctest -R gta2_props3d` through `slot.sh`. Expected: FAIL.
- [ ] **Step 3: Implement.** No allocation after open and place-init. Nothing may leak on any error path; the test target uses ASan.
- [ ] **Step 4: Full build gate.** Expected: pass.
- [ ] **Step 5: Commit:** "GTA3 street props for GTA2's 3D view: the cache, the table and the placement in C".

### Task 5: Stage 1 table: lamps, and traffic lights if plain tiles

**Files:**
- Modify: `config/gta2-gta3-props.txt`.
- Modify: `tests/gta2_props3d_test.c`, adding `test_real_props_table`. It checks that the shipped file parses and that every model is in `tools/gta3_xbox/propnames.txt`.

- [ ] **Step 1: Fill the `tile` lines** for the lamp tiles from Task 3, with `at`, `pole`, `below` and a `#` reason for each.
  - wil 203 is `pair`, and 737 is `one` or `pair` as the image shows.
  - Add ste and bil lamps. The tall ones will be refused by the height rule, as the owner accepted.
  - The traffic light gets a line only if Task 3 found a plain tile. Otherwise its finding goes in a `#` line.
- [ ] **Step 2: Run** `ctest -R gta2_props3d`.
- [ ] **Step 3: Commit:** "GTA3 street props for GTA2's 3D view: the lamps' table".

### Task 6: Stage 1 drawn

**Files:**
- Create: `src/macos/gta2_view3d_props.m` and `.h`. The instanced prop shader goes in `src/macos/gta2_view3d_shaders.metal.h`.
- Modify:
  - `src/macos/gta2_view3d.m`:
    - the map mesh uses `v3d_chunk_faces_skip(..., g3o_skip, &place)` when props are on;
    - placement runs at level load and again when any chunk hash changes, and the affected chunks are rebuilt;
    - the props are drawn after the opaque city faces.
  - `src/macos/gta_menu.c` and `src/macos/gta2_main.c`: "3D objects", `props3d` and `props3d_dir`, with start, exit and a toggle that rebuilds the mesh, as `cars3d` has.
  - `tools/audit_gta2_macos.py`: `--props3d` and `--props3d-dir`.
  - `CMakeLists.txt`.

**Interfaces:**
- Consumes: Tasks 2–5.
- Produces:
  - `void gta2_view3d_props_start(void)` and `void gta2_view3d_props_stop(void)`;
  - `void gta2_view3d_props_draw(id<MTLRenderCommandEncoder> e, const float eye[3], ...)`;
  - `int gta2_view3d_props_object(id<MTLRenderCommandEncoder> e, const v3d_obj_t *o)`, which Task 9 uses.

- [ ] **Step 1: Implement.**
  - Each model's GPU buffers are made once.
  - Instance buffers are built per placement, with one instanced draw per model and atomic.
  - Distance culling uses the 3D view's fog end.
  - **Light:**
    - the cars' prelight plus the ambient rule, with the same factor;
    - multiplied by the scene tint and by the light level of the ground lid at the foot;
    - no sun term.
  - Texture alpha is cut or blended as the cars do.
  - Logs:
    - one line at open;
    - one line per level with the counts by reason;
    - every 5 s under `GTA2_3D_CHECK=props`, the props drawn.
- [ ] **Step 2: Captures** in `work/o6/`:
  - a wil street with arm lamps and wire lamps;
  - a ste corner and a bil corner.

  Check by eye: no pole in the road, floating, doubled or through a wall, and no hole where a tile was.
- [ ] **Step 3: Toggle and honesty runs:**
  - F10 "3D objects" toggled twice in play, with captures before and after;
  - a missing folder;
  - a truncated `.g3o`.

  Expected: tiles come back, one reason line is logged, nothing crashes.
- [ ] **Step 4: Replay compare.** Run props3d gta3, tiles, and 3D off, on the walk and drive routes, with F9 and the option toggled. Expected: 0 differ. **Leaks:** run with props3d on and off. Expected: the same count.
- [ ] **Step 5: Build gate.** Commit: "GTA3 street props for GTA2's 3D view: the lamps drawn with the user's GTA III models".

### Task 7: Stage 1 measured and written up

**Files:**
- Modify:
  - `docs/macos.md`: a "3D objects from your GTA III" section covering converting, the option and the stage-1 limits;
  - `docs/gta2-remaster-audit.md`: a dated section in Portuguese;
  - `docs/PROGRESS.md`;
  - `README.md`: the "In progress / next" list.

- [ ] **Step 1: Fps table.**
  - Cities: wil, ste and bil.
  - Resolutions: 1080p and 4K.
  - Settings: `--fps 120`, with cars3d gta3 and peds3d gta3.
  - Compare props3d gta3 against tiles: 3 runs per option, alternating, with the first window dropped.
- [ ] **Step 2: Soak.** Run for 30 minutes with a city change and the option toggled, taking `leaks` every 5 minutes. Expected: no growth and no crash.
- [ ] **Step 3: Docs.** State the limits:
  - the tall ste and bil lamps are refused, with their counts;
  - there are no lights yet;
  - the traffic light finding.
- [ ] **Step 4: Build gate.** Commit: "GTA3 street props for GTA2's 3D view: the lamps measured, soaked and written up".

### Task 8: Stage 2, trees

**Files:**
- Modify: `config/gta2-gta3-props.txt`, adding `patch` lines for wil 856, ste 526, bil 219 and any other canopy tiles Task 3 lists, with `veg_tree*` and `pinetree*` chosen by size. Also update the docs and PROGRESS.

- [ ] **Step 1: Fill the lines.** Run `ctest -R gta2_props3d`.
- [ ] **Step 2: Check in the game:**
  - captures of a wil park, a ste field and a bil park, in `work/o8/`;
  - the counts of trees placed and patches refused;
  - fps, 3 alternating runs at 1080p and 4K in ste, the city with the most canopy (1,449 tiles).
- [ ] **Step 3: Check the replay and leaks**, as in Task 6. Commit: "GTA3 street props for GTA2's 3D view: the trees".

### Task 9: Stage 3, loose objects

**Files:**
- Modify:
  - `src/macos/gta2_view3d.m`: for sprites of type 4 and 5 only, read `obj = [spr+8]`, `model = [obj+0x18]` and the fall frame from Task 3, with the checked guest read. Then call `gta2_view3d_props_object` instead of drawing the card when it returns 1.
  - `config/gta2-gta3-props.txt`: the `object` lines, from Task 3 and the research §4. Cover cone, bin, bin lid, crates and boxes, the oil drum (barrel), hydrant, hydrant lid, bench, barrier, tyre if a GTA III tyre exists, and the wall phone (`phonebooth1`).
  - `src/macos/gta2_view3d_props.m`: the per-object draw, with the pose from `g3o_object_pose`.

- [ ] **Step 1: Implement.**
  - A type 8 sprite, or any other type, is never read through +8.
  - Unknown models keep the card, and the 5 s log counts them by model id.
- [ ] **Step 2: Captures:**
  - ste's cones standing, then knocked over;
  - a wall phone;
  - a mission crate, if one is reachable in a scenario.
- [ ] **Step 3: Replay compare.** Include a ste cone route.
- [ ] **Step 4: Leaks**, then the build gate. Commit: "GTA3 street props for GTA2's 3D view: the loose objects, fallen and broken".

### Task 9b: Stage 3, pickups, tokens, skulls, mine, oil and object shadows

Added on 2026-12-11 after the owner moved these out of "out of scope" (spec, stage 3, "Coletáveis e chão").

**Files:**
- Modify: `tools/gta3_xbox_props.py` and `tools/gta3_xbox/propnames.txt`: also convert the weapon models from `default.ide` (`colt45`, `uzi`, `ak47`, `m16`, `shotgun`, `rocketla`, `flame`, `molotov`, `grenade`, `sniper` and any others the GTA2 weapons need), the pickup icons (`health`, `bodyarmour`, `adrenaline`, `bribe`, `bonus`, `info`, `package1`, `killfrenzy`) and the mine (id 1324). Same cache format, no version bump unless the record layout changes.
- Modify: `tests/gta3_xbox_props_test.py`: the new names resolve on the fixture IDE, and a missing name is reported, not skipped.
- Modify: `config/gta2-gta3-props.txt`: `object` lines for every GTA2 weapon, power-up, token, skull, mine and oil model id, with two new poses: `spin` (rotates about z by the screen clock, bobbing 0.05 block, as GTA III pickups do) and `decal` (the GTA2 sprite laid flat on the ground, no model).
- Modify: `src/macos/gta2_view3d_props.m` and `src/macos/gta2_g3props.{c,h}`: parse and draw the two poses; draw the ground shadow under every 3D loose object except `decal`, queued with `gta2_view3d_shadow_box(..., V3D_SHADOW_TEX_PED)` from the shadows module (so `shad_ped`), sized from the model box, following the fx3d option.

**Interfaces:**
- Consumes: `gta2_view3d_shadow_box(cx, cy, z, heading, half_len, half_wid, alpha, tex)` from `src/macos/gta2_view3d_shadow.h` (shadows plan, Task 1 and its fix wave; it lays the shadow on each block's ground, ramps included, and leaves out only the parts with no ground). Queue between `gta2_view3d_shadow_frame` and `gta2_view3d_shadow_flush` (`draw_sprites` flushes after the cars and people: the props' queueing must come before that flush); a shadow queued at any other time is not drawn. `shad_ped` lives in the cars' cache: the props' shadows need the cars' cache converted with it (`gta3_xbox_cars.py convert` now says `shadows: shad_car, shad_ped from particle.txd`), and with an older cache there are none. If the shadows branch has not landed on main yet, this task waits for it.
- Produces: the `spin` and `decal` poses in the table grammar: `object <gta2model> <gta3model|-> <whole|damaged|falling|lying|hide|signal|spin|decal> [yaw <deg>]`; `-` (no model) is only valid with `decal` or `hide`, and `decal` takes no other. Keep Task 9's rules (Ruling AB): 4 tokens, or 6 with `yaw <deg>`; `hide` and `signal` take no yaw (decide and test whether `decal` and `spin` take one).

- [ ] **Step 1: Test the table parser** for `spin` and `decal`, and that `decal` with a model, or `spin` without one, is a parse error with the line number.
- [ ] **Step 2: Converter and its test**, then convert to `work/props-cache` and list the new atomics.
- [ ] **Step 3: Pair the models,** each by looking at the GTA2 sprite sheet and the GTA III model. A power-up with no GTA III counterpart uses `bonus`; write the list in the report. A GTA2 weapon with no exact counterpart uses the closest by look.
- [ ] **Step 4: Implement the poses and the shadows.** The spin angle comes from the frame time only; nothing reads or writes game memory.
- [ ] **Step 5: Captures:** a weapon pickup, a power-up, a token, a kill-frenzy skull, a mine and an oil slick, with shadows on and off.
- [ ] **Step 6: Replay compare** with the option on and off: 0 ticks different.
- [ ] **Step 7: Leaks**, then the build gate. Commit: "GTA3 street props for GTA2's 3D view: pickups, tokens, skulls, mines and oil".

### Task 10: Measured, soaked and written up

**Files:**
- Modify: `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md` and `README.md`.

- [ ] **Step 1: Fps table, as in Task 7,** with all three stages on.
- [ ] **Step 2: A 30-minute soak** with a city change and the option toggled, taking `leaks` every 5 minutes.
- [ ] **Step 3: Docs.** The final limits, and the 2dfx lights kept in the cache for the night feature.
- [ ] **Step 4: Build gate.** Commit: "GTA3 street props for GTA2's 3D view: measured, soaked and written up".

### Task 11: The tall and hanging lamps, GTA III's heads hung at GTA2's place

Added on 2026-12-12 after the final review's Important 3. The owner chose "3D pendurado" for the lamp tiles still drawn as flat 2D cards: the GTA III lamp head (from `doublestreetlght1` or `lamppost1`, whichever fits that lamp) hangs at GTA2's exact lamp place, with no new pole, and GTA2's own pole stays as it is. This follows the hung traffic heads of Task 10's fix round (`g3o_signal_hang`, `g3o_head_tris`) and the standing rule "nothing stays 2D in the 3D view; what is 2D is adapted with GTA III assets". BASE is main at 403da74, after the final fix wave.

**What it replaces.** The lamp groups the fit refuses (Task 10's counts):

| City | road | solid | no ground | height | through a wall | in all |
|---|---|---|---|---|---|---|
| wil | 2 | 1 | 21 | 183 | 3 | 210 |
| ste | 224 | 4 | 9 | 193 | 4 | 434 |
| bil | 54 | 1 | 20 | 248 | 11 | 334 |

By line: Task 5's census, plus Task 10's 18 wall refusals, which were all lamps of `below` lines that had stood before.

- wil: 203 4, 737 7, 750 196, plus the 3 walls (750s).
- ste: 96 413, plus the 4 walls (96s), and 98 17.
- bil: 576 197, 578 55, 895 71, plus the 11 walls (576s and 578s).

Lamp tiles whose column has no ground at all are never judged today (Task 6 deferred minor). They are hung too, and the census counts them.

**Decisions.**
- **Which lamps.** Every lamp group the fit refuses is hung, whatever the reason: road, solid, off the map, no ground, height, reach or through a wall. So is a lamp lid whose column has no ground. Only these cases keep the tile, each counted:
  - `nomodel`: the model is missing or has no lights, as today. The cache's honesty rule.
  - `keep_nohead`: the model has no head triangles. The fixture's `testlamp` is one; no real lamp model is.
  - `keep_wall`: the head alone would cross a drawn face by more than `G3O_THROUGH`.
  - Also the pool being full (`full`), as today.

  Expected on the three maps: 0 in each. A head hangs in its own floating-lid block, whose four sides are empty, within 0.15 block of its point (`streetlamp2`'s bar is the widest; the cobra and `lamppost1` heads reach about 0.08). A non-zero count is listed lamp by lamp, with its place, and goes to the owner. Nothing is kept silently.
- **Which head.** The rule's own model, picked as `pick_model` picks it for standing lamps. The tile lines already chose each one by picture in Task 5:
  - `lamppost1`: wil 203, bil 895;
  - `doublestreetlght1`: wil 750, ste 96 and 98, bil 576 and 578;
  - `streetlamp2`: wil 737. Its 7 tall wall fixtures hang that model's crossbar and globes, the four-bulb bar Task 5 matched. This is the one departure from the owner's "doublestreetlght1 or lamppost1", and the line says so.

  The head triangles follow `g3o_head_tris`: those whose three vertices lie inside the lights' box grown by `G3O_HEAD_GROW` (0.6 unit), in the whole atomic. Measured on the scratch cache, whole atomic:

  | Model | head indices | head top over its light | what stays out |
  |---|---|---|---|
  | `lamppost1` | 39 of 132 | 0.036 block | the arm's root and the pole (at x 0.78) |
  | `doublestreetlght1` | 84 of 195 | 0.022 block | the arm and the pole |
  | `streetlamp2` | 174 of 246 | 0.053 block | the post below 4.8 units; its top stays as a stub at the crossbar |

  `doublestreetlght1`'s damaged atomic keeps no head triangles, so the whole atomic is used, as standing lamps use it.
- **Two heads on ste 96 and bil 576.** GTA2's tile draws two heads on a crossbar, at (0.30, 0.79) and (0.70, 0.79), 0.40 block apart (Task 3 findings §3). A new optional token, `heads <u> <v> [<u> <v>]`, gives the hung heads' points. Without it, one head hangs at `at`, or at the mean of a pair's two `at` points. ste 96 and bil 576 get `heads 0.30 0.79 0.70 0.79`. The few that stand (ste's 2, and bil's 576s among its 9 standing `doublestreetlght1`) keep one model, as today.
- **The anchor.**
  - **xy:** the head's light (the mean of the model's lights) lands on the head point, through `tile_to_block` for the face's flip and rotation. Standing lamps put their light the same way.
  - **z:** the top of the head triangles is at the lid's surface, z + 1 (Ruling A), where GTA2 draws the lamp's picture. The head then hangs just under the plane the card was drawn in, and nothing pokes above it. The light sits 0.022 to 0.053 block lower.
  - **Facing:** the standing fit's turn, unchanged. The model's arm (light minus origin) points along (at − pole) after the flip and rotation, the two-light rule applies, and the rule's `yaw` is added. A head therefore points away from GTA2's pole column, over the road, the way the tile's arm reaches. ste 98 and bil 578, whose arm runs to the left edge, point from the pole column at u −0.50 toward u 0.59. Both heads of a `heads` pair share the turn.
  - **No arm and no pole are drawn.** That follows the owner's "no new pole" and the traffic precedent. `doublestreetlght1`'s 0.55-block arm would end in the air, short of GTA2's pole at 0.71 to 1.09 blocks.
- **The lamp tile.** It is hidden under the head, as for standing lamps: every lid of the group, `V3D_LID`. GTA2's pole is kept. A hung lamp adds no `below` entry and marks its pole point's column in `pole_left`, as a refused lamp does today (Ruling L). A standing sibling therefore never takes the hung lamp's GTA2 pole away, and `pole_kept` keeps its meaning and its values.
- **Light.**
  - A hung head is a placement instance, drawn by `gta2_view3d_props_draw` with the props' rule: the prelight, plus `AMBIENT`, times the tint, times a lid level.
  - Its lid level is the lamp tile's own: bits 10-11 of the hidden lid word, the light GTA2 drew that card with. A head has no foot, so `foot_light` does not apply.
  - **Night tone:** `u.tone` is in U on main, but no shader reads it. Sky Task 5 is on branch `sky-t5`, not landed. Hung heads go through the props shader's `o.shade`, so they take the tone when sky Task 5 puts it there, with nothing more in this task.
  - **Corona and light on the ground:** no corona, glow or pool is added here. The standing lamps have none either (Task 10's limit "No lights yet"). Sky Task 6 calls `gta2_view3d_night_prop(model, m)` for each placed instance that `props_draw` draws. A hung instance carries the whole model's matrix, so its 2dfx light, and with it the corona and the ground pool, lands at the head's lamp with no change.
  - The controller writes both hand-offs into the sky ledger.
- **Shadow:** none. The hung traffic heads have none, and standing lamps and trees have none ("lamp posts and trees have no shadow"). GTA III's pole shadow (`lamp_shad_64`) belongs to the pole, which a hung head does not have.

**Files:**
- Modify:
  - `src/macos/gta2_props3d.h` and `src/macos/gta2_props3d.c`: the `heads` token, the head box, the hang, and the new counts.
  - `tests/gta2_props3d_test.c`.
  - `src/macos/gta2_view3d_props.m`: the hung instances are grouped, culled, lit and drawn with the head index buffers (`head_make`); the level line, the map-changed line and the 5 s line.
  - `src/macos/gta2_view3d_props.h`: the comment only.
  - `config/gta2-gta3-props.txt`: `heads` on ste 96 and bil 576; the header's lamp paragraph and the lines' "refused by height" comments.
  - This plan's Table format: the `heads` token.
  - The spec's "Estado": the owner's decision of 2026-12-12.
  - Docs: `docs/macos.md` (the lamps paragraph near line 1677, the limits near line 1817), `docs/gta2-remaster-audit.md` (near lines 4588 and 4737), `README.md` (line 315) and `docs/PROGRESS.md`.
- Not touched: the shaders, CMake, `gta2_view3d.m` and the loose objects' path.

**Interfaces:**
- Consumes:
  - `g3o_head_tris`'s triangle rule and `G3O_HEAD_GROW`;
  - `fit_lamp`'s turn;
  - `tile_to_block`;
  - `through_face` and `G3O_THROUGH`;
  - Ruling L's `pole_left`;
  - `head_make` and the `hb`/`hfirst`/`hcount` buffers in `gta2_view3d_props.m`.
- Produces:
  - **Table:**
    - `g3o_tile_rule_t` gains `int nheads` (0: hang at `at`) and `float heads[2][2]`.
    - Grammar: `... [heads <u> <v> [<u> <v>]]`, lamp only, each 0..1, at most once. Two points only on a `one` line.
    - Parse errors name the line: `heads` on a trunk, a third point, a value outside 0..1, `heads` twice, and two points on a `pair`.
  - `uint32_t g3o_head_box(const g3o_model_t *md, int atomic, float lo[3], float hi[3])`.
    - It returns the head index count, as `g3o_head_tris` counts it, and the box of those triangles' vertices in model space.
    - It returns 0 for no model, no lights, an atomic out of range or no head triangle, and leaves `lo` and `hi` untouched.
    - `g3o_head_tris`, `g3o_head_box` and the head check in `through_face` share one static triangle test, so the three always agree.
  - `int g3o_lamp_hang(const g3o_model_t *md, int atomic, float theta, const float at[2], float top, float m[12])`.
    - It sets `m` to the model turned by `theta` (radians, the placement's `make_matrix` turn) at GTA III's size, with its lights' mean in xy on `at` (blocks) and the top of its head triangles at `top`.
    - It returns `G3O_FIT_OK`, or `G3O_FIT_NOMODEL` for a NULL model, no lights, a bad atomic or no head triangle.
  - `g3o_inst_t` gains `uint8_t hung` (1: draw the head triangles alone) and `uint8_t light` (a hung head's lid level, 0..3).
  - `g3o_place_t` gains these counts:
    - `hung`: lamp groups hung;
    - `hung_heads`: instances, 2 for a `heads` pair;
    - `hung_nocol`: of `hung`, the lids whose column has no ground;
    - `keep_nohead`;
    - `keep_wall`.
  - **The meanings of the existing counts:**
    - `road`, `solid`, `offmap`, `noground`, `height`, `reach` and `wall` still count the fit's refusals: why a lamp does not stand. Their values do not change.
    - `placed` counts the standing props only, lamps and trees.
    - `n` is `placed + hung_heads`.
    - Every lamp group is exactly one of: standing, `hung`, `nomodel`, `keep_nohead`, `keep_wall` or `full`.
  - **The level line:** "[3d] props: %s: %u GTA III props placed, %u lamp heads hung (%u lamps); lamps not standing: road %u, solid %u, off the map %u, no ground %u, height %u, reach %u, through a wall %u, no ground in the column %u; tiles kept: no model %u, no head %u, head through a wall %u, patch partly refused %u, patch with a tile in no crown %u, pool full %u; GTA2 poles kept %u (%.1f ms, %d chunks made again)".
  - **The map-changed line:** "%u props placed and %u heads hung (%u and %u before)".
  - **The 5 s line:** "%.1f GTA III props drawn (%.1f of them hung lamp heads) of %u placed".
- Hands to the sky plan (the controller writes both into its ledger):
  - Placed instances now include hung heads (`g3o_inst_t.hung`). `gta2_view3d_night_prop` takes them as it takes the others: the light is at the head and the pool falls on the ground under it.
  - The props' `o.shade` is where sky Task 5's tone reaches them.

- [ ] **Step 1: Write the failing tests.** They use hand-made models and in-memory caches, as `twin_model` does.
  - **The test model `headlamp`:**
    - a light at (2, 0, 5);
    - a head triangle (1.8, −0.1, 4.9), (2.2, −0.1, 4.9), (2.0, 0.1, 5.3);
    - an arm triangle (0, 0, 5), (2, 0, 5), (1, 0, 5.1);
    - a pole quad at x −0.1..0.1, z −3..5;
    - its box (−0.1, −0.1, −3) to (2.2, 0.1, 5.3).

    Its light stands 8 units (1.5104 blocks) over its foot. Its head top is 0.3 unit (0.05664 block) over its light.
  - `test_table_heads`:
    - `heads 0.30 0.79 0.70 0.79` gives `nheads` 2 and the exact points;
    - `heads 0.5 0.5` gives 1;
    - no token gives 0;
    - each of the five errors fails with its line number.
  - `test_head_box`:
    - `headlamp` gives 3, with box (1.8, −0.1, 4.9) to (2.2, 0.1, 5.3);
    - `test_head_tris`'s model gives 6, with box (−3.9, −0.6, 2.3) to (−3.5, 0.9, 3.7);
    - NULL, no lights and atomic 1 give 0, with `lo` untouched.
  - `test_lamp_hang`: for theta 0, π/2, π and 1.0, with at (12.3, 7.6) and top 4.0:
    - the light lands on (12.3, 7.6) within 1e-4;
    - the head top's z is 4.0000 and the light's z is 3.94336, both within 1e-4;
    - `m[10]` is S;
    - `m[0]`, `m[1]`, `m[4]` and `m[5]` are S cos θ, S sin θ, S sin θ and −S cos θ within 1e-6 (`make_matrix`'s turn);
    - the NOMODEL cases, including `testlamp` from the fixture (its light lies outside its own geometry, so it has no head).
  - `test_place_hang_reasons`: a table of `headlamp` lines, on the `test_place_refuse` maps. For each refusal (road, solid, off the map, no ground at the foot, height at level 3, reach on a 761-like line, and a wall face that the standing model's arm crosses by more than `G3O_THROUGH` while its head stays clear, as `test_place_through` builds it):
    - its fit counter is 1, `placed` 0, `hung` 1, `hung_heads` 1 and `n` 1;
    - exactly one skip bit is set: the lamp's lid;
    - the instance has `hung` 1 and `light` equal to the lid word's bits 10-11, using a word with bits 10-11 = 2;
    - its light lands on the tile's `at` (`tile_point_world`) within 1e-4;
    - its head top's z is the lid's z + 1. At level 3 the light's z is 3.94336.
  - `test_place_hang_facing`: for all 4 rotations × 2 flips of a 750-like line hung for height (level 3), the hung matrix's turn (`m[0]`, `m[1]`, `m[4]`, `m[5]`) equals, within 1e-6, that of the same word standing at level 1. Its arm runs along (at − pole) with a positive dot product, as `check_lamp_fit` checks it.
  - `test_place_hang_two_heads`: a `one` line with `heads 0.30 0.79 0.70 0.79`, hung for height, gives:
    - 2 instances with the same turn;
    - each light on its own point within 1e-4;
    - `hung` 1, `hung_heads` 2 and one lid skipped.
  - `test_place_hang_pair`: a `pair` hung for height gives one head, its light on the mean of the two `at` points, and both lids skipped.
  - `test_place_hang_keep`. In each case below, nothing is skipped:
    - `testlamp` refused for height gives `keep_nohead` 1 and `n` 0. Add `keep_nohead == 1` to the existing `test_place_refuse` cases, which otherwise stay as they are.
    - A head crossing a wall face by 0.1 block gives `keep_wall` 1.
    - A pool of 1 with one standing lamp and one tall lamp gives `full` 1.
    - A missing model gives `nomodel` 1.
  - `test_place_hang_nocol`: a `headlamp` lid over a column with no ground block gives `hung` 1, `hung_nocol` 1, every fit counter 0, and its lid skipped.
  - `test_place_hang_pole_kept`: a standing and a hung lamp whose pole points share a column give `pole_kept` 1, with the column's `below` sides drawn. A hung lamp alone never hides a `below` side.
  - `test_place_hang_standing_same`: the unchanged path. A standing 737-like lamp, placed with and without a tall neighbour, gives:
    - the same instance, compared with `memcmp`, and the same `placed`;
    - skip bitmaps that differ in exactly one bit, the tall lamp's lid.

    The test also pins the group identity: groups = `placed` + `hung` + `nomodel` + `keep_nohead` + `keep_wall` + `full`, with no trees on the map.
  - `test_real_props_table`:
    - ste 96 and bil 576 have `nheads` 2 at (0.30, 0.79) and (0.70, 0.79);
    - every lamp line's models are among `lamppost1`, `doublestreetlght1` and `streetlamp2`.
- [ ] **Step 2: Build and run** `ctest -R gta2_props3d` through `slot.sh`.
  - Expected: FAIL, with `g3o_lamp_hang`, `g3o_head_box` and the new fields undeclared.
  - The game target from this tree still draws exactly as BASE does. With it, take the "before" half of Step 8's check, using the Task 10 setup (`work/o10/`: the audit tool's scripted routes and camera, `--props3d gta3|tiles`):
    - the six places of Step 8, with `--props3d gta3`;
    - one `--props3d tiles` reference at the bil girder.
- [ ] **Step 3: Implement the pure C** in `gta2_props3d.c`:
  - `lamp_turn`: the static turn shared by `fit_lamp` and the hang. `fit_lamp`'s results do not change, as its existing tests pin.
  - The `heads` parser.
  - `g3o_head_box` and `g3o_lamp_hang`.
  - The hang in `place_lamp`, after any fit refusal:
    - the head check uses `through_face` on the head triangles only;
    - all of a lamp's heads go in, or none;
    - no `below` entry;
    - `pole_left` is marked.
  - The no-ground-column lids: a lamp-rule lid that `floating_ok` refuses is hung alone, one head per tile, with no pairing. Patches still need ground.
  - No allocation outside `g3o_place_init`.

  Expected: Step 1's tests pass; ASan and UBSan are clean.
- [ ] **Step 4: Draw** in `gta2_view3d_props.m`:
  - `instances_make` groups by model, atomic and `hung`, so `g_gcount` grows to `nmodels × G3O_MAX_ATOMICS × 2`.
  - A hung group makes its head buffers with `head_make`. A failure there is a GPU or memory failure (placement already refused headless models), and it drops everything, as a `model_make` failure does. Its message no longer names only traffic lights.
  - A hung instance's `misc[0]` is its `light`.
  - Its culling sphere is the head box's, from `g3o_head_box`, not the whole model's.
  - `draw_group` and `props_draw_trans` draw a hung group with `hb`, `hfirst` and `hcount`.
  - The three log lines, as in Interfaces.
- [ ] **Step 5: The table.**
  - Add `heads 0.30 0.79 0.70 0.79` to ste 96 and bil 576.
  - Rewrite the header's lamp paragraph: a lamp that cannot stand hangs its head at its place, its tile hidden and GTA2's pole kept.
  - Replace the lines' "refused by height (accepted by the owner)" with the hung counts.
  - On wil 737, say that its tall ones hang `streetlamp2`'s bar.
- [ ] **Step 6: Census on the real maps** with the real cache and the shipped table. Use a scratch tool linked to `gta2_props3d.c`, as Tasks 5 and 10 did; it is not committed.
  - Expected:
    - `placed` unchanged: wil 775, ste 366, bil 182;
    - the fit counts unchanged, as in the table above;
    - `hung` wil 210, ste 434 and bil 334, each plus that city's `hung_nocol`, which the report gives;
    - `hung_heads` = `hung` + the ste 96 and bil 576 hung lamps;
    - `keep_nohead`, `keep_wall` and `full` 0;
    - `pole_kept` unchanged;
    - the head indices and tops of the models table above.
  - The tool also lists each city's hung lamps with their places and heights. Step 8 picks its places from that list.
  - If any `keep_*` count is not 0, list the lamps and stop for the owner.
- [ ] **Step 7: The full build gate**, through `slot.sh`. Expected: every target builds, `gta1` included, and the full `ctest --test-dir build-macos` passes.
- [ ] **Step 8: One game check**, with the Task 10 setup, `GTA_AUDIO_MUTE=1` and the slot. Captures go to `work/o11/`, "before" from Step 2 and "after" from this build, at the same frame of the same scripted route, from the street camera and from above:
  - wil: a 750 cobra head on a median (height);
  - ste: a 96 pair of heads on a sign gantry over the road (road), and a 96 on a pole column 3 up (height);
  - bil: the three lamps in the railway girder at (75.66, 121.5–123.5) (through a wall), and a 576 five up (height).

  Each must be checked by eye:
  - before: the flat card; after: GTA III's head where the card was, with no card left;
  - ste 96 and bil 576 show two heads;
  - GTA2's pole flats are still drawn;
  - no head inside a wall, girder or deck;
  - the head points away from its pole column.

  Also, in the same run:
  - **The placement line** of each city matches Step 6's numbers.
  - **`--props3d tiles`** at the bil girder is pixel-identical to Step 2's reference in the lamps' region. The whole frame need not match: clock-driven things such as pickups and clouds move.
  - **fps:** bil at 1080p with `--fps 120`, `gta3` against `tiles`, two alternating runs, as Task 10's fix round did (`work/o10/fps-fix1/`). Expected: the means within the earlier noise (about 2 fps) and the GPU time a flip within 0.1 ms.
  - **One `leaks` reading** at the end of the bil run: 419 blocks / 20048 bytes, as before.

  No replay this time: nothing here reads or writes guest memory, and the placement works on the map copy. The reviewer checks the diff for any guest access.
- [ ] **Step 9: Docs.**
  - The macos.md lamps paragraph and limits, the audit's two paragraphs, README and PROGRESS: the tall and hanging lamps are GTA III's heads hung at GTA2's place, with the hung counts by city and the fps rows. Also: no arm, no pole and no shadow for them; their light at night is the sky plan's.
  - The spec's "Estado" gets the 2026-12-12 decision.
  - This plan's Table format gets `heads`.
- [ ] **Step 10: Commit:** "GTA3 street props for GTA2's 3D view: the tall and hanging lamps, GTA III's heads hung at GTA2's place".

### Task 12: The lamps on solid blocks, GTA III's heads hung under the beams

Added on 2026-12-12 after Task 11's review, Important 1. The owner chose "Embaixo da viga" for the 451 lamp tiles that still draw as 2D cards: wil 58, ste 25 and bil 368. These are lamp-rule lids on blocks that are not floating lids, so `floating_word` refuses them and no placement sees them. 314 of them are bil 576. The GTA III head hangs UNDER the beam or block and lights the street, like GTA III's gantry lights. The painted lamp on the block's top becomes the block's plain top, so no 2D lamp is left. This follows the standing rule "nothing stays 2D in the 3D view". BASE is main after sky Task 6 (6a4f5df, "street lamps, their light on the ground ...") has landed on top of 92baec9. If sky Task 6 is not on main, stop and ask the controller.

**What the 451 are.** Measured with a scratch tool linked to `gta2_props3d.c` on the real maps, the shipped table and the scratch cache (`work/o11/nonfloat-*.txt` lists them):

- **Every one of the 451 lamp lids is flat** (bit 12 of the lid word). The pictures are lamps on transparent texels (`work/o5/cmp_*.png`), the same as the 2153 floating lamp lids.
- **The blocks under them carry no lid of their own.** The side tiles of these structures almost never have a lid anywhere on their map:
  - bil 21: 743 of 773 blocks have lid 0, the rest are 576;
  - bil 577: 714 of 834; bil 843: 877 of 901;
  - wil 194: 982 of 1006; wil 88: 658 of 668; wil 757: 372 of 381;
  - ste 97: 440 of 445.

  The exception is bil's side 591: all 274 such blocks have lid 576. Every cell of those beams is a lamp.

The shapes, and what is under each head point:

| Class | wil | ste | bil | The block |
|---|---|---|---|---|
| Beam over air | 11 | 0 | 274 | It has drawn sides (or a ground type), and the level under the head's cell is empty, or holds side faces only with no lid and no ground type. bil's 274 are the 591 beams, with a block of air down to the ground. |
| Open lid | 16 | 0 | 16 | No side and ground type 0, slope code 63 (wil 203 and 737, bil 578). It is a floating lid in all but its code byte. |
| Open slope | 2 | 22 | 0 | No side, slope code 41-43 (ste 96, a 45° sign panel rising away from its crossbar) or code 2 (wil 750). |
| Pole top | 9 | 3 | 45 | Every drawn side is one of the rule's `below` tiles (wil 750 on 757, ste 98 on 97, bil 576 and 578 on 577). It is GTA2's pole column's own top block, with more pole under it. |
| Standing on something | 20 | 0 | 33 | It has drawn sides, and the level under it is ground, or a block with a lid (wil 737 at (65, 198, 4)). Every side is a flat picture, or the reverse of one in a flat pair. |
| In all | 58 | 25 | 368 | |

**Decisions.**
- **Which hang, and where (the anchor's height).** Every one of the 451 hangs its heads. A lamp of Task 12 never stands: the owner's choice was the hung head, and the standing fit is not tried. A tile hangs one head, or two on a `heads` line, with no pairing, as Task 11's no-ground lids do. The head's top goes at the block's underside at the head point:
  - **Beam or block:** the block's bottom, z. This is "Embaixo da viga". It needs room: the level z − 1 in the lamp's cell is air, or a block of ground type 0 with no lid tile (0 or 1023), code 0, 62 or 63; and the head passes `through_face`.
  - **Open lid, and pole top:** the lid, z + 1. This is Task 11's anchor. The block draws nothing over the head but its lid, or GTA2's pole, which stays.
  - **Open slope:** the lowest height of the slope's lid over the head's footprint: z + the minimum of `slope_h` at the four corners of the turned head box's xy, clamped to the cell. The whole head then stays under the panel. For ste 96 that is about z + 0.17.
  - **A beam or block with no room under it** (it stands on the ground, on a block with a lid, or the head would cross a face there) hangs under its own top instead, at z + 1, when the block is see-through: ground type 0, and every drawn side is flat or is the opposite word of a flat side. GTA2 draws such a block as pictures on transparent faces, so a head hung inside it is seen through them, and from above through the hidden lid.
  - **Kept as a tile, counted and listed:**
    - `nf_noroom`: no room under the block, and the block is not see-through. The reason given to the owner: "a solid block standing on the ground has no underside and no inside to hang a head in." Expected 0. The 9 opaque-sided blocks (wil 203 at (93, 57, 3), (131, 58, 3), (131, 143–144, 2), (100, 219, 3), and the 4 field blocks at (54–58, 36–42, 3)) all have air under them.
    - `nf_opaque`: the lamp lid is not flat. An opaque painted top has a real surface under the lamp that this task cannot repaint. Expected 0.
    - `nf_nomodel`: the model is missing, has no lights or no head triangle. This is the cache's honesty rule.
    - `nf_full`: the pool is full.

    A non-zero count is listed lamp by lamp and goes to the owner.
- **The anchor's xy and facing.** These are Task 11's, unchanged:
  - The head's light (the mean of its model's lights) lands on `at`, or on each `heads` point, through `tile_to_block`.
  - It is turned by `lamp_turn`: the arm along (at − pole) after the face's flip and rotation, plus the rule's `yaw`.
  - Every head point of the shipped lines lies inside its own cell.
  - bil 576 on a beam therefore hangs its two heads under the beam, at the crossbar's points (0.30, 0.79) and (0.70, 0.79) of each cell, facing away from the side the tile's stems come from. A 591 beam of n cells hangs 2n heads.
- **The lid: the plain top is no lid.** Every one of the 451 lids is flat. Outside its lamp picture it is transparent, and the structures under it have no lid of their own (the side-tile counts above). The block's plain top is therefore the lid with the lamp taken out, which draws nothing. The lid is hidden with `V3D_LID` in the skip bitmap, as Task 11's hung lamps and the standing lamps hide theirs. No tile is substituted, and no map-module hook is added. The block's sides are kept. A Task 12 lamp adds no `below` entry and marks its pole point's column in `pole_left` (Ruling L), as Task 11's do.
- **Light and shadow.**
  - **Light:** the road's light below. A Task 12 head's `light` is bits 10-11 of the lid word of the ground under its head point, found by `ground_foot` from the anchor's level down. Road, pavement and field all count, and the result is 0 when there is no ground. This matches the hung traffic heads (Task 10's fix round 2). Task 11's heads keep their tile's level, unchanged.
  - **Drawing:** it is drawn by the props' rule (`misc[0] = light`, the props shader's `o.shade` with sky Task 5's tone).
  - **Shadow:** none, as for every lamp and hung head.
- **The night hook.** Sky Task 6 calls `gta2_view3d_night_prop(g_c.models[g->mi].name, gi[i].r)` for every visible instance in `props_draw`'s loop over the groups, and the hung groups are among them. A hung instance carries the whole model's matrix, so its 2dfx light, its corona and its pool land at the head with no new call. Task 12 keeps that one call, makes no `night_lamp` call, and makes the feeding visible:
  - Task 11's heads and Task 12's are both `hung` instances.
  - The 5 s line counts the hung heads handed to the night.
  - The census counts the hung heads whose light is more than two levels above the ground at its point. `v3d_shadow_mesh` looks only that far down, so those heads light a corona but no pool. That count goes to the sky ledger as a hand-off; it does not change the sky module here.
- **Task 11's review Minors folded in:**
  - 1: close captures of a ste 96 pole-column lamp and a wil 750 median lamp, in Step 8.
  - 3: `through_face` in head mode takes its "past" side from the head's light, not from the model's origin. It can only remove false `keep_wall`s, and Task 11's census stays as it is.
  - 4: a `heads` line hangs two heads on every hung tile, a no-ground lid's included; one comment line says so.
  - 5: the plan's Table format drops "/`patch`" from the `heads` text.
  - 6: `g3o_table_free(&hl_table)` in the test.
  - 7: the 5 s line says "placed and hung".
  - 8: the fps criterion for the GPU time is "within the run-to-run spread of the same mode", which Task 11 measured at up to 1 ms. It was 0.1 ms.

  Minor 2 (the 0.026 poke) is accepted as it is.

**Files:**
- Modify:
  - `src/macos/gta2_props3d.h` and `src/macos/gta2_props3d.c`: the non-floating pass, the anchors, the road light, the `through_face` side, and the new counts.
  - `tests/gta2_props3d_test.c`.
  - `src/macos/gta2_view3d_props.m`: the level line, the map-changed line, and the 5 s line with its night count. Nothing else: Task 12's heads are `hung` instances and draw by Task 11's path.
  - `config/gta2-gta3-props.txt`: the header's lamp paragraph and the 576/578/96/98/203/737/750/895 comments, with the Task 12 counts.
  - This plan's Table format (Minor 5), and the spec's "Estado" (the owner's decision of 2026-12-12).
  - Docs: `docs/macos.md` (the lamps paragraph and limits), `docs/gta2-remaster-audit.md`, `README.md` and `docs/PROGRESS.md`.
- Not touched: `gta2_view3d_map.{c,h}`, the shaders, `gta2_view3d.m`, `gta2_view3d_night.*`, CMake, and the loose objects' path.

**Interfaces:**
- Consumes:
  - `hang_lamp`, `lamp_turn`, `g3o_lamp_hang` (it already takes an explicit `top`), `g3o_head_box` and `tile_to_block`;
  - `through_face` and `G3O_THROUGH`;
  - `ground_foot`, `slope_h`, `floating_word`, `has_tile_word` and `hide`;
  - Ruling L's `pole_left`;
  - sky Task 6's `gta2_view3d_night_prop` call in `props_draw`.
- Produces:
  - **`hang_lamp`** takes an anchor and a light: `static void hang_lamp(p, m, r, md, g, int nocol, int anchor, int light)`.
    - `anchor`: `HANG_LID` (z + 1, Task 11's), `HANG_UNDER` (z), or `HANG_SLOPE` (the footprint's lowest slope height).
    - `light`: −1 for the tile's own bits 10-11, as Task 11's heads take it, or a level 0..3.
    - Task 11's callers pass `HANG_LID, -1`, and their results are unchanged.
  - **`static int nf_lamp(p, m, r, c, x, y, z)`** is called from `g3o_place_map` for a block whose lid has a lamp rule and that `floating_word` refuses. It runs:
    1. the opaque test;
    2. the model;
    3. the class;
    4. under, then the lid fallback;
    5. the counts.
  - **`g3o_place_t` gains** `nf`, `nf_under`, `nf_top`, `nf_heads`, `nf_noroom`, `nf_opaque`, `nf_nomodel`, `nf_full`, and `nf_deep` (the hung heads, Task 11's and Task 12's, whose light is more than 2 levels above the ground at its point; the census and the log only).
    - The identity: nf = nf_under + nf_top + nf_noroom + nf_opaque + nf_nomodel + nf_full.
    - n = placed + hung_heads + nf_heads.
    - The Task 11 counts and their identity are unchanged: Task 12's lamps never touch them.
  - **`g3o_inst_t.hung`** is 1 for Task 12's heads too. Their `light` is the road's.
  - **The level line** keeps Task 11's text and adds, before the parenthesis: "; lamp tiles not floating %u: hung under their block %u, under their top %u (%u heads); kept: no room %u, opaque lid %u, no model %u, pool full %u; heads too high for a light pool %u".
  - **The map-changed line** gives the heads as `hung_heads + nf_heads`.
  - **The 5 s line:** "%.1f GTA III props drawn (%.1f of them hung lamp heads, handed to the night's lamps) of %u placed and hung".

- [ ] **Step 1: Write the failing tests.** They use hand-made maps and in-memory caches, with Task 11's `headlamp` model: its light at (2, 0, 5), its head top 0.3 unit (0.05664 block) above its light, S = 0.1888. Each lamp lid word has the flat bit and bits 10-11 = 1. The pavement lid under it has bits 10-11 = 2. The line is `tile <st> <t> one headlamp lamp at 0.5 0.79 pole 0.5 1.5 below <pole tile>`, rotation 0, so θ = −π/2.
  - `test_nf_beam`:
    - Map: a block at z 3 with a flat T side and its reverse B (a beam), and a headlamp lid. Level 2 is empty, and level 1 is pavement.
    - Expect:
      - `nf` 1, `nf_under` 1, `nf_heads` 1, `placed` 0, `hung` 0 and `n` 1;
      - the instance has `hung` 1 and `light` 2;
      - its light lands on `tile_point_world`'s point within 1e-4;
      - its head top's z is 3.0000 and its light's z is 2.94336;
      - exactly one skip bit is set, the lid. The two sides are drawn.
  - `test_nf_beam_two_heads`: the same with `heads 0.30 0.79 0.70 0.79` gives 2 instances, each light on its point, `nf_heads` 2, one lid skipped.
  - `test_nf_open`: a code 63 block with no sides, over pavement 1 below. It gives `nf_top` 1, top 4.0000 for z 3, and `placed` 0, although Task 4's standing fit would accept this place.
  - `test_nf_slope`:
    - A code 41 block (`v3d_slope`: up, lo 0, hi 1) at z 4, no sides, with 3 empty levels under it.
    - The head's footprint in y runs from 0.79 − 0.03776 to 0.79 + 0.03776.
    - Expect `nf_top` 1, a head top at 4.17224 and a light at 4.11560 within 1e-4.
    - Every head vertex lies at or under the slope's lid at its xy, within 1e-4.
    - The slope's lid is the one skipped face.
  - `test_nf_poletop`: a block whose two flat sides are the line's `below` tile, with the same pole block under it.
    - It gives `nf_top` 1 and top z + 1.
    - The pole's sides, here and below, are all drawn.
    - `pole_left` is set at the pole point's column.
  - `test_nf_fallback`: the beam of `test_nf_beam` standing directly on pavement at level 2. It gives `nf_under` 0, `nf_top` 1, top z + 1, and light 2 (the pavement under it).
  - `test_nf_noroom`: the same block with opaque sides (no flat bit) on pavement. It gives `nf_noroom` 1, with no skip and no instance.
  - `test_nf_opaque`: the beam with a lid word without the flat bit. It gives `nf_opaque` 1, with no skip.
  - `test_nf_keep`:
    - a missing model gives `nf_nomodel` 1;
    - `testlamp`, which has no head, gives `nf_nomodel` 1;
    - a pool of 1 already holding one instance gives `nf_full` 1.

    No skip in any of them.
  - `test_through_head_side` (Minor 3):
    - A hung head whose model origin lies across a wall face from its head, with the head clear of the face by 0.1 block, is not refused.
    - On BASE it is `keep_wall` 1: RED.
    - Every existing `test_place_through` and `test_place_hang_*` case still passes as it is.
  - `test_nf_floating_same`: Task 11's `test_place_hang_reasons` map plus one beam lamp. The floating lamps' instances are `memcmp`-equal, and every Task 11 count is equal. The skip bitmaps differ in exactly the beam's lid. Both identities hold.
  - `test_real_props_table`: unchanged. Free `hl_table` (Minor 6).
- [ ] **Step 2: Build and run** `ctest -R gta2_props3d` through `slot.sh`.
  - Expected: FAIL, with `nf_*` undeclared.
  - From this tree's game target, which still draws as BASE does, take Step 8's "before" captures and the `--props3d tiles` reference at the bil beam, with Task 11's setup (`work/o11/`).
- [ ] **Step 3: Implement the pure C.**
  - `hang_lamp`'s anchor and light.
  - `nf_lamp` and its call in `g3o_place_map`'s `w < 0` branch, for blocks with a lamp-rule lid.
  - The head-mode side in `tri_through`/`through_face`: the reference point is the head's light in world.
  - The counts and their reset.
  - No allocation outside `g3o_place_init`.

  Expected: Step 1 passes, and ASan and UBSan are clean.
- [ ] **Step 4: The props pass**, in `gta2_view3d_props.m`:
  - the three log lines, as in Interfaces;
  - a counter at sky Task 6's `night_prop` call for the hung instances, feeding the 5 s line.

  Nothing else changes in drawing.
- [ ] **Step 5: The table's comments.**
  - The header's lamp paragraph: a lamp tile on a solid block hangs its head under the block, or under its top when nothing is under it, its flat lid hidden.
  - Per line: the Task 12 counts.
- [ ] **Step 6: Census on the real maps.** Use a scratch tool linked to `gta2_props3d.c`, which is not committed.
  - Expected, as measured for this plan:

    | City | nf | under | top | heads | kept |
    |---|---|---|---|---|---|
    | wil | 58 | 11 | 47 | 58 | 0 |
    | ste | 25 | 0 | 25 | 47 | 0 |
    | bil | 368 | 274 | 94 | 682 | 0 |

    - ste's heads: 2 × 22 for ste 96, plus 3.
    - bil's heads: 2 × 274 under, 2 × 40 for 576 under its top, 53 for 578 and 1 for 895.
  - Task 11's figures are unchanged:
    - `placed`: wil 775, ste 366, bil 182;
    - `hung`: wil 210, ste 434, bil 334;
    - `hung_heads`: wil 210, ste 851, bil 542;
    - `keep_*` and `full`: 0.
  - Also report `nf_deep` by city, and list every Task 12 head with its place, class, top and light.
  - A `through_face` refusal may move a beam lamp to its top or keep it. Any count off the table is listed and goes to the owner; stop if any tile is kept.
- [ ] **Step 7: The full build gate**, through `slot.sh`. Expected: every target builds, `gta1` included, and the full `ctest --test-dir build-macos` passes.
- [ ] **Step 8: One game check**, with Task 11's setup, `GTA_AUDIO_MUTE=1` and the slot. "Before" comes from Step 2 and "after" from this build, at the same frame of the same route, from the street camera and from above. Captures go to `work/o12/`.
  - **The places:**
    - the bil 591 beams with 576 at (23–25, 32, 4), and a second beam from the census list;
    - a bil 576 under its top, at (125, 3, 2);
    - a ste 96 sign panel, at (59, 23, 5);
    - a wil 750 pole top, at (56, 18, 5);
    - Task 11's Minor 1: a ste 96 pole-column lamp and a wil 750 median lamp, close.
  - **Checked by eye:**
    - before, the flat card; after, GTA III's heads under the beam (two per cell), with no card and the beam's sides kept;
    - no head inside a wall, deck or the ground;
    - heads face as the tile's arm does;
    - GTA2's pole flats are kept.
  - **Also in the same run:**
    - **The placement lines:** they match Step 6.
    - **`--props3d tiles`:** at the bil beam it is pixel-identical to Step 2's reference in the lamps' region.
    - **The night:** with the sky plan's night setup, one capture at the bil beam with coronas at the heads and pools on the road under them, and the 5 s line's hung count above 0.
    - **fps:** bil at 1080p with `--fps 120`, `gta3` against `tiles`, two alternating runs (`work/o10/fps-fix1/`'s method). Expected: the means within about 2 fps, and the GPU time within each mode's run-to-run spread.
    - **One `leaks` reading** at the end of the bil run: the same count as Task 11's (418–419 blocks).
  - No replay: nothing reads or writes guest memory. The reviewer checks the diff for any guest access.
- [ ] **Step 9: Docs.**
  - macos.md, the audit, README and PROGRESS: the lamps on solid blocks hang GTA III's heads under the beam, or under their top, with the counts by city, the fps rows and the night capture. The "451 still 2D" limit is removed. Add the `nf_deep` limit (no pool for the highest heads) as the sky's.
  - The spec's "Estado" gets the decision. The Table format gets Minor 5.
  - The controller writes the `nf_deep` hand-off into the sky ledger.
- [ ] **Step 10: Commit:** "GTA3 street props for GTA2's 3D view: the lamps on solid blocks, GTA III's heads hung under the beams".
