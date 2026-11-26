---
title: Debugging C mods
label: Debugging C
description: Diagnose native C mod refusals, hook issues, trampoline warnings, and crashes under gdb.
---

For Luau script logs, headless test runs, input scripts, and running on NixOS, see [Debugging](../ship/debugging.md) and [Testing](../ship/testing.md). This page covers C-specific startup diagnostics, hook failures, and `gdb`.

## Startup log for native mods

At startup, the loader reports every native library, its netplay classification, and every hooked function:

```text
mods: loading from /home/you/.local/share/tgg-melee/mods
mods: my-mod: refused, conflicts with tgg.ucf: both replace ftCo_80099794 (see https://textures.gg/docs/mods/latest/native/hooks#before-after-replace)
mods: me.lcancel-trainer 0.2.0 (counted: code)
mods: tgg.ucf 0.84.0 (counted: code)
mods: ftCo_8009980C: 0 before, 0 after, replaced by tgg.ucf
mods: ftCo_80099794: 0 before, 0 after, replaced by tgg.ucf
mods: ftCo_LandingAir_IASA: 0 before, 1 after
mods: 3 of 4 loaded, 0 files in use (0 with archives), 0 left out, 0.00 s
me.lcancel-trainer: online
mods: mod-set id cf45eac75ea15782, from me.lcancel-trainer, tgg.ucf and 0 counted files
```

After startup, every `tgg_log(fmt, ...)` line is prefixed with the mod id and suppressed during rollback re-runs.

## Native refusal messages

A refused mod's library never runs and its files are ignored. Every message ends with a docs URL for the specific failure:

| The log says | Fix |
| --- | --- |
| `built for game layout X, this game is Y; rebuild it` | Rebuild against the active port's SDK (`tgg mod build` / `tgg mod dev`, or `-DTGG_SDK=$(tgg sdk path)`). |
| `it uses experimental parts of tgg-melee API X, which changed in Y. Rebuild it` | Experimental APIs pin to one API minor ([Tiers](tiers.md#experimental-parts)). Rebuild against the current SDK. |
| `its library wasn't built against this game's SDK` | Build with `tgg_add_mod` from the SDK and include `tgg/mod.h` in at least one `.c` file. |
| `<path>/mod.so: undefined symbol: X` | The mod calls a symbol the game does not export (such as GameCube SDK `OSReport` or `VIGetRetraceCount`). `tgg mod build` catches this at build time. |
| `can't find X: it is not a symbol of the game` | Rebuild against the current SDK (`symbols.txt` changed). |
| `can't hook X: it is not a symbol of the game` | Check spelling in `_NAMED` or verify `X` is a `func` in `$(tgg sdk path)/symbols.txt`. |
| `can't hook X: it is static in more than one file; name it file.c:symbol` | Qualify the static symbol as `"file.c:X"`. |
| `can't hook X: it has no entry pad (it isn't game code, or isn't a function)` | Only game functions can be hooked ([Hooks](hooks.md#what-cant-be-hooked)). |
| `can't hook X: it has a copy the compiler made (...) that some callers use instead` | GCC cloned the static (`constprop`/`isra`/`part`); hook its callers instead. |
| `can't hook X with TGG_BEFORE: it returns a struct through a hidden pointer, ...` | Same for `TGG_AFTER` on `sret` functions. Use `TGG_REPLACE` instead ([Hooks](hooks.md#what-cant-be-hooked)). |
| `can't hook X: it has no out-of-line body: the compiler inlined all N of its call sites` | Hook its callers instead. |
| `conflicts with X: both replace F` | Only one mod may replace a given function. Disable one of the two mods. |
| `imports X without depending on Y` | Add `Y` to `depends` in `manifest.json`. |
| `subscribes to X, which isn't an event of this game` | Built against another SDK. Rebuild. |

## A hook that doesn't fire

- Verify the function appears in the startup hook summary. If it is missing, the mod was refused or the `.c` file was not compiled.
- Check the caller in `$(tgg sdk path)/game` to confirm the game actually reaches that function on your code path.
- Look for `warning, X has N call sites the compiler inlined` in the startup log (or `inlined` in `symbols.txt`). Hook the callers if you must intercept inlined calls.
- Disambiguate static functions with `"file.c:name"` instead of a plain `_NAMED` string.

## Function pointer comparisons (`TGG_GAME_FN`)

If a comparison against a callback stored in a game struct never matches, check the build output for a trampoline warning:

```text
warning: src/mod.c (in on_frame): uses ftCo_Wait_Anim as a value; inside a mod that's a local trampoline, so comparing it with a pointer the game stored won't match. Use TGG_GAME_FN(ftCo_Wait_Anim) (calling it, or passing it to the game as a callback, is fine)
```

Inside a mod, a game function's name evaluates to a local jump trampoline, so `fp->anim_cb == ftCo_Wait_Anim` is always false. Wrap the function name in `TGG_GAME_FN(ftCo_Wait_Anim)` whenever comparing or storing a game function pointer ([Hooks](hooks.md#a-game-functions-address)).

## Debugging with `gdb`

Install the game's debug info once, then launch under `gdb`:

```sh
tgg port install --debug
tgg mod dev --gdb
```

`tgg mod dev` compiles your mod with `-O0 -g`, so both your mod and the game have full source lines. Because the game `dlopen`s your mod after startup, turn on pending breakpoints before running:

```text
(gdb) set breakpoint pending on
(gdb) break on_damaged
(gdb) run
```

For standalone CMake builds or packaged debug builds, pass `-DTGG_MOD_DEBUG=ON` or `tgg mod build --debug`.

## Crashes

Native C mods run unsandboxed in the game's process; a segfault or assertion in your mod brings the game down. Run under `tgg mod dev --gdb` to catch the fault live, or inspect a core dump with `coredumpctl debug` on Linux.

## Related

- [Debugging](../ship/debugging.md): general logs, refused manifests/assets, and NixOS setup.
- [Testing](../ship/testing.md): headless runs, `TGG_BOOT_MATCH`, input scripts, and `TGG_SYNCTEST=1`.
- [Hooks](hooks.md): `TGG_BEFORE`, `TGG_AFTER`, `TGG_REPLACE`, and `TGG_GAME_FN`.
- [State and rollback](state-and-rollback.md): diagnosing `TGG_STATE` synctest mismatches.
