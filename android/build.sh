#!/usr/bin/env bash
# The app's .apk for one kind of processor, after android/sdk.sh and
# android/deps.sh:
#   android/in.sh android/build.sh [x86_64|arm64-v8a]
# x86_64 for the emulator, arm64-v8a for phones.
# Session's libraries are built with the app, the first time (some minutes).
# KM_DEBUGGABLE=1: one that can be given the demo network (android/README.md).
# Signed with a key of this machine's own: for trying, not for giving out.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ABI="${1:-x86_64}" API=28 QT_VERSION=6.12.1
ROOT="$PWD" A="$PWD/build-dist/android"
P="$A/$ABI" B="$A/app/$ABI" BT="$ANDROID_HOME/build-tools/36.0.0"
export ANDROID_SDK_ROOT="$ANDROID_HOME"
CLANG="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin"
case "$ABI" in
    x86_64) arch=amd64 triple=x86_64-linux-android rust=x86_64-linux-android qt=x86_64 ;;
    arm64-v8a) arch=arm64 triple=aarch64-linux-android rust=aarch64-linux-android qt=arm64_v8a ;;
    *) echo "unknown ABI: $ABI" >&2; exit 1 ;;
esac
QT="$A/qt/$QT_VERSION/android_$qt" QT_HOST="$A/qt/$QT_VERSION/gcc_64"
for part in qt openssl protobuf tdlib ffmpeg kde signal; do
    [[ -f "$P/.done-$part" ]] || { echo "missing: android/in.sh android/deps.sh $ABI $part" >&2; exit 1; }
done
mkdir -p "$B/lib"

# --- the bridge
# (pages of 16 KB: Android 15 and later may have them)
signal="$(ls -d "$A/libsignal/android-$rust"-*/ | tail -1)"
GOOS=android GOARCH=$arch CC="$CLANG/$triple$API-clang" CXX="$CLANG/$triple$API-clang++" SIGNAL_DIR="${signal%/}" \
    CGO_LDFLAGS="-Wl,-z,max-page-size=16384 -Wl,-soname,libkmbridge.so" bridged/build-lib.sh "$B/lib/libkmbridge.so"
libs="$B/lib/libkmbridge.so;$P/extra/libcrypto_3.so;$P/extra/libssl_3.so"

# --- the app
LIBSESSION="$(bash packaging/libsession.sh "$A/libsession-src")"
# (said each time: the folder built in remembers the other branch's)
FLAVOUR="$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)"
# (and its program would go into the package too)
if [[ "$FLAVOUR" == ON ]]; then other=libkmessaging_; else other=libkmessaging-dev_; fi
find "$B/build/android-build" -name "$other*.so" -delete 2>/dev/null || true
export PKG_CONFIG_LIBDIR="$P/lib/pkgconfig" QT_HOST_PATH="$QT_HOST"
cmake -S . -B "$B/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$QT/lib/cmake/Qt6/qt.toolchain.cmake" \
    -DQT_HOST_PATH="$QT_HOST" -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" -DANDROID_ABI="$ABI" \
    -DANDROID_PLATFORM=android-$API -DCMAKE_FIND_ROOT_PATH="$P;$QT;$A/host" -DCMAKE_PREFIX_PATH="$P;$A/host" \
    -DECM_DIR="$A/host/share/ECM/cmake" -DKMESSAGING_HOST_PROTOC="$A/host/bin/protoc" -DOPENSSL_ROOT_DIR="$P" -DOPENSSL_USE_STATIC_LIBS=ON \
    -DKMESSAGING_TDLIB_STATIC=ON -DKMESSAGING_FFMPEG_STATIC=ON -DKMESSAGING_SESSION=ON -DKMESSAGING_LIBSESSION_SOURCE="$LIBSESSION" -DKMESSAGING_ANDROID_LIBS="$libs" \
    -DKMESSAGING_DEV="$FLAVOUR" -DCMAKE_INSTALL_PREFIX="$B/install" > "$B/cmake.log" 2>&1 || { tail -40 "$B/cmake.log" >&2; exit 1; }
cmake --build "$B/build" -j "${JOBS:-$(nproc)}" --target apk > "$B/build.log" 2>&1 || { grep -m12 -A6 'error:\|FAILED\|went wrong' "$B/build.log" || tail -40 "$B/build.log"; exit 1; } >&2

apk="$(find "$B/build/android-build" -name '*release*.apk' -printf '%T@ %p\n' | sort -n | tail -1 | cut -d' ' -f2-)"
KEY="$A/home/debug.keystore"
[[ -f "$KEY" ]] || keytool -genkeypair -keystore "$KEY" -storepass android -alias debug -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Kmessaging trial" 2>/dev/null
python3 -I android/check-libs.py "$apk" "$B/build/android-build/res/values/libs.xml" "$CLANG/llvm-readelf"
"$BT/zipalign" -f -P 16 4 "$apk" "$B/aligned.apk"
"$BT/apksigner" sign --ks "$KEY" --ks-pass pass:android --out "$A/kmessaging-$ABI.apk" "$B/aligned.apk"
rm -f "$B/aligned.apk"
echo "$A/kmessaging-$ABI.apk ($(du -h "$A/kmessaging-$ABI.apk" | cut -f1))"
