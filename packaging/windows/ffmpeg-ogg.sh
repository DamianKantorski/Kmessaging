#!/usr/bin/env bash
# FFmpeg again, with the "ogv" and "oga" muxers beside "ogg": Qt Multimedia's
# recorder asks FFmpeg for its Ogg by the type "video/ogg", which is ogv's.
# Without it the answer is a null pointer Qt does not check, and the app died
# at the start of every voice message (0.6.1 to 0.7.0).
# A step of its own in docker/Dockerfile.windows, so the long one before it
# stays cached; the flags are build-static.sh's.
#   ffmpeg-ogg.sh /opt/kmstatic
set -euo pipefail
PREFIX="${1:?prefix}"
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
sed 's/--enable-muxer=\(.*\),ogg,/--enable-muxer=\1,ogg,oga,ogv,/' "$HERE/build-static.sh" > "$HERE/build-static-ogg.sh"
grep -q -- '--enable-muxer=.*,ogg,oga,ogv,' "$HERE/build-static-ogg.sh"
rm -f "$PREFIX/.done-ffmpeg"
STATIC_ONLY=ffmpeg bash "$HERE/build-static-ogg.sh" "$PREFIX"
grep -q ff_ogv_muxer "$PREFIX/lib/libavformat.a"
rm -f "$HERE/build-static-ogg.sh"
touch "$PREFIX/.done-ffmpeg-ogg"
