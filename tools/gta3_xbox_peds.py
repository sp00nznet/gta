#!/usr/bin/env python3
"""Convert the people of the user's own GTA III Xbox disc image into the cache
folder GTA2's 3D view draws them from (format v1: tools/gta3_xbox/cache.py,
the g3peds part).

    python3 tools/gta3_xbox_peds.py convert <iso> <outdir>
    python3 tools/gta3_xbox_peds.py fixture <outdir>

For the user's own copy of the game only: the disc image is read, never
changed, and the output goes to a local folder outside the repository
(build-macos/bin/gta3-peds/ is git-ignored). Standard library only.

What is read from the disc:
  data/default.ide    the "peds" section: id, model, txd, type, stat, anim
                      group, cars mask. Every ped that has a .dff in
                      models/gta3.img is converted, and "player" (the
                      player's model, group "player"); "null" and
                      special01..04 have no model and are listed as skipped.
  models/gta3.img     <model>.dff and <txd>.txd of each ped; player.dff
                      and player.txd.
  anim/ped.ifp        the clips named by config/gta3-ped-animgroups.txt for
                      the groups the converted peds use, then those listed in
                      tools/gta3_xbox/pedclips.txt (doors, seats, falls,
                      combat); a name the file lacks fails by name.

A ped's skeleton is its 16 HAnim frames in HAnim (depth first) order. The
skinned body is the atomic holding a Skin PLG: its vertices stay in the
atomic's frame space and carry the skin's bone ids mapped to skeleton
indices. The other atomics (head, hands) are rigid: each follows the
nearest bone above its frame, with the part-to-bone transform of the frames
between. Animation keys are conjugated once (ifp.to_view_convention).
"""
import argparse
import hashlib
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gta3_xbox import cache, ifp, img, rw, skin, txd, xdvdfs  # noqa: E402
from gta3_xbox_cars import Textures, mat_mul, read_dict, sha256_file, vertex_normals  # noqa: E402

PROG = "gta3_xbox_peds"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GROUPS_FILE = os.path.join(ROOT, "config", "gta3-ped-animgroups.txt")
PEDCLIPS_FILE = os.path.join(ROOT, "tools", "gta3_xbox", "pedclips.txt")
CACHE_FILE = re.compile(r"^(index\.txt|textures\.bin|anims\.bin|[^/]+\.g3p)$")
SLOTS = ("walk", "run", "sprint", "idle")


class Skip(Exception):
    """A ped that is not converted, with the reason."""


# -- the text files -----------------------------------------------------------

def parse_peds(text, name="default.ide"):
    """The peds section of default.ide: dicts with id, model, txd, group."""
    section, out = None, []
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if "," not in line:
            section = None if line.lower() == "end" else line.lower()
            continue
        if section != "peds":
            continue
        f = [x.strip() for x in line.split(",")]
        try:
            if len(f) < 6:
                raise ValueError("%d fields" % len(f))
            out.append({"id": int(f[0]), "model": f[1], "txd": f[2], "group": f[5].lower()})
        except ValueError as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
    return out


def read_animgroups(text, name="gta3-ped-animgroups.txt"):
    """{group: {slot: anim name}}."""
    out = {}
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        words = line.split()
        try:
            slots = dict(w.split("=", 1) for w in words[1:])
            if sorted(slots) != sorted(SLOTS) or not all(slots.values()) or words[0] in out:
                raise ValueError("wants each of %s once, a group once" % ", ".join(SLOTS))
        except ValueError as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
        out[words[0].lower()] = slots
    return out


def read_pedclips(text, name="pedclips.txt"):
    """The extra clip names, in file order: one a line, `#` comments, no
    repeats (case-insensitive)."""
    out, seen = [], set()
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if len(line.split()) != 1:
            raise ValueError("%s line %d: %r: one clip name a line" % (name, n, raw.strip()))
        if line.lower() in seen:
            raise ValueError("%s line %d: %r: a clip named twice" % (name, n, raw.strip()))
        seen.add(line.lower())
        out.append(line)
    return out


def wanted_clips(groups, used_groups, extra):
    """The clips to convert: the used groups' SLOTS clips in order, then the
    extra ones in order, each once (case-insensitive)."""
    out, seen = [], set()
    for g in list(used_groups):
        for slot in SLOTS:
            n = groups[g][slot]
            if n.lower() not in seen:
                seen.add(n.lower())
                out.append(n)
    for n in extra:
        if n.lower() not in seen:
            seen.add(n.lower())
            out.append(n)
    return out


# -- geometry -----------------------------------------------------------------

def flat(m):
    return tuple(x for row in m for x in row)


def ped_model(clump, ped, dicts, textures):
    """The cache.PedModel of a ped clump."""
    nodes = None
    for f in clump.frames:
        if f.hanim:
            n = skin.read_hanim(f.hanim)
            if n:
                nodes = n
                break
    if not nodes:
        raise Skip("no HAnim skeleton")
    if len(nodes) > cache.MAX_BONES:
        raise ValueError("%s: %d bones, at most %d" % (ped["model"], len(nodes), cache.MAX_BONES))
    frame_of = {}                                # node id -> frame index
    for i, f in enumerate(clump.frames):
        if f.hanim:
            frame_of[skin.hanim_node_id(f.hanim)] = i
    bone_of = {}                                 # frame index -> skeleton index
    for k, (node_id, _, _) in enumerate(nodes):
        if node_id not in frame_of:
            raise ValueError("%s: HAnim node %d has no frame" % (ped["model"], node_id))
        bone_of[frame_of[node_id]] = k
    skel_of_id = {node_id: k for k, (node_id, _, _) in enumerate(nodes)}

    skinned = [a for a in clump.atomics if a.geometry.skin]
    if len(skinned) != 1:
        raise ValueError("%s: %d skinned atomics, one wanted" % (ped["model"], len(skinned)))
    body_atomic = skinned[0]
    sk = skin.read_skin(body_atomic.geometry.skin, len(body_atomic.geometry.positions))

    bones = []
    for k, (node_id, _, _) in enumerate(nodes):
        fi = frame_of[node_id]
        f = clump.frames[fi]
        parent = bone_of.get(f.parent, -1)
        if parent >= k:
            raise ValueError("%s: bone %s comes before its parent" % (ped["model"], f.name))
        if node_id not in sk.inv_bind:
            raise ValueError("%s: no inverse bind for bone id %d" % (ped["model"], node_id))
        bones.append(cache.Bone(f.name, parent, flat(f.matrix), flat(sk.inv_bind[node_id])))

    parts = []
    lo, hi = [float("inf")] * 3, [float("-inf")] * 3

    def extend(p):
        for k in range(3):
            lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])

    body = make_part(clump.frames[body_atomic.frame].name, -1, flat(((1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 1, 0))),
                     body_atomic.geometry, dicts, textures, ped["model"], skin_of=(sk, skel_of_id))
    parts.append(body)
    for v in body.vertices:
        extend(v[:3])
    for a in clump.atomics:
        if a is body_atomic:
            continue
        # the bone above this atomic's frame, and the frames between
        chain, fi = [], a.frame
        while fi >= 0 and fi not in bone_of:
            chain.append(fi)
            fi = clump.frames[fi].parent
        if fi < 0:
            raise ValueError("%s: atomic %s hangs under no bone" % (ped["model"], clump.frames[a.frame].name))
        m = ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0))
        for c in reversed(chain):
            m = mat_mul(m, clump.frames[c].matrix)
        part = make_part(clump.frames[a.frame].name, bone_of[fi], flat(m), a.geometry, dicts, textures,
                         ped["model"], rigid_bone=bone_of[fi])
        parts.append(part)
        # bind pose, model space: bone world * m * vertex
        world = bind_world(clump, bone_of, fi)
        full = mat_mul(world, m)
        for v in part.vertices:
            extend(tuple(sum(full[r][c] * v[c] for c in range(3)) + full[r][3] for r in range(3)))
    # the body's bind pose is its vertices through the atomic's frame
    return cache.PedModel(tuple(lo), tuple(hi), bones, parts)


def bind_world(clump, bone_of, frame):
    """A bone frame's transform into the skeleton root's parent space (the
    clump root frame is left out: the game puts the ped's matrix there)."""
    chain = []
    while frame >= 0 and frame in bone_of:
        chain.append(frame)
        frame = clump.frames[frame].parent
    m = ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0))
    for c in reversed(chain):
        m = mat_mul(m, clump.frames[c].matrix)
    return m


def make_part(name, bone, matrix, g, dicts, textures, model, skin_of=None, rigid_bone=0):
    normals = g.normals or vertex_normals(g)
    uvs = g.uvs or [(0.0, 0.0)] * len(g.positions)
    prelight = g.prelight or [(0, 0, 0, 255)] * len(g.positions)
    verts = []
    for i, (p, n, uv, c) in enumerate(zip(g.positions, normals, uvs, prelight)):
        if skin_of:
            sk, skel_of_id = skin_of
            w, ids = list(sk.weights[i]), list(sk.bone_ids[i])
            if sum(w) != 255:                    # the weights must add to 255: the rest goes to the largest
                w[w.index(max(w))] += 255 - sum(w)
            b = [skel_of_id[x] if wi else 0 for x, wi in zip(ids, w)]
        else:
            w, b = [255, 0, 0, 0], [rigid_bone, 0, 0, 0]
        verts.append(tuple(p) + tuple(n) + tuple(uv) + tuple(c) + tuple(w) + tuple(b))
    indices, subs = [], []
    for mi, mat in enumerate(g.materials):
        tris = [t for t, m in zip(g.triangles, g.tri_materials) if m == mi]
        if not tris:
            continue
        tex = textures.index(mat.texture, dicts, model) if mat.texture else cache.NO_TEXTURE
        subs.append(cache.SubMesh(len(indices), 3 * len(tris), tex, 0, 0, tuple(mat.rgba)))
        for t in tris:
            indices += t
    return cache.PedPart(name, bone, matrix, verts, indices, subs)


def convert_anims(anims, wanted, bone_names):
    """cache.PedAnims for the wanted names (case-insensitive), in the order given."""
    by_name = {a.name.lower(): a for a in anims}
    out = []
    for n in wanted:
        a = by_name.get(n.lower())
        if a is None:
            raise ValueError("ped.ifp has no animation %s" % n)
        tracks = []
        for t in a.tracks:
            if t.bone.lower() not in bone_names:
                raise ValueError("animation %s: bone %s is not one of the skeleton's" % (a.name, t.bone))
            trans = any(k[2] is not None for k in t.keys)
            keys = [(k[0], ifp.to_view_convention(k[1]), (tuple(k[2]) if k[2] is not None else (0.0, 0.0, 0.0))
                     if trans else None) for k in t.keys]
            tracks.append(cache.PedTrack(t.bone, trans, keys))
        out.append(cache.PedAnim(a.name, a.duration, tracks))
    return out


# -- the conversion -----------------------------------------------------------

def convert_into(iso, folder):
    """Writes the cache into the empty folder; returns the summary lines."""
    groups = read_animgroups(open(GROUPS_FILE, encoding="latin-1").read())
    with xdvdfs.Disc(iso) as disc:
        sha = sha256_file(iso)
        peds = parse_peds(disc.read("data/default.ide").decode("latin-1"))
        peds = [p for p in peds if p["model"].lower() != "player"]
        peds.append({"id": -1, "model": "player", "txd": "player", "group": "player"})
        arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
        in_arc = {n.lower() for n in arc.names()}

        def entry(name):
            return img.unpack_xbox(arc.read(name), name)

        writer = cache.TextureWriter(os.path.join(folder, "textures.bin"))
        try:
            textures = Textures(writer)
            done, skipped, used_groups, bone_names = [], [], [], set()
            for ped in peds:
                m = ped["model"]
                try:
                    if m.lower() == "null" or re.match(r"special\d+$", m.lower()):
                        raise Skip("no model on the disc")
                    for f in (m + ".dff", ped["txd"] + ".txd"):
                        if f.lower() not in in_arc:
                            raise Skip("no %s in gta3.img" % f)
                    if ped["group"] not in groups:
                        raise ValueError("default.ide: ped %s's anim group %r is not in %s"
                                         % (m, ped["group"], os.path.basename(GROUPS_FILE)))
                    own = read_dict(entry(ped["txd"] + ".txd"), ped["txd"] + ".txd")
                    clump = rw.read_clump(entry(m + ".dff"), m + ".dff")
                    model = ped_model(clump, ped, (own,), textures)
                except Skip as s:
                    skipped.append("%s (%s)" % (m, s))
                    continue
                f = m.lower() + ".g3p"
                cache.write_ped(os.path.join(folder, f), model)
                done.append((m, f, ped["group"]))
                bone_names.update(b.name.lower() for b in model.bones)
                if ped["group"] not in used_groups:
                    used_groups.append(ped["group"])
        finally:
            writer.close()
        extra = read_pedclips(open(PEDCLIPS_FILE, encoding="latin-1").read())
        wanted = wanted_clips(groups, used_groups, extra)
        anims = convert_anims(ifp.read_anpk(disc.read("anim/ped.ifp")), wanted, bone_names)
        cache.write_anims(os.path.join(folder, "anims.bin"), anims)
        cache.write_peds_index(os.path.join(folder, "index.txt"), sha, done)

    lines = ["converted %d peds, %d anims, %d textures; skipped: %s"
             % (len(done), len(anims), writer.count, ", ".join(skipped) or "none"),
             "clips: %d (groups %d, pedclips.txt %d)" % (len(anims), len(used_groups), len(extra))]
    if textures.missing:
        by_model = {}
        for model, name in textures.missing:
            by_model.setdefault(model, []).append(name)
        lines.append("textures not found (drawn untextured): "
                     + "; ".join("%s: %s" % (k, ", ".join(v)) for k, v in by_model.items()))
    return lines


def write_atomically(outdir, fill):
    """cache.write_atomically for this tool's cache folder."""
    return cache.write_atomically(outdir, fill, CACHE_FILE, "peds")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="gta3_xbox_peds.py",
                                 description="Convert the people of your own GTA III Xbox disc image for GTA2's 3D view.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert", help="convert the disc image's peds into a cache folder")
    c.add_argument("iso")
    c.add_argument("outdir")
    f = sub.add_parser("fixture", help="write a tiny synthetic cache (no disc needed), for tests")
    f.add_argument("outdir")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "convert":
            lines = write_atomically(args.outdir, lambda folder: convert_into(args.iso, folder))
        else:
            write_atomically(args.outdir, lambda folder: cache.peds_write(folder, cache.peds_fixture()))
            lines = ["wrote the synthetic fixture cache to %s" % args.outdir]
    except (ValueError, OSError) as e:
        print("%s: %s" % (PROG, str(e).replace("\n", " ")), file=sys.stderr)
        return 2
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
