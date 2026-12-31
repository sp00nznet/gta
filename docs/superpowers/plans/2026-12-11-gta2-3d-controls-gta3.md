# GTA2 in 3D, mode C: GTA III controls and camera — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** With the new option "3D controls" at "GTA III", GTA2's 3D view gets GTA III's camera and, on foot, camera-relative movement:
- a tether camera on foot and a chase camera in a car, turned by the mouse and the right stick;
- look behind (and to the sides in a car), centre and three distances;
- on foot, the arrows, WASD and the left stick give a direction on the screen, and the host turns it into GTA2's own up, left and right keys once a tick.

With "GTA 2" (the default) the 3D view plays exactly as today.

**Architecture:**
- **The camera** (pure C, `gta2_view3d_cam.{c,h}`): a second update, `v3d_cam_update_gta3`, beside today's `v3d_cam_update`, which stays as it is. Plus `v3d_ang16_of_heading`, the exact inverse of `v3d_heading_of_ang16`.
- **The translator** (pure C, new `gta2_controls3d.{c,h}`, prefix `c3_`):
  - the intent from keys, dpad, stick and the tick script;
  - the per-tick choice of keys, with a one-tick prediction of GTA2's turn ramp;
  - who owns each movement key (the hand, the pad, the translator);
  - the binding checks.

  It knows nothing of SDL or guest memory, and returns the key changes to make.
- **The host glue** (new `gta2_controls3d_host.{c,h}`, GTA2 only):
  - reads the game (checked reads, never a write);
  - chains a key hook after F10's;
  - takes the pad's stick, dpad, right stick and clicks through two GTA2-only hooks in `gta_pad.c`;
  - asks win32hle for the relative mouse;
  - injects keys with `hle_input_key` from the existing tick hook (the top of `sub_00445A20`, `gta2_replay_tick`). The lift is not regenerated.
- **The view** (`gta2_view3d.m`): `live_camera` uses the GTA III camera when the option is on and the player is the target in control mode 0. It publishes the shown yaw for the translator.
- **The proof tool** (new `tools/gta2_actions_to_keys.py`): turns a mode C session's logged actions into a plain `GTA2_TICK_KEYS` script. That script, replayed with mode C off, must give the same tick log.

**Tech Stack:** C11, Objective-C and Metal; SDL2 (already linked); Python 3 standard library (`python3 -I`); CTest.

**Spec:** `docs/superpowers/specs/2026-12-11-gta2-3d-controls-gta3-design.md` (approved by the owner on 11 Dec 2026; every "Decisão do dono" and "Decisões minhas (aceitas pelo dono)" binds).
- Research, with every address: `.superpowers/sdd/controls-research/controls.md`.
- The turn log the ramp comes from: `work/fire/p4/{run,ticks}.log`.

**Starts and file ownership:**

| task | owns (only this task edits these) |
|---|---|
| 1 (stage 0) | `src/macos/gta2_main.c` (`host_command`, `window_pump`: the scripted hand); `src/macos/gta2_replay.c` (the tick split, the read export); `src/macos/gta2_controls3d_host.{c,h}` (new: the tick entry and the bindings log); `CMakeLists.txt` (that source in `gta2`); the spec's "O que se sabe"; `docs/gta2-remaster-audit.md`; `work/c0/` (git-ignored) |
| 2 | `src/macos/gta2_view3d_cam.{c,h}`; `tests/gta2_view3d_cam_test.c` |
| 3 | `src/macos/gta2_controls3d.{c,h}` (new); `tests/gta2_controls3d_test.c` (new); `CMakeLists.txt` (the test target, the source in `gta2`) |
| 4 | `tools/gta2_actions_to_keys.py` (new); `tests/gta2_actions_to_keys_test.py` (new); `CMakeLists.txt` (its test) |
| 5 | `src/macos/gta_menu.c`, `tests/gta_menu_test.c`; `src/macos/gta_pad.c`; `src/macos/gta2_main.c`; `src/macos/gta2_controls3d_host.{c,h}`; `src/macos/gta2_view3d.{h,m}` (`live_camera` and the new yaw getter only); `tools/audit_gta2_macos.py` |
| 6 | `src/macos/gta2_controls3d_host.c`; `src/macos/gta2_replay.c` (the `mc-*` names) |
| 7 | the constants tuned by image (`gta2_view3d_cam.c`, `gta2_controls3d.h`); `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `README.md`; the spec's numbers; `work/c7/` (git-ignored) |

Tasks 1 and 2 run in parallel, each in its own worktree. Task 4 starts after Task 1 (it takes the bit order). Task 3 starts after Tasks 1 and 2. Task 5 starts after Task 3 (it uses the binding checks). Task 6 starts after Task 5. Task 7 is last.

**Shared with work in flight. Expect merge conflicts in these files, and keep both sides:**
- `src/macos/gta2_view3d.m`: the props plan (Tasks 9 and 9b, the `props-t9` worktree has it modified), peds2 Parts A–C (the people's dispatch and reads) and the shadows (`draw_sprites`). This plan touches only `live_camera` and adds `gta2_view3d_cam_yaw`.
- `src/macos/gta2_view3d.h` (peds2 Part A adds to it), `CMakeLists.txt` (every plan adds sources and tests: separate hunks), `tools/audit_gta2_macos.py` (flags), `src/macos/gta_menu.c` and `src/macos/gta2_main.c` (any new F10 item or host command).
- `docs/macos.md`, `docs/gta2-remaster-audit.md`, `docs/PROGRESS.md`, `README.md`: every plan's last task appends sections.
- The AO plan (`2026-12-11-gta2-3d-ao.md`) also edits `gta2_view3d.m`, in other functions (`face_info`, `chunk_build`, `map_update`, `uniforms`).

## Global Constraints

- **Platform:** macOS ARM64 (Apple Silicon) only, Metal only. No Vulkan, MoltenVK, DXVK, Wine, CrossOver or Rosetta.
- **Dependencies:** none new. Python is standard library only, run with `python3 -I`.
- **The original game logic is preserved.** No change to physics, collisions, scripts, missions or AI:
  - nothing writes to guest memory, not even in a test or a trace build;
  - the game gets keys only through `hle_input_key`, the path a keyboard takes;
  - only GTA2's own movement keys (up, left, right) come from the translator, never down;
  - never left with right, never up with down;
  - at most one change per key per tick;
  - the lift is not regenerated: the existing hook in `sub_00445A20` (`tools/patch_gen_gta2.py`, `gta2_replay_tick`) is the injection point.
- **The audited `screen.c` does not change** (its SHA256 is checked by the build). The host uses what it already offers: `hle_screen_key_hook`, `hle_input_raw`, `hle_input_relative_hook`, `hle_input_vk`, `hle_screen_menu_open`.
- **Only in 3D:** with F9 in 2D, GTA2's controls always.
- **Other games:** GTA 1, GTA London 1969 and GTA London 1961 are untouched.
  - `gta_pad.c` and `gta_menu.c` are shared with GTA1. Their new hooks are NULL there, and its menu has no "3D controls".
  - GTA2-specific code lives in the GTA2-only files above.
- **No proprietary game files** in the repo or in any commit. Sessions live in `work/` (git-ignored) or the scratch folder `/private/tmp/claude-501/s/141904988071/scratchpad/`.
- **No stubs, hacks or artificial returns:**
  - a key the host cannot take is logged and left to the game;
  - a value that cannot be read turns the translator off for that tick (no guessed heading).
- **Every effect is optional.** The option:
  - F10 "3D controls", with the choices "GTA III" and "GTA 2", hint "with the 3D view", GTA2 only;
  - `[game] controls3d=gta3|gta2` in `gta2-macos.ini`; any other value logs `[3d] controls: controls3d=X is not gta3 or gta2; using gta2` and uses gta2;
  - `--controls3d gta3|gta2` and `GTA2_CONTROLS3D` (the command line wins);
  - `host-controls3d` (a script toggle, as `host-props3d`);
  - the default is "GTA 2". With "GTA 2" no new code runs: every hook tests the flag and returns.
- **The audit mode** (`GTA2_SCRIPTED_INPUT_ONLY=1`): physical keys and mouse stay out. The translator gets intents only from the script (`mc-*`, and `host-keydown`/`host-keyup`, which take the physical keys' path through the key hook), and the camera only from the script (`host-camyaw`, `host-mouse`, `host-keydown`).
- **Values pinned by the spec** (the ones marked "starting" are tuned by image in Task 7, and the change is written back into the spec):
  - **The turn ramp:** 20, 40, then 48 Ang16 units a tick. Release when the error left after the pending step is within 24 (6°). Up only while |error| < 240 (60°, settled by Task 1). Never down.
  - **The left stick:** on at 12000, off below 8000. **The right stick:** dead zone 8000.
  - **Pitch:** 0..60°, starting at 15°. The on-foot pivot is at 0.4 block (head height).
  - **Distances on foot:** near 1.2, middle 2, far 4 blocks (starting).
  - **Distances in a car:** near 3, middle today's 5..7 by speed, far 9 (starting).
  - **The car's spring-back:** the player's turn holds for 1.5 s after the last input, then goes to 0 in 0.5 s. Look left −90°, right +90°, behind 180°, while held.
  - **The keys:**

    | action | keyboard and mouse | pad |
    |---|---|---|
    | turn the camera | the mouse | the right stick |
    | look behind | Caps Lock, the middle button | R3 |
    | look to the sides (car) | Q, E | the right stick (turns and springs back) |
    | centre | R | L3 |
    | change distance | C, Home | Back |

    Every other pad button keeps today's GTA2 map (owner's decision).
  - **The mouse** is relative (cursor hidden) whenever mode C is active in 3D. It is let go in the F10 menu, in 2D and in a pause (owner's decision).
  - **The ini settings:** `[game] cam3d_mouse` (degrees per game pixel, 0.15), `cam3d_stick` (degrees a second at full tilt, 180) and `cam3d_invert_y` (0).
- **Memory:** `leaks` unchanged with the option on, off and alternated. No allocation per frame or per tick: fixed static state only.
- **Fps:** in wil at 1080p, the average with "GTA III" may not fall more than 2% under "GTA 2".
- **The owner's test-batching rule (binding):**
  - Game runs (captures, the replay check, fps, leaks, soak, real input) happen once, in Task 7.
  - Task 1 is the recon exception: it runs the game.
  - Every other task: build, unit tests, the full ctest and review only.
- **Machine and tests:**
  - every test and game run is silent, with `GTA_AUDIO_MUTE=1`;
  - every build and game run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "WHAT (recomp-new-worl): ~N min" CMD...`;
  - **the build gate:** every target, `gta1` included, then the full ctest, through the slot: `cmake --build build-macos -j 6 && ctest --test-dir build-macos --output-on-failure`. It runs before each commit that touches C, Objective-C or CMake.
- **The owner's installed files** in `build-macos/bin` (his ini and converted caches) are replaced only at the final install.
- **Addresses:** every GTA2 address used is cited where it is used, from `controls.md`, and checked in the lift.
- **Commits:**
  - in English, in the repo's style, starting "GTA3 controls for GTA2's 3D view: ...";
  - no Co-Authored-By and no tool attribution.

## Review Focus

1. **A key held across a state change.** Examples: walking with left held, then entering a car, F9 to 2D, opening F10, toggling the option, alt-tab, a pause.
   - Expected: no key the translator held stays down in the game. A hand key still physically down reaches the game again, as an ordinary key. No control changes twice in one call.
   - Pinned by Task 3 (`test_release_on_every_change`, `test_hand_keys_back`) and Task 7's toggle run.
2. **A player who rebound GTA2's controls.** Movement off the arrows, or C, Q, E, R, W, Home or Caps Lock bound to an action.
   - Expected: the translator stays off with one log line, and a bound key is never taken for the camera.
   - Pinned by Task 3 (`test_bindings`) and Task 5's start log.
3. **The intent straight at the camera** (a half turn), with the camera yaw jittering a unit either way each tick.
   - Expected: one turn key throughout, never left then right.
   - Pinned by Task 3 (`test_half_turn_one_side`).
4. **The near camera in an alley or under a low ceiling, at 60° pitch.**
   - Expected: the eye never under the pivot and never through a wall.
   - Pinned by Task 2 (`test_gta3_alley`, `test_gta3_low_ceiling`) and Task 7's alley capture.
5. **A death, a bust or a cut scene (control modes 2 and 3), or a respawn jump, while the player has turned the camera.**
   - Expected: today's camera on the aux target, the player's turn zeroed, the translator off, and after it a camera behind the ped.
   - Pinned by Task 2 (`test_gta3_snap_resets`, `test_gta3_switch_back`) and Task 7's death run.

---

### Task 1 (stage 0): GTA2's keys, mouse and turning, read and logged

**Files:**
- Modify `src/macos/gta2_main.c`:
  - `host_command` (around lines 512–528) gains the scripted hand, queued for `window_pump` like the other requests in a fixed 32-entry queue under a mutex. The items:
    - `mouse=DX,DY` → `hle_input_motion(dx, dy)`, the relative path;
    - `mouseabs=X,Y` → `hle_input_mouse(WM_MOUSEMOVE, x, y)`, the absolute path;
    - `click=l|m|r` → the button down, and up at the next pump, through `hle_input_mouse` at `hle_input_position`;
    - `wheel=N` → `hle_input_wheel(120 * N)`;
    - `keydown=NAME` and `keyup=NAME`: through `hle_screen_key_hook(SDL_GetScancodeFromName(NAME), down)` first, and only if it returns 0 through `hle_input_key` with `gta_keys_lookup`'s vk and scan. This is the path a physical key takes after SDL.
  - A malformed item logs `[window] no host command '...'`, as today.
- Modify `src/macos/gta2_replay.c`:
  - Move the body of `gta2_replay_tick` into `static void replay_tick(void)`. The new `gta2_replay_tick` is `if (g_on) replay_tick(); gta2_controls3d_tick(MEM16(TICK_VA));`, so the controls tick runs on every call, after the script's keys of the tick.
  - Export `int gta2_replay_read_at(uint32_t base, unsigned off, void *dst, size_t n)`, today's static `read_at` (the static name stays as a call to it).
- Create `src/macos/gta2_controls3d_host.{c,h}` with `void gta2_controls3d_tick(uint32_t tick)`. In this task it only logs, when `GTA2_3D_CTRL_LOG` is set, once per game (the first tick after the counter restarts):
  - `[3d] controls: GTA2's keys: i scan 0xNN ext E (default 0xNN)` for i 0..11;
  - the bytes are `[0x5E8F5C + 4i]`, `[0x5E8F1C + 4i]` and the default `[0x591E9C + 4i]` (`sub_0044BF30`), read with `gta2_replay_read_at`.
- Modify `CMakeLists.txt`: add `src/macos/gta2_controls3d_host.c` to `gta2`.
- Create `work/c0/stage0.sh` (git-ignored), the runs below, each through `tools/audit_gta2_macos.py --renderer metal --scenario replay-walk --tick-keys ... --output work/c0/NAME`, with `GTA2_3D_CTRL_LOG=1`.
- Create `.superpowers/sdd/controls-research/stage0.md` (git-ignored), the findings.
- Modify the spec's "O que se sabe" with what the runs showed (a dated paragraph), and `docs/gta2-remaster-audit.md` (a dated section in Portuguese).

**Interfaces:**
- Produces:
  - `int gta2_replay_read_at(uint32_t base, unsigned off, void *dst, size_t n)`, which returns 1 on success;
  - `void gta2_controls3d_tick(uint32_t tick)`;
  - the host items `mouse=`, `mouseabs=`, `click=`, `wheel=`, `keydown=` and `keyup=`, used again in Task 7.
- Produces, in `stage0.md`, for Tasks 3, 4 and 7:
  - **The bit order:** the mask bit each of the 12 keys lights in "actions" (up, down, left, right, lctrl, enter, space, z, x, tab, lalt, rshift).
  - **The stored form of an extended key:** whether `[0x5E8F5C + 4i]` holds 0x48 with ext 1, or 0xC8.
  - **The default bindings,** as logged.
  - **Whether the mouse reaches the game:** 0 ticks differ, or the first tick that differs.
  - **The walk-and-turn arc:** with up and left held from rest, the distance walked until the heading has turned 360 units. Also whether the ramp is 20/40/48 while walking.
  - **The walk threshold** `C3_WALK_MAX`: 240 unless the arc shows a different number is needed so the ped does not walk an arc into what it turns from. The reason is written.

- [ ] **Step 1: Write the code above.** Build gate through the slot. Expected: every target builds and ctest passes (no new test: this task's checks are the runs).
- [ ] **Step 2: Run the bit-order session.** On foot in wil, press each of the 12 keys alone for 3 ticks, 20 ticks apart from tick 40 (`40:up*3,60:down*3,80:left*3,...`). Read each key's bit off `ticks.log`.
- [ ] **Step 3: Run the mouse pair.**
  - `mouse-on`: the replay-walk tick keys plus, at ticks 50–400, `host-mouse=40,0`, `host-mouse=0,-30`, `host-mouseabs=100,100`, `host-click=l`, `host-click=m`, `host-click=r` and `host-wheel=2`, every 10 ticks.
  - `mouse-off`: the same without them.
  - `python3 -I tools/compare_gta2_replay.py work/c0/mouse-off work/c0/mouse-on`. Expected: 0 ticks differ. If any differ, the mouse does not drive the camera: write it in the findings and the spec, and stop for the owner's call before Task 5.
- [ ] **Step 4: Run the arc session:** `100:up*40,100:left*16` and `200:left*16` (turning in place, for the ramp). Read the positions and headings.
- [ ] **Step 5: Write the findings,** the spec's paragraph and the audit section.
- [ ] **Step 6: Commit:** "GTA3 controls for GTA2's 3D view: GTA2's keys, mouse and turning read and logged".

### Task 2: The GTA III camera, in pure C

**Files:**
- Modify `src/macos/gta2_view3d_cam.h` and `src/macos/gta2_view3d_cam.c`. `v3d_cam_update`, `v3d_cam_matrices` and `v3d_heading_of_ang16` keep their behaviour; `pivot_of` takes the pivot height as a parameter.
- Modify `tests/gta2_view3d_cam_test.c`. The existing tests stay unchanged and must pass.

**Interfaces:**
- Produces, in `gta2_view3d_cam.h`:
  ```c
  enum { V3D_LOOK_NONE, V3D_LOOK_LEFT, V3D_LOOK_RIGHT, V3D_LOOK_BEHIND };
  typedef struct {
      float d_yaw, d_pitch;  /* radians to add now (mouse, right stick): + turns the view right (clockwise from above), + looks further down */
      int   look;            /* V3D_LOOK_*, while held */
      int   centre;          /* 1: pressed since the last update */
      int   dist;            /* 0 near, 1 middle, 2 far */
      int   set_yaw;         /* 1: put the on-foot camera at `yaw` (host-camyaw) */
      float yaw;
  } v3d_cam_in_t;
  ```
- `v3d_cam_t` gains these trailing fields, zero-initialisable:
  - `float base`: the tether's or the chase's yaw, before the orbit and the look;
  - `float orbit, orbit0, idle`: the car's player turn, its value when the spring-back began, and the seconds since the last turn input;
  - `float pitch`;
  - `float tether[2]`: the on-foot rope's eye, x and y;
  - `int gta3`: 0 means the next GTA III update starts from the camera as it is.
- `int v3d_cam_update_gta3(v3d_cam_t *c, const v3d_target_t *t, const v3d_cam_in_t *in, double dt_s, v3d_solid_fn solid, void *ctx)` returns 1 on a snap, as `v3d_cam_update` does. After it, `c->yaw` is the heading of the shown look − eye, horizontally: the yaw the translator uses.
- `uint16_t v3d_ang16_of_heading(float h)`: `(720 − round(h · 1440 / 2π)) mod 1440`, for any real h.
- Named constants in `gta2_view3d_cam.c`: `CAM3_PIVOT_FOOT` 0.4, `CAM3_PIVOT_CAR` = `PIVOT_UP` (1), `CAM3_PITCH0` 15°, `CAM3_PITCH_MAX` 60°, `CAM3_FOOT[3]` {1.2, 2, 4}, `CAM3_CAR[3]` {3, −1 (today's 5..7 by speed), 9}, `CAM3_HOLD` 1.5 s, `CAM3_BACK` 0.5 s.

**Behaviour** (what the tests pin):
- **The switch.** When `!c->gta3`: `base = c->yaw`, `tether` = the eye's x and y, `pitch = CAM3_PITCH0`, `orbit = 0`, `gta3 = 1`. The caller sets `gta3 = 0` whenever it uses today's update, so a return to mode C restarts from today's eye with the turn zeroed.
- **A snap** (the first update, or a jump of 3 blocks or more): `orbit = 0`, `base = t->heading`, the tether behind the heading at the distance, and the eye placed at once.
- **dt ≤ 0 with no snap:** everything holds. `d_yaw`, `d_pitch`, `centre` and `set_yaw` are ignored, and only the collision runs, as today.
- **Pitch:** `pitch += d_pitch`, clamped to [0, 60°].
- **On foot** (`!t->in_car`), with D = `CAM3_FOOT[dist]`:
  - `set_yaw` puts the tether at `yaw`; `centre` puts it behind `t->heading`;
  - `d_yaw` turns the tether about the target;
  - then the rope: the direction from the tether to the target, normalised (`base` if shorter than 1e-4), puts the tether at distance D on that line, and `base` is that direction's heading. Nothing chases `t->heading`.
  - The pivot is the target + 0.4 up. The settled eye is the tether's x and y at height pivot + D·tan(pitch), looking at the pivot. `LEFT` and `RIGHT` are ignored; `BEHIND` puts the eye on the other side of the target at the same distance and height.
- **In a car,** with D = `CAM3_CAR[dist]` (the middle is today's speed formula):
  - `base` eases toward `t->heading` with τ 0.2 s (`TAU_YAW`), as today;
  - `d_yaw` ≠ 0 adds to `orbit` and sets `idle = 0`; otherwise `idle += dt`;
  - when `idle` passes `CAM3_HOLD`, `orbit0 = orbit`, and from then on `orbit` falls linearly to 0 over `CAM3_BACK`;
  - `centre` sets `orbit = 0`;
  - the view yaw is `base + orbit + {0, −π/2, +π/2, π}[look]`;
  - the pivot is 1 up. The eye is at distance D behind the view yaw, at pivot + D·tan(pitch). The look point is 1 block ahead along the view yaw, at the target's height, as today.
- **Collision:** today's march from the pivot; the eye is never under the pivot.
- **The shown eye and look** ease toward the settled ones with τ 0.15 s (`TAU_POS`), except that a snap, a `centre`, a `set_yaw` or a change of `look` places them at once.

- [ ] **Step 1: Write the failing tests** in `tests/gta2_view3d_cam_test.c`, reusing its `settle`, `game_way` and `project`:
  - `test_ang16_inverse`: for every a in 0..1439, `v3d_ang16_of_heading(v3d_heading_of_ang16(a)) == a`. A heading halfway between two units rounds to the nearer; h and h + 2π give the same result.
  - `test_gta3_tether_distance`: the target moves 3 blocks away and the settled eye is pulled along the line to D (±1e-3); it moves 1 block toward the eye and the eye backs off to D. For each `dist`: 1.2, 2, 4.
  - `test_gta3_tether_no_chase`: the target's heading turns 180° in place, and after 2 s `c->yaw` has not moved (within 1e-4).
  - `test_gta3_orbit_and_pitch`:
    - `d_yaw` = π/2 turns `c->yaw` by π/2 (clockwise from above, so east of north);
    - pitch accumulates and clamps at 0 and 60°;
    - at pitch 0 the eye is at the pivot's height, never under it.
  - `test_gta3_car_spring_back`, with `d_yaw` 0.5 once, then none:
    - `orbit` is 0.5 at idle 1.5 s, 0.25 at 1.75 s and 0 at 2.0 s (dt 1/120);
    - with `d_yaw` again at 1.6 s, it is back to holding.
  - `test_gta3_car_look`: with the car heading north, `LEFT` gives a forward of west (−x), `RIGHT` east and `BEHIND` south, at once (the same update). Releasing returns to north in the same update.
  - `test_gta3_distance_steps`: the car at speed 0 and 10 gives 3, 5 or 7, and 9.
  - `test_gta3_centre_and_set_yaw`: `centre` on foot puts the eye behind the heading at once; `set_yaw` = 1.0 puts `c->yaw` at 1.0 (±1e-4) at once.
  - `test_gta3_snap_resets`: an orbit of 1.0 in a car, then a 5-block jump: a snap, `orbit` 0, the eye behind the heading.
  - `test_gta3_dt0_holds`: dt 0 with `d_yaw`, `centre` and `set_yaw` set changes nothing.
  - `test_gta3_switch_back`: from a turned mode C camera to today's update and back (`gta3 = 0`): no snap, the turn is zero, and `base` is today's yaw.
  - `test_gta3_alley`: walls at x 9.5 and 10.5 and behind at y 11.2, with the target at (10, 10). At every `dist` and pitch 0, 15° and 60°, the eye stays inside 9.5..10.5 and before 11.2, and at or above the pivot.
  - `test_gta3_low_ceiling`: solid above z + 0.3. The pivot drops to the target, as `pivot_of` does today, and the eye is not inside the ceiling.
  - `test_gta3_no_mirror_orbit`: for orbits of k·45° (k 0..7), on foot and in a car, after settling: a point to the view's right projects to x > 0, a point ahead to y > 0, and the car's eye after the spring-back is behind the heading (along < −2.9).
  - `test_gta3_framerate_independent`: two updates at 1/60 equal one at 1/30, within 1e-4, for the eye and `c->yaw`, on foot and in a car.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_view3d_cam --output-on-failure` through the slot. Expected: FAIL to build (the new names do not exist yet).
- [ ] **Step 3: Implement** the interfaces above in `gta2_view3d_cam.c`. No allocation.
- [ ] **Step 4: Run the camera test,** then the build gate. Expected: all pass, the old tests unchanged.
- [ ] **Step 5: Commit:** "GTA3 controls for GTA2's 3D view: GTA III's tether and chase camera, in pure C".

### Task 3: The translator, in pure C

**Files:**
- Create `src/macos/gta2_controls3d.h` and `src/macos/gta2_controls3d.c`: pure C and libm, with no SDL, no win32hle and no guest memory.
- Create `tests/gta2_controls3d_test.c`. It is linked with `gta2_view3d_cam.c`, under ASan and UBSan like `gta2_cars3d_test`.
- Modify `CMakeLists.txt`: the test target `gta2_controls3d_test`, the test `gta2_controls3d`, and the source in `gta2`.

**Interfaces:**
- Consumes:
  - Task 1's findings (the bit order, the stored scan form, `C3_WALK_MAX`);
  - Task 2's `v3d_ang16_of_heading`, `v3d_heading_of_ang16` and `v3d_cam_update_gta3` (the last only in the test).
- Produces, in `gta2_controls3d.h`:
  ```c
  #define C3_STEP1 20                 /* the turn's ramp, Ang16 units a tick (work/fire/p4) */
  #define C3_STEP2 40
  #define C3_STEP3 48
  #define C3_SETTLE 24                /* half a full step: release within this */
  #define C3_WALK_MAX 240             /* up only below this |error| (Task 1) */
  #define C3_STICK_ON 12000
  #define C3_STICK_OFF 8000
  enum { C3_UP = 1, C3_DOWN = 2, C3_LEFT = 4, C3_RIGHT = 8 };   /* GTA2's movement controls (mask bits 0-3), and screen directions */
  typedef struct { uint8_t ctrl, down; } c3_key_t;              /* a change to make in the game: one C3_* control */
  typedef struct { uint8_t scan, ext; } c3_bind_t;              /* GTA2's binding: [0x5E8F5C + 4i], [0x5E8F1C + 4i] */
  enum { C3K_W, C3K_A, C3K_S, C3K_D, C3K_Q, C3K_E, C3K_R, C3K_C, C3K_HOME, C3K_CAPS, C3K_COUNT };
  extern const c3_bind_t c3_key_scan[C3K_COUNT];   /* W 0x11, A 0x1E, S 0x1F, D 0x20, Q 0x10, E 0x12, R 0x13, C 0x2E, Home 0x47 ext, Caps 0x3A */
  typedef struct {
      unsigned keys, dpad, script;   /* screen directions held: keyboard, the pad's dpad, the tick script */
      int stick_on; float stick_angle;
      unsigned pad_keys;             /* the arrows today's pad rule gives (two keys per axis, the dpad) */
      unsigned phys;                 /* GTA2's arrows held on the keyboard */
      unsigned passed;               /* the hand's movement keys the game has down */
      unsigned held;                 /* the translator's keys the game has down */
      int active, turn_run;
  } c3_t;
  int      c3_intent(const c3_t *c, float *angle);   /* 1 and the screen angle (radians: 0 away from the camera, +pi/2 screen right), or 0 */
  int      c3_key(c3_t *c, unsigned dir, unsigned ctrl, int down);   /* a physical key: 1 the host takes it, 0 it passes */
  int      c3_pad(c3_t *c, int16_t lx, int16_t ly, unsigned dpad, c3_key_t out[8]);   /* the pad's movement this pump: changes to send */
  int      c3_tick(c3_t *c, int may_act, uint16_t a, float cam_yaw, c3_key_t out[8]);  /* the tick's changes to send */
  int      c3_same_key(c3_bind_t a, c3_bind_t b);    /* equal as scan & 0x7F with extended = ext || scan & 0x80 */
  int      c3_moves_default(const c3_bind_t b[12]);  /* 1: bindings 0-3 are the arrows up, down, left, right (0x48, 0x50, 0x4B, 0x4D, extended) */
  unsigned c3_free_keys(const c3_bind_t b[12]);      /* bit k: c3_key_scan[k] is bound to none of the 12 */
  int      c3_step(int run);                         /* the turn step after `run` ticks held: 20, 40, then 48; 0 for run 0 */
  ```
- **The rules** (the binding index i is mask bit i, unless Task 1 found otherwise):
  - **`c3_intent`:**
    - `stick_on` wins, with `stick_angle`.
    - Otherwise the OR of `keys | dpad | script`, opposite bits cancelling, gives 8 directions (up 0, up-right π/4, right π/2, ... up-left −π/4).
    - No bit left: 0.
  - **`c3_key`:**
    - `keys` and `phys` always follow the key (`dir` and `ctrl` may be 0).
    - When `active` and `dir` ≠ 0, it returns 1 and the game never sees the key.
    - Otherwise it returns 0, and `passed` follows `ctrl`.
  - **`c3_pad`:**
    - The stick: on at a length ≥ 12000, off below 8000, `stick_angle = atan2f(x, −y)`.
    - The dpad goes into `dpad`.
    - `pad_keys` is today's `gta_pad.c` rule: per axis, on at ±12000 and off inside ±8000, OR the dpad.
    - When `!active` it returns the changes that bring `passed` to `phys | pad_keys`, and applies them. When active it returns 0.
  - **`c3_tick`, `!may_act`:**
    - desired = `phys | pad_keys`; current = `held | passed`; it returns the differences, ups first;
    - then `held = 0`, `passed` = desired, `active = 0` and `turn_run = 0`.
  - **`c3_tick`, `may_act`, with an intent:**
    - `req = v3d_ang16_of_heading(cam_yaw + angle)`.
    - The pending step: `s = c3_step(turn_run)`, signed by the turn key in `held` (RIGHT lowers a, LEFT raises it). Then `e = wrap(req − (a ± s))` into (−720, 720].
    - **Stickiness:** while LEFT is held and `e < −C3_SETTLE`, add 1440. While RIGHT is held and `e > C3_SETTLE`, subtract 1440.
    - The turn key is none if `|e| ≤ C3_SETTLE`, else RIGHT if `e < 0` and LEFT if `e > 0`.
    - UP is held if `|e| < C3_WALK_MAX`. DOWN is never held.
  - **`c3_tick`, `may_act` with no intent:** desired 0.
  - **`c3_tick`, `may_act`, in both cases:** current = `held | passed`; it returns the differences, ups first. Then `held` = desired, `passed = 0`, `active = 1`, and `turn_run` = the same turn key as before ? `turn_run + 1` : (a turn key ? 1 : 0).
  - **Every return:** at most one change per control, and the game's state after it (`held | passed`) never has LEFT with RIGHT or UP with DOWN.

- [ ] **Step 1: Write the failing tests.** The test keeps a model of the game: its key state, from `out[]` and from the keys `c3_key` passed, and GTA2's turn. In tick t: the decision K(t) is made, then the heading moves by the step of K(t−1) (`c3_step` of its run), and UP walks 1/16 block along the heading.
  - `test_intent`: the 8 directions from `keys`, from `dpad` and from `script`; up with down gives none; the stick wins; the stick switches on at 12000 and off below 8000 along a diagonal.
  - `test_reach_every_heading`: for a0 and req in 0..1435, both in steps of 5:
    - |e| settles within 24 by the tick k + 2, where k is the least number of ramp steps whose sum reaches |e0| − 24 (0 if |e0| ≤ 24), and stays settled 10 ticks;
    - no turn key flips side after the first release;
    - never LEFT with RIGHT; never DOWN.
  - `test_half_turn_one_side`: req = a + 720, with `cam_yaw` jittering ±1 Ang16 unit (as radians) each tick: one turn key until settled.
  - `test_walk_rule`: UP is held exactly in the ticks where the predicted |e| < `C3_WALK_MAX`.
  - `test_intent_zero_releases`: the intent goes away mid-turn. All keys are up in that call, and the model's heading stops changing within 2 ticks.
  - `test_release_on_every_change`: active, with UP and LEFT held, then `may_act` 0. Both go up in one call; nothing goes down that is not in `phys | pad_keys`.
  - `test_hand_keys_back`:
    - the up arrow is held by hand (`c3_key` passes it) and the translator takes over: it is released in the game, or kept with no change if the translator also wants UP;
    - on release of control, it is down again in the game;
    - each control changes at most once per call.
  - `test_no_double_key`: sequences mixing `c3_key`, `c3_pad` and `c3_tick` (hand up, then pad up, then the translator, then off), with the model's state checked after every call:
    - c3 never sends a down for a control the game has down, nor an up for one another source still holds;
    - never LEFT with RIGHT, never UP with DOWN.
  - `test_pad_today_rule`: inactive, `c3_pad` gives the same arrows as `gta_pad.c`'s `pad_axis` (a table of stick values across ±8000 and ±12000, both axes, with the dpad).
  - `test_bindings`:
    - `c3_moves_default` is 1 for the defaults Task 1 logged, in both stored forms (0x48 with ext 1, and 0xC8);
    - it is 0 with up bound to W;
    - `c3_free_keys` lacks Q when a binding is Q (0x10), and has all ten on the defaults.
  - `test_tether_circle`: 600 ticks of the "left" intent, with `v3d_cam_update_gta3` on foot (dt 1/30, `dist` 1) following the model's ped:
    - UP is held in at least 80% of the ticks;
    - the ped's path stays at least 2 blocks from its centroid at every tick after 100 (a wide circle, not a spin in place);
    - the camera's distance to the ped stays within D ± 0.15 after tick 30.
- [ ] **Step 2: Run** `ctest --test-dir build-macos -R gta2_controls3d --output-on-failure` through the slot. Expected: FAIL (no source yet).
- [ ] **Step 3: Implement** `gta2_controls3d.c`. No allocation.
- [ ] **Step 4: Run the test,** then the build gate. Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 controls for GTA2's 3D view: the screen direction into GTA2's own keys, in pure C".

### Task 4: The actions-to-keys converter

**Files:**
- Create `tools/gta2_actions_to_keys.py` (standard library).
- Create `tests/gta2_actions_to_keys_test.py`.
- Modify `CMakeLists.txt`: `add_test(NAME gta2_actions_to_keys COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_SOURCE_DIR}/tests/gta2_actions_to_keys_test.py")` beside `gta2_replay_compare`.

**Interfaces:**
- Consumes: the `ticks.log` format of `gta2_replay.c` (`T ped ... actions M rand R`), and Task 1's bit order.
- Produces: `python3 -I tools/gta2_actions_to_keys.py TICKS_LOG [--shift 1]`, which prints one `GTA2_TICK_KEYS` script on stdout.
  - The key names by bit: up, down, left, right, lctrl, enter, space, z, x, tab, lalt, rshift (`gta_keys_lookup`'s names), reordered if Task 1 found another order.
  - A run of bit b set on lines t0..t1 becomes `(t0 − shift):NAME*(t1 − t0 + 1)`. Line t is the state the tick before t left, so the key went in at the top of tick t − 1: shift 1.
  - Items are sorted by tick, then by name.
  - A missing tick inside the log is an error: exit 2 with `gap at tick T`.
  - A run still on at the last line ends there.

- [ ] **Step 1: Write the failing tests:**
  - `test_single_runs`: synthetic lines with up on 41..48 give `40:up*8`.
  - `test_overlap`: up on 56..119 and left on 131..138 give both items.
  - `test_all_bits`: each bit alone maps to its name.
  - `test_round_trip`: a script → a simulated log (line t has bit b iff the key was held at the top of t − 1) → the converter → the same script.
  - `test_gap`: a missing line exits 2 naming the tick.
  - `test_cut_last_line`: a last line cut by the watchdog is ignored, as `compare_gta2_replay.read_ticks` does.
- [ ] **Step 2: Run** `python3 -I tests/gta2_actions_to_keys_test.py`. Expected: FAIL.
- [ ] **Step 3: Implement.**
- [ ] **Step 4: Run** the test and `ctest -R gta2_actions_to_keys` through the slot. Expected: PASS.
- [ ] **Step 5: Commit:** "GTA3 controls for GTA2's 3D view: the logged actions back into a plain key script".

### Task 5: The option and the GTA III camera in the game

**Files:**
- Modify `src/macos/gta_menu.c` (the `props3d` lines are the model):
  - `static int g_controls3d` (0 GTA 2) and `ID_CONTROLS3D 935` (935 and 936 are free);
  - the F10 item "3D controls", after "3D objects", with "GTA III" and "GTA 2" and the hint "with the 3D view". GTA2's menu then has 16 items, within `g_main[18]`; raise the array to 20 if another item has landed;
  - `save_all` writes `controls3d`, `cam3d_mouse`, `cam3d_stick` and `cam3d_invert_y`. The start reads them, with the warning line for a bad `controls3d` and the ranges 0.01..2 degrees and 30..720 degrees a second (out of range: the default, and a line).
- Modify `tests/gta_menu_test.c`:
  - GTA1's menu has no "3D controls";
  - GTA2's has it with 2 choices, "GTA 2" ticked by default;
  - choosing "GTA III" saves `controls3d=gta3`, read back; `controls3d=x` reads as gta2.
- Modify `src/macos/gta_pad.c`:
  - Add `int (*gta_pad_move_hook)(int16_t lx, int16_t ly, unsigned dpad)` and `void (*gta_pad_cam_hook)(int16_t rx, int16_t ry, unsigned buttons)` (buttons: 1 R3, 2 L3, 4 Back). Both are NULL by default, so GTA1 never sets them.
  - In `gta_pad_pump`: when the move hook is set and returns nonzero, the stick and dpad send no keys. On the first such pump, it sends the ups for the stick and dpad keys it holds (`pad_button(idx, 0)`). When it returns 0 again, today's code runs from `g_held` 0 for them.
  - The right stick, R3, L3 and Back are read only when the camera hook is set.
- Modify `src/macos/gta2_main.c`:
  - `--controls3d gta3|gta2` and `GTA2_CONTROLS3D`, applied after `gta_menu_start_gta2` with `gta_menu_gta2_set_controls3d`, and added to the usage line;
  - `host-controls3d` (atomic, toggled in `window_pump` as `host-props3d` is);
  - `host-camyaw=DEG` → `gta2_controls3d_host("camyaw=DEG")`;
  - `gta2_controls3d_start()` after `gta_pad_start`;
  - `gta2_controls3d_frame()` in `frame_pump` after `gta_pad_pump`.
- Modify `src/macos/gta2_controls3d_host.{c,h}`: the camera's half, below.
- Modify `src/macos/gta2_view3d.m`:
  - In `live_camera` (around lines 2174–2226): when `gta2_controls3d_wanted()`, `in.mode == 0` and the source is `V3D_SRC_PED` or `V3D_SRC_CAR`, call `v3d_cam_update_gta3(&g_cam, &t, &ci, dt, ...)` with `ci` from `gta2_controls3d_cam_input(src == V3D_SRC_CAR, &ci)`. Otherwise set `g_cam.gta3 = 0` and call today's `v3d_cam_update`.
  - Keep `g_cam3_ok = (GTA III camera used && src == V3D_SRC_PED)` and `g_cam3_yaw = g_cam.yaw`.
  - Add `int gta2_view3d_cam_yaw(float *yaw)` (declared in `gta2_view3d.h`): 1 and the yaw when the last drawn frame had `g_cam3_ok` and `gta2_view3d_drawn()`.
  - `GTA2_3D_CAM_LOG`'s line gains ` c3 %d orbit %.4f pitch %.4f dist %d`.
- Modify `tools/audit_gta2_macos.py`: `--controls3d gta3|gta2`, added to the binary's command line, and recorded in the session's JSON.

**Interfaces:**
- Consumes: Task 2's camera; Task 3's `c3_free_keys`, `c3_moves_default`, `c3_key_scan` and `c3_same_key`; Task 1's `gta2_replay_read_at`.
- Produces, in `gta_menu.c` (declared where used, as the other `gta_menu_gta2_*` are):
  - `int gta_menu_gta2_controls3d(void)`;
  - `void gta_menu_gta2_set_controls3d(int on)`;
  - `void gta_menu_gta2_toggle_controls3d(void)`;
  - `void gta_menu_gta2_cam3d(float *mouse_deg, float *stick_deg_s, int *invert_y)`.
- Produces, in `gta2_controls3d_host.h`:
  ```c
  void gta2_controls3d_start(void);   /* the key hook chained after F10's, the pad hooks set */
  void gta2_controls3d_frame(void);   /* each pump: the relative mouse, the mouse's turn, the middle button, pause and focus */
  void gta2_controls3d_tick(uint32_t tick);   /* Task 1's; Task 6 adds the translator */
  void gta2_controls3d_cam_input(int in_car, v3d_cam_in_t *out);   /* the turn and presses since the last call, drained */
  void gta2_controls3d_host(const char *cmd); /* "camyaw=DEG" (degrees: 0 north, clockwise) */
  int  gta2_controls3d_wanted(void);  /* the option is GTA III */
  ```
- **The camera half of the glue** (mode C active = `gta2_controls3d_wanted() && gta2_view3d_drawn()`):
  - **The key hook:** it calls the previous hook first. If that took the key, it returns 1. Otherwise, while mode C is active, it takes Q, E, R, C, Home and Caps Lock if `c3_free_keys` says the game does not bind them:
    - Q and E: look left or right, held;
    - Caps Lock: look behind;
    - R: centre;
    - C and Home: the next distance, `(dist + 1) % 3`, starting at 1 (middle), kept for the session.

    On macOS, SDL reports Caps Lock's lock state (down when it locks, up when it unlocks), so it looks behind while locked. This is written in the docs. Every other key passes.
  - **The bindings** are read at the first tick of each game. The tick then logs `[3d] controls: GTA III: camera keys taken: ...; left to the game (bound in its controls): ...`, and, if `!c3_moves_default`, `[3d] controls: GTA2's movement keys are not the arrows; the translator stays off`.
  - **The mouse:**
    - `frame` asks `hle_input_relative_hook(1)` (if set) while mode C is active, the menu is closed (`!hle_screen_menu_open()`) and the game is not paused (`[[0x5EB4FC]+0] != 2`, as `gta2_diagnostics.c` reads it). Otherwise it asks 0. It asks only on a change.
    - The `hle_input_raw` delta since the last pump, while active, adds `cam3d_mouse`° per game pixel to the turn (y to the pitch, negated with `cam3d_invert_y`). When inactive, the delta is dropped.
    - The middle button (`hle_input_vk(0x04) & 0x80`) is look behind.
  - **The pad's camera hook:**
    - the right stick past the 8000 dead zone, rescaled to 0..1, times `cam3d_stick`°/s and the pump's dt, goes to the turn and the pitch;
    - R3 is look behind, L3 a centre press, Back a distance press.
  - **`host-camyaw`** sets `set_yaw` for the next `cam_input`.
  - **The log:** `[3d] controls: GTA III` or `[3d] controls: GTA 2` at start and on every change.

- [ ] **Step 1: Write the failing menu test lines** above. Run `ctest -R gta_menu_picture_items` through the slot. Expected: FAIL.
- [ ] **Step 2: Implement** the menu, the pad hooks, the glue's camera half, the view's switch and the flags.
- [ ] **Step 3: Build gate.** Expected: all pass. GTA1 builds, and `gta_menu_test` shows GTA1 without the item.
- [ ] **Step 4: Commit:** "GTA3 controls for GTA2's 3D view: the option, the mouse, the right stick and GTA III's camera in the game".

### Task 6: The translator in the game

**Files:**
- Modify `src/macos/gta2_controls3d_host.c`: the translator's half.
- Modify `src/macos/gta2_replay.c`:
  - in `gta2_replay_start`, the names `mc-up`, `mc-down`, `mc-left`, `mc-right`, `mc-upleft`, `mc-upright`, `mc-downleft` and `mc-downright` become events with `vk = -2` and `scan` = their `C3_*` bits, held like keys;
  - in `replay_tick`, such an event calls `gta2_controls3d_script(bits, down)` and logs `[replay] tick T: mc-... down|up`.

**Interfaces:**
- Consumes: Task 3's `c3_*`; Task 5's `gta2_view3d_cam_yaw`, the hooks and the bindings.
- Produces: `void gta2_controls3d_script(unsigned dirs, int down)`, which ORs or clears `dirs` in `c3_t.script`.
- **The translator's half of the glue:**
  - **The key hook:** while the option is on, the arrows (dir and ctrl), and W, A, S and D if free (dir only), go through `c3_key`. A return of 1 takes the key. In audit mode no physical key arrives.
  - **The pad's move hook:** it returns `gta2_controls3d_wanted()`. When on, it calls `c3_pad` and sends the changes with `hle_input_key`, using `gta_keys_lookup`'s "up", "down", "left" and "right".
  - **The tick** (`gta2_controls3d_tick`, the game's thread):
    - On a tick value not seen before, `may_act` is:
      - the option is on;
      - `gta2_view3d_cam_yaw(&yaw)` returns 1;
      - the player's control mode `[player+0x68] == 0`;
      - the ped `[player+0x2C4]` ≠ 0, and it is not in a car (`[ped+0x16C] == 0`);
      - its heading `[[ped+0x168]+0x40]` is read;
      - `!hle_screen_menu_open()`;
      - the bindings pass `c3_moves_default`;
      - outside audit mode, the window has input focus.

      The player is `[[0x5EB4FC]+0x38]`, and every read goes through `gta2_replay_read_at`.
    - Then `c3_tick(..., may_act, a, yaw, out)`, and every change goes through `hle_input_key` with the "up", "left" or "right" key. The same tick value again does nothing.
  - **The pause guard:** `frame` calls `c3_tick(..., 0, ...)` and sends its changes when the world tick has not moved for 250 ms while active, or the menu opened, or focus was lost.
  - **The logs:**
    - `[3d] controls: translator on (tick T)` and `[3d] controls: translator off (tick T): <the first failing condition>`, on each change, at most 200 lines a run;
    - with `GTA2_3D_CTRL_LOG=1`, a line per tick: `[ctrl3d] tick T act A intent ANG yaw Y a A16 req R e E held H passed P`.

- [ ] **Step 1: Implement.**
- [ ] **Step 2: Build gate.** Expected: all pass (`gta2_controls3d` covers the decisions; this task adds only plumbing).
- [ ] **Step 3: Commit:** "GTA3 controls for GTA2's 3D view: on foot, the screen's direction walked with GTA2's own keys".

### Task 7: Played, proved, measured and written up

All of the plan's game runs happen here (the owner's rule). Each run goes through the slot with `GTA_AUDIO_MUTE=1`, a session under `work/c7/` and `GTA2_3D=1` unless the step says 3D off.

**Files:**
- Modify (tuning only, if the images ask): `CAM3_*` in `src/macos/gta2_view3d_cam.c`, `C3_WALK_MAX` in `src/macos/gta2_controls3d.h`, and the ini defaults in `gta_menu.c`. Each change re-runs the unit tests and the build gate, and is written into the spec's numbers.
- Modify `docs/macos.md`: a "GTA III controls in 3D" part under "GTA2 in 3D" covering the option, the keys and pad, the ini settings, Caps Lock on a Mac, the translator in plain words, the proof, the limits (GTA2's turn rate, no strafe, a half turn instead of walking backward) and the levers (`GTA2_3D_CTRL_LOG`, `mc-*`, `host-camyaw`).
- Modify `docs/gta2-remaster-audit.md`: a dated section in Portuguese with every number below.
- Modify `docs/PROGRESS.md` (the "GTA3 controls (C)" line ticked with its numbers) and `README.md` (the "In progress / next" list).

- [ ] **Step 1: The proof where the translator does not act.**
  - Run `replay-walk` and `classic-driving` with `--controls3d gta3` and with `--controls3d gta2`, each with `host-3d` six times in the tick keys.
  - Compare with `tools/compare_gta2_replay.py`. Expected: 0 ticks differ in both.
- [ ] **Step 2: The mouse.** Run Task 1's `mouse-on` and `mouse-off` again, now with `--controls3d gta3`. Expected: 0 ticks differ.
- [ ] **Step 3: The equivalence where the translator acts.**
  - **The control proof:** the `replay-walk` session's `ticks.log` → `gta2_actions_to_keys.py` → that script run again → compare. Expected: 0 ticks differ.
  - **Mode C:**
    - Session M, in wil, `--controls3d gta3`, with the tick keys `40:host-camyaw=0,45:mc-up*60,110:mc-right*40,160:host-camyaw=90,165:mc-upleft*60,240:mc-down*30,280:host-camyaw=200,285:mc-left*90,400:mc-downright*45`.
    - Its log → the converter → session P with `--controls3d gta2`.
    - Compare M and P. Expected: 0 ticks differ (positions, heading, cash, actions, rand).
    - Also check M's `[ctrl3d]` lines: never LEFT with RIGHT, never DOWN from the translator.
- [ ] **Step 4: Real input through the hook** (`host-keydown`/`host-keyup` and `host-mouse`, the path physical input takes):
  - on foot with the camera at 0, 90, 180 and 270 (`host-camyaw`), each of up, right, down and left for 40 ticks: the ped's final heading (from `ticks.log`) is within 6° of the camera yaw plus the direction;
  - W, A, S and D the same, at one camera yaw;
  - `host-mouse=200,0` turns the logged camera yaw by 200 × `cam3d_mouse`°;
  - C cycles the logged distance 1 → 2 → 0;
  - in a car, Q, E and Caps Lock look while held, and the arrows pass (the car accelerates and steers as with mode C off).
- [ ] **Step 5: No stuck key.** In one session, walking with `mc-upleft` held:
  - enter a car (`enter`);
  - leave it;
  - `host-3d` twice;
  - `host-controls3d` twice;
  - a pause (`esc`, then `esc`);
  - and, with `--live-input`, F10 opened and closed.

  After each, `ticks.log`'s actions show no translator bit in the first tick the translator is off. The log shows each `translator off` reason.
- [ ] **Step 6: Death and bust.** Run a scenario that reaches a death or a bust (the fire route's player standing in the street, `work/fire/README.txt`, b8) with the camera turned:
  - `[3d] camera: following` the aux target;
  - the translator off;
  - back on foot, the camera behind the ped.
- [ ] **Step 7: Captures** in `work/c7/shots/`, looked at by whoever ran them:
  - on foot, pushing to the four sides of the screen with the camera turned;
  - in a car, looking behind and to the sides;
  - the near camera in a wil alley, at pitch 15° and 60°;
  - each distance, on foot and in a car;
  - a 10 s video (`screencapture -v`) of a walk with the camera turning.

  Tune the starting numbers if the images ask, and say which.
- [ ] **Step 8: The turn in the real city.** From the M session's `[ctrl3d]` lines, the ticks each turn took against the unit test's model. Report every turn that took longer than the model, with the reason (a wall, a collision).
- [ ] **Step 9: Fps.** wil at 1080p and 4K, `--fps 120`, "GTA III" against "GTA 2": 3 alternating rounds, the first window dropped, on the model of `work/s1/fps.sh`. Expected: at 1080p, the average no more than 2% under.
- [ ] **Step 10: Memory.**
  - `leaks` on the M and P sessions: the same count.
  - A 30-minute soak in wil with `mc-*` walks and `host-controls3d` every 2 minutes (a generated tick script), with `leaks` every 5 minutes, on the model of `work/scripts/soak.sh`. Expected: flat, no crash.
- [ ] **Step 11: GTA1.** Start it with `work/scripts/gta1run.sh c7 60` and a pad map check from the log (`[pad]` line unchanged), and the F10 menu test. Expected: as before.
- [ ] **Step 12: The owner's session.**
  - Hand him the exact command for keyboard and mouse, and for the pad: `build-macos/bin/gta2 --run --3d --controls3d gta3 --fps 120 --game <his folder>` (his own session, so with sound if he wants it).
  - Write in the audit section that the "looks like GTA III" verdict is his, and record it when he gives it.
- [ ] **Step 13: Docs.** Write them as listed above.
- [ ] **Step 14: Build gate.** Commit: "GTA3 controls for GTA2's 3D view: played, proved, measured and written up".
