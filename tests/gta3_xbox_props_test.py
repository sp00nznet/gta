"""The GTA III props cache (format v1, tools/gta3_xbox/cache.py's g3props
part), the IDE reader and the converter tools/gta3_xbox_props.py: the
synthetic fixture written and read back, the atomic rename, a 2dfx line, the
damaged-atomic rule, and (only when GTA3_XBOX_ISO names the user's own GTA III
Xbox disc image) a real conversion. No game data is held here."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from gta3_xbox import cache, ide  # noqa: E402
import gta3_xbox_props as props  # noqa: E402

TOOL = ROOT / "tools" / "gta3_xbox_props.py"
NAMES = ROOT / "tools" / "gta3_xbox" / "propnames.txt"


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
        c = cache.props_fixture()
        out = self.dir / "cache"
        os.makedirs(out)
        cache.props_write(str(out), c)
        self.assertEqual(cache.props_read_cache(str(out)), c)
        back = cache.read_props(str(out))
        self.assertEqual(sorted(back), ["testcone", "testlamp", "testtree"])
        lamp = back["testlamp"]
        self.assertEqual(len(lamp.atomics), 1)
        self.assertEqual([l.pos for l in lamp.lights], [(2.0, 0.0, 5.0)])
        self.assertEqual((lamp.bbox_min[2], lamp.bbox_max[2]), (-3.0, 3.0))
        self.assertEqual([a.role for a in back["testcone"].atomics], [0, 1])
        self.assertEqual(len(back["testtree"].atomics), 1)
        self.assertEqual(len(cache.read_textures(str(out / "textures.bin"))), 1)
        r = run_tool("fixture", self.dir / "fx")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(cache.props_read_cache(str(self.dir / "fx")), c)
        self.assertTrue((self.dir / "fx" / "index.txt").read_text().startswith("g3props 1 "))

    def test_atomic_rename(self):
        out = self.dir / "cache"
        props.write_atomically(str(out), lambda f: cache.props_write(f, cache.props_fixture()))
        self.assertTrue((out / "index.txt").is_file())
        self.assertFalse(os.path.exists(str(out) + ".tmp"))

        def boom(folder):
            Path(folder, "index.txt").write_text("partial")
            raise ValueError("boom")
        with self.assertRaises(ValueError):
            props.write_atomically(str(out), boom)
        self.assertFalse(os.path.exists(str(out) + ".tmp"))
        self.assertEqual(cache.props_read_cache(str(out)), cache.props_fixture())
        other = self.dir / "other"
        os.makedirs(other)
        (other / "notes.doc").write_text("x")
        with self.assertRaises(ValueError):
            props.write_atomically(str(other), lambda f: None)
        self.assertTrue((other / "notes.doc").exists())

    def test_reader_refuses_damage(self):
        out = self.dir / "cache"
        os.makedirs(out)
        cache.props_write(str(out), cache.props_fixture())
        p = out / "testlamp.g3o"
        p.write_bytes(p.read_bytes()[:-5])
        with self.assertRaisesRegex(ValueError, "testlamp.g3o"):
            cache.read_props(str(out))

    def test_ide_2dfx_synthetic(self):
        text = ("objs\n1393, lamppost1, dynsigns, 2, 59, 58, 0\nend\n"
                "2dfx\n"
                '1393, -0.436, 0.045, 3.202, 249, 145, 34, 200, 0, "coronastar", "shad_exp", 100, 18, 2.5, 8, 0, 1, 0, 0, 0\n'
                '1393, 0, 0, 1, 0, 0, 0, 0, 1, "x"\n'
                "end\n")
        objs, lights = ide.parse_ide(text)
        self.assertEqual(objs[1393].dists, [59.0, 58.0])
        (l,) = lights[1393]
        self.assertEqual(l.pos, (-0.436, 0.045, 3.202))
        self.assertEqual(l.rgba, (249, 145, 34, 200))
        self.assertEqual((l.corona_size, l.range, l.flash), (2.5, 18.0, 1))
        with self.assertRaisesRegex(ValueError, "line 2"):
            ide.parse_ide("2dfx\n1, 0, 0, 0, 1, 2, 3, 200, 0, 1\nend\n")

    def test_sources(self):
        """The stage 3 names resolve on a fixture IDE: a weapon from weapons.dff, an icon and the mine from gta3.img;
        a name the IDE lacks, or whose model is in neither place, is a Skip with its reason (the summary says it)."""
        text = ("objs\n173, colt45, generic, 1, 30, 0\n175, rocket, generic, 1, 50, 0\n"
                "1362, health, icons, 1, 100, 0\n1324, mine, mine, 1, 100, 0\n1384, bonus, bonus, 1, 100, 0\n"
                "182, bomb, generic, 1, 50, 0\nend\n")
        objs, _ = ide.parse_ide(text, "default.ide")
        by_name = {o.model.lower(): o for o in objs.values()}
        in_arc = {"health.dff", "icons.txd", "mine.dff", "mine.txd", "bonus.dff"}
        atoms = {"colt45_l0", "rocket_l0", "uzi_l0"}
        self.assertEqual(props.source_of("colt45", by_name, in_arc, atoms), ("weapon", objs[173]))
        self.assertEqual(props.source_of("rocket", by_name, in_arc, atoms), ("weapon", objs[175]))
        self.assertEqual(props.source_of("health", by_name, in_arc, atoms), ("img", objs[1362]))
        self.assertEqual(props.source_of("mine", by_name, in_arc, atoms), ("img", objs[1324]))
        with self.assertRaisesRegex(props.Skip, "not in the loaded IDE files"):
            props.source_of("rocketla", by_name, in_arc, atoms)
        with self.assertRaisesRegex(props.Skip, "no bonus.txd"):
            props.source_of("bonus", by_name, in_arc, atoms)
        with self.assertRaisesRegex(props.Skip, "no bomb.dff in gta3.img and no bomb_l0 in weapons.dff"):
            props.source_of("bomb", by_name, in_arc, atoms)
        names = props.read_names(NAMES.read_text())
        for n in ("colt45", "uzi", "ak47", "m16", "shotgun", "rocket", "flame", "molotov", "grenade", "sniper", "bat",
                  "health", "bodyarmour", "adrenaline", "bribe", "bonus", "info", "package1", "killfrenzy", "mine"):
            self.assertIn(n, names)
        self.assertNotIn("rocketla", names)
        self.assertEqual(len(names), len(set(names)))

    def test_weapon_atomic(self):
        """weapons.dff's "<name>_l0": the one atomic; none or two is a Skip naming the count, not an error that
        stops the conversion."""
        from types import SimpleNamespace as NS
        frames = [NS(name="colt45_L0"), NS(name="uzi_l0"), NS(name="uzi_l0")]
        clump = NS(frames=frames, atomics=[NS(frame=0), NS(frame=1), NS(frame=2)])
        self.assertIs(props.weapon_atomic(clump, "colt45"), clump.atomics[0])
        with self.assertRaisesRegex(props.Skip, "2 atomics named uzi_l0"):
            props.weapon_atomic(clump, "uzi")
        with self.assertRaisesRegex(props.Skip, "0 atomics named bat_l0"):
            props.weapon_atomic(clump, "bat")

    def test_whole_atomic_required(self):
        """A model whose clump has only the damaged atomic (IDE distance index 1, no index 0) is a Skip with its
        reason, said once by the summary line: the C loader refuses a .g3o with no whole atomic, and with it the
        whole cache. write_prop refuses to write one."""
        from types import SimpleNamespace as NS
        g = NS(positions=[(0.0, 0.0, 0.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)], triangles=[(0, 1, 2)], tri_materials=[0],
               materials=[NS(texture=None, rgba=(255, 255, 255, 255))], uvs=None, prelight=None)
        obj = NS(model="thing", dists=[59.0, 58.0])
        only_damaged = NS(frames=[NS(name="thing_L1")], atomics=[NS(frame=0, geometry=g)])
        with self.assertRaisesRegex(props.Skip, "no atomic for IDE distance index 0"):
            props.prop_model(only_damaged, obj, [], ({}, {}), None)
        both = NS(frames=[NS(name="thing_L0"), NS(name="thing_L1")], atomics=[NS(frame=0, geometry=g), NS(frame=1, geometry=g)])
        self.assertEqual([a.role for a in props.prop_model(both, obj, [], ({}, {}), None).atomics], [0, 1])
        m = cache.props_fixture().models["testcone.g3o"]
        damaged_only = cache.PropModel(m.bbox_min, m.bbox_max, m.lights, [m.atomics[1]])
        with self.assertRaisesRegex(ValueError, "no whole atomic"):
            cache.write_prop(str(self.dir / "bad.g3o"), damaged_only)
        self.assertFalse((self.dir / "bad.g3o").exists())

    def test_damaged_rule(self):
        roles = lambda d: tuple(r for _, r in ide.atomic_roles(d))
        self.assertEqual(roles((59, 58)), (0, 1))
        self.assertEqual(roles((78, 250, 60)), (0, 1))
        self.assertEqual(ide.atomic_roles((78, 250, 60)), [(0, 0), (2, 1)])
        self.assertEqual(roles((55,)), (0,))
        self.assertEqual(roles((50, 60)), (0,))


GATE = unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"),
                           "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")


@GATE
class Real(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.out = Path(cls.tmp.name) / "props"
        cls.proc = run_tool("convert", os.environ["GTA3_XBOX_ISO"], cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def test_real_convert(self):
        self.assertEqual(self.proc.returncode, 0, self.proc.stderr)
        self.assertRegex(self.proc.stdout, r"^converted \d+ props, \d+ lights, \d+ textures; skipped: ")
        lines = (self.out / "index.txt").read_text().split("\n")
        self.assertTrue(lines[0].startswith("g3props 1 "))
        done = {l.split()[1] for l in lines if l.startswith("prop ")}
        summary = self.proc.stdout.split("\n")[0]
        for n in props.read_names(NAMES.read_text()):
            self.assertTrue(n in done or ("%s (" % n) in summary, n)
        c = cache.read_props(str(self.out))
        for n in ("colt45", "uzi", "rocket", "bat", "health", "bodyarmour", "bribe", "bonus", "package1", "killfrenzy",
                  "mine"):
            self.assertIn(n, c, n)                  # stage 3's collectables, from weapons.dff and gta3.img
            self.assertEqual(len(c[n].atomics), 1, n)
        for n in ("lamppost1", "doublestreetlght1", "trafficlight1"):
            self.assertGreaterEqual(len(c[n].lights), 1, n)
        self.assertEqual(len(c["trafficcone"].atomics), 1)
        self.assertEqual(len(c["lamppost1"].atomics), 2)
        for m in c.values():
            for a in m.atomics:
                self.assertTrue(all(s.envmap == 0 for s in a.subs))
        size = sum(f.stat().st_size for f in self.out.iterdir())
        self.assertLess(size, 3 * 1024 * 1024)


if __name__ == "__main__":
    unittest.main()
