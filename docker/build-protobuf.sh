#!/usr/bin/env bash
# Buduje statyczne abseil + protobuf do /opt/protobuf (część obrazu Dockera).
# Debian 13 ma protobuf 3.21, za stary dla plików .proto demona (edition 2024),
# a jego abseil 20240722 jest za stary dla nowego protobufa. Oba linkowane
# statycznie: pakiety nie zależą od nich w czasie działania.
set -euo pipefail
ABSL_VERSION="${ABSL_VERSION:-20250512.1}"
ABSL_SHA256="${ABSL_SHA256:-9b7a064305e9fd94d124ffa6cc358592eb42b5da588fb4e07d09254aa40086db}"
PROTOBUF_VERSION="${PROTOBUF_VERSION:-35.1}"
PROTOBUF_SHA256="${PROTOBUF_SHA256:-f0b6838e7522a8da96126d487068c959bc624926368f3024ac8fd03abd0a1ac4}"
PREFIX="${PREFIX:-/opt/protobuf}"
SRC="${SRC_CACHE:-/tmp/protobuf-src}"
JOBS="${JOBS:-$(nproc)}"

fetch() {  # url sha256 file
    [[ -f "$SRC/$3" ]] || curl -fsSL -o "$SRC/$3" "$1"
    echo "$2  $SRC/$3" | sha256sum -c --quiet -
}
mkdir -p "$SRC"
fetch "https://github.com/abseil/abseil-cpp/releases/download/$ABSL_VERSION/abseil-cpp-$ABSL_VERSION.tar.gz" "$ABSL_SHA256" "abseil-$ABSL_VERSION.tar.gz"
fetch "https://github.com/protocolbuffers/protobuf/releases/download/v$PROTOBUF_VERSION/protobuf-$PROTOBUF_VERSION.tar.gz" "$PROTOBUF_SHA256" "protobuf-$PROTOBUF_VERSION.tar.gz"

work="$(mktemp -d)"
tar -xzf "$SRC/abseil-$ABSL_VERSION.tar.gz" -C "$work"
tar -xzf "$SRC/protobuf-$PROTOBUF_VERSION.tar.gz" -C "$work"
common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_POSITION_INDEPENDENT_CODE=ON
        -DBUILD_SHARED_LIBS=OFF -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_PREFIX_PATH="$PREFIX")
cmake -S "$work/abseil-cpp-$ABSL_VERSION" -B "$work/absl-build" "${common[@]}" \
    -DCMAKE_CXX_STANDARD=17 -DABSL_PROPAGATE_CXX_STD=ON -DABSL_BUILD_TESTING=OFF
cmake --build "$work/absl-build" -j "$JOBS"
cmake --install "$work/absl-build"
cmake -S "$work/protobuf-$PROTOBUF_VERSION" -B "$work/pb-build" "${common[@]}" \
    -Dprotobuf_BUILD_TESTS=OFF -Dprotobuf_BUILD_SHARED_LIBS=OFF -Dprotobuf_ABSL_PROVIDER=package
cmake --build "$work/pb-build" -j "$JOBS"
cmake --install "$work/pb-build"
rm -rf "$work"
"$PREFIX/bin/protoc" --version
