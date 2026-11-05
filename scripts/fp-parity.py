#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare the float arithmetic of each game function between the console build
and the port.

The console's code is the decomp's disassembly (game/build/GALE01/asm, from the
decomp's own `ninja`), the port's is `objdump -d` of build/libmelee.a. For each
function, both sides are reduced to counts of operation kinds: add, sub, mul,
div and the four fused multiply-adds, each single or double precision. A
function whose counts differ computes differently somewhere, usually a
multiply-add the console fused and the port didn't, or the other way round.

    scripts/fp-parity.py [--build build] [--only PREFIX...] [--all]

prints the functions that differ, most different first, with each side's
counts, then a summary per source file. --only keeps functions in source files
under the given paths (melee/ft, melee/it, ...).
"""
import argparse
import collections
import os
import re
import subprocess
import sys

# Console mnemonic -> kind. fnmsub is -(a*b - c) = c - a*b, fnmadd is -(a*b + c).
PPC = {}
for prec, suffix in (("s", "s"), ("d", "")):
    PPC.update({
        "fadd" + suffix: "add." + prec,
        "fsub" + suffix: "sub." + prec,
        "fmul" + suffix: "mul." + prec,
        "fdiv" + suffix: "div." + prec,
        "fmadd" + suffix: "fma." + prec,      # a*b + c
        "fmsub" + suffix: "fms." + prec,      # a*b - c
        "fnmsub" + suffix: "fnms." + prec,    # c - a*b
        "fnmadd" + suffix: "fnma." + prec,    # -(a*b) - c
    })

X86_RE = re.compile(r"^v?(add|sub|mul|div)s([sd])$")
X86_FMA_RE = re.compile(r"^v(fn?m(?:add|sub))\d{3}s([sd])$")
X86_FMA_KIND = {"fmadd": "fma", "fmsub": "fms", "fnmadd": "fnms", "fnmsub": "fnma"}
X86_VEC_RE = re.compile(r"^v?(?:fn?m(?:add|sub)\d{3}|add|sub|mul|div)p[sd]$")

FUSED = ("fma", "fms", "fnms", "fnma")


def console_counts(asm_dir):
    """{function: Counter} and {function: source path} from the decomp's .s files"""
    counts, files = {}, {}
    for root, _, names in os.walk(asm_dir):
        for name in names:
            if not name.endswith(".s"):
                continue
            path = os.path.join(root, name)
            rel = os.path.relpath(path, asm_dir)[:-2]
            fn = None
            with open(path, errors="replace") as f:
                for line in f:
                    if line.startswith(".fn "):
                        fn = line.split()[1].rstrip(",")
                        counts.setdefault(fn, collections.Counter())
                        files[fn] = rel
                    elif line.startswith(".endfn"):
                        fn = None
                    elif fn is not None and "*/" in line:
                        parts = line.split("*/", 1)[1].split()
                        if parts and parts[0] in PPC:
                            counts[fn][PPC[parts[0]]] += 1
    return counts, files


def port_counts(build):
    """{function: Counter} from objdump of the port's game library, with GCC's
    .isra/.part/.constprop clones folded into their function"""
    out = subprocess.run(
        ["objdump", "-d", "--no-show-raw-insn", os.path.join(build, "libmelee.a")],
        check=True, capture_output=True, text=True).stdout
    counts = collections.defaultdict(collections.Counter)
    vector = collections.Counter()
    fn = None
    head = re.compile(r"^[0-9a-f]+ <([^>]+)>:$")
    for line in out.splitlines():
        m = head.match(line)
        if m:
            fn = m.group(1).split(".")[0]
            if fn.startswith("melee_"):
                fn = fn[len("melee_"):]
            continue
        if fn is None or "\t" not in line:
            continue
        parts = line.split("\t")
        if len(parts) < 2:
            continue
        op = parts[1].split()[0] if parts[1].split() else ""
        m = X86_RE.match(op)
        if m:
            counts[fn][m.group(1) + "." + m.group(2)] += 1
            continue
        m = X86_FMA_RE.match(op)
        if m:
            counts[fn][X86_FMA_KIND[m.group(1)] + "." + m.group(2)] += 1
            continue
        if X86_VEC_RE.match(op):
            vector[fn] += 1
    return counts, vector


def fmt(c):
    return " ".join(f"{k}={c[k]}" for k in sorted(c)) or "-"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default="build")
    ap.add_argument("--asm", default="game/build/GALE01/asm")
    ap.add_argument("--only", nargs="*", default=[])
    ap.add_argument("--all", action="store_true", help="every kind, not only fused ones")
    ap.add_argument("--limit", type=int, default=60)
    args = ap.parse_args()

    con, files = console_counts(args.asm)
    port, vector = port_counts(args.build)

    def keep(fn):
        return not args.only or any(files.get(fn, "").startswith(p) for p in args.only)

    def view(c):
        # The fused kinds differ only in signs, which are exact: count them as
        # one kind per precision
        out = collections.Counter()
        for k, v in c.items():
            kind, prec = k.split(".")
            if kind in FUSED:
                out["fused." + prec] += v
            elif args.all:
                out[k] += v
        return out

    rows = []
    per_file = collections.defaultdict(lambda: [0, 0, 0])
    for fn in con:
        if not keep(fn):
            continue
        a, b = view(con[fn]), view(port.get(fn, collections.Counter()))
        diff = sum(((a - b) + (b - a)).values())
        f = per_file[files[fn]]
        f[0] += sum(a.values())
        f[1] += sum(b.values())
        f[2] += diff
        if diff or fn in vector:
            rows.append((diff, fn, a, b))
    rows.sort(key=lambda r: (-r[0], r[1]))
    same = sum(1 for fn in con if keep(fn)) - len(rows)
    print(f"{same} functions match, {len(rows)} differ")
    for diff, fn, a, b in rows[: args.limit]:
        note = f"  (vectorized: {vector[fn]} packed ops)" if fn in vector else ""
        print(f"{diff:4} {fn} [{files[fn]}]{note}\n       console {fmt(a)}\n       port    {fmt(b)}")
    print("\nper file (console ops, port ops, differing ops):")
    for path, (a, b, d) in sorted(per_file.items(), key=lambda kv: -kv[1][2]):
        if d:
            print(f"  {d:5} {path}  {a} vs {b}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
