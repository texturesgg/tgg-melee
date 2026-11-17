/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Events: the subscriber lists TGG_ON records fill, in load order, and the
 * functions the port runs them with (tgg_run_<event>, tgg/internal/emit.h).
 */
#include "internal.h"
#include "tgg/internal/emit.h"

#include <stdlib.h>
#include <string.h>

enum {
#define TGG_EVENT_ID_(phase, name, params, args) TGG_EVENT_##name,
    TGG_ALL_EVENTS(TGG_EVENT_ID_)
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
    TGG_ALL_EVENTS(TGG_EVENT_INFO_)
#undef TGG_EVENT_INFO_
};

static struct {
    const void** fns;
    int* mods; /* per subscriber: the loader's index of its mod */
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

void tgg_event_subscribe(int id, const void* fn, int mod)
{
    const size_t n = (size_t) g_subscribers[id].n + 1;
    const void** grown = realloc(g_subscribers[id].fns, n * sizeof *grown);
    int* grown_mods = realloc(g_subscribers[id].mods, n * sizeof *grown_mods);
    if (grown == NULL || grown_mods == NULL) {
        abort();
    }
    grown[n - 1] = fn;
    grown_mods[n - 1] = mod;
    g_subscribers[id].n++;
    g_subscribers[id].fns = grown;
    g_subscribers[id].mods = grown_mods;
}

const tgg_state_decl* tgg_events_state(void)
{
    return &k_in_match;
}

int tgg_in_match(void)
{
    return g_in_match;
}

/* How many matches have started. One can start without a frame between (a
 * tied match's sudden death enters straight from the match), so a match
 * ending and another starting can't be told from tgg_in_match alone. */
static unsigned g_matches;

unsigned host_match_number(void)
{
    return g_matches;
}

/* The event whose subscribers are running, or NULL (tgg_event_running) */
static const char* g_running;
/* The mod whose subscriber is running, or -1 */
static int g_running_mod = -1;

const char* tgg_event_running(void)
{
    return g_running;
}

int tgg_event_mod(void)
{
    return g_running_mod;
}

/* match_start and match_end also keep tgg_in_match, subscribers or not:
 * subscribers of both see it nonzero. */
#define TGG_EMIT_DEF_(phase, name, params, args)                               \
    void tgg_run_##name params                                                 \
    {                                                                          \
        const int id = TGG_EVENT_##name;                                       \
        if (id == TGG_EVENT_match_start) {                                     \
            g_in_match = 1;                                                    \
            g_matches++;                                                       \
        }                                                                      \
        if (g_subscribers[id].n != 0 && !(k_events[id].present && tgg_resim())) { \
            const char* outer = g_running;                                     \
            const int outer_mod = g_running_mod;                               \
            g_running = #name;                                                 \
            for (int i = 0; i < g_subscribers[id].n; i++) {                    \
                if (!tgg_mod_skipped(g_subscribers[id].mods[i])) {             \
                    g_running_mod = g_subscribers[id].mods[i];                 \
                    ((tgg_event_##name##_fn*) g_subscribers[id].fns[i]) args;  \
                }                                                              \
            }                                                                  \
            g_running = outer;                                                 \
            g_running_mod = outer_mod;                                         \
        }                                                                      \
        if (id == TGG_EVENT_match_end) {                                       \
            g_in_match = 0;                                                    \
        }                                                                      \
    }
TGG_ALL_EVENTS(TGG_EMIT_DEF_)
