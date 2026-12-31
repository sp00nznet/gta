"""tools/gta3_xbox's readers for GTA III's people: the Skin PLG (0x116) and
HAnim PLG (0x11E) of a ped's clump, and the ANPK animation package, on
hand-built bytes, and (only when GTA3_XBOX_ISO names the user's own GTA III
Xbox disc image) cop.dff and anim/ped.ifp from the disc. No game data is held
here or written anywhere."""
import math
import os
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from gta3_xbox import ifp, img, rw, skin, xdvdfs  # noqa: E402


def skin_body(used, weights_indices, inv, n_bones, max_w):
    """A Skin PLG struct body. used: bone ids by used index; weights_indices:
    per vertex (weights, used indices); inv: bone id -> 12 floats (3 x 4, rows)."""
    used_tab = list(used) + [0xFFFFFFFF] * (256 - len(used))
    to_used = [0] * 256
    for i, b in enumerate(used):
        to_used[b] = i
    stride = 3 * max_w
    out = struct.pack("<II", 5, n_bones) + struct.pack("<256I", *used_tab) + struct.pack("<256I", *to_used)
    out += struct.pack("<IIII", len(used), max_w, 0x164320, stride)
    for w, ix in weights_indices:
        out += bytes(w) + b"".join(struct.pack("<H", 3 * i) for i in ix)
    for b in range(n_bones):
        r = inv.get(b, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0))
        # RW 4x4: right, up, at, pos rows with pad words
        out += struct.pack("<16f", r[0], r[4], r[8], 0, r[1], r[5], r[9], 0, r[2], r[6], r[10], 0, r[3], r[7], r[11], 1)
    return out + b"\0" * 12


def anpk(anims):
    """anims: (name, [(bone, kind, keys)]) with keys of floats per key."""
    def ck(tag, body):
        return tag + struct.pack("<I", len(body)) + body

    body = b""
    for name, bones in anims:
        nb = name.encode() + b"\0"
        body += b"NAME" + struct.pack("<I", len(nb)) + nb + b"\0" * (-len(nb) % 4)
        dg = ck(b"INFO", struct.pack("<II", len(bones), 0))
        for bone, kind, keys in bones:
            anim = bone.encode().ljust(28, b"\0") + struct.pack("<III", len(keys), 0, max(len(keys) - 1, 0))
            anim += struct.pack("<ii", -1, -1)[:8 if kind != "KR00" else 4]   # KR00 here: the 0x2C variant
            kc = ck(kind.encode(), b"".join(struct.pack("<%df" % len(k), *k) for k in keys)) if keys else b""
            dg += ck(b"CPAN", ck(b"ANIM", anim) + kc)
        body += ck(b"DGAN", dg)
    info = ck(b"INFO", struct.pack("<I", len(anims)) + b"ped\0")
    return b"ANPK" + struct.pack("<I", len(info) + len(body)) + info + body


def quat_from_matrix(m):
    """x, y, z, w of a frame's 3 x 4 matrix (columns right, up, at)."""
    r = [[m[i][j] for j in range(3)] for i in range(3)]
    t = r[0][0] + r[1][1] + r[2][2]
    if t > 0:
        s = math.sqrt(t + 1) * 2
        q = ((r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s, s / 4)
    elif r[0][0] >= r[1][1] and r[0][0] >= r[2][2]:
        s = math.sqrt(1 + r[0][0] - r[1][1] - r[2][2]) * 2
        q = (s / 4, (r[0][1] + r[1][0]) / s, (r[0][2] + r[2][0]) / s, (r[2][1] - r[1][2]) / s)
    elif r[1][1] >= r[2][2]:
        s = math.sqrt(1 + r[1][1] - r[0][0] - r[2][2]) * 2
        q = ((r[0][1] + r[1][0]) / s, s / 4, (r[1][2] + r[2][1]) / s, (r[0][2] - r[2][0]) / s)
    else:
        s = math.sqrt(1 + r[2][2] - r[0][0] - r[1][1]) * 2
        q = ((r[0][2] + r[2][0]) / s, (r[1][2] + r[2][1]) / s, s / 4, (r[1][0] - r[0][1]) / s)
    return q


def quat_diff(a, b):
    """The mean absolute component difference of two rotations (sign aligned)."""
    if sum(x * y for x, y in zip(a, b)) < 0:
        b = tuple(-x for x in b)
    return sum(abs(x - y) for x, y in zip(a, b)) / 4


def mul34(a, b):
    """a * b for 3 x 4 affine matrices."""
    out = []
    for i in range(3):
        row = [sum(a[i][k] * b[k][j] for k in range(3)) for j in range(4)]
        row[3] += a[i][3]
        out.append(row)
    return out


class Skin(unittest.TestCase):
    def test_skin_synthetic(self):
        inv = {2: (1, 0, 0, -5, 0, 1, 0, -6, 0, 0, 1, -7)}
        body = skin_body([2, 0], [((0x7F, 0x80), (0, 1)), ((255, 0), (1, 0))], inv, 4, 2)
        sk = skin.read_skin(body, 2)
        self.assertEqual(sk.bone_ids, [(2, 0, 0, 0), (0, 2, 0, 0)])
        self.assertEqual(sk.weights, [(0x7F, 0x80, 0, 0), (255, 0, 0, 0)])
        self.assertEqual(sorted(sk.inv_bind), [0, 1, 2, 3])
        self.assertEqual(sk.inv_bind[2][0], (1, 0, 0, -5))
        self.assertEqual(sk.inv_bind[2][2], (0, 0, 1, -7))

    def test_skin_wrong_size_raises(self):
        body = skin_body([0], [((255,), (0,))], {}, 1, 1)
        with self.assertRaisesRegex(ValueError, "skin"):
            skin.read_skin(body + b"\0", 1)
        with self.assertRaisesRegex(ValueError, "skin"):
            skin.read_skin(body[:100], 1)

    def test_hanim_synthetic(self):
        body = struct.pack("<5I", 0x100, 0, 3, 0, 36) + struct.pack("<9I", 0, 0, 0, 1, 1, 2, 2, 2, 1)
        self.assertEqual(skin.read_hanim(body), [(0, 0, 0), (1, 1, 2), (2, 2, 1)])
        self.assertEqual(skin.hanim_node_id(body), 0)
        self.assertEqual(skin.read_hanim(struct.pack("<3I", 0x100, 5, 0)), [])


class Anpk(unittest.TestCase):
    def test_anpk_synthetic(self):
        key0 = (0.0, 0.0, 0.0, 1.0, 1.0, 2.0, 3.0, 0.0)
        key1 = (0.0, 0.0, 1.0, 0.0, 4.0, 5.0, 6.0, 0.5)
        data = anpk([("walk", [("Swaist", "KRT0", [key0, key1]), ("Smid", "KR00", [(0, 0, 0, 1, 0.25)]),
                               ("Shead", "KR00", [])])])
        anims = ifp.read_anpk(data)
        self.assertEqual(len(anims), 1)
        a = anims[0]
        self.assertEqual(a.name, "walk")
        self.assertAlmostEqual(a.duration, 0.5)
        self.assertEqual([t.bone for t in a.tracks], ["Swaist", "Smid", "Shead"])
        self.assertEqual(a.tracks[0].keys, [(0.0, (0.0, 0.0, 0.0, 1.0), (1.0, 2.0, 3.0)),
                                            (0.5, (0.0, 0.0, 1.0, 0.0), (4.0, 5.0, 6.0))])
        self.assertEqual(a.tracks[1].keys, [(0.25, (0.0, 0.0, 0.0, 1.0), None)])
        self.assertEqual(a.tracks[2].keys, [])

    def test_anpk_overrun_raises(self):
        data = anpk([("walk", [("Swaist", "KR00", [(0, 0, 0, 1, 0.0), (0, 0, 0, 1, 1.0)])])])
        with self.assertRaisesRegex(ValueError, r"at \d+"):
            ifp.read_anpk(data[:-7])
        with self.assertRaisesRegex(ValueError, "ANPK"):
            ifp.read_anpk(b"XXXX" + data[4:])

    def test_conjugation(self):
        self.assertEqual(ifp.to_view_convention((0.1, -0.2, 0.3, 0.9)), (-0.1, 0.2, -0.3, 0.9))


GATE = unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"),
                           "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")


@GATE
class RealPeds(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with xdvdfs.Disc(os.environ["GTA3_XBOX_ISO"]) as disc:
            arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
            cls.cop = rw.read_clump(img.unpack_xbox(arc.read("cop.dff"), "cop.dff"), "cop.dff")
            cls.ifp = ifp.read_anpk(disc.read("anim/ped.ifp"))

    def test_real_cop(self):
        c = self.cop
        hier = [f for f in c.frames if f.hanim and skin.read_hanim(f.hanim)]
        self.assertEqual(len(hier), 1)
        self.assertEqual(len(skin.read_hanim(hier[0].hanim)), 16)
        skinned = [a.geometry for a in c.atomics if a.geometry.skin]
        self.assertEqual(len(skinned), 1)
        g = skinned[0]
        self.assertEqual(len(g.positions), 626)
        sk = skin.read_skin(g.skin, 626)
        self.assertEqual(len(sk.bone_ids), 626)
        self.assertTrue(all(sum(w) <= 255 for w in sk.weights))
        self.assertTrue(all(b < 16 for ids in sk.bone_ids for b in ids))
        # bone world (the frame chain below the clump root) times its inverse bind is the identity
        world = {}
        for i, f in enumerate(c.frames):
            local = [list(r) for r in f.matrix]
            world[i] = local if f.parent <= 0 else mul34(world[f.parent], local)
        ids = {skin.hanim_node_id(f.hanim): i for i, f in enumerate(c.frames) if f.hanim}
        self.assertEqual(sorted(ids), list(range(16)))
        for bone, i in ids.items():
            p = mul34(world[i], sk.inv_bind[bone])
            for r in range(3):
                for k in range(4):
                    self.assertAlmostEqual(p[r][k], 1.0 if r == k else 0.0, delta=1e-3, msg="bone %d" % bone)

    def test_real_ped_ifp(self):
        anims = {a.name.lower(): a for a in self.ifp}
        self.assertEqual(len(self.ifp), 236)
        walk = anims["walk_civi"]
        self.assertEqual(len(walk.tracks), 16)
        self.assertAlmostEqual(walk.duration, 1.2, delta=0.05)
        self.assertTrue(any(k[2] is not None for k in walk.tracks[0].keys))
        # frame 0 of idle_stance against cop's bind pose: the conjugation fits clearly better
        bind = {f.name.lower(): quat_from_matrix(f.matrix) for f in self.cop.frames if f.hanim}
        tracks = [t for t in anims["idle_stance"].tracks if t.bone.lower() in bind and t.keys]
        self.assertGreaterEqual(len(tracks), 15)

        def mean_diff(conv):
            d = [quat_diff(conv(t.keys[0][1]), bind[t.bone.lower()]) for t in tracks]
            return sum(d) / len(d)

        plain, conj = mean_diff(lambda q: q), mean_diff(ifp.to_view_convention)
        self.assertLessEqual(conj, 0.7 * plain)
        self.assertLess(conj, 1.2)


if __name__ == "__main__":
    unittest.main()
