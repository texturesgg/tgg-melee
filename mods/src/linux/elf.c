/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Linux backend: what the runtime reads from ELF files. A mod's records come
 * out of its library's "tggdecls" section before the library is loaded, and the
 * executable's own symbol table (.symtab) gives the static functions and
 * variables, which the game's build leaves in it.
 */
#define _GNU_SOURCE
#include "platform.h"

#include <elf.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const char* tgg_plat_read_records(
    const uint8_t* lib, size_t size, tgg_decl** records, int* n, uint64_t* addr)
{
    Elf64_Ehdr eh;
    *n = 0;
    if (size < sizeof eh) {
        return "its library is not an ELF file";
    }
    memcpy(&eh, lib, sizeof eh);
    if (memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0) {
        return "its library is not an ELF file";
    }
    if (eh.e_ident[EI_CLASS] != ELFCLASS64 || eh.e_ident[EI_DATA] != ELFDATA2LSB ||
        eh.e_machine != EM_X86_64 || eh.e_type != ET_DYN) {
        return "its library is not an x86-64 shared library";
    }
    if (eh.e_shentsize != sizeof(Elf64_Shdr) || eh.e_shoff > size ||
        (size - eh.e_shoff) / sizeof(Elf64_Shdr) < eh.e_shnum || eh.e_shstrndx >= eh.e_shnum) {
        return "its library's section headers are damaged";
    }
    const Elf64_Shdr* sh = (const Elf64_Shdr*) (lib + eh.e_shoff);
    const Elf64_Shdr* names = &sh[eh.e_shstrndx];
    if (names->sh_offset > size || names->sh_size > size - names->sh_offset) {
        return "its library's section headers are damaged";
    }
    for (unsigned i = 0; i < eh.e_shnum; i++) {
        if (sh[i].sh_name >= names->sh_size ||
            strncmp((const char*) lib + names->sh_offset + sh[i].sh_name, "tggdecls",
                names->sh_size - sh[i].sh_name) != 0) {
            continue;
        }
        if (sh[i].sh_type == SHT_NOBITS || !(sh[i].sh_flags & SHF_ALLOC) ||
            sh[i].sh_offset > size || sh[i].sh_size > size - sh[i].sh_offset ||
            sh[i].sh_size % sizeof(tgg_decl) != 0) {
            return "its library's records are damaged";
        }
        *records = malloc(sh[i].sh_size > 0 ? sh[i].sh_size : 1);
        if (*records == NULL) {
            abort();
        }
        memcpy(*records, lib + sh[i].sh_offset, sh[i].sh_size);
        *n = (int) (sh[i].sh_size / sizeof(tgg_decl));
        *addr = sh[i].sh_addr;
        return NULL;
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

static const char* base_name(const char* path)
{
    const char* slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

/* The executable's static functions and variables, with the source file each
 * sits under in the table (the STT_FILE entry before it). */
const tgg_local_symbol* tgg_plat_exe_locals(size_t* count)
{
    tgg_local_symbol* out = NULL;
    size_t n_out = 0;
    Elf64_Sym* syms = NULL;
    char* names = NULL;
    Elf64_Shdr* sh = NULL;
    const int fd = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return NULL;
    }
    Elf64_Ehdr eh;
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
        const size_t n_syms = sh[i].sh_size / sizeof(Elf64_Sym);
        syms = malloc(sh[i].sh_size);
        names = malloc(strs->sh_size + 1);
        if (syms == NULL || names == NULL ||
            read_at(fd, syms, sh[i].sh_size, (off_t) sh[i].sh_offset) != 0 ||
            read_at(fd, names, strs->sh_size, (off_t) strs->sh_offset) != 0) {
            goto done;
        }
        names[strs->sh_size] = '\0';
        /* A position-independent executable's symbols are relative to its
         * load address; a fixed one's are absolute. */
        const uintptr_t bias = eh.e_type == ET_DYN ? (uintptr_t) tgg_plat_exe_base() : 0;
        out = malloc((n_syms + 1) * sizeof *out);
        if (out == NULL) {
            goto done;
        }
        const char* current = "";
        for (size_t k = 0; k < n_syms; k++) {
            const Elf64_Sym* s = &syms[k];
            const char* name = s->st_name < strs->sh_size ? names + s->st_name : "";
            const int type = ELF64_ST_TYPE(s->st_info);
            if (type == STT_FILE) {
                current = base_name(name);
            } else if (ELF64_ST_BIND(s->st_info) == STB_LOCAL && s->st_shndx != SHN_UNDEF &&
                       (type == STT_FUNC || type == STT_OBJECT)) {
                out[n_out++] = (tgg_local_symbol) {
                    current, name, (const void*) (s->st_value + bias), type == STT_FUNC};
            }
        }
        break;
    }
done:
    free(sh);
    free(syms);
    close(fd);
    if (out == NULL) {
        free(names);
        return NULL;
    }
    *count = n_out;
    return out; /* names stays: the entries point into it */
}
