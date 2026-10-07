/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Windows backend: what the runtime reads from PE files. A mod's records come
 * out of its library's "tggdecls" section before the library is loaded.
 */
#include "platform.h"

#include <stdlib.h>
#include <string.h>
#include <windows.h>

static uint16_t rd16(const uint8_t* p)
{
    return (uint16_t) (p[0] | p[1] << 8);
}

static uint32_t rd32(const uint8_t* p)
{
    return (uint32_t) p[0] | (uint32_t) p[1] << 8 | (uint32_t) p[2] << 16 | (uint32_t) p[3] << 24;
}

#define PE_MACHINE_AMD64 0x8664
#define PE_DLL 0x2000
#define PE_OPTIONAL_MAGIC_64 0x20b
#define PE_SECTION_SIZE 40

const char* tgg_plat_read_records(
    const uint8_t* lib, size_t size, tgg_decl** records, int* n, uint64_t* addr)
{
    *n = 0;
    if (size < 0x40 || lib[0] != 'M' || lib[1] != 'Z') {
        return "its library is not a PE file";
    }
    const size_t pe = rd32(lib + 0x3c);
    if (pe > size || size - pe < 24 + 2 || memcmp(lib + pe, "PE\0\0", 4) != 0) {
        return "its library is not a PE file";
    }
    const uint8_t* coff = lib + pe + 4;
    const size_t n_sections = rd16(coff + 2);
    const size_t optional = rd16(coff + 16);
    const size_t optional_at = pe + 24;
    if (rd16(coff) != PE_MACHINE_AMD64 || !(rd16(coff + 18) & PE_DLL) ||
        optional < 2 || optional_at + optional > size ||
        rd16(lib + optional_at) != PE_OPTIONAL_MAGIC_64) {
        return "its library is not an x86-64 DLL";
    }
    const size_t table = optional_at + optional;
    if (table > size || (size - table) / PE_SECTION_SIZE < n_sections) {
        return "its library's section headers are damaged";
    }
    for (size_t i = 0; i < n_sections; i++) {
        const uint8_t* s = lib + table + i * PE_SECTION_SIZE;
        if (strncmp((const char*) s, "tggdecls", 8) != 0) {
            continue;
        }
        /* The section is padded to the file alignment on disk; its real size is
         * the virtual size. */
        const size_t virtual_size = rd32(s + 8);
        const size_t raw_size = rd32(s + 16);
        const size_t raw_at = rd32(s + 20);
        const size_t have = virtual_size < raw_size ? virtual_size : raw_size;
        if (have != virtual_size || raw_at > size || have > size - raw_at ||
            have % sizeof(tgg_decl) != 0) {
            return "its library's records are damaged";
        }
        *records = malloc(have > 0 ? have : 1);
        if (*records == NULL) {
            abort();
        }
        memcpy(*records, lib + raw_at, have);
        *n = (int) (have / sizeof(tgg_decl));
        *addr = rd32(s + 12);
        return NULL;
    }
    return NULL;
}
