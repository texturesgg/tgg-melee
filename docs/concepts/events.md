---
title: Events
label: Events
description: How tgg.on and tgg.change work, exact match event order, and handler load order.
---

Mods react to the game by subscribing to events at the top level of `sim.luau` or `view.luau`.

## Observing vs changing

Every event is subscribed with `tgg.on.<event>(fn)` or `tgg.change.<event>(fn)`:

- **`tgg.on.<event>(fn)`** observes the event. Payload tables are read-only, so subscribing alone keeps your mod in the `display` class unless you call a mutating API inside the handler.
- **`tgg.change.<event>(fn)`** receives a writable payload table whose edits apply to the game immediately (for example, `damage.amount *= 1.5` in `fighter_damage` or `input.trigger = 0` in `fighter_input`). Any `tgg.change` subscription classifies the mod as `gameplay`.

Only events that carry a modifiable game decision support `tgg.change`: `fighter_input`, `fighter_turn`, `fighter_check`, `fighter_damage`, `player_spawn`, `stage_check`, `stage_offered`, and `results_enter`.

## Match lifecycle order

Events fire in a fixed order across a match:

1. **`match_setup`** (`sim.luau`): fires before the stage and fighters spawn. **Reset per-match `state` here.**
2. **`player_spawn`** (`sim.luau`): fires as each player spawns, before their fighter exists (writable spawn position and facing).
3. **`fighter_spawn`** (`sim.luau`): fires as each fighter spawns, including every respawn after a KO.
4. **`match_start`** (`sim.luau`): fires once the stage and starting fighters are in place and `tgg.in_match()` becomes `true`.
5. **Logic frame loop** (repeats 60 times per second, and re-runs on rollback):
   - `advance` (`view.luau`, once per new logic frame, never on re-runs)
   - `tick` (`sim.luau`, start of logic frame)
   - `fighter_input`, `fighter_turn`, `fighter_check`, `fighter_update`, `fighter_land`, `fighter_damage`, `fighter_damaged`, `fighter_ko`, `stage_check` (`sim.luau`) as fighters and stage objects update
   - `tick_end` (`sim.luau`, end of logic frame)
6. **`match_end`** (`sim.luau`): fires when the match ends; `tgg.in_match()` becomes `false`.
7. **`results_enter`** (`sim.luau`): fires as the results screen opens.

> [!WARNING]
> A match's initial `fighter_spawn` events fire **before** `match_start`. If you populate per-fighter tables in `fighter_spawn` and clear them in `match_start`, you will wipe out the initial spawns. Always clear per-match state in `match_setup`.

```luau title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

local state = tgg.state({
	spawns = {} :: { [tgg.Fighter]: number },
})

-- Runs before the initial fighter_spawn events
tgg.on.match_setup(function()
	state.spawns = {}
end)

tgg.on.fighter_spawn(function(fighter)
	state.spawns[fighter] = (state.spawns[fighter] or 0) + 1
end)
```

## Sim events vs presentation events

- **Sim events** (`match_setup`, `match_start`, `match_end`, `tick`, `tick_end`, `fighter_*`, `player_spawn`, `stage_check`, `results_enter`) are subscribed in `sim.luau` only and re-run on rollback.
- **Presentation events** (`init`, `advance`, `frame`, `hud_draw`, `character_select_panel_draw`, `posted`, `quit`, `snapshot_loaded`, `save_loaded`, `rules_reset`, `stage_offered`) are subscribed in `view.luau` only and never re-run during rollback.

`tick` and `tick_end` also fire in menu scenes, not only in matches. Check `if not tgg.in_match() then return end` when your handler only applies to matches.

## Event-scoped writes

Some mutating methods are only valid during specific events so they cannot break Melee's frame invariants. For example, `fighter:set_percent(p)` works in `tick`, `fighter_spawn`, `fighter_update`, and `fighter_damaged`, and is refused in `fighter_damage` (where you edit `damage.amount` instead).

The loader checks direct calls statically at load time and refuses invalid event/method pairs with the exact line number. Each entry in the [API reference](../reference/tgg.md) lists the events where it is allowed.

## Load order

When multiple mods subscribe to the same event, handlers run in mod load order: byte-order of mod `id`, with every mod after the mods in its `depends`. That order is shared across both Luau script mods and native C mods, so a `tgg.change` edit made by an earlier mod is visible to later mods on the same event.

## Reference

- [Events reference](../reference/events.md): every event, when it runs, its payload fields, and which fields are writable.
- [Sim and view](sim-and-view.md): how `sim.luau` and `view.luau` divide work.
- [State and rollback](state.md): keeping per-match data safe across rollbacks.
