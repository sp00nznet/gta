#!/bin/zsh
# GTA2 on Android (docs/android.md), stage 2: the Vulkan helper's self-test
# (tests/android/vkh_selftest.c) on the owner's tablet. Run through the slot,
# after the build (ninja -C build-android gta2_vkh_selftest):
#   zsh tools/android/vk_selftest.sh [--again]
# Holds env.sh's device_lock and runs tablet_preflight, then pushes
# build-android/gta2-vkh-selftest to /data/local/tmp/gta2-vkh/ and runs it
# there, its pipeline cache at /data/local/tmp/gta2-vkh/cache.bin. Without
# --again that cache file is deleted first (the test expects "none yet");
# with --again the cache the run before saved must be read back. Only that
# folder is touched: the app and its files are not. Prints the test's output
# (stdout and stderr) and exits with its exit code; 2 when it could not run
# (the build missing, the device lock held elsewhere, or a preflight line).
set -u
setopt pipefail
source "${0:A:h}/env.sh"

again=
case ${1:-} in
'') ;;
--again) again=--again ;;
*) print -u2 "usage: vk_selftest.sh [--again]"; exit 2 ;;
esac
bin=$GTA2_ANDROID_BUILD/gta2-vkh-selftest
dir=/data/local/tmp/gta2-vkh
[[ -f $bin ]] || { print -r -- "vk_selftest: no $bin (ninja -C build-android gta2_vkh_selftest)"; exit 2 }

device_lock "android s2 vkh selftest" || { print -r -- "vk_selftest: device busy (the device lock $GTA2_DEVICE_LOCK stayed held)"; exit 2 }
trap device_unlock EXIT
trap 'exit 130' INT TERM HUP
pf=$(tablet_preflight) || { print -r -- "$pf"; exit 2 }

$ADB shell mkdir -p $dir </dev/null || { print -r -- "vk_selftest: cannot make $dir on the tablet"; exit 2 }
$ADB push $bin $dir/gta2-vkh-selftest </dev/null >/dev/null || { print -r -- "vk_selftest: push failed"; exit 2 }
[[ -n $again ]] || $ADB shell rm -f $dir/cache.bin $dir/cache.bin.tmp </dev/null
# adb's shell protocol gives back the remote exit code.
$ADB shell "cd $dir && chmod 755 gta2-vkh-selftest && ./gta2-vkh-selftest --cache $dir/cache.bin $again 2>&1" </dev/null \
    | tr -d '\r'
exit ${pipestatus[1]}
