---
title: State and rollback
label: State and rollback
description: Keep simulation data in tgg.state, avoid frozen-local errors, and keep floats and randomness deterministic.
---

During rollback netplay, tgg-melee saves simulation memory before each logic frame. When a remote player's input arrives late and disagrees with the prediction, the port restores the saved snapshot and re-runs the intervening frames. That works only when running the same frames from the same state produces identical bits on every machine.

## `tgg.state` in `sim.luau`

**In `sim.luau`, top-level locals are constants. All mutable simulation data lives in `state`.**

Call `tgg.state(defaults)` once at the top level of `sim.luau`:

```luau tab="scripts/log.luau" title="scripts/log.luau"
--!strict
local log = {}
log.SIZE = 5

export type Hit = {
	victim: number,
	by: number,
	amount: number,
}

function log.defaults()
	return {
		hits = {} :: { Hit },
		total = 0,
	}
end

return log
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")
local log = require("./log")

local state = tgg.state(log.defaults())

tgg.on.match_setup(function()
	state.hits = {}
	state.total = 0
end)

tgg.on.fighter_damaged(function(fighter, damage)
	if fighter.follower then
		return
	end
	local by = if damage.source ~= nil then damage.source.port else -1
	table.insert(state.hits, { victim = fighter.port, by = by, amount = damage.amount })
	if #state.hits > log.SIZE then
		table.remove(state.hits, 1)
	end
	state.total += 1
end)
```

- **Supported values:** numbers, booleans, strings, `Fighter`/`Player`/`Item` handles, `tgg.Match` tables, and nested tables of those, up to 64 KB serialized.
- **Automatic rollback:** the runtime serializes `state` into every rollback snapshot and netplay checksum, and restores it automatically on rollback.
- **No mutable locals:** assigning to a top-level local from inside a function in `sim.luau` is refused at load.
- **Frozen constants:** once `sim.luau` finishes loading, every reachable table other than `state` is frozen; mutating one raises a runtime fault.

## Handles inside `state`

`Fighter`, `Player`, and `Item` handles are opaque values that support `==`, work as table keys (`{ [tgg.Fighter]: number }`), and serialize safely inside `state` across machines. Missing entities read as `nil`. Clear fighter-keyed tables in `match_setup` so old match entries do not accumulate.

## View locals and rollback

`view.luau` runs once per displayed frame and never re-runs during rollback, so plain locals work normally for animation timers, screen cursor positions, and UI caches.

If `view.luau` tracks a rising counter in `state` (such as a hit count) to trigger visual effects, handle the case where a rollback lowers the counter back down:

```luau
if state.count < seen then
	seen = state.count
end
```

For effects that must fire exactly once per confirmed event (like writing to `tgg.data`), use `tgg.post(value)` in `sim.luau` and `tgg.on.posted(fn)` in `view.luau` instead of polling `state`.

## 32-bit floats (`tgg.f32`)

Luau numbers are 64-bit IEEE doubles, while Melee stores positions, velocities, percent, and attributes as 32-bit floats. A literal like `0.8` is not exact in 32 bits, so `fighter.x == 0.8` behaves differently from C's `0.8f`.

Use `tgg.f32(x)` when comparing against game floats:

```luau
if fighter.x > tgg.f32(0.8) then
	-- matches C's 0.8f precision
end
```

`tgg-script check` warns when a script compares a 32-bit game float against a literal that does not round cleanly to 32 bits.

## Deterministic randomness

Luau's `math.random` is removed in `sim.luau`. Use the port's deterministic generators instead:

- **Inside a match:** `tgg.random(n)` (`0 .. n - 1`) and `tgg.random_float()` (`0 <= x < 1`). Both draw from Melee's RNG and roll back with the match.
- **In a shared online screen:** `tgg.session.random(n)` (`0 .. n - 1`). Shared screens run outside a match, so they use the session's lockstep RNG.

Standard math (`math.sin`, `math.cos`, `math.atan2`, `math.pow`, etc.) uses musl's deterministic libm in `sim.luau` so every platform computes identical bits.

## Verifying determinism

Run `tgg-script run <dir>` to execute `tick` handlers twice per frame from saved states offline, and run `TGG_SYNCTEST=1` in the game to re-run every frame of a live match and check `state` checksums. See [Testing](../ship/testing.md).

## Related

- [Sim and view](sim-and-view.md): how `sim.luau` and `view.luau` communicate.
- [The sandbox](sandbox.md): budgets, frozen tables, and fault behavior.
- [Testing](../ship/testing.md): `tgg-script run` and `TGG_SYNCTEST=1`.
