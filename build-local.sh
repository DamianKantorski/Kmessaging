#!/usr/bin/env bash
# Buduje lokalnie pakiety do wydania, do dist/:
#   dist/kmessaging_<wersja>_amd64.deb             Ubuntu 26.04+  (Docker: Ubuntu 26.04 LTS, glibc 2.43;
#                                                  z gałęzi dev: kmessaging-dev_<wersja>, ./build-local.sh deb)
#   dist/Kmessaging-<wersja>-x86_64.AppImage       inne dystrybucje, glibc >= 2.43 (Docker: Ubuntu 26.04;
#                                                  z gałęzi dev: Kmessaging-dev-<wersja>, ./build-local.sh appimage)
#   dist/kmessaging-<wersja>-1-x86_64.pkg.tar.zst  Arch/CachyOS (z gałęzi dev: kmessaging-dev-…, na Archu/CachyOS natywnie
#                                                  dla x86-64-v3: Haswell+ i każdy Zen; gdzie indziej Docker: archlinux:latest, x86-64)
#   dist/kmessaging-<wersja>-1-x86_64_v3.pkg.tar.zst  to samo jako architektura x86_64_v3 (repozytoria v3 CachyOS; cel arch-v3, nie w „wszystko”)
#   dist/Kmessaging-<wersja>-windows-x64-setup.exe  Windows 10+ x64: instalator; aplikacja to jeden statyczny .exe (Docker: Arch + MinGW
#   dist/Kmessaging-<wersja>-windows-x64.zip        + MSYS2 + własne statyczne FFmpeg/KF6); wersja przenośna; z gałęzi dev: Kmessaging-dev-…; cel windows)
#   dist/Kmessaging-<wersja>-android-arm64-v8a.apk  telefony z Androidem 9+ (Docker: android/README.md; podpis: packaging/android-key.sh;
#                                                  z gałęzi dev: Kmessaging-dev-…; cel android)
# każdy z sumą .sha256. Cache (Go, źródła) zostaje w build-dist/, więc kolejne budowania są szybsze.
#
# Użycie:  ./build-local.sh                  # wszystko do wydania: deb, appimage, arch, windows, android (z gałęzi dev: arch)
#          ./build-local.sh deb appimage     # wybrane: deb, appimage, arch, arch-v3, windows, android
#
# Arch na hoście z pacmanem buduje się bez kontenera, z pakietami systemowymi
# (packaging/arch/build-native.sh); ARCH_DOCKER=1 wymusza kontener.
# Silnik: docker lub podman (DOCKER=podman). Sieć: domyślnie hosta (DOCKER_NETWORK=bridge — mostek Dockera).
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

VERSION="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
# wersja rozwojowa (gałąź dev, KMESSAGING_DEV domyślnie ON): pakiet Arch
# kmessaging-dev, a na żądanie .deb kmessaging-dev i AppImage Kmessaging-dev
DEV="$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)"
if [[ "$DEV" == ON ]]; then TARGETS="${*:-arch}"; else TARGETS="${*:-deb appimage arch windows android}"; fi
for t in $TARGETS; do
    [[ "$t" =~ ^(deb|appimage|arch|arch-v3|windows|android)$ ]] || { echo "BŁĄD: nieznany cel '$t' (deb, appimage, arch, arch-v3, windows, android)" >&2; exit 1; }
done
has() { [[ " $TARGETS " == *" $1 "* ]]; }

# Arch natywnie, gdy host ma pacmana i makepkg (Arch, CachyOS, Manjaro…)
ARCH_NATIVE=0
if has arch && [[ -z "${ARCH_DOCKER:-}" ]] && command -v pacman >/dev/null && command -v makepkg >/dev/null; then
    ARCH_NATIVE=1
fi

if has arch-v3 && ! { command -v pacman >/dev/null && command -v makepkg >/dev/null; }; then
    echo "BŁĄD: arch-v3 buduje się tylko natywnie, na Archu/CachyOS (pacman i makepkg)" >&2
    exit 1
fi

ENGINE="${DOCKER:-docker}"
NET="${DOCKER_NETWORK:-host}"
if has deb || has appimage || has windows || { has arch && (( ! ARCH_NATIVE )); }; then
    command -v "$ENGINE" >/dev/null || { echo "BŁĄD: brak polecenia $ENGINE" >&2; exit 1; }
    if ! "$ENGINE" info >/dev/null 2>&1; then
        echo "BŁĄD: $ENGINE nie odpowiada (demon nie działa albo brak uprawnień)." >&2
        echo "  Demon wyłączony:        sudo systemctl enable --now docker" >&2
        echo "  Brak uprawnień (grupa): sudo usermod -aG docker \$USER  i ponowne zalogowanie" >&2
        echo "  Alternatywa bez demona: DOCKER=podman ./build-local.sh" >&2
        exit 1
    fi
fi

mkdir -p build-dist dist
# dist/ zawiera tylko wynik bieżącego budowania danego celu (starsze wersje są na GitHub Releases)
# .deb tylko tej odmiany: stabilny kmessaging_<wersja>, rozwojowy kmessaging-dev_<wersja>
if [[ "$DEV" == ON ]]; then debs="kmessaging-dev_*"; else debs="kmessaging_*"; fi
has deb      && rm -f dist/$debs.deb dist/$debs.deb.sha256 dist/$debs.deb.sig
# AppImage tylko tej odmiany: stabilny Kmessaging-<wersja>, rozwojowy Kmessaging-dev-<wersja>
if [[ "$DEV" == ON ]]; then appimg="Kmessaging-dev-*"; else appimg="Kmessaging-[0-9]*"; fi
has appimage && rm -f dist/$appimg.AppImage dist/$appimg.AppImage.sha256 dist/$appimg.AppImage.sig
# tak samo pakiet Arch: budowanie stabilnego nie zabiera rozwojowego
if [[ "$DEV" == ON ]]; then archpkg="kmessaging-dev-*"; else archpkg="kmessaging-[0-9]*"; fi
has arch     && rm -f dist/$archpkg-x86_64.pkg.tar.zst dist/$archpkg-x86_64.pkg.tar.zst.sha256 dist/$archpkg-x86_64.pkg.tar.zst.sig dist/$archpkg-x86_64.pkg.tar.zst.ed25519
has arch-v3  && rm -f dist/$archpkg-x86_64_v3.pkg.tar.zst dist/$archpkg-x86_64_v3.pkg.tar.zst.sha256 dist/$archpkg-x86_64_v3.pkg.tar.zst.sig dist/$archpkg-x86_64_v3.pkg.tar.zst.ed25519
if [[ "$DEV" == ON ]]; then winpkg="Kmessaging-dev-*-windows-x64"; else winpkg="Kmessaging-[0-9]*-windows-x64"; fi
has windows  && rm -f dist/$winpkg.zip dist/$winpkg.zip.sha256 dist/$winpkg-setup.exe dist/$winpkg-setup.exe.sha256 dist/$winpkg-setup.exe.sig dist/$winpkg.zip.sig

if has deb || has appimage; then
    IMAGE="kmessaging-build:resolute"
    "$ENGINE" build --network "$NET" -t "$IMAGE" docker
    deb_targets=""
    has deb && deb_targets+="deb "
    has appimage && deb_targets+="appimage"
    "$ENGINE" run --rm --network "$NET" --user "$(id -u):$(id -g)" \
        -e HOME=/tmp/home -e TARGETS="$deb_targets" -e APPIMAGE_EXTRACT_AND_RUN=1 -e KMESSAGING_DEV="$DEV" \
        -v "$PWD:/src" "$IMAGE" bash packaging/docker-entry.sh
fi

if has arch && (( ARCH_NATIVE )); then
    bash packaging/arch/build-native.sh
elif has arch; then
    echo "== Arch: pobieram obraz archlinux:latest =="
    "$ENGINE" pull archlinux:latest >/dev/null
    mkdir -p build-dist/cache/pacman
    arch_opts=(-v "$PWD/build-dist/cache/pacman:/var/cache/pacman/pkg")
    # terminal w kontenerze: pacman i makepkg pokazują postęp na bieżąco
    [[ -t 1 ]] && arch_opts+=(-t)
    # mirrory hosta (Arch/CachyOS, zwykle już posortowane po prędkości) zamiast
    # domyślnej listy obrazu; własna: ARCH_MIRRORLIST=/ścieżka
    mirrors="${ARCH_MIRRORLIST:-/etc/pacman.d/mirrorlist}"
    if [[ -r "$mirrors" ]] && grep -q '^Server.*\$repo/os/\$arch' "$mirrors"; then
        arch_opts+=(-v "$(realpath "$mirrors"):/etc/pacman.d/mirrorlist:ro")
    fi
    "$ENGINE" run --rm --network "$NET" -v "$PWD:/src" "${arch_opts[@]}" \
        archlinux:latest bash /src/packaging/arch/build-arch.sh
fi

if has arch-v3; then
    bash packaging/arch/build-native.sh v3
fi

if has windows; then
    # the image: MinGW, Qt's tools, MSYS2's static Windows libraries and the
    # ones build-static.sh builds (a few GB and about an hour, once;
    # packaging/windows/ is its context)
    WIMAGE="kmessaging-build:windows"
    "$ENGINE" build --network "$NET" -t "$WIMAGE" -f docker/Dockerfile.windows packaging/windows
    win_opts=()
    [[ -t 1 ]] && win_opts+=(-t)
    "$ENGINE" run --rm --network "$NET" --user "$(id -u):$(id -g)" -e HOME=/tmp/home \
        -v "$PWD:/src" "${win_opts[@]}" "$WIMAGE" bash packaging/windows/build-windows.sh
fi

if has android; then
    android/in.sh android/build.sh arm64-v8a
    android/sign.sh arm64-v8a --dist
fi

echo
ls -lh dist/
exit
}
