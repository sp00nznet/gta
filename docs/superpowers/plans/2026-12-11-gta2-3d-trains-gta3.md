# GTA2 in 3D, mode B: trains, truck cabs and trailers with the right shape — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In the GTA2 3D view, draw the train pieces (keys 59, 60, 61), the truck cabs (63, 64) and the trailers (55, 65, 66) with models cut from the user's own GTA III disc (the subway carriage shortened by whole bays, a flat wagon, the Linerunner's cab and its box) at a uniform scale, with today's stand-ins as the fallback.

**Architecture:**
- **Converter.** A new stdlib module, `tools/gta3_xbox/derive.py`, only takes geometry away from a disc model: it erases an axis-aligned box and closes a y-slice, cutting triangles on the planes. `tools/gta3_xbox_cars.py` also reads the `train` entry of `default.ide`, applies the list `tools/gta3_xbox/derived.txt` and writes each derived model into the cars cache as an ordinary car. The cache format does not change.
- **Runtime.** The car table gains `or=<name>` (the stand-in when the derived model is not in the cache) and `at=front|back` (the model's box set against one end of the sprite instead of centred). `gta2_cars3d.c` parses both and picks the model; `model_of` and the draw in `gta2_view3d_cars.m` use them. Nothing new is read from the game.

**Tech Stack:** Python 3 standard library (converter, run with `python3 -I`); C11 and Objective-C/Metal (runtime); CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-trains-gta3-design.md` (approved by the owner on 11 Dec 2026, all recommendations). Research: `.superpowers/sdd/vehicles2-research/vehicles2.md`. It builds on `docs/superpowers/plans/2026-12-10-gta2-3d-cars-gta3.md`.

**Starts:**
- Tasks 1 and 2 share no file and may run at once, Task 2 in its own worktree.
- Task 3 needs Tasks 1 and 2; Task 4 needs Task 3; Task 5 is last.

**Files shared with work in flight** (expect merge conflicts there; merge, never overwrite):
- `tools/gta3_xbox_cars.py`, `tests/gta3_xbox_cache_test.py`: the water plan (`2026-12-11-gta2-3d-water-gta3.md`, Task 1) adds `water_old` and changes the same exact-stdout test; peds2 Parts A–C may add converter output.
- `src/macos/gta2_cars3d.{c,h}`, `tests/gta2_cars3d_test.c`, `src/macos/gta2_view3d_cars.m`: peds2 Parts A–C (seats, doors); the water plan (Task 4, the cache kept open for the water); the shadows already on main (`gta2_view3d_shadow_car` in the draw).
- `CMakeLists.txt`: the props plan and the water plan add tests beside this one.
- `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`: every plan.

## Global Constraints

- **Platform and dependencies:** macOS ARM64 (Apple Silicon) only, Metal only. No Vulkan, MoltenVK, DXVK, Wine, CrossOver or Rosetta. No new dependencies; the Python is standard library only.
- **Game logic:** nothing changes in physics, collisions, scripts, missions or AI. Nothing writes to guest memory, and this item reads nothing new from it (decision 8). `tools/compare_gta2_replay.py` reports 0 differing ticks with "3D cars" on "GTA III models" and on "boxes".
- **Other games:** GTA 1 and GTA London 1969/1961 do not change, and `gta1` still builds. The code is GTA2-only (the cars' 3D files).
- **No game files in the repository or in releases.** The derived models come from the user's own disc at conversion time into the local cache folder. `derived.txt` and `carnames.txt` hold names and numbers only. Real conversions go to `work/vehicles2/` (git-ignored), never into `build-macos/bin` before Task 5's install step.
- **Nothing invented:** every triangle and texel of a derived model comes from the disc; operations only remove geometry, cut triangles on a plane (position, normal, UV and vertex colour interpolated) and move what lies behind a closed slice. No stubs, no hacks, no artificial returns: a derived model whose measure does not hold is not written, and the summary says why.
- **Uniform scale everywhere:** no per-axis factor and no `long=` in `g3c_fit` (decisions 1 and 2).
- **Values pinned by the spec:**
  - `train_s`: the train without k whole periods of the middle bays, k chosen for the length nearest **11.4** units, accepted only between **7.5** and **12** units.
  - `train_flat`: `train_s` without everything above the floor.
  - `linerun_cab`: `linerun` without the box (above the chassis top, behind the cab) and without everything behind the first rear axle; target length **4.1** to **6.9** units. If the first rear axle falls outside, the axle wins and the table comment says by how much.
  - `linerun_box`: `linerun` without the cab and the front wheels, at the cab's scale, about **1.1** of the trailer's **2.0** blocks, from the hitch (owner's decision 2 (c)).
  - Table lines: `59 train_s or=coach`, `60 train_s or=barracks`, `61 train_flat or=flatbed`, `63` and `64 linerun_cab or=yankee`, `66 train_flat or=flatbed`, `55` and `65 linerun_box ... or=linerun`; `6` stays `securica` (decision 3).
  - The log line when the fallback is taken, once per key: `[3d] cars: key N -> train_s not in the cache; using coach`.
- **Optional:** no new option; everything follows "3D cars". With "boxes", today's drawing is unchanged. An old cache draws today's stand-ins, never boxes.
- **Memory:** `leaks` gives the same count with "3D cars" on and off; no allocation per frame.
- **Machine and tests:**
  - every test and game run with `GTA_AUDIO_MUTE=1`;
  - every build and game run through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`;
  - build gate: every target builds, `gta1` included, and the full `ctest --test-dir build-macos` passes before each commit that touches C or CMake.
- **Owner's test batching (binding):** game runs (captures, replay compare, fps, `leaks`, soak) happen once, in Task 5. Tasks 2–4 do build, `ctest` and review only. Task 1 is recon and runs the game.
- **Commits:** English, the repo's style (title, blank line, body), starting "GTA3 trains and trucks for GTA2's 3D view: ...". No Co-Authored-By and no tool attribution. Stage only the task's files (`git add <paths>`, never `-A`).
- **Docs:** `docs/gta2-remaster-audit.md` sections are dated and in Portuguese; `docs/macos.md` and `docs/PROGRESS.md` in English.

## Review Focus

1. **A cache converted before this item** (no derived models): every key draws its `or=` stand-in, one log line per key, no box. Pinned by `test_entry_fallback` (Task 4) and Task 5's old-cache capture.
2. **A source mesh that does not repeat** (UV differs between bays, a door part inside the region, a region shorter than two periods): the derived model and every model derived from it are not written, the summary names the reason, the table falls back. Pinned by `test_period_none` and `test_period_uv_breaks` (Task 2) and `test_synthetic_derived` (Task 3).
3. **A vertex exactly on a cut plane, or a triangle lying in it:** no zero-area triangle, no crack and no doubled face at the closed seam. Pinned by `test_split_on_plane` and `test_close_seam` (Task 2).
4. **A `_ok`/`_dam` pair or a part erased whole:** the part drops, pairs are made again from the names left, so the C side never draws both sides of a pair nor follows a stale index. Pinned by `test_pairs_after_drop` (Task 2).
5. **Cutting adds vertices past the u16 index range:** the conversion stops with a `ValueError` naming the model and the part, never a wrapped index. Pinned by `test_too_many_vertices` (Task 2).

---

### Task 1: What is drawn today, and the disc measured (recon, with a lasting log)

**Files:**
- Modify: `src/macos/gta2_view3d_cars.m`: a `GTA2_3D_CHECK=vehicles2` log, read-only, from the `v3d_car_t` the draw already gets. Static fixed-size storage only.
- Create (git-ignored, not committed): `work/vehicles2/measure.py` (run with `python3 -I`), `work/vehicles2/findings.md`, `work/vehicles2/route.keys`, captures under `work/vehicles2/before/`.
- Modify: `docs/gta2-remaster-audit.md`: a dated section in Portuguese, "Vista 3D com trens do GTA III: o que se desenha hoje e o disco medido".

**Interfaces:**
- Produces for Task 3, in `findings.md`, each number with the measurement that gave it:
  - `train.dff`: the bay period p, where the repeating region starts and ends (ylo, yhi), the floor height, which bays hold the doors, and whether `door_lhs_hi`/`door_rhs_hi` lie inside the region.
  - `linerun.dff`: the y of the cab/box boundary, the chassis top z, whether the box is in `chassis_hi` or a part of its own, the y of each of the 6 wheel points, the wheel radius, whether the box front is modelled, and the parts wholly in the cab.
- Produces for Task 4: whether the trailer sprite's forward points at its cab (the hitch end is the sprite's front or back), from the log's `hitch` field.
- Produces for Task 5: `route.keys`, a key script from a named scenario that passes a train and an articulated truck.

- [ ] **Step 1: Add the check log.** Under `GTA2_3D_CHECK=vehicles2`, every 1 s, one line per drawn car whose key is in {6, 7, 54, 55, 58, 59, 60, 61, 63, 64, 65, 66}: `[3d] vehicles2 check: key K car %08X at x y z fwd fx fy len L damage D stage S -> <model|box (reason)>`. For each trailer (55, 65, 66) with a cab (63, 64) within 2.5 blocks: `hitch front|back` from the sign of dot(trailer fwd, cab centre − trailer centre). For each car whose centre lies inside a 66's footprint: `on 66: dz <car z − trailer z>`. Collect per frame in a static array of 64; print in `gta2_view3d_cars_end`.
- [ ] **Step 2: Build gate.**
- [ ] **Step 3: Run** wil, ste and bil, 120 s each, with the log, "3D cars" on "GTA III models", through `slot.sh`. Read the once-per-key lines (`key N -> ...` or `drawn as a box`) for 6, 55, 59–61, 63–66. Expected: no box. If one appears, write its reason (`no entry`, `none`, `missing`) into the findings and the audit section before Task 3.
- [ ] **Step 4: Captures "before"** in `work/vehicles2/before/`: a train at a station, a train on a curve and a ramp, an articulated truck from the side and from above, a transporter with cars. Write `route.keys` from what reached them.
- [ ] **Step 5: Measure the disc** with `measure.py`, read-only, `GTA3_XBOX_ISO` set. The period uses Task 2's definition (`find_period` below), written in the script. Record everything in Interfaces into `findings.md`.
- [ ] **Step 6: Commit** the log and the audit section: "GTA3 trains and trucks for GTA2's 3D view: what is drawn today, read and logged".

### Task 2: Derived models: erase a box, close a slice, find a period

**Files:**
- Create: `tools/gta3_xbox/derive.py`; `tests/gta3_xbox_derive_test.py`.
- Modify: `CMakeLists.txt`: CTest `gta3_xbox_derive` beside `gta3_xbox_cache` (`${Python3_EXECUTABLE} -I tests/gta3_xbox_derive_test.py`).

**Interfaces:**
- Consumes: `cache.Model`, `cache.Part`, `cache.SubMesh`, `cache.pair_parts` (`tools/gta3_xbox/cache.py`).
- Produces:
  - `Derived(name: str, source: str, ops: list)`, and `parse_list(text: str, name: str = "derived.txt") -> list[Derived]`.
    - A line: `<name> <source> <op> [<op> ...]`, `#` comments. Ops: `erase:x0,x1,y0,y1,z0,z1`, `close:y0,y1`, `periods:ylo,yhi,target,min,max`. Numbers may be `inf` and `-inf`.
    - The source is a GTA III model or a name defined on an earlier line. A bad line raises `ValueError("derived.txt line N: ...")`.
  - `split(poly: list, axis: int, value: float) -> tuple[list, list]`: a convex polygon of vertex tuples `(x, y, z, nx, ny, nz, u, v, r, g, b, a)` in model space, cut into its parts below and above the plane. A vertex on the plane goes to both; a piece with fewer than 3 vertices is `[]`. Position and UV interpolate linearly, the normal linearly then normalised, the colour linearly then rounded.
  - `erase_box(m: cache.Model, lo: tuple, hi: tuple) -> cache.Model`.
  - `close_slice(m: cache.Model, y0: float, y1: float) -> cache.Model`: removes y0 < y < y1 and moves everything with y ≤ y0 forward by y1 − y0 (+Y is forward).
  - `find_period(m: cache.Model, ylo: float, yhi: float, tol: float = 1e-3) -> float | None`.
  - `derive(sources: dict, d: Derived) -> tuple[cache.Model | None, str]`: the model and its summary, or None and the reason.
- The rules every operation follows:
  - **Model space.** Each vertex goes through its part's matrix, is cut there, and comes back through the inverse; normals through the 3×3. A part matrix whose 3×3 is not orthonormal within 1e-4 raises `ValueError` naming the model and the part. Matrices are kept.
  - **Erase by box.** The outside of a box is not convex, so cut plane by plane:

    ```text
    rest = triangle
    for each of the box's 6 planes:
        outside, rest = the piece of rest beyond the plane, the piece within it
        keep outside (fan-triangulated)
        if rest is empty: stop
    # what is left in rest lies inside the box: dropped
    ```

  - **Triangles.** Pieces are fan-triangulated; a triangle under 1e-9 area is dropped. Triangles stay in their sub-mesh; each sub-mesh's `first`/`count` is rebuilt; an emptied sub-mesh drops. Vertices are de-duplicated per part by exact tuple. More than 65535 vertices in a part raises `ValueError`.
  - **Parts.** An emptied part drops; `dam` and `pair` are made again with `cache.pair_parts` on the names left.
  - **Points** (wheel points with headlights/taillights, fx points, people points): dropped inside an erased box or a closed slice, moved when behind the slice.
  - **Box.** `bbox_min/max` are measured again over the non-`_dam` parts.
  - **Period.** `find_period` returns the smallest p > tol such that every vertex of every non-`_dam` part with ylo ≤ y ≤ yhi − p has a vertex at (x, y + p, z) with the same UV, each within tol, and yhi − ylo ≥ 2p. The candidates are the y differences from the region's lowest vertex to every region vertex with the same x, z and UV.
  - **`periods`.** Take p from `find_period`. Of k = 1 … ⌊(yhi − ylo) / p⌋, keep those whose new length (box length − k·p) lies in [min, max]. Take the one nearest target, then `close_slice(ylo, ylo + k·p)`. No p gives `"no period between ylo and yhi"`, no k gives `"no whole number of periods gives a length in [min, max]"`, each with the numbers.
  - **Summary:** `<name> (<source>, <ops in words>: <L> x <W> x <H>, w/l <w/l>, <V> vertices, <T> triangles)`.

- [ ] **Step 1: Write the failing tests** on synthetic `cache.Model`s built in the test (a tube of rings 1 unit apart, UV v alternating 0/1 by ring, so the period is 2):
  - `test_split_on_plane`: a triangle with a vertex exactly on the plane gives two pieces with no zero-area triangle; the interpolated midpoint has UV (0.5, ·), colour rounded, unit normal.
  - `test_erase_box`: a 2×2×2 cube's mesh with a box over its top half: no vertex with z > 0 + 1e-6 is left, and the box is measured again.
  - `test_close_seam`: the tube y ∈ [−4, 4], `close_slice(-1, 1)`: the length is 6, and the vertices on the seam plane from both sides coincide in position and UV.
  - `test_points_follow`: points behind the slice move by its width, points inside drop, points in front stay.
  - `test_part_erased_whole` and `test_pairs_after_drop`: an `_ok` part erased whole leaves its `_dam` unpaired (`pair == -1`), and the other pairs are re-indexed.
  - `test_period_found` (2.0 within 1e-6), `test_period_none` (rings at irregular spacing: None), `test_period_uv_breaks` (one ring's UV changed: None).
  - `test_periods_op`: region [−3, 3], target 4, window [3.5, 5] gives k = 2 and length 4; window [7.5, 9] gives None with the reason text.
  - `test_too_many_vertices`, `test_bad_matrix`, `test_parse_list` (a good list; a bad op and a forward-referenced source, each with its line number).
- [ ] **Step 2: Run** `python3 -I tests/gta3_xbox_derive_test.py -v`. Expected: FAIL (no module).
- [ ] **Step 3: Implement** `derive.py` to the rules above.
- [ ] **Step 4: Run** the test, then the build gate through `slot.sh`. Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 trains and trucks for GTA2's 3D view: models cut from the disc's own, by box and by slice".

### Task 3: The converter writes the derived models

**Files:**
- Modify: `tools/gta3_xbox_cars.py`; `tests/gta3_xbox_cache_test.py`.
- Create: `tools/gta3_xbox/derived.txt`.

**Interfaces:**
- Consumes: Task 2's `derive.parse_list` and `derive.derive`; Task 1's `findings.md`.
- Produces:
  - `convert <iso> <outdir> [--derived PATH]`, default `tools/gta3_xbox/derived.txt` beside the module.
  - An IDE entry of type `train` is built with `car_model` (wheel name `""`, wheel scale 1.0) as a source only. It is not written and not in the index, and is no longer listed under `skipped`. Its textures go into `textures.bin` when it is built (the docstring says so).
  - A source is kept in memory only if the list names it.
  - The list is applied in order after the cars. Each derived model is written as `<name>.g3m` (cache v3) with an index line `car <name> <name>.g3m`, and joins the sources, so a later line can derive from it. A derived name equal to a GTA III car raises `ValueError`.
  - A new summary line after `weapons:`: `derived: <summary>, ...; not written: <name> (<reason>), ...`, with `none` for an empty side. A model whose source was not written is `(no model <source>)`.
  - `derived.txt` holds the four lines, each with the comment giving the Task 1 measurement behind its numbers:
    - `train_s train periods:<ylo>,<yhi>,11.4,7.5,12`
    - `train_flat train_s erase:-inf,inf,-inf,inf,<floor z>,inf`
    - `linerun_cab linerun erase:-inf,inf,-inf,<cab back y>,<chassis top z>,inf erase:-inf,inf,-inf,<behind first rear axle y>,-inf,inf`
    - `linerun_box linerun erase:-inf,inf,<cab/box boundary y>,inf,-inf,inf`

- [ ] **Step 1: Update and add tests:**
  - `test_synthetic_convert`: the exact stdout gains `derived: none; not written: train_s (no model train), train_flat (no model train_s), linerun_cab (no model linerun), linerun_box (no model linerun)`.
  - `test_synthetic_derived`: the synthetic disc gains a `testtrain` IDE line of type `train` and a ring-tube `.dff` (period 2, length 8). A list `testtrain_s testtrain periods:-3,3,4,3.5,5` plus `testtrain_x testtrain periods:-3,3,4,7.5,9`, passed with `--derived`:
    - `testtrain_s.g3m` is written and indexed, with a 4.0-long box and no wheel;
    - `testtrain_x` is listed under `not written` with the period reason;
    - no `testtrain.g3m` is written.
  - `RealConvert`: `test_real_convert` exempts the names of `derived.txt` from the wheel and fx-point checks. A new `test_real_derived` checks that each derived model is written or listed with a reason. Written ones have: `train_s` length in [7.5, 12]; `train_flat` the same length as `train_s` and max z ≤ its floor; `linerun_cab` length in [4.1, 6.9], or the bound changed to the axle's value with the comment from `derived.txt`; `linerun_box` with no `wheel_lf_dummy` or `wheel_rf_dummy` point. It prints the `derived:` line.
- [ ] **Step 2: Run** `python3 -I tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement**, and write `derived.txt` from `findings.md`.
- [ ] **Step 4: Convert for real** into `work/vehicles2/gta3-cars` with `GTA3_XBOX_ISO` set, through `slot.sh`. Expected: exit 0, all four derived written; record the `derived:` line and each model's box in `findings.md`. If one is not written, stop and report its reason: the table will fall back for it, and the owner hears why.
- [ ] **Step 5: Build gate.** Commit: "GTA3 trains and trucks for GTA2's 3D view: the converter writes the shortened train, the flat wagon, the cab and the box".

### Task 4: The table's fallback and anchor, and the new lines

**Files:**
- Modify: `src/macos/gta2_cars3d.{c,h}`; `src/macos/gta2_view3d_cars.m` (`model_of`, `gta2_view3d_cars_draw`); `config/gta2-gta3-cars.txt`; `tools/gta3_xbox/carnames.txt`; `tests/gta2_cars3d_test.c`.

**Interfaces:**
- Consumes: Task 3's model names and real boxes (`findings.md`); Task 1's `hitch` finding.
- Produces:
  - `g3c_entry_t` gains `char alt[32]` (`or=`, `""` none) and `int at` (`at=`: 0 centred, 1 front, −1 back). The line grammar becomes `<gta2-key> <gta3name|none> [scale=<f>] [flip] [burnt] [or=<gta3name>] [at=front|back]`, at most 7 tokens. These are errors with their line number: an empty or too-long `or=`, `or=none`, `or=` on a `none` line, and an `at=` other than front or back.
  - `const g3c_model_t *g3c_entry_model(const g3c_cache_t *c, const g3c_entry_t *e, int *used_alt)` returns the model of `e->name`, else of `e->alt` with `*used_alt = 1`. It returns NULL for `none` or when neither is in the cache.
  - `float g3c_at_shift(const g3c_entry_t *e, float sprite_len)` returns `0.5 * sprite_len * (1 - e->scale) * e->at`, and 0 for NULL or centred.
  - `model_of` uses `g3c_entry_model`. The fallback logs once per key: `[3d] cars: key %d -> %s not in the cache; using %s`. With neither present, it logs: `key %d -> %s (or %s), which is not in the cache; drawn as a box`.
  - The draw moves the model's centre along the sprite's forward (before `flip`) by `g3c_at_shift(en, pl.len)`. The moved centre feeds `v3d_car_matrix`, the shadow (`gta2_view3d_shadow_car`) and the eye distance. `v3d_car_pitch` stays on the sprite.
  - `carnames.txt`: a derived name is a line `<name> derived`; the header comment says so.

- [ ] **Step 1: Write the failing tests** in `tests/gta2_cars3d_test.c`:
  - `test_table_or_at`: `"59 train_s or=coach\n55 linerun_box scale=0.55 at=front or=linerun\n"` parses with `alt` "coach", then `at == 1` and scale 0.55. Each bad case above returns -1 with `"line 1"`.
  - `test_entry_fallback` (v1 fixture): `nope or=testcar` gives testcar with `used_alt == 1`; `testcar or=nope` gives testcar with 0; `nope or=nope2` gives NULL; `none` gives NULL.
  - `test_at_shift`: length 2, scale 0.55 gives 0.45 (front), −0.45 (back), 0 (centred), within 1e-6.
  - `test_real_table`, updated:
    - `carnames.txt` has 56 names, 4 of them marked `derived`;
    - a use counts both the name and the `or=` (each GTA III car at most twice outside the wrecks, the stretch three times, as now), and the distinct non-derived cars in use stay 49;
    - every derived name is used, and every line whose name is derived has an `or=` naming a non-derived car;
    - the spec's lines: 59 `train_s`/`coach`, 60 `train_s`/`barracks`, 61 and 66 `train_flat`/`flatbed`, 63 and 64 `linerun_cab`/`yankee`, 55 and 65 `linerun_box`/`linerun` with `at` set, and 6 `securica` with no `or=`.
- [ ] **Step 2: Build and run** `ctest -R gta2_cars3d` through `slot.sh`. Expected: FAIL.
- [ ] **Step 3: Implement** the parser, the two functions, `model_of` and the draw.
- [ ] **Step 4: Write the table lines.**
  - Each comment gives the w/l against GTA2's, as the other lines do. 60 says "the closest: GTA III's train uses the same carriage in front"; 6's comment loses "is not converted".
  - 55 and 65: `scale=<s>` with s = L_box × (1.0 / L_cab) / 2.0, from Task 3's boxes; the comment shows the sum and the blocks it fills (about 1.1).
  - `at=` is `front` if Task 1 found `hitch front`, else `back`.
- [ ] **Step 5: Build gate.** Expected: PASS. Commit: "GTA3 trains and trucks for GTA2's 3D view: the table's fallback and anchor, and the trains, cabs and trailers mapped".

### Task 5: Seen, measured and written up (the plan's one batch of game runs)

**Files:**
- Modify: `docs/macos.md` (the GTA2 in 3D section: convert again for trains, cabs and trailers; `derived.txt`; `or=` and `at=`), `docs/gta2-remaster-audit.md` (a dated section in Portuguese, "Vista 3D com trens do GTA III: medido e escrito"), `docs/PROGRESS.md`.
- Captures in `work/vehicles2/after/`.

- [ ] **Step 1: Captures** with `--cars3d-dir work/vehicles2/gta3-cars`, the same views as Task 1's "before":
  - a train at a station, a train on a curve and a ramp;
  - the articulated truck from the side and from above;
  - the transporter with cars.

  Then the same views with today's cache (`build-macos/bin/gta3-cars`): the stand-ins, no box. Look at each: no seam on the shortened carriage, no hole into a mesh's inside, and the train does not cross a tunnel or bridge ceiling.
- [ ] **Step 2: The builder's checks,** each written in the audit section with its capture or log line:
  - whether a train reaches the wreck state (smoke from a subway car);
  - the cab and trailer joint: overlap or gap, recorded as a limit, not adjusted;
  - the height of the cars on the transporter against `train_flat`'s floor (the log's `on 66: dz`), recorded as a limit;
  - for 66, a comparison capture against `trailer.dff`, which is not chosen (decision 5).
- [ ] **Step 3: Replay compare:** walk, drive and `route.keys`, each with "3D cars" on "GTA III models" and on "boxes". Expected: 0 differing ticks.
- [ ] **Step 4: `leaks`** with the option on and off. Expected: the same count. **Fps:** wil at 1080p, today's cache against the new one, 3 alternating runs, first window dropped. No change expected.
- [ ] **Step 5: Install,** after every check passed and with the controller's go-ahead (other runs use the folder): `python3 -I tools/gta3_xbox_cars.py convert <iso> build-macos/bin/gta3-cars`.
- [ ] **Step 6: Docs.** Limits to state: the box trailer fills about 1.1 of 2.0 blocks (owner's decision), the locomotive is the carriage, 6 stays the Securicar, the joint and the carried cars' height as seen.
- [ ] **Step 7: Build gate.** Commit: "GTA3 trains and trucks for GTA2's 3D view: seen, measured and written up".
