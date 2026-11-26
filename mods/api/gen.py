#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""The curated layer's one table (curated.json) to everything made from it.

    gen.py MODS_DIR

Writes, each only when it changes:
  include/<file>               each header's declarations and constants: tgg/<name>.h, or
                               tgg/gen/<name>.h where a hand-written header includes it
  include/tgg/gen/reads.h      TGG_FIGHTER_READS(X): every fighter read, for the dump (a
                               read marked "dump": false, such as the fighter's slot, is left out)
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
  ../docs/reference/curated.md the reference page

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
    "mut match": "tgg_match*",
    "user": "void*",
    "out int": "int*",
    "out float": "float*",
    "points": "const float*",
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


API_MAJOR = 1


def since_minor(since, what):
    """The minor of a "1.N" since, which the generated headers gate on"""
    m = re.fullmatch(r"(\d+)\.(\d+)", since or "")
    if not m or int(m.group(1)) != API_MAJOR:
        die(f"{what}: since is \"{API_MAJOR}.<minor>\", not {since!r}")
    return int(m.group(2))


def gated(text, since, what="", experimental=False):
    """`text` for a mod built for a target minor at or past `since` (tgg/version.h), and,
    for an experimental entry, only with TGG_EXPERIMENTAL"""
    minor = since_minor(since, what)
    if minor:
        text = f"#if TGG_API_TARGET_MINOR >= {minor}\n{text}#endif\n"
    if experimental:
        text = f"#if defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME)\n{text}#endif\n"
    return text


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
        lines += textwrap.wrap(paragraph, 76 - len(indent), break_on_hyphens=False, break_long_words=False) or [""]
    if len(lines) == 1 and len(lines[0]) < 70:
        return f"{indent}/** {lines[0]} */\n"
    out = f"{indent}/**\n"
    for line in lines:
        out += f"{indent} * {line}".rstrip() + "\n"
    return out + f"{indent} */\n"


SCRIPT = ("sim", "view", "both", "no")
PARAM_TYPES = {"int", "float", "fighter", "player", "match"}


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
            if struct.get("luau_only"):
                kind = field["type"]
                if kind.startswith("list:"):
                    if kind[5:] not in structs:
                        die(f"{key}.{field['name']}: no struct {kind[5:]}")
                elif kind not in TYPES - {"void"}:
                    die(f"{key}.{field['name']}: unknown type {kind}")
                continue
            if struct.get("hand_written"):
                ctype(field["type"], table)
            elif field["type"] not in TYPES - {"void"}:
                die(f"{struct['c']}.{field['name']}: unknown type {field['type']}")
            if "gameplay" in field and not field.get("change"):
                die(f"{struct['c']}.{field['name']}: gameplay is for a field a subscriber changes")
    for key, struct in structs.items():
        if struct.get("hand_written"):
            continue
        last = 0
        for field in struct["fields"]:
            minor = since_minor(field.get("since"), f"{key}.{field['name']}")
            if minor < last:
                die(f"{key}.{field['name']}: a struct only grows at the end, so its fields' since never goes down")
            last = minor
    names = set()
    for event in table.get("events", []):
        for key in ("name", "phase", "params", "summary", "doc", "script", "since"):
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


def script_changeable(event, structs):
    """The fields a script's tgg.change handler may change: none where the table says
    "script_change": false (advance: a view reads it, and holding frames stays native)"""
    return changeable(event, structs) if event.get("script_change", True) else []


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
        if "gameplay" in entry and entry.get("access") != "write" and entry.get("phase") != "shared":
            die(f"{entry['name']}: gameplay is for a write or a shared call")
        for key in ("name", "header", "returns", "params", "access", "phase", "since"):
            if key not in entry:
                die(f"{entry.get('name', '?')} has no {key}")
        if entry["header"] not in headers:
            die(f"{entry['name']}: no header {entry['header']}")
        if "doc" not in entry and not hand_written(table, entry["header"]):
            die(f"{entry['name']} has no doc")
        if entry["access"] not in ("read", "write"):
            die(f"{entry['name']}: access is read or write")
        if entry["phase"] not in ("sim", "present", "shared"):
            die(f"{entry['name']}: phase is sim, present or shared")
        if entry["phase"] == "shared" and entry["script"] == "view":
            die(f"{entry['name']}: a shared call is for sim.luau's shared screens")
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
        since_minor(group.get("since"), group["prefix"])
    for entry in table["functions"]:
        since_minor(entry["since"], entry["name"])
    for event in table["events"]:
        since_minor(event["since"], event["name"])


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
    for comment_text, decl in re.findall(r"/\*\*((?:(?!\*/).)*)\*/\s*\n([^;/]*?\()", text, flags=re.S):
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
            if struct.get("luau_only"):
                continue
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
    """A hand-written group's names and values, from its header, or the "file" the group
    names when another header declares them (TGG_PLAYER_* in tgg/match.h)"""
    path = group.get("file") or table["headers"][group["header"]]["file"]
    with open(os.path.join(mods, "include", path), encoding="utf-8") as f:
        plain = strip_c(f.read())
    found = re.findall(rf"\b({group['prefix']}\w+)\s*=\s*(\w+)", plain)
    if not found:
        die(f"{path} has no {group['prefix']}* constants")
    return found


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
    includes.insert(0, "tgg/version.h")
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
        text = ""
        for value in group["values"]:
            if len(value) > 2:
                text += comment(value[2])
            text += f"#define {group['prefix'] + value[0]:<{width}} {value[1]}\n"
        out += gated(text, group["since"], group["prefix"]) + "\n"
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
            if entry.get("experimental"):
                marks += ", experimental"
            text = comment(f"{entry['doc'].strip()}\n({marks})") + signature(entry) + ";\n"
            out += gated(text, entry["since"], entry["name"], entry.get("experimental", False)) + "\n"
        out += "#ifdef __cplusplus\n}\n#endif\n\n"
    return out + "#endif\n"


EVENTS_URL = "https://textures.gg/docs/mods/latest/reference/events#"


def events_text(table):
    """The structs events pass, TGG_EVENT_LIST and each event's subscriber type"""
    structs = table["structs"]
    out = ""
    for key, struct in structs.items():
        if struct.get("hand_written") or struct.get("luau_only"):
            continue
        out += comment(struct["doc"]) + f"typedef struct {struct['c']} {{\n"
        fields = struct["fields"]
        i = 0
        while i < len(fields):
            # Neighbors with the same type, doc and since share a line: float x, y;
            j = i + 1
            while j < len(fields) and fields[j]["type"] == fields[i]["type"] and fields[j]["doc"] == fields[i]["doc"] \
                    and fields[j]["since"] == fields[i]["since"]:
                j += 1
            doc = fields[i]["doc"]
            if any(f.get("change") for f in fields[i:j]) and not any(
                f.get("gameplay", True) for f in fields[i:j] if f.get("change")
            ):
                doc += " Changing it never reaches a match."
            names = ", ".join(f["name"] for f in fields[i:j])
            # A field a newer minor added is left out for a mod built for an older one: the
            # struct it sees is the start of the port's, which only grows at the end
            out += gated(comment(doc, "    ") + f"    {C_TYPE[fields[i]['type']]} {names};\n",
                         fields[i]["since"], f"{key}.{fields[i]['name']}")
            i = j
        out += f"}} {struct['c']};\n\n"

    out += comment(
        "Every event: its phase, name, parameters and arguments, for the port's emitters and "
        "checks. The events are documented on their tgg_event_<name>_fn types and in the docs.\n"
        f"See {EVENTS_URL}every-event"
    )
    events = table["events"]
    # A mod built for an older minor sees only the events it had, and the experimental
    # ones only with TGG_EXPERIMENTAL
    stable = [e for e in events if not e.get("experimental")]
    groups = [(f"TGG_EVENT_LIST_1_{m}", m, False,
               [e for e in stable if since_minor(e["since"], e["name"]) == m])
              for m in sorted({since_minor(e["since"], e["name"]) for e in stable})]
    experimental = [e for e in events if e.get("experimental")]
    if experimental:
        groups.append(("TGG_EVENT_LIST_EXPERIMENTAL", 0, True, experimental))
    if len(groups) == 1 and not groups[0][1]:
        out += list_lines(table, groups[0][3], "TGG_EVENT_LIST")
    else:
        for macro, minor, exp, members in groups:
            text = list_lines(table, members, macro)
            if minor or exp:
                cond = (f"TGG_API_TARGET_MINOR >= {minor}" if minor else "") + \
                    (" && " if minor and exp else "") + \
                    ("(defined(TGG_EXPERIMENTAL) || defined(TGG_RUNTIME))" if exp else "")
                out += f"#if {cond}\n{text}#else\n#define {macro}(X)\n#endif\n"
            else:
                out += text
        out += "#define TGG_EVENT_LIST(X) " + " ".join(f"{g[0]}(X)" for g in groups) + "\n\n"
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
        out += gated(comment(doc) + f"typedef void tgg_event_{event['name']}_fn({params_c(event, structs)});\n",
                     event["since"], event["name"], event.get("experimental", False)) + "\n"
    return out


def params_c(event, structs):
    return ", ".join(f"{param_c(k, structs)} {n}" for n, k in event["params"]) or "void"


def list_lines(table, events, macro):
    structs = table["structs"]
    lines = [f"#define {macro}(X)"]
    for event in events:
        wrapped = textwrap.wrap(event["summary"], 70, break_on_hyphens=False)
        if len(wrapped) == 1:
            lines.append(f"    /* {wrapped[0]} */")
        else:
            lines.append(f"    /* {wrapped[0]}")
            lines += [f"     * {w}" for w in wrapped[1:-1]]
            lines.append(f"     * {wrapped[-1]} */")
        args = ", ".join(n for n, _ in event["params"])
        lines.append(f"    X({event['phase'].upper()}, {event['name']}, ({params_c(event, structs)}), ({args}))")
    width = max(len(l) for l in lines) + 1
    return "".join(f"{l:<{width}}\\\n" for l in lines[:-1]) + lines[-1] + "\n\n"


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
        and e.get("dump", True)
        and [k for _, k in e["params"]] == ["fighter"]
        and e["returns"] in ("int", "float", "bool", "string", "fighter")
    ]
    for entry in reads:
        out += f"    X({entry['name']}, {entry['returns']}) \\\n"
    return out + "\n\n#endif\n"


def doc_text(table, mods):
    out = (
        "---\n"
        "title: The curated layer\n"
        "label: Curated API\n"
        "description: Every stable read, write, event, and constant in the mod API, with Luau and C names side by side.\n"
        "---\n\n"
        "# The curated layer\n\n"
        "The game's state under the API's own names: what a fighter is doing, the mode and\n"
        "scene, the stage, the controllers, the save. These are stable tier\n"
        "([tiers](../native/tiers.md)): their meaning holds across updates of the game's code. The\n"
        "page is made from `mods/api/curated.json`, as the headers are.\n\n"
        "Each call is a **read** or a **write**, and **sim** (part of the game's\n"
        "simulation: call it from simulation code, and a write changes the match) or\n"
        "**present** (what's shown; never changes the match), or **shared** (a shared\n"
        "screen's code, which runs in step on every game in a session and decides what's\n"
        "played). The build records which sim writes a mod uses\n"
        "([package format](../native/package-format.md#manifest)).\n\n"
        "The Script column is each call's name for script mods ([sim and view](../concepts/sim-and-view.md)): a handle's\n"
        "read is a property (`fighter.percent`), its write a method (`fighter:set_percent`).\n"
        "\"with views\" marks a call scripts get once views are in.\n"
    )
    for name, info in table["headers"].items():
        header = name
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
                script = "no"
                if scripted(e):
                    kind, name = script_name(e, table)
                    shown = name if kind != "function" else "tgg." + name
                    script = f"`{shown}`" + ("" if e["script"] == "both" else f" ({e['script']} only)")
                    if not bound(e) and e["name"] not in ADAPTED:
                        script += ", with views"
                out += f"| `{e['name']}({params})` | {marks} | {script} | {e['since']} | {doc} |\n"
        for key, struct in table["structs"].items():
            if struct.get("luau_only") and header == "match":
                out += f"\n`{struct['luau']}` (scripts): {' '.join(struct['doc'].split())}\n\n"
                out += "| Field | Type | |\n|---|---|---|\n"
                for f in struct["fields"]:
                    out += f"| `{f['name']}` | {luau_field_type(f['type'], f)} | {' '.join(f['doc'].split())} |\n"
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
                script = "no"
                if scripted(e):
                    script = f"`tgg.on.{e['name']}`" + (f", `tgg.change.{e['name']}`" if fields else "")
                    script += f" ({e['script']}.luau)"
                out += f"| `{e['name']}` | {e['phase']} | {script} | {fields or '-'} |\n"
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
    argument. Not the shared calls: a native mod's call can't tell a shared screen's code from
    any other, and closing its own screen doesn't make a mod gameplay"""
    calls = [
        e["name"]
        for e in table["functions"]
        if e["access"] == "write" and e.get("gameplay", True) and e["phase"] != "shared"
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
    ("method", "fighter:set_percent") for a write to one or a read that takes more, ("function", "random") or
    ("function", "stage.camera_left") for the rest, in the namespace of its header. A call
    named for its whole header is that namespace's `current` when it takes nothing
    (tgg_mode: mode.current) and a function of its own when it takes something (tgg_random:
    random), with the header's other calls beside it (random_float). The table's "script_name"
    names one otherwise (tgg_in_match: in_match)."""
    if "script_name" in entry:
        return "function", entry["script_name"]
    name = entry["name"][len("tgg_"):]
    header = entry["header"]
    params = entry.get("params", [])
    if header in HANDLES and params and params[0][1] == header and name.startswith(header + "_"):
        member = name[len(header) + 1:]
        if entry["access"] == "write" or len(params) > 1:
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
    """Whether a call can change a match: as the table marks it, every sim write, and every
    shared call (shared screens decide what's played)"""
    if "gameplay" in entry:
        return bool(entry["gameplay"])
    return entry["phase"] == "shared" or (entry["access"] == "write" and entry["phase"] == "sim")


def script_gameplay(entry):
    """TGG_SCRIPT_CALL's gameplay: 1, 2 only when sim.luau uses it (a shared call, which
    view.luau's screens use offline), or 0"""
    if not gameplay(entry):
        return 0
    return 2 if entry["phase"] == "shared" and entry["script"] == "both" else 1


def script_where(table, entry):
    """TGG_SCRIPT_CALL's where, for sim.luau: "shared" for a shared screen's code, the events a
    sim write may be called from ("sim" for any), or "" for anywhere"""
    if entry["phase"] == "shared":
        return "shared"
    if entry.get("events"):
        return "sim" if "sim" in entry["events"] else ",".join(entry["events"])
    return ""


# ---- Scripts (docs/scripts.md) ----------------------------------------------------------

# The types the generated bindings take and give; a call with any other type (a color, a
# callback, a struct) comes with its own adapter, not from here
SIMPLE = {"int", "float", "bool", "string", "fighter", "player", "item", "void"}
HANDLE_TAG = {"fighter": 1, "player": 2, "item": 3}
# The handle's kinds' numbers a script can make a handle from (tgg.<kind>.at)
HANDLE_RANGE = {"fighter": (0, 11), "player": (0, 5), "item": (1, 2147483647)}
FIELD_KIND = {"float": 0, "int": 1, "bool": 2, "fighter": 3, "player": 4, "item": 5, "string": 6}
SCRIPT_SINCE = "1.0"


def scripted(entry):
    return entry.get("script", "no") != "no"


def bound(entry):
    """A call the generated bindings give scripts: one whose types are all plain"""
    kinds = [entry["returns"]] + [k for _, k in entry["params"]]
    return scripted(entry) and all(k in SIMPLE for k in kinds)


def const_namespace(prefix):
    """TGG_RULE_MODE_ -> rule_mode: the namespace a constant group's names are in"""
    return prefix[len("TGG_"):].rstrip("_").lower()


def script_constants(table, mods):
    """(name, value, side, doc) for each constant scripts get: "mode.VS", and from the
    hand-written headers "align.CENTER", with the values the header gives."""
    out = []
    for group in table["constants"]:
        side = group.get("script") or "both"
        if side == "no":
            continue
        ns = const_namespace(group["prefix"])
        if group.get("hand_written"):
            # A name can't start with a digit: TGG_KEY_1 is key.DIGIT_1
            values = [(("DIGIT_" if name[len(group["prefix"])].isdigit() else "") + name[len(group["prefix"]):], value)
                      for name, value in hand_written_constants(table, mods, group)]
        else:
            values = [(v[0], v[1], v[2] if len(v) > 2 else "") for v in group["values"]]
        for value in values:
            doc = value[2] if len(value) > 2 else ""
            out.append((f"{ns}.{value[0]}", int(str(value[1]), 0), side, doc, group["since"]))
    return out


# The calls whose types aren't plain, as host/script_api.cpp adapts them: their Luau
# parameters and result. A color is a table {r, g, b, a}, a rectangle {x, y, w, h}.
ADAPTED = {
    "tgg_draw_bounds": ("", "Rect"),
    "tgg_draw_rect": ("x: number, y: number, w: number, h: number, color: Color", "()"),
    "tgg_draw_text": ("x: number, y: number, size: number, color: Color, align: number, text: string", "number"),
    "tgg_draw_text_fit": ("size: number, width: number, text: string", "string"),
    "tgg_draw_text_fit_end": ("size: number, width: number, text: string", "string"),
    "tgg_draw_clip": ("rect: Rect?", "()"),
    "tgg_image_stock_icon": ("character: string, costume: number", "Image?"),
    "tgg_image_stage": ("stage: string", "Image?"),
    "tgg_image_stage_name": ("stage: string", "Image?"),
    "tgg_image_asset": ("name: string", "Image?"),
    "tgg_draw_world_to_screen": ("x: number, y: number", "(number, number, boolean)"),
    "tgg_draw_line": ("x0: number, y0: number, x1: number, y1: number, width: number, color: Color", "()"),
    "tgg_draw_triangle": ("x0: number, y0: number, x1: number, y1: number, x2: number, y2: number, color: Color", "()"),
    "tgg_draw_polygon": ("points: {number}, color: Color", "()"),
    "tgg_draw_polygon_outline": ("points: {number}, width: number, color: Color", "()"),
    "tgg_draw_rect_outline": ("x: number, y: number, w: number, h: number, width: number, color: Color", "()"),
    "tgg_draw_circle": ("x: number, y: number, radius: number, color: Color", "()"),
    "tgg_draw_circle_outline": ("x: number, y: number, radius: number, width: number, color: Color", "()"),
    "tgg_draw_world_line": ("x0: number, y0: number, x1: number, y1: number, width: number, color: Color", "()"),
    "tgg_draw_world_box": ("x0: number, y0: number, x1: number, y1: number, width: number, color: Color", "()"),
    "tgg_draw_fighter_tint": ("fighter: Fighter, color: Color", "()"),
    "tgg_image_size": ("image: Image", "(number, number)"),
    "tgg_draw_image": ("image: Image, x: number, y: number, w: number, h: number, tint: Color?", "()"),
    "tgg_input_controller": ("port: number", "Controller?"),
    "tgg_menu_input": ("", "number"),
    "tgg_menu_keyboard": ("done: (text: string?) -> ()", "boolean"),
    "tgg_screen_open": ("screen: Screen", "boolean"),
    "tgg_snapshot_save": ("", "Snapshot?"),
    "tgg_snapshot_load": ("s: Snapshot", "number"),
    "tgg_snapshot_free": ("s: Snapshot", "()"),
    "tgg_snapshot_bytes": ("", "number"),
    "tgg_match_defaults": ("", "Match"),
    "tgg_match_current": ("", "Match?"),
    "tgg_match_play": ("match: Match", "(boolean, string?)"),
    "tgg_boot_match": ("match: Match", "(boolean, string?)"),
    "tgg_match_choose": ("how: ChooseHow?, done: (match: Match?) -> ()", "(boolean, string?)"),
    "tgg_session_random": ("n: number", "number"),
    "tgg_session_menu_input": ("player: number", "number"),
}

# What scripts get that isn't a C call: the records C declares (a screen, a menu entry), made
# from code, and the mod's own data folder. (name, side, Luau parameters, result, doc)
SCRIPT_ONLY = [
    ("screen.add", "both", "id: string, screen: ScreenSpec", "Screen",
     "Adds a screen, `id` a-z, 0-9, '.', '-' and '_'. Called while the file loads. With a `title` "
     "it's a row on the Mods page; open it from code with tgg.screen.open, or from a menu entry. "
     "In sim.luau it's a shared screen: its `enter`, `frame` and `leave` run in step on every game "
     "in a session, and view.luau adds the same id with `draw` only."),
    ("menu.add", "view", "id: string, entry: MenuEntry", "()",
     "Adds an entry to one of the game's menus, by its id (\"main/drills\": the menu, then the "
     "entry's own name). Called while view.luau loads."),
    ("menu.change", "view", "id: string, entry: MenuEntry", "()",
     "Changes one of the game's own entries (\"main/vs\"): what's given replaces it. Called while "
     "view.luau loads; one mod changes an entry."),
    ("data.read", "view", "name: string", "string?",
     "A file from the mod's data folder (`mod-data/<id>` in the port's data folder), or nil when "
     "there's none. Names are a-z, 0-9, '.', '-' and '_', up to 64 characters."),
    ("data.write", "view", "name: string, text: string", "boolean",
     "Writes a file to the mod's data folder, whole, replacing it: false when it can't. Up to 1 MB."),
    ("data.list", "view", "", "{ string }",
     "The names of the files in the mod's data folder, sorted."),
    ("data.remove", "view", "name: string", "boolean",
     "Removes a file from the mod's data folder: false when there was none."),
    ("match.missing", "both", "match: Match", "string?",
     "The first character or stage `match` names that isn't installed, as its content id, "
     "or nil when it has them all. For a match from somewhere else (another game, a file): "
     "tgg.match.play gives false and why for such a match, rather than an error."),
    ("content.stages", "both", "", "{ string }",
     "Every stage there is, its own and the mods' added ones, as content ids (\"melee/battlefield\")."),
    ("content.characters", "both", "", "{ string }",
     "Every character there is, its own and the mods' added ones, as content ids (\"melee/fox\")."),
    ("mod", "view", "id: string", "{ [string]: (...any) -> any }?",
     "The mod `id` when it's loaded and on, or nil: a table of the functions it offers scripts "
     "(a native mod's `assets/script-api.json`), empty for a mod that offers none. Its functions "
     "are called as presentation code, from view.luau. A mod that needs another lists it in its "
     "manifest's \"depends\"; one that only uses it when it's there checks for nil."),
]


def script_list_text(table, mods):
    """The names scripts can use (mods/src/script_list.cpp's lister): each call scripts get,
    the handles' own, each constant, and each event, with where it runs and whether it
    changes a match"""
    out = [
        "/* Made by mods/api/gen.py from curated.json: don't edit. */\n",
        "/* TGG_SCRIPT_CALL(kind, name, C name, side, gameplay, since, where):\n",
        " * side is \"sim\", \"view\" or \"both\"; gameplay 2 is only from sim.luau; where is\n",
        " * where sim.luau may call it: \"shared\" (a shared screen's code), \"sim\" (any sim\n",
        " * event), the events, or \"\" for anywhere */\n",
    ]
    for e in table["functions"]:
        if not scripted(e):
            continue
        kind, name = script_name(e, table)
        out.append(
            f'TGG_SCRIPT_CALL({kind}, "{name}", "{e["name"]}", "{e["script"]}", '
            f'{script_gameplay(e)}, "{e["since"]}", "{script_where(table, e)}")\n'
        )
    for name, side, _, _, _ in SCRIPT_ONLY:
        out.append(f'TGG_SCRIPT_CALL(function, "{name}", "", "{side}", 0, "{SCRIPT_SINCE}", "")\n')
    claimed = {script_name(e, table)[1] for e in table["functions"] if scripted(e)}
    for kind in table["handles"]:
        if f"{kind}.at" not in claimed:
            out.append(f'TGG_SCRIPT_CALL(function, "{kind}.at", "", "both", 0, "{SCRIPT_SINCE}", "")\n')
        out.append(f'TGG_SCRIPT_CALL(property, "{kind}.number", "", "both", 0, "{SCRIPT_SINCE}", "")\n')
    out.append("/* TGG_SCRIPT_HANDLE(kind, tag, lowest, highest): the numbers tgg.<kind>.at takes */\n")
    for kind in table["handles"]:
        lo, hi = HANDLE_RANGE[kind]
        out.append(f'TGG_SCRIPT_HANDLE("{kind}", {HANDLE_TAG[kind]}, {lo}, {hi})\n')
    out.append("/* TGG_SCRIPT_CONST(name, value, side, since) */\n")
    for name, value, side, _, since in script_constants(table, mods):
        out.append(f'TGG_SCRIPT_CONST("{name}", {value}, "{side}", "{since}")\n')
    out.append("/* TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since) */\n")
    structs = table["structs"]
    for e in table["events"]:
        if not scripted(e):
            continue
        fields = script_changeable(e, structs)
        changes = int(bool(fields))
        plays = int(e["phase"] == "sim" and any(f.get("gameplay", True) for _, f in fields))
        out.append(f'TGG_SCRIPT_EVENT("{e["name"]}", "{e["script"]}", {changes}, {plays}, "{e["since"]}")\n')
    # A script's lowest version counts the fields and handle reads it names, by name, where
    # a newer minor added them: a name read off anything counts, which can only overstate
    out.append("/* TGG_SCRIPT_FIELD(name, since): a field or handle read or write a minor after the\n"
               " * first added, counted wherever a script reads .name or calls :name */\n")
    added = {}
    for st in structs.values():
        for f in st["fields"]:
            if f.get("since", "1.0") != "1.0":
                added[f["name"]] = max(added.get(f["name"], "1.0"), f["since"], key=lambda v: since_minor(v, f["name"]))
    for e in table["functions"]:
        k, n = script_name(e, table)
        if scripted(e) and k in ("property", "method") and e["since"] != "1.0":
            short = re.split(r"[.:]", n)[-1]
            added[short] = max(added.get(short, "1.0"), e["since"], key=lambda v: since_minor(v, short))
    for name in sorted(added):
        out.append(f'TGG_SCRIPT_FIELD("{name}", "{added[name]}")\n')
    # tgg-script check warns when one is compared with a decimal a float can't hold
    out.append("/* TGG_SCRIPT_FLOAT(name): a read (a field, or a function's name) that gives one of\n"
               " * the game's 32-bit floats */\n")
    floats = {re.split(r"[.:]", script_name(e, table)[1])[-1] for e in table["functions"]
              if scripted(e) and e.get("returns") == "float"}
    floats |= {f["name"] for s in structs.values() for f in s["fields"] if f["type"] == "float"}
    for name in sorted(floats):
        out.append(f'TGG_SCRIPT_FLOAT("{name}")\n')
    return "".join(out)


def script_events_text(table):
    """The C side of each event scripts can watch (mods/src/script_events.c): its arguments
    handed to the script runtime, a struct's fields one by one, and after the handlers the
    fields a tgg.change handler may have changed, back into the struct"""
    out = ["/* Made by mods/api/gen.py from curated.json: don't edit. */\n"]
    structs = table["structs"]
    for e in table["events"]:
        if not scripted(e):
            continue
        params = ", ".join(f"{param_c(kind, structs)} {name}" for name, kind in e["params"]) or "void"
        pushes, after = [], []
        for name, kind in e["params"]:
            base = kind.removeprefix("const ")
            if kind in HANDLES:
                pushes.append(f"tgg_script_arg_handle({HANDLE_TAG[kind]}, {name});")
            elif kind == "bool":
                pushes.append(f"tgg_script_arg_bool({name});")
            elif kind in ("int", "float"):
                pushes.append(f"tgg_script_arg_number({name});")
            elif kind == "match":
                pushes.append(f"tgg_script_arg_match({name});")
            elif base.startswith("struct:"):
                writable = not kind.startswith("const ") and e.get("script_change", True)
                pushes.append(f'tgg_script_arg_struct("{name}");')
                n = 0
                for f in structs[base.split(":", 1)[1]]["fields"]:
                    change = int(writable and bool(f.get("change")))
                    if f["type"] == "string":
                        pushes.append(f'tgg_script_field_string("{f["name"]}", {name}->{f["name"]}, {change});')
                    else:
                        pushes.append(
                            f'tgg_script_field("{f["name"]}", {FIELD_KIND[f["type"]]}, '
                            f'(double) {name}->{f["name"]}, {change});'
                        )
                    if change:
                        if f["type"] == "float":
                            after.append(f"{name}->{f['name']} = (float) tgg_script_changed({n});")
                        elif f["type"] in ("int", "bool"):
                            after.append(f"{name}->{f['name']} = (int) tgg_script_changed({n});")
                        else:
                            die(f"{base}.{f['name']}: scripts change numbers and booleans")
                        n += 1
            else:
                pushes.append(f"(void) {name}; tgg_script_arg_nil();")
        out.append(
            f'TGG_SCRIPT_ON({e["name"]}, ({params}), {{ {" ".join(pushes)} }}, {{ {" ".join(after)} }})\n'
        )
    return "".join(out)


def script_bind_text(table):
    """The functions the port gives scripts (host/script_api.cpp), each checking its
    arguments the one way: TGG_SCRIPT_BINDINGS(X) names them as the list does"""
    out = [
        "/* Made by mods/api/gen.py from curated.json: don't edit. */\n",
    ]
    # The calls' own declarations, from the table the headers are checked against: the
    # hand-written headers need a mod's build to include
    out.append('#include "tgg/gen/handles.h"\n\n')
    for e in table["functions"]:
        if bound(e):
            out.append(signature(e) + ";\n")
    out.append("\n")
    names = []
    for e in table["functions"]:
        if not bound(e):
            continue
        _, name = script_name(e, table)
        lines, args = [], []
        for i, (pname, kind) in enumerate(e["params"]):
            at = i + 1
            if kind in HANDLES:
                lines.append(f"    const {C_TYPE[kind]} a{i} = tgg_script_check_handle(L, {at}, {HANDLE_TAG[kind]});")
            elif kind == "int":
                lines.append(f'    const int a{i} = tgg_script_check_int(L, {at}, "{pname}");')
            elif kind == "float":
                lines.append(f'    const float a{i} = tgg_script_check_float(L, {at}, "{pname}");')
            elif kind == "bool":
                lines.append(f'    const int a{i} = tgg_script_check_bool(L, {at}, "{pname}");')
            else:
                lines.append(f'    const char* a{i} = tgg_script_check_string(L, {at}, "{pname}");')
            args.append(f"a{i}")
        call = f"{e['name']}({', '.join(args)})"
        r = e["returns"]
        if r == "void":
            lines += [f"    {call};", "    return 0;"]
        elif r in ("int", "float"):
            lines += [f"    lua_pushnumber(L, (double) {call});", "    return 1;"]
        elif r == "bool":
            lines += [f"    lua_pushboolean(L, {call} != 0);", "    return 1;"]
        elif r == "string":
            lines += [f"    tgg_script_push_string(L, {call});", "    return 1;"]
        else:
            lines += [f"    tgg_script_push_handle(L, {HANDLE_TAG[r]}, {call});", "    return 1;"]
        out.append(f"static int bind_{e['name']}(lua_State* L)\n{{\n" + "\n".join(lines) + "\n}\n\n")
        names.append((name, e["name"]))
    out.append("#define TGG_SCRIPT_BINDINGS(X) \\\n")
    out += [f'    X("{n}", bind_{c}) \\\n' for n, c in names]
    out.append("\n")
    return "".join(out)


# ---- tgg.luau: the editor's view of the same surface ----------------------------------------

LUAU_TYPE = {"int": "number", "float": "number", "bool": "boolean", "string": "string",
             "fighter": "Fighter", "player": "Player", "item": "Item", "match": "Match"}


def luau_doc(text, indent=""):
    lines = []
    for paragraph in text.strip().split("\n"):
        lines += textwrap.wrap(paragraph, 96 - len(indent), break_on_hyphens=False, break_long_words=False) or [""]
    return "".join(f"{indent}--- {l}".rstrip() + "\n" for l in lines)


def stub_body(ret):
    """A declaration's body in tgg.luau that type-checks against its result"""
    if ret == "()":
        return ""
    if ret.startswith("("):
        return " return " + ", ".join("nil :: any" for _ in ret[1:-1].split(","))
    return " return nil :: any"


def luau_field_type(kind, field=None):
    """A luau-only struct field's Luau type: list:<key> is an array of that struct"""
    if kind.startswith("list:"):
        return "{ " + luau_struct_name(kind[5:]) + " }"
    t = LUAU_TYPE[kind]
    if kind in HANDLES or (field or {}).get("optional"):
        t += "?"
    return t


def luau_struct_name(key):
    return "".join(p.capitalize() for p in key.split("_"))


def luau_returns(kind):
    """What a call gives: a string or handle can be nil (no fighter, no such stage)"""
    if kind == "void":
        return "()"
    if kind == "string" or kind in HANDLES:
        return LUAU_TYPE[kind] + "?"
    return LUAU_TYPE[kind]


def luau_marks(e):
    shared = e["phase"] == "shared"
    marks = [e["access"], "shared code" if shared else e["phase"]]
    if gameplay(e):
        marks.append("changes a match")
    if e.get("events"):
        marks.append("from " + ("any sim event" if "sim" in e["events"] else ", ".join(e["events"])))
    if shared:
        marks.append("in sim.luau only from a shared screen's code" if e["script"] == "both"
                     else "sim.luau only, from a shared screen's code")
    elif e["script"] != "both":
        marks.append(f"{e['script']}.luau only")
    marks.append(f"since {e['since']}")
    return "(" + "; ".join(marks) + ")"


def luau_param(kind):
    if kind.removeprefix("const ").startswith("struct:"):
        return luau_struct_name(kind.removeprefix("const ").split(":", 1)[1])
    return LUAU_TYPE[kind]


def luau_words(text, table, boolean=False):
    """A doc line written for C, in a script's names: tgg_fighter_x is fighter.x,
    TGG_MODE_VS tgg.mode.VS, TGG_NO_FIGHTER nil"""
    for kind, handle in table["handles"].items():
        text = text.replace(handle["none"], "nil")
    for group in sorted(table["constants"], key=lambda g: -len(g["prefix"])):
        ns = const_namespace(group["prefix"])
        text = re.sub(rf"\b{group['prefix']}\*", f"tgg.{ns}.*", text)
        text = re.sub(rf"\b{group['prefix']}([A-Z0-9_]+)\b", rf"tgg.{ns}.\1", text)
    names = {}
    for e in table["functions"]:
        if scripted(e):
            kind, name = script_name(e, table)
            names[e["name"]] = ("tgg." if kind == "function" else "") + name
    text = re.sub(r"\btgg_[a-z0-9_]+\b", lambda m: names.get(m.group(0), m.group(0)), text)
    text = text.replace("TGG_STATE", "state").replace(" (`tgg/action.h`)", "")
    text = re.sub(r"\bNULL\b", "nil", text)
    if boolean:
        text = re.sub(r"\bNonzero\b", "True", text)
        text = re.sub(r"\bnonzero\b", "true", text)
    return text


def luau_text(table, mods):
    """tgg.luau: the API scripts get, as Luau declarations with the table's docs, for the
    editor. A script gets it with `local tgg = require("@tgg")` and a .luaurc alias to it;
    the port gives the same require the real table."""
    docs = {}
    for name, info in table["headers"].items():
        if info.get("hand_written"):
            with open(os.path.join(mods, "include", info["file"]), encoding="utf-8") as f:
                docs.update(header_docs(f.read()))

    def doc_of(e):
        if "script_doc" in e:
            return " ".join(e["script_doc"].split())
        text = " ".join((e.get("doc") or docs.get(e["name"], "")).split())
        return luau_words(text, table, e["returns"] == "bool")

    out = [
        "--!strict\n",
        "-- Written by mods/api/gen.py from mods/api/curated.json: edit the table.\n",
        "-- What scripts get as tgg, for the editor: `local tgg = require(\"@tgg\")` with this file\n",
        "-- as the @tgg alias in .luaurc. The port gives the same require its real table.\n\n",
    ]
    calls = [e for e in table["functions"] if bound(e) or e["name"] in ADAPTED]
    out.append(luau_doc("A color: 0 to 255 a channel; `a` is 255 (opaque) when left out."))
    out.append("export type Color = { r: number, g: number, b: number, a: number? }\n\n")
    out.append(luau_doc("A rectangle in the 640 by 480 screen."))
    out.append("export type Rect = { x: number, y: number, w: number, h: number }\n\n")
    out.append(luau_doc("An image from the game's files, from tgg.draw.image_*."))
    out.append("export type Image = typeof(newproxy())\n\n")
    out.append(luau_doc("A saved moment of the match, from tgg.snapshot.save: kept until tgg.snapshot.free, "
                        "or until nothing refers to it."))
    out.append("export type Snapshot = typeof(newproxy())\n\n")
    out.append(luau_doc(
        "A controller at this machine, outside the simulation (tgg.input.controller): its buttons as "
        "tgg.button bits held now, pressed and released since the last shown frame, its sticks -1 to 1 "
        "(up positive) and triggers 0 to 1."))
    out.append("export type Controller = { held: number, pressed: number, released: number, stick_x: number, "
               "stick_y: number, cstick_x: number, cstick_y: number, trigger_l: number, trigger_r: number }\n\n")
    out.append(luau_doc("A screen tgg.screen.add made."))
    out.append("export type Screen = typeof(newproxy())\n\n")
    out.append(luau_doc(
        "A screen's description for tgg.screen.add: its row on the Mods page (none keeps it off), "
        "and what runs while it's shown. `enter` gets true when it's back after a match it started; "
        "`frame` runs each shown frame, `draw` in hud_draw, `leave` when it stops being shown."))
    out.append("export type ScreenSpec = { title: string?, enter: ((from_match: boolean) -> ())?, "
               "frame: (() -> ())?, draw: (() -> ())?, leave: (() -> ())? }\n\n")
    out.append(luau_doc(
        "A menu entry for tgg.menu.add and tgg.menu.change: its label (about 16 characters fit), the "
        "line under the menu while it's selected (or `describe`, worked out each frame), the entry it "
        "comes after, and what A does: open a screen, call `action`, or open the submenu named "
        "`submenu`. `picture` is the game's entry whose picture shows beside it."))
    out.append("export type MenuEntry = { label: string?, description: string?, after: string?, "
               "hidden: boolean?, screen: Screen?, action: (() -> ())?, submenu: string?, "
               "describe: (() -> string)?, leave: (() -> ())?, picture: string? }\n\n")
    # The structs scripts build themselves (a match), and ChooseHow
    for key, struct in table["structs"].items():
        if struct.get("luau_only"):
            out.append(luau_doc(luau_words(struct["doc"], table)))
            out.append(f"export type {struct['luau']} = {{\n")
            for f in struct["fields"]:
                out.append(luau_doc(luau_words(f["doc"], table, f["type"] == "bool"), "\t"))
                out.append(f"\t{f['name']}: {luau_field_type(f['type'], f)},\n")
            out.append("}\n\n")
    out.append(luau_doc(
        "How tgg.match.choose chooses: `start` the rules and the picks the character select "
        "starts from (nil for VS mode's own), `stage` a stage every match plays on, with no stage "
        "select (nil for the players to pick)."))
    out.append("export type ChooseHow = { start: Match?, stage: string? }\n\n")
    # The handles: their reads as properties, their writes as methods
    for kind, handle in table["handles"].items():
        t = LUAU_TYPE[kind]
        out.append(luau_doc(luau_words(handle["doc"], table)))
        out.append(f"export type {t} = {{\n")
        lo, hi = HANDLE_RANGE[kind]
        out.append(luau_doc(f"The handle's number, as C has it ({lo} to {hi}).", "\t"))
        out.append("\tnumber: number,\n")
        for e in calls:
            k, name = script_name(e, table)
            if k == "property" and name.startswith(kind + "."):
                out.append(luau_doc(f"{doc_of(e)} {luau_marks(e)}", "\t"))
                out.append(f"\t{name.split('.', 1)[1]}: {luau_returns(e['returns'])},\n")
            elif k == "method" and name.startswith(kind + ":"):
                params = ", ".join(f"{n}: {LUAU_TYPE[p]}" for n, p in e["params"][1:])
                out.append(luau_doc(f"{doc_of(e)} {luau_marks(e)}", "\t"))
                out.append(f"\t{name.split(':', 1)[1]}: (self: {t}{', ' if params else ''}{params}) -> {luau_returns(e['returns'])},\n")
        out.append("}\n\n")
    # The structs events pass
    structs = table["structs"]
    used = []
    for e in table["events"]:
        if scripted(e):
            for _, kind in e["params"]:
                base = kind.removeprefix("const ")
                if base.startswith("struct:") and base.split(":", 1)[1] not in used:
                    used.append(base.split(":", 1)[1])
    for key in used:
        struct = structs[key]
        out.append(luau_doc(luau_words(struct["doc"], table)))
        out.append(f"export type {luau_struct_name(key)} = {{\n")
        for f in struct["fields"]:
            doc = luau_words(f["doc"], table, f["type"] == "bool")
            if f.get("change") and all(
                    e.get("script_change", True) for e in table["events"]
                    if any(k.removeprefix("const ") == f"struct:{key}" for _, k in e["params"])):
                doc += " Changeable with tgg.change."
            out.append(luau_doc(doc, "\t"))
            t = LUAU_TYPE[f["type"]] + ("?" if f["type"] in HANDLES else "")
            out.append(f"\t{f['name']}: {t},\n")
        out.append("}\n\n")
    # Events
    for which in ("on", "change"):
        out.append(f"local {which} = {{}}\n\n")
        for e in table["events"]:
            if not scripted(e):
                continue
            fields = script_changeable(e, structs)
            if which == "change" and not fields:
                continue
            text = luau_words(" ".join(e["doc"].split("\nSee ")[0].split()), table)
            side = "sim.luau" if e["script"] == "sim" else "view.luau"
            doc = f"Event `{e['name']}` ({e['phase']}, {side}): {text}"
            if which == "change":
                doc += " A handler may change " + ", ".join(
                    f"`{f['name']}`" + ("" if f.get("gameplay", True) else " (never reaches a match)")
                    for _, f in fields) + "."
                if e["phase"] == "sim" and any(f.get("gameplay", True) for _, f in fields):
                    doc += " Changing it makes the mod gameplay."
            out.append(luau_doc(doc))
            # An event's fighter is always one; a player may be none
            params = ", ".join(f"{n}: {luau_param(k)}" + ("?" if k == "player" else "")
                               for n, k in e["params"])
            out.append(f"function {which}.{e['name']}(fn: ({params}) -> ()) end\n\n")
        if which == "on":
            # The port's own (script_list.cpp), where a C mod's TGG_INIT runs
            out.append(luau_doc(
                "Runs `fn` once at startup, after the mod's settings are read, where a C mod's "
                "TGG_INIT runs: for what needs a setting before the game starts, such as "
                "`tgg.control.boot_mode`. (view.luau)"))
            out.append("function on.init(fn: () -> ()) end\n\n")
            out.append(luau_doc(
                "Runs `fn` once for each value sim.luau gives `tgg.post`, when the frame it was posted "
                "on is final, so a rollback can't take it back and a re-run doesn't give it twice. In the "
                "order they were posted, before `advance`'s handlers. (view.luau)"))
            out.append("function on.posted(fn: (value: any) -> ()) end\n\n")
    # Namespaces: their functions and constants
    spaces = {}
    flat = []
    for e in calls:
        k, name = script_name(e, table)
        if k != "function":
            continue
        if "." in name:
            spaces.setdefault(name.split(".")[0], []).append((name.split(".", 1)[1], e))
        else:
            flat.append((name, e))
    for kind in table["handles"]:
        spaces.setdefault(kind, [])
    flat_only = []
    for name, side, params, ret, doc in SCRIPT_ONLY:
        if "." not in name:
            flat_only.append((name, side, params, ret, doc))
            continue
        ns, leaf = name.split(".")
        spaces.setdefault(ns, []).append((leaf, {"name": name, "doc": doc, "script": side,
                                                 "only": (params, ret)}))
    consts = {}
    for name, value, side, cdoc, _ in script_constants(table, mods):
        consts.setdefault(name.split(".")[0], []).append((name.split(".", 1)[1], value, side, cdoc))
    for ns in list(spaces) + [c for c in consts if c not in spaces]:
        out.append(f"local {ns} = {{}}\n\n")
        if ns in table["handles"] and "at" not in [leaf for leaf, _ in spaces.get(ns, [])]:
            lo, hi = HANDLE_RANGE[ns]
            t = LUAU_TYPE[ns]
            out.append(luau_doc(f"The {ns} with this number ({lo} to {hi}), or nil out of that range."))
            out.append(f"function {ns}.at(n: number): {t}? return nil :: any end\n\n")
        for leaf, e in spaces.get(ns, []):
            if "only" in e:
                params, ret = e["only"]
                where = "" if e["script"] == "both" else f" ({e['script']}.luau)"
                out.append(luau_doc(f"{e['doc']}{where}"))
                body = "" if ret == "()" else " return nil :: any"
                out.append(f"function {ns}.{leaf}({params}): {ret}{body} end\n\n")
                continue
            if e["name"] in ADAPTED:
                params, ret = ADAPTED[e["name"]]
            else:
                params = ", ".join(f"{n}: {LUAU_TYPE[p]}" for n, p in e["params"])
                ret = luau_returns(e["returns"])
            out.append(luau_doc(f"{doc_of(e)} {luau_marks(e)}"))
            out.append(f"function {ns}.{leaf}({params}): {ret}{stub_body(ret)} end\n\n")
        for leaf, value, side, cdoc in consts.get(ns, []):
            if cdoc:
                out.append(luau_doc(luau_words(cdoc, table)))
            out.append(f"{ns}.{leaf} = {value}\n")
        if ns in consts:
            out.append("\n")
    for name, e in flat:
        if e["name"] in ADAPTED:
            params, ret = ADAPTED[e["name"]]
        else:
            params = ", ".join(f"{n}: {LUAU_TYPE[p]}" for n, p in e["params"])
            ret = luau_returns(e["returns"])
        out.append(luau_doc(f"{doc_of(e)} {luau_marks(e)}"))
        out.append(f"local function {name}({params}): {ret}{stub_body(ret)} end\n\n")
    for name, side, params, ret, doc in flat_only:
        out.append(luau_doc(f"{doc} ({side}.luau)"))
        body = "" if ret == "()" else " return nil :: any"
        out.append(f"local function {name}({params}): {ret}{body} end\n\n")
    out.append(luau_doc(
        "sim.luau's state: everything that changes between frames. Called once, at the top of "
        "sim.luau, with the starting values; numbers, booleans, strings, handles and tables of those, "
        "up to 64 KB. The port writes it out at every save and rebuilds it after every restore. In "
        "view.luau, called once at the top with the same defaults, it's a read-only copy of sim.luau's, "
        "as it is on each shown frame."))
    out.append("local function state<T>(defaults: T): T return defaults end\n\n")
    out.append(luau_doc(
        "The mod's settings, by key, as its manifest's \"settings\" declares them: a yes or no is a "
        "boolean, a whole number a number, a choice its text, and text a string. They change only "
        "between matches."))
    out.append("local settings: { [string]: any } = {}\n\n")
    out.append(luau_doc("A line in the game's log, under the mod's id. Dropped while frames are re-run."))
    out.append("local function log(text: string): () end\n\n")
    out.append(luau_doc("The number rounded to a 32-bit float, as the game holds it."))
    out.append("local function f32(x: number): number return x end\n\n")
    out.append(luau_doc(
        "Gives `value` to view.luau's `tgg.on.posted` once, when this frame is final. Use it to count "
        "something once. A frame run again posts again, and only its last run's posts count. Takes what "
        "state holds, up to 4 KB. Each is kept 600 frames, 256 at a time. (sim.luau)"))
    out.append("local function post(value: any): () end\n\n")
    names = ["on", "change"] + list(spaces) + [c for c in consts if c not in spaces] + [n for n, _ in flat]
    names += [n for n, *_ in flat_only]
    names += ["state", "settings", "log", "f32", "post"]
    out.append("return {\n" + "".join(f"\t{n} = {n},\n" for n in names) + "}\n")
    return "".join(out)


# The functions a native mod offers scripts (its assets/script-api.json) take plain types, so the
# port can call each through one of a fixed set of typed calls: every C shape of up to
# NATIVE_PARAMS parameters. int and bool are C ints, a string a const char*. The shape's
# number: its result's class, then each parameter's, two bits each (0 is none / void).
NATIVE_PARAMS = 4
NATIVE_CLASS = [None, ("int", "i"), ("float", "f"), ("const char*", "s")]


def native_shapes():
    shapes = [()]
    for n in range(1, NATIVE_PARAMS + 1):
        shapes += [s + (c,) for s in shapes if len(s) == n - 1 for c in (1, 2, 3)]
    return shapes


def native_calls_text():
    out = [
        "/* Made by mods/api/gen.py: don't edit. */\n",
        "/* Calls a function a native mod offers scripts as the C function its table describes\n",
        " * (mods/src/loader.c, assets/script-api.json). `shape` is the result's class, then each\n",
        " * parameter's, two bits each: 0 none, 1 int, 2 float, 3 string. 0 when it isn't one. */\n",
        f"_Static_assert(TGG_SCRIPT_API_PARAMS == {NATIVE_PARAMS}, \"gen.py makes calls of up to {NATIVE_PARAMS} parameters\");\n\n",
        "static int tgg_native_call(const void* fn, unsigned shape, const tgg_native_value* a, "
        "tgg_native_value* out)\n{\n    switch (shape) {\n",
    ]
    for result in range(4):
        for params in native_shapes():
            number = result
            for k, c in enumerate(params):
                number |= c << (2 * (k + 1))
            ret = NATIVE_CLASS[result][0] if result else "void"
            types = ", ".join(NATIVE_CLASS[c][0] for c in params) or "void"
            args = ", ".join(f"a[{k}].{NATIVE_CLASS[c][1]}" for k, c in enumerate(params))
            call = f"(({ret} (*)({types})) fn)({args})"
            body = f"out->{NATIVE_CLASS[result][1]} = {call}" if result else call
            out.append(f"    case {number}: {body}; return 1;\n")
    out.append("    default: return 0;\n    }\n}\n")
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
    write(os.path.join(mods, "src", "script_list.inc"), script_list_text(table, mods))
    write(os.path.join(mods, "src", "script_events.inc"), script_events_text(table))
    write(os.path.join(mods, "src", "script_bind.inc"), script_bind_text(table))
    write(os.path.join(mods, "src", "script_native.inc"), native_calls_text())
    write(os.path.join(mods, "api", "tgg.luau"), luau_text(table, mods))
    write(os.path.join(mods, "..", "docs", "reference", "curated.md"), doc_text(table, mods))


main()
