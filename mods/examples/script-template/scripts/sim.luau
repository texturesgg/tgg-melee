--!strict
-- The simulation: runs on each logic frame, the same on every machine. What's in state is
-- saved with the frame, so a rollback or a replay puts it back as it was.
local tgg = require("@tgg")

local state = tgg.state({ landings = { 0, 0, 0, 0 } })

tgg.on.match_start(function()
	state.landings = { 0, 0, 0, 0 }
end)

tgg.on.fighter_land(function(fighter)
	local port = fighter.port
	if port >= 0 and port < 4 and not fighter.follower then
		state.landings[port + 1] += 1
	end
end)
