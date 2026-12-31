"""tools/gta2_font_pack.py: which letter each glyph is, and the style read off
synthetic glyphs (no game data, no font rendering).

    python3 -m unittest tools/test_gta2_font_pack.py
"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gta2_font_pack as fp   # noqa: E402

FILL, EDGE, CLEAR = bytes((200, 160, 40)), bytes((10, 10, 10)), None


def glyph(rows):
    """rows of 'F' (fill), 'E' (edge) and '.' (clear) -> (w, h, rgba)."""
    h, w = len(rows), len(rows[0])
    px = bytearray(w * h * 4)
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            col = FILL if c == "F" else EDGE if c == "E" else CLEAR
            if col:
                px[4 * (y * w + x):4 * (y * w + x) + 4] = col + b"\xff"
    return w, h, bytes(px)


class FontPack(unittest.TestCase):
    def test_letters(self):
        self.assertEqual(fp.char_of(0), "!")
        self.assertEqual(fp.char_of(32), "A")
        self.assertEqual(fp.char_of(64), "a")
        self.assertEqual(fp.char_of(93), "~")
        self.assertIsNone(fp.char_of(94))                     # empty in the STY
        self.assertEqual(fp.char_of(95), "À")
        self.assertEqual(fp.char_of(117), "ß")
        self.assertEqual(fp.char_of(143), "¡")
        self.assertIsNone(fp.char_of(144))

    def test_shadow_below_right(self):
        g = glyph(["FFF.",
                   "FFFE",
                   "FFFE",
                   ".EEE"])
        fill, edge, kind = fp.style_of([g])
        self.assertEqual(kind, "shadow")
        self.assertEqual((bytes(fill), bytes(edge)), (FILL, EDGE))

    def test_outline_all_round(self):
        g = glyph(["EEEEE",
                   "EFFFE",
                   "EFFFE",
                   "EFFFE",
                   "EEEEE"])
        fill, edge, kind = fp.style_of([g])
        self.assertEqual((kind, bytes(fill), bytes(edge)), ("outline", FILL, EDGE))

    def test_plain(self):
        fill, edge, kind = fp.style_of([glyph(["FFF", "FFF", "FFF"])])
        self.assertEqual((kind, bytes(fill)), ("plain", FILL))


if __name__ == "__main__":
    unittest.main()
