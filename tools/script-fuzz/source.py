#!/usr/bin/env python3
"""source.py OUT FIRST LAST [JOBS]: tgg-script on hostile source.

For each seed FIRST..LAST, one mod is made from the repository's own scripts, mutated at the
byte, line and snippet level (truncations, splices, deep nesting, long literals, bytecode
headers, NUL bytes, runaway loops, allocation bombs, sandbox escapes), and tgg-script built with
TGG_SANITIZE=ON (build-asan/mods/tgg-script, TGG_SCRIPT to override) checks it and runs it for a
few frames. A case fails on a sanitizer report, a signal or a hang; failed cases keep their mod
and output in OUT/fail/<seed>. One line per failure, a summary at the end, exit 1 on any failure.
A refusal or a script fault is the expected outcome for most cases and isn't a failure.
"""
import json
import os
import random
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
TREE = HERE.parent.parent
EXE = os.environ.get("TGG_SCRIPT", str(TREE / "build-asan/mods/tgg-script"))
SANITIZER = (b"ERROR: AddressSanitizer", b"runtime error:", b"SUMMARY: AddressSanitizer",
             b"SUMMARY: UndefinedBehaviorSanitizer")
ENV = dict(os.environ, ASAN_OPTIONS="detect_leaks=0:halt_on_error=1:abort_on_error=1",
           UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1")

SEEDS = sorted(p for p in (TREE / "mods").rglob("*.luau")
               if "build" not in p.parts and p.name != "tgg.luau")

def nest(r, n):
    o, c = r.choice([("(", ")"), ("{", "}"), ("{[1]=", "}"), ("-(", ")"), ("not (", ")"),
                     ("function() return ", " end"), ("if true then ", " end"),
                     ("(function() ", " end)()"), ("do ", " end")])
    return o * n + "1" + c * n

SNIPPETS = [
    lambda r: nest(r, r.choice([50, 199, 200, 201, 1000, 10000, 100000])),
    lambda r: "local x = " + nest(r, r.choice([150, 250, 5000])),
    lambda r: "local s = [" + "=" * r.randint(0, 300) + "[" + "x" * r.randint(0, 100000),
    lambda r: "local s = '" + "\\" * r.randint(1, 9) + "u{" + "f" * r.randint(1, 40) + "}'",
    lambda r: "local s = '\\x" + r.choice(["", "g", "ff", "zz"]) + "\\" + r.choice(["999", "z", "\n", "u{110000}"]) + "'",
    lambda r: "local n = " + r.choice(["1e999999", "0x" + "f" * 300, "1" * 5000, "0b" + "1" * 200,
                                       "1_000_", "0x_", ".e1", "1e+", "0b2", "9" * 400 + ".5e-99999"]),
    lambda r: "\x1bLua" + "".join(chr(r.randint(0, 255)) for _ in range(r.randint(0, 64))),
    lambda r: chr(r.randint(0, 12)) + "".join(chr(r.randint(0, 255)) for _ in range(r.randint(0, 200))),
    lambda r: "local a = 'x' .. '\0' .. 'y'\0 print(a)",
    lambda r: "while true do end",
    lambda r: "repeat local t = {} until false",
    lambda r: "local function f(...) return f(..., ...) end f(1)",
    lambda r: "local function f() return 1 + f() end f()",
    lambda r: "local t = {} for i = 1, 1e9 do t[i] = i end",
    lambda r: "local s = 'x' while true do s = s .. s end",
    lambda r: "local s = string.rep('x', " + r.choice(["1e9", "2^31", "-1", "1/0", "0/0", "2^53"]) + ")",
    lambda r: "local t = table.create(" + r.choice(["1e9", "2^31", "-1", "1/0", "0/0"]) + ", 0)",
    lambda r: "local b = buffer.create(" + r.choice(["1e9", "2^31", "-1", "1/0"]) + ")",
    lambda r: "local s = string.format(" + r.choice(["'%n'", "'%" + "9" * 30 + "d', 1", "'%s%s%s'", "'%.99999f', 1",
                                                     "'%q', '\\0'", "'%*d', 1"]) + ")",
    lambda r: "local s = string.pack(" + r.choice(["'i17', 1", "'!17', 1", "'z', 'a\\0b'", "'s1', ('x'):rep(300)",
                                                   "'c' .. 2^31, ''", "'X'"]) + ")",
    lambda r: "local s = ('x'):" + r.choice(["find('(((((((((((((((((((((((((((((((((((((((((x)))))))))))))))))))))))))))))))))))))))))')",
                                              "gsub('.', '%9')", "match('%f')", "rep(1e5):gsub('x', '%0%0')",
                                              "find(('a?'):rep(1000) .. ('a'):rep(1000))", "byte(-1e9, 1e9)",
                                              "sub(2^63)", "format('%c', -1)"]),
    lambda r: "local co = coroutine.wrap(function() while true do coroutine.yield() end end) for i = 1, 1e7 do co() end",
    lambda r: "setmetatable(_G, {__index = function(t, k) return t[k] end}) local x = nothing",
    lambda r: "local t = setmetatable({}, {__index = function(t, k) return t[k .. 'x'] end}) local _ = t.a",
    lambda r: "local t = setmetatable({}, {__gc = function() while true do end end}) t = nil",
    lambda r: "local t = setmetatable({}, {__eq = function() error({}) end}) local _ = t == {}",
    lambda r: "local t = setmetatable({}, {__tostring = function() return {} end}) print(t)",
    lambda r: "local t = setmetatable({}, {__len = function() return 2^63 end}) table.insert(t, 1)",
    lambda r: "table.sort({3, 2, 1, 5, 4}, function() return true end)",
    lambda r: "table.concat({1, {}, 3})",
    lambda r: "table.move({1, 2}, 1, 2^31, 2)",
    lambda r: "local t = {} t[0/0] = 1",
    lambda r: "print(select(-1e9, 1))",
    lambda r: "print(unpack({}, 1, 1e8))",
    lambda r: "print(math.floor(0/0), math.fmod(1, 0), math.clamp(1, 2, 1), string.char(256))",
    lambda r: "error(setmetatable({}, {__tostring = function() error('x') end}))",
    lambda r: "error(nil, 2^31)",
    lambda r: r.choice(["getfenv", "setfenv", "loadstring", "load", "dofile", "require", "newproxy", "rawset",
                        "rawget", "debug.info", "debug.traceback", "os.clock", "os.time", "os.getenv", "io.open",
                        "collectgarbage", "gcinfo", "_G", "_VERSION", "shared", "script", "game", "utf8.char",
                        "bit32.lshift", "vector.create"]) + r.choice(["(1)", "(-1, 2^63)", "('../../etc/passwd')",
                                                                     "(0, function() end)", ".x = 1", ""]),
    lambda r: "local m = require(" + r.choice(["'../x'", "'/etc/passwd'", "'./sim'", "'sim'", "'view'", "'a\\0b'",
                                               "('x'):rep(5000)", "'.'", "''", "1", "nil", "'CON'", "'util'"]) + ")",
    lambda r: "tgg" + r.choice([".", ":", "[", ".x.", "..", "()", " = 1", "[1]", "['on']"]) + r.choice(
        ["on('tick', print)", "on", "state", "state.x = 1", "settings", "x", "draw.text", "pad.x(0)", ""]),
    lambda r: "tgg.on('" + r.choice(["tick", "x", "", "tick\0", "a" * 5000, "Tick"]) + "', " + r.choice(
        ["function() end", "print", "1", "nil", "function() tgg.on('tick', function() end) end",
         "function() error('x') end", "function() while true do end end"]) + ")",
    lambda r: "local x <const> = 1 x = 2",
    lambda r: "type X<T...> = (T...) -> T... local f: X<" + "number, " * r.randint(0, 500) + "> = nil",
    lambda r: "type T = " + "{" * r.choice([100, 1000]) + "x: number" + "}" * r.choice([100, 1000]),
    lambda r: "local a: " + "(" * 300 + "number" + ")" * 300 + " = 1",
    lambda r: "local f = function<" + ", ".join("T" + str(i) for i in range(r.randint(1, 300))) + ">() end",
    lambda r: "local " + ", ".join("v" + str(i) for i in range(r.choice([199, 200, 201, 255, 256, 1000]))) + " = 1",
    lambda r: "local function f(" + ", ".join("a" + str(i) for i in range(r.choice([200, 255, 256, 1000]))) + ") end",
    lambda r: "local t = {" + ", ".join(str(i) for i in range(r.choice([1000, 70000]))) + "}",
    lambda r: "print(" + ", ".join("'x'" for _ in range(r.choice([250, 255, 256, 1000]))) + ")",
    lambda r: "local x = 1 " + "x = x + 1 " * r.choice([1000, 50000]),
    lambda r: "\n".join("local u" + str(i) + " = " + str(i) for i in range(r.choice([200, 300]))) +
              "\nlocal function f() return " + " + ".join("u" + str(i) for i in range(r.choice([200, 300]))) + " end",
    lambda r: "goto x ::x::",
    lambda r: "continue",
    lambda r: "local s = `" + "{" * r.randint(1, 50) + "1" + "}" * r.randint(0, 50) + "`",
    lambda r: "local s = `{`{`{1}`}`}`",
    lambda r: "--[" + "=" * r.randint(0, 5) + "[ unterminated",
    lambda r: "--!" + r.choice(["native", "strict", "nocheck", "optimize 2", "x" * 3000]),
    lambda r: "@native function f() end",
    lambda r: "export type T = number",
    lambda r: "if x then elseif y then else end end",
    lambda r: "return " + r.choice(["...", "{}", "function() end", "1, 2, 3", "tgg"]),
]

def mutate(r, src, others):
    lines = src.split(b"\n")
    # Most cases only insert whole statements at line starts, so they parse and reach the
    # compiler and the runtime; the rest are torn apart for the parser and the lister
    clean = r.random() < 0.4
    for _ in range(r.randint(1, 3 if clean else 6)):
        k = r.choice([5, 6, 7]) if clean else r.randint(0, 9)
        if k == 0 and any(lines):
            # byte flips, rarely to control bytes (the bytecode check stops those at the door)
            b = bytearray(b"\n".join(lines))
            top = 255 if r.random() < 0.1 else 126
            for _ in range(r.randint(1, 20)):
                b[r.randrange(len(b))] = r.randint(32, top) if top == 126 else r.randint(0, 255)
            lines = bytes(b).split(b"\n")
        elif k == 1 and lines:
            # truncate mid-line
            i = r.randrange(len(lines))
            lines = lines[:i] + [lines[i][:r.randint(0, len(lines[i]))]]
        elif k == 2 and lines:
            del lines[r.randrange(len(lines)):][:r.randint(1, 10)]
        elif k == 3 and lines:
            i = r.randrange(len(lines))
            lines[i:i] = lines[i:i + r.randint(1, 20)] * r.randint(1, 50)
        elif k == 4:
            o = r.choice(others).split(b"\n")
            i = r.randrange(len(o))
            j = r.randint(0, len(lines))
            lines[j:j] = o[i:i + r.randint(1, 30)]
        elif k in (5, 6, 7):
            j = r.randint(0, len(lines))
            lines.insert(j, r.choice(SNIPPETS)(r).encode("utf-8", "surrogatepass"))
        elif k == 8 and lines:
            # token swap
            i = r.randrange(len(lines))
            toks = lines[i].split(b" ")
            if len(toks) > 1:
                a, b = r.randrange(len(toks)), r.randrange(len(toks))
                toks[a], toks[b] = toks[b], toks[a]
            lines[i] = b" ".join(toks)
        else:
            j = r.randint(0, len(lines))
            lines.insert(j, r.choice([b"end", b"(", b"{", b"function", b"local", b"then", b"'", b'"', b"[[",
                                      b"\\", b"\xff\xfe", b"\xc0\x80", b"\xed\xa0\x80", b"\0", b"\r", b"=",
                                      b"...", b"::", b"->", b"<", b"`", b"@", b"--[["]))
    return b"\n".join(lines)

def manifest(r, seed):
    m = {"api": "tgg-melee/1", "id": f"fz.src-{seed}", "version": "1.0.0", "script": True}
    if r.random() < 0.3:
        m["settings"] = r.choice([
            [{"name": "f", "flag": True}],
            [{"name": "s", "size": [0, 2 ** 31], "default": -1}],
            [{"name": "w", "where": ["a", "b"]}],
            [{"name": "x" * 5000, "flag": False}],
            "x", None, [None], [{}],
        ])
    if r.random() < 0.05:
        m = r.choice([[], "x", None, {"api": None}, {"id": "../x"}])
    return json.dumps(m).encode()

def one(out, seed, texts):
    r = random.Random(seed)
    d = out / "runs" / str(seed)
    shutil.rmtree(d, ignore_errors=True)
    mod = d / f"fz.src-{seed}"
    (mod / "scripts").mkdir(parents=True)
    (mod / "manifest.json").write_bytes(manifest(r, seed))
    names = r.choice([["sim.luau"], ["view.luau"], ["sim.luau", "view.luau"], ["sim.luau", "util.luau"],
                      ["sim.luau", "view.luau", "util.luau"]])
    for n in names:
        (mod / "scripts" / n).write_bytes(mutate(r, r.choice(texts), texts))
    why = ""
    output = b""
    for args in (["check"], ["run"], ["run", str(r.choice([1, 5, 30]))]):
        try:
            p = subprocess.run([EXE, args[0], str(mod)] + args[1:], env=ENV, capture_output=True, timeout=60)
        except subprocess.TimeoutExpired as e:
            output += (e.stdout or b"") + (e.stderr or b"")
            why = f"hang in {' '.join(args)}"
            break
        output += p.stdout + p.stderr
        if any(s in output for s in SANITIZER):
            line = next(l for l in output.split(b"\n") if any(s in l for s in SANITIZER[:2]) or b"SUMMARY" in l)
            why = "sanitizer: " + line.decode("utf-8", "replace")[:160]
            break
        if p.returncode < 0 or p.returncode > 2:
            why = f"exit {p.returncode} in {' '.join(args)}"
            break
    if why:
        (d / "output.txt").write_bytes(output)
        f = out / "fail" / str(seed)
        shutil.rmtree(f, ignore_errors=True)
        f.parent.mkdir(parents=True, exist_ok=True)
        shutil.move(str(d), str(f))
        return f"seed {seed} FAIL: {why}"
    shutil.rmtree(d, ignore_errors=True)
    return None

def main():
    if len(sys.argv) < 4:
        sys.exit("usage: source.py OUT FIRST LAST [JOBS]")
    out = Path(sys.argv[1]).resolve()
    first, last = int(sys.argv[2]), int(sys.argv[3])
    jobs = int(sys.argv[4]) if len(sys.argv) > 4 else os.cpu_count()
    texts = [p.read_bytes() for p in SEEDS]
    out.mkdir(parents=True, exist_ok=True)
    fails = 0
    with ThreadPoolExecutor(jobs) as ex, open(out / "results.txt", "w") as res:
        for line in ex.map(lambda s: one(out, s, texts), range(first, last + 1)):
            if line:
                fails += 1
                print(line, flush=True)
                res.write(line + "\n")
    print(f"source fuzz: seeds {first}..{last}, {len(SEEDS)} seed scripts, {fails} failed")
    sys.exit(1 if fails else 0)

if __name__ == "__main__":
    main()
