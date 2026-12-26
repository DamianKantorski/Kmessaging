#!/usr/bin/env bash
# Buduje demona kmessaging-bridged (bridged/: WhatsApp, Messenger, Instagram, Signal)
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
# odmiana (build-local.sh ją przekazuje): OFF stabilna, ON rozwojowa
# (kmessaging-dev z własnym demonem kmessaging-dev-bridged)
DEV="${KMESSAGING_DEV:-$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)}"
if [[ "$DEV" == ON ]]; then EXE=kmessaging-dev; BRIDGED=kmessaging-dev-bridged; else DEV=OFF; EXE=kmessaging; BRIDGED=kmessaging-bridged; fi
WORK="$ROOT/build-dist"
STAGE="$WORK/stage"
CACHE="$WORK/cache"
mkdir -p "$CACHE"

export GOMODCACHE="$CACHE/gomod" GOCACHE="$CACHE/gobuild" GOTOOLCHAIN=local CGO_ENABLED=1 GOFLAGS=-modcacherw
rm -rf "$WORK"/whatevr-*   # źródła whatevrd z wersji do 0.2

log "libsignal: biblioteka Signala dla demona"
signal="$(PROTOC=/opt/protobuf/bin/protoc bash "$ROOT/packaging/libsignal.sh" "$CACHE/libsignal" linux | tail -1)"

log "kmessaging-bridged $VERSION: kompilacja"
# mautrix używa encoding/json/v2: w Go 1.26 eksperyment, później wbudowany
(cd "$ROOT/bridged"
 go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2
 CGO_LDFLAGS="-L$signal" go build -tags signal -trimpath -buildvcs=false -ldflags "-s -w -X main.version=$VERSION" \
    -o "$WORK/$BRIDGED" ./cmd/kmessaging-bridged)

# Session: libsession-util wbudowany; źródła w cache.
# libsodium i ngtcp2 w wersjach, z którymi libsession jest sprawdzany: te
# dwie budują się statycznie, reszta (vips, libheif, gnutls, libevent) z systemu
log "libsession-util: źródła"
session=(-DKMESSAGING_LIBSESSION_SOURCE="$(bash "$ROOT/packaging/libsession.sh" "$WORK/cache/libsession-src")"
         -DBUILD_STATIC_libsodium=ON -DBUILD_STATIC_libngtcp2=ON)

log "kmessaging $VERSION: kompilacja"
# folder budowania z innego systemu (kompilator, Qt) nie nadaje się do dalszego
system="$(. /etc/os-release; echo "$ID $VERSION_ID")"
[[ "$(cat "$WORK/app/.system" 2>/dev/null)" == "$system" ]] || rm -rf "$WORK/app"
mkdir -p "$WORK/app"
echo "$system" > "$WORK/app/.system"
# FFmpeg wbudowany statycznie (docker/build-ffmpeg.sh): pakiet nie zależy od
# wersji libavcodec systemu
[[ -f /opt/ffmpeg/lib/pkgconfig/libavcodec.pc ]] \
    || fail "brak /opt/ffmpeg (statyczne FFmpeg); przebuduj obraz Dockera (./build-local.sh deb robi to sam)"
export PKG_CONFIG_PATH="/opt/ffmpeg/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
cmake -S "$ROOT" -B "$WORK/app" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_PREFIX_PATH="/opt/protobuf;/opt/tdlib" -DKMESSAGING_TDLIB_STATIC=ON -DKMESSAGING_DEV=$DEV \
    -DKMESSAGING_FFMPEG_STATIC=ON \
    "${session[@]}" -Wno-dev > "$WORK/cmake.log" || { cat "$WORK/cmake.log"; fail "cmake"; }
cmake --build "$WORK/app"

log "instalacja do $STAGE"
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$WORK/app" > /dev/null
install -Dm755 "$WORK/$BRIDGED" "$STAGE/usr/bin/$BRIDGED"
sed "s|kmessaging-bridged|$BRIDGED|g" packaging/kmessaging-bridged.service \
    | install -Dm644 /dev/stdin "$STAGE/usr/lib/systemd/user/$BRIDGED.service"
lic="$STAGE/usr/share/licenses/kmessaging"
install -Dm644 LICENSE "$lic/LICENSE"
install -Dm644 bridged/LICENSE.md "$lic/LICENSE.kmessaging-bridged"
install -Dm644 assets/LICENSE.emojibase "$lic/LICENSE.emojibase"
install -Dm644 assets/LICENSE.fluentemoji "$lic/LICENSE.fluentemoji"
install -Dm644 assets/LICENSE.icons "$lic/LICENSE.icons"
install -Dm644 /opt/tdlib/share/licenses/tdlib/LICENSE_1_0.txt "$lic/LICENSE.tdlib"
echo "$VERSION" > "$WORK/VERSION"
echo "$DEV" > "$WORK/FLAVOUR"
exit
}
