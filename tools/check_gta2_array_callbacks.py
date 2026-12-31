#!/usr/bin/env python3
"""Check literal CRT array constructor/destructor callbacks in the local GTA2 lift.

The static call graph does not follow an address merely pushed as a callback.
This checks the two helpers observed in the supported freeware executable;
it does not claim coverage of indirect callbacks held in registers or memory.
No generated game code is copied into the report.
"""
import argparse
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
HELPERS = {"004D6925": (5, 2), "004D69F7": (4, 1)}
PUSH = re.compile(r"PUSH32\(esp, (.*?)\);")
CALL = re.compile(r"RECOMP_CALL\(sub_([0-9A-F]{8})\)")


def missing_callbacks(gen):
    declarations = (gen / "recomp_funcs.h").read_text()
    entries = {int(va, 16) for va in re.findall(r"void sub_([0-9A-F]{8})", declarations)}
    missing, checked = {}, set()
    for path in sorted(gen.glob("recomp_0*.c")):
        pushes = []
        for number, line in enumerate(path.read_text().splitlines(), 1):
            if line.startswith("void sub_"):
                pushes = []
            push = PUSH.search(line)
            if push:
                pushes.append(push[1])
                pushes = pushes[-5:]
            call = CALL.search(line)
            if call and call[1] in HELPERS:
                argc, callbacks = HELPERS[call[1]]
                if len(pushes) >= argc:
                    for value in pushes[-argc:][:callbacks]:
                        literal = re.fullmatch(r"0x([0-9A-Fa-f]+)u", value)
                        if literal:
                            address = int(literal[1], 16)
                            if 0x00401000 <= address < 0x0056E000:
                                checked.add(address)
                                if address not in entries:
                                    missing.setdefault(address, []).append((path.name, number))
            if "RECOMP_CALL(" in line or "RECOMP_ICALL(" in line or "RECOMP_ITAIL(" in line:
                pushes = []
    return missing, checked


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gen", type=Path, default=ROOT / "src/recomp/gen_gta2")
    args = parser.parse_args()
    if not (args.gen / "recomp_funcs.h").exists():
        parser.error("generate the GTA2 lift first")
    missing, checked = missing_callbacks(args.gen)
    print(f"Checked {len(checked)} distinct literal array callbacks")
    for address, locations in sorted(missing.items()):
        name, line = locations[0]
        print(f"MISSING 0x{address:08X}: {name}:{line} ({len(locations)} call sites)")
    return int(bool(missing))


if __name__ == "__main__":
    raise SystemExit(main())
