#!/usr/bin/env bash
# Makes, once, the private repository reports go to (README.md, step 1), with
# the workflow that opens an issue for each. Needs gh, logged in.
set -euo pipefail
REPO="${1:-DamianKantorski/kmessaging-reports}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if gh repo view "$REPO" >/dev/null 2>&1; then
    echo "Repozytorium $REPO już jest, nic nie zmieniam." >&2
    exit 1
fi
dir="$(mktemp -d)"
trap 'rm -rf "$dir"' EXIT
cp -r "$HERE/private-repo/." "$dir"
printf '# Zgłoszenia z Kmessaging\n\nZaszyfrowane; otwiera je `tools/open-report.sh <numer>` w repozytorium Kmessaging.\n' > "$dir/README.md"
git -C "$dir" init -q -b main
git -C "$dir" add -A
git -C "$dir" commit -q -m "Reports from Kmessaging"
gh repo create "$REPO" --private --source "$dir" --push
[[ "$(gh repo view "$REPO" --json visibility -q .visibility)" == PRIVATE ]] || { echo "BŁĄD: $REPO nie jest prywatne!" >&2; exit 1; }
