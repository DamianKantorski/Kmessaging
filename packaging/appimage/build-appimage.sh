#!/usr/bin/env bash
# AppImage: dist/Kmessaging-<wersja>-x86_64.AppImage z build-dist/stage.
# Zawiera Qt 6.8, KDE Frameworks 6.13 i moduły QML z Debiana 13 (glibc 2.41),
# więc działa na systemach z glibc >= 2.41. Demony (whatevrd,
# kmessaging-bridged) uruchamia sama aplikacja, chyba że odpowiadają już te z systemd.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
log()  { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[1;31mBŁĄD [AppImage]: %s\033[0m\n' "$*" >&2; exit 1; }
trap 'fail "przerwano w linii $LINENO: $BASH_COMMAND"' ERR

WORK="$ROOT/build-dist"
VERSION="$(cat "$WORK/VERSION")"
ID=io.github.damiankantorski.kmessaging
APPDIR="$WORK/AppDir"
DIST="$ROOT/dist"
QT_LIB="$(dirname "$(dirname "$(qtpaths6 --query QT_INSTALL_PLUGINS)")")"   # /usr/lib/x86_64-linux-gnu
QT_QML="$(qtpaths6 --query QT_INSTALL_QML)"
QT_PLUGINS="$(qtpaths6 --query QT_INSTALL_PLUGINS)"
export APPIMAGE_EXTRACT_AND_RUN=1
[[ -x "$WORK/stage/usr/bin/kmessaging" ]] || fail "brak build-dist/stage — najpierw packaging/linux/build-stage.sh"

log "AppImage: AppDir $VERSION"
rm -rf "$APPDIR"
mkdir -p "$APPDIR" "$DIST"
cp -a "$WORK/stage/." "$APPDIR/"
rm -rf "$APPDIR/usr/lib/systemd"   # bez usług systemd: demona uruchamia aplikacja

# Ładowane w czasie działania, czego linuxdeploy nie wykryje: styl KDE dla
# QtQuick Controls (moduł QML + wtyczka platformy Kirigami), sprawdzanie
# pisowni (wtyczki Sonnet), odtwarzanie (backend FFmpeg QtMultimedia).
copy() { mkdir -p "$APPDIR/usr/$2"; cp -a "$1" "$APPDIR/usr/$2/"; }
copy "$QT_QML/org/kde/desktop" qml/org/kde
copy "$QT_QML/org/kde/qqc2desktopstyle" qml/org/kde
copy "$QT_PLUGINS/kf6/kirigami" plugins/kf6
copy "$QT_PLUGINS/kf6/sonnet" plugins/kf6
copy "$QT_PLUGINS/kf6/kwindowsystem" plugins/kf6
copy "$QT_PLUGINS/multimedia" plugins
# ikony Breeze: poza Plasmą motyw systemu nie ma większości nazw, o które
# pyta okno (aplikacja wybiera Breeze sama, gdy pulpit to nie KDE)
# okna plików i jasny/ciemny wygląd z pulpitu przez XDG Desktop Portal (poza
# Plasmą; AppRun go wybiera)
[[ -f "$QT_PLUGINS/platformthemes/libqxdgdesktopportal.so" ]] \
    || fail "brak wtyczki libqxdgdesktopportal.so (pakiet qt6-xdgdesktopportal-platformtheme; przebuduj obraz Dockera)"
mkdir -p "$APPDIR/usr/plugins/platformthemes"
cp -a "$QT_PLUGINS/platformthemes/libqxdgdesktopportal.so" "$APPDIR/usr/plugins/platformthemes/"
copy /usr/share/icons/breeze share/icons
copy /usr/share/icons/breeze-dark share/icons

export QMAKE=/usr/lib/qt6/bin/qmake
export QML_SOURCES_PATHS="$ROOT/qml:$QT_QML/org/kde/desktop"
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so;libqwayland-egl.so"
export EXTRA_QT_MODULES="waylandclient;svg"
export LD_LIBRARY_PATH="$APPDIR/usr/lib:${LD_LIBRARY_PATH:-}"
extra_libs=()
for so in "$APPDIR"/usr/plugins/kf6/*/*.so "$APPDIR"/usr/plugins/kf6/kirigami/*/*.so "$APPDIR"/usr/plugins/multimedia/*.so "$APPDIR"/usr/plugins/platformthemes/*.so \
          "$APPDIR"/usr/qml/org/kde/desktop/*.so "$APPDIR"/usr/qml/org/kde/qqc2desktopstyle/*/*.so; do
    [[ -f "$so" ]] && extra_libs+=(--deploy-deps-only "$so")
done
linuxdeploy-x86_64.AppImage --appdir "$APPDIR" \
    -e "$APPDIR/usr/bin/kmessaging" -e "$APPDIR/usr/bin/whatevrd" -e "$APPDIR/usr/bin/kmessaging-bridged" "${extra_libs[@]}" \
    -d "$APPDIR/usr/share/applications/$ID.desktop" -i "$APPDIR/usr/share/icons/hicolor/scalable/apps/$ID.svg" \
    --plugin qt > "$WORK/linuxdeploy.log" 2>&1 || { tail -40 "$WORK/linuxdeploy.log"; fail "linuxdeploy"; }

# AppRun: linuxdeploy-plugin-qt nie robi zaczepów dla Qt 6 (AppRun to samo
# dowiązanie do programu), więc własny skrypt ze środowiskiem.
rm -f "$APPDIR/AppRun"
install -m755 packaging/appimage/AppRun "$APPDIR/AppRun"

out="$DIST/Kmessaging-$VERSION-x86_64.AppImage"
rm -f "$out"
ARCH=x86_64 VERSION="$VERSION" appimagetool-x86_64.AppImage --no-appstream "$APPDIR" "$out" > "$WORK/appimagetool.log" 2>&1 \
    || { tail -20 "$WORK/appimagetool.log"; fail "appimagetool"; }
(cd "$DIST" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
log "AppImage: $out ($(du -h "$out" | cut -f1))"
