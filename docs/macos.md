# macOS, native

The same lifted C as the Windows build, on pcrecomp's `runtime/win32hle`:
a 64-bit arm64 program, no Wine and no Rosetta. Every Win32 import the game
makes is answered by win32hle itself (files, windows and messages, GDI and
palettes, DirectDraw in software, Winsock, the registry), by our own Miles
mixer (`src/macos/gta_mixer.c`), our Smacker stub and our DirectPlay over
TCP (`src/macos/gta_net.c`).

A Mac runs only 64-bit programs, so the guest's 32-bit memory is one 4 GB
block of the host's (win32hle's `guest_mem.c`), at a fixed address
(`RECOMP_MEM_BASE`, 16 TB up), and the lifted code adds a constant to every
address. The drive32 lift takes the fast register model
(`RECOMP_LOCAL_REGS`, indirect-call caches, the x87 ring) redalert2-recomp's
native hosts use.

## The installer

recomp-launcher, as on Windows (`launcher/launcher.json`): the player opens
`GTA-Recomp-Installer.app`, chooses the folder holding Rockstar's freeware
`GTAINSTALLER.zip` (or its `data1.cab`, or an installed copy) and **Build**;
then **Play**. With GTA2's `GTA2.exe` in that folder too (or a folder inside
it), GTA2 is built as well. The app is not signed: the first time, open it
with right-click > Open (or Privacy & Security > Open Anyway). It runs
`setup.sh`, which is also the way by hand:

```
./setup.sh --game-dir ~/Downloads/GTA                  # GTA1, and GTA2 if its GTA2.exe is there
./setup.sh --game-dir ~/Downloads/GTA --targets gta2   # GTA2 required: stop if it is not found
```

It needs Xcode's command line tools and Homebrew, and installs CMake, Ninja,
SDL2, SDL2_ttf, ffmpeg and uv with brew (asking first, unless `--yes`), and
capstone and pefile in a `.venv`. Then it extracts, lifts, patches, builds,
and leaves `Grand Theft Auto (recomp).command` and `GTA2 (recomp).command`
here. Finished steps are skipped (`--force` redoes them); the log is
`setup.log`. GTA2's installer is opened by `tools/extract_gta2.py`.

The installer fetches pcrecomp at the commit pinned in `launcher.json`:
`1f2ec771184a0efee103cdc60a69d6eed1f970c1`. GTA2's build-local presentation
extension checks the SHA256 of the audited `screen.c`, `d3d_metal.m` and
`ddraw.c` and applies a small patch to each copy in the build directory
(`src/macos/hle-patches`). The checkout and GTA1's sources are not modified.
An unknown version stops configuration and needs review before updating the
patches (`cmake/Gta2Hle.cmake`). This uses the system `patch` tool.

## Building

Prerequisites: Xcode's command line tools, Homebrew's `cmake ninja pkgconf
sdl2 sdl2_ttf ffmpeg` (ffmpeg plays GTA2's Bink movies; `CMAKE_ARGS=-DWITH_FFMPEG=OFF`
builds without them), Python 3 with `capstone` and `pefile`, a pcrecomp checkout
beside this repository, and your own copy of the game (the folder holding
`WINO` and `GTADATA`).

```
python3 tools/lift.py "<game>/WINO/Grand Theft Auto.exe"
python3 tools/patch_gen.py
./build-macos.sh
```

`game` (a folder or link to the game's install root) is the default place
the host looks, beside where it was invoked and beside the binary.

## Playing

```
build-macos/bin/gta1 --run                 # a window; F11 fullscreen
build-macos/bin/gta1 --run --fullscreen    # borderless
```

| | |
|---|---|
| `--res WxH` | the in-game resolution, any size from 640x480 to 8192x4096: 5K, 32:9 (the front end is always 640x480) |
| `--view 75` | zoom out: percent of the original camera scale |
| `--scale crt`, `--fullscreen` | the presenter's starting state |
| `--join 192.168.1.20` | where a network game's host is |
| `--port 2350` | where a network game's host listens |
| `--classic` | the original 640x480, no remaster |
| `--pacing frame` | how frames reach the screen: `frame` (the default) on the game's frame boundary, `even` at the flip, `all` every write |
| `--game DIR` | the game's install root, the folder with `WINO` and `GTADATA` (default `./game`) |
| `--preset enhanced` | the picture: `classic` (the original, the default), `enhanced` or `remastered` |
| `--aa smaa` | anti-aliasing: `fxaa` on the frame, `smaa` on the city alone with the HUD kept (`off` by default) |
| `--bloom 0.5` | bloom from the city's bright parts, 0..2 (F10's Bloom; by default the picture's: Remastered 0.5, none in the others) |
| `--gamma 1.4` | the picture's gamma, 0.5..3.0 (F10's Gamma; `1`: the original) |
| `--hud auto` | the HUD enlarged in whole pixels: `auto` as large as at 640x480, or `2`, `3`, `4` (F10's HUD size; `original`: as drawn) |
| `--hud-filter smooth` | the HUD enlarged by Scale2x and Scale3x instead of whole pixels (F10's HUD filter; `sharp`: whole pixels) |
| `--hud-text hd` | the HUD's and the menus' letters drawn anew from a font, sharp at any size (F10's HUD text; `original`: the game's) |
| `--fps 60` | frames drawn between the city's 23.3 steps: `60` or `120` (`30`: the original) |
| `--gpu-city` | the city drawn on the GPU in place of the game's fills, the same to the pixel (F10's City renderer; off: the original) |
| `--filter smooth` | with `--gpu-city`, the textures smoothed (F10's Texture filtering; `off`: the game's texels) |
| `--dump-tiles DIR` | with `--gpu-city`, each block tile and sprite the city draws written once as a PNG, named by what it holds |
| `--hd DIR` | with `--gpu-city`, PNGs of those names (an upscale, say) drawn in place of them |
| `--scaler lanczos` | the frame resampled on the GPU to the size it is shown at: `lanczos`, or `metalfx` when enlarging (`off`: the scaling above) |
| `--lut FILE.cube`, `--lut-strength 0.8` | a 3D colour LUT over the picture |

GTA1's picture effects (`src/macos/gta1_present.m`) are GTA2's presenter on
the finished frame: the sharpen, contrast, saturation, vibrance and vignette
of the presets, FXAA, the LUT and the scaler, which take the whole frame. SMAA
and bloom take the city alone. `sub_00430D40` draws a frame into the page the
row table points at: the city (`sub_004389F0`), then the HUD over it
(`sub_00483390`: the score, the arrow, the pager). Found by filling the page
with a sentinel colour and watching each call paint over it. A hook at the top
of `sub_00483390` (`tools/patch_gen.py`; the Windows host's does nothing)
copies the city out while SMAA or bloom is on. When that page is the frame
shown, the city is anti-aliased and its bright parts taken. The frame is then
composed again: the frame's own pixel where it differs from the city (the
HUD), the processed city elsewhere. HD textures take the GPU renderer
(`--gpu-city`, below). With all of the effects off (Classic, the default)
screen.c presents as it always has. With
one on, each new frame is uploaded to a Metal texture (565 as B5G6R5, the
8-bit front end through its palette) and drawn into SDL's target. In tests
that path, forced with no effect (`GTA1_PRESENT_GPU=1`,
`GTA1_PRESENT_CHECK=1`), drew 35 frames identical to screen.c's conversion:
the 8-bit and 16-bit front end at 640x480 and the city at 1920x1080. Composed
from the city with no effect (`GTA1_PRESENT_SPLIT=1` as well), 24 city frames
at 1920x1080 were identical too: each copy matched the page shown, and the HUD
came back exactly. With Remastered (bloom 0.5) and SMAA, or Remastered with
FXAA and Lanczos, the city ran at Classic's 22-24 frames a second and worst
gap (about 50 ms), and the score and multipliers keep their hard pixels. `GTA1_PRESENT_SHOTS=DIR`
writes the drawn frames as PPMs.

At `--fps 60` or `120` (`src/macos/gta1_fps.c`), the city's logic still runs
its 23.3 steps a second, each with the game's own draw, exactly as before.
While the frame limiter waits for the next step, frames of the host's own are
drawn with the game's draw (`sub_00430D40`). They show the world between the
last two steps, so the picture is a step behind the logic:

- **The camera:** the player's view record, `0x74F160` + `0x1BC` per player
  (height `+0x18`, position `+0x1C`/`+0x20`, 64 units a block).
- **Each object as it is drawn:** the argument of `sub_0047C050` and the
  object attached at `+0x50`, with x, y, z in 16.16 and the angle at `+0x18`,
  1024 a turn.
- **The positions** are those the game's own draw drew, blended. A jump of
  four blocks or more is not blended.

Each such frame is a transaction. `.data` (`0x4AB000`-`0x791000`, the
globals and the object pools) is copied before it and put back after it, all
but the 70 Hz timer's count, which another thread keeps, and the table of the
game's cache of turned tiles. A test drew such a
frame inside the game's own frame and then that frame again. 59 times out of
59, the frame and every word of `.data` came out as they had without it.
`GTA1_FPS_CHECK=1` compares `.data` after every frame of ours: no differences
in any run, at 60 and 120, with and without Remastered and SMAA. These frames
need the GPU presenter: they are shown from the drawing page.

**The broken ground.** The ground could be drawn as noise: a tile's pixels in
another tile's colours. The game keeps turned tiles in a cache of 8
(`sub_00497DFC`). The table of which tile is where is in `.data`
(`0x78C114`, `0x78C120`-`0x78C724`, nodes at `0x78C740`); their pixels are
not. A frame of ours turned tiles into the cache, the table was then put back
alone, and it named tiles that were no longer there. The table is now left as
the frame left it. `GTA1_FPS_CHECK=1` compares each cached tile with the tile
it stands for: 5 of the 8 wrong within seconds before, none after, at 60 and
120. Outside `.data`, the stack and the page, a frame of ours wrote only to
that cache's cells (the rest of the game's memory compared, 130 frames).

**The pace.** A frame of ours could still be on its way to the screen when
the next step was due. The time lost was dropped with the timer's count, so
the game ran slow at 60, and the blend went by when each step came to be
drawn, so the camera moved unevenly. The time lost is now taken from the next
wait (two ticks at most; a longer stop is not made up, as in the original).
The blend goes by an even clock of steps, a tick of the timer (14 ms) further
behind, so that the step it blends to is there, and by the frames' own times
smoothed, the screen's being even and the start of a draw not. Measured on
one route with Remastered and SMAA: 22.3 steps a second at 1080p and 22.2 at
4K before, 23.3 at both after (23.1 to 23.3 at 30, without frames of ours).
The picture was off a steady motion by 7.0 ms (1080p) and 6.8 ms (4K) a frame
shown before; at 4K it is by 0.8 to 1.2 ms now, over three runs (the even
clock of steps alone: 2.5).

A frame asked for a little late, to follow the screen's rate, was tried and
is not done: it held the city at 42 frames a second where 60 were shown.

**40 minutes** at 4K with every option on and the HD letters, 5 of them in
the menus: no fault, no wrong tile, `.data` and the HUD's letters as drawn in
every check, leaks at 427 blocks at all eight readings, the footprint
1148-1237 MB, 23.05 steps a second. The frame rate was 44 on average, in
spells of 40 and of 57. At the same settings in short runs that day, the
build before the pace's change showed 59.1, 59.6 and 59.8, and 40.0 once; with
it, 43.1, 57.4 and 58.2, then 40.0, 47.3, 57.8 and 59.5, then 56.5, 58.6 and
59.5 and, last, 58.8, 59.7 and 59.9. What brings the spells of 40 is not
known. They come with both builds, but more were seen with the new one, so it
is not cleared of them.

- **Measured at 60:** 720p, and 1080p with Remastered and SMAA, showed 59-60
  frames a second over 22 steps.
- **The drawing cost:** 3.0 ms at 720p, 6.8 ms at 1080p and about 28 ms at 4K
  (the software rasteriser), so 4K cannot keep 60.
- **At 120:** the screen held it to 60 here, the Mac being on battery
  (presenting waited 11.9 ms a frame for the display). Drawing took 3.5 ms.

### GTA1's renderer, mapped (the groundwork for drawing it on the GPU)

What GTA1 draws, read off the lift and checked by outlining one city frame's
primitives over the frame itself. Nothing below changes the game; it is what
a GPU renderer for GTA1 (HD tiles and sprites, filtering, light) would take
over.

- **The frame:** `sub_00430D40` draws the city (`sub_004389F0`, layer by
  layer), then the HUD over it (`sub_00483390`). Only nine functions under the
  city write pixels (`sub_004994B9`..`sub_0049B778`, one per fill mode),
  through the frame's row table.
- **Block faces:** `sub_00497035(flags, tile, x0, x1, x2, x3, y0, y1)` draws a
  trapezoid with horizontal parallel edges, `x0`-`x1` at `y0` and `x2`-`x3`
  at `y1`. One block at 720p is 136 pixels square. `sub_00497332` takes the
  same shape for the walls; its flags add the shading (`0x4000`, `0x8000`,
  `0xC000`), and `0x200000` most likely marks the walls whose parallel edges
  are vertical. A city frame at 720p drew some 140 of them.
- **Sprites:** `sub_0049787C(flags, x0..x3, y0..y3, width, height)` draws a
  rotated quad, used for cars, pedestrians and trees. The outlines fell exactly
  on them.
- **Free quads:** `sub_00497710(flags, tile, x0..x3, y0..y3, u0..u3,
  v0..v3)`; `u3 < 0` makes it a triangle. None in that frame.
- **Tiles:** `sub_00497DFC(tile, flags)` finds a tile's texels. Pages are
  256x256 of 8-bit palette indices, 16 tiles of 64x64 each, at `[0x78C110]`
  plus `(tile >> 4) << 16`, and the tile at `((tile & 3) * 64, ((tile >> 2) &
  3) * 64)` in it. Shaded tiles go through a cache of converted copies
  (`0x78C120`, an LRU list at `0x78C720`/`0x78C114`), the cache whose
  bookkeeping the 60 FPS transaction leaves as the game's own draw left it.
- **Polygons:** `sub_00496CF0` walks a polygon's edges from its top vertex
  (`sub_00499FD2`). The polygon record is at `[0x78E8C0]`, its vertex count at
  `+6` and its vertices (x, y as words) from `+0x10`.

- **Faces at 16 bits, modelled exactly:** `sub_00497035`'s flags `0xC000`,
  `0x8000` and `0x4000` turn the tile (with `0x400000` mirroring u and
  `0x200000` swapping the vertex order). `[0x504CB8]` picks the fill: 32 bits
  a pixel, `sub_0049A78C`, else `sub_0049B328`.
  - **The fill:** the edges are 16.16 accumulators from half a pixel, and the
    texture is affine. v steps by a reciprocal of the rows (`0x788100`), and u
    by the span's (through `ror` and `adc`, with their carries).
  - **The colour:** the texel at `(v << 8) | u` in the tile's 64 KB page. Its
    colour is the 16-bit word at the colour table `[0x78C10C]` with the texel
    as the second byte. That table is the tile's CLUT: the style's CLUTs sit
    64 to a 64 KB block, interleaved 4 bytes apart, so the low byte picks
    the CLUT within its block (`sub_004385B0`: a virtual palette through the
    index at `[0x77552C]`, the CLUTs from `[0x7750CC]`). The code and the file
    names below call it the shade byte; it names a CLUT. Flag
    `0x80` leaves texel 0 out.
  - **The model:** `src/macos/gta1_raster.c` is that fill, instruction for
    instruction. `GTA1_RASTER_CHECK=1` runs it beside the original at the top
    of `sub_0049B328` and compares every pixel the fill could touch: 10000
    faces and 13.7 million pixels in the city at 720p, none different. This is
    what a GPU renderer has to reproduce.

- **Walls, modelled exactly:** `sub_0049B778` is the same fill turned a
  quarter: columns, each one's top and bottom stepped along, u down the column.
- **Polygons (the sprites), modelled exactly:** `sub_00496CF0` walks two edge
  chains down from the top vertex (`sub_00498800` starts them,
  `sub_00498540` and `sub_004986A9` take the next edge), each with x, u and v
  in 16.16. A row's u and v steps are its ends' difference over its width
  (`idiv`). At 16 bits, kind 2 (sprites and free quads) goes to
  `sub_004994B9`, texel 0 left out. Kinds 6 and 0x42 go to `sub_00499B39`,
  which blends each texel's colour over the pixel under it through the
  64 KB table at `[0x78C108]`, channel by channel. The original's quirks are
  kept:
  - the right edge starts half a pixel in, the left edge does not, and a later
    right edge starts at `0x7FFF`;
  - u and v carry on from the edge before;
  - the blend reads its accumulators unaligned, so half of each comes from a
    word beside it that is never written.
- **Spans:** each model gives its fill as rows (or columns). Each pixel of a
  row follows from a closed form, the fill's `add`/`adc` pairs summed: the
  carries after k steps are the high half of `a0 + k * a`. So every pixel can
  be found on its own, which is what a GPU needs. The check expands the spans
  by that formula.
- **The check:** in the city at 720p, 355000 fills (about 30000 of them
  walls, 24000 polygons and 1900 of those blended) and 2.1 billion pixels came
  out the same as the game's, none different. The check compares only each
  shape's box, so the game keeps its 23 frames a second while it runs.

### GTA1's city on the GPU

`src/macos/gta1_gpu.m` draws a city frame on the GPU from those spans, in the
order the game draws them, as one instanced draw.
- **The target:** each span is a quad, and each fragment finds its texel and
  colour by the closed form. The target is R16Uint, so it holds the frame's
  16-bit words exactly.
- **Blended spans:** these read the pixel under them where they are drawn.
  Apple GPUs keep overlapping fragments in the order drawn.
- **Memory:** the texels and the shade and blend tables are the game's memory,
  copied per frame by the 64 KB blocks the spans use (`mach_vm_read`, so a
  block the game only partly has is read by its pages).
- **When the game writes texels mid-frame:** it does so in two places, and
  each takes a fresh copy for the spans after it:
  - the cache of turned tiles: `sub_0049B044` copies a tile into it, and its
    top marks the blocks written;
  - the sprites' pages, which are made up as the sprites are drawn: each
    polygon compares its page with the copy.

**`--gpu-city`** (or `GTA1_GPU=1`, or F10's City renderer, remembered in
the ini), off by default, makes the GPU draw the city in place of the game's
fills. A change takes effect at the next city frame, never inside one.
- **How:** each fill's spans are taken and the fill is skipped. Where the HUD
  goes over the city they are drawn into the frame itself. They are also
  drawn before any fill no model covers, so that fill keeps its order.
- **No copies:** the frame's page is wrapped as a Metal buffer without a copy
  (unified memory), so the GPU draws straight into the memory the game then
  draws its HUD into and shows. The wraps are dropped whenever the city has
  not been drawn for half a second, since a mode is only set from the front
  end and a new page may lie at the old address.
- **Everything after the city is unchanged:** the HUD, the effects and 60/120
  FPS.
- **At 4K and `--fps 60` in the city:** the software fills managed 20 frames a
  second, at 23 to 27 ms drawing each. On the GPU it was 60 a second, at about
  5 ms drawing each.
- **Exact:** two runs replayed by frame, one in software and one on the GPU,
  showed the same 212 frames, until the game itself went its own way (time and
  audio, as above).
- **Memory:** `leaks` stayed at its usual count at 1080p, footprint flat.

`GTA1_GPU_CHECK=1` draws each city frame there as well, beside the game's
fills, from the frame as it was before the city went in. It compares the result with the game's frame
just before the HUD goes over it. In the city at 720p, 2300 frames (17.4
million spans) were the same as the game's to the pixel, at about 1.5 ms a
frame on the GPU. The game still shows its own frame.

**Texture filtering** (`--filter smooth`, or F10's Texture filtering; only
with the GPU renderer, off by default) smooths the textures the GPU draws.
- **What changes:** only a fragment's colour. Which pixels are drawn stays
  the game's: the nearest texel still decides, so texel 0 still leaves a pixel
  out, and the sprites' outlines and the blend are as before.
- **How:** the colour comes from the four texels round the sample point.
  The fractions of u and v are the high halves of the same accumulators the
  spans carry. Each texel goes through the shade table and the four are mixed
  in RGB, leaving out transparent texels.
- **At the edges:** a block's tile repeats over its 64 x 64, and a sprite's
  texels stop at its rectangle in the page, so nothing of a neighbour in the
  page bleeds in.
- **Cost:** at 4K and 60 frames a second, 4.0 ms a frame on the GPU (3.2
  without), still 60 shown.
- **The checks are unchanged:** `GTA1_GPU_CHECK` compares the game's texels
  always, and with the filter asked for it still found every pixel the same.

**HD tiles and sprites** (`src/macos/gta1_hd.m`, with the GPU renderer) put a
block face's or wall's 64 x 64 tile, and a sprite, in the hands of the
player. No tile ships with
this; they are made from the player's own copy of the game.
- **Naming:** a tile is known by what it holds. Its eight orientations are
  hashed and the smallest names it, so it has one name however the game turns
  or mirrors it. The orientation it was drawn in says how to turn the HD tile
  back.
- **`--dump-tiles DIR`:** writes each tile the city draws, once, as
  `gta1-tile-HHHHHHHHHHHHHHHH-SS.png`. That is its texels in the named
  orientation, through the shade table at the shade `SS` it was first drawn
  with. A minute of driving gave 93.
- **`--hd DIR`:** draws PNGs of those names, any size (held at 256 x 256,
  sampled linearly), in place of the tiles.
- **Colouring:** an HD tile takes the colours the game gives the tile. Each
  pixel's colour is scaled, channel by channel, by its texel's colour in the
  CLUT drawn now over that texel's colour in CLUT byte `SS`: a face at
  another light level, a remapped car, a recoloured tile.
- **Which pixels are drawn** stays the game's. The texel decides, texel 0
  included.
- **The check:** a pack of the dump enlarged 4x, nearest, drew a frame where
  95.6% of the pixels came out the same as the software's or within 16 of
  them. The rest lie along texel edges and tile seams, where the HD tile is
  sampled between texels. No tile came out turned or out of place.
- **Sprites** (cars, people, and the blended ones) are named the same way, by
  the hash of their rectangle in the page and its size, at each polygon,
  since those pages are made up as the sprites are drawn.
  - They are never turned: the game turns a sprite by its corners, not its
    texels.
  - The dump writes them as `gta1-sprite-HHHHHHHHHHHHHHHH-SS.png`, texel 0
    transparent.
  - HD ones are held premultiplied, so the clear texels round a sprite add
    nothing to its edge.
  - A damaged car holds other texels, so it has another name and is drawn as
    the game's.
- **The check with sprites:** a minute of driving dumped 69 tiles and 64
  sprites. With the sprites in the 4x pack too, the car and the player came
  out in place and the right way round. Only texel edges inside them differ.
- **Cost:** at 4K and `--fps 60`, with HD tiles and sprites, 57 to 60 frames a
  second shown, 4 to 5.5 ms a frame on the GPU. `leaks` stayed at its usual
  count, the footprint flat.

**GTA1's lighting, looked at.** `GTA1_GPU_SHADEVIS=1` (tests, with the GPU
renderer) draws each pixel as its face's CLUT byte in grey. With the style's
CLUTs read out of memory and the CLUTs each fill used counted (a minute and a
half of driving in the first city), it shows that GTA1's city has no lighting
gradient to smooth:
- **Light comes as a CLUT, one a face.** Some tiles have four CLUTs, one for
  each light level: the same colours scaled by 1, 0.49, 0.84 and 0.70. The
  first city has 72 such groups; a fifth of the faces' spans use them. A
  face takes one of the four, so its light is flat across it.
- **The rest is painted.** The other tiles have one CLUT. A building's darker
  side, the shadows beside it on the ground and their diagonal edges are in
  the texels.

Blending light across faces would carry a wall's light onto its roof and the
ground, as lighting the game does not have. So it is not done.

**A 40-minute run with everything on.** 4K, `--gpu-city --fps 60 --preset
remastered --aa smaa --hud auto --filter smooth`, driving round the first
city by a key script: no fault; `leaks` every five minutes counted 426
blocks (20 KB) each time, the count of a run with none of these, and the
footprint stayed at 1066-1068 MB. The frame rate was 58-60 throughout but for
the start and the moments `leaks` held the process to read it.

**Anisotropic filtering and mipmaps, looked at.** They help only where a
texture is drawn smaller than it is. Measured over each span's step in the
texture (the GPU renderer's spans, a minute of driving each): at 1080p and
the original view 0.04% of the city's pixels step more than one texel, none
more than two; at 4K zoomed out to 45%, 0.16% and none; at 720p zoomed out
to 45%, 14% more than one and 1.1% more than two. Smooth filtering's four
texels cover a step of up to two, so mipmaps or anisotropic taps would
change about 1% of the pixels in the smallest window at the furthest view,
and nothing at the remaster's usual sizes. They are not added.

**Better shadows, looked at.** GTA1's shadows are painted: the dark bands
beside the buildings are darker variants of the ground's tiles, edge and all
(the GPU's city matches the game's fills there too), and the cars and people
have none. No fill blends a shadow (with blended polygons marked, a drive
through the first city at 5120x1440 showed none), so there is no shadow to
soften the way GTA2's sprites' shadows are. Adding shadows would be lighting
the game does not have; it is not done.

**Bloom on the city's lights, looked at.** The city is in daylight and the
style marks no texel as a light. In the 72 groups, no texel keeps its
brightness in the darker levels, as a lit window or a sign would. A key by
colour instead (bright and saturated, on captured 1080p frames) picked the
yellow road lines and the arrows, but also the buildings' trim, the phone
boxes and cars, and missed the red and green "BAR" sign. So there is no
bloom on lights alone. The world's bloom stays as it was (the Remastered
preset, on the city without the HUD).

**F10's Bloom** sets that bloom apart from the Picture: the picture's (on in
Remastered, at 0.5; the default), Off, Soft (0.25), Medium (0.5) or Strong
(1.0), over the same threshold, 0.75 on the brightest channel. It is
remembered in `gta-macos.ini` as `[present] bloom=` with the item's name, or
as a number when `--bloom` gave one no item has; `--bloom` wins over the ini,
as the other options do. Checked:
- **The ini and the command line:** `strong` drew at 1.00 with Classic, `off`
  at 0 with Remastered, a number (0.35) as itself, `--bloom 0.7` over `soft`
  at 0.70; Remastered with no key at 0.50, and nothing set left Classic's
  presenter off.
- **The menu:** a test built from `gta_menu.c` with the host stubbed (ASan
  and UBSan) chose each item, read the ini back, and refused `bloom=9`.
- **Memory:** with Strong and the GPU renderer, `leaks` counted the same 287
  blocks (13 KB, none growing) as without bloom.

**F10's HUD size** (`--hud`). GTA1 draws its HUD one pixel per pixel, so at
4K the score, the pager and its messages are a quarter of their size at
640x480. With the HUD enlarged, the frame is composed again from the city
kept before the HUD (as for SMAA and bloom), and the HUD is put back larger:
- **The HUD's pixels** are where the frame differs from the city. They are
  grouped into elements by 8x8 cells, cells up to two apart across and one
  apart down making one element, so a line of text is one.
- **Each element is enlarged from the edge it lies at**, within 32 pixels of
  it: the score from the top right, the pager and its messages from the
  bottom left, the zone's name from the top. One at no edge (the arrow by the
  player) is enlarged about its own centre. Each is kept on the screen.
- **In whole pixels, nearest,** so the game's lettering keeps its hard edges.
  `auto` is the scale the 640x480 frame had: 2 at 1080p, 3 at 1440p, 4 at 4K.
  An element too wide or too tall for it is enlarged as far as it fits (a
  message as long as the screen at 1080p stays as drawn; at 4K it is doubled).
- **Under the HUD's old place** the city shows as it was drawn before the HUD.
  Up to 64 elements are enlarged; any past them stay as drawn.
- **Nothing in the game changes:** the HUD is drawn as before; only the
  picture is composed again. `original` leaves the presenter as it was.

Checked:
- **To the pixel:** a reference in Python composed ten frames again from the
  frame and its city (1080p at 2x, 4K at 4x, with the zone's name, the score,
  the arrow, the pager and a message), and the GPU's picture was the same in
  every pixel.
- **The cost:** at 4K and 60 FPS with Remastered, SMAA and the GPU renderer,
  60 frames a second either way; 11.1 ms a frame presenting without it, 11.5
  with it.
- **Memory:** `leaks` counted the same 426 blocks with it and without it at
  60 FPS, none growing. The footprint, flat, is that of the city kept apart
  (about 170 MB more at 1080p, as with SMAA or bloom).
- **The menu:** the test of `gta_menu.c` chose each size and read it back.

**F10's HUD filter** (`--hud-filter smooth`): the HUD enlarged with the
pixel-art scalers instead of whole pixels, so its letters' diagonals are
filled in and their curves rounded while every edge stays hard. Scale2x
(EPX) at 2, Scale3x (AdvanceMAME) at 3, Scale2x twice at 4; at other scales
whole pixels. What is not the HUD's is one more colour to them, so a letter's
outline is smoothed against the city too. Where each output pixel comes
from is worked out in integers: (2a(s - 1) + 2(p - shift) + 1) / 2s for the
source pixel and the remainder for the part of it, a being the anchor.
Checked against a reference in Python: 2x, 3x and 4x smooth and 2x sharp,
three frames each (1080p, 1440p, 4K), the same in every pixel.

**F10's HUD text** (`--hud-text hd`): the HUD's letters (the area's name, the
score, the multiplier and lives, the pager's messages) drawn anew from a
font, so that they stay sharp at any HUD size, in the style of the game's own:
rounded and bold, with the dark outline and the colour running down each
letter as the game's have. `src/macos/gta1_text.m` hooks the game's two glyph
blitters (`sub_00489683`, and `sub_004896D8` for a glyph clipped at the
sides; `tools/patch_gen.py`). Each glyph they draw is recorded: where it lands,
its texels, the colour table it is drawn through, the pixels it covers, and
its character. The character comes from the current font's first code. The
number fonts begin at 0 (0-9, then x), and the codes past 0x7F are
Windows-1252. The presenter puts the covered pixels back in the uploaded
frame, the last glyph drawn first, so the HUD is laid out and enlarged
without them. It then draws each letter into its glyph's cell, at the
element's scale, after the HUD.

A letter is made once for each set of texels and colours, and kept (1024 at
most, begun again when three quarters full). It is drawn with Core Text at
8 times the glyph's size, in one of three faces that come with macOS, so
nothing is shipped: Arial Rounded MT Bold, Krungthep (square, as the menus'
letters are) and Verdana Bold. Each of the game's fonts takes the face whose
letters cover its own best. This is measured the first time the font is
seen: each of its letters and digits is drawn in each face, fitted to the
glyph's box, and the texels both fill are counted against those either fills.
In the first city and the menus:

- The area's name and the pager take Arial Rounded (0.77, against 0.59 and
  0.71).
- The multiplier and the lives take Verdana Bold (0.69, against 0.58 and
  0.61).
- The menus' three fonts and the score's take Krungthep (0.63 to 0.70,
  against 0.51 to 0.68 for the others). For the main menu's large font Arial
  Rounded is within 0.004. Krungthep's O stands in for its slashed zero.

A glyph's texels are split into the letter and the dark ones by Otsu's
threshold on their luminance. A font's dark ones are an outline a texel round
its letters or a shadow right and down of them, whichever they fit best over
all its letters and digits (the HUD's four fonts an outline, fitting
exactly; the menus' three a shadow, 0.81 to 0.89), and each letter is drawn
with that. The shape is fitted to the box the letter's texels fill: as tall
as it, and as wide within 0.8 to 1.25 times that scale. It is then filled row
by row with the colours of the letter's own rows, so it keeps the game's
gradient. A glyph with no shape in the face is left as the game drew it.

**The menus** (640x480, 16-bit) draw their text with two other blitters,
`sub_004898AC` and its clipped twin `sub_00489904`. They draw into the
menus' own page, an MGL memory DC's surface (`[0x511904]`) copied whole to
the frame, and colour each texel from a 16-bit table at `[0x51156C]`. Their
glyphs are recorded in a list of their own and taken with each 16-bit frame
not composed from a city. A glyph still in the frame as it was drawn keeps
its place; one drawn over since is left as the game drew it. The presenter
puts back the pixels each glyph changed, the last drawn first, and enlarges
the frame as screen.c would first enlarge it:

- sharp, crt, nearest and integer: whole pixels, to the whole multiple
  their prescale takes;
- smooth: bilinear, to the size shown (at most 6 times).

It draws the letters over that and hands it on to screen.c's scaling. The
picture's effects, sharpening and FXAA among them, are applied to the frame
at its own size before it is enlarged, as without HD text, and to the letters
at theirs. Two things differ from the menus without HD text: the blurred bars
beside the picture are made from the enlarged frame, and a window more than
6 times 640x480 is enlarged by 6 first. The scaler (Lanczos, MetalFX) leaves
the menus' letters as the game drew them, as do the 8-bit front end's
blitters, which are not hooked.

Checked:

- **Placement:** with `GTA1_TEXT_CHECK=1`, each recorded glyph's texels,
  through its colour table, are compared with the frame (pixels drawn over by
  a later glyph are skipped). No pixel differed in about 3800 frames at 1080p
  (the quit prompt included) or in a run at 4K. So the recording is the
  glyph the game drew, and what is put back is what lay under it.
- **The cost:** at 4K and 60 FPS with Remastered, SMAA, the HUD at auto and
  smooth, 60 frames a second either way: 3.2 to 3.4 ms drawn a frame with
  it, 3.1 to 3.8 without.
- **Memory:** `leaks` counted the same 427 blocks (20176 bytes) with it and
  without it, none growing over two minutes. Through the menus into the
  city, 426 blocks with it and 427 without, flat; the menus' enlarged frames
  are let go when the city starts.
- **The menus:** over about 1300 menu frames (the main menu, the player and
  the map screens), every glyph taken was in the frame as drawn, but for the
  frame where the city starts loading, which was left as drawn.
  `GTA1_PRESENT_CHECK=1` also compares the enlarged menu with the frame as it
  is drawn without HD text, effects and all, and then enlarged, outside the
  letters' cells (grown by 2 pixels, 9 with FXAA). 108 menu frames at
  1920x1440 and 2274x1706 had no pixel differing (at most 1 level in smooth):
  sharp alone and with Remastered and gamma 1.4, nearest with FXAA, integer
  with Enhanced, crt with Remastered and FXAA, smooth with Remastered. The
  same check found 70% of those pixels differing with Remastered when the
  effects were applied to the enlarged menu, and 91% with FXAA. What screen.c
  does after it is its own code, read and not captured.

**Any resolution** (`--res`, F10's Resolution, which now lists 3840x1080,
5120x1440 and 5120x2880 too). GTA1 knows the modes of eight records in its
SciTech MGL tables, made the widescreen sizes 1280x720 to 3840x2160
(`src/macos/gta_hooks.c`). A size not among them takes, for that run, the
place of the record nearest it in shape and then in area (5K that of
3840x2160, 5120x1440 that of 3440x1440). DirectDraw has to list it as well, or
MGL matches the modes wrongly and the game faults as the city starts (it did,
at 3840x1080): GTA1 now takes win32hle's ddraw.c with `ddraw-gta2.patch`,
whose extra mode lists it. Its lock, unlock and fill hooks stay unset for
GTA1, as without the patch. The mode table's width limit
(`tools/patch_gen.py`, 0x0041541E) is 8192; the height is the row table's
4096. Checked: 3840x1080, 5120x1440 and 5120x2880 reach the city and play;
with `GTA1_GPU_CHECK=1` over 400 city frames at each of the last two, the
GPU's city matched the game's fills in every pixel. With `--gpu-city` and
`--fps 60`, 5120x1440 shows 60 frames a second and 5K 57.5 (7 ms drawn a
frame).

**Progress saves.** GTA1 keeps a player's progress in
`GTADATA\PLAYER_A.DAT`. Writes under the game's drive land in the overlay
(`macos-overlay/` beside the game folder), so the game folder stays as
installed, and the overlay's copy is the one read from then on. Checked with
`HLE_FILETRACE=1`: a game played and quit (the results screen, the high
scores, the menu) opened the file for writing into the overlay, which then
differed from the installed one; the next run opened the overlay's copy.

**F10's Gamma** (`--gamma 0.5..3.0`). GTA1 has no gamma setting of its own.
The presenter draws every frame through a display table per channel (the one
GTA2's own gamma ramp fills); for GTA1 it is `255 * (v / 255) ^ (1 / gamma)`
on each channel as screen.c would show it, the front end included. F10 offers
1.0 (the original), 1.2, 1.4, 1.6 and 0.8; `--gamma` takes any value in the
range and is remembered as a number. At 1.0 the presenter stays as it was.
Checked with `GTA1_PRESENT_CHECK=1`, which now passes the expected pixels
through the same table: at 1.4, 30 frames (the 8-bit and 16-bit front end at
640x480, the city at 1080p) came out as screen.c's frame through the table in
every pixel; at 1.0, 23 frames identical to screen.c's.

`tests/gta_menu_test.c` (CTest `gta_menu_picture_items`, with
`-DGTA2_BUILD_TESTS=ON`) chooses each of F10's Bloom, HUD size, HUD filter, HUD text and Gamma items
as the popup would, with the host stubbed, and reads each back from the ini;
values out of range in the ini are refused.

In the game: F10 settings (fn+F10, or Cmd+M on a Mac keyboard), F11
fullscreen, F12 scaling; F10's Picture, Anti-aliasing, Resampling, Frame rate, City renderer,
Texture filtering, Bloom, HUD size, HUD filter, HUD text and Gamma take effect at once. The settings are remembered in `gta-macos.ini`
beside the program. A controller maps to the game's keys: the stick and
dpad steer, A is the vehicle, B attacks, X brakes, Y is special, the
shoulders change weapon, Start is Esc.

Frame pacing: the city runs at 23.3 frames a second and the front end at
~27, by the game's own design. Two limiters stack: `Sleep(35 - elapsed)`
from `_ftime` each frame (28.6 at most), and in the city a spin until a
70 Hz Miles timer has ticked three times (70 / 3 = 23.3). The host's timer
keeps time in microseconds; rounded up to whole milliseconds it ran at
66.7 Hz and the whole game 5% slow.

MGL flips by page: `Flip(page 1)`, then -- having drawn the next frame
straight into the front -- `Flip(page 0)`, the primary, which is already
showing. win32hle's Flip ignored the target and swapped every time, so
every other frame the page from two frames before came back on screen:
the picture stepping back and forth, the camera seeming slow and
flickering (frames captured from the game's memory went A, X, A, Y, A...).
Flip honours its target now. And in the city the host sleeps through the
limiter's spin (a core's worth of CPU) and presents the finished frame the
moment it ends -- complete, on the game's clock (`--pacing frame`, the
default; `even` presents at the flip or the next pump, `all` every write).
On a 60 Hz display a 23.3 fps frame lasts two or three refreshes, five or
six at 120 Hz -- the 1997 game's own cadence.

An overlay folder (`macos-overlay`, beside the game folder, written by the
host if there is none) answers the two file probes the game makes that the
host itself satisfies: MGL will not touch DirectDraw until it finds
`C:\WINDOWS\SYSTEM32\ddraw.dll`, which win32hle answers itself -- the stub
file is never read, only found.

## What is the same, what is this host's

| | Windows host | this host |
|---|---|---|
| Lifted C, remaster hooks, hi-res, widescreen | same | same |
| Presenter | Direct3D 11 | SDL2 (win32hle's screen.c) |
| Input | Win32 messages | the same messages, from SDL2 |
| Controller | XInput | SDL2 gamepad mapped to the keys |
| Sound | waveOut mixer | the same mixer on SDL2 audio |
| Cutscenes | Smacker shim | the same shim (skipped) |
| Network | DirectPlay over TCP | the same star, BSD sockets |
| Settings | F10, an INI | F10, `gta-macos.ini` |

Known gaps: the quit path can fault in MGL's teardown after the game has
already exited (exit code 3, cosmetic); a network game against a Windows
player is untried; GTA: London is not lifted here yet.

## GTA2

For the measured baseline, known fidelity issues, comparison with GTA2
Recompiled and the Metal remaster acceptance criteria, see
[the GTA2 remaster audit](gta2-remaster-audit.md). Resolution support and a
successful build alone do not establish visual or gameplay parity.

The freeware `gta2.exe` (1999) runs on the same host: its own lift
(`src/recomp/gen_gta2`) with its video layer `dmavideo.dll` and its renderer
`d3ddll.dll` lifted beside it and merged into one dispatch
(`tools/merge_dispatch_gta2.py`). It renders through Direct3D 6 -- win32hle's
`d3d.c`, on the GPU through `d3d_metal.m` (Metal; without a Metal device, or
with `GTA2_SOFTWARE_D3D=1`, it rasterises in software) -- at the game's own 30
frames a second. The resolution is the GTA2 Manager's, as on Windows: the
registry's `Screen\full_width` and `full_height`, seeded from `--res WxH`, else
F10's Resolution (remembered in `gta2-macos.ini`), else 1920x1080. The software
rasteriser fills 1080p at ~20 frames a second; the GPU holds the full 30.

```
python3 tools/lift.py gta2-game/extracted/gta2.exe src/recomp/gen_gta2
python3 tools/patch_gen_gta2.py
./build-macos.sh
build-macos/bin/gta2 --run                 # gta2-game/extracted by default
```

`--res WxH` takes any size from 640x480 to 8192x8192: the size is offered to
the game besides the usual table (5K included). d3ddll's per-line screen table
is relocated by `tools/patch_gen_gta2.py` (its own room ends at 1710 lines);
re-run that script after re-lifting. In 16:9 the game keeps the 4:3 width of
world and shows less of it vertically (Vert−), as its camera does.
`--widescreen` (or F10's Widescreen, next start) shows more world at the sides
instead (Hor+), with the HUD at the screen's edges. It changes what the game
counts as on screen, so peds and traffic appear further out at the sides; off,
the game is unchanged. `GTA2_WS_SELFTEST=1` checks the camera arithmetic it
uses against the game's own every frame (with the option off).

`--fps 60` or `--fps 120` (or F10's Frame rate, next start) draws frames
between the game's 30 Hz ticks, with the camera and objects (position and
rotation) blended between the last two ticks; the game itself still runs at 30 ticks a second, so its
speed and behaviour are unchanged (the picture is up to a tick behind).
At these rates the window shows, at each flip, the frame flipped before it
rather than waiting for the one being made, so 4K holds 120 (a steady frame
of extra display latency) and every frame is shown once, in order; at 30
every tick shows its own frame, as before. (It showed the newest frame the
GPU had finished: which one that was changed from flip to flip, so one frame
in five to fifteen was shown twice and the next never, `src/macos/gta2_present_pick.h`.)
In the 3D view, a car and anything else that stands on a sprite's world
corners is carried to the blended place and angle with its sprite
(`v3d_spr_follow`): the game keeps the corners at the tick, so those moved
once a tick, a tick ahead of the camera, while the rest moved every frame.

`GTA2_FRAME_DUMP=DIR:START_TICK:COUNT[:MAXW]` (a diagnostic; unset, nothing
runs) writes every frame the window shows for a flip, from world tick
START_TICK on, COUNT of them, to `DIR/frames.rgb` (raw RGB24, a box-filtered
mip level of the shown picture no wider than MAXW, 960 by default), with a
line per frame in `DIR/frames.txt`: its index, world tick, milliseconds since
the first, width, height, the flipping draw's blend between ticks (at 60 and
120 the frame shown is the draw before it), whether the present was a flip's,
and an id of the texture shown. It draws on its own queue and
writes from its own thread; a frame with all eight buffers busy is skipped
and counted at the end. Encode and scan it for one-frame blinks:

```sh
ffmpeg -f rawvideo -pix_fmt rgb24 -s 640x360 -r 100 -i DIR/frames.rgb -c:v libx264rgb -qp 0 cap.mp4
python3 flicker_scan.py cap.mp4      # /Users/Shared/r1sweep/tools/flicker_scan.py, needs numpy
```

Don't set `GTA_SHOTS` with it: that sends the frames through memory, and they
are not shown from the GPU any more.

Status saves are written to `plyslotN.svg.tmp` and renamed over the save once
complete, so a crash or a full disk mid-save leaves the previous save as it
was (`GTA2_DIRECT_SAVES=1` writes in place, as the original).

`--hd-pack DIR` replaces tiles, sprites and font glyphs with an HD pack's
(docs/gta2-hd-pack.md):
compile it first with `python3 tools/gta2_hd_pack.py compile PACK --manifest
ASSETS --out DIR`, where ASSETS is `tools/gta2_assets.py`'s export of your own
STY files. A pack that does not match the game's files is refused whole, and
anything it does not cover stays as it is. Cars with lights, doors or damage
(deltas) use the pack's delta images in their colours: the default ones, or a
recolouring's (remap) when the pack has that remap's deltas (exported with
`--remap car:N`); a remapped car without them stays original. Pack images
are kept in memory up to 256 MB (`GTA2_HD_BUDGET_MB`, 0 for no limit); past
that the least recently used are let go and read again when needed.

For local modern lettering, `tools/gta2_font_pack.py --manifest ASSETS
--style wil --out PACK` builds a `font-restyle-v1` pack from a macOS font
(default: `HelveticaNeue-Bold`). Compile it with the same command above. It
keeps each game's glyph cell, baseline and palette style, but may change the
glyph's coverage; this profile is deliberately only for `font` entries.
The font remains local to the Mac that generated the pack and is not added to
the repository.

`--preset classic|enhanced|remastered` (or F10's Picture, at once) adds
picture effects to the Metal presentation: Classic is the original picture
exactly; Enhanced sharpens lightly and adds a little contrast and vibrance;
Remastered adds more, a soft vignette and bloom.

`--lighting pixel` (in Enhanced and Remastered; `--lighting vertex` keeps the
original) evaluates the game's own dynamic lights at every pixel instead of
at polygon corners: the same formula, so pools of light are round instead of
following the polygons. Daylight scenes the game draws unlit do not change.

`--shadows soft` (in Remastered; `--shadows original` keeps the original)
softens the edge of the shadows under cars and people: the same darkness,
fading out over about a texel and a half inside the original edge.

`--view 1.0..1.5` (or F10's View, at once; `GTA2_VIEW`) takes the camera
further back to show more of the city. Like `--widescreen`, it widens what
the game counts as on screen (people and traffic appear further out); at 4K,
120 FPS holds only at 1.0, so use 60 FPS with a farther view.

`--ui-scale 0.5..1.5` (`GTA2_UI_SCALE`) sizes the HUD on its own, kept at the
screen's edges; it grows only as far as it still fits the width (with
`--widescreen` on 16:9, up to about 1.33).

`--aniso 2..16` (`GTA2_ANISO`) smooths walls seen almost edge-on
(anisotropic filtering); off by default, in every preset.

Modern lettering (optional): draw GTA2's fonts anew with a font installed on
this Mac, as an HD pack only for your machine:

```sh
python3 tools/gta2_assets.py gta2-game/extracted/data/wil.sty --output work/fonts/assets \
    $(for v in 0 1 2 3 4 5 6 7 8; do printf -- '--remap font:%s ' $v; done)
python3 tools/gta2_font_pack.py --manifest work/fonts/assets --style wil --out work/fonts/pack
python3 tools/gta2_hd_pack.py compile work/fonts/pack --manifest work/fonts/assets --out work/fonts/compiled
build-macos/bin/gta2 --run --hd-pack work/fonts/compiled
```

`--font` picks another installed font (a PostScript name, such as
`AvenirNext-Bold`); the cells, baselines and colours stay the game's.

`--ao STRENGTH[:RADIUS]` (0..1, radius in blocks; `GTA2_AO`; in Remastered at
0.6) darkens the city where walls meet the ground and each other (ambient
occlusion), from the distance the game gives every vertex.

`--bloom STRENGTH[:THRESHOLD]` (0..2, threshold 0..0.95; `GTA2_BLOOM`) sets
the bloom over the preset's (Remastered: 0.5 over 0.75; `--bloom 0` turns it
off). Only the city glows, not the HUD drawn over it, and menus have none.

`--aa fxaa` (or F10's Anti-aliasing) smooths polygon edges with FXAA;
`--aa smaa` uses SMAA 1x instead, on the city only, so the HUD keeps its
pixels (a port of SMAA by Jorge Jimenez et al., MIT; the notice is in
`src/macos/gta2_smaa.m`). `--lut FILE.cube[:strength]` grades the colour
with a 3D LUT in the common .cube format. All of these, like the presets, act
on the Metal presentation only.

`--scaler lanczos|metalfx` (or F10's Resampling; `GTA2_SCALER`) resamples
each frame on the GPU to the size it is shown at, instead of SDL's stretch.
Lanczos works both ways; with `--res` above the window's size it is
supersampling (for example `--res 5120x2880` in a 2560x1440 window renders at
twice the size and filters it down). `metalfx` uses Apple's MetalFX spatial
upscaler when the frame is smaller than the window (Lanczos when larger).
Off (the default) keeps the original scaling; whole-pixel (`integer`) scaling
is never resampled. Like the effects, Metal presentation only.

`--gamma 0.5..3.0` sets the original GTA2 Manager display gamma for this run
(rounded to tenths; 1.0 is the original, values above 1 brighten the picture).
The game's `Vid_SetGamma` creates the ramp; the host stores it and applies it
when presenting. This affects the game's window, without changing its assets,
framebuffer, or the monitor's system gamma. With Metal it is applied on the GPU
(below); frames that come from memory (software Direct3D, the readback mode)
use a reused RGB888 CPU buffer before SDL scaling, and an identity ramp there
uses the original pixels directly.

### Presentation on the GPU

With Direct3D on Metal, GTA2's frames stay on the GPU. A flip copies the new
front into a ring texture; the presenter fills its SDL texture from it through
SDL's own Metal encoder (`src/macos/gta2_present_hle.m`), with a shader that
rounds each channel to the surface's format (RGB565) and applies the gamma
table exactly as the CPU path does (`gta2_metal_present.m`, checked bit for bit
by `tests/gta2_metal_present_test.m`). Scaling, the bars, crt, the F10 menu
and pacing are the presenter's as before. The presenter shows each flip's own frame,
waiting for its copy on the GPU when it is not yet done (the memory path shows
the frame before, a tick later). It needs SDL rendering with Metal on
the same device; otherwise frames come through memory as before.

GTA2 keeps its back buffer locked between frames (`gbh_EndScene` locks it
again through `Vid_GetSurface`, `gbh_BeginScene` unlocks it). Each such lock
used to read the whole frame back from the GPU and wait for it, and the
unlock sent it all back up. A lock of pixels the GPU has newer now guards
their pages instead (`PROT_NONE`): the first access by anything brings them
down in the fault handler and goes ahead, so the game sees what it always
did, and a lock nothing touches costs nothing. In the city nothing touches it.

For comparisons: `GTA2_PRESENT_READBACK=1` packs each frame to memory and
presents it from there; `GTA2_EAGER_LOCKS=1` reads back at every lock, as
before. `HLE_METALSTATS=1` logs, every 5 s, flips on the GPU or through
memory, uploads, downloads (and how many waited), texture loads, bytes through
memory, waits for the GPU and guarded locks; `HLE_PRESENTTRACE=1` logs frames
shown. The audit runner sets both and accepts `--present readback` and
`--eager-locks`. `GTA_SHOTS` without `GTA2_CAPTURE_PRESENTED` records the
guest's memory and so keeps frames in memory; with it, a capture re-draws the
presented frame into a texture and reads that back, only at capture time.

The GTA2 gamma tests cover every RGB565 value against SDL, padded and unaligned
input, palettes, arbitrary per-channel ramps, identity restoration, the guest
stdcall ABI, COM identity/lifetime and the presentation/recording boundary:

```sh
rtk proxy cmake -S . -B build-macos -DGTA2_BUILD_TESTS=ON
rtk proxy cmake --build build-macos --target gta2 gta2_gamma_test gta2_gamma_hle_test gta2_diagnostics_test gta2_metal_present_test -j 6
rtk proxy ctest --test-dir build-macos --output-on-failure
```

For a bounded graphical check with local game files:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --gamma 1.4 --capture
rtk proxy python3 tools/audit_gta2_macos.py --renderer software --gamma 1.4 --capture
```

Run these sequentially. `--capture` samples the image after gamma, at its
render resolution, into the ignored `work/gta2-audit` directory and adds CPU
cost; leave it off for performance sampling. `GTA_SHOTS` alone still records
the original framebuffer; `GTA2_CAPTURE_PRESENTED=1` moves those samples to
the point after gamma. These captures precede window scaling and host menus.
`GTA2_GAMMA_TRACE=1` logs the game's Get/SetGammaRamp calls.

The runner executes an independent clone of the installed game and a copy of
the host in each session directory. It compares the source player-file hashes
before and after the run. Existing profiles and saves in the source installation
are not the test fixtures. Internal symlinks are rejected. On filesystems
without APFS clone support, it makes a full copy instead; allow disk space for it.

Two bounded scenarios check actual state observations, in addition to logs:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --scenario classic-controls --capture
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --scenario temple-save-load --capture
```

`window-modes` drives the window from the key script (`host-fullscreen`,
`host-windowed`, `host-size=WxH`, GTA2 only) and requires each state as asked:
full screen covering the display below a notch, the window back, the sizes,
the presentation still on the GPU and frames still shown.

`replay-walk` drives the city by the world tick instead of the clock
(`GTA2_TICK_KEYS`, `GTA2_TICK_SHOTS`), so two runs of a build repeat each
other exactly; compare two sessions with
`python3 tools/compare_gta2_replay.py SESSION_A SESSION_B`.
With "3D controls" at GTA III, a script walks on foot with `mc-up` … `mc-downright`
(a screen direction for the translator, held like a key: `60:mc-up*40`); arrow
keys in a script reach the game beside the translator's own and can meet them.

`classic-controls` checks movement, attack input, F6 pause/resume with a frozen
world tick, the quit prompt, and two gameplay/menu cycles. Traffic is variable:
a vehicle key press alone does not prove driving. `temple-save-load` clears
only the private clone's status saves and enters the original MUCHCASH name
code to afford the church fee. It requires a nonempty new `.svg` file, two
world entries, and the original cash sequence 500000 → 450000 → 950000 (the
name code grants money again on load). This validates the original status-save
mechanism, not a snapshot of every world object or interrupted-write safety.
Scripts use elapsed wall time and may fail if loading misses their input window;
inspect `state.jsonl` and `run.log` before interpreting a failure.

To check persistence in a new process, use the private game directory printed
by a successful `temple-save-load` run, including one produced by software:

```sh
rtk proxy python3 tools/audit_gta2_macos.py --renderer metal --scenario temple-reload --game work/gta2-audit/SESSION/game --capture
```

Replace `SESSION` with the actual directory name. `temple-reload` requires an
existing nonempty status save, the expected initial 950000 cash from the
MUCHCASH fixture, and unchanged status-save hashes. It rejects starting a new
area with 500000. `classic-driving` drives by world tick, so it is the same in every run: out
of the church garden by a route read off `wil.gmp` (east, north past the
diagonal wall at 164,137, east onto the avenue at 169,136), Enter at tick 680
for the car that stops for the player, forward for 60 ticks (about six blocks
south) and Enter again to get out. It requires at least a quarter block of
horizontal motion of the same occupied car between nearby samples while
forward input is observed, followed by an on-foot state. A key press by itself
is insufficient. Captured runs are functional checks, not performance results.

The runner defaults to `GTA2_SCRIPTED_INPUT_ONLY=1`: this test process ignores
physical keyboard, mouse and controller input, leaves the pointer unconfined,
and still handles window events. Use `--live-input` to permit manual input.
Ordinary launches keep their regular input handling. `GTA2_STATE_LOG=path`
optionally records checked, read-only samples of this specific PE's state once
per second; these samples are diagnostics, not deterministic replay. CTest also
checks that inaccessible pointers are recorded safely and guest memory stays
unchanged, the literal CRT array callbacks have declarations in the generated lift, and the scenario observations reject insufficient evidence.

Intro (Bink, with sound), menu, and the city: walking, traffic, HUD, the
radio and the game's sounds through the Miles mixer. The radio stations and
the vocals are IMA ADPCM WAVs, decoded on load (bit-exact with Apple's
decoder; played raw they were a hiss). The world's sounds go through Miles
3D: the host offers the provider GTA2 ships and looks for by name
("Microsoft DirectSound3D hardware support"), in software -- volume by
distance as DirectSound3D does it, pan by side, no EAX -- and seeds
`Sound\do_3d_sound`, the GTA2 Manager's "3D Sound" box. What it took past
the intro:

- `IDirect3D3::EnumDevices` lists RGB Emulation before the HAL, as Windows
  does: d3ddll asks for "the second device its callback accepted", and
  with the HAL alone it never created its device.
- Miles' status values are its own bit flags (`SMP_DONE` 2, `SMP_PLAYING`
  4): GTA2 restarted its menu music every frame on reading "playing" as
  "done", and GTA1 never saw a sound as playing.
- The lifter's `pushaw`/`popaw`: GTA2 reads the TSC between the two, and
  without them its stores landed on the caller's saved registers -- the
  garbage pointer the level's object walk faulted on.

Controls: GTA2's own keys (arrows, Ctrl attack, Enter the vehicle, Space
jump and handbrake, Z/X weapons, Tab, Alt and right Shift the specials), and
a controller on them as GTA1's: the stick and dpad steer, A/cross the
vehicle, B/circle attacks, X/square jumps, Y/triangle special, the shoulders
change weapon, the triggers are Specials 2 and 3, Start/Options is Esc, a
DualSense's touchpad the menu. GTA2's pad profile (GTA2 only; GTA1 and
London keep theirs) also opens the menu with Guide or L3+R3 held together
(neither then reaches the 3D camera), and its stick acts from 7500 and lets go
under 5000 (GTA1's 12000 and 8000). With the 3D view drawn and "3D controls"
at GTA III, in a car RT and LT are gas and brake (the dpad's up and down, as
GTA III's), not the specials; a trigger still held when the player leaves the
car does not fire its special until it is let go. F10 (fn+F10, Cmd+M): scaling, fullscreen, the
resolution (taken as the game starts) and sound, remembered in
`gta2-macos.ini` beside the program.

2D walking (GTA2 only): F10's "2D walking", `[game] walk2d=screen|original`.
With "Screen direction" (the default) the 2D view walks the ped on foot the
way the arrows, W A S D (when GTA2's controls leave them free), the dpad and
the left stick point on the screen: left walks screen-left, the diagonals
walk the diagonals, as the 3D view with GTA III's controls. It is the 3D
controls' translator (`gta2_controls3d.c`) with the 2D view's yaw fixed at
`C3_YAW_2D`: GTA2's top-down view never turns, screen up is north (-y) and
screen right east (+x), measured in the game (the ped walking south scrolls
the city up the screen). "GTA 2 (original)" keeps GTA2's own: up forward,
down back, left and right turn the ped where it stands. In a car, and in
anything but on foot, GTA2's own controls either way. With the 3D view
drawn, "3D controls" governs and this option does nothing; it acts only
while the 3D view is not drawn. A bad value is the screen's direction, said.

Bring-up levers, both hosts: `GTA_KEYS="15:enter,19:enter,40:up*3"` plays a
key script (seconds from launch, `*S` holds a key S seconds; `--autotap S`
is one Enter), `GTA_SHOTS=DIR` writes each sampled frame as a PPM,
`HLE_D3DFPS=1` prints the Direct3D scene rate, `--calltrace FILE` every
function entered.

### GTA2 in 3D

An optional third-person view of GTA2's city, built only from what the game
itself holds: the map in memory and the style's tiles, the sprites as the game
draws them. `--3d`, `GTA2_3D=1`, `[game] mode3d=on` in `gta2-macos.ini`, F10's
"3D view", or F9 in the game turn it on (`GTA2_3D=0` keeps it off over the
ini); the default is the original 2D. With 3D off, every hook only tests a
flag, and the 2D picture and its effects take the path they took before it.
The game's logic is not touched: the one write is to the render camera's
rectangles (`player+0x14C`, `+0x20..+0x2C` and
`+0x78..+0x84`) for the frame's draw, put back before the next tick. With 3D
on but no map or no tiles in memory, the 2D world is drawn and said so once
(`GTA2_3D_NO_TILES=1` shows that fall back). Addresses come from GTA 2
Recompiled (MIT, commit `f0dbee9`, `docs/re/`), each checked in the lift.

**What is shown, and how.**
- **The city.** The map at `[[0x662C08]]` is turned into faces in 256 chunks
  (wil 137705 faces, a few tens of ms), and read again when the level changes
  (a city changed from the menu included). Lids and sides take the style's
  tiles with their flip and rotation; sides follow the game's one rule
  (`sub_0046BEA0`'s tables), slopes 1-52 and the partial blocks 53-61 their
  drawers' shapes (`sub_00471CE0`, `sub_0046EDD0`, `sub_0046EE40`,
  `sub_00471C30`, the side helpers `sub_00470060`..`sub_00470620`); codes 62
  and 63 are the plain block, as `sub_00471F20` sends them. Animated tiles
  (water, signs) show the game's current frame, read from its table at
  `[[0x670684]+0x40]` each frame. With `--hd-pack`, the pack's tiles whose
  indices match (the 2D path's SHA256 check) go into a second texture array
  with mip levels, up to 256 texels a side; the cut texels stay the original
  tile's.
- **Sprites.** They are captured from d3ddll's own quads while the game draws
  them, so they are the game's images, with its animation and the `--fps`
  blend. A car is a box under its own sprite, 0.3 block high, its sides the
  sprite's edge darkened, with a shadow under it, its second image (lights,
  damage) drawn unlit on top as the game draws it. People and every other
  object stand upright facing the camera (the game has no field that tells a
  decal from an object).
- **The arrows** (the HUD's 17, at `[0x672F40]+0x1F18`) are drawn by the 3D
  pass: an arrow whose target is in view stands 1.2 blocks over it, bobbing
  0.1 block once a second, in the colours of the arrow's own sprites (each
  gang's arrow has its own; green, red or yellow for the phones), faint where
  a wall hides it; one whose target is out of view points at it from the
  screen's edge. Until an arrow's sprite has been seen, the game draws it as
  before, and if its texels show nothing a fixed colour is used and said
  (`[3d] arrows: ...`). The game's own arrow draw still runs (it fills its quad
  buffer and sprite cache); only its triangles are left out of the 2D picture,
  for the arrows the 3D pass drew in that frame.
- **The sky and the fog** take their colour from the scene's ambient light,
  which the game hands d3ddll each frame (`gbh_SetAmbient`, d3ddll's
  `[0xE10838]`, read by `gta2_lighting.c`); `[3d] sky:` logs each change.
  GTA2 has no rain (no rain or weather string in `gta2.exe` but "train").
- **The picture's effects:** the 3D city is drawn before them, so the presets,
  SMAA and bloom run over it. Ambient occlusion by distance is off in 3D and
  logged once.

The arrows are the only HUD draw tied to a place in the world. The lift
reads the render camera (`[0x5E3CC4]`) at 22 places; `0x0045A5AE` is the
write that sets it. They fall into four groups.
- The world's own drawers, which the 3D view replaces or captures. The block
  renderer projects and lights its corners in `sub_0046BBF0` (`0x0046BBFB`),
  `sub_0046BC70` (`0x0046BCA4`, `0x0046BCCA`, `0x0046BD00`), `sub_0046BD40`
  (`0x0046BD81`, `0x0046BDB4`) and `sub_0046BDF0` (`0x0046BE31`,
  `0x0046BE64`), and the block loop `sub_00471F20` reads it at `0x00472010`.
  The 3D city replaces all of these. The sprite drawer `sub_004BE060` reads
  it at `0x004BE380` and projects a sprite's corners through `sub_004BA4D0`
  (`0x004BA512`, `0x004BA53F`, `0x004BA58A`; called at
  `0x004BE1BB`..`0x004BE1E5`). Those sprites are what the 3D view captures.
  `sub_00447390` (`0x00447394`) feeds the sprite path for the frame's
  objects (`0x0045A5D4`..`0x0045A5EA`), and `sub_00472110` (`0x00472162`)
  sets the lights and the ambient.
- The HUD itself, which reads only the camera's screen scale (`+0xA8`):
  `sub_004C71B0` (`0x004C71B2`), `sub_004C7280` (`0x004C7282`),
  `sub_0044B490` (`0x0044B492`) and `sub_004BA2C0` (`0x004BA2C4`, text, from
  the HUD at `0x004C9677`). These stay as drawn.
- Debug overlays that project a world point through `sub_004BA3C0`
  (`0x004BA3C4`, `0x004BA45F`). These are the sprites' boxes
  (`sub_004BC590`, called at `0x004BE53B` only with the debug byte
  `[0x5EADB1]`) and their labels (`sub_004BACF0` and `sub_004BAEF0`, behind
  `[0x5EADA1]` and `[0x5EAD7F]`). `sub_00474530` is behind `[0x5EAD81]`, and
  `sub_004023E0` (`0x004024B2`) has no caller. A normal game never draws
  them, and the 3D view does not redraw them.
- The arrows (`sub_004C82C0`), which the 3D pass draws over their targets.

**The camera.** It sits behind the player: on foot 4 blocks back and 1.5 up,
in a car 5 to 7 back by the car's speed (measured across ticks) and 2 up,
looking a block ahead, eased by the game's time as the picture shows it (the
ticks plus the `--fps` blend), so it moves with the sprites it follows and
stands while the game is paused. It follows the player's ped or car as they
are drawn, and in the game's own camera modes 2 and 3 (scripted cameras) the
target of the game's aux camera. A jump of 3 blocks or more (respawn, a new
target, a new level) is not smoothed: it snaps, and says so (`[3d] camera
snapped`). Its collision ray starts at head height over the target, and the
eye never goes below that: with a wall right behind, the camera comes in over
the player and looks down at them. Behind is taken from the game's heading,
an Ang16 (1440 to a turn: the ped's `[ped+0x168]+0x40`, a car's sprite
`+0x00`), which faces (sin a, cos a) with y south: 0 is south, 360 east, 720
north, 1080 west (its sine and cosine tables, built at `0x0040F390` and
`0x0040E6B0`, and its polar step `sub_0041E210`, which makes (r sin a,
r cos a)). The camera's own heading is 0 north and clockwise, so it takes
π − a (`v3d_heading_of_ang16`). Until 10 December 2026 it took a itself,
which is right east and west but turned north and south round: the camera
sat in front of a player going north or south, looking back at them
(`work/camfix/`). The ray is marched in steps of 0.1 and stops at
`v3d_solid`: a road, pavement or field block up to its slope, an air block's
wall within 0.12 of its side, and a drawn diagonal wall (slopes 45-48) on its
closed side, in its closed half and within 0.12 of its face, past the block's
own corners too. That face is drawn one-sided toward the open corner with
nothing behind it. Until 18 December 2026 the ray went through it, and the
eye stood in the void behind the city's faces: a flat white wedge, the day
sky's colour, over part of the view. This showed in wil's start yard, seen
once on the tablet. On the Mac a scripted turn reproduced it: the camera
turned west at x 156 y 139 z 2 gave 16 of 700 frames. Turned north at
x 157 y 138 z 2, it crossed the face 0.01 from its end, where the closed
half is thinner than a step, and gave 10 of 1400 frames. Night shows the
same place dark, not white. With the closed side counted, seven runs gave
0 of 7300 frames, two of them at the second place. There the eye stops
short of the wall and looks down at the player. `gta2_view3d_map_test`
checks both rays on wil.

**How far it sees.** While the 3D view draws, the game's render rectangle is
widened 4 times about its centre (F = 4) for the frame's draw and put back
before the next tick, and the sprites d3ddll would drop as off its screen go
on to the 3D view (render only), so cars and people further off are drawn;
they fade out over the last 1.5 blocks of that rectangle, the way the camera
looks. F was measured: sprites drawn a frame in wil's drive 14.5 at x1, 24.1
at x4, 30.7 at x5, 41.3 at x6 (ste 38, 60, 69, 75); the block renderer's
lists never filled (peak 142 of 1500) and the sprite atlas never filled. It
stays 4 because the game's own sprite drawer, which runs on the main thread
for every sprite in the rectangle, is the cost that grows with it, and at 120
FPS the 3D view is already short of 120 (below). The city's fog runs from 20
to 40 blocks, in the sky's colour, over the city and the sprites alike; F10's
"3D distance" (`[game] dist3d=near|far|farther`) sets it: Near is that, Far
(the default) 28 to 56, Farther 40 to 80. The chunks and the GTA III props are
drawn as far as the fog's end. The map is whole in memory, so the city can be
drawn that far; the cars and people cannot, they live only near the player.

**Where the cars and people come and go.** GTA2 makes its traffic and its
people just outside its own view rectangle and removes them a little further
out; the 3D view sees past that rectangle, so they used to pop in and out in
the open, ever more the faster the player drove (the game hands the people
behind a moving car to new ones ahead: "the crowd flickers"). Measured with
`GTA2_3D_POPLOG=FILE` (every sprite that comes or goes, by its guest address,
with its distance past the game's own view rectangle, unwidened) on
`classic-driving`'s route in wil with the owner's settings: people made at
-0.5..+0.8 blocks past the view's edge and removed at 0..4 (on foot) or 2..11
(behind a moving car); cars made at 4..5.5 and removed at 8..23. So a car or a
ped that comes at that edge fades in over 0.5 s of the game's time, and both
fade out toward where the game removes them (a ped whole up to 0.5 block
inside the view's edge and gone 1 block past it, a car whole up to 5 blocks
past it and gone at 8), whatever the distance step; what is made inside the
view (a ped out of a car, the player put back) shows at once, as in the game.
In the van at speed (ticks 300 to 890), 50 cars and people came or went in
front of the camera at half opacity or more before, 1 after (the player
getting into the van). `GTA2_3D_LIVE_FADE=0` leaves the fade out, for a
measurement.

**Measured** (the runs, their commands and the camera's and rectangle's
earlier measurements are in the audit:
[the live camera](gta2-remaster-audit.md#vista-3d-a-câmera-ao-vivo-tarefa-7),
[rate, rectangle and soak](gta2-remaster-audit.md#vista-3d-ritmo-retângulo-soak-e-limites-tarefa-10-10-de-dezembro-de-2026)).
- **The top-down check** (`GTA2_3D_CHECK=topdown`: the 3D city drawn with the
  game's own projection against the game's 2D picture, every ten frames,
  pixels more than 24/255 apart): steady views wil 0.07%, ste 0.58%, bil
  0.55%; the first 5 s, while the camera arrives, wil 1.22%, ste 0.97%, bil
  0.62%. Car tops, compared on their own, 0.25-0.98% (people are left out:
  they stand). The regions that differed and what settled them are in
  [the audit](gta2-remaster-audit.md#vista-3d-conferência-de-cima-tarefa-5).
- **The logic is untouched:** `tools/compare_gta2_replay.py`, 3D off against
  3D on with F9 pressed six times (twice in play, twice paused, twice in the
  quit prompt), F = 4: the drive (`classic-driving`) 1483 ticks in common, 0
  differ; the walk (`replay-walk`) 1037 ticks, 0 differ.
- **The rate**, frames shown a second (mean, lowest 5 s window), the game's
  ticks at 30.2-30.6 a second in every run; wil walks then drives, ste and
  bil walk:

  | City | 3D at 60, 1080p / 1440p / 4K | 3D at 120, 1080p / 1440p / 4K | 2D at 4K, 60 / 120 |
  |---|---|---|---|
  | wil | 57.0 / 56.6 / 54.1 (47.2) | 104.1 / 97.4 / 96.6 (71.8) | 57.4 / 113.8 |
  | ste | 59.8 / 59.4 / 58.7 (57.6) | 100.3 / 80.6 / 74.2 (60.2) | 58.8 / 119.4 |
  | bil | 60.0 / 59.8 / 59.0 (58.6) | 116.3 / 111.7 / 88.8 (58.2) | 60.0 / 119.3 |

  At 60 the 3D view keeps the rate except in wil's drive: at 4K its two
  drive windows ran 47 and 50 frames a second, the 2D's 53 and 54, both
  losing about half a second to the radio's stream decoded on load (a
  0.5 s frame in either). At 120 it did not hold the rate in this table:
  the GPU takes 1.2-3.8 ms a frame, but the `--fps` layer draws an extra
  frame only if it can start 2 ms before the next tick, so one slow frame
  drops the tick's later extras. The 3D view's own cost was on the game's
  thread, once a tick: the check for a changed map hashed all 256 chunks
  byte by byte on the tick's first draw (390 of 2609 main-thread samples in
  a 5 s profile of ste), a spike that missed the 8.3 ms budget of that frame.
  The check now hashes 8 bytes at a time in a file built with `-O2` (the
  whole map 0.46-0.53 ms against 2.7-3.1 ms, `gta2_view3d_map_test` on the
  real maps) and spreads the chunks over the tick's draws (a quarter each at
  120; every chunk still checked by the next tick's first draw,
  `test_sweep_*`). Measured in one session against the build before it
  (`work/fix/rate.log`, two runs each, `--fps 120`): ste at 4K 99.4 and
  106.2 frames a second (lowest windows 78.6, 82.4) became 117.3 and 117.5
  (115.8, 115.4); wil at 1080p 109.6 and 109.7 (87.0, 88.8) became 114.8
  and 115.0 (106.6, 107.6), its lowest windows the drive with the radio's
  stream. The same profile now puts 89 samples in the hash against 414 in
  the build before (`work/fix/prof.log`). The game's sprite drawer for the
  widened rectangle stays (three times its 2D share).
- **Respawns:** deaths (`WASTED`) and busts were reached in the soak's play,
  six deaths and eight busts in the 40-minute run below. Each logs one
  `[3d] camera snapped: ... moved` (21 to 223 blocks), and with
  `GTA2_3D_CAM_LOG=1` the eye is at its resting place behind the player on
  that very frame (4.27 blocks on foot) and moves by hundredths of a block
  after: no swoop. While the death or the arrest plays, the 3D view follows
  the game's aux camera (mode 2), as the 2D does.
- **Memory and a long run:** 40 minutes at 1080p and `--fps 120` with 3D
  on, silent, playing wil and then bil (the city changed from the menu at
  17 minutes), and 25 minutes the same with 3D off: `leaks` counted 419
  blocks (20048 bytes, the same system XPC connections) at every 5-minute
  reading, in both modes, before and after the change, and nothing crashed.
  With 3D on the live allocations step once by about 32 thousand (between
  10 and 15 minutes) and stay there.

**3D cars from your GTA III.** With your own copy of GTA III for the Xbox,
the 3D view draws GTA2's cars as GTA III's models instead of the boxes under
their sprites. Nothing from GTA III is in this repository or its builds.
- **Convert your disc once**, from the repository:
  `python3 tools/gta3_xbox_cars.py convert <your GTA III Xbox image.iso> build-macos/bin/gta3-cars`.
  It reads the image and never changes it, and writes the cars (models,
  textures, wheels, the env map, the dents and the
  fire effects) into that folder (cache format v2, 18.5 MB measured for 52
  cars, 7 wheels and 220 textures on the user's image; the game reads v1 and
  v2 caches, and uses v2's dents and fire (below); `index.txt` keeps the
  image's SHA-256, and the loader only reads it). **Run the converter again
  to get v2**: with a v1 cache the cars are drawn whole (no dents), and
  smoke, fire and explosions stay GTA2's sprites; a wrecked car is still
  charred, and the wrecks the game places (keys 72..81) are still drawn as
  burnt GTA III models; with "3D effects" on, the log has one line asking
  you to convert again. It was written and tested against one image, the Xbox
  disc of the project's owner; another image that lacks the files it reads
  (`data/default.ide`, `models/gta3.img`...) stops with one line and leaves no
  folder. **Never distribute the converted folder**: it is GTA III's art.
- **People stage 2 needs the cars cache converted again (v3), and the peds
  cache too.** The v3 cars cache adds, per car, the seat points
  (`ped_frontseat`, `ped_backseat`) and the door hinge points
  (`door_lf_dummy`, `door_rf_dummy`, `door_lr_dummy`, `door_rr_dummy`), and the
  GTA III weapons (`models/Generic/weapons.dff`, textures from `models/generic.txd`, then
  `models/misc.txd`: colt45, uzi, ak47, ... one
  rigid model each, `weapon_<name>.g3m`); the game still reads v1 and v2
  caches, with one log line asking you to convert again for doors, seats and
  weapons. Run `tools/gta3_xbox_cars.py convert` and
  `tools/gta3_xbox_peds.py convert` again: the peds converter now also keeps
  the clips listed in `tools/gta3_xbox/pedclips.txt` (doors, seats, falls,
  combat), and stops by name if the disc's `ped.ifp` lacks one.
- **Options.** `[game] cars3d=gta3|boxes` (default `gta3`) and `cars3d_dir`
  (default: `gta3-cars` beside the binary) in `gta2-macos.ini`; F10's "3D
  cars" item (GTA2 only) switches "GTA III models" and "Boxes" and saves the
  choice. With no cache, or one that does not read (a missing folder, a cut
  `.g3m`), the log has one line and every car is a box. The table
  `config/gta2-gta3-cars.txt`, copied beside the binary, says which GTA III
  car stands for each GTA2 model (the key is the byte at car+0x84); you may
  edit it. A model is fitted by the GTA2 car's length (uniform scale), put
  on the ground by the wheels, pitched on slopes and turned by the
  corners' heading; the wheels steer and spin; the colour is the sprite's
  roof colour on the model's paint, and one of its extras is chosen by the
  car's pointer.
- **Replays and leaks.** The game's logic is untouched: with F9 pressed six
  times and the option toggled twice, the drive (1483 ticks) and the walk
  (1037) differ in 0 ticks from the 3D-off runs, for both `gta3` and
  `boxes`. `leaks` counted 419 in both modes at 50, 80 and 115 s: the same
  19 roots, four of them the system's XPC, none naming the game or the 3D
  view.
- **The rate.** Measured with the earlier 60-key table and its cache, before
  the 73-key table (41d502b); the new table was not re-measured. 1080p and
  1440p, `--fps 60` and `120`, `[fps]` lines (`work/t7/fps.sh`, local
  evidence, not committed), frames a second, mean (lowest 5 s window), `gta3`
  against `boxes`; the game's ticks stayed 30.2-30.4:

  | City | Res | 60 gta3 | 60 boxes | 120 gta3 | 120 boxes |
  |---|---|---|---|---|---|
  | wil | 1080p | 58.0 (54.4) | 57.9 (54.2) | 115.5 (108.6) | 109.6 (90.6) |
  | wil | 1440p | 57.9 (54.4) | 57.6 (53.8) | 115.1 (108.0) | 115.4 (108.2) |
  | ste | 1080p | 60.0 (59.6) | 60.2 (60.0) | 116.2 (107.6) | 119.8 (119.2) |
  | ste | 1440p | 60.2 (60.0) | 60.2 (60.2) | 120.0 (119.6) | 120.0 (119.8) |
  | bil | 1080p | 60.2 (60.0) | 60.1 (59.8) | 117.0 (108.2) | 119.8 (119.6) |
  | bil | 1440p | 60.1 (60.0) | 60.2 (60.2) | 120.1 (120.0) | 120.1 (120.0) |

  The models cost nothing at 60 and 1440p. At 1080p and 120 the models
  ran 3-4 frames a second under the boxes in ste and bil (lowest windows
  108 against 119) and above them in wil, whose boxes run had a lowest
  window of 90.6; the runs are single and the wil drive's noise is of that
  size. These runs are faster than the 3D table above because the map check
  was made cheap after it.
- **Soak.** Also with the earlier 60-key table and its cache; the 73-key
  table was not soaked. 30 minutes at 1080p and `--fps 120` with 3D on and `cars3d=gta3`,
  silent, scripted play (walking and short drives), wil first and the city
  changed through the menu (quit, main menu, Start Play in Area) to bil at
  1040 s: the city change was confirmed (`[3d] map: rebuilt for
  data\bil.gmp`, the readings at minutes 20-30 say bil), the camera
  snapped on it and on three respawns, and nothing crashed (the game was
  alive at minute 30). `leaks` every 5 minutes: 418 leaks, 19968 bytes at
  all six readings, 17 roots (3 of them the system's XPC), no line naming the
  game or the 3D view (`work/t7/soak-on/`, local evidence, not committed). Footprint 836-882 MB, no
  growth (the malloc total moves between 115 and 177 MB from reading to
  reading and comes back, 118 MB at minute 25; not explained here).

**Dents, charring and GTA III fire (needs the v2 cache).** The same GTA III
files give the 3D view what the game does to a car, drawn in 3D and read from
the game's own state (the damage at car+0x74, the stage at +0x8C, the wreck
countdown at +0xA9) without changing it. F10's "3D effects" (`[game]
fx3d=gta3|sprites`, default `gta3`, saved) switches it; `sprites` draws
GTA2's own particle sprites as before, and the cars' dents and charring
follow "3D cars".
- **Dents.** A car at stage 3 (smoking) or 4 (burning) or wrecked is drawn
  with GTA III's damaged parts (the `_dam` ones, e.g. the bonnet and the
  bumpers, where the model has them) in place of the whole ones. The state is read each frame, so a car
  that is repaired or replaced is whole again.
- **Burnt cars.** A wrecked car (damage 0x7D01, from the instant it
  explodes) is charred: the paint near black (12/255), textures and
  untextured materials at 0.22, the prelight at 0.5 (ambient and sun unchanged), no env map. The wheels
  are charred with it. The wrecks the game places (car keys 72..81 in the
  table, marked `burnt`) are always charred and dented, never give engine
  fire, and are GTA III's civilian cars fitted by shape (a model may serve
  a wreck besides its own cars: the at-most-twice cap does not apply to
  them).
- **Fire and smoke from the engine.** A smoking, burning or wrecked car
  gives GTA III smoke and fire particles at its engine point (a point on the
  bonnet worked out from the model's bounding box; the
  converter found no engine dummies in the models), at a fixed rate tuned by
  eye (smoking 6 a second, burning 10 fire and 4 smoke, wrecked 8 fire), a particle born at its due time between frames, seen see-through
  (smoke) or added (fire). A wrecked car burns only after GTA2's 50-tick
  wreck countdown (car+0xA9) has run out, as the game's own wreck does.
- **GTA2's own particles drawn as GTA III's.** The game's smoke (sprite
  frames 0x60..0x6E), fire (0x93..0xA2), explosions and flames on people
  become camera-facing quads with GTA III's textures. An explosion is one
  GTA III explosion for each ring sprite GTA2 draws (there are no
  "quarters": one ring per blast) plus GTA III fireballs for GTA2's
  fireball sprites; their sizes are those of the game's own sprite corners
  (the ring grows 1 to 4.7 blocks), not the image's pixels. GTA2 keeps about
  25 fireballs at one place, which added up to a white column, so a quad
  with more than five explosion quads within a block shares its alpha by
  that count. A particle the table does not know stays GTA2's sprite (counted
  in the five-second `[3d] fx:` line).
- **Replays and leaks.** The logic is untouched: the fire route (wil, from
  stage 3 to the wreck), the walk and the drive, 3D off against 3D on with
  `fx3d=gta3` (F9, "3D effects" and "3D cars" toggled, once during the
  explosion) and with `fx3d=sprites`: 0 ticks differ in all six (1661, 1037
  and 1483 ticks in common for gta3, 1712 for the fire with sprites). With
  `fx3d=sprites` and cars as boxes the picture is pixel-identical to the
  build before this feature (four frames of the fire route). `leaks`: 419
  in both modes, the same as with the option off.
- **The rate with the fire.** The fire route (wil, shot to stage 3, stage 4
  and the explosion at about tick 1330, the wreck burning after;
  `work/fire/README.txt` p3 keys), `--fps 120`, the 83-key table at this
  commit and the v2 cache (cars `gta3`), `fx3d=gta3` against `fx3d=sprites`,
  silent, two runs each, 115 s, `[fps]` lines (`work/f6/fps.sh`, local
  evidence, not committed). Frames a second, the 5 s window that holds the
  explosion (the figure is the window the explosion starts in; the whole run's mean, lowest window in brackets); the game's
  ticks stayed 30.2-30.8:

  | Res | gta3, run 1 / 2 | sprites, run 1 / 2 |
  |---|---|---|
  | 1080p | 119.6 / 119.2 (117.0 (108.2) / 117.5 (108.2)) | 119.4 / 119.4 (117.0 (108.0) / 117.6 (108.4)) |
  | 4K | 70.2 / 63.8 (83.3 (50.0) / 86.9 (52.6)) | 62.0 / 64.4 (87.5 (52.2) / 84.0 (51.0)) |

  At 1080p the explosion costs nothing in either mode (the run's lowest
  windows, 108, are the same ones in both, at ticks 650-960, before the first shot). At 4K
  the picture is the 3D view's own cost: the windows before the explosion,
  with no fire at all, already ran 50-53 frames a second in both modes, and
  the explosion's window was higher (62-70) in both; gta3 and sprites are
  within the difference between two runs of the same mode (62.0 and 64.4;
  70.2 and 63.8). The fire effects add no measured cost here; 4K at 120
  stays short of 120, as before.
- **Soak with the fire.** 30 minutes at 1080p and `--fps 120`, 3D on, cars
  `gta3` and `fx3d=gta3`, the v2 cache and the 83-key table, silent, scripted
  (`work/f6/soak.sh`, local evidence, not committed): wil with the fire route
  (the pistol into a parked car: stage 3, stage 4, the explosion at tick
  about 1330 and the wreck burning after), then rocket volleys by world tick,
  and at 1040 s the city changed through the menus (quit, results screen,
  main menu, Play, Start Play in Area) to bil: confirmed by `[3d] map:
  rebuilt for data\bil.gmp` and the readings at minutes 20-30. The player
  was busted twice (the camera snapped on each respawn) and nothing crashed.
  `leaks` every 5 minutes: 419 leaks, 20048 bytes at all six readings, no
  line naming the game or the 3D view; footprint 846, 848, 680, 875, 856 and
  821 MB, no growth. What it did not do: **repeat the explosion.** The soak
  saw one car explosion (the route's, with its burning wreck and the engine
  fire: 11 of its 343 five-second windows drew GTA III fire, 6 smoke, 1 an
  explosion and its ring). A level change does not reset the world tick, so
  the tick script cannot be looped by restarting the level, and the rocket
  volleys after the route did not explode (the player was unarmed after
  the arrest). The repeated explosions were covered, not in this run, by the
  fire route run in a fresh process eight times for the rate above and by
  the `leaks` readings of the earlier replays (419 at 110 and 130 s, on
  and off).
**Limits of the cars.**
- Damage is dents only (bonnet, bumpers, doors and boot parts that GTA III
  has); no doors that open and no broken glass.
- Car lights: the headlights and brake lights are GTA III coronas at the
  model's lamp points, lit exactly when GTA2 lights them (the car's delta
  mask, car+8: headlights bits 6/23, brake lights 5/22, read every frame), so
  a lamp a dent broke stays dark and a burnt car shows none. They are weak by
  day and strong in the dark. The siren, the roof and for-hire lights and the
  rear emergency lights (bits 15..18) are coronas too, lit while their bit is,
  so the siren alternates as GTA2's does, and at full strength by day as GTA
  III's sirens. GTA III's models have no point for them: each is placed where
  GTA2's own picture of the car has it (the centre of that delta's pixels in
  the style, mapped onto the model and dropped onto its roof), in the colour
  of the delta's brightest pixels, measured once per car model and style; a
  delta that cannot be read is no light, and the log names the model once. A
  roof decal (the TV van's dish) and model 19's display are not lights. A
  cache converted before the coronas has no `corona`: the log says "convert
  again for GTA III car lights" once and no light is drawn. The 5 s line
  counts the lights drawn.
- The width can differ from GTA2's collision box, by design: the model keeps
  GTA III's proportions and is scaled uniformly from the length.
- A GTA2 model the table gives `none` stays the box with its sprite; no key
  uses `none` now. All 83 keys have a GTA III model (the trains, truck cabs
  and trailers are models cut from GTA III's own, below; the ten wreck keys
  72-81 are civilian cars marked `burnt`). The table file lists each line with
  its reason; edit it to change a match.
- **Trains, truck cabs and trailers: convert again.** The converter also
  writes four models cut from the disc's own (`tools/gta3_xbox/derived.txt`,
  no stretching): `train_s`, GTA III's subway carriage with its middle slice
  (y -4.2..4.2) removed and the cut closed, 11.6 long, for the train's
  carriages 59 and its locomotive 60; `train_flat`, that carriage above its
  floor erased, a flat wagon for 61 and the transporter 66; `linerun_cab`,
  the Linerunner without its box and tail, for the cabs 63 and 64; and
  `linerun_box`, the Linerunner behind its cab, for the tanker 55 and the
  container 65. The converter's summary has a `derived:` line with each
  one's size; a model it cannot cut is listed as "not written" and the
  cache stays valid. The table's lines take two tokens for them: `or=<name>`,
  the model drawn when the first is not in the cache (so an older cache draws
  the earlier stand-ins, coach, barracks, flatbed, yankee and the whole
  Linerunner, never a box; the log says "<name> not in the cache; using
  <or>"), and `at=front|back`, which moves a model smaller than its sprite
  to that end of it (55 and 65: `scale=0.371 at=front`, the box against the
  hitch). `scale=` and `at=` belong to the first model only: the `or=` model
  is drawn whole, at scale 1 and centred. Seen in play (2026-12-12): the
  trains at ste's station as GTA III carriages end to end with no gap and
  no visible seam at the closed cut, the cabs 63 and 64 as the Linerunner's
  cab, and bil's parked transporter as the flat wagon. Limits:
  - the box trailers (55, 65) are drawn at the cab's true scale, so the box
    fills about 0.74 of the trailer's 2.0 blocks, not the 1.1 first
    estimated; the box is no longer than that on the disc;
  - the locomotive (60) is the same carriage as the others (GTA III's train
    has no engine car), and the Box Car (6) stays the Securicar, so a train
    ends in a van;
  - no articulated truck (a cab with its trailer) came on screen in any
    scripted run, so the cab-trailer joint (overlap or gap) and the `at=front`
    end were not seen; no car rode on a transporter, so the carried cars'
    height over `train_flat`'s deck was not seen either; wil's train ramp and
    its curve into the tunnel were not reached on screen;
  - no train piece reached a wreck stage in any run (stage 0 throughout, so
    no smoke from a subway car seen);
  - GTA III's baggage cart (`trailer.dff`, a map object with the right
    width-to-length) was compared on the transporter and not chosen: it has
    to be turned 90 degrees, and fitted to the transporter's length (about
    2.7 times the cars' scale) it stands tall and boxy beside them.
  With the new cache (2026-12-12): the walk (986 ticks), the drive (1431)
  and the ste route past the trains (2777) differ in 0 ticks between "GTA
  III models" and "Boxes"; `leaks` at 140 s on the ste route counted 419
  (20048 bytes) with the models and 417 (19904) with boxes, the 2 blocks in
  one of the system's XPC cycles and none naming the game or the 3D view;
  `--fps 120` at 1080p in wil's drive, three alternating rounds, read
  112.5 / 116.1 / 115.1 frames a second with the new cache and 112.5 /
  114.9 / 112.8 with the one before it (lowest windows 95-108 and 107-108),
  ticks 30.2-30.4: no cost shown (that drive meets no train).
- A burnt car that the game turns into a wreck keeps its model and is charred
  and dented from the explosion; the wreck sprite's key (72..81) is the
  game's own placed wreck. No placed wreck was met in any test run (none at
  the start of wil, ste or bil), so those ten are checked by the table and
  the unit tests, not seen in play.
- A burning person's flame is one narrow, tall GTA III flame (the game's
  flame sprite is a narrow quad), not GTA III's several small flames on the
  body.
- Charring is literal (near black): a wreck shows little texture detail.
- Smoke and fire sizes, alphas and speeds were tuned by eye against the
  captures (the table is in `src/macos/gta2_fx3d.h`); there is no GTA III
  reference to compare with.
- The ramp pitch is checked by the unit test (a hand-built 45 degree ramp)
  only; no model car was caught on a ramp in the game.
- The cache is read on the drawing thread when the option is turned on (or at
  the first 3D frame): a one-frame hitch. The shaders compile on the first
  3D frame.
- One extra part (spoiler, roof sign...) is chosen by the car's pointer, so
  it is stable for a car but not tied to its model's paint.

**3D people from your GTA III.** The same disc also gives the people: with
`peds3d=gta3` the 3D view draws GTA2's walking, running and standing
pedestrians as GTA III's skinned models with GTA III's walk, run and idle
clips, instead of the flat cards of their sprites. Nothing from GTA III is in
this repository or its builds.
- **Convert your disc once**, from the repository:
  `python3 tools/gta3_xbox_peds.py convert <your GTA III Xbox image.iso> build-macos/bin/gta3-peds`.
  It reads the image and never changes it, and writes 79 peds (with the
  player), 22 clips and 77 textures into that folder (5.1 MB on the project
  owner's image; `index.txt` keeps the image's SHA-256). The same
  one-image caveat as the cars. **Never distribute the converted folder**:
  it is GTA III's art.
- **Options.** `[game] peds3d=gta3|sprites` (default `gta3`) and `peds3d_dir`
  (default: `gta3-peds` beside the ini) in `gta2-macos.ini`; F10's "3D
  people" item (GTA2 only, with the 3D view) switches "GTA III models" and
  "Sprites" and saves the choice; the audit tool takes `--peds3d` and
  `--peds3d-dir`. With no cache, or one that does not read, the log has one
  line and every ped stays a sprite. Two tables, copied beside the binary
  (you may edit them): `config/gta2-gta3-peds.txt` says which GTA III ped
  stands for each GTA2 ped, and `config/gta3-ped-animgroups.txt` which clips
  each GTA III ped group walks, runs and idles with.
- **What is drawn.** A ped is read from the game once per drawn sprite (its
  animation state, its clothes' remap, its sprite set, its flags, its place;
  nothing is written). Its model comes from the table by the key
  `remap@set` (the remap is the byte at ped+0x244, the set at ped+0x26C: 0
  civilians, 1 the player and gangs, 2 police); the player is GTA III's
  player. The model stands on the sprite's own place, turned by the sprite's
  own angle (both blended by `--fps`, so a ped moves and turns on one clock
  at 60 and 120; at a world tick the angle is the ped's heading), at GTA
  III's scale in the city (0.1888 block a unit, the median of the cars' fit).
  The clip follows the speed over the ground: standing, walking, running,
  with a cross-fade (a clip that changes mid-fade fades out the pose on
  screen whole, so a standing ped breaking into a run does not pop) and a
  hysteresis so a ped on the threshold does not
  flicker; the clip's rate follows the speed, up to twice. The light is the
  sprite's own, and the ped fades out at the widened rectangle's edge like
  the sprite.
- **Replays and leaks.** The game's logic is untouched: with F9 pressed six
  times and "3D people" toggled twice, the walk (1037 ticks) and the drive
  (1483) differ in 0 ticks from the 3D-off runs, for `gta3` and for
  `sprites` (checked again after the people took their heading from the
  sprite). `leaks` counted 419 with the people on and
  off (these replay runs; the 30-minute soak below counted 418, a different
  run). Details in
  [the audit](gta2-remaster-audit.md#vista-3d-com-pessoas-do-gta-iii-medido-sustentado-e-escrito-11-de-dezembro-de-2026).
- **The rate.** `--fps 120`, 1080p and 4K, frames a second, mean (lowest 5 s
  window), `peds3d=gta3` against `sprites`, both with `cars3d=gta3`
  (`work/p7/fps.sh`, local evidence, not committed; wil is `classic-driving`'s
  drive, "wil walk" a walk by the clock, ste and bil `city-*`'s walk; the
  game's ticks stayed 30.2-30.4; the first window of a run holds the level's
  load and can be low at 4K):

  | City | Res | gta3 | sprites | models a frame |
  |---|---|---|---|---|
  | wil drive | 1080p | 115.4 (108.4) | 115.3 (108.6) | 13.1 |
  | wil drive | 4K | 101.0 (74.4) | 107.2 (88.2) | 11.8 |
  | wil walk | 1080p | 120.1 (120.0) | 120.0 (120.0) | 5.3 |
  | wil walk | 4K | 119.9 (119.4) | 118.0 (106.8) | 5.4 |
  | ste | 1080p | 119.8 (119.0) | 120.0 (119.2) | 24.3 |
  | ste | 4K | 108.4 (76.8) | 103.7 (58.6) | 24.3 |
  | bil | 1080p | 120.0 (120.0) | 120.0 (120.0) | 25.8 |
  | bil | 4K | 106.4 (89.2) | 113.6 (100.2) | 25.9 |

  At 1080p the models cost nothing visible (a window or two apart, with 5
  to 26 models a frame). At 4K the single runs above differed both ways
  (ste's lowest window is the level's load, 77 against 59; wil's drive and
  bil were 6 to 7 frames a second under the sprites), so wil's drive and bil
  were repeated: 4K, `--fps 120`, three runs for each option, alternating
  the order, the first window of each run (the level's load) left out
  (`work/p8/fps4k.sh`, local evidence). Frames a second, mean (lowest
  window) per run:

  | City | gta3, runs 1 / 2 / 3 | sprites, runs 1 / 2 / 3 |
  |---|---|---|
  | wil drive | 113.5 (105.2) / 113.7 (105.8) / 113.7 (105.6) | 113.2 (104.6) / 113.7 (105.2) / 113.6 (105.8) |
  | bil | 118.8 (118.6) / 118.8 (118.2) / 118.7 (118.0) | 118.6 (117.8) / 118.7 (118.2) / 118.6 (118.0) |

  The means differ by 0.3 frames a second or less, the models never below the sprites, and
  the lowest windows by 1 or less; the spread between runs of one option is
  as large as the gap between options. The 6 to 7 frames of the single runs
  were not repeatable (they were taken while another session shared the
  machine, which is the likely cause but was not isolated), so the models
  cost nothing measurable at 4K in these two cases, and the sprite fallback for
  distant people was not needed. No profile was taken, so where a model's
  cost would fall (CPU or GPU) is not known. Not measured at 60 fps or 1440p.
- **Soak.** 30 minutes at 1080p and `--fps 120` with 3D on, `cars3d=gta3`
  and `peds3d=gta3`, silent, scripted play (walking and short drives), wil
  first and the city changed through the menu (quit, main menu, Start Play in
  Area) to bil at 1040 s (`[3d] map: rebuilt for data\bil.gmp`; the readings
  at minutes 20-30 say bil); the camera snapped on the first frame and eight
  more times, and nothing crashed. `leaks` every 5 minutes: 418 leaks, 20016
  bytes at all six readings, 17 roots (3 of them the system's XPC), no line
  naming the game or the 3D view (`work/p7/soak-on/`, local evidence, not
  committed). Footprint 868, 1023, 1010, 854, 873 and 730 MB: it peaked at
  minute 10 (1023 MB) and fell; the peak was not investigated (the cars-only
  soak read 836-882 MB).

**Limits of the people (stage 1).**
- Only the people standing, walking and running are models (animation
  states 0, 1 and 2). Every other state stays a sprite: aiming and shooting
  (state 4, so **the player turns into a sprite while he fires**), punching,
  getting in and out of cars, thrown, lying, dead. A ped in a car
  and a hidden one are not drawn as models (the car's driver is not drawn).
- No weapon in hand, and an armed ped walks, runs and stands with the
  unarmed clips.
- GTA2's walk speed is 0.47 block a second, 1.9 times what GTA III's walk
  clip covers: the walk plays at about 1.9 times its rate and looks brisk.
  The rate stops at 2 times, so a walker faster than about 0.5 block a
  second slides a little.
- A ped the table gives no model stays a sprite: SWAT, FBI and the army
  were never reached in the game (no key), and ste's gang record 4 (remap 0,
  set 1) is not mapped. The key is the remap with the set; the gangs are
  keyed by their clothes' colour, and which GTA III gang each looks like was
  chosen by eye, not known. Edit `config/gta2-gta3-peds.txt` to change it.
- Looked at by eye: wil (captures at 1280x720 and 1080p: the player, civilians and cops,
  upright with feet on the ground, at about GTA III's size beside a GTA III
  car); ste and bil
  (single shots at 1280x720, a walk by the clock: the player and civilians
  upright on the pavement, ste's gang in red shirts, bil's civilians walking,
  25 to 27 models and 2 sprites a frame in ste, dead and lying ones). The
  walking and running cycles were judged from stills only.
- The 3D view's night, lights and the rest of mode B are not done for the
  people.

**GTA III's shadows under cars and people** (`gta2_view3d_shadow.{c,h,m}`).
With "3D effects" on `gta3` (`[game] fx3d=gta3`), a car drawn as a GTA III
model gets GTA III's own soft `shad_car` texture under it, and a person drawn
as a GTA III model gets `shad_ped` straight under the feet, in place of the
hard black rectangle the 3D view drew under every car since mode A's boxes.
- **The cars' cache must be converted again.** `tools/gta3_xbox_cars.py
  convert` now also stores `shad_car` and `shad_ped` (from
  `models/particle.txd`, by name; the cache's format does not change). A cache
  made before has neither: the game logs `[3d] cars: convert again for GTA III
  shadows` once and keeps today's rectangle, nothing is lost. The converter's
  summary says `shadows: shad_car, shad_ped from particle.txd`, or which of
  them the disc's `particle.txd` lacks; then converting again cannot help, and
  the game's line says so.
- **Where they lie.** A car's quad is its model's box (bounding box times the
  fit scale) plus `V3D_SHADOW_CAR_MARGIN` (0.07 block: shad_car is at least
  half opaque across 0.89 of its quad, so the quad is the body over 0.89 plus
  0.04 block of the soft rim), turned with the car. A person's is a square
  of `V3D_SHADOW_PED` (0.20 block: the 79 ped models are 0.73 GTA III units
  wide at the median, 0.138 block, over the 0.7 of shad_ped that is at least
  half opaque). The rectangle is cut along the map's block lines and each
  piece is laid on its own block's ground (`v3d_ground_z`) plus 0.01. A
  block's ground is one plane (flat, or a slope of codes 1-44), so the whole
  shadow lies on the ground, not only its corners: across a ramp's crest or
  foot it bends with the ground instead of sinking into it or floating over
  it, and at a step between two levels it steps. Unit tests pin a 45-degree
  crest and foot, a 2-block slope's crest and foot, turned shadows over four
  blocks and a step (every triangle's corners, side middles and centre at the
  ground plus 0.01). A capture shows a van driving up wil's 2-block ramp at
  (177-178, 137-138), from the foot over the crest. GTA2's kerbs are tile art,
  not height, so there is nothing there to follow. It is drawn depth tested
  and not written, after the opaque models, with the texture's alpha times
  150/255 times the sprite's fade times the city's fog.
- **A car in the air** keeps its shadow on the ground under it. The parts over
  a block with no ground within two levels below have none, and the rest
  stays: a car along a pavement's edge over water keeps the part over the
  pavement. With no ground under any of it there is no shadow (and no
  rectangle: a model car never has both).
- **Unchanged:** `fx3d=sprites`, a car drawn as a box (`cars3d=boxes`), a
  person who is a sprite, a missing map or a cache without the textures keep
  today's drawing; toggling "3D effects" mid-game switches between the two
  (checked with captures, never both together). The logic is untouched: walk
  (1037 ticks), drive (1483) and fire (1661 and 1712) differ in 0 ticks from
  the 3D-off runs for `gta3` and `sprites`; `leaks` 419 blocks / 20048 bytes,
  the same as the build without them. Both checked again on the final build
  (the shadow cut along the block lines): walk 1037, drive 1483 and fire 1661
  ticks, 0 differ, both options; `leaks` 419 / 20048 for it and for the
  installed build without shadows; "3D effects" off and on again with the
  van on the ramp showed only the rectangle, then only the blob, and an old
  cache on the same ramp the rectangle and its line once.
- **The rate, the shadows alone.** `--fps 120`, frames a second, mean
  (lowest 5 s window), one binary with `cars3d=gta3`, `peds3d=gta3` and
  `fx3d=gta3` in both columns, so GTA III's fire and smoke are drawn in both:
  the cars' cache with `shad_car` and `shad_ped` (shadows) against a copy of
  it with the two texture names changed (the rectangle: the path an old cache
  takes, which the log confirmed once per run). Three runs each, alternating
  the order, the first window left out (`work/s1/fix/fps-shadows.sh`, local
  evidence, not committed; wil is `classic-driving`'s drive, ste `city-ste`'s
  walk). Measured on the fix wave's build, after the shadow was cut along the
  block lines:

  | City | Res | shadows, runs 1 / 2 / 3 | rectangle, runs 1 / 2 / 3 | GPU ms a flip, means |
  |---|---|---|---|---|
  | wil drive | 1080p | 115.0 (107.0) / 115.0 (107.0) / 114.8 (107.4) | 115.2 (107.8) / 115.0 (107.6) / 114.8 (107.4) | 1.72 / 1.97 |
  | wil drive | 4K | 110.3 (104.2) / 113.0 (104.4) / 113.3 (104.8) | 102.6 (64.4) / 110.7 (104.6) / 113.2 (104.6) | 3.17 / 3.38 |
  | ste | 1080p | 119.7 (119.0) / 119.4 (118.4) / 104.8 (94.6) | 119.6 (118.6) / 119.6 (118.6) / 119.3 (118.6) | 2.15 / 1.99 |
  | ste | 4K | 100.0 (82.8) / 113.7 (108.2) / 100.5 (82.8) | 89.3 (73.8) / 109.5 (82.8) / 101.2 (61.4) | 2.92 / 3.17 |

  Seven of the twelve pairs are within 0.7 frames a second of each other,
  four read higher with the shadows (by 2.3 to 10.7) and one lower (ste
  1080p run 3, by 14.5, from one window at 94). The GPU time a flip is lower
  with the shadows in three of the four rows and higher in one, all within
  the runs' spread. So no cost of the shadows shows at this resolution of
  measurement; a cost of a few frames a second at 4K in ste, where runs of
  one option spread by 14 to 20, cannot be ruled out. The machine was shared,
  and about as busy as for the first table: load average 2.7 to 4.5 at the
  runs' starts, against about 3.5 then; the machine slot kept other builds and game runs out, while other
  apps (a system process at about 70% of one core, the window server, a
  browser, the editor) used the CPU; wil's 1080p drive read 115 as in earlier
  sessions. Not measured on an idle machine, at 60 fps or at 1440p.
- **The first measurement, "3D effects" on against off.** The first table
  (`work/s1/fps.sh`, before the fix wave, load average about 3.5) compared
  `fx3d=gta3` with `fx3d=sprites`. That switches all of "3D effects" (GTA
  III's smoke, fire and explosions and their per-frame work too), not the
  shadows alone, so its gaps cannot be put on the shadows:

  | City | Res | gta3, runs 1 / 2 / 3 | sprites, runs 1 / 2 / 3 | GPU ms a flip, means |
  |---|---|---|---|---|
  | wil drive | 1080p | 94.8 (69.8) / 87.2 (76.6) / 90.7 (82.6) | 104.4 (80.2) / 93.4 (79.6) / 108.9 (89.8) | 1.85 / 1.76 |
  | wil drive | 4K | 78.6 (62.8) / 83.2 (64.6) / 93.6 (85.8) | 86.2 (64.8) / 101.5 (88.2) / 94.9 (88.4) | 3.35 / 3.37 |
  | ste | 1080p | 109.7 (106.6) / 112.9 (93.6) / 116.5 (106.8) | 102.8 (78.2) / 113.1 (94.8) / 103.2 (80.6) | 1.98 / 2.06 |
  | ste | 4K | 93.0 (73.2) / 103.0 (80.8) / 90.8 (66.8) | 82.6 (72.2) / 117.8 (116.4) / 77.0 (73.4) | 3.14 / 3.28 |

  In wil the sprites read higher in all six pairs (by 1.3 to 18.3), by 11.3
  frames a second on the means at 1080p (90.9 against 102.2) and 9.1 at 4K
  (85.1 against 94.2), and every 1080p lowest window was lower with `gta3`;
  in ste `gta3` read higher in four of the six pairs. The GPU time a flip was
  the same within noise, so wil's gap, if not noise, was CPU or frame pacing.
  The shadows-alone table above does not show that gap.
- **Limits.** No shadows of buildings (nothing falls on the streets), no sun
  offset (a car's and a person's shadow lie straight under them: GTA2 has no
  sun, and GTA III's ped shadow leans away from its sun), a fixed strength
  (GTA III's midday 150/255: no night or weather change, GTA2 has no clock),
  no shadows for lamp posts, trees or flying parts (the loose street objects
  have theirs with the GTA III objects, below), a person thrown
  or falling has one only while drawn as a model (the thrown states are
  sprites), a person's shadow is faint on dark asphalt (shad_ped's peak alpha
  196 times 150/255, about 0.45 at its middle on a 0.2-block square: GTA III's
  midday strength), and a car in a jump was covered by unit tests but not
  captured (none was reached). The margin and the person's size were fitted
  by eye against captures (a van's rim showed 1-2 pixels past the body), with
  no GTA III picture beside them.

**3D objects from your GTA III** (`gta2_props3d.{c,h}`, `gta2_view3d_props.{h,m}`,
`config/gta2-gta3-props.txt`). The same disc gives the street furniture: GTA2's
lamp tiles become GTA III lamp posts, its tree canopies GTA III trees, and its
loose objects (cones, bins, boxes, barrels, hydrants, benches, barriers,
phones, the traffic light, the pickups) GTA III models.
- **Convert your disc once**, from the repository:
  `python3 tools/gta3_xbox_props.py convert "<your GTA III Xbox .iso>" build-macos/bin/gta3-props`.
  It writes `gta3-props/` (about 2.2 MB: 119 props, 25 lights, 152 textures;
  `newsstand1`'s `glass1` is not on the disc and draws untextured). Nothing
  of the game goes into the repository. The objects' ground shadows use the
  cars' cache's `shad_ped` (convert the cars again if it predates the
  shadows); with an older cars cache the objects have none.
- **Options.** `[game] props3d=gta3|tiles` (default `gta3`) and `props3d_dir`
  (default `gta3-props/` beside the ini); the F10 "3D objects" item (GTA2
  only) switches "GTA III models" and "Tiles" mid-game and rebuilds the map
  both ways; the audit tool takes `--props3d` and `--props3d-dir`. With
  `tiles`, a missing or invalid folder, or a GPU failure, the 3D view is
  today's, and `[3d] props: ...` says why once.
- **What is drawn.**
  - *Lamps (stage 1).* A lamp tile (wil 203, 737, 750; ste 96, 98; bil 576,
    578, 895) is replaced by a GTA III post standing on the pavement at the
    tile's pole point, its light on the tile's lamp, GTA2's flat pole sides
    hidden only when every lamp hanging from that pole stands. A lamp does
    not stand when its foot would be on a road, in a solid block, off the map
    or with no ground, when its light would be more than a level from the
    tile's, more than a block from GTA2's pole, or when the model would go
    through a drawn face (a wall, a fence, the railway girder's lattice, a
    deck over it) by more than 1/16 block. It then hangs (below).
  - *Hung lamps (the owner's "3D pendurado", 2026-12-12).* A lamp that
    cannot stand, and a lamp tile whose column has no ground, keeps GTA2's
    own pole and hangs the head of its GTA III model at its place: the
    head's triangles alone (those within the lights' box grown by 0.6 unit,
    as the hung traffic heads), no arm, no pole, no shadow. Its light is on
    the tile's lamp point, the top of the head at the tile's height (the lid
    the card was drawn on), turned as the standing lamp would be (the head
    points away from GTA2's pole column, the way the tile's arm reaches); the
    tile is hidden. The head is the tile line's own model: `lamppost1` (wil
    203, bil 895), `doublestreetlght1`'s cobra head (wil 750, ste 96 and 98,
    bil 576 and 578), `streetlamp2`'s crossbar and globes for wil 737's tall
    four-bulb fixtures. ste 96 and bil 576 hang two heads, on the crossbar's
    two points (the table's `heads`). It is lit as the standing props, with
    its tile's light level; at night it darkens with the city's tone, and
    its 2dfx light lands on the head (the night work's). The tile stays only
    when the model is missing or has no head, or the head alone would go
    through a drawn face (none on the three maps).
  - *Lamps on solid blocks (the owner's "Embaixo da viga", 2026-12-12).* A
    lamp tile painted on a block that is not a floating lid (it has drawn
    sides, a slope or a ground type: bil's beams over the street, ste's sign
    panels, the top block of GTA2's own pole column) always hangs its head,
    never standing, one per tile or the `heads` line's two, turned and
    placed in xy as above. The head's top goes at the block's underside:
    under the beam or block (its bottom) when the level under it is air or a
    lidless block of no ground type and the head crosses no drawn face
    there, lighting the street like GTA III's gantry lights; under its lid
    for an open lid (no side), for GTA2's pole column's own top block and
    under an open slope's lowest point over the head (ste 96's sign panels);
    and under its own top when nothing can be under it and GTA2 draws the
    block see-through (no ground type, every side a flat picture or its
    reverse). Every one of these lamp tiles is a flat picture on transparent
    texels, and the blocks under them have no lid of their own, so the
    painted lamp is hidden and the block's plain top draws nothing; its
    sides stay. Its light is the road's under the head (the ground's lid
    level, as the hung traffic heads), not the tile's. It is a hung head as
    above in every other way, its 2dfx light included.
  - *Trees (stage 2).* One GTA III broadleaf tree (`veg_tree1`, `veg_treea3`,
    `veg_treenew08`, `veg_treenew16`) per GTA2 crown, its trunk on the
    crown's centre; the crown's canopy lids and the spire GTA2 builds over
    each (a 3-sided diagonal slope rising to the centre) are hidden with it.
    wil 72 trees, ste 364, bil 119; none refused.
  - *Loose objects (stage 3).* Read once per drawn sprite of type 4 or 5
    (a code or map object; a particle is never read), by the kind
    `[[spr+8]+0x18]`: the table's `object` lines give the model and its pose
    (standing, damaged, lying, falling, hidden). A knocked cone lies down at
    once (its fall countdown reads 0 in play). On a ramp an object stands on
    the ramp's surface: GTA2 keeps its z flat under it (`g3o_object_floor`;
    a slope's surface only, so an object sinking in water stays sunk). The traffic light's housing
    (kind 170) is `trafficlight1` fitted to the crossing, and GTA2's lamp bar
    (kind 255) lights the matching lens of its head (frame 549 red on top,
    551 amber in the middle, 550 green at the bottom), an emissive disc of
    0.45 the lamp spacing in the frame's colour. Where no pole can reach
    (bil's six over the six-lane road under the railway, refused for reach),
    the two heads alone hang at the middle of GTA2's card, with its heading
    and its lit lamp, no pole, no arm and no shadow (`g3o_signal_hang`; the
    heads are the triangles within the lights' box grown by 0.6 model units,
    `g3o_head_tris`: 399 of `trafficlight1`'s 657 indices). Weapons,
    power-ups, the token (`package1`), the kill-frenzy skull and the
    briefcase spin (a turn in 2.048 s, bobbing 0.05 block), each scaled so
    that its model's longer side across matches the longest side of GTA2's
    image for its kind seen this level (`g3o_spin_side`, `g3o_spin_scale`):
    GTA2's pickups are 8-frame spins in the image's plane, the weapon upright,
    diagonal and across, so each frame's own card would make the model grow
    and shrink 20-30% several times a turn; the car mine lies still; oil, flat
    remains, the bollard, the gang signs and kind 149 are GTA2's own sprite
    laid flat on the ground (a decal). Bullets in flight (kinds 254 and 265)
    are the shots work's: its tracer draws them with "3D effects" on GTA III;
    their hits (kind 120), and every bullet with "3D effects" on sprites,
    stay GTA2's cards. Every 3D object but a
    decal has GTA III's `shad_ped` blob under it (with "3D effects" on),
    laid on each block's ground, ramps included.
  - Light: the model's prelight with the cars' ambient rule, times the scene
    tint and the light level of the lid at its foot; no sun term. A pickup
    (a `spin` line) takes a fixed light of its own instead
    (`G3O_PICKUP_LIGHT`, 1.0: its texture as it is), so that the weapons and
    the car-mines pickup (217, `mine`), which have no prelight on the disc,
    are not near black. Any other object whose model has no prelight (all
    its vertices black, the converter's fill: the mine a car drops, kind 10,
    `whole`) takes the light GTA2 gives the card it replaces, the sprite's
    own shade (`g3o_object_lit`), so it is as bright as GTA2 draws it, at
    night too, and not the cars' rule on a black prelight.
  - Draw order: the props' solid materials after the city's faces; their
    see-through ones (the trees' leaves) after the blob shadows and after
    the GTA2 cards' solid pass, so that a shadow behind a crown does not
    darken its leaves and a card behind a crown does not show through them.
    The blended cards (a fading or see-through one) still draw over leaves
    in front of them.
- **Measured** (`work/o10/`, local evidence, not committed: the scripts, logs,
  captures and the owner's folder `work/o10/owner/` with its `INDEX.txt`; the
  props and cars caches converted from the owner's disc into a scratch
  folder, the people's the owner's own, read only). One combined pass for
  the three stages (the owner's ruling: the game runs wait for the plan's
  last task).
  - *Placement*, the `[3d] props:` line at each level start (the same in
    every run, 3.0-3.8 ms):

    | City | GTA III props | lamps | trees | kept as tiles: road | no ground | height | through a wall | other |
    |---|---|---|---|---|---|---|---|---|
    | wil | 775 | 703 | 72 | 2 | 21 | 183 | 3 | solid 1 |
    | ste | 366 | 2 | 364 | 224 | 9 | 193 | 4 | solid 4 |
    | bil | 182 | 63 | 119 | 54 | 20 | 248 | 11 | solid 1 |

    Every crown has its tree and no patch is refused (patch partly refused 0,
    a tile in no crown 0); no lamp is off the map, out of reach, without a
    model, or left for a full pool. ste's and bil's tall lamps cannot stand:
    their light would hang more than a level over the post's base (ste 193
    and bil 248 refused for height, wil 183), so ste shows 2 standing GTA
    III lamps (`doublestreetlght1`). Since Task 11 every one of those lamps
    hangs its head instead (below).
  - *Hung lamps* (Task 11, `work/o11/`): the placement line now says `%u
    GTA III props placed, %u lamp heads hung (%u lamps)`, then why lamps do
    not stand, then the tiles kept. The census on the three maps (a scratch
    tool on the placement code, the shipped table, the scratch cache):

    | City | standing (unchanged) | lamps hung | heads hung | column with no ground | tiles kept | GTA2 poles kept |
    |---|---|---|---|---|---|---|
    | wil | 775 | 210 | 210 | 0 | 0 | 0 |
    | ste | 366 | 434 | 851 | 0 | 0 | 0 |
    | bil | 182 | 334 | 542 | 0 | 0 | 0 |

    The reasons a lamp does not stand are unchanged (the table above); no
    floating lamp tile is left on any map. The lamp tiles that are not
    floating lids (wil 58, ste 25, bil 368, listed in
    `work/o11/nonfloat-*.txt`) are Task 12's, below. Heads: `lamppost1` 39 of its 132 indices,
    the top 0.036 block over its light; `doublestreetlght1` 84 of 195, 0.022;
    `streetlamp2` 174 of 246, 0.053 (its post below 4.8 units left out, a
    stub at the crossbar kept). A head reaches 0.08 block from its light
    (`streetlamp2`'s bar 0.15); 38 `lamppost1` heads pass their block's edge
    by at most 0.026, through no drawn face. Placement 1.7-2.4 ms
    (offline).
    In the game (`work/o11/`) the placement lines match the census in the
    three cities (`775 GTA III props placed, 210 lamp heads hung (210
    lamps)`, `366 ..., 851 ... (434 lamps)`, `182 ..., 542 ... (334
    lamps)`); a frame on the routes drew 36-84 hung heads. Captured before/after on the same tick: ste 96's
    gantry shows two GTA III heads per tile where the flat cards stood
    edge-on, bil's railway girder shows heads along the beam, and the same
    route with `props3d=tiles` is pixel-identical before and after.
    `--fps 120`, bil at 1080p, gta3 against tiles, four alternating runs
    (`work/o11/fps`, `fps3`):

    | Run | gta3 mean (lowest window) | GPU ms a flip | tiles mean (lowest window) | GPU ms a flip |
    |---|---|---|---|---|
    | 1 | 119.9 (119.6) | 1.36 | 120.0 (119.8) | 1.36 |
    | 2 | 120.0 (119.8) | 1.79 | 116.7 (107.0) | 1.48 |
    | 3 | 110.5 (107.4) | 1.62 | 119.9 (119.6) | 1.61 |
    | 4 | 120.1 (120.0) | 1.30 | 119.9 (119.8) | 2.36 |

    The 107 windows came once in each mode, with the load average near 6;
    the GPU time moves by up to 1 ms between runs of the same mode, so no
    cost of the hung heads is shown (GPU means 1.52 against 1.70 ms).
    `leaks` at 75 s of a bil run: 418 leaks / 19968 bytes, none in the game
    or the 3D view (earlier readings 418-419).
  - *Lamps on solid blocks* (Task 12, `work/o12/`): the placement line adds
    `lamp tiles not floating %u: hung under their block %u, under their top
    %u (%u heads); kept: no room %u, opaque lid %u, no model %u, pool full
    %u; heads too high for a light pool %u`. The census on the three maps:

    | City | lamp tiles | under the block | under the top | heads | kept | heads too high for a pool (all hung) |
    |---|---|---|---|---|---|---|
    | wil | 58 | 11 | 47 | 58 | 0 | 197 (13 of Task 12's) |
    | ste | 25 | 0 | 25 | 47 | 0 | 446 (36) |
    | bil | 368 | 274 | 94 | 682 | 0 | 504 (32) |

    By tile: wil 203 9 under the block (opaque-sided blocks and four field
    blocks with air under them), 13 under an open lid, 8 under their top;
    wil 737 2, 3 and 8; wil 750 9 on GTA2's pole column's top block, 2 under
    an open slope, 4 under their top; ste 96 22 sign panels (two heads under
    each, the head's top 0.145 over the panel's block); ste 98 3 pole tops;
    bil 576 274 under the 591 beams (548 heads, two a cell), 8 pole tops, 32
    under their top; bil 578 16 open lids, 37 pole tops; bil 895 1 under its
    top. 53 lamps (wil 20, bil 33) have no room under their block (it stands
    on the ground, or on a block with a lid) and hang under its own top
    inside the see-through block; `work/o12/noroom53.txt` lists them by
    place. Task 11's counts are unchanged; no lamp tile is left on any map
    (floating or not). The lights are the road's: level 0 for all but 18
    (ste 2, bil 16 at level 1). Placement 3.8-4.9 ms offline, 7.1-13.3 ms in
    the game with the scan of every block for these tiles.
    In the game (`work/o12/`, with `INDEX.txt`) bil's placement line matches
    the census (`lamp tiles not floating 368: hung under their block 274,
    under their top 94 (682 heads)`, `heads too high for a light pool 504`),
    and so does wil's (58: 11, 47, 58 heads; 197). On Task 11's girder route
    under bil's 591 beams at (49-54, 117-122, 3) a frame drew 134-149 hung
    heads against 43 before; before/after on the same tick: the flat cards
    seen edge-on over the beam are gone and a row of GTA III cobra heads
    hangs under it, two a cell, the beam's sides kept
    (`png/beam-00500-street-x3.png`, `beam-00560-x2.png`). The same route with
    `props3d=tiles` is pixel-identical before and after (6 ticks). At night
    (the sky at gta3, a fixed 23:00) each head on the beam has its corona and
    its pool of light on the road (`png/beam-00500-day-night-x2.png`); the
    5 s line hands 134-149 hung heads a frame to the night's lamps. The other
    places (the beam at (23-25, 32, 4), bil 576 under its top at (125, 3,
    2), ste 96's sign panels at (59, 23, 5), wil 750's pole top at (56, 18,
    5), and Task 11's ste 96 on a pole column and wil 750 on a median) are
    out of the scripted routes' reach (the wil route is blocked in a yard,
    as Task 11's was) and are shown in the offline views (`work/o12/ortho/`,
    before/after, over the same placement code): every yellow lamp tile
    replaced by its heads under the beam, the panel, the lid or the top,
    GTA2's pole columns kept. `--fps 120`, bil at 1080p, gta3 against tiles,
    two alternating runs: means 120.1 and 120.0 against 119.9 and 120.0, no
    window under 119.8; GPU 1.60 and 1.81 ms a flip against 1.43 and 1.65:
    the gap between the modes' means (0.17 ms) is within each mode's own
    spread between runs (0.21, 0.22; Task 11 measured up to 1 ms). No cost
    is shown. `leaks` at 75 s of a bil run: 419 / 20048 bytes, none in the
    game or the 3D view (Task 11's readings 418-419).
  - *Two defects found in the captures and fixed.* (1) Bil's three
    `doublestreetlght1` at (75.66, 121.5-123.5) stood on the lower deck of
    the railway's lattice girder, inside it, their arms out through the
    lattice by 0.124 block (the census's depth for all 11 of bil's) (`work/o10/png/girder-before-after-tiles-00990.png`:
    before, after, tiles). The same held for 15 more: the other girder's
    three at (112.66, 211.5-213.5), four at (230-235, 3.34), one at (13.5,
    83.66), two in wil at (83.49 and 108.49, 60.17) and one in ste at (10.5,
    40.66) with an arm through a drawn side, and one in wil and three in ste
    whose post rose through a deck over it (0.95 block). These are exactly
    the 18 lamps of `below` rules whose pole column has no GTA2 pole: there
    GTA2's lamp hangs from a girder, a gantry or a deck, and a GTA III post
    would be invented. A lamp is now refused when its model goes more than
    1/16 block (`G3O_THROUGH`) through a drawn face: a plain block's side on
    its edge, or its flat lid; not its own group's lids, not a floating lid
    of its own tile (wil's back-to-back 203 pairs at (171-172, 198-199)), not
    a `below` side (GTA2's pole, hidden with it), not a face already hidden.
    Under 1/16 is a post touching the wall it is fixed to (`lamppost1`
    0.010-0.018, `doublestreetlght1` 0.040 on the three maps). Refused: wil
    3, ste 4, bil 11, those 18 and no other lamp changed. (2) Over each
    canopy tile GTA2 builds a spire, a 3-sided diagonal slope (codes 49-52,
    lid 1023) rising to the crown's centre; four make the pyramid of GTA2's
    tree in 3D. Every canopy tile of the three maps has one but 10 of ste's.
    Only the canopy lid was hidden, and the pyramid stuck out of the GTA III
    crown (`work/o10/png/ste-trees-gta3-vs-tiles-00140.png`, after the fix).
    The spire's four sides now go with the lid when the tree stands, and both
    stay when it is refused. Tests: `test_place_through` and
    `test_patch_spires` (failed before, pass after).
  - *Lamps from above.* The camera cannot look down, so the girder and a bil
    roof lamp were drawn offline from the placement (orthographic views,
    `work/o10/owner/`): before the fix three posts inside the girder, after
    it GTA2's lamp tiles back on the deck; the roof `lamppost1` at (43.16,
    136.88) stands at the roof's ground 4.0, not floating.
  - *Trees.* GTA2's tree is the canopy lid one level up and the spire over
    it, rising to two levels at the crown's centre; the GTA III trees are
    1.85-2.45 blocks tall, so they reach about GTA2's peak
    (`work/o10/png/ste-trees-gta3-vs-tiles-00140.png`,
    `wil3-gta3-vs-tiles-00150.png`). The leaves' alpha shows no dark fringes
    and the trees take the lid's light as the lamps do. The camera passes
    through a crown when the player walks under it: the leaves then fill the
    view, blurred (GTA III's texture close up). Parks seen from above
    offline: wil (46-62, 238-254), ste (0-14, 22-38), bil (190-206, 226-242);
    the pyramids in bil's park are a GTA2 building (diagonal walls under a
    spire roof), not trees.
  - *Loose objects* (the 5 s line under `GTA2_3D_CHECK=props`): 5-11 GTA III
    models a frame on the routes, 3-7 of them spinning pickups, 0-1.5
    decals; in ste and wil every traffic light is drawn and its lamp lit
    (2.0-4.5 a frame, top #FF7777, middle #FF9955, bottom #AAFF44; the red
    lamp on the top lens in `work/o10/owner/traffic-light-lit-lamp-*.png`).
    In bil 6 of the 10 housings met are refused for reach: they hang over the
    middle of the six-lane road under the railway (y 118-124) and at (80,
    117), 3 blocks from either pavement, past `trafficlight1`'s arm and a
    block (2.27). They were GTA2's cards; since the owner's ruling they are
    the GTA III heads hung at the card's middle (3-4 a frame on the girder
    route, "traffic lights refused: none", lamps lit top, middle and bottom;
    `work/o10/owner/bil-signal-00990-*.png`: the card, then the yellow head
    with its three lenses under the girder).
  - *Pickups, the owner's "maior e claro".* At GTA III's own size a pistol
    or an uzi is about 0.1 block long, the token's `package1` about 0.2 and
    `bonus` about 0.3, and the weapons have no prelight on the disc, so they
    were a few dark pixels (`work/o10/owner/models-*.png`). Scaled to GTA2's
    image and lit by `G3O_PICKUP_LIGHT`, a weapon beside a lying person in
    ste's park is now as wide as the person's card and grey, and a power-up
    disc behind a crown is GTA2's size (`pickup-weapon-00100-*.png`,
    `crown-order-00180-*.png`, before and after).
  - *The leaves after the shadows.* With the see-through materials drawn
    after the blob shadows and the people, a crown in front of the camera
    now covers the people behind it; before, they (and their blobs) were
    drawn over its leaves, which write no depth
    (`crown-order-00180-*.png`).
  - *The final review's fixes* (`work/o10/final/`, its `INDEX.txt`; the
    people as GTA2's cards in that run): the park's pistol holds its size
    from tick 100 to 145 with the camera still, and a dead person's card
    behind the near crown is covered by its leaves (tick 255), where before
    the cards' solid pass drew over them. No car dropped a mine on the
    routes; its light is pinned by the unit test.
  - *The ste cone route* (Task 9's, `city-ste`, `work/o10/conerp.sh`): the
    player knocks a cone at tick 1490 (kind 3 to 155, lying, 53, from 1506);
    the replay of the whole route, 3D off against 3D on with the GTA III
    props and with tiles, "3D objects" and the 3D view each switched twice
    and again after the knock, 2745 and 2797 ticks in common, 0 differ. The
    captures found a defect: the knocked cone slides onto the bridge's ramp
    at (50.3, 146.7), where GTA2 keeps its z at 2.000 and the ramp's surface
    is 2.35, so the lying cone was drawn buried and not seen. A loose
    object's foot is now raised to the ground under it where that is higher
    (`g3o_object_floor`, `test_object_floor`, failed before, passes after;
    `cone-knocked-01504-*`, `cone-lying-01520-x2.png`).
  - *The logic is untouched:* `tools/compare_gta2_replay.py`, 3D off against 3D on
    with F9 pressed six times and "3D objects" switched twice in play
    (`host-props3d`), for `props3d=gta3` and for `tiles` (cars, people and
    fire GTA III in all runs): the walk (`replay-walk`'s route) 1037 and 986
    ticks in common, the drive (`classic-driving`'s) 1483 and 1483, 0 differ
    in all four (the walk with `tiles` was stopped at 986 by the audit tool's
    55 s watchdog, the others reached 1037; the compare holds over the ticks
    in common).
  - *The rate.* `--fps 120`, frames a second, mean (lowest 5 s window), cars, people
    and fire GTA III in both columns, `props3d=gta3` against `tiles`; three
    runs each, alternating the order, the first window left out
    (`work/o10/fps.sh`; wil is `classic-driving`'s drive, ste and bil
    `city-*`'s walk):

    | City | Res | gta3, runs 1 / 2 / 3 | tiles, runs 1 / 2 / 3 | GPU ms a flip, means |
    |---|---|---|---|---|
    | wil drive | 1080p | 103.3 (94.8) / 110.2 (98.4) / 105.3 (93.0) | 101.1 (93.8) / 107.6 (95.6) / 107.1 (95.0) | 1.24 / 1.23 |
    | wil drive | 4K | 113.2 (104.0) / 113.0 (103.6) / 113.2 (105.0) | 110.8 (105.4) / 113.4 (105.4) / 113.2 (104.8) | 3.02 / 3.07 |
    | ste | 1080p | 112.3 (96.0) / 116.6 (107.4) / 116.0 (107.2) | 116.5 (107.6) / 113.1 (105.8) / 112.4 (106.4) | 1.60 / 1.58 |
    | ste | 4K | 115.0 (105.2) / 118.6 (117.0) / 115.4 (106.6) | 118.2 (116.8) / 118.4 (117.8) / 111.2 (88.6) | 2.28 / 2.22 |
    | bil | 1080p | 119.6 (119.6) / 113.5 (109.8) / 110.4 (107.2) | 109.8 (101.0) / 110.7 (98.4) / 116.7 (107.4) | 1.40 / 1.42 |
    | bil | 4K | 118.3 (117.2) / 118.2 (117.6) / 115.4 (111.2) | 118.5 (117.8) / 118.8 (118.4) / 114.2 (101.4) | 2.64 / 2.62 |

    The means of each row are within 2.1 frames a second, `gta3` the higher
    in all six (by 0.1 to 2.1), and the GPU time a flip within 0.06 ms: no
    cost of the objects shows at this resolution of measurement. ste, with
    its 364 trees, reads as the others. The re-placement on a changed chunk
    (2.5-3.2 ms) never ran: 0 chunk changes in all 36 runs. The machine was
    shared: load average 2.6 to 8.6 at the runs' starts, the slot keeping
    other builds and game runs out. Not measured idle, at 60 fps or 1440p. After the
    fix round (pickups scaled and lit, hung heads, the leaves after the
    shadows), bil at 1080p, two alternating runs (`work/o10/fps-fix1/`):
    gta3 119.8 (119.6) / 110.3 (107.2), tiles 110.5 (107.4) / 113.4
    (106.8), GPU 1.29 / 1.36 against 1.43 / 1.45 ms a flip: no change.
  - *A 30-minute soak* (`work/o10/soak.sh`, `work/o10/soak2/`): wil at 1080p and
    `--fps 120` from a fresh session, walking and short drives by the clock,
    the level changed to bil at 1040 s, "3D objects" off at 600 s and 1500 s
    and on again at 660 s and 1560 s, cars, people, fire and objects GTA
    III. `leaks` every 5 minutes: 419 blocks / 20048 bytes at all six
    readings (the short run's toggles: the same at 90, 125, 160 and 195 s),
    no leak naming the game or the 3D view; footprint 692 to 1051 MB with no
    growth; no crash. The only chunk changes were the four switches (215
    chunks in wil, 73 in bil, 8 to 43 ms each): play changed none in 30
    minutes. A first soak (`work/o10/soak/`) gave the same `leaks` but never
    switched the option (the switches were out of time order in its key
    script); it was run again.
- **Limits of the objects.**
  - No lights yet: GTA III's lamps and the traffic light's lamps (the lit
    lens aside) light nothing; the 25 2dfx lights the converter reads stay in
    the cache for the night work.
  - The lamps that cannot stand (ste's and bil's tall ones, the 18 hanging
    from a girder, gantry or deck, the rest) are GTA III heads hung with no
    arm, no pole and no shadow at GTA2's place, GTA2's flat pole kept: a
    head hangs from nothing of GTA III's. Their light at night is the night
    work's.
  - The lamp tiles on beams and solid blocks hang under the beam or under
    the block's top: 53 of them hang inside a see-through block standing on
    the ground (`work/o12/noroom53.txt`), the owner's to look at.
  - The night's (the sky's) limit: a hung head whose light is more than two
    levels over the ground at its point gets a corona and no pool of light
    (`v3d_shadow_mesh` looks two levels down): wil 197, ste 446, bil 504 of
    the hung heads, Task 11's and Task 12's (the log's "heads too high for a
    light pool").
  - The traffic light: in bil 6 of the 10 met have no pole within reach and
    are GTA III's heads hung with no pole, seen from a distance only; a
    fitted one's blob shadow is the box of pole and arm, a strip under the
    arm, not a pole's shadow.
  - The pickups' light is fixed: they take no lid level, tint or night. A
    pickup's size grows to its kind's largest card the first time the kind
    is seen turning in a level (after a frame or two of its spin), then holds.
    The token is `package1`, GTA III's hidden package; GTA III's
    `bonus` (its logo) was compared offline and the table left as it is.
  - Only the props' see-through materials wait for the blob shadows; a loose
    object's own (few have any) are still drawn before them.
  - Kind 149 (frame 0), met in ste and bil, moves with the traffic (one
    stopped short of a red light), so it rides with a car; it is not
    identified, and is drawn as its own card laid flat (a decal), as the
    bollard (kind 2) is; neither was captured close.
  - Bullets in flight (kinds 254, 265) are the shots work's tracer with "3D
    effects" on GTA III; their hits (kind 120) stay GTA2's cards.
  - The camera can pass through a GTA III crown (the leaves then fill the
    view); lamp posts and trees have no shadow.

**Known limits.**
- People stand upright as flat cards showing their top-down art (a walking
  sprite seen from above), facing the camera; there is nothing else to
  stand. With `peds3d=gta3` and your own converted cache the standing,
  walking and running ones are GTA III models (above).
- A car's height is invented: a box 0.3 block high under its sprite (the game
  keeps none).
- No dynamic lights in 3D: the lids and sides take the game's light levels,
  the sky and fog the scene's ambient; headlights and explosions light
  nothing.
- Sprites pop in and out at the widened rectangle's edge, softened by the
  1.5-block fade.
- At 120 FPS the rate falls short (above); at 60 it holds. The `--fps`
  layer's own frame evenness, 3-4 ms off a steady motion at 60 and 120
  (`gta2_fps.c`'s blend clock), is the 2D picture's as well; the 3D camera
  adds nothing to it.
- Slopes 1-44 do not follow their tiles' flip and rotation on their sides,
  nor pair a flat side (their drawers, `sub_00471CE0` and those of
  `sub_0046EF10`, are listed, not ported).
- A flat side's reverse stands 1/256 block inside its block to lose the tie
  with its neighbour, as the game draws the nearer block first; measured on
  one case (bil's rose windows).
- Colour 5's flashing arrows were never seen live; their rule (remap 7 while
  the counter % 6 < 3, `0x004C82E2`..`0x004C8309`) is unit-tested only.
- No night level was reached (the ambient read 1.00 in wil, ste and bil), so
  the dark sky and fog are unverified below 1.00.
- HD tiles in 3D are unit-tested only (`gta2_view3d_tiles_test`); no pack on
  this machine.
- GTA3's controls (C), and the rest of mode B beyond the cars, the people,
  the fire, the shadows and the street objects (the rest of the effects, the
  night), are future work, and need the player's own copies of those games
  (the cars are described above; design in
  [the GTA3 cars design](superpowers/specs/2026-12-10-gta2-3d-cars-gta3-design.md)).

**Levers.** `GTA2_3D_CHECK=topdown` (`GTA2_3D_TOPDOWN_DUMP=DIR`,
`GTA2_3D_TOPDOWN_DUMP_AT=a,b` write the pictures), `GTA2_3D_NO_TILES=1`,
`GTA2_3D_RECT_F=N` (1 to 8), `GTA2_3D_CAM_LOG=1` (the camera every frame: eye,
target, and the target's Ang16 with the heading and yaw it became),
`GTA2_3D_ARROW_LOG=1` (the manager's arrows and their targets).

## Why MGL works here

Three things the Windows bringup found were fixed there by the host's own
shims, and are answered structurally here:

- MGL requires DirectDrawCreate **and** DirectDrawCreateClipper from
  ddraw.dll (win32hle now exports the second), or it never registers its
  window class -- and with no class, no WndProc, and no keyboard.
- MGL subclasses the game window with `SetWindowLongA`; in win32hle's
  window manager a WndProc is a guest address, so the 1997 code never runs
  raw as it did on Windows.
- The registry the game cannot start without is seeded by the host, as the
  Windows host's bridges answer it.
