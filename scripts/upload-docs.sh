#!/usr/bin/env bash
# upload-docs.sh SRC PREFIX VERSION CACHE_CONTROL
# Uploads SRC/docs/**/*.md, SRC/docs/images/*, SRC/mods/include/tgg/*.h,
# SRC/mods/api/tgg.luau, and the generated format 2 index.json, search.json,
# and llms.txt to R2 at tgg-melee-releases/tgg-melee/<PREFIX>/docs/.
set -eu

src=$1
prefix=$2
version=$3
cache=$4

put() {
  npx --yes wrangler@4.146.0 r2 object put "tgg-melee-releases/tgg-melee/$prefix/docs/$1" \
    --file "$2" --content-type "$3" --cache-control "$cache" --remote
}

while IFS= read -r -d '' f; do
  rel=${f#"$src/docs/"}
  put "$rel" "$f" "text/markdown; charset=utf-8"
done < <(find "$src/docs" -type f -name '*.md' -print0 | sort -z)

if [ -d "$src/docs/images" ]; then
  while IFS= read -r -d '' f; do
    rel=${f#"$src/docs/"}
    case "$f" in
      *.webp) ct="image/webp" ;;
      *.png)  ct="image/png" ;;
      *.jpg|*.jpeg) ct="image/jpeg" ;;
      *) continue ;;
    esac
    put "$rel" "$f" "$ct"
  done < <(find "$src/docs/images" -type f -print0 | sort -z)
fi

for f in "$src"/mods/include/tgg/*.h; do
  put "include/tgg/$(basename "$f")" "$f" "text/plain; charset=utf-8"
done

if [ -f "$src/mods/api/tgg.luau" ]; then
  put "tgg.luau" "$src/mods/api/tgg.luau" "text/plain; charset=utf-8"
fi

index=$(mktemp)
search=$(mktemp)
llms=$(mktemp)
trap 'rm -f "$index" "$search" "$llms"' EXIT
python3 "$src/scripts/docs-index.py" "$src/docs" "$src/mods/include" "$version" > "$index"
put "index.json" "$index" "application/json"

python3 "$src/scripts/docs-search.py" "$src/docs" "$src/mods/api/doc-symbols.json" "$version" > "$search"
put "search.json" "$search" "application/json"

python3 "$src/scripts/docs-llms.py" "$src/docs" "$src/mods/include" "$version" > "$llms"
put "llms.txt" "$llms" "text/plain; charset=utf-8"
