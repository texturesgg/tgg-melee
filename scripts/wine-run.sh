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
mkdir -p "$prefix/home"
exec timeout -s KILL "${TGG_WINE_TIMEOUT:-120}" env -i PATH="$PATH" HOME="$prefix/home" \
    WINEPREFIX="$prefix/wine" WINEDEBUG="${WINEDEBUG:--all}" \
    WINEDLLOVERRIDES="mscoree,mshtml=" XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp}" \
    DISPLAY="${DISPLAY:-}" LD_LIBRARY_PATH="${TGG_WINE_LD_LIBRARY_PATH:-}" \
    wine "$@"
