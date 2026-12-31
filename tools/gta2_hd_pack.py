"""GTA2 HD packs: validate one against the asset manifest and compile it for
the macOS host (--hd-pack), or make test packs from the manifest.

    python3 tools/gta2_hd_pack.py compile PACK_DIR --manifest ASSETS_DIR --out COMPILED_DIR
    python3 tools/gta2_hd_pack.py make-identity --manifest ASSETS_DIR --style bil --scale 2 --out PACK_DIR
    python3 tools/gta2_hd_pack.py make-tint --manifest ASSETS_DIR --style bil --scale 2 --out PACK_DIR

The pack format is docs/gta2-hd-pack.md's gta2-hd-pack v1, profile
exact-appearance-v1 (written in the parallel audit). ASSETS_DIR is the output
of tools/gta2_assets.py (manifest.json and its PNGs) for the same STY files.
Any structural error, unknown or duplicate ID, hash mismatch, wrong size or an
alpha that is not exactly the original coverage rejects the whole pack.

The host replaces tiles, sprites and font glyphs, in their default
appearance or an exported remap. Deltas are outside the profile and refuse
the pack, as the format says.

The compiled directory holds index.txt and raw RGBA8 files: the host neither
parses JSON nor decodes PNG. Nothing here writes to the pack or the manifest.
"""
import argparse
import hashlib
import json
import re
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
DELTA_VARIANT = re.compile(r"delta:[0-9]+(:remap:[0-9]+)?")
from gta2_assets import png_bytes  # noqa: E402  (the manifest's own PNG writer)

FORMAT, PROFILE = "gta2-hd-pack", "exact-appearance-v1"
# Font glyphs drawn anew (tools/gta2_font_pack.py): their alpha is the new
# letter's, not the original's coverage; everything else in such a pack
# keeps the exact-appearance rules.
RESTYLE_PROFILE = "font-restyle-v1"
SCALES = (2, 4, 8)
LIMITS = {"json": 16 << 20, "entries": 16384, "side": 4096, "file": 64 << 20, "total": 512 << 20}
HEX64 = re.compile(r"[0-9a-f]{64}")
PACK_ID = re.compile(r"[a-z0-9._-]{1,128}")
PATH = re.compile(r"[a-z0-9._/-]+")


class PackError(ValueError):
    pass


def sha(data):
    return hashlib.sha256(data).hexdigest()


def png_decode(data):
    """RGBA8, non-interlaced PNGs only: width, height, RGBA bytes."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise PackError("not a PNG")
    pos, idat, head, seen = 8, [], None, set()
    while pos < len(data):
        if pos + 12 > len(data):
            raise PackError("truncated PNG chunk")
        length, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + length]
        if len(body) != length or pos + 12 + length > len(data):
            raise PackError("truncated PNG chunk")
        crc = struct.unpack_from(">I", data, pos + 8 + length)[0]
        if zlib.crc32(kind + body) & 0xFFFFFFFF != crc:
            raise PackError(f"PNG {kind!r} CRC mismatch")
        pos += 12 + length
        if kind == b"IHDR":
            head = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            idat.append(body)
        elif kind in (b"iCCP", b"acTL", b"fcTL"):
            raise PackError("PNG colour profiles and animation are not allowed")
        elif kind == b"IEND":
            break
        seen.add(kind)
    if head is None:
        raise PackError("PNG without IHDR")
    w, h, depth, colour, comp, filt, interlace = head
    if (depth, colour, comp, filt, interlace) != (8, 6, 0, 0, 0):
        raise PackError("PNG must be 8-bit RGBA, not interlaced")
    if not 0 < w <= LIMITS["side"] or not 0 < h <= LIMITS["side"]:
        raise PackError("PNG size out of limits")
    raw = zlib.decompress(b"".join(idat))
    stride = w * 4
    if len(raw) != h * (stride + 1):
        raise PackError("PNG data size does not match its header")
    out, prev = bytearray(), bytearray(stride)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride if f else 0):
            a = line[i - 4] if i >= 4 else 0
            b, c = prev[i], prev[i - 4] if i >= 4 else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
            elif f != 0:
                raise PackError(f"PNG filter {f} unknown")
        out += line
        prev = line
    return w, h, bytes(out)


def upscale(w, h, rgba, s):
    rows = []
    for y in range(h * s):
        src = rgba[(y // s) * w * 4:(y // s + 1) * w * 4]
        rows.append(b"".join(src[x * 4:x * 4 + 4] * s for x in range(w)))
    return b"".join(rows)


def load_manifest(assets_dir):
    path = Path(assets_dir) / "manifest.json"
    manifest = json.loads(path.read_text())
    if manifest.get("schema") != "gta2-assets" or manifest.get("schema_version") != 1:
        raise PackError("the asset manifest is not gta2-assets v1")
    by_id, styles = {}, {}
    for style in manifest["styles"]:
        styles[style["name"]] = style
        for asset in style["assets"]:
            by_id[asset["id"]] = (style, asset)
    return manifest, styles, by_id


def exact_keys(obj, keys, where):
    if not isinstance(obj, dict) or set(obj) != set(keys):
        raise PackError(f"{where}: expected exactly the fields {sorted(keys)}")


def safe_path(root, rel):
    if not isinstance(rel, str) or not PATH.fullmatch(rel) or rel.startswith("/") or "//" in rel \
            or any(part in ("", ".", "..") for part in rel.split("/")):
        raise PackError(f"image path {rel!r} is not a plain relative lower-case path")
    path = root / rel
    for parent in [path, *path.parents]:
        if parent == root:
            break
        if parent.is_symlink():
            raise PackError(f"image path {rel!r} goes through a symlink")
    if root.resolve() not in path.resolve().parents:
        raise PackError(f"image path {rel!r} leaves the pack")
    return path


def validate(pack_dir, assets_dir):
    root = Path(pack_dir)
    data = (root / "pack.json").read_bytes()
    if len(data) > LIMITS["json"]:
        raise PackError("pack.json too large")
    pack = json.loads(data)
    exact_keys(pack, ("format", "format_version", "profile", "pack", "source_manifest", "entries"), "pack.json")
    if (pack["format"], pack["format_version"]) != (FORMAT, 1) or pack["profile"] not in (PROFILE, RESTYLE_PROFILE):
        raise PackError(f"expected {FORMAT} v1, profile {PROFILE} or {RESTYLE_PROFILE}")
    restyle = pack["profile"] == RESTYLE_PROFILE
    exact_keys(pack["pack"], ("id", "revision", "title", "author", "license"), "pack")
    if not isinstance(pack["pack"]["id"], str) or not PACK_ID.fullmatch(pack["pack"]["id"]):
        raise PackError("pack.id must be lower-case ASCII letters, digits, . _ -")
    if not isinstance(pack["pack"]["revision"], int) or pack["pack"]["revision"] < 1:
        raise PackError("pack.revision must be a positive integer")
    src = pack["source_manifest"]
    exact_keys(src, ("schema", "schema_version", "styles"), "source_manifest")
    if (src["schema"], src["schema_version"]) != ("gta2-assets", 1):
        raise PackError("source_manifest must be gta2-assets v1")
    _, styles, by_id = load_manifest(assets_dir)
    pack_styles = {}
    for s in src["styles"]:
        exact_keys(s, ("name", "source_sha256"), "source_manifest.styles[]")
        if s["name"] in pack_styles:
            raise PackError(f"style {s['name']} listed twice")
        if s["name"] not in styles or styles[s["name"]]["source_sha256"] != s["source_sha256"]:
            raise PackError(f"style {s['name']}: not this game's STY (hash differs or unknown)")
        pack_styles[s["name"]] = s
    entries = pack["entries"]
    if not isinstance(entries, list) or not entries or len(entries) > LIMITS["entries"]:
        raise PackError("entries must be a non-empty list within limits")
    seen, used_styles, total, accepted, skipped = set(), set(), 0, [], []
    for i, e in enumerate(entries):
        exact_keys(e, ("asset_id", "original_sha256", "image"), f"entries[{i}]")
        exact_keys(e["image"], ("path", "sha256", "scale"), f"entries[{i}].image")
        aid = e["asset_id"]
        if aid in seen:
            raise PackError(f"{aid}: listed twice")
        seen.add(aid)
        if aid not in by_id:
            raise PackError(f"{aid}: not in the asset manifest")
        style, asset = by_id[aid]
        if style["name"] not in pack_styles:
            raise PackError(f"{aid}: style {style['name']} missing from source_manifest.styles")
        used_styles.add(style["name"])
        if not HEX64.fullmatch(str(e["original_sha256"])) or e["original_sha256"] != asset["original_sha256"]:
            raise PackError(f"{aid}: original_sha256 does not match the manifest")
        if asset["type"] == "delta" and (not DELTA_VARIANT.fullmatch(str(asset.get("variant", ""))) or
                                         not isinstance(asset.get("sprite_index"), int) or
                                         (":remap:" in asset["variant"] and
                                          (not isinstance(asset.get("remap"), int) or
                                           not isinstance(asset.get("palette", {}).get("virtual"), int)))):
            raise PackError(f"{aid}: a delta entry must be a stored delta (delta:N, or delta:N:remap:R with its "
                            "remap and palette) of a sprite")
        img = e["image"]
        if img["scale"] not in SCALES:
            raise PackError(f"{aid}: scale must be one of {SCALES}")
        path = safe_path(root, img["path"])
        blob = path.read_bytes()
        if len(blob) > LIMITS["file"]:
            raise PackError(f"{aid}: image file too large")
        total += len(blob)
        if total > LIMITS["total"]:
            raise PackError("the pack's images exceed the total limit")
        if not HEX64.fullmatch(str(img["sha256"])) or sha(blob) != img["sha256"]:
            raise PackError(f"{aid}: image sha256 does not match the file")
        w, h, rgba = png_decode(blob)
        s = img["scale"]
        if (w, h) != (asset["width"] * s, asset["height"] * s):
            raise PackError(f"{aid}: image is {w}x{h}, expected {asset['width'] * s}x{asset['height'] * s}")
        _, _, orig = png_decode((Path(assets_dir) / asset["png"]).read_bytes())
        want = upscale(asset["width"], asset["height"], orig, s)
        if restyle and asset["type"] == "font":
            pass                                         # a new letter: its own coverage, any alpha
        elif any(rgba[i] not in (0, 255) or (rgba[i] == 0) != (want[i] == 0) for i in range(3, len(rgba), 4)):
            raise PackError(f"{aid}: alpha must be exactly the original coverage (0 or 255)")
        if asset["type"] in ("tile", "sprite", "font") and \
                (asset["variant"] == "default" or str(asset["variant"]).startswith("remap:")):
            accepted.append((style, asset, s, rgba, orig))
        elif asset["type"] == "delta":
            # The sprite with this one stored delta, in its default palette or a
            # remap: only the delta's pixels are taken from it, over the HD
            # sprite in that palette, for any combination the game composes
            # (gta2_hd.c checks the result).
            accepted.append((style, asset, s, rgba, orig))
        else:
            skipped.append(aid)
    if used_styles != set(pack_styles):
        raise PackError("source_manifest.styles must list exactly the styles used by the entries")
    return pack, styles, accepted, skipped


def compile_pack(pack_dir, assets_dir, out_dir):
    pack, styles, accepted, skipped = validate(pack_dir, assets_dir)
    out = Path(out_dir)
    (out / "images").mkdir(parents=True, exist_ok=True)
    # v2: a style is recognised by its palette index (PALX: in every style,
    # the frontend's too, and different in each; the sprite pages are shared
    # by the three cities); a sprite or glyph by its absolute SPRX index and
    # its variant (-1 default, else the remap number).
    lines = ["gta2-hd-compiled 3", f"pack {pack['pack']['id']} {pack['pack']['revision']}"]
    for name in sorted({style["name"] for style, *_ in accepted}):  # noqa: C401
        palx = next(c for c in styles[name]["chunks"] if c["type"] == "PALX")
        lines.append(f"style {name} {palx['size']} {palx['sha256']}")
    # v3: sprites and deltas also carry the original (x1 RGBA), against which
    # a composed car is checked before its HD picture is used.
    for n, (style, asset, scale, rgba, orig) in enumerate(accepted):
        rel = f"images/{n:05d}.rgba"
        (out / rel).write_bytes(rgba)
        if asset["type"] == "tile":
            lines.append(f"tile {style['name']} {asset['index']} {asset['width']} {asset['height']} {scale} "
                         f"{asset['indexed_sha256']} {rel}")
            continue
        org = f"images/{n:05d}.orig"
        (out / org).write_bytes(orig)
        if asset["type"] == "delta" and ":remap:" in asset["variant"]:
            # a remap's delta: its remap number and palette key (the virtual
            # palette, as the game's composition cache records it)
            lines.append(f"deltar {style['name']} {asset['sprite_index']} {asset['index']} {asset['remap']} "
                         f"{asset['palette']['virtual']} {asset['width']} {asset['height']} {scale} "
                         f"{asset['indexed_sha256']} {rel} {org}")
            continue
        if asset["type"] == "delta":
            lines.append(f"delta {style['name']} {asset['sprite_index']} {asset['index']} {asset['width']} "
                         f"{asset['height']} {scale} {asset['indexed_sha256']} {rel} {org}")
            continue
        variant = -1 if asset["variant"] == "default" else int(str(asset["variant"]).split(":")[1])
        # a restyled glyph: the host takes its alpha, not the original's coverage
        mark = " restyle" if pack["profile"] == RESTYLE_PROFILE and asset["type"] == "font" else ""
        lines.append(f"sprite {style['name']} {asset['sprite_index']} {variant} {asset['width']} "
                     f"{asset['height']} {scale} {asset['indexed_sha256']} {rel} {org}{mark}")
    (out / "index.txt").write_text("\n".join(lines) + "\n")
    return len(accepted), skipped


def make_pack(assets_dir, style_name, scale, out_dir, tint, limit, kinds=("tile",), remaps=False):
    _, styles, _ = load_manifest(assets_dir)
    style = styles[style_name]
    out = Path(out_dir)
    entries = []
    def wanted(a):
        remapped = ":remap:" in a["variant"] or a["variant"].startswith("remap:")
        return remaps if remapped else (a["variant"] == "default" or a["type"] == "delta")
    for asset in [a for a in style["assets"] if a["type"] in kinds and wanted(a)][:limit]:
        w, h, rgba = png_decode((Path(assets_dir) / asset["png"]).read_bytes())
        big = bytearray(upscale(w, h, rgba, scale))
        if tint:   # visibly not the original: a channel swap and a lighter checkerboard, alpha kept
            W = w * scale
            for i in range(0, len(big), 4):
                if big[i + 3]:
                    x, y = (i // 4) % W, (i // 4) // W
                    r, g, b = big[i], big[i + 1], big[i + 2]
                    big[i], big[i + 1], big[i + 2] = b, r, g
                    if (x // 4 + y // 4) % 2:
                        big[i:i + 3] = bytes(min(255, c + 40) for c in big[i:i + 3])
        rel = "textures/" + asset["id"].split("/", 2)[2] + ".png"
        blob = png_bytes(w * scale, h * scale, bytes(big))
        (out / rel).parent.mkdir(parents=True, exist_ok=True)
        (out / rel).write_bytes(blob)
        entries.append({"asset_id": asset["id"], "original_sha256": asset["original_sha256"],
                        "image": {"path": rel, "sha256": sha(blob), "scale": scale}})
    kind = "tint" if tint else "identity"
    pack = {"format": FORMAT, "format_version": 1, "profile": PROFILE,
            "pack": {"id": f"test.{kind}.{style_name}.x{scale}", "revision": 1,
                     "title": f"Test pack: {kind}, {style_name} {'/'.join(kinds)} x{scale}",
                     "author": "generated by tools/gta2_hd_pack.py from the user's own STY",
                     "license": "for local testing only; derived from the user's game files, not distributable"},
            "source_manifest": {"schema": "gta2-assets", "schema_version": 1,
                                "styles": [{"name": style_name, "source_sha256": style["source_sha256"]}]},
            "entries": entries}
    (out / "pack.json").write_text(json.dumps(pack, indent=2) + "\n")
    return len(entries)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("compile")
    c.add_argument("pack", type=Path)
    c.add_argument("--manifest", type=Path, required=True)
    c.add_argument("--out", type=Path, required=True)
    for name in ("make-identity", "make-tint"):
        m = sub.add_parser(name)
        m.add_argument("--manifest", type=Path, required=True)
        m.add_argument("--style", required=True)
        m.add_argument("--scale", type=int, choices=SCALES, default=2)
        m.add_argument("--limit", type=int, default=100000)
        m.add_argument("--kinds", default="tile", help="comma list of tile, sprite, font, delta")
        m.add_argument("--remaps", action="store_true",
                       help="also the manifest's exported remaps (sprites and their deltas)")
        m.add_argument("--out", type=Path, required=True)
    args = ap.parse_args(argv)
    try:
        if args.cmd == "compile":
            n, skipped = compile_pack(args.pack, args.manifest, args.out)
            print(f"compiled {n} images into {args.out}" + (f"; {len(skipped)} other entries stay original" if skipped else ""))
        else:
            n = make_pack(args.manifest, args.style, args.scale, args.out, args.cmd == "make-tint", args.limit,
                          tuple(k.strip() for k in args.kinds.split(",")), args.remaps)
            print(f"wrote {n} entries to {args.out}")
    except (PackError, OSError, json.JSONDecodeError, KeyError) as exc:
        print(f"rejected: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
