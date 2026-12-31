#!/bin/zsh
# GTA2 on Android (docs/android.md): the stage-1 device tests, one mode a run.
#   zsh tools/android/stage1.sh MODE
# Evidence goes to work/android/<MODE>-<YYYYmmdd-HHMMSS>/, judged there by
# tools/android/smoke_check.py into result.txt. Progress goes to stderr (and
# run.txt); stdout gets result.txt's last line only. Exit 0 on PASS, 1 on
# FAIL, 2 when the run could not happen (the smoke's exit-2 cases: the device
# unavailable or locked, the tablet in use, the device lock held elsewhere, the
# app or its game files not on the tablet). The preflight, the lock and the
# cleanup are session.sh's, as smoke.sh's.
#
# movie: the intro plays with picture and sound and ends by itself. The env
#   holds only GTA2_STATE_LOG; there is no pad file and no key or touch input
#   at any point. Launch, wait for the intro (frontend page 8, <= 60 s), then
#   from there: +20 s movie-20.png and dumpsys audio (audio-intro.txt), +60 s
#   movie-60.png; the menu (page 0, <= 150 s), then +5 s menu.png and
#   audio-menu.txt; pull; "check movie" judges.
#
# f10: the F10 menu at the tablet's density, and Back as Esc. The env holds the
#   state log and the pad file. Launch, the frontend (<= 120 s), Enter (it skips
#   the intro), the menu page (page 0, <= 30 s), 3 s, menu0.png. F10, 2 s,
#   f10.png. Back, 2 s, closed.png (the menu closed, the frontend still there).
#   Pad A every 5 s until the game (<= 8 presses), 3 s, Back, the quit prompt
#   (<= 8 s), quit.png; pull; "check f10" judges.
#
# touch: the overlay's controls, driven as a finger drives them
#   (tools/android/touch.sh: input tap, swipe and motionevent at the
#   coordinates the overlay logged). The env holds only the state log: no
#   pad file, so the touch pad is the game's only pad. Launch, the intro
#   (page 8, <= 60 s), tap A (it skips the intro), the menu (page 0, <= 20 s),
#   3 s, overlay.png. Tap F10, 2 s, f10.png; a tap at the screen's centre (off
#   every control: SDL's view takes it, and a click outside the menu closes
#   it), 2 s, closed.png. Tap A every 5 s until the game (<= 8 taps), 3 s,
#   game.png. The stick up for 5 s, walk.png at 2.5 s. B, X, Y, LB, RB, then A,
#   each held 1.5 s, 2 s apart. Tap Start, the quit prompt (<= 8 s), quit.png,
#   tap Start, 3 s; pull; "check touch" judges.
#
# pads: the overlay steps aside for a physical pad, and comes back. A uinput
#   gamepad (tools/android/uinput_pad.sh 50 15: 50 s, A pressed at 15 s) in the
#   background, 3 s, then the launch (env: the state log). The intro (page 8,
#   <= 60 s), the pad's A at 15 s, the menu (page 0, <= 30 s), hidden.png. The
#   pad's end, 8 s (SDL looks at Android's devices every 3 s, gta_pad.c every
#   1 s), shown.png. The overlay's A tapped every 5 s until the game (<= 8
#   taps): GTA2 idle for about 60 s on its main menu plays its attract replay,
#   which with the owner's data ends the game ("incorrect replay version").
#   A second pad (uinput_pad.sh 20), 8 s after its start and 8 s after its
#   end; pull; "check pads" judges. The exit hook ends a pad still running.
set -u
setopt pipefail
source "${0:A:h}/env.sh"
source "${0:A:h}/session.sh"

case ${1:-} in
movie|f10|touch|pads) ;;
*) print -u2 "usage: stage1.sh movie|f10|touch|pads"; exit 2 ;;
esac
mode=$1
(( $# == 1 )) || { print -u2 "usage: stage1.sh movie|f10|touch|pads"; exit 2 }

movie() {
    [[ -n $pid ]] || return 1
    local t0
    wait_state page=8 60 || return 1
    t0=$EPOCHREALTIME
    sleep_until $t0 20
    shot movie-20.png
    $ADB shell dumpsys audio </dev/null > "$D/audio-intro.txt" 2>&1
    sleep_until $t0 60
    shot movie-60.png
    wait_state page=0 150 || return 1
    sleep 5
    shot menu.png
    $ADB shell dumpsys audio </dev/null > "$D/audio-menu.txt" 2>&1
}

f10() {
    [[ -n $pid ]] || return 1
    local presses=0
    wait_state frontend 120 || return 1
    key enter || return 1
    wait_state page=0 30 || return 1
    sleep 3
    shot menu0.png || return 1
    key f10 || return 1
    sleep 2
    shot f10.png || return 1
    key back || return 1
    sleep 2
    shot closed.png || return 1
    while ! check state "$D/state.jsonl" game; do
        (( presses < 8 )) || { say "state: no game after 8 presses of A"; return 1 }
        pad a 250 || return 1
        (( ++presses ))
        sleep 5
        pull_state
    done
    say "state: game after $presses presses of A"
    sleep 3
    key back || return 1
    wait_state quit 8 || return 1
    shot quit.png || return 1
}

# The newest "[touch] layout WxH at OX,OY: ..." line of the game's log, as "W H OX OY"; empty when there is none.
layout_size() {
    $ADB exec-out run-as $PKG cat files/log/gta2-last.log </dev/null 2>/dev/null | grep -a '^\[touch\] layout ' | tail -1 \
        | sed -n 's/^\[touch\] layout \([0-9]*\)x\([0-9]*\) at \(-*[0-9]*\),\(-*[0-9]*\):.*/\1 \2 \3 \4/p'
}

# into_game: the overlay's A tapped every 5 s until the state log says the game (<= 8 taps).
into_game() {
    local presses=0
    pull_state
    while ! check state "$D/state.jsonl" game; do
        (( presses < 8 )) || { say "state: no game after 8 taps of A"; return 1 }
        finger tap a || return 1
        (( ++presses ))
        sleep 5
        pull_state
    done
    say "state: game after $presses taps of A"
}

touch_() {
    [[ -n $pid ]] || return 1
    local size t0 c
    wait_state page=8 60 || return 1
    finger tap a || return 1
    wait_state page=0 20 || return 1
    sleep 3
    shot overlay.png || return 1
    finger tap f10 || return 1
    sleep 2
    shot f10.png || return 1
    size=(${=$(layout_size)})
    (( $#size == 4 )) || { say "no '[touch] layout' line in the log"; return 1 }
    finger at $(( size[3] + size[1] / 2 )) $(( size[4] + size[2] / 2 )) || return 1
    sleep 2
    shot closed.png || return 1
    into_game || return 1
    sleep 3
    shot game.png || return 1
    t0=$EPOCHREALTIME
    finger stick up 5000 &
    sleep_until $t0 2.5
    shot walk.png
    wait $! || return 1
    for c in b x y lb rb a; do
        finger $c 1500 || return 1
        sleep 2
    done
    finger tap start || return 1
    wait_state quit 8 || return 1
    shot quit.png || return 1
    finger tap start || return 1
    sleep 3
}

pads() {
    local t0 rc=0
    t0=$EPOCHREALTIME
    uinput_bg uinput-1.txt 50 15
    sleep_until $t0 3
    session_launch "$D/env.txt" || return 1
    wait_state page=8 60 || return 1
    wait_state page=0 30 || return 1
    shot hidden.png || return 1
    uinput_wait || return 1
    sleep 8
    shot shown.png || return 1
    # Into the game on the overlay's A: GTA2 left idle about 60 s on its main menu starts its attract replay, which
    # with the owner's data ends the game ("incorrect replay version : 6.6 -> 1", ExitProcess; seen on the tablet).
    into_game || return 1
    t0=$EPOCHREALTIME
    uinput_bg uinput-2.txt 20
    sleep_until $t0 8
    uinput_wait || return 1
    sleep 8
}

session_open ${(U)mode} $mode
if [[ $mode == f10 ]]; then
    print -l 'GTA2_STATE_LOG=@FILES@/gta2/state.jsonl' 'GTA2_PAD_FILE=@FILES@/pad.txt' > "$D/env.txt"
else
    print -l 'GTA2_STATE_LOG=@FILES@/gta2/state.jsonl' > "$D/env.txt"
fi
case $mode in
pads) pads ;;                                    # launches after its pad is there
touch) session_launch "$D/env.txt"; touch_ ;;    # touch_: "touch" is a command's name
*) session_launch "$D/env.txt"; $mode ;;
esac || say "a step missed: straight to the pull and the verdict"
session_pull
session_finish $mode
