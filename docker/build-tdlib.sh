#!/usr/bin/env bash
# Buduje TDLib (oficjalna biblioteka klienta Telegrama) do /opt/tdlib, z
# bibliotekami statycznymi: aplikacja linkuje tdjson_static i pakiety nie
# zależą od TDLib w czasie działania (tylko od OpenSSL i zlib z systemu).
# Wersja: przypięty commit, ten sam co w packaging/arch/PKGBUILD (_tdcommit) i
# packaging/windows/build-tdlib.sh; zmienia go tools/update-protocols.sh.
set -euo pipefail
TD_COMMIT="${TD_COMMIT:-efc8bd090f5e26358dab9019714202c79ce5723e}"
PREFIX="${PREFIX:-/opt/tdlib}"
JOBS="${JOBS:-$(nproc)}"

work="$(mktemp -d)"
git -C "$work" init -q td
git -C "$work/td" fetch -q --depth 1 https://github.com/tdlib/td.git "$TD_COMMIT"
git -C "$work/td" checkout -q FETCH_HEAD
cmake -S "$work/td" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DTD_ENABLE_LTO=OFF
cmake --build "$work/build" -j "$JOBS" --target tdjson tdjson_static
cmake --install "$work/build"
install -Dm644 "$work/td/LICENSE_1_0.txt" "$PREFIX/share/licenses/tdlib/LICENSE_1_0.txt"
rm -rf "$work"
