#!/bin/zsh
# GTA2 on Android (docs/android.md): a touch on the overlay's controls, as a
# finger gives it ($ADB shell input), at the coordinates the overlay logged.
#   zsh tools/android/touch.sh NAME HOLD_MS     a control held: input swipe X Y X Y HOLD_MS
#   zsh tools/android/touch.sh tap NAME         a control tapped: input tap X Y
#   zsh tools/android/touch.sh stick DIR HOLD_MS    the stick pushed and let go (input motionevent DOWN, MOVE, UP)
#   zsh tools/android/touch.sh stick-down DIR   the stick pushed and left held (DOWN, MOVE; no UP)
#   zsh tools/android/touch.sh at X Y           a tap anywhere: input tap X Y
# NAME: stick a b x y lb rb start f10. DIR: up down left right, the push to
# 0.9r from the stick's centre. HOLD_MS 1..30000. The coordinates come from the
# newest "[touch] layout WxH at OX,OY: stick=cx,cy,r a=..." line of
# files/log/gta2-last.log (src/android/gta2_android_touch.c writes the
# overlay's lines; TouchLayout.describe makes this one, in screen
# coordinates). Prints "touch: <what> at <x>,<y> for <ms> ms". Run inside a
# device sequence holding env.sh's device_lock (this script checks it, exit 2
# otherwise).
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

usage() { print -u2 "usage: touch.sh NAME HOLD_MS | touch.sh tap NAME | touch.sh stick DIR HOLD_MS | touch.sh stick-down DIR | touch.sh at X Y
  NAME: stick a b x y lb rb start f10; DIR: up down left right"; exit 1 }
die() { print -u2 "touch: $*"; exit 1 }
names=(stick a b x y lb rb start f10)
ms_ok() { [[ $1 =~ '^[0-9]{1,5}$' ]] && (( $1 >= 1 && $1 <= 30000 )) || die "HOLD_MS $1 is not 1..30000" }
name_ok() { (( ${names[(Ie)$1]} )) || usage }
dir_ok() { [[ $1 == (up|down|left|right) ]] || usage }

(( $# >= 2 && $# <= 3 )) || usage
case $1 in
tap) (( $# == 2 )) || usage; name_ok $2 ;;
stick) (( $# == 3 )) || usage; dir_ok $2; ms_ok $3 ;;
stick-down) (( $# == 2 )) || usage; dir_ok $2 ;;
at) (( $# == 3 )) && [[ $2 == <-> && $3 == <-> ]] || usage ;;
*) (( $# == 2 )) || usage; name_ok $1; ms_ok $2 ;;
esac

device_lock_held || exit 2
shell() { $ADB shell "$@" </dev/null || die "input $* failed" }

if [[ $1 == at ]]; then
    shell input tap $2 $3
    print -r -- "touch: at $2,$3 for 0 ms"
    exit 0
fi

line=$($ADB exec-out run-as $PKG cat files/log/gta2-last.log </dev/null | grep -a '^\[touch\] layout ' | tail -1 | tr -d '\r' || true)
[[ -n $line ]] || die "no '[touch] layout' line in files/log/gta2-last.log (the overlay not made, or hidden since launch)"
typeset -A X Y R
for item in ${=${line#*: }}; do
    [[ $item =~ '^([a-z0-9]+)=(-?[0-9]+),(-?[0-9]+),([0-9]+)$' ]] || die "'$item' in the layout line is not NAME=cx,cy,r"
    X[$match[1]]=$match[2] Y[$match[1]]=$match[3] R[$match[1]]=$match[4]
done
for nm in $names; do [[ -n ${X[$nm]:-} ]] || die "no $nm in the layout line: $line"; done

case $1 in
tap)
    shell input tap ${X[$2]} ${Y[$2]}
    print -r -- "touch: tap $2 at ${X[$2]},${Y[$2]} for 0 ms" ;;
stick|stick-down)
    cx=${X[stick]} cy=${Y[stick]} d=$(( (R[stick] * 9 + 5) / 10 ))
    case $2 in
    up) tx=$cx ty=$(( cy - d )) ;;
    down) tx=$cx ty=$(( cy + d )) ;;
    left) tx=$(( cx - d )) ty=$cy ;;
    right) tx=$(( cx + d )) ty=$cy ;;
    esac
    shell input motionevent DOWN $cx $cy
    shell input motionevent MOVE $tx $ty
    if [[ $1 == stick-down ]]; then
        print -r -- "touch: stick $2 at $tx,$ty for held ms (no release: the finger stays down)"
        exit 0
    fi
    sleep $(( $3 / 1000.0 ))
    shell input motionevent UP $tx $ty
    print -r -- "touch: stick $2 at $tx,$ty for $3 ms" ;;
*)
    shell input swipe ${X[$1]} ${Y[$1]} ${X[$1]} ${Y[$1]} $2
    print -r -- "touch: $1 at ${X[$1]},${Y[$1]} for $2 ms" ;;
esac
