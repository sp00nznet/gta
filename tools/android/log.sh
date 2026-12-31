#!/bin/zsh
# GTA2 on Android (docs/android.md): the game's log, files/log/gta2-last.log
# (stdout and stderr go straight into it; logcat's tag GTA2 has a best-effort copy).
#   zsh tools/android/log.sh      prints the last (or the running) launch's log; exit 1 if there is none
#   zsh tools/android/log.sh -f   follows it as it grows, from its first line (Ctrl-C ends)
set -eu
source "${0:A:h}/env.sh"

if [[ ${1:-} == -f ]]; then
    exec $ADB shell run-as $PKG tail -n +1 -F files/log/gta2-last.log </dev/null
fi
if ! $ADB shell run-as $PKG test -f files/log/gta2-last.log </dev/null; then
    print -u2 "log: no files/log/gta2-last.log on the tablet"
    exit 1
fi
$ADB exec-out run-as $PKG cat files/log/gta2-last.log </dev/null
