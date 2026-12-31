#!/usr/bin/env python3
"""Turn the actions logged in a GTA2_TICK_LOG ticks.log back into a plain
GTA2_TICK_KEYS script.

Line t of the log is the state the tick before it left, so a key logged on
lines t0..t1 went in at the top of tick t0 - shift:  "t0-shift:NAME*(t1-t0+1)".
Bit i of the actions mask is the i-th name below (stage0.md, Task 1).
"""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compare_gta2_replay import read_ticks

NAMES = ["up", "down", "left", "right", "lctrl", "enter", "space", "z", "x", "tab", "lalt", "rshift"]


def actions_by_tick(ticks):
    """tick -> mask, from read_ticks' texts (".. actions N rand XXXXXXXX")."""
    out = {}
    for t, text in ticks.items():
        parts = text.split(" ")
        out[t] = int(parts[parts.index("actions") + 1])
    return out


def convert(ticks, shift=1):
    """Return the script's items as (start, name, length), sorted. ValueError on a gap."""
    masks = actions_by_tick(ticks)
    if not masks:
        return []
    first, last = min(masks), max(masks)
    for t in range(first, last + 1):
        if t not in masks:
            raise ValueError("gap at tick %d" % t)
    items = []
    for bit, name in enumerate(NAMES):
        start = None
        for t in range(first, last + 2):
            on = t <= last and (masks[t] >> bit) & 1
            if on and start is None:
                start = t
            elif not on and start is not None:
                items.append((start - shift, name, t - start))
                start = None
    items.sort(key=lambda i: (i[0], i[1]))
    return items


def to_script(items):
    return ",".join("%d:%s*%d" % i for i in items)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("ticks_log")
    ap.add_argument("--shift", type=int, default=1)
    args = ap.parse_args(argv)
    try:
        items = convert(read_ticks(args.ticks_log), args.shift)
    except ValueError as e:
        print(e, file=sys.stderr)
        return 2
    print(to_script(items))
    return 0


if __name__ == "__main__":
    sys.exit(main())
