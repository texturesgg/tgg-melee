/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-statics: fills the game's table of statics in a linked executable.
 *
 *   tgg-statics <executable>
 *
 * tgg-symbols writes tgg_statics (its comment has the layout): a row for each static
 * function and variable of the game, "file.c" and "name", with the address left at 0
 * because only the link decides it. This reads the executable's symbol table, which
 * still has its source file entries at this point, and writes each row's address into
 * the file, relative to the image's start: the runtime adds where the executable was
 * loaded. A release can then strip the symbol table: the loader reads the table.
 *
 * Rows that name the same file and symbol (two source files called list.c) get the
 * matching symbols in address order; a row whose symbol the linker dropped keeps 0.
 * Handles x86-64 ELF position-independent executables, PE images and arm64 Mach-O
 * executables (whose debug map, the stabs the linker leaves for dsymutil, says
 * which source file each static came from; the executable is signed again
 * after, since this changes it).
 */
#if __has_include(<elf.h>)
#include <elf.h>
#define TGG_HAVE_ELF 1
#endif
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char kMagic[16] = "tgg-statics";

typedef struct {
    char* key; /* "file.c\0name", the file name's length first */
    uint64_t addr;
} symbol;

static symbol* g_symbols;
static size_t g_n_symbols;

static void die(const char* message)
{
    fprintf(stderr, "tgg-statics: %s\n", message);
    exit(1);
}

static const char* base_name(const char* path)
{
    const char* slash = strrchr(path, '/');
    const char* back = strrchr(path, '\\');
    if (back != NULL && (slash == NULL || back > slash)) {
        slash = back;
    }
    return slash != NULL ? slash + 1 : path;
}

static void add(const char* file, const char* name, uint64_t addr)
{
    file = base_name(file);
    const size_t file_len = strlen(file);
    const size_t name_len = strlen(name);
    char* key = malloc(file_len + name_len + 2);
    if (key == NULL) {
        die("out of memory");
    }
    memcpy(key, file, file_len + 1);
    memcpy(key + file_len + 1, name, name_len + 1);
    g_symbols = realloc(g_symbols, (g_n_symbols + 1) * sizeof *g_symbols);
    if (g_symbols == NULL) {
        die("out of memory");
    }
    g_symbols[g_n_symbols++] = (symbol) {key, addr};
}

static uint32_t rd16(const uint8_t* p)
{
    return (uint32_t) p[0] | (uint32_t) p[1] << 8;
}

static uint32_t rd32(const uint8_t* p)
{
    return rd16(p) | rd16(p + 2) << 16;
}

#ifdef TGG_HAVE_ELF
static void read_elf(const uint8_t* f, size_t size)
{
    Elf64_Ehdr eh;
    memcpy(&eh, f, sizeof eh);
    if (eh.e_ident[EI_CLASS] != ELFCLASS64 || eh.e_ident[EI_DATA] != ELFDATA2LSB ||
        eh.e_machine != EM_X86_64) {
        die("not an x86-64 ELF file");
    }
    if (eh.e_type != ET_DYN) {
        die("the executable isn't position independent");
    }
    if (eh.e_shoff > size || (size - eh.e_shoff) / sizeof(Elf64_Shdr) < eh.e_shnum) {
        die("damaged section headers");
    }
    const Elf64_Shdr* sh = (const Elf64_Shdr*) (f + eh.e_shoff);
    for (unsigned i = 0; i < eh.e_shnum; i++) {
        if (sh[i].sh_type != SHT_SYMTAB || sh[i].sh_link >= eh.e_shnum) {
            continue;
        }
        const Elf64_Shdr* strs = &sh[sh[i].sh_link];
        if (sh[i].sh_offset > size || sh[i].sh_size > size - sh[i].sh_offset ||
            strs->sh_offset > size || strs->sh_size > size - strs->sh_offset) {
            die("damaged symbol table");
        }
        const Elf64_Sym* syms = (const Elf64_Sym*) (f + sh[i].sh_offset);
        const char* names = (const char*) f + strs->sh_offset;
        const char* file = "";
        for (size_t k = 0; k < sh[i].sh_size / sizeof(Elf64_Sym); k++) {
            const Elf64_Sym* s = &syms[k];
            const int type = ELF64_ST_TYPE(s->st_info);
            if (s->st_name >= strs->sh_size) {
                continue;
            }
            if (type == STT_FILE) {
                file = names + s->st_name;
            } else if (ELF64_ST_BIND(s->st_info) == STB_LOCAL && s->st_shndx != SHN_UNDEF &&
                       (type == STT_FUNC || type == STT_OBJECT) && names[s->st_name] != '\0') {
                add(file, names + s->st_name, s->st_value);
            }
        }
        return;
    }
    die("the executable has no symbol table");
}
#endif

static uint64_t rd64(const uint8_t* p)
{
    return rd32(p) | (uint64_t) rd32(p + 4) << 32;
}

/* A Mach-O executable: the statics from its symbol table, each placed in its
 * source file by the debug map. Each object file's stabs open with N_SO entries
 * naming the source file, then hold an N_FUN for each function and an N_STSYM for
 * each variable, by address. A static the compiler made an alias of another
 * (identical code folded into one body) has no stab of its own, so a static is
 * placed by its address, which the alias shares. Addresses are made relative to
 * __TEXT, where the image starts. */
typedef struct {
    uint64_t addr;
    const char* file;
} placed;

static int by_addr(const void* a, const void* b)
{
    const uint64_t x = ((const placed*) a)->addr;
    const uint64_t y = ((const placed*) b)->addr;
    return x < y ? -1 : x > y;
}

static void read_macho(const uint8_t* f, size_t size)
{
    enum { LC_SEGMENT_64 = 0x19, LC_SYMTAB = 0x2 };
    enum { N_STAB = 0xe0, N_EXT = 0x01, N_TYPE = 0x0e, N_SECT = 0xe };
    enum { N_SO = 0x64, N_FUN = 0x24, N_STSYM = 0x26 };
    if (size < 32 || rd32(f + 4) != 0x0100000c) {
        die("not an arm64 Mach-O file");
    }
    const uint32_t ncmds = rd32(f + 16);
    const uint32_t sizeofcmds = rd32(f + 20);
    if (sizeofcmds > size - 32) {
        die("damaged load commands");
    }
    uint64_t text = 0;
    size_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    for (size_t at = 32, i = 0; i < ncmds; i++) {
        if (at + 8 > 32 + (size_t) sizeofcmds) {
            die("damaged load commands");
        }
        const uint32_t cmd = rd32(f + at);
        const uint32_t cmdsize = rd32(f + at + 4);
        if (cmdsize < 8 || at + cmdsize > 32 + (size_t) sizeofcmds) {
            die("damaged load commands");
        }
        if (cmd == LC_SEGMENT_64 && cmdsize >= 72 &&
            strncmp((const char*) f + at + 8, "__TEXT", 16) == 0) {
            text = rd64(f + at + 24);
        } else if (cmd == LC_SYMTAB && cmdsize >= 24) {
            symoff = rd32(f + at + 8);
            nsyms = rd32(f + at + 12);
            stroff = rd32(f + at + 16);
            strsize = rd32(f + at + 20);
        }
        at += cmdsize;
    }
    if (nsyms == 0 || symoff > size || nsyms > (size - symoff) / 16 || stroff > size ||
        strsize > size - stroff) {
        die("the executable has no symbol table");
    }
    const char* strs = (const char*) f + stroff;
    /* Where each function and variable the debug map knows came from */
    placed* where = malloc((nsyms + 1) * sizeof *where);
    size_t n_where = 0;
    if (where == NULL) {
        die("out of memory");
    }
    const char* file = "";
    for (size_t k = 0; k < nsyms; k++) {
        const uint8_t* s = f + symoff + k * 16;
        const uint32_t strx = rd32(s);
        const char* name = strx < strsize ? strs + strx : "";
        if (s[4] == N_SO) {
            /* The directory, then the file; an empty one closes the object. */
            if (name[0] != '\0' && name[strlen(name) - 1] != '/') {
                file = name;
            }
        } else if ((s[4] == N_FUN && name[0] != '\0') || s[4] == N_STSYM) {
            where[n_where++] = (placed) {rd64(s + 8), file};
        }
    }
    if (n_where == 0) {
        die("the executable has no debug map (it was linked without debug info, or stripped)");
    }
    qsort(where, n_where, sizeof *where, by_addr);
    for (size_t k = 0; k < nsyms; k++) {
        const uint8_t* s = f + symoff + k * 16;
        const uint32_t strx = rd32(s);
        if ((s[4] & N_STAB) != 0 || (s[4] & N_TYPE) != N_SECT || (s[4] & N_EXT) != 0 ||
            strx >= strsize || strs[strx] != '_') {
            continue;
        }
        const placed key = {rd64(s + 8), NULL};
        const placed* p = bsearch(&key, where, n_where, sizeof *where, by_addr);
        if (p != NULL) {
            add(p->file, strs + strx + 1, key.addr - text);
        }
    }
    free(where);
}

static void read_pe(const uint8_t* f, size_t size)
{
    if (size < 0x40) {
        die("not a PE file");
    }
    const size_t pe = rd32(f + 0x3c);
    if (pe + 24 > size || memcmp(f + pe, "PE\0\0", 4) != 0) {
        die("not a PE file");
    }
    const uint8_t* coff = f + pe + 4;
    const size_t n_sections = rd16(coff + 2);
    const size_t sym_at = rd32(coff + 8);
    const size_t n_syms = rd32(coff + 12);
    const size_t table = pe + 24 + rd16(coff + 16);
    if (sym_at == 0 || n_syms == 0) {
        die("the executable has no symbol table");
    }
    if (table + n_sections * 40 > size || sym_at + n_syms * 18 + 4 > size) {
        die("damaged headers");
    }
    const uint8_t* strtab = f + sym_at + n_syms * 18;
    const size_t strtab_size = rd32(strtab);
    if (strtab_size > size - (sym_at + n_syms * 18)) {
        die("damaged string table");
    }
    char file[260] = "";
    for (size_t k = 0; k < n_syms; k += 1 + f[sym_at + k * 18 + 17]) {
        const uint8_t* s = f + sym_at + k * 18;
        const int section = (int16_t) rd16(s + 12);
        const int class_ = s[16];
        const unsigned aux = s[17];
        if (class_ == 103) {
            if (aux > 0 && rd32(s + 18) == 0 && rd32(s + 22) < strtab_size) {
                snprintf(file, sizeof file, "%s", (const char*) strtab + rd32(s + 22));
            } else {
                const size_t len = aux * 18 < sizeof file - 1 ? aux * 18 : sizeof file - 1;
                memcpy(file, s + 18, len);
                file[len] = '\0';
            }
            continue;
        }
        if (section <= 0 || (size_t) section > n_sections || class_ != 3) {
            continue; /* a static: class 3 (C_STAT) */
        }
        char inline_name[9];
        const char* name;
        if (rd32(s) == 0) {
            name = rd32(s + 4) < strtab_size ? (const char*) strtab + rd32(s + 4) : "";
        } else {
            memcpy(inline_name, s, 8);
            inline_name[8] = '\0';
            name = inline_name;
        }
        if (name[0] == '.' || name[0] == '\0') {
            continue; /* section symbols and the compiler's labels */
        }
        /* A symbol's value is relative to its section, which is relative to the image. */
        const uint8_t* sec = f + table + (size_t) (section - 1) * 40;
        add(file, name, (uint64_t) rd32(sec + 12) + rd32(s + 8));
    }
}

static int by_key_then_address(const void* a, const void* b)
{
    const symbol* x = a;
    const symbol* y = b;
    /* The key is two strings: compare them as one. */
    const size_t x_len = strlen(x->key) + 1 + strlen(x->key + strlen(x->key) + 1);
    const size_t y_len = strlen(y->key) + 1 + strlen(y->key + strlen(y->key) + 1);
    const size_t n = x_len < y_len ? x_len : y_len;
    const int c = memcmp(x->key, y->key, n);
    if (c != 0) {
        return c;
    }
    if (x_len != y_len) {
        return x_len < y_len ? -1 : 1;
    }
    return x->addr < y->addr ? -1 : x->addr > y->addr;
}

static int same_key(const symbol* x, const char* file, const char* name)
{
    return strcmp(x->key, file) == 0 && strcmp(x->key + strlen(x->key) + 1, name) == 0;
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: tgg-statics <executable>\n");
        return 2;
    }
    FILE* fp = fopen(argv[1], "rb");
    if (fp == NULL) {
        die("can't open the executable");
    }
    fseek(fp, 0, SEEK_END);
    const long length = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t* f = malloc((size_t) length + 1);
    if (f == NULL || fread(f, 1, (size_t) length, fp) != (size_t) length) {
        die("can't read the executable");
    }
    fclose(fp);
    const size_t size = (size_t) length;

    if (size > 4 && memcmp(f, "\177ELF", 4) == 0) {
#ifdef TGG_HAVE_ELF
        read_elf(f, size);
#else
        die("this build of tgg-statics doesn't read ELF files");
#endif
    } else if (size > 4 && rd32(f) == 0xfeedfacf) {
        read_macho(f, size);
    } else {
        read_pe(f, size);
    }
    qsort(g_symbols, g_n_symbols, sizeof *g_symbols, by_key_then_address);

    /* The table: its magic appears once, in the table itself. */
    uint8_t* table = NULL;
    for (size_t at = 0; at + sizeof kMagic <= size; at++) {
        if (f[at] == (uint8_t) kMagic[0] && memcmp(f + at, kMagic, sizeof kMagic) == 0) {
            if (table != NULL) {
                die("the table appears twice");
            }
            table = f + at;
        }
    }
    if (table == NULL) {
        die("the executable has no tgg_statics table");
    }
    const uint8_t* end = f + size;
    uint8_t* p = table + sizeof kMagic;
    uint64_t count = 0;
    for (int b = 0; b < 8; b++) {
        count |= (uint64_t) p[b] << (8 * b);
    }
    p += 8;

    size_t filled = 0;
    size_t run_from = 0;
    const char* run_file = "";
    const char* run_name = "";
    size_t seen_in_run = 0;
    for (uint64_t i = 0; i < count; i++) {
        if (p + 9 >= end) {
            die("the table is damaged");
        }
        uint8_t* slot = p;
        const char* file = (const char*) p + 9;
        const char* name = memchr(file, '\0', (size_t) (end - (const uint8_t*) file));
        if (name == NULL) {
            die("the table is damaged");
        }
        name++;
        const char* after = memchr(name, '\0', (size_t) (end - (const uint8_t*) name));
        if (after == NULL) {
            die("the table is damaged");
        }
        p = (uint8_t*) after + 1;

        if (i == 0 || strcmp(file, run_file) != 0 || strcmp(name, run_name) != 0) {
            /* The first symbol with this key, by binary search. */
            size_t lo = 0;
            size_t hi = g_n_symbols;
            while (lo < hi) {
                const size_t mid = lo + (hi - lo) / 2;
                const symbol* s = &g_symbols[mid];
                const int c = strcmp(s->key, file) != 0 ? strcmp(s->key, file)
                                                        : strcmp(s->key + strlen(s->key) + 1, name);
                if (c < 0) {
                    lo = mid + 1;
                } else {
                    hi = mid;
                }
            }
            run_from = lo;
            run_file = file;
            run_name = name;
            seen_in_run = 0;
        }
        const size_t at = run_from + seen_in_run++;
        if (at < g_n_symbols && same_key(&g_symbols[at], file, name)) {
            for (int b = 0; b < 8; b++) {
                slot[b] = (uint8_t) (g_symbols[at].addr >> (8 * b));
            }
            filled++;
        }
    }
    fp = fopen(argv[1], "r+b");
    if (fp == NULL || fseek(fp, (long) (table - f), SEEK_SET) != 0 ||
        fwrite(table, 1, (size_t) (p - table), fp) != (size_t) (p - table) || fclose(fp) != 0) {
        die("can't write the executable");
    }
    printf("tgg-statics: %zu of %llu statics have an address\n", filled, (unsigned long long) count);
    return 0;
}
