"""Post-lift patches to the generated C.

The lifted C is generated on the user's machine and never committed, so the
remaster's changes to the game's own code are applied here, after every lift,
instead of to any file of the game's. Two kinds:

  HOOKS   one line at the top of a function; the hook reads the function's
          arguments off the simulated stack (esp+4 is the first) and may
          change them.
  LINES   one lifted instruction, found by its address comment, replaced.
  TABLES  a table in the game's .data moved somewhere bigger.

Idempotent: re-run after every re-lift.

    py -3 tools/patch_gen.py [src/recomp/gen]
"""
import glob, os, re, sys

HOOKS = {   # function -> the line put at its top (GTA1 addresses)
    # FatalError: return instead of exiting under GTA_SOFT_FATAL.
    # g_esp/g_eax, not the esp/eax aliases: the hook runs at the very top of
    # the body, before RECOMP_REGS_LOCALS declares the l_* locals a
    # RECOMP_LOCAL_REGS build uses, and there the globals still hold the live
    # entry state in both register models.
    'sub_00422900': 'extern int recomp_fatal_soft(void); if (recomp_fatal_soft()) { g_esp += 4; return; }',
    # The remaster's resolutions (src/remaster/hires.c): MGL's mode sizes, as
    # the game's mode table sees them, and the in-game mode change.
    'sub_0048B770': 'extern int hires_mode_resolution(void); if (hires_mode_resolution()) { g_eax = 1; g_esp += 4; return; }',
    'sub_00414CC0': 'extern void hires_on_change_mode(void); hires_on_change_mode();',
    # set the mission number: --coop plays a network game on the campaign (src/net/coop.c)
    'sub_0044AB50': 'extern void coop_on_set_mission(void); coop_on_set_mission();',
    # the city's frame limiter, a spin on a 70 Hz timer's count: the macOS
    # host sleeps through it and presents the finished frame on its boundary
    # (src/macos/gta_hooks.c); the Windows host answers 0, the loop runs as is.
    'sub_0047DC80': 'extern int gta_frame_wait(void); if (gta_frame_wait()) { g_esp += 4; return; }',
    # sub_00430D40 draws a frame: the city (sub_004389F0), then the HUD over
    # it here (the score, the arrow, the pager). The macOS host may copy the
    # city out first, for picture effects on the world alone (src/macos/main.c);
    # the Windows host's hook does nothing.
    'sub_00483390': 'extern void gta1_world_drawn(void); gta1_world_drawn();',
    # the CRT's clock() (ms since start), which the city reads for its pager,
    # messages and other timers: the macOS host's replay by city frame
    # (src/macos/gta1_replay.c) makes it follow the frames; otherwise, and on
    # the Windows host, the original runs.
    'sub_0049CCB8': 'extern int gta1_clock(uint32_t *); if (gta1_clock(&g_eax)) { g_esp += 4; return; }',
    # each object the city draws (sub_0047C050, sub_0047C030's callback; its
    # argument holds x, y, z and the angle): the macOS host's 60/120 FPS
    # records its position, or blends it for a frame drawn between two of
    # the game's (src/macos/gta1_fps.c).
    'sub_0047C050': 'extern void gta1_fps_object(uint32_t); gta1_fps_object(MEM32(g_esp + 4));',
    # the 16-bit block-face fill: the macOS host's model of it, checked here
    # against the original under GTA1_RASTER_CHECK (src/macos/gta1_raster.c);
    # otherwise, and on the Windows host, the original alone runs.
    'sub_0049B328': 'extern int gta1_raster_face(void); if (gta1_raster_face()) { g_esp += 4; return; }',
    'sub_0049B778': 'extern int gta1_raster_wall(void); if (gta1_raster_wall()) { g_esp += 4; return; }',
    'sub_00496CF0': 'extern int gta1_raster_poly(void); if (gta1_raster_poly()) { g_eax = 0; g_esp += 4; return; }',
    # the city's draw begins: the GPU renderer's frame starts (src/macos/gta1_gpu.m)
    'sub_004389F0': 'extern void gta1_gpu_city(void); gta1_gpu_city();',
    # a tile copied into the cache of turned tiles: the GPU's copy of it is stale
    'sub_0049B044': 'extern void gta1_gpu_tile_written(uint32_t); gta1_gpu_tile_written(MEM32(0x004B8C5Cu));',
    # a glyph of the HUD's text blitted, 16-bit, whole or clipped: the macOS
    # host records it to draw the letter anew in HD (src/macos/gta1_text.m)
    'sub_00489683': 'extern void gta1_text_glyph(int); gta1_text_glyph(0);',
    'sub_004896D8': 'extern void gta1_text_glyph(int); gta1_text_glyph(1);',
    # the same for the front end's text in 16 bits (the menus, 640 pixels a row)
    'sub_004898AC': 'extern void gta1_text_fe_glyph(int); gta1_text_fe_glyph(0);',
    'sub_00489904': 'extern void gta1_text_fe_glyph(int); gta1_text_fe_glyph(1);',
}

LINES = {   # instruction address -> its replacement
    # The city's own draw in the frame loop (sub_004148A0), marked for the
    # macOS host's 60/120 FPS: the positions it draws are recorded there.
    '0x0041499E': '{ extern void gta1_fps_draw(int); gta1_fps_draw(0); RECOMP_CALL(sub_00430D40); gta1_fps_draw(1); }',
    # And the object attached to it (+0x50, the same layout), before
    # sub_0047C050 reads it.
    '0x0047C05F': 'esi = MEM32(edi + 0x50); { extern void gta1_fps_object(uint32_t); gta1_fps_object(esi); }',
    # The mode table keeps modes up to 1600 wide, 4:3 or 16:10: up to 8192
    # wide (5K, 32:9), any shape.
    '0x0041541E': 'if ((int32_t)ecx > 8192) goto L_004154B2;',
    '0x0041545A': '/* any shape (hires.c) */;',
    # The camera's projection scale is width * zoom / 320; Hor+ makes the
    # width the one a 4:3 frame of this height would have (hires.c).
    '0x0043BB10': 'extern uint32_t hires_view_width(uint32_t); edx = hires_view_width(ecx);',
    '0x0043C9A3': 'extern uint32_t hires_view_width(uint32_t); edx = hires_view_width(ecx);',
}

# A table the game keeps in .data, moved: the frame's row addresses, one per
# scanline, at 0x503228 with room for 1706 rows. 2160 rows ran over the mode
# table after it (0x504CD0). They live in hires.c's g_rows_va now.
TABLES = [
    (re.compile(r'\* 4 \+ 0x503228\b'), '* 4 + g_rows_va'),
    (re.compile(r'\* 4 \+ 0x503224\b'), '* 4 + (g_rows_va - 4)'),   # row[i - 1]
]
DECL = '#include "recomp_funcs.h"'

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join('src', 'recomp', 'gen')
done = 0
for p in sorted(glob.glob(os.path.join(out, 'recomp_0*.c'))):
    s = open(p, encoding='utf-8', newline='').read()
    orig = s
    for rx, new in TABLES:
        s, n = rx.subn(new, s)
        done += n
    if 'g_rows_va' in s and 'extern uint32_t g_rows_va;' not in s:
        s = s.replace(DECL, DECL + '\nextern uint32_t g_rows_va;', 1)
    for fn, line in HOOKS.items():
        needle = 'void %s(void) {' % fn
        call = line.split(';')[1].strip()        # what marks it as already applied
        if needle in s and call not in s:
            i = s.index(needle) + len(needle)
            s = s[:i] + '\n    ' + line + s[i:]
            done += 1
    lines = s.split('\n')
    for k, l in enumerate(lines):
        for addr, new in LINES.items():
            tag = '/* %s:' % addr
            if tag in l and new not in l:
                indent = l[:len(l) - len(l.lstrip())]
                lines[k] = indent + new + ' ' + l[l.index(tag):]
                done += 1
    s = '\n'.join(lines)
    if s != orig:
        open(p, 'w', encoding='utf-8', newline='').write(s)
print('patches applied:', done)
