/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Finding the game's symbols by name, static ones included.
 *
 * Global symbols come from the table the build links into the executable
 * (hookinfo.c), found by name. A static function or variable is not in it, so
 * the runtime reads the executable's own symbol table (.symtab) the first
 * time a mod names one. Statics are local
 * to their source file and many names repeat across files, so a static is
 * named "file.c:symbol", after the file entry the compiler wrote into the
 * table. A plain name that isn't exported is accepted when exactly one
 * static has it.
 */
#define _GNU_SOURCE
#include "internal.h"

#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int loaded;
    int ok;
    Elf64_Sym* syms;
    size_t n_syms;
    char* names;
    size_t names_size;
    uintptr_t bias;
} symtab;

static symtab g_symtab;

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

static int read_at(int fd, void* buf, size_t n, off_t at)
{
    size_t done = 0;
    while (done < n) {
        const ssize_t got = pread(fd, (char*) buf + done, n - done, at + (off_t) done);
        if (got <= 0) {
            return -1;
        }
        done += (size_t) got;
    }
    return 0;
}

static void load_symtab(void)
{
    symtab* t = &g_symtab;
    t->loaded = 1;
    const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return;
    }
    Elf64_Ehdr eh;
    Elf64_Shdr* sh = NULL;
    if (read_at(fd, &eh, sizeof eh, 0) != 0 || memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 ||
        eh.e_ident[EI_CLASS] != ELFCLASS64 || eh.e_shentsize != sizeof(Elf64_Shdr)) {
        goto done;
    }
    sh = calloc(eh.e_shnum, sizeof *sh);
    if (sh == NULL || read_at(fd, sh, eh.e_shnum * sizeof *sh, (off_t) eh.e_shoff) != 0) {
        goto done;
    }
    for (unsigned i = 0; i < eh.e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB || sh[i].sh_link >= eh.e_shnum) {
            continue;
        }
        const Elf64_Shdr* strs = &sh[sh[i].sh_link];
        t->n_syms = sh[i].sh_size / sizeof(Elf64_Sym);
        t->syms = malloc(sh[i].sh_size);
        t->names = malloc(strs->sh_size + 1);
        t->names_size = strs->sh_size;
        if (t->syms == NULL || t->names == NULL ||
            read_at(fd, t->syms, sh[i].sh_size, (off_t) sh[i].sh_offset) != 0 ||
            read_at(fd, t->names, strs->sh_size, (off_t) strs->sh_offset) != 0) {
            goto done;
        }
        t->names[strs->sh_size] = '\0';
        /* A position-independent executable's symbols are relative to its
         * load address; a fixed one's are absolute. */
        t->bias = eh.e_type == ET_DYN ? (uintptr_t) tgg_game_base() : 0;
        t->ok = 1;
        break;
    }
done:
    if (!t->ok) {
        free(t->syms);
        free(t->names);
        t->syms = NULL;
        t->names = NULL;
    }
    free(sh);
    close(fd);
}

static const char* sym_name(const Elf64_Sym* s)
{
    return s->st_name < g_symtab.names_size ? g_symtab.names + s->st_name : "";
}

static const char* base_name(const char* path)
{
    const char* slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

/* The static named `name`, in source file `file` when it isn't NULL. */
static const void* find_static(const char* file, size_t file_len, const char* name, int* matches)
{
    const void* found = NULL;
    const char* current = "";
    *matches = 0;
    for (size_t i = 0; i < g_symtab.n_syms; i++) {
        const Elf64_Sym* s = &g_symtab.syms[i];
        const int type = ELF64_ST_TYPE(s->st_info);
        if (type == STT_FILE) {
            current = base_name(sym_name(s));
            continue;
        }
        if (ELF64_ST_BIND(s->st_info) != STB_LOCAL || s->st_shndx == SHN_UNDEF ||
            (type != STT_FUNC && type != STT_OBJECT) || strcmp(sym_name(s), name) != 0) {
            continue;
        }
        if (file != NULL && (strlen(current) != file_len || strncmp(current, file, file_len) != 0)) {
            continue;
        }
        found = (const void*) (s->st_value + g_symtab.bias);
        (*matches)++;
    }
    return found;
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
    if (!g_symtab.loaded) {
        load_symtab();
    }
    const char* file = colon != NULL ? symbol : NULL;
    size_t file_len = colon != NULL ? (size_t) (colon - symbol) : 0;
    const char* name = colon != NULL ? colon + 1 : symbol;
    const size_t name_len = strlen(name);
    const char* current = "";
    /* A plain name means the one static with it; its copies sit in its file. */
    for (size_t i = 0; file == NULL && g_symtab.ok && i < g_symtab.n_syms; i++) {
        const Elf64_Sym* s = &g_symtab.syms[i];
        if (ELF64_ST_TYPE(s->st_info) == STT_FILE) {
            current = base_name(sym_name(s));
        } else if (ELF64_ST_TYPE(s->st_info) == STT_FUNC && ELF64_ST_BIND(s->st_info) == STB_LOCAL &&
                   s->st_shndx != SHN_UNDEF && strcmp(sym_name(s), name) == 0) {
            file = current;
            file_len = strlen(current);
        }
    }
    if (file == NULL) {
        return NULL;
    }
    current = "";
    for (size_t i = 0; g_symtab.ok && i < g_symtab.n_syms; i++) {
        const Elf64_Sym* s = &g_symtab.syms[i];
        if (ELF64_ST_TYPE(s->st_info) == STT_FILE) {
            current = base_name(sym_name(s));
            continue;
        }
        const char* sn = sym_name(s);
        if (ELF64_ST_TYPE(s->st_info) != STT_FUNC || ELF64_ST_BIND(s->st_info) != STB_LOCAL ||
            strncmp(sn, name, name_len) != 0 || sn[name_len] != '.') {
            continue;
        }
        if (strlen(current) != file_len || strncmp(current, file, file_len) != 0) {
            continue;
        }
        for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
            if (strncmp(sn + name_len + 1, kinds[k], strlen(kinds[k])) == 0) {
                return sn;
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
    if (!g_symtab.loaded) {
        load_symtab();
    }
    if (!g_symtab.ok) {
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
        if (!g_symtab.loaded) {
            load_symtab();
        }
        const char* current = "";
        for (size_t i = 0; g_symtab.ok && i < g_symtab.n_syms; i++) {
            const Elf64_Sym* s = &g_symtab.syms[i];
            if (ELF64_ST_TYPE(s->st_info) == STT_FILE) {
                current = base_name(sym_name(s));
            } else if (ELF64_ST_TYPE(s->st_info) == STT_FUNC &&
                       ELF64_ST_BIND(s->st_info) == STB_LOCAL && s->st_shndx != SHN_UNDEF &&
                       strcmp(sym_name(s), symbol) == 0) {
                char key[512];
                snprintf(key, sizeof key, "%s:%s", current, symbol);
                h = hookinfo_find(tgg_hookinfo_table, tgg_hookinfo_count, key);
                break;
            }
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
