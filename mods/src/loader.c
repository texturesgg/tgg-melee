/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The mod loader (tgg_mods.h has the steps the host runs).
 *
 * Each folder of the mods directory holding a manifest.json is a mod, named
 * by its id. Folders starting with a dot are skipped, which is how a mod is
 * turned off. Modules built into the executable (tgg/builtin.h) are mods
 * too: they register first, then go through every step below like any
 * other. A mod's library is read twice: once from the file, before
 * anything of it runs, to check its records (the "tggdecls" section) against
 * this build, and once loaded, to call into it. Mods load in id order,
 * bytewise, except that a mod loads after every mod it depends on.
 */
#include "platform.h"
#include "tgg/builtin.h"
#include "tgg_mods.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TGG_MANIFEST_MAX (64 * 1024)
#define TGG_LIB_MAX (64 * 1024 * 1024)
#define TGG_ID_MAX 64
#define TGG_MANIFEST_API "tgg-melee/0"

typedef struct dep {
    char id[TGG_ID_MAX + 1];
    char range[64];
} dep;

typedef struct mod {
    char id[TGG_ID_MAX + 1];
    char version[64];
    char* path;
    char* lib; /* the library's path, or NULL for a mod of files alone */
    /* Netplay class: a counted mod is part of the mod-set id (see classify) */
    bool counted;
    const char* why_counted; /* a literal, or why_buf, or NULL while free */
    char why_buf[200];       /* the host's reason for a counted file */
    char free_note[64];      /* what the host found that kept a mod free, or "" */
    char needed_by[TGG_ID_MAX + 1]; /* for a counted dependency */
    bool builtin;      /* compiled into the executable: no library, no folder */
    const char* self;  /* a built-in module's address for tgg_log */
    char* refused; /* why, or NULL */
    char* warning; /* the last thing the mod's records got a warning for, or NULL */
    dep* deps;
    int n_deps;
    /* The records as the file holds them; pointers are not relocated. */
    tgg_decl* records;
    int n_records;
    uint64_t records_addr; /* where the section loads, relative to the base */
    uint8_t** pads;        /* per record: the hooked function's pad */
    uint8_t lib_sha256[32];
    /* Once loaded */
    void* handle;
    const tgg_decl* live;
    uintptr_t base;
    bool loaded;
} mod;

static mod* g_mods;
static int g_n_mods;
static int* g_order;
static int g_n_order;
static bool g_skippable;
int tgg_skipped_mod = -1;
static tgg_state_region* g_state;
static int g_n_state;
static bool g_resim;

typedef struct counted_file {
    char* path;
    uint8_t sha256[32];
} counted_file;
static counted_file* g_files;
static int g_n_files;

static void* xrealloc(void* p, size_t n)
{
    p = realloc(p, n != 0 ? n : 1);
    if (p == NULL) {
        abort();
    }
    return p;
}

static char* xstrdup(const char* s)
{
    char* d = strdup(s);
    if (d == NULL) {
        abort();
    }
    return d;
}

/* printf into a new string. */
static char* xasprintf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
static char* xasprintf(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char* s = n >= 0 ? malloc((size_t) n + 1) : NULL;
    if (s == NULL) {
        abort();
    }
    va_start(ap, fmt);
    vsnprintf(s, (size_t) n + 1, fmt, ap);
    va_end(ap);
    return s;
}

/* Equal, ignoring ASCII case. */
static bool equal_nocase(const char* a, const char* b)
{
    for (; *a != '\0' && *b != '\0'; a++, b++) {
        const char x = *a >= 'A' && *a <= 'Z' ? (char) (*a + 32) : *a;
        const char y = *b >= 'A' && *b <= 'Z' ? (char) (*b + 32) : *b;
        if (x != y) {
            return false;
        }
    }
    return *a == *b;
}

void tgg_mods_log(const char* fmt, ...)
{
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    printf("mods: %s\n", msg);
}

/* ---- The API mods call ------------------------------------------------------ */

int tgg_resim(void)
{
    return g_resim;
}

void tgg_mods_set_resim(bool resim)
{
    g_resim = resim;
}

/* The loaded mod whose library holds addr, or NULL. */
static const mod* mod_at(const void* addr)
{
    for (int i = 0; i < g_n_mods; i++) {
        if (g_mods[i].builtin && g_mods[i].self == addr) {
            return &g_mods[i];
        }
    }
    const uintptr_t base = tgg_plat_module_of(addr);
    for (int i = 0; base != 0 && i < g_n_mods; i++) {
        if (g_mods[i].loaded && g_mods[i].base == base) {
            return &g_mods[i];
        }
    }
    return NULL;
}

void tgg_log_(const void* self, const char* fmt, ...)
{
    if (g_resim) {
        return;
    }
    const mod* m = mod_at(self);
    char msg[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    printf("%s: %s\n", m != NULL ? m->id : "mod", msg);
}

/* ---- Manifests --------------------------------------------------------------
 * A JSON reader for the fields the loader needs: top-level strings, and the
 * "depends" object of strings. Every other value is skipped. */

typedef struct {
    const char* p;
    const char* end;
} json;

static void json_ws(json* j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) {
        j->p++;
    }
}

/* Reads a string; out may be NULL to skip it. Escapes are decoded except
 * \u, which becomes '?'. */
static int json_string(json* j, char* out, size_t cap)
{
    if (j->p >= j->end || *j->p != '"') {
        return -1;
    }
    j->p++;
    size_t n = 0;
    while (j->p < j->end && *j->p != '"') {
        char c = *j->p++;
        if (c == '\\') {
            if (j->p >= j->end) {
                return -1;
            }
            c = *j->p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u':
                if (j->end - j->p < 4) {
                    return -1;
                }
                j->p += 4;
                c = '?';
                break;
            default: break; /* \" \\ \/ */
            }
        }
        if (out != NULL) {
            if (n + 1 >= cap) {
                return -1;
            }
            out[n++] = c;
        }
    }
    if (j->p >= j->end) {
        return -1;
    }
    j->p++;
    if (out != NULL) {
        out[n] = '\0';
    }
    return 0;
}

static int json_skip(json* j)
{
    json_ws(j);
    if (j->p >= j->end) {
        return -1;
    }
    if (*j->p == '"') {
        return json_string(j, NULL, 0);
    }
    if (*j->p == '{' || *j->p == '[') {
        int depth = 0;
        while (j->p < j->end) {
            if (*j->p == '"') {
                if (json_string(j, NULL, 0) != 0) {
                    return -1;
                }
                continue;
            }
            if (*j->p == '{' || *j->p == '[') {
                depth++;
            } else if (*j->p == '}' || *j->p == ']') {
                if (--depth == 0) {
                    j->p++;
                    return 0;
                }
            }
            j->p++;
        }
        return -1;
    }
    while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']' &&
           *j->p != ' ' && *j->p != '\n' && *j->p != '\r' && *j->p != '\t') {
        j->p++;
    }
    return 0;
}

typedef struct {
    char api[32];
    char id[TGG_ID_MAX + 2];
    char version[64];
    char entry[128];
    bool has_netplay; /* the removed field: refused */
    dep* deps;
    int n_deps;
} manifest;

/* Calls field(key) for each member of the object at j->p; field reads the
 * value or returns 1 to have it skipped. */
static int json_object(json* j, int (*field)(json* j, const char* key, void* user), void* user)
{
    json_ws(j);
    if (j->p >= j->end || *j->p != '{') {
        return -1;
    }
    j->p++;
    for (;;) {
        json_ws(j);
        if (j->p < j->end && *j->p == '}') {
            j->p++;
            return 0;
        }
        char key[128];
        if (json_string(j, key, sizeof key) != 0) {
            return -1;
        }
        json_ws(j);
        if (j->p >= j->end || *j->p != ':') {
            return -1;
        }
        j->p++;
        json_ws(j);
        const int rc = field(j, key, user);
        if (rc < 0 || (rc > 0 && json_skip(j) != 0)) {
            return -1;
        }
        json_ws(j);
        if (j->p < j->end && *j->p == ',') {
            j->p++;
        } else if (j->p < j->end && *j->p == '}') {
            j->p++;
            return 0;
        } else {
            return -1;
        }
    }
}

static int depends_field(json* j, const char* key, void* user)
{
    manifest* m = user;
    if (j->p >= j->end || *j->p != '"' || strlen(key) > TGG_ID_MAX) {
        return -1;
    }
    m->deps = xrealloc(m->deps, (size_t) (m->n_deps + 1) * sizeof *m->deps);
    dep* d = &m->deps[m->n_deps++];
    snprintf(d->id, sizeof d->id, "%s", key);
    return json_string(j, d->range, sizeof d->range);
}

static int manifest_field(json* j, const char* key, void* user)
{
    manifest* m = user;
    char* field = NULL;
    size_t cap = 0;
    if (strcmp(key, "depends") == 0) {
        return json_object(j, depends_field, m);
    } else if (strcmp(key, "api") == 0) {
        field = m->api, cap = sizeof m->api;
    } else if (strcmp(key, "id") == 0) {
        field = m->id, cap = sizeof m->id;
    } else if (strcmp(key, "version") == 0) {
        field = m->version, cap = sizeof m->version;
    } else if (strcmp(key, "entry") == 0) {
        field = m->entry, cap = sizeof m->entry;
    } else if (strcmp(key, "netplay") == 0) {
        m->has_netplay = true;
    }
    if (field == NULL || j->p >= j->end || *j->p != '"') {
        return 1;
    }
    return json_string(j, field, cap);
}

static bool valid_id(const char* id)
{
    const size_t n = strlen(id);
    if (n == 0 || n > TGG_ID_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                c == '_')) {
            return false;
        }
    }
    return true;
}

/* ---- Versions ----------------------------------------------------------------
 * Semantic versions compare by major, minor and patch; a pre-release or
 * build suffix is ignored. Ranges: "1.2.3" (exactly), "^1.2" (the same
 * leftmost non-zero part), "~1.2" (the same minor), ">=1.2", "*". */

typedef struct {
    long part[3];
    int given; /* how many parts the text had */
} version;

static bool parse_version(const char* s, version* v)
{
    memset(v, 0, sizeof *v);
    for (int i = 0; i < 3; i++) {
        if (*s < '0' || *s > '9') {
            return false;
        }
        char* end;
        v->part[i] = strtol(s, &end, 10);
        v->given = i + 1;
        s = end;
        if (*s != '.') {
            break;
        }
        s++;
    }
    return *s == '\0' || *s == '-' || *s == '+';
}

static int compare(const version* a, const version* b)
{
    for (int i = 0; i < 3; i++) {
        if (a->part[i] != b->part[i]) {
            return a->part[i] < b->part[i] ? -1 : 1;
        }
    }
    return 0;
}

/* -1 when the range doesn't parse. */
static int in_range(const char* range, const char* installed)
{
    version have, low;
    if (!parse_version(installed, &have)) {
        return 0;
    }
    if (strcmp(range, "*") == 0) {
        return 1;
    }
    const char op = range[0];
    const char* at = range;
    if (op == '^' || op == '~') {
        at++;
    } else if (strncmp(range, ">=", 2) == 0) {
        at += 2;
    }
    if (!parse_version(at, &low)) {
        return -1;
    }
    if (compare(&have, &low) < 0) {
        return 0;
    }
    if (strncmp(range, ">=", 2) == 0) {
        return 1;
    }
    /* The first part that must stay the same, and everything before it. */
    int fixed;
    if (op == '^') {
        fixed = 0;
        while (fixed < low.given - 1 && low.part[fixed] == 0) {
            fixed++;
        }
    } else if (op == '~') {
        fixed = low.given > 1 ? 1 : 0;
    } else {
        fixed = low.given - 1;
    }
    for (int i = 0; i <= fixed; i++) {
        if (have.part[i] != low.part[i]) {
            return 0;
        }
    }
    return 1;
}

/* ---- Records from the file ---------------------------------------------- */

static uint8_t* read_file(const char* path, size_t max, size_t* size)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        return NULL;
    }
    long end = -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        end = ftell(f);
    }
    if (end < 0 || (size_t) end > max || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    const size_t want = (size_t) end;
    uint8_t* buf = malloc(want > 0 ? want : 1);
    const size_t n = buf != NULL ? fread(buf, 1, want, f) : 0;
    fclose(f);
    if (buf == NULL || n != want) {
        free(buf);
        return NULL;
    }
    *size = n;
    return buf;
}

/* Every refusal and warning ends with the docs page that explains it, "(see <url>)".
 * doc is "page#anchor" of docs/ (docs/debugging.md has the table). */
#define DOC_REFUSED "debugging#refused-mods"
#define DOC_HOOKS "hooks#what-cant-be-hooked"
#define DOC_STATICS "hooks#static-functions-and-data"
#define DOC_REPLACE "hooks#before-after-replace"
#define DOC_EVENTS "events#every-event"
#define DOC_ID "manifest#ids"
#define DOC_MANIFEST "manifest#manifest-and-packaging"
#define DOC_DEPENDS "manifest#dependencies"
#define DOC_NETPLAY "manifest#what-counts-for-netplay"
#define DOC_API "writing-mods#mods-that-build-on-each-other"

/* The reason, then the link, in one line. */
static void with_link(char* out, size_t size, const char* doc, const char* fmt, va_list ap)
{
    char text[512];
    vsnprintf(text, sizeof text, fmt, ap);
    snprintf(out, size, "%s (see %s/%s)", text, tgg_game_docs_url, doc);
}

static void refuse_at(mod* m, const char* doc, const char* fmt, ...)
{
    if (m->refused != NULL) {
        return;
    }
    char why[640];
    va_list ap;
    va_start(ap, fmt);
    with_link(why, sizeof why, doc, fmt, ap);
    va_end(ap);
    m->refused = xstrdup(why);
    tgg_mods_log("%s: refused, %s", m->id, why);
}

static void warn_at(mod* m, const char* doc, const char* fmt, ...)
{
    char what[640];
    va_list ap;
    va_start(ap, fmt);
    with_link(what, sizeof what, doc, fmt, ap);
    va_end(ap);
    free(m->warning);
    m->warning = xstrdup(what);
    tgg_mods_log("%s: warning, %s", m->id, what);
}

#define refuse(m, ...) refuse_at((m), DOC_REFUSED, __VA_ARGS__)

/* Puts a mod in the mod-set id, keeping the first reason. */
static void count(mod* m, const char* why)
{
    if (!m->counted) {
        m->counted = true;
        m->why_counted = why;
    }
}

/* Checks every record against this build: the layout, target and API, and
 * every game symbol it names. */
static void check_records(mod* m)
{
    char api[16];
    snprintf(api, sizeof api, "%d.%d", TGG_API_MAJOR, TGG_API_MINOR);
    bool abi = false, target = false, api_version = false, init = false;
    m->pads = xrealloc(NULL, (size_t) m->n_records * sizeof *m->pads);
    for (int i = 0; i < m->n_records && m->refused == NULL; i++) {
        const tgg_decl* d = &m->records[i];
        m->pads[i] = NULL;
        if (d->magic == 0) {
            continue; /* padding */
        }
        if (d->magic != TGG_DECL_MAGIC || memchr(d->symbol, '\0', sizeof d->symbol) == NULL) {
            refuse(m, "its library has a damaged record");
            return;
        }
        const char* why = NULL;
        switch (d->kind) {
        case TGG_KIND_GAME_ABI:
            /* Every source file carries the layout, target and API. */
            if (strcmp(d->symbol, tgg_game_abi) != 0) {
                refuse(m, "built for game layout %s, this game is %s; rebuild it", d->symbol,
                    tgg_game_abi);
            }
            abi = true;
            break;
        case TGG_KIND_TARGET:
            if (strcmp(d->symbol, tgg_game_target) != 0) {
                refuse(m, "built for %s, this game is %s", d->symbol, tgg_game_target);
            }
            target = true;
            break;
        case TGG_KIND_API_VERSION: {
            int major = -1, minor = -1;
            if (sscanf(d->symbol, "%d.%d", &major, &minor) != 2 || major != TGG_API_MAJOR ||
                minor > TGG_API_MINOR) {
                refuse(m, "built against mod API %s, this game has %s", d->symbol, api);
            }
            api_version = true;
            break;
        }
        case TGG_KIND_INIT:
            if (init) {
                refuse(m, "declares TGG_INIT twice");
            }
            init = true;
            break;
        case TGG_KIND_STATE: {
            const tgg_state_decl* s = (const tgg_state_decl*) d;
            if (s->size == 0 || memchr(s->name, '\0', sizeof s->name) == NULL) {
                refuse(m, "its library has a damaged state record");
            }
            break;
        }
        case TGG_KIND_EXPORT:
            if (d->symbol[0] == '\0' || strchr(d->symbol, '/') != NULL) {
                refuse_at(m, DOC_API, "exports a malformed name \"%s\"", d->symbol);
            }
            for (int e = 0; e < i; e++) {
                if (m->records[e].kind == TGG_KIND_EXPORT &&
                    strcmp(m->records[e].symbol, d->symbol) == 0) {
                    refuse_at(m, DOC_API, "exports %s twice", d->symbol);
                }
            }
            break;
        case TGG_KIND_IMPORT: {
            const char* slash = strchr(d->symbol, '/');
            if (slash == NULL || slash == d->symbol || slash[1] == '\0') {
                refuse(m, "imports a malformed name \"%s\"", d->symbol);
            }
            break;
        }
        case TGG_KIND_EVENT: {
            const int id = tgg_event_id(d->symbol);
            if (id < 0) {
                refuse_at(m, DOC_EVENTS, "subscribes to %s, which isn't an event of this game", d->symbol);
            }
            break;
        }
        case TGG_KIND_SYMBOL:
            if (tgg_game_symbol(d->symbol, &why) == NULL) {
                refuse_at(m, DOC_STATICS, "can't find %s: it %s", d->symbol, why);
            }
            break;
        case TGG_KIND_BEFORE:
        case TGG_KIND_AFTER:
        case TGG_KIND_REPLACE:
            m->pads[i] = tgg_hook_pad(d->symbol, &why);
            if (m->pads[i] == NULL) {
                refuse_at(m, DOC_HOOKS, "can't hook %s: it %s", d->symbol, why);
                break;
            }
            {
                bool sret;
                unsigned sites;
                tgg_game_hookinfo(d->symbol, &sret, &sites);
                if (sret && d->kind != TGG_KIND_REPLACE) {
                    refuse_at(m, DOC_HOOKS,
                        "can't hook %s with %s: it returns a struct through a hidden pointer, "
                        "which shifts its arguments; use TGG_REPLACE",
                        d->symbol, d->kind == TGG_KIND_BEFORE ? "TGG_BEFORE" : "TGG_AFTER");
                    break;
                }
                if (sites > 0) {
                    warn_at(m, DOC_HOOKS, "%s has %u call site%s the compiler inlined; the hook doesn't run "
                            "for %s",
                        d->symbol, sites, sites == 1 ? "" : "s", sites == 1 ? "it" : "them");
                }
            }
            if (d->kind == TGG_KIND_REPLACE) {
                for (int e = 0; e < i; e++) {
                    if (m->records[e].kind == TGG_KIND_REPLACE && m->pads[e] == m->pads[i]) {
                        refuse_at(m, DOC_REPLACE, "replaces %s twice", d->symbol);
                    }
                }
            }
            break;
        default:
            refuse(m, "has a record of kind %u, which this game doesn't have", (unsigned) d->kind);
            break;
        }
    }
    if (m->refused == NULL && !m->builtin && (!abi || !target || !api_version)) {
        refuse(m, "its library wasn't built against this game's SDK");
    }
}

static int by_name(const void* a, const void* b)
{
    return strcmp(*(char* const*) a, *(char* const*) b); /* bytes, whatever the locale */
}

/* Reads one folder; returns false when it isn't a mod at all. */
static bool open_mod(const char* dir, const char* name, mod* m)
{
    memset(m, 0, sizeof *m);
    snprintf(m->id, sizeof m->id, "%.64s", name);
    char* path = xasprintf("%s/%s", dir, name);
    m->path = path;

    char* file = xasprintf("%s/manifest.json", path);
    size_t size;
    uint8_t* text = read_file(file, TGG_MANIFEST_MAX, &size);
    free(file);
    if (text == NULL) {
        tgg_mods_log("%s: no manifest.json; skipped (see %s/debugging#refused-mods)", name,
            tgg_game_docs_url);
        free(path);
        return false;
    }
    manifest mf;
    memset(&mf, 0, sizeof mf);
    json j = {(const char*) text, (const char*) text + size};
    const int parsed = json_object(&j, manifest_field, &mf);
    free(text);
    m->deps = mf.deps;
    m->n_deps = mf.n_deps;
    if (parsed != 0) {
        refuse_at(m, DOC_MANIFEST, "its manifest.json is not valid JSON");
        return true;
    }
    if (strcmp(mf.api, TGG_MANIFEST_API) != 0) {
        refuse_at(m, DOC_MANIFEST, "its manifest is for \"%s\"; this game reads %s", mf.api, TGG_MANIFEST_API);
        return true;
    }
    if (mf.has_netplay) {
        refuse_at(m, DOC_NETPLAY, "its manifest has a \"netplay\" field, which this game no longer reads: it works "
                  "out whether a mod counts toward the mod-set id itself, so remove the field");
        return true;
    }
    if (strcmp(mf.id, name) != 0) {
        refuse_at(m, DOC_ID, "the folder must be named by the mod's id, \"%s\"", mf.id);
        return true;
    }
    if (!valid_id(mf.id)) {
        refuse_at(m, DOC_ID, "an id is 1 to 64 of a-z, 0-9, '.', '-' and '_'");
        return true;
    }
    version v;
    if (!parse_version(mf.version, &v)) {
        refuse_at(m, DOC_MANIFEST, "its manifest needs a version, such as \"1.0.0\"");
        return true;
    }
    snprintf(m->version, sizeof m->version, "%s", mf.version);
    for (int i = 0; i < m->n_deps; i++) {
        if (!valid_id(m->deps[i].id) || in_range(m->deps[i].range, "0.0.0") < 0) {
            refuse_at(m, DOC_DEPENDS, "depends on \"%s\": \"%s\" isn't a version range", m->deps[i].id,
                m->deps[i].range);
            return true;
        }
    }

    /* The library: the entry the manifest names, else mod.so (mod.dll on Windows) if there is
     * one. A mod without one ships files alone. */
    const bool named = mf.entry[0] != '\0';
    if (named && (strchr(mf.entry, '/') != NULL || strcmp(mf.entry, "..") == 0)) {
        refuse(m, "its entry must be a file in its folder");
        return true;
    }
    file = xasprintf("%s/%s", path, named ? mf.entry : tgg_plat_library_name());
    FILE* probe = named ? NULL : fopen(file, "rb");
    if (probe != NULL) {
        fclose(probe);
    }
    if (!named && probe == NULL) {
        free(file);
        return true;
    }
    m->lib = file;
    count(m, "code");
    uint8_t* lib = read_file(file, TGG_LIB_MAX, &size);
    if (lib == NULL) {
        refuse(m, "can't read %s", named ? mf.entry : tgg_plat_library_name());
        return true;
    }
    tgg_sha256 s;
    tgg_sha256_init(&s);
    tgg_sha256_update(&s, lib, size);
    tgg_sha256_final(&s, m->lib_sha256);
    const char* why = tgg_plat_read_records(lib, size, &m->records, &m->n_records, &m->records_addr);
    free(lib);
    if (why != NULL) {
        refuse(m, "%s", why);
        return true;
    }
    check_records(m);
    return true;
}

/* ---- Built-in modules ----------------------------------------------------
 * Compiled into the executable, each with its records in a section of its
 * own and one record in "tggbuiltins" saying where (tgg/builtin.h). They are
 * read, checked and loaded as any mod is, and come first. */

static mod* find_mod(const char* id, size_t len);

static bool env_off(const char* name)
{
    const char* v = name != NULL ? getenv(name) : NULL;
    return v != NULL && (strcmp(v, "0") == 0 || equal_nocase(v, "off") ||
                         equal_nocase(v, "no") || equal_nocase(v, "false"));
}

static int by_builtin_id(const void* a, const void* b)
{
    return strcmp((*(const tgg_builtin* const*) a)->id, (*(const tgg_builtin* const*) b)->id);
}

static void add_builtin(const tgg_builtin* b)
{
    g_mods = xrealloc(g_mods, (size_t) (g_n_mods + 1) * sizeof *g_mods);
    mod* m = &g_mods[g_n_mods++];
    memset(m, 0, sizeof *m);
    snprintf(m->id, sizeof m->id, "%.64s", b->id);
    snprintf(m->version, sizeof m->version, "%s", b->version);
    m->builtin = true;
    m->self = b->self;
    count(m, "code");
    m->n_records = (int) (b->end - b->first);
    m->live = b->first;
    m->records = xrealloc(NULL, (size_t) m->n_records * sizeof *m->records);
    memcpy(m->records, b->first, (size_t) m->n_records * sizeof *m->records);
    /* What stands in for the library in the mod-set id. */
    char identity[TGG_ID_MAX + 66];
    const int n = snprintf(identity, sizeof identity, "%s %s", m->id, m->version);
    tgg_sha256 s;
    tgg_sha256_init(&s);
    tgg_sha256_update(&s, identity, (size_t) n);
    tgg_sha256_final(&s, m->lib_sha256);
    check_records(m);
}

static void add_builtins(void)
{
    const tgg_builtin* first;
    const int n = tgg_plat_builtins(&first);
    if (n <= 0) {
        return;
    }
    const tgg_builtin** sorted = xrealloc(NULL, (size_t) n * sizeof *sorted);
    for (int i = 0; i < n; i++) {
        sorted[i] = &first[i];
    }
    qsort(sorted, (size_t) n, sizeof *sorted, by_builtin_id);
    for (int i = 0; i < n; i++) {
        if (env_off(sorted[i]->env)) {
            tgg_mods_log("%s: off (%s=%s)", sorted[i]->id, sorted[i]->env, getenv(sorted[i]->env));
        } else {
            add_builtin(sorted[i]);
        }
    }
    free(sorted);
}

int tgg_mods_scan(const char* dir)
{
    add_builtins();
    char** names;
    const int n = dir != NULL ? tgg_plat_list_dir(dir, &names) : -1;
    if (n < 0) {
        return g_n_mods; /* no mods directory: the game runs without mods */
    }
    qsort(names, (size_t) n, sizeof *names, by_name);
    for (int i = 0; i < n; i++) {
        /* A folder starting with a dot is turned off. */
        char* path = names[i][0] != '.' ? xasprintf("%s/%s", dir, names[i]) : NULL;
        if (path != NULL && tgg_plat_is_dir(path)) {
            g_mods = xrealloc(g_mods, (size_t) (g_n_mods + 1) * sizeof *g_mods);
            mod* m = &g_mods[g_n_mods];
            if (open_mod(dir, names[i], m)) {
                const mod* taken = find_mod(m->id, strlen(m->id));
                g_n_mods++;
                if (taken != NULL && taken->builtin) {
                    refuse_at(m, DOC_ID, "its id is the built-in module %s", taken->id);
                }
            }
        }
        free(path);
        free(names[i]);
    }
    free(names);
    return g_n_mods;
}

int tgg_mods_count(void)
{
    return g_n_mods;
}

const char* tgg_mods_id(int i)
{
    return g_mods[i].id;
}

const char* tgg_mods_path(int i)
{
    return g_mods[i].path;
}

int tgg_mods_builtin(int i)
{
    return g_mods[i].builtin;
}

int tgg_mods_refused(int i)
{
    return g_mods[i].refused != NULL;
}

const char* tgg_mods_refusal(int i)
{
    return g_mods[i].refused;
}

const char* tgg_mods_warning(int i)
{
    return g_mods[i].warning;
}

void tgg_mods_refuse(int i, const char* why)
{
    refuse_at(&g_mods[i], "files-and-assets#what-gets-refused", "%s", why);
}

void tgg_mods_mark_counted(int i, const char* why)
{
    mod* m = &g_mods[i];
    if (!m->counted) {
        snprintf(m->why_buf, sizeof m->why_buf, "%s", why);
    }
    count(m, m->why_buf);
}

void tgg_mods_note_free(int i, const char* what)
{
    mod* m = &g_mods[i];
    if (m->free_note[0] == '\0') {
        snprintf(m->free_note, sizeof m->free_note, "%s", what);
    }
}

int tgg_mods_counted(int i)
{
    return g_mods[i].counted;
}

int tgg_mods_has_code(int i)
{
    return g_mods[i].builtin || g_mods[i].lib != NULL;
}

/* ---- Load order ------------------------------------------------------------ */

static mod* find_mod(const char* id, size_t len)
{
    for (int i = 0; i < g_n_mods; i++) {
        if (strlen(g_mods[i].id) == len && strncmp(g_mods[i].id, id, len) == 0) {
            return &g_mods[i];
        }
    }
    return NULL;
}

static const dep* find_dep(const mod* m, const char* id, size_t len)
{
    for (int i = 0; i < m->n_deps; i++) {
        if (strlen(m->deps[i].id) == len && strncmp(m->deps[i].id, id, len) == 0) {
            return &m->deps[i];
        }
    }
    return NULL;
}

static bool exports(const mod* m, const char* name)
{
    for (int i = 0; i < m->n_records; i++) {
        if (m->records[i].kind == TGG_KIND_EXPORT && strcmp(m->records[i].symbol, name) == 0) {
            return true;
        }
    }
    return false;
}

/* For a missing "name@N": the name@M the provider does export, or NULL. */
static const char* other_major(const mod* m, const char* name)
{
    const char* at = strchr(name, '@');
    const size_t base = at != NULL ? (size_t) (at - name) + 1 : strlen(name);
    for (int i = 0; i < m->n_records; i++) {
        if (m->records[i].kind == TGG_KIND_EXPORT && strncmp(m->records[i].symbol, name, base) == 0) {
            return m->records[i].symbol;
        }
    }
    return NULL;
}

static bool ordered(const mod* m)
{
    for (int i = 0; i < g_n_order; i++) {
        if (&g_mods[g_order[i]] == m) {
            return true;
        }
    }
    return false;
}

/* Refuses a mod whose dependency is missing, refused or out of range;
 * returns whether it refused one. */
static bool refuse_unmet(mod* m)
{
    for (int k = 0; k < m->n_deps; k++) {
        const dep* d = &m->deps[k];
        const mod* other = find_mod(d->id, strlen(d->id));
        if (other == NULL) {
            refuse_at(m, DOC_DEPENDS, "depends on %s, which isn't installed", d->id);
        } else if (other->refused != NULL) {
            refuse_at(m, DOC_DEPENDS, "depends on %s, which was refused", d->id);
        } else if (in_range(d->range, other->version) != 1) {
            refuse_at(m, DOC_DEPENDS, "depends on %s %s, and %s is installed", d->id, d->range, other->version);
        } else {
            continue;
        }
        return true;
    }
    return false;
}

/* What can't load beside the mods already in the order. */
static void refuse_conflicts(mod* m)
{
    for (int i = 0; i < m->n_records && m->refused == NULL; i++) {
        const tgg_decl* d = &m->records[i];
        if (d->kind == TGG_KIND_IMPORT) {
            const char* slash = strchr(d->symbol, '/');
            const size_t len = (size_t) (slash - d->symbol);
            const mod* provider = find_mod(d->symbol, len);
            if (find_dep(m, d->symbol, len) == NULL || provider == NULL) {
                refuse_at(m, DOC_API, "imports %s without depending on %.*s", d->symbol, (int) len, d->symbol);
            } else if (!exports(provider, slash + 1)) {
                const char* other = other_major(provider, slash + 1);
                if (other != NULL) {
                    refuse_at(m, DOC_API, "imports %s, and %s exports %s", d->symbol, provider->id, other);
                } else {
                    refuse_at(m, DOC_API, "imports %s, which %s doesn't export", d->symbol, provider->id);
                }
            }
        } else if (d->kind == TGG_KIND_REPLACE) {
            for (int k = 0; k < g_n_order; k++) {
                const mod* o = &g_mods[g_order[k]];
                for (int r = 0; r < o->n_records; r++) {
                    if (o->records[r].kind == TGG_KIND_REPLACE && o->pads[r] == m->pads[i]) {
                        refuse_at(m, DOC_REPLACE, "conflicts with %s: both replace %s", o->id, d->symbol);
                    }
                }
            }
        }
    }
}

void tgg_mods_resolve(void)
{
    g_order = xrealloc(NULL, (size_t) g_n_mods * sizeof *g_order);
    for (;;) {
        bool changed = true;
        while (changed) {
            changed = false;
            for (int i = 0; i < g_n_mods; i++) {
                mod* m = &g_mods[i];
                if (m->refused == NULL && !ordered(m) && refuse_unmet(m)) {
                    changed = true;
                }
            }
        }
        /* The first mod by id whose dependencies are all in the order. */
        mod* next = NULL;
        for (int i = 0; i < g_n_mods && next == NULL; i++) {
            mod* m = &g_mods[i];
            if (m->refused != NULL || ordered(m)) {
                continue;
            }
            bool ready = true;
            for (int k = 0; k < m->n_deps && ready; k++) {
                ready = ordered(find_mod(m->deps[k].id, strlen(m->deps[k].id)));
            }
            if (ready) {
                next = m;
            }
        }
        if (next == NULL) {
            break;
        }
        refuse_conflicts(next);
        if (next->refused == NULL) {
            g_order[g_n_order++] = (int) (next - g_mods);
        }
    }
    for (int i = 0; i < g_n_mods; i++) {
        if (g_mods[i].refused == NULL && !ordered(&g_mods[i])) {
            refuse_at(&g_mods[i], DOC_DEPENDS, "its dependencies depend on it");
        }
    }
}

int tgg_mods_order(const int** order)
{
    *order = g_order;
    return g_n_order;
}

/* ---- Loading ----------------------------------------------------------------- */

static const void* live_export(const mod* m, const char* name)
{
    for (int i = 0; i < m->n_records; i++) {
        if (m->live[i].kind == TGG_KIND_EXPORT && strcmp(m->live[i].symbol, name) == 0) {
            return m->live[i].fn;
        }
    }
    return NULL;
}

static bool load_one(mod* m)
{
    for (int k = 0; k < m->n_deps; k++) {
        const mod* d = find_mod(m->deps[k].id, strlen(m->deps[k].id));
        if (!d->loaded) {
            refuse_at(m, DOC_DEPENDS, "depends on %s, which didn't load", d->id);
            return false;
        }
    }
    if (m->lib == NULL && !m->builtin) {
        m->loaded = true;
        return true;
    }
    if (!m->builtin) {
        const char* error = NULL;
        m->handle = tgg_plat_load(m->lib, &error);
        if (m->handle == NULL) {
            refuse(m, "%s", error);
            return false;
        }
        if (!tgg_plat_image_base(m->handle, &m->base)) {
            refuse(m, "can't find where its library loaded");
            return false;
        }
        m->live = (const tgg_decl*) (m->base + m->records_addr);
        for (int i = 0; i < m->n_records; i++) {
            if (m->live[i].magic != m->records[i].magic ||
                m->live[i].kind != m->records[i].kind ||
                strcmp(m->live[i].symbol, m->records[i].symbol) != 0) {
                refuse(m, "its loaded records differ from its file's");
                return false;
            }
        }
    }
    for (int i = 0; i < m->n_records; i++) {
        const tgg_decl* d = &m->live[i];
        const char* why;
        if (d->kind == TGG_KIND_IMPORT) {
            const char* slash = strchr(d->symbol, '/');
            const mod* provider = find_mod(d->symbol, (size_t) (slash - d->symbol));
            *(const void**) d->fn = live_export(provider, slash + 1);
        } else if (d->kind == TGG_KIND_SYMBOL) {
            *(const void**) d->fn = tgg_game_symbol(d->symbol, &why);
        }
    }
    m->loaded = true;
    return true;
}

/* Lists a variable rollback saves and restores, as "owner:name". */
static void add_state(const char* owner, const tgg_state_decl* s)
{
    char* name = xasprintf("%s:%s", owner, s->name);
    g_state = xrealloc(g_state, (size_t) (g_n_state + 1) * sizeof *g_state);
    g_state[g_n_state++] = (tgg_state_region) {name, s->var, (size_t) s->size};
}

/* Which mods enter the mod-set id. Every mod with code does, since native code
 * can do anything and even a display-only mod can give one player information
 * the other lacks. A mod of files alone does when the host found a file of it
 * that can affect play (tgg_mods_mark_counted). Either way, so does every mod
 * a counted mod depends on, since its code may read them. Dependencies come
 * first in the order: one pass from the end reaches dependencies of
 * dependencies. */
static void classify(void)
{
    for (int i = g_n_order - 1; i >= 0; i--) {
        const mod* m = &g_mods[g_order[i]];
        if (!m->counted) {
            continue;
        }
        for (int k = 0; k < m->n_deps; k++) {
            mod* dep = find_mod(m->deps[k].id, strlen(m->deps[k].id));
            if (dep != NULL && !dep->counted) {
                count(dep, "a dependency of ");
                snprintf(dep->needed_by, sizeof dep->needed_by, "%s", m->id);
            }
        }
    }
}

void tgg_mods_load(void)
{
    int kept = 0;
    for (int i = 0; i < g_n_order; i++) {
        mod* m = &g_mods[g_order[i]];
        if (load_one(m)) {
            g_order[kept++] = g_order[i];
        } else if (m->handle != NULL) {
            tgg_plat_unload(m->handle);
            m->handle = NULL;
        }
    }
    g_n_order = kept;
    classify();

    add_state("tgg", tgg_events_state());
    for (int i = 0; i < g_n_order; i++) {
        mod* m = &g_mods[g_order[i]];
        for (int r = 0; r < m->n_records; r++) {
            const tgg_decl* d = &m->live[r];
            if (d->kind == TGG_KIND_BEFORE || d->kind == TGG_KIND_AFTER ||
                d->kind == TGG_KIND_REPLACE) {
                tgg_hook_add((int) d->kind, m->pads[r], d->symbol, d->fn, g_order[i], m->id);
            } else if (d->kind == TGG_KIND_EVENT) {
                tgg_event_subscribe(tgg_event_id(d->symbol), d->fn, g_order[i]);
            } else if (d->kind == TGG_KIND_STATE) {
                add_state(m->id, (const tgg_state_decl*) d);
            }
        }
        if (m->counted) {
            tgg_mods_log("%s %s (%scounted: %s%s)", m->id, m->version,
                m->builtin ? "built in, " : "", m->why_counted, m->needed_by);
        } else {
            tgg_mods_log("%s %s (free: %s)", m->id, m->version,
                m->free_note[0] != '\0' ? m->free_note : "data only");
        }
    }
    tgg_hooks_apply(g_skippable);
}

/* ---- Init and identity ----------------------------------------------------- */

void tgg_mods_add_counted_file(const char* disc_path, const uint8_t sha256[32])
{
    g_files = xrealloc(g_files, (size_t) (g_n_files + 1) * sizeof *g_files);
    g_files[g_n_files].path = xstrdup(disc_path);
    memcpy(g_files[g_n_files].sha256, sha256, 32);
    g_n_files++;
}

static int by_path(const void* a, const void* b)
{
    return strcmp(((const counted_file*) a)->path, ((const counted_file*) b)->path);
}

static char g_set_id[17];
static char g_set_names[1024];

static void compute_set_id(void)
{
    int counted = 0;
    for (int i = 0; i < g_n_order; i++) {
        counted += g_mods[g_order[i]].counted;
    }
    if (counted == 0 && g_n_files == 0) {
        return;
    }
    tgg_sha256 s;
    tgg_sha256_init(&s);
    char names[400] = "";
    for (int i = 0; i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        if (!m->counted) {
            continue;
        }
        const size_t used = strlen(names);
        snprintf(names + used, sizeof names - used, "%s%s", used > 0 ? ", " : "", m->id);
        const size_t at = strlen(g_set_names);
        snprintf(g_set_names + at, sizeof g_set_names - at, "%s%s %s", at > 0 ? ", " : "", m->id,
                 m->version);
        tgg_sha256_update(&s, m->id, strlen(m->id) + 1);
        tgg_sha256_update(&s, m->version, strlen(m->version) + 1);
        tgg_sha256_update(&s, m->lib_sha256, sizeof m->lib_sha256);
    }
    qsort(g_files, (size_t) g_n_files, sizeof *g_files, by_path);
    for (int i = 0; i < g_n_files; i++) {
        tgg_sha256_update(&s, g_files[i].path, strlen(g_files[i].path) + 1);
        tgg_sha256_update(&s, g_files[i].sha256, 32);
    }
    uint8_t digest[32];
    tgg_sha256_final(&s, digest);
    for (int i = 0; i < 8; i++) {
        snprintf(g_set_id + 2 * i, 3, "%02x", digest[i]);
    }
    tgg_mods_log("mod-set id %s, from %s%s%d counted files", g_set_id, names,
        names[0] != '\0' ? " and " : "", g_n_files);
}

void tgg_mods_init(void)
{
    for (int i = 0; i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        for (int r = 0; r < m->n_records && m->live != NULL; r++) {
            if (m->live[r].kind == TGG_KIND_INIT) {
                ((void (*)(void)) m->live[r].fn)();
            }
        }
    }
    compute_set_id();
}

const char* tgg_mods_set_id(void)
{
    return g_set_id;
}

const char* tgg_mod_set_id(void)
{
    return g_set_id;
}

const char* tgg_mod_set_names(void)
{
    return g_set_names;
}

int tgg_mods_state(const tgg_state_region** regions)
{
    *regions = g_state;
    return g_n_state;
}

/* ---- Skipping one mod --------------------------------------------------------
 * The synctest's per-mod check re-runs a frame without one mod's hooks and
 * event handlers (host/synctest.c). */

void tgg_mods_allow_skip(bool allow)
{
    g_skippable = allow;
}

void tgg_mods_set_skip(int mod)
{
    tgg_skipped_mod = mod;
}
