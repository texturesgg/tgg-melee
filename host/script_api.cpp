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
#include "tgg_mods.h"
/* The API's headers are C: C++ spells their _Static_assert static_assert */
#define _Static_assert static_assert
#include "tgg/draw.h"
#include "tgg/files.h"
#include "tgg/input.h"
#include "tgg/menu.h"
#include "tgg/screen.h"
#include "tgg/snapshot.h"
#undef _Static_assert

void host_script_api_init(void);
}

namespace {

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

int draw_rect(lua_State* L)
{
    const float x = tgg_script_check_float(L, 1, "x"), y = tgg_script_check_float(L, 2, "y");
    const float w = tgg_script_check_float(L, 3, "w"), h = tgg_script_check_float(L, 4, "h");
    tgg_draw_rect(x, y, w, h, check_color(L, 5));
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
    push_image(L, tgg_image_stock_icon(character, tgg_script_check_int(L, 2, "costume")));
    return 1;
}

int image_stage(lua_State* L)
{
    push_image(L, tgg_image_stage(tgg_script_check_string(L, 1, "stage")));
    return 1;
}

int image_stage_name(lua_State* L)
{
    push_image(L, tgg_image_stage_name(tgg_script_check_string(L, 1, "stage")));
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

int input_pad(lua_State* L)
{
    tgg_viewer_pad pad;
    if (!tgg_viewer_pad_read(tgg_script_check_int(L, 1, "port"), &pad)) {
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
 * What a view script makes with tgg.screen.add and tgg.menu.add/change: the struct C
 * would declare, whose functions are trampolines to the script's, kept by the record's
 * name ("screen:drills.draw"). A reload's view makes them again: the same ones are
 * updated, and its functions replace the old. */

struct Content {
    int mod = -1;
    std::string symbol;
    tgg_screen screen = {};
    tgg_menu_entry entry = {};
    std::string title, label, description, after, submenu, picture, described;
};

const int SLOTS = 64;
std::vector<std::unique_ptr<Content>> g_content;

bool call(int slot, const char* fn, int kind = TGG_SCRIPT_ARG_NONE, int arg = 0, std::string* out = nullptr)
{
    Content* c = g_content[(size_t) slot].get();
    const std::string key = c->symbol + "." + fn;
    char buf[512];
    const bool ok = tgg_script_view_call(c->mod, key.c_str(), kind, arg, nullptr, out != nullptr ? buf : nullptr,
                                         sizeof buf);
    if (ok && out != nullptr) {
        *out = buf;
    }
    return ok;
}

template <int N> void enter_n(int from_match) { call(N, "enter", TGG_SCRIPT_ARG_BOOL, from_match != 0); }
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
        luaL_error(L, "tgg.%s is called while view.luau loads", what);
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
    if (c->symbol.empty() || c == nullptr) {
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
    Content* c = content(L, what, std::string(prefix) + id);
    const Trampolines& t = g_tramp[(size_t) slot_of(c)];
    tgg_menu_entry& e = c->entry;
    e = {};
    e.label = opt_string(L, 2, "label", &c->label);
    e.description = opt_string(L, 2, "description", &c->description);
    e.after = opt_string(L, 2, "after", &c->after);
    e.submenu = opt_string(L, 2, "submenu", &c->submenu);
    e.picture = opt_string(L, 2, "picture", &c->picture);
    lua_getfield(L, 2, "hidden");
    e.hidden = lua_toboolean(L, -1);
    lua_getfield(L, 2, "screen");
    if (!lua_isnil(L, -1)) {
        e.screen = (const tgg_screen*) lua_tolightuserdatatagged(L, -1, TGG_SCRIPT_SCREEN);
        if (e.screen == nullptr) {
            luaL_error(L, "screen is a screen from tgg.screen.add");
        }
    }
    lua_pop(L, 2);
    e.action = opt_function(L, 2, c, "action") ? t.action : nullptr;
    e.describe = opt_function(L, 2, c, "describe") ? t.describe : nullptr;
    e.leave = opt_function(L, 2, c, "leave") ? t.leave : nullptr;
    declare(L, c, &e);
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
    tgg_script_keep(L, "keyboard.done", 1);
    g_keyboard_mod = tgg_script_mod(L);
    lua_pushboolean(L, tgg_menu_keyboard(keyboard_done) == 0);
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

std::filesystem::path data_file(lua_State* L)
{
    size_t n;
    const char* name = luaL_checklstring(L, 1, &n);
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
    tgg_script_bind("draw.text", draw_text);
    tgg_script_bind("draw.text_fit", text_fit<tgg_text_fit>);
    tgg_script_bind("draw.text_fit_end", text_fit<tgg_text_fit_end>);
    tgg_script_bind("draw.clip", draw_clip);
    tgg_script_bind("draw.image_stock_icon", image_stock_icon);
    tgg_script_bind("draw.image_stage", image_stage);
    tgg_script_bind("draw.image_stage_name", image_stage_name);
    tgg_script_bind("draw.image_size", image_size);
    tgg_script_bind("draw.image", draw_image);
    tgg_script_bind("input.pad", input_pad);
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
    tgg_script_bind("mod", mod);
    tgg_script_bind("snapshot.save", snapshot_save);
    tgg_script_bind("snapshot.load", snapshot_load);
    tgg_script_bind("snapshot.free", snapshot_free);
    tgg_script_bind("snapshot.bytes", snapshot_bytes);
}
