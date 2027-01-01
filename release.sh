#!/usr/bin/env bash
# Wysyła pliki BIEŻĄCEJ wersji z dist/ jako wydanie na GitHubie:  ./release.sh v0.5.2
# Zanim cokolwiek podpisze i wyśle, sprawdza, czy jest komplet (deb, AppImage, Arch, instalator
# i zip Windows, pakiet Androida, każdy z sumą .sha256) i czy sumy się zgadzają. Wydanie bez któregoś z pakietów,
# na przykład próbne z dev:  ./release.sh v0.5.2 --niepelne
# Bierze tylko pliki z numerem wersji z tagu (starsze buildy leżące w dist/ są pomijane),
# a tag musi zgadzać się z wersją w CMakeLists.txt i istnieć na GitHubie (git push origin <tag>).
# Wymaga zalogowanego `gh` (gh auth login). Istniejące wydanie dostaje pliki podmienione (--clobber),
# a pliki innych wersji są z niego usuwane. Opis wydania z docs/release-notes/<tag>.md, jeśli istnieje.
# Gałąź dev (KMESSAGING_DEV ON) wydaje pliki Kmessaging-dev-… jako wydanie próbne (pre-release):
# z takich aktualizuje się wersja dev, stabilna tylko z pełnych wydań.
# Aktualizacje (AppImage, instalator i zip Windows, deb, Arch, Android) dostają podpis <plik>.sig kluczem
# z packaging/update-key.sh (${KMESSAGING_SIGN_KEY:-~/.config/kmessaging/update-ed25519.pem});
# aplikacja bez ważnego podpisu niczego nie zainstaluje.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
TAG="" PARTIAL=0
for a in "$@"; do
    case "$a" in
        --niepelne) PARTIAL=1 ;;
        -*) echo "BŁĄD: nieznana opcja $a (jest --niepelne)" >&2; exit 1 ;;
        *) [[ -z "$TAG" ]] || { echo "BŁĄD: podaj jeden tag" >&2; exit 1; }; TAG="$a" ;;
    esac
done
[[ -n "$TAG" ]] || { echo "BŁĄD: podaj tag, np. ./release.sh v0.5.2" >&2; exit 1; }
VER="${TAG#v}"
# wydanie próbne dev z tym samym numerem co stabilne ma tag z końcówką:  ./release.sh v0.11.0-dev --niepelne
[[ "$VER" == *-dev ]] && { VER="${VER%-dev}"; DEVTAG=1; } || DEVTAG=0
CMAKE_VER="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
[[ "$VER" = "$CMAKE_VER" ]] || { echo "BŁĄD: tag $TAG nie zgadza się z wersją w CMakeLists.txt ($CMAKE_VER)" >&2; exit 1; }
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null || { echo "BŁĄD: brak tagu $TAG (git tag -a $TAG -m ...)" >&2; exit 1; }

DEV="$(sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p' CMakeLists.txt)"
(( ! DEVTAG )) || [[ "$DEV" == ON ]] || { echo "BŁĄD: tag $TAG jest dla wersji dev, a to gałąź stabilna" >&2; exit 1; }
if [[ "$DEV" == ON ]]; then B=Kmessaging-dev b=kmessaging-dev; else B=Kmessaging b=kmessaging; fi
# main i dev mogą mieć ten sam numer: tag stabilnej wydany z dev (albo odwrotnie) zmieniłby jej wydanie w próbne
TAG_DEV="$(git show "$TAG^{commit}:CMakeLists.txt" | sed -nE 's/^option\(KMESSAGING_DEV .* (ON|OFF)\)$/\1/p')"
[[ "$TAG_DEV" == "$DEV" ]] || { echo "BŁĄD: tag $TAG jest z drugiej odmiany (KMESSAGING_DEV: tag $TAG_DEV, tu $DEV) — przejdź na jej gałąź (stabilna: main, rozwojowa: dev)" >&2; exit 1; }

shopt -s nullglob
FILES=(dist/"$b"_"$VER"_*.deb dist/"$b"_"$VER"_*.deb.sha256
       dist/"$B"-"$VER"-*.AppImage dist/"$B"-"$VER"-*.AppImage.sha256
       dist/"$b"-"$VER"-*-x86_64.pkg.tar.zst dist/"$b"-"$VER"-*-x86_64.pkg.tar.zst.sha256
       dist/"$b"-"$VER"-*-x86_64_v3.pkg.tar.zst dist/"$b"-"$VER"-*-x86_64_v3.pkg.tar.zst.sha256
       dist/"$B"-"$VER"-windows-x64-setup.exe dist/"$B"-"$VER"-windows-x64-setup.exe.sha256
       dist/"$B"-"$VER"-windows-x64.zip dist/"$B"-"$VER"-windows-x64.zip.sha256
       dist/"$B"-"$VER"-android-arm64-v8a.apk dist/"$B"-"$VER"-android-arm64-v8a.apk.sha256)
# tylko istniejące (nazwa bez * zostaje na liście także wtedy, gdy pliku nie ma)
only() { local f; EXIST=(); for f in "$@"; do [[ -f "$f" ]] && EXIST+=("$f"); done; return 0; }
only "${FILES[@]}"; FILES=("${EXIST[@]}")
[[ ${#FILES[@]} -gt 0 ]] || { echo "BŁĄD: brak plików wersji $VER w dist/ — najpierw ./build-local.sh" >&2; exit 1; }

# --- komplet pakietów: cel build-local.sh i jego pliki
MISSING=() TARGETS=()
need() { # <cel> <wzorzec pliku>…
    local t="$1" p f found; shift
    for p in "$@"; do
        found=0
        for f in $p; do [[ -f "$f" && -f "$f.sha256" ]] && found=1; done
        (( found )) && continue
        MISSING+=("${p#dist/} (z .sha256)")
        [[ " ${TARGETS[*]:-} " == *" $t "* ]] || TARGETS+=("$t")
    done
}
need deb      "dist/${b}_${VER}_*.deb"
need appimage "dist/$B-$VER-*.AppImage"
need arch     "dist/$b-$VER-*-x86_64.pkg.tar.zst"
need windows  "dist/$B-$VER-windows-x64-setup.exe" "dist/$B-$VER-windows-x64.zip"
need android  "dist/$B-$VER-android-arm64-v8a.apk"
if [[ ${#MISSING[@]} -gt 0 ]]; then
    if (( PARTIAL )); then echo "UWAGA: wydanie niepełne, w dist/ brakuje:" >&2; else echo "BŁĄD: wydanie nie jest kompletne, w dist/ brakuje:" >&2; fi
    printf '  %s\n' "${MISSING[@]}" >&2
    if (( ! PARTIAL )); then
        echo "Zbuduj je:  ./build-local.sh ${TARGETS[*]}" >&2
        echo "Albo wydaj bez nich:  ./release.sh $TAG --niepelne" >&2
        exit 1
    fi
fi
# sumy: plik podmieniony albo urwany po zbudowaniu
for f in "${FILES[@]}"; do
    [[ "$f" == *.sha256 ]] || continue
    (cd dist && sha256sum --quiet -c "$(basename "$f")") || { echo "BŁĄD: suma z $f się nie zgadza — zbuduj ten pakiet od nowa" >&2; exit 1; }
done

# --- podpisy aktualizacji: Ed25519 nad "kmessaging-update-v1\n<nazwa>\n<sha256>\n"
# (src/update/updatesig.h), base64 w <plik>.sig
PUB="$(grep -E '^[A-Za-z0-9+/]+=*$' packaging/update-pubkey.txt 2>/dev/null | head -1 || true)"
only dist/"$B"-"$VER"-*.AppImage dist/"$B"-"$VER"-windows-x64-setup.exe \
     dist/"$B"-"$VER"-windows-x64.zip dist/"$b"_"$VER"_*.deb dist/"$b"-"$VER"-*-x86_64.pkg.tar.zst \
     dist/"$B"-"$VER"-android-arm64-v8a.apk; UPDATABLE=("${EXIST[@]}")
if [[ -z "$PUB" ]]; then
    echo "UWAGA: brak klucza w packaging/update-pubkey.txt — pliki bez podpisów, aplikacja się z nich nie zaktualizuje" >&2
    echo "       (raz: ./packaging/update-key.sh, zatwierdź klucz publiczny, zbuduj pakiety od nowa)" >&2
elif [[ ${#UPDATABLE[@]} -gt 0 ]]; then
    KEY="${KMESSAGING_SIGN_KEY:-$HOME/.config/kmessaging/update-ed25519.pem}"
    [[ -f "$KEY" ]] || { echo "BŁĄD: brak klucza prywatnego $KEY (ten od packaging/update-pubkey.txt)" >&2; exit 1; }
    have="$(openssl pkey -in "$KEY" -pubout -outform DER | tail -c 32 | base64 -w0)"
    [[ "$have" == "$PUB" ]] || { echo "BŁĄD: $KEY nie pasuje do klucza publicznego w packaging/update-pubkey.txt" >&2; exit 1; }
    msg="$(mktemp)"
    for f in "${UPDATABLE[@]}"; do
        # pacman bierze <pakiet>.sig za podpis PGP i odmawia instalacji: tam inna nazwa
        sig="$f.sig"; [[ "$f" == *.pkg.tar.zst ]] && { rm -f "$sig"; sig="$f.ed25519"; }
        printf 'kmessaging-update-v1\n%s\n%s\n' "$(basename "$f")" "$(sha256sum "$f" | cut -d' ' -f1)" > "$msg"
        openssl pkeyutl -sign -inkey "$KEY" -rawin -in "$msg" | base64 -w0 > "$sig"
        openssl pkeyutl -verify -inkey "$KEY" -rawin -in "$msg" -sigfile <(base64 -d "$sig") >/dev/null \
            || { rm -f "$msg"; echo "BŁĄD: podpis $sig się nie sprawdza" >&2; exit 1; }
        echo "Podpisano: $sig"
        FILES+=("$sig")
    done
    rm -f "$msg"
fi
printf 'Wysyłam:\n'; printf '  %s\n' "${FILES[@]}"

# Opis wydania: docs/release-notes/<tag>.md; bez niego — notatki generowane przez GitHub.
NOTES="docs/release-notes/$TAG.md"
if [[ -f "$NOTES" ]]; then NOTE_ARGS=(--notes-file "$NOTES"); else NOTE_ARGS=(--generate-notes); fi

# dev: wydanie próbne (z niego aktualizuje się wersja dev)
if [[ "$DEV" == ON ]]; then KIND=(--prerelease); TITLE="Kmessaging dev $VER"; else KIND=(--latest); TITLE="Kmessaging $VER"; fi

if gh release view "$TAG" >/dev/null 2>&1; then
    gh release upload "$TAG" "${FILES[@]}" --clobber
    if [[ -f "$NOTES" ]]; then gh release edit "$TAG" "${KIND[@]}" --notes-file "$NOTES"; else gh release edit "$TAG" "${KIND[@]}"; fi
else
    gh release create "$TAG" "${FILES[@]}" --verify-tag --title "$TITLE" "${KIND[@]}" "${NOTE_ARGS[@]}"
fi
# Wydanie ma zawierać tylko pliki tej wersji — usuń pozostałości innych.
while read -r asset; do
    [[ -z "$asset" || "$asset" == *"$VER"* ]] && continue
    echo "Usuwam plik innej wersji: $asset"
    gh release delete-asset "$TAG" "$asset" --yes
done < <(gh release view "$TAG" --json assets --jq '.assets[].name')
echo "Gotowe: $(gh release view "$TAG" --json url -q .url)"
exit
}
