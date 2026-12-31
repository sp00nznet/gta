#!/bin/zsh
# GTA2 on Android (docs/android.md): the APK, without Gradle (the owner's
# resistance-recomp pipeline). javac (SDL's Java and GTA2Activity) -> d8 ->
# aapt2 compile and link -> the native libraries stripped and stored
# uncompressed -> zipalign (16 KB pages) -> apksigner with the debug key.
# The native libraries: libmain.so, libSDL2.so, libc++_shared.so and ffmpeg's
# four (tools/android/build_ffmpeg.sh). ffmpeg's licence (COPYING.LGPLv2.1,
# from its tarball) and configure line go in assets/licenses/.
#   zsh tools/android/package_apk.sh            writes build-android/gta2-recomp.apk
#   zsh tools/android/package_apk.sh --install  and installs it on the tablet ($ADB install -r -g)
# Run after tools/android/build.sh, through the machine slot. The APK holds no
# game data and no keys; the key is ~/.android/debug.keystore (made if
# missing), never a release key, never committed.
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

JAVA_HOME=${JAVA_HOME:-/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home}
export JAVA_HOME PATH=$JAVA_HOME/bin:$PATH
JAR=$ANDROID_HOME/platforms/android-35/android.jar
SDL2=$GTA2_ANDROID_SRC/SDL2-2.32.10
FFMPEG=$GTA2_ANDROID_BUILD/ffmpeg-install
FFMPEG_SRC=$GTA2_ANDROID_SRC/ffmpeg-9.1
FFMPEG_LIBS=(libavformat.so libavcodec.so libavutil.so libswresample.so)
APP=$REPO/android/app
OUT=$GTA2_ANDROID_BUILD/apk
APK=$GTA2_ANDROID_BUILD/gta2-recomp.apk
LIBC=$ANDROID_NDK/toolchains/llvm/prebuilt/darwin-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so

die() { print -u2 "package: $*"; exit 1 }
[[ -x $BT/aapt2 && -f $JAR ]] || die "no build-tools ($BT) or android-35 platform ($JAR)"
[[ -d $SDL2/android-project ]] || die "no $SDL2/android-project (zsh tools/android/fetch_deps.sh)"
for lib in libmain.so libSDL2.so; do
    [[ -f $GTA2_ANDROID_BUILD/$lib ]] || die "no $GTA2_ANDROID_BUILD/$lib (zsh tools/android/build.sh)"
done
[[ -f $LIBC ]] || die "no $LIBC"
for lib in $FFMPEG_LIBS; do
    [[ -f $FFMPEG/lib/$lib ]] || die "no $FFMPEG/lib/$lib (zsh tools/android/build_ffmpeg.sh)"
done
[[ -f $FFMPEG/CONFIGURATION.txt ]] || die "no $FFMPEG/CONFIGURATION.txt (zsh tools/android/build_ffmpeg.sh)"
[[ -f $FFMPEG_SRC/COPYING.LGPLv2.1 ]] || die "no $FFMPEG_SRC/COPYING.LGPLv2.1 (zsh tools/android/fetch_deps.sh)"

rm -rf "$OUT"
mkdir -p "$OUT/classes" "$OUT/stage/lib/arm64-v8a" "$OUT/stage/assets/licenses" "$OUT/res"

print "package: java"
javac -nowarn --release 11 -encoding UTF-8 -cp "$JAR" -d "$OUT/classes" \
    $SDL2/android-project/app/src/main/java/org/libsdl/app/*.java \
    $APP/java/io/github/gta2recomp/*.java 2> "$OUT/javac.log" || { cat "$OUT/javac.log"; die "javac failed" }
"$BT/d8" --release --min-api 31 --lib "$JAR" --output "$OUT/stage" ${(f)"$(find "$OUT/classes" -name '*.class')"} \
    || die "d8 failed"

print "package: resources"
# The app's own resources, and SDL's stock launcher icons (mipmap-*), copied from the SDL source, not committed.
cp -R "$APP/res/." "$OUT/res/"
cp -R $SDL2/android-project/app/src/main/res/mipmap-*(/) "$OUT/res/"
"$BT/aapt2" compile --dir "$OUT/res" -o "$OUT/res.zip" || die "aapt2 compile failed"
"$BT/aapt2" link -o "$OUT/base.apk" -I "$JAR" --manifest "$APP/AndroidManifest.xml" \
    --min-sdk-version 31 --target-sdk-version 35 --debug-mode "$OUT/res.zip" || die "aapt2 link failed"

print "package: native libraries (stripped copies; the build folder keeps the unstripped ones)"
S=$OUT/stage/lib/arm64-v8a
for lib in libmain.so libSDL2.so; do
    "$NDK_BIN/llvm-strip" --strip-unneeded -o "$S/$lib" "$GTA2_ANDROID_BUILD/$lib" || die "strip $lib failed"
done
for lib in $FFMPEG_LIBS; do
    "$NDK_BIN/llvm-strip" --strip-unneeded -o "$S/$lib" "$FFMPEG/lib/$lib" || die "strip $lib failed"
done
cp "$LIBC" "$S/"

print "package: ffmpeg's licence and configure line (assets/licenses)"
cp "$FFMPEG_SRC/COPYING.LGPLv2.1" "$OUT/stage/assets/licenses/ffmpeg-COPYING.LGPLv2.1"
cp "$FFMPEG/CONFIGURATION.txt" "$OUT/stage/assets/licenses/ffmpeg-configuration.txt"

cp "$OUT/base.apk" "$OUT/unaligned.apk"
(cd "$OUT/stage" && zip -q "$OUT/unaligned.apk" classes.dex && zip -q -r "$OUT/unaligned.apk" assets \
    && zip -q -0 -r "$OUT/unaligned.apk" lib) || die "zip failed"
"$BT/zipalign" -P 16 -f 4 "$OUT/unaligned.apk" "$OUT/aligned.apk" || die "zipalign failed"

ks=$HOME/.android/debug.keystore
if [[ ! -f $ks ]]; then
    mkdir -p "$HOME/.android"
    keytool -genkeypair -keystore "$ks" -storepass android -keypass android -alias androiddebugkey \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Android Debug,O=Android,C=US" >/dev/null 2>&1 \
        || die "keytool failed"
fi
"$BT/apksigner" sign --ks "$ks" --ks-key-alias androiddebugkey --ks-pass pass:android --key-pass pass:android \
    --out "$APK" "$OUT/aligned.apk" || die "apksigner failed"
"$BT/zipalign" -c -P 16 4 "$APK" || die "the APK is not 16 KB aligned"
print "package: $APK ($(du -h "$APK" | cut -f1))"

if [[ ${1:-} == --install ]]; then
    $ADB install -r -g "$APK" </dev/null || die "install on $GTA2_ANDROID_SERIAL failed"
    print "package: installed $PKG on $GTA2_ANDROID_SERIAL"
fi
