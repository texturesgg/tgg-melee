#!/usr/bin/env bash
# menu-crawl.sh [-o OUT] [-m MODS] [-x DISPLAYNUM]: visit every menu screen a player can reach
# (menu-crawl.txt) and back out of each, headless, then exit. Exits nonzero on a crash or a hang
# and says the last screen (MARK) it reached, or when a mark lands on the wrong screen. About 10 s
# (the first run in an OUT builds the pack).
#
#   -o OUT   scratch dir (default $PWD/menu-crawl-out): OUT/home, OUT/log, OUT/input.txt, shots
#   -m MODS  a folder of built mods (each <id>/ as in a mod's build/mods/) to load; default none
#   -x N     draw on Xvfb display :N (lavapipe) and take a screenshot at every MARK, as
#            OUT/shot-<frame>-<label>.png (just before the mark), to check the script still lands where it says.
#            Much slower (about 8 minutes). The game takes 64 screenshots at most, so this shoots marks
#            SHOT_FROM (default 1) to SHOT_FROM + 63; run again with SHOT_FROM=65 for the rest.
#
# Environment: TREE (tgg-melee tree, default the one this script is in), EXE (default
# TREE/build/tgg-melee), ISO, MESA (for -x),
# TMO (seconds before a run counts as hung; default 240, or 1800 with -x), EXTRA (more env), PACK and
# DISC (lib.sh's pack and disc check, instead of making them in OUT), NICE (default 0).
#
# menu-crawl.txt is steps, not frames, so a wait can change without renumbering:
#   tap [P2-P4] <buttons> [frames]   hold the buttons 3 frames, release, then wait (default 20)
#   hold [P2-P4] <buttons> <frames> [wait]   hold the buttons that long (B out of a character select)
#   wait <frames>
#   mark <label> [<mode>.<scene>.<menu>]   the screen the crawl is on now; the game prints where it
#                            is at a mark ("[script] frame <n> mark <label> at <mode>.<scene>.<menu>",
#                            host/input_script.c) and the crawl fails if that isn't the one given
#   [<mod id>] <step>        a step only for runs with that mod loaded
# The script expects the game on the main menu (1P Mode selected) at frame BOOT (TGG_SKIP_INTRO
# with a fresh home, plus quick-start's "start=Main menu" when that mod is loaded).
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$PWD/menu-crawl-out
MODS=
SHOTS=
while getopts "o:m:x:" opt; do
  case $opt in o) OUT=$OPTARG ;; m) MODS=$OPTARG ;; x) SHOTS=$OPTARG ;; *) exit 2 ;; esac
done
TREE=${TREE:-$(cd "$(dirname "$0")/../.." && pwd)}
ISO=${ISO:-"$HOME/Games/Slippi/Super Smash Bros. Melee (USA) (En,Ja) (Rev 2).iso"}
EXE=${EXE:-$TREE/build/tgg-melee}
# The game loads X11 and Vulkan from the worktree's dev shell
if [ -z "${IN_NIX_SHELL:-}" ]; then
  exec nix develop "$TREE" --command "$0" "$@"
fi
STEPS=${STEPS:-$HERE/menu-crawl.txt}
mkdir -p "$OUT"; rm -rf "$OUT/home" "$OUT/mods" "$OUT"/shot-*.png; mkdir -p "$OUT/home/data" "$OUT/mods"
OUT=$(cd "$OUT" && pwd)
[ -n "$MODS" ] && cp -r "$MODS/." "$OUT/mods/"

# With quick-start the game boots to the main menu; without it, to the title screen, where
# Start goes on to the main menu
QS=
if [ -d "$OUT/mods/tgg.quick-start" ]; then
  QS="TGG_SET=tgg.quick-start:start=Main menu"; PRELUDE="wait ${BOOT:-300}"
else
  PRELUDE="wait ${BOOT:-150}
mark title
tap START 150"
fi

# Steps to TGG_INPUT_SCRIPT lines
LOADED=" $(ls "$OUT/mods" | tr "\n" " ")"
awk -v f=0 -v loaded="$LOADED" '
  /^[ \t]*(#|$)/ { next }
  $1 ~ /^\[.*\]$/ {
    id = substr($1, 2, length($1) - 2)
    if (index(loaded, " " id " ") == 0) next
    $1 = ""; $0 = $0
  }
  $1 == "wait" { f += $2; next }
  $1 == "mark" { print f, "MARK=" $2; if (NF > 2) print "# expect", $2, $3; next }
  $1 == "tap" {
    n = NF; w = 20
    if ($NF ~ /^[0-9]+$/) { w = $NF; n = NF - 1 }
    b = ""; for (i = 2; i <= n; i++) b = b " " $i
    p = $2 ~ /^P[1-4]$/ ? " " $2 : ""
    print f b; print f + 3 p; f += 3 + w; next
  }
  $1 == "hold" {
    w = 20; n = NF
    if ($(NF - 1) ~ /^[0-9]+$/) { w = $NF; n = NF - 1 }
    b = ""; for (i = 2; i < n; i++) b = b " " $i
    p = $2 ~ /^P[1-4]$/ ? " " $2 : ""
    print f b; print f + $n p; f += $n + w; next
  }
  { print "menu-crawl.txt: bad step: " $0 > "/dev/stderr"; exit 1 }
  END { print f, "MARK=done"; print "# exit " f + 20 }
' <(printf "%b\n" "$PRELUDE"; cat "$STEPS") > "$OUT/input.txt" || exit 2
EXIT=$(sed -n 's/^# exit //p' "$OUT/input.txt")

if [ -n "$SHOTS" ]; then
  MESA=${MESA:-$(ls -d /nix/store/*-mesa-2*/share/vulkan/icd.d 2>/dev/null | grep -v -- -dev | head -1 | sed 's,/share/vulkan/icd.d,,')}
  IM=$(ls -d /nix/store/*-imagemagick-7*/bin/import 2>/dev/null | head -1)
  if [ ! -e /tmp/.X11-unix/X$SHOTS ]; then
    XVFB=$(ls -d /nix/store/*-xvfb-*/bin/Xvfb | head -1)
    "$XVFB" :$SHOTS -screen 0 1280x960x24 >/dev/null 2>&1 &
    sleep 1
  fi
  XSET=$(ls -d /nix/store/*-xset-*/bin/xset 2>/dev/null | head -1)
  [ -n "$XSET" ] && DISPLAY=:$SHOTS "$XSET" s off s reset >/dev/null 2>&1
  # The game takes at most 64 screenshot frames: marks SHOT_FROM (default 1) to SHOT_FROM + 63
  FRAMES=$(awk -v from="${SHOT_FROM:-1}" '/MARK=/ && ++n >= from && n < from + 64 { printf "%s%d", s, $1 - 4; s = "," }' "$OUT/input.txt")
  SHOW=(DISPLAY=:$SHOTS VK_ICD_FILENAMES=$MESA/share/vulkan/icd.d/lvp_icd.x86_64.json TGG_CPU_GPU=1
    LP_NUM_THREADS=2 "TGG_SHOT_FRAMES=$FRAMES" "TGG_SHOT_CMD=$IM -display :$SHOTS -window root $OUT/shot-%u.png")
  TMO=${TMO:-1800}
else
  SHOW=(-u DISPLAY TGG_HEADLESS=1 TGG_UNPACED=1)
  TMO=${TMO:-240}
fi

h=$OUT/home
# The harness's pack and disc check (lib.sh's PACK and DISC) when given; otherwise the first run in
# an OUT makes them
if [ -n "${DISC:-}" ] && [ -f "$DISC/disc-check.txt" ]; then
  mkdir -p "$h/data/tgg-melee"
  cp "$DISC/disc-check.txt" "$h/data/tgg-melee/"
  [ -d "$DISC/clean" ] && ln -sfn "$DISC/clean" "$h/data/tgg-melee/clean"
fi
start=$(date +%s)
env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR -u TGG_MELEE_ISO "${SHOW[@]}" HOME=$h \
  XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache XDG_CONFIG_HOME=$h/config TGG_NATIVE_PACK=${PACK:-$OUT/native.pack} \
  SDL_AUDIODRIVER=dummy TGG_SYNC_DISC=1 TGG_SKIP_INTRO=1 TGG_MODS_DIR=$OUT/mods ${QS:+"$QS"} \
  TGG_INPUT_SCRIPT=$OUT/input.txt TGG_EXIT_FRAME=$EXIT ${EXTRA:-} \
  nice -n ${NICE:-0} timeout -s ABRT -k 10 "$TMO" bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb \
  --tmpfs /run/udev --tmpfs /run/user/$(id -u) "$EXE" "$ISO" > "$OUT/log" 2>&1
rc=$?
secs=$(( $(date +%s) - start ))

if [ -n "$SHOTS" ]; then
  # Name each screenshot after its mark
  awk '/MARK=/ { sub("MARK=", "", $2); print $1 - 4, $2 }' "$OUT/input.txt" | while read -r fr label; do
    [ -f "$OUT/shot-$fr.png" ] && mv "$OUT/shot-$fr.png" "$OUT/shot-$fr-$label.png"
  done
fi

last=$(grep -a '^\[script\] frame [0-9]* mark ' "$OUT/log" | tail -1 | sed 's/^\[script\] //')
marks=$(grep -ac '^\[script\] frame [0-9]* mark ' "$OUT/log")
want=$(grep -c 'MARK=' "$OUT/input.txt")
# Every mod given must have loaded (a mod built for another build of the game is refused)
if grep -aq '^mods: .*: refused' "$OUT/log"; then
  echo "menu-crawl: FAILED, mods refused (rebuild them against this tree's SDK):"
  grep -a '^mods: .*: refused' "$OUT/log" | sed 's/^/  /'
  exit 1
fi

# Each mark with a screen given must have landed there
wrong=$(awk '
  FNR == NR { if ($1 == "#" && $2 == "expect") want[$3] = $4; next }
  /^\[script\] frame [0-9]+ mark / && ($5 in want) && $7 != want[$5] && n++ < 3 {
    printf "%s at %s, not %s; ", $5, $7, want[$5]
  }' "$OUT/input.txt" "$OUT/log")
checked="screens checked"
if ! grep -aq '^\[script\] frame [0-9]* mark .* at ' "$OUT/log"; then
  # A build from before marks said where the game is
  wrong=; checked="screens NOT checked: this build's marks don't say where the game is"
fi
if [ $rc -eq 0 ] && [ "$marks" -eq "$want" ] && [ -z "$wrong" ]; then
  echo "menu-crawl: OK, $marks marks, $checked, ${secs}s (${MODS:-no mods})"
  exit 0
fi
if [ $rc -eq 0 ] && [ "$marks" -eq "$want" ]; then
  echo "menu-crawl: FAILED, off course (the script no longer lands where it says): ${wrong% }"
  echo "  (<mode>.<scene>.<menu>: GameModeKind in gm/forward.h, MenuKind in mn/forward.h; log: $OUT/log)"
  exit 1
fi
case $rc in
  124|137) why="hung (no exit after ${TMO}s)" ;;
  0) why="exited early" ;;
  *) why="crashed (exit $rc)" ;;
esac
echo "menu-crawl: FAILED, $why after $marks of $want marks; last: ${last:-none} (log: $OUT/log)"
grep -a -m5 -iE "signal|segfault|abort|assert|panic|fatal" "$OUT/log" | sed 's/^/  /'
exit 1
