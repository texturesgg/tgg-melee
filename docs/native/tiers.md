---
title: Tiers
description: Stable-tier mods that survive port updates vs. game-tier mods that see game internals.
---

# Tiers

A mod is built for one of two tiers, and the tier decides which games it loads on.

- **Stable**: the mod uses only `tgg/`. It never sees the game's own structs, so it doesn't
  depend on how they're laid out. Built once, it loads on every game with its target and the
  same API major, across updates of the game's code (see [versions](#versions)).
- **Game**: the mod includes the game's own headers (`melee/`, `sysdolphin/`, `dolphin/`) or
  `tgg/game/`. It sees the game as it is: its structs, its functions, hooks on any of them. It
  carries the [layout id](package-format.md#game-layout-id) of the game it was built for and
  loads only on a game with the same one, so an update to the game's code means a rebuild
  (and sometimes [`tgg mod fix`](#moving-a-mod-to-a-new-api)).

Use stable when you can. Most of what a mod does has a stable form: events with
[fighter handles](#fighters), [matches](#matches), the game's state under the API's own names
(the [curated layer](../reference/curated.md): what a fighter is doing, the mode, the stage, the save),
state, settings, screens, drawing, files, netplay. Reach for the game tier when you need the game itself: a hook, a field of `Fighter`,
a game function.

## How the build picks

The build looks at what the mod includes, in its sources and its own headers:

```text
-- me.my-mod: stable tier
-- me.other-mod: game tier
  includes tgg/game/hooks.h (src/mod.c)
  includes melee/ft/types.h (src/mod.c)
```

`tgg mod build` says the same, and the build writes it to `tier.txt` beside the library. A
stable build has no game on its include path at all, so a game type in a stable mod is a
compile error, not a mod that breaks later.

To make sure a mod stays stable, pin it in the [manifest](../reference/manifest.md):

```json
"tier": "stable"
```

Then a game include is a build error that names the line. `"tier": "game"` builds a mod for
the game tier even when it includes nothing of the game's. The packer writes `tier` into the
package's manifest either way.

## What's in each

The stable tier is everything in `tgg/` outside `tgg/game/`.

The game tier adds `tgg/game/`:

| Header | What |
|---|---|
| `tgg/game/hooks.h` | `TGG_BEFORE`, `TGG_AFTER`, `TGG_REPLACE`, `TGG_ORIGINAL`, `TGG_GAME_FN`, `TGG_GAME_SYMBOL` ([hooks](hooks.md)) |
| `tgg/game/bridge.h` | from a handle to the game's object and back: `tgg_fighter_gobj`, `tgg_fighter_of`, `tgg_match_to_game`, `tgg_match_from_game` |
| `tgg/game/events.h` | the [`pad_read`](../reference/events.md#pad_read) event, which hands over the game's pad structs, and `tgg_pad_process` |
| `tgg/game/fighters.h` | added fighters' codes and `FT_CODE` |
| `tgg/game/stages.h` | added stages' codes and `TGG_STAGE` |

and the whole game source in the SDK's `game/`.

The loader holds a stable mod to it: a library without a layout id that has a hook, names a
game symbol or adds a stage is refused.

## Fighters

Fighter events hand a `tgg_fighter` ([`tgg/fighter.h`](../../mods/include/tgg/fighter.h)): which
port, and whether it's the follower (Nana). The [curated reads](../reference/curated.md#tggfighterh) say
what it's doing:

```c
#include "tgg/action.h"

static void on_update(tgg_fighter fighter)
{
    if (tgg_fighter_action(fighter) == TGG_ACTION_CLIFF_WAIT && tgg_fighter_intangible(fighter)) {
        tgg_log("P%d hangs invincible", tgg_fighter_port(fighter) + 1);
    }
}
TGG_ON(fighter_update, on_update);
```

What a mod needs that the table doesn't have yet is a game-tier mod's. It gets the game's
object from the handle:

```c
#include "tgg/game/bridge.h"

static void on_update(tgg_fighter fighter)
{
    const Fighter* fp = GET_FIGHTER(tgg_fighter_gobj(fighter));
    /* ... */
}
TGG_ON(fighter_update, on_update);
```

## Matches

A `tgg_match` ([`tgg/match.h`](../../mods/include/tgg/match.h)) is a match's setup, as
[`tgg_boot_match`](game-control.md#starting-a-match) and the match events take it. It holds
the setup as the console does, so characters and stages are numbers in it, and the numbers
of the ones mods add depend on which mods are loaded. Within one run of the game, use it as
it is. Whatever leaves the run (a netplay message, a replay, a saved preset) carries content
ids instead: `tgg_match_character` and `tgg_match_stage` read them, and
`tgg_match_set_character` and `tgg_match_set_stage` set them on the other side.
`tgg_match_character_number` and `tgg_match_stage_number` give the numbers, for this run only.

## Versions

The mod API has a version, `major.minor` ([`tgg/version.h`](../../mods/include/tgg/version.h)).
A mod built for 1.2 loads on every game with API 1.2 or newer in 1.x: a minor only adds calls,
events, event fields and constants, and never changes or removes one. Everything in the API
says in its docs which minor added it (`since 1.0`).

`tgg mod build` builds a C mod for the oldest minor it compiles for, so it loads on as many
games as it can. A game with an older API refuses a mod that needs a newer one and says to
update tgg-melee. A script mod needs the newest minor of anything its scripts use.

A new major is the one time things change or go. A mod built for 1.x doesn't load on 2.x; the
SDK then carries a map of what changed, and `tgg mod fix` moves the mod (see below).

The game tier sits outside this: a game-tier mod loads only on the layout it was built for,
whatever the API version.

### Experimental parts

A few parts of the API are experimental: what netplay, replays and skins need, which still
change with them (rollback's controls and checksums, the session provider, the mod-set ids,
`tgg/account.h`, `tgg/restart.h`, adding and replacing files, the `costume_file` event and a
few more, marked `experimental` in their docs). A mod that uses them says so in its manifest:

```json
"experimental": true
```

It's then built with `TGG_EXPERIMENTAL` and loads only on the API minor it was built for,
so each tgg-melee update needs a new build of it. Without it, those parts aren't declared.

## Moving a mod to a new API

When a major renames something, the SDK carries a map of it (`renames/api-<version>.json`),
as it does for the game's own renames. `tgg mod fix` reads them all and renames exactly the
spots the compiler points at in a C mod (calls, types, constants, events), and every
`tgg.<name>` a script mod spells, then says what's left for you. A change of a type (an
event that now hands a struct) is left for you: the compiler names the line, and `tgg mod
fix` says what the map says about it.
