#!/usr/bin/env bash
# Kmessaging for Windows (x64, Windows 10 and newer), inside the container of
# docker/Dockerfile.windows (./build-local.sh windows), linked statically: one
# .exe with Qt, KDE Frameworks, FFmpeg, TDLib and libsession in it (their
# static builds: MSYS2's and packaging/windows/build-static.sh's), beside the
# bridge daemon:
#   dist/Kmessaging-<version>-windows-x64-setup.exe   installer (NSIS, Program Files, with the update service)
#   dist/Kmessaging-<version>-windows-x64.zip         portable folder
# WhatsApp, Messenger, Instagram and Signal (kmessaging-bridged), Telegram (TDLib) and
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
    ICON=packaging/windows/kmessaging-dev.ico
else
    EXE=kmessaging BRIDGED=kmessaging-bridged DISPLAY="Kmessaging" BASE=Kmessaging
    ICON=packaging/windows/kmessaging-stable.ico
fi
log() { echo "==> Windows: $*"; }

STATIC=/opt/kmstatic
if [[ ! -f "$STATIC/.done-kf-prison" || ! -f "$STATIC/.done-breeze-dark-links" || ! -f "$STATIC/.done-ffmpeg-ogg" ]]; then
    echo "BŁĄD [Windows]: obraz bez bibliotek statycznych ($STATIC); przebuduj obraz:" >&2
    echo "  docker build -t kmessaging-build:windows -f docker/Dockerfile.windows packaging/windows" >&2
    exit 1
fi
TD_COMMIT="$(sed -n 's/^TD_COMMIT=//p' packaging/windows/build-tdlib.sh)"
if [[ ! -f "$STATIC/.done-td-$TD_COMMIT" ]]; then
    echo "BŁĄD [Windows]: w obrazie inna wersja TDLib niż w packaging/windows/build-tdlib.sh; przebuduj obraz:" >&2
    echo "  docker build -t kmessaging-build:windows -f docker/Dockerfile.windows packaging/windows" >&2
    exit 1
fi

# the two Qts: the build machine's tools write for their own version
qhost="$(sed -nE 's/^set\(PACKAGE_VERSION "([0-9.]+)"\)/\1/p' /usr/lib/cmake/Qt6/Qt6ConfigVersion.cmake)"
qtarget="$(sed -nE 's/^set\(PACKAGE_VERSION "([0-9.]+)"\)/\1/p' "$SYS/qt6-static/lib/cmake/Qt6/Qt6ConfigVersion.cmake")"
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

# --- the bridge daemon (Go; SQLite and WebP through cgo, with MinGW; the C
# runtime linked in)
log "libsignal"
SIGNAL="$(PROTOC="$PROTOC" bash packaging/libsignal.sh /src/build-dist/cache/libsignal windows | tail -1)"
cp "$SYS/lib/libz.a" "$SIGNAL/"   # (what its Go flags name, static)
log "$BRIDGED.exe $VERSION"
(cd bridged
 export GOOS=windows GOARCH=amd64 CGO_ENABLED=1 CC=x86_64-w64-mingw32-gcc CXX=x86_64-w64-mingw32-g++
 export GOMODCACHE=/src/build-dist/cache/gomod GOCACHE=/src/build-dist/cache/gobuild-windows GOFLAGS=-modcacherw
 go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2
 # -H windowsgui: started by the app, without a console window of its own
 export CGO_LDFLAGS="-L$SIGNAL"
 go build -tags signal -trimpath -buildvcs=false \
    -ldflags "-s -w -H windowsgui -extldflags '-static -L$SIGNAL -lkmsignal -lntdll -luserenv' -X main.version=$VERSION" \
    -o "$WORK/$BRIDGED.exe" ./cmd/kmessaging-bridged)

# --- the app (the flavour given each time: the build folder is shared by
# both branches, and CMake would keep the one it saw first), with Session's libsession-util built in (its source, with our
# patches, kept in the cache as for the Linux packages)
log "$EXE.exe $VERSION"
LIBSESSION="$(bash packaging/libsession.sh /src/build-dist/cache/libsession-src)"
cmake -S . -B "$WORK/build" -G Ninja \
    -DKMESSAGING_LIBSESSION_SOURCE="$LIBSESSION" \
    -DCMAKE_TOOLCHAIN_FILE="$PWD/packaging/windows/toolchain-mingw64-static.cmake" \
    -DMSYS2_ROOT=$MSYS2 -DKMSTATIC_PREFIX=$STATIC -DCMAKE_BUILD_TYPE=Release -DKMESSAGING_TDLIB_STATIC=ON \
    -DTd_DIR="$STATIC/lib/cmake/Td" \
    -DKMESSAGING_HOST_PROTOC="$PROTOC" -DECM_DIR=/usr/share/ECM/cmake -DKMESSAGING_DEV=$DEV -DKMESSAGING_WEBVIEW2_DIR=/opt/webview2 >"$WORK/cmake.log" \
    || { tail -30 "$WORK/cmake.log" >&2; exit 1; }
cmake --build "$WORK/build"
# the unstripped one stays in the build folder: crash logs name module+offset,
# its symbols turn them into functions
x86_64-w64-mingw32-strip -o "$WORK/$EXE.exe" "$WORK/build/bin/$EXE.exe"
# the update service (installer only: the portable app replaces its files itself)
x86_64-w64-mingw32-strip -o "$WORK/$EXE-update.exe" "$WORK/build/bin/$EXE-update.exe"

# the bridges' login window
x86_64-w64-mingw32-strip -o "$WORK/$EXE-weblogin.exe" "$WORK/build/bin/$EXE-weblogin.exe"

# --- the folder: the programs, nothing else; none may ask for a DLL
# that Windows does not have (one from MSYS2's tree would mean a library
# left dynamic)
log "folder"
APP="$WORK/$BASE"
rm -rf "$APP"
mkdir -p "$APP"
cp "$WORK/$EXE.exe" "$WORK/$BRIDGED.exe" "$WORK/$EXE-weblogin.exe" "$APP/"
# what finds Windows' WebView2 for the login window (Microsoft's, BSD)
cp /opt/webview2/WebView2Loader.dll "$APP/"
cp /opt/webview2/LICENSE "$APP/LICENSE.WebView2Loader.txt"
cp LICENSE "$APP/LICENSE.txt"
cp assets/LICENSE.icons "$APP/LICENSE.icons.txt"
cp assets/LICENSE.fluentemoji "$APP/LICENSE.fluentemoji.txt"
python3 packaging/windows/check-imports.py --sysroot $SYS "$APP/$EXE.exe" "$APP/$BRIDGED.exe" "$APP/$EXE-weblogin.exe" "$WORK/$EXE-update.exe"

name="$BASE-$VERSION-windows-x64"
# --- the portable zip (the folder in it)
log "$name.zip"
rm -f "/src/dist/$name.zip"
(cd "$WORK" && zip -q -r -9 "/src/dist/$name.zip" "$BASE")

# --- the installer: the folder and the update service
log "$name-setup.exe"
cp "$WORK/$EXE-update.exe" "$APP/"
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
