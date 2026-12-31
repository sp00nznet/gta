"""Synthetic format fixtures only; no copyrighted game bytes.

    python3 -m unittest tools/test_gta2_assets.py
"""
import binascii
import json
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gta2_assets import Style, StyleError, inventory, png_bytes, sha


def pack_words(values):
    return struct.pack("<" + "H" * len(values), *values)


def fixture():
    # Two physical palette pages exercise page/column addressing. Alpha bytes
    # are deliberately 0: the game ignores them except for transparent index 0.
    ppal = bytearray(2 * 65536)
    for palette in (0, 65):
        for colour in range(256):
            at = (palette // 64) * 65536 + colour * 256 + (palette % 64) * 4
            ppal[at:at + 4] = bytes((colour, 20 + palette, 30, 0))
    palx = [0] * 16384
    palx[16] = palx[18] = 65  # sprite 0 and car remap 0
    # Tile 5 is at page x=64 y=64, not at the flat offset 5*4096.
    tile = bytearray(65536)
    tile[64 * 256 + 64] = 7
    graphics = bytearray(65536)
    graphics[256 + 3:256 + 6] = bytes((0, 1, 2))
    graphics[512 + 3:512 + 6] = bytes((3, 4, 5))
    graphics[1000] = 8
    return {
        "TILE": bytes(tile), "PPAL": bytes(ppal), "PALX": pack_words(palx),
        "PALB": pack_words((16, 2, 1, 0, 0, 0, 0, 0)),
        "SPRB": pack_words((1, 0, 0, 0, 0, 1)), "FONB": pack_words((1, 1)),
        "SPRG": bytes(graphics), "SPRX": struct.pack("<IBBHIBBH", 259, 3, 2, 0, 1000, 1, 1, 0),
        "DELX": struct.pack("<HBBH", 0, 1, 0, 9),
        # cursor = 1 then two pixels; then cursor 3+254 = 257, one pixel.
        "DELS": struct.pack("<HB", 1, 2) + b"\x09\x0a" + struct.pack("<HB", 254, 1) + b"\x0b",
    }


def encoded(chunks, version=700):
    return b"GBST" + struct.pack("<H", version) + b"".join(
        tag.encode() + struct.pack("<I", len(data)) + data for tag, data in chunks.items())


def decode_png(data):
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos, compressed, dimensions = 8, b"", None
    while pos < len(data):
        size, = struct.unpack_from(">I", data, pos)
        tag, payload = data[pos + 4:pos + 8], data[pos + 8:pos + 8 + size]
        crc, = struct.unpack_from(">I", data, pos + 8 + size)
        assert crc == binascii.crc32(tag + payload) & 0xffffffff
        if tag == b"IHDR":
            dimensions = struct.unpack(">IIBBBBB", payload)
        if tag == b"IDAT":
            compressed += payload
        pos += size + 12
    scanlines = zlib.decompress(compressed)
    w, h = dimensions[:2]
    assert dimensions[2:] == (8, 6, 0, 0, 0)
    assert len(scanlines) == (w * 4 + 1) * h
    assert all(scanlines[y * (w * 4 + 1)] == 0 for y in range(h))
    return w, h, b"".join(scanlines[y * (w * 4 + 1) + 1:(y + 1) * (w * 4 + 1)] for y in range(h))


class Assets(unittest.TestCase):
    def style(self, chunks=None):
        return Style(encoded(chunks if chunks is not None else fixture()), "SAMPLE")

    def test_page_layout_palette_and_transparency(self):
        style = self.style()
        self.assertEqual(style.sprite(0), (3, 2, bytes((0, 1, 2, 3, 4, 5))))
        raw, colours, record = style.palette(16)
        self.assertEqual(record["physical"], 65)
        self.assertEqual(raw[4:8], bytes((1, 85, 30, 0)))
        self.assertEqual(colours[0], bytes((30, 85, 0, 0)))
        self.assertEqual(colours[1], bytes((30, 85, 1, 255)))
        assets = inventory(style)["assets"]
        self.assertEqual(assets[5]["indexed_sha256"], sha(bytes((7,)) + bytes(4095)))

    def test_font_ids_and_stored_delta(self):
        result = inventory(self.style())
        font = next(a for a in result["assets"] if a["type"] == "font")
        self.assertEqual(font["id"], "gta2/sty/sample/font/00/0000/default")
        self.assertEqual((font["font_index"], font["glyph_index"], font["sprite_index"]), (0, 0, 1))
        delta = next(self.style().deltas())
        self.assertEqual(delta[4], bytes((0, 9, 10, 3, 11, 5)))
        self.assertEqual(result["remap_palettes"]["car"][0]["virtual"], 18)

    def test_png_round_trip_all_exports(self):
        with tempfile.TemporaryDirectory() as directory:
            result = inventory(self.style(), Path(directory), [("car", 0)])
            self.assertEqual(len(list(Path(directory).rglob("*.png"))), 21)   # the car's delta in remap 0 too
            for asset in result["assets"]:
                image = (Path(directory) / asset["png"]).read_bytes()
                w, h, rgba = decode_png(image)
                self.assertEqual((w, h), (asset["width"], asset["height"]))
                self.assertEqual(sha(rgba), asset["rgba_sha256"])
            variant = next(a for a in result["assets"] if a["variant"] == "remap:0")
            self.assertEqual(variant["palette"]["virtual"], 18)

    def test_remap_delta(self):
        result = inventory(self.style(), None, [("car", 0)])
        deltas = [a for a in result["assets"] if a["type"] == "delta"]
        self.assertEqual([a["variant"] for a in deltas], ["delta:0", "delta:0:remap:0"])
        plain, remapped = deltas
        self.assertEqual(remapped["id"], "gta2/sty/sample/delta/0000/00/remap-000")
        self.assertEqual((remapped["sprite_index"], remapped["remap"], remapped["index"]), (0, 0, 0))
        self.assertEqual(remapped["palette"]["virtual"], 18)          # the car remap's, not the sprite's (16)
        self.assertEqual(plain["palette"]["virtual"], 16)
        self.assertEqual(remapped["indexed_sha256"], plain["indexed_sha256"])
        self.assertEqual(remapped["delta_sha256"], plain["delta_sha256"])
        # No remap asked for: no remapped delta.
        self.assertEqual(len([a for a in inventory(self.style())["assets"] if a["type"] == "delta"]), 1)

    def test_relocation_and_chunk_order_do_not_change_identity(self):
        chunks = fixture()
        before = inventory(self.style(chunks))
        chunks["SPRG"] = bytes(65536) + chunks["SPRG"]
        chunks["SPRX"] = struct.pack("<IBBHIBBH", 65536 + 259, 3, 2, 0, 65536 + 1000, 1, 1, 0)
        chunks = dict(reversed(list(chunks.items())))
        after = inventory(self.style(chunks))
        self.assertNotEqual(before["source_sha256"], after["source_sha256"])
        self.assertEqual(before["assets"], after["assets"])

    def test_changed_pixel_changes_hash_not_id(self):
        chunks = fixture()
        before = inventory(self.style(chunks))["assets"]
        chunks["SPRG"] = chunks["SPRG"][:259] + b"\x07" + chunks["SPRG"][260:]
        after = inventory(self.style(chunks))["assets"]
        self.assertEqual([a["id"] for a in before], [a["id"] for a in after])
        self.assertNotEqual(before[16]["original_sha256"], after[16]["original_sha256"])
        self.assertEqual(before[0], after[0])

    def test_changed_palette_changes_original_hash(self):
        chunks = fixture()
        before = inventory(self.style(chunks))["assets"][16]
        offset = 65536 + 256 + 4
        chunks["PPAL"] = chunks["PPAL"][:offset] + b"\x77" + chunks["PPAL"][offset + 1:]
        after = inventory(self.style(chunks))["assets"][16]
        self.assertEqual(before["indexed_sha256"], after["indexed_sha256"])
        self.assertNotEqual(before["original_sha256"], after["original_sha256"])

    def test_deterministic_manifest_and_png(self):
        self.assertEqual(json.dumps(inventory(self.style()), sort_keys=True),
                         json.dumps(inventory(self.style()), sort_keys=True))
        rgba = b"\x01\x02\x03\xff"
        self.assertEqual(png_bytes(1, 1, rgba), png_bytes(1, 1, rgba))
        self.assertEqual(decode_png(png_bytes(1, 1, rgba)), (1, 1, rgba))

    def test_bad_headers_and_duplicate_chunks(self):
        data = encoded(fixture())
        for bad in (b"GBST", b"PSXT\xbc\x02", data + b"BAD", data + b"PALX" + struct.pack("<I", 0),
                    data[:-1], encoded(fixture(), 600)):
            with self.subTest(size=len(bad)), self.assertRaises(StyleError):
                Style(bad, "test")

    def test_bad_tables_and_palette_reference(self):
        changes = {"PALX": b"\0\0", "PALB": bytes(14), "SPRB": bytes(10), "FONB": pack_words((1, 2)),
                   "SPRX": bytes(8), "TILE": bytes(4096), "PPAL": bytes(50)}
        for tag, data in changes.items():
            with self.subTest(tag=tag), self.assertRaises(StyleError):
                self.style({**fixture(), tag: data})
        chunks = fixture()
        chunks["PALX"] = pack_words([9000] * 16384)
        with self.assertRaisesRegex(StyleError, "physical palette"):
            inventory(self.style(chunks))

    def test_out_of_bounds_sprite_and_delta(self):
        for ptr in (255, 65535, 999999):
            chunks = fixture()
            chunks["SPRX"] = struct.pack("<IBBH", ptr, 3, 2, 0) + chunks["SPRX"][8:]
            with self.subTest(ptr=ptr), self.assertRaises(StyleError):
                inventory(self.style(chunks))
        for delta in (b"\x01", struct.pack("<HB", 3, 6) + bytes(6), struct.pack("<HB", 600, 1) + b"\x01"):
            chunks = fixture()
            chunks.update(DELX=struct.pack("<HBBH", 0, 1, 0, len(delta)), DELS=delta)
            with self.subTest(delta=delta), self.assertRaises(StyleError):
                inventory(self.style(chunks))

    def test_unknown_chunks_preserved_in_inventory(self):
        result = inventory(self.style({**fixture(), "ABCD": b"custom"}))
        self.assertEqual(result["chunks"][-1]["sha256"], sha(b"custom"))


if __name__ == "__main__":
    unittest.main()
