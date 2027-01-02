#!/bin/sh
# What the tests go through: lines and branches, by clang's own coverage for
# the C++ and Go's for the bridge.
#
#   tests/coverage.sh [build folder, build/coverage]
#
# A number says where no test looks, not that the rest is right: read the list
# for what matters (messages, sync, migrations, security), not for the total.
# The pages are in <build folder>/html and bridge.html.
set -eu
cd "$(dirname "$0")/.."
out=${1:-build/coverage}
cmake -S tests -B "$out" -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DKMESSAGING_TESTS_COVERAGE=ON >/dev/null
cmake --build "$out"
out=$(cd "$out" && pwd)
rm -rf "$out/raw" && mkdir -p "$out/raw"
LLVM_PROFILE_FILE="$out/raw/%p-%m.profraw" ctest --test-dir "$out" --output-on-failure -j"$(nproc)" >"$out/ctest.log" || { cat "$out/ctest.log"; exit 1; }
llvm-profdata merge -sparse "$out"/raw/*.profraw -o "$out/all.profdata"
objects=
for t in "$out"/tst_*; do
    [ -x "$t" ] && [ -f "$t" ] && objects="$objects -object $t"
done
set -- $objects
shift
first=$1
shift
llvm-cov report "$first" "$@" -instr-profile="$out/all.profdata" --show-branch-summary --show-region-summary=false "$PWD/src" >"$out/app.txt"
llvm-cov show "$first" "$@" -instr-profile="$out/all.profdata" --show-branches=count -format=html -output-dir="$out/html" "$PWD/src" >/dev/null
cat "$out/app.txt"
if command -v go >/dev/null; then
    (cd bridged && go test -coverpkg=./internal/... -coverprofile="$out/bridge.out" ./... >"$out/go.log" 2>&1) || { tail -n 40 "$out/go.log"; exit 1; }
    (cd bridged && go tool cover -html="$out/bridge.out" -o "$out/bridge.html" && go tool cover -func="$out/bridge.out") >"$out/bridge.txt"
    # by file, the least covered first
    awk -F'[: ,]' 'NR > 1 { f = $1; sub(".*/internal/", "", f); k = f " " $2 " " $3; n[k] = $(NF-1); file[k] = f; if ($NF > 0) hit[k] = 1 }
        END { for (k in n) { all[file[k]] += n[k]; if (k in hit) got[file[k]] += n[k] }
              for (f in all) printf "%6.1f%%  %5d  %s\n", 100 * got[f] / all[f], all[f], f }' "$out/bridge.out" | sort -n
    tail -n 1 "$out/bridge.txt"
fi
