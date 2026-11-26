---
title: The sandbox
label: The sandbox
description: Static capability scanning, removed stdlib APIs, per-frame budgets, and runtime fault handling for Luau scripts.
---

Luau scripts run in a deterministic, capability-checked sandbox inside tgg-melee so third-party scripts cannot crash the game, read arbitrary files on disk, or desync netplay.

## Static capability scan

Before executing any script, the loader parses every file in `scripts/` and records every `tgg.*` call, constant, event subscription, setting key, and handle method it references. It then grants only those capabilities and refuses anything invalid with the file and line number:

- **Direct `tgg` access only:** use `local tgg = require("@tgg")` and access members as `tgg.<name>`. Aliasing `tgg` to another variable or indexing it dynamically (`tgg[key]`) is refused.
- **Restricted `require`:** only `"@tgg"` and sibling modules (`"./helper"`) inside `scripts/` are allowed. Path traversal and external paths are refused.
- **Source text only:** compiled Luau bytecode is refused.
- **No globals:** `_G`, `getfenv`, and `setfenv` are absent, and assigning to undeclared globals is refused.
- **Phase checks:** calling `view.luau`-only APIs (such as `tgg.draw.*`, `tgg.data.*`, `tgg.input.*`, `tgg.snapshot.*`) from `sim.luau`, or `sim.luau`-only APIs (`tgg.random`, `tgg.change.*`, `tgg.post`) from `view.luau`, is refused at load.
- **Event-scoped write checks:** calling a mutating method from an event that forbids it (such as `fighter:set_percent` inside `fighter_damage`) is refused at load, or raises a runtime fault if reached through a helper function.
- **Declared settings only:** referencing `tgg.settings.<key>` for a key not declared in `manifest.json` is refused at load.
- **API version check:** using an API added in a newer port release is refused with the minimum version required.

## Removed stdlib APIs

Nondeterministic or host-accessing libraries are omitted from the sandbox:

- `os`, `io`, `debug`, `coroutine`, `collectgarbage`, `dofile`, `loadfile`, and `math.random` are absent.
- `math.*` in `sim.luau` uses musl's deterministic implementation so floating-point results match bit-for-bit across Windows, macOS, and Linux.
- `bit32`, `string`, `table`, `utf8`, `math`, `tonumber`, `tostring`, `type`, `typeof`, `pairs`, `ipairs`, `next`, `select`, `pcall`, `xpcall`, `error`, and `assert` are available.

## Budgets and limits

| Resource | Limit | Scope |
| --- | --- | --- |
| `sim.luau` execution | 5,000 interpreter safepoints (~0.25 ms, deterministic count) | per logic frame |
| `view.luau` execution | 2 ms wall clock | per event |
| Lua VM memory | 4 MB (`sim.luau`), 16 MB (`view.luau`) | per mod |
| Serialized `tgg.state` | 64 KB | per mod |
| `tgg.post` payload | 4 KB per post; 256 queued across 600 frames | per mod |
| `tgg.draw` shapes | `tgg.draw.MAX_SHAPES` (2,000) | per mod per frame |
| `tgg.image.asset` | 1024 px max side; 256 images / 64 MB shared | across all mods |
| `tgg.snapshot` | 32 live snapshots | per mod |
| `tgg.data` storage | 1 MB per file; 16 MB / 1,024 files total | per mod |

`tgg mod dev` logs your busiest-frame safepoint usage and warns if a frame exceeds 50% of the budget.

## Runtime faults

If `sim.luau` throws an unhandled error, writes an invalid field in `tgg.change`, attempts to mutate a frozen constant table, or exceeds its safepoint or memory budget:

- The runtime logs the error with stack trace and disables the mod for the rest of the current match.
- Because the disabled flag lives in rolled-back state, every peer in a netplay match disables the mod on the exact same frame instead of desyncing.
- On a shared online screen, a fault or state-hash mismatch exits cleanly to the main menu.

If `view.luau` faults, the error is logged (and shown on screen under `tgg mod dev`) without disturbing the match simulation.

## Checking scripts offline

Use the SDK's `tgg-script` tool (or `tgg mod build`) to run the same static checks and budget tests without launching the game:

```sh
tgg-script check .
tgg-script run .
tgg-script pack .
```

See [Testing](../ship/testing.md) for details on each subcommand and live profiling flags.

## Related

- [State and rollback](state.md): why top-level locals are frozen in `sim.luau`.
- [Netplay classes](netplay-classes.md): how the static scan assigns `gameplay` and `display`.
- [Debugging](../ship/debugging.md): reading refusal messages and fault logs.
