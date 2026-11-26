#!/usr/bin/env python3
"""Extract every titled Luau code block from docs/ and check it with tgg-script check.

Adjacent fenced code blocks carrying `tab="..."` (separated only by blank lines)
are materialized into the same temporary mod directory so multi-file examples
(`manifest.json`, `scripts/defaults.luau`, `scripts/sim.luau`, `scripts/view.luau`)
are checked together. Standalone titled `.luau` blocks are checked in their own
temporary mod directory with a minimal manifest.json.

Usage: scripts/check-doc-scripts.py TGG_SCRIPT_BIN DOCS_DIR
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
import tempfile
from dataclasses import dataclass
from pathlib import Path

FENCE_OPEN_RE = re.compile(r"^(`{3,}|~{3,})\s*(.*)$")
ATTR_RE = re.compile(r'\b(title|tab)="([^"]+)"')
MINIMAL_MANIFEST = json.dumps(
    {
        "api": "tgg-melee/1",
        "id": "doc.snippet",
        "name": "Doc snippet",
        "version": "0.1.0",
        "script": True,
    },
    indent=2,
)


@dataclass
class FenceBlock:
    file: Path
    line: int
    lang: str
    title: str | None
    tab: str | None
    code: str
    group_id: int | None


def parse_blocks(path: Path) -> list[FenceBlock]:
    lines = path.read_text(encoding="utf-8").splitlines()
    blocks: list[FenceBlock] = []
    i = 0
    group_counter = 0
    prev_block: FenceBlock | None = None
    saw_non_blank_since_prev = True

    while i < len(lines):
        m = FENCE_OPEN_RE.match(lines[i])
        if not m:
            if lines[i].strip():
                saw_non_blank_since_prev = True
            i += 1
            continue

        marker = m.group(1)
        fence_char = marker[0]
        fence_len = len(marker)
        info = m.group(2).strip()
        lang = info.split()[0].lower() if info else ""
        attrs = dict(ATTR_RE.findall(info))
        title = attrs.get("title")
        tab = attrs.get("tab")
        start_line = i + 1

        body_lines: list[str] = []
        i += 1
        while i < len(lines):
            close = lines[i].strip()
            if close and all(ch == fence_char for ch in close) and len(close) >= fence_len:
                i += 1
                break
            body_lines.append(lines[i])
            i += 1

        group_id: int | None = None
        if tab is not None:
            if (
                prev_block is not None
                and prev_block.tab is not None
                and not saw_non_blank_since_prev
            ):
                group_id = prev_block.group_id
            else:
                group_counter += 1
                group_id = group_counter

        block = FenceBlock(
            file=path,
            line=start_line,
            lang=lang,
            title=title,
            tab=tab,
            code="\n".join(body_lines) + "\n",
            group_id=group_id,
        )
        blocks.append(block)
        prev_block = block
        saw_non_blank_since_prev = False

    return blocks


def is_luau_file_block(block: FenceBlock) -> bool:
    return block.lang == "luau" and block.title is not None and block.title.endswith(".luau")


def safe_rel_path(title: str) -> Path:
    p = Path(title)
    if p.is_absolute() or ".." in p.parts:
        raise ValueError(f"unsafe code block title path: {title!r}")
    return p


def check_mod_dir(
    tgg_script: str,
    label: str,
    files: dict[str, str],
) -> tuple[bool, str]:
    with tempfile.TemporaryDirectory(prefix="tgg-doc-check-") as tmp:
        mod_dir = Path(tmp) / "doc.snippet"
        mod_dir.mkdir()
        if "manifest.json" not in files:
            (mod_dir / "manifest.json").write_text(MINIMAL_MANIFEST, encoding="utf-8")
        for rel, content in files.items():
            dest = mod_dir / safe_rel_path(rel)
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_text(content, encoding="utf-8")

        proc = subprocess.run(
            [tgg_script, "check", str(mod_dir)],
            capture_output=True,
            text=True,
        )
        out = (proc.stdout + proc.stderr).strip()
        if proc.returncode != 0:
            return False, f"{label}: tgg-script check failed:\n{out}"
        if "warning:" in out:
            return False, f"{label}: tgg-script check warned:\n{out}"
        return True, f"{label}: {out}"


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: check-doc-scripts.py TGG_SCRIPT_BIN DOCS_DIR")
    tgg_script = sys.argv[1]
    docs_dir = Path(sys.argv[2])

    checked = 0
    failures: list[str] = []

    for md_file in sorted(docs_dir.rglob("*.md")):
        rel_doc = md_file.relative_to(docs_dir).as_posix()
        blocks = parse_blocks(md_file)

        # Group adjacent tabbed blocks together, and keep standalone titled luau blocks separate.
        grouped: dict[int, list[FenceBlock]] = {}
        standalone: list[FenceBlock] = []
        for b in blocks:
            if b.group_id is not None:
                grouped.setdefault(b.group_id, []).append(b)
            elif is_luau_file_block(b):
                standalone.append(b)

        for group_blocks in grouped.values():
            luau_blocks = [b for b in group_blocks if is_luau_file_block(b)]
            if not luau_blocks:
                continue
            files: dict[str, str] = {}
            for b in group_blocks:
                if b.title:
                    files[b.title] = b.code
            label = f"{rel_doc}:{luau_blocks[0].line} ({', '.join(sorted(files))})"
            ok, msg = check_mod_dir(tgg_script, label, files)
            checked += 1
            if not ok:
                failures.append(msg)

        for b in standalone:
            assert b.title is not None
            label = f"{rel_doc}:{b.line} ({b.title})"
            ok, msg = check_mod_dir(tgg_script, label, {b.title: b.code})
            checked += 1
            if not ok:
                failures.append(msg)

    if checked == 0:
        raise SystemExit("doc-scripts: no titled Luau blocks found under docs/")

    if failures:
        for msg in failures:
            print(msg, file=sys.stderr)
        print(f"doc-scripts: FAILED ({len(failures)} of {checked} failed)", file=sys.stderr)
        sys.exit(1)

    print(f"doc-scripts: ok ({checked} titled Luau snippet groups checked)")


if __name__ == "__main__":
    main()
