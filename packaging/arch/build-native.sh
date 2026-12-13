#!/usr/bin/env bash
# Pakiet Arch prosto na hoście Arch/CachyOS, bez kontenera: makepkg z
# pakietami systemowymi (build-local.sh wybiera to sam, gdy jest pacman).
# Nic nie instaluje: brakujące zależności wypisuje jako polecenie pacmana.
#
# Budowanie jest przyrostowe: drzewo makepkg zostaje w build-dist/arch-native, więc
# kolejne budowanie kompiluje tylko to, co się zmieniło (bez -C), a TDLib leży
# skompilowany w build-dist/cache/tdlib, dopóki nie zmieni się _tdcommit.
#
# Flagi kompilatora są ogólne (x86-64), a nie z /etc/makepkg.conf: CachyOS
# ustawia tam -march=x86-64-v3 i pakiet nie ruszyłby na starszym procesorze.
# Własne: KMESSAGING_NATIVE_FLAGS=1 zostawia flagi z makepkg.conf.
#
# Z argumentem v3 (./build-local.sh arch-v3): -march=x86-64-v3 (AVX2, Haswell+
# / Zen+) i architektura pakietu x86_64_v3, jak w repozytoriach v3 CachyOS;
# pacman na zwykłym Archu go nie zainstaluje. Osobne drzewo i osobny TDLib.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
trap 'echo "BŁĄD [Arch]: przerwano w linii $LINENO: $BASH_COMMAND" >&2' ERR
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT/packaging/arch"
# shellcheck disable=SC1091
source PKGBUILD

V3=0
[[ "${1:-}" == v3 ]] && V3=1

missing="$(pacman -T base-devel git "${depends[@]}" "${makedepends[@]}" || true)"
if [[ -n "$missing" ]]; then
    echo "BŁĄD [Arch]: brakuje pakietów do budowania. Zainstaluj je:" >&2
    echo "  sudo pacman -S --needed $(echo $missing)" >&2
    exit 1
fi

WORK="$ROOT/build-dist"
A="$WORK/arch-native"
TD="$WORK/cache/tdlib"
if (( V3 )); then
    A="$WORK/arch-native-v3"
    TD="$WORK/cache/tdlib-v3"
fi
# build-dist/arch to brudnopis budowania w kontenerze (ścieżki /src/…), tu bezużyteczny
rm -rf "$WORK/arch"
mkdir -p "$A/out" "$TD" "$WORK/cache/gomod" "$ROOT/dist"
rm -f "$A"/out/*.pkg.tar.zst

conf="$A/makepkg.conf"
{
    echo 'source /etc/makepkg.conf'
    [[ -f "$HOME/.makepkg.conf" ]] && echo "source $HOME/.makepkg.conf"
    [[ -f "${XDG_CONFIG_HOME:-$HOME/.config}/pacman/makepkg.conf" ]] && echo "source ${XDG_CONFIG_HOME:-$HOME/.config}/pacman/makepkg.conf"
    if (( V3 )); then
        echo 'CARCH="x86_64_v3"'
        echo 'export GOAMD64=v3'   # demon w Go też dla v3
    else
        echo 'CARCH="x86_64"'
    fi
    if [[ -z "${KMESSAGING_NATIVE_FLAGS:-}" ]]; then
        if (( V3 )); then march="-march=x86-64-v3 -mtune=generic"; else march="-march=x86-64 -mtune=generic"; fi
        echo "CFLAGS=\"$march -O2 -pipe -fno-plt -fexceptions -Wp,-D_FORTIFY_SOURCE=3 -Wformat -Werror=format-security -fstack-clash-protection -fcf-protection\""
        echo 'CXXFLAGS="$CFLAGS -Wp,-D_GLIBCXX_ASSERTIONS"'
    fi
    # pakiet tylko do dist/, bez podpisu, bez źródłowego
    echo 'PKGEXT=".pkg.tar.zst"'
} > "$conf"

echo "== Arch$( (( V3 )) && echo " x86-64-v3") (natywnie): makepkg z pakietami systemowymi =="
BUILDDIR="$A/build" SRCDEST="$A/src" PKGDEST="$A/out" \
GOMODCACHE="$WORK/cache/gomod" KMESSAGING_TDLIB_CACHE="$TD" \
    makepkg --config "$conf" -f --noconfirm --nocheck
# stare wersje TDLib z cache; źródła libsession-util zostają (libsession.sh sam
# przestawia je na nowy commit), inaczej każde budowanie pobierało je od nowa,
# a świeże znaczniki czasu plików kompilowały całe libsession jeszcze raz
find "$TD" -mindepth 1 -maxdepth 1 ! -name "*-$_tdkey" ! -name libsession-src -exec rm -rf {} +

cd "$A/out"
for f in "$pkgname-$pkgver"-*-"$( (( V3 )) && echo x86_64_v3 || echo x86_64)".pkg.tar.zst; do
    [[ "$f" == *-debug-* ]] && continue
    cp "$f" "$ROOT/dist/"
    (cd "$ROOT/dist" && sha256sum "$f" > "$f.sha256")
    echo "Arch: dist/$f"
done
exit
}
