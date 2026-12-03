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
  ../docs/reference/*.md       generated Luau & C reference pages (one per namespace/handle,
                               events, and constants)
  api/doc-symbols.json         API symbol index for docs search.json generation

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
    body = re.sub(r"^typedef\b[^;{}]*;", "", body, flags=re.M)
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


def heading_slug(display):
    """Matches scripts/docs-index.py so every generated anchor agrees with index.json."""
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", display)
    text = text.replace("`", "").replace("*", "").strip()
    cleaned = re.sub(r"[^\w\s-]", "", text.lower())
    return re.sub(r"\s", "-", cleaned)


def md_escape_cell(text):
    return " ".join(text.split()).replace("|", "\\|")


def one_line_summary(text, limit=140):
    clean = " ".join(text.split())
    clean = re.sub(r"\s*See https://\S+", "", clean).strip()
    # Strip markdown links [label](url) -> label for plain summaries
    plain = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", clean)
    if len(plain) <= limit:
        return plain
    # Prefer ending at first sentence if reasonably short
    m = re.match(r"^([^.?!]+[.?!])(?:\s|$)", plain)
    if m and len(m.group(1)) <= limit:
        return m.group(1)
    cut = plain[: limit - 1].rsplit(" ", 1)[0].rstrip(",;:")
    return cut + "..."


def plain_text(text):
    clean = " ".join(text.split())
    clean = re.sub(r"\s*See https://\S+", "", clean).strip()
    clean = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", clean)
    clean = clean.replace("`", "")
    return clean


def md_frontmatter(title, description, label=None):
    def q(s):
        return json.dumps(s)
    lines = ["---", f"title: {q(title)}"]
    if label:
        lines.append(f"label: {q(label)}")
    lines.append(f"description: {q(description)}")
    lines.append("---\n")
    return "\n".join(lines)


def side_badge(script_side):
    if script_side == "both":
        return "`sim.luau` or `view.luau`"
    if script_side == "sim":
        return "`sim.luau`"
    if script_side == "view":
        return "`view.luau`"
    return "`C only`"


def clean_doc_links(text):
    """Rewrite absolute https://textures.gg/docs/mods/latest/... links inside curated.json
    prose into relative links from docs/reference/*.md."""
    def repl(m):
        target = m.group(1)
        if target.startswith("reference/"):
            rel = target[len("reference/"):]
        else:
            rel = "../" + target
        if "#" in rel:
            p, anc = rel.split("#", 1)
            return f"[{p}]({p}.md#{anc})"
        return f"[{rel}]({rel}.md)"
    text = re.sub(r"\bSee https://textures\.gg/docs/mods/latest/([A-Za-z0-9_/#-]+)", lambda m: "See " + repl(m), text)
    return text


def render_type_section(types_list, page_id, symbols):
    """Render ## Types with ### type <Name> blocks and record type symbols."""
    if not types_list:
        return ""
    out = ["\n## Types\n"]
    for tname, tdoc, tsig, fields in types_list:
        heading = f"type {tname}"
        anc = heading_slug(heading)
        out.append(f"\n### {heading}\n\n```luau\n{tsig}\n```\n\n{tdoc}\n")
        if fields:
            out.append("\n| Field | Type | Description |\n| --- | --- | --- |\n")
            for fname, ftype, fdoc in fields:
                out.append(f"| `{fname}` | `{md_escape_cell(ftype)}` | {md_escape_cell(fdoc)} |\n")
        symbols.append({
            "page": page_id,
            "anchor": anc,
            "kind": "type",
            "title": tname,
            "signature": f"type {tname}",
            "text": one_line_summary(plain_text(tdoc)),
        })
    return "".join(out)


def render_c_only_section(entries, table, docs, page_id, symbols):
    if not entries:
        return ""
    out = [
        "\n## C only\n\n"
        "These functions are part of the C API and are not exposed to Luau scripts. "
        "See [Getting started with C mods](../native/quickstart.md) and "
        "[Using the curated API in C](../native/writing.md).\n"
    ]
    for e in entries:
        c_sig = signature(e, table)
        h_file = table["headers"][e["header"]]["file"]
        h_public = table["headers"][e["header"]].get("public", h_file)
        doc = clean_doc_links(" ".join((e.get("doc") or docs.get(e["name"], "")).split()))
        facts = [f"`{e['access']}`", f"`{e['phase']}`"]
        if gameplay(e):
            facts.append("`changes a match`")
        if e.get("events"):
            ev_txt = "any sim event" if "sim" in e["events"] else ", ".join(f"[`{n}`](events.md#{n})" for n in e["events"])
            facts.append(f"from {ev_txt}")
        facts.append(f"since `{e['since']}`")
        facts.append(f"header [`{h_public}`](../../mods/include/{h_file})")
        out.append(f"\n### {e['name']}\n\n```c\n{c_sig};\n```\n\n" + " · ".join(facts) + f"\n\n{doc}\n")
        symbols.append({
            "page": page_id,
            "anchor": heading_slug(e["name"]),
            "kind": "c_function",
            "title": e["name"],
            "cName": e["name"],
            "signature": c_sig,
            "text": one_line_summary(plain_text(doc)),
        })
    return "".join(out)


def ref_luau_sig_for_entry(e, table):
    """Return (kind, full_luau_name, luau_signature) for a scripted curated.json function."""
    kind, sname = script_name(e, table)
    if kind == "property":
        return "property", sname, f"{sname}: {luau_returns(e['returns'])}"
    if kind == "method":
        params = ", ".join(f"{n}: {LUAU_TYPE[p]}" for n, p in e["params"][1:])
        return "method", sname, f"{sname}({params}): {luau_returns(e['returns'])}"
    if e["name"] in ADAPTED:
        params, ret = ADAPTED[e["name"]]
    else:
        params = ", ".join(f"{n}: {LUAU_TYPE[p]}" for n, p in e["params"])
        ret = luau_returns(e["returns"])
    full = "tgg." + sname
    return "function", full, f"{full}({params}): {ret}"


def ref_facts_for_entry(e, table):
    facts = [side_badge(e["script"]), f"`{e['access']}`"]
    if e["phase"] == "shared":
        facts.append("`shared`")
    else:
        facts.append(f"`{e['phase']}`")
    if gameplay(e):
        facts.append("`changes a match`")
    if e.get("events"):
        ev_txt = "any sim event" if "sim" in e["events"] else ", ".join(f"[`{n}`](events.md#{n})" for n in e["events"])
        facts.append(f"from {ev_txt}")
    if e["phase"] == "shared" and e["script"] == "both":
        facts.append("in `sim.luau` only from a shared screen")
    facts.append(f"since `{e['since']}`")
    c_sig = signature(e, table)
    facts.append(f"C: `{c_sig}`")
    return " · ".join(facts)


def reference_docs(table, mods):
    """Generate per-namespace/handle docs/reference/*.md pages and API symbol records."""
    docs = {}
    for info in table["headers"].values():
        if info.get("hand_written"):
            with open(os.path.join(mods, "include", info["file"]), encoding="utf-8") as f:
                docs.update(header_docs(f.read()))

    def doc_of(e):
        if "script_doc" in e:
            return clean_doc_links(" ".join(e["script_doc"].split()))
        text = " ".join((e.get("doc") or docs.get(e["name"], "")).split())
        return clean_doc_links(luau_words(text, table, e["returns"] == "bool"))

    pages = {}
    symbols = []
    emitted_functions = set()
    emitted_script_only = set()
    script_only_map = {item[0]: item for item in SCRIPT_ONLY}

    def render_script_entry(e, heading, page_id):
        kind, full_name, luau_sig = ref_luau_sig_for_entry(e, table)
        doc = doc_of(e)
        facts = ref_facts_for_entry(e, table)
        anc = heading_slug(heading)
        emitted_functions.add(e["name"])
        symbols.append({
            "page": page_id,
            "anchor": anc,
            "kind": kind,
            "title": full_name,
            "cName": e["name"],
            "signature": luau_sig,
            "text": one_line_summary(plain_text(doc)),
        })
        return f"\n### {heading}\n\n```luau\n{luau_sig}\n```\n\n{facts}\n\n{doc}\n"

    def render_script_only_entry(name, heading, page_id):
        _, side, params, ret, doc, since = script_only_map[name]
        emitted_script_only.add(name)
        full_name = "tgg." + name
        luau_sig = f"{full_name}({params}): {ret}"
        facts = f"{side_badge(side)} · since `{since}`"
        anc = heading_slug(heading)
        symbols.append({
            "page": page_id,
            "anchor": anc,
            "kind": "function",
            "title": full_name,
            "signature": luau_sig,
            "text": one_line_summary(plain_text(doc)),
        })
        return f"\n### {heading}\n\n```luau\n{luau_sig}\n```\n\n{facts}\n\n{doc}\n"

    # Build lookup of scripted functions by namespace and C-only functions by header
    scripted_by_ns = {}
    flat_scripted = []
    c_only_by_header = {}
    for e in table["functions"]:
        if bound(e) or e["name"] in ADAPTED:
            kind, sname = script_name(e, table)
            if "." in sname or ":" in sname:
                ns = re.split(r"[.:]", sname, maxsplit=1)[0]
                scripted_by_ns.setdefault(ns, []).append((kind, sname, e))
            else:
                flat_scripted.append((kind, sname, e))
        else:
            c_only_by_header.setdefault(e["header"], []).append(e)

    # ---- 1. reference/tgg.md (core top-level tgg.* + C-only rollback/settings) ----
    core_builtins = [
        ("state", "both", "tgg.state<T>(defaults: T): T",
         "Declares `sim.luau`'s rolled-back state with its starting values. Call once at the top of "
         "`sim.luau` with numbers, booleans, strings, handles, and tables of those (up to 64 KB). "
         "The port saves it on every snapshot and rebuilds it on every restore. In `view.luau`, call "
         "with the same defaults to read a copy of `sim.luau`'s state on each shown frame."),
        ("settings", "both", "tgg.settings: { [string]: any }",
         "The mod's settings table, keyed by the names declared in `manifest.json` under `\"settings\"`: "
         "toggles are booleans, integers are numbers, choices and text are strings. Settings only change "
         "between matches."),
        ("log", "both", "tgg.log(text: string): ()",
         "Writes a line to the game's log under your mod's id. Suppressed while frames are re-run after a rollback."),
        ("f32", "both", "tgg.f32(x: number): number",
         "Rounds `x` to a 32-bit IEEE float, matching the precision of the game's internal floats."),
        ("post", "sim", "tgg.post(value: any): ()",
         "Sends `value` to `view.luau`'s [`tgg.on.posted`](events.md#posted) once the current frame is final. "
         "Use it to report simulation events to presentation code without duplicates across rollbacks. "
         "Accepts the same types as `tgg.state`, up to 4 KB per post (kept 600 frames, 256 at a time)."),
    ]
    tgg_page = "reference/tgg"
    tgg_out = [
        md_frontmatter(
            "tgg (core)",
            "Core tgg.* script helpers (state, settings, logging, frame numbers, random numbers, and mod interop) plus editor type definitions.",
            label="tgg (core)",
        ),
        "\nEvery script loads the runtime API with `local tgg = require(\"@tgg\")`.\n\n"
        "> [!TIP]\n"
        "> Download [`tgg.luau`](../../mods/api/tgg.luau) for Luau autocomplete, type checking, and hover documentation in `luau-lsp`. "
        "`tgg mod new` and `tgg mod dev` copy it into `build/tgg.luau` automatically.\n",
        "\n## Summary\n\n| Member | Side | Summary |\n| --- | --- | --- |\n",
    ]
    for bname, bside, _, bdoc in core_builtins:
        tgg_out.append(f"| [`tgg.{bname}`](#{heading_slug(bname)}) | {side_badge(bside)} | {md_escape_cell(one_line_summary(bdoc))} |\n")
    for _, sname, e in flat_scripted:
        tgg_out.append(f"| [`tgg.{sname}`](#{heading_slug(sname)}) | {side_badge(e['script'])} | {md_escape_cell(one_line_summary(doc_of(e)))} |\n")
    mod_item = script_only_map["mod"]
    tgg_out.append(f"| [`tgg.mod`](#mod) | {side_badge(mod_item[1])} | {md_escape_cell(one_line_summary(mod_item[4]))} |\n")
    tgg_out.append("\n## Functions and properties\n")
    for bname, bside, bsig, bdoc in core_builtins:
        bkind = "property" if bname == "settings" else "function"
        anc = heading_slug(bname)
        tgg_out.append(f"\n### {bname}\n\n```luau\n{bsig}\n```\n\n{side_badge(bside)} · since `{SCRIPT_SINCE}`\n\n{bdoc}\n")
        symbols.append({
            "page": tgg_page,
            "anchor": anc,
            "kind": bkind,
            "title": f"tgg.{bname}",
            "signature": bsig,
            "text": one_line_summary(plain_text(bdoc)),
        })
    for _, sname, e in flat_scripted:
        tgg_out.append(render_script_entry(e, sname, tgg_page))
    tgg_out.append(render_script_only_entry("mod", "mod", tgg_page))
    tgg_c_only = c_only_by_header.get("rollback", []) + c_only_by_header.get("settings", [])
    for e in tgg_c_only:
        emitted_functions.add(e["name"])
    tgg_out.append(render_c_only_section(tgg_c_only, table, docs, tgg_page, symbols))
    pages["tgg.md"] = "".join(tgg_out)

    # ---- 2. reference/events.md ----
    ev_page = "reference/events"
    structs = table["structs"]
    extra_view_events = [
        ("init", "view", "() -> ()",
         "Runs once at startup after the mod's settings are loaded (where a C mod's `TGG_INIT` runs). "
         "Use it for startup calls that depend on settings before the game enters menus, such as `tgg.control.boot_mode`."),
        ("posted", "view", "(value: any) -> ()",
         "Runs once for each value `sim.luau` passed to [`tgg.post`](tgg.md#post) once that frame is final, "
         "so rollbacks cannot undo or duplicate it. Delivered in posted order, before `advance` handlers."),
    ]
    sim_events_list = [e for e in table["events"] if scripted(e) and e["phase"] == "sim"]
    view_events_list = [e for e in table["events"] if scripted(e) and e["phase"] == "present"]
    c_only_events = [e for e in table["events"] if not scripted(e)]

    ev_out = [
        md_frontmatter(
            "Events",
            "Every event tgg-melee emits, when it runs, its payload fields, and what tgg.change handlers can modify.",
            label="Events",
        ),
        "\nSubscribe to an event with `tgg.on.<event>(fn)` to observe it, or `tgg.change.<event>(fn)` to modify writable payload fields. "
        "Simulation events run in `sim.luau` and re-run on rollbacks; view events run in `view.luau` outside the simulation and never re-run. "
        "Handlers run in mod load order so each subscriber sees the previous one's changes.\n",
        "\n## Every event\n\n| Event | File | Phase | Writable fields | Summary |\n| --- | --- | --- | --- | --- |\n",
    ]
    for ename, _, _, edoc in extra_view_events:
        ev_out.append(f"| [`{ename}`](#{ename}) | `view.luau` | `present` | - | {md_escape_cell(one_line_summary(edoc))} |\n")
    for e in table["events"]:
        ch = script_changeable(e, structs) if scripted(e) else changeable(e, structs)
        ch_txt = ", ".join(f"`{f['name']}`" for _, f in ch) if ch else "-"
        file_txt = f"`{e['script']}.luau`" if scripted(e) else "C only"
        summary = luau_words(e["summary"], table) if scripted(e) else e["summary"]
        ev_out.append(f"| [`{e['name']}`](#{e['name']}) | {file_txt} | `{e['phase']}` | {ch_txt} | {md_escape_cell(one_line_summary(summary))} |\n")

    def render_event_entry(e, is_c_only=False):
        ename = e["name"]
        anc = heading_slug(ename)
        fields_ch = script_changeable(e, structs) if not is_c_only else changeable(e, structs)
        c_params = params_c(e, structs)
        c_sig = f"typedef void tgg_event_{ename}_fn({c_params})"
        if not is_c_only:
            lparams = ", ".join(
                f"{n}: {luau_param(k)}" + ("?" if k == "player" else "")
                for n, k in e["params"]
            )
            sig_lines = [f"tgg.on.{ename}(fn: ({lparams}) -> ())"]
            if fields_ch:
                sig_lines.append(f"tgg.change.{ename}(fn: ({lparams}) -> ())")
            code_block = "```luau\n" + "\n".join(sig_lines) + "\n```"
            facts = [f"`{e['script']}.luau`", f"`{e['phase']}`"]
            if fields_ch:
                if e["phase"] == "sim" and any(f.get("gameplay", True) for _, f in fields_ch):
                    facts.append("`tgg.change` makes mod gameplay")
                else:
                    facts.append("writable via `tgg.change`")
            facts.append(f"since `{e['since']}`")
            facts.append(f"C: `TGG_ON({ename}, fn)` (`{c_params}`)")
            raw_doc = e["doc"].strip()
            doc = clean_doc_links(luau_words(raw_doc, table, boolean=True))
            sym_title = f"tgg.on.{ename}"
            sym_sig = sig_lines[0]
        else:
            code_block = f"```c\n{c_sig};\n```"
            facts = ["`C only`", f"`{e['phase']}`", f"since `{e['since']}`", "header [`tgg/events.h`](../../mods/include/tgg/events.h)"]
            doc = clean_doc_links(e["doc"].strip())
            sym_title = ename
            sym_sig = c_sig

        parts = [f"\n### {ename}\n\n{code_block}\n\n" + " · ".join(facts) + f"\n\n{doc}\n"]
        # Payload fields table if any struct parameter
        for pname, kind in e["params"]:
            base = kind.removeprefix("const ")
            if base.startswith("struct:"):
                st = structs[base.split(":", 1)[1]]
                writable_struct = not kind.startswith("const ") and (is_c_only or e.get("script_change", True))
                parts.append(f"\nPayload `{pname}`:\n\n| Field | Type | Writable | Description |\n| --- | --- | --- | --- |\n")
                for f in st["fields"]:
                    ftype = C_TYPE[f["type"]] if is_c_only else (LUAU_TYPE[f["type"]] + ("?" if f["type"] in HANDLES else ""))
                    w = "yes" if (writable_struct and f.get("change")) else "no"
                    fdoc = f["doc"] if is_c_only else luau_words(f["doc"], table, f["type"] == "bool")
                    parts.append(f"| `{f['name']}` | `{ftype}` | {w} | {md_escape_cell(fdoc)} |\n")
            elif kind == "match" and not is_c_only:
                parts.append(f"\nPayload `{pname}` is a read-only [`Match`](match.md#type-match) table.\n")

        symbols.append({
            "page": ev_page,
            "anchor": anc,
            "kind": "event",
            "title": sym_title,
            "cName": f"tgg_event_{ename}_fn {ename}",
            "signature": sym_sig,
            "text": one_line_summary(plain_text(doc)),
        })
        return "".join(parts)

    ev_out.append("\n## Simulation events\n")
    for e in sim_events_list:
        ev_out.append(render_event_entry(e, is_c_only=False))

    ev_out.append("\n## View events\n")
    for ename, side, lsig, edoc in extra_view_events:
        anc = heading_slug(ename)
        sig = f"tgg.on.{ename}(fn: {lsig})"
        ev_out.append(f"\n### {ename}\n\n```luau\n{sig}\n```\n\n`{side}.luau` · `present` · since `{SCRIPT_SINCE}`\n\n{edoc}\n")
        symbols.append({
            "page": ev_page,
            "anchor": anc,
            "kind": "event",
            "title": f"tgg.on.{ename}",
            "signature": sig,
            "text": one_line_summary(plain_text(edoc)),
        })
    for e in view_events_list:
        ev_out.append(render_event_entry(e, is_c_only=False))

    ev_out.append(
        "\n## C only\n\n"
        "These events are available to native C mods only.\n"
    )
    for e in c_only_events:
        ev_out.append(render_event_entry(e, is_c_only=True))

    pad_read_doc = (
        "A game-tier event declared in [`tgg/game/events.h`](../../mods/include/tgg/game/events.h) "
        "(with `tgg_pads` and `tgg_pad_process`). Runs each logic frame right after the game reads "
        "its controllers and before anything acts on them. Modify `pads->raw[port]` and call "
        "`tgg_pad_process(&pads->status[port], &pads->raw[port])` to feed recorded, scripted, or "
        "remote player input into the simulation."
    )
    ev_out.append(
        "\n### pad_read\n\n"
        "```c\ntypedef void tgg_event_pad_read_fn(tgg_pads* pads);\n```\n\n"
        "`C only` · `sim` · `game tier` · header [`tgg/game/events.h`](../../mods/include/tgg/game/events.h)\n\n"
        f"{pad_read_doc}\n"
    )
    symbols.append({
        "page": ev_page,
        "anchor": "pad_read",
        "kind": "event",
        "title": "pad_read",
        "cName": "tgg_event_pad_read_fn pad_read tgg_pads",
        "signature": "typedef void tgg_event_pad_read_fn(tgg_pads* pads)",
        "text": one_line_summary(plain_text(pad_read_doc)),
    })
    pages["events.md"] = "".join(ev_out)

    # ---- 3. Handle pages: fighter, player, item ----
    handle_meta = {
        "fighter": ("Fighter", "fighter", "Read fighter state, action, position, percent, hitstun, and attributes, or modify fighters from simulation events."),
        "player": ("Player", "player", "Read a player's kind, team, stocks, and HUD coordinates."),
        "item": ("Item", "item", "Read an active item's kind, position, and owner."),
    }
    for kind in HANDLES:
        h_info = table["handles"][kind]
        h_title, h_label, h_desc = handle_meta[kind]
        h_page = f"reference/{kind}"
        lo, hi = HANDLE_RANGE[kind]
        t_luau = LUAU_TYPE[kind]
        members = scripted_by_ns.get(kind, [])
        ns_funcs = [(k, n, e) for k, n, e in members if k == "function"]
        props = [(k, n, e) for k, n, e in members if k == "property"]
        methods = [(k, n, e) for k, n, e in members if k == "method"]
        has_at = any(n == f"{kind}.at" for _, n, _ in ns_funcs)

        out = [
            md_frontmatter(h_title, h_desc, label=h_label),
            f"\n{clean_doc_links(luau_words(h_info['doc'].strip(), table))}\n\n"
            f"C handle type: `{h_info['c']}` (`{h_info['none']}` represents `nil`).\n",
            "\n## Summary\n\n| Member | Kind | Side | Summary |\n| --- | --- | --- | --- |\n",
        ]
        if not has_at:
            out.append(f"| [`tgg.{kind}.at`](#at) | function | `sim.luau` or `view.luau` | Look up a `{t_luau}` handle by number ({lo} to {hi}). |\n")
        for _, sname, e in ns_funcs:
            leaf = sname.split(".", 1)[1]
            out.append(f"| [`tgg.{sname}`](#{heading_slug(leaf)}) | function | {side_badge(e['script'])} | {md_escape_cell(one_line_summary(doc_of(e)))} |\n")
        out.append(f"| [`{kind}.number`](#number) | property | `sim.luau` or `view.luau` | The handle's numeric id ({lo} to {hi}). |\n")
        for _, sname, e in props:
            leaf = sname.split(".", 1)[1]
            out.append(f"| [`{sname}`](#{heading_slug(leaf)}) | property | {side_badge(e['script'])} | {md_escape_cell(one_line_summary(doc_of(e)))} |\n")
        for _, sname, e in methods:
            leaf = sname.split(":", 1)[1]
            out.append(f"| [`{sname}`](#{heading_slug(leaf)}) | method | {side_badge(e['script'])} | {md_escape_cell(one_line_summary(doc_of(e)))} |\n")

        out.append("\n## Lookup\n")
        if not has_at:
            at_sig = f"tgg.{kind}.at(n: number): {t_luau}?"
            at_doc = f"Returns the `{t_luau}` handle with number `n` ({lo} to {hi}), or `nil` if out of range."
            out.append(f"\n### at\n\n```luau\n{at_sig}\n```\n\n`sim.luau` or `view.luau` · `read` · since `{SCRIPT_SINCE}`\n\n{at_doc}\n")
            symbols.append({
                "page": h_page,
                "anchor": "at",
                "kind": "function",
                "title": f"tgg.{kind}.at",
                "signature": at_sig,
                "text": one_line_summary(plain_text(at_doc)),
            })
        for _, sname, e in ns_funcs:
            leaf = sname.split(".", 1)[1]
            out.append(render_script_entry(e, leaf, h_page))

        out.append("\n## Properties\n")
        num_sig = f"{kind}.number: number"
        num_doc = f"The handle's number ({lo} to {hi}), matching the integer value of `{h_info['c']}` in C."
        out.append(f"\n### number\n\n```luau\n{num_sig}\n```\n\n`sim.luau` or `view.luau` · `read` · since `{SCRIPT_SINCE}`\n\n{num_doc}\n")
        symbols.append({
            "page": h_page,
            "anchor": "number",
            "kind": "property",
            "title": f"{kind}.number",
            "signature": num_sig,
            "text": one_line_summary(plain_text(num_doc)),
        })
        for _, sname, e in props:
            leaf = sname.split(".", 1)[1]
            out.append(render_script_entry(e, leaf, h_page))

        if methods:
            out.append("\n## Methods\n")
            for _, sname, e in methods:
                leaf = sname.split(":", 1)[1]
                out.append(render_script_entry(e, leaf, h_page))

        c_only = c_only_by_header.get(kind, [])
        for e in c_only:
            emitted_functions.add(e["name"])
        out.append(render_c_only_section(c_only, table, docs, h_page, symbols))
        pages[f"{kind}.md"] = "".join(out)

    # ---- 4. Namespace pages ----
    def struct_type_entry(key):
        st = table["structs"][key]
        tname = st["luau"]
        tdoc = clean_doc_links(luau_words(st["doc"].strip(), table))
        fields = [
            (f["name"], luau_field_type(f["type"], f), clean_doc_links(luau_words(f["doc"].strip(), table, f["type"] == "bool")))
            for f in st["fields"]
        ]
        tsig = f"type {tname} = {{\n" + "".join(f"    {fn}: {ft},\n" for fn, ft, _ in fields) + "}"
        return (tname, tdoc, tsig, fields)

    ns_types = {
        "match": [
            struct_type_entry("match"),
            struct_type_entry("match_player"),
            (
                "ChooseHow",
                "Options for `tgg.match.choose`.",
                "type ChooseHow = {\n    start: Match?,\n    stage: string?,\n}",
                [
                    ("start", "Match?", "Initial rules and picks for character select (`nil` for VS defaults)."),
                    ("stage", "string?", "Fixed stage content id to skip stage select (`nil` to let players pick)."),
                ],
            ),
        ],
        "draw": [
            (
                "Color",
                "RGBA color with 0-255 channels. `a` defaults to 255 (opaque) when omitted.",
                "type Color = { r: number, g: number, b: number, a: number? }",
                [("r", "number", "Red channel (0-255)."), ("g", "number", "Green channel (0-255)."), ("b", "number", "Blue channel (0-255)."), ("a", "number?", "Alpha channel (0-255, default 255).")],
            ),
            (
                "Rect",
                "A rectangle in the 640x480 screen coordinate space.",
                "type Rect = { x: number, y: number, w: number, h: number }",
                [("x", "number", "Left edge in 640x480 coordinates."), ("y", "number", "Top edge in 640x480 coordinates."), ("w", "number", "Width."), ("h", "number", "Height.")],
            ),
            (
                "Image",
                "An opaque handle to an image loaded with `tgg.image.*`.",
                "type Image = typeof(newproxy())",
                [],
            ),
        ],
        "screen": [
            ("Screen", "An opaque handle returned by `tgg.screen.add`.", "type Screen = typeof(newproxy())", []),
            (
                "ScreenSpec",
                "Callbacks and metadata passed to `tgg.screen.add`.",
                "type ScreenSpec = {\n    title: string?,\n    enter: ((from_match: boolean) -> ())?,\n    frame: (() -> ())?,\n    draw: (() -> ())?,\n    leave: (() -> ())?,\n}",
                [
                    ("title", "string?", "Row label on the Mods page; omit to keep the screen off the Mods page."),
                    ("enter", "((from_match: boolean) -> ())?", "Called when the screen opens (`from_match` is true when returning from a match it started)."),
                    ("frame", "(() -> ())?", "Called once per frame while shown."),
                    ("draw", "(() -> ())?", "Called during `hud_draw` while shown."),
                    ("leave", "(() -> ())?", "Called when the screen closes."),
                ],
            ),
        ],
        "menu": [
            (
                "MenuEntry",
                "Description for `tgg.menu.add` and `tgg.menu.change`.",
                "type MenuEntry = {\n    label: string?,\n    description: string?,\n    after: string?,\n    hidden: boolean?,\n    screen: Screen?,\n    action: (() -> ())?,\n    submenu: string?,\n    describe: (() -> string)?,\n    leave: (() -> ())?,\n    picture: string?,\n}",
                [
                    ("label", "string?", "Menu row label (about 16 characters fit)."),
                    ("description", "string?", "Help line shown under the menu while selected."),
                    ("after", "string?", "Menu entry id this entry appears after."),
                    ("hidden", "boolean?", "Hides the entry when true."),
                    ("screen", "Screen?", "Screen to open when selected."),
                    ("action", "(() -> ())?", "Callback run when selected."),
                    ("submenu", "string?", "Submenu id to open when selected."),
                    ("describe", "(() -> string)?", "Per-frame dynamic description callback."),
                    ("leave", "(() -> ())?", "Called when leaving the submenu."),
                    ("picture", "string?", "Game entry id whose preview picture shows beside this entry."),
                ],
            ),
        ],
        "input": [
            (
                "Controller",
                "Local controller snapshot returned by `tgg.input.controller` (outside simulation).",
                "type Controller = {\n    held: number,\n    pressed: number,\n    released: number,\n    stick_x: number,\n    stick_y: number,\n    cstick_x: number,\n    cstick_y: number,\n    trigger_l: number,\n    trigger_r: number,\n}",
                [
                    ("held", "number", "Bitmask of `tgg.button.*` flags currently held."),
                    ("pressed", "number", "Bitmask of `tgg.button.*` flags pressed since the last shown frame."),
                    ("released", "number", "Bitmask of `tgg.button.*` flags released since the last shown frame."),
                    ("stick_x", "number", "Control stick X (-1 to 1)."),
                    ("stick_y", "number", "Control stick Y (-1 to 1, up positive)."),
                    ("cstick_x", "number", "C-stick X (-1 to 1)."),
                    ("cstick_y", "number", "C-stick Y (-1 to 1, up positive)."),
                    ("trigger_l", "number", "Analog left trigger (0 to 1)."),
                    ("trigger_r", "number", "Analog right trigger (0 to 1)."),
                ],
            ),
        ],
        "snapshot": [
            ("Snapshot", "An opaque simulation snapshot handle returned by `tgg.snapshot.save`.", "type Snapshot = typeof(newproxy())", []),
        ],
    }

    # (page_slug, title, label, description, header_for_intro, subgroups, c_only_headers)
    # subgroups: list of (section_heading, namespace_key, script_only_names, prefix_in_heading)
    namespace_specs = [
        ("match", "Match", "match",
         "Build, inspect, start, and finish matches, plus Match and MatchPlayer types.",
         "match", [("Functions", "match", ["match.missing"], False)], ["match"]),
        ("stage", "Stage", "stage",
         "Read the current stage id, blast zones, camera bounds, and spawn points.",
         "stage", [("Functions", "stage", [], False)], ["stage"]),
        ("mode", "Mode", "mode",
         "Read the current game mode, pause screen state, and single-player status.",
         "mode", [("Functions", "mode", [], False)], ["mode"]),
        ("pad", "Pad", "pad",
         "Read deterministic per-port controller state inside simulation code.",
         "pad", [("Functions", "pad", [], False)], ["pad"]),
        ("draw", "Draw, image, and sound", "draw",
         "Draw shapes, text, and images over the game, tint fighters, and play local sound effects.",
         "draw", [("Drawing", "draw", [], False), ("Images", "image", [], True), ("Sound", "sound", [], True)], ["draw"]),
        ("screen", "Screen", "screen",
         "Register, open, and close custom full-screen menus and shared online screens.",
         "screen", [("Functions", "screen", ["screen.add"], False)], ["screen"]),
        ("menu", "Menu", "menu",
         "Add or change entries in the game's menus and open the on-screen keyboard.",
         "menu", [("Functions", "menu", ["menu.add", "menu.change"], False)], ["menu"]),
        ("input", "Input", "input",
         "Read local controller, menu navigation, and keyboard input from presentation code.",
         "input", [("Functions", "input", [], False)], ["input"]),
        ("control", "Control", "control",
         "Boot straight into a mode or match, pause, step frames, set speed, and fast-forward offline.",
         "control", [("Functions", "control", [], False)], ["control"]),
        ("snapshot", "Snapshot", "snapshot",
         "Save and restore simulation snapshots offline for training tools and drills.",
         "snapshot", [("Functions", "snapshot", [], False)], ["snapshot"]),
        ("session", "Session", "session",
         "Inspect online session players, local seat, shared menu input, and shared RNG.",
         "session", [("Functions", "session", [], False)], ["session"]),
        ("save", "Save", "save",
         "Read and change VS rules, random stage switch toggles, and unlocks on the save.",
         "save", [("Functions", "save", [], False)], ["save"]),
        ("content", "Content", "content",
         "List installed characters and stages and look up costumes and stage display names.",
         "content", [("Functions", "content", ["content.stages", "content.characters", "content.resolve_file"], False)], ["content"]),
        ("data", "Data and files", "data",
         "Read, write, list, and remove files in your mod's data folder, plus C file utilities.",
         "files", [("Mod data", "data", ["data.read", "data.write", "data.list", "data.remove"], False),
                   ("Files", "files", ["files.hotload", "files.hotload_clear"], True)], ["files"]),
        ("status", "Status", "status",
         "Publish sandboxed MEP-2 status topics and events under your mod's namespace.",
         "status", [("Functions", "status", ["status.set", "status.emit"], False)], ["status"]),
        ("handoff", "Handoff", "handoff",
         "Register capability-gated MEP-3 local handoff actions under your mod's namespace.",
         "handoff", [("Functions", "handoff", ["handoff.on"], False)], ["handoff"]),
    ]

    for slug, title, label, desc, intro_hdr, subgroups, c_hdrs in namespace_specs:
        page_id = f"reference/{slug}"
        intro = clean_doc_links(luau_words(table["headers"][intro_hdr]["doc"].strip(), table))
        out = [md_frontmatter(title, desc, label=label), f"\n{intro}\n"]

        # Summary table across all scripted subgroups
        out.append("\n## Summary\n\n| Member | Side | Summary |\n| --- | --- | --- |\n")
        for _, ns_key, so_names, prefix_h in subgroups:
            for so in so_names:
                _, side, _, _, sdoc, _ = script_only_map[so]
                heading = so if prefix_h else so.split(".", 1)[1]
                out.append(f"| [`tgg.{so}`](#{heading_slug(heading)}) | {side_badge(side)} | {md_escape_cell(one_line_summary(sdoc))} |\n")
            for _, sname, e in scripted_by_ns.get(ns_key, []):
                heading = sname if prefix_h else sname.split(".", 1)[1]
                out.append(f"| [`tgg.{sname}`](#{heading_slug(heading)}) | {side_badge(e['script'])} | {md_escape_cell(one_line_summary(doc_of(e)))} |\n")

        if slug in ns_types:
            out.append(render_type_section(ns_types[slug], page_id, symbols))

        for sec_title, ns_key, so_names, prefix_h in subgroups:
            out.append(f"\n## {sec_title}\n")
            for so in so_names:
                heading = so if prefix_h else so.split(".", 1)[1]
                out.append(render_script_only_entry(so, heading, page_id))
            for _, sname, e in scripted_by_ns.get(ns_key, []):
                heading = sname if prefix_h else sname.split(".", 1)[1]
                out.append(render_script_entry(e, heading, page_id))

        c_only = []
        for ch in c_hdrs:
            c_only.extend(c_only_by_header.get(ch, []))
        for e in c_only:
            emitted_functions.add(e["name"])
        out.append(render_c_only_section(c_only, table, docs, page_id, symbols))
        pages[f"{slug}.md"] = "".join(out)

    # ---- 5. reference/constants.md ----
    const_page = "reference/constants"
    const_groups = []
    for group in table["constants"]:
        side = group.get("script") or "both"
        if side == "no":
            continue
        ns = const_namespace(group["prefix"])
        if group.get("hand_written"):
            raw_vals = hand_written_constants(table, mods, group)
            rows = [
                (
                    ("DIGIT_" if cname[len(group["prefix"]):][0].isdigit() else "") + cname[len(group["prefix"]):],
                    cname,
                    int(str(val), 0),
                    "",
                )
                for cname, val in raw_vals
            ]
        else:
            rows = [
                (v[0], group["prefix"] + v[0], int(str(v[1]), 0), v[2] if len(v) > 2 else "")
                for v in group["values"]
            ]
        raw_gdoc = group.get("doc") or f"Constants defined in `{table['headers'][group['header']].get('public', table['headers'][group['header']]['file'])}`."
        gdoc = clean_doc_links(luau_words(" ".join(raw_gdoc.split()), table))
        const_groups.append((ns, group["prefix"], side, group["since"], gdoc, rows))

    c_out = [
        md_frontmatter(
            "Constants",
            "All tgg.* constant namespaces for actions, modes, buttons, keys, rules, fighter attributes, and checks.",
            label="Constants",
        ),
        "\nNamed constants live under `tgg.<group>.<NAME>` in Luau and `TGG_<GROUP>_<NAME>` in C.\n",
        "\n## Groups\n\n| Namespace | C prefix | Side | Count | Description |\n| --- | --- | --- | --- | --- |\n",
    ]
    for ns, prefix, side, _, gdoc, rows in const_groups:
        anc = heading_slug(f"tgg.{ns}")
        c_out.append(f"| [`tgg.{ns}`](#{anc}) | `{prefix}*` | {side_badge(side)} | {len(rows)} | {md_escape_cell(one_line_summary(gdoc))} |\n")

    for ns, prefix, side, since, gdoc, rows in const_groups:
        heading = f"tgg.{ns}"
        anc = heading_slug(heading)
        has_docs = any(r[3] for r in rows)
        c_out.append(f"\n## {heading}\n\n{side_badge(side)} · since `{since}` · C prefix `{prefix}*`\n\n{gdoc}\n\n")
        if has_docs:
            c_out.append("| Luau | C | Value | Description |\n| --- | --- | --- | --- |\n")
            for lname, cname, val, rdoc in rows:
                ldoc = clean_doc_links(luau_words(rdoc, table)) if rdoc else ""
                c_out.append(f"| `tgg.{ns}.{lname}` | `{cname}` | `{val}` | {md_escape_cell(ldoc)} |\n")
                symbols.append({
                    "page": const_page,
                    "anchor": anc,
                    "kind": "constant",
                    "title": f"tgg.{ns}.{lname}",
                    "cName": cname,
                    "signature": f"tgg.{ns}.{lname} = {val}",
                    "text": one_line_summary(plain_text(ldoc or gdoc)),
                })
        else:
            c_out.append("| Luau | C | Value |\n| --- | --- | --- |\n")
            for lname, cname, val, _ in rows:
                c_out.append(f"| `tgg.{ns}.{lname}` | `{cname}` | `{val}` |\n")
                symbols.append({
                    "page": const_page,
                    "anchor": anc,
                    "kind": "constant",
                    "title": f"tgg.{ns}.{lname}",
                    "cName": cname,
                    "signature": f"tgg.{ns}.{lname} = {val}",
                    "text": one_line_summary(plain_text(gdoc)),
                })
    pages["constants.md"] = "".join(c_out)

    # Sanity check: 100% coverage of curated.json functions and SCRIPT_ONLY
    all_fns = {e["name"] for e in table["functions"]}
    missing_fns = sorted(all_fns - emitted_functions)
    if missing_fns:
        die(f"reference_docs missed functions: {', '.join(missing_fns)}")
    missing_so = sorted(set(script_only_map) - emitted_script_only)
    if missing_so:
        die(f"reference_docs missed SCRIPT_ONLY: {', '.join(missing_so)}")

    return pages, symbols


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
# from code, and the mod's own data folder. (name, side, Luau parameters, result, doc, since)
SCRIPT_ONLY = [
    ("screen.add", "both", "id: string, screen: ScreenSpec", "Screen",
     "Adds a screen, `id` a-z, 0-9, '.', '-' and '_'. Called while the file loads. With a `title` "
     "it's a row on the Mods page; open it from code with tgg.screen.open, or from a menu entry. "
     "In sim.luau it's a shared screen: its `enter`, `frame` and `leave` run in step on every game "
     "in a session, and view.luau adds the same id with `draw` only.", "1.0"),
    ("menu.add", "view", "id: string, entry: MenuEntry", "()",
     "Adds an entry to one of the game's menus, by its id (\"main/drills\": the menu, then the "
     "entry's own name). Called while view.luau loads.", "1.0"),
    ("menu.change", "view", "id: string, entry: MenuEntry", "()",
     "Changes one of the game's own entries (\"main/vs\"): what's given replaces it. Called while "
     "view.luau loads; one mod changes an entry.", "1.0"),
    ("data.read", "view", "name: string", "string?",
     "A file from the mod's data folder (`mod-data/<id>` in the port's data folder), or nil when "
     "there's none. Names are a-z, 0-9, '.', '-' and '_', up to 64 characters.", "1.0"),
    ("data.write", "view", "name: string, text: string", "boolean",
     "Writes a file to the mod's data folder, whole, replacing it: false when it can't. Up to 1 MB.", "1.0"),
    ("data.list", "view", "", "{ string }",
     "The names of the files in the mod's data folder, sorted.", "1.0"),
    ("data.remove", "view", "name: string", "boolean",
     "Removes a file from the mod's data folder: false when there was none.", "1.0"),
    ("files.hotload", "view", "disc_path: string, data_file: string", "(boolean, boolean, string?, boolean)",
     "Offline only: converts `data_file` from the mod's data folder as `disc_path` (for example "
     "\"PlFxNr.dat\" or \"GrPs.dat\"), maps its archives, routes future offline loads of "
     "`disc_path` to it, and swaps matching live fighters in-place without restarting the match. "
     "Returns ok, looks_only, any reason or error, and whether a live fighter was swapped in-place.", "1.1"),
    ("files.hotload_clear", "view", "disc_path: string?", "boolean",
     "Clears one offline hotload override for `disc_path`, or all of them when nil, refreshing "
     "matching live fighters in-place. Returns true if any live fighter was swapped.", "1.1"),
    ("match.missing", "both", "match: Match", "string?",
     "The first character or stage `match` names that isn't installed, as its content id, "
     "or nil when it has them all. For a match from somewhere else (another game, a file): "
     "tgg.match.play gives false and why for such a match, rather than an error.", "1.0"),
    ("content.stages", "both", "", "{ string }",
     "Every stage there is, its own and the mods' added ones, as content ids (\"melee/battlefield\").", "1.0"),
    ("content.characters", "both", "", "{ string }",
     "Every character there is, its own and the mods' added ones, as content ids (\"melee/fox\").", "1.0"),
    ("content.resolve_file", "both", "disc_path: string", "(string?, string?, number?)",
     "Resolves a disc filename (\"PlFxOr.dat\", \"GrPs.dat\") against the game's tables: returns "
     "(\"costume\", character_id, costume_slot), (\"stage\", stage_id, nil), or nil for other files.", "1.1"),
    ("status.set", "view", "key: string?, value: any", "boolean",
     "Sets or clears a custom MEP-2 state topic under this mod's namespace (`x.mod.<mod_id>.<key>`, "
     "or `x.mod.<mod_id>` when `key` is nil or empty). `value` is encoded as compact JSON (tables, "
     "strings, finite numbers, booleans), or pass `nil` to clear the topic. Returns true on success.", "1.2"),
    ("status.emit", "view", "event: string, value: any?", "boolean",
     "Broadcasts a one-shot custom MEP-2 event under this mod's namespace (`x.mod.<mod_id>.<event>`). "
     "`value` is encoded as compact JSON, defaulting to `{}` when nil or omitted. Returns true on success.", "1.2"),
    ("handoff.on", "view", "action: string, callback: ((payload: { [string]: any }) -> (boolean?, string?))?", "boolean",
     "Registers a capability-gated MEP-3 handoff handler for `x.mod.<mod_id>.<action>`, or unregisters "
     "it when `callback` is nil. Call at the top level of `view.luau` or in `tgg.on.init` so the "
     "capability is advertised in the MEP-3 handshake. Returning `true` or `nil` acknowledges OK; "
     "returning `false, reason` or raising an error acknowledges REJECTED with that reason.", "1.2"),
    ("mod", "view", "id: string", "{ [string]: (...any) -> any }?",
     "The mod `id` when it's loaded and on, or nil: a table of the functions it offers scripts "
     "(a native mod's `assets/script-api.json`), empty for a mod that offers none. Its functions "
     "are called as presentation code, from view.luau. A mod that needs another lists it in its "
     "manifest's \"depends\"; one that only uses it when it's there checks for nil.", "1.0"),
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
    for name, side, _, _, _, since in SCRIPT_ONLY:
        since_minor(since, name)
        out.append(f'TGG_SCRIPT_CALL(function, "{name}", "", "{side}", 0, "{since}", "")\n')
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


SCRIPT_BIND_RET = SIMPLE | {"rect", "image", "u32", "size"}
SCRIPT_BIND_PARAM = SIMPLE | {"color", "image", "const struct:rect", "out float", "out int"}


def script_bound(entry):
    """A call script_bind.inc generates a Luau binding for: plain types plus composite
    color/rect/image/points/text-out/out-scalar wrappers."""
    if not scripted(entry) or entry.get("script_manual"):
        return False
    if entry["returns"] not in SCRIPT_BIND_RET:
        return False
    params = entry["params"]
    i = 0
    while i < len(params):
        _, kind = params[i]
        if kind in ("points", "text out") and i + 1 < len(params) and params[i + 1][1] == "int":
            i += 2
            continue
        if kind not in SCRIPT_BIND_PARAM:
            return False
        i += 1
    return True


def match_marshal_text(table):
    """Declarative Match / MatchPlayer table push/check helpers generated from curated.json."""
    out = []
    match_fields = table["structs"]["match"]["fields"]
    player_fields = table["structs"]["match_player"]["fields"]

    # Match scalar fields push
    out.append("static void bind_match_push_fields(lua_State* L, const tgg_match* m)\n{\n")
    for f in match_fields:
        name, ftype = f["name"], f["type"]
        if name in ("players", "rest"):
            continue
        getter = f.get("c_get", f"tgg_match_{name}")
        if ftype == "string":
            out.append(f'    set_string(L, "{name}", {getter}(m));\n')
        elif ftype == "bool":
            out.append(f'    set_bool(L, "{name}", {getter}(m) != 0);\n')
        else:
            out.append(f'    set_number(L, "{name}", {getter}(m));\n')
    out.append("}\n\n")

    # Match scalar fields check
    out.append("static void bind_match_check_fields(lua_State* L, int idx, tgg_match* m)\n{\n")
    out.append("    int v;\n")
    for f in match_fields:
        name, ftype = f["name"], f["type"]
        if name in ("stage", "players", "rest"):
            continue
        setter = f.get("c_set", f"tgg_match_set_{name}")
        if ftype == "int":
            lo, hi = f["range"]
            out.append(f'    if (match_int(L, idx, "match", "{name}", {lo}, {hi}, &v)) {{\n')
            out.append(f"        {setter}(m, v);\n    }}\n")
        elif ftype == "bool":
            out.append(f'    if (match_bool(L, idx, "match", "{name}", &v)) {{\n')
            out.append(f"        {setter}(m, v);\n    }}\n")
        elif ftype == "float":
            lo, hi = f["range"]
            out.append(f'    lua_getfield(L, idx, "{name}");\n')
            out.append("    if (!lua_isnil(L, -1)) {\n")
            out.append("        const double r = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : NAN;\n")
            out.append(f"        if (!(r >= {lo} && r <= {hi})) {{\n")
            out.append(f'            luaL_error(L, "match.{name} is a number from {lo} to {hi}");\n')
            out.append("        }\n")
            out.append(f"        {setter}(m, (float) r);\n")
            out.append("    }\n    lua_pop(L, 1);\n")
    out.append("}\n\n")

    # MatchPlayer fields push
    out.append("static void bind_match_player_push_fields(lua_State* L, const tgg_match* m, int i)\n{\n")
    for f in player_fields:
        name, ftype = f["name"], f["type"]
        getter = f.get("c_get", f"tgg_match_{name}")
        if ftype == "string":
            out.append(f'    set_string(L, "{name}", {getter}(m, i));\n')
        elif f.get("omit_negative"):
            out.append(f"    const int {name}_v = {getter}(m, i);\n")
            out.append(f"    if ({name}_v >= 0) {{\n")
            out.append(f'        set_number(L, "{name}", {name}_v);\n    }}\n')
        else:
            out.append(f'    set_number(L, "{name}", {getter}(m, i));\n')
    out.append("}\n\n")

    # MatchPlayer scalar fields check
    out.append("static void bind_match_player_check_fields(lua_State* L, int p, const char* what, tgg_match* m, int i)\n{\n")
    out.append("    int v;\n")
    for f in player_fields:
        name, ftype = f["name"], f["type"]
        if ftype == "string":
            continue
        setter = f.get("c_set", f"tgg_match_set_{name}")
        lo, hi = f["range"]
        cond = f'match_int(L, p, what, "{name}", {lo}, {hi}, &v)'
        if f.get("skip_zero"):
            cond += " && v > 0"
        out.append(f"    if ({cond}) {{\n")
        out.append(f"        {setter}(m, i, v);\n    }}\n")
    out.append("}\n\n")
    return "".join(out)


def script_bind_text(table):
    """The functions the port gives scripts (host/script_api.cpp), each checking its
    arguments the one way: TGG_SCRIPT_BINDINGS(X) names them as the list does"""
    out = [
        "/* Made by mods/api/gen.py from curated.json: don't edit. */\n",
        "#ifdef __cplusplus\nextern \"C\" {\n#endif\n",
    ]
    # Forward declarations for generated-header calls (hand-written headers like tgg/draw.h
    # are included directly by host/script_api.cpp).
    out.append('#include "tgg/gen/handles.h"\n\n')
    for e in table["functions"]:
        if bound(e):
            out.append(signature(e) + ";\n")
    out.append("#ifdef __cplusplus\n}\n#endif\n\n")
    names = []
    for e in table["functions"]:
        if not script_bound(e):
            continue
        _, name = script_name(e, table)
        lines, args, out_pushes = [], [], []
        opt_white = set(e.get("script_opt_white", []))
        params = e["params"]
        i = 0
        at = 1
        while i < len(params):
            pname, kind = params[i]
            if kind == "points" and i + 1 < len(params) and params[i + 1][1] == "int":
                lines.append(f"    float a{i}[2 * TGG_DRAW_MAX_POINTS];")
                lines.append(f"    const int a{i + 1} = check_points(L, {at}, a{i});")
                args += [f"a{i}", f"a{i + 1}"]
                i += 2
                at += 1
                continue
            if kind == "text out" and i + 1 < len(params) and params[i + 1][1] == "int":
                lines.append(f"    char a{i}[1024];")
                args += [f"a{i}", f"(int) sizeof a{i}"]
                out_pushes.append(f"    lua_pushstring(L, a{i});")
                i += 2
                continue
            if kind in HANDLES:
                lines.append(f"    const {C_TYPE[kind]} a{i} = tgg_script_check_handle(L, {at}, {HANDLE_TAG[kind]});")
                args.append(f"a{i}")
                at += 1
            elif kind == "int":
                lines.append(f'    const int a{i} = tgg_script_check_int(L, {at}, "{pname}");')
                args.append(f"a{i}")
                at += 1
            elif kind == "float":
                lines.append(f'    const float a{i} = tgg_script_check_float(L, {at}, "{pname}");')
                args.append(f"a{i}")
                at += 1
            elif kind == "bool":
                lines.append(f'    const int a{i} = tgg_script_check_bool(L, {at}, "{pname}");')
                args.append(f"a{i}")
                at += 1
            elif kind == "string":
                lines.append(f'    const char* a{i} = tgg_script_check_string(L, {at}, "{pname}");')
                args.append(f"a{i}")
                at += 1
            elif kind == "color":
                if pname in opt_white:
                    lines.append(
                        f"    const tgg_color a{i} = lua_isnoneornil(L, {at}) "
                        f"? tgg_color{{255, 255, 255, 255}} : check_color(L, {at});"
                    )
                else:
                    lines.append(f"    const tgg_color a{i} = check_color(L, {at});")
                args.append(f"a{i}")
                at += 1
            elif kind == "image":
                lines.append(f"    const tgg_image* a{i} = check_image(L, {at});")
                args.append(f"a{i}")
                at += 1
            elif kind == "const struct:rect":
                lines.append(f"    const bool has_a{i} = !lua_isnoneornil(L, {at});")
                lines.append(f"    const tgg_rect val_a{i} = has_a{i} ? check_rect(L, {at}) : tgg_rect{{}};")
                args.append(f"has_a{i} ? &val_a{i} : nullptr")
                at += 1
            elif kind == "out float":
                lines.append(f"    float a{i} = 0;")
                args.append(f"&a{i}")
                out_pushes.append(f"    lua_pushnumber(L, a{i});")
            elif kind == "out int":
                lines.append(f"    int a{i} = 0;")
                args.append(f"&a{i}")
                out_pushes.append(f"    lua_pushinteger(L, a{i});")
            else:
                die(f"{e['name']}: unhandled script_bind param kind {kind}")
            i += 1
        if e.get("script_shape"):
            lines.append("    shape_room(L);")
        if "script_mod_call" in e:
            call_args = ", ".join(["tgg_script_mod(L)"] + args)
            call = f"{e['script_mod_call']}({call_args})"
        else:
            call = f"{e['name']}({', '.join(args)})"
        r = e["returns"]
        pause = bool(e.get("script_budget_pause"))
        ret_count = len(out_pushes) + (0 if r == "void" else 1)
        if r == "void":
            if pause:
                lines += ["    {", "        BudgetPause pause(L);", f"        {call};", "    }"]
            else:
                lines.append(f"    {call};")
            lines += out_pushes
            lines.append(f"    return {ret_count};")
        else:
            ret_ctype = ctype(r, table)
            if pause:
                lines += [
                    f"    {ret_ctype} res;",
                    "    {",
                    "        BudgetPause pause(L);",
                    f"        res = {call};",
                    "    }",
                ]
                expr = "res"
            elif out_pushes:
                lines.append(f"    const {ret_ctype} res = {call};")
                expr = "res"
            else:
                expr = call
            lines += out_pushes
            if r in ("int", "float", "u32", "size"):
                lines.append(f"    lua_pushnumber(L, (double) {expr});")
            elif r == "bool":
                lines.append(f"    lua_pushboolean(L, {expr} != 0);")
            elif r == "string":
                lines.append(f"    tgg_script_push_string(L, {expr});")
            elif r == "rect":
                lines.append(f"    push_rect(L, {expr});")
            elif r == "image":
                lines.append(f"    push_image(L, {expr});")
            else:
                lines.append(f"    tgg_script_push_handle(L, {HANDLE_TAG[r]}, {expr});")
            lines.append(f"    return {ret_count};")
        out.append(f"static int bind_{e['name']}(lua_State* L)\n{{\n" + "\n".join(lines) + "\n}\n\n")
        names.append((name, e["name"]))
    out.append(match_marshal_text(table))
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
    text = re.sub(r"\b([a-z_][a-z0-9_]*)->([a-z_][a-z0-9_]*)\b", r"\1.\2", text)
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
    for name, side, params, ret, doc, since in SCRIPT_ONLY:
        if "." not in name:
            flat_only.append((name, side, params, ret, doc, since))
            continue
        ns, leaf = name.split(".")
        spaces.setdefault(ns, []).append((leaf, {"name": name, "doc": doc, "script": side,
                                                 "since": since, "only": (params, ret)}))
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
                tags = []
                if e["script"] != "both":
                    tags.append(f"{e['script']}.luau")
                if e["since"] != SCRIPT_SINCE:
                    tags.append(f"since {e['since']}")
                where = f" ({'; '.join(tags)})" if tags else ""
                out.append(luau_doc(f"{e['doc']}{where}"))
                out.append(f"function {ns}.{leaf}({params}): {ret}{stub_body(ret)} end\n\n")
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
    for name, side, params, ret, doc, since in flat_only:
        tags = [f"{side}.luau"] if side != "both" else []
        if since != SCRIPT_SINCE:
            tags.append(f"since {since}")
        where = f" ({'; '.join(tags)})" if tags else ""
        out.append(luau_doc(f"{doc}{where}"))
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
    ref_pages, ref_symbols = reference_docs(table, mods)
    ref_dir = os.path.join(mods, "..", "docs", "reference")
    for filename, content in ref_pages.items():
        write(os.path.join(ref_dir, filename), content)
    write(
        os.path.join(mods, "api", "doc-symbols.json"),
        json.dumps(ref_symbols, indent=2) + "\n",
    )


main()
