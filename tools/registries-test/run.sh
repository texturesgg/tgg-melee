#!/usr/bin/env bash
# run.sh OUT MOD... -- ENV...: one run of this tree's build with the given built mods (folders as
# make.sh leaves them), controllers and audio hidden, log in OUT/log. Headless, unless SHOTS is
# a list of frames: then it draws on Xvfb display DISPLAYNUM (default 81, with lavapipe) and
# saves OUT/shot-<frame>.png at each. The native pack is built once in PACK (default
# /tmp/registries-test.pack) and shared. Run it in the dev shell, with TGG_MELEE_ISO set.
#   run.sh /tmp/x OUT/mods/test.heavy-mario -- TGG_BOOT_MATCH=34:cpu9:a0,fox:cpu9,329 TGG_EXIT_FRAME=600
set -uo pipefail
R=${1:?usage: run.sh OUT MOD... -- ENV...}; shift
TREE=$(cd "$(dirname "$0")/../.." && pwd)
rm -rf "$R"; mkdir -p "$R/home/data" "$R/mods"
while [ $# -gt 0 ] && [ "$1" != "--" ]; do cp -r "$1" "$R/mods/"; shift; done
[ $# -gt 0 ] && shift
if [ -n "${SHOTS:-}" ]; then
  D=${DISPLAYNUM:-81}
  MESA=$(ls -d /nix/store/*-mesa-2*/share/vulkan/icd.d 2>/dev/null | grep -v -- -dev | head -1 | sed 's,/share/vulkan/icd.d,,')
  IM=$(ls -d /nix/store/*-imagemagick-7*/bin/import 2>/dev/null | head -1)
  if [ ! -e /tmp/.X11-unix/X$D ]; then
    "$(ls -d /nix/store/*-xvfb-*/bin/Xvfb | head -1)" :$D -screen 0 1280x960x24 > /dev/null 2>&1 &
    sleep 1
  fi
  SHOW=(DISPLAY=:$D VK_ICD_FILENAMES=$MESA/share/vulkan/icd.d/lvp_icd.x86_64.json TGG_CPU_GPU=1 LP_NUM_THREADS=4
    "TGG_SHOT_FRAMES=$SHOTS" "TGG_SHOT_CMD=$IM -display :$D -window root $R/shot-%u.png")
else
  SHOW=(-u DISPLAY TGG_HEADLESS=1 TGG_UNPACED=1)
fi
h=$R/home
env -u WAYLAND_DISPLAY -u XDG_RUNTIME_DIR "${SHOW[@]}" HOME=$h XDG_DATA_HOME=$h/data XDG_CACHE_HOME=$h/cache \
  XDG_CONFIG_HOME=$h/config TGG_MODS_DIR=$R/mods TGG_NATIVE_PACK=${PACK:-/tmp/registries-test.pack} \
  SDL_AUDIODRIVER=dummy TGG_SKIP_INTRO=1 "$@" timeout ${TMO:-1200} \
  bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev --tmpfs /run/user/$(id -u) \
  ${WRAP:-} "${EXE:-$TREE/build/tgg-melee}" "$TGG_MELEE_ISO" > "$R/log" 2>&1
rc=$?
echo "run.sh: exit $rc, $(grep -a 'exit at frame' "$R/log" | tail -n 1)"
exit $rc
