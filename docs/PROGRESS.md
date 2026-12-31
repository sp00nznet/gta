# Progress Detail

Phase-by-phase checklist. The README carries the summary; this is the long form.

## GTA2 in 3D — 10 December 2026

An optional third-person view of GTA2's city (`--3d`, `mode3d=on`, F10's 3D
view, F9 in the game), built from the game's own map, tiles and sprites; the
default stays the original 2D, and with 3D off every hook only tests a flag.
The long form is in docs/macos.md ("GTA2 in 3D") and the GTA2 audit.

- [x] The city from the map in memory: lids, sides by the game's rule, slopes, partial blocks, codes 62/63, animated tiles; read again on a level change
- [x] Sprites captured from d3ddll's quads: cars as boxes 0.3 block high with their second image unlit, people and objects upright; the mission arrows drawn over their targets
- [x] A chase camera on the game's time, with a head-height collision ray, snapping on a respawn (deaths and busts seen, no swoop) or a level change
- [x] The render rectangle widened 4 times for the draw only (the logic camera untouched); x5 and x6 measured and not taken
- [x] Top-down check against the game's own 2D: steady views 0.07-0.58%, first windows 0.62-1.22%, car tops 0.25-0.98%
- [x] The logic untouched: the walk and drive replays with F9 pressed six times, 0 ticks differ
- [x] The rate at 1080p, 1440p and 4K in wil, ste and bil: 60 FPS held except in wil's drive (at 4K: 47-50 frames a second in 3D, 53-54 in 2D, both losing half a second to the radio's stream decoded on load); the 30 ticks held throughout
- [x] A 40-minute run at 1080p and 120 FPS with 3D on, wil then bil (the city changed from the menu), and 25 minutes with 3D off: `leaks` 419 blocks at every reading in both, no crash
- [x] Every target built (GTA1 links again), the full CTest suite, a GTA1 start
- [x] The map's change check made cheap and spread over the tick's draws: at 120 FPS ste at 4K went from 99-106 frames a second (lowest windows 79-82) to 117-118 (115-116), wil at 1080p from 110 (87-89) to 115 (107-108)
- [ ] 120 FPS in 3D held everywhere: the game's sprite drawer for the wider rectangle still costs three times its 2D share
- [ ] A night level; colour-5 arrows live; HD tiles from a real pack
- [ ] Slopes 1-44: their sides' flip, rotation and flat pairs
- [x] GTA III cars for the 3D view, from the player's own GTA III (Xbox) disc (`tools/gta3_xbox_cars.py convert`, `[game] cars3d=gta3|boxes`, F10 "3D cars"): models fitted, pitched, heading from the corners, wheels steering; replays 0 ticks differ and `leaks` 419 in both modes (the replay runs' figure; the 30-minute soak read 418, flat), the rate unchanged at 60 fps and at 1440p and 3-4 fps lower at 1080p/120 in ste and bil (lowest windows 108 vs 119); rate and soak measured with the earlier 60-key table, not re-measured with the 73-key one (docs/macos.md); no doors or lights (dents and fire: the next item); all 83 car keys have a model (the wrecks 72-81 as burnt civilian cars)
- [x] GTA III people for the 3D view, from the same disc (`tools/gta3_xbox_peds.py convert`, `[game] peds3d=gta3|sprites`, F10 "3D people"): skinned models with GTA III's walk, run and idle clips, drawn where the sprite is and turned by its own angle (one clock with its place at 60 and 120 FPS); replays 0 ticks differ (walk 1037, drive 1483, both options, F9 six times, the option toggled twice); `--fps 120` at 1080p 115-120 frames a second and no cost against the sprites, at 4K (wil's drive and bil, three runs per option) 113-119 and the two options within 0.3 of each other; a 30-minute soak with a city change: `leaks` 418 blocks flat at six readings, no crash (docs/macos.md, the audit). Stage-1 limits: only standing, walking and running are models (the player is a sprite while firing), no drivers, no weapons in hand, GTA2's walk plays brisk (about 1.9x) with a slight slide past the rate clamp, peds with no table match stay sprites (SWAT/FBI/army, ste's gang record 4), gang looks chosen by eye
- [x] GTA III fire and wrecks for the 3D view (`[game] fx3d=gta3|sprites`, F10 "3D effects"; needs the v2 cache, so run the converter again): cars dented by stage and charred once wrecked, GTA III smoke and fire from the engine, GTA2's own smoke, fire, explosions and flames drawn as GTA III's, the wrecks the game places (keys 72-81) always charred and dented; replays 0 ticks differ on three routes, both options; fps at the fire route's explosion at 120 fps: 1080p 119 in both modes, 4K 64-70 (gta3) against 62-64 (sprites), the lows before it the 3D view's own; a 30-minute soak with a city change (wil to bil): `leaks` 419 / 20048 bytes at all six readings, footprint 680-875 MB with no growth, but only one explosion in it (the tick script cannot be looped across a level restart, the rocket volleys did not fire) (docs/macos.md); limits: a burning person's flame is one narrow flame, charring is near black, no placed wreck was met in play, particle tuning was by eye
- [x] GTA III shadows for the 3D view (same `fx3d=gta3|sprites`, F10 "3D effects"; needs the cars cache converted again, `tools/gta3_xbox_cars.py convert` now also stores `shad_car` and `shad_ped`; an old cache logs one line and keeps the rectangle): GTA III's soft `shad_car` under every GTA III car model and `shad_ped` straight under every GTA III person, in place of the hard black rectangle; replays 0 ticks differ (walk 1037, drive 1483, fire 1661/1712, both options; again on the final build), `leaks` 419 / 20048 bytes unchanged; each piece of the shadow on its own block's ground, so it bends over a ramp's crest and foot instead of sinking or floating (unit tests, and a van captured driving up a wil ramp); fps at `--fps 120` with the shadows alone switched (same binary, fire and smoke on in both, wil and ste, 1080p and 4K, three alternating runs each): 7 of 12 pairs within 0.7, 4 higher with the shadows, 1 lower (one window), GPU time a flip within noise, so no cost shown, a few fps at 4K in ste not ruled out; the first table switched all of "3D effects" (fire and smoke too), and there wil read higher with sprites in all six pairs (9.1 and 11.3 fps on the means) with GPU time equal (docs/macos.md, the audit); limits: no building shadows, no sun offset, fixed midday strength, none for street objects yet, a person's shadow faint on dark asphalt, no capture of a car in a jump
- [x] GTA III street props for the 3D view, from the same disc (`tools/gta3_xbox_props.py convert`, `[game] props3d=gta3|tiles`, F10 "3D objects"): stage 1 the lamps (GTA2's lamp tiles as GTA III posts on the pavement, GTA2's pole hidden with them), stage 2 the trees (one GTA III broadleaf tree per GTA2 crown, the canopy and its spire pyramid hidden with it: wil 72, ste 364, bil 119, none refused), stage 3 the loose objects (cones, bins, boxes, barrels, hydrants, benches, barriers, phones, the traffic light fitted to the crossing with its lit lens, spinning pickups, flat remains as decals, a GTA III blob shadow under each model); placed wil 775, ste 366, bil 182 in 3.0-3.8 ms; two defects found in the captures and fixed with tests: 18 lamps hanging from a girder, gantry or deck no longer get a GTA III post through it (bil's railway girder), and the spire over each canopy goes with the tree; replays 0 ticks differ (walk 1037/986, drive 1483/1483, gta3 and tiles, F9 six times and the option switched twice); `--fps 120` gta3 against tiles in wil, ste and bil at 1080p and 4K (three alternating runs) within 2.1 fps on the means, gta3 higher in all six rows, GPU time equal: no cost shown; `leaks` 419 / 20048 at four readings with the option switched and at six over a 30-minute soak with a city change and four switches, footprint flat, no crash; 0 chunk changes in play, so the re-placement never ran (docs/macos.md, the audit); the owner's rulings then applied: the pickups scaled to GTA2's image and lit by a fixed light of their own, the traffic lights past the pole's reach (bil's six) GTA III's heads hung with no pole, the trees' leaves drawn after the blob shadows (people behind a crown no longer show through it), and a loose object on a ramp raised to its surface (the ste cone route's knocked cone was buried); the cone route replayed 0 ticks differ (2745 and 2797); then (the owner's "3D pendurado", 2026-12-12) every lamp tile the fit refuses (tall, hanging, over the road) hung as a GTA III lamp head at GTA2's exact place with no new pole, GTA2's own pole kept: wil 210 hung, ste 434 (851 heads, ste 96 hangs two), bil 334 (542 heads), no floating lamp tile left and none refused; then (the owner's "Embaixo da viga", 2026-12-12) the 451 lamp tiles painted on a beam or a solid block (wil 58, ste 25, bil 368) hung too: under the beam (wil 11, bil 274: bil's 591 beams over the road, two heads a cell) or under the block's top (wil 47, ste 25, bil 94: open lids and slopes, GTA2's pole column tops, 53 see-through blocks on the ground), heads wil 58, ste 47, bil 682, their flat lamp tile hidden and their light the road's, none kept, Task 11's counts unchanged, no lamp tile left 2D on any map; at night each head under bil's beams has its corona and its pool on the road; `--fps 120` bil 1080p gta3 against tiles within each mode's run-to-run spread, `leaks` 419 / 20048; limits: the hung heads have no arm, no pole and no shadow, the highest hung heads (wil 197, ste 446, bil 504, more than two levels over the ground) light a corona at night and no pool, the pickups' light ignores the lid and the night, kind 149 unidentified, bullets left to the shots work

- [x] GTA III street props for the 3D view, from the same disc (`tools/gta3_xbox_props.py convert`, `[game] props3d=gta3|tiles`, F10 "3D objects"): stage 1 the lamps (GTA2's lamp tiles as GTA III posts on the pavement, GTA2's pole hidden with them), stage 2 the trees (one GTA III broadleaf tree per GTA2 crown, the canopy and its spire pyramid hidden with it: wil 72, ste 364, bil 119, none refused), stage 3 the loose objects (cones, bins, boxes, barrels, hydrants, benches, barriers, phones, the traffic light fitted to the crossing with its lit lens, spinning pickups, flat remains as decals, a GTA III blob shadow under each model); placed wil 775, ste 366, bil 182 in 3.0-3.8 ms; two defects found in the captures and fixed with tests: 18 lamps hanging from a girder, gantry or deck no longer get a GTA III post through it (bil's railway girder), and the spire over each canopy goes with the tree; replays 0 ticks differ (walk 1037/986, drive 1483/1483, gta3 and tiles, F9 six times and the option switched twice); `--fps 120` gta3 against tiles in wil, ste and bil at 1080p and 4K (three alternating runs) within 2.1 fps on the means, gta3 higher in all six rows, GPU time equal: no cost shown; `leaks` 419 / 20048 at four readings with the option switched and at six over a 30-minute soak with a city change and four switches, footprint flat, no crash; 0 chunk changes in play, so the re-placement never ran (docs/macos.md, the audit); the owner's rulings then applied: the pickups scaled to GTA2's image and lit by a fixed light of their own, the traffic lights past the pole's reach (bil's six) GTA III's heads hung with no pole, the trees' leaves drawn after the blob shadows (people behind a crown no longer show through it), and a loose object on a ramp raised to its surface (the ste cone route's knocked cone was buried); the cone route replayed 0 ticks differ (2745 and 2797); then (the owner's "3D pendurado", 2026-12-12) every lamp tile the fit refuses (tall, hanging, over the road) hung as a GTA III lamp head at GTA2's exact place with no new pole, GTA2's own pole kept: wil 210 hung, ste 434 (851 heads, ste 96 hangs two), bil 334 (542 heads), no floating lamp tile left and none refused; limits: no lights yet (the 25 2dfx lights kept in the cache for the night), the hung heads have no arm, no pole and no shadow, the lamp tiles painted on a block with sides, a slope or a ground type (not floating lids: wil 58, ste 25, bil 368, mostly bil 576 on beams) are not placed and stay tiles, the pickups' light ignores the lid and the night, kind 149 unidentified, bullets left to the shots work
- [x] GTA III trains and trucks for the 3D view (needs the cars cache converted again): four models cut from the disc's own (`tools/gta3_xbox/derived.txt`), `train_s` (the subway carriage shortened by a closed cut, 11.6 long) for the carriages and the locomotive, `train_flat` (that carriage above its floor erased) for the flat wagon and the transporter, `linerun_cab` and `linerun_box` (the Linerunner split at its cab) for the truck cabs and the tanker/container trailers; the table's `or=` keeps an older cache on the earlier stand-ins (never a box) and `at=front|back` puts the short box against the hitch; seen at ste's station (carriages end to end, no seam at the cut), the cabs in ste and bil, bil's transporter as the flat wagon (and GTA III's baggage cart compared there, not chosen); replays 0 ticks differ between GTA III models and boxes (walk 986, drive 1431, the ste route past the trains 2777); `leaks` 419 / 20048 with GTA III models and 417 / 19904 with boxes, the 2 blocks in one of the system's XPC cycles, none naming the game; `--fps 120` at 1080p in wil 112.5-116.1 with the new cache against 112.5-114.9 with today's (docs/macos.md, the audit); limits: the box trailers fill about 0.74 of their 2.0 blocks (true scale), the locomotive is a carriage, the Box Car stays the Securicar, and not seen in any scripted run: an articulated truck (the joint, `at=front`), a car on the transporter, wil's train ramp and tunnel curve, a train wreck
- [ ] GTA3 controls (C) and the rest of mode B (the rest of the effects, the night), from the player's own copies

## Native macOS GTA2 update — 27 November 2026

The checklist below includes the earlier Windows bring-up history. GTA2 is no
longer blocked on the local macOS target: the freeware EXE and its video/renderer
DLLs execute as native ARM64, using Metal or software rasterization.

- [x] Recover three constructor callbacks and one array destructor from the original PE
- [x] Apply the original display-gamma ramp, with pixel and guest-ABI tests
- [x] Verify scripted walking, attack input, pause/resume and two gameplay/menu cycles
- [x] Save at the church and load the original status save, with Metal and software
- [x] Isolate graphical audits in private game/host copies and check source player hashes
- [x] Run six CTest checks and a 30-second GTA1 city regression smoke
- [x] Verify driving with observed vehicle motion and an exit back to walking (`classic-driving`, by world tick: out of the church garden by a route read off the map, into a stopped car, six blocks south, out again; identical tick for tick in two runs and with Remastered on)
- [x] Verify the church status save after starting a fresh host process (software save → Metal load)
- [x] Metal shows each flip's own frame (it showed the previous one: a tick of latency)
- [x] Remove the GPU readback/CPU pack/SDL upload from normal Metal presentation: frames drawn from the GPU into SDL's Metal frame, lazy locks; colour fills on the GPU; 0 bytes through memory and 0 GPU waits in the city and the menu
- [x] Frame-time percentiles, GPU time and memory footprint per 5 s (`HLE_METALSTATS`)
- [x] 720p, 1080p, 1440p, 4K and 5K smoke-tested on Metal; any `--res` up to 8192x8192 offered
- [x] d3ddll's screen table relocated: past 1710 lines it overwrote the lights table
- [x] Window tests: full screen, windowed, sizes, Retina, direct presentation throughout (`window-modes`)
- [x] Optional Hor+ widescreen (`--widescreen`, F10): HUD anchored, camera arithmetic checked bit for bit with it off; it widens the game's own on-screen area by design
- [x] Replay by world tick (`GTA2_TICK_KEYS`, `replay-walk`, `tools/compare_gta2_replay.py`): same build identical tick for tick and frame for frame; Metal and software match at the same tick
- [x] 60 / 120 FPS interpolated (`--fps`, F10), the 30 Hz tick untouched: replay identical at 30, 60 and 120
- [x] Status saves written whole: a temporary file renamed over the save (killed before the rename, the old save stays byte for byte)
- [x] HD pack v1, tiles (`--hd-pack`, `tools/gta2_hd_pack.py`): identity from the game; an identity pack draws the same picture
- [x] HD pack: sprites and font glyphs (default and exported remaps); the style recognised by its PALX
- [x] HD pack memory: measured (a whole x4 style is 357 MB of images) and capped, LRU at 256 MB by default (`GTA2_HD_BUDGET_MB`); pictures identical with images let go and read again
- [x] HD pack: deltas (lights, doors, damage) for sprites in the default palette, checked against the originals; remapped cars with deltas stay original
- [x] HD pack: deltas for remapped cars (`delta/SSSS/NN/remap-NNN`, exported with `--remap car:N`): the remap's sprite and deltas, chosen by the palette the game records and checked against the originals in that palette
- [x] Picture presets Classic / Enhanced / Remastered (`--preset`, F10): sharpen, contrast, saturation, vibrance, vignette; Classic exact
- [x] LUT colour grading (`--lut`, .cube) and FXAA (`--aa fxaa`, F10)
- [x] 4K at 120 FPS steady: above 30 FPS the presenter shows the newest finished frame instead of waiting on the GPU (120.0 shown/s in 3 of 3 runs; one refresh of display latency)
- [x] Bloom (`--bloom`, in Remastered): from the world alone, before the HUD; ~0.3 ms at 4K
- [x] Dynamic lighting per pixel (`--lighting pixel`, Enhanced/Remastered): d3ddll's own light formula at each pixel; checked against its corner colours (worst 1 level in ~1M channels); off = identical to the original
- [x] Resampling on the GPU (`--scaler lanczos|metalfx`, F10's Resampling): Lanczos-3 to the window's size (supersampling: `--res` above the window, e.g. 5120x2880 for 2x at 1440p), MetalFX spatial upscaling when enlarging; checked against the CPU in the game (worst 1 level); off = identical; 4K to 1440p at 120 FPS steady
- [x] SMAA 1x (`--aa smaa`, F10's Anti-aliasing): a port of SMAA (MIT) to Metal, on the world before the HUD (the HUD keeps its pixels); lookup textures generated, identical to the published ones; off = identical
- [x] Soft shadows (`--shadows soft`, in Remastered): sprites' shadows (black, alpha 0xA0) get a penumbra inside the original edge; off = identical
- [x] Ambient occlusion (`--ao`, in Remastered): SSAO from the distance the engine gives each vertex (1 / rhw, in blocks), at the foot of walls; off = identical; 4K at 120 FPS with everything on
- [x] Camera distance (`--view 1.0..1.5`, F10's View, at once): the game's own zoom, further back; 1.0 identical; like widescreen it widens what counts as on screen
- [x] Independent HUD scale (`--ui-scale 0.5..1.5`): kept at the screen's edges; larger only as far as the layout fits; 1.0 identical
- [x] HD pack coverage: remapped sprites (people, the player) now get HD inside the city (their registrations came before the district's style was recognised); every texture drawn in the city has a pack identity except the ones the game redraws; particles are ordinary sprites
- [x] Anisotropic filtering (`--aniso 2..16`, opt-in): taps along a pixel's longer extent in the texture; off = identical
- [x] Optional modern lettering (`tools/gta2_font_pack.py`, pack profile font-restyle-v1): the game's fonts drawn anew with a macOS font, in each glyph's cell, baseline and colours, accents included
- [x] GTA1 on macOS: picture presets, FXAA, LUT and the GPU scaler on its finished frame (`--preset`, `--aa fxaa`, `--scaler`, `--lut`, F10), GTA2's presenter; off = screen.c's path; the GPU path with no effect identical to screen.c's conversion
- [x] GTA1 on macOS: 60 and 120 FPS (`--fps`, F10), frames of the host's own between the city's 23.3 steps, camera and objects blended; each such frame a transaction on `.data`, checked to leave it as it was
- [x] GTA1 on macOS: at 60 and 120 FPS the ground no longer breaks (the cache of turned tiles and its table kept together, checked), the game keeps its 23.3 steps a second and the camera moves evenly (off a steady motion by about 1 ms a frame at 4K, 7 before)
- [x] GTA1 on macOS: the city's three fills (faces, walls, polygons with their blend) modelled exactly, as spans each pixel of which follows from a closed form; 2.1 billion pixels checked against the game, none different
- [x] GTA1 on macOS: the city drawn on the GPU from those spans (`GTA1_GPU_CHECK`), 2300 frames the same as the game's to the pixel at ~1.5 ms each
- [x] GTA1 on macOS: `--gpu-city`, the GPU drawing the city in place of the fills, straight into the frame's memory: 4K at 60 frames a second (the software fills: 20)
- [x] GTA1 on macOS: texture filtering on the GPU (`--filter smooth`, F10), the drawn pixels still the game's; 4K at 60
- [x] GTA1 on macOS: HD block tiles and sprites (`--dump-tiles`, `--hd`), named by content (tiles in any orientation), coloured by the game's CLUTs; 4K at 57-60
- [x] GTA1 on macOS: SMAA and bloom on the city alone (`--aa smaa`, `--bloom`, Remastered), the city copied before the HUD (`sub_00483390`) and the frame composed again with its HUD exact
- [x] GTA1 on macOS: F10's Bloom (the picture's, off, soft, medium, strong), at once and remembered; bloom on lights alone looked at and not done, the style marking no texel as a light
- [x] GTA1 on macOS: the HUD enlarged in whole pixels (`--hud auto|2|3|4`, F10's HUD size), each element from the edge it lies at; checked to the pixel against a reference at 1080p and 4K; 4K at 60 with it
- [x] GTA1 on macOS: the HUD enlarged by Scale2x / Scale3x (`--hud-filter smooth`, F10's HUD filter), checked to the pixel at 2x, 3x and 4x
- [x] GTA1 on macOS: the HUD's letters drawn anew from a font in the game's style (`--hud-text hd`, F10's HUD text), outline and gradient kept; each glyph checked to be the game's, 4K at 60 with it, no leak
- [x] GTA1 on macOS: the menus' letters drawn anew too, the frame with its effects enlarged as screen.c would first enlarge it, checked to the pixel outside the letters; each game font drawn in the macOS face that covers it best (Arial Rounded, Krungthep, Verdana Bold), its shadow or outline kept
- [x] GTA1 on macOS: gamma (`--gamma`, F10's Gamma) through the presenter's display table, checked to the pixel in the game; F10's picture items under test (`gta_menu_picture_items`)
- [x] GTA1 on macOS: any resolution up to 8192x4096 (`--res`, F10): 5K and 32:9 in place of the nearest of MGL's eight records, listed by DirectDraw too; the GPU's city the same as the game's at 5120x1440 and 5K; 5K at 57-60 with `--gpu-city --fps 60`
- [x] GTA1 on macOS: progress saves (`PLAYER_A.DAT`) written into the overlay after a game and read back by the next run; better shadows looked at and not done (painted in the tiles; no sprite shadows)
- [x] GTA1 on macOS: anisotropic filtering and mipmaps looked at and not added: the city's textures are drawn at 1:1 or larger (0.04% of pixels minified at 1080p; 1.1% more than 2:1 at 720p zoomed out to 45%)
- [ ] MetalFX temporal (needs motion vectors and depth the engine does not give)
- [x] GTA1 on macOS: 40 minutes at 4K with every option on: no fault, leaks flat at 426 blocks, footprint flat, 58-60 FPS
- [ ] Validate missions, physical gamepad input, extended stability and visual parity

See [the macOS audit](gta2-remaster-audit.md) for measured scope, evidence,
remaining limitations and the roadmap. These checks do not establish completion
of the remaster, all missions, or a full-world save snapshot.

## Phase 0: Reconnaissance

- [x] Obtain game files (GTA1, GTA2, London 1969, London 1961)
- [x] Extract the GTA1 Windows executable from its InstallShield installer
- [x] PE analysis of all five executables
- [x] Collect the official Rockstar freeware releases
- [x] Compare executables across all games

## Phase 1: Disassembly

- [x] GTA1: recursive-descent disassembly of the 676 KB `.text` section
- [x] London 1969: disassembly of the 989 KB `.text` section -- 2,137 functions
- [x] Call graph generation
- [x] Jump-table recovery, including biased and padded table starts
- [x] Unaligned data scan for code pointers (GTA1's handler table starts at 0x4B4AD1)
- [x] Immediate-operand seeding for callbacks named only by `push 0x48d4e0`
- [ ] London 1961 disassembly
- [x] GTA2 freeware disassembly for the native macOS target (see update above)

**Relifted on pcrecomp main (November).** `tools/lift.py` runs pcrecomp's own
`disasm32` catalog and `drive32` lifter -- no IDA, no hand-run discovery rounds.
GTA1: **6,625 entries** (2,203 lifted bodies, 4,422 alias stubs for entries
inside another body), 95.7% of `.text` covered, 0 errors, 12 minutes.

The August lift had 2,590 functions from five hand-run discovery rounds and
took about an hour. All but 176 of them are in the new catalog; those 176 start
in the middle of another instruction (0x401921 is inside the `mov` at
0x40191F), so dropping them is a fix.

## Phase 2: Classification

- [x] IAT call analysis: 28 functions call imports, 1,869 are pure game logic
- [x] Identify Miles Sound System wrappers
- [x] Identify Smacker video wrappers
- [x] Identify GDI/rendering functions
- [x] Identify KERNEL32/CRT callers
- [ ] Deep classification (CRT vs custom, via pattern matching)
- [ ] Identify the SciTech MGL rendering functions (embedded, not via IAT)

## Phase 3: Code lifting

- [x] GTA1: **6,625 entries, 449,254 lines of C, 0 errors** (August: 2,590 functions, 952,581 lines)
- [x] London 1969: 3,813 functions, 0 errors (2,137 before the discovery fixes)
- [x] Global register model (`eax`-`esp`, plus global `ebp`)
- [x] Memory access via VA translation (`ADDR()` / `MEM32()`)
- [x] Dispatch table for indirect calls
- [x] Import bridge stubs for all 166 imports
- [x] Correct function entry blocks
- [x] Flags evaluated correctly across basic blocks
- [x] London 1969 re-lifted on the current toolkit: **3,813 functions**, 0 errors
- [x] London 1969 on pcrecomp main: **9,954 entries** (5,150 bodies), 75.8% of `.text`, 0 errors, 4 minutes
- [x] London 1969 in game: its menu, `uk.cmp`, driving through West City
- [ ] London 1961 lifting
- [x] GTA2 EXE and video/renderer DLL lifts for the native macOS target

## Phase 4: Shimming

- [x] IAT bridge system -- all imports bridged with the correct stdcall convention
- [x] Miles Sound System to a waveOut software mixer (38 `AIL_` functions)
- [x] Sound effects audibly play; sample status derived from the mixer
- [x] Smacker shim (8 ordinals)
- [x] KERNEL32/USER32/GDI32/ADVAPI32 to real Win32 pass-through
- [x] WINMM to real Win32 joystick pass-through
- [x] DirectPlay: `IDirectPlay2A` over TCP (src/net/dplay.c), two-copy network game, loopback and LAN
- [x] Co-op on the campaign (`--coop`, src/net/coop.c)
- [x] DirectDraw shim: our own COM vtables, 75 slots
- [x] Registry shim for `HKLM\SOFTWARE\DMA Design\Grand Theft Auto`
- [x] Remaster: D3D11 presenter, 720p-4K Hor+, XInput pad, F10 settings (docs/remaster.md)
- [x] SDL2 windowing and input on macOS (the native hosts of GTA1 and GTA2)
- [ ] SDL2 windowing and input elsewhere (Windows is Win32 and D3D11)

## Phase 5: Build and run

- [x] CMake build system (MSVC 2022, Win32)
- [x] Runtime on the pcrecomp `recomp32` contract
- [x] Image maps at its original base `0x400000`
- [x] Entry through the lifted CRT startup: heap, stdio, locale and codepage
      tables, argv, environment, then WinMain
- [x] All 166 imports bound by name from the image's own import table
- [x] Game opens and reads its own data files
- [x] Window creation, cooperative level, display mode, primary surface
- [x] Palette creation and entries
- [x] Intro movie path
- [x] **First frames rendered -- the title screen**
- [x] Input delivered to the front end -- keys reach the game's WndProc and
      advance it from the title screen to the city-select map
- [x] Mission selection -- the menu sets the mission number and
      `sub_0044AB90` parses `mission.ini`
- [x] The city loads: `nyc.cmp` and `style001.g24` read in full
- [x] Starting the game
- [x] In-game rendering: the city at 320x200, through a primary and seven back buffers

## Phase 6: Playable

- [x] Keyboard input through to the game (default bindings from GTA Settings)
- [x] City map and style loading through the game's own path
- [x] Gameplay loop: walking, stealing a car, driving, traffic, the score
- [x] Quit prompt, results screen, back to the menu, clean exit
- [ ] Joystick: the code is there (`src/macos/gta_pad.c`, `src/remaster/pad.c`); no physical controller tried on macOS
- [x] Sound effects play (verified by mixer peak level)
- [x] Music plays: front-end theme and car radio (verified against the track files, correlation 1.000)
- [ ] Audio verified against the original
- [x] GTA1's progress saves, on macOS (above); not rechecked on Windows

## Known gaps

**London's music is CD audio.** London plays its soundtrack from the disc
through Miles' Redbook calls (`AIL_redbook_open`, `_set_volume`), which the
shim answers as "no CD tracks". The rip used here carries no audio tracks, so
there is nothing to play; with a disc image's tracks as files, Redbook could be
served from them the way GTA1's WAV streams are.

**Miles timers** fire only when the callback is the plain counter GTA1 uses
(`mov eax,[g] / inc eax / mov [g],eax / ret`); any other is reported and does
not run, since lifted code cannot run on a second thread.

**Rendering path.** On Windows frames go through the remaster's D3D11
presenter, and through `StretchDIBits` if Direct3D fails (docs/remaster.md). On
macOS they go through SDL's Metal renderer, with the city on the GPU as an
option (docs/macos.md).

**GTA2** is wrapped by TAC. pcrecomp's `emu_unpack.py` (pcrecomp#212) now
unwraps it by emulating the wrapper in Unicorn, without running it; the game
and its two renderer DLLs lift with 0 errors. The native macOS GTA2 port built on them is in the sections above and in docs/macos.md.
