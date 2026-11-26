---
title: "Snapshot"
label: "snapshot"
description: "Save and restore simulation snapshots offline for training tools and drills."
---

The whole simulation saved and loaded on demand, offline: save states, taking over from a replay, rewinding one.

## Summary

| Member | Side | Summary |
| --- | --- | --- |
| [`tgg.snapshot.save`](#save) | `view.luau` | Saves the simulation at the next boundary between logic frames (before the next one runs, or on the next displayed frame while paused)... |
| [`tgg.snapshot.load`](#load) | `view.luau` | Loads `s` at the next boundary between logic frames, as tgg.snapshot.save saves: the next logic frame runs from it, and the... |
| [`tgg.snapshot.free`](#free) | `view.luau` | Frees `s` (nil does nothing), including one not saved yet. |
| [`tgg.snapshot.bytes`](#bytes) | `view.luau` | The memory every live snapshot takes together, in bytes. |

## Types

### type Snapshot

```luau
type Snapshot = typeof(newproxy())
```

An opaque simulation snapshot handle returned by `tgg.snapshot.save`.

## Functions

### save

```luau
tgg.snapshot.save(): Snapshot?
```

`view.luau` · `read` · `present` · since `1.0` · C: `tgg_snapshot* tgg_snapshot_save(void)`

Saves the simulation at the next boundary between logic frames (before the next one runs, or on the next displayed frame while paused), from presentation code: `frame`, `advance`, a screen. Returns the snapshot, which holds the state from then on, or nil (and why in the log) outside a match or during a netplay session. Free it with tgg.snapshot.free.

### load

```luau
tgg.snapshot.load(s: Snapshot): number
```

`view.luau` · `write` · `present` · `changes a match` · since `1.0` · C: `int tgg_snapshot_load(const tgg_snapshot* s)`

Loads `s` at the next boundary between logic frames, as tgg.snapshot.save saves: the next logic frame runs from it, and the `snapshot_loaded` event comes. 0, or a tgg.snapshot.* reason it won't. A snapshot loads only into the match it was saved in. Loading one saved the same frame is fine: the save happens first.

### free

```luau
tgg.snapshot.free(s: Snapshot): ()
```

`view.luau` · `write` · `present` · since `1.0` · C: `void tgg_snapshot_free(tgg_snapshot* s)`

Frees `s` (nil does nothing), including one not saved yet.

### bytes

```luau
tgg.snapshot.bytes(): number
```

`view.luau` · `read` · `present` · since `1.0` · C: `size_t tgg_snapshot_bytes(void)`

The memory every live snapshot takes together, in bytes.
