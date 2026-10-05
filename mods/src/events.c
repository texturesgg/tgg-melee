/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Events: the subscriber lists TGG_ON records fill, in load order, and the
 * emitters the port calls at each event's point (tgg/emit.h).
 */
#include "internal.h"
#include "tgg/emit.h"

#include <stdlib.h>
#include <string.h>

enum {
#define TGG_EVENT_ID_(phase, name, params, args) TGG_EVENT_##name,
    TGG_EVENT_LIST(TGG_EVENT_ID_)
#undef TGG_EVENT_ID_
    TGG_EVENT_COUNT
};

static const struct {
    const char* name;
    int present;
    const char* params;
} k_events[TGG_EVENT_COUNT] = {
#define TGG_EVENT_INFO_(phase, name, params, args) {#name, TGG_PHASE_##phase, #params},
#define TGG_PHASE_SIM 0
#define TGG_PHASE_PRESENT 1
    TGG_EVENT_LIST(TGG_EVENT_INFO_)
#undef TGG_EVENT_INFO_
};

static struct {
    const void** fns;
    int n;
} g_subscribers[TGG_EVENT_COUNT];

static int g_in_match;
static const tgg_state_decl k_in_match = {
    TGG_DECL_MAGIC, TGG_KIND_STATE, "in_match", sizeof g_in_match, &g_in_match};

int tgg_event_id(const char* name)
{
    for (int i = 0; i < TGG_EVENT_COUNT; i++) {
        if (strcmp(k_events[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

void tgg_event_subscribe(int id, const void* fn)
{
    const void** grown =
        realloc(g_subscribers[id].fns, (size_t) (g_subscribers[id].n + 1) * sizeof *grown);
    if (grown == NULL) {
        abort();
    }
    grown[g_subscribers[id].n++] = fn;
    g_subscribers[id].fns = grown;
}

/* An event whose parameters include a tgg_* struct a subscriber may change. */
int tgg_event_adjusts(int id)
{
    const char* p = k_events[id].params;
    return strstr(p, "tgg_") != NULL && strstr(p, "const tgg_") == NULL;
}

const tgg_state_decl* tgg_events_state(void)
{
    return &k_in_match;
}

int tgg_in_match(void)
{
    return g_in_match;
}

/* match_start and match_end also keep tgg_in_match, subscribers or not:
 * subscribers of both see it nonzero. */
#define TGG_EMIT_DEF_(phase, name, params, args)                               \
    void tgg_emit_##name params                                                \
    {                                                                          \
        const int id = TGG_EVENT_##name;                                       \
        if (id == TGG_EVENT_match_start) {                                     \
            g_in_match = 1;                                                    \
        }                                                                      \
        if (g_subscribers[id].n != 0 && !(k_events[id].present && tgg_resim())) { \
            for (int i = 0; i < g_subscribers[id].n; i++) {                    \
                ((tgg_event_##name##_fn*) g_subscribers[id].fns[i]) args;      \
            }                                                                  \
        }                                                                      \
        if (id == TGG_EVENT_match_end) {                                       \
            g_in_match = 0;                                                    \
        }                                                                      \
    }
TGG_EVENT_LIST(TGG_EMIT_DEF_)
