/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * End-to-end integration test for Mod API 1.2 (`tgg.status` + `tgg.handoff`):
 *   - C API (`tgg_status_set_`, `tgg_status_emit_`, `tgg_handoff_register_`)
 *   - Luau API (`tgg.status.set`, `tgg.status.emit`, `tgg.handoff.on`)
 *   - Real MEP-2 status server (`MELEE_STATUS_DIR`): replay on connect, live
 *     custom events, topic clearing, invalid key/JSON rejection, cross-mod
 *     namespace isolation
 *   - Real MEP-3 handoff host (`MEP3_HANDOFF` over loopback TCP): capability
 *     advertisement, C and Luau custom action dispatch, OK / REJECTED + reason
 *     / Luau error handling, core action isolation, and mod cleanup
 */
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <process.h>
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET test_sock_t;
#define TEST_INVALID_SOCK INVALID_SOCKET
#define test_close_sock closesocket
#define test_getpid _getpid
static void test_sleep_ms(unsigned ms)
{
    Sleep(ms);
}
static void test_setenv(const char* k, const char* v)
{
    _putenv_s(k, v != nullptr ? v : "");
}
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
typedef int test_sock_t;
#define TEST_INVALID_SOCK (-1)
#define test_close_sock close
#define test_getpid getpid
static void test_sleep_ms(unsigned ms)
{
    struct timespec ts;
    ts.tv_sec = (time_t) (ms / 1000u);
    ts.tv_nsec = (long) ((ms % 1000u) * 1000000u);
    nanosleep(&ts, nullptr);
}
static void test_setenv(const char* k, const char* v)
{
    if (v != nullptr) {
        setenv(k, v, 1);
    } else {
        unsetenv(k);
    }
}
#endif

extern "C" {
#define TGG_RUNTIME 1
#define _Static_assert static_assert
#include "host_io.h"
#include "script.h"
#include "support/tgg_support.h"
#include "tgg/handoff.h"
#include "tgg/status.h"
#include "tgg_mods.h"
#undef _Static_assert

void host_script_mep_init(void);
void host_script_mep_reset(void);

/* ---- Minimal host/game stubs for host/companion.c & tgg_script ----------- */

extern const char tgg_game_version[] = "0.2.0-test";

static const char g_mod_a_self = 0;
static const char g_mod_b_self = 0;
static const char g_mod_prefix_self = 0;
static const char g_unknown_self = 0;

static const char* const k_test_mods[] = {
    "acme.combo",
    "acme.other",
    "acme",
    "acme.luau",
};
static bool g_mod_off[4] = {false, false, false, false};

int tgg_mods_of(const void* addr)
{
    if (addr == &g_mod_a_self) return 0;
    if (addr == &g_mod_b_self) return 1;
    if (addr == &g_mod_prefix_self) return 2;
    return -1;
}

const char* tgg_mods_id(int mod)
{
    if (mod >= 0 && mod < 4) {
        return k_test_mods[mod];
    }
    return nullptr;
}

int tgg_mods_index(const char* id)
{
    if (id == nullptr) return -1;
    for (int i = 0; i < 4; i++) {
        if (strcmp(k_test_mods[i], id) == 0) {
            return i;
        }
    }
    return -1;
}

bool tgg_mods_is_off(int mod)
{
    return mod >= 0 && mod < 4 && g_mod_off[mod];
}

const char* tgg_mods_set_id(void) { return "test-profile"; }
int tgg_in_match(void) { return 0; }
int tgg_resim(void) { return 0; }
int tgg_mode(void) { return 0; }
int tgg_mode_pause_screen(void) { return 0; }
int tgg_player_kind(int port) { (void) port; return 0; }
const char* tgg_content_stage_id(int number) { (void) number; return nullptr; }
const char* tgg_content_stage_name(const char* id) { (void) id; return nullptr; }
const char* tgg_content_character_id(int number) { (void) number; return nullptr; }

struct StartMeleeRules;
const struct StartMeleeRules* gm_GetStartMeleeRules(void) { return nullptr; }
int GetMatchTimer(int* out) { if (out != nullptr) *out = 0; return 0; }
int Player_GetPlayerCharacter(int port) { (void) port; return 0; }
uint32_t Player_GetCostumeId(int port) { (void) port; return 0; }
int Player_GetStocks(int port) { (void) port; return 0; }
float Player_GetDamage(int port) { (void) port; return 0.0f; }
int Player_GetTeam(int port) { (void) port; return 0; }

struct SDL_Window;
bool host_headless(void) { return true; }
struct SDL_Window* host_window(void) { return nullptr; }
bool host_replay_enabled(void) { return false; }
bool host_screen_choosing(void) { return false; }
void host_screen_leave_to_menu(void) {}

int tgg_event_id(const char* name) { (void) name; return 0; }
void tgg_event_subscribe(int id, const void* fn, int mod) { (void) id; (void) fn; (void) mod; }
int tgg_event_mod(void) { return -1; }
void tgg_mods_log(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
}
const char* tgg_mods_script_content(int mod, const char* symbol, const void* desc)
{
    (void) mod; (void) symbol; (void) desc;
    return nullptr;
}
bool tgg_mods_script_setting(int mod, const char* key, int* kind, int* value, const char** text)
{
    (void) mod; (void) key;
    *kind = 4;
    *value = 0;
    *text = "";
    return true;
}
} // extern "C"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
            g_failures++;                                                                          \
        }                                                                                          \
    } while (0)

void set_recv_timeout(test_sock_t fd, unsigned ms)
{
#ifdef _WIN32
    DWORD tv = ms;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*) &tv, sizeof tv);
#else
    struct timeval tv;
    tv.tv_sec = (time_t) (ms / 1000u);
    tv.tv_usec = (suseconds_t) ((ms % 1000u) * 1000u);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}

bool send_all(test_sock_t fd, const char* data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(fd, data + sent, (int) (len - sent), 0);
#else
        ssize_t n = send(fd, data + sent, len - sent, 0);
#endif
        if (n <= 0) {
            return false;
        }
        sent += (size_t) n;
    }
    return true;
}

bool recv_line(test_sock_t fd, std::string& out)
{
    out.clear();
    char ch = 0;
    while (out.size() < 32768) {
#ifdef _WIN32
        int n = recv(fd, &ch, 1, 0);
#else
        ssize_t n = recv(fd, &ch, 1, 0);
#endif
        if (n <= 0) {
            return false;
        }
        if (ch == '\n') {
            return true;
        }
        out.push_back(ch);
    }
    return false;
}

/* Read available NDJSON lines while pumping host_companion_frame(). */
std::vector<std::string> drain_lines(test_sock_t fd, int rounds)
{
    std::vector<std::string> lines;
    set_recv_timeout(fd, 60);
    for (int r = 0; r < rounds; r++) {
        host_companion_frame();
        std::string line;
        while (recv_line(fd, line)) {
            lines.push_back(line);
        }
        test_sleep_ms(10);
    }
    set_recv_timeout(fd, 3000);
    return lines;
}

bool any_contains(const std::vector<std::string>& lines, const char* needle1, const char* needle2 = nullptr)
{
    for (const auto& l : lines) {
        if (l.find(needle1) != std::string::npos &&
            (needle2 == nullptr || l.find(needle2) != std::string::npos)) {
            return true;
        }
    }
    return false;
}

bool find_json_field_str(const std::string& content, const char* key, std::string& out)
{
    const std::string needle = std::string("\"") + key + "\"";
    const auto kpos = content.find(needle);
    if (kpos == std::string::npos) {
        return false;
    }
    size_t pos = content.find(':', kpos + needle.size());
    if (pos == std::string::npos) {
        return false;
    }
    pos++;
    while (pos < content.size() && (content[pos] == ' ' || content[pos] == '\t' || content[pos] == '\n' || content[pos] == '\r')) {
        pos++;
    }
    if (pos >= content.size() || content[pos] != '"') {
        return false;
    }
    pos++;
    out.clear();
    while (pos < content.size() && content[pos] != '"') {
        if (content[pos] == '\\' && pos + 1 < content.size()) {
            pos++;
        }
        out.push_back(content[pos++]);
    }
    return pos < content.size() && content[pos] == '"';
}

/* Connect to the MEP-2 observer endpoint described in `dir/<pid>.json`. */
test_sock_t connect_mep2_observer(const std::filesystem::path& dir)
{
    std::filesystem::path desc_path = dir / (std::to_string((int) test_getpid()) + ".json");
    std::ifstream in(desc_path);
    if (!in.is_open()) {
        return TEST_INVALID_SOCK;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

#ifndef _WIN32
    std::string spath;
    if (find_json_field_str(content, "unix", spath) && !spath.empty()) {
        test_sock_t fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd != TEST_INVALID_SOCK) {
            struct sockaddr_un addr;
            memset(&addr, 0, sizeof addr);
            addr.sun_family = AF_UNIX;
            snprintf(addr.sun_path, sizeof addr.sun_path, "%s", spath.c_str());
            if (connect(fd, (struct sockaddr*) &addr, sizeof addr) == 0) {
                set_recv_timeout(fd, 3000);
                return fd;
            }
            test_close_sock(fd);
        }
    }
#endif

    std::string addr_str;
    if (find_json_field_str(content, "tcp", addr_str) && !addr_str.empty()) {
        const auto colon = addr_str.rfind(':');
        if (colon != std::string::npos) {
            const uint16_t port = (uint16_t) atoi(addr_str.substr(colon + 1).c_str());
            test_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
            if (fd != TEST_INVALID_SOCK) {
                struct sockaddr_in addr;
                memset(&addr, 0, sizeof addr);
                addr.sin_family = AF_INET;
                addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                addr.sin_port = htons(port);
                if (connect(fd, (struct sockaddr*) &addr, (int) sizeof addr) == 0) {
                    set_recv_timeout(fd, 3000);
                    return fd;
                }
                test_close_sock(fd);
            }
        }
    }
    return TEST_INVALID_SOCK;
}

struct CHandoffState {
    int calls = 0;
    std::string last_action;
    std::string last_json;
};

int c_handoff_handler(const char* action, const char* action_json, char* reason, int reason_cap, void* user)
{
    auto* st = static_cast<CHandoffState*>(user);
    st->calls++;
    st->last_action = action != nullptr ? action : "";
    st->last_json = action_json != nullptr ? action_json : "";
    if (st->last_json.find("\"fail\":true") != std::string::npos) {
        snprintf(reason, (size_t) reason_cap, "cannot reset right now");
        return -1;
    }
    return 0;
}

bool send_mep3_and_wait_ack(test_sock_t peer, const std::string& cmd_line, std::string& ack_out)
{
    if (!send_all(peer, cmd_line.c_str(), cmd_line.size())) {
        return false;
    }
    set_recv_timeout(peer, 30);
    for (int i = 0; i < 100; i++) {
        host_companion_frame();
        if (recv_line(peer, ack_out)) {
            set_recv_timeout(peer, 3000);
            return true;
        }
        test_sleep_ms(10);
    }
    set_recv_timeout(peer, 3000);
    return false;
}

void run_tests()
{
    namespace fs = std::filesystem;
    const std::string tag = "tgg-mod-mep-" + std::to_string((int) test_getpid());
    const fs::path root = fs::temp_directory_path() / tag;
    const fs::path mep2_dir = root / "mep2";
    const fs::path mod_dir = root / "acme.luau";
    fs::remove_all(root);
    fs::create_directories(mep2_dir);
    fs::create_directories(mod_dir / "scripts");

    /* Write a real Luau view.luau exercising tgg.status + tgg.handoff */
    {
        std::ofstream f(mod_dir / "scripts" / "view.luau");
        f << R"LUAU(
-- Exercise tgg.status.set validation and JSON encoding
assert(tgg.status.set("bad..key", { x = 1 }) == false, "expected .. rejected")
assert(tgg.status.set(".lead", { x = 1 }) == false, "expected leading dot rejected")
assert(tgg.status.set("trail.", { x = 1 }) == false, "expected trailing dot rejected")
assert(tgg.status.set("has space", { x = 1 }) == false, "expected space rejected")
assert(tgg.status.emit("", { x = 1 }) == false, "expected empty event rejected")
assert(tgg.handoff.on("", function() return true end) == false, "expected empty action rejected")
assert(tgg.handoff.on("bad..act", function() return true end) == false, "expected .. action rejected")

-- Reject unsupported JSON values (functions, NaN, Inf, cyclic, mixed tables)
local ok_fn = pcall(function() tgg.status.set("bad", function() end) end)
assert(not ok_fn, "function value must error")
local ok_nan = pcall(function() tgg.status.set("bad", 0 / 0) end)
assert(not ok_nan, "NaN value must error")
local ok_inf = pcall(function() tgg.status.set("bad", math.huge) end)
assert(not ok_inf, "Inf value must error")
local cyc = {}
cyc.self = cyc
local ok_cyc = pcall(function() tgg.status.set("bad", cyc) end)
assert(not ok_cyc, "cyclic table must error")
local ok_mix = pcall(function() tgg.status.set("bad", { 1, a = 2 }) end)
assert(not ok_mix, "mixed table must error")

-- Publish initial state topics (including nil key -> x.mod.acme.luau)
assert(tgg.status.set(nil, { version = 1, active = true }) == true)
assert(tgg.status.set("state", {
	count = 4,
	ratio = 1.5,
	label = "fox \"shine\"\nline2",
	tags = { "a", "b", "c" },
	empty = {},
}) == true)

-- Register MEP-3 handoff action
assert(tgg.handoff.on("trigger", function(payload)
	if payload.mode == "ok_true" then
		assert(payload.kind == "x.mod.acme.luau.trigger")
		assert(payload.nested.flag == true)
		assert(payload.nested.items[1] == 10 and payload.nested.items[2] == 20)
		assert(payload.text == "hi \"there\"\n✓")
		assert(tgg.status.emit("triggered", { by = "luau", n = payload.nested.items[2] }) == true)
		return true
	elseif payload.mode == "ok_nil" then
		assert(tgg.status.emit("ping") == true)
		return nil
	elseif payload.mode == "clear_state" then
		assert(tgg.status.set("state", nil) == true)
		return true
	elseif payload.mode == "reject" then
		return false, "not in match"
	elseif payload.mode == "error" then
		error("luau boom")
	end
	return false, "unknown mode"
end) == true)
)LUAU";
    }

    host_script_mep_init();

    /* Load and start the Luau script BEFORE host_companion_init() */
    tgg_script_opened opened = {};
    tgg_script_open(3, "acme.luau", mod_dir.string().c_str(), &opened);
    CHECK(!opened.gameplay);
    CHECK(opened.refused[0] == '\0');
    if (opened.refused[0] != '\0') {
        fprintf(stderr, "script open refused: %s\n", opened.refused);
    }
    char why[256] = "";
    CHECK(tgg_script_start(3, why, sizeof why));
    if (why[0] != '\0') {
        fprintf(stderr, "script start failed: %s\n", why);
    }
    tgg_script_init(3);

    /* Exercise C API validation & pre-init registration */
    CHECK(tgg_status_set_(&g_unknown_self, "x", "{}") == -1);
    CHECK(tgg_status_emit_(&g_unknown_self, "x", "{}") == -1);
    CHECK(tgg_handoff_register_(&g_unknown_self, "x", c_handoff_handler, nullptr) == -1);

    CHECK(tgg_status_set_(&g_mod_a_self, "a..b", "{}") == -1);
    CHECK(tgg_status_set_(&g_mod_a_self, ".a", "{}") == -1);
    CHECK(tgg_status_set_(&g_mod_a_self, "a.", "{}") == -1);
    CHECK(tgg_status_set_(&g_mod_a_self, "a b", "{}") == -1);
    CHECK(tgg_status_set_(&g_mod_a_self, "ok", "{invalid") == -1);
    CHECK(tgg_status_emit_(&g_mod_a_self, "", "{}") == -1);
    CHECK(tgg_status_emit_(&g_mod_a_self, nullptr, "{}") == -1);
    CHECK(tgg_status_emit_(&g_mod_a_self, "ev", "{invalid") == -1);
    std::string too_long(130, 'a');
    CHECK(tgg_status_set_(&g_mod_a_self, too_long.c_str(), "{}") == -1);
    CHECK(tgg_handoff_register_(&g_mod_a_self, "", c_handoff_handler, nullptr) == -1);
    CHECK(tgg_handoff_register_(&g_mod_a_self, "bad..act", c_handoff_handler, nullptr) == -1);

    /* Set initial C topics before host_companion_init() -> must replay on connect */
    CHECK(tgg_status_set_(&g_mod_a_self, "counter", "{\"count\":4,\"percent\":62}") == 0);
    CHECK(tgg_status_set_(&g_mod_a_self, nullptr, "{\"ready\":true}") == 0);
    /* Cross-mod protection: mod "acme" cannot overwrite "acme.combo"'s topic via key "combo.counter" */
    CHECK(tgg_status_set_(&g_mod_prefix_self, "combo.counter", "{\"hijack\":true}") == -1);
    CHECK(tgg_status_set_(&g_mod_prefix_self, "combo.counter", nullptr) == -1);

    CHandoffState c_state;
    CHECK(tgg_handoff_register_(&g_mod_a_self, "reset", c_handoff_handler, &c_state) == 0);
    /* Cross-mod protection on handoff registration */
    CHECK(tgg_handoff_register_(&g_mod_prefix_self, "combo.reset", c_handoff_handler, &c_state) == -1);

    /* Start a loopback TCP listener for MEP-3 outbound host connection */
    const char* tok = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
    test_sock_t listener = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(listener != TEST_INVALID_SOCK);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    CHECK(bind(listener, (struct sockaddr*) &addr, (int) sizeof addr) == 0);
    CHECK(listen(listener, 1) == 0);
    socklen_t alen = (socklen_t) sizeof addr;
    CHECK(getsockname(listener, (struct sockaddr*) &addr, &alen) == 0);
    const uint16_t port = ntohs(addr.sin_port);
    CHECK(port != 0);

    char mep3_env[256];
    snprintf(mep3_env, sizeof mep3_env, "tcp://127.0.0.1:%u#%s", (unsigned) port, tok);
    test_setenv("MELEE_STATUS_DISABLE", "0");
    test_setenv("MELEE_STATUS_DIR", mep2_dir.string().c_str());
    test_setenv("MEP3_HANDOFF", mep3_env);

    host_companion_init();

    /* Accept MEP-3 controller peer & verify Hello advertises mod capabilities */
    test_sock_t mep3_peer = accept(listener, nullptr, nullptr);
    CHECK(mep3_peer != TEST_INVALID_SOCK);
    set_recv_timeout(mep3_peer, 3000);
    host_companion_frame();

    std::string hello_line;
    CHECK(recv_line(mep3_peer, hello_line));
    CHECK(hello_line.find("\"type\":\"hello\"") != std::string::npos);
    CHECK(hello_line.find("\"x.mod.acme.combo.reset\"") != std::string::npos);
    CHECK(hello_line.find("\"x.mod.acme.luau.trigger\"") != std::string::npos);

    /* Authenticate MEP-3 controller */
    char ctrl_hello[512];
    snprintf(ctrl_hello, sizeof ctrl_hello,
             "{\"schema\":\"mep.handoff/1\",\"type\":\"hello\",\"protocol_version\":1,"
             "\"token\":\"%s\",\"client\":{\"name\":\"test-ctrl\",\"version\":\"0.1.0\"},"
             "\"capabilities\":[]}\n",
             tok);
    CHECK(send_all(mep3_peer, ctrl_hello, strlen(ctrl_hello)));

    /* Connect MEP-2 observer 1 and verify replay of C + Luau custom topics */
    test_sock_t obs1 = connect_mep2_observer(mep2_dir);
    CHECK(obs1 != TEST_INVALID_SOCK);
    auto initial = drain_lines(obs1, 8);
    CHECK(any_contains(initial, "\"type\":\"hello\""));
    CHECK(any_contains(initial, "\"topic\":\"x.mod.acme.combo.counter\"", "\"count\":4"));
    CHECK(any_contains(initial, "\"topic\":\"x.mod.acme.combo\"", "\"ready\":true"));
    CHECK(any_contains(initial, "\"topic\":\"x.mod.acme.luau\"", "\"active\":true"));
    CHECK(any_contains(initial, "\"topic\":\"x.mod.acme.luau.state\"", "\"tags\":[\"a\",\"b\",\"c\"]"));
    CHECK(any_contains(initial, "\"topic\":\"x.mod.acme.luau.state\"", "\"label\":\"fox \\\"shine\\\"\\nline2\""));

    /* Live C status emit (with data and with NULL -> {}) */
    CHECK(tgg_status_emit_(&g_mod_a_self, "pb", "{\"seconds\":12.4}") == 0);
    CHECK(tgg_status_emit_(&g_mod_a_self, "ding", nullptr) == 0);
    auto live_c = drain_lines(obs1, 6);
    CHECK(any_contains(live_c, "\"name\":\"x.mod.acme.combo.pb\"", "\"seconds\":12.4"));
    CHECK(any_contains(live_c, "\"name\":\"x.mod.acme.combo.ding\"", "\"data\":{}"));

    /* Dispatch MEP-3 commands to C handler: OK and REJECTED */
    std::string ack;
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c1\","
        "\"need\":[\"x.mod.acme.combo.reset\"],"
        "\"action\":{\"kind\":\"x.mod.acme.combo.reset\",\"slot\":2}}\n",
        ack));
    CHECK(ack.find("\"id\":\"c1\"") != std::string::npos);
    CHECK(ack.find("\"ok\":true") != std::string::npos);
    CHECK(c_state.calls == 1);
    CHECK(c_state.last_action == "reset");
    CHECK(c_state.last_json.find("\"slot\":2") != std::string::npos);

    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c2\","
        "\"need\":[\"x.mod.acme.combo.reset\"],"
        "\"action\":{\"kind\":\"x.mod.acme.combo.reset\",\"fail\":true}}\n",
        ack));
    CHECK(ack.find("\"id\":\"c2\"") != std::string::npos);
    CHECK(ack.find("\"ok\":false") != std::string::npos);
    CHECK(ack.find("cannot reset right now") != std::string::npos);

    /* Dispatch MEP-3 commands to Luau handler: true, nil, false+reason, error */
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"l1\","
        "\"need\":[\"x.mod.acme.luau.trigger\"],"
        "\"action\":{\"kind\":\"x.mod.acme.luau.trigger\",\"mode\":\"ok_true\","
        "\"nested\":{\"flag\":true,\"items\":[10,20]},"
        "\"text\":\"hi \\\"there\\\"\\n\\u2713\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"l1\"") != std::string::npos);
    CHECK(ack.find("\"ok\":true") != std::string::npos);

    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"l2\","
        "\"need\":[\"x.mod.acme.luau.trigger\"],"
        "\"action\":{\"kind\":\"x.mod.acme.luau.trigger\",\"mode\":\"ok_nil\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"l2\"") != std::string::npos);
    CHECK(ack.find("\"ok\":true") != std::string::npos);

    auto live_luau = drain_lines(obs1, 6);
    CHECK(any_contains(live_luau, "\"name\":\"x.mod.acme.luau.triggered\"", "\"n\":20"));
    CHECK(any_contains(live_luau, "\"name\":\"x.mod.acme.luau.ping\"", "\"data\":{}"));

    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"l3\","
        "\"need\":[\"x.mod.acme.luau.trigger\"],"
        "\"action\":{\"kind\":\"x.mod.acme.luau.trigger\",\"mode\":\"reject\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"l3\"") != std::string::npos);
    CHECK(ack.find("\"ok\":false") != std::string::npos);
    CHECK(ack.find("not in match") != std::string::npos);

    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"l4\","
        "\"need\":[\"x.mod.acme.luau.trigger\"],"
        "\"action\":{\"kind\":\"x.mod.acme.luau.trigger\",\"mode\":\"error\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"l4\"") != std::string::npos);
    CHECK(ack.find("\"ok\":false") != std::string::npos);
    CHECK(ack.find("luau boom") != std::string::npos);

    /* Clear topics (C NULL + Luau nil via subsequent Luau command after error!) */
    CHECK(tgg_status_set_(&g_mod_a_self, "counter", nullptr) == 0);
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"l5\","
        "\"need\":[\"x.mod.acme.luau.trigger\"],"
        "\"action\":{\"kind\":\"x.mod.acme.luau.trigger\",\"mode\":\"clear_state\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"l5\"") != std::string::npos);
    CHECK(ack.find("\"ok\":true") != std::string::npos);

    /* Core action (focus) must still work and never be intercepted by mods */
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"f1\","
        "\"need\":[\"focus\"],\"action\":{\"kind\":\"focus\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"f1\"") != std::string::npos);
    CHECK(ack.find("\"ok\":true") != std::string::npos);

    /* Unadvertised mod capability must be rejected fail-closed */
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"u1\","
        "\"need\":[\"x.mod.acme.combo.nope\"],"
        "\"action\":{\"kind\":\"x.mod.acme.combo.nope\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"u1\"") != std::string::npos);
    CHECK(ack.find("\"ok\":false") != std::string::npos);
    CHECK(ack.find("unsupported_need") != std::string::npos);

    /* Fresh observer 2 must NOT receive cleared topics, but MUST still receive non-cleared ones */
    test_sock_t obs2 = connect_mep2_observer(mep2_dir);
    CHECK(obs2 != TEST_INVALID_SOCK);
    auto replay2 = drain_lines(obs2, 8);
    CHECK(any_contains(replay2, "\"topic\":\"x.mod.acme.combo\"", "\"ready\":true"));
    CHECK(any_contains(replay2, "\"topic\":\"x.mod.acme.luau\"", "\"active\":true"));
    CHECK(!any_contains(replay2, "\"topic\":\"x.mod.acme.combo.counter\""));
    CHECK(!any_contains(replay2, "\"topic\":\"x.mod.acme.luau.state\""));

    /* Cleanup on mod unload clears both custom topics and handoff handlers */
    host_companion_clear_mod("acme.combo");
    CHECK(send_mep3_and_wait_ack(
        mep3_peer,
        "{\"schema\":\"mep.handoff/1\",\"type\":\"command\",\"id\":\"c3\","
        "\"need\":[\"x.mod.acme.combo.reset\"],"
        "\"action\":{\"kind\":\"x.mod.acme.combo.reset\"}}\n",
        ack));
    CHECK(ack.find("\"id\":\"c3\"") != std::string::npos);
    CHECK(ack.find("\"ok\":false") != std::string::npos);
    CHECK(ack.find("unsupported") != std::string::npos);

    test_sock_t obs3 = connect_mep2_observer(mep2_dir);
    CHECK(obs3 != TEST_INVALID_SOCK);
    auto replay3 = drain_lines(obs3, 6);
    CHECK(!any_contains(replay3, "\"topic\":\"x.mod.acme.combo\""));
    CHECK(any_contains(replay3, "\"topic\":\"x.mod.acme.luau\"", "\"active\":true"));

    test_close_sock(obs1);
    test_close_sock(obs2);
    test_close_sock(obs3);
    test_close_sock(mep3_peer);
    test_close_sock(listener);
    host_companion_close();
    host_script_mep_reset();
    test_setenv("MELEE_STATUS_DIR", nullptr);
    test_setenv("MEP3_HANDOFF", nullptr);
    std::error_code ec;
    fs::remove_all(root, ec);
}

} // namespace

int main()
{
#ifdef _WIN32
    WSADATA wsa;
    CHECK(WSAStartup(MAKEWORD(2, 2), &wsa) == 0);
#endif
    run_tests();
#ifdef _WIN32
    WSACleanup();
#endif
    if (g_failures > 0) {
        fprintf(stderr, "mod-mep: %d failure(s)\n", g_failures);
        return 1;
    }
    return 0;
}
