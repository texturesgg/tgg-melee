---
title: "Handoff"
label: "handoff"
description: "Register capability-gated MEP-3 local handoff actions under your mod's namespace."
---

Capability-gated MEP-3 local handoff actions registered under the mod's host-enforced namespace (`x.mod.<mod_id>.<action>`), dispatched on the main thread outside the simulation.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.handoff.on`](#on) | `view.luau` | Registers a capability-gated MEP-3 handoff handler for `x.mod.<mod_id>.<action>`, or unregisters it when `callback` is nil. Call at the... |

## Functions

### on

```luau
tgg.handoff.on(action: string, callback: ((payload: { [string]: any }) -> (boolean?, string?))?): boolean
```

`view.luau` · since `1.2`

Registers a capability-gated MEP-3 handoff handler for `x.mod.<mod_id>.<action>`, or unregisters it when `callback` is nil. Call at the top level of `view.luau` or in `tgg.on.init` so the capability is advertised in the MEP-3 handshake. Returning `true` or `nil` acknowledges OK; returning `false, reason` or raising an error acknowledges REJECTED with that reason.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_handoff_register_

```c
int tgg_handoff_register_(const void* self, const char* action, tgg_handoff_fn fn, void* user);
```

`write` · `present` · since `1.2` · header [`tgg/handoff.h`](../../mods/include/tgg/handoff.h)

Called via the `tgg_handoff_register(action, fn, user)` macro. Registers a capability-gated MEP-3 handoff handler for `x.mod.<mod_id>.<action>` (or unregisters it when `fn` is NULL). Call during `TGG_INIT` so the capability is advertised in the MEP-3 handshake. Returns 0 on success, or -1 on invalid arguments or handler limit reached.
