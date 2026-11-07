/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Linux backend: loading libraries, memory and directories.
 */
#define _GNU_SOURCE
#include "platform.h"
#include "tgg/builtin.h"

#include <dirent.h>
#include <dlfcn.h>
#include <link.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

const char* tgg_plat_library_name(void)
{
    return "mod.so";
}

void* tgg_plat_load(const char* path, const char** error)
{
    void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == NULL) {
        *error = dlerror();
    }
    return handle;
}

void tgg_plat_unload(void* handle)
{
    dlclose(handle);
}

bool tgg_plat_image_base(void* handle, uintptr_t* base)
{
    struct link_map* lm = NULL;
    if (dlinfo(handle, RTLD_DI_LINKMAP, &lm) != 0 || lm == NULL) {
        return false;
    }
    *base = (uintptr_t) lm->l_addr;
    return true;
}

uintptr_t tgg_plat_module_of(const void* addr)
{
    Dl_info info;
    return dladdr(addr, &info) != 0 ? (uintptr_t) info.dli_fbase : 0;
}

/* The game is the executable the runtime is linked into. */
const void* tgg_plat_exe_base(void)
{
    static const void* base;
    if (base == NULL) {
        base = (const void*) tgg_plat_module_of((const void*) &tgg_plat_exe_base);
    }
    return base;
}

/* The linker defines these for a section whose name is a C identifier. */
extern const tgg_builtin __start_tggbuiltins[] __attribute__((weak, visibility("hidden")));
extern const tgg_builtin __stop_tggbuiltins[] __attribute__((weak, visibility("hidden")));

int tgg_plat_builtins(const tgg_builtin** first)
{
    *first = __start_tggbuiltins;
    return __start_tggbuiltins != NULL ? (int) (__stop_tggbuiltins - __start_tggbuiltins) : 0;
}

size_t tgg_plat_page_size(void)
{
    return (size_t) sysconf(_SC_PAGESIZE);
}

static bool in_rel32(const uint8_t* from, const uint8_t* to)
{
    const intptr_t delta = (intptr_t) to - (intptr_t) from;
    return delta >= INT32_MIN && delta <= INT32_MAX;
}

void* tgg_plat_alloc_near(const void* anchor, size_t size)
{
    const uintptr_t step = (uintptr_t) 16 << 20;
    const uintptr_t page = tgg_plat_page_size();
    for (uintptr_t i = 1; i <= 120; i++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            uintptr_t hint = (uintptr_t) anchor + (uintptr_t) sign * i * step;
            hint &= ~(page - 1);
            void* p = mmap((void*) hint, size, PROT_READ | PROT_WRITE,
                MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (p == MAP_FAILED) {
                continue;
            }
            if (in_rel32(anchor, p) && in_rel32(anchor, (uint8_t*) p + size)) {
                return p;
            }
            munmap(p, size);
        }
    }
    return NULL;
}

bool tgg_plat_protect(void* first, size_t size, tgg_prot prot)
{
    return mprotect(first, size,
               prot == TGG_PROT_RWX ? PROT_READ | PROT_WRITE | PROT_EXEC : PROT_READ | PROT_EXEC) ==
           0;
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
    DIR* d = opendir(dir);
    if (d == NULL) {
        return -1;
    }
    char** list = NULL;
    int n = 0;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) {
            continue;
        }
        char** grown = realloc(list, (size_t) (n + 1) * sizeof *list);
        char* name = strdup(e->d_name);
        if (grown == NULL || name == NULL) {
            abort();
        }
        list = grown;
        list[n++] = name;
    }
    closedir(d);
    *names = list;
    return n;
}

bool tgg_plat_is_dir(const char* path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
