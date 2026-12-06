#!/usr/bin/env bash
# Wysyła pliki BIEŻĄCEJ wersji z dist/ jako wydanie na GitHubie:  ./release.sh v0.5.2
# Bierze tylko pliki z numerem wersji z tagu (starsze buildy leżące w dist/ są pomijane),
# a tag musi zgadzać się z wersją w CMakeLists.txt i istnieć na GitHubie (git push origin <tag>).
# Wymaga zalogowanego `gh` (gh auth login). Istniejące wydanie dostaje pliki podmienione (--clobber),
# a pliki innych wersji są z niego usuwane. Opis wydania z docs/release-notes/<tag>.md, jeśli istnieje.
# całość w { }: bash wczyta skrypt od razu, więc git pull w trakcie budowania go nie popsuje
{
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
TAG="${1:?podaj tag, np. ./release.sh v0.5.2}"
VER="${TAG#v}"
CMAKE_VER="$(sed -nE 's/^project\(kmessaging VERSION ([0-9.]+).*/\1/p' CMakeLists.txt)"
[[ "$VER" = "$CMAKE_VER" ]] || { echo "BŁĄD: tag $TAG nie zgadza się z wersją w CMakeLists.txt ($CMAKE_VER)" >&2; exit 1; }
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null || { echo "BŁĄD: brak tagu $TAG (git tag -a $TAG -m ...)" >&2; exit 1; }

shopt -s nullglob
FILES=(dist/kmessaging_"$VER"_*.deb dist/kmessaging_"$VER"_*.deb.sha256
       dist/Kmessaging-"$VER"-*.AppImage dist/Kmessaging-"$VER"-*.AppImage.sha256
       dist/kmessaging-"$VER"-*-x86_64.pkg.tar.zst dist/kmessaging-"$VER"-*-x86_64.pkg.tar.zst.sha256
       dist/kmessaging-"$VER"-*-x86_64_v3.pkg.tar.zst dist/kmessaging-"$VER"-*-x86_64_v3.pkg.tar.zst.sha256)
[[ ${#FILES[@]} -gt 0 ]] || { echo "BŁĄD: brak plików wersji $VER w dist/ — najpierw ./build-local.sh" >&2; exit 1; }
printf 'Wysyłam:\n'; printf '  %s\n' "${FILES[@]}"

# Opis wydania: docs/release-notes/<tag>.md; bez niego — notatki generowane przez GitHub.
NOTES="docs/release-notes/$TAG.md"
if [[ -f "$NOTES" ]]; then NOTE_ARGS=(--notes-file "$NOTES"); else NOTE_ARGS=(--generate-notes); fi

if gh release view "$TAG" >/dev/null 2>&1; then
    gh release upload "$TAG" "${FILES[@]}" --clobber
    [[ -f "$NOTES" ]] && gh release edit "$TAG" --notes-file "$NOTES"
else
    gh release create "$TAG" "${FILES[@]}" --verify-tag --title "Kmessaging $VER" "${NOTE_ARGS[@]}"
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
