#!/usr/bin/env bash
# Pakiet Arch prosto na hoście Arch/CachyOS, bez kontenera: makepkg z
# pakietami systemowymi (build-local.sh wybiera to sam, gdy jest pacman).
# Nic nie instaluje: brakujące zależności wypisuje jako polecenie pacmana.
#
# Budowanie jest przyrostowe: drzewo makepkg zostaje w build-dist/arch-native, więc
# kolejne budowanie kompiluje tylko to, co się zmieniło (bez -C), a TDLib leży
# skompilowany w build-dist/cache/tdlib, dopóki nie zmieni się _tdcommit.
#
# Flagi kompilatora nie są z /etc/makepkg.conf: tam bywa -march pod procesor
# budującego (CachyOS: znver4/znver5, x86-64-v4 z AVX-512), a pakiet ma ruszyć
# na każdym x86-64-v3, czyli Intel od Haswella (4. generacja) i każdy Zen.
# C, C++, linker i Go dostają tu x86-64-v3; plik wykonywalny jest oznaczony
# jako potrzebujący v3 (-z x86-64-v3), więc na starszym procesorze glibc
# mówi to wprost zamiast paść na nieznanej instrukcji. Po budowaniu skrypt
# sprawdza to oznaczenie i przerywa, gdyby coś wniosło v4.
# Własne: KMESSAGING_NATIVE_FLAGS=1 zostawia flagi z makepkg.conf (bez sprawdzania).
#
# Z argumentem v3 (./build-local.sh arch-v3): ten sam kod, ale architektura
# pakietu x86_64_v3, jak w repozytoriach v3 CachyOS; pacman na zwykłym Archu
# go nie zainstaluje. Osobne drzewo i osobny TDLib.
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

missing="$(pacman -T base-devel git python "${depends[@]}" "${makedepends[@]}" || true)"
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
    else
        echo 'CARCH="x86_64"'
    fi
    if [[ -z "${KMESSAGING_NATIVE_FLAGS:-}" ]]; then
        # wszystko, czym makepkg.conf mógłby przemycić -march: flagi Archa, z v3
        echo 'CFLAGS="-march=x86-64-v3 -mtune=generic -O2 -pipe -fno-plt -fexceptions -Wp,-D_FORTIFY_SOURCE=3 -Wformat -Werror=format-security -fstack-clash-protection -fcf-protection"'
        echo 'CXXFLAGS="$CFLAGS -Wp,-D_GLIBCXX_ASSERTIONS"'
        echo 'CPPFLAGS=""'
        echo 'LDFLAGS="-Wl,-O1 -Wl,--sort-common -Wl,--as-needed -Wl,-z,relro -Wl,-z,now -Wl,-z,pack-relative-relocs -Wl,-z,x86-64-v3"'
        echo 'LTOFLAGS=""'
        echo 'RUSTFLAGS=""'
        echo 'export GOAMD64=v3'   # demon w Go też
        # na CachyOS glibc (crt1.o, ...) jest oznaczony jako x86-64-v4, więc
        # każdy zlinkowany tam program też: package() poprawia to oznaczenie
        # na v3 (packaging/arch/isa-needed.py), a sprawdzenie niżej patrzy,
        # czy w kodzie naprawdę nie ma instrukcji AVX-512
        echo 'export KMESSAGING_ISA_NEEDED=v3'
    fi
    # pakiet tylko do dist/, bez podpisu, bez źródłowego
    echo 'PKGEXT=".pkg.tar.zst"'
} > "$conf"

echo "== Arch$( (( V3 )) && echo " x86-64-v3") (natywnie): makepkg z pakietami systemowymi =="
BUILDDIR="$A/build" SRCDEST="$A/src" PKGDEST="$A/out" \
GOMODCACHE="$WORK/cache/gomod" KMESSAGING_TDLIB_CACHE="$TD" \
KMESSAGING_SIGNAL_CACHE="$WORK/cache/libsignal" \
    makepkg --config "$conf" -f --noconfirm --nocheck
# poziom ISA programów: oznaczenie v3 i w kodzie żadnych instrukcji AVX-512
# (rejestry zmm, xmm/ymm16–31, maski k); inaczej pakiet nie ruszyłby na Haswellu ani na Zen 1–3
if [[ -z "${KMESSAGING_NATIVE_FLAGS:-}" ]]; then
    isa="$(mktemp -d)"
    for pkg in "$A"/out/"$pkgname-$pkgver"-*.pkg.tar.zst; do
        [[ "$pkg" == *-debug-* ]] && continue
        bsdtar -xf "$pkg" -C "$isa" usr/bin "usr/lib/$pkgname"
        # każdy program z paczki, także package-update (bez niego aplikacja działa,
        # ale na procesorze bez AVX-512 sama się nie zaktualizuje)
        for bin in "$isa"/usr/bin/* "$isa/usr/lib/$pkgname"/*; do
            [[ "$(head -c4 "$bin" 2>/dev/null | tr -d '\0')" == $'\x7fELF' ]] || continue
            name="$(basename "$bin")"
            needed="$(readelf -n "$bin" | sed -n 's/.*x86 ISA needed: *//p')"
            echo "Arch: $name wymaga: ${needed:-(brak oznaczenia)}"
            if [[ "$needed" == *x86-64-v4* ]]; then
                echo "BŁĄD [Arch]: $name oznaczony jako x86-64-v4 (AVX-512)" >&2
                exit 1
            fi
            # biblioteka w Go ma AVX-512 w środowisku Go (memmove, kryptografia),
            # wybierane w czasie działania po CPUID; jej poziom ustala GOAMD64=v3
            [[ "$name" != libkmbridge.so ]] || continue
            # w programie przed wycięciem symboli z pakietu (z nazwami funkcji);
            # funkcje z "avx512" w nazwie to warianty wybierane w czasie działania
            # po CPUID (szyfry AEGIS w SQLite3MC libsession) i nie liczą się;
            # tak samo asembler wbudowanych bibliotek bez "avx512" w nazwie:
            # etykiety nasma w dav1d i x264 (..@123.nazwa), OpenSSL (ChaCha20,
            # Poly1305, RSA z IFMA, AES-GCM, tablica stałych za SHA-1) i Argon2
            # z libsodium (fill_block)
            asm='avx512|^<\.\.@|_ifma256>|^<poly1305_blocks_vpmadd52|^<chacha20_(16x|8xvl)>|^<ossl_extract_multiplier_.*_win5>|^<(skip_)?iv_len_12_init_iv>|^<sha1_block_data_order_avx2>|^<fill_block(_with_xor)?>'
            unstripped="$A/build/$pkgname/src/build/bin/$name"
            [[ -f "$unstripped" ]] || unstripped="$bin"
            avx512="$(objdump -d --no-show-raw-insn "$unstripped" | ASM="$asm" awk '
                /^[0-9a-f]+ <.*>:$/ { f = $2; skip = (tolower(f) ~ ENVIRON["ASM"]) }
                !skip && /%zmm|%[xy]mm(1[6-9]|2[0-9]|3[01])|\{%k[1-7]\}|%k[0-7],/ { c[f]++ }
                END { for (k in c) print c[k], k }' | sort -rn)"
            if [[ -n "$avx512" ]]; then
                echo "BŁĄD [Arch]: $name zawiera instrukcje AVX-512 poza wariantami wybieranymi po CPUID (liczba, funkcja):" >&2
                head -10 <<< "$avx512" >&2
                exit 1
            fi
        done
    done
    rm -r "$isa"
fi
# stare wersje TDLib z cache; źródła libsession-util zostają (libsession.sh sam
# przestawia je na nowy commit), inaczej każde budowanie pobierało je od nowa,
# a świeże znaczniki czasu plików kompilowały całe libsession jeszcze raz
find "$TD" -mindepth 1 -maxdepth 1 ! -name "*-$_tdkey-*" ! -name "protobuf-$_pbkey-*" ! -name "ffmpeg-$_ffkey-*" ! -name "openssl-$_slkey-*" ! -name libsession-src -exec rm -rf {} +

cd "$A/out"
for f in "$pkgname-$pkgver"-*-"$( (( V3 )) && echo x86_64_v3 || echo x86_64)".pkg.tar.zst; do
    [[ "$f" == *-debug-* ]] && continue
    cp "$f" "$ROOT/dist/"
    (cd "$ROOT/dist" && sha256sum "$f" > "$f.sha256")
    echo "Arch: dist/$f"
done
exit
}
