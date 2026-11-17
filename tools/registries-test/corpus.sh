#!/usr/bin/env bash
# corpus.sh OUT KIND SET: the full corpus (sweep.sh at -j 14) one way, compared per replay with
# corpus-results/. KIND is vanilla, null-clones (every player a null clone) or bystander (the
# proof mods loaded, vanilla content played; compared with vanilla). SET is older (the ranked
# corpus by character) or newer (fixtures, friends, friends2, and _rules: replays that only match
# with a rule mod). The bystander needs make.sh's mods in MADE (default
# /tmp/registries-test/mods). Run it in the dev shell.
set -uo pipefail
OUT=${1:?usage: corpus.sh OUT KIND SET}; KIND=${2:?}; SET=${3:?}
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$HERE/../.." && pwd)
C=${CORPUS:-$HOME/dev/texturesgg/slp-corpus}
MADE=${MADE:-/tmp/registries-test/mods}
case $SET in
  older) list=$(for d in "$C"/[A-Z]*/; do ls "$d"*.slp; done) ;;
  newer) list=$(find "$C/friends" "$C/friends2" "$C/_fixtures" "$C/_rules" -name '*.slp' | sort) ;;
  *) echo "corpus.sh: SET is older or newer" >&2; exit 2 ;;
esac
case $KIND in
  vanilla) always=; extra=; base=vanilla ;;
  null-clones) always=$TREE/tools/replay-harness/null-clones/test.null-clones; extra=TGG_CLONE_SWAP=012345; base=null-clones ;;
  bystander) always="$MADE/test.heavy-mario $MADE/test.heavy-mario-colors $MADE/test.pink-fd"; extra=; base=vanilla ;;
  *) echo "corpus.sh: KIND is vanilla, null-clones or bystander" >&2; exit 2 ;;
esac
rm -rf "$OUT"
TREE=$TREE ALWAYS="$always" EXTRA="$extra" "$TREE/tools/replay-harness/sweep.sh" -j ${JOBS:-14} -o "$OUT" $list \
  > "$OUT.log" 2>&1
echo "$KIND $SET: $(tail -n 1 "$OUT.log")"
# Each replay's whole result (frames run, frames that differ), as corpus-results/ keeps it
sed -E 's/^([^ ]+) .* ([0-9]+ frames run, [0-9]+ differ).*/\1 \2/; s/^([^ ]+) .*(no result.*)$/\1 \2/' \
  "$OUT/results.txt" | sed -E 's/\s+\[.*//' | sort > "$OUT/normalized.txt"
if diff "$HERE/corpus-results/$base-$SET.txt" "$OUT/normalized.txt" > "$OUT/changed.txt"; then
  echo "$KIND $SET: every replay as corpus-results/$base-$SET.txt"
else
  echo "$KIND $SET: $(grep -c '^>' "$OUT/changed.txt") replays changed from corpus-results/$base-$SET.txt ($OUT/changed.txt)"
  exit 1
fi
