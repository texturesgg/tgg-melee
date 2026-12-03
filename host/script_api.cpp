/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The port's functions scripts get (mods/src/script.h): every call in the
 * script list (mods/src/script_list.inc) whose types are plain, generated
 * from curated.json with one way of checking arguments (script_bind.inc),
 * and below, by hand, the calls whose types aren't: a color is a table
 * {r, g, b, a}, a rectangle {x, y, w, h}, an image a value of its own.
 * A script is handed only those its files name.
 */
#include "lua.h"
#include "lualib.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "script.h"
#include "script_bind.inc"
#include "tgg_convert.h"
#include "tgg_mods.h"
/* The API's headers are C: C++ spells their _Static_assert static_assert */
#define _Static_assert static_assert
#include "tgg/content.h"
#include "tgg/control.h"
#include "tgg/draw.h"
#include "tgg/files.h"
#include "tgg/input.h"
#include "tgg/match.h"
#include "tgg/menu.h"
#include "tgg/screen.h"
#include "tgg/session.h"
#include "tgg/snapshot.h"
#undef _Static_assert

void host_script_api_init(void);
const char* host_match_problem(const tgg_match* match, int need_stage, char* buf, size_t cap);
void host_session_stop_mode(const char* name, const char* why);
int host_session_stopping(void);
const tgg_image* host_image_asset(int mod, const char* name);
int host_draw_shapes_left(void);
int host_files_hotload(const char* disc_path, const char* host_path,
                       int* looks_only, int* live_swapped,
                       char* why, size_t why_cap,
                       char* err, size_t err_cap);
int host_files_hotload_clear(const char* disc_path);
const char* host_content_resolve_file(const char* disc_path,
                                      char* id_out, size_t id_cap,
                                      int* costume_out);
}

namespace {

struct BudgetPause {
    lua_State* L;
    std::chrono::steady_clock::time_point start;
    explicit BudgetPause(lua_State* state) : L(state), start(std::chrono::steady_clock::now()) {}
    ~BudgetPause()
    {
        const auto dt = std::chrono::duration_cast<std::chrono::nanoseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();
        tgg_script_budget_extend(L, dt);
    }
};

/* A number field of the table at idx, `def` when it's absent (NAN: required) */
double field_number(lua_State* L, int idx, const char* what, const char* key, double def)
{
    lua_getfield(L, idx, key);
    double v = def;
    if (lua_isnumber(L, -1)) {
        v = lua_tonumber(L, -1);
    } else if (!lua_isnil(L, -1) || std::isnan(def)) {
        luaL_error(L, "argument #%d (%s) needs a number %s", idx, what, key);
    }
    lua_pop(L, 1);
    if (!std::isfinite(v)) {
        luaL_error(L, "argument #%d (%s) needs a finite %s", idx, what, key);
    }
    return v;
}

uint8_t channel(lua_State* L, int idx, const char* key, double def)
{
    const double v = std::round(field_number(L, idx, "color", key, def));
    return (uint8_t) (v < 0 ? 0 : v > 255 ? 255 : v);
}

/* {r, g, b, a}: 0 to 255 each, rounded and held to that; a is 255 when left out */
tgg_color check_color(lua_State* L, int idx)
{
    luaL_checktype(L, idx, LUA_TTABLE);
    return tgg_color{channel(L, idx, "r", NAN), channel(L, idx, "g", NAN), channel(L, idx, "b", NAN),
                     channel(L, idx, "a", 255)};
}

tgg_rect check_rect(lua_State* L, int idx)
{
    luaL_checktype(L, idx, LUA_TTABLE);
    return tgg_rect{(float) field_number(L, idx, "rect", "x", NAN), (float) field_number(L, idx, "rect", "y", NAN),
                    (float) field_number(L, idx, "rect", "w", NAN), (float) field_number(L, idx, "rect", "h", NAN)};
}

void push_rect(lua_State* L, tgg_rect r)
{
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, r.x);
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, r.y);
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, r.w);
    lua_setfield(L, -2, "w");
    lua_pushnumber(L, r.h);
    lua_setfield(L, -2, "h");
}

void push_image(lua_State* L, const tgg_image* image)
{
    if (image == nullptr) {
        lua_pushnil(L);
    } else {
        lua_pushlightuserdatatagged(L, (void*) image, TGG_SCRIPT_IMAGE);
    }
}

const tgg_image* check_image(lua_State* L, int idx)
{
    void* p = lua_tolightuserdatatagged(L, idx, TGG_SCRIPT_IMAGE);
    if (p == nullptr) {
        luaL_error(L, "argument #%d is an image", idx);
    }
    return (const tgg_image*) p;
}

int draw_bounds(lua_State* L)
{
    push_rect(L, tgg_draw_bounds());
    return 1;
}

/* A shape past the mod's TGG_DRAW_MAX_SHAPES this frame is an error at its line */
void shape_room(lua_State* L)
{
    if (host_draw_shapes_left() <= 0) {
        luaL_error(L, "tgg.draw: a mod draws %d shapes a frame at most (tgg.draw.MAX_SHAPES)",
                   TGG_DRAW_MAX_SHAPES);
    }
}

/* n floats from arguments first.. on */
void check_floats(lua_State* L, int first, const char* const* names, int n, float* out)
{
    for (int i = 0; i < n; i++) {
        out[i] = tgg_script_check_float(L, first + i, names[i]);
    }
}

/* A polygon's corners: a list of x, y numbers, 3 to TGG_DRAW_MAX_POINTS of
 * them, read without the table's metamethods. Returns how many corners. */
int check_points(lua_State* L, int idx, float* out)
{
    luaL_checktype(L, idx, LUA_TTABLE);
    const int n = lua_objlen(L, idx);
    if (n % 2 != 0 || n < 6 || n > 2 * TGG_DRAW_MAX_POINTS) {
        luaL_error(L, "argument #%d (points) needs x, y pairs for 3 to %d corners, not %d numbers",
                   idx, TGG_DRAW_MAX_POINTS, n);
    }
    for (int i = 0; i < n; i++) {
        lua_rawgeti(L, idx, i + 1);
        if (!lua_isnumber(L, -1)) {
            luaL_error(L, "argument #%d (points) needs numbers, and item %d isn't one", idx, i + 1);
        }
        const double v = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (!std::isfinite(v)) {
            luaL_error(L, "argument #%d (points) needs finite numbers, and item %d isn't", idx, i + 1);
        }
        out[i] = (float) v;
    }
    return n / 2;
}

int draw_rect(lua_State* L)
{
    const float x = tgg_script_check_float(L, 1, "x"), y = tgg_script_check_float(L, 2, "y");
    const float w = tgg_script_check_float(L, 3, "w"), h = tgg_script_check_float(L, 4, "h");
    const tgg_color color = check_color(L, 5);
    shape_room(L);
    tgg_draw_rect(x, y, w, h, color);
    return 0;
}

const char* const k_line[] = { "x0", "y0", "x1", "y1", "width" };
const char* const k_rect_outline[] = { "x", "y", "w", "h", "width" };
const char* const k_triangle[] = { "x0", "y0", "x1", "y1", "x2", "y2" };
const char* const k_circle[] = { "x", "y", "radius", "width" };


/* The shapes given as numbers then a color: tgg_draw_line and its kind */
template <int N, const char* const* Names, void (*Draw)(const float*, tgg_color)>
int draw_numbers(lua_State* L)
{
    float v[N];
    check_floats(L, 1, Names, N, v);
    const tgg_color color = check_color(L, N + 1);
    shape_room(L);
    Draw(v, color);
    return 0;
}

void line_(const float* v, tgg_color c) { tgg_draw_line(v[0], v[1], v[2], v[3], v[4], c); }
void world_line_(const float* v, tgg_color c) { tgg_draw_world_line(v[0], v[1], v[2], v[3], v[4], c); }
void world_box_(const float* v, tgg_color c) { tgg_draw_world_box(v[0], v[1], v[2], v[3], v[4], c); }
void rect_outline_(const float* v, tgg_color c) { tgg_draw_rect_outline(v[0], v[1], v[2], v[3], v[4], c); }
void triangle_(const float* v, tgg_color c) { tgg_draw_triangle(v[0], v[1], v[2], v[3], v[4], v[5], c); }
void circle_(const float* v, tgg_color c) { tgg_draw_circle(v[0], v[1], v[2], c); }
void circle_outline_(const float* v, tgg_color c) { tgg_draw_circle_outline(v[0], v[1], v[2], v[3], c); }

int draw_polygon(lua_State* L)
{
    float points[2 * TGG_DRAW_MAX_POINTS];
    const int n = check_points(L, 1, points);
    const tgg_color color = check_color(L, 2);
    shape_room(L);
    tgg_draw_polygon(points, n, color);
    return 0;
}

int draw_polygon_outline(lua_State* L)
{
    float points[2 * TGG_DRAW_MAX_POINTS];
    const int n = check_points(L, 1, points);
    const float width = tgg_script_check_float(L, 2, "width");
    const tgg_color color = check_color(L, 3);
    shape_room(L);
    tgg_draw_polygon_outline(points, n, width, color);
    return 0;
}

int draw_fighter_tint(lua_State* L)
{
    const tgg_fighter fighter = tgg_script_check_handle(L, 1, 1);
    const tgg_color color = check_color(L, 2);
    tgg_draw_fighter_tint(fighter, color);
    return 0;
}

int draw_text(lua_State* L)
{
    const float x = tgg_script_check_float(L, 1, "x"), y = tgg_script_check_float(L, 2, "y");
    const float size = tgg_script_check_float(L, 3, "size");
    const tgg_color color = check_color(L, 4);
    const int align = tgg_script_check_int(L, 5, "align");
    const char* text = tgg_script_check_string(L, 6, "text");
    lua_pushnumber(L, tgg_draw_text(x, y, size, color, align, text));
    return 1;
}

template <void (*fit)(char*, int, float, float, const char*)>
int text_fit(lua_State* L)
{
    const float size = tgg_script_check_float(L, 1, "size");
    const float width = tgg_script_check_float(L, 2, "width");
    const char* text = tgg_script_check_string(L, 3, "text");
    char out[1024];
    fit(out, (int) sizeof out, size, width, text);
    lua_pushstring(L, out);
    return 1;
}

int draw_clip(lua_State* L)
{
    if (lua_isnoneornil(L, 1)) {
        tgg_draw_clip(nullptr);
    } else {
        const tgg_rect r = check_rect(L, 1);
        tgg_draw_clip(&r);
    }
    return 0;
}

int image_stock_icon(lua_State* L)
{
    const char* character = tgg_script_check_string(L, 1, "character");
    const int costume = tgg_script_check_int(L, 2, "costume");
    const tgg_image* img = nullptr;
    {
        BudgetPause pause(L);
        img = tgg_image_stock_icon(character, costume);
    }
    push_image(L, img);
    return 1;
}

int image_stage(lua_State* L)
{
    const char* stage = tgg_script_check_string(L, 1, "stage");
    const tgg_image* img = nullptr;
    {
        BudgetPause pause(L);
        img = tgg_image_stage(stage);
    }
    push_image(L, img);
    return 1;
}

int image_stage_name(lua_State* L)
{
    const char* stage = tgg_script_check_string(L, 1, "stage");
    const tgg_image* img = nullptr;
    {
        BudgetPause pause(L);
        img = tgg_image_stage_name(stage);
    }
    push_image(L, img);
    return 1;
}

int draw_world_to_screen(lua_State* L)
{
    float sx, sy;
    const int in_view = tgg_draw_world_to_screen(tgg_script_check_float(L, 1, "x"),
                                                 tgg_script_check_float(L, 2, "y"), &sx, &sy);
    lua_pushnumber(L, sx);
    lua_pushnumber(L, sy);
    lua_pushboolean(L, in_view);
    return 3;
}

int image_asset(lua_State* L)
{
    const int mod = tgg_script_mod(L);
    const char* name = tgg_script_check_string(L, 1, "name");
    const tgg_image* img = nullptr;
    {
        BudgetPause pause(L);
        img = host_image_asset(mod, name);
    }
    push_image(L, img);
    return 1;
}

int image_size(lua_State* L)
{
    int w = 0, h = 0;
    tgg_image_size(check_image(L, 1), &w, &h);
    lua_pushinteger(L, w);
    lua_pushinteger(L, h);
    return 2;
}

int draw_image(lua_State* L)
{
    const tgg_image* image = check_image(L, 1);
    const float x = tgg_script_check_float(L, 2, "x"), y = tgg_script_check_float(L, 3, "y");
    const float w = tgg_script_check_float(L, 4, "w"), h = tgg_script_check_float(L, 5, "h");
    const tgg_color tint = lua_isnoneornil(L, 6) ? tgg_color{255, 255, 255, 255} : check_color(L, 6);
    tgg_draw_image(image, x, y, w, h, tint);
    return 0;
}

/* ---- Input ---------------------------------------------------------------------- */

int input_controller(lua_State* L)
{
    tgg_controller_state pad;
    if (!tgg_input_controller(tgg_script_check_int(L, 1, "port"), &pad)) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, 9);
    const std::pair<const char*, double> fields[] = {
        {"held", pad.held}, {"pressed", pad.pressed}, {"released", pad.released},
        {"stick_x", pad.stick_x}, {"stick_y", pad.stick_y}, {"cstick_x", pad.cstick_x},
        {"cstick_y", pad.cstick_y}, {"trigger_l", pad.trigger_l}, {"trigger_r", pad.trigger_r},
    };
    for (const auto& [name, v] : fields) {
        lua_pushnumber(L, v);
        lua_setfield(L, -2, name);
    }
    return 1;
}

int input_menu(lua_State* L)
{
    lua_pushnumber(L, tgg_menu_input());
    return 1;
}

/* ---- Screens and menu entries ------------------------------------------------------
 * What a script makes with tgg.screen.add and tgg.menu.add/change: the struct C would
 * declare, whose functions are trampolines to the script's, kept by the record's name
 * ("screen:drills.draw"). A reload's view makes them again: the same ones are updated,
 * and its functions replace the old.
 *
 * A screen sim.luau adds is shared: its enter, frame and leave are sim.luau's, run as
 * shared code, and view.luau adds the same id with its draw. A fault in them, or in
 * the match it started, ends the mode on every game. */

struct Content {
    int mod = -1;
    std::string symbol;
    tgg_screen screen = {};
    tgg_menu_entry entry = {};
    std::string title, label, description, after, submenu, picture, described;
    bool shared = false; /* a shared screen */
};

const int SLOTS = 64;
std::vector<std::unique_ptr<Content>> g_content;

/* A shared screen's code faulted (at `at`): the mode ends, on every game at once */
void stop_mode(const Content* c, const char* at)
{
    host_session_stop_mode(c->title.empty() ? tgg_mods_id(c->mod) : c->title.c_str(), at);
}

bool call(int slot, const char* fn, int kind = TGG_SCRIPT_ARG_NONE, int arg = 0, std::string* out = nullptr)
{
    Content* c = g_content[(size_t) slot].get();
    const std::string key = c->symbol + "." + fn;
    if (c->shared && strcmp(fn, "draw") != 0) {
        if (tgg_script_faulted_at(c->mod, false) != nullptr) {
            return false; /* it stopped already */
        }
        const bool ok = tgg_script_shared_call(c->mod, key.c_str(), kind, arg, nullptr, nullptr);
        if (const char* at = !ok ? tgg_script_faulted_at(c->mod, false) : nullptr) {
            stop_mode(c, at);
        }
        return ok;
    }
    char buf[512];
    const bool ok = tgg_script_view_call(c->mod, key.c_str(), kind, arg, nullptr, out != nullptr ? buf : nullptr,
                                         sizeof buf);
    if (ok && out != nullptr) {
        *out = buf;
    }
    return ok;
}

template <int N> void enter_n(int from_match)
{
    const Content* c = g_content[N].get();
    if (c->shared && host_session_stopping()) {
        return; /* the mode stopped while it was away */
    }
    if (c->shared && !from_match) {
        tgg_script_unfault(c->mod); /* opened again: it starts clean */
    } else if (const char* at = c->shared ? tgg_script_faulted_at(c->mod, true) : nullptr) {
        stop_mode(c, at); /* back from a match it faulted in */
        return;
    }
    call(N, "enter", TGG_SCRIPT_ARG_BOOL, from_match != 0);
}
template <int N> void frame_n(void) { call(N, "frame"); }
template <int N> void draw_n(void) { call(N, "draw"); }
template <int N> void leave_n(void) { call(N, "leave"); }
template <int N> void action_n(void) { call(N, "action"); }
template <int N> const char* describe_n(void)
{
    Content* c = g_content[N].get();
    if (!call(N, "describe", TGG_SCRIPT_ARG_NONE, 0, &c->described)) {
        c->described = c->description;
    }
    return c->described.c_str();
}

struct Trampolines {
    void (*enter)(int);
    void (*frame)(void);
    void (*draw)(void);
    void (*leave)(void);
    void (*action)(void);
    const char* (*describe)(void);
};

template <int... N> constexpr std::array<Trampolines, sizeof...(N)> trampolines(std::integer_sequence<int, N...>)
{
    return {Trampolines{enter_n<N>, frame_n<N>, draw_n<N>, leave_n<N>, action_n<N>, describe_n<N>}...};
}
const auto g_tramp = trampolines(std::make_integer_sequence<int, SLOTS>());

/* The field `name` of the table at idx: a string, or nullptr when absent */
const char* opt_string(lua_State* L, int idx, const char* name, std::string* out)
{
    lua_getfield(L, idx, name);
    const char* v = nullptr;
    if (!lua_isnil(L, -1)) {
        v = lua_tostring(L, -1);
        if (v == nullptr || lua_type(L, -1) != LUA_TSTRING) {
            luaL_error(L, "%s is a string", name);
        }
        *out = v;
    }
    lua_pop(L, 1);
    return v != nullptr ? out->c_str() : nullptr;
}

/* Keeps the function `name` of the table at idx for the record; whether there is one */
bool opt_function(lua_State* L, int idx, const Content* c, const char* name)
{
    lua_getfield(L, idx, name);
    const bool fn = lua_isfunction(L, -1);
    if (!fn && !lua_isnil(L, -1)) {
        luaL_error(L, "%s is a function", name);
    }
    if (fn) {
        tgg_script_keep(L, (c->symbol + "." + name).c_str(), lua_gettop(L));
    }
    lua_pop(L, 1);
    return fn;
}

/* The record `symbol` of the running script's mod: the one a reload makes again, or a new one */
Content* content(lua_State* L, const char* what, const std::string& symbol)
{
    if (!tgg_script_loading(L)) {
        luaL_error(L, "tgg.%s is called while the file loads", what);
    }
    const int mod = tgg_script_mod(L);
    for (size_t i = 0; i < g_content.size(); i++) {
        if (g_content[i]->mod == mod && g_content[i]->symbol == symbol) {
            return g_content[i].get();
        }
    }
    if (g_content.size() == SLOTS) {
        luaL_error(L, "the script mods have made %d screens and menu entries, which is all there can be", SLOTS);
    }
    auto c = std::make_unique<Content>();
    c->mod = mod;
    c->symbol = symbol;
    g_content.push_back(std::move(c));
    return g_content.back().get();
}

/* A new record goes to the loader to check, as a C mod's is */
void declare(lua_State* L, Content* c, const void* desc)
{
    if (c == nullptr || c->symbol.empty()) {
        return;
    }
    static std::vector<const Content*> declared;
    for (const Content* d : declared) {
        if (d == c) {
            return; /* made again by a reload */
        }
    }
    const char* why = tgg_mods_script_content(c->mod, c->symbol.c_str(), desc);
    if (why != nullptr) {
        g_content.pop_back();
        luaL_error(L, "%s", why);
    }
    declared.push_back(c);
}

int slot_of(const Content* c)
{
    for (size_t i = 0; i < g_content.size(); i++) {
        if (g_content[i].get() == c) {
            return (int) i;
        }
    }
    return -1;
}

int screen_add(lua_State* L)
{
    const char* id = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    Content* c = content(L, "screen.add", std::string("screen:") + id);
    const Trampolines& t = g_tramp[(size_t) slot_of(c)];
    tgg_screen& s = c->screen;
    if (tgg_script_is_sim(L)) {
        /* Shared: its code is sim.luau's, and every game runs it */
        c->shared = true;
        s.shared = 1;
        s.title = opt_string(L, 2, "title", &c->title);
        opt_function(L, 2, c, "enter");
        opt_function(L, 2, c, "frame");
        opt_function(L, 2, c, "leave");
        lua_getfield(L, 2, "draw");
        if (!lua_isnil(L, -1)) {
            luaL_error(L, "a shared screen's draw is in view.luau");
        }
        lua_pop(L, 1);
        s.enter = t.enter;
        s.frame = t.frame;
        s.leave = t.leave;
        declare(L, c, &s);
        lua_pushlightuserdatatagged(L, &s, TGG_SCRIPT_SCREEN);
        return 1;
    }
    if (c->shared) {
        /* sim.luau's shared screen: the view draws it */
        for (const char* fn : {"title", "enter", "frame", "leave"}) {
            lua_getfield(L, 2, fn);
            if (!lua_isnil(L, -1)) {
                luaL_error(L, "%s is a shared screen: its %s is in sim.luau", id, fn);
            }
            lua_pop(L, 1);
        }
        s.draw = opt_function(L, 2, c, "draw") ? t.draw : nullptr;
        lua_pushlightuserdatatagged(L, &s, TGG_SCRIPT_SCREEN);
        return 1;
    }
    s.title = opt_string(L, 2, "title", &c->title);
    s.enter = opt_function(L, 2, c, "enter") ? t.enter : nullptr;
    s.frame = opt_function(L, 2, c, "frame") ? t.frame : nullptr;
    s.draw = opt_function(L, 2, c, "draw") ? t.draw : nullptr;
    s.leave = opt_function(L, 2, c, "leave") ? t.leave : nullptr;
    declare(L, c, &s);
    lua_pushlightuserdatatagged(L, &s, TGG_SCRIPT_SCREEN);
    return 1;
}

int menu_entry(lua_State* L, const char* what, const char* prefix)
{
    const char* id = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    if (!tgg_script_loading(L)) {
        luaL_error(L, "tgg.%s is called while the file loads", what);
    }
    /* Validate all fields into temporaries before mutating a live entry on reload */
    std::string label, description, after, submenu, picture;
    const bool has_label = opt_string(L, 2, "label", &label) != nullptr;
    const bool has_description = opt_string(L, 2, "description", &description) != nullptr;
    const bool has_after = opt_string(L, 2, "after", &after) != nullptr;
    const bool has_submenu = opt_string(L, 2, "submenu", &submenu) != nullptr;
    const bool has_picture = opt_string(L, 2, "picture", &picture) != nullptr;
    tgg_menu_entry tmp = {};
    lua_getfield(L, 2, "hidden");
    tmp.hidden = lua_toboolean(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, 2, "screen");
    if (!lua_isnil(L, -1)) {
        tmp.screen = (const tgg_screen*) lua_tolightuserdatatagged(L, -1, TGG_SCRIPT_SCREEN);
        if (tmp.screen == nullptr) {
            luaL_error(L, "screen is a screen from tgg.screen.add");
        }
    }
    lua_pop(L, 1);
    lua_getfield(L, 2, "action");
    const int action_idx = lua_gettop(L);
    const bool has_action = lua_isfunction(L, action_idx);
    if (!has_action && !lua_isnil(L, action_idx)) {
        luaL_error(L, "action is a function");
    }
    lua_getfield(L, 2, "describe");
    const int describe_idx = lua_gettop(L);
    const bool has_describe = lua_isfunction(L, describe_idx);
    if (!has_describe && !lua_isnil(L, describe_idx)) {
        luaL_error(L, "describe is a function");
    }
    lua_getfield(L, 2, "leave");
    const int leave_idx = lua_gettop(L);
    const bool has_leave = lua_isfunction(L, leave_idx);
    if (!has_leave && !lua_isnil(L, leave_idx)) {
        luaL_error(L, "leave is a function");
    }
    Content* c = content(L, what, std::string(prefix) + id);
    const Trampolines& t = g_tramp[(size_t) slot_of(c)];
    if (has_action) {
        tgg_script_keep(L, (c->symbol + ".action").c_str(), action_idx);
    }
    if (has_describe) {
        tgg_script_keep(L, (c->symbol + ".describe").c_str(), describe_idx);
    }
    if (has_leave) {
        tgg_script_keep(L, (c->symbol + ".leave").c_str(), leave_idx);
    }
    lua_pop(L, 3);
    c->label = std::move(label);
    c->description = std::move(description);
    c->after = std::move(after);
    c->submenu = std::move(submenu);
    c->picture = std::move(picture);
    tmp.label = has_label ? c->label.c_str() : nullptr;
    tmp.description = has_description ? c->description.c_str() : nullptr;
    tmp.after = has_after ? c->after.c_str() : nullptr;
    tmp.submenu = has_submenu ? c->submenu.c_str() : nullptr;
    tmp.picture = has_picture ? c->picture.c_str() : nullptr;
    tmp.shared = tmp.screen != nullptr && tmp.screen->shared; /* online, the host opens it on every game */
    tmp.action = has_action ? t.action : nullptr;
    tmp.describe = has_describe ? t.describe : nullptr;
    tmp.leave = has_leave ? t.leave : nullptr;
    c->entry = tmp;
    declare(L, c, &c->entry);
    return 0;
}

int menu_add(lua_State* L)
{
    return menu_entry(L, "menu.add", "menu-add:");
}

int menu_change(lua_State* L)
{
    return menu_entry(L, "menu.change", "menu-change:");
}

int screen_open(lua_State* L)
{
    const void* s = lua_tolightuserdatatagged(L, 1, TGG_SCRIPT_SCREEN);
    if (s == nullptr) {
        luaL_error(L, "argument #1 is a screen from tgg.screen.add");
    }
    lua_pushboolean(L, tgg_screen_open((const tgg_screen*) s) == 0);
    return 1;
}

/* The keyboard is one at a time: its done goes to the script that opened it */
int g_keyboard_mod = -1;

void keyboard_done(const char* text)
{
    tgg_script_view_call(g_keyboard_mod, "keyboard.done", TGG_SCRIPT_ARG_STRING, 0, text, nullptr, 0);
}

int menu_keyboard(lua_State* L)
{
    luaL_checktype(L, 1, LUA_TFUNCTION);
    const bool ok = tgg_menu_keyboard(keyboard_done) == 0;
    if (ok) {
        tgg_script_keep(L, "keyboard.done", 1);
        g_keyboard_mod = tgg_script_mod(L);
    }
    lua_pushboolean(L, ok);
    return 1;
}

/* ---- The mod's data folder: mod-data/<id> in the port's ----------------------------- */

const size_t DATA_MAX = 1u << 20;
/* A mod's whole folder, so a runaway script can't fill the disk */
const uintmax_t DATA_FOLDER_MAX = 16u << 20;
const size_t DATA_FILES_MAX = 1024;

std::filesystem::path data_folder(lua_State* L)
{
    return std::filesystem::u8path(std::string(tgg_data_dir()) + "/mod-data/" + tgg_script_id(L));
}

/* Windows opens these as devices whatever the extension: con, nul, com1.txt */
bool device_name(const char* name)
{
    const size_t stem = strcspn(name, ".");
    static const char* const devices[] = { "con", "prn", "aux", "nul" };
    for (const char* d : devices) {
        if (stem == 3 && strncmp(name, d, 3) == 0) {
            return true;
        }
    }
    return stem == 4 && (strncmp(name, "com", 3) == 0 || strncmp(name, "lpt", 3) == 0) &&
           name[3] >= '0' && name[3] <= '9';
}

std::filesystem::path data_file_at(lua_State* L, int idx)
{
    size_t n;
    const char* name = luaL_checklstring(L, idx, &n);
    /* Windows drops a trailing '.', so "a." would be "a" there */
    bool ok = n > 0 && n <= 64 && name[0] != '.' && name[n - 1] != '.' && !device_name(name);
    for (size_t i = 0; ok && i < n; i++) {
        const char ch = name[i];
        ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_';
    }
    if (!ok) {
        luaL_error(L, "\"%s\" isn't a valid data file name. Use a-z, 0-9, '.', '-' and '_', up to 64, "
                      "and not a Windows device name", name);
    }
    return data_folder(L) / name;
}

std::filesystem::path data_file(lua_State* L)
{
    return data_file_at(L, 1);
}

/* Whether the folder has room for `len` bytes as `path`, which it replaces */
bool data_room(const std::filesystem::path& path, size_t len)
{
    uintmax_t total = len;
    size_t files = 1;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(path.parent_path(), ec)) {
        if (e.path().filename() == path.filename() || !e.is_regular_file(ec)) {
            continue;
        }
        const uintmax_t size = e.file_size(ec);
        total += ec ? 0 : size;
        files++;
    }
    return total <= DATA_FOLDER_MAX && files <= DATA_FILES_MAX;
}

int data_read(lua_State* L)
{
    const std::filesystem::path path = data_file(L);
    FILE* f = fopen(path.string().c_str(), "rb");
    if (f == nullptr) {
        lua_pushnil(L);
        return 1;
    }
    std::string text;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) != 0 && text.size() <= DATA_MAX) {
        text.append(buf, n);
    }
    fclose(f);
    if (text.size() > DATA_MAX) {
        luaL_error(L, "%s is over 1 MB", path.filename().string().c_str());
    }
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}

int data_write(lua_State* L)
{
    const std::filesystem::path path = data_file(L);
    size_t len;
    const char* text = luaL_checklstring(L, 2, &len);
    if (len > DATA_MAX) {
        luaL_error(L, "a data file is up to 1 MB");
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (!data_room(path, len)) {
        luaL_error(L, "a mod's data folder is up to 16 MB in 1024 files");
    }
    /* Whole or not at all: a new file, then renamed over the old */
    const std::filesystem::path tmp = path.string() + ".~new";
    FILE* f = fopen(tmp.string().c_str(), "wb");
    bool ok = f != nullptr && fwrite(text, 1, len, f) == len;
    ok = f != nullptr && fclose(f) == 0 && ok;
    if (ok) {
        std::filesystem::rename(tmp, path, ec);
        ok = !ec;
    }
    if (!ok) {
        std::filesystem::remove(tmp, ec);
    }
    lua_pushboolean(L, ok);
    return 1;
}

int data_list(lua_State* L)
{
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(data_folder(L), ec)) {
        const std::string name = e.path().filename().string();
        if (e.is_regular_file(ec) && name[0] != '.' && name.find(".~new") == std::string::npos) {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end());
    lua_createtable(L, (int) names.size(), 0);
    for (size_t i = 0; i < names.size(); i++) {
        lua_pushstring(L, names[i].c_str());
        lua_rawseti(L, -2, (int) i + 1);
    }
    return 1;
}

int data_remove(lua_State* L)
{
    std::error_code ec;
    lua_pushboolean(L, std::filesystem::remove(data_file(L), ec));
    return 1;
}

int files_hotload(lua_State* L)
{
    const char* disc_path = luaL_checkstring(L, 1);
    const std::filesystem::path path = data_file_at(L, 2);
    int looks_only = 0;
    int live_swapped = 0;
    char why[160] = "";
    char err[512] = "";
    int rc = -1;
    {
        BudgetPause pause(L);
        rc = host_files_hotload(disc_path, path.string().c_str(), &looks_only, &live_swapped,
                                why, sizeof why, err, sizeof err);
    }
    if (rc != 0) {
        lua_pushboolean(L, 0);
        lua_pushboolean(L, 0);
        lua_pushstring(L, err[0] != '\0' ? err : "hotload failed");
        lua_pushboolean(L, 0);
        return 4;
    }
    lua_pushboolean(L, 1);
    lua_pushboolean(L, looks_only != 0);
    if (!looks_only && why[0] != '\0') {
        lua_pushstring(L, why);
    } else {
        lua_pushnil(L);
    }
    lua_pushboolean(L, live_swapped > 0);
    return 4;
}

int files_hotload_clear(lua_State* L)
{
    const char* disc_path = lua_isnoneornil(L, 1) ? nullptr : luaL_checkstring(L, 1);
    int swapped = 0;
    {
        BudgetPause pause(L);
        swapped = host_files_hotload_clear(disc_path);
    }
    lua_pushboolean(L, swapped > 0);
    return 1;
}

int content_resolve_file(lua_State* L)
{
    const char* disc_path = luaL_checkstring(L, 1);
    char id[128] = "";
    int costume = 0;
    const char* kind = host_content_resolve_file(disc_path, id, sizeof id, &costume);
    if (kind == nullptr) {
        lua_pushnil(L);
        lua_pushnil(L);
        lua_pushnil(L);
        return 3;
    }
    lua_pushstring(L, kind);
    lua_pushstring(L, id);
    if (strcmp(kind, "costume") == 0) {
        lua_pushnumber(L, costume);
    } else {
        lua_pushnil(L);
    }
    return 3;
}

/* A snapshot is a userdata of its own, so a script can't make one up: freed by tgg.snapshot.free,
 * or when it's collected. The collector doesn't see a snapshot's memory, which is outside the
 * script's heap, so a mod holds at most SNAPSHOTS_MAX at once: at the cap, a save collects the
 * ones dropped first. */
constexpr uint64_t SNAPSHOT_MAGIC = 0x7467677361766531ull; /* "tggsave1" */
constexpr int SNAPSHOTS_MAX = 32;

struct snapshot_box {
    uint64_t magic;
    tgg_snapshot* s;
    int* live; /* the mod's count */
};

/* Live snapshots per script state (its main thread), for the cap */
std::vector<std::pair<lua_State*, std::unique_ptr<int>>> g_live;

int* live_count(lua_State* L)
{
    lua_State* main = lua_mainthread(L);
    for (auto& [state, n] : g_live) {
        if (state == main) {
            return n.get();
        }
    }
    g_live.emplace_back(main, std::make_unique<int>(0));
    return g_live.back().second.get();
}

void snapshot_release(snapshot_box* box)
{
    if (box->s != nullptr) {
        tgg_snapshot_free(box->s);
        box->s = nullptr;
        --*box->live;
    }
}

void snapshot_dtor(lua_State*, void* p)
{
    auto* box = (snapshot_box*) p;
    if (box->magic == SNAPSHOT_MAGIC) {
        snapshot_release(box);
    }
}

snapshot_box* check_snapshot(lua_State* L, int idx)
{
    auto* box = lua_type(L, idx) == LUA_TUSERDATA ? (snapshot_box*) lua_touserdata(L, idx) : nullptr;
    if (box == nullptr || lua_objlen(L, idx) < sizeof(snapshot_box) || box->magic != SNAPSHOT_MAGIC) {
        luaL_error(L, "argument #%d is a snapshot", idx);
    }
    return box;
}

int snapshot_save(lua_State* L)
{
    int* live = live_count(L);
    if (*live >= SNAPSHOTS_MAX) {
        lua_gc(L, LUA_GCCOLLECT, 0);
    }
    if (*live >= SNAPSHOTS_MAX) {
        luaL_error(L, "a mod can hold %d snapshots at most. Free one with tgg.snapshot.free", SNAPSHOTS_MAX);
    }
    auto* box = (snapshot_box*) lua_newuserdatadtor(L, sizeof(snapshot_box), snapshot_dtor);
    box->magic = SNAPSHOT_MAGIC;
    box->s = nullptr;
    box->live = live;
    tgg_snapshot* s = tgg_snapshot_save();
    if (s == nullptr) {
        lua_pop(L, 1);
        lua_pushnil(L);
        return 1;
    }
    box->s = s;
    ++*live;
    return 1;
}

int snapshot_load(lua_State* L)
{
    const snapshot_box* box = check_snapshot(L, 1);
    lua_pushinteger(L, box->s != nullptr ? tgg_snapshot_load(box->s) : TGG_SNAPSHOT_INVALID);
    return 1;
}

int snapshot_free(lua_State* L)
{
    snapshot_release(check_snapshot(L, 1));
    return 0;
}

int snapshot_bytes(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_snapshot_bytes());
    return 1;
}

/* ---- Matches: a plain table, Match in tgg.luau --------------------------------------
 * Every field goes through tgg/match.h, so a script's match and a C mod's are made the
 * same way. Content is named by id. What the named fields don't cover travels in `rest`,
 * the whole setup as hex, so a match read and played again is the same match. */

constexpr size_t MATCH_BYTES = sizeof(((tgg_match*) nullptr)->console) + sizeof(uint32_t);

/* `rest` holds raw bytes the game reads as they are, so it's taken only when this game made
 * it (a match it handed a script this run): a script can't hand the game a stage number or a
 * game speed of its own. Two games in a session hand their scripts the same matches, so they
 * agree on which they take. Remembered by SHA-256, the newest REST_MAX. */
constexpr size_t REST_MAX = 4096;
using RestDigest = std::array<char, 65>;
std::vector<RestDigest> g_rests;
size_t g_rest_next;

RestDigest rest_hash(const char* hex, size_t n)
{
    RestDigest out = {};
    tgg_sha256_hex((const uint8_t*) hex, n, out.data());
    return out;
}

void rest_made(const char* hex, size_t n)
{
    const RestDigest h = rest_hash(hex, n);
    if (std::find(g_rests.begin(), g_rests.end(), h) != g_rests.end()) {
        return;
    }
    if (g_rests.size() < REST_MAX) {
        g_rests.push_back(h);
    } else {
        g_rests[g_rest_next] = h;
        g_rest_next = (g_rest_next + 1) % REST_MAX;
    }
}

bool rest_known(const char* hex, size_t n)
{
    if (n != 2 * MATCH_BYTES) {
        return false;
    }
    return std::find(g_rests.begin(), g_rests.end(), rest_hash(hex, n)) != g_rests.end();
}

void set_number(lua_State* L, const char* key, double v)
{
    lua_pushnumber(L, v);
    lua_setfield(L, -2, key);
}

void set_bool(lua_State* L, const char* key, bool v)
{
    lua_pushboolean(L, v);
    lua_setfield(L, -2, key);
}

void set_string(lua_State* L, const char* key, const char* v)
{
    if (v != nullptr) {
        lua_pushstring(L, v);
        lua_setfield(L, -2, key);
    }
}

void push_match(lua_State* L, const void* arg)
{
    const tgg_match* m = (const tgg_match*) arg;
    lua_createtable(L, 0, 11);
    set_string(L, "stage", tgg_match_stage(m));
    set_number(L, "stocks", tgg_match_stocks(m));
    set_number(L, "time", tgg_match_time(m));
    set_bool(L, "teams", tgg_match_teams(m) != 0);
    set_number(L, "items", tgg_match_items(m));
    set_number(L, "damage_ratio", tgg_match_damage_ratio(m));
    set_bool(L, "friendly_fire", tgg_match_friendly_fire(m) != 0);
    set_number(L, "self_destruct", tgg_match_self_destruct(m));
    set_bool(L, "pause", tgg_match_pause(m) != 0);
    lua_createtable(L, TGG_MATCH_PLAYERS, 0);
    for (int i = 0; i < TGG_MATCH_PLAYERS; i++) {
        lua_createtable(L, 0, 6);
        set_number(L, "kind", tgg_match_player(m, i));
        set_string(L, "character", tgg_match_character(m, i));
        set_number(L, "costume", tgg_match_costume(m, i));
        set_number(L, "team", tgg_match_team(m, i));
        set_number(L, "cpu_level", tgg_match_cpu_level(m, i));
        const int side = tgg_match_player_side(m, i);
        if (side >= 0) {
            set_number(L, "side", side);
        }
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "players");
    uint8_t bytes[MATCH_BYTES];
    memcpy(bytes, m->console, sizeof m->console);
    for (int k = 0; k < 4; k++) {
        bytes[sizeof m->console + k] = (uint8_t) (m->flags >> (24 - 8 * k));
    }
    static const char HEX[] = "0123456789abcdef";
    char hex[MATCH_BYTES * 2];
    for (size_t i = 0; i < MATCH_BYTES; i++) {
        hex[2 * i] = HEX[bytes[i] >> 4];
        hex[2 * i + 1] = HEX[bytes[i] & 15];
    }
    rest_made(hex, sizeof hex);
    lua_pushlstring(L, hex, sizeof hex);
    lua_setfield(L, -2, "rest");
}

/* Field `key` of the table at idx as a whole number in [lo, hi]; false when it's absent */
bool match_int(lua_State* L, int idx, const char* what, const char* key, int lo, int hi, int* out)
{
    lua_getfield(L, idx, key);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    const double v = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : NAN;
    lua_pop(L, 1);
    if (!(v >= lo && v <= hi) || v != std::floor(v)) {
        luaL_error(L, "%s.%s is a whole number from %d to %d", what, key, lo, hi);
    }
    *out = (int) v;
    return true;
}

bool match_bool(lua_State* L, int idx, const char* what, const char* key, int* out)
{
    lua_getfield(L, idx, key);
    const int t = lua_type(L, -1);
    if (t != LUA_TNIL && t != LUA_TBOOLEAN) {
        luaL_error(L, "%s.%s is true or false", what, key);
    }
    *out = lua_toboolean(L, -1);
    lua_pop(L, 1);
    return t == LUA_TBOOLEAN;
}

/* Field `key` as a string copied into `out`, nullptr when absent */
const char* match_string(lua_State* L, int idx, const char* what, const char* key, std::string* out)
{
    lua_getfield(L, idx, key);
    const int t = lua_type(L, -1);
    if (t != LUA_TNIL && t != LUA_TSTRING) {
        luaL_error(L, "%s.%s is a string", what, key);
    }
    const char* s = nullptr;
    if (t == LUA_TSTRING) {
        s = lua_tostring(L, -1);
        if (s != nullptr) {
            *out = s;
        }
    }
    lua_pop(L, 1);
    return s != nullptr ? out->c_str() : nullptr;
}

int hex_digit(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* The table at idx as a tgg_match. A wrong field is an error at the script's line; a
 * character or stage this game doesn't have is `*missing`, its id, and false. */
bool check_match(lua_State* L, int idx, tgg_match* m, std::string* missing)
{
    luaL_checktype(L, idx, LUA_TTABLE);
    idx = lua_absindex(L, idx);
    tgg_match_defaults(m);
    size_t n;
    lua_getfield(L, idx, "rest");
    const char* rest = lua_tolstring(L, -1, &n);
    if (!lua_isnil(L, -1) && lua_type(L, -1) != LUA_TSTRING) {
        luaL_error(L, "match.rest is a string");
    }
    /* One this game didn't make (from a file, or made up) is left out: the defaults stand */
    if (rest != nullptr && rest_known(rest, n)) {
        uint8_t bytes[MATCH_BYTES];
        bool ok = n == 2 * MATCH_BYTES;
        for (size_t i = 0; ok && i < MATCH_BYTES; i++) {
            const int hi = hex_digit(rest[2 * i]), lo = hex_digit(rest[2 * i + 1]);
            ok = hi >= 0 && lo >= 0;
            bytes[i] = (uint8_t) (hi << 4 | lo);
        }
        if (!ok) {
            luaL_error(L, "match.rest isn't a match's");
        }
        memcpy(m->console, bytes, sizeof m->console);
        const uint8_t* f = bytes + sizeof m->console;
        m->flags = (uint32_t) f[0] << 24 | (uint32_t) f[1] << 16 | (uint32_t) f[2] << 8 | f[3];
    }
    lua_pop(L, 1);
    int v;
    if (match_int(L, idx, "match", "stocks", 0, 99, &v)) {
        tgg_match_set_stocks(m, v);
    }
    if (match_int(L, idx, "match", "time", 0, 5999, &v)) {
        tgg_match_set_time(m, v);
    }
    if (match_bool(L, idx, "match", "teams", &v)) {
        tgg_match_set_teams(m, v);
    }
    if (match_int(L, idx, "match", "items", -1, 4, &v)) {
        tgg_match_set_items(m, v);
    }
    lua_getfield(L, idx, "damage_ratio");
    if (!lua_isnil(L, -1)) {
        const double r = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : NAN;
        if (!(r >= 0.5 && r <= 2)) {
            luaL_error(L, "match.damage_ratio is a number from 0.5 to 2");
        }
        tgg_match_set_damage_ratio(m, (float) r);
    }
    lua_pop(L, 1);
    if (match_bool(L, idx, "match", "friendly_fire", &v)) {
        tgg_match_set_friendly_fire(m, v);
    }
    if (match_int(L, idx, "match", "self_destruct", -2, 0, &v)) {
        tgg_match_set_self_destruct(m, v);
    }
    if (match_bool(L, idx, "match", "pause", &v)) {
        tgg_match_set_pause(m, v);
    }
    missing->clear();
    std::string stage_buf;
    if (const char* stage = match_string(L, idx, "match", "stage", &stage_buf)) {
        if (tgg_match_set_stage(m, stage) != 0) {
            *missing = stage;
        }
    }
    lua_getfield(L, idx, "players");
    if (!lua_isnil(L, -1)) {
        if (!lua_istable(L, -1)) {
            luaL_error(L, "match.players is a list of players");
        }
        for (int i = 0; i < TGG_MATCH_PLAYERS; i++) {
            lua_rawgeti(L, -1, i + 1);
            if (lua_isnil(L, -1)) {
                tgg_match_set_player(m, i, TGG_PLAYER_NONE);
            } else {
                if (!lua_istable(L, -1)) {
                    luaL_error(L, "match.players[%d] is a table", i + 1);
                }
                char what[32];
                snprintf(what, sizeof what, "match.players[%d]", i + 1);
                const int p = lua_gettop(L);
                if (match_int(L, p, what, "kind", TGG_PLAYER_HUMAN, TGG_PLAYER_NONE, &v)) {
                    tgg_match_set_player(m, i, v);
                }
                if (match_int(L, p, what, "costume", 0, 255, &v)) {
                    tgg_match_set_costume(m, i, v);
                }
                if (match_int(L, p, what, "team", 0, 2, &v)) {
                    tgg_match_set_team(m, i, v);
                }
                if (match_int(L, p, what, "cpu_level", 0, 9, &v) && v > 0) {
                    tgg_match_set_cpu_level(m, i, v);
                }
                if (match_int(L, p, what, "side", 0, TGG_SESSION_MAX - 1, &v)) {
                    tgg_match_set_player_side(m, i, v);
                }
                std::string character_buf;
                const char* character = match_string(L, p, what, "character", &character_buf);
                if (character != nullptr && tgg_match_set_character(m, i, character) != 0 && missing->empty()) {
                    *missing = character;
                }
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return missing->empty();
}

int match_new(lua_State* L)
{
    tgg_match m;
    tgg_match_defaults(&m);
    push_match(L, &m);
    return 1;
}

int match_current(lua_State* L)
{
    tgg_match m;
    if (tgg_match_current(&m) != 0) {
        lua_pushnil(L);
    } else {
        push_match(L, &m);
    }
    return 1;
}

int match_missing(lua_State* L)
{
    tgg_match m;
    std::string missing;
    if (check_match(L, 1, &m, &missing)) {
        lua_pushnil(L);
    } else {
        lua_pushstring(L, missing.c_str());
    }
    return 1;
}

/* content.stages() and content.characters(): every id, as a list */
template <int (*count)(void), const char* (*id_of)(int)>
int content_ids(lua_State* L)
{
    const int n = count();
    lua_createtable(L, n, 0);
    int at = 0;
    for (int i = 0; i < n; i++) {
        if (const char* id = id_of(i)) {
            lua_pushstring(L, id);
            lua_rawseti(L, -2, ++at);
        }
    }
    return 1;
}

/* (true) or (false, why) */
/* view.luau with a shared screen up: it can't start or end what every game plays */
bool shared_shown(lua_State* L)
{
    const tgg_screen* shown = tgg_screen_shown();
    return !tgg_script_is_sim(L) && shown != nullptr && shown->shared;
}

int answer(lua_State* L, bool ok, const char* why)
{
    lua_pushboolean(L, ok);
    if (ok) {
        return 1;
    }
    lua_pushstring(L, why);
    return 2;
}

int start_match(lua_State* L, bool boot)
{
    tgg_match m;
    std::string missing;
    if (!check_match(L, 1, &m, &missing)) {
        return answer(L, false, (missing + " isn't installed").c_str());
    }
    char buf[128];
    if (const char* problem = host_match_problem(&m, 1, buf, sizeof buf)) {
        luaL_error(L, "%s", problem);
    }
    if (boot) {
        tgg_boot_match(&m);
        return answer(L, true, nullptr);
    }
    if (shared_shown(L)) {
        return answer(L, false, "a shared screen starts its matches from sim.luau");
    }
    return answer(L, tgg_match_play(&m) == 0, "it starts a match from a screen that's showing");
}

int play_match(lua_State* L)
{
    return start_match(L, false);
}

int boot_match(lua_State* L)
{
    return start_match(L, true);
}

/* choose_match is one at a time, as the keyboard is: its done goes to the script that asked,
 * as shared code when a shared screen's code asked */
int g_choose_mod = -1;
bool g_choose_shared;

void choose_done(const tgg_match* match)
{
    if (!g_choose_shared) {
        tgg_script_view_call_push(g_choose_mod, "choose.done", push_match, match);
        return;
    }
    if (!tgg_script_shared_call(g_choose_mod, "choose.done", TGG_SCRIPT_ARG_NONE, 0, push_match, match)) {
        if (const char* at = tgg_script_faulted_at(g_choose_mod, false)) {
            for (const auto& c : g_content) {
                if (c->mod == g_choose_mod && c->shared && &c->screen == tgg_screen_shown()) {
                    stop_mode(c.get(), at);
                }
            }
        }
    }
}

int choose_match(lua_State* L)
{
    tgg_match_choose_how how = {};
    tgg_match start;
    std::string stage;
    if (!lua_isnoneornil(L, 1)) {
        luaL_checktype(L, 1, LUA_TTABLE);
        lua_getfield(L, 1, "start");
        if (!lua_isnil(L, -1)) {
            std::string missing;
            if (!check_match(L, -1, &start, &missing)) {
                return answer(L, false, (missing + " isn't installed").c_str());
            }
            char buf[128];
            if (const char* problem = host_match_problem(&start, 0, buf, sizeof buf)) {
                luaL_error(L, "how.start: %s", problem);
            }
            how.start = &start;
        }
        lua_pop(L, 1);
        if (const char* s = match_string(L, 1, "how", "stage", &stage)) {
            if (tgg_content_stage_number(s) < 0) {
                return answer(L, false, (std::string(s) + " isn't installed").c_str());
            }
            how.stage = stage.c_str();
        }
    }
    luaL_checktype(L, 2, LUA_TFUNCTION);
    if (shared_shown(L)) {
        return answer(L, false, "a shared screen chooses its matches from sim.luau");
    }
    const bool ok = tgg_match_choose(&how, choose_done) == 0;
    if (ok) {
        tgg_script_keep(L, "choose.done", 2);
        g_choose_mod = tgg_script_mod(L);
        g_choose_shared = tgg_script_is_sim(L);
    }
    return answer(L, ok, "it chooses from a screen that's showing");
}

int screen_close(lua_State* L)
{
    if (shared_shown(L)) {
        luaL_error(L, "a shared screen closes from sim.luau");
    }
    tgg_screen_close();
    return 0;
}

/* The session's shared numbers, 0 to n - 1 */
int session_random(lua_State* L)
{
    const int n = tgg_script_check_int(L, 1, "n");
    if (n < 1) {
        luaL_error(L, "argument #1 (n) is 1 or more");
    }
    lua_pushnumber(L, (double) (tgg_session_random() % (uint32_t) n));
    return 1;
}

int session_menu_input(lua_State* L)
{
    lua_pushnumber(L, (double) tgg_session_menu_input(tgg_script_check_int(L, 1, "player")));
    return 1;
}

/* tgg.mod(id): a table of the functions mod `id` offers scripts (loader.c), each a closure over
 * the mod's id and the function's index. Each call looks the mod up again: while it's switched
 * off for a netplay session, its functions do nothing and give nil. */
int native_call(lua_State* L)
{
    const char* id = lua_tostring(L, lua_upvalueindex(1));
    const int index = (int) lua_tointeger(L, lua_upvalueindex(2));
    const tgg_mods_script_fn* fns;
    if (tgg_mods_script_api(id, &fns) <= index) {
        return 0;
    }
    const tgg_mods_script_fn* f = &fns[index];
    tgg_native_value a[TGG_SCRIPT_API_PARAMS] = {};
    for (int k = 0; f->params[k] != '\0'; k++) {
        const char* name = f->param_names[k];
        switch (f->params[k]) {
        case 'i': a[k].i = tgg_script_check_int(L, k + 1, name); break;
        case 'b': a[k].i = tgg_script_check_bool(L, k + 1, name); break;
        case 'f': a[k].f = tgg_script_check_float(L, k + 1, name); break;
        default: a[k].s = tgg_script_check_string(L, k + 1, name); break;
        }
    }
    tgg_native_value out = {};
    if (!tgg_mods_script_call(f, a, &out)) {
        luaL_error(L, "%s.%s: no call of that shape", id, f->name);
    }
    switch (f->returns) {
    case 'i': lua_pushinteger(L, out.i); return 1;
    case 'b': lua_pushboolean(L, out.i != 0); return 1;
    case 'f': lua_pushnumber(L, (double) out.f); return 1;
    case 's':
        if (out.s != nullptr) {
            lua_pushstring(L, out.s);
        } else {
            lua_pushnil(L);
        }
        return 1;
    default: return 0;
    }
}

int mod(lua_State* L)
{
    const char* id = luaL_checkstring(L, 1);
    const tgg_mods_script_fn* fns;
    const int n = tgg_mods_script_api(id, &fns);
    if (n < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_createtable(L, 0, n);
    for (int i = 0; i < n; i++) {
        lua_pushstring(L, id);
        lua_pushinteger(L, i);
        lua_pushcclosure(L, native_call, fns[i].name, 2);
        lua_setfield(L, -2, fns[i].name);
    }
    return 1;
}

#ifdef TGG_TEST_DIFFER
/* The call TGG_TEST_DIFFER names, answering one more than it should */
tgg_script_fn g_differ;

int differ(lua_State* L)
{
    const int n = g_differ(L);
    if (n == 1 && lua_isnumber(L, -1)) {
        const double v = lua_tonumber(L, -1);
        lua_pop(L, 1);
        lua_pushnumber(L, v + 1);
    }
    return n;
}
#endif

} // namespace

void host_script_api_init(void)
{
#define X(name, fn) tgg_script_bind(name, fn);
    TGG_SCRIPT_BINDINGS(X)
#undef X
#ifdef TGG_TEST_DIFFER
    if (const char* name = getenv("TGG_TEST_DIFFER")) {
#define X(n, fn)                                                                                   \
    if (strcmp(name, n) == 0) {                                                                    \
        g_differ = fn;                                                                             \
        tgg_script_bind(n, differ);                                                                \
    }
        TGG_SCRIPT_BINDINGS(X)
#undef X
    }
#endif
    tgg_script_bind("draw.bounds", draw_bounds);
    tgg_script_bind("draw.rect", draw_rect);
    tgg_script_bind("draw.line", draw_numbers<5, k_line, line_>);
    tgg_script_bind("draw.triangle", draw_numbers<6, k_triangle, triangle_>);
    tgg_script_bind("draw.polygon", draw_polygon);
    tgg_script_bind("draw.polygon_outline", draw_polygon_outline);
    tgg_script_bind("draw.rect_outline", draw_numbers<5, k_rect_outline, rect_outline_>);
    tgg_script_bind("draw.circle", draw_numbers<3, k_circle, circle_>);
    tgg_script_bind("draw.circle_outline", draw_numbers<4, k_circle, circle_outline_>);
    tgg_script_bind("draw.world_line", draw_numbers<5, k_line, world_line_>);
    tgg_script_bind("draw.world_box", draw_numbers<5, k_line, world_box_>);
    tgg_script_bind("draw.fighter_tint", draw_fighter_tint);
    tgg_script_bind("draw.text", draw_text);
    tgg_script_bind("draw.text_fit", text_fit<tgg_draw_text_fit>);
    tgg_script_bind("draw.text_fit_end", text_fit<tgg_draw_text_fit_end>);
    tgg_script_bind("draw.clip", draw_clip);
    tgg_script_bind("image.stock_icon", image_stock_icon);
    tgg_script_bind("image.stage", image_stage);
    tgg_script_bind("image.stage_name", image_stage_name);
    tgg_script_bind("image.asset", image_asset);
    tgg_script_bind("draw.world_to_screen", draw_world_to_screen);
    tgg_script_bind("image.size", image_size);
    tgg_script_bind("draw.image", draw_image);
    tgg_script_bind("input.controller", input_controller);
    tgg_script_bind("input.menu", input_menu);
    tgg_script_bind("screen.add", screen_add);
    tgg_script_bind("screen.open", screen_open);
    tgg_script_bind("menu.add", menu_add);
    tgg_script_bind("menu.change", menu_change);
    tgg_script_bind("menu.keyboard", menu_keyboard);
    tgg_script_bind("data.read", data_read);
    tgg_script_bind("data.write", data_write);
    tgg_script_bind("data.list", data_list);
    tgg_script_bind("data.remove", data_remove);
    tgg_script_bind("files.hotload", files_hotload);
    tgg_script_bind("files.hotload_clear", files_hotload_clear);
    tgg_script_bind("mod", mod);
    tgg_script_bind("match.new", match_new);
    tgg_script_bind("match.current", match_current);
    tgg_script_bind("match.missing", match_missing);
    tgg_script_bind("content.stages", content_ids<tgg_content_stage_count, tgg_content_stage_id>);
    tgg_script_bind("content.characters", content_ids<tgg_content_character_count, tgg_content_character_id>);
    tgg_script_bind("content.resolve_file", content_resolve_file);
    tgg_script_bind("match.play", play_match);
    tgg_script_bind("control.boot_match", boot_match);
    tgg_script_bind("match.choose", choose_match);
    tgg_script_bind("screen.close", screen_close);
    tgg_script_bind("session.random", session_random);
    tgg_script_bind("session.menu_input", session_menu_input);
    tgg_script_set_match_pusher(push_match);
    tgg_script_set_session(tgg_session_players);
    tgg_script_set_frames(tgg_frame, tgg_frame_final);
    tgg_script_bind("snapshot.save", snapshot_save);
    tgg_script_bind("snapshot.load", snapshot_load);
    tgg_script_bind("snapshot.free", snapshot_free);
    tgg_script_bind("snapshot.bytes", snapshot_bytes);
}
