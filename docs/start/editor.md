---
title: Editor and agents
label: Editor and agents
description: Set up luau-lsp autocomplete and type checking in Zed or VS Code, and give coding agents the docs and types they need.
---

Luau script mods ship with full type definitions (`tgg.luau`) and offline static checking (`tgg-script`), giving both your editor and coding agents accurate API signatures, hover docs, and immediate feedback.

## How `@tgg` types work

Every script mod template includes a `.luaurc` file at the mod root:

```json title=".luaurc"
{
  "languageMode": "strict",
  "aliases": {
    "tgg": "build/tgg"
  }
}
```

When you run `tgg mod new` or `tgg mod dev`, `tgg` copies the current SDK's `tgg.luau` definition file into `build/tgg.luau`. That file is gitignored (it updates automatically whenever you switch SDKs) and provides types and doc comments for every `tgg.*` namespace, event payload, handle method, and constant.

> [!TIP]
> Put `--!strict` on the first line of every `.luau` file. Strict mode catches misspelled fields, nilable handles (`tgg.fighter.at` returning `tgg.Fighter?`), and wrong argument types while you type.

You can also grab `tgg.luau` directly without running `tgg`:

- **From your installed SDK:** `"$(tgg sdk path)/luau/tgg.luau"`
- **From textures.gg:** [Download `tgg.luau`](../../mods/api/tgg.luau) (or use the download link in the docs sidebar).

## VS Code

1. Install the **Luau Language Server** extension (`johnnymorganz.luau-lsp`).
2. Open your mod folder (the folder containing `manifest.json` and `.luaurc`).
3. Make sure `build/tgg.luau` exists (run `tgg mod dev` once if you cloned an existing repo).

`luau-lsp` reads `.luaurc` automatically and resolves `local tgg = require("@tgg")` to `build/tgg.luau`.

## Zed

1. Install the **Luau** extension in Zed (`Extensions > Luau`), which provides `luau-lsp`.
2. Open your mod folder at the repo root so `.luaurc` is at the workspace root.
3. Run `tgg mod dev` once to populate `build/tgg.luau`.

## Checking types and sandbox rules from the terminal

Combine `luau-lsp analyze` (type checking) with `tgg-script check` (sandbox, phase, event-scoped writes, and 32-bit float checks):

```sh
TGG_SCRIPT="$(tgg sdk path)/tools/tgg-script"

# Sandbox, event rules, netplay class, and 32-bit float warnings
"$TGG_SCRIPT" check .

# 600-frame offline determinism and safepoint budget test
"$TGG_SCRIPT" run .
```

If you have `luau-lsp` installed on your `PATH`, you can type-check from the command line too:

```sh
luau-lsp analyze --platform standard scripts/
```

## Working with coding agents

The tgg-melee mod docs are designed to be read directly by coding agents (Claude Code, Codex, Cursor, and others) without scraping HTML:

- **Index for agents:** point your agent at `https://textures.gg/docs/mods/llms.txt`. It lists every guide, concept, reference page, and `tgg.luau` with one-line descriptions and direct markdown links.
- **Raw markdown for any page:** append `.md` to any docs URL to fetch clean markdown with frontmatter:
  ```text
  https://textures.gg/docs/mods/latest/guides/hud.md
  https://textures.gg/docs/mods/latest/reference/fighter.md
  https://textures.gg/docs/mods/latest/reference/events.md
  ```
- **Local types file:** keep `build/tgg.luau` generated in the workspace and tell the agent to read `build/tgg.luau` instead of guessing API names.

### Agent verification loop

Give your agent a fast, deterministic loop to verify every change before you playtest:

```sh
TGG_SCRIPT="$(tgg sdk path)/tools/tgg-script"
"$TGG_SCRIPT" check . && "$TGG_SCRIPT" run .
```

For gameplay mods, have the agent run a short headless synctest to confirm rollback determinism:

```sh
TGG_HEADLESS=1 TGG_UNPACED=1 TGG_SYNC_DISC=1 \
  TGG_BOOT_MATCH=fox:cpu,marth:cpu,31 \
  TGG_SYNCTEST=1 TGG_EXIT_FRAME=1200 \
  tgg mod dev
```

For native C mods, `tgg mod new --native` and `tgg mod build` write `build/compile_commands.json` and `.clangd` so `clangd` and agents can inspect the decomp headers in `$(tgg sdk path)/game`.

## Related

- [Quickstart](quickstart.md): scaffold a mod and run `tgg mod dev`.
- [Testing](../ship/testing.md): `tgg-script`, headless runs, input scripts, and synctest.
- [Limits](../reference/limits.md): exact sandbox, drawing, storage, and manifest limits.
