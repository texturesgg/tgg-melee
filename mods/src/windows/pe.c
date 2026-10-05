/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Windows backend: what the runtime reads from PE files. A mod's records come
 * out of its library's "tggdecls" section before the library is loaded, and the
 * executable's own COFF symbol table, which MinGW leaves in the image, gives the
 * static functions and variables.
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

static const char* base_name(const char* path)
{
    const char* slash = strrchr(path, '/');
    const char* back = strrchr(path, '\\');
    if (back != NULL && (slash == NULL || back > slash)) {
        slash = back;
    }
    return slash != NULL ? slash + 1 : path;
}

/* The executable's static functions and variables, with the source file each
 * sits under in the table (the .file entry before it). */
const tgg_local_symbol* tgg_plat_exe_locals(size_t* count)
{
    char path[MAX_PATH];
    if (GetModuleFileNameA(NULL, path, sizeof path) == 0 || GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
        return NULL;
    }
    HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    uint8_t head[0x4000]; /* the headers: a few dozen sections at most */
    DWORD got = 0;
    tgg_local_symbol* out = NULL;
    size_t n_out = 0;
    uint8_t* syms = NULL;
    uint8_t* sections = NULL;
    char* strtab = NULL;
    if (!ReadFile(f, head, sizeof head, &got, NULL) || got < 0x40 || head[0] != 'M') {
        goto done;
    }
    const size_t pe = rd32(head + 0x3c);
    if (pe + 24 > got || memcmp(head + pe, "PE\0\0", 4) != 0) {
        goto done;
    }
    const uint8_t* coff = head + pe + 4;
    const size_t n_sections = rd16(coff + 2);
    const size_t sym_at = rd32(coff + 8);
    const size_t n_syms = rd32(coff + 12);
    const size_t optional = rd16(coff + 16);
    const size_t table = pe + 24 + optional;
    if (sym_at == 0 || n_syms == 0 || table + n_sections * PE_SECTION_SIZE > got) {
        goto done; /* stripped */
    }
    /* Section characteristics say which symbols are code. */
    sections = malloc(n_sections * PE_SECTION_SIZE);
    memcpy(sections, head + table, n_sections * PE_SECTION_SIZE);
    syms = malloc(n_syms * 18);
    LARGE_INTEGER at;
    at.QuadPart = (LONGLONG) sym_at;
    uint8_t size_buf[4];
    if (syms == NULL || !SetFilePointerEx(f, at, NULL, FILE_BEGIN)) {
        goto done;
    }
    size_t have = 0;
    while (have < n_syms * 18) {
        DWORD chunk = 0;
        const size_t want = n_syms * 18 - have;
        if (!ReadFile(f, syms + have, (DWORD) (want < (1u << 24) ? want : (1u << 24)), &chunk, NULL) ||
            chunk == 0) {
            goto done;
        }
        have += chunk;
    }
    if (!ReadFile(f, size_buf, 4, &got, NULL) || got != 4) {
        goto done;
    }
    const size_t strtab_size = rd32(size_buf);
    strtab = malloc(strtab_size + 1);
    if (strtab == NULL) {
        goto done;
    }
    memcpy(strtab, size_buf, 4);
    have = 4;
    while (have < strtab_size) {
        DWORD chunk = 0;
        if (!ReadFile(f, strtab + have, (DWORD) (strtab_size - have), &chunk, NULL) || chunk == 0) {
            goto done;
        }
        have += chunk;
    }
    strtab[strtab_size] = '\0';
    const uintptr_t base = (uintptr_t) tgg_plat_exe_base();
    /* Short names are inline and not terminated, so each gets a copy; they and
     * the file names are kept for the entries. */
    out = malloc((n_syms + 1) * sizeof *out);
    if (out == NULL) {
        goto done;
    }
    const char* current = "";
    for (size_t k = 0; k < n_syms; k += 1 + syms[k * 18 + 17]) {
        const uint8_t* s = syms + k * 18;
        const int section = (int16_t) rd16(s + 12);
        const int class_ = s[16];
        const unsigned aux = s[17];
        if (class_ == 103) {
            /* The source file: inline in the auxiliary record, or in the string table. */
            const char* file = "";
            if (aux > 0 && rd32(s + 18) == 0 && rd32(s + 22) < strtab_size) {
                file = strtab + rd32(s + 22);
            } else if (aux > 0) {
                char* copy = calloc(aux * 18 + 1, 1);
                if (copy == NULL) {
                    abort();
                }
                memcpy(copy, s + 18, aux * 18);
                file = copy;
            }
            current = base_name(file);
            continue;
        }
        if (section <= 0 || (size_t) section > n_sections || class_ != 3) {
            continue; /* a static: class 3 (C_STAT) */
        }
        const char* name;
        if (rd32(s) == 0) {
            name = rd32(s + 4) < strtab_size ? strtab + rd32(s + 4) : "";
        } else {
            char* copy = calloc(9, 1);
            if (copy == NULL) {
                abort();
            }
            memcpy(copy, s, 8);
            name = copy;
        }
        const uint8_t* sec = sections + (size_t) (section - 1) * PE_SECTION_SIZE;
        const uint32_t flags = rd32(sec + 36);
        if (name[0] == '.' || name[0] == '\0') {
            continue; /* section symbols and the compiler's labels */
        }
        /* A symbol's value is relative to its section, which is relative to the image. */
        out[n_out++] = (tgg_local_symbol) {current, name,
            (const void*) (base + rd32(sec + 12) + rd32(s + 8)), (flags & 0x20000020u) != 0};
    }
done:
    CloseHandle(f);
    free(syms);
    free(sections);
    if (out == NULL) {
        free(strtab);
        return NULL;
    }
    *count = n_out;
    return out; /* strtab and the copied names stay: the entries point into them */
}
