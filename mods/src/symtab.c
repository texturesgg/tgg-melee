/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Finding the game's symbols by name, static ones included.
 *
 * Global symbols come from the table the build links into the executable
 * (hookinfo.c), found by name. A static function or variable is not in it, so
 * the runtime asks the backend for the executable's own symbol table the
 * first time a mod names one. Statics are local to their source file and many
 * names repeat across files, so a static is named "file.c:symbol", after the
 * file entry the compiler wrote into the table. A plain name that isn't a
 * global is accepted when exactly one static has it.
 */
#include "platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The game's global functions and variables, sorted by name (hookinfo.c). */
typedef struct {
    const char* name;
    const void* addr;
} game_entry;
extern const game_entry tgg_game_table[];
extern const unsigned long tgg_game_table_count;

static const void* table_find(const char* name)
{
    unsigned long lo = 0;
    unsigned long hi = tgg_game_table_count;
    while (lo < hi) {
        const unsigned long mid = lo + (hi - lo) / 2;
        const int c = strcmp(tgg_game_table[mid].name, name);
        if (c == 0) {
            return tgg_game_table[mid].addr;
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

static const tgg_local_symbol* g_locals;
static size_t g_n_locals;
static bool g_locals_read;

static bool read_locals(void)
{
    if (!g_locals_read) {
        g_locals_read = true;
        g_locals = tgg_plat_exe_locals(&g_n_locals);
    }
    return g_locals != NULL;
}

static bool in_file(const tgg_local_symbol* s, const char* file, size_t file_len)
{
    return strlen(s->file) == file_len && strncmp(s->file, file, file_len) == 0;
}

/* The static named `name`, in source file `file` when it isn't NULL. */
static const void* find_static(const char* file, size_t file_len, const char* name, int* matches)
{
    const void* found = NULL;
    *matches = 0;
    for (size_t i = 0; i < g_n_locals; i++) {
        const tgg_local_symbol* s = &g_locals[i];
        if (strcmp(s->name, name) != 0 || (file != NULL && !in_file(s, file, file_len))) {
            continue;
        }
        found = s->addr;
        (*matches)++;
    }
    return found;
}

/* The source file of the first static function named `name`, or NULL. */
static const char* file_of_function(const char* name)
{
    for (size_t i = 0; i < g_n_locals; i++) {
        if (g_locals[i].func && strcmp(g_locals[i].name, name) == 0) {
            return g_locals[i].file;
        }
    }
    return NULL;
}

const char* tgg_game_symbol_clone(const char* symbol)
{
    static const char* const kinds[] = {"constprop.", "isra.", "part."};
    const char* colon = strchr(symbol, ':');
    if (colon == NULL && table_find(symbol) != NULL) {
        /* A global function is entered by its name from every call, and any
         * .part copy is called from inside it. */
        return NULL;
    }
    if (!read_locals()) {
        return NULL;
    }
    const char* file = colon != NULL ? symbol : NULL;
    size_t file_len = colon != NULL ? (size_t) (colon - symbol) : 0;
    const char* name = colon != NULL ? colon + 1 : symbol;
    const size_t name_len = strlen(name);
    /* A plain name means the one static with it; its copies sit in its file. */
    if (file == NULL) {
        file = file_of_function(name);
        if (file == NULL) {
            return NULL;
        }
        file_len = strlen(file);
    }
    for (size_t i = 0; i < g_n_locals; i++) {
        const tgg_local_symbol* s = &g_locals[i];
        if (!s->func || strncmp(s->name, name, name_len) != 0 || s->name[name_len] != '.' ||
            !in_file(s, file, file_len)) {
            continue;
        }
        for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            if (strncmp(s->name + name_len + 1, kinds[k], strlen(kinds[k])) == 0) {
                return s->name;
            }
        }
    }
    return NULL;
}

static const char* inlined_everywhere(const char* symbol);

const void* tgg_game_symbol(const char* symbol, const char** why)
{
    const char* colon = strchr(symbol, ':');
    if (colon == NULL) {
        const void* global = table_find(symbol);
        if (global != NULL) {
            return global;
        }
    }
    if (!read_locals()) {
        *why = colon == NULL ? "is not exported by the game, and the game has no symbol table "
                               "to find static symbols in"
                             : "names a static symbol, and the game has no symbol table";
        return NULL;
    }
    int matches = 0;
    const void* found = colon != NULL
                            ? find_static(symbol, (size_t) (colon - symbol), colon + 1, &matches)
                            : find_static(NULL, 0, symbol, &matches);
    if (matches == 0) {
        const char* gone = inlined_everywhere(symbol);
        *why = gone != NULL ? gone : "is not a symbol of the game";
        return NULL;
    }
    if (matches > 1) {
        *why = colon != NULL ? "matches more than one symbol"
                             : "is static in more than one file; name it file.c:symbol";
        return NULL;
    }
    return found;
}

/* ---- What the build knows about a function --------------------------------- */

/* tgg-symbols writes the table into the executable (hookinfo.c): every
 * function that returns a struct through a hidden pointer or has inlined call
 * sites, sorted by its symbols.txt name. */
typedef struct {
    const char* name;
    int sret;
    unsigned sites;
} hookinfo;

extern const hookinfo tgg_hookinfo_table[];
extern const unsigned long tgg_hookinfo_count;
/* Functions the compiler inlined at every call site, by plain name. */
extern const hookinfo tgg_hookinfo_inlined[];
extern const unsigned long tgg_hookinfo_inlined_count;

static const hookinfo* hookinfo_find(const hookinfo* table, unsigned long count, const char* key)
{
    unsigned long lo = 0;
    unsigned long hi = count;
    while (lo < hi) {
        const unsigned long mid = lo + (hi - lo) / 2;
        const int c = strcmp(table[mid].name, key);
        if (c == 0) {
            return &table[mid];
        }
        if (c < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return NULL;
}

void tgg_game_hookinfo(const char* symbol, bool* sret, unsigned* sites)
{
    *sret = false;
    *sites = 0;
    const hookinfo* h = hookinfo_find(tgg_hookinfo_table, tgg_hookinfo_count, symbol);
    if (h == NULL && strchr(symbol, ':') == NULL && table_find(symbol) == NULL) {
        /* A plain name that is the one static with it: the table names it
         * after its file. */
        const char* file = read_locals() ? file_of_function(symbol) : NULL;
        if (file != NULL) {
            char key[512];
            snprintf(key, sizeof key, "%s:%s", file, symbol);
            h = hookinfo_find(tgg_hookinfo_table, tgg_hookinfo_count, key);
        }
    }
    if (h != NULL) {
        *sret = h->sret != 0;
        *sites = h->sites;
    }
}

/* Why a name that is no symbol is not one: the compiler inlined every call to
 * it, so there is no body to hook. NULL when that isn't the reason. */
static const char* inlined_everywhere(const char* symbol)
{
    const char* colon = strchr(symbol, ':');
    const hookinfo* h = hookinfo_find(
        tgg_hookinfo_inlined, tgg_hookinfo_inlined_count, colon != NULL ? colon + 1 : symbol);
    if (h == NULL) {
        return NULL;
    }
    static char msg[160];
    snprintf(msg, sizeof msg,
        "has no out-of-line body: the compiler inlined all %u of its call sites", h->sites);
    return msg;
}
