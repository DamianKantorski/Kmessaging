#!/usr/bin/env bash
# The trial's .apk, with the SDK's own tools (no Gradle):
#   android/in.sh android/trial/build.sh [x86_64] [arm64-v8a]
# x86_64 for the emulator, arm64-v8a for phones. Signal is not in it yet.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
ROOT="$PWD" OUT="$PWD/build-dist/android/trial" API=28
BT="$ANDROID_HOME/build-tools/36.0.0" JAR="$ANDROID_HOME/platforms/android-36/android.jar"
CLANG="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin"
ABIS=("$@"); [[ ${#ABIS[@]} -gt 0 ]] || ABIS=(x86_64 arm64-v8a)
rm -rf "$OUT/apk" "$OUT/classes"; mkdir -p "$OUT/apk/lib" "$OUT/classes"

# (pages of 16 KB: Android 15 and later may have them)
export CGO_LDFLAGS="-Wl,-z,max-page-size=16384 -Wl,-soname,libkmbridge.so" GOOS=android
for abi in "${ABIS[@]}"; do
    case "$abi" in
        x86_64) arch=amd64 triple=x86_64-linux-android ;;
        arm64-v8a) arch=arm64 triple=aarch64-linux-android ;;
        *) echo "unknown ABI: $abi" >&2; exit 1 ;;
    esac
    lib="$OUT/apk/lib/$abi"; mkdir -p "$lib"
    GOARCH=$arch CC="$CLANG/$triple$API-clang" CXX="$CLANG/$triple$API-clang++" bridged/build-lib.sh "$lib/libkmbridge.so"
    "$CLANG/$triple$API-clang" -shared -fPIC -O2 -Wall -Wextra -Werror -Wl,-z,max-page-size=16384 -Ibridged/cmd/libkmbridge \
        -o "$lib/libkmshim.so" -DKM_CLASS='"io/github/damiankantorski/kmessaging/trial/Bridge"' android/shim.c -L"$lib" -lkmbridge
    echo "$abi: $(du -h "$lib/libkmbridge.so" | cut -f1)"
done

mapfile -t java < <(find android/trial/java -name '*.java')
javac -nowarn --release 17 -Xlint:-options -classpath "$JAR" -d "$OUT/classes" "${java[@]}"
mapfile -t classes < <(find "$OUT/classes" -name '*.class')
"$BT/d8" --release --min-api $API --lib "$JAR" --output "$OUT/apk" "${classes[@]}"
"$BT/aapt2" link -o "$OUT/base.apk" -I "$JAR" --manifest android/trial/AndroidManifest.xml
# (the libraries uncompressed: they are run straight from the .apk)
(cd "$OUT/apk" && zip -q ../base.apk classes.dex && zip -q -0 -r ../base.apk lib)
"$BT/zipalign" -f -P 16 4 "$OUT/base.apk" "$OUT/aligned.apk"
KEY="$ROOT/build-dist/android/home/debug.keystore"
[[ -f "$KEY" ]] || keytool -genkeypair -keystore "$KEY" -storepass android -alias debug -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Kmessaging trial" 2>/dev/null
"$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --out "$OUT/kmessaging-trial.apk" "$OUT/aligned.apk"
rm -f "$OUT/base.apk" "$OUT/aligned.apk"
echo "$OUT/kmessaging-trial.apk ($(du -h "$OUT/kmessaging-trial.apk" | cut -f1))"
