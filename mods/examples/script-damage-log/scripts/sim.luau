--!strict
-- The simulation: it sees every hit and keeps the last few in state. A rollback puts state
-- back as it was, so a hit that is rolled back and played again isn't logged twice.
local tgg = require("@tgg")
local log = require("./log")

local state = tgg.state(log.defaults())

tgg.on.match_start(function()
	state.hits = {}
	state.total = 0
end)

tgg.on.fighter_damaged(function(fighter, damage)
	-- Popo and Nana share a port; log the one the player controls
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
