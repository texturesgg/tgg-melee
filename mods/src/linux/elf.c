/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Linux backend: what the runtime reads from ELF files. A mod's records come
 * out of its library's "tggdecls" section before the library is loaded.
 */
#define _GNU_SOURCE
#include "platform.h"

#include <elf.h>
#include <stdlib.h>
#include <string.h>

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
