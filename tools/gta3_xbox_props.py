#!/usr/bin/env python3
"""Convert the street props of the user's own GTA III Xbox disc image into the
cache folder GTA2's 3D view draws them from (format v1: tools/gta3_xbox/cache.py,
the g3props part).

    python3 tools/gta3_xbox_props.py convert <iso> <outdir>
    python3 tools/gta3_xbox_props.py fixture <outdir>

For the user's own copy of the game only: the disc image is read, never
changed, and the output goes to a local folder outside the repository
(build-macos/bin/gta3-props/ is git-ignored). Standard library only.

What is read from the disc:
  data/gta3.dat      the IDE files it loads, and data/default.ide
  the IDEs           objs/tobj lines (model, txd, draw distances) and the
                     2dfx light entries of each prop
  models/gta3.img    <model>.dff and <txd>.txd of each prop in
                     tools/gta3_xbox/propnames.txt
  models/generic.txd the shared textures, searched after the prop's own TXD
  models/Generic/weapons.dff, models/misc.txd
                     the weapons (default.ide's objs colt45, uzi, rocket ...),
                     which have no .dff of their own in gta3.img: the atomic
                     "<name>_l0" of weapons.dff, its textures from generic.txd,
                     then misc.txd (where the disc keeps colt_all ...), as
                     tools/gta3_xbox_cars.py takes them for the hands

Each atomic is drawn in its own geometry space (the frame chain is ignored:
the IDE's light positions are in that space). The damaged atomic is the first
whose IDE distance is not greater than the one before it; a far LOD between
is dropped. The prelight is kept as is, a second UV set is ignored, and every
sub-mesh has envmap 0 (props are not env-mapped, whatever their specular).
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gta3_xbox import cache, ide, img, rw, xdvdfs  # noqa: E402
from gta3_xbox_cars import MISC_TXD, WEAPONS_DFF, Textures, read_dict, sha256_file  # noqa: E402

PROG = "gta3_xbox_props"
NAMES_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gta3_xbox", "propnames.txt")
CACHE_FILE = re.compile(r"^(index\.txt|textures\.bin|[^/]+\.g3o)$")
SUFFIX = re.compile(r"_l(\d+)$", re.I)


class Skip(Exception):
    """A prop that is not converted, with the reason."""


def read_names(text):
    return [l.split("#", 1)[0].strip().lower() for l in text.splitlines() if l.split("#", 1)[0].strip()]


# -- geometry -----------------------------------------------------------------

def atomic_index(clump, atomics):
    """{IDE distance index: atomic}: by the frame name's _L<N> suffix, else
    by order (a model without suffix is index 0)."""
    out = {}
    for k, a in enumerate(atomics):
        m = SUFFIX.search(clump.frames[a.frame].name)
        out.setdefault(int(m.group(1)) if m else k, a)
    return out


def make_atomic(role, g, dicts, textures, model):
    uvs = g.uvs or [(0.0, 0.0)] * len(g.positions)
    # No prelight on the disc (the weapons, the mine): black, which the C reader takes as "none" (g3o_atomic_prelit)
    # and lights such a model by the card it replaces, not by the cars' rule on black.
    prelight = g.prelight or [(0, 0, 0, 255)] * len(g.positions)
    verts = [tuple(p) + tuple(uv) + tuple(c) for p, uv, c in zip(g.positions, uvs, prelight)]
    indices, subs = [], []
    for mi, mat in enumerate(g.materials):
        tris = [t for t, m in zip(g.triangles, g.tri_materials) if m == mi]
        if not tris:
            continue
        tex = textures.index(mat.texture, dicts, model) if mat.texture else cache.NO_TEXTURE
        subs.append(cache.SubMesh(len(indices), 3 * len(tris), tex, 0, 0, tuple(mat.rgba)))
        for t in tris:
            indices += t
    return cache.PropAtomic(role, verts, indices, subs)


def prop_model(clump, obj, lights, dicts, textures):
    """The cache.PropModel of a prop clump."""
    by_index = atomic_index(clump, [a for a in clump.atomics if a.geometry.positions and a.geometry.triangles])
    atomics = [(role, by_index[i]) for i, role in ide.atomic_roles(obj.dists) if i in by_index]
    whole = [a for r, a in atomics if r == 0]
    if not whole:                    # a damaged atomic alone: the C loader refuses it, and with it the whole cache
        raise Skip("no atomic for IDE distance index 0")
    out = [make_atomic(role, a.geometry, dicts, textures, obj.model) for role, a in atomics]
    pos = whole[0].geometry.positions
    lo = tuple(min(p[k] for p in pos) for k in range(3))
    hi = tuple(max(p[k] for p in pos) for k in range(3))
    return cache.PropModel(lo, hi, [cache.PropLight(l.pos, l.rgba, l.corona_size, l.range, l.flash) for l in lights],
                           out)


# -- where a name's model is ---------------------------------------------------

def source_of(name, by_name, in_arc, weapon_atoms):
    """("img", obj): <model>.dff and <txd>.txd in gta3.img; ("weapon", obj): no
    .dff of its own, but an atomic "<name>_l0" in weapons.dff (weapon_atoms:
    those atomics' frame names, lower case). Skip, with the reason, when
    neither: a name the disc lacks is reported by the summary line."""
    obj = by_name.get(name)
    if obj is None:
        raise Skip("not in the loaded IDE files")
    if (obj.model + ".dff").lower() in in_arc:
        if (obj.txd + ".txd").lower() not in in_arc:
            raise Skip("no %s.txd in gta3.img" % obj.txd)
        return "img", obj
    if (obj.model + "_l0").lower() in weapon_atoms:
        return "weapon", obj
    raise Skip("no %s.dff in gta3.img and no %s_l0 in weapons.dff" % (obj.model, obj.model))


def weapon_atomic(clump, name):
    """The one atomic of weapons.dff named "<name>_l0" (any case). None or
    several: a Skip with the count, reported by the summary line (one odd
    entry does not stop the conversion)."""
    want = (name + "_l0").lower()
    atoms = [a for a in clump.atomics if clump.frames[a.frame].name.lower() == want]
    if len(atoms) != 1:
        raise Skip("weapons.dff has %d atomics named %s_l0" % (len(atoms), name))
    return atoms[0]


def weapon_prop(atomic, obj, dicts, textures):
    """The cache.PropModel of a weapon: its one atomic, whole, no lights."""
    g = atomic.geometry
    if not (g.positions and g.triangles):
        raise Skip("weapons.dff: %s_l0 has no geometry" % obj.model)
    lo = tuple(min(p[k] for p in g.positions) for k in range(3))
    hi = tuple(max(p[k] for p in g.positions) for k in range(3))
    return cache.PropModel(lo, hi, [], [make_atomic(0, g, dicts, textures, obj.model)])


# -- the conversion -----------------------------------------------------------

def convert_into(iso, folder):
    """Writes the cache into the empty folder; returns the summary lines."""
    names = read_names(open(NAMES_FILE, encoding="latin-1").read())
    with xdvdfs.Disc(iso) as disc:
        sha = sha256_file(iso)
        on_disc = {p.lower(): p for p, _ in disc.list()}
        dat = disc.read("data/gta3.dat").decode("latin-1")
        files = ["data/default.ide"] + [l.split()[1].replace("\\", "/") for l in dat.splitlines()
                                        if l.strip().upper().startswith("IDE ")]
        objs, lights = {}, {}
        for f in files:
            if f.lower() not in on_disc:
                raise ValueError("gta3.dat names %s, which is not on the disc" % f)
            o, l = ide.parse_ide(disc.read(on_disc[f.lower()]).decode("latin-1"), f)
            objs.update(o)
            for k, v in l.items():
                lights.setdefault(k, []).extend(v)
        by_name = {}
        for o in objs.values():
            by_name.setdefault(o.model.lower(), o)
        arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
        in_arc = {n.lower() for n in arc.names()}
        generic = {}
        if "models/generic.txd" in on_disc:
            generic = read_dict(disc.read("models/generic.txd"), "generic.txd")
        wclump, weapon_atoms, misc = None, set(), {}
        if WEAPONS_DFF.lower() in on_disc:
            wclump = rw.read_clump(disc.read(on_disc[WEAPONS_DFF.lower()]), "weapons.dff")
            weapon_atoms = {wclump.frames[a.frame].name.lower() for a in wclump.atomics}
            if MISC_TXD.lower() in on_disc:
                misc = read_dict(disc.read(on_disc[MISC_TXD.lower()]), "misc.txd")

        def entry(name):
            return img.unpack_xbox(arc.read(name), name)

        writer = cache.TextureWriter(os.path.join(folder, "textures.bin"))
        try:
            textures = Textures(writer)
            done, skipped, nlights = [], [], 0
            for n in names:
                try:
                    where, obj = source_of(n, by_name, in_arc, weapon_atoms)
                    if where == "weapon":
                        model = weapon_prop(weapon_atomic(wclump, obj.model), obj, (generic, misc), textures)
                    else:
                        own = read_dict(entry(obj.txd + ".txd"), obj.txd + ".txd")
                        clump = rw.read_clump(entry(obj.model + ".dff"), obj.model + ".dff")
                        model = prop_model(clump, obj, lights.get(obj.id, []), (own, generic), textures)
                except Skip as s:
                    skipped.append("%s (%s)" % (n, s))
                    continue
                f = n + ".g3o"
                cache.write_prop(os.path.join(folder, f), model)
                done.append((n, f))
                nlights += len(model.lights)
        finally:
            writer.close()
        cache.write_props_index(os.path.join(folder, "index.txt"), sha, done)

    lines = ["converted %d props, %d lights, %d textures; skipped: %s"
             % (len(done), nlights, writer.count, ", ".join(skipped) or "none")]
    if textures.missing:
        by_model = {}
        for model, name in textures.missing:
            by_model.setdefault(model, []).append(name)
        lines.append("textures not found (drawn untextured): "
                     + "; ".join("%s: %s" % (k, ", ".join(v)) for k, v in by_model.items()))
    return lines


def write_atomically(outdir, fill):
    """cache.write_atomically for this tool's cache folder."""
    return cache.write_atomically(outdir, fill, CACHE_FILE, "props")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="gta3_xbox_props.py",
                                 description="Convert the street props of your own GTA III Xbox disc image for GTA2's 3D view.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert", help="convert the disc image's props into a cache folder")
    c.add_argument("iso")
    c.add_argument("outdir")
    f = sub.add_parser("fixture", help="write a tiny synthetic cache (no disc needed), for tests")
    f.add_argument("outdir")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "convert":
            lines = write_atomically(args.outdir, lambda folder: convert_into(args.iso, folder))
        else:
            write_atomically(args.outdir, lambda folder: cache.props_write(folder, cache.props_fixture()))
            lines = ["wrote the synthetic fixture cache to %s" % args.outdir]
    except (ValueError, OSError) as e:
        print("%s: %s" % (PROG, str(e).replace("\n", " ")), file=sys.stderr)
        return 2
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
