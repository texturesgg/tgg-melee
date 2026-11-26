---
title: Debugging
label: Debugging
description: Read logs, fix hot-reload and load-time refusals, and run tgg-melee on NixOS.
---

## Reading logs

Everything the game and your scripts print goes to the terminal you launched `tgg mod dev` or `tgg port run` from. Save a copy to a file when investigating an issue:

```sh
tgg mod dev 2>&1 | tee game.log
```

At startup, the loader reports every mod it inspected, its netplay class, and the resulting mod-set id:

```text
mods: loading from /home/you/.local/share/tgg-melee/mods
mods: my-mod: gameplay (changes fighter_damage, sim.luau:4)
mods: my-hud: display
mods: 2 of 2 loaded, 0 files in use (0 with archives), 0 left out, 0.00 s
mods: mod-set id cf45eac75ea15782, from my-mod and 0 counted files
```

Call `tgg.log(text)` from `sim.luau` or `view.luau` to write lines prefixed with your mod id:

```luau title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.on.fighter_ko(function(fighter)
	tgg.log(`P{fighter.port + 1} KO'd at {math.floor(fighter.percent)}%`)
end)
```

`tgg.log` suppresses duplicate lines during rollback re-runs automatically, so each simulation event logs once.

## Hot-reload errors

Under `tgg mod dev`, saving a file in `scripts/` reloads it on the next frame:

- If a save fails to parse, fails a static check, or errors during top-level load, the error and line number appear on screen and in the terminal while the previous working version keeps running.
- Fix the error and save again to clear the banner.
- Adding a new file (`scripts/view.luau`), changing `manifest.json` (settings, class, content), or adding new `tgg.screen.add` / `tgg.menu.add` entries requires restarting `tgg mod dev`.

## Runtime faults

If `sim.luau` raises an unhandled error or exceeds its frame budget during a match, the game logs the fault and disables the mod until the match ends:

```text
my-mod: faulted in tick: sim.luau:12: attempt to modify a readonly table (it's frozen. In sim scripts, data that changes goes in state)
my-mod: faulted in tick: over its budget of 5000 safepoints in a logic frame
```

Check [State and rollback](../concepts/state.md) for frozen-table faults and [The sandbox](../concepts/sandbox.md#budgets-and-limits) for frame and memory limits.

## Refused mods

A refused mod's scripts never run and its files are not loaded. Every refusal message names the reason and links to the relevant docs page.

### Script refusals

| The log says | Fix |
| --- | --- |
| `sim.luau:N: changes the top-level variable X from a function` | Move mutable simulation data into `tgg.state(...)` ([State and rollback](../concepts/state.md)). |
| `sim.luau:N: tgg is used only as tgg.<name>` | Do not alias `tgg` or index it dynamically (`tgg[k]`) ([The sandbox](../concepts/sandbox.md)). |
| `sim.luau:N: <method> does nothing in <event>` | Call the method from an allowed event; check the [API reference](../reference/tgg.md). |
| `sim.luau:N: <api> is only for view.luau` | Move drawing, input, `tgg.data`, or snapshots to `scripts/view.luau` ([Sim and view](../concepts/sim-and-view.md)). |
| `sim.luau isn't source text (bytecode is refused)` | Ship plain UTF-8 `.luau` source files. |
| `warning: sim.luau:N: ... isn't exact in 32 bits` | Wrap the literal in `tgg.f32(...)` ([32-bit floats](../concepts/state.md#32-bit-floats-tggf32)). |

### Manifest, dependency, and asset refusals

| The log says | Fix |
| --- | --- |
| `it needs tgg-melee API X, and you have Y. Update tgg-melee` | Update tgg-melee with `tgg port install`. |
| `it's for tgg-melee API X, and you have Y` | Use a version of the mod matching your port's major API version. |
| `the folder must be named by the mod's id, "X"` | Rename the installed folder to match `id` in `manifest.json`. |
| `an id is 1 to 64 of a-z, 0-9, '.', '-' and '_'` | Fix `id` in `manifest.json`. |
| `its manifest.json is not valid JSON` | Check for trailing commas or missing quotes. |
| `its manifest needs a version, such as "1.0.0"` | Add a semver `"version"` field. |
| `depends on X, which isn't installed` | Install `X` or fix the id in `depends`. |
| `depends on X ^1.0, and 2.1.0 is installed` | Install a version in range or widen the range in `depends`. |
| `depends on X, which was refused` | Fix the refusal on `X` first. |
| `X/files/Y didn't convert: ...` | The replaced archive or asset in `assets/` is damaged or not a valid `.dat`/`.usd` ([Skins and files](../guides/skins-and-files.md#what-gets-refused)). |
| `its assets/script-api.json ... (F)` | Fix the native mod's exported function signature in `assets/script-api.json` ([Calling a native mod](../concepts/sim-and-view.md#calling-a-native-mod)). |

A folder without `manifest.json` is skipped (`no manifest.json; skipped`), and a folder whose name starts with a dot (`.my-mod`) is skipped silently.

> [!NOTE]
> Building a native C mod and diagnosing hook refusals, symbol mismatches, or crashes under `gdb`? See [Hooks](../native/hooks.md), [Tiers](../native/tiers.md), and [Getting started with C mods](../native/quickstart.md).

## Running on NixOS

The released game loads X11, Wayland, and Vulkan with `dlopen`. On NixOS, expose those libraries on `LD_LIBRARY_PATH` in your dev shell:

```nix
LD_LIBRARY_PATH = pkgs.lib.makeLibraryPath (with pkgs; [
  vulkan-loader libX11 libXext libXcursor libXi libXrandr libxkbcommon
]);
```

Use the same nixpkgs revision `tgg doctor` reports so glibc matches the release binary.

Without a GPU (or in CI), Mesa's lavapipe software Vulkan driver works when `TGG_CPU_GPU=1` is set:

```sh
export VK_ICD_FILENAMES=$(nix build --no-link --print-out-paths nixpkgs#mesa)/share/vulkan/icd.d/lvp_icd.x86_64.json
export TGG_CPU_GPU=1
```

Set `LP_NUM_THREADS=2` to keep lavapipe from claiming every CPU core. For headless tests that do not need graphics output, use `TGG_HEADLESS=1` instead ([Testing](testing.md#headless-runs)).

## Related

- [Testing](testing.md): `tgg-script check`, headless runs, input scripts, synctest, and local two-player testing.
- [The sandbox](../concepts/sandbox.md): budgets, static checks, and runtime fault rules.
