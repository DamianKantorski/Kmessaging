#!/bin/sh
# Random input to what reads a stranger's data (libFuzzer, with the address and
# undefined behaviour sanitizers):
#
#   tests/fuzz/run.sh [seconds for each, 60] [build folder, build/fuzz]
#
# What it finds is left in <build folder>/<name>.found/; give such a file to the
# program to see it again. What was interesting stays in <name>.corpus/.
set -eu
cd "$(dirname "$0")/../.."
seconds=${1:-60}
out=${2:-build/fuzz}
cmake -S tests -B "$out" -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DKMESSAGING_TESTS_FUZZ=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build "$out" --target fuzzers
out=$(cd "$out" && pwd)
# (the client's code is not there where Protobuf is too old)
pids=
for program in "$out"/fuzz_*; do
    [ -x "$program" ] && [ -f "$program" ] || continue
    name=$(basename "$program")
    mkdir -p "$out/$name.corpus" "$out/$name.found"
    seeds="tests/fuzz/seeds/${name#fuzz_}"
    [ -d "$seeds" ] || seeds=
    # (a second's work on one input is a fault of ours too)
    "$program" -max_total_time="$seconds" -timeout=10 -rss_limit_mb=3000 -max_len=20000 -print_final_stats=1 \
        -artifact_prefix="$out/$name.found/" "$out/$name.corpus" $seeds >"$out/$name.log" 2>&1 &
    pids="$pids $!:$name"
done
bad=0
for p in $pids; do
    if wait "${p%%:*}"; then
        echo "ok    ${p#*:}: $(sed -n 's/^stat::number_of_executed_units: *//p' "$out/${p#*:}.log") inputs"
    else
        bad=1
        echo "FOUND ${p#*:}:"
        tail -n 40 "$out/${p#*:}.log"
    fi
done
exit $bad
