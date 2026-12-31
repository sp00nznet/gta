#!/bin/zsh
# GTA2 on Android (docs/android.md): one press of the test pad, which exists
# only in a launch whose env file sets GTA2_PAD_FILE=@FILES@/pad.txt
# (src/android/gta2_android_pad.h has the format).
#   zsh tools/android/pad.sh NAME MS             a button, or the left stick pushed all the way
#   zsh tools/android/pad.sh raw MASK LX LY MS   any buttons (hex mask) and stick
# NAME: a b x y start back lb rb dup ddown dleft dright (buttons), or up down
# left right (the left stick). MS 1..30000: the pad goes back to neutral after it.
# Writes "SEQ BUTTONS LX LY MS" (SEQ: the epoch in ms) to files/pad.tmp (umask
# 077: the app's own user only), then moves it to files/pad.txt under run-as,
# so the game reads whole lines only, and reads files/pad.txt back. Prints "pad: <line>".
# Run inside a device sequence holding env.sh's device_lock (this script
# checks it, exit 2 otherwise). stop.sh deletes files/pad.txt and files/pad.tmp.
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

usage() { print -u2 "usage: pad.sh NAME MS | pad.sh raw MASK LX LY MS
  NAME: a b x y start back lb rb dup ddown dleft dright | up down left right"; exit 1 }
die() { print -u2 "pad: $*"; exit 1 }

typeset -A button=(a 0x1 b 0x2 x 0x4 y 0x8 back 0x10 start 0x40 lb 0x200 rb 0x400
                   dup 0x800 ddown 0x1000 dleft 0x2000 dright 0x4000)
typeset -A stick=(up '0 -32768' down '0 32767' left '-32768 0' right '32767 0')

(( $# >= 2 )) || usage
if [[ $1 == raw ]]; then
    (( $# == 5 )) || usage
    [[ $2 =~ '^(0x)?[0-9a-fA-F]{1,4}$' ]] && (( 16#${2#0x} <= 16#7fff )) || die "MASK $2 is not hex up to 0x7fff"
    for v in $3 $4; do
        [[ $v =~ '^-?[0-9]{1,5}$' ]] && (( v >= -32768 && v <= 32767 )) || die "stick value $v is not -32768..32767"
    done
    mask=$2 lx=$3 ly=$4 ms=$5
else
    (( $# == 2 )) || usage
    if [[ -n ${button[$1]:-} ]]; then
        mask=${button[$1]} lx=0 ly=0
    elif [[ -n ${stick[$1]:-} ]]; then
        mask=0 lx=${${=stick[$1]}[1]} ly=${${=stick[$1]}[2]}
    else
        usage
    fi
    ms=$2
fi
[[ $ms =~ '^[0-9]{1,5}$' ]] && (( ms >= 1 && ms <= 30000 )) || die "MS $ms is not 1..30000"

device_lock_held || exit 2
seq=$(python3 -I -c 'import time;print(time.time_ns()//10**6)')
line="$seq $mask $lx $ly $ms"
# adb shell forwards stdin to cat and waits for the command, unlike exec-in (which returns early and
# ends stdin with EIO, so cat would fail and the mv would not run); then the file is read back.
print -r -- "$line" | $ADB shell run-as $PKG sh -c "'umask 077 && cat > files/pad.tmp && mv files/pad.tmp files/pad.txt'" \
    || die "the write of files/pad.txt failed"
back=$($ADB exec-out run-as $PKG cat files/pad.txt </dev/null || true)
[[ $back == $line ]] || die "files/pad.txt on the tablet reads '$back', not '$line'"
print -r -- "pad: $line"
