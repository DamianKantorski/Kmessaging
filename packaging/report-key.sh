#!/usr/bin/env bash
# Makes, once, the key pair problem reports are encrypted with:
#   private: ~/.config/kmessaging/report-key.pem (or $KMESSAGING_REPORT_KEY):
#            stays on this machine only; tools/open-report.sh reads reports
#            with it. Keep a backup: without it no report can be opened.
#   public:  packaging/report-cert.pem, built into the app: commit it.
# An existing key is never overwritten.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
KEY="${KMESSAGING_REPORT_KEY:-$HOME/.config/kmessaging/report-key.pem}"
CERT="${KMESSAGING_REPORT_CERT:-packaging/report-cert.pem}"
command -v openssl >/dev/null || { echo "BŁĄD: brak openssl" >&2; exit 1; }
if [[ ! -f "$KEY" ]]; then
    mkdir -p "$(dirname "$KEY")"
    (umask 077; openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out "$KEY" 2>/dev/null)
    echo "Nowy klucz prywatny: $KEY  (zrób jego kopię zapasową!)"
fi
# (the certificate only carries the public key: its dates are not looked at)
openssl req -x509 -new -key "$KEY" -subj "/CN=Kmessaging reports" -days 36500 -out "$CERT"
echo "Certyfikat: $CERT. Zatwierdź go (git add) i zbuduj pakiety od nowa."
