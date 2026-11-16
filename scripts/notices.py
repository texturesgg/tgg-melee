#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Third-party notices for a release, from licenses/third-party.json.

notices.py write --build DIR --target linux|windows|macos [--package DIR]... --out FILE
    Lists every library the build links into tgg-melee and tgg-script (from
    build.ninja) and every library bundled in each --package folder, matches
    each against the list, and writes FILE: every matched entry's license
    texts, then the Rust crates of each matched entry's Cargo manifest with
    their own license files. Fails, writing nothing, when a library matches no
    entry, 'ours' or 'system' name, or a text is missing.

notices.py crates --manifest Cargo.toml --target TRIPLE[,TRIPLE...] [--features F,...] --out FILE
    Writes the notices of a Cargo package's linked crates (normal dependencies
    on those targets, proc macros left out). Used for prebuilt Rust libraries,
    whose crates the build can't see (licenses/nod-crates.txt).
"""
import argparse
import fnmatch
import glob
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, "licenses", "third-party.json")
TRIPLES = {"linux": "x86_64-unknown-linux-gnu", "windows": "x86_64-pc-windows-gnu",
           "macos": "aarch64-apple-darwin"}
LIB_EXT = re.compile(r"\.(dll\.a|a|lib|dll|dylib|tbd|so)(\.[0-9.]+)?$", re.I)
RULE = "=" * 78 + "\n"


def die(msg):
    sys.exit(f"notices: {msg}")


def lib_name(path):
    """libzstd.so.1.5.7 -> zstd, SDL3.dll -> sdl3, libSDL3.0.dylib -> sdl3."""
    base = os.path.basename(path)
    base = LIB_EXT.sub("", base)
    base = re.sub(r"\.so(\.[0-9.]+)?$", "", base)
    base = re.sub(r"(\.[0-9]+)+$", "", base)  # libzstd.1.5.7.dylib
    if base.startswith("lib"):
        base = base[3:]
    return base.lower()


def ninja_links(build, exe):
    """The libraries in the link step of target exe, as (name, path)."""
    text = open(os.path.join(build, "build.ninja")).read()
    m = re.search(r"^build (?:\S*/)?" + re.escape(exe) + r"(?:\.exe)?: .*?(?=^build |\Z)", text, re.M | re.S)
    if not m:
        die(f"build.ninja has no link step for {exe}")
    out = []
    for line in m.group(0).splitlines():
        line = line.strip()
        if not line.startswith("LINK_LIBRARIES ="):
            continue
        parts = []
        for w in shlex.split(line.split("=", 1)[1], posix=True):
            parts += w.split(",")[1:] if w.startswith("-Wl,") else [w]
        framework = False
        for part in parts:
            if framework:  # -framework X, or -Wl,-framework,X: the system's
                framework = False
            elif part == "-framework":
                framework = True
            elif part.startswith("-l") and len(part) > 2:
                out.append((part[2:].lower(), part))
            elif not part.startswith("-") and LIB_EXT.search(part):
                out.append((lib_name(part), part))
            elif not part.startswith("-") and "/" not in part and re.fullmatch(r"[\w.+-]+", part):
                out.append((part.lower(), part))  # CMake writes bare system names on Windows
    return out


def package_libs(folder):
    """The libraries bundled in a package folder. default-mods/ is left out:
    each default mod carries its own license files (release.sh, mod_licenses)."""
    out = []
    for dirpath, dirs, files in os.walk(folder):
        dirs[:] = [d for d in dirs if d != "default-mods"]
        for f in files:
            if re.search(r"\.(dll|dylib)$|\.so(\.[0-9.]+)?$", f, re.I):
                out.append((lib_name(f), os.path.join(dirpath, f)))
    return out


def read(path):
    p = os.path.join(ROOT, path)
    if not os.path.isfile(p):
        die(f"missing license text {path}")
    return open(p, encoding="utf-8", errors="replace").read().replace("\r\n", "\n").rstrip() + "\n"


class Writer:
    def __init__(self):
        self.parts = []
        self.seen = {}

    def text(self, label, body):
        h = hashlib.sha256(body.encode()).hexdigest()
        if h in self.seen:
            self.parts.append(f"(The same text as {self.seen[h]}, above.)\n")
        else:
            self.seen[h] = label
            self.parts.append(body)

    def entry(self, title, lines, texts):
        self.parts.append("\n" + RULE + title + "\n" + RULE)
        for line in lines:
            if line:
                self.parts.append(line + "\n")
        for label, body in texts:
            self.parts.append("\n")
            self.text(label, body)


# Cargo

LICENSE_FILES = re.compile(r"^(LICEN[CS]E|COPYING|NOTICE|UNLICENSE|COPYRIGHT)", re.I)


def crate_list(manifest, triples, features=None):
    pkgs, order = {}, []
    for triple in triples:
        cmd = ["cargo", "metadata", "--format-version", "1", "--locked", "--filter-platform", triple,
               "--manifest-path", manifest]
        if features:
            cmd += ["--no-default-features", "--features", ",".join(features)]
        if os.environ.get("NOTICES_OFFLINE") == "1":
            cmd.append("--offline")
        meta = json.loads(subprocess.run(cmd, check=True, capture_output=True, text=True).stdout)
        by_id = {p["id"]: p for p in meta["packages"]}
        nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
        root = meta["resolve"]["root"]
        stack = [root]
        while stack:
            pid = stack.pop()
            p = by_id[pid]
            if any("proc-macro" in t["kind"] for t in p["targets"]):
                continue
            if pid != root and p.get("source") and pid not in pkgs:
                pkgs[pid] = p
                order.append(pid)
            for d in nodes[pid]["deps"]:
                if any(k["kind"] is None for k in d["dep_kinds"]) and d["pkg"] not in pkgs:
                    stack.append(d["pkg"])
    return sorted((pkgs[i] for i in order), key=lambda p: (p["name"], p["version"]))


def crate_texts(p):
    d = os.path.dirname(p["manifest_path"])
    files = sorted(f for f in os.listdir(d) if LICENSE_FILES.match(f) and os.path.isfile(os.path.join(d, f)))
    texts = [(f"{p['name']}'s {f}", open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
              .replace("\r\n", "\n").rstrip() + "\n") for f in files]
    if texts:
        return texts
    lic = p.get("license") or ""
    authors = ", ".join(p.get("authors") or []) or f"the {p['name']} authors"
    if "MIT" in lic:
        return [("the MIT license", f"Copyright (c) {authors}\n\n" + read("licenses/mit.txt"))]
    if "Apache-2.0" in lic:
        return [("the Apache License 2.0", read("licenses/apache-2.0.txt"))]
    die(f"crate {p['name']} {p['version']} ({lic or 'no license field'}) has no license file and no "
        "fallback text: add its text to licenses/ and handle it here")


def crates_notice(w, pkgs):
    for p in pkgs:
        w.entry(f"{p['name']} {p['version']} (Rust crate)",
                [f"License: {p.get('license') or 'see below'}", p.get("repository") or ""],
                crate_texts(p))


# Commands

def match(entry, name, path):
    if any(fnmatch.fnmatch(path.lower(), g) for g in entry.get("paths", [])):
        return "path"
    if any(fnmatch.fnmatch(name, g) for g in entry.get("links", [])):
        return "name"
    return None


def cmd_write(a):
    spec = json.load(open(LIST))
    libs = []
    for exe in ("tgg-melee", "tgg-script"):
        libs += ninja_links(a.build, exe)
    for folder in a.package or []:
        libs += package_libs(folder)
    system = spec["system"][a.target]
    used, unknown = [], []
    for name, path in libs:
        # an entry first: some of our own libraries are third-party code (tgg_luau)
        hits = [(e, match(e, name, path)) for e in spec["components"]
                if a.target in e.get("platforms", [a.target])]
        hits = [(e, how) for e, how in hits if how]
        if any(how == "path" for _, how in hits):
            hits = [(e, how) for e, how in hits if how == "path"]
        if not hits and not any(fnmatch.fnmatch(name, g) for g in spec["ours"] + system):
            unknown.append(f"{name} ({path})")
        for e, _ in hits:
            if e["id"] not in used:
                used.append(e["id"])
    for e in spec["components"]:
        for path, text in e.get("pins", []):
            if e["id"] in used and text not in open(os.path.join(ROOT, path)).read():
                die(f"{path} no longer has {text}: {e['name']}'s notices were made for that version; "
                    "redo them (LICENSES.md) and update the pin")
    if unknown:
        die("no entry in licenses/third-party.json for:\n  " + "\n  ".join(sorted(set(unknown))) +
            "\nAdd one with the library's license text (or list it under 'ours' or 'system').")

    w = Writer()
    w.parts.append(
        f"Third-party software in tgg-melee {a.version or ''}".rstrip() + "\n\n"
        "tgg-melee is free software under the GNU General Public License, version 3 or\n"
        "later (LICENSE). It is built with the software below, each under its own license.\n"
        "game/ is doldecomp/melee's decompilation, which carries no license; see\n"
        "LICENSES.md. SOURCE.txt says where to get this build's source.\n")
    if a.tgg:
        w.entry("tgg", ["The tgg program beside the game is a separate program, from",
                        "https://github.com/texturesgg/texturesgg, under the GNU GPL version 3",
                        "(tgg-LICENSE)."], [])
    crates = []
    for e in spec["components"]:
        if e["id"] not in used:
            continue
        texts = [(f"{e['name']}'s license", read(t)) for t in e["texts"]]
        w.entry(e["name"], [f"License: {e['license']}", e.get("copyright", ""), e["url"]], texts)
        if e.get("crates"):
            crates.append(e["crates"])
    for manifest in crates:
        crates_notice(w, crate_list(os.path.join(ROOT, manifest), [TRIPLES[a.target]]))
    tmp = a.out + ".tmp"
    with open(tmp, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(w.parts))
    os.replace(tmp, a.out)
    print(f"notices: {len(used)} components, {len(libs)} libraries checked -> {a.out}")


def cmd_crates(a):
    w = Writer()
    pkgs = crate_list(a.manifest, a.target.split(","), a.features.split(",") if a.features else None)
    w.parts.append(f"The Rust crates in {a.title}, each under its own license.\n")
    crates_notice(w, pkgs)
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(w.parts))
    print(f"notices: {len(pkgs)} crates -> {a.out}")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("write")
    w.add_argument("--build", required=True)
    w.add_argument("--target", required=True, choices=TRIPLES)
    w.add_argument("--package", action="append")
    w.add_argument("--version")
    w.add_argument("--tgg", action="store_true", help="the package has the tgg program")
    w.add_argument("--out", required=True)
    c = sub.add_parser("crates")
    c.add_argument("--manifest", required=True)
    c.add_argument("--target", required=True)
    c.add_argument("--features")
    c.add_argument("--title", required=True)
    c.add_argument("--out", required=True)
    a = ap.parse_args()
    {"write": cmd_write, "crates": cmd_crates}[a.cmd](a)


if __name__ == "__main__":
    main()
