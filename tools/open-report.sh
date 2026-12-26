#!/usr/bin/env bash
# Opens a problem report from the app, with the private key from
# packaging/report-key.sh:
#   tools/open-report.sh kmessaging-report-….txt    a file (GitHub, e-mail)
#   tools/open-report.sh 20261226-1a2b3c4d          one sent from the app, by
#                                                   its number (needs gh)
set -euo pipefail
KEY="${KMESSAGING_REPORT_KEY:-$HOME/.config/kmessaging/report-key.pem}"
REPO="${KMESSAGING_REPORTS_REPO:-DamianKantorski/kmessaging-reports}"
[[ $# == 1 ]] || { echo "użycie: $0 <plik zgłoszenia albo jego numer>" >&2; exit 2; }
file="$1"
if [[ ! -f "$file" && "$1" =~ ^([0-9]{4})([0-9]{2})([0-9]{2})-[0-9a-f]{8}$ ]]; then
    day="${BASH_REMATCH[1]}-${BASH_REMATCH[2]}-${BASH_REMATCH[3]}"
    file="$(mktemp)"
    trap 'rm -f "$file"' EXIT
    # (as a blob, in base64: gh takes no binary answers, and a file over 1 MB
    # comes no other way)
    sha="$(gh api "repos/$REPO/contents/reports/$day" -q ".[] | select(.name == \"$1.cms\") | .sha")"
    [[ -n "$sha" ]] || { echo "BŁĄD: nie ma zgłoszenia $1 w $REPO" >&2; exit 1; }
    gh api "repos/$REPO/git/blobs/$sha" -q .content | base64 -d > "$file"
fi
form=DER
[[ "$(head -c 5 "$file")" == "-----" ]] && form=PEM
# (Qt's qCompress: 4 bytes of length, then zlib)
openssl cms -decrypt -binary -inform "$form" -in "$file" -inkey "$KEY" \
    | python3 -Ic 'import sys, zlib; sys.stdout.buffer.write(zlib.decompress(sys.stdin.buffer.read()[4:]))'
