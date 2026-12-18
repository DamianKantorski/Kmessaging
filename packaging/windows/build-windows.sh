#!/usr/bin/env bash
# Kmessaging for Windows (x64, Windows 10 and newer), inside the container of
# docker/Dockerfile.windows (./build-local.sh windows):
#   dist/Kmessaging-<version>-windows-x64-setup.exe   installer (NSIS, per user)
#   dist/Kmessaging-<version>-windows-x64.zip         portable folder
# WhatsApp, Messenger and Instagram (kmessaging-bridged), Telegram (TDLib) and
# Session (libsession-util).
# (Kmessaging-dev-… from the dev branch), each with its .sha256.
# Build folders and Go's caches stay in build-dist/windows and build-dist/cache.
{
set -euo pipefail
trap 'echo "BŁĄD [Windows]: przerwano w linii $LINENO: $BASH_COMMAND" >&2' ERR
cd /src

MSYS2=/opt/msys2
SYS=$MSYS2/ucrt64
WORK=/src/build-dist/windows
mkdir -p "$WORK" /src/dist /src/build-dist/cache/gomod /src/build-dist/cache/gobuild-windows

VERSION="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
DEV="$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)"
if [[ "$DEV" == ON ]]; then
    EXE=kmessaging-dev BRIDGED=kmessaging-dev-bridged DISPLAY="Kmessaging dev" BASE=Kmessaging-dev
    NOTIFYRC=packaging/dev/kmessaging-dev.notifyrc ICON=packaging/windows/kmessaging-dev.ico
else
    EXE=kmessaging BRIDGED=kmessaging-bridged DISPLAY="Kmessaging" BASE=Kmessaging
    NOTIFYRC=packaging/kmessaging.notifyrc ICON=packaging/windows/kmessaging-stable.ico
fi
log() { echo "==> Windows: $*"; }

# the two Qts: the build machine's tools write for their own version
qhost="$(sed -nE 's/^set\(PACKAGE_VERSION "([0-9.]+)"\)/\1/p' /usr/lib/cmake/Qt6/Qt6ConfigVersion.cmake)"
qtarget="$(sed -nE 's/^set\(PACKAGE_VERSION "([0-9.]+)"\)/\1/p' "$SYS/lib/cmake/Qt6/Qt6ConfigVersion.cmake")"
if [[ "$qhost" != "$qtarget" ]]; then
    echo "BŁĄD [Windows]: Qt w obrazie $qhost, Qt dla Windows (MSYS2) $qtarget; przebuduj obraz:" >&2
    echo "  docker build --no-cache -t kmessaging-build:windows -f docker/Dockerfile.windows packaging/windows" >&2
    exit 1
fi

# protoc of the same version as MSYS2's protobuf (its code checks for it)
pbver="$(pacman --root $MSYS2 --dbpath $MSYS2/var/lib/pacman -Q mingw-w64-ucrt-x86_64-protobuf | sed -E 's/.* ([0-9.]+)-[0-9]+$/\1/')"
PROTOC="/src/build-dist/cache/protoc-$pbver/bin/protoc"
if [[ ! -x "$PROTOC" ]]; then
    log "protoc $pbver"
    tmp="$(mktemp -d)"
    curl -fsSL -o "$tmp/protoc.zip" \
        "https://github.com/protocolbuffers/protobuf/releases/download/v$pbver/protoc-$pbver-linux-x86_64.zip"
    mkdir -p "$(dirname "$(dirname "$PROTOC")")"
    unzip -q -o "$tmp/protoc.zip" -d "/src/build-dist/cache/protoc-$pbver"
    rm -rf "$tmp"
fi

# --- the bridge daemon (Go; SQLite and WebP through cgo, with MinGW)
log "$BRIDGED.exe $VERSION"
(cd bridged
 export GOOS=windows GOARCH=amd64 CGO_ENABLED=1 CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++
 export GOMODCACHE=/src/build-dist/cache/gomod GOCACHE=/src/build-dist/cache/gobuild-windows GOFLAGS=-modcacherw
 go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2
 # -H windowsgui: started by the app, without a console window of its own
 go build -trimpath -buildvcs=false -ldflags "-s -w -H windowsgui -X main.version=$VERSION" \
    -o "$WORK/$BRIDGED.exe" ./cmd/kmessaging-bridged)

# MSYS2's import libraries of its GCC runtime (from the image), linked ahead
# of the compiler's
IMPLIBS=$MSYS2/implibs
if [[ ! -f "$IMPLIBS/libstdc++.dll.a" ]]; then
    echo "BŁĄD [Windows]: obraz bez $IMPLIBS (bibliotek importu MSYS2); przebuduj obraz:" >&2
    echo "  docker build -t kmessaging-build:windows -f docker/Dockerfile.windows packaging/windows" >&2
    exit 1
fi

# --- the app, with Session's libsession-util built in (its source, with our
# patches, kept in the cache as for the Linux packages)
log "$EXE.exe $VERSION"
LIBSESSION="$(bash packaging/libsession.sh /src/build-dist/cache/libsession-src)"
cmake -S . -B "$WORK/build" -G Ninja \
    -DKMESSAGING_LIBSESSION_SOURCE="$LIBSESSION" \
    -DCMAKE_TOOLCHAIN_FILE=packaging/windows/toolchain-mingw64.cmake \
    -DMSYS2_ROOT=$MSYS2 -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_EXE_LINKER_FLAGS="-L$IMPLIBS" -DCMAKE_SHARED_LINKER_FLAGS="-L$IMPLIBS" \
    -DKMESSAGING_HOST_PROTOC="$PROTOC" -DECM_DIR=/usr/share/ECM/cmake >"$WORK/cmake.log" \
    || { tail -30 "$WORK/cmake.log" >&2; exit 1; }
cmake --build "$WORK/build"
# the unstripped one stays in the build folder: crash logs name module+offset,
# its symbols turn them into functions
x86_64-w64-mingw32-strip -o "$WORK/$EXE.exe" "$WORK/build/bin/$EXE.exe"

# --- one folder with everything
log "folder"
APP="$WORK/$BASE"
python3 packaging/windows/deploy.py --sysroot $SYS --exe "$WORK/$EXE.exe" \
    --bridged "$WORK/$BRIDGED.exe" --qml qml --notifyrc "$NOTIFYRC" --out "$APP"
cp LICENSE "$APP/LICENSE.txt"

name="$BASE-$VERSION-windows-x64"
# --- the portable zip (the folder in it)
log "$name.zip"
rm -f "/src/dist/$name.zip"
(cd "$WORK" && zip -q -r -9 "/src/dist/$name.zip" "$BASE")

# --- the installer
log "$name-setup.exe"
/opt/nsis/bin/makensis -V2 -INPUTCHARSET UTF8 \
    -DVERSION="$VERSION" -DDISPLAY="$DISPLAY" -DEXE="$EXE" -DBRIDGED="$BRIDGED" \
    -DSRC="$APP" -DOUTFILE="/src/dist/$name-setup.exe" -DICON="/src/$ICON" \
    packaging/windows/installer.nsi

cd /src/dist
for f in "$name.zip" "$name-setup.exe"; do
    sha256sum "$f" > "$f.sha256"
    echo "Windows: dist/$f ($(du -h "$f" | cut -f1))"
done
exit
}
