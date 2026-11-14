#!/usr/bin/env bash
# scripted-mods.sh OUT: a mods folder, laid out as MODS (lib.sh), with the script version of each
# mod that has one (mods/scripted/tgg.<folder>) in place of its C build, and every other mod
# folder of MODS linked as it is. MODS=OUT gate.sh (or golden.sh, sweep.sh) then runs the checks
# with the scripts swapped in. Prints the swapped mods.
set -eu
OUT=${1:?usage: scripted-mods.sh OUT}
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
TREE=$(cd "${TREE:-$HERE/../..}" && pwd)
MODS=${MODS:-$HOME/dev/texturesgg/mods}
rm -rf "${OUT:?}"
mkdir -p "$OUT"
for dir in "$MODS"/*/; do
  folder=$(basename "$dir")
  script=$TREE/mods/scripted/tgg.$folder
  if [ -f "$script/manifest.json" ]; then
    mkdir -p "$OUT/$folder/build/mods"
    cp -r "$script" "$OUT/$folder/build/mods/"
    echo "$folder"
  else
    ln -s "$dir" "$OUT/$folder"
  fi
done
