#!/usr/bin/env bash
# The bridges' code (WhatsApp, Messenger, Instagram), moved to newer versions.
# They are pinned in bridged/go.mod; a build never takes newer ones by itself.
#
#   tools/update-bridges.sh          the newest releases, and the newest
#                                    whatsmeow (it has no releases)
#   tools/update-bridges.sh --head   the bridges' newest commits too
#   tools/update-bridges.sh --check  only says what there is
#
# Changes bridged/go.mod and go.sum, and the texts of the login steps
# (src/bridge/bridge_l10n.inc); builds the daemon and runs its tests. When
# something fails, everything is put back. Nothing is committed. Needs Go,
# git, a C compiler and python3.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

BRIDGES=(go.mau.fi/mautrix-whatsapp go.mau.fi/mautrix-meta)
SHOWN=("${BRIDGES[@]}" go.mau.fi/whatsmeow maunium.net/go/mautrix go.mau.fi/util)
INC=src/bridge/bridge_l10n.inc
at=latest check=
case "${1:-}" in
    "") ;;
    --head) at=main ;;
    --check) check=1 ;;
    *) sed -n '2,/^set /{/^#/p}' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac

fail() { echo "BŁĄD: $*" >&2; exit 1; }
command -v go >/dev/null || fail "brakuje Go"
version() { (cd bridged && go list -m -f '{{.Version}}' "$1"); }

if [[ -n "$check" ]]; then
    printf '%-32s %-46s %s\n' "" "przypięte" "najnowsze"
    for m in "${SHOWN[@]}"; do
        # (go list on a file of its own: it must not touch ours)
        new="$(cd bridged && go list -m -f '{{.Version}}' "$m@latest")"
        printf '%-32s %-46s %s\n' "$m" "$(version "$m")" "$new"
    done
    exit 0
fi

[[ -z "$(git status --porcelain -- bridged "$INC")" ]] \
    || fail "niezapisane zmiany w bridged/ albo $INC: najpierw je zatwierdź"

T="$(mktemp -d)"
cp bridged/go.mod bridged/go.sum "$INC" "$T/"
done=
finish() {
    if [[ -z "$done" ]]; then
        cp "$T/go.mod" "$T/go.sum" bridged/
        cp "$T/bridge_l10n.inc" "$INC"
        echo "Nie udało się: przywrócone poprzednie wersje." >&2
    fi
    rm -rf "$T"
}
trap finish EXIT

declare -A old
for m in "${SHOWN[@]}"; do old[$m]="$(version "$m")"; done

cd bridged
# encoding/json/v2 is an experiment before Go 1.27
go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2

echo "==> nowe wersje"
go get "${BRIDGES[@]/%/@$at}" go.mau.fi/whatsmeow@latest

# mautrix-meta builds with a changed copy of one library; a dependency's
# "replace" isn't inherited, so ours follows it
meta="$(go list -m -f '{{.GoMod}}' go.mau.fi/mautrix-meta)"
go mod edit -json "$meta" | python3 -c '
import json, sys
for r in json.load(sys.stdin).get("Replace") or []:
    o, n = r["Old"], r["New"]
    if "Version" in n:   # not a folder of the author'"'"'s own
        print(o["Path"] + ("@" + o["Version"] if "Version" in o else "") + "=" + n["Path"] + "@" + n["Version"])
' > "$T/replace"
go mod edit -json | python3 -c '
import json, sys
for r in json.load(sys.stdin).get("Replace") or []:
    print(r["Old"]["Path"] + ("@" + r["Old"]["Version"] if "Version" in r["Old"] else ""))
' > "$T/dropped"
while read -r r; do go mod edit -dropreplace="$r"; done < "$T/dropped"
while read -r r; do go mod edit -replace="$r"; done < "$T/replace"
go mod tidy

echo "==> kompilacja"
go build -o "$T/kmessaging-bridged" ./cmd/kmessaging-bridged
echo "==> testy"
go vet ./...
go test ./...

echo "==> teksty logowania"
go run ./cmd/l10ndump > "$T/catalog.json"
cd ..
python3 tools/gen_bridge_l10n.py table "$T/catalog.json"
done=1

echo
for m in "${SHOWN[@]}"; do
    new="$(version "$m")"
    if [[ "$new" == "${old[$m]}" ]]; then
        printf '%-32s %s (bez zmian)\n' "$m" "$new"
    else
        printf '%-32s %s -> %s\n' "$m" "${old[$m]}" "$new"
    fi
done
cat <<'END'

Co nowego: https://github.com/mautrix/whatsapp/blob/main/CHANGELOG.md
           https://github.com/mautrix/meta/blob/main/CHANGELOG.md
END
if ! git diff --quiet -- "$INC"; then
    cat <<'END'

Zmieniły się teksty logowania. Po polsku: dopisz nowe do
tools/bridge_l10n_pl.json, odśwież translations/kmessaging_pl.ts (lupdate na
src i qml) i uruchom: tools/gen_bridge_l10n.py fill
END
fi
echo
cat <<'END'
Kompiluje się, ale to nie wszystko: nowe ustawienia mostków są domyślnie
wyłączone (bridged/internal/api/network.go), wiadomości mogą przychodzić w
innej postaci (bridged/internal/mx/events.go), a krok logowania może wymagać
czegoś nowego (src/bridge/bridge.cpp, src/weblogin). Przejrzyj listy zmian.
END
echo "Zanim zatwierdzisz: zbuduj aplikację, zaloguj się i wyślij wiadomość w każdej sieci."
