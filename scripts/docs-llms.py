#!/usr/bin/env python3
"""Generate docs/llms.txt for coding agents from the format 2 docs index.

Follows https://llmstxt.org/: H1 title, concise summary blockquote, and
sectioned markdown links pointing at each page's raw `.md` URL on textures.gg,
plus the `tgg.luau` type definitions file.

Usage: scripts/docs-llms.py DOCS INCLUDE VERSION
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

SEMVER_MINOR_RE = re.compile(r"^v?(\d+\.\d+)\.\d+")


def docs_channel(version: str) -> str:
    if version == "main":
        return "main"
    m = SEMVER_MINOR_RE.match(version)
    if m:
        return m.group(1)
    return "latest"


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: docs-llms.py DOCS INCLUDE VERSION")
    docs_dir, include_dir, version = sys.argv[1], sys.argv[2], sys.argv[3]
    index_script = Path(__file__).resolve().parent / "docs-index.py"
    python = sys.executable or "python3"
    raw = subprocess.check_output(
        [python, str(index_script), docs_dir, include_dir, version],
        text=True,
    )
    index = json.loads(raw)
    channel = docs_channel(version)
    base = f"https://textures.gg/docs/mods/{channel}"
    pages = index["pages"]

    lines: list[str] = [
        f"# tgg-melee mod documentation ({version})",
        "",
        "> Official documentation for building Luau script mods, overlays, menus, online modes, fighters, stages, costumes, and native C mods for tgg-melee. Append `.md` to any page URL for plain markdown.",
        "",
    ]

    if "index" in pages:
        meta = pages["index"]
        lines.append(f"- [{meta['title']}]({base}/index.md): {meta['description']}")
    lines.append(
        f"- [Luau type definitions (`tgg.luau`)]({base}/tgg.luau): Complete strict Luau types and doc comments for `@tgg`."
    )
    lines.append("")

    for section in index["nav"]:
        title = section["title"]
        if section.get("advanced"):
            lines.append(f"## {title} (Optional)")
        else:
            lines.append(f"## {title}")
        lines.append("")
        for page_id in section["pages"]:
            meta = pages[page_id]
            lines.append(f"- [{meta['title']}]({base}/{page_id}.md): {meta['description']}")
        lines.append("")

    sys.stdout.write("\n".join(lines))


if __name__ == "__main__":
    main()
