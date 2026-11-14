#!/usr/bin/env bash
# draw-compare.sh OUT MOD_A MOD_B [SLP...]: whether two versions of a mod (a C mod's build and its
# script, say) draw the same, on each replay (default: the golden set). Each replay runs once with
# each mod folder, headless, with TGG_DRAW_TRACE; the traces (every draw call in hud_draw, floats
# exact, a shown frame at a time) must be byte-identical. SET= is passed as TGG_SET, and EXTRA= as
# more environment for both runs (EXTRA=TGG_ROLLBACK_TEST=7,guess runs both under the rollback test).
set -u
OUT=${1:?usage: draw-compare.sh OUT MOD_A MOD_B [SLP...]}; A=${2:?}; B=${3:?}; shift 3
source "$(dirname "${BASH_SOURCE[0]}")/lib.sh"
harness_init
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
A=$(cd "$A" && pwd); B=$(cd "$B" && pwd)
[ $# -gt 0 ] || set -- $(grep -v "^#" "$HERE/golden.txt" | grep . | sed "s|^|$CORPUS/|")
harness_check_mods "" "$@"
harness_pack
rc=0
for slp in "$@"; do
  name=$(basename "$slp" .slp)
  for side in a b; do
    mod=$A; [ $side = b ] && mod=$B
    mkdir -p "$OUT/$side"
    harness_replay "$OUT/$side" "$slp" "$mod" "TGG_DRAW_TRACE=$OUT/$side/$name.draw ${SET:+TGG_SET=$SET} ${EXTRA:-}" \
      > "$OUT/$side/$name.result"
  done
  frames=$(grep -c '^--$' "$OUT/a/$name.draw" 2>/dev/null)
  calls=$(grep -vc '^--$' "$OUT/a/$name.draw" 2>/dev/null)
  if [ ! -s "$OUT/a/$name.draw" ] || [ ! -s "$OUT/b/$name.draw" ]; then
    printf '%-28s no trace (%s | %s)\n' "$name" "$(cut -c30-110 "$OUT/a/$name.result")" "$(cut -c30-110 "$OUT/b/$name.result")"
    rc=1
  elif cmp -s "$OUT/a/$name.draw" "$OUT/b/$name.draw"; then
    printf '%-28s the same: %s shown frames, %s draw calls\n' "$name" "$frames" "$calls"
  elif cmp -s <(grep -v '^--$' "$OUT/a/$name.draw") <(grep -v '^--$' "$OUT/b/$name.draw"); then
    # Shown frames without a draw call can vary between runs (loading isn't frame-locked)
    printf '%-28s the same calls: %s draw calls, shown frames %s | %s\n' "$name" "$calls" "$frames" \
      "$(grep -c '^--$' "$OUT/b/$name.draw")"
  else
    first=$(cmp "$OUT/a/$name.draw" "$OUT/b/$name.draw" | sed -nE 's/.* line ([0-9]+).*/\1/p')
    printf '%-28s differ from line %s: %s | %s\n' "$name" "$first" \
      "$(sed -n "${first}p" "$OUT/a/$name.draw" | cut -c1-80)" "$(sed -n "${first}p" "$OUT/b/$name.draw" | cut -c1-80)"
    rc=1
  fi
done
exit $rc
