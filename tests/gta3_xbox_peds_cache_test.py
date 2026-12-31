"""The GTA III peds cache (format v1, tools/gta3_xbox/cache.py's g3peds part)
and its converter tools/gta3_xbox_peds.py: the synthetic fixture written and
read back, the atomic rename, the anim group table, and (only when
GTA3_XBOX_ISO names the user's own GTA III Xbox disc image) a real
conversion. No game data is held here."""
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from gta3_xbox import cache  # noqa: E402
import gta3_xbox_peds as peds  # noqa: E402

TOOL = ROOT / "tools" / "gta3_xbox_peds.py"
GROUPS = ROOT / "config" / "gta3-ped-animgroups.txt"
PEDCLIPS = ROOT / "tools" / "gta3_xbox" / "pedclips.txt"


def run_tool(*args):
    return subprocess.run([sys.executable, "-I", str(TOOL)] + [str(a) for a in args],
                          capture_output=True, text=True)


class Synthetic(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_fixture_roundtrip(self):
        c = cache.peds_fixture()
        out = self.dir / "cache"
        os.makedirs(out)
        cache.peds_write(str(out), c)
        back = cache.peds_read(str(out))
        self.assertEqual(back, c)
        self.assertEqual([p[0] for p in back.peds], ["testped"])
        m = back.models["testped.g3p"]
        self.assertEqual(len(m.bones), 3)
        self.assertEqual([b.parent for b in m.bones], [-1, 0, 1])
        self.assertEqual([p.bone for p in m.parts], [-1, 2])
        self.assertEqual(len(m.parts[0].vertices), 4)
        for v in m.parts[0].vertices:
            self.assertEqual(sum(v[12:16]), 255)
        self.assertEqual({a.name: a.duration for a in back.anims}, {"test_walk": 1.0, "test_idle": 2.0})
        walk = [a for a in back.anims if a.name == "test_walk"][0]
        self.assertTrue(walk.tracks[0].has_trans)
        self.assertEqual(walk.tracks[0].keys[-1][2], (0.0, 1.0, 0.0))
        idle = [a for a in back.anims if a.name == "test_idle"][0]
        self.assertFalse(any(t.has_trans for t in idle.tracks))
        self.assertEqual(len(back.textures), 1)

    def test_fixture_command(self):
        out = self.dir / "fx"
        r = run_tool("fixture", out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(cache.peds_read(str(out)), cache.peds_fixture())
        first = (out / "index.txt").read_text().split("\n")
        self.assertTrue(first[0].startswith("g3peds 1 "))
        self.assertEqual(first[-2], "anims anims.bin")

    def test_atomic_rename(self):
        out = self.dir / "cache"
        peds.write_atomically(str(out), lambda f: cache.peds_write(f, cache.peds_fixture()))
        self.assertTrue((out / "index.txt").is_file())
        self.assertFalse(os.path.exists(str(out) + ".tmp"))
        # a failing fill keeps the earlier cache and leaves no .tmp
        def boom(folder):
            Path(folder, "index.txt").write_text("partial")
            raise ValueError("boom")
        with self.assertRaises(ValueError):
            peds.write_atomically(str(out), boom)
        self.assertFalse(os.path.exists(str(out) + ".tmp"))
        self.assertEqual(cache.peds_read(str(out)), cache.peds_fixture())
        # a folder that is not a cache is not replaced
        other = self.dir / "other"
        os.makedirs(other)
        (other / "notes.doc").write_text("x")
        with self.assertRaises(ValueError):
            peds.write_atomically(str(other), lambda f: None)
        self.assertTrue((other / "notes.doc").exists())

    def test_reader_refuses_damage(self):
        out = self.dir / "cache"
        os.makedirs(out)
        cache.peds_write(str(out), cache.peds_fixture())
        p = out / "testped.g3p"
        data = p.read_bytes()
        p.write_bytes(data[:-5])
        with self.assertRaisesRegex(ValueError, "testped.g3p"):
            cache.peds_read(str(out))
        p.write_bytes(data)
        a = out / "anims.bin"
        ad = a.read_bytes()
        a.write_bytes(ad[:-1])
        with self.assertRaisesRegex(ValueError, "anims.bin"):
            cache.peds_read(str(out))

    def test_animgroups_file(self):
        groups = peds.read_animgroups(GROUPS.read_text())
        self.assertIn("man", groups)
        self.assertIn("player", groups)
        self.assertEqual(groups["man"], {"walk": "walk_civi", "run": "run_civi", "sprint": "sprint_civi",
                                         "idle": "idle_stance"})
        for g, d in groups.items():
            self.assertEqual(sorted(d), ["idle", "run", "sprint", "walk"], g)
        for line in GROUPS.read_text().splitlines():
            line = line.split("#", 1)[0].strip()
            if line:
                self.assertEqual(len(line.split()), 5, line)

    def test_pedclips_file(self):
        clips = peds.read_pedclips(PEDCLIPS.read_text())
        have = {c.lower() for c in clips}
        for n in ("CAR_shuffle_RHS", "CAR_sit", "CAR_sitp", "handsCOWER", "Getup", "Getup_front", "EV_dive",
                  "FIGHTppunch", "FIGHTpunch"):
            self.assertIn(n.lower(), have)
        self.assertEqual(len(have), len(clips))
        self.assertEqual(clips[0], "CAR_open_LHS")

    def test_pedclips_errors(self):
        with self.assertRaisesRegex(ValueError, "line 2"):
            peds.read_pedclips("a\nA\n")
        with self.assertRaisesRegex(ValueError, "line 2"):
            peds.read_pedclips("# c\na b\n")
        self.assertEqual(peds.read_pedclips("# x\n\nCAR_sit  # y\nb\n"), ["CAR_sit", "b"])

    def test_wanted_clips(self):
        groups = {"man": {"walk": "walk_civi", "run": "run_civi", "sprint": "sprint_civi", "idle": "idle_stance"},
                  "fatman": {"walk": "walk_fat", "run": "run_civi", "sprint": "sprint_civi", "idle": "idle_stance"}}
        self.assertEqual(peds.wanted_clips(groups, ["man", "fatman"], ["CAR_sit", "sprint_civi", "car_sit"]),
                         ["walk_civi", "run_civi", "sprint_civi", "idle_stance", "walk_fat", "CAR_sit"])
        self.assertEqual(peds.wanted_clips(groups, [], ["b", "a"]), ["b", "a"])


GATE = unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"),
                           "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")


@GATE
class Real(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name) / "peds"
        cls.proc = run_tool("convert", os.environ["GTA3_XBOX_ISO"], cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_real_convert(self):
        self.assertEqual(self.proc.returncode, 0, self.proc.stderr)
        self.assertRegex(self.proc.stdout, r"^converted \d+ peds, \d+ anims, \d+ textures; skipped: ")
        lines = (self.out / "index.txt").read_text().split("\n")
        self.assertTrue(lines[0].startswith("g3peds 1 "))
        pl = [l for l in lines if l.startswith("ped ")]
        self.assertGreaterEqual(len(pl), 78)
        self.assertIn("player", [l.split()[1] for l in pl])
        self.assertEqual(lines[-2], "anims anims.bin")
        c = cache.peds_read(str(self.out))
        cop = c.models["cop.g3p"]
        self.assertEqual(len(cop.bones), 16)
        self.assertGreaterEqual(len([p for p in cop.parts if p.bone >= 0]), 3)
        self.assertEqual(len([p for p in cop.parts if p.bone < 0]), 1)
        names = {a.name.lower() for a in c.anims}
        for n in ("walk_civi", "run_civi", "idle_stance"):
            self.assertIn(n, names)
        for n in peds.read_pedclips(PEDCLIPS.read_text()):
            self.assertIn(n.lower(), names)
        self.assertRegex(self.proc.stdout, r"\nclips: \d+ \(groups \d+, pedclips.txt \d+\)\n")
        print("\n" + self.proc.stdout + "anims.bin: %d bytes" % (self.out / "anims.bin").stat().st_size,
              file=sys.stderr)
        size = sum(f.stat().st_size for f in self.out.iterdir())
        self.assertLess(size, 8 * 1024 * 1024)


if __name__ == "__main__":
    unittest.main()
