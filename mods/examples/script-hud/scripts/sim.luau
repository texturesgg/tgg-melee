--!strict
-- The simulation: runs on each logic frame, the same on every machine. What's in state is
-- saved with the frame, so a rollback or a replay puts it back as it was.
local tgg = require("@tgg")

local state = tgg.state({ landings = {} :: { number } })

-- One count for each of the match's players, however many it has
tgg.on.match_start(function(match)
	state.landings = table.create(#match.players, 0)
end)

tgg.on.fighter_land(function(fighter)
	local slot = fighter.port + 1
	if state.landings[slot] ~= nil and not fighter.follower then
		state.landings[slot] += 1
	end
end)
