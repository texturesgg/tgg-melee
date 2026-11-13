#!/usr/bin/env bash
# gate.sh [-j N] OUT: the per-step gate on TREE (registries-plan.md, "The golden set"): the
# console build, ctest, the golden set vanilla and with null clones (golden.sh), and with null
# clones one synctest (Ice Climbers on Stadium) and one rollback test (Kirby and Link on Yoshi's
# Story). One line per check; exits 1 if any fails. TREE, MODS and TGG_CORPUS as golden.sh.
set -u
J=4
[ "${1:-}" = -j ] && { J=$2; shift 2; }
OUT=${1:?usage: gate.sh [-j N] OUT}
HERE=$(cd "$(dirname "$0")" && pwd)
export TREE=$(cd "${TREE:-$HERE/../..}" && pwd)
ISO=${ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
mkdir -p "$OUT"
status=0
fail() { status=1; }

# The console build stays matching
(cd "$TREE/game" && nix develop --command bash -c "ninja -j $J 2>&1") > "$OUT/console.log" 2>&1
console=$(grep -E 'Code:|Data:' "$OUT/console.log" | tr -s ' ' | tr '\n' ' ')
# A build that stops (main.dol not matching, a compile error) never prints the numbers: say why
[ -n "$console" ] || console=" FAILED: $(grep -aE 'main.dol: FAILED|error' "$OUT/console.log" | grep -v sjiswrap | head -3 | tr '\n' ' ')"
echo "console:$console"
grep -q 'Data: \([0-9]*\) / \1 bytes' <<< "$console" && grep -q 'Code: \([0-9]*\) / \1 bytes' <<< "$console" || fail

(cd "$TREE" && direnv exec . ctest --test-dir build) > "$OUT/ctest.log" 2>&1 || fail
echo "ctest: $(grep 'tests passed' "$OUT/ctest.log")"

"$HERE/golden.sh" -j "$J" "$OUT/golden" || fail

# Synctest and the rollback test, with null clones, on the pack the golden run built. A 10-minute
# match keeps all 9000 frames in one: the rollback test fails once a match ends and the next loads.
awk 'BEGIN { srand(7); split("A B X Y Z L R", b, " ");
  for (f = 60; f < 9000; f += 9) { for (p = 1; p <= 2; p++) { line = f (p == 2 ? " P2" : "");
    if (rand() < 0.5) line = line " " b[int(rand() * 7) + 1];
    print line " SX=" int(rand() * 255) - 127 " SY=" int(rand() * 255) - 127 } } }' > "$OUT/in.txt"
sync() { local name=$1 match=$2; shift 2
  local h=$OUT/$name; mkdir -p "$h"
  (cd "$TREE" && env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR "$@" TGG_HEADLESS=1 HOME=$h \
    XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config \
    TGG_MODS_DIR="$HERE/null-clones" TGG_CLONE_SWAP=012345 TGG_NATIVE_PACK="$OUT/golden/vanilla/native.pack" \
    SDL_AUDIODRIVER=dummy TGG_BOOT_MATCH=$match TGG_VS_TIME=600 TGG_RNG_SEED=0x5eed TGG_INPUT_SCRIPT="$OUT/in.txt" \
    TGG_UNPACED=1 TGG_EXIT_FRAME=9000 timeout 1800 bwrap --dev-bind / / --tmpfs /dev/input \
    --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) ./build/tgg-melee "$ISO") \
    > "$OUT/$name.log" 2>&1
  local rc=$?
  echo "$name exit $rc: $(grep -aoE '[0-9]+ frames re-run, [0-9]+ mismatched' "$OUT/$name.log" | tail -1)"
  [ $rc = 0 ] && grep -aq ' 0 mismatched' "$OUT/$name.log"
}
sync synctest-ics-stadium popo,peach,3 TGG_SYNCTEST=1 > "$OUT/sync1.txt" &
one=$!
sync rollback-kirby-link-ys kirby,link,8 TGG_ROLLBACK_TEST=7,guess > "$OUT/sync2.txt" &
two=$!
wait $one || fail
wait $two || fail
cat "$OUT/sync1.txt" "$OUT/sync2.txt"
echo "gate: $([ $status = 0 ] && echo PASS || echo FAIL)"
exit $status
