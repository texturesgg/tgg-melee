#!/usr/bin/env bash
# Runs the cross-compiled Windows build under Wine for a smoke test:
#
#   nix develop .#windows --command scripts/windows-smoke.sh <build dir> <disc image> [frames]
#
# Boots to the title screen and runs <frames> displayed frames (default 600),
# with no sound, then checks that the game reached its exit frame. It needs an
# X display (Wine opens the game's window there): set DISPLAY to your own
# Xvfb. Everything it writes (Wine prefix, saves, converted archives) goes in
# $TGG_SMOKE_DIR, default a fresh temporary directory.
#
# TGG_BACKEND picks the graphics backend: null (the default here: Dawn's
# no-GPU backend, draws nothing), vulkan (needs Wine's winevulkan and a Vulkan
# driver: the dev shell's lavapipe when TGG_LVP_ICD is set), d3d12 and d3d11
# (neither works under Wine). Other TGG_* variables pass through, so
# TGG_FORCE_STAGE and TGG_INPUT_SCRIPT drive a match (docs/debugging.md).
set -euo pipefail

build=${1:?usage: windows-smoke.sh <build dir> <disc image> [frames]}
iso=${2:?usage: windows-smoke.sh <build dir> <disc image> [frames]}
frames=${3:-600}
: "${DISPLAY:?set DISPLAY to an X server (Xvfb) for Wine}"
dir=${TGG_SMOKE_DIR:-$(mktemp -d)}
mkdir -p "$dir/home"
log=$dir/smoke.log

# wine-preloader crashes under a large environment (the dev shell's), so wine
# gets a small one
passthrough=()
while IFS= read -r entry; do
    passthrough+=("$entry")
done < <(env | grep '^TGG_' | grep -v '^TGG_\(MINGW\|WINE\|LVP\|SMOKE\)' || true)
timeout -s ABRT "${TGG_SMOKE_TIMEOUT:-300}" env -i PATH="$PATH" HOME="$dir/home" \
    XDG_DATA_HOME="$dir/home/data" XDG_CACHE_HOME="$dir/home/cache" \
    XDG_CONFIG_HOME="$dir/home/config" XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/tmp}" \
    WINEPREFIX="$dir/prefix" WINEDEBUG="${WINEDEBUG:--all}" \
    WINEDLLOVERRIDES="mscoree,mshtml=" DISPLAY="$DISPLAY" \
    LD_LIBRARY_PATH="${TGG_WINE_LD_LIBRARY_PATH:-}" \
    VK_ICD_FILENAMES="${TGG_LVP_ICD:-}" SDL_AUDIODRIVER=dummy TGG_CPU_GPU=1 \
    LP_NUM_THREADS=2 TGG_SYNC_DISC=1 TGG_SKIP_INTRO=1 TGG_BACKEND="${TGG_BACKEND:-null}" \
    TGG_NATIVE_PACK="$dir/native.pack" TGG_EXIT_FRAME="$frames" TGG_FRAME_TRACE=1 \
    "${passthrough[@]}" \
    wine "$build/tgg-melee.exe" "$iso" > "$log" 2>&1 || true

if grep -aq "^exit at frame $frames" "$log"; then
    echo "windows smoke: ok ($frames frames, $(grep -ac '^scene' "$log") scenes), log $log"
else
    echo "windows smoke: FAILED, log $log" >&2
    grep -a "crash\|PANIC\|assertion\|fatal\|^  #" "$log" | head -30 >&2
    exit 1
fi
