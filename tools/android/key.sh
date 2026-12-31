#!/bin/zsh
# GTA2 on Android (docs/android.md): one key press on the tablet, as a
# keyboard gives it ($ADB shell input keyevent).
#   zsh tools/android/key.sh NAME     NAME: esc back enter f10 up down left right space
# Run inside a device sequence holding env.sh's device_lock (this script
# checks it, exit 2 otherwise). Prints "key: KEYCODE_<...>".
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

typeset -A code=(esc ESCAPE back BACK enter ENTER f10 F10 up DPAD_UP down DPAD_DOWN left DPAD_LEFT
                 right DPAD_RIGHT space SPACE)
(( $# == 1 )) && [[ -n ${code[$1]:-} ]] || { print -u2 "usage: key.sh NAME (esc back enter f10 up down left right space)"; exit 1 }

device_lock_held || exit 2
$ADB shell input keyevent KEYCODE_${code[$1]} </dev/null || { print -u2 "key: input keyevent KEYCODE_${code[$1]} failed"; exit 1 }
print "key: KEYCODE_${code[$1]}"
