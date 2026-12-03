/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Verifies Mod API 1.2 headers expose 1.2 declarations when TGG_API_TARGET_MINOR=2. */
#define TGG_RUNTIME 1
#define TGG_API_TARGET_MINOR 2
#include "tgg/handoff.h"
#include "tgg/status.h"

#include <stddef.h>

#if !defined(tgg_status_set)
#error "tgg_status_set must be defined for TGG_API_TARGET_MINOR=2"
#endif
#if !defined(tgg_status_emit)
#error "tgg_status_emit must be defined for TGG_API_TARGET_MINOR=2"
#endif
#if !defined(tgg_handoff_register)
#error "tgg_handoff_register must be defined for TGG_API_TARGET_MINOR=2"
#endif

static int dummy_handoff(const char* action, const char* action_json,
                         char* reason, int reason_cap, void* user)
{
    (void) action;
    (void) action_json;
    (void) reason;
    (void) reason_cap;
    (void) user;
    return 0;
}

_Static_assert(
    __builtin_types_compatible_p(__typeof__(&tgg_status_set_),
                                 int (*)(const void*, const char*, const char*)),
    "tgg_status_set_ signature");
_Static_assert(
    __builtin_types_compatible_p(__typeof__(&tgg_status_emit_),
                                 int (*)(const void*, const char*, const char*)),
    "tgg_status_emit_ signature");
_Static_assert(
    __builtin_types_compatible_p(__typeof__(&tgg_handoff_register_),
                                 int (*)(const void*, const char*, tgg_handoff_fn, void*)),
    "tgg_handoff_register_ signature");
_Static_assert(
    __builtin_types_compatible_p(__typeof__(&dummy_handoff), tgg_handoff_fn),
    "tgg_handoff_fn signature");

extern int api_minor_1_ok(void);

int main(void)
{
    return api_minor_1_ok() == 1 ? 0 : 1;
}
