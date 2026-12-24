#!/usr/bin/env bash
# TDLib (Telegram) for the static Windows build, from the same pinned commit
# as the Linux packages (packaging/arch/PKGBUILD, docker/build-tdlib.sh;
# tools/update-protocols.sh changes all three): MSYS2's package, whose place
# this takes, has whatever version it had when the image was built.
#
# A layer of its own (docker/Dockerfile.windows), so that a new commit builds
# only TDLib again. TDLib makes part of its sources with programs of its own:
# first these, for this machine, then the library for Windows.
#
#   packaging/windows/build-tdlib.sh [prefix]
set -euo pipefail
TD_COMMIT=efc8bd090f5e26358dab9019714202c79ce5723e
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# build-static.sh's functions and settings (its parts are stamped done in the
# image: nothing is built again)
# shellcheck source=build-static.sh
source "$HERE/build-static.sh" "${1:-/opt/kmstatic}"
done_ "td-$TD_COMMIT" && exit 0

# gperf, which TDLib's sources are made with (from its source: the package
# lists of an older image name packages the mirrors no longer have)
if ! command -v gperf >/dev/null; then
    log "gperf"
    curl -fsSL --retry 2 -o "$WORK/gperf.tar.gz" https://ftpmirror.gnu.org/gperf/gperf-3.3.tar.gz \
        || curl -fsSL --retry 2 -o "$WORK/gperf.tar.gz" https://ftp.gnu.org/gnu/gperf/gperf-3.3.tar.gz
    echo "fd87e0aba7e43ae054837afd6cd4db03a3f2693deb3619085e6ed9d8d9604ad8  $WORK/gperf.tar.gz" | sha256sum -c --quiet
    g="$(unpack "$WORK/gperf.tar.gz")"
    (cd "$g" && ./configure --prefix="$PREFIX/host" && make -j"$JOBS" && make install) >"$WORK/gperf.log" 2>&1 \
        || { tail -30 "$WORK/gperf.log" >&2; exit 1; }
    rm -rf "$g"
    export PATH="$PREFIX/host/bin:$PATH"
fi

log "TDLib $TD_COMMIT"
src="$WORK/td" host="$WORK/td-host" bld="$WORK/td-build"
rm -rf "$src" "$host" "$bld"
mkdir -p "$src"
git -C "$src" init -q
git -C "$src" fetch -q --depth 1 https://github.com/tdlib/td.git "$TD_COMMIT"
git -C "$src" checkout -q FETCH_HEAD

run() { # <log> <command>...: its output only when it fails
    local out=$1
    shift
    "$@" >"$out" 2>&1 || { grep -m20 -B2 -A8 -E "error|Error" "$out" >&2 || tail -40 "$out" >&2; return 1; }
}
run "$host.log" cmake -S "$src" -B "$host" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTD_GENERATE_SOURCE_FILES=ON
run "$host.log" cmake --build "$host" -j "$JOBS" --target prepare_cross_compiling
rm -rf "$host"
run "$bld.log" cmake -S "$src" -B "$bld" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DMSYS2_ROOT="$MSYS2" \
    -DKMSTATIC_PREFIX="$PREFIX" -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_BUILD_TYPE=Release \
    -DTD_ENABLE_LTO=OFF -DTD_INSTALL_SHARED_LIBRARIES=OFF -DTD_INSTALL_STATIC_LIBRARIES=ON
run "$bld.log" cmake --build "$bld" -j "$JOBS" --target tdjson_static
run "$bld.log" cmake --install "$bld"
install -Dm644 "$src/LICENSE_1_0.txt" "$PREFIX/share/licenses/tdlib/LICENSE_1_0.txt"
rm -rf "$src" "$bld"
rm -f "$PREFIX"/.done-td-*
stamp "td-$TD_COMMIT"
log "TDLib: gotowe"
