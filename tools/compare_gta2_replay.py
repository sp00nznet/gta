"""Compare two GTA2 audit sessions run with the same tick script.

    python3 tools/compare_gta2_replay.py SESSION_A SESSION_B [--json out.json]

Each session is a directory written by tools/audit_gta2_macos.py with a tick
script (GTA2_TICK_KEYS): its ticks.log holds a line per world tick (player,
vehicle, cash, actions, the CRT rand state) and presented/tickNNNNN.ppm the
frames captured at listed ticks. Reports:

  - the ticks both logged and the first one whose state differs (the rand
    state differing means the world's random draws went apart);
  - per captured tick, the pixels that differ, those by more than 24 levels,
    and the vertical/horizontal shift of B that best matches A (the render
    camera is smoothed per frame, so a slower renderer can show the same tick
    a few pixels off).

The same build run twice must give no differing tick and identical frames.
Exit 1 when the tick logs differ (frames are reported, not judged).
"""
import argparse
import json
import sys
from pathlib import Path


def read_ticks(path):
    """tick -> state text. A last line cut by the watchdog is dropped."""
    lines = Path(path).read_text().split("\n")
    ticks = {}
    for line in lines:
        parts = line.split(" ")
        # complete lines end "rand XXXXXXXX"; the watchdog can cut the last one
        if len(parts) < 3 or parts[-2] != "rand" or len(parts[-1]) != 8 or not parts[0].isdigit():
            continue
        ticks[int(parts[0])] = " ".join(parts[1:])
    return ticks


def compare_ticks(a, b):
    common = sorted(set(a) & set(b))
    differ = [t for t in common if a[t] != b[t]]
    return {"common_ticks": len(common), "last_common_tick": common[-1] if common else None,
            "differing_ticks": len(differ), "first_differing_tick": differ[0] if differ else None,
            "first_difference": [a[differ[0]], b[differ[0]]] if differ else None}


def read_ppm(path):
    data = Path(path).read_bytes()
    head = data.split(b"\n", 3)
    w, h = map(int, head[1].split())
    return w, h, head[3]


def compare_frame(pa, pb, step=2, search=8):
    wa, ha, a = read_ppm(pa)
    wb, hb, b = read_ppm(pb)
    if (wa, ha) != (wb, hb):
        return {"size_a": [wa, ha], "size_b": [wb, hb]}
    n = wa * ha
    differ = big = 0
    for i in range(0, len(a), 3):
        d = max(abs(a[i] - b[i]), abs(a[i + 1] - b[i + 1]), abs(a[i + 2] - b[i + 2]))
        differ += d > 0
        big += d > 24
    result = {"size": [wa, ha], "identical": differ == 0, "differ_pct": round(100 * differ / n, 3),
              "over24_pct": round(100 * big / n, 3)}
    if big:
        # the world's middle, past the HUD's rows and columns, sampled
        y0, y1, x0, x1 = ha * 2 // 10, ha * 9 // 10, wa // 6, wa * 5 // 6

        def over(dx, dy):
            bad = total = 0
            for y in range(y0, y1, step):
                for x in range(x0, x1, step):
                    i, j = (y * wa + x) * 3, ((y + dy) * wa + x + dx) * 3
                    total += 1
                    bad += max(abs(a[i] - b[j]), abs(a[i + 1] - b[j + 1]), abs(a[i + 2] - b[j + 2])) > 24
            return bad / total
        best = min((over(dx, dy), dx, dy) for dy in range(-search, search + 1) for dx in range(-search, search + 1, 2))
        result.update(world_over24_pct=round(100 * over(0, 0), 3), best_shift=[best[1], best[2]],
                      world_over24_after_shift_pct=round(100 * best[0], 3))
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("a", type=Path)
    parser.add_argument("b", type=Path)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args(argv)
    report = {"ticks": compare_ticks(read_ticks(args.a / "ticks.log"), read_ticks(args.b / "ticks.log")), "frames": {}}
    for pa in sorted((args.a / "presented").glob("tick*.ppm")):
        pb = args.b / "presented" / pa.name
        report["frames"][pa.name] = compare_frame(pa, pb) if pb.exists() else {"missing_in_b": True}
    t = report["ticks"]
    print(f"ticks: {t['common_ticks']} in common, {t['differing_ticks']} differ"
          + (f", first at {t['first_differing_tick']}" if t["first_differing_tick"] is not None else ""))
    for name, f in report["frames"].items():
        print(f"{name}: {json.dumps(f)}")
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    return 1 if t["differing_ticks"] else 0


if __name__ == "__main__":
    sys.exit(main())
