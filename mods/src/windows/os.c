/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Windows backend: loading libraries, memory and directories.
 */
#include "platform.h"
#include "tgg/builtin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

const char* tgg_plat_library_name(void)
{
    return "mod.dll";
}

void* tgg_plat_load(const char* path, const char** error)
{
    /* The loader's paths use '/', which the system takes as a relative path
     * here. */
    char fixed[MAX_PATH * 2];
    snprintf(fixed, sizeof fixed, "%s", path);
    for (char* c = fixed; *c != '\0'; c++) {
        if (*c == '/') {
            *c = '\\';
        }
    }
    HMODULE handle = LoadLibraryExA(fixed, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (handle == NULL) {
        static char message[512];
        const DWORD code = GetLastError();
        char text[384] = "";
        FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0,
            text, sizeof text - 1, NULL);
        for (char* c = text + strlen(text); c > text && (c[-1] == '\n' || c[-1] == '\r' || c[-1] == ' '); ) {
            *--c = '\0';
        }
        snprintf(message, sizeof message, "%s: %s (error %lu)", path, text, (unsigned long) code);
        *error = message;
    }
    return handle;
}

void tgg_plat_unload(void* handle)
{
    FreeLibrary((HMODULE) handle);
}

bool tgg_plat_image_base(void* handle, uintptr_t* base)
{
    *base = (uintptr_t) handle; /* a module handle is the image's address */
    return handle != NULL;
}

uintptr_t tgg_plat_module_of(const void* addr)
{
    HMODULE module = NULL;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (LPCSTR) addr, &module)) {
        return 0;
    }
    return (uintptr_t) module;
}

const void* tgg_plat_exe_base(void)
{
    return (const void*) GetModuleHandleA(NULL);
}

/* The linker sorts input sections named .tggb$<key> into one section, by key:
 * the markers bracket the descriptors, which go in .tggb$m (tgg/builtin.h). */
__attribute__((section(".tggb$a"), used, aligned(8))) static const tgg_builtin builtins_begin;
__attribute__((section(".tggb$z"), used, aligned(8))) static const tgg_builtin builtins_end;

int tgg_plat_builtins(const tgg_builtin** first)
{
    *first = &builtins_begin + 1;
    return (int) (&builtins_end - (&builtins_begin + 1));
}

size_t tgg_plat_page_size(void)
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwPageSize;
}

static bool in_rel32(const uint8_t* from, const uint8_t* to)
{
    const intptr_t delta = (intptr_t) to - (intptr_t) from;
    return delta >= INT32_MIN && delta <= INT32_MAX;
}

void* tgg_plat_alloc_near(const void* anchor, size_t size)
{
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const uintptr_t step = (uintptr_t) 16 << 20;
    const uintptr_t grain = info.dwAllocationGranularity;
    for (uintptr_t i = 1; i <= 120; i++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            uintptr_t hint = (uintptr_t) anchor + (uintptr_t) sign * i * step;
            hint &= ~(grain - 1);
            /* At a given address the call fails when the range is taken. */
            void* p = VirtualAlloc((void*) hint, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p == NULL) {
                continue;
            }
            if (in_rel32(anchor, p) && in_rel32(anchor, (uint8_t*) p + size)) {
                return p;
            }
            VirtualFree(p, 0, MEM_RELEASE);
        }
    }
    return NULL;
}

bool tgg_plat_protect(void* first, size_t size, tgg_prot prot)
{
    DWORD old;
    return VirtualProtect(first, size,
               prot == TGG_PROT_RWX ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ, &old) != 0;
}

bool tgg_plat_write_code(void* at, const void* bytes, size_t n)
{
    const size_t page = tgg_plat_page_size();
    uint8_t* first = (uint8_t*) ((uintptr_t) at & ~(page - 1));
    const size_t span = (size_t) ((uint8_t*) at + n - first);
    /* RWX, not RW: the runtime's own code may share the page. */
    if (!tgg_plat_protect(first, span, TGG_PROT_RWX)) {
        return false;
    }
    memcpy(at, bytes, n);
    __builtin___clear_cache((char*) at, (char*) at + n);
    if (!tgg_plat_protect(first, span, TGG_PROT_RX)) {
        tgg_mods_log("could not make %p read-only again", (void*) first);
    }
    return true;
}

int tgg_plat_list_dir(const char* dir, char*** names)
{
    char pattern[MAX_PATH * 2];
    snprintf(pattern, sizeof pattern, "%s\\*", dir);
    WIN32_FIND_DATAA data;
    HANDLE find = FindFirstFileA(pattern, &data);
    if (find == INVALID_HANDLE_VALUE) {
        return -1;
    }
    char** list = NULL;
    int n = 0;
    do {
        if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0) {
            continue;
        }
        char** grown = realloc(list, (size_t) (n + 1) * sizeof *list);
        char* name = _strdup(data.cFileName);
        if (grown == NULL || name == NULL) {
            abort();
        }
        list = grown;
        list[n++] = name;
    } while (FindNextFileA(find, &data));
    FindClose(find);
    *names = list;
    return n;
}

bool tgg_plat_is_dir(const char* path)
{
    const DWORD attributes = GetFileAttributesA(path);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
