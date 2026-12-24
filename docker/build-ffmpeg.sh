#!/usr/bin/env bash
# FFmpeg's libraries, static, into /opt/ffmpeg ($PREFIX), for the app in the
# .deb, the AppImage and the Arch package: linked into kmessaging itself, so the package does not
# depend on one version of the system's FFmpeg (Debian 13 has libavcodec61,
# newer Ubuntus another one, and a package naming one does not install
# where the other is). The codec libraries that change their names between
# distributions go in statically as well (x264, libvpx, libwebp: Debian's
# static archives, linked from here; Arch has none, so with CODECS=source
# x264 and libvpx are built here as well, and libwebp, whose name stays,
# is the system's); dav1d (AV1: FFmpeg's own decoder needs a graphics card
# for it), VA-API and oneVPL stay the system's (libdav1d7, libva2, libvpl2:
# the same names everywhere); NVENC needs only headers.
#
# What the app does with it (src/media.cpp): read anything it is sent or
# asked to send, re-encode videos as H.264 in MP4 (x264, NVENC, VA-API,
# QSV) with AAC, WebM stickers into animated WebP. Playback is Qt
# Multimedia's, with the system's FFmpeg as before.
set -euo pipefail
PREFIX="${PREFIX:-/opt/ffmpeg}"
CODECS="${CODECS:-system}"
FFMPEG_VERSION=9.1
FFMPEG_SHA=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
NVH_VERSION=12.2.72.0
NVH_SHA=c295a2ba8a06434d4bdc5c2208f8a825285210d71d91d572329b2c51fd0d4d03
X264_COMMIT=0480cb05fa188d37ae87e8f4fd8f1aea3711f7ee
VPX_VERSION=1.17.0
VPX_COMMIT=6df3ec34557879fff673706f4a1d9fbd0f3a6f0e
W="${WORK:-/tmp/ffmpeg-build}"
LIBDIR=/usr/lib/x86_64-linux-gnu
mkdir -p "$W" "$PREFIX/lib"
cd "$W"

get() { # <url> <sha256> <file>
    local u
    for u in "$1" "${1/https:\/\/ffmpeg.org/https:\/\/www.ffmpeg.org}"; do
        curl -fsSL --connect-timeout 20 --retry 2 -o "$3" "$u" && echo "$2  $3" | sha256sum -c --quiet && return 0
    done
    echo "BŁĄD [ffmpeg]: nie pobrano $1" >&2
    exit 1
}

# NVENC/NVDEC's headers (the driver's libraries are loaded at run time)
get "https://github.com/FFmpeg/nv-codec-headers/releases/download/n$NVH_VERSION/nv-codec-headers-$NVH_VERSION.tar.gz" \
    "$NVH_SHA" nvh.tar.gz
tar -xzf nvh.tar.gz
make -C "nv-codec-headers-$NVH_VERSION" PREFIX="$PREFIX" install >/dev/null

# a commit (its hash is the check), from the first of the addresses that has it
checkout() { # <folder> <commit> <url>...
    local dir=$1 commit=$2 u
    shift 2
    git init -q "$dir"
    for u in "$@"; do
        git -C "$dir" fetch -q --depth 1 "$u" "$commit" && git -C "$dir" checkout -q FETCH_HEAD \
            && [[ "$(git -C "$dir" rev-parse HEAD)" == "$commit" ]] && return 0
    done
    echo "BŁĄD [ffmpeg]: nie pobrano $dir ($commit)" >&2
    exit 1
}

# the codec libraries' static archives, beside FFmpeg's: -L$PREFIX/lib comes
# first on the link line, so the linker takes these, not the .so files
if [[ "$CODECS" == source ]]; then
    checkout x264 "$X264_COMMIT" https://code.videolan.org/videolan/x264.git https://github.com/mirror/x264.git
    (cd x264 && ./configure --prefix="$PREFIX" --enable-static --enable-pic --disable-cli --disable-opencl \
        && make -j"$(nproc)" && make install) > x264.log 2>&1 || { tail -30 x264.log; exit 1; }
    # WebM stickers with transparency: read, and written (the emotes sent to
    # Telegram); VP8 only read
    checkout libvpx "$VPX_COMMIT" https://github.com/webmproject/libvpx.git https://chromium.googlesource.com/webm/libvpx
    (cd libvpx && ./configure --prefix="$PREFIX" --enable-static --disable-shared --enable-pic --enable-vp9-highbitdepth \
        --disable-vp8-encoder --disable-examples --disable-tools --disable-docs \
        --disable-unit-tests --disable-install-bins --as=nasm \
        && make -j"$(nproc)" && make install) > libvpx.log 2>&1 || { tail -30 libvpx.log; exit 1; }
else
for a in libx264 libvpx libwebp libwebpmux libsharpyuv; do
    [[ -f "$LIBDIR/$a.a" ]] || { echo "BŁĄD [ffmpeg]: brak $LIBDIR/$a.a" >&2; exit 1; }
    ln -sf "$LIBDIR/$a.a" "$PREFIX/lib/$a.a"
done
fi

get "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" "$FFMPEG_SHA" ffmpeg.tar.xz
tar -xJf ffmpeg.tar.xz
cd "ffmpeg-$FFMPEG_VERSION"
# every decoder, demuxer, parser and filter; encoders and muxers only those used
PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" ./configure --prefix="$PREFIX" \
    --enable-static --disable-shared --enable-pic --enable-gpl --enable-version3 \
    --pkg-config-flags=--static \
    --disable-programs --disable-doc --disable-network --disable-avdevice --disable-debug \
    --disable-autodetect --enable-pthreads --enable-zlib \
    --enable-vaapi --enable-libdrm --enable-ffnvcodec --enable-nvenc --enable-nvdec --enable-libvpl \
    --enable-libx264 --enable-libvpx --enable-libwebp --enable-libdav1d \
    --disable-encoders --enable-encoder=libx264,h264_nvenc,h264_vaapi,h264_qsv,aac,opus,libwebp,libwebp_anim,libvpx_vp9,png,mjpeg,pcm_s16le,flac \
    --disable-muxers --enable-muxer=mp4,mov,ipod,ogg,opus,webp,matroska,webm,wav,flac,mp3,adts,null \
    --extra-ldflags="-L$PREFIX/lib" \
    > "$W/configure.log" 2>&1 || { tail -30 "$W/configure.log"; tail -30 ffbuild/config.log; exit 1; }
make -j"$(nproc)" > "$W/build.log" 2>&1 || { grep -m20 -A5 error "$W/build.log"; exit 1; }
make install > /dev/null
cd /
rm -rf "$W"
echo "FFmpeg $FFMPEG_VERSION: $PREFIX"
