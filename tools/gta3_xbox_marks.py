#!/usr/bin/env python3
"""Convert the mission arrow, the zone cylinder and the radar's textures of the
user's own GTA III Xbox disc image into the cache folder GTA2's 3D view draws
them from (format v1: tools/gta3_xbox/cache.py, the g3marks part).

    python3 tools/gta3_xbox_marks.py convert <iso> <outdir>
    python3 tools/gta3_xbox_marks.py fixture <outdir>

For the user's own copy of the game only: the disc image is read, never
changed, and the output goes to a local folder outside the repository
(build-macos/bin/gta3-marks/ is git-ignored). Standard library only.

What is read from the disc:
  models/Generic/arrow.DFF       the mission arrow: unwelded, each triangle
                                 with its own face normal (the arrow is
                                 flat-shaded), the frame chain applied
  models/Generic/zonecylb.DFF    the zone cylinder: vertices, uvs and
                                 normals as stored, the frame chain applied
  models/particle.txd            zonewhite64, the cylinder's texture
  models/hud.txd                 radardisc, radar_centre and radar_north

A model or texture the disc lacks is left out and named in the summary; each
runtime piece needs only its own parts.
"""
import argparse
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gta3_xbox import cache, rw, xdvdfs  # noqa: E402
from gta3_xbox_cars import Textures, read_dict, sha256_file, model_matrices, vertex_normals  # noqa: E402

PROG = "gta3_xbox_marks"
CACHE_FILE = re.compile(r"^(index\.txt|textures\.bin|[^/]+\.g3m)$")
MODELS = (("arrow", "models/generic/arrow.dff"), ("zonecylb", "models/generic/zonecylb.dff"))
TEXTURES = (("models/particle.txd", ("zonewhite64",)),
            ("models/hud.txd", ("radardisc", "radar_centre", "radar_north")))


def face_normal(a, b, c):
    """The unit normal of the triangle a, b, c by its winding ((b - a) x (c - a)), +z for a degenerate one."""
    u = [b[k] - a[k] for k in range(3)]
    v = [c[k] - a[k] for k in range(3)]
    n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
    length = math.sqrt(sum(x * x for x in n))
    return tuple(x / length for x in n) if length > 0 else (0.0, 0.0, 1.0)


def flat_part(name, matrix, g):
    """One part of g's triangles, unwelded: three vertices a triangle, each
    with its face's normal, uv 0 and prelight 0, 0, 0, 255. One sub-mesh, no
    texture, the first material's colour."""
    verts, indices = [], []
    for tri in g.triangles:
        n = face_normal(*(g.positions[i] for i in tri))
        for i in tri:
            indices.append(len(verts))
            verts.append(tuple(g.positions[i]) + n + (0.0, 0.0, 0, 0, 0, 255))
    sub = cache.SubMesh(0, len(indices), cache.NO_TEXTURE, 0, 0, tuple(g.materials[0].rgba))
    return cache.Part(name, tuple(x for row in matrix for x in row), verts, indices, [sub])


def textured_part(name, matrix, g, dicts, textures):
    """One part with g's vertices, uvs and normals (computed when it has none)
    and the first material's texture and colour."""
    normals = g.normals or vertex_normals(g)
    uvs = g.uvs or [(0.0, 0.0)] * len(g.positions)
    prelight = g.prelight or [(0, 0, 0, 255)] * len(g.positions)
    verts = [tuple(p) + tuple(n) + tuple(uv) + tuple(c) for p, n, uv, c in zip(g.positions, normals, uvs, prelight)]
    mat = g.materials[0]
    tex = textures.index(mat.texture, dicts, name) if mat.texture else cache.NO_TEXTURE
    indices = [i for t in g.triangles for i in t]
    sub = cache.SubMesh(0, len(indices), tex, 0, 0, tuple(mat.rgba))
    return cache.Part(name, tuple(x for row in matrix for x in row), verts, indices, [sub])


def mark_model(name, clump, dicts, textures):
    """The cache.Model of a marks clump (one atomic) and its triangle count."""
    atomics = [a for a in clump.atomics if a.geometry.positions and a.geometry.triangles]
    if len(atomics) != 1:
        raise ValueError("%s.DFF: %d atomics with triangles, one wanted" % (name, len(atomics)))
    a = atomics[0]
    if not a.geometry.materials:
        raise ValueError("%s.DFF: no material" % name)
    matrix = model_matrices(clump, name)[a.frame]
    make = flat_part if name == "arrow" else lambda n, m, g: textured_part(n, m, g, dicts, textures)
    part = make(name, matrix, a.geometry)
    lo = tuple(min(v[k] for v in _world(part)) for k in range(3))
    hi = tuple(max(v[k] for v in _world(part)) for k in range(3))
    return cache.Model(lo, hi, [], "", 1.0, [], [part]), len(a.geometry.triangles)


def _world(part):
    m = part.matrix
    for v in part.vertices:
        yield tuple(m[4 * r] * v[0] + m[4 * r + 1] * v[1] + m[4 * r + 2] * v[2] + m[4 * r + 3] for r in range(3))


def convert_into(iso, folder):
    """Writes the cache into the empty folder; returns the summary lines."""
    with xdvdfs.Disc(iso) as disc:
        sha = sha256_file(iso)
        on_disc = {p.lower(): p for p, _ in disc.list()}
        dicts = {}
        for path, _ in TEXTURES:
            if path in on_disc:
                dicts[path] = read_dict(disc.read(on_disc[path]), path)
        writer = cache.TextureWriter(os.path.join(folder, "textures.bin"))
        try:
            textures = Textures(writer)
            found = []                              # (name, from which txd), in file order
            for path, names in TEXTURES:
                for n in names:
                    t = dicts.get(path, {}).get(n)
                    if t is not None:
                        textures.index(n, (dicts[path],), path)
                        found.append((n, path.rsplit("/", 1)[1]))
            done, tris, missing = [], {}, []
            particle = dicts.get("models/particle.txd", {})
            for name, path in MODELS:
                if path not in on_disc:
                    missing.append(name)
                    continue
                clump = rw.read_clump(disc.read(on_disc[path]), name + ".DFF")
                model, tris[name] = mark_model(name, clump, (particle,), textures)
                cache.write_model(os.path.join(folder, name + ".g3m"), model, cache.VERSION)
                done.append((name, name + ".g3m"))
        finally:
            writer.close()
        cache.write_marks_index(os.path.join(folder, "index.txt"), sha, done)
    have = {n for n, _ in found}
    missing += [n for _, names in TEXTURES for n in names if n not in have]
    by_txd = {}
    for n, f in found:
        by_txd.setdefault(f, []).append(n)
    return ["converted: " + (", ".join("%s (%d triangles)" % (n, tris[n]) for n, _ in done) or "none"),
            "textures: " + ("; ".join("%s from %s" % (", ".join(v), k) for k, v in by_txd.items()) or "none"),
            "missing: " + (", ".join(missing) or "none")]


def write_atomically(outdir, fill):
    """cache.write_atomically for this tool's cache folder."""
    return cache.write_atomically(outdir, fill, CACHE_FILE, "marks")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="gta3_xbox_marks.py",
                                 description="Convert the markers and radar of your own GTA III Xbox disc image for GTA2's 3D view.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert", help="convert the disc image's markers and radar textures into a cache folder")
    c.add_argument("iso")
    c.add_argument("outdir")
    f = sub.add_parser("fixture", help="write a tiny synthetic cache (no disc needed), for tests")
    f.add_argument("outdir")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "convert":
            lines = write_atomically(args.outdir, lambda folder: convert_into(args.iso, folder))
        else:
            write_atomically(args.outdir, lambda folder: cache.marks_write(folder, cache.marks_fixture()))
            lines = ["wrote the synthetic fixture cache to %s" % args.outdir]
    except (ValueError, OSError) as e:
        print("%s: %s" % (PROG, str(e).replace("\n", " ")), file=sys.stderr)
        return 2
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
