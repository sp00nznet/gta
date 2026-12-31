"""GTA2's post-lift patches to the generated C (tools/patch_gen.py's shape,
GTA2's own -- never run GTA1's patch_gen on this lift: its patches are by
GTA1 address and would land here as corruption).

    py -3 tools/patch_gen_gta2.py [src/recomp/gen_gta2]

Hooks, at a function's top, written model-agnostically (g_eax/g_esp: at the
top of a body the globals still hold the entry state in both register
models). None today.

(sub_004C3910, the startup timing logger, was answered as a no-op here
while its popped esi came back garbage. The cause was the lifter's: the
TSC reader at 0x004C3850 brackets rdtsc with pushaw/popaw, which it
dropped, so the two stores meant for its own frame landed 16 bytes up on
the caller's saved esi and ebx. pcrecomp lifts the pair now.)
"""
import glob, os, re, sys

HOOKS = {
    # --widescreen, Hor+ (src/macos/gta2_widescreen.c): each acts only with the
    # option on a screen wider than 4:3; otherwise the original runs.
    # A camera's projection and view rectangle each frame (thiscall, ret).
    'sub_0041E7A0': 'extern int gta2_ws_camera(void); if (gta2_ws_camera()) { g_esp += 4; return; }',
    # The HUD's sprite and text primitives: x anchored to the real edges.
    'sub_004C71B0': 'extern void gta2_ws_hud(uint32_t); gta2_ws_hud(0xC);',
    'sub_004C7280': 'extern void gta2_ws_hud(uint32_t); gta2_ws_hud(8);',
    'sub_004BA2C0': 'extern void gta2_ws_hud(uint32_t); gta2_ws_hud(8);',
    # --fps 60/120 (src/macos/gta2_fps.c): the loop step, the draw, a sprite's draw.
    'sub_00462A30': 'extern void gta2_fps_step_begin(void); gta2_fps_step_begin();',
    'sub_00461960': 'extern void gta2_fps_draw_begin(void); gta2_fps_draw_begin();',
    'sub_004BE060': 'extern void gta2_fps_sprite(void); gta2_fps_sprite();',
    # Replay by world tick (src/macos/gta2_replay.c): the tick about to run.
    'sub_00445A20': 'extern void gta2_replay_tick(void); gta2_replay_tick();',
    # The rolling counters (money, multiplier, lives): the HUD's right group.
    'sub_0044B500': 'extern void gta2_ws_counter(void); gta2_ws_counter();',
    # A layer's block list holds 1500 and the adder stores at index count
    # unchecked (at 1500, on the count): a full list refuses more (thiscall, ret 8).
    'sub_0046BB90': 'extern int gta2_tile_full(void); if (gta2_tile_full()) { g_esp += 12; return; }',
}

# GTA2 in 3D (src/macos/gta2_view3d.m): its own entries, so that a lift patched
# before keeps each hook once (a second hook of one function goes after the first).
HOOKS_AFTER = {
    'sub_00461960': 'extern void gta2_view3d_draw_begin(void); gta2_view3d_draw_begin();',
    'sub_004BE060': 'extern void gta2_view3d_sprite(uint32_t); gta2_view3d_sprite(g_ecx);',
    # one of the HUD's arrows drawn (thiscall, ecx the arrow): which arrow the
    # triangles that follow are, inside sub_004C84C0's window (0x004CA4D8)
    'sub_004C82C0': 'extern void gta2_view3d_arrow_one(uint32_t); gta2_view3d_arrow_one(g_ecx);',
}
# Hooks taken out: removed from a lift patched before. sub_004C84C0 (the HUD's
# arrows) is not skipped: its draw writes the game's quad buffer and texture
# cache (sub_004CBA50), so it runs, and its triangles are dropped instead.
HOOKS_GONE = {
    'sub_004C84C0': 'extern int gta2_view3d_skip_arrows(void); if (gta2_view3d_skip_arrows()) { g_esp += 4; return; }',
}

# One lifted instruction, found by its address comment: (its code as lifted,
# the replacement). The replacements give the original operands unless Hor+
# applies.
LINES = {
    # sub_0047EF40, a status save (src/macos/gta2_saves.c): where its two ways
    # to the file name meet (a caller's name, or plyslot%d.svg formatted), ebx
    # names a temporary file instead; at the end it is renamed over the save.
    '0x0047EF7B': ('PUSH32(esp, esi);',
                   '{ extern uint32_t gta2_save_redirect(uint32_t); ebx = gta2_save_redirect(ebx); } PUSH32(esp, esi);'),
    '0x0047F0A4': ('RECOMP_FLAGS_OUT(); esp += 8; { RECOMP_REGS_OUT(); return; }',
                   '{ extern void gta2_save_commit(void); gta2_save_commit(); } RECOMP_FLAGS_OUT(); esp += 8; { RECOMP_REGS_OUT(); return; }'),
    # sub_004C2780, a sprite registered with its default palette (esi its
    # absolute index, edi its SPRX record, eax the descriptor): --hd-pack.
    '0x004C27DD': ('MEM32(ecx + esi * 4) = eax;',
                   '{ extern void gta2_hd_sprite(uint32_t, uint32_t, uint32_t); gta2_hd_sprite(esi, edi, eax); } MEM32(ecx + esi * 4) = eax;'),
    # sub_004C27F0, a remap registered (ebx the SPRX record, edi the remap, eax the descriptor).
    '0x004C2898': ('MEM32(edx + ecx * 4) = eax;',
                   '{ extern void gta2_hd_sprite_remap(uint32_t, uint32_t, uint32_t); gta2_hd_sprite_remap(ebx, edi, eax); } MEM32(edx + ecx * 4) = eax;'),
    # sub_0044B0C0, a car's sprite with deltas composed into a cache entry
    # (esi; its key just stored by sub_0044AF50): --hd-pack's damaged cars.
    '0x0044B1B6': ('ecx = esi;',
                   '{ extern void gta2_hd_composite(uint32_t); gta2_hd_composite(esi); } ecx = esi;'),
    # sub_004C2A00, instances of a sprite registered for the game to redraw
    # (ebx its pixels, eax the descriptor): --hd-pack (traced; see gta2_hd.c).
    '0x004C2A9A': ('MEM32(esi) = eax;',
                   '{ extern void gta2_hd_instance(uint32_t, uint32_t); gta2_hd_instance(ebx, eax); } MEM32(esi) = eax;'),
    # sub_004C3040, a tile registered (esi the tile, eax its d3ddll descriptor): --hd-pack.
    '0x004C3089': ('MEM32(edi) = eax;',
                   '{ extern void gta2_hd_tile(uint32_t, uint32_t); gta2_hd_tile(esi, eax); } MEM32(edi) = eax;'),
    # sub_0041EB70, a camera's viewport: HUD scale +0xA8 = H / 480, not W / 640.
    '0x0041EBBA': ('PUSH32(esp, edi);',
                   '{ extern uint32_t gta2_ws_hud_size(uint32_t, uint32_t); PUSH32(esp, gta2_ws_hud_size(esi, edi)); }'),
    '0x0041EBC2': ('MEM32(esp + 0x1C) = 0x280u;',
                   '{ extern uint32_t gta2_ws_hud_base(uint32_t); MEM32(esp + 0x1C) = gta2_ws_hud_base(esi); }'),
    # sub_0041E710, on the virtual screen: x within 320 -/+ 320 A.
    '0x0041E72E': ('PUSH32(esp, 0x005E3DC8u);',
                   '{ extern uint32_t gta2_ws_left_va(void); PUSH32(esp, gta2_ws_left_va()); }'),
    '0x0041E74E': ('PUSH32(esp, eax);',
                   '{ extern uint32_t gta2_ws_right_va(uint32_t); PUSH32(esp, gta2_ws_right_va(eax)); }'),
    # sub_00472110, the block renderer: the x half-range (esp+0x18) times A
    # and --view, the y half-range (eax, stored next) times --view.
    '0x004721C2': ('ecx = esp + 0x2C;',
                   '{ extern uint32_t gta2_ws_tiles_x(uint32_t); extern uint32_t gta2_ws_tiles_y(uint32_t); '
                   'MEM32(esp + 0x18) = gta2_ws_tiles_x(MEM32(esp + 0x18)); eax = gta2_ws_tiles_y(eax); } ecx = esp + 0x2C;'),
    # sub_00462A30, where the loop step's branches meet: --fps's extra frames.
    '0x00462B67': ('ecx = MEM32(0x671E9C);',
                   '{ extern void gta2_fps_step_end(void); RECOMP_REGS_OUT(); gta2_fps_step_end(); RECOMP_REGS_IN(); } ecx = MEM32(0x671E9C);'),
    # sub_0045A5A0, a frame's drawing: the world and its sprites are drawn,
    # the HUD (sub_004CA440) comes next. Bloom takes the world's bright parts here.
    # sub_004BE060, a sprite's draw: every way out (0x004BE0CB and 0x004BE0D3
    # jump here, 0x004BE562 falls through) before its one ret, 0x004BE56C.
    # GTA2 in 3D: the end of the sprite's own quads.
    '0x004BE563': ('edi = POP32_VAL(esp);',
                   '{ extern void gta2_view3d_sprite_end(void); RECOMP_REGS_OUT(); gta2_view3d_sprite_end(); RECOMP_REGS_IN(); } edi = POP32_VAL(esp);'),
    # sub_004CA440, the HUD: its arrows (sub_004C84C0) drawn. GTA2 in 3D: the
    # window in which their triangles are the arrows' (dropped from the 2D
    # picture when the 3D pass drew them).
    '0x004CA4D8': ('RECOMP_CALL(sub_004C84C0);',
                   '{ extern void gta2_view3d_arrows_begin(void); RECOMP_REGS_OUT(); gta2_view3d_arrows_begin(); RECOMP_REGS_IN(); } '
                   'RECOMP_CALL(sub_004C84C0); '
                   '{ extern void gta2_view3d_arrows_end(void); RECOMP_REGS_OUT(); gta2_view3d_arrows_end(); RECOMP_REGS_IN(); }'),
    '0x0045A619': ('ecx = MEM32(0x672F40);',
                   '{ extern void gta2_view3d_draw_end(void); RECOMP_REGS_OUT(); gta2_view3d_draw_end(); RECOMP_REGS_IN(); } { extern void gta2_world_drawn(void); RECOMP_REGS_OUT(); gta2_world_drawn(); RECOMP_REGS_IN(); } ecx = MEM32(0x672F40);'),
    # sub_004B92B0, screen-space sprites culled at 640 x 480: the real size.
    '0x004B9392': ('PUSH32(esp, 0x280u);',
                   '{ extern uint32_t gta2_ws_screen_w(uint32_t); PUSH32(esp, gta2_ws_screen_w(0x280u)); }'),
    '0x004B93C0': ('PUSH32(esp, 0x1E0u);',
                   '{ extern uint32_t gta2_ws_screen_h(uint32_t); PUSH32(esp, gta2_ws_screen_h(0x1E0u)); }'),
}

# Earlier replacements of a LINES entry, still in a lift patched before: taken as the original.
LEGACY = {
    '0x0045A619': ['{ extern void gta2_world_drawn(void); RECOMP_REGS_OUT(); gta2_world_drawn(); RECOMP_REGS_IN(); } ecx = MEM32(0x672F40);'],
}

# d3ddll.dll: gbh's screen table. MakeScreenTable (0x00E02690) writes a row
# pointer per screen line from 0x00E43F40; there is room for 1710 of them
# before gbh_AddLight's table at 0x00E459F8. The game calls it every frame
# with the screen's height, so past 1710 lines (4K: 2160) the row pointers
# overwrote the lights. Its writer and its one reader (gbh_PrintBitmap,
# 0x00E05855) use a host-allocated table instead (g_gta2_screen_table, 8192
# lines, gta2_main.c): the same rows for every height up to 1710, and no
# overrun above. These are the only two instructions naming 0xE43F40.
D3DDLL_EDITS = [
    ("eax = 0x00E43F40u; /* 0x00E026A7: mov eax, 0xe43f40 */",
     "eax = g_gta2_screen_table; /* 0x00E026A7: mov eax, 0xe43f40 (relocated, patch_gen_gta2.py) */"),
    ("eax = MEM32(edx * 4 + 0xE43F40); /* 0x00E05855: mov eax, dword ptr [edx*4 + 0xe43f40] */",
     "eax = MEM32(edx * 4 + g_gta2_screen_table); /* 0x00E05855: mov eax, dword ptr [edx*4 + 0xe43f40] (relocated, patch_gen_gta2.py) */"),
]
# --lighting pixel (src/macos/gta2_lighting.c): d3ddll's vertex lighting
# (sub_00E02A80) of a quad (sub_00E02CC0: esi the vertices, edx the shade)
# and a triangle (sub_00E04020: esi, edi), and the end of their draws.
D3DDLL_EDITS += [
    ("RECOMP_CALL(sub_00E02A80); /* 0x00E0319F: call 0xe02a80 */",
     "{ extern void gta2_light_prim(uint32_t, uint32_t, uint32_t); gta2_light_prim(esi, 4, edx); } "
     "RECOMP_CALL(sub_00E02A80); /* 0x00E0319F: call 0xe02a80 */"),
    ("RECOMP_ICALL(MEM32(ecx + 0x70)); /* 0x00E031BB: call dword ptr [ecx + 0x70] */",
     "RECOMP_ICALL(MEM32(ecx + 0x70)); { extern void gta2_light_done(void); gta2_light_done(); } "
     "/* 0x00E031BB: call dword ptr [ecx + 0x70] */"),
    ("RECOMP_CALL(sub_00E02A80); /* 0x00E0435D: call 0xe02a80 */",
     "{ extern void gta2_light_prim(uint32_t, uint32_t, uint32_t); gta2_light_prim(esi, 3, edi); } "
     "RECOMP_CALL(sub_00E02A80); /* 0x00E0435D: call 0xe02a80 */"),
    ("RECOMP_ICALL(MEM32(edx + 0x70)); /* 0x00E0437A: call dword ptr [edx + 0x70] */",
     "RECOMP_ICALL(MEM32(edx + 0x70)); { extern void gta2_light_done(void); gta2_light_done(); } "
     "/* 0x00E0437A: call dword ptr [edx + 0x70] */"),
]
# --hd-pack (src/macos/gta2_hd.c): d3ddll's upload of a texture descriptor
# (esi) into a cache slot (edi), in sub_00E02810.
D3DDLL_EDITS.append(
    ("RECOMP_CALL(sub_00E061D0); /* 0x00E02939: call 0xe061d0 */",
     "{ extern void gta2_hd_upload_begin(uint32_t, uint32_t); gta2_hd_upload_begin(esi, edi); } RECOMP_CALL(sub_00E061D0); "
     "{ extern void gta2_hd_upload_end(void); gta2_hd_upload_end(); } /* 0x00E02939: call 0xe061d0 */"))
# d3ddll's corner lighting (sub_00E02A80) in plain C, bit for bit the lifted
# code (src/macos/gta2_light_native.c, tests/gta2_light_native_test.c): it
# does the call and returns, or returns 0 and the lifted body runs it
# (GTA2_LIGHT_LIFTED=1, an alias entry, or a layout it cannot keep). The
# test copies the body out of the lift without this line
# (tools/extract_lifted_fn.py).
D3DDLL_EDITS.append(("void sub_00E02A80(void) {",
                     "void sub_00E02A80(void) { { extern int gta2_light_native(void); if (gta2_light_native()) return; }"))
# --hd-pack: a descriptor's palette changed, locked for writing, or freed.
for _fn in ("sub_00E03FC0", "sub_00E03F70", "sub_00E03D00"):
    D3DDLL_EDITS.append(("void %s(void) {" % _fn,
                         "void %s(void) { { extern void gta2_hd_desc_changed(uint32_t); "
                         "gta2_hd_desc_changed(MEM32(g_esp + 4)); }" % _fn))
# GTA2 in 3D (src/macos/gta2_view3d.m): gbh_DrawQuad (0x00E043D0, into
# sub_00E02CC0) drops a quad whose bounds lie off the screen
# ([0xE43E08..0xE43E14], the four tests at 0x00E02DDF..0x00E02E29, each to
# 0x00E031C5) before Direct3D sees it. While the 3D pass draws a frame's
# sprites, one inside a sprite's draw goes on to the capture instead (render
# only: the 3D view takes it and the 2D picture drops it, as every sprite in
# 3D); gta2_view3d_offscreen_kept() is 0 otherwise, and the jump is the
# original's.
for _at, _cond, _op in (("0x00E02DEA", "TEST_Z", "je"), ("0x00E02DFF", "TEST_NZ", "jne"),
                        ("0x00E02E14", "TEST_Z", "je"), ("0x00E02E29", "TEST_NZ", "jne")):
    D3DDLL_EDITS.append(
        ("if (%s(_flag_a, _flag_b)) goto L_00E031C5; /* %s: %s 0xe031c5 */" % (_cond, _at, _op),
         "if (%s(_flag_a, _flag_b)) { extern int gta2_view3d_offscreen_kept(void); "
         "if (!gta2_view3d_offscreen_kept()) goto L_00E031C5; } /* %s: %s 0xe031c5 (patch_gen_gta2.py: GTA2 in 3D) */"
         % (_cond, _at, _op)))
D3DDLL_DECL = "extern uint32_t g_gta2_screen_table;   /* patch_gen_gta2.py: gbh's screen table */\n"

out = sys.argv[1] if len(sys.argv) > 1 else os.path.join('src', 'recomp', 'gen_gta2')
done = 0
lines_seen = set()
for p in sorted(glob.glob(os.path.join(out, 'recomp_0*.c'))):
    s = open(p, encoding='utf-8', newline='').read()
    orig = s
    for fn, line in HOOKS.items():
        needle = 'void %s(void) {' % fn
        if needle in s and needle + '\n    ' + line not in s:
            i = s.index(needle) + len(needle)
            s = s[:i] + '\n    ' + line + s[i:]
            done += 1
    for fn, line in HOOKS_GONE.items():
        if '\n    ' + line in s:
            s = s.replace('\n    ' + line, '', 1)
            done += 1
    for fn, line in HOOKS_AFTER.items():
        needle = 'void %s(void) {' % fn
        if needle in s:
            i = s.index(needle) + len(needle)
            j = s.index('\n}\n', i)
            if line not in s[i:j]:    # anywhere in the body: it runs once
                k = i
                while s.startswith('\n    extern', k) or s.startswith('\n    { extern', k):
                    k = s.index('\n', k + 1)   # after the hooks already at the top
                s = s[:k] + '\n    ' + line + s[k:]
                done += 1
    lines = s.split('\n')
    for i, line in enumerate(lines):
        m = re.search(r'/\* (0x[0-9A-F]{8}): ', line)
        if not m or m.group(1) not in LINES or '/*' not in line:
            continue
        old, new = LINES[m.group(1)]
        code, comment = line[:line.index('/*')], line[line.index('/*'):]
        if code.strip() == new:
            lines_seen.add(m.group(1))
        elif code.strip() == old or code.strip() in LEGACY.get(m.group(1), ()):
            lines[i] = code[:len(code) - len(code.lstrip())] + new + ' ' + comment
            lines_seen.add(m.group(1))
            done += 1
        else:
            sys.exit('gen_gta2: %s is not the instruction expected; review the lift' % m.group(1))
    s = '\n'.join(lines)
    if s != orig:
        open(p, 'w', encoding='utf-8', newline='').write(s)
# The HUD primitives' call sites (--widescreen): this lift pushes no real
# return address (RECOMP_RETADDR 0), so each call says where it is from first,
# for gta2_ws_hud's anchor table.
HUD_CALL = re.compile(r'^(\s*)RECOMP_CALL\((sub_004C71B0|sub_004C7280|sub_004BA2C0)\); /\* (0x[0-9A-F]{8}): ')
hud_sites = 0
for p in sorted(glob.glob(os.path.join(out, 'recomp_0*.c'))):
    s = open(p, encoding='utf-8', newline='').read()
    lines = s.split('\n')
    changed = False
    for i, line in enumerate(lines):
        m = HUD_CALL.match(line)
        if m:
            lines[i] = (m.group(1) + '{ extern void gta2_ws_site(uint32_t); gta2_ws_site(%su); RECOMP_CALL(%s); } '
                        % (m.group(3), m.group(2)) + line[line.index('/*'):])
            changed = True
            hud_sites += 1
    if changed:
        open(p, 'w', encoding='utf-8', newline='').write('\n'.join(lines))
done += hud_sites
missing = set(LINES) - lines_seen
if missing and glob.glob(os.path.join(out, 'recomp_0*.c')):
    sys.exit('gen_gta2: instructions not found: ' + ', '.join(sorted(missing)))

d3d = os.path.join(os.path.dirname(os.path.normpath(out)), 'gen_d3ddll')
edits = 0
if os.path.isdir(d3d):
    found = set()
    for p in sorted(glob.glob(os.path.join(d3d, 'recomp_0*.c'))):
        s = open(p, encoding='utf-8', newline='').read()
        orig = s
        for i, (old, new) in enumerate(D3DDLL_EDITS):
            if new in s:
                found.add(i)
            elif old in s:
                s = s.replace(old, new)
                found.add(i)
                edits += 1
        if s != orig or any(new in s for _, new in D3DDLL_EDITS):
            if D3DDLL_DECL not in s:
                at = s.index('#include "recomp_funcs.h"\n') + len('#include "recomp_funcs.h"\n')
                s = s[:at] + D3DDLL_DECL + s[at:]
        if s != orig:
            open(p, 'w', encoding='utf-8', newline='').write(s)
    if len(found) != len(D3DDLL_EDITS):
        missing = [D3DDLL_EDITS[i][0] for i in range(len(D3DDLL_EDITS)) if i not in found]
        sys.exit('d3ddll: instructions not found (review the lift): ' + '; '.join(missing))
print('gta2 patches applied:', done, '; d3ddll edits:', edits)
