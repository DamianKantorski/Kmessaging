#!/usr/bin/env bash
# Google's Android tools for the trial, into build-dist/android/sdk: fetched
# once. Runs in the kmessaging-build:android container (android/in.sh).
# They come under Google's licences, which this accepts:
# https://developer.android.com/studio/terms
set -euo pipefail
SDK="${ANDROID_HOME:?run through android/in.sh}"
TOOLS=commandlinetools-linux-17093898_latest.zip
SHA1=004febf4fc1c08a429c3a8bb9811ce5b48c69652
if [[ ! -x "$SDK/cmdline-tools/latest/bin/sdkmanager" ]]; then
    tmp="$(mktemp -d "$SDK/fetch.XXXX")"
    trap 'rm -rf "$tmp"' EXIT
    curl -fsSL -o "$tmp/$TOOLS" "https://dl.google.com/android/repository/$TOOLS"
    echo "$SHA1  $tmp/$TOOLS" | sha1sum -c --quiet
    unzip -q "$tmp/$TOOLS" -d "$tmp"
    mkdir -p "$SDK/cmdline-tools"
    mv "$tmp/cmdline-tools" "$SDK/cmdline-tools/latest"
fi
yes 2>/dev/null | "$SDK/cmdline-tools/latest/bin/sdkmanager" --licenses >/dev/null || true
"$SDK/cmdline-tools/latest/bin/sdkmanager" --install \
    "platform-tools" "platforms;android-36" "build-tools;36.0.0" "ndk;${ANDROID_NDK_ROOT##*/}" \
    "emulator" "system-images;android-36;default;x86_64" >/dev/null
echo "SDK: $(du -sh "$SDK" | cut -f1) in $SDK"
