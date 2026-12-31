"""The skinning of a GTA III ped on the Xbox: the Skin PLG (0x116) of its
body geometry and the HAnim PLG (0x11E) of its frames.

Written from the public descriptions (GTAMods wiki "RenderWare binary
stream file": Skin PLG, HAnim PLG; librw's notes on both, MIT) and from
the user's own disc (GTA III, Xbox, Australia), where every one of the 80
skinned models fits the layout below. No game data is held here.

Skin PLG, the Struct's body (rw.Geometry.skin), little-endian:
    +0     u32 platform, 5 (Xbox)
    +4     u32 bones (16)
    +8     u32[256] used index -> bone id (the first "used" entries count)
    +1032  u32[256] bone id -> used index
    +2056  u32 used bones; u32 max weights (2..4); u32 (unknown);
           u32 stride (3 * max weights)
    +2072  per vertex: u8 weight[max weights], u16 index[max weights]; a
           weight is 0..255 (they add to 255), an index is 3 * a used index
    then   bones x 64 bytes, the inverse bind matrices indexed by bone id
           (RW 4x4: the rows right, up, at, pos, each with a pad word)
    then   12 bytes unused.
The vertices are in the geometry's native order.

HAnim PLG (rw.Frame.hanim): u32 version (0x100), u32 node id of this frame,
u32 node count; when the count is not 0: u32 flags, u32 key frame size, then
count x { u32 node id, u32 node index, u32 flags } (flags 2 push, 1 pop in
the depth first walk of the skeleton). Only the skeleton's root frame holds
nodes; the other bone frames hold their id and a count of 0.
"""

import struct
from dataclasses import dataclass

__all__ = ["read_skin", "read_hanim", "hanim_node_id", "Skin"]

SKIN_TABLE = 256
SKIN_HEAD = 8 + 2 * 4 * SKIN_TABLE + 16        # up to the first vertex
SKIN_TAIL = 12
XBOX_PLATFORM = 5


@dataclass
class Skin:
    bone_ids: list                  # per vertex 4 bone ids (skeleton node ids), 0 for an unused slot
    weights: list                   # per vertex 4 weights, 0 for an unused slot; sum <= 255
    inv_bind: dict                  # bone id -> 3 rows x 4 (right, up, at, pos as columns), as rw.Frame.matrix


def read_skin(body, nverts):
    """The Skin PLG Struct body of a geometry of nverts vertices."""
    if len(body) < SKIN_HEAD:
        raise ValueError("skin: %d bytes, less than the %d of its header" % (len(body), SKIN_HEAD))
    platform, n_bones = struct.unpack_from("<II", body, 0)
    if platform != XBOX_PLATFORM:
        raise ValueError("skin: platform %d, not the Xbox" % platform)
    used = struct.unpack_from("<%dI" % SKIN_TABLE, body, 8)
    n_used, max_w, _, stride = struct.unpack_from("<IIII", body, SKIN_HEAD - 16)
    if not 1 <= max_w <= 4 or stride != 3 * max_w or not 0 < n_used <= min(n_bones, SKIN_TABLE):
        raise ValueError("skin: %d used bones, %d weights, stride %d not understood" % (n_used, max_w, stride))
    mats = SKIN_HEAD + nverts * stride
    if mats + 64 * n_bones + SKIN_TAIL != len(body):
        raise ValueError("skin: %d vertices of %d bytes and %d bones make %d bytes, the body has %d"
                         % (nverts, stride, n_bones, mats + 64 * n_bones + SKIN_TAIL, len(body)))
    ids, weights = [], []
    for v in range(nverts):
        at = SKIN_HEAD + v * stride
        w = struct.unpack_from("<%dB" % max_w, body, at)
        ix = struct.unpack_from("<%dH" % max_w, body, at + max_w)
        if sum(w) > 255 or any(i % 3 or i // 3 >= n_used for i in ix):
            raise ValueError("skin: vertex %d at %d has weights %s, indices %s" % (v, at, w, ix))
        ids.append(tuple(used[i // 3] for i in ix) + (0,) * (4 - max_w))
        weights.append(tuple(w) + (0,) * (4 - max_w))
    if any(b >= n_bones for row in ids for b in row):
        raise ValueError("skin: a vertex names a bone beyond the %d bones" % n_bones)
    inv = {}
    for b in range(n_bones):
        m = struct.unpack_from("<16f", body, mats + 64 * b)
        inv[b] = tuple((m[r], m[4 + r], m[8 + r], m[12 + r]) for r in range(3))
    return Skin(ids, weights, inv)


def read_hanim(body):
    """The nodes (node id, node index, flags) of a frame's HAnim PLG body;
    [] for a bone frame that does not hold the hierarchy."""
    if len(body) < 12:
        raise ValueError("hanim: %d bytes" % len(body))
    _, _, count = struct.unpack_from("<III", body, 0)
    if count == 0:
        return []
    if len(body) != 20 + 12 * count:
        raise ValueError("hanim: %d nodes need %d bytes, the body has %d" % (count, 20 + 12 * count, len(body)))
    return [struct.unpack_from("<III", body, 20 + 12 * i) for i in range(count)]


def hanim_node_id(body):
    """The node id (the bone id of the skin) of the frame holding this HAnim PLG body."""
    if len(body) < 12:
        raise ValueError("hanim: %d bytes" % len(body))
    return struct.unpack_from("<I", body, 4)[0]
