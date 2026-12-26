#!/usr/bin/env bash
# The libraries that speak the networks' protocols, moved to newer versions.
# Each is pinned to a version of its own; a build never takes a newer one by
# itself.
#
#   tools/update-protocols.sh             only says what there is
#   tools/update-protocols.sh bridges     WhatsApp, Messenger, Instagram, Signal:
#                                         the newest releases of the bridges,
#                                         the newest whatsmeow (it has none)
#                                         and the libsignal Signal's wants
#   tools/update-protocols.sh tdlib       Telegram: TDLib's newest commit, for
#                                         Linux and Windows
#   tools/update-protocols.sh session     Session: the newest commit of
#                                         libsession's dev branch
#   tools/update-protocols.sh all         all three
#
# bridges: changes bridged/go.mod and go.sum and the texts of the login steps
# (src/bridge/bridge_l10n.inc), builds the daemon and runs its tests; when
# something fails, everything is put back. tdlib: changes the commit in the
# three build scripts and says what changed in the API the app uses. session:
# changes the commit if our patches (packaging/libsession) still fit.
# Nothing is committed. Needs git and python3; bridges: Go and a C compiler.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

BRIDGES=(go.mau.fi/mautrix-whatsapp go.mau.fi/mautrix-meta go.mau.fi/mautrix-signal)
SIGNAL_FILE=packaging/libsignal.sh
SHOWN=("${BRIDGES[@]}" go.mau.fi/whatsmeow maunium.net/go/mautrix go.mau.fi/util)
INC=src/bridge/bridge_l10n.inc
TD_URL=https://github.com/tdlib/td.git
TD_FILES=(packaging/arch/PKGBUILD docker/build-tdlib.sh packaging/windows/build-tdlib.sh)
LS_FILE=packaging/libsession.sh
LS_DAY_FILE=src/session/session_account.cpp
LS_URL="$(sed -n 's/^URL=//p' "$LS_FILE")"

fail() { echo "BŁĄD: $*" >&2; exit 1; }
version() { (cd bridged && go list -m -f '{{.Version}}' "$1"); }
td_pinned() { sed -n 's/^_tdcommit=//p' packaging/arch/PKGBUILD; }
ls_pinned() { sed -n 's/^COMMIT=//p' "$LS_FILE"; }
newest() { git ls-remote "$1" "$2" | cut -f1; }   # <url> <ref>
clean() { [[ -z "$(git status --porcelain -- "$@")" ]] || fail "niezapisane zmiany w: $* (najpierw je zatwierdź)"; }

# the commits of the lines to look at, without their files
history() { # <folder> <url> <commit>...
    local d=$1 url=$2 c
    shift 2
    git init -q --bare "$d"
    for c in "$@"; do git -C "$d" fetch -q --filter=blob:none --depth 1 "$url" "$c"; done
}
day() { git -C "$1" log -1 --format=%cs "$2"; }

check() {
    printf '%-26s %-46s %s\n' "" "przypięte" "najnowsze"
    local m a b T
    if command -v go >/dev/null; then
        for m in "${SHOWN[@]}"; do
            b="$(cd bridged && go list -m -f '{{.Version}}' "$m@latest")"
            printf '%-26s %-46s %s\n' "${m#*/}" "$(version "$m")" "$b"
        done
    else
        echo "(mostki: brakuje Go)"
    fi
    T="$(mktemp -d)"
    a="$(td_pinned)" b="$(newest "$TD_URL" HEAD)"
    history "$T/td" "$TD_URL" "$a" "$b"
    printf '%-26s %-46s %s\n' "TDLib (Telegram)" "${a:0:12} z $(day "$T/td" "$a")" \
        "$([[ "$a" == "$b" ]] && echo "ten sam" || echo "${b:0:12} z $(day "$T/td" "$b")")"
    a="$(ls_pinned)" b="$(newest "$LS_URL" refs/heads/dev)"
    history "$T/ls" "$LS_URL" "$a" "$b"
    printf '%-26s %-46s %s\n' "libsession (Session)" "${a:0:12} z $(day "$T/ls" "$a")" \
        "$([[ "$a" == "$b" ]] && echo "ten sam" || echo "${b:0:12} z $(day "$T/ls" "$b")")"
    rm -rf "$T"
    echo
    echo "Aktualizacja: $0 bridges | tdlib | session | all"
}

tdlib() {
    local a b T v
    clean "${TD_FILES[@]}" src/telegram/telegram.cpp
    a="$(td_pinned)" b="$(newest "$TD_URL" HEAD)"
    [[ -n "$b" ]] || fail "nie odczytano najnowszego commita TDLib"
    for f in "${TD_FILES[@]}"; do grep -q "$a" "$f" || fail "$f ma inny commit TDLib niż PKGBUILD"; done
    if [[ "$a" == "$b" ]]; then echo "TDLib: najnowszy (${a:0:12})"; return; fi
    T="$(mktemp -d)"
    history "$T/td" "$TD_URL" "$a" "$b"
    for v in "$a" "$b"; do
        git -C "$T/td" show "$v:td/generate/scheme/td_api.tl" > "$T/${v:0:12}.tl"
        echo "TDLib ${v:0:12} z $(day "$T/td" "$v"): $(git -C "$T/td" show "$v:CMakeLists.txt" | sed -nE 's/^project\(TDLib VERSION ([0-9.]+).*/\1/p'), warstwa $(git -C "$T/td" show "$v:td/telegram/Version.h" | sed -nE 's/.*MTPROTO_LAYER = ([0-9]+);/\1/p')"
    done
    if ! python3 tools/tdlib-api-diff.py "$T/${a:0:12}.tl" "$T/${b:0:12}.tl"; then
        echo "UWAGA: aplikacja używa czegoś, co się zmieniło: popraw src/telegram." >&2
    fi
    # the day, by which an older app knows a newer one's database
    v="$(TZ=UTC git -C "$T/td" show -s --format=%cd --date=format-local:%Y%m%d "$b")"
    rm -rf "$T"
    [[ "$v" =~ ^[0-9]{8}$ ]] || fail "nie odczytano dnia commita TDLib"
    sed -i "s/$a/$b/" "${TD_FILES[@]}"
    sed -i "s/kTdlibDay = [0-9]*;/kTdlibDay = $v;/" src/telegram/telegram.cpp
    echo "TDLib: zmieniony commit; zbuduje się od nowa przy następnym budowaniu każdego pakietu"
    echo "(Windows: razem z obrazem Dockera). Bazy otwartej przez nową wersję starsza może nie otworzyć."
}

session() {
    local a b T p v
    clean "$LS_FILE" "$LS_DAY_FILE"
    a="$(ls_pinned)" b="$(newest "$LS_URL" refs/heads/dev)"
    [[ -n "$b" ]] || fail "nie odczytano najnowszego commita libsession"
    if [[ "$a" == "$b" ]]; then echo "libsession: najnowszy (${a:0:12})"; return; fi
    T="$(mktemp -d)"
    git init -q "$T"
    git -C "$T" fetch -q --depth 1 "$LS_URL" "$b"
    git -C "$T" checkout -q FETCH_HEAD
    # one after another: a later one may build on an earlier one
    for p in "$PWD"/packaging/libsession/*.patch; do
        git -C "$T" apply "$p" || { rm -rf "$T"; fail "$(basename "$p") nie pasuje do ${b:0:12}; commit bez zmian"; }
    done
    # the day, by which an older app knows a newer one's database
    v="$(TZ=UTC git -C "$T" show -s --format=%cd --date=format-local:%Y%m%d HEAD)"
    rm -rf "$T"
    [[ "$v" =~ ^[0-9]{8}$ ]] || fail "nie odczytano dnia commita libsession"
    sed -i "s/^COMMIT=$a/COMMIT=$b/" "$LS_FILE"
    sed -i "s/kLibsessionDay = [0-9]*;/kLibsessionDay = $v;/" "$LS_DAY_FILE"
    echo "libsession: ${a:0:12} -> ${b:0:12}, nasze poprawki pasują; zbuduj aplikację z Session"
    echo "Bazy otwartej przez nową wersję starsza nie otworzy (aplikacja robi wcześniej jej kopię)."
}

# (a subshell: its folder, its variables and what it puts back on a failure
# stay its own)
bridges() (
clean bridged "$INC" "$SIGNAL_FILE"

T="$(mktemp -d)"
cp bridged/go.mod bridged/go.sum "$INC" "$SIGNAL_FILE" "$T/"
done=
finish() {
    if [[ -z "$done" ]]; then
        cp "$T/go.mod" "$T/go.sum" bridged/
        cp "$T/bridge_l10n.inc" "$INC"
        cp "$T/libsignal.sh" "$SIGNAL_FILE"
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
go get "${BRIDGES[@]/%/@latest}" go.mau.fi/whatsmeow@latest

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

# Signal's connector is made for one version of Signal's library
wants="$(sed -nE 's/.*signal_ffi_version_([0-9_]+)\(\).*/\1/p' "$(go list -m -f '{{.Dir}}' go.mau.fi/mautrix-signal)/pkg/libsignalgo/version.go" | tr _ .)"
has="$(sed -n 's/^VERSION=//p' "../$SIGNAL_FILE")"
if [[ "$wants" != "$has" ]]; then
    echo "==> libsignal $has -> $wants"
    url="$(sed -n 's/^URL=//p' "../$SIGNAL_FILE")"
    commit="$(git ls-remote "$url" "refs/tags/v$wants^{}" "refs/tags/v$wants" | sort -k2 -r | head -1 | cut -f1)"
    [[ "$commit" =~ ^[0-9a-f]{40}$ ]] || fail "nie znaleziono libsignal v$wants"
    git init -q --bare "$T/signal"
    git -C "$T/signal" fetch -q --filter=blob:none --depth 1 "$url" "$commit"
    rust="$(git -C "$T/signal" show FETCH_HEAD:rust-toolchain | grep -oE '[0-9]+\.[0-9]+(\.[0-9]+)?' | head -1)"
    [[ -n "$rust" ]] || fail "nie odczytano wersji Rusta dla libsignal $wants"
    sed -i "s/^VERSION=.*/VERSION=$wants/; s/^COMMIT=.*/COMMIT=$commit/; s/^RUST=[^ ]*/RUST=$rust/" "../$SIGNAL_FILE"
fi
CGO_LDFLAGS="-L$(bash "../$SIGNAL_FILE" ../build-dist/cache/libsignal linux | tail -1)"
export CGO_LDFLAGS

echo "==> kompilacja"
go build -tags signal -o "$T/kmessaging-bridged" ./cmd/kmessaging-bridged
echo "==> testy"
go vet ./...
go test ./...
go test -tags signal ./internal/album ./cmd/...

echo "==> teksty logowania"
go run -tags signal ./cmd/l10ndump > "$T/catalog.json"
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
           https://github.com/mautrix/signal/blob/main/CHANGELOG.md
END
if ! git diff --quiet -- "$INC"; then
    cat <<'END'

Zmieniły się teksty logowania. Po polsku: dopisz nowe do
tools/bridge_l10n_pl.json, odśwież translations/kmessaging_pl.ts (lupdate na
src i qml) i uruchom: tools/gen_bridge_l10n.py fill
END
fi
echo
)

case "${1:-}" in
    ""|--check) check; exit 0 ;;
    bridges|tdlib|session) "$1" ;;
    all) bridges; echo; tdlib; echo; session ;;
    *) sed -n '2,/^set /{/^#/p}' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac

cat <<'END'

Kompiluje się, ale to nie wszystko: nowe ustawienia mostków są domyślnie
wyłączone (bridged/internal/api/network.go), wiadomości mogą przychodzić w
innej postaci (bridged/internal/mx/events.go), a krok logowania może wymagać
czegoś nowego (src/bridge/bridge.cpp, src/weblogin). Przejrzyj listy zmian.
Zanim zatwierdzisz: zbuduj aplikację, zaloguj się i wyślij wiadomość w każdej
z sieci, których to dotyczy.
END
