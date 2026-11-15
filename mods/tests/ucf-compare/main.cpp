/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * ucf-compare [--legacy] <script folder>: the script UCF (texturesgg/mods ucf/)
 * against the C one (reference/ucf.c) on every raw stick value; with --legacy,
 * the script UCF for Slippi 3.16 and earlier (texturesgg/mods ucf-legacy/)
 * against reference/ucf-legacy.c, which has no fighter_input and records the
 * raw sticks in tick instead.
 *
 * Four passes each give the fighter every one of the 65,536 raw main-stick
 * values once, in a different order, and two more every two-frame flick (each
 * (dx, dy) once), with a C-stick, ages, platform, facing, Zelda's Farore's
 * Wind and the game's thresholds drawn from a fixed generator. Each frame runs
 * fighter_input, fighter_turn and the nine fighter_check kinds, each with the
 * game deciding yes and no, through both, from the same reads, and compares
 * what each left in the event's struct, bit for bit. The script runs in the
 * port's runtime with the port's event bridge and the generated bindings'
 * conversions. It prints how often the C changed the game's decision on each
 * path, since a path it never changes is one the comparison says nothing
 * about.
 */
#include "script.h"
#include "script_list.h"
#include "world.h"

#include "lua.h"
#include "lualib.h"

#include "tgg/action.h"
#include "tgg/gen/events.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

/* ---- The runtime's surroundings, as tgg-script has them -------------------- */

static std::vector<std::string> g_event_names;
static bool g_faulted;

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
    (void) id;
    (void) fn;
    (void) mod;
}
int tgg_event_mod(void)
{
    return 0;
}
void tgg_mods_log(const char* fmt, ...)
{
    char line[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    printf("%s\n", line);
    if (strstr(line, " faulted in ") != nullptr) {
        g_faulted = true;
    }
}
int tgg_resim(void)
{
    return 0;
}
int tgg_in_match(void)
{
    return 1;
}
const char* tgg_mods_script_content(int mod, const char* symbol, const void* desc)
{
    (void) mod;
    (void) symbol;
    (void) desc;
    return nullptr;
}
bool tgg_mods_script_setting(int mod, const char* key, int* kind, int* value, const char** text)
{
    (void) mod;
    (void) key;
    (void) kind;
    (void) value;
    (void) text;
    return false;
}
}

/* ---- The bindings UCF uses, as mods/api/gen.py writes them ------------------ */

#define READ_NUM(fn)                                                           \
    static int bind_##fn(lua_State* L)                                         \
    {                                                                          \
        const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);               \
        lua_pushnumber(L, (double) fn(a0));                                    \
        return 1;                                                              \
    }
#define READ_BOOL(fn)                                                          \
    static int bind_##fn(lua_State* L)                                         \
    {                                                                          \
        const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);               \
        lua_pushboolean(L, fn(a0) != 0);                                       \
        return 1;                                                              \
    }
#define PAD(fn)                                                                \
    static int bind_##fn(lua_State* L)                                         \
    {                                                                          \
        const int a0 = tgg_script_check_int(L, 1, "port");                     \
        lua_pushnumber(L, (double) fn(a0));                                    \
        return 1;                                                              \
    }
#define CONST(fn)                                                              \
    static int bind_##fn(lua_State* L)                                         \
    {                                                                          \
        lua_pushnumber(L, (double) fn());                                      \
        return 1;                                                              \
    }

READ_NUM(tgg_fighter_controller)
READ_BOOL(tgg_fighter_cpu)
READ_BOOL(tgg_fighter_follower)
READ_BOOL(tgg_fighter_on_platform)
READ_NUM(tgg_fighter_action)
READ_NUM(tgg_fighter_action_frame)
READ_NUM(tgg_fighter_facing)
READ_NUM(tgg_fighter_stick_x)
READ_NUM(tgg_fighter_stick_y)
READ_NUM(tgg_fighter_cstick_y)
READ_NUM(tgg_fighter_stick_prev_x)
READ_NUM(tgg_fighter_stick_prev_y)
READ_NUM(tgg_fighter_stick_x_age)
READ_NUM(tgg_fighter_stick_y_age)
READ_NUM(tgg_fighter_stick_x_age_kept)
READ_NUM(tgg_fighter_stick_y_age_kept)
PAD(tgg_pad_stick_x)
PAD(tgg_pad_stick_y)
PAD(tgg_pad_cstick_x)
PAD(tgg_pad_cstick_y)
CONST(tgg_pad_dash_threshold)
CONST(tgg_pad_spot_dodge_threshold)
CONST(tgg_pad_sdi_threshold)
CONST(tgg_pad_tumble_threshold)
CONST(tgg_pad_roll_frames)

static int bind_tgg_fighter_behaves_as(lua_State* L)
{
    const tgg_fighter a0 = tgg_script_check_handle(L, 1, 1);
    tgg_script_push_string(L, tgg_fighter_behaves_as(a0));
    return 1;
}

static int without_game(lua_State* L)
{
    luaL_error(L, "ucf-compare doesn't have this call");
    return 0;
}

static void bind_all(void)
{
    for (const tgg_script::Call& c : tgg_script::calls()) {
        tgg_script_bind(c.name, without_game);
    }
    tgg_script_bind("fighter.controller", bind_tgg_fighter_controller);
    tgg_script_bind("fighter.cpu", bind_tgg_fighter_cpu);
    tgg_script_bind("fighter.follower", bind_tgg_fighter_follower);
    tgg_script_bind("fighter.on_platform", bind_tgg_fighter_on_platform);
    tgg_script_bind("fighter.behaves_as", bind_tgg_fighter_behaves_as);
    tgg_script_bind("fighter.action", bind_tgg_fighter_action);
    tgg_script_bind("fighter.action_frame", bind_tgg_fighter_action_frame);
    tgg_script_bind("fighter.facing", bind_tgg_fighter_facing);
    tgg_script_bind("fighter.stick_x", bind_tgg_fighter_stick_x);
    tgg_script_bind("fighter.stick_y", bind_tgg_fighter_stick_y);
    tgg_script_bind("fighter.cstick_y", bind_tgg_fighter_cstick_y);
    tgg_script_bind("fighter.stick_prev_x", bind_tgg_fighter_stick_prev_x);
    tgg_script_bind("fighter.stick_prev_y", bind_tgg_fighter_stick_prev_y);
    tgg_script_bind("fighter.stick_x_age", bind_tgg_fighter_stick_x_age);
    tgg_script_bind("fighter.stick_y_age", bind_tgg_fighter_stick_y_age);
    tgg_script_bind("fighter.stick_x_age_kept", bind_tgg_fighter_stick_x_age_kept);
    tgg_script_bind("fighter.stick_y_age_kept", bind_tgg_fighter_stick_y_age_kept);
    tgg_script_bind("pad.stick_x", bind_tgg_pad_stick_x);
    tgg_script_bind("pad.stick_y", bind_tgg_pad_stick_y);
    tgg_script_bind("pad.cstick_x", bind_tgg_pad_cstick_x);
    tgg_script_bind("pad.cstick_y", bind_tgg_pad_cstick_y);
    tgg_script_bind("pad.dash_threshold", bind_tgg_pad_dash_threshold);
    tgg_script_bind("pad.spot_dodge_threshold", bind_tgg_pad_spot_dodge_threshold);
    tgg_script_bind("pad.sdi_threshold", bind_tgg_pad_sdi_threshold);
    tgg_script_bind("pad.tumble_threshold", bind_tgg_pad_tumble_threshold);
    tgg_script_bind("pad.roll_frames", bind_tgg_pad_roll_frames);
}

/* ---- The driver ------------------------------------------------------------ */

static uint32_t g_rng = 0x5eed1234u;
static uint32_t next(void)
{
    g_rng = g_rng * 1664525u + 1013904223u;
    return g_rng >> 8;
}
static int chance(int in)
{
    return next() % (uint32_t) in == 0;
}

/* A raw axis as the game's stick float: /80, within -1 to 1, and in odd
 * passes a dead zone of 22 */
static float to_float(int raw, int dead)
{
    if (dead && raw > -23 && raw < 23) {
        return 0.0f;
    }
    float v = (float) raw / 80.0f;
    return v < -1.0f ? -1.0f : v > 1.0f ? 1.0f : v;
}

static uint32_t bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static long g_compared, g_differ;
static void differ(const char* what, int pass, int frame)
{
    g_differ++;
    if (g_differ <= 10) {
        const world& w = g_world;
        printf("differ: %s, pass %d frame %d: pad %d,%d c %d,%d stick %a,%a prev %a,%a ages %d,%d kept %d,%d "
               "controller %d cpu %d follower %d platform %d %s action %d frame %g\n",
               what, pass, frame, w.pad_x, w.pad_y, w.pad_cx, w.pad_cy, w.stick_x, w.stick_y, w.stick_prev_x,
               w.stick_prev_y, w.stick_x_age, w.stick_y_age, w.stick_x_age_kept, w.stick_y_age_kept, w.controller,
               w.cpu, w.follower, w.on_platform, w.behaves_as, w.action, w.action_frame);
    }
}

static bool g_legacy;
static void (*s_tick)(void);
static void (*s_input)(tgg_fighter, tgg_input*);
static void (*c_turn_fn)(int32_t, void*) = ucf_c_turn;
static void (*c_check_fn)(int32_t, void*) = ucf_c_check;
static void (*s_turn)(tgg_fighter, tgg_turn*);
static void (*s_check)(tgg_fighter, tgg_check*);

/* How often the C changed what the game decided, per event and check kind:
 * a path the C never takes is one the comparison says nothing about */
static long g_changed_input, g_changed_turn, g_changed_check[TGG_CHECK_SPOT_DODGE_SHIELD + 1];

/* One frame: the raw main stick given, the rest of the reads drawn; the
 * controller port too unless `port` is 0 to 3 */
static void frame(int pass, int f, int raw_x, int raw_y, int port, int dead)
{
    const tgg_fighter fighter = 2;
    world& w = g_world;
    tgg_scripts_frame();
    w.pad_x = raw_x;
    w.pad_y = raw_y;
    w.pad_cx = chance(3) ? (int) (next() & 255) - 128 : (chance(2) ? 127 : 0);
    w.pad_cy = chance(3) ? (int) (next() & 255) - 128 : (chance(2) ? -128 : 0);
    w.stick_prev_x = w.stick_x;
    w.stick_prev_y = w.stick_y;
    w.controller = port >= 0 ? port : chance(16) ? -1 : (int) (next() & 3);
    w.cpu = chance(16);
    w.follower = chance(8);
    w.behaves_as = chance(4) ? "melee/zelda" : "melee/fox";
    w.action = chance(2) ? TGG_ACTION_FIGHTER_FIRST + 8 : (int) (next() % 400);
    w.action_frame = chance(2) ? 2.0f : (float) (next() % 4);
    w.facing = chance(2) ? 1.0f : -1.0f;
    w.stick_x_age = (int) (next() % 7);
    w.stick_y_age = (int) (next() % 7);
    w.stick_x_age_kept = (int) (next() % 4);
    w.stick_y_age_kept = (int) (next() % 4);
    w.on_platform = chance(2);

    const tgg_input in = {to_float(w.pad_x, dead), to_float(w.pad_y, dead), to_float(w.pad_cx, dead),
                          to_float(w.pad_cy, dead)};
    tgg_input c_in = in, s_in = in;
    if (g_legacy) {
        ucf_legacy_c_tick();
        s_tick();
    } else {
        ucf_c_input(fighter, &c_in);
        s_input(fighter, &s_in);
    }
    g_compared++;
    if (memcmp(&c_in, &in, sizeof in) != 0) {
        g_changed_input++;
    }
    if (bits(c_in.stick_x) != bits(s_in.stick_x) || bits(c_in.stick_y) != bits(s_in.stick_y) ||
        bits(c_in.cstick_x) != bits(s_in.cstick_x) || bits(c_in.cstick_y) != bits(s_in.cstick_y))
    {
        differ("fighter_input", pass, f);
    }
    w.stick_x = c_in.stick_x;
    w.stick_y = c_in.stick_y;
    w.cstick_y = c_in.cstick_y;

    tgg_turn c_turn = {0, 0}, s_turn_v = {0, 0};
    c_turn_fn(fighter, &c_turn);
    s_turn(fighter, &s_turn_v);
    g_compared++;
    g_changed_turn += c_turn.smash != 0;
    if ((c_turn.smash != 0) != (s_turn_v.smash != 0) || (c_turn.follower_too != 0) != (s_turn_v.follower_too != 0)) {
        differ("fighter_turn", pass, f);
    }

    for (int k = 0; k < 2 * (TGG_CHECK_SPOT_DODGE_SHIELD + 1); k++) {
        const int kind = k / 2, pass_in = k & 1;
        tgg_check c_check = {kind, pass_in}, s_check_v = {kind, pass_in};
        c_check_fn(fighter, &c_check);
        s_check(fighter, &s_check_v);
        g_compared++;
        g_changed_check[kind] += (c_check.pass != 0) != (pass_in != 0);
        if ((c_check.pass != 0) != (s_check_v.pass != 0)) {
            char what[64];
            snprintf(what, sizeof what, "fighter_check kind %d (in %d, C %d)", kind, pass_in, c_check.pass);
            differ(what, pass, f);
        }
    }
    tgg_scripts_flush();
}

static const float k_thresholds[4][4] = {
    /* dash, spot dodge, SDI, tumble */
    {0.8f, -0.7f, 0.7f, 0.7f},
    {0.75f, -0.6875f, 0.7f, 0.8f},
    {0.8f, -0.7f, 0.5625f, 0.7f},
    {0.9f, -0.5f, 0.7f, 0.65f},
};

static void set_thresholds(int set)
{
    g_world.dash_threshold = k_thresholds[set][0];
    g_world.spot_dodge_threshold = k_thresholds[set][1];
    g_world.sdi_threshold = k_thresholds[set][2];
    g_world.tumble_threshold = k_thresholds[set][3];
    g_world.roll_frames = 4;
}

int main(int argc, char** argv)
{
    g_legacy = argc >= 3 && strcmp(argv[1], "--legacy") == 0;
    if (argc < 2 + g_legacy) {
        fprintf(stderr, "usage: ucf-compare [--legacy] <script folder>\n");
        return 2;
    }
    if (g_legacy) {
        c_turn_fn = ucf_legacy_c_turn;
        c_check_fn = ucf_legacy_c_check;
    }
    bind_all();
    tgg_script_opened so;
    tgg_script_open(0, g_legacy ? "tgg.ucf-legacy" : "tgg.ucf", argv[1 + g_legacy], &so);
    char why[640];
    if (so.refused[0] != '\0' || !tgg_script_start(0, why, sizeof why)) {
        printf("ucf-compare: the script is refused: %s\n", so.refused[0] ? so.refused : why);
        return 1;
    }
    tgg_script_subscribe(0);
    s_input = (void (*)(tgg_fighter, tgg_input*)) tgg_script_event_fn("fighter_input");
    s_tick = (void (*)(void)) tgg_script_event_fn("tick");
    s_turn = (void (*)(tgg_fighter, tgg_turn*)) tgg_script_event_fn("fighter_turn");
    s_check = (void (*)(tgg_fighter, tgg_check*)) tgg_script_event_fn("fighter_check");
    if ((g_legacy ? s_tick == nullptr : s_input == nullptr) || s_turn == nullptr || s_check == nullptr) {
        printf("ucf-compare: no event bridge for UCF's events\n");
        return 1;
    }

    /* Passes 0 to 3: every raw stick value once each, in order, transposed,
     * and twice shuffled */
    std::vector<uint32_t> order(65536);
    for (int pass = 0; pass < 4 && !g_faulted; pass++) {
        for (uint32_t i = 0; i < 65536; i++) {
            order[i] = pass == 1 ? ((i & 255) << 8) | (i >> 8) : i;
        }
        if (pass >= 2) {
            for (uint32_t i = 65535; i > 0; i--) {
                const uint32_t j = next() % (i + 1);
                const uint32_t t = order[i];
                order[i] = order[j];
                order[j] = t;
            }
        }
        set_thresholds(pass);
        for (int f = 0; f < 65536 && !g_faulted; f++) {
            frame(pass, f, (int) (order[f] & 255) - 128, (int) (order[f] >> 8) - 128, -1, pass & 1);
        }
    }
    /* Passes 4 and 5: every two-frame flick, each (dx, dy) of -128 to 127 once:
     * a stick at one end, any frame, then moved by exactly that much, on one
     * port */
    for (int pass = 4; pass < 6 && !g_faulted; pass++) {
        set_thresholds(pass - 4);
        for (int g = 0; g < 65536 && !g_faulted; g++) {
            const int dx = (g & 255) - 128, dy = (g >> 8) - 128;
            const int bx = dx >= 0 ? -128 : 127, by = dy >= 0 ? -128 : 127;
            const int port = g & 3;
            frame(pass, 3 * g, bx, by, port, pass & 1);
            /* Half the time inside the SDI and tumble thresholds, the tests' "before" */
            const int mid = chance(2) ? 30 : 128;
            frame(pass, 3 * g + 1, (int) (next() % (2 * mid)) - mid, (int) (next() % (2 * mid)) - mid, port, pass & 1);
            frame(pass, 3 * g + 2, bx + dx, by + dy, port, pass & 1);
        }
    }
    if (g_faulted) {
        printf("ucf-compare: the script faulted\n");
        return 1;
    }
    printf("ucf-compare: the C changed fighter_input %ld times, fighter_turn %ld, and fighter_check", g_changed_input,
           g_changed_turn);
    for (int kind = 0; kind <= TGG_CHECK_SPOT_DODGE_SHIELD; kind++) {
        printf(" %d: %ld%s", kind, g_changed_check[kind], kind < TGG_CHECK_SPOT_DODGE_SHIELD ? "," : "\n");
    }
    printf("ucf-compare: %ld events compared, every raw stick value 4 times and every two-frame flick twice, %ld differ\n",
           g_compared, g_differ);
    return g_differ != 0;
}
