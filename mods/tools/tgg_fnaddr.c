/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * tgg-fnaddr: warns where a mod uses a game function as a value.
 *
 *   tgg-fnaddr <object>...
 *
 * A game function's address in a mod is the mod's own jump to it (tgg/internal/import.h),
 * so comparing it with a pointer the game stored is silently false. Every
 * reference to a game function in a mod's objects is a relocation against
 * tgg_fn_<name>. A call or jump is fine; anything else takes the address, and
 * gets one line on stderr:
 *
 *   warning: mod.c (in init): uses ftCo_Wait_Anim as a value; ... Use TGG_GAME_FN(ftCo_Wait_Anim)
 *
 * The rule (docs/package-format.md): a relocation against tgg_fn_<name> in a
 * section that is loaded is a call when it is a 32-bit PC-relative one (ELF
 * R_X86_64_PLT32, PC32, GOTPCREL, GOTPCRELX, REX_GOTPCRELX; COFF
 * IMAGE_REL_AMD64_REL32) in code, and the bytes before it are one of
 *   e8 / e9           call / jmp rel32
 *   0f 80..8f         jcc rel32
 *   ff 15 / ff 25     call / jmp *disp32(%rip), through a GOT entry
 * Every other relocation against such a symbol takes the address: a lea or mov
 * in code, an absolute relocation (ELF R_X86_64_64, 32, 32S; COFF ADDR64,
 * ADDR32, ADDR32NB) in code or data, and anything in a static initializer.
 * Relocations in sections that aren't loaded (debug info) don't count.
 *
 * The source file and function come from the symbol table (the object's file
 * symbol and the function or object symbol around the site), the section when
 * there is none. The tool exits 0 whatever it finds; the text is for people.
 * ELF and COFF x86-64 relocatable objects are read, with no library.
 *
 * Mach-O arm64 objects (macOS) follow the same rule with their own relocations,
 * against _tgg_fn_<name>: ARM64_RELOC_BRANCH26 is a call or jump (bl, b), and
 * every other one takes the address (an adrp's PAGE21 or GOT_LOAD_PAGE21, whose
 * PAGEOFF12 partner isn't counted again, or an UNSIGNED pointer in data).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PREFIX "tgg_fn_"

typedef struct {
    const unsigned char* data;
    size_t size;
    const char* path;
} File;

/* One decoded relocation site. */
typedef struct {
    const char* section; /* the section the site is in, for the fallback */
    const char* file;    /* source file, or NULL */
    const char* where;   /* function or object around the site, or NULL */
    char name[256];      /* the game function */
} Site;

/* The docs for this: the SDK's copy of this file has its release's version in place of "latest". */
#define TGG_DOCS_FNADDR "https://textures.gg/docs/mods/latest/native/hooks#a-game-functions-address"

static int warned;

static void report(const File* f, const Site* s)
{
    warned++;
    fprintf(stderr, "warning: ");
    if (s->file) {
        fprintf(stderr, "%s", s->file);
    } else {
        fprintf(stderr, "%s", f->path);
    }
    if (s->where) {
        fprintf(stderr, " (in %s)", s->where);
    } else {
        fprintf(stderr, " (section %s)", s->section);
    }
    fprintf(stderr,
        ": uses %s as a value; inside a mod that's a local trampoline, so comparing it "
        "with a pointer the game stored won't match. Use TGG_GAME_FN(%s) (calling it, or "
        "passing it to the game as a callback, is fine) (see %s)\n",
        s->name, s->name, TGG_DOCS_FNADDR);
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
    return (uint64_t) rd32(p) | (uint64_t) rd32(p + 4) << 32;
}

/* Whether the bytes before a 32-bit field at code[off] make it a call or jump
 * target. */
static int is_branch(const unsigned char* code, size_t size, size_t off)
{
    if (off > size || off < 1) {
        return 0;
    }
    if (code[off - 1] == 0xe8 || code[off - 1] == 0xe9) {
        return 1;
    }
    if (off >= 2) {
        if (code[off - 2] == 0x0f && (code[off - 1] & 0xf0) == 0x80) {
            return 1;
        }
        if (code[off - 2] == 0xff && (code[off - 1] == 0x15 || code[off - 1] == 0x25)) {
            return 1;
        }
    }
    return 0;
}

static int in_range(const File* f, uint64_t off, uint64_t len)
{
    return off <= f->size && len <= f->size - off;
}

/* ELF64 */

#define SHT_SYMTAB 2
#define SHT_RELA 4
#define SHT_NOBITS 8
#define SHF_ALLOC 2
#define SHF_EXECINSTR 4
#define STT_OBJECT 1
#define STT_FUNC 2
#define STT_FILE 4

typedef struct {
    uint32_t name, type, link, info;
    uint64_t flags, offset, size, entsize;
} Shdr;

static Shdr elf_shdr(const File* f, uint64_t shoff, unsigned i)
{
    const unsigned char* p = f->data + shoff + (uint64_t) i * 64;
    Shdr s;
    s.name = rd32(p);
    s.type = rd32(p + 4);
    s.flags = rd64(p + 8);
    s.offset = rd64(p + 24);
    s.size = rd64(p + 32);
    s.link = rd32(p + 40);
    s.info = rd32(p + 44);
    s.entsize = rd64(p + 56);
    return s;
}

static const char* elf_str(const File* f, const Shdr* strtab, uint32_t off)
{
    if (!in_range(f, strtab->offset, strtab->size) || off >= strtab->size) {
        return "?";
    }
    return (const char*) f->data + strtab->offset + off;
}

static void elf_object(const File* f)
{
    if (f->size < 64 || f->data[4] != 2 || f->data[5] != 1 || rd16(f->data + 18) != 62) {
        return; /* not ELF64 little-endian x86-64 */
    }
    uint64_t shoff = rd64(f->data + 40);
    unsigned shnum = rd16(f->data + 60), shstrndx = rd16(f->data + 62);
    if (shoff == 0 || !in_range(f, shoff, (uint64_t) shnum * 64) || shstrndx >= shnum) {
        return;
    }
    Shdr shstr = elf_shdr(f, shoff, shstrndx);
    for (unsigned i = 0; i < shnum; i++) {
        Shdr sec = elf_shdr(f, shoff, i);
        if (sec.type != SHT_RELA || sec.link >= shnum || sec.info >= shnum
            || !in_range(f, sec.offset, sec.size)) {
            continue;
        }
        Shdr symtab = elf_shdr(f, shoff, sec.link);
        Shdr target = elf_shdr(f, shoff, sec.info);
        if (symtab.type != SHT_SYMTAB || symtab.link >= shnum || !(target.flags & SHF_ALLOC)
            || !in_range(f, symtab.offset, symtab.size)) {
            continue;
        }
        Shdr strtab = elf_shdr(f, shoff, symtab.link);
        int code = (target.flags & SHF_EXECINSTR) != 0;
        uint64_t nsyms = symtab.size / 24;
        const char* tname = elf_str(f, &shstr, target.name);
        for (uint64_t r = 0; r + 24 <= sec.size; r += 24) {
            const unsigned char* rel = f->data + sec.offset + r;
            uint64_t offset = rd64(rel), info = rd64(rel + 8);
            uint32_t type = (uint32_t) info, symi = (uint32_t) (info >> 32);
            if (symi >= nsyms) {
                continue;
            }
            const unsigned char* sym = f->data + symtab.offset + (uint64_t) symi * 24;
            const char* name = elf_str(f, &strtab, rd32(sym));
            if (strncmp(name, PREFIX, sizeof PREFIX - 1) != 0) {
                continue;
            }
            /* PC32 2, PLT32 4, GOTPCREL 9, GOTPCRELX 41, REX_GOTPCRELX 42 */
            int pc = type == 2 || type == 4 || type == 9 || type == 41 || type == 42;
            if (pc && code && target.type != SHT_NOBITS
                && is_branch(f->data + target.offset, target.size, offset)) {
                continue;
            }
            Site s = {tname, NULL, NULL, ""};
            snprintf(s.name, sizeof s.name, "%s", name + sizeof PREFIX - 1);
            /* The source file is the object's file symbol; the place is the
             * function (code) or object (data) symbol covering the site. */
            for (uint64_t k = 0; k < nsyms; k++) {
                const unsigned char* q = f->data + symtab.offset + k * 24;
                unsigned stt = q[4] & 0xf, shndx = rd16(q + 6);
                if (stt == STT_FILE && !s.file) {
                    s.file = elf_str(f, &strtab, rd32(q));
                } else if ((stt == STT_FUNC || stt == STT_OBJECT) && shndx == sec.info
                    && rd64(q + 8) <= offset && offset < rd64(q + 8) + rd64(q + 16)) {
                    s.where = elf_str(f, &strtab, rd32(q));
                }
            }
            report(f, &s);
        }
    }
}

/* COFF (MinGW, x86-64) */

#define IMAGE_SCN_CNT_CODE 0x20
#define IMAGE_SCN_MEM_DISCARDABLE 0x02000000
#define IMAGE_SCN_MEM_EXECUTE 0x20000000

static void coff_name(const unsigned char* sym, const unsigned char* strtab, size_t strsize,
    char* out, size_t cap)
{
    if (rd32(sym) == 0) {
        uint32_t off = rd32(sym + 4);
        snprintf(out, cap, "%s", off < strsize ? (const char*) strtab + off : "?");
    } else {
        snprintf(out, cap, "%.8s", (const char*) sym);
    }
}

static void coff_object(const File* f)
{
    if (f->size < 20 || rd16(f->data) != 0x8664) {
        return;
    }
    unsigned nsec = rd16(f->data + 2);
    uint32_t symoff = rd32(f->data + 8), nsyms = rd32(f->data + 12);
    if (symoff == 0 || !in_range(f, symoff, (uint64_t) nsyms * 18)
        || !in_range(f, 20, (uint64_t) nsec * 40) || !in_range(f, symoff + (uint64_t) nsyms * 18, 4)) {
        return;
    }
    const unsigned char* syms = f->data + symoff;
    const unsigned char* strtab = syms + (size_t) nsyms * 18;
    size_t strsize = rd32(strtab);
    if (!in_range(f, symoff + (uint64_t) nsyms * 18, strsize)) {
        return;
    }
    /* The source file: the first .file record's auxiliary entry. */
    static char file[256];
    file[0] = 0;
    for (uint32_t k = 0; k < nsyms; k += 1 + syms[(size_t) k * 18 + 17]) {
        const unsigned char* q = syms + (size_t) k * 18;
        if (q[16] == 103 && q[17] > 0) {
            snprintf(file, sizeof file, "%.*s", 18 * q[17], (const char*) q + 18);
            break;
        }
    }
    for (unsigned i = 0; i < nsec; i++) {
        const unsigned char* sh = f->data + 20 + (size_t) i * 40;
        uint32_t flags = rd32(sh + 36), rawsize = rd32(sh + 16), rawptr = rd32(sh + 20);
        uint32_t relptr = rd32(sh + 24);
        unsigned nrel = rd16(sh + 32);
        if (flags & IMAGE_SCN_MEM_DISCARDABLE || nrel == 0 || !in_range(f, relptr, (uint64_t) nrel * 10)) {
            continue;
        }
        int code = (flags & (IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE)) != 0
            && in_range(f, rawptr, rawsize) && rawptr != 0;
        /* A long section name is "/offset" into the string table. */
        char tname[64];
        if (sh[0] == '/' && atoi((const char*) sh + 1) > 0 && (size_t) atoi((const char*) sh + 1) < strsize) {
            snprintf(tname, sizeof tname, "%s", (const char*) strtab + atoi((const char*) sh + 1));
        } else {
            snprintf(tname, sizeof tname, "%.8s", (const char*) sh);
        }
        /* The pointer constants MinGW keeps for external symbols
         * (.refptr.<name>) hold the address on behalf of the code that loads
         * them; that code's relocation, against .refptr.tgg_fn_<name>, is
         * what gets reported. */
        if (strncmp(tname, ".rdata$.refptr.", 15) == 0) {
            continue;
        }
        for (unsigned r = 0; r < nrel; r++) {
            const unsigned char* rel = f->data + relptr + (size_t) r * 10;
            uint32_t offset = rd32(rel), symi = rd32(rel + 4);
            unsigned type = rd16(rel + 8);
            if (symi >= nsyms) {
                continue;
            }
            char name[256];
            coff_name(syms + (size_t) symi * 18, strtab, strsize, name, sizeof name);
            const char* sname = name;
            int refptr = strncmp(name, ".refptr.", 8) == 0;
            if (refptr) {
                sname = name + 8;
            }
            if (strncmp(sname, PREFIX, sizeof PREFIX - 1) != 0) {
                continue;
            }
            /* IMAGE_REL_AMD64_REL32 is 4; REL32_1..5 (5..9) carry an immediate
             * after the field, so they are never a call. A load of a
             * pointer constant takes the address. */
            if (!refptr && type == 4 && code && is_branch(f->data + rawptr, rawsize, offset)) {
                continue;
            }
            Site s = {tname, file[0] ? file : NULL, NULL, ""};
            snprintf(s.name, sizeof s.name, "%s", sname + sizeof PREFIX - 1);
            /* The nearest symbol before the site in this section: a function
             * (type 0x20) in code, an object in data. */
            static char where[256];
            uint32_t best = 0;
            int found = 0;
            for (uint32_t k = 0; k < nsyms; k += 1 + syms[(size_t) k * 18 + 17]) {
                const unsigned char* q = syms + (size_t) k * 18;
                int isfunc = (rd16(q + 14) & 0xf0) == 0x20;
                if ((int16_t) rd16(q + 12) == (int) i + 1 && (q[16] == 2 || q[16] == 3)
                    && isfunc == code && rd32(q + 8) <= offset
                    && (!found || rd32(q + 8) >= best)) {
                    char n[256];
                    coff_name(q, strtab, strsize, n, sizeof n);
                    if (n[0] != '.') {
                        best = rd32(q + 8);
                        found = 1;
                        snprintf(where, sizeof where, "%s", n);
                    }
                }
            }
            if (found) {
                s.where = where;
            }
            report(f, &s);
        }
    }
}

/* Mach-O (macOS, arm64) */

#define S_ATTR_DEBUG 0x02000000u

static void macho_object(const File* f)
{
    if (f->size < 32 || rd32(f->data + 4) != 0x0100000c || rd32(f->data + 12) != 1) {
        return; /* not an arm64 relocatable object */
    }
    const uint32_t ncmds = rd32(f->data + 16);
    const uint32_t sizeofcmds = rd32(f->data + 20);
    if (!in_range(f, 32, sizeofcmds)) {
        return;
    }
    const unsigned char* seg = NULL;
    uint32_t nsects = 0;
    uint32_t symoff = 0, nsyms = 0, stroff = 0, strsize = 0;
    for (size_t at = 32, i = 0; i < ncmds && at + 8 <= 32 + (size_t) sizeofcmds; i++) {
        const uint32_t cmd = rd32(f->data + at), cmdsize = rd32(f->data + at + 4);
        if (cmdsize < 8 || at + cmdsize > 32 + (size_t) sizeofcmds) {
            return;
        }
        if (cmd == 0x19 && cmdsize >= 72 && (cmdsize - 72) / 80 >= rd32(f->data + at + 64)) {
            seg = f->data + at;
            nsects = rd32(f->data + at + 64);
        } else if (cmd == 0x2 && cmdsize >= 24) {
            symoff = rd32(f->data + at + 8);
            nsyms = rd32(f->data + at + 12);
            stroff = rd32(f->data + at + 16);
            strsize = rd32(f->data + at + 20);
        }
        at += cmdsize;
    }
    if (seg == NULL || !in_range(f, symoff, (uint64_t) nsyms * 16) || !in_range(f, stroff, strsize)) {
        return;
    }
    const unsigned char* syms = f->data + symoff;
    const char* strs = (const char*) f->data + stroff;
    for (uint32_t i = 0; i < nsects; i++) {
        const unsigned char* sh = seg + 72 + (size_t) i * 80;
        const uint64_t addr = rd64(sh + 32);
        const uint32_t reloff = rd32(sh + 56), nreloc = rd32(sh + 60), flags = rd32(sh + 64);
        if ((flags & S_ATTR_DEBUG) || nreloc == 0 || !in_range(f, reloff, (uint64_t) nreloc * 8)) {
            continue;
        }
        char tname[40];
        snprintf(tname, sizeof tname, "%.16s,%.16s", (const char*) sh + 16, (const char*) sh);
        for (uint32_t r = 0; r < nreloc; r++) {
            const unsigned char* rel = f->data + reloff + (size_t) r * 8;
            const uint32_t offset = rd32(rel), info = rd32(rel + 4);
            const uint32_t symi = info & 0xffffff;
            const int is_extern = (info >> 27) & 1;
            const unsigned type = info >> 28;
            /* BRANCH26 2: a call or jump; PAGEOFF12 4 and GOT_LOAD_PAGEOFF12 6
             * finish what a PAGE21 started; ADDEND 10 and SUBTRACTOR 1 qualify
             * the next one. */
            if (!is_extern || symi >= nsyms || type == 2 || type == 4 || type == 6 || type == 10 ||
                type == 1) {
                continue;
            }
            const uint32_t strx = rd32(syms + (size_t) symi * 16);
            const char* name = strx < strsize ? strs + strx : "";
            if (name[0] != '_' || strncmp(name + 1, PREFIX, sizeof PREFIX - 1) != 0) {
                continue;
            }
            Site s = {tname, NULL, NULL, ""};
            snprintf(s.name, sizeof s.name, "%s", name + 1 + sizeof PREFIX - 1);
            /* The nearest symbol at or before the site in this section */
            static char where[256];
            uint64_t best = 0;
            int found = 0;
            for (uint32_t k = 0; k < nsyms; k++) {
                const unsigned char* q = syms + (size_t) k * 16;
                const uint32_t qx = rd32(q);
                const uint64_t value = rd64(q + 8);
                if ((q[4] & 0xe0) == 0 && (q[4] & 0x0e) == 0x0e && q[5] == i + 1 &&
                    qx < strsize && strs[qx] == '_' && value <= addr + offset &&
                    (!found || value >= best)) {
                    best = value;
                    found = 1;
                    snprintf(where, sizeof where, "%s", strs + qx + 1);
                }
            }
            if (found) {
                s.where = where;
            }
            report(f, &s);
        }
    }
}

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; i++) {
        FILE* fp = fopen(argv[i], "rb");
        if (!fp) {
            fprintf(stderr, "tgg-fnaddr: can't read %s\n", argv[i]);
            return 1;
        }
        fseek(fp, 0, SEEK_END);
        long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        unsigned char* data = malloc(size > 0 ? (size_t) size : 1);
        if (!data || fread(data, 1, (size_t) size, fp) != (size_t) size) {
            fprintf(stderr, "tgg-fnaddr: can't read %s\n", argv[i]);
            fclose(fp);
            return 1;
        }
        fclose(fp);
        File f = {data, (size_t) size, argv[i]};
        if (f.size >= 4 && memcmp(data, "\177ELF", 4) == 0) {
            elf_object(&f);
        } else if (f.size >= 4 && rd32(data) == 0xfeedfacf) {
            macho_object(&f);
        } else {
            coff_object(&f);
        }
        free(data);
    }
    return 0;
}
