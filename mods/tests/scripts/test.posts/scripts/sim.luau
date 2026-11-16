--!strict
-- Posts every tenth tick. Each frame runs twice in tgg-script run, so each post is made twice.
local tgg = require("@tgg")

local state = tgg.state({ ticks = 0 })

tgg.on.tick(function()
	state.ticks += 1
	if state.ticks % 10 == 0 then
		tgg.post({ ticks = state.ticks })
	end
end)
