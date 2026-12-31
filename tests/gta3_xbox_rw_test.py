"""tools/gta3_xbox's RenderWare readers: the clump (frames, geometry,
materials) and the Xbox texture dictionary, on hand-built chunks, and (only
when GTA3_XBOX_ISO names the user's own GTA III Xbox disc image) banshee.dff
and banshee.txd from the disc. No game data is held here or written
anywhere."""
import os
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from gta3_xbox import img, rw, txd, xdvdfs  # noqa: E402

VER = 0x1400FFFF  # RenderWare 3.5.0.0, as on the disc


def chunk(kind, body, ver=VER):
    return struct.pack("<III", kind, len(body), ver) + body


def struct_chunk(body):
    return chunk(rw.STRUCT, body)


def ext(*children):
    return chunk(rw.EXTENSION, b"".join(children))


def string(s):
    b = s.encode() + b"\0"
    return chunk(rw.STRING, b + b"\0" * (-len(b) % 4))


def frame_list(frames):
    """frames: (name, parent, (right, up, at, pos)[, extra chunks before the name])."""
    body = struct.pack("<I", len(frames))
    for f in frames:
        body += struct.pack("<12f", *(c for row in f[2] for c in row)) + struct.pack("<iI", f[1], 0)
    out = struct_chunk(body)
    for f in frames:
        out += ext(*f[3:], chunk(rw.FRAME_NAME, f[0].encode()))
    return chunk(rw.FRAME_LIST, out)


def material(rgba, tex=None, specular=0.0, matfx=None):
    body = struct.pack("<I4BIIfff", 0, *rgba, 0, 1 if tex else 0, 1.0, specular, 1.0)
    out = struct_chunk(body)
    if tex:
        out += chunk(rw.TEXTURE, struct_chunk(struct.pack("<I", 0x1106)) + string(tex) + string("") + ext())
    out += ext(*([chunk(rw.MATFX, matfx)] if matfx else []))
    return chunk(rw.MATERIAL, out)


def mat_list(mats):
    body = struct.pack("<I", len(mats)) + struct.pack("<%di" % len(mats), *([-1] * len(mats)))
    return chunk(rw.MATERIAL_LIST, struct_chunk(body) + b"".join(mats))


def clump(frames, geometries, atomics):
    out = struct_chunk(struct.pack("<III", len(atomics), 0, 0))
    out += frame_list(frames)
    out += chunk(rw.GEOMETRY_LIST, struct_chunk(struct.pack("<I", len(geometries))) + b"".join(geometries))
    for frame, geo in atomics:
        out += chunk(rw.ATOMIC, struct_chunk(struct.pack("<IIII", frame, geo, 5, 0)) + ext())
    return chunk(rw.CLUMP, out + ext())


IDENTITY = ((1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 0, 0))


def pack_normal(x, y, z):
    """Xbox NORMPACKED3: signed 11:11:10 bits."""
    return (round(x * 1023) & 0x7FF) | (round(y * 1023) & 0x7FF) << 11 | (round(z * 511) & 0x3FF) << 22


class Chunks(unittest.TestCase):
    def test_chunk_overrun_raises(self):
        # The clump's Struct says 500 bytes; the clump holds 12.
        bad = chunk(rw.CLUMP, struct.pack("<III", rw.STRUCT, 500, VER))
        with self.assertRaisesRegex(ValueError, r"^x\.dff: chunk 0x1 at 12 overruns$"):
            rw.read_clump(bad, "x.dff")
        # The top chunk longer than the data.
        with self.assertRaisesRegex(ValueError, r"^x\.dff: chunk 0x10 at 0 overruns$"):
            rw.read_clump(chunk(rw.CLUMP, b"\0" * 40)[:30], "x.dff")
        with self.assertRaisesRegex(ValueError, r"^y\.txd: chunk 0x16 at 0 overruns$"):
            txd.read_txd(struct.pack("<III", rw.TEX_DICTIONARY, 99, VER), "y.txd")
        with self.assertRaisesRegex(ValueError, "not a clump"):
            rw.read_clump(chunk(rw.TEX_DICTIONARY, b""), "x.dff")

    def test_frame_hierarchy_synthetic(self):
        # Turned 90 degrees about z: right is +y, up is -x.
        rows = ((0, 1, 0), (-1, 0, 0), (0, 0, 1), (1, 2, 3))
        # An unknown chunk (0x11E, HAnim) among the extensions is skipped.
        c = rw.read_clump(clump([("root", -1, IDENTITY), ("child", 0, rows, chunk(0x11E, b"\1\2\3\4"))], [], []))
        self.assertEqual([f.name for f in c.frames], ["root", "child"])
        self.assertEqual([f.parent for f in c.frames], [-1, 0])
        # Columns right, up, at, pos: the matrix maps the child's points into the parent.
        self.assertEqual(c.frames[1].matrix, ((0, -1, 0, 1), (1, 0, 0, 2), (0, 0, 1, 3)))
        self.assertEqual(c.frames[1].position, (1, 2, 3))
        self.assertEqual(c.atomics, [])

    def test_plain_geometry_and_matfx(self):
        def plain(tri_mats):
            flags = rw.GEO_TRISTRIP | rw.GEO_POSITIONS | rw.GEO_TEXTURED | rw.GEO_PRELIT | rw.GEO_NORMALS
            body = struct.pack("<IIII", flags | 1 << 16, 2, 4, 1)
            body += bytes([10, 20, 30, 255] * 4)                      # prelight, RGBA
            body += struct.pack("<8f", 0, 0, 1, 0, 0, 1, 1, 1)        # uv
            # A triangle is stored v1, v0, material, v2.
            body += struct.pack("<8H", 1, 0, tri_mats[0], 2, 2, 1, tri_mats[1], 3)
            body += struct.pack("<4fII", 0, 0, 0, 2, 1, 1)            # morph target
            body += struct.pack("<12f", 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0)
            return body + struct.pack("<12f", *([0, 0, 1] * 4))
        # MatFX on a material: env map, coefficient 0.5, then no 2nd effect.
        fx = struct.pack("<IIfII", 2, 2, 0.5, 0, 0) + struct.pack("<I", 0)
        mats = mat_list([material((60, 255, 0, 255), "body"),
                         material((255, 255, 255, 255), None, matfx=fx)])
        geo = chunk(rw.GEOMETRY, struct_chunk(plain((1, 0))) + mats + ext())
        c = rw.read_clump(clump([("car", -1, IDENTITY)], [geo], [(0, 0)]))
        g = c.atomics[0].geometry
        self.assertEqual(c.atomics[0].frame, 0)
        self.assertFalse(g.native)
        self.assertEqual(g.positions, [(0, 0, 0), (1, 0, 0), (0, 1, 0), (1, 1, 0)])
        self.assertEqual(g.normals, [(0, 0, 1)] * 4)
        self.assertEqual(g.uvs, [(0, 0), (1, 0), (0, 1), (1, 1)])
        self.assertEqual(g.prelight, [(10, 20, 30, 255)] * 4)
        self.assertEqual(g.triangles, [(0, 1, 2), (1, 2, 3)])
        self.assertEqual(g.tri_materials, [1, 0])
        m0, m1 = g.materials
        self.assertEqual((m0.rgba, m0.texture, m0.envmap), ((60, 255, 0, 255), "body", False))
        self.assertEqual((m1.texture, m1.envmap, m1.envmap_coeff), (None, True, 0.5))
        # GTA III's own rule: a vehicle material with specular > 0 is env mapped.
        mats = mat_list([material((0, 0, 0, 255), "body", specular=0.8)])
        geo = chunk(rw.GEOMETRY, struct_chunk(plain((0, 0))) + mats + ext())
        m = rw.read_clump(clump([("car", -1, IDENTITY)], [geo], [(0, 0)])).atomics[0].geometry.materials[0]
        self.assertTrue(m.envmap)
        self.assertAlmostEqual(m.envmap_coeff, 0.8, places=6)

    def test_native_geometry_synthetic(self):
        # 5 vertices; mesh 0 is a strip over 0..3 (with a degenerate
        # repeat), mesh 1 a strip over vertex 4 and two of mesh 0's.
        fmt = rw.XBOX_FMT_POS_FLOAT3 | rw.XBOX_FMT_NORMPACKED3 | rw.XBOX_FMT_COLOR | rw.XBOX_FMT_UV_FLOAT2
        stride = 12 + 4 + 4 + 8
        verts = b""
        for i in range(5):
            verts += struct.pack("<3f", i, 2 * i, 3 * i)
            verts += struct.pack("<I", pack_normal(0, 0, 1) if i != 2 else pack_normal(-1, 0, 0))
            verts += bytes([30, 20, 10, 255])                    # D3DCOLOR: B, G, R, A
            verts += struct.pack("<2f", i / 4, 1 - i / 4)
        strips = [[0, 1, 2, 2, 2, 3], [2, 3, 4]]
        nm = len(strips)
        head_len = 32 + 24 * nm
        at = (28 + head_len + 15) // 16 * 16                      # offsets count from 28 bytes before
        offsets, ibuf = [], b""
        for s in strips:
            offsets.append(at)
            ibuf += b"\xcd" * (at - 28 - head_len - len(ibuf))
            ibuf += struct.pack("<%dH" % len(s), *s)
            at = (at + 2 * len(s) + 15) // 16 * 16
        head = struct.pack("<HHIIIIIII", 0x8B, nm, 6, 5, stride, 0, 0, 0, 0)
        ranges = [(0, 4), (2, 3)]
        for (mv, mn), s, o in zip(ranges, strips, offsets):
            head += struct.pack("<6I", mv, mn, len(s), o, 0, 0)
        block = head + ibuf
        native = struct_chunk(struct.pack("<II", 5, 4 + len(block)) + block + verts)
        binmesh = struct.pack("<III", 1, nm, sum(map(len, strips)))
        binmesh += struct.pack("<II", len(strips[0]), 1) + struct.pack("<II", len(strips[1]), 0)
        flags = rw.GEO_TRISTRIP | rw.GEO_POSITIONS | rw.GEO_TEXTURED | rw.GEO_PRELIT | rw.GEO_NORMALS
        body = struct.pack("<IIII", flags | 1 << 16 | rw.GEO_NATIVE, 3, 5, 1)
        body += struct.pack("<4fII", 0, 0, 0, 9, 0, 0)
        geo = chunk(rw.GEOMETRY, struct_chunk(body)
                    + mat_list([material((60, 255, 0, 255), "a"), material((255, 0, 175, 255), "b")])
                    + ext(chunk(rw.BIN_MESH, binmesh), chunk(rw.NATIVE_DATA, native),
                          chunk(rw.XBOX_VERTEX_FORMAT, struct.pack("<I", fmt))))
        g = rw.read_clump(clump([("car", -1, IDENTITY)], [geo], [(0, 0)])).atomics[0].geometry
        self.assertTrue(g.native)
        self.assertEqual(g.positions, [(i, 2 * i, 3 * i) for i in range(5)])
        self.assertEqual(g.normals[0], (0, 0, 1))
        self.assertEqual(g.normals[2], (-1, 0, 0))
        self.assertEqual(g.prelight, [(10, 20, 30, 255)] * 5)
        self.assertEqual(g.uvs[4], (1, 0))
        # Strip 0: (0,1,2), (2,1,2)x, (2,2,2)x, (2,2,3)x -> one triangle;
        # strip 1: (2,3,4). Odd triangles swap their first two.
        self.assertEqual(g.triangles, [(0, 1, 2), (2, 3, 4)])
        self.assertEqual(g.tri_materials, [1, 0])
        self.assertEqual(rw.strip_to_triangles([0, 1, 2, 3, 3, 4, 4, 5, 6]),
                         [(0, 1, 2), (2, 1, 3), (4, 5, 6)])
        # A mesh index outside the mesh's vertex range is refused.
        bad = geo.replace(struct.pack("<3H", 2, 3, 4), struct.pack("<3H", 2, 3, 9))
        with self.assertRaisesRegex(ValueError, "index 9 outside"):
            rw.read_clump(clump([("car", -1, IDENTITY)], [bad], [(0, 0)]))
        # A vertex format whose stride differs from the header's is refused.
        bad = geo.replace(struct.pack("<I", fmt), struct.pack("<I", fmt & ~rw.XBOX_FMT_COLOR))
        with self.assertRaisesRegex(ValueError, "stride"):
            rw.read_clump(clump([("car", -1, IDENTITY)], [bad], [(0, 0)]))


class Textures(unittest.TestCase):
    def test_unswizzle_4x4(self):
        # Xbox swizzle: x takes bit 0, y bit 1, x bit 2, y bit 3 (Morton).
        swz = bytes(range(16))
        self.assertEqual(list(txd.unswizzle(swz, 4, 4, 1)),
                         [0, 1, 4, 5, 2, 3, 6, 7, 8, 9, 12, 13, 10, 11, 14, 15])
        # Non-square: the larger side's extra bits go on top.
        self.assertEqual(list(txd.unswizzle(bytes(range(8)), 4, 2, 1)), [0, 1, 4, 5, 2, 3, 6, 7])
        self.assertEqual(list(txd.unswizzle(bytes(range(8)), 2, 4, 1)), [0, 1, 2, 3, 4, 5, 6, 7])
        # 4 bytes a pixel move together.
        px = b"".join(bytes([i, i, i, 255]) for i in range(4))
        self.assertEqual(txd.unswizzle(px, 2, 2, 4), px)

    def test_txd_synthetic(self):
        def native(name, raster, has_alpha, w, h, depth, levels, compression, payload, palette=b""):
            body = struct.pack("<II", 5, 0x1106) + name.encode().ljust(32, b"\0") + bytes(32)
            body += struct.pack("<IHHHHBBBBI", raster, has_alpha, 0, w, h, depth, levels, 4, compression,
                                len(payload))
            return chunk(rw.TEXTURE_NATIVE, struct_chunk(body + palette + payload) + ext())
        dxt1 = bytes(range(8)) * 4 + bytes(8)                   # 8x8: 4 blocks, then 4x4: 1
        pal = b"".join(bytes([i, 0, 0, 255]) for i in range(256))
        idx = bytes([0, 1, 2, 3])                                # 2x2: swizzled == linear
        argb = bytes([1, 2, 3, 4])
        tex = [native("body", 0x8600, 0, 8, 8, 32, 2, 0x0C, dxt1),
               native("pal", 0x2500, 1, 2, 2, 8, 1, 0, idx, pal),
               native("glass", 0x500, 1, 1, 1, 32, 1, 0, argb)]
        data = chunk(rw.TEX_DICTIONARY, struct_chunk(struct.pack("<HH", 3, 0)) + b"".join(tex) + ext())
        t = txd.read_txd(data, "s.txd")
        self.assertEqual([(x.name, x.format, x.w, x.h, x.has_alpha) for x in t],
                         [("body", "BC1", 8, 8, False), ("pal", "BGRA8", 2, 2, True),
                          ("glass", "BGRA8", 1, 1, True)])
        self.assertEqual(t[0].mips, [bytes(range(8)) * 4, bytes(8)])
        self.assertEqual(t[1].mips, [pal[:16]])
        self.assertEqual(t[2].mips, [argb])
        # Levels that do not add up to the stored total are refused.
        with self.assertRaisesRegex(ValueError, "s.txd: texture 'body'.*levels"):
            txd.read_txd(chunk(rw.TEX_DICTIONARY, struct_chunk(struct.pack("<HH", 1, 0))
                               + native("body", 0x8600, 0, 8, 8, 32, 3, 0x0C, dxt1)), "s.txd")
        # Not an Xbox texture.
        pc = tex[0].replace(struct.pack("<II", 5, 0x1106), struct.pack("<II", 8, 0x1106))
        with self.assertRaisesRegex(ValueError, "platform 8"):
            txd.read_txd(chunk(rw.TEX_DICTIONARY, struct_chunk(struct.pack("<HH", 1, 0)) + pc), "s.txd")


@unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"), "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")
class RealBanshee(unittest.TestCase):
    def test_real_banshee(self):
        with xdvdfs.Disc(os.environ["GTA3_XBOX_ISO"]) as disc:
            arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
            dff = img.unpack_xbox(arc.read("banshee.dff"), "banshee.dff")
            tex = img.unpack_xbox(arc.read("banshee.txd"), "banshee.txd")
        c = rw.read_clump(dff, "banshee.dff")
        names = [f.name for f in c.frames]
        self.assertIn("wheel_lf_dummy", names)
        self.assertTrue(any(n.endswith("_ok") for n in names))
        self.assertTrue(c.atomics)
        mats = []
        for a in c.atomics:
            g = a.geometry
            self.assertLess(a.frame, len(c.frames))
            n = len(g.positions)
            self.assertTrue(g.triangles)
            for t in g.triangles:
                for i in t:
                    self.assertLess(i, n)
            self.assertEqual(len(g.tri_materials), len(g.triangles))
            self.assertTrue(all(0 <= m < len(g.materials) for m in g.tri_materials))
            self.assertIn(len(g.normals), (0, n))
            self.assertIn(len(g.uvs), (0, n))
            self.assertIn(len(g.prelight), (0, n))
            mats += g.materials
        self.assertTrue(any(m.rgba[:3] == (60, 255, 0) for m in mats))
        self.assertTrue(any(m.envmap for m in mats))
        textures = txd.read_txd(tex, "banshee.txd")
        self.assertGreaterEqual(len(textures), 1)
        for t in textures:
            self.assertEqual(t.w & (t.w - 1), 0)
            self.assertEqual(t.h & (t.h - 1), 0)
            self.assertGreaterEqual(len(t.mips), 1)
            self.assertIn(t.format, ("BGRA8", "BC1", "BC2", "BC3"))
        self.assertIn("bansheebody64", [t.name for t in textures])


if __name__ == "__main__":
    unittest.main()
