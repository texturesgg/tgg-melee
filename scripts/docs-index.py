#!/usr/bin/env python3
"""Generate format 2 docs/index.json from docs/ frontmatter, headings, nav.json and SDK headers.

Usage: scripts/docs-index.py DOCS INCLUDE VERSION
"""

import json
import os
import re
import sys
from pathlib import Path

FRONTMATTER_LINE = re.compile(r"^([A-Za-z0-9_-]+)\s*:\s*(.*)$")
HEADING_RE = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
FENCE_RE = re.compile(r"^\s*(`{3,}|~{3,})")
LINK_RE = re.compile(r"\[([^\]]*)\]\([^)]*\)")
NON_SLUG_RE = re.compile(r"[^\w\s-]")
WS_RE = re.compile(r"\s")


def parse_scalar(raw: str) -> str:
    value = raw.strip()
    if len(value) >= 2 and value[0] == value[-1] and value[0] in ('"', "'"):
        if value[0] == '"':
            return json.loads(value)
        return value[1:-1].replace("''", "'")
    return value


def split_frontmatter(text: str, path: Path) -> tuple[dict[str, str], str]:
    lines = text.splitlines()
    if not lines or lines[0].strip() != "---":
        raise SystemExit(f"docs-index: {path}: missing YAML frontmatter")
    end = None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            end = i
            break
    if end is None:
        raise SystemExit(f"docs-index: {path}: unterminated YAML frontmatter")
    meta: dict[str, str] = {}
    for line in lines[1:end]:
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        m = FRONTMATTER_LINE.match(line)
        if not m:
            raise SystemExit(f"docs-index: {path}: unsupported frontmatter line: {line!r}")
        meta[m.group(1)] = parse_scalar(m.group(2))
    body = "\n".join(lines[end + 1 :])
    return meta, body


def heading_display(raw: str) -> str:
    text = LINK_RE.sub(r"\1", raw)
    text = text.replace("`", "").replace("*", "")
    return text.strip()


def heading_slug(display: str) -> str:
    cleaned = NON_SLUG_RE.sub("", display.lower())
    return WS_RE.sub("-", cleaned)


def extract_headings(body: str) -> list[dict[str, object]]:
    headings: list[dict[str, object]] = []
    seen: dict[str, int] = {}
    fence_char: str | None = None
    fence_len = 0
    for line in body.splitlines():
        fm = FENCE_RE.match(line)
        if fm:
            marker = fm.group(1)
            if fence_char is None:
                fence_char = marker[0]
                fence_len = len(marker)
            elif marker[0] == fence_char and len(marker) >= fence_len:
                fence_char = None
                fence_len = 0
            continue
        if fence_char is not None:
            continue
        hm = HEADING_RE.match(line)
        if not hm:
            continue
        depth = len(hm.group(1))
        if depth < 2:
            continue
        display = heading_display(hm.group(2))
        base = heading_slug(display)
        count = seen.get(base, 0)
        seen[base] = count + 1
        hid = base if count == 0 else f"{base}-{count}"
        headings.append({"depth": depth, "id": hid, "text": display})
    return headings


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: docs-index.py DOCS INCLUDE VERSION")
    docs_dir = Path(sys.argv[1])
    include_dir = Path(sys.argv[2])
    version = sys.argv[3]

    nav_path = docs_dir / "nav.json"
    if not nav_path.is_file():
        raise SystemExit(f"docs-index: missing {nav_path}")
    nav_doc = json.loads(nav_path.read_text(encoding="utf-8"))
    nav = nav_doc.get("nav", [])
    redirects = nav_doc.get("redirects", {})

    pages: dict[str, dict[str, object]] = {}
    md_files = sorted(docs_dir.rglob("*.md"))
    for md_file in md_files:
        rel = md_file.relative_to(docs_dir).as_posix()
        page_id = rel[: -len(".md")]
        meta, body = split_frontmatter(md_file.read_text(encoding="utf-8"), md_file)
        title = meta.get("title", "").strip()
        description = meta.get("description", "").strip()
        if not title:
            raise SystemExit(f"docs-index: {md_file}: frontmatter missing 'title'")
        if not description:
            raise SystemExit(f"docs-index: {md_file}: frontmatter missing 'description'")
        entry: dict[str, object] = {
            "title": title,
            "description": description,
            "headings": extract_headings(body),
        }
        label = meta.get("label", "").strip()
        if label:
            entry["label"] = label
        pages[page_id] = entry

    if "index" not in pages:
        raise SystemExit(f"docs-index: missing {docs_dir / 'index.md'}")

    listed: set[str] = set()
    for section in nav:
        for page_id in section.get("pages", []):
            if page_id not in pages:
                raise SystemExit(f"docs-index: nav.json names missing page {page_id!r}")
            if page_id in listed:
                raise SystemExit(f"docs-index: nav.json lists page {page_id!r} more than once")
            listed.add(page_id)

    unlisted = sorted(set(pages.keys()) - listed - {"index"})
    if unlisted:
        raise SystemExit(f"docs-index: pages not listed in nav.json: {', '.join(unlisted)}")

    for source, target in redirects.items():
        if "#" in target:
            target_page, anchor = target.split("#", 1)
        else:
            target_page, anchor = target, None
        if target_page not in pages:
            raise SystemExit(
                f"docs-index: redirect {source!r} -> {target!r} points to missing page {target_page!r}"
            )
        if anchor is not None:
            ids = {h["id"] for h in pages[target_page]["headings"]}
            if anchor not in ids:
                raise SystemExit(
                    f"docs-index: redirect {source!r} -> {target!r} points to missing anchor #{anchor}"
                )

    tgg_include = include_dir / "tgg"
    headers = sorted(
        f"tgg/{p.name}" for p in tgg_include.glob("*.h") if p.is_file()
    )

    output = {
        "format": 2,
        "version": version,
        "nav": nav,
        "pages": pages,
        "headers": headers,
        "redirects": redirects,
    }
    json.dump(output, sys.stdout, indent=2)
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()
