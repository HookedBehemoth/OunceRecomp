#!/usr/bin/env bash
# Replays one engine function from a state snapshot and checks its port on the same memory:
#   hr/port/tests/replay.sh <function> <snapdir> [--call x0=..,x1=..] [--mutate <id>]
# (--mutate: the adapter plants mutation <id> (replay::mutate); the run passes when it is caught)
# 1. replay.py engine: the function under unicorn from the snapshot (work/handover/tools/snap_load.py) to its return;
#    the bytes it changed, the hooked callees' calls and the coverage of its range (hr/port/tests/replay/functions.py);
# 2. the host (replay/host.cpp + the function's adapter + the port's sources) maps the same snapshot at the guest
#    addresses, runs the port in place on it and writes the pages it wrote;
# 3. replay.py compare: every byte either side changed, bitwise, both ways; the differences by address and field;
# 4. one line in results.tsv (seed "snap:<run>/<name>_<n>"). Temporary files under work/port-tests-tmp/replay/<function>/,
#    removed on a pass.
# Each run is in the foreground under the shared lock with a 12 GiB cap (the base snapshot is mapped lazily from disk).
# Exit status: 0 pass, 1 differ, 2 error.
set -u -o pipefail

# (the checkout this script is in: the main tree or a worktree under work/wt/)
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
cd "$ROOT" || exit 2
fn=${1:?usage: replay.sh <function> <snapdir> [--call x0=..,x1=..]}
snap=${2:?usage: replay.sh <function> <snapdir> [--call x0=..,x1=..]}
shift 2
call=()
seed_extra=""
mutation=""
while [ $# -gt 0 ]; do
    case $1 in
        --call) call=(--call "$2"); seed_extra="$seed_extra+call"; shift 2 ;;
        --mutate) mutation=$2; seed_extra="$seed_extra+mutate:$2"; shift 2 ;;
        *) echo "replay.sh: unknown argument $1" >&2; exit 2 ;;
    esac
done
RESULTS=hr/port/tests/results.tsv
LOCK=(flock "$ROOT/work/test.lock" systemd-run --user --scope -q -p MemoryMax=12G)
PY=work/venv/bin/python

dir=work/port-tests-tmp/replay/$fn
mkdir -p "$dir"
read -r adapter sources < <($PY -I -c "
import sys; sys.dont_write_bytecode = True; sys.path.insert(0, 'hr/port/tests/replay'); from functions import FUNCTIONS as F
f = F.get(sys.argv[1]); print(f['adapter'] or 'none', ' '.join(f['sources'])) if f else print('-')" "$fn")
if [ "$adapter" = "-" ]; then echo "replay.sh: $fn is not in hr/port/tests/replay/functions.py" >&2; exit 2; fi
if [ "$adapter" = "none" ]; then   # (no port entry yet: the engine side only, nothing compared or recorded)
    if ! "${LOCK[@]}" $PY -I hr/port/tests/replay/replay.py engine "$fn" "$snap" "$dir" "${call[@]}" >"$dir/engine.log" 2>&1; then
        echo "replay.sh: $fn: the engine replay failed (log kept: $dir/engine.log)" >&2
        tail -5 "$dir/engine.log" >&2
        exit 2
    fi
    cat "$dir/engine.log"
    rm "$dir/regs.bin" "$dir/calls.bin" "$dir/engine.bin" "$dir/written.bin" "$dir/engine.txt" "$dir/engine.log"
    rmdir "$dir"
    echo "replay.sh: $fn: no adapter (functions.py): the engine side only, not compared"
    exit 2
fi

# shellcheck disable=SC2086
if ! g++ -std=c++20 -O2 -Wno-invalid-offsetof -ffp-contract=off -fno-fast-math -ffunction-sections -fdata-sections -fuse-ld=lld \
        -Wl,--gc-sections -Ihr -Ihr/port hr/port/tests/replay/host.cpp "hr/port/tests/replay/$adapter" $sources \
        -o "$dir/host"; then
    echo "replay.sh: $fn: host build failed" >&2
    exit 2
fi

if ! "${LOCK[@]}" $PY -I hr/port/tests/replay/replay.py engine "$fn" "$snap" "$dir" "${call[@]}" >"$dir/engine.log" 2>&1; then
    echo "replay.sh: $fn: the engine replay failed (log kept: $dir/engine.log)" >&2
    tail -5 "$dir/engine.log" >&2
    exit 2
fi
cat "$dir/engine.log"
REPLAY_MUTATE=$mutation "${LOCK[@]}" "$dir/host" "$snap" "$dir" >"$dir/host.txt" 2>&1
hstatus=$?
tail -3 "$dir/host.txt"
if [ $hstatus -ne 0 ]; then echo "replay.sh: $fn: the host failed ($hstatus; kept $dir)" >&2; exit 2; fi
if ! "${LOCK[@]}" $PY -I hr/port/tests/replay/replay.py compare "$fn" "$snap" "$dir" >"$dir/compare.txt" 2>&1; then
    echo "replay.sh: $fn: the compare failed (kept $dir)" >&2
    tail -5 "$dir/compare.txt" >&2
    exit 2
fi
grep -v "^summary" "$dir/compare.txt"

read -r _ ncompared ndiffer < <(grep "^summary" "$dir/compare.txt")
coverage=$(grep -oE '^coverage: [0-9]+ / [0-9]+' "$dir/engine.log" | sed 's/^coverage: //; s/ //g')
run=$(basename "$(dirname "$(dirname "$(realpath "$snap")")")")
seed="snap:$run/$(basename "$(realpath "$snap")")$seed_extra"
[ -f "$RESULTS" ] || printf 'date\ttest\tseed\tcases\tdiffer\treached/total\tcaught/planted\n' >"$RESULTS"
caught="-"
[ -n "$mutation" ] && caught=$([ "$ndiffer" != 0 ] && echo 1/1 || echo 0/1)
printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$(date +%F)" "$fn" "$seed" "$ncompared" "$ndiffer" "${coverage:--}" "$caught" >>"$RESULTS"

if [ "$ndiffer" = 0 ] || [ -n "$mutation" ]; then
    rm "$dir/host" "$dir/regs.bin" "$dir/calls.bin" "$dir/engine.bin" "$dir/written.bin" "$dir/engine.txt" \
        "$dir/engine.log" "$dir/host.bin" "$dir/host.txt" "$dir/compare.txt"
    rmdir "$dir"
    if [ -n "$mutation" ]; then
        echo "replay.sh: $fn $seed: the mutation is $([ "$ndiffer" != 0 ] && echo "caught ($ndiffer differ)" || echo "NOT caught")"
        [ "$ndiffer" != 0 ]; exit $?
    fi
    echo "replay.sh: $fn $seed: pass ($ncompared bytes compared, 0 differ)"
    exit 0
fi
echo "replay.sh: $fn $seed: FAIL ($ndiffer differ; kept $dir)"
exit 1
