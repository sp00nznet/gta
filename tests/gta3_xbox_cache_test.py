"""tools/gta3_xbox_cars.py and the cache format v1 (tools/gta3_xbox/cache.py):
the synthetic fixture read back and pinned byte by byte, a conversion of a
hand-built Xbox disc image (transforms, parts kept, paint, env map, wheels,
colours, textures), a conversion that fails midway leaving no folder, and
(only when GTA3_XBOX_ISO names the user's own GTA III Xbox disc image) the
real conversion into a temporary folder that is removed afterwards. No game
data is held here or written into the repository."""
import hashlib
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
sys.path.insert(0, str(ROOT / "tests"))
from gta3_xbox import cache, derive, rw, txd, xdvdfs  # noqa: E402
import gta3_xbox_cars as cars  # noqa: E402
import gta3_xbox_disc_test as disct  # noqa: E402  (the synthetic XDVDFS and Xbox container builders)
import gta3_xbox_rw_test as rwt  # noqa: E402  (the RenderWare chunk builders)

TOOL = ROOT / "tools" / "gta3_xbox_cars.py"
NONE = cache.NO_TEXTURE


def run_tool(*args):
    return subprocess.run([sys.executable, "-I", str(TOOL), *map(str, args)],
                          capture_output=True, text=True, timeout=1800)


# -- a hand-built disc ----------------------------------------------------------

def build_disc(path, files):
    """An XDVDFS image holding files {"dir/sub/name": bytes} (any depth)."""
    sec = xdvdfs.SECTOR
    tree = {"": {}}
    for p, data in files.items():
        parts = p.split("/")
        for i in range(1, len(parts)):
            tree.setdefault("/".join(parts[:i - 1]), {})[parts[i - 1]] = None
            tree.setdefault("/".join(parts[:i]), {})
        tree["/".join(parts[:-1])][parts[-1]] = data
    dirs = sorted(tree, key=lambda d: (d.count("/") if d else -1, d))
    size = {d: len(disct.directory([(0, 0, 0, n.encode()) for n in tree[d]])) for d in dirs}
    nxt, dir_sector = 33, {}
    for d in dirs:
        dir_sector[d] = nxt
        nxt += size[d] // sec
    file_sector, blobs = {}, []
    for p, data in files.items():
        file_sector[p] = nxt
        need = max(1, -(-len(data) // sec))
        blobs.append(data + b"\0" * (need * sec - len(data)))
        nxt += need
    image = bytearray(33 * sec)
    for d in dirs:
        entries = []
        for n, data in tree[d].items():
            full = (d + "/" + n) if d else n
            if data is None:
                entries.append((dir_sector[full], size[full], 0x10, n.encode()))
            else:
                entries.append((file_sector[full], len(data), 0x20, n.encode()))
        image += disct.directory(entries)
    for b in blobs:
        image += b
    vd = bytearray(sec)
    vd[0:20] = xdvdfs.MAGIC
    struct.pack_into("<II", vd, 0x14, 33, size[""])
    vd[0x7EC:0x800] = xdvdfs.MAGIC
    image[32 * sec:33 * sec] = vd
    Path(path).write_bytes(bytes(image))


def img_archive(entries):
    """(gta3.dir, gta3.img) for [(name, bytes)]."""
    d, data = b"", b""
    for name, b in entries:
        n = -(-len(b) // xdvdfs.SECTOR)
        d += struct.pack("<II", len(data) // xdvdfs.SECTOR, n) + name.encode().ljust(24, b"\0")
        data += b + b"\0" * (n * xdvdfs.SECTOR - len(b))
    return d, data


def geometry(positions, tris, mats, uvs=None):
    """A plain (not native) geometry: normals +z, uv from x and y (or uvs), no prelight.
    tris: (a, b, c, material)."""
    flags = rw.GEO_POSITIONS | rw.GEO_TEXTURED | rw.GEO_NORMALS | rw.GEO_LIGHT | rw.GEO_MODULATE
    n = len(positions)
    body = struct.pack("<IIII", flags | 1 << 16, len(tris), n, 1)
    body += b"".join(struct.pack("<2f", *(uvs[i] if uvs else positions[i][:2])) for i in range(n))
    body += b"".join(struct.pack("<4H", b, a, m, c) for a, b, c, m in tris)
    body += struct.pack("<4fII", 0, 0, 0, 9, 1, 1)
    body += b"".join(struct.pack("<3f", *p) for p in positions)
    body += struct.pack("<3f", 0, 0, 1) * n
    return rwt.chunk(rw.GEOMETRY, rwt.struct_chunk(body) + rwt.mat_list(mats) + rwt.ext())


def tex_dict(textures):
    """textures: (name, kind) with kind "bc1" or "bc3" (4x4, 1 level) or "bgra" (1x1)."""
    out = []
    for name, kind in textures:
        if kind in ("bc1", "bc3"):
            head = (0x0600, 0, 4, 4, 16, 1, 4, 0x0C if kind == "bc1" else 0x0F)
            payload = bytes([7]) * (8 if kind == "bc1" else 16)
        else:
            head = (0x0500, 1, 1, 1, 32, 1, 4, 0)
            payload = bytes([1, 2, 3, 4])
        body = struct.pack("<II", 5, 0x1106) + name.encode().ljust(32, b"\0") + bytes(32)
        body += struct.pack("<IHHHHBBBBI", head[0], head[1], 0, head[2], head[3], head[4], head[5], head[6],
                            head[7], len(payload))
        out.append(rwt.chunk(rw.TEXTURE_NATIVE, rwt.struct_chunk(body + payload) + rwt.ext()))
    return rwt.chunk(rw.TEX_DICTIONARY, rwt.struct_chunk(struct.pack("<HH", len(out), 0)) + b"".join(out)
                     + rwt.ext())


I3 = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
TURN_Z = ((0, 1, 0), (-1, 0, 0), (0, 0, 1))      # right +y, up -x: x -> y


def frame(name, parent, rot=I3, pos=(0, 0, 0)):
    return (name, parent, rot + (pos,))


def testcar_dff():
    frames = [frame("testcar", -1),
              frame("chassis_hi", 0, pos=(0, 0, 0.5)),
              frame("bonnet_dummy", 0, TURN_Z, (0, 1, 0)),
              frame("bonnet_hi_ok", 2, pos=(1, 0, 1)),
              frame("bonnet_hi_dam", 2),
              frame("chassis_vlo", 0),
              frame("door_lf_hi_dam01", 0),
              frame("wheel_lf_dummy", 0, pos=(-1, 1.5, 0.25)),
              frame("wheel_rb_dummy", 2, pos=(-1.5, -1, 0.25)),
              frame("taillights", 0, pos=(0, -2, 0.375)),
              frame("brakelights", 0, pos=(0, -2, 0.5)),
              frame("headlights", 2, pos=(0.5, 0.25, 0.25)),
              frame("Ped_FrontSeat", 0, pos=(0.5, 0.25, -0.25)),
              frame("door_lf_dummy", 2, pos=(0.5, 1, 0)),
              frame("door_rf_dummy", 0, pos=(1, 1.5, 0))]
    fx = struct.pack("<IIfII", 2, 2, 0.5, 0, 0) + struct.pack("<I", 0)  # a MatFX env map
    body = geometry([(-1, -2, 0), (1, -2, 0), (1, 2, 0), (-1, 2, 0)],
                    [(0, 1, 2, 2), (0, 2, 3, 0), (1, 2, 3, 1)],
                    [rwt.material((60, 255, 0, 255), "BodyTex", specular=0.5),
                     rwt.material((255, 0, 175, 255)),
                     rwt.material((200, 200, 200, 255), "gentex", matfx=fx)])
    bonnet = geometry([(0, 0, 0), (0.5, 0, 0), (0, 0.5, 0)], [(0, 1, 2, 0)],
                      [rwt.material((128, 128, 128, 255), "missingtex", specular=0.25)])
    far = geometry([(50, 50, 50), (51, 50, 50), (50, 51, 50)], [(0, 1, 2, 0)], [rwt.material((1, 2, 3, 255))])
    return rwt.clump(frames, [body, bonnet, far], [(1, 0), (3, 1), (4, 2), (5, 2), (6, 2)])


def ring_tube_dff():
    """A square tube of rings every 1.0 in y from -4 to 4 (length 8), whose uv repeats every 2: period 2."""
    corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    pos, uvs, tris = [], [], []
    for r in range(9):
        for i, (x, z) in enumerate(corners):
            pos.append((x, r - 4.0, z))
            uvs.append((i / 4.0, float(r % 2)))
    for r in range(8):
        for i in range(4):
            a, b = r * 4 + i, r * 4 + (i + 1) % 4
            tris += [(a, b, b + 4, 0), (a, b + 4, a + 4, 0)]
    body = geometry(pos, tris, [rwt.material((200, 200, 200, 255), "bodytex")], uvs)
    return rwt.clump([frame("testtrain", -1), frame("chassis_hi", 0)], [body], [(1, 0)])


def wheels_dff():
    frames = [frame("Group01", -1), frame("wheel_test", 0, pos=(5, 0, 0)),
              frame("wheel_test_l0", 1, pos=(0.01, 0, 0)), frame("wheel_test_l1", 1)]
    disc = geometry([(0, -0.5, -0.5), (0, 0.5, -0.5), (0, 0, 0.5)], [(0, 1, 2, 0)],
                    [rwt.material((255, 255, 255, 255), "wheeltex", specular=0.9)])
    low = geometry([(0, -9, -9), (0, 9, -9), (0, 0, 9)], [(0, 1, 2, 0)], [rwt.material((255, 255, 255, 255))])
    return rwt.clump(frames, [disc, low], [(2, 0), (3, 1)])


DEFAULT_IDE = """# a hand-built default.ide
objs
160, wheel_test, generic, 2, 20, 100, 0
170, grenade, generic, 1, 100, 0
171, testgun, generic, 1, 100, 0
end
cars
# Id, Model, Txd, Type, Handling, Game name, Class, Frq, Lvl, Comprules, wheel id, wheel scale
90,\ttestcar, \ttestcar, \tcar, \tTESTCAR, \tTESTCAR, \tpoorfamily, 10, 7, 0, 160, 0.75
91,\ttestboat, \ttestboat, \tboat, \tPREDATOR, \tTESTBT, \tignore, 1, 7, 0
92,\tghostcar, \tghostcar, \tcar, \tTESTCAR, \tGHOST, \tignore, 1, 7, 0, 160, 0.7
{extra}end
peds
0, null, generic, PLAYER1, STAT_PLAYER, player, 7f
end
"""

CARCOLS = """# a hand-built carcols.dat
col
10,20,30\t\t# 0 one
40,50,60\t\t# 1 two
70,80,90\t\t# 2 three
end
car
testcar, 0,1, 2,0
nothere
testcar, 0,1, 2,0, 1,2, 0,0, 1,1, 2,2, 0,2, 1,0, 2,1
nothere, 1,1
end
"""


def weapons_dff():
    frames = [frame("Group01", -1), frame("testgun", 0, pos=(5, 0, 0)),
              frame("testgun_l0", 1, pos=(0.01, 0, 0)), frame("testgun_l1", 1)]
    gun = geometry([(0, 0, 0), (0, 0.5, 0), (0, 0, 0.25)], [(0, 1, 2, 0)],
                   [rwt.material((255, 255, 255, 255), "misctex")])      # only models/misc.txd holds it
    low = geometry([(0, -9, -9), (0, 9, -9), (0, 0, 9)], [(0, 1, 2, 0)], [rwt.material((255, 255, 255, 255))])
    return rwt.clump(frames, [gun, low], [(2, 0), (3, 1)])


# A hand-built data/weapon.dat in the disc's layout: name, fire type, 9 numbers, the fire offset (L, M, N), two clips,
# four frames, the model id (V: default.ide's objs id) and the flags. testgun is objs 171.
WEAPON_DAT = """# a hand-built weapon.dat
# A            B           C     D    E    F    G   H    I     J      K     L     M      N
Unarmed        MELEE       2.8   750  300  1000 8   -1.0 0.5   -1.0   -1.0  0.1   0.65   0.2   FIGHTppunch  KICK_floor 0 99 12 12 -1  0
TestGun        INSTANT_HIT 30.0  250  350  12   25  -1.0 -1.0  -1.0   -1.0  0.30  -0.05  0.09  WEAPON_hgun  null       8 15 9  9  171 192
Grenade        PROJECTILE  30.0  100  1    1    75  0.25 -1.0  800.0  1.0   0.0   0.0    0.0   WEAPON_start WEAPON_throw 0 99 99 10 170 1060

ENDWEAPONDATA
"""


SHOT_NAMES = tuple(n for n, _ in cars.SHOT_TEXTURES)
SHOT_FORMATS = {n: "bc3" if mode == "blend" else "bc1" for n, mode in cars.SHOT_TEXTURES}
DEFAULT_PARTICLE = {**dict.fromkeys(("Reflection01", "shad_car", "shad_ped", "corona", "water_old"), "bc1"),
                    **SHOT_FORMATS}


def synthetic_disc(path, extra_cars=(), damaged=None, particle=DEFAULT_PARTICLE,
                   weapons=True, misc=True, train=False, weapon_dat=None):
    """The hand-built disc. extra_cars: more ide car lines; damaged: a model
    whose .dff in the archive overruns its clump; particle: the textures of
    models/particle.txd, a tuple of names (all BC1) or a {name: format} dict
    (None: no such file); weapons: models/Generic/weapons.dff;
    misc: models/misc.txd, the weapons' textures; train: an IDE entry
    of type train, testtrain, with a ring-tube model; weapon_dat: the text
    of data/weapon.dat (None: no such file)."""
    entries = [("testcar.dff", disct.xbox_entry(testcar_dff())),
               ("testcar.txd", tex_dict([("bodytex", "bc1"), ("unused", "bc1")])),
               ("wheels.txd", tex_dict([("wheeltex", "bc1")]))]
    for name in extra_cars:
        dff = testcar_dff()
        if name == damaged:
            dff = dff[:len(dff) // 2]
        entries += [(name + ".dff", dff), (name + ".txd", tex_dict([("bodytex", "bc1")]))]
    if train:
        entries += [("testtrain.dff", ring_tube_dff()), ("testtrain.txd", tex_dict([("bodytex", "bc1")]))]
    d, data = img_archive(entries)
    extra = "95,\ttesttrain, testtrain, train, TRAIN, X, ignore, 1, 7, 0\n" if train else ""
    extra += "".join("93,\t%s, %s, car, TESTCAR, X, ignore, 1, 7, 0, 160, 0.7\n" % (n, n) for n in extra_cars)
    files = {} if particle is None else {"models/particle.txd": tex_dict([(n, "bc1") for n in particle] if not isinstance(particle, dict)
                                                       else list(particle.items()))}
    if weapons:
        files["models/Generic/weapons.dff"] = weapons_dff()
    if misc:
        files["models/misc.txd"] = tex_dict([("misctex", "bc1"), ("unusedmisc", "bc1")])
    if weapon_dat is not None:
        files["data/weapon.dat"] = weapon_dat.encode()
    build_disc(path, {
        **files,
        "data/default.ide": DEFAULT_IDE.replace("{extra}", extra).encode(),
        "data/carcols.dat": CARCOLS.encode(),
        "models/gta3.dir": d,
        "models/gta3.img": data,
        "models/generic.txd": tex_dict([("gentex", "bgra"), ("wheeltex", "bgra")]),
        "models/Generic/wheels.DFF": wheels_dff(),
    })


class Fixture(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_fixture_roundtrip(self):
        out = self.dir / "fx"
        r = run_tool("fixture", out)
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        self.assertFalse(Path(str(out) + ".tmp").exists())
        want = cache.fixture()
        got = cache.read(out)
        self.assertEqual(got.sha256, want.sha256)
        self.assertEqual((got.cars, got.wheels), ([("testcar", "testcar.g3m")], [("testwheel", "testwheel.g3m")]))
        self.assertEqual(got.textures, want.textures)
        for f in ("testcar.g3m", "testwheel.g3m"):
            g, w = got.models[f], want.models[f]
            self.assertEqual((g.bbox_min, g.bbox_max, g.colpairs), (w.bbox_min, w.bbox_max, w.colpairs))
            self.assertEqual((g.wheel_name, g.wheel_scale, g.wheel_points), (w.wheel_name, w.wheel_scale,
                                                                               w.wheel_points))
            self.assertEqual(len(g.parts), len(w.parts))
            for gp, wp in zip(g.parts, w.parts):
                self.assertEqual((gp.name, gp.matrix), (wp.name, wp.matrix))
                self.assertEqual(gp.vertices, wp.vertices)
                self.assertEqual(gp.indices, wp.indices)
                self.assertEqual(gp.subs, wp.subs)
        self.assertEqual(got.models, want.models)

        # The bytes themselves, so a reader and writer wrong the same way fail.
        idx = (out / "index.txt").read_bytes()
        self.assertEqual(idx, b"g3cars 1 %s\ncar testcar testcar.g3m\nwheel testwheel testwheel.g3m\n"
                         % hashlib.sha256(b"g3cars fixture").hexdigest().encode())
        tb = (out / "textures.bin").read_bytes()
        self.assertEqual(tb[:12], b"G3TX" + struct.pack("<II", 1, 1))
        self.assertEqual(tb[12:44], b"testtex".ljust(32, b"\0"))
        self.assertEqual(struct.unpack_from("<IHHHHI", tb, 44), (0, 2, 2, 2, 1, 20))
        self.assertEqual(len(tb), 12 + 48 + 20)
        self.assertEqual(tb[60:64], bytes([255, 0, 0, 255]))
        car = (out / "testcar.g3m").read_bytes()
        self.assertEqual(car[:8], b"G3MD\1\0\0\0")
        self.assertEqual(struct.unpack_from("<6f2I", car, 8), (-1, -2, 0.5, 1, 2, 1, 2, 2))
        self.assertEqual(car[40:52], bytes([60, 255, 0, 255, 0, 175, 0, 0, 0, 255, 255, 255]))
        self.assertEqual(car[52:76], b"testwheel".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<fI", car, 76), (0.75, 6))
        self.assertEqual(car[84:108], b"wheel_lf_dummy".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<3f", car, 108), (-1, 1.5, 0.25))
        self.assertEqual(car[84 + 4 * 36:84 + 4 * 36 + 24], b"headlights".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<3f", car, 84 + 4 * 36 + 24), (0.75, 2, 0.5))
        self.assertEqual(car[84 + 5 * 36:84 + 5 * 36 + 24], b"taillights".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<3f", car, 84 + 5 * 36 + 24), (0.75, -2, 0.5))
        part = 84 + 6 * 36
        self.assertEqual(car[part:part + 24], b"chassis_hi".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<12f3I", car, part + 24),
                         (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0.5, 4, 6, 2))
        v = part + 84
        self.assertEqual(struct.unpack_from("<8f4B", car, v), (-1, -2, 0, 0, 0, 1, 0, 0, 0, 0, 0, 255))
        i = v + 4 * 36
        self.assertEqual(struct.unpack_from("<6H", car, i), (0, 1, 2, 0, 2, 3))
        s = i + 12
        self.assertEqual(car[s:s + 20], struct.pack("<III", 0, 3, 0) + bytes([1, 1, 0, 0, 60, 255, 0, 255]))
        self.assertEqual(car[s + 20:s + 40], struct.pack("<III", 3, 3, NONE) + bytes([2, 0, 0, 0, 255, 0, 175, 255]))
        bonnet = s + 40
        self.assertEqual(car[bonnet:bonnet + 12], b"bonnet_hi_ok")
        self.assertEqual(len(car), bonnet + 84 + 3 * 36 + 3 * 2 + 20)

    def test_reader_refuses_damage(self):
        out = self.dir / "fx"
        self.assertEqual(run_tool("fixture", out).returncode, 0)
        car = out / "testcar.g3m"
        good = car.read_bytes()
        car.write_bytes(good[:-1])
        with self.assertRaisesRegex(ValueError, "testcar.g3m: truncated"):
            cache.read(out)
        car.write_bytes(good + b"\0")
        with self.assertRaisesRegex(ValueError, "testcar.g3m: 1 bytes past the end"):
            cache.read(out)
        car.write_bytes(good[:4] + struct.pack("<I", 4) + good[8:])
        with self.assertRaisesRegex(ValueError, "not a v1, v2 or v3 model"):
            cache.read(out)
        car.write_bytes(good)
        (out / "index.txt").write_text("g3cars 4 " + "0" * 64 + "\n")
        with self.assertRaisesRegex(ValueError, "first line"):
            cache.read(out)

    def fixture_v2(self):
        out = self.dir / "fx2"
        r = run_tool("fixture-v2", out)
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        self.assertFalse(Path(str(out) + ".tmp").exists())
        return out

    def test_fixture_v2_roundtrip(self):
        out = self.fixture_v2()
        want = cache.fixture_v2()
        got = cache.read(out)
        self.assertEqual(got.version, 2)
        self.assertEqual(got.fx, [("fire", "testfire")])
        self.assertEqual(got.models, want.models)
        self.assertEqual(got.textures, want.textures)
        self.assertEqual([t.name for t in got.textures], ["testtex", "testfire"])
        # The bytes: the index, and the model's v2 additions.
        idx = (out / "index.txt").read_bytes()
        self.assertEqual(idx, b"g3cars 2 %s\ncar testcar testcar.g3m\nwheel testwheel testwheel.g3m\nfx fire testfire\n"
                         % hashlib.sha256(b"g3cars fixture").hexdigest().encode())
        car = (out / "testcar.g3m").read_bytes()
        self.assertEqual(car[:8], b"G3MD\2\0\0\0")
        self.assertEqual(struct.unpack_from("<6f2I", car, 8), (-1, -2, 0.5, 1, 2, 1, 3, 2))
        fx = 84 + 6 * 36
        self.assertEqual(struct.unpack_from("<I", car, fx)[0], 2)
        self.assertEqual(car[fx + 4:fx + 28], b"engine".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<3f", car, fx + 28), (0, 1.5, 0.75))
        self.assertEqual(car[fx + 40:fx + 64], b"exhaust".ljust(24, b"\0"))
        self.assertEqual(struct.unpack_from("<3f", car, fx + 64), (-0.5, -2, 0.25))
        part = fx + 76
        self.assertEqual(car[part:part + 10], b"chassis_hi")
        self.assertEqual(car[part + 84:part + 92], struct.pack("<B3xi", 0, -1))

    def test_pairs(self):
        c = cache.read(self.fixture_v2())
        parts = c.models["testcar.g3m"].parts
        names = [p.name for p in parts]
        ok, dam = names.index("bonnet_hi_ok"), names.index("bonnet_hi_dam")
        self.assertEqual((parts[ok].pair, parts[ok].dam), (dam, 0))
        self.assertEqual((parts[dam].pair, parts[dam].dam), (ok, 1))
        self.assertEqual((parts[0].pair, parts[0].dam), (-1, 0))
        # The wheel model has no pairs.
        self.assertEqual([(p.dam, p.pair) for p in c.models["testwheel.g3m"].parts], [(0, -1)])
        # Matching by the name without _ok or _dam.
        self.assertEqual(cache.pair_parts(["door_lf_dam", "chassis_hi", "door_lf_ok", "extra1", "x_dam01"]),
                         [(1, 2), (0, -1), (0, 0), (0, -1), (1, -1)])

    def test_pairs_tolerant(self):
        # The five spellings of the disc: each dented part pairs with its intact one, both ways.
        names = ["boot_hi_ok", "boot_hi_dam01", "wing_lf_hi_ok01", "wing_lf_hi_dam", "bump_rear_hi_ok",
                 "bump_rear_dam", "door_rr_hi_ok", "door_rr_hi_dam\t", "door_lf_hi_oka", "door_lf_hi_dama"]
        self.assertEqual(cache.pair_parts(names),
                         [(0, 1), (1, 0), (0, 3), (1, 2), (0, 5), (1, 4), (0, 7), (1, 6), (0, 9), (1, 8)])
        # No intact part to pair with: the dented part stays alone.
        self.assertEqual(cache.pair_parts(["chassis_hi", "bump_rear_hi_dam"]), [(0, -1), (1, -1)])
        self.assertEqual(cache.pair_parts(["chassis_hi", "bonnet_hi_ok", "windscreen_hi_ok"]),
                         [(0, -1), (0, -1), (0, -1)])
        # An exact pair is never taken by a tolerant match.
        self.assertEqual(cache.pair_parts(["a_hi_ok", "a_hi_dam", "a_ok01", "a_dam"]),
                         [(0, 1), (1, 0), (0, 3), (1, 2)])

    def test_fx_points(self):
        c = cache.read(self.fixture_v2())
        self.assertEqual(c.models["testcar.g3m"].fx_points,
                         [("engine", (0.0, 1.5, 0.75)), ("exhaust", (-0.5, -2.0, 0.25))])
        self.assertEqual(c.models["testwheel.g3m"].fx_points, [])

    def test_v1_stays_v1(self):
        out = self.dir / "fx1"
        self.assertEqual(run_tool("fixture", out).returncode, 0)
        c = cache.read(out)
        self.assertEqual((c.version, c.fx), (1, []))
        self.assertEqual([(p.dam, p.pair) for p in c.models["testcar.g3m"].parts], [(0, -1), (0, -1)])

    def test_reader_refuses_v2_damage(self):
        out = self.fixture_v2()
        car = out / "testcar.g3m"
        good = car.read_bytes()
        car.write_bytes(good[:-1])
        with self.assertRaisesRegex(ValueError, "testcar.g3m: truncated"):
            cache.read(out)
        car.write_bytes(good)
        idx = (out / "index.txt").read_bytes()
        (out / "index.txt").write_bytes(idx.replace(b"fx fire", b"fx mist"))
        with self.assertRaisesRegex(ValueError, "fx role 'mist'"):
            cache.read(out)
        (out / "index.txt").write_bytes(idx.replace(b"testfire", b"nofire"))
        with self.assertRaisesRegex(ValueError, "fx fire texture 'nofire'"):
            cache.read(out)
        (out / "index.txt").write_bytes(idx.replace(b"g3cars 2", b"g3cars 1"))
        with self.assertRaisesRegex(ValueError, "line 4"):                # no fx lines in a v1 index
            cache.read(out)


    def fixture_v3(self):
        out = self.dir / "fx3"
        r = run_tool("fixture-v3", out)
        self.assertEqual((r.returncode, r.stderr), (0, ""), r.stdout)
        self.assertFalse(Path(str(out) + ".tmp").exists())
        return out

    def test_fixture_v3_roundtrip(self):
        out = self.fixture_v3()
        want = cache.fixture_v3()
        got = cache.read(out)
        self.assertEqual(got.version, 3)
        self.assertEqual(got.weapons, [("testgun", "weapon_testgun.g3m")])
        self.assertEqual(got.models, want.models)
        self.assertEqual(got.textures, want.textures)
        self.assertEqual(got, want)
        car = got.models["testcar.g3m"]
        self.assertEqual([n for n, _ in car.people_points],
                         ["ped_frontseat", "ped_backseat", "door_lf_dummy", "door_rf_dummy"])
        self.assertEqual(got.models["testwheel.g3m"].people_points, [])
        gun = got.models["weapon_testgun.g3m"]
        self.assertEqual((len(gun.parts), len(gun.parts[0].vertices), gun.parts[0].matrix[:4]), (1, 3, (1, 0, 0, 0)))
        self.assertEqual((gun.wheel_name, gun.wheel_points, gun.people_points), ("", [], []))
        self.assertEqual(gun.fx_points, [("muzzle", (0.0, 0.5, 0.125))])
        self.assertNotEqual(gun.parts[0].subs[0].tex, NONE)
        # The bytes: the index, the model's version and its people block.
        idx = (out / "index.txt").read_bytes()
        self.assertEqual(idx, b"g3cars 3 %s\ncar testcar testcar.g3m\nwheel testwheel testwheel.g3m\nfx fire testfire\n"
                              b"weapon testgun weapon_testgun.g3m\n" % hashlib.sha256(b"g3cars fixture").hexdigest().encode())
        data = (out / "testcar.g3m").read_bytes()
        self.assertEqual(data[:8], b"G3MD\3\0\0\0")
        people = 84 + 6 * 36 + 4 + 2 * 36
        self.assertEqual(struct.unpack_from("<I", data, people)[0], 4)
        self.assertEqual(data[people + 4:people + 28], b"ped_frontseat".ljust(24, b"\0"))
        x, y, z = struct.unpack_from("<3f", data, people + 28)
        self.assertEqual((round(x, 6), round(y, 6), round(z, 6)), (0.4, 0.07, -0.26))
        part = people + 4 + 4 * 36
        self.assertEqual(data[part:part + 10], b"chassis_hi")
        wheel = (out / "testwheel.g3m").read_bytes()
        self.assertEqual(struct.unpack_from("<2I", wheel, 72), (0, 0))                # nfx, npeople: none

    def test_v2_stays_v2(self):
        out = self.fixture_v2()
        c = cache.read(out)
        self.assertEqual((c.version, c.weapons), (2, []))
        self.assertEqual(c.models["testcar.g3m"].people_points, [])
        self.assertEqual((out / "testcar.g3m").read_bytes()[:8], b"G3MD\2\0\0\0")
        with self.assertRaisesRegex(ValueError, "people points in a v2 model"):
            cache.write_model(str(self.dir / "x.g3m"), cache.fixture_v3().models["testcar.g3m"], cache.VERSION_2)

    def test_reader_refuses_v3_damage(self):
        out = self.fixture_v3()
        car = out / "testcar.g3m"
        good = car.read_bytes()
        people = 84 + 6 * 36 + 4 + 2 * 36
        car.write_bytes(good[:people + 4 + 36 + 5])               # cut inside the people block
        with self.assertRaisesRegex(ValueError, "testcar.g3m: truncated"):
            cache.read(out)
        car.write_bytes(good[:people] + struct.pack("<I", 9) + good[people + 4:])      # npeople too big
        with self.assertRaisesRegex(ValueError, "testcar.g3m"):
            cache.read(out)
        car.write_bytes(good)
        idx = (out / "index.txt").read_bytes()
        (out / "index.txt").write_bytes(idx.replace(b"g3cars 3", b"g3cars 2"))
        with self.assertRaisesRegex(ValueError, "index.txt line 5"):                   # a weapon line in a v2 index
            cache.read(out)
        (out / "index.txt").write_bytes(idx.replace(b"g3cars 3", b"g3cars 1").replace(b"fx fire testfire\n", b""))
        with self.assertRaisesRegex(ValueError, "index.txt line 4"):
            cache.read(out)
        (out / "index.txt").write_bytes(idx.replace(b"weapon_testgun.g3m", b"missing.g3m"))
        with self.assertRaises(OSError):
            cache.read(out)


class Convert(unittest.TestCase):
    def test_convert_writes_a_version_the_game_reads(self):
        import re
        c = (ROOT / "src" / "macos" / "gta2_cars3d.c").read_text()
        m = re.search(r'^#define G3C_VERSIONS "([0-9 ]+)"', c, re.M)
        self.assertTrue(m, "the loader's G3C_VERSIONS line is gone")
        accepted = {int(v) for v in m.group(1).split()}
        # what the converter writes: the index version and every model's, from its source
        src = (ROOT / "tools" / "gta3_xbox_cars.py").read_text()
        written = set(re.findall(r"cache\.write_model\([^\n]*cache\.VERSION(_[23])?\)", src))
        self.assertEqual(written, {"_3"})
        self.assertEqual(accepted, {cache.VERSION, cache.VERSION_2, cache.VERSION_3})
        self.assertIn("cache.VERSION_3", src.split("cache.write_index(", 1)[1].split("\n", 1)[0])

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_synthetic_convert(self):
        iso = self.dir / "s.iso"
        synthetic_disc(iso)
        out = self.dir / "cars"
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stderr, "")
        self.assertEqual(r.stdout, "converted 1 cars, 1 wheels, 17 textures; skipped: testboat (boat), "
                                   "ghostcar (no ghostcar.dff in gta3.img)\n"
                                   "env map: Reflection01 from particle.txd\n"
                                   "fx textures: smoke 0, fire 0, explosion 0, flame 0; not in particle.txd: "
                                   + ", ".join(n for _, ns in cars.FX_TEXTURES for n in ns) + "\n"
                                   "shadows: shad_car, shad_ped from particle.txd\n"
                                   "coronas: corona from particle.txd\n"
                                   "water: water_old from particle.txd\n"
                                   "shots: " + ", ".join(SHOT_NAMES) + " from particle.txd\n"
                                   "people points: frontseat 1, backseat 0, doors lf 1 rf 1 lr 0 rr 0\n"
                                   "weapons: testgun from weapons.dff; muzzles: 0 from weapon.dat's fire offsets "
                                   "(no data/weapon.dat), the box's far end for testgun\n"
                                   "derived: none; not written: train_s (no model train), "
                                   "train_flat (no model train_s), linerun_cab (no model linerun), "
                                   "linerun_box (no model linerun)\n"
                                   "unpaired: testcar door_lf_hi_dam01\n"
                                   "textures not found (drawn untextured): testcar: missingtex\n")
        self.assertEqual(sorted(p.name for p in out.iterdir()),
                         ["index.txt", "testcar.g3m", "textures.bin", "weapon_testgun.g3m",
                          "wheel_test.g3m"])
        self.assertFalse(Path(str(out) + ".tmp").exists())
        c = cache.read(out)
        self.assertEqual(c.sha256, hashlib.sha256(iso.read_bytes()).hexdigest())
        self.assertEqual((c.cars, c.wheels), ([("testcar", "testcar.g3m")], [("wheel_test", "wheel_test.g3m")]))
        self.assertEqual(c.weapons, [("testgun", "weapon_testgun.g3m")])
        names = [t.name for t in c.textures]
        # "unused" and misc.txd's "unusedmisc" are not stored; of particle.txd only the env map, the two blob shadows, the corona, the water and the shots.
        self.assertEqual(sorted(names), sorted(["Reflection01", "bodytex", "corona", "gentex", "misctex", "shad_car",
                                                "shad_ped", "water_old", "wheeltex"] + list(SHOT_NAMES)))
        tex = {t.name: t for t in c.textures}
        self.assertEqual((tex["bodytex"].format, tex["bodytex"].w, tex["bodytex"].mips),
                         (cache.FORMATS["BC1"], 4, [bytes([7]) * 8]))
        self.assertEqual((tex["gentex"].format, tex["gentex"].mips, tex["gentex"].has_alpha),
                         (cache.FORMATS["BGRA8"], [bytes([1, 2, 3, 4])], True))
        # The wheel texture comes from the archive's wheels.txd, not generic.txd's namesake.
        self.assertEqual(tex["wheeltex"].format, cache.FORMATS["BC1"])

        m = c.models["testcar.g3m"]
        # Kept: chassis_hi, bonnet_hi_ok and the _dam parts; not _vlo.
        self.assertEqual([p.name for p in m.parts], ["chassis_hi", "bonnet_hi_ok", "bonnet_hi_dam",
                                                     "door_lf_hi_dam01"])
        self.assertEqual([(p.dam, p.pair) for p in m.parts], [(0, -1), (0, 2), (1, 1), (1, -1)])
        chassis, bonnet = m.parts[:2]
        self.assertEqual(c.version, 3)
        # The people points: the first of each name found, in PEOPLE_DUMMIES' order, through the frame chain
        # (door_lf_dummy sits under bonnet_dummy: x -> y, at (0,1,0)).
        self.assertEqual(m.people_points, [("ped_frontseat", (0.5, 0.25, -0.25)), ("door_lf_dummy", (-1, 1.5, 0)),
                                           ("door_rf_dummy", (1, 1.5, 0))])
        # No engine or exhaust dummy: from the bbox (-1,-2,0.5)..(1,2.5,1).
        f32 = lambda x: struct.unpack("<f", struct.pack("<f", x))[0]
        self.assertEqual(m.fx_points, [("engine", (0, 1.875, f32(0.6))), ("exhaust", (-0.5, -2, f32(0.2)))])
        self.assertEqual(chassis.matrix, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0.5))
        # bonnet_dummy (x -> y, at (0,1,0)) then (1,0,1): (0,2,1).
        self.assertEqual(bonnet.matrix, (0, -1, 0, 0, 1, 0, 0, 2, 0, 0, 1, 1))
        self.assertEqual((m.bbox_min, m.bbox_max), ((-1, -2, 0.5), (1, 2.5, 1)))
        # The last line for a model wins; GTA III reads 16 indices of it (8
        # pairs); a one-word model line inside "car" does not end the section.
        c0, c1, c2 = (10, 20, 30), (40, 50, 60), (70, 80, 90)
        self.assertEqual(m.colpairs, [(c0, c1), (c2, c0), (c1, c2), (c0, c0), (c1, c1), (c2, c2), (c0, c2),
                                      (c1, c0)])
        self.assertEqual((m.wheel_name, m.wheel_scale), ("wheel_test", 0.75))
        # The wheel dummies, then headlights and taillights (in that order,
        # whatever the frames' order; brakelights are not kept).
        self.assertEqual(m.wheel_points, [("wheel_lf_dummy", (-1, 1.5, 0.25)), ("wheel_rb_dummy", (1, -0.5, 0.25)),
                                          ("headlights", (-0.25, 1.5, 0.25)), ("taillights", (0, -2, 0.375))])
        self.assertEqual(chassis.vertices[1], (1, -2, 0, 0, 0, 1, 1, -2, 0, 0, 0, 255))
        # One sub-mesh per material used, in material order.
        bt = names.index("bodytex")
        self.assertEqual(chassis.subs, [
            cache.SubMesh(0, 3, bt, 1, 1, (60, 255, 0, 255)),           # specular 0.5: env mapped
            cache.SubMesh(3, 3, NONE, 2, 0, (255, 0, 175, 255)),
            cache.SubMesh(6, 3, names.index("gentex"), 0, 0, (200, 200, 200, 255))])  # MatFX, specular 0: none
        self.assertEqual(chassis.indices, [0, 2, 3, 1, 2, 3, 0, 1, 2])
        self.assertEqual(bonnet.subs, [cache.SubMesh(0, 3, NONE, 0, 1, (128, 128, 128, 255))])

        w = c.models["wheel_test.g3m"]
        self.assertEqual([p.name for p in w.parts], ["wheel_test_l0"])
        # GTA III gives a wheel atomic a fresh frame: its frames are dropped.
        self.assertEqual(w.parts[0].matrix, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0))
        self.assertEqual((w.bbox_min, w.bbox_max), ((0, -0.5, -0.5), (0, 0.5, 0.5)))
        self.assertEqual(w.parts[0].subs, [cache.SubMesh(0, 3, names.index("wheeltex"), 0, 1, (255, 255, 255, 255))])
        self.assertEqual((w.wheel_name, w.wheel_points, w.colpairs), ("", [], []))

        # The weapon: its _l0 atomic alone, at the identity (its frames' offsets dropped), with its texture from models/misc.txd (after generic.txd).
        g = c.models["weapon_testgun.g3m"]
        self.assertEqual([p.name for p in g.parts], ["testgun_l0"])
        self.assertEqual(g.parts[0].matrix, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0))
        self.assertEqual((g.bbox_min, g.bbox_max), ((0, 0, 0), (0, 0.5, 0.25)))
        self.assertEqual(g.parts[0].subs, [cache.SubMesh(0, 3, names.index("misctex"), 0, 0, (255, 255, 255, 255))])
        self.assertEqual((g.wheel_name, g.wheel_points, g.people_points, g.colpairs), ("", [], [], []))
        # Its muzzle: no data/weapon.dat, so the middle of the box's face at the far end of its longest side (y, 0.5).
        self.assertEqual(g.fx_points, [("muzzle", (0, 0.5, 0.125))])

        # Converting again replaces the folder.
        (out / "stale.g3m").write_bytes(b"x")
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertFalse((out / "stale.g3m").exists())
        # A folder that is not a cache is never replaced.
        other = self.dir / "mine"
        other.mkdir()
        (other / "notes.txt").write_text("keep")
        r = run_tool("convert", iso, other)
        self.assertEqual(r.returncode, 2)
        self.assertIn("not a GTA III cars cache", r.stderr)
        self.assertEqual((other / "notes.txt").read_text(), "keep")
        # A run stopped between its two renames left the cache as .old: the
        # next run puts it back first, even if that run then fails.
        old = Path(str(out) + ".old")
        out.rename(old)
        bad = self.dir / "bad.iso"
        bad.write_bytes(bytes(70 * 1024))
        r = run_tool("convert", bad, out)
        self.assertEqual(r.returncode, 2)
        self.assertFalse(old.exists())
        self.assertEqual(cache.read(out).cars, [("testcar", "testcar.g3m")])

    def test_synthetic_derived(self):
        iso = self.dir / "s.iso"
        synthetic_disc(iso, train=True)
        lst = self.dir / "derived.txt"
        lst.write_text("testtrain_s testtrain periods:-3,3,4,3.5,5\n"
                       "testtrain_x testtrain periods:-3,3,4,7.5,9\n"
                       "testtrain_c testtrain close:-1,1\n"
                       "testtrain_f testtrain_c erase:-inf,inf,-inf,inf,0,inf\n")
        out = self.dir / "cars"
        r = run_tool("convert", iso, out, "--derived", lst)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(r.stderr, "")
        derived = [x for x in r.stdout.splitlines() if x.startswith("derived: ")]
        self.assertEqual(len(derived), 1)
        self.assertRegex(derived[0], r"^derived: testtrain_s \(testtrain, closed 2 x 2 between y -3 and 3: "
                                     r"4\.00 x 2\.00 x 2\.00.*\), testtrain_c \(testtrain, closed y -1\.\.1: ")
        self.assertTrue(derived[0].endswith("; not written: testtrain_x (no whole number of periods gives a "
                                            "length in [7.5, 9] (period 2, length 8, 1 to 3 periods))"), derived[0])
        self.assertIn(", testtrain_f (testtrain_c, erased ", derived[0])
        self.assertEqual(sorted(p.name for p in out.iterdir()),
                         ["index.txt", "testcar.g3m", "testtrain_c.g3m", "testtrain_f.g3m", "testtrain_s.g3m",
                          "textures.bin", "weapon_testgun.g3m", "wheel_test.g3m"])
        c = cache.read(out)
        self.assertIn(("testtrain_s", "testtrain_s.g3m"), c.cars)
        self.assertEqual([n for n, _ in c.cars], ["testcar", "testtrain_s", "testtrain_c", "testtrain_f"])
        self.assertNotIn("testtrain.g3m", c.models)
        m = c.models["testtrain_s.g3m"]
        self.assertEqual(m.bbox_max[1] - m.bbox_min[1], 4.0)
        self.assertEqual((m.wheel_name, m.wheel_points), ("", []))
        self.assertEqual(c.models["testtrain_c.g3m"].bbox_max[1] - c.models["testtrain_c.g3m"].bbox_min[1], 6.0)
        self.assertEqual(c.models["testtrain_f.g3m"].bbox_max[2], 0.0)       # a later line derives from an earlier one
        self.assertIn("bodytex", [t.name for t in c.textures])                # the train's textures are stored

    def test_derived_name_of_a_car_is_refused(self):
        iso = self.dir / "s.iso"
        synthetic_disc(iso, train=True)
        lst = self.dir / "derived.txt"
        lst.write_text("testcar testtrain close:-1,1\n")
        r = run_tool("convert", iso, self.dir / "cars", "--derived", lst)
        self.assertEqual(r.returncode, 2)
        self.assertIn("derived model named like GTA III's car testcar", r.stderr)
        self.assertFalse((self.dir / "cars").exists())

    def test_weapons_absent(self):
        iso = self.dir / "nw.iso"
        synthetic_disc(iso, weapons=False)
        out = self.dir / "cars-nw"
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("\nweapons: none (no models/Generic/weapons.dff)\n", r.stdout)
        self.assertNotIn("weapon", (out / "index.txt").read_text())
        self.assertEqual(cache.read(out).weapons, [])
        self.assertFalse(any(p.name.startswith("weapon_") for p in out.iterdir()))

    def test_weapon_muzzle_point(self):
        # No fire offset: the middle of the box's face at the far end (from the hand, the origin) of its longest side.
        lo, hi = (-0.1, -0.02, -0.03), (0.4, 0.02, 0.05)
        for got in (cars.muzzle_point(lo, hi, None), cars.muzzle_point(lo, hi, (0.0, 0.0, 0.0))):
            for g, w in zip(got, (0.4, 0.0, 0.01)):
                self.assertAlmostEqual(g, w, places=6)
        # The same box as a weapon's _l0 atomic: the model carries it as the fx point "muzzle".
        frames = [frame("Group01", -1), frame("boxgun", 0), frame("boxgun_l0", 1)]
        geo = geometry([lo, hi, (0, 0, 0)], [(0, 1, 2, 0)], [rwt.material((255, 255, 255, 255))])
        clump = rw.read_clump(rwt.clump(frames, [geo], [(2, 0)]), "box.dff")
        m = cars.weapon_model(clump, "boxgun", (), None)
        self.assertEqual([n for n, _ in m.fx_points], ["muzzle"])
        for g, w in zip(m.fx_points[0][1], (0.4, 0.0, 0.01)):
            self.assertAlmostEqual(g, w, places=6)
        # A fire offset wins over the box, whatever the box.
        self.assertEqual(cars.muzzle_point(lo, hi, (0.3, -0.05, 0.09)), (0.3, -0.05, 0.09))
        m = cars.weapon_model(clump, "boxgun", (), None, fire=(0.3, -0.05, 0.09))
        self.assertEqual(m.fx_points, [("muzzle", (0.3, -0.05, 0.09))])
        # The far end on the negative side, and a tie between the ends goes to the positive one.
        self.assertEqual(cars.muzzle_point((-0.6, -0.01, -0.02), (0.1, 0.01, 0.02), None), (-0.6, 0.0, 0.0))
        self.assertEqual(cars.muzzle_point((-0.5, -0.01, 0.0), (0.5, 0.01, 0.0), None), (0.5, 0.0, 0.0))

    def test_parse_weapon_dat(self):
        got = cars.parse_weapon_dat(WEAPON_DAT)
        self.assertEqual(got, {171: (0.30, -0.05, 0.09)})            # Unarmed has no model, Grenade no offset
        self.assertEqual(cars.parse_weapon_dat("# only a comment\nENDWEAPONDATA\nX 1 2\n"), {})
        with self.assertRaisesRegex(ValueError, r"weapon.dat line 2: .*fields"):
            cars.parse_weapon_dat("# a\nColt45 INSTANT_HIT 30.0 250\n")
        with self.assertRaisesRegex(ValueError, r"weapon.dat line 1: "):
            cars.parse_weapon_dat(WEAPON_DAT.splitlines()[3].replace("171", "x") + "\n")

    def test_weapon_fire_offset(self):
        iso = self.dir / "wd.iso"
        synthetic_disc(iso, weapon_dat=WEAPON_DAT)
        out = self.dir / "cars-wd"
        r = run_tool("convert", iso, out)
        self.assertEqual((r.returncode, r.stderr), (0, ""))
        self.assertIn("\nweapons: testgun from weapons.dff; muzzles: 1 from weapon.dat's fire offsets, "
                      "the box's far end for none\n", r.stdout)
        f32 = lambda *v: tuple(struct.unpack("<f", struct.pack("<f", x))[0] for x in v)
        self.assertEqual(cache.read(out).models["weapon_testgun.g3m"].fx_points, [("muzzle", f32(0.30, -0.05, 0.09))])
        # A weapon.dat line that cannot be read stops the conversion, naming the file and the line.
        synthetic_disc(iso, weapon_dat="# x\nTestGun INSTANT_HIT 30.0\n")
        r = run_tool("convert", iso, self.dir / "cars-bad")
        self.assertEqual(r.returncode, 2)
        self.assertIn("weapon.dat line 2", r.stderr)

    def test_weapon_textures_need_misc_txd(self):
        # The weapons' own textures are in models/misc.txd: found there, and said so when it is absent.
        for misc in (True, False):
            iso = self.dir / "m.iso"
            synthetic_disc(iso, misc=misc)
            out = self.dir / "cars-misc"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            c = cache.read(out)
            gun = c.models["weapon_testgun.g3m"].parts[0].subs[0]
            names = [t.name for t in c.textures]
            if misc:
                self.assertEqual(names[gun.tex], "misctex")
                self.assertNotIn("unusedmisc", names)
                self.assertNotIn("testgun: misctex", r.stdout)
            else:
                self.assertEqual(gun.tex, NONE)
                self.assertNotIn("misctex", names)
                self.assertIn("textures not found (drawn untextured): testcar: missingtex; testgun: misctex\n", r.stdout)

    def test_synthetic_fx(self):
        iso = self.dir / "f.iso"
        synthetic_disc(iso, particle=("Reflection01", "smokeII_2", "smokeII_1", "flame1", "explo01", "flame01",
                                      "coronastar"))
        out = self.dir / "cars-fx"
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("\nfx textures: smoke 2, fire 1, explosion 1, flame 1; not in particle.txd: smokeII_3, "
                      "smokeII_4, flame5, explo04,", r.stdout)
        c = cache.read(out)
        # In FX_TEXTURES' (phase) order, not the file's.
        self.assertEqual(c.fx, [("smoke", "smokeII_1"), ("smoke", "smokeII_2"), ("fire", "flame1"),
                                ("explosion", "explo01"), ("flame", "flame01")])
        self.assertEqual([t.name for t in c.textures].count("coronastar"), 1)      # a shot texture, not an fx one

    def test_env_map_absent(self):
        for particle, why in ((None, "none (no models/particle.txd)"),
                              (("coronastar",), "none (no reflection01 in particle.txd)")):
            iso = self.dir / "e.iso"
            synthetic_disc(iso, particle=particle)
            out = self.dir / "cars-env"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("\nenv map: %s\n" % why, r.stdout)
            self.assertIn("\nshadows: none%s; the 3D view keeps the dark rectangle\n"
                          % (" (no models/particle.txd)" if particle is None else "; not in particle.txd: shad_car, shad_ped"),
                          r.stdout)
            self.assertIn("converted 1 cars, 1 wheels, %d textures;" % (4 if particle is None else 5), r.stdout)
            self.assertNotIn("Reflection01", [t.name for t in cache.read(out).textures])

    def test_corona_absent(self):
        # A particle.txd without corona says so and stores no corona; with it, it is stored.
        for particle, say, kept in ((("Reflection01", "shad_car", "shad_ped"), "none; not in particle.txd: corona", []),
                                    (None, "none (no models/particle.txd)", []),
                                    (("Reflection01", "corona"), "corona from particle.txd", ["corona"])):
            iso = self.dir / "co.iso"
            synthetic_disc(iso, particle=particle)
            out = self.dir / "cars-corona"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertRegex(r.stdout, r"\nshadows: [^\n]*\ncoronas: %s\nwater: " % re.escape(say))
            self.assertEqual([t.name for t in cache.read(out).textures if t.name == "corona"], kept)

    def test_shadows_absent(self):
        # A disc whose particle.txd lacks one or both blob shadows says so (the game's "convert again"
        # line then points at this one), and stores what it has.
        for particle, say, kept in ((("Reflection01",), "none; not in particle.txd: shad_car, shad_ped", []),
                                    (("Reflection01", "shad_car"), "shad_car from particle.txd; not in particle.txd: shad_ped",
                                     ["shad_car"])):
            iso = self.dir / "sh.iso"
            synthetic_disc(iso, particle=particle)
            out = self.dir / "cars-shad"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("\nshadows: %s; the 3D view keeps the dark rectangle\n" % say, r.stdout)
            self.assertEqual(sorted(t.name for t in cache.read(out).textures if t.name.startswith("shad_")), kept)

    def test_water_absent(self):
        # A particle.txd without water_old, or no particle.txd, says so and stores no water.
        for particle, say in ((("Reflection01", "shad_car", "shad_ped"),
                               "none; not in particle.txd: water_old; the 3D view keeps the tiles"),
                              (None, "none (no models/particle.txd); the 3D view keeps the tiles")):
            iso = self.dir / "w.iso"
            synthetic_disc(iso, particle=particle)
            out = self.dir / "cars-water"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("\nwater: %s\nshots: " % say, r.stdout)
            self.assertNotIn("water_old", [t.name for t in cache.read(out).textures])

    def test_synthetic_shots(self):
        iso = self.dir / "sh8.iso"
        synthetic_disc(iso, particle={"Reflection01": "bc1", **SHOT_FORMATS, "bloodsplat2": "bc1", "bloodpool_64": "bc1"})
        out = self.dir / "cars-shots"
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("\nshots: " + ", ".join(SHOT_NAMES) + " from particle.txd\npeople points: ", r.stdout)
        tex = {t.name: t for t in cache.read(out).textures}
        self.assertLessEqual(set(SHOT_NAMES), set(tex))
        self.assertNotIn("bloodsplat2", tex)
        self.assertNotIn("bloodpool_64", tex)
        self.assertEqual({n: tex[n].format for n in SHOT_NAMES},
                         {n: cache.FORMATS["BC3" if n == "bullethitsmoke" else "BC1"] for n in SHOT_NAMES})

    def test_shots_absent(self):
        # A particle.txd without the shots, or none at all, says so and stores none; the cache still converts.
        for particle, say in ((("Reflection01", "gunflash1", "streek"),
                               "gunflash1, streek from particle.txd; not in particle.txd: gunflash2, gunflash3, "
                               "gunflash4, white, coronastar, bullethitsmoke"),
                              (("Reflection01",), "none; not in particle.txd: " + ", ".join(SHOT_NAMES)),
                              (None, "none (no models/particle.txd)")):
            iso = self.dir / "sa.iso"
            synthetic_disc(iso, particle=particle)
            out = self.dir / "cars-shots-absent"
            r = run_tool("convert", iso, out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertIn("\nshots: %s\npeople points: " % say, r.stdout)
            self.assertEqual([t.name for t in cache.read(out).textures if t.name in SHOT_NAMES],
                             [n for n in SHOT_NAMES if n in particle] if particle else [])

    def test_shot_wrong_format(self):
        # An add shot that is not BC1 and the blend shot that is not BC3 are left out and named.
        iso = self.dir / "wf.iso"
        synthetic_disc(iso, particle={**SHOT_FORMATS, "streek": "bc3", "bullethitsmoke": "bc1"})
        out = self.dir / "cars-shots-wf"
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("\nshots: gunflash1, gunflash2, gunflash3, gunflash4, white, coronastar from particle.txd; "
                      "wrong format (left out): streek (BC3, wants BC1), bullethitsmoke (BC1, wants BC3)\n", r.stdout)
        names = [t.name for t in cache.read(out).textures]
        self.assertNotIn("streek", names)
        self.assertNotIn("bullethitsmoke", names)

    def test_unknown_texture_format_is_a_value_error(self):
        with tempfile.TemporaryDirectory() as t:
            w = cache.TextureWriter(os.path.join(t, "textures.bin"))
            try:
                found = cars.Textures(w)
                odd = txd.Texture("odd", "", "PAL4", 4, 4, [bytes(8)], False)
                with self.assertRaisesRegex(ValueError, "texture 'odd' of testcar: format PAL4"):
                    found.index("ODD", ({"odd": odd},), "testcar")
                with self.assertRaisesRegex(ValueError, "texture format 7"):
                    w.add(cache.Texture("odd", 7, 4, 4, [bytes(8)], False))
            finally:
                w.close()

    def test_atomic_rename(self):
        iso = self.dir / "s.iso"
        synthetic_disc(iso, extra_cars=("goodcar", "badcar"), damaged="badcar")
        out = self.dir / "cars"
        tmp = Path(str(out) + ".tmp")
        tmp.mkdir()                                      # left by an earlier crash
        (tmp / "index.txt").write_text("g3cars 1 " + "0" * 64 + "\n")
        r = run_tool("convert", iso, out)
        self.assertEqual(r.returncode, 2)
        self.assertEqual(r.stdout, "")
        self.assertEqual(len(r.stderr.splitlines()), 1, r.stderr)
        self.assertRegex(r.stderr, r"^gta3_xbox_cars: badcar\.dff: chunk 0x.* overruns\n$")
        self.assertFalse(out.exists())
        self.assertFalse(tmp.exists())

    def test_bad_image_exits_2(self):
        bad = self.dir / "bad.iso"
        bad.write_bytes(bytes(70 * 1024))
        out = self.dir / "cars"
        r = run_tool("convert", bad, out)
        self.assertEqual(r.returncode, 2)
        self.assertEqual(r.stderr, "gta3_xbox_cars: not an Xbox XDVDFS image: %s\n" % bad)
        self.assertFalse(out.exists())
        self.assertFalse(Path(str(out) + ".tmp").exists())
        r = run_tool("convert", self.dir / "missing.iso", out)
        self.assertEqual(r.returncode, 2)
        self.assertEqual(len(r.stderr.splitlines()), 1)
        self.assertIn("missing.iso", r.stderr)


TRAIN_FLOOR_Z = 1.0005          # train_flat's erase floor in derived.txt
DERIVED = {d.name for d in derive.parse_list((ROOT / "tools" / "gta3_xbox" / "derived.txt").read_text())}


@unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"), "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")
class RealConvert(unittest.TestCase):
    def test_real_convert(self):
        with tempfile.TemporaryDirectory() as t:
            out = Path(t) / "gta3-cars"
            r = run_tool("convert", os.environ["GTA3_XBOX_ISO"], out)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertRegex(r.stdout, r"^converted \d+ cars, \d+ wheels, \d+ textures; skipped: ")
            self.assertIn("\nenv map: reflection01 from particle.txd\n", r.stdout)
            lines = (out / "index.txt").read_text().splitlines()
            self.assertTrue(lines[0].startswith("g3cars 3 "))
            self.assertGreaterEqual(sum(1 for x in lines if x.startswith("car ")), 40)
            self.assertTrue((out / "banshee.g3m").exists())
            self.assertIn("corona", [t.name for t in cache.read(out).textures])
            bobcat = cache.read_model(out / "bobcat.g3m")
            names = [p.name for p in bobcat.parts]
            dent = names.index("boot_hi_dam01")
            self.assertEqual(bobcat.parts[dent].pair, names.index("boot_hi_ok"))
            banshee = cache.read_model(out / "banshee.g3m")
            self.assertTrue(any(s.paint == 1 for p in banshee.parts for s in p.subs))
            points = [n for n, _ in banshee.wheel_points]
            self.assertEqual(points[-2:], ["headlights", "taillights"])
            self.assertEqual(sorted(points[:-2]), ["wheel_lb_dummy", "wheel_lf_dummy", "wheel_rb_dummy",
                                                   "wheel_rf_dummy"])
            self.assertGreaterEqual(struct.unpack_from("<I", (out / "textures.bin").read_bytes(), 8)[0], 50)
            c = cache.read(out)                          # every file whole and consistent
            self.assertEqual(len(c.sha256), 64)
            for _, f in c.cars:
                m = c.models[f]
                self.assertTrue(m.parts)
                if f[:-4] in DERIVED:
                    continue                                 # no wheel (the train), or the box's, or the cab's alone
                self.assertTrue(m.wheel_name)
                self.assertIn((m.wheel_name, m.wheel_name + ".g3m"), c.wheels)
                self.assertFalse(any("_vlo" in p.name or "_lo" in p.name for p in m.parts))
                self.assertLessEqual(len(m.colpairs), 8)
                self.assertEqual([n for n, _ in m.fx_points], ["engine", "exhaust"])
            self.assertEqual({f[:-4] for _, f in c.cars} & DERIVED, DERIVED)
            names = {t.name for t in c.textures}
            self.assertLessEqual({"shad_car", "shad_ped"}, names)     # GTA III's blob shadows
            self.assertIn("water_old", names)                         # GTA III's water
            self.assertIn("\nwater: water_old from particle.txd\n", r.stdout)
            self.assertLessEqual(set(SHOT_NAMES), names)                  # GTA III's shots, by name
            tex = {t.name: t for t in c.textures}
            for n, mode in cars.SHOT_TEXTURES:
                self.assertEqual(tex[n].format, cache.FORMATS["BC3" if mode == "blend" else "BC1"], n)
            for role in cache.FX_ROLES:
                lines_of_role = [t for r, t in c.fx if r == role]
                self.assertGreaterEqual(len(lines_of_role), 1, role)
                self.assertTrue(set(lines_of_role) <= names)
            self.assertTrue(c.weapons)
            self.assertRegex(r.stdout, r"\nweapons: .* from weapons.dff; muzzles: \d+ from weapon.dat's fire offsets, ")
            for w, f in c.weapons:                       # every weapon has its muzzle (weapon.dat's, or the box's)
                m = c.models[f]
                self.assertEqual([n for n, _ in m.fx_points], ["muzzle"], w)
                print("%s: muzzle %s, box %s..%s" % (w, tuple(round(x, 3) for x in m.fx_points[0][1]),
                                                     tuple(round(x, 3) for x in m.bbox_min),
                                                     tuple(round(x, 3) for x in m.bbox_max)), file=sys.stderr)

    def test_real_derived(self):
        with tempfile.TemporaryDirectory() as t:
            out = Path(t) / "gta3-cars"
            r = run_tool("convert", os.environ["GTA3_XBOX_ISO"], out)
            self.assertEqual(r.returncode, 0, r.stderr)
            line = [x for x in r.stdout.splitlines() if x.startswith("derived: ")]
            self.assertEqual(len(line), 1)
            print("\n" + line[0], file=sys.stderr)
            c = cache.read(out)
            written = {f[:-4] for _, f in c.cars} & DERIVED
            for name in DERIVED - written:
                self.assertRegex(line[0], r"%s \(" % name)           # listed with a reason
            length = lambda m: m.bbox_max[1] - m.bbox_min[1]
            if "train_s" in written:
                self.assertTrue(7.5 <= length(c.models["train_s.g3m"]) <= 12)
                self.assertEqual(c.models["train_s.g3m"].wheel_name, "")
            if "train_flat" in written:
                flat, short = c.models["train_flat.g3m"], c.models["train_s.g3m"]
                self.assertAlmostEqual(length(flat), length(short), places=4)   # float32 boxes
                self.assertLessEqual(flat.bbox_max[2], TRAIN_FLOOR_Z)
            if "linerun_cab" in written:
                self.assertTrue(4.1 <= length(c.models["linerun_cab.g3m"]) <= 6.9)
            if "linerun_box" in written:
                names = [n for n, _ in c.models["linerun_box.g3m"].wheel_points]
                self.assertNotIn("wheel_lf_dummy", names)
                self.assertNotIn("wheel_rf_dummy", names)

    def test_real_convert_v2(self):
        with tempfile.TemporaryDirectory() as t:
            out = Path(t) / "gta3-cars"
            r = run_tool("convert", os.environ["GTA3_XBOX_ISO"], out)
            self.assertEqual(r.returncode, 0, r.stderr)
            lines = (out / "index.txt").read_text().splitlines()
            self.assertTrue(lines[0].startswith("g3cars 3 "))
            fx = [x.split(" ") for x in lines if x.startswith("fx ")]
            for role in cache.FX_ROLES:
                self.assertGreaterEqual(sum(1 for x in fx if x[1] == role), 1, role)
            banshee = cache.read_model(out / "banshee.g3m")
            dams = [(i, p) for i, p in enumerate(banshee.parts) if p.dam]
            self.assertGreaterEqual(len(dams), 4)
            for i, p in dams:
                self.assertTrue(p.name.count("_dam"), p.name)
                self.assertGreaterEqual(p.pair, 0, p.name)
                self.assertEqual(banshee.parts[p.pair].pair, i)
                self.assertEqual(banshee.parts[p.pair].dam, 0)
            size = sum(f.stat().st_size for f in out.iterdir())
            print("\ncache v3 folder: %.2f MB, %d files" % (size / 1e6, len(list(out.iterdir()))), file=sys.stderr)
            self.assertLess(size, 24 * 1024 * 1024)

    def test_real_convert_v3(self):
        with tempfile.TemporaryDirectory() as t:
            out = Path(t) / "gta3-cars"
            r = run_tool("convert", os.environ["GTA3_XBOX_ISO"], out)
            self.assertEqual(r.returncode, 0, r.stderr)
            print("\n" + r.stdout, file=sys.stderr)
            c = cache.read(out)
            self.assertEqual(c.version, 3)
            for car in ("kuruma", "police"):
                names = [n for n, _ in c.models[car + ".g3m"].people_points]
                for want in ("ped_frontseat", "door_lf_dummy", "door_rf_dummy"):
                    self.assertIn(want, names, car)
            weapons = dict(c.weapons)
            for w in "colt45 uzi ak47 m16 shotgun rocket flame molotov grenade sniper bat".split():
                self.assertIn(w, weapons)
                m = c.models[weapons[w]]
                self.assertEqual(len(m.parts), 1, w)
                self.assertEqual((m.wheel_points, m.people_points), ([], []), w)
                self.assertEqual([n for n, _ in m.fx_points], ["muzzle"], w)
                for i, sub in enumerate(m.parts[0].subs):   # every GTA III weapon material names a texture
                    self.assertNotEqual(sub.tex, cache.NO_TEXTURE, "%s sub-mesh %d" % (w, i))


if __name__ == "__main__":
    unittest.main()
