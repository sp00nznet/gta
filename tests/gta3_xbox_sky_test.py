"""The GTA III sky cache (format v1, tools/gta3_xbox/cache.py's g3sky part),
the time cycle reader, the IDE light fields and the converter
tools/gta3_xbox_sky.py: the parser and its errors, the cache written and read
back, a conversion of a hand-built Xbox disc image (a missing texture is
listed, the rest stored), the synthetic fixture, and (only when GTA3_XBOX_ISO
names the user's own GTA III Xbox disc image) a real conversion. No game data
is held here."""
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tests"))
from gta3_xbox import cache, ide, timecyc  # noqa: E402
import gta3_xbox_cache_test as ct  # noqa: E402  (the hand-built disc builders)
import gta3_xbox_sky as sky  # noqa: E402

TOOL = ROOT / "tools" / "gta3_xbox_sky.py"
SCRATCH = os.environ.get("GTA3_SKY_SCRATCH")      # a folder for the real conversion; a temporary one when unset


def run_tool(*args):
    return subprocess.run([sys.executable, "-I", str(TOOL)] + [str(a) for a in args],
                          capture_output=True, text=True, timeout=1800)


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def tc_text(value=lambda w, h, c: w * 1000 + h * 40 + c + 0.5):
    """A synthetic timecyc.dat: 96 rows of 40 numbers, `//` comments between and after."""
    out = []
    for w in range(4):
        out.append("//////// WEATHER %d" % w)
        for h in range(24):
            out.append("// hour %d" % h)
            out.append("  ".join(repr(value(w, h, c)) for c in range(40)) + "   // trailing")
            out.append("")
    return "\r\n".join(out)


LIGHT_LINES = ('1393, -0.436, 0.045, 3.202, 249, 145, 34, 200, 0, "coronastar", "shad_exp", 100, 18, 2.5, 8, 90, 1, 3, 4, 5\n'
               '1393, 0.5, 0, 1, 1, 2, 3, 4, 0, "corona", "lamp_shad_64", 60, 12, 1.5, 4, 20, 0, 0, 0, 0\n'
               '1393, 0, 0, 1, 0, 0, 0, 0, 1, "x"\n')
RAIN_COLS = "0 0 0 0 0 0 0 0 {size} 0.0 255 0 0 255 0 0 0 0 0 0.0 0 0.0 0 {k} {l} 0 0.05 1 {life} 0.0 0.0 0.0 0 0 1.0 15.0 1"


def particle_cfg():
    rows = [("RAINDROP", 0.4, 0, 3, 1000), ("RAINDROP_SMALL", 0.3, 0, 0, 1000), ("RAIN_SPLASH", 0.08, 0, 4, 250),
            ("RAIN_SPLASH_BIGGROW", 0.5, 1, 4, 5500), ("RAIN_SPLASHUP", 0.1, 0, 1, 25)]
    lines = ["; header", ";RAINDROP\t" + RAIN_COLS.format(size=9, k=0, l=0, life=9)]     # a commented old row
    lines += ["%s\t\t%s\r" % (n, RAIN_COLS.format(size=s, k=k, l=l, life=life)) for n, s, k, l, life in rows]
    return "\n".join(lines + [";the end", ""]).encode()


ALL_TEXTURES = (list(sky.SKY_TEXTURES) + ["raindrop1", "raindrop2", "raindrop3", "raindrop4", "rainsmall"]
                + ["splash%d" % i for i in range(1, 6)] + ["splash_up1", "splash_up2"])


def disc(path, textures=ALL_TEXTURES, with_ide_light_textures=True):
    ide_text = ("objs\n1393, lamppost1, dynsigns, 1, 100, 0\n1394, bin1, dynsigns, 1, 100, 0\n"
                "7, alamp, dynsigns, 1, 100, 0\nend\n2dfx\n" + LIGHT_LINES
                + '7, 0, 0, 2, 1, 2, 3, 4, 0, "coronamoon", "pointlight", 50, 10, 1, 2, 3, 1, 0, 0, 0\nend\n')
    ct.build_disc(path, {
        "data/timecyc.dat": tc_text().encode(),
        "data/particle.cfg": particle_cfg(),
        "data/gta3.dat": b"IDE DATA\\MAPS\\x.ide\n",
        "data/default.ide": b"objs\nend\n",
        "data/maps/x.ide": ide_text.encode(),
        "models/particle.txd": ct.tex_dict([(n, "bc1") for n in textures]),
    })


class Parser(unittest.TestCase):
    def test_timecyc_roundtrip(self):
        want = [[[w * 1000 + h * 40 + c + 0.5 for c in range(40)] for h in range(24)] for w in range(4)]
        self.assertEqual(timecyc.parse(tc_text(), "t.dat"), want)
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "timecyc.bin")
            cache.write_timecyc(p, want)
            self.assertEqual(os.path.getsize(p), 20 + 3840 * 4)
            self.assertEqual(cache.read_timecyc(p), [[[f32(x) for x in r] for r in w] for w in want])

    def test_timecyc_short_row(self):
        lines = tc_text().replace("\r", "").split("\n")
        k = next(i for i, l in enumerate(lines) if l.startswith("  ") or l[:1].isdigit())
        lines[k] = " ".join(lines[k].split("//")[0].split()[:39])
        with self.assertRaisesRegex(ValueError, r"^t\.dat line %d: .*39 numbers, 40 wanted" % (k + 1)):
            timecyc.parse("\n".join(lines), "t.dat")
        with self.assertRaisesRegex(ValueError, "line 2: .*x"):
            timecyc.parse("// a\n1 2 x\n", "t.dat")
        with self.assertRaisesRegex(ValueError, "95 rows, 96 wanted"):
            timecyc.parse("\n".join(l for l in tc_text().replace("\r", "").split("\n")[:-4]), "t.dat")

    def test_lights_full(self):
        text = "objs\n1393, lamppost1, dynsigns, 1, 100, 0\nend\n2dfx\n" + LIGHT_LINES + "end\n"
        objs, lights = ide.parse_ide(text)
        a, b = lights[1393]                   # the non-light line (type 1) is not a light
        self.assertEqual(
            (a.pos, a.rgba, a.corona_tex, a.shadow_tex, a.corona_far, a.range, a.corona_size, a.shadow_size,
             a.shadow_intensity, a.flash, a.flags),
            ((-0.436, 0.045, 3.202), (249, 145, 34, 200), "coronastar", "shad_exp", 100.0, 18.0, 2.5, 8.0, 90, 1,
             3 | 4 << 8 | 5 << 16))
        self.assertEqual((b.corona_tex, b.shadow_tex, b.flash, b.flags), ("corona", "lamp_shad_64", 0, 0))
        # The props converter keeps the same five fields as before.
        old = ide.Light(a.pos, a.rgba, 2.5, 18.0, 1)
        self.assertEqual((a.pos, a.rgba, a.corona_size, a.range, a.flash), (old.pos, old.rgba, 2.5, 18.0, 1))
        self.assertEqual(old.corona_tex, "")
        self.assertEqual(old.flags, 0)

    def test_rain_parse(self):
        self.assertEqual(sky.parse_rain(particle_cfg().decode()), [
            ("RAINDROP", 0.4, 1000, ["raindrop1", "raindrop2", "raindrop3", "raindrop4"]),
            ("RAINDROP_SMALL", 0.3, 1000, ["rainsmall"]),
            ("RAIN_SPLASH", 0.08, 250, ["splash1", "splash2", "splash3", "splash4", "splash5"]),
            ("RAIN_SPLASH_BIGGROW", 0.5, 5500, ["splash2", "splash3", "splash4", "splash5"]),
            ("RAIN_SPLASHUP", 0.1, 25, ["splash_up1", "splash_up2"])])
        with self.assertRaisesRegex(ValueError, "has no RAIN_SPLASHUP"):
            sky.parse_rain("\n".join(particle_cfg().decode().split("\n")[:-3]))
        with self.assertRaisesRegex(ValueError, "line 1: .*2 numbers, 37 wanted"):
            sky.parse_rain("RAINDROP 1 2\n")


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_fixture_roundtrip(self):
        want = cache.sky_fixture()
        r = run_tool("fixture", self.dir / "fx")
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        self.assertFalse(Path(str(self.dir / "fx") + ".tmp").exists())
        got = cache.read_sky(str(self.dir / "fx"))
        self.assertEqual(got["sha256"], want["sha256"])
        self.assertEqual(got["lights"], want["lights"])
        self.assertEqual(got["rain"], want["rain"])
        self.assertEqual(got["textures"], want["textures"])
        self.assertEqual([t.name for t in got["textures"]], ["corona"])
        self.assertEqual(got["textures"][0].format, cache.FORMATS["BGRA8"])
        self.assertEqual([(l.model, l.flash) for l in got["lights"]], [("testlamp", 0), ("testlamp", 1)])
        tc = got["timecyc"]
        self.assertEqual(tc, [[[f32(x) for x in r] for r in w] for w in want["timecyc"]])
        col = lambda r, a, n=3: r[a:a + n]
        night, noon = tc[0][0], tc[0][12]
        self.assertEqual((col(night, 0), col(night, 3), col(night, 6), col(night, 9)),
                         ([74.0] * 2 + [46.0], [100.0, 100.0, 105.0], [0.0, 0.0, 5.0], [5.0] * 3))
        self.assertEqual([night[i] for i in (20, 21, 22, 24, 25)], [1.0, 200.0, 100.0, 2000.0, 100.0])
        self.assertEqual((col(noon, 0), col(noon, 3), col(noon, 6), col(noon, 9)),
                         ([85.0] * 3, [255.0] * 3, [90.0, 200.0, 255.0], [255.0] * 3))
        self.assertEqual([noon[i] for i in (20, 21, 22, 24, 25)], [f32(0.3), 150.0, 0.0, 2000.0, 10.0])
        for w in range(4):
            for h in range(24):
                midday = w == 0 and 12 <= h <= 18
                self.assertEqual(tc[w][h][:24] == noon[:24], midday, (w, h))
                if w < 3 and not midday:
                    self.assertEqual(tc[w][h], night)
        for h in range(24):
            self.assertEqual((tc[3][h][24], tc[3][h][25]), (200.0, -30.0))
        self.assertEqual({tuple(tc[3][h][:24]) for h in range(24)}, {tuple(night[:24])})
        self.assertEqual((self.dir / "fx" / "index.txt").read_text(),
                         "g3sky 1 %s\ntimecyc timecyc.bin\nlights lights.bin\nrain rain.txt\n" % want["sha256"])

    def test_atomic_rename(self):
        out = self.dir / "cache"
        fill = lambda f: cache.sky_write(f, cache.sky_fixture())
        sky.write_atomically(str(out), fill)
        self.assertTrue((out / "index.txt").is_file())
        self.assertFalse(os.path.exists(str(out) + ".tmp"))

        def boom(folder):
            Path(folder, "index.txt").write_text("partial")
            raise ValueError("boom")
        with self.assertRaises(ValueError):
            sky.write_atomically(str(out), boom)
        self.assertFalse(os.path.exists(str(out) + ".tmp"))
        self.assertEqual(cache.read_sky(str(out))["sha256"], cache.sky_fixture()["sha256"])
        other = self.dir / "other"
        os.makedirs(other)
        (other / "notes.doc").write_text("x")
        with self.assertRaises(ValueError):
            sky.write_atomically(str(other), lambda f: None)
        self.assertTrue((other / "notes.doc").exists())


class Convert(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def convert(self, **kw):
        iso = self.dir / "disc.iso"
        disc(iso, **kw)
        out = self.dir / "sky"
        r = run_tool("convert", iso, out)
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        return r.stdout.rstrip("\n"), out

    def test_synthetic_convert(self):
        line, out = self.convert()
        self.assertEqual(line, "converted timecyc 4x24, 3 lights of 2 models, 5 rain rows, %d textures; "
                               "not in particle.txd: none" % len(ALL_TEXTURES))
        c = cache.read_sky(str(out))
        self.assertEqual(c["timecyc"][2][5][7], f32(2000 + 5 * 40 + 7 + 0.5))
        # Sorted by model name (alamp, lamppost1), in IDE order within a model.
        self.assertEqual([(l.model, l.corona, l.flash) for l in c["lights"]],
                         [("alamp", "coronamoon", 1), ("lamppost1", "coronastar", 1), ("lamppost1", "corona", 0)])
        self.assertEqual(c["lights"][1].pos, (f32(-0.436), f32(0.045), f32(3.202)))
        self.assertEqual([r[0] for r in c["rain"]], list(cache.SKY_RAIN_NAMES))
        names = [t.name for t in c["textures"]]
        self.assertEqual(sorted(names), sorted(ALL_TEXTURES))
        self.assertEqual(len(names), len(set(names)))

    def test_missing_texture_listed(self):
        have = [n for n in ALL_TEXTURES if n not in ("raindrop2", "coronamoon")]
        line, out = self.convert(textures=have)
        self.assertEqual(line, "converted timecyc 4x24, 3 lights of 2 models, 5 rain rows, %d textures; "
                               "not in particle.txd: coronamoon, raindrop2" % len(have))
        c = cache.read_sky(str(out))
        self.assertEqual(sorted(t.name for t in c["textures"]), sorted(have))
        self.assertEqual(c["rain"][0][3], ["raindrop1", "raindrop2", "raindrop3", "raindrop4"])   # the names stay
        line, out = self.convert(textures=[])
        self.assertIn("0 textures; not in particle.txd: corona, ", line)

    def test_bad_disc(self):
        iso = self.dir / "disc.iso"
        ct.build_disc(iso, {"data/gta3.dat": b"\n"})
        r = run_tool("convert", iso, self.dir / "x")
        self.assertEqual((r.returncode, r.stdout), (2, ""))
        self.assertIn("the disc has no data/timecyc.dat", r.stderr)
        self.assertFalse((self.dir / "x").exists())


GATE = unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"),
                           "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")


@GATE
class Real(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(SCRATCH or cls.tmp.name) / "sky"
        cls.proc = run_tool("convert", os.environ["GTA3_XBOX_ISO"], cls.out)
        print("\n" + cls.proc.stdout.strip(), file=sys.stderr)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_real_convert(self):
        self.assertEqual(self.proc.returncode, 0, self.proc.stderr)
        self.assertTrue((self.out / "index.txt").read_text().startswith("g3sky 1 "))
        c = cache.read_sky(str(self.out))
        tc = c["timecyc"]
        col = lambda r, a, n=3: r[a:a + n]
        noon, mid = tc[0][12], tc[0][0]
        self.assertEqual((col(noon, 0), col(noon, 3), col(noon, 6), col(noon, 9)),
                         ([85.0] * 3, [255.0] * 3, [90.0, 200.0, 255.0], [255.0] * 3))
        self.assertEqual([noon[i] for i in (20, 21, 22, 24, 25)], [f32(0.3), 150.0, 0.0, 2000.0, 10.0])
        self.assertEqual((col(mid, 0), col(mid, 3), col(mid, 6), col(mid, 9)),
                         ([74.0, 74.0, 46.0], [100.0, 100.0, 105.0], [0.0, 0.0, 5.0], [5.0] * 3))
        self.assertEqual([mid[i] for i in (20, 21, 22)], [1.0, 200.0, 100.0])
        lights = c["lights"]
        self.assertEqual(sum(1 for l in lights if l.flash == 1), 864)
        self.assertEqual(sum(1 for l in lights if l.flash == 0), 143)
        self.assertEqual(sum(1 for l in lights if l.model.lower() == "trafficlight1"), 6)
        self.assertEqual([l.model.lower() for l in lights], sorted(l.model.lower() for l in lights))
        self.assertEqual([r[0] for r in c["rain"]], list(cache.SKY_RAIN_NAMES))
        self.assertTrue(all(r[1] > 0 and r[2] > 0 and r[3] for r in c["rain"]))
        names = {t.name.lower() for t in c["textures"]}
        self.assertTrue({"corona", "coronastar", "cloud1", "headlight", "raindrop1", "splash1"} <= names)
        self.assertLess(sum(f.stat().st_size for f in self.out.iterdir()), 2 * 1024 * 1024)


if __name__ == "__main__":
    unittest.main()
