/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-script: the port's script lister and runtime, without the game
 * (docs/scripts.md). One implementation with the port's: the same files.
 *
 *   tgg-script check <mod folder>
 *       Lists what the mod's scripts use and says its class, as the port
 *       would at load; exits 1 if the port would refuse it.
 *   tgg-script run <mod folder> [frames]
 *       Loads its scripts and runs `tick` for that many logic frames
 *       (default 600), each twice from the same saved state, as synctest
 *       does: says if the second run's state differs or the script faults.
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
#include <string>
#include <vector>

/* ---- The runtime's surroundings in the port, as a tool has them ------------- */

static std::map<int, const void*> g_events; /* event id: the bridge's function */
static std::vector<std::string> g_event_names;
static int g_mod = -1;
static int g_resim;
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
    printf("ran %d frames twice each, the same, state %u bytes\n", frames, (unsigned) block->len);
    tgg_scripts_stats();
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
    if (argc >= 3 && strcmp(argv[1], "run") == 0) {
        return run(argv[2], argc >= 4 ? atoi(argv[3]) : 600);
    }
    fprintf(stderr, "usage: tgg-script check <mod folder>\n       tgg-script run <mod folder> [frames]\n");
    return 2;
}
