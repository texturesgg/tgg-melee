/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The mod loader (tgg_mods.h has the steps the host runs).
 *
 * Each folder of the mods directory holding a manifest.json is a mod, named
 * by its id. Folders starting with a dot are skipped, which is how a mod is
 * turned off. A mod's library is read twice: once from the file, before
 * anything of it runs, to check its records (the "tggdecls" section) against
 * this build, and once loaded, to call into it. Mods load in id order,
 * bytewise, except that a mod loads after every mod it depends on.
 */
#include "platform.h"
#include "tgg/events.h"
#include "tgg/settings.h"
#include "tgg_mods.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "script.h"

#define TGG_MANIFEST_MAX (64 * 1024)
#define TGG_LIB_MAX (64 * 1024 * 1024)
#define TGG_ID_MAX 64
#define TGG_MANIFEST_API "tgg-melee/1"

typedef struct dep {
    char id[TGG_ID_MAX + 1];
    char range[64];
} dep;

typedef struct mod {
    char id[TGG_ID_MAX + 1];
    char version[64];
    char name[64]; /* the manifest's name, or "" */
    char source[48]; /* the commit of the reviewed source the registry built it from, or "" */
    bool display; /* a reviewed display mod whose records allow it: free */
    bool offline; /* manifest class "offline": off during netplay, never counted */
    char* path;
    char* lib; /* the library's path, or NULL for a mod of files alone */
    bool script; /* manifest "script": its code is Luau in scripts/ (script.cpp) */
    /* Netplay class: a counted mod is part of the mod-set id (see classify) */
    bool counted;
    bool stable; /* built against the stable tier alone: no game layout */
    int api_minor; /* the API minor it was built for (1.<minor>), or the lowest its scripts need */
    const char* why_counted; /* a literal, or why_buf, or NULL while free */
    char why_buf[200];       /* the host's reason for a counted file */
    char free_note[64];      /* what the host found that kept a mod free, or "" */
    char needed_by[TGG_ID_MAX + 1]; /* for a counted dependency */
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
    /* The manifest's "content": what the registries add (host/registry.c) */
    tgg_mods_fighter* fighters;
    int n_fighters;
    tgg_mods_costume* costumes;
    int n_costumes;
    tgg_mods_stage* stages;
    int n_stages;
    /* What it offers scripts: assets/script-api.json */
    tgg_mods_script_fn* script_fns;
    int n_script_fns;
} mod;

static mod* g_mods;
static int g_n_mods;
static int* g_order;
static int g_n_order;
static bool g_skippable;
int tgg_skipped_mod = -1;
const bool* tgg_mods_off;
static bool* g_off; /* by index: an offline mod */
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
    char name[64];
    char entry[128];
    char source[48]; /* the registry's reviewed commit, or "" */
    char class_[16]; /* the class the registry's review gave it, or "" */
    char api_version[16]; /* the lowest API version a script mod needs, as packed, or "" */
    bool has_netplay; /* the removed field: refused */
    bool script;
    dep* deps;
    int n_deps;
    tgg_mods_fighter* fighters;
    int n_fighters;
    tgg_mods_costume* costumes;
    int n_costumes;
    tgg_mods_stage* stages;
    int n_stages;
    char content_error[160]; /* why "content" can't be read, or "" */
    /* A script mod's "settings": the records a C mod's TGG_SETTING_* would make */
    tgg_decl* settings;
    int n_settings;
    bool has_settings;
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

/* Calls element() for each value of the array at j->p */
static int json_array(json* j, int (*element)(json* j, void* user), void* user)
{
    json_ws(j);
    if (j->p >= j->end || *j->p != '[') {
        return -1;
    }
    j->p++;
    json_ws(j);
    if (j->p < j->end && *j->p == ']') {
        j->p++;
        return 0;
    }
    for (;;) {
        json_ws(j);
        if (element(j, user) != 0) {
            return -1;
        }
        json_ws(j);
        if (j->p < j->end && *j->p == ',') {
            j->p++;
        } else if (j->p < j->end && *j->p == ']') {
            j->p++;
            return 0;
        } else {
            return -1;
        }
    }
}

static int json_number(json* j, double* out)
{
    char text[64];
    size_t n = 0;
    while (j->p < j->end && n + 1 < sizeof text &&
           (strchr("+-.eE", *j->p) != NULL || (*j->p >= '0' && *j->p <= '9'))) {
        text[n++] = *j->p++;
    }
    text[n] = '\0';
    char* end;
    *out = strtod(text, &end);
    return n > 0 && *end == '\0' ? 0 : -1;
}

/* ---- Manifest content: what the registries add --------------------------- */

static int attr_field(json* j, const char* key, void* user)
{
    tgg_mods_fighter* f = user;
    if (f->n_attrs == TGG_FIGHTER_ATTRS_MAX || strlen(key) >= sizeof f->attrs[0].name) {
        return -1;
    }
    tgg_mods_attr* a = &f->attrs[f->n_attrs++];
    snprintf(a->name, sizeof a->name, "%s", key);
    return json_number(j, &a->value);
}

/* Whether a path is a file in the mod's assets/: no way out of it */
static bool valid_asset(const char* path)
{
    return path[0] != '\0' && path[0] != '/' && path[0] != '\\' && strstr(path, "..") == NULL &&
           strchr(path, ':') == NULL;
}

static int asset_path(json* j, char* path, size_t cap)
{
    return json_string(j, path, cap) == 0 && valid_asset(path) ? 0 : -1;
}

static int json_bool(json* j, bool* out)
{
    if (j->end - j->p >= 4 && strncmp(j->p, "true", 4) == 0) {
        j->p += 4;
        *out = true;
        return 0;
    }
    if (j->end - j->p >= 5 && strncmp(j->p, "false", 5) == 0) {
        j->p += 5;
        *out = false;
        return 0;
    }
    return -1;
}

static int fighter_field(json* j, const char* key, void* user)
{
    tgg_mods_fighter* f = user;
    if (strcmp(key, "id") == 0) {
        return json_string(j, f->id, sizeof f->id);
    } else if (strcmp(key, "name") == 0) {
        return json_string(j, f->name, sizeof f->name);
    } else if (strcmp(key, "base") == 0) {
        return json_string(j, f->base, sizeof f->base);
    } else if (strcmp(key, "attributes") == 0) {
        return json_object(j, attr_field, f);
    }
    static const char* const art_keys[TGG_FIGHTER_ART_COUNT] = {
        [TGG_FIGHTER_ART_ICON] = "icon",
        [TGG_FIGHTER_ART_PORTRAIT] = "portrait",
        [TGG_FIGHTER_ART_STOCK] = "stock_icon",
        [TGG_FIGHTER_ART_RESULT_NAME] = "result_name",
    };
    for (int a = 0; a < TGG_FIGHTER_ART_COUNT; a++) {
        if (strcmp(key, art_keys[a]) == 0) {
            return asset_path(j, f->art[a], sizeof f->art[a]);
        }
    }
    return 1; /* the rest: read by later steps of the registries */
}

static int fighter_element(json* j, void* user)
{
    manifest* m = user;
    m->fighters = xrealloc(m->fighters, (size_t) (m->n_fighters + 1) * sizeof *m->fighters);
    tgg_mods_fighter* f = &m->fighters[m->n_fighters++];
    memset(f, 0, sizeof *f);
    if (json_object(j, fighter_field, f) != 0) {
        snprintf(m->content_error, sizeof m->content_error,
                 "fighter %d in its \"content\" can't be read. Check for an attribute that isn't a number, more than %d of them, or art that isn't a file in assets/",
                 m->n_fighters, TGG_FIGHTER_ATTRS_MAX);
        return -1;
    }
    return 0;
}

static int costume_field(json* j, const char* key, void* user)
{
    tgg_mods_costume* c = user;
    if (strcmp(key, "id") == 0) {
        return json_string(j, c->id, sizeof c->id);
    } else if (strcmp(key, "fighter") == 0) {
        return json_string(j, c->fighter, sizeof c->fighter);
    } else if (strcmp(key, "name") == 0) {
        return json_string(j, c->name, sizeof c->name);
    } else if (strcmp(key, "file") == 0) {
        return asset_path(j, c->file, sizeof c->file);
    } else if (strcmp(key, "portrait") == 0) {
        return asset_path(j, c->art[TGG_COSTUME_ART_PORTRAIT], sizeof c->art[0]);
    } else if (strcmp(key, "stock_icon") == 0) {
        return asset_path(j, c->art[TGG_COSTUME_ART_STOCK], sizeof c->art[0]);
    } else if (strcmp(key, "like") == 0) {
        double like;
        if (json_number(j, &like) != 0 || like < 0 || like > 255 || like != (int) like) {
            return -1;
        }
        c->like = (int) like;
        return 0;
    }
    return 1;
}

static int costume_element(json* j, void* user)
{
    manifest* m = user;
    m->costumes = xrealloc(m->costumes, (size_t) (m->n_costumes + 1) * sizeof *m->costumes);
    tgg_mods_costume* c = &m->costumes[m->n_costumes++];
    memset(c, 0, sizeof *c);
    c->like = -1;
    if (json_object(j, costume_field, c) != 0) {
        snprintf(m->content_error, sizeof m->content_error,
                 "costume %d in its \"content\" can't be read. Check for a \"like\" that isn't a costume "
                 "number, or a file or art that isn't a file in assets/", m->n_costumes);
        return -1;
    }
    return 0;
}

static int stage_music(json* j, void* user)
{
    tgg_mods_stage* s = user;
    const int n = s->music[0][0] == '\0' ? 0 : s->music[1][0] == '\0' ? 1 : 2;
    if (n == 2 || json_string(j, s->music[n], sizeof s->music[n]) != 0) {
        return -1;
    }
    /* "melee/<song>", or a file in assets/ */
    return strncmp(s->music[n], "melee/", 6) == 0 || valid_asset(s->music[n]) ? 0 : -1;
}

static int stage_field(json* j, const char* key, void* user)
{
    tgg_mods_stage* s = user;
    if (strcmp(key, "id") == 0) {
        return json_string(j, s->id, sizeof s->id);
    } else if (strcmp(key, "name") == 0) {
        return json_string(j, s->name, sizeof s->name);
    } else if (strcmp(key, "base") == 0) {
        return json_string(j, s->base, sizeof s->base);
    } else if (strcmp(key, "file") == 0) {
        return asset_path(j, s->file, sizeof s->file);
    } else if (strcmp(key, "music") == 0) {
        return json_array(j, stage_music, s);
    } else if (strcmp(key, "random") == 0) {
        bool random;
        if (json_bool(j, &random) != 0) {
            return -1;
        }
        s->random = random;
        return 0;
    }
    static const char* const art_keys[TGG_STAGE_ART_COUNT] = {
        [TGG_STAGE_ART_ICON] = "icon",
        [TGG_STAGE_ART_NAME] = "name_art",
    };
    for (int a = 0; a < TGG_STAGE_ART_COUNT; a++) {
        if (strcmp(key, art_keys[a]) == 0) {
            return asset_path(j, s->art[a], sizeof s->art[a]);
        }
    }
    return 1;
}

static int stage_element(json* j, void* user)
{
    manifest* m = user;
    m->stages = xrealloc(m->stages, (size_t) (m->n_stages + 1) * sizeof *m->stages);
    tgg_mods_stage* s = &m->stages[m->n_stages++];
    memset(s, 0, sizeof *s);
    s->random = 1;
    if (json_object(j, stage_field, s) != 0) {
        snprintf(m->content_error, sizeof m->content_error,
                 "stage %d in its \"content\" can't be read. Check for a file or art that isn't a file in "
                 "assets/, more than two songs, or a \"random\" that isn't true or false", m->n_stages);
        return -1;
    }
    return 0;
}

static int content_field(json* j, const char* key, void* user)
{
    if (strcmp(key, "fighters") == 0) {
        return json_array(j, fighter_element, user);
    } else if (strcmp(key, "costumes") == 0) {
        return json_array(j, costume_element, user);
    } else if (strcmp(key, "stages") == 0) {
        return json_array(j, stage_element, user);
    }
    return 1;
}

/* ---- A script mod's settings ------------------------------------------------
 * "settings": [{"key", "label", "default", "choices", "min", "max", "local"}]:
 * choices make a choice, a true or false default a yes or no, min and max a
 * whole number, and a string default text. Each becomes the record and the
 * variable TGG_SETTING_* makes, so the Mods page, settings.json, TGG_SET and
 * the mod-set id treat it as a C mod's. */

#define SCRIPT_TEXT_SIZE 512

typedef struct {
    char key[TGG_DECL_SYMBOL_SIZE];
    char label[64];
    char def_text[SCRIPT_TEXT_SIZE];
    double def, min, max;
    bool def_bool, has_def, def_is_text, def_is_bool, has_min, has_max, local;
    char** choices;
    int n_choices;
    bool bad;
} setting_spec;

static int choice_element(json* j, void* user)
{
    setting_spec* sp = user;
    char text[64];
    if (json_string(j, text, sizeof text) != 0) {
        return -1;
    }
    sp->choices = xrealloc(sp->choices, (size_t) (sp->n_choices + 1) * sizeof *sp->choices);
    sp->choices[sp->n_choices++] = xstrdup(text);
    return 0;
}

static int setting_spec_field(json* j, const char* key, void* user)
{
    setting_spec* sp = user;
    if (strcmp(key, "key") == 0) {
        return json_string(j, sp->key, sizeof sp->key);
    } else if (strcmp(key, "label") == 0) {
        return json_string(j, sp->label, sizeof sp->label);
    } else if (strcmp(key, "choices") == 0) {
        return json_array(j, choice_element, sp);
    } else if (strcmp(key, "local") == 0) {
        return json_bool(j, &sp->local);
    } else if (strcmp(key, "min") == 0) {
        sp->has_min = true;
        return json_number(j, &sp->min);
    } else if (strcmp(key, "max") == 0) {
        sp->has_max = true;
        return json_number(j, &sp->max);
    } else if (strcmp(key, "default") == 0) {
        sp->has_def = true;
        if (j->p < j->end && *j->p == '"') {
            sp->def_is_text = true;
            return json_string(j, sp->def_text, sizeof sp->def_text);
        } else if (j->p < j->end && (*j->p == 't' || *j->p == 'f')) {
            sp->def_is_bool = true;
            return json_bool(j, &sp->def_bool);
        }
        return json_number(j, &sp->def);
    }
    return 1;
}

static bool whole(double v)
{
    return v == (double) (int) v;
}

static int setting_element(json* j, void* user)
{
    manifest* mf = user;
    setting_spec sp;
    memset(&sp, 0, sizeof sp);
    if (json_object(j, setting_spec_field, &sp) != 0) {
        snprintf(mf->content_error, sizeof mf->content_error,
            "setting %d in its \"settings\" can't be read. Check for a key over %d characters or a "
            "label over %d", mf->n_settings + 1, TGG_DECL_SYMBOL_SIZE - 1, 63);
        return -1;
    }
    tgg_setting* d = xrealloc(NULL, sizeof *d);
    memset(d, 0, sizeof *d);
    d->label = xstrdup(sp.label[0] != '\0' ? sp.label : sp.key);
    const char* why = NULL;
    if (sp.n_choices > 0) {
        d->kind = TGG_SETTING_KIND_CHOICE;
        d->choices = (const char* const*) sp.choices;
        d->n_choices = sp.n_choices;
        d->max = sp.n_choices - 1;
        if (sp.has_def) {
            int c = 0;
            while (c < sp.n_choices && (!sp.def_is_text || strcmp(sp.choices[c], sp.def_text) != 0)) {
                c++;
            }
            if (c == sp.n_choices) {
                why = "a \"default\" that is one of its \"choices\"";
            }
            d->def = c;
        }
    } else if (sp.def_is_bool) {
        d->kind = TGG_SETTING_KIND_BOOL;
        d->def = sp.def_bool;
        d->max = 1;
    } else if (sp.has_min || sp.has_max) {
        d->kind = TGG_SETTING_KIND_INT;
        d->min = (int) sp.min;
        d->max = (int) sp.max;
        d->def = sp.has_def ? (int) sp.def : d->min;
        if (!sp.has_min || !sp.has_max || !whole(sp.min) || !whole(sp.max) || sp.min > sp.max ||
            (sp.has_def && (sp.def_is_text || !whole(sp.def) || sp.def < sp.min || sp.def > sp.max))) {
            why = "a whole \"min\" and \"max\", and a \"default\" between them";
        }
    } else if (sp.def_is_text) {
        d->kind = TGG_SETTING_KIND_TEXT;
        d->def_text = xstrdup(sp.def_text);
    } else {
        why = "\"choices\", a true or false \"default\", a \"min\" and \"max\", or a text "
              "\"default\"";
    }
    if (why != NULL) {
        snprintf(mf->content_error, sizeof mf->content_error, "setting \"%s\" in its \"settings\" "
            "needs %s", sp.key, why);
        return -1;
    }
    d->size = d->kind == TGG_SETTING_KIND_TEXT ? SCRIPT_TEXT_SIZE : sizeof(int);
    d->var = xrealloc(NULL, d->size);
    memset(d->var, 0, d->size);
    if (sp.local) {
        d->kind |= TGG_SETTING_LOCAL;
    }
    mf->settings = xrealloc(mf->settings, (size_t) (mf->n_settings + 1) * sizeof *mf->settings);
    tgg_decl* r = &mf->settings[mf->n_settings++];
    memset(r, 0, sizeof *r);
    r->magic = TGG_DECL_MAGIC;
    r->kind = TGG_KIND_SETTING;
    snprintf(r->symbol, sizeof r->symbol, "%s", sp.key);
    r->fn = d;
    return 0;
}

static int manifest_field(json* j, const char* key, void* user)
{
    manifest* m = user;
    char* field = NULL;
    size_t cap = 0;
    if (strcmp(key, "depends") == 0) {
        return json_object(j, depends_field, m);
    } else if (strcmp(key, "content") == 0) {
        return json_object(j, content_field, m);
    } else if (strcmp(key, "api") == 0) {
        field = m->api, cap = sizeof m->api;
    } else if (strcmp(key, "id") == 0) {
        field = m->id, cap = sizeof m->id;
    } else if (strcmp(key, "version") == 0) {
        field = m->version, cap = sizeof m->version;
    } else if (strcmp(key, "name") == 0) {
        field = m->name, cap = sizeof m->name;
    } else if (strcmp(key, "entry") == 0) {
        field = m->entry, cap = sizeof m->entry;
    } else if (strcmp(key, "source") == 0) {
        field = m->source, cap = sizeof m->source;
    } else if (strcmp(key, "class") == 0) {
        field = m->class_, cap = sizeof m->class_;
    } else if (strcmp(key, "api_version") == 0) {
        field = m->api_version, cap = sizeof m->api_version;
    } else if (strcmp(key, "netplay") == 0) {
        m->has_netplay = true;
    } else if (strcmp(key, "script") == 0) {
        return json_bool(j, &m->script);
    } else if (strcmp(key, "settings") == 0) {
        m->has_settings = true;
        return json_array(j, setting_element, m);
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

/* "<menu>/<entry>": two ids */
static bool valid_menu_id(const char* id)
{
    const char* slash = strchr(id, '/');
    if (slash == NULL || slash == id || (size_t) (slash - id) > TGG_ID_MAX) {
        return false;
    }
    char menu[TGG_ID_MAX + 1];
    memcpy(menu, id, (size_t) (slash - id));
    menu[slash - id] = '\0';
    return valid_id(menu) && valid_id(slash + 1);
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
#define DOC_REFUSED "ship/debugging#refused-mods"
#define DOC_HOOKS "native/hooks#what-cant-be-hooked"
#define DOC_STATICS "native/hooks#static-functions-and-data"
#define DOC_REPLACE "native/hooks#before-after-replace"
#define DOC_EVENTS "reference/events#every-event"
#define DOC_ID "reference/manifest#ids"
#define DOC_MANIFEST "reference/manifest"
#define DOC_DEPENDS "reference/manifest#dependencies"
#define DOC_NETPLAY "reference/manifest#what-counts-for-netplay"
#define DOC_API "native/writing#mods-that-build-on-each-other"
#define DOC_SCRIPTS "concepts/sim-and-view"
#define DOC_SCRIPT_API "concepts/sim-and-view#calling-a-native-mod"
#define DOC_SCREENS "guides/screens"
#define DOC_MENUS "reference/menu"
#define DOC_SETTINGS "guides/settings"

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

/* Why a mod stamped display (manifest "class") can't be one, or NULL: a
 * function it replaces, or input it rewrites before netplay sends it
 * (pad_read). Any other change it makes to a match desyncs, which the frame
 * checksums catch. */
static const char* display_blocker(const mod* m)
{
    for (int r = 0; r < m->n_records; r++) {
        if (m->records[r].kind == TGG_KIND_REPLACE) {
            return "it replaces a game function";
        }
        if (m->records[r].kind == TGG_KIND_EVENT && strcmp(m->records[r].symbol, "pad_read") == 0) {
            return "it rewrites input (pad_read)";
        }
    }
    return NULL;
}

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
    bool abi = false, target = false, api_version = false, init = false, experimental = false;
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
            /* Every source file carries the target and API, and every one
             * a game-tier mod compiles with tgg/game/ its layout. */
            if (strcmp(d->symbol, tgg_game_abi) != 0) {
                refuse(m, "built for game layout %s, but this game is %s. Rebuild it", d->symbol,
                    tgg_game_abi);
            }
            abi = true;
            break;
        case TGG_KIND_TARGET:
            if (strcmp(d->symbol, tgg_game_target) != 0) {
                refuse(m, "built for %s, but this game is %s", d->symbol, tgg_game_target);
            }
            target = true;
            break;
        case TGG_KIND_API_VERSION: {
            /* A mod built for 1.a loads on 1.b when b >= a: minors only add */
            int major = -1, minor = -1;
            if (sscanf(d->symbol, "%d.%d", &major, &minor) != 2) {
                refuse(m, "its library has a damaged record");
            } else if (major != TGG_API_MAJOR) {
                refuse(m, "it's for tgg-melee API %s, and you have %s. It needs a version of the mod made for API %d",
                       d->symbol, api, TGG_API_MAJOR);
            } else if (minor > TGG_API_MINOR) {
                refuse(m, "it needs tgg-melee API %s, and you have %s. Update tgg-melee", d->symbol, api);
            }
            m->api_minor = minor;
            api_version = true;
            break;
        }
        case TGG_KIND_EXPERIMENTAL:
            experimental = true;
            break;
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
            /* The same name more than once is the same function: every
             * source file that includes the provider's header declares it */
            if (d->symbol[0] == '\0' || strchr(d->symbol, '/') != NULL) {
                refuse_at(m, DOC_API, "exports a malformed name \"%s\"", d->symbol);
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
        case TGG_KIND_CONTENT: {
            const char* colon = strchr(d->symbol, ':');
            const bool menu = strncmp(d->symbol, "menu-add:", 9) == 0 ||
                              strncmp(d->symbol, "menu-change:", 12) == 0;
            if (menu) {
                if (!valid_menu_id(colon + 1)) {
                    refuse_at(m, DOC_MENUS, "declares %s, which isn't a menu entry id like \"main/vs\"",
                        d->symbol);
                }
            } else if (strncmp(d->symbol, "stage:", 6) == 0) {
                /* A stage's code: the stage is in the manifest */
                int s = 0;
                while (s < m->n_stages && strcmp(m->stages[s].id, d->symbol + 6) != 0) {
                    s++;
                }
                if (s == m->n_stages) {
                    refuse_at(m, DOC_MANIFEST, "has code for the stage \"%s\", but its manifest's "
                        "\"content\" doesn't add it", d->symbol + 6);
                }
            } else if (strncmp(d->symbol, "screen:", 7) != 0 || colon == NULL || !valid_id(colon + 1)) {
                refuse_at(m, DOC_SCREENS, "declares content \"%s\", which isn't a screen with a valid id",
                    d->symbol);
            }
            for (int e = 0; e < i; e++) {
                if (m->records[e].kind == TGG_KIND_CONTENT &&
                    strcmp(m->records[e].symbol, d->symbol) == 0) {
                    refuse_at(m, DOC_SCREENS, "declares %s twice", d->symbol);
                }
            }
            break;
        }
        case TGG_KIND_SETTING:
            if (!valid_id(d->symbol)) {
                refuse_at(m, DOC_SETTINGS, "declares a setting with the key \"%s\". Keys use a-z, "
                    "0-9, '.', '-' and '_'", d->symbol);
            }
            for (int e = 0; e < i; e++) {
                if (m->records[e].kind == TGG_KIND_SETTING &&
                    strcmp(m->records[e].symbol, d->symbol) == 0) {
                    refuse_at(m, DOC_SETTINGS, "declares the setting %s twice", d->symbol);
                }
            }
            break;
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
                        "can't hook %s with %s. It returns a struct through a hidden pointer, "
                        "which shifts its arguments, so use TGG_REPLACE",
                        d->symbol, d->kind == TGG_KIND_BEFORE ? "TGG_BEFORE" : "TGG_AFTER");
                    break;
                }
                if (sites > 0) {
                    warn_at(m, DOC_HOOKS, "%s has %u call site%s the compiler inlined, and the hook doesn't run "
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
    if (m->refused == NULL && (!target || !api_version)) {
        refuse(m, "its library wasn't built against this game's SDK");
    }
    /* Experimental parts can change in any minor, so such a mod loads only on
     * the minor it was built for */
    if (m->refused == NULL && experimental && m->api_minor != TGG_API_MINOR) {
        refuse(m, "it uses experimental parts of tgg-melee API %d.%d, which changed in %s. Rebuild it",
               TGG_API_MAJOR, m->api_minor, api);
    }
    /* A mod with no layout is stable tier: it names nothing of the game's
     * but the runtime (tgg_*), so it loads on any layout. One that names
     * the game anyway was built without the SDK's game tier. */
    m->stable = !abi;
    for (int i = 0; i < m->n_records && m->stable && m->refused == NULL; i++) {
        const tgg_decl* d = &m->records[i];
        if (d->magic != TGG_DECL_MAGIC) {
            continue;
        }
        if (d->kind == TGG_KIND_BEFORE || d->kind == TGG_KIND_AFTER || d->kind == TGG_KIND_REPLACE ||
            (d->kind == TGG_KIND_SYMBOL && strncmp(d->symbol, "tgg_", 4) != 0) ||
            (d->kind == TGG_KIND_CONTENT && strncmp(d->symbol, "stage:", 6) == 0)) {
            refuse(m, "names the game's %s, but its library has no game layout. Build it with "
                "the SDK's game tier (tgg/game/)", d->symbol);
        }
    }
}

static int by_name(const void* a, const void* b)
{
    return strcmp(*(char* const*) a, *(char* const*) b); /* bytes, whatever the locale */
}

/* Reads one folder; returns false when it isn't a mod at all. */
static void hash_script_file(const char* name, const void* data, size_t len, void* user)
{
    tgg_sha256_update(user, name, strlen(name) + 1);
    tgg_sha256_update(user, data, len);
}

/* A script mod (script.cpp): its files are listed, not yet run. Its class
 * follows from the list: a gameplay script counts, others are free. */
static void open_script(mod* m, const manifest* mf)
{
    m->script = true;
    m->stable = true;
    const int index = (int) (m - g_mods);
    /* The lowest API version its names need, as tgg mod build packed it. A
     * script made for a newer minor would name things this game doesn't have */
    if (mf->api_version[0] != '\0') {
        int major = -1, minor = -1;
        char api[16];
        snprintf(api, sizeof api, "%d.%d", TGG_API_MAJOR, TGG_API_MINOR);
        if (sscanf(mf->api_version, "%d.%d", &major, &minor) != 2) {
            refuse_at(m, DOC_MANIFEST, "its manifest's \"api_version\" isn't a version");
            return;
        }
        if (major != TGG_API_MAJOR) {
            refuse(m, "it's for tgg-melee API %s, and you have %s. It needs a version of the mod made for API %d",
                   mf->api_version, api, TGG_API_MAJOR);
            return;
        }
        if (minor > TGG_API_MINOR) {
            refuse(m, "it needs tgg-melee API %s, and you have %s. Update tgg-melee", mf->api_version, api);
            return;
        }
        m->api_minor = minor;
    }
    char* lib = xasprintf("%s/%s", m->path, tgg_plat_library_name());
    FILE* probe = fopen(lib, "rb");
    free(lib);
    if (probe != NULL) {
        fclose(probe);
        refuse_at(m, DOC_MANIFEST, "a script mod ships no library (%s)", tgg_plat_library_name());
        return;
    }
    for (int i = 0; i < mf->n_settings; i++) {
        const char* key = mf->settings[i].symbol;
        if (!valid_id(key)) {
            refuse_at(m, DOC_SETTINGS, "has a setting with the key \"%s\". Keys use a-z, 0-9, '.', '-' "
                "and '_'", key);
            return;
        }
        for (int e = 0; e < i; e++) {
            if (strcmp(mf->settings[e].symbol, key) == 0) {
                refuse_at(m, DOC_SETTINGS, "has the setting %s twice", key);
                return;
            }
        }
    }
    m->records = mf->settings;
    m->n_records = mf->n_settings;
    m->live = m->records;
    m->pads = xrealloc(NULL, (size_t) (m->n_records + 1) * sizeof *m->pads);
    memset(m->pads, 0, (size_t) (m->n_records + 1) * sizeof *m->pads);
    tgg_script_opened so;
    tgg_script_open(index, m->id, m->path, &so);
    if (so.refused[0] != '\0') {
        refuse_at(m, DOC_SCRIPTS, "%s", so.refused);
        return;
    }
    tgg_sha256 s;
    tgg_sha256_init(&s);
    tgg_script_each_file(index, hash_script_file, &s);
    tgg_sha256_final(&s, m->lib_sha256);
    if (strcmp(mf->class_, "offline") == 0) {
        m->offline = true;
        snprintf(m->free_note, sizeof m->free_note, "an offline script: off in netplay");
        tgg_mods_log("%s: offline", m->id);
    } else if (so.gameplay) {
        /* Not why_buf: g_mods moves while the folder is scanned */
        count(m, xasprintf("a gameplay script: %s", so.why));
        tgg_mods_log("%s: gameplay (%s)", m->id, so.why);
    } else {
        m->display = true;
        snprintf(m->free_note, sizeof m->free_note, "a display script");
        tgg_mods_log("%s: display", m->id);
    }
}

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
        /* A standalone MEP-1 asset pack folder (pack.json without manifest.json)
         * is loaded by host/mods.c, not the code mod loader. */
        char* pack = xasprintf("%s/pack.json", path);
        FILE* probe = fopen(pack, "rb");
        free(pack);
        if (probe != NULL) {
            fclose(probe);
        } else {
            tgg_mods_log("%s: skipped, it has no manifest.json (see %s/ship/debugging#refused-mods)",
                name, tgg_game_docs_url);
        }
        free(path);
        return false;
    }
    manifest mf;
    memset(&mf, 0, sizeof mf);
    json j = {(const char*) text, (const char*) text + size};
    const int parsed = json_object(&j, manifest_field, &mf);
    free(text);
    m->fighters = mf.fighters;
    m->n_fighters = mf.n_fighters;
    m->costumes = mf.costumes;
    m->n_costumes = mf.n_costumes;
    m->stages = mf.stages;
    m->n_stages = mf.n_stages;
    m->deps = mf.deps;
    m->n_deps = mf.n_deps;
    if (parsed != 0) {
        if (mf.content_error[0] != '\0') {
            refuse_at(m, DOC_MANIFEST, "%s", mf.content_error);
            return true;
        }
        refuse_at(m, DOC_MANIFEST, "its manifest.json is not valid JSON");
        return true;
    }
    if (strcmp(mf.api, TGG_MANIFEST_API) != 0) {
        refuse_at(m, DOC_MANIFEST, "its manifest is for \"%s\", but this game reads %s", mf.api, TGG_MANIFEST_API);
        return true;
    }
    if (mf.has_netplay) {
        refuse_at(m, DOC_NETPLAY, "its manifest has a \"netplay\" field. The game works that out itself now, "
                  "so just remove it");
        return true;
    }
    if (strcmp(mf.id, name) != 0) {
        refuse_at(m, DOC_ID, "the folder has to be named after the mod's id, \"%s\"", mf.id);
        return true;
    }
    if (!valid_id(mf.id)) {
        refuse_at(m, DOC_ID, "an id is 1 to 64 of a-z, 0-9, '.', '-' and '_'");
        return true;
    }
    version v;
    if (!parse_version(mf.version, &v)) {
        refuse_at(m, DOC_MANIFEST, "its manifest needs a version, like \"1.0.0\"");
        return true;
    }
    snprintf(m->version, sizeof m->version, "%s", mf.version);
    snprintf(m->source, sizeof m->source, "%s", mf.source);
    snprintf(m->name, sizeof m->name, "%s", mf.name);
    for (int i = 0; i < m->n_deps; i++) {
        if (!valid_id(m->deps[i].id) || in_range(m->deps[i].range, "0.0.0") < 0) {
            refuse_at(m, DOC_DEPENDS, "depends on \"%s\", but \"%s\" isn't a version range", m->deps[i].id,
                m->deps[i].range);
            return true;
        }
    }

    /* Added fighters are gameplay content: the mod counts, whatever else it has */
    for (int i = 0; i < m->n_fighters; i++) {
        const tgg_mods_fighter* f = &m->fighters[i];
        if (!valid_id(f->id) || f->base[0] == '\0') {
            refuse_at(m, DOC_MANIFEST, "fighter %d in its \"content\" needs an \"id\" (a-z, 0-9, '.', '-', '_') "
                      "and a \"base\" like \"melee/mario\"", i + 1);
            return true;
        }
    }
    if (m->n_fighters > 0) {
        count(m, "adds fighters");
    }
    /* An added costume is looks unless its file says otherwise, which the game
     * finds out where it loads it (host_costume_file) */
    for (int i = 0; i < m->n_costumes; i++) {
        const tgg_mods_costume* c = &m->costumes[i];
        if (!valid_id(c->id) || c->fighter[0] == '\0' || c->file[0] == '\0' || c->like < 0) {
            refuse_at(m, DOC_MANIFEST, "costume %d in its \"content\" needs an \"id\" (a-z, 0-9, '.', "
                      "'-', '_'), a \"fighter\" like \"melee/fox\", a \"file\" in assets/, and a \"like\" "
                      "(the costume it's based on, 0 is the first)", i + 1);
            return true;
        }
    }
    /* So are added stages */
    for (int i = 0; i < m->n_stages; i++) {
        const tgg_mods_stage* s = &m->stages[i];
        if (!valid_id(s->id) || s->base[0] == '\0') {
            refuse_at(m, DOC_MANIFEST, "stage %d in its \"content\" needs an \"id\" (a-z, 0-9, '.', '-', '_') "
                      "and a \"base\" like \"melee/final-destination\"", i + 1);
            return true;
        }
    }
    if (m->n_stages > 0) {
        count(m, "adds stages");
    }

    if (mf.entry[0] != '\0') {
        refuse_at(m, DOC_MANIFEST, "its manifest has an \"entry\". The library is always %s now, so just remove it",
                  tgg_plat_library_name());
        return true;
    }
    if (mf.script) {
        open_script(m, &mf);
        return true;
    }
    if (mf.has_settings) {
        refuse_at(m, DOC_SETTINGS, "has \"settings\" in its manifest, which only script mods use. A C mod "
            "declares its own with TGG_SETTING_*");
        return true;
    }

    /* The library: mod.so (mod.dll on Windows) if there is one. A mod without
     * one ships files alone. */
    file = xasprintf("%s/%s", path, tgg_plat_library_name());
    FILE* probe = fopen(file, "rb");
    if (probe == NULL) {
        free(file);
        return true;
    }
    fclose(probe);
    m->lib = file;
    count(m, "code");
    uint8_t* lib = read_file(file, TGG_LIB_MAX, &size);
    if (lib == NULL) {
        refuse(m, "can't read %s", tgg_plat_library_name());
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
    if (strcmp(mf.class_, "offline") == 0 && m->refused == NULL) {
        /* The author may say so: the port switches it off for a whole netplay
         * session, so it never needs to match another game */
        m->offline = true;
        m->counted = false;
        m->why_counted = NULL;
        snprintf(m->free_note, sizeof m->free_note, "an offline mod: off in netplay");
    }
    if (strcmp(mf.class_, "display") == 0 && m->refused == NULL) {
        const char* blocker = display_blocker(m);
        if (blocker == NULL) {
            m->display = true;
            m->counted = false;
            m->why_counted = NULL;
            snprintf(m->free_note, sizeof m->free_note, "a reviewed display mod");
        } else {
            tgg_mods_log("%s: reviewed as a display mod, but %s, so it counts", m->id, blocker);
        }
    }
    return true;
}

int tgg_mods_scan(const char* dir)
{
    char** names;
    const int n = dir != NULL ? tgg_plat_list_dir(dir, &names) : -1;
    if (n < 0) {
        return g_n_mods; /* no mods directory: the game runs without mods */
    }
    if (n > 1) {
        qsort(names, (size_t) n, sizeof *names, by_name);
    }
    for (int i = 0; i < n; i++) {
        /* A folder starting with a dot is turned off. */
        char* path = names[i][0] != '.' ? xasprintf("%s/%s", dir, names[i]) : NULL;
        if (path != NULL && tgg_plat_is_dir(path)) {
            g_mods = xrealloc(g_mods, (size_t) (g_n_mods + 1) * sizeof *g_mods);
            mod* m = &g_mods[g_n_mods];
            if (open_mod(dir, names[i], m)) {
                g_n_mods++;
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
    return g_mods[i].lib != NULL;
}

int tgg_mods_fighters(int i, const tgg_mods_fighter** fighters)
{
    *fighters = g_mods[i].fighters;
    return g_mods[i].n_fighters;
}

int tgg_mods_costumes(int i, const tgg_mods_costume** costumes)
{
    *costumes = g_mods[i].costumes;
    return g_mods[i].n_costumes;
}

int tgg_mods_stages(int i, const tgg_mods_stage** stages)
{
    *stages = g_mods[i].stages;
    return g_mods[i].n_stages;
}

int tgg_mods_depends_on(int i, const char* id)
{
    for (int k = 0; k < g_mods[i].n_deps; k++) {
        if (strcmp(g_mods[i].deps[k].id, id) == 0) {
            return 1;
        }
    }
    return 0;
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
            refuse_at(m, DOC_DEPENDS, "depends on %s %s, but %s is installed", d->id, d->range, other->version);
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
        } else if (d->kind == TGG_KIND_CONTENT && strncmp(d->symbol, "menu-change:", 12) == 0) {
            for (int k = 0; k < g_n_order; k++) {
                const mod* o = &g_mods[g_order[k]];
                for (int r = 0; r < o->n_records; r++) {
                    if (o->records[r].kind == TGG_KIND_CONTENT &&
                        strcmp(o->records[r].symbol, d->symbol) == 0) {
                        refuse_at(m, DOC_MENUS, "conflicts with %s, since both change %s", o->id,
                            d->symbol + 12);
                    }
                }
            }
        } else if (d->kind == TGG_KIND_REPLACE) {
            for (int k = 0; k < g_n_order; k++) {
                const mod* o = &g_mods[g_order[k]];
                for (int r = 0; r < o->n_records; r++) {
                    if (o->records[r].kind == TGG_KIND_REPLACE && o->pads[r] == m->pads[i]) {
                        refuse_at(m, DOC_REPLACE, "conflicts with %s, since both replace %s", o->id, d->symbol);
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

/* ---- What a native mod offers scripts ----------------------------------------
 * assets/script-api.json, each function as the curated table (mods/api/curated.json)
 * describes one:
 *
 *     {"functions": [{"name": "drill", "export": "practice_drill@1",
 *                     "returns": "string", "params": [], "doc": "..."}]}
 *
 * "export" is the TGG_EXPORT name (TGG_API's "name@major"), "name" when left
 * out. Plain types only (int, bool, float, string; void for no result), up to
 * TGG_SCRIPT_API_PARAMS parameters. The port calls each with its own typed
 * call (script_native.inc), so the table must match the C function. */

#define SCRIPT_API_MAX 64

typedef struct {
    tgg_mods_script_fn* fn;
    char export_[96];
    char returns[16];
    int n_params;
    const char* why;
} script_fn_read;

static char script_type(const char* t, bool result)
{
    return strcmp(t, "int") == 0      ? 'i'
           : strcmp(t, "bool") == 0   ? 'b'
           : strcmp(t, "float") == 0  ? 'f'
           : strcmp(t, "string") == 0 ? 's'
           : result && strcmp(t, "void") == 0 ? 'v'
                                              : 0;
}

/* ["name", "type"] */
static int script_param(json* j, void* user)
{
    script_fn_read* r = user;
    char name[32], type[16];
    if (r->n_params == TGG_SCRIPT_API_PARAMS) {
        r->why = "takes more than 4 parameters";
        return -1;
    }
    json_ws(j);
    if (j->p >= j->end || *j->p++ != '[') {
        return -1;
    }
    json_ws(j);
    if (json_string(j, name, sizeof name) != 0) {
        return -1;
    }
    json_ws(j);
    if (j->p >= j->end || *j->p++ != ',') {
        return -1;
    }
    json_ws(j);
    if (json_string(j, type, sizeof type) != 0) {
        return -1;
    }
    json_ws(j);
    if (j->p >= j->end || *j->p++ != ']') {
        return -1;
    }
    const char t = script_type(type, false);
    if (t == 0) {
        r->why = "has a parameter that isn't an int, bool, float or string";
        return -1;
    }
    r->fn->params[r->n_params] = t;
    snprintf(r->fn->param_names[r->n_params], sizeof r->fn->param_names[0], "%s", name);
    r->n_params++;
    return 0;
}

static int script_fn_field(json* j, const char* key, void* user)
{
    script_fn_read* r = user;
    if (strcmp(key, "name") == 0) {
        return json_string(j, r->fn->name, sizeof r->fn->name);
    }
    if (strcmp(key, "export") == 0) {
        return json_string(j, r->export_, sizeof r->export_);
    }
    if (strcmp(key, "returns") == 0) {
        return json_string(j, r->returns, sizeof r->returns);
    }
    if (strcmp(key, "params") == 0) {
        return json_array(j, script_param, r);
    }
    return 1;
}

typedef struct {
    mod* m;
    const char* why;
    char name[48]; /* the function the error is in */
} script_api_read;

static int script_fn(json* j, void* user)
{
    script_api_read* a = user;
    mod* m = a->m;
    if (m->n_script_fns == SCRIPT_API_MAX) {
        a->why = "offers more than 64 functions";
        return -1;
    }
    m->script_fns = xrealloc(m->script_fns, (size_t) (m->n_script_fns + 1) * sizeof *m->script_fns);
    tgg_mods_script_fn* fn = &m->script_fns[m->n_script_fns];
    memset(fn, 0, sizeof *fn);
    script_fn_read r = {.fn = fn};
    snprintf(r.returns, sizeof r.returns, "void");
    if (json_object(j, script_fn_field, &r) != 0) {
        a->why = r.why;
        snprintf(a->name, sizeof a->name, "%s", fn->name);
        return -1;
    }
    snprintf(a->name, sizeof a->name, "%s", fn->name);
    bool ok = fn->name[0] >= 'a' && fn->name[0] <= 'z';
    for (const char* c = fn->name; *c != '\0'; c++) {
        ok = ok && ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_');
    }
    if (!ok) {
        a->why = "has a function name that isn't a-z, 0-9 and '_', starting with a letter";
        return -1;
    }
    for (int i = 0; i < m->n_script_fns; i++) {
        if (strcmp(m->script_fns[i].name, fn->name) == 0) {
            a->why = "names a function twice";
            return -1;
        }
    }
    fn->returns = script_type(r.returns, true);
    if (fn->returns == 0) {
        a->why = "has a result that isn't an int, bool, float, string or void";
        return -1;
    }
    fn->fn = live_export(m, r.export_[0] != '\0' ? r.export_ : fn->name);
    if (fn->fn == NULL) {
        a->why = "names a function the library doesn't export";
        return -1;
    }
    m->n_script_fns++;
    return 0;
}

static int script_api_field(json* j, const char* key, void* user)
{
    return strcmp(key, "functions") == 0 ? json_array(j, script_fn, user) : 1;
}

/* Reads assets/script-api.json, if the mod has one; false (refused) when it's wrong */
static bool read_script_api(mod* m)
{
    char* file = xasprintf("%s/assets/script-api.json", m->path);
    size_t size;
    uint8_t* text = read_file(file, TGG_MANIFEST_MAX, &size);
    free(file);
    if (text == NULL) {
        return true;
    }
    script_api_read a = {.m = m};
    json j = {(const char*) text, (const char*) text + size};
    const int rc = json_object(&j, script_api_field, &a);
    free(text);
    if (rc != 0) {
        free(m->script_fns);
        m->script_fns = NULL;
        m->n_script_fns = 0;
        if (a.name[0] != '\0') {
            refuse_at(m, DOC_SCRIPT_API, "its assets/script-api.json %s (%s)",
                      a.why != NULL ? a.why : "is not valid JSON", a.name);
        } else {
            refuse_at(m, DOC_SCRIPT_API, "its assets/script-api.json %s",
                      a.why != NULL ? a.why : "is not valid JSON");
        }
        return false;
    }
    return true;
}

int tgg_mods_script_api(const char* id, const tgg_mods_script_fn** fns)
{
    for (int i = 0; id != NULL && i < g_n_order; i++) {
        const int k = g_order[i];
        const mod* m = &g_mods[k];
        if (m->loaded && strcmp(m->id, id) == 0) {
            if (tgg_mods_is_off(k)) {
                return -1;
            }
            /* A counted mod can change the match, and a display script that called it would
             * too, on one side of a netplay session: only free mods offer scripts functions */
            *fns = m->script_fns;
            return m->counted ? 0 : m->n_script_fns;
        }
    }
    return -1;
}

#include "script_native.inc"

static unsigned native_class(char t)
{
    return t == 'i' || t == 'b' ? 1u : t == 'f' ? 2u : t == 's' ? 3u : 0u;
}

int tgg_mods_script_call(const tgg_mods_script_fn* f, const tgg_native_value* args, tgg_native_value* out)
{
    unsigned shape = native_class(f->returns);
    for (int k = 0; k < TGG_SCRIPT_API_PARAMS && f->params[k] != '\0'; k++) {
        shape |= native_class(f->params[k]) << (2 * (k + 1));
    }
    return tgg_native_call(f->fn, shape, args, out);
}

static bool load_one(mod* m)
{
    if (m->refused != NULL) {
        return false; /* after the load order: the registries refused it */
    }
    for (int k = 0; k < m->n_deps; k++) {
        const mod* d = find_mod(m->deps[k].id, strlen(m->deps[k].id));
        if (!d->loaded) {
            refuse_at(m, DOC_DEPENDS, "depends on %s, which didn't load", d->id);
            return false;
        }
    }
    if (m->script) {
        char why[640];
        if (!tgg_script_start((int) (m - g_mods), why, sizeof why)) {
            refuse_at(m, DOC_SCRIPTS, "%s", why);
            return false;
        }
        m->loaded = true;
        return true;
    }
    if (m->lib == NULL) {
        m->loaded = true;
        return true;
    }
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
    if (!read_script_api(m)) {
        return false;
    }
    m->loaded = true;
    return true;
}

/* Lists a variable rollback saves and restores, as "owner:name". */
static void add_state(const char* owner, const tgg_state_decl* s, bool local)
{
    char* name = xasprintf("%s:%s", owner, s->name);
    g_state = xrealloc(g_state, (size_t) (g_n_state + 1) * sizeof *g_state);
    g_state[g_n_state++] = (tgg_state_region) {name, s->var, (size_t) s->size, local, false};
}

/* A script's state block (script.cpp): compared as the bytes it uses */
static void add_script_state(const mod* m, int index)
{
    size_t len;
    void* block = tgg_script_block(index, &len);
    if (block != NULL) {
        char* name = xasprintf("%s:state", m->id);
        g_state = xrealloc(g_state, (size_t) (g_n_state + 1) * sizeof *g_state);
        g_state[g_n_state++] = (tgg_state_region) {name, block, len, m->display || m->offline, true};
    }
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
            /* An offline mod never counts: during netplay its hooks and events
             * are off, and only its exported functions still answer */
            if (dep != NULL && !dep->counted && !dep->offline) {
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

    add_state("tgg", tgg_events_state(), false);
    for (int i = 0; i < g_n_order; i++) {
        mod* m = &g_mods[g_order[i]];
        if (m->script) {
            tgg_script_subscribe(g_order[i]);
            add_script_state(m, g_order[i]);
        }
        for (int r = 0; r < m->n_records; r++) {
            const tgg_decl* d = &m->live[r];
            if (d->kind == TGG_KIND_BEFORE || d->kind == TGG_KIND_AFTER ||
                d->kind == TGG_KIND_REPLACE) {
                tgg_hook_add((int) d->kind, m->pads[r], d->symbol, d->fn, g_order[i], m->id);
            } else if (d->kind == TGG_KIND_EVENT) {
                tgg_event_subscribe(tgg_event_id(d->symbol), d->fn, g_order[i]);
            } else if (d->kind == TGG_KIND_STATE) {
                add_state(m->id, (const tgg_state_decl*) d, m->display || m->offline);
            }
        }
        if (m->counted) {
            tgg_mods_log("%s %s (%scounted: %s%s)", m->id, m->version,
                m->stable ? "stable tier, " : "", m->why_counted, m->needed_by);
        } else {
            tgg_mods_log("%s %s (%sfree: %s)", m->id, m->version,
                m->stable && !m->script && m->n_records > 0 ? "stable tier, " : "", m->free_note[0] != '\0' ? m->free_note : "data only");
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
static char g_versions_id[17];
static char g_set_names[1024];
static char g_all_id[17];
static char g_display_names[1024];

static void hash_settings(tgg_sha256* s, int mod);

/* Again whenever a counted mod's setting changes */
static void apply_env(const char* name);

static void compute_set_id(void)
{
    g_set_id[0] = '\0';
    g_versions_id[0] = '\0';
    g_set_names[0] = '\0';
    /* Every mod that loaded, display mods too, for peers who want every mod to
     * match; and the display mods by name, for telling a player what differs */
    g_display_names[0] = '\0';
    tgg_sha256 a;
    tgg_sha256_init(&a);
    for (int i = 0; i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        if (m->offline) {
            continue; /* never part of a netplay identity */
        }
        tgg_sha256_update(&a, m->id, strlen(m->id) + 1);
        tgg_sha256_update(&a, m->version, strlen(m->version) + 1);
        tgg_sha256_update(&a, m->source, strlen(m->source) + 1);
        if (m->display) {
            const size_t at = strlen(g_display_names);
            snprintf(g_display_names + at, sizeof g_display_names - at, "%s%s %s",
                     at > 0 ? ", " : "", m->id, m->version);
        }
    }
    uint8_t all[32];
    tgg_sha256_final(&a, all);
    for (int i = 0; i < 8; i++) {
        snprintf(g_all_id + 2 * i, 3, "%02x", all[i]);
    }
    int counted = 0;
    for (int i = 0; i < g_n_order; i++) {
        counted += g_mods[g_order[i]].counted;
    }
    if (counted == 0 && g_n_files == 0) {
        return;
    }
    tgg_sha256 s, v;
    tgg_sha256_init(&s);
    tgg_sha256_init(&v);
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
        hash_settings(&s, g_order[i]);
        tgg_sha256_update(&v, m->id, strlen(m->id) + 1);
        tgg_sha256_update(&v, m->version, strlen(m->version) + 1);
        tgg_sha256_update(&v, m->source, strlen(m->source) + 1);
        hash_settings(&v, g_order[i]);
    }
    if (g_n_files > 1) {
        qsort(g_files, (size_t) g_n_files, sizeof *g_files, by_path);
    }
    for (int i = 0; i < g_n_files; i++) {
        tgg_sha256_update(&s, g_files[i].path, strlen(g_files[i].path) + 1);
        tgg_sha256_update(&s, g_files[i].sha256, 32);
        tgg_sha256_update(&v, g_files[i].path, strlen(g_files[i].path) + 1);
        tgg_sha256_update(&v, g_files[i].sha256, 32);
    }
    uint8_t digest[32];
    tgg_sha256_final(&s, digest);
    for (int i = 0; i < 8; i++) {
        snprintf(g_set_id + 2 * i, 3, "%02x", digest[i]);
    }
    tgg_sha256_final(&v, digest);
    for (int i = 0; i < 8; i++) {
        snprintf(g_versions_id + 2 * i, 3, "%02x", digest[i]);
    }
    tgg_mods_log("mod-set id %s, from %s%s%d counted files", g_set_id, names,
        names[0] != '\0' ? " and " : "", g_n_files);
    if (getenv("TGG_TEST_UNSYNCED_SET") != NULL) {
        tgg_mods_log("TGG_TEST_UNSYNCED_SET: for tests, settings the mod-set id doesn't include");
        apply_env("TGG_TEST_UNSYNCED_SET");
    }
}

void tgg_mods_init(void)
{
    for (int i = 0; i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        if (m->script) {
            tgg_script_init(g_order[i]);
            continue;
        }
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

const char* tgg_mod_set_versions(void)
{
    return g_versions_id;
}

const char* tgg_mod_set_all(void)
{
    return g_all_id;
}

const char* tgg_mod_set_display(void)
{
    return g_display_names;
}

int tgg_mods_state(const tgg_state_region** regions)
{
    *regions = g_state;
    return g_n_state;
}

size_t tgg_mods_state_used(const tgg_state_region* region)
{
    const tgg_script_block_t* b = region->ptr;
    return offsetof(tgg_script_block_t, data) + b->len;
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

/* ---- Offline mods ------------------------------------------------------------
 * A mod of class "offline" is off while a netplay session is on: no hooks (a
 * replacement calls the original), no events, no screens, no menu entries. */

bool tgg_mod_offline(int mod)
{
    return mod >= 0 && mod < g_n_mods && g_mods[mod].offline;
}

void tgg_mods_set_online(bool online)
{
    if (g_off == NULL) {
        g_off = xrealloc(NULL, (size_t) (g_n_mods > 0 ? g_n_mods : 1) * sizeof *g_off);
    }
    int n = 0;
    for (int i = 0; i < g_n_mods; i++) {
        g_off[i] = online && g_mods[i].offline && g_mods[i].loaded;
        n += g_off[i];
    }
    tgg_mods_off = n > 0 ? g_off : NULL;
    if (n > 0) {
        tgg_mods_log("%s %d offline mod%s for the netplay session", online ? "switched off" : "back on:",
                     n, n == 1 ? "" : "s");
    } else if (!online && tgg_mods_off == NULL) {
        for (int i = 0; i < g_n_mods; i++) {
            if (g_mods[i].offline && g_mods[i].loaded) {
                tgg_mods_log("offline mods back on");
                break;
            }
        }
    }
}

bool tgg_mods_is_off(int mod)
{
    return mod >= 0 && tgg_mods_off != NULL && tgg_mods_off[mod];
}

/* ---- Records the host reads -------------------------------------------------- */

const char* tgg_mods_script_content(int mod, const char* symbol, const void* desc)
{
    static char why[200];
    struct mod* m = &g_mods[mod];
    if (!m->script || m->loaded) {
        return m->loaded ? "a new screen or menu entry needs a restart" : "screens and menu entries are made while the script loads";
    }
    if (strlen(symbol) >= TGG_DECL_SYMBOL_SIZE) {
        return "its id is too long";
    }
    const char* colon = strchr(symbol, ':');
    const bool menu = strncmp(symbol, "menu-", 5) == 0;
    if (colon == NULL || (menu ? !valid_menu_id(colon + 1) : !valid_id(colon + 1))) {
        snprintf(why, sizeof why, "\"%s\" isn't a valid id. Use %s", colon != NULL ? colon + 1 : symbol,
                 menu ? "<menu>/<entry>, each a-z, 0-9, '.', '-' and '_'" : "a-z, 0-9, '.', '-' and '_'");
        return why;
    }
    for (int r = 0; r < m->n_records; r++) {
        if (m->records[r].kind == TGG_KIND_CONTENT && strcmp(m->records[r].symbol, symbol) == 0) {
            snprintf(why, sizeof why, "it makes %s twice", symbol);
            return why;
        }
    }
    if (strncmp(symbol, "menu-change:", 12) == 0) {
        for (int k = 0; k < g_n_order; k++) {
            const struct mod* o = &g_mods[g_order[k]];
            for (int r = 0; o != m && r < o->n_records; r++) {
                if (o->records[r].kind == TGG_KIND_CONTENT && strcmp(o->records[r].symbol, symbol) == 0) {
                    snprintf(why, sizeof why, "%s changes %s already", o->id, symbol + 12);
                    return why;
                }
            }
        }
    }
    m->records = xrealloc(m->records, (size_t) (m->n_records + 1) * sizeof *m->records);
    m->pads = xrealloc(m->pads, (size_t) (m->n_records + 1) * sizeof *m->pads);
    tgg_decl* d = &m->records[m->n_records];
    memset(d, 0, sizeof *d);
    d->magic = TGG_DECL_MAGIC;
    d->kind = TGG_KIND_CONTENT;
    snprintf(d->symbol, sizeof d->symbol, "%s", symbol);
    d->fn = desc;
    m->pads[m->n_records] = NULL;
    m->n_records++;
    m->live = m->records;
    return NULL;
}

bool tgg_mods_script_setting(int mod, const char* key, int* kind, int* value, const char** text)
{
    const struct mod* m = &g_mods[mod];
    for (int r = 0; m->script && r < m->n_records; r++) {
        if (m->records[r].kind != TGG_KIND_SETTING || strcmp(m->records[r].symbol, key) != 0) {
            continue;
        }
        const tgg_setting* d = m->records[r].fn;
        *kind = d->kind & ~TGG_SETTING_LOCAL;
        if (*kind == TGG_SETTING_KIND_TEXT) {
            *value = 0;
            *text = d->var;
        } else {
            *value = *(const int*) d->var;
            *text = *kind == TGG_SETTING_KIND_CHOICE && *value >= 0 && *value < d->n_choices
                        ? d->choices[*value] : NULL;
        }
        return true;
    }
    return false;
}

void tgg_mods_each_record(uint32_t kind, tgg_mods_record_fn* fn, void* user)
{
    for (int i = 0; i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        for (int r = 0; r < m->n_records && m->live != NULL; r++) {
            if (m->live[r].kind == kind) {
                fn(g_order[i], m->live[r].symbol, m->live[r].fn, user);
            }
        }
    }
}

int tgg_mods_of(const void* addr)
{
    const mod* m = mod_at(addr);
    return m != NULL ? (int) (m - g_mods) : -1;
}

int tgg_mods_index(const char* id)
{
    for (int i = 0; i < g_n_mods; i++) {
        if (strcmp(g_mods[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

const char* tgg_mods_name(int i)
{
    return g_mods[i].name[0] != '\0' ? g_mods[i].name : g_mods[i].id;
}

const char* tgg_mods_version(int i)
{
    return i >= 0 && i < g_n_mods ? g_mods[i].version : "";
}

int tgg_mods_class(int i)
{
    if (i < 0 || i >= g_n_mods) {
        return TGG_MOD_CLASS_DISPLAY;
    }
    if (g_mods[i].offline) {
        return TGG_MOD_CLASS_OFFLINE;
    }
    if (g_mods[i].counted) {
        return TGG_MOD_CLASS_GAMEPLAY;
    }
    return TGG_MOD_CLASS_DISPLAY;
}

/* ---- Settings ----------------------------------------------------------------
 * Every accepted mod's TGG_SETTING_* records, in load order. A setting's
 * variable holds its value; `saved` is what settings.json holds for it (the
 * value to go back to when a change is refused). The file keeps the
 * settings of mods that aren't loaded as it found them. */

typedef struct setting {
    int mod;
    const char* key;
    /* The mod's description with TGG_SETTING_LOCAL taken out of its kind */
    const tgg_setting* desc;
    int local; /* the player's own: not part of the mod-set id */
    int saved_int;
    char* saved_text;
} setting;

static setting* g_settings;
static int g_n_settings;
static char* g_settings_path;

typedef struct kept_object {
    char id[TGG_ID_MAX + 1];
    char* text; /* the object's JSON, as the file had it */
} kept_object;
static kept_object* g_kept;
static int g_n_kept;

static int clamp_setting(const tgg_setting* d, int v)
{
    switch (d->kind) {
    case TGG_SETTING_KIND_BOOL:
        return v != 0;
    case TGG_SETTING_KIND_INT:
        return v < d->min || v > d->max ? d->def : v;
    case TGG_SETTING_KIND_CHOICE:
        return v < 0 || v >= d->n_choices ? d->def : v;
    default:
        return v;
    }
}

/* Sets a setting from text, as settings.json or TGG_SET give it: a number, a
 * choice's text or index, true or false, or a string */
static void set_from_text(setting* s, const char* text)
{
    const tgg_setting* d = s->desc;
    if (d->kind == TGG_SETTING_KIND_TEXT) {
        snprintf((char*) d->var, d->size, "%s", text);
        return;
    }
    int v;
    char* end;
    /* A choice's own text comes first: choices such as "On" or "-1" also
     * read as a bool or a number */
    for (int c = 0; d->kind == TGG_SETTING_KIND_CHOICE && c < d->n_choices; c++) {
        if (equal_nocase(d->choices[c], text)) {
            *(int*) d->var = c;
            return;
        }
    }
    if (equal_nocase(text, "true") || equal_nocase(text, "on") || equal_nocase(text, "yes")) {
        v = 1;
    } else if (equal_nocase(text, "false") || equal_nocase(text, "off") ||
               equal_nocase(text, "no")) {
        v = 0;
    } else {
        v = (int) strtol(text, &end, 10);
        if (*end != '\0' || end == text) {
            tgg_mods_log("%s: setting %s can't be \"%s\", so it stays %d (see %s/%s)",
                g_mods[s->mod].id, s->key, text, *(int*) d->var, tgg_game_docs_url, DOC_SETTINGS);
            return;
        }
    }
    const int c = clamp_setting(d, v);
    if (c != v) {
        tgg_mods_log("%s: setting %s can't be %d, so it's %d (see %s/%s)", g_mods[s->mod].id,
            s->key, v, c, tgg_game_docs_url, DOC_SETTINGS);
    }
    *(int*) d->var = c;
}

static void remember_saved(setting* s)
{
    if (s->desc->kind == TGG_SETTING_KIND_TEXT) {
        free(s->saved_text);
        s->saved_text = xstrdup((const char*) s->desc->var);
    } else {
        s->saved_int = *(int*) s->desc->var;
    }
}

static setting* find_setting(int mod, const char* key)
{
    for (int i = 0; i < g_n_settings; i++) {
        if (g_settings[i].mod == mod && strcmp(g_settings[i].key, key) == 0) {
            return &g_settings[i];
        }
    }
    return NULL;
}

static void collect_setting(int mod, const char* symbol, const void* fn, void* user)
{
    (void) user;
    g_settings = xrealloc(g_settings, (size_t) (g_n_settings + 1) * sizeof *g_settings);
    setting* s = &g_settings[g_n_settings++];
    memset(s, 0, sizeof *s);
    s->mod = mod;
    s->key = symbol;
    tgg_setting* desc = xrealloc(NULL, sizeof *desc);
    *desc = *(const tgg_setting*) fn;
    s->local = (desc->kind & TGG_SETTING_LOCAL) != 0;
    desc->kind &= ~TGG_SETTING_LOCAL;
    s->desc = desc;
    if (s->desc->kind == TGG_SETTING_KIND_TEXT) {
        snprintf((char*) s->desc->var, s->desc->size, "%s",
            s->desc->def_text != NULL ? s->desc->def_text : "");
    } else {
        *(int*) s->desc->var = clamp_setting(s->desc, s->desc->def);
    }
}

typedef struct {
    int mod;
} mod_object;

static int setting_field(json* j, const char* key, void* user)
{
    const int mod = ((const mod_object*) user)->mod;
    setting* s = find_setting(mod, key);
    if (s == NULL) {
        return 1;
    }
    char text[1024];
    if (j->p < j->end && *j->p == '"') {
        if (json_string(j, text, sizeof text) != 0) {
            return -1;
        }
    } else {
        const char* start = j->p;
        if (json_skip(j) != 0) {
            return -1;
        }
        const size_t n = (size_t) (j->p - start) < sizeof text - 1 ? (size_t) (j->p - start)
                                                                     : sizeof text - 1;
        memcpy(text, start, n);
        text[n] = '\0';
    }
    set_from_text(s, text);
    return 0;
}

static int file_field(json* j, const char* key, void* user)
{
    (void) user;
    int mod = -1;
    for (int i = 0; i < g_n_order; i++) {
        if (strcmp(g_mods[g_order[i]].id, key) == 0) {
            mod = g_order[i];
        }
    }
    if (mod < 0) {
        /* Kept as it is, for when the mod is back */
        const char* start = j->p;
        if (json_skip(j) != 0) {
            return -1;
        }
        g_kept = xrealloc(g_kept, (size_t) (g_n_kept + 1) * sizeof *g_kept);
        snprintf(g_kept[g_n_kept].id, sizeof g_kept[g_n_kept].id, "%s", key);
        g_kept[g_n_kept].text = xrealloc(NULL, (size_t) (j->p - start) + 1);
        memcpy(g_kept[g_n_kept].text, start, (size_t) (j->p - start));
        g_kept[g_n_kept].text[j->p - start] = '\0';
        g_n_kept++;
        return 0;
    }
    mod_object o = { mod };
    return json_object(j, setting_field, &o);
}

/* TGG_SET="<mod id>:<key>=<value>;...": values for this run only. And for tests,
 * TGG_TEST_UNSYNCED_SET, the same applied after the mod-set id is made: a value this
 * game alone has that netplay doesn't see, to plant a difference between games. */
static void apply_env(const char* name)
{
    const char* env = getenv(name);
    if (env == NULL) {
        return;
    }
    char* list = xstrdup(env);
    char* save = NULL;
    for (char* item = strtok_r(list, ";\n", &save); item != NULL; item = strtok_r(NULL, ";\n", &save)) {
        char* colon = strchr(item, ':');
        char* eq = colon != NULL ? strchr(colon, '=') : NULL;
        if (colon == NULL || eq == NULL) {
            tgg_mods_log("%s: can't read \"%s\". Use <mod id>:<key>=<value>", name, item);
            continue;
        }
        *colon = '\0';
        *eq = '\0';
        const int mod = tgg_mods_index(item);
        setting* s = mod >= 0 ? find_setting(mod, colon + 1) : NULL;
        if (s == NULL) {
            tgg_mods_log("%s: %s has no setting %s", name, item, colon + 1);
            continue;
        }
        set_from_text(s, eq + 1);
    }
    free(list);
}

void tgg_mods_settings_load(const char* path)
{
    g_settings_path = xstrdup(path);
    tgg_mods_each_record(TGG_KIND_SETTING, collect_setting, NULL);
    size_t size = 0;
    uint8_t* data = read_file(path, 1024 * 1024, &size);
    if (data != NULL) {
        json j = { (const char*) data, (const char*) data + size };
        if (json_object(&j, file_field, NULL) != 0) {
            tgg_mods_log("%s isn't valid JSON. Its settings stay as they are until one "
                "changes.", path);
        }
        free(data);
    }
    for (int i = 0; i < g_n_settings; i++) {
        remember_saved(&g_settings[i]);
    }
    apply_env("TGG_SET");
}

static void write_json_string(FILE* f, const char* s)
{
    fputc('"', f);
    for (; *s != '\0'; s++) {
        if (*s == '"' || *s == '\\') {
            fprintf(f, "\\%c", *s);
        } else if ((unsigned char) *s < 0x20) {
            fprintf(f, "\\u%04x", (unsigned char) *s);
        } else {
            fputc(*s, f);
        }
    }
    fputc('"', f);
}

static int save_settings(void)
{
    if (g_settings_path == NULL) {
        return -1;
    }
    char* tmp = xasprintf("%s.tmp", g_settings_path);
    FILE* f = fopen(tmp, "w");
    if (f == NULL) {
        tgg_mods_log("can't write %s", tmp);
        free(tmp);
        return -1;
    }
    fprintf(f, "{");
    int first_mod = 1;
    for (int i = 0; i < g_n_order; i++) {
        const int mod = g_order[i];
        int first = 1;
        for (int k = 0; k < g_n_settings; k++) {
            const setting* s = &g_settings[k];
            if (s->mod != mod) {
                continue;
            }
            if (first) {
                fprintf(f, "%s\n  ", first_mod ? "" : ",");
                write_json_string(f, g_mods[mod].id);
                fprintf(f, ": {");
                first_mod = 0;
            }
            fprintf(f, "%s\n    ", first ? "" : ",");
            write_json_string(f, s->key);
            fprintf(f, ": ");
            const tgg_setting* d = s->desc;
            switch (d->kind) {
            case TGG_SETTING_KIND_TEXT:
                write_json_string(f, s->saved_text != NULL ? s->saved_text : "");
                break;
            case TGG_SETTING_KIND_CHOICE:
                write_json_string(f, d->choices[s->saved_int]);
                break;
            case TGG_SETTING_KIND_BOOL:
                fprintf(f, "%s", s->saved_int ? "true" : "false");
                break;
            default:
                fprintf(f, "%d", s->saved_int);
                break;
            }
            first = 0;
        }
        if (!first) {
            fprintf(f, "\n  }");
        }
    }
    for (int i = 0; i < g_n_kept; i++) {
        fprintf(f, "%s\n  ", first_mod ? "" : ",");
        write_json_string(f, g_kept[i].id);
        fprintf(f, ": %s", g_kept[i].text);
        first_mod = 0;
    }
    fprintf(f, "\n}\n");
    const int failed = fclose(f) != 0;
#ifdef _WIN32
    remove(g_settings_path);
#endif
    if (failed || rename(tmp, g_settings_path) != 0) {
        tgg_mods_log("can't write %s", g_settings_path);
        remove(tmp);
        free(tmp);
        return -1;
    }
    free(tmp);
    return 0;
}

/* ---- The running game's profile ----------------------------------------------
 * tgg_mod_set_profile: core's docs/mod-profiles.md, the form a replay's
 * metadata.tgg.profile holds. */

typedef struct text_buf {
    char* s;
    size_t len, cap;
} text_buf;

static void put(text_buf* b, const char* s, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        b->cap = (b->len + n + 1) * 2;
        b->s = xrealloc(b->s, b->cap);
    }
    memcpy(b->s + b->len, s, n);
    b->len += n;
    b->s[b->len] = '\0';
}

static void put_str(text_buf* b, const char* s)
{
    put(b, s, strlen(s));
}

static void put_json_string(text_buf* b, const char* s)
{
    put(b, "\"", 1);
    for (; *s != '\0'; s++) {
        char esc[8];
        if (*s == '"' || *s == '\\') {
            snprintf(esc, sizeof esc, "\\%c", *s);
            put_str(b, esc);
        } else if ((unsigned char) *s < 0x20) {
            snprintf(esc, sizeof esc, "\\u%04x", (unsigned char) *s);
            put_str(b, esc);
        } else {
            put(b, s, 1);
        }
    }
    put(b, "\"", 1);
}

/* The counted settings of `mod` as a JSON object's members, with their values
 * now (not as saved) */
static void put_settings(text_buf* b, int mod)
{
    int first = 1;
    for (int i = 0; i < g_n_settings; i++) {
        const setting* st = &g_settings[i];
        if (st->mod != mod || st->local) {
            continue;
        }
        put_str(b, first ? "" : ", ");
        first = 0;
        put_json_string(b, st->key);
        put_str(b, ": ");
        const tgg_setting* d = st->desc;
        const int v = d->kind == TGG_SETTING_KIND_TEXT ? 0 : *(const int*) d->var;
        char num[16];
        switch (d->kind) {
        case TGG_SETTING_KIND_TEXT:
            put_json_string(b, (const char*) d->var);
            break;
        case TGG_SETTING_KIND_CHOICE:
            put_json_string(b, d->choices[clamp_setting(d, v)]);
            break;
        case TGG_SETTING_KIND_BOOL:
            put_str(b, v ? "true" : "false");
            break;
        default:
            snprintf(num, sizeof num, "%d", v);
            put_str(b, num);
            break;
        }
    }
}

const char* tgg_mod_set_profile(void)
{
    static text_buf b;
    b.len = 0;
    put_str(&b, "");
    /* tgg_game_build: "<name> <version> <layout id>" */
    char name[64] = "", version[64] = "", layout[64] = "";
    sscanf(tgg_game_build(), "%63s %63s %63s", name, version, layout);
    put_str(&b, "{\"format\": 1, \"game\": {\"name\": ");
    put_json_string(&b, name);
    put_str(&b, ", \"version\": ");
    put_json_string(&b, version);
    if (layout[0] != '\0') {
        put_str(&b, ", \"layout\": ");
        put_json_string(&b, layout);
    }
    put_str(&b, "}, \"mods\": [");
    int first = 1;
    for (int i = 0; i < g_n_order; i++) {
        const int index = g_order[i];
        const mod* m = &g_mods[index];
        if (!m->counted) {
            continue;
        }
        put_str(&b, first ? "{\"id\": " : ", {\"id\": ");
        first = 0;
        put_json_string(&b, m->id);
        put_str(&b, ", \"version\": ");
        put_json_string(&b, m->version);
        const size_t before = b.len;
        put_str(&b, ", \"settings\": {");
        const size_t open = b.len;
        put_settings(&b, index);
        if (b.len == open) {
            b.len = before; /* no counted settings: leave the field out */
            b.s[b.len] = '\0';
        } else {
            put_str(&b, "}");
        }
        put_str(&b, "}");
    }
    put_str(&b, "]}");
    return b.s;
}

static void hash_settings(tgg_sha256* s, int mod)
{
    for (int i = 0; i < g_n_settings; i++) {
        const setting* st = &g_settings[i];
        if (st->mod != mod || st->local) {
            continue;
        }
        char value[1100];
        if (st->desc->kind == TGG_SETTING_KIND_TEXT) {
            snprintf(value, sizeof value, "%s=%s", st->key, (const char*) st->desc->var);
        } else {
            snprintf(value, sizeof value, "%s=%d", st->key, *(const int*) st->desc->var);
        }
        tgg_sha256_update(s, value, strlen(value) + 1);
    }
}

int tgg_mods_settings_count(void)
{
    return g_n_settings;
}

const tgg_setting* tgg_mods_setting(int i, int* mod, const char** key)
{
    if (i < 0 || i >= g_n_settings) {
        return NULL;
    }
    *mod = g_settings[i].mod;
    *key = g_settings[i].key;
    return g_settings[i].desc;
}

/* The variable of setting i changed: checked, saved, and the mod-set id
 * again when its mod counts */
int tgg_mods_setting_changed(int i)
{
    if (i < 0 || i >= g_n_settings) {
        return -1;
    }
    setting* s = &g_settings[i];
    const tgg_setting* d = s->desc;
    if (tgg_in_match()) {
        if (d->kind == TGG_SETTING_KIND_TEXT) {
            snprintf((char*) d->var, d->size, "%s", s->saved_text != NULL ? s->saved_text : "");
        } else {
            *(int*) d->var = s->saved_int;
        }
        return -1;
    }
    if (d->kind == TGG_SETTING_KIND_TEXT) {
        ((char*) d->var)[d->size - 1] = '\0';
    } else {
        *(int*) d->var = clamp_setting(d, *(int*) d->var);
    }
    remember_saved(s);
    const int rc = save_settings();
    if (g_mods[s->mod].counted && !s->local) {
        compute_set_id();
    }
    return rc;
}

int tgg_setting_store_(const void* self, const void* var)
{
    const mod* m = mod_at(self);
    for (int i = 0; m != NULL && i < g_n_settings; i++) {
        if (&g_mods[g_settings[i].mod] == m && g_settings[i].desc->var == var) {
            return tgg_mods_setting_changed(i);
        }
    }
    return -1;
}

const char* tgg_mod_loaded(const char* id)
{
    for (int i = 0; id != NULL && i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        if (m->loaded && strcmp(m->id, id) == 0) {
            return m->version;
        }
    }
    return NULL;
}

const void* tgg_mod_export(const char* id, const char* name)
{
    for (int i = 0; id != NULL && name != NULL && i < g_n_order; i++) {
        const mod* m = &g_mods[g_order[i]];
        if (m->loaded && strcmp(m->id, id) == 0) {
            return live_export(m, name);
        }
    }
    return NULL;
}
