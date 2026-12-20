#!/usr/bin/env bash
# Makes, once, the key pair that signs updates (Windows installer, AppImage):
#   private: ~/.config/kmessaging/update-ed25519.pem (or $KMESSAGING_SIGN_KEY):
#            stays on this machine only; release.sh signs with it. Keep a
#            backup somewhere safe: without it no update can be signed for
#            the copies already out there.
#   public:  packaging/update-pubkey.txt, built into the app: commit it.
# An existing key is never overwritten; run again, it only writes the public
# key out again.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
KEY="${KMESSAGING_SIGN_KEY:-$HOME/.config/kmessaging/update-ed25519.pem}"
command -v openssl >/dev/null || { echo "BŁĄD: brak openssl" >&2; exit 1; }
if [[ ! -f "$KEY" ]]; then
    mkdir -p "$(dirname "$KEY")"
    (umask 077; openssl genpkey -algorithm ed25519 -out "$KEY")
    echo "Nowy klucz prywatny: $KEY  (zrób jego kopię zapasową!)"
fi
PUB="$(openssl pkey -in "$KEY" -pubout -outform DER | tail -c 32 | base64 -w0)"
cat > packaging/update-pubkey.txt <<TXT
# Klucz publiczny Ed25519 aktualizacji (base64, 32 bajty), wbudowywany w aplikację.
# Podpisy robi release.sh kluczem prywatnym z packaging/update-key.sh.
$PUB
TXT
echo "Klucz publiczny w packaging/update-pubkey.txt: $PUB"
echo "Zatwierdź go (git add packaging/update-pubkey.txt) i zbuduj pakiety od nowa."
