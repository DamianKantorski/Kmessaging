#!/usr/bin/env bash
# NSIS (the installer maker) for the build container: makensis for Linux, its
# Windows parts (stubs, plugins) with MinGW. Arch has no package of it, so it
# is built from its release sources, once, into PREFIX (cached): PREFIX/bin/makensis.
#   build-nsis.sh <prefix>
set -euo pipefail
PREFIX="${1:?usage: build-nsis.sh <prefix>}"
VER=3.11
SHA=19e72062676ebdc67c11dc032ba80b979cdbffd3886c60b04bb442cdd401ff4b

[[ -x "$PREFIX/bin/makensis" ]] && exit 0

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
curl -fsSL -o "$work/nsis.tar.bz2" "https://downloads.sourceforge.net/project/nsis/NSIS%203/$VER/nsis-$VER-src.tar.bz2"
echo "$SHA  $work/nsis.tar.bz2" | sha256sum -c --quiet -
tar -xjf "$work/nsis.tar.bz2" -C "$work"
cd "$work/nsis-$VER-src"
# makensis itself natively; the stubs and plugins (32-bit, as NSIS ships them)
# with MinGW; no docs, no tests, no Windows-only tools
scons -j"$(nproc)" -Q \
    PREFIX="$PREFIX" PREFIX_DEST= \
    SKIPUTILS="NSIS Menu,Makensisw,zip2exe,MakeLangId,SubStart,Library/RegTool,VPatch/Source/GenPat" \
    SKIPDOC=all NSIS_CONFIG_CONST_DATA_PATH=no \
    XGCC_W32_PREFIX=i686-w64-mingw32- \
    install-compiler install-stubs install-plugins install-data >"$work/build.log" 2>&1 \
    || { tail -30 "$work/build.log" >&2; exit 1; }
# makensis finds its stubs and plugins one folder up from itself
mkdir -p "$PREFIX/bin"
mv "$PREFIX/makensis" "$PREFIX/bin/makensis"
echo "NSIS $VER: $PREFIX/bin/makensis"
