"""tools/gta3_xbox/derive.py on synthetic models: planes cutting polygons,
a box erased, a slice closed, periods found, the list parsed. No game data."""
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from gta3_xbox import cache, derive  # noqa: E402

IDENT = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)


def V(x, y, z, u=0.0, v=0.0, n=(0.0, 0.0, 1.0), c=(100, 100, 100, 255)):
    return (x, y, z) + tuple(n) + (u, v) + tuple(c)


def model(parts, **kw):
    lo, hi = derive._bounds(parts, "test")
    return cache.Model(lo, hi, [], "wheel", 1.0, kw.get("wheel_points", []), parts,
                       kw.get("fx_points", []), kw.get("people_points", []))


def part(name, verts, tris, matrix=IDENT):
    idx = [i for t in tris for i in t]
    return cache.Part(name, matrix, verts, idx, [cache.SubMesh(0, len(idx), 0, 0, 0, (255, 255, 255, 255))])


def tube(ys, uv=None, name="body_ok"):
    """A square tube (half-width 1) of rings at the given y; v alternates 0/1 by ring."""
    corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    verts, tris = [], []
    for r, y in enumerate(ys):
        v = (r % 2) if uv is None else uv[r]
        for i, (x, z) in enumerate(corners):
            verts.append(V(x, y, z, i / 4.0, float(v), n=(x * 0.7071, 0.0, z * 0.7071)))
    for r in range(len(ys) - 1):
        for i in range(4):
            a, b = r * 4 + i, r * 4 + (i + 1) % 4
            c, d = a + 4, b + 4
            tris += [(a, b, d), (a, d, c)]
    return model([part(name, verts, tris)])


def cube():
    s = 1.0
    P = [(-s, -s, -s), (s, -s, -s), (s, s, -s), (-s, s, -s), (-s, -s, s), (s, -s, s), (s, s, s), (-s, s, s)]
    faces = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
    verts, tris = [], []
    for f in faces:
        b = len(verts)
        verts += [V(*P[i]) for i in f]
        tris += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    return model([part("body_ok", verts, tris)])


def zs(m):
    return [v[2] for p in m.parts for v in p.vertices]


class T(unittest.TestCase):
    def test_split_on_plane(self):
        tri = [V(0, 0, 0, 0, 0, n=(1, 0, 0), c=(0, 0, 0, 255)), V(2, 0, 0, 1, 0, n=(0, 1, 0), c=(255, 0, 0, 255)),
               V(1, 2, 0, 0, 1, n=(0, 0, 1), c=(0, 0, 0, 255))]
        below, above = derive.split(tri, 0, 1.0)       # vertex 2 is exactly on x = 1
        self.assertEqual(len(below), 3)
        self.assertEqual(len(above), 3)
        for piece in (below, above):
            self.assertTrue(derive._fan(piece))
        mid = [v for v in below if v is not tri[2] and abs(v[0] - 1.0) < 1e-9 and v[1] == 0][0]
        self.assertAlmostEqual(mid[6], 0.5)
        self.assertEqual(mid[8], 128)                   # 127.5 rounded
        self.assertAlmostEqual(math.sqrt(sum(c * c for c in mid[3:6])), 1.0)
        # all on one side but one vertex on the plane: the other side is empty
        b2, a2 = derive.split([V(0, 0, 0), V(0, 1, 0), V(1, 0, 0)], 0, 1.0)
        self.assertEqual(a2, [])
        self.assertEqual(len(b2), 3)

    def test_erase_box(self):
        m = derive.erase_box(cube(), (-9, -9, 0.0), (9, 9, 9))
        self.assertTrue(m.parts)
        self.assertLessEqual(max(zs(m)), 1e-6)
        self.assertAlmostEqual(m.bbox_max[2], 0.0)
        self.assertAlmostEqual(m.bbox_min[2], -1.0)
        inf = math.inf
        m2 = derive.erase_box(cube(), (-inf, -inf, 0.0), (inf, inf, inf))
        self.assertLessEqual(max(zs(m2)), 1e-6)

    def test_close_seam(self):
        m = derive.close_slice(tube([-4, -3, -2, -1, 0, 1, 2, 3, 4]), -1, 1)
        self.assertAlmostEqual(m.bbox_max[1] - m.bbox_min[1], 6.0)
        verts = [v for p in m.parts for v in p.vertices]
        seam = [v for v in verts if abs(v[1] - 1.0) < 1e-9]
        self.assertEqual(len({(v[0], v[2], v[6], v[7]) for v in seam}), 4)     # both sides coincide
        self.assertEqual(len(seam), len(set(seam)))                            # and are one vertex each
        self.assertEqual(sorted({round(v[1], 6) for v in verts}), [-2.0, -1.0, 0.0, 1.0, 2.0, 3.0, 4.0])

    def test_points_follow(self):
        m = tube([-4, -3, -2, -1, 0, 1, 2, 3, 4])
        m.wheel_points = [("wheel_lf_dummy", (1.0, -3.0, 0.0)), ("headlights", (0.5, 0.0, 0.0)),
                          ("taillights", (0.5, 3.0, 0.0))]
        m.fx_points = [("exhaust", (0.0, -1.0, 0.0))]
        m.people_points = [("ped_frontseat", (0.0, 1.0, 0.0)), ("ped_backseat", (0.0, -2.0, 0.0))]
        r = derive.close_slice(m, -1, 1)
        self.assertEqual(r.wheel_points, [("wheel_lf_dummy", (1.0, -1.0, 0.0)), ("taillights", (0.5, 3.0, 0.0))])
        self.assertEqual(r.fx_points, [("exhaust", (0.0, 1.0, 0.0))])
        self.assertEqual(r.people_points, [("ped_frontseat", (0.0, 1.0, 0.0)), ("ped_backseat", (0.0, 0.0, 0.0))])
        e = derive.erase_box(m, (-9, -0.5, -9), (9, 0.5, 9))
        self.assertEqual([n for n, _ in e.wheel_points], ["wheel_lf_dummy", "taillights"])

    def _two(self):
        a = part("door_ok", [V(0, 0, 0), V(1, 0, 0), V(0, 1, 0)], [(0, 1, 2)])
        b = part("door_dam", [V(0, 0, 0), V(1, 0, 0), V(0, 1, 0)], [(0, 1, 2)])
        c = part("hood_ok", [V(5, 0, 0), V(6, 0, 0), V(5, 1, 0)], [(0, 1, 2)])
        d = part("hood_dam", [V(5, 0, 0), V(6, 0, 0), V(5, 1, 0)], [(0, 1, 2)])
        for q, (dam, pair) in zip([a, b, c, d], cache.pair_parts([x for x in ("door_ok", "door_dam", "hood_ok", "hood_dam")])):
            q.dam, q.pair = dam, pair
        return model([a, b, c, d])

    def test_part_erased_whole(self):
        m = derive.erase_box(self._two(), (-1, -1, -1), (2, 2, 1))     # the door's _ok and _dam both inside
        self.assertEqual([p.name for p in m.parts], ["hood_ok", "hood_dam"])
        self.assertEqual([p.pair for p in m.parts], [1, 0])

    def test_pairs_after_drop(self):
        base = self._two()
        # an _ok part erased whole (the _dam moved out of the box): its _dam is left unpaired
        base.parts[1].vertices = [V(0, 10, 0), V(1, 10, 0), V(0, 11, 0)]
        m = derive.erase_box(base, (-1, -1, -1), (2, 2, 1))
        self.assertEqual([p.name for p in m.parts], ["door_dam", "hood_ok", "hood_dam"])
        self.assertEqual([p.pair for p in m.parts], [-1, 2, 1])
        self.assertEqual([p.dam for p in m.parts], [1, 0, 1])

    def test_period_found(self):
        p = derive.find_period(tube([-4, -3, -2, -1, 0, 1, 2, 3, 4]), -3, 3)
        self.assertAlmostEqual(p, 2.0, delta=1e-6)

    def test_period_none(self):
        self.assertIsNone(derive.find_period(tube([-4, -3, -1.5, -0.5, 0.2, 1.4, 2.3, 3.1, 4]), -3, 3))

    def test_period_uv_breaks(self):
        uv = [0, 1, 0, 1, 0, 1, 0, 1, 0]
        uv[4] = 0.5
        self.assertIsNone(derive.find_period(tube([-4, -3, -2, -1, 0, 1, 2, 3, 4], uv), -3, 3))

    def test_periods_op(self):
        src = {"tube": tube([-4, -3, -2, -1, 0, 1, 2, 3, 4])}
        d = derive.parse_list("t2 tube periods:-3,3,4,3.5,5")[0]
        m, text = derive.derive(src, d)
        self.assertAlmostEqual(m.bbox_max[1] - m.bbox_min[1], 4.0)
        self.assertIn("t2 (tube,", text)
        self.assertIn("w/l", text)
        d = derive.parse_list("t3 tube periods:-3,3,8,7.5,9")[0]
        m, why = derive.derive(src, d)
        self.assertIsNone(m)
        self.assertIn("no whole number of periods gives a length in [7.5, 9]", why)
        d = derive.parse_list("t4 tube periods:-3.5,-2.5,4,1,9")[0]
        m, why = derive.derive(src, d)
        self.assertIsNone(m)
        self.assertIn("no period between -3.5 and -2.5", why)
        m, why = derive.derive({}, d)
        self.assertIsNone(m)

    def test_too_many_vertices(self):
        n = 22000
        verts, tris = [], []
        for i in range(n):
            b = len(verts)
            verts += [V(i, 0, 0), V(i, 1, 0), V(i, 0, 1)]
            tris.append((b, b + 1, b + 2))
        m = model([part("body_ok", verts, tris)])
        with self.assertRaises(ValueError):
            derive.erase_box(m, (-5, -5, 5), (-4, -4, 6), "big")

    def test_bad_matrix(self):
        m = tube([0, 1, 2])
        m.parts[0].matrix = (2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)
        with self.assertRaises(ValueError) as c:
            derive.close_slice(m, 0.2, 0.8, "boxcar")
        self.assertIn("boxcar", str(c.exception))
        self.assertIn("body_ok", str(c.exception))

    def test_matrix_applied(self):
        # a part translated and rotated: the cut happens in model space
        m = tube([-4, -3, -2, -1, 0, 1, 2, 3, 4])
        m.parts[0].matrix = (0, 1, 0, 5, -1, 0, 0, 0, 0, 0, 1, 0)      # rotated 90 degrees about z, moved in x
        r = derive.erase_box(m, (4.5, -9, -9), (9, 9, 9))
        self.assertLess(r.bbox_max[0], 4.5 + 1e-6)

    def test_parse_list(self):
        text = ("# trains\n"
                "short train erase:-1,1,-inf,inf,0,3 close:-2,2  # trailing\n"
                "shorter short periods:-3,3,4,3.5,5\n")
        a, b = derive.parse_list(text)
        self.assertEqual((a.name, a.source), ("short", "train"))
        self.assertEqual(a.ops[0], ("erase", (-1.0, 1.0, -math.inf, math.inf, 0.0, 3.0)))
        self.assertEqual(b.source, "short")
        with self.assertRaises(ValueError) as c:
            derive.parse_list("a train close:0,1\nb train frob:1\n")
        self.assertIn("derived.txt line 2", str(c.exception))
        with self.assertRaises(ValueError) as c:
            derive.parse_list("# c\nb a close:0,1\na train close:0,1\n")
        self.assertIn("derived.txt line 2", str(c.exception))
        with self.assertRaises(ValueError) as c:
            derive.parse_list("x train frob:1,2\n")
        self.assertIn("derived.txt line 1", str(c.exception))


if __name__ == "__main__":
    unittest.main()
