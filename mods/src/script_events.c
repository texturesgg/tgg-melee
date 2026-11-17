/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * The event bridge for scripts: a function per event scripts can watch, which
 * the loader subscribes for each script mod with handlers for it. It hands
 * the event's arguments to the runtime (script.cpp), which calls that mod's
 * handlers. Made from curated.json (script_events.inc).
 */
#include "internal.h"
#include "script.h"
#include "tgg/internal/emit.h"

#include <string.h>

#define TGG_SCRIPT_ON(name, params, push, after)                               \
    static void script_on_##name params                                        \
    {                                                                          \
        if (tgg_script_event_begin(#name)) {                                   \
            push                                                               \
            if (tgg_script_event_end()) {                                      \
                after                                                          \
            }                                                                  \
        }                                                                      \
    }
#include "script_events.inc"
#undef TGG_SCRIPT_ON

static const struct {
    const char* name;
    const void* fn;
} k_bridge[] = {
#define TGG_SCRIPT_ON(name, params, push, after) {#name, (const void*) script_on_##name},
#include "script_events.inc"
#undef TGG_SCRIPT_ON
};

const void* tgg_script_event_fn(const char* event)
{
    for (size_t i = 0; i < sizeof k_bridge / sizeof k_bridge[0]; i++) {
        if (strcmp(k_bridge[i].name, event) == 0) {
            return k_bridge[i].fn;
        }
    }
    return NULL;
}
