/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The lister: what a script file names, read from its source with Luau's own
 * parser, before it runs. The port gives a script exactly what its files
 * list, and its class follows from the list (docs/scripts.md). Built into the
 * port (script.cpp) and into the SDK's tgg-script tool, so both answer the
 * same.
 */
#ifndef TGG_SCRIPT_LIST_H
#define TGG_SCRIPT_LIST_H

#include <string>
#include <vector>

namespace tgg_script {

/* What a script can use, from curated.json (script_list.inc) */
struct Call {
    const char* kind; /* "function", "property" or "method" */
    const char* name; /* "random", "stage.camera_left", "fighter.percent", "fighter:set_x" */
    const char* c_name;
    const char* side; /* "sim", "view" or "both" */
    int gameplay;     /* 1 it changes a match, 2 only when sim.luau uses it, 0 not */
    const char* since;
    /* Where sim.luau may call it: "shared" (a shared screen's code), "sim" (any sim
     * event), the events ("fighter_update,tick"), or "" for anywhere */
    const char* where;
};
struct Event {
    const char* name;
    const char* side; /* "sim" or "view" */
    bool changeable;
    bool gameplay;
    const char* since;
};
/* A constant: "mode.VS" */
struct Const {
    const char* name;
    double value;
    const char* side;
    const char* since;
};
/* A handle's kind: its light userdata tag, and the numbers tgg.<kind>.at takes */
struct Handle {
    const char* name; /* "fighter" */
    int tag;
    double lowest, highest;
};
const std::vector<Call>& calls();
const std::vector<Event>& events();
const std::vector<Const>& consts();
const std::vector<Handle>& handles();
const Event* find_event(const std::string& name);
/* "1.9" before "1.10" */
bool older(const std::string& a, const std::string& b);
const Const* find_const(const std::string& name);

/* The port's own functions in tgg, which every script has */
bool builtin(const std::string& name, bool sim);

/* One use of a name, where it is */
struct Use {
    std::string name; /* as calls() names it, or "on", "change", "state", ... */
    std::string file;
    int line;
};

struct Listing {
    std::vector<std::string> refusals; /* "sim.luau:3: ..." */
    std::vector<std::string> warnings; /* tgg-script check's: "sim.luau:3: ..." */
    std::vector<Use> names;            /* every tgg name used, once each */
    std::vector<Use> on, change;       /* events watched and changed */
    std::vector<Use> requires_;        /* "./name", as written; not "@tgg" */
    /* The first use that changes a match: "changes fighter_damage, sim.luau:2" */
    std::string gameplay;
    /* The lowest API version the names it uses need ("1.3"), or "" for the first */
    std::string needs;
};

/* Lists one file of a script: `file` its name as shown ("sim.luau"), `sim`
 * whether it runs in the simulation (sim.luau and what it requires). Adds to
 * *out. */
void list(const std::string& file, const std::string& source, bool sim, Listing* out);

/* Mod `mod`'s listing for its sim.luau (sim) or view.luau and what each
 * requires, once tgg_script_open has read it; NULL without that file */
const Listing* listing_of(int mod, bool sim);

/* Why `source` isn't a script's source (bytecode, too big, not text), or "" */
std::string not_source(const std::string& source);

/* The largest script file */
enum { MAX_SOURCE = 1 << 20 };

} // namespace tgg_script

#endif
