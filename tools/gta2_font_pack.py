"""GTA2 with modern lettering: an HD pack whose font glyphs are drawn anew
from a font installed on this Mac (pack profile font-restyle-v1).

    python3 tools/gta2_font_pack.py --manifest ASSETS_DIR --style wil --out PACK_DIR
        [--font HelveticaNeue-Bold] [--scale 4]
    python3 tools/gta2_hd_pack.py compile PACK_DIR --manifest ASSETS_DIR --out COMPILED_DIR

ASSETS_DIR is tools/gta2_assets.py's export of the user's own STY files
(export with --remap font:N as well for the coloured text the game draws
with font remaps). Each glyph of GTA2's fonts is a sprite; glyph i is the
character 33 + i (! is 0, A is 32, a is 64) up to ~ (93); from 95 the
accented letters follow in the game's own order (ACCENTED below, read off
the glyphs themselves).

Every letter keeps its glyph's cell (the game spaces text by the cells), its
cap height and its baseline, measured on the font's own H; it is centred in
the cell and narrowed when wider than it. Its colours and style come from
the original glyphs of that font and palette: the fill, and either an outline
all round or a shadow below and to the right, one original pixel wide.

The letters are rendered with CoreText by a small helper compiled here with
the system's clang; the font is the user's own (macOS's), and the pack is
for this machine: neither goes into the repository.
"""
import argparse
import collections
import hashlib
import json
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from gta2_assets import png_bytes   # noqa: E402

HELPER = r'''
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* stdin: "codepoint W H size baseline centre_x squeeze radius" per glyph;
 * stdout: the W x H coverage (rows top first), then the same dilated by
 * radius (a square neighbourhood): 2 * W * H bytes. "measure ..." lines
 * answer the ink box instead: left top right bottom (pixels, top first). */
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    CFStringRef name = CFStringCreateWithCString(NULL, argv[1], kCFStringEncodingUTF8);
    char line[256];
    while (fgets(line, sizeof line, stdin)) {
        unsigned cp; int w, h, r; double size, base, cx, sx;
        if (sscanf(line, "%u %d %d %lf %lf %lf %lf %d", &cp, &w, &h, &size, &base, &cx, &sx, &r) != 8) return 3;
        CTFontRef font = CTFontCreateWithName(name, size, NULL);
        UniChar ch = (UniChar)cp;
        CGGlyph g = 0;
        unsigned char *buf = calloc((size_t)w * h, 1), *dil = calloc((size_t)w * h, 1), *tmp = calloc((size_t)w * h, 1);
        CGColorSpaceRef gray = CGColorSpaceCreateDeviceGray();
        CGContextRef c = CGBitmapContextCreate(buf, (size_t)w, (size_t)h, 8, (size_t)w, gray, kCGImageAlphaNone);
        CGContextSetGrayFillColor(c, 1, 1);
        CGContextSetShouldAntialias(c, true);
        CGContextSetShouldSmoothFonts(c, false);
        if (CTFontGetGlyphsForCharacters(font, &ch, &g, 1)) {
            CGRect bb = CTFontGetBoundingRectsForGlyphs(font, kCTFontOrientationHorizontal, &g, NULL, 1);
            CGContextTranslateCTM(c, cx - (bb.origin.x + bb.size.width / 2) * sx, h - base);
            CGContextScaleCTM(c, sx, 1);
            CGPoint at = { 0, 0 };
            CTFontDrawGlyphs(font, &g, &at, 1, c);
        }
        for (int y = 0; y < h; y++)                          /* dilate: rows, then columns */
            for (int x = 0; x < w; x++) {
                unsigned char m = 0;
                for (int d = -r; d <= r; d++) { int xx = x + d; if (xx >= 0 && xx < w && buf[y * w + xx] > m) m = buf[y * w + xx]; }
                tmp[y * w + x] = m;
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                unsigned char m = 0;
                for (int d = -r; d <= r; d++) { int yy = y + d; if (yy >= 0 && yy < h && tmp[yy * w + x] > m) m = tmp[yy * w + x]; }
                dil[y * w + x] = m;
            }
        fwrite(buf, 1, (size_t)w * h, stdout);
        fwrite(dil, 1, (size_t)w * h, stdout);
        fflush(stdout);
        CGContextRelease(c), CGColorSpaceRelease(gray), CFRelease(font);
        free(buf), free(dil), free(tmp);
    }
    return 0;
}
'''


# Glyphs 95.. (94 is empty): the accented letters, in the order the STY keeps them.
ACCENTED = "ÀÁÂÄÆÇÈÉÊËÌÍÎÏÒÓÔÖÙÚÛÜßàáâäæçèéêëìíîïòóôöùúûüÑñ¿¡"


def char_of(glyph):
    if 0 <= glyph <= 93:
        return chr(33 + glyph)
    if 95 <= glyph < 95 + len(ACCENTED):
        return ACCENTED[glyph - 95]
    return None


def read_png(path):
    d = Path(path).read_bytes()
    pos, idat, w = 8, b"", 0
    while pos < len(d):
        n, = struct.unpack_from(">I", d, pos)
        tag, body = d[pos + 4:pos + 8], d[pos + 8:pos + 8 + n]
        if tag == b"IHDR":
            w, h = struct.unpack_from(">II", body)
        elif tag == b"IDAT":
            idat += body
        pos += 12 + n
    raw, row = zlib.decompress(idat), w * 4 + 1
    return w, h, b"".join(raw[y * row + 1:(y + 1) * row] for y in range(h))


class Helper:
    def __init__(self, font, work):
        src, exe = Path(work) / "render.c", Path(work) / "render"
        src.write_text(HELPER)
        subprocess.run(["clang", "-O2", "-o", str(exe), str(src), "-framework", "CoreText", "-framework",
                        "CoreGraphics", "-framework", "CoreFoundation"], check=True)
        self.p = subprocess.Popen([str(exe), font], stdin=subprocess.PIPE, stdout=subprocess.PIPE)

    def render(self, cp, w, h, size, base, cx, squeeze, radius):
        self.p.stdin.write(f"{cp} {w} {h} {size:.4f} {base:.4f} {cx:.4f} {squeeze:.5f} {radius}\n".encode())
        self.p.stdin.flush()
        data = self.p.stdout.read(2 * w * h)
        return data[:w * h], data[w * h:]


def ink_box(mask, w, h, level=128):
    xs = [i % w for i, v in enumerate(mask) if v >= level]
    ys = [i // w for i, v in enumerate(mask) if v >= level]
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def style_of(glyphs):
    """From a font's original glyphs (w, h, rgba): fill, edge colour and 'outline', 'shadow' or 'plain'."""
    top, bottom, inner, every = collections.Counter(), collections.Counter(), collections.Counter(), collections.Counter()
    for w, h, px in glyphs:
        op = lambda x, y: 0 <= x < w and 0 <= y < h and px[4 * (y * w + x) + 3] > 0   # noqa: E731
        for y in range(h):
            for x in range(w):
                if not op(x, y):
                    continue
                c = px[4 * (y * w + x):4 * (y * w + x) + 3]
                every[c] += 1
                if not op(x, y - 1):
                    top[c] += 1
                if not op(x, y + 1):
                    bottom[c] += 1
                if op(x - 1, y) and op(x + 1, y) and op(x, y - 1) and op(x, y + 1):
                    inner[c] += 1
    t = top.most_common(1)[0][0]
    b = bottom.most_common(1)[0][0]
    i = inner.most_common(1)[0][0] if inner else t
    if t == b and t != i:
        return i, t, "outline"
    if t != b:                                       # the fill: the letter's mean colour, the shadow's left out (a gradient's middle)
        n = sum(k for c, k in every.items() if c != b)
        mean = bytes(int(sum(c[i] * k for c, k in every.items() if c != b) / n + .5) for i in range(3))
        return mean, b, "shadow"
    return every.most_common(1)[0][0], t, "plain"


def build(manifest_dir, style_name, out_dir, font, scale):
    m = json.loads((Path(manifest_dir) / "manifest.json").read_text())
    style = next(s for s in m["styles"] if s["name"] == style_name)
    fonts = collections.defaultdict(list)            # (font, variant) -> assets
    for a in style["assets"]:
        if a["type"] == "font":
            fonts[(a["font_index"], a["variant"])].append(a)
    out = Path(out_dir)
    (out / "glyphs").mkdir(parents=True, exist_ok=True)
    entries, S = [], scale
    with tempfile.TemporaryDirectory() as work:
        helper = Helper(font, work)
        # the font's own proportions, once: its H's ink height at size 100
        mh, _ = helper.render(ord("H"), 200, 200, 100.0, 150.0, 100.0, 1.0, 0)
        box = ink_box(mh, 200, 200)
        cap_per_size = (box[3] - box[1] + 1) / 100.0
        for (fi, variant), assets in sorted(fonts.items()):
            byglyph = {a["glyph_index"]: a for a in assets}
            if 39 not in byglyph:                      # no H: not a text font (a single symbol)
                continue
            imgs = {g: read_png(Path(manifest_dir) / a["png"]) for g, a in byglyph.items()}
            fill, edge, kind = style_of([imgs[g] for g in range(32, 58) if g in imgs])   # A..Z
            w, h, px = imgs[39]                        # H: cap height and baseline
            hb = ink_box(bytes(px[i] for i in range(3, len(px), 4)), w, h, 1)
            pad = 1 if kind == "shadow" else 0
            cap = hb[3] - hb[1] + 1 - pad
            base = hb[3] + 1 - pad
            size = cap * S / cap_per_size
            if kind == "outline":                      # the outline is outside the letter
                size = (cap - 2) * S / cap_per_size
                base -= 1
            for g, a in sorted(byglyph.items()):
                ch = char_of(g)
                if ch is None:                         # no letter known for it: as the game draws it
                    continue
                gw, gh, _ = imgs[g]
                W, H = gw * S, gh * S
                r = S if kind != "plain" else 0
                room = W - 2 * r
                mask, _ = helper.render(ord(ch), W, H, size, base * S, W / 2, 1.0, r)
                ib = ink_box(mask, W, H, 64)
                squeeze = 1.0
                if ib and ib[2] - ib[0] + 1 > room > 0:
                    squeeze = room / (ib[2] - ib[0] + 1)
                mask, dil = helper.render(ord(ch), W, H, size, base * S, W / 2, squeeze, r)
                rgba = bytearray(W * H * 4)
                for i in range(W * H):
                    mf = mask[i]
                    if kind == "outline":
                        me = dil[i]
                    elif kind == "shadow":
                        y, x = divmod(i, W)
                        me = mask[(y - S) * W + (x - S)] if y >= S and x >= S else 0
                    else:
                        me = 0
                    a_ = max(mf, me)
                    if not a_:
                        continue
                    f = mf / 255.0
                    col = [fill[k] * f + edge[k] * (1 - f) for k in range(3)] if me else list(fill)
                    rgba[4 * i:4 * i + 4] = bytes((int(col[0] + .5), int(col[1] + .5), int(col[2] + .5), a_))
                rel = f"glyphs/{fi:02d}-{variant.replace(':', '')}-{g:04d}.png"
                blob = png_bytes(W, H, bytes(rgba))
                (out / rel).write_bytes(blob)
                entries.append({"asset_id": a["id"], "original_sha256": a["original_sha256"],
                                "image": {"path": rel, "sha256": hashlib.sha256(blob).hexdigest(), "scale": S}})
            print(f"font {fi} {variant}: {kind}, fill {bytes(fill).hex()} edge {bytes(edge).hex()}, "
                  f"cap {cap} px, {sum(1 for g in byglyph if char_of(g))} letters")
        helper.p.stdin.close()
        helper.p.wait()
    pack = {"format": "gta2-hd-pack", "format_version": 1, "profile": "font-restyle-v1",
            "pack": {"id": f"local.fonts.{style_name}", "revision": 1, "title": f"Modern lettering ({font})",
                     "author": "generated by tools/gta2_font_pack.py on this machine",
                     "license": "for local use only: drawn with a font installed on this Mac"},
            "source_manifest": {"schema": "gta2-assets", "schema_version": 1,
                                "styles": [{"name": style_name, "source_sha256": style["source_sha256"]}]},
            "entries": entries}
    (out / "pack.json").write_text(json.dumps(pack, indent=2) + "\n")
    return len(entries)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--manifest", type=Path, required=True)
    ap.add_argument("--style", required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--font", default="HelveticaNeue-Bold", help="a PostScript font name installed on this Mac")
    ap.add_argument("--scale", type=int, choices=(2, 4, 8), default=4)
    args = ap.parse_args(argv)
    n = build(args.manifest, args.style, args.out, args.font, args.scale)
    print(f"wrote {n} letters to {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
