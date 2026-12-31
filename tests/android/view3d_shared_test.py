#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md): the Vulkan 3D view calls the shared helpers the Mac's Metal view calls.

The 3D view's logic lives in shared C (src/macos/gta2_view3d_*.c, built into both); each view only wires it in.
A helper the Mac view calls and the tablet's does not is a feature the tablet lacks (the --fps car corners,
the pop-in fade, the 3D distance were each such a gap). For each pair below, both views must call it.
Run by tools/android/host_tests.sh; exit 1 with the missing calls.
"""
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VIEWS = {"Mac": "src/macos/gta2_view3d.m", "Android": "src/android/gta2_view3d_vk.c"}

# helper: what it brings
SHARED = {
    "v3d_spr_follow": "--fps 60/120: car corners carried to the sprite's blended place (gta2_view3d_spr.h)",
    "gta2_fps_sprite_tick": "--fps 60/120: the tick's place and angle the blend saved (gta2_fps.c)",
    "v3d_live_fade": "cars and people fade where the game makes and removes them (gta2_view3d_live.h)",
    "v3d_appear_frame": "the fade-in's frame bookkeeping (gta2_view3d_live.h)",
    "v3d_rect_game": "the game's own view rectangle, unwidened (gta2_view3d_live.h)",
    "v3d_dist_fog": "F10 > 3D distance: fog and draw distance (gta2_view3d_cam.h)",
    "gta_menu_gta2_dist3d": "F10 > 3D distance: the menu's choice (gta_menu.c)",
}


def calls(text, name):
    code = re.sub(r"/\*.*?\*/", "", text, flags=re.S)          # comments do not count
    code = re.sub(r"//[^\n]*", "", code)
    # a declaration or definition (a type before the name) is not a call
    code = re.sub(r"(?m)^\s*(?:extern\s+|static\s+)*(?:const\s+)?(?!return\b|else\b|case\b)[A-Za-z_]\w*[\s*]+" + name + r"\s*\(", "", code)
    return len(re.findall(r"(?<![A-Za-z0-9_])" + name + r"\s*\(", code))


def missing(texts):
    out = []
    for name, what in SHARED.items():
        for view, text in texts.items():
            if calls(text, name) == 0:
                out.append("%s view does not call %s: %s" % (view, name, what))
    return out


def self_test():
    # a view without the call, with it only in a comment, or only declaring it, is caught
    mac = "void f(void) { v3d_spr_follow(c, p, h, q, g); }"
    vk_bad = "/* v3d_spr_follow(c, p, h, q, g) */ void f(void) { }"
    vk_ok = "void f(void) {\n    v3d_spr_follow (c, p, h, q, g);\n}"
    assert calls(mac, "v3d_spr_follow") == 1
    assert calls(vk_bad, "v3d_spr_follow") == 0
    assert calls(vk_ok, "v3d_spr_follow") == 1
    assert calls("xv3d_spr_follow(1)", "v3d_spr_follow") == 0
    assert calls("extern int gta2_fps_sprite_tick(uint32_t spr, int32_t pos[3], uint16_t *angle);",
                 "gta2_fps_sprite_tick") == 0
    assert calls("    if (gta2_fps_sprite_tick(va, q, &a)) {", "gta2_fps_sprite_tick") == 1
    assert calls("    return v3d_live_fade(a, k, va, v, x, y, t);", "v3d_live_fade") == 1
    assert calls("    s = v3d_live_fade(a, k, va, v, x, y, t);", "v3d_live_fade") == 1


def main():
    self_test()
    texts = {}
    for view, rel in VIEWS.items():
        with open(os.path.join(REPO, rel), encoding="utf-8") as f:
            texts[view] = f.read()
    bad = missing(texts)
    for line in bad:
        print("view3d shared: FAIL, " + line, file=sys.stderr)
    if bad:
        return 1
    print("view3d shared: both 3D views call the %d shared helpers" % len(SHARED))
    return 0


if __name__ == "__main__":
    sys.exit(main())
