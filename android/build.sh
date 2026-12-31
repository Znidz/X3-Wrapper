#!/bin/bash
# Builds build/X3-Wrapper.apk. Needs the Android SDK and NDK (ANDROID_HOME, ANDROID_NDK_HOME), a JDK, git and curl. No Gradle.
#   ABIS="arm64-v8a x86_64"     also the x86_64 libraries, for the emulator on a PC
#   DEBUG=1                     lets adb put files into the app's own folder (android/try.sh)
#   KEYSTORE_FILE, KEYSTORE_PASS, KEYSTORE_ALIAS     the signing key; without them a throwaway one is made
set -e; cd "$(dirname "$0")/.."; ROOT=$PWD; OUT=$ROOT/build/android; DEPS=$ROOT/build/deps; ABIS=${ABIS:-arm64-v8a}
SDL_VERSION=2.30.10; SEVENZIP_VERSION=24.09; CORE=e18c57469424764a191275868fa292da5899cb42
BT=$(ls -d "$ANDROID_HOME"/build-tools/3[4-9]* | sort -V | tail -1); JAR=$(ls "$ANDROID_HOME"/platforms/android-3[4-9]/android.jar | sort -V | tail -1); echo "tools: $BT, $JAR, $ANDROID_NDK_HOME"

# 1. the parts that are not ours
mkdir -p "$DEPS/inc"; cd "$DEPS"
[ -d SDL2 ] || { curl -fsSL "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL2-$SDL_VERSION.tar.gz" | tar xz; mv SDL2-$SDL_VERSION SDL2; }
[ -d 7zip ] || { curl -fsSL "https://github.com/ip7z/7zip/archive/refs/tags/$SEVENZIP_VERSION.tar.gz" | tar xz; mv 7zip-$SEVENZIP_VERSION 7zip; }
[ -d pcsx_rearmed ] || { git init -q pcsx_rearmed; cd pcsx_rearmed; git fetch -q --depth 1 https://github.com/libretro/pcsx_rearmed.git $CORE; git checkout -q FETCH_HEAD; git submodule update -q --init --recursive --depth 1; git apply "$ROOT/patches/pcsx-prims-hook.patch"; cd ..; }
ln -sfn ../SDL2/include inc/SDL2

# 2. the libraries
"$ANDROID_NDK_HOME/ndk-build" -j"$(nproc)" NDK_PROJECT_PATH="$OUT" APP_BUILD_SCRIPT="$ROOT/android/jni/Android.mk" NDK_APPLICATION_MK="$ROOT/android/jni/Application.mk" NDK_OUT="$OUT/obj" NDK_LIBS_OUT="$OUT/lib" X3_ROOT="$ROOT" X3_DEPS="$DEPS" APP_ABI="$ABIS"

# 3. the Java
rm -rf "$OUT/classes" "$OUT/dex" "$OUT/assets"; mkdir -p "$OUT/classes" "$OUT/dex" "$OUT/assets/music"
javac -nowarn -source 8 -target 8 -Xlint:-options -classpath "$JAR" -d "$OUT/classes" $(find "$DEPS/SDL2/android-project/app/src/main/java" -name '*.java') $(find "$ROOT/android/java" -name '*.java')
"$BT/d8" --release --min-api 24 --lib "$JAR" --output "$OUT/dex" $(find "$OUT/classes" -name '*.class')

# 4. the package: music samples go in as assets, with a list of them
cp -r "$ROOT/music/kits" "$OUT/assets/music/"; (cd "$OUT/assets/music" && find kits -type f | sort > files.txt)
VERSION=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' "$ROOT/src/main.c"); sed "s/versionCode=\"[0-9]*\"/versionCode=\"${VERSION_CODE:-1}\"/; s/versionName=\"[^\"]*\"/versionName=\"$VERSION\"/" "$ROOT/android/AndroidManifest.xml" > "$OUT/AndroidManifest.xml"
rm -f "$OUT/un.apk" "$OUT/al.apk"; "$BT/aapt" package -f ${DEBUG:+--debug-mode} -M "$OUT/AndroidManifest.xml" -S "$ROOT/android/res" -A "$OUT/assets" -I "$JAR" -F "$OUT/un.apk"
(cd "$OUT/dex" && "$BT/aapt" add "$OUT/un.apk" classes.dex > /dev/null); (cd "$OUT" && for a in $ABIS; do for l in SDL2 retro main; do "$BT/aapt" add un.apk lib/$a/lib$l.so > /dev/null; done; done)
"$BT/zipalign" -f -p 4 "$OUT/un.apk" "$OUT/al.apk"
if [ -z "$KEYSTORE_FILE" ]; then KEYSTORE_FILE=$OUT/throwaway.keystore; KEYSTORE_PASS=throwaway; echo "signing with a throwaway key"; [ -f "$KEYSTORE_FILE" ] || keytool -genkeypair -keystore "$KEYSTORE_FILE" -storepass throwaway -keypass throwaway -alias x3 -keyalg RSA -keysize 2048 -validity 20000 -dname "CN=X3 Wrapper" 2> /dev/null; fi
export KEYSTORE_PASS; "$BT/apksigner" sign --ks "$KEYSTORE_FILE" --ks-pass env:KEYSTORE_PASS --key-pass env:KEYSTORE_PASS ${KEYSTORE_ALIAS:+--ks-key-alias "$KEYSTORE_ALIAS"} --out "$ROOT/build/X3-Wrapper.apk" "$OUT/al.apk"
"$BT/apksigner" verify --print-certs "$ROOT/build/X3-Wrapper.apk" | grep -E "certificate (DN|SHA-256)"; ls -la "$ROOT/build/X3-Wrapper.apk"
