#!/usr/bin/env bash
# Buduje lokalnie pakiety do wydania, do dist/:
#   dist/kmessaging_<wersja>_amd64.deb             Debian 13+/Ubuntu 25.04+  (Docker: Debian 13, glibc 2.41)
#   dist/Kmessaging-<wersja>-x86_64.AppImage       inne dystrybucje, glibc >= 2.41 (Docker: Debian 13)
#   dist/kmessaging-<wersja>-1-x86_64.pkg.tar.zst  Arch/CachyOS              (Docker: archlinux:latest)
#   dist/kmessaging-<wersja>-x86_64.flatpak        dowolna dystrybucja z Flatpakiem (flatpak-builder na hoście)
# każdy z sumą .sha256. Cache (Go, źródła) zostaje w build-dist/, więc kolejne budowania są szybsze.
#
# Użycie:  ./build-local.sh                  # deb, appimage i arch
#          ./build-local.sh deb appimage     # wybrane: deb, appimage, arch, flatpak
# Flatpak tylko na żądanie: jego manifest (packaging/flatpak/) trzeba najpierw
# przenieść na Kmessaging i dopisać moduł TDLib.
#
# Silnik: docker lub podman (DOCKER=podman). Sieć: domyślnie hosta (DOCKER_NETWORK=bridge — mostek Dockera).
# Flatpak potrzebuje flatpak-builder i środowisk z Flathuba (patrz packaging/flatpak/README.md).
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

VERSION="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
TARGETS="${*:-deb appimage arch}"
for t in $TARGETS; do
    [[ "$t" =~ ^(deb|appimage|arch|flatpak)$ ]] || { echo "BŁĄD: nieznany cel '$t' (deb, appimage, arch, flatpak)" >&2; exit 1; }
done
has() { [[ " $TARGETS " == *" $1 "* ]]; }

ENGINE="${DOCKER:-docker}"
NET="${DOCKER_NETWORK:-host}"
if has deb || has appimage || has arch; then
    command -v "$ENGINE" >/dev/null || { echo "BŁĄD: brak polecenia $ENGINE" >&2; exit 1; }
    if ! "$ENGINE" info >/dev/null 2>&1; then
        echo "BŁĄD: $ENGINE nie odpowiada (demon nie działa albo brak uprawnień)." >&2
        echo "  Demon wyłączony:        sudo systemctl enable --now docker" >&2
        echo "  Brak uprawnień (grupa): sudo usermod -aG docker \$USER  i ponowne zalogowanie" >&2
        echo "  Alternatywa bez demona: DOCKER=podman ./build-local.sh" >&2
        exit 1
    fi
fi
if has flatpak; then
    command -v flatpak-builder >/dev/null || { echo "BŁĄD: brak flatpak-builder (sudo pacman -S flatpak-builder)" >&2; exit 1; }
fi

mkdir -p build-dist dist
# dist/ zawiera tylko wynik bieżącego budowania danego celu (starsze wersje są na GitHub Releases)
has deb      && rm -f dist/*.deb dist/*.deb.sha256
has appimage && rm -f dist/*.AppImage dist/*.AppImage.sha256
has arch     && rm -f dist/*.pkg.tar.zst dist/*.pkg.tar.zst.sha256
has flatpak  && rm -f dist/*.flatpak dist/*.flatpak.sha256

if has deb || has appimage; then
    IMAGE="kmessaging-build:trixie"
    "$ENGINE" build --network "$NET" -t "$IMAGE" docker
    deb_targets=""
    has deb && deb_targets+="deb "
    has appimage && deb_targets+="appimage"
    "$ENGINE" run --rm --network "$NET" --user "$(id -u):$(id -g)" \
        -e HOME=/tmp/home -e TARGETS="$deb_targets" -e APPIMAGE_EXTRACT_AND_RUN=1 \
        -v "$PWD:/src" "$IMAGE" bash packaging/docker-entry.sh
fi

if has arch; then
    "$ENGINE" pull archlinux:latest >/dev/null
    "$ENGINE" run --rm --network "$NET" -v "$PWD:/src" archlinux:latest bash /src/packaging/arch/build-arch.sh
fi

if has flatpak; then
    id=io.github.damiankantorski.kmessaging
    WORK="$PWD/build-dist/flatpak" FLATPAK_INSTALL=0 sh packaging/flatpak/build-local.sh
    out="dist/kmessaging-$VERSION-x86_64.flatpak"
    flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
        build-dist/flatpak/repo "$out" "$id"
    (cd dist && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
fi

echo
ls -lh dist/
