#!/usr/bin/env bash
# Buduje demona whatevrd (z naszego forka whatevr), demona kmessaging-bridged
# (bridged/: Messenger, Instagram) i aplikację, instaluje je do build-dist/stage (/usr). Z tego drzewa powstają pakiet .deb i AppImage.
# Wersja, commit forka i suma archiwum: _whatevrver, _whatevrcommit i
# sha256sums w packaging/arch/PKGBUILD.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
log()  { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[1;31mBŁĄD [stage]: %s\033[0m\n' "$*" >&2; exit 1; }

VERSION="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
WVER="$(sed -nE 's/^_whatevrver=(.*)/\1/p' packaging/arch/PKGBUILD)"
WCOMMIT="$(sed -nE 's/^_whatevrcommit=([0-9a-f]{40})$/\1/p' packaging/arch/PKGBUILD)"
WSHA="$(sed -nE "s/^sha256sums=\('([0-9a-f]{64})'.*/\1/p" packaging/arch/PKGBUILD)"
[[ -n "$VERSION" && -n "$WVER" && -n "$WCOMMIT" && -n "$WSHA" ]] || fail "nie odczytano wersji (CMakeLists.txt, PKGBUILD)"
WORK="$ROOT/build-dist"
STAGE="$WORK/stage"
CACHE="$WORK/cache"
mkdir -p "$CACHE"

log "whatevr $WVER: źródła"
tarball="$CACHE/whatevr-$WVER.tar.gz"
[[ -f "$tarball" ]] || curl -fsSL -o "$tarball" "https://github.com/DamianKantorski/whatevr/archive/$WCOMMIT.tar.gz"
echo "$WSHA  $tarball" | sha256sum -c --quiet - || { rm -f "$tarball"; fail "zła suma kontrolna $tarball"; }
rm -rf "$WORK"/whatevr-[0-9]* "$WORK/whatevr-$WCOMMIT"   # also older versions
tar -xzf "$tarball" -C "$WORK"
mv "$WORK/whatevr-$WCOMMIT" "$WORK/whatevr-$WVER"

log "whatevrd $WVER: kompilacja"
export GOMODCACHE="$CACHE/gomod" GOCACHE="$CACHE/gobuild" GOTOOLCHAIN=local CGO_ENABLED=1 GOFLAGS=-modcacherw
go -C "$WORK/whatevr-$WVER/whatevrd" build -trimpath -buildvcs=false -tags sqlite_fts5 \
    -ldflags "-s -w -X main.version=$WVER" -o "$WORK/whatevrd" ./cmd/whatevrd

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
install -Dm755 "$WORK/whatevrd" "$STAGE/usr/bin/whatevrd"
install -Dm755 "$WORK/kmessaging-bridged" "$STAGE/usr/bin/kmessaging-bridged"
install -Dm644 packaging/kmessaging-bridged.service "$STAGE/usr/lib/systemd/user/kmessaging-bridged.service"
w="$WORK/whatevr-$WVER"
sed 's|@BINDIR@|/usr/bin|' "$w/packaging/systemd/whatevrd.service.in" > "$WORK/whatevrd.service"
install -Dm644 "$WORK/whatevrd.service" "$STAGE/usr/lib/systemd/user/whatevrd.service"
install -Dm644 "$w/packaging/systemd/whatevrd.socket" "$STAGE/usr/lib/systemd/user/whatevrd.socket"
lic="$STAGE/usr/share/licenses/kmessaging"
install -Dm644 LICENSE "$lic/LICENSE"
install -Dm644 "$w/LICENSE" "$lic/LICENSE.whatevr"
install -Dm644 bridged/LICENSE.md "$lic/LICENSE.kmessaging-bridged"
install -Dm644 "$w/whatevrd/whatsmeow/LICENSE" "$lic/LICENSE.whatsmeow"
install -Dm644 assets/LICENSE.emojibase "$lic/LICENSE.emojibase"
install -Dm644 /opt/tdlib/share/licenses/tdlib/LICENSE_1_0.txt "$lic/LICENSE.tdlib"
echo "$VERSION" > "$WORK/VERSION"
exit
}
