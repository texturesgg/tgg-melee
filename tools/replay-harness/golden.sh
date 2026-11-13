#!/usr/bin/env bash
# golden.sh [-j N] OUT: the golden set (golden.txt, less golden-skip.txt) on TREE's port, vanilla
# and with every player swapped to a null clone (null-clones/), as one pool of runs, the longest
# first. Each replay's result is compared with golden-baseline.txt. Prints the replays whose result
# changed and one summary line per run, then the per-frame state sums against the last good
# build's and the clones' against vanilla (lib.sh's golden_sums); exits 1 if anything changed or has
# no result.
# TREE, MODS, TGG_CORPUS and the rest as lib.sh. Run it in the worktree's dev shell.
set -u
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"
J=16
[ "${1:-}" = -j ] && { J=$2; shift 2; }
OUT=${1:?usage: golden.sh [-j N] OUT}
harness_init
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
mapfile -t replays < <(golden_replays)
harness_check_mods "" "${replays[@]}"
harness_pack
start=$(date +%s)
golden_jobs "$OUT" 2> /dev/null > "$OUT/jobs"
harness_pool "$J" "$OUT/jobs"
status=0
for run in vanilla clones; do
  golden_compare "$OUT" "$run" || status=1
done
golden_sums "$OUT" || status=1
echo "golden: $(( $(date +%s) - start ))s at -j $J, load $(cut -d' ' -f1-3 /proc/loadavg)"
exit $status
