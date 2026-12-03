---
title: "Status"
label: "status"
description: "Publish sandboxed MEP-2 status topics and events under your mod's namespace."
---

Read-only MEP-2 telemetry published under the mod's host-enforced namespace (`x.mod.<mod_id>.*`): custom state topics that replay to new observers and one-shot events.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.status.set`](#set) | `view.luau` | Sets or clears a custom MEP-2 state topic under this mod's namespace (`x.mod.<mod_id>.<key>`, or `x.mod.<mod_id>` when `key` is nil or... |
| [`tgg.status.emit`](#emit) | `view.luau` | Broadcasts a one-shot custom MEP-2 event under this mod's namespace (`x.mod.<mod_id>.<event>`). `value` is encoded as compact JSON... |

## Functions

### set

```luau
tgg.status.set(key: string?, value: any): boolean
```

`view.luau` · since `1.2`

Sets or clears a custom MEP-2 state topic under this mod's namespace (`x.mod.<mod_id>.<key>`, or `x.mod.<mod_id>` when `key` is nil or empty). `value` is encoded as compact JSON (tables, strings, finite numbers, booleans), or pass `nil` to clear the topic. Returns true on success.

### emit

```luau
tgg.status.emit(event: string, value: any?): boolean
```

`view.luau` · since `1.2`

Broadcasts a one-shot custom MEP-2 event under this mod's namespace (`x.mod.<mod_id>.<event>`). `value` is encoded as compact JSON, defaulting to `{}` when nil or omitted. Returns true on success.

## C only

These functions are part of the C API and are not exposed to Luau scripts. See [Getting started with C mods](../native/quickstart.md) and [Using the curated API in C](../native/writing.md).

### tgg_status_set_

```c
int tgg_status_set_(const void* self, const char* key, const char* json_data);
```

`write` · `present` · since `1.2` · header [`tgg/status.h`](../../mods/include/tgg/status.h)

Called via the `tgg_status_set(key, json_data)` macro. Sets or clears the custom MEP-2 state topic `x.mod.<mod_id>.<key>` (or `x.mod.<mod_id>` when `key` is NULL or empty). Pass NULL or `""` for `json_data` to clear the topic. Returns 0 on success, or -1 on invalid key, invalid JSON, or limit exceeded.

### tgg_status_emit_

```c
int tgg_status_emit_(const void* self, const char* event, const char* json_data);
```

`write` · `present` · since `1.2` · header [`tgg/status.h`](../../mods/include/tgg/status.h)

Called via the `tgg_status_emit(event, json_data)` macro. Broadcasts a one-shot custom MEP-2 event `x.mod.<mod_id>.<event>`. Passing NULL or `""` for `json_data` emits `{}`. Returns 0 on success, or -1 on invalid event name, invalid JSON, or size limit exceeded.
