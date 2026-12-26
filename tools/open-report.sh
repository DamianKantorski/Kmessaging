#!/usr/bin/env bash
# Opens a problem report sent from the app (kmessaging-report-….txt):
#   tools/open-report.sh report.txt > report-open.txt
# with the private key from packaging/report-key.sh.
set -euo pipefail
KEY="${KMESSAGING_REPORT_KEY:-$HOME/.config/kmessaging/report-key.pem}"
[[ $# == 1 ]] || { echo "użycie: $0 <plik zgłoszenia>" >&2; exit 2; }
# (Qt's qCompress: 4 bytes of length, then zlib)
openssl cms -decrypt -binary -inform PEM -in "$1" -inkey "$KEY" \
    | python3 -Ic 'import sys, zlib; sys.stdout.buffer.write(zlib.decompress(sys.stdin.buffer.read()[4:]))'
