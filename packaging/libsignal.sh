#!/usr/bin/env bash
# Signal's own library (libsignal, in Rust) as the bridge daemon links it in,
# for the Signal connector (go.mau.fi/mautrix-signal): the commit below, which
# must be the version that connector is written for.
#
#   packaging/libsignal.sh <cache folder> [linux|windows|android-<target>]
#
# Builds libsignal_ffi.a once per version and system, with a Rust of its own
# in the cache (rustup's, checked by its hash; the machine's is left alone),
# and says on the last line the folder it is in: for the linker's -L. What it
# needs besides: git, curl, cmake, a C++ compiler (MinGW for windows), libclang
# and protoc (PROTOC, when it is not in the PATH).
# In windows' folder there are also the few things its Go flags ask for that
# MinGW lacks (-ldl, and one function in -lkmsignal).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VERSION=0.109.3
COMMIT=ed4fb2a9f2d5b531db2bc16ecf047533aad185f1
URL=https://github.com/signalapp/libsignal.git
RUST=1.98.1   # libsignal's rust-toolchain
RUSTUP=1.29.0
RUSTUP_SHA=4acc9acc76d5079515b46346a485974457b5a79893cfb01112423c89aeb5aa10

CACHE="${1:?usage: packaging/libsignal.sh <cache folder> [linux|windows]}"
SYSTEM="${2:-linux}"
mkdir -p "$CACHE"
CACHE="$(cd "$CACHE" && pwd)"
say() { echo "libsignal: $*" >&2; }
fail() { echo "BŁĄD [libsignal]: $*" >&2; exit 1; }
case "$SYSTEM" in
    linux)   TARGET=x86_64-unknown-linux-gnu ;;
    windows) TARGET=x86_64-pc-windows-gnu ;;
    # (with the NDK of android/deps.sh: ANDROID_CLANG, ANDROID_TRIPLE, ANDROID_API)
    android-*) TARGET="${SYSTEM#android-}" ;;
    *) fail "nieznany system $SYSTEM (linux, windows)" ;;
esac

# the version the connector in go.mod is made for
if command -v go >/dev/null; then
    module="$(cd "$ROOT/bridged" && go mod download go.mau.fi/mautrix-signal >&2 && go list -m -f '{{.Dir}}' go.mau.fi/mautrix-signal)"
    wants="$(sed -nE 's/.*signal_ffi_version_([0-9_]+)\(\).*/\1/p' "$module/pkg/libsignalgo/version.go" | tr _ .)"
    [[ "$wants" == "$VERSION" ]] || fail "mautrix-signal jest dla libsignal $wants, a tu jest $VERSION: tools/update-protocols.sh bridges"
fi

# (the C in it is compiled against this system's libc: each has its own)
[[ "$SYSTEM" == linux ]] && SYSTEM="linux-$(. /etc/os-release; echo "$ID${VERSION_ID:-}")"
OUT="$CACHE/$SYSTEM-$VERSION-$(sha1sum "${BASH_SOURCE[0]}" | cut -c1-8)"
if [[ ! -f "$OUT/.done" ]]; then
    export RUSTUP_HOME="$CACHE/rustup" CARGO_HOME="$CACHE/cargo" RUSTUP_TOOLCHAIN="$RUST"
    unset RUSTC_WRAPPER RUSTFLAGS CARGO_BUILD_TARGET CARGO_ENCODED_RUSTFLAGS
    if [[ ! -x "$CARGO_HOME/bin/rustup" ]]; then
        say "Rust $RUST"
        tmp="$(mktemp -d)"
        curl -fsSL --retry 2 -o "$tmp/rustup-init" \
            "https://static.rust-lang.org/rustup/archive/$RUSTUP/x86_64-unknown-linux-gnu/rustup-init"
        echo "$RUSTUP_SHA  $tmp/rustup-init" | sha256sum -c --quiet
        chmod +x "$tmp/rustup-init"
        env -u RUSTUP_TOOLCHAIN "$tmp/rustup-init" -y -q --no-modify-path --profile minimal --default-toolchain "$RUST" \
            > "$CACHE/rustup.log" 2>&1 || { cat "$CACHE/rustup.log" >&2; fail "instalacja Rusta w $CACHE"; }
        rm -rf "$tmp"
    fi
    export PATH="$CARGO_HOME/bin:$PATH"
    # (some of its crates look for protoc by name only)
    [[ -z "${PROTOC:-}" ]] || export PATH="$PATH:$(dirname "$PROTOC")"
    command -v protoc >/dev/null || fail "brak protoc (pakiet protobuf albo zmienna PROTOC)"
    rustup -q toolchain install "$RUST" --profile minimal -t "$TARGET" >> "$CACHE/rustup.log" 2>&1 \
        || { tail -20 "$CACHE/rustup.log" >&2; fail "Rust dla $TARGET"; }

    src="$CACHE/src"
    [[ -d "$src/.git" ]] || git init -q "$src"
    if [[ "$(git -C "$src" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$COMMIT" ]]; then
        say "źródła $VERSION"
        git -C "$src" fetch -q --depth 1 "$URL" "$COMMIT"
        git -C "$src" checkout -q --force FETCH_HEAD
    fi

    say "$VERSION, $SYSTEM: kompilacja (kilka minut, raz na wersję)"
    work="$CACHE/build-$SYSTEM"
    log="$CACHE/$SYSTEM.log"
    if [[ "$SYSTEM" == windows ]]; then
        export CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=x86_64-w64-mingw32-gcc
        export BINDGEN_EXTRA_CLANG_ARGS="--target=x86_64-w64-mingw32 --sysroot=/usr/x86_64-w64-mingw32 -I/usr/x86_64-w64-mingw32/include"
    fi
    if [[ "$SYSTEM" == android-* ]]; then
        cc="$ANDROID_CLANG/$ANDROID_TRIPLE$ANDROID_API-clang"
        name="${TARGET//-/_}"
        export "CARGO_TARGET_${name^^}_LINKER=$cc" "CC_$name=$cc" "CXX_$name=$cc++" "AR_$name=$ANDROID_CLANG/llvm-ar"
        export "BINDGEN_EXTRA_CLANG_ARGS_$name=--target=$ANDROID_TRIPLE$ANDROID_API --sysroot=${ANDROID_CLANG%/bin}/sysroot"
        export ANDROID_NDK_HOME="$ANDROID_NDK_ROOT"
    fi
    # (its own flags: a makepkg.conf's -march or LTO is not for BoringSSL)
    (cd "$src" && env -u CFLAGS -u CXXFLAGS -u CPPFLAGS -u LDFLAGS CARGO_TARGET_DIR="$work" \
        cargo build --locked --release -p libsignal-ffi --target "$TARGET") > "$log" 2>&1 \
        || { tail -40 "$log" >&2; fail "kompilacja (cały dziennik: $log)"; }
    rm -rf "$OUT"
    mkdir -p "$OUT"
    cp "$work/$TARGET/release/libsignal_ffi.a" "$OUT/"
    if [[ "$SYSTEM" == windows ]]; then
        cc=x86_64-w64-mingw32
        $cc-ar rcs "$OUT/libdl.a"
        # an inline function in MinGW's headers, called from Rust
        printf '%s\n' '#include <winsock2.h>' '#include <windows.h>' \
            'char *gai_strerrorA(int code) { static __thread char text[256];' \
            '    if (!FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, 0, (DWORD)code, 0, text, sizeof text, 0))' \
            '        text[0] = 0;' \
            '    return text; }' > "$OUT/kmsignal.c"
        $cc-gcc -O2 -c "$OUT/kmsignal.c" -o "$OUT/kmsignal.o"
        $cc-ar rcs "$OUT/libkmsignal.a" "$OUT/kmsignal.o"
        rm "$OUT/kmsignal.o" "$OUT/kmsignal.c"
    fi
    rm -rf "$work"
    # the ones made for this system before
    find "$CACHE" -mindepth 1 -maxdepth 1 -type d -name "$SYSTEM-[0-9]*" ! -path "$OUT" -exec rm -rf {} +
    touch "$OUT/.done"
fi
echo "$OUT"
