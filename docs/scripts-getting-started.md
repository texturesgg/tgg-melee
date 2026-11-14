# Getting started with scripts

This gets you from nothing to a script mod of your own running in the game. A script is
Luau source the game runs as it is: nothing to compile, no build tools, and the same files
work on every platform. ([Script mods](scripts.md) is the reference; this page is the
walk-through.)

## What you need

The game and `tgg`, set up as in [getting started](getting-started.md) up to
`tgg doctor`. Scripts don't need GCC or CMake, so ignore what it says about those.

For your editor, the Luau language server (`luau-lsp`) gives completion and the API's docs as
you type: the Luau extension in Zed or VS Code has it.

## Your first script mod

```sh
tgg mod new my-mod --id me.my-mod --name "My mod"
```

It asks what the mod is for:

```text
What's it for?
  change how the game plays (a rule)
  show something on screen (HUD, trainer)
  add a menu or screen
  ...
```

Pick the rule. (`--template rule`, `hud` or `screen` skips the question.) You get:

```text
manifest.json      the mod's id, name and version, and "script": true
scripts/sim.luau   the rule: runs each logic frame, the same on every machine
.luaurc            points the editor at build/tgg.luau, the API's types
```

`scripts/sim.luau` is the whole mod:

```lua
--!strict
-- A rule: every hit does half again as much damage. sim.luau runs on each logic frame, the same
-- on every machine, so a rule plays the same for everyone in a netplay match.
local tgg = require("@tgg")

tgg.change.fighter_damage(function(fighter, damage)
	damage.amount *= 1.5
end)
```

## Run it

```sh
cd my-mod
tgg mod dev
```

That puts the mod in the game's mods folder and starts the game. The log (the terminal)
says what the game made of it:

```text
mods: me.my-mod: gameplay (changes fighter_damage, sim.luau:6)
```

A script is **gameplay** when it changes how a match plays, as this one does, and
**display** when it only reads the game and draws. A gameplay script counts for netplay:
both players need it. [What a script uses, and its class](scripts.md#what-a-script-uses-and-its-class)
has the details.

Start a VS match and hit someone: 1.5 times the usual percent.

## Change it

Leave the game running, change `1.5` to `3` and save. The game picks the file up on the next
frame, so the next hit does triple. Make a mistake and the error is on screen, with its
line, and the old code keeps running until a save fixes it.

Close the game, or press Ctrl-C, and `tgg mod dev` takes the mod out of the mods folder
again.

## Draw something

Rules run in `sim.luau`. What the player sees runs in `view.luau`, once per shown frame.
Close the game, add `scripts/view.luau` and run `tgg mod dev` again (a new file needs a
restart; a change to one doesn't):

```lua
--!strict
local tgg = require("@tgg")

local WHITE = { r = 255, g = 255, b = 255 }

tgg.on.hud_draw(function()
	if tgg.in_match() then
		tgg.draw.text(320, 40, 18, WHITE, tgg.align.CENTER, "Triple damage")
	end
end)
```

A view script can't change a match: it isn't handed a way to.
[Sim scripts and state](scripts.md#sim-scripts-and-state) is what to read before a sim script
keeps anything between frames.

## Build it

```sh
tgg mod build
```

That checks the scripts the way the game will when it loads them and packs the mod into
`build/me.my-mod-0.1.0.zip`, the package textures.gg takes. To install it yourself:

```sh
tgg mod install build/me.my-mod-0.1.0.zip
tgg mod list
```

## Next

- [Script mods](scripts.md): the API, `state`, settings, drawing, screens, the data folder,
  faults and budgets
- The examples, each a mod to copy with `tgg mod new <folder> --example <name>`:
  `script-damage-log` (state that rolls back), `script-mirror` (a rule with a setting) and
  `script-play-time` (the data folder)
- [Events](events.md): every event, when it runs, and what you can change
- [The curated layer](curated.md): everything a script can read and call
