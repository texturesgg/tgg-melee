#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The curated layer's one table (curated.json) to everything made from it.

    gen.py MODS_DIR

Writes, each only when it changes:
  include/<file>               each header's declarations and constants: tgg/<name>.h, or
                               tgg/gen/<name>.h where a hand-written header includes it
  include/tgg/gen/reads.h      TGG_FIGHTER_READS(X): every fighter read, for the dump
  include/tgg/gen/write-events.h
                               the events each sim write may be called from, which the
                               port checks (the SDK doesn't ship it)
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

A header marked hand_written (tgg/draw.h, tgg/screen.h, ...) is written by hand and isn't
generated: the table describes its calls, structs, records and constants in the same
terms, with each call's C declaration made from its types required to be in the header,
and each declaration in the header required to be in the table. Their docs are the
header's own comments.
"""
import json
import os
import re
import sys
import textwrap

TYPES = {"int", "float", "bool", "string", "fighter", "player", "item", "void"}
HANDLES = ("fighter", "player", "item")
C_TYPE = {
    "int": "int",
    "float": "float",
    "bool": "int",
    "string": "const char*",
    "fighter": "tgg_fighter",
    "player": "tgg_player",
    "item": "tgg_item",
    "void": "void",
}


# The other types a call or field can have, for the hand-written headers' shapes
EXTRA_C = {
    "u8": "uint8_t",
    "u32": "uint32_t",
    "u64": "uint64_t",
    "i64": "int64_t",
    "size": "size_t",
    "color": "tgg_color",
    "rect": "tgg_rect",
    "image": "const tgg_image*",
    "snapshot": "tgg_snapshot*",
    "const snapshot": "const tgg_snapshot*",
    "match": "const tgg_match*",
    "user": "void*",
    "out int": "int*",
    "out string": "const char**",
    "out strings": "const char**",
    "text out": "char*",
}


def ctype(kind, table, name=None):
    """A type's C spelling; with `name`, as a declarator (a callback is a pointer to a
    function)"""
    def named(c):
        return c if name is None else f"{c} {name}"

    if kind in C_TYPE:
        return named(C_TYPE[kind])
    if kind in EXTRA_C:
        return named(EXTRA_C[kind])
    if kind.startswith("c:"):
        return named(kind[2:])
    base = kind.removeprefix("const ")
    if base.startswith("struct:"):
        key = base.split(":", 1)[1]
        if key not in table["structs"]:
            die(f"no struct {key}")
        c = table["structs"][key]["c"]
        return named(f"const {c}*" if kind.startswith("const ") else f"{c}*")
    if kind.startswith("callback:"):
        key = kind.split(":", 1)[1]
        cb = table.get("callbacks", {}).get(key)
        if cb is None:
            die(f"no callback {key}")
        params = ", ".join(ctype(k, table, n) for n, k in cb["params"]) or "void"
        return f"{ctype(cb['returns'], table)} (*{name or ''})({params})"
    die(f"unknown type {kind}")


def hand_written(table, header):
    return table["headers"][header].get("hand_written", False)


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
            if struct.get("hand_written"):
                ctype(field["type"], table)
            elif field["type"] not in TYPES - {"void"}:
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
        for key in ("name", "header", "returns", "params", "access", "phase", "since"):
            if key not in entry:
                die(f"{entry.get('name', '?')} has no {key}")
        if entry["header"] not in headers:
            die(f"{entry['name']}: no header {entry['header']}")
        if "doc" not in entry and not hand_written(table, entry["header"]):
            die(f"{entry['name']} has no doc")
        if entry["access"] not in ("read", "write"):
            die(f"{entry['name']}: access is read or write")
        if entry["phase"] not in ("sim", "present"):
            die(f"{entry['name']}: phase is sim or present")
        kinds = [entry["returns"]] + [k for _, k in entry["params"]]
        if hand_written(table, entry["header"]):
            for kind in kinds:
                ctype(kind, table)
                if kind.startswith("c:") and entry["script"] != "no":
                    die(f"{entry['name']}: a raw C type (c:) is for a call scripts don't get")
        else:
            if entry["returns"] not in TYPES:
                die(f"{entry['name']}: unknown type {entry['returns']}")
            for _, kind in entry["params"]:
                if kind not in TYPES - {"void"}:
                    die(f"{entry['name']}: unknown parameter type {kind}")
        check_write_events(table, entry)
        if entry["name"] in names:
            die(f"{entry['name']} twice")
        names.add(entry["name"])
    for group in table["constants"]:
        if group["header"] not in headers:
            die(f"{group['prefix']}: no header {group['header']}")


def sim_event_names(table):
    return [e["name"] for e in table["events"] if e["phase"] == "sim"]


def check_write_events(table, entry):
    """A sim write says which events it may be called from: event names, or "sim" for any
    sim event"""
    events = entry.get("events")
    if entry["access"] == "write" and entry["phase"] == "sim":
        if not events:
            die(f"{entry['name']}: a sim write lists the events it may be called from")
    elif events is not None:
        die(f"{entry['name']}: events are for a sim write")
    sim = sim_event_names(table)
    for name in events or []:
        if name != "sim" and name not in sim:
            die(f"{entry['name']}: {name} isn't a sim event")


def write_events(table, entry):
    """The events a sim write may be called from, as names"""
    events = entry.get("events", [])
    return sim_event_names(table) if "sim" in events else events


def marks_text(entry):
    marks = f"{entry['access']}, {entry['phase']}"
    if entry["access"] == "write" and not entry.get("gameplay", True):
        marks += ", never reaches a match"
    if entry.get("events"):
        marks += ", from " + (
            "any sim event" if "sim" in entry["events"] else ", ".join(entry["events"])
        )
    return marks


def signature(entry, table=None):
    if table is None:
        params = ", ".join(f"{C_TYPE[kind]} {name}" for name, kind in entry["params"]) or "void"
        return f"{C_TYPE[entry['returns']]} {entry['name']}({params})"
    params = ", ".join(ctype(kind, table, name) for name, kind in entry["params"]) or "void"
    return f"{ctype(entry['returns'], table)} {entry['name']}({params})"


def strip_c(text):
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", text, flags=re.S))


def declarations(text):
    """A header's function declarations, whitespace normalized, without the ;"""
    body = strip_c(text)
    body = re.sub(r"#define[^\n]*(\\\n[^\n]*)*", "", body)
    body = re.sub(r"typedef struct \w+ \{.*?\} \w+;", "", body, flags=re.S)
    body = re.sub(r"enum \{.*?\};", "", body, flags=re.S)
    found = re.findall(r"^[a-zA-Z][^;{}#]*?\([^;{}]*\)\s*;", body, flags=re.M)
    return {" ".join(d.split())[:-1].rstrip().replace("( ", "(").replace(" )", ")") for d in found}


def header_docs(text):
    """Each declared function's comment in a hand-written header: its first paragraph"""
    docs = {}
    for comment_text, decl in re.findall(r"/\*\*(.*?)\*/\s*\n([^;/]*?\()", text, flags=re.S):
        name = re.search(r"(\w+)\s*\($", decl.strip())
        if name:
            lines = [l.strip().lstrip("*").strip() for l in comment_text.strip().splitlines()]
            para = " ".join(l for l in lines if l and not l.startswith("See http"))
            docs[name.group(1)] = para
    return docs


def check_hand_written(table, mods):
    """Each hand-written header against the table: the calls, both ways; the structs' fields,
    the records and the constant groups are there"""
    for name, info in table["headers"].items():
        if not info.get("hand_written"):
            continue
        path = os.path.join(mods, "include", info["file"])
        with open(path, encoding="utf-8") as f:
            text = f.read()
        declared = declarations(text)
        described = {
            signature(e, table) for e in table["functions"] if e["header"] == name
        }
        for missing in sorted(described - declared):
            die(f"{info['file']} doesn't declare {missing}")
        for extra in sorted(declared - described):
            die(f"{info['file']} declares {extra}, which the table doesn't describe")
        plain = strip_c(text)
        for key, struct in table["structs"].items():
            match = re.search(rf"typedef struct {struct['c']} \{{(.*?)\}} {struct['c']};", plain, re.S)
            if not struct.get("hand_written") or match is None:
                continue
            for field in struct["fields"]:
                if not re.search(rf"\b{field['name']}\b", match.group(1)):
                    die(f"{struct['c']} in {info['file']} has no {field['name']}")
        for record in table.get("records", []):
            if record["header"] == name and not re.search(rf"#define {record['name']}\(", text):
                die(f"{info['file']} doesn't define {record['name']}")
        for group in table["constants"]:
            if group["header"] == name and group.get("hand_written"):
                if not re.search(rf"\b{group['prefix']}\w+\s*=", plain):
                    die(f"{info['file']} has no {group['prefix']}* constants")


def hand_written_constants(table, mods, group):
    info = table["headers"][group["header"]]
    with open(os.path.join(mods, "include", info["file"]), encoding="utf-8") as f:
        plain = strip_c(f.read())
    return re.findall(rf"\b({group['prefix']}\w+)\s*=\s*(\w+)", plain)


def header_text(name, table):
    guard = "TGG_" + table["headers"][name]["file"].upper().replace("/", "_").replace(".", "_")
    out = (
        "/* SPDX-License-Identifier: GPL-3.0-or-later */\n"
        "/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */\n"
        f"#ifndef {guard}\n#define {guard}\n\n"
    )
    def handle_in(kinds):
        return any(k in HANDLES or k.endswith(tuple(HANDLES)) for k in kinds)

    uses_handle = any(
        e["header"] == name and handle_in([e["returns"]] + [k for _, k in e["params"]])
        for e in table["functions"]
    ) or (name == "events" and any(
        f["type"] in HANDLES for s in table["structs"].values() for f in s["fields"]))
    includes = list(table["headers"][name].get("includes", []))
    if uses_handle and name != "handles" and "tgg/gen/handles.h" not in includes:
        includes.insert(0, "tgg/gen/handles.h")
    if name == "handles":
        includes.insert(0, "<stdint.h>")
    for include in includes:
        out += f"#include {include}\n" if include.startswith("<") else f"#include \"{include}\"\n"
    if includes:
        out += "\n"
    for group in table["constants"]:
        if group["header"] != name or group.get("hand_written"):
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
    if name == "handles":
        for kind, handle in table["handles"].items():
            out += comment(handle["doc"]) + f"typedef int32_t {handle['c']};\n"
            out += f"#define {handle['none']} (({handle['c']}) -1)\n\n"
    functions = [e for e in table["functions"] if e["header"] == name]
    if functions:
        out += "#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n"
        for entry in functions:
            marks = f"{marks_text(entry)}, since {entry['since']}"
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
        if struct.get("hand_written"):
            continue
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


def doc_text(table, mods):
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
        if info.get("hand_written"):
            out += "\nWritten by hand; the table describes it, and its comments are the docs.\n"
            with open(os.path.join(mods, "include", info["file"]), encoding="utf-8") as f:
                docs = header_docs(f.read())
        functions = [e for e in table["functions"] if e["header"] == name]
        if functions:
            out += "\n| Call | | Script | Since | |\n|---|---|---|---|---|\n"
            for e in functions:
                params = ", ".join(n for n, _ in e["params"])
                doc = " ".join((e.get("doc") or docs.get(e["name"], "")).split())
                marks = marks_text(e)
                out += f"| `{e['name']}({params})` | {marks} | {e['script']} | {e['since']} | {doc} |\n"
        if name == "handles":
            for kind, handle in table["handles"].items():
                out += f"\n- `{handle['c']}` ({kind}; `{handle['none']}` is none): {' '.join(handle['doc'].split())}"
            out += "\n"
        if name == "events":
            out += "\n| Event | | Script | What a subscriber may change |\n|---|---|---|---|\n"
            for e in table["events"]:
                fields = ", ".join(
                    f"`{f['name']}`" + ("" if f.get("gameplay", True) else " (never reaches a match)")
                    for _, f in changeable(e, table["structs"])
                )
                out += f"| `{e['name']}` | {e['phase']} | {e['script']} | {fields or '-'} |\n"
        for record in table.get("records", []):
            if record["header"] == name:
                out += f"\n`{record['name']}(...)`: a declaration (script: {record['script']}).\n"
        for group in table["constants"]:
            if group["header"] != name:
                continue
            if group.get("hand_written"):
                values = hand_written_constants(table, mods, group)
                sample = ", ".join(f"`{n}`" for n, _ in values[:6])
                out += f"\n`{group['prefix']}*`: {len(values)} names, from {sample} (script: {group['script']}).\n"
                continue
            doc = " ".join(group["doc"].split())
            out += f"\n`{group['prefix']}*`: {doc} {len(group['values'])} names"
            sample = ", ".join(f"`{group['prefix'] + v[0]}`" for v in group["values"][:6])
            out += f", from {sample}.\n"
    return out


def write_events_text(table):
    out = (
        "/* SPDX-License-Identifier: GPL-3.0-or-later */\n"
        "/* Written by mods/api/gen.py from mods/api/curated.json: edit the table. */\n"
        "#ifndef TGG_GEN_WRITE_EVENTS_H\n#define TGG_GEN_WRITE_EVENTS_H\n\n"
        "/* The events each sim write may be called from (host/curated.c checks) */\n"
    )
    for e in table["functions"]:
        if e.get("events"):
            names = ", ".join(f'"{n}"' for n in write_events(table, e))
            out += f"static const char* const tgg_events_for_{e['name']}[] = {{ {names}, 0 }};\n"
    return out + "\n#endif\n"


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


def script_name(entry, table):
    """What a call is to a script: ("property", "fighter.percent") for a read of a handle,
    ("method", "fighter:set_percent") for a write to one, ("function", "random") or
    ("function", "stage.camera_left") for the rest, in the namespace of its header. A call
    named for its whole header is that namespace's `current` when it takes nothing
    (tgg_mode: mode.current) and a function of its own when it takes something (tgg_random:
    random), with the header's other calls beside it (random_float)."""
    name = entry["name"][len("tgg_"):]
    header = entry["header"]
    params = entry.get("params", [])
    if header in HANDLES and params and params[0][1] == header and name.startswith(header + "_"):
        member = name[len(header) + 1:]
        if entry["access"] == "write":
            return "method", f"{header}:{member}"
        return "property", f"{header}.{member}"
    whole = next((e for e in table["functions"] if e["name"] == "tgg_" + header), None)
    flat = whole is not None and whole.get("params")
    if name == header:
        return "function", name if flat else f"{header}.current"
    if flat:
        return "function", name
    if name.startswith(header + "_"):
        return "function", f"{header}.{name[len(header) + 1:]}"
    return "function", f"{header}.{name}"


def gameplay(entry):
    """Whether a call can change a match: as the table marks it, and every sim write"""
    if "gameplay" in entry:
        return bool(entry["gameplay"])
    return entry["access"] == "write" and entry["phase"] == "sim"


def script_list_text(table):
    """The names scripts can use (mods/src/script.cpp's lister): each call scripts get, and
    each event, with where it runs and whether it changes a match"""
    out = [
        "/* Made by mods/api/gen.py from curated.json: don't edit. */\n",
        "/* TGG_SCRIPT_CALL(kind, name, C name, side, gameplay, since):\n",
        " * side is \"sim\", \"view\" or \"both\" */\n",
    ]
    for e in table["functions"]:
        side = e.get("script", "no")
        if side == "no":
            continue
        kind, name = script_name(e, table)
        out.append(
            f'TGG_SCRIPT_CALL({kind}, "{name}", "{e["name"]}", "{side}", '
            f'{int(gameplay(e))}, "{e["since"]}")\n'
        )
    out.append("/* TGG_SCRIPT_EVENT(name, side, changeable, gameplay) */\n")
    structs = table["structs"]
    for e in table["events"]:
        side = e.get("script", "no")
        if side == "no":
            continue
        fields = changeable(e, structs)
        changes = int(bool(fields))
        plays = int(e["phase"] == "sim" and any(f.get("gameplay", True) for _, f in fields))
        out.append(f'TGG_SCRIPT_EVENT("{e["name"]}", "{side}", {changes}, {plays})\n')
    return "".join(out)


def script_events_text(table):
    """The C side of each event scripts can watch (mods/src/script_events.c): its arguments
    handed to the script runtime one by one. A struct argument is nil for now."""
    out = ["/* Made by mods/api/gen.py from curated.json: don't edit. */\n"]
    structs = table["structs"]
    for e in table["events"]:
        if e.get("script", "no") == "no":
            continue
        params = ", ".join(f"{param_c(kind, structs)} {name}" for name, kind in e["params"]) or "void"
        pushes = []
        for name, kind in e["params"]:
            if kind in HANDLES:
                pushes.append(f'tgg_script_arg_handle("{kind}", {name});')
            elif kind == "bool":
                pushes.append(f"tgg_script_arg_bool({name});")
            elif kind in ("int", "float"):
                pushes.append(f"tgg_script_arg_number({name});")
            else:
                pushes.append(f"(void) {name}; tgg_script_arg_nil();")
        out.append(f'TGG_SCRIPT_ON({e["name"]}, ({params}), {{ {" ".join(pushes)} }})\n')
    return "".join(out)


def main():
    mods = sys.argv[1]
    with open(os.path.join(mods, "api", "curated.json"), encoding="utf-8") as f:
        table = json.load(f)
    check(table)
    check_hand_written(table, mods)
    for name in table["headers"]:
        if hand_written(table, name):
            continue
        path = table["headers"][name]["file"]
        write(os.path.join(mods, "include", path), header_text(name, table))
    write(os.path.join(mods, "include", "tgg", "gen", "reads.h"), reads_text(table))
    write(os.path.join(mods, "include", "tgg", "gen", "write-events.h"), write_events_text(table))
    files = [info["file"] for info in table["headers"].values() if not info.get("hand_written")]
    files += ["tgg/gen/reads.h"]
    write(os.path.join(mods, "api", "headers.txt"), "".join(f + "\n" for f in files))
    write(
        os.path.join(mods, "api", "exports.txt"),
        "".join(e["name"] + "\n" for e in table["functions"]),
    )
    write(os.path.join(mods, "api", "sim-writes.txt"), sim_writes_text(table, mods))
    write(os.path.join(mods, "src", "script_list.inc"), script_list_text(table))
    write(os.path.join(mods, "src", "script_events.inc"), script_events_text(table))
    write(os.path.join(mods, "..", "docs", "curated.md"), doc_text(table, mods))


main()
