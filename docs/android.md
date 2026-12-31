# GTA2 on Android (stage 0)

GTA2's 2D game, running natively on the owner's Android tablet. The same lifted C
as the Mac build, on pcrecomp's `win32hle`, with its **software Direct3D**
(`d3d_raster.c`) drawing through SDL2. No emulator, no Wine, no Vulkan yet.

## What stage 0 is

- `libmain.so` from the NDK: the lift (`src/recomp`), win32hle's C (with two
  Android-only staged patches), and the 46 portable `src/macos/*.c` files of the
  Mac `gta2` target. `src/android/` supplies the rest: the 51 GPU-side symbols
  (with the Mac's own "no GPU" behaviour), checked reads and SHA-256, the SDL
  entry with a log file and a big-stack game thread, and a file-driven virtual
  gamepad for tests.
- A Gradle-free APK (`io.github.gta2recomp`, activity `GTA2Activity`) around
  SDL2's `SDLActivity`.
- The owner's own game files are pushed by script into the app's internal
  storage. They are never in the APK and never in git.
- The result: the frontend, a game with sound, a walk with a gamepad, and Esc
  from a keyboard, proven by `tools/android/smoke.sh` over adb.

The picture effects, the HD packs and the Bink movies are **not** in stage 0
(see "What is off"). The 3D view came in stage 3, on Vulkan (see "The 3D view").

## The device

Lenovo TB390FU, adb serial `HND2UPL6`, Snapdragon 8s Gen 4 (SM8735P), Adreno 825,
11.8 GB RAM, Android 16, 4 KB pages, 39-bit address space, 3504x2190 in
landscape. Guest memory is therefore at `0x2000000000` (`RECOMP_MEM_BASE`), not
the Mac's 16 TiB base.

## One-time setup

```
zsh tools/android/fetch_deps.sh                      # SDL2_ttf 2.24.0, SHA-256 checked (SDL2 2.32.10 is in ~/Android)
rsync -a /Users/erik-martins/Desktop/recomp-new-worl/src/recomp/ src/recomp/   # the git-ignored lift
```

NDK r30, JDK 17 and build-tools 35.0.1 are expected where `tools/android/env.sh`
names them. Every script targets the serial in `env.sh` only (`$ADB` is an array,
`adb -s HND2UPL6`), so a second attached device is never touched.

## Build, package, push, smoke

Builds and device runs go through the machine slot
(`work/scripts/slot.sh "<what>: ~N min" <cmd>`).

```
zsh tools/android/build.sh                    # libmain.so + libSDL2.so into build-android/
zsh tools/android/package_apk.sh --install    # build-android/gta2-recomp.apk, installed with -r -g
zsh tools/android/push_data.sh [--reset-ini] [--res WxH] [--fps 30|60]
zsh tools/android/smoke.sh                    # SMOKE PASS / SMOKE FAIL, evidence in work/android/smoke-<time>/
zsh tools/android/host_tests.sh               # the Mac-side tests of all of the above (~1 min)
```

Helpers: `launch.sh [ENVFILE]`, `stop.sh`, `log.sh [-f]`, `pad.sh`, `key.sh`,
`shot.sh OUT.png`. `launch.sh`, `pad.sh`, `key.sh` and `shot.sh` run only inside
a device sequence that holds the device lock and has passed the smoke's "who is
in front" preflight; without the lock they exit 2 before touching the tablet.

- `push_data.sh` sends `gta2.exe`, the two DLLs and `data/` every time, and
  `player/` (the saves) only when the tablet has none, so a second push keeps
  what the owner played. The ini is written when absent or with `--reset-ini`;
  otherwise F10's changes stay and `--res/--fps` do nothing. It also sends the
  3D view's GTA III caches from `$GTA2_GTA3_BIN` (default `build-macos/bin` of
  the checkout) and its tables from `config/`, names any that is missing (the
  view then draws without it), and checks every file sent by its byte count.
- `smoke.sh` exit codes: 0 `SMOKE PASS`, 1 `SMOKE FAIL`, 2 it could not run
  (device unavailable or locked, tablet in use, lock held, app or data missing).
  Its checks: boot, reads, settings, frontend, in_game, pad, walk (at least 3
  distinct positions among the state entries with a held move, inside the walk
  window), keyboard, audio, screens (not black or flat), no_crash, alive (the app
  still runs just before the smoke's own stop).

### Rules for sharing the tablet

- **Silent tests (the owner's rule, 2026-12-23).** `launch.sh` always pushes
  `GTA_AUDIO_MUTE=1` in `files/env.txt`. The game still loads and mixes its
  sounds and logs `MIXER: muted (GTA_AUDIO_MUTE)`, so the log is where to check
  that the audio works. `GTA2_TEST_SOUND=1` leaves the mute out, for a test of
  the sound itself. `stop.sh` deletes `env.txt`, so a start from the icon keeps
  its sound.
- **Device lock.** Every device sequence takes a mkdir lock,
  `/Users/Shared/r1android/device-HND2UPL6.lock`, shared with the other port's
  tests (AN4). These are the rules every session on the tablet follows (Erik's,
  2026-12-21). One session uses the tablet at a time, and no app is started outside
  the lock. Holds last 5 minutes or less.
  - While it holds the lock, `device_lock` rewrites the owner file every 20 s.
  - While it waits, it keeps `device-HND2UPL6.lock.want` fresh with its pid.
    Someone else's `.want` that is under 6 minutes old goes first.
  - If the lock folder stays absent for 120 s in a row while it defers, it takes
    the lock anyway (`GTA2_LOCK_FREE`). On 2026-12-22 the queue stalled for
    about 3 hours with the lock free, because every session deferred to another's
    fresh `.want`. The other `.want` is left as it is.
  - Priority tiers (Erik's, 2026-12-23), from
    `/Users/Shared/r1android/device-priority.txt`. The games closest to a stable
    30 fps go first, and GTA2 is in tier 3. Our want and owner lines start with
    the tag `gta2`. A fresh want of a better tier (`device-HND2UPL6*want*`) holds
    us back even when the lock is free; the 120 s rule does not override it. A
    worse tier's want, or an unlisted tag's, is not deferred to.
    `GTA2_PRIO_FILE` points elsewhere (the host tests use that).
  - A lock counts as abandoned only when its pid is dead and its owner file is
    over 15 minutes old. A lock whose owner line starts with `erik` (the owner
    using the tablet) never counts as abandoned.
  - `device_unlock` force-stops this app (ours only), presses HOME, and removes
    only our own lock.
- **Never interrupt another app.** A run starts only when the tablet is asleep or
  dozing, or when this app or the launcher is in front. With another app in
  front of an awake tablet, the smoke waits up to 9 minutes, then ends with
  `SMOKE FAIL: tablet in use` (AN5). It goes HOME, never force-stops others,
  with one exception: under our lock, another recomp game (a package name with
  `recomp` or `erikomis`, except `com.recomp.toolchain` and
  `io.github.erikomis.punisher`) is a leftover of the last holder. The
  preflight force-stops it when it is in front, and `launch.sh` force-stops
  the rest before `am start`. A leftover in front keeps the surface from the
  next game; a whole hold was lost that way on 2026-12-24.
- **No adb call hangs.** Every call goes through env.sh's `$ADB`, which ends it
  after `GTA2_ADB_TIMEOUT` seconds (600; `push_data.sh` uses 3600) with exit 142. A
  call left in "waiting for device" would otherwise keep a run, and its lock, alive
  for hours (PES lost a day that way on 2026-12-25).
- **No test variable survives.** `stop.sh` deletes `env.txt`, `args.txt`,
  `pad.txt` and `pad.tmp`; `launch.sh` without an env file deletes `env.txt` and
  `args.txt`; `smoke.sh` calls `stop.sh` from an exit trap, and after its own
  stop checks that `env.txt` and `pad.txt` are gone (else `SMOKE FAIL: cleanup`,
  exit 1, never `SMOKE PASS`). The owner's launcher start is a normal one unless
  the smoke is killed with SIGKILL or the USB connection drops before its trap
  or check can reach the tablet; then run `stop.sh`.

## Files in the app's folder

`/data/data/io.github.gta2recomp/files/` (reach it with `run-as`):

- `gta2/game/` the game; `gta2/game/player/` the saves; `gta2/gta2-android.ini`
  the settings.
- `gta2/gta3-cars`, `gta3-peds`, `gta3-props`, `gta3-marks`, `gta3-sky`: the
  owner's converted GTA III caches for the 3D view, and beside them its tables
  `gta2-gta3-cars.txt`, `gta2-gta3-peds.txt`, `gta2-gta3-props.txt`,
  `gta3-ped-animgroups.txt` (the Mac keeps them beside its ini too).
- `log/gta2-last.log` the game's log (AN6: stdout and stderr go straight to this
  file, so the tail survives `_exit`; logcat tag `GTA2` has a best-effort copy).
- Test-only: `env.txt`, `args.txt`, `pad.txt`.

**`env.txt`:** lines `VAR=value`, set after the defaults; a line starting with
`#` is a comment; a value starting with `@FILES@` gets the files folder.
Smoke's own: `GTA2_STATE_LOG=@FILES@/gta2/state.jsonl`,
`GTA2_PAD_FILE=@FILES@/pad.txt`, `HLE_PRESENTTRACE=1`.

**`args.txt`:** one extra argument per line for the game, empty lines skipped.

**`pad.txt`:** one line `SEQ BUTTONS LX LY MS`. SEQ is a decimal number; a line
is applied once, when its SEQ differs from the last. BUTTONS is hex, bit i being
SDL's controller button i (A 0x1, B 0x2, X 0x4, Y 0x8, Back 0x10, Start 0x40,
LB 0x200, RB 0x400, dpad up/down/left/right 0x800/0x1000/0x2000/0x4000). LX, LY
are -32768..32767 (up is negative). MS (1..30000) is how long until the pad
returns to neutral. The virtual pad exists only when `GTA2_PAD_FILE` is set.

**The ini** (`gta2-android.ini`): `[present] scale=integer fullscreen=1
picture=Classic aa=off scaler=off`, `[game] res=<WxH> widescreen=1 fps=<30|60>
mode3d=off`, `[sound] mute=0`. Defaults come from the frame-rate rule below.

## Controls

A gamepad goes through the same SDL path as on the Mac (`gta_pad.c`):

| Pad | Action |
|---|---|
| A / cross | enter or exit a vehicle |
| B / circle | attack |
| X / square | brake |
| Y / triangle | special |
| stick, dpad | steer |
| LB, RB | previous, next weapon |
| Start / Options | Esc |
| DualSense touchpad | opens the F10 settings menu |
| Guide, or L3+R3 held together | opens the F10 settings menu (GTA2's pad profile) |

GTA2's pad profile is the Mac's (`docs/macos.md`, Controls): the stick acts from
7500 and lets go under 5000, and Guide or L3+R3 open the menu.

A keyboard works as on the Mac (arrows, Esc, F10).

**Touch.** With no gamepad connected, touch controls are drawn over the game
(`TouchPad.java`, its layout in `TouchLayout.java`, tested on the Mac by
`host_tests.sh`): a stick that anchors where the thumb lands in the lower left,
the pad's buttons, Esc and F10. They are an SDL gamepad, "GTA2 touch", read by
`gta_pad.c` as a real one; a physical gamepad hides them, and they come back
when it goes. With the 3D view on and "3D controls" at GTA III, GTA III
Mobile's controls join in: a drag on open screen turns the camera, a double
tap centres it, Cam steps its distance (a tap) or looks behind (held); in a car
a driving layout replaces the on-foot one (steering, GAS and BRAKE a thumb
slides across, DRIFT, EXIT, HORN, FIRE). With "3D controls" at GTA 2, or in 2D,
the on-foot layout stays in a car too. What it does goes to the game's log as
`[touch] ...` lines (the layout, `car layout: on/off`, the camera's actions).

None of the controls covers the game's HUD: Esc, F10 and Cam sit in a row under
the top-right group (the cash, multiplier, lives and hearts), left of the
weapon's picture and ammo count under the hearts, clear of the wanted level at
the top middle and the respect bars at the top left; the stick
rests above and right of the 3D view's radar (bottom left), and a thumb that
lands on the radar anchors it beside it; in a car the steering sits right of
the radar (above it in a view too narrow for that). `TouchLayout.hud` models
those rectangles (the right group, the weapon and the respect bars measured on the tablet,
the wanted level's band a margin around GTA2's row of heads, not measured), and
`TouchLayoutTest` checks every control against them at seven screens, with
Widescreen on and off.

## What is off, and why

- **Picture effects (AN1).** They cannot work without a GPU presenter, so F10
  hides the Picture, Anti-aliasing and Resampling items. The Direct3D layer logs `[d3d] no GPU Direct3D in this build
  (Android stage 2): the software rasteriser draws`.
- **HD packs:** no pack is loaded.

## The 3D view (stage 3)

F10's "3D view" and F9 turn it on as on the Mac (`docs/macos.md`, GTA2 in 3D).
It is the Mac's view drawn on Vulkan (`src/android/gta2_view3d*_vk.c`, shaders
in `src/android/shaders/v3d_*`): the same shared C decides what is drawn, so
the city, cars, people, props, markers, sky, rain, lights and effects follow
the same options. Like the Mac's, it fades a car or a person in where the
game makes it and out toward where the game removes it, at the edge of the
game's own view rectangle (`v3d_live_fade`, shared; `GTA2_3D_LIVE_FADE=0` in
`env.txt` leaves it out), and its fog, chunks and props follow F10's "3D
distance" (Near 20-40 blocks, Far 28-56, the default, Farther 40-80). With
`fps` 60 the frames between ticks carry a car's corners to its blended place
(`v3d_spr_follow`, as on the Mac); `tests/android/view3d_shared_test.py` checks
that both views call these shared helpers.

Seen on the tablet (TB390FU, 1168x730 drawn 3x, `fps=60`, December 2026): the
touch stick walks out of the start yard to the street without spinning; Car
gets into a van and GAS, BRAKE and the steering drive it; F10 lists "3D
distance" and "2D walking", and Farther takes effect (the game saves
`dist3d=farther`). Standing in the same street, Far showed 59 frames a second
and Farther 40; driving while the screen was being recorded, about 35 and 28.
So at `fps=60` Farther does not hold 60; at `fps=30` it was not measured. F9 to 2D:
the stick walks the screen's way (up north, right east, down south) and a car
drives. PSS stayed between 517 and 594 MB and no low-memory kill touched the
app. It needs Direct3D on Vulkan; with the software rasteriser
it logs `[3d] the software renderer has no 3D view; shown in 2D` once and the
2D picture stays. Not in it yet, each said once in the log: ambient occlusion
(`[3d] ambient occlusion: not in the Vulkan 3D view yet; corners off`) and HD
tiles (the style's own tiles are drawn). It builds, its symbols are checked
(`check_gpu_symbols.py`, the `view3d_vk` group), and it has run on the tablet
(first results under "Not verified on purpose").
- **Bink movies:** `[android] Bink movies: no decoder in this build (stage 1): no
  picture, a key ends each`. **AN7:** the intro movie never ends by itself (the
  Bink header offsets of pcrecomp's `bink.c` do not match GTA2's older files), so
  **the first start needs one key press** (the smoke presses pad A) until stage 1.
- **Log in a file (AN6)**, not only logcat.

## The frame-rate rule and the measured numbers

Rule: under 50 frames drawn a second while walking, the default drops to
`1168x730`; still under 50, to `fps=30`. The number is the smoke's `fps:` line
(mean of the `[screen]` flips per second inside the walk).

| Setting | Run 1 | Run 2 | Smoke |
|---|---|---|---|
| 1752x1095, fps 60 (first default) | 18.8 | 18.7 | PASS, PASS |
| 1168x730, fps 60 | 21.6 | 22.7 | PASS, PASS |
| 1168x730, fps 30 | 23.0 | 22.8 | PASS, PASS |

Neither step reaches its target (50, then 30). The best passing setting is
**1168x730, fps=30** (about 22.9 drawn a second), and it is now `push_data.sh`'s
default. **The measured rate is about 23 frames a second, below the target.** The
cause is the software rasteriser on the CPU: lowering the resolution helps only
a little. Nothing else was tuned in this stage. **The real fix is stage 2:
Direct3D on Vulkan, drawing on the GPU.**

Other numbers (clean build, 2026-12-12):

- `libmain.so` 37,675,560 bytes (stripped copy inside the APK); APK 40,100,961
  bytes.
- `push_data.sh --reset-ini`: 384 MB, 333 files, about 16.5 s.
- Boot to the frontend: the first state entry with `frontend == 1` comes about 4
  s after launch (the smoke polls every 2 s).
- Evidence: `work/android/t6/` (git-ignored): `smoke-20261212-234233` and
  `-234330` (default), `-234449` and `-234542` (1168x730), `-234659` and
  `-234752` (1168x730, fps 30), with `build.txt`, `package-push.txt`,
  `mac-gate.txt` and `host-tests.txt`.

What the final run's screenshots show (`smoke-20261212-234752`, viewed after
downscaling): the GTA2 main menu (logo, PLAY in red, OPTIONS, QUIT, the taxi
photo with the crosshair, blurred fill beyond 4:3); in game, a red-lit plaza
under the "JESUS SAVES" sign with the respect bars, the score and the hearts;
after the walk the view has scrolled north over a dark tiled roof with the
player's arrow and the save-point subtitle; and the quit prompt "Is that it? /
Press the ENTER key to quit play. / Press the ESC key to resume play."

## Not verified on purpose

- The **3D view on the tablet** (stage 3), first run 2026-12-17 (Adreno 825):
  the city is drawn in 3D behind the player, with GTA III's people, the HUD,
  the radar and the touch overlay, no crash and no vkh bug. Cars, sky and
  shadows were not in view in that run. Two things it seemed to show, looked
  into on the Mac with the same camera (`--3d --controls3d gta3`):
  - The teal band across the top is no HUD panel and no Vulkan fault: it is
    GTA2's own "JESUS SAVES" neon sign (wil's tiles 742 and 743, the south
    faces of the partial blocks at x 159-160, y 138, z 3), a storey over the
    player's head 1.5 blocks north of the start. GTA III's low camera sees it
    from just under and in front, so it fills the top of the picture; the Mac
    draws it the same (with "3D controls" at GTA 2 the camera looks down from
    high and never sees it that way).
  - The player did walk: the state log has him 2.3 blocks north, 1.5 east,
    then pressing into the start yard's walls. The yard (about x 156-164,
    y 137.2-139.8) is walled but for its east end, where a walkway goes
    north; GTA III's controls walk out of it (Mac, the tick script's
    `mc-right*45, mc-up*120, mc-left*45, mc-up*240`: 16 blocks east and 11
    north).
  - Second tablet runs (2026-12-17), the test pad walking right 1.5 s, up
    4 s, left 1.5 s, up 8 s: with no `controls3d` line in the ini (GTA III's
    controls by default, `[3d] controls: GTA III` in the log) the player
    walked out of the yard to x 175.9, y 128.2, about 19.5 blocks from the
    start; with `controls3d=gta3`, out of the yard to x 162-165, y 135.1.
    The screenshots show the street beyond the yard, with its people. The
    owner's ini was saved first and was the same after each run.
  - The sky's low clouds (cloud1-3, no alpha, black around the cloud) are
    added as on the Mac (0be6de1), with the same `g3s_sky_blend` and
    `g3s_low_clouds`; drawn with alpha, as before, they were grey-black boxes.
    On the tablet, out of the yard at about x 174-176, y 128 with the camera
    levelled and turned 45 degrees at a time by touch drags, the old APK
    shows grey-black rectangles over the far buildings, looking south; the new
    one shows white clouds there and no box in any of the ten frames.
    The teal band is not this: the clouds sit 4 to 10 degrees over the
    horizon, 150 blocks away, and the band is a map face over the player.
- A **physical gamepad**: by hand only. The owner's DualSense goes through the
  same SDL path as the virtual pad, but it was not run.
- **Background and resume** (stage 1).
- **Movies** (stage 1).
- The locked-keyguard exit 2 path on a PIN-locked tablet (this one has none; the
  line is pinned by a unit test).

## Troubleshooting

- `SMOKE FAIL: device locked (unlock the tablet)`: the keyguard stayed up after
  wake-up and `wm dismiss-keyguard`; unlock the tablet and run again.
- `SMOKE FAIL: device asleep`: `dumpsys power` did not say `mWakefulness=Awake`
  after three `KEYCODE_WAKEUP`s. The preflight and `launch.sh` both wake the
  tablet and check it is awake before the game starts. If the game starts on a
  sleeping screen (this tablet's screen sleeps after 30 s), it gets no surface
  and stops at boot with no Vulkan device. That looks like a hang, but it is not one.
- `SMOKE FAIL: tablet in use`: another app was in front for 9 minutes; the smoke
  leaves it alone.
- `SMOKE FAIL: device busy`: the device lock is held by another session.
- `cannot reserve` in `files/log/gta2-last.log`: the 4 GB at `0x2000000000` could
  not be reserved (a different kernel address space); the game stops. The smoke
  fails `no_crash`.
- No data (`no game folder` in the log, the app closes at once; the smoke says
  `not set up`): run `push_data.sh`.
- The intro seems stuck: press a key or pad A (AN7).

## Stage plan

| Stage | Delivers |
|---|---|
| 0 (this) | the 2D game on the tablet with software Direct3D; gamepad, keyboard, sound; the smoke |
| 1 | touch overlay, Bink movies (minimal ffmpeg), pause and resume, a readable F10, back = Esc |
| 2 | Vulkan: `d3d_vulkan.c` (the GPU, the real fix for the frame rate), then direct presentation |
| 3 | the 3D view on Vulkan, module by module (GTA III caches sent from the owner's disc); drawn and first run on the tablet (preview; open items above) |
| 4 | presets, bloom, upscaling, anti-aliasing, HD packs |

Details: `docs/superpowers/specs/2026-12-12-gta2-android-design.md`.
