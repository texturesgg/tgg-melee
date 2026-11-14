#!/usr/bin/env bash
# run.sh [-j N] OUT FIRST LAST [MODS_PER_RUN]: the bindings fuzz. For each seed FIRST..LAST,
# gen.py makes MODS_PER_RUN (default 4) hostile script mods, and the port built with
# TGG_SANITIZE=ON (build-asan/, EXE to override) plays one golden replay with them off-screen,
# the replay picked by the seed, played to the end however far the mods take it from the
# console's. A run fails on any sanitizer report, a crash (no replay result)
# or a mod the lister refused (the generator's bug: it tests nothing). Failed runs keep their
# mods and log in OUT/fail/<seed>; one line per run, a summary at the end, exit 1 on any failure.
# Run it in the worktree's dev shell; TREE, ISO, TGG_CORPUS as tools/replay-harness/lib.sh.
set -u
J=8
[ "${1:-}" = -j ] && { J=$2; shift 2; }
OUT=${1:?usage: run.sh [-j N] OUT FIRST LAST [MODS_PER_RUN]}
FIRST=${2:?}; LAST=${3:?}; PER=${4:-4}
FUZZ=$(cd "$(dirname "$0")" && pwd)
export EXE=${EXE:-$FUZZ/../../build-asan/tgg-melee}
# Exit-time leaks are not findings here
export ASAN_OPTIONS=detect_leaks=0
source "$FUZZ/../replay-harness/lib.sh"
harness_init
harness_pack >/dev/null
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
mapfile -t REPLAYS < <(golden_replays 2>/dev/null)
export OUT PER FUZZ
export -f harness_replay
export REPLAYS_LIST=$(printf '%s\n' "${REPLAYS[@]}")

one() {
  local seed=$1 dir=$OUT/runs/$1 slp mods m res why=""
  rm -rf "$dir"; mkdir -p "$dir/gen"
  mods=$(python3 -I "$FUZZ/gen.py" "$dir/gen" "$seed" "$PER" | sed "s|^|$dir/gen/|" | tr '\n' ' ')
  for m in $mods; do
    case $("${EXE%/tgg-melee}/mods/tgg-script" check "$m" 2>&1) in *refused*) why="refused by the lister";; esac
  done
  slp=$(printf '%s\n' "$REPLAYS_LIST" | sed -n "$(( seed % $(printf '%s\n' "$REPLAYS_LIST" | wc -l) + 1 ))p")
  res=$(NOSTOP=1 KEEP=1 TMO=900 harness_replay "$dir" "$slp" "$mods" \
    "ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1")
  local log=$dir/logs/$(basename "$slp" .slp).log
  if grep -aqE 'ERROR: AddressSanitizer|runtime error:|SUMMARY: (Address|Undefined)' "$log"; then
    why="sanitizer: $(grep -aEm1 'ERROR: AddressSanitizer|runtime error:' "$log" | cut -c1-160)"
  elif ! grep -aqE '^replay: [0-9]+ frames run' "$log"; then
    why="no replay result: $(tail -c 300 "$log" | tr '\n' ' ' | cut -c1-200)"
  fi
  if [ -n "$why" ]; then
    mkdir -p "$OUT/fail"; rm -rf "$OUT/fail/$seed"; mv "$dir" "$OUT/fail/$seed"
    echo "seed $seed FAIL $(basename "$slp" .slp): $why"
  else
    echo "seed $seed ok $(basename "$slp" .slp): $(grep -ac ' faulted in ' "$log") faults, $(echo "$res" | grep -oE '[0-9]+ frames run')"
    rm -rf "$dir"
  fi
}
export -f one
start=$(date +%s)
seq "$FIRST" "$LAST" | xargs -P "$J" -I{} bash -c 'one {}' | tee "$OUT/results.txt"
fails=$(grep -c ' FAIL ' "$OUT/results.txt")
echo "fuzz: seeds $FIRST..$LAST, $PER mods each, $fails failed, $(( $(date +%s) - start ))s"
[ "$fails" -eq 0 ]
