"""tools/android/parity_check.py against session folders built here, in the
layout tools/compare_gta2_replay.py reads (ticks.log, presented/tickNNNNN.ppm):
the same session twice, a tick that differs, pixels at the level's edge, the
share's edge, the exact rule, a shot missing on one side, and two PNGs written
with zlib and struct. Run on the Mac by tools/android/host_tests.sh:
    python3 -I tests/android/parity_check_test.py
"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
CHECK = ROOT / "tools/android/parity_check.py"

W, H = 100, 100          # 10000 pixels, big enough for compare_frame's shift search (8 pixels each way)
TICKS = ["%d ped 100 200 %d car - heading 512 cash 0 actions 0 rand %08X" % (t, 300 + t, 0x1234 + t) for t in range(1, 41)]


def base_pixels():
    """A W x H RGB picture with every value in 60..187, so +-40 stays in a byte."""
    return bytearray((60 + (i * 7) % 128) for i in range(W * H * 3))


def write_ppm(path, px, w=W, h=H):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"P6\n%d %d\n255\n" % (w, h) + bytes(px))


def make_session(root, name, ticks=TICKS, shots=None):
    """root/name with ticks.log and presented/tick<N>.ppm for each N: pixels of shots (default: 30 and 40,
    both the base picture)."""
    folder = Path(root) / name
    (folder / "presented").mkdir(parents=True)
    (folder / "ticks.log").write_text("\n".join(ticks) + "\n")
    for tick, px in (shots if shots is not None else {30: base_pixels(), 40: base_pixels()}).items():
        write_ppm(folder / "presented" / ("tick%05d.ppm" % tick), px)
    return folder


def shifted(px, delta, count=None):
    """px with the first count pixels (all by default) changed by delta on every channel."""
    out = bytearray(px)
    n = len(out) // 3 if count is None else count
    for i in range(n * 3):
        out[i] = out[i] + delta
    return out


def run(*args):
    p = subprocess.run([sys.executable, "-I", str(CHECK), *map(str, args)], capture_output=True, text=True)
    lines = p.stdout.strip().splitlines()
    return p.returncode, lines


def write_png(path, rows):
    """An 8-bit RGB PNG, filter type 0 on every row."""
    height, width = len(rows), len(rows[0]) // 3

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw))
                           + chunk(b"IEND", b""))


class ParityCheck(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_identical(self):
        a, b = make_session(self.root, "a"), make_session(self.root, "b")
        code, lines = run(a, b)
        self.assertEqual(code, 0, lines)
        self.assertIn("parity: ticks 40 common, 0 differ", lines)
        self.assertIn("parity: tick00030 100.0% within 16 (min 95.0%), best shift 0 0", lines)
        self.assertIn("parity: tick00040 100.0% within 16 (min 95.0%), best shift 0 0", lines)
        self.assertEqual(lines[-1], "PARITY PASS")

    def test_tick_differs(self):
        ticks = list(TICKS)
        ticks[11] = ticks[11][:-8] + "DEADBEEF"     # tick 12's rand
        a, b = make_session(self.root, "a"), make_session(self.root, "b", ticks=ticks)
        code, lines = run(a, b)
        self.assertEqual(code, 1, lines)
        self.assertIn("parity: ticks 40 common, 1 differ, first at tick 12", lines)
        self.assertTrue(any("rand %08X" % (0x1234 + 12) in l for l in lines), lines)
        self.assertTrue(any("rand DEADBEEF" in l for l in lines), lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "ticks" in lines[-1], lines[-1])
        # --report-only: the same report, exit 0 (the Mac's own ruler).
        code, lines = run(a, b, "--report-only")
        self.assertEqual(code, 0, lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "ticks" in lines[-1], lines[-1])

    def test_within_level(self):
        a = make_session(self.root, "a")
        b = make_session(self.root, "b", shots={30: shifted(base_pixels(), 16), 40: base_pixels()})
        code, lines = run(a, b)
        self.assertEqual(code, 0, lines)
        self.assertIn("parity: tick00030 100.0% within 16 (min 95.0%), best shift 0 0", lines)
        self.assertEqual(lines[-1], "PARITY PASS")
        c = make_session(self.root, "c", shots={30: shifted(base_pixels(), 17), 40: base_pixels()})
        code, lines = run(a, c)
        self.assertEqual(code, 1, lines)
        self.assertTrue(any(l.startswith("parity: tick00030 0.0% within 16 (min 95.0%)") for l in lines), lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "tick00030" in lines[-1], lines[-1])
        self.assertNotIn("tick00040", lines[-1])

    def test_share_boundary(self):
        a = make_session(self.root, "a")
        b = make_session(self.root, "b", shots={30: shifted(base_pixels(), 40, 510), 40: base_pixels()})
        code, lines = run(a, b)
        self.assertEqual(code, 1, lines)
        self.assertTrue(any(l.startswith("parity: tick00030 94.9% within 16") for l in lines), lines)
        self.assertIn("tick00030", lines[-1])
        c = make_session(self.root, "c", shots={30: shifted(base_pixels(), 40, 500), 40: base_pixels()})
        code, lines = run(a, c)
        self.assertEqual(code, 0, lines)
        self.assertTrue(any(l.startswith("parity: tick00030 95.0% within 16") for l in lines), lines)
        self.assertEqual(lines[-1], "PARITY PASS")

    def test_exact(self):
        a = make_session(self.root, "a")
        b = make_session(self.root, "b", shots={30: shifted(base_pixels(), 1, 1), 40: base_pixels()})
        code, lines = run(a, b)
        self.assertEqual(code, 0, lines)
        self.assertEqual(lines[-1], "PARITY PASS")
        code, lines = run(a, b, "--exact")
        self.assertEqual(code, 1, lines)
        self.assertTrue(any(l.startswith("parity: tick00030 99.9% identical (min 100.0%)") for l in lines), lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "tick00030" in lines[-1], lines[-1])
        code, lines = run(a, a, "--exact")
        self.assertEqual(code, 0, lines)
        self.assertIn("parity: tick00040 100.0% identical (min 100.0%), best shift 0 0", lines)

    def test_missing_shot(self):
        a = make_session(self.root, "a", shots={30: base_pixels(), 40: base_pixels(), 35: base_pixels()})
        b = make_session(self.root, "b")
        code, lines = run(a, b)
        self.assertEqual(code, 1, lines)
        self.assertIn("parity: tick00035 missing in B", lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "tick00035" in lines[-1], lines[-1])
        # No shot at all on either side compares nothing: never a pass.
        c, d = make_session(self.root, "c", shots={}), make_session(self.root, "d", shots={})
        code, lines = run(c, d)
        self.assertEqual(code, 1, lines)
        self.assertIn("no shots", lines[-1])

    def test_expected_shots(self):
        # A listed tick with no shot on either side (a short GTA2_TICK_SHOTS, a cut run): FAIL naming it,
        # from the flag, from the sessions' env.txt (scenario.sh) and from result.json (the Mac's audit).
        a, b = make_session(self.root, "a"), make_session(self.root, "b")
        code, lines = run(a, b, "--expect-shots", "30,35,40")
        self.assertEqual(code, 1, lines)
        self.assertIn("parity: expected shots 30,35,40 (from --expect-shots)", lines)
        self.assertIn("parity: tick00035 expected, missing in A and B", lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "tick00035" in lines[-1], lines[-1])
        code, lines = run(a, b, "--expect-shots", "30,40")
        self.assertEqual(code, 0, lines)
        self.assertEqual(lines[-1], "PARITY PASS")
        (a / "env.txt").write_text("GTA2_STATE_LOG=x\nGTA2_TICK_SHOTS=30,35,40\n")
        (b / "result.json").write_text('{"tick_shots": "30,35,40"}')
        code, lines = run(a, b)
        self.assertEqual(code, 1, lines)
        self.assertIn("parity: expected shots 30,35,40 (from a/env.txt and b/result.json)", lines)
        self.assertIn("tick00035 (expected, missing in A and B)", lines[-1])
        # A shot taken a tick late (the first flip after the listed tick) still counts for it.
        c = make_session(self.root, "c", shots={30: base_pixels(), 36: base_pixels(), 40: base_pixels()})
        d = make_session(self.root, "d", shots={30: base_pixels(), 36: base_pixels(), 40: base_pixels()})
        code, lines = run(c, d, "--expect-shots", "30,35,40")
        self.assertEqual(code, 0, lines)
        # Two sessions declaring different lists: FAIL.
        (b / "result.json").write_text('{"tick_shots": "30,40"}')
        code, lines = run(a, b)
        self.assertEqual(code, 1, lines)
        self.assertIn("expected shots differ", lines[-1])

    def test_coverage(self):
        a, b = make_session(self.root, "a"), make_session(self.root, "b")
        code, lines = run(a, b)
        self.assertEqual(code, 0, lines)
        self.assertIn("parity: coverage: common ticks 1..40; A logged to tick 40, B to tick 40; last shot tick 40", lines)
        # B's log cut at tick 35, before the shot at 40: FAIL, though every common tick agrees.
        c = make_session(self.root, "c", ticks=TICKS[:35])
        code, lines = run(a, c)
        self.assertEqual(code, 1, lines)
        self.assertIn("parity: ticks 35 common, 0 differ", lines)
        self.assertIn("parity: coverage: common ticks 1..35; A logged to tick 40, B to tick 35; last shot tick 40", lines)
        self.assertIn("the common range ends at tick 35, before the last shot at tick 40", lines[-1])

    def test_png(self):
        rows = [bytearray((40 + 9 * x + 17 * y + c) % 200 for x in range(8) for c in range(3)) for y in range(8)]
        other = [bytearray(r) for r in rows]
        other[3][3 * 5 + 1] += 20                     # one pixel of 64, its green 20 levels up
        write_png(self.root / "a.png", rows)
        write_png(self.root / "b.png", other)
        code, lines = run("png", self.root / "a.png", self.root / "b.png")
        self.assertEqual(code, 0, lines)
        self.assertTrue(any(l.startswith("parity: a.png 98.4% within 16 (min 95.0%)") for l in lines), lines)
        self.assertEqual(lines[-1], "PARITY PASS")
        code, lines = run("png", self.root / "a.png", self.root / "b.png", "--share", "0.99")
        self.assertEqual(code, 1, lines)
        self.assertTrue(lines[-1].startswith("PARITY FAIL: ") and "a.png" in lines[-1], lines[-1])


if __name__ == "__main__":
    unittest.main()
