---
title: Native C mods
label: Overview
description: When to write a native C mod instead of Luau, what to ask for in the curated API, and how the C documentation is organized.
---

Native C mods compile into a platform-specific shared library (`mod.so` on Linux and macOS, `mod.dll` on Windows) that loads directly into `tgg-melee`. They have full access to C libraries, the curated `tgg/*.h` headers, and optionally the decompiled Melee source itself.

> [!NOTE]
> Most mods should be [Luau scripts](../start/quickstart.md). Luau requires no compiler, hot reloads while the game runs, builds once for every platform, and runs inside a deterministic sandbox.

## When to go native

Write a native C mod only when your mod needs something Luau intentionally does not expose:

- **Hooking or replacing a game function** (`TGG_BEFORE`, `TGG_AFTER`, `TGG_REPLACE`) where no curated event exists yet.
- **Reading or writing Melee's internal C structs** (`Fighter`, `Stage`, `Item`, `StartMeleeData`) through the game-tier headers.
- **Networking (`tgg/net.h`)** such as UDP sockets, TCP connections, or TLS for a custom netplay or lobby service.
- **Host filesystem access (`tgg/files.h`)** outside your mod's sandboxed `mod-data/<id>/` folder (for example, scanning a Slippi replays folder or loading external skin files at startup).
- **Experimental host APIs** (`tgg/rollback.h`, `tgg/account.h`, `tgg/restart.h`) used to build netplay engines or replay browsers.

### Ask for it in the curated API first

If you are reaching for C only because a single fighter property, stage query, or match event is missing from Luau, [open an issue](https://github.com/texturesgg/texturesgg/issues/new) before writing a native mod. Adding a field or event to the curated API keeps your mod portable across platforms and port updates.

### Tradeoffs of native C mods

| Aspect | Luau script mod | Native C mod |
| --- | --- | --- |
| Platforms | One package runs on Linux, Windows, macOS | Built separately per platform (`mod.so` / `mod.dll`) |
| Port updates | Runs across API 1.x automatically | Stable tier runs across 1.x; game tier must rebuild per layout |
| Iteration speed | Hot reloads on save in `tgg mod dev` | Recompiles and restarts with `tgg mod dev --watch` |
| Safety | Sandboxed with per-frame budgets | Unsandboxed; a bug crashes the game |
| Netplay class | Computed statically (`gameplay` or `display`) | `gameplay` by default; `display` requires manual review |
| Review | Automated checks + source diff | Manual code review of C source and hooks |

## Where to go next

- **Start here:** [Getting started with C mods](quickstart.md) installs GCC, CMake, and the SDK, scaffolds a C mod with `tgg mod new --native`, and runs it.
- **Core C patterns:** [Writing C mods](writing.md) and [Curated API in C](api-in-c.md) cover `TGG_ON`, `TGG_STATE`, `TGG_SETTING_*`, screens, menus, drawing, and input in C.
- **Game internals:** [Tiers](tiers.md) explains stable vs game tier; [Hooks](hooks.md) covers `TGG_BEFORE`, `TGG_AFTER`, `TGG_REPLACE`, and `TGG_GAME_SYMBOL`.
- **Determinism and debugging:** [State and rollback](state-and-rollback.md) and [Debugging C mods](debugging.md) cover `TGG_STATE`, synctest, hook refusals, and `gdb`.
- **Host subsystems:** [Game control](game-control.md), [Files](files.md), [Networking](networking.md), [Account](account.md), [Rollback](rollback.md), [Replay restart](restart.md), and [Package format](package-format.md).
- **SDK headers:** browse the raw `tgg/*.h` headers in the reference sidebar or inspect `$(tgg sdk path)/include/tgg/`.
