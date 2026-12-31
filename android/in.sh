#!/usr/bin/env bash
# A command inside the Android container, with this folder, the tools and the
# machine's Go:  android/in.sh android/sdk.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
WORK="$ROOT/build-dist/android"
# the one Qt for Android was built with (modules/Core.json in it): its C++
# library goes into the package, an older one lacks what Qt calls
NDK=30.0.16248370
mkdir -p "$WORK/sdk" "$WORK/home" "$WORK/gocache"
kvm=()
[[ -e /dev/kvm ]] && kvm=(--device /dev/kvm --group-add "$(stat -c %g /dev/kvm)")
exec docker run --rm --init --user "$(id -u):$(id -g)" "${kvm[@]}" ${KM_ANDROID_DOCKER:-} \
    -v "$ROOT:$ROOT" -w "$ROOT" \
    -v "$(go env GOROOT):/opt/go:ro" -v "$(go env GOMODCACHE):/gomod:ro" \
    -e ANDROID_NDK_ROOT="$WORK/sdk/ndk/$NDK" -e JOBS -e KM_DEBUGGABLE \
    -e HOME="$WORK/home" -e ANDROID_HOME="$WORK/sdk" -e ANDROID_USER_HOME="$WORK/home/.android" \
    -e ANDROID_AVD_HOME="$WORK/home/.android/avd" \
    -e GOROOT=/opt/go -e GOMODCACHE=/gomod -e GOCACHE="$WORK/gocache" -e GOTOOLCHAIN=local \
    -e PATH="/opt/go/bin:$WORK/sdk/platform-tools:$WORK/sdk/emulator:/usr/local/bin:/usr/bin:/bin" \
    kmessaging-build:android "$@"
