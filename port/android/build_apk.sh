#!/bin/bash
# The Android app without Gradle, on Linux or WSL: libmain.so (port/CMakeLists.txt with the NDK), SDL3's Java and ours.
#   SDL_SRC  SDL3's source (its Java)     LIBS  a folder for each ABI (arm64-v8a, x86_64) with its libmain.so and libSDL3.so
#   OUT      where the APK goes           VER   the version, as 1.0.8
#   TU       cs_tu.xbepatch, version 2 (scripts/tu_patch.py make --zlib)
#   KEYSTORE / KEYSTORE_PASS / KEY_ALIAS  the signing key (else a debug key made in OUT). Phones update the app only from
#            the same key: keep it.
#   DEBUGGABLE=1   a test build: adb run-as works
# From the Marvel vs. Capcom 2 port.
set -e
APP=$(cd "$(dirname "$0")" && pwd)
SDK=${ANDROID_SDK:-/opt/android-sdk}; NDK=${ANDROID_NDK:-/opt/android-ndk-r27c}
BT=$SDK/build-tools/34.0.0; JAR=$SDK/platforms/android-34/android.jar
STRIP=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip
VER=${VER:?the version, as 1.0.8}; : "${TU:?the title update patch}" "${LIBS:?}" "${OUT:?}" "${SDL_SRC:?}"
[ "$(od -An -tu4 -j4 -N4 "$TU" | tr -d ' ')" = 2 ] || { echo "$TU is not a version 2 patch"; exit 1; }
IFS=. read -r a b c <<< "${VER%%-*}"; CODE=$((a * 10000 + b * 100 + c))
rm -rf "$OUT/stage" "$OUT/classes" "$OUT/gen"; mkdir -p "$OUT/stage/assets" "$OUT/classes" "$OUT/gen"
"$BT/aapt2" compile --dir "$APP/res" -o "$OUT/res.zip"
"$BT/aapt2" link -I "$JAR" --manifest "$APP/AndroidManifest.xml" --version-code $CODE --version-name "$VER" \
    ${DEBUGGABLE:+--debug-mode} -o "$OUT/unsigned.apk" --java "$OUT/gen" "$OUT/res.zip" --auto-add-overlay
javac -nowarn --release 11 -cp "$JAR" -d "$OUT/classes" $(find "$SDL_SRC/android-project/app/src/main/java" "$APP/java" "$OUT/gen" -name '*.java') \
    2> "$OUT/javac.log" || { cat "$OUT/javac.log"; exit 1; }
"$BT/d8" --release --min-api 29 --lib "$JAR" --output "$OUT/stage" $(find "$OUT/classes" -name '*.class')
for d in "$LIBS"/*/; do
    abi=$(basename "$d"); mkdir -p "$OUT/stage/lib/$abi"
    for l in libmain.so libSDL3.so; do "$STRIP" --strip-debug -o "$OUT/stage/lib/$abi/$l" "$d/$l"; done
done
cp "$TU" "$OUT/stage/assets/cs_tu.xbepatch"; cp -r "$APP/../../borders" "$OUT/stage/assets/"
R=$APP/../..; cp "$R/LICENSE" "$OUT/stage/assets/LICENSE.txt"; cp "$R/port/LICENSE-MIT.txt" "$OUT/stage/assets/"; cp "$SDL_SRC/LICENSE.txt" "$OUT/stage/assets/SDL3-LICENSE.txt"
(cd "$OUT" && python3 - <<'PY'
import os, zipfile
with zipfile.ZipFile('unsigned.apk', 'a', zipfile.ZIP_DEFLATED) as z:
    for d, _, f in os.walk('stage'):
        for n in sorted(f): p = os.path.join(d, n); z.write(p, os.path.relpath(p, 'stage'))
PY
)
"$BT/zipalign" -p -f 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"
if [ -z "$KEYSTORE" ]; then
    KEYSTORE=$OUT/debug.keystore; KEYSTORE_PASS=android; KEY_ALIAS=csdebug
    [ -f "$KEYSTORE" ] || keytool -genkeypair -keystore "$KEYSTORE" -storepass android -keypass android -alias csdebug \
        -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Counter-Strike XB debug" > /dev/null 2>&1
fi
export KEYSTORE_PASS      # read by name, so it is in no command line
"$BT/apksigner" sign --ks "$KEYSTORE" --ks-pass env:KEYSTORE_PASS --ks-key-alias "$KEY_ALIAS" --out "$OUT/CounterStrikeXB-$VER-android-arm64.apk" "$OUT/aligned.apk"
rm -rf "$OUT/stage" "$OUT/classes" "$OUT/gen" "$OUT/unsigned.apk" "$OUT/aligned.apk" "$OUT/res.zip"
ls -la "$OUT/CounterStrikeXB-$VER-android-arm64.apk"
