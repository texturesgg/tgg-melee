/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The script runtime (script.h, docs/scripts.md). Each script mod gets a Luau
 * state for scripts/sim.luau, which runs in the simulation, and another for
 * scripts/view.luau, which runs once per shown frame.
 *
 * A sim script keeps everything that changes between frames in one table,
 * `state`. The runtime writes it into a byte block (tgg_script_block_t) in a
 * fixed order before anything reads the state regions, and the block is
 * registered like a TGG_STATE variable, so saves, restores and checksums
 * cover it. After a restore it rebuilds the table from the block, and at the
 * start of every logic frame it writes and rebuilds it too: a table's layout,
 * and the order pairs walks it in, depends on its history, which a restore
 * can't give back.
 *
 * What makes a sim script the same on every machine is in Luau's patches
 * (extern/luau/TGG-PATCHES.md) and here: the libraries that could see the
 * machine are gone, tables reachable from the script's functions other than
 * `state` are frozen after it loads, and its time budget is counted in
 * interpreter safepoints. A script error, the budget or the memory cap
 * switches the mod off until the match ends, in its rolled-back block.
 */
#include "script.h"

#include "script_list.h"

#include "lua.h"
#include "luacode.h"
#include "lualib.h"
#include "tgg_libm.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <climits>
#include <filesystem>
#ifndef _WIN32
#include <sys/stat.h>
#include <time.h>
#endif
#include <cfloat>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

/* The runtime's own (internal.h, events.c), which C++ can't include */
extern "C" {
int tgg_event_id(const char* name);
void tgg_event_subscribe(int id, const void* fn, int mod);
int tgg_event_mod(void);
void tgg_mods_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
int tgg_resim(void);
int tgg_in_match(void);
}

/* ---- The math Luau's patches route here (Luau/TggMath.h) --------------------
 * musl's double functions, built with no fused multiply-adds
 * (extern/musl-math), so every platform computes the same bits. */

extern "C" {
double tgg_luau_sin(double x) { return tgg_libm_sin(x); }
double tgg_luau_cos(double x) { return tgg_libm_cos(x); }
double tgg_luau_tan(double x) { return tgg_libm_tan(x); }
double tgg_luau_asin(double x) { return tgg_libm_asin(x); }
double tgg_luau_acos(double x) { return tgg_libm_acos(x); }
double tgg_luau_atan(double x) { return tgg_libm_atan(x); }
double tgg_luau_atan2(double y, double x) { return tgg_libm_atan2(y, x); }
double tgg_luau_sinh(double x) { return tgg_libm_sinh(x); }
double tgg_luau_cosh(double x) { return tgg_libm_cosh(x); }
double tgg_luau_tanh(double x) { return tgg_libm_tanh(x); }
double tgg_luau_exp(double x) { return tgg_libm_exp(x); }
double tgg_luau_log(double x) { return tgg_libm_log(x); }
double tgg_luau_log2(double x) { return tgg_libm_log2(x); }
double tgg_luau_log10(double x) { return tgg_libm_log10(x); }
double tgg_luau_pow(double x, double y) { return tgg_libm_pow(x, y); }
/* C leaves the exponent of infinity and NaN unspecified, and musl doesn't
 * write it */
double tgg_luau_frexp(double x, int* e)
{
    *e = 0;
    return tgg_libm_frexp(x, e);
}
size_t tgg_luau_fmt_fp(char* buf, size_t cap, double y, int width, int precision, unsigned fl, int t)
{
    return tgg_libm_fmt_fp(buf, cap, y, width, precision, fl, t);
}
}

namespace {

/* ---- Budgets ---------------------------------------------------------------- */

const size_t SIM_MEMORY = 4u << 20;
const size_t VIEW_MEMORY = 16u << 20;
/* Safepoints a sim script may take in one logic frame: about 0.25 ms on the
 * machines step 0 measured (19.5 a microsecond on an M4). Counted, not timed,
 * so it runs out at the same instruction everywhere. */
const uint32_t SIM_SAFEPOINTS = TGG_SCRIPT_SAFEPOINTS;
/* Loading a file's top level */
const uint32_t LOAD_SAFEPOINTS = 2000000;
/* A view script's handlers for one event, by the clock: it isn't simulation */
const auto VIEW_TIME = std::chrono::milliseconds(2);

typedef std::chrono::steady_clock Clock;

uint64_t ns_since(Clock::time_point t)
{
    return (uint64_t) std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count();
}

struct Stat {
    uint64_t n = 0, total = 0, worst = 0;
    void add(uint64_t v)
    {
        n++;
        total += v;
        worst = std::max(worst, v);
    }
    void print(const char* id, const char* what) const
    {
        if (n != 0) {
            tgg_mods_log("%s: %-28s %8llu, average %7.2f us, worst %8.2f us", id, what, (unsigned long long) n,
                         total / 1000.0 / n, worst / 1000.0);
        }
    }
};

/* ---- A state ---------------------------------------------------------------- */

struct Script;

struct State {
    Script* script = nullptr;
    bool sim = false;
    lua_State* L = nullptr; /* the main state */
    lua_State* T = nullptr; /* the scripts' sandboxed thread */
    size_t memory = 0, peak = 0, cap = 0, allocs = 0;
    bool over_memory = false;
    bool capped = false; /* the script's code is running (Capped) */
    /* The budget: safepoints this logic frame (sim), or the clock (view) */
    uint32_t safepoints = 0, limit = 0;
    bool over_budget = false;
    Clock::time_point deadline;
    uint64_t all_safepoints = 0;
    uint32_t worst_frame = 0;
    bool loading = false;
    bool faulted = false; /* a view state's; a sim state's is in the block */
    tgg_script::Listing listing;
    struct Handler {
        int ref;
        bool change; /* given by tgg.change: its event's struct is to change */
    };
    std::map<std::string, std::vector<Handler>> handlers; /* by event, in the order given */
    /* The handles' reads, by kind (the light userdata tag) and name, and the
     * methods the script's files call, a table per kind */
    std::map<int, std::map<std::string, lua_CFunction, std::less<>>> props;
    std::map<int, int> methods_ref;
    bool in_on = false; /* running a tgg.on handler: its event is to read */
    std::map<std::string, int> modules;                /* require's results */
    std::map<std::string, int> kept;                   /* a view's functions by key (tgg_script_keep) */
    std::set<std::string> requiring;
    int state_ref = LUA_NOREF;
    ~State()
    {
        if (L != nullptr) {
            lua_close(L);
        }
    }
    /* A view's copy of the sim's state: the bytes it was made from, and the
     * logic frame count it was made at */
    std::vector<uint8_t> copied;
    uint64_t copied_at = ~0ull;
};

struct Script {
    int mod = -1;
    std::string id, dir;
    std::map<std::string, std::string> files; /* name ("sim.luau") to source */
    std::unique_ptr<State> sim, view;
    tgg_script_block_t* block = nullptr; /* the sim state's */
    std::string refused;
    /* Stats */
    Stat frame, rerun, save, restore, canon, copy;
    uint64_t frame_ns = 0;
    uint64_t sim_runs = 0; /* logic frames begun and restores: when the view's copy is old */
    bool gameplay = false;          /* its class as it loaded: a reload keeps it */
    std::set<std::string> subscribed; /* the events the bridge is subscribed to for it */
    /* Hot reload (TGG_SCRIPT_DEV): each file's time and size as last loaded, and a sim
     * state loaded from changed files, to take over at the next logic frame */
    std::map<std::string, std::pair<int64_t, uint64_t>> stamps;
    std::unique_ptr<State> next_sim;
    /* Where its sim last faulted ("sim.luau:31"), and where it faulted in the last match
     * as it ended, "" for none: a shared screen coming back from it ends the mode */
    std::string fault_at, match_fault_at;
    /* tgg.post's values, oldest first, numbered in a row up to post_seq: in the block
     * after the state, so they roll back with it. delivered is the view's: the last
     * number tgg.on.posted was given. direct: posted with rollback off, each final. */
    struct Post {
        int32_t frame;
        std::vector<uint8_t> value;
    };
    std::vector<Post> posts;
    uint32_t post_seq = 0, delivered = 0;
    uint32_t given = 0;
    /* TGG_SCRIPT_DEV: the sim state the budget was last said for, and the tenth of it said */
    const State* dev_sim = nullptr;
    int dev_tenth = -1;
    std::vector<std::vector<uint8_t>> direct;
};

std::map<int, std::unique_ptr<Script>> g_scripts;
std::map<std::string, tgg_script_fn> g_bindings;
bool g_stats;
int (*g_session_players)(void); /* the port's tgg_session_players; none in the tools */
/* The port's tgg_frame and tgg_frame_final: without them, rollback is off */
int (*g_frame)(void), (*g_frame_final)(void);

/* Where sim code is running, innermost last: an event's name, or SHARED for a shared
 * screen's code. Empty at a file's top level. */
const char* const SHARED = "shared";
std::vector<const char*> g_where;

struct Where {
    Where(const char* w) { g_where.push_back(w); }
    ~Where() { g_where.pop_back(); }
};

Script* script_of(int mod)
{
    auto it = g_scripts.find(mod);
    return it != g_scripts.end() ? it->second.get() : nullptr;
}

void* alloc(void* ud, void* ptr, size_t osize, size_t nsize)
{
    State* s = (State*) ud;
    if (nsize == 0) {
        free(ptr);
        s->memory -= osize;
        return nullptr;
    }
    if (s->capped && nsize > osize && s->memory - osize + nsize > s->cap) {
        s->over_memory = true;
        return nullptr; /* Luau raises "not enough memory" */
    }
    void* p = realloc(ptr, nsize);
    if (p == nullptr) {
        return nullptr;
    }
    s->memory = s->memory - osize + nsize;
    s->peak = std::max(s->peak, s->memory);
    s->allocs++;
    return p;
}

/* The memory cap holds while the script's own code runs. The port's work on a script's
 * values outside it (state rebuilt from the block, an event's arguments, a view's copy of
 * state) has nowhere to fail to: an error there would unwind through the game's frames. It
 * goes over the cap by what that takes, which the state's size bounds, and the script's next
 * allocation faults it. */
struct Capped {
    State* s;
    bool was;
    Capped(State* state, bool on) : s(state), was(state->capped)
    {
        s->capped = on;
    }
    ~Capped()
    {
        s->capped = was;
    }
};

void on_interrupt(lua_State* L, int gc)
{
    if (gc >= 0) {
        return; /* the collector's: its timing isn't the script's */
    }
    State* s = (State*) lua_callbacks(L)->userdata;
    s->all_safepoints++;
    if (s->sim) {
        if (++s->safepoints > s->limit) {
            s->over_budget = true;
            luaL_error(L, "over its budget of %u safepoints in a logic frame", (unsigned) s->limit);
        }
    } else if ((++s->safepoints & 255) == 0 && Clock::now() > s->deadline) {
        s->over_budget = true;
        luaL_error(L, "over its budget of 2 ms");
    }
}

void remove_field(lua_State* L, const char* table, const char* name)
{
    lua_getglobal(L, table);
    lua_pushnil(L);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

/* ---- state, as bytes ----------------------------------------------------------
 * A value: 'F' false, 'T' true, 'N' a number (8 bytes, little-endian, NaN one
 * pattern, -0 as 0), 'S' a string (4-byte length, the bytes), 'H' a handle (its
 * kind's tag, a byte, and its number, 4 bytes), '{' a table: 4-byte count of
 * its list part 1..n, those values, 4-byte count of the rest, then each key
 * and value with the keys sorted (numbers, then strings, then booleans, then
 * handles). The same bytes on every machine for the same table. */

struct Writer {
    uint8_t* p;
    size_t len, cap;
    std::vector<const void*> seen;
    const char* error;
    void byte(uint8_t b)
    {
        if (len < cap) {
            p[len] = b;
        }
        len++;
    }
    void u32(uint32_t v)
    {
        for (int i = 0; i < 4; i++) {
            byte((uint8_t) (v >> (8 * i)));
        }
    }
    void num(double d)
    {
        uint64_t bits;
        if (d != d) {
            bits = 0x7ff8000000000000ull;
        } else {
            if (d == 0) {
                d = 0;
            }
            memcpy(&bits, &d, 8);
        }
        for (int i = 0; i < 8; i++) {
            byte((uint8_t) (bits >> (8 * i)));
        }
    }
};

struct Key {
    int kind; /* 0 number, 1 string, 2 boolean, 3 handle */
    double n;
    std::string s;
    bool b;
    int tag;
    int32_t h;
};

/* A handle is light userdata tagged with its kind, holding its number + 1 */
int32_t handle_value(lua_State* L, int idx)
{
    return (int32_t) ((intptr_t) lua_tolightuserdata(L, idx) - 1);
}

void push_handle(lua_State* L, int tag, int32_t v)
{
    if (v < 0) {
        lua_pushnil(L); /* TGG_NO_FIGHTER and the others */
    } else {
        lua_pushlightuserdatatagged(L, (void*) (intptr_t) (v + 1), tag);
    }
}

const char* kind_name(int tag)
{
    if (tag == TGG_SCRIPT_IMAGE) {
        return "image";
    }
    if (tag == TGG_SCRIPT_SCREEN) {
        return "screen";
    }
    for (const tgg_script::Handle& h : tgg_script::handles()) {
        if (h.tag == tag) {
            return h.name;
        }
    }
    return "handle";
}

bool key_less(const Key& a, const Key& b)
{
    if (a.kind != b.kind) {
        return a.kind < b.kind;
    }
    switch (a.kind) {
    case 0:
        return a.n < b.n;
    case 1:
        return a.s < b.s;
    case 2:
        return a.b < b.b;
    default:
        return a.tag != b.tag ? a.tag < b.tag : a.h < b.h;
    }
}

void write_value(lua_State* L, int idx, Writer* w);

void push_key(lua_State* L, const Key& k)
{
    switch (k.kind) {
    case 0:
        lua_pushnumber(L, k.n);
        break;
    case 1:
        lua_pushlstring(L, k.s.data(), k.s.size());
        break;
    case 2:
        lua_pushboolean(L, k.b);
        break;
    default:
        push_handle(L, k.tag, k.h);
        break;
    }
}

void write_table(lua_State* L, int idx, Writer* w)
{
    const void* t = lua_topointer(L, idx);
    if (std::find(w->seen.begin(), w->seen.end(), t) != w->seen.end()) {
        w->error = "a table is in state twice";
        return;
    }
    if (w->seen.size() > 200) {
        w->error = "state's tables are nested over 200 deep";
        return;
    }
    w->seen.push_back(t);
    lua_checkstack(L, 4);
    w->byte('{');
    int n = 0;
    while (lua_rawgeti(L, idx, n + 1) != LUA_TNIL) {
        lua_pop(L, 1);
        n++;
    }
    lua_pop(L, 1);
    w->u32((uint32_t) n);
    for (int i = 1; i <= n && w->error == nullptr; i++) {
        lua_rawgeti(L, idx, i);
        write_value(L, lua_gettop(L), w);
        lua_pop(L, 1);
    }
    std::vector<Key> keys;
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
        lua_pop(L, 1);
        Key k = {};
        switch (lua_type(L, -1)) {
        case LUA_TNUMBER:
            k.kind = 0;
            k.n = lua_tonumber(L, -1);
            if (k.n >= 1 && k.n <= n && std::floor(k.n) == k.n) {
                continue; /* the list part */
            }
            break;
        case LUA_TSTRING: {
            size_t len;
            const char* s = lua_tolstring(L, -1, &len);
            k.kind = 1;
            k.s.assign(s, len);
            break;
        }
        case LUA_TBOOLEAN:
            k.kind = 2;
            k.b = lua_toboolean(L, -1);
            break;
        case LUA_TLIGHTUSERDATA:
            k.kind = 3;
            k.tag = lua_lightuserdatatag(L, -1);
            k.h = handle_value(L, -1);
            break;
        default:
            w->error = "state's keys are strings, numbers, booleans or handles";
            break;
        }
        keys.push_back(std::move(k));
    }
    std::sort(keys.begin(), keys.end(), key_less);
    w->u32((uint32_t) keys.size());
    for (const Key& k : keys) {
        if (w->error != nullptr) {
            break;
        }
        push_key(L, k);
        write_value(L, lua_gettop(L), w);
        lua_rawget(L, idx);
        write_value(L, lua_gettop(L), w);
        lua_pop(L, 1);
    }
    w->seen.pop_back();
}

void write_value(lua_State* L, int idx, Writer* w)
{
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN:
        w->byte(lua_toboolean(L, idx) ? 'T' : 'F');
        break;
    case LUA_TNUMBER:
        w->byte('N');
        w->num(lua_tonumber(L, idx));
        break;
    case LUA_TSTRING: {
        size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        w->byte('S');
        w->u32((uint32_t) len);
        for (size_t i = 0; i < len; i++) {
            w->byte((uint8_t) s[i]);
        }
        break;
    }
    case LUA_TLIGHTUSERDATA: {
        const int32_t h = handle_value(L, idx);
        w->byte('H');
        w->byte((uint8_t) lua_lightuserdatatag(L, idx));
        w->u32((uint32_t) h);
        break;
    }
    case LUA_TTABLE:
        write_table(L, idx, w);
        break;
    default:
        w->error = "state holds numbers, booleans, strings, handles and tables of those";
        break;
    }
}

/* A table, written twice, is in state twice; a table nested in itself too */
size_t serialize(State* s, uint8_t* p, size_t cap, const char** error)
{
    lua_State* L = s->L;
    Writer w = {p, 0, cap, {}, nullptr};
    lua_getref(L, s->state_ref);
    write_value(L, lua_gettop(L), &w);
    lua_pop(L, 1);
    if (w.error == nullptr && w.len > cap) {
        w.error = "state is over 64 KB";
    }
    *error = w.error;
    return w.error != nullptr ? 0 : w.len;
}

struct Reader {
    const uint8_t* p;
    size_t at;
    uint32_t u32()
    {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            v |= (uint32_t) p[at++] << (8 * i);
        }
        return v;
    }
};

void read_value(lua_State* L, Reader* r);

void read_table_into(lua_State* L, int idx, Reader* r)
{
    lua_checkstack(L, 4);
    const uint32_t n = r->u32();
    for (uint32_t i = 1; i <= n; i++) {
        read_value(L, r);
        lua_rawseti(L, idx, (int) i);
    }
    const uint32_t rest = r->u32();
    for (uint32_t i = 0; i < rest; i++) {
        read_value(L, r);
        read_value(L, r);
        lua_rawset(L, idx);
    }
}

void read_value(lua_State* L, Reader* r)
{
    const uint8_t tag = r->p[r->at++];
    switch (tag) {
    case 'T':
    case 'F':
        lua_pushboolean(L, tag == 'T');
        break;
    case 'N': {
        uint64_t bits = 0;
        for (int i = 0; i < 8; i++) {
            bits |= (uint64_t) r->p[r->at++] << (8 * i);
        }
        double d;
        memcpy(&d, &bits, 8);
        lua_pushnumber(L, d);
        break;
    }
    case 'S': {
        const uint32_t len = r->u32();
        lua_pushlstring(L, (const char*) r->p + r->at, len);
        r->at += len;
        break;
    }
    case 'H': {
        const int tag = r->p[r->at++];
        push_handle(L, tag, (int32_t) r->u32());
        break;
    }
    default: /* '{' */
        lua_createtable(L, 0, 0);
        read_table_into(L, lua_gettop(L), r);
        break;
    }
}

/* ---- Faults ------------------------------------------------------------------ */

bool sim_faulted(const Script* sc)
{
    return sc->block != nullptr && sc->block->fault != 0;
}

void fault(State* s, const char* where, const char* why)
{
    Script* sc = s->script;
    std::string text = why;
    if (text.find("attempt to modify a readonly table") != std::string::npos) {
        text += s->in_on ? " (tgg.on only reads the event. Change it with tgg.change)"
                         : " (it's frozen. In sim scripts, data that changes goes in state)";
    }
    if (s->sim) {
        if (sc->block->fault == 0) {
            sc->block->fault = tgg_in_match() ? 1 : 2;
        }
        /* "sim.luau:31: ..." as Luau gives it: the place */
        const size_t colon = text.find(':');
        const size_t end = colon != std::string::npos ? text.find(':', colon + 1) : std::string::npos;
        sc->fault_at = end != std::string::npos && text.find(".luau") < colon ? text.substr(0, end) : "sim.luau";
    } else {
        s->faulted = true;
    }
    if (!tgg_resim()) {
        const bool shared = s->sim && !g_where.empty() && g_where.back() == SHARED;
        tgg_mods_log("%s: %s faulted in %s: %s. %s", sc->id.c_str(), s->sim ? "sim.luau" : "view.luau", where,
                     text.c_str(), shared ? "Its shared screen closes." : "It's off until the match ends.");
    }
}

/* ---- Writing and rebuilding state ---------------------------------------------- */

uint8_t g_scratch[TGG_SCRIPT_STATE_MAX];

/* tgg.post's values after the state, once there have been any: 'P', the last one's
 * number, how many, then each one's frame, length and bytes */
size_t write_posts(const Script* sc, uint8_t* p, size_t n, size_t cap, const char** error)
{
    if (sc->post_seq == 0) {
        return n;
    }
    Writer w = {p, n, cap, {}, nullptr};
    w.byte('P');
    w.u32(sc->post_seq);
    w.u32((uint32_t) sc->posts.size());
    for (const Script::Post& post : sc->posts) {
        w.u32((uint32_t) post.frame);
        w.u32((uint32_t) post.value.size());
        for (uint8_t b : post.value) {
            w.byte(b);
        }
    }
    if (w.len > cap) {
        *error = "state and tgg.post's values are over 64 KB";
        return 0;
    }
    return w.len;
}

/* The live state into the block, writing only bytes that differ, so page
 * tracking copies only pages that changed */
void flush(Script* sc)
{
    State* s = sc->sim.get();
    if (s == nullptr || sim_faulted(sc)) {
        return;
    }
    const char* error = nullptr;
    size_t n = serialize(s, g_scratch, sizeof g_scratch, &error);
    if (error == nullptr) {
        n = write_posts(sc, g_scratch, n, sizeof g_scratch, &error);
    }
    if (error != nullptr) {
        fault(s, "writing state", error);
        return;
    }
    tgg_script_block_t* b = sc->block;
    for (size_t at = 0; at < n; at += 256) {
        const size_t k = std::min<size_t>(256, n - at);
        if (memcmp(b->data + at, g_scratch + at, k) != 0) {
            memcpy(b->data + at, g_scratch + at, k);
        }
    }
    if (b->len > n) {
        memset(b->data + n, 0, b->len - n);
    }
    if (b->len != n) {
        b->len = (uint32_t) n;
    }
    if (b->safepoints != s->safepoints) {
        b->safepoints = s->safepoints;
    }
}

/* state from the block: into the same top table, which the script holds,
 * emptied to a new table's sizes, so its layout depends only on the bytes */
void rebuild(Script* sc)
{
    State* s = sc->sim.get();
    Capped uncapped(s, false);
    lua_State* L = s->L;
    lua_getref(L, s->state_ref);
    const int idx = lua_gettop(L);
    lua_setreadonly(L, idx, 0);
    lua_tggresettable(L, idx);
    Reader r = {sc->block->data, 1}; /* past the top table's '{' */
    read_table_into(L, idx, &r);
    lua_pop(L, 1);
    sc->posts.clear();
    sc->post_seq = 0;
    if (r.at < sc->block->len && r.p[r.at] == 'P') {
        r.at++;
        sc->post_seq = r.u32();
        const uint32_t count = r.u32();
        sc->posts.resize(count);
        for (Script::Post& post : sc->posts) {
            post.frame = (int32_t) r.u32();
            const uint32_t len = r.u32();
            post.value.assign(r.p + r.at, r.p + r.at + len);
            r.at += len;
        }
    }
}

/* ---- The script's tgg ------------------------------------------------------------ */

State* state_of(lua_State* L)
{
    return (State*) lua_callbacks(L)->userdata;
}

bool listed(const std::vector<tgg_script::Use>& uses, const char* name)
{
    for (const tgg_script::Use& u : uses) {
        if (u.name == name) {
            return true;
        }
    }
    return false;
}

/* tgg.on.<event>(fn) and tgg.change.<event>(fn): the event's name is the
 * function's upvalue */
int subscribe(lua_State* L, bool change)
{
    State* s = state_of(L);
    const char* event = lua_tostring(L, lua_upvalueindex(1));
    luaL_checktype(L, 1, LUA_TFUNCTION);
    if (!s->loading) {
        luaL_error(L, "tgg.%s.%s is called while the script loads", change ? "change" : "on", event);
    }
    s->handlers[event].push_back({lua_ref(L, 1), change});
    return 0;
}

int api_on(lua_State* L)
{
    return subscribe(L, false);
}

int api_change(lua_State* L)
{
    return subscribe(L, true);
}

/* Freezes every table in the value at idx, as a view's copy is */
void freeze(lua_State* L, int idx)
{
    lua_checkstack(L, 4);
    lua_pushnil(L);
    while (lua_next(L, idx) != 0) {
        if (lua_istable(L, -1)) {
            freeze(L, lua_gettop(L));
        }
        lua_pop(L, 1);
    }
    lua_setreadonly(L, idx, 1);
}

/* The view's state: the sim's as it is now, once each time a logic frame
 * has run or been restored since. Read from the sim's live table, so the
 * block rollback keeps isn't touched from presentation code. Same bytes, the
 * same table. A sim state that can't be written leaves the last copy. */
void refresh_view(Script* sc)
{
    State* v = sc->view.get();
    State* sim = sc->sim.get();
    if (v == nullptr || sim == nullptr || v->state_ref == LUA_NOREF || v->copied_at == sc->sim_runs ||
        sim->state_ref == LUA_NOREF) {
        return;
    }
    v->copied_at = sc->sim_runs;
    const Clock::time_point t = Clock::now();
    const char* error = nullptr;
    const size_t n = sim_faulted(sc) ? 0 : serialize(sim, g_scratch, sizeof g_scratch, &error);
    if (n == 0 || error != nullptr ||
        (v->copied.size() == n && memcmp(v->copied.data(), g_scratch, n) == 0)) {
        return;
    }
    v->copied.assign(g_scratch, g_scratch + n);
    lua_State* L = v->L;
    lua_getref(L, v->state_ref);
    const int idx = lua_gettop(L);
    lua_setreadonly(L, idx, 0);
    lua_tggresettable(L, idx);
    Reader r = {v->copied.data(), 1};
    read_table_into(L, idx, &r);
    freeze(L, idx);
    lua_pop(L, 1);
    if (g_stats) {
        sc->copy.add(ns_since(t));
    }
}

int api_state(lua_State* L)
{
    State* s = state_of(L);
    luaL_checktype(L, 1, LUA_TTABLE);
    if (!s->loading || s->state_ref != LUA_NOREF) {
        luaL_error(L, "tgg.state is called once, at the top of %s", s->sim ? "sim.luau" : "view.luau");
    }
    if (s->sim) {
        s->state_ref = lua_ref(L, 1);
        lua_settop(L, 1);
        return 1;
    }
    /* view.luau: a read-only copy of sim.luau's, kept up to date; the
     * defaults only give it its type */
    if (s->script->sim == nullptr) {
        luaL_error(L, "tgg.state in view.luau reads sim.luau's state, and this mod has no sim.luau");
    }
    lua_createtable(L, 0, 0);
    s->state_ref = lua_ref(L, -1);
    refresh_view(s->script);
    return 1;
}

int api_f32(lua_State* L)
{
    lua_pushnumber(L, (double) (float) luaL_checknumber(L, 1));
    return 1;
}

/* tgg.post(value), sim.luau's: view.luau's tgg.on.posted gets the value once, when
 * the frame it was posted on is final. A post is kept for POST_FRAMES. */
constexpr int POST_FRAMES = 600, POSTS_MAX = 256;
constexpr size_t POST_BYTES = 4096;

int api_post(lua_State* L)
{
    State* s = state_of(L);
    Script* sc = s->script;
    luaL_checkany(L, 1);
    if (g_where.empty()) {
        luaL_error(L, "tgg.post works in events, not at the file's top level");
    }
    static uint8_t buf[POST_BYTES];
    Writer w = {buf, 0, sizeof buf, {}, nullptr};
    write_value(L, 1, &w);
    if (w.error != nullptr) {
        luaL_error(L, "tgg.post takes what state holds: %s", w.error);
    }
    if (w.len > sizeof buf) {
        luaL_error(L, "tgg.post takes values up to 4 KB");
    }
    const int now = g_frame != nullptr ? g_frame() : -1;
    if (now < 0) {
        /* Rollback is off: nothing runs again, so the value is final now */
        if (!tgg_resim() && sc->direct.size() < POSTS_MAX) {
            sc->direct.emplace_back(buf, buf + w.len);
        }
        return 0;
    }
    std::vector<Script::Post>& posts = sc->posts;
    if (!posts.empty() && posts.back().frame > now) {
        posts.clear(); /* an earlier match's */
    }
    size_t old = 0;
    while (old < posts.size() && posts[old].frame < now - POST_FRAMES) {
        old++;
    }
    posts.erase(posts.begin(), posts.begin() + (ptrdiff_t) old);
    if (posts.size() >= POSTS_MAX) {
        luaL_error(L, "tgg.post keeps %d values at a time, each for %d frames", POSTS_MAX, POST_FRAMES);
    }
    posts.push_back({now, std::vector<uint8_t>(buf, buf + w.len)});
    sc->post_seq++;
    return 0;
}

int api_log(lua_State* L)
{
    State* s = state_of(L);
    const char* text = luaL_checkstring(L, 1);
    if (!tgg_resim()) {
        tgg_mods_log("%s: %s", s->script->id.c_str(), text);
    }
    return 0;
}

/* A handle's fields: its reads, by name, its number, and the methods the
 * script's files call */
int handle_index(lua_State* L)
{
    State* s = state_of(L);
    const int tag = lua_lightuserdatatag(L, 1);
    const char* key = lua_tostring(L, 2);
    if (key == nullptr) {
        luaL_error(L, "a %s's fields are named", kind_name(tag));
    }
    if (tag == TGG_SCRIPT_IMAGE || tag == TGG_SCRIPT_SCREEN) {
        luaL_error(L, "a %s has no %s", kind_name(tag), key);
    }
    if (strcmp(key, "number") == 0) {
        lua_pushnumber(L, handle_value(L, 1));
        return 1;
    }
    auto& props = s->props[tag];
    auto p = props.find(key);
    if (p != props.end()) {
        lua_settop(L, 1);
        return p->second(L);
    }
    auto m = s->methods_ref.find(tag);
    if (m != s->methods_ref.end()) {
        lua_getref(L, m->second);
        lua_getfield(L, -1, key);
        if (!lua_isnil(L, -1)) {
            return 1;
        }
    }
    luaL_error(L, "a %s has no %s in %s", kind_name(tag), key, s->sim ? "sim.luau" : "view.luau");
    return 0;
}

int handle_newindex(lua_State* L)
{
    const char* key = lua_tostring(L, 2);
    luaL_error(L, "a %s's %s is read-only. Change it with its set_ method", kind_name(lua_lightuserdatatag(L, 1)),
               key != nullptr ? key : "fields");
    return 0;
}

int handle_tostring(lua_State* L)
{
    lua_pushfstring(L, "%s %d", kind_name(lua_lightuserdatatag(L, 1)), (int) handle_value(L, 1));
    return 1;
}

/* Every handle shares one metatable (Luau's light userdata do) */
void handle_metatable(lua_State* L)
{
    for (const tgg_script::Handle& h : tgg_script::handles()) {
        lua_setlightuserdataname(L, h.tag, h.name);
    }
    lua_setlightuserdataname(L, TGG_SCRIPT_IMAGE, "image");
    lua_setlightuserdataname(L, TGG_SCRIPT_SCREEN, "screen");
    lua_pushlightuserdatatagged(L, (void*) 1, tgg_script::handles().front().tag);
    lua_createtable(L, 0, 4);
    lua_pushcfunction(L, handle_index, "__index");
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, handle_newindex, "__newindex");
    lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, handle_tostring, "__tostring");
    lua_setfield(L, -2, "__tostring");
    lua_pushstring(L, "a handle");
    lua_setfield(L, -2, "__metatable");
    lua_setreadonly(L, -1, 1);
    lua_setmetatable(L, -2);
    lua_pop(L, 1);
}

/* tgg.settings.<key>: a yes or no as a boolean, a whole number, a choice as
 * its text, text as a string */
int settings_index(lua_State* L)
{
    State* s = state_of(L);
    const char* key = luaL_checkstring(L, 2);
    int kind = 0, value = 0;
    const char* text = nullptr;
    if (!tgg_mods_script_setting(s->script->mod, key, &kind, &value, &text)) {
        luaL_error(L, "the manifest has no setting %s", key);
    }
    switch (kind) {
    case 1: /* TGG_SETTING_KIND_BOOL */
        lua_pushboolean(L, value);
        break;
    case 2: /* TGG_SETTING_KIND_INT */
        lua_pushinteger(L, value);
        break;
    default: /* a choice's text, or text */
        lua_pushstring(L, text != nullptr ? text : "");
        break;
    }
    return 1;
}

/* tgg.<kind>.at(n): the handle with that number, nil out of its range */
int api_at(lua_State* L)
{
    const int tag = (int) lua_tonumber(L, lua_upvalueindex(1));
    const double n = luaL_checknumber(L, 1);
    for (const tgg_script::Handle& h : tgg_script::handles()) {
        if (h.tag == tag) {
            if (std::floor(n) != n) {
                luaL_error(L, "tgg.%s.at takes a whole number", h.name);
            }
            if (n >= h.lowest && n <= h.highest) {
                push_handle(L, tag, (int32_t) n);
            } else {
                lua_pushnil(L);
            }
        }
    }
    return 1;
}

int tag_of(const std::string& kind)
{
    for (const tgg_script::Handle& h : tgg_script::handles()) {
        if (kind == h.name) {
            return h.tag;
        }
    }
    return 0;
}

bool side_ok(const State* s, const char* side)
{
    return strcmp(side, "both") == 0 || strcmp(side, s->sim ? "sim" : "view") == 0;
}

/* Whether a call `where` allows (tgg_script::Call::where) can run where sim code is now */
bool where_ok(const char* where, const char* now)
{
    if (where[0] == '\0') {
        return true;
    }
    if (now == nullptr) {
        return false;
    }
    if (strcmp(where, SHARED) == 0 || now == SHARED) {
        return strcmp(where, SHARED) == 0 && now == SHARED;
    }
    if (strcmp(where, "sim") == 0) {
        return true;
    }
    const size_t n = strlen(now);
    for (const char* p = where; *p != '\0';) {
        const char* end = strchr(p, ',');
        const size_t len = end != nullptr ? (size_t) (end - p) : strlen(p);
        if (len == n && strncmp(p, now, n) == 0) {
            return true;
        }
        p += len + (end != nullptr ? 1 : 0);
    }
    return false;
}

/* A sim call the table says works only somewhere (a shared screen's code, some events):
 * an error at the script's line anywhere else. Upvalues: the call, its binding. */
int checked_call(lua_State* L)
{
    const tgg_script::Call* c = (const tgg_script::Call*) lua_tolightuserdata(L, lua_upvalueindex(1));
    const char* now = g_where.empty() ? nullptr : g_where.back();
    if (!where_ok(c->where, now)) {
        const char* here = now == nullptr ? "the file's top level" : now == SHARED ? "a shared screen's code" : now;
        std::string allowed = strcmp(c->where, SHARED) == 0 ? "a shared screen's code"
                              : strcmp(c->where, "sim") == 0 ? "match events"
                                                             : c->where;
        for (size_t i = 0; (i = allowed.find(',', i)) != std::string::npos;) {
            allowed.replace(i, 1, " or ");
        }
        luaL_error(L, "tgg.%s works in %s, not in %s", c->name, allowed.c_str(), here);
    }
    return ((lua_CFunction) lua_tolightuserdata(L, lua_upvalueindex(2)))(L);
}

/* Pushes call `name`'s function `fn` for state s: checked where it can run, in a sim state */
void push_call(lua_State* L, State* s, const std::string& name, lua_CFunction fn, const char* debugname)
{
    const tgg_script::Call* c = nullptr;
    if (s->sim) {
        for (const tgg_script::Call& k : tgg_script::calls()) {
            if (name == k.name) {
                c = &k;
            }
        }
    }
    if (c == nullptr || c->where[0] == '\0') {
        lua_pushcfunction(L, fn, debugname);
        return;
    }
    lua_pushlightuserdata(L, (void*) c);
    lua_pushlightuserdata(L, (void*) fn);
    lua_pushcclosurek(L, checked_call, debugname, 2, nullptr);
}

/* The script's tgg: the port's own functions, and what its files list,
 * nothing more. "" if made, else what isn't there. */
std::string push_tgg(State* s)
{
    lua_State* L = s->L;
    lua_createtable(L, 0, 8);
    const int tgg = lua_gettop(L);
    std::string missing;
    for (bool change : {false, true}) {
        const std::vector<tgg_script::Use>& uses = change ? s->listing.change : s->listing.on;
        lua_createtable(L, 0, (int) uses.size());
        for (const tgg_script::Use& u : uses) {
            lua_pushstring(L, u.name.c_str());
            lua_pushcclosurek(L, change ? api_change : api_on, u.name.c_str(), 1, nullptr);
            lua_setfield(L, -2, u.name.c_str());
        }
        lua_setfield(L, tgg, change ? "change" : "on");
    }
    /* The handles' reads: every one for this file's side */
    for (const tgg_script::Call& c : tgg_script::calls()) {
        if (strcmp(c.kind, "property") == 0 && side_ok(s, c.side)) {
            const std::string name = c.name;
            const size_t dot = name.find('.');
            auto b = g_bindings.find(name);
            if (b != g_bindings.end()) {
                s->props[tag_of(name.substr(0, dot))][name.substr(dot + 1)] = b->second;
            }
        }
    }
    for (const tgg_script::Use& u : s->listing.names) {
        if (u.name.compare(0, 9, "settings.") == 0) {
            continue; /* tgg.settings, below */
        }
        /* A handle's method: in its kind's table */
        const size_t colon = u.name.find(':');
        if (colon != std::string::npos) {
            auto b = g_bindings.find(u.name);
            if (b == g_bindings.end()) {
                missing += (missing.empty() ? "" : ", ") + u.name;
                continue;
            }
            const int tag = tag_of(u.name.substr(0, colon));
            if (s->methods_ref.count(tag) == 0) {
                lua_createtable(L, 0, 4);
                s->methods_ref[tag] = lua_ref(L, -1);
                lua_pop(L, 1);
            }
            const std::string method = u.name.substr(colon + 1);
            lua_getref(L, s->methods_ref[tag]);
            push_call(L, s, u.name, b->second, method.c_str());
            lua_setfield(L, -2, method.c_str());
            lua_pop(L, 1);
            continue;
        }
        const size_t dot = u.name.find('.');
        const std::string leaf = dot == std::string::npos ? u.name : u.name.substr(dot + 1);
        if (const tgg_script::Const* k = tgg_script::find_const(u.name)) {
            const std::string ns = u.name.substr(0, dot);
            lua_getfield(L, tgg, ns.c_str());
            if (lua_isnil(L, -1)) {
                lua_pop(L, 1);
                lua_createtable(L, 0, 4);
                lua_pushvalue(L, -1);
                lua_setfield(L, tgg, ns.c_str());
            }
            lua_pushnumber(L, k->value);
            lua_setfield(L, -2, leaf.c_str());
            lua_pop(L, 1);
            continue;
        }
        lua_CFunction fn = nullptr;
        int at_tag = 0;
        auto bound = g_bindings.find(u.name);
        if (bound != g_bindings.end()) {
            fn = bound->second;
        } else if (dot != std::string::npos && leaf == "at" && (at_tag = tag_of(u.name.substr(0, dot))) != 0) {
            fn = api_at;
        } else if (u.name == "state") {
            fn = api_state;
        } else if (u.name == "f32") {
            fn = api_f32;
        } else if (u.name == "log") {
            fn = api_log;
        } else if (u.name == "post") {
            fn = api_post;
        } else {
            missing += (missing.empty() ? "" : ", ") + u.name;
            continue;
        }
        if (dot != std::string::npos) {
            const std::string ns = u.name.substr(0, dot);
            lua_getfield(L, tgg, ns.c_str());
            if (lua_isnil(L, -1)) {
                lua_pop(L, 1);
                lua_createtable(L, 0, 4);
                lua_pushvalue(L, -1);
                lua_setfield(L, tgg, ns.c_str());
            }
        } else {
            lua_pushvalue(L, tgg);
        }
        if (at_tag != 0) {
            lua_pushnumber(L, at_tag);
            lua_pushcclosurek(L, fn, leaf.c_str(), 1, nullptr);
        } else {
            push_call(L, s, u.name, fn, leaf.c_str());
        }
        lua_setfield(L, -2, leaf.c_str());
        lua_pop(L, 1);
    }
    /* The manifest's settings, read as they are now: they change only between matches */
    bool settings = false;
    for (const tgg_script::Use& u : s->listing.names) {
        settings = settings || u.name.compare(0, 9, "settings.") == 0;
    }
    if (settings) {
        lua_createtable(L, 0, 0);
        lua_createtable(L, 0, 2);
        lua_pushcfunction(L, settings_index, "settings");
        lua_setfield(L, -2, "__index");
        lua_pushstring(L, "locked");
        lua_setfield(L, -2, "__metatable");
        lua_setreadonly(L, -1, 1);
        lua_setmetatable(L, -2);
        lua_setfield(L, tgg, "settings");
    }
    for (auto& [tag, ref] : s->methods_ref) {
        lua_getref(L, ref);
        lua_setreadonly(L, -1, 1);
        lua_pop(L, 1);
    }
    lua_pushnil(L);
    while (lua_next(L, tgg) != 0) {
        if (lua_istable(L, -1)) {
            lua_setreadonly(L, -1, 1);
        }
        lua_pop(L, 1);
    }
    lua_setreadonly(L, tgg, 1);
    lua_setglobal(L, "tgg");
    return missing;
}

/* ---- Loading files --------------------------------------------------------------- */

std::string chunk_name(const std::string& file)
{
    return "=" + file;
}

/* Compiles and runs `file` on the thread T, leaving its one result on T;
 * false with the error on T if it fails */
bool run_file(State* s, lua_State* T, const std::string& file)
{
    const std::string& source = s->script->files[file];
    lua_CompileOptions opts = {};
    opts.optimizationLevel = 2;
    opts.debugLevel = 1;
    size_t size = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &opts, &size);
    const int rc = luau_load(T, chunk_name(file).c_str(), bytecode, size, 0);
    free(bytecode);
    if (rc != 0) {
        return false;
    }
    Capped capped(s, true);
    return lua_pcall(T, 0, 1, 0) == 0;
}

int api_require(lua_State* L)
{
    State* s = state_of(L);
    const std::string path = luaL_checkstring(L, 1);
    if (path == "@tgg") {
        lua_getglobal(L, "tgg");
        return 1;
    }
    const std::string file = path.substr(2) + ".luau";
    auto done = s->modules.find(file);
    if (done != s->modules.end()) {
        lua_getref(L, done->second);
        return 1;
    }
    if (path.compare(0, 2, "./") != 0 || s->script->files.count(file) == 0) {
        luaL_error(L, "require(\"%s\"): no %s in the mod's scripts", path.c_str(), file.c_str());
    }
    if (!s->loading) {
        luaL_error(L, "require is called while the script loads");
    }
    if (s->requiring.count(file) != 0) {
        luaL_error(L, "require(\"%s\") requires itself", path.c_str());
    }
    s->requiring.insert(file);
    if (!run_file(s, L, file)) {
        lua_error(L);
    }
    s->requiring.erase(file);
    s->modules[file] = lua_ref(L, -1);
    return 1;
}

/* Makes every table reachable from the value at idx read-only, except
 * `state` and what's inside it */
void freeze(lua_State* L, int idx, const void* state, std::set<const void*>* seen)
{
    const int type = lua_type(L, idx);
    if (type != LUA_TTABLE && type != LUA_TFUNCTION) {
        return;
    }
    const void* p = lua_topointer(L, idx);
    if (p == state || !seen->insert(p).second) {
        return;
    }
    lua_checkstack(L, 4);
    idx = lua_absindex(L, idx);
    if (type == LUA_TTABLE) {
        lua_setreadonly(L, idx, 1);
        lua_pushnil(L);
        while (lua_next(L, idx) != 0) {
            freeze(L, -2, state, seen);
            freeze(L, -1, state, seen);
            lua_pop(L, 1);
        }
        if (lua_getmetatable(L, idx)) {
            freeze(L, -1, state, seen);
            lua_pop(L, 1);
        }
    } else {
        for (int n = 1; lua_getupvalue(L, idx, n) != nullptr; n++) {
            freeze(L, -1, state, seen);
            lua_pop(L, 1);
        }
    }
}

/* A state for one of the mod's files: the libraries that are the same
 * everywhere, without what can see the machine (a sim state) */
std::string start_state(State* s, const std::string& file, void (*extra)(lua_State* L) = nullptr)
{
    if (s->cap == 0) {
        s->cap = s->sim ? SIM_MEMORY : VIEW_MEMORY;
    }
    lua_State* L = lua_newstate(alloc, s);
    s->L = L;
    lua_callbacks(L)->userdata = s;
    if (s->sim) {
        lua_tggsetdeterministic(L, 1);
    }
    luaL_openlibs(L);
    for (const char* name : {"collectgarbage", "gcinfo", "getfenv", "setfenv", "newproxy", "loadstring", "os",
                             "debug", "buffer", "vector"}) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    if (s->sim) {
        for (const char* name : {"coroutine", "integer"}) {
            lua_pushnil(L);
            lua_setglobal(L, name);
        }
        remove_field(L, "math", "random");
        remove_field(L, "math", "randomseed");
        remove_field(L, "string", "pack");
        remove_field(L, "string", "packsize");
        remove_field(L, "string", "unpack");
    }
    handle_metatable(L);
    const std::string missing = push_tgg(s);
    if (!missing.empty()) {
        return "the script uses things scripts can't use yet: " + missing;
    }
    lua_pushcfunction(L, api_require, "require");
    lua_setglobal(L, "require");
    if (extra != nullptr) {
        extra(L);
    }
    luaL_sandbox(L);
    lua_callbacks(L)->interrupt = on_interrupt;
    s->T = lua_newthread(L);
    lua_ref(L, -1); /* kept */
    lua_pop(L, 1);
    luaL_sandboxthread(s->T);

    s->loading = true;
    s->safepoints = 0;
    if (s->limit == 0) {
        s->limit = LOAD_SAFEPOINTS;
    }
    s->deadline = Clock::now() + std::chrono::seconds(1);
    const bool ok = run_file(s, s->T, file);
    s->loading = false;
    if (!ok) {
        std::string why = lua_tostring(s->T, -1) != nullptr ? lua_tostring(s->T, -1) : "an error";
        if (why.find("attempt to modify a readonly table") != std::string::npos) {
            why += " (a frozen table)";
        }
        return file + " didn't load: " + why;
    }
    lua_settop(s->T, 0);
    s->limit = SIM_SAFEPOINTS;
    s->safepoints = 0;

    if (s->sim) {
        if (s->state_ref == LUA_NOREF) {
            lua_createtable(L, 0, 0);
            s->state_ref = lua_ref(L, -1);
            lua_pop(L, 1);
        }
        /* Everything the script's functions can reach, but state */
        lua_getref(L, s->state_ref);
        const void* state = lua_topointer(L, -1);
        lua_pop(L, 1);
        std::set<const void*> seen;
        lua_pushvalue(s->T, LUA_GLOBALSINDEX);
        freeze(s->T, -1, state, &seen);
        lua_pop(s->T, 1);
        for (auto& [event, refs] : s->handlers) {
            for (const State::Handler& h : refs) {
                lua_getref(L, h.ref);
                freeze(L, -1, state, &seen);
                lua_pop(L, 1);
            }
        }
        for (auto& [name, ref] : s->modules) {
            lua_getref(L, ref);
            freeze(L, -1, state, &seen);
            lua_pop(L, 1);
        }
    }
    return "";
}

/* ---- Running handlers -------------------------------------------------------------- */

struct Arg {
    int kind; /* 0 nil, 1 number, 2 boolean, 3 handle (tag), 4 the struct, 5 a match, 6 Running::value */
    double n;
    int tag;
    const void* p;
};

/* The port's maker of a match's table (host/script_api.cpp); without one, nil */
tgg_script_pusher g_match_pusher;

/* A struct argument's field (script_events.inc's tgg_script_field) */
enum { F_FLOAT, F_INT, F_BOOL, F_FIGHTER, F_PLAYER, F_ITEM, F_STRING };
struct Field {
    const char* name;
    int kind;
    double n;
    const char* s;
    bool change;
};

struct Running {
    Script* script;
    State* state; /* NULL: the mod has no handlers for it, only the runtime's own */
    const char* event;
    std::vector<Arg> args;
    const char* struct_name = nullptr; /* the struct argument's name ("dmg"), if any */
    std::vector<Field> fields;
    std::vector<uint8_t> value; /* a value as state holds it (tgg.on.posted's) */
};
std::vector<Running> g_running;
std::vector<double> g_changed; /* the last event's changed fields, in order */

void push_field(lua_State* L, const Field& f)
{
    switch (f.kind) {
    case F_FLOAT:
    case F_INT:
        lua_pushnumber(L, f.n);
        break;
    case F_BOOL:
        lua_pushboolean(L, f.n != 0);
        break;
    case F_STRING:
        if (f.s != nullptr) {
            lua_pushstring(L, f.s);
        } else {
            lua_pushnil(L);
        }
        break;
    default:
        push_handle(L, f.kind - F_FIGHTER + 1, (int32_t) f.n);
        break;
    }
}

/* After a tgg.change handler: each field it may change holds a value of the
 * field's type, and the rest are as they were. "" or what's wrong. */
std::string check_fields(lua_State* L, int tbl, const Running& r)
{
    for (const Field& f : r.fields) {
        lua_getfield(L, tbl, f.name);
        const std::string name = std::string(r.struct_name) + "." + f.name;
        std::string bad;
        if (!f.change) {
            push_field(L, f);
            if (!lua_rawequal(L, -1, -2)) {
                bad = name + " can't be changed";
            }
            lua_pop(L, 1);
        } else if (f.kind == F_BOOL) {
            if (!lua_isboolean(L, -1)) {
                bad = name + " is a boolean";
            }
        } else if (!lua_isnumber(L, -1)) {
            bad = name + " is a number";
        } else {
            const double d = lua_tonumber(L, -1);
            if (f.kind == F_INT && !(std::floor(d) == d && d >= INT_MIN && d <= INT_MAX)) {
                bad = name + " is a whole number";
            } else if (f.kind == F_FLOAT && !std::isfinite((float) d)) {
                bad = name + " is a finite number";
            }
        }
        lua_pop(L, 1);
        if (!bad.empty()) {
            return bad;
        }
    }
    return "";
}

void unfault(Script* sc)
{
    if (sim_faulted(sc)) {
        sc->block->fault = 0;
        rebuild(sc);
    }
    if (sc->view) {
        sc->view->faulted = false;
    }
}

} // namespace

/* ---- The loader's side ------------------------------------------------------------------ */

void tgg_script_bind(const char* name, tgg_script_fn fn)
{
    g_bindings[name] = fn;
}

int32_t tgg_script_check_handle(lua_State* L, int idx, int kind)
{
    void* p = lua_tolightuserdatatagged(L, idx, kind);
    if (p == nullptr) {
        luaL_error(L, "argument #%d is a %s", idx, kind_name(kind));
    }
    return (int32_t) ((intptr_t) p - 1);
}

int tgg_script_check_int(lua_State* L, int idx, const char* name)
{
    const double d = luaL_checknumber(L, idx);
    if (!(std::floor(d) == d && d >= INT_MIN && d <= INT_MAX)) {
        luaL_error(L, "argument #%d (%s) is a whole number", idx, name);
    }
    return (int) d;
}

float tgg_script_check_float(lua_State* L, int idx, const char* name)
{
    const float f = (float) luaL_checknumber(L, idx);
    if (!std::isfinite(f)) {
        luaL_error(L, "argument #%d (%s) is a finite number", idx, name);
    }
    return f;
}

int tgg_script_check_bool(lua_State* L, int idx, const char* name)
{
    if (!lua_isboolean(L, idx)) {
        luaL_error(L, "argument #%d (%s) is a boolean", idx, name);
    }
    return lua_toboolean(L, idx);
}

const char* tgg_script_check_string(lua_State* L, int idx, const char* name)
{
    size_t len;
    const char* s = luaL_checklstring(L, idx, &len);
    if (len > 4096 || strlen(s) != len) {
        luaL_error(L, "argument #%d (%s) is text up to 4096 bytes", idx, name);
    }
    return s;
}

void tgg_script_push_handle(lua_State* L, int kind, int32_t v)
{
    push_handle(L, kind, v);
}

void tgg_script_push_string(lua_State* L, const char* s)
{
    if (s != nullptr) {
        lua_pushstring(L, s);
    } else {
        lua_pushnil(L);
    }
}

static bool read_text(const std::string& path, std::string* out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) != 0 && out->size() <= tgg_script::MAX_SOURCE) {
        out->append(buf, n);
    }
    fclose(f);
    return true;
}

/* Lists `file` and what it requires into *listing, reading each file once */
static void list_file(Script* sc, const std::string& file, bool sim, tgg_script::Listing* listing,
                      std::set<std::string>* done, std::string* refused)
{
    if (!done->insert(file).second) {
        return;
    }
    if (sc->files.count(file) == 0) {
        std::string source;
        if (!read_text(sc->dir + "/scripts/" + file, &source)) {
            *refused = "can't read scripts/" + file;
            return;
        }
        sc->files[file] = source;
    }
    const size_t first = listing->requires_.size();
    tgg_script::list(file, sc->files[file], sim, listing);
    const std::vector<tgg_script::Use> required(listing->requires_.begin() + (long) first, listing->requires_.end());
    for (const tgg_script::Use& r : required) {
        list_file(sc, r.name.substr(2) + ".luau", sim, listing, done, refused);
    }
}

void tgg_script_open(int mod, const char* id, const char* dir, tgg_script_opened* out)
{
    memset(out, 0, sizeof *out);
    g_stats = getenv("TGG_SCRIPT_STATS") != nullptr;
    auto sc = std::make_unique<Script>();
    sc->mod = mod;
    sc->id = id;
    sc->dir = dir;
    std::string refused;
    bool any = false;
    for (bool sim : {true, false}) {
        const std::string file = sim ? "sim.luau" : "view.luau";
        FILE* probe = fopen((sc->dir + "/scripts/" + file).c_str(), "rb");
        if (probe == nullptr) {
            continue;
        }
        fclose(probe);
        any = true;
        auto s = std::make_unique<State>();
        s->script = sc.get();
        s->sim = sim;
        std::set<std::string> done;
        list_file(sc.get(), file, sim, &s->listing, &done, &refused);
        for (const std::string& r : s->listing.refusals) {
            refused += (refused.empty() ? "" : "; ") + r;
        }
        if (!s->listing.gameplay.empty() && !out->gameplay) {
            out->gameplay = true;
            sc->gameplay = true;
            snprintf(out->why, sizeof out->why, "%s", s->listing.gameplay.c_str());
        }
        (sim ? sc->sim : sc->view) = std::move(s);
    }
    if (!any) {
        refused = "its manifest says \"script\": true, but it has no scripts/sim.luau or scripts/view.luau";
    }
    snprintf(out->refused, sizeof out->refused, "%s", refused.c_str());
    if (!refused.empty()) {
        g_scripts.erase(mod); /* never started, so kept nowhere */
        return;
    }
    sc->refused = refused;
    g_scripts[mod] = std::move(sc);
}

namespace tgg_script {
const Listing* listing_of(int mod, bool sim)
{
    Script* sc = script_of(mod);
    State* s = sc == nullptr ? nullptr : (sim ? sc->sim : sc->view).get();
    return s != nullptr ? &s->listing : nullptr;
}
} // namespace tgg_script

void tgg_script_each_file(int mod, void (*fn)(const char* name, const void* data, size_t len, void* user),
                          void* user)
{
    Script* sc = script_of(mod);
    for (const auto& [name, source] : sc->files) {
        fn(name.c_str(), source.data(), source.size(), user);
    }
}

bool tgg_script_start(int mod, char* why, size_t cap)
{
    Script* sc = script_of(mod);
    for (State* s : {sc->sim.get(), sc->view.get()}) {
        for (const tgg_script::Use& u : s != nullptr ? s->listing.names : std::vector<tgg_script::Use>()) {
            int kind, value;
            const char* text;
            if (u.name.compare(0, 9, "settings.") == 0 &&
                !tgg_mods_script_setting(mod, u.name.c_str() + 9, &kind, &value, &text)) {
                snprintf(why, cap, "%s:%d: its manifest has no setting %s", u.file.c_str(), u.line,
                         u.name.c_str() + 9);
                g_scripts.erase(mod);
                return false;
            }
        }
    }
    for (State* s : {sc->sim.get(), sc->view.get()}) {
        if (s == nullptr) {
            continue;
        }
        if (s->sim) {
            sc->block = (tgg_script_block_t*) calloc(1, sizeof *sc->block);
            if (sc->block == nullptr) {
                abort();
            }
        }
        const std::string error = start_state(s, s->sim ? "sim.luau" : "view.luau");
        if (!error.empty()) {
            snprintf(why, cap, "%s", error.c_str());
            g_scripts.erase(mod);
            return false;
        }
        if (s->sim) {
            flush(sc);
            if (sim_faulted(sc)) {
                snprintf(why, cap, "its state can't be saved as it loads");
                g_scripts.erase(mod);
                return false;
            }
            rebuild(sc);
        }
    }
    return true;
}

void tgg_script_subscribe(int mod)
{
    Script* sc = script_of(mod);
    std::set<std::string> events;
    for (State* s : {sc->sim.get(), sc->view.get()}) {
        if (s != nullptr) {
            for (auto& [event, refs] : s->handlers) {
                events.insert(event);
            }
        }
    }
    /* The runtime's own: a fault lasts until the match ends */
    events.insert("match_setup");
    events.insert("match_end");
    if (events.count("posted") != 0) {
        events.insert("advance"); /* where tgg.on.posted runs */
    }
    for (const std::string& e : events) {
        if (e == "init" || e == "posted") {
            continue; /* not events: tgg_script_init and advance run them */
        }
        if (sc->subscribed.insert(e).second) {
            tgg_event_subscribe(tgg_event_id(e.c_str()), tgg_script_event_fn(e.c_str()), mod);
        }
    }
}

void* tgg_script_block(int mod, size_t* len)
{
    Script* sc = script_of(mod);
    *len = sizeof(tgg_script_block_t);
    return sc != nullptr ? sc->block : nullptr;
}

/* ---- Hot reload (tgg mod dev) -----------------------------------------------------
 * TGG_SCRIPT_DEV=<mod id>: that mod's files are checked once per shown frame. */

namespace {

std::string g_dev_error;
void (*g_view_reload_hook)(int mod, const char* id);

int64_t file_ns(std::filesystem::file_time_type t)
{
    return (int64_t) std::chrono::duration_cast<std::chrono::nanoseconds>(t.time_since_epoch()).count();
}

/* The time and size of each file the mod has, and of sim.luau and view.luau */
std::map<std::string, std::pair<int64_t, uint64_t>> stamps_of(const Script* sc)
{
    std::map<std::string, std::pair<int64_t, uint64_t>> out;
    std::set<std::string> names = {"sim.luau", "view.luau"};
    for (const auto& [name, source] : sc->files) {
        names.insert(name);
    }
    for (const std::string& name : names) {
        std::error_code ec;
        const std::filesystem::path path = std::filesystem::u8path(sc->dir + "/scripts/" + name);
        const auto when = std::filesystem::last_write_time(path, ec);
        if (ec) {
            continue;
        }
        const uint64_t size = std::filesystem::file_size(path, ec);
        out[name] = std::make_pair(file_ns(when), ec ? (uint64_t) 0 : size);
    }
    return out;
}

/* The new sim state takes over at a logic frame's start: state carries over, the new
 * defaults filling the keys that are new and the keys it no longer has dropped */
void take_over(Script* sc)
{
    std::unique_ptr<State> next = std::move(sc->next_sim);
    State* old = sc->sim.get();
    const char* error = nullptr;
    const size_t n = old != nullptr && !sim_faulted(sc) ? serialize(old, g_scratch, sizeof g_scratch, &error) : 0;
    lua_State* L = next->L;
    lua_getref(L, next->state_ref);
    const int state = lua_gettop(L);
    if (n != 0 && error == nullptr) {
        lua_createtable(L, 0, 0);
        const int was = lua_gettop(L);
        Reader r = {g_scratch, 1};
        read_table_into(L, was, &r);
        lua_pushnil(L);
        while (lua_next(L, state) != 0) {
            lua_pop(L, 1);
            lua_pushvalue(L, -1);
            lua_rawget(L, was);
            if (lua_isnil(L, -1)) {
                lua_pop(L, 1);
            } else {
                lua_pushvalue(L, -2);
                lua_insert(L, -2);
                lua_rawset(L, state);
            }
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    sc->sim = std::move(next);
    if (sim_faulted(sc)) {
        sc->block->fault = 0;
    }
    flush(sc);
    if (!sim_faulted(sc)) {
        rebuild(sc);
    }
    tgg_script_subscribe(sc->mod);
    tgg_mods_log("%s: sim.luau reloaded, its state carried over", sc->id.c_str());
}

/* Reads and lists the mod's files again, and loads what changed: a view at once, a
 * sim for the next logic frame. "" or why it can't. */
std::string reload(Script* sc, bool netplay, bool replay, bool sim_changed, bool view_changed)
{
    Script fresh;
    fresh.mod = sc->mod;
    fresh.id = sc->id;
    fresh.dir = sc->dir;
    std::string refused;
    bool gameplay = false;
    std::unique_ptr<State> states[2];
    for (bool sim : {true, false}) {
        const std::string file = sim ? "sim.luau" : "view.luau";
        if (!std::filesystem::exists(std::filesystem::u8path(sc->dir + "/scripts/" + file))) {
            continue;
        }
        auto s = std::make_unique<State>();
        s->script = sc;
        s->sim = sim;
        std::set<std::string> done;
        list_file(&fresh, file, sim, &s->listing, &done, &refused);
        for (const std::string& r : s->listing.refusals) {
            refused += (refused.empty() ? "" : "; ") + r;
        }
        for (const tgg_script::Use& u : s->listing.names) {
            int kind, value;
            const char* text;
            if (u.name.compare(0, 9, "settings.") == 0 &&
                !tgg_mods_script_setting(sc->mod, u.name.c_str() + 9, &kind, &value, &text)) {
                refused += (refused.empty() ? "" : "; ") + u.file + ":" + std::to_string(u.line) +
                           ": its manifest has no setting " + u.name.substr(9);
            }
        }
        gameplay = gameplay || !s->listing.gameplay.empty();
        states[sim ? 0 : 1] = std::move(s);
    }
    if (!refused.empty()) {
        return refused;
    }
    if (gameplay != sc->gameplay) {
        return std::string("it would be ") + (gameplay ? "gameplay" : "display") +
               " now. Restart the game to load it that way.";
    }
    if ((states[0] == nullptr) != (sc->sim == nullptr) || (states[1] == nullptr) != (sc->view == nullptr)) {
        return "a file was added or removed. Restart the game to load it.";
    }
    if (gameplay && netplay && sim_changed) {
        return "a gameplay script reloads once the netplay session ends";
    }
    std::map<std::string, std::string> files = sc->files;
    sc->files = fresh.files;
    std::string error;
    if (view_changed && states[1] != nullptr) {
        error = start_state(states[1].get(), "view.luau");
    }
    if (error.empty() && sim_changed && states[0] != nullptr) {
        error = start_state(states[0].get(), "sim.luau");
    }
    if (!error.empty()) {
        sc->files = files;
        return error;
    }
    if (view_changed && states[1] != nullptr) {
        sc->view = std::move(states[1]);
        tgg_script_subscribe(sc->mod);
        if (g_view_reload_hook != nullptr) {
            g_view_reload_hook(sc->mod, sc->id.c_str());
        }
        tgg_mods_log("%s: view.luau reloaded", sc->id.c_str());
    }
    if (sim_changed && states[0] != nullptr) {
        sc->next_sim = std::move(states[0]);
        if (replay) {
            tgg_mods_log("%s: sim.luau changed during a replay. The check runs the new code from the next frame.",
                         sc->id.c_str());
        }
    }
    return "";
}

} // namespace

static uint32_t busiest(const State* s)
{
    return std::max(s->worst_frame, s->safepoints);
}

static std::string budget_text(uint32_t most)
{
    char text[256];
    snprintf(text, sizeof text, "sim.luau's busiest logic frame took %u of the %u safepoints a frame has (%u%%)%s",
             (unsigned) most, (unsigned) SIM_SAFEPOINTS, (unsigned) (most * 100ull / SIM_SAFEPOINTS),
             most * 2 > SIM_SAFEPOINTS ? ". That's over half, and running out switches it off until the match ends"
                                       : "");
    return text;
}

void tgg_scripts_dev_frame(bool netplay, bool replay)
{
    static const char* dev = getenv("TGG_SCRIPT_DEV");
    if (dev == nullptr || *dev == '\0') {
        return;
    }
    for (auto& [mod, sc] : g_scripts) {
        if (sc->id != dev) {
            continue;
        }
        /* The budget: once it's used, and again each time the busiest frame passes another
         * tenth. A reload starts over. */
        if (const State* s = sc->sim.get()) {
            if (s != sc->dev_sim) {
                sc->dev_sim = s;
                sc->dev_tenth = -1;
            }
            const uint32_t most = busiest(s);
            const int tenth = (int) (most * 10ull / SIM_SAFEPOINTS);
            if (most != 0 && tenth > sc->dev_tenth) {
                sc->dev_tenth = tenth;
                tgg_mods_log("%s: %s", sc->id.c_str(), budget_text(most).c_str());
            }
        }
        if (sc->stamps.empty()) {
            sc->stamps = stamps_of(sc.get());
            tgg_mods_log("%s: watching scripts/ for changes (TGG_SCRIPT_DEV)", sc->id.c_str());
            return;
        }
        const auto now = stamps_of(sc.get());
        if (now == sc->stamps) {
            return;
        }
        const Clock::time_point t = Clock::now();
        /* Which file changed: a module either file requires reloads both */
        bool sim_changed = false, view_changed = false;
        double since_save = -1; /* ms from the newest changed file's save to now, where the OS says */
        for (const auto& [name, stamp] : now) {
            auto was = sc->stamps.find(name);
            if (was != sc->stamps.end() && was->second == stamp) {
                continue;
            }
#ifndef _WIN32
            struct stat st;
            struct timespec ts;
            if (stat((sc->dir + "/scripts/" + name).c_str(), &st) == 0 && clock_gettime(CLOCK_REALTIME, &ts) == 0) {
#ifdef __APPLE__
                const struct timespec m = st.st_mtimespec;
#else
                const struct timespec m = st.st_mtim;
#endif
                const double ms = (double) (ts.tv_sec - m.tv_sec) * 1e3 + (double) (ts.tv_nsec - m.tv_nsec) / 1e6;
                since_save = since_save < 0 ? ms : std::min(since_save, ms);
            }
#endif
            sim_changed = sim_changed || name != "view.luau";
            view_changed = view_changed || name != "sim.luau";
        }
        const std::string error = reload(sc.get(), netplay, replay, sim_changed && sc->sim != nullptr,
                                         view_changed && sc->view != nullptr);
        if (error.empty()) {
            sc->stamps = now;
            if (since_save >= 0) {
                tgg_mods_log("%s: reloaded in %.1f ms, %.1f ms after the file was saved", sc->id.c_str(),
                             ns_since(t) / 1e6, since_save);
            } else {
                tgg_mods_log("%s: reloaded in %.1f ms", sc->id.c_str(), ns_since(t) / 1e6);
            }
            g_dev_error.clear();
        } else if (g_dev_error != sc->id + ": " + error) {
            g_dev_error = sc->id + ": " + error;
            tgg_mods_log("%s. The old code keeps running.", g_dev_error.c_str());
        }
        return;
    }
}

int tgg_script_mod(lua_State* L)
{
    return state_of(L)->script->mod;
}

const char* tgg_script_id(lua_State* L)
{
    return state_of(L)->script->id.c_str();
}

bool tgg_script_loading(lua_State* L)
{
    return state_of(L)->loading;
}

void tgg_script_budget_extend(lua_State* L, int64_t elapsed_ns)
{
    State* s = state_of(L);
    if (!s->sim && elapsed_ns > 0) {
        s->deadline += std::chrono::nanoseconds(elapsed_ns);
    }
}

void tgg_script_keep(lua_State* L, const char* key, int idx)
{
    State* s = state_of(L);
    auto old = s->kept.find(key);
    if (old != s->kept.end()) {
        lua_unref(L, old->second);
    }
    lua_pushvalue(L, idx);
    s->kept[key] = lua_ref(L, -1);
    lua_pop(L, 1);
}

void tgg_script_unkeep(lua_State* L, const char* key)
{
    State* s = state_of(L);
    auto old = s->kept.find(key);
    if (old != s->kept.end()) {
        lua_unref(L, old->second);
        s->kept.erase(old);
    }
}

bool tgg_script_view_has_kept(int mod, const char* key)
{
    Script* sc = script_of(mod);
    if (sc == nullptr || sc->view == nullptr || key == nullptr) {
        return false;
    }
    return sc->view->kept.find(key) != sc->view->kept.end();
}

void tgg_script_set_view_reload_hook(void (*fn)(int mod, const char* id))
{
    g_view_reload_hook = fn;
}

/* Calls the function a state keeps by `key`: the view's, or the sim's as shared code */
static bool kept_call(int mod, bool shared, const char* key, int arg_kind, int arg, const char* text, char* out,
                      size_t cap, tgg_script_pusher push, const void* pushed)
{
    Script* sc = script_of(mod);
    State* s = sc == nullptr ? nullptr : shared ? sc->sim.get() : sc->view.get();
    if (s == nullptr || (shared ? sim_faulted(sc) : s->faulted)) {
        return false;
    }
    auto k = s->kept.find(key);
    if (k == s->kept.end()) {
        return false;
    }
    Capped uncapped(s, false);
    /* Shared code: its own counted budget, as a logic frame's, which it leaves as it was */
    struct Budget {
        State* s;
        uint32_t safepoints, limit;
        ~Budget()
        {
            if (s != nullptr) {
                s->safepoints = safepoints;
                s->limit = limit;
            }
        }
    } budget = {shared ? s : nullptr, s->safepoints, s->limit};
    Where where(shared ? SHARED : nullptr);
    if (shared) {
        s->limit = SIM_SAFEPOINTS;
        sc->sim_runs++; /* the view's copy of state is old after it */
    } else {
        refresh_view(sc);
        s->deadline = Clock::now() + VIEW_TIME;
    }
    s->safepoints = 0;
    lua_State* T = s->T;
    const int base = lua_gettop(T);
    lua_checkstack(T, 3);
    lua_getref(T, k->second);
    int nargs = 0;
    if (arg_kind == TGG_SCRIPT_ARG_BOOL) {
        lua_pushboolean(T, arg);
        nargs = 1;
    } else if (arg_kind == TGG_SCRIPT_ARG_STRING) {
        if (text != nullptr) {
            lua_pushstring(T, text);
        } else {
            lua_pushnil(T);
        }
        nargs = 1;
    } else if (push != nullptr) {
        if (pushed != nullptr) {
            push(T, pushed);
        } else {
            lua_pushnil(T);
        }
        nargs = 1;
    }
    int rc;
    {
        Capped capped(s, true);
        rc = lua_pcall(T, nargs, out != nullptr ? 1 : 0, 0);
    }
    bool ok = rc == 0 && !s->over_budget && !s->over_memory;
    if (ok && out != nullptr) {
        const char* r = lua_tostring(T, -1);
        if (r == nullptr) {
            lua_pushfstring(T, "%s gives a string", key);
            ok = false;
        } else {
            snprintf(out, cap, "%s", r);
        }
    }
    if (!ok) {
        const char* why = rc != 0 || out != nullptr ? lua_tostring(T, -1) : nullptr;
        fault(s, key, why != nullptr ? why : s->over_budget ? "over its budget" : "over its memory cap");
        s->over_budget = false;
        s->over_memory = false;
    }
    lua_settop(T, base);
    return ok;
}

bool tgg_script_view_call(int mod, const char* key, int arg_kind, int arg, const char* text, char* out, size_t cap)
{
    return kept_call(mod, false, key, arg_kind, arg, text, out, cap, nullptr, nullptr);
}

bool tgg_script_view_call_push(int mod, const char* key, tgg_script_pusher push, const void* arg)
{
    return kept_call(mod, false, key, TGG_SCRIPT_ARG_NONE, 0, nullptr, nullptr, 0, push, arg);
}

int tgg_script_view_call_handoff(int mod, const char* key, tgg_script_pusher push, const void* arg, char* reason,
                                 size_t reason_cap)
{
    if (reason != nullptr && reason_cap > 0) {
        reason[0] = '\0';
    }
    Script* sc = script_of(mod);
    State* s = sc != nullptr ? sc->view.get() : nullptr;
    if (s == nullptr || s->faulted) {
        if (reason != nullptr && reason_cap > 0) {
            snprintf(reason, reason_cap, "handler unavailable");
        }
        return -1;
    }
    auto k = s->kept.find(key);
    if (k == s->kept.end()) {
        if (reason != nullptr && reason_cap > 0) {
            snprintf(reason, reason_cap, "handler unavailable");
        }
        return -1;
    }
    Capped uncapped(s, false);
    Where where(nullptr);
    refresh_view(sc);
    s->deadline = Clock::now() + VIEW_TIME;
    s->safepoints = 0;
    lua_State* T = s->T;
    const int base = lua_gettop(T);
    lua_checkstack(T, 4);
    lua_getref(T, k->second);
    if (push != nullptr && arg != nullptr) {
        push(T, arg);
    } else {
        lua_pushnil(T);
    }
    int rc;
    {
        Capped capped(s, true);
        rc = lua_pcall(T, 1, 2, 0);
    }
    int result = -1;
    if (s->over_budget || s->over_memory) {
        const char* why = s->over_budget ? "over its budget" : "over its memory cap";
        fault(s, key, why);
        s->over_budget = false;
        s->over_memory = false;
        if (reason != nullptr && reason_cap > 0) {
            snprintf(reason, reason_cap, "%s", why);
        }
    } else if (rc != 0) {
        const char* why = lua_tostring(T, -1);
        const char* msg = why != nullptr ? why : "script error";
        tgg_mods_log("%s: error in %s: %s", sc->id.c_str(), key, msg);
        if (reason != nullptr && reason_cap > 0) {
            snprintf(reason, reason_cap, "%s", msg);
        }
    } else {
        const int first = base + 1;
        const int second = base + 2;
        if (lua_isnil(T, first) || (lua_isboolean(T, first) && lua_toboolean(T, first))) {
            result = 0;
        } else {
            const char* why = lua_type(T, second) == LUA_TSTRING ? lua_tostring(T, second) : nullptr;
            if (reason != nullptr && reason_cap > 0) {
                snprintf(reason, reason_cap, "%s", (why != nullptr && why[0] != '\0') ? why : "rejected");
            }
        }
    }
    lua_settop(T, base);
    return result;
}

bool tgg_script_shared_call(int mod, const char* key, int arg_kind, int arg, tgg_script_pusher push, const void* pushed)
{
    return kept_call(mod, true, key, arg_kind, arg, nullptr, nullptr, 0, push, pushed);
}

void tgg_script_set_session(int (*players)(void))
{
    g_session_players = players;
}

void tgg_script_set_frames(int (*frame)(void), int (*final)(void))
{
    g_frame = frame;
    g_frame_final = final;
}

bool tgg_script_is_sim(lua_State* L)
{
    return state_of(L)->sim;
}

bool tgg_script_in_shared(void)
{
    return !g_where.empty() && g_where.back() == SHARED;
}

const char* tgg_script_faulted_at(int mod, bool in_match)
{
    Script* sc = script_of(mod);
    if (sc == nullptr) {
        return nullptr;
    }
    if (in_match) {
        return sc->match_fault_at.empty() ? nullptr : sc->match_fault_at.c_str();
    }
    return sim_faulted(sc) ? sc->fault_at.c_str() : nullptr;
}

void tgg_script_unfault(int mod)
{
    Script* sc = script_of(mod);
    if (sc != nullptr && sim_faulted(sc) && sc->block->fault == 2) {
        unfault(sc);
    }
    if (sc != nullptr) {
        sc->match_fault_at.clear();
    }
}

int tgg_scripts_shared_hashes(int* mods, uint32_t* hashes, int cap)
{
    int n = 0;
    for (auto& [mod, sc] : g_scripts) {
        if (!sc->gameplay || sc->sim == nullptr || n == cap) {
            continue;
        }
        flush(sc.get());
        const tgg_script_block_t* b = sc->block;
        uint32_t h = 2166136261u;
        auto mix = [&h](const uint8_t* p, size_t len) {
            for (size_t i = 0; i < len; i++) {
                h = (h ^ p[i]) * 16777619u;
            }
        };
        mix(&b->fault, 1);
        mix(b->data, b->len);
        mods[n] = mod;
        hashes[n++] = h;
    }
    return n;
}

const char* tgg_scripts_dev_error(void)
{
    return g_dev_error.empty() ? nullptr : g_dev_error.c_str();
}

/* ---- The host's hooks ------------------------------------------------------------- */

void tgg_scripts_frame(void)
{
    for (auto& [mod, sc] : g_scripts) {
        if (sc->next_sim) {
            take_over(sc.get());
        }
        State* s = sc->sim.get();
        if (s == nullptr) {
            continue;
        }
        if (g_stats && sc->frame_ns != 0) {
            (tgg_resim() ? sc->rerun : sc->frame).add(sc->frame_ns);
        }
        sc->frame_ns = 0;
        sc->sim_runs++;
        s->worst_frame = std::max(s->worst_frame, s->safepoints);
        s->safepoints = 0;
        if (!sim_faulted(sc.get())) {
            const Clock::time_point t = Clock::now();
            flush(sc.get());
            if (!sim_faulted(sc.get())) {
                rebuild(sc.get());
            }
            if (g_stats) {
                sc->canon.add(ns_since(t));
            }
        }
    }
}

void tgg_scripts_flush(void)
{
    for (auto& [mod, sc] : g_scripts) {
        if (sc->sim) {
            const Clock::time_point t = Clock::now();
            flush(sc.get());
            if (g_stats) {
                sc->save.add(ns_since(t));
            }
        }
    }
}

void tgg_scripts_restored(void)
{
    for (auto& [mod, sc] : g_scripts) {
        sc->sim_runs++;
        if (sc->sim && !sim_faulted(sc.get())) {
            const Clock::time_point t = Clock::now();
            sc->sim->safepoints = sc->block->safepoints;
            rebuild(sc.get());
            if (g_stats) {
                sc->restore.add(ns_since(t));
            }
        }
    }
}

void tgg_script_budget(int mod, char* out, size_t len)
{
    const Script* sc = script_of(mod);
    snprintf(out, len, "%s", sc != nullptr && sc->sim != nullptr ? budget_text(busiest(sc->sim.get())).c_str() : "");
}

void tgg_script_posts(int mod, unsigned* given, unsigned* made)
{
    const Script* sc = script_of(mod);
    *given = sc != nullptr ? sc->given : 0;
    *made = sc != nullptr ? sc->post_seq : 0;
}

void tgg_scripts_stats(void)
{
    static bool printed;
    if (!g_stats || printed) {
        return;
    }
    printed = true;
    for (auto& [mod, sc] : g_scripts) {
        const char* id = sc->id.c_str();
        for (State* s : {sc->sim.get(), sc->view.get()}) {
            if (s == nullptr) {
                continue;
            }
            tgg_mods_log("%s: %s %s, memory %zu bytes, %zu peak, %llu safepoints, worst logic frame %u", id,
                         s->sim ? "sim.luau" : "view.luau",
                         (s->sim ? sim_faulted(sc.get()) : s->faulted) ? "faulted" : "ran", s->memory, s->peak,
                         (unsigned long long) s->all_safepoints, (unsigned) busiest(s));
        }
        if (sc->block != nullptr) {
            tgg_mods_log("%s: state %u bytes", id, (unsigned) sc->block->len);
        }
        sc->frame.print(id, "logic frame");
        sc->rerun.print(id, "re-run frame");
        sc->save.print(id, "save (write state)");
        sc->restore.print(id, "restore (rebuild)");
        sc->canon.print(id, "frame start (write, rebuild)");
        sc->copy.print(id, "view state copy");
    }
}

/* ---- The event bridge (script_events.c) ------------------------------------------- */

/* Before advance's handlers: tgg.on.posted, for each post whose frame is now final,
 * in order, once */
void deliver_posts(Script* sc)
{
    State* v = sc->view.get();
    std::vector<std::vector<uint8_t>> due = std::move(sc->direct);
    sc->direct.clear();
    if (sc->post_seq < sc->delivered) {
        sc->delivered = sc->post_seq; /* an older state came back (a save state): its posts were seen */
    }
    const int final = g_frame_final != nullptr ? g_frame_final() : INT_MAX;
    uint32_t seq = sc->post_seq - (uint32_t) sc->posts.size();
    for (const Script::Post& post : sc->posts) {
        if (++seq <= sc->delivered) {
            continue;
        }
        if (post.frame > final) {
            break;
        }
        due.push_back(post.value);
        sc->delivered = seq;
    }
    if (v == nullptr || v->handlers.count("posted") == 0) {
        return;
    }
    for (std::vector<uint8_t>& value : due) {
        if (v->faulted) {
            break;
        }
        refresh_view(sc);
        g_running.push_back({sc, v, "posted", {{6, 0, 0, nullptr}}});
        sc->given++;
        g_running.back().value = std::move(value);
        tgg_script_event_end();
    }
}

bool tgg_script_event_begin(const char* event)
{
    Script* sc = script_of(tgg_event_mod());
    if (sc == nullptr) {
        return false;
    }
    if (strcmp(event, "advance") == 0) {
        deliver_posts(sc);
    }
    const tgg_script::Event* e = tgg_script::find_event(event);
    const bool sim = e == nullptr || strcmp(e->side, "sim") == 0;
    if (strcmp(event, "match_setup") == 0 && sim_faulted(sc) && sc->block->fault == 2) {
        unfault(sc); /* faulted outside a match: the next one starts clean */
    }
    State* s = sim ? sc->sim.get() : sc->view.get();
    if (s != nullptr && (s->handlers.count(event) == 0 || (sim ? sim_faulted(sc) : s->faulted))) {
        s = nullptr;
    }
    if (s != nullptr && sim && sc->gameplay && !tgg_in_match() && g_session_players != nullptr && g_session_players() > 1 &&
        (strcmp(event, "tick") == 0 || strcmp(event, "tick_end") == 0)) {
        s = nullptr; /* the games' frames outside a match aren't in step: shared code is the shared screen */
    }
    if (s == nullptr && strcmp(event, "match_end") != 0) {
        return false;
    }
    if (s != nullptr && !s->sim) {
        refresh_view(sc);
    }
    g_running.push_back({sc, s, event, {}});
    return true;
}

void tgg_script_arg_number(double v)
{
    g_running.back().args.push_back({1, v});
}

void tgg_script_arg_bool(int v)
{
    g_running.back().args.push_back({2, v != 0 ? 1.0 : 0.0});
}

void tgg_script_arg_handle(int kind, int32_t v)
{
    g_running.back().args.push_back({3, (double) v, kind});
}

void tgg_script_set_match_pusher(tgg_script_pusher push)
{
    g_match_pusher = push;
}

void tgg_script_arg_match(const void* match)
{
    g_running.back().args.push_back({match != nullptr ? 5 : 0, 0, 0, match});
}

void tgg_script_arg_nil(void)
{
    g_running.back().args.push_back({0, 0});
}

void tgg_script_arg_struct(const char* name)
{
    g_running.back().args.push_back({4, 0});
    g_running.back().struct_name = name;
}

void tgg_script_field(const char* name, int kind, double v, int change)
{
    g_running.back().fields.push_back({name, kind, v, nullptr, change != 0});
}

void tgg_script_field_string(const char* name, const char* v, int change)
{
    g_running.back().fields.push_back({name, F_STRING, 0, v, change != 0});
}

double tgg_script_changed(int i)
{
    return i >= 0 && (size_t) i < g_changed.size() ? g_changed[(size_t) i] : 0;
}

bool tgg_script_event_end(void)
{
    Running r = std::move(g_running.back());
    g_running.pop_back();
    Script* sc = r.script;
    State* s = r.state;
    bool changed = false;
    if (s != nullptr) {
        Capped uncapped(s, false);
        const Clock::time_point t = Clock::now();
        if (!s->sim) {
            s->safepoints = 0;
            s->deadline = t + VIEW_TIME;
        }
        lua_State* T = s->T;
        const int base = lua_gettop(T); /* an event inside a handler runs on top */
        lua_checkstack(T, (int) r.args.size() + 4);
        /* The struct argument: one table, which each handler sees after the
         * last one's change; a tgg.on handler's is read-only */
        int tbl = 0;
        if (r.struct_name != nullptr) {
            lua_createtable(T, 0, (int) r.fields.size());
            for (const Field& f : r.fields) {
                push_field(T, f);
                lua_setfield(T, -2, f.name);
            }
            tbl = lua_gettop(T);
        }
        bool ok = true;
        for (const State::Handler& h : s->handlers[r.event]) {
            lua_getref(T, h.ref);
            for (const Arg& a : r.args) {
                if (a.kind == 1) {
                    lua_pushnumber(T, a.n);
                } else if (a.kind == 2) {
                    lua_pushboolean(T, a.n != 0);
                } else if (a.kind == 3) {
                    push_handle(T, a.tag, (int32_t) a.n);
                } else if (a.kind == 4) {
                    lua_setreadonly(T, tbl, !h.change);
                    lua_pushvalue(T, tbl);
                } else if (a.kind == 5 && g_match_pusher != nullptr) {
                    /* A table of its own for each handler: a value to keep or change */
                    g_match_pusher(T, a.p);
                } else if (a.kind == 6) {
                    Reader v = {r.value.data(), 0};
                    read_value(T, &v);
                } else {
                    lua_pushnil(T);
                }
            }
            s->in_on = !h.change;
            int rc;
            {
                Capped capped(s, true);
                Where where(r.event);
                rc = lua_pcall(T, (int) r.args.size(), 0, 0);
            }
            s->in_on = false;
            std::string bad;
            if (rc == 0 && h.change && tbl != 0 && !s->over_budget && !s->over_memory) {
                bad = check_fields(T, tbl, r);
            }
            if (rc != 0 || s->over_budget || s->over_memory || !bad.empty()) {
                const char* why = rc != 0 ? lua_tostring(T, -1) : nullptr;
                fault(s, r.event,
                      !bad.empty()     ? bad.c_str()
                      : why != nullptr ? why
                      : s->over_budget ? "over its budget"
                      : s->over_memory ? "over its memory cap"
                                       : "an error");
                s->over_budget = false;
                s->over_memory = false;
                ok = false;
                break;
            }
            changed = changed || h.change;
        }
        changed = changed && ok && tbl != 0;
        if (changed) {
            g_changed.clear();
            for (const Field& f : r.fields) {
                if (f.change) {
                    lua_getfield(T, tbl, f.name);
                    g_changed.push_back(f.kind == F_BOOL ? (lua_toboolean(T, -1) ? 1.0 : 0.0) : lua_tonumber(T, -1));
                    lua_pop(T, 1);
                }
            }
        }
        lua_settop(T, base);
        if (s->sim) {
            sc->frame_ns += ns_since(t);
        }
    }
    if (strcmp(r.event, "match_end") == 0) {
        sc->match_fault_at = sim_faulted(sc) ? sc->fault_at : "";
        unfault(sc);
    }
    return changed;
}

void tgg_script_init(int mod)
{
    Script* sc = script_of(mod);
    State* s = sc != nullptr ? sc->view.get() : nullptr;
    if (s == nullptr || s->faulted || s->handlers.count("init") == 0) {
        return;
    }
    refresh_view(sc);
    g_running.push_back({sc, s, "init", {}});
    tgg_script_event_end();
}

/* ---- The battery (tgg-script battery): one hash of everything a sim script
 * can compute, which must be the same on every platform ---------------------- */

namespace {

uint64_t fnv(uint64_t h, const void* data, size_t len)
{
    const uint8_t* p = (const uint8_t*) data;
    for (size_t i = 0; i < len; i++) {
        h = (h ^ p[i]) * 0x100000001b3ull;
    }
    return h;
}

uint64_t g_values = 0xcbf29ce484222325ull, g_emits;
State* g_battery;

int battery_emit(lua_State* L)
{
    const int n = lua_gettop(L);
    for (int i = 1; i <= n; i++) {
        const int type = lua_type(L, i);
        g_values = fnv(g_values, &type, 1);
        switch (type) {
        case LUA_TNUMBER: {
            /* NaN's sign isn't something a script can see, so it isn't hashed */
            double d = lua_tonumber(L, i);
            uint64_t bits;
            if (d != d) {
                bits = 0x7ff8000000000000ull;
            } else {
                memcpy(&bits, &d, 8);
            }
            g_values = fnv(g_values, &bits, 8);
            break;
        }
        case LUA_TSTRING: {
            size_t len;
            const char* str = lua_tolstring(L, i, &len);
            g_values = fnv(g_values, str, len);
            break;
        }
        case LUA_TBOOLEAN: {
            const uint8_t b = lua_toboolean(L, i);
            g_values = fnv(g_values, &b, 1);
            break;
        }
        default:
            break;
        }
        g_emits++;
    }
    return 0;
}

int battery_say(lua_State* L)
{
    printf("battery: %s (%llu safepoints, %zu bytes, values %016llx)\n", luaL_checkstring(L, 1),
           (unsigned long long) g_battery->all_safepoints, g_battery->memory, (unsigned long long) g_values);
    return 0;
}

const char* g_battery_arg;

void battery_globals(lua_State* L)
{
    lua_pushcfunction(L, battery_emit, "emit");
    lua_setglobal(L, "emit");
    lua_pushcfunction(L, battery_say, "say");
    lua_setglobal(L, "say");
    lua_pushstring(L, g_battery_arg);
    lua_setglobal(L, "ARG");
}

} // namespace

extern "C" int tgg_script_battery(const char* path, const char* arg, const char* expect)
{
    Script sc;
    sc.id = "battery";
    std::string source;
    if (!read_text(path, &source)) {
        fprintf(stderr, "battery: can't read %s\n", path);
        return 2;
    }
    sc.files["battery.luau"] = source;
    State s;
    s.script = &sc;
    s.sim = true;
    s.cap = 256u << 20;
    s.limit = 0xffffffffu;
    s.listing.names.push_back({"f32", "battery.luau", 1});
    g_battery = &s;
    g_battery_arg = arg != nullptr ? arg : "";
    lua_CompileOptions opts = {};
    opts.optimizationLevel = 2;
    opts.debugLevel = 1;
    size_t size = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &opts, &size);
    const uint64_t bytecode_hash = fnv(0xcbf29ce484222325ull, bytecode, size);
    free(bytecode);
    const Clock::time_point t = Clock::now();
    const std::string error = start_state(&s, "battery.luau", battery_globals);
    if (!error.empty()) {
        fprintf(stderr, "battery: %s\n", error.c_str());
        return 2;
    }
    /* Everything the port counts must match too: the budget is safepoints
     * and the cap is bytes */
    const uint64_t counts[4] = {s.all_safepoints, s.memory, s.peak, s.allocs};
    const uint64_t total = fnv(fnv(g_values, &bytecode_hash, 8), counts, sizeof counts);
    char hash[17];
    snprintf(hash, sizeof hash, "%016llx", (unsigned long long) total);
    printf("battery: values %016llx, bytecode %016llx, %llu emitted, %llu safepoints, memory %zu bytes "
           "now, %zu peak, %zu allocations, %.1f ms\n",
           (unsigned long long) g_values, (unsigned long long) bytecode_hash, (unsigned long long) g_emits,
           (unsigned long long) s.all_safepoints, s.memory, s.peak, s.allocs, ns_since(t) / 1e6);
    printf("battery: hash %s\n", hash);
    if (expect != nullptr && strcmp(expect, hash) != 0) {
        printf("battery: FAILED, expected %s\n", expect);
        return 1;
    }
    return 0;
}
