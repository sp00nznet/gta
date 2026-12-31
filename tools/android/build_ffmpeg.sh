#!/bin/zsh
# GTA2 on Android (docs/android.md), stage 1: ffmpeg 9.1 for the Bink movies,
# LGPL 2.1 or later only, as four shared libraries (avformat, avcodec,
# swresample, avutil) with the Bink demuxer and the Bink video and audio
# decoders and nothing else. win32hle's bink.c (staged by
# cmake/Gta2Android.cmake with HLE_WITH_FFMPEG) links them.
#   zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh \
#       "android ffmpeg build (recomp-new-worl): ~6 min" zsh tools/android/build_ffmpeg.sh
# tools/android/build.sh runs it when $GTA2_ANDROID_BUILD/ffmpeg-install has no
# lib/libavformat.so. It unpacks nothing: tools/android/fetch_deps.sh puts the
# checked tarball in $GTA2_ANDROID_SRC/ffmpeg-9.1. It configures out of tree in
# $GTA2_ANDROID_BUILD/ffmpeg, installs to $GTA2_ANDROID_BUILD/ffmpeg-install and
# writes the configure line and the licence into its CONFIGURATION.txt (the APK
# carries it, with COPYING.LGPLv2.1). Exit 1 when the licence is not LGPL 2.1
# or later, when the configuration holds any other demuxer or decoder, or when a
# library's SONAME carries a version (an APK loads only lib*.so names).
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

SRC=$GTA2_ANDROID_SRC/ffmpeg-9.1
BLD=$GTA2_ANDROID_BUILD/ffmpeg
INST=$GTA2_ANDROID_BUILD/ffmpeg-install
LIBS=(avformat avcodec swresample avutil)
die() { print -u2 -r -- "ffmpeg: $*"; exit 1 }

[[ -f $SRC/configure && -f $SRC/COPYING.LGPLv2.1 ]] || die "no $SRC (zsh tools/android/fetch_deps.sh)"
[[ ! -f $SRC/config.h ]] || die "$SRC holds a config.h (configured in place): an out-of-tree build cannot use it"
[[ -x $NDK_BIN/aarch64-linux-android31-clang ]] || die "no NDK clang in $NDK_BIN"

flags=(
    --target-os=android --arch=aarch64 --cpu=armv8-a --enable-cross-compile
    --cc=$NDK_BIN/aarch64-linux-android31-clang
    --ar=$NDK_BIN/llvm-ar --nm=$NDK_BIN/llvm-nm --ranlib=$NDK_BIN/llvm-ranlib --strip=$NDK_BIN/llvm-strip
    --sysroot=$ANDROID_NDK/toolchains/llvm/prebuilt/darwin-x86_64/sysroot
    --enable-shared --disable-static --enable-pic --disable-programs --disable-doc --disable-everything
    --disable-network --disable-autodetect --disable-iconv --disable-avdevice --disable-avfilter --disable-swscale
    --enable-demuxer=bink --enable-decoder=bink --enable-decoder=binkaudio_rdft --enable-decoder=binkaudio_dct
    --extra-ldflags=-Wl,-z,max-page-size=16384 --prefix=$INST
)

rm -rf "$BLD" "$INST"
mkdir -p "$BLD"
cd "$BLD"
print -r -- "ffmpeg: configure ${flags[*]}"
"$SRC/configure" "${flags[@]}" > configure.out 2>&1 || { tail -30 configure.out; die "configure failed (see $BLD/configure.out and ffbuild/config.log)" }
licence=$(grep -m1 '^License:' configure.out || true)
[[ $licence == "License: LGPL version 2.1 or later" ]] || die "configure says '${licence:-no licence line}', not 'License: LGPL version 2.1 or later'"

cc=config_components.h
for c in CONFIG_BINK_DEMUXER CONFIG_BINK_DECODER CONFIG_BINKAUDIO_RDFT_DECODER CONFIG_BINKAUDIO_DCT_DECODER; do
    grep -q "^#define $c 1\$" $cc || die "$cc does not define $c 1"
done
n_dec=$(grep -c '^#define CONFIG_[A-Z0-9_]*_DECODER 1$' $cc || true)
n_dmx=$(grep -c '^#define CONFIG_[A-Z0-9_]*_DEMUXER 1$' $cc || true)
(( n_dec == 3 && n_dmx == 1 )) || die "$cc enables $n_dec decoders and $n_dmx demuxers, not 3 and 1"

make -j8 > make.out 2>&1 || { tail -30 make.out; die "make failed (see $BLD/make.out)" }
make install > install.out 2>&1 || { tail -30 install.out; die "make install failed (see $BLD/install.out)" }

bytes=0
for l in $LIBS; do
    so=$INST/lib/lib$l.so
    [[ -f $so && ! -L $so ]] || die "no $so (a file, not a link)"
    soname=$("$NDK_BIN/llvm-readelf" -d "$so" | awk '/SONAME/ {print $NF}')
    [[ $soname == "[lib$l.so]" ]] || die "$so has SONAME ${soname:-none}, not [lib$l.so]"
    (( bytes += $(stat -f %z "$so") ))
done

{
    print -r -- "ffmpeg 9.1 (https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz, SHA-256 in tools/android/fetch_deps.sh),"
    print -r -- "built by tools/android/build_ffmpeg.sh for GTA2 on Android as shared libraries: ${(j:, :)${(@)LIBS/#/lib}}."
    print -r -- "configure ${flags[*]}"
    print -r -- "$licence"
} > "$INST/CONFIGURATION.txt"

printf 'ffmpeg: 9.1, LGPL version 2.1 or later, bink demuxer, bink + binkaudio_rdft + binkaudio_dct decoders, %d libraries, %.1f MB\n' \
    $#LIBS $(( bytes / 1048576.0 ))
