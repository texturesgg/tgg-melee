#!/usr/bin/env bash
# golden.sh [-j N] OUT: the golden set (golden.txt, less golden-skip.txt) on TREE's port, vanilla and then with every
# player swapped to a null clone (null-clones/), each replay's result compared with
# golden-baseline.txt. Prints the replays whose result changed and one summary line per run;
# exits 1 if any changed.
#   TREE    the tgg-melee tree with a built port (default: this one)
#   MODS    the rule mods, built against TREE's SDK (default ~/dev/texturesgg/mods)
#   TGG_CORPUS  the replay corpus, kept out of git (default ~/dev/texturesgg/slp-corpus)
#   ONLY    vanilla or clones, to run just one
set -u
J=4
[ "${1:-}" = -j ] && { J=$2; shift 2; }
OUT=${1:?usage: golden.sh [-j N] OUT}
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "${TREE:-$HERE/../..}" && pwd)
MODS=${MODS:-$HOME/dev/texturesgg/mods}
CORPUS=${TGG_CORPUS:-$HOME/dev/texturesgg/slp-corpus}
mkdir -p "$OUT"
# golden-skip.txt: replays left out until their cause is fixed, each with its reason
mapfile -t replays < <(grep -v '^#' "$HERE/golden.txt" |
  grep -vxF -f <(grep -v '^#' "$HERE/golden-skip.txt" | awk '{ print $1 }') | sed "s|^|$CORPUS/|")
while read -r path why; do
  echo "golden: skipping $(basename "$path" .slp): $why"
done < <(grep -v '^#' "$HERE/golden-skip.txt")

status=0
run() { local name=$1; shift
  local out=$OUT/$name start=$(date +%s)
  (cd "$TREE" && env TREE="$TREE" MODS="$MODS" "$@" direnv exec . "$HERE/sweep.sh" -j "$J" -o "$out" "${replays[@]}") \
    > "$out.log" 2>&1
  local rc=$?
  if [ $rc != 0 ] || [ ! -s "$out/results.txt" ]; then
    grep -v '^warning: Git tree' "$out.log" | tail -20 | sed 's/^/  /'
    echo "golden $name: the sweep failed (exit $rc), so nothing was compared"
    status=1
    return
  fi
  # Every replay has a result line that reads as one: a missing or garbled result fails like a
  # changed one
  local missing="" r
  for r in "${replays[@]}"; do
    grep -qE "^$(basename "$r" .slp)\s+stage [0-9]+, [0-9]+ frames\s+[0-9]+s ([0-9]+ frames run, [0-9]+ differ|no result \(exit [0-9]+\))" \
      "$out/results.txt" || missing="$missing $(basename "$r" .slp)"
  done
  if [ -n "$missing" ]; then
    echo "golden $name: FAILED, no result for$missing"
    status=1
  fi
  # Each replay's frames run and frames that differ, against the baseline's
  local changed
  changed=$(sed -E 's/^(\S+)\s+stage [0-9]+, [0-9]+ frames\s+[0-9]+s (([0-9]+ frames run, [0-9]+ differ)|no result \(exit [0-9]+\)).*/\1 \2/' \
              "$out/results.txt" | diff <(grep -v '^#' "$HERE/golden-baseline.txt") - | grep '^>' | sed 's/^> /  /')
  local n
  n=$(grep -c . <<< "$changed")
  [ -z "$changed" ] && n=0
  [ "$n" = 0 ] || { echo "$changed"; status=1; }
  echo "golden $name: $n of ${#replays[@]} replays changed from the baseline ($(( $(date +%s) - start ))s)"
}
# The gate's synctest and rollback test use the vanilla run's pack; gate.sh deletes it
[ "${ONLY:-vanilla}" = vanilla ] && run vanilla KEEP_PACK=1
[ "${ONLY:-clones}" = clones ] && run clones ALWAYS="$HERE/null-clones/test.null-clones" EXTRA="TGG_CLONE_SWAP=012345"
exit $status
