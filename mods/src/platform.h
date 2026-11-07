/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * What the mod runtime's core needs from the operating system and the
 * processor. The core (loader.c, hooks.c, events.c, symtab.c) holds every rule:
 * records, checks, ordering, events, state, ids, logging. A backend answers
 * this interface for one platform, and there is one backend per directory
 * beside this file (linux/, windows/, macos/); arch/ holds what only the
 * processor decides.
 *
 *   file formats      read a library's records and the executable's static symbols
 *   loading           load a library, find where it loaded, find the module of an address
 *   memory            page size, memory in jump range of the game, page protection
 *   the executable    where it is, and the lists of records its built-in modules link in
 *   directories       list a folder
 *   the dispatcher    assembly per ABI: abi.h in the backend's directory declares the
 *                     register block, and the .S file implements tgg_dispatch and tgg_call
 */
#ifndef TGG_PLATFORM_H
#define TGG_PLATFORM_H

#include "internal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- File formats --------------------------------------------------------- */

/* The records of a library, read from its bytes without loading it: a copy of
 * the "tggdecls" section, and where that section loads, relative to the image's
 * base. A library without the section has none (*n == 0, no error). Returns NULL,
 * or why the file can't be a library for this platform. */
const char* tgg_plat_read_records(
    const uint8_t* file, size_t size, tgg_decl** records, int* n, uint64_t* addr);

/* ---- Loading --------------------------------------------------------------- */

/* The file name of a mod's library when its manifest names none: mod.so, mod.dll. */
const char* tgg_plat_library_name(void);

/* Loads a library. NULL with *error set on failure. */
void* tgg_plat_load(const char* path, const char** error);
void tgg_plat_unload(void* handle);
/* Where a loaded library's image starts: what its records' section address is
 * relative to. Returns false when it can't be found. */
bool tgg_plat_image_base(void* handle, uintptr_t* base);
/* The start of the image holding addr, or 0 when addr isn't in a loaded image. */
uintptr_t tgg_plat_module_of(const void* addr);

/* ---- The executable -------------------------------------------------------- */

/* The start of the executable's image. */
const void* tgg_plat_exe_base(void);
/* The built-in modules' records (tgg/builtin.h), linked into the executable. */
struct tgg_builtin;
int tgg_plat_builtins(const struct tgg_builtin** first);

/* ---- Memory ---------------------------------------------------------------- */

typedef enum { TGG_PROT_RX, TGG_PROT_RWX } tgg_prot;
size_t tgg_plat_page_size(void);
/* Zeroed read-write memory entirely within TGG_NEAR bytes of anchor (the reach of
 * the processor's jump from a pad), or NULL. */
void* tgg_plat_alloc_near(const void* anchor, size_t size);
/* Changes the protection of the pages from first for size bytes. Making them
 * executable also makes the processor see what was written to them. */
bool tgg_plat_protect(void* first, size_t size, tgg_prot prot);
/* Writes n bytes of code over the executable code at `at`, which other threads
 * may be running beside it, and makes the processor see them. */
bool tgg_plat_write_code(void* at, const void* bytes, size_t n);

/* ---- Directories ------------------------------------------------------------ */

/* The names in a folder, without "." and "..", unsorted, each malloc'd, in a
 * malloc'd array. Returns the count, or -1 when the folder can't be read. */
int tgg_plat_list_dir(const char* dir, char*** names);
bool tgg_plat_is_dir(const char* path);

/* ---- The dispatcher -------------------------------------------------------- */

/* The argument and return registers of one hooked call: tgg_regs, declared by
 * the backend's abi.h for its calling convention. */
#include "abi.h"

/* Entered from a hook stub with the hook in a scratch register (r11 on x86-64,
 * x17 on AArch64; the backend's assembly). */
TGG_HIDDEN void tgg_dispatch(void);
/* Calls fn with the argument registers and stack arguments in r, and stores
 * its return registers back into r. */
TGG_HIDDEN void tgg_call(const void* fn, tgg_regs* r);
/* The hooks' side of the dispatcher (hooks.c). */
TGG_HIDDEN void tgg_dispatch_c(tgg_hook* hook, tgg_regs* r);

/* ---- The processor ---------------------------------------------------------- */

/* arch/<processor>.c: how a game function's entry becomes a jump to a stub. */
#if defined(__x86_64__)
#define TGG_PAD_SIZE 5
#define TGG_STUB_SIZE 32
#define TGG_NEAR ((intptr_t) INT32_MAX)
#elif defined(__aarch64__)
#define TGG_PAD_SIZE 4
#define TGG_STUB_SIZE 32
#define TGG_NEAR ((intptr_t) 128 << 20)
#else
#error "The mod runtime has no dispatcher for this processor"
#endif
/* The first byte of the function's code that can be patched, after what a build
 * may put before the pad (endbr64, bti). */
uint8_t* tgg_arch_entry(uint8_t* fn);
/* Whether the entry pad the game is compiled with is at p. */
bool tgg_arch_has_pad(const uint8_t* p);
/* Whether a jump from the pad at `pad` reaches `stub`. */
bool tgg_arch_in_reach(const uint8_t* pad, const uint8_t* stub);
/* Writes a stub: with a hook, it loads the hook and goes to the dispatcher;
 * with none (replace only), it goes straight to `target`. */
void tgg_arch_write_stub(uint8_t* stub, tgg_hook* hook, const void* target);
/* Makes the pad a jump to the stub. */
bool tgg_arch_patch_pad(uint8_t* pad, const uint8_t* stub);

#endif
