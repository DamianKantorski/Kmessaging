#!/usr/bin/env bash
# The libraries a fully static Kmessaging for Windows needs and MSYS2 has no
# static build of, built from their sources into one prefix (by default
# /opt/kmstatic), with MinGW-w64 GCC against MSYS2's static libraries (its
# UCRT64 tree) and MSYS2's static Qt (qt6-static):
#
#   FFmpeg          our own configuration: the codecs, formats and filters
#                   the app and Qt Multimedia use, hardware encoders (NVENC,
#                   AMF, QSV) and decoders (D3D11VA, DXVA2)
#   Qt Multimedia   again, over qt6-static's, with its FFmpeg backend (the
#                   package has only Media Foundation's)
#   qrencode, libheif, libvips   (Prison's QR codes; Session's pictures)
#   KDE Frameworks  the ones the app uses on Windows (Kirigami, Sonnet,
#                   qqc2-desktop-style, KIconThemes with Breeze, Prison) and
#                   theirs, as static libraries and static QML plugins
#
#   packaging/windows/build-static.sh [prefix]
#
# Run by docker/Dockerfile.windows (one image layer); each part leaves a
# stamp in the prefix and is skipped next time. Sources are fetched from
# their projects' release servers and checked against the sha256 below.
set -euo pipefail
trap 'echo "BŁĄD [static]: przerwano w linii $LINENO: $BASH_COMMAND" >&2' ERR

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PREFIX="${1:-/opt/kmstatic}"
MSYS2=${MSYS2_ROOT:-/opt/msys2}
SYS=$MSYS2/ucrt64
QT=$SYS/qt6-static
WORK=${STATIC_WORK:-/tmp/kmstatic-build}
JOBS=${JOBS:-$(nproc)}
T=x86_64-w64-mingw32
mkdir -p "$PREFIX" "$WORK"
log() { echo "==> static: $*"; }

QT_VERSION=6.12.1
KF_VERSION=6.33.0
FFMPEG_VERSION=9.1
HEIF_VERSION=1.23.7
VIPS_VERSION=8.19.0
QRENCODE_VERSION=4.1.1

# pkg-config over the prefix and MSYS2's tree, always --static
export KMSTATIC_PREFIX="$PREFIX" MSYS2_ROOT="$MSYS2"
export PKG_CONFIG="$HERE/pkg-config-static"
mkdir -p "$PREFIX/bin"
ln -sf "$PKG_CONFIG" "$PREFIX/bin/$T-pkg-config"
export PATH="$PREFIX/bin:$PATH"

# qt6-static comes without its Windows programs (bin/: 1.9 GB of tools that
# never run here; Qt's tools are the build machine's). Its CMake files still
# check that they exist: empty stand-ins
grep -rhoE '\$\{_IMPORT_PREFIX\}/bin/[A-Za-z0-9_.-]+\.exe' "$QT/lib/cmake" | sort -u \
    | sed "s#\\\${_IMPORT_PREFIX}#$QT#" | while read -r exe; do
    [[ -e "$exe" ]] || { mkdir -p "$(dirname "$exe")"; : > "$exe"; }
done

TOOLCHAIN="$HERE/toolchain-mingw64-static.cmake"
cmake_build() { # <source> <build> [cmake args...]
    local src=$1 bld=$2
    shift 2
    cmake -S "$src" -B "$bld" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN" -DMSYS2_ROOT="$MSYS2" \
        -DKMSTATIC_PREFIX="$PREFIX" -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF "$@" >"$bld.cmake.log" 2>&1 \
        || { tail -40 "$bld.cmake.log" >&2; return 1; }
    cmake --build "$bld" -j "$JOBS" >"$bld.build.log" 2>&1 || { grep -m20 -B2 -A8 -E "error|Error" "$bld.build.log" >&2; return 1; }
    cmake --install "$bld" >/dev/null
}

# where else a source can be had: the same path on mirrors of the project's
# own download server (download.kde.org and download.qt.io send each request
# to some mirror, which may be down)
mirrors_of() { # <url> -> the url, then the mirrors' urls
    local url=$1 m
    echo "$url"
    case "$url" in
        https://download.kde.org/*)
            for m in https://cdn.download.kde.org https://mirror.netcologne.de/kde https://ftp.gwdg.de/pub/linux/kde \
                     https://kde.mirror.garr.it/kde/ftp https://mirrors.mit.edu/kde https://mirrors.ocf.berkeley.edu/kde; do
                echo "$m/${url#https://download.kde.org/}"
            done ;;
        https://download.qt.io/*)
            for m in https://ftp.fau.de/qtproject https://mirror.netcologne.de/qtproject https://mirrors.dotsrc.org/qtproject \
                     https://mirrors.ocf.berkeley.edu/qt; do
                echo "$m/${url#https://download.qt.io/}"
            done ;;
        https://repo.msys2.org/*)
            for m in https://mirror.msys2.org https://mirror.yandex.ru/mirrors/msys2; do
                echo "$m/${url#https://repo.msys2.org/}"
            done ;;
        https://ffmpeg.org/*)
            echo "https://www.ffmpeg.org/${url#https://ffmpeg.org/}" ;;
    esac
}

fetch() { # <url> <sha256> -> path of the file in the work folder
    local url=$1 sum=$2 f="$WORK/$(basename "$1")" u
    if [[ -f "$f" ]] && { [[ "$sum" == - ]] || echo "$sum  $f" | sha256sum -c --quiet 2>/dev/null; }; then
        echo "$f"
        return
    fi
    # each address in turn until one gives the file with the right sum
    for u in $(mirrors_of "$url"); do
        rm -f "$f.part"
        if ! curl -fsSL --connect-timeout 20 --retry 2 --retry-delay 3 -o "$f.part" "$u"; then
            echo "==> static: nie pobrano $u, następny serwer" >&2
            continue
        fi
        if [[ "$sum" != - ]] && ! echo "$sum  $f.part" | sha256sum -c --quiet 2>/dev/null; then
            echo "==> static: zła suma sha256 z $u, następny serwer" >&2
            continue
        fi
        mv "$f.part" "$f"
        echo "$f"
        return
    done
    rm -f "$f.part"
    echo "BŁĄD [static]: nie pobrano $(basename "$url") z żadnego serwera" >&2
    exit 1
}

unpack() { # <archive> -> the folder it holds
    local a=$1 d
    d="$WORK/src-$(basename "$a" | sed -E 's/\.(tar\.(gz|xz|zst|bz2)|tgz)$//')"
    rm -rf "$d"
    mkdir -p "$d"
    tar -xf "$a" -C "$d" --strip-components=1
    echo "$d"
}

done_() { [[ -f "$PREFIX/.done-$1" ]]; }
stamp() { touch "$PREFIX/.done-$1"; }

# ---------------------------------------------------------------- FFmpeg
build_ffmpeg() {
    done_ ffmpeg && return
    log "FFmpeg $FFMPEG_VERSION"
    local src
    local a
    a="$(fetch "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA")"
    src="$(unpack "$a")"
    # every decoder, demuxer, parser and filter (what Qt Multimedia plays,
    # what the outbox reads); encoders and muxers only those used: the
    # outbox's H.264 (x264, NVENC, AMF, QSV) and AAC into MP4, stickers'
    # animated WebP and Telegram's WebM (VP9), voice messages' Opus in Ogg (Qt's recorder)
    (cd "$src" && ./configure --prefix="$PREFIX" --target-os=mingw32 --arch=x86_64 --cross-prefix=$T- \
        --pkg-config="$PKG_CONFIG" --enable-static --disable-shared --enable-gpl --enable-version3 \
        --disable-programs --disable-doc --disable-network --disable-avdevice --disable-debug \
        --disable-autodetect --enable-w32threads --enable-zlib \
        --enable-d3d11va --enable-dxva2 --enable-ffnvcodec --enable-nvenc --enable-nvdec --enable-amf \
        --enable-libvpl --enable-libx264 --enable-libvpx --enable-libwebp --enable-libdav1d --enable-libopus \
        --disable-encoders --enable-encoder=libx264,h264_nvenc,h264_amf,h264_qsv,aac,libopus,opus,libwebp,libwebp_anim,libvpx_vp9,png,mjpeg,pcm_s16le,flac \
        --disable-muxers --enable-muxer=mp4,mov,ipod,ogg,opus,webp,matroska,webm,wav,flac,mp3,adts,null \
        --extra-cflags="-I$SYS/include" --extra-ldflags="-L$SYS/lib" \
        >"$WORK/ffmpeg.configure.log" 2>&1) || { tail -n 30 "$WORK/ffmpeg.configure.log" >&2; tail -n 30 "$src/ffbuild/config.log" >&2; return 1; }
    make -C "$src" -j "$JOBS" >"$WORK/ffmpeg.build.log" 2>&1 || { grep -m20 -A5 -E "error" "$WORK/ffmpeg.build.log" >&2; return 1; }
    make -C "$src" install >/dev/null
    rm -rf "$src"
    stamp ffmpeg
}

# ---------------------------------------------------------------- Qt Multimedia
# over qt6-static's own (same version), with the FFmpeg backend as the only one
build_qtmultimedia() {
    done_ qtmultimedia && return
    log "Qt Multimedia $QT_VERSION (FFmpeg)"
    local a src
    a="$(fetch "https://download.qt.io/official_releases/qt/${QT_VERSION%.*}/$QT_VERSION/submodules/qtmultimedia-everywhere-src-$QT_VERSION.tar.xz" \
        5a125bc2bede8c6512296e0f3204a9922741fd144fcae7d4a66b3c007bb125e3)"
    src="$(unpack "$a")"
    cmake_build "$src" "$WORK/qtmultimedia" -DCMAKE_INSTALL_PREFIX="$QT" -DFFMPEG_DIR="$PREFIX" \
        -DINPUT_ffmpeg=yes -DFEATURE_ffmpeg=ON -DQT_DEFAULT_MEDIA_BACKEND=ffmpeg \
        -DFEATURE_wmf=OFF -DFEATURE_native_windows_backend=OFF -DFEATURE_gstreamer=OFF \
        -DFEATURE_spatialaudio=OFF -DFEATURE_spatialaudio_quick3d=OFF -DFEATURE_quick3d=OFF \
        -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF
    rm -rf "$src" "$WORK/qtmultimedia"
    stamp qtmultimedia
}

# ---------------------------------------------------------------- qrencode
# (Prison's QR codes; MSYS2 builds only its DLL) from MSYS2's source package
build_qrencode() {
    done_ qrencode && return
    log "qrencode $QRENCODE_VERSION"
    local a d src
    a="$(fetch "https://repo.msys2.org/mingw/sources/mingw-w64-qrencode-$QRENCODE_VERSION-6.src.tar.zst" \
        3d5e94e10cf1e8e8c5bb005a74ba423fcfecbb23df9a48c66368f99f35e6fb9f)"
    d="$WORK/qrencode-pkg"
    rm -rf "$d" && mkdir -p "$d"
    bsdtar -xf "$a" -C "$d" --strip-components=1
    echo "5385bc1b8c2f20f3b91d258bf8ccc8cf62023935df2d2676b5b67049f31a049c  $d/qrencode-$QRENCODE_VERSION.tar.gz" | sha256sum -c --quiet
    src="$(unpack "$d/qrencode-$QRENCODE_VERSION.tar.gz")"
    cmake_build "$src" "$WORK/qrencode" -DWITH_TOOLS=NO -DWITH_TESTS=NO -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    rm -rf "$src" "$d" "$WORK/qrencode"
    stamp qrencode
}

# ---------------------------------------------------------------- libheif
# HEIC (libde265) and AVIF (dav1d) decoding for libvips
build_heif() {
    done_ heif && return
    log "libheif $HEIF_VERSION"
    local a src
    a="$(fetch "https://github.com/strukturag/libheif/releases/download/v$HEIF_VERSION/libheif-$HEIF_VERSION.tar.gz" \
        f7483e818503ea6224c8863e4a56ac02c7089021a98472c811c12aa19faf2475)"
    src="$(unpack "$a")"
    cmake_build "$src" "$WORK/heif" -DWITH_LIBDE265=ON -DWITH_DAV1D=ON -DWITH_DAV1D_PLUGIN=OFF \
        -DWITH_X265=OFF -DWITH_X264=OFF -DWITH_OpenH264_DECODER=OFF -DWITH_AOM_DECODER=OFF -DWITH_AOM_ENCODER=OFF \
        -DWITH_SvtEnc=OFF -DWITH_RAV1E=OFF -DWITH_JPEG_DECODER=OFF -DWITH_JPEG_ENCODER=OFF \
        -DWITH_OpenJPEG_DECODER=OFF -DWITH_OpenJPEG_ENCODER=OFF -DWITH_OPENJPH_ENCODER=OFF -DWITH_FFMPEG_DECODER=OFF \
        -DWITH_LIBSHARPYUV=OFF -DWITH_EXAMPLES=OFF -DWITH_GDK_PIXBUF=OFF -DENABLE_PLUGIN_LOADING=OFF \
        -DBUILD_DOCUMENTATION=OFF -DWITH_FUZZERS=OFF \
        -DCMAKE_CXX_FLAGS="-DLIBDE265_STATIC_BUILD" -DCMAKE_C_FLAGS="-DLIBDE265_STATIC_BUILD"
    rm -rf "$src" "$WORK/heif"
    stamp heif
}

# ---------------------------------------------------------------- libvips
# Session's pictures: JPEG, PNG, WebP, HEIC/AVIF; modules built in
build_vips() {
    done_ vips && return
    log "libvips $VIPS_VERSION"
    local a src cross="$WORK/meson-cross.ini" glib="'-DGLIB_STATIC_COMPILATION', '-DGOBJECT_STATIC_COMPILATION', '-DGIO_STATIC_COMPILATION', '-DGMODULE_STATIC_COMPILATION'"
    a="$(fetch "https://github.com/libvips/libvips/releases/download/v$VIPS_VERSION/vips-$VIPS_VERSION.tar.xz" \
        a2eb91459bd12bbe25c5a76e186efb410f56291bec4b8939a40f80228c153464)"
    src="$(unpack "$a")"
    cat > "$cross" <<INI
[binaries]
c = '$T-gcc'
cpp = '$T-g++'
ar = '$T-ar'
strip = '$T-strip'
windres = '$T-windres'
pkg-config = '$PKG_CONFIG'

[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'

[built-in options]
c_args = [$glib]
cpp_args = [$glib]
INI
    meson setup "$WORK/vips" "$src" --cross-file "$cross" --prefix "$PREFIX" --libdir lib \
        --default-library=static --buildtype=release -Dauto_features=disabled \
        -Dmodules=disabled -Dheif=enabled -Djpeg=enabled -Dpng=enabled -Dwebp=enabled -Dexif=enabled \
        -Dlcms=enabled -Dzlib=enabled -Dnsgif=true -Dppm=false -Dqoi=false -Danalyze=false -Dradiance=false \
        -Dcplusplus=true -Ddeprecated=false -Dexamples=false -Dtools=false -Dtests=false -Ddocs=false \
        -Dcpp-docs=false -Dintrospection=disabled -Dvapi=false -Dman=false \
        >"$WORK/vips.setup.log" 2>&1 || { tail -40 "$WORK/vips.setup.log" >&2; return 1; }
    ninja -C "$WORK/vips" -j "$JOBS" >"$WORK/vips.build.log" 2>&1 || { grep -m20 -A6 "error" "$WORK/vips.build.log" >&2; return 1; }
    ninja -C "$WORK/vips" install >/dev/null
    rm -rf "$src" "$WORK/vips"
    stamp vips
}

# ---------------------------------------------------------------- KDE Frameworks
# the build machine's own KF6 tools (kconfig_compiler, Sonnet's
# parsetrigrams) run during the build
KF_HOST=(-DKF6_HOST_TOOLING=/usr/lib/cmake)
build_kf() { # <name> <sha256> [cmake args...]
    local name=$1 sum=$2
    shift 2
    done_ "kf-$name" && return
    log "$name $KF_VERSION"
    local a src
    a="$(fetch "https://download.kde.org/stable/frameworks/${KF_VERSION%.*}/$name-$KF_VERSION.tar.xz" "$sum")"
    src="$(unpack "$a")"
    # written on Windows, where file names ignore case: MinGW's headers are
    # lower case
    { grep -rlZ '<Windows.h>' "$src" || true; } | xargs -0 -r sed -i 's/<Windows.h>/<windows.h>/'
    [[ "$name" == breeze-icons ]] && breeze_dark_resource "$src"
    # Prison's command-line tool (prison-datamatrix.exe): not needed, and a
    # program linked here takes all of Qt's default plugins (TIFF with its
    # codecs among them)
    [[ "$name" == prison ]] && sed -i '/add_subdirectory(tools)/d' "$src/src/CMakeLists.txt"
    cmake_build "$src" "$WORK/$name" "${KF_HOST[@]}" -DBUILD_QCH=OFF -DBUILD_EXAMPLES=OFF "$@"
    rm -rf "$src" "$WORK/$name"
    stamp "kf-$name"
}

# Extra CMake Modules of the same version (only CMake files, for the build
# machine: installed into the prefix, where the frameworks look first)
build_ecm() {
    done_ ecm && return
    log "extra-cmake-modules $KF_VERSION"
    local a src
    a="$(fetch "https://download.kde.org/stable/frameworks/${KF_VERSION%.*}/extra-cmake-modules-$KF_VERSION.tar.xz" \
        fac715dbed88a9faa8ca0c43d7c2fc83d748707a5038178c472ed469cef6fd12)"
    src="$(unpack "$a")"
    cmake -S "$src" -B "$WORK/ecm" -DCMAKE_INSTALL_PREFIX="$PREFIX" -DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF \
        -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF >"$WORK/ecm.cmake.log" 2>&1 || { tail -20 "$WORK/ecm.cmake.log" >&2; return 1; }
    cmake --install "$WORK/ecm" >/dev/null
    rm -rf "$src" "$WORK/ecm"
    stamp ecm
}

# Breeze's library packs only the light theme (KDE recolours it through
# KIconThemes, which the static build leaves out): breeze-dark in it too,
# made of the dark copies its build generates anyway (the rest falls back
# to breeze through the theme's Inherits), under /icons/breeze-dark
breeze_dark_resource() { # <breeze-icons source>
    local src=$1
    # the resource list its build checks against (light and dark icons
    # together, the same name twice): each name once, the dark copy where
    # there is one, the dark theme's index
    cat > "$src/icons/dark-qrc.awk" <<'AWK'
/<file alias=/ {
    match($0, /alias="[^"]*"/); a = substr($0, RSTART + 7, RLENGTH - 8)
    if ($0 ~ /\/icons-dark\//) dark[a] = $0
    else if (!(a in light)) light[a] = $0
    next
}
END {
    print "<!DOCTYPE RCC><RCC version=\"1.0\">"; print "<qresource>"
    for (a in light) if (!(a in dark)) print light[a]
    for (a in dark) print dark[a]
    print "</qresource>"; print "</RCC>"
}
AWK
    cat >> "$src/icons/CMakeLists.txt" <<'CMAKE'

# Kmessaging (static Windows build): breeze-dark in the library as well
if(WITH_ICONS_LIBRARY)
    set(RESOURCE_FILE_DARK ${CMAKE_CURRENT_BINARY_DIR}/breeze-icons-dark.qrc)
    add_custom_command(OUTPUT ${RESOURCE_FILE_DARK}
        COMMAND awk -f ${CMAKE_CURRENT_SOURCE_DIR}/dark-qrc.awk ${RESOURCE_FILE}.dark.dummy > ${RESOURCE_FILE_DARK}
        DEPENDS ${RESOURCE_FILE} ${CMAKE_CURRENT_SOURCE_DIR}/dark-qrc.awk)
    qt_add_big_resources(kbreezeicons_dark_SRCS ${RESOURCE_FILE_DARK} OPTIONS --root /icons/breeze-dark)
    target_sources(KF6BreezeIcons PRIVATE ${kbreezeicons_dark_SRCS})
endif()
CMAKE
    # registered with the light one by BreezeIcons::initIcons()
    sed -i 's/^\(\s*\)Q_INIT_RESOURCE(breeze_icons);/&\n\1Q_INIT_RESOURCE(breeze_icons_dark);/' "$src/icons/breezeicons.cpp"
    grep -q 'Q_INIT_RESOURCE(breeze_icons_dark)' "$src/icons/breezeicons.cpp"
}

# Breeze's two build tools (the dark copies of the icons, the resource list),
# for the build machine, into <prefix>/host/bin
build_breeze_tools() {
    done_ breeze-tools && return
    log "breeze-icons $KF_VERSION: narzędzia"
    local a src
    a="$(fetch "https://download.kde.org/stable/frameworks/${KF_VERSION%.*}/breeze-icons-$KF_VERSION.tar.xz" \
        e1e6d57c1d6c0552c6fff61caff02af857ea46d65c37e9c370b68e6c6dbe15e3)"
    src="$(unpack "$a")"
    cmake -S "$src" -B "$WORK/breeze-tools" -G Ninja -DCMAKE_INSTALL_PREFIX="$PREFIX/host" -DECM_DIR="$PREFIX/share/ECM/cmake" \
        -DWITH_ICON_GENERATION=OFF -DWITH_ICONS_LIBRARY=OFF -DSKIP_INSTALL_ICONS=ON -DINSTALL_HOST_TOOLS=ON \
        -DBUILD_TESTING=OFF >"$WORK/breeze-tools.cmake.log" 2>&1 || { tail -20 "$WORK/breeze-tools.cmake.log" >&2; return 1; }
    cmake --build "$WORK/breeze-tools" --target generate-symbolic-dark qrcAlias >"$WORK/breeze-tools.build.log" 2>&1 \
        || { tail -20 "$WORK/breeze-tools.build.log" >&2; return 1; }
    mkdir -p "$PREFIX/host/bin"
    cp "$WORK/breeze-tools/bin/generate-symbolic-dark" "$WORK/breeze-tools/bin/qrcAlias" "$PREFIX/host/bin/"
    rm -rf "$src" "$WORK/breeze-tools"
    stamp breeze-tools
}

build_kf6() {
    build_ecm
    build_kf kconfig d99d1d45b9bf21c50196eee6a0d57c16019941055c74a511d6bf5b63b6512cf4 \
        -DKCONFIG_USE_QML=OFF -DUSE_DBUS=OFF
    build_breeze_tools
    build_kf breeze-icons e1e6d57c1d6c0552c6fff61caff02af857ea46d65c37e9c370b68e6c6dbe15e3 \
        -DWITH_ICON_GENERATION=OFF -DSKIP_INSTALL_ICONS=ON -DWITH_ICONS_LIBRARY=ON \
        -DKF6_HOST_TOOLING="$PREFIX/host/bin"
    build_kf kirigami 2c92fcac6ba5361257920aa85b1395dac34b89932fffa3e471a546968d432e01 -DUSE_DBUS=OFF
    build_kf sonnet d854349eda3b4197406f6c3619ba5d2dc5140eb56bc3ff0b40ab957d6ec0f015 -DSONNET_USE_WIDGETS=OFF
    # without KIconThemes and KColorScheme (optional for it): icons through
    # QIcon's theme (Breeze, built in), colours from Qt's palette
    build_kf qqc2-desktop-style 5624e9c7c5f6d42bc9fe156566b54c03bc055c9e75b486dd03e499d28566b914 -DUSE_DBUS=OFF \
        -DCMAKE_DISABLE_FIND_PACKAGE_KF6IconThemes=ON -DCMAKE_DISABLE_FIND_PACKAGE_KF6ColorScheme=ON
    build_kf prison adac17d22a3cf040f5807552b5148ad7ebb47444e506380fd5fd54ed4933c45c \
        -DWITH_DMTX=OFF -DWITH_ZXING=OFF -DWITH_MULTIMEDIA=OFF
}

FFMPEG_SHA=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
# Qt Multimedia's FFmpeg backend names Windows' library "Dwmapi" (as on
# Windows, where case does not matter); MinGW's is libdwmapi.a
mkdir -p "$PREFIX/lib"
ln -sf "/usr/$T/lib/libdwmapi.a" "$PREFIX/lib/libDwmapi.a"

PARTS="${STATIC_ONLY:-ffmpeg qtmultimedia qrencode heif vips kf6}"
for part in $PARTS; do
    "build_$part"
done
log "gotowe: $PREFIX"
