# GTA2 in 3D, mode B: car details (lights, sirens, dents) on the GTA III models — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Show on the GTA III car models what GTA2 draws as the car's second image: each dented corner and the broken windscreen as the model's `_dam` parts, and the headlights, brake lights, siren, roof light and rear emergency lights as GTA III coronas, exactly when GTA2 shows them.

**Architecture:**
- **The source is the delta mask at `car+8`**, read every frame and never latched. It is what GTA2's 2D draws over the car (`gta2_hd.c:347-358`), so broken lights, the hazard and alarm flashing, the siren's two phases and the respray all come with it.
- **Pure C does the rules:**
  - the dent rule beside `g3c_part_drawn` in `gta2_cars3d.c`;
  - the light bits, the light points and the delta pixels in a new `gta2_view3d_carlight.{c,h}`;
  - the corona queue in a new `gta2_view3d_corona.{c,h}`.
- **Metal draws the coronas:** a small module, `gta2_view3d_corona.m`, draws every corona of the frame additively, depth tested and not written, after the sprites. The sky plan reuses it for the street lamps.
- The converter pairs `_ok`/`_dam` parts more tolerantly and stores GTA III's `corona` texture. The cache format does not change.

**Tech Stack:** Python 3 standard library; C11, Objective-C and Metal; CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-cardetail-gta3-design.md` (approved by the owner on 11 Dec 2026, with all the recommendations). Research, with every address: `.superpowers/sdd/cardetail-research/cardetail.md` (scripts `g2dis.py`, `table.py`, `callers2.py` beside it). It builds on `docs/superpowers/plans/2026-12-10-gta2-3d-cars-gta3.md` and on the shadows plan's `gta2_view3d_shadow` module.

**Starts:**
- Tasks 1 and 2 share no file and may run at once.
- Task 3 needs Task 2's pairs only for its real captures (Task 7). It may start after Task 1.
- Task 4 needs nothing and may run beside Task 3. Task 5 needs Tasks 1, 3 and 4. Task 6 needs Task 5. Task 7 is last.
- The sky plan (`2026-12-11-gta2-3d-sky-gta3.md`) consumes Task 4's module and Task 5's headlight list. Land them on main before its Task 6.

**Files shared with work in flight.** Expect merge conflicts in these files, and keep both sides:
- `src/macos/gta2_view3d_cars.m`, `src/macos/gta2_cars3d.{c,h}`, `tests/gta2_cars3d_test.c`. People stage 2, Part A, opens the car doors. It edits the same draw code and must rotate the door part that `g3c_part_drawn_dented` picks.
- `src/macos/gta2_view3d.m` (the car read in `fx_read`, `city_pass`, `draw_sprites`). The props plan's Tasks 9, 9b and 10 edit it, and so do people stage 2's Parts A–C and the sky plan.
- `src/macos/gta2_view3d_shaders.metal.h`. The props, people stage 2 and sky plans edit it.
- `tools/gta3_xbox_cars.py`, `tools/gta3_xbox/cache.py`, `tests/gta3_xbox_cache_test.py`: people stage 2.
- The shadows module (`gta2_view3d_shadow.*`) on main: this plan only calls it.
- `CMakeLists.txt`, `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`: everyone.

## Global Constraints

- **Platform:** macOS ARM64 / Apple Silicon only. Metal is the only graphics API. No Vulkan, MoltenVK, DXVK, Wine, CrossOver or Rosetta.
- **Dependencies:** none new. The Python is standard library only, run with `python3 -I`.
- **No change to game logic:**
  - Nothing changes physics, collisions, scripts, missions or AI.
  - Nothing writes to guest memory. Every pointer chase uses the checked `guest_read`.
  - `tools/compare_gta2_replay.py` gives 0 differing ticks with "3D cars" on GTA III and on boxes.
- **Other games:** GTA 1, GTA London 1969 and GTA London 1961 build and run as before. All new code is in the GTA2 target only, and every CMake change is in the GTA2 target and its tests.
- **No game files in the repo or in releases.**
  - The `corona` texture comes from the owner's own disc, through the converter, into the local cache.
  - Fixtures are synthetic.
  - Before the final install, real conversions go to `/private/tmp/claude-501/s/141904988071/scratchpad/cardetail-cache/`. They never go into `build-macos/bin`.
- **No stub, hack or artificial return.** What cannot be read is counted in the log, never invented. The spec's table of what is read and what would be a choice is binding.
- **Optional:**
  - Everything follows "3D cars" on "GTA III models". There is no new option (owner's decision 6).
  - With boxes, nothing here runs, and the car keeps GTA2's second image as today.
  - A cache without `corona` gives no coronas, and logs `[3d] cars: convert again for GTA III car lights` once.
- **Memory:** `leaks` gives the same count with the option on and off. No allocation per frame: queues are static arrays, and per-model measurements are made once.
- **Values pinned by the spec:**
  - The dent bits are 0 rear right, 1 rear left, 2 front left, 3 front right, 4 windscreen.
  - The headlights are bits 6/23, or 11/28 when CARI `+0x0D` & 2 (pop-up). The brake lights are bits 5/22. The roof light is bits 15/16, the rear emergency lights bits 17 (right) / 18 (left).
  - Unmirrored deltas are the car's left. GTA III's left is −x.
  - The CARI record is `[[0x00670684]+0x5C][model]`, with `+0x0C` and `+0x0D`, read once per loaded style.
  - The headlights glow white and the brake lights red.
  - Owner's decision 1: the corona is on whenever the bit is set, weak by day and strong in the dark.
  - Owner's decision 2: a door takes `_dam` only when both corners of its side are dented.
  - Owner's decision 3: the door swing stays people stage 2 Part A's, with "3D cars" and "3D people" both on.
  - Spec decision 4: the taillights glow only with the brake bit.
- **Batching game runs (owner's rule):** captures, replay, fps, `leaks` and the soak run once, in Task 7. Task 1 is a trace and runs the game. Every other task is build, `ctest` and review only.
- **Machine:**
  - Every run uses `GTA_AUDIO_MUTE=1`.
  - Every build and game run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`.
  - Build gate: `cmake --build build-macos -j 6` (every target, `gta1` included), then `ctest --test-dir build-macos --output-on-failure` (all of it), before each commit that touches C, Objective-C or CMake.
- **Commits:** English, in the repo's style (a title, a blank line, a body), starting "GTA3 car details for GTA2's 3D view: ...". No Co-Authored-By and no tool attribution.
- **Docs:** `docs/gta2-remaster-audit.md` sections are in Portuguese and dated. `docs/macos.md` and `docs/PROGRESS.md` follow their own language.
- **Addresses:** every GTA2 address used is checked in the lift (`src/recomp/gen_gta2`) and cited in a comment where it is used.

## Review Focus

1. **A car reused, repaired or resprayed:** the dents and lights follow `car+8` this frame, and nothing is kept from the frame before. Pinned by Task 3's `test_dents_follow_mask` (the rule has no state) and Task 7's respray capture.
2. **A pop-up headlight model, or a normal model with a door open:** bits 11/28 are headlights only when the CARI flag says pop-up. Otherwise they are door frames and never a corona. Pinned by Task 5's `test_lit_popup`.
3. **A model or cache lacking a piece** (no `headlights` or `taillights` dummy, no delta 15–18, a v1/v2 cache, no `corona`): that light is not drawn, the reason is counted, and nothing crashes. Pinned by Task 5's `test_point_missing`, Task 6's `test_delta_malformed` and Task 7's honesty run.
4. **A flipped table entry** (`flip`): corners and lights turn half a turn with the model. Pinned by Task 3's `test_dents_flip` and Task 5's `test_point_flip`.
5. **A police chase with many sirens, a traffic jam with brake lights:** the corona queue is capped, counted and never allocates. Pinned by Task 4's `test_queue_full` and Task 7's fps table.

---

### Task 1: The light and dent bits traced (recon, runs the game)

**Files:**
- Modify: `src/macos/gta2_view3d.m`: `GTA2_3D_CHECK=cardetail`.
  - Per tick, for each car within 12 blocks of the camera, log: `car+8`, `car+0xA4`, `car+0x9C`, the model (`car+0x84`), CARI `+0x0C`/`+0x0D`, and the car's absolute sprite index in the style's delta table (`style+0x54`) with its delta count.
  - Once per model, log the pixel centroid (image x, y) and the pixel count of each delta 5, 6, 15, 16, 17 and 18, from the style's runs (walked as `gta2_hd.c`'s `comp_map` walks them).
- Create (git-ignored): `work/cardetail/` key scripts, and `.superpowers/sdd/cardetail-research/trace-findings.md`.
- Modify: `docs/gta2-remaster-audit.md`, a dated section in Portuguese.

**Interfaces:**
- Produces, for Tasks 5 and 6, in `trace-findings.md`, each row citing log lines:
  - the bit table confirmed or corrected;
  - the left side: delta 6's centroid on a non-pop-up model lies at image x > w/2 (the plan's assumption) or < w/2;
  - the headlights on with the engine, by day;
  - the pop-up models;
  - the models that set 15/16 and 17/18, and the models whose 11–20 or 15–18 change without being a light (model 19, the script command `0x0047D1E0`). These become `V3D_CARLIGHT_NOT_LIGHT[]`;
  - the read that gives the absolute sprite index. It is checked against `GTA2_HD_TRACE`'s `composite ... sprite` lines (`entry+4`).

- [ ] **Step 1: Write the trace.** It only reads memory, with `guest_read`, and is off unless `GTA2_3D_CHECK` contains `cardetail`.
- [ ] **Step 2: Write one key script** using the game's own codes, as people stage 2's trace 0a did. It covers:
  - driving, braking and stopping;
  - a front-left hit and a rear-right hit;
  - the respray shop;
  - a police chase with the siren;
  - a taxi;
  - a pop-up headlight car;
  - a parked car's alarm.
- [ ] **Step 3: Run it once** with `GTA2_3D_CHECK=cardetail,trace` and `GTA2_HD_TRACE=1`, through the slot. Then fill the findings.
  - If the findings contradict the spec's table, adjust the table and note it.
  - Stop and ask the owner only if reading the mask itself is wrong.
- [ ] **Step 4: Replay compare,** trace on against off: 0 differing ticks. Build gate.
- [ ] **Step 5: Commit** `src/macos/gta2_view3d.m` and the audit section: "GTA3 car details for GTA2's 3D view: the light and dent bits traced".

### Task 2: The converter pairs tolerantly and keeps the corona

**Files:**
- Modify: `tools/gta3_xbox/cache.py` (`pair_parts`), `tools/gta3_xbox_cars.py` (`CORONA_TEXTURES`, `env_map`, the summary).
- Test: `tests/gta3_xbox_cache_test.py`.

**Interfaces:**
- Produces:
  - `pair_parts(names)` keeps today's result for every name today's rule pairs. Only the names left unpaired then go through a second pass, which matches them by a tolerant stem: trailing digits and whitespace stripped, then one `_ok`/`_dam` removed, then `_hi` removed.
  - `CORONA_TEXTURES = ("corona",)` from `models/particle.txd`, stored in `textures.bin` by name with no index line, as `SHADOW_TEXTURES` is.
  - The summary line is `coronas: corona from particle.txd`, or `coronas: none; not in particle.txd: corona`.
  - The format version does not change.
- Consumed by Tasks 3 and 5. The C reader is unchanged.

- [ ] **Step 1: Write the failing tests:**
  - `test_pairs_tolerant`, on three lists, one per disc case:
    - `boot_hi_ok`, `boot_hi_dam01`, `wing_lf_hi_ok01`, `wing_lf_hi_dam`, `bump_rear_hi_ok`, `bump_rear_dam`, `door_rr_hi_ok`, `"door_rr_hi_dam\t"`, `door_lf_hi_oka`, `door_lf_hi_dama`: the five pairs are matched both ways (bobcat, bus, esperant, peren, diablos);
    - `chassis_hi`, `bump_rear_hi_dam`: the `_dam` part stays `(1, -1)` (panlant);
    - `chassis_hi`, `bonnet_hi_ok`, `windscreen_hi_ok`: both stay `(0, -1)` (fbicar, rhino).
  - The existing `test_pairs` assertion `x_dam01 -> (1, -1)` still holds.
  - `test_corona_absent`: a synthetic disc without `corona` says so and stores nothing; with it, `corona` is in `textures.bin`.
  - `test_real_convert_v2` gains two checks: bobcat's `boot_hi_dam01` pairs with `boot_hi_ok`, and `corona` is present.
- [ ] **Step 2: Run** `python3 -I -m unittest tests/gta3_xbox_cache_test.py -v`. Expected: FAIL.
- [ ] **Step 3: Implement.** The log counts the parts left unpaired by model, as `unpaired: <model> <part>...`.
- [ ] **Step 4: Run** the tests. Then convert once into the scratch cache, with `GTA3_XBOX_ISO` set, and record the summary and the unpaired list. Expected: PASS, exit 0, 3 unpaired parts left (panlant, fbicar, rhino).
- [ ] **Step 5: Commit:** "GTA3 car details for GTA2's 3D view: dented parts paired by their stem, and GTA III's corona kept".

### Task 3: Dents by corner

**Files:**
- Modify: `src/macos/gta2_cars3d.{c,h}`, `tests/gta2_cars3d_test.c`.
- Modify: `src/macos/gta2_view3d.m`:
  - `v3d_sprite_t` gains `uint32_t car_deltas`;
  - `fx_read` reads `car+8` with `guest_read` in the `type == 2` branch, beside the `car+0x74` read. It is 0 when unread. Cite the setters `sub_00422F00` and `sub_004213D0`, and the compare at `0x0044B0C3`;
  - `car_model` copies it.
- Modify: `src/macos/gta2_view3d_cars.{h,m}`:
  - `v3d_car_t` gains `uint32_t deltas`;
  - `draw_model` takes `uint32_t dents` and calls `g3c_part_drawn_dented`. The wheels pass 0;
  - replace the "no lights" item of the file comment with this plan's rules.

**Interfaces:**
- Produces, in `gta2_cars3d.h`:
  - `#define G3C_DENT_RR 0x01u`, `G3C_DENT_RL 0x02u`, `G3C_DENT_FL 0x04u`, `G3C_DENT_FR 0x08u`, `G3C_DENT_SCREEN 0x10u`, and `G3C_DENT_MASK 0x1Fu`.
  - `uint32_t g3c_dents_flip(uint32_t dents)`: swaps FL with RR and FR with RL; the screen bit stays.
  - `int g3c_part_drawn_dented(const g3c_model_t *m, uint32_t i, int state, uint32_t dents)`. A paired part takes its `_dam` side when `g3c_part_drawn`'s rule for `state` says dam, or when its corner rule holds. Otherwise it takes the `_ok` side. An unpaired part behaves exactly as `g3c_part_drawn`. With `dents == 0`, the result equals `g3c_part_drawn` for every part and state.

    The corner rule matches the part name's prefix:

    | prefix | `_dam` when |
    |---|---|
    | `wing_lf` / `wing_rf` / `wing_lr` / `wing_rr` | FL / FR / RL / RR |
    | `bump_front`, `bonnet` | FL or FR |
    | `bump_rear`, `boot` | RL or RR |
    | `windscreen` | SCREEN |
    | `door_lf`, `door_lr` | FL and RL |
    | `door_rf`, `door_rr` | FR and RR |

  - The caller passes `car->deltas & G3C_DENT_MASK`, through `g3c_dents_flip` when the table entry says `flip`.
- For people stage 2 Part A: the door that swings is the part `g3c_part_drawn_dented` draws.

- [ ] **Step 1: Write the failing tests** in `tests/gta2_cars3d_test.c`, on a synthetic model built in the test. Its parts are the 12 prefixes above, each with `_ok`/`_dam`, plus an unpaired `chassis_hi`.
  - `test_dents_each_bit`: each single bit dents exactly its parts in the table.
  - `test_dents_doors`: FL alone leaves `door_lf` ok, FL|RL dents `door_lf` and `door_lr`, FR|RR dents the right doors.
  - `test_dents_union`: SMOKING with dents 0 dents the bonnet; SMOKING with RL dents the bonnet and the rear parts.
  - `test_dents_flip`: `g3c_dents_flip(G3C_DENT_FL) == G3C_DENT_RR`, `(FR) == RL`, `(SCREEN) == SCREEN`, and applying it twice gives the input back.
  - `test_dents_follow_mask`: a dent set and then cleared (the respray) gives `_ok` again.
  - `test_dents_zero_same`: dents 0 equals `g3c_part_drawn` for all four states, and a v1 model is unchanged.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_cars3d --output-on-failure` through the slot. Expected: FAIL (it does not build).
- [ ] **Step 3: Implement** the rule and the wiring.
- [ ] **Step 4: Build gate.** Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 car details for GTA2's 3D view: each dented corner on the model".

### Task 4: The corona module (shared with the sky plan)

**Files:**
- Create: `src/macos/gta2_view3d_corona.{c,h}` (pure C: the queue and the brightness rule), `src/macos/gta2_view3d_corona.m` (Metal), `tests/gta2_view3d_corona_test.c` (CTest `gta2_view3d_corona`).
- Modify:
  - `src/macos/gta2_view3d_shaders.metal.h`: `k_v3d_corona_src`;
  - `src/macos/gta2_view3d.m` (`city_pass`);
  - `src/macos/gta2_view3d_cars.m` (`gta2_view3d_cars_exit` also calls `gta2_view3d_corona_exit`);
  - `CMakeLists.txt` (the GTA2 target's sources, `-fno-objc-arc` for the `.m`, and the test with ASan and UBSan, as `gta2_view3d_shadow_test` has).

**Interfaces:**
- Produces, in `gta2_view3d_corona.h`:
  - `#define V3D_CORONA_MAX 2048`, `V3D_CORONA_TEX 8`, and `V3D_CORONA_DAY 0.3f`. The last is GTA III's sunny midday SprBght (`timecyc.dat`), the weakest a corona gets.
  - `typedef struct { float pos[3]; float size; float rgb[3]; float intensity; } v3d_corona_t;`: 32 bytes, the shader's instance. `size` is the half side in blocks; `rgb` is 0..1; `intensity` is the final factor.
  - `typedef struct { v3d_corona_t c[V3D_CORONA_TEX][V3D_CORONA_MAX]; int n[V3D_CORONA_TEX]; uint32_t lost; } v3d_corona_queue_t;`
  - `void v3d_corona_clear(v3d_corona_queue_t *q)`.
  - `int v3d_corona_push(v3d_corona_queue_t *q, int slot, const v3d_corona_t *c)`: 0, or −1 (counting `lost`) when the slot is out of range, the slot is full or `intensity <= 0`.
  - `float v3d_corona_bright_ambient(float a)`: the brightness from GTA2's scene light `a` (`gta2_light_ambient()`, 0..1), `clamp(max(V3D_CORONA_DAY, 1 - a), V3D_CORONA_DAY, 1)`. GTA2's daylight (1.0) gives the GTA III midday 0.3, and a dark level gives up to 1.
- Produces, for Objective-C:
  - `int gta2_view3d_corona_frame(id<MTLRenderCommandEncoder> e, const void *u, size_t ulen, const float view[16], float bright)` begins a frame: it clears the queue and keeps U, the camera's right and up (the view's rows) and `bright`.
  - `float gta2_view3d_corona_bright(void)` returns this frame's brightness, which car and lamp coronas multiply into their intensity.
  - `int gta2_view3d_corona_slot(id<MTLTexture> t)` returns this frame's slot for a texture (the same slot for the same texture), or −1 for nil or when the slots are full.
  - `void gta2_view3d_corona_add(int slot, const float pos[3], float size, const float rgb[3], float intensity)`.
  - `void gta2_view3d_corona_flush(id<MTLRenderCommandEncoder> e)` draws one instanced draw per used slot and ends the frame. The encoder's pipeline, depth state and buffers 0–2 are then the coronas'.
  - `void gta2_view3d_corona_exit(void)`.
- **Who supplies `bright`, and who owns the headlights:**
  - This plan passes `v3d_corona_bright_ambient(gta2_light_ambient())`.
  - The sky plan, when "3D sky" is GTA III, passes its SprBght instead and changes nothing else here.
  - The headlight and brake-light coronas belong to this plan (Task 5). The sky plan draws the headlight beam on the ground and no car corona.
- **Drawing:**
  - Each corona is a camera-facing quad at `pos`, moved toward the eye by `size` (so the lamp housing or the car body that holds the light does not cut it, while a wall between the eye and the light still hides it).
  - The colour is `rgb * intensity * texture`, multiplied by `(1 - fog)`, the city's fog at `pos`.
  - The blend is ONE, ONE. Depth is tested (less) and not written.
  - Instances go into one of 3 `MTLBuffer`s, each of `V3D_CORONA_TEX * V3D_CORONA_MAX` instances, made once at GPU init and cycled by frame.
  - Under `GTA2_3D_CHECK=coronas`, a line every 5 s gives the coronas per frame by slot, and `lost`.

- [ ] **Step 1: Write the failing tests:**
  - `test_push_and_clear`.
  - `test_queue_full`: `V3D_CORONA_MAX + 3` pushes give 3 × −1 and `lost == 3`.
  - `test_bad_slot`: slot −1 and slot `V3D_CORONA_TEX` give −1.
  - `test_zero_intensity`.
  - `test_bright_ambient`: 1.0 → 0.3, 0.5 → 0.5, 0.0 → 1.0, 1.4 → 0.3, −0.2 → 1.0.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_view3d_corona --output-on-failure` through the slot. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - The queue is static.
  - In `city_pass`, call `gta2_view3d_corona_frame` after `uniforms()` and before `draw_city`, so the props can queue. Call `gta2_view3d_corona_flush` after `draw_sprites` and before `draw_arrows`.
  - A GPU failure is said once, and nothing is drawn.
- [ ] **Step 4: Build gate.** Expected: PASS. No corona is queued yet, so the picture is unchanged.
- [ ] **Step 5: Commit:** "GTA3 car details for GTA2's 3D view: a corona pass".

### Task 5: Headlights and brake lights

**Files:**
- Create: `src/macos/gta2_view3d_carlight.{c,h}` (pure C), `tests/gta2_view3d_carlight_test.c` (CTest `gta2_view3d_carlight`, linking `gta2_cars3d.c` and `gta2_g3tex.c`, with ASan and UBSan).
- Modify: `src/macos/gta2_view3d.m`:
  - the CARI flags per model in `static uint8_t g_cari[256][2]`, read again when `[STYLE_VA]` changes, through the record `car_key` already finds. Cite the testers `0x0041FF10` and `0x0041FEC0`;
  - `v3d_sprite_t` and `v3d_car_t` gain `uint8_t cari[2]`.
- Modify: `src/macos/gta2_view3d_cars.{h,m}`, `CMakeLists.txt`.

**Interfaces:**
- Consumes:
  - Task 3's `deltas`;
  - Task 4's `gta2_view3d_corona_slot`, `gta2_view3d_corona_add` and `gta2_view3d_corona_bright`;
  - `gta2_view3d_cars_texture` for `corona` (looked up by name in `cache_open`, as `shad_car` is);
  - Task 1's findings.
- Produces, in `gta2_view3d_carlight.h`:
  - `enum { V3D_CL_HEAD_L, V3D_CL_HEAD_R, V3D_CL_BRAKE_L, V3D_CL_BRAKE_R, V3D_CL_ROOF_A, V3D_CL_ROOF_B, V3D_CL_REAR_R, V3D_CL_REAR_L, V3D_CL_N };`
  - `uint32_t v3d_carlight_lit(uint32_t deltas, int popup, int model)` (`model`: the car's key when it is under 256, else −1) returns a mask of `1u << V3D_CL_*`:
    - the heads are bits 6/23, or 11/28 when `popup`;
    - the brakes are bits 5/22;
    - ROOF_A/B are bits 15/16;
    - REAR_R/L are bits 17/18.

    ROOF and REAR are never lit for a model in `V3D_CARLIGHT_NOT_LIGHT[]` (model 19 and Task 1's list). Those are counted by the caller as "not a light".
  - `int v3d_carlight_point(const g3c_model_t *m, int light, int flip, float out[3])` returns 1 with a model-space point for `HEAD_*` and `BRAKE_*`, or 0 when the model lacks the dummy:
    - HEAD uses `headlights` and BRAKE uses `taillights`;
    - the left side is `x = -|x|` and the right `+|x|`;
    - with `flip`, the car's front lights are on the model's `taillights` and its brake lights on `headlights`, and left and right swap.
- Produces, in `gta2_view3d_cars.h`, for the sky plan:
  - `typedef struct { float pos[3]; float fwd[2]; float alpha; } v3d_headlight_t;`: a lit headlight's world point, the car's forward and its fade.
  - `int gta2_view3d_cars_headlights(const v3d_headlight_t **out)` returns the frame's lit headlights so far (at most 512). It is valid from the cars' draws until `gta2_view3d_cars_end`.
- **Drawing:**
  - The points go through the car's matrix (`v3d_car_matrix`: fit, lift, pitch).
  - The head colour is `V3D_CL_HEAD_RGB` white and the brake colour `V3D_CL_BRAKE_RGB` red.
  - The sizes are `V3D_CL_HEAD_SIZE` and `V3D_CL_BRAKE_SIZE` blocks, with the brake's intensity `V3D_CL_BRAKE_GAIN` over the head's, as GTA III's brake is stronger. Set these by eye against GTA III captures in Task 7, and write the reason beside each constant.
  - The intensity is `gta2_view3d_corona_bright() * car->alpha`.
  - A charred car (`g3c_charred`) has no lights.

- [ ] **Step 1: Write the failing tests:**
  - `test_lit_bits`: each bit gives its light.
  - `test_lit_popup`: bits 11/28 give the heads only with `popup`, and bits 6/23 with `popup` give none.
  - `test_lit_broken`: a mask with dent FL and no bit 6 gives no HEAD_L. The mask is the truth.
  - `test_lit_not_light`: model 19 with bits 15–18 gives no ROOF or REAR.
  - `test_point_side`: a model with `headlights` (0.74, 2.10, 0.11) gives HEAD_L (−0.74, 2.10, 0.11) and HEAD_R (0.74, 2.10, 0.11).
  - `test_point_flip`: HEAD_L with flip is (+|x|, taillights y, z).
  - `test_point_missing`: a model with `has_taillights = 0` gives 0 for BRAKE_*.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_view3d_carlight --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
  - Remove the line "cars: lights not shown (no readable state)".
  - The 5 s line counts the lights drawn by kind, the missing points, the not-a-light bits, and whether there was no `corona`.
- [ ] **Step 4: Build gate.** Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 car details for GTA2's 3D view: headlights and brake lights as GTA III coronas".

### Task 6: The siren, the roof light and the rear emergency lights

**Files:**
- Modify: `src/macos/gta2_view3d_carlight.{c,h}`, `tests/gta2_view3d_carlight_test.c`, `src/macos/gta2_view3d_cars.m`, `src/macos/gta2_view3d.m` (the car's absolute sprite index, by Task 1's read, into `v3d_car_t.sprite`).

**Interfaces:**
- Produces, in `gta2_view3d_carlight.h`:
  - `int v3d_delta_centroid(const uint8_t *runs, uint32_t size, int w, int h, int mirrored, float out[2])` walks the style's runs (u16 offset, u8 len, then len pixels, pitch 256) as `gta2_hd.c`'s `comp_map` does, mirrored for the bits ≥ 22. It returns the pixel count, with the centroid at pixel centres in `out`, or −1 for malformed runs or pixels outside w×h.
  - `int v3d_delta_colour(const uint8_t *runs, uint32_t size, const uint32_t pal[256], uint8_t out[3])` returns the mean RGB of the brightest quarter of the delta's pixels (by luminance, at least one), and the count, or −1.
  - `void v3d_delta_to_model(const float px[2], int w, int h, const float part[4], const g3c_model_t *m, float out[2])` maps image pixels to model x,y:
    - `un`, `vn` are the pixel's fractions within the part that shows;
    - `y = bbox_min.y + vn * (bbox_max.y - bbox_min.y)`, because the image's bottom is the front;
    - `x = centre.x - (un - 0.5) * (bbox_max.x - bbox_min.x)`, because image +x is the car's left, −x in GTA III. If Task 1 found the opposite, flip the sign here and in the test, and note it.
  - `int v3d_model_top_z(const g3c_cache_t *c, const g3c_model_t *m, float x, float y, float *z)` returns 1 with the highest z where a vertical line at (x, y) meets a triangle of the solid intact mesh, or 0 when none:
    - the solid intact mesh is the parts `g3c_part_drawn(m, i, G3C_INTACT)` draws, without `extra*`;
    - it leaves out see-through sub-meshes (material alpha < 255, or the texture's alpha flag; `c` may be NULL).
- In `gta2_view3d_cars.m`, the per-model measurement (key × delta 15..18) is made once, at the model's first draw with the style at hand, into `static` storage. It holds the state (−1 cannot), the model point and the rgb. The palette is the sprite's own (not the remap), from the style's PALX/PPAL as the tile and sprite upload code reads them. Cite where.
- **Drawing:**
  - The corona goes at the point lifted `V3D_CL_ROOF_LIFT` blocks, while its bit is lit (`v3d_carlight_lit`). So the alternation is the game's.
  - The size is `V3D_CL_SIREN_SIZE`, set by eye.
  - The intensity is `car->alpha` at any hour, not dimmed by day. GTA III's sirens show by day, and the owner's dimming rule is for headlights and brake lights.
- **When it cannot be done:** a delta that cannot be read gives no corona for that delta, and the log names the model once.

- [ ] **Step 1: Write the failing tests:**
  - `test_delta_centroid`: a synthetic run picture (two runs, 6 pixels) gives the known centroid; mirrored gives `w - x`.
  - `test_delta_malformed`: a truncated run, and a pixel past w, each give −1.
  - `test_delta_colour`: of 8 pixels, the 2 brightest set the mean.
  - `test_delta_to_model`: the image's bottom-right pixel maps to the model's front and −x side. The image centre maps to the bbox centre.
  - `test_top_z`: a synthetic two-level box mesh gives the roof's z inside it and 0 outside. A see-through sub-mesh above the roof is ignored.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_view3d_carlight --output-on-failure`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Build gate.** Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 car details for GTA2's 3D view: sirens, roof lights and rear emergency lights from GTA2's own picture".

### Task 7: Checked in the game, measured, installed and written up (the plan's one game-run batch)

**Files:**
- Modify: `docs/macos.md` (the car details, and converting the car cache again for pairs and coronas), `docs/gta2-remaster-audit.md` (a dated section in Portuguese: findings, limits, numbers), `docs/PROGRESS.md`, and `README.md` ("In progress / next").
- Captures go in `work/cd7/` (git-ignored).

- [ ] **Step 1: Captures, before and after,** with the scratch cache, viewed by the builder:
  - a car dented on each side;
  - a car braking;
  - headlights on by day and in a dark level, if one is reachable;
  - a broken headlight;
  - a police car in both siren phases;
  - a taxi;
  - an alarm flashing;
  - a respray, before and after;
  - a pop-up headlight car.

  Tune the `V3D_CL_*` sizes and gains by eye against GTA III captures, and write them down. If a corona shows cut behind the glass, change the depth rule and note it (spec decision 7).
- [ ] **Step 2: Honesty runs:**
  - an old cache without `corona`: one log line, no coronas, dents still drawn;
  - "3D cars" on boxes: the second image as today.
- [ ] **Step 3: Replay compare:** the walk and drive routes with "3D cars" on GTA III and on boxes, and F9 toggled. Expected: 0 differing ticks.
- [ ] **Step 4: Fps.** Measure wil at 1080p and at 4K with `--fps 120`, against the build before Task 3: 3 alternating runs each, with the first window dropped. Expected: the mean drops by no more than 5%.
- [ ] **Step 5: Leaks and soak.** `leaks` with the option on and off gives the same count. A 30-minute soak with a city change and the option toggled, with `leaks` every 5 minutes, shows no growth.
- [ ] **Step 6: Build gate,** `gta1` included, and the full `ctest`.
- [ ] **Step 7: Install.** This is the only time the owner's files are replaced. Convert into `build-macos/bin/gta3-cars` (the converter writes `.tmp`, then renames), and confirm the summary line.
- [ ] **Step 8: Docs, then commit:** "GTA3 car details for GTA2's 3D view: checked, measured and written up".
