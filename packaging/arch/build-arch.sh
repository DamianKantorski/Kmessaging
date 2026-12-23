#!/usr/bin/env bash
# Uruchamiane WEWNĄTRZ kontenera archlinux:latest (build-local.sh): buduje
# pakiet z packaging/arch/PKGBUILD jak makepkg na Archu, do dist/.
# Natywnie na Archu/CachyOS to samo daje: cd packaging/arch && makepkg -C
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
trap 'echo "BŁĄD [Arch]: przerwano w linii $LINENO: $BASH_COMMAND" >&2' ERR
cd /src/packaging/arch
# shellcheck disable=SC1091
source PKGBUILD
# pakiety z poprzednich budowań leżą w build-dist/cache/pacman (podpięte pod
# /var/cache/pacman/pkg), więc ściąga się tylko to, co zmieniło się w repo.
# Wyjście bez filtrowania: z terminalem (docker run -t) pacman pokazuje paski
# z prędkością, więc wolny mirror widać od razu, a nie jako ciszę
echo "== Arch: instaluję zależności (pacman -Syu) =="
grep -m3 '^Server' /etc/pacman.d/mirrorlist | sed 's/^/   mirror: /' || true
pacman -Syu --noconfirm --needed base-devel git "${depends[@]}" "${makedepends[@]}" \
    || { echo "BŁĄD [Arch]: pacman nie zainstalował zależności" >&2; exit 1; }
pacman -Sc --noconfirm >/dev/null 2>&1 || true   # w cache tylko obecne wersje
# makepkg nie działa jako root: osobny użytkownik, pakiet do /tmp/out,
# skąd root kopiuje go do dist/ z właścicielem repozytorium
owner="$(stat -c %u:%g /src)"
chown -R "$owner" /var/cache/pacman/pkg   # cache do skasowania bez sudo
echo "== Arch: budowanie (makepkg) =="
id builder >/dev/null 2>&1 || useradd -m builder
mkdir -p /src/build-dist/arch /src/build-dist/cache/gomod /src/build-dist/cache/tdlib /src/dist /tmp/out
chown -R builder /src/build-dist/arch /src/build-dist/cache/gomod /src/build-dist/cache/tdlib /tmp/out
su builder -c "cd /src/packaging/arch && BUILDDIR=/src/build-dist/arch/build SRCDEST=/src/build-dist/arch/src \
    PKGDEST=/tmp/out GOMODCACHE=/src/build-dist/cache/gomod \
    KMESSAGING_TDLIB_CACHE=/src/build-dist/cache/tdlib makepkg -f -C --noconfirm --nocheck"
# drzewo budowania i tak powstaje od nowa (-C): nie trzymać go gigabajtami
rm -rf /src/build-dist/arch/build
chown -R "$owner" /src/build-dist/arch /src/build-dist/cache/gomod /src/build-dist/cache/tdlib
find /src/build-dist/cache/tdlib -mindepth 1 -maxdepth 1 ! -name "*-$_tdkey-*" ! -name "protobuf-$_pbkey-*" ! -name "ffmpeg-$_ffkey-*" ! -name "openssl-$_slkey-*" ! -name libsession-src -exec rm -rf {} +
cd /tmp/out
for f in "$pkgname-$pkgver"-*.pkg.tar.zst; do
    [[ "$f" == *-debug-* ]] && continue
    install -m644 -o "${owner%:*}" -g "${owner#*:}" "$f" /src/dist/
    (cd /src/dist && sha256sum "$f" > "$f.sha256" && chown "$owner" "$f.sha256")
    echo "Arch: /src/dist/$f"
done
exit
}
