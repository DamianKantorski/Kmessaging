#!/usr/bin/env bash
# The bridge as a library (cmd/libkmbridge): the one recipe of all packages.
#
#   bridged/build-lib.sh <output .so/.dll> [linux|windows]
#
# From the environment: GOMODCACHE, GOCACHE, CGO_*, CC, GOAMD64 as go takes
# them; SIGNAL_DIR, the folder of libsignal_ffi.a (packaging/libsignal.sh):
# without it the library has no Signal.
set -euo pipefail
out="$(realpath -m "${1:?usage: bridged/build-lib.sh <output> [linux|windows]}")"
system="${2:-linux}"
cd "$(dirname "${BASH_SOURCE[0]}")"
export CGO_ENABLED=1
# mautrix uses encoding/json/v2: an experiment in Go 1.26, built in later
go list encoding/json/v2 >/dev/null 2>&1 || export GOEXPERIMENT=jsonv2
tags=()
if [[ -n "${SIGNAL_DIR:-}" ]]; then
    tags=(-tags signal)
    export CGO_LDFLAGS="${CGO_LDFLAGS:-} -L$SIGNAL_DIR"
fi
if [[ "$system" == windows ]]; then
    # only what //export names leaves a .dll; the C runtime is linked in
    ext="-static${SIGNAL_DIR:+ -L$SIGNAL_DIR -lkmsignal} -lntdll -luserenv"
else
    # only kmb_*: the SQLite and the BoringSSL inside must not meet the app's
    ext="-Wl,--version-script=$PWD/cmd/libkmbridge/exports.map"
fi
mkdir -p "$(dirname "$out")"
go build "${tags[@]}" -buildmode=c-shared -trimpath -buildvcs=false -ldflags "-s -w -extldflags '$ext'" -o "$out" ./cmd/libkmbridge
# (Go writes a header with its own types beside it; kmbridge.h is ours)
rm -f "${out%.*}.h"
