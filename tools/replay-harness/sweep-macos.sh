#!/usr/bin/env bash
# sweep-macos.sh [-j N] [-o OUT] <file.slp>...: check Slippi replays against the port on macOS,
# N at a time (default: the CPU count). The macOS counterpart of sweep.sh: no bwrap or Xvfb
# (TGG_HEADLESS=1: no window; a build from before headless mode opens one and draws nothing in it,
# TGG_BACKEND=null; SDL_AUDIODRIVER=dummy keeps it silent), a scratch HOME
# per replay, and perl's alarm for the timeout.
#
# Environment:
#   EXE     the port (default ~/tgg/build/tgg-melee)
#   MODS    a folder of mod folders, each built with its own CMake (build/mods/<id>), default ~/tgg/mods
#   ISO     the disc image
#   RULES   rules.py (default beside this script)
#   EXTRA   more env for the game
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
J=$(sysctl -n hw.ncpu)
OUT=$PWD/sweep-out
while getopts "j:o:" opt; do
  case $opt in j) J=$OPTARG ;; o) OUT=$OPTARG ;; *) exit 2 ;; esac
done
shift $((OPTIND - 1))
EXE=${EXE:-$HOME/tgg/build/tgg-melee}
MODS=${MODS:-$HOME/tgg/mods}
ISO=${ISO:-$(ls "$HOME"/Games/Super*Melee*.iso | head -1)}
RULES=${RULES:-$HERE/rules.py}
mkdir -p "$OUT/logs" "$OUT/home" "$OUT/mods"
export OUT EXE ISO MODS RULES
export PACK=$OUT/native.pack
HOME=$OUT/home/pack TGG_NATIVE_PACK=$PACK "$EXE" --build-pack "$ISO" > "$OUT/logs/_pack.log" 2>&1

run_one() {
  slp=$1; name=$(basename "$slp" .slp); h=$OUT/home/$name; mkdir -p "$h"
  mods=$OUT/mods/$name; rm -rf "$mods"; mkdir -p "$mods"
  out=$(python3 -I "$RULES" "$slp")
  rules=$(echo "$out" | grep -v '^env ')
  ruleenv=$(echo "$out" | sed -n 's/^env //p')
  for m in $rules; do cp -R "$MODS/$m/build/mods/"* "$mods/"; done
  start=$(date +%s)
  env -u TGG_MELEE_ISO HOME=$h XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache \
    XDG_CONFIG_HOME=$h/config TGG_NATIVE_PACK=$PACK SDL_AUDIODRIVER=dummy TGG_BACKEND=null TGG_HEADLESS=1 \
    TGG_UNPACED=1 TGG_REPLAY="$slp" TGG_REPLAY_STOP=1 TGG_MODS_DIR=$mods $ruleenv ${EXTRA:-} \
    perl -e 'alarm shift; exec @ARGV' "${TMO:-3600}" "$EXE" "$ISO" > "$OUT/logs/$name.log" 2>&1
  rc=$?
  secs=$(( $(date +%s) - start ))
  head=$(grep -m1 -oE "stage [0-9]+, [0-9]+ frames" "$OUT/logs/$name.log")
  res=$(grep -m1 -E "^replay: [0-9]+ frames run" "$OUT/logs/$name.log" | sed 's/^replay: //')
  first=$(grep -E "<--" "$OUT/logs/$name.log" | head -2 | sed -E 's/ +/ /g; s/^ //' | tr '\n' ';')
  [ -n "$res" ] || res="no result (exit $rc)"
  printf '%-28s %-22s %4ss %s %s [%s]\n' "$name" "$head" "$secs" "$res" "$first" "$(echo $rules)"
}
export -f run_one
printf "%s\n" "$@" | awk -F/ 'NF && !seen[$NF]++' | xargs -P "$J" -I{} bash -c 'run_one "$@"' _ {} | sort > "$OUT/results.txt"
cat "$OUT/results.txt"
matched=$(grep -c " 0 differ" "$OUT/results.txt"); echo "$matched of $# replays match on every frame"
