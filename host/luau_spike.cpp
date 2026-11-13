/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The Luau spike (tgg-melee-goals/luau-plan.md, step 0): is Luau the same on
 * three machines, and cheap enough? Throwaway: one sim script, given by
 * TGG_LUAU_SIM=<file.luau>, with hand-written bindings for three events
 * (tick, fighter_input, fighter_damage) and six fighter reads.
 *
 * The script's changing data is one table, `state`. The port writes it into
 * a byte block at every save (host_state_save, host_snapshot_take) and at
 * every checksum, in a fixed order, so the existing save, restore and
 * checksum cover it; after a restore it rebuilds the table from the block
 * when the bytes differ from the live table's.
 *
 * Also two checks that need no disc:
 *   tgg-melee --luau-battery <file.luau> [--expect <hash>]
 *   tgg-melee --luau-ucf <file.luau>
 *
 * TGG_SCRIPT_STATS=1 prints the cost at exit.
 */
#include "lua.h"
#include "luacode.h"
#include "lualib.h"
#include "tgg_libm.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include <vector>

extern "C" {
/* The mod runtime (mods/src/internal.h, events.c) */
int tgg_event_id(const char* name);
void tgg_event_subscribe(int id, const void* fn, int mod);
int tgg_resim(void);

/* The curated reads (host/curated.c) */
int tgg_fighter_action(int32_t fighter);
float tgg_fighter_action_frame(int32_t fighter);
float tgg_fighter_x(int32_t fighter);
float tgg_fighter_y(int32_t fighter);
float tgg_fighter_percent(int32_t fighter);
bool tgg_fighter_grounded(int32_t fighter);

void host_state_add_extra(void* ptr, size_t len);

typedef struct tgg_input {
    float stick_x, stick_y;
    float cstick_x, cstick_y;
} tgg_input;
typedef struct tgg_damage {
    float amount;
    int32_t source;
    int source_kind;
} tgg_damage;

void host_luau_init(void);
void host_luau_flush(void);
void host_luau_restored(void);
void host_luau_stats(void);
const uint8_t* host_luau_block(size_t* len);
int host_luau_cli(int argc, char** argv);
}

/* ---- The math Luau's patches route here (Luau/TggMath.h) --------------------
 * musl's double functions, built from source with no fused multiply-adds
 * (extern/musl-math), so every platform computes the same bits. Not the
 * game's own float functions: those are series that only converge for the
 * arguments the game gives them (expf loops forever from about 12 up). */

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

/* ---- Stats ------------------------------------------------------------------ */

typedef std::chrono::steady_clock Clock;

static uint64_t ns_since(Clock::time_point t)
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
    void print(const char* what) const
    {
        if (n != 0) {
            printf("luau: %-22s %8llu  avg %7.2f us  worst %8.2f us\n", what, (unsigned long long) n,
                   total / 1000.0 / n, worst / 1000.0);
        }
    }
};

/* ---- One sim state ---------------------------------------------------------- */

struct Mem {
    size_t now = 0, peak = 0, cap = 4u << 20, allocs = 0;
};

static void* l_alloc(void* ud, void* ptr, size_t osize, size_t nsize)
{
    Mem* m = (Mem*) ud;
    if (nsize == 0) {
        free(ptr);
        m->now -= osize;
        return nullptr;
    }
    if (nsize > osize && m->now - osize + nsize > m->cap) {
        return nullptr; /* Luau raises "not enough memory" */
    }
    void* p = realloc(ptr, nsize);
    if (p == nullptr) {
        return nullptr;
    }
    m->now = m->now - osize + nsize;
    m->peak = std::max(m->peak, m->now);
    m->allocs++;
    return p;
}

enum { EV_TICK, EV_INPUT, EV_DAMAGE, EV_COUNT };
static const char* const k_event_names[EV_COUNT] = { "tick", "fighter_input", "fighter_damage" };

struct Sim {
    lua_State* L = nullptr; /* the main state */
    lua_State* T = nullptr; /* the script's sandboxed thread */
    Mem mem;
    std::vector<int> on[EV_COUNT];     /* refs of tgg.on handlers */
    std::vector<int> change[EV_COUNT]; /* refs of tgg.change handlers */
    int state_ref = LUA_NOREF;
    int input_ref = LUA_NOREF, damage_ref = LUA_NOREF;
    bool faulted = false;
    /* The budget, in safepoints per logic frame */
    uint64_t cap = 0, frame_safepoints = 0, safepoints = 0;
};

static Sim g_sim;
static bool g_on;
static bool g_stats;

/* Stats */
static Stat g_frame, g_frame_resim, g_save, g_restore_rebuilt, g_checksum, g_canon;
static uint64_t g_frame_ns, g_frame_sp, g_worst_frame_sp;
static bool g_frame_open;

/* The battery's dump: safepoints by the source line they were taken at */
static std::vector<uint64_t>* g_line_safepoints;

static void on_interrupt(lua_State* L, int gc)
{
    if (gc >= 0) {
        return; /* the collector's: its timing isn't the script's */
    }
    g_sim.safepoints++;
    if (g_line_safepoints != nullptr) {
        lua_Debug ar = {};
        if (lua_getinfo(L, 0, "l", &ar) && ar.currentline >= 0) {
            if ((size_t) ar.currentline >= g_line_safepoints->size()) {
                g_line_safepoints->resize((size_t) ar.currentline + 1);
            }
            (*g_line_safepoints)[(size_t) ar.currentline]++;
        }
    }
    if (++g_sim.frame_safepoints > g_sim.cap && g_sim.cap != 0) {
        luaL_error(L, "over its budget of %llu safepoints in a frame", (unsigned long long) g_sim.cap);
    }
}

static void remove_field(lua_State* L, const char* table, const char* name)
{
    lua_getglobal(L, table);
    lua_pushnil(L);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

/* A sim state: the libraries that are the same everywhere, without what can
 * see the machine (the clock, addresses, the collector, the C RNG) */
static lua_State* new_sim_state(Mem* mem)
{
    lua_State* L = lua_newstate(l_alloc, mem);
    lua_tggsetdeterministic(L, 1);
    lua_pushcfunction(L, luaopen_base, "");
    lua_call(L, 0, 0);
    luaopen_string(L);
    luaopen_table(L);
    luaopen_math(L);
    luaopen_bit32(L);
    luaopen_utf8(L);
    lua_settop(L, 0);
    for (const char* name : { "collectgarbage", "gcinfo", "getfenv", "setfenv", "newproxy", "loadstring" }) {
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
    remove_field(L, "math", "random");
    remove_field(L, "math", "randomseed");
    remove_field(L, "string", "pack");
    remove_field(L, "string", "packsize");
    remove_field(L, "string", "unpack");
    lua_callbacks(L)->interrupt = on_interrupt;
    return L;
}

static uint64_t fnv(uint64_t h, const void* data, size_t len)
{
    const uint8_t* p = (const uint8_t*) data;
    for (size_t i = 0; i < len; i++) {
        h = (h ^ p[i]) * 0x100000001b3ull;
    }
    return h;
}

/* Compiles and runs the chunk on a sandboxed thread of L; the bytecode's
 * hash in *bytecode_hash. Returns the thread (on L's stack) or NULL. */
static lua_State* load_script(lua_State* L, const char* path, const std::string& source, uint64_t* bytecode_hash)
{
    lua_CompileOptions opts = {};
    opts.optimizationLevel = 2;
    opts.debugLevel = 1;
    size_t size = 0;
    char* bytecode = luau_compile(source.data(), source.size(), &opts, &size);
    if (bytecode_hash != nullptr) {
        *bytecode_hash = fnv(0xcbf29ce484222325ull, bytecode, size);
        const char* dump = getenv("TGG_LUAU_DUMP");
        if (dump != nullptr) {
            FILE* f = fopen((std::string(dump) + ".bc").c_str(), "wb");
            if (f != nullptr) {
                fwrite(bytecode, 1, size, f);
                fclose(f);
            }
        }
    }
    luaL_sandbox(L);
    lua_State* T = lua_newthread(L);
    luaL_sandboxthread(T);
    /* Named by the file alone, after either separator (Windows paths have
     * backslashes): error messages are part of what a script sees, and the
     * name's length is in the memory count */
    const char* base = path;
    for (const char* c = path; *c != '\0'; c++) {
        if (*c == '/' || *c == '\\') {
            base = c + 1;
        }
    }
    std::string chunk = std::string("=") + base;
    const int rc = luau_load(T, chunk.c_str(), bytecode, size, 0);
    free(bytecode);
    if (rc != 0) {
        fprintf(stderr, "luau: %s\n", lua_tostring(T, -1));
        return nullptr;
    }
    return T;
}

static bool read_file(const char* path, std::string* out)
{
    FILE* f = fopen(path, "rb");
    if (f == nullptr) {
        return false;
    }
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) != 0) {
        out->append(buf, n);
    }
    fclose(f);
    return true;
}

/* ---- state, as bytes ----------------------------------------------------------
 * A value: 'F' false, 'T' true, 'N' a number (8 bytes, little-endian, NaN
 * one pattern, -0 as 0), 'S' a string (4-byte length, the bytes), '{' a table:
 * 4-byte count of its list part 1..n, those values, 4-byte count of the rest,
 * then each key and value with the keys sorted (numbers, then strings, then
 * booleans). The same bytes on every machine for the same table. */

enum { BLOCK_MAX = 64 * 1024, BLOCK_HEAD = 9 };
static uint8_t g_block[BLOCK_HEAD + BLOCK_MAX]; /* "TGGL", u32 length, the fault flag */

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
    int kind; /* 0 number, 1 string, 2 boolean */
    double n;
    std::string s;
    bool b;
};

static bool key_less(const Key& a, const Key& b)
{
    if (a.kind != b.kind) {
        return a.kind < b.kind;
    }
    switch (a.kind) {
    case 0:
        return a.n < b.n;
    case 1:
        return a.s < b.s;
    default:
        return a.b < b.b;
    }
}

static void write_value(lua_State* L, int idx, Writer* w);

static void push_key(lua_State* L, const Key& k)
{
    switch (k.kind) {
    case 0:
        lua_pushnumber(L, k.n);
        break;
    case 1:
        lua_pushlstring(L, k.s.data(), k.s.size());
        break;
    default:
        lua_pushboolean(L, k.b);
        break;
    }
}

static void write_table(lua_State* L, int idx, Writer* w)
{
    const void* t = lua_topointer(L, idx);
    if (std::find(w->seen.begin(), w->seen.end(), t) != w->seen.end()) {
        w->error = "a table is in state twice";
        return;
    }
    w->seen.push_back(t);
    w->byte('{');
    int n = 0;
    while (lua_rawgeti(L, idx, n + 1) != LUA_TNIL) {
        lua_pop(L, 1);
        n++;
    }
    lua_pop(L, 1);
    w->u32((uint32_t) n);
    for (int i = 1; i <= n; i++) {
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
        default:
            w->error = "state's keys are strings, numbers or booleans";
            break;
        }
        keys.push_back(std::move(k));
    }
    std::sort(keys.begin(), keys.end(), key_less);
    w->u32((uint32_t) keys.size());
    for (const Key& k : keys) {
        push_key(L, k);
        write_value(L, lua_gettop(L), w);
        lua_rawget(L, idx);
        write_value(L, lua_gettop(L), w);
        lua_pop(L, 1);
    }
}

static void write_value(lua_State* L, int idx, Writer* w)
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
    case LUA_TTABLE:
        write_table(L, idx, w);
        break;
    default:
        w->error = "state holds numbers, booleans, strings and tables of those";
        break;
    }
}

/* The live state into p; its length, or 0 with *error set */
static size_t serialize(uint8_t* p, size_t cap, const char** error)
{
    lua_State* L = g_sim.L;
    Writer w = { p, 0, cap, {}, nullptr };
    lua_getref(L, g_sim.state_ref);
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
    size_t at, len;
    uint32_t u32()
    {
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            v |= (uint32_t) p[at++] << (8 * i);
        }
        return v;
    }
};

static void read_value(lua_State* L, Reader* r);

static void read_table_into(lua_State* L, int idx, Reader* r)
{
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

static void read_value(lua_State* L, Reader* r)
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
    default: /* '{' */
        lua_createtable(L, 0, 0);
        read_table_into(L, lua_gettop(L), r);
        break;
    }
}

static uint32_t block_len(void)
{
    uint32_t len;
    memcpy(&len, g_block + 4, 4);
    return len;
}

static void fault(const char* what, const char* why)
{
    if (!g_sim.faulted) {
        printf("luau: the script faulted in %s: %s; it's off for the rest of the run\n", what, why);
    }
    g_sim.faulted = true;
}

static void flush_block(void)
{
    const char* error = nullptr;
    uint32_t len = 0;
    if (!g_sim.faulted) {
        len = (uint32_t) serialize(g_block + BLOCK_HEAD, BLOCK_MAX, &error);
        if (error != nullptr) {
            fault("writing state", error);
        }
    }
    memcpy(g_block + 4, &len, 4);
    g_block[8] = g_sim.faulted;
}

void host_luau_flush(void)
{
    if (!g_on) {
        return;
    }
    const Clock::time_point t = Clock::now();
    flush_block();
    g_save.add(ns_since(t));
}

static uint8_t g_scratch[BLOCK_MAX];

/* state from the block: always rebuilt, into the same top table (the script
 * holds it) emptied to a new table's sizes, so its layout, and the order pairs
 * walks it in, depends only on the bytes */
static void rebuild(void)
{
    lua_State* L = g_sim.L;
    lua_getref(L, g_sim.state_ref);
    const int idx = lua_gettop(L);
    lua_tggresettable(L, idx);
    Reader r = { g_block + BLOCK_HEAD, 0, block_len() };
    r.at = 1; /* the top table's '{' */
    read_table_into(L, idx, &r);
    lua_pop(L, 1);
}

void host_luau_restored(void)
{
    /* TGG_LUAU_SKIP_RESTORE=1: a negative control, the script's state is
     * never rolled back, so the rollback test must find it */
    static const bool skip = getenv("TGG_LUAU_SKIP_RESTORE") != nullptr;
    if (!g_on || skip) {
        return;
    }
    const Clock::time_point t = Clock::now();
    g_sim.faulted = g_block[8] != 0;
    if (!g_sim.faulted) {
        rebuild();
    }
    g_restore_rebuilt.add(ns_since(t));
}

const uint8_t* host_luau_block(size_t* len)
{
    if (!g_on) {
        *len = 0;
        return nullptr;
    }
    const Clock::time_point t = Clock::now();
    flush_block();
    g_checksum.add(ns_since(t));
    *len = BLOCK_HEAD + block_len();
    return g_block;
}

/* ---- The script's API ---------------------------------------------------------- */

static int api_state(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    if (g_sim.state_ref != LUA_NOREF) {
        luaL_error(L, "tgg.state is called once, at the top of sim.luau");
    }
    g_sim.state_ref = lua_ref(L, 1);
    lua_settop(L, 1);
    return 1;
}

static int event_of(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    for (int e = 0; e < EV_COUNT; e++) {
        if (strcmp(name, k_event_names[e]) == 0) {
            return e;
        }
    }
    luaL_error(L, "no event %s in the spike", name);
    return -1;
}

static int api_on(lua_State* L)
{
    const int e = event_of(L);
    g_sim.on[e].push_back(lua_ref(L, 2));
    return 0;
}

static int api_change(lua_State* L)
{
    const int e = event_of(L);
    if (e == EV_TICK) {
        luaL_error(L, "tick has nothing to change");
    }
    g_sim.change[e].push_back(lua_ref(L, 2));
    return 0;
}

static int api_f32(lua_State* L)
{
    lua_pushnumber(L, (double) (float) luaL_checknumber(L, 1));
    return 1;
}

static int api_log(lua_State* L)
{
    if (!tgg_resim()) {
        printf("luau: %s\n", luaL_checkstring(L, 1));
    }
    return 0;
}

static int32_t check_fighter(lua_State* L)
{
    const double f = luaL_checknumber(L, 1);
    if (!(f >= 0 && f < 8 && std::floor(f) == f)) {
        luaL_error(L, "not a fighter");
    }
    return (int32_t) f;
}

static int read_action(lua_State* L) { lua_pushnumber(L, tgg_fighter_action(check_fighter(L))); return 1; }
static int read_action_frame(lua_State* L) { lua_pushnumber(L, tgg_fighter_action_frame(check_fighter(L))); return 1; }
static int read_x(lua_State* L) { lua_pushnumber(L, tgg_fighter_x(check_fighter(L))); return 1; }
static int read_y(lua_State* L) { lua_pushnumber(L, tgg_fighter_y(check_fighter(L))); return 1; }
static int read_percent(lua_State* L) { lua_pushnumber(L, tgg_fighter_percent(check_fighter(L))); return 1; }
static int read_grounded(lua_State* L) { lua_pushboolean(L, tgg_fighter_grounded(check_fighter(L))); return 1; }

static void push_api(lua_State* L, bool game)
{
    lua_createtable(L, 0, 8);
    lua_pushcfunction(L, api_f32, "f32");
    lua_setfield(L, -2, "f32");
    if (game) {
        lua_pushcfunction(L, api_state, "state");
        lua_setfield(L, -2, "state");
        lua_pushcfunction(L, api_on, "on");
        lua_setfield(L, -2, "on");
        lua_pushcfunction(L, api_change, "change");
        lua_setfield(L, -2, "change");
        lua_pushcfunction(L, api_log, "log");
        lua_setfield(L, -2, "log");
        lua_createtable(L, 0, 6);
        static const luaL_Reg reads[] = {
            { "action", read_action }, { "action_frame", read_action_frame }, { "x", read_x },
            { "y", read_y },           { "percent", read_percent },           { "grounded", read_grounded },
            { nullptr, nullptr },
        };
        for (const luaL_Reg* r = reads; r->name != nullptr; r++) {
            lua_pushcfunction(L, r->func, r->name);
            lua_setfield(L, -2, r->name);
        }
        lua_setreadonly(L, -1, 1);
        lua_setfield(L, -2, "fighter");
    }
    lua_setreadonly(L, -1, 1);
    lua_setglobal(L, "tgg");
}

/* ---- Running handlers ---------------------------------------------------------- */

static Clock::time_point g_call_start;

static void frame_close(void)
{
    if (g_frame_open) {
        (tgg_resim() ? g_frame_resim : g_frame).add(g_frame_ns);
        g_worst_frame_sp = std::max(g_worst_frame_sp, g_frame_sp);
    }
    g_frame_ns = 0;
    g_frame_sp = 0;
    g_sim.frame_safepoints = 0;
    g_frame_open = true;
}

/* Calls the handler with nargs arguments on T's stack; false if it failed */
static bool call(int ref, int nargs, const char* event)
{
    lua_State* T = g_sim.T;
    lua_getref(T, ref);
    lua_insert(T, -1 - nargs);
    const uint64_t sp = g_sim.safepoints;
    const int rc = lua_pcall(T, nargs, 0, 0);
    g_frame_sp += g_sim.safepoints - sp;
    if (rc != 0) {
        fault(event, lua_tostring(T, -1));
        lua_pop(T, 1);
        return false;
    }
    return true;
}

static void on_tick(void)
{
    frame_close();
    if (g_sim.faulted) {
        return;
    }
    /* Every frame starts from state as its bytes would rebuild it: a table's
     * layout, and the order pairs walks it in, depends on its history, and a
     * restore can't give it back that history. So the frame a rollback re-runs
     * and the frame as first played start from the same tables, with
     * rollback on or off */
    const Clock::time_point c = Clock::now();
    flush_block();
    if (!g_sim.faulted) {
        rebuild();
    }
    g_canon.add(ns_since(c));
    const Clock::time_point t = Clock::now();
    for (int ref : g_sim.on[EV_TICK]) {
        if (!call(ref, 0, "tick")) {
            break;
        }
    }
    g_frame_ns += ns_since(t);
}

static bool set_float(lua_State* T, int idx, const char* field, float* out)
{
    lua_getfield(T, idx, field);
    const double d = lua_tonumber(T, -1);
    lua_pop(T, 1);
    if (!std::isfinite(d)) {
        fault("fighter_input", "wrote NaN or infinity to the game");
        return false;
    }
    *out = (float) d;
    return true;
}

static void fill_input(lua_State* T, int idx, const tgg_input* in)
{
    lua_pushnumber(T, in->stick_x);
    lua_setfield(T, idx, "stick_x");
    lua_pushnumber(T, in->stick_y);
    lua_setfield(T, idx, "stick_y");
    lua_pushnumber(T, in->cstick_x);
    lua_setfield(T, idx, "cstick_x");
    lua_pushnumber(T, in->cstick_y);
    lua_setfield(T, idx, "cstick_y");
}

static void on_input(int32_t fighter, tgg_input* input)
{
    if (g_sim.faulted) {
        return;
    }
    const Clock::time_point t = Clock::now();
    lua_State* T = g_sim.T;
    lua_getref(T, g_sim.input_ref);
    const int idx = lua_gettop(T);
    for (int pass = 0; pass < 2 && !g_sim.faulted; pass++) {
        for (int ref : pass == 0 ? g_sim.change[EV_INPUT] : g_sim.on[EV_INPUT]) {
            fill_input(T, idx, input);
            lua_pushnumber(T, fighter);
            lua_pushvalue(T, idx);
            if (!call(ref, 2, "fighter_input")) {
                break;
            }
            if (pass == 0) {
                tgg_input changed = *input;
                if (set_float(T, idx, "stick_x", &changed.stick_x) &&
                    set_float(T, idx, "stick_y", &changed.stick_y) &&
                    set_float(T, idx, "cstick_x", &changed.cstick_x) &&
                    set_float(T, idx, "cstick_y", &changed.cstick_y))
                {
                    *input = changed;
                }
            }
        }
    }
    lua_settop(T, idx - 1);
    g_frame_ns += ns_since(t);
}

static void on_damage(int32_t fighter, tgg_damage* dmg)
{
    if (g_sim.faulted) {
        return;
    }
    const Clock::time_point t = Clock::now();
    lua_State* T = g_sim.T;
    lua_getref(T, g_sim.damage_ref);
    const int idx = lua_gettop(T);
    for (int pass = 0; pass < 2 && !g_sim.faulted; pass++) {
        for (int ref : pass == 0 ? g_sim.change[EV_DAMAGE] : g_sim.on[EV_DAMAGE]) {
            lua_pushnumber(T, dmg->amount);
            lua_setfield(T, idx, "amount");
            lua_pushnumber(T, dmg->source);
            lua_setfield(T, idx, "source");
            lua_pushnumber(T, dmg->source_kind);
            lua_setfield(T, idx, "source_kind");
            lua_pushnumber(T, fighter);
            lua_pushvalue(T, idx);
            if (!call(ref, 2, "fighter_damage")) {
                break;
            }
            if (pass == 0) {
                float amount;
                if (set_float(T, idx, "amount", &amount)) {
                    dmg->amount = amount;
                }
            }
        }
    }
    lua_settop(T, idx - 1);
    g_frame_ns += ns_since(t);
}

void host_luau_stats(void)
{
    static bool printed;
    if (!g_on || !g_stats || printed) {
        return;
    }
    printed = true;
    const char* error = nullptr;
    const size_t bytes = g_sim.faulted ? 0 : serialize(g_scratch, sizeof g_scratch, &error);
    printf("luau: stats: %s, state %zu bytes, memory %zu bytes now, %zu peak, %zu allocations, "
           "%llu safepoints, worst frame %llu safepoints\n",
           g_sim.faulted ? "FAULTED" : "ran", bytes, g_sim.mem.now, g_sim.mem.peak, g_sim.mem.allocs,
           (unsigned long long) g_sim.safepoints, (unsigned long long) g_worst_frame_sp);
    g_frame.print("logic frame");
    g_frame_resim.print("re-run frame");
    g_save.print("save (write state)");
    g_checksum.print("checksum (write)");
    g_restore_rebuilt.print("restore (rebuild)");
    g_canon.print("frame start (write+rebuild)");
    fflush(stdout);
}

void host_luau_init(void)
{
    const char* path = getenv("TGG_LUAU_SIM");
    if (path == nullptr || *path == 0) {
        return;
    }
    std::string source;
    if (!read_file(path, &source)) {
        fprintf(stderr, "luau: can't read %s\n", path);
        exit(2);
    }
    g_stats = getenv("TGG_SCRIPT_STATS") != nullptr;
    const char* cap = getenv("TGG_LUAU_CAP");
    g_sim.cap = cap != nullptr ? strtoull(cap, nullptr, 10) : 0;
    lua_State* L = new_sim_state(&g_sim.mem);
    g_sim.L = L;
    push_api(L, true);
    const char* arg = getenv("TGG_LUAU_ARG");
    lua_pushstring(L, arg != nullptr ? arg : "");
    lua_setglobal(L, "ARG");
    lua_createtable(L, 0, 4);
    g_sim.input_ref = lua_ref(L, -1);
    lua_createtable(L, 0, 3);
    g_sim.damage_ref = lua_ref(L, -1);
    lua_settop(L, 0);
    uint64_t bytecode_hash = 0;
    lua_State* T = load_script(L, path, source, &bytecode_hash);
    if (T == nullptr) {
        exit(2);
    }
    g_sim.T = T;
    lua_ref(L, -1); /* keep the thread */
    if (lua_pcall(T, 0, 0, 0) != 0) {
        fprintf(stderr, "luau: %s\n", lua_tostring(T, -1));
        exit(2);
    }
    if (g_sim.state_ref == LUA_NOREF) {
        lua_createtable(L, 0, 0);
        g_sim.state_ref = lua_ref(L, -1);
        lua_pop(L, 1);
    }
    memcpy(g_block, "TGGL", 4);
    host_state_add_extra(g_block, sizeof g_block);
    tgg_event_subscribe(tgg_event_id("tick"), (const void*) on_tick, -2);
    tgg_event_subscribe(tgg_event_id("fighter_input"), (const void*) on_input, -2);
    tgg_event_subscribe(tgg_event_id("fighter_damage"), (const void*) on_damage, -2);
    g_on = true;
    printf("luau: %s loaded (bytecode %016llx, %zu bytes of memory)\n", path,
           (unsigned long long) bytecode_hash, g_sim.mem.now);
    if (g_stats) {
        atexit(host_luau_stats);
    }
}

/* ---- The battery: one hash of everything a script can see --------------------- */

static uint64_t g_values = 0xcbf29ce484222325ull, g_emits;
/* TGG_LUAU_DUMP=<file>: the emitted values as text lines (the battery's source
 * line, then the value), and the bytecode in <file>.bc, to find where two
 * platforms part. The values go in chunks of 4096 emit calls, each hashed:
 * TGG_LUAU_CHUNKS_OUT=<file> writes the hashes, and with
 * TGG_LUAU_CHUNKS=<file> (another platform's) only the chunks whose hash
 * differs are written, the first 8 */
static FILE* g_dump;
static std::string g_chunk;
static unsigned g_chunk_calls, g_chunk_no, g_chunks_written;
static std::vector<uint64_t> g_chunks_expected;
static FILE* g_chunks_out;

static void chunk_printf(const char* fmt, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n > 0) {
        g_chunk.append(buf, (size_t) n < sizeof buf ? (size_t) n : sizeof buf - 1);
    }
}

static void dump_value(lua_State* L, int i, int line)
{
    switch (lua_type(L, i)) {
    case LUA_TNUMBER: {
        double d = lua_tonumber(L, i);
        uint64_t bits;
        memcpy(&bits, &d, 8);
        if (d != d) {
            chunk_printf("%d n 7ff8000000000000 nan\n", line);
        } else {
            chunk_printf("%d n %016llx %.17g\n", line, (unsigned long long) bits, d);
        }
        break;
    }
    case LUA_TSTRING: {
        size_t len;
        const char* s = lua_tolstring(L, i, &len);
        chunk_printf("%d s ", line);
        for (size_t k = 0; k < len; k++) {
            const unsigned char c = (unsigned char) s[k];
            if (c >= 33 && c < 127 && c != '\\') {
                g_chunk.push_back((char) c);
            } else {
                chunk_printf("\\x%02x", c);
            }
        }
        g_chunk.push_back('\n');
        break;
    }
    case LUA_TBOOLEAN:
        chunk_printf("%d b %d\n", line, lua_toboolean(L, i));
        break;
    default:
        chunk_printf("%d %s\n", line, lua_typename(L, lua_type(L, i)));
        break;
    }
}

static void chunk_end(void)
{
    if (g_chunk_calls == 0) {
        return;
    }
    /* values only: safepoints are counted by line at the end */
    const uint64_t h = fnv(0xcbf29ce484222325ull, g_chunk.data(), g_chunk.size());
    if (g_chunks_out != nullptr) {
        fprintf(g_chunks_out, "%016llx\n", (unsigned long long) h);
    }
    bool write = g_chunks_expected.empty();
    if (!write && g_chunks_written < 8 && (g_chunk_no >= g_chunks_expected.size() || g_chunks_expected[g_chunk_no] != h)) {
        write = true;
        g_chunks_written++;
    }
    if (write && g_dump != nullptr) {
        fprintf(g_dump, "chunk %u\n", g_chunk_no);
        fwrite(g_chunk.data(), 1, g_chunk.size(), g_dump);
    }
    g_chunk.clear();
    g_chunk_calls = 0;
    g_chunk_no++;
}

static int battery_emit(lua_State* L)
{
    const int n = lua_gettop(L);
    int line = 0;
    if (g_dump != nullptr) {
        lua_Debug ar = {};
        /* emit is called from the battery, or from its try() */
        if (lua_getinfo(L, 1, "l", &ar)) {
            line = ar.currentline;
        }
    }
    for (int i = 1; i <= n; i++) {
        if (g_dump != nullptr) {
            dump_value(L, i, line);
        }
        const int type = lua_type(L, i);
        g_values = fnv(g_values, &type, 1);
        switch (type) {
        case LUA_TNUMBER: {
            /* NaN's sign isn't something a script can see (printing, packing
             * and conversions don't show it), so it isn't hashed */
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
            const char* s = lua_tolstring(L, i, &len);
            g_values = fnv(g_values, s, len);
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
    if (g_dump != nullptr && ++g_chunk_calls == 4096) {
        chunk_end();
    }
    return 0;
}

/* Prints a line of text the battery wants to show, as is */
static int battery_say(lua_State* L)
{
    printf("luau-battery: %s (%llu safepoints, %zu bytes, values %016llx)\n", luaL_checkstring(L, 1), (unsigned long long) g_sim.safepoints, g_sim.mem.now, (unsigned long long) g_values);
    return 0;
}

static int run_battery(const char* path, const char* expect)
{
    std::string source;
    if (!read_file(path, &source)) {
        fprintf(stderr, "luau-battery: can't read %s\n", path);
        return 2;
    }
    Mem mem;
    mem.cap = 256u << 20;
    g_sim.mem = mem;
    lua_State* L = new_sim_state(&g_sim.mem);
    push_api(L, false);
    lua_pushcfunction(L, battery_emit, "emit");
    lua_setglobal(L, "emit");
    lua_pushcfunction(L, battery_say, "say");
    lua_setglobal(L, "say");
    const char* rounds = getenv("TGG_LUAU_ARG");
    lua_pushstring(L, rounds != nullptr ? rounds : "");
    lua_setglobal(L, "ARG");
    const char* dump = getenv("TGG_LUAU_DUMP");
    if (dump != nullptr) {
        g_dump = fopen(dump, "wb");
        const char* chunks = getenv("TGG_LUAU_CHUNKS");
        FILE* f = chunks != nullptr ? fopen(chunks, "rb") : nullptr;
        unsigned long long h;
        while (f != nullptr && fscanf(f, "%llx", &h) == 1) {
            g_chunks_expected.push_back(h);
        }
        if (f != nullptr) {
            fclose(f);
        }
        const char* out = getenv("TGG_LUAU_CHUNKS_OUT");
        g_chunks_out = out != nullptr ? fopen(out, "wb") : nullptr;
        g_line_safepoints = new std::vector<uint64_t>();
    }
    uint64_t bytecode_hash = 0;
    const Clock::time_point t = Clock::now();
    lua_State* T = load_script(L, path, source, &bytecode_hash);
    if (T == nullptr) {
        return 2;
    }
    if (lua_pcall(T, 0, 0, 0) != 0) {
        fprintf(stderr, "luau-battery: %s\n", lua_tostring(T, -1));
        return 2;
    }
    const uint64_t ns = ns_since(t);
    if (g_dump != nullptr) {
        chunk_end();
        for (size_t i = 0; i < g_line_safepoints->size(); i++) {
            if ((*g_line_safepoints)[i] != 0) {
                fprintf(g_dump, "line %zu safepoints %llu\n", i, (unsigned long long) (*g_line_safepoints)[i]);
            }
        }
        delete g_line_safepoints;
        g_line_safepoints = nullptr;
        fclose(g_dump);
        if (g_chunks_out != nullptr) {
            fclose(g_chunks_out);
            g_chunks_out = nullptr;
        }
        g_dump = nullptr;
    }
    /* Everything the port counts must match too: the budget is safepoints and the cap is bytes */
    const uint64_t counts[4] = { g_sim.safepoints, g_sim.mem.now, g_sim.mem.peak, g_sim.mem.allocs };
    const uint64_t total = fnv(fnv(g_values, &bytecode_hash, 8), counts, sizeof counts);
    char hash[17];
    snprintf(hash, sizeof hash, "%016llx", (unsigned long long) total);
    printf("luau-battery: values %016llx, bytecode %016llx, %llu emitted, %llu safepoints, "
           "memory %zu bytes now, %zu peak, %zu allocations, %.1f ms\n",
           (unsigned long long) g_values, (unsigned long long) bytecode_hash,
           (unsigned long long) g_emits, (unsigned long long) g_sim.safepoints, g_sim.mem.now,
           g_sim.mem.peak, g_sim.mem.allocs, ns / 1e6);
    printf("luau-battery: hash %s\n", hash);
    if (expect != nullptr && strcmp(expect, hash) != 0) {
        printf("luau-battery: FAILED, expected %s\n", expect);
        return 1;
    }
    return 0;
}

/* ---- UCF's stick math, the C against the script, on every stick value ----------
 * The C is tgg.ucf's (texturesgg/mods ucf/src/mod.c) as written there. The
 * floats are each raw stick value over 80, as the game's pads make them. */

/* The fused multiply-add the game's build makes (-mfma on x86-64, the
 * instruction on arm64), and the C library's, which a mod built without
 * -mfma calls */
static float exact_fmaf(float a, float b, float c)
{
    return __builtin_fmaf(a, b, c);
}
static float (*volatile libc_fmaf)(float, float, float) = fmaf;

static int c_rim_squared(float x, float y)
{
    const int rx = (int) exact_fmaf(fabsf(x), 80.0f, -0.0001f) + 2;
    const int ry = (int) exact_fmaf(fabsf(y), 80.0f, -0.0001f) + 2;
    return rx * rx + ry * ry;
}

static void c_snap_cardinal(int8_t raw_x, int8_t raw_y, float* x, float* y)
{
    const int snap = 6;
    if ((raw_x <= -80 || raw_x >= 80) && raw_y >= -snap && raw_y <= snap) {
        *x = raw_x < 0 ? -1.0f : 1.0f;
        *y = 0.0f;
    } else if ((raw_y <= -80 || raw_y >= 80) && raw_x >= -snap && raw_x <= snap) {
        *x = 0.0f;
        *y = raw_y < 0 ? -1.0f : 1.0f;
    }
}

static int run_ucf(const char* path)
{
    std::string source;
    if (!read_file(path, &source)) {
        fprintf(stderr, "luau-ucf: can't read %s\n", path);
        return 2;
    }
    lua_State* L = new_sim_state(&g_sim.mem);
    push_api(L, false);
    lua_State* T = load_script(L, path, source, nullptr);
    if (T == nullptr || lua_pcall(T, 0, 1, 0) != 0) {
        fprintf(stderr, "luau-ucf: %s\n", T != nullptr ? lua_tostring(T, -1) : "no script");
        return 2;
    }
    /* The script returns a table of functions */
    const int api = lua_gettop(T);
    const char* const names[] = { "rim_squared", "snap_cardinal", "flick", "sdi_squared", "compares" };
    int refs[5];
    for (int i = 0; i < 5; i++) {
        lua_getfield(T, api, names[i]);
        refs[i] = lua_ref(T, -1);
        lua_pop(T, 1);
    }
    /* sdi_min_stick_mag and x210 as the game's data has them (PlCo.dat) */
    const float sdi_min = 0.7f, tumble_x = 0.8f;
    uint64_t checks = 0, wrong = 0, libc_wrong = 0;
    const Clock::time_point t = Clock::now();
    auto report = [&](const char* what, int rx, int ry, double c, double luau) {
        if (wrong++ < 10) {
            printf("luau-ucf: %s differs at raw (%d, %d): C %.9g, Luau %.9g\n", what, rx, ry, c, luau);
        }
    };
    for (int rx = -128; rx < 128; rx++) {
        for (int ry = -128; ry < 128; ry++) {
            const float x = (float) rx / 80.0f, y = (float) ry / 80.0f;
            /* rim_squared */
            lua_getref(T, refs[0]);
            lua_pushnumber(T, x);
            lua_pushnumber(T, y);
            lua_call(T, 2, 1);
            int c = c_rim_squared(x, y);
            checks++;
            if (lua_tonumber(T, -1) != c) {
                report("rim_squared", rx, ry, c, lua_tonumber(T, -1));
            }
            lua_pop(T, 1);
            /* snap_cardinal */
            float sx = x, sy = y;
            c_snap_cardinal((int8_t) rx, (int8_t) ry, &sx, &sy);
            lua_getref(T, refs[1]);
            lua_pushnumber(T, rx);
            lua_pushnumber(T, ry);
            lua_pushnumber(T, x);
            lua_pushnumber(T, y);
            lua_call(T, 4, 2);
            checks++;
            if (lua_tonumber(T, -2) != sx || lua_tonumber(T, -1) != sy) {
                report("snap_cardinal", rx, ry, sx * 1000 + sy, lua_tonumber(T, -2) * 1000 + lua_tonumber(T, -1));
            }
            lua_pop(T, 2);
            /* flick: raw now rx, two frames ago ry */
            lua_getref(T, refs[2]);
            lua_pushnumber(T, rx);
            lua_pushnumber(T, ry);
            lua_call(T, 2, 1);
            const int d = rx - ry;
            checks++;
            if (lua_tonumber(T, -1) != d * d) {
                report("flick", rx, ry, d * d, lua_tonumber(T, -1));
            }
            lua_pop(T, 1);
            /* SDI's squared magnitude, fused as the C does it */
            const float yy = y * y;
            const float sq = exact_fmaf(x, x, yy);
            libc_wrong += libc_fmaf(x, x, yy) != sq;
            libc_wrong += libc_fmaf(fabsf(x), 80.0f, -0.0001f) != exact_fmaf(fabsf(x), 80.0f, -0.0001f);
            lua_getref(T, refs[3]);
            lua_pushnumber(T, x);
            lua_pushnumber(T, y);
            lua_call(T, 2, 1);
            checks++;
            if (lua_tonumber(T, -1) != sq) {
                report("sdi_squared", rx, ry, sq, lua_tonumber(T, -1));
            }
            lua_pop(T, 1);
            /* The comparisons against the game's float constants, as a bit mask */
            const int mask = (y <= -0.609375f) | (y > -0.59f) << 1 | (y <= -0.8f) << 2 |
                             (sdi_min * sdi_min <= sq) << 3 | (fabsf(x) < tumble_x) << 4 |
                             (x >= sdi_min) << 5 | (c_rim_squared(x, y) > 80 * 80) << 6;
            lua_getref(T, refs[4]);
            lua_pushnumber(T, x);
            lua_pushnumber(T, y);
            lua_pushnumber(T, sdi_min);
            lua_pushnumber(T, tumble_x);
            lua_call(T, 4, 1);
            checks++;
            if (lua_tonumber(T, -1) != mask) {
                report("compares", rx, ry, mask, lua_tonumber(T, -1));
            }
            lua_pop(T, 1);
        }
    }
    printf("luau-ucf: %llu checks over 65536 stick values, %llu differ, %.1f ms\n",
           (unsigned long long) checks, (unsigned long long) wrong, ns_since(t) / 1e6);
    printf("luau-ucf: this C library's fmaf differs from the fused instruction %llu times in 131072\n",
           (unsigned long long) libc_wrong);
    return wrong == 0 ? 0 : 1;
}

int host_luau_cli(int argc, char** argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--luau-battery") == 0 && i + 1 < argc) {
            const char* expect = (i + 3 < argc && strcmp(argv[i + 2], "--expect") == 0) ? argv[i + 3] : nullptr;
            return run_battery(argv[i + 1], expect);
        }
        if (strcmp(argv[i], "--luau-ucf") == 0 && i + 1 < argc) {
            return run_ucf(argv[i + 1]);
        }
    }
    return -1;
}
