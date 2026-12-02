#!/usr/bin/env bash
# Runs one differential test: hr/port/tests/run.sh <test> [seed]   (repository root or anywhere; seed 1 by default)
# 1. builds the test's host.cpp with the sources from tests.tsv into work/port-tests-tmp/<test>/host;
# 2. runs the emulation (emu.py, with the arguments from tests.tsv) in one of TEST_SLOTS (default 6) machine-wide slots,
#    or takes its case files from the cache (work/port-tests-cache/ of the main checkout, shared by the worktrees),
#    keyed by the test's *.py (and arena.py where it is imported), the emu arguments, the seed and the game image; then the host, without a slot (each
#    under a 4 GiB memory cap). An emulation is one core and well under 100 MiB, so several run at once;
#    PORT_TESTS_NO_CACHE=1 forces a fresh emulation;
# 3. appends one line to hr/port/tests/results.tsv: date, test, seed, cases, differ, reached / total, caught / planted;
# 4. deletes the case files on a pass (by name); keeps them on a failure.
# The coverage and mutation columns come from lines "coverage: <reached> / <total>" and "mutations: <caught> /
# <planted>" that a test's emu.py or host prints; "-" when it prints none. Exit status: 0 pass, 1 differ, 2 error.
set -u -o pipefail

# (the checkout this script is in: the main tree or a worktree under work/wt/)
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
cd "$ROOT" || exit 2
test_name=${1:?usage: run.sh <test> [seed]}
seed=${2:-1}
TABLE=hr/port/tests/tests.tsv
# LIBS=1: the libs/ variant of the test: its row in tests_libs.tsv, host_libs.cpp built with -Ilibs/include, results
# recorded as <test>@libs (the engine side, emu.py, is the same)
variant=""
host_src=host.cpp
extra_inc=()
if [ "${LIBS:-0}" = 1 ]; then
    TABLE=hr/port/tests/tests_libs.tsv
    variant=@libs
    host_src=host_libs.cpp
    extra_inc=(-Ilibs/include)
fi
RESULTS=hr/port/tests/results.tsv
CAP=(systemd-run --user --scope -q -p MemoryMax=4G)
# (the main checkout: its work/ holds the slot locks and the case cache for every worktree)
MAIN=$(dirname "$(git -C "$ROOT" rev-parse --path-format=absolute --git-common-dir)")
SLOTS=${TEST_SLOTS:-6}
CACHE=$MAIN/work/port-tests-cache

# Takes a free slot (work/test.slot.<i>, held through file descriptor slot_fd until the script exits or closes it)
take_slot() {
    while :; do
        for ((i = 0; i < SLOTS; i++)); do
            exec {slot_fd}>"$MAIN/work/test.slot.$i"
            if flock -n "$slot_fd"; then return 0; fi
            exec {slot_fd}>&-
        done
        sleep 2
    done
}

line=$(awk -F'\t' -v t="$test_name" '$1 == t' "$TABLE")
if [ -z "$line" ]; then echo "run.sh: $test_name is not in $TABLE" >&2; exit 2; fi
IFS=$'\t' read -r _ emu_args host_args sources <<<"$line"

dir=work/port-tests-tmp/$test_name$variant
mkdir -p "$dir"
cases=$dir/cases_s$seed.bin
cases2=$dir/cases2_s$seed.bin
emu_log=$dir/emu_s$seed.log
host_log=$dir/host_s$seed.log
host=$dir/host.$$   # (one per run: parallel seeds of a test must not share a binary)
trap 'rm -f "$host"' EXIT

sub() { local s=${1//\{seed\}/$seed}; s=${s//\{cases2\}/$cases2}; echo "${s//\{cases\}/$cases}"; }

# shellcheck disable=SC2086  # the source list may hold globs
src=()
[ "$sources" != "-" ] && src=($sources)
if ! g++ -std=c++20 -O2 -Wno-invalid-offsetof -ffp-contract=off -fno-fast-math -ffunction-sections -fdata-sections -fuse-ld=lld \
        -Wl,--gc-sections -Ihr "${extra_inc[@]}" "hr/port/tests/$test_name/$host_src" "${src[@]}" -o "$host"; then
    echo "run.sh: $test_name: host build failed" >&2
    exit 2
fi

read -r -a eargs <<<"$(sub "$emu_args")"
read -r -a hargs <<<"$(sub "$host_args")"
# The cache key: everything the emulation's output depends on (the case paths themselves excluded)
key=$( { printf '%s\n%s\n%s\n' "$test_name" "$emu_args" "$seed"
         cat "hr/port/tests/$test_name"/*.py
         if grep -qs '^from arena import' "hr/port/tests/$test_name"/*.py; then cat hr/port/tests/arena.py; fi
         stat -L -c '%s %Y' work/re/oot/export/image.bin; } | sha256sum | cut -c1-32)
entry=$CACHE/$test_name/$key
if [ "${PORT_TESTS_NO_CACHE:-0}" != 1 ] && [ -f "$entry/done" ]; then
    cp "$entry/cases.bin" "$cases"
    [ -f "$entry/cases2.bin" ] && cp "$entry/cases2.bin" "$cases2"
    cp "$entry/emu.log" "$emu_log"
    echo "run.sh: $test_name seed $seed: cases from the cache ($entry)"
else
    take_slot
    if ! "${CAP[@]}" work/venv/bin/python -I "hr/port/tests/$test_name/emu.py" "$cases" "${eargs[@]}" 2>"$emu_log"; then
        echo "run.sh: $test_name seed $seed: emu.py failed (log kept: $emu_log)" >&2
        tail -5 "$emu_log" >&2
        exit 2
    fi
    exec {slot_fd}>&-
    tmp=$CACHE/$test_name/.tmp.$$
    mkdir -p "$tmp"
    cp "$cases" "$tmp/cases.bin"
    [ -f "$cases2" ] && cp "$cases2" "$tmp/cases2.bin"
    cp "$emu_log" "$tmp/emu.log"
    touch "$tmp/done"
    rm -rf "$entry"
    mv "$tmp" "$entry" 2>/dev/null || rm -rf "$tmp"
fi
"${CAP[@]}" "$host" "${hargs[@]}" >"$host_log" 2>&1
status=$?
grep -v "^case " "$host_log" | tail -12
grep -hE "^(coverage|unreached|mutations):" "$emu_log" | cut -c1-400

# The summary columns from the host's lines with "differ": "<n> [<word>] cases" and "<n> [<word> [<word>]] differ"
read -r ncases ndiffer <<<"$(python3 -I - "$host_log" <<'EOF'
import re, sys
text = [l for l in open(sys.argv[1], errors='replace') if not l.startswith('case ')]
c = d = 0
for l in text:
    if 'differ' not in l: continue          # a summary line, not a statistics line ("visible: ... 80000 cases")
    c += sum(int(x) for x in re.findall(r'(\d+) (?:[A-Za-z_0-9]+ )?cases\b', l))
    d += sum(int(x) for x in re.findall(r'(\d+) (?:[A-Za-z_0-9]+ ){0,2}differ\b', l))
    d += sum(int(x) for x in re.findall(r'(\d+) view and \d+ rect differ\b', l))
print(c or '-', d)
EOF
)"
coverage=$(grep -ohE '^coverage: [0-9]+ / [0-9]+' "$emu_log" "$host_log" | tail -1 | sed 's/^coverage: //; s/ //g')
mutations=$(grep -ohE '^mutations: [0-9]+ / [0-9]+' "$emu_log" "$host_log" | tail -1 | sed 's/^mutations: //; s/ //g')
if [ "$status" -ne 0 ] && [ "$ndiffer" = 0 ]; then ndiffer="fail"; fi
[ -f "$RESULTS" ] || printf 'date\ttest\tseed\tcases\tdiffer\treached/total\tcaught/planted\n' >"$RESULTS"
printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$(date +%F)" "$test_name$variant" "$seed" "$ncases" "$ndiffer" "${coverage:--}" \
    "${mutations:--}" >>"$RESULTS"

if [ "$status" -eq 0 ]; then
    rm "$cases"
    [ -e "$cases2" ] && rm "$cases2"
    rm "$emu_log"
    rm "$host_log"
    echo "run.sh: $test_name$variant seed $seed: pass ($ncases cases, 0 differ)"
    exit 0
fi
echo "run.sh: $test_name$variant seed $seed: FAIL ($ndiffer differ; kept $cases, $emu_log, $host_log)"
exit 1
