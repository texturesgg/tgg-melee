/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mod API 1.2 Luau bindings for MEP-2 status (`tgg.status`) and MEP-3 handoff
 * (`tgg.handoff`), plus bounded Luau <-> JSON conversion.
 */
#include "lua.h"
#include "lualib.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

extern "C" {
#include "host_io.h"
#include "script.h"
void host_script_mep_init(void);
void host_script_mep_reset(void);
}

namespace {

constexpr int MAX_ENCODE_DEPTH = 16;
constexpr int MAX_DECODE_DEPTH = 32;
constexpr size_t MAX_JSON_BYTES = 16000;
constexpr size_t MAX_JSON_NODES = 2048;

/* ---- Luau -> compact JSON ------------------------------------------------ */

struct JsonEncoder {
    lua_State* L;
    std::string out;
    std::vector<const void*> ancestors;
    size_t nodes = 0;
    std::string err;

    bool append_str(const char* s, size_t n)
    {
        if (out.size() + n > MAX_JSON_BYTES) {
            err = "JSON payload exceeds size limit";
            return false;
        }
        out.append(s, n);
        return true;
    }

    bool append_char(char c)
    {
        if (out.size() + 1 > MAX_JSON_BYTES) {
            err = "JSON payload exceeds size limit";
            return false;
        }
        out.push_back(c);
        return true;
    }

    bool encode_string(const char* s, size_t len)
    {
        if (!append_char('"')) {
            return false;
        }
        for (size_t i = 0; i < len; i++) {
            const unsigned char c = (unsigned char) s[i];
            switch (c) {
            case '"':
                if (!append_str("\\\"", 2)) return false;
                break;
            case '\\':
                if (!append_str("\\\\", 2)) return false;
                break;
            case '\b':
                if (!append_str("\\b", 2)) return false;
                break;
            case '\f':
                if (!append_str("\\f", 2)) return false;
                break;
            case '\n':
                if (!append_str("\\n", 2)) return false;
                break;
            case '\r':
                if (!append_str("\\r", 2)) return false;
                break;
            case '\t':
                if (!append_str("\\t", 2)) return false;
                break;
            default:
                if (c < 0x20) {
                    char esc[7];
                    snprintf(esc, sizeof esc, "\\u%04x", (unsigned) c);
                    if (!append_str(esc, 6)) return false;
                } else {
                    if (!append_char((char) c)) return false;
                }
                break;
            }
        }
        return append_char('"');
    }

    bool encode_value(int idx, int depth)
    {
        if (depth > MAX_ENCODE_DEPTH) {
            err = "JSON nesting depth exceeds limit";
            return false;
        }
        if (++nodes > MAX_JSON_NODES) {
            err = "JSON payload has too many values";
            return false;
        }
        idx = lua_absindex(L, idx);
        switch (lua_type(L, idx)) {
        case LUA_TNIL:
            return append_str("null", 4);

        case LUA_TBOOLEAN:
            return lua_toboolean(L, idx) ? append_str("true", 4) : append_str("false", 5);

        case LUA_TNUMBER: {
            double v = lua_tonumber(L, idx);
            if (!std::isfinite(v)) {
                err = "JSON cannot represent NaN or Infinity";
                return false;
            }
            if (v == 0.0) {
                v = 0.0; /* normalize -0.0 */
            }
            char buf[64];
            int n;
            if (std::trunc(v) == v && std::fabs(v) <= 9007199254740991.0) {
                n = snprintf(buf, sizeof buf, "%lld", (long long) v);
            } else {
                n = snprintf(buf, sizeof buf, "%.15g", v);
                for (int i = 0; i < n; i++) {
                    if (buf[i] == ',') {
                        buf[i] = '.';
                    }
                }
            }
            if (n <= 0 || (size_t) n >= sizeof buf) {
                err = "failed to format number";
                return false;
            }
            return append_str(buf, (size_t) n);
        }

        case LUA_TSTRING: {
            size_t len = 0;
            const char* s = lua_tolstring(L, idx, &len);
            return encode_string(s != nullptr ? s : "", len);
        }

        case LUA_TTABLE: {
            const void* ptr = lua_topointer(L, idx);
            if (std::find(ancestors.begin(), ancestors.end(), ptr) != ancestors.end()) {
                err = "cyclic table cannot be encoded as JSON";
                return false;
            }
            ancestors.push_back(ptr);
            const bool ok = encode_table(idx, depth);
            ancestors.pop_back();
            return ok;
        }

        default:
            err = std::string("unsupported value type in JSON payload: ") + luaL_typename(L, idx);
            return false;
        }
    }

    bool encode_table(int idx, int depth)
    {
        if (!lua_checkstack(L, 4)) {
            err = "Luau stack overflow while encoding JSON";
            return false;
        }

        bool has_string_key = false;
        bool has_num_key = false;
        int max_index = 0;
        size_t count = 0;
        std::vector<std::string> keys;

        lua_pushnil(L);
        while (lua_next(L, idx) != 0) {
            const int ktype = lua_type(L, -2);
            if (ktype == LUA_TSTRING) {
                if (has_num_key) {
                    lua_pop(L, 2);
                    err = "JSON table cannot mix array indices and string keys";
                    return false;
                }
                has_string_key = true;
                size_t klen = 0;
                const char* ks = lua_tolstring(L, -2, &klen);
                keys.emplace_back(ks != nullptr ? ks : "", klen);
            } else if (ktype == LUA_TNUMBER) {
                if (has_string_key) {
                    lua_pop(L, 2);
                    err = "JSON table cannot mix array indices and string keys";
                    return false;
                }
                const double kv = lua_tonumber(L, -2);
                if (!std::isfinite(kv) || kv < 1.0 || kv > (double) MAX_JSON_NODES || std::trunc(kv) != kv) {
                    lua_pop(L, 2);
                    err = "JSON array keys must be contiguous positive integers starting at 1";
                    return false;
                }
                has_num_key = true;
                const int ki = (int) kv;
                if (ki > max_index) {
                    max_index = ki;
                }
            } else {
                lua_pop(L, 2);
                err = std::string("unsupported table key type in JSON payload: ") + lua_typename(L, ktype);
                return false;
            }
            count++;
            if (count > MAX_JSON_NODES) {
                lua_pop(L, 2);
                err = "JSON payload has too many entries";
                return false;
            }
            lua_pop(L, 1); /* pop value, keep key */
        }

        if (count == 0) {
            return append_str("{}", 2);
        }

        if (has_num_key) {
            if ((size_t) max_index != count) {
                err = "JSON arrays must be contiguous starting at index 1";
                return false;
            }
            if (!append_char('[')) {
                return false;
            }
            for (int i = 1; i <= max_index; i++) {
                if (i > 1 && !append_char(',')) {
                    return false;
                }
                lua_rawgeti(L, idx, i);
                const bool ok = encode_value(-1, depth + 1);
                lua_pop(L, 1);
                if (!ok) {
                    return false;
                }
            }
            return append_char(']');
        }

        std::sort(keys.begin(), keys.end());
        if (!append_char('{')) {
            return false;
        }
        for (size_t i = 0; i < keys.size(); i++) {
            if (i > 0 && !append_char(',')) {
                return false;
            }
            if (!encode_string(keys[i].data(), keys[i].size())) {
                return false;
            }
            if (!append_char(':')) {
                return false;
            }
            lua_pushlstring(L, keys[i].data(), keys[i].size());
            lua_rawget(L, idx);
            const bool ok = encode_value(-1, depth + 1);
            lua_pop(L, 1);
            if (!ok) {
                return false;
            }
        }
        return append_char('}');
    }
};

/* ---- JSON -> Luau -------------------------------------------------------- */

struct JsonDecoder {
    const char* p;
    const char* end;

    void skip_ws()
    {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) {
            p++;
        }
    }

    static int hex_val(char c)
    {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    bool parse_hex4(uint32_t& out)
    {
        if (end - p < 4) {
            return false;
        }
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            const int d = hex_val(p[i]);
            if (d < 0) {
                return false;
            }
            v = (v << 4) | (uint32_t) d;
        }
        p += 4;
        out = v;
        return true;
    }

    static void append_utf8(std::string& out, uint32_t cp)
    {
        if (cp <= 0x7F) {
            out.push_back((char) cp);
        } else if (cp <= 0x7FF) {
            out.push_back((char) (0xC0 | (cp >> 6)));
            out.push_back((char) (0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back((char) (0xE0 | (cp >> 12)));
            out.push_back((char) (0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char) (0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back((char) (0xF0 | (cp >> 18)));
            out.push_back((char) (0x80 | ((cp >> 12) & 0x3F)));
            out.push_back((char) (0x80 | ((cp >> 6) & 0x3F)));
            out.push_back((char) (0x80 | (cp & 0x3F)));
        }
    }

    bool parse_string(std::string& out)
    {
        if (p >= end || *p != '"') {
            return false;
        }
        p++;
        out.clear();
        while (p < end) {
            const unsigned char c = (unsigned char) *p++;
            if (c == '"') {
                return true;
            }
            if (c < 0x20) {
                return false;
            }
            if (c != '\\') {
                out.push_back((char) c);
                continue;
            }
            if (p >= end) {
                return false;
            }
            const char esc = *p++;
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parse_hex4(cp)) {
                    return false;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    if (end - p < 2 || p[0] != '\\' || p[1] != 'u') {
                        return false;
                    }
                    p += 2;
                    uint32_t lo = 0;
                    if (!parse_hex4(lo) || lo < 0xDC00 || lo > 0xDFFF) {
                        return false;
                    }
                    cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    return false;
                }
                append_utf8(out, cp);
                break;
            }
            default:
                return false;
            }
        }
        return false;
    }

    bool parse_number(lua_State* L)
    {
        const char* start = p;
        if (p < end && *p == '-') {
            p++;
        }
        if (p >= end) {
            return false;
        }
        if (*p == '0') {
            p++;
        } else if (*p >= '1' && *p <= '9') {
            while (p < end && *p >= '0' && *p <= '9') {
                p++;
            }
        } else {
            return false;
        }
        if (p < end && *p == '.') {
            p++;
            if (p >= end || *p < '0' || *p > '9') {
                return false;
            }
            while (p < end && *p >= '0' && *p <= '9') {
                p++;
            }
        }
        if (p < end && (*p == 'e' || *p == 'E')) {
            p++;
            if (p < end && (*p == '+' || *p == '-')) {
                p++;
            }
            if (p >= end || *p < '0' || *p > '9') {
                return false;
            }
            while (p < end && *p >= '0' && *p <= '9') {
                p++;
            }
        }
        std::string tmp(start, (size_t) (p - start));
        char* ep = nullptr;
        const double v = std::strtod(tmp.c_str(), &ep);
        if (ep != tmp.c_str() + tmp.size() || !std::isfinite(v)) {
            return false;
        }
        lua_pushnumber(L, v);
        return true;
    }

    bool parse_value(lua_State* L, int depth)
    {
        if (depth > MAX_DECODE_DEPTH || !lua_checkstack(L, 4)) {
            return false;
        }
        skip_ws();
        if (p >= end) {
            return false;
        }
        const char c = *p;
        if (c == '{') {
            p++;
            lua_newtable(L);
            skip_ws();
            if (p < end && *p == '}') {
                p++;
                return true;
            }
            for (;;) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) {
                    lua_pop(L, 1);
                    return false;
                }
                skip_ws();
                if (p >= end || *p != ':') {
                    lua_pop(L, 1);
                    return false;
                }
                p++;
                lua_pushlstring(L, key.data(), key.size());
                if (!parse_value(L, depth + 1)) {
                    lua_pop(L, 2);
                    return false;
                }
                lua_rawset(L, -3);
                skip_ws();
                if (p < end && *p == ',') {
                    p++;
                    continue;
                }
                if (p < end && *p == '}') {
                    p++;
                    return true;
                }
                lua_pop(L, 1);
                return false;
            }
        }
        if (c == '[') {
            p++;
            lua_newtable(L);
            skip_ws();
            if (p < end && *p == ']') {
                p++;
                return true;
            }
            int idx = 1;
            for (;;) {
                if (!parse_value(L, depth + 1)) {
                    lua_pop(L, 1);
                    return false;
                }
                lua_rawseti(L, -2, idx++);
                skip_ws();
                if (p < end && *p == ',') {
                    p++;
                    continue;
                }
                if (p < end && *p == ']') {
                    p++;
                    return true;
                }
                lua_pop(L, 1);
                return false;
            }
        }
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) {
                return false;
            }
            lua_pushlstring(L, s.data(), s.size());
            return true;
        }
        if (c == 't' && end - p >= 4 && memcmp(p, "true", 4) == 0) {
            p += 4;
            lua_pushboolean(L, 1);
            return true;
        }
        if (c == 'f' && end - p >= 5 && memcmp(p, "false", 5) == 0) {
            p += 5;
            lua_pushboolean(L, 0);
            return true;
        }
        if (c == 'n' && end - p >= 4 && memcmp(p, "null", 4) == 0) {
            p += 4;
            lua_pushnil(L);
            return true;
        }
        return parse_number(L);
    }
};

void push_json_object(lua_State* L, const void* arg)
{
    const char* raw = static_cast<const char*>(arg);
    if (raw == nullptr || raw[0] == '\0') {
        lua_newtable(L);
        return;
    }
    const int base = lua_gettop(L);
    JsonDecoder dec{raw, raw + strlen(raw)};
    if (dec.parse_value(L, 0)) {
        dec.skip_ws();
        if (dec.p == dec.end && lua_istable(L, -1)) {
            return;
        }
    }
    lua_settop(L, base);
    lua_newtable(L);
}

/* ---- Luau tgg.status + tgg.handoff bindings ------------------------------ */

int status_set(lua_State* L)
{
    const char* key = nullptr;
    if (!lua_isnoneornil(L, 1)) {
        if (lua_type(L, 1) != LUA_TSTRING) {
            luaL_error(L, "argument #1 (key) must be a string or nil");
        }
        key = lua_tostring(L, 1);
    }
    const char* mod_id = tgg_script_id(L);
    if (lua_isnoneornil(L, 2)) {
        lua_pushboolean(L, host_status_set_for_mod(mod_id, key, nullptr) == 0);
        return 1;
    }
    JsonEncoder enc{L};
    if (!enc.encode_value(2, 0)) {
        luaL_error(L, "tgg.status.set: %s", enc.err.c_str());
    }
    lua_pushboolean(L, host_status_set_for_mod(mod_id, key, enc.out.c_str()) == 0);
    return 1;
}

int status_emit(lua_State* L)
{
    const char* event = tgg_script_check_string(L, 1, "event");
    const char* mod_id = tgg_script_id(L);
    if (lua_isnoneornil(L, 2)) {
        lua_pushboolean(L, host_status_emit_for_mod(mod_id, event, "{}") == 0);
        return 1;
    }
    JsonEncoder enc{L};
    if (!enc.encode_value(2, 0)) {
        luaL_error(L, "tgg.status.emit: %s", enc.err.c_str());
    }
    lua_pushboolean(L, host_status_emit_for_mod(mod_id, event, enc.out.c_str()) == 0);
    return 1;
}

struct LuauHandoffSlot {
    int mod;
    std::string mod_id;
    std::string action;
    std::string keep_key;
    bool active = false;
};

std::vector<std::unique_ptr<LuauHandoffSlot>> g_handoff_slots;

int luau_handoff_trampoline(const char* action, const char* action_json, char* reason, int reason_cap, void* user)
{
    (void) action;
    const auto* slot = static_cast<const LuauHandoffSlot*>(user);
    if (slot == nullptr || !slot->active) {
        if (reason != nullptr && reason_cap > 0) {
            snprintf(reason, (size_t) reason_cap, "handler unavailable");
        }
        return -1;
    }
    return tgg_script_view_call_handoff(slot->mod, slot->keep_key.c_str(), push_json_object, action_json, reason,
                                        reason_cap > 0 ? (size_t) reason_cap : 0);
}

LuauHandoffSlot* find_or_create_slot(int mod, const char* mod_id, const char* action)
{
    for (const auto& s : g_handoff_slots) {
        if (s->mod == mod && s->action == action) {
            return s.get();
        }
    }
    auto slot = std::make_unique<LuauHandoffSlot>();
    slot->mod = mod;
    slot->mod_id = mod_id;
    slot->action = action;
    slot->keep_key = std::string("handoff:") + action;
    LuauHandoffSlot* ptr = slot.get();
    g_handoff_slots.push_back(std::move(slot));
    return ptr;
}

int handoff_on(lua_State* L)
{
    const char* action = tgg_script_check_string(L, 1, "action");
    const int mod = tgg_script_mod(L);
    const char* mod_id = tgg_script_id(L);
    const std::string keep_key = std::string("handoff:") + action;

    if (lua_isnoneornil(L, 2)) {
        const int rc = host_handoff_register_for_mod(mod_id, action, nullptr, nullptr);
        tgg_script_unkeep(L, keep_key.c_str());
        for (const auto& s : g_handoff_slots) {
            if (s->mod == mod && s->action == action) {
                s->active = false;
            }
        }
        lua_pushboolean(L, rc == 0);
        return 1;
    }

    if (!lua_isfunction(L, 2)) {
        luaL_error(L, "argument #2 (callback) must be a function or nil");
    }

    LuauHandoffSlot* slot = find_or_create_slot(mod, mod_id, action);
    const int rc = host_handoff_register_for_mod(mod_id, action, luau_handoff_trampoline, slot);
    if (rc == 0) {
        slot->active = true;
        tgg_script_keep(L, slot->keep_key.c_str(), 2);
    }
    lua_pushboolean(L, rc == 0);
    return 1;
}

void on_view_reload(int mod, const char* mod_id)
{
    for (const auto& s : g_handoff_slots) {
        if (s->mod == mod && s->active && !tgg_script_view_has_kept(mod, s->keep_key.c_str())) {
            s->active = false;
            (void) host_handoff_register_for_mod(mod_id, s->action.c_str(), nullptr, nullptr);
        }
    }
}

} // namespace

void host_script_mep_init(void)
{
    tgg_script_bind("status.set", status_set);
    tgg_script_bind("status.emit", status_emit);
    tgg_script_bind("handoff.on", handoff_on);
    tgg_script_set_view_reload_hook(on_view_reload);
}

void host_script_mep_reset(void)
{
    g_handoff_slots.clear();
}
