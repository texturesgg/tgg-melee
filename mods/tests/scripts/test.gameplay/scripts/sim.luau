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
