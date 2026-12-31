#!/bin/zsh
# GTA2 on Android (docs/android.md): a screenshot of the tablet as a PNG.
#   zsh tools/android/shot.sh OUT.png
# $ADB exec-out screencap -p into OUT.png; it fails (exit 1, no OUT.png left)
# unless what came back is a PNG. Run inside a device sequence holding env.sh's
# device_lock (this script checks it, exit 2 otherwise). Prints
# "shot: OUT.png (<bytes> bytes)".
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

(( $# == 1 )) && [[ $1 == *.png ]] || { print -u2 "usage: shot.sh OUT.png"; exit 1 }
out=$1
device_lock_held || exit 2
mkdir -p "${out:h}"
tmp="$out.part"
if ! $ADB exec-out screencap -p </dev/null > "$tmp" || [[ $(head -c 8 "$tmp" | xxd -p) != 89504e470d0a1a0a ]]; then
    rm -f "$tmp"
    print -u2 "shot: no PNG from screencap"
    exit 1
fi
mv "$tmp" "$out"
print "shot: $out ($(stat -f %z "$out") bytes)"
