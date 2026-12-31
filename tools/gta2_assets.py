#!/usr/bin/env python3
"""Read-only GBST 700 asset inventory and lossless PNG export (stdlib only).

    python3 tools/gta2_assets.py --output work/codex-assets
    python3 tools/gta2_assets.py --output work/codex-assets-remap --remap car:0

See 'Trabalho paralelo' in docs/gta2-remaster-audit.md for the
validated layout, identity/hash contract and limits. Never loads the runtime.
"""
import argparse
import binascii
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import zlib

ROOT = Path(__file__).resolve().parents[1]
SCHEMA = "gta2-assets"
VERSION = 1
GROUPS = ("car", "ped", "code_object", "map_object", "user", "font")
PALETTE_GROUPS = ("tile", "sprite", *GROUPS)


class StyleError(ValueError):
    """Invalid or unsupported style data; never silently clip or substitute."""


def sha(data):
    return hashlib.sha256(data).hexdigest()


def words(data):
    if len(data) % 2:
        raise StyleError("odd-sized UInt16 table")
    return struct.unpack("<" + "H" * (len(data) // 2), data)


def bases(counts):
    result, total = [], 0
    for count in counts:
        result.append(total)
        total += count
    return result


class Style:
    def __init__(self, data, name):
        self.data = data
        self.name = name.lower()
        if not re.fullmatch(r"[a-z0-9_-]+", self.name):
            raise StyleError("style name must contain only ASCII letters, digits, _ or -")
        if len(data) < 6 or data[:4] != b"GBST":
            raise StyleError("expected PC GBST header")
        self.version = struct.unpack_from("<H", data, 4)[0]
        if self.version != 700:
            raise StyleError(f"unsupported GBST version {self.version}; validated version is 700")
        self.chunks, self.offsets = {}, {}
        pos = 6
        while pos < len(data):
            if len(data) - pos < 8:
                raise StyleError("truncated chunk header")
            tag, size = struct.unpack_from("<4sI", data, pos)
            try:
                tag = tag.decode("ascii")
            except UnicodeDecodeError as exc:
                raise StyleError("non-ASCII chunk name") from exc
            pos += 8
            if tag in self.chunks or size > len(data) - pos:
                raise StyleError(f"duplicate or truncated {tag} chunk")
            self.offsets[tag] = pos
            self.chunks[tag] = data[pos:pos + size]
            pos += size
        for tag in ("PALX", "PPAL", "PALB", "SPRX", "SPRG", "SPRB", "FONB"):
            if tag not in self.chunks:
                raise StyleError(f"missing {tag}")
        self.palx = words(self.chunks["PALX"])
        self.pcounts = words(self.chunks["PALB"])
        self.scounts = words(self.chunks["SPRB"])
        if len(self.palx) != 16384 or len(self.pcounts) != 8 or len(self.scounts) != 6:
            raise StyleError("invalid PALX/PALB/SPRB table length")
        if sum(self.pcounts) > len(self.palx):
            raise StyleError("palette ranges exceed PALX")
        self.pbases = dict(zip(PALETTE_GROUPS, bases(self.pcounts)))
        self.sbases = dict(zip(GROUPS, bases(self.scounts)))
        fonts = words(self.chunks["FONB"])
        if not fonts or len(fonts) != 1 + fonts[0] or sum(fonts[1:]) != self.scounts[-1]:
            raise StyleError("FONB glyph counts disagree with SPRB")
        self.fcounts, self.fbases = fonts[1:], bases(fonts[1:])
        if len(self.chunks["SPRX"]) % 8 or len(self.chunks["SPRX"]) // 8 != sum(self.scounts):
            raise StyleError("SPRX records disagree with SPRB")
        if self.pcounts[1] != sum(self.scounts):
            raise StyleError("sprite palette count disagrees with SPRB")
        for tag in ("PPAL", "SPRG"):
            if len(self.chunks[tag]) % 65536:
                raise StyleError(f"{tag} is not whole 256x256 pages")
        tile_bytes = len(self.chunks.get("TILE", b""))
        if tile_bytes % 65536 or tile_bytes // 4096 != self.pcounts[0]:
            raise StyleError("TILE pages disagree with PALB tile count")
        self._palettes = {}

    def palette(self, virtual):
        if virtual not in self._palettes:
            if not 0 <= virtual < len(self.palx):
                raise StyleError(f"virtual palette {virtual} out of range")
            physical = self.palx[virtual]
            page, column = divmod(physical, 64)
            if (page + 1) * 65536 > len(self.chunks["PPAL"]):
                raise StyleError(f"physical palette {physical} out of PPAL")
            raw = b"".join(self.chunks["PPAL"][page * 65536 + i * 256 + column * 4:
                                               page * 65536 + i * 256 + column * 4 + 4]
                           for i in range(256))
            rgba = [bytes((raw[i * 4 + 2], raw[i * 4 + 1], raw[i * 4], 0 if i == 0 else 255))
                    for i in range(256)]
            self._palettes[virtual] = (raw, rgba, {"virtual": virtual, "physical": physical,
                                                       "original_sha256": sha(raw)})
        return self._palettes[virtual]

    def sprite(self, index):
        ptr, w, h, _pad = struct.unpack_from("<IBBH", self.chunks["SPRX"], index * 8)
        if not w or not h or ptr % 256 + w > 256 or (ptr % 65536) // 256 + h > 256:
            raise StyleError(f"sprite {index}: invalid dimensions/page rectangle")
        if ptr + (h - 1) * 256 + w > len(self.chunks["SPRG"]):
            raise StyleError(f"sprite {index}: pixels out of SPRG")
        pixels = b"".join(self.chunks["SPRG"][ptr + y * 256:ptr + y * 256 + w] for y in range(h))
        return w, h, pixels

    def deltas(self):
        index, store = self.chunks.get("DELX", b""), self.chunks.get("DELS", b"")
        pos = used = 0
        seen = set()
        while pos < len(index):
            if len(index) - pos < 4:
                raise StyleError("truncated DELX set")
            sprite, count, _pad = struct.unpack_from("<HBB", index, pos)
            pos += 4
            if sprite >= sum(self.scounts) or sprite in seen or count > 32 or pos + 2 * count > len(index):
                raise StyleError("invalid DELX sprite/count")
            seen.add(sprite)
            for number in range(count):
                size = struct.unpack_from("<H", index, pos)[0]
                pos += 2
                if used + size > len(store):
                    raise StyleError("delta exceeds DELS")
                raw = store[used:used + size]
                w, h, pixels = self.sprite(sprite)
                pixels = bytearray(pixels)
                cursor = at = 0
                while at < len(raw):
                    if len(raw) - at < 3:
                        raise StyleError("truncated delta run")
                    offset, length = struct.unpack_from("<HB", raw, at)
                    at += 3
                    cursor += offset
                    y, x = divmod(cursor, 256)
                    if at + length > len(raw) or y >= h or x + length > w:
                        raise StyleError("delta run outside sprite or store")
                    pixels[y * w + x:y * w + x + length] = raw[at:at + length]
                    at += length
                    cursor += length
                yield sprite, number, w, h, bytes(pixels), raw, used
                used += size
        if used != len(store):
            raise StyleError("unindexed DELS bytes")


def png_bytes(width, height, rgba):
    """Deterministic RGBA8 PNG with filter 0, no timestamps or ancillary data."""
    if len(rgba) != width * height * 4:
        raise ValueError("RGBA size mismatch")
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", binascii.crc32(tag + data) & 0xffffffff)
    scanlines = b"".join(b"\0" + rgba[y * width * 4:(y + 1) * width * 4] for y in range(height))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(scanlines, 9)) + chunk(b"IEND", b""))


def inventory(style, output=None, remaps=()):
    """Manifest includes base graphics, single stored deltas, remap palette ranges.

    Explicit --remap requests also export that candidate palette on the matching
    sprite category. This does not assert that every combination is used in-game.
    """
    assets = []
    def add(kind, index, w, h, pixels, virtual, suffix, **extra):
        raw, colours, pal = style.palette(virtual)
        rgba = b"".join(colours[p] for p in pixels)
        relative = f"{style.name}/{suffix}.png"
        record = {"id": f"gta2/sty/{style.name}/{suffix}", "type": kind, "index": index,
                  "width": w, "height": h, "variant": "default", "palette": pal,
                  "indexed_sha256": sha(pixels),
                  "original_sha256": sha(struct.pack("<HH", w, h) + pixels + raw),
                  "rgba_sha256": sha(rgba), "png": relative if output is not None else None, **extra}
        assets.append(record)
        if output is not None:
            dest = Path(output) / relative
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(png_bytes(w, h, rgba))
    for index in range(style.pcounts[0]):
        page, cell = divmod(index, 16)
        tx, ty = (cell % 4) * 64, (cell // 4) * 64
        start = page * 65536 + ty * 256 + tx
        pixels = b"".join(style.chunks["TILE"][start + y * 256:start + y * 256 + 64] for y in range(64))
        add("tile", index, 64, 64, pixels, style.pbases["tile"] + index, f"tile/{index:04d}/default")
    for group, count in zip(GROUPS, style.scounts):
        for index in range(count):
            sprite = style.sbases[group] + index
            w, h, pixels = style.sprite(sprite)
            extra = {"sprite_index": sprite, "category": group, "remap_group": group}
            if group == "font":
                font = next(i for i, base in enumerate(style.fbases) if base <= index < base + style.fcounts[i])
                glyph = index - style.fbases[font]
                extra.update(font_index=font, glyph_index=glyph)
                prefix = f"font/{font:02d}/{glyph:04d}"
            else:
                prefix = f"sprite/{group}/{index:04d}"
            add("font" if group == "font" else "sprite", index, w, h, pixels,
                style.pbases["sprite"] + sprite, prefix + "/default", **extra)
            for requested_group, variant in remaps:
                if requested_group == group:
                    if not 0 <= variant < style.pcounts[PALETTE_GROUPS.index(group)]:
                        raise StyleError(f"{group}:{variant} remap out of range in {style.name}")
                    add("font" if group == "font" else "sprite", index, w, h, pixels,
                        style.pbases[group] + variant, prefix + f"/remap-{variant:03d}",
                        **extra, variant=f"remap:{variant}")
    for sprite, number, w, h, pixels, raw, offset in style.deltas():
        add("delta", number, w, h, pixels, style.pbases["sprite"] + sprite,
            f"delta/{sprite:04d}/{number:02d}", sprite_index=sprite, variant=f"delta:{number}",
            delta_sha256=sha(raw), delta_offset=offset, delta_size=len(raw))
        # The same delta in an exported remap of its sprite's group: what a
        # recoloured car (a car remap) shows with it.
        group = next(g for g in GROUPS if style.sbases[g] <= sprite < style.sbases[g] + style.scounts[GROUPS.index(g)])
        for requested_group, variant in remaps:
            if requested_group == group:
                add("delta", number, w, h, pixels, style.pbases[group] + variant,
                    f"delta/{sprite:04d}/{number:02d}/remap-{variant:03d}", sprite_index=sprite,
                    variant=f"delta:{number}:remap:{variant}", remap=variant, delta_sha256=sha(raw),
                    delta_offset=offset, delta_size=len(raw))
    palettes = {group: [{"index": i, **style.palette(style.pbases[group] + i)[2]}
                        for i in range(style.pcounts[PALETTE_GROUPS.index(group)])] for group in GROUPS}
    return {"name": style.name, "file": style.name + ".sty", "format_version": style.version,
            "source_sha256": sha(style.data), "source_size": len(style.data),
            "chunks": [{"type": tag, "offset": style.offsets[tag], "size": len(data), "sha256": sha(data)}
                       for tag, data in style.chunks.items()],
            "remap_palettes": palettes, "assets": assets}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("styles", nargs="*", type=Path, help="files or directories; default gta2-game/extracted/data")
    parser.add_argument("--output", required=True, type=Path, help="Git-ignored directory outside source styles")
    parser.add_argument("--manifest-only", action="store_true")
    parser.add_argument("--remap", action="append", default=[], metavar="GROUP:INDEX")
    args = parser.parse_args(argv)
    try:
        paths = []
        for path in args.styles or [ROOT / "gta2-game/extracted/data"]:
            paths.extend(sorted(p for p in path.iterdir() if p.suffix.lower() == ".sty") if path.is_dir() else [path])
        if not paths:
            raise StyleError("no .sty files found")
        paths = sorted(set(p.resolve() for p in paths), key=lambda p: p.stem.lower())
        if len({p.stem.lower() for p in paths}) != len(paths):
            raise StyleError("duplicate style names; use separate manifests")
        output = args.output.resolve()
        if any(output == p.parent or output in p.parents or p.parent in output.parents for p in paths):
            raise StyleError("output must be separate from the source style directory")
        # Copyrighted exports must stay in ignored work/, never in tracked trees.
        ignored = subprocess.run(["git", "check-ignore", "--no-index", "-q", str(output / "manifest.json")],
                                 cwd=ROOT, capture_output=True)
        if ignored.returncode:
            raise StyleError("output must be ignored by Git (for example work/codex-assets)")
        remaps = []
        for request in args.remap:
            group, number = request.split(":")
            if group not in GROUPS or int(number) < 0:
                raise StyleError(f"invalid remap {request}")
            remaps.append((group, int(number)))
        remaps = sorted(set(remaps))
        # Validate all graphics/ranges before writing PNGs or the manifest.
        styles = [Style(p.read_bytes(), p.stem) for p in paths]
        records = [inventory(s, remaps=remaps) for s in styles]
        if not args.manifest_only:
            records = [inventory(s, output, remaps) for s in styles]
        manifest = {"schema": SCHEMA, "schema_version": VERSION, "styles": records,
                    "coverage": {"base_graphics": True, "stored_single_deltas": True,
                                 "remap_palette_catalog": True, "exported_remaps": [list(r) for r in remaps],
                                 "mirrored_or_combined_deltas": False, "runtime_integration": False}}
        output.mkdir(parents=True, exist_ok=True)
        (output / "manifest.json").write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n")
        print(f"{len(records)} styles, {sum(len(r['assets']) for r in records)} assets: {output / 'manifest.json'}")
        return 0
    except (OSError, ValueError, struct.error) as exc:
        print(f"gta2_assets: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
