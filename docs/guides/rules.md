---
title: Gameplay rules
label: Gameplay rules
description: Change damage, knockback, fighter inputs, and attributes deterministically in sim.luau.
---

Change how attacks, movement, or inputs behave in every match using `sim.luau` so all players in netplay stay in sync.

![Moon gravity rule mod over a Yoshi's Story match](../images/rules-moon.webp)

## The mod

Start from the `rule` template (`script-rule` example):

```sh
tgg mod new my-rule --template rule
cd my-rule
```

A rule mod needs only `manifest.json` and `scripts/sim.luau`:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "my-mod",
  "name": "My mod",
  "version": "0.1.0",
  "script": true
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.change.fighter_damage(function(fighter, damage)
	damage.amount *= 1.5
end)
```

## Run it

```sh
tgg mod dev
```

The terminal logs `gameplay (changes fighter_damage, sim.luau:4)`. Start a VS match and land a hit: every attack deals 1.5x damage, and edits to `scripts/sim.luau` hot reload on the next logic frame.

## Blocking inputs (`fighter_input`)

`tgg.change.fighter_input` runs each frame before a fighter acts on its controller. Clear button bits with `bit32` and zero `input.trigger` to remove shielding and dodging (as in `script-no-shield`):

```luau title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

tgg.change.fighter_input(function(fighter, input)
	input.buttons = bit32.band(input.buttons, bit32.bnot(tgg.button.L + tgg.button.R))
	input.trigger = 0
end)
```

You can also mirror sticks (`input.stick_x = -input.stick_x`) or filter by `fighter.port` and `fighter.character`.

## Changing fighter attributes (`script-moon`)

`fighter:set_attribute(attr, value)` changes physics values such as gravity, fall speed, weight, or traction for the rest of the match. Because a fighter respawns on each stock without resetting modified attributes, track which fighters you already changed in `tgg.state` and clear that table in `match_setup`:

```luau title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

local SLOWER = {
	tgg.attribute.GRAVITY,
	tgg.attribute.FALL_SPEED,
	tgg.attribute.FAST_FALL_SPEED,
}

local state = tgg.state({ done = {} :: { [tgg.Fighter]: boolean } })

tgg.on.match_setup(function()
	state.done = {}
end)

tgg.on.fighter_spawn(function(fighter)
	if state.done[fighter] then
		return
	end
	state.done[fighter] = true
	for _, attribute in SLOWER do
		fighter:set_attribute(attribute, fighter:attribute(attribute) / 2)
	end
end)

tgg.change.fighter_damage(function(fighter, damage)
	damage.knockback *= 1.25
end)
```

> [!WARNING]
> Always clear per-match tables in `match_setup`, not `match_start`. A match's initial `fighter_spawn` events fire before `match_start`.

## Targeting one character or action (`script-slow-fall`)

Inspect `fighter.behaves_as` (the base character id, so cloned fighters match too) and `fighter.action` inside `fighter_update` to adjust behavior conditionally. This example halves Mr. Game & Watch's fall speed only during the special fall after his up special:

```luau title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

local GAME_AND_WATCH = "melee/game-and-watch"
local UP_SPECIAL = tgg.action.FIGHTER_FIRST + 32
local UP_SPECIAL_AIR = tgg.action.FIGHTER_FIRST + 33

local function special_fall(action: number): boolean
	return action == tgg.action.FALL_SPECIAL
		or action == tgg.action.FALL_SPECIAL_F
		or action == tgg.action.FALL_SPECIAL_B
end

local state = tgg.state({
	base = {} :: { [tgg.Fighter]: number },
	from_up_special = {} :: { [tgg.Fighter]: boolean },
})

tgg.on.match_setup(function()
	state.base = {}
	state.from_up_special = {}
end)

tgg.on.fighter_spawn(function(fighter)
	if state.base[fighter] == nil then
		state.base[fighter] = fighter:attribute(tgg.attribute.FALL_SPEED)
	end
end)

tgg.on.fighter_update(function(fighter)
	local base = state.base[fighter]
	if fighter.behaves_as ~= GAME_AND_WATCH or base == nil then
		return
	end
	local action = fighter.action
	if action == UP_SPECIAL or action == UP_SPECIAL_AIR then
		state.from_up_special[fighter] = true
	elseif not special_fall(action) then
		state.from_up_special[fighter] = false
	end
	local slow = special_fall(action) and state.from_up_special[fighter] == true
	local speed = if slow then base / 2 else base
	if fighter:attribute(tgg.attribute.FALL_SPEED) ~= speed then
		fighter:set_attribute(tgg.attribute.FALL_SPEED, speed)
	end
end)
```

## Rules to know

- **Gameplay class.** Subscribing to `tgg.change.*` or calling mutating methods like `fighter:set_attribute` classifies the mod as `gameplay`. Every player in a netplay room needs the same mod version and non-local settings.
- **Mutable data belongs in `state`.** Top-level locals in `sim.luau` are frozen after load; put counters, flags, and fighter maps in `tgg.state(...)` so rollback restores them cleanly.
- **32-bit float comparisons.** Use `tgg.f32(0.8)` when comparing a fighter's position or velocity against a decimal literal that is not exact in 32-bit float.
- **Event-scoped writes.** Methods like `fighter:set_percent` are only allowed in specific events (`tick`, `fighter_spawn`, `fighter_update`, `fighter_damaged`). In `fighter_damage`, edit `damage.amount` instead.

## Reference

- [Events reference](../reference/events.md): writable payload fields on `fighter_damage`, `fighter_input`, `fighter_check`, and `stage_check`.
- [Fighter reference](../reference/fighter.md): properties, attributes, percent, stocks, and velocity methods.
- [Events concept](../concepts/events.md): exact match lifecycle order and handler load order.
- [State and rollback](../concepts/state.md): `tgg.state`, `tgg.f32`, and determinism.
