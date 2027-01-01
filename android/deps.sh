#!/usr/bin/env bash
# The app's libraries for Android, each once, into build-dist/android/<ABI>:
#   android/in.sh android/deps.sh <x86_64|arm64-v8a> [part...]
# The versions and sums are those of the computers' packages
# (docker/build-*.sh, packaging/windows/build-static.sh). Qt is its makers' own
# build, which has to be the same version for the phone and for this machine.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."
ROOT="$PWD" ABI="${1:?usage: android/deps.sh <x86_64|arm64-v8a> [part...]}"
shift
API=28 JOBS="${JOBS:-$(nproc)}"
: "${ANDROID_NDK_ROOT:?run through android/in.sh}"
CLANG="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin"
case "$ABI" in
    x86_64) TRIPLE=x86_64-linux-android SSL=android-x86_64 ARCH=x86_64 QT_ABI=x86_64 VPX=x86_64-android-gcc RUST=x86_64-linux-android ;;
    arm64-v8a) TRIPLE=aarch64-linux-android SSL=android-arm64 ARCH=aarch64 QT_ABI=arm64_v8a VPX=arm64-android-gcc RUST=aarch64-linux-android ;;
    *) echo "unknown ABI: $ABI" >&2; exit 1 ;;
esac
A="$ROOT/build-dist/android" PREFIX="$ROOT/build-dist/android/$ABI" DL="$ROOT/build-dist/android/dl" HOST="$ROOT/build-dist/android/host"
W="$A/work/$ABI"
mkdir -p "$PREFIX" "$DL" "$HOST" "$W"
QT_VERSION=6.12.1 QT_STAMP=6.12.1-0-202611180426 QT_STAMP_HOST=6.12.1-0-202611180427 KF_VERSION=6.33.0
QT_HOST="$A/qt/$QT_VERSION/gcc_64" QT="$A/qt/$QT_VERSION/android_$QT_ABI"

log() { echo "==> [$ABI] $*"; }
done_() { [[ -f "$1/.done-$2" ]]; }
# folders of the work folder, by name; an empty name ends the script
clean() { local n; for n in "$@"; do rm -rf "${W:?}/${n:?}"; done; }
fetch() { # <url> <algorithm> <sum> : the file's path
    local f="$DL/${1##*/}"
    [[ -f "$f" ]] || { curl -fsSL --retry 3 -o "$f.part" "$1" && mv "$f.part" "$f"; }
    echo "$3  $f" | "$2sum" -c --quiet >&2 || { mv "$f" "$f.bad"; echo "BŁĄD: suma $f" >&2; return 1; }
    echo "$f"
}
unpack() { # <name> <archive> : its folder
    clean "src-$1"; mkdir -p "$W/src-$1"; tar -xf "$2" -C "$W/src-$1" --strip-components=1; echo "$W/src-$1"
}
commit() { # <name> <commit> <url> : its folder
    local d="$W/src-$1"
    clean "src-$1"; git init -q "$d"
    git -C "$d" fetch -q --depth 1 "$3" "$2"
    git -C "$d" checkout -q FETCH_HEAD
    [[ "$(git -C "$d" rev-parse HEAD)" == "$2" ]] || return 1
    echo "$d"
}
run() { # <log> <command>...
    local l="$W/$1.log"; shift
    "$@" >>"$l" 2>&1 || { grep -m12 -B1 -A6 -E 'error[: ]|Error[: ]' "$l" >&2 || tail -40 "$l" >&2; echo "BŁĄD: $l" >&2; return 1; }
}
# (from src-<name>, which goes when it is in)
build_in() { # <name>
    run "$1" cmake --build "$W/build-$1" -j "$JOBS"
    run "$1" cmake --install "$W/build-$1"
    clean "build-$1" "src-$1"
}
ndk_cmake() { # <name> <arguments>...
    local n=$1; shift
    clean "build-$n"
    run "$n" cmake -S "$W/src-$n" -B "$W/build-$n" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-$API \
        -DANDROID_STL=c++_shared -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_FIND_ROOT_PATH="$PREFIX" -DCMAKE_PREFIX_PATH="$PREFIX" \
        -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF "$@"
    build_in "$n"
}
qt_cmake() { # the same against Qt, for the KDE libraries
    local n=$1; shift
    clean "build-$n"
    run "$n" cmake -S "$W/src-$n" -B "$W/build-$n" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$QT/lib/cmake/Qt6/qt.toolchain.cmake" -DQT_HOST_PATH="$QT_HOST" \
        -DANDROID_SDK_ROOT="$ANDROID_HOME" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-$API \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_FIND_ROOT_PATH="$PREFIX;$QT" -DCMAKE_PREFIX_PATH="$PREFIX;$HOST" \
        -DECM_DIR="$HOST/share/ECM/cmake" -DBUILD_TESTING=OFF -DBUILD_QCH=OFF -DBUILD_EXAMPLES=OFF "$@"
    build_in "$n"
}
autotools_env() {
    export CC="$CLANG/$TRIPLE$API-clang" CXX="$CLANG/$TRIPLE$API-clang++" AR="$CLANG/llvm-ar" RANLIB="$CLANG/llvm-ranlib" \
        STRIP="$CLANG/llvm-strip" NM="$CLANG/llvm-nm" LD="$CLANG/ld.lld"
}

# ------------------------------------------------------------------ the parts
REPO=https://download.qt.io/online/qtsdkrepository
qt_list() { # <folder> <stamp> <names, |> : the archives there
    curl -fsSL --retry 3 "$REPO/$1/" | grep -oE "href=\"$2($3)[^\"]*\.7z\"" | sed "s/href=\"$2//;s/\"//"
}
qt_package() { # <folder> <stamp> <names, |> <into>
    local f sum n=0
    mkdir -p "$4"
    for f in $(qt_list "$1" "$2" "$3"); do
        sum="$(curl -fsSL --retry 3 "$REPO/$1/$2$f.sha1" | cut -c1-40)"
        # (7z itself refuses the links to links in them)
        bsdtar -xf "$(fetch "$REPO/$1/$2$f" sha1 "$sum")" -C "$4"
        n=$((n + 1))
    done
    [[ $n -gt 0 ]]
}
part_qt() {
    local r m
    if ! done_ "$HOST" "qt-$QT_VERSION"; then
        log "Qt $QT_VERSION for this machine"
        r=linux_x64/desktop/qt6_6121/qt6_6121
        qt_package $r/qt.qt6.6121.linux_gcc_64 $QT_STAMP_HOST 'qtbase|qtdeclarative|qtsvg|qttools|qttranslations' "$QT_HOST"
        qt_package $r/qt.qt6.6121.linux_gcc_64 $QT_STAMP_HOST icu "$QT_HOST/lib"
        for m in qtshadertools qtmultimedia qtquicktimeline qtlottie qtimageformats; do qt_package $r/qt.qt6.6121.addons.$m.linux_gcc_64 $QT_STAMP_HOST $m "$QT_HOST"; done
        touch "$HOST/.done-qt-$QT_VERSION"
    fi
    log "Qt $QT_VERSION"
    r="all_os/android/qt6_6121/qt6_6121_$QT_ABI"
    qt_package "$r/qt.qt6.6121.android_$QT_ABI" $QT_STAMP 'qtbase|qtdeclarative|qtsvg|qttools|qttranslations' "$QT"
    for m in qtshadertools qtmultimedia qtquicktimeline qtlottie qtimageformats; do qt_package "$r/qt.qt6.6121.addons.$m.android_$QT_ABI" $QT_STAMP $m "$QT"; done
    # (as they come they may lack the right to run)
    chmod u+x "$QT"/bin/* "$QT_HOST"/bin/* "$QT_HOST"/libexec/* 2>/dev/null || true
    [[ -f "$QT/lib/cmake/Qt6/qt.toolchain.cmake" ]]
}
part_openssl() {
    log "OpenSSL 3.5.8"
    unpack openssl "$(fetch https://github.com/openssl/openssl/releases/download/openssl-3.5.8/openssl-3.5.8.tar.gz sha256 a8f84a39918ec6415ce765d9b429d313ba97b8143169c172e734b9514464f5b2)" >/dev/null
    (   export PATH="$CLANG:$PATH"
        cd "$W/src-openssl"
        run openssl ./Configure $SSL -D__ANDROID_API__=$API --prefix="$PREFIX" --libdir=lib --openssldir=/system/etc/security no-tests no-docs no-apps no-shared
        run openssl make -j"$JOBS" build_libs
        run openssl make install_dev )
    clean src-openssl
    # for Qt alone, which loads them by these names (Android has a libssl.so of
    # its own); everything of ours takes the .a
    mkdir -p "$PREFIX/extra"
    local cc="$CLANG/$TRIPLE$API-clang" x="-Wl,-z,max-page-size=16384"
    run openssl "$cc" -shared $x -Wl,-soname,libcrypto_3.so -o "$PREFIX/extra/libcrypto_3.so" -Wl,--whole-archive "$PREFIX/lib/libcrypto.a" -Wl,--no-whole-archive
    run openssl "$cc" -shared $x -Wl,-soname,libssl_3.so -o "$PREFIX/extra/libssl_3.so" -Wl,--whole-archive "$PREFIX/lib/libssl.a" -Wl,--no-whole-archive \
        "$PREFIX/extra/libcrypto_3.so"
}
part_protobuf() {
    local a p
    a="$(fetch https://github.com/abseil/abseil-cpp/releases/download/20250512.1/abseil-cpp-20250512.1.tar.gz sha256 9b7a064305e9fd94d124ffa6cc358592eb42b5da588fb4e07d09254aa40086db)"
    p="$(fetch https://github.com/protocolbuffers/protobuf/releases/download/v35.1/protobuf-35.1.tar.gz sha256 f0b6838e7522a8da96126d487068c959bc624926368f3024ac8fd03abd0a1ac4)"
    if ! done_ "$HOST" protoc-35.1; then
        log "protoc 35.1 for this machine"
        mkdir -p "$DL/pb"
        cp "$a" "$DL/pb/abseil-20250512.1.tar.gz"
        cp "$p" "$DL/pb/protobuf-35.1.tar.gz"
        PREFIX="$HOST" SRC_CACHE="$DL/pb" run protoc bash docker/build-protobuf.sh
        touch "$HOST/.done-protoc-35.1"
    fi
    log "abseil, protobuf 35.1"
    unpack abseil "$a" >/dev/null
    ndk_cmake abseil -DCMAKE_CXX_STANDARD=17 -DABSL_PROPAGATE_CXX_STD=ON -DABSL_BUILD_TESTING=OFF
    unpack protobuf "$p" >/dev/null
    ndk_cmake protobuf -Dprotobuf_BUILD_TESTS=OFF -Dprotobuf_BUILD_SHARED_LIBS=OFF -Dprotobuf_ABSL_PROVIDER=package -Dprotobuf_BUILD_PROTOC_BINARIES=OFF
}
part_tdlib() {
    local c=efc8bd090f5e26358dab9019714202c79ce5723e
    log "TDLib $c"
    commit td $c https://github.com/tdlib/td.git >/dev/null
    clean td-host build-td
    run tdlib cmake -S "$W/src-td" -B "$W/td-host" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTD_GENERATE_SOURCE_FILES=ON
    run tdlib cmake --build "$W/td-host" -j "$JOBS" --target prepare_cross_compiling
    run tdlib cmake -S "$W/src-td" -B "$W/build-td" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-$API \
        -DANDROID_STL=c++_shared -DCMAKE_INSTALL_PREFIX="$PREFIX" -DOPENSSL_ROOT_DIR="$PREFIX" -DOPENSSL_USE_STATIC_LIBS=ON \
        -DCMAKE_FIND_ROOT_PATH="$PREFIX" -DTD_ENABLE_LTO=OFF -DTD_INSTALL_SHARED_LIBRARIES=OFF -DTD_INSTALL_STATIC_LIBRARIES=ON
    run tdlib cmake --build "$W/build-td" -j "$JOBS" --target tdjson_static
    run tdlib cmake --install "$W/build-td"
    clean td-host build-td src-td
}
codecs() {
    log "x264, libvpx, opus, libwebp"
    commit x264 0480cb05fa188d37ae87e8f4fd8f1aea3711f7ee https://github.com/mirror/x264.git >/dev/null
    (   autotools_env
        [[ $ARCH == x86_64 ]] && export AS=nasm || export AS="$CC"
        cd "$W/src-x264"
        run x264 ./configure --prefix="$PREFIX" --host=$TRIPLE --enable-static --enable-pic --disable-cli --disable-opencl
        run x264 make -j"$JOBS"
        run x264 make install )
    commit libvpx 6df3ec34557879fff673706f4a1d9fbd0f3a6f0e https://github.com/webmproject/libvpx.git >/dev/null
    (   autotools_env
        # (what the processor can do is asked as it runs: without that the newest
        # instructions the compiler knows are used, and older phones end at them)
        as=()
        [[ $ARCH == x86_64 ]] && as=(--as=nasm) || export AS="$CC"
        cd "$W/src-libvpx"
        run libvpx ./configure --target=$VPX --prefix="$PREFIX" --enable-static --disable-shared --enable-pic \
            --enable-vp9-highbitdepth --disable-vp8-encoder --disable-examples --disable-tools --disable-docs --disable-unit-tests \
            --disable-install-bins --enable-runtime-cpu-detect "${as[@]}"
        run libvpx make -j"$JOBS"
        run libvpx make install )
    unpack opus "$(fetch https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz sha256 65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1)" >/dev/null
    ndk_cmake opus -DOPUS_BUILD_TESTING=OFF -DOPUS_BUILD_PROGRAMS=OFF
    unpack libwebp "$(fetch https://github.com/webmproject/libwebp/archive/refs/tags/v1.6.0.tar.gz sha512 298e0ad4c09392213baf5abb69d330c6203b618800073fe2df91d01d35034197c5d3e29a74573b06971473c52c74514f0e6e0f6c8162f923e2dd15cb1a692aef)" >/dev/null
    ndk_cmake libwebp -DWEBP_BUILD_LIBWEBPMUX=ON -DWEBP_BUILD_ANIM_UTILS=OFF -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF \
        -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF \
        -DWEBP_BUILD_EXTRAS=OFF
    clean src-x264 src-libvpx
}
part_ffmpeg() {
    done_ "$PREFIX" codecs || { codecs; touch "$PREFIX/.done-codecs"; }
    log "FFmpeg 9.1"
    unpack ffmpeg "$(fetch https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz sha256 1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433)" >/dev/null
    (   cd "$W/src-ffmpeg"
        export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
        # (as on the computers; in place of what drives their graphics cards, Android's own encoder)
        run ffmpeg ./configure --prefix="$PREFIX" --target-os=android --arch=$ARCH --enable-cross-compile \
            --cc="$CLANG/$TRIPLE$API-clang" --cxx="$CLANG/$TRIPLE$API-clang++" --ar="$CLANG/llvm-ar" --ranlib="$CLANG/llvm-ranlib" \
            --nm="$CLANG/llvm-nm" --strip="$CLANG/llvm-strip" --pkg-config=pkg-config --pkg-config-flags=--static \
            --enable-static --disable-shared --enable-pic --enable-gpl --enable-version3 --disable-programs --disable-doc --disable-network \
            --disable-avdevice --disable-debug --disable-autodetect --enable-pthreads --enable-zlib --enable-libx264 --enable-libvpx --enable-libopus --enable-libwebp --enable-jni --enable-mediacodec \
            --disable-encoders --enable-encoder=libx264,h264_mediacodec,aac,libopus,opus,libwebp,libwebp_anim,libvpx_vp9,png,mjpeg,pcm_s16le,flac \
            --disable-muxers --enable-muxer=mp4,mov,ipod,ogg,opus,webp,matroska,webm,wav,flac,mp3,adts,null \
            --extra-cflags="-I$PREFIX/include" --extra-ldflags="-L$PREFIX/lib" --extra-libs=-lm
        run ffmpeg make -j"$JOBS"
        run ffmpeg make install )
    clean src-ffmpeg
}
kf() { unpack "$1" "$(fetch "https://download.kde.org/stable/frameworks/${KF_VERSION%.*}/$1-$KF_VERSION.tar.xz" sha256 "$2")" >/dev/null; }
part_kde() {
    if ! done_ "$HOST" "ecm-$KF_VERSION"; then
        log "extra-cmake-modules $KF_VERSION"
        kf extra-cmake-modules fac715dbed88a9faa8ca0c43d7c2fc83d748707a5038178c472ed469cef6fd12
        run ecm cmake -S "$W/src-extra-cmake-modules" -B "$W/build-ecm" -DCMAKE_INSTALL_PREFIX="$HOST" -DBUILD_TESTING=OFF -DBUILD_HTML_DOCS=OFF \
            -DBUILD_MAN_DOCS=OFF -DBUILD_QTHELP_DOCS=OFF
        run ecm cmake --install "$W/build-ecm"
        clean src-extra-cmake-modules build-ecm
        touch "$HOST/.done-ecm-$KF_VERSION"
    fi
    log "qrencode, Kirigami, Prison"
    unpack qrencode "$(fetch https://github.com/fukuchi/libqrencode/archive/refs/tags/v4.1.1.tar.gz sha256 5385bc1b8c2f20f3b91d258bf8ccc8cf62023935df2d2676b5b67049f31a049c)" >/dev/null
    ndk_cmake qrencode -DWITH_TOOLS=NO -DWITH_TESTS=NO -DCMAKE_POLICY_VERSION_MINIMUM=3.5
    kf kirigami 2c92fcac6ba5361257920aa85b1395dac34b89932fffa3e471a546968d432e01
    # (OpenMP, for the colours of pictures: a library Android does not have)
    qt_cmake kirigami -DUSE_DBUS=OFF -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON
    kf prison adac17d22a3cf040f5807552b5148ad7ebb47444e506380fd5fd54ed4933c45c
    sed -i '/add_subdirectory(tools)/d' "$W/src-prison/src/CMakeLists.txt"
    qt_cmake prison -DWITH_DMTX=OFF -DWITH_ZXING=OFF -DWITH_MULTIMEDIA=OFF
}
part_signal() {
    log "libsignal"
    export ANDROID_CLANG="$CLANG" ANDROID_TRIPLE=$TRIPLE ANDROID_API=$API PROTOC="$HOST/bin/protoc"
    run signal packaging/libsignal.sh "$A/libsignal" "android-$RUST"
}

parts=("$@"); [[ ${#parts[@]} -gt 0 ]] || parts=(qt openssl protobuf tdlib ffmpeg kde signal)
for p in "${parts[@]}"; do
    done_ "$PREFIX" "$p" && continue
    t=$SECONDS
    "part_$p"
    touch "$PREFIX/.done-$p"
    log "$p: done in $((SECONDS - t)) s"
done
