/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-symbols: the game's symbols, from the archive of its objects.
 *
 *   tgg-symbols <game.a> --symbols <symbols.txt> --imports <game_imports.h>
 *               --headers <dirs.txt> --hookinfo <hookinfo.c>
 *               [--exclude <lib.so>]... [--export <name>]...
 *
 * symbols.txt goes in the SDK: every function and variable of the game a
 * mod can name, statics as "file.c:name", and the mod runtime's functions
 * (each --export name), so a mod's build can check the names it hooks and
 * the symbols it links against. game_imports.h is what every mod source is
 * compiled with (tgg/import.h says how it is used): it sends the game's
 * functions and header-declared variables through slots the loader fills.
 * hookinfo.c is linked into the executable and holds the table of the
 * game's global functions and variables, by name, that the loader fills
 * them from. Both cover the game's globals and each --export name, less the
 * names a library given with --exclude defines (libc and libm), which mods
 * keep taking from the C library. --headers names a file listing the
 * include directories mods compile against, one per line.
 *
 * The objects' DWARF says which functions return a struct through a hidden
 * pointer ("sret") and which have call sites the compiler inlined
 * ("inlined", with their count). symbols.txt carries both, and hookinfo.c is
 * the same facts as a C source linked into the executable, so the mod
 * runtime can check a hook against them.
 */
#define _GNU_SOURCE
#include <dwarf.h>
#include <elf.h>
#include <elfutils/libdw.h>
#include <elfutils/libdwfl.h>
#include <libelf.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    char* name; /* "name" or "file.c:name" */
    bool func;
    bool global;
    bool copied;
    bool sret;
    unsigned sites; /* call sites the compiler inlined, in its file */
} sym;

static sym* g_syms;

/* A function the compiler inlined at every call site: no body, so no symbol. */
typedef struct {
    char* name;
    unsigned sites;
} gone;
static gone* g_gone;
static size_t g_n_gone;
static size_t g_n_syms;
static char** g_excluded;
static size_t g_n_excluded;

static void* xrealloc(void* p, size_t n)
{
    p = realloc(p, n);
    if (p == NULL) {
        fprintf(stderr, "tgg-symbols: out of memory\n");
        exit(1);
    }
    return p;
}

static unsigned char* read_all(const char* path, size_t* size)
{
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't open %s\n", path);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* buf = xrealloc(NULL, (size_t) n + 1);
    if (fread(buf, 1, (size_t) n, f) != (size_t) n) {
        fprintf(stderr, "tgg-symbols: can't read %s\n", path);
        exit(1);
    }
    fclose(f);
    *size = (size_t) n;
    return buf;
}

static void add(const char* file, const char* name, bool func, bool global)
{
    g_syms = xrealloc(g_syms, (g_n_syms + 1) * sizeof *g_syms);
    sym* s = &g_syms[g_n_syms++];
    size_t n = strlen(name) + (global ? 0 : strlen(file) + 1) + 1;
    s->name = xrealloc(NULL, n);
    if (global) {
        snprintf(s->name, n, "%s", name);
    } else {
        snprintf(s->name, n, "%s:%s", file, name);
    }
    s->func = func;
    s->global = global;
    s->copied = false;
    s->sret = false;
    s->sites = 0;
}

/* A copy GCC made of a static for some callers: name.constprop.N,
 * name.isra.N, name.part.N. */
static bool is_copy(const char* name, size_t* base)
{
    static const char* const kinds[] = {".constprop.", ".isra.", ".part."};
    for (size_t k = 0; k < sizeof kinds / sizeof kinds[0]; k++) {
        const char* at = strstr(name, kinds[k]);
        if (at != NULL) {
            *base = (size_t) (at - name);
            return true;
        }
    }
    return false;
}

/* ---- DWARF ------------------------------------------------------------------ */

/* One function of a compile unit, from its DWARF. A function the compiler
 * inlined somewhere has an abstract DIE; its out-of-line copy (if any) points
 * at that, so the two are one function. */
typedef struct {
    Dwarf_Off origin;
    char* name;
    bool external;
    bool body;
    bool sret;
    unsigned sites;
} fn_info;

static fn_info* g_fns;
static size_t g_n_fns;
static Dwarf_Off* g_sites;
static size_t g_n_sites;

static bool die_ref(Dwarf_Die* die, unsigned attr, Dwarf_Die* out)
{
    Dwarf_Attribute a;
    return dwarf_attr(die, attr, &a) != NULL && dwarf_formref_die(&a, out) != NULL;
}

static bool uattr(Dwarf_Die* die, unsigned attr, Dwarf_Word* out)
{
    Dwarf_Attribute a;
    return dwarf_attr(die, attr, &a) != NULL && dwarf_formudata(&a, out) == 0;
}

/* The type a type name stands for: typedefs and qualifiers peeled off. */
static bool strip_type(Dwarf_Die* die, Dwarf_Die* out)
{
    Dwarf_Die cur = *die;
    for (int depth = 0; depth < 64; depth++) {
        switch (dwarf_tag(&cur)) {
        case DW_TAG_typedef:
        case DW_TAG_const_type:
        case DW_TAG_volatile_type:
        case DW_TAG_restrict_type:
        case DW_TAG_atomic_type: {
            Dwarf_Die next;
            if (!die_ref(&cur, DW_AT_type, &next)) {
                return false; /* const void */
            }
            cur = next;
            break;
        }
        default:
            *out = cur;
            return true;
        }
    }
    return false;
}

/* The alignment a type has when nothing is packed. */
static Dwarf_Word type_align(Dwarf_Die* die, int depth)
{
    Dwarf_Die t;
    Dwarf_Word n = 0;
    if (depth > 16 || !strip_type(die, &t)) {
        return 1;
    }
    switch (dwarf_tag(&t)) {
    case DW_TAG_array_type: {
        Dwarf_Die elem;
        return die_ref(&t, DW_AT_type, &elem) ? type_align(&elem, depth + 1) : 1;
    }
    case DW_TAG_structure_type:
    case DW_TAG_union_type: {
        Dwarf_Word best = 1;
        Dwarf_Die m;
        if (dwarf_child(&t, &m) == 0) {
            do {
                Dwarf_Die mt;
                if (dwarf_tag(&m) == DW_TAG_member && die_ref(&m, DW_AT_type, &mt)) {
                    const Dwarf_Word a = type_align(&mt, depth + 1);
                    best = a > best ? a : best;
                }
            } while (dwarf_siblingof(&m, &m) == 0);
        }
        return best;
    }
    default:
        return uattr(&t, DW_AT_byte_size, &n) && n != 0 ? (n > 16 ? 16 : n) : 1;
    }
}

/* Whether a struct or union that fits in two registers is still passed in
 * memory under the SysV ABI: a field the layout leaves unaligned (packed), or
 * a long double. What this can't read counts as memory. */
static bool memory_member(Dwarf_Die* agg, int depth)
{
    if (depth > 16) {
        return true;
    }
    Dwarf_Die m;
    if (dwarf_child(agg, &m) != 0) {
        return false;
    }
    do {
        if (dwarf_tag(&m) != DW_TAG_member || dwarf_hasattr(&m, DW_AT_bit_size)) {
            continue;
        }
        Dwarf_Die mt, t;
        if (!die_ref(&m, DW_AT_type, &mt) || !strip_type(&mt, &t)) {
            return true;
        }
        Dwarf_Word off = 0;
        Dwarf_Attribute a;
        if (dwarf_attr(&m, DW_AT_data_member_location, &a) != NULL &&
            dwarf_formudata(&a, &off) != 0) {
            return true;
        }
        if (off % type_align(&mt, 0) != 0) {
            return true;
        }
        int tag = dwarf_tag(&t);
        Dwarf_Word size = 0;
        if (tag == DW_TAG_base_type && uattr(&t, DW_AT_byte_size, &size) && size > 8) {
            return true; /* long double, __int128 */
        }
        if (tag == DW_TAG_array_type) {
            Dwarf_Die elem;
            if (!die_ref(&t, DW_AT_type, &elem) || !strip_type(&elem, &t)) {
                return true;
            }
            tag = dwarf_tag(&t);
        }
        if ((tag == DW_TAG_structure_type || tag == DW_TAG_union_type) &&
            memory_member(&t, depth + 1)) {
            return true;
        }
    } while (dwarf_siblingof(&m, &m) == 0);
    return false;
}

/* Whether a function returning this type takes a hidden pointer first. */
static bool returns_in_memory(Dwarf_Die* fn)
{
    Dwarf_Attribute a;
    Dwarf_Die type, t;
    if (dwarf_attr_integrate(fn, DW_AT_type, &a) == NULL) {
        return false; /* void */
    }
    if (dwarf_formref_die(&a, &type) == NULL) {
        return true;
    }
    if (!strip_type(&type, &t)) {
        return false; /* const void */
    }
    switch (dwarf_tag(&t)) {
    case DW_TAG_structure_type:
    case DW_TAG_union_type: {
        Dwarf_Word size;
        if (dwarf_hasattr(&t, DW_AT_declaration) || !uattr(&t, DW_AT_byte_size, &size)) {
            return true;
        }
        return size > 16 || memory_member(&t, 0);
    }
    case DW_TAG_base_type:
    case DW_TAG_pointer_type:
    case DW_TAG_enumeration_type:
        return false;
    default:
        return true; /* not something a C function returns: unsure */
    }
}

static bool has_code(Dwarf_Die* die)
{
    return dwarf_hasattr(die, DW_AT_low_pc) || dwarf_hasattr(die, DW_AT_ranges) ||
           dwarf_hasattr(die, DW_AT_entry_pc);
}

/* Collects the functions and inlined call sites under die and its siblings. */
static void walk(Dwarf_Die* die, int depth)
{
    do {
        const int tag = dwarf_tag(die);
        if (tag == DW_TAG_subprogram && !dwarf_hasattr(die, DW_AT_declaration)) {
            Dwarf_Die origin;
            Dwarf_Off at = dwarf_dieoffset(die);
            if (die_ref(die, DW_AT_abstract_origin, &origin)) {
                at = dwarf_dieoffset(&origin);
            }
            fn_info* f = NULL;
            for (size_t i = g_n_fns; i > 0; i--) {
                if (g_fns[i - 1].origin == at) {
                    f = &g_fns[i - 1];
                    break;
                }
            }
            Dwarf_Attribute a;
            const char* name =
                f == NULL && dwarf_attr_integrate(die, DW_AT_name, &a) != NULL
                    ? dwarf_formstring(&a)
                    : NULL;
            if (name != NULL) {
                g_fns = xrealloc(g_fns, (g_n_fns + 1) * sizeof *g_fns);
                f = &g_fns[g_n_fns++];
                memset(f, 0, sizeof *f);
                f->origin = at;
                f->name = strdup(name);
                f->external = dwarf_attr_integrate(die, DW_AT_external, &a) != NULL;
                f->sret = returns_in_memory(die);
            }
            if (f != NULL && has_code(die)) {
                f->body = true;
            }
        } else if (tag == DW_TAG_inlined_subroutine) {
            Dwarf_Die origin;
            if (die_ref(die, DW_AT_abstract_origin, &origin)) {
                g_sites = xrealloc(g_sites, (g_n_sites + 1) * sizeof *g_sites);
                g_sites[g_n_sites++] = dwarf_dieoffset(&origin);
            }
        }
        Dwarf_Die child;
        if ((tag == DW_TAG_subprogram || tag == DW_TAG_lexical_block ||
                tag == DW_TAG_inlined_subroutine || depth == 0) &&
            dwarf_child(die, &child) == 0) {
            walk(&child, depth + 1);
        }
    } while (dwarf_siblingof(die, die) == 0);
}

/* What one object's DWARF says about its functions, put on the symbols from
 * g_syms[first]. */
static void read_dwarf(const unsigned char* o, size_t size, size_t first)
{
    /* libdwfl applies the relocations an object's DWARF needs; it reads a
     * file, so the object goes in an anonymous one. */
    const int fd = memfd_create("object", MFD_CLOEXEC);
    if (fd < 0 || write(fd, o, size) != (ssize_t) size) {
        fprintf(stderr, "tgg-symbols: can't copy an object to memory\n");
        exit(1);
    }
    static char* debuginfo_path;
    static const Dwfl_Callbacks callbacks = {
        .find_elf = dwfl_build_id_find_elf,
        .find_debuginfo = dwfl_standard_find_debuginfo,
        .section_address = dwfl_offline_section_address,
        .debuginfo_path = &debuginfo_path,
    };
    Dwfl* dwfl = dwfl_begin(&callbacks);
    Dwfl_Module* module = dwfl != NULL ? dwfl_report_elf(dwfl, "object", "object", fd, 0, false) : NULL;
    if (dwfl == NULL || module == NULL) {
        if (dwfl != NULL) {
            dwfl_end(dwfl);
        }
        close(fd);
        return;
    }
    dwfl_report_end(dwfl, NULL, NULL);
    Dwarf_Addr bias;
    Dwarf* dw = dwfl_module_getdwarf(module, &bias);
    if (dw == NULL) {
        dwfl_end(dwfl);
        return;
    }
    Dwarf_Off off = 0, next;
    size_t header;
    while (dwarf_nextcu(dw, off, &next, &header, NULL, NULL, NULL) == 0) {
        Dwarf_Die cu;
        if (dwarf_offdie(dw, off + header, &cu) != NULL) {
            g_n_fns = 0;
            g_n_sites = 0;
            walk(&cu, 0);
            for (size_t k = 0; k < g_n_sites; k++) {
                for (size_t i = 0; i < g_n_fns; i++) {
                    if (g_fns[i].origin == g_sites[k]) {
                        g_fns[i].sites++;
                        break;
                    }
                }
            }
            for (size_t i = 0; i < g_n_fns; i++) {
                const fn_info* f = &g_fns[i];
                for (size_t s = first; f->body && s < g_n_syms; s++) {
                    const char* colon = strchr(g_syms[s].name, ':');
                    const char* bare = colon != NULL && !g_syms[s].global ? colon + 1 : g_syms[s].name;
                    if (g_syms[s].func && g_syms[s].global == f->external &&
                        strcmp(bare, f->name) == 0) {
                        g_syms[s].sret = f->sret;
                        g_syms[s].sites = f->sites;
                    }
                }
                if (!f->body && f->sites > 0) {
                    g_gone = xrealloc(g_gone, (g_n_gone + 1) * sizeof *g_gone);
                    g_gone[g_n_gone].name = strdup(f->name);
                    g_gone[g_n_gone++].sites = f->sites;
                }
                free(g_fns[i].name);
            }
        }
        off = next;
    }
    dwfl_end(dwfl);
}

/* One relocatable object of the archive. */
static void read_object(const unsigned char* o, size_t size, const char* member)
{
    if (size < sizeof(Elf64_Ehdr) || memcmp(o, ELFMAG, SELFMAG) != 0 ||
        o[EI_CLASS] != ELFCLASS64) {
        return;
    }
    const Elf64_Ehdr* eh = (const Elf64_Ehdr*) o;
    if (eh->e_shoff + (size_t) eh->e_shnum * sizeof(Elf64_Shdr) > size) {
        fprintf(stderr, "tgg-symbols: %s: damaged section headers\n", member);
        exit(1);
    }
    const Elf64_Shdr* sh = (const Elf64_Shdr*) (o + eh->e_shoff);
    for (unsigned i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB) {
            continue;
        }
        const Elf64_Sym* syms = (const Elf64_Sym*) (o + sh[i].sh_offset);
        const size_t n = sh[i].sh_size / sizeof(Elf64_Sym);
        const char* names = (const char*) o + sh[sh[i].sh_link].sh_offset;
        const char* file = member;
        const size_t first = g_n_syms;
        for (size_t k = 0; k < n; k++) {
            const int type = ELF64_ST_TYPE(syms[k].st_info);
            const int bind = ELF64_ST_BIND(syms[k].st_info);
            const char* name = names + syms[k].st_name;
            if (type == STT_FILE) {
                file = name;
                continue;
            }
            if ((type != STT_FUNC && type != STT_OBJECT) || syms[k].st_shndx == SHN_UNDEF ||
                name[0] == '\0') {
                continue;
            }
            /* Copies (marked below), function-scope statics (name.0) and
             * other compiler names. */
            if (strchr(name, '.') != NULL) {
                continue;
            }
            add(file, name, type == STT_FUNC, bind != STB_LOCAL);
        }
        for (size_t k = 0; k < n; k++) {
            const char* name = names + syms[k].st_name;
            size_t base;
            if (ELF64_ST_BIND(syms[k].st_info) != STB_LOCAL ||
                ELF64_ST_TYPE(syms[k].st_info) != STT_FUNC || !is_copy(name, &base)) {
                continue;
            }
            for (size_t s = first; s < g_n_syms; s++) {
                const char* colon = strchr(g_syms[s].name, ':');
                if (!g_syms[s].global && colon != NULL && strlen(colon + 1) == base &&
                    strncmp(colon + 1, name, base) == 0) {
                    g_syms[s].copied = true;
                }
            }
        }
        read_dwarf(o, size, first);
    }
}

static void read_archive(const char* path)
{
    size_t size;
    unsigned char* a = read_all(path, &size);
    if (size < 8 || memcmp(a, "!<arch>\n", 8) != 0) {
        fprintf(stderr, "tgg-symbols: %s is not an archive\n", path);
        exit(1);
    }
    const char* long_names = NULL;
    size_t long_size = 0;
    for (size_t at = 8; at + 60 <= size;) {
        const unsigned char* h = a + at;
        char name[256];
        const size_t len = (size_t) strtoul((const char*) h + 48, NULL, 10);
        const unsigned char* data = h + 60;
        if (at + 60 + len > size) {
            break;
        }
        memcpy(name, h, 16);
        name[16] = '\0';
        if (strncmp(name, "// ", 3) == 0) {
            long_names = (const char*) data;
            long_size = len;
        } else if (name[0] == '/' && name[1] >= '0' && name[1] <= '9' && long_names != NULL) {
            const size_t off = (size_t) strtoul(name + 1, NULL, 10);
            size_t n = 0;
            while (off + n < long_size && long_names[off + n] != '/' && n + 1 < sizeof name) {
                n++;
            }
            memcpy(name, long_names + off, n);
            name[n] = '\0';
        } else {
            char* slash = strchr(name, '/');
            if (slash != NULL) {
                *slash = '\0';
            }
        }
        if (name[0] != '\0') {
            /* "file.c.o": the source file's name is what statics are
             * named after */
            size_t n = strlen(name);
            if (n > 2 && strcmp(name + n - 2, ".o") == 0) {
                name[n - 2] = '\0';
            }
            read_object(data, len, name);
        }
        at += 60 + len + (len & 1);
    }
    free(a);
}

/* The global names a shared library defines. */
static void read_excluded(const char* path)
{
    size_t size;
    unsigned char* o = read_all(path, &size);
    const Elf64_Ehdr* eh = (const Elf64_Ehdr*) o;
    if (size < sizeof *eh || memcmp(o, ELFMAG, SELFMAG) != 0 || o[EI_CLASS] != ELFCLASS64) {
        fprintf(stderr, "tgg-symbols: %s is not a 64-bit ELF library\n", path);
        exit(1);
    }
    const Elf64_Shdr* sh = (const Elf64_Shdr*) (o + eh->e_shoff);
    for (unsigned i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != SHT_DYNSYM) {
            continue;
        }
        const Elf64_Sym* syms = (const Elf64_Sym*) (o + sh[i].sh_offset);
        const char* names = (const char*) o + sh[sh[i].sh_link].sh_offset;
        for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++) {
            if (syms[k].st_shndx == SHN_UNDEF || ELF64_ST_BIND(syms[k].st_info) == STB_LOCAL) {
                continue;
            }
            g_excluded = xrealloc(g_excluded, (g_n_excluded + 1) * sizeof *g_excluded);
            g_excluded[g_n_excluded++] = strdup(names + syms[k].st_name);
        }
    }
    free(o);
}

static int by_string(const void* a, const void* b)
{
    return strcmp(*(char* const*) a, *(char* const*) b);
}

static int gone_by_name(const void* a, const void* b)
{
    return strcmp(((const gone*) a)->name, ((const gone*) b)->name);
}

static int by_name(const void* a, const void* b)
{
    return strcmp(((const sym*) a)->name, ((const sym*) b)->name);
}

/* ---- What mods import and what the executable exports -------------------- */

static bool excluded(const char* name)
{
    return bsearch(&name, g_excluded, g_n_excluded, sizeof *g_excluded, by_string) != NULL;
}

static bool c_identifier(const char* s)
{
    if (!(isalpha((unsigned char) *s) || *s == '_')) {
        return false;
    }
    for (; *s != '\0'; s++) {
        if (!(isalnum((unsigned char) *s) || *s == '_')) {
            return false;
        }
    }
    return true;
}

/* A global the loader can hand to mods: defined by the game, not by libc. */
static bool shared_global(size_t i)
{
    const sym* s = &g_syms[i];
    return s->global && !(i > 0 && strcmp(s->name, g_syms[i - 1].name) == 0) &&
           !excluded(s->name) && c_identifier(s->name);
}

/* Which of the data names the game's headers declare, and cleanly: every
 * occurrence of the name in a header is on a line after "extern". A data
 * name is a macro in mods (tgg/import.h), so a header that also uses it as a
 * field or a parameter would break; those, and names no header declares,
 * stay out. */
typedef struct {
    const char* name;
    int declared;
    bool clashes;
} data_name;

static data_name* g_data;
static size_t g_n_data;

static int data_by_name(const void* a, const void* b)
{
    return strcmp(((const data_name*) a)->name, ((const data_name*) b)->name);
}

static void scan_header(const char* path)
{
    size_t size;
    FILE* probe = fopen(path, "rb");
    if (probe == NULL) {
        return;
    }
    fclose(probe);
    unsigned char* text = read_all(path, &size);
    bool extern_seen = false;
    for (size_t i = 0; i < size;) {
        const unsigned char c = text[i];
        if (c == '\n') {
            extern_seen = false;
            i++;
        } else if (isalpha(c) || c == '_') {
            size_t j = i;
            while (j < size && (isalnum(text[j]) || text[j] == '_')) {
                j++;
            }
            char token[256];
            const size_t n = j - i;
            if (n < sizeof token) {
                memcpy(token, text + i, n);
                token[n] = '\0';
                if (strcmp(token, "extern") == 0) {
                    extern_seen = true;
                } else {
                    data_name key = {token, 0, false};
                    data_name* d = bsearch(&key, g_data, g_n_data, sizeof *g_data, data_by_name);
                    if (d != NULL) {
                        if (extern_seen) {
                            d->declared++;
                        } else {
                            d->clashes = true;
                        }
                    }
                }
            }
            i = j;
        } else if (isdigit(c)) {
            while (i < size && (isalnum(text[i]) || text[i] == '_' || text[i] == '.')) {
                i++;
            }
        } else {
            i++;
        }
    }
    free(text);
}

static void scan_dir(const char* dir)
{
    DIR* d = opendir(dir);
    if (d == NULL) {
        return;
    }
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] == '.') {
            continue;
        }
        char path[4096];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0) {
            continue;
        }
        const size_t n = strlen(e->d_name);
        if (S_ISDIR(st.st_mode)) {
            scan_dir(path);
        } else if (n > 2 && strcmp(e->d_name + n - 2, ".h") == 0) {
            scan_header(path);
        }
    }
    closedir(d);
}

/* game_imports.h: the redirect every mod source is compiled with. A function
 * keeps its name in the mod's source and gets another name in its object
 * file, tgg_fn_<name>, which the mod's own import object defines as a jump
 * through a slot the loader fills. A variable becomes a pointer in a slot the
 * loader fills, tgg_gd_<name>, used where the variable was. */
static void write_imports(const char* path, const char* dirs_file, char** extra, size_t n_extra)
{
    size_t n_data = 0;
    for (size_t i = 0; i < g_n_syms; i++) {
        if (!g_syms[i].func && shared_global(i)) {
            n_data++;
        }
    }
    g_data = xrealloc(NULL, (n_data + 1) * sizeof *g_data);
    for (size_t i = 0; i < g_n_syms; i++) {
        if (!g_syms[i].func && shared_global(i)) {
            g_data[g_n_data++] = (data_name) {g_syms[i].name, 0, false};
        }
    }
    qsort(g_data, g_n_data, sizeof *g_data, data_by_name);
    size_t n_dirs;
    unsigned char* dirs = read_all(dirs_file, &n_dirs);
    dirs[n_dirs] = '\0';
    for (char* line = strtok((char*) dirs, "\n"); line != NULL; line = strtok(NULL, "\n")) {
        scan_dir(line);
    }
    free(dirs);

    FILE* f = fopen(path, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", path);
        exit(1);
    }
    fprintf(f, "/* Written by tgg-symbols: how a mod reaches the game's functions and\n"
               " * variables (tgg/import.h). Every mod source is compiled with this first. */\n"
               "#ifndef TGG_GAME_IMPORTS_H\n#define TGG_GAME_IMPORTS_H\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        if (g_syms[i].func && shared_global(i)) {
            fprintf(f, "#pragma redefine_extname %s tgg_fn_%s\n", g_syms[i].name, g_syms[i].name);
        }
    }
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "#pragma redefine_extname %s tgg_fn_%s\n", extra[i], extra[i]);
    }
    for (size_t i = 0; i < g_n_data; i++) {
        if (g_data[i].declared > 0 && !g_data[i].clashes) {
            fprintf(f, "#define %s (*tgg_gd_%s)\n", g_data[i].name, g_data[i].name);
        }
    }
    fprintf(f, "#endif\n");
    fclose(f);
}

typedef struct {
    const char* name;
} table_name;

static int table_by_name(const void* a, const void* b)
{
    return strcmp(((const table_name*) a)->name, ((const table_name*) b)->name);
}

/* The table the executable links: every global function and variable of the
 * game by name, sorted, which the loader fills mods' slots from. Linked in,
 * so the executable needs no export table and no symbol lookup by the
 * operating system's loader. */
static void write_table(FILE* f, char** extra, size_t n_extra)
{
    size_t n = n_extra;
    for (size_t i = 0; i < g_n_syms; i++) {
        n += shared_global(i);
    }
    table_name* names = xrealloc(NULL, (n + 1) * sizeof *names);
    size_t k = 0;
    for (size_t i = 0; i < g_n_syms; i++) {
        if (shared_global(i)) {
            names[k++].name = g_syms[i].name;
        }
    }
    for (size_t i = 0; i < n_extra; i++) {
        names[k++].name = extra[i];
    }
    qsort(names, k, sizeof *names, table_by_name);
    fprintf(f, "\n/* Every global of the game mods may use, by name. */\n"
               "typedef struct {\n    const char* name;\n    const void* addr;\n} tgg_game_entry;\n");
    for (size_t i = 0; i < k; i++) {
        fprintf(f, "extern char %s[];\n", names[i].name);
    }
    fprintf(f, "const tgg_game_entry tgg_game_table[] = {\n");
    for (size_t i = 0; i < k; i++) {
        fprintf(f, "    {\"%s\", %s},\n", names[i].name, names[i].name);
    }
    fprintf(f, "    {0, 0},\n};\nconst unsigned long tgg_game_table_count = %zu;\n", k);
    free(names);
}

int main(int argc, char** argv)
{
    const char* archive = NULL;
    const char* symbols = NULL;
    const char* imports = NULL;
    const char* headers = NULL;
    const char* hookinfo = NULL;
    char** extra = NULL;
    size_t n_extra = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--symbols") == 0 && i + 1 < argc) {
            symbols = argv[++i];
        } else if (strcmp(argv[i], "--imports") == 0 && i + 1 < argc) {
            imports = argv[++i];
        } else if (strcmp(argv[i], "--headers") == 0 && i + 1 < argc) {
            headers = argv[++i];
        } else if (strcmp(argv[i], "--hookinfo") == 0 && i + 1 < argc) {
            hookinfo = argv[++i];
        } else if (strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
            read_excluded(argv[++i]);
        } else if (strcmp(argv[i], "--export") == 0 && i + 1 < argc) {
            extra = xrealloc(extra, (n_extra + 1) * sizeof *extra);
            extra[n_extra++] = argv[++i];
        } else if (archive == NULL && argv[i][0] != '-') {
            archive = argv[i];
        } else {
            fprintf(stderr, "usage: tgg-symbols <game.a> --symbols <out> --imports <out> --headers <dirs.txt> "
                            "--hookinfo <out> [--exclude <lib.so>]... [--export <name>]...\n");
            return 2;
        }
    }
    if (archive == NULL || symbols == NULL || imports == NULL || headers == NULL || hookinfo == NULL) {
        fprintf(stderr, "tgg-symbols: an archive, --symbols, --imports, --headers and --hookinfo are required\n");
        return 2;
    }
    read_archive(archive);
    qsort(g_syms, g_n_syms, sizeof *g_syms, by_name);
    qsort(g_excluded, g_n_excluded, sizeof *g_excluded, by_string);

    FILE* f = fopen(symbols, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", symbols);
        return 1;
    }
    fprintf(f,
        "# The game's functions and variables a mod can name, one per line:\n"
        "# \"func\" or \"data\", then the name a record uses. A static is\n"
        "# \"file.c:name\". \"copied\" marks a static function the compiler also\n"
        "# copied for some of its callers, which can't be hooked. \"local\" marks\n"
        "# a global the game doesn't export (a libc name), which mods can't\n"
        "# link against. \"runtime\" marks a function of the mod runtime, which\n"
        "# mods call and can't hook. \"sret\" marks a function that returns a struct\n"
        "# through a hidden pointer, so a before or after hook sees its arguments\n"
        "# shifted by one. \"inlined\" marks a function the compiler inlined at\n"
        "# some call sites, which a hook misses, and \"sites=N\" counts them.\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        const sym* s = &g_syms[i];
        if (i > 0 && strcmp(s->name, g_syms[i - 1].name) == 0) {
            continue;
        }
        const bool local = s->global && bsearch(&s->name, g_excluded, g_n_excluded,
                                             sizeof *g_excluded, by_string) != NULL;
        fprintf(f, "%s %s%s%s", s->func ? "func" : "data", s->name, s->copied ? " copied" : "",
            s->sret ? " sret" : "");
        if (s->sites > 0) {
            fprintf(f, " inlined sites=%u", s->sites);
        }
        fprintf(f, "%s\n", local ? " local" : "");
    }
    qsort(extra, n_extra, sizeof *extra, by_string);
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "func %s runtime\n", extra[i]);
    }
    fclose(f);

    /* The same facts as a table the executable links, sorted by name. */
    f = fopen(hookinfo, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", hookinfo);
        return 1;
    }
    size_t n_info = 0;
    fprintf(f, "/* Written by tgg-symbols: the functions a hook has to know about. */\n"
               "typedef struct {\n    const char* name;\n    int sret;\n    unsigned sites;\n} tgg_hookinfo;\n"
               "const tgg_hookinfo tgg_hookinfo_table[] = {\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        const sym* s = &g_syms[i];
        if (s->func && (s->sret || s->sites > 0) &&
            !(i > 0 && strcmp(s->name, g_syms[i - 1].name) == 0)) {
            fprintf(f, "    {\"%s\", %d, %u},\n", s->name, s->sret ? 1 : 0, s->sites);
            n_info++;
        }
    }
    fprintf(f, "    {0, 0, 0},\n};\nconst unsigned long tgg_hookinfo_count = %zu;\n", n_info);
    /* Functions with no body, by their plain name, with every call site
     * counted: the runtime says why a hook on one finds no symbol. */
    qsort(g_gone, g_n_gone, sizeof *g_gone, gone_by_name);
    fprintf(f, "const tgg_hookinfo tgg_hookinfo_inlined[] = {\n");
    size_t n_gone = 0;
    for (size_t i = 0; i < g_n_gone;) {
        size_t j = i;
        unsigned sites = 0;
        while (j < g_n_gone && strcmp(g_gone[j].name, g_gone[i].name) == 0) {
            sites += g_gone[j++].sites;
        }
        fprintf(f, "    {\"%s\", 0, %u},\n", g_gone[i].name, sites);
        n_gone++;
        i = j;
    }
    fprintf(f, "    {0, 0, 0},\n};\nconst unsigned long tgg_hookinfo_inlined_count = %zu;\n", n_gone);
    write_table(f, extra, n_extra);
    fclose(f);

    write_imports(imports, headers, extra, n_extra);
    return 0;
}
