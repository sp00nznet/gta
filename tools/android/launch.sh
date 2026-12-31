#!/bin/zsh
# GTA2 on Android (docs/android.md): a fresh start of the app on the tablet.
#   zsh tools/android/launch.sh [ENVFILE [ARGSFILE]]
# Wakes the screen and goes HOME, force-stops this app and the other recomp
# games a last lock holder may have left running (env.sh's stop_other_recomp:
# never Punisher, the toolchain or a non-recomp app), then pushes ENVFILE as files/env.txt and ARGSFILE as
# files/args.txt, each read back until it matches; a file not given is deleted
# on the tablet (without ENVFILE, files/env.txt; without ARGSFILE,
# files/args.txt), so no test variable or argument lingers. Starts io.github.gta2recomp/.GTA2Activity and
# prints "launched pid <n>". tools/android/stop.sh ends a test run.
# Test runs are silent (the owner's rule, 2026-12-23): the env.txt pushed always holds GTA_AUDIO_MUTE=1
# (added to ENVFILE's copy, or alone without one); the game logs "MIXER: muted (GTA_AUDIO_MUTE)" and still
# loads and mixes its sounds, so the log shows the audio working. GTA2_TEST_SOUND=1 leaves it out (a test
# of the sound itself). stop.sh deletes env.txt, so the owner's own start from the icon keeps its sound.
# Runs only inside a device sequence that holds env.sh's device_lock (and has
# passed smoke.sh's "who is in front" preflight): without the lock it exits 2
# before touching the tablet, as key.sh, shot.sh and pad.sh do.
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

envfile=${1:-} argsfile=${2:-}
(( $# <= 2 )) || { print -u2 "usage: launch.sh [ENVFILE [ARGSFILE]]"; exit 1 }
[[ -z $envfile || -f $envfile ]] || { print -u2 "launch: no file $envfile"; exit 1 }
[[ -z $argsfile || -f $argsfile ]] || { print -u2 "launch: no file $argsfile"; exit 1 }

device_lock_held || exit 2
line=$(tablet_wake) || { print -u2 -r -- "launch: $line"; exit 2 }   # a game started on a sleeping screen stops at boot
$ADB shell input keyevent KEYCODE_HOME </dev/null
$ADB shell am force-stop $PKG </dev/null
stop_other_recomp

# push NAME FILE: FILE as files/NAME on the tablet, or files/NAME deleted when FILE is empty. files/ exists
# only once the app has run: made here. exec-in gives back no exit code, and it can return before cat on
# the tablet has written the file (which then ends with EIO): the copy is read back until it matches, for
# up to 5 s.
push() {
    local name=$1 file=$2 same=0 i
    if [[ -z $file ]]; then
        $ADB shell run-as $PKG rm -f files/$name </dev/null
        return 0
    fi
    $ADB exec-in run-as $PKG sh -c "mkdir -p files && cat > files/$name" < "$file"
    for i in {1..20}; do
        if $ADB exec-out run-as $PKG cat files/$name </dev/null 2>/dev/null | cmp -s - "$file"; then same=1; break; fi
        sleep 0.25
    done
    (( same )) || { print -u2 "launch: files/$name on the tablet is not $file"; exit 1 }
}
if [[ ${GTA2_TEST_SOUND:-0} != 1 ]]; then
    muted=$(mktemp -t gta2-env); trap 'rm -f "$muted"' EXIT
    [[ -n $envfile ]] && grep -v '^[[:space:]]*GTA_AUDIO_MUTE=' "$envfile" > "$muted" || true
    print "GTA_AUDIO_MUTE=1" >> "$muted"
    envfile=$muted
fi
push env.txt "$envfile"
push args.txt "$argsfile"
# The pid from ActivityManager's "Start proc <pid>:io.github.gta2recomp/..." line, logged from this start on:
# the process can end before a pidof sees it (no game data: it lives a fraction of a second).
since=$($ADB shell date "'+%m-%d %H:%M:%S.000'" </dev/null | tr -d '\r')
out=$($ADB shell am start -n $PKG/.GTA2Activity </dev/null 2>&1)
print -r -- "$out"
[[ $out != *Error* ]] || { print -u2 "launch: am start failed"; exit 1 }
for i in {1..20}; do
    line=$($ADB logcat -d -T "$since" -s ActivityManager:I </dev/null | grep -E "Start proc [0-9]+:$PKG/" | tail -1 || true)
    if [[ $line =~ "Start proc ([0-9]+):" ]]; then
        print "launched pid $match[1]"
        exit 0
    fi
    sleep 0.5
done
print -u2 "launch: no process of $PKG started in 10 s"
exit 1
