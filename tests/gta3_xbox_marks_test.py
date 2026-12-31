"""The GTA III markers and radar cache (format v1, tools/gta3_xbox/cache.py's
g3marks part) and the converter tools/gta3_xbox_marks.py: the synthetic
fixture written and read back, the atomic rename, a conversion of a
hand-built Xbox disc image (summary, flat face normals, three vertices a
triangle), the parts a disc may lack, and (only when GTA3_XBOX_ISO names the
user's own GTA III Xbox disc image) a real conversion. No game data is held
here."""
import math
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))
from gta3_xbox import cache  # noqa: E402
import gta3_xbox_cache_test as ct  # noqa: E402  (the hand-built disc builders)
import gta3_xbox_rw_test as rwt  # noqa: E402
import gta3_xbox_marks as marks  # noqa: E402

TOOL = ROOT / "tools" / "gta3_xbox_marks.py"


def run_tool(*args):
    return subprocess.run([sys.executable, "-I", str(TOOL)] + [str(a) for a in args],
                          capture_output=True, text=True, timeout=1800)


def arrow_dff():
    """Two triangles of one square, facing +z and then -z, under a child frame moved to z = 2."""
    frames = [ct.frame("Group01", -1), ct.frame("arrow", 0, pos=(0, 0, 2))]
    g = ct.geometry([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2, 0), (0, 2, 1, 0)],
                    [rwt.material((255, 200, 0, 255))])
    return rwt.clump(frames, [g], [(1, 0)])


def cyl_dff():
    g = ct.geometry([(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0)],
                    [(0, 1, 2, 0), (0, 2, 3, 0), (0, 1, 3, 0), (1, 2, 3, 0)],
                    [rwt.material((255, 255, 255, 76), "zonewhite64")])
    return rwt.clump([ct.frame("zonecylb", -1)], [g], [(0, 0)])


def disc(path, arrow=True, cyl=True, particle=True, hud=True):
    files = {}
    if arrow:
        files["models/Generic/arrow.DFF"] = arrow_dff()
    if cyl:
        files["models/Generic/zonecylb.DFF"] = cyl_dff()
    if particle:
        files["models/particle.txd"] = ct.tex_dict([("zonewhite64", "bc1"), ("coronastar", "bc1")])
    if hud:
        files["models/hud.txd"] = ct.tex_dict([("radardisc", "bc1"), ("radar_centre", "bc1"),
                                               ("radar_north", "bc1"), ("radar_tony", "bc1")])
    ct.build_disc(path, files)


class Synthetic(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def convert(self, **kw):
        iso = self.dir / "disc.iso"
        disc(iso, **kw)
        out = self.dir / "marks"
        r = run_tool("convert", iso, out)
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        return r.stdout.rstrip("\n").split("\n"), out

    def test_fixture_roundtrip(self):
        want = cache.marks_fixture()
        r = run_tool("fixture", self.dir / "fx")
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        self.assertFalse(Path(str(self.dir / "fx") + ".tmp").exists())
        got = cache.read_marks(str(self.dir / "fx"))
        self.assertEqual(got["sha256"], want["sha256"])
        self.assertEqual(got["textures"], want["textures"])
        self.assertEqual([t.name for t in got["textures"]], ["zonewhite64", "radardisc", "radar_centre", "radar_north"])
        self.assertEqual(sorted(got["models"]), ["arrow", "zonecylb"])
        arrow, cyl = got["models"]["arrow"], got["models"]["zonecylb"]
        self.assertEqual(len(arrow.parts[0].indices), 6)
        self.assertEqual(len(cyl.parts[0].indices), 12)
        self.assertEqual(min(v[2] for v in arrow.parts[0].vertices), -1.0)
        self.assertEqual(arrow.parts[0].subs[0].tex, cache.NO_TEXTURE)
        self.assertEqual(cyl.parts[0].subs[0].tex, 0)
        for n in want["models"]:
            self.assertEqual(got["models"][n].parts[0].vertices, want["models"][n].parts[0].vertices)
        self.assertTrue((self.dir / "fx" / "index.txt").read_text().startswith("g3marks 1 "))

    def test_atomic_rename(self):
        out = self.dir / "cache"
        fill = lambda f: cache.marks_write(f, cache.marks_fixture())
        marks.write_atomically(str(out), fill)
        self.assertTrue((out / "index.txt").is_file())
        self.assertFalse(os.path.exists(str(out) + ".tmp"))

        def boom(folder):
            Path(folder, "index.txt").write_text("partial")
            raise ValueError("boom")
        with self.assertRaises(ValueError):
            marks.write_atomically(str(out), boom)
        self.assertFalse(os.path.exists(str(out) + ".tmp"))
        self.assertEqual(cache.read_marks(str(out))["sha256"], cache.marks_fixture()["sha256"])
        other = self.dir / "other"
        os.makedirs(other)
        (other / "notes.doc").write_text("x")
        with self.assertRaises(ValueError):
            marks.write_atomically(str(other), lambda f: None)
        self.assertTrue((other / "notes.doc").exists())

    def test_synthetic_convert(self):
        lines, out = self.convert()
        self.assertEqual(lines, ["converted: arrow (2 triangles), zonecylb (4 triangles)",
                                 "textures: zonewhite64 from particle.txd; radardisc, radar_centre, radar_north from hud.txd",
                                 "missing: none"])
        c = cache.read_marks(str(out))
        self.assertEqual([t.name for t in c["textures"]], ["zonewhite64", "radardisc", "radar_centre", "radar_north"])
        arrow = c["models"]["arrow"]
        (part,) = arrow.parts
        self.assertEqual(part.name, "arrow")
        self.assertEqual(part.matrix, (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 2.0))
        self.assertEqual(len(part.vertices), 6)                       # three vertices a triangle
        self.assertEqual(part.indices, [0, 1, 2, 3, 4, 5])
        self.assertEqual((arrow.bbox_min, arrow.bbox_max), ((0.0, 0.0, 2.0), (1.0, 1.0, 2.0)))
        (sub,) = part.subs
        self.assertEqual((sub.first, sub.count, sub.tex, sub.rgba), (0, 6, cache.NO_TEXTURE, (255, 200, 0, 255)))
        for v in part.vertices:
            self.assertAlmostEqual(math.sqrt(sum(x * x for x in v[3:6])), 1.0, places=6)
            self.assertEqual(v[6:12], (0.0, 0.0, 0, 0, 0, 255))
        # Outward by the winding: (b - a) x (c - a) of the first triangle is +z, of the second -z.
        self.assertEqual([tuple(v[3:6]) for v in part.vertices],
                         [(0.0, 0.0, 1.0)] * 3 + [(0.0, 0.0, -1.0)] * 3)
        cyl = c["models"]["zonecylb"].parts[0]
        self.assertEqual((len(cyl.vertices), len(cyl.indices)), (4, 12))
        self.assertEqual(cyl.subs[0].tex, 0)
        self.assertEqual(cyl.subs[0].rgba, (255, 255, 255, 76))
        index = (out / "index.txt").read_text().split("\n")
        self.assertEqual(index[1:3], ["model arrow arrow.g3m", "model zonecylb zonecylb.g3m"])

    def test_missing_parts(self):
        lines, out = self.convert(hud=False)
        self.assertEqual(lines[-1], "missing: radardisc, radar_centre, radar_north")
        self.assertEqual(lines[1], "textures: zonewhite64 from particle.txd")
        c = cache.read_marks(str(out))
        self.assertEqual(sorted(c["models"]), ["arrow", "zonecylb"])
        self.assertEqual([t.name for t in c["textures"]], ["zonewhite64"])
        lines, out = self.convert(cyl=False)
        self.assertEqual(lines[0], "converted: arrow (2 triangles)")
        self.assertEqual(lines[-1], "missing: zonecylb")
        self.assertNotIn("model zonecylb", (out / "index.txt").read_text())
        self.assertFalse((out / "zonecylb.g3m").exists())
        lines, out = self.convert(arrow=False, particle=False, hud=False)
        self.assertEqual(lines, ["converted: zonecylb (4 triangles)", "textures: none",
                                 "missing: arrow, zonewhite64, radardisc, radar_centre, radar_north"])
        c = cache.read_marks(str(out))
        self.assertEqual(c["models"]["zonecylb"].parts[0].subs[0].tex, cache.NO_TEXTURE)


GATE = unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"),
                           "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")


@GATE
class Real(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name) / "marks"
        cls.proc = run_tool("convert", os.environ["GTA3_XBOX_ISO"], cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_real_convert(self):
        self.assertEqual(self.proc.returncode, 0, self.proc.stderr)
        self.assertEqual(self.proc.stdout.split("\n")[0], "converted: arrow (52 triangles), zonecylb (20 triangles)")
        self.assertEqual(self.proc.stdout.split("\n")[2], "missing: none")
        self.assertTrue((self.out / "index.txt").read_text().startswith("g3marks 1 "))
        c = cache.read_marks(str(self.out))
        tris = {n: sum(len(p.indices) for p in m.parts) // 3 for n, m in c["models"].items()}
        self.assertEqual(tris, {"arrow": 52, "zonecylb": 20})
        for v in c["models"]["zonecylb"].parts[0].vertices:
            self.assertTrue(0.0 <= v[6] <= 1.0 and 0.0 <= v[7] <= 1.0, "zonecylb uv %r outside [0, 1]" % (v[6:8],))
        want = {"zonewhite64": (64, 64), "radardisc": (64, 64), "radar_centre": (16, 16), "radar_north": (16, 16)}
        got = {t.name: (t.w, t.h) for t in c["textures"]}
        self.assertEqual(got, want)
        self.assertTrue(all(t.format == cache.FORMATS["BC3"] for t in c["textures"]))
        size = sum(f.stat().st_size for f in self.out.iterdir())
        self.assertLess(size, 64 * 1024)


if __name__ == "__main__":
    unittest.main()
