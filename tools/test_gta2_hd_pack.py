"""tools/gta2_hd_pack.py on a synthetic manifest: a valid pack compiles; each
broken one is rejected whole. No game data is used."""
import hashlib
import json
import sys
import tempfile
import unittest
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import gta2_hd_pack as hp  # noqa: E402
from gta2_assets import png_bytes  # noqa: E402


def sha(b):
    return hashlib.sha256(b).hexdigest()


def tile_rgba(w=4, h=4):
    """Index 0 (transparent) on the diagonal, colours elsewhere."""
    px = bytearray()
    for y in range(h):
        for x in range(w):
            px += bytes((0, 0, 0, 0)) if x == y else bytes((10 * x, 20 * y, 99, 255))
    return bytes(px)


class HdPack(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        root = Path(self.tmp.name)
        self.assets, self.pack = root / "assets", root / "pack"
        (self.assets / "zz/tile/0001").mkdir(parents=True)
        self.rgba = tile_rgba()
        (self.assets / "zz/tile/0001/default.png").write_bytes(png_bytes(4, 4, self.rgba))
        self.sprite_rgba = tile_rgba()
        (self.assets / "zz/sprite/car/0000").mkdir(parents=True)
        (self.assets / "zz/sprite/car/0000/default.png").write_bytes(png_bytes(4, 4, self.sprite_rgba))
        (self.assets / "zz/font/00/0000").mkdir(parents=True)
        (self.assets / "zz/font/00/0000/default.png").write_bytes(png_bytes(4, 4, self.rgba))
        style = {"name": "zz", "source_sha256": "a" * 64,
                 "chunks": [{"type": "TILE", "size": 65536, "sha256": "b" * 64, "offset": 6},
                            {"type": "PALX", "size": 32768, "sha256": "3" * 64, "offset": 65550}],
                 "assets": [
                     {"id": "gta2/sty/zz/tile/0001/default", "type": "tile", "variant": "default", "index": 1,
                      "width": 4, "height": 4, "png": "zz/tile/0001/default.png",
                      "original_sha256": "c" * 64, "indexed_sha256": "d" * 64},
                     {"id": "gta2/sty/zz/sprite/car/0000/default", "type": "sprite", "variant": "default",
                      "index": 0, "sprite_index": 7, "width": 4, "height": 4, "png": "zz/sprite/car/0000/default.png",
                      "original_sha256": "e" * 64, "indexed_sha256": "f" * 64},
                     {"id": "gta2/sty/zz/font/00/0000/default", "type": "font", "variant": "default",
                      "index": 0, "font_index": 0, "glyph_index": 0, "sprite_index": 8,
                      "width": 4, "height": 4, "png": "zz/font/00/0000/default.png",
                      "original_sha256": "6" * 64, "indexed_sha256": "7" * 64},
                     {"id": "gta2/sty/zz/delta/0000/00", "type": "delta", "variant": "delta:0", "index": 0, "sprite_index": 0,
                      "width": 4, "height": 4, "png": "zz/tile/0001/default.png",
                      "original_sha256": "1" * 64, "indexed_sha256": "2" * 64},
                     {"id": "gta2/sty/zz/delta/0000/00/remap-003", "type": "delta", "variant": "delta:0:remap:3",
                      "index": 0, "sprite_index": 0, "remap": 3, "palette": {"virtual": 3084},
                      "width": 4, "height": 4, "png": "zz/tile/0001/default.png",
                      "original_sha256": "4" * 64, "indexed_sha256": "2" * 64},
                     {"id": "gta2/sty/zz/delta/0000/01/remap-003", "type": "delta", "variant": "delta:1:remap:3",
                      "index": 1, "sprite_index": 0, "palette": {"virtual": 3084},
                      "width": 4, "height": 4, "png": "zz/tile/0001/default.png",
                      "original_sha256": "5" * 64, "indexed_sha256": "2" * 64}]}
        (self.assets / "manifest.json").write_text(json.dumps(
            {"schema": "gta2-assets", "schema_version": 1, "styles": [style], "coverage": {}}))

    def tearDown(self):
        self.tmp.cleanup()

    def entry(self, aid="gta2/sty/zz/tile/0001/default", original="c" * 64, rgba=None, scale=2, path=None, w=4):
        big = hp.upscale(w, 4, rgba or self.rgba, scale)
        blob = png_bytes(w * scale, 4 * scale, big)
        rel = path or f"textures/{sha(aid.encode())[:8]}.png"
        dest = self.pack / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(blob)
        return {"asset_id": aid, "original_sha256": original, "image": {"path": rel, "sha256": sha(blob), "scale": scale}}

    def write(self, entries, style_sha="a" * 64, extra=None):
        doc = {"format": "gta2-hd-pack", "format_version": 1, "profile": "exact-appearance-v1",
               "pack": {"id": "test.pack", "revision": 1, "title": "t", "author": "a", "license": "l"},
               "source_manifest": {"schema": "gta2-assets", "schema_version": 1,
                                   "styles": [{"name": "zz", "source_sha256": style_sha}]},
               "entries": entries}
        doc.update(extra or {})
        self.pack.mkdir(exist_ok=True)
        (self.pack / "pack.json").write_text(json.dumps(doc))

    def rejects(self, msg):
        with self.assertRaises(hp.PackError, msg=msg):
            hp.validate(self.pack, self.assets)

    def test_valid_pack_compiles_tiles_and_sprites(self):
        self.write([self.entry(), self.entry("gta2/sty/zz/sprite/car/0000/default", "e" * 64, self.sprite_rgba)])
        out = Path(self.tmp.name) / "out"
        n, skipped = hp.compile_pack(self.pack, self.assets, out)
        self.assertEqual((n, skipped), (2, []))
        index = (out / "index.txt").read_text().split("\n")
        self.assertEqual(index[0], "gta2-hd-compiled 3")
        self.assertIn("style zz 32768 " + "3" * 64, index)
        tile = [l for l in index if l.startswith("tile ")][0].split()
        self.assertEqual(tile[1:7], ["zz", "1", "4", "4", "2", "d" * 64])
        self.assertEqual((out / tile[7]).read_bytes(), hp.upscale(4, 4, self.rgba, 2))
        sprite = [l for l in index if l.startswith("sprite ")][0].split()
        self.assertEqual(sprite[1:8], ["zz", "7", "-1", "4", "4", "2", "f" * 64])
        self.assertEqual((out / sprite[9]).read_bytes(), self.sprite_rgba)      # the x1 original

    def test_delta_compiles_with_its_original(self):
        self.write([self.entry("gta2/sty/zz/delta/0000/00", "1" * 64)])
        out = Path(self.tmp.name) / "out"
        self.assertEqual(hp.compile_pack(self.pack, self.assets, out), (1, []))
        delta = [l for l in (out / "index.txt").read_text().split("\n") if l.startswith("delta ")][0].split()
        self.assertEqual(delta[1:8], ["zz", "0", "0", "4", "4", "2", "2" * 64])
        self.assertEqual((out / delta[8]).read_bytes(), hp.upscale(4, 4, self.rgba, 2))
        self.assertEqual((out / delta[9]).read_bytes(), self.rgba)

    def test_wrong_style_hash(self):
        self.write([self.entry()], style_sha="0" * 64)
        self.rejects("style hash")

    def test_unknown_and_duplicate_ids(self):
        self.write([self.entry("gta2/sty/zz/tile/0002/default")])
        self.rejects("unknown id")
        self.write([self.entry(), self.entry()])
        self.rejects("duplicate id")

    def test_original_and_image_hashes(self):
        self.write([self.entry(original="9" * 64)])
        self.rejects("original hash")
        e = self.entry()
        e["image"]["sha256"] = "0" * 64
        self.write([e])
        self.rejects("png hash")

    def test_size_scale_and_alpha(self):
        self.write([self.entry(scale=3)])
        self.rejects("scale")
        e = self.entry()
        big = bytearray(hp.upscale(4, 4, self.rgba, 2))
        big[3] = 255                                      # a transparent texel made opaque
        blob = png_bytes(8, 8, bytes(big))
        (self.pack / e["image"]["path"]).write_bytes(blob)
        e["image"]["sha256"] = sha(blob)
        self.write([e])
        self.rejects("alpha coverage, hash updated")
        e = self.entry()
        blob = png_bytes(6, 8, bytes(6 * 8 * 4))
        (self.pack / e["image"]["path"]).write_bytes(blob)
        e["image"]["sha256"] = sha(blob)
        self.write([e])
        self.rejects("dimensions")

    def test_font_restyle_profile_allows_new_coverage_and_marks_the_index(self):
        """Only a font can redraw its coverage; the compiled host marks it explicitly."""
        aid = "gta2/sty/zz/font/00/0000/default"
        e = self.entry(aid, "6" * 64)
        changed = bytearray(hp.upscale(4, 4, self.rgba, 2))
        changed[3] = 255                              # a new pixel of the letter
        blob = png_bytes(8, 8, bytes(changed))
        (self.pack / e["image"]["path"]).write_bytes(blob)
        e["image"]["sha256"] = sha(blob)
        self.write([e])
        self.rejects("exact-appearance must preserve a glyph's coverage")
        self.write([e])
        doc = json.loads((self.pack / "pack.json").read_text())
        doc["profile"] = "font-restyle-v1"
        (self.pack / "pack.json").write_text(json.dumps(doc))
        out = Path(self.tmp.name) / "out"
        self.assertEqual(hp.compile_pack(self.pack, self.assets, out), (1, []))
        line = next(l for l in (out / "index.txt").read_text().splitlines() if l.startswith("sprite "))
        self.assertTrue(line.endswith(" restyle"))

    def test_remap_delta_compiles_with_remap_and_key(self):
        self.write([self.entry("gta2/sty/zz/delta/0000/00/remap-003", "4" * 64)])
        out = Path(self.tmp.name) / "out"
        self.assertEqual(hp.compile_pack(self.pack, self.assets, out), (1, []))
        index = (out / "index.txt").read_text().split("\n")
        self.assertFalse([l for l in index if l.startswith("delta ")])
        line = [l for l in index if l.startswith("deltar ")][0].split()
        self.assertEqual(line[1:10], ["zz", "0", "0", "3", "3084", "4", "4", "2", "2" * 64])
        self.assertEqual((out / line[10]).read_bytes(), hp.upscale(4, 4, self.rgba, 2))
        self.assertEqual((out / line[11]).read_bytes(), self.rgba)

    def test_remap_delta_needs_its_remap(self):
        self.write([self.entry("gta2/sty/zz/delta/0000/01/remap-003", "5" * 64)])
        self.rejects("a remap delta without its remap number")

    def test_paths_fields_and_deltas(self):
        e = self.entry()
        e["image"]["path"] = "../outside.png"
        self.write([e])
        self.rejects("path traversal")
        self.write([self.entry()], extra={"extra": 1})
        self.rejects("unknown field")
        self.write([self.entry("gta2/sty/zz/delta/0000/00", "9" * 64)])
        self.rejects("delta with another original")


if __name__ == "__main__":
    unittest.main()
