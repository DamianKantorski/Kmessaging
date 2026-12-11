#!/usr/bin/env bash
# Buduje demona kmessaging-bridged (bridged/: WhatsApp, Messenger, Instagram)
# i aplikację, instaluje je do build-dist/stage (/usr). Z tego drzewa powstają pakiet .deb i AppImage.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
log()  { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[1;31mBŁĄD [stage]: %s\033[0m\n' "$*" >&2; exit 1; }

VERSION="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
[[ -n "$VERSION" ]] || fail "nie odczytano wersji (CMakeLists.txt)"
WORK="$ROOT/build-dist"
STAGE="$WORK/stage"
CACHE="$WORK/cache"
mkdir -p "$CACHE"

export GOMODCACHE="$CACHE/gomod" GOCACHE="$CACHE/gobuild" GOTOOLCHAIN=local CGO_ENABLED=1 GOFLAGS=-modcacherw
rm -rf "$WORK"/whatevr-*   # źródła whatevrd z wersji do 0.2

log "kmessaging-bridged $VERSION: kompilacja"
# mautrix używa encoding/json/v2: w Go 1.26 eksperyment, później wbudowany
(cd "$ROOT/bridged"
 go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2
 go build -trimpath -buildvcs=false -ldflags "-s -w -X main.version=$VERSION" \
    -o "$WORK/kmessaging-bridged" ./cmd/kmessaging-bridged)

log "kmessaging $VERSION: kompilacja"
cmake -S "$ROOT" -B "$WORK/app" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_PREFIX_PATH="/opt/protobuf;/opt/tdlib" -DKMESSAGING_TDLIB_STATIC=ON -DKMESSAGING_DEV=OFF -Wno-dev > "$WORK/cmake.log" || { cat "$WORK/cmake.log"; fail "cmake"; }
cmake --build "$WORK/app"

log "instalacja do $STAGE"
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$WORK/app" > /dev/null
install -Dm755 "$WORK/kmessaging-bridged" "$STAGE/usr/bin/kmessaging-bridged"
install -Dm644 packaging/kmessaging-bridged.service "$STAGE/usr/lib/systemd/user/kmessaging-bridged.service"
lic="$STAGE/usr/share/licenses/kmessaging"
install -Dm644 LICENSE "$lic/LICENSE"
install -Dm644 bridged/LICENSE.md "$lic/LICENSE.kmessaging-bridged"
install -Dm644 assets/LICENSE.emojibase "$lic/LICENSE.emojibase"
install -Dm644 /opt/tdlib/share/licenses/tdlib/LICENSE_1_0.txt "$lic/LICENSE.tdlib"
echo "$VERSION" > "$WORK/VERSION"
exit
}
