#!/usr/bin/env bash
# Signs a package of android/build.sh with the key that stays the same
# (packaging/android-key.sh), on the host:
#   android/sign.sh [arm64-v8a|x86_64] [--dist]
# --dist: also into dist/, under the release's name and with its .sha256 (not
# one for trying, KM_DEBUGGABLE=1). The key is shown only to a container that
# runs Google's apksigner, without a network; the one that builds never has it.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ABI=arm64-v8a DIST=0
for a in "$@"; do case "$a" in --dist) DIST=1 ;; arm64-v8a|x86_64) ABI="$a" ;; *) echo "BŁĄD: nieznane $a" >&2; exit 1 ;; esac; done
KEYS="${KMESSAGING_ANDROID_KEYS:-$HOME/.config/kmessaging/android}"
A="$PWD/build-dist/android" APK="build-dist/android/kmessaging-$ABI.apk"
[[ -f "$KEYS/release.p12" && -f "$KEYS/release.pass" ]] || { echo "BŁĄD: brak klucza w $KEYS (packaging/android-key.sh)" >&2; exit 1; }
WANT="$(grep -E '^[0-9a-f]{64}$' packaging/android-cert.txt)"
run() { docker run --rm --network none --user "$(id -u):$(id -g)" -v "$A:/a" -v "$KEYS:/keys:ro" kmessaging-build:android "$@"; }
BT=/a/sdk/build-tools/36.0.0
args=(--ks /keys/release.p12 --ks-pass file:/keys/release.pass)
# (phones with a package from before 0.11: see android-key.sh)
[[ -f "$KEYS/lineage" ]] && args=(--ks /keys/trial.keystore --ks-pass pass:android --next-signer "${args[@]}" --lineage /keys/lineage --rotation-min-sdk-version 28)
run "$BT/apksigner" sign "${args[@]}" --out "/a/signed-$ABI.apk" "/a/kmessaging-$ABI.apk"
HAVE="$(run "$BT/apksigner" verify --min-sdk-version 28 --print-certs "/a/signed-$ABI.apk" | grep -oE '[0-9a-f]{64}' | head -1)"
[[ "$HAVE" == "$WANT" ]] || { rm -f "$A/signed-$ABI.apk"; echo "BŁĄD: podpis $HAVE, a w packaging/android-cert.txt jest $WANT" >&2; exit 1; }
mv "$A/signed-$ABI.apk" "$APK"; rm -f "$A/signed-$ABI.apk.idsig"
echo "Podpisano: $APK"
(( DIST )) || exit 0
info="$(run "$BT/aapt2" dump badging "/a/kmessaging-$ABI.apk")"
[[ "$info" != *application-debuggable* ]] || { echo "BŁĄD: to pakiet do prób (KM_DEBUGGABLE), nie do wydania" >&2; exit 1; }
VER="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
DEV="$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)"
if [[ "$DEV" == ON ]]; then name=Kmessaging-dev id=io.github.damiankantorski.kmessaging.dev; else name=Kmessaging id=io.github.damiankantorski.kmessaging; fi
[[ "$info" == *"package: name='$id' "*"versionName='$VER'"* ]] || { echo "BŁĄD: pakiet nie jest $name $VER — zbuduj go od nowa" >&2; exit 1; }
programs="$(unzip -Z1 "$APK" | grep -c '/libkmessaging[^/]*\.so$')"
[[ "$programs" == 1 ]] || { echo "BŁĄD: w pakiecie są $programs programy zamiast jednego" >&2; exit 1; }
mkdir -p dist; rm -f dist/"$name"-[0-9]*-android-"$ABI".apk*
cp "$APK" "dist/$name-$VER-android-$ABI.apk"
(cd dist && sha256sum "$name-$VER-android-$ABI.apk" > "$name-$VER-android-$ABI.apk.sha256")
echo "dist/$name-$VER-android-$ABI.apk"
