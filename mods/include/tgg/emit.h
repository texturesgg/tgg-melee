/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Emitting events, for the port's own code (the SDK doesn't ship this): one
 * tgg_emit_<event>(...) per event in tgg/events.h, which calls its
 * subscribers in load order. An event nobody subscribes to costs a check of
 * a count; PRESENT events don't run while frames are re-run.
 */
#ifndef TGG_EMIT_H
#define TGG_EMIT_H

/* The port's own code includes this, not mods: no records, no layout. */
#ifndef TGG_RUNTIME
#define TGG_RUNTIME 1
#endif
#include "tgg/events.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TGG_EMIT_DECL_(phase, name, params, args) void tgg_emit_##name params;
TGG_EVENT_LIST(TGG_EMIT_DECL_)
#undef TGG_EMIT_DECL_

#ifdef __cplusplus
}
#endif

#endif
