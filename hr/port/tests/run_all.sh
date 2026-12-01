#!/usr/bin/env bash
# Runs every test in hr/port/tests/tests.tsv through run.sh, one after another (never in parallel), on the seeds
# given (1 2 3 by default): hr/port/tests/run_all.sh [seed...]. Prints a summary of the failures at the end.
set -u
cd "$(dirname "${BASH_SOURCE[0]}")/../../.." || exit 2
seeds=("$@")
[ ${#seeds[@]} -eq 0 ] && seeds=(1 2 3)
failed=()
for t in $(awk -F'\t' '!/^#/ && NF >= 4 {print $1}' hr/port/tests/tests.tsv); do
    for s in "${seeds[@]}"; do
        hr/port/tests/run.sh "$t" "$s" || failed+=("$t:$s")
    done
done
echo "run_all.sh: ${#failed[@]} failed: ${failed[*]:-none}"
[ ${#failed[@]} -eq 0 ]
