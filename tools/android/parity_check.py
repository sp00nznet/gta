#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md), stage 2: the parity judge, run on the Mac.

    python3 -I tools/android/parity_check.py A B [--share 0.95] [--level 16] [--exact] [--report-only]
                                             [--expect-shots 30,100,...]
        A and B are session folders in the layout tools/compare_gta2_replay.py
        reads: ticks.log (a line per world tick) and presented/tickNNNNN.ppm
        (the frame shown at a listed tick). tools/android/scenario.sh writes
        them on the tablet's side, tools/audit_gta2_macos.py on the Mac's.

    python3 -I tools/android/parity_check.py png A.png B.png [--share 0.95] [--level 16] [--exact]
        the same rule on two screenshots.

The rule (the plan's S2-3, the Mac's own ruler): a shot passes when at least
--share of its pixels are within --level levels (the largest of the three
channels' differences, at no shift). --exact asks for every pixel identical.
The tick logs must agree on every tick both logged; a tick log with no tick in
common with the other compares nothing, and fails. Their common range must
reach the last shot's tick (the last expected or captured one): a log cut
before it has compared less than the shots claim, and fails.

The expected shots: --expect-shots, else the list each session declares
(scenario.sh's env.txt line GTA2_TICK_SHOTS=..., audit_gta2_macos.py's
result.json "tick_shots"); two sessions declaring different lists fail. Each
expected tick T needs a shot on both sides, tickN.ppm with T <= N < the next
expected tick (gta2_replay.c takes it at the first flip once the world has run
T ticks); one missing on both sides fails like one missing on one side. With
no list from anywhere, a line says the shots are not checked against one.

Output, one line each:
    parity: ticks <n> common, <d> differ[, first at tick <t>]   (then A's and B's line of that tick)
    parity: coverage: common ticks <first>..<last>; A logged to tick <a>, B to tick <b>; last shot tick <s>
    parity: expected shots <list> (from <where>)
    parity: tick<NNNNN> <pp.p>% within <level> (min <share>%), best shift <dx> <dy>
    parity: tick<NNNNN> missing in A|B
    parity: tick<NNNNN> expected, missing in A and B
and last "PARITY PASS" (exit 0) or "PARITY FAIL: <reasons>" (exit 1). The
percentage is rounded down, so a failing share never prints as the minimum.
The best shift is tools/compare_gta2_replay.py's (B moved by dx, dy that best
matches A's world, sampled; 0 0 when no pixel is more than 24 levels off): it
is reported, never judged. --report-only prints the same and always exits 0
(the Mac's software-versus-Metal ruler). Standard library only.
"""
import argparse
import json
import math
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/android"))
from compare_gta2_replay import compare_frame, compare_ticks, read_ppm, read_ticks  # noqa: E402
from smoke_check import read_png  # noqa: E402


def within(a, b, level):
    """(pixels whose largest channel difference is at most level, pixels): a and b RGB bytes of one size."""
    n = len(a) // 3
    ok = 0
    for i in range(0, 3 * n, 3):
        d = abs(a[i] - b[i])
        e = abs(a[i + 1] - b[i + 1])
        f = abs(a[i + 2] - b[i + 2])
        ok += (d if d > e and d > f else e if e > f else f) <= level
    return ok, n


def floor_pct(ok, n):
    return math.floor(1000 * ok / n) / 10 if n else 0.0


def passes(ok, n, share):
    """ok / n >= share, in integers (millionths), so 950 of 1000 meets 0.95 exactly."""
    return n > 0 and ok * 10**6 >= round(share * 10**6) * n


def judge_pair(name, pa, pb, args):
    """(line, fault or None) for two PPMs of one shot."""
    wa, ha, a = read_ppm(pa)
    wb, hb, b = read_ppm(pb)
    if (wa, ha) != (wb, hb):
        return ("parity: %s size %dx%d in A, %dx%d in B" % (name, wa, ha, wb, hb),
                "%s (size %dx%d vs %dx%d)" % (name, wa, ha, wb, hb))
    if len(a) < 3 * wa * ha or len(b) < 3 * wb * hb:
        return ("parity: %s short pixel data" % name, "%s (short)" % name)
    a, b = a[:3 * wa * ha], b[:3 * wb * hb]
    level = 0 if args.exact else args.level
    share = 1.0 if args.exact else args.share
    ok, n = within(a, b, level)
    # compare_frame's search reads 8 pixels past the world's middle (rows 20%..90%, columns 1/6..5/6) each
    # way: a picture too small for it (a test's) has no shift.
    shift = (compare_frame(pa, pb).get("best_shift", [0, 0])
             if ha * 2 // 10 >= 8 and ha * 9 // 10 + 8 < ha and wa // 6 >= 8 and wa * 5 // 6 + 8 < wa else None)
    what = "identical" if args.exact else "within %d" % level
    line = "parity: %s %.1f%% %s (min %.1f%%), best shift %s" % (name, floor_pct(ok, n), what, 100 * share,
                                                                  "%d %d" % tuple(shift) if shift else "- (too small)")
    return line, None if passes(ok, n, share) else name


def declared_shots(folder):
    """(ticks, where) a session declares as its tick shots, or (None, None)."""
    env = folder / "env.txt"
    if env.is_file():
        for line in env.read_text(errors="replace").splitlines():
            if line.startswith("GTA2_TICK_SHOTS="):
                return parse_shots(line.split("=", 1)[1]), "%s/env.txt" % folder.name
    result = folder / "result.json"
    if result.is_file():
        try:
            shots = json.loads(result.read_text()).get("tick_shots")
        except ValueError:
            shots = None
        if shots:
            return parse_shots(shots), "%s/result.json" % folder.name
    return None, None


def parse_shots(text):
    return sorted({int(t) for t in str(text).split(",") if t.strip()})


def tick_of(name):
    return int(name[4:-4])


def sessions(args):
    lines, faults = [], []
    ta = read_ticks(args.a / "ticks.log") if (args.a / "ticks.log").is_file() else {}
    tb = read_ticks(args.b / "ticks.log") if (args.b / "ticks.log").is_file() else {}
    t = compare_ticks(ta, tb)
    head = "parity: ticks %d common, %d differ" % (t["common_ticks"], t["differing_ticks"])
    if t["differing_ticks"]:
        head += ", first at tick %d" % t["first_differing_tick"]
    lines.append(head)
    if t["differing_ticks"]:
        lines.append("parity:   A %d %s" % (t["first_differing_tick"], t["first_difference"][0]))
        lines.append("parity:   B %d %s" % (t["first_differing_tick"], t["first_difference"][1]))
        faults.append("ticks (%d differ, first at %d)" % (t["differing_ticks"], t["first_differing_tick"]))
    elif not t["common_ticks"]:
        faults.append("ticks (none in common)")

    # The expected shots: the flag, else what the sessions declare (the same list on both sides).
    if args.expect_shots is not None:
        expected, where = parse_shots(args.expect_shots), "--expect-shots"
    else:
        (ea, wa), (eb, wb) = declared_shots(args.a), declared_shots(args.b)
        if ea is not None and eb is not None and ea != eb:
            faults.append("expected shots differ (%s in %s, %s in %s)" % (
                ",".join(map(str, ea)), wa, ",".join(map(str, eb)), wb))
        expected, where = (ea, wa) if ea is not None else (eb, wb)
        if ea is not None and eb is not None:
            where = "%s and %s" % (wa, wb)
    if expected:
        lines.append("parity: expected shots %s (from %s)" % (",".join(map(str, expected)), where))
    else:
        lines.append("parity: expected shots: no list (no --expect-shots, env.txt or result.json): "
                     "the shots are not checked against one")

    names = sorted({p.name for side in (args.a, args.b) for p in (side / "presented").glob("tick*.ppm")})
    if not names and not expected:
        faults.append("no shots (no presented/tick*.ppm on either side)")

    # Coverage: the common range must reach the last shot's tick.
    last_shot = max([tick_of(n) for n in names] + list(expected or []), default=None)
    common = sorted(set(ta) & set(tb))
    lines.append("parity: coverage: common ticks %s; A logged to tick %s, B to tick %s; last shot tick %s" % (
        "%d..%d" % (common[0], common[-1]) if common else "none", max(ta) if ta else "none",
        max(tb) if tb else "none", last_shot if last_shot is not None else "none"))
    if common and last_shot is not None and common[-1] < last_shot:
        faults.append("ticks (the common range ends at tick %d, before the last shot at tick %d)" % (common[-1], last_shot))

    # Each expected tick T: a shot tickN with T <= N < the next expected tick, on both sides.
    for i, want in enumerate(expected or []):
        upto = expected[i + 1] if i + 1 < len(expected) else None
        found = [n for n in names if tick_of(n) >= want and (upto is None or tick_of(n) < upto)]
        if not found:
            lines.append("parity: tick%05d expected, missing in A and B" % want)
            faults.append("tick%05d (expected, missing in A and B)" % want)

    for name in names:
        pa, pb = args.a / "presented" / name, args.b / "presented" / name
        label = name[:-4]
        if not pa.is_file() or not pb.is_file():
            side = "A" if not pa.is_file() else "B"
            lines.append("parity: %s missing in %s" % (label, side))
            faults.append("%s (missing in %s)" % (label, side))
            continue
        line, fault = judge_pair(label, pa, pb, args)
        lines.append(line)
        if fault:
            faults.append(fault)
    return lines, faults


def pngs(args):
    """The rule on two screenshots: their pixels as RGB (any alpha dropped), the shift through PPM copies."""
    def rgb(path):
        width, height, rows = read_png(path)
        step = len(rows[0]) // width
        if step < 3:
            raise ValueError("%s is grey, not RGB" % path)
        return width, height, bytes(b for row in rows for x in range(width) for b in row[step * x:step * x + 3])
    with tempfile.TemporaryDirectory() as tmp:
        paths = []
        for i, path in enumerate((args.a, args.b)):
            width, height, px = rgb(path)
            out = Path(tmp) / ("%d.ppm" % i)
            out.write_bytes(b"P6\n%d %d\n255\n" % (width, height) + px)
            paths.append(out)
        line, fault = judge_pair(args.a.name, paths[0], paths[1], args)
    return [line], [fault] if fault else []


def main(argv):
    png = bool(argv) and argv[0] == "png"
    parser = argparse.ArgumentParser(prog="parity_check.py" + (" png" if png else ""),
                                     description=__doc__.split("\n\n")[0])
    parser.add_argument("a", type=Path)
    parser.add_argument("b", type=Path)
    parser.add_argument("--share", type=float, default=0.95)
    parser.add_argument("--level", type=int, default=16)
    parser.add_argument("--exact", action="store_true")
    if not png:
        parser.add_argument("--report-only", action="store_true")
        parser.add_argument("--expect-shots", metavar="T1,T2,...",
                            help="the ticks that must each have a shot on both sides (default: the sessions' lists)")
    args = parser.parse_args(argv[1:] if png else argv)
    if not 0 < args.share <= 1 or not 0 <= args.level <= 255:
        parser.error("--share is in (0, 1], --level in 0..255")
    lines, faults = pngs(args) if png else sessions(args)
    print("\n".join(lines))
    print("PARITY FAIL: " + ", ".join(faults) if faults else "PARITY PASS")
    return 0 if not faults or getattr(args, "report_only", False) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
