---
title: Online modes
label: Online modes
description: Build custom multi-round modes with shared screens that run in lockstep online with no netplay code.
---

Build a custom mode like First to 3, ironman, or a stage draft that runs identically offline and online by putting shared screen logic in `sim.luau` and drawing in `view.luau`.

![First to 3 online mode entry added to Melee's main menu](../images/online-first-to-3.webp)

## The mod

Start from the `script-first-to-3` example:

```sh
tgg mod new first-to-3 --example script-first-to-3
cd first-to-3
```

A shared online mode splits across three scripts: `defaults.luau` defines the shared `state` shape, `sim.luau` registers the shared screen's logic (`enter`, `frame`) and scores matches, and `view.luau` registers the matching screen's `draw` callback and main menu entry:

```json tab="manifest.json" title="manifest.json"
{
  "api": "tgg-melee/1",
  "id": "first-to-3",
  "name": "First to 3",
  "version": "0.1.0",
  "script": true
}
```

```luau tab="scripts/defaults.luau" title="scripts/defaults.luau"
--!strict
return {
	wins = {} :: { number },
	winner = -1,
	done = false,
	picks = nil :: tgg.Match?,
}
```

```luau tab="scripts/sim.luau" title="scripts/sim.luau"
--!strict
local tgg = require("@tgg")

local STAGES = {
	"melee/battlefield",
	"melee/final-destination",
	"melee/dream-land",
	"melee/yoshis-story",
	"melee/fountain-of-dreams",
	"melee/pokemon-stadium",
}
local WIN = 3

local state = tgg.state(require("./defaults"))

local function next_round()
	local match = state.picks
	if match == nil then
		return
	end
	match.stage = STAGES[tgg.session.random(#STAGES) + 1]
	match.stocks, match.time = 1, 180
	tgg.match.play(match)
end

tgg.screen.add("first-to-3", {
	title = "First to 3",
	enter = function(from_match)
		if not from_match then
			state.done = false
			tgg.match.choose({ stage = STAGES[1] }, function(match)
				if match == nil then
					tgg.screen.close()
					return
				end
				state.picks = match
				state.wins = table.create(#match.players, 0)
				next_round()
			end)
		elseif state.winner >= 0 then
			state.wins[state.winner + 1] += 1
			state.done = state.wins[state.winner + 1] >= WIN
		end
	end,
	frame = function()
		for p = 0, tgg.session.players() - 1 do
			if bit32.btest(tgg.session.menu_input(p), tgg.menu.ACCEPT) then
				if state.done then
					tgg.screen.close()
				else
					next_round()
				end
				return
			end
		end
	end,
})

tgg.on.match_end(function()
	state.winner = -1
	local picks = state.picks
	if picks == nil then
		return
	end
	for p = 0, #picks.players - 1 do
		local f = tgg.fighter.at(p, false)
		if f and f.stocks > 0 then
			state.winner = p
		end
	end
end)
```

```luau tab="scripts/view.luau" title="scripts/view.luau"
--!strict
local tgg = require("@tgg")
local state = tgg.state(require("./defaults"))

local WHITE = { r = 255, g = 255, b = 255 }
local GOLD = { r = 255, g = 200, b = 0 }

local screen = tgg.screen.add("first-to-3", {
	draw = function()
		tgg.draw.text(320, 60, 30, WHITE, tgg.align.CENTER, if state.done then "Winner!" else "First to 3")
		local players = if state.picks then state.picks.players else {}
		for p = 0, #players - 1 do
			local player = players[p + 1]
			if player and player.kind ~= tgg.player.NONE then
				local name = tgg.session.name(p) or ("P" .. p + 1)
				local color = if state.done and p == state.winner then GOLD else WHITE
				tgg.draw.text(200, 140 + p * 40, 24, color, tgg.align.LEFT, name .. "   " .. state.wins[p + 1])
			end
		end
		tgg.draw.text(
			320,
			400,
			20,
			WHITE,
			tgg.align.CENTER,
			if state.done then "A to finish" else "A for the next round"
		)
	end,
})

tgg.menu.add("main/first-to-3", {
	label = "First to 3",
	description = "One-stock rounds until someone wins three.",
	after = "main/vs",
	screen = screen,
})
```

## Run it

```sh
tgg mod dev
```

The terminal logs `gameplay (uses tgg.session.random, sim.luau:21)`. Pick **First to 3** on the main menu: offline it opens character select, launches a one-stock match on a random legal stage, and returns to the scoreboard between rounds. Online, the host picks **First to 3** on the main menu and it opens on every peer in the room automatically.

## How shared screens stay in sync

Offline is treated as a session of one (`tgg.session.players() == 1`), so the exact same code works solo and online:

| API | Side | Behavior |
| --- | --- | --- |
| `tgg.session.players()` | `sim.luau` or `view.luau` | Number of games in the session (`1` offline) |
| `tgg.session.menu_input(p)` | `sim.luau` | Lockstep `tgg.menu.*` bitmask for player `p` on this shared tick |
| `tgg.session.random(n)` | `sim.luau` | Deterministic `0 .. n - 1` across all peers (use `tgg.random` inside matches) |
| `tgg.session.me()` | `view.luau` | This machine's seat index (`0` is host) |
| `tgg.session.name(p)` | `view.luau` | Player `p`'s Name Tag or account name (or `nil`) |

- `tgg.match.choose(how, done)` lets every peer pick on their own character select (the host picks the stage unless `how.stage` fixes it), then calls `done(match)` with the identical `Match` on every game.
- `tgg.match.play(match)` and `tgg.screen.close()` execute in lockstep on every game.
- You never depend on `tgg.netplay`. Lobby and matchmaking mods discover shared screens automatically through `tgg.menu.shared(i)`.

## Per-player views with `tgg.session.me()`

Use `tgg.session.me()` in `view.luau`'s `draw` callback to highlight the local player's row, show private prompts, or display turn indicators without putting local seat information into `sim.luau`:

```luau
local me = tgg.session.me()
local is_my_turn = (state.turn == me)
local prompt = if is_my_turn then "Pick a stage" else "Waiting for stage pick..."
tgg.draw.text(320, 400, 20, WHITE, tgg.align.CENTER, prompt)
```

## Rules to know

- **No hardcoded player counts.** Iterate `0 .. tgg.session.players() - 1` and `#match.players` rather than assuming two or four players.
- **All mode state lives in `state`.** The runtime exchanges hashes of `state` before every match and every 30 shared ticks; if peers diverge or a script faults, the session exits cleanly to the main menu.
- **Gameplay class.** Shared screens are classified as `gameplay`, so every player in the room must install the same mod version.
- **Test locally with two instances.** See [Testing two local games](../ship/testing.md#testing-two-local-games) to run host and guest on one machine.

## Reference

- [Session reference](../reference/session.md): `tgg.session.*` functions.
- [Screen reference](../reference/screen.md): shared screen registration in `sim.luau` and `view.luau`.
- [Match reference](../reference/match.md): `tgg.match.choose` and `tgg.match.play`.
- [State and rollback](../concepts/state.md): keeping `state` deterministic across peers.
