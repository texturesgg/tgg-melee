#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The curated layer's one table (curated.json) to everything made from it.

    gen.py MODS_DIR

Writes, each only when it changes:
  include/<file>               each header's declarations and constants: tgg/<name>.h, or
                               tgg/gen/<name>.h where a hand-written header includes it
  include/tgg/gen/reads.h      TGG_FIGHTER_READS(X): every fighter read, for the dump
  api/exports.txt              the functions the port exports for the table
  api/headers.txt              the headers it writes, which the SDK ships
  api/sim-writes.txt           what changes the simulation, which the SDK ships and a mod's
                               build matches against what the mod uses: "call <function>"
                               for the table's sim writes and the other calls the table
                               lists, "event <name>" for each SIM event whose argument a
                               subscriber can change (tgg/events.h, tgg/game/events.h)
  ../docs/curated.md           the reference page

The implementation is host/curated.c in the port, against the game's own
fields. Run by the port's CMake whenever the table or this script changes.
"""
import json
import os
import re
import sys
import textwrap

TYPES = {"int", "float", "bool", "string", "fighter", "void"}
C_TYPE = {
    "int": "int",
    "float": "float",
    "bool": "int",
    "string": "const char*",
    "fighter": "tgg_fighter",
    "void": "void",
}


def die(message):
    sys.exit(f"curated.json: {message}")


def write(path, text):
    try:
        with open(path, encoding="utf-8") as f:
            if f.read() == text:
                return
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def comment(text, indent=""):
    lines = []
    for paragraph in text.strip().split("\n"):
        lines += textwrap.wrap(paragraph, 76 - len(indent), break_on_hyphens=False) or [""]
    if len(lines) == 1 and len(lines[0]) < 70:
        return f"{indent}/** {lines[0]} */\n"
    out = f"{indent}/**\n"
    for line in lines:
        out += f"{indent} * {line}".rstrip() + "\n"
    return out + f"{indent} */\n"


SCRIPT = ("sim", "view", "both", "no")
PARAM_TYPES = {"int", "float", "fighter", "match"}


def param_c(kind, structs):
    """An event parameter's C type: a TYPES name, `match`, or `[const ]struct:<key>`"""
    if kind == "match":
        return "const tgg_match*"
    const = kind.startswith("const ")
    if kind.removeprefix("const ").startswith("struct:"):
        c = structs[kind.split(":", 1)[1]]["c"]
        return f"const {c}*" if const else f"{c}*"
    return C_TYPE[kind]


def check_events(table):
    structs = table.get("structs", {})
    for key, struct in structs.items():
        for field in struct["fields"]:
            if field["type"] not in TYPES - {"void"}:
                die(f"{struct['c']}.{field['name']}: unknown type {field['type']}")
            if "gameplay" in field and not field.get("change"):
                die(f"{struct['c']}.{field['name']}: gameplay is for a field a subscriber changes")
    names = set()
    for event in table.get("events", []):
        for key in ("name", "phase", "params", "summary", "doc", "script"):
            if key not in event:
                die(f"event {event.get('name', '?')} has no {key}")
        if event["phase"] not in ("sim", "present"):
            die(f"event {event['name']}: phase is sim or present")
        if event["script"] not in SCRIPT:
            die(f"event {event['name']}: script is one of {', '.join(SCRIPT)}")
        for _, kind in event["params"]:
            base = kind.removeprefix("const ")
            if base.startswith("struct:"):
                if base.split(":", 1)[1] not in structs:
                    die(f"event {event['name']}: no struct {base}")
            elif kind not in PARAM_TYPES:
                die(f"event {event['name']}: unknown parameter type {kind}")
        if event["name"] in names:
            die(f"event {event['name']} twice")
        names.add(event["name"])


def changeable(event, structs):
    """The fields a subscriber may change, as (struct, field)"""
    out = []
    for _, kind in event["params"]:
        if kind.startswith("struct:"):
            struct = structs[kind.split(":", 1)[1]]
            out += [(struct, f) for f in struct["fields"] if f.get("change")]
    return out


def check(table):
    headers = table["headers"]
    check_events(table)
    names = set()
    for entry in table["functions"]:
        if entry.get("script") not in SCRIPT:
            die(f"{entry.get('name', '?')}: script is one of {', '.join(SCRIPT)}")
        if "gameplay" in entry and entry.get("access") != "write":
            die(f"{entry['name']}: gameplay is for a write")
        for key in ("name", "header", "returns", "params", "access", "phase", "since", "doc"):
            if key not in entry:
                die(f"{entry.get('name', '?')} has no {key}")
        if entry["header"] not in headers:
            die(f"{entry['name']}: no header {entry['header']}")
        if entry["access"] not in ("read", "write"):
            die(f"{entry['name']}: access is read or write")
        if entry["phase"] not in ("sim", "present"):
            die(f"{entry['name']}: phase is sim or present")
        if entry["returns"] not in TYPES:
            die(f"{entry['name']}: unknown type {entry['returns']}")
        for _, kind in entry["params"]:
            if kind not in TYPES - {"void"}:
                die(f"{entry['name']}: unknown parameter type {kind}")
        if entry["name"] in names:
            die(f"{entry['name']} twice")
        names.add(entry["name"])
    for group in table["constants"]:
        if group["header"] not in headers:
            die(f"{group['prefix']}: no header {group['header']}")


def signature(entry):
    params = ", ".join(f"{C_TYPE[kind]} {name}" for name, kind in entry["params"]) or "void"
    return f"{C_TYPE[entry['returns']]} {entry['name']}({params})"


def header_text(name, table):
    guard = "TGG_" + table["headers"][name]["file"].upper().replace("/", "_").replace(".", "_")
    out = (
        "/* SPDX-License-Identifier: GPL-3.0-or-later */\n"
        "/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */\n"
        f"#ifndef {guard}\n#define {guard}\n\n"
    )
    uses_fighter = any(
        e["header"] == name
        and (e["returns"] == "fighter" or any(k == "fighter" for _, k in e["params"]))
        for e in table["functions"]
    )
    includes = list(table["headers"][name].get("includes", []))
    if uses_fighter and name != "fighter":
        includes.insert(0, "tgg/fighter.h")
    for include in includes:
        out += f"#include \"{include}\"\n"
    if includes:
        out += "\n"
    for group in table["constants"]:
        if group["header"] != name:
            continue
        if any(len(v) > 2 for v in group["values"]):
            # The group's doc for people; each value carries its own
            out += comment(group["doc"]).replace("/**", "/*", 1)
        else:
            out += comment(group["doc"])
        width = max(len(group["prefix"] + v[0]) for v in group["values"])
        for value in group["values"]:
            if len(value) > 2:
                out += comment(value[2])
            out += f"#define {group['prefix'] + value[0]:<{width}} {value[1]}\n"
        out += "\n"
    if name == "events":
        out += events_text(table)
    functions = [e for e in table["functions"] if e["header"] == name]
    if functions:
        out += "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n"
        for entry in functions:
            marks = f"{entry['access']}, {entry['phase']}, since {entry['since']}"
            if entry["access"] == "write" and not entry.get("gameplay", True):
                marks += ", never reaches a match"
            out += comment(f"{entry['doc'].strip()}\n({marks})")
            out += signature(entry) + ";\n\n"
        out += "#ifdef __cplusplus\n}\n#endif\n\n"
    return out + "#endif\n"


EVENTS_URL = "https://textures.gg/docs/mods/latest/events#"


def events_text(table):
    """The structs events pass, TGG_EVENT_LIST and each event's subscriber type"""
    structs = table["structs"]
    out = ""
    for key, struct in structs.items():
        out += comment(struct["doc"]) + f"typedef struct {struct['c']} {{\n"
        fields = struct["fields"]
        i = 0
        while i < len(fields):
            # Neighbors with the same type and doc share a line: float x, y;
            j = i + 1
            while j < len(fields) and fields[j]["type"] == fields[i]["type"] and fields[j]["doc"] == fields[i]["doc"]:
                j += 1
            doc = fields[i]["doc"]
            if any(f.get("change") for f in fields[i:j]) and not any(
                f.get("gameplay", True) for f in fields[i:j] if f.get("change")
            ):
                doc += " Changing it never reaches a match."
            out += comment(doc, "    ")
            names = ", ".join(f["name"] for f in fields[i:j])
            out += f"    {C_TYPE[fields[i]['type']]} {names};\n"
            i = j
        out += f"}} {struct['c']};\n\n"

    def params_c(event):
        return ", ".join(f"{param_c(k, structs)} {n}" for n, k in event["params"]) or "void"

    out += comment(
        "Every event: its phase, name, parameters and arguments, for the port's emitters and "
        "checks. The events are documented on their tgg_event_<name>_fn types and in the docs.\n"
        f"See {EVENTS_URL}every-event"
    )
    lines = ["#define TGG_EVENT_LIST(X)"]
    events = table["events"]
    for event in events:
        wrapped = textwrap.wrap(event["summary"], 70, break_on_hyphens=False)
        if len(wrapped) == 1:
            lines.append(f"    /* {wrapped[0]} */")
        else:
            lines.append(f"    /* {wrapped[0]}")
            lines += [f"     * {w}" for w in wrapped[1:-1]]
            lines.append(f"     * {wrapped[-1]} */")
        args = ", ".join(n for n, _ in event["params"])
        lines.append(f"    X({event['phase'].upper()}, {event['name']}, ({params_c(event)}), ({args}))")
    width = max(len(l) for l in lines) + 1
    out += "".join(f"{l:<{width}}\\\n" for l in lines[:-1]) + lines[-1] + "\n\n"
    out += (
        "/*\n * One documented type per event: what TGG_ON checks a subscriber against, in\n"
        " * the order of TGG_EVENT_LIST. A subscriber is a function of the type. SIM\n"
        " * events run again when frames are re-run; PRESENT events don't.\n */\n\n"
    )
    for event in events:
        text = event["doc"].strip()
        doc = f"Event `{event['name']}` ({event['phase'].upper()}): {text[0].lower()}{text[1:]}"
        if "See https://" not in doc:
            doc += f"\nSee {EVENTS_URL}{event['name']}"
        out += comment(doc)
        out += f"typedef void tgg_event_{event['name']}_fn({params_c(event)});\n\n"
    return out


def reads_text(table):
    out = (
        "/* SPDX-License-Identifier: GPL-3.0-or-later */\n"
        "/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */\n"
        "#ifndef TGG_GEN_READS_H\n#define TGG_GEN_READS_H\n\n"
        "/* Every read that takes a fighter alone, as X(name, type): the golden\n"
        " * dump calls each for every fighter on every frame. */\n"
        "#define TGG_FIGHTER_READS(X) \\\n"
    )
    reads = [
        e
        for e in table["functions"]
        if e["access"] == "read"
        and [k for _, k in e["params"]] == ["fighter"]
        and e["returns"] in ("int", "float", "bool", "string", "fighter")
    ]
    for entry in reads:
        out += f"    X({entry['name']}, {entry['returns']}) \\\n"
    return out + "\n\n#endif\n"


def doc_text(table):
    out = (
        "# The curated layer\n\n"
        "The game's state under the API's own names: what a fighter is doing, the mode and\n"
        "scene, the stage, the controllers, the save. These are stable tier\n"
        "([tiers](tiers.md)): their meaning holds across updates of the game's code. The\n"
        "page is made from `mods/api/curated.json`, as the headers are.\n\n"
        "Each call is a **read** or a **write**, and **sim** (part of the game's\n"
        "simulation: call it from simulation code, and a write changes the match) or\n"
        "**present** (what's shown; never changes the match). The build records which sim\n"
        "writes a mod uses ([package format](package-format.md#manifest)).\n"
    )
    for name, info in table["headers"].items():
        public = info.get("public", info["file"])
        out += f"\n## `{public}`\n\n{info['doc'].strip()}\n"
        functions = [e for e in table["functions"] if e["header"] == name]
        if functions:
            out += "\n| Call | | Script | Since | |\n|---|---|---|---|---|\n"
            for e in functions:
                params = ", ".join(n for n, _ in e["params"])
                doc = " ".join(e["doc"].split())
                marks = f"{e['access']}, {e['phase']}"
                if e["access"] == "write" and not e.get("gameplay", True):
                    marks += ", never reaches a match"
                out += f"| `{e['name']}({params})` | {marks} | {e['script']} | {e['since']} | {doc} |\n"
        if name == "events":
            out += "\n| Event | | Script | What a subscriber may change |\n|---|---|---|---|\n"
            for e in table["events"]:
                fields = ", ".join(
                    f"`{f['name']}`" + ("" if f.get("gameplay", True) else " (never reaches a match)")
                    for _, f in changeable(e, table["structs"])
                )
                out += f"| `{e['name']}` | {e['phase']} | {e['script']} | {fields or '-'} |\n"
        for group in table["constants"]:
            if group["header"] != name:
                continue
            doc = " ".join(group["doc"].split())
            out += f"\n`{group['prefix']}*`: {doc} {len(group['values'])} names"
            sample = ", ".join(f"`{group['prefix'] + v[0]}`" for v in group["values"][:6])
            out += f", from {sample}.\n"
    return out


def sim_events(mods):
    """The game tier's SIM events with a parameter a subscriber writes through: a pointer that
    isn't const (the stable tier's events are in the table)."""
    found = []
    for header in ("tgg/game/events.h",):
        with open(os.path.join(mods, "include", header), encoding="utf-8") as f:
            text = f.read()
        for name, params in re.findall(r"X\(SIM,\s*(\w+),\s*\(([^)]*)\)", text):
            for param in params.split(","):
                if "*" in param and not re.match(r"\s*const\b", param):
                    found.append(name)
                    break
    return found


def sim_writes_text(table, mods):
    """The calls and events marked gameplay, and the game tier's SIM events with a writable
    argument"""
    calls = [
        e["name"]
        for e in table["functions"]
        if e["access"] == "write" and e.get("gameplay", True)
    ]
    calls += table.get("sim_writes_elsewhere", [])
    structs = table["structs"]
    events = [
        e["name"]
        for e in table["events"]
        if any(f.get("gameplay", True) for _, f in changeable(e, structs))
    ]
    events += sim_events(mods)
    return "".join(f"call {c}\n" for c in calls) + "".join(f"event {e}\n" for e in events)


def main():
    mods = sys.argv[1]
    with open(os.path.join(mods, "api", "curated.json"), encoding="utf-8") as f:
        table = json.load(f)
    check(table)
    for name in table["headers"]:
        path = table["headers"][name]["file"]
        write(os.path.join(mods, "include", path), header_text(name, table))
    write(os.path.join(mods, "include", "tgg", "gen", "reads.h"), reads_text(table))
    files = [info["file"] for info in table["headers"].values()] + ["tgg/gen/reads.h"]
    write(os.path.join(mods, "api", "headers.txt"), "".join(f + "\n" for f in files))
    write(
        os.path.join(mods, "api", "exports.txt"),
        "".join(e["name"] + "\n" for e in table["functions"]),
    )
    write(os.path.join(mods, "api", "sim-writes.txt"), sim_writes_text(table, mods))
    write(os.path.join(mods, "..", "docs", "curated.md"), doc_text(table))


main()
