#!/usr/bin/env bash
# Pakiet Debian/Ubuntu: dist/kmessaging_<wersja>_amd64.deb z build-dist/stage
# (packaging/linux/build-stage.sh); z gałęzi dev: kmessaging-dev_<wersja>_amd64.deb,
# instalowany obok stabilnego (własny program, demon i usługa). Biblioteki z Ubuntu 26.04 (Qt 6.10, KF 6.24):
# działa na Ubuntu 26.04 LTS i nowszych.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
log()  { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[1;31mBŁĄD [deb]: %s\033[0m\n' "$*" >&2; exit 1; }
trap 'fail "przerwano w linii $LINENO: $BASH_COMMAND"' ERR

WORK="$ROOT/build-dist"
VERSION="$(cat "$WORK/VERSION")"
if [[ "$(cat "$WORK/FLAVOUR" 2>/dev/null)" == ON ]]; then
    NAME=kmessaging-dev BRIDGED=kmessaging-dev-bridged
    SUMMARY="WhatsApp, Telegram, Messenger, Instagram and Signal for KDE Plasma (development version)"
else
    NAME=kmessaging BRIDGED=kmessaging-bridged
    SUMMARY="WhatsApp, Telegram, Messenger, Instagram and Signal for KDE Plasma"
fi
PKG="$WORK/deb/${NAME}_${VERSION}_amd64"
DIST="$ROOT/dist"
[[ -x "$WORK/stage/usr/bin/$NAME" ]] || fail "brak build-dist/stage — najpierw packaging/linux/build-stage.sh"

log "deb: składanie $VERSION"
rm -rf "$WORK/deb"   # also older versions' trees
mkdir -p "$PKG/DEBIAN" "$DIST"
cp -a "$WORK/stage/." "$PKG/"
# Debian: licencje w /usr/share/doc/<pakiet>/copyright
doc="$PKG/usr/share/doc/$NAME"
mkdir -p "$doc"
{
    echo "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/"
    echo "Upstream-Name: kmessaging"
    echo "Source: https://github.com/DamianKantorski/Kmessaging"
    echo
    for f in "$PKG"/usr/share/licenses/kmessaging/*; do
        echo "Files: ($(basename "$f"))"
        echo "License: see below"
        sed 's/^$/./; s/^/ /' "$f"
        echo
    done
} > "$doc/copyright"
rm -rf "$PKG/usr/share/licenses"

# zależności bibliotek z dpkg-shlibdeps, moduły QML i wtyczki ręcznie
# (ładowane w czasie działania, shlibdeps ich nie widzi)
tmp="$(mktemp -d)"
mkdir -p "$tmp/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: amd64\n' "$NAME" "$NAME" > "$tmp/debian/control"
shlibs="$(cd "$tmp" && dpkg-shlibdeps -O "$PKG/usr/bin/$NAME" "$PKG/usr/bin/$BRIDGED" "$PKG/usr/bin/$NAME-weblogin" "$PKG/usr/lib/$NAME/package-update" 2>/dev/null | sed -n 's/^shlibs:Depends=//p')"
rm -rf "$tmp"
# kod QML skompilowany do C++ sięga prywatnej części Qt, więc shlibdeps
# przypina pakiet do jednej wersji Qt i nie wszedłby na następne Ubuntu;
# te symbole są tam dalej (pakiety z Qt 6.8 działały z 6.10)
shlibs="$(sed -E 's/qt6-[a-z]+-private-abi \([^)]*\)(, )?//g; s/, $//' <<<"$shlibs")"
qml="qml6-module-org-kde-kirigami, qml6-module-org-kde-prison, qml6-module-org-kde-desktop, \
qml6-module-org-kde-sonnet, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, \
qml6-module-qtquick-dialogs, qml6-module-qtquick-window, qml6-module-qtquick-templates, \
qml6-module-qtqml-workerscript, qml6-module-qtmultimedia, qml6-module-qt-labs-lottieqt, qt6-image-formats-plugins, qt6-svg-plugins, \
sonnet6-plugins, breeze-icon-theme, qt6-xdgdesktopportal-platformtheme"

size="$(du -sk --apparent-size "$PKG" | cut -f1)"
cat > "$PKG/DEBIAN/control" <<CTRL
Package: $NAME
Version: $VERSION
Architecture: amd64
Maintainer: Damian Kantorski <noreply@github.com>
Installed-Size: $size
Depends: $shlibs, $qml, pkexec, polkitd
Recommends: qt6-wayland
Suggests: hunspell-pl, hunspell-en-us
Provides: $BRIDGED
Section: net
Priority: optional
Homepage: https://github.com/DamianKantorski/Kmessaging
Description: $SUMMARY
 A native messaging client written in Qt, QML and Kirigami. WhatsApp,
 Messenger, Instagram and Signal go through the kmessaging-bridged daemon (the
 mautrix-whatsapp and mautrix-meta connectors; WhatsApp linked to your phone
 as a companion device), Telegram through TDLib. Unofficial, not affiliated
 with WhatsApp, Telegram or Meta.
CTRL
# demon: usługa użytkownika, którą uruchamia aplikacja (bez włączania dla
# wszystkich kont); whatevrd z wersji do 0.2 już niepotrzebny
cat > "$PKG/DEBIAN/postinst" <<'SH'
#!/bin/sh
set -e
if [ "$1" = configure ] && command -v systemctl >/dev/null; then
    systemctl --global disable whatevrd.socket >/dev/null 2>&1 || true
fi
SH
chmod 755 "$PKG/DEBIAN/postinst"

out="$DIST/${NAME}_${VERSION}_amd64.deb"
dpkg-deb --root-owner-group -Zxz --build "$PKG" "$out" > /dev/null
(cd "$DIST" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
log "deb: $out"
dpkg-deb --info "$out" | sed -n '/Depends/p'
