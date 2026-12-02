#!/usr/bin/env bash
# One-command check for a checkout (main tree or a worktree under work/wt/), with a few lines of output:
#   hr/port/tests/check.sh [-s "1 2 3"] [--changed] [--no-build] [test | test@libs ...]
# 1. the libs suite (meson test --suite libs) and the hookshot_hrhost build, in the checkout's build/zoo (or build/);
# 2. the hosts of the named tests (test = the port variant, test@libs = the libs variant), in one build (build.py);
# 3. each test for each seed through run.sh (which takes the emulation slots and the case cache), at most TEST_RUNS
#    (default: half the processors) runs at once; --changed adds every test whose directory differs
#    from renderer-rewrite (committed or not), in each variant that has a row.
# Prints one line per step and per test run; for a failure, the first error lines or the kept log paths.
# Exit status: 0 when everything passed, 1 otherwise.
set -u -o pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
cd "$ROOT" || exit 1
seeds="1 2 3"; build=1; changed=0; tests=()
while [ $# -gt 0 ]; do
    case $1 in
        -s) seeds=$2; shift 2 ;;
        --changed) changed=1; shift ;;
        --no-build) build=0; shift ;;
        *) tests+=("$1"); shift ;;
    esac
done
if [ "$changed" = 1 ]; then
    for t in $( { git diff --name-only renderer-rewrite...HEAD; git diff --name-only HEAD; git ls-files -o --exclude-standard; } \
                | sed -n 's|^hr/port/tests/\([^/]*\)/.*|\1|p' | sort -u); do
        awk -F'\t' -v t="$t" '$1 == t {f=1} END {exit !f}' hr/port/tests/tests.tsv && tests+=("$t")
        awk -F'\t' -v t="$t" '$1 == t {f=1} END {exit !f}' hr/port/tests/tests_libs.tsv && tests+=("$t@libs")
    done
fi
B=build/zoo; [ -d "$B" ] || B=build
status=0
if [ "$build" = 1 ]; then
    out=$(meson test -C "$B" --suite libs 2>&1)
    if grep -qE '^Fail:\s+0' <<<"$out" && ! grep -q 'error:' <<<"$out"; then
        echo "libs: $(grep -E '^Ok:' <<<"$out" | tr -s ' ') pass"
    else
        status=1; echo "libs: FAIL"
        grep -E 'error:|FAIL|^Fail:' <<<"$out" | head -15
    fi
    out=$(meson compile -C "$B" hookshot_hrhost 2>&1)
    if [ $? -eq 0 ]; then echo "hrhost: builds"
    else status=1; echo "hrhost: FAIL"; grep -E 'error|undefined' <<<"$out" | head -10; fi
fi
# Every table row must name a host that exists (a retired port drops its row with its host.cpp)
for pair in "tests.tsv host.cpp" "tests_libs.tsv host_libs.cpp"; do
    set -- $pair
    for t in $(grep -v '^#' "hr/port/tests/$1" | cut -f1 | grep -v '^$'); do
        [ -f "hr/port/tests/$t/$2" ] || { status=1; echo "tables: $1 row '$t' has no hr/port/tests/$t/$2"; }
    done
done
[ ${#tests[@]} -eq 0 ] && exit $status
mkdir -p work/port-tests-tmp
tmp=$(mktemp -d work/port-tests-tmp/check.XXXXXX) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/hosts"
if ! hr/port/tests/build.py "$tmp/hosts" "${tests[@]}" >"$tmp/build.log" 2>&1; then
    status=1; echo "hosts: FAIL"
    grep -E 'error|undefined|build.py:|multiple definition|duplicate' "$tmp/build.log" | head -15
fi
runs=${TEST_RUNS:-$(( ($(nproc) + 1) / 2 ))}
i=0
for t in "${tests[@]}"; do
    name=${t%@libs}; libs=0; [ "$name" != "$t" ] && libs=1
    for s in $seeds; do
        i=$((i + 1))
        while [ "$(jobs -rp | wc -l)" -ge "$runs" ]; do wait -n; done
        ( TEST_HOSTS=$tmp/hosts LIBS=$libs hr/port/tests/run.sh "$name" "$s" >"$tmp/$i.out" 2>&1; echo $? >"$tmp/$i.rc"; echo "$t $s" >"$tmp/$i.name" ) &
    done
done
wait
for ((k = 1; k <= i; k++)); do
    rc=$(cat "$tmp/$k.rc"); last=$(grep -E '^run.sh: .*(pass|FAIL|failed|not in)' "$tmp/$k.out" | tail -1)
    [ "$rc" = 0 ] || status=1
    echo "${last:-$(cat "$tmp/$k.name"): exit $rc: $(tail -3 "$tmp/$k.out" | tr '\n' ' ')}"
done
exit $status
