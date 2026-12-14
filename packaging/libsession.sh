#!/usr/bin/env bash
# libsession-util for Session, as Kmessaging builds it in: the commit of its
# dev branch below, with its submodules and our patches
# (packaging/libsession/*.patch).
#
#   packaging/libsession.sh <folder>
#
# Fetches into <folder> (made if missing), or brings a folder fetched before
# to the commit. CMake runs it by itself when KMESSAGING_LIBSESSION_SOURCE is
# not given; the package builds keep the folder in their cache.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# libsession's dev branch (the repository was libsession-util until it was
# renamed): the conversation-level client
# (session::client::Client) is not in a release yet
COMMIT=049be2908b942d538ac9351523a465ba6713f3c8
URL=https://github.com/session-foundation/libsession.git

DIR="${1:?usage: packaging/libsession.sh <folder>}"
mkdir -p "$DIR"
DIR="$(cd "$DIR" && pwd)"

if [[ ! -d "$DIR/.git" ]]; then
    git init -q "$DIR"
    git -C "$DIR" remote add origin "$URL"
fi
# a folder fetched before the rename still points at the old address
git -C "$DIR" remote set-url origin "$URL"
if [[ "$(git -C "$DIR" rev-parse -q --verify HEAD 2>/dev/null || true)" != "$COMMIT" ]]; then
    echo "libsession-util: fetching $COMMIT" >&2
    git -C "$DIR" fetch -q --depth 1 origin "$COMMIT"
    git -C "$DIR" checkout -q --force FETCH_HEAD
    rm -f "$DIR/.kmessaging-patched"
fi
git -C "$DIR" submodule update -q --init --recursive --depth 1
# a fetch broken off half-way (Ctrl+C) leaves a submodule with its files
# deleted from the index and the tree: each back to its commit (on a whole
# one nothing is written, so nothing is compiled again), then the ones that
# brought back their own submodules
git -C "$DIR" submodule foreach --quiet --recursive 'git reset -q --hard HEAD'
git -C "$DIR" submodule update -q --init --recursive --depth 1

# the patches, once per checkout (and again when they change)
want="$COMMIT $(cat "$ROOT"/packaging/libsession/*.patch | sha256sum | cut -d' ' -f1)"
if [[ "$(cat "$DIR/.kmessaging-patched" 2>/dev/null || true)" != "$want" ]]; then
    git -C "$DIR" checkout -q --force HEAD -- .
    # and the files an earlier set of patches added: the same patches add them again
    git -C "$DIR" clean -fdq
    for p in "$ROOT"/packaging/libsession/*.patch; do
        git -C "$DIR" apply "$p"
    done
    echo "$want" > "$DIR/.kmessaging-patched"
    # protoc's code is made again at configure time
    rm -f "$DIR/proto/.kmessaging-protoc"
fi
echo "$DIR"
