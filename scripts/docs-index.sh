#!/usr/bin/env bash
# docs-index.sh DOCS INCLUDE VERSION: print the docs' index.json, which textures.gg reads to
# list a release's docs. Pages are DOCS/*.md, headers INCLUDE/tgg/*.h, and the reading order
# is DOCS/sections.json. Fails if a section names a page that isn't there.
set -eu
docs=$1 include=$2 version=$3
pages=$(cd "$docs" && printf '%s\n' ./*.md | sed 's|^\./||; s/\.md$//' | jq -R . | jq -s .)
headers=$(cd "$include" && printf '%s\n' tgg/*.h | jq -R . | jq -s .)
sections=$(jq '.sections' "$docs/sections.json")
missing=$(jq -rn --argjson pages "$pages" --argjson sections "$sections" \
  '[$sections[].pages[]] - $pages | .[]')
if [ -n "$missing" ]; then
  echo "docs-index: sections.json names pages that aren't in $docs: $(echo $missing)" >&2
  exit 1
fi
jq -n --arg v "$version" --argjson pages "$pages" --argjson headers "$headers" --argjson sections "$sections" \
  '{format: 1, version: $v, pages: $pages, headers: $headers, sections: $sections}'
