# Grand Theft Auto -- Static Recompilation

**[Download the installer](https://github.com/sp00nznet/gta/releases)** (Windows and macOS), or run `Setup.cmd` (Windows) or `./setup.sh` (macOS). You need the game: Rockstar's freeware release, or your own disc.

A static recompilation of the original **Grand Theft Auto** (1997) by DMA Design,
its mission pack **GTA: London 1969**, and **Grand Theft Auto 2** (1999). No
emulation: the original x86 machine code is lifted to compilable C, linked
against modern replacements for the legacy APIs, and compiled into a native
executable -- with the remaster the games never had, built around their own
code.

- **Windows** (32-bit, Direct3D 11): GTA1 and London 1969.
- **macOS on Apple silicon**, natively: GTA1 and GTA2. The same lifted C on
  pcrecomp's `runtime/win32hle`, a 64-bit arm64 program drawing with Metal,
  with no emulator, no Wine and no Rosetta ([docs/macos.md](docs/macos.md)).
  GTA2 there has an optional **3D view**; if you own GTA III for the Xbox,
  its cars, people, fire and street objects can be drawn with GTA III's
  models, converted from your own disc on your own machine.
- **Android** (tablet, arm64, Vulkan): GTA2 natively, the same lifted C on
  the GPU through Vulkan (the software rasteriser stays as the fallback),
  with on-screen touch controls or a gamepad, the Bink movies with sound,
  and an F10 menu sized for the screen ([docs/android.md](docs/android.md)).
  Vulkan draws the same frames as the software path and as Metal on the
  Mac, and the game's logic differs in 0 ticks between them. The **3D view**
  runs on the tablet too, as a preview: the city in 3D with GTA III's people
  and cars from your own disc. It is still being finished; docs/android.md
  lists what is missing.

Built on the [pcrecomp](https://github.com/sp00nznet/pcrecomp) toolchain, with
no commercial tools: pcrecomp's own disassembler finds the functions and its
lifter writes the C.

![Liberty City at 3840x2160, widescreen, drawn by the recompiled game](docs/screenshots/4k.jpg)

*Every pixel comes from the game's own code: the recompiled renderer drawing
into the port's DirectDraw, at 3840x2160. Captured from that surface, not from
the screen.*

## What the remaster adds

**GTA1 and London on Windows** ([remaster.md](docs/remaster.md)):

- **Its own window**: a Direct3D 11 presenter, resizable or borderless
  fullscreen (F11, Alt+Enter), sharp at any size and on high-DPI screens.
- **Scaling** (F12): sharp-bilinear by default, smooth, CRT, nearest, or whole
  multiples only.
- **A settings menu** (F10, or right-click): resolution, scaling, fullscreen,
  the controller, without editing an INI.
- **High resolution and widescreen** (GTA1): 1280x720 up to 3840x2160 and
  ultrawide 3440x1440, Hor+, so wider screens show more of the city.
- **Xbox controller** (XInput), mapped to the game's own keys by
  `controller.ini`.
- **Network play**, as shipped: GTA1's own four-player deathmatch through
  its own DirectPlay, between copies on one machine or over a LAN
  ([multiplayer.md](docs/multiplayer.md)).
- **Co-op** (`--coop`, a mod, Windows only): the network game on the
  single-player campaign -- the same city and missions, players side by side
  ([coop.md](docs/coop.md)).
- **One-click setup**: `Setup.cmd` or the installer extract, lift, patch and
  build from your copy.

`--classic` gives the original 640x480 window.

**GTA1 on macOS** ([macos.md](docs/macos.md)): a window drawn through SDL2
and Metal with the same scaling, fullscreen, F10 menu, controller mapping and
network deathmatch, and besides them,
each optional (off, the game draws as it did):

- **Any resolution** from 640x480 to 8192x4096, 5K and 32:9 included.
- **60 and 120 FPS** (`--fps`): frames drawn between the game's own 23.3
  steps a second, which it keeps.
- **The city on the GPU** (`--gpu-city`): the same as the game's fills to
  the pixel, 4K at 60 (the software fills manage 20), with optional texture
  smoothing and **HD tiles and sprites** you supply (`--dump-tiles`, `--hd`).
- **Picture effects**: Classic / Enhanced / Remastered presets, FXAA, SMAA
  and bloom on the city with the HUD kept, LUT colour grading, Lanczos or
  MetalFX resampling, gamma.
- **A bigger HUD**: enlarged in whole pixels or by Scale2x/3x, its letters
  and the menus' optionally drawn anew from a font.

**GTA2 on macOS** ([macos.md](docs/macos.md#gta2)): the freeware `gta2.exe`
with its video and renderer DLLs lifted beside it, Direct3D 6 on Metal. The
extras are optional too:

- **Any resolution** up to 8192x8192, optional Hor+ widescreen (21:9 and 32:9
  checked), camera distance and HUD scale.
- **60 and 120 FPS** (`--fps`), the game's 30 ticks a second untouched.
- **Picture effects**: the presets, per-pixel dynamic lighting with the
  game's own formula, soft shadows, ambient occlusion, bloom, FXAA, SMAA,
  LUT, anisotropic filtering, Lanczos or MetalFX resampling, gamma.
- **HD packs** by stable ID for tiles, sprites, fonts and car deltas, checked
  against your own copy's style files; you bring the pack
  ([gta2-hd-pack.md](docs/gta2-hd-pack.md)). Modern lettering, drawn from a
  macOS font, is built the same way.
- **Status saves written whole**: a crash mid-save leaves the old save.

**GTA2 in 3D** (macOS, optional: `--3d`, F10's "3D view", F9 in the game): a
third-person view behind the player, built only from what the game holds --
the map in memory, the style's tiles, the sprites as the game draws them.
The game's logic is untouched: replays with 3D toggled differ in 0 ticks.
On its own it draws cars as boxes under their sprites and people as upright
cards. With **your own GTA III Xbox disc**, converted once on your machine,
it draws instead:

- **GTA III cars** for all 83 GTA2 car keys: fitted, on their wheels,
  steering, dented by damage and charred when wrecked.
- **GTA III people** (stage 1): standing, walking and running as skinned
  GTA III models with GTA III's idle, walk and run clips.
- **GTA III fire and wrecks**: smoke and fire from damaged engines, GTA2's
  smoke, fire, explosions and flames drawn as GTA III's.
- **GTA III street objects**: lamp posts, trees, and the loose objects
  (cones, bins, boxes, benches, phones, the traffic light, the pickups).

Each is its own F10 item ("3D cars", "3D people", "3D effects", "3D
objects"); without the converted files the view keeps its own boxes, GTA2's
sprites and GTA2's tiles.

## Getting Started

You need **your own copy** of the game. This repository never includes game
files, and nothing from the game is downloaded for you.

**Grand Theft Auto** is freeware: Rockstar gave it away as the first of its
*Rockstar Classics* free downloads. Rockstar no longer hosts it. Use the
`GTAINSTALLER.zip` you downloaded from them, or your own retail disc.

**GTA: London 1969** was never part of the freeware release (only the later
London 1961 add-on was, and it needs GTA1 and London 1969 to run). For London,
bring your own copy. London builds on Windows only.

**Grand Theft Auto 2** was released as freeware too: its installer is
`GTA2.exe`. Put it (or an installed copy) in the same folder as GTA1's
`GTAINSTALLER.zip` and the macOS installer or `setup.sh` builds GTA2 as well.
GTA2 builds on macOS only.

**GTA III** (optional, for GTA2's 3D view): an image of your own **Xbox**
disc. Its cars and people are converted on your machine into a local folder;
nothing of GTA III is in this repository or its builds (below).

### The installer (easiest)

1. Download the installer from the
   [releases page](https://github.com/sp00nznet/gta/releases) (the release
   workflow builds both; until a release is published there, use the setup
   script below):
   `GTA-Recomp-Installer-windows-x64.exe` on Windows, the
   `GTA-Recomp-Installer.app` on macOS. Neither is signed: on Windows, if
   SmartScreen asks, **More info**, then **Run anyway**; on macOS, the first
   time, right-click the app and **Open** (or Privacy & Security, **Open
   Anyway**).
2. Point it at `GTAINSTALLER.zip`, a folder holding its `data1.cab`, or an
   extracted copy, and press **Build**. On macOS, with GTA2's `GTA2.exe` in
   that folder too, GTA2 is built as well.
3. **Play**.

For RecompLauncher (the current SDK) the repo carries `recomplauncher.json`
beside `launcher/launcher.json`, which older launchers still read. It lists
GTA1 and GTA2 as two games, asks for your copy as the `game` input, runs
`Setup.cmd` / `setup.sh` to build (`-Yes -Game <your copy>`) and starts
`Play.cmd` / `play.sh`. The launcher reads it only from a release: the release
zip must carry it at the top, next to `Setup.cmd`, `setup.sh`, `Play.cmd`,
`play.sh` and the sources the setup builds from. GTA2 builds on macOS only.
The releases it reads are this fork's,
[erikomis/recomp-new-worl](https://github.com/erikomis/recomp-new-worl/releases):
`GTA-Recomp-v<version>-macos-arm64.zip` and `-windows-x64.zip`, each the
tracked sources (no game files) with `recomplauncher.json` on top, made by
`tools/release_zips.sh <version>`.

### The setup script

**Windows:**

1. Download this repository (**Code**, then **Download ZIP**) and unzip it
   somewhere with 3 GB free.
2. Double-click **`Setup.cmd`** and give it `GTAINSTALLER.zip` when it asks.
3. Play with `Grand Theft Auto (recomp)` in that folder.

It asks before installing anything (Python, the Visual Studio Build Tools),
then extracts, lifts, patches and builds; about 20 minutes the first time,
and a rerun skips finished steps.

**macOS** (Apple silicon; needs Xcode's command line tools and
[Homebrew](https://brew.sh)):

```bash
./setup.sh --game-dir ~/Downloads/GTA                  # GTA1, and GTA2 if its GTA2.exe is there
./setup.sh --game-dir ~/Downloads/GTA --targets gta2   # stop if GTA2 is not found
```

It asks before installing CMake, Ninja, SDL2, SDL2_ttf, ffmpeg and uv with
brew, puts capstone and pefile in a `.venv`, then extracts, lifts, patches
and builds, and leaves `Grand Theft Auto (recomp).command` and `GTA2
(recomp).command` here. About 20 minutes and 3 GB the first time, GTA2 about
10 minutes more; a rerun skips finished steps (`--force` redoes them), and
the log is `setup.log`.

### By hand, on Windows

The setup script runs these four steps.

#### 1. Extract the game

The freeware build is an InstallShield installer. Extract its cabinets:

```bash
python ../pcrecomp/tools/assets/isextract.py game/data1.cab game/data1.cab -o game/extracted_full
```

The archive spans `data1.cab` and `data2.cab`; all 195 files should extract.

#### 2. Lift it

```bash
python tools/lift.py "game/extracted_full/WINO/Grand Theft Auto.exe"
python tools/patch_gen.py
```

About 12 minutes. That catalogs the executable with pcrecomp's `disasm32`
(kept in `work/`) and writes the C into `src/recomp/gen/`; `patch_gen.py`
applies the remaster's hooks to it. The lifted C is machine-translated from the
game, so it is generated on your machine and never checked in.
`tools/lift.py` finds pcrecomp at `../pcrecomp`, or
wherever `PCRECOMP` points.

#### 3. Build

```bash
cmake -B build -G "Visual Studio 17 2022" -A Win32
cmake --build build --config Release
```

Requires CMake 3.20+, Visual Studio 2022 (Win32), and Python 3.10+ with
`capstone` and `pefile`.

#### 4. Play

```bash
cd game/extracted_full/WINO
../../../build/bin/Release/gta1.exe "Grand Theft Auto.exe"
```

Run from the directory holding the executable: the game finds its data as
`..\gtadata\`. The original executable is the argument; it is mapped at
`0x400000` so the lifted code can read its `.rdata` and `.data`. It is never
run.

| | |
|---|---|
| `--res 2560x1440` | the in-game resolution (the front end is always 640x480) |
| `--view 75` | zoom out: percent of the original camera scale |
| `--scale crt`, `--fullscreen` | the presenter's starting state |
| `--join 192.168.1.20` | where a network game's host is |
| `--coop` | network games are co-op on the campaign |
| `--classic` | the original window |

Controls are the game's defaults: arrows to move, Enter to get in or out of a
car, Ctrl to attack, Space to brake, Z/X to change weapon, Tab special, Esc to
quit. In the game: F10 settings, F11 fullscreen, F12 scaling.

### By hand, on macOS

Homebrew's `cmake ninja pkgconf sdl2 sdl2_ttf ffmpeg`, Python 3 with
`capstone` and `pefile`, and a pcrecomp checkout at `../pcrecomp` (or
`PCRECOMP`), at the commit `launcher/launcher.json` pins: GTA2's build checks
the win32hle files it patches and stops on any other version. GTA1, with the
game extracted as in step 1 above:

```bash
python3 tools/lift.py "game/extracted_full/WINO/Grand Theft Auto.exe"
python3 tools/patch_gen.py
./build-macos.sh
build-macos/bin/gta1 --run --game game/extracted_full
```

GTA2 is three lifts (`gta2.exe`, `dmavideo.dll`, `d3ddll.dll`), its patches
and one merged dispatch; `setup.sh` does it, and
[docs/macos.md](docs/macos.md) has every step, the options and their flags.
Then `build-macos/bin/gta2 --run`.

The GTA III models for the 3D view, from your own Xbox disc image (Python 3,
standard library only; the image is read, never changed):

```bash
python3 tools/gta3_xbox_cars.py convert <your GTA III Xbox image.iso> build-macos/bin/gta3-cars
python3 tools/gta3_xbox_peds.py convert <your GTA III Xbox image.iso> build-macos/bin/gta3-peds
python3 tools/gta3_xbox_props.py convert <your GTA III Xbox image.iso> build-macos/bin/gta3-props
build-macos/bin/gta2 --run --3d
```

The cars' folder also holds the fire and dents (cache v2: a cache from
before them needs converting again) and GTA III's two shadow textures,
under the cars, the people and the street objects. The converters were written and tested
against one image, the project owner's disc. **Never distribute the
converted folders**: they are GTA III's art.

## Status

**Playable, remastered, networked.** In GTA1: the front end, Liberty City,
walking, stealing and driving through traffic, the radio, the quit prompt and
a clean exit; a two-player network game on one machine and over the LAN;
co-op on the campaign (Windows). London 1969 reaches its own menu and plays,
in the presenter at 640x480 (Windows). GTA2 on macOS: the intro (Bink, with
sound), the menu, the cities, walking, driving through traffic, the radio,
saving and loading a status save; its 3D view as above.

| | Grand Theft Auto | GTA: London 1969 | Grand Theft Auto 2 |
|---|---|---|---|
| Platforms | Windows, macOS | Windows | macOS |
| Functions found | 6,625 entries, 2,203 bodies (95.7% of `.text`) | 9,954 entries, 5,150 bodies (75.8% of `.text`) | -- |
| Lifted to C | 0 errors | 0 errors | 0 errors (`gta2.exe`, `dmavideo.dll`, `d3ddll.dll`) |
| Remaster | Windows: presenter, 720p-4K Hor+, pad, F10, setup. macOS: up to 8192x4096, 60/120 FPS, the city on the GPU, HD textures, effects, HUD | presenter, pad (640x480) | up to 8192x8192, Hor+, 60/120 FPS, HD packs, effects, the 3D view |
| Network | deathmatch, two copies, loopback and LAN; co-op (Windows) | not tried | shims in place, not tried |

Not yet, or not checked:

- GTA1: four players at once, co-op's shared score and friendly fire
  ([coop.md](docs/coop.md)); progress saves are checked on macOS, not
  rechecked on Windows; on macOS, no physical controller tried, and a network
  game against a Windows copy untried.
- London 1969: widescreen; its music is CD audio, which the shim does not
  play; no macOS build yet. London 1961 is not lifted.
- GTA2: its missions are not validated, nor a physical controller, a network
  game or visual parity in every scene.
- **The 3D view:** at 60 FPS it holds the rate (except one 4K drive, 47-50 a
  second, where 2D also drops to 53-54); it does not hold 120 FPS everywhere
  (at 4K about 113-119 in the measured walks and drives, lower at an
  explosion). No night level was reached, and headlights and explosions light
  nothing in 3D. Cars have no opening doors, broken glass or lights. The GTA
  III converters were tested against one disc image. **People are stage 1**:
  only standing, walking and running
  are models -- the player turns back into a sprite while firing, drivers are
  not drawn, no weapons are held, GTA2's walk plays about 1.9 times fast, and
  SWAT, FBI and army stay sprites. Charring is near black, and fire was tuned
  by eye. **Street objects:** GTA III's lamps light nothing yet; the lamps
  that cannot stand a GTA III post (ste's and bil's tall ones, those hanging
  from girders and gantries) and the traffic lights over bil's widest roads
  are GTA III's heads hung at GTA2's place with no pole (GTA2's own flat pole
  kept); the lamp tiles painted on a beam or a solid block (bil's beams over
  the street, ste's sign panels) hang GTA III's heads under the beam, or under
  the block's top where nothing fits below; no lamp tile stays 2D.

Details in [docs/PROGRESS.md](docs/PROGRESS.md), [docs/macos.md](docs/macos.md)
and [the GTA2 audit](docs/gta2-remaster-audit.md) (in Portuguese).

### In progress / next

- The night, with light from GTA III's lamps (their positions are already in
  the street objects' cache).
- The rest of the effects.

## Screenshots

From the game's own DirectDraw surface, headless and muted.

**1920x1080**, Hor+: the camera's scale follows the height, so 16:9 shows
the 4:3 picture and more of the city to the sides.

![1920x1080](docs/screenshots/widescreen-1080p.jpg)

**Co-op**: the host's screen (left) and the partner's (right), the two players
at the campaign's start in Liberty City, each copy drawing the same street.

| | |
|---|---|
| ![Co-op, the host](docs/screenshots/coop-host.png) | ![Co-op, the partner](docs/screenshots/coop-partner.png) |
| ![Network: the host gathering](docs/screenshots/net-gather.png) | ![Network: deathmatch, the joiner](docs/screenshots/net-deathmatch.jpg) |
| ![The presenter window, sharp-bilinear](docs/screenshots/presenter-window.jpg) | ![The original 640x480](docs/screenshots/original-640x480.png) |
| ![On foot in Liberty City](docs/ingame_street.png) | ![The title screen](docs/title_screen.png) |
| ![London 1969: West City](docs/london_westcity.png) | ![London 1969: the main menu](docs/london_menu.png) |

## The Interesting Bugs

A recompilation fails a long way from its cause, so these are worth recording.

**4K wrote over the list of video modes.** At 3840x2160 the game crashed after
the mode change, reading a null out of its own mode table. Nothing had freed
it: the frame's row table -- one address per scanline, in `.data` at 0x503228 --
has room for 1706 rows, and the 2160th row lands on the mode table's pointer.
Its 110 uses in the lifted C now point at a bigger table.

**F12 opened the game's own video menu.** The presenter took F12 for its
scaling in the window procedure, and the game took it too: it reads keys in
its own message loop as well. The presenter's keys now leave the queue in
`PeekMessageA`.

**The second copy quit.** For a network game on one machine, the second copy
found the first one's single-instance mutex and left without a word.

**The front end was never stuck.** For a month the open problem was "the front
end never starts the loaded game": after Liberty City loaded, the game span on
a function returning -1. That function is *which network player am I*, and -1
is the right answer for a single-player game -- the game had long since left the
front end, switched to its in-game display mode and was trying to draw. Three
things stopped it, none of them in the menu:

- `IDirectDrawSurface::EnumAttachedSurfaces` returned success without calling
  the game's callback, so the in-game renderer never found its back buffers.
  It asks for a primary and seven, and walks the chain one by one.
- Miles timers never fired, so the frame limiter, which spins on a tick counter
  without calling anything, waited forever.
- Every key binding read back as zero from the port's own registry, so on the
  street no key did anything. The defaults now come from GTA Settings' own
  "Default Keys" table.

**The quit crash was the original code running.** MGL subclasses the game
window with `SetWindowLongA(GWL_WNDPROC, 0x48C8D0)`, and the bridge handed that
address straight to Windows -- which then ran the 1997 machine code for every
window message, and died on the first one that called an import: `GetKeyState`,
when Esc was pressed.

**Every zero looked negative.** The game asked for `..\GTADATA\AUDIO\LEVEL-00.RAW`
when the file on disk is `LEVEL000.RAW`. The lifted `_output` decided sign with
`test edx,edx / jg / jl`, and the second jump sat in a different basic block from
the compare, where the lifter had discarded what set the flags. One branch, and
every zero the CRT ever formatted came out negative.

**The radio was switched off by one probe and one bad file.** At startup GTA1
opens each of its ten radio tracks and asks Miles for its length; a length
under 1 means "no such track", and one missing track switches the radio off for
the whole game. The shim answered 0 for every length. Track8.wav was also broken:
it spans the two install cabinets, and the extractor read all of it from the
first. Then the mixer's 32-bit 16.16 position wrapped every three seconds.

**It played at 320x200 because the shim offered 320x200.** The in-game mode is
entry 0 of a table the game builds from `EnumDisplayModes`, unless the player
picks another in Options. Real drivers do not list 320-wide modes; the shim did.

**Four bytes, one million times.** `AIL_ms_count` is `@0`, not `@4`; the bridge
popped one argument too many. The game busy-waits on it, so the stack pointer
climbed four bytes per call until it walked off the top of the simulated stack.

The full log is in [docs/BRINGUP.md](docs/BRINGUP.md), including the theories
that were confidently wrong; the macOS host's own are in
[docs/macos.md](docs/macos.md).

## Supported Games

| Game | Year | Executable | Compiler | Status |
|------|------|-----------|----------|--------|
| Grand Theft Auto | 1997 | `Grand Theft Auto.exe` (freeware) | MSVC 6.0 | **Playable** (Windows, macOS) |
| Grand Theft Auto | 1997 | `gtawin.exe` (original) | MSVC 4.2 | Analyzed |
| GTA London 1969 | 1999 | `gta_uk.exe` | MSVC 5.1 | **Playable** (Windows) |
| GTA London 1961 | 1999 | `GTA_61.exe` | MSVC 5.1 | Analyzed |
| Grand Theft Auto 2 | 1999 | `gta2.exe` (freeware) | MSVC 5.1 | **Playable** (macOS) |

All of these share the **Race'n'Chase** engine, written by Mike Dailly at DMA
Design. GTA1 and London run the identical engine -- London is a mission pack.
GTA2 evolved it, and draws through Direct3D.

GTA III is not recompiled here: on macOS its models, read from your own
Xbox disc, are only drawn in GTA2's 3D view.

London lifts and builds the same way, on Windows:

```bash
python tools/lift.py "<London>/gtawin/gta_uk.exe" src/recomp/gen_london69
cmake -B build && cmake --build build --config Release --target london
cd "<London>/gtawin" && <repo>/build/Release/london.exe gta_uk.exe
```

## Architecture

```
src/
  engine/       Windows host: runtime, IAT bridges, image loader, premap launcher
  video/        DirectDraw shim, Smacker shim (Windows)
  sound/        waveOut mixer replacing the Miles Sound System (Windows)
  remaster/     The Windows presenter, high resolution, the pad, settings
  net/          DirectPlay over TCP; co-op (Windows)
  macos/        The native macOS host of GTA1 and GTA2: Miles, DirectPlay, the
                pad, F10, the Metal presenters and effects, GTA2's 3D view
  macos/hle-patches/  Patches to audited copies of win32hle files (cmake/)
  recomp/gen/           Lifted GTA1   (generated, never committed)
  recomp/gen_london69/  Lifted London (generated, never committed)
  recomp/gen_gta2/, gen_dmavideo/, gen_d3ddll/
                        Lifted GTA2 and its two DLLs (generated, never committed)
tools/
  lift.py          Catalog (pcrecomp disasm32) and lift (pcrecomp drive32)
  patch_gen.py     Post-lift patches: hooks, line patches, a moved table
  patch_gen_gta2.py, merge_dispatch_gta2.py   GTA2's patches and one dispatch
  extract_gta2.py  GTA2's freeware installer, opened
  gta2_assets.py, gta2_hd_pack.py, gta2_font_pack.py   GTA2 HD packs
  audit_gta2_macos.py, compare_gta2_replay.py   GTA2's audit runs and replays
  gta3_xbox_cars.py, gta3_xbox_peds.py, gta3_xbox/
                   GTA III Xbox disc readers and converters
  run.py           Run a build on a private hidden desktop, muted
  net_pair.sh      A network game between two hidden copies
  setup.ps1        Setup.cmd: extract, lift, patch, build
setup.sh, build-macos.sh   macOS setup and build
config/          The GTA2-to-GTA III tables, audit scenarios, PE analyses
tests/           CTest checks (GTA2's display, 3D view, GTA III readers)
launcher/        recomp-launcher's installer configuration
docs/            See below
```

The lifted code's CPU contract is pcrecomp's `runtime/recomp32/recomp_types.h`;
on macOS the Win32 imports are answered by pcrecomp's `runtime/win32hle`. The
runtime, bridges and shims here are this project's own. The presenter and
the controller mapper come from the Gunman Chronicles recomp, the setup script
from Gunman's and Red Alert 2's.

## Documentation

- [docs/TECHNICAL.md](docs/TECHNICAL.md): the Race'n'Chase engine, GTA1's PE
  layout, subsystems, data formats, import surface, MGL notes
- [docs/BRINGUP.md](docs/BRINGUP.md): how the image gets its original base, the
  diagnostic switches, scripted input, and the full fix log
- [docs/PROGRESS.md](docs/PROGRESS.md): the checklist, phase by phase, with
  what is measured and the known gaps
- [docs/remaster.md](docs/remaster.md): the Windows remaster -- the presenter,
  high resolution and widescreen (five fixes in the game's own code), the
  controller, setup
- [docs/multiplayer.md](docs/multiplayer.md): network play, the ten DirectPlay
  methods the game uses, testing two copies
- [docs/coop.md](docs/coop.md): co-op -- how levels and missions are built, the
  design, what is done and what is not
- [docs/macos.md](docs/macos.md): the native macOS host -- the installer,
  building, playing GTA1 and GTA2, every option, GTA2 in 3D and the GTA III
  converters, with what was measured and the limits
- [docs/gta2-remaster-audit.md](docs/gta2-remaster-audit.md) (in Portuguese):
  the GTA2 macOS audit -- the baseline, the evidence for each feature, the
  runs behind the figures, the limits
- [docs/gta2-hd-pack.md](docs/gta2-hd-pack.md) (in Portuguese): GTA2's HD
  pack format and how it is matched to the game

## License

The code in this repository is released under the [MIT License](LICENSE). That
covers this project's own source: the runtime, the IAT bridges, the DirectDraw,
Miles, Smacker and DirectPlay shims, the remaster, the macOS host, the GTA III
converters, the launcher and the tooling.

It does **not** cover the games. Grand Theft Auto's, GTA2's and GTA III's
binaries, assets and data remain the property of their owners and are not
distributed here. Neither is the lifted C: it is machine-translated from the
original executables and carries whatever rights they do, so it is generated
on your machine, from your copy, and never checked in. Nor are GTA III's
models: the converters write them from your own disc into a local folder that
is never checked in or shipped, and must not be distributed.

## Legal

This project is for game preservation. You must supply your own copy of the
game. No proprietary game files are included in this repository or its
installers, and none are downloaded for you.

The GTA III models used by GTA2's 3D view are converted locally, from the
player's own GTA III Xbox disc, and are never shipped.

Rockstar Games made Grand Theft Auto and Grand Theft Auto 2 freely available
for years, which is the only reason this project targets them rather than a
title still being sold. GTA III is not recompiled or distributed here; it is
only read, from a disc you own. If the rights holders would prefer this not
exist, say so and it comes down.

## Credits

The game itself is the work of **DMA Design** -- **Mike Dailly** wrote the
Race'n'Chase engine this recompilation is built on, and it is a genuinely good
piece of 1990s engineering to read. Published by BMG Interactive, now
**Rockstar Games**, who released it as freeware. GTA2 and GTA III are DMA
Design's and Rockstar's too.

Standing on:

- [pcrecomp](https://github.com/sp00nznet/pcrecomp) -- the unified PC static
  recompilation toolkit this project shares with its siblings, and its
  `win32hle` runtime behind the macOS host
- [Capstone](https://www.capstone-engine.org/) -- disassembly
- [SDL2](https://www.libsdl.org/) and [FFmpeg](https://ffmpeg.org/) -- the
  macOS host's window, input and sound, and GTA2's Bink movies
- [SMAA](https://github.com/iryoku/smaa) by Jorge Jimenez et al. (MIT) --
  ported to Metal for the anti-aliasing
- **GTA 2 Recompiled** (MIT) -- the GTA2 addresses the 3D view starts from,
  each checked in the lift
- **SciTech Software** for MGL and **RAD Game Tools** for Smacker and the Miles
  Sound System -- the libraries being stood in for here

## Related Projects

Part of the [sp00nznet](https://github.com/sp00nznet) recompilation collection:

- [xwa](https://github.com/sp00nznet/xwa) -- X-Wing Alliance, D3D11 backend and
  3D flight
- [burnout3](https://github.com/sp00nznet/burnout3) -- original Xbox x86 recomp
- [bw](https://github.com/sp00nznet/bw) -- Black & White, Win32 game patterns
- [civ](https://github.com/sp00nznet/civ) -- Civilization, 16-bit x86 lifting
