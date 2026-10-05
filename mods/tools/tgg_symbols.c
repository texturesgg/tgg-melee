/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-symbols: the game's symbols, from the archive of its objects.
 *
 *   tgg-symbols <game.a> --symbols <symbols.txt> --exports <exports.list>
 *               [--exclude <lib.so>]... [--export <name>]...
 *
 * symbols.txt goes in the SDK: every function and variable of the game a
 * mod can name, statics as "file.c:name", and the mod runtime's functions
 * (each --export name), so a mod's build can check the names it hooks and
 * the symbols it links against. exports.list is the linker's dynamic list for the executable: the
 * game's global functions and variables, which mods link against, and each
 * --export name. Names a library given with --exclude defines (libc and
 * libm) stay unexported, so libraries the game loads keep calling their
 * own.
 */
#include <elf.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char* name; /* "name" or "file.c:name" */
    bool func;
    bool global;
    bool copied;
} sym;

static sym* g_syms;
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

static int by_name(const void* a, const void* b)
{
    return strcmp(((const sym*) a)->name, ((const sym*) b)->name);
}

int main(int argc, char** argv)
{
    const char* archive = NULL;
    const char* symbols = NULL;
    const char* exports = NULL;
    char** extra = NULL;
    size_t n_extra = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--symbols") == 0 && i + 1 < argc) {
            symbols = argv[++i];
        } else if (strcmp(argv[i], "--exports") == 0 && i + 1 < argc) {
            exports = argv[++i];
        } else if (strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
            read_excluded(argv[++i]);
        } else if (strcmp(argv[i], "--export") == 0 && i + 1 < argc) {
            extra = xrealloc(extra, (n_extra + 1) * sizeof *extra);
            extra[n_extra++] = argv[++i];
        } else if (archive == NULL && argv[i][0] != '-') {
            archive = argv[i];
        } else {
            fprintf(stderr, "usage: tgg-symbols <game.a> --symbols <out> --exports <out> "
                            "[--exclude <lib.so>]... [--export <name>]...\n");
            return 2;
        }
    }
    if (archive == NULL || symbols == NULL || exports == NULL) {
        fprintf(stderr, "tgg-symbols: an archive, --symbols and --exports are required\n");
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
        "# mods call and can't hook.\n");
    for (size_t i = 0; i < g_n_syms; i++) {
        const sym* s = &g_syms[i];
        if (i > 0 && strcmp(s->name, g_syms[i - 1].name) == 0) {
            continue;
        }
        const bool local = s->global && bsearch(&s->name, g_excluded, g_n_excluded,
                                             sizeof *g_excluded, by_string) != NULL;
        fprintf(f, "%s %s%s%s\n", s->func ? "func" : "data", s->name, s->copied ? " copied" : "",
            local ? " local" : "");
    }
    qsort(extra, n_extra, sizeof *extra, by_string);
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "func %s runtime\n", extra[i]);
    }
    fclose(f);

    f = fopen(exports, "w");
    if (f == NULL) {
        fprintf(stderr, "tgg-symbols: can't write %s\n", exports);
        return 1;
    }
    fprintf(f, "{\n");
    for (size_t i = 0; i < n_extra; i++) {
        fprintf(f, "  %s;\n", extra[i]);
    }
    for (size_t i = 0; i < g_n_syms; i++) {
        const sym* s = &g_syms[i];
        if (!s->global || (i > 0 && strcmp(s->name, g_syms[i - 1].name) == 0) ||
            bsearch(&s->name, g_excluded, g_n_excluded, sizeof *g_excluded, by_string) != NULL) {
            continue;
        }
        fprintf(f, "  %s;\n", s->name);
    }
    fprintf(f, "};\n");
    fclose(f);
    return 0;
}
