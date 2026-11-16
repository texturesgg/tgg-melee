--!strict
-- A gameplay script: busy state that rolls back, and a changed event, which
-- makes it count for netplay. The change never happens (damage is never
-- negative), so the gate's results stay the game's own.
local tgg = require("@tgg")
local util = require("./util")

type Seen = { seen: number, tag: string }
local state = tgg.state({
	frames = 0,
	fighters = {} :: { [tgg.Fighter]: Seen },
	recent = {} :: { [string]: number },
	total = 0,
	match = nil :: tgg.Match?,
	stocks = 0,
})

-- The match as a value: kept in state, read again each frame
tgg.on.match_start(function(match)
	state.match = match
	state.stocks = match.stocks
end)

tgg.on.tick(function()
	state.frames += 1
	if state.match then
		state.match.time = (state.frames % 60) -- a kept match is a plain table
	end
end)

tgg.change.fighter_damage(function(fighter, dmg)
	if dmg.amount < 0 then
		dmg.amount = 0
		state.total += tgg.random(3)
	end
end)

tgg.on.fighter_update(function(fighter)
	local now = tgg.match.current()
	if now and state.match and now.rest ~= state.match.rest then
		error("the match being played isn't the one match_start gave")
	end
	local f = state.fighters[fighter]
	if f == nil then
		f = { seen = 0, tag = tostring(fighter) }
		state.fighters[fighter] = f
	end
	f.seen += 1
	-- keys come and go, so a table's layout depends on its history
	local key = util.key(state.frames, fighter)
	state.recent[key] = state.frames
	for k, v in state.recent do
		if v < state.frames - 30 then
			state.recent[k] = nil
		end
	end
	local sum = math.floor(fighter.percent)
	for k, v in pairs(state.recent) do
		sum = (sum * 31 + v + #k) % 1000003
	end
	state.total = (state.total + sum) % 1000003
end)

-- Buttons and the trigger: by default changed and changed back, which must leave the game as it
-- was; with the remap setting (the gate's synctest and rollback test) X and Y swap, Z does
-- nothing and a digital L is a light press
tgg.change.fighter_input(function(fighter, input)
	local b, t = input.buttons, input.trigger
	if not tgg.settings.remap then
		input.buttons = bit32.bxor(b, tgg.button.X)
		input.trigger = 1 - t
		input.buttons, input.trigger = b, t
		return
	end
	local x, y = bit32.btest(b, tgg.button.X), bit32.btest(b, tgg.button.Y)
	b = bit32.band(b, bit32.bnot(tgg.button.X + tgg.button.Y + tgg.button.Z))
	if x then
		b += tgg.button.Y
	end
	if y then
		b += tgg.button.X
	end
	if bit32.btest(b, tgg.button.L) then
		b -= tgg.button.L
		t = math.max(t, 0.35)
	end
	input.buttons, input.trigger = b, t
	state.total = (state.total + fighter.buttons_pressed) % 1000003
end)
