#!/usr/bin/env bash
# sweep.sh [-j N] [-o OUT] [-s] <file.slp>...: check Slippi replays against the port, N at a time
# (default 16), the longest first. -s adds the smoke set (smoke.txt): one replay per character plus
# each legal stage.
#
# Environment: TREE, EXE, MODS, ISO, NICE and TGG_HARNESS_CACHE as lib.sh, and
#   EXTRA   more env for the game, e.g. "TGG_REPLAY_FREE_RNG=1"
#   ALWAYS  mod folders every replay gets besides its rule mods (the registries' null clones)
# Each replay runs headless with the Slippi-rule mods its console ran (rules.py, from the replay's
# code list, UCF included: ucf is tgg.ucf 0.84, ucf-legacy the 0.8 that Slippi 3.9 to 3.16 ran).
# Before any replay runs, every rule mod the replays need must be there and built for this port's
# game layout; otherwise the sweep stops with exit 3 and says what to run. Writes OUT/results.txt
# (one line per replay, sorted) and OUT/logs/<name>.log. A replay that matches on every frame
# leaves only its result line. Run it inside the worktree's dev shell (direnv exec .).
set -u
. "$(cd "$(dirname "$0")" && pwd)/lib.sh"
J=16
SMOKE=0
OUT=$PWD/sweep-out
while getopts "j:o:s" opt; do
  case $opt in j) J=$OPTARG ;; o) OUT=$OPTARG ;; s) SMOKE=1 ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
harness_init
mkdir -p "$OUT/logs"
OUT=$(cd "$OUT" && pwd)
mapfile -t list < <({ printf "%s\n" "$@"; [ "$SMOKE" = 1 ] && grep -v "^#" "$HERE/smoke.txt" | sed "s|^|$CORPUS/|"; } |
  awk -F/ 'NF && !seen[$NF]++')
[ ${#list[@]} -gt 0 ] || { echo "sweep: no replays given" >&2; exit 2; }
harness_check_mods "" "${list[@]}"
harness_pack >&2
sweep_job() { harness_replay "$OUT" "$1" "${ALWAYS:-}" "${EXTRA:-}"; }
export -f sweep_job
export OUT ALWAYS EXTRA
for slp in "${list[@]}"; do echo "$(stat -c %s "$slp" 2>/dev/null || echo 0) sweep_job $slp"; done > "$OUT/jobs"
harness_pool "$J" "$OUT/jobs" > "$OUT/results.unsorted"
sort "$OUT/results.unsorted" > "$OUT/results.txt"
rm -f "$OUT/results.unsorted"
cat "$OUT/results.txt"
matched=$(grep -c " 0 differ" "$OUT/results.txt"); echo "$matched of $(wc -l < "$OUT/results.txt") replays match on every frame"
# The run's scratch: what's left is the failures' logs and homes, and results.txt
rm -rf "$OUT/mods"
