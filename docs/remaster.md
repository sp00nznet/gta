# The remaster

Everything here sits around the game's own code. The lifted C is patched after
every lift by `tools/patch_gen.py` (a hook at the top of a function, one
instruction replaced, or a table moved), and nothing of the game's files is
ever edited. `--classic` turns all of it off: the original 640x480 window,
drawn with GDI, no controller.

```
build\bin\Release\gta1.exe "Grand Theft Auto.exe"                    # the remaster
build\bin\Release\gta1.exe "Grand Theft Auto.exe" --res 2560x1440     # another resolution
build\bin\Release\gta1.exe "Grand Theft Auto.exe" --view 75           # zoomed out
build\bin\Release\gta1.exe "Grand Theft Auto.exe" --classic           # the original
```

| Key | |
|---|---|
| F10, or right-click | the settings menu: scaling, vivid color, fullscreen, the controller, the resolution in game |
| F11, Alt+Enter | borderless fullscreen on the window's monitor, and back |
| F12 | scaling: sharp-bilinear, smooth, CRT, nearest, integer |
| F9 | color: natural, vivid |

## The presenter

The window is pcrecomp's shared presenter (`runtime/present`, pcrecomp#213,
its `docs/PRESENT.md`), which began as Gunman Chronicles' and this repo's;
`src/remaster/present.c` is GTA's part of it (the name, the `[remaster]`
section, a 16:9 first window, the resolution in the menu). The game still
draws into the shim's surfaces exactly as before; at each flip the shim hands
the frame to `present_show`, which takes the game's window over the first
time. The frame goes up as a texture (16-bit frames as B5G6R5 where the GPU
samples it, converted otherwise; the 8-bit front end through its palette) and
a pixel shader scales it, letterboxed, into a resizable window. The process is
per-monitor DPI aware, so the window is drawn at its real pixels and Windows
does not blur the result. Without Direct3D the presenter draws with GDI
itself; `--gdi` asks for that. `PRESENT_SHOT=file.bmp` (with
`PRESENT_SHOT_AT=seconds`, 30) writes the window's picture once.

Three things the game does to its window had to be kept from undoing ours:

- **It sizes and styles the window for each display mode.** Once the presenter
  has the window, `SetWindowPos`, `ShowWindow`, `SetWindowPlacement` and
  style changes from the game are answered without being made.
- **MGL subclasses the window at every mode change.** The game's new window
  procedure goes under the presenter's, not over it (`present_swap_game_proc`);
  the first try re-subclassed on top each frame and the two procedures called
  each other until the stack ran out.
- **The game reads keys in its own message loop**, not only in its window
  procedure: F12 opened its in-game video mode menu as well as changing the
  scaling. F9-F12 and Alt+Enter are taken out of the queue in
  `PeekMessageA` (`present_takes_message`) and given to the presenter alone.

The settings live in `gta1.ini` beside the executable; a `--flag` on the
command line wins over the file.

```ini
[remaster]
resolution=1920x1080
view=100
; the presenter's
scale=sharp
vivid=0
fullscreen=0
controller=1
window=100,100,1600,900
```

## High resolution and widescreen

1280x720, 1366x768, 1600x900, 1920x1080, 2560x1080, 2560x1440, 3440x1440 and
3840x2160, as well as the game's own 4:3 modes. GTA1 draws the city through a
perspective camera, and five things stood between it and a 16:9 screen:

1. **MGL only knows its own modes.** SciTech MGL (linked into the exe) keeps a
   compiled-in record per mode number (maxX, maxY, bits, pages, maxColor, ..,
   aspect) and matches what DirectDraw enumerates against them
   (`sub_00491B00`); nothing is wider than 4:3. Before MGL registers anything,
   eight 16-bit records the game has no use for (modes 0x29-0x30, 320x200 to
   640x400) become the widescreen modes, and the DirectDraw shim lists them.
2. **The game's mode table asks `MGL_modeResolution`**, which answers from
   constants in its code (`sub_0048B770`): hooked for the new modes. The table
   builder also kept only modes up to 1600 wide that are 4:3 or 16:10: both
   tests are lifted.
3. **A game starts in the mode its table index says** (`sub_00414CC0`): the
   index of the settings' resolution now, so the game's idea of its mode and
   the mode agree. (Swapping the mode number alone crashed at 4K: the game
   read the mode's record back by index.)
4. **The frame's row table held 1706 rows.** `sub_00497BFA` writes one address
   per scanline into `.data` at 0x503228, and 2160 rows ran over the mode
   table behind it. Its 110 uses in the lifted C now point at a table of
   4096 rows with room either side (clipped sprites read rows above the top).
5. **The camera was Vert-.** Its projection scale is `width * zoom / 320`
   (0x43BB10, 0x43C9A3), so 16:9 showed the 4:3 width and lost the top and
   bottom; and any frame not 4:3 was taken for 320x200's tall pixels and
   squashed to 5/6. The scale now follows the height (**Hor+**): every mode
   shows at least what 640x480 shows, and widescreen shows more of the city
   to the sides. 640x480 is exactly the original. `view=` below 100 zooms out
   further, at any size.

Known: the HUD (score, pager, the arrow) is drawn at one pixel per pixel, so
at 4K it is small. The front end stays the game's 640x480x8, letterboxed.

## The Xbox controller

The presenter's `controller.ini` mapper (pcrecomp `runtime/present`, which
began as Gunman's XInput mapper and this repo's) does it, keys only, and
`src/remaster/pad.c` gives it GTA's defaults: each pad input presses a key,
posted to the game window with its scan code, which is what GTA1 reads its ten
bindings by. The first controller connected counts, and it lets go of
everything when unplugged. So the pad does whatever that key does, in the
menus and on the street. `controller.ini` sits beside the executable and is
written with the game's own default keys on first run:

| Pad | Key | In game |
|---|---|---|
| left stick, d-pad | arrows | walk, drive |
| RT | Ctrl | attack |
| LT, B | Space | brake, jump |
| A, Y | Enter | get in or out of a car; menus: select |
| X | Tab | special (the horn) |
| LB, RB | Z, X | previous, next weapon |
| Start, Back | Esc | the quit prompt; menus: back |

pcrecomp's `runtime/present/present_selftest.c` checks the mapping file's
parser, among the rest.

## Setup and the installer

`Setup.cmd` (`tools/setup.ps1`, adapted from Gunman's) checks for Python with
pefile and capstone, pcrecomp beside the repo, and Visual Studio's C++ tools
with CMake, and asks before installing any of them. Then it extracts the game
from Rockstar's `GTAINSTALLER.zip` (or a folder holding `data1.cab`, or an
extracted copy), lifts, patches, builds, and makes a `Grand Theft Auto
(recomp)` shortcut. A rerun skips what is done. Tested from a fresh clone:
extract, lift (6,625 functions, 0 errors), 118 patches, build, shortcut.

The installer is recomp-launcher with `launcher/launcher.json`, built by
`.github/workflows/installer.yml`, as for RA2 and Gunman.
