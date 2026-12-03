/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Mod handoff actions (MEP-3): register capability-gated local control actions
 * under this mod's host-enforced namespace (`x.mod.<mod_id>.<action>`).
 *
 *     static int on_reset(const char* action, const char* action_json,
 *                         char* reason, int reason_cap, void* user)
 *     {
 *         (void) action; (void) action_json; (void) user;
 *         if (!can_reset()) {
 *             snprintf(reason, (size_t) reason_cap, "not ready");
 *             return -1;
 *         }
 *         do_reset();
 *         return 0;
 *     }
 *
 *     static void init(void) { tgg_handoff_register("reset", on_reset, NULL); }
 *     TGG_INIT(init);
 *
 * Registered capabilities are advertised in the MEP-3 hello handshake and
 * dispatched on the main thread outside the simulation step. A mod can never
 * intercept core host actions or another mod's namespace.
 */
#ifndef TGG_HANDOFF_H
#define TGG_HANDOFF_H

#include "tgg/mod.h"

#ifdef __cplusplus
extern "C" {
#endif

#if TGG_API_TARGET_MINOR >= 2

/**
 * Callback invoked on the main thread (outside the simulation step) when an
 * authenticated MEP-3 controller sends a custom command targeting
 * `x.mod.<mod_id>.<action>`.
 *
 * `action` is the short action name registered by this mod (without the
 * `x.mod.<mod_id>.` prefix). `action_json` is the compact JSON representation
 * of the command's `action` object.
 *
 * Return 0 to acknowledge with OK. Return non-zero to acknowledge with
 * REJECTED; if `reason` is non-NULL and `reason_cap > 0`, the callback may
 * write a NUL-terminated UTF-8 explanation into `reason`.
 */
typedef int (*tgg_handoff_fn)(const char* action, const char* action_json, char* reason, int reason_cap, void* user);

/**
 * Registers a capability-gated MEP-3 handoff action under this mod's namespace
 * (`x.mod.<mod_id>.<action>`).
 *
 * Call during `TGG_INIT` so the capability is advertised in the MEP-3 `hello`
 * handshake. Passing `fn == NULL` unregisters a previously registered action
 * for this mod. `action` must be non-empty, consist of ASCII `[A-Za-z0-9._-]`
 * segments without leading/trailing dots or "..", and the full namespaced
 * capability must be at most 128 bytes. Returns 0 on success, or -1 on invalid
 * arguments or handler limit reached.
 */
#define tgg_handoff_register(action, fn, user) tgg_handoff_register_(&tgg_self_, (action), (fn), (user))
int tgg_handoff_register_(const void* self, const char* action, tgg_handoff_fn fn, void* user);

#endif

#ifdef __cplusplus
}
#endif

#endif
