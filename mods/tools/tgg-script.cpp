/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-script: the port's script lister and runtime, without the game
 * (docs/scripts.md). One implementation with the port's: the same files.
 *
 *   tgg-script check <mod folder>
 *       Lists what the mod's scripts use and says its class, as the port
 *       would at load; exits 1 if the port would refuse it.
 *   tgg-script pack <mod folder>
 *       As check, and prints what a package records, as JSON: the class, why,
 *       the lowest API version the scripts need, what they use ("tgg.<name>",
 *       "on <event>", "change <event>"), what of that changes a match
 *       ("call <name>", "event <event>") and the files the port reads.
 *   tgg-script run <mod folder> [frames]
 *       Loads its scripts and runs `tick` for that many logic frames
 *       (default 600), each twice from the same saved state, as synctest
 *       does: says if the second run's state differs or the script faults. Each frame is
 *       final two frames later, for tgg.on.posted. It says how much of a frame's budget the
 *       busiest frame took.
 */
#include "script.h"
#include "script_list.h"

#include "lua.h"
#include "lualib.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

/* ---- The runtime's surroundings in the port, as a tool has them ------------- */

static std::map<int, const void*> g_events; /* event id: the bridge's function */
static std::vector<std::string> g_event_names;
static int g_mod = -1;
static int g_resim;
static int g_frame;
static std::vector<std::string> g_log;

extern "C" {
int tgg_event_id(const char* name)
{
    for (size_t i = 0; i < g_event_names.size(); i++) {
        if (g_event_names[i] == name) {
            return (int) i;
        }
    }
    g_event_names.push_back(name);
    return (int) g_event_names.size() - 1;
}

void tgg_event_subscribe(int id, const void* fn, int mod)
{
    (void) mod;
    g_events[id] = fn;
}

int tgg_event_mod(void)
{
    return g_mod;
}

void tgg_mods_log(const char* fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("%s\n", line);
    g_log.push_back(line);
}

int tgg_resim(void)
{
    return g_resim;
}

int tgg_in_match(void)
{
    return 1;
}

/* Screens and menus are the port's: a script's are taken and not shown */
const char* tgg_mods_script_content(int mod, const char* symbol, const void* desc)
{
    (void) mod;
    (void) symbol;
    (void) desc;
    return nullptr;
}

/* The manifest isn't read here: every setting is there, as empty text */
bool tgg_mods_script_setting(int mod, const char* key, int* kind, int* value, const char** text)
{
    (void) mod;
    (void) key;
    *kind = 4;
    *value = 0;
    *text = "";
    return true;
}
}

/* run's frames, each final two frames on, as with a little rollback */
static int frame_now(void)
{
    return g_frame;
}

static int frame_final(void)
{
    return g_frame - 2;
}

static void fire(const char* event)
{
    auto it = g_events.find(tgg_event_id(event));
    if (it != g_events.end()) {
        ((void (*)(void)) it->second)();
    }
}

static bool faulted(void)
{
    for (const std::string& l : g_log) {
        if (l.find(" faulted in ") != std::string::npos) {
            return true;
        }
    }
    return false;
}

static std::string id_of(const std::string& dir)
{
    std::string d = dir;
    while (d.size() > 1 && (d.back() == '/' || d.back() == '\\')) {
        d.pop_back();
    }
    const size_t slash = d.find_last_of("/\\");
    return slash == std::string::npos ? d : d.substr(slash + 1);
}

static int check(const char* dir, tgg_script_opened* so)
{
    const std::string id = id_of(dir);
    tgg_script_open(0, id.c_str(), dir, so);
    if (so->refused[0] != '\0') {
        printf("%s: refused, %s\n", id.c_str(), so->refused);
        return 1;
    }
    printf("%s: %s%s%s%s\n", id.c_str(), so->gameplay ? "gameplay" : "display", so->gameplay ? " (" : "",
           so->why, so->gameplay ? ")" : "");
    /* A file both scripts require is listed with each */
    std::set<std::string> warned;
    for (bool sim : {true, false}) {
        if (const tgg_script::Listing* l = tgg_script::listing_of(0, sim)) {
            for (const std::string& w : l->warnings) {
                if (warned.insert(w).second) {
                    printf("warning: %s\n", w.c_str());
                }
            }
        }
    }
    return 0;
}

/* The port's functions aren't here: a script that calls one stops there */
static int without_game(lua_State* L)
{
    luaL_error(L, "the game's functions aren't there in tgg-script");
    return 0;
}

static int run(const char* dir, int frames)
{
    for (const tgg_script::Call& c : tgg_script::calls()) {
        tgg_script_bind(c.name, without_game);
    }
    tgg_script_opened so;
    if (check(dir, &so) != 0) {
        return 1;
    }
    char why[640];
    if (!tgg_script_start(0, why, sizeof why)) {
        printf("%s: refused, %s\n", id_of(dir).c_str(), why);
        return 1;
    }
    tgg_script_set_frames(frame_now, frame_final);
    tgg_script_subscribe(0);
    size_t len;
    tgg_script_block_t* block = (tgg_script_block_t*) tgg_script_block(0, &len);
    if (block == nullptr) {
        printf("no sim.luau to run\n");
        return 0;
    }
    std::vector<uint8_t> saved(len), first(len);
    g_mod = 0;
    for (int f = 0; f < frames && !faulted(); f++) {
        g_frame = f;
        /* tgg.on.posted runs as advance begins; a view's own advance handlers get no struct */
        if (tgg_script_event_begin("advance")) {
            tgg_script_event_end();
        }
        tgg_scripts_frame();
        tgg_scripts_flush();
        memcpy(saved.data(), block, len);
        fire("tick");
        tgg_scripts_flush();
        memcpy(first.data(), block, len);
        memcpy(block, saved.data(), len);
        tgg_scripts_restored();
        g_resim = 1;
        fire("tick");
        g_resim = 0;
        tgg_scripts_flush();
        if (memcmp(first.data(), block, len) != 0) {
            printf("frame %d: the re-run's state differs\n", f);
            return 1;
        }
    }
    if (faulted()) {
        return 1;
    }
    unsigned given, made;
    tgg_script_posts(0, &given, &made);
    printf("ran %d frames twice each, the same, state %u bytes", frames, (unsigned) block->len);
    if (made != 0) {
        printf(", %u posted, %u given to the view", made, given);
    }
    printf("\n");
    char budget[256];
    tgg_script_budget(0, budget, sizeof budget);
    printf("%s\n", budget);
    tgg_scripts_stats();
    return 0;
}

/* ---- pack ---------------------------------------------------------------- */

static std::string json_string(const std::string& text)
{
    std::string out = "\"";
    for (char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if ((unsigned char) c < 0x20) {
            char esc[8];
            snprintf(esc, sizeof esc, "\\u%04x", (unsigned char) c);
            out += esc;
        } else {
            out += c;
        }
    }
    return out + "\"";
}

static std::string json_list(const std::set<std::string>& items)
{
    std::string out = "[";
    for (const std::string& item : items) {
        out += (out.size() > 1 ? "," : "") + json_string(item);
    }
    return out + "]";
}

/* "0.9" before "0.10" */
static bool older(const std::string& a, const std::string& b)
{
    unsigned a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    sscanf(a.c_str(), "%u.%u", &a1, &a2);
    sscanf(b.c_str(), "%u.%u", &b1, &b2);
    return a1 != b1 ? a1 < b1 : a2 < b2;
}

static void add_file(const char* name, const void* data, size_t len, void* user)
{
    (void) data;
    (void) len;
    ((std::set<std::string>*) user)->insert(name);
}

static int pack(const char* dir)
{
    tgg_script_opened so;
    const std::string id = id_of(dir);
    tgg_script_open(0, id.c_str(), dir, &so);
    if (so.refused[0] != '\0') {
        fprintf(stderr, "%s: refused, %s\n", id.c_str(), so.refused);
        return 1;
    }
    /* The lowest version: the newest `since` among the calls used, else the
     * first version with scripts */
    std::string needs;
    for (const tgg_script::Call& c : tgg_script::calls()) {
        if (needs.empty() || older(c.since, needs)) {
            needs = c.since;
        }
    }
    std::set<std::string> uses, writes, files;
    for (bool sim : {true, false}) {
        const tgg_script::Listing* l = tgg_script::listing_of(0, sim);
        if (l == nullptr) {
            continue;
        }
        for (const tgg_script::Use& u : l->names) {
            uses.insert("tgg." + u.name);
            for (const tgg_script::Call& c : tgg_script::calls()) {
                if (u.name == c.name) {
                    if (older(needs, c.since)) {
                        needs = c.since;
                    }
                    if (c.gameplay == 1 || (c.gameplay == 2 && sim)) {
                        writes.insert("call " + u.name);
                    }
                }
            }
        }
        for (const tgg_script::Use& u : l->on) {
            uses.insert("on " + u.name);
        }
        for (const tgg_script::Use& u : l->change) {
            uses.insert("change " + u.name);
            const tgg_script::Event* e = tgg_script::find_event(u.name);
            if (e != nullptr && e->gameplay) {
                writes.insert("event " + u.name);
            }
        }
    }
    tgg_script_each_file(0, add_file, &files);
    printf("{\"class\":%s,\"why\":%s,\"needs\":%s,\"uses\":%s,\"sim_writes\":%s,\"files\":%s}\n",
           json_string(so.gameplay ? "gameplay" : "display").c_str(), json_string(so.why).c_str(),
           json_string(needs).c_str(), json_list(uses).c_str(), json_list(writes).c_str(), json_list(files).c_str());
    return 0;
}

extern "C" int tgg_script_battery(const char* path, const char* arg, const char* expect);

int main(int argc, char** argv)
{
    /* The determinism battery (tests/scripts/battery.luau): its hash must be
     * the same on every platform */
    if (argc >= 3 && strcmp(argv[1], "battery") == 0) {
        return tgg_script_battery(argv[2], getenv("TGG_BATTERY_ROUNDS"), argc >= 5 && strcmp(argv[3], "--expect") == 0 ? argv[4] : nullptr);
    }
    if (argc >= 3 && strcmp(argv[1], "check") == 0) {
        tgg_script_opened so;
        return check(argv[2], &so);
    }
    if (argc >= 3 && strcmp(argv[1], "pack") == 0) {
        return pack(argv[2]);
    }
    if (argc >= 3 && strcmp(argv[1], "run") == 0) {
        return run(argv[2], argc >= 4 ? atoi(argv[3]) : 600);
    }
    fprintf(stderr, "usage: tgg-script check <mod folder>\n       tgg-script pack <mod folder>\n       tgg-script run <mod folder> [frames]\n");
    return 2;
}
