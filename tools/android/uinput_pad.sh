#!/bin/zsh
# GTA2 on Android (docs/android.md): a physical gamepad for tests, made with
# the tablet's own uinput command (AOSP frameworks/base/cmds/uinput, its
# README's JSON format at the android-16 tag), so the touch overlay must step
# aside for it and the game must open it.
#   zsh tools/android/uinput_pad.sh SECONDS [A_AT_S]
# Registers "GTA2 test gamepad" (vid 0x045e, pid 0x02ea, bus usb): an
# Xbox-shaped pad with EV_KEY BTN_SOUTH..BTN_THUMBR and EV_ABS X, Y, RX, RY, Z,
# RZ, HAT0X, HAT0Y. With A_AT_S, BTN_SOUTH (A) goes down A_AT_S seconds after
# the registration and up 250 ms later. The device goes away when the command
# ends, SECONDS after its start: $ADB shell uinput - reads the script from a
# FIFO this script keeps open until then, and uinput unregisters its device at
# the end of its input. While it runs, dumpsys input must list the device
# (else exit 2, with what came back). On any exit (an interrupt too) the
# FIFO is closed, adb and the remote uinput are ended, and the device must be
# gone from dumpsys input (else exit 1). Probed 2026-12-12: /system/bin/uinput
# exists on the tablet and adb's shell is in group uhid (3011).
# Run inside a device sequence holding env.sh's device_lock (this script
# checks it, exit 2 otherwise). Prints "uinput_pad: ..." lines.
set -eu
setopt pipefail
source "${0:A:h}/env.sh"
zmodload zsh/datetime

NAME="GTA2 test gamepad"
usage() { print -u2 "usage: uinput_pad.sh SECONDS [A_AT_S]   (SECONDS 2..600, A_AT_S 1..SECONDS-1)"; exit 1 }
(( $# == 1 || $# == 2 )) || usage
secs=$1 a_at=${2:-}
[[ $secs == <-> ]] && (( secs >= 2 && secs <= 600 )) || usage
[[ -z $a_at ]] || { [[ $a_at == <-> ]] && (( a_at >= 1 && a_at < secs )) || usage }

device_lock_held || exit 2

tmp=$(mktemp -d "${TMPDIR:-/tmp}/gta2-uinput.XXXXXX")
fifo=$tmp/in out=$tmp/out
mkfifo "$fifo"
adb_pid= remote= open=0 sleep_pid=

listed() { $ADB shell dumpsys input </dev/null 2>/dev/null | grep -qF "$NAME" }
# The cleanup, on every exit: EOF to uinput (the device unregisters), adb and the remote command ended, the
# device gone. It sets the exit code 1 when the device stays listed.
finish() {
    local rc=$? i
    setopt localoptions noerrexit        # every step runs: a kill of a process already gone is not the end
    trap - EXIT INT TERM HUP
    [[ -n $sleep_pid ]] && kill $sleep_pid 2>/dev/null
    (( open )) && { exec 3>&-; open=0 }
    for (( i = 0; i < 10; i++ )); do [[ -n $adb_pid ]] && kill -0 $adb_pid 2>/dev/null || break; sleep 0.5; done
    [[ -n $adb_pid ]] && kill $adb_pid 2>/dev/null
    [[ -n $remote ]] && $ADB shell kill $remote </dev/null >/dev/null 2>&1
    for (( i = 0; i < 10; i++ )); do listed || break; sleep 0.5; done
    if listed; then
        print -u2 "uinput_pad: $NAME is still listed by dumpsys input after the end (remote pid ${remote:-unknown})"
        rc=1
    elif [[ -n $adb_pid ]]; then
        print -r -- "uinput_pad: $NAME gone"
    fi
    rm -rf "$tmp"
    exit $rc
}
trap finish EXIT
trap 'exit 130' INT TERM HUP

# The script: register, then the button (if asked), then a delay to SECONDS (uinput's delays count from the
# registration). The FIFO stays open until SECONDS too, so the end does not depend on how uinput reads its input.
{
    print -r -- '{"id": 1, "command": "register", "name": "'"$NAME"'", "vid": 0x045e, "pid": 0x02ea, "bus": "usb",
 "configuration": [
  {"type": "UI_SET_EVBIT", "data": ["EV_KEY", "EV_ABS"]},
  {"type": "UI_SET_KEYBIT", "data": ["BTN_SOUTH", "BTN_EAST", "BTN_C", "BTN_NORTH", "BTN_WEST", "BTN_Z", "BTN_TL",
   "BTN_TR", "BTN_TL2", "BTN_TR2", "BTN_SELECT", "BTN_START", "BTN_MODE", "BTN_THUMBL", "BTN_THUMBR"]},
  {"type": "UI_SET_ABSBIT", "data": ["ABS_X", "ABS_Y", "ABS_Z", "ABS_RX", "ABS_RY", "ABS_RZ", "ABS_HAT0X", "ABS_HAT0Y"]}
 ],
 "abs_info": [
  {"code": "ABS_X", "info": {"value": 0, "minimum": -32768, "maximum": 32767, "fuzz": 16, "flat": 128, "resolution": 0}},
  {"code": "ABS_Y", "info": {"value": 0, "minimum": -32768, "maximum": 32767, "fuzz": 16, "flat": 128, "resolution": 0}},
  {"code": "ABS_RX", "info": {"value": 0, "minimum": -32768, "maximum": 32767, "fuzz": 16, "flat": 128, "resolution": 0}},
  {"code": "ABS_RY", "info": {"value": 0, "minimum": -32768, "maximum": 32767, "fuzz": 16, "flat": 128, "resolution": 0}},
  {"code": "ABS_Z", "info": {"value": 0, "minimum": 0, "maximum": 1023, "fuzz": 0, "flat": 0, "resolution": 0}},
  {"code": "ABS_RZ", "info": {"value": 0, "minimum": 0, "maximum": 1023, "fuzz": 0, "flat": 0, "resolution": 0}},
  {"code": "ABS_HAT0X", "info": {"value": 0, "minimum": -1, "maximum": 1, "fuzz": 0, "flat": 0, "resolution": 0}},
  {"code": "ABS_HAT0Y", "info": {"value": 0, "minimum": -1, "maximum": 1, "fuzz": 0, "flat": 0, "resolution": 0}}
 ]}'
    rest=$(( secs * 1000 ))
    if [[ -n $a_at ]]; then
        print -r -- '{"id": 1, "command": "delay", "duration": '$(( a_at * 1000 ))'}'
        print -r -- '{"id": 1, "command": "inject", "events": ["EV_KEY", "BTN_SOUTH", 1, "EV_SYN", "SYN_REPORT", 0]}'
        print -r -- '{"id": 1, "command": "delay", "duration": 250}'
        print -r -- '{"id": 1, "command": "inject", "events": ["EV_KEY", "BTN_SOUTH", 0, "EV_SYN", "SYN_REPORT", 0]}'
        rest=$(( rest - a_at * 1000 - 250 ))
    fi
    print -r -- '{"id": 1, "command": "delay", "duration": '$rest'}'
} > "$tmp/script.json"

t0=$EPOCHREALTIME
# The remote shell says its pid, then becomes uinput (the same pid: /system/bin/uinput execs app_process).
$ADB shell 'echo "remote pid $$"; exec uinput -' < "$fifo" > "$out" 2>&1 &
adb_pid=$!
exec 3> "$fifo"
open=1
cat "$tmp/script.json" >&3

for (( i = 0; i < 20; i++ )); do
    [[ -z $remote ]] && remote=$(sed -n 's/^remote pid \([0-9][0-9]*\).*/\1/p' "$out" | head -1)
    listed && break
    sleep 0.25
done
# the pid line comes before the registration: read again when the pad was listed before the line was seen
[[ -z $remote ]] && remote=$(sed -n 's/^remote pid \([0-9][0-9]*\).*/\1/p' "$out" | head -1)
if ! listed; then
    print -u2 "uinput_pad: dumpsys input does not list $NAME 5 s after the registration; uinput said:"
    tr -d '\r' < "$out" >&2
    exit 2
fi
print -r -- "uinput_pad: $NAME registered (remote pid ${remote:-unknown}) for $secs s${a_at:+, BTN_SOUTH at $a_at s}"
left=$(( secs - (EPOCHREALTIME - t0) ))
# In the background with wait, so a TERM (session.sh's exit hook) is taken at once, not after the sleep.
if (( left > 0 )); then sleep $left & sleep_pid=$!; wait $sleep_pid; fi
exec 3>&-
open=0
wait $adb_pid 2>/dev/null || true
print -r -- "uinput_pad: $secs s over"
