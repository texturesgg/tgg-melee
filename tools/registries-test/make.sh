#!/usr/bin/env bash
# make.sh OUT: the registries test mods, ready to load, in OUT/mods/<id>/. The files that come
# from the game's own (recolored costumes, Pink FD's stage file, a song) are made from the disc
# at TGG_MELEE_ISO by gen/, and test.stage-code is built against this tree's SDK
# (build/tgg-melee-sdk). Run it in the dev shell (direnv exec . or nix develop).
set -euo pipefail
OUT=${1:?usage: make.sh OUT}
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$HERE/../.." && pwd)
ISO=${TGG_MELEE_ISO:?set TGG_MELEE_ISO to the disc image}
SDK=$TREE/build/tgg-melee-sdk
[ -d "$SDK" ] || { echo "make.sh: no SDK at $SDK; build the port first" >&2; exit 1; }

mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
rm -rf "$OUT/mods"
mkdir -p "$OUT/mods"
for mod in "$HERE"/mods/*/; do
  id=$(basename "$mod")
  if [ -d "$mod/src" ]; then
    cmake -S "$mod" -B "$OUT/build/$id" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTGG_SDK="$SDK" > /dev/null
    cmake --build "$OUT/build/$id" > /dev/null
    cp -r "$OUT/build/$id/mods/$id" "$OUT/mods/"
  else
    cp -r "$mod" "$OUT/mods/$id"
  fi
done
cargo build --quiet --release --manifest-path "$HERE/gen/Cargo.toml" --target-dir "$OUT/build/gen"
"$OUT/build/gen/release/registries-test-gen" "$ISO" "$OUT/mods"
echo "make.sh: $(ls "$OUT/mods" | wc -l) mods in $OUT/mods"
