#!/usr/bin/env bash
# mod-impact.sh SDK MODS [TGG]: what this build does to the official mods. Each mod in MODS (a
# checkout of texturesgg/mods: each folder with a manifest.json) is built against SDK as it is,
# or, for a script mod, checked with the SDK's tools/tgg-script ("checks" or "refused");
# one that doesn't build is copied and run through `tgg mod fix` (TGG, default tgg on PATH), which
# renames what the decomp renamed, and built again. One line per mod: "builds", "builds after
# tgg mod fix" or "broken", with the tier it built for, then the counts. Also written as a Markdown
# table to $GITHUB_STEP_SUMMARY when that's set. Exits 0 whatever it finds: it's a report.
set -uo pipefail
sdk=$(cd "${1:?usage: mod-impact.sh SDK MODS [TGG]}" && pwd)
mods=$(cd "${2:?usage: mod-impact.sh SDK MODS [TGG]}" && pwd)
tgg=${3:-tgg}
scratch=$(mktemp -d)
trap 'rm -rf "$scratch"' EXIT

built() { # DIR BUILD: configure and build the mod; the tier it built for, or nothing
    cmake -S "$1" -B "$2" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTGG_SDK="$sdk" > "$2.log" 2>&1 &&
        cmake --build "$2" >> "$2.log" 2>&1 &&
        head -1 "$2"/*-tier.txt 2> /dev/null
}

as_is=0 fixed=0 broken=0 stable=0
rows=""
for manifest in "$mods"/*/manifest.json; do
    dir=$(dirname "$manifest")
    name=$(basename "$dir")
    if [ "$(jq -r '.script // false' "$manifest")" = true ]; then
        if "$sdk/tools/tgg-script" check "$dir" > "$scratch/$name.log" 2>&1; then
            result="checks"; tier=stable; as_is=$((as_is + 1))
        else
            result="refused"; tier="-"; broken=$((broken + 1))
            tail -1 "$scratch/$name.log" | sed "s/^/    /"
        fi
    elif tier=$(built "$dir" "$scratch/$name"); then
        result="builds"; as_is=$((as_is + 1))
    else
        cp -r "$dir" "$scratch/$name-fix"
        rm -rf "$scratch/$name-fix/build"
        if "$tgg" mod fix --sdk "$sdk" "$scratch/$name-fix" > "$scratch/$name-fix.log" 2>&1 &&
            tier=$(built "$scratch/$name-fix" "$scratch/$name-fix-build"); then
            result="builds after tgg mod fix"; fixed=$((fixed + 1))
        else
            result="broken"; tier="-"; broken=$((broken + 1))
            grep -m1 -E "error:" "$scratch/$name.log" | sed "s|$dir/||; s/^/    /"
        fi
    fi
    [ "$tier" = stable ] && stable=$((stable + 1))
    printf '%-24s %-26s %s\n' "$name" "$result" "$tier"
    rows+="| $name | $result | $tier |"$'\n'
done
total=$((as_is + fixed + broken))
summary="$total official mods: $as_is build as they are, $fixed after tgg mod fix, $broken broken; $stable stable tier"
echo "$summary"
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        echo "### Official mods on this build"
        echo
        echo "$summary"
        echo
        echo "| Mod | Result | Tier |"
        echo "|---|---|---|"
        printf '%s' "$rows"
    } >> "$GITHUB_STEP_SUMMARY"
fi
exit 0
