#!/usr/bin/env bash
# Runs a Windows program under Wine, as ctest's emulator for the cross build
# (cmake/toolchains/mingw-w64-x86_64.cmake sets it up):
#
#   scripts/wine-run.sh <prefix dir> <program.exe> [arguments...]
#
# Wine gets a small environment, since wine-preloader crashes under a large one
# (the Nix dev shell's), and a prefix of its own in <prefix dir>, made on first
# use. A program that hangs is killed after TGG_WINE_TIMEOUT seconds (default
# 120).
set -euo pipefail

prefix=${1:?usage: wine-run.sh <prefix dir> <program.exe> [arguments...]}
shift
# No sound and no controllers: Wine's audio drivers are off, and bwrap, where
# it's installed, hides input devices and the user's runtime dir (PipeWire,
# PulseAudio). A CI runner has neither, so it runs without it.
mkdir -p "$prefix/home" "$prefix/run" && chmod 700 "$prefix/run"
sandbox=()
if command -v bwrap >/dev/null; then
    sandbox=(bwrap --dev-bind / / --tmpfs /dev/input --tmpfs /dev/bus/usb --tmpfs /run/udev
        --tmpfs "/run/user/$(id -u)")
fi
extra_env=()
for var in TGG_GPU_DRIVER TGG_BACKEND TGG_CPU_GPU SDL_GPU_DRIVER TGG_GPU_DEBUG TGG_GFX_DEBUG; do
    if [ -n "${!var:-}" ]; then
        extra_env+=("$var=${!var}")
    fi
done
exec timeout -s KILL "${TGG_WINE_TIMEOUT:-120}" "${sandbox[@]}" \
    env -i PATH="$PATH" HOME="$prefix/home" \
    WINEPREFIX="$prefix/wine" WINEDEBUG="${WINEDEBUG:--all}" \
    WINEDLLOVERRIDES="mscoree,mshtml=;winepulse.drv,winealsa.drv,wineoss.drv=" \
    XDG_RUNTIME_DIR="$prefix/run" \
    DISPLAY="${DISPLAY:-}" LD_LIBRARY_PATH="${TGG_WINE_LD_LIBRARY_PATH:-}" \
    VK_ADD_DRIVER_FILES="${VK_ADD_DRIVER_FILES:-${TGG_LVP_ICD:-}}" \
    "${extra_env[@]}" \
    wine "$@"
