#!/usr/bin/env python3
# gen.py OUT SEED COUNT: COUNT hostile script mods in OUT/fuzz-<seed>-<n>/, made from the
# script list (mods/src/script_list.inc) and the table (mods/api/curated.json).
#
# Every call a script can make, from the side it's for, with arguments of the right type and of
# every wrong one: handles stale, of the wrong kind and forged from numbers (tgg.<kind>.at),
# numbers out of range, NaN and infinite, long text and text with NUL, tables with metatables
# whose __index errors or calls back into the game, functions, images and screens where they
# don't belong. Event handlers change their event's fields to anything; sim scripts give
# tgg.state every shape and make shared screens whose code calls anything (the session's calls
# included, and the ones shared code can't make); view scripts make screens, menu entries and
# data files from junk, draw the sim's shared screens and try to open them.
# Each call is in a pcall, so one refusal doesn't stop the rest. The mods must pass the
# lister: a refused mod tests nothing (run.sh checks).
import json
import os
import random
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.normpath(os.path.join(HERE, "..", ".."))


def load():
    calls, events, handles, consts = [], {}, {}, []
    for line in open(os.path.join(TREE, "mods/src/script_list.inc")):
        m = re.match(r'TGG_SCRIPT_CALL\((\w+), "([^"]+)", "([^"]+)", "(\w+)"', line)
        if m:
            calls.append({"kind": m[1], "name": m[2], "c": m[3], "side": m[4]})
        m = re.match(r'TGG_SCRIPT_EVENT\("(\w+)", "(\w+)", (\d)', line)
        if m:
            events[m[1]] = {"side": m[2], "change": m[3] == "1"}
        m = re.match(r'TGG_SCRIPT_HANDLE\("(\w+)", (\d+), (-?\d+), (-?\d+)\)', line)
        if m:
            handles[m[1]] = (int(m[3]), int(m[4]))
        m = re.match(r'TGG_SCRIPT_CONST\("([^"]+)", [^,]+, "(\w+)"', line)
        if m:
            consts.append((m[1], m[2]))
    # Only what the port binds: a call in the list without a binding refuses the whole mod
    bound = set(re.findall(r'X\("([^"]+)"', open(os.path.join(TREE, "mods/src/script_bind.inc")).read()))
    bound |= set(re.findall(r'tgg_script_bind\("([^"]+)"', open(os.path.join(TREE, "host/script_api.cpp")).read()))
    # A paused game never finishes its replay: pausing is the call working, not a finding
    calls = [c for c in calls if c["name"] in bound and c["name"] != "control.pause"]
    table = json.load(open(os.path.join(TREE, "mods/api/curated.json")))
    params = {f["name"]: f["params"] for f in table["functions"]}
    for c in calls:
        c["params"] = [p[1] for p in params.get(c["c"], [])]
        if c["name"] == "match.missing":
            c["params"] = ["match"]
        if c["name"] == "session.random":
            c["params"] = ["int"]
        if c["name"] in ("draw.polygon", "draw.polygon_outline"):
            # A script's list of points carries its own count
            c["params"] = [p for p in c["params"] if p != "int"]
    for e in table["events"]:
        if e["name"] in events:
            events[e["name"]]["params"] = [p[1] for p in e["params"]]
    structs = {name: [f["name"] for f in s.get("fields", [])] for name, s in table["structs"].items()}
    return calls, events, handles, consts, structs


def lua_string(s):
    out = '"'
    for ch in s:
        o = ord(ch)
        if ch in '"\\':
            out += "\\" + ch
        elif 32 <= o < 127:
            out += ch
        else:
            out += "\\%d" % o
    return out + '"'


class Gen:
    def __init__(self, rng, side, handles, consts):
        self.r = rng
        self.side = side
        self.handles = handles
        self.consts = [n for n, s in consts if s in (side, "both")]

    def number(self):
        return self.r.choice([
            "0", "1", "-1", "2", "5", "11", "12", "255", "256", "0.5", "-0.0", "1e-300",
            "2147483647", "2147483648", "-2147483648", "-2147483649", "4294967296",
            "9007199254740993", "1e38", "3.5e38", "1e300", "-1e300", "(0/0)", "(1/0)", "(-1/0)",
            str(self.r.randint(-1000, 1000)), "%.6f" % self.r.uniform(-1e4, 1e4),
        ] + ([f"tgg.{self.r.choice(self.consts)}"] if self.consts else []))

    def text(self):
        return self.r.choice([
            '""', '"fox"', '"battlefield"', '"FOX"', '"marth"', '"main/vs"', '"main"', '"a.b"',
            '"%s%n%x%p"', '"\\0hidden"', '"../../../etc/passwd"', '"CON"', '"nul.txt"',
            '"' + "a" * 64 + '"', '"' + "a" * 65 + '"', 'string.rep("A", 5000)',
            'string.rep("\\255", 300)', '"\\xff\\xfe"', '"é漢字"', '"high-score.txt"',
            '"main/vs/../x"', '"/abs"', '"a\\nb"',
        ])

    def handle(self, kind=None):
        kind = kind or self.r.choice(list(self.handles))
        lo, hi = self.handles[kind]
        n = self.r.choice([lo, hi, lo - 1, hi + 1, (lo + hi) // 2, self.r.randint(lo, min(hi, lo + 20)),
                           2147483647, -1, "0.5", "(0/0)", "1e300"])
        return f"tgg.{kind}.at({n})"

    def table(self, depth=0):
        r = self.r
        k = r.randrange(8)
        if k == 0:
            return "{}"
        if k == 1:
            return "{r = %s, g = %s, b = %s, a = %s}" % tuple(self.number() for _ in range(4))
        if k == 2:
            return "{x = %s, y = %s, w = %s, h = %s}" % tuple(self.number() for _ in range(4))
        if k == 3:
            return 'setmetatable({}, {__index = function(_, key) error("index " .. tostring(key)) end})'
        if k == 4:
            # Back into the game from inside an argument check
            return ('setmetatable({}, {__index = function() local f = %s; return f and 1 or 2 end})'
                    % self.handle())
        if k == 5:
            return "{1, 2, 3, x = %s, [%s] = %s}" % (self.value(depth + 1), self.number(), self.value(depth + 1))
        if k == 6:
            return "setmetatable({}, {__len = function() return -1 end, __tostring = function() error('s') end})"
        return "{label = %s, screen = %s, action = function() end, after = %s}" % (
            self.text(), self.value(depth + 1), self.text())

    def value(self, depth=0, want=None):
        r = self.r
        if want and r.random() < 0.6:
            return self.typed(want, depth)
        k = r.randrange(12 if depth < 3 else 6)
        return [
            lambda: "nil", lambda: "true", self.number, self.number, self.text, self.handle,
            lambda: self.table(depth), lambda: "function() end", lambda: "print",
            lambda: "buffer.create(4)", lambda: "vector.create(1, 2, 3)", lambda: "math",
        ][k]()

    def typed(self, t, depth=0):
        if t in ("int", "float", "double", "u32", "u8", "s32"):
            return self.number()
        if t == "bool":
            return self.r.choice(["true", "false"])
        if t == "string":
            return self.text()
        if t in self.handles:
            return self.handle(t)
        if t in ("color", "rect"):
            return self.table(depth)
        if t == "points":
            return self.points(depth)
        if t in ("match", "mut match"):
            return self.match(depth)
        if t.endswith("struct:choose_how"):
            return self.r.choice(["nil", "{}", "{stage = %s}" % self.text(),
                                  "{start = %s, stage = %s}" % (self.match(depth), self.value(depth + 1))])
        if t.startswith("callback:"):
            return self.r.choice(["function(m) local _ = m and m.players end", "print", self.value(depth + 1)])
        return self.value(depth + 1)

    def points(self, depth=0):
        """A polygon's corners: too few, odd, at and past the most, with holes, NaN, huge,
        text and tables in them, and tables whose metamethods error"""
        r = self.r
        k = r.randrange(9)
        if k == 0:
            return r.choice(["{}", "{1}", "{1, 2, 3, 4}", "{1, 2, 3, 4, 5}"])
        if k == 1:
            n = r.choice([127, 128, 129, 130, 1000])
            return "(function() local t = {} for i = 1, %d do t[i] = i * 3 %% 640 end return t end)()" % n
        if k == 2:
            return "{1, 2, nil, 4, 5, 6}"
        if k == 3:
            return "setmetatable({1, 2, 3, 4, 5, 6}, {__index = function() error('i') end, __len = function() return 1e9 end})"
        if k == 4:
            return "{%s}" % ", ".join(self.value(depth + 1) for _ in range(r.choice([6, 8])))
        n = 2 * r.randrange(3, 65)
        return "{%s}" % ", ".join(self.number() if r.random() < 0.2 else str(r.uniform(-50, 700))
                                   for _ in range(n))

    def burst(self, calls):
        """A frame's shapes past tgg.draw.MAX_SHAPES, with text between them (each draws the
        shapes before it), and coordinates from tame to NaN and huge"""
        shapes = [c for c in calls if c["name"].startswith("draw.") and "color" in c["params"]
                  and c["name"] not in ("draw.text", "draw.image")]
        if not shapes:
            return []
        c = self.r.choice(shapes)
        args = ", ".join(self.typed(p) if self.r.random() < 0.3 or p == "points"
                         else ("{r = 255, g = 0, b = 0, a = 128}" if p == "color" else str(self.r.uniform(-20, 660)))
                         for p in c["params"])
        n = self.r.choice([10, 400, 2100])
        return [f"pcall(function() for i = 1, {n} do tgg.{c['name']}({args}); "
                f"if i % 97 == 0 then tgg.draw.text(10, 10, 20, {{r = 1, g = 2, b = 3}}, 0, 'x') end end end)"]

    def match(self, depth=0):
        """A match table: the real one, one with junk in its fields, or junk"""
        r = self.r
        k = r.randrange(5)
        if k == 0 or depth > 2:
            return "tgg.match.new()"
        if k == 1:
            return self.value(depth + 1)
        fields = ["stage", "stocks", "time", "teams", "items", "damage_ratio", "friendly_fire",
                  "self_destruct", "pause", "rest", "players", "nope"]
        rests = ["string.rep('0', 632)", "string.rep('f', 632)", "string.rep('0', 631)", "'zz'",
                 "(tgg.match.new().rest)", "string.sub(tgg.match.new().rest, 1, 600) .. string.rep('9', 32)",
                 "string.rep('G', 632)"]
        def player():
            return "{kind = %s, character = %s, costume = %s, team = %s, cpu_level = %s}" % (
                self.number(), r.choice([self.text(), '"melee/fox"', '"melee/kirby"']), self.number(),
                self.number(), self.number())
        parts = []
        for f in r.sample(fields, r.randrange(1, len(fields))):
            if f == "rest":
                v = r.choice(rests)
            elif f == "players":
                v = r.choice(["{}", "{%s}" % ", ".join(player() for _ in range(r.randrange(0, 8))),
                              "{[7] = %s}" % player(), self.value(depth + 1)])
            elif f == "stage":
                v = r.choice([self.text(), '"melee/final-destination"', '"melee/battlefield"'])
            else:
                v = self.value(depth + 1, want=r.choice(["int", "bool", "float"]))
            parts.append(f"{f} = {v}")
        t = "{" + ", ".join(parts) + "}"
        return t if k != 4 else f"(function() local m = tgg.match.new() for k, v in {t} do m[k] = v end return m end)()"

    def call(self, c):
        """One protected use of call c, as a statement"""
        r = self.r
        name, kind = c["name"], c["kind"]
        params = c["params"]
        n = len(params) + r.choice([0, 0, 0, -1, 1, 3])
        args = [self.value(want=params[i] if i < len(params) else None) for i in range(max(n, 0))]
        if kind == "function":
            return f"pcall(tgg.{name}, {', '.join(args)})" if args else f"pcall(tgg.{name})"
        group, field = re.split(r"[.:]", name, maxsplit=1)
        h = self.handle(group) if group in self.handles and r.random() < 0.8 else self.value()
        if kind == "property":
            return f"pcall(function() local h = {h}; return h and h.{field} end)"
        # a method: self first
        return f"pcall(function() local h = {h}; return h and h:{field}({', '.join(args[1:])}) end)"


def handler_body(g, calls, struct_fields, params, rng, count):
    lines = []
    for i, p in enumerate(params):
        if p.startswith("struct:") and struct_fields.get(p[7:]):
            # Change the event's fields to anything, then leave some as they should be
            for _ in range(rng.randrange(3)):
                f = rng.choice(struct_fields[p[7:]] + ["nope", "__index"])
                lines.append(f"pcall(function() a{i + 1}.{f} = {g.value()} end)")
            lines.append(f"pcall(function() local _ = a{i + 1}.{rng.choice(struct_fields[p[7:]])} end)")
        elif p in g.handles:
            lines.append(f"pcall(function() local _ = a{i + 1} and a{i + 1}.x end)")
    for _ in range(count):
        lines.append(g.call(rng.choice(calls)))
    return lines


def state_shapes(g, rng):
    """Assignments that give state every shape it can and can't hold"""
    shapes = [
        "{}", "{1, 2, 3}", "{a = {b = {c = {d = {}}}}}", g.handle(), "string.rep('s', 70000)",
        "{[%s] = 1}" % g.handle(), "{[0.5] = 1, [-0.0] = 2}", "tostring(0/0)", "(0/0)",
        "(function() local t = {} for i = 1, 200 do t = {t} end return t end)()",
        "(function() local t = {} t.self = t return t end)()",
        "(function() local s = {} return {s, s} end)()", "function() end", "buffer.create(1)",
        "setmetatable({}, {})", "{[true] = false}", "(function() local t = {} for i = 1, 3000 do t[i] = i end return t end)()",
    ]
    out = []
    for _ in range(rng.randrange(1, 4)):
        key = rng.choice(["n", "t", "h", "s", "deep"])
        out.append(f"pcall(function() state.{key} = {rng.choice(shapes)} end)")
    return out


def posts(g, rng):
    """tgg.post of what it takes and doesn't: over 4 KB, past the 256 it keeps, a function"""
    if rng.random() < 0.5:
        return []
    shapes = [g.value(), g.table(), "state.n", "state", "string.rep('p', 5000)", "function() end",
              "(function() local t = {} t.self = t return t end)()"]
    out = [f"pcall(tgg.post, {rng.choice(shapes)})"]
    if rng.random() < 0.1:
        out.append("pcall(function() for i = 1, 300 do tgg.post(i) end end)")
    return out


def write_mod(out, seed, idx, data):
    rng = random.Random(f"{seed}-{idx}")
    calls, events, handles, consts, structs = data
    mod = f"fuzz-{seed}-{idx}"
    folder = os.path.join(out, mod)
    os.makedirs(os.path.join(folder, "scripts"), exist_ok=True)
    settings = [
        {"key": "flag", "label": "Flag", "default": True},
        {"key": "size", "label": "Size", "default": 20, "min": 10, "max": 40},
        {"key": "where", "label": "Where", "choices": ["A", "B"], "default": "A", "local": True},
    ]
    manifest = {"api": "tgg-melee/1", "id": mod, "name": f"Fuzz {seed} {idx}", "version": "0.1.0",
                "script": True, "settings": settings}
    with open(os.path.join(folder, "manifest.json"), "w") as f:
        json.dump(manifest, f, indent=2)
    per = rng.choice([4, 10, 25])
    for side in ("sim", "view"):
        g = Gen(rng, side, handles, consts)
        mine = [c for c in calls if c["side"] in (side, "both")]
        lines = ["--!nolint", 'local tgg = require("@tgg")',
                 "local state = tgg.state({ n = 0, t = {}, h = false, s = '', deep = {} })"]
        if side == "sim":
            # Shared screens: their code is shared, where the session's calls work
            for i in range(rng.randrange(3)):
                body = lambda: "; ".join(g.call(rng.choice(mine)) for _ in range(3))
                draw = f", draw = {g.value()}" if rng.random() < 0.2 else ""
                lines.append(f"pcall(tgg.screen.add, {g.text() if rng.random() < 0.3 else repr_shared(mod, i)}, "
                             f"{{title = {g.text()}, enter = function(from_match) {body()} end, "
                             f"frame = function() state.n += 1; {body()} end, leave = function() {body()} end{draw}}})")
        if side == "view":
            lines.append(f"local _ = tgg.settings.flag, tgg.settings.size, tgg.settings.where")
            # The sim's shared screens: drawn here, and opened (which only works from a menu)
            for i in range(rng.randrange(3)):
                extra = f", frame = {g.value()}" if rng.random() < 0.2 else ""
                lines.append(f"local shared{i} = select(2, pcall(tgg.screen.add, {repr_shared(mod, i)}, "
                             f"{{draw = function() {'; '.join(g.call(rng.choice(mine)) for _ in range(2))} end{extra}}}))")
                lines.append(f"tgg.on.frame(function() pcall(tgg.screen.open, shared{i}) end)")
            # Screens and menu entries are made while view.luau loads
            for i in range(rng.randrange(3)):
                lines.append(f"local screen{i} = select(2, pcall(tgg.screen.add, {g.text() if rng.random() < 0.5 else repr_id(mod, i)}, "
                             f"{{title = {g.text()}, enter = function() end, frame = function() "
                             f"{'; '.join(g.call(rng.choice(mine)) for _ in range(3))} end, "
                             f"draw = function() {'; '.join(g.call(rng.choice(mine)) for _ in range(3))} end, "
                             f"leave = {g.value()}}}))")
                lines.append(f"pcall(tgg.menu.add, {g.text() if rng.random() < 0.5 else repr_path(mod, i)}, "
                             f"{{label = {g.text()}, description = {g.text()}, after = {g.text()}, screen = screen{i}}})")
            lines.append(f"pcall(tgg.menu.change, {g.text()}, {g.table()})")
        lines += [g.call(rng.choice(mine)) for _ in range(rng.randrange(1, 6))]
        mine_events = [e for e, v in events.items() if v["side"] == side]
        chosen = rng.sample(mine_events, k=min(len(mine_events), rng.randrange(3, 9)))
        if side == "view" and "hud_draw" in mine_events and "hud_draw" not in chosen and rng.random() < 0.6:
            chosen.append("hud_draw")
        for ev in chosen:
            v = events[ev]
            params = v.get("params", [])
            args = ", ".join(f"a{i + 1}" for i in range(len(params)))
            body = handler_body(g, mine, structs, params, rng, per)
            if ev == "hud_draw":
                # First, before a line that faults the view can stop it
                body = g.burst(mine) + body
            if side == "sim":
                body += ["state.n += 1"] + state_shapes(g, rng) + posts(g, rng)
            elif rng.random() < 0.3:
                # A snapshot freed with its load pending, used after it's freed, and dropped
                body.append("pcall(function() local s = tgg.snapshot.save(); if s then "
                            "tgg.snapshot.load(s); tgg.snapshot.free(s); tgg.snapshot.load(s); "
                            "tgg.snapshot.free(s) end; local _ = tgg.snapshot.save() end)")
            how = "change" if v["change"] and rng.random() < 0.6 else "on"
            # A named handler: tgg-script check only follows calls written inside
            # tgg.on.<event>(function ... end), so the calls that don't work in this event
            # reach the runtime's check
            lines.append(f"local function on_{ev}({args})")
            lines += ["\t" + b for b in body]
            lines.append("end")
            lines.append(f"tgg.{how}.{ev}(on_{ev})")
        if side == "view" and rng.random() < 0.6:
            # The sim's posts, once each is final: change the value given, and call anything
            lines.append("local function on_posted(v)")
            lines.append("\tpcall(function() v.x = v end)")
            lines += ["\t" + b for b in handler_body(g, mine, structs, [], rng, per)]
            lines.append("end")
            lines.append("tgg.on.posted(on_posted)")
        with open(os.path.join(folder, "scripts", f"{side}.luau"), "w") as f:
            f.write("\n".join(lines) + "\n")
    return mod


def repr_id(mod, i):
    return lua_string(f"{mod}-s{i}")


def repr_shared(mod, i):
    return lua_string(f"{mod}-shared{i}")


def repr_path(mod, i):
    return lua_string(f"main/{mod}-{i}")


def main():
    out, seed, count = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
    data = load()
    for i in range(count):
        print(write_mod(out, seed, i, data))


if __name__ == "__main__":
    main()
