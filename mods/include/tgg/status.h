/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mod status telemetry (MEP-2): publish read-only state topics and one-shot
 * events under this mod's host-enforced namespace (`x.mod.<mod_id>.*`).
 *
 *     tgg_status_set("combo", "{\"count\":4,\"percent\":62}");
 *     tgg_status_emit("pb", "{\"seconds\":12.4}");
 *     tgg_status_set("combo", NULL); // clear custom topic
 *
 * All calls are presentation-side and never write to the simulation. A mod can
 * only publish inside its own `x.mod.<mod_id>` namespace.
 */
#ifndef TGG_STATUS_H
#define TGG_STATUS_H

#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

#if TGG_API_TARGET_MINOR >= 2

/**
 * Sets or clears a custom MEP-2 state topic under this mod's namespace:
 * `x.mod.<mod_id>.<key>`, or `x.mod.<mod_id>` when `key` is NULL or empty.
 * `json_data` must be valid compact JSON; passing NULL or "" clears the topic.
 *
 * `key` segments may contain ASCII letters, digits, '.', '-', and '_' (no
 * leading/trailing dots or ".."), and the full namespaced topic must be at
 * most 128 bytes. Returns 0 on success (including when MEP-2 is disabled or
 * during rollback re-runs), or -1 on invalid arguments, invalid JSON, or
 * topic/size limits.
 */
#define tgg_status_set(key, json_data) tgg_status_set_(&tgg_self_, (key), (json_data))
int tgg_status_set_(const void* self, const char* key, const char* json_data);

/**
 * Broadcasts a one-shot custom MEP-2 event under this mod's namespace:
 * `x.mod.<mod_id>.<event>`. `event` must be non-empty and follow the same key
 * rules as `tgg_status_set`. Passing NULL or "" for `json_data` emits `{}`.
 *
 * Returns 0 on success (including when MEP-2 is disabled or during rollback
 * re-runs), or -1 on invalid arguments, invalid JSON, or size limits.
 */
#define tgg_status_emit(event, json_data) tgg_status_emit_(&tgg_self_, (event), (json_data))
int tgg_status_emit_(const void* self, const char* event, const char* json_data);

#endif

#ifdef __cplusplus
}
#endif

#endif
