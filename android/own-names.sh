#!/usr/bin/env bash
# Two static libraries with functions of the same names (GnuTLS and OpenSSL
# take their assembly from one author, not the same versions of it): in one
# program the linker would stop, or without a word give one library the
# other's. Those in <library> that <other> has too get a prefix of their own.
#   android/own-names.sh <llvm-nm> <llvm-objcopy> <library.a> <other.a> <prefix>
set -euo pipefail
export LC_ALL=C
NM=$1 OBJCOPY=$2 LIB=$3 OTHER=$4 PREFIX=$5
t="$(mktemp -d)"
trap 'rm -rf "$t"' EXIT
# (not the weak ones, W and V: those are meant to be shared)
names() { "$NM" -g --defined-only -P "$1" | awk 'NF > 1 && $2 !~ /^[WVwv]$/ {print $1}' | sort -u; }
names "$LIB" > "$t/lib"
names "$OTHER" > "$t/other"
[[ -s "$t/lib" && -s "$t/other" ]]
comm -12 "$t/lib" "$t/other" | awk -v p="$PREFIX" '{print $1, p $1}' > "$t/map"
if [[ -s "$t/map" ]]; then
    "$OBJCOPY" --redefine-syms="$t/map" "$LIB" "$t/new.a"
    mv "$t/new.a" "$LIB"
fi
echo "$(basename "$LIB"): $(wc -l < "$t/map") names of its own"
