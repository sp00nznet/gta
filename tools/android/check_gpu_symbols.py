#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md), stage 2: the 51 symbols the Mac's .m
files (Metal) give its C side are each defined exactly once across the
Android files that may define them. Run on the Mac after every build
(tools/android/build.sh) and by tools/android/host_tests.sh:

    NM=$NDK_BIN/llvm-nm python3 -I tools/android/check_gpu_symbols.py BUILD_DIR
        lists the globals of BUILD_DIR's objects of src/android/gta2_android_nogpu.c,
        d3d_vulkan.c and gta2_present_vk.c, and (stage 3) of the 3D view's
        Vulkan files gta2_view3d*_vk.c as one group, view3d_vk, with $NM
        (default: $NDK_BIN/llvm-nm).

    python3 -I tools/android/check_gpu_symbols.py --listings NOGPU D3D_VULKAN PRESENT_VK [VIEW3D_VK]
        reads the same from three or four llvm-nm listings (a test's).

The names are tests/android/mac_gpu_symbols.txt's, one per line. It prints
    gpu symbols: 51 defined once (nogpu <a>, d3d_vulkan <b>, present_vk <c>[, view3d_vk <d>])
and exits 0; or prints a line per fault to stderr and exits 1, naming the
symbol: defined nowhere, defined more than once, or not on the list - a
global of gta2_android_nogpu.c that is not one of the 51 (that file holds
only them), or a Mac-style name (hle_metal_*, hle_d3d_metal_*, gta2_present_*,
gta2_view3d_*, gta2_display_*, gta2_world_*) in the Vulkan files that is not
one of them (whatever only .m files use gets a Vulkan name, hle_vk_*). The
view3d_vk group is the Vulkan twin of the Mac's gta2_view3d*.m: the
gta2_view3d_* names the shared C calls are its own, so only the other
prefixes are faults there. Exit 2: it could not run (no nm, an object or a
listing missing).
"""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
LIST = ROOT / "tests/android/mac_gpu_symbols.txt"
FILES = (("nogpu", "gta2_android_nogpu.c"), ("d3d_vulkan", "d3d_vulkan.c"), ("present_vk", "gta2_present_vk.c"))
VIEW3D_VK_SOURCES = (
    "gta2_view3d_vk.c",
    "gta2_view3d_sky_vk.c",
    "gta2_view3d_world_vk.c",
    "gta2_view3d_models_vk.c",
)
MAC_PREFIXES = ("hle_metal_", "hle_d3d_metal", "gta2_present_", "gta2_view3d_", "gta2_display_", "gta2_world_")
VIEW3D_FORBIDDEN_PREFIXES = ("hle_metal_", "hle_d3d_metal", "gta2_present_", "gta2_display_", "gta2_world_")
DEFINED = set("ABCDGRSTVW")   # llvm-nm's global definitions: absolute, bss, common, data, small, read-only, text, weak


def globals_defined(text):
    """The global symbols an llvm-nm listing defines (each once per line, as listed)."""
    out = []
    for line in text.splitlines():
        words = line.split()
        if len(words) >= 2 and len(words[-2]) == 1 and words[-2] in DEFINED:
            out.append(words[-1])
    return out


def nm_object(nm, build, source):
    obj = Path(build) / "CMakeFiles/gta2_android.dir/src/android" / (source + ".o")
    if not obj.is_file():
        raise RuntimeError("no %s (build the Android target first)" % obj)
    try:
        proc = subprocess.run([nm, str(obj)], capture_output=True, text=True)
    except OSError as error:
        raise RuntimeError("cannot run %s: %s" % (nm, error))
    if proc.returncode != 0:
        raise RuntimeError("%s %s failed: %s" % (nm, obj, proc.stderr.strip()))
    return proc.stdout


def listings_from_build(build):
    nm = os.environ.get("NM") or os.path.join(os.environ.get("NDK_BIN", ""), "llvm-nm")
    entries = []
    for key, source in FILES:
        entries.append((key, source, nm_object(nm, build, source)))
    # Stage 3's files, from the tree that has them (before stage 3 the 26 are nogpu's).
    if any((ROOT / "src/android" / source).is_file() for source in VIEW3D_VK_SOURCES):
        v3d_text = "\n".join(nm_object(nm, build, source) for source in VIEW3D_VK_SOURCES)
        entries.append(("view3d_vk", "gta2_view3d*_vk.c", v3d_text))
    return entries


def check(entries):
    """(stdout line or None, fault lines)."""
    names = [line.strip() for line in LIST.read_text().splitlines() if line.strip() and not line.startswith("#")]
    wanted = set(names)
    defined = {key: globals_defined(text) for key, _source, text in entries}
    keys = [key for key, _source, _text in entries]
    faults = []
    for name in names:
        where = [key for key, _source, _text in entries for sym in defined[key] if sym == name]
        if not where:
            faults.append("gpu symbols: FAIL, %s is defined nowhere (%s)" % (name, ", ".join(keys)))
        elif len(where) > 1:
            faults.append("gpu symbols: FAIL, %s is defined %d times (%s)" % (name, len(where), ", ".join(where)))
    for key, source, _text in entries:
        prefixes = VIEW3D_FORBIDDEN_PREFIXES if key == "view3d_vk" else MAC_PREFIXES
        for sym in sorted(set(defined[key]) - wanted):
            if key == "nogpu" or sym.startswith(prefixes):
                faults.append("gpu symbols: FAIL, %s in %s is not on the list (%s)" % (sym, source, LIST.name))
    if faults:
        return None, faults
    parts = ["%s %d" % (key, sum(1 for sym in defined[key] if sym in wanted)) for key, _source, _text in entries]
    return "gpu symbols: %d defined once (%s)" % (len(names), ", ".join(parts)), []


def main(argv):
    try:
        if len(argv) in (4, 5) and argv[0] == "--listings":
            groups = FILES + (("view3d_vk", "gta2_view3d*_vk.c"),)
            entries = [(key, source, Path(p).read_text(errors="replace"))
                       for (key, source), p in zip(groups, argv[1:])]
        elif len(argv) == 1 and not argv[0].startswith("-"):
            entries = listings_from_build(argv[0])
        else:
            print("usage: check_gpu_symbols.py BUILD_DIR | --listings NOGPU D3D_VULKAN PRESENT_VK [VIEW3D_VK]", file=sys.stderr)
            return 2
    except (OSError, RuntimeError) as error:
        print("gpu symbols: cannot check: %s" % error, file=sys.stderr)
        return 2
    line, faults = check(entries)
    if faults:
        print("\n".join(faults), file=sys.stderr)
        return 1
    print(line)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
