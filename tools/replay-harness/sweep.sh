#!/usr/bin/env bash
# sweep.sh [-j N] [-o OUT] [-s] <file.slp>...: check Slippi replays against the port, N at a time
# (default 4, at the lowest CPU priority; the owner uses this machine). -s adds the smoke set
# (smoke.txt): one replay per character plus each legal stage, about 30 s at -j 3. Run the full corpus only
# when the owner says the machine is free.
#
# Environment:
#   TREE    the tgg-melee tree to run (default the one this script is in)
#   MODS    a folder of mod folders, each built with its own CMake into build/mods/<id> (the
#           SDK's default, as ci/build-all.sh does), default ~/dev/texturesgg/mods
#   ISO     the disc image
#   EXTRA   more env for the game, e.g. "TGG_REPLAY_FREE_RNG=1"
#   ALWAYS  mod folders every replay gets besides its rule mods (the registries' null clones)
#   WINDOWED=1  run the old way, on an Xvfb display (DISPLAYNUM, default 97), instead of headless
# Each replay runs with the Slippi-rule mods its console ran (rules.py, from the replay's code
# list, UCF included: ucf is tgg.ucf 0.84, ucf-legacy the 0.8 that Slippi 3.9 to 3.16 ran).
# Build them first against TREE's SDK (mods' ci/build-all.sh <TREE>/build/tgg-melee-sdk).
# Before any replay runs, every rule mod the replays need must be there and built for this
# port's game layout; otherwise the sweep stops with exit 3 and says which. Writes OUT/results.txt (one
# line per replay, sorted) and OUT/logs/<name>.log. A replay that matches on every frame leaves only
# its result line: its log and scratch home are deleted as it finishes, and the run deletes its
# scratch (homes, mods, the disc check, and the pack unless KEEP_PACK=1) at the end. Run it inside
# the worktree's dev shell (nix develop --command).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
J=4
SMOKE=0
OUT=$PWD/sweep-out
while getopts "j:o:s" opt; do
  case $opt in j) J=$OPTARG ;; o) OUT=$OPTARG ;; s) SMOKE=1 ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
TREE=${TREE:-$(cd "$(dirname "$0")/../.." && pwd)}
MODS=${MODS:-$HOME/dev/texturesgg/mods}
ISO=${ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
EXE=${EXE:-$TREE/build/tgg-melee}
mkdir -p "$OUT/logs" "$OUT/home" "$OUT/mods"
export MODS

# Headless (TGG_HEADLESS=1: no window, no display server, no GPU). WINDOWED=1, or a tree from
# before headless mode, gets one Xvfb display for every run instead: nothing is drawn
# (TGG_BACKEND=null), SDL only needs a window.
if [ -z "${WINDOWED:-}" ] && grep -qa TGG_HEADLESS "$EXE"; then
  SHOW="-u DISPLAY TGG_HEADLESS=1"
else
  DISPLAYNUM=${DISPLAYNUM:-97}
  if [ ! -e /tmp/.X11-unix/X$DISPLAYNUM ]; then
    XVFB=$(ls -d /nix/store/*-xvfb-*/bin/Xvfb | head -1); XSET=$(ls -d /nix/store/*-xset-*/bin/xset | head -1)
    "$XVFB" :$DISPLAYNUM -screen 0 1280x960x24 >/dev/null 2>&1 &
    sleep 1; DISPLAY=:$DISPLAYNUM "$XSET" s off s reset
  fi
  SHOW="DISPLAY=:$DISPLAYNUM TGG_BACKEND=null"
fi
export OUT EXE ISO SHOW HERE

# The rule mods: all there, all built for this port. A mod built for another layout would be
# refused and the replay would run without it, which looks like a regression or, worse, hides one.
layout=$("$EXE" --version 2>/dev/null | sed -nE 's/.*game layout ([0-9a-f]+).*/\1/p')
[ -n "$layout" ] || { echo "sweep: $EXE --version gives no game layout" >&2; exit 3; }
needed=$({ printf "%s\n" "$@"; [ "$SMOKE" = 1 ] && grep -v "^#" "$HERE/smoke.txt"; } | awk -F/ "NF && !seen[\$NF]++" |
  while read -r slp; do python3 -I "$HERE/rules.py" "$slp"; done | tr ' ' '\n' | sort -u | grep .)
bad=()
for m in $needed; do
  built=$(ls -d "$MODS/$m/build/mods/"*/ 2>/dev/null)
  if [ -z "$built" ]; then
    bad+=("$m: not built ($MODS/$m/build/mods/ is empty or missing)")
    continue
  fi
  for d in $built; do
    if [ -f "$d/mod.so" ] && ! grep -aq "$layout" "$d/mod.so"; then
      bad+=("$m: $d was built for another game layout than $layout (stale against TREE's SDK)")
    fi
  done
done
if [ ${#bad[@]} -gt 0 ]; then
  echo "sweep: rule mods aren't ready; rebuild them against $TREE/build/tgg-melee-sdk:" >&2
  printf '  %s\n' "${bad[@]}" >&2
  exit 3
fi
export PACK=$OUT/native.pack
# The pack and the disc check, once, before the runs share them. The disc check keeps a copy of
# every clean costume, stage and effects file (host/clean.c, about 150 MB): each run gets the
# check's result and a link to those copies instead of making its own.
export DISC=$OUT/disc/tgg-melee
env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR -u DISPLAY HOME=$OUT/home/pack XDG_DATA_HOME=$OUT/disc TGG_NATIVE_PACK=$PACK \
  bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) \
  "$EXE" --build-pack "$ISO" > "$OUT/logs/_pack.log" 2>&1

run_one() {
  slp=$1; name=$(basename "$slp" .slp); h=$OUT/home/$name; mkdir -p "$h"
  mkdir -p "$h/data/tgg-melee"
  [ -f "$DISC/disc-check.txt" ] && cp "$DISC/disc-check.txt" "$h/data/tgg-melee/"
  [ -d "$DISC/clean" ] && ln -sfn "$DISC/clean" "$h/data/tgg-melee/clean"
  # The rule mods this replay's console ran (rules.py)
  mods=$OUT/mods/$name; rm -rf "$mods"; mkdir -p "$mods"
  rules=$(python3 -I "$HERE/rules.py" "$slp")
  for m in $rules; do cp -r "$MODS/$m/build/mods/"* "$mods/"; done
  for d in ${ALWAYS:-}; do cp -r "$d" "$mods/"; done
  start=$(date +%s)
  env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR -u TGG_MELEE_ISO $SHOW HOME=$h \
    XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config TGG_NATIVE_PACK=$PACK \
    SDL_AUDIODRIVER=dummy TGG_UNPACED=1 TGG_REPLAY="$slp" TGG_REPLAY_STOP=1 \
    TGG_MODS_DIR=$mods ${EXTRA:-} \
    timeout -s ABRT ${TMO:-3600} bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
    --tmpfs /run/udev --tmpfs /run/user/$(id -u) "$EXE" "$ISO" > "$OUT/logs/$name.log" 2>&1
  rc=$?
  secs=$(( $(date +%s) - start ))
  head=$(grep -m1 -oE "stage [0-9]+, [0-9]+ frames" "$OUT/logs/$name.log")
  res=$(grep -m1 -E "^replay: [0-9]+ frames run" "$OUT/logs/$name.log" | sed 's/^replay: //')
  first=$(grep -E "<--" "$OUT/logs/$name.log" | head -2 | sed -E 's/ +/ /g; s/^ //' | tr '\n' ';')
  [ -n "$res" ] || res="no result (exit $rc)"
  # A replay that matches on every frame keeps only its result line
  case $res in *" frames run, 0 differ") rm -rf "$h" "$mods" "$OUT/logs/$name.log" ;; esac
  printf '%-28s %-22s %4ss %s %s [%s]\n' "$name" "$head" "$secs" "$res" "$first" "$(echo $rules)"
}
export -f run_one
{ printf "%s\n" "$@"; [ "$SMOKE" = 1 ] && grep -v "^#" "$HERE/smoke.txt"; } | awk -F/ "NF && !seen[\$NF]++" | nice -n 19 xargs -P "$J" -I{} bash -c 'run_one "$@"' _ {} | sort > "$OUT/results.txt"
cat "$OUT/results.txt"
matched=$(grep -c " 0 differ" "$OUT/results.txt"); echo "$matched of $(wc -l < "$OUT/results.txt") replays match on every frame"
# The run's scratch: what's left is the failures' logs and homes, and results.txt
rm -rf "$OUT/mods" "$OUT/disc" "$OUT/home/pack"
[ -n "${KEEP_PACK:-}" ] || rm -f "$PACK"
