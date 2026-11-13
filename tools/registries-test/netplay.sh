#!/usr/bin/env bash
# netplay.sh OUT: two games in a tgg.netplay session over loopback (40 ms latency, 10 ms jitter,
# 5% loss), each side playing its own human player on random input, a 60 s match. Prints each
# side's match lines: the checksums must all be the same, and the last checksum the same on
# both sides. Run it in the dev shell, with TGG_MELEE_ISO set.
#   MODS0, MODS1    each side's mods folder (tgg.netplay and the content)
#   MATCH0, MATCH1  each side's TGG_BOOT_MATCH; a costume only one side has goes in only its own
#   BASE            the first UDP port (default 53000; the sides use BASE and BASE + 1)
set -uo pipefail
O=${1:?usage: netplay.sh OUT}
TREE=$(cd "$(dirname "$0")/../.." && pwd)
rm -rf "$O"; mkdir -p "$O"
awk 'BEGIN { srand(7); split(",A,B,X,Z,L", b, ",")
  for (f = 200; f < 4400; f += 8)
    printf "%d SX=%d SY=%d %s\n", f, int(rand() * 255) - 127, int(rand() * 255) - 127, b[1 + int(rand() * 6)] }' \
  > "$O/input.txt"
for side in 0 1; do
  h=$O/h$side; mkdir -p "$h"
  mods=$([ $side = 0 ] && echo "$MODS0" || echo "$MODS1")
  match=$([ $side = 0 ] && echo "$MATCH0" || echo "$MATCH1")
  (env -u WAYLAND_DISPLAY -u DISPLAY -u XDG_RUNTIME_DIR TGG_HEADLESS=1 HOME=$h XDG_DATA_HOME=$h/data \
    XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config TGG_MODS_DIR=$mods \
    TGG_NATIVE_PACK=${PACK:-/tmp/registries-test.pack} SDL_AUDIODRIVER=dummy \
    TGG_BOOT_MATCH=$match TGG_VS_TIME=60 TGG_INPUT_SCRIPT=$O/input.txt \
    TGG_NETPLAY_SIDE=$side TGG_NETPLAY_PORT=$((${BASE:-53000} + side)) \
    TGG_NETPLAY_PEER=127.0.0.1:$((${BASE:-53000} + 1 - side)) TGG_NETPLAY_DELAY=2 \
    TGG_NETPLAY_FAKE=latency=40,jitter=10,loss=5 TGG_EXIT_FRAME=4400 timeout 300 \
    bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) \
    "$TREE/build/tgg-melee" "$TGG_MELEE_ISO" > "$O/side$side.log" 2>&1) &
done
wait
for side in 0 1; do
  echo "side $side:"
  grep -a 'tgg.netplay: match 1 over\|tgg.netplay: match 1: checksums\|desync' "$O/side$side.log" | sed 's/^/  /'
done
