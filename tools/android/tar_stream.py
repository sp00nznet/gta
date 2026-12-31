#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md): writes a tar of the named paths
(relative to a base directory) to stdout, for push_data.sh to stream into the
app's files/ through run-as. From the resistance-recomp port.

    python3 -I tools/android/tar_stream.py <base> <path> [<path> ...]

- Every entry is owner-writable: directories get mode |= 0700 and files
  |= 0600, because the device's tar keeps the mode, and a read-only folder
  could not be filled or replaced by the next push.
- uid/gid 0 and no user or group names: the app's own user owns what run-as
  extracts.
- The Mac's .DS_Store files are dropped.
"""
import os
import sys
import tarfile


def main() -> int:
    if len(sys.argv) < 3:
        print("usage: tar_stream.py <base> <path>...", file=sys.stderr)
        return 2
    base, paths = sys.argv[1], sys.argv[2:]

    def fix(ti: tarfile.TarInfo):
        if os.path.basename(ti.name) == ".DS_Store":
            return None
        ti.mode |= 0o700 if ti.isdir() else 0o600
        ti.uid = ti.gid = 0
        ti.uname = ti.gname = ""
        return ti

    with tarfile.open(fileobj=sys.stdout.buffer, mode="w|", format=tarfile.GNU_FORMAT,
                      bufsize=1 << 20) as t:
        for p in paths:
            t.add(os.path.join(base, p), arcname=p, filter=fix)
    return 0


if __name__ == "__main__":
    sys.exit(main())
