# GTA2 in 3D, mode B: shots, sparks, the flamethrower and the electro gun the GTA III way — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** In GTA2's 3D view, redraw GTA2's weapon effects with GTA III's textures from the user's disc, plus one extra tied to something the game does:
- the flamethrower's jet becomes GTA III flames;
- the electro gun's pieces become ribbons of light;
- GTA2's bullet in flight (a code object) becomes a tracer along its own motion;
- impact dots become stretched sparks;
- GTA2's own muzzle flash particle becomes a GTA III `gunflash`, at the 3D weapon's muzzle once people Part C draws it;
- the extra: a smoke puff where a bullet lands. No blood: GTA2 draws none (case (c)).

**Architecture:**
- **Trace (done).** `GTA2_3D_CHECK=shots` closed the open questions (Task 1, `49eaf57`, on main as `df1671a`).
- **Converter.** The cars converter packs eight more `particle.txd` textures into `textures.bin` by name, as the shadows did, with no format change.
- **Pure C.** A module `src/macos/gta2_shots3d.{c,h}` holds what is new and testable:
  - the axis and the ribbon;
  - the address tracker (address and class);
  - the impact groups and the bullets' ends;
  - the puff pool;
  - the flash's texture pick and (Task 6b) its owner;
  - the mean colour.
- **Classes.** `gta2_fx3d.c`'s classifier gains the new type 8 classes, with the exact ranges seen. The bullet is not a type 8 rel: it is a type 4 code object of kind 254 or 265 (`obj_read`'s `obj_model`), flagged by `gta2_view3d.m`.
- **Drawing.** `gta2_view3d_fx.m` draws them in its existing blended passes (add and see-through), behind F10's "3D effects".

**Tech Stack:** Python 3 standard library; C11, Objective-C, Metal; CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-shots-gta3-design.md` (approved by the owner on 11 Dec 2026, every recommendation: approach 2), with its section "Resultado da etapa 0" and the correction note under its stage-0 table.
- Facts: `.superpowers/sdd/fx2-research/shots-findings.md` (the trace, findings 1–9) and its review `.superpowers/sdd/2026-12-11-gta2-3d-shots-gta3/task-1-review.md` (the moving-shooter and dual-pistol qualifiers).
- Research: `.superpowers/sdd/fx2-research/fx2.md`.
- It builds on `2026-12-10-gta2-3d-fire-wrecks-gta3.md` (the effects module), `2026-12-11-gta2-3d-shadows-gta3.md` (the textures-by-name pattern) and `2026-12-11-gta2-3d-props-gta3.md` Task 9 (`obj_read`, on main since `86b00e4`).

**Revised on 11 Dec 2026 on Task 1's trace (ledger Ruling S10).** The first version took rels `0xC5..0xC8` for the bullet. The trace showed:
- `0xC6..0xC8` is GTA2's own muzzle flash, still for 3 ticks, 0.304 block in front of the shooter, one per shot; `0xC5` is never drawn.
- The bullet in flight is a type 4 code object, kind 254 (machine guns) or 265 (pistols), moving 0.1875 block a tick, born on the flash's tick. A dual pistol fires two kind-265 bullets per single flash.

So:
- Task 4's tracer follows the bullet object, not a particle.
- Task 6's flash replaces GTA2's flash particle where it sits: one per particle life, never one per bullet. The "a new bullet address is a shot" trigger and the 0.75-block proximity rule are gone.
- Task 7 (blood) has no work: case (c).
- The preflight findings S2–S4 and rulings R1–R3 are folded in. R3's sprite-shooter candidates are moot: `G3SH_SPRITE_FLASH` is 0, so no ped sprite carries a flash of its own.

**Starts:**
- Task 1 is done. Task 2 (the converter) runs first, in the converter queue (ledger K1).
- Tasks 3, 4, 5 and 6 run in order.
- Task 6b runs after people Part C's Task 3 is on main (ledger R1).
- Task 7: nothing to build (case (c)); Task 8's docs carry it.
- Task 8 is last; it waits for 6b.

**Shared with work in flight (expect merge conflicts here):**
- `src/macos/gta2_view3d.m`:
  - the props plan: `obj_read` and the props loop in `draw_sprites` (Task 9, on main), Tasks 9b and 10;
  - peds2 Parts A–C (the ped capture);
  - the HUD, water, sky and cardetail plans.
- `tools/gta3_xbox_cars.py` and `tests/gta3_xbox_cache_test.py`: the converter queue (ledger K1): water T1 (landed: `env_map` returns 5 values), shots T2, trains T3, cardetail T2, peds2 Part C T1; and this plan's Task 6b (the `muzzle` point).
- `src/macos/gta2_view3d_peds.{h,m}`: peds2 Parts A–C. Task 6b adds `gta2_view3d_peds_muzzle` after Part C's Task 3.
- `CMakeLists.txt`, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `README.md`: every plan.

**Cross-plan lines, for the controller to carry to the other ledgers:**
- **Props (Task 9b, in flight):** code object kinds **254 and 265** are GTA2's bullets in flight (shots-findings 2). They belong to this plan's tracer (Task 4).
  - The props table gets no `object 254` or `object 265` line, and Task 9b leaves them out of the loose objects it maps.
  - Shots Task 4 makes the props loop in `draw_sprites` skip them (`g3sh_bullet_kind`). Until then, an unmapped kind keeps its card, as props' Task 9 already does.
- **Sky (K3):** the sky's tone must not darken the added shot quads (tracer, sparks, flash, electro). The see-through puff follows `U.tint`. Whichever lands second checks it.
- **peds2 Part C:** Task 6b writes `int gta2_view3d_peds_muzzle(uint32_t ped, float pos[3], float dir[3])` in `gta2_view3d_peds.{h,m}`, after Part C's Task 3. Part C does not write it (its "Out of scope": no muzzle flash).

## Global Constraints

- **Platform:** macOS ARM64 (Apple Silicon) only. Metal is the only graphics API. No Vulkan, MoltenVK, DXVK, Wine, CrossOver or Rosetta.
- **Dependencies:** none new. The Python is standard library only, run with `python3 -I`.
- **Game logic:**
  - Drawing only: guest memory is read, never written. Physics, collisions, scripts, missions and AI are untouched.
  - `tools/compare_gta2_replay.py` reports 0 differing ticks with "3D effects" on and off.
  - **Never the game's `rand`:** every draw-side choice (which of the four flashes) comes from a hash of the sprite's address and the tick, like `hash01` in `gta2_view3d_fx.m`.
  - **A type 8 sprite's `+8` is never read as an object.** The bullet's object is `obj_read`'s (type 4 only, owner-checked: `[obj+4] == spr`).
- **Other games:** GTA 1, GTA London 1969 and GTA London 1961 are untouched; all of this runs only in GTA2's 3D view.
- **Isolation:** the new code lives in GTA2-only files.
- **No game files distributed:**
  - Nothing from the disc enters the repo or a release.
  - Real conversions go to `/private/tmp/claude-501/s/141904988071/scratchpad/shots-cache/` until Task 8's install.
  - The owner's `build-macos/bin` changes only there.
- **Honest:**
  - No stubs, hacks or artificial returns.
  - **No effect without a source:** each effect is the skin of something the game drew, or (the puff) born of a bullet the game drew ending where GTA2's sparks start. No invented gravity, velocity, casings, pellets or blood.
  - **Exact ranges, no margin:** only what the trace saw. These stay GTA2's:
    - the ambient dot `0x10`;
    - the fire's sparks `0x03..0x11`;
    - the smoke `0x61..0x6E` (still the fire plan's `0x60..0x6E` class);
    - `0xC5` (never drawn) and `0x83` (never seen).
  - A cache without the new textures logs `[3d] fx: convert again for GTA III shots` once. The jet still works from the `flame` role; everything else stays the game's sprite.
  - **Never both flashes** (spec anti-goal "clarão duplicado"): when the GTA III flash is drawn for a particle life, that particle's sprite is taken on all its ticks. When it cannot be drawn, GTA2's particle is drawn and the GTA III flash is not.
- **Blend rule:** a BC1 texture is only ever added (`SRCALPHA, ONE`). What darkens (`bullethitsmoke`) is BC3, drawn see-through (`SRCALPHA, INVSRCALPHA`). `blood` (BC1) is not used.
- **Every effect optional:** all of it follows "3D effects" (`[game] fx3d=gta3|sprites`). There is no new option (spec decision 9). With `sprites`, nothing here runs.
- **Memory:**
  - The tracker, the bullets' ends, the new sparks of a frame and the puffs are fixed arrays. No allocation per frame or per particle.
  - `leaks` is the same with "3D effects" on and off.
- **Values pinned by the spec and Task 1 (H unless said):**
  - **Type 8 ranges:**
    - jet `0x49..0x58`;
    - electro `0xAF..0xBE`;
    - flash `0xC6..0xC8` (GTA2's muzzle flash);
    - sparks `0x7F..0x82`. Sparks also come from cars scraping; same rel, same skin.
    - No blood range.
  - **Bullet:** a type 4 sprite whose object kind (`[obj+0x18]`, `obj_read`) is 254 (machine gun, silenced machine gun) or 265 (pistol, dual pistol). It moves 0.1875 block a tick, straight. Its image is 2×3, long side 0.047 block.
  - **Axis:** the corner edge 0 → 3 is the image's long side and points forward along the sprite's angle, for the flash, jet, bullet and (M, one life) electro.
  - **Addresses:** one particle per address per life. Addresses are reused at once and across classes (flash, spark and bullet share one sprite pool). A reused address restarts at its new class's birth rel.
  - **Lives:**
    - jet 12 ticks, 0.245 to 0.545 block;
    - electro 4 ticks, about 0.27 block;
    - flash 3 ticks (c6, c7, c8), still, 0.304 block in front of the shooter;
    - sparks 6 ticks, 6 a bullet (24 a shotgun shot), born at the bullet's last place (median 0.06 block), the bullet ending 0..2 ticks before.
  - **Electro:** a `streek` ribbon along its own axis, the length of its corners, added, in the measured mean colour of GTA2's frame, plus a fainter `coronastar` point in the middle.
  - **Bullet tracer:** a `streek` ribbon along the bullet object's motion, from the place it had a tick before to its place now. On its first tick, its image's length along its axis, ending at its place. Fixed width, within 0.03..0.06 block. It replaces the bullet object's GTA2 sprite.
  - **Sparks:** stretched along their last tick's motion, added; a still one is a `white` point.
  - **Puff:** `bullethitsmoke`, see-through, about 0.5 s, growing and fading, on the game's time (it stands while paused). One per impact group (the new sparks of one frame within 0.25 block of each other) whose first point is within 0.25 block of a bullet's last place seen 0..2 ticks before. Car-scrape groups get none.
  - **Flash:** one of `gunflash1..4` by the hash (address, birth tick), camera-facing, added, for one game tick (1/30 s, spec decision 6).
    - It takes the place of GTA2's flash particle: one per particle life, drawn on the life's first tick. The life's later ticks are taken and not drawn.
    - It is never one per bullet: the dual pistol's two bullets have one flash.
    - It sits at the particle's own place. Task 6b moves it to the 3D weapon's muzzle when the particle's shooter is drawn with a GTA III weapon.
    - The flamethrower and the electro gun get none (they have no flash particle).
  - **Shooter (6b only):** no sprite or object word holds it (`G3SH_SHOOTER_WORD`: none). The flash sits 0.304 block in front of the shooter along its axis, so the shooter is the ped drawn as a model whose place is within 0.1 block of `flash − 0.304 · axis`.
  - **Blood:** case (c). None is drawn (owner's decision 2), and `bloodsplat2` and `bloodpool_64` are not converted.
- **Silent and slotted:**
  - Every test and game run uses `GTA_AUDIO_MUTE=1`.
  - Every build and game run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "WHAT (recomp-new-worl): ~N min" CMD...`.
- **Build gate:** before each commit that touches C, Objective-C or CMake: `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "build+ctest (recomp-new-worl): ~8 min" zsh -c 'cmake --build build-macos && GTA_AUDIO_MUTE=1 ctest --test-dir build-macos --output-on-failure'`. It builds every target, `gta1` included, and must pass.
- **Test batching (the owner's rule):**
  - Game runs (captures, replay, fps, leaks) happen once, in Task 8.
  - Tasks 2–6b do build, ctest and review only.
  - Task 1 was the trace and the exception.
- **Addresses:** every GTA2 address is cited where it is used, from the research or the findings, and checked in the lift.
- **Commits:** in English, starting "GTA3 shots for GTA2's 3D view: ...". No Co-Authored-By and no tool attribution. Each commit names its files (`git commit -- <paths>`); this checkout is shared.

## Review Focus

1. **A sprite address reused by another class, or one that comes back after a gap.** The flash, the spark and the bullet share one sprite pool. A reused address is newborn: a new flash or puff where due, and never a ribbon stretched from the old particle's place. Pinned by Task 4's `test_track_reused`, `test_track_class_change` and `test_track_gap`.
2. **A ribbon whose axis points at the camera, or has zero length** (a bullet on its first tick, a still spark). It is still a visible camera-facing quad, with no NaN. Pinned by Task 3's `test_ribbon_axis_at_camera` and `test_ribbon_zero_length`.
3. **An old cars cache** (v2, or v3 without the shot textures), or a texture of the wrong format. The jet stays GTA III; the other kinds stay sprites; one log line. A BC1 texture never goes see-through. GTA2's flash particle stays when any `gunflash` is missing. Pinned by Task 2's `test_shot_wrong_format` and Task 3's `test_have_kinds`.
4. **A pause or a level change mid-burst.** Puffs stand while paused. The tracker, the bullets' ends and the puffs empty on a level or view restart (`reset`). Pinned by Task 5's `test_puff_pause` and Task 4's `test_track_reset`.
5. **A burst, or sparks with no shot.**
   - The dual pistol's two bullets per flash get one GTA III flash.
   - The electro gun's 16 sprites a tick, held for seconds.
   - A car scraping the pavement makes sparks but no puff.
   - Full tables replace their stalest entry and count it, with no allocation.
   - Pinned by Task 6's `test_flash_dual_pistol` and `test_flash_one_per_life`, Task 5's `test_puff_needs_bullet` and `test_puff_pool_full`, Task 4's `test_track_full`, and Task 8's fps run with the electro gun firing nonstop.

---

### Task 1: Stage 0a, the weapon particles traced (trace) — DONE

**Done:** `49eaf57` on `shots-t1`, landed on main as `df1671a`; review approved (`task-1-review.md`). The trace (`shots_on`, `shots_note`, `shots_frame` in `src/macos/gta2_view3d.m`) stays as a diagnostic: it also follows type 4 code objects of kinds 254 and 265, and any kind seen moving.

**Files (as built):**
- `src/macos/gta2_view3d.m`: `GTA2_3D_CHECK=shots`, a fixed table of 1024 addresses, one line a tick per followed sprite, capped at 400 lines a second.
- Untracked: `work/shots/` (`shots.sh`, `tab.py`, `replay.sh`, the runs) and `.superpowers/sdd/fx2-research/shots-findings.md`.
- The spec's "Resultado da etapa 0" and a dated section in `docs/gta2-remaster-audit.md`.

**Interfaces (what it produced, used below):**

| name | value | findings |
|---|---|---|
| `G3SH_FLASH_LO/HI` (the old plan's `G3SH_BULLET_LO/HI`) | `0xC6..0xC8`, GTA2's muzzle flash; `0xC5` never drawn | 1 |
| the bullet in flight | type 4 code object, kinds 254 and 265, 0.1875 block a tick | 2 |
| `G3SH_SPARK_LO/HI` | `0x7F..0x82`, also from cars scraping | 5 |
| `G3SH_BLOOD_LO/HI` | none: case (c) | 6 |
| `V3D_FX_AXIS` | corner 0 → corner 3, forward | 3 |
| `G3SH_SHOOTER_WORD` | none | 7 |
| proximity share | 100% of the player's own shots (only the player fired) | 7 |
| `G3SH_SPRITE_FLASH` | 0 | 8 |
| BASE | 305 in wil, ste and bil | step 1 |

**Gaps carried to Task 8:**
- the shotgun's pellets were never seen in flight;
- one electro bolt only (its axis is M, its colour not measured);
- the flash with a moving shooter is untested;
- only the player fired;
- the 400 lines a second cap cut some lives.

### Task 2: Stage 0b, the shot textures in the cars cache

**Files:**
- Modify:
  - `tools/gta3_xbox_cars.py`:
    - add `SHOT_TEXTURES`, eight (name, mode) pairs: `gunflash1`, `gunflash2`, `gunflash3`, `gunflash4`, `streek`, `white` and `coronastar` with `"add"`; `bullethitsmoke` with `"blend"`;
    - stored by name in `textures.bin` from `models/particle.txd`, no index line, in `env_map`'s particle pass, beside `SHADOW_TEXTURES` and `WATER_TEXTURES`;
    - a texture whose format does not fit its mode (add needs BC1, blend needs BC3) is left out and named;
    - `env_map` now returns six values. This is the second plan to grow it (ledger K1), so it returns `ParticlePass = collections.namedtuple("ParticlePass", "env fx fx_say shad_say water_say shots_say")`, and its one caller reads the fields by name.
    - `bloodsplat2` and `bloodpool_64` are not converted: blood is case (c), so they would have no reader.
  - `tests/gta3_xbox_cache_test.py`:
    - `synthetic_disc`'s `particle` also takes a `{name: format}` dict (a tuple keeps meaning all BC1);
    - `test_synthetic_convert`'s exact stdout gains the `shots:` line (preflight S4). Its place is fixed for every converter plan (ledger): converted / env map / fx textures / shadows / water / **shots** / people points / weapons / derived / textures not found.

**Interfaces:**
- Produces:
  - **A summary line:** `shots: <names> from particle.txd; not in particle.txd: <names>; wrong format (left out): <name> (<fmt>, wants <fmt>)`, with each clause only when it applies, and `shots: none (no models/particle.txd)` without the file.
  - The cache format and version are unchanged (spec decision 2).

- [ ] **Step 1: Write the failing tests:**
  - `test_synthetic_shots`: with `bloodsplat2` also in the disc, all eight are in `textures.bin` by name, `bloodsplat2` is not, and the summary line names the eight.
  - `test_shots_absent`: `particle.txd` without them gives the "not in particle.txd" clause, and the cache still converts.
  - `test_shot_wrong_format`: `streek` given as BC3 and `bullethitsmoke` as BC1 are both left out and named in the "wrong format" clause.
  - `test_synthetic_convert`: the exact stdout with the `shots:` line in its place.
  - `test_real_convert` (gated on `GTA3_XBOX_ISO`) also checks: all eight present; the seven `"add"` ones are BC1; `bullethitsmoke` is BC3.
- [ ] **Step 2: Run** `python3 -I -m unittest tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.** Convert into the scratch `shots-cache/` and record the summary. Run the tests: PASS.
- [ ] **Step 4: Commit:** "GTA3 shots for GTA2's 3D view: the shot textures kept by name".

### Task 3: Stage 1, the flamethrower's jet and the electro gun

**Files:**
- Modify:
  - `src/macos/gta2_fx3d.{c,h}`: the classes, and the jet and electro ranges;
  - `tests/gta2_fx3d_test.c`: in `test_classify_base`, the row `{ 0x49, G3FX_NONE, 0, 0 }` becomes `{ 0x49, G3FX_JET, 0, 16 }`, and `CHECK(g3fx_classify(0x50, NULL, NULL) == G3FX_NONE)` becomes `== G3FX_JET` (preflight S2).
- Create:
  - `src/macos/gta2_shots3d.h` and `src/macos/gta2_shots3d.c`, with this task's part;
  - `tests/gta2_shots3d_test.c`: CTest `gta2_shots3d`, ASan and UBSan, registered like `gta2_fx3d` in `CMakeLists.txt`.
- Modify:
  - `src/macos/gta2_view3d_fx.{h,m}`;
  - `src/macos/gta2_view3d.m`:
    - `v3d_sprite_t` gains `uint32_t va`, set from `g_pend_va`;
    - `fx_take` fills the new fields;
    - the electro colour is measured where the sprite's texels are copied (beside `fire_note_image`'s call), from the surface's `argb`, the way `arrow_seen` reads it.
  - `CMakeLists.txt`: `src/macos/gta2_shots3d.c` in the `gta2` sources, and the test target.

**Interfaces:**
- Produces:
  - **In `gta2_fx3d.h`:**
    - `G3FX_PED_FLAME = 5` names the burning ped's flames (today's literal 5 in `gta2_view3d_fx.m`);
    - `G3FX_JET = 6`, `G3FX_ELECTRO = 7`, `G3FX_FLASH = 8`, `G3FX_SPARK = 9`, `G3FX_BULLET = 10`, `G3FX_KINDS = 11`;
    - `G3FX_BULLET` is never returned by `g3fx_classify`. It is the type 4 bullet object's class, set by the caller (Task 4).
    - Ranges in this task: `{0x49, 0x58, G3FX_JET}` and `{0xAF, 0xBE, G3FX_ELECTRO}`. FLASH (Task 6) and SPARK (Task 4) get theirs later.
  - **In `gta2_view3d_fx.h`:** `v3d_fx_sprite_t` gains:
    - `uint32_t addr` (the sprite's guest address);
    - `float axis[3]`, `len`, `wid` (by `g3sh_axis` on the corners);
    - `uint32_t tick` (`g_game_n`, the world tick, unwrapped).
  - **In `gta2_shots3d.h`:**
    - `int g3sh_axis(const float corner[4][3], float axis[3], float *len, float *wid)`. The axis runs from corner 0 to corner 3 (`V3D_FX_AXIS`, forward along the sprite's angle), unit in xy with z 0. `len` is that side and `wid` the other (0 → 1). It returns 0, or −1 for a degenerate side; the axis is then (1, 0, 0) and len 0.
    - `void g3sh_ribbon(const float a[3], const float b[3], float width, const float eye[3], const float right[3], float out[4][3])`. The corners are a−s, a+s, b+s, b−s, with s = normalize((b − a) × (eye − mid)) · width/2. When that cross product is under 1e-6, or a = b, s = right · width/2.
    - `int g3sh_mean_rgb(const uint32_t *argb, const uint8_t *keyed, int stride, int x0, int y0, int w, int h, float rgb[3])`: the mean of the texels that are not keyed and have alpha ≥ 0.5. It returns how many (0: rgb untouched).
    - `enum { G3SH_GUNFLASH1, G3SH_GUNFLASH2, G3SH_GUNFLASH3, G3SH_GUNFLASH4, G3SH_STREEK, G3SH_WHITE, G3SH_CORONASTAR, G3SH_SMOKE, G3SH_TEXS };` and `extern const char *const g3sh_tex_name[G3SH_TEXS]` (the converter's names; `G3SH_SMOKE` is `bullethitsmoke`).
    - `int g3sh_have(const int tex[G3SH_TEXS], int kind)`: whether a `G3FX_*` kind can be drawn from these indices (−1 absent):
      - JET always (it uses the `flame` role);
      - ELECTRO needs STREEK and CORONASTAR;
      - BULLET needs STREEK;
      - SPARK needs STREEK and WHITE;
      - FLASH needs all four GUNFLASH;
      - any other kind: 0.
  - **In `gta2_view3d_fx.h`:** `void gta2_view3d_fx_electro_colour(const float rgb[3], int texels)`, called once a level by `gta2_view3d.m` when it has measured the electro frame.

- [ ] **Step 1: Write the failing tests:**
  - **`gta2_fx3d`:**
    - `test_classify_jet_electro`: 0x48 EXPLOSION; 0x49 and 0x58 JET; 0x59 NONE; 0xAE NONE; 0xAF and 0xBE ELECTRO; 0xBF NONE.
    - 0x10, 0x00 and 0x03..0x11 are NONE, and 0x61..0x6E are SMOKE, all unchanged.
    - The jet's phase and len (16) over its 16 frames.
  - **`gta2_shots3d`:**
    - `test_axis`: corners (−0.03125, 0), (0.03125, 0), (0.03125, 0.5), (−0.03125, 0.5) (a 4×32 image, corner 0 → 3 northward) give axis (0, 1, 0), len 0.5 and wid 0.0625.
    - `test_axis_degenerate`: four equal corners return −1, with axis (1, 0, 0) and len 0.
    - `test_ribbon_flat`: a = (0,0,0), b = (1,0,0), eye (0.5, 0, 5) and width 0.1 give corners at y ±0.05.
    - `test_ribbon_axis_at_camera`: the eye on the line through a and b gives the `right` fallback, all corners finite.
    - `test_ribbon_zero_length`: a = b gives a square of side `width` across `right`, finite.
    - `test_mean_rgb`: keyed and half-alpha texels are left out; an all-keyed image returns 0.
    - `test_have_kinds`:
      - with STREEK only: BULLET 1, SPARK 0, ELECTRO 0, JET 1, FLASH 0;
      - with GUNFLASH1..3 only: FLASH 0; with all four: FLASH 1.
- [ ] **Step 2: Run** `ctest -R "gta2_fx3d|gta2_shots3d"`. Expected: FAIL.
- [ ] **Step 3: Implement the drawing.**
  - **The 5 s counters:** `g_n_kind` is sized `G3FX_KINDS`, and its loops run to `G3FX_KINDS` (preflight S3).
  - **Texture lookup in `gta2_view3d_fx.m`:** the eight names are looked up once a cache (keyed like `g_tex_said_key`) into `int g_shot[G3SH_TEXS]`. When a kind's textures are absent, it logs `[3d] fx: convert again for GTA III shots (the cars folder has no <names>)` once, and those sprites stay the game's.
  - **`fxq_t`** gains `float p[4][3]` and `uint8_t corners`. When `corners` is set, `build()` uses the four corners instead of the camera-facing square. The uvs follow `p[0]` top-left round to `p[3]` bottom-left.
  - **Jet:**
    - a camera-facing quad as the fire's, its texture from the `flame` role by phase / 16;
    - its size is the corners' larger side × (1 + `FIRE_GROW` · t), added;
    - its alpha is `1 − (1 − FIRE_ALPHA_END) · t`, times the fade.
  - **Electro:**
    - a `g3sh_ribbon` of `streek` from `pos − axis·len/2` to `pos + axis·len/2`, width `wid`, added;
    - its colour is the measured mean, its alpha `ELECTRO_ALPHA · (1 − t)`;
    - a `coronastar` quad at the middle, side `ELECTRO_STAR · wid`, alpha `ELECTRO_STAR_ALPHA · (1 − t)`;
    - until the colour is measured, the electro sprite stays the game's and is counted ("electro: colour not measured yet"). No colour is invented.
    - The by-eye constants are named in `gta2_view3d_fx.m`: `ELECTRO_ALPHA 0.9`, `ELECTRO_STAR 1.5`, `ELECTRO_STAR_ALPHA 0.45`.
  - **The open log** says once which shot textures were found, and the electro colour as `#RRGGBB` with its texel count.
  - **The 5 s line** gains jets and electro pieces.
- [ ] **Step 4: Build gate.** Commit: "GTA3 shots for GTA2's 3D view: the flamethrower's jet and the electro gun".

### Task 4: Stage 2, the bullet's tracer and the sparks, followed by address

**Files:**
- Modify:
  - `src/macos/gta2_fx3d.{c,h}`: the SPARK range `{0x7F, 0x82, G3FX_SPARK}`;
  - `src/macos/gta2_shots3d.{c,h}`;
  - `src/macos/gta2_view3d_fx.{h,m}`;
  - `src/macos/gta2_view3d.m`:
    - `v3d_sprite_t` gains `uint16_t bullet`: the object kind of a type 4 sprite that `g3sh_bullet_kind` accepts, else 0. It is set in `gta2_view3d_sprite` right after `obj_read`, from `g_pend.obj_model` and the sprite's type. Nothing new is read.
    - `fx_take` passes it, and `draw_sprites`' effects loop also takes sprites with `bullet` set.
    - The props loop in `draw_sprites` skips sprites with `bullet` set, beside its `s->flame` skip (the cross-plan line).
  - The tests.

**Interfaces:**
- Consumes: `obj_read`'s `obj` and `obj_model` (`gta2_view3d.m`, props Task 9; type 4 and 5 only, owner-checked).
- Produces:
  - **In `gta2_view3d_fx.h`:** `v3d_fx_sprite_t` gains `int bullet` (0, or the object kind 254 or 265). `gta2_view3d_fx_sprite` takes it as `G3FX_BULLET`, before `g3fx_classify`.
  - **In `gta2_shots3d.h`:**
    - `#define G3SH_KIND_MG 254` and `#define G3SH_KIND_PISTOL 265` (shots-findings 2);
    - `int g3sh_bullet_kind(int obj_kind)`: 1 for those two, else 0;
    - **the table:**
      - `#define G3SH_TRACK 1024` and `#define G3SH_STALE 3` (ticks);
      - `typedef struct { uint32_t addr, tick0, tick; int cls, rel; float pos[3], motion[3]; uint8_t used, has_motion; } g3sh_slot_t;`
      - `typedef struct { g3sh_slot_t s[G3SH_TRACK]; uint32_t replaced; } g3sh_track_t;`
    - `void g3sh_track_init(g3sh_track_t *t)`: empty, counters 0; also the `reset`.
    - `const g3sh_slot_t *g3sh_track_note(g3sh_track_t *t, uint32_t addr, int cls, int rel, const float pos[3], uint32_t tick, int *born)`:
      - `cls` is a `G3FX_*` class; `rel` is −1 for a bullet.
      - **Born:** the address is not held, its class changed, its rel went back (`rel < slot.rel`), or it was last seen more than `G3SH_STALE` ticks ago. A newborn has `tick0 = tick` and `has_motion` 0.
      - **On a later tick:** `motion` = pos − the place noted at the previous tick's first sighting, and `has_motion` is 1. Further sightings in the same tick change nothing.
      - **Full:** the slot least recently seen is replaced and counted in `replaced`. It never returns NULL.
    - `void g3sh_track_age(g3sh_track_t *t, uint32_t tick)` frees slots unseen for more than `G3SH_STALE` ticks.
    - **Constants**, by eye and named: `G3SH_BULLET_W 0.045f` (within the spec's 0.03..0.06) and `G3SH_SPARK_W 0.02f`.

- [ ] **Step 1: Write the failing tests:**
  - **`gta2_fx3d`:**
    - `test_classify_spark`: 0x7E NONE; 0x7F SPARK phase 0 len 4; 0x82 SPARK 3/4; 0x83 NONE.
    - In `test_classify_base`, the row `{ 0x7F, G3FX_NONE, 0, 0 }` becomes `{ 0x7F, G3FX_SPARK, 0, 4 }`; 0xC5..0xC8 stay NONE in this task.
  - **`gta2_shots3d`:**
    - `test_bullet_kind`: 254 and 265 give 1; 253, 255 (the signal lamp), 264, 266, 183 (the thrown grenade) and 0xC5 (the flames) give 0.
    - `test_track_same`: one address over ticks 10, 10 and 11 (moved by (0.1875, 0, 0)) is born once, then has motion (0.1875, 0, 0) and tick0 10.
    - `test_track_reused`: the same address as SPARK with rel 0x82, then 0x7F, is born again with no motion.
    - `test_track_class_change`: the same address as SPARK (tick 10), BULLET (tick 11) and FLASH (tick 12) is born each time, with no motion.
    - `test_track_gap`: seen at tick 10, then at tick 15, is born again.
    - `test_track_reset`: init after notes empties every slot.
    - `test_track_full`: 1025 addresses give `replaced` 1, and the first address is the one gone.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - **Tracking:** each BULLET and SPARK sprite is noted with its class. The table is emptied on the effects' `reset`, and aged once a world tick, at the first sprite of a new tick.
  - **Bullet:** taken when `g3sh_have(BULLET)`, else it stays the game's card. A `streek` ribbon, width `G3SH_BULLET_W`, added, at the height the game's card has (its place's z plus half its drawn height):
    - with motion, from `pos − motion` to `pos`;
    - a newborn, or no motion, from `pos − axis·len` to `pos` (the image's length).
  - **Spark:** moving, a `streek` ribbon from `pos − motion` to `pos`, width `G3SH_SPARK_W`; still or newborn, a `white` camera quad of the corners' larger side. Both added. Car-scrape sparks are the same rel and get the same skin.
  - No gravity or velocity is added: the motion is the game's.
  - **The 5 s line** gains bullets, sparks and the table's `replaced`.
- [ ] **Step 4: Build gate.** Commit: "GTA3 shots for GTA2's 3D view: the bullet's tracer and the sparks".

### Task 5: Stage 3, the impact puff

**Files:**
- Modify: `src/macos/gta2_shots3d.{c,h}`, `src/macos/gta2_view3d_fx.m` and the tests.

**Interfaces:**
- Consumes: Task 4's tracker and its newborn sparks.
- Produces:
  - `int g3sh_groups(const float (*p)[3], int n, float within, int group[])`: single-link groups of the points closer than `within`. `group[i]` is the index of its group's first point; it returns the number of groups.
  - **The bullets' ends** (shots-findings 5: the sparks start where a bullet ended 0..2 ticks before; the bullet's sprite is often reused by a spark at once):
    - `#define G3SH_ENDS 64` and `#define G3SH_END_TICKS 2`;
    - `typedef struct { float pos[3]; uint32_t tick; } g3sh_end_t;`
    - `g3sh_track_t` gains `g3sh_end_t ends[G3SH_ENDS]` and `uint32_t nends` (total pushed; the ring index is `nends % G3SH_ENDS`).
    - `g3sh_track_note` pushes a BULLET slot's last place and tick into `ends` when that slot is reborn as anything or replaced when full. `g3sh_track_init` empties it.
    - `int g3sh_track_bullet_end(const g3sh_track_t *t, const float p[3], float within, uint32_t tick)`: 1 when a bullet was last seen at a tick in [tick − `G3SH_END_TICKS`, tick], within `within` of p in xy. That bullet is either a live BULLET slot or an `ends` entry.
  - `#define G3SH_PUFF_NEAR 0.25f` (block: the spec's impact-group distance).
  - **The puff pool:**
    - `#define G3SH_PUFFS 64` and `#define G3SH_PUFF_LIFE 0.5f`;
    - `G3SH_PUFF_SIZE0 0.25f` and `G3SH_PUFF_SIZE1 0.6f`, `G3SH_PUFF_ALPHA0 0.7f`, by eye;
    - `typedef struct { float pos[3], born, t, size, alpha; uint32_t seq; uint8_t live; } g3sh_puff_t;`
    - `typedef struct { g3sh_puff_t p[G3SH_PUFFS]; uint32_t nlive, replaced, seq; } g3sh_puffs_t;`
  - `void g3sh_puffs_init(g3sh_puffs_t *q)`.
  - `void g3sh_puff_emit(g3sh_puffs_t *q, const float pos[3], float now)`: when full, it replaces the oldest and counts it.
  - `void g3sh_puffs_step(g3sh_puffs_t *q, float now)`: t = age / life. It is dead past 1, or when time went back. Size and alpha are linear in t, from SIZE0 to SIZE1 and from ALPHA0 to 0.

- [ ] **Step 1: Write the failing tests:**
  - `test_groups`: points (0,0), (0.2,0) and (3,0) with within 0.25 give 2 groups, and the first two share index 0.
  - `test_bullet_end_live`: a bullet seen at tick 10 at (1, 1, 2). At tick 11, (1.05, 1) gives 1. At tick 13 it gives 0. At tick 11, (1.5, 1) gives 0.
  - `test_bullet_end_reused`: a bullet at address A over ticks 10 and 11 (last at (1, 0.8125)), then A noted as SPARK at tick 12. At tick 12, (1, 0.8) gives 1, and `nends` is 1.
  - `test_puff_needs_bullet`: three sparks born at one tick within 0.25 of each other, with no bullet ever noted, give a group but no bullet end (car scrapes get no puff).
  - `test_puff_step`: born at 1.0; at 1.25, t = 0.5, size 0.425 and alpha 0.35; at 1.6 it is dead.
  - `test_puff_pause`: stepping twice at the same time leaves it unchanged.
  - `test_puff_pool_full`: 65 emits give `replaced` 1, and the first is gone.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - **Emission:**
    - the sparks born this frame are kept in a fixed array of 256 (more are counted);
    - at the first `build()` of the frame they are grouped with `within` 0.25;
    - one puff is emitted per group whose first point passes `g3sh_track_bullet_end(…, G3SH_PUFF_NEAR, tick)`, at the effects' `level_t`;
    - groups with no bullet end are counted, not puffed.
  - **The pool** follows the effects' time and `reset`, as `g_pool` does.
  - **Drawing:** `bullethitsmoke`, see-through, camera-facing, colour `ENGINE_SMOKE_GREY × U.tint`, sorted with the other quads by distance. It needs `G3SH_SMOKE`; without it, no puff.
  - **The 5 s line** gains puffs (live, most, replaced) and the spark groups with no bullet.
- [ ] **Step 4: Build gate.** Commit: "GTA3 shots for GTA2's 3D view: a smoke puff where a bullet lands".

### Task 6: Stage 4, GTA2's muzzle flash drawn as GTA III's

**Files:**
- Modify:
  - `src/macos/gta2_fx3d.{c,h}`: the FLASH range `{0xC6, 0xC8, G3FX_FLASH}`;
  - `src/macos/gta2_shots3d.{c,h}`;
  - `src/macos/gta2_view3d_fx.m`;
  - the tests.

**Interfaces:**
- Consumes: Task 4's tracker (`tick0` of a slot).
- Produces:
  - `int g3sh_flash_pick(uint32_t addr, uint32_t tick0)` returns 0..3 from a hash of both (the `hash01` mix).
  - `#define G3SH_FLASH_SIZE 0.25f` (block, by eye).
  - **The rule:** a FLASH sprite is noted in the tracker with its class. With `g3sh_have(FLASH)`:
    - it is taken on every tick of its life;
    - the GTA III flash is drawn only while `tick == slot->tick0`.

  Without `g3sh_have(FLASH)`, it is never taken (GTA2's particle is drawn).

- [ ] **Step 1: Write the failing tests:**
  - **`gta2_fx3d`:** `test_classify_flash`: 0xC5 NONE; 0xC6 FLASH phase 0 len 3; 0xC8 FLASH 2/3; 0xC9 NONE. In `test_classify_base`, the row `{ 0xC6, G3FX_NONE, 0, 0 }` becomes `{ 0xC6, G3FX_FLASH, 0, 3 }`.
  - **`gta2_shots3d`:**
    - `test_flash_pick_stable`: (addr, tick0) gives the same value twice; over 1000 addresses all four values occur.
    - `test_flash_one_per_life`: one address as FLASH at rel 0xC6 on tick 10 (two frames), 0xC7 on 11 and 0xC8 on 12. It is born once, and `tick0` is 10 on every return.
    - `test_flash_dual_pistol`: at tick 10, flash address A and bullet addresses B and C. Exactly one FLASH is born and two BULLETs. On ticks 11 and 12, A is born no more.
- [ ] **Step 2: Run.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - **Taken:** the flash sprite on all its ticks. That is what keeps GTA2's flash and GTA III's from both showing.
  - **The flash:**
    - drawn on the life's first tick only (spec decision 6: one game tick);
    - its texture is `gunflash1..4` by `g3sh_flash_pick(addr, tick0)`;
    - camera-facing, side `G3SH_FLASH_SIZE`, added, times the fade;
    - centred at the particle's place, at the height the game's card has (its place's z plus half the side);
    - drawn each frame at the particle's place as read that frame, so a shooter who moves the particle moves the flash.
  - No trigger from bullets, and no shooter: the particle is GTA2's own flash, where GTA2 put it.
  - **The 5 s line** gains flash lives and flashes drawn.
- [ ] **Step 4: Build gate.** Commit: "GTA3 shots for GTA2's 3D view: GTA2's muzzle flash drawn as GTA III's".

### Task 6b: The flash at the 3D weapon's muzzle (after people Part C's Task 3)

Runs once people Part C's Task 3 ("Armed, firing, punching and throwing drawn") is on main: its commit is in `git log main`, and `git grep -n g3pa_ src/macos/gta2_view3d_peds.m` finds the combat branch (ledger R1). Its game check joins Task 8.

**Files:**
- Modify:
  - `src/macos/gta2_view3d_peds.{h,m}`: `gta2_view3d_peds_muzzle`, from the weapon matrix Part C draws with;
  - `tools/gta3_xbox_cars.py`: `weapon_model`'s `cache.Model` gains the fx point `("muzzle", point)`. The point is `data/weapon.dat`'s fire offset for that weapon if the disc's file has one (check it; Part C already reads that file). Else it is the middle of the model box's face at the far end of its longest side. No format change: the model already carries named fx points (ruling R2);
  - `tests/gta3_xbox_cache_test.py`;
  - `src/macos/gta2_shots3d.{c,h}`, `src/macos/gta2_view3d_fx.{h,m}`;
  - `src/macos/gta2_view3d.m`: the frame's peds drawn as models, handed to the effects;
  - the tests.

**Interfaces:**
- Consumes:
  - Part C's drawn weapon matrix (`W_ped · hand`) in `gta2_view3d_peds.m`;
  - `v3d_sprite_t.ped` and `model[i]` in `draw_sprites`;
  - Task 6's flash rule.
- Produces:
  - **In `gta2_view3d_peds.h`:** `int gta2_view3d_peds_muzzle(uint32_t ped, float pos[3], float dir[3])`. It returns 1 when that ped was drawn this frame with a GTA III weapon, with pos the muzzle point through the weapon's drawn matrix and dir its long axis in the world (unit). Else 0.
  - **In `gta2_shots3d.h`:**
    - `typedef struct { uint32_t ped; float pos[3]; } g3sh_ped_t;`
    - `#define G3SH_FLASH_AHEAD 0.304f` (block: the flash in front of its shooter, shots-findings 1, 177 of 177 lives);
    - `#define G3SH_OWNER_TOL 0.1f` (block: more than a running ped's 1/16 block a tick, `gta2_view3d_peds.h`);
    - `int g3sh_flash_owner(const g3sh_ped_t *p, int n, const float flash[3], const float axis[3])`: the index of the ped nearest in xy to `flash − G3SH_FLASH_AHEAD · axis`, within `G3SH_OWNER_TOL`, else −1.
  - **In `gta2_view3d_fx.h`:** `void gta2_view3d_fx_peds(const g3sh_ped_t *p, int n)`. `draw_sprites` calls it after the peds' loop and before the effects' loop, with the frame's K_PED sprites that `model[i]` drew (a fixed array of 256 in `gta2_view3d.m`; more are counted).
  - **The draw:** on a flash life's first tick, if `g3sh_flash_owner` finds a ped and `gta2_view3d_peds_muzzle` returns 1, the GTA III flash is centred at the muzzle. Else it stays at the particle's place (Task 6).

- [ ] **Step 1: Write the failing tests:**
  - **`gta2_shots3d`:**
    - `test_flash_owner_back`: a ped at (10, 10, 2) and a flash at (10, 10.304, 2) with axis (0, 1, 0) give 0. A second ped at (10.2, 10.304), nearer the flash itself, is not picked.
    - `test_flash_owner_tol`: a lone ped 0.15 off the back point gives −1.
    - `test_flash_owner_nearest`: peds 0.02 and 0.08 off the back point give the first.
  - **Python:**
    - `test_weapon_muzzle_point`: a synthetic weapon box from (−0.1, −0.02, −0.03) to (0.4, 0.02, 0.05), with no fire offset, gives muzzle (0.4, 0.0, 0.01);
    - `test_real_convert` also checks that every converted weapon has a `muzzle`.
- [ ] **Step 2: Run** `ctest -R gta2_shots3d` and `python3 -I -m unittest tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.** The 5 s line splits the flashes drawn into "at a muzzle" and "at the particle's place", and counts the flashes whose owner was found but was not drawn with a GTA III weapon.
- [ ] **Step 4: Build gate** and the Python tests. Commit: "GTA3 shots for GTA2's 3D view: the flash at the GTA III weapon's muzzle".

### Task 7: Stage 5, blood — closed by Task 1: case (c)

GTA2 draws no blood (shots-findings 6): no particle outside the known ranges, and no pool in the captures of peds shot dead and run over. Owner's decision 2: no blood without a source. There is no code, no test and no commit. Task 8's docs say so, and Task 2 does not convert `bloodsplat2` or `bloodpool_64`.

### Task 8: Checked in the game, measured, written up and installed (the one game-run batch)

**Files:**
- Modify:
  - `docs/macos.md`: in the "3D effects" text, the shots, the convert-again note and the limits;
  - `docs/gta2-remaster-audit.md`: a dated section in Portuguese;
  - `docs/PROGRESS.md` and `README.md`;
  - `.superpowers/sdd/fx2-research/shots-findings.md` (untracked): a dated section with the gap captures below.
- May modify, by capture only, each with a comment naming its capture:
  - `G3SH_BULLET_W`, `G3SH_SPARK_W` and `G3SH_FLASH_SIZE`;
  - `ELECTRO_*`;
  - the puff's size and alpha.

- [ ] **Step 1: Captures** into `work/shots8/`, before and after, `--3d`, with the scratch cache, on Task 1's route (`work/shots/shots.sh`):
  - the flamethrower's jet;
  - a machine-gun burst into a wall: tracers along the bullets, sparks, puffs;
  - a pistol shot up close: the flash at the particle's place, and at the muzzle after 6b;
  - a dual pistol: one GTA III flash a shot, two tracers;
  - a car scraping the pavement: sparks skinned, no puff.

  Look at each against GTA III's look, and adjust the by-eye constants.
- [ ] **Step 2: The gap captures** (required; with `GTA2_3D_CHECK=shots` on, its lines counted against the 400-a-second cap). A window with dropped lines is run again with one weapon.
  - **Shotgun:** whether its pellets are ever drawn in flight (the trace learns any type 4 kind seen moving), and one GTA III flash a shot. If a pellet kind shows up, write it in the findings and **stop for the controller**. This plan adds no kind on its own.
  - **Electro gun** on a ped in reach, at least five bolts. The axis 0 → 3 is confirmed on each, and the colour is measured and logged. If none is measured, it stays the game's sprite and the docs say so.
  - **A moving shooter:** the player running while firing the pistol and the machine gun. Log whether the c6..c8 place follows the shooter over its 3 ticks. Capture that the GTA III flash sits on the particle (Task 6) or the muzzle (6b) on its tick.
  - **A second shooter:** a cop or a gang member firing near the player (a wanted level). For each flash, the owner `g3sh_flash_owner` gives against the shooter the log shows. **Stop and ask the owner** if it gives the right shooter for fewer than 90% of the flashes of peds drawn with a GTA III weapon (spec: "se a regra ... errar muito, parar e me chamar").
- [ ] **Step 3: Honesty runs:**
  - a cars cache converted before Task 2: jet GTA III, the rest sprites, one line;
  - a scratch cache without `gunflash4`: GTA2's flash particle drawn, no GTA III flash;
  - F10 "3D effects" toggled twice mid-burst, with captures: no doubled particle, and never both flashes.
- [ ] **Step 4: Replay compare:** "3D effects" on and off, on Task 1's route. Expected: 0 differing ticks.
- [ ] **Step 5: Leaks:** the same count with "3D effects" on and off, after a 10-minute run with a city change and every weapon fired.
- [ ] **Step 6: Fps:** wil, 1080p and 4K, `--fps 120`, "GTA III" against "sprites", three alternating runs each, with the electro gun firing nonstop, the first window dropped. Expected: within the noise of the fire plan's figures.
- [ ] **Step 7: Docs.**
  - The ranges, and that GTA2's flash is the c6..c8 particle, now drawn as GTA III's.
  - The bullet as the type 4 code object.
  - Blood: case (c), none.
  - The electro gun as a design choice (spec decision 4).
  - What stays out: casings, the rocket's trail, the water jet, debris, and the shotgun's pellets if Step 2 saw none.
- [ ] **Step 8: Install.**
  - Convert the owner's disc into `build-macos/bin/gta3-cars/` again (ledger K2: with main HEAD's converter). This is the only write there.
  - Run the build gate. Commit: "GTA3 shots for GTA2's 3D view: checked, measured and written up".
