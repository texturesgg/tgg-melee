/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-symbols: the game's symbols, from the archive of its objects.
 *
 *   tgg-symbols <game.a> --symbols <symbols.txt> --imports <game_imports.h>
 *               [--stable-imports <imports.h>]
 *               --headers <dirs.txt> --hookinfo <hookinfo.c> --statics <statics.c>
 *               [--exclude <lib.so>]... [--export <name>]... [--console <config/GALE01>]
 *
 * symbols.txt goes in the SDK: every function and variable of the game a
 * mod can name, statics as "file.c:name", and the mod runtime's functions
 * (each --export name), so a mod's build can check the names it hooks and
 * the symbols it links against. game_imports.h is what every mod source is
 * compiled with (tgg/internal/import.h says how it is used): it sends the game's
 * functions and header-declared variables through slots the loader fills.
 * imports.h does the same for a stable-tier mod, for the runtime's functions
 * alone, which every layout has.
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
 *
 * The archive's objects are ELF or COFF, read with elfutils, or Mach-O (macOS,
 * which has no elfutils), read with tgg_dwarf.h.
 */
#define _GNU_SOURCE
#if __has_include(<elfutils/libdw.h>)
#define TGG_HAVE_LIBDW 1
#include <dwarf.h>
#include <elf.h>
#include <elfutils/libdw.h>
#include <elfutils/libdwfl.h>
#include <libelf.h>
#else
#include "tgg_dwarf.h"
#endif
#include <stdbool.h>
#include <stdint.h>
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

/* The calling convention a function returns structs by: Microsoft x64 when set. */
static bool g_win64;
/* AArch64 (AAPCS64), when set: a struct returned in memory goes through x8,
 * which no argument uses, so no function's arguments shift and none is "sret". */
static bool g_aapcs64;
/* What the target puts before a C name in the object file ("_" on Mach-O): GCC
 * writes the new name of a #pragma redefine_extname as it is. */
static const char* g_prefix = "";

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

/* The copies GCC made of statics, by file: the executable's table of statics holds
 * them too, since a hook has to know a copy exists. */
typedef struct {
    char* file;
    char* name;
} clone;
static clone* g_clones;
static size_t g_n_clones;

static void add_clone(const char* file, const char* name)
{
    g_clones = xrealloc(g_clones, (g_n_clones + 1) * sizeof *g_clones);
    g_clones[g_n_clones++] = (clone) {strdup(file), strdup(name)};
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
    if (g_aapcs64) {
        return false;
    }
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
        if (g_win64) {
            /* Microsoft x64: a struct or union goes in a register only at 1, 2, 4 or 8 bytes */
            return size != 1 && size != 2 && size != 4 && size != 8;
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
static void walk_dwarf(Dwarf* dw, size_t first);

#ifdef TGG_HAVE_LIBDW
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
    walk_dwarf(dw, first);
    dwfl_end(dwfl);
}
#endif

static void walk_dwarf(Dwarf* dw, size_t first)
{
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
}

static uint16_t rd16(const unsigned char* p)
{
    return (uint16_t) (p[0] | p[1] << 8);
}

static uint32_t rd32(const unsigned char* p)
{
    return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24;
}

static uint64_t rd64(const unsigned char* p)
{
    return rd32(p) | (uint64_t) rd32(p + 4) << 32;
}

/* ---- Mach-O objects (macOS) -------------------------------------------------- */

/* One Mach-O object of the archive: its symbols, as the ELF reader takes them (a C
 * name starts with '_', which goes; one without it, or with a '.' in it, is a
 * compiler's own), and its DWARF (__DWARF,__debug_*), read in place. */
static void read_macho_object(const unsigned char* o, size_t size, const char* member)
{
    enum { LC_SEGMENT_64_ = 0x19, LC_SYMTAB_ = 0x2 };
    enum { N_STAB_ = 0xe0, N_EXT_ = 0x01, N_PEXT_ = 0x10, N_TYPE_ = 0x0e, N_SECT_ = 0xe };
    const uint32_t code_flags = 0x80000000u | 0x400u; /* pure or some instructions */
    if (size < 32 || rd32(o + 12) != 1 /* MH_OBJECT */) {
        return;
    }
    const uint32_t ncmds = rd32(o + 16);
    const uint32_t sizeofcmds = rd32(o + 20);
    if (sizeofcmds > size - 32) {
        fprintf(stderr, "tgg-symbols: %s: damaged load commands\n", member);
        exit(1);
    }
    /* Sections are numbered from 1 across the segments, in order. */
    uint32_t* flags = NULL;
    size_t n_sections = 0;
    size_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
#ifndef TGG_HAVE_LIBDW
    tgg_dw_section info = {0}, abbrev = {0}, str = {0}, line_str = {0}, str_offsets = {0};
#endif
    for (size_t at = 32, i = 0; i < ncmds; i++) {
        if (at + 8 > 32 + (size_t) sizeofcmds) {
            fprintf(stderr, "tgg-symbols: %s: damaged load commands\n", member);
            exit(1);
        }
        const uint32_t cmd = rd32(o + at);
        const uint32_t cmdsize = rd32(o + at + 4);
        if (cmdsize < 8 || at + cmdsize > 32 + (size_t) sizeofcmds) {
            fprintf(stderr, "tgg-symbols: %s: damaged load commands\n", member);
            exit(1);
        }
        if (cmd == LC_SEGMENT_64_ && cmdsize >= 72) {
            const uint32_t nsects = rd32(o + at + 64);
            if (nsects > (cmdsize - 72) / 80) {
                fprintf(stderr, "tgg-symbols: %s: damaged load commands\n", member);
                exit(1);
            }
            for (uint32_t k = 0; k < nsects; k++) {
                const unsigned char* h = o + at + 72 + (size_t) k * 80;
                char sect[17], seg[17];
                memcpy(sect, h, 16);
                memcpy(seg, h + 16, 16);
                sect[16] = seg[16] = '\0';
                flags = xrealloc(flags, (n_sections + 1) * sizeof *flags);
                flags[n_sections++] = rd32(h + 64);
                const size_t off = rd32(h + 48);
                const size_t len = (size_t) rd64(h + 40);
                if (strcmp(seg, "__DWARF") != 0 || off > size || len > size - off) {
                    continue;
                }
#ifndef TGG_HAVE_LIBDW
                const tgg_dw_section sec = {o + off, len};
                if (strcmp(sect, "__debug_info") == 0) {
                    info = sec;
                } else if (strcmp(sect, "__debug_abbrev") == 0) {
                    abbrev = sec;
                } else if (strcmp(sect, "__debug_str") == 0) {
                    str = sec;
                } else if (strcmp(sect, "__debug_line_str") == 0) {
                    line_str = sec;
                } else if (strcmp(sect, "__debug_str_offs") == 0) {
                    str_offsets = sec;
                }
#endif
            }
        } else if (cmd == LC_SYMTAB_ && cmdsize >= 24) {
            symoff = rd32(o + at + 8);
            nsyms = rd32(o + at + 12);
            stroff = rd32(o + at + 16);
            strsize = rd32(o + at + 20);
        }
        at += cmdsize;
    }
    if (symoff > size || nsyms > (size - symoff) / 16 || stroff > size || strsize > size - stroff) {
        fprintf(stderr, "tgg-symbols: %s: damaged symbol table\n", member);
        exit(1);
    }
    const char* strs = (const char*) o + stroff;
    const size_t first = g_n_syms;
    for (int pass = 0; pass < 2; pass++) {
        for (size_t k = 0; k < nsyms; k++) {
            const unsigned char* s = o + symoff + k * 16;
            const uint8_t type = s[4];
            const uint8_t sect = s[5];
            const uint32_t strx = rd32(s);
            if ((type & N_STAB_) != 0 || (type & N_TYPE_) != N_SECT_ || sect == 0 ||
                sect > n_sections || strx >= strsize || strs[strx] != '_') {
                continue;
            }
            const char* name = strs + strx + 1;
            const bool func = (flags[sect - 1] & code_flags) != 0;
            const bool global = (type & (N_EXT_ | N_PEXT_)) != 0;
            size_t base;
            if (pass == 0) {
                if (func && !global && is_copy(name, &base)) {
                    add_clone(member, name);
                }
                if (name[0] != '\0' && strchr(name, '.') == NULL) {
                    add(member, name, func, global);
                }
                continue;
            }
            /* Mark the statics the compiler copied. */
            if (!func || global || !is_copy(name, &base)) {
                continue;
            }
            for (size_t t = first; t < g_n_syms; t++) {
                const char* colon = strchr(g_syms[t].name, ':');
                if (!g_syms[t].global && colon != NULL && strlen(colon + 1) == base &&
                    strncmp(colon + 1, name, base) == 0) {
                    g_syms[t].copied = true;
                }
            }
        }
    }
    free(flags);
#ifndef TGG_HAVE_LIBDW
    if (info.size > 0) {
        Dwarf* dw = tgg_dwarf_open(info, abbrev, str, line_str, str_offsets);
        if (dw == NULL) {
            fprintf(stderr, "tgg-symbols: %s: damaged DWARF\n", member);
            exit(1);
        }
        walk_dwarf(dw, first);
        tgg_dwarf_close(dw);
    }
#else
    (void) first;
#endif
}

#ifdef TGG_HAVE_LIBDW
/* ---- COFF objects (MinGW) --------------------------------------------------- */

/* The DWARF libdw reads must be in an ELF file, so a COFF object's debug
 * sections go into one: a relocatable ELF with those sections and nothing
 * else. Its relocations are left out on purpose. What the COFF object relocates
 * in them are section-relative offsets, which the object already holds
 * (against a debug section's own symbol, at offset 0), and code addresses,
 * which this tool never reads. */
typedef struct {
    const char* name;
    const unsigned char* data;
    size_t size;
} debug_section;

static void read_coff_dwarf(const debug_section* secs, size_t n, size_t first)
{
    /* Sections: the null one, the debug sections, then an empty code section
     * (libdwfl wants a module with an address range), an empty symbol table
     * (it wants one) and the string tables. */
    enum { EXTRA = 5 };
    static const char tail_names[] = ".text\0.symtab\0.strtab\0.shstrtab";
    size_t names_size = 1 + sizeof tail_names;
    size_t data_size = sizeof(Elf64_Sym) + 1;
    for (size_t i = 0; i < n; i++) {
        names_size += strlen(secs[i].name) + 1;
        data_size += secs[i].size;
    }
    const size_t head = sizeof(Elf64_Ehdr);
    const size_t total = head + data_size + names_size + (n + EXTRA) * sizeof(Elf64_Shdr);
    unsigned char* out = xrealloc(NULL, total);
    memset(out, 0, total);
    Elf64_Ehdr* eh = (Elf64_Ehdr*) out;
    memcpy(eh->e_ident, ELFMAG, SELFMAG);
    eh->e_ident[EI_CLASS] = ELFCLASS64;
    eh->e_ident[EI_DATA] = ELFDATA2LSB;
    eh->e_ident[EI_VERSION] = EV_CURRENT;
    eh->e_type = ET_REL;
    eh->e_machine = EM_X86_64;
    eh->e_version = EV_CURRENT;
    eh->e_ehsize = sizeof *eh;
    eh->e_shentsize = sizeof(Elf64_Shdr);
    eh->e_shnum = (uint16_t) (n + EXTRA);
    eh->e_shstrndx = (uint16_t) (n + EXTRA - 1);
    eh->e_shoff = head + data_size + names_size;
    Elf64_Shdr* sh = (Elf64_Shdr*) (out + eh->e_shoff);
    unsigned char* at = out + head;
    char* names = (char*) out + head + data_size;
    size_t name_at = 1;
    for (size_t i = 0; i < n; i++) {
        memcpy(at, secs[i].data, secs[i].size);
        sh[i + 1].sh_name = (uint32_t) name_at;
        sh[i + 1].sh_type = SHT_PROGBITS;
        sh[i + 1].sh_offset = (size_t) (at - out);
        sh[i + 1].sh_size = secs[i].size;
        sh[i + 1].sh_addralign = 1;
        at += secs[i].size;
        strcpy(names + name_at, secs[i].name);
        name_at += strlen(secs[i].name) + 1;
    }
    memcpy(names + name_at, tail_names, sizeof tail_names);
    Elf64_Shdr* text = &sh[n + 1];
    Elf64_Shdr* symtab = &sh[n + 2];
    Elf64_Shdr* strtab = &sh[n + 3];
    Elf64_Shdr* shstrtab = &sh[n + 4];
    text->sh_name = (uint32_t) name_at;
    text->sh_type = SHT_NOBITS;
    text->sh_flags = SHF_ALLOC | SHF_EXECINSTR;
    text->sh_size = 16;
    text->sh_addralign = 16;
    symtab->sh_name = (uint32_t) name_at + 6;
    symtab->sh_type = SHT_SYMTAB;
    symtab->sh_offset = (size_t) (at - out);
    symtab->sh_size = sizeof(Elf64_Sym);
    symtab->sh_link = (uint32_t) (n + 3);
    symtab->sh_info = 1;
    symtab->sh_addralign = 8;
    symtab->sh_entsize = sizeof(Elf64_Sym);
    at += sizeof(Elf64_Sym);
    strtab->sh_name = (uint32_t) name_at + 14;
    strtab->sh_type = SHT_STRTAB;
    strtab->sh_offset = (size_t) (at - out);
    strtab->sh_size = 1;
    strtab->sh_addralign = 1;
    shstrtab->sh_name = (uint32_t) name_at + 22;
    shstrtab->sh_type = SHT_STRTAB;
    shstrtab->sh_offset = head + data_size;
    shstrtab->sh_size = names_size;
    shstrtab->sh_addralign = 1;
    read_dwarf(out, total, first);
    free(out);
}

/* One COFF object of the archive: its symbols, as the ELF reader takes them
 * (a name with a '.' in it is a compiler's own), and its DWARF. */
static void read_coff_object(const unsigned char* o, size_t size, const char* member)
{
    if (size < 20 || rd16(o) != 0x8664) {
        return;
    }
    const unsigned n_sections = rd16(o + 2);
    const size_t sym_at = rd32(o + 8);
    const size_t n_syms = rd32(o + 12);
    const size_t sect_at = 20 + rd16(o + 16);
    const size_t strtab_at = sym_at + n_syms * 18;
    if (sect_at + (size_t) n_sections * 40 > size || strtab_at + 4 > size) {
        fprintf(stderr, "tgg-symbols: %s: damaged COFF headers\n", member);
        exit(1);
    }
    const char* strtab = (const char*) o + strtab_at;
    const size_t strtab_size = rd32(o + strtab_at);
    uint32_t* flags = xrealloc(NULL, (n_sections + 1) * sizeof *flags);
    debug_section* debug = xrealloc(NULL, (n_sections + 1) * sizeof *debug);
    size_t n_debug = 0;
    for (unsigned i = 0; i < n_sections; i++) {
        const unsigned char* h = o + sect_at + (size_t) i * 40;
        char name[9];
        memcpy(name, h, 8);
        name[8] = '\0';
        const char* resolved = name;
        if (name[0] == '/' && strtab_at + strtoul(name + 1, NULL, 10) < size) {
            resolved = strtab + strtoul(name + 1, NULL, 10);
        }
        flags[i] = rd32(h + 36);
        if (strncmp(resolved, ".debug_", 7) == 0 && rd32(h + 20) + (size_t) rd32(h + 16) <= size) {
            debug[n_debug++] = (debug_section) {
                strdup(resolved), o + rd32(h + 20), rd32(h + 16)};
        }
    }
    /* The name of symbol k, in a buffer that lives until the next call. */
    static char inline_name[9];
    #define COFF_NAME(sym, out)                                                   \
        do {                                                                      \
            if (rd32(sym) == 0) {                                                 \
                const size_t off_ = rd32((sym) + 4);                              \
                (out) = off_ < strtab_size ? strtab + off_ : "";                  \
            } else {                                                              \
                memcpy(inline_name, (sym), 8);                                    \
                inline_name[8] = '\0';                                            \
                (out) = inline_name;                                              \
            }                                                                     \
        } while (0)
    const size_t first = g_n_syms;
    char file_buf[256];
    snprintf(file_buf, sizeof file_buf, "%s", member);
    const char* file = file_buf;
    for (size_t k = 0; k < n_syms; k += 1 + o[sym_at + k * 18 + 17]) {
        const unsigned char* s = o + sym_at + k * 18;
        const int section = (int16_t) rd16(s + 12);
        const int class_ = s[16];
        const unsigned aux = s[17];
        const char* name;
        COFF_NAME(s, name);
        if (class_ == 103) {
            /* The source file, in the auxiliary record: inline, or at an offset in
             * the string table when it doesn't fit. */
            char buf[256];
            if (aux > 0 && rd32(s + 18) == 0 && rd32(s + 22) < strtab_size) {
                snprintf(buf, sizeof buf, "%s", strtab + rd32(s + 22));
            } else {
                const size_t len = aux * 18 < sizeof buf - 1 ? aux * 18 : sizeof buf - 1;
                memcpy(buf, s + 18, len);
                buf[len] = '\0';
            }
            const char* slash = strrchr(buf, '/');
            snprintf(file_buf, sizeof file_buf, "%s", slash != NULL ? slash + 1 : buf);
            continue;
        }
        size_t copy_base;
        if (section > 0 && class_ == 3 && (flags[section - 1] & 0x20000020u) != 0 &&
            is_copy(name, &copy_base)) {
            add_clone(file, name);
        }
        if (section <= 0 || (class_ != 2 && class_ != 3) || name[0] == '\0' ||
            strchr(name, '.') != NULL) {
            continue;
        }
        const bool func = (flags[section - 1] & 0x20000020u) != 0;
        add(file, name, func, class_ == 2);
    }
    for (size_t k = 0; k < n_syms; k += 1 + o[sym_at + k * 18 + 17]) {
        const unsigned char* s = o + sym_at + k * 18;
        const int section = (int16_t) rd16(s + 12);
        const char* name;
        COFF_NAME(s, name);
        size_t base;
        if (section <= 0 || s[16] != 3 || !(flags[section - 1] & 0x20000020u) ||
            !is_copy(name, &base)) {
            continue;
        }
        for (size_t t = first; t < g_n_syms; t++) {
            const char* colon = strchr(g_syms[t].name, ':');
            if (!g_syms[t].global && colon != NULL && strlen(colon + 1) == base &&
                strncmp(colon + 1, name, base) == 0) {
                g_syms[t].copied = true;
            }
        }
    }
    if (n_debug > 0) {
        read_coff_dwarf(debug, n_debug, first);
    }
    for (size_t i = 0; i < n_debug; i++) {
        free((char*) debug[i].name);
    }
    free(debug);
    free(flags);
}

#endif

/* One relocatable object of the archive, ELF, COFF or Mach-O. */
static void read_object(const unsigned char* o, size_t size, const char* member)
{
    if (size >= 8 && rd32(o) == 0xfeedfacf && rd32(o + 4) == 0x0100000c) {
        read_macho_object(o, size, member);
        return;
    }
#ifdef TGG_HAVE_LIBDW
    if (size >= 2 && o[0] == 0x64 && o[1] == 0x86) {
        read_coff_object(o, size, member);
        return;
    }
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
            size_t copy_base;
            if (type == STT_FUNC && bind == STB_LOCAL && is_copy(name, &copy_base)) {
                add_clone(file, name);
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
#endif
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
        if (strncmp(name, "#1/", 3) == 0) {
            /* BSD (macOS): the name is the first n bytes of the member */
            const size_t n = (size_t) strtoul(name + 3, NULL, 10);
            if (n > len || n >= sizeof name) {
                break;
            }
            memcpy(name, data, n);
            name[n] = '\0';
            data += n;
            if (strncmp(name, "__.SYMDEF", 9) != 0) {
                size_t k = strlen(name);
                if (k > 2 && strcmp(name + k - 2, ".o") == 0) {
                    name[k - 2] = '\0';
                }
                read_object(data, len - n, name);
            }
            at += 60 + len + (len & 1);
            continue;
        }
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

/* The global names an archive defines, from its symbol index (the first member). */
static void read_excluded_archive(const unsigned char* a, size_t size)
{
    if (size < 8 + 60 + 4 || a[8] != '/' || a[9] != ' ') {
        fprintf(stderr, "tgg-symbols: an archive to exclude has no symbol index\n");
        exit(1);
    }
    const size_t len = (size_t) strtoul((const char*) a + 8 + 48, NULL, 10);
    const unsigned char* d = a + 8 + 60;
    const size_t count = (size_t) d[0] << 24 | (size_t) d[1] << 16 | (size_t) d[2] << 8 | d[3];
    const char* name = (const char*) d + 4 + count * 4;
    for (size_t i = 0; i < count && name < (const char*) d + len; i++) {
        g_excluded = xrealloc(g_excluded, (g_n_excluded + 1) * sizeof *g_excluded);
        g_excluded[g_n_excluded++] = strdup(name);
        name += strlen(name) + 1;
    }
}

/* The names a text stub (.tbd, macOS) says its library exports or re-exports:
 * every symbol in its "exports" and "reexports" lists, less the leading '_'. */
static void read_excluded_tbd(unsigned char* text, size_t size)
{
    text[size] = '\0';
    bool exporting = false;
    for (char* line = (char*) text; line != NULL && *line != '\0';) {
        char* end = strchr(line, '\n');
        if (end != NULL) {
            *end = '\0';
        }
        if (line[0] != ' ' && line[0] != '-') {
            exporting = strncmp(line, "exports:", 8) == 0 || strncmp(line, "reexports:", 10) == 0;
        } else if (exporting) {
            for (char* p = line; *p != '\0';) {
                while (*p == ' ' || *p == ',' || *p == '[' || *p == ']' || *p == '\'') {
                    p++;
                }
                char* q = p;
                while (*q != '\0' && *q != ' ' && *q != ',' && *q != ']' && *q != '\'') {
                    q++;
                }
                const char saved = *q;
                *q = '\0';
                if (p[0] == '_' && q[-1] != ':') {
                    g_excluded = xrealloc(g_excluded, (g_n_excluded + 1) * sizeof *g_excluded);
                    g_excluded[g_n_excluded++] = strdup(p + 1);
                }
                *q = saved;
                p = q;
            }
        }
        line = end != NULL ? end + 1 : NULL;
    }
}

/* The global names a shared library, an archive or a text stub defines. */
static void read_excluded(const char* path)
{
    size_t size;
    unsigned char* o = read_all(path, &size);
    if (size >= 8 && memcmp(o, "!<arch>\n", 8) == 0) {
        read_excluded_archive(o, size);
        free(o);
        return;
    }
    if (size >= 3 && memcmp(o, "---", 3) == 0) {
        read_excluded_tbd(o, size);
        free(o);
        return;
    }
#ifndef TGG_HAVE_LIBDW
    fprintf(stderr, "tgg-symbols: %s is not an archive or a text stub\n", path);
    exit(1);
#else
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
#endif
}

/* ---- Console addresses (--console <config/GALE01>) ---------------------------
 * A function or variable is its address in the console game (1.02): its name
 * is how the decomp spells it today. The decomp's symbols.txt has each name's
 * address; splits.txt has each source file's ranges, which tell two statics
 * of the same name apart. */

typedef struct {
    char* name;
    uint32_t addr;
} console_sym;
static console_sym* g_console;
static size_t g_n_console;

typedef struct {
    char* file; /* "ftcommon.c": the file's base name, as a static's name has it */
    uint32_t start, end;
} console_range;
static console_range* g_ranges;
static size_t g_n_ranges;

static int by_console_name(const void* a, const void* b)
{
    return strcmp(((const console_sym*) a)->name, ((const console_sym*) b)->name);
}

static void read_console(const char* dir)
{
    char path[4096];
    snprintf(path, sizeof path, "%s/symbols.txt", dir);
    FILE* f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't read %s\n", path);
        exit(1);
    }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        /* "name = .text:0x80003100; // type:function size:0x30 scope:global" */
        char name[512];
        unsigned addr;
        if (sscanf(line, "%511s = %*[^:]:0x%x;", name, &addr) != 2) {
            continue;
        }
        g_console = realloc(g_console, (g_n_console + 1) * sizeof *g_console);
        g_console[g_n_console].name = strdup(name);
        g_console[g_n_console].addr = addr;
        g_n_console++;
    }
    fclose(f);
    qsort(g_console, g_n_console, sizeof *g_console, by_console_name);

    snprintf(path, sizeof path, "%s/splits.txt", dir);
    f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't read %s\n", path);
        exit(1);
    }
    char file[512] = "";
    while (fgets(line, sizeof line, f)) {
        unsigned start, end;
        if (line[0] != '\t' && line[0] != ' ' && strchr(line, ':') != NULL &&
            strstr(line, "Sections:") != line) {
            /* "melee/ft/ftcommon.c:" */
            *strrchr(line, ':') = '\0';
            const char* base = strrchr(line, '/');
            snprintf(file, sizeof file, "%s", base != NULL ? base + 1 : line);
        } else if (file[0] != '\0' &&
                   sscanf(line, " %*s start:0x%x end:0x%x", &start, &end) == 2) {
            g_ranges = realloc(g_ranges, (g_n_ranges + 1) * sizeof *g_ranges);
            g_ranges[g_n_ranges].file = strdup(file);
            g_ranges[g_n_ranges].start = start;
            g_ranges[g_n_ranges].end = end;
            g_n_ranges++;
        }
    }
    fclose(f);
}

static bool in_file(const char* file, size_t len, uint32_t addr)
{
    for (size_t i = 0; i < g_n_ranges; i++) {
        if (strlen(g_ranges[i].file) == len && strncmp(g_ranges[i].file, file, len) == 0 &&
            addr >= g_ranges[i].start && addr < g_ranges[i].end) {
            return true;
        }
    }
    return false;
}

/* The console address of a symbol as symbols.txt names it ("name", or
 * "file.c:name" for a static), or 0 when the console game has no such
 * symbol (the port's own, a libc name) or the name is ambiguous */
static uint32_t console_addr(const char* sym_name)
{
    const char* colon = strchr(sym_name, ':');
    const char* name = colon != NULL ? colon + 1 : sym_name;
    console_sym key = { (char*) name, 0 };
    console_sym* hit = bsearch(&key, g_console, g_n_console, sizeof *g_console, by_console_name);
    if (hit == NULL) {
        return 0;
    }
    console_sym* first = hit;
    while (first > g_console && strcmp(first[-1].name, name) == 0) {
        first--;
    }
    console_sym* last = hit;
    while (last + 1 < g_console + g_n_console && strcmp(last[1].name, name) == 0) {
        last++;
    }
    if (first == last) {
        return first->addr;
    }
    /* Several of that name: a static's file picks one */
    if (colon == NULL) {
        return 0;
    }
    uint32_t found = 0;
    for (console_sym* c = first; c <= last; c++) {
        if (in_file(sym_name, (size_t) (colon - sym_name), c->addr)) {
            if (found != 0) {
                return 0;
            }
            found = c->addr;
        }
    }
    return found;
}

/* ---- Aliases (--aliases <aliases.txt> --aliases-header <aliases.h>) ----------
 * The names the decomp retired, each with the name it has now ("old new" a
 * line), kept by every decomp sync from its rename map. A mod that still
 * spells the old name builds, with a warning (aliases.h), and the loader
 * finds its records by it (tgg_alias_table in hookinfo.c). An alias goes when
 * its new name is no longer the game's, or its old name is one again. */

typedef struct {
    char* old;
    char* now;
} alias;
static alias* g_aliases;
static size_t g_n_aliases;

static void read_aliases(const char* path)
{
    FILE* f = fopen(path, "r");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't read %s\n", path);
        exit(1);
    }
    char line[1024];
    while (fgets(line, sizeof line, f)) {
        char old[512], now[512];
        if (line[0] == '#' || sscanf(line, "%511s %511s", old, now) != 2) {
            continue;
        }
        g_aliases = realloc(g_aliases, (g_n_aliases + 1) * sizeof *g_aliases);
        g_aliases[g_n_aliases].old = strdup(old);
        g_aliases[g_n_aliases].now = strdup(now);
        g_n_aliases++;
    }
    fclose(f);
}

static int alias_by_old(const void* a, const void* b)
{
    return strcmp(((const alias*) a)->old, ((const alias*) b)->old);
}

static int by_name(const void* a, const void* b);

static bool is_symbol(const char* name)
{
    sym key = {(char*) name, false, false, false, false, 0};
    return bsearch(&key, g_syms, g_n_syms, sizeof *g_syms, by_name) != NULL;
}

/* Keeps the aliases this build can honor (g_syms sorted by name) */
static void keep_aliases(void)
{
    size_t kept = 0;
    for (size_t i = 0; i < g_n_aliases; i++) {
        if (is_symbol(g_aliases[i].now) && !is_symbol(g_aliases[i].old)) {
            g_aliases[kept++] = g_aliases[i];
        }
    }
    g_n_aliases = kept;
    qsort(g_aliases, g_n_aliases, sizeof *g_aliases, alias_by_old);
}

static void write_aliases_header(const char* path)
{
    FILE* f = fopen(path, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", path);
        exit(1);
    }
    fprintf(f, "/* Written by tgg-symbols: the game's names the decomp retired, each still\n"
               " * spelling its new name, with a warning. `tgg mod fix` renames them. */\n"
               "#ifndef TGG_GAME_ALIASES_H\n#define TGG_GAME_ALIASES_H\n");
    for (size_t i = 0; i < g_n_aliases; i++) {
        /* A static's alias is the loader's alone: source names statics in strings */
        if (strchr(g_aliases[i].old, ':') == NULL && strchr(g_aliases[i].now, ':') == NULL) {
            fprintf(f,
                "#define %s _Pragma(\"GCC warning \\\"%s is now %s: tgg mod fix renames it\\\"\") %s\n",
                g_aliases[i].old, g_aliases[i].old, g_aliases[i].now, g_aliases[i].now);
        }
    }
    fprintf(f, "#endif\n");
    fclose(f);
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
 * occurrence of the name in a header, outside comments, is on a line after
 * "extern". A data name is a macro in mods (tgg/internal/import.h), so a header that
 * also uses it as a field or a parameter would break; those, and names no
 * header declares, stay out. */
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
        if (c == '/' && i + 1 < size && text[i + 1] == '*') {
            /* A comment naming a variable isn't a use of it */
            i += 2;
            while (i + 1 < size && !(text[i] == '*' && text[i + 1] == '/')) {
                i++;
            }
            i += 2;
        } else if (c == '/' && i + 1 < size && text[i + 1] == '/') {
            while (i < size && text[i] != '\n') {
                i++;
            }
        } else if (c == '\n') {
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
static void write_imports(const char* path, const char* dirs_file, char** extra, size_t n_extra,
    bool aliases)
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
               " * variables (tgg/internal/import.h). Every mod source is compiled with this first. */\n"
               "#ifndef TGG_GAME_IMPORTS_H\n#define TGG_GAME_IMPORTS_H\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        if (g_syms[i].func && shared_global(i)) {
            fprintf(f, "#pragma redefine_extname %s %stgg_fn_%s\n", g_syms[i].name, g_prefix,
                g_syms[i].name);
        }
    }
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "#pragma redefine_extname %s %stgg_fn_%s\n", extra[i], g_prefix, extra[i]);
    }
    for (size_t i = 0; i < g_n_data; i++) {
        if (g_data[i].declared > 0 && !g_data[i].clashes) {
            fprintf(f, "#define %s (*tgg_gd_%s)\n", g_data[i].name, g_data[i].name);
        }
    }
    if (aliases) {
        /* The names the decomp retired, after the names they now spell */
        fprintf(f, "#include \"game/aliases.h\"\n");
    }
    fprintf(f, "#endif\n");
    fclose(f);
}

/* imports.h: the same for a stable-tier mod, which reaches nothing of the game
 * but the runtime's own functions (--export), the same in every layout. */
static void write_stable_imports(const char* path, char** extra, size_t n_extra)
{
    FILE* f = fopen(path, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", path);
        exit(1);
    }
    fprintf(f, "/* Written by tgg-symbols: how a stable-tier mod reaches the runtime's\n"
               " * functions (tgg/internal/import.h). Every stable-tier mod source is compiled with this\n"
               " * first. */\n"
               "#ifndef TGG_IMPORTS_H\n#define TGG_IMPORTS_H\n");
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "#pragma redefine_extname %s %stgg_fn_%s\n", extra[i], g_prefix, extra[i]);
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

/* The table of the game's statics the executable links (tgg_statics): where each is
 * has to be read from the linked executable, so tgg-statics fills the addresses in
 * after the link (tgg_statics.c). The table is one byte string, so nothing in it
 * needs a relocation and the tool finds it by its first 16 bytes:
 *
 *   "tgg-statics\0\0\0\0\0", a little-endian u64 row count, then per row
 *   a u64 address (the image's start to the symbol, 0 until filled), a u8 that is 1
 *   for a function, "file.c\0" and "name\0".
 *
 * A row is a static of symbols.txt, or a copy the compiler made of one. */
static void write_statics(const char* path)
{
    FILE* f = fopen(path, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", path);
        exit(1);
    }
    size_t n = g_n_clones;
    for (size_t i = 0; i < g_n_syms; i++) {
        n += !g_syms[i].global;
    }
    fprintf(f, "/* Written by tgg-symbols: the game's statics (see tgg_statics.c). */\n"
               "const char tgg_statics[] =\n    \"tgg-statics\\0\\0\\0\\0\\0\"\n    \"");
    for (int b = 0; b < 8; b++) {
        fprintf(f, "\\%03o", (unsigned) ((n >> (8 * b)) & 0xff));
    }
    fprintf(f, "\"\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        const sym* s = &g_syms[i];
        if (s->global) {
            continue;
        }
        const char* colon = strchr(s->name, ':');
        fprintf(f, "    \"\\0\\0\\0\\0\\0\\0\\0\\0\\00%d\" \"%.*s\\0\" \"%s\\0\"\n", s->func ? 1 : 0,
            (int) (colon - s->name), s->name, colon + 1);
    }
    for (size_t i = 0; i < g_n_clones; i++) {
        fprintf(f, "    \"\\0\\0\\0\\0\\0\\0\\0\\0\\001\" \"%s\\0\" \"%s\\0\"\n", g_clones[i].file,
            g_clones[i].name);
    }
    fprintf(f, "    ;\n");
    fclose(f);
}

int main(int argc, char** argv)
{
    const char* archive = NULL;
    const char* symbols = NULL;
    const char* imports = NULL;
    const char* stable_imports = NULL;
    const char* headers = NULL;
    const char* hookinfo = NULL;
    const char* statics = NULL;
    const char* aliases_header = NULL;
    char** extra = NULL;
    size_t n_extra = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--symbols") == 0 && i + 1 < argc) {
            symbols = argv[++i];
        } else if (strcmp(argv[i], "--imports") == 0 && i + 1 < argc) {
            imports = argv[++i];
        } else if (strcmp(argv[i], "--stable-imports") == 0 && i + 1 < argc) {
            stable_imports = argv[++i];
        } else if (strcmp(argv[i], "--headers") == 0 && i + 1 < argc) {
            headers = argv[++i];
        } else if (strcmp(argv[i], "--abi") == 0 && i + 1 < argc) {
            g_win64 = strcmp(argv[++i], "win64") == 0;
            g_aapcs64 = strcmp(argv[i], "aapcs64") == 0;
        } else if (strcmp(argv[i], "--prefix") == 0 && i + 1 < argc) {
            g_prefix = argv[++i];
        } else if (strcmp(argv[i], "--hookinfo") == 0 && i + 1 < argc) {
            hookinfo = argv[++i];
        } else if (strcmp(argv[i], "--statics") == 0 && i + 1 < argc) {
            statics = argv[++i];
        } else if (strcmp(argv[i], "--console") == 0 && i + 1 < argc) {
            read_console(argv[++i]);
        } else if (strcmp(argv[i], "--aliases") == 0 && i + 1 < argc) {
            read_aliases(argv[++i]);
        } else if (strcmp(argv[i], "--aliases-header") == 0 && i + 1 < argc) {
            aliases_header = argv[++i];
        } else if (strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
            read_excluded(argv[++i]);
        } else if (strcmp(argv[i], "--export") == 0 && i + 1 < argc) {
            extra = xrealloc(extra, (n_extra + 1) * sizeof *extra);
            extra[n_extra++] = argv[++i];
        } else if (archive == NULL && argv[i][0] != '-') {
            archive = argv[i];
        } else {
            fprintf(stderr, "usage: tgg-symbols <game.a> --symbols <out> --imports <out> [--stable-imports <out>] --headers <dirs.txt> "
                            "--hookinfo <out> --statics <out> [--abi sysv|win64|aapcs64] [--prefix _] [--exclude <lib>]... "
                            "[--export <name>]...\n");
            return 2;
        }
    }
    if (archive == NULL || symbols == NULL || imports == NULL || headers == NULL || hookinfo == NULL ||
        statics == NULL) {
        fprintf(stderr, "tgg-symbols: an archive, --symbols, --imports, --headers, --hookinfo and --statics are required\n");
        return 2;
    }
    read_archive(archive);
    qsort(g_syms, g_n_syms, sizeof *g_syms, by_name);
    keep_aliases();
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
        "# some call sites, which a hook misses, and \"sites=N\" counts them.\n"
        "# \"addr=\" is its address in the console game (1.02), which stays the\n"
        "# same when the decomp renames it: what records and the registry compare.\n");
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
        const uint32_t addr = g_n_console > 0 ? console_addr(s->name) : 0;
        if (addr != 0) {
            fprintf(f, " addr=0x%08X", (unsigned) addr);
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
    /* Retired names and their names now, sorted by the old one, for the loader */
    fprintf(f, "typedef struct {\n    const char* old;\n    const char* now;\n} tgg_alias;\n"
               "const tgg_alias tgg_alias_table[] = {\n");
    for (size_t i = 0; i < g_n_aliases; i++) {
        fprintf(f, "    {\"%s\", \"%s\"},\n", g_aliases[i].old, g_aliases[i].now);
    }
    fprintf(f, "    {0, 0},\n};\nconst unsigned long tgg_alias_count = %zu;\n", g_n_aliases);
    write_table(f, extra, n_extra);
    fclose(f);

    write_statics(statics);
    write_imports(imports, headers, extra, n_extra, aliases_header != NULL);
    if (stable_imports != NULL) {
        write_stable_imports(stable_imports, extra, n_extra);
    }
    if (aliases_header != NULL) {
        write_aliases_header(aliases_header);
    }
    return 0;
}
