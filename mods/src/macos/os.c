/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * macOS backend: loading libraries, memory and directories.
 */
#include "platform.h"
#include "tgg/builtin.h"

#include <dirent.h>
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/dyld.h>
#include <mach/mach.h>
#include <mach/mach_vm.h>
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

/* The loaded image whose handle this is: the one dlopen hands back again for
 * its own path. */
bool tgg_plat_image_base(void* handle, uintptr_t* base)
{
    const uint32_t n = _dyld_image_count();
    for (uint32_t i = 0; i < n; i++) {
        const char* name = _dyld_get_image_name(i);
        void* h = name != NULL ? dlopen(name, RTLD_NOLOAD | RTLD_LAZY | RTLD_LOCAL) : NULL;
        if (h == NULL) {
            continue;
        }
        dlclose(h);
        if (h == handle) {
            *base = (uintptr_t) _dyld_get_image_header(i);
            return true;
        }
    }
    return false;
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

/* The linker defines these for any section a program names this way. */
extern const tgg_builtin tgg_builtins_start[] __asm__("section$start$__DATA$tggbuiltins");
extern const tgg_builtin tgg_builtins_stop[] __asm__("section$end$__DATA$tggbuiltins");

int tgg_plat_builtins(const tgg_builtin** first)
{
    *first = tgg_builtins_start;
    return (int) (tgg_builtins_stop - tgg_builtins_start);
}

size_t tgg_plat_page_size(void)
{
    return (size_t) sysconf(_SC_PAGESIZE);
}

static bool in_reach(const uint8_t* from, const uint8_t* to)
{
    const intptr_t delta = (intptr_t) to - (intptr_t) from;
    return delta > -TGG_NEAR && delta < TGG_NEAR;
}

/* Memory beside the executable: tried at steps out from anchor on both sides
 * until one is free and in reach. */
void* tgg_plat_alloc_near(const void* anchor, size_t size)
{
    const uintptr_t step = (uintptr_t) 1 << 20;
    const uintptr_t page = tgg_plat_page_size();
    for (uintptr_t i = 1; i * step < (uintptr_t) TGG_NEAR; i++) {
        for (int sign = -1; sign <= 1; sign += 2) {
            uintptr_t hint = (uintptr_t) anchor + (uintptr_t) sign * i * step;
            hint &= ~(page - 1);
            void* p = mmap((void*) hint, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON,
                -1, 0);
            if (p == MAP_FAILED) {
                continue;
            }
            if (in_reach(anchor, p) && in_reach(anchor, (uint8_t*) p + size)) {
                return p;
            }
            munmap(p, size);
        }
    }
    return NULL;
}

/* Memory is never writable and executable at once here: the stubs are written
 * while read-write and then made read-execute, and the game's code is changed
 * through a copy (tgg_plat_write_code). */
bool tgg_plat_protect(void* first, size_t size, tgg_prot prot)
{
    if (prot == TGG_PROT_RWX) {
        return mprotect(first, size, PROT_READ | PROT_WRITE) == 0;
    }
    if (mprotect(first, size, PROT_READ | PROT_EXEC) != 0) {
        return false;
    }
    sys_icache_invalidate(first, size);
    return true;
}

/* The executable's code pages can't be made writable (their maximum protection
 * is read-execute) and its signature covers them. Each page the bytes touch is
 * copied, changed, made read-execute, and mapped over the original in one step,
 * so a thread running there sees one page or the other. */
bool tgg_plat_write_code(void* at, const void* bytes, size_t n)
{
    const size_t page = tgg_plat_page_size();
    uint8_t* first = (uint8_t*) ((uintptr_t) at & ~(page - 1));
    const size_t span = ((size_t) ((uint8_t*) at + n - first) + page - 1) & ~(page - 1);
    uint8_t* copy = mmap(NULL, span, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (copy == MAP_FAILED) {
        return false;
    }
    memcpy(copy, first, span);
    memcpy(copy + ((uint8_t*) at - first), bytes, n);
    bool ok = mprotect(copy, span, PROT_READ | PROT_EXEC) == 0;
    if (ok) {
        mach_vm_address_t target = (mach_vm_address_t) first;
        vm_prot_t cur, max;
        ok = mach_vm_remap(mach_task_self(), &target, span, 0,
                 VM_FLAGS_FIXED | VM_FLAGS_OVERWRITE, mach_task_self(),
                 (mach_vm_address_t) copy, FALSE, &cur, &max, VM_INHERIT_COPY) == KERN_SUCCESS;
    }
    munmap(copy, span);
    if (ok) {
        sys_icache_invalidate(first, span);
    }
    return ok;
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
