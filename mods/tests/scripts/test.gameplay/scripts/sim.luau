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
	kos = {} :: { [string]: number },
	taken = {} :: { [tgg.Fighter]: number },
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

-- Knockback: by default set to what it was; with the change setting launches are a third harder
tgg.change.fighter_damage(function(fighter, dmg)
	if dmg.amount < 0 then
		dmg.amount = 0
		state.total += tgg.random(3)
	end
	if tgg.settings.change then
		dmg.knockback *= 4 / 3
	else
		dmg.knockback = dmg.knockback
	end
end)

tgg.on.fighter_damaged(function(fighter, dmg)
	state.total = (state.total + math.floor(dmg.knockback)) % 1000003
end)

-- KOs, counted by who got them; with the change setting each KO a fighter takes makes it
-- floatier and lighter from its next stock, and every few seconds its run speed changes
tgg.on.fighter_ko(function(fighter, by)
	local key = if by == nil then "none" else tostring(by)
	state.kos[key] = (state.kos[key] or 0) + 1
	state.taken[fighter] = (state.taken[fighter] or 0) + 1
end)

tgg.on.fighter_spawn(function(fighter)
	local taken = state.taken[fighter] or 0
	if tgg.settings.change and taken > 0 then
		local gravity = fighter:attribute(tgg.attribute.GRAVITY)
		fighter:set_attribute(tgg.attribute.GRAVITY, gravity * 0.8)
		fighter:set_attribute(tgg.attribute.WEIGHT, fighter:attribute(tgg.attribute.WEIGHT) - 10 * taken)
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
	if tgg.settings.change and state.frames % 240 == 0 then
		fighter:set_attribute(tgg.attribute.RUN_SPEED, 1 + (state.frames / 240) % 3 * 0.5)
	end
	state.total = (state.total + math.floor(fighter:attribute(tgg.attribute.RUN_SPEED) * 100)) % 1000003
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
-- was; with the change setting (the gate's synctest and rollback test) X and Y swap, Z does
-- nothing and a digital L is a light press
tgg.change.fighter_input(function(fighter, input)
	local b, t = input.buttons, input.trigger
	if not tgg.settings.change then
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
