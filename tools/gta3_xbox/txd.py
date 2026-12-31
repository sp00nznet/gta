"""RenderWare texture dictionaries (TXD) of GTA III's Xbox release.

Written from the public descriptions (GTAMods wiki "Texture Native Struct",
xboxdevwiki "Swizzling"; librw's documentation, MIT). The layout below was
checked on every texture of the user's own disc (GTA III, Xbox, Australia):
9934 textures in its models/gta3.img, all Xbox natives, all DXT1, DXT5 or
(five) uncompressed. No game data is held here.

Chunks (see rw.py for the header): a Texture dictionary (0x16) holds a
Struct { u16 textures; u16 device }, that many Texture natives (0x15) and
an Extension. A Texture native holds a Struct and an Extension; the
Struct, little-endian:
    +0    u32       platform, 5 (Xbox)
    +4    u32       filter and addressing
    +8    char[32]  name
    +40   char[32]  mask name
    +72   u32       raster format: 0x0F00 the colour layout (0x500 8888,
                    0x600 888), 0x2000 PAL8, 0x8000 has mip maps
    +76   u16       has alpha
    +78   u16       (cube map, 0 here)
    +80   u16, u16  width, height (powers of two)
    +84   u8        depth in bits
    +85   u8        mip levels
    +86   u8        raster type
    +87   u8        compression: 0 none, 0x0C DXT1, 0x0E DXT3, 0x0F DXT5
    +88   u32       T, the size of all the levels
    +92   [256 x u8 B, G, R, A, the palette, if PAL8]
    then the levels, largest first, T bytes in all, ending the Struct.

DXT levels are stored as they are (blocks of 4x4, 8 or 16 bytes, at least
one block). Uncompressed levels are swizzled (Morton order: bit 0 of the
offset is x's, bit 1 y's, and so on, the longer side's extra bits on top)
and come out unswizzled as B, G, R, A bytes, row by row; a PAL8 level is
looked up in its palette.
"""

from dataclasses import dataclass

from . import rw

__all__ = ["read_txd", "unswizzle", "Texture"]

RASTER_8888 = 0x0500
RASTER_888 = 0x0600
RASTER_PAL8 = 0x2000
RASTER_PAL4 = 0x4000

COMPRESSION = {0x0C: ("BC1", 8), 0x0E: ("BC2", 16), 0x0F: ("BC3", 16)}


@dataclass
class Texture:
    name: str
    mask: str
    format: str                     # BGRA8, BC1, BC2 or BC3
    w: int
    h: int
    mips: list                      # bytes per level, largest first
    has_alpha: bool


def _masks(w, h):
    mx = my = 0
    bit = i = 1
    while i < w or i < h:
        if i < w:
            mx |= bit
            bit <<= 1
        if i < h:
            my |= bit
            bit <<= 1
        i <<= 1
    return mx, my


def _deposit(v, mask):
    out, bit = 0, 1
    while mask:
        low = mask & -mask
        if v & bit:
            out |= low
        bit <<= 1
        mask &= mask - 1
    return out


def unswizzle(data, w, h, bpp):
    """A w x h level of bpp-byte pixels from Xbox swizzled to row order."""
    if len(data) != w * h * bpp:
        raise ValueError("unswizzle: %d bytes for %dx%d at %d bytes a pixel" % (len(data), w, h, bpp))
    mx, my = _masks(w, h)
    sx = [_deposit(x, mx) * bpp for x in range(w)]
    out = bytearray(len(data))
    at = 0
    for y in range(h):
        oy = _deposit(y, my) * bpp
        for o in sx:
            out[at:at + bpp] = data[oy + o:oy + o + bpp]
            at += bpp
    return bytes(out)


def read_txd(data, name="txd"):
    """The first chunk of data must be a Texture dictionary (0x16)."""
    s = rw._Stream(data, name)
    top = s.header(0, len(s.data))
    if top.type != rw.TEX_DICTIONARY:
        s.fail("not a texture dictionary (first chunk 0x%X)" % top.type)
    count = s.struct(top).take("<HH")[0]
    out = [_native(s, c) for c in s.children(top) if c.type == rw.TEXTURE_NATIVE]
    if len(out) != count:
        s.fail("texture dictionary says %d textures, holds %d" % (count, len(out)))
    return out


def _native(s, c):
    r = s.struct(c)
    platform, _ = r.take("<II")
    tex_name = s.data[r.at:r.at + 32].split(b"\0", 1)[0].decode("latin-1")
    if platform != rw.XBOX_PLATFORM:
        s.fail("texture at %d: platform %d, not the Xbox (5)" % (c.at, platform))
    names = r.take("<32s32s")
    mask = names[1].split(b"\0", 1)[0].decode("latin-1")
    raster, has_alpha, _, w, h, depth, levels, _, compression, total = r.take("<IHHHHBBBBI")
    where = "texture '%s' at %d" % (tex_name, c.at)
    if not w or not h or w & (w - 1) or h & (h - 1) or not levels:
        s.fail("%s: %dx%d with %d levels" % (where, w, h, levels))
    palette = None
    if raster & RASTER_PAL4:
        s.fail("%s: PAL4 textures are not read" % where)
    if raster & RASTER_PAL8:
        palette = r.take("<1024s")[0]
    if r.at + total != r.c.end:
        s.fail("%s: %d bytes of levels at %d, the Struct ends at %d" % (where, total, r.at, r.c.end))
    layout = raster & 0x0F00
    if compression:
        if compression not in COMPRESSION or palette:
            s.fail("%s: compression 0x%X (raster 0x%X) not read" % (where, compression, raster))
        fmt, block = COMPRESSION[compression]
        size = lambda lw, lh: max(1, (lw + 3) // 4) * max(1, (lh + 3) // 4) * block  # noqa: E731
    else:
        if layout not in (RASTER_8888, RASTER_888) or depth != (8 if palette else 32):
            s.fail("%s: uncompressed raster 0x%X, depth %d not read" % (where, raster, depth))
        fmt = "BGRA8"
        bpp = 1 if palette else 4
        size = lambda lw, lh: lw * lh * bpp  # noqa: E731
    dims, lw, lh = [], w, h
    for _ in range(levels):
        dims.append((lw, lh))
        lw, lh = max(1, lw // 2), max(1, lh // 2)
    if sum(size(*d) for d in dims) != total:
        s.fail("%s: %d levels of %dx%d do not add up to %d bytes" % (where, levels, w, h, total))
    mips, at = [], r.at
    for lw, lh in dims:
        n = size(lw, lh)
        level = s.data[at:at + n]
        at += n
        if not compression:
            level = unswizzle(level, lw, lh, bpp)
            if palette:
                level = b"".join(palette[4 * i:4 * i + 4] for i in level)
            if layout == RASTER_888:
                level = bytes(b if k & 3 != 3 else 255 for k, b in enumerate(level))
        mips.append(level)
    return Texture(tex_name, mask, fmt, w, h, mips, bool(has_alpha))
