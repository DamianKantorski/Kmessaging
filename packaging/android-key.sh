#!/usr/bin/env bash
# Makes, once, the key the Android packages are signed with:
#   ~/.config/kmessaging/android/ (or $KMESSAGING_ANDROID_KEYS), this machine only:
#     release.p12, release.pass   the key and its password
#     trial.keystore              the key of the packages before 0.11 (this machine's own, for trying)
#     lineage                     the old key's word for the new one: phones with such a package take
#                                 the new ones as updates, with nothing lost
#   packaging/android-cert.txt    the certificate's SHA-256, public: commit it
# Keep a backup of that folder somewhere safe: Android takes an update only
# from the same key, so without it every user would have to install anew.
# An existing key is never overwritten. Used by android/sign.sh.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
KEYS="${KMESSAGING_ANDROID_KEYS:-$HOME/.config/kmessaging/android}"
TRIAL="build-dist/android/home/debug.keystore"
umask 077
mkdir -p "$KEYS"
if [[ ! -f "$KEYS/release.p12" ]]; then
    t="$(mktemp -d)"; trap 'rm -rf "$t"' EXIT
    openssl rand -base64 33 | tr -d '\n' > "$KEYS/release.pass"
    openssl req -x509 -newkey rsa:4096 -sha256 -days 12000 -noenc -subj "/CN=Kmessaging" -keyout "$t/key" -out "$t/cert" 2>/dev/null
    openssl pkcs12 -export -name release -inkey "$t/key" -in "$t/cert" -passout "file:$KEYS/release.pass" -out "$KEYS/release.p12"
    echo "Nowy klucz pakietów Androida: $KEYS  (zrób kopię zapasową całego folderu!)"
fi
[[ -f "$KEYS/trial.keystore" || ! -f "$TRIAL" ]] || cp "$TRIAL" "$KEYS/trial.keystore"
if [[ -f "$KEYS/trial.keystore" && ! -f "$KEYS/lineage" ]]; then
    docker run --rm --network none --user "$(id -u):$(id -g)" -v "$PWD/build-dist/android/sdk:/sdk:ro" -v "$KEYS:/keys" kmessaging-build:android \
        /sdk/build-tools/36.0.0/apksigner rotate --out /keys/lineage \
        --old-signer --ks /keys/trial.keystore --ks-pass pass:android --new-signer --ks /keys/release.p12 --ks-pass file:/keys/release.pass
fi
SHA="$(openssl pkcs12 -in "$KEYS/release.p12" -passin "file:$KEYS/release.pass" -nokeys 2>/dev/null | openssl x509 -outform DER | sha256sum | cut -d' ' -f1)"
umask 022
cat > packaging/android-cert.txt <<TXT
# SHA-256 certyfikatu, którym podpisane są pakiety Androida (packaging/android-key.sh, android/sign.sh).
$SHA
TXT
echo "Certyfikat w packaging/android-cert.txt: $SHA"
