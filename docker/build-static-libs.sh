#!/usr/bin/env bash
# Static libraries for the Arch package (packaging/arch/PKGBUILD); Arch ships
# only shared ones, and an update that changes a library's name (its SONAME)
# leaves an installed app unable to start until it is built again.
#
#   PREFIX=<folder> docker/build-static-libs.sh openssl
#       for TDLib and the updates' signatures; certificates still come from
#       the system (/etc/ssl)
#   PREFIX=<FFmpeg's folder> docker/build-static-libs.sh codecs
#       libwebp, dav1d, oneVPL's loader; run before docker/build-ffmpeg.sh
#       with the same PREFIX, which then finds these first
#
# Still the system's: libva and libdrm, which belong with its graphics drivers.
# The flags come from CFLAGS and CXXFLAGS. All of these pick their assembly
# for the processor when they run, not the one they are built on.
set -euo pipefail
PREFIX="${PREFIX:?}"
WHAT="${1:?openssl or codecs}"
OPENSSL_VERSION=3.5.8
OPENSSL_SHA=a8f84a39918ec6415ce765d9b429d313ba97b8143169c172e734b9514464f5b2
WEBP_VERSION=1.6.0
WEBP_SHA=298e0ad4c09392213baf5abb69d330c6203b618800073fe2df91d01d35034197c5d3e29a74573b06971473c52c74514f0e6e0f6c8162f923e2dd15cb1a692aef
DAV1D_VERSION=1.5.4
DAV1D_SHA=75ab7c922bc9647d73534c9f6c95a514748557adbf7a4debf95eee52ef1db681012cbaad165a46141d904cdd01c1e6319cdea33d254afb5c6b3d968679e55b98
VPL_VERSION=2.17.0
VPL_COMMIT=d77f9195cf495b937631607333288fd917ae8939
W="${WORK:-$(mktemp -d)}"
JOBS="${JOBS:-$(nproc)}"
mkdir -p "$W" "$PREFIX"
cd "$W"

fail() { echo "BŁĄD [biblioteki statyczne]: $*" >&2; exit 1; }
get() { # <sha256|sha512> <sum> <file> <url>...
    local kind=$1 sum=$2 file=$3 u
    shift 3
    for u in "$@"; do
        curl -fsSL --connect-timeout 20 --retry 2 -o "$file" "$u" \
            && echo "$sum  $file" | "${kind}sum" -c --quiet && return 0
    done
    fail "nie pobrano $file"
}
quiet() { # <name> <command>...: its output only when it fails
    local log="$W/$1.log"
    shift
    "$@" >> "$log" 2>&1 || { tail -40 "$log" >&2; fail "$*"; }
}

case "$WHAT" in
openssl)
    get sha256 "$OPENSSL_SHA" openssl.tar.gz \
        "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz" \
        "https://www.openssl.org/source/openssl-$OPENSSL_VERSION.tar.gz"
    tar -xzf openssl.tar.gz
    cd "openssl-$OPENSSL_VERSION"
    # CFLAGS from the environment are taken by Configure
    quiet openssl ./Configure --prefix="$PREFIX" --libdir=lib --openssldir=/etc/ssl \
        no-shared no-apps no-docs no-tests no-module no-engine no-ssl3 no-weak-ssl-ciphers no-zlib
    quiet openssl make -j"$JOBS" build_libs
    quiet openssl make install_dev
    ;;
codecs)
    get sha512 "$WEBP_SHA" libwebp.tar.gz \
        "https://github.com/webmproject/libwebp/archive/refs/tags/v$WEBP_VERSION.tar.gz"
    tar -xzf libwebp.tar.gz
    quiet libwebp cmake -S "libwebp-$WEBP_VERSION" -B webp-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DBUILD_SHARED_LIBS=OFF -DWEBP_BUILD_LIBWEBPMUX=ON -DWEBP_BUILD_ANIM_UTILS=OFF \
        -DWEBP_BUILD_CWEBP=OFF -DWEBP_BUILD_DWEBP=OFF -DWEBP_BUILD_GIF2WEBP=OFF -DWEBP_BUILD_IMG2WEBP=OFF \
        -DWEBP_BUILD_VWEBP=OFF -DWEBP_BUILD_WEBPINFO=OFF -DWEBP_BUILD_WEBPMUX=OFF -DWEBP_BUILD_EXTRAS=OFF
    quiet libwebp cmake --build webp-build
    quiet libwebp cmake --install webp-build

    get sha512 "$DAV1D_SHA" dav1d.tar.xz \
        "https://downloads.videolan.org/pub/videolan/dav1d/$DAV1D_VERSION/dav1d-$DAV1D_VERSION.tar.xz"
    tar -xJf dav1d.tar.xz
    quiet dav1d meson setup dav1d-build "dav1d-$DAV1D_VERSION" --prefix="$PREFIX" --libdir=lib \
        --buildtype=release --default-library=static -Denable_tools=false -Denable_tests=false
    quiet dav1d meson install -C dav1d-build

    # the loader only: the runtime (libmfx-gen, vpl-gpu-rt) is the driver's
    # and is opened when the app runs
    git init -q libvpl
    quiet libvpl git -C libvpl fetch -q --depth 1 https://github.com/intel/libvpl.git "$VPL_COMMIT"
    quiet libvpl git -C libvpl checkout -q FETCH_HEAD
    [[ "$(git -C libvpl rev-parse HEAD)" == "$VPL_COMMIT" ]] || fail "libvpl: inny commit"
    quiet libvpl cmake -S libvpl -B vpl-build -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTS=OFF -DBUILD_EXAMPLES=OFF -DINSTALL_EXAMPLES=OFF
    quiet libvpl cmake --build vpl-build
    quiet libvpl cmake --install vpl-build
    # C++ inside, which its .pc file does not say (FFmpeg links as C)
    sed -i 's/^Libs\.private:.*/Libs.private: -lstdc++/' "$PREFIX/lib/pkgconfig/vpl.pc"
    grep -q '^Libs.private: -lstdc++$' "$PREFIX/lib/pkgconfig/vpl.pc" || fail "vpl.pc"
    ;;
*)
    fail "openssl albo codecs, nie $WHAT"
    ;;
esac
cd /
rm -rf "$W"
echo "statycznie ($WHAT): $PREFIX"
