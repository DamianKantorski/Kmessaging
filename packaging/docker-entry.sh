#!/usr/bin/env bash
# Uruchamiane WEWNĄTRZ kontenera Ubuntu 26.04 (docker/Dockerfile).
# TARGETS: "deb", "appimage" (domyślnie oba). Wspólny krok: demon i aplikacja
# zainstalowane do build/linux/stage, z którego powstają oba formaty.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
trap 'echo "BŁĄD: budowanie przerwane (linia $LINENO: $BASH_COMMAND)" >&2' ERR
mkdir -p "$HOME"
cd "$(dirname "${BASH_SOURCE[0]}")/.."
git config --global --add safe.directory "$PWD" 2>/dev/null || true
TARGETS="${TARGETS:-deb appimage}"
bash packaging/linux/build-stage.sh
[[ " $TARGETS " == *" deb "* ]] && bash packaging/deb/build-deb.sh
[[ " $TARGETS " == *" appimage "* ]] && bash packaging/appimage/build-appimage.sh
echo "Zbudowane w kontenerze: $TARGETS"
exit
}
