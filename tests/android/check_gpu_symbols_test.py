"""tools/android/check_gpu_symbols.py against three or four llvm-nm-style
listings built here (no NDK): stage 2's split passes; a symbol defined twice,
one missing, and a Mac-named one off the list each fail and name the symbol;
stage 3's fourth group, view3d_vk, may hold its own gta2_view3d_* names but no
other Mac-style one, and a listed symbol it defines counts like any other. Run
on the Mac by tools/android/host_tests.sh:
    python3 -I tests/android/check_gpu_symbols_test.py
"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
CHECK = ROOT / "tools/android/check_gpu_symbols.py"
NAMES = [line.strip() for line in (ROOT / "tests/android/mac_gpu_symbols.txt").read_text().splitlines()
         if line.strip() and not line.startswith("#")]


def listing(defined, extra=""):
    """llvm-nm's default output for an object: locals, undefined names and the globals given."""
    lines = ["0000000000000124 r .L.str.15", "                 U fprintf", "0000000000000000 b view3d_off.told"]
    for i, name in enumerate(defined):
        kind = "B" if name.startswith("hle_metal_") and name.endswith(("_hook", "_locks", "_lights")) else "T"
        lines.append("%016x %s %s" % (i * 16, kind, name))
    return "\n".join(lines) + "\n" + extra


def run(nogpu, d3d, present, view3d=None):
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        named = [("nogpu.txt", nogpu), ("d3d_vulkan.txt", d3d), ("present_vk.txt", present)]
        if view3d is not None:
            named.append(("view3d_vk.txt", view3d))
        for name, text in named:
            path = Path(tmp) / name
            path.write_text(text)
            paths.append(str(path))
        proc = subprocess.run([sys.executable, "-I", str(CHECK), "--listings", *paths], capture_output=True, text=True)
        return proc.returncode, proc.stdout, proc.stderr


NOGPU = [n for n in NAMES if n != "hle_d3d_metal_enable"]
D3D = ["hle_d3d_vulkan_enable", "hle_vk_device"]
PRESENT = ["hle_d3d_metal_enable"]


class CheckGpuSymbolsTest(unittest.TestCase):
    def test_list(self):
        self.assertEqual(len(NAMES), 51)
        self.assertEqual(len(set(NAMES)), 51)

    def test_stage2_split(self):
        code, out, err = run(listing(NOGPU), listing(D3D), listing(PRESENT))
        self.assertEqual(code, 0, out + err)
        self.assertEqual(out.strip(), "gpu symbols: 51 defined once (nogpu 50, d3d_vulkan 0, present_vk 1)")

    def test_defined_twice(self):
        code, out, err = run(listing(NOGPU), listing(D3D + ["hle_d3d_metal_enable"]), listing(PRESENT))
        self.assertEqual(code, 1, out + err)
        self.assertIn("hle_d3d_metal_enable", err)
        self.assertIn("defined 2 times", err)

    def test_missing(self):
        code, out, err = run(listing([n for n in NOGPU if n != "hle_metal_fault"]), listing(D3D), listing(PRESENT))
        self.assertEqual(code, 1, out + err)
        self.assertIn("hle_metal_fault", err)
        self.assertIn("defined nowhere", err)

    def test_not_on_the_list(self):
        # A Mac-style name in the Vulkan files that is not one of the 51 (it should be hle_vk_*), and any
        # global of the no-GPU file that is not on the list.
        code, out, err = run(listing(NOGPU), listing(D3D + ["hle_metal_frame"]), listing(PRESENT))
        self.assertEqual(code, 1, out + err)
        self.assertIn("hle_metal_frame", err)
        self.assertIn("not on the list", err)
        code, out, err = run(listing(NOGPU + ["gta2_android_extra"]), listing(D3D), listing(PRESENT))
        self.assertEqual(code, 1, out + err)
        self.assertIn("gta2_android_extra", err)

    def test_weak_and_data_count(self):
        # A weak (W) or data (D) definition is a definition too.
        text = listing(NOGPU).replace(" T gta2_present_aa", " W gta2_present_aa")
        code, out, err = run(text, listing(D3D), listing(PRESENT))
        self.assertEqual(code, 0, out + err)
        code, out, err = run(text, listing(D3D), listing(PRESENT, "0000000000000000 D gta2_present_aa\n"))
        self.assertEqual(code, 1, out + err)
        self.assertIn("gta2_present_aa", err)

    def test_view3d_group(self):
        # Stage 3: the 3D view's Vulkan files may define gta2_view3d_* names off the list (the
        # shared C's) and names of their own.
        code, out, err = run(listing(NOGPU), listing(D3D), listing(PRESENT),
                             listing(["gta2_view3d_shadow_skid", "v3d_vk_pass"]))
        self.assertEqual(code, 0, out + err)
        self.assertEqual(out.strip(),
                         "gpu symbols: 51 defined once (nogpu 50, d3d_vulkan 0, present_vk 1, view3d_vk 0)")
        # Listed symbols moved there count there, once each (stage 3 moves the 26 gta2_view3d_*).
        moved = [n for n in NOGPU if n.startswith("gta2_view3d_")]
        code, out, err = run(listing([n for n in NOGPU if n not in moved]), listing(D3D), listing(PRESENT),
                             listing(moved))
        self.assertEqual(code, 0, out + err)
        self.assertEqual(out.strip(), "gpu symbols: 51 defined once (nogpu %d, d3d_vulkan 0, present_vk 1, view3d_vk %d)"
                         % (50 - len(moved), len(moved)))
        # Defined both in it and elsewhere is a fault, as is any other Mac-style name off the list.
        code, out, err = run(listing(NOGPU), listing(D3D), listing(PRESENT), listing(PRESENT))
        self.assertEqual(code, 1, out + err)
        self.assertIn("hle_d3d_metal_enable is defined 2 times (present_vk, view3d_vk)", err)
        code, out, err = run(listing(NOGPU), listing(D3D), listing(PRESENT), listing(["hle_metal_frame"]))
        self.assertEqual(code, 1, out + err)
        self.assertIn("hle_metal_frame in gta2_view3d*_vk.c is not on the list", err)


if __name__ == "__main__":
    unittest.main()
