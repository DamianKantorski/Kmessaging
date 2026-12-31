#!/usr/bin/env bash
# The emulator without a window, in a container of its own:
#   android/emulator.sh start | adb <arguments> | shot <file.png> | stop
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
NAME=kmandroid
in_it() { docker exec "$NAME" "$@"; }
case "${1:-}" in
    start)
        docker rm -f "$NAME" >/dev/null 2>&1 || true
        KM_ANDROID_DOCKER="-d --name $NAME" android/in.sh bash -c '
            avd="$ANDROID_AVD_HOME/trial.avd"
            if [[ ! -d "$avd" ]]; then
                mkdir -p "$ANDROID_AVD_HOME"
                echo no | "$ANDROID_HOME/cmdline-tools/latest/bin/avdmanager" create avd -n trial \
                    -k "system-images;android-36;default;x86_64" -d pixel_7 >/dev/null
                printf "hw.ramSize=3072\nhw.keyboard=yes\n" >> "$avd/config.ini"
            fi
            exec emulator -avd trial -no-window -no-audio -no-boot-anim -no-snapshot -no-metrics -gpu swiftshader_indirect -cores 4' >/dev/null
        in_it adb wait-for-device
        for _ in $(seq 90); do
            [[ "$(in_it adb shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" == 1 ]] && { echo "running"; exit 0; }
            sleep 2
        done
        echo "did not start; docker logs $NAME" >&2; exit 1 ;;
    adb) shift; in_it adb "$@" ;;
    shot) in_it adb exec-out screencap -p > "$2" ;;
    stop) in_it adb emu kill >/dev/null 2>&1 || true; sleep 2; docker rm -f "$NAME" >/dev/null 2>&1 || true ;;
    *) sed -n '2,3p' "$0" >&2; exit 1 ;;
esac
