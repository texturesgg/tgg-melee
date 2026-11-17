/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The lister (script_list.h): walks a file's syntax tree and lists every
 * tgg name, event and require it uses, refusing what would hide a use from
 * the list or keep changing data outside `state`.
 */
#include "script_list.h"

#include "Luau/Allocator.h"
#include "Luau/Ast.h"
#include "Luau/Lexer.h"
#include "Luau/Parser.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace tgg_script {

const std::vector<Call>& calls()
{
    static const std::vector<Call> k_calls = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where) {#kind, name, c_name, side, gameplay, since, where},
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since)
#define TGG_SCRIPT_CONST(name, value, side, since)
#define TGG_SCRIPT_FLOAT(name)
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest)
#define TGG_SCRIPT_FIELD(name, since)
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
    };
    return k_calls;
}

const std::vector<Event>& events()
{
    static const std::vector<Event> k_events = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where)
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since) {name, side, changeable != 0, gameplay != 0, since},
#define TGG_SCRIPT_CONST(name, value, side, since)
#define TGG_SCRIPT_FLOAT(name)
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest)
#define TGG_SCRIPT_FIELD(name, since)
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
        /* The port's own, where a C mod's TGG_INIT runs: once, after the settings are read */
        {"init", "view", false, false, "1.0"},
        /* tgg.post's values, given to view.luau once each is final (script.cpp) */
        {"posted", "view", false, false, "1.0"},
    };
    return k_events;
}

const std::vector<Const>& consts()
{
    static const std::vector<Const> k_consts = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where)
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since)
#define TGG_SCRIPT_CONST(name, value, side, since) {name, (double) (value), side, since},
#define TGG_SCRIPT_FLOAT(name)
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest)
#define TGG_SCRIPT_FIELD(name, since)
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
    };
    return k_consts;
}

const std::vector<Handle>& handles()
{
    static const std::vector<Handle> k_handles = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where)
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since)
#define TGG_SCRIPT_CONST(name, value, side, since)
#define TGG_SCRIPT_FLOAT(name)
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest) {name, tag, (double) (lowest), (double) (highest)},
#define TGG_SCRIPT_FIELD(name, since)
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
    };
    return k_handles;
}

/* The reads that give one of the game's 32-bit floats, by field or function name */
static const std::set<std::string>& float_names()
{
    static const std::set<std::string> k_floats = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where)
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since)
#define TGG_SCRIPT_CONST(name, value, side, since)
#define TGG_SCRIPT_FLOAT(name) name,
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest)
#define TGG_SCRIPT_FIELD(name, since)
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
    };
    return k_floats;
}

/* The fields and handle reads a newer minor added, by name: the version a
 * script that names one needs */
static const char* field_since(const char* name)
{
    struct Field {
        const char* name;
        const char* since;
    };
    static const Field k_fields[] = {
#define TGG_SCRIPT_CALL(kind, name, c_name, side, gameplay, since, where)
#define TGG_SCRIPT_EVENT(name, side, changeable, gameplay, since)
#define TGG_SCRIPT_CONST(name, value, side, since)
#define TGG_SCRIPT_FLOAT(name)
#define TGG_SCRIPT_HANDLE(name, tag, lowest, highest)
#define TGG_SCRIPT_FIELD(name, since) {name, since},
#include "script_list.inc"
#undef TGG_SCRIPT_FLOAT
#undef TGG_SCRIPT_CALL
#undef TGG_SCRIPT_EVENT
#undef TGG_SCRIPT_CONST
#undef TGG_SCRIPT_HANDLE
#undef TGG_SCRIPT_FIELD
        {nullptr, nullptr},
    };
    for (const Field* f = k_fields; f->name != nullptr; f++) {
        if (strcmp(f->name, name) == 0) {
            return f->since;
        }
    }
    return nullptr;
}

bool older(const std::string& a, const std::string& b)
{
    unsigned a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    sscanf(a.c_str(), "%u.%u", &a1, &a2);
    sscanf(b.c_str(), "%u.%u", &b1, &b2);
    return a1 != b1 ? a1 < b1 : a2 < b2;
}

const Const* find_const(const std::string& name)
{
    for (const Const& c : consts()) {
        if (name == c.name) {
            return &c;
        }
    }
    return nullptr;
}

const Event* find_event(const std::string& name)
{
    for (const Event& e : events()) {
        if (name == e.name) {
            return &e;
        }
    }
    return nullptr;
}

bool builtin(const std::string& name, bool sim)
{
    if (name == "log" || name == "f32" || name == "state") {
        return true;
    }
    return name == "post" && sim;
}

static const Call* find_call(const std::string& name)
{
    for (const Call& c : calls()) {
        if (name == c.name) {
            return &c;
        }
    }
    return nullptr;
}

static bool is_namespace(const std::string& name)
{
    for (const Call& c : calls()) {
        if (strncmp(c.name, name.c_str(), name.size()) == 0 && c.name[name.size()] == '.' &&
            strcmp(c.kind, "function") == 0) {
            return true;
        }
    }
    for (const Const& c : consts()) {
        if (strncmp(c.name, name.c_str(), name.size()) == 0 && c.name[name.size()] == '.') {
            return true;
        }
    }
    return false;
}

std::string not_source(const std::string& source)
{
    if (source.size() > MAX_SOURCE) {
        return "is over 1 MB";
    }
    /* Luau bytecode starts with its version, a small byte; source never has
     * control characters other than whitespace */
    for (unsigned char c : source) {
        if (c == 0 || (c < 0x20 && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\v')) {
            return "isn't source text (bytecode is refused)";
        }
    }
    return "";
}

namespace {

using namespace Luau;

struct Lister : AstVisitor {
    const std::string& file;
    bool sim;
    Listing* out;
    int depth = 0;
    std::set<const AstExpr*> allowed;          /* uses of tgg that are tgg.<name> */
    std::set<const AstExprIndexName*> handled; /* tgg.<a> inside tgg.<a>.<b> */
    std::set<const AstLocal*> tgg_locals;      /* local tgg = require("@tgg") */
    std::set<const AstExprCall*> tgg_requires;
    std::vector<std::string> handlers;         /* the events whose handler we're inside */

    Lister(const std::string& file, bool sim, Listing* out)
        : file(file)
        , sim(sim)
        , out(out)
    {
    }

    std::string where(const Location& at) const
    {
        return file + ":" + std::to_string(at.begin.line + 1);
    }

    void refuse(const Location& at, const std::string& why)
    {
        out->refusals.push_back(where(at) + ": " + why);
    }

    /* Whether a call the table limits to some events (Call::where) may sit in a
     * handler of event `ev` */
    static bool works_in(const Call* c, const std::string& ev)
    {
        const std::string where = c->where;
        if (where.empty() || where == "sim") {
            return true;
        }
        if (where == "shared") {
            return false;
        }
        size_t start = 0;
        while (start <= where.size()) {
            size_t end = where.find(',', start);
            if (end == std::string::npos) {
                end = where.size();
            }
            if (where.compare(start, end - start, ev) == 0) {
                return true;
            }
            start = end + 1;
        }
        return false;
    }

    /* A call written straight in an event's handler that doesn't work there */
    bool wrong_handler(const Call* c, const Location& at)
    {
        if (!sim || handlers.empty() || works_in(c, handlers.back())) {
            return false;
        }
        std::string where = c->where;
        for (size_t i = 0; (i = where.find(',', i)) != std::string::npos;) {
            where.replace(i, 1, ", ");
            i += 2;
        }
        refuse(at, std::string(strcmp(c->kind, "method") == 0 ? "" : "tgg.") + c->name + " does nothing in " +
                       handlers.back() + ". It works in " +
                       (c->where == std::string("shared") ? "a shared screen's code" : where));
        return true;
    }

    /* The lowest API version the file needs goes up to `since` */
    void raise(const char* since)
    {
        if (since != nullptr && (out->needs.empty() || older(out->needs, since))) {
            out->needs = since;
        }
    }

    void use(const std::string& name, const Location& at)
    {
        bool seen = false;
        for (const Use& u : out->names) {
            seen = seen || u.name == name;
        }
        if (!seen) {
            out->names.push_back({name, file, (int) at.begin.line + 1});
        }
        const Call* c = find_call(name);
        if (c != nullptr) {
            raise(c->since);
        } else if (const Const* k = find_const(name)) {
            raise(k->since);
        }
        if (c != nullptr && (c->gameplay == 1 || (c->gameplay == 2 && sim)) && out->gameplay.empty()) {
            out->gameplay = (strcmp(c->kind, "method") == 0 ? "calls " : "uses tgg.") + name + ", " + where(at);
        }
        if (sim && name == "screen.add" && out->gameplay.empty()) {
            out->gameplay = "adds a shared screen, " + where(at);
        }
    }

    bool side_ok(const char* side) const
    {
        return strcmp(side, "both") == 0 || strcmp(side, sim ? "sim" : "view") == 0;
    }

    std::string only(const char* side) const
    {
        return strcmp(side, "sim") == 0 ? "sim.luau" : "view.luau";
    }

    void event(const std::string& ev, bool change, const Location& at)
    {
        const Event* e = find_event(ev);
        if (e == nullptr) {
            refuse(at, "there's no event " + ev + " for scripts");
            return;
        }
        if (strcmp(e->side, sim ? "sim" : "view") != 0) {
            refuse(at, ev + " is watched from " + only(e->side));
            return;
        }
        if (change && !e->changeable) {
            refuse(at, ev + " has nothing to change, so watch it with tgg.on." + ev);
            return;
        }
        raise(e->since);
        (change ? out->change : out->on).push_back({ev, file, (int) at.begin.line + 1});
        if (change && e->gameplay && out->gameplay.empty()) {
            out->gameplay = "changes " + ev + ", " + where(at);
        }
    }

    void name(const std::string& path, const Location& at)
    {
        const size_t dot = path.find('.');
        const std::string first = path.substr(0, dot);
        if (first == "on" || first == "change") {
            if (dot == std::string::npos) {
                refuse(at, "tgg." + path + " is used as tgg." + path + ".<event>, so the port can list the events");
            } else {
                event(path.substr(dot + 1), first == "change", at);
            }
            return;
        }
        if (dot == std::string::npos && builtin(path, sim)) {
            use(path, at);
            return;
        }
        if (path == "post") {
            refuse(at, "tgg.post is for " + only("sim") + " and what it requires");
            return;
        }
        if (first == "settings") {
            /* The manifest's settings: the port checks the keys when it starts the script */
            if (dot == std::string::npos) {
                refuse(at, "tgg.settings is used as tgg.settings.<key>, so the port can list what the script uses");
            } else {
                use(path, at);
            }
            return;
        }
        const Call* c = find_call(path);
        if (c != nullptr && strcmp(c->kind, "function") == 0) {
            if (!side_ok(c->side)) {
                refuse(at, "tgg." + path + " is for " + only(c->side) + " and what it requires");
                return;
            }
            wrong_handler(c, at);
            use(path, at);
            return;
        }
        if (const Const* k = find_const(path)) {
            if (!side_ok(k->side)) {
                refuse(at, "tgg." + path + " is for " + only(k->side) + " and what it requires");
                return;
            }
            use(path, at);
            return;
        }
        if (dot == std::string::npos && is_namespace(path)) {
            refuse(at, "tgg." + path + " is used as tgg." + path + ".<name>, so the port can list what the script uses");
            return;
        }
        refuse(at, "there's no tgg." + path);
    }

    /* tgg itself: the global, or the local require("@tgg") gave */
    const AstExpr* tgg_expr(AstExpr* e) const
    {
        if (const AstExprGlobal* g = e->as<AstExprGlobal>()) {
            return strcmp(g->name.value, "tgg") == 0 ? g : nullptr;
        }
        if (const AstExprLocal* l = e->as<AstExprLocal>()) {
            return tgg_locals.count(l->local) != 0 ? l : nullptr;
        }
        return nullptr;
    }

    bool visit(AstExprFunction* node) override
    {
        depth++;
        node->body->visit(this);
        depth--;
        return false;
    }

    /* "fighter.x", "tgg.stage.camera_left": a chain of names as written, or "" */
    static std::string path_of(const AstExpr* e)
    {
        if (const AstExprLocal* l = e->as<AstExprLocal>()) {
            return l->local->name.value;
        }
        if (const AstExprGlobal* g = e->as<AstExprGlobal>()) {
            return g->name.value;
        }
        if (const AstExprIndexName* i = e->as<AstExprIndexName>()) {
            const std::string inner = path_of(i->expr);
            return inner.empty() ? "" : inner + i->op + i->index.value;
        }
        return "";
    }

    /* A read that gives one of the game's floats: a field, or a call, by its name */
    static bool float_read(const AstExpr* e, std::string* shown)
    {
        const AstExprCall* call = e->as<AstExprCall>();
        const AstExprIndexName* i = (call != nullptr ? call->func : e)->as<AstExprIndexName>();
        if (i == nullptr || float_names().count(i->index.value) == 0) {
            return false;
        }
        const std::string path = path_of(i);
        *shown = (path.empty() ? std::string(i->index.value) : path) + (call != nullptr ? "()" : "");
        return true;
    }

    /* A number written in the source that a 32-bit float can't hold exactly */
    static bool inexact(const AstExpr* e, double* v)
    {
        double sign = 1;
        if (const AstExprUnary* u = e->as<AstExprUnary>(); u != nullptr && u->op == AstExprUnary::Op::Minus) {
            e = u->expr;
            sign = -1;
        }
        const AstExprConstantNumber* n = e->as<AstExprConstantNumber>();
        if (n == nullptr) {
            return false;
        }
        *v = sign * n->value;
        return (double) (float) *v != *v;
    }

    /* The game compares its floats with floats: fighter.x < 0.8 in C is against 0.8f. A
     * warning, since a double can be what the script means. */
    bool visit(AstExprBinary* node) override
    {
        switch (node->op) {
        case AstExprBinary::CompareEq:
        case AstExprBinary::CompareNe:
        case AstExprBinary::CompareLt:
        case AstExprBinary::CompareLe:
        case AstExprBinary::CompareGt:
        case AstExprBinary::CompareGe:
            break;
        default:
            return true;
        }
        double v;
        std::string shown;
        if ((float_read(node->left, &shown) && inexact(node->right, &v)) ||
            (float_read(node->right, &shown) && inexact(node->left, &v))) {
            char num[32];
            for (int digits = 1; digits <= 17; digits++) {
                snprintf(num, sizeof num, "%.*g", digits, v);
                if (strtod(num, nullptr) == v) {
                    break;
                }
            }
            out->warnings.push_back(where(node->location) + ": " + shown + " is a 32-bit float, but " + num +
                                    " isn't exact in 32 bits. Write tgg.f32(" + num +
                                    ") to compare the way the game does");
        }
        return true;
    }

    bool visit(AstExprIndexName* node) override
    {
        /* .name on anything: a field or handle read a newer minor added counts */
        raise(field_since(node->index.value));
        if (handled.count(node) != 0) {
            return true;
        }
        if (AstExprIndexName* inner = node->expr->as<AstExprIndexName>()) {
            if (const AstExpr* g = tgg_expr(inner->expr)) {
                handled.insert(inner);
                allowed.insert(g);
                name(std::string(inner->index.value) + "." + node->index.value, node->location);
                return true;
            }
        }
        if (const AstExpr* g = tgg_expr(node->expr)) {
            allowed.insert(g);
            name(node->index.value, node->location);
        }
        return true;
    }

    bool visit(AstExprGlobal* node) override
    {
        const char* n = node->name.value;
        if (strcmp(n, "tgg") == 0 && allowed.count(node) == 0) {
            refuse(node->location, "tgg is used only as tgg.<name>, so the port can list what the script uses");
        } else if (strcmp(n, "_G") == 0 || strcmp(n, "getfenv") == 0 || strcmp(n, "setfenv") == 0) {
            refuse(node->location, std::string(n) + " isn't there for scripts");
        } else if (strcmp(n, "require") == 0 && allowed.count(node) == 0) {
            refuse(node->location, "require is called as require(\"./file\")");
        }
        return true;
    }

    bool visit(AstExprLocal* node) override
    {
        if (tgg_locals.count(node->local) != 0 && allowed.count(node) == 0) {
            refuse(node->location, std::string(node->local->name.value) +
                                       " is used only as " + node->local->name.value +
                                       ".<name>, so the port can list what the script uses");
        }
        return true;
    }

    static bool literal(AstExpr* e, std::string* out)
    {
        const AstExprConstantString* s = e->as<AstExprConstantString>();
        if (s == nullptr) {
            return false;
        }
        out->assign(s->value.data, s->value.size);
        return true;
    }

    static bool is_require(AstExpr* e, std::string* path)
    {
        const AstExprCall* call = e->as<AstExprCall>();
        const AstExprGlobal* g = call != nullptr ? call->func->as<AstExprGlobal>() : nullptr;
        return g != nullptr && strcmp(g->name.value, "require") == 0 && call->args.size == 1 &&
               literal(call->args.data[0], path);
    }

    bool visit(AstStatLocal* node) override
    {
        for (size_t i = 0; i < node->vars.size && i < node->values.size; i++) {
            std::string path;
            if (is_require(node->values.data[i], &path) && path == "@tgg") {
                tgg_locals.insert(node->vars.data[i]);
                tgg_requires.insert(node->values.data[i]->as<AstExprCall>());
            }
        }
        return true;
    }

    bool visit(AstExprCall* node) override
    {
        if (AstExprIndexName* f = node->func->as<AstExprIndexName>()) {
            if (node->self && tgg_expr(f->expr) == nullptr) {
                /* obj:set_x(...): any handle's write by that name */
                const std::string method = std::string(":") + f->index.value;
                std::vector<const Call*> found;
                for (const Call& c : calls()) {
                    const std::string n = c.name;
                    if (strcmp(c.kind, "method") == 0 && n.size() > method.size() &&
                        n.compare(n.size() - method.size(), method.size(), method) == 0) {
                        if (side_ok(c.side)) {
                            found.push_back(&c);
                            use(n, node->location);
                        }
                    }
                }
                /* Refused when no handle's method by that name works in this handler */
                bool works = found.empty();
                for (const Call* c : found) {
                    works = works || handlers.empty() || works_in(c, handlers.back());
                }
                if (!works && sim) {
                    wrong_handler(found.front(), node->location);
                }
            }
            /* tgg.on.<event>(function ... end): calls inside are in that event's handler */
            AstExprIndexName* ns = f->expr->as<AstExprIndexName>();
            if (!node->self && ns != nullptr && tgg_expr(ns->expr) != nullptr &&
                (strcmp(ns->index.value, "on") == 0 || strcmp(ns->index.value, "change") == 0)) {
                node->func->visit(this);
                for (AstExpr* arg : node->args) {
                    if (AstExprFunction* fn = arg->as<AstExprFunction>()) {
                        handlers.push_back(f->index.value);
                        fn->visit(this);
                        handlers.pop_back();
                    } else {
                        arg->visit(this);
                    }
                }
                return false;
            }
        }
        if (const AstExprGlobal* g = node->func->as<AstExprGlobal>()) {
            if (strcmp(g->name.value, "require") == 0) {
                allowed.insert(g);
                std::string path;
                if (node->args.size == 1 && literal(node->args.data[0], &path) && path == "@tgg") {
                    if (tgg_requires.count(node) == 0) {
                        refuse(node->location, "keep require(\"@tgg\") in a local, like local tgg = require(\"@tgg\")");
                    }
                } else if (node->args.size != 1 || !literal(node->args.data[0], &path) || path.compare(0, 2, "./") != 0 ||
                           path.find('/', 2) != std::string::npos || path.find('\\') != std::string::npos ||
                           path.size() == 2 || path.find("..") != std::string::npos) {
                    refuse(node->location, "require takes \"./file\", a file beside it in scripts/, or \"@tgg\"");
                } else {
                    out->requires_.push_back({path, file, (int) node->location.begin.line + 1});
                }
            }
        }
        return true;
    }

    void target(AstExpr* var)
    {
        if (AstExprGlobal* g = var->as<AstExprGlobal>()) {
            allowed.insert(g);
            refuse(var->location, std::string("assigns to the global ") + g->name.value + ". Make it a local.");
        } else if (AstExprLocal* l = var->as<AstExprLocal>()) {
            if (tgg_locals.count(l->local) != 0) {
                allowed.insert(l);
                refuse(var->location, std::string("assigns to ") + l->local->name.value + ", which is tgg");
            } else if (sim && depth > 0 && l->local->functionDepth == 0) {
                refuse(var->location, std::string("changes the top-level variable ") + l->local->name.value +
                                          " from a function. In sim scripts, data that changes goes in state.");
            }
        }
    }

    bool visit(AstStatAssign* node) override
    {
        for (AstExpr* var : node->vars) {
            target(var);
        }
        return true;
    }

    bool visit(AstStatCompoundAssign* node) override
    {
        target(node->var);
        return true;
    }

    bool visit(AstStatFunction* node) override
    {
        if (AstExprGlobal* g = node->name->as<AstExprGlobal>()) {
            allowed.insert(g);
            refuse(node->location, std::string("function ") + g->name.value + " is a global. Make it a local function.");
        }
        return true;
    }
};

} // namespace

void list(const std::string& file, const std::string& source, bool sim, Listing* out)
{
    const std::string bad = not_source(source);
    if (!bad.empty()) {
        out->refusals.push_back(file + " " + bad);
        return;
    }
    Luau::Allocator allocator;
    Luau::AstNameTable names(allocator);
    Luau::ParseResult parsed = Luau::Parser::parse(source.data(), source.size(), names, allocator);
    if (!parsed.errors.empty()) {
        const Luau::ParseError& e = parsed.errors.front();
        out->refusals.push_back(file + ":" + std::to_string(e.getLocation().begin.line + 1) + ": " + e.getMessage());
        return;
    }
    Lister lister(file, sim, out);
    parsed.root->visit(&lister);
}

} // namespace tgg_script
