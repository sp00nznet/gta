#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md): one SPIR-V module as a C header.

    python3 -I tools/android/spv_embed.py IN.spv NAME OUT.h

OUT.h defines `static const uint32_t gta2_spv_NAME[]`, the module's words,
and `#define gta2_spv_NAME_size <bytes>`. cmake/Gta2Android.cmake's
gta2_android_spirv runs it last, after glslangValidator, spirv-opt and
spirv-val, so the tablet never compiles a shader.

Exit 1, writing nothing, unless IN.spv is a whole number of 32-bit words
starting with the SPIR-V magic 0x07230203 (little-endian, as glslang writes
it); exit 2 on a usage error. OUT.h is written through a temporary file and
renamed, so a failed run never leaves half a header.
"""
import os
import re
import struct
import sys

MAGIC = 0x07230203


def main(argv):
    if len(argv) != 4:
        print("usage: spv_embed.py IN.spv NAME OUT.h", file=sys.stderr)
        return 2
    src, name, out = argv[1], argv[2], argv[3]
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", name):
        print(f"spv_embed: '{name}' is not a C name", file=sys.stderr)
        return 2
    try:
        with open(src, "rb") as f:
            data = f.read()
    except OSError as e:
        print(f"spv_embed: {src}: {e.strerror}", file=sys.stderr)
        return 1
    if len(data) < 4 or len(data) % 4:
        print(f"spv_embed: {src} is {len(data)} bytes, not a whole number of 32-bit words", file=sys.stderr)
        return 1
    words = struct.unpack(f"<{len(data) // 4}I", data)
    if words[0] != MAGIC:
        print(f"spv_embed: {src} starts with 0x{words[0]:08x}, not the SPIR-V magic 0x{MAGIC:08x}", file=sys.stderr)
        return 1
    lines = [f"/* {os.path.basename(src)} as words: written by tools/android/spv_embed.py, do not edit. */",
             "#pragma once",
             "#include <stdint.h>",
             f"static const uint32_t gta2_spv_{name}[] = {{"]
    for i in range(0, len(words), 8):
        lines.append("    " + ", ".join(f"0x{w:08x}u" for w in words[i:i + 8]) + ",")
    lines.append("};")
    lines.append(f"#define gta2_spv_{name}_size {len(data)}")
    tmp = f"{out}.tmp{os.getpid()}"
    try:
        with open(tmp, "w") as f:
            f.write("\n".join(lines) + "\n")
        os.replace(tmp, out)
    except OSError as e:
        print(f"spv_embed: {out}: {e.strerror}", file=sys.stderr)
        try:
            os.unlink(tmp)
        except OSError:
            pass
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
