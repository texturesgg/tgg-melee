#!/usr/bin/env bash
# script-reads.sh OUT [SLP...]: the curated layer's golden dump made through a script against the
# one made from C, on each replay (default: the golden set). Both are written in the same run: the
# port's TGG_REPLAY_READS_FULL and mods/tests/scripts/test.reads logging every fighter read at
# tick_end, which runs just before the dump. script-reads.py compares them; they must be the same.
set -u
OUT=${1:?usage: script-reads.sh OUT [SLP...]}; shift
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
harness_init
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
[ $# -gt 0 ] || set -- $(grep -v "^#" "$HERE/golden.txt" | grep . | sed "s|^|$CORPUS/|")
harness_check_mods "" "$@"
harness_pack
rc=0
for slp in "$@"; do
  name=$(basename "$slp" .slp)
  SUMS=1 KEEP=1 harness_replay "$OUT" "$slp" "$TREE/mods/tests/scripts/test.reads" "TGG_REPLAY_READS_FULL=1"
  python3 -I "$HERE/script-reads.py" "$OUT/reads/$name.reads" "$OUT/logs/$name.log" | sed "s/^/  /" || rc=1
done
exit $rc
