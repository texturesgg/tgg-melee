#!/usr/bin/env python3
"""Generate format 2 docs/search.json from docs/, nav.json, and mods/api/doc-symbols.json.

Usage: scripts/docs-search.py DOCS SYMBOLS VERSION
"""

import json
import re
import sys
from pathlib import Path

FRONTMATTER_LINE = re.compile(r"^([A-Za-z0-9_-]+)\s*:\s*(.*)$")
HEADING_RE = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
FENCE_RE = re.compile(r"^\s*(`{3,}|~{3,})")
LINK_RE = re.compile(r"\[([^\]]*)\]\([^)]*\)")
IMG_RE = re.compile(r"!\[([^\]]*)\]\([^)]*\)")
ALERT_RE = re.compile(r"^>\s*\[!(?:NOTE|TIP|WARNING|IMPORTANT|CAUTION)\]\s*$", re.I)
NON_SLUG_RE = re.compile(r"[^\w\s-]")
WS_RE = re.compile(r"\s")

SKIP_REF_HEADINGS = {"summary", "functions", "functions-and-properties", "properties", "methods", "lookup", "types", "c-only"}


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
        raise SystemExit(f"docs-search: {path}: missing YAML frontmatter")
    end = None
    for i in range(1, len(lines)):
        if lines[i].strip() == "---":
            end = i
            break
    if end is None:
        raise SystemExit(f"docs-search: {path}: unterminated YAML frontmatter")
    meta: dict[str, str] = {}
    for line in lines[1:end]:
        stripped = line.strip()
        if not stripped or stripped.startswith("#"):
            continue
        m = FRONTMATTER_LINE.match(line)
        if not m:
            raise SystemExit(f"docs-search: {path}: unsupported frontmatter line: {line!r}")
        meta[m.group(1)] = parse_scalar(m.group(2))
    return meta, "\n".join(lines[end + 1 :])


def heading_display(raw: str) -> str:
    text = LINK_RE.sub(r"\1", raw)
    text = text.replace("`", "").replace("*", "")
    return text.strip()


def heading_slug(display: str) -> str:
    cleaned = NON_SLUG_RE.sub("", display.lower())
    return WS_RE.sub("-", cleaned)


def clean_excerpt(lines: list[str], limit: int = 220) -> str:
    kept: list[str] = []
    for line in lines:
        s = line.strip()
        if not s or s.startswith("|") or ALERT_RE.match(s):
            continue
        if s.startswith(">"):
            s = s.lstrip(">").strip()
        s = IMG_RE.sub("", s)
        s = LINK_RE.sub(r"\1", s)
        s = re.sub(r"[`*_~]+", "", s)
        s = re.sub(r"^[-*+]\s+", "", s)
        s = re.sub(r"^\d+\.\s+", "", s)
        s = " ".join(s.split())
        if s:
            kept.append(s)
        if sum(len(k) for k in kept) >= limit + 40:
            break
    text = " ".join(kept)
    if len(text) <= limit:
        return text
    return text[: limit - 1].rsplit(" ", 1)[0].rstrip(",;:") + "..."


def extract_sections(body: str) -> list[tuple[int, str, str, list[str]]]:
    """Return [(depth, hid, display, prose_lines)] for every heading depth >= 2."""
    sections: list[tuple[int, str, str, list[str]]] = []
    seen: dict[str, int] = {}
    fence_char: str | None = None
    fence_len = 0
    current_lines: list[str] | None = None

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
        if hm:
            depth = len(hm.group(1))
            if depth >= 2:
                display = heading_display(hm.group(2))
                base = heading_slug(display)
                count = seen.get(base, 0)
                seen[base] = count + 1
                hid = base if count == 0 else f"{base}-{count}"
                current_lines = []
                sections.append((depth, hid, display, current_lines))
            continue
        if current_lines is not None:
            current_lines.append(line)
    return sections


def main() -> None:
    if len(sys.argv) != 4:
        raise SystemExit("usage: docs-search.py DOCS SYMBOLS VERSION")
    docs_dir = Path(sys.argv[1])
    symbols_path = Path(sys.argv[2])
    version = sys.argv[3]

    nav_doc = json.loads((docs_dir / "nav.json").read_text(encoding="utf-8"))
    page_section: dict[str, tuple[str, bool]] = {"index": ("Overview", False)}
    for sec in nav_doc.get("nav", []):
        sec_title = sec["title"]
        is_adv = bool(sec.get("advanced"))
        for pid in sec.get("pages", []):
            page_section[pid] = (sec_title, is_adv)

    page_meta: dict[str, dict[str, str]] = {}
    page_sections: dict[str, list[tuple[int, str, str, list[str]]]] = {}
    page_heading_ids: dict[str, set[str]] = {}

    for md_file in sorted(docs_dir.rglob("*.md")):
        rel = md_file.relative_to(docs_dir).as_posix()
        page_id = rel[: -len(".md")]
        meta, body = split_frontmatter(md_file.read_text(encoding="utf-8"), md_file)
        secs = extract_sections(body)
        page_meta[page_id] = meta
        page_sections[page_id] = secs
        page_heading_ids[page_id] = {hid for _, hid, _, _ in secs}

    records: list[dict[str, object]] = []
    seen_ids: set[str] = set()
    symbol_anchors: set[tuple[str, str]] = set()

    if symbols_path.is_file():
        raw_symbols = json.loads(symbols_path.read_text(encoding="utf-8"))
        for sym in raw_symbols:
            page_id = sym["page"]
            anchor = sym["anchor"]
            if page_id not in page_meta:
                raise SystemExit(f"docs-search: symbol {sym['title']!r} names missing page {page_id!r}")
            if anchor not in page_heading_ids[page_id]:
                raise SystemExit(
                    f"docs-search: symbol {sym['title']!r} names missing anchor #{anchor} in {page_id}.md"
                )
            sec_title, is_adv = page_section.get(page_id, ("Reference", False))
            page_title = page_meta[page_id]["title"]
            skind = sym["kind"]
            if skind != "constant":
                symbol_anchors.add((page_id, anchor))
            rec_id = (
                f"s:{page_id}#{anchor}:{sym['title']}"
                if skind == "constant"
                else f"s:{page_id}#{anchor}"
            )
            if rec_id in seen_ids:
                rec_id = f"{rec_id}:{sym['title']}"
            seen_ids.add(rec_id)
            rec: dict[str, object] = {
                "id": rec_id,
                "kind": "symbol",
                "symbolKind": skind,
                "page": page_id,
                "anchor": anchor,
                "section": sec_title,
                "title": sym["title"],
                "pageTitle": page_title,
                "text": sym.get("text", ""),
            }
            if is_adv:
                rec["advanced"] = True
            if sym.get("cName"):
                rec["cName"] = sym["cName"]
            if sym.get("signature"):
                rec["signature"] = sym["signature"]
            records.append(rec)

    for page_id in sorted(page_meta):
        meta = page_meta[page_id]
        sec_title, is_adv = page_section.get(page_id, ("Docs", False))
        page_title = meta["title"]
        page_rec: dict[str, object] = {
            "id": f"p:{page_id}",
            "kind": "page",
            "page": page_id,
            "section": sec_title,
            "title": page_title,
            "pageTitle": page_title,
            "text": meta.get("description", ""),
        }
        if is_adv:
            page_rec["advanced"] = True
        records.append(page_rec)

        for depth, hid, display, prose in page_sections[page_id]:
            if depth > 3:
                continue
            if (page_id, hid) in symbol_anchors:
                continue
            if page_id.startswith("reference/") and hid in SKIP_REF_HEADINGS:
                continue
            rec_id = f"h:{page_id}#{hid}"
            if rec_id in seen_ids:
                continue
            seen_ids.add(rec_id)
            hrec: dict[str, object] = {
                "id": rec_id,
                "kind": "heading",
                "page": page_id,
                "anchor": hid,
                "section": sec_title,
                "title": display,
                "pageTitle": page_title,
                "text": clean_excerpt(prose),
            }
            if is_adv:
                hrec["advanced"] = True
            records.append(hrec)

    output = {
        "format": 2,
        "version": version,
        "records": records,
    }
    json.dump(output, sys.stdout, separators=(",", ":"))
    sys.stdout.write("\n")


if __name__ == "__main__":
    main()
