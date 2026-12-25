#!/usr/bin/env bash
# AppImage: dist/Kmessaging-<wersja>-x86_64.AppImage z build-dist/stage
# (wersja rozwojowa: dist/Kmessaging-dev-<wersja>-x86_64.AppImage).
# Zawiera Qt 6.10, KDE Frameworks 6.24 i moduły QML z Ubuntu 26.04 (glibc
# 2.43), więc działa na systemach z tą glibc albo nowszą; AppRun mówi to na starszych. Demona kmessaging-bridged
# uruchamia sama aplikacja, chyba że odpowiada już ten z systemd.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
cd "$ROOT"
log()  { printf '\n\033[1;34m==> %s\033[0m\n' "$*"; }
fail() { printf '\n\033[1;31mBŁĄD [AppImage]: %s\033[0m\n' "$*" >&2; exit 1; }
trap 'fail "przerwano w linii $LINENO: $BASH_COMMAND"' ERR

WORK="$ROOT/build-dist"
VERSION="$(cat "$WORK/VERSION")"
if [[ "$(cat "$WORK/FLAVOUR" 2>/dev/null)" == ON ]]; then
    EXE=kmessaging-dev BRIDGED=kmessaging-dev-bridged NAME=Kmessaging-dev
else
    EXE=kmessaging BRIDGED=kmessaging-bridged NAME=Kmessaging
fi
ID=io.github.damiankantorski.$EXE
APPDIR="$WORK/AppDir"
DIST="$ROOT/dist"
QT_LIB="$(dirname "$(dirname "$(qtpaths6 --query QT_INSTALL_PLUGINS)")")"   # /usr/lib/x86_64-linux-gnu
QT_QML="$(qtpaths6 --query QT_INSTALL_QML)"
QT_PLUGINS="$(qtpaths6 --query QT_INSTALL_PLUGINS)"
export APPIMAGE_EXTRACT_AND_RUN=1
[[ -x "$WORK/stage/usr/bin/$EXE" ]] || fail "brak build-dist/stage — najpierw packaging/linux/build-stage.sh"

log "AppImage: AppDir $VERSION"
rm -rf "$APPDIR"
mkdir -p "$APPDIR" "$DIST"
cp -a "$WORK/stage/." "$APPDIR/"
# instalowanie paczek deb/Arch: AppImage podmienia swój plik sam
rm -rf "$APPDIR/usr/lib/$EXE" "$APPDIR/usr/share/polkit-1"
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
# Wayland: bez wtyczek integracji bufora (wayland-egl) i powłoki Qt Quick
# nie dostaje kontekstu OpenGL i aplikacja kończy się błędem („Failed to
# load client buffer integration: wayland-egl”); linuxdeploy ich nie bierze
[[ -d "$QT_PLUGINS/wayland-graphics-integration-client" ]] \
    || fail "brak wtyczek $QT_PLUGINS/wayland-graphics-integration-client (pakiet qt6-wayland)"
for d in wayland-graphics-integration-client wayland-shell-integration wayland-decoration-client; do
    [[ -d "$QT_PLUGINS/$d" ]] && copy "$QT_PLUGINS/$d" plugins
done
# HEIC (zdjęcia z iPhone'a w Session): libvips ma czytnik HEIF jako moduł
# ładowany w czasie działania (vips-modules-*/vips-heif.so, szukany względem
# VIPSHOME, które ustawia AppRun), a libheif dekoduje przez swoje wtyczki
# (LIBHEIF_PLUGIN_PATH); linuxdeploy nie widzi ani jednego, ani drugiego.
# Tylko HEIF: inne moduły vips (ImageMagick, PDF...) ciągnęłyby dużo bibliotek.
LIBDIR=/usr/lib/x86_64-linux-gnu
vipsmod="$(ls -d "$LIBDIR"/vips-modules-* 2>/dev/null | sort -V | tail -1)"
[[ -f "$vipsmod/vips-heif.so" ]] || fail "brak $LIBDIR/vips-modules-*/vips-heif.so (pakiet libvips42t64)"
[[ -d "$LIBDIR/libheif/plugins" ]] || fail "brak wtyczek libheif w $LIBDIR/libheif/plugins (pakiet libheif-plugin-libde265; przebuduj obraz Dockera)"
mkdir -p "$APPDIR/usr/lib/x86_64-linux-gnu/$(basename "$vipsmod")" "$APPDIR/usr/lib/libheif"
cp -a "$vipsmod/vips-heif.so" "$APPDIR/usr/lib/x86_64-linux-gnu/$(basename "$vipsmod")/"
# (libvips szuka modułów w <VIPSHOME>/x86_64-linux-gnu/vips-modules-X.Y:
# do VIPSHOME dokleja ostatni człon swojego libdir z czasu budowania, więc
# AppRun ustawia VIPSHOME=$APPDIR/usr/lib)
cp -a "$LIBDIR/libheif/plugins" "$APPDIR/usr/lib/libheif/"

# (bez ikon Breeze: wszystkie, o które pyta aplikacja i jej biblioteki, ma
# jej własny zestaw, tools/make-icons.py)
# okna plików i jasny/ciemny wygląd z pulpitu przez XDG Desktop Portal (poza
# Plasmą; AppRun go wybiera)
[[ -f "$QT_PLUGINS/platformthemes/libqxdgdesktopportal.so" ]] \
    || fail "brak wtyczki libqxdgdesktopportal.so (pakiet qt6-xdgdesktopportal-platformtheme; przebuduj obraz Dockera)"
mkdir -p "$APPDIR/usr/plugins/platformthemes"
cp -a "$QT_PLUGINS/platformthemes/libqxdgdesktopportal.so" "$APPDIR/usr/plugins/platformthemes/"

# QtWebEngine okna logowania (kmessaging-weblogin): osobny proces silnika,
# zasoby i tłumaczenia (AppRun mówi, gdzie są), a dla NSS moduły ładowane w
# czasie działania (bez nich nie ma TLS)
webproc="$(qtpaths6 --query QT_INSTALL_LIBEXECS)/QtWebEngineProcess"
webres="$(qtpaths6 --query QT_INSTALL_DATA)/resources"
webloc="$(qtpaths6 --query QT_INSTALL_TRANSLATIONS)/qtwebengine_locales"
[[ -x "$webproc" && -f "$webres/qtwebengine_resources.pak" && -d "$webloc" ]] \
    || fail "brak plików QtWebEngine ($webproc, $webres, $webloc; pakiet qt6-webengine-dev, przebuduj obraz Dockera)"
mkdir -p "$APPDIR/usr/libexec" "$APPDIR/usr/resources" "$APPDIR/usr/translations/qtwebengine_locales" "$APPDIR/usr/lib"
cp -aL "$webproc" "$APPDIR/usr/libexec/"
for f in "$webres"/*; do   # (bez zasobów narzędzi dewelopera i wersji debug)
    case "$f" in *devtools*|*.debug.*) ;; *) cp -aL "$f" "$APPDIR/usr/resources/" ;; esac
done
cp -aL "$webloc/pl.pak" "$webloc/en-US.pak" "$APPDIR/usr/translations/qtwebengine_locales/"
nss=()
for m in libsoftokn3 libfreebl3 libfreeblpriv3 libnssckbi; do
    for d in "$LIBDIR" "$LIBDIR/nss"; do
        [[ -f "$d/$m.so" ]] && { cp -aL "$d/$m.so" "$APPDIR/usr/lib/"; nss+=("$m"); break; }
    done
done
[[ " ${nss[*]} " == *" libsoftokn3 "* && " ${nss[*]} " == *" libnssckbi "* ]] || fail "brak modułów NSS w $LIBDIR (pakiet libnss3)"

export QMAKE=/usr/lib/qt6/bin/qmake
export QML_SOURCES_PATHS="$ROOT/qml:$QT_QML/org/kde/desktop"
# (od Qt 6.10 jedna wtyczka libqwayland.so)
EXTRA_PLATFORM_PLUGINS="$(cd "$QT_PLUGINS/platforms" && ls libqwayland*.so | paste -sd';')"
[[ -n "$EXTRA_PLATFORM_PLUGINS" ]] || fail "brak wtyczki platformy Wayland w $QT_PLUGINS/platforms"
export EXTRA_PLATFORM_PLUGINS
export EXTRA_QT_MODULES="waylandclient;svg"
export LD_LIBRARY_PATH="$APPDIR/usr/lib:${LD_LIBRARY_PATH:-}"
extra_libs=()
for so in "$APPDIR/usr/libexec/QtWebEngineProcess" "$APPDIR"/usr/lib/lib{softokn3,freebl3,freeblpriv3,nssckbi}.so \
          "$APPDIR"/usr/lib/x86_64-linux-gnu/vips-modules-*/*.so "$APPDIR"/usr/lib/libheif/plugins/*.so \
          "$APPDIR"/usr/plugins/wayland-*/*.so "$APPDIR"/usr/plugins/kf6/*/*.so "$APPDIR"/usr/plugins/kf6/kirigami/*/*.so "$APPDIR"/usr/plugins/multimedia/*.so "$APPDIR"/usr/plugins/platformthemes/*.so \
          "$APPDIR"/usr/qml/org/kde/desktop/*.so "$APPDIR"/usr/qml/org/kde/qqc2desktopstyle/*/*.so; do
    [[ -f "$so" ]] && extra_libs+=(--deploy-deps-only "$so")
done
linuxdeploy-x86_64.AppImage --appdir "$APPDIR" \
    -e "$APPDIR/usr/bin/$EXE" -e "$APPDIR/usr/bin/$BRIDGED" -e "$APPDIR/usr/bin/$EXE-weblogin" "${extra_libs[@]}" \
    -d "$APPDIR/usr/share/applications/$ID.desktop" -i "$APPDIR/usr/share/icons/hicolor/scalable/apps/$ID.svg" \
    --plugin qt > "$WORK/linuxdeploy.log" 2>&1 || { tail -40 "$WORK/linuxdeploy.log"; fail "linuxdeploy"; }

# (gdyby wtyczka qt linuxdeploy sama skopiowała całe tłumaczenia i narzędzia
# dewelopera silnika)
rm -f "$APPDIR"/usr/resources/*devtools* "$APPDIR"/usr/resources/*.debug.*
find "$APPDIR/usr/translations/qtwebengine_locales" -name '*.pak' ! -name pl.pak ! -name en-US.pak -delete
[[ -f "$APPDIR/usr/lib/libQt6WebEngineCore.so.6" ]] || fail "linuxdeploy nie dołączył libQt6WebEngineCore"

# KIconThemes rejestruje przy starcie ikony Breeze z biblioteki (26 MB): w jej
# miejscu taka, która nie robi nic
breeze="$APPDIR/usr/lib/libKF6BreezeIcons.so.6"
[[ -f "$breeze" ]] || fail "linuxdeploy nie dołączył libKF6BreezeIcons"
[[ "$(nm -D --defined-only "$breeze" | awk '$2=="T"{print $3}')" == _ZN11BreezeIcons9initIconsEv ]] \
    || fail "libKF6BreezeIcons ma inne funkcje niż initIcons: sprawdź, czego potrzebuje KIconThemes"
echo 'namespace BreezeIcons { __attribute__((visibility("default"))) void initIcons() {} }' \
    | g++ -shared -fPIC -O2 -s -Wl,-soname,libKF6BreezeIcons.so.6 -x c++ - -o "$breeze"

# AppRun: linuxdeploy-plugin-qt nie robi zaczepów dla Qt 6 (AppRun to samo
# dowiązanie do programu), więc własny skrypt ze środowiskiem.
rm -f "$APPDIR/AppRun"
# najnowsza glibc, o którą pyta cokolwiek w środku
glibc="$(find "$APPDIR/usr" -type f \( -name '*.so*' -o -perm -u+x \) -exec objdump -T {} + 2>/dev/null \
    | grep -oE 'GLIBC_2\.[0-9]+' | sort -uV | tail -1 | cut -d_ -f2)"
[[ -n "$glibc" ]] || fail "nie ustalono potrzebnej wersji glibc"
sed "s|/usr/bin/kmessaging\"|/usr/bin/$EXE\"|; s|@GLIBC@|$glibc|" packaging/appimage/AppRun > "$APPDIR/AppRun"
log "AppImage: potrzebna glibc $glibc"
chmod 755 "$APPDIR/AppRun"

out="$DIST/$NAME-$VERSION-x86_64.AppImage"
rm -f "$out"
# (mocniej niż domyślnie, większymi blokami: 15 MB mniej, czyta się tak samo szybko)
ARCH=x86_64 VERSION="$VERSION" appimagetool-x86_64.AppImage --no-appstream \
    --mksquashfs-opt -Xcompression-level --mksquashfs-opt 22 --mksquashfs-opt -b --mksquashfs-opt 512K "$APPDIR" "$out" > "$WORK/appimagetool.log" 2>&1 \
    || { tail -20 "$WORK/appimagetool.log"; fail "appimagetool"; }
(cd "$DIST" && sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
log "AppImage: $out ($(du -h "$out" | cut -f1))"
