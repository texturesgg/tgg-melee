#!/usr/bin/env bash
# make.sh OUT SKINS: the skins test, ready to run, in OUT. SKINS is the tgg.skins mod's source
# (skins/ in the official mods repo), built against this tree's SDK into OUT/mods/. gen/ makes
# the skin files from the disc at TGG_MELEE_ISO into OUT/files/. Each case's data folder,
# OUT/<case>/tgg-melee/ with its skins.json, is for XDG_DATA_HOME=OUT/<case>:
#   looks    the pink Battlefield, green common effects and HUD, and pink character select
#   raised   the pink Battlefield with its collision raised
#   none     no skins
# Run it in the dev shell (direnv exec . or nix develop).
set -euo pipefail
OUT=${1:?usage: make.sh OUT SKINS}
SKINS=$(cd "${2:?usage: make.sh OUT SKINS}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$HERE/../.." && pwd)
ISO=${TGG_MELEE_ISO:?set TGG_MELEE_ISO to the disc image}
SDK=$TREE/build/tgg-melee-sdk
[ -d "$SDK" ] || { echo "make.sh: no SDK at $SDK; build the port first" >&2; exit 1; }

mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
rm -rf "$OUT/mods" "$OUT/files" "$OUT/looks" "$OUT/raised" "$OUT/none"
mkdir -p "$OUT/mods"
cmake -S "$SKINS" -B "$OUT/build/skins" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTGG_SDK="$SDK" > /dev/null
cmake --build "$OUT/build/skins" > /dev/null
cp -r "$OUT/build/skins/mods/tgg.skins" "$OUT/mods/"
cargo build --quiet --release --manifest-path "$HERE/gen/Cargo.toml" --target-dir "$OUT/build/gen"
"$OUT/build/gen/release/skins-test-gen" "$ISO" "$TREE/build/types.bin" "$TREE/build/dat_symbols.txt" \
  "$OUT/files"

# case FILE=SKIN...: a data folder whose skins.json puts each SKIN (in OUT/files) in FILE's slot
case_dir() {
  local dir=$OUT/$1/tgg-melee; shift
  mkdir -p "$dir"
  local slots="" sep=""
  for pair in "$@"; do
    slots+="$sep\"${pair%%=*}\": {\"path\": \"$OUT/files/${pair#*=}\", \"sha256\": \"\", \"name\": \"${pair#*=}\"}"
    sep=", "
  done
  printf '{"format": 1, "slots": {%s}}\n' "$slots" > "$dir/skins.json"
}
case_dir looks GrNBa.dat=GrNBa-pink.dat EfCoData.dat=EfCoData-green.dat IfAll.usd=IfAll-green.usd \
  MnSlChr.usd=MnSlChr-pink.usd
case_dir raised GrNBa.dat=GrNBa-raised.dat
case_dir none
echo "make.sh: tgg.skins in $OUT/mods, skins in $OUT/files, cases looks, raised and none"
