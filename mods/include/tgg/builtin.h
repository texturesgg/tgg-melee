/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Modules built into the executable (mods/builtin/), for the port's own
 * code; the SDK doesn't ship this. A built-in module is a mod whose library
 * is the executable: it declares hooks, events, state and init with the same
 * records as any mod (tgg/mod.h, tgg/events.h), and the loader reads them,
 * checks them, orders them and loads them by the same path, before the mods
 * folder's mods.
 *
 * A module is one source file. It names the module before including the
 * headers:
 *
 *     #define TGG_BUILTIN_MODULE unlocks
 *     #include "tgg/builtin.h"
 *     ...
 *     TGG_BUILTIN("tgg.unlocks", "1.0.0", "TGG_UNLOCK_ALL");
 *
 * TGG_BUILTIN_MODULE is a C identifier and names the section the module's
 * records go in. A module is on unless its
 * environment variable is "0", "off", "no" or "false", and a module that is
 * off isn't loaded at all (a mod may then replace what it would have). Like
 * any mod with code, a module enters the mod-set id, which peers compare, by
 * its id and version.
 */
#ifndef TGG_BUILTIN_H
#define TGG_BUILTIN_H

#include "tgg/mod.h"

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One TGG_BUILTIN record: where a module's records are and what to call it. */
typedef struct tgg_builtin {
    const char* id;      /* "tgg.unlocks": the id a manifest would have */
    const char* version; /* "1.0.0": semantic version, part of the mod-set id */
    const char* env;     /* the variable that turns it off, or NULL */
    const tgg_decl* first;
    const tgg_decl* end;
    const char* self; /* the address tgg_log tells the module by */
} tgg_builtin;

#ifdef TGG_BUILTIN_MODULE
/* The address tgg_log tells the module by. */
static const char tgg_self_ = 0;

#ifdef _WIN32
/* No linker-defined start and stop symbols: a padding record (magic 0, which
 * readers skip) in .tggd$<module>$a and another in $z bracket the module's
 * records, which are in $m. The descriptors are in .tggb$m, bracketed by the
 * backend. */
#define TGG_BUILTIN_BEGIN_ TGG_CAT_(tgg_records_begin_, TGG_BUILTIN_MODULE)
#define TGG_BUILTIN_END_ TGG_CAT_(tgg_records_end_, TGG_BUILTIN_MODULE)
#define TGG_BUILTIN(id, version, env)                                          \
    __attribute__((used, section(".tggd$" TGG_STR_(TGG_BUILTIN_MODULE) "$a"), aligned(8))) \
        static const tgg_decl TGG_BUILTIN_BEGIN_;                              \
    __attribute__((used, section(".tggd$" TGG_STR_(TGG_BUILTIN_MODULE) "$z"), aligned(8))) \
        static const tgg_decl TGG_BUILTIN_END_;                                \
    __attribute__((used, section(".tggb$m"), aligned(8))) static const         \
        tgg_builtin TGG_CAT_(tgg_builtin_, TGG_BUILTIN_MODULE) = {             \
            (id), (version), (env), &TGG_BUILTIN_BEGIN_ + 1, &TGG_BUILTIN_END_, \
            &tgg_self_}
#elif defined(__APPLE__)
/* The linker defines the bounds of the module's section (tgg/mod.h) for these
 * names. */
#define TGG_BUILTIN(id, version, env)                                          \
    extern const tgg_decl TGG_CAT_(tgg_records_begin_, TGG_BUILTIN_MODULE)[]   \
        __asm__("section$start$__DATA$tggd_" TGG_STR_(TGG_BUILTIN_MODULE));    \
    extern const tgg_decl TGG_CAT_(tgg_records_end_, TGG_BUILTIN_MODULE)[]     \
        __asm__("section$end$__DATA$tggd_" TGG_STR_(TGG_BUILTIN_MODULE));      \
    __attribute__((used, section("__DATA,tggbuiltins"), aligned(8))) static const \
        tgg_builtin TGG_CAT_(tgg_builtin_, TGG_BUILTIN_MODULE) = {             \
            (id), (version), (env), TGG_CAT_(tgg_records_begin_, TGG_BUILTIN_MODULE), \
            TGG_CAT_(tgg_records_end_, TGG_BUILTIN_MODULE), &tgg_self_}
#else
#define TGG_BUILTIN_BEGIN_ TGG_CAT_(__start_tggdecls_, TGG_BUILTIN_MODULE)
#define TGG_BUILTIN_END_ TGG_CAT_(__stop_tggdecls_, TGG_BUILTIN_MODULE)

/* The module's one record. */
#define TGG_BUILTIN(id, version, env)                              \
    extern const tgg_decl TGG_BUILTIN_BEGIN_[] __attribute__((visibility("hidden"))); \
    extern const tgg_decl TGG_BUILTIN_END_[] __attribute__((visibility("hidden")));   \
    __attribute__((used, section("tggbuiltins"), aligned(8))) static const     \
        tgg_builtin TGG_CAT_(tgg_builtin_, TGG_BUILTIN_MODULE) = {             \
            (id), (version), (env), TGG_BUILTIN_BEGIN_, TGG_BUILTIN_END_,      \
            &tgg_self_}
#endif
#endif

#ifdef __cplusplus
}
#endif

#endif
