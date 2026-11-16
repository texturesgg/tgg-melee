#!/usr/bin/env bash
# netplay.sh OUT: two games in a tgg.netplay session over loopback (40 ms latency, 10 ms jitter,
# 5% loss), each side playing its own human player on random input. Prints each side's match
# lines: the checksums must all be the same, and the last checksum the same on both sides. Run
# it in the dev shell, with TGG_MELEE_ISO set.
#   MODS0, MODS1    each side's mods folder (tgg.netplay and the content)
#   MATCH0, MATCH1  each side's TGG_BOOT_MATCH, a 60 s match; a costume only one side has goes
#                   in only its own
#   MODE            instead of a boot match, a script mode from the main menu: the test mode
#                   (mods/tests/scripts/test.mode, which both MODS folders hold, with
#                   tgg.unlocks) plays a five-round series. Prints each round, the games'
#                   state checks and the series' end, which must be the same on both sides.
#   DATA0, DATA1    each side's starting data folder (copied in as XDG_DATA_HOME/tgg-melee), e.g.
#                   a skins.json
#   SET0, SET1      each side's TGG_TEST_UNSYNCED_SET: a setting only that game has, outside
#                   the mod-set id, to plant a difference ("test.mode:plant=Differ in shared code")
#   BASE            the first UDP port (default 53000; the sides use BASE and BASE + 1)
#   PACK            the native pack (default /tmp/registries-test.pack, which run.sh makes).
#                   Use one from this build: an old one can make the games disagree
set -uo pipefail
O=${1:?usage: netplay.sh OUT}
TREE=$(cd "$(dirname "$0")/../.." && pwd)
rm -rf "$O"; mkdir -p "$O"
if [ -n "${MODE:-}" ]; then
  # START now and then (the character select starts), else sticks and X, Z, L and R: nothing that
  # backs out of a menu
  awk 'BEGIN { srand(7); split(",X,Z,L,R", b, ",")
    for (f = 400; f < 40000; f += 6) {
      if (f % 30 == 4) { print f " START"; continue }
      printf "%d SX=%d SY=%d %s\n", f, int(rand() * 255) - 127, int(rand() * 255) - 127, b[1 + int(rand() * 5)] } }' \
    > "$O/input.txt"
  exit_frame=${EXIT_FRAME:-12000}
else
  awk 'BEGIN { srand(7); split(",A,B,X,Z,L", b, ",")
    for (f = 200; f < 4400; f += 8)
      printf "%d SX=%d SY=%d %s\n", f, int(rand() * 255) - 127, int(rand() * 255) - 127, b[1 + int(rand() * 6)] }' \
    > "$O/input.txt"
  exit_frame=4400
fi
for side in 0 1; do
  h=$O/h$side; mkdir -p "$h"
  mods=$([ $side = 0 ] && echo "$MODS0" || echo "$MODS1")
  data=$([ $side = 0 ] && echo "${DATA0:-}" || echo "${DATA1:-}")
  if [ -n "$data" ]; then mkdir -p "$h/data"; cp -r "$data" "$h/data/tgg-melee"; fi
  if [ -n "${MODE:-}" ]; then
    how=("TGG_SET=tgg.quick-start:start=Main menu;test.mode:players=2;test.mode:humans=true"
      TGG_SKIP_INTRO=1 "TGG_TEST_UNSYNCED_SET=$([ $side = 0 ] && echo "${SET0:-}" || echo "${SET1:-}")")
  else
    how=(TGG_BOOT_MATCH=$([ $side = 0 ] && echo "$MATCH0" || echo "$MATCH1") TGG_VS_TIME=60)
  fi
  (env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR TGG_HEADLESS=1 HOME=$h XDG_DATA_HOME=$h/data \
    XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config TGG_MODS_DIR=$mods \
    TGG_NATIVE_PACK=${PACK:-/tmp/registries-test.pack} SDL_AUDIODRIVER=dummy \
    "${how[@]}" TGG_INPUT_SCRIPT=$O/input.txt \
    TGG_NETPLAY_SIDE=$side TGG_NETPLAY_PORT=$((${BASE:-53000} + side)) \
    TGG_NETPLAY_PEER=127.0.0.1:$((${BASE:-53000} + 1 - side)) TGG_NETPLAY_DELAY=2 \
    TGG_NETPLAY_FAKE=latency=40,jitter=10,loss=5 TGG_EXIT_FRAME=$exit_frame timeout 900 \
    bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) \
    "$TREE/build/tgg-melee" "$TGG_MELEE_ISO" > "$O/side$side.log" 2>&1) &
done
wait
for side in 0 1; do
  echo "side $side:"
  grep -a 'tgg.netplay: match [0-9]* over\|tgg.netplay: match [0-9]*: checksums\|desync\|^mods: test.mode: \(round\|series\)\|^session: ' \
    "$O/side$side.log" | sed 's/^/  /'
done
